# Handoff

## Current state, 29 December 2026 (read first)

**Limit 10,000 characters** (`py tools/progress.py --title`). Replace this section in place.

Keep [owner issues](docs/owner-issues.md) until the owner approves closure. **Phase 2 is complete** (`docs/p2v4-failures.tsv`); a fixture-only matched byte needs a reason in `docs/reference-reviewed.tsv`.

**Released** `v2026.12.29` (`b594a442`: gamepad tabs, *Restart the game*, credits); before it `v2026.12.27` (manual tab, errata, D195 to D198, launchers; 4K/60 clean). The next one needs a new OK. [4K/120 plan](docs/r101-120-plan.md) awaits a 120 Hz display.

**Manual errata, R138 to R140 (second audit of all 184 pages; three fixes from it): released.** Gate `audit1226` GATE-PASS. The player's PDF is never changed.
- [Manual errata](docs/manual-errata.md) (public, own words) and a note on 106 pages of the Manual tab (`NOTES` in `src/host/manual.c`; F1, click, R3). Change both together.
- New fixes, on by default: D195 (FUEL lamp), D196 (AGM-65D, Fireye; AGM-84A and ISCB-1 are stored in VGAME but never shown), D197 (fourteen towns), D198 (pay in the five newer theatres, END `354B`; the numbers are an estimate). Live checks: `tmp/verify1226/` `live2.py`, `townlive.py`. Second audit: `tmp/audit2/` (`findings.md`, `fl_*.py`).
- Owner, 18:47, on seven differences: only the spellings seemed worth fixing. The other six stay, all in the errata ([left alone](docs/fix-plan.md#left-alone)). ISCB-1 is the real name (owner).
- Private lists: `D:/F117A-Scratch-Files/ONManualCheck/` (never commit). Edit the sources in `tmp/errata/`, then `val.py` and `build.py`.

**R144, in work:** Mac night colours (on) and in-flight graphics (off), branch `mac-look`, `D:/f117-wt/mac`; tools `tmp/r144/`.
**R142 (issue #7, answered), R143 (credits): released.** Tests: `tmp/r142/live.py [CASE]`.

**[Manual search](docs/settings.md#the-manual) R137.** 26 Dec: six words corrected (Iran's on p. 103, five printed misprints restored). Released. Review: `Review.md` there. Keep `private/manual-text/review/`, follow its README; older OCR scripts lose corrections.

- 4K runs: hidden rehearsal `tmp/drift/reh27.py`, fix lists in `sets.json`; then `hitch1219/hitch27.py`, `table27.py`.
- Memory 48 GB incl. swap. Keep C: above 10 GB free. One setup build. Gate 3 CPU/4 GPU, `D:/F117A-Scratch-Files/gates/NAME/mem.txt`. Check `out.txt` for dead guards. Retry only proven exhaustion.
- Release scripts: `D:/F117A-Scratch-Files/tmp/release1229/` (`round.sh A`, `roundc.sh`, at most two builds at once; `quiver.py`, `bplay.py`: the [launchers](docs/setup-release-review.md), R141).
- Owner list: `D:/F117A-Scratch-Files/F-117A fixes explained.md` (`tmp/fixdoc/mk.py`).
- Mission robots in `tmp/diff/`: `fly.py` (whole mission), `troops.py` (SA-14), `strip.py` (secret airstrip). Robot taps: 70 ms or more.
Next free numbers: D199, R145. `F117_POKE` takes one clock; find the data segment of the flight first (`d192.py`). Tools: `tmp/r131/`: `ring.sh NAME EL DIST CHUTE,GEAR,BAY` (the jet from all sides), `mshot.sh` (a picture from any place), `audit.py`, `sev.py`, `order.py` (the model search). `mshot.sh` replays with fixes off unless `FIXARGS` says otherwise.
A log without a fix list means none. Before/after in replays: `--fix none` replays with the log's own fixes, `--replay-fixes cli` with all. Left alone: questions 7, 12, D171, D179, weapon ratings, Mainstay range. Fix plan: `docs/fix-plan.md`.
Sound page: https://claude.ai/artifact/2ZSHxzfWZtAuooCU7LwH4o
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
- **Normal play:** 15 Hz / 60 MIPS, all 118 normal-play fixes on. `--fix QUIZ` adds the opt-in. Parity uses `--fix none`.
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
- In `C:/Users/Tideg/f117-recomp-local`: `sound-board` (clips, renderer), `roms` (MT-32). Sound page: https://claude.ai/artifact/F1L8R5uFN1BPhf4aiuCfFK.
- Generated code `C:/Users/Tideg/f117-recomp-local/gen` (never committed); coverage and route outputs beside it.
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
- Long commands (over about 30 s) run in the background.
