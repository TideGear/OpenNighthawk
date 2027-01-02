# Renderer audit: what the game draws, and whether Remastered draws it the same

Owner, 3 December 2026 (R72 in [owner-issues.md](owner-issues.md)): nothing omitted, everything drawn accurately and in the right order, in the
widescreen margins too, with draw distance and every other Remastered setting handled properly. The reference is the matched code
(`src/matched/matched.c`), not another Remastered build. The earlier margin audit ([wide-margin-audit.md](wide-margin-audit.md)) holds the
detailed readings this page cites.

## How a Remastered picture is made

The game draws its frame into a 320 x 200 page. Every pixel carries an origin tag saying which drawing call made it. Remastered keeps the
game's own 2D drawing, redrawn finer from the game's draw calls, and replaces only the pixels tagged as 3D scene (`is_scene_tag` in
`src/present/remaster_live.c`) with its own renderer's picture. So there are four kinds of item:

- **Game 2D:** the game's own drawing, redrawn finer. Colour, order and what covers it are the game's by construction. Risk: an item drawn
  into the 3D window that the replace step overwrites, or misses in the margins, where the game draws nothing.
- **Remastered 3D:** the scene rebuilt by Remastered's renderer from the game's state. Colour comes from the game's records. Order and hiding
  follow Remastered's own depth rules, not the game's painting order. This is where most risk lies.
- **Overlays:** flat things the game draws in 2D that Remastered also draws itself, for the margins or at fine positions (far dots, tracers,
  puffs, blast, flare, wreck, weapon box, HUD markers).
- **Additions:** what the game never draws: far scenery and far aircraft past the game's reach, the margins, the in-between pictures.

## Remastered and the bug fixes (23 December 2026)

A bug fix changes the game's own code. Remastered works a few things out for itself, so a fix can be right in the game and still be missing from the picture. The owner asked
whether that had happened elsewhere after the parachute (D162). Every fix that is on by default was compared with the addresses `rerun.c` and `hud_state.c` read:

| Fix | What Remastered did | Now |
|---|---|---|
| D162, parachute distance | Hid its dot wherever the original's wrapped distance passed as near, although the fixed game draws nothing there | Uses the whole distance; dot right at 8.6, 11.7 and 23 km, the parachute itself up close |
| D34, destroyed objects past the table's 30 | Asked only the game's table, so far targets destroyed later stood intact | Asks the fix's own list too; a radar site 12 km away is destroyed |
| Q17, ladder labels past 90 degrees | Drew the original's wrong label | Mirrors the label as the fix does; right at -92 degrees |
| D118, rounds off the screen | The copy that draws would have run the hit tests, between two steps | The fix stays out of a copy that only draws |
| D120, waypoint step in every view | Nothing to change: the message shows only in the full forward view, which steps in the original too | - |

`tools/renderer_audit.py --fixes recommended` runs both sides with every fix that is on by default and compares the pictures. Without it a recording replays with its own list, usually an old one.

**Result, 23 December** (late, runway, busy, airair, secret; 48 pairs, 39 of them comparable, scale 3, every 0.8 G; `D:/F117A-Scratch-Files/tmp/aud/recommended`). Both sides ended every flight in the
same machine state. No difference comes from a fix. Besides single-pixel edges and the approved shoreline correction there were three:

