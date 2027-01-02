# Options, keys and the settings file

Most of these are also in the game's own menu (the `` ` `` key), which is easier: see the [settings guide](settings.md).
An option is given on the command line (`f117a.exe --fullscreen`) or, without its dashes, in the
[settings file](#the-settings-file) (`fullscreen = yes`).

## Game and fixes

| Option | Meaning |
|---|---|
| `--data DIR` | the game's folder (found automatically for common GOG/Steam paths) |
| `--save DIR` | where the game's own saves go (default: `%APPDATA%\OpenNighthawk\save`); the install is never written |
| `--engine recomp\|interp` | recompiled code (default) or the reference interpreter only |
| `--era-pc 386DX-25\|386DX-33\|386DX-40\|486SX-25\|486DX-33\|Modern` | with `--fixes original`: the PC of the time whose speed the game's pace follows (default `486DX-33`); not used while D1REAL holds the pace |
| `--timing dosbox\|386` | the emulated PC's speed model: `dosbox` (default) is this machine's instruction model at `--ips`; `386` models a 1991 386DX/33 (original flight typically 5-9 fps with fixes off) |
| `--ips N` | emulated CPU speed under `dosbox` timing, instructions per second (60,000,000 in `f117a`; 9,000,000 in `f117run` and route checks, GOG DOSBox's `cycles=9000`). Default D1REAL separately targets fifteen simulation steps per second |
| `--sim-hz 8\|15` | the D1REAL simulation rate (below): 15 (default) or the earlier 8; `--sim-hz 8 --ips 20000000` is the previous play mode. Replays restore their recorded rate; logs without one use 8 |
| `--terrain-masking original\|realistic` | `realistic`: a mountain or hill between two sides hides them from each other: radars, pilots, SA-14 troops and missiles lose you behind it, and you cannot lock, guide a laser bomb or photograph a target behind one. `original`: everyone sees through the land. Setup asks, or the game does once on its first start; recordings store it ([how it works](terrain-masking.md)) |
| `--fixes original\|recommended` | the fix set as a single choice: `original` plays the shipped game with every fix off; `recommended` enables the 137 normal-play fixes (the default). Later `--fix ID` options make a custom set. The saves remember the set that last wrote them (a `.fixset` file beside the save folder), and the app warns once when a session switches between the original game and a fixed set on the same saves |
| `--fix ID`, `--list-fixes` | enable a fix; `all` enables the 137 normal-play fixes, `none` clears the set. Normal play starts with all 137 enabled; `--fix none --fix D5` selects only D5. `QUIZ` requires explicit selection. Old `D6`, `D8`, `D189` and `Q11` entries are ignored. Listing prints the current selection |
| `--config FILE`, `--no-config` | read settings from FILE instead of `f117a.ini` beside the executable; or read none |

## Sound

| Option | Meaning |
|---|---|
| `--roland munt\|port\|off` | where Roland music goes: Munt's MT-32 emulation (needs `--mt32-roms`), a MIDI port of the computer for a real MT-32 (Windows' own synthesizer is General MIDI: wrong instruments; `windows` means the same as `port`), or nowhere |
| `--mt32-roms DIR` | the folder holding your MT-32 control and PCM ROMs, recognised by content whatever they are called (see [MT-32 ROMs](mt32-roms.md)); on its own it means `--roland munt` |
| `--midi N` | send Roland MIDI to port N of the log's `MIDI ports:` list, instead of Windows' chosen device or, on Linux and macOS, the first port |
| `--mt32-control FILE --mt32-pcm FILE` | name the two ROM files instead of a folder |
| `--opl dbopl\|nuked` | GOG DOSBox's OPL2 synthesizer (default), or Nuked OPL3 in OPL2 mode; both output at 44,100 Hz |
| `--speaker realsound\|pwm` | smoothed digitised speaker speech (default), or the original PWM carrier |
| `--adlib-speech dac\|dac-levels\|opl` | the AdLib driver's speech at Sound Blaster DAC loudness from the recorded samples (default), from the driver's coarse levels as before (`dac-levels`), or by the original quiet OPL method |
| `--mac-volume N`, `--roland-volume N`, `--adlib-volume N`, `--speaker-volume N` | the volume of each sound source, 0-200; 100 (default) balances them |
| `--master-volume N`, `--music-volume N`, `--effects-volume N`, `--speech-volume N` | the overall level and the level of each kind of sound, 0-100 (default 100) |
| `--sound ask\|adlib\|roland\|speaker` | the sound driver SETUP is answered with; `ask` (default) shows SETUP's own questions |
| `--adlib-effects`, `--no-adlib-effects` | with Roland music, whether the AdLib effects driver plays the effects beside it |
| `--mac-sounds DIR` | use the Macintosh recordings (`NNN.wav`) in DIR where the Mac version has one |
| `--music-source`, `--sound-source default\|mac\|dos` | which version's music or effects play: the best available (default), the Macintosh recordings, or the DOS drivers |
| `--mac-only-sounds yes\|no` | with effects from the Mac recordings, the Mac's sounds where DOS is silent: the hangar door as a flight opens, countermeasures empty, the pause opening and closing, the transfer's approval (default `no`) |
| `--mac-engine yes\|no` | with effects from the Mac recordings, the Mac's recorded engine (start, running loop, stop) in place of the DOS engine, whose pitch follows the airspeed (default `no`) |
| `--mt32-seed N` | a fixed random seed for Munt, so the same input renders the same audio (needs `--mt32-control` and `--mt32-pcm`) |

## Picture

| Option | Meaning |
|---|---|
| `--scale N`, `--fullscreen`, `--no-aspect` | window size; fullscreen; square pixels instead of 4:3 |
| `--presentation original\|remastered` | the picture as a single choice: `original` is the exact 320x200 picture, sharp, at 4:3 (the default); `remastered` redraws the 3-D view natively with a wide view, far scenery and smooth motion between the game's steps ([Presentation](pictures.md)); it needs the Remastered renderer. |
| `--present scan\|replay\|interp\|rerun` | the picture in flight; see [Presentation](pictures.md) |
| `--present-scale N` | with `replay`, `interp` or `rerun`: the picture N times finer, 1-16 |
| `--present-line-width N` | fine HUD stroke width in output pixels, 0-20; 0 (default) scales with `--present-scale`, 1 is a thin stroke; text and artwork keep their original pixels |
| `--present-age interp\|extrapolate` | with `interp` or `rerun`: trail the original by one logic step and be exact at its frames (default), or predict beyond the latest frame (can overshoot a sudden change) |
| `--present-log FILE` | write one line per displayed frame (host time, game clock, picture ages and the work per frame in nanoseconds) for timing |
| `--draw-distance maximum\|far\|near\|original\|N` | Remastered: how far scenery is drawn; `original` keeps the game's short reach, `maximum` draws every ring to the limit of the game's arithmetic, N is in world units (default `original`). Farther costs picture rate |
| `--no-card-shorten yes\|no` | Remastered, while the graphics card cannot be used: `yes` draws the scenery no farther than `near`, `no` keeps the draw distance. Without it the game asks once, when the draw distance is greater |
| `--dot-distance original\|near\|far\|maximum` | Remastered: how far the small dark dots on plain ground are drawn (default `near`); lit points follow `--draw-distance` |
| `--model-detail full\|original` | Remastered: `full` (default) draws every model in its most detailed version at any distance, so buildings' lights no longer pop in; `original` chooses by distance as the game does |
| `--far-light-size original\|perspective` | Remastered: `original` draws far lights, lines and gun rounds one game pixel wide at any distance; `perspective` (default) shrinks them with distance, down to one screen pixel: an aircraft's lights and lines beyond 187 m, the scenery's lights beyond 2 km, its roads beyond 16 km ([all sizes](line-and-dot-sizes.md)), and draws every gun round, yours or the enemy's, at one real size: one game pixel thick at 250 m, thicker when nearer, thinner when farther, down to one screen pixel |
| `--map-marker-size N`, `--map-marker-angle N` | Remastered: your aircraft's triangle on the cockpit map: its length in per cent of the original's marker (25-400, default 100) and the angle at its nose in degrees (10-120, default 40) |
| `--map-marker triangle\|original` | Remastered: your aircraft on the cockpit map as a smooth triangle along your heading (the default) or the original's small arrow |
| `--map-marker-outline N` | Remastered: a dark outline round that triangle, in game pixels (0-4, default 0: none), so it stays visible on the white route line when the map is zoomed in; the triangle and outline are drawn over the route |
| `--map-marker-outline-colour RRGGBB` | Remastered: that outline's colour as hex (default `000000`, black); the nearest of the game's 256 colours is drawn, so it fades with the cockpit |
| `--remaster-view wide\|4:3` | Remastered: `wide` (default) fills a wide window with a wider view; `4:3` keeps the original's framing, with black bars in a wide window. Either way the picture is redrawn without the original's road and coastline jitter |
| `--extended-cockpit yes\|no` | Remastered in a wide window: `yes` (default) continues the cockpit's left, right and rear views to the edges of the picture; `no` keeps their original 4:3 artwork in the middle |
| `--mac-palette yes\|no` | in flight: `yes` (default) uses the Macintosh version's colours: darker at night, dusk and dawn, with lamps and lit windows as bright as in the DOS game, the same in full daylight; `no` keeps the DOS game's. [How it works](presentation.md#the-macintosh-night-colours) |
| `--mac-graphics yes\|no` | in flight: `yes` shows the Macintosh version's cockpit, instruments and head-up display, drawn by your own Macintosh copy of the game; `no` (default) keeps the DOS game's. [How it works](mac-graphics.md) |
| `--mac-graphics-files DIR` | the folder with the three files for `--mac-graphics` (`program.rsrc`, `art.rsrc`, `worlds.rsrc`), which setup takes from your Macintosh copy |
| `--pick-order exact\|fast` | Remastered: the order far objects are sorted in. `exact` (default) is the order every picture comparison was made against; `fast` is cheaper by about 0.8 ms a frame at Maximum and lets objects tied on distance swap places, changing a few edge pixels in some frames |
| `--crt`, `--crt-mask`, `--crt-glow` | a CRT look: dark scanlines, a coloured phosphor mask, and a soft glow around bright parts (settings menu: Picture filters) |
| `--crt-scanlines N`, `--crt-lines N`, `--crt-beam sharp\|soft\|bloom`, `--crt-mask-type aperture\|slot\|shadow`, `--crt-brightness N`, `--crt-curve off\|subtle\|medium` | the CRT look in detail: depth of the dark lines (0, 25, 50, 75 or 100%; default 50), their number (200, 240, 400 or 480; default 200), the beam (`soft`), the mask's shape (`aperture`), brightness (100, 115, 130 or 145%; default 115) and the glass curve (`off`) |
| `--vsync yes\|no`, `--low-latency yes\|no`, `--high-refresh off\|auto\|on` | pictures in step with the display (default `yes`); start the next picture's copy earlier, for more processor time (default `no`); the [high-refresh mode](pictures.md) (default `off`) |
| `--screen-shake yes\|no` | Remastered: the jolt of the picture when your aircraft is hit, as in the original (default `yes`) |
| `--shader PRESET.slangp`, `--shader-params "name=value;..."` | a RetroArch shader preset in place of the built-in CRT look, and its changed parameters (settings menu: Picture filters, RetroArch shader; it writes both) |
| `--shader-lines N`, `--shader-pictures all\|original` | the preset on Remastered: its detailed picture is first reduced to N lines so a CRT preset's scanlines show (default 400; 240 is a softer TV look, 0 the full picture); `original` keeps the preset to the Original picture |

## Recording, replay, controls and accessibility

| Option | Meaning |
|---|---|
| `--record FILE`, `--no-record`, `--replay FILE` | record this session's input to FILE, or record nothing; play a recorded input log back |
| `--watch latest\|SESSION`, `--seek SECONDS`, `--replay-fixes log\|cli` | play a recorded session again (from the sessions folder beside the save folder), starting this many seconds in; a recording plays with the fixes it was flown with (`log`), or with this command line's (`cli`) |
| `--remap A:B` | swap two keys, in SDL key names (`Q:W`, `Left Shift`, `F5`, `Keypad 4`); repeatable. The Keys tab in the settings menu does the same |
| `--pad-deadzone N`, `--pad-fire1 N`, `--pad-fire2 N`, `--pad-invert-x`, `--pad-invert-y`, `--pad-keys B:KEY,...` | controller options: the stick dead zone (0 to 50), the fire buttons, axis inversion, and extra buttons sent as keys (for example `2:G,3:Left Shift`) |
| `--joystick auto\|yes\|no`, `--key-stick yes\|no`, `--look hold\|latch`, `--joy-stick-x`, `--joy-stick-y`, `--joy-throttle`, `--joy-fire1`, `--joy-fire2` CONTROL, `--joy-keys`, `--joy-switches` LIST | joysticks, HOTAS and pedals: SETUP's joystick answer, the arrow keys on the stick, and which control of which device does what ([controllers.md](controllers.md)) |
| `--colourblind off\|protanopia\|deuteranopia\|tritanopia` | a colour-vision aid for the HUD colours |
| `--subtitles` | show radio calls as text so they can be read as well as heard |
| `--subtitle-size auto\|normal`, `--subtitle-position bottom\|top` | subtitle look: `auto` (default) is large when the line fits and wraps longer lines at the smaller size, `normal` always uses the smaller size; `bottom` (default) or `top` of the picture. Short messages such as the screenshot note use the other edge, so the two never overlap (settings menu: Text and messages, applied at once) |
| `--manual FILE` | the PDF the menu's Manual tab shows, when it is not the game's own `Manual.pdf` (see [the manual](settings.md#the-manual)) |
| `--screenshot-note yes\|no` | the brief on-screen message after a screenshot (default `yes`; settings menu: Text and messages) |

## Diagnostic options

Any option the app does not recognise (for example `--help`) prints a usage
summary. Diagnostic options not in the table: `--log FILE` (the machine log, ending with the final state hash),
`--exit-after CLOCKS` (stop at that instruction clock), `--time-us N` (the DOS clock's start, in microseconds),
`--coverage FILE` (record which instructions ran), `--audio-dump FILE` (the mixed audio) and `--audio-queue-log FILE` (the audio queue's fill).

## The pace of the game

The default D1REAL fix replaces the original adaptive simulation cadence with
fifteen simulation steps per real second, thirty during 2x time compression;
it is validated at the default 60,000,000 ips
([validation and 4K60 results](speed-sweep.md#fifteen-step-play-mode-validation); 40,000,000 ips
cannot keep up in compressed flight). See
[the timing option](bugs.md#d1real-real-time-simulation-cadence). The
separate `D1TTL`, `D1SLOT`, `D1PROX` and `D1ACCEL` fixes repair incoming
missile lifetime, slot reuse, proximity sampling and acceleration.

## Keys outside the game

These belong to OpenNighthawk and were chosen so as not to collide with the game's own keys, which the menu's Keys tab lists.

| Keys | Action |
|---|---|
| ` (tilde) | the menu: three tabs, Settings, Keys and Manual; pauses the game. Tab and Shift+Tab (gamepad: RB and LB) switch tabs, ` or Esc closes it |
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

## The settings file

Any option except `--config`, `--no-config` and `--list-fixes` can also be
kept in a settings file: copy `f117a.example.ini` (copied beside `f117a.exe`
by the build) to `f117a.ini` in the same folder and edit it - one option per
line without its dashes (`data = C:\GOG Games\F-117A`, `roland = munt`,
`mt32-roms = C:\ROMs`, `fullscreen = yes`, `presentation = remastered`,
`fixes = original`).
Fix entries apply in order: `fix = none` followed by `fix = D4, D5` selects
only those two; leaving fix settings out keeps all fixes enabled for normal play.
Relative paths are taken from the file's folder, and an option given on the
command line still wins (any Roland option there replaces all of the file's).
`--config FILE` reads another file; `--no-config` ignores it.

## Portable mode

Put an empty file named `portable.txt` beside `f117a.exe` (or answer yes to setup's *Portable install* question, `-Portable` when scripted) and the
pilots, recorded flights and watch copy go to `userdata\`, screenshots to `screenshots\` and logs to `logs\`, all in the
install folder, so it can be moved or copied with its data. Settings (`f117a.ini`) and the Mac recordings are always
there. The game files, Mac recordings and graphics files, and MT-32 ROMs that setup copied into the install's
[library](setup-user-guide.md#the-library) go along too.

## Logs

When the game is started from a shortcut, Explorer or RecompLauncher, what it prints (warnings, and the
fault and stack of a crash) goes to `logs\f117a-<date>-<time>.log` beside `f117a.exe`; the newest ten are kept.
Started from a console or with its output redirected, it prints there as before. Setup's own logs are separate.
The log names the sound device and the sound driver the game loaded, and adds a `[health]` line for any five seconds in
which the sound ran dry or the game fell behind real time (with how many pictures were late), plus a summary at exit:
attach it to a report about sound or speed.

Each log begins with the version of the game, the system, the processor and memory, the options in use, the displays, and the
graphics card and driver that draw the picture. These lines are written once, when the game starts, so they cost no speed. Your own
folder is written as `~`; only a crash report on Linux and macOS names the program's folder in full. There the log is written from
a terminal too, which then shows where it is.
