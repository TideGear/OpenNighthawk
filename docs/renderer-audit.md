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
| Terrain objects in the margins | as above | widened cull | checked by the turned view (14 Nov); repeat |
| Lights against their building | the game paints in order | depth with a 1% and 3% allowance | open: allowances are the project's own (R73) |
| Lines against faces | painting order | decal rules | open |
| Far aircraft dots | `983E` 9B16: colour 15, one pixel, under 4,800 | overlay; past 4,800 an addition | colour fixed (R71); size, order open |
| Projectile dots | `983E` 9D39: colour 29h (slots 0-7) or 0Dh | overlay | read; no far projectile on our flights |
| Smoke puffs, blast, flare, wreck | `983E`, `9EFA`; wide-margin-audit | overlays | checked on staged runs (28 Nov) |
| Gun tracers, weapon box, HUD markers | `9EFA`; R59-R61 | precise overlays | checked (R59-R61) |
| Kind 25h+ marker sprites | `DC46`, `1B2E` | unknown | open |
| Other views (`C0A6`: side, rear, tracked, outside) | `2F9D` | unknown | open |
| Theatres, night, weather | per-theatre data | unknown | open: one theatre read |
| Draw distance at every value | game's reach at Original | settings | open |
| Other Remastered settings and combinations | - | settings | open |
| Hardware drawing, GPU default, CPU fallback agree | - | - | partly: hardware against default measured |
| Motion between steps, view changes, pause, start and end | - | in-between pictures | partly: R45, R64, R67 |
| Screens outside flight | game 2D | redrawn finer | open |

## The comparison check

`tools/renderer_audit.py` (built on `tools/remaster_diff.py`) replays each test flight twice, as Enhanced (the game's own drawing at the same
fineness) and as Remastered with every Remastered setting on its Original value and the 4:3 view, takes pictures at the same clocks at a fixed
cadence, and lists each region of the 3D view that differs clearly. Regions where the game draws sea and Remastered land are counted apart as
the intended shoreline correction. Runway flight (3 December, 1 G steps, `D:/F117A-Scratch-Files/audit1`): 4 pictures, 10 shoreline regions,
12 others (a one-row horizon placement across the width, light dots), not yet triaged. The other six flights have not run to the end: each
replays from the start, so a run of all six takes about an hour.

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
- **A2, outside views: tracers, puffs and blast (open, partly read).** `wide_dot_at_entry` skips the fine tracers (A203/A236), the weapon box
  (9F49) and the fine effects (9A04/A298) in any outside view. The weapon box is right to: its marker routine `B171` draws nothing while `[368C]`
  is 0, every outside view. The tracers (`9EFA` section 2), the blast (section 3) and the puffs (`983E`) run in every view, so in an outside
  view the margins miss them. A fix needs the camera as the eye (`B2B4`/`B77E`/`B788`, the 2F9D comment), the outside views' centre row 64h
  and the camera offset when the game's own copy is hidden; a first version is kept in `D:/F117A-Scratch-Files/rerun_a2_wip.c`, not yet proven.
  Proving it needs tracers in an outside view: the long flight's hit at 14.1 G has them (the copy projects A203, A236 and A298 there), so
  inject a real Shift+F2 press there (see A5). Staging a blast and puff with the 28 November pokes no longer works: the game state of that flight has
  changed (see the state hash below) and the copy stops drawing after those pokes.
  **A2 status (3 Dec, evening): not fixed, unproven.** A version that drew tracers, puffs and the blast in every view was built and tried on
  the long flight's hit with a real Shift+F2 press (`sess_hit`, clocks 14.01 to 14.07 G). The blast and text match the Original there with or
  without it (the game's own 2D page). The tracer overlay changes 162 to 387 pixels near a red missile model, but no picture shows what the Original
  draws at that place, so correctness could not be shown and the code was not shipped (kept in `D:/F117A-Scratch-Files/rerun_a2_wip.c`). Impact is
  small: outside views are rare in play and a tracer is a few pixels. To settle it, stage a gun burst in an outside view.
- **A3, the fast path flickers (opt-in, not the default; partly explained).** The renderer gate's scanner flags regions only in menu 3 (Stage 2 and
  the pipeline), and has done so since 26 November: late 2.25 G (1 region), airair 6.1 to 8.1 G (22), long2 14.1 G (9, the missile hit). In the
  saved report of 3 December, 15 of the 22 airair and long2 regions peak at the first picture of their 24-picture window and 3 at picture 3: the
  fast path's first pictures after a skip, before Stage 2 has two steps to pair, not a flicker in flight. Five regions peak mid-window (airair
  6.1 G picture 7, 6.6 G picture 2, 7.1 G picture 22 twice). Not yet looked at. The default (menu 1) path is unaffected.
- **A4, Remastered view 4:3 lost Draw distance and every fine overlay (fixed).** The render copy's hooks (far scenery past the game's reach,
  far aircraft, fine dots, tracers, effects, HUD markers) were installed only for a view wider than 4:3 (`if (pct > 100)` in `rerun.c`). With
  Remastered view 4:3, Draw distance Maximum and Original gave identical pictures (0 differing pixels, long flight 13.604 G). Now every
  Remastered copy gets the hooks (the margin widening stays wide-only); Maximum and Original differ by 17,338 pixels in 4:3, Enhanced is
  pixel-identical to before (its copies get no hooks: 0 calls), and the wide picture guards match all baselines. Picture:
  `Desktop/ONShots/20261203-194034-4x3-view-draw-distance-before-after.png`.
- **A5, outside-view camera (withdrawn).** Poking the view word to 84h showed the player's aircraft from a different angle in Enhanced and
  Remastered than in the Original. With a real Shift+F2 press (K records `2A 3C BC AA` inserted into a copy of the recording's `input.log`),
  all three presentations show the same camera and the aircraft in the same place (long flight, 13.700 G). The poke skips the game's own
  view-change handling; use key records, not pokes, to stage a view.
- **State hash: the old reference was wrong.** The renderer gate compared the replay's game state at 4.8 G with a 4 November build
  (`600306c77cb04481`). Today's build gives `0e01e124b129d6d3`. On the reference interpreter, the 29 November build and today's both give
  `0e01e124b129d6d3`; the 29 November build's translated code gave `600306c77cb04481`. So the translated code disagreed with the interpreter
  on this replay until matching work between 29 November and 3 December, and the gate's reference came from the disagreeing state. The state
  guard now compares each build with the interpreter (`tools/renderer_bench/guards.sh statehash`). The picture baselines were rewritten
  from the same run, with CPU and GPU identical in all six sets (`private/renderer-bench/baseline/README-20261203.txt`).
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
| 0.99 | `decal_hidden` | a line or light shows over its own object unless 1% behind |
| 0.97 | `decal_hidden`, `point_ps`, strokes mode 0 | a line or light is hidden by another object only where 3% behind (R73) |
| 0.95 | `sample_stroke_depth` | a line whose centre no face of its own object covers is hidden only where 5% behind (R38) |
| 0.99 | stroke competition | a light and a line of the same object tie within 1%; the light wins |
| `F117_DECAL_SIMPLE` (on) | strokes shader | skips the neighbourhood walk for lines (lights keep it since R73); about 216 of 8.3 million pixels |
| Far object order `fast` (off by default) | far scenery | cheaper sort; a few edge pixels |
| Hardware drawing (off by default) | `hw.hlsl` | a pixel here and there (measured in gpu-compositor.md) |
