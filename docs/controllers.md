# Joysticks, HOTAS, pedals and gamepads

The original game reads one two-axis, two-button joystick on the PC game port. Everything else (throttle, landing
gear, flaps, brakes, weapons, views) is a key. OpenNighthawk keeps that: whatever you connect is turned into the port's
stick and fire buttons, or into the game's own key presses. The game's logic is unchanged, and recordings and replays
work as before.

Any number of devices can be connected at once (a stick, a separate throttle, pedals, a button box), and they can be
plugged in or removed while the game runs. Bindings name each device, so they stay correct when Windows reorders your
devices.

## Quick start

1. Connect your devices before starting the game.
2. Leave **Joystick** at *auto* (Ctrl+Alt+S, then Controls). With a controller connected, the game is told there is
   a joystick, and SETUP's calibration is done for you. With a sound driver chosen (not *Ask*), you no longer see
   SETUP at startup.
3. On the Controls page, choose each row you want and move or press the control:
   *Stick left/right*, *Stick fwd/back*, *Throttle lever*, *Fire 1 (cannon)*, *Fire 2 (weapon)*, *Gear switch*,
   *Flaps switch*, *Brakes / toe brake*, *Control as a key...*. Each binding is used and saved at once. Esc cancels a row
   that is waiting.

With a plain gamepad you need none of step 3: the left stick and the pad's fire buttons work as before.

## Looking around

On a gamepad the right stick looks: push it ahead, back, left or right for the game's views ahead (Shift /), rear
(Shift >), left (Shift <) and right (Shift M). Pressing the right stick (R3) gives the compact cockpit (C). These are
ordinary bindings: change or remove them on the Keys tab (Ctrl+Alt+K, page 5), or bind other controls as well.

**Look** (Settings, Controls) says how a control on a look behaves:

- *hold* (the default): the look lasts while the control is held. Letting go goes back to the cockpit (F1), but only
  if the game still shows the view that control chose: a view picked since with a key is left alone.
- *latch*: the look stays until another view is picked, as the keys do.

The keyboard keys are unchanged. Each look is a key press the game receives as if typed, so recordings and replays
play back the same, and the game's logic is untouched.

## From the couch (a gamepad only)

- **SETUP's questions** (Sound driver *Ask*): A answers yes and B no at "Do you have a joystick?"; then the D-pad
  picks the sound driver: left 1 (PC speaker), down 2 (AdLib), right 3 (Roland). A hint at the top of the picture
  says so while SETUP waits. The answers are typed keys, recorded like the keyboard's. After a yes, SETUP's
  calibration uses the stick and the fire buttons as always.
- **The menu:** Back opens it (and closes it again). LB and RB switch between its tabs, Settings, Keys and Manual. The D-pad
  moves and changes values, A selects, B goes back a page and then closes the menu. A row waiting for a control, and typing a folder name, still take the
  control or the keyboard. If you bind Back yourself (a controller key or a fire button), it is left to you.
- **The manual:** *Game manual...* on the menu's main page. The D-pad moves over the page and turns it, LT and RT turn
  pages, Y and X make it larger and smaller, A opens the table of contents and B goes back. On a page where the manual
  differs from the game, R3 opens and closes a [note](manual-errata.md) about it.
- **Starting again:** *Restart the game*, under Save on the main page, starts it from the beginning, with the intro. Press A twice.
- **Quitting:** *Quit OpenNighthawk*, near the end of the menu's main page, quits at once, as Ctrl+Alt+F12 does.
- **Steam Big Picture and Steam Deck** start the game in full screen unless `fullscreen` is set in `f117a.ini`
  (or on the command line).

## What each control does

| Control | How it works |
|---|---|
| Stick | Any axis of any device. The game only reads two axes. |
| Fire 1, Fire 2 | Any button, hat direction or axis (a trigger). Fire 1 is the cannon, Fire 2 the selected weapon. |
| Throttle lever | The game's throttle only takes key steps: 0, 5, 10, 20 and so on up to 100. When you move the lever, the game's `=`, `-`, `+` (full) and `_` (idle) keys are pressed until the game's throttle matches the nearest step. If the game's throttle stops following (damage can cap it), the presses stop after three that change nothing, or when they would overshoot and turn back. The ends always give idle and full. The keyboard keys keep working: nothing is pressed until the lever moves again. |
| Gear, flaps, brakes | A switch or held button means on (gear down, flaps out, brakes on). When it changes, the game's `6`, `9` or `0` key is pressed until the game agrees. The game ignores the gear key on the ground, so after 10 seconds it stops trying. A new flight takes your switches as they are and presses nothing. |
| Toe brakes | Bind a pedal's toe-brake axis to *Brakes*: pressed past half way is brakes on, released below a quarter is off. Bind each pedal if you like. |
| Control as a key | Any button, hat direction or axis (past half way) acts as any keyboard key, held for as long as the control is. |
| Rudder | The game has no rudder: its aircraft turns with roll. Twist and rudder axes can be bound as keys or left alone. |

