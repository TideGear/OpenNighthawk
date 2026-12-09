# Handoff

## Current state: 8 December 2026 (read first)

**Limit this file to 10,000 characters** (`py tools/progress.py --title` warns). This section is the only current one: replace it, do not
stack another above it. Older text stays in git: `git log -p -- handoff.md docs/archive`.

Keep each [owner issue](docs/owner-issues.md) until the owner agrees to close it. See the [compositor audit](docs/gpu-compositor.md)
for timings and the [margin audit](docs/wide-margin-audit.md) for wide-view evidence.

**Phase 2 is complete.** P1 and P2v4 are 100.00% (P2v4, 8 Dec: P2v3 plus the lockstep at every gate seed; `docs/p2v4-failures.tsv`). A fixture-only matched byte needs a reason in
`docs/reference-reviewed.tsv`. After any change to matched code, refresh the census before trusting `--title`.

**Start here (8 Dec, after the release).** Released `v2026.12.08` from master (source-only setup ZIP, root `recomplauncher.json` checked against the RecompLauncher schema). Since `v2026.12.07-2`: joysticks, HOTAS throttles, pedals and switches (R94, needs testers' hardware) and the 8 Dec audit: 109 unused developer switches removed (52 kept, listed in `docs/presentation.md`), a throttle stop rule, relocation bounds and dead code. Audit checks: 864/864 CTests, statehash `dd47aec12ff0547b`, renderer gate pass, all 63 routes IDENTICAL. **P2v4 (8 Dec):** the four routines that mismatched at seeds `0xC0FFEE` and `0xb55501e20ab6`, and SETUP 1429's coverage floor, were fixture inputs the game cannot produce (code bytes a fixture had changed; a constant argument), fixed in `tests/func_lockstep.c`; the whole table passed at all three seeds. The DBOPL batching was reverted: `--audio-dump` is not reproducible run to run.

1. **R88 & baselines.** `dd47aec12ff0547b` is the required final hash at 4.8 G (`guards.sh statehash`). Source `private/step6/gate_env.sh` (`+ F117_FLAT_UNSCALE=0` when comparing against older baselines) before guard checks. On 7 Dec, the 127 changed guard rows (`4,375,016,397..4,699,016,397`, rows `476..800`) were proved strictly inside the cockpit MAP window (`4,013` px, `0` outside, `0` non-warning in `r70-smooth-arcs-proof-20261207/proof.json`) and updated (Unix LF) in `baseline` and `baseline-farair`. Always run bash scripts with `C:/Program Files/Git/bin/bash.exe` (never WSL).
2. **Owner review & closures (7 Dec).** Owner reviewed `Desktop/ONShots` (`20261207-bottom-left-mountain-before-after.png`, `20261207-map-warning-arcs-before-after.png`, `20261206-busy-green-terrain-flicker-before-after.png`, `R50`, `R53`, `R75`, `R76`) and closed `R41`, `R50`, `R53`, `R70`, `R75`, `R76`, and `R90`. Elevated quiet PresentMon `-Mode quick` on `84385B8B...` (`bg 1.67–2.54%`) qualified all 4 flights on try #1 (`0` drops across `113,689` frames, `MsGPUActive` post-5s `p50 6.41–6.61 / p99 6.83–6.98 ms`, `0` multi-frame stalls outside 2 Tab readbacks, `1` mid-flight `33.3 ms` miss in 32 min; `run_presentmon.py` quiet threshold raised `3.0% -> 5.0%`), and post-R90 unsynced 4K `airair` `5.5–6.0 G` (`3FB2D7B7...`) measured `p50 5.92 / p95 12.04 / max 16.25 ms` (`0 >16.7`). Owner waived the 42-run visible matrix and 0.16 s 3D-entry `33.3 ms` ticks and marked **R39** closed (7 Dec).
3. **Current verification (7 Dec, `3FB2D7B7...`).** `private/step6/gate.sh gate_20261207_mtn_map_arcs` verified statehash `dd47aec12ff0547b`, live GPU vs CPU `0` diff (`3,481×3`), both `4608x1800` shots `0` diff, `12/12` host acceptance, 12-shard `func_lockstep` (`2,600` routines / `5,615,865` states / `0` mismatching), `805/805` + `57/57` CTest, and `12/12` guard streams across all 901 rows (verified byte-identical after normalizing the 6 updated baseline files to LF). Both `Desktop\ONTests\` (`30` updated runtime files) and `D:\F117A-Scratch-Files\r39-presentmon-20261206\frozen\` (`35`-entry `sha256.json`, `verify_frozen(): OK`) match `3FB2D7B7...`.
4. **4K/60+ headroom & open A3.** Prior hidden 7-flight `suite7_lossless_all` on `84385B8B...` cut `airair` `comp p50` to `5.39 ms` (`7G p95 15.93 ms`, `worker p95 5.42–8.60 ms`, `0` self-caused `>33 ms` post-seek). Separate `gate_scan.sh` (`private/step6/r39_lossless_opts_a3_scan.txt`) still flags `late 2.25 G` (`1`), `airair` (`20`), and `long2` (`9`); exact-phase `r39-step3-a3` already cleared `6.60 G` and `long2` `PATCH`/`TEXTURE`.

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
