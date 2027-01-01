# Remastered shoreline correction

The owner confirmed that the moving coastline also occurs in the original
GOG release. Remastered must fix it; preserving that visual behavior is not
the desired result. Original retains its existing rendering.
The separate false brown strip at the bottom of wide water margins is fixed.

The shoreline should be fixed in world coordinates, with consistent land
under fixed objects as the camera moves. Where the game has an authoritative
land/water collision boundary, that boundary should anchor the drawing. First
verify whether such a boundary exists; a visual edge, map class and aircraft
impact rule must not be assumed equivalent. The renderer must not alter the
simulation to make a shoreline comparison pass.

## Original ground behavior confirmed by the owner (3 November)

The owner briefly tested the installed correction and reports that the
shoreline seems fixed; that first visual check had crashes disabled. They
then enabled crashes and confirmed slow taxiing on both dirt and water,
followed by a crash after accelerating on either surface. The owner explicitly
clarified that these live tests were in the recomp, not the original GOG game.
Record them as recomp runtime evidence, not an independent GOG comparison.
This agrees with
the matched original ground-contact routine and its original instruction
bytes: the off-field check at 42A2 compares speed with 0x32 (50 knots), and
skips that crash at or below the threshold, subject to its other state checks.
There is no land/water test in this taxi-ground branch. The owner's test
confirms the shared behavior, not an exact measured threshold or all other
landing/rescue paths. Preserve it for original-game parity; the Remastered
shoreline correction adds no water physics or collision rules.

## Owner evidence

The latest twelve screenshots are from `session-20261102-154150`, clocks
12391636686 through 16896927060. The sequence shows hangar backs apparently
over water, a shoreline shifting underneath them on approach, and the older
horizontal cutoff in the wide margins before takeoff. Inspection contact sheet:
`D:/f117-gate/coast-reference-20261102/owner-last12.png`.
The matching input recording and private save-start copy remain available.

The mission caption says Tripoli, but the departure world record is 34,
Halfar, at (30784, 7744) in the Libya theatre. The observed aircraft near
the hangars is at (30778, 7766). Use the departure location when investigating
the coast, rather than the mission target's name.

## Investigation, not a completed fix

The ground-contact path inspected so far, VGAME 0000:40C1..42D5, establishes
the airfield/deck contact box and handles an off-field aircraft at zero height.
Its crash decision includes aircraft settings, scenario state and speed;
this inspected path does not look up a separate water boundary. This is not
proof that no other water-specific outcome exists.

VGAME 0000:BA56 and END 0000:00A1 use low map-class bits from a 16-wide grid.
Their precise relationship to water impact, rescue outcomes and the detailed
coastline remains to be established. Do not use those bits as a shoreline mask
without proving their meaning. The displayed terrain has a separate hierarchy:
VGAME 0000:0871 selects cells, and 0000:0C38 loads the terrain tables. The
camera-dependent rings and their transitions are a lead for the moving shore,
not an established diagnosis.

Acceptance needs the whole twelve-view sequence plus moving comparisons:
stable shoreline position relative to hangars, a consistent crossing under
the camera, no new gaps or overlaps across terrain detail transitions, and
agreement with any verified gameplay water boundary. Keep the existing depth,
lights, hidden-door-line and margin-water regressions. Broader theatres and
viewpoints still need coverage before calling a general correction complete.

## 3 November correction and verification

The matched Phase 2 walker was cross-checked against original VGAME bytes and
runtime state. VGAME 07FD..0805 clamps each ring's eye height to two native
units. At world height 24, rings 1/2 see height 24, ring 3 sees 32 and ring 4
sees 128; X/Y also round per ring. Remastered now applies the inverse rounding
translation after model evaluation, using the prepared view basis. Placement
metadata follows deferred models. Dynamic placements receive no terrain offset.
All rings share the finest ring's minimum height of two world units. Ground
near clipping also scales with native units, so a coarse ring does not expose
a larger hole directly beneath the camera. Native tests cover low heights,
all four rings, both wide bottom corners and banked ground.

The earlier camera-only experiment appeared ineffective because the compositor
kept native model pixels wherever the new picture had only background. A raw
render placed the shore correctly, but the composite pasted the old blue strip
back. A complete reconstructed scene now owns those cleared model footprints;
HUD, artwork and text remain protected. Failed model decoding/dropped geometry
or an unsupported background disable this broader replacement. A native live
compositor test exercises complete, failed-model and low-detail captures.

This fixes projection/composition rather than redefining terrain topology.
Land and water retain the authored world-space edges and use the same camera.
No authoritative water-impact boundary has been found, and no collision or
simulation rule has changed. Original retains its prior behavior.