**Arrow keys fly** (yes by default): with a joystick on, the game ignores its arrow keys. This makes them move the
stick as well, so you can still fly from the keyboard.

**Clear joystick bindings** removes everything above. Gamepad settings and controller keys stay.

On the **Keys** tab (Ctrl+Alt+K), while a row waits for a key you can also press any joystick or gamepad control. It
is bound to that row's key, beside any already bound: press Enter again and another control to give a row several
controls. The row lists them all. The four look rows take controls only (their keys need Shift). Backspace on the
row removes its controller bindings too.

## In f117a.ini

The menu writes these. You can also edit them by hand:

```ini
joystick = auto              ; auto, yes or no: SETUP's joystick question
key-stick = yes              ; the arrow keys also move the stick
joy-stick-x = Saitek X52 Flight Control System/a0
joy-stick-y = Saitek X52 Flight Control System/a1
joy-throttle = Saitek X52 Flight Control System/-a2
joy-fire1 = Saitek X52 Flight Control System/b0
joy-fire2 = Saitek X52 Flight Control System/b1
joy-switches = Saitek X52 Flight Control System/b5:gear | Saitek X52 Flight Control System/b6:flaps | Saitek Pro Flight Rudder Pedals/a1+:brakes
joy-keys = Saitek X52 Flight Control System/h0u:F1 | Saitek X52 Flight Control System/h0d:F2 | ga2-:Shift+, | g8:C
look = hold                  ; hold or latch: how a control on a look behaves
```

A control is written `[DEVICE[#N]/]CONTROL`. `DEVICE` is the name the device reports; `#2` is the second
connected device with the same name. Without a device, the first connected device is meant. `CONTROL` is one of:

- `aN`: axis N. `-aN` is the same axis reversed (for a throttle whose forward reads negative).
- `aN+`, `aN-`: axis N past half way in that direction, as a button.
- `bN`: button N.
- `hNu`, `hNd`, `hNl`, `hNr`: hat N up, down, left or right.
- `gN`, `gaN+`, `gaN-`: on a gamepad, button N, or axis N past half way, in SDL's gamepad numbering, the same on every
  gamepad (`g8` R3; `ga2` the right stick across, + right; `ga3` the right stick down, + down). Without a device they
  mean the first gamepad connected.

A key is its SDL name (`F1`, `Space`, `G`); `Shift+` before it holds Shift with it (`Shift+M`). Without a `joy-keys`
line the defaults are `ga3-:Shift+/ | ga3+:Shift+. | ga2-:Shift+, | ga2+:Shift+M | g8:C`. A `joy-keys` list saved before
these defaults existed gets them added once, for controls it does not already bind; after that (`joy-keys-version = 2`,
written with the list) the list is kept exactly as saved.

Each of these can also be given on the command line: `--joystick`, `--key-stick`, `--look`, `--joy-stick-x`,
`--joy-stick-y`, `--joy-throttle`, `--joy-fire1`, `--joy-fire2`, `--joy-keys` and `--joy-switches`.

The older gamepad settings still apply to a gamepad: `pad-deadzone`, `pad-invert-x`, `pad-invert-y`, `pad-fire1`,
`pad-fire2` and `pad-keys`. The dead zone and inversion apply to whichever axes drive the stick.

## Calibration

The original asks you to centre the stick, move it to a corner and press the buttons. The app does this for you when
it answers SETUP's joystick question. It sends the port the centre and both extremes, so the game learns the full range
on both axes. Your device's real range is mapped onto that, so nothing needs calibrating by hand. If SETUP is still
running 5 seconds after it starts, it is shown, so a problem is never hidden.

With **Sound driver** set to *Ask*, SETUP is shown and you answer it yourself, as in 1991.

## For testers

Things only real hardware can show:

- A throttle whose forward reads negative needs `-aN`. The Controls page works this out when you push the lever
  forward from idle.
- Devices with more than 16 axes, 64 buttons or 4 hats: the Controls page cannot capture the extra controls.
  You can still type them into `f117a.ini`.
- Two devices with the same name: check that `#2` stays with the right one after unplugging and replugging.
- Switches that send a short press instead of holding (some throttles' toggles): bind them with
  *Control as a key...* to the game key (`6`, `9` or `0`) instead of as a switch.

To see what the throttle and switches are doing, start the game with the environment variable `F117_HOTAS_LOG=1`.
Every lever level, switch change and key pressed is printed to the console.

Developers can test without hardware. `F117_VJOY="Stick:4:8:1;Pedals:3:0:0"` attaches virtual devices (name, axes,
buttons, hats), and `F117_VJOY_SCRIPT="clock:device:kind:index:value,..."` moves them at given machine clocks (time spent paused in the menu counts as clocks too). Kind
`a` is an axis, `b` a button, `h` a hat, `c` disconnects (0) or reconnects (1) the device, and `k` presses or releases a
key by SDL scancode, as the keyboard would. `F117_JOY_IN_REPLAY=1` lets the controls work during a replay.
