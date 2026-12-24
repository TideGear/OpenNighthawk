# Detection audit

22 December 2026. The owner asked for every possible bug in the detection code to be proven or disproven. D110 to D116 are
fixed by [wave 1](bugs.md#how-wave-1-is-fixed) of the [fix plan](fix-plan.md). Addresses are VGAME unless marked START. "Signature" is the number on the EMV
gauge.

**How it was checked.** Routines were read in `src/matched/matched.c`, in Ghidra decompiles and in disassembly. Behaviour was
tested by running the original DOS bytes in isolation, and by hidden replays of recorded flights, some with staged positions.
Staged runs show what can happen, not how often. The Amiga port is not used as evidence of intent (owner).

**Coverage.** All 47 routines of the display, key, frame-update and mission-generator pass, and the detection core, have now
been read line by line in `matched.c`. The second reading confirmed the detection findings. It also turned up four gameplay
bugs outside detection, listed below.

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

Found in the same read, outside detection:

| ID | Bug | Favours |
|---|---|---|
| [D117](bugs.md#d117-enemy-cannon-shots-last-one-frame) | Enemy cannon shots last one frame | Player |
| [D118](bugs.md#d118-gunfire-counts-only-when-it-is-on-screen) | Gunfire counts only when it is on screen | Both |
| [D119](bugs.md#d119-home-and-end-move-the-mission-clock) | Home and End move the mission clock | Both |
| [D120](bugs.md#d120-the-autopilot-depends-on-the-view) | Autopilot bearing and waypoint depend on the view | Neither |

Already logged and fixed before this audit: Q13a (no sensor, stale range and bearing), Q19 (Enemy Troops overlay), D1SLOT
(abandoned missiles).

## First filed as "probably bugs"

The owner approved D169, D170, D172, D174 and SA-14 on 22-23 December, and left D171 as it is.

| Behaviour | Evidence | Doubt |
|---|---|---|
| [D169](bugs.md#d169-friendly-aircraft-give-you-away): friendly and neutral aircraft raise the enemy alarm (`654F`) | 16 friendly passes in recorded flights. In Vietnam an A-10 took the alarm from zero and readied 15 sites (staged). Ground sites skip this for neutrals at `5414` | The air path may have been left out on purpose |
| [D170](bugs.md#d170-detection-without-a-signal): detection without a signal. Aircraft with no radar, every radar over zero-strength squares, and radars past their range | The sum is tested without asking for a signal. At EMV 100 a radar reaches exactly its listed range | Settled 23 Dec: the manual (p. 49) needs the two bars to overlap |
| [D174](bugs.md#d174-a-destroyed-launcher-goes-on-guiding): destroyed launchers keep guiding their missile (`71C8`, `71F8`) | Staged ground and air kills: the missile kept turning. Clearing the launcher's bit stopped it. Manual p. 79 says guidance needs continued tracking. Heat-seekers get the same check by mistake: D168 | Same in the ports |
| SA-14 infantry never fire ([restored](bugs.md#sa-14-infantry-missiles-never-fire) on 23 December, `--fix SA14`) | `5737` has no caller. Run directly it launched 59 of 59 times in a marked cell and 0 of 59 in an unmarked one. START thins the marked cells by difficulty (`4EE0`), and the briefing map draws them. The manual describes these ambushes | Cut on purpose or disconnected by accident. Restoring it makes the game harder |
| [D171](bugs.md#d171-awareness-survives-a-landing): aircraft keep awareness from their last flight | 2 of 54 recorded take-offs, both friendly | Small |
| [D172](bugs.md#d172-a-fighter-can-be-given-a-base-it-cannot-use): START gives up after 21 tries when choosing an aircraft's base and keeps the last pick, even a friendly base or a SAM site (`4CDB`-`4D36`) | Simulated missions where a grounded fighter can never take off: Kuwait 4.4%, Central Europe 3.2%, Korea 0.7%, all others 0.2% or less | Not a detection fault |

## Not bugs, or not shown to be

| Lead | Result |
|---|---|
| Seacat boat identifying the player at 81 km | Inside its 200 km search range |
| No terrain masking (D6) | Retired by the owner |
| High-altitude signature overflow | Largest product fits |
| Flare or chaff setting the missile's bearing to 1 | Steering is skipped in that case |
| Neutral sites' long-range missiles flying blind without an alarm | Same rule in every version checked |
| Aircraft outside their scan cone resetting the ground cooldown | Same in every version |
| Accelerated time ending early | Plausibly deliberate |
| A second alert only on Green and Regular when a site dies (`7586`), fixed as [D187](bugs.md#d187-ground-targets-raise-the-alarm-on-the-easy-levels-only) | Same in every DOS version and on the Mac. The manual (page 24) says a destroyed target "certainly" alerts the enemy, at no level in particular: [question 1](gameplay-audit.md#what-it-has-found-so-far), R128 |
| Tu-95 has no radar although the manual lists one | Data mismatch in every version. Given one on 23 Dec (D177R) |
| Airbases store an aircraft type in the radar-awareness word | No stock airbase has a radar type |
| A second MiG-23 entry with no sensor | Never placed: `3ADA` always writes type 10 |
| IL-76 carrying AA-10 missiles (Central Europe, North Cape) | Data oddity, but the code would fire them: see below |

## What gives you away (23 December)

Every write of the alarm was read, for the owner's questions about shooting down a target unseen.

- **Full alarm (`56BB`).** Called when a ground site (`542F`) or an aircraft (`654F`) has found you, when a ground site is destroyed (`758D`; without D187 on Green or Regular only), and by the unused infantry missiles (`584B`).
- **What the alarm does.** It lasts 250 seconds (`[B2B2]` into `[3D90]`) and marks one place, which does not follow the jet. Fighters in the air fly there; escorts and those tied to a field only in the first 50 seconds (`63A2`-`63A8`), when parked fighters in reach may also take off (`62E6`-`6351`). Ground radars get a minimum alertness of 16 x (opponents + tension - 1) (`56FD`-`5722`). Everyone still has to find the jet. Hunting fighters fly to that place, or to a decoy while one is out (`63B4`-`63D5`). Measured on four flights on Regular: one to three fighters came, and up to about two more radars switched on in the next 40 seconds.
- **A decoy** runs 72, 56, 40 or 24 seconds from Green to Elite (`469A`). Meanwhile a ground site cannot raise the alarm (`5421`), and an alarm raised by an aircraft or a destroyed site is noted at the decoy's place (`56C6`).
- **A radar switched off for repairs** (flag 80h) stands and turns like a working one, but shows no mark, arcs or meter bar and cannot find you (staged beside the same radar switched on).
- **Search point (`701F`).** A missile of yours that hits a ground target puts the mark at the place of the hit, over the one just set at the jet, and starts the same 250 seconds, whether or not the target dies and with or without a decoy. An air-to-air hit jumps past it (`6FC6`).
- **Shooting down an aircraft raises nothing**, by missile (`6FBF`) or cannon (`A028`).
- **A target notices a missile only within 6 km** (`6919`-`691E`). It then rolls (`5E2C`), and tells nobody.
- **An aircraft scans every 16 seconds** (`6275`-`629D`). Each success adds 16 x (opponents + tension + 2) to its awareness, half with the radar jammer on, and each failure takes 32. Above 192 it raises the alarm: on Regular 32 to 64 seconds after the first success, on Elite 16 to 32.
- **The two new radars (D177R)**, calculated on Regular over ordinary ground at EMV 40 (`private/detection1222/tgt.py`): Tu-95 0 km nose-on, 68 km side-on; F-14 target 44 km nose-on, 12 km side-on; neither sees behind it.

## Leads settled later

- Fuel does not burn at zero throttle, even with a leak: D142.
- No camera for a missile in slot 8: D155.
- Wreck marker (`C18F`) on an air target: cleared, the picture does not change.
- "Secondary Target" caption (`AA22`): D145, which cannot happen in play. "Drop supplies now": D146.
- The landing message repeats every 16 frames while stopped. It is logged only once (`7594`), so only the message repeats.
- START's target choice (`4C50`) can pick a SAM site or an empty entry. It only sets where an AI aircraft first flies, so it does no harm.
  The special target of mission types 6 and 7 (`49B3`-`4A0B`) would be stale only if no site qualified. Read, not run.
- D111's zeroed pointers can remove mountains and draw sea as land. See D111.
- An IL-76 can fire. A flying fighter given the IL-76's sensor and AA-10 missile launched after 15.2 seconds at 800 cells, against
  15.3 for an ordinary fighter, with exposure and awareness staged high. A real IL-76 (`airair_type6`, slot 4) also
  fired: 4 of 4 runs at 800 cells, none of 2 at 400 cells, with the same staging. The Mac versions have the same data. The earlier "no
  launch" result had no working control and is withdrawn.

## Not checked

- How often the staged faults happen in long flights. The recorded flights are mostly short ([counts](gameplay-audit.md#how-often)).
- The Mac versions were read, not run ([comparison](gameplay-audit.md#mac-232-comparison)).

The rest of the game's code is covered in [gameplay-audit.md](gameplay-audit.md). Reading every routine does not prove that no other bug
exists.

## Evidence

Build: `VGAME.EXE` and `START.EXE` 473.04, repository at `33e14ab7`. The scripts, notes and results are in
`private/detection1222/` on the owner's PC (they contain game data and are not committed). `detection-notes.md` there is the
full log. Run from the repository root with `SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy`. The replay scripts also need
`angles.dll` beside them. The D117 to D120 scripts are in its `gameplay/` folder, use `gp.py`, and write to
`D:/F117A-Scratch-Files/tmp/gameplay1222`.

| Finding | Script |
|---|---|
| D110 | `marker-test.py`, `marker-timers.py`, `chaff-expired.py` |
| D111 scanning | `scan-schedule.py`, `frame-wrap.py ROUTE ADD` |
| D111 pointers | `overwrite.py ROUTE ADD`, `tiles.py ROUTE 0\|1` |
| D112 | `aspect-sweep.py`, `generation.py` |
| D113 | `gear-sweep.py`, `gear-id.py`, `lock-count.py` |
| D114, D115 | `overflow.py`, `seeker-angle.py` |
| D116 | `rollover-dos.py`, `timer-roll.py`, `quiet-gaps.py` |
| D117 | `shots.py ROUTE SECONDS`, `astern.py DISTANCE 0\|1 VIEW` |
| D118 | `guns3.py VIEW SIDE` |
| D119 | `clockkeys.py`, `hold.py ROUTE recomp`, `late.py ROUTE 60 0\|1080` |
| D120 | `auto.py front\|hud\|chase\|left` |
| Destroyed launchers | `launcher-dos.py`, `launcher-loss.py`, `air-loss.py` |
| SA-14 | `sa14.py` |
| Aircraft awareness | `carry-run.py` |
