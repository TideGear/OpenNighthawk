# Gameplay code audit

Started 22 December 2026. The owner asked for every routine to be read line by line and every possible bug proven or disproven.
Nothing here is fixed or approved. The owner chooses fixes afterwards. Proven bugs are described in [bugs.md](bugs.md), from D117 on.
The earlier detection work is in [detection-audit.md](detection-audit.md).

**Coverage** is tracked per routine in [code-read.tsv](code-read.tsv): 2,600 entries of the matched table. "Read" means the whole body
was read. Reading is shared among several readers. Every candidate is then traced again in `matched.c` and tested before it is logged.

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

## Open

- The bomb bracket uses stale impact coordinates above 45 degrees of bank (`AD7D`, `AEA5`).
- A designated unlisted building held in record 0 may jump to the next thing hit (`B850`).
- A missile stays armed for two seconds after an air kill (`6F87`-`6FC5`).
- An AI aircraft's landing height comes from the field nearest the player (`6152`), and its final approach mixes distance into the field flags (`5A66`).
- A very large fuel shortage draws a full bar (`9285`).
- With ground detail off, the target camera's horizon and the recon camera's picture overflow at long range (`BE36`, `BEC9`).
- The event log stops at 255 entries (`4ABA`). Without the end-of-flight entry END keeps a negative score and skips the ejection scaling (`3059`, `35E3`).
- START: the last site box on the briefing map ignores clicks (`0FF7`); the identification quiz can leave the right answer out (`057E`).
- END: a points medal hides a Purple Heart (`2476`); Alt+Q then N may make report text print over old text (`3E61`); a captured pilot can be promoted on mission 99 (`2B85`).
- END, SETUP, DSWAP, PLAYER and MPS_LOGO: error exits leave the timer or Ctrl+Break hooked.
- PLAYER: a buffer wrap while the disk is behind may show one bad frame (`03FE`).
- Sound: AdLib crash and explosion sounds never vary (`01B6:0876`, `085F`); a speaker warning after a tune may be cut short (ISOUND `019C:04DF`).
- Code outside `matched.c` still to be read.
