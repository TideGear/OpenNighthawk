/* midiport.c - see midiport.h. */
#include "midiport.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void list_add(char *out, size_t size, int n, const char *name)
{
    const size_t at = strlen(out);
    if (at < size) snprintf(out + at, size - at, "%s%d %s", n ? ", " : "", n, name);
}

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <mmsystem.h>

struct midiport { HMIDIOUT out; };

int midiport_list(char *out, size_t size)
{
    const UINT n = midiOutGetNumDevs();
    if (size) out[0] = 0;
    for (UINT i = 0; i < n; i++) {
        MIDIOUTCAPSA c;
        memset(&c, 0, sizeof c);
        midiOutGetDevCapsA(i, &c, sizeof c);
        list_add(out, size, (int)i, c.szPname);
    }
    return (int)n;
}

midiport *midiport_open(int device, char *what, size_t size)
{
    const UINT id = device < 0 ? MIDI_MAPPER : (UINT)device;
    MIDIOUTCAPSA c;
    midiport *p = (midiport *)calloc(1, sizeof *p);
    memset(&c, 0, sizeof c);
    if (!p || midiOutOpen(&p->out, id, 0, 0, CALLBACK_NULL) != MMSYSERR_NOERROR) { snprintf(what, size, "Windows did not open the MIDI device"); free(p); return NULL; }
    snprintf(what, size, "%s", midiOutGetDevCapsA(id, &c, sizeof c) == MMSYSERR_NOERROR ? c.szPname : "Windows' MIDI device");
    return p;
}

int midiport_send(midiport *p, const uint8_t *msg, size_t len)
{
    if (!p || !len) return 0;
    if (msg[0] == 0xF0) {
        MIDIHDR hdr;
        memset(&hdr, 0, sizeof hdr);
        hdr.lpData = (LPSTR)msg;
        hdr.dwBufferLength = (DWORD)len;
        if (midiOutPrepareHeader(p->out, &hdr, sizeof hdr) != MMSYSERR_NOERROR) return 0;
        const int ok = midiOutLongMsg(p->out, &hdr, sizeof hdr) == MMSYSERR_NOERROR;
        while (ok && !(hdr.dwFlags & MHDR_DONE)) Sleep(0);
        midiOutUnprepareHeader(p->out, &hdr, sizeof hdr);
        return ok;
    }
    DWORD word = msg[0];
    if (len > 1) word |= (DWORD)msg[1] << 8;
    if (len > 2) word |= (DWORD)msg[2] << 16;
    return midiOutShortMsg(p->out, word) == MMSYSERR_NOERROR;
}

void midiport_close(midiport *p)
{
    if (!p) return;
    midiOutReset(p->out);
    midiOutClose(p->out);
    free(p);
}

#else
#include <dlfcn.h>

/* Every note off and the pedals up, as Windows' midiOutReset does. */
static void silence(midiport *p)
{
    for (int ch = 0; ch < 16; ch++) {
        const uint8_t pedal[3] = { (uint8_t)(0xB0 | ch), 64, 0 }, off[3] = { (uint8_t)(0xB0 | ch), 123, 0 };
        midiport_send(p, pedal, 3);
        midiport_send(p, off, 3);
    }
}

#ifdef __APPLE__
/* CoreMIDI, declared from Apple's published headers: the game is also compiled where those are not at hand. */
typedef const void *cf;
typedef uint32_t mref;
#pragma pack(push, 4)
typedef struct { uint32_t count; uint64_t when; uint16_t length; uint8_t data[1026]; } packets;    /* a MIDIPacketList of one packet */
#pragma pack(pop)
static struct {
    int state;
    cf (*string)(cf, const char *, uint32_t);
    unsigned char (*text)(cf, char *, long, uint32_t);
    void (*release)(cf);
    int32_t (*client)(cf, void *, void *, mref *);
    int32_t (*client_end)(mref);
    int32_t (*port)(mref, cf, mref *);
    unsigned long (*count)(void);
    mref (*at)(unsigned long);
    int32_t (*send)(mref, mref, const packets *);
    int32_t (*name)(mref, cf, cf *);
    const cf *display_name;
} M;
#define UTF8 0x08000100u

