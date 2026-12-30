# Local setup guide

Download the setup ZIP, extract it to a normal folder and double-click `setup.cmd`.
Keep your own GOG or Steam F-117A installation installed: setup finds it, checks it,
and builds OpenNighthawk from it on this PC. It needs internet access, about 1.5 GB of
free space while it builds, and about 5 to 15 minutes.

## What the wizard asks

1. **Licences.** The tools it downloads and their licences, including Microsoft's terms
   for the shader compiler; type yes to continue (any case; no stops setup).
2. **Install folder.** Default `%LOCALAPPDATA%\Programs\OpenNighthawk` (press Enter to
   accept). The game itself, about 35 MB, goes there, and its **library** (below).
3. **Shortcuts.** A desktop shortcut and a Start menu entry, each optional.
   **Portable install** (default no): keep pilots, recorded flights, screenshots and logs in the install
   folder instead of your user profile, so the folder can be moved or copied with them (`portable.txt`).
4. **Sound (optional).** AdLib music, effects and speech are the default and need
   nothing. If you have the two Roland MT-32 ROM files, give their folder (setup checks
   them by hash and copies them into the library) for MT-32 music. If you have the Macintosh version of F-117A, give its
   StuffIt archive (`.sit`), a folder holding it, or an unpacked copy (disk images are not read):
   setup imports its 33 recorded sounds, music and speech words into the library's
   `mac-sounds`, and the game then uses them first (Mac, then Roland, then
   AdLib). From a copy of release 2.1 it also takes the three files that the
   [Mac graphics](mac-graphics.md) need, a setting that stays off until you turn it on. Unpacking an archive uses The Unarchiver's `unar`, downloaded and checked
   like the other tools. A failed import does not stop setup; the game uses AdLib.
