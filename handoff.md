# Handoff

## Current state: 3 December 2026 (read first)

**Limit this file to 10,000 characters** (`py tools/progress.py --title` warns). This section is the only current one: replace it, do not
stack another above it. Older text stays in git: `git log -p -- handoff.md docs/archive`.

Every owner report is a row in [docs/owner-issues.md](docs/owner-issues.md): read it first, and never drop a row until the owner
agrees. Renderer measurements are at the end of [docs/gpu-compositor.md](docs/gpu-compositor.md), the margin facts in
[docs/wide-margin-audit.md](docs/wide-margin-audit.md). Scores: `py tools/progress.py --title`.

**Phase 2 is complete.** P1 and P2v3 are 100.00%. P2v3 counts every code byte; a matched byte that only a fixture runs needs a
reviewed reason in `docs/reference-reviewed.tsv`. After any change to matched code, refresh the census before trusting `--title`.

**In progress, in this order:**

1. **Hardware drawing is the default** (3 December, the owner's yes after full-screen timing: busy flights 47 to 57 pictures a second;
   `docs/gpu-compositor.md`, last section). `F117_HW_RASTER=0` turns it off; the picture guards and the gate's live and shot checks pin it off, because they check
   the exact compositor. The renderer gate's state check now compares with the interpreter, and the picture baselines were rewritten (`docs/renderer-audit.md`).
2. **Renderer audit (R72), in progress.** Method, findings A1-A5 and the active goal: `docs/renderer-audit.md` and `docs/goal.md`.
   The owner approved the fast audit and broad setup sweep; A2 and A3 remain deferred unless comparison points at them. Runway's 12
   untriaged regions are in `D:/F117A-Scratch-Files/audit1`. Report the fast path's scanner apart from the gate's verdict.
3. **Open rows in the issue list.** R64, R65, R67 to R71 and R73 to R75 wait for the owner's look.

**Seek experiment, 3 Dec late:** `--seeked` is experimental: at runway 2.1 G the game hashes match a full replay, but both pictures
differ because their smooth-clock fractions differ. A 20-second warm-up matched both full-replay images at that sample; more proof is
needed. Details: `docs/renderer-audit.md`.
A seven-flight exploratory 4:3 scan completed at `audit-suite-seek`: all 148 captures exited successfully, paired game hashes match,
and the updated report lists 319 threshold regions plus 24 shoreline candidates, each with a crop. Eight pairs have native-size
pictures and may not be 3D; the 4.1 G runway picture is a crash screen. These are untriaged candidates, not confirmed defects.
The sorted outside-view keys are in `audit-staged-long2-v2/input.log`. One wide hardware sample per route found no threshold regions
(`audit-hardware-five`, `audit-hardware-theatres`). Next prove seek equivalence more broadly, cover settings and triage.
`py` did not find Python here; use `C:/Users/Tideg/AppData/Local/Programs/Python/Python312/python.exe`. Leave `tools/sound_board_*` alone.

**Staging an outside view:** insert key records into a copy of a recording's `input.log` (Shift+F2: `K <clock> 2A`, `K <clock> 3C`, then
`BC`, `AA`); `D:/F117A-Scratch-Files/partb1203/pict5.sh hit CLOCK_M MODE` with `PRES=original|enhanced|remastered` takes three pictures
there. Do not poke the view word `[C0A6]`: it skips the game's view-change handling and gives a wrong camera. `F117_DOT_RET_LOG=1` lists a
render copy's projection calls by return address.

**Also open:**

- The route gate has not run since `ce090f1`, nor has `func_lockstep` without its 5-minute limit. `ctest -E func_lockstep` last passed
  861 of 861 on 3 December.
- `tools/presentation_check.py` over all routes with random slices (`F117R_SLICE=SEED`) has not run.
- Five sessions recorded on 3 to 5 October at `ips=9000000` still diverge on replay.
- The fast path (Stage 2 with the pipeline) crashed once at a mission start (0xC0000005) and has not done so again.
- No recorded route flies with the PC-speaker or Roland driver; recording some would let routes reach their flight sounds.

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

- `.\tools\build.cmd` from PowerShell. Run headless with `SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy`. Python is `py`, not `python`.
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
