# Handoff

## Current state, 22 December 2026 UTC (read first)

**Limit this file to 10,000 characters** (`py tools/progress.py --title` warns). This section is the only current one: replace it, do not
stack another above it.

Keep each [owner issue](docs/owner-issues.md) until the owner agrees to close it. **Phase 2 is complete** (P1, P2v4 100.00%;
`docs/p2v4-failures.tsv`); a fixture-only matched byte needs a reason in `docs/reference-reviewed.tsv`.

**R121 extended cockpit (21 Dec):** side views reach a wide window's edges, option `extended-cockpit`, default on; `docs/presentation.md`; pictures `ONShots/20261221-002727-*`.

**Released** `v2026.12.22` (`f90c7afa`): R122, rear highlights, D109 default, D6 retired. RecompLauncher schema, fresh prepare with all inputs, update from library, ME replay frame and downloaded assets verified (tmp/release1222).
`v2026.12.21` (`ecfca605`): R121. `v2026.12.20-2`: R119, R120. `v2026.12.20` (`a2beb721`): 0 hitches at 4K/60 on all eight flights, twice (`hitch1219/hitch6.py`, max power).
4K/120 never seen on a 120 Hz display; High-refresh Off ([plan](docs/r101-120-plan.md)).

**Done 18-19 Dec (details in `docs/bugs.md`):** D105 (21 parking spots, 14 shelter jets centred, gates `d105b`, `shelter`), D106 (second shadow
above parked jets, gate `d106`), D108 (PG bridge pad), R117. Static audit `private/audit105.c` (DS 37BC); staging `private/a105/stage.py`.

**21 Dec evening / 22 Dec UTC: clouds, D6.**
- R122 pushed f2a70f92. Ground requires level polygons and position[1] == -eye_height. Walker DS:49B0,
  far pick oz (20,024 / 5,006 / 1,252 / 313 measured). Gate r122dec22 PASS. Rerun 63/63 exact against
  fresh interpreter runs (tmp/r122base22/runs; November baselines stale, rechecked tmp/r122rerun22 logs).
  Regression 4bae5c02 checks flat and owner bit 800h at all four scales, including cloud and patch offsets.
  presentation_remaster_scene and presentation_remaster_raster passed. ONTests executable and DXIL verified.
  ONShots/20261221-181237-R122-*-before-after.png.
  Keep R122 open for owner. Use side-by-side pictures. Clouds LB 13h, PG/ME 15h, two scenery plates at
  8192/10240, palette fade, no gameplay effect. R121 follow-up 30a83a85: fixed both rear rail highlights
  programmatically in cockpit-extract/256REAR_Extended.png and regenerated patch. 252 pixels 70 -> 68.
- D109 bbbf7f33 default per owner. ME tile 19 patch 125h z1024 -> 0, ten separate sites.
  ONTests updated. ONShots/20261221-1915-D109-ten-sites.png fixed eye, 200319-D109-ground-follow.png lowered.
- D6 retired per owner 9d1e0356. Legacy D6 ignored, 400 checkpoints equal. Investigation dc1e6f04.
  17/20 zero-exposure sectors have mountains INCLUDING level 4 (CE 11/12, NC 6/7, CU 0/1).
  DOS 473.04 and Mac 2.1.0 identical worlds and same mask. Manual pp. 74, 77-78. docs/bugs.md,
  tools/d6_terrain.py, ONShots/20261221-1922-D6.html and CSV. No sight lines (VGAME 5582).
- Lighting remains planned (night-sky roadmap 7e205fe4, notes d4a00f0a).

**Detection audit (22 Dec, R123):** `docs/detection-audit.md`; D110-D166 logged, unfixed (D145 void; D144 = Q21, whose fix is wrong). Next: [plan](docs/fix-plan.md),
rechecked 22 Dec, 13 owner questions open, nothing built. Faults date from 473.01 (all 4 compared). Log: `private/detection1222/`.
**Whole-code read done:** 2,600/2,600 in `docs/code-read.tsv`; verdicts in `docs/gameplay-audit.md`.

**Owner waiting on:**
1. **R113 true blend DONE** (`F117_SPRITE_BLEND`, on).
2. **Overlaps:** 17 kinds pictured 19 Dec; D108 fixed the bridge pad; the rest kept.
3. **Ships and vehicles never move** (R116, 18 Dec).
4. **R113 dusk fade** (`palette_fade.c`, `F117_DUSK_FADE`; gate pins it off): owner "looks good".

**Open reviews:** S8, R94, R95, R97, R98, R113. HW changes need `pixcmp.py`.

**Measuring traps:** shots before "replay seek done" are inline copies; test exes need every `*.dxil`; no `start /wait`; ask before visible runs; no runs during a gate.

**Baselines.** `dd47aec12ff0547b` is the required hash at 4.8 G (`guards.sh statehash`). Gate: `private/step6/gate.sh NAME` (26 min). Adding a fix override changes generated code: regenerate (`D:/F117A-Scratch-Files/r108/regen.py`) before building.
Run bash scripts with `C:/Program Files/Git/bin/bash.exe` (never WSL). Temp files: `D:/F117A-Scratch-Files/tmp` (owner).

**Hardware drawing is the default**; `F117_HW_RASTER=0` turns it off and the guards pin it off (exact compositor).
60 Hz: no copy ahead, one frame in flight; hitches = GPU power mode. **Renderer evidence** (`docs/renderer-audit.md`): replay each flight with its own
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
- **Normal play:** 15 Hz / 60 MIPS, all 39 normal-play fixes on. `--fix QUIZ` adds the opt-in. Parity uses `--fix none`.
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
