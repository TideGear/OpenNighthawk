# Handoff

## Current state: 6 December 2026 (read first)

**Limit this file to 10,000 characters** (`py tools/progress.py --title` warns). This section is the only current one: replace it, do not
stack another above it. Older text stays in git: `git log -p -- handoff.md docs/archive`.

Keep each [owner issue](docs/owner-issues.md) until the owner agrees to close it. See the [compositor audit](docs/gpu-compositor.md)
for timings and the [margin audit](docs/wide-margin-audit.md) for wide-view evidence.

**Phase 2 is complete.** P1 and P2v3 are 100.00%. A fixture-only matched byte needs a reason in
`docs/reference-reviewed.tsv`. After any change to matched code, refresh the census before trusting `--title`.

**Start here (6 Dec).** Five lossless R39 optimizations (point-light instancing, recording depth bound, parallel scene recording with borrowed line spans, Stage 2 projectile tail merge, startup GPU/target/scene warmup, plus `g_rlive_base = ~0u` before `VGAME.EXE` loads) are ported to `master` and default-on (`=0` disables each; `F117_HW_RASTER=1` default). Resume R39 below using `docs/goal.md` for acceptance.

1. **R88 & baselines.** `dd47aec12ff0547b` is the required final hash at 4.8 G (`guards.sh statehash`). Source `private/step6/gate_env.sh` before short picture repros (`1ac75450abab3eab` at `3900016397` on Near with `F117_HW_RASTER=0`).
2. **Owner review.** R75, R76, R87 and R89 closed on 5 Dec. **R70 stays in owner review**: both native warning passes interpolate separately (`Desktop/ONShots/` yellow and red clips/comparisons). **R39 stays open** (acceptance failed on remaining visible bottlenecks and unelevated PresentMon).
3. **Current verification (6 Dec, `master`).** All-target build clean; `f117a.exe` SHA-256 `0ED9A2D59B6E6A2BA0FE9724236A3AB74000446B3EED3AB1E619BCF133DF6A37`. Isolated `private/step6/gate.sh gate_20261206_r39_final` returned **GATE-PASS** (stage 1: 20 min, stage 2: 7 min): statehash `dd47aec12ff0547b`, all 12 guard streams `IDENTICAL` (901 checksums each), 3,481 live pictures `0` diff per distance, both 4608x1800 CPU/GPU shots `0` diff, 12/12 host acceptance, 12-shard `func_lockstep` `0` mismatching, `805/805` + `57/57` CTest. Standalone `ctest -E func_lockstep` passed `862/862`; all `63/63` route parity pairs matched `IDENTICAL`; unsharded `func_lockstep` compared `5,615,865` states across `2,600` routines with `0` mismatches. All 34 ONTests runtime files (including `gpu_hw_point_vs.dxil`) match `build\` by SHA-256.
4. **Hidden & visible 4K/60 results.** 24/24 phase-matched 4K captures (`late`, `long2`, `busy`) byte-identical. Hidden `long2 14.1 G`: Stage A `6.884 ms` med / `8.337 ms` p95, Stage B `7.471 ms` med / `8.706 ms` p95, lazy GPU `4.18 ms` med / `4.85 ms` p95, `0` slow frames `>= 12 ms` (`94.13 fps` unsynced). Visible pilot (`runway` `2G`) hit `59.997 fps` (`0 > 33 ms`). In the 42-run qualified visible matrix (`quiet-a`, `loaded` under `load.sh light`, `quiet-b`; `bg <= 2.91%` quiet) + 7 `hidden-unsynced` runs: `long2` (`1G–21G`), `late` (`2G–10G`), and `runway` (`2G`) held `59.98–60.00 fps` with `0 > 33 ms` in quiet composed flight (`hidden-unsynced >= 113.25 fps`). **Remaining blockers to close next:** (a) `airair 5G–7G` drops to `33.0–33.1 fps` quiet (`max 350.0 ms`, `454–483 > 33 ms`) and `89.29 fps` / `336.5 ms` spikes even `hidden-unsynced`; (b) uncomposed `0G–1G` `machine_run` lacks a wall-time cap (`71.6–152.7 ms` quiet, `233.1 ms` loaded); (c) `busy` had `73–117 > 33 ms` quiet despite `>= 192.41 fps` (`0 > 33 ms`) `hidden-unsynced`; (d) `runway 3G` `rep=0` hit `34.6 ms`; (e) run elevated `PresentMon_x64.exe` (exited `rc=1` without ETW admin rights) to verify actual displayed intervals vs `present.txt` vsync jitter.
5. **Open A3.** Exact-phase traces (`F117_PIPELINE=0 F117_STAGE2_DELAY=0 F117_COPY_THREAD=2`) cleared `airair 6.60 G` (`0` regions), cut `6.10 G` to `1` horizon-offset crop, cut `8.10 G` from `51` to `4` (3 projectile-dot blocks + `model 4` `prim 40654 -> 40408` likely terrain-pair jump), and cut `long2 14.10 G` to `0 PATCH / 0 TEXTURE / 15` (`8` flagged; `HIT_PALETTE=0` matched `0` diff under `F117_PIPELINE=0`). Separate `gate_scan.sh` (`private/step6/r39_final_a3_scan.txt`) still flags `late 2.25 G` (`1`), `airair` (`2/2+8T/0/0/51`), and `long2` (`25`, `PATCH` 69 blocks) under pipelined timing.

**Hardware drawing is the default** (owner, 3 Dec); `F117_HW_RASTER=0` turns it off and the guards pin it off (exact compositor).
**Renderer evidence** (`docs/renderer-audit.md`): R72 closed; precipitation likely absent. Replay each flight with
its own sound setup (same file), and take the Original's picture before blaming Remastered:
`D:/F117A-Scratch-Files/partb1203/o2.sh FLIGHT CLOCK original|enhanced|remastered TAG`.

**Staging a view:** merge key records into a copy of `input.log` (Shift+F2: `K <clock> 2A`, `3C`, `BC`, `AA`).

**The seven test flights** (`private/partb/flicker/scan.sh` has their clocks):

| Name | Recording |
|---|---|
| late | `session-20261108-211031` |
| runway | `session-20261103-154444` |
| long1 | `session-20261107-223638` |
| long2 | `session-20261110-125342` |
| busy | `session-20261015-203305` |
| airair | `D:/F117A-Scratch-Files/route-sessions/airair_type7` |
| secret | `D:/F117A-Scratch-Files/route-sessions/secret_airstrip_return` |

## Build and run

- `.\tools\build.cmd` from PowerShell. Set `F117_HIDDEN_WINDOW=1 SDL_AUDIODRIVER=dummy` for silent hidden game and GPU checks. The GPU gate uses SDL's normal video driver. Python is `py`.
- Write patch scripts to a file to preserve backslashes. Encode output before opening the destination for writing.
- A worktree needs `tools\build.cmd "-DF117R_GEN_DIR=C:/Users/Tideg/f117-recomp-local/gen"`, or the lockstep tests are not registered.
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
- **Normal play:** 15 Hz / 60 MIPS, all 33 normal-play fixes on. `--fix QUIZ` adds the opt-in. Parity uses `--fix none`.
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
- Phase 3 generated files (sound sweeps, rendered clips, speech cuts, memory dumps): `C:/Users/Tideg/f117-recomp-local/p3-session-29oct/`;
  MT-32 ROMs: `C:/Users/Tideg/f117-recomp-local/roms`; the sound page: https://claude.ai/artifact/1jdGUvk4aD8bsCSxDvJbta.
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
