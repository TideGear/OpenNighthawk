# Gameplay code audit

Started 22 December 2026. The owner asked for every routine to be read line by line and every possible bug proven or disproven.
Nothing here is fixed or approved. The owner chooses fixes afterwards. Proven bugs are described in [bugs.md](bugs.md), from D117 on.
The earlier detection work is in [detection-audit.md](detection-audit.md).

**Coverage: complete on 22 December.** All 2,600 entries of the matched table are marked read in [code-read.tsv](code-read.tsv). Reading was
shared among several readers. Every candidate was traced again in `matched.c`, then tested where a test was possible.

**Double check, also 22 December.** The owner asked for the gaps to be checked again. About 80 routines marked clean were read again from
the original instructions: VGAME damage, hits, objectives, aircraft behaviour, landing aids and displays; START mission set-up, targets,
arming and roster; and all of END's remaining logic. That gave D157 and D158, and testing the untested leads gave D159 and D160. D145
turned out to be unreachable. The remaining clean routines were
then read again too, C library excepted: VGAME 304, START 130 (mission generator included), END 79, PLAYER 54, MPS_LOGO 37, DSWAP 36,
SETUP 29, every sound driver and F117.COM. That gave D161 and D162.

**Mac 2.3.2 comparison.** The Mac code has the same fault for D119 (`CODE13:00E94`), D122 (`CODE13:04DD8`), D123 (`CODE13:0548A`), D126
(`CODE12:0260E`), D130 (`CODE12:028DC`) and D142 (`CODE12:02C7A`). So the faults came over with the design; it does not make them
intended. For D119, which Mac key reaches it was not checked. D131 (`CODE13:019E0`), D133
(`CODE10:01214`) and D162 (`CODE11:01880`) are the same there too.

**How often.** The 28 recorded flights are scripted, so they cannot show how often players meet the staged bugs.

**Order:** VGAME, END, START, the small programs, then the sound drivers.

## Overlap with our existing fixes

All 39 fixes on by default were compared with D110 to D164. No fix sits on the same instruction as a recommended new one.

| Existing fix | New bug | Relation |
|---|---|---|
| Q21 | D144 | Same fault. Q21's own fix is wrong and needs correcting |
| Q11 (retired) | D162 | Same cause. Only a narrow fix is safe |
| D1SLOT | D122, D110 | Makes D122 worse: launchers refire at once after each cancelled missile |
| D1REAL | D111, D127, D129 | S is always 15: D111 comes after 36 minutes, stalls are at their harshest, and the wait after parking is always missing |
| D12 | D147 | Fixes the best score, not the medal |
| Q16 | D152 | Same kind of fault in the same driver; Q16 does not cover it |
| D34 | D134 | Neighbouring code. A D134 fix must cover D34's extra records |
| Q12 | D124, D159 | Same cannon routine. Q12 does not change D124 (13 destroyed either way) |
| D5 | D119, D146 | D119 can make a drop miss its deadline; the message fault is separate |
| Q4 | D138 | Same kind of fault: Q4 covers VGAME only |
| Q14 | D119 | "Time expired" can appear early if the clock was moved |

D1PROX, D1TTL and D1ACCEL make enemy missiles more dangerous, and so would fixing D110, D112 or D117. Test those together for difficulty.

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
| Film damaged by a slow disk (PLAYER `03FE`, `0738`) | No. Reads slowed by up to 1.5 s each: the film pauses (98.9 s became 167.8 s), and all 21 still pictures matched |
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
- RSOUND engine messages are not protected from the timer (`124C`): with a port busy 320 microseconds per byte, 1 engine message in about 860 was cut in 60 s (`landing`, `strike`); none with an instant port. The next frame repairs it.
- RSOUND engine volume taken from the caller (`1098`, `1280`): one frame at most. Read, not run.
- Far trail alias, bisection and obstacle probe (`D9FE`, `130D:0577`, `1007`): one pixel at most. Read, not run.
- PLAYER position read between its two halves (`0244`): about 1 film in 2,500, one bad frame. Worked out, not run.
- END's fade waits on the BIOS clock (`1708`): never ends if it starts in the last 0.2 s before midnight. Read, not run.
- Sound drivers set the DOS clock from the PC's clock after speech: could leave the date a day behind if that happens exactly at midnight. Read, not run.

## Not tested, with the reason

| Lead | Reason |
|---|---|
| Error exits with a full or failing disk | Missing files were tried in END, DSWAP and SETUP (D160). A full or failing disk cannot be staged here |
| PLAYER ignoring disk read errors (`0B84`) | Needs a failing disk |
| PLAYER leaving half an arrow key for the next program (`0696`) | Read only. The effect would be one stray character |
| F117.COM's error digit | Needs a DOS error while starting a program |
| ASOUND.LOG delays cut to 8 bits on fast machines (`00FE`) | Needs a real AdLib card. If it made detection fail, D161 would follow |
| Sound Blaster speech one byte too long at a 64K boundary (`1BF0`) | At most one click, and only if the buffer crosses a boundary |

## Code outside `matched.c`

- The keyboard handler (`1132:006C`) and timer handler (`1C9B`) of VGAME were read. The first gave D136.
- The START and END timer handlers (`8D0B`, `4BEF`) match VGAME's.
- The other 2,121 entries in the reference table were sorted by script. About 41.6 KB lies inside bodies already read. About 16.7 KB has
  no address in `matched.c`, of which 9.3 KB is not C library.
- The game-logic pieces of that 9.3 KB in VGAME, START and END were read, with nothing new. The rest is mostly drawing for other video
  modes and one-line jumps. The leftovers in the small programs and drivers were read later the
  same day, with nothing new.

## Game data

- Weapon ranges and types agree with the manual wherever its scan is legible. The effectiveness chart (p. 139) was
  read in full from the page picture. The table follows it closely, apart from D163, and the cannon rates 1 to 2 lower than printed against most targets. The
  supply crate shares the cannon's row, but `6D31` skips the damage code for it, so D5 cannot make a crate destroy anything.
- All nine world files were parsed: no position out of range, no duplicate site, and every aircraft type exists.
- Two sites (Central Europe 20, North Cape 18) use radar 21, a long-range warning radar that `528D` deliberately keeps from launching.
