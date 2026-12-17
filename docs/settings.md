# In-game settings

Open the menu with the tilde key (or a gamepad's Back button). Use Up/Down to choose a row, Left/Right
to change a value, and Enter to open a page or choose an action. Escape goes
back one page. On a gamepad the D-pad moves, A is Enter and B is Escape. Quit OpenNighthawk, near the end of the main
page, quits the game (edits not saved are dropped). A description below the list explains the selected setting.
Blue values differ from their defaults; a star marks a pending restart change.

**High-refresh mode (120+ Hz)** is experimental. Set `high-refresh = off|auto|on`
in the INI, use `--high-refresh off|auto|on`, or change it in Video and restart.
Off is the default. Auto enables it for Remastered GPU rendering above 65 Hz
or with VSync off, including a 60 Hz display with VSync disabled. On forces
it for Remastered GPU rendering. It allows two render copies in flight and
shares distant geometry on compatible GPUs. It does not set the display
refresh rate or guarantee 120 fps.
Valid launch values outside the presets remain visible and are preserved until
you deliberately choose a preset or reset defaults.

Audio Settings groups the DOS sound driver, music/effects sources, Roland
output, speaker speech, AdLib speech and AdLib emulation. AdLib speech (R103) plays the AdLib driver's digitised speech as a Sound Blaster DAC would (`dac`, the default) or by the original, much quieter OPL method (`opl`; `--adlib-speech`). Music from and Effects from choose which version's sound plays: the best available (default), the Macintosh recordings the setup wizard imported from your own Mac copy, or the DOS drivers (`--music-source`, `--sound-source`). With effects from the Mac, Mac-only sounds (off by default, the owner's choice of 16 Dec, `mac-only-sounds`) plays the Mac's recordings at the moments where DOS is silent: the hangar door as each flight opens (324), countermeasures empty (307), the pause opening and closing (325), and the Transfer Request's approval (325, the Mac's APPROVED stamp, where DOS signs). Mac engine (off by default, the owner's choice of 16 Dec, `mac-engine`) plays the Mac's engine, its start (311), a steady loop (500) and its stop (312), in place of the DOS engine; the Mac's loop keeps one pitch, where the DOS engine follows the airspeed. Both apply at once; with Mac engine turned off in flight the DOS engine returns at its next start (after a pause, for one).

Music volume, Effects volume and Speech volume change immediately. Each ranges from
0 (mute) to 100 (original level, the default). Muting leaves playback running.
Use Save to keep your choices in f117a.ini. The keys are `music-volume`,
`effects-volume` and `speech-volume`.

Mac recordings, Roland, AdLib and PC speaker set the volume of each source in
the same way, from 0 to 200 (`mac-volume`, `roland-volume`, `adlib-volume`,
`speaker-volume`). 100, the default, balances them ([measurements](r103-audio.md#balance-between-the-sources)).
Above 100 loud passages can distort; to make everything louder, raise Master volume.
A Roland on a Windows MIDI port can only be turned down here.

The same names with a leading `--` work
on the command line. Roland uses MIDI expression, so the response depends on
the synthesizer and existing reverb can decay after a change.

Advanced Settings contains machine timing, the instruction budget, simulation
steps per second and the CPU engine. These can affect game behavior.

Controls holds Joystick (SETUP's joystick answer: auto says yes when a controller
is connected), Arrow keys fly, the gamepad's dead zone, fire buttons and
inversion, and the press-to-bind rows: stick left/right and forward/back, the
throttle lever, Fire 1 and 2, the gear, flaps and brake switches, Control as a
key, and Clear joystick bindings. A row waits for you to move or press the
control (Esc cancels); the binding is used and saved at once, as key remaps are.
See [controllers.md](controllers.md).

Save writes option changes. Fullscreen applies immediately; restart-only
changes offer a restart. The restart keeps unrelated launch arguments and uses
the newly saved choices in place of conflicting arguments. An active explicit
sound-driver selection is preserved so SETUP receives its normal joystick and
sound answers. Selecting Sound Driver **Ask** deliberately shows those questions.

Reset All Settings to Default selects the menu defaults and clears custom
keyboard/controller/joystick mappings and custom fix choices when you Save. Close
without saving cancels that pending reset. Game, MT-32 ROM and Mac recording
folders are kept. The default sound driver is **Ask**, so a factory reset can
bring SETUP's questions back. Original pilot/mission options remain the game's
own settings.

The Keys tab (Tab switches to it from Settings, or Ctrl+Alt+K) is also the key
remapper, so you can see what a key does while you change it. Up/Down moves
through the rows that can be remapped (every single-key control of the first
four pages); Enter then waits for the new key, and Escape cancels. The
assignment is a swap: the key you press sends the row's game key and the old
game key sends what the pressed key sent, so no two keys do the same thing.
Backspace restores the row's default. A row whose binding is not the default
shows the new key in blue. Host shortcuts continue using physical keys. Changes
take effect and save immediately. Settings no longer has Remap a Key or Clear Key
Remaps; Reset All Settings to Default still clears the remaps. Controller buttons are assigned there too: press a button instead of a key while a
row waits, and Backspace on a row also clears its buttons (shown as "+ pad N"). The first gamepad's buttons are
stored as controller keys (`pad-keys`); a button, hat or axis of any other device is stored as a joystick key
(`joy-keys`), and Backspace clears those too.
Settings no longer lists the controller-button rows. Fix-picker selections are saved as a custom
set and take effect after restart.

Folders accepts typed or pasted paths: the game folder, the MT-32 ROM folder,
the Mac recordings, the save folder (pilots, settings history and recorded
flights) and the screenshots folder (Tab saves PNG pictures there; empty means
Pictures\OpenNighthawk). Enter keeps an edit, Escape undoes it,
and Backspace clears a folder choice. Save writes folder changes; they apply
after restart. Choose Fixes
wraps complete descriptions and scrolls by their actual rendered height.

Developer verification is documented in [host-acceptance.md](host-acceptance.md).

Subtitles and messages (Video, applied at once): Radio subtitles turns the radio-call text on. Subtitle size: Auto (default) draws a
line large when it fits the picture and wraps longer lines at the smaller size; Normal always uses the smaller size. Subtitle position:
Bottom (default) or Top. Short messages, such as the screenshot note, use the other edge so the two never overlap. Screenshot message
(default Yes) shows the "Saved ..." note after a screenshot; No keeps the picture clear and still saves the file. Text wraps onto up to
three lines and is never cut off at the picture's edge.

Model detail (Remastered only, applied at once): Full (default) draws every building and object in its most detailed version at any distance. The game picks a model's version by distance, and a building's lights exist only in the finer versions, so with Original (the game's own choice) the lights of distant buildings appear suddenly as you fly closer. Full costs about 1 ms a frame at 3840 x 2160 on the GPU path.

Remastered view (Remastered only, applied at once): Wide (default) fills a wide window with a wider view of the world, the game's own picture
(HUD, cockpit) staying at its size in the middle. 4:3 keeps the original's framing: the same Remastered redraw, without the original's road and
coastline jitter, at 4:3 with black bars at the sides of a wide window. In a 4:3 window both settings give the same picture.

Remastered draws the 3-D world at the window's own size, whatever its shape: 3840 x 2160, 3440 x 1440, 2560 x 1600, 1920 x 1080 (R107), with
the GPU renderer or without it. The cockpit, HUD and text are the game's own picture, redrawn at Picture detail and stretched, because the game's
pixels are 1.2 times as tall as wide. When Picture detail is set to a step that does not fit the window, it draws 240 lines for each step. Until
16 December 2026 this was an option, 3-D resolution (`remaster-resolution`), with a stretched picture of 200 lines a step the default (3840 x 1800
on a 4K screen); a settings file that still has the line keeps working.

Terrain dots (Remastered only, applied at once) sets how far the small dark dots that add detail to plain ground are drawn: Original keeps the game's own reach
(default), Near, Far and Maximum draw them as far as the Draw distance setting reaches. Lit points (lights) always follow Draw distance.

Far object order (Remastered only, applied at once): Exact (default) sorts far scenery with the order every picture comparison was made against; Fast uses a cheaper sort
(about 0.8 ms less work per frame at Maximum) that lets objects tied on distance swap places, which changes a few edge pixels in some frames.

Draw distance (Remastered only, applied at once) sets how far scenery is drawn: Maximum draws every ring out to the limit of the game's own arithmetic, Far
and Near shorten the reach of the smallest objects, and Original keeps the game's short reach. Farther costs picture rate; see
[scenery-distance.md](scenery-distance.md).
