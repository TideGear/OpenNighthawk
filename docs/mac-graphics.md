# The Macintosh graphics

`--mac-graphics yes` (*Mac graphics* on the Display page; off by default) flies with the Macintosh version's cockpit, instruments,
head-up display and outside views. Only the flight changes: the briefing, the hangar and every other screen stay the DOS game's,
and so does the game itself. The Macintosh's night colours are a separate setting that needs no files
([the Macintosh night colours](presentation.md#the-macintosh-night-colours)). Built for R144, 29 December 2026.

## The player's own Macintosh copy

The pictures are drawn by the Macintosh program itself, so three files of the release 2.1 are needed: its program (the file is called
`F117a Stealth Fighter 2.0`), `F117a Art` and `F117a Worlds`. Nothing of them is in this project or in a release. Setup takes them
from the Macintosh copy it is given (`-MacSource`, or later `library.cmd -MacSource PATH`), recognises them by size and SHA-256
whatever they are called ([`tools/mac_graphics.py`](../tools/mac_graphics.py)), and puts their resource forks in
`library\mac-graphics`. The setting `mac-graphics-files` names that folder.

The program of the 2.3.2 update will not do: its routines lie at other addresses. Without the right files the game shows the DOS
graphics, says so on the screen when it starts, and the setting's help says how to add them.

## How it works

The two releases were compiled from nearly the same source: the same variables, tables and routines, in another order and byte
order. So the state of our game can be put into the Macintosh program's variables, and its own code then draws the picture.

| Part | What it does |
|---|---|
| [`src/mac/m68k.c`](../src/mac/m68k.c) | a small 68020 interpreter. An instruction it does not have stops the run; it never guesses. The program's hottest loops (filling, copying, scaling) are recognised and run natively, with the same result |
| [`src/mac/mac_sane.c`](../src/mac/mac_sane.c) | the Macintosh's 80-bit arithmetic, in whole numbers, so that a pixel is the same on every PC |
| [`src/mac/mac_host.c`](../src/mac/mac_host.c) | memory, the loader and the few system calls the drawing code makes. A call it does not have stops the run |
| [`src/mac/mac_flight.c`](../src/mac/mac_flight.c) | copies what the drawing code reads from the game's data segment, in the Macintosh's order, and calls the program's routines as its own main loop does |
| [`src/host/maclook.c`](../src/host/maclook.c) | keeps the program on a thread of its own, asks for pictures and hands them to the presentations |

The game's memory is only read. The machine's state at the end of a flight is identical with the option on and off.
If the program ever stops, the DOS graphics return and a line on the console says why.

| Presentation | What it shows |
|---|---|
| Original | the Macintosh's complete picture, 640 x 480, once a game step |
| Enhanced | the same at every picture of the display, from the in-between states Enhanced makes, with the smooth sky |
| Remastered | our own 3-D world at full detail and width, seen with the Macintosh's lens, with its smoke, blasts, and the colours of its tracers, fires and exhausts, under the Macintosh's cockpit and head-up display |

## What looks different, and is the Macintosh's own

- The view is 1.111 times as tall for the same width; the horizon stands at row 108 of 480 in the cockpit views, in the middle elsewhere.
- Roads and runway markings are thinner, and the carrier's painted lines are grey instead of yellow (Original and Enhanced).
- The Macintosh keeps numbers 01h to 0Eh of its screen black. Some parts of buildings, wrecks and mountains that DOS paints grey or brown with
  them (06h, 07h, 08h) are black. DOS's flickering fire colour is another number there, and flickers red and orange.
- One wreck in Central Europe had white walls where DOS has black ones. That is corrected ([D199](bugs.md#d199-a-wreck-has-white-walls-in-the-macintosh-graphics), on by default).
- At 8 G, which every turn with the wings nearly upright reaches, the screen darkens to black within 1.3 seconds; below it the light is
  back in 0.7. A hit turns the whole screen red; ours is half see-through for half a second, without the flicker.
- Messages run through a strip under the head-up display.
- With the head-up display at its fullest setting the exact speed and altitude are not printed.
- The FLIR lamp is lit only on the camera page, and the closest map zoom shows twice the area.
- The quit question and the paused screen are drawn by the DOS game.

## Limits

- In a wide window the Macintosh's side and rear views end at the 4:3 edge, with the world beside them: there is no wider artwork.
- The map marker settings and the extended cockpit do not apply.
- With *Ignore 4:3 shape* on, Remastered keeps the DOS cockpit.
- The program draws 30 aircraft, missiles and other moving things at most, as many as the DOS game's own list holds.

## How it was checked

- **Instructions.** [`tools/mac_cpu_check.py`](../tools/mac_cpu_check.py) runs each of the program's 17,043 different instructions from
  random registers and memory in ours and in another emulator (Unicorn, from QEMU): 401,917 runs, none different. `movep` and `pack` are missing in ours and
  stand in data the scan takes for code. That emulator has mistakes of its own, listed there. `tests/test_mac_machine.c`
  needs no Macintosh file: 900 random instructions with that emulator's results, and the arithmetic against the PC's.
- **Pictures.** 2,814 saved states of 27 flights, with every view and display page and all nine theatres: the program stopped in none, and with its
  world left out every other pixel was the same as with it. The native loops give the same 5,628 pictures as the plain interpreter.
- **Remastered.** Staged smoke and blasts at two distances land within about a pixel of where the Macintosh's own picture has them,
  at the same size. With the option off its pictures are byte for byte what they were.

## Speed at 4K

Remastered at 3840x2160 with *Maximum* view distance on the owner's PC (Ryzen 9 7950X, 60 Hz display), 31 December 2026, full screen, PC idle, sound sent nowhere.
The build with all fixes to D218 and all smoothing. `long1` and `secret` run without those that change the recorded flight; the other six have all. Each pair is DOS graphics / Macintosh graphics; each flight from one second after its first picture.

| Flight | Seconds | Pictures a second | Late on the display | One picture's work in the middle, ms | At most, of 16.7 ms | Free-running average (29 December, hidden) |
|---|---|---|---|---|---|---|
| airair | 151 | 60.00 / 60.00 | 0 / 0 | 9.4 / 8.7 | 13.9 / 13.4 | 78 / 75 |
| busy | 149 | 60.00 / 60.00 | 0 / 0 | 11.6 / 11.1 | 13.6 / 12.7 | 85 / 80 |
| long2 | 79 | 60.00 / 60.00 | 0 / 0 | 10.7 / 10.0 | 12.0 / 11.4 | 108 / 103 |
| runway | 56 | 60.00 / 60.00 | 0 / 0 | 11.3 / 10.6 | 12.8 / 12.2 | 122 / 110 |
| late | 71 | 60.00 / not run | 0 | 11.6 | 13.0 | 115 / 109 |
| today | 132 | 60.00 / not run | 0 | 10.3 | 11.9 | 118 / 106 |
| long1 | 149 | 60.00 / not run | 0 | 12.6 | 14.0 | 122 / 119 |
| secret | 164 | 60.00 / not run | 0 | 11.5 | 14.4 | 120 / 116 |

No picture came late in 23 minutes. Nor in csig1001's own flight, timed the same day with the DOS graphics (its 108 seconds with every outside view and most of its TAC and MAP switching, 6,480 pictures):
60.00 a second, 9.3 ms in the middle, 13.5 at most. It flew with the fixes it was recorded with, because the later ones change the flight; the new smoothing was on.
The graphics card needs 3 to 5 ms of each 16.7. Once, in `runway` with the Macintosh graphics, the game handed a picture
over late (35 ms); the pictures waiting in line covered it. After the end of `airair` the display showed one black picture twice, before the next screen.

Running free, the Macintosh graphics cost 3 to 10%. A slower PC will drop below 60 in `airair` or `busy` first. Before
[the copy beside a late picture](gpu-compositor.md#copy-beside-a-late-picture) of 30 December `airair` held 59.98 with the DOS graphics and 59.16 with the
Macintosh's: 47 to 50 for 14 seconds.
