# In-game settings

See also: [the three looks](pictures.md), [every command-line option and the settings file](options.md),
[controllers](controllers.md).

Open the menu with the tilde key (or a gamepad's Back button). Use Up/Down to choose a row, Left/Right
to change a value, and Enter to open a page or choose an action. Escape goes
back one page. Tab and Shift+Tab switch between the menu's tabs, Settings, Keys and Manual; changes you have not saved are still
there when you come back to Settings. On a gamepad the D-pad moves, A is Enter, B is Escape, and LB and RB switch tabs. Restart the
game, under Save, starts it from the beginning, with the intro (choose it twice); Quit OpenNighthawk, near the end of the main page,
quits. Both drop changes that are not saved. A description below the list explains the selected setting.
Blue values differ from their defaults; a star marks a pending restart change.

**High-refresh mode (120+ Hz)** is experimental. Set `high-refresh = off|auto|on`
in the INI, use `--high-refresh off|auto|on`, or change it on the Display page and restart.
Off is the default. Auto enables it for Remastered GPU rendering above 65 Hz
or with VSync off, including a 60 Hz display with VSync disabled. On forces
it for Remastered GPU rendering. It allows two render copies in flight and
shares distant geometry on compatible GPUs. It does not set the display
refresh rate or guarantee 120 fps.
Valid launch values outside the presets remain visible and are preserved until
you deliberately choose a preset or reset defaults.

Audio Settings groups the DOS sound driver, music/effects sources, Roland
output, speaker speech, AdLib speech and AdLib emulation. AdLib speech (R103) plays the AdLib driver's digitised speech as a Sound Blaster DAC would, from the sample bytes the driver reads (`dac`, the default; R118), from the coarse levels the driver turns them into, which hiss (`dac-levels`, the default before 19 Dec), or by the original, much quieter OPL method (`opl`; `--adlib-speech`). Fix D107 (on with the other fixes) plays the DAC speech at the PC speaker driver's pitch. Music from and Effects from choose which version's sound plays: the best available (default), the Macintosh recordings the setup wizard imported from your own Mac copy, or the DOS drivers (`--music-source`, `--sound-source`). With effects from the Mac, Mac-only sounds (off by default, the owner's choice of 16 Dec, `mac-only-sounds`) plays the Mac's recordings at the moments where DOS is silent: the hangar door as each flight opens (324), countermeasures empty (307), the pause opening and closing (325), and the Transfer Request's approval (325, the Mac's APPROVED stamp, where DOS signs). Mac engine (off by default, the owner's choice of 16 Dec, `mac-engine`) plays the Mac's engine, its start (311), a steady loop (500) and its stop (312), in place of the DOS engine; the Mac's loop keeps one pitch, where the DOS engine follows the airspeed. Both apply at once; with Mac engine turned off in flight the DOS engine returns at its next start (after a pause, for one).

Music volume, Effects volume and Speech volume change immediately. Each ranges from
0 (mute) to 100 (original level, the default). Muting leaves playback running.
Use Save to keep your choices in f117a.ini. The keys are `music-volume`,
`effects-volume` and `speech-volume`.

