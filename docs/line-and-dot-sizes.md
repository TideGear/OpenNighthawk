# Lines and dots: which get smaller with distance

Audit for the owner, 1 January 2027 (R185). It covers every line and dot that stands for something in the world. The HUD, the cockpit, the map and the TAC are flat and are left out.

**Units.** A "game pixel" is one of the original's 320 x 200: about 11 screen pixels at 4K. Nothing is ever drawn thinner than one screen pixel. One map unit is 15.6 m.
The **Original** look draws every line and dot one game pixel wide at any distance. The table is **Remastered** with *Far light size* on Perspective, the default.

| What | Full size up to | Beyond that |
|---|---|---|
| Your gun rounds and the enemy's (R174) | 250 m; thicker when nearer, at most 8 game pixels | smaller |
| Distant aircraft, missiles and shells, drawn as dots | 4 km | smaller |
| Smoke puffs, the blast | sized by distance throughout | smaller |
| Scenery of detail level 1: lights, buildings, ships, radar dishes, runway signs | 4 km | smaller |
| Scenery of detail level 2: runway edges, town streets, roads, rivers, lit ships | 16 km | smaller |
| Scenery of detail level 3: long roads and rivers, mountain ridge lines | 64 km | smaller |
| **Lines on aircraft** (wing-tip rails, a cockpit frame, the F-117A's exhaust edge) | the whole distance at which the aircraft is a model | never smaller |
| **Lines of the pilot's parachute** | the whole distance at which it is a model, about 2 km | never smaller |
| **The parachute's far dot** | **128 km** | smaller; **wrong, see below** |
| Thin parts of moving models seen edge on (wheels, fins: R132) | filled up to one game pixel while the part is 2 game pixels long | thinner as the part gets shorter |
| The box round your own missile | a symbol, always 12 x 10 game pixels | never smaller |

So nothing in the scenery changes size inside its first 4, 16 or 64 km, and no line gets thicker close by except a gun round.

## What stands out

1. **The parachute's far dot is a fault of ours.** Its limit is written as 8,191 in map units; the scenery's 8,191 is in units 32 times smaller. At 24 km a distant jet's dot is about 2 screen pixels at 4K and the parachute's is 11.
   `wide_wreck` in `src/present/rerun.c` (256 instead of 8191). The same number stands in `far_air_project`, used only with *Far light size* on Original.
2. **Two lights at the same distance can differ in size** when their objects have different detail levels: at 16 km a level 1 light is a quarter of a level 2 light. The owner asked on 11 November for one rule, "same depth, same size".
   It was not done for levels 2 and 3, because the original draws those at full size that far.
3. **Lines on aircraft stay one game pixel thick**, so on a small, distant model they look heavy.

## How it was checked

- **The code:** `remaster_far_width` (`src/present/remaster_eval.h`) decides every line and light of a model; `remaster_round_width` the gun rounds; the overlays in `src/present/rerun.c` the rest. The graphics card and the processor use the same functions.
- **The models:** all 989 in the eleven files, at every detail level. All of the aircraft file's lines were looked at. No model uses the separate "dot" command: a light is a line from a point to itself.
  Six models of the aircraft file (37 to 42) are a single point each; what uses them was not found.
- **Real flights:** every line and light counted at Maximum distance in `runway`, `late`, `long2` (2.6 million). Full size ended at 4, 16 and 64 km for levels 1, 2 and 3, as the code says. No aircraft line, parachute or far missile appeared in them: those rows rest on the code alone.