- *busy 5.1 G:* the pieces of an explosion lie elsewhere. They scatter at random in every copy; the same with the recording's own fixes.
- *airair 8.0 G:* the weapon box sits a few pixels off. That is the precise box (R54): the game rounds the missile's position.
- *busy 1.9 G:* beside an airbase, a strip of land about 5 to 9 pixels wide between the dark ground and the sea is drawn as sea. That is the approved shoreline correction, and it is right: on the map the two edges
  are the same line ([checked in all nine theatres](coastline-reconstruction.md#checked-against-the-map-in-all-nine-theatres-23-december-2026), R125).

### More than 50 deferred objects (R124)

The game keeps at most 50 objects to draw last, and a full list throws out its farthest (VGAME `DB3C`; list `4E6C`, count `[49F4]`). It happens in the original's own view too: 3,847 of 37,500
pictures of airair and 4,669 of 30,400 of secret at 4:3 and Original distance. In a wide view at Maximum distance: all 1,700 pictures of secret from 660 s, 509 of 1,700 of long2 from 250 s, none in 18 other
sections. Remastered now keeps what is thrown out and draws it with the rest, farthest first, 50 at a time (`defer_keep`, `defer_draw` in `rerun.c`), in a wide view or beyond Original distance. At 4:3
and Original distance it keeps the game's limit. `F117_DEFER_ALL=0` turns it off; `F117_DEFER_STATS=1` counts. Checked on secret at 672 s: a ridge of mountains
comes back in the wide view, and 4:3 at Original distance is identical with it on and off. Picture: `ONShots/20261223-164000-R124-missing-mountains-before-after.png`.

## The frame, in drawing order (read from the matched code, 3 December 2026)

The flight's frame loop (VGAME `1BCE`, `vgame_frame_loop`): `2F9D` composes the view and draws the 3D scene; `79BE` reads the controls and
draws the cockpit panel frame; unless paused, the HUD pass (`1058:000A`), `D6DD` (canopy posts and landing cue) and `17B4` (attitude
indicator); then the page is presented. The 3D scene is the dispatcher `03CE` (`vgame_scene_dispatch`), which runs, in order:

| # | Stage | Routine | What it draws | Kind in Remastered |
|---|---|---|---|---|
| 1 | Frame set-up and sky | `D826` -> `1450` | sky and ground bands, horizon | Remastered 3D (band state) |
| 2 | Terrain walk | `04E6` -> `E2B6`, culled by `E3BF` | ground, buildings, lights, every terrain object, drawn now or deferred | Remastered 3D |
| 3 | Moving objects | `983E` | own model in outside views, 16 smoke puffs, other aircraft (model or dot), 12 projectiles (model or dot), the flare, the exterior player model | models: Remastered 3D; dots and puffs: overlays |
| 4 | Deferred objects | `D87C` -> `DC46` | the deferred models, kind 400h sprites (smoke puffs), kind 25h+ marker sprites | models: Remastered 3D; sprites: overlays |
| 5 | Flight display pass | `9EFA` | weapon markers, tracers, impact blast; in the cockpit: weapon locks, detection rings, target camera, bomb symbology, radio beacons | game 2D, with overlays for the margins and fine positions |

Outside the 3D window, all game 2D: the HUD (`1058:0016`: tapes, heading strip, frame, pitch ladder), the panels and displays (`79BE`,
`8F71` navigation, `8462` moving map, `93E9` armament, `9515` objectives, `971A` landing needles, `BCEF` camera image), canopy and attitude
indicator.

## Checklist

Status: **read** (the game's rule is written down), **checked** (a run compared the two), **open**.

| Item | Game's rule (where read) | Remastered | Status |
|---|---|---|---|
| Sky and ground bands | `1450`; R6, R24, R36 | full width, smooth gradient (owner-approved) | read; checked R6, R24 |
| Terrain objects in the 4:3 view | `04E6`, `E3BF`; wide-margin-audit items 1 and 2 | own renderer, depth rules | open: no systematic check |
| Terrain objects in the margins | as above | widened cull | checked in the earlier sweep and the fresh turned views |
| Lights against their building | the game paints in order | depth with a 1% and 3% allowance | checked in R73 and the host gate |
| Lines against faces | painting order | decal rules | tested and corrected on level objects in A10 |
| Far aircraft dots | `983E` 9B16: colour 15, one pixel, under 4,800 | overlay; past 4,800 an addition | colour fixed (R71); size, order open |
| Projectile dots | `983E` 9D39: colour 29h (slots 0-7) or 0Dh | overlay | read; no far projectile on our flights |
| Smoke puffs, blast, flare, wreck | `983E`, `9EFA`; wide-margin-audit | overlays | checked on staged runs (28 Nov) |
| Gun tracers, weapon box, HUD markers | `9EFA`; R59-R61 | precise overlays | checked in R59–R61, A2 and A12 |
| Kind 25h+ marker sprites | `DC46`, `1B2E` | unknown | open |
| Other views (`C0A6`: side, rear, tracked, outside) | `2F9D`; the view's own drawing after the scene at `386B` (41h side art, 44h the nose through fill_polygon, outside readouts) | wide extension with an outside camera; the 44h nose kept as view art (R120) | sampled chase, side and zoom in A1, A2 and A9; all keyed views and the cockpit displays swept against Original and Enhanced on 20 Dec (R119, R120) |
| Theatres, night, weather | per-theatre data, Alt+N, palette and sky in `4E5F` and `1450` | full-width sky with a smooth gradient | compared eight further theatres and a day/night transition; precipitation untested |
| Draw distance at every value | game's reach at Original | settings | open |
| Other Remastered settings and combinations | - | settings | open |
| Hardware drawing and CPU/GPU fallback | - | hardware default, exact compositor guards | hardware sampled in the audit; exact CPU and GPU matched in the final gate |
| Motion between steps, view changes, pause, start and end | VGAME session services and display page | in-between pictures; approved loading hold; live clear before debrief | compared the staged views and two full Libya missions, R45, R64, R67, R82 |
| Screens outside flight | game 2D | native-sized picture | matches Original in the sampled front end and debrief |

## The comparison check

`tools/renderer_audit.py` (built on `tools/remaster_diff.py`) replays each test flight twice, as Enhanced (the game's own drawing at the same
fineness) and as Remastered with every Remastered setting on its Original value and the 4:3 view, takes pictures at the same clocks at a fixed
cadence, and lists each region of the 3D view that differs clearly. Regions where the game draws sea and Remastered land are counted apart as
the intended shoreline correction. Runway flight (3 December, 1 G steps, `D:/F117A-Scratch-Files/audit1`): 4 pictures, 10 shoreline regions,
12 others (a one-row horizon placement across the width, light dots), not yet triaged. At that point the other six flights had not run
to the end; the later exploratory seeked sweep is described below.

**Runway `audit1` first visual sort (3 December, not a defect verdict):** the 12 reported components are listed below; coordinates
are game pixels and the first picture clock is 2,100,016,397. The crop sheet is `D:/F117A-Scratch-Files/audit1/crops/runway.png`.
The categories describe the visible difference, not its cause or whether it is owner-approved.

| Clock / x / y | Visible difference | Follow-up |
|---|---|---|
| 2.100 G, 263..271 / 53..58 | Yellow structure edge in a different place | Trace the game's lines, occlusion and fine placement. |
| 2.100 G, 308..316 / 53..58 | Yellow structure edge in a different place | Same cause still to be checked independently. |
| 2.100 G, 162..171 / 55..57 | Scene edges differ near the central sight | Separate terrain, lights and overlaid sight before assigning a cause. |
| 2.100 G, 158..161 / 57..63 | Light or line edge differs near the sight | Check drawing order and size against the game's calls. |
| 2.100 G, 250..271 / 58..59 | Ground/sea edge and structure edge differ | The component mixes colours; test the approved shoreline correction separately. |
| 4.100 G, 220..271 / 59 | Horizon boundary differs in place | Check the game's band fill and Remastered's horizon before deciding whether smoothing accounts for it. |
| 4.100 G, 278..319 / 59 | Horizon boundary differs in place | Same row, separated by intervening picture pixels. |
| 4.100 G, 0..42 / 59 | Horizon boundary differs in place | Same row. |
| 4.100 G, 49..70 / 59 | Horizon boundary differs in place | Same row. |
| 4.100 G, 72..98 / 59 | Horizon boundary differs in place | Same row. |
| 4.100 G, 105..213 / 59 | Horizon boundary differs in place | Same row. |
| 4.100 G, 299..304 / 75..78 | Cluster of light/structure edges differs | Check individual lights and depth order; the crop alone does not establish which is wrong. |

For the six horizon components, at x=150 the Enhanced sky-to-sea transition begins at fine row 537 and the Remastered transition at
row 533 (scale 9: about 0.44 game pixel). Matched `vgame_horizon_bands` (`1450`) computes the horizon with integer arithmetic;
`band_fine` reconstructs it in floating point and the Remastered compositor also smooths band colours. This is a plausible source of a
subpixel difference, not yet proof of the correct position at this moment. The owner approved smooth gradients, but that alone does not
settle placement; compare the underlying band inputs and projection before closing these six components.

**Seek verification, 3 December (in progress).** Fresh runway replays of `build/f117a.exe`, Enhanced and Remastered, at a requested
2.1 G, fixed cadence, with separate copies of the recording's start save: full replay captures at 2,100,016,463; a seek captures at
2,100,000,000. All four runs end at 2,112,000,000 with machine hash `99da22ec67f0be08`. The Enhanced pictures differ in 142,989 of
5,184,000 pixels. An aligned seek captures at 2,100,016,464 (one clock later) and produces the same seeked picture; Remastered differs
from its full replay at 740,311 pixels. Removing `F117_SKIP_COMPOSE_BEFORE` leaves both aligned seek pictures byte-identical to the
seeked ones with it. Thus machine parity holds at the common exit, but picture parity is not established; do not use seeked pictures
as an equivalent baseline. Captures and logs are in workspace `audit-work`, `audit-full`, `audit-aligned2` and `audit-noskip` (private,
not for commit). `F117_SHOT_STEPS` (`audit-steps` and `audit-steps-seek`) shows the same drawing steps 202 and 203 and the same end clocks,
but interpolation fractions 0.627964 full and 0.708882 seeked. `plan_smooth` in `src/present/drawfeed.c` carries a playback position and
duration estimate across pictures. With the diagnostic `F117_PRESENT_CLOCK=raw`, an aligned Enhanced seek and full replay have the same
fraction (0.948365) and byte-identical pictures (SHA-256 `46eac83cd434d0e712dae1a488d2bfab4fc07d4d4bf46a4bb0fa220016fb2c40`),
supporting the history explanation; raw clock is not the default and Remastered has not been checked this way. Evidence: `audit-raw-full`,
`audit-raw-seek`, `audit-raw-aligned`. With a 20-second warm-up, the sought capture at 2,100,004,359 uses steps 202 and 203 with
fraction 0.627964, and both Enhanced and Remastered pictures are byte-identical to the full replay at 2,100,016,463. The screenshot
clocks differ. A second 20-second warm-up at 2.1 G on the late route likewise matches both images byte for byte: full clock 2,100,009,635,
seek clock 2,100,000,835, both steps 261/262 and fraction 0.412225. These samples are not a general equivalence proof. Evidence:
`audit-warmup20-aligned`, `audit-equivalence-late-full`, `audit-equivalence-late-seek`. The experimental `--seeked` option remains
opt-in until verified across further pictures and routes.

The exploratory seven-flight `audit-suite-seek` captured 74 pairs and reported 319 threshold regions and 24 shoreline candidates;
all paired final machine hashes match. Eight Enhanced pictures are native 320x200 (airair 2, long1 1, runway 2, secret 3), so their
3D coverage is unconfirmed; runway's 4.1 G picture is a crash screen. Review the pictures and select flight views before claiming
coverage. The 66 scaled pairs and all reported regions also remain subject to the seek-equivalence limitation above.

The original script placed `--present-scale` before `--presentation`, which reset it to automatic; on this desktop the captured pictures
were scale 9 even when the script requested 3. The updated script sets scale after presentation and defaults to 9, preserving that audit
detail. A real late-route sample with `--view wide --distance near --comparison hardware` produced 3840x1800 pictures with the requested
GPU paths active; 265 pixels differed and none formed a region above the thresholds. This checks that configuration at one moment, not
all distances or views. A staged long2 replay at 14.1 G with `--rows 200` produces an outside view, unlike the unstaged cockpit picture;
six regions and three shoreline candidates were reported, including regions below row 107. Evidence: `audit-validate-outside`; review
these candidates and verify the seek path before treating this as completed coverage.
At the same late-route moment, wide Enhanced's central crop is byte-identical to its 4:3 picture, while the Remastered center differs
from its 4:3 picture at 344 pixels (150 exceed the per-pixel sum threshold); investigate those differences before treating the center
alignment as established. The staged wide outside hardware/exact pair differs at 767 pixels with no reported threshold region.
Evidence: `audit-validate-wide-enhanced`, `audit-validate-outside-wide`.
One further wide hardware/exact sample on each of the seven routes reported no threshold regions, with GPU drawing confirmed and paired
machine hashes equal. The five primary routes were sampled at 2.1 G and the two theatre routes at 4.6 G; these are isolated samples,
not full-route coverage. Evidence: `audit-hardware-five`, `audit-hardware-theatres`.

**Outside-view staging:** `audit-staged-long2-v2/input.log` is a private copy of the long2 recording, with Shift+F2 down at 13.800 G and
release at 13.850 G merged in timestamp order, in a gap with no original events. The older `partb1203/sess_chase/input.log` inserts both
releases before original events at 13.602 G, so its input stream is out of order; use the newly ordered copy for further comparisons.
The audit tool's `--input-log` selects a staged log with the chosen flight's start save; it requires exactly one flight.

## Findings so far (reading, 3 December 2026)

- **A1, outside views drop far and margin aircraft (confirmed).** The far-aircraft overlay (`far_aircraft_dots`, `src/present/rerun.c`)
  and the fine and margin dot hook (`wide_dot_at_entry`) returned when the view code `[C0A6]` has bit 7 set: every outside view (84h chase,
  85h side, 87h slot, 88h/89h/8Bh tactical and missile, 8Ch fixed). Those views are widescreen and their scenery reaches past the game's
  range, so aircraft in the margins and past 4,800 units were missing there. Staged: the long flight `session-20261110-125342` at 13.6 G with
  the chase view (`F117_POKE=13400000000:43B86:8400`, the view word at DS 37AEh; Shift-F2 stores only that word): 121 far-aircraft dots
  in the cockpit view, 0 in the chase view. **Fixed** (3 December): both now work in every view; the fine-dot path moves the game's own
  point behind the camera, not behind the aircraft (`air_camera_offset`). Proof: in the chase view the overlay puts aircraft 2 exactly on
  the game's own dot (game pixel 177, 121, with `F117_WIDE_FAR_AIRCRAFT=2 F117_FAR_AIR_FINE=0`), and aircraft 1 at 8,619 units now shows at
  (113, 106) (`Desktop/ONShots/20261203-190315-chase-view-far-aircraft-before-after.png`). The cockpit view is unchanged: 0 differing pixels against the
  build without the fix, and the picture guards match all six baselines with the gate's environment.
- **A2, fine gun tracers in outside-view margins (R81).** Matched VGAME `B5DC` projects from the outside eye (`B2B4:B2B6`, `B77E:B780`, `B788`) with the unwidened `B082` matrix and centre row 64h. `A200` and `A233` project the tail and the point half a velocity step ahead. The line uses pen 0Dh for the player or 29h for an enemy. Remastered already clipped an outside-view overlay to the margins, but joined whole-pixel endpoints. It now keeps fractional offsets and projections for both endpoints. The Original's own 4:3 line is still drawn by the game. `F117_WIDE_TRACER_PRECISE=0` restores the coarse extension.
  The new Vietnam recording used real Shift+F3 and Backspace key records. Across 83 same-cadence mode 85h pictures, the tracer-off control isolated three changed right-margin frames. The Original stops at its 4:3 crop. The isolated candidate's coarse control reproduced all 83 A10 pictures byte for byte. Fine placement changed exactly those three frames (853, 207 and 101 picture pixels, including six pixels adjacent to the 4:3 seam from line thickness). At 3,828,656,665 and 3,876,656,703, the coarse picture showed only three edge pixels in each. The Original, A10 and both candidate arms stopped at `1566a23872582937`. The exact-compositor cross-check under ordinary wide settings reported the same differences with fine and coarse endpoints, including 6,779 accumulated differing pixels at its 1,741-picture checkpoint. The gate uses its own stricter settings. Picture: `Desktop/ONShots/20261204-a2-outside-tracer-before-after.png`.
  Outside-view puff and blast projections are separate from the cannon line. An earlier chase replay at 14.01–14.07 G showed the same guest blast and text with the exploratory change on or off. Stock 4:3 provides no direct margin reference for those effects, and the older test pokes no longer reach a valid effect state, so there is no verified fine margin change for them.
- **A3, opt-in fast-path scanner (reported separately).** The saved A9 scan from `gate_final3/scanner.txt` compares menu 1 and menu 3 (Stage 2,
  pipeline and pre-HUD enabled), 24 fixed-cadence pictures per mode in seven windows. It lists 23 A-B-A regions, eight steady texture regions at
  airair 6.60 G and one patch at the long2 14.10 G missile hit. The A-B-A list is capped at eight entries per window. Fifteen listed peaks are at index
  1 (the first frame with both neighbours sampled), three at index 3 and five at indices 2, 7 or 22. The flights run continuously across windows,
  so a near-boundary peak alone gives no evidence of a fresh seek or Stage 2 warm-up. At 6.10 G the crop shows a moving HUD tick. Both paths show
  the moving dots in the two 6.60 G crops and the weapon box and missile in both 7.10 G crops. Both paths show the 14.10 G yellow missile flash with
  different coverage (69 blocks in one picture). The differences in flash coverage and horizon texture still lack a traced cause.
  The fresh A10 scan (`private/step6/r72_a3_a10_scan_20261204.txt`) measured seven windows, 24 distinct pictures per mode per window, for 168 per mode. It returned a flag: 23 listed A-B-A regions, eight steady TEXTURE regions at 6.60 G, and one PATCH at the 14.10 G missile hit (picture 8, clock 14,108,040,637, 69 blocks). Fifteen listed peaks were at index 1, two at index 2, three at index 3, one at index 7 and two at index 22. At 8.10 G the scanner found 51 regions before the reporting cap, with the eight listed peaks at index 1. The 8.10 G crops show a bank with a terrain edge, lights and HUD tick shapes already differing in both paths' first sampled pictures. It remains unresolved whether the optical differences are phase, draw order or coverage. The default gate verdict excludes this opt-in scanner.
- **A4, Remastered view 4:3 lost Draw distance and every fine overlay (fixed).** The render copy's hooks (far scenery past the game's reach,
  far aircraft, fine dots, tracers, effects, HUD markers) were installed only for a view wider than 4:3 (`if (pct > 100)` in `rerun.c`). With
  Remastered view 4:3, Draw distance Maximum and Original gave identical pictures (0 differing pixels, long flight 13.604 G). Now every
  Remastered copy gets the hooks (the margin widening stays wide-only); Maximum and Original differ by 17,338 pixels in 4:3, Enhanced is
  pixel-identical to before (its copies get no hooks: 0 calls), and the wide picture guards match all baselines. Picture:
  `Desktop/ONShots/20261203-194034-4x3-view-draw-distance-before-after.png`.
- **A5, the player's aircraft in the chase view (no defect).** At 4K it looks different from the Original: thin wings and a bright exhaust. Enhanced at the Original's resolution (`--present-scale 1`)
  draws it as the Original does, so the camera is right and only the detail differs. A key press and a poke of the view word give the same picture (an earlier note here said otherwise).
- **State hash (corrected).** The runway replay has two end states at 4.8 G, `600306c77cb04481` (29 November build) and `0e01e124b129d6d3` (3 December), only with the AdLib effects option on, as
  `private/renderer-bench/f117a.ini` sets it. With a plain configuration both builds and the interpreter give `457c5c107b2400ce`: no translated code disagreed with the interpreter (an earlier note here
  said it did). The split is in how the sound-request hook runs beside the matched sound slots. The state guard compares each build with the interpreter, which holds for either setup.
- **Replay each flight with its own sound setup.** A log with a `# f117r-adlib-effects` line carries it; runway was flown with the option on before the line existed (without it the replay crashes at 4.1 G);
  busy, airair and secret were recorded without it (with it the secret flight crashes). Use a configuration holding only `data =`, plus `--adlib-effects` for runway.
- **A6, Enhanced lost the weapon box (fixed, R76).** `drawlist.c` left the game's own box out of the fine picture whenever the precise box is on (default since 30 November), also where nothing draws the
  precise one. Now only when Remastered's copy does.
- **A7, gun tracers (stays as it is, 3 Dec).** All bullets are drawn; they overlap on the line of fire. The hit test uses the bullets' positions, not the picture. With `F117_WIDE_TRACER_PRECISE` (default on) Remastered draws the gun's near tracers in a different place from the Original, and fewer show: the Original's coarse
  position arithmetic scatters them below the sight. Sheet in ONShots, 3 December.
- **E1, Enhanced draws sea where the Original has land (not Remastered's).** A strip at the right edge of the horizon (x 279 to 318, rows 54 to 59) appears
  in five flights when Remastered is compared with Enhanced. In the Original's own picture it is land, and Remastered matches; Enhanced shows sea. So it is an
  Enhanced defect (its fine reconstruction of the horizon band), not Remastered's. Reported, not fixed: Enhanced is outside this audit. The tool now compares
  with the Original (`--comparison original`, the default), Remastered sampled down to 320 x 200.
- **A8, lights on distant aircraft (owner's find, 3 Dec; fixed 4 Dec, R78, owner's choice: option 3).** airair route (Vietnam), 9.6 G, every setting on Original: Remastered drew green, cream
  and red lights near two red-topped poles that the Original does not. Cause (tested): the aircraft reach. The aircraft loop (matched.c 34945-35004) draws a type's near model when
  `[DEBE] >> cl` is above -16, its far model (table 300E) down to -32, else a dot. Units 8 and 9 are at -26 to -28 (the far model 0002 in the game); the reach (200%) halved that to -13, so Remastered
  drew their near model 0003, whose lights stand behind "word 12 of [7D4E] (C072) == 1". The near model's own drawing sets word 12 (it is 0 before the model call and 1 at its light test; the walk
  never sets it here). The Original draws the same lights itself once the aircraft come within its near range (9.72 G: `Desktop/ONShots/20261204-a8-original-shows-lights.png`; the game's near-model
  light tests had word 12 = 1 in 195 of 719). So the lights are the game's own, shown at twice its distance. Fix: the reach follows Draw distance (`air_reach` in rerun.c): the game's own (100) at
  Original, 200 when extended; `F117_WIDE_AIR_REACH` still overrides. Proof: green-light pixels 0 at Original (as the Original), 84 at Far; the A9 dot is still drawn (9 pixels at both); guards
  identical (901 checksums each), 56 tests pass. Picture `Desktop/ONShots/20261204-a8-reach-follows-draw-distance.png`.
- **Draw distance never loses anything (checked).** Near, Far and Maximum against Original distance, 4:3, one moment on each of three flights: 0 pixels lost, 3 to 73 changed.
  Long1, long2 and the others were not run (the script did not know long1).
- **The comparison tool's default is Enhanced** (thin lines match best; the tolerant mask leaves about 100 regions over 74 pictures, nearly all explained above). `--comparison original` samples
  Remastered down to 320 x 200 and is noisy on thin HUD lines: use it to settle one difference, not as a scan.
- **The missile at 14.1 G (settled).** In the Original the yellow weapon box sits well below the missile, because the game rounds the missile's position; Remastered's
  box sits on it (the approved precise box, R54). The hit flash differs in how it is drawn (R52). A large black missile model near the camera shows in Enhanced and
  Remastered but not in the Original: likely the near-plane clipping difference already known for Enhanced; not tested.
- **The 343 regions of the exploratory sweep, grouped.** Comparing with a tolerance of 1.5 game pixels leaves 99 regions in about a dozen pictures: A6, A7, the approved shoreline correction, and the missile
  at 14.1 G (a close, fast object, one picture apart: not yet settled). Script: `D:/F117A-Scratch-Files/tri.py`. Both pictures of a pair come from the same seeked moment, so equality with a full replay is not needed.
- **Kind 25h+ marker sprites** (`DC46`, `1B2E`) are labels on the camera display, not objects in the forward view (wide-margin-audit,
  12 November). Nothing to draw in the margins.

## Project-made depth allowances and shortcuts (3e)

The game does not compare depths: it paints whole objects back to front and lets later paint cover earlier. Remastered draws by depth and
uses these allowances to give what the painting order gives. Each is the project's own number. The comparison run measures each against
the game's picture.

| Allowance | Where (CPU / GPU) | What it decides |
|---|---|---|
| 0.9999 | `fill_triangle`, `polys_x.hlsl`, `hw_poly_tie` | a later face of the same object wins a depth tie within 0.01% |
| 0 (always) | `fill_triangle` | a standing object always covers ground |
| 0.97 | `fill_triangle` | ground covers ground only where 3% nearer |
| 1.03 | `fill_triangle`, `ground_obj_vs` | ground covers a standing object only where 3% in front |
| three grid steps, at most 1% | `decal_hidden`, `point_behind_own_surface`, `own_part`, `line_behind_own` | a line or light shows over its own object unless farther behind its surface than that (R189; 1% before, 30 m at 3 km, which let lights on the far side of a building show through). Wider from 6 km on, 1% from 12 km |
| 0.9999 | `decal_hidden`, `point_ps`, `line_ps`, strokes | a line or light is hidden by whatever stands in front of it (R186; 0.97 before, which let far lines through) |
| 1.03 | `decal_hidden`, `line_ps`, strokes | a line of the ground shows over what stands on it only where 3% in front (R186), as the ground's faces do |
| five times that, at most 5% | `sample_stroke_depth`, `line_behind_own` | a line whose centre no face of its own object covers is hidden only where that far behind (R38, R189) |
| 0.99 | stroke competition | a light and a line of the same object tie within 1%; the light wins |
| `F117_DECAL_SIMPLE` (on) | strokes shader | skips the neighbourhood walk for lines (lights keep it since R73); about 216 of 8.3 million pixels |
| Far object order `fast` (off by default) | far scenery | cheaper sort; a few edge pixels |
| Hardware drawing (on by default) | `hw.hlsl` | a pixel here and there (measured in gpu-compositor.md) |

## Outside views, zoom and the non-flight screens (4 December 2026)

- **Outside views** (Shift+F2 staged by key records, long2 at 13.9 to 14.5 G, whole picture height, `renderer_audit.py --seeked --rows 200 --input-log`): 6 pictures, 5 regions, all one thing: A9 below. The
  rest of the picture matches Enhanced within 1.5 game pixels.
- **Zoom** (`z` staged the same way, 4 pictures at 13.6 to 13.9 G): 2 regions, again A9 only.
- **Non-flight screens** (the 5 native-size pictures of the seven-flight sweep, the front-end and debrief screens): Remastered's picture is pixel-identical to the Original's.
- **A9, a distant aircraft the game draws as a white dot was missing in Remastered (fixed, R77).** Long2, 13.6 and 13.7 G, zoomed cockpit view, the owner's settings (4:3 and wide): the Original and
  Enhanced show a one-pixel white dot at game (178, 74) (the MiG-29, game depth about -100); Remastered showed nothing. Cause (tested: the dot returns with `F117_WIDE_NO_AIR=1` and with
  `F117_WIDE_AIR_REACH=100` or 140, not with the default 200): Remastered's aircraft reach divides the depth by 2 so an aircraft becomes a model at twice the game's distance; at this distance the game would
  draw its dot, Remastered's model of it shows nothing visible (likely a model smaller than a pixel, or empty at that detail level: not traced), so the aircraft vanished. Fix: when the reach makes
  an aircraft a model where the game's own decision (`[DEBE] >> [bp-38] > -32`, matched.c `air_dot`, 9B16) is a dot, the fine dot overlay is queued as well (it is drawn over a sub-pixel model and under a
  deferred one); `F117_AIR_REACH_DOT=0` is the old way. Proof: the dot is at game (178.4, 74.4) against the game's (178, 74); picture guards identical (901 checksums, six sets), 56 tests pass; airair 9.6 G
  changes by one game pixel. Picture `Desktop/ONShots/20261204-114041-distant-aircraft-dot-fixed.png`.

- **A10, speckled corners and a notched line at the top of the runway (fixed, R79).** Found by the owner in the A8 pictures: airair 9.6 G, Vietnam runway (model 21, game x 146 to 165, y 61 to 69), Remastered only, with hardware drawing on and off; Enhanced is clean. Cause (tested one setting at a time: `F117_DECAL_TOL=0.9,0.97` cleans it, `0.99,0.9` does not): the runway's own face hid parts of its wide edge lines. A line is hidden by its own object's face where that face is more than 1% nearer; near the horizon a level surface's depth changes more than that from one pixel row to the next, so the parts of the line that spill past the edge failed the test here and there. The runway and the terrain are both level ("ground", owner bit 11), so the terrain was never the cause. Fix: a level object's own faces never hide its lines (`decal_hidden` in `remaster_raster.c`, `strokes.hlsl`, `strokes_x.hlsl`), as the Original paints a model's lines over its faces without a depth test. Proof: hardware and software pictures identical; the airair frame changes in 213 pixels, all at the runway's top; machine hashes equal the interpreter's (0e01e124b129d6d3, near and maximum); 861 of 861 tests (`ctest -E func_lockstep`); 328 of 901 guard checksums change at each distance under the gate settings. Pictures: `Desktop/ONShots/20261204-a10-runway-top-edge-fixed.png` and `Desktop/ONShots/20261204-a10-runway-guard-before-after.png`.

- **A11, stale terrain through the mission-end clear (R82).** In the measured Libya crash, VGAME 2B6D waits 60 ticks and 4A42 sets `[E57E]`; the flight loop tests it at 1C05, then 0235 tears the session down. The capture at 2,538,099,858 was already black in Original and Enhanced. A headless dump confirmed that the whole 64,000-byte display page was zero while VGAME was still running. Remastered showed the previous flight picture first, then kept drawing the last scene behind the cleared picture layer. Disabling the static hold removed the latter but still left the first sampled stale frame. The host now uses the live VGA scan for a cleared flight page, including while a finished worker job is still returning the old scene. The approved loading-screen hold still covers mission startup.
  In 18 fixed-cadence crash pictures, six were corrected. Remastered now matches the Original byte for byte at all ten black samples and at the debrief sample, with both the default and opt-in fast rendering paths. The preceding seven default Remastered pictures are identical before and after. All three presentations and the headless interpreter stopped in END at `809d7305ee3dce43`. Picture: `Desktop/ONShots/20261204-r82-mission-end-before-after.png`.

- **A12, missing yellow weapon box on the Libya landing approach (R83).** The Original shows a 13 × 11 box at game (220, 52) in all five pictures from 9.904 to 9.916 G. Enhanced shows it in the paired sample. VGAME `9F46` calls `B5DC` to project the weapon and `9F20` calls `B171` with size 6, unlocked, pen 11h. The ring probe confirmed slot 2's box shape and the return at `9F23`. Turning off only `F117_WIDE_BOX_PRECISE` restored the box in all three control pictures. The coarse projection wrapped the north offset to about −32,300 map units. The precise copy instead used +33,300 and gave the point positive depth, behind the eye. The precise box now wraps both horizontal offsets in scene units, retaining the original signed 16-bit range and all five fractional bits.
  The corrected default and fast replays show the box in all five pictures, with the fine projection within about one game pixel of the Original's centre. Both builds and the interpreter end at the same clock and machine hash, `ccf253edf9644cd9` at 9,916,388,843. Eight regression pictures of the previously approved 14.09–14.114 G missile hit are byte-identical to the pre-fix build. Picture: `Desktop/ONShots/20261204-r83-landing-weapon-box-before-after.png`.

## Coverage summary and what is not covered (4 December 2026)

Covered by comparison or reading: the cockpit view in 4:3 and wide at the Original settings (seven flights, 74 pictures, tolerant mask); every Draw distance (nothing lost); hardware drawing
against the exact compositor (one sample per flight, 0 regions); outside views and zoom (staged with key records); pause (Alt+P: 0 regions in 3 pictures, but the pause engaged only after the first of
them, likely); the widescreen margins (turned-view method, 8 moments); the non-flight screens (pixel-identical); the project's depth allowances (listed; the lights against hangars and the 3% rule were
measured, R73).

