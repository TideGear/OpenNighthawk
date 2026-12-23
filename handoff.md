# Handoff

## Current state, 23 December 2026 (read first)

**Limit this file to 10,000 characters** (`py tools/progress.py --title` warns). This section is the only current one: replace it, do not
stack another above it.

Keep each [owner issue](docs/owner-issues.md) until the owner agrees to close it. **Phase 2 is complete** (P1, P2v4 100.00%;
`docs/p2v4-failures.tsv`); a fixture-only matched byte needs a reason in `docs/reference-reviewed.tsv`.

**R121 extended cockpit (21 Dec):** side views reach a wide window's edges, option `extended-cockpit`, default on; `docs/presentation.md`.

**Released** `v2026.12.22` (`f90c7afa`): R122, rear highlights, D109 default, D6 retired.
`v2026.12.21` (`ecfca605`): R121. `v2026.12.20-2`: R119, R120. `v2026.12.20` (`a2beb721`): 0 hitches at 4K/60 on all eight flights, twice (`hitch1219/hitch6.py`, max power).
4K/120 never seen on a 120 Hz display; High-refresh Off ([plan](docs/r101-120-plan.md)).

**Done 18-19 Dec (`docs/bugs.md`):** D105, D106, D108, R117. Static audit `private/audit105.c`; staging `private/a105/stage.py`.

**21-22 Dec, released, details in `docs/owner-issues.md` and `docs/bugs.md`:** R122 clouds (f2a70f92; open for the owner, pictures
`ONShots/20261221-181237-R122-*`), R121 rear rail highlights (30a83a85), D109 default (bbbf7f33), D6 retired (9d1e0356, `tools/d6_terrain.py`).
Fresh interpreter baselines for the rerun: `tmp/r122base22/runs` (November's are stale). Lighting remains planned (night-sky roadmap 7e205fe4, notes d4a00f0a).

**NEXT TASK, R123 bug fixes ([plan](docs/fix-plan.md), approved).** Q21 done and gated. **Wave 1 is pushed but has NOT passed a full gate:** 26 switches
(D110-D118, D110T, D121-D123, D131, D163, D168-D170, D169N, D172, D174-D178, D177R), on by default. Gate `wave1` (23 Dec, 85f64a87) failed on `settings`
and `code_overrides` only: 65 fixes outgrew the menu's list (48) and the hook table (4,096). Session logs also cut the list at 256 characters. Now 128 / 6,144 /
`FIXES_TEXT`; all quick checks and the state hash pass. D178 (enemy rounds' vertical sign) and
the ground half of D117 (`A12D`) are new. Do, in order:
1. Full gate `gate.sh wave1b` until GATE-PASS (26 min, clean tree).
2. Recorded flights, with countermeasures and without: `tmp/mix1222` (`own.py`, `CM=0|1`; relink `mon.dll` with `mon.cmd` first; mask 0, wave 1 ids in `tmp/groundfire/w1ids.txt` plus D178).
3. ONTests build; the owner flies wave 1 (it changes difficulty most). D178 was told to the owner on 23 Dec; no answer yet.
4. Wave 2 (with questions 3, 4, 5, 14, 15), wave 3 (with 6), SA-14 last; one full gate each. D162 also corrects the wrong Q11 comment in `fixes.c`.
5. **Then the second read** (owner, 23 Dec): every line of all 2,600 routines again, alone, no subagents: `docs/gameplay-audit.md`, "Second read".
Staged checks: `tmp/w1.sh` (~50 s, one process per group). Traps: one hook per address. A fix inside a matched routine needs `fix_inside` there
(`tests/test_fix_guards.py`); a staged test must start at the routine's entry. `QUIZ` lacked that guard too; run route `quiz_right` in the app.
New IDs go in `tests/test_fix_defaults.py`; next free number D179. Left alone: questions 7, 12, D171, weapon ratings against the p. 139 chart, Mainstay range.
Records: `docs/bugs.md`, `docs/detection-audit.md`, `private/detection1222/` (`detection-notes.md`, `groundfire/`).
`docs/bugs.md` must match `fixes.c`: `tests/test_bug_list.py`. Terrain masking (`docs/terrain-masking.md`) is a proposal only; do not start it.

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
- Sound matches by code, every platform: docs/sound-code-proof.md (16 Dec).
- A matched routine sharing an entry with a drawing observer records before it declines (`tests/test_observe_order.py`).
- Worktrees under `D:/f117-wt`, `rescue/*` branches and stashes are kept until the owner agrees to delete them. Never push `rescue/*`:
  some carry private overrides and the repository is public.

## Owner decisions in force

Scoring decisions with dates are in [docs/progress.md](docs/progress.md); this is what governs daily work.

- **Parity target is the original on its own hardware, not DOSBox**; gameplay and logic parity outrank rendering.
  Keep all original graphics; no vector replacements.
- **Phase 3 features are off or inert unless asked for:** `--crt`, `--subtitles`, `--sound`, `--remap`, `pad-*`, `--watch` and the
  settings menu (Ctrl+Alt+S) change nothing in the game's logic.
- **Normal play:** 15 Hz / 60 MIPS, all 65 normal-play fixes on. `--fix QUIZ` adds the opt-in. Parity uses `--fix none`.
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