struct midiport { mref client, port, to; };

static int load(void)
{
    if (M.state) return M.state > 0;
    void *c = dlopen("/System/Library/Frameworks/CoreFoundation.framework/CoreFoundation", RTLD_NOW);
    void *m = dlopen("/System/Library/Frameworks/CoreMIDI.framework/CoreMIDI", RTLD_NOW);
#define GET(f, from, symbol) *(void **)(void *)&M.f = from ? dlsym(from, symbol) : NULL
    GET(string, c, "CFStringCreateWithCString"); GET(text, c, "CFStringGetCString"); GET(release, c, "CFRelease");
    GET(client, m, "MIDIClientCreate"); GET(client_end, m, "MIDIClientDispose"); GET(port, m, "MIDIOutputPortCreate"); GET(count, m, "MIDIGetNumberOfDestinations");
    GET(at, m, "MIDIGetDestination"); GET(send, m, "MIDISend"); GET(name, m, "MIDIObjectGetStringProperty"); GET(display_name, m, "kMIDIPropertyDisplayName");
#undef GET
    M.state = M.string && M.text && M.release && M.client && M.client_end && M.port && M.count && M.at && M.send && M.name && M.display_name ? 1 : -1;
    return M.state > 0;
}

static void port_name(mref to, char *out, size_t size)
{
    cf s = NULL;
    snprintf(out, size, "MIDI port");
    if (M.name(to, *M.display_name, &s) == 0 && s) { if (!M.text(s, out, (long)size, UTF8)) snprintf(out, size, "MIDI port"); M.release(s); }
}

int midiport_list(char *out, size_t size)
{
    if (size) out[0] = 0;
    if (!load()) return 0;
    const int n = (int)M.count();
    for (int i = 0; i < n; i++) { char name[128]; port_name(M.at((unsigned long)i), name, sizeof name); list_add(out, size, i, name); }
    return n;
}

midiport *midiport_open(int device, char *what, size_t size)
{
    if (!load()) { snprintf(what, size, "CoreMIDI did not load"); return NULL; }
    midiport *p = (midiport *)calloc(1, sizeof *p);
    cf name = M.string(NULL, "OpenNighthawk", UTF8);
    const int made = p && name && M.client(name, NULL, NULL, &p->client) == 0 && M.port(p->client, name, &p->port) == 0;
    if (name) M.release(name);
    const unsigned long n = made ? M.count() : 0, k = device < 0 ? 0 : (unsigned long)device;
    if (k < n) { p->to = M.at(k); port_name(p->to, what, size); return p; }
    snprintf(what, size, !made ? "macOS did not open its MIDI" : n ? "there is no MIDI port with this number" : "no MIDI port is connected");
    if (p && p->client) M.client_end(p->client);
    free(p);
    return NULL;
}

int midiport_send(midiport *p, const uint8_t *msg, size_t len)
{
    packets k;
    if (!p || !len || len > sizeof k.data) return 0;
    k.count = 1; k.when = 0; k.length = (uint16_t)len;
    memcpy(k.data, msg, len);
    return M.send(p->port, p->to, &k) == 0;
}

void midiport_close(midiport *p)
{
    if (!p) return;
    silence(p);
    M.client_end(p->client);
    free(p);
}

#else
/* ALSA's sequencer, where sound cards, USB interfaces and software synthesizers all appear. Declared from its published headers, so building the game
 * needs no ALSA files beyond SDL's. */