The installed build is SHA-256
`A26310FF2A8DE6DB548B3E91395A05A937B699B444EA24FBBDC41B2F90A8B86E`.
The reported twelve-view sequence was captured and visually reviewed: ground
stays below the hangars, the shoreline no longer slides down their sides, and
the subsequent water crossing fills the wide margins without the old cutoff.
The new moving foreground-ground regression passes. Both diagnostic controls
(native ring eye and native footprint retention) restore the faulty strip and
fail that regression. All eleven host cases, nine focused native tests and 24
Python tests pass. Identical full 1 MB RAM snapshots across Original, Enhanced,
Remastered and the two controls demonstrate isolation at the sampled clock.
This does not replace the unchanged full machine gates or owner visual review.

Local evidence under `private/settings-20261103/`: `coast-final-twelve/`
(sheet, all images, requested/actual clocks and executable hash),
`coast-host-final/` (complete bound report and moving gallery), and
`coast-isolation/` (five RAM comparisons and rejected visual controls).
One twelve-view sample is one instruction later than requested; the report
records it explicitly. This completed run supersedes the earlier failed exact-
clock script, whose failure was a capture assertion rather than a game failure.
`coast-geometry/render.png` and its composite show the stale-footprint cause;
`coast-diagnostic/process.log` and `original-ground-instructions.txt` establish
the original eye floor. Research binaries and original game data stay ignored.

The owner confirmed on 3 November that "the coastline seems good" (R24 in [owner-issues.md](owner-issues.md); the hangar and coast relationship was not independently compared). Continue broader theatre/mission coverage
and fast turns, including centre/margin ground joins while banked and near the
surface, before claiming every terrain/motion case is complete.

## R106, 14 December 2026 (wrong, reversed: see the next section)

Long2 at 10,820,000,000 clocks isolates an additional problem in the extended
scenery. The matched VGAME fill selector uses FE for AND and FD for OR.
The operand alone does not identify land. Its result depends on the palette
index underneath. At (2840,682) on the 3840 by 1800 capture, the extra FE6F
mask turns the land blue. Neutralizing the later FD80 pass alone left the
spikes. Neutralizing extra FE6F restored land. Skipping the extra mask also
preserves the underlying band gradient. The corrected pixel is (19,17,3),
matching Remastered at Original distance. At (2920,682) the sea remains blue.

Keep VGAME's own FE6F masks and the R24 camera and height corrections.
Only the extra walk defers this particular water mask until VGAME places
it. This applies across locations, with no airfield or camera coordinates
in the renderer. It can delay other distant water features using FE6F.
Check such features during approach. SEA is a separate model 20 fix.
Private controls under D:/F117A-Scratch-Files/default4k-1209 include
r101-polish3 (operand controls), r101-polish4 (Original distance) and
r101-polish10 (both modes).

Long2 changed 3,571 pixels, 1,012 of them outside x = 2500..3019.
All 3,571 match the original-distance R24 reference on whether blue is
the dominant channel. 3,536 match its RGB exactly. This is a screen
comparison, not a world map classification. Airair at 6.305 G was unchanged.
At 6.40 G three gray pixels became blue. These checks use a control build
with only the FE6F predicate disabled (r106-control14). On the approach
recording at 12.60 and 13.10 G the 1,421 and 863 changed pixels respectively
all matched the original-distance Remastered reference exactly, including
shading (r101-polish5/long2-base-fly-nearonly versus r101-polish14).
The owner approved the Long2 comparison on 14 December. Other coastlines
may still need review if a different mask or geometry is involved.

