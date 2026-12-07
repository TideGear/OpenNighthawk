# Handoff

## Current state: 7 December 2026 (read first)

**Limit this file to 10,000 characters** (`py tools/progress.py --title` warns). This section is the only current one: replace it, do not
stack another above it. Older text stays in git: `git log -p -- handoff.md docs/archive`.

Keep each [owner issue](docs/owner-issues.md) until the owner agrees to close it. See the [compositor audit](docs/gpu-compositor.md)
for timings and the [margin audit](docs/wide-margin-audit.md) for wide-view evidence.

**Phase 2 is complete.** P1 and P2v3 are 100.00%. A fixture-only matched byte needs a reason in
`docs/reference-reviewed.tsv`. After any change to matched code, refresh the census before trusting `--title`.

**Start here (7 Dec).** After the 6 Dec elevated PresentMon `quick` run (`runs/quick-20261206-pre-fix`) exposed a ~0.2 s first-composed spike, `airair` `4G`/`7G` stalls (`76 + 56` missed refreshes), and `busy` ~`1.83 G` green-terrain bank flicker, all three are fixed on `master` (opt-out with `=0`; `F117_HW_RASTER=1` default): (1) `F117_FLAT_UNSCALE=1` in `remaster_scene.c` unscales widescreen surface normals; (2) hoisted `s2_start_hold`, async `s2_pair_launch()` in `main.c`, `32/36 MB` HW buffer pre-alloc, and `gpu_compose_warmup_pass()` (`F117_GPU_HOLD_WARMUP=0` disables); (3) dynamic `vec seg` (`HW_SEGS` overflow removed) + lossless NDC `[-1, 1]` viewport cull in `gpu_compose.c`.

1. **R88 & baselines.** `dd47aec12ff0547b` is the required final hash at 4.8 G (`guards.sh statehash`). Source `private/step6/gate_env.sh` (plus `F117_FLAT_UNSCALE=0` when comparing frozen Nov 2026 `runway` guard frames `733..800`) before guard checks. Always run bash scripts with `C:/Program Files/Git/bin/bash.exe` (never WSL).
2. **Owner review.** **R70** stays in owner review (`Desktop/ONShots/` yellow/red clips). `busy` green-terrain review sheet is at `C:\Users\Tideg\Desktop\ONShots\20261206-busy-green-terrain-flicker-before-after.png`. **R39 stays open** pending elevated PresentMon re-verification.
3. **Current verification (7 Dec, `ABB61D00...`).** `build\f117a.exe` SHA-256 `ABB61D00CDF255B9EADD46167302F08018E3075B6CD30A7838253974C4FAC277`. Isolated `private/step6/gate.sh gate_20261207_r39_final` (`F117_FLAT_UNSCALE=0`) returned **GATE-PASS** (stage 1: 20 min, stage 2: 10 min): hash `dd47aec12ff0547b`, 12/12 guard streams `IDENTICAL (901 checksums)`, live GPU vs CPU `0` diff (3,481×3), both `4608x1800` shots `0` diff, 12/12 host acceptance, 12-shard `func_lockstep` `2,600` routines / `5,615,865` states / `0` mismatching, `805/805` + `57/57` CTest. `24/24` 4K captures byte-identical (`long2`, `late`, `busy`), `42/42` Quick CTest (`6.85 s`), `63/63` routes `IDENTICAL`, `34/34` `ONTests` and `r39-presentmon-20261206\frozen\` refreshed.
4. **4K/60 timing & next step.** Hidden 7-flight checks (`suite7_final`) had `0` self-caused `> 33 ms` across all 7 flights (`airair` `p50 5.72 / p95 12.21 / max 28.44 ms`, worker `p95 7.63 ms`; recheck on `ABB61D00...`: `0` self-caused `> 33 ms`, worker `p95 8.14 ms`). Three extra micro-optimizations (upper-sky `far_cull` + HW state dedup/parallel vote) were tested and discarded (broken `long2` parity / noise). **Next step:** verify the queued elevated PresentMon `-Mode quick` (and full 42-run visible matrix if desired) in `D:\F117A-Scratch-Files\r39-presentmon-20261206\`.
5. **Open A3.** Separate `gate_scan.sh` (`private/step6/r39_final_a3_scan.txt`, `F117_FLAT_UNSCALE=1`) matches prior baseline: `late 2.25 G` (`1`), `airair` (`2 / 2+8T / 0 / 0 / 19`, `20` flagged), `long2` (`24`, `9` flagged including `69`-block `PATCH`). Exact-phase `r39-step3-a3` already cleared `6.60 G` and `long2` `PATCH`/`TEXTURE`.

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
