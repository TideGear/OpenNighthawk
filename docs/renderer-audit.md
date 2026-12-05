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
- **A2, outside views: fine tracers, puffs and blast (investigating).** `wide_dot_at_entry` skips the fine tracers (A203/A236), the weapon box
  (9F49) and the fine effects (9A04/A298) in an outside view. The weapon marker `B171` draws nothing while `[368C]` is 0 in those views.
  The Original's tracers (`9EFA` section 2), blast (section 3) and puffs (`983E`) run in every view. The later shared path in `wide_dot_at_entry`
  already supplies integer-projected tracers to the margins via `wide_tracer_line`, as well as coarse effects. The open question is fine
  placement. The Original's projector `B5DC` uses the outside camera (`B2B4`/`B77E`/`B788`) and centre row 64h. A fine margin projection needs these
  and the camera offset when the game's own copy is hidden; a first version is kept in `D:/F117A-Scratch-Files/rerun_a2_wip.c`, not yet proven.
  Proving it needs tracers in an outside view: the long flight's hit at 14.1 G has them (the copy projects A203, A236 and A298 there), so
  inject a real Shift+F2 press there (see A5). Staging a blast and puff with the 28 November pokes no longer works: the game state of that flight has
  changed (see the state hash below) and the copy stops drawing after those pokes.
  **A2 status (3 Dec, evening): not fixed, unproven.** A version that drew tracers, puffs and the blast in every view was built and tried on
  the long flight's hit with a real Shift+F2 press (`sess_hit`, clocks 14.01 to 14.07 G). The blast and text match the Original there with or
  without it (the game's own 2D page). The tracer overlay changes 162 to 387 pixels near a red missile model, but no picture shows what the Original
  draws at that place, so correctness could not be shown and the code was not shipped (kept in `D:/F117A-Scratch-Files/rerun_a2_wip.c`). Impact is
  small: outside views are rare in play and a tracer is a few pixels. To settle it, stage a gun burst in an outside view.
- **A3, opt-in fast-path scanner (reported separately).** The saved A9 scan from `gate_final3/scanner.txt` compares menu 1 and menu 3 (Stage 2,
  pipeline and pre-HUD enabled), 24 fixed-cadence pictures per mode in seven windows. It lists 23 A-B-A regions, eight steady texture regions at
  airair 6.60 G and one patch at the long2 14.10 G missile hit. The A-B-A list is capped at eight entries per window. Fifteen listed peaks are at index
  1 (the first frame with both neighbours sampled), three at index 3 and five at indices 2, 7 or 22. The flights run continuously across windows,
  so a near-boundary peak alone gives no evidence of a fresh seek or Stage 2 warm-up. At 6.10 G the crop shows a moving HUD tick. Both paths show
  the moving dots in the two 6.60 G crops and the weapon box and missile in both 7.10 G crops. Both paths show the 14.10 G yellow missile flash with
  different coverage (69 blocks in one picture). The differences in flash coverage and horizon texture still lack a traced cause.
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
| 0.99 | `decal_hidden` | a line or light shows over its own object unless 1% behind |
| 0.97 | `decal_hidden`, `point_ps`, strokes mode 0 | a line or light is hidden by another object only where 3% behind (R73) |
| 0.95 | `sample_stroke_depth` | a line whose centre no face of its own object covers is hidden only where 5% behind (R38) |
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

## Coverage summary and what is not covered (4 December 2026)

Covered by comparison or reading: the cockpit view in 4:3 and wide at the Original settings (seven flights, 74 pictures, tolerant mask); every Draw distance (nothing lost); hardware drawing
against the exact compositor (one sample per flight, 0 regions); outside views and zoom (staged with key records); pause (Alt+P: 0 regions in 3 pictures, but the pause engaged only after the first of
them, likely); the widescreen margins (turned-view method, 8 moments); the non-flight screens (pixel-identical); the project's depth allowances (listed; the lights against hangars and the 3% rule were
measured, R73).

