# Handoff

## Current state, 2 January 2027, 01:50 (read first)

**In work, NOT committed: R189, R190, R191** (35 changed files, all ours: keep them). A building hides its own lights and lines; the Macintosh night does not dim lamps; lines of light (hangar doors) shrink like lamps. Look approved (2 Jan 01:42). Build and unit tests passed; with the switches off every r186 reference and 3,453 hardware-drawn 4K pictures match. Since then only a comment changed. To do, in order (scripts in `tmp/`; heavy, not while the owner uses the PC):
1. Build `all`. `bash newbaseD.sh` (7 min), then `py renew191.py`: references r191, `gate.sh`, bench README.
2. Card time at 4K: `gputime2.py old=ref-a0c1ff3a new=r189b` (new build copied to `r189b` first; quiet PC).
3. `port_check.py` for three systems, `ci_steps.py`, then `bash private/step6/gate.sh r191` (25 min, tree untouched).
4. Before/after pictures (night, 4K) for the owner. This page, commit, push, GitHub's three runs, ONTests (holds `a0c1ff3a`).
Then, if the owner has started the goal of 2 Jan 01:47 (text: the chat): 4K check on the screen, csig1001's flight too, fix any hitch, publish a release. Else ask first.

**Limit 10,000 characters**; replace in place. `tmp/` means `D:/F117A-Scratch-Files/tmp/`, the place for temporary files (owner).

**Released 1 Jan: `v2027.01.01-2`**, the setup fix R183 (issue #12) and PR #11, the game unchanged. **04:24: `v2027.01.01`** (`4783e9bb`; installs tested: fresh, update, Quiver, Decomp Buddy, Ubuntu; 4K check: ten flights, 60.00, no hitch). Every OK (release, screen, GitHub posts) is used up.

**In `master` since 1 Jan evening, not released** (details in [owner issues](docs/owner-issues.md)): R182 and R184 to R188; [sizes by distance](docs/line-and-dot-sizes.md); with only a stand-in for a graphics card the release crashes, `master` does not. Gate `r187` passed (1 Jan 23:51).
**No release until the owner asks for it** (1 Jan 22:51: "I'll let you know when").
- Wait for reports on the Linux and macOS versions (issues #9, #10: the owner posts the replies).
- Before each push: `tools/ci_steps.py` (rebuild `f117run` first), `port_check.py --target windows|linux|macos --zig tmp/zig/zig-x86_64-windows-0.14.1/zig.exe --sdl build/_deps/sdl3-src/include` (players build with Zig, which is stricter); then wait for GitHub's three runs.
- The gate includes csig1001's flight (`private/step6/csig.sh`) and gunfire (`guns.sh`); hardware drawing: `private/step6/pixall.py`.
- 4K check on the screen: `hitch1219/go37.sh`, ten flights, 45 s without input. `airair` must fly with its own fixes (none); `table33.py` says NOT A TEST when a flight does not fly.
- [Making a release](docs/building.md#making-a-release); scripts of the last one: `tmp/release0101/`.
Ubuntu: WSL `esp32build` (holds the owner's ESP32 work): only `~/f117-port`, install nothing; llvmpipe crashes there by itself. A PC without a graphics driver: `tmp/sdlwarp/out/SDL3.dll` beside the game.
Standing rules: for every bug, search for the same or a similar mistake elsewhere and note it in its row; nothing may play too fast or too slow (reference: eight pictures a second, a 486DX-33).
Said no: map arrow outline by default, hiding the Lockheed's gun sight.

Keep [owner issues](docs/owner-issues.md) until the owner approves closure. **Phase 2 is complete** (`docs/p2v4-failures.tsv`); a fixture-only matched byte needs a reason in `docs/reference-reviewed.tsv`.

[4K/120 plan](docs/r101-120-plan.md) awaits a 120 Hz display. **Manual errata:** [the list](docs/manual-errata.md) and `NOTES` in `src/host/manual.c`: change both together.

**Macintosh graphics (R144 to R149, D199).** Night colours on by default, in-flight graphics off ([how](docs/mac-graphics.md)).
**Macintosh audit (R151): paused by the owner; don't resume or offer it.** [Findings M1 to M48, U1 to U7](docs/mac-audit.md), notes `tmp/r144/audit/README.txt`. Build none unasked; no Macintosh code, art or text in the repo.

**[Manual search](docs/settings.md#the-manual) R137:** keep `private/manual-text/review/` and follow its README; older OCR scripts lose corrections.

Keep C: above 10 GB free. One setup build at a time.
Next free: D228, R193, M49. `F117_POKE` (any theatre, any place) and `F117_FIX_FROM`: [how](docs/repeated-processes.md#presentation-checks). Scratch tools and the eight test flights: [list](docs/repeated-processes.md#scratch-tools-and-robots).
A log without a fix list means none. Before/after in replays: `--fix none` replays with the log's own fixes, `--replay-fixes cli` with all. Left alone: questions 7, 12, D171, D179, weapon ratings, Mainstay range.
Each fix group: regenerate, build, staged checks, gate, docs, push, CI, ONTests. Traps: one hook per address; a fix inside a matched routine needs `fix_inside` (`tests/test_fix_guards.py`);
a staged test starts at the routine's entry; Remastered repeats some game rules itself (`rerun.c`, `hud_state.c`), so check a drawing fix there too; a changed flight is never "just drift"
until `tmp/rep/step.py` shows, frame by frame, what the fix changed. Recordings in `tools/routes` carry no fixes: pass the list, and rebuild the replay library first (`tmp/rep/mon.cmd`, full path): an old one misses new fixes.
New IDs go in `tests/test_fix_defaults.py`; `docs/bugs.md` must match `fixes.c` (`tests/test_bug_list.py`).

**Measuring traps:** shots before "replay seek done" are inline copies; test exes need every `*.dxil`; no `start /wait`; ask before visible runs; no runs during a gate.

**Baselines.** `dd47aec12ff0547b` is the required hash at 4.8 G (`guards.sh statehash`). Gate: `private/step6/gate.sh NAME` (25 min), against baselines r186; with `F117_HIDDEN_LINES=0 F117_CORD_REACH=0` the build matches r185 ([all renewals](tools/renderer_bench/README.md)). A changed `.hlsl` also needs `tools/make_metal.py` (dxc `tmp/zig/dxc/bin/x64`, shadercross `tmp/port/msl`). Adding a fix override changes generated code: regenerate (`D:/F117A-Scratch-Files/r108/regen.py`) before building.
Run bash scripts with `C:/Program Files/Git/bin/bash.exe` (never WSL).

**Hardware drawing is the default** (changes need `pixcmp.py`); the guards pin it off (`F117_HW_RASTER=0`).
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
- **Normal play:** 15 Hz / 60 MIPS, all 143 normal-play fixes on. `--fix QUIZ` adds the opt-in. Parity uses `--fix none`.
- **Keep checks intact.** Parallelise independent work.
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
