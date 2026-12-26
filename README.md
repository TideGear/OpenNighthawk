# OpenNighthawk (F-117A Recompilation)

<a href="https://recomplauncher.com/game/opennighthawk"><picture><source media="(prefers-color-scheme: dark)" srcset="https://recomplauncher.com/assets/press/launcher/badge-light.svg"><img alt="Get it on RecompLauncher" src="https://recomplauncher.com/assets/press/launcher/badge-dark.svg" height="48"></picture></a>

<p><img src="docs/images/ON_Title_Composite.png" alt="OpenNighthawk title screen" height="180">&nbsp;&nbsp;<img src="docs/images/ON_In-Flight.png" alt="OpenNighthawk in flight" height="180"></p>

> **Not affiliated with anyone.** This is an unofficial, fan-made project. It
> is not affiliated with, authorized by, endorsed by, or associated with
> Atari Interactive, Inc., MicroProse, or any other rights holder.
> *F-117A Nighthawk Stealth Fighter* and all related marks are the property
> of their respective owners. **You must own a legal copy of the original
> game to use this software.** It is sold on
> [Steam](https://store.steampowered.com/app/328920/) and on
> [GOG](https://www.gog.com/en/game/f117a_nighthawk_stealth_fighter_20). Please buy it.

This is a fully **human-driven**, AI-powered recompilation **AND**
decompilation (both lockstep-verified) of the PC DOS classic *F-117A
Nighthawk Stealth Fighter 2.0* (MicroProse, 1991) for Windows. The
original's machine code is translated, instruction by instruction, into C
and compiled natively. Its routines are then progressively replaced by
named, explained C, each proven to behave identically to the original
instructions, register for register and clock for clock. It is not a
byte-matching decompilation: it does not rebuild the original EXE. Its
emulated PC supports the GOG release's DOSBox timing and a 386DX/33 profile
measured against 86Box. Every translated instruction is checked against a
reference interpreter validated on real silicon.

**This is not a lazy, fire-and-forget project.** I decide what gets
built, what counts as proof, which results to distrust and measure again,
and what is accepted. Nothing is called done because it compiles or looks
right; it is done when it matches the original under checks that are
written down here and that you can re-run on your own copy. F-117A is
near and dear to my heart, and I will keep supporting this game, well
past the first playable build.

**Why it matters.** The original DOS release is buggy and has not aged well.
It needs an emulator to run at all today. Its frame-rate controller
changes world speed with machine speed, and on a fast PC long-lived SA-5
missiles cannot cause proximity damage; its digitised speech can hang the
game; supply drops never earn credit; secret-airstrip missions are disabled
outside the Persian Gulf; and long missions can overrun an unbounded table
and corrupt the game's state. The catalogue in [docs/bugs.md](docs/bugs.md)
has the evidence for each. Keeping the game playable, faithfully, on today's
machines is a game-preservation job, and this project treats it as one.

**1:1 parity with the original is the first priority.** With fixes off, the
game does exactly what the DOS original does, including its bugs, which are
tracked in [docs/bugs.md](docs/bugs.md) so they can be fixed as switchable
options. 114 catalogued fixes and balance options are enabled by
default for normal play, including D1REAL and D1PROX. `--fix none` restores
the original behavior. The headless reference runner and ordinary parity
gates keep fixes off; recorded sessions restore their recorded fix set
(older logs mean no fixes). The separate `--fix QUIZ` option restores the
original aircraft-identification quiz. It is off by default and is enabled
only when named explicitly; `--fix all` does not enable it.

**Every bug we know of is listed**, fixed or not:

- [The full table](docs/bugs.md#summary): each bug's number, how sure we are of it, what goes wrong and which fix repairs it. The evidence
  follows below the table.
- [The fix plan](docs/fix-plan.md): the bugs found in December 2026, what each fix changes and how it affects play, and
  [everything left alone](docs/fix-plan.md#left-alone), with the reason.
- Possible bugs that were checked and cleared, or are not proven: [enemy detection](docs/detection-audit.md), [the rest of the
  game](docs/gameplay-audit.md) and [open questions](docs/bugs.md#r1-open-questions-from-this-project).
- [Player and owner reports](docs/owner-issues.md) about this version, with their status.
- In the game: press ` and open the fix list to read what each fix does and switch it on or off.

**On top of that parity, OpenNighthawk adds** (none of it changes the game's
logic unless it says it is a fix; "optional" means off until you ask for it):

- **On by default**
  - *Real-time pace*: fifteen simulation steps a second whatever the PC's speed
    (the D1REAL fix), so the world no longer runs faster on a fast machine.
  - *114 switchable fixes* for the original's bugs (missiles, speech
    hangs, supply-drop credit, secret airstrips, the table overrun) and for its
    enemy detection, missiles, autopilot, collisions and displays. `--fixes
    original` plays the shipped game, bugs included. Saves remember their fix
    set and warn once if you switch.
  - *Terrain masking*, a setting that setup explains and asks about (on if you
    are unsure): mountains and hills block the view for both sides, so you can
    hide behind them. The original lets everyone see through them.
  - *Works from your GOG or Steam install* without ever writing to it; saves
    live in `%APPDATA%\OpenNighthawk`.
  - *Every flight is recorded* (input log plus the starting save) and can be
    watched again with `--watch`, with seek, speed and jump keys.
  - *An in-game settings menu* (the ` key) with a description for every
    option, changed values in blue, and a Keys tab.
  - *The game's manual inside the game*: the menu's Manual tab shows your copy's PDF, with its table of
    contents; the flight waits meanwhile.
  - *Key remapping* (on the Keys tab, or any key with `--remap`) and *controller support* (dead zone,
    inversion, fire buttons, any button sent as a key).
  - *Sound*: AdLib through an OPL emulator, the PC speaker with smoothed
    digitised speech, and Roland music through Munt using your own MT-32 ROMs
    (or Windows MIDI).
  - *Screenshots* with Tab, a settings file (`f117a.ini`), and a windowed or
    fullscreen picture at 4:3 or with square pixels.
- **Optional visuals** (experimental; the original picture stays the verified
  one)
  - *Enhanced*: the same picture redrawn up to 4K, with in-between frames at
    your display's refresh rate.
  - *Remastered*: the 3-D view redrawn by this project's own renderer, with a
    widescreen view, depth-correct drawing, scenery drawn far past the
    original's reach (Draw distance, Terrain dots, Far object order) and
    smooth motion between the game's steps. Road and coastline jitter is
    gone, and `--remaster-view 4:3` keeps the original's framing with it.
  - *GPU compositor and GPU present path*, on by default for Remastered in a
    real window on Windows with a Direct3D 12 GPU (60 frames a second at 4K
    in the author's eight test flights; the CPU compositor is used without
    a GPU). `F117_GPU_COMPOSE=0` and `F117_GPU_PRESENT=0` turn them off. The
    GPU compute compositor matched the CPU compositor pixel for pixel in
    verification. The experimental hardware rasterizer may differ at the
    pixel level. Its acceptance checks focus on correct pictures and motion.
  - *Model detail* (Full by default in Remastered): every building and object
    in its most detailed version at any distance, so lights no longer appear
    suddenly as you fly closer.
  - *CRT look* (scanlines, phosphor mask, glow, curvature), drawn on the GPU
    with no extra frame delay when the GPU present path is on.
  - *RetroArch shader presets* (`.slangp`: CRT-Royale, crt-geom and the
    rest of RetroArch's library) through librashader, on any presentation,
    with a preset browser and live sliders for every parameter in the settings
    menu (Picture filters, RetroArch shader). Off until you choose a preset;
    the presets themselves are yours (RetroArch's shaders folder, or
    libretro's slang-shaders). Setup installs librashader.
- **Optional sound**
  - *Hybrid sound*: Roland music with AdLib effects together, or the Macintosh
    version's recordings in place of the DOS sounds, from files you supply.
  - *A fixed Munt seed* so the same input renders the same audio.
- **Optional accessibility and play options**
  - *Subtitles* for the radio calls (size and screen edge adjustable; long
    lines wrap instead of being cut off) and a *colour-vision aid* for the HUD.
  - *`--fix QUIZ`* brings back the aircraft-identification quiz on the GOG and Steam releases (both ship the same START.EXE, with the quiz switched off).
  - *A 386DX/33 timing profile* to play at a 1991 PC's pace.

## Quick start

When installing through RecompLauncher on 64-bit Windows, select the GOG or Steam game
folder containing `VGAME.EXE`, and under Add-ons, if you have them, your Macintosh copy of
F-117A (for its recorded sounds) and a folder of MT-32 ROM files (for Roland music).
Easy Setup downloads build tools after you accept their licences, copies your game
files into the install's library, and builds OpenNighthawk locally. Allow 5 to 15 minutes
and about 2 GB of temporary disk space.

1. **Own the game.** Buy F-117A on [Steam](https://store.steampowered.com/app/328920/) or
   [GOG](https://www.gog.com/en/game/f117a_nighthawk_stealth_fighter_20) and install it
   ([why](#you-need-your-own-copy-of-the-game)).
2. **Build.** On 64-bit Windows, download the setup ZIP from [Releases](https://github.com/TideGear/OpenNighthawk/releases/latest), extract it and double-click `setup.cmd`. It finds and verifies your GOG or Steam copy, asks a few questions (install folder, shortcuts, optional sound and picture settings), downloads a small Zig compiler and its other build tools, builds on your PC in about 5 to 15 minutes and installs the game. It downloads its own tools and needs none installed. See [Building](#building).
3. **Play.** Open the OpenNighthawk desktop shortcut or Start menu entry. Answer SETUP's questions as in 1991
   (2 for AdLib). Press the ` key for the settings menu. All options: [Running](#running).

## Status

Progress: **P1 100.00%, P2v4 100.00%, P3 98.54%, All 99.63%**. Work commit titles start with the
current figures (`py tools/progress.py --title`); [docs/progress.md](docs/progress.md) says what
they measure and [docs/roadmap.md](docs/roadmap.md) what is done and what is left.

| Area | Where it stands |
|---|---|
| **The game loop** | All of it runs: SETUP, the MicroProse logo, the intro, the front end (roster, pilot form, briefing, arming, hangar), takeoff, flight, the debriefing (END) and back. All three sound drivers work: AdLib (music and digitised speech through an OPL emulator), the PC speaker, and Roland (Munt synthesis with your MT-32 ROMs, or Windows MIDI; exact rendered Roland parity is still open). |
| **Translated** | All 17 code files and the LZEXE decompressor: 89,443 instruction starts, 96% of the bytes of the code areas (the rest is strings, tables and variables). On the scripted sessions no game instruction is interpreted under the default timing profile; only the emulated BIOS's own stubs are. |
| **Named and matched** | 2,353 registered routines have named, explained C equivalents proved against the original's instructions (five seeds x 4,000 random states each, 0 mismatches). They run 160,808 of the 163,907 instruction bytes the scripted routes execute; with 3,099 bytes of reviewed code that stays original by design, that is the **gameplay score, 100.00%**. Across all 17 code files, named code covers 208,915 of 208,915 creditable bytes; a further 48,034 matched bytes outside the routes are proved by fixtures only, and every one of them has a reviewed reference entry. Code found only by static analysis and not yet reviewed is outside these measures. |
| **Parity, measured** | 63 scripted routes, run as 62 sessions, end in identical state under the reference interpreter and the recompiled code (all of memory, the registers and every byte sent to the sound card, the palette, MIDI and the disk), checked every 50 million clocks. They cover boot to flight, full sorties through the debriefing, all three sound drivers, all nine theatres, every primary objective type, the pilot roster and the career to retirement ([every route](tools/routes/README.md)). Every translated instruction, reached or not, is also compared from random machine states (0 differences), the translator is checked against 8088 and 80286 silicon test vectors, and planted defects in the generated code are caught. |
| **Other machines** | The emulated PC is held to GOG's DOSBox (the machine the game is sold on: the machine probe, the intro's pictures and music), DOSBox-X, and 86Box running a 386DX/33 with MS-DOS 5.00. The 386DX/33 timing profile plays at a period PC's pace. |
| **Releases** | Steam's game files are byte-identical to GOG's (`tools/verify_install.py`), and the app finds its install. |
| **Visuals** | Optional sharper and smoother visuals (finer polygon geometry and HUD strokes up to 4K, original bitmap text and artwork kept) are **experimental**; the original picture is the verified one. See [Presentation](#presentation). |
| **What is left** | The code side (Phase 2) is complete: every code byte is matched and proved, original by design, or certified as not needed, and every matched routine passes the lockstep against the original at every gate seed (`P2v4`, [docs/progress.md](docs/progress.md)). Next: checking the Remastered picture against the original's own drawing code, then the rest of [Phase 3](docs/roadmap.md#phase-3---fixes-and-enhancements-switchable). Not scored: play by a person at the keyboard, rendered Roland output against an independent reference and listening checks, refresh rates above 60 Hz and other hardware ([Phase 4](docs/roadmap.md#phase-4---checked-by-people-and-independent-references)). |
| **Re-release features** | Partly built: see the list above and the [roadmap](docs/roadmap.md#phase-3---fixes-and-enhancements-switchable). The game's logic is the same under every presentation. |

How the parity claim is built and checked:
[docs/architecture.md](docs/architecture.md). The
[Windows build check](https://github.com/TideGear/OpenNighthawk/actions/workflows/windows.yml)
builds the full interpreter application and runs ROM-free CPU, machine and
comparator tests on pushes and pull requests. Game-dependent parity checks
run locally against the user's installation.

## You need your own copy of the game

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

## Building

On 64-bit Windows, download the setup ZIP from the
[Releases](https://github.com/TideGear/OpenNighthawk/releases/latest) page
(`OpenNighthawk-setup-*.zip`, source code only), extract it and double-click
`setup.cmd`. Setup downloads its own Python, portable CMake,
Ninja, shader compiler and Zig 0.14.1, checking pinned SHA-256 values. It
finds GOG and Steam installations and verifies the game files before building.
Setup downloads its own Python and build tools and does not use Git. Internet
access is needed for setup. The standard-account test used no developer tools
on PATH, but Visual Studio and Python remained installed elsewhere on that PC;
a PC with neither installed has not yet been verified.

The game is translated and compiled on your machine from your own copy.
Source releases contain no game data, generated C or prebuilt game executable.
When publishing a release, package the tagged source with
`py tools/package-source.py --ref TAG --out OUTSIDE_REPO\OpenNighthawk-setup-TAG-Windows-x64.zip`.
The packager requires a valid format-1 `recomplauncher.json` at the ZIP root.
RecompLauncher reruns its `prepare` step for each new release, rebuilding from
the copy of the game in the install's library (`keeps_copy`), so the player's own
copy is not needed again.
Setup installs the game (about 35 MB) to `%LOCALAPPDATA%\Programs\OpenNighthawk`
unless you choose another folder, copies your game files (and any Mac sounds and MT-32
ROMs you give it) into the install's `library`, which the game then reads instead of
your installation ([the library](docs/setup-user-guide.md#the-library)), adds the shortcuts you ask for and an entry in
Windows Settings, Apps, and removes its build files (about 1.4 GB) when it
finishes. Your pilots are kept outside the install folder, and running setup
again updates an existing install in place. Original game files are read, not
modified. Optional MT-32 ROMs and Macintosh sounds remain yours to supply; none
are downloaded. Windows SmartScreen or an antivirus may warn about the new
program the first time; see the [setup guide](docs/setup-user-guide.md).

To uninstall, use Windows Settings, Apps, OpenNighthawk, or double-click
`uninstall.cmd` in the install folder (it asks before deleting your pilots).

If automatic discovery fails, run `setup.cmd -Data "C:\path\to\F-117A"`
from the extracted source folder. `-InstallDir "D:\OpenNighthawk"` selects the
install folder, and `-AcceptLicences` takes every default without questions
(more options: the [setup guide](docs/setup-user-guide.md)). Errors stop setup
and explain what is missing or failed.

**Visual Studio fallback.** If Zig cannot build on your machine, install
Visual Studio Build Tools with Desktop development with C++ and a Windows
SDK, then run `setup.cmd -Compiler VisualStudio`. This fallback can require
administrator access and several GB. Setup uses an installed toolset; it
does not silently install Visual Studio. Rerunning setup cleans its recognized
incomplete work folder and restarts.

On the development PC the Zig build takes about five minutes (4 minutes 30
seconds on 7 November 2026). The Zig-built game gives the same pictures and
the same machine state as the Visual Studio build on the checks run so far
(901 of 901 picture checksums at three draw distances, identical end-of-run
state). Setup was tested end to end under Windows PowerShell 5.1 in a fresh
standard account, and by the author's interactive runs of the wizard. It has
not yet been run on a second PC or one with no Visual Studio or Python
installed anywhere. Validation and limits:
[setup validation](docs/zig-setup-validation.md).

Developers can still use `tools/build.cmd` with an installed MSVC toolset and
CMake/Ninja. `py tools/build_recomp.py --data INSTALL --work OUTSIDE_REPO`
translates, builds, gathers route coverage and checks parity; it needs an
installed Python. Capstone adds optional disassembly comments; Pillow and
NumPy support the separate picture/sound comparison tools. The setup path
does not need those Python packages. A developer build without generated C
supports only the interpreter. After a runtime change, `--parity-only`
checks the existing generated build without translating or rebuilding.

## Running

Setup users start the game from the shortcut or the Start menu (or `f117a.exe` in the install folder). The commands below refer to a developer build.

```bat
build\f117a.exe --data "C:\GOG Games\F-117A"
```

The game asks its original SETUP questions at each start (joystick, sound
card), as it did in 1991, unless a sound driver is chosen in the settings: then
the app answers them (and calibrates a connected joystick) without showing SETUP. Answer 2 for AdLib, or 3 for Roland with `roland`
set (and, for Munt, `mt32-roms`).

**Game and fixes**

| Option | Meaning |
|---|---|
| `--data DIR` | the game's folder (found automatically for common GOG/Steam paths) |
| `--save DIR` | where the game's own saves go (default: `%APPDATA%\OpenNighthawk\save`); the install is never written |
| `--engine recomp\|interp` | recompiled code (default) or the reference interpreter only |
| `--timing dosbox\|386` | the emulated PC's speed model: `dosbox` (default) is this machine's instruction model at `--ips`; `386` models a 1991 386DX/33 (original flight typically 5-9 fps with fixes off) |
| `--ips N` | emulated CPU speed under `dosbox` timing, instructions per second (60,000,000 in `f117a`; 9,000,000 in `f117run` and route checks, GOG DOSBox's `cycles=9000`). Default D1REAL separately targets fifteen simulation steps per second |
| `--sim-hz 8\|15` | the D1REAL simulation rate (below): 15 (default) or the earlier 8; `--sim-hz 8 --ips 20000000` is the previous play mode. Replays restore their recorded rate; logs without one use 8 |
| `--terrain-masking original\|realistic` | `realistic`: a mountain or hill between two sides hides them from each other: radars, pilots, SA-14 troops and missiles lose you behind it, and you cannot lock, guide a laser bomb or photograph a target behind one. `original`: everyone sees through the land. Setup asks, or the game does once on its first start; recordings store it ([how it works](docs/terrain-masking.md)) |
| `--fixes original\|recommended` | the fix set as a single choice: `original` plays the shipped game with every fix off; `recommended` enables the 114 normal-play fixes (the default). Later `--fix ID` options make a custom set. The saves remember the set that last wrote them (a `.fixset` file beside the save folder), and the app warns once when a session switches between the original game and a fixed set on the same saves |
| `--fix ID`, `--list-fixes` | enable a fix; `all` enables the 114 normal-play fixes, `none` clears the set. Normal play starts with all 114 enabled; `--fix none --fix D5` selects only D5. `QUIZ` requires explicit selection. Old `D6`, `D8`, `D189` and `Q11` entries are ignored. Listing prints the current selection |
| `--config FILE`, `--no-config` | read settings from FILE instead of `f117a.ini` beside the executable; or read none |

**Sound**

| Option | Meaning |
|---|---|
| `--roland munt\|windows\|off` | where Roland music goes: Munt's MT-32 emulation (needs `--mt32-roms`), the Windows MIDI synthesizer (General MIDI: wrong instruments), or nowhere |
| `--mt32-roms DIR` | the folder holding your MT-32 control and PCM ROMs, recognised by content whatever they are called (see [MT-32 ROMs](#mt-32-roms)); on its own it means `--roland munt` |
| `--midi N` | send Roland MIDI to Windows MIDI device N instead of the mapper |
| `--mt32-control FILE --mt32-pcm FILE` | name the two ROM files instead of a folder |
| `--opl dbopl\|nuked` | GOG DOSBox's OPL2 synthesizer (default), or Nuked OPL3 in OPL2 mode; both output at 44,100 Hz |
| `--speaker realsound\|pwm` | smoothed digitised speaker speech (default), or the original PWM carrier |
| `--adlib-speech dac\|dac-levels\|opl` | the AdLib driver's speech at Sound Blaster DAC loudness from the recorded samples (default), from the driver's coarse levels as before (`dac-levels`), or by the original quiet OPL method |
| `--mac-volume N`, `--roland-volume N`, `--adlib-volume N`, `--speaker-volume N` | the volume of each sound source, 0-200; 100 (default) balances them |
| `--sound ask\|adlib\|roland\|speaker` | the sound driver SETUP is answered with; `ask` (default) shows SETUP's own questions |
| `--adlib-effects`, `--no-adlib-effects` | with Roland music, whether the AdLib effects driver plays the effects beside it |
| `--mac-sounds DIR` | use the Macintosh recordings (`NNN.wav`) in DIR where the Mac version has one |
| `--music-source`, `--sound-source default\|mac\|dos` | which version's music or effects play: the best available (default), the Macintosh recordings, or the DOS drivers |
| `--mac-only-sounds yes\|no` | with effects from the Mac recordings, the Mac's sounds where DOS is silent: the hangar door as a flight opens, countermeasures empty, the pause opening and closing, the transfer's approval (default `no`) |
| `--mac-engine yes\|no` | with effects from the Mac recordings, the Mac's recorded engine (start, running loop, stop) in place of the DOS engine, whose pitch follows the airspeed (default `no`) |
| `--mt32-seed N` | a fixed random seed for Munt, so the same input renders the same audio (needs `--mt32-control` and `--mt32-pcm`) |

**Picture**

| Option | Meaning |
|---|---|
| `--scale N`, `--fullscreen`, `--no-aspect` | window size; fullscreen; square pixels instead of 4:3 |
| `--presentation original\|enhanced\|remastered` | the picture as a single choice: `original` is the exact 320x200 picture, sharp, at 4:3 (the default); `enhanced` draws in-between frames at the display's refresh rate, as fine as the display's height allows at 4:3 (`--present rerun` with a matching `--present-scale`). A later `--present` option refines it. `remastered` redraws the 3-D view natively with a wide view, far scenery and smooth motion between the game's steps ([Presentation](#presentation)); it needs the Remastered renderer. |
| `--present scan\|replay\|interp\|rerun` | the picture in flight; see [Presentation](#presentation) |
| `--present-scale N` | with `replay`, `interp` or `rerun`: the picture N times finer, 1-16 |
| `--present-line-width N` | fine HUD stroke width in output pixels, 0-20; 0 (default) scales with `--present-scale`, 1 is a thin stroke; text and artwork keep their original pixels |
| `--present-age interp\|extrapolate` | with `interp` or `rerun`: trail the original by one logic step and be exact at its frames (default), or predict beyond the latest frame (can overshoot a sudden change) |
| `--present-log FILE` | write one line per displayed frame (host time, game clock, picture ages and the work per frame in nanoseconds) for timing |
| `--draw-distance maximum\|far\|near\|original\|N` | Remastered: how far scenery is drawn; `original` keeps the game's short reach, `maximum` draws every ring to the limit of the game's arithmetic, N is in world units. Farther costs picture rate |
| `--dot-distance original\|near\|far\|maximum` | Remastered: how far the small dark dots on plain ground are drawn (default `near`); lit points follow `--draw-distance` |
| `--model-detail full\|original` | Remastered: `full` (default) draws every model in its most detailed version at any distance, so buildings' lights no longer pop in; `original` chooses by distance as the game does |
| `--far-light-size original\|perspective` | Remastered: `original` draws far lights and lines one game pixel wide at any distance; `perspective` (default) shrinks those beyond the game's own reach with distance, down to one screen pixel |
| `--map-marker-size N`, `--map-marker-angle N` | Remastered: your aircraft's triangle on the cockpit map: its length in per cent of the original's marker (25-400, default 100) and the angle at its nose in degrees (10-120, default 40) |
| `--map-marker triangle\|original` | Remastered: your aircraft on the cockpit map as a smooth triangle along your heading (the default) or the original's small arrow |
| `--map-marker-outline N` | Remastered: a dark outline round that triangle, in game pixels (0-4, default 0: none), so it stays visible on the white route line when the map is zoomed in; the triangle and outline are drawn over the route |
| `--map-marker-outline-colour RRGGBB` | Remastered: that outline's colour as hex (default `000000`, black); the nearest of the game's 256 colours is drawn, so it fades with the cockpit |
| `--remaster-view wide\|4:3` | Remastered: `wide` (default) fills a wide window with a wider view; `4:3` keeps the original's framing, with black bars in a wide window. Either way the picture is redrawn without the original's road and coastline jitter |
| `--extended-cockpit yes\|no` | Remastered in a wide window: `yes` (default) continues the cockpit's left, right and rear views to the edges of the picture; `no` keeps their original 4:3 artwork in the middle |
| `--pick-order exact\|fast` | Remastered: the order far objects are sorted in. `exact` (default) is the order every picture comparison was made against; `fast` is cheaper by about 0.8 ms a frame at Maximum and lets objects tied on distance swap places, changing a few edge pixels in some frames |
| `--crt`, `--crt-mask`, `--crt-glow` | a CRT look: dark scanlines, a coloured phosphor mask, and a soft glow around bright parts (settings menu: Picture filters) |
| `--shader PRESET.slangp`, `--shader-params "name=value;..."` | a RetroArch shader preset in place of the built-in CRT look, and its changed parameters (settings menu: Picture filters, RetroArch shader; it writes both) |
| `--shader-lines N`, `--shader-pictures all\|original` | the preset on Enhanced and Remastered: their detailed picture is first reduced to N lines so a CRT preset's scanlines show (default 400; 240 is a softer TV look, 0 the full picture); `original` keeps the preset to the Original picture |

**Recording, replay, controls and accessibility**

| Option | Meaning |
|---|---|
| `--record FILE`, `--no-record`, `--replay FILE` | record this session's input to FILE, or record nothing; play a recorded input log back |
| `--watch latest\|SESSION`, `--seek SECONDS`, `--replay-fixes log\|cli` | play a recorded session again (from the sessions folder beside the save folder), starting this many seconds in; a recording plays with the fixes it was flown with (`log`), or with this command line's (`cli`) |
| `--remap A:B` | swap two keys, in SDL key names (`Q:W`, `Left Shift`, `F5`, `Keypad 4`); repeatable. The Keys tab in the settings menu does the same |
| `--pad-deadzone N`, `--pad-fire1 N`, `--pad-fire2 N`, `--pad-invert-x`, `--pad-invert-y`, `--pad-keys B:KEY,...` | controller options: the stick dead zone (0 to 50), the fire buttons, axis inversion, and extra buttons sent as keys (for example `2:G,3:Left Shift`) |
| `--joystick auto\|yes\|no`, `--key-stick yes\|no`, `--look hold\|latch`, `--joy-stick-x`, `--joy-stick-y`, `--joy-throttle`, `--joy-fire1`, `--joy-fire2` CONTROL, `--joy-keys`, `--joy-switches` LIST | joysticks, HOTAS and pedals: SETUP's joystick answer, the arrow keys on the stick, and which control of which device does what ([controllers.md](docs/controllers.md)) |
| `--colourblind off\|protanopia\|deuteranopia\|tritanopia` | a colour-vision aid for the HUD colours |
| `--subtitles` | show radio calls as text so they can be read as well as heard |
| `--subtitle-size auto\|normal`, `--subtitle-position bottom\|top` | subtitle look: `auto` (default) is large when the line fits and wraps longer lines at the smaller size, `normal` always uses the smaller size; `bottom` (default) or `top` of the picture. Short messages such as the screenshot note use the other edge, so the two never overlap (settings menu: Text and messages, applied at once) |
| `--manual FILE` | the PDF the menu's Manual tab shows, when it is not the game's own `Manual.pdf` (see [the manual](docs/settings.md#the-manual)) |
| `--screenshot-note yes\|no` | the brief on-screen message after a screenshot (default `yes`; settings menu: Text and messages) |

Any option the app does not recognise (for example `--help`) prints a usage
summary. Diagnostic options not in the table: `--log FILE` (the machine log, ending with the final state hash),
`--exit-after CLOCKS` (stop at that instruction clock), `--time-us N` (the DOS clock's start, in microseconds),
`--coverage FILE` (record which instructions ran), `--audio-dump FILE` (the mixed audio) and `--audio-queue-log FILE` (the audio queue's fill).

The default D1REAL fix replaces the original adaptive simulation cadence with
fifteen simulation steps per real second, thirty during 2x time compression;
it is validated at the default 60,000,000 ips
([validation and 4K60 results](docs/speed-sweep.md#fifteen-step-play-mode-validation); 40,000,000 ips
cannot keep up in compressed flight). See
[the timing option](docs/bugs.md#d1real-real-time-simulation-cadence). The
separate `D1TTL`, `D1SLOT`, `D1PROX` and `D1ACCEL` fixes repair incoming
missile lifetime, slot reuse, proximity sampling and acceleration.

Host keys (chosen so as not to collide with the game's):

| Keys | Action |
|---|---|
| ` (tilde) | the menu: three tabs, Settings, Keys and Manual; pauses the game. Tab switches tab, ` or Esc closes it |
| Alt+Enter | toggle fullscreen |
| Ctrl+Alt+P | pause / resume |
| Tab or Ctrl+Alt+C | screenshot in live play (Tab with the menu closed): a PNG named `OpenNighthawk YYYY-MM-DD HH-MM-SS.png` in your Pictures folder, in `OpenNighthawk` (change it with `--screenshots DIR`, the `screenshots` ini key or Settings, Folders), with a brief on-screen message naming the file (turn it off with `--screenshot-note no`); a second picture in the same second gets ` (2)`. In a replay, Tab saves `screenshots/<session>-clock<flight clock>.bmp` beside `sessions` so the picture names the flight and moment, unless a screenshots folder is given |
| G, digits, Enter (watching a replay) | jump to that second |
| + / - / 0 (watching a replay) | faster / slower / normal speed |
| ] / [ (watching a replay) | jump 30 seconds on / back |
| Ctrl+Alt+R (watching a replay) | start the replay again |
| Ctrl+Alt+F12 | quit |

Esc is the game's own (it cancels the Alt+Q quit dialog in flight, skips the title animation, cancels a text entry), so it
only does anything in the menu while the menu is open. `Ctrl+Alt+S` and `Ctrl+Alt+K` still open the menu on the Settings and Keys tabs.

**Changing keys.** On the Keys tab, move to a command's row, press Enter, then press the new key (Escape cancels). The keys swap,
so no two keys do the same thing; changed rows show the new key in blue, and Backspace restores a row's default. A controller button
or joystick control pressed instead of a key is bound to that row, beside any already there (a row can have several controls). Assignments are live and saved immediately; *Reset all settings
to default* clears them.

**Settings pages.** Video, Audio and Advanced pages group the picture controls, the sound controls and the machine/simulation controls. Nondefault values are blue;
each setting has a description. *Reset all settings to default* takes effect when you Save and keeps game/sound folders.
See the [settings guide](docs/settings.md) for restart, reset and key-mapping behavior.

**Controllers, joysticks and HOTAS.** Settings, then *Controls*: *Joystick* (auto, yes or no: SETUP's question, answered
and calibrated for you), *Arrow keys fly*, *Look* (hold or latch), the gamepad's dead zone, inversion and fire buttons, and press-to-bind rows for the
stick axes, a throttle lever, the fire buttons, gear, flaps and brake switches (toe brakes too) and any control as a key. Any
number of devices, plugged in or out while the game runs. On the Keys tab, a controller button or joystick control can be
pressed instead of a key. See [controllers.md](docs/controllers.md) for how the throttle and switches drive the game's own
keys, and the `f117a.ini` names (`joystick`, `joy-throttle`, `joy-switches`, `joy-keys` and the `pad-` settings).

**Looking around.** A gamepad's right stick looks ahead, back, left or right (the game's Shift /, >, < and M) while it is
held, then goes back to the cockpit; R3 is the compact cockpit (C). *Look* set to latch keeps the view, as the keys do. Both
are ordinary bindings on the Keys tab ([controllers.md](docs/controllers.md#looking-around)).

**From the couch.** A gamepad alone is enough: A and B answer SETUP's joystick question and the D-pad picks its sound
driver (left 1, down 2, right 3); Back opens the settings menu, where the D-pad moves, A selects and B goes back;
*Quit OpenNighthawk* in the menu quits. Steam Big Picture and Steam Deck start in full screen unless `f117a.ini` sets
`fullscreen` ([controllers.md](docs/controllers.md#from-the-couch-a-gamepad-only)).

### Settings file

Any option except `--config`, `--no-config` and `--list-fixes` can also be
kept in a settings file: copy `f117a.example.ini` (copied beside `f117a.exe`
by the build) to `f117a.ini` in the same folder and edit it - one option per
line without its dashes (`data = C:\GOG Games\F-117A`, `roland = munt`,
`mt32-roms = C:\ROMs`, `fullscreen = yes`, `presentation = enhanced`,
`fixes = original`).
Fix entries apply in order: `fix = none` followed by `fix = D4, D5` selects
only those two; leaving fix settings out keeps all fixes enabled for normal play.
Relative paths are taken from the file's folder, and an option given on the
command line still wins (any Roland option there replaces all of the file's).
`--config FILE` reads another file; `--no-config` ignores it.

**Portable mode.** Put an empty file named `portable.txt` beside `f117a.exe` (or answer yes to setup's *Portable install* question, `-Portable` when scripted) and the
pilots, recorded flights and watch copy go to `userdata\`, screenshots to `screenshots\` and logs to `logs\`, all in the
install folder, so it can be moved or copied with its data. Settings (`f117a.ini`) and the Mac recordings are always
there. To carry the game files or the MT-32 ROMs along too, copy them into the folder and give `data` and `mt32-roms`
as relative paths.

**Logs.** When the game is started from a shortcut, Explorer or RecompLauncher, what it prints (warnings, and the
fault and stack of a crash) goes to `logs\f117a-<date>-<time>.log` beside `f117a.exe`; the newest ten are kept.
Started from a console or with its output redirected, it prints there as before. Setup's own logs are separate.
The log names the sound device and the sound driver the game loaded, and adds a `[health]` line for any five seconds in
which the sound ran dry or the game fell behind real time (with how many pictures were late), plus a summary at exit:
attach it to a report about sound or speed.

### Presentation

**Enhanced and Remastered are experimental.** *Original* (`--presentation original`) is the verified picture, exactly what the
emulated VGA scans out. Expect objects that appear or vanish at the edges of the view, depth and drawing glitches, and, unless you
raise Draw distance (Near, Far or Maximum, which costs picture rate), a draw distance no longer than the original's. They never
change the game itself, and reports of what looks wrong are welcome.

By default (`--present scan`) you see exactly what the emulated VGA scanned
out, at 320x200. The other modes are optional and never change the game
itself:

- `--present replay --present-scale N` redraws the same picture from the
  original's own draw records, N times finer: the 3-D scene's polygons from
  their vertices and the HUD's lines on the output grid, with the original
  text, sprites and cockpit artwork kept. It shows a new picture only when
  the game draws one, and is the verified, sharp mode. Scale 9 fills a 4K
  screen's 2160 lines at 4:3.
- `--present rerun` adds in-between pictures, one logic step behind, drawn
  by the original's own unmodified drawing code on a disposable copy of the
  machine, then refined at the chosen scale. `--presentation enhanced`
  selects it.
- `--present interp` adds in-between pictures by moving matched shapes
  between two frames; anything without a match holds and then switches
  halfway. Superseded by `rerun`; kept as an experiment.
- `--presentation remastered` rebuilds the 3-D view with this project's own renderer from a render copy of the machine: a wide view in a widescreen window, depth-correct drawing, and
  far scenery out to the whole map (the *Draw distance*, *Terrain dots* and *Far object order* settings), drawn at the display's refresh rate. It is experimental. Remastered composes and presents the picture on the GPU
  (Windows with a Direct3D 12 GPU; the CPU compositor is used automatically without one, and `F117_GPU_COMPOSE=0` / `F117_GPU_PRESENT=0` turn the GPU path off): at 4K on the author's
  machine it holds 60 pictures a second on all eight test flights, with one frame in flight (`F117_SDL_TWO_FRAMES=1` allows two) and about 33 ms from
  present to display. With High-refresh the next picture's render copy runs one picture ahead on its own thread (`F117_COPY_AHEAD=1` or `=0` forces it).
  See [docs/gpu-compositor.md](docs/gpu-compositor.md).
  **For perfectly smooth play on an NVIDIA card,** set Power management mode to *Prefer maximum performance* for `f117a.exe` (NVIDIA App: Graphics,
  Program Settings; or NVIDIA Control Panel: Manage 3D settings). On *Normal* the card lowers its memory clock every few seconds while the game uses
  under half of it, and now and then a switch holds a finished picture back one refresh (one or two 33 ms hitches in a three-minute flight on the
  author's RTX 3060; none with the setting, eight flights).
  In widescreen with extended draw distance, the mission loading picture stays up until the distant scenery is ready.
  The cockpit map moves its warning outlines smoothly between game steps and keeps the game's separate warning strokes.
  What the game moves in steps also moves every picture in Remastered: the landing gear and weapon-bay doors, smoke puffs
  growing, and explosion and puff pictures blended between frames. Dusk and dawn fade smoothly in Enhanced and Remastered
  instead of changing a quarter of the picture at once, arriving at each of the game's colours as the game sets it
  (`F117_DUSK_FADE=0` keeps the steps).

**High-refresh mode (120+ Hz)** is experimental. Set `high-refresh = off|auto|on`
in the INI, use `--high-refresh off|auto|on`, or change it in Video and restart.
Off is the default. Auto enables it for Remastered GPU rendering above 65 Hz
or with VSync off, including a 60 Hz display with VSync disabled. On forces
it for Remastered GPU rendering. It allows two render copies in flight and
shares distant geometry on compatible GPUs. It does not set the display
refresh rate or guarantee 120 fps.

**Higher resolution (`--present-scale` above 1) and higher frame rates
(`interp`, `rerun`) are experimental.** Both redraw what the original draws,
so they keep the original renderer's quirks: roads, coastlines and other
edges jitter as they do in the original; objects can appear in front of or
behind others in the wrong order, as the original's drawing order puts them;
lines and dots keep the same thickness at any distance; and there may be
others. The window presents one picture per display refresh (vsync), so
`interp` and `rerun` run at the refresh rate Windows has set for the display
(60 fps at 60 Hz, 144 fps at 144 Hz) if the PC keeps up; the game's own
logic still steps at its own rate (fifteen a second under the default
D1REAL), and the extra pictures fall between its steps. Design, status and
measurements: [docs/presentation.md](docs/presentation.md).

For a 4K display, choose Remastered (or Enhanced) in setup or the ` menu: Picture detail `auto` fits the display's height (9 on 3840 x 2160, 4 on 1080p) and
setup asks whether to start in full screen. Select 3840x2160 at 60 Hz in Windows' display settings first. For the sharp mode without in-between frames,
use `--present replay --present-scale 9`.

### Roland and Munt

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

### MT-32 ROMs

You supply two ROM files from a Roland MT-32 (or CM-32L): the **control ROM** (the unit's firmware) and the
**PCM ROM** (its sampled sounds). Put them in one folder and point `mt32-roms` at it. The files are recognised by
their SHA-1, so their names do not matter. F-117A (1991) wants the first-generation MT-32 with a 1.0x control ROM;
2.0x and the CM-32L are accepted as fallbacks. The accepted ROMs, their SHA-1 values and how they were compared
are in [docs/mt32-roms.md](docs/mt32-roms.md).

## Verifying parity yourself

Host sound, moving rendering and shortcut behavior have a separate
[recorded-flight acceptance suite](docs/host-acceptance.md). Run it before
deploying host/presentation changes. It supplements the machine gates below;
its report cannot claim simulation parity or owner/GOG acceptance.

Every claim above can be re-run on your own copy:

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
[tools/ref86box/build_dosbox_x.md](tools/ref86box/build_dosbox_x.md) and
[tools/ref86box/build_86box.md](tools/ref86box/build_86box.md). The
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
[tools/routes/README.md](tools/routes/README.md) and
[docs/architecture.md](docs/architecture.md#observing-flights-through-normal-controls).
Career routes chain actual earned saves; no saved game is distributed. The dated
[parity audit](docs/parity-audit.md) records the DOSBox save, flight, input
stress, host pacing and rendered audio comparisons, with their differences.
Every process the project repeats, and what it costs, is listed in
[docs/repeated-processes.md](docs/repeated-processes.md).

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
| `third_party/` | DOSBox DBOPL and Nuked OPL3, the two OPL synthesizers |
| `tools/` | the build pipeline, unpacker, scripted routes, checks |
| `tests/` | silicon-vector harnesses for the interpreter and for generated code; lockstep and unit tests |
| `docs/` | [architecture](docs/architecture.md), [roadmap](docs/roadmap.md), [progress scoring](docs/progress.md), [original-game bugs](docs/bugs.md), [presentation](docs/presentation.md), [parity audit](docs/parity-audit.md), [repeated processes](docs/repeated-processes.md), [provenance](docs/provenance.md), [other versions](docs/other-versions.md) (Macintosh, Amiga), [MT-32 ROMs](docs/mt32-roms.md) |

## Licence

GPL-3.0 (see [LICENSE](LICENSE)). It covers this repository's code only and
grants nothing over the game, its data, or anything derived from them.
DOSBox DBOPL is GPL-2-or-later and Nuked OPL3 is LGPL-2.1-or-later; see
[docs/provenance.md](docs/provenance.md).

**This project takes no money.** There is no donation link, no sponsorship,
no paid build and no monetisation of any kind, and there will not be. If you
want to spend money on F-117A, spend it on
[the game](https://store.steampowered.com/app/328920/).

## Legal

*F-117A Nighthawk Stealth Fighter 2.0* and its assets are the property of
their rights holder. Atari Interactive re-acquired the MicroProse air-combat
catalogue in April 2023 and **the game is still sold**: this is not an
abandonware project, and it is not treated as one.

This project distributes no copyrighted material and requires you to supply
your own legally obtained copy. It exists for interoperability and
preservation: so that people who own the game can still run it, faithfully,
on hardware it was never written for, and later without its original
defects.

The game's name is used only to say truthfully what this software is
compatible with. No MicroProse or Atari logo, box art or trade dress is
used, and no claim of association is made or implied.

**Please do not use this project to help anyone pirate the game.** Issues,
pull requests and discussions asking where to download game data will be
closed. Buy it; it is inexpensive and still available.

## Acknowledgements

- **Zig contributors**, for the MIT-licensed Zig compiler used by setup. Zig is downloaded at run time, not redistributed in source releases.

- **MicroProse / MPS Labs**, for the game, and for release notes that are
  still telling us how it works.
- **86Box** (the 86Box team), for the 386DX/33 reference PC the timing profile
  is held to, and the source its cycle costs come from.
- **DOSBox** (the DOSBox Team), for GOG's release, the timing reference; for the
  DOS services, mixer and VGA behaviour ported from its source; and for DBOPL,
  the reference OPL2 synthesizer.
- **DOSBox-X** (Jonathan Campbell and contributors), for a second reference
  machine.
- **Munt** (the Munt team), for the Roland MT-32 emulation.
- **Nuked OPL3** (nukeykt), for the AdLib's chip.
- **SDL** (Sam Lantinga and the SDL contributors), for the window, input and
  audio.
- **SingleStepTests**, for the 8088 and 80286 hardware vectors.
- **Capstone**, for the disassembly comments in the generated C and in the
  matched-routine drafts.
- **Ghidra** (the NSA Research Directorate and the Ghidra contributors), the decompiler
  used as a reading aid on the large routines; its output informs the reading only, and the
  lockstep check decides correctness.
- **debugcom** and **damsonn**, for the mission-generator and secret-airstrip analysis (debugcom) and the fan patch for it (packaged by damsonn) that the
  bug tracker cites.
- **GOG** and **Steam**, for keeping the game on sale.