typedef struct { uint8_t type, flags; int8_t tag; uint8_t queue; uint32_t time[2]; uint8_t from_client, from_port, to_client, to_port; uint32_t data[3]; } seq_event;
typedef char seq_event_is_28_bytes[sizeof(seq_event) == 28 ? 1 : -1];
enum { CAN_WRITE = 1 << 1, CAN_SUBS_WRITE = 1 << 6, CAN_READ = 1 << 0, CAN_SUBS_READ = 1 << 5, TYPE_GENERIC = 1 << 1, TYPE_APPLICATION = 1 << 20, DIRECT = 253, TO_SUBSCRIBERS = 254, ANY_PORT = 253 };
static struct {
    int state;
    int (*open)(void **, const char *, int, int), (*close)(void *), (*set_name)(void *, const char *), (*own_id)(void *);
    int (*make_port)(void *, const char *, unsigned, unsigned), (*connect)(void *, int, int, int), (*output)(void *, seq_event *);
    int (*client_new)(void **), (*port_new)(void **), (*next_client)(void *, void *), (*next_port)(void *, void *);
    void (*client_free)(void *), (*port_free)(void *), (*client_set)(void *, int), (*port_set_client)(void *, int), (*port_set_port)(void *, int);
    int (*client_id)(const void *), (*port_id)(const void *);
    const char *(*client_name)(void *), *(*port_name)(const void *);
    unsigned (*port_caps)(const void *);
    int (*coder_new)(size_t, void **);
    void (*coder_free)(void *);
    long (*encode)(void *, const unsigned char *, long, seq_event *);
    void *(*error_handler)(void *);
} A;

struct midiport { void *seq, *coder; int port; };

static void quiet(const char *file, int line, const char *function, int err, const char *format, ...) { (void)file; (void)line; (void)function; (void)err; (void)format; }

static int load(void)
{
    if (A.state) return A.state > 0;
    void *l = dlopen("libasound.so.2", RTLD_NOW);
#define GET(f, symbol) *(void **)(void *)&A.f = l ? dlsym(l, symbol) : NULL
    GET(open, "snd_seq_open"); GET(close, "snd_seq_close"); GET(set_name, "snd_seq_set_client_name"); GET(own_id, "snd_seq_client_id");
    GET(make_port, "snd_seq_create_simple_port"); GET(connect, "snd_seq_connect_to"); GET(output, "snd_seq_event_output_direct");
    GET(client_new, "snd_seq_client_info_malloc"); GET(port_new, "snd_seq_port_info_malloc"); GET(next_client, "snd_seq_query_next_client"); GET(next_port, "snd_seq_query_next_port");
    GET(client_free, "snd_seq_client_info_free"); GET(port_free, "snd_seq_port_info_free"); GET(client_set, "snd_seq_client_info_set_client");
    GET(port_set_client, "snd_seq_port_info_set_client"); GET(port_set_port, "snd_seq_port_info_set_port");
    GET(client_id, "snd_seq_client_info_get_client"); GET(port_id, "snd_seq_port_info_get_port");
    GET(client_name, "snd_seq_client_info_get_name"); GET(port_name, "snd_seq_port_info_get_name"); GET(port_caps, "snd_seq_port_info_get_capability");
    GET(coder_new, "snd_midi_event_new"); GET(coder_free, "snd_midi_event_free"); GET(encode, "snd_midi_event_encode"); GET(error_handler, "snd_lib_error_set_handler");
#undef GET
    A.state = A.open && A.close && A.set_name && A.own_id && A.make_port && A.connect && A.output && A.client_new && A.port_new && A.next_client && A.next_port &&
              A.client_free && A.port_free && A.client_set && A.port_set_client && A.port_set_port && A.client_id && A.port_id && A.client_name && A.port_name &&
              A.port_caps && A.coder_new && A.coder_free && A.encode ? 1 : -1;
    if (A.state > 0 && A.error_handler) { void (*q)(const char *, int, const char *, int, const char *, ...) = quiet; void *h; memcpy(&h, &q, sizeof h); A.error_handler(h); }   /* we say it ourselves */
    return A.state > 0;
}

