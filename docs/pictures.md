# The three looks: Original, Enhanced and Remastered

Choose in setup, or later in the menu (the `` ` `` key): *Presentation* on the Display page. The choice changes only the
picture. The game's own logic is the same under all three.

| | Original | Enhanced | Remastered |
|---|---|---|---|
| What it is | the picture the 1991 game drew, 320 x 200, pixel for pixel | the same picture, redrawn finer (up to 4K) | the 3-D world redrawn by this project's own renderer |
| Movement | a new picture when the game draws one (about fifteen a second) | pictures in between, at your display's refresh rate | the same, and smoother: gear, weapon doors, smoke, explosions and dusk move in every picture |
| Shape | 4:3 | 4:3 | fills a wide window, or 4:3 if you prefer |
| Scenery | as far as the original draws it | as far as the original draws it | up to the whole map (*Draw distance*) |
| The original's drawing faults | kept | kept (jittering roads and coasts, objects drawn in the wrong order) | corrected |
| Night, dusk and dawn | the Macintosh version's darker colours; *Mac night colours* off gives the DOS game's | the same | the same |
| *Mac graphics* (off by default, [needs your own Macintosh copy](mac-graphics.md)) | the Macintosh's complete picture, 640 x 480 | the same, smooth in motion, with the smooth sky | the Macintosh's cockpit and head-up display over our own 3-D world |
| Status | the verified picture | experimental | experimental |

The cockpit artwork, HUD text and maps keep the original's look in all three.

**If something looks wrong** in Enhanced or Remastered (objects appearing at the edge of the view, wrong depth), please
[report it](https://github.com/TideGear/OpenNighthawk/issues); Tab takes a screenshot.

## Getting the best picture

- **On a 4K display** choose Remastered, set the display to 3840 x 2160 in Windows, and start in full screen (setup asks).
  *Picture detail* `auto` fits the display.
- **Speed.** Remastered draws on the graphics card when it supports Direct3D 12, and on the processor otherwise, which is
  slower. On the author's PC (Ryzen 9 7950X, RTX 3060) it holds 60 pictures a second at 4K in all eight test flights. If your PC does not
  keep up, lower *Draw distance* (World detail) first.
- **On an NVIDIA card**, set *Power management mode* to *Prefer maximum performance* for `f117a.exe` (NVIDIA App: Graphics,
  Program Settings; or NVIDIA Control Panel: Manage 3D settings). On *Normal* the card slows its memory now and then
  because the game needs less than half of it, and a picture can arrive late: one or two brief hitches in a three-minute flight on the
  author's PC, none with the setting.
- **Above 60 Hz.** *High-refresh mode* (Display page; off, auto or on; experimental) lets the PC prepare two pictures at once. Auto turns
  it on for Remastered above 65 Hz or with VSync off. It does not change the display's refresh rate, and it does not
  promise 120 pictures a second.
- **After a flight loads** with a long draw distance in widescreen, the mission's loading picture stays up until the distant scenery is ready.

## CRT looks

*Picture filters* in the menu has a built-in CRT look (scanlines, phosphor mask, glow, curved glass) and can load RetroArch's
shader presets (`.slangp`, for example CRT-Royale), with a slider for every value a preset offers. They work with all three looks. The
presets are not included: point the menu at RetroArch's shaders folder, or at libretro's *slang-shaders*.

## Finer control

The settings behind these choices are explained in the [settings guide](settings.md), and every command-line option in
the [options reference](options.md#picture). Three modes sit below the presentations:

- `--present replay --present-scale N` is the *sharp mode*: the original's own drawing commands redrawn N times finer, with no
  pictures in between. It is verified. Scale 9 fills a 4K screen's 2160 lines at 4:3.
- `--present rerun` is what Enhanced uses: pictures in between, one step of the game behind, drawn by the original's own
  drawing code on a throwaway copy of the machine.
- `--present interp` is an older experiment, replaced by `rerun`.

`F117_GPU_COMPOSE=0` and `F117_GPU_PRESENT=0` in the environment turn the graphics-card path of Remastered off, and
`F117_DUSK_FADE=0` keeps the original's steps at dusk and dawn. How it all works, and the measurements:
[presentation.md](presentation.md), [gpu-compositor.md](gpu-compositor.md) and [remastered-design.md](remastered-design.md).
