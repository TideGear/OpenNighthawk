# Gameplay code audit

Started 22 December 2026. The owner asked for every routine to be read line by line and every possible bug proven or disproven.
Nothing here is fixed or approved. The owner chooses fixes afterwards. Proven bugs are described in [bugs.md](bugs.md), from D117 on.
The earlier detection work is in [detection-audit.md](detection-audit.md).

**Coverage: complete on 22 December.** All 2,600 entries of the matched table are marked read in [code-read.tsv](code-read.tsv). Reading was
shared among several readers. Every candidate was traced again in `matched.c`, then tested where a test was possible.

**Double check, also 22 December.** The owner asked for the gaps to be checked again. About 80 routines marked clean were read again from
the original instructions: VGAME damage, hits, objectives, aircraft behaviour, landing aids and displays; START mission set-up, targets,
arming and roster; and all of END's remaining logic. That gave D157 and D158, and testing the untested leads gave D159 and D160. D145
turned out to be unreachable. Clean drawing, library and helper routines were not read a second time.

**Order:** VGAME, END, START, the small programs, then the sound drivers.

## Cleared leads

| Lead | Result |
|---|---|
| The landing objective might be logged again every 16 frames while stopped (`41F0`-`4206`) | No. `7594` refuses an objective already marked: the word `[9B34]` it tests includes `[9B35]`, where it sets the mark. Only the message repeats |
| Mission handover fields might differ between START, VGAME and END | Same order and sizes in all three (`4D5D`, START `5625`, END `0113`) |
| Shift-F8 might overflow when averaging two waypoints (`CE2B`) | No. Map coordinates stay below 32,768. The midpoint was right in 12 flights |
| The moving map might jump at the starting zoom (`84B7`) | Not in flight. Zoom 1 lasts under a tenth of a second at start-up, then it is 2, and zooming out stops at 2 (5 flights) |
| Copies of mission targets might be mis-marked from the start (`0F3D`) | The marked objects found in a new `strike` were listed sites, which are handled correctly |
| The debriefing's clock, replay and handover code (END `0010`-`206A`) | Read, nothing new. A full event log still ends properly |
| SETUP, MPS_LOGO, DSWAP, MGRAPHIC: other faults found by reading | In routines nothing calls, or without visible effect |
| A missile might destroy a second aircraft beside its kill (`6F87`-`6FC5`) | No. The second aircraft survived at gaps of 1, 6, 12 and 30 cells |
| A designated building held in record 0 might jump to the next thing hit (`B850`) | Not for bombs: four different unlisted buildings hit, record 0 did not move. The gun does move it (D159) |
| The title music might leave MT-32 notes stuck | Not in the recorded MIDI. The landing music does (D153) |
| ISOUND warning cut short after a tune (`019C:04DF`) | No. The tunes and the warnings that could collide belong to different programs, and the driver is reset between programs |
| Service ribbons might be given in the wrong order | No. All four tiers are right |
| The home-risk sum might overflow | No. It cannot reach the limit |
| START and END timer handlers might differ from VGAME's | No. Compared instruction by instruction, identical apart from addresses |
| Wreck marker on an air target (`C18F`) | No. The picture was the same with the ground target dead or alive (2 flights) |

## Real in the code, too small to matter

- With ground detail off, the target camera's horizon scale goes from +3 to -2 past 9,984 cells (`BE36`, measured). The forward camera's
  position wraps past 2,048 cells (`BEC9`), where little can be seen.
- An AI jet on final approach aims at a flat height, not a slope (`5A66`).
- Thrust drops at once (`24E4`), the out-of-fuel sound is asked for every frame (`1FA6`), and speed settles up to 9 knots short (`26FF`).
- A photo taken facing exactly away can pass the heading check (`A66A`), and ejecting at exactly 180 degrees of roll slips
  under the safe-ejection limit (`CD2D`). Both have the same cause as D114. Read, not run.
- START: a carrier can never be the first base chosen (`4239`), which no shipped world needs. Cancelling the dialog after a failed quiz keeps
  the old theatre (`623E`). A world file with 501 points would overflow (`7E88`).
- MGRAPHIC: text clipped at the left edge ignores colour codes it skips (`02B9`). Callers were not traced.
- END's secondary score arm for objective kind 2 reads the wrong index (`33D5`), but nothing reaches it.

## Not tested, with the reason

| Lead | Reason |
|---|---|
| Error exits other than the two in D160 (END `41CA`, `3F62`, SETUP, DSWAP `0754`, PLAYER `1476`) | Each needs its own failure. Ctrl+Break showed no fault in the cases run |
| MPS_LOGO waiting for ever when AdLib is not found | The test machine always has an AdLib |
| PLAYER: buffer wrap (`03FE`, `0738`), read errors ignored (`0B84`), a position read between its two halves (`0244`) | Needs a disk slower than the film, or an interrupt on one exact instruction |
| PLAYER leaving half an arrow key for the next program (`0696`) | Read only. The effect would be one stray character |
| F117.COM's error digit | Needs a DOS error while starting a program |
| ASOUND.LOG delays cut to 8 bits on fast machines (`00FE`) | The effect depends on a real AdLib card's timing |
| Sound Blaster speech one byte too long at a 64K boundary (`1BF0`) | At most one click, and only if the buffer crosses a boundary |
| RSOUND engine update race and engine volume from the caller (`124C`, `1098`, `1280`) | Needs an interrupt between two exact instructions. The volume lead was only read |
| Far trail alias, bisection and obstacle probe (`D9FE`, `130D:0577`, `1007`) | Read only. Judged unlikely to show |

## Code outside `matched.c`

- The keyboard handler (`1132:006C`) and timer handler (`1C9B`) of VGAME were read. The first gave D136.
- The START and END timer handlers (`8D0B`, `4BEF`) match VGAME's.
- The other 2,121 entries in the reference table were sorted by script. About 41.6 KB lies inside bodies already read. About 16.7 KB has
  no address in `matched.c`, of which 9.3 KB is not C library.
- The game-logic pieces of that 9.3 KB in VGAME, START and END were read, with nothing new. The rest is mostly drawing for other video
  modes and one-line jumps. The leftovers in the small programs and drivers were not each read.

## Game data

- Weapon ranges and types agree with the manual wherever its scan is legible. The effectiveness table could only be compared in part.
- All nine world files were parsed: no position out of range, no duplicate site, and every aircraft type exists.
- Two sites (Central Europe 20, North Cape 18) use radar 21, a long-range warning radar that `528D` deliberately keeps from launching.
