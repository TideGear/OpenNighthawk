/* audio.c - the AdLib and the PC speaker, rendered on the machine's clock. */
#include "audio.h"
#include "opl3.h"
#include "dbopl_bridge.h"
#include "audio_mix.h"
#include "mt32.h"
#include "speaker.h"

#include <stdlib.h>
#include <string.h>

#define BUF_FRAMES (AUDIO_RATE * 2)       /* two seconds of slack */

struct audio {
    opl3_chip opl;
    dbopl_t *dbopl;
    mt32_t *mt32;
    int32_t opl_last[2];
    uint64_t ips;
    uint64_t done;                        /* samples rendered so far */
    int16_t  buf[BUF_FRAMES * 2];
    size_t   head, count;                 /* ring of stereo frames */
    speaker_t spk;                        /* PIT counter 2 and port 61h, run here */
    uint8_t  spk_port61;                  /* the bits the speaker model last saw */
    float    spk_dc;                      /* a DC blocker's memory */
    int levels[SP_KINDS];
    int adlib_gain, roland_gain, speaker_gain;   /* percent, by source */
    sp_kind voice[9], speaker_kind;
    uint8_t gain[9];
    int      speech_dac;                  /* R103: play OPL speech as DAC samples; 1 the driver's own samples (R118), 2 the samples its levels stand for */
    int      speech_src;                  /* R118: the sample byte behind the next speech level write, plus one (0: none) */
    int      speech_on;                   /* channel 0 keyed on at frequency 0 */
    uint8_t  ch0_a0;                      /* channel 0's last frequency low byte */
    int      dac;                         /* the held DAC sample, -32768..32767 */
    int      speech_pitch;                /* D107: DAC speech queued and played at SPEECH_PITCH_RATE */
    int16_t  speech_q[1 << 16];           /* D107's queue of speech samples, oldest at speech_qh */
    uint32_t speech_qh, speech_qn;
    double   speech_qpos;                 /* how far through the oldest sample the output is */
};

/* ASOUND.117's speech level table (file offset 1D78h): carrier total level
 * for the sample's top six bits. */
static const uint8_t SPEECH_TL[64] = {
    0x3F,0x2D,0x26,0x23,0x20,0x1D,0x1B,0x19,0x18,0x16,0x15,0x14,0x13,0x12,0x11,0x10,
    0x10,0x0F,0x0E,0x0E,0x0D,0x0D,0x0C,0x0C,0x0B,0x0B,0x0A,0x0A,0x09,0x09,0x09,0x08,
    0x08,0x07,0x07,0x07,0x06,0x06,0x06,0x06,0x05,0x05,0x05,0x04,0x04,0x04,0x04,0x03,
    0x03,0x03,0x03,0x02,0x02,0x02,0x02,0x02,0x01,0x01,0x01,0x01,0x00,0x00,0x00,0x00 };

/* The 8-bit sample a carrier level stands for, as a signed 16-bit DAC value:
 * the middle of the table entries with that level (a level the table never
 * gives takes the nearest one's). */
static int speech_sample(uint8_t tl)
{
    tl &= 0x3F;
    for (int d = 0; d < 64; ++d)
        for (int s = -1; s <= 1; s += 2) {
            const int t = tl + s * d;
            int lo = -1, hi = -1;
            for (int n = 0; n < 64; ++n)
                if (SPEECH_TL[n] == t) { if (lo < 0) lo = n; hi = n; }
            if (lo >= 0) {
                const int x2 = (lo + hi) * 4 + 4;    /* twice the byte: (lo+hi)/2 * 4 + 2 */
                return (x2 - 256) * 128;
            }
        }
    return 0;
}

void audio_set_speech_dac(audio_t *a, int mode) { if (a) a->speech_dac = mode < 0 ? 0 : mode > 2 ? 2 : mode; }
void audio_speech_source(audio_t *a, uint8_t sample) { if (a) a->speech_src = sample + 1; }
void audio_set_speech_pitch(audio_t *a, int on) { if (a) a->speech_pitch = on != 0; }

