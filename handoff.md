# Handoff

## Current state: 9 December 2026 (read first)

**Limit this file to 10,000 characters** (`py tools/progress.py --title` warns). This section is the only current one: replace it, do not
stack another above it. Older text stays in git: `git log -p -- handoff.md docs/archive`.

Keep each [owner issue](docs/owner-issues.md) until the owner agrees to close it. See the [compositor audit](docs/gpu-compositor.md)
for timings and the [margin audit](docs/wide-margin-audit.md) for wide-view evidence.

**Phase 2 is complete.** P1 and P2v4 are 100.00% (`docs/p2v4-failures.tsv`). A fixture-only matched byte needs a reason in
`docs/reference-reviewed.tsv`. After any change to matched code, refresh the census before trusting `--title`.

**Released** `v2026.12.09-2` (latest). 9 Dec: a late picture no longer holds the game up (issue #4, R95; needs the reporter's word);
RetroArch shader presets, off until a player picks one (issue #1, R96: `` ` `` menu, Picture filters; the reply to the reporter is
not posted). After the release, on master: mission start in 4:3 (R97), the sound's start-up gaps (R98), the screenshot hitch (R100).

**Next: 4K/60 on the default path (R101; owner, 9 Dec: 60 with a 12 ms p99, lossless first, 120 later).** 10 Dec: copy 8.3 ms (was 11.2), the collector thread on by default, the slow copies at the turns re-batched,
the game window takes the foreground (behind VS Code it ran 51 instead of 58), objects of several parts placed natively (airair). In front: 60.0 on runway, late, long1, busy; 59.8 3 Dec; 59.5 secret; 57.4 long2; 49.5 airair
(before the multi-part change; `D:/F117A-Scratch-Files/default4k-1209/baseline7.py`, base7). Interval p99 about 19 ms: the game step and the copy run back to back on the machine's thread.
Owner, 10 Dec: (1) run the render copy one picture ahead on its own thread, identical output (`F117_COPY_FP`), one frame of latency; `F117_PIPELINE` is not this (it pipelines the worker's setup) and `F117_STAGE2` changes the output;
(2) then make the copy cheaper. Owner question open: objects of several parts keep the pre-R47 fade. Details: docs/gpu-compositor.md, last section.

**Also open:** R93 and R94 await the owner (R94 needs testers' hardware); R98 not yet heard on a real sound device.

**Baselines.** `dd47aec12ff0547b` is the required hash at 4.8 G (`guards.sh statehash`). Source `private/step6/gate_env.sh`
(`+ F117_FLAT_UNSCALE=0` against older baselines) before guard checks. Gate: `private/step6/gate.sh NAME` (latest:
`gate_20261209_r97`). Run bash scripts with `C:/Program Files/Git/bin/bash.exe` (never WSL).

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
