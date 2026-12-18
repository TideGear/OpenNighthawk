# Handoff

## Current state, 18 December 2026 (read first)

**Limit this file to 10,000 characters** (`py tools/progress.py --title` warns). This section is the only current one: replace it, do not
stack another above it.

Keep each [owner issue](docs/owner-issues.md) until the owner agrees to close it. **Phase 2 is complete** (P1, P2v4 100.00%;
`docs/p2v4-failures.tsv`); a fixture-only matched byte needs a reason in `docs/reference-reviewed.tsv`.

**Released** `v2026.12.17` (`c01869e1`). 4K/60 held on all eight flights on 17 Dec (`private/release60_1217.py`, 59.94-60.03 fps, p90 about 17.2 ms).
4K/120 never seen on a 120 Hz display; High-refresh Off ([plan](docs/r101-120-plan.md)).

**D105 now covers 21 parking spots in five theatres** (18 Dec, gate `d105b`: everything passed except host `hangar-lights-and-flags`,
cream 70% against 75%, in a flight whose fix header has no D105; rerun alone it passed 12/12, `private/step6/d105b/host2.txt`). `docs/bugs.md#d105`, R111/R112.
Static audit `private/audit105.c` (dumps `D:/F117A-Scratch-Files/static/dumps/*.bin`, DS 37BC): 21 of 116 land spots clip. Pictures: `ONShots/20261218-011637-d105-parked-jets-before-after` (42 pairs; staging camera
`private/a105/cam.c`, render copy only; `stage.py`, `pickframes.py`, `export.py`; camera values lost).
Proof: nine routes off/on: identical saves and exit clocks; Central Europe runs about 0.1% faster (cheaper draw).

**Next (owner approved, 18 Dec 01:42): centre the shelter jets.** Every shelter spot (KU 4, ME 3, PG 7) lies on the
shelter's open end, 64 units west of its centre line; random headings put a wing through the wall. `private/a105/fixes_shelter_centred.c`
is `src/fixes/fixes.c` with those 14 spots at +2,0 and heading 0 (nose out, front half outside; a `heading` column, -1 keeps the roll).
`private/a105/shelter.c` (`shelter.exe DUMP`; `m ID SCALE` dumps a model) finds 0 cuts, at least 42 units side room (90 in Kuwait).
Built at 02:00 (build/ holds it; rebuild after copying it in again): nine routes off/on, `D:/F117A-Scratch-Files/d105cmp3`, all saves
identical, exit clocks equal but Kuwait's limit stop 9 instructions apart; mid-flight dumps differ in parked units, player and traffic
positions (timing: the jet drawn nose-out costs different time per frame, as a slightly faster PC). Not gated. Still to do: pictures
(`cam11`: `AFTER_DX=2 AFTER_DY=0 AFTER_H=0`; Kuwait is at night; CE framing yaw 16384 dist 300 high 300 pitch 56500;
sheets `D:/F117A-Scratch-Files/tmp/mv/sheet.py TAG FRAMES OUT [crop]`),
gate, `presentation_check.py --mode rerun`, docs, commit.

**Owner waiting on:**
1. **Parked-jet shadow (owner: "a shadow above the plane"; asked A leave / B no generic shadow on the ground; owner asked for proof).**
   Code: aircraft below 999 at detail 0 get flat generic model 4 (page 0, class 03) at height 0 (9CA5); jet model 3 (class 83, painted
   later) has five flat faces at y -16 and sits at C170-16. Same-moment proof at cockpit height (`ONShots/20261218-021600-...`): Libya
   `session-20261217-160831`, `F117_POKE` moves parked unit 8 ahead (VGAME at 196C there, DS 37AE, `D:/F117A-Scratch-Files/tmp/shp`):
   they match, nothing above the jet. Unproven: the high view where the owner sees it (poking 2DF4/2DF0 is undone
   by the game). Next: a recorded landing approach over parked jets, Original vs Remastered frame by frame; if only Remastered shows
   it, fix the renderer.
2. **Explosions:** fine dither or true blend? Ask again.
3. **Scenery overlaps** (unexamined): CA `13E`/`14D` x231, PG `13F`/`128` x96, KO `103`/`163` x17 (`sc_*.txt` by the dumps).
4. **Do ships or ground vehicles move?** Unknown; check matched code.
5. Bay-door blend (R113) unseen.

**Open reviews:** S8, R94, R95, R97, R98. Hardware-path changes also need `pixcmp.py`.

**Measuring traps:** pictures before "replay seek done" are inline copies; test exes need every `*.dxil`; never `start /wait` from Git Bash; ask before any visible run; no game runs during a gate.

**Baselines.** `dd47aec12ff0547b` is the required hash at 4.8 G (`guards.sh statehash`). Gate: `private/step6/gate.sh NAME` (26 min;
latest `d105b`). Adding a fix override changes generated code: regenerate (`D:/F117A-Scratch-Files/r108/regen.py`) before building.
Run bash scripts with `C:/Program Files/Git/bin/bash.exe` (never WSL). Temp files: `D:/F117A-Scratch-Files/tmp` (owner).

**Hardware drawing is the default** (owner, 3 Dec); `F117_HW_RASTER=0` turns it off and the guards pin it off (exact compositor).
Copy ahead is the default (`F117_COPY_AHEAD=0` off). **Renderer evidence** (`docs/renderer-audit.md`): replay each flight with its own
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