/* D107: ISOUND (the PC speaker, and Roland's speech) plays SPEECH.117 at 7,552 samples a second, ASOUND at 7,955
 * (docs/sound-code-proof.md). The driver's writes keep their own time - the game is untouched - and the mix plays the
 * samples from a queue at the speaker's rate, so a word ends about 5 per cent later. */
#define SPEECH_PITCH_RATE 7552.0
#define SPEECH_QN (1u << 16)
static void speech_push(audio_t *a, int v)
{
    if (a->speech_qn == SPEECH_QN) { a->speech_qh = (a->speech_qh + 1) % SPEECH_QN; a->speech_qn--; }
    a->speech_q[(a->speech_qh + a->speech_qn++) % SPEECH_QN] = (int16_t)(v < -32768 ? -32768 : v > 32767 ? 32767 : v);
}
static int speech_take(audio_t *a)
{
    if (!a->speech_qn) { a->speech_qpos = 0; return a->dac; }
    const int v = a->speech_q[a->speech_qh];
    a->speech_qpos += SPEECH_PITCH_RATE / AUDIO_RATE;
    if (a->speech_qpos >= 1.0) { a->speech_qpos -= 1.0; a->speech_qh = (a->speech_qh + 1) % SPEECH_QN; a->speech_qn--; }
    return v;
}

static uint64_t muldiv(uint64_t a, uint64_t b, uint64_t d)
{
    return (a / d) * b + ((a % d) * b) / d;
}

audio_t *audio_create(uint64_t ips)
{
    return audio_create_backend(ips, AUDIO_OPL_DBOPL);
}

audio_t *audio_create_backend(uint64_t ips, audio_opl_backend backend)
{
    if (!ips || (backend != AUDIO_OPL_DBOPL && backend != AUDIO_OPL_NUKED)) return NULL;
    audio_t *a = (audio_t *)calloc(1, sizeof *a);
    if (!a) return NULL;
    for (int i = 0; i < SP_KINDS; ++i) a->levels[i] = 100;
    for (int i = 0; i < 9; ++i) { a->voice[i] = SP_SOUND; a->gain[i] = 100; }
    a->speaker_kind = SP_SOUND;
    a->adlib_gain = a->roland_gain = a->speaker_gain = 100;
    a->ips = ips;
    speaker_init(&a->spk, ips, AUDIO_RATE, SPEAKER_REALSOUND);
    if (backend == AUDIO_OPL_DBOPL) {
        a->dbopl = dbopl_create(AUDIO_RATE);
        if (!a->dbopl) { free(a); return NULL; }
    } else OPL3_Reset(&a->opl, AUDIO_RATE);
    return a;
}

void audio_set_levels(audio_t *a, const int levels[SP_KINDS])
{
    if (!a) return;
    int unity = 1;
    for (int i = 0; i < SP_KINDS; ++i) {
        a->levels[i] = levels[i] < 0 ? 0 : levels[i] > 100 ? 100 : levels[i];
        if (a->levels[i] != 100) unity = 0;
    }
    for (int i = 0; i < 9; ++i) a->gain[i] = (uint8_t)a->levels[a->voice[i]];
    a->opl.levels = unity ? NULL : a->gain;
}

static int source_gain(int g) { return g < 0 ? 0 : g > 1000 ? 1000 : g; }

void audio_set_source_gains(audio_t *a, int adlib, int roland, int speaker)
{
    if (!a) return;
    a->adlib_gain = source_gain(adlib); a->roland_gain = source_gain(roland); a->speaker_gain = source_gain(speaker);
}

void audio_destroy(audio_t *a)
{
    if (a) { dbopl_destroy(a->dbopl); mt32_destroy(a->mt32); }
    free(a);
}

/* The speaker's full swing: GOG DOSBox 0.74 (+-5000) and DOSBox-X (0..10000)
 * both give the cone a span of 10,000. */
#define SPEAKER_SPAN 10000.0f