5. **Settings (optional).** Take the defaults, or choose the visuals (Original, Enhanced or
   Remastered), full screen, and whether the bug fixes are on. If you choose Remastered,
   setup also asks for the **Remastered view** (wide, which fills a widescreen window with
   extra view at the sides, or standard 4:3) and the **draw distance** (Original, Near,
   Far or Maximum: how far away buildings, lights and scenery are drawn; farther looks
   better and costs frame rate). Everything can be changed later in the game with the `
   key.

## Installing from a launcher

- **RecompLauncher** shows the tool licences and your game folder in its own Easy Setup, then runs the same
  setup without further questions.
- **Quiver Launcher** asks for your game folder. When the build starts, setup shows the licences in a window of
  its own; choose Yes to build. No, or no answer within half an hour, stops with nothing downloaded.
- **Decomp Buddy** downloads and unpacks the setup ZIP. Open the game's folder from there, double-click `setup.cmd`
  and answer the questions above; the game goes into the install folder you choose. When setup is done, Play in
  Decomp Buddy starts the game. After an update there, Play opens the new version's setup first.

An install made by RecompLauncher or Quiver Launcher takes the defaults, keeps the game in the launcher's own
folder and adds no shortcuts; its setup logs are in the `logs` folder there.

## The library

Setup copies everything OpenNighthawk takes from your own files into one folder, `library` in the
install folder, and the game reads only these copies; your GOG or Steam installation is not read again.

- `library\dos`: the DOS game's own files (130 files, about 3 MB; GOG's DOSBox, installer and launcher
  files are left out), checked against the verified version as the installation was. Setup builds
  OpenNighthawk from this copy too.
- `library\mac-sounds`: the Mac version's recordings, when you gave your Mac copy.
- `library\mac-graphics`: three files of the Mac version (its program, art and worlds), when your Mac copy is release 2.1.
- `library\mt32-roms`: the MT-32 ROM files, when you gave them.
- `library\manual`: the game's manual, when your GOG or Steam folder has it, for the Manual tab of the game's menu.

At the end setup lists what the library holds and what a missing part costs: without the DOS game
nothing starts; without the Mac sounds the DOS sound plays and the Mac-only sounds are not heard;
without the Mac graphics files the setting *Mac graphics* changes nothing;
without the ROMs there is no Roland music unless a real MT-32 is connected; without the manual the
menu's Manual tab is empty. To add or replace a part
later, run `library.cmd` in the install folder: alone it shows the list; `library.cmd -MacSource PATH`
imports the Mac sounds and graphics files, `library.cmd -Mt32Roms FOLDER` copies the ROMs (and turns on Roland music
through Munt), `library.cmd -Game FOLDER` copies the game again, `library.cmd -Manual FILE.pdf` copies the manual. It updates `f117a.ini` to match
(paths relative to the install folder in a portable install). An update by setup moves an earlier
install's `mac-sounds` folder into the library and copies the ROMs its settings named. Uninstalling
removes the library with the install folder; your own copies are untouched.

## The build

It then shows one line per stage and a live progress line while compiling. When it
finishes it removes its build files (the downloaded tools and the compiler's
intermediate files, about 1.4 GB) and keeps a log in the install folder's `logs`
folder; send the newest log when reporting a problem. If setup stops early, the
message names the log, which is then in `%TEMP%\OpenNighthawk-setup`.

Your saved pilots are kept outside the install folder (`%APPDATA%\OpenNighthawk`)
and your settings in `f117a.ini` beside the game. Running setup again (for a new
version) finds the existing install, updates it in place and asks whether to keep
your settings; a build left by the first version of setup (in
`%LOCALAPPDATA%\OpenNighthawk\setup-work`) is replaced by an installed copy and its
settings are carried over. Setup never writes to your game installation. Generated
code and binaries are for your own machine and must not be shared.

**Uninstalling.** Use Windows Settings, Apps & features (OpenNighthawk), the Start
menu's "Uninstall OpenNighthawk", or double-click `uninstall.cmd` in the install folder
(`uninstall.ps1` is the script behind it; double-clicking a `.ps1` file opens it in
Notepad). It removes the install folder, its shortcuts and its Apps & features entry,
and asks before deleting your saved pilots; it removes only a folder setup marked as its
install and never touches the game installation. It closes File Explorer windows that
show the install folder; if Windows still reports the folder in use, close any other
window or program using it and run the uninstaller again.

**Windows SmartScreen and antivirus.** Setup downloads Zig, a build tool, and compiles
the game on your PC, so the program it produces is new to Windows and its reputation
checks. SmartScreen may warn the first time you run `setup.cmd` or the built game
("Windows protected your PC": choose More info, then Run anyway), and an antivirus may
scan the build for a while. Setup checks every download against a pinned checksum; if an
antivirus quarantines something, setup stops with a message rather than continuing.

## Options for scripted runs

`setup.cmd -AcceptLicences` asks nothing and takes the defaults. Further options:
`-Data FOLDER` (the game folder; if it does not hold a verified game, setup stops
rather than using another installation it finds), `-InstallDir FOLDER`,
`-NoDesktopShortcut`, `-StartMenu`, `-KeepBuildFiles`, `-Portable` (writes `portable.txt`: the install folder keeps
its pilots, flights, screenshots and logs; see [portable mode](options.md#portable-mode)), `-Mt32Roms FOLDER`,
`-MacSource PATH` (both copied into the library), `-Presentation original|enhanced|remastered`, `-RemasterView wide|4:3`,
`-DrawDistance original|near|far|maximum`, `-PlayStyle recommended|original`,
`-TerrainMasking realistic|original` (a new install gets realistic, or original with `-PlayStyle original`; kept settings that never
chose it are left alone, and the game asks once on its first start), `-Work FOLDER` (the temporary build workspace, default
`%LOCALAPPDATA%\OpenNighthawk\setup-work`). Scripted runs keep existing settings and
merge these choices in. `uninstall.ps1 -Yes [-RemoveSaves]` uninstalls without asking.

A failed checksum must be investigated; do not bypass it. After fixing the cause, run
setup again: it cleans its own incomplete work and starts over. Unrecognized folders,
game installs and junctions are never cleaned. If Zig cannot be used, install
Microsoft's Visual Studio Build Tools with Desktop development with C++ and a Windows
SDK, then run `setup.cmd -Compiler VisualStudio`.
