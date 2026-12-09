# Remastered presentation (design)

How the Remastered renderer works and why. The state of the work is in [../handoff.md](../handoff.md), speed and the graphics card in [gpu-compositor.md](gpu-compositor.md), draw distance in
[scenery-distance.md](scenery-distance.md), and the Original and Enhanced presentations in [presentation.md](presentation.md). The dated findings, stage logs and early speed baselines
(`remaster-performance.md`) that used to be here are in git: `git log -- docs/remastered-design.md docs/remaster-performance.md`.

## What exists

- **Model geometry.** `src/present/scene_mesh.c` decodes a complete original model (parts, vertices, planes,
  edges, faces, conditions) from a model bank, independent of the guest. When this was written (29 October) it was a draft with a synthetic CTest
  and not connected to anything; `remaster_scene.c` and `remaster_live.c` use it now ([presentation.md](presentation.md#world-geometry-and-the-scene-input-capture)).
- **Scene-input capture.** `F117R_OBSERVE_SCENE=N` with `f117run --observe` records each model request (model,
  position, orientation, camera) with the data segment and model bank; `tools/scene_capture.py` and
  `tools/scene_model.py` decode it. A research tool; the app never enables it.
- **HUD, panel and text.** Drawn from game state at any scale (`hud_state.h`, `hud_overlay.h`), keeping the
  original pixels as blocks.
- **Observer rule.** Presentation reads the machine and never writes to it
  ([presentation.md](presentation.md)); `rerun` runs on a throwaway copy of the machine.

## Output: its own resolution and frame rate

*Superseded in part (31 October 2026): Remastered did not become a renderer that draws from state alone. The owner chose the safe route, a render copy of the machine redrawn per displayed frame ("Plan: Remastered from the rerun copy", below), with the project's own rasteriser and compositor on top. The owner's 4 November goal moves it back toward this section's idea in two stages: one capture of the scene per game step drawn by the GPU every frame, see [gpu-compositor.md](gpu-compositor.md), last section.*

Remastered does not replay or re-run the original's draw. It draws the scene from world and object state (R1-R2)
with its own rasteriser (R3-R4), so resolution and frame rate belong to it, not to the original's 320x200 draw:

- **Resolution.** Rasterised at the output size with sub-pixel projection; there is no whole-pixel flattening to
  jitter. R3 first draws at 320x200 so it can be compared pixel for pixel with the original, then at any size.
- **Frame rate.** The simulation steps at its own rate (15 a second by default) and is never touched. Each display
  refresh, Remastered interpolates the camera and the objects' positions and orientations between the two latest
  steps (state read from the machine, as `rerun`'s snapshots are) and draws that. The limit is the display's
  refresh, or none if the player asks for uncapped; it does not depend on the step rate. This is simpler than
  `rerun`, which has to run the original's draw code on a machine copy with nudged inputs.
- **HUD and panel.** The existing game-state HUD and panel code (`hud_state.h`, `hud_overlay.h`) at the output
  scale, placed for the wider frame (R5).
- **Simulation.** Unchanged and checked as in "Rules that make it safe".
- **Latency.** The simulation's input handling is untouched, so control timing is the original's. The picture is
  another matter: interpolating between the two latest steps shows step N while step N+1 is being computed, so
  the display runs up to one step behind (about 66 ms at 15 steps a second, 33 ms in 2x compression), as
  Enhanced's `--present-age interp` does now. Remastered offers the same choice as a setting: interpolate
  (smooth, that delay) or extrapolate (project the camera and objects forward from their last velocity: no added
  delay, but it can overshoot on a sudden change such as a stick reversal or a hit; `--present-age extrapolate`
  today). The default is the owner's choice once both can be seen in the cockpit.

## Rules that make it safe

- **Simulation untouched.** A route run under Original, Enhanced and Remastered must give identical simulation
  state on every logic frame (the roadmap's rule). The check hashes the guest's data segment per frame under
  each presentation, as the existing gates do for the other two.
- **Observer only.** Remastered reads machine memory through the same snapshot path as `rerun` and never writes
  to it; it runs from a copy where a draw needs the guest.
- **Off by default.** `--presentation remastered` stays refused until R3 passes, then is offered as an
  experimental setting; the shipped default is unchanged. (It has been offered as an experimental setting since 31 October; the default is still Original.)
- **No one-off clipping exceptions** (owner, 15 October 2026): faces and clipping follow the same rules for
  coastlines and everything else.
- **Cost.** R1 and R2 are research with a hard oracle (the guest). R3 to R6 are rendering work whose last step,
  looking right, only the owner can confirm. A realistic estimate is many sessions; the first useful result is R1.

## R3 plan revised (30 October 2026): read the pose the game has already prepared

The earlier plan (and `presentation.md`'s "pose preparation is not independent") assumed R3 must rebuild each model's
part matrices from angles, which means reimplementing a chain of fixed-point routines in segment `1452` and `120A`
(`rotation_from_angles`, the row composition, transpose and vector transform, documented in `matched.c`). It does not
have to. The game prepares the pose itself before it projects a model's vertices, and everything the decoder
needs sits in a few small ranges of the data segment at that moment (`scene_pose_read`, `scene_mesh.c`): the part
matrices (a 9-word matrix a part at the pointer in `DS:7D50`, 36 bytes apart), the part translations (`7CDE + 12 x part`,
or `7CD2` for a model without parts), the eye and light vectors, the settings table (`7D4E`) and the palette (`7D80`).
`scene_mesh_eval` already turns that pose and a decoded mesh into the camera-space vertices with the original's exact
integer arithmetic. So the live Remastered path is read-only, in the same spirit as `rerun` and the other observers:

1. At each model request (VGAME `120A:00CF`, `observe_scene_model`) note the model index (stack argument, `SS:SP+4`) and the
   bank segment (`DS:8590`).
2. At the request's first projected vertex (`observe_vertex`, after the game has prepared the pose) copy those small DS
   ranges. This needs one new optional observer callback (a `pose` event given the machine, read-only); it is the only
   change to `src/matched/observe.c`, and like any change that can reach the machine it needs the full P2 gate.
3. Decode the mesh from the bank (`scene_mesh_decode`, checked on all 492 models), evaluate it with the captured pose for
   every vertex, not only the ones the original kept after culling, and rasterise at the output size with a depth buffer
   and a floating-point projection fitted to the original's (the `vertex` event gives both the camera-space coordinates
   and the pixels the original made of them, so the fit can be checked).
4. Sky and ground bands come from the band pass's own state (`band_state.h`); terrain is the ground-patch models
   placed by the game, so it arrives as ordinary model requests; the HUD and panel are the existing game-state
   renderers.

What this removes: the pose-preparation rewrite and its oracle harness. What it leaves: the new callback (small), a frame
assembler that gathers a frame's requests between two `frame_phase` events, the projection fit, shading and materials
(`scene_mesh_materials` decodes the original's material commands), widescreen framing, the longer reach (needs the
world loader beyond the resident rings, R1), and the settings entry. Nothing here was built yet on 30 October; all of it has been since (`remaster_scene.c`, `remaster_live.c`, `remaster_raster.c`, the settings entry).

- **R3, the projection is known exactly (30 October 2026).** `src/present/remaster_project.c` implements the game's
  perspective projection (VGAME `0x129A2`, as documented in `matched.c`): for a vertex whose z has a high word of at least
  `0x100`, the pixel offset is `(x >> 8) / z_high`; from 1 to `0xFF`, `(x >> 1) / ((z >> 8) >> 1)`; below 1 the vertex is
  behind the eye. Both are `256 x / z`, and the remainder the game throws away is the sub-pixel position that the new
  renderer keeps (`remaster_project`). Checked against a real flight: a one-second window of `V` observer records
  (`f117run --observe FILE:FROM:TO` with `F117R_OBSERVE_KINDS=V`, the `boot_to_flight` route at about 2.44 billion
  clocks) holds 7,359 projected vertices, and the integer rule reproduces all 14,718 pixel coordinates exactly (both
  ranges, both axes); a least-squares fit gives the same scale (255.9 for x). The pixels are offsets from the view's centre
  (the view origin is added later), which also settles widescreen: keep the scale of 256 and draw more columns, and the
  field of view widens by itself. Test: `presentation_remaster_project` (the real-log check needs `F117_VERTEX_LOG`).
- **R3, the triangle fill (30 October 2026).** `src/present/remaster_raster.c` fills convex polygons given in camera space
  through that projection, at the output's own resolution, with a per-pixel depth of 1/z and a near-plane clip. Tested
  (`presentation_remaster_raster`): a nearer face covers a farther one in either draw order, including two faces that
  cross; a polygon behind the eye draws nothing and one across the near plane is clipped; a 80-column frame and a
  64-column frame of the same scene agree on the shared columns (a wider frame adds columns and moves nothing, the
  widescreen rule); a whole-pixel move shifts the picture by exactly that, and a half-pixel move changes the edge
  pixels' coverage, which the game's whole-pixel positions cannot do. Scales are per axis (the game's pixels are not square:
  256 H / 240 across and 256 H / 200 up for an output H high that shows the original's frame at 4:3). Still to do for R3:
  the glue from a decoded mesh and a captured pose to polygons (needs the `pose` callback described above), the original's
  colours and shading, and the frame assembler.
- **Sky and ground need no new work (30 October 2026).** `band_state.h` already models the horizon bands as a function of the
  camera's height and its pitch and roll sines and cosines, in floating point ("FINE") as well as the original's exact
  16-bit arithmetic ("EXACT", checked against captured logs by `test_band_state`); the HUD and panel are state-driven too
  (`hud_state.h`). Remastered draws the bands from the same state at its own resolution and keeps the horizon at its true
  position instead of a quantised one, so only the model geometry is new.
- **R3, from a request to camera-space primitives (30 October 2026).** `src/present/remaster_scene.c` does the work between the
  `pose` callback and the fill, as pure code on the guest's memory: it picks the game's detail level from the request's
  position words and the camera matrix (`scene_model_depth`), decodes the model once into a cache (a content signature of the
  bank page keys it, so a new theatre starts afresh), reads the pose where it lies (`scene_pose_read` straight on the data
  segment, no copy), evaluates every vertex in camera space with the game's integer arithmetic, and runs the model's material
  commands, turning each polygon's edge chain into an ordered vertex loop. Tested on the synthetic fixture placed in a fake
  guest memory (`presentation_remaster_scene`). Not yet checked on real data, which needs the callback running in a build: the
  next step is a headless consumer of `observe_pose` that collects a frame and draws it with the fill.

### How the original draws the scene (read from the matched code, 30 October 2026)

- **The frame** (`vgame_scene_dispatch`, `0x03CE`) sets the view up, draws the sky and ground bands (`vgame_horizon_bands`,
  `0000:1450`: 16 sky quads in palette colours `80h + k` (flat `88h` when both illumination flags are set) and 16 ground quads
  from the same offsets, each a four-corner polygon to the span rasteriser), then walks the scene and finishes it
  (`vgame_scene_finish_walk`, `0D87C`).
- **The terrain walk** (`vgame_scene_walk`, `04E6`) goes ring by ring (five rings, 16 cells a sector) round the viewpoint.
  Each tile owns a list of seven-byte object entries from the theatre's scenery file (`vgame_load_tile_objects`, `0B05`), and
  each entry is drawn by `compose_emit_object` (`0E2B6`): placed relative to the camera, culled (`0E3BF`), then either put on
  the deferred list (class bit 7, `0DB3C`, drawn by the finish walk) or drawn by the model request `120A:00CF`. So the ground
  patches, runway strips and buildings are models; nothing in this walk draws terrain polygons of its own.
- **The other objects** (`vgame_compose_walk`, `0DC46`): aircraft, ground vehicles and specials from the object table
  (`[4E6C]`), through `1452:03AB`, `0E289` and `120A:00CF` as well; an object whose kind has bit `400h` set goes to a different
  drawer (`1AE9`), and kinds above `25h` also draw a label (`1B2E`). Those other drawers do not make model requests, so the
  live capture does not see them.
- **Each model** is drawn by `model_faces` (`120A:0C76`) face by face, each face's command stream by `model_fill_stream`
  (`120A:0CE9`): polygons (edges through `130D:004A`, the colour byte picking a word of the model's palette table `[7D80]`,
  filled by `model_poly_finish`, `130D:0116`), line sets and point sets. The fill style is the high byte of the colour word
  (`model_fill`, `1377:0B09`).
- **What is still not found:** the source of the strip of sea at the right of the horizon in the takeoff frame. It is not drawn
  by the live capture. It is either a model drawn by a request the capture does not see (the `1AE9` drawer, or a request made
  outside `compose_emit_object`/`compose_walk`) or part of the ground bands' neighbourhood. Next: list the polygon fills of a
  frame that happen outside any model request, with their colour words, and match them to the missing regions.

## The fit rule in the app: widescreen (31 October 2026)

In a window wider than 4:3, `--presentation remastered` now draws the world across the whole window and keeps the game's own
320 x 200 picture (HUD, cockpit, text) at its size in the middle, so nothing is cut off and the crosshair stays at the centre
(`remaster_live_wide`, `wide_make` in `main.c`). The world is drawn at the game's own projection scale (256) with its origin shifted
by half the extra width; the sky and ground bands' outer edges run off every side (`draw_scene_ex`, `wide`); the pixels Remastered
did not replace (the mask of `remaster_live_composite`) are laid in from the game's picture. The picture is built in the shape
the fine picture has before the 4:3 stretch (1.2 times the window's aspect, 200n rows) and shown over the whole window.
Checked on the recorded takeoff in a 1920 x 1080 window (`F117_WINDOW=1920x1080`, a diagnostic override): shot
`Desktop/ONShots/20261031-210224-inapp-widescreen-16x9-remastered.png`; the heading tape, both HUD columns, the gun and weapon
lines and the cockpit are whole, and the crosshair is at x = 958 of 1920.

Known limits: the game culls whole models by its own 320-pixel view before asking for them, so an object that is entirely
outside the original's field of view is not drawn in the margins (it pops in as it enters the middle); the terrain polygons
that are not model requests yet stay as the original drew them inside the middle; the mouse maps through the wide picture (`window_to_guest`, `g_wide_shown`: the window's centre is the game's (160, 100); worked out, not yet tried with a real mouse);
the cockpit's own
sides are not extended, the world shows around it.

## Plan: Remastered from the rerun copy (interpolation, the second image, the margins, longer reach) - 31 October 2026

**The owner's choice (31 Oct): the safe route.** The live machine is never changed. Remastered's model requests for a picture come from
the same throwaway machine copy that `--present rerun` already runs for every in-between picture (docs/presentation.md, "The rerun
mode"), with a wider view for the margins.

**Why the copy.** Today Remastered fills from the live machine's last completed frame (`remaster_live.done`) but takes its mask from the
Enhanced picture, which is the copy's in-between picture. The two are different moments: the second image that lags when moving, and the
lag between the original's lines and Remastered's. The copy already runs the original's own drawing at exactly the picture's moment (nudged
pose, computer-flown aircraft and weapons), so collecting the model requests in the same run gives geometry, mask and tags from one instant.

**Steps** (each checked before the next):
1. `rerun.c` runs the copy with its hooks cleared (`memset(&s->hooks, 0, ...)`); the snapshot keeps `exec_hook[]` (copied with the machine).
   Add `rerun_set_collector(begin, exec, end, user)`: the copy gets `hooks.exec = exec`, and `begin`/`end` run around `machine_run`. The
   collector is a second `remaster_live` (its own scene, frame and band state; the live one is untouched). The sound hook (index 0) is not
   called in the copy. `end` finishes the frame (the copy's `frame` becomes its `done`, with the band state captured at its frame start).
2. Check: at t = 0 the copy's frame equals the live frame of the same step (primitive count and vertices), over the recorded takeoff.
3. `drawfeed.c`: `drawlive_render` marks `shown_copy` when the picture came from a copy; `remaster_apply` composites with the copy's frame when
   set, else the live one (the picture of a logic step, t = 0 or 1, which the live frame matches). The single-slot hazard is the same as
   `inter_hi`'s and is resolved the same way: in the threaded loop the picture is composited after the worker joins and before the next
   `drawlive_prepare_rerun`.
4. Widescreen margins and R6: before the copy runs, widen the view it sees (the view window words DS:85FA..8600 and whatever the walk's
   out-of-view test, VGAME E3AC with D9E7, reads; to be read in `matched.c`, `vgame_scene_walk` and its callees). The extra model requests
   exist only in the copy; the live machine and its clock are untouched. Isolation is checked by the existing `f117run` copy checks
   (real machine, all 1 MiB and the fixes' state equal before and after).
5. Cost: the copy already runs once per displayed in-between picture; the collector adds the scene decode and the render, nothing more to run.
   Measure instructions and microseconds of a widened copy against an ordinary one (the `draw-rerun-probe` experiment's harness did this
   for the ordinary copy: `D:/F117A-Scratch-Files/f117-archive/orphans-20261031.bundle`, `8849ce4`).

**What step 4 will change (read 1 Nov 2026).** The scene walk's out-of-view test is VGAME `0x0E3BF` (the matched `vgame_cull`, register arguments a, b, n). It rotates the point into view space (matrix words `[49BE..49CE]`, results `[4988..4992]`, depth in DI) and rejects it when the depth is above the far plane `[48E6]` or below the near plane `[48F6 + 2*[49AA]]`, then tests the two side planes against the tables at `[4966 + 2*mode]` and `[4976 + 2*mode]` (or `[E56A]`/`[E570]` when `[438E]` is 0). The far plane is set once by `0x0D4A5` as (`[990E]` + 1) x 0xD05 (13,332 in the owner's takeoff, mode 3); the side tables are constants of the view cone. So a wider copy means widening those words on the copy only (the sides for the margins, `[48E6]` for reach). First experiment: poking `[48E6]` to 0x7000 on the live machine at the takeoff (`F117_POKE=5050000000:0x3C3C6:0070`, a diagnostic) changed no pixel of the original's picture over the next 0.7 G clocks, so on that scene the far plane is not what limits the view (the world's own cell radius `[48D6..]` and each model's range test at `0x0BC0B` are the other limits): the reach row needs a scene with distant objects (a high-altitude strike run) and the cell radius read before it is worth wiring. The side-plane widening has not been tried.

**Step 4, first measurements (1 Nov 2026, `F117_WIDE_VIEW=FAR:SIDE` in `rerun.c`, a diagnostic that scales the copy's far plane `[48E6]` and the side-plane tables `[4906..4985]`; `F117_WIDE_VIEW_DIAG=1` prints the copy's draw-value count; the owner's takeoff in Enhanced at scale 3, last 300 copies, mean values per copy):** baseline 253,369; far plane x4 253,369 (no change: the far plane is not what limits this scene); side tables x2 255,938 (+1.0%: more objects, the margin's); side tables x4 204,463 (-19%: the same words also choose each object's detail, so scaling them as a whole coarsens the scene). So the margins can be widened through the cull's side planes, but not by scaling the tables: the cull's own comparison (VGAME `0x0E43B`-`0x0E4A7`, in the matched `vgame_cull`) has to be widened without touching the words the detail estimate reads (`0x0E4B7` onwards). Next: a copy-only variant of that comparison (an override placed in `src/present`, active only while the copy runs), checked by the draw-value count rising with the factor while a known object's detail stays put.
**Step 4, corrected (1 Nov 2026, later).** The x4 drop above was not the detail choice: the cull adds `|z| + table` in 16 bits, and a table value near 0x7FFF made the sum wrap negative and cull everything. With the widened words capped at 0x4A00 the draw data rises steadily with the factor (x1 253,369; x2 255,938; x4 256,433; x8 256,847 values a copy). But the tables are only the object-radius allowance in the side test: on the path the owner's flights take (`[438E]` = 0, VGAME `0x0E4B7`), an object is culled when |x'| > 1.25 x ((|z'| + table[`[E56A]` + 2 x mode]) >> cl) with cl = `[294B]` xor 1, and likewise for y with the second table. The cone's angle is the factor on |z'|, which no data word controls (`[294B]` flips the cone between two shapes and the projection reads it too), and the matrix words that make x' (`[49BE..49CA]`) are the camera rotation the projection uses as well. So a real angular widening needs the comparison itself changed, for the copy only. Plan: an override at `0x0E3AC` that declines unless its machine is the rerun copy (checked by pointer, so the live machine, which shares the table, never sees it), and in the copy runs the cull with |x'| scaled down by the canvas's width factor; first proved at factor 1 against the unmodified copy (the same records out), then the draw-value count and the margin pictures at the owner's window shapes. The matched `vgame_cull` is in `matched.c` (the P2 session's file), so the hook sits in `src/present` and leaves it alone.

**Built (1 Nov 2026, evening).** Not an override but an exec hook added to the copy's own hook table (`rerun.c`, `wide_exec`; `rerun_set_wide(percent)` from the host's canvas shape, `F117_WIDE_VIEW=PERCENT` overrides): at the cull's entry it reads the object's depth from the stack arguments (the same dot product the cull does), raises the x allowance T by (f - 1) x |z'| (capped so |z'| + T stays under 0x7FFF), lets the original cull run, and puts T back before the next call. Only Remastered arms hooks, and only the copy has this one, so the live machine, Enhanced and the original are untouched. Measured (the owner's takeoff, Remastered, scale 3, the last 300 copies, mean draw values): 100% 253,369 (the unmodified baseline, exactly), 150% 254,405, 200% 255,319. The wide canvas at 16:9 asks for 133%. **Not seen yet:** the margin objects in a picture (the two wide frames I took differ for other reasons: the in-between moment); the owner's look. **Parity note:** the Enhanced picture, and so Remastered's mask, comes from the same copy, so an object the original culled by its allowance but that reaches the screen's edge is now drawn in the copy's 320 x 200 picture too; if the owner sees edge objects the original does not show, set the factor to 100 (`F117_WIDE_VIEW=100`) or restrict the widened copy to the Remastered frame only.

**Step 4, final (1 Nov 2026, night).** The hook at the cull's entry described above was replaced by a data change, because the cull is reached by direct calls in compiled code that a hook misses (it fired for the terrain cells, never for the objects): in the copy only, the eight side-allowance words at `[E56A]` are raised to 18,000. The sector re-walk was removed (no measurable effect). On the owner's flight, hangars now stay until they leave the window (four abrupt drops in 90 pictures before, none after); cost: draw data +3.3%, scene composite unchanged. The draw distance (R9) is a different limit and is still untested on a scene with distant objects.

**Not changed by this plan:** the Enhanced and original presentations, the live machine's timing, recordings and replays.
