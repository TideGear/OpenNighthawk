# Building and checking from source

Players do not need this page: [setup](setup-user-guide.md) does everything. Setup and a developer build both
translate the game from your own copy, on your own PC.

## A developer build

Use `tools/build.cmd` with an installed Visual Studio C++ toolset, CMake and Ninja, and an installed Python. Then

```bat
py tools\build_recomp.py --data "C:\GOG Games\F-117A" --work OUTSIDE_REPO
build\f117a.exe --data "C:\GOG Games\F-117A"
```

`build_recomp.py` translates the game, builds, gathers route coverage and checks parity. Capstone adds optional
disassembly comments; Pillow and NumPy support the separate picture and sound comparison tools. Without the generated C
the program has only the interpreter. After a run-time change, `--parity-only` checks the existing generated build
without translating or rebuilding. The options are in the [options reference](options.md).

## On Linux and macOS

`setup.sh` runs `tools/setup_unix.py`, which builds with the system's own compiler ([guide](linux-macos.md)). It downloads
SDL, Munt and, on Linux, Microsoft's shader compiler, each checked against a pinned SHA-256. For a developer build, call
CMake as `.github/workflows/linux.yml` and `macos.yml` do, with `-DF117R_GEN_DIR=` naming the translated game code.

## What setup does

`setup.cmd` downloads its own Python, portable CMake, Ninja, shader compiler and Zig 0.14.1, each checked against a
pinned SHA-256. It finds and verifies the GOG or Steam game, copies it into the install's `library`, translates and
builds from that copy, installs about 35 MB and removes its build files (about 1.4 GB). It does not use Git, Visual
Studio or an installed Python. On the development PC a whole setup takes about five minutes (4 minutes 54 seconds on
25 December 2026).

`setup.cmd -Compiler VisualStudio` is the fallback when Zig cannot build: install Visual Studio Build Tools with
Desktop development with C++ and a Windows SDK first (this can need administrator access and several GB). Other options
for scripted runs: the [setup guide](setup-user-guide.md#options-for-scripted-runs).

The Zig-built game gives the same pictures and the same machine state as the Visual Studio build on the checks run so
far (901 of 901 picture checksums at three draw distances, identical end-of-run state). Setup was tested end to end
under Windows PowerShell 5.1 in a fresh standard account and through RecompLauncher's own commands; players build it on
their own PCs. Validation and limits: [setup validation](zig-setup-validation.md).

## Making a release

Package the tagged source with
`py tools/package-source.py --ref TAG --out OUTSIDE_REPO\OpenNighthawk-setup-TAG-Windows-x64.zip`. The packager
requires a valid format-1 `recomplauncher.json` at the ZIP root. RecompLauncher reruns its `prepare` step for each new
release, rebuilding from the copy of the game in the install's library (`keeps_copy`).
For Linux and macOS, package the same tag a second time with `--out OUTSIDE_REPO\OpenNighthawk-setup-TAG-Linux-macOS-experimental.tar.gz`: a `.tar.gz` keeps
`setup.sh` runnable, and no launcher for Windows takes it for its own. A source release contains no
game data, no generated C and no prebuilt game program.

## The game files

This repository contains **source code only**: no game data, no original
executables, and none of the recompiler's output. The recompiler reads your
own installation (GOG, Steam or original media) at build time and writes its
output to a work directory on your machine, outside the repository. The game
is still sold; please buy it.

Every result here was measured on GOG's installer
`setup_f-117a_nighthawk_stealth_fighter_2.0_1.0_(28044).exe`, which ships
MicroProse's final 473.04 update already applied (its VGAME.EXE is
byte-identical to the one in `f11704 (473.04 Update).zip`). Steam's game files are byte-identical to GOG's.
`py tools/verify_install.py --data "C:\GOG Games\F-117A"` checks your copy
against the SHA-256 of every file the project reads.

`ROSTER.FIL` is the saved-pilot roster in that same game folder. It changes
when you play, and may not exist until the original game has been started;
setup accepts a missing or changed roster. Do not download a roster from
somewhere else. If setup says the game version is wrong, its verification
output names the actual game file that differs.

**Test evidence follows the same rule.** Routes commit only the inputs a
player would type or click; every capture, screenshot, recording, save and
memory dump they produce is written to a private work directory, never into
the repository. If you find anything in this repository that breaches this,
please open an issue: that is a bug, and a serious one.

## Munt (Roland MT-32)

