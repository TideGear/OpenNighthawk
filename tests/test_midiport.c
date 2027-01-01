/* test_midiport.c - the MIDI port against a listener of its own inside this test: what the game sends must arrive whole and in order, and every channel must
 * fall silent at the end. Linux (ALSA's sequencer) and macOS (CoreMIDI); skipped (77) on Windows, which offers no virtual port, and where the system has no MIDI. */
#include "midiport.h"

#include <stdio.h>
#include <string.h>

#if defined(__linux__) && defined(__has_include)
#if __has_include(<alsa/asoundlib.h>) && defined(F117R_TEST_ALSA)
#define HAVE_LISTENER 1
#include <alsa/asoundlib.h>
#include <poll.h>
static snd_seq_t *in;
static snd_midi_event_t *coder;
static int listen_start(void)
{
    if (snd_seq_open(&in, "default", SND_SEQ_OPEN_INPUT, SND_SEQ_NONBLOCK) < 0) return 0;
    snd_seq_set_client_name(in, "Listener");
    snd_midi_event_new(1024, &coder);
    snd_midi_event_no_status(coder, 1);
    return snd_seq_create_simple_port(in, "In", SND_SEQ_PORT_CAP_WRITE | SND_SEQ_PORT_CAP_SUBS_WRITE, SND_SEQ_PORT_TYPE_MIDI_GENERIC) >= 0;
}
static size_t listen_read(uint8_t *out, size_t size, size_t want)
{
    size_t n = 0;
    for (int idle = 0; idle < 100 && n < want;) {
        snd_seq_event_t *e = NULL;
        if (snd_seq_event_input(in, &e) < 0 || !e) { poll(NULL, 0, 10); idle++; continue; }
        const long k = snd_midi_event_decode(coder, out + n, (long)(size - n), e);
        if (k > 0) { n += (size_t)k; idle = 0; }
    }
    return n;
}
#endif
#elif defined(__APPLE__) && defined(F117R_TEST_COREMIDI)
#define HAVE_LISTENER 1
#include <CoreMIDI/CoreMIDI.h>
#include <unistd.h>
static uint8_t heard[4096];
static volatile size_t nheard;
static void on_packets(const MIDIPacketList *l, void *a, void *b)
{
    const MIDIPacket *p = &l->packet[0];
    (void)a; (void)b;
    for (UInt32 i = 0; i < l->numPackets; i++, p = MIDIPacketNext(p))
        if (nheard + p->length <= sizeof heard) { memcpy(heard + nheard, p->data, p->length); nheard += p->length; }
}
static int listen_start(void)
{
    MIDIClientRef c = 0; MIDIEndpointRef e = 0;
    return MIDIClientCreate(CFSTR("Listener"), NULL, NULL, &c) == 0 && MIDIDestinationCreate(c, CFSTR("Listener"), on_packets, NULL, &e) == 0;
}
static size_t listen_read(uint8_t *out, size_t size, size_t want)
{
    for (int i = 0; i < 100 && nheard < want; i++) usleep(10000);
    const size_t n = nheard < size ? nheard : size;
    memcpy(out, heard, n);
    return n;
}
#endif

int main(void)
{
#ifndef HAVE_LISTENER
    char all[400];
    printf("skipped: no listener on this system; %d MIDI ports: %s\n", midiport_list(all, sizeof all), all);
    return 77;
#else
    static uint8_t got[4096], want[4096];
    uint8_t sysex[300];
    char what[200], all[600];
    size_t n = 0;
    int device = -1;
    if (!listen_start()) { printf("skipped: this system has no MIDI service\n"); return 77; }
    const int count = midiport_list(all, sizeof all);
    printf("%d ports: %s\n", count, all);
    for (int i = 0; i < count && device < 0; i++) {        /* the listener's number, whatever else this computer has */
        midiport *p = midiport_open(i, what, sizeof what);
        if (p && strstr(what, "Listener")) device = i;
        midiport_close(p);
    }
    if (device < 0) { printf("the listener is not in the list\n"); return 1; }
    while (listen_read(got, sizeof got, sizeof got)) {     /* what the closing above sent */
#ifdef __APPLE__
        nheard = 0;
#endif
    }
    midiport *p = midiport_open(device, what, sizeof what);
    printf("open: %s\n", what);
    if (!p) return 1;
    /* what RSOUND.117 sends: a program, a controller, a note, a bend, a Roland system-exclusive message; then a long one */
    static const uint8_t m[][9] = { { 2, 0xC1, 5 }, { 3, 0xB1, 7, 100 }, { 3, 0x91, 60, 90 }, { 3, 0xE1, 0x12, 0x34 }, { 3, 0x91, 60, 0 } };
    static const uint8_t roland[] = { 0xF0, 0x41, 0x10, 0x16, 0x12, 0x20, 0x00, 0x00, 0x48, 0x69, 0x0F, 0xF7 };
    int ok = 1;
    for (size_t i = 0; i < sizeof m / sizeof m[0]; i++) { ok &= midiport_send(p, m[i] + 1, m[i][0]); memcpy(want + n, m[i] + 1, m[i][0]); n += m[i][0]; }
    ok &= midiport_send(p, roland, sizeof roland); memcpy(want + n, roland, sizeof roland); n += sizeof roland;
    for (size_t i = 0; i < sizeof sysex; i++) sysex[i] = (uint8_t)(i * 7 & 0x7F);
    sysex[0] = 0xF0; sysex[sizeof sysex - 1] = 0xF7;
    ok &= midiport_send(p, sysex, sizeof sysex); memcpy(want + n, sysex, sizeof sysex); n += sizeof sysex;
    midiport_close(p);
    for (int ch = 0; ch < 16; ch++) { const uint8_t s[6] = { (uint8_t)(0xB0 | ch), 64, 0, (uint8_t)(0xB0 | ch), 123, 0 }; memcpy(want + n, s, 6); n += 6; }
    const size_t k = listen_read(got, sizeof got, n);
    if (!ok || k != n || memcmp(got, want, n)) {
        printf("sent %s; %zu bytes sent, %zu heard\n", ok ? "without an error" : "with an error", n, k);
        for (size_t i = 0; i < k && i < 64; i++) printf("%02X%s", got[i], got[i] == want[i] ? " " : "! ");
        printf("\n");
        return 1;
    }
    printf("all %zu bytes arrived in order\n", n);
    return 0;
#endif
}
