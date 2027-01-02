# Lines and dots: which get smaller with distance

For the owner, 1 January 2027 (R185). It covers every line and dot that stands for something in the world. The HUD, the cockpit, the map and the TAC are flat and are left out.

**Units.** A "game pixel" is one of the original's 320 x 200: about 11 screen pixels at 4K. Nothing is ever drawn thinner than one screen pixel.
The **Original** look draws every line and dot one game pixel wide at any distance; nothing here changes it. The tables are **Remastered** with *Far light size* on Perspective, the default.

**The rule.** One game pixel covers 1/256 of the distance: 0.73 m at 187 m, 16 m at 4 km. So a line that is one game pixel wide up to some distance and shrinks beyond it has a real size: what one
pixel covers there. Comparing those real sizes tells whether things fit together.

## Everything, with the size it stands for

| What | One game pixel up to | Real size beyond that | Before 1 January |
|---|---|---|---|
| Gun rounds, yours and the enemy's (R174) | 250 m (thicker when nearer, at most 8 pixels) | 1 m | the same |
| **Navigation lights of aircraft**, yours too | 187 m, the side view's camera | 0.7 m | never smaller |
| **Your drag chute**: six cords, and the cable to the jet | 62 m | 0.24 m | never smaller |
| **Lines on aircraft**: probes, wing-tip rails, fin and cockpit frames of 12 other models | 187 m | 0.7 m | never smaller |
| **A shot-down pilot's parachute**: eight cords | 62 m | 0.24 m | never smaller |
| **Thin parts of moving models seen edge on** (fins, wings from behind, wheels: R132) | 187 m | 0.7 m | never thinner than a game pixel |
| **The pilot's parachute as a far dot** | 2 km | 8 m, the canopy | full size to 128 km |
| Distant aircraft, missiles and shells as dots | 4 km | 16 m | the same |
| Smoke puffs, the blast | sized by distance throughout | their own | the same |
| **Lights of the scenery**: runways, towns, buildings, ships | 2 km | 8 m | 4, 16 or 64 km by detail level |
| **Lines of light** on buildings (R191): what shines through the cracks of hangar doors, lit tower edges, an open tent, a refinery's flame, a parked jet's exhausts | 2 km | 8 m | 4 km, 16 m |
| Small objects' lines: masts, edges of buildings, ships, radar dishes, rigs, vehicles | 4 km | 16 m | the same |
| The single dot a far object becomes (the same kind of point as a light) | 2 km | 8 m | 4, 16 or 64 km by detail level |
| **Roads, rivers, runway edges, long ships, ridge lines** | 16 km | 62 m | 16 or 64 km by detail level |
| The box round your own missile | a symbol, always 12 x 10 pixels | none | the same |

**Kept larger than life on purpose:**