**Not covered, with the reason:**
- **Other theatres, times of day and weather.** The seven recordings fly Libya (runway, late, long1, long2, busy) and two route recordings (airair, secret). A new theatre or time of day needs a new
  recording (the 63 routes in `tools/routes` are not recorded as sessions; recording one takes the route's whole length). The scenery and model code is the same for all theatres; they differ by data
  tables, so a theatre-specific defect is possible but unlikely (likely, not tested).
- **A2, fine tracers, smoke and blast in the margins of outside views.** A fix was written and not shipped: no picture shows what the game draws there, and a gun burst in an outside view would have to be
  staged first. Impact: a few pixels in a rarely used view. Reported to the owner, not fixed.
- **A3, the opt-in fast path's flicker.** The scan compares 168 pictures per mode and is reported apart from the gate's verdict. See A3 above.
- **A8, the blinking lights on distant aircraft:** the owner's call (picture in ONShots).
- **Mission start and end** are covered by R53, R64, R67 and R68 and the host acceptance checks, not by this comparison.

## The widescreen margins (4 December 2026)

`tools/margin_turned.py` (the turned-view method of `wide-margin-audit.md`, now at any picture scale): a Remastered wide picture, and the same moment with the render copy's pilot turned by 4551
units (about 25 degrees) left and right (`F117_TURN_VIEW`, `F117_VIEW_LOG=1`), so the middle of the turned picture is the game's own drawing of what the wide picture shows in its margin. Margin
blocks of 12 x 12 game pixels are compared by median. Seven flights, 8 moments (late 6.1 and 10 G, long2 3.1 and 13.1 G, busy 3.1 G, airair 7.6 G, runway 3 G), both sides: **14 of 15 margins
differ in at most 2 of 6 to 28 blocks; 0 terrain, model or building missing or extra in any margin.** The blocks that differ are coast bands a few game pixels thick (the runway's left margin:
9 of 17 blocks, the same thin sea band in both pictures with its edge in a slightly different place) and one sky band at the extreme right edge, as in November. Limits: the turned picture covers
about half of each margin, medians do not see lights or thin lines, and the HUD's flat things have their own checks (R42, R43, R59 to R61).

## Gate result (4 December 2026, build of 00:00)

`private/step6/gate.sh gate_final`: GATE-PASS in 43 minutes. Game state at 4.8 G equals the interpreter's in both builds; the six picture guards are identical (901 checksums each); 3,481 live GPU pictures at each distance, 0 pixels differ; CPU and GPU shots 0 differ; host acceptance 12 of 12; `func_lockstep` 2,600 routines, 0 mismatching; 805 and 56 other tests passed. The opt-in fast path's flicker scanner still flags regions (A3) and is reported as a note.

### A10 picture guard baselines

The isolated run `codex_r72_a10_0d9f97e_retry_20261204` failed the four picture-guard arms. CPU and exact GPU streams agreed at all three distances with far aircraft on and off. All other verdict checks passed: interpreter parity at Near and Maximum (`0e01e124b129d6d3`), 3,481 live pictures at each distance with zero differing pixels, two identical CPU/GPU screenshots, 12 host checks, 2,600 matched routines with zero state mismatches, and 805 + 56 CTest checks.

`private/step6/r72_a10_probe_20261204` isolates the change. Replacing only the exact stroke shader with the one built from `07b9484` reproduced all 901 Near checksums from the A9 gate. The A10 shader reproduced all 901 from the isolated run. Eight sampled changed pictures differ by 1 to 6 pixels each around the same strip of lit level scenery. The far-aircraft-on baseline still held A9. The far-aircraft-off baseline disagreed at all 901 clocks. Unsetting the three gate scenery settings reproduced its first three fixed-cadence Near checksums, so it was likely regenerated outside the gate environment. Both baselines were backed up and regenerated from the independently matching CPU/GPU streams under `gate_env.sh`.

`private/step6/gate.sh codex_r72_a10_exact_baselines_20261204` gave **GATE-PASS** at 16:41 on the 15:04 A10 build (`0d9f97e`). The standalone `ctest -E func_lockstep` passed 861 tests. The corrected full gate matched all 901 checksums in each of 12 streams, kept the same interpreter hashes and pixel checks, passed all 12 host scenarios and reported zero lockstep mismatches. It ended with no stray game process. All 31 ONTests runtime files match the tested build byte for byte. The opt-in scanner is a separate measurement.
