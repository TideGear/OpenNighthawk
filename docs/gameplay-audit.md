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

## Open

- The event log stops at 255 entries (`4ABA`) and would drop the end-of-flight event. Position entries alone take about 2.3 hours to fill it. The effect in END is
  still to be read.