Runway also exercises the rule. At Maximum distance, the 22 changed
1280x600 frames contained 24 changed pixels in total (21 frames with
one pixel each and one with three). All 24 now match the RGB values of
Remastered at Original draw distance. None matched before the change.
The three captures in r106-runway14 used fixed cadence and no copy ahead.
See the [renderer checks](../tools/renderer_bench/README.md#r106-runway-references-14-december-2026)
for the versioned references.

## R106 reversed, 31 December 2026

The rule above was a mistake. It left out every `FE6F` polygon beyond the game's own nine squares, in all nine theatres. `FE6F` is shallow water: lakes,
coastal shallows and the wide level-1 stretches of rivers (thousands of pieces in Central Europe, Vietnam, Kuwait and the Middle East).

**What the spikes were.** Near Tripoli a row of 16 km pieces (model 34, level 3, at (392,264), (408,280), (424,296) and (440,304) km from the south-west
corner) lies over the land of level 4. Where two of them meet, a step of land about 4 km long and 4 km deep stays, for example from (400,272) to (404,272).
From 76 km and 3,900 feet such a step is a thin level line. The game's own map shows the same steps.

**Why the December check missed it.** It compared with Remastered at Original draw distance, where the piece is out of range and the bare land of level 4
shows: a block with a straight edge. The original program, its eye put 17 km from the spot, draws the water and the diagonal coast.

The rule is gone from the code. In North Cape three lakes return in one view from (225,290) km at 5,000 feet.

## Checked against the map in all nine theatres, 23 December 2026

The owner asked whether this correction matches the game's map (R125). It does.

**Method.** The outlines of land, sea and lakes were read from each theatre's own map files (`.3DG`, `.3DT`, `.3DX`). The place of every
shoreline on the screen was then calculated with separate arithmetic, not the renderer's, using only the game's own camera values: centre 159, 52;
vertical scale 3/4; the eye 24 units above the jet's altitude (VGAME `2FDE`). 72 views at random coast points, 8 in each theatre, from 230 to 7,460
feet and with banks up to 30 degrees, were drawn hidden with `F117_EYE_AT` at 960 by 600 and the drawn shoreline measured. Kuwait, North Cape
and Central America were recorded for it. Fixes were off and draw distance was Original.

**Result**, distance from the map in original pixels (320 by 200):

| Picture | Points | Average | Within 1 pixel | More than 2 pixels |
|---|---|---|---|---|
| Remastered | 7,360 | 0.41 | 93.5% | 2.0% |
| Enhanced | 7,326 | 0.74 | 79.4% | 8.2% |
| Enhanced, allowing for the original's rounding of the eye | 7,284 | 0.38 | 94.3% | 2.4% |
| Remastered since 24 December (below) | 7,355 | 0.31 | 96.6% | 2.0% |

So Enhanced is off by the original's rounding and Remastered is not. Remastered's average by theatre: Central Europe 0.44, Central America 0.49,
Korea 0.25, Kuwait 0.31, Libya 0.35, Middle East 0.56, North Cape 0.63, Persian Gulf 0.29, Vietnam 0.35.

**What did not fit.** Of 7,701 predicted points in a clear part of the picture, 7,360 (96%) found a shoreline beside them in Remastered. The other 341 are not in the averages.
The points more than 2 pixels off sit where several shorelines run close together near the horizon or a lake covers the coast; Enhanced is off by the
same amount there. Four low views are about 1 pixel off over the whole line (Middle East 1, North Cape 1 and 2, Kuwait 0) and Kuwait 1 about 0.7. It was not
this correction: Enhanced has the same leftover once its rounding is allowed for. The cause was found on 24 December (below), and all five are now right: average 0.0 to 0.3 along the line.

**The brown strip of R125.** The jet was over the dark ground beside Suda Bay (996,672, 787,706). That piece's south edge and the sea's edge are the same
line on the map (north 786,432). Of Libya's eleven such pieces only this one and one by Sigonella reach the sea, both exactly. With the eye 671 feet up
(altitude 647) the original rounds it to 640 for the sea and 672 for the dark ground, which opens the brown strip. Six more pictures over the spot confirm
it: the rounding predicts a strip of 5.3, 1.7 and no original pixels at altitudes 647, 680 and 670, Enhanced drew 5, 1.7 and none, and Remastered drew none
at 960 by 600. In the R125 picture at 4K Remastered still showed a line about 4 pixels wide (a third of an original pixel) where the map has none.

**Its cause, found and fixed 24 December.** The game multiplies every piece's own turn by the view direction before it places the corners. "Not turned" is stored as
32767/32768, and the product is cut to 16 bits, so a corner lands up to 1/32768 of its distance from the piece's middle off. The sea piece's edge is 131,072 units
from its middle: 4 units off. The dark plate's edge is 4,096 from its middle: an eighth of a unit. That predicts a gap of about 4 pixels at 4K, and 4 to 5 were measured. Remastered now gives an
unturned level piece the view's own directions, unrounded (`level_piece_matrix` in `remaster_scene.c`; `F117_LEVEL_EXACT=0` turns it off). Brown pixels along that edge:
1,055 before, 11 single ones now. Original and Enhanced are unchanged.
The same 72 views were drawn again: no theatre is worse by more than 0.01, and Middle East went from 0.56 to 0.26, North Cape from 0.63 to 0.42.

Scripts and results: `private/coast1223/`; pictures `D:/F117A-Scratch-Files/tmp/coast/`.
