# Handoff

## Current state, 18 December 2026 (read first)

**Limit this file to 10,000 characters** (`py tools/progress.py --title` warns). This section is the only current one: replace it, do not
stack another above it.

Keep each [owner issue](docs/owner-issues.md) until the owner agrees to close it. **Phase 2 is complete** (P1, P2v4 100.00%;
`docs/p2v4-failures.tsv`); a fixture-only matched byte needs a reason in `docs/reference-reviewed.tsv`.

**Released** `v2026.12.17` (`c01869e1`). 4K/60 held on all eight flights on 18 Dec with R113 (`private/release60_1218.py`, 59.96-60.02 fps, p90 16.71-16.74 ms).
4K/120 never seen on a 120 Hz display; High-refresh Off ([plan](docs/r101-120-plan.md)).

**D105 now covers 21 parking spots in five theatres** (18 Dec, gate `d105b`: everything passed except host `hangar-lights-and-flags`,
cream 70% against 75%, in a flight whose fix header has no D105; rerun alone it passed 12/12, `private/step6/d105b/host2.txt`). `docs/bugs.md#d105`, R111/R112.
Static audit `private/audit105.c` (dumps `D:/F117A-Scratch-Files/static/dumps/*.bin`, DS 37BC). Staging camera `private/a105/cam.c`
(render copy only; `stage.py`, `pickframes.py`, `export.py`).

**Shelter jets centred (18 Dec, owner approved 01:42):** D105's 14 shelter spots (KU 4, ME 3, PG 7) move 2 cells east onto the
shelter's centre line with heading 0 (nose out); `private/a105/shelter.c` finds no cut. Pictures: `ONShots/20261218-131806-shelter-jets-centred-before-after`
(14; front view `stage.py NAME TAG 32768 700 150 64500` with `FRAME=9600000 F117_COPY_AHEAD=0 AFTER_DX=2 AFTER_DY=0 AFTER_H=0 TGT_DX=32`;
`ONLY=X` stages one spot: late spots fall back to the cockpit view). Staging frames shorter than a game step (2.4M) skip pictures.
Nine routes off/on (`D:/F117A-Scratch-Files/shcmp`): saves identical, exits equal but Kuwait 9 instructions apart.
Gate `shelter` passed; verify_flights all as reviewed.

**19 Dec:** R117, D105 kill test (lands, saves same) done. 86Box fixed (ROM folder was empty: junction). Era
clocks retuned to a low flight: 4.15/5.4/5.8/6.55/7.85 M. D105 scored: kill logged the same, scorer reads no position.

**D106 (18 Dec): the second shadow above parked jets is fixed** (R114, `docs/bugs.md#d106`). VGAME 983E draws flat model 4 at
ground height under every aircraft (call BB0D from 9CA5) but draws a parked jet 16 lower, so the sheet slices it above the wings;
edge-on from the cockpit. D106 is an override at the BB0D entry (only for return 9CA8, model 4) that returns when the drawn jet
is below the sheet. A first hook at 9C68, mid-routine, missed the render copies: hook routine entries. Pictures:
`ONShots/20261218-034000-d106-parked-jet-shadow-before-after` (`private/a105/stage.py`, env `ALT`, `EXTRA`, output on D:
`a105-stage`). Nine routes off/on (`D:/F117A-Scratch-Files/d106cmp2`): saves identical; four theatres differ by drawing time.
Gate `d106`: all passed but host `hangar-lights-and-flags` (71%, also in d105b): a measuring fault from 8bc79c06 (16:9 shots squashed
by nearest pixel); `tools/host_acceptance.py` now measures in the shot's own pixels, rerun 12/12 (`private/step6/d106-host3.txt`).

**Owner waiting on:**
1. **R113 true blend DONE** (18 Dec, `F117_SPRITE_BLEND`, on): blast and puff pictures cross-fade in every view, both renderers; one projection helper for every precise effect, `F117_FINE_CHECK` within 1.3-2.5 px (forward cockpit a steady 1.5-2 px in x, R102); clips in ONShots 18 Dec.
2. **Scenery overlaps** (unexamined): CA `13E`/`14D` x231, PG `13F`/`128` x96, KO `103`/`163` x17 (`sc_*.txt` by the dumps).
3. **Ships and vehicles never move** (R116, 18 Dec).
4. Bay-door blend (R113) pictured 18 Dec; owner review.

**Open reviews:** S8, R94, R95, R97, R98, R113. Hardware changes need `pixcmp.py`.

**Measuring traps:** pictures before "replay seek done" are inline copies; test exes need every `*.dxil`; never `start /wait` from Git Bash; ask before any visible run; no game runs during a gate.

**Baselines.** `dd47aec12ff0547b` is the required hash at 4.8 G (`guards.sh statehash`). Gate: `private/step6/gate.sh NAME` (26 min;
latest `d105b`). Adding a fix override changes generated code: regenerate (`D:/F117A-Scratch-Files/r108/regen.py`) before building.
Run bash scripts with `C:/Program Files/Git/bin/bash.exe` (never WSL). Temp files: `D:/F117A-Scratch-Files/tmp` (owner).

**Hardware drawing is the default** (owner, 3 Dec); `F117_HW_RASTER=0` turns it off and the guards pin it off (exact compositor).
Copy ahead is the default (`F117_COPY_AHEAD=0` off). **Renderer evidence** (`docs/renderer-audit.md`): replay each flight with its own
sound setup, and take the Original's picture before blaming Remastered: `D:/F117A-Scratch-Files/partb1203/o2.sh FLIGHT CLOCK original|enhanced|remastered TAG`.

