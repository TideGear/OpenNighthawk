/* midiport.h - a real MIDI port for the Roland music (--roland windows or port, --midi N): Windows' MIDI, ALSA's sequencer on Linux, CoreMIDI on macOS.
 * The system's library is loaded when a port is opened, so a player who never asks for one never needs it. One thread uses a port at a time. */
#ifndef F117R_MIDIPORT_H
#define F117R_MIDIPORT_H

#include <stddef.h>
#include <stdint.h>

typedef struct midiport midiport;

/* device: a number from the list below, or -1 for the system's own choice (Linux and macOS: the first port). NULL on failure. what gets the port's
 * name, or why there is none. */
midiport *midiport_open(int device, char *what, size_t size);
/* One whole message, status byte first; a system-exclusive one ends with F7. Returns 0 when the system refused it. */
int midiport_send(midiport *p, const uint8_t *msg, size_t len);
/* Silences every channel first. */
void midiport_close(midiport *p);
/* "0 Name, 1 Name": the ports there are, for the log. Returns how many. */
int midiport_list(char *out, size_t size);

#endif
