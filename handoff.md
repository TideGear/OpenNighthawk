# Handoff

## Current state: 10 December 2026, evening (read first)

**Limit this file to 10,000 characters** (`py tools/progress.py --title` warns). This section is the only current one: replace it, do not
stack another above it. Older text stays in git: `git log -p -- handoff.md docs/archive`.

Keep each [owner issue](docs/owner-issues.md) until the owner agrees to close it. See the [compositor audit](docs/gpu-compositor.md)
for timings and the [margin audit](docs/wide-margin-audit.md) for wide-view evidence.

**Phase 2 is complete.** P1 and P2v4 are 100.00% (`docs/p2v4-failures.tsv`). A fixture-only matched byte needs a reason in
`docs/reference-reviewed.tsv`. After any change to matched code, refresh the census before trusting `--title`.

**Released** `v2026.12.09-2` (latest). 9 Dec: a late picture no longer holds the game up (issue #4, R95; needs the reporter's word);
RetroArch shader presets, off until a player picks one (issue #1, R96: `` ` `` menu, Picture filters; the reply to the reporter is
not posted). After the release, on master: mission start in 4:3 (R97), the sound's start-up gaps (R98), the screenshot hitch (R100).

**R101, 4K/60 on the default path** (owner: 60 with main and worker p99 at most 12 ms, lossless, at most one frame of latency; 120 later). Done 10 Dec
(all on origin): copy 11.2 to 8.3 ms, collector thread on, rebatch at the turns, the window takes the foreground, objects of several parts placed
natively (1084558d). Visible default, counted from 5 s after each replay's seek: 60.0 on six flights, long2 58.4, airair 55.9; main p99 6.3 to 13.3.
**Copy ahead** (`F117_COPY_AHEAD=1`, opt-in; owner approved one frame of latency): the next picture's render copy runs on its own thread
(`copy_ahead_main` in main.c; published and planned at the end of the pass, taken where the early copy ran; drained at seeks, live settings
and the end). Identical copies, one pass later (fixed cadence, long2 from the start, 758 copies). Visible (`base9`): 60.0 on seven flights,
at most 0.05% over 20.9 ms, main p99 1.0 to 1.3 ms; runway 59.9, 0.23%, all at its 3D entry (1.30 to 1.35 G, as in the default; owner, 10 Dec: the 3D entry does not count).
**Next, in order:** (1) the hot-moments visible run (`D:/F117A-Scratch-Files/default4k-1209/baseline_hot.py default ahead`, about 12 min:
airair 5.4 to 6.0 G, long2 10.35 to 10.9 G, runway to 1.6 G; copy the current exe and every `*.dxil` into `basehot/app` first) and
`restat.py basehot/*`: it confirms the taskbar fix (`[taskbar] ... on top of it N times` in out.txt) and splits the worker's p99 (about 18 ms
with the copy ahead) into the fence wait (`fence_ns`, the vsync-held wait for the set's previous picture) and work. (2) If the worker's work is
within 12 ms: show the owner the numbers, then make the copy ahead the default (full eight-flight run, gate). (3) Pools: the composite's 8, the
copy's 8 and the GPU setup's 8 (`F117_SETUP_THREADS`) oversubscribe 16 cores; 6 + 6 measured better hidden (worker p99 13.4 to 10.6).
(4) Cheaper copy towards 120. (5) Removing `F117_STAGE2`/`F117_PIPELINE` only with the owner's OK.
**Fade (committed 10 Dec):** every far object gets R47's fade (`F117_FAR_FADE_ALL=0` off). Gate `fadeall`: all but the picture guards pass; with the fade off the guards are identical; on, 511 pixels in 90 guard pictures differ, all darker (`D:/F117A-Scratch-Files/default4k-1209/fadecheck.sh`). Guard baselines still pre-fade: run new ones (`guards.sh baseline`, both baselines) before the next gate.
**Measuring traps (10 Dec):** test exes need every `*.dxil` beside them, or the CPU compositor runs (591 ms a picture); replay stats must start
after "replay seek done" (the seek shows pictures flat out); a run's first 2 s of copies differ run to run in every build (compare after them);
the taskbar can sit over the full-screen game after any focus change (the game now marks itself and checks once a second); never use
`start /wait` from Git Bash (it opened an error dialog on the owner's screen); ask before any visible run and keep it short.
Docs: docs/gpu-compositor.md last section, R101 in docs/owner-issues.md.

**Also open:** R93 and R94 await the owner (R94 needs testers' hardware); R98 not yet heard on a real sound device.

**Baselines.** `dd47aec12ff0547b` is the required hash at 4.8 G (`guards.sh statehash`). Source `private/step6/gate_env.sh`
(`+ F117_FLAT_UNSCALE=0` against older baselines) before guard checks. Gate: `private/step6/gate.sh NAME` (latest:
`copyahead`, 10 Dec). Run bash scripts with `C:/Program Files/Git/bin/bash.exe` (never WSL).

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
