# Linux and macOS: what a native version needs

A report for [issue #9](https://github.com/TideGear/OpenNighthawk/issues/9) (R163), 30 December 2026. The owner ordered the work on 31 December; the result is in `master` since that day.
The owner's decisions of that day: Linux and macOS are released together, labelled experimental, with what was and was not tested written down. They need not wait for testers.

## Progress

| Step | State |
|---|---|
| 1. One set of threads, locks and clocks | **Done, 31 December;** in `master`. The renderer asks for them through one table (`src/present/hostsync.h`), which the game fills with SDL's (`src/host/sdlsync.c`). A program without a window needs no SDL: it leaves the table empty and runs on one thread. The only Windows call left in the renderer's threading is a fiber, for the sliced scene copy of an opt-in drawing path. All 159 source files, with the game code, compile for Linux and macOS (`tools/port_check.py`). The pictures are the released version's (401 of 401 at Maximum distance, and with the opt-in thread options). The full Windows test run passed: every checked picture and every machine state is the released version's |
| 2. The program without a window on Linux | **Done, 31 December.** Built with the game's own code on Ubuntu 24.04, `f117run` replayed the eight test flights in full: 912 of 912 checkpoints of the machine and every saved file are the Windows version's |
| 3. The Original look on Linux | **Partly.** The whole game runs without a window: Remastered drawn by the processor is the same to the last dot (301 of 301 pictures at 960 x 720), and Roland music starts. A real window, sound and controllers have not been tried |
| 4. Vulkan for Remastered | **Runs, 31 December.** The full Windows test run passed with it: Direct3D 12 draws as before. See [below](#step-4-where-it-stands) |
| 5. Setup and tests on GitHub | **Written.** Every push builds the game on Ubuntu 24.04 and on macOS 15 (Apple silicon) and runs the tests that need no game files. `setup.sh` ([guide](linux-macos.md)) went through on Ubuntu in about four minutes, and the installed game starts without a window; the settings test, a real restart included, passes there. On a Mac the setup has not run |
| 6. Manual, RetroArch shaders, MIDI port, display delay | **Written, 1 January 2027** (R184). On GitHub the PDF reader and the shader test pass on both systems (Linux through Vulkan, the Mac through Metal) and the MIDI test passes on the Mac; Linux runners have no MIDI. The delay with Vulkan, measured on Windows, is not shorter (below); with Metal it is not measured. [Differences for players](linux-macos.md#compared-with-windows) |
| 7. macOS | **Begun:** the game builds and passes the tests on GitHub's Mac, where the CRT program and a small made-up scene (`tests/test_gpu_scene.c`) are drawn through Metal as Direct3D 12 draws them. The Metal programs are in the repository (`tools/make_metal.py`). Nothing with the game's own files has run on a Mac |

What had to change for Linux, besides building: file names were joined with a backslash in three places (the ROM folder, relative paths in `f117a.ini`, the portable data folder); and far scenery at equal distances is now
ordered the same way on every system. The log starts with the system, processor, displays, graphics card and driver ([logs](options.md#logs)).

### Step 4: where it stands

- All 20 programs the game loads build as SPIR-V, with the bindings SDL expects; the Direct3D files are byte for byte the same as before. Three sources need a Vulkan form (`src/present/gpu/vulkan.hlsli`):
  the pictures a compute program writes, and the CRT effect's picture with its sampler. The pictures one *reads* stay plain textures: declaring them as storage images, as we first did, is not what SDL binds.
  NVIDIA's driver let that pass; Mesa's software driver crashed. GitHub's Linux run now has Vulkan's own checker look at the drawing at every push.
  The game itself does not draw with such a stand-in for a card any more, on no system: the processor draws (R188).
- `src/present/gpu_device.c` opens the device and picks `.dxil` or `.spv` to fit. Windows keeps Direct3D 12; `SDL_GPU_DRIVER=vulkan` chooses Vulkan there, for the comparison. SDL 3.4.8 needs no
  change: its Vulkan options take the 64-bit whole numbers and doubles.
- Only `bands_x`, `polys_x` and `strokes_x` need those. Hardware drawing, the default, now starts without them, so a card without doubles can use it. Both fallbacks were tried: without the three programs the picture is the same, and without Vulkan the processor draws, with a line in the log.
- `CMakeLists.txt` has `F117R_SPIRV` (on for Linux) and `F117R_DXC_SPIRV`, the path of Microsoft's public `dxc`; the Windows SDK's cannot write SPIR-V.
- **Compared at 3840 x 2160 on one NVIDIA card, Vulkan against Direct3D 12:** in the exact mode the same to the last dot. With hardware drawing, 340 to 610 of 8.3 million dots differ, each by one step of 255 (four flights, 12 pictures).
- **Speed at 4K** (31 December, on Windows, RTX 3060, visible full screen, Maximum distance): Vulkan held 60.0 pictures a second with none late on the display in `late`, `runway`, `long2` and `busy`, six
  minutes in all. The graphics card needs 4.0 to 5.2 ms of each 16.7, about 0.7 more than Direct3D 12 (`late`: 4.7 against 4.0). Vulkan shows each picture one refresh later, 49 ms after it is handed over instead of 33:
  our change to SDL that keeps only one picture waiting (`tools/sdl-one-frame.inc`) is for Direct3D 12. On Linux the display and its driver decide too, so nothing was measured for it.
- **Since 1 January** RetroArch shaders run through Vulkan and Metal too (`src/host/rashader.c`; the way in is `tools/sdl-vulkan-bridge.inc` and `tools/sdl-metal-bridge.inc`), and each picture waits until the last one is on the screen
  (`tools/sdl-vulkan-wait.inc`, `tools/sdl-metal-wait.inc`; `F117_SDL_TWO_FRAMES=1` turns it off). **Measured on 1 January, 23:52** (Windows, RTX 3060, full screen at 4K, PresentMon, two runs each): from handing a picture over to
  the screen, Direct3D 12 32.8 ms, Vulkan 49.0 ms with this wait and 49.1 without. So it gains nothing there. The wait does what it should, 16.1 ms for each picture and never timed out, but NVIDIA's Vulkan driver for
  Windows says that a picture is on the screen about 33 ms before it is (1,440 waits logged). Windows players have Direct3D 12, so nothing was changed; only a real Linux PC can show the delay there. Two shaders compared on a real flight, Vulkan against Direct3D 12: at most 2 of 255 different.

**In short.** The game itself is already portable. What ties OpenNighthawk to Windows is a thin layer: the graphics card programs are built for Direct3D 12 only, a few hundred
lines call Windows directly, and the setup is written for Windows. No part has to be rewritten from nothing. Linux first, macOS second, is the recommended order.
Until then, a computer with Linux should be able to run the Windows program through Wine or Proton; nobody has tested that for us yet.

## What was checked before the work began

Every source file was compiled for Linux (x86-64) and macOS (Apple silicon) with Zig 0.14.1, the compiler the setup already downloads. No file was changed for it.

| Part | Files | Linux | macOS |
|---|---:|---:|---:|
| Our own source (`src/`, without `matched.c`) | 78 | 72 compile | 73 compile |
| `matched.c` (the game's own routines in C) and the recompiled game code | 77 | 77 compile | 76 compile |
| Graphics card programs, translated to Vulkan's format (SPIR-V, Microsoft's public `dxc`) | 25 | 25 translate | see below |

The files that fail need about 15 lines changed: `_putenv_s`, `_stricmp`, `setenv`, `localtime_r`, one Windows counter type and one block of variables that only the Windows branch
declares (`remaster_live.c`), one Direct3D timing tool (`gpu_timestamps.cpp`, for measuring only), one C++ file that
merely wants the C++ compiler, and, on macOS, three names in `matched.c` that Apple's own headers use too.
**Compiling is not running:** the table does not show the parts below, where the file has a Windows branch and a weaker one for everything else.

## What ties the game to Windows

| Part | Now | On Linux and macOS | Size |
|---|---|---|---|
| The game, the emulated PC, all fixes, options and menus, sound, controllers, the Macintosh's graphics code | plain C and SDL3 | as it is | none |
| Looking for the game's files | both branches exist (`dos_files.c`) | upper and lower case matter there; to be tested with a real install | small |
| The renderer's threads and locks (`rerun.c`, `remaster_live.c`) | Windows locks, counters, events and fibers | the other branch has **no locks**, so two threads can meet in the scenery list; SDL3 has all that is needed | medium |
| The renderer's clocks (`rerun.c`, `drawfeed.c`, `remaster_live.c`) | Windows' fine timer | the other branch returns processor time or 0; one SDL call replaces all three | small |
| The helper that records the scene on a second thread, and the fast drawing path's lists | Windows branch only | the same code with SDL's threads | medium |
| Graphics card programs | built as DXIL, for Direct3D 12 | SPIR-V files for Vulkan, Metal files for macOS, and the choice between them where the device is opened (`gpu_compose.c`, `main.c`) | medium |
| Low display delay | a change of ours inside SDL's Direct3D 12 part | written for Vulkan and Metal; with Vulkan on Windows it gains nothing, because of the driver (1 January) | small |
| RetroArch shaders (`rashader.c`) | through Direct3D 12, Vulkan or Metal | done; the player installs librashader | none |
| The manual in the game (`pdfdoc.c`) | Windows' own PDF reader; PDFium on Linux; macOS's own on the Mac | done | none |
| A real Roland or MIDI port | Windows' MIDI calls, ALSA, CoreMIDI | done; no real synthesizer tried on Linux or a Mac | none |
| Full screen tidying, crash report, process priority, saved-pilot move | Windows only | not needed, or the desktop does it | small |
| Setup | `setup.cmd` and 23 scripts, about 2,000 lines, PowerShell | a new script in Python or shell; the steps stay the same: check the game, build the recompiler's output, compile, check | large |
| Tests on GitHub | Windows only | a Linux and a macOS run of the same tests that need no game files | small |

## Risks

1. **The drawing must stay exact and fast.** The renderer was measured and tuned on Direct3D 12 with an NVIDIA card. Vulkan drivers from AMD, Intel and Mesa, and Apple's, will
   show faults that we cannot see here. This is the largest unknown.
2. **Two programs use double precision** (`bands.hlsl`, `strokes_x.hlsl`). Metal has none. `strokes_x` is in use, so macOS needs a rewritten one; `bands.hlsl` is only a checker. Vulkan is fine
   where the card has it; SDL asks for the feature if told to.
3. **Different processors round differently.** The game's own arithmetic is whole numbers and will not change. The renderer's, on Apple silicon, may join a multiply and an add into one step: harmless
   for the picture, but our tests compare exact values, so that joining has to be switched off (`-ffp-contract=off`).
4. **Nobody here has the machines.** The project is tested on one Windows computer. A port needs one or two people with Linux and with a Mac who test each step.
5. **Every later change costs more**, since each release has to be tested on two or three systems.
6. **macOS** wants programs signed, or the player has to allow them by hand. As each player builds their own copy, this may not matter; to be tried.

## Order of work

Each step is useful by itself, and Windows keeps working all the way.

1. **One set of threads, locks and clocks**, through SDL, for all systems. The full Windows test run must give identical pictures. This also removes the most code that only Windows runs.
2. **The program without a window** (`f117run`) on Linux: starts, plays a recorded flight and must reach the same machine state as on Windows, step by step. This proves the game logic.
3. **The Original look on Linux:** window, sound, controllers, saved pilots.
4. **Vulkan for Remastered:** SPIR-V files built beside the Direct3D ones. SDL can already use Vulkan on Windows, so most of this can be done and compared here, picture by picture, before a
   Linux computer is needed.
5. **A setup for Linux** and a Linux run of the tests on GitHub.
6. **The manual, RetroArch shaders and display delay on Linux.**
7. **macOS:** Metal files, the one program rewritten without double precision, the setup, a test computer.

## Recommendation

- **Do steps 1 and 4 first, on Windows.** They need no other computer, they are proven with the tests we have, and they decide whether a port is realistic.
- **Then Linux** (steps 2, 3, 5, 6), if someone with a Linux computer agrees to test. The Steam Deck would come with it.
- **macOS last**, and only with a tester who has a Mac.
- Not a separate version: one source, so that no system falls behind.
- Meanwhile, ask whether the Windows program runs under Proton. If it does, Linux players can play now.