- **Scenery lights** (8 m). Measured on one runway at 4K with limits of 4, 2 and 1 km: from 4 km away 20, 69 and 75 separate lights can be told apart; from 8 km a lamp is 6, 3 and 1 to 2 pixels wide; its real size is 16 m (almost the jet's length), 8 m and 4 m.
  2 km keeps the lamps apart and smaller than a jet, and the runway still shows from 16 km. So beyond 187 m an aircraft's light is smaller than a runway light beside it.
- **Distant dots** (16 m). An aircraft is that long; a missile is not, but its dot stands for its glowing motor and has to be seen.
- **Roads and rivers** (62 m) are wider than masts and edges (16 m), so those two lines keep different limits.
- **Parachute cords** (0.24 m) are ropes, so a third as thick as the lines on an airframe (owner, 1 January, 21:56: "a little thick"). No thinner: beyond 1.5 km they are one or two screen pixels at 4K anyway.

**Lines of light (R191; owner, 2 January, 01:12: "we should thin and undarken those like lights. Also, audit for any other light lines in models like this").** From 3 km the light at a hangar's door was a slab half as high as the door; close up it is two thin lines,
one along the floor and one up the middle. Every line of all 989 models was checked by its colour: of the 61 colours they use, one lights up at night, 96h, a dim grey by day and a yellow more than twice as bright at night.
24 models have such lines: 17 hangars in all nine theatres, four terrorist camps (towers; Cuba, Middle East), two nuclear plants (roof edge; Desert Storm, Middle East) and a camp of tents (Desert Storm). Four more have lines in 0Dh, the colour that the game changes from picture
to picture (dark red, light red, yellow) and uses for fires, exhausts and tracers: the flare stack of the oil refinery (Desert Storm 91, `PHOTO.3DX` 9) and the exhaust slit of a parked flying wing (`PHOTO.3DX` 5 and 31). The names come from the game: the last block of a theatre's `.WLD` file has a name for most
models that can be a target (hangar, terrorist camp, nuclear plant, oil refinery); the tents, the flying wing and the plainer copies of a model have none and are judged by their shape. In the original program the refinery's line flickers
like that by day and by night (14 pictures by day, 4 at night, 2 January). Lines that do not darken at night but are no lights: the painted stripes of carrier decks (07h, 13h), ships' wakes (39h), ships
seen from afar (06h), pipes. Chosen by the owner from three pictures: as the lamps (2 km), not thinner (500 m). `F117_GLOW_REACH=N` sets another distance, 0 the old one.

**No light ever fades out** (owner, 11 November: never under one screen pixel; asked again 1 January, 19:46). At 4K the scenery's lights come down to one pixel at about 22 km and an aircraft's at about 2 km, and stay there.
Counted in six pictures from 4 to 20 km: 4,050 separate spots of light before, 4,220 after. 19 are gone, all at the far horizon and one pixel high: it looks like the tops of lights that stand behind land.
The 11 November rule also made an aircraft's light and a ground light the same size at the same distance; the 187 m agreed on 1 January replaces that part.

**How another aircraft looks as it gets farther away.** The game has three steps (`9BF6`; table `300E`: each type's near model, all but one with lights, and one far model without any):

| | The original, and Remastered at Draw distance Original | Remastered at the longer distances |
|---|---|---|
| Near model with its lights | to 2 km | to 4 km |
| Far model, no lights | 2 to 4 km | 4 to 8 km |
| One white dot (colour 15), no lights | beyond 4 km | beyond 8 km |

So the smaller lights change nothing beyond 4 km. Between 2 and 4 km at night they are one screen pixel at 4K instead of 11.

**To compare:** `F117_CORD_REACH=N` sets the cords (4 map units of 15.6 m now; 6 is half as thick as a wing line, 0 the same). `F117_MOVING_REACH=0` (aircraft, chute, parachute) and `F117_SCENERY_REACH=0` (with `F117_GLOW_REACH=0`) bring the sizes of 31 December back. *Far light size* on Original keeps every line and light at one game pixel.

## Three faults found on the way

1. **The pilot's parachute was drawn twice, and its far dot was too large.** The far dot is for where the game no longer draws the model. The game multiplies the distance by a scale that depends on the sign of the fall rate (`9E0F`, zero or less);
   ours asked whether the rate was zero, and it is negative all the way down. So from 0.8 to 1.6 km a black dot stood beside the parachute. Its size limit was 8,191 map units, a number that belongs to a unit 32 times smaller.
   It now takes over at 1.5 km, at the same place and size. The old staged test always set the rate the wrong way round, so it could not show this. Searched for the same mistake in the other tests of `rerun.c`: none.
2. **Thin parts of a far jet were filled up to a whole game pixel.** A fin seen edge on became a dark square on a jet 1.5 km away. The fill now shrinks with the lines.

3. **Far lines covered what stood in front of them (R186).** Seen by the owner: 3 km away the drag chute's canopy was missing. A line was hidden by another object only where more than 3% behind it, a margin of ours from 2 November.
   Beyond about 2.7 km the far edge of a runway is less than 3% behind a jet on it, and that edge line, one game pixel or 12 screen pixels thick, was drawn over the canopy. The same margin hid whole buildings of an airfield seen from 3 to 8 km: only their lights were left.
   Now whatever stands in front hides a line or a light, and a line of the ground never covers what stands on the ground.

A fourth, in my own first version of the new rule: a runway's lights kept their full size up to 16 km, where the game itself draws the runway, and then fell to a quarter at once.
Found by the pictures at 4, 8, 14, 16, 17 and 20 km; they now shrink evenly with the runway.

## Is every line and dot in the list?

Yes, checked from both ends:

- **From the game:** every call of its drawing routines in `VGAME`. The line routine (`1E42:01B5`) is called from the clipper at `114A:0006` and the head-up display only. Outside the HUD and cockpit the clipper draws the aircraft dot (`9B2C`),
  the missile dot (`9D5C`), the gun rounds (`9F94`) and the bomb symbols (`AF40` to `AF6F`, HUD). Lines of models come only from the model drawing (`1377`), and models are placed only through `E2B6`. Pictures: smoke (`1AE9`, `1B2E`) and the blast (`1A98`).
- **From our renderer:** lines and dots are made in three places: the models (`remaster_scene.c`), the gun rounds and the missile's box (`remaster_live_overlay_line`), and the puffs, blast and far dots (`remaster_live_overlay_rect`). Each caller is in the table.
- **The models:** all 989 in the eleven files, every detail level, behind a condition or not (lights on, parachute out). A light is a line from a point to itself. Models 36 to 42 are sparks, one point each, and appear only in the cockpit's target camera.

The first version of this audit read a line's colour as its first edge and so missed every light on an aircraft and the drag chute's cords. The owner's question about the drag chute showed it.

## Where it is in the code

`remaster_far_width` (`src/present/remaster_eval.h`) sizes every line and light of a model, for the processor and the graphics card alike; `moving_reach`, `cord_reach`, `scenery_reach` and `model_pixels` (`src/present/remaster_live.c`) hold the limits;
`remaster_round_width` the gun rounds; `wide_wreck` and `far_air_project` (`src/present/rerun.c`) the far dots.
