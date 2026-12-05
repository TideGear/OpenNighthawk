# Handoff

## Current state: 4 December 2026 (read first)

**Limit this file to 10,000 characters** (`py tools/progress.py --title` warns). This section is the only current one: replace it, do not
stack another above it. Older text stays in git: `git log -p -- handoff.md docs/archive`.

Every owner report is a row in [docs/owner-issues.md](docs/owner-issues.md): read it first, and never drop a row until the owner
agrees. Renderer measurements are at the end of [docs/gpu-compositor.md](docs/gpu-compositor.md), the margin facts in
[docs/wide-margin-audit.md](docs/wide-margin-audit.md). Scores: `py tools/progress.py --title`.

**Phase 2 is complete.** P1 and P2v3 are 100.00%. A fixture-only matched byte needs a reason in
`docs/reference-reviewed.tsv`. After any change to matched code, refresh the census before trusting `--title`.

**Start here (4 Dec, 23:00).** The active goal is in `docs/goal.md` (R72 follow-ups, replays, R39 4K/60).

1. **The renderer gate is red: the picture baseline no longer reproduces.** After R88 (item 2), the picture guards
   (CPU and GPU, 3.9-4.8 G) differ from `private/renderer-bench/baseline-farair` (written 15:39) on every frame: near
   3900016397 gives `f63f1a1be064c3fb`, the baseline `1ac75450abab3eab`. **It is not a code change:** the exact 17:25 exe kept in
   Desktop\ONTests, which passed the gate at 17:57 (`private/step6/codex_r72_final_20261204.txt`), now gives the new hashes, and so
   does the 651c46d source. Ruled out: shaders, GPU driver, AppData settings, F117*/SDL variables, bench session, ini, save. Machine state is unchanged (the pre-R88 rule still ends at `0e01e124b129d6d3`).
   Next: find which presentation input changed after 17:31 (a file beside the exe, a cache, the date); compare an
   `F117_PRESENT_SHOTS` picture at 3900016397. Never rewrite the baseline before the cause is known. Short repro (CPU, about 90 s):
   `F117_DECAL_SIMPLE=0 F117_HW_RASTER=0 BENCH_WORK=D:/F117A-Scratch-Files/short EXITAT=3902000000 tools/renderer_bench/bench.sh n near F117_REPLAY_FIXED_CADENCE=1 F117_PRESENT_HASH_FROM=3900000000 F117_REMASTER_THREADS=8`
2. **R88 (committed with this handoff).** R84/R85's exact 25-clock IRQ0 deadline broke recordings since 5 October
   (the bench flight crashed; the f2412d2 gate captured no pictures). A held IRQ0 is now taken at the first device
   event after its deadline: October recordings agree across engines and slicings, bench pictures equal the old rule's, and the
   bench final hash is now `dd47aec12ff0547b`, which `guards.sh statehash` requires (`docs/parity-audit.md`, R88).
3. **CI** failed on eef6b89 and f2412d2: `tests/test_present_lines.c` still used the removed marker `origin` field. Fixed here.
   Lesson: after a struct change, build all targets before ctest.
4. **Owner review:** R64, R65, R67, R69 to R71, R73 to R77, R79 and R81 to R83, R86 (ONShots has before/after stills for most;
   R64, R65, R67, R69, R70, R71 and R76 have none labelled).

**Remaining goal work after the gate is green:** rerun the route gate and unsharded `func_lockstep` on the final build (both last ran
before R88); the opt-in A3 scan (`GATE_SCAN=1`; flags 8.10, 14.10, 6.10/6.60, 2.25 G); R87 exterior smoke (no W record from the
1E42:0188 sprite thunk, untraced); R39 hidden 4K rebaseline and CPU/GPU diagnosis, then the acceptance matrix (ask before visible
runs); full gate alone, ONTests refresh and hash check, `docs/goal.md`.

