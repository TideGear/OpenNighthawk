# Handoff

## Current state: 11 December 2026, early (read first)

**Limit this file to 10,000 characters** (`py tools/progress.py --title` warns). This section is the only current one: replace it, do not
stack another above it. Older text stays in git: `git log -p -- handoff.md docs/archive`.

Keep each [owner issue](docs/owner-issues.md) until the owner agrees to close it. See the [compositor audit](docs/gpu-compositor.md)
for timings and the [margin audit](docs/wide-margin-audit.md) for wide-view evidence.

**Phase 2 is complete.** P1 and P2v4 are 100.00% (`docs/p2v4-failures.tsv`). A fixture-only matched byte needs a reason in
`docs/reference-reviewed.tsv`. After any change to matched code, refresh the census before trusting `--title`.

**Released** `v2026.12.09-2` (latest): issue #4 (R95, needs the reporter's word), RetroArch presets (R96). On master since: R97, R98, R100.

**R101, 4K/60 on the default path: met 10 Dec** (owner: 60, main and worker p99 at most 12 ms, lossless, at most one frame of latency; 120 later).
Copy ahead is the default (`F117_COPY_AHEAD=0` off; guards pin it off, the gate's `ahead` check compares one picture later); the 2D picture is drawn
beside the GPU setup (`F117_PICTURE_THREAD=0` off); the window is topmost while full screen and in front (`F117_FULLSCREEN_TOPMOST=0` off); the
palette upload is 512-aligned (SDL's D3D12 made a buffer per unaligned upload: the 25-45 ms stall). Final visible `base13`: eight flights 60.0,
one picture over 20.9 ms (airair 6.9207 G), taskbar on top 0 times. That picture (11 Dec): the main thread waits 9.2 ms for the copy at its
~14 ms peak (far scenery 8.5 ms, 42,000 picks); fixed only by a cheaper copy. `F117_SLOW_FRAME_TRACE=1` prints the build's steps per pass.
**Next: a cheaper copy** (far scenery first; 11 Dec: the sort runs beside the batch, about 1 ms off the peak, gate passed; no single hot step left, instancing is the big cut; gpu-compositor.md "Step 4") towards 120 and zero added latency; `F117_STAGE2`/`F117_PIPELINE` removal only with the owner's OK.

**R102 (11 Dec, gate `r102glide` passed; owner to review the clips):** clean dot-to-model swap with a glide onto the model's drawn
centre (`F117_AIR_SWAP`, `F117_AIR_SWAP_PX` 0, `F117_AIR_GLIDE` 30), precise far dots without the half pixel (`F117_FAR_AIR_PRECISE`),
the half pixel off the weapon box and tracers (`F117_FINE_HALF_PIXEL=0` undoes). Projectiles have no gap. Clips and the box picture in ONShots
(`20261211-0*`). Diagnostics: `F117_AIR_REC_LOG`, `F117_AIR_SWAP_LOG`, `F117_PROJ_SWAP_LOG`. Hidden runs: `D:/F117A-Scratch-Files/default4k-1209/hid.py`
(`HID_SUB="old|new"` edits the ini, e.g. `presentation = original`).
**GitHub #5 (no reply needed):** R103 fixed 11 Dec: DOSBox Pure's Sound Blaster takes ASOUND's DAC arm; ours had
none, so the OPL arm played; `adlib-speech = dac` (default) decodes the levels to DAC samples (owner to listen, ONShots `20261211-023500-r103-*`). R104: zoomed-in map, the white triangle lost on the white nav line: read the matched
colours and order first.

**Measuring traps:** test exes need every `*.dxil` beside them; replay stats start after "replay seek done"; a run's first 2 s of copies differ
run to run; flights run at different MIPS (seek in game seconds); never `start /wait` from Git Bash; ask before any visible run (screensaver off).

**Also open:** R93 and R94 await the owner (R94 needs testers' hardware); R98 not yet heard on a real sound device.

**Baselines.** `dd47aec12ff0547b` is the required hash at 4.8 G (`guards.sh statehash`). Source `private/step6/gate_env.sh`
(`+ F117_FLAT_UNSCALE=0` against older baselines) before guard checks. Gate: `private/step6/gate.sh NAME` (latest:
`r102glide`, 11 Dec). Guard baselines include R47's fade for every far object (old: `*-prefade-20261210`). Run bash scripts with `C:/Program Files/Git/bin/bash.exe` (never WSL).

**Hardware drawing is the default** (owner, 3 Dec); `F117_HW_RASTER=0` turns it off and the guards pin it off (exact compositor).
**Renderer evidence** (`docs/renderer-audit.md`): R72 closed; precipitation likely absent. Replay each flight with
its own sound setup (same file), and take the Original's picture before blaming Remastered:
`D:/F117A-Scratch-Files/partb1203/o2.sh FLIGHT CLOCK original|enhanced|remastered TAG`.

**Staging a view:** merge key records into a copy of `input.log` (Shift+F2: `K <clock> 2A`, `3C`, `BC`, `AA`), or `F117_POKE=CLOCK:43B86:8400` (long2 chase view).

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