Mac recordings, Roland, AdLib and PC speaker set the volume of each source in
the same way, from 0 to 200 (`mac-volume`, `roland-volume`, `adlib-volume`,
`speaker-volume`). 100, the default, balances them ([measurements](r103-audio.md#balance-between-the-sources)).
Above 100 loud passages can distort; to make everything louder, raise Master volume.
A Roland on a MIDI port can only be turned down here.

The same names with a leading `--` work
on the command line. Roland uses MIDI expression, so the response depends on
the synthesizer and existing reverb can decay after a change.

Terrain masking (main page, 24 Dec 2026; [how it works](terrain-masking.md)) decides whether mountains and hills block the view.
Realistic hides you from radars, pilots and missiles behind one, and them and your targets from you; Original lets everyone see
through the land, as the 1991 game does. It is the same in Original and Remastered, does not depend on Fixes, and is
applied after a restart. The key is `terrain-masking = original|realistic`. The setup wizard explains it and asks, with "on" as the
answer to a plain Enter; scripted setup takes `-TerrainMasking original`. A settings file without the key gets the same question
once, before the game starts, answered with the keyboard, the mouse or a gamepad; closing the window there asks again next time.
A replay, a test run and a run without a settings file never ask, and then it is off. Recordings store it.

PC of the era (main page, R115, 18 Dec 2026) sets the game's pace while no fix holds it: Fixes Original, or
Custom without D1REAL. The original paces its world by how fast the PC draws, so a modern machine plays it faster
than any PC of 1991 and changes combat. The choices are 386DX-25 (a typical 1991 buyer's), 386DX-33, 386DX-40,
486SX-25, 486DX-33 (the default, the best of its day) and Modern (the Advanced clock, 60 million). Each is a clock
of this machine tuned to 86Box's processor in the same low flight (4.15, 5.4, 5.8, 6.55 and 7.85 million;
[speed-sweep.md](speed-sweep.md#a-busier-scene-19-december-2026)).
With Recommended, or Custom with D1REAL, the row is greyed out and its help says why: the fixes keep real time on
any PC. A settings file from before 18 Dec without the key gets a one-time offer at launch (486DX-33 or keep modern
speed), saved either way; a hidden test run never asks. The setup wizard asks only "How do you want to play?"
(Recommended or Original) and saves 486DX-33; scripted setup takes `-PlayStyle original`.

Advanced Settings ("overrides, may break things") contains machine timing, the instruction budget, simulation
steps per second and the CPU engine. These can affect game behavior. A timing model other than dosbox, or a clock
other than 60 million, replaces PC of the era.

Controls holds Joystick (SETUP's joystick answer: auto says yes when a controller
is connected), Arrow keys fly, Look (hold: a control on a look, such as the
gamepad's right stick, looks while held, then back to the cockpit; latch: the
view stays, as with the keys), the gamepad's dead zone, fire buttons and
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
flights), the screenshots folder (Tab saves PNG pictures there; empty means
Pictures\OpenNighthawk) and the manual (a PDF file; empty means the game's own). Enter keeps an edit, Escape undoes it,
and Backspace clears a folder choice. Save writes folder changes; they apply
after restart. Choose Fixes
wraps complete descriptions and scrolls by their actual rendered height.

## The manual

The Manual tab (Tab from Keys, or *Game manual...* on the main page of the settings) shows the game's own PDF manual
inside the game. The game is paused while it is open, and the page is drawn again at every size, so it stays sharp.

| Keys | Mouse | Gamepad | What it does |
|---|---|---|---|
| Left, Right, Page Up, Page Down, Space | wheel | LT, RT, D-pad | the page before or after |
| Up, Down (and Left, Right on an enlarged page) | wheel, or drag the page | D-pad | move over the page |
| `+`, `-` | Ctrl and the wheel | Y, X | larger, smaller (up to 4 times) |
| Enter | click a line | A | the table of contents; Enter or a click goes to that chapter |
| a number, then Enter | | | go to that page of the file (the number printed on the page is 2 lower) |
| a letter, or Ctrl+F | | | search, see below |
| F1 | click `F1: note` | R3 | open or close the [errata note](manual-errata.md) on pages where the manual differs from the game |
| Home, End | | | first, last page |
| Esc | | B | back |

The page and size are kept until you quit.

**Searching.** Type a word. The manual turns to the first place from the page you are on and marks every place on the page,
the current one in orange.

- Enter or Down goes to the next place, Up or Shift+Enter to the one before (F3 and Shift+F3 work too, also after the search is closed). Backspace corrects, Esc ends the search.
- Several words are found when they stand in that order, also across a line end. Capitals, commas and apostrophes do not matter, and hyphens can be left out: `f117` finds *F-117*.
- `bomb` also finds *bombing*. A space at the end asks for the whole word. If no word begins with what you typed, words that contain it are shown (`raft` finds *aircraft*).
- Use Ctrl+F to start with a number. You can search for labels and many of the small numbers in diagrams. Some tiny print in pictures is hard to read.
- In the controls appendix, try the action with its key, such as `slot view shift f1`. Type `plus`, `minus`, `equals`, `slash`, `greater-than` or `less-than` for a key shown as a symbol.
- Only the `Manual.pdf` that GOG and Steam deliver (it is the same file) can be searched. Other PDFs can be read, not searched. There is no search on the gamepad.

Setup copies the manual from your GOG or Steam folder into `library\manual`. The game looks at the `manual` setting
(Folders, or `--manual FILE`), then for `Manual.pdf` or another PDF with "manual" in its name in the game folder, then in
the library. An install made before the manual was added gets it when you run setup again, or with
`library.cmd -Manual FILE.pdf`. Any other PDF works too.

Developer verification is documented in [host-acceptance.md](host-acceptance.md).

Subtitles and messages (Text and messages, applied at once): Radio subtitles turns the radio-call text on. Subtitle size: Auto (default) draws a
line large when it fits the picture and wraps longer lines at the smaller size; Normal always uses the smaller size. Subtitle position:
Bottom (default) or Top. Short messages, such as the screenshot note, use the other edge so the two never overlap. Screenshot message
(default Yes) shows the "Saved ..." note after a screenshot; No keeps the picture clear and still saves the file. Text wraps onto up to
three lines and is never cut off at the picture's edge.

Model detail (Remastered only, applied at once): Full (default) draws every building and object in its most detailed version at any distance. The game picks a model's version by distance, and a building's lights exist only in the finer versions, so with Original (the game's own choice) the lights of distant buildings appear suddenly as you fly closer. Full costs about 1 ms a frame at 3840 x 2160 on the GPU path.

Remastered view (Remastered only, applied at once): Wide (default) fills a wide window with a wider view of the world, the game's own picture
(HUD, cockpit) staying at its size in the middle. 4:3 keeps the original's framing: the same Remastered redraw, without the original's road and
coastline jitter, at 4:3 with black bars at the sides of a wide window. In a 4:3 window both settings give the same picture.
Extended cockpit (yes by default) continues the cockpit's left, right and rear views to the edges of a wide window; no keeps
their 4:3 artwork in the middle.

Remastered draws the 3-D world at the window's own size, whatever its shape: 3840 x 2160, 3440 x 1440, 2560 x 1600, 1920 x 1080 (R107), with
the GPU renderer or without it. The cockpit, HUD and text are the game's own picture, redrawn at Picture detail and stretched, because the game's
pixels are 1.2 times as tall as wide. When Picture detail is set to a step that does not fit the window, it draws 240 lines for each step. Until
16 December 2026 this was an option, 3-D resolution (`remaster-resolution`), with a stretched picture of 200 lines a step the default (3840 x 1800
on a 4K screen); a settings file that still has the line keeps working.

Terrain dots (Remastered only, applied at once) sets how far the small dark dots that add detail to plain ground are drawn: Original keeps the game's own reach,
Near (default), Far and Maximum draw them as far as the Draw distance setting reaches. Lit points (lights) always follow Draw distance.

Far object order (Remastered only, applied at once): Exact (default) sorts far scenery with the order every picture comparison was made against; Fast uses a cheaper sort
(about 0.8 ms less work per frame at Maximum) that lets objects tied on distance swap places, which changes a few edge pixels in some frames.

Draw distance (Remastered only, applied at once) sets how far scenery is drawn: Maximum draws every ring out to the limit of the game's own arithmetic, Far
and Near shorten the reach of the smallest objects, and Original (default) keeps the game's short reach. Farther costs picture rate; see
[scenery-distance.md](scenery-distance.md).

Without a usable graphics card the processor draws the picture, and the distance decides how long that takes. When Draw distance is Far or Maximum then, the game asks
once whether to shorten it to Near for as long as the card cannot be used (`no-card-shorten` in `f117a.ini`). `draw-distance` itself stays as it is, so your own
choice is back when the card works. A distance you choose in the menu without a card is kept.