/* The ports another program or device listens on, without ALSA's own (client 0) and its "Midi Through", which plays nothing. want -1 only counts;
 * list, when given, gets every name. Returns how many there are. */
static int ports(void *seq, int want, int *client, int *port, char *name, size_t name_size, char *list, size_t list_size)
{
    void *c = NULL, *q = NULL;
    int n = 0;
    if (A.client_new(&c) < 0 || A.port_new(&q) < 0) { if (c) A.client_free(c); return 0; }
    A.client_set(c, -1);
    while (A.next_client(seq, c) >= 0) {
        const int id = A.client_id(c);
        const char *cn = A.client_name(c);
        if (!id || id == A.own_id(seq) || (cn && !strcmp(cn, "Midi Through"))) continue;
        A.port_set_client(q, id);
        A.port_set_port(q, -1);
        while (A.next_port(seq, q) >= 0) {
            char full[160];
            const char *pn = A.port_name(q);
            if ((A.port_caps(q) & (CAN_WRITE | CAN_SUBS_WRITE)) != (CAN_WRITE | CAN_SUBS_WRITE)) continue;
            snprintf(full, sizeof full, "%s: %s", cn ? cn : "?", pn ? pn : "?");
            if (list) list_add(list, list_size, n, full);
            if (n == want) { *client = id; *port = A.port_id(q); snprintf(name, name_size, "%s", full); }
            n++;
        }
    }
    A.client_free(c);
    A.port_free(q);
    return n;
}

int midiport_list(char *out, size_t size)
{
    void *seq = NULL;
    if (size) out[0] = 0;
    if (!load() || A.open(&seq, "default", 1, 0) < 0) return 0;
    const int n = ports(seq, -1, NULL, NULL, NULL, 0, out, size);
    A.close(seq);
    return n;
}

midiport *midiport_open(int device, char *what, size_t size)
{
    int client = 0, port = 0;
    const char *why = "ALSA's library (libasound) is not installed";
    midiport *p = NULL;
    if (load() && (p = (midiport *)calloc(1, sizeof *p)) != NULL) {
        why = "this Linux has no ALSA sequencer (the kernel module snd-seq)";
        if (A.open(&p->seq, "default", 1, 0) >= 0) {
            const int want = device < 0 ? 0 : device;
            A.set_name(p->seq, "OpenNighthawk");
            const int n = ports(p->seq, want, &client, &port, what, size, NULL, 0);
            why = n ? "there is no MIDI port with this number" : "no MIDI port or synthesizer is connected";
            if (want < n) {
                why = "ALSA did not connect to the MIDI port";
                p->port = A.make_port(p->seq, "Roland", CAN_READ | CAN_SUBS_READ, TYPE_GENERIC | TYPE_APPLICATION);
                if (p->port >= 0 && A.coder_new(1024, &p->coder) >= 0 && A.connect(p->seq, p->port, client, port) >= 0) return p;
            }
        } else p->seq = NULL;
    }
    snprintf(what, size, "%s", why);
    if (p) { if (p->coder) A.coder_free(p->coder); if (p->seq) A.close(p->seq); free(p); }
    return NULL;
}

int midiport_send(midiport *p, const uint8_t *msg, size_t len)
{
    seq_event e;
    if (!p || !len) return 0;
    memset(&e, 0, sizeof e);
    if (A.encode(p->coder, msg, (long)len, &e) != (long)len || e.type == 255) return 0;      /* 255: not a whole message */
    e.queue = DIRECT;
    e.from_port = (uint8_t)p->port;
    e.to_client = TO_SUBSCRIBERS; e.to_port = ANY_PORT;
    return A.output(p->seq, &e) >= 0;
}

void midiport_close(midiport *p)
{
    if (!p) return;
    silence(p);
    A.coder_free(p->coder);
    A.close(p->seq);
    free(p);
}
#endif
#endif
