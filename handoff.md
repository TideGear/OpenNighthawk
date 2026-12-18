# Handoff

## Current state, 17 December 2026 (read first)

**Limit this file to 10,000 characters** (`py tools/progress.py --title` warns). This section is the only current one: replace it, do not
stack another above it. Older text stays in git: `git log -p -- handoff.md docs/archive`.

Keep each [owner issue](docs/owner-issues.md) until the owner agrees to close it. **Phase 2 is complete** (P1, P2v4 100.00%;
`docs/p2v4-failures.tsv`); a fixture-only matched byte needs a reason in `docs/reference-reviewed.tsv`.

**Released** `v2026.12.17` (`c01869e1`). 4K/60 held on all eight flights on 17 Dec (`private/release60_1217.py`, 59.94-60.03 fps, p90 about 17.2 ms).
4K/120: hidden sweep fine, never seen on a 120 Hz display; High-refresh stays Off ([plan](docs/r101-120-plan.md)).

**First:** `presentation_check.py --mode rerun` was still running at commit (owner's call); read `D:/F117A-Scratch-Files/r108/pc_r111.txt`
(all exact expected but puff and gear routes; explain any others).

**Committed 17 Dec night (gate `r111` GATE-PASS):** R113 smoothing (puffs grow every picture, `F117_PUFF_GROW=0`; gear legs shorten
toward the underside, `F117_GEAR_SMOOTH=0`; bay doors blend panel to panel, not yet seen in a picture; blinking lights stay stepped,
owner's rule). D105 (on by default): three parked jets moved off buildings (Libya tower base, Persian Gulf shelter, Central Europe
long building); `docs/bugs.md#d105`. With D105 off and on, three routes' saved rosters are byte-identical and end on the same clock.
Diagnostics: `F117_CLIP_AUDIT=N` (polygon cuts between objects), `F117_EYE_SHIFT=DX,DN,DH[,PITCH]`, `F117_D105_TRY/HEADING/LOG`.

**Owner waiting on (17 Dec, in order):**
1. **Explosions:** fine dither or true blend? Not asked again since; ask.
2. **D105 proof:** clear before/after pictures from proper angles of every moved jet (mission heading and worst heading), the gap to
   the building (the owner: nose right against the wall looks weird), no jet on a runway/taxiway. Parked jets are real air units
   (lockable, hittable, on the F3 map, kills count); they never fly (bit 0 clear; patrols skip the last four slots) and nothing
   collides with aircraft. Tell the owner this was corrected from "inert".
3. **Static clipping audit** (owner: "You can't read the code and map files?"): the flight audit saw one field per theatre. Started:
   `D:/F117A-Scratch-Files/static/dumps/*.bin` (1 MB memory dumps of all nine theatres just after 3D starts; VGAME DS is `37BC`).
   Plan, all read from matched code: tile map `0871` (L4 `B03C` 8 wide, +2; L3 `9F98` 16 wide; L2/L1/L0 4x4 blocks of the parent tile
   at `9D40`/`9B38`/`9934`); entries `[E330+2(32L+t)]`, count `[061E+...]`, seven bytes x,y,z,type; world = (cell*4096+2048+e) * 4^(L-1);
   model word `[0510+2(type&7F)]` (page<<8|model), bank `[B78A+2*page]`, class `[[0A60+2*page]+model]` bit 7 = flat. Parked jets:
   fields with `B2D6&0201` and `B2D7&5`, spot x+0Ah, y+((field+slot)&3)<<4 (slots 3,4), heading 0..-4000h, model `[300E+2(type*16)]`
   (type 0Ah/0Bh). Axes: model x east, y up, z = -north. Write a C tool on `scene_mesh.c`; it must first reproduce the known cuts
   (PG `68CA:5CE0` clean at 0000, cut at F000-C000) before it is trusted; then add every new spot to D105 with pictures.
4. Then gate, commit, push, ONTests, report.

**Open reviews:** S8 source sliders (owner's ear), R94 hardware, R95 reporter, R97 owner check, R98 listening. Hardware-path changes
also need `pixcmp.py` (guards pin that path off).

**Measuring traps:** pictures before "replay seek done" are inline copies; test exes need every `*.dxil` beside them; a run's first 2 s
differ run to run; never `start /wait` from Git Bash; ask before any visible run; no game runs during a gate.

**Baselines.** `dd47aec12ff0547b` is the required hash at 4.8 G (`guards.sh statehash`). Gate: `private/step6/gate.sh NAME` (26 min;
latest `r111`). Adding a fix override changes generated code: regenerate (`D:/F117A-Scratch-Files/r108/regen.py`) before building.
Run bash scripts with `C:/Program Files/Git/bin/bash.exe` (never WSL). Temp files: `D:/F117A-Scratch-Files/tmp` (owner).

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
