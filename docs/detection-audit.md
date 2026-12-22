# Detection audit

22 December 2026. The owner asked for every possible bug in the detection code to be proven or disproven. Original behaviour is
unchanged: nothing here is fixed or approved. Addresses are VGAME unless marked START. "Signature" is the number on the EMV
gauge.

**How it was checked.** Routines were read in `src/matched/matched.c`, in Ghidra decompiles and in disassembly. Behaviour was
tested by running the original DOS bytes in isolation, and by hidden replays of recorded flights, some with staged positions.
Staged runs show what can happen, not how often. The Amiga port is not used as evidence of intent (owner).

**Honest limit.** The detection core was read in `matched.c`. The later pass over the display, key and mission-generator
routines was read mainly in Ghidra and disassembly. Its findings were then checked against `matched.c`, along with the
description of each routine there, but those bodies were not read a second time line by line.

## Proven bugs

| ID | Bug | Favours |
|---|---|---|
| [D110](bugs.md#d110-expired-flares-and-chaff-keep-working) | Expired flares and chaff keep working; marker timers freeze | Player |
| [D111](bugs.md#d111-two-faults-once-the-frame-counter-passes-32767) | Aircraft stop scanning, and map pointers are zeroed, after about 32-36 minutes | Player |
| [D112](bugs.md#d112-infrared-missile-generations-are-swapped) | Infrared missile generations swapped | Both |
| [D113](bugs.md#d113-the-lockheed-gear-penalty-depends-on-unrelated-switches) | Lockheed gear penalty lost to unrelated switches | Player |
| [D114](bugs.md#d114-an-exact-half-turn-passes-angle-checks) | Exact half-turn | Enemy |
| [D115](bugs.md#d115-a-long-range-radar-return-can-overflow) | Long-range overflow | Enemy |
| [D116](bugs.md#d116-the-ground-scan-cooldown-wraps) | Scan cooldown wraps | Player |

Already logged and fixed before this audit: Q13a (no sensor, stale range and bearing), Q19 (Enemy Troops overlay), D1SLOT
(abandoned missiles).

## Probably bugs, intent not proven

| Behaviour | Evidence | Doubt |
|---|---|---|
| Friendly and neutral aircraft raise the enemy alarm (`654F`) | 16 friendly passes in recorded flights. In Vietnam an A-10 took the alarm from zero and readied 15 sites (staged). Ground sites skip this for neutrals at `5414` | The air path may have been left out on purpose |
| Aircraft with no radar lock on signature alone | `5582` returns nothing for them, then `63F2` still tests the sum | Same additive rule as everything else |
| Destroyed launchers keep guiding their missile (`71C8`, `71F8`) | Staged ground and air kills: the missile kept turning. Clearing the launcher's bit stopped it. Manual p. 79 says guidance needs continued tracking | Same in the ports |
| SA-14 infantry never fire | `5737` has no caller. Run directly it launched 59 of 59 times in a marked cell and 0 of 59 in an unmarked one. START thins the marked cells by difficulty (`4EE0`), and the briefing map draws them. The manual describes these ambushes | Cut on purpose or disconnected by accident. Restoring it makes the game harder |
| Aircraft keep awareness from their last flight | 2 of 54 recorded take-offs, both friendly | Small |
| START gives up after 20 tries when choosing an aircraft's base and keeps the last pick, even a friendly base or a SAM site (`4CDB`-`4D36`) | Simulated missions where a grounded fighter can never take off: Kuwait 4.4%, Central Europe 3.2%, Korea 0.7%, all others 0.2% or less | Not a detection fault |

## Not bugs, or not shown to be

| Lead | Result |
|---|---|
| Seacat boat identifying the player at 81 km | Inside its 200 km search range |
| Zero or negative return passing on a high signature | The sum is tested by design, in every version |
| Detection slightly past the listed range | Same rule |
| No terrain masking (D6) | Retired by the owner |
| High-altitude signature overflow | Largest product fits |
| Flare or chaff setting the missile's bearing to 1 | Steering is skipped in that case |
| Neutral sites' long-range missiles flying blind without an alarm | Same rule in every version checked |
| Aircraft outside their scan cone resetting the ground cooldown | Same in every version |
| Accelerated time ending early | Plausibly deliberate |
| A second alert only on Green and Regular when a site dies (`7586`) | Same in every version, intent unknown |
| Tu-95 has no radar although the manual lists one | Data mismatch in every version |
| Airbases store an aircraft type in the radar-awareness word | No stock airbase has a radar type |
| A second MiG-23 entry with no sensor | Never placed: `3ADA` always writes type 10 |
| IL-76 carrying AA-10 missiles (Central Europe, North Cape) | Data oddity. No launch shown |

## Not checked

- What D111's zeroed pointers look like close to the affected objects.
- Whether the IL-76 can fire. The two staged positions tried gave no launch.
- START outside the mission generator and briefing map, and END, for effects on detection.
- The Mac versions beyond the addresses compared.
- How often any staged fault happens to real players.

So this is not proof that no other bug exists.

## Evidence

Build: `VGAME.EXE` and `START.EXE` 473.04, repository at `33e14ab7`. The scripts, notes and results are in
`private/detection1222/` on the owner's PC (they contain game data and are not committed). `detection-notes.md` there is the
full log. Run from the repository root with `SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy`. The replay scripts also need
`angles.dll` beside them.

| Finding | Script |
|---|---|
| D110 | `marker-test.py`, `marker-timers.py`, `chaff-expired.py` |
| D111 scanning | `scan-schedule.py`, `frame-wrap.py ROUTE ADD` |
| D111 pointers | `overwrite.py ROUTE ADD`, `tiles.py ROUTE 0\|1` |
| D112 | `aspect-sweep.py`, `generation.py` |
| D113 | `gear-sweep.py`, `gear-id.py`, `lock-count.py` |
| D114, D115 | `overflow.py`, `seeker-angle.py` |
| D116 | `rollover-dos.py`, `timer-roll.py`, `quiet-gaps.py` |
| Destroyed launchers | `launcher-dos.py`, `launcher-loss.py`, `air-loss.py` |
| SA-14 | `sa14.py` |
| Aircraft awareness | `carry-run.py` |
