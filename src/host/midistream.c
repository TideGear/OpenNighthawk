/* midistream.c - see midistream.h. */
#include "midistream.h"

#include <string.h>

void midistream_init(midistream *m)
{
    memset(m, 0, sizeof *m);
}

/* Data bytes after a channel status: two, except program change and
 * channel pressure. */
static unsigned channel_len(uint8_t status)
{
    const uint8_t kind = status & 0xF0u;
    return kind == 0xC0u || kind == 0xD0u ? 1u : 2u;
}

void midistream_byte(midistream *m, uint8_t b, midistream_fn out, void *user)
{
    if (b >= 0xF8u) {                        /* real time: goes straight out */
        out(user, &b, 1);
        return;
    }
    if (b == 0xF0u) {
        m->in_sysex = 1;
        m->nsysex = 0;
        m->sysex[m->nsysex++] = b;
        m->status = 0;                       /* SysEx cancels running status */
        return;
    }
    if (m->in_sysex) {
        if (b == 0xF7u || b >= 0x80u) {
            if (m->nsysex < MIDISTREAM_SYSEX_MAX) {
                m->sysex[m->nsysex++] = 0xF7u;
                out(user, m->sysex, m->nsysex);
            } else {
                m->dropped++;
            }
            m->in_sysex = 0;
            if (b == 0xF7u) return;
            /* A status byte ends the SysEx and starts its own message. */
        } else {
            if (m->nsysex < MIDISTREAM_SYSEX_MAX) m->sysex[m->nsysex++] = b;
            else m->nsysex = MIDISTREAM_SYSEX_MAX + 1u;
            return;
        }
    }
    if (b >= 0x80u) {
        if (b >= 0xF0u) {                    /* other system common: not used */
            m->status = 0;
            out(user, &b, 1);
            return;
        }
        m->status = b;
        m->have = 0;
        m->need = channel_len(b);
        return;
    }
    if (!m->status) return;                  /* data with no status: dropped */
    m->data[m->have++] = b;
    if (m->have == m->need) {
        uint8_t msg[3] = { m->status, m->data[0], m->data[1] };
        out(user, msg, 1u + m->need);
        m->have = 0;                         /* running status continues */
    }
}

void midi_levels_init(midi_levels *m)
{
    memset(m, 0, sizeof *m);
    memset(m->expression, 127, sizeof m->expression);
    memset(m->sent, 127, sizeof m->sent);
}

static void expression(midi_levels *m, int ch, int music, int effects, int force,
                       midistream_fn out, void *user)
{
    int gain = m->music[ch] ? music : effects;
    uint8_t value = (uint8_t)((m->expression[ch] * gain + 50) / 100);
    if (force || m->sent[ch] != value) {
        uint8_t cc[] = {(uint8_t)(0xb0 | ch), 11, value};
        out(user, cc, sizeof cc);
        m->sent[ch] = value;
    }
}

void midi_levels_update(midi_levels *m, int music, int effects, midistream_fn out, void *user)
{
    for (int ch = 0; ch < 16; ++ch)
        if (m->active[ch]) expression(m, ch, music, effects, 0, out, user);
}

void midi_levels_send(midi_levels *m, const uint8_t *msg, size_t len, int is_music,
                      int music, int effects, midistream_fn out, void *user)
{
    int ch = msg[0] & 15, type = msg[0] & 0xf0;
    if (len == 3 && type == 0x90 && msg[2]) {
        m->active[ch] = 1;
        m->music[ch] = is_music != 0;
        expression(m, ch, music, effects, 0, out, user);
    } else if (len == 3 && type == 0xb0 && msg[1] == 11) {
        m->expression[ch] = msg[2];
        expression(m, ch, music, effects, 1, out, user);
        return;
    }
    out(user, msg, len);
    if (len == 3 && type == 0xb0 && msg[1] == 121) {
        m->sent[ch] = m->expression[ch] = 127;
        if (m->active[ch]) expression(m, ch, music, effects, 0, out, user);
    }
}
