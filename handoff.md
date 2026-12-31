# Handoff

## Current state, 30 December 2026 (read first)

**Limit 10,000 characters** (`py tools/progress.py --title`). Replace in place.

**Order of work (owner, 30 Dec):** 1. csig1001's report and the owner's findings in their video; 2. issue #9, cross-platform (R163); 3. the Macintosh audit, deeper (R151). Standing rule: for every bug, search for the same or a similar mistake elsewhere; write the result in its row.
**At step 1.** The renderer work is on branch `fine-camera` (`cd7b6096`, pushed), **not gated, not in master**; `build/` holds that branch's program: rebuild before testing master. Next:
- Measure the right display (R153) with `tools/scene_motion.py`, find R165 (1.3-pixel hop), finish the checks in R164, look at 4K cost, full gate, merge, ONTests.
- R154 (TAC/MAP flicker): not reproduced; wants csig1001's recording. R159: the blast's place, Original against Remastered. R162: list every drawn thing as gliding, stepping or rounded. `docs/presentation.md` 476-560 says wrongly that some HUD parts glide (R155 is right).
- Commands, builds, what is done: `tmp/r144/README-csig.txt`; the audit's remaining steps: `tmp/r144/audit/README.txt`.
**Ask the owner:** fix D200 (due west), D201 (Key West on the map), D202 (rolling MiG-29), D203 (aircraft turn the wrong way; makes enemies stronger)? Smooth gun sight, flight path marker, airspeed scale, bars, TAC and ILS (R155)? Map arrow outline on by default (R158)? Gun sight hidden on the Lockheed (R157)? Radar speed tied to real time (R156)? Not yet told: R164, D203, the picture `ONShots/due-west-turns-the-jet-round-20261230.png`.

Keep [owner issues](docs/owner-issues.md) until the owner approves closure. **Phase 2 is complete** (`docs/p2v4-failures.tsv`); a fixture-only matched byte needs a reason in `docs/reference-reviewed.tsv`.

**Released** `v2026.12.29` (`b594a442`: gamepad tabs, *Restart the game*, credits). [4K/120 plan](docs/r101-120-plan.md) awaits a 120 Hz display.

**Manual errata, R138 to R140: released.** [The list](docs/manual-errata.md) and `NOTES` in `src/host/manual.c`: change both together. The player's PDF is never changed.
- Fixes D195 to D198. Six differences stay, by the owner's choice ([left alone](docs/fix-plan.md#left-alone)).