static void render_frame(audio_t *a, int16_t roland_left, int16_t roland_right)
{
    int32_t s[2];
    if (a->dbopl) {
        if (a->opl.levels) s[0] = dbopl_generate_levels(a->dbopl, a->gain);
        else dbopl_generate(a->dbopl, s, 1);
        s[1] = s[0];
    } else {
        int16_t pair[2];
        OPL3_GenerateResampled(&a->opl, pair);
        s[0] = pair[0]; s[1] = pair[1];
    }
    /* The speaker, through a gentle DC blocker (about 3.5 Hz) so a held
     * level decays to silence as the cone does. */
    const float v = SPEAKER_SPAN * speaker_take(&a->spk, a->done);
    a->spk_dc += (v - a->spk_dc) * 0.0005f;
    const int sp = (int)(v - a->spk_dc) * a->levels[a->speaker_kind] / 100 * a->speaker_gain / 100;
    /* GOG DOSBox's AdLib mixer channel uses SetScale(2.0). Apply its
     * gain before mixing the separately driven speaker and clipping. */
    int l = 2 * opl_mixer_sample(s[0], &a->opl_last[0]);
    int r = 2 * opl_mixer_sample(s[1], &a->opl_last[1]);
    const int dac = speech_take(a) * a->levels[SP_SPEECH] / 100;
    l = (l + dac) * a->adlib_gain / 100 + sp + roland_left * a->roland_gain / 100;
    r = (r + dac) * a->adlib_gain / 100 + sp + roland_right * a->roland_gain / 100;
    if (l > 32767) l = 32767;
    if (l < -32768) l = -32768;
    if (r > 32767) r = 32767;
    if (r < -32768) r = -32768;
    size_t at = (a->head + a->count) % BUF_FRAMES;
    a->buf[at * 2] = (int16_t)l;
    a->buf[at * 2 + 1] = (int16_t)r;
    if (a->count < BUF_FRAMES) a->count++;
    else a->head = (a->head + 1) % BUF_FRAMES;   /* overrun: drop the oldest */
    a->done++;
}

/* Render up to `target` samples; the speaker model runs alongside, sample by
 * sample, so it never gets more than one sample ahead of the frames taken. */
static void render_to(audio_t *a, uint64_t target, uint64_t icount)
{
    while (a->done < target) {
        unsigned frames = (unsigned)(target - a->done > 256 ? 256 : target - a->done);
        int16_t roland[512] = { 0 };
        if (a->mt32) mt32_render(a->mt32, roland, frames);
        for (unsigned frame = 0; frame < frames; ++frame) {
            /* the first clock count at or past the end of the sample under way */
            uint64_t end = muldiv(a->done + 1, a->ips, AUDIO_RATE);
            if (muldiv(end, AUDIO_RATE, a->ips) < a->done + 1) end++;
            speaker_advance(&a->spk, end < icount ? end : icount);
            render_frame(a, roland[frame * 2], roland[frame * 2 + 1]);
        }
    }
    speaker_advance(&a->spk, icount);
}

void audio_advance(audio_t *a, uint64_t icount)
{
    render_to(a, muldiv(icount, AUDIO_RATE, a->ips), icount);
}

void audio_opl_write(audio_t *a, uint64_t icount, uint8_t reg, uint8_t val)
{
    audio_opl_voice(a, icount, reg, val, SP_SOUND);
}

void audio_opl_voice(audio_t *a, uint64_t icount, uint8_t reg, uint8_t val, sp_kind kind)
{
    audio_advance(a, icount);
    if (reg >= 0xB0 && reg <= 0xB8 && (val & 0x20)) {
        const int ch = reg - 0xB0;
        if (!ch && val == 0x20 && !a->ch0_a0) kind = SP_SPEECH;
        a->voice[ch] = kind;
        a->gain[ch] = (uint8_t)a->levels[kind];
    }
    if (reg == 0xA0) a->ch0_a0 = val;
    const int speech_src = a->speech_src; a->speech_src = 0;
    if (a->speech_dac) {
        if (reg == 0xB0) {
            /* ASOUND keys channel 0 on at frequency 0 for speech (B0h = 20h
             * after A0h = 00h) and off with B0h = 00h; music never plays a
             * zero frequency. */
            a->speech_on = val == 0x20 && a->ch0_a0 == 0;
            a->dac = 0;
        } else if (reg == 0x43 && a->speech_on) {
            /* R118 (issue #6's static): ASOUND keeps only a sample's top six bits and turns them into a level through SPEECH_TL, so the quiet
             * recording landed on four or five levels around the middle. Mode 1 plays the byte the driver read (its loop at file offset 289Ch
             * writes the level with DS:SI still on the byte; audio_speech_source passes it) when the table gives that byte this very level;
             * mode 2, or any other byte, keeps the level's sample. Only the mix changes: the writes and the game are untouched. */
            const int src = speech_src - 1;
            const int v = a->speech_dac == 1 && src >= 0 && SPEECH_TL[src >> 2] == (val & 0x3F) ? (src - 128) * 256 : speech_sample(val);
            if (a->speech_pitch) { speech_push(a, v); a->dac = 0; } else a->dac = v;
            val |= 0x3F;                          /* the carrier stays silent */
        }
    }
    if (a->dbopl) dbopl_write(a->dbopl, reg, val);
    else OPL3_WriteReg(&a->opl, reg, val);
}

