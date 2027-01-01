# OpenNighthawk

<a href="https://recomplauncher.com/game/opennighthawk"><picture><source media="(prefers-color-scheme: dark)" srcset="https://recomplauncher.com/assets/press/launcher/badge-light.svg"><img alt="Get it on RecompLauncher" src="https://recomplauncher.com/assets/press/launcher/badge-dark.svg" height="48"></picture></a>

<p><img src="docs/images/ON_Title_Composite.png" alt="OpenNighthawk title screen" height="180">&nbsp;&nbsp;<img src="docs/images/ON_In-Flight.png" alt="OpenNighthawk in flight" height="180"></p>

**Play *F-117A Nighthawk Stealth Fighter 2.0* (MicroProse, 1991) as a native program, without DOSBox.**
It is the original PC game, translated from its own machine code: the same missions and the same flying, with more
than a hundred bug fixes and, if you want them, a widescreen picture up to 4K, mountains that hide you from radar, and
controller support.

**You need your own copy of the game**, from [Steam](https://store.steampowered.com/app/328920/) or
[GOG](https://www.gog.com/en/game/f117a_nighthawk_stealth_fighter_20). OpenNighthawk is free, contains no game files,
and is an unofficial fan project, not affiliated with Atari Interactive, MicroProse or any other rights holder.

## Install

You need 64-bit Windows 10 or 11 (or Linux or macOS, see below), an internet connection and about 2 GB of free disk space while it builds.

1. Install F-117A from Steam or GOG.
2. Install OpenNighthawk in one of two ways:
   - **From a launcher:** [get it on RecompLauncher](https://recomplauncher.com/game/opennighthawk) and choose your game folder (the one with `VGAME.EXE`).
     [Quiver Launcher](https://github.com/QuiverLauncher/quiver-launcher) and [Decomp Buddy](https://github.com/TanookiStudios/decomp-buddy) list it too.
   - **By hand:** download the ZIP from [Releases](https://github.com/TideGear/OpenNighthawk/releases/latest),
     extract it and double-click `setup.cmd`. It finds your game and asks a few questions; after the licence question, Enter takes the usual answer.
3. Wait 5 to 15 minutes. The game is built on your PC from your own files. Your Steam or GOG folder is never changed.
4. Start OpenNighthawk. It asks the 1991 questions about joystick and sound first; for sound, 2 is AdLib.

**Linux and macOS (experimental):** download the `Linux-macOS-experimental` archive from the same page, unpack it and type
`sh setup.sh --data /path/to/F-117A` in its folder. [What was tested, and what it needs](docs/linux-macos.md).

To update, run the new version's setup, or update in the launcher; your pilots and settings are kept. If Windows warns
about an unknown program, or something goes wrong, see the [setup guide](docs/setup-user-guide.md).

## What you get

- **The original game.** Switch the fixes off and it behaves as the DOS version did, bugs included. That is
  [checked by machine](docs/architecture.md#verification-why-11-is-a-claim-with-evidence), instruction by instruction, not judged by eye.
- **143 fixes, on by default**, each with its own switch: missiles that could not hurt you on a fast PC, speech that
  hung the game, supply drops that never earned credit, secret airstrips missing outside the Persian Gulf, and more.
  [Every bug we know of](docs/bugs.md#summary) is listed, fixed or not.
- **The right speed on any PC.** The original ran faster on faster machines.
- **Terrain masking.** Mountains and hills hide you from radar, and your targets from you. The original let everyone
  see through them. Setup asks which you want. [How it works](docs/terrain-masking.md).
- **Two looks:** *Original* (the exact 1991 picture) and *Remastered* (the world redrawn in widescreen, with smooth
  motion and scenery far into the distance). CRT effects and RetroArch shaders work on both. [Compare them](docs/pictures.md). Fly with the Macintosh version's darker nights (the
  default), or with its whole cockpit from your own Mac copy ([Mac graphics](docs/mac-graphics.md)).
- **Sound:** AdLib and PC speaker; Roland MT-32 music with [your own ROMs](docs/mt32-roms.md); the Macintosh
  version's recorded sounds from your own Mac copy.
- **Controls:** remap any key; gamepads, joysticks, throttles and pedals. A gamepad alone is enough to play.
  [Controllers](docs/controllers.md).
- **The manual, inside the game.** The menu's [Manual tab](docs/settings.md#the-manual) shows the game's own PDF; type a word
  to search it. Pages where the 1991 manual is wrong about the game have an `F1: note` ([manual errata](docs/manual-errata.md)).
- **And:** every flight is recorded and can be watched again, subtitles for the radio, a colour-vision aid for the
  HUD, and the aircraft-identification quiz the Steam and GOG versions leave out (off by default).

## Keys to know

| Key | What it does |
|---|---|
| `` ` `` (left of 1) | the OpenNighthawk menu: every setting, and the full list of the game's keys. The game waits meanwhile |
| Tab | screenshot, saved in Pictures\OpenNighthawk |
| Alt+Enter | full screen or window |
| Ctrl+Alt+P | pause |
| Ctrl+Alt+F12 | quit |

All settings are explained in the menu and in the [settings guide](docs/settings.md); command-line options, the
settings file and portable mode are in the [options reference](docs/options.md).

## Known limits

- *Remastered* is experimental: you may see objects appear at the edge of the view, or drawn in the wrong order. It
  never changes the game itself.
- *Remastered* needs a Direct3D 12 graphics card to be fast (Vulkan on Linux, Metal on a Mac). On the author's PC (Ryzen 9 7950X, RTX 3060) it holds 60 pictures a second
  at 4K. More than 60 is possible but experimental.
- The Linux and macOS versions are experimental: nobody has yet played a whole mission on a real Linux or Mac desktop.

Found something wrong? [Open an issue](https://github.com/TideGear/OpenNighthawk/issues) and attach the newest file
from the `logs` folder beside `f117a.exe`. Problems already reported are in [this list](docs/owner-issues.md).

## The project

This is a fully **human-driven**, AI-powered recompilation **and** decompilation. The original's machine code is
translated, instruction by instruction, into C and compiled natively. Its routines are then replaced by named,
explained C, each proven to behave identically to the original instructions, register for register and clock for clock.

**This is not a lazy, fire-and-forget project.** I decide what gets built, what counts as proof, which results to
distrust and measure again, and what is accepted. Nothing is called done because it compiles or looks right; it is done
when it matches the original under checks that are written down here and that you can re-run on your own copy. F-117A is
near and dear to my heart, and I will keep supporting this game.

**Where it stands** (P1 100.00%, P2v4 100.00%, P3 97.81%, All 99.45%): the translation and its proof are complete;
fixes and visual improvements continue. [What is done and what is left](docs/roadmap.md) ·
[what the figures measure](docs/progress.md)

## Documentation

- **Playing:** [setup](docs/setup-user-guide.md) · [Linux and macOS](docs/linux-macos.md) · [settings and the manual](docs/settings.md) · [the two looks](docs/pictures.md) ·
  [controllers](docs/controllers.md) · [MT-32 ROMs](docs/mt32-roms.md) · [all options](docs/options.md)
- **The game:** [every known bug](docs/bugs.md#summary) · [manual errata](docs/manual-errata.md) · [what each fix changes](docs/fix-plan.md) and
  [what was left alone](docs/fix-plan.md#left-alone) · [terrain masking](docs/terrain-masking.md) ·
  [enemy detection](docs/detection-audit.md) · [other versions](docs/other-versions.md) (Macintosh, Amiga)
- **Developers:** [building and checking](docs/building.md) · [architecture](docs/architecture.md) ·
  [roadmap](docs/roadmap.md) · [progress](docs/progress.md) · [provenance](docs/provenance.md) ·
  [the Linux and macOS port](docs/porting.md)

## Licence and legal

The code is [GPL-3.0](LICENSE); third-party parts are listed in [provenance](docs/provenance.md). The licence covers this
repository only and grants nothing over the game or its data.

*F-117A Nighthawk Stealth Fighter 2.0* belongs to its rights holder, and **it is still sold**. This project
distributes no copyrighted material: no game files, no ROMs and none of the translated game code. It exists for
interoperability and preservation. The game's name is used only to say what this software works with. If you find
anything here that breaches this, please open an issue. Do not use this project to help anyone pirate the game; requests for
game data will be closed.

**This project takes no money:** no donations, no sponsorship, no paid build. If you want to spend money on
F-117A, spend it on [the game](https://store.steampowered.com/app/328920/).

## Thanks

- **The game:** MicroProse / MPS Labs: Jeffery L. Briggs, Joe Hellesen, Ed Fletcher and [the whole team of 1991](docs/provenance.md#the-1991-team),
  building on Sid Meier's F-19 Stealth Fighter. **GOG** and **Steam** keep it on sale.
- **People:** [csig1001-commits](https://github.com/csig1001-commits) for all the helpful reports and suggestions ·
  [doerrhb](https://github.com/doerrhb) for the idea of the extended cockpit · [Xarishark](https://github.com/Xarishark) for improving
  setup in RecompLauncher · [mongobonix](https://github.com/mongobonix) for finding why setup failed on Macs and Linux with their own SDL ·
  **debugcom** and **damsonn** for the secret-airstrip analysis and its fan patch ·
  [kylofon](https://github.com/kylofon) for being nice and supportive.
- **In the game:** **DOSBox Team** (its DBOPL AdLib synthesizer) · **Nuked OPL3** (nukeykt) · **Munt** for the MT-32 · **SDL** (Sam Lantinga
  and contributors) · **librashader** for the shaders · **PDFium** (and bblanchon's builds) for
  the manual's pages on Linux · **GNU Unifont** for the menu's letters.
- **Behind it:** **DOSBox**, **86Box** and **DOSBox-X** (Jonathan Campbell and contributors), the reference machines · **SingleStepTests**
  (Daniel Balsom) for the processor test vectors · **Capstone** and **Ghidra** (NSA Research Directorate and contributors) as reading aids ·
  **Tesseract** and **RapidOCR** for reading the manual's scans · **Zig**, **CMake**, **Ninja** and **Python** for setup · **The Unarchiver** for
  the Mac version's sounds · **DOS Days** and the **Total DOS Collection** (Internet Archive) for the game's history.
- **Launchers** that carry it: **RecompLauncher**, **Quiver Launcher** and **Decomp Buddy**.
