# OpenNighthawk on Linux and macOS (experimental)

These versions are new. They pass the automatic tests listed below, but **nobody has yet played a whole mission on a real
Linux or Mac desktop**. If something goes wrong, [your report](#reporting-a-problem) is what gets it fixed. On Windows,
use the normal [setup](setup-user-guide.md).

## Installing

You need your own copy of the game, bought from GOG or Steam: a folder with `VGAME.EXE` in it. If the game is installed
in Steam, setup finds it. Otherwise copy the folder from a Windows computer.

1. Unpack `OpenNighthawk-setup-…-Linux-macOS-experimental.tar.gz` from the [releases page](https://github.com/TideGear/OpenNighthawk/releases).
2. Open a terminal in its folder and type

   ```sh
   sh setup.sh --data /path/to/F-117A
   ```

Setup checks the game's files, builds OpenNighthawk from them, and puts it in `~/Games/OpenNighthawk` with an entry in
your desktop's menu (on a Mac: an app in `~/Applications`). Your copy of the game is only read. Setup needs about 1.5 GB
while it builds and removes it afterwards. It never asks for administrator rights. If a compiler or a system library is
missing, it stops and prints the command that installs it: for Ubuntu and Debian, Fedora, or Arch. On a Mac it needs
Apple's command line tools (`xcode-select --install`), CMake and Ninja (`brew install cmake ninja`).

| Option | What it does |
|---|---|
| `--data FOLDER` | your copy of the game |
| `--install-dir FOLDER` | where OpenNighthawk goes |
| `--mt32-roms FOLDER` | your MT-32 ROMs, for [Roland music](mt32-roms.md) |
| `--mac-source PATH` | your copy of the Macintosh release, for its sounds and graphics |
| `--no-menu-entry` | adds nothing to the desktop's menu |

All others: `sh setup.sh --help`. Run setup again, with the same folder, to update.

**To remove it,** delete the install folder and the menu entry
(`~/.local/share/applications/opennighthawk.desktop`, or the app on a Mac).

## What was tested

| | Linux (Ubuntu 24.04) | macOS 15 (Apple silicon) |
|---|---|---|
| Builds, and passes the tests that need no game files | yes, at every change | yes, at every change |
| The game's logic with the real game files | eight recorded flights end in exactly the Windows version's state | not tested |
| The picture, drawn by the processor | two flights without a window, 602 pictures: the same as on Windows, dot for dot | not tested |
| The picture, drawn by the graphics card | a small made-up scene, at every change. With the real game, Vulkan was compared on Windows only: a few hundred of 8.3 million dots differ by one step of 255 | a small made-up scene, at every change |
| A real window, sound, controllers, full screen | not tested | not tested |
| Speed | not tested on Linux. On Windows, with Vulkan: 60 pictures a second at 4K, four flights, on an RTX 3060 | not tested |

The Linux version was tested on x86-64 processors only; on others setup builds a game whose 3D pictures the processor draws. For Remastered's drawing by the graphics card it needs a Vulkan driver; without one the
processor draws, which is slower. The distance counts then, the size of the picture hardly does: with *Draw distance* at Far or Maximum the game asks once whether to
shorten it to Near while there is no graphics card.

## Compared with Windows

Nothing is left out on purpose. These parts work in another way:

- **The manual's pages** are drawn by macOS itself. On Linux setup downloads a small library for it, PDFium.
- **RetroArch shaders** need the library librashader. On a Mac setup installs it. On Linux it is a package: for Debian,
  Ubuntu and Fedora on [its author's page](https://software.opensuse.org/download.html?project=home%3Achyyran%3Alibrashader&package=librashader),
  for others perhaps in your system's own collection. On Ubuntu 24.04 take the Debian 13 package: the one for Ubuntu is
  older, and a preset's settings cannot be changed with it. A `librashader.so` beside the game is used first.
- **A real MT-32** or another synthesizer on a MIDI port: `roland = port` in `f117a.ini` or the sound settings. The log
  lists the ports; `midi = N` chooses one.
- **The display's delay:** each picture waits until the last one is on the screen, which should keep the delay short (not measured there yet). On Linux
  this needs a graphics driver with `VK_KHR_present_wait`; the log says whether yours has it.

## Reporting a problem

Each start writes a log in the `logs` folder of the install; the ten newest are kept. It names your system, graphics card,
driver and settings, and shows your home folder as `~`. Please attach the newest one to an
[issue](https://github.com/TideGear/OpenNighthawk/issues) and say what you saw. [What the log holds](options.md#logs).