int audio_enable_mt32(audio_t *a, const char *control, const char *pcm,
                       char *error, size_t error_size)
{
    if (!a || a->done || a->mt32) {
        if (error && error_size) {
            const char *reason = "Munt must be enabled once before audio rendering starts";
            size_t n = strlen(reason);
            if (n >= error_size) n = error_size - 1;
            memcpy(error, reason, n); error[n] = 0;
        }
        return 0;
    }
    a->mt32 = mt32_create(control, pcm, AUDIO_RATE, error, error_size);
    return a->mt32 != NULL;
}

void audio_midi_advance(audio_t *a, uint64_t icount)
{
    if (a && a->mt32) audio_advance(a, icount);
}

int audio_midi_message(audio_t *a, const uint8_t *msg, size_t len)
{
    return !a || !a->mt32 || mt32_message(a->mt32, msg, len);
}

int audio_midi_byte(audio_t *a, uint64_t icount, uint8_t byte)
{
    if (!a || !a->mt32) return 1;
    audio_advance(a, icount);
    return mt32_byte(a->mt32, byte);
}

int audio_set_speaker_model(audio_t *a, int model)
{
    if (!a || a->done || a->spk.events || (model != SPEAKER_REALSOUND && model != SPEAKER_PWM)) return 0;
    speaker_init(&a->spk, a->ips, AUDIO_RATE, (speaker_model)model);
    return 1;
}

void audio_speaker_music(audio_t *a, int music)
{
    if (a->speaker_kind != SP_SPEECH) a->speaker_kind = music ? SP_MUSIC : SP_SOUND;
}

void audio_speaker(audio_t *a, const machine_t *m, uint64_t icount)
{
    audio_speaker_event(a, icount, m->port61, m->pit[2].reload,
                        m->pit[2].mode, m->pit[2].null_count);
}

/* The machine reports every change to counter 2 and port 61h bits 0-1 after
 * making it; which one it was follows from its state: bits that differ from
 * the last seen, else a control word (the counter waits for a count), else a
 * count. */
void audio_speaker_event(audio_t *a, uint64_t icount, uint8_t port61,
                         uint16_t reload, uint8_t mode, uint8_t null_count)
{
    audio_advance(a, icount);
    port61 &= 3;
    if (port61 == 3) a->speaker_kind = mode == 0 ? SP_SPEECH : SP_SOUND;
    if (port61 != a->spk_port61) {
        a->spk_port61 = port61;
        speaker_port61(&a->spk, icount, port61);
    } else if (null_count) speaker_control(&a->spk, icount, mode);
    else speaker_count(&a->spk, icount, reload);
}

uint64_t audio_next_frame(const audio_t *a) { return a->done - a->count; }

size_t audio_take(audio_t *a, int16_t *out, size_t max_frames)
{
    size_t n = 0;
    while (n < max_frames && a->count) {
        out[n * 2] = a->buf[a->head * 2];
        out[n * 2 + 1] = a->buf[a->head * 2 + 1];
        a->head = (a->head + 1) % BUF_FRAMES;
        a->count--;
        n++;
    }
    return n;
}
