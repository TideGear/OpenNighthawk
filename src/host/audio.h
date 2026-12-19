/* audio.h - AdLib, PC speaker and optional Munt on the machine's clock.
 *
 * Every register write and speaker change arrives with the icount it
 * happened at. Rendering advances to that moment before applying it, so a
 * write lands on the sample its emulated time corresponds to - which is
 * what lets the AdLib driver's digitised speech (one OPL write per sample at
 * 7955 Hz, paced by PIT counter 2) come out as it did on the card. The PC
 * speaker is run from counter 2's writes by speaker.c.
 */
#ifndef F117R_AUDIO_H
#define F117R_AUDIO_H

#include "machine.h"

#include <stddef.h>
#include <stdint.h>

#include "soundpolicy.h"
typedef struct audio audio_t;
void audio_set_levels(audio_t *a, const int levels[SP_KINDS]);
/* The gain of each source in percent (100: as the original mixes it), on top of the levels above, which are by kind of sound:
 * the AdLib chip with its speech DAC, Munt, and the PC speaker. The sum saturates. */
void audio_set_source_gains(audio_t *a, int adlib, int roland, int speaker);
void audio_opl_voice(audio_t *a, uint64_t icount, uint8_t reg, uint8_t val, sp_kind kind);
void audio_speaker_music(audio_t *a, int music);

/* GOG DOSBox's configured OPL/mixer rate. Output is stereo int16. */
#define AUDIO_RATE 44100

/* Absolute sample-frame index at the head of the output queue (diagnostics). */
uint64_t audio_next_frame(const audio_t *a);
typedef enum { AUDIO_OPL_DBOPL, AUDIO_OPL_NUKED } audio_opl_backend;

audio_t *audio_create(uint64_t ips);
audio_t *audio_create_backend(uint64_t ips, audio_opl_backend backend);
void     audio_destroy(audio_t *a);
void     audio_opl_write(audio_t *a, uint64_t icount, uint8_t reg, uint8_t val);
void     audio_speaker(audio_t *a, const machine_t *m, uint64_t icount);
/* One change to counter 2 or port 61h as the machine reports it: the state
 * after it (port 61h bits 0-1, counter 2's count, mode and null-count flag). */
void     audio_speaker_event(audio_t *a, uint64_t icount, uint8_t port61,
                             uint16_t reload, uint8_t mode, uint8_t null_count);
/* The speaker model (speaker.h: 0 realsound, the default; 1 pwm). Choose it
 * before the first speaker change; returns zero otherwise. */
int      audio_set_speaker_model(audio_t *a, int model);
/* R103: AdLib speech. With no Sound Blaster, ASOUND.117 plays digitized speech
 * on OPL channel 0 (frequency 0, key-on, one carrier level per sample), far
 * quieter than the Sound Blaster DAC it uses when one is present. On (the
 * default), those levels are decoded back to the 8-bit samples and played as
 * a DAC would; the carrier is held silent. Off plays them on the OPL. */
void     audio_set_speech_dac(audio_t *a, int mode);   /* 0 opl, 1 dac (the driver's own samples), 2 dac-levels */
void     audio_speech_source(audio_t *a, uint8_t sample);   /* R118: the sample byte behind the next OPL write */
void     audio_set_speech_pitch(audio_t *a, int on);         /* D107: DAC speech played at 7,552 samples a second */
/* Enable before rendering starts. Returns zero with a diagnostic on failure. */
int      audio_enable_mt32(audio_t *a, const char *control, const char *pcm,
                           char *error, size_t error_size);
/* Returns zero if the enabled backend rejects a message. */
/* When parsing on the host, advance at each byte and deliver complete messages. */
void audio_midi_advance(audio_t *a, uint64_t icount);
int audio_midi_message(audio_t *a, const uint8_t *msg, size_t len);
int      audio_midi_byte(audio_t *a, uint64_t icount, uint8_t byte);
/* Render everything up to icount into the internal buffer. */
void     audio_advance(audio_t *a, uint64_t icount);
/* Take rendered frames (stereo pairs); returns how many. */
size_t   audio_take(audio_t *a, int16_t *out, size_t max_frames);

#endif
