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

## Open

Found by reading VGAME, still to be tested:

- A laser-guided bomb may lock a target behind the jet from a stale depth value (`A3CE`-`A3F1`).
- The bomb bracket uses stale impact coordinates above 45 degrees of bank (`AD7D`, `AEA5`).
- A designated unlisted building held in record 0 may jump to the next thing hit (`B850`).
- A missile stays armed for two seconds after an air kill (`6F87`-`6FC5`).
- An AI aircraft's landing height comes from the field nearest the player (`6152`), its final approach mixes distance into the field flags (`5A66`), and the
  random patrol pick can be one past the object table (`5969`).
- The fuel projection leaves out the constant part of the burn (`90BD`), and a very large shortage draws a full bar (`9285`).
- The moving map jumps at the starting zoom (`84B7`).
- The target camera's horizon and the recon camera's picture overflow at long range (`BE36`, `BEC9`).
- The autopilot's height term overflows after losing more than 2,048 feet (`2285`).
- The event log stops at 255 entries (`4ABA`) and would drop the end-of-flight event. Position entries alone take about 2.3 hours to fill it. The effect in END is
  still to be read.
