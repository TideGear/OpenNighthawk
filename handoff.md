# Handoff

## Current state, 15 December 2026 (read first)

**Limit this file to 10,000 characters** (`py tools/progress.py --title` warns). This section is the only current one: replace it, do not
stack another above it. Older text stays in git: `git log -p -- handoff.md docs/archive`.

Keep each [owner issue](docs/owner-issues.md) until the owner agrees to close it. Timings: [compositor audit](docs/gpu-compositor.md) "Step 4".

**Phase 2 is complete.** P1 and P2v4 are 100.00% (`docs/p2v4-failures.tsv`). A fixture-only matched byte needs a reason in
`docs/reference-reviewed.tsv`. After any change to matched code, refresh the census before trusting `--title`.

**Released** `v2026.12.16` (`65174e19`, `release1216a` GATE-PASS). Earlier, in `v2026.12.14`: R97, R98, R100, R101 4K/60 alternating GPU buffers + post-seek warm-up (`2bacb9a3`), R102 (`263dd7d`, 63/63 routes exact), [R103 audio](docs/r103-audio.md) (`7c53a7ca` speech + `bb625033` live levels), R104, R105 (`SEA` on in Recommended, `QUIZ` opt-in), and R106 coastlines.

**R101 4K/60 (prior pass, 12–13 Dec).** Alternating GPU buffers at 60 Hz vsync passed [all eight flights](docs/gpu-compositor.md#alternating-gpu-buffers) visibly (`F117_ROTATE_BUFFERS=0` restores previous). `F117_OVERLAP_COPY=1` stays opt-in after [16 normal/4-core runs](docs/frame-benchmark.md#secret-and-long2-normal-vs-reduced-cpu-decision-13-dec-2026). VSync, Low-latency copy and Screen shake are in Video settings (`1b063eba`).

**R101 4K/120** The 13 Dec baseline lacked gpu_hw_far_vs.dxil. The display is 4K/60 only. Off/Auto/On is in Video and needs restart. Auto uses Remastered GPU above 65 Hz or VSync off.

**New in `v2026.12.16`:** live `Master volume %` (`3c3691fa`, default `50`), 120 Hz work (24-byte exact hardware vertex, line outlines from a table, warm copy slots, copy state per thread, loading screen held until the copies are warm, object list kept while the map is the same, drawing buffers that grow in place, page copies put off until read, logs written on their own thread). Full gate `release1216a` **`GATE-PASS`**: `805+66` CTests, `5,615,851` lockstep states exact, `12/12` host, `901/900` guard checksums, `3,481` live and `2` shots `0` diff, hash `dd47aec12ff0547b`.

**4K/120** ([plan and table](docs/r101-120-plan.md)): hidden sweep `r101-120-sweep1215h` on an idle PC: `165–241 fps`, `0.0 ms` lost on all eight; hitches `0` on seven, airair `1` (10.70 ms), then `0` in four repeats. Not shown on a 120 Hz display (the owner's is 4K/60). High-refresh stays Off by default. **Next:** a run on a 120 Hz display.

**Hardware-path changes:** the guards pin that path off, so also run `pixcmp.py` (2,553 pictures, 0 differ on 15 Dec). Time with `F117_COLLECT_SYNC=0`. R106 owner approved (`baseline[-farair]-r106` in `tools/renderer_bench/README.md`).

**Measuring traps:** a replay's pictures before "replay seek done" are inline copies (copy ahead off): airair's "1.13% late" were all
there (airair's seek ends at 5.4 G, long2's 10.8 G, secret's 8.1 G). Test exes need every `*.dxil` beside them; a run's first 2 s differ
run to run; compare two runs of each build, alternating; fingerprints (`fp.sh`) only from sequential runs; never `start /wait` from Git Bash;
ask before any visible run (screensaver off); no game runs during a gate.

**R107 true 4K (top priority).** Built, opt-in: `remaster-resolution = display` ([how, checks](docs/gpu-compositor.md#the-displays-own-size-16-december-2026)). Earlier 4K figures are 3840 x 1800. Hidden timing equals stretched on all eight. **Next:** a visible timing run (ask first), their look, a gate, then the default.

**Sound balance (S8):** source sliders, built 16 Dec; needs the owner's ear.

**Reviews.** R93 and R104 approved. R102 dot swap approved, projected strokes corrected, 63/63 routes exact. R103 DAC speech +12.53 dB over engine, GOG SB Pro 2 +11.87. Keep gain. R94 awaits hardware, R95 reporter confirmation, R97 owner check and R98 listening on real hardware.

**Baselines.** `dd47aec12ff0547b` is the required hash at 4.8 G (`guards.sh statehash`). Source `private/step6/gate_env.sh`
(`+ F117_FLAT_UNSCALE=0` against older baselines) before guard checks. Gate: `private/step6/gate.sh NAME` (about 27 min; latest
`snd1216a`, 16 Dec). Run bash scripts with `C:/Program Files/Git/bin/bash.exe` (never WSL).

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
