# What moves, and how (Remastered)

The game moves everything 15 times a second (4 to 60, by the machine speed chosen). Remastered shows pictures between two steps. This
page lists everything it draws in flight and how it moves in those pictures, so nothing is left to memory (owner, 30 December 2026, R162
in [owner-issues.md](owner-issues.md)). Original is untouched; Enhanced keeps the game's rounding.

- **Glides**: its exact place in every picture.
- **Steps**: changes only when the game does.
- **Hop**: how far a thing is from the straight line between the pictures before and after it, in pixels at 4K. "At the step" is the jump
  between the end of one step and the beginning of the next. Below about 0.5 nothing can be seen.

Measured with `F117_SCENE_MOTION_LOG` and `tools/scene_motion.py` (what each picture's copy really draws), `F117_COPY_DRAW_LOG` and
`tools/hud_motion.py` (the instruments), or on finished pictures. The recordings are private; the numbers are from 9 flights at 9 and 60
MIPS, 30 December 2026. Macintosh graphics use the same places.

## The world outside

| Thing | Cockpit views | Outside views | Checked by |
|---|---|---|---|
| Scenery: ground, roads, coast, buildings, lights, clouds | glides, hop 0.1, at most 0.6 | glides, 0.1, at most 0.3 | every corner drawn in 400 pictures of 9 flights |
| Horizon and sky | glides, 0.15, at most 0.6 | the same code | 48 finished 4K pictures of a steady roll, the edge moving 6 pixels a picture |
| Your jet and its shadow | not seen | glides, 0.1 or less; at the step 0.3 | the same log, views Shift+F1 to F6 |
| Other aircraft, their shadows | glides, 0.1 to 0.3 | glides, 0.1 to 0.3 | the same log; targets A-10, Yak-38, MiG-29 |
| Missiles, bombs, flares as models | glides, 0.1 to 0.2 | glides, 0.1 to 0.2 | views behind a bomb and behind a missile |
| Turning parts: gear, bay doors, radars, rotors | glide | glide | R113, R165; pictures |
| Distant aircraft and weapons as dots | glides, 0.1, at the step 0.5 | the same | 15,000 places; each dot against its model or box |
| Smoke trail, near and far, with its rise and its drift in the wind | glides, 0.15, at the step 0.6 | the same | 5,800 places; far smoke staged (no recording has any) |
| Smoke, change of size and picture | glides (blended) | the same | R113 |
| Blast | glides, 0.13; its picture is blended | the same | 58 places |
| Wreck's black dot | glides, 0.2, at the step 0.4 | the same | 178 places, staged (no recording has a far one) |
| Gun tracers | glide, 0.1; at the step 0.3, 3.8 at the 95% mark | the same | 251 places (before R170 2.0 and 12) |
| Blinking lights, burning wrecks' flicker | step | step | the game's design; owner, 17 December: "the blinking lights stay stepped" |
| A new model for a damaged or opened thing | steps | steps | the game's design |

## The HUD

| Thing | Moves | Checked by |
|---|---|---|
| Heading and altitude scales, pitch ladder | glide | `hud_motion.py` |
| Airspeed scale, stall and climb bars | glide | `hud_motion.py` |
| Flight path marker, gun sight | glide | shown pictures with the glide on and off |
| Boxes and hexagons round targets and weapons, with their names | glide, 0.13, at the step 0.5 | 9,400 places |
| Bomb's aiming mark, line and bracket | glide | 48 pictures of a free-fall bomb: the mark stays on its row (it went up and down by 11 rows of 960 in every step) |
| ILS needles | glide | `hud_motion.py`: 11 pixels a step before |
| Numbers and texts, outside views' text line | step | the game's design |
| Size of the detection ring, lock hexagon and beacon pulse | glides | the exact size logged for every picture (R170) |
| Posts beside the display, and the landing light on them | fixed places; the light changes with the game | read in the code (`D6DD`; until 30 December 21:40 this page said wrongly that they glide with the scenery) |
| Lock and missile cues that blink | step | the game's design |

## The displays and the panel

| Thing | Moves | Checked by |
|---|---|---|
| TAC: grid, contacts, weapons, decoys, radar arcs, target box | glide | shown pictures: 15 of 15 stood still before, none now |
| MAP: aircraft arrow, markers | glide | `hud_motion.py` |
| MAP: the land | stands while the arrow moves over it (the game's design), and slides to its new place in half a second when the arrow leaves the window; with Macintosh graphics it jumps there | 33 steps of slides in four flights, pictures (R170) |
| Right display: ground, target, scenery | glides, 0.2 (ground target), 0.15 (aircraft) | every model's place in 400 pictures |
| Right display: smoke and fire in the camera's picture | glide, 0.15 of an old pixel a picture | 1,200 places: in whole old pixels before R170 |
| Right display: texts, range, bearing | step | the game's design |
| Attitude ball | glides | `hud_motion.py` |
| Radar and heat bars (EGR, EAR, EMV), fuel, thrust, counters | step | the game's design |
| Warning lamps | on or off, fixed places | read in the code |
| The seeker's cross and square bracket | fixed places; while the seeker searches, their size glides through six and seven sizes | read in the code (`B27E`, `B33A`), logged for every picture |

## Changes of view

A change of view, of TAC and MAP, or of the target shows no half-drawn and no blank picture: 46 key presses, 1,130 pictures each, in six
ways of drawing (R166, R167). The view no longer stands still for two steps when the map is drawn again (R172).

## What still steps

Only what the game means to step: numbers and texts, lamps and blinking marks, a changed model, the bars of the panel, and with Macintosh graphics the map when it moves
to a new place. How fast all that goes is tied to time, not to the number of pictures ([D208 to D214](bugs.md#d208-smoke-explosions-and-flames-run-by-the-picture)).