**Hardware drawing is the default** (owner, 3 Dec); `F117_HW_RASTER=0` turns it off and the guards pin it off (exact compositor).
**Renderer evidence** (`docs/renderer-audit.md`): R72 closed; precipitation likely absent. Replay each flight with
its own sound setup (same file), and take the Original's picture before blaming Remastered:
`D:/F117A-Scratch-Files/partb1203/o2.sh FLIGHT CLOCK original|enhanced|remastered TAG`.

**Staging a view:** merge key records in clock order into a copy of a recording's `input.log` (Shift+F2: `K <clock> 2A`, `3C`, then `BC`, `AA`).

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
- The bash tool eats backslashes and a Python heredoc turns `\n` in C strings into real newlines: write patch scripts to a file.
  Encode a script's whole output before opening a file for writing, because a failed write truncates it.
- A worktree needs `tools\build.cmd "-DF117R_GEN_DIR=C:/Users/Tideg/f117-recomp-local/gen"`, or the lockstep tests are not registered.
- Do not compare the app with `F117R_NO_MATCHED=1`: translated code then jumps past the sound hooks, so the end state differs.
- A matched routine that shares its entry with a drawing observer must record before it can decline (`tests/test_observe_order.py`).
- Worktrees under `D:/f117-wt`, `rescue/*` branches and stashes are kept until the owner agrees to delete them. Never push `rescue/*`:
  some carry private overrides and the repository is public.

## Owner decisions in force

Scoring decisions with dates are in [docs/progress.md](docs/progress.md); this is what governs daily work.

- **Parity target is the original on its own hardware, not DOSBox**; gameplay and logic parity outrank rendering.
  Keep all original graphics; no vector replacements.
- **Phase 3 features are off or inert unless asked for:** `--crt`, `--subtitles`, `--sound`, `--remap`, `pad-*`, `--watch` and the
  settings menu (Ctrl+Alt+S) change nothing in the game's logic.
- **Normal play:** 15 Hz / 60 MIPS, all 33 normal-play fixes on (`--fix QUIZ` adds the quiz option, off by default; Q11 was retired on 1 November). Parity
  commands use `--fix none`.
- **Never weaken a check to go faster.** Safe optimisation and parallelism are approved; batches of 30-50 routines
  per gate; no proof agents during a gate.
- **No screen takeover, no sound:** emulators run headless, silent and hidden; ask before anything visible.
- **Fixes to accepted bodies are re-proved and gated before they are committed as accepted.**
- Keep going item by item; ask only on policy. The owner is not a software engineer: explain trade-offs plainly.

## Traps

For matching work (writing bodies, lockstep, batches), read the end of [docs/repeated-processes.md](docs/repeated-processes.md#matching-work-workflow-and-traps) first.

- **Test hygiene (from R44 item 6, closed 25 Nov):** host acceptance `transport-and-screen-edge` fails under machine load and passes alone; the gate runs host acceptance alone in stage 2, but the load sensitivity itself is not explained. Find what it times and make it load-independent, or document why it must run alone.

Tools and shells:
- `tools\build.cmd` runs from PowerShell (through Bash it hangs; PowerShell `*>` writes UTF-16 logs).
- In Bash or a heredoc, a backslash in an edit (`\n`, a route's `\r`) can be eaten: write it from Python with
  `chr(92)`. Git Bash rewrites `/FI`-style arguments to paths: use PowerShell for `tasklist` filters.
- A background wrapper shell can report "completed" while its job still runs: wait on the result file.
- Stopping a task does not kill a Python `multiprocessing.Pool`'s children: kill the tree.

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
- **Full gates:** the owner lifted the 1 November limit on 3 November ("remove the gate limitation. do gates at will"); run one when a change needs it. A gate compiles the main working tree, so keep it clean while one runs. Unfiltered `ctest` starts the long machine gates; use `ctest -R "host_|remaster|presentation"` for the quick set.
- **Commit and push together**, each verified step; commit titles start with the `progress.py --title` line.
  Stage files by name; never stage the owner's `4k60.bat` or `original-fixed.bat`.
- **Public repo, code only:** no game data, generated C, raw captures or private-project references
  ([docs/provenance.md](docs/provenance.md)).
- Long commands (over about 30 s) run in the background. While waiting, do a doc pass over every `.md`.
