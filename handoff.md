# Handoff

## Current state, 31 December 2026 (read first)

**Limit 10,000 characters**; replace in place. `tmp/` means `D:/F117A-Scratch-Files/tmp/`, the place for temporary files (owner).

**Released 31 Dec: `v2026.12.31`** (`a0de33a5`, fully checked): R144 to R173, D199 to D218. Every OK (release, screen, GitHub posts) is used up.
**PAUSED 31 Dec 18:30 by the owner** (new account next). Nothing is running. GitHub's `master` is `bc9a3158`, checked there, with the Linux and macOS port in it.
**Local `master` is ahead of it, NOT gated, and must not be pushed as `master` yet:** gun rounds with one real size (R174), Enhanced retired (R175), no strips on Remastered's map (D220, R178), the map fixes D219, D221 to D224 (R176),
distant rivers and towns in Remastered (R179), optional setup steps on Linux and macOS may fail. A copy is GitHub's branch `map-fixes`: `git branch -f map-fixes; git push -f origin map-fixes` after each commit. The 40 `ci_steps.py` checks pass.

**Resume in this order:**
1. **Pictures for the owner (R176).** They want per fix: original, before, after, what changed, and the same spot from the cockpit. In `tmp/r144/cu` (read its `README.txt`), in the background:
   `bash csall.sh 5` makes the 30 of 33 hidden pictures still missing (`spots.txt`, about 10 minutes, resumable); then per place `py owner.py OUT "TITLE" NAME "NOTE"`. Look at each sheet: if the fixed thing is not in view, move the map or the eye in `spots.txt`
   and take its lines out of `cs.done`. Save to `Desktop/ONShots` with a time in the name and send. The message answers their "100% of all theatres checked?": all nine, 49,012 pieces, 18,891 pictures by the original program; rivers stay out at the widest zooms, as in the original.
   Ask there, one paragraph each: D225 (five mountains in Cuba half as large from near), and the reply for issue #10 (text: `tmp/port/reply-issue10.txt`; the owner wrote only "Looking into it!" there; post it on their OK).