Munt is part of the default build; no ROMs are included. CMake fetches
[libmt32emu](https://github.com/munt/munt/tree/master/mt32emu) at a pinned
commit and builds it as a shared library (`mt32emu-2.dll`), copied beside the
Windows executables. Pass `-DF117R_MT32EMU_SOURCE=C:/path/to/munt/mt32emu` to
use a checkout instead, `-DF117R_MT32EMU_SYSTEM=ON` for an installed CMake
package, or `-DF117R_WITH_MT32EMU=OFF` to leave Munt out (a build directory
configured before Munt became the default keeps its old setting until you
pass `-DF117R_WITH_MT32EMU=ON`). Munt is LGPL-2.1-or-later; its source and
license come with the fetched checkout (`build/_deps/munt-src`).
Version 2.8.3 at commit `6e7c01fba7e1d50c8fa705834889fd0eac136075` was built
and checked with first-generation MT-32 1.07 control and PCM ROMs. Invalid or
missing ROMs fail explicitly.

## Checking parity yourself

Every claim about parity can be re-run on your own copy:

```bat
rem The CPU core against the 8088 and 80286 silicon vectors (cached locally;
rem each script's --fetch downloads them first):
py tests\sstest.py
py tests\sst286.py
rem The recompiler's generated code against the same vectors:
py tests\sst_recomp.py --per-file=300
rem Both engines on every scripted route (part of build_recomp.py):
py tools\build_recomp.py --data "C:\GOG Games\F-117A"
rem Plant defects in the generated code and check the comparison sees them:
py tools\mutation_check.py --data "C:\GOG Games\F-117A" --random 8
```

The machine model itself is checked against other PCs with
`py tools\pc_parity.py --data "C:\GOG Games\F-117A"`, which plays the intro on
GOG's DOSBox (a saved capture), DOSBox-X and 86Box, headless, and compares
the pictures, the music and a saved roster; `tools\fidelity_all.py` does the
same for the machine-behaviour probe. DOSBox-X and 86Box are built from
source for it; the steps are in
[tools/ref86box/build_dosbox_x.md](../tools/ref86box/build_dosbox_x.md) and
[tools/ref86box/build_86box.md](../tools/ref86box/build_86box.md). The
386DX/33 profile can be run headless with
`build\f117run.exe --timing 386 --engine recomp --data INSTALL_DIR`.

Your own play sessions are recorded too: each run of `f117a.exe` writes
`sessions\session-<date-time>\` beside its save folder: the input log
(`input.log`) and the save folder as the session began (`save-start`).
`build\f117run.exe --data INSTALL_DIR --save COPY_OF_SAVE_START --replay input.log`
replays one under either engine (`--engine interp` or `recomp`), and the two
must end in the same state. A session played with fixes on names them in its
log (`# f117r-fixes D5`), and replaying it switches the same fixes on.

Some routes also have a stronger observer that checks what a route's own
milestones cannot: a real landing, a credited reconnaissance photograph, or
a secret airstrip's delivery. For example:

```powershell
py tools/landing_pilot.py --data "C:\GOG Games\F-117A" --engine interp --replay tools/routes/landing.input --out C:/landing-check
```

Every route, its observer and the observer's command:
[tools/routes/README.md](../tools/routes/README.md) and
[architecture.md](architecture.md#observing-flights-through-normal-controls).
Career routes chain actual earned saves; no saved game is distributed. The dated
[parity audit](parity-audit.md) records the DOSBox save, flight, input
stress, host pacing and rendered audio comparisons, with their differences.
Every process the project repeats, and what it costs, is listed in
[docs/repeated-processes.md](repeated-processes.md).

Sound, moving pictures and shortcuts of the Windows program have a separate
[recorded-flight acceptance suite](host-acceptance.md); it supplements the machine checks above.

How the claim is built and checked: [architecture.md](architecture.md). The
[Windows build check](https://github.com/TideGear/OpenNighthawk/actions/workflows/windows.yml)
builds the full interpreter application and runs ROM-free CPU, machine and
comparator tests on pushes and pull requests. Game-dependent parity checks
run locally against the user's installation.

CTest does not cover GitHub's Python steps. Before a push, run them all here, hidden and silent (about 25 seconds):
`py tools/ci_steps.py`. It reads the list from the workflow.

## Repository layout

| Path | What |
|---|---|
| `src/cpu/` | the CPU: interpreter and shared instruction semantics |
| `src/machine/` | the emulated PC: DOS, BIOS, devices, the run loop |
| `src/recomp/` | the recompiled code's run-time |
| `src/matched/` | the named, matched C routines |
| `src/fixes/` | the switchable fixes for the original's bugs |
| `src/host/` | the SDL3 window, audio and input; the headless runner |
| `src/present/` | the optional sharper and smoother visuals (`replay`, `interp`, `rerun`) and the Remastered renderer with its optional GPU compositor |
| `recompiler/` | the translator (Python) |
| `third_party/` | DOSBox DBOPL and Nuked OPL3, the two OPL synthesizers, and librashader's headers |
| `tools/` | the build pipeline, unpacker, scripted routes, checks |
| `tests/` | silicon-vector harnesses for the interpreter and for generated code; lockstep and unit tests |
| `docs/` | [settings and the manual](settings.md), [controllers](controllers.md), [setup guide](setup-user-guide.md), [architecture](architecture.md), [roadmap](roadmap.md), [progress scoring](progress.md), [original-game bugs](bugs.md), [presentation](presentation.md), [parity audit](parity-audit.md), [repeated processes](repeated-processes.md), [provenance](provenance.md), [other versions](other-versions.md) (Macintosh, Amiga), [MT-32 ROMs](mt32-roms.md) |
