# Lines and dots: which get smaller with distance

Audit for the owner, 1 January 2027 (R185). It covers every line and dot that stands for something in the world. The HUD, the cockpit, the map and the TAC are flat and are left out.

**Units.** A "game pixel" is one of the original's 320 x 200: about 11 screen pixels at 4K. Nothing is ever drawn thinner than one screen pixel. One map unit is 15.6 m.
The **Original** look draws every line and dot one game pixel wide at any distance. The table is **Remastered** with *Far light size* on Perspective, the default.

| What | Full size up to | Beyond that |
|---|---|---|
| Your gun rounds and the enemy's (R174) | 250 m; thicker when nearer, at most 8 game pixels | smaller |
| Distant aircraft, missiles and shells, drawn as dots | 4 km | smaller |
| Smoke puffs, the blast | sized by distance throughout | smaller |
| Scenery of detail level 1: lights, masts and edges of buildings, the big ships, radar dishes, oil rigs, vehicles; also the single dot a far object becomes | 4 km | smaller |
| Scenery of detail level 2: runways with their lights, town streets and their lights, roads, rivers, long ships, hills' ridge lines | 16 km | smaller |
| Scenery of detail level 3: the same roads, rivers and ridge lines, seen from farther away | 64 km | smaller |
| **Navigation lights of aircraft**, yours too: red and green at the wing tips, white on the tail | as long as the aircraft is a model (others: 4 km) | never smaller |
| **Your drag chute**: six cords, and the cable to the jet | the same | never smaller |
| **Other lines on aircraft**: nose and refuelling probes, wing-tip rails, fin and cockpit frames of 12 models | the same | never smaller |
| **A shot-down pilot's parachute**: eight cords | as long as it is a model, about 2 km | never smaller |
| **The parachute's far dot** | **128 km** | smaller; **wrong, see below** |
| Thin parts of moving models seen edge on (wheels, fins: R132) | filled up to one game pixel while the part is 2 game pixels long | thinner as the part gets shorter |
| The box round your own missile | a symbol, always 12 x 10 game pixels | never smaller |

So nothing in the scenery changes size inside its first 4, 16 or 64 km, and no line gets thicker close by except a gun round.

## What stands out

1. **The parachute's far dot is a fault of ours.** Its limit is written as 8,191 in map units; the scenery's 8,191 is in units 32 times smaller. At 24 km a distant jet's dot is about 2 screen pixels at 4K and the parachute's is 11.
   `wide_wreck` in `src/present/rerun.c` (256 instead of 8191). The same number stands in `far_air_project`, used only with *Far light size* on Original.
2. **Two lights at the same distance can differ in size** when their objects have different detail levels: at 16 km a level 1 light is a quarter of a level 2 light. The owner asked on 11 November for one rule, "same depth, same size".
   It was not done for levels 2 and 3, because the original draws those at full size that far.
3. **Lights and lines on aircraft, and both parachutes' cords, stay one game pixel thick** while the aircraft itself gets smaller. At 190 m, the side view's distance, they look right. At 1.5 km a
   wing-tip light is as large as the wing tip and the drag chute's cable covers the middle of the jet (pictures of 1 January, drag chute out, from 60 m to 6 km). The original does the same with its one-pixel lines.

## How it was checked

- **The code:** `remaster_far_width` (`src/present/remaster_eval.h`) decides every line and light of a model; `remaster_round_width` the gun rounds; the overlays in `src/present/rerun.c` the rest. The graphics card and the processor use the same functions.
- **The models:** all 989 in the eleven files, at every detail level, behind a condition or not (lights on, parachute out). No model uses the separate "dot" command: a light is a line from a point to itself.
  **Corrected on 1 January, 17:40:** the first count read a line's colour as its first edge, so it missed every light on an aircraft and the drag chute's cords and named wrong parts. The owner's question about the drag chute showed it.
- **Models 36 to 42** are sparks, one point each: they appear only inside the cockpit's target camera (`C4BA`, `C5B2`), on a display and not in the world.
- **The game's own drawing routines:** outside the models it draws in the world only the gun rounds, the aircraft and weapon dots, and the smoke and blast pictures (`983F`, and the display pass from `9EFB`). Its other lines belong to the head-up display.
- **Real flights:** every line and light counted at Maximum distance in `runway`, `late`, `long2` (2.6 million). Full size ended at 4, 16 and 64 km for levels 1, 2 and 3, as the code says. No aircraft was close enough to show its lights, and no pilot's parachute or far missile appeared: those rows rest on the code, yours on the pictures too.