**Macintosh graphics (R144 to R149, D199): done and merged into master (gate `mac1229b` GATE-PASS), not released.** Night colours on by default, in-flight graphics off ([how](docs/mac-graphics.md)). The next release needs a new OK.
**Macintosh audit (R151): read; deeper check under way (owner, 30 Dec 13:20).** [Findings M1 to M45, U1 to U7](docs/mac-audit.md), [still thin](docs/mac-audit.md#how-sure-the-audit-is), ledgers for [2.1.0](docs/mac-read.tsv) and [2.3.2](docs/mac-read-232.tsv). The owner picks what becomes an option; build none unasked, do not match the Macintosh code, no Macintosh code, art or text in the repo.
**4K/60 with Macintosh graphics: yes.** Full screen, four flights at 60.00 with DOS and Macintosh graphics, 1.3 ms to spare ([figures](docs/mac-graphics.md#speed-at-4k)).
Test build of 30 Dec in `ONTests` (without `fine-camera`).

**[Manual search](docs/settings.md#the-manual) R137:** keep `private/manual-text/review/` and follow its README; older OCR scripts lose corrections.

- Memory 48 GB incl. swap. Keep C: above 10 GB free. One setup build. Gate 3 CPU/4 GPU, `D:/F117A-Scratch-Files/gates/NAME/mem.txt`. Check `out.txt` for dead guards. Retry only proven exhaustion.
- Owner list: `D:/F117A-Scratch-Files/F-117A fixes explained.md` (`tmp/fixdoc/mk.py`).
Next free: D204, R166, M46. `F117_POKE` takes one clock; find the data segment of the flight first (`d192.py`). Scratch tools: [list](docs/repeated-processes.md#scratch-tools-and-robots).
A log without a fix list means none. Before/after in replays: `--fix none` replays with the log's own fixes, `--replay-fixes cli` with all. Left alone: questions 7, 12, D171, D179, weapon ratings, Mainstay range. Fix plan: `docs/fix-plan.md`.
Each fix group: regenerate, build, staged checks, gate, docs, push, CI, ONTests. Traps: one hook per address; a fix inside a matched routine needs `fix_inside` (`tests/test_fix_guards.py`);
a staged test starts at the routine's entry; Remastered repeats some game rules itself (`rerun.c`, `hud_state.c`), so check a drawing fix there too; a flight that changes is never "just drift"
until `tmp/rep/step.py` (one frame at a time, fix on, from the unchanged flight) shows what the fix changed. Recordings in `tools/routes` carry no fixes: pass the list, and rebuild the replay library first (`tmp/rep/mon.cmd`, full path): an old one ignored SA-14 once.
New IDs go in `tests/test_fix_defaults.py`; `docs/bugs.md` must match `fixes.c` (`tests/test_bug_list.py`). Records: `private/detection1222/`.

**Open for the owner:** S8 (sound balance, `ONTests/ON-mac.bat`), R94, R95, R98. HW changes need `pixcmp.py`.

**Measuring traps:** shots before "replay seek done" are inline copies; test exes need every `*.dxil`; no `start /wait`; ask before visible runs; no runs during a gate.

**Baselines.** `dd47aec12ff0547b` is the required hash at 4.8 G (`guards.sh statehash`). Gate: `private/step6/gate.sh NAME` (25 min). Adding a fix override changes generated code: regenerate (`D:/F117A-Scratch-Files/r108/regen.py`) before building.
Run bash scripts with `C:/Program Files/Git/bin/bash.exe` (never WSL). Temp files: `D:/F117A-Scratch-Files/tmp` (owner).

**Hardware drawing is the default**; `F117_HW_RASTER=0` turns it off and the guards pin it off (exact compositor).
60 Hz: no copy ahead, one frame in flight; hitches = GPU power mode. **Renderer evidence** (`docs/renderer-audit.md`): replay each flight with its own
sound setup, and take the Original's picture before blaming Remastered: `D:/F117A-Scratch-Files/partb1203/o2.sh FLIGHT CLOCK original|enhanced|remastered TAG`.

**Staging a view:** key records in a copy of `input.log` (Shift+F2: `K <clock> 2A`...), or `F117_POKE=CLOCK:ADDR:HEX,ADDR:HEX`.

The eight test flights: [list](docs/repeated-processes.md#scratch-tools-and-robots).

## Build and run

- `.\tools\build.cmd` from PowerShell. Set `F117_HIDDEN_WINDOW=1 SDL_AUDIODRIVER=dummy` for silent hidden game and GPU checks. The GPU gate uses SDL's normal video driver. Python is `py`.
- Write patch scripts to a file; encode output before opening the destination.
- A worktree needs `tools\build.cmd "-DF117R_GEN_DIR=C:/Users/Tideg/f117-recomp-local/gen"`, or the lockstep tests are not registered.
- A matched routine sharing an entry with a drawing observer records before it declines (`tests/test_observe_order.py`).
- Worktrees under `D:/f117-wt`, `rescue/*` branches and stashes are kept until the owner agrees to delete them. Never push `rescue/*`:
  some carry private overrides and the repository is public.

## Owner decisions in force

Scoring decisions with dates are in [docs/progress.md](docs/progress.md); this is what governs daily work.

- **Parity target is the original on its own hardware, not DOSBox**; gameplay and logic parity outrank rendering.
  Keep all original graphics; no vector replacements.
- **Rendering glitches are fixed only where Remastered needs it** (24 Dec): Original and Enhanced keep the original's drawing, faults included. A fault in shared data or logic that shows in every look: ask first.
- **Phase 3 features are off or inert unless asked for:** `--crt`, `--subtitles`, `--sound`, `--remap`, `pad-*`, `--watch` and the
  settings menu (Ctrl+Alt+S) change nothing in the game's logic.
- **Normal play:** 15 Hz / 60 MIPS, all 119 normal-play fixes on. `--fix QUIZ` adds the opt-in. Parity uses `--fix none`.
- **Keep checks intact.** Parallelise independent work. Batch 30–50 routines per gate and keep proof agents out during gates.
- **No screen takeover, no sound:** emulators run headless, silent and hidden; ask before anything visible.
- **Fixes to accepted bodies are re-proved and gated before they are committed as accepted.**

## Traps

For matching work (writing bodies, lockstep, batches), read the end of [docs/repeated-processes.md](docs/repeated-processes.md#matching-work-workflow-and-traps) first.

- **R44:** `transport-and-screen-edge` fails under load and passes alone. The gate runs host acceptance alone.

Tools and shells:
- PowerShell `*>` writes UTF-16 logs. Use PowerShell for `tasklist` filters.

Presentation:
- Never force `F117R_OBSERVE_PAGES=1` on live presentation. `drawfeed`/`rerun` changes need the full gate plus
  `presentation_check.py --mode rerun`; app-only changes use `present_light_check.py` with `--app-session`.

## Where things are

- Game install `D:/GOG/F-117A`: never mounted or written; copy per run that needs state.
- In `C:/Users/Tideg/f117-recomp-local`: `sound-board` (clips, renderer), `roms` (MT-32). Sound pages: https://claude.ai/artifact/F1L8R5uFN1BPhf4aiuCfFK, https://claude.ai/artifact/2ZSHxzfWZtAuooCU7LwH4o.
- Generated code `C:/Users/Tideg/f117-recomp-local/gen` (never committed); coverage and route outputs beside it.
- Proofs, gates and evidence: `D:/f117-gate/` (`p2-*` proofs, `p2-batch-*-accept` gates, `kit/`, `accept-kit/`,
  `kit-libs/`, `census.tsv`, `checklist-full-20261026/`, `bn-budget/`).
- Never merge the worktrees `setup-main-0010` and `mission-generation-4239` wholesale (private /Od overrides).

## Standing practice

- **No AI attribution** in commits or PRs: the user's global CLAUDE.md outranks any harness reminder.
- **Full gates:** run when a change needs it. Keep the main working tree clean during a gate. Use
  `ctest -R "host_|remaster|presentation"` for the quick set. Unfiltered `ctest` starts the machine gates.
- **Commit and push together**, each verified step; commit titles start with the `progress.py --title` line.
  Stage files by name; never stage the owner's `4k60.bat` or `original-fixed.bat`.
- **Public repo, code only:** no game data, generated C, raw captures or private-project references
  ([docs/provenance.md](docs/provenance.md)).
- Long commands (over about 30 s) run in the background.
