# Handoff

## Current state: 13 December 2026 (read first)

**Limit this file to 10,000 characters** (`py tools/progress.py --title` warns). This section is the only current one: replace it, do not
stack another above it. Older text stays in git: `git log -p -- handoff.md docs/archive`.

Keep each [owner issue](docs/owner-issues.md) until the owner agrees to close it. Timings: [compositor audit](docs/gpu-compositor.md) "Step 4".

**Phase 2 is complete.** P1 and P2v4 are 100.00% (`docs/p2v4-failures.tsv`). A fixture-only matched byte needs a reason in
`docs/reference-reviewed.tsv`. After any change to matched code, refresh the census before trusting `--title`.

**Released** `v2026.12.09-2` (latest). On master since: R97, R98, R100, R101 copy cuts, R102, R103, R104.

**12 Dec.** R105 Vietnam sea strip reproduced in both renderers. SEA enabled in Recommended. QUIZ alone remains off. See docs/bugs.md and ONShots 20261212-R105-Airair-SEA.png. Owner approved 12 Dec. R101 now uses alternating scratch buffers for the GPU renderer with 60 Hz vsync. [All eight flights](docs/gpu-compositor.md#alternating-gpu-buffers) passed in motion. Keep four initial Runway hold misses visible. Median plan-to-present cost increased 6.6–9.6 ms. `F117_ROTATE_BUFFERS=0` restores the previous path. Optional F117_OVERLAP_COPY=1 passed all eight full-screen flights at 32.85–33.17 ms median plan age. Left off for worker headroom. See r101-visible-low1 and gate r101low1212.

**Checkpoint 12 Dec.** R102 verified (263dd7d, 63 routes, Desktop/ONShots/20261212-R102-HUD-alignment.html). R103 speech comparison 7c53a7ca and live Music, Effects and Speech levels bb625033 pushed. Gate r103volume1212 passed 868 CTest, 12 host, 5,615,851 states. DAC and OPL defaults byte-identical. Speaker and Munt tested, physical MIDI untested. [Audio evidence](docs/r103-audio.md) in D:/F117A-Scratch-Files/r103-reference. Use private/r103_*.py, isolated 86Box firmware and hidden dummy audio. DOSBox-X -silent disables SB.

**R101 checkpoint (13 Dec).** [Secret/Long2 normal vs 4-core GPU-profiled decision](docs/frame-benchmark.md#secret-and-long2-normal-vs-reduced-cpu-decision-13-dec-2026) complete on `fc65da6b` (16 `-full` runs, zero missing GPU jobs/underruns/lost time). `F117_OVERLAP_COPY=1` stays opt-in at 60 Hz: plan age fell to ~33.1 ms, but applied-to-view overlapped on Secret (`282–283` ms) and 4-core Long2 lost headroom (copy p99 `10.94–11.24` -> `11.79–12.00` ms, worker ex-fence p99 `6.81–6.92` -> `7.25–7.44` ms). GPU span p99 `6.14–7.22` ms confirms 120 Hz headroom.

**Next /goal** Continue [docs/r101-120-plan.md](docs/r101-120-plan.md): `F117_COPY_AHEAD2=1` is race-free (47/47 CTests, 0 diffs copy #1; 60 Hz untouched). `airair` peak `worker.csv` + `F117_HW_TIMING=1` (`r101-120-hwprof-1213a`) proved `hw_build_job` is only ~3.5 ms; ~6–7 ms of `gpu_begin_ns` (`10.65 ms` p99) is in `remaster_live_gpu_begin_ex` (`src/present/remaster_live.c`). Profile/optimize `remaster_live_gpu_begin_ex` or scope Step 3 GPU instancing. Ask before visible runs.

Copy cuts landed 11 Dec (gated, identical pictures): the pool at 12 threads (20f028fe),
a per-call `getenv` read once (0199952f), the far scenery's placement records built and reordered on the pool (7befa16d, gate `r101prep`).

**Measuring traps:** a replay's pictures before "replay seek done" are inline copies (copy ahead off): airair's "1.13% late" were all
there (airair's seek ends at 5.4 G, long2's 10.8 G, secret's 8.1 G). Test exes need every `*.dxil` beside them; a run's first 2 s differ
run to run; compare two runs of each build, alternating; fingerprints (`fp.sh`) only from sequential runs; never `start /wait` from Git Bash;
ask before any visible run (screensaver off); no game runs during a gate.

**Reviews.** R93 and R104 approved. R102 dot swap approved, projected strokes corrected, 63/63 routes exact. R103 DAC speech +12.53 dB over engine, GOG SB Pro 2 +11.87. Keep gain. Clips in Desktop/ONShots/20261212-R103-speech. R94 awaits hardware, R95 reporter confirmation, R97 owner check and R98 listening on real hardware.

**Baselines.** `dd47aec12ff0547b` is the required hash at 4.8 G (`guards.sh statehash`). Source `private/step6/gate_env.sh`
(`+ F117_FLAT_UNSCALE=0` against older baselines) before guard checks. Gate: `private/step6/gate.sh NAME` (about 26 min; latest
`r101prep`, 11 Dec). Run bash scripts with `C:/Program Files/Git/bin/bash.exe` (never WSL).

**Hardware drawing is the default** (owner, 3 Dec); `F117_HW_RASTER=0` turns it off and the guards pin it off (exact compositor).
Copy ahead is the default (`F117_COPY_AHEAD=0` off). **Renderer evidence** (`docs/renderer-audit.md`): replay each flight with its own
sound setup, and take the Original's picture before blaming Remastered: `D:/F117A-Scratch-Files/partb1203/o2.sh FLIGHT CLOCK original|enhanced|remastered TAG`.

**Staging a view:** merge key records into a copy of `input.log` (Shift+F2: `K <clock> 2A`, `3C`, `BC`, `AA`), or `F117_POKE=CLOCK:43B86:8400` (long2 chase view).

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