**Fresh route coverage.** Eleven silent recordings in `D:/F117A-Scratch-Files/r72-recordings-20261204`. The manifest records input-log hashes, actual program transitions and world identities. The eight new theatre flights use KO (Korea), VN (Vietnam), CU (Central America), NC (North Cape), CE (Central Europe), ME (Middle East), PG (Persian Gulf) and KU (Kuwait). The extra Central America recording toggles Alt+N during training, and two Libya recordings reach the mission end via different routes. The 41 sample clocks were selected from the measured VGAME and END transitions. At each clock `renderer_audit.py --seeked` paired wide Remastered with both the Original and Enhanced. All 82 paired captures agreed on machine state. Reports and raw pictures are in `D:/F117A-Scratch-Files/r72-coverage-20261204`.

- **Theatre centres.** Across the 24 theatre pictures, the Enhanced-to-Remastered comparison flagged six small areas (51 output pixels) across four gun-burst pictures. The corresponding Original shows the cannon line in Korea. VGAME `9EFA`, `A200` and `A233` project the tracer endpoints, and MGRAPHIC `125C` cycles their palette. The small differences are likely the existing fine tracer and palette work (A7, R59). Other Original-to-fine differences include the HUD pitch ticks and the timed BAY lamp. VGAME `D378` uses the bay bit and the alternating `[3D8E]&1` for that draw. Seven pictures have the lamp's upper edge in the comparison, and the two fine modes agree there.
- **Runway and coastline.** The older set's twelve runway regions were revisited against the Original at 2.100 and 4.100 G. The wide and native views contain the same runway, canopy and hangars. The sampled horizon differs by about 0.44 game pixel. VGAME `1450` uses an integer horizon, while `band_state.c` computes the owner-approved smooth bands. At 2.100 G the fine compositor is between scene clocks 2,091,223,250 and 2,095,223,124. The HUD and terrain shifts are likely consequences of this scene timing and the smooth projection. At Libya startup both stock views show a thin sea strip at x279–318, y54–59 where Remastered shows land. This is likely the owner-approved minimum-height and rounding correction (R24). The old guard issue with the runway's own lines is separately proven under A10.
- **Day and night.** Training Alt+N flips `[368A]` and sets `[43DC]`; `4E5F` updates the palette and `1450` draws the sky. Before and after the 3,496,656,684 toggle, the same sky ROI in Original and Enhanced has median RGB (16, 24, 44) and (32, 170, 247); Remastered has (16, 25, 45) and (25, 166, 249). This is consistent with the approved smooth sky (R6). The actual night sample also passed the left/right turned checks below.
- **Mission boundaries.** Both Libya recordings match across all three presentations immediately before VGAME and at both selected END clocks. At 2,334,684,082 Original and Enhanced show the unfinished first cockpit, while Remastered holds the loading picture (R53/R67). By 2,364,676,712 Remastered presents the wide cockpit. The crash found the stale-scene clear fixed in A11. The other route reached END without that stale-scene result at the sampled boundary.
- **Limits.** Precipitation remains untested. Keyword checks of source and installed asset names
  found no weather selector or rain/snow asset. The [MicroProse manual's controls](https://steamcdn-a.akamaihd.net/steam/apps/328920/manuals/Manual.pdf#page=177)
  describe the training day/night toggle, and the matched palette and horizon
  paths account for that measured transition. The manual, matched control
  paths and sampled theatre routes yielded no precipitation trigger or clock
  to replay. On 4 December the matched code (every code byte, P2v3 100%) has
no routine or comment naming weather, rain, snow, cloud or visibility, and a
string search of every installed file found none either (packed files may
hide text). The game likely has no precipitation to draw; the blocker is that
no such state exists to stage. The exterior tracer is covered by A2. No measured native turned view put a live exterior smoke puff or blast into the matching margin, so their fine margin pictures remain unverified. A3's measured opt-in flicker has its own result. A8 is settled by the owner's draw-distance decision.

## The widescreen margins (4 December 2026)

`tools/margin_turned.py` (the turned-view method of `wide-margin-audit.md`, now at any picture scale): a Remastered wide picture, and the same moment with the render copy's pilot turned by 4551
units (about 25 degrees) left and right (`F117_TURN_VIEW`, `F117_VIEW_LOG=1`), so the middle of the turned picture is the game's own drawing of what the wide picture shows in its margin. Margin
blocks of 12 x 12 game pixels are compared by median. Seven flights, 8 moments (late 6.1 and 10 G, long2 3.1 and 13.1 G, busy 3.1 G, airair 7.6 G, runway 3 G), both sides: **14 of 15 margins
differ in at most 2 of 6 to 28 blocks; 0 terrain, model or building missing or extra in any margin.** The blocks that differ are coast bands a few game pixels thick (the runway's left margin:
9 of 17 blocks, the same thin sea band in both pictures with its edge in a slightly different place) and one sky band at the extreme right edge, as in November. Limits: the turned picture covers
about half of each margin, medians do not see lights or thin lines, and the HUD's flat things have their own checks (R42, R43, R59 to R61).

The fresh recordings add 18 sides (the eight theatres and Central America at night), 303 comparable blocks. Sixteen sides match all blocks. Central Europe and Middle East each have one differing left block near the sloped horizon visible in both pictures. Fine edge placement and cockpit HUD pixels in the turned projection are likely contributors. The night sample at 3,406,656,684 matches all 44 blocks. Separate ordinary wide captures preserve the full picture, and the A2 burst checks the thin right-margin lines that the block statistic misses.

## Gate result (4 December 2026, build of 00:00)

`private/step6/gate.sh gate_final`: GATE-PASS in 43 minutes. Game state at 4.8 G equals the interpreter's in both builds; the six picture guards are identical (901 checksums each); 3,481 live GPU pictures at each distance, 0 pixels differ; CPU and GPU shots 0 differ; host acceptance 12 of 12; `func_lockstep` 2,600 routines, 0 mismatching; 805 and 56 other tests passed. The opt-in fast path's flicker scanner still flags regions (A3) and is reported as a note.

### A10 picture guard baselines

The isolated run `codex_r72_a10_0d9f97e_retry_20261204` failed the four picture-guard arms. CPU and exact GPU streams agreed at all three distances with far aircraft on and off. All other verdict checks passed: interpreter parity at Near and Maximum (`0e01e124b129d6d3`), 3,481 live pictures at each distance with zero differing pixels, two identical CPU/GPU screenshots, 12 host checks, 2,600 matched routines with zero state mismatches, and 805 + 56 CTest checks.

`private/step6/r72_a10_probe_20261204` isolates the change. Replacing only the exact stroke shader with the one built from `07b9484` reproduced all 901 Near checksums from the A9 gate. The A10 shader reproduced all 901 from the isolated run. Eight sampled changed pictures differ by 1 to 6 pixels each around the same strip of lit level scenery. The far-aircraft-on baseline still held A9. The far-aircraft-off baseline disagreed at all 901 clocks. Unsetting the three gate scenery settings reproduced its first three fixed-cadence Near checksums, so it was likely regenerated outside the gate environment. Both baselines were backed up and regenerated from the independently matching CPU/GPU streams under `gate_env.sh`.

`private/step6/gate.sh codex_r72_a10_exact_baselines_20261204` gave **GATE-PASS** at 16:41 on the 15:04 A10 build (`0d9f97e`). The standalone `ctest -E func_lockstep` passed 861 tests. The corrected full gate matched all 901 checksums in each of 12 streams, kept the same interpreter hashes and pixel checks, passed all 12 host scenarios and reported zero lockstep mismatches. It ended with no stray game process. All 31 ONTests runtime files match the tested build byte for byte. The opt-in scanner is a separate measurement.

### Final R72 gate

`private/step6/gate.sh codex_r72_final_20261204` gave **GATE-PASS** at 17:57 on the 17:25:37 build. It ran with the game hidden, dummy audio, and no outside replays or stray game processes. The state guard matched the interpreter at Near and Maximum (`0e01e124b129d6d3` at 4.8 G). All 12 guard streams matched the corrected A10 baselines, 901 checksums each. No further baseline changed. CPU and exact GPU agreed on 3,481 live pictures at each distance and on both 4,608 × 1,800 screenshots. All 12 host acceptance scenarios passed. Lockstep compared 5,615,865 states in 2,600 routines with zero mismatches. The gated CTest runs passed 805 and 56 tests, and the standalone `ctest -E func_lockstep` passed 861.

The executable SHA-256 is `69CD0137E1DE6C75FC11400BCCE9291B1B52A0C8B59D246B90DF529AB5973E2D`. All 31 ONTests runtime files were verified by hash against the passing build. Its executable was the only file that needed updating.

### Closeout

The resumed audit fixed three renderer causes (A2, A11 and A12) and one comparison-tool cause (R80). The A10 baseline corrections are recorded above. The sampled native mission screens match the Original, the initial cockpit hold follows R53/R67, and A8 follows the owner's reach decision. The A3 optical mismatch remains open: the two paths can show different scene steps or coverage at the same capture clock, and the scanner evidence does not isolate a responsible draw call. Fine exterior puffs and blast need a live turned-view sample at the same effect position. Precipitation needs an identifiable guest weather condition and a repeatable recording. Those are the remaining comparison limits.

### A3 follow-up on `651c46d`

The 2.25 G late-flight window captured 24 distinct pictures per mode and flagged one region, half-size x 192–207 and y 208–271. The worst picture was at clock 2,251,009,635, with 104 A-B-A events in the region over the window and zero on the default path. Comparing the fast path with default pictures two capture frames (2,000,000 clocks) earlier yielded 19 of 19 pixel-identical crops. At zero offset, two crops matched and 2,568 pixels differed across the same 19 comparisons. The picture-step log shows the fast path displaying steps 298–299 at the peak while the same-clock default picture uses steps 299–300. This late-flight flag is attributable to timing in the capture comparison. This timing result is specific to the 2.25 G crop. The fresh scan completed its
seven windows with 168 distinct pictures per mode. It returned a flag and
listed 23 A-B-A crops, eight steady texture regions and one 69-block patch at
the 14.10 G hit (14,108,040,637). The 8.10 G window found 51 A-B-A regions
before the output cap. Comparing by scene pair and closest interpolation
fraction retained differences. At 7.10 G, 23 of 24 pictures had the same
scene pair and neither flagged crop gave a byte-identical match. At the
worst picture the remaining crops differed by 256 and 315 pixels with
an interpolation fraction delta of 0.0171. This pairs scene steps while
leaving a small timing difference. The exact-raster controls and cause of
the non-phase differences are pending. These checks are separate from the
default gate. See `private/step6/remaining_a3_651c46d_20261204.txt` and
`remaining_a3_scene_pairs.txt`.

A separate 7.10 G seeked control captured 24 pictures in each of four modes
(default and Stage 2 plus pipeline, each with exact and hardware raster).
The flagged areas contain HUD target boxes around moving model silhouettes.
Across each raster toggle, all 24 scene endpoints and interpolation
fractions matched, and the two crops changed by zero and three pixels total.
The two A-B-A counts were 0 and 30 on the default path, and 96 and 106 on
Stage 2 plus pipeline, independent of raster mode. All 24 Stage 2 trace
records used the intended interval. Pairing the fast crop with the
default two captures earlier reduced the interpolation delta to 0.0084–0.0167,
yet 21 of 21 same-endpoint pairs still differed in each crop. These controls
isolate the 7.10 G change to the Stage 2 plus pipeline path. See
`private/step6/remaining_a3_controls_results.txt`.

**Cause found and fixed (R86).** Two more Stage 2 controls each removed the
change: `F117_STAGE2_TARGET_VIEW=0` (A-B-A 0 and 12) and
`F117_HUD_MARKERS_SCENE=0` (0 and 9). Stage 2 placed the scenery exactly
where the default path does (best whole-frame shift 0, 0 at four pictures),
but the HUD target box around the A9DD ground target sat 7–8 half-size
pixels left and 1–2 up. `F117_MARKER_AUDIT` showed the target-view marker
1.53–1.69 game pixels left and 0.41–0.50 up of the fine point the default
path records. VGAME `B5DC` places its point at `(x << 8) / z + 0A0h` and
`34h` (3Ch zoomed), measuring altitude from `[2DF4]`
(`vgame_camera_effect_point`). `interp_project_markers` used the model
origin `[8602]/[8604]` (159, 52), no half-pixel, and the scene eye `[B788]`,
which the forward view sets to `[2DF4] + 18h` (VGAME `2FDE`). It now uses
B5DC's origin and altitude. Over 184 audited markers the target-view point
is within 0.13 game pixel of the default's (mean 0.0005). The rerun 7.10 G
window has A-B-A 0 and 9 (was 96 and 106), and the box follows the controls'
track. The target view is only switched on by the opt-in fast-path scripts, so
the default picture is unchanged. Picture
`Desktop/ONShots/20261204-a3-fastpath-target-box-before-after.png` (Original at
7.100 G with the same replay settings). Evidence in
`D:/F117A-Scratch-Files/a3-fix-cmp` and `a3-marker-audit-*`.

At the 14.10 G hit, the flagged fast frame at 14,108,040,637 uses scene steps
3308–3309 at fraction 0.1254. The default two captures earlier uses those steps
at 0.1262. In the 432 × 80 half-size patch the pair still differs by 25,615
pixels (16,988 at the same capture clock). Pair timing alone does not clear
this hit flag.

The historical Stage 2 pipeline access violation (0xC0000005) had no captured fault
address or replay clock. Six hidden 4K trials on `651c46d` replayed `full_cycle`
from 2.241 G, crossed VGAME entry at 2,326,676,500 and stopped at 2.5 G with
hash `798a8252bfa0d64a`. Pipeline, Stage 2 and hardware raster were enabled.
Three trials used fixed replay cadence and three used variable cadence. All
six exited with code zero. The fault remains unreproduced. The note first appears in the 3 December handoff without a date; the only recorded Stage 2 pipeline crashes are the two threading defects found with `F117_CRASH_TRACE` and fixed on 15 November (main-thread compose beside the setup thread, and an in-flight GPU buffer set). It is closed as likely one of those (owner, 4 December). Evidence is in
`private/step6/remaining-mission-start-9kd2ythv`.


### Exterior smoke follow-up on `651c46d`

A staged Vietnam replay sets the smoke source and lets VGAME's trail routine
at `48B8` emit the puffs. Its trail loop projects at `9A04`, rejects out-of-range
depth at `9A0E` and `9A15`, and queues the sprite at `9A6A`. The game draws it
through `1AE9`. The source injection is recorded in the diagnostic logs.
The 3.701 and 3.704 G clocks were chosen from measured puffs at x −22 to −23,
y 162–163, sizes 1–3. At both clocks the seeked tool captured Original, Enhanced
and wide Remastered. The tool compared the common centre. A separate 3.701 G
control suppressed only the wide puff overlay. The pictures used the same
scene endpoints and fraction and the same guest hash. Turning the overlay off
removed exactly 36 output pixels (a 6 × 6 box at x 91–96, y 486–491).

The turned render copy used a heading offset of −4551 angle units and
the same scene endpoints, fraction and guest hash. Its expected puff
projects near x 111, y 151. That footprint remained terrain-coloured with
the wide overlay disabled. Forcing the overlay over the native picture
added 18 pixels there. The clean run without smoke also advanced the guest
on different clocks and cannot serve as a pixel-exact native control. This
establishes the margin overlay's footprint and a difference from the turned
copy. It still needs a native draw trace to tell whether the game's sprite
was culled or the fine compositor lost it. Evidence is in
`private/step6/remaining-puff-controls` and `remaining-puff-*-compare`.

Follow-up the same evening, with temporary probes since removed. A hook on
VGAME `1AE9` in the turned copy logged 452 sprite draws, among them the
expected puffs at x 111, y 151–152 with sizes 1 and 2 in the frame the picture
uses, so the game does not cull them. The margin overlay's decode, the
drawlist's `scaled_sprite` and the matched MGRAPHIC `0C95` blitter use the same
start values, error terms and source advances, so the overlay's two pixels
(colours 74 and 75 at x 111, y 150–151) are what the blitter would paint. With
CPU composition, the drawlist page's last writes at those pixels carry span,
coarse-HUD and unheld-blit tags and finally the band tag 242; no
`DT_SPRITE_RLE` write reaches them. The whole replay window delivered no `W`
(scaled sprite) record to `scaled_sprite` at all, live picture included. The
matched `compose_draw_sprite` (`1AE9`) passes the sprite to the graphics thunk
at `1E42:0188`; why that call yields no `W` record is not yet traced. Remastered's own fine puff path
(`fx_precise`, `rerun.c`) covers only views without `[C0A6]` bit 7, and this
sample is an outside view. The likely consequence is that Remastered draws no
game puff inside the 4:3 area of outside views, while the margin overlay does.
**Blocker:** an on-screen outside-view puff sample to compare with the
Original. Emitting at the aircraft (`F117_EMIT_PUFFS=3635000000:37BC0:0:0`)
put no visible puff in either picture at 3.701 G
(`D:/F117A-Scratch-Files/puff-onscreen-*`).

5 December: the observer at the scaled graphics driver emits `W`. The fine
HUD overlay also treated every `W` as the cockpit map marks record, and the
render copy rebuilt any `W` tag with interpolated map data. Giving map marks
their own `w` tag removes both collisions. `presentation_driver_branches`
now exercises the matched scaled sprite driver with the map triangle enabled
at scale 3 and compares the original destination bytes. The map marker test
also passes. The staged outside-view sample still needs a visible puff to
confirm that the thunk reaches the observer with the game's smoke arguments.
The frozen build's Vietnam control merged Shift+F2 into `airair_type5` and
staged a source at depth −500. The 32 Original captures from 3.700 to
3.737 G were pixel-identical with that source enabled and disabled. The
comparison still has no on-screen puff to follow. See `r87-exterior` in
`private/renderer-bench/goal-probe-a78baa42`.

Later on 5 December, camera snapshots let the fixture stage three puffs
inside the native picture using `F117_POKE` in the guest's trail table.
The game projects, queues and draws the sprites. With `F117_WIDE_PUFFS=0`,
Original and the frozen Remastered build both show the puffs in the 4:3
chase view (3,702,300,007) and the widescreen side view (3,702,300,039).
At the latter clock, the three colours cover 286 pixels in the original
picture and 4,576 pixels at scale 4. The 17:25 build falls back to a
320 × 200 picture while those puffs are visible, so it still shows smoke
but loses the fine picture. In the widescreen side view it falls back in
12 of 25 sampled frames. Changing only `F117_MAP_TRIANGLE=0` on that executable
keeps all 25 frames at 1,920 × 800 and preserves the staged run's guest hash
`f557c3716a2a9fcf`. The frozen build with the map overlay enabled also keeps
all 25 frames widescreen and draws the smoke within the centre. The exterior
comparison is staged. A recording with naturally emitted exterior smoke
remains untested. See `private/renderer-bench/owner-r70-r76/r87`
and `Desktop/ONShots/20261205-r87-side-view-staged-smoke.png`.

## R70 and R76 owner comparisons on 5 December

**R70.** Original, the 13:00 archived build, and the frozen build were
replayed from `session-20261203-131708`. Desktop/ONShots contains three
matched clocks around 13.2 G, when the radar ring is red. At 13,208,000,001
the old Remastered picture shows the thick overlapping traces by the
shore. The new picture draws one ring across it. The archived image
before R70 has 1,548 red pixels in the same ring crop, and the frozen
build has 847. Original also shows a doubled outline. The yellow arc in the same flight is recorded in Desktop/ONShots/20261205-r70-yellow-arc-before-after.png at 7,544,000,001, 7,552,000,001 and 7,568,000,001. Original has irregular and sometimes separated strokes, archived Remastered has large gaps over the sea, and current Remastered draws a single smooth arc up to the map boundary. R70 remains open for visual fidelity.

**R76.** At 9,910,388,848 in the Libya landing recording, Original and
current Enhanced draw the yellow weapon-in-flight box at the right of
the HUD. The archived 16:39 build's Enhanced picture has no yellow box
in the same crop. `Desktop/ONShots/20261205-r76-weapon-box-before-after.png`
shows the three frames and their HUD crops.

## R75 and R89 owner comparisons on 5 December

**R75.** Original VGAME `983E` projects the aircraft through `B5DC` at
`9BDF`, sets white 15 at `9B16`, and issues the one-pixel draw at `9B2C`.
The owner was comparing an A4 picture, taken before A9. At 13,604,000,000
on `long2`, the Original has a white pixel around VGA (178, 75). The
pre-A4 Remastered picture has a 9 × 9 output block. The R88 build preserves
the dot in 4:3 Maximum with A9, as a 3 × 4 output footprint near VGA
(179, 75) at scale 9. The render trace records unit 2 at (178, 74) with
projected model width about 0.37 VGA pixel. See the three matched pictures
in `Desktop/ONShots/20261205-r75-4x3-maximum-matched-clock.png`.
The frozen build reproduces the R88 picture pixel for pixel. Setting
`F117_AIR_REACH_DOT=0` at the same clock removes exactly those 12 pixels
(x 1609–1611, y 670–673), with zero other differences and final guest hash
`8e628d183b0539e3` in both runs.

**R89.** The matched VGAME scene path (`983E`, `D87C`) produces the native
view before the host can draw its extended scene. In the old first start,
the trace shows a wide live composite at 867,010,002 and the loading screen
releases at 872,010,002. The first render copy builds at 876,010,002 and
reaches the display at 877,010,002. The horizon gains 12,118 changed output
pixels between 875,010,002 and 877,010,002. The second start changes about
12,114 pixels between 3,532,021,322 and 3,534,021,322. The Original is
pixel-identical across both pairs of clocks.

The startup hold now waits for a copy when the draw distance extends beyond
Original, with the existing timeout retained. At 875,010,002 and
3,532,021,322 it still presents the 320 × 200 loading screen. At
877,010,002 and 3,534,021,322 it presents the 3840 × 1800 full flight
picture with identical horizon pixels to the previous full-copy picture at
that clock. Evidence is in `Desktop/ONShots/20261205-r89-mission-start-matched-clocks.png`
and `private/renderer-bench/goal-probe-a78baa42`. The before trace also sees
a short fallback later in the first mission, around 971 million clocks,
when the prepared copy briefly goes missing. The final build's repeat
also has no prepared copy at 969,010,044 and 970,010,044, and produces
one again at 971,010,044. That in-flight fallback remains open.

## Runway picture guard repro on 5 December

The 4 December short repro omitted `private/step6/gate_env.sh`. That file pins
`F117_FAR_WIDE_ACROSS=0`, `F117_FAR_WIDE_UP=100` and
`F117_WIDE_UP_ALLOW=0`. These settings affect the extra scenery draw cone.
The normal gate already sources that file.

At clock 3,900,016,397 the archived 17:25 ONTests executable gave the Near
baseline hash `1ac75450abab3eab` with the pins. The R88 executable gave that
same hash, and both pinned `F117_PRESENT_SHOTS` files have SHA-256
`244220200c0195efa7471982eedc1abbec2f00299fd37c33ee0bc8d96e425e36`.
Without the pins, the archived executable's capture differed at 107 of
768,000 pixels, spanning rows 190 through 233. The 4 December A10 ambient
control recorded the unpinned hash `f63f1a1be064c3fb`. The baseline is
unchanged. The final isolated `gate_20261205_goal_a78baa42` returned
**GATE-PASS** at 01:58 on the 5 December build
(`C73DF04D2D7D7F5D59DD7EA271FB3C603BEA984842035943BF0F97B987F66E13`
SHA-256). All 12 streams matched 901 checksums each. The three live runs
matched 3,481 pictures each and both 4,608 × 1,800 CPU/GPU screenshots
matched pixel for pixel. The Near and Maximum state hashes were
`dd47aec12ff0547b`. All 12 host scenarios, 805 + 57 CTests, and sharded
lockstep passed. The gate took 32 minutes for stage 1 and eight for stage 2.
All 33 runtime files in Desktop/ONTests were verified against the frozen
manifest by SHA-256, with details in `ontests-verified.json` under
`private/renderer-bench/goal-probe-a78baa42`.

### Final opt-in A3 scan on 5 December

The same run used `GATE_SCAN=1`, collecting 168 distinct pictures per
mode across the seven windows. The fast path flagged regions. Its result
is reported separately from the default gate. Captures are in
`D:/F117A-Scratch-Files/flicker/gate.uoLXnsnD`. The per-crop same-clock,
nearest-clock and closest same-endpoint comparisons are in
`private/renderer-bench/goal-probe-a78baa42/a3-trace-final.txt`.

| Window | Trace |
| --- | --- |
| Late, 2.25 G | The one hangar flag at 2,251,009,635 reproduces the prior capture phase issue. Both full pictures have byte-identical counterparts in the archived scan where the two-frame control aligned the crop. |
| Air-air, 6.10 G | Two flags. The closest captured same-endpoint pairs still differ at 25 and 32 pixels. The interpolation differences are 0.2500 and 0.0167 respectively. |
| Air-air, 6.60 G | Two transient flags and eight steady texture regions. For the largest texture box, pairing endpoints 3165–3166 at fractions 0.016864 and 0.000638 reduces 4,096 changed pixels to 3,355. |
| Air-air, 7.10 and 7.60 G | Zero regions at both windows. The R86 target-marker fix still holds. |
| Air-air, 8.10 G | The scanner found 51 regions before its output cap. At the main peak, fast shows steps 4496–4497 and default shows 4497–4498. Default has no 4496–4497 picture within the window. Prior pair-aligned crops show remaining differences. Terrain and HUD coverage are likely contributors and still need an exact-phase control. |
| Long2, 14.10 G | The scanner found 21 regions before its output cap. The 69-block patch again occurs at 14,108,040,637 near the missile hit. At fast/default fractions 0.125419/0.126208 of the same steps (3308–3309), 25,651 crop pixels still differ. Prior matched tracing identifies missile model 15; the remaining difference is likely in the fast path's geometry or coverage, with the responsible draw unresolved. |

#### Long2 exact-phase control on the copy-worker candidate

The isolated one-window scanner captured 24 distinct pictures per path with
fixed replay cadence. Menu 3 set `F117_PIPELINE=0 F117_STAGE2_DELAY=0
F117_COPY_THREAD=2` so both paths could show the same steps and blend
fraction at the same clock. The Stage 2 trace confirms a real blend using
the displayed fraction. Its clock names the job planned one frame before it
is shown. This control changes how the hit's late palette is sampled, so it
does not establish flash parity for the pipelined path.

For steps 3308–3309 at fraction 0.126208 (14,106,040,637), the old half-size
crop `(0,240)–(432,320)` is identical and 447 pixels differ in the full
picture. At 0.623073 (14,108,040,637), 123 pixels differ in that crop and
10,131 differ across the picture. At this clock and the next, the same three
pure-red colour substitutions account for 3,389 changed pixels apiece,
mostly near the bottom of the picture. Palette phase is a likely contributor
to those differences. The scanner flagged 8 regions with its
output cap. The old large patch is absent in this control, while differences
at matched phases persist. Captures, crop sheets and projectile traces are
in `D:/F117A-Scratch-Files/r39-20261205-marker-handoff/a3-long2-aligned`.
The follow-up kept the pipeline on for both paths and left the fast path's
late flash palette enabled. All 24 displayed scene-step pairs and fractions
matched. The scanner found 21 regions before capping the report at eight.
At 14,100,040,637, 253,063 of 258,200 differing pixels change from RGB
`255,85,85` to `255,255,85`. At 14,107,040,637, 40,947 of 42,570 change
from `170,0,0` to `255,85,85`. These are the known colours of DAC entry 0Dh
in the matched R52 hit trace. The large patch survives phase alignment when
the fast path uses the late palette. There are smaller differences outside
the flash. Evidence is in
`D:/F117A-Scratch-Files/r39-20261205-marker-handoff/a3-long2-pipeline-aligned`.

Original was then captured at the same fixed replay clocks from
14,094,040,637 through 14,125,040,637. For all 24 tested pictures, the
shipped default and the fast path with the late palette have the same
dominant flash colour. Both match Original sampled one 60 Hz frame earlier
(1,000,000 guest clocks). The pipelined reference matches Original two frames
earlier. The large colour difference in the phase-aligned scan therefore
compares two different DAC sample times. The shipped-default comparison uses
the one-worker pictures in `a3-long2-aligned/m1`. The Original pictures are
in `a3-long2-original` in the same benchmark root.

With only `F117_STAGE2_HIT_PALETTE=0` changed, all 24 captures still show
the same scene-step pairs and fractions. The pipelined reference pictures
are byte-identical across both runs. The one-switch control removes all
844,190 substitutions among the three solid flash colours. Changed pixels
in the old crop fall from 229,781 to 2,693 across the window. The scanner
finds 18 regions, down from 21, with residual coverage and other colour
differences still open. The largest remaining region at 14,114,040,637
includes a HUD outline, horizon lights and a shoreline. With the diagnostic
setting, the fast path matches the pipelined reference's two-frame-old flash
colour on 24 of 24 pictures. Keep late DAC sampling to
preserve the shipped default's flash phase while moving setup off stage B.
The captures are in `a3-long2-pipeline-plan-palette`. The pixel counts are
in `private/renderer-bench/goal-probe-a78baa42/a3-long2-palette-rollup.txt`.

#### A3 repeat on the frozen R39 build

`gate_20261205_r39_flash` ran with `GATE_SCAN=1` on the 19:08 build.
It captured 24 pictures per mode in all seven windows. At 2,251,009,635
both full pictures are byte-identical to the prior scan, including the
known hangar phase difference. Air-air flagged the same regions at
6.10, 6.60 and 8.10 G, with 7.10 and 7.60 G clear. The 8.10 G peak still
compares steps 4496–4497 with 4497–4498. Terrain and HUD coverage remain
likely contributors after the earlier phase controls.

Long2 flags the same 69-block patch at 14,108,040,637. Both menus show
steps 3308–3309 at their previous fractions, 0.125419 and 0.623073.
The nearest frame with the same endpoints (fraction 0.126208) still differs
by 25,675 pixels in the patch. The earlier exact-phase control traces the
large colour component to the late DAC sample. The uncapped count rose
from 21 to 26 regions. Eleven blocks crossed the fast path's event cutoff
and one cleared. The reference cutoff did not cause the increase. None of
the 176 alternating pixel events in the newly flagged blocks used only
the three solid flash colours. Most common triples alternate between
black and shades of pale yellow. Edge coverage is a likely contributor.
The specific draws still need a matched trace. Counts are in
`private/renderer-bench/goal-probe-a78baa42/a3-r39-flash-uncapped.txt`.
The scan used the menu's existing late-palette setup. The new early-raster
switch was checked in separate same-phase captures in the compositor audit.
See `D:/F117A-Scratch-Files/flicker/gate.c5DUS1HA` and the gate's
`scanner.txt` for the raw frames and crop reports.

#### R39 checkpoint gate verdict

The isolated run ended in `GATE-PASS` at 19:50. All 12 guard streams
matched 901 checksums, all three live checks matched 3,481 pictures,
both CPU/GPU screenshots matched, and all 12 host scenarios passed.
All 862 non-lockstep CTests within the gate and all 5,615,865 sharded
lockstep comparisons passed. Both engines returned `dd47aec12ff0547b`
at Near and Maximum. Desktop/ONTests verified all 33 runtime files.
Executable SHA-256 is
`B32E1865B375062F54191865F6FD0422D5B181591F712CA341B3660F631EEAEF`.
The gate preserved the default baseline files. The A3 flags remain open.
The per-crop step and blend checks are in
`private/renderer-bench/goal-probe-a78baa42/a3-trace-r39-flash.txt`.

#### Exact-phase A3 traces and final 6 December scan

Running menu 3 with `F117_PIPELINE=0 F117_STAGE2_DELAY=0 F117_COPY_THREAD=2`
under `F117_REPLAY_FIXED_CADENCE=1` (`D:/F117A-Scratch-Files/r39-step3-a3`)
matched scene endpoints and blend fractions against menu 1 across the
remaining flagged windows:

- **`airair` 6.60 G:** `0` regions flagged (`menu 1` 10,165 events, `menu 3` 2,671; all 8 `TEXTURE` and 2 transient regions from the lagged scan disappeared at matched phase).
- **`airair` 6.10 G:** reduced to `1` region (`1072,144-1120,160`; `menu 3` 36 events, `menu 1` 5; worst picture 11 at `6,101,650,000`), where both menus step the dark horizon ridge with a one-frame offset (`m3[11] == m1[12]`).
- **`airair` 8.10 G:** dropped from 51 lagged regions to `4` regions (`menu 1` 5,193 events, `menu 3` 2,260): three follow a fast projectile dot moving left across sky (`304,288-336,304`, `432,336-448,352`, `512,368-528,384`); the fourth (`736,304-752,320`, picture 1 at `8,100,150,000`) traces via `F117_STAGE2_PATH_LOG=1` + `F117_REMASTER_PROBE_BOX=145,55,178,80` to an olive `model 4` (`1C2800`) polygon jumping between steps (`+11.3 X`, `+17.3 Y` game pixels across one frame), likely a mismatched `model 4` terrain pair in `remaster_stage2_pair`.
- **`long2` 14.10 G:** `0` `PATCH`, `0` `TEXTURE`, `15` regions (`8` flagged after report cap; `menu 1` 96,945 events, `menu 3` 93,490). The earlier pale-yellow blocks clear at matched phase; remaining peaks align with explosion-flash frames plus a 1-frame 1 px streak at `1408,448-1440,464` (picture 4, `14,104,000,000`). A standalone `F117_STAGE2_HIT_PALETTE=0` control matched `F117_STAGE2_HIT_PALETTE=1` with `0` pixel differences under `F117_PIPELINE=0`.

On 6 December, after rebuilding all targets with the five lossless
optimizations default-on and `g_rlive_base = ~0u`, `private/step6/gate.sh gate_20261206_r39_final`
passed alone (`GATE-PASS`; stage 1: 20 min, stage 2: 7 min; `f117a.exe` SHA-256
`0ED9A2D59B6E6A2BA0FE9724236A3AB74000446B3EED3AB1E619BCF133DF6A37`; 34/34 ONTests
runtime hashes matched). The separate opt-in `gate_scan.sh` (`private/step6/r39_final_a3_scan.txt`,
`D:/F117A-Scratch-Files/flicker/gate.FR0n17Ws`) exited `1` (`late: A-B-A region flagged`):
`late 2.25 G` flagged `1` region (`192,208-208,272`); `airair` flagged `2` (`6.10 G`),
`2` + `8 TEXTURE` (`6.60 G`), `0` (`7.10 G`), `0` (`7.60 G`), and `51` (`20` flagged at `8.10 G`);
`long2 14.10 G` flagged `25` (`9` flagged including the `69`-block `PATCH` at `14,108,040,637`).

Following the six R39 spike fixes (`build\f117a.exe` SHA-256
`1C4A2129F7ABE4858CC8EDA7E69DCC6A955ABA5E5E671AFFB6AFDD03FB96EF6B`),
`private/step6/gate.sh gate_20261206_r39_spikes` passed alone (`GATE-PASS`; stage 1: 20 min,
stage 2: 10 min; `dd47aec12ff0547b`; 12/12 guard streams `IDENTICAL`; 34/34 ONTests runtime
hashes matched). The separate opt-in `gate_scan.sh`
(`private/step6/r39_spikes_a3_scan.txt`, `D:/F117A-Scratch-Files/flicker/gate.UiyAgBAg`)
exited `1` (`late: A-B-A region flagged`): `late 2.25 G` flagged `1` region; `airair` flagged
`2` (`6.10 G`), `2` + `8 TEXTURE` (`6.60 G`), `0` (`7.10 G`), `0` (`7.60 G`), and `19` (`20`
flagged at `8.10 G`); `long2 14.10 G` flagged `21` (`9` flagged including the `69`-block
`PATCH` at `14,108,040,637`).

#### Widescreen banked-terrain `flat` unscale (`F117_FLAT_UNSCALE`) and 7 December gate

Reproduced green terrain patch flickering on `busy` (`session-20261015-203305`, `1.830–1.8355 G`
banked turn, matching the owner's `20-58-57.png` Tab shot): `src/present/remaster_scene.c` evaluated
the ground surface-normal `ux`/`ax`/`bx` cosines on X-squashed (`~0.75`) widescreen coordinates,
causing `flat`/`ground` to flip around ~45° bank. Added `F117_FLAT_UNSCALE=1` (default; `=0`
disables) multiplying `ux`, `ax`, and `bx` by `inv_sx = c1 / c0` so banked ground polygons remain
`flat = 1` without affecting unbanked baselines. Before/after comparison sheet saved for owner
review at `C:\Users\Tideg\Desktop\ONShots\20261206-busy-green-terrain-flicker-before-after.png`.

On `build\f117a.exe` SHA-256 `ABB61D00CDF255B9EADD46167302F08018E3075B6CD30A7838253974C4FAC277`,
all `24/24` 4K captures (`long2`, `late`, `busy`) remained byte-identical under both
`F117_FLAT_UNSCALE=0` and default `=1`, Quick CTest passed `42/42` (`6.85 s`), and all `63/63`
route parity pairs matched `IDENTICAL`. Isolated `private/step6/gate.sh gate_20261207_r39_final`
(with `F117_FLAT_UNSCALE=0` for the frozen Nov 2026 `runway` banked-turn guard frames `733..800` at
`4.632–4.699 G`, same precedent as `private/step6/gate_env.sh`) passed **`GATE-PASS`**
(`dd47aec12ff0547b`, 12/12 guard streams `IDENTICAL (901 checksums)`, live GPU vs CPU `0` diff
across 3,481×3 pictures, both `4608x1800` shots `0` diff, `12/12` host acceptance pass, 12-shard
`func_lockstep` `2,600` routines / `5,615,865` states / `0` mismatching, `805/805` + `57/57` CTest).
The separate opt-in `gate_scan.sh` (`private/step6/r39_final_a3_scan.txt`,
`D:/F117A-Scratch-Files/flicker/gate.vPn6wd41`, default `F117_FLAT_UNSCALE=1`) matched the prior A3
baseline (`late 2.25 G`: `1` region; `airair`: `2 / 2+8T / 0 / 0 / 19`, `20` flagged; `long2`: `24`,
`9` flagged including `69`-block `PATCH`).

Following the lossless GPU/CPU headroom pass (`build\f117a.exe` SHA-256
`84385B8BA140B15683871F36E0619E48336135CE9FF2B41A32D06BCBC2E98684`: fused `hw_resolve`,
point-light `edge` bbox scissor, dual-set all-PSO warmup, inline `s2_clamp32`, in-place Stage-2
blend, partial `gpu_trace_rec` init, and LSD radix pair sort), `580/580` `F117_STAGE2_PAIR_CHECK=1`
pairings matched (`0 differ`), `24/24` 4K captures remained byte-identical, `42/42` Quick CTest
passed, `63/63` route parity pairs matched `IDENTICAL`, isolated
`private/step6/gate.sh gate_20261207_lossless_opts` (`F117_FLAT_UNSCALE=0`) returned **`GATE-PASS`**
(`dd47aec12ff0547b`, `12/12` guard streams `IDENTICAL`, `3,481×3` live GPU vs CPU `0` diff,
`4608×1800` shots `0` diff, `12/12` host acceptance, `2,600` routines / `5,615,865` states / `0`
mismatching, `805/805` + `57/57` CTest), and `gate_scan.sh`
(`private/step6/r39_lossless_opts_a3_scan.txt`, `D:/F117A-Scratch-Files/flicker/gate.otXQrU2w`)
matched the prior A3 baseline (`late 2.25 G`: `1`; `airair`: `2 / 2+8T / 0 / 0 / 19`, `20` flagged;
`long2`: `22`, `9` flagged including `69`-block `PATCH`).
