# Handoff

## Current state, 31 December 2026 (read first)

**Limit 10,000 characters**. Replace in place.

**Released 31 Dec: `v2026.12.31`** (`a0de33a5`; gate `final1231`, GitHub's checks, PC parity, five installs and 4K 60 on that build passed): R144 to R173, D199 to D218. That OK is used up: the next release needs a new one, and so does anything on the screen.
**Now: the Linux and macOS port (R163), ordered 31 Dec 11:31**: [state and next steps](docs/porting.md#progress).
1. The port is in `master`, gated. Trust GitHub's Linux run for Vulkan mistakes (NVIDIA hides them).
2. **Local `master` is ahead of GitHub, NOT gated:** `cc4afd26` (**R174** gun rounds, **R175** Enhanced retired, D220) and the map fixes after it. Before pushing `master`: `tools/ci_steps.py`, `port_check.py`, full gate. A copy is on GitHub's branch `map-fixes`.
   **R177** (issue #10) is on GitHub; the reply was shown to the owner, post it only on their OK.
   **R176, now** ([row](docs/owner-issues.md), working notes `D:/F117A-Scratch-Files/tmp/r144/cu/README.txt`): the map shows all it is meant to (D219, D221 to D224, built, staged and run over all theatres); left: the 3D side (size class), pictures for the owner
   (original, before, after, difference, from the cockpit), the `MAPS` placeholders in `docs/bugs.md`, 4K timing, asking about D225.
   Gun rounds: baselines made with them equal the old ones, so the gate's flight may have no gunfire: check, add one that has.
3. **Then the release** ([how](docs/building.md#making-a-release), draft notes `tmp/port/release-notes-draft.md`); add both systems to README (install, documentation list).
4. Ubuntu: WSL `esp32build` (owner's OK, 31 Dec; it holds their ESP32 work): only in `~/f117-port`, install nothing. No Vulkan there.
Linux and macOS are released **together, as experimental**, saying what was and was not tested (owner, 31 Dec). Each release needs its own OK.
Players build with Zig, which refuses what MSVC takes (`__DATE__`, 31 Dec): before a push `py tools/port_check.py --target windows|linux|macos --zig D:/F117A-Scratch-Files/tmp/zig/zig-x86_64-windows-0.14.1/zig.exe --sdl build/_deps/sdl3-src/include`, then wait for GitHub's Windows run.
**The owner's goal of 30 Dec, 16:37** (`D:/F117A-Scratch-Files/tmp/r144/README-goal.md`): points 1 to 5 done; point 6, the Macintosh audit, is paused by the owner (`tmp/r144/audit/README.txt`): don't resume or offer it.
Standing rules: for every bug, search for the same or a similar mistake elsewhere and note it in its row; nothing may play too fast or too slow (reference: eight pictures a second, a 486DX-33).
Said no: map arrow outline by default, hiding the Lockheed's gun sight.

Keep [owner issues](docs/owner-issues.md) until the owner approves closure. **Phase 2 is complete** (`docs/p2v4-failures.tsv`); a fixture-only matched byte needs a reason in `docs/reference-reviewed.tsv`.

[4K/120 plan](docs/r101-120-plan.md) awaits a 120 Hz display.

**Manual errata:** [the list](docs/manual-errata.md) and `NOTES` in `src/host/manual.c`: change both together.

**Macintosh graphics (R144 to R149, D199).** Night colours on by default, in-flight graphics off ([how](docs/mac-graphics.md)).
**Macintosh audit (R151): read, third pass written up.** [Findings M1 to M48, U1 to U7](docs/mac-audit.md), [still thin](docs/mac-audit.md#how-sure-the-audit-is), ledgers for [2.1.0](docs/mac-read.tsv) and [2.3.2](docs/mac-read-232.tsv). Build none unasked; no Macintosh code, art or text in the repo.
To turn fixes on partway through a replay: `F117_FIX_FROM=CLOCK:ID,ID`.

**[Manual search](docs/settings.md#the-manual) R137:** keep `private/manual-text/review/` and follow its README; older OCR scripts lose corrections.

- Keep C: above 10 GB free. One setup build. Gate 3 CPU/4 GPU, `D:/F117A-Scratch-Files/gates/NAME/mem.txt`. Check `out.txt` for dead guards. Retry only proven exhaustion.
Next free: D226, R179, M49. `F117_POKE=CLOCK:@OFFSET:HEX[;CLOCK:...]` writes into the flight's data. Scratch tools and the eight test flights: [list](docs/repeated-processes.md#scratch-tools-and-robots).
A log without a fix list means none. Before/after in replays: `--fix none` replays with the log's own fixes, `--replay-fixes cli` with all. Left alone: questions 7, 12, D171, D179, weapon ratings, Mainstay range.
Each fix group: regenerate, build, staged checks, gate, docs, push, CI, ONTests. Traps: one hook per address; a fix inside a matched routine needs `fix_inside` (`tests/test_fix_guards.py`);
a staged test starts at the routine's entry; Remastered repeats some game rules itself (`rerun.c`, `hud_state.c`), so check a drawing fix there too; a flight that changes is never "just drift"
until `tmp/rep/step.py` (one frame at a time, fix on, from the unchanged flight) shows what the fix changed. Recordings in `tools/routes` carry no fixes: pass the list, and rebuild the replay library first (`tmp/rep/mon.cmd`, full path): an old one ignored SA-14 once.
New IDs go in `tests/test_fix_defaults.py`; `docs/bugs.md` must match `fixes.c` (`tests/test_bug_list.py`).

HW changes need `pixcmp.py`.

**Measuring traps:** shots before "replay seek done" are inline copies; test exes need every `*.dxil`; no `start /wait`; ask before visible runs; no runs during a gate.

**Baselines.** `dd47aec12ff0547b` is the required hash at 4.8 G (`guards.sh statehash`). Gate: `private/step6/gate.sh NAME` (25 min), against baselines r172; with the switches of `gate.sh`'s first line off the build equals r148. Adding a fix override changes generated code: regenerate (`D:/F117A-Scratch-Files/r108/regen.py`) before building.
Run bash scripts with `C:/Program Files/Git/bin/bash.exe` (never WSL). Temp files: `D:/F117A-Scratch-Files/tmp` (owner).

**Hardware drawing is the default**; `F117_HW_RASTER=0` turns it off and the guards pin it off (exact compositor).
60 Hz: no copy ahead, one frame in flight; hitches = GPU power mode. **Renderer evidence** (`docs/renderer-audit.md`): replay each flight with its own
sound setup, and take the Original's picture before blaming Remastered: `D:/F117A-Scratch-Files/partb1203/o2.sh FLIGHT CLOCK original|enhanced|remastered TAG` (`enhanced` = `--present rerun`).

**Staging a view:** key records in a copy of `input.log` (Shift+F2: `K <clock> 2A`...), or `F117_POKE=CLOCK:ADDR:HEX,ADDR:HEX`.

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
- **Normal play:** 15 Hz / 60 MIPS, all 137 normal-play fixes on. `--fix QUIZ` adds the opt-in. Parity uses `--fix none`.
- **Keep checks intact.** Parallelise independent work. Batch 30–50 routines per gate and keep proof agents out during gates.
- **No screen takeover, no sound:** emulators run headless, silent and hidden; ask before anything visible.
- **Fixes to accepted bodies are re-proved and gated before they are committed as accepted.**

## Traps

For matching work read [this](docs/repeated-processes.md#matching-work-workflow-and-traps) first.

- **R44:** `transport-and-screen-edge` fails under load and passes alone. The gate runs host acceptance alone.
- PowerShell `*>` writes UTF-16 logs. Use PowerShell for `tasklist` filters.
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
- **Full gates:** run when a change needs it. Keep the main working tree clean during a gate. Use
  `ctest -R "host_|remaster|presentation"` for the quick set. Unfiltered `ctest` starts the machine gates.
- **Commit and push together**, each verified step; commit titles start with the `progress.py --title` line.
  Stage files by name; never stage the owner's `4k60.bat` or `original-fixed.bat`.
- **Public repo, code only:** no game data, generated C or raw captures ([provenance](docs/provenance.md)).
- Commands over about 30 s run in the background.