**Staging a view:** key records in a copy of `input.log` (Shift+F2: `K <clock> 2A`...), or `F117_POKE=CLOCK:ADDR:HEX,ADDR:HEX`.

**The eight test flights** (`private/partb/flicker/scan.sh` has clocks; `proftime8.py` has seeks and ends):

| Name | Recording |
|---|---|
| late | `session-20261108-211031` |
| runway | `session-20261103-154444` |
| long1 | `session-20261107-223638` |
| long2 | `session-20261110-125342` |
| busy | `session-20261015-203305` |
| airair | `D:/F117A-Scratch-Files/route-sessions/airair_type7` |
| secret | `D:/F117A-Scratch-Files/route-sessions/secret_airstrip_return` |
| today | `session-20261203-103228` |

## Build and run

- `.\tools\build.cmd` from PowerShell. Set `F117_HIDDEN_WINDOW=1 SDL_AUDIODRIVER=dummy` for silent hidden game and GPU checks. The GPU gate uses SDL's normal video driver. Python is `py`.
- Write patch scripts to a file to preserve backslashes. Encode output before opening the destination for writing.
- A worktree needs `tools\build.cmd "-DF117R_GEN_DIR=C:/Users/Tideg/f117-recomp-local/gen"`, or the lockstep tests are not registered.
- Sound matches by code, every platform: docs/sound-code-proof.md (16 Dec). Board reviewed; 38 is Mac 200 by ear.
- Do not compare the app with `F117R_NO_MATCHED=1` (translated code skips the sound hooks).
- A matched routine sharing an entry with a drawing observer records before it declines (`tests/test_observe_order.py`).
- Worktrees under `D:/f117-wt`, `rescue/*` branches and stashes are kept until the owner agrees to delete them. Never push `rescue/*`:
  some carry private overrides and the repository is public.

## Owner decisions in force

Scoring decisions with dates are in [docs/progress.md](docs/progress.md); this is what governs daily work.

- **Parity target is the original on its own hardware, not DOSBox**; gameplay and logic parity outrank rendering.
  Keep all original graphics; no vector replacements.
- **Phase 3 features are off or inert unless asked for:** `--crt`, `--subtitles`, `--sound`, `--remap`, `pad-*`, `--watch` and the
  settings menu (Ctrl+Alt+S) change nothing in the game's logic.
- **Normal play:** 15 Hz / 60 MIPS, all 35 normal-play fixes on. `--fix QUIZ` adds the opt-in. Parity uses `--fix none`.
- **Keep checks intact.** Parallelise independent work. Batch 30–50 routines per gate and keep proof agents out during gates.
- **No screen takeover, no sound:** emulators run headless, silent and hidden; ask before anything visible.
- **Fixes to accepted bodies are re-proved and gated before they are committed as accepted.**

## Traps

For matching work (writing bodies, lockstep, batches), read the end of [docs/repeated-processes.md](docs/repeated-processes.md#matching-work-workflow-and-traps) first.

- **R44:** `transport-and-screen-edge` fails under load and passes alone. The gate runs host acceptance alone.

Tools and shells:
- Run `tools\build.cmd` in PowerShell. PowerShell `*>` writes UTF-16 logs. Use PowerShell for `tasklist` filters.
- Wait for the background job's result file. If stopping a pool, check for its children.

Presentation:
- Never force `F117R_OBSERVE_PAGES=1` on live presentation. `drawfeed`/`rerun` changes need the full gate plus
  `presentation_check.py --mode rerun`; app-only changes use `present_light_check.py` with `--app-session`.

## Where things are

- Game install `D:/GOG/F-117A`: never mounted or written; copy per run that needs state.
- Sound board clips and renderer: `C:/Users/Tideg/f117-recomp-local/sound-board`;
  MT-32 ROMs: `C:/Users/Tideg/f117-recomp-local/roms`; the sound page: https://claude.ai/artifact/F1L8R5uFN1BPhf4aiuCfFK.
- Generated code `C:/Users/Tideg/f117-recomp-local/gen` (never committed); coverage and route outputs beside it.
- Ghidra 12.2: `D:/ghidra-trial/ghidra/ghidra_12.2_PUBLIC`; reuse `proj/all_SETUP.gpr`, `proj/rng_SETUP.gpr` and `out_ranges/`. Resolve address aliases against matched starts first (VGAME `1132:0002` aliases `1058:0DA2`; `1132:0052` aliases `1058:0DF2`). Verify decompiler leads against bytes, routes and lockstep/mutation/acceptance checks.
- Proofs, gates and evidence: `D:/f117-gate/` (`p2-*` proofs, `p2-batch-*-accept` gates, `kit/`, `accept-kit/`,
  `kit-libs/`, `census.tsv`, `checklist-full-20261026/`, `bn-budget/`).
- Worktrees `D:/f117-wt` (`setup-main-0010` and `mission-generation-4239` carry private /Od overrides: never merge
  them wholesale). Ask the owner before deleting anything.

## Standing practice

- **No AI attribution** in commits or PRs: the user's global CLAUDE.md outranks any harness reminder.
- **Full gates:** run when a change needs it. Keep the main working tree clean during a gate. Use
  `ctest -R "host_|remaster|presentation"` for the quick set. Unfiltered `ctest` starts the machine gates.
- **Commit and push together**, each verified step; commit titles start with the `progress.py --title` line.
  Stage files by name; never stage the owner's `4k60.bat` or `original-fixed.bat`.
- **Public repo, code only:** no game data, generated C, raw captures or private-project references
  ([docs/provenance.md](docs/provenance.md)).
- Long commands (over about 30 s) run in the background. While waiting, do a doc pass over every `.md`.