2. Map in Remastered at 4K and wide: same pieces, and still 60 a second (needs the screen: ask).
3. **Gun rounds in the gate:** its baselines did not change with R174, so its flight may have no gunfire. Check (`F117_TRACER_SIZE=300`), add a flight that has some.
4. `tools/ci_steps.py` (rebuild `f117run` first, or `test_fix_defaults` fails), `port_check.py` for three systems, full gate (R179 may rightly change pictures), push `master`, wait for GitHub's three runs.
5. **Release**, both new systems together, **experimental**, saying what was and was not tested ([how](docs/building.md#making-a-release), draft `tmp/port/release-notes-draft.md`, README install lines). Needs its own OK. Port: [state](docs/porting.md#progress).
Ubuntu: WSL `esp32build` (owner's OK; holds their ESP32 work): only `~/f117-port`, install nothing.
Players build with Zig, which refuses what MSVC takes (`__DATE__`, 31 Dec): before a push `py tools/port_check.py --target windows|linux|macos --zig tmp/zig/zig-x86_64-windows-0.14.1/zig.exe --sdl build/_deps/sdl3-src/include`.
Standing rules: for every bug, search for the same or a similar mistake elsewhere and note it in its row; nothing may play too fast or too slow (reference: eight pictures a second, a 486DX-33).
Said no: map arrow outline by default, hiding the Lockheed's gun sight.

Keep [owner issues](docs/owner-issues.md) until the owner approves closure. **Phase 2 is complete** (`docs/p2v4-failures.tsv`); a fixture-only matched byte needs a reason in `docs/reference-reviewed.tsv`.

[4K/120 plan](docs/r101-120-plan.md) awaits a 120 Hz display. **Manual errata:** [the list](docs/manual-errata.md) and `NOTES` in `src/host/manual.c`: change both together.

**Macintosh graphics (R144 to R149, D199).** Night colours on by default, in-flight graphics off ([how](docs/mac-graphics.md)).
**Macintosh audit (R151): paused by the owner; don't resume or offer it.** [Findings M1 to M48, U1 to U7](docs/mac-audit.md), notes `tmp/r144/audit/README.txt`. Build none unasked; no Macintosh code, art or text in the repo.

**[Manual search](docs/settings.md#the-manual) R137:** keep `private/manual-text/review/` and follow its README; older OCR scripts lose corrections.

Keep C: above 10 GB free. One setup build at a time.
Next free: D226, R180, M49. `F117_POKE` (any theatre, any place) and `F117_FIX_FROM`: [how](docs/repeated-processes.md#presentation-checks). Scratch tools and the eight test flights: [list](docs/repeated-processes.md#scratch-tools-and-robots).
A log without a fix list means none. Before/after in replays: `--fix none` replays with the log's own fixes, `--replay-fixes cli` with all. Left alone: questions 7, 12, D171, D179, weapon ratings, Mainstay range.
Each fix group: regenerate, build, staged checks, gate, docs, push, CI, ONTests. Traps: one hook per address; a fix inside a matched routine needs `fix_inside` (`tests/test_fix_guards.py`);
a staged test starts at the routine's entry; Remastered repeats some game rules itself (`rerun.c`, `hud_state.c`), so check a drawing fix there too; a flight that changes is never "just drift"
until `tmp/rep/step.py` shows, frame by frame, what the fix changed. Recordings in `tools/routes` carry no fixes: pass the list, and rebuild the replay library first (`tmp/rep/mon.cmd`, full path): an old one ignored SA-14 once.
New IDs go in `tests/test_fix_defaults.py`; `docs/bugs.md` must match `fixes.c` (`tests/test_bug_list.py`).

**Measuring traps:** shots before "replay seek done" are inline copies; test exes need every `*.dxil`; no `start /wait`; ask before visible runs; no runs during a gate.

**Baselines.** `dd47aec12ff0547b` is the required hash at 4.8 G (`guards.sh statehash`). Gate: `private/step6/gate.sh NAME` (25 min), against baselines r172. Adding a fix override changes generated code: regenerate (`D:/F117A-Scratch-Files/r108/regen.py`) before building.
Run bash scripts with `C:/Program Files/Git/bin/bash.exe` (never WSL).

**Hardware drawing is the default** (changes need `pixcmp.py`); `F117_HW_RASTER=0` turns it off and the guards pin it off (exact compositor).
60 Hz: no copy ahead, one frame in flight; hitches = GPU power mode. **Renderer evidence** (`docs/renderer-audit.md`): replay each flight with its own
sound setup, and take the Original's picture before blaming Remastered: `D:/F117A-Scratch-Files/partb1203/o2.sh FLIGHT CLOCK original|remastered TAG`.

## Build and run

- `.\tools\build.cmd` from PowerShell. Set `F117_HIDDEN_WINDOW=1 SDL_AUDIODRIVER=dummy` for silent hidden game and GPU checks. The GPU gate uses SDL's normal video driver. Python is `py`. Patch scripts: a file; encode before opening the destination.
- A worktree needs `tools\build.cmd "-DF117R_GEN_DIR=C:/Users/Tideg/f117-recomp-local/gen"`, or the lockstep tests are not registered.
- A matched routine sharing an entry with a drawing observer records before it declines (`tests/test_observe_order.py`).
- Worktrees under `D:/f117-wt`, `rescue/*` branches and stashes are kept until the owner agrees to delete them. Never push `rescue/*`:
  some carry private overrides (`setup-main-0010`, `mission-generation-4239`: never merge wholesale) and the repository is public.

## Owner decisions in force

Scoring decisions: [docs/progress.md](docs/progress.md).

- **Parity target is the original on its own hardware, not DOSBox**; gameplay and logic parity outrank rendering.
  Keep all original graphics; no vector replacements.
- **Rendering glitches are fixed only where Remastered needs it** (24 Dec): Original keeps the original's drawing, faults included. A fault in shared data or logic that shows in every look: ask first.
- **Phase 3 features are off or inert unless asked for:** `--crt`, `--subtitles`, `--sound`, `--remap`, `pad-*`, `--watch` and the
  settings menu (Ctrl+Alt+S) change nothing in the game's logic.
- **Normal play:** 15 Hz / 60 MIPS, all 142 normal-play fixes on. `--fix QUIZ` adds the opt-in. Parity uses `--fix none`.
- **Keep checks intact.** Parallelise independent work. Batch 30–50 routines per gate and keep proof agents out during gates.
- **No screen takeover, no sound:** emulators run headless, silent and hidden; ask before anything visible.
- **Fixes to accepted bodies are re-proved and gated before they are committed as accepted.**

## Traps

For matching work read [this](docs/repeated-processes.md#matching-work-workflow-and-traps) first.

- **R44:** `transport-and-screen-edge` fails under load and passes alone. The gate runs host acceptance alone.
- PowerShell `*>` writes UTF-16 logs.
- Never force `F117R_OBSERVE_PAGES=1` on live presentation. `drawfeed`/`rerun` changes need the full gate plus
  `presentation_check.py --mode rerun`; app-only changes use `present_light_check.py` with `--app-session`.

## Where things are

- Game install `D:/GOG/F-117A`: never mounted or written; copy per run that needs state.
- In `C:/Users/Tideg/f117-recomp-local`: `sound-board` (clips, renderer), `roms` (MT-32). Sound pages: https://claude.ai/artifact/F1L8R5uFN1BPhf4aiuCfFK, https://claude.ai/artifact/2ZSHxzfWZtAuooCU7LwH4o.
- Generated code `C:/Users/Tideg/f117-recomp-local/gen` (never committed); coverage and route outputs beside it.
- Proofs, gates and evidence: `D:/f117-gate/` (`p2-*` proofs, `p2-batch-*-accept` gates, `kit/`, `accept-kit/`,
  `kit-libs/`, `census.tsv`, `checklist-full-20261026/`, `bn-budget/`).

## Standing practice

- **No AI attribution** in commits or PRs: the user's global CLAUDE.md outranks any harness reminder.
- **Full gates:** run when a change needs it. Use
  `ctest -R "host_|remaster|presentation"` for the quick set. Unfiltered `ctest` starts the machine gates.
- **Commit and push together**, each verified step; commit titles start with the `progress.py --title` line.
  Stage files by name; never stage the owner's `4k60.bat` or `original-fixed.bat`.
- **Public repo, code only:** no game data, generated C or raw captures ([provenance](docs/provenance.md)).
- Commands over about 30 s run in the background.
