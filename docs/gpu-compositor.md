# GPU compositor for Remastered

How the Remastered picture is drawn on the graphics card, and what has been measured. The dated working notes of 4 November to 3 December 2026
are in [archive/gpu-compositor-log-20261203.md](archive/gpu-compositor-log-20261203.md); source comments that name a section not found here mean that file.

**Current state (3 December 2026)**

- The GPU compositor draws and presents by default (`F117_GPU_COMPOSE`, `F117_GPU_PRESENT`). The CPU compositor (`src/present/remaster_raster.c`) is the checker and the fallback.
- **Hardware drawing** (`F117_HW_RASTER=1 F117_HW_CLIP_BANDS=1 F117_HW_GROUND_TIES=1`, off by default) lets the graphics pipeline draw the shapes, with a pixel here and there different. The owner agreed to make it the default after timing and pictures: see the handoff.
- **The fast path** adds Stage 2 (one scene per game step, blended into every picture) and the pipeline (`F117_STAGE2=1 F117_PIPELINE=1`). It is opt-in.
- Guards and how to run them: [repeated-processes.md](repeated-processes.md#presentation-checks).

## Design: a per-pixel compute rasterizer over the same primitive list

The CPU compositor (`remaster_raster.c`, `remaster_live.c`) draws the frame's primitive list (`remaster_frame`, camera space, in the
game's order) into colour, inverse depth, palette index and owner buffers, then replaces the 3D view's pixels of the original picture
by origin tag. The GPU version keeps that list and those rules:

- One compute thread per output pixel walks the frame's primitives in order (binned per screen tile so a thread only visits primitives
  that can cover its tile). Per pixel the order of operations is the CPU's, so painter order, ties ("the later polygon wins within a
  hundredth of a percent") and the AND / OR / stipple palette logic come out the same.
- Rules that read only the pixel itself (polygon depth and owner tests, `fill_triangle`) port directly.
- Rules that read neighbouring pixels (`decal_hidden` through `decal_stroke_hidden`, `point_behind_own_surface`, `surface_slope`) are
  exact only if what they read is fixed while they run. They read the owner and inverse-depth buffers; with lines drawn after the polygons
  and polygon depth read-only (`line_order`), a two-pass GPU version (polygons, then lines reading the polygon pass's buffers) gives the
  same answers. **Verified (4 Nov):** the default decal path draws strokes in a pass of their own after every polygon with `line_order = 1`
  (`remaster_live.c`, the `t->line_strong` block); with `line_order` set `fill_triangle` writes neither `inv_z` nor `owner`, and the stroke
  buffers (`stroke_z`, `stroke_aux_x/y`, `stroke_owner`) are read and written only at the pixel itself. So neighbour reads in the stroke pass see
  only the finished polygon pass, which a two-pass GPU version reproduces.
- The replace loop (origin tags against the original picture) is per pixel and ports directly.
- The result stays a GPU texture and is drawn to the swapchain; no 4K readback or upload.

Precision: the CPU uses doubles for barycentrics and floats for depth. The shader must use the same formulas; where a GPU cannot match
bit for bit, differences are reported, not hidden.

## Verification (the CPU compositor is the oracle)

A check mode renders a frame on both and compares every pixel of colour, index and owner (`F117_GPU_COMPOSE_CHECK`, like
`F117_WORKER_COMPOSE_CHECK`). Each stage below is accepted only with zero differing pixels on the three recorded flights used for the native
options (runway 20261103-154444, banked 20261103-235538, latest 20261104-134053), or with every difference listed and explained to the owner.
Game logic is untouched throughout: the GPU only reads the primitive list the copy already produces.

## Step 2 design: exact setup once on the CPU, integer evaluation per pixel (5 November 2026)

Measured on one Near composite from the runway replay (`F117_GPU_DUMP`, 1280 x 600, 604 raster calls: 248 polygons, 32 shaded, 16 logic, 306 lines; 602 primitives, 1,812 vertices):

- Camera-space vertices are integers: |X| up to 9.6e8, |Y| up to 7.4e8 (30 bits), Z from 0.97e6 to 2.03e8 in front of the near plane (28 bits).
- The projection is `x = cx + sx * X / Z`, `y = cy + sy * Y / Z`, `iz = inv_depth_scale / Z` (sx = sy = 768 here, inv_depth_scale 1 to 64). Unclipped screen vertices reach +/-74,000 px (128 vertices past +/-16,384), so edges are clipped to a guard band before any fixed-point step.
- Inverse depth spans 6.2e-9 to 1.6e-5; the largest triangle has twice its area 8.3e9 px^2 before clipping.

What differs between the CPU and GPU compositors today is arithmetic done separately on each side: weights in doubles per pixel on the CPU, in float or double per 16 x 16 tile on the GPU, and float depth compared with factors such as 0.9999 and 0.97. The design that removes the cause rather than matching the rounding:

1. **One setup, on the CPU, in exact integer arithmetic**, per primitive: the vertices snapped to a fixed grid (1/256 px, after clipping to the guard band, so the largest edge value is about 1e12 and fits 64 bits), the three edge equations `A*x + B*y + C` as int64, the top-left fill rule, and the depth plane `iz = a*x + b*y + c` (inverse depth is affine in screen space, so one plane per primitive is exact) as fixed-point int64. A 128-bit intermediate (CPU only) covers the plane's coefficients.
2. **Both compositors evaluate those numbers**, not recompute them: per pixel centre an integer multiply-add for each edge and for depth, tested with integer comparisons. The GPU receives the setup values as constants (int64 as two uint32), so it cannot disagree with the CPU by rounding.
3. **Depth rules in integers:** the tie factors become integer ratios on the fixed depth (for example `iz * 10000 < d * 9999` in 64 bits); the decal, stroke and slope rules read the same fixed depth.
4. **The cost to the baselines:** the CPU compositor then rounds differently from today at pixels whose centre lies within about 1/512 px of an edge, and at depth ties; the 901-checksum baselines per distance are regenerated from the integer CPU compositor after the owner has seen the changed pixels. The end-of-run machine hash does not depend on the picture and must stay `600306c77cb04481`.

Possibly a second reason: the Zig-compiled game (a different compiler and C library) differed from the Microsoft-compiled one in 92 of 901 Remastered pictures per distance while the game state matched exactly. The cause is not established: it may be float arithmetic in the CPU compositor, or the far-scenery sort (`qsort` orders objects tied on distance differently in different C libraries, which the Far object order setting already documents as changing a few edge pixels). Integer setup would remove only the first. Find the cause before attributing it (compare the two builds' pictures at one differing frame, for example clock 4,067,016,397, and see whether the changed pixels sit on the far scenery's tied objects).

Order of work: the polygon fill and depth plane first (CPU, behind a switch, counting the changed pixels against today's output), then the rules that read neighbours (decals, strokes), then the GPU side, then the baselines.

## Simplified decal rule for strokes (10 November 2026; ON by default, owner's decision)

The owner decided on 10 November that Remastered uses the simplified rule by default. `F117_DECAL_SIMPLE=0` restores the exact rule; any other value or none is the simplified rule (`strokes_x.hlsl`, mode 1; read once in `gpu_compose.c`). The exact rule tests a line or dot pixel against the polygon pass with `decal_hidden` and two helpers: the face-cache depth (`sample_depth`) and a walk over the neighbouring pixels within the stroke's radius (`stroke_hidden`). The simplified rule skips only the walk. Not exact. The CPU compositor (the oracle) keeps the exact rule, so the GPU and CPU pictures now differ by design unless `F117_DECAL_SIMPLE=0`: `guards.sh` sets it to 0 by default so the 901 checksums and the live checks still prove the exact path, and the host acceptance suite runs the default.

Measured on the late flight `session-20261108-211031`, 4K Maximum, Model detail Full, hardware GPU timestamps for the strokes interval (builds of 10 Nov 16:13 to 17:49; one run per variant, one at a time; the frame mix differs a little between runs because the faster ones render more frames), and the differing pixels of GPU frames at clocks 9.5 and 10.35 billion (4608 x 1800 wide view, exact against the variant). The variants were separate switch values while testing, since removed:

| Variant | Strokes mean / p95 | Differing pixels 9.5G / 10.35G |
|---|---|---|
| exact | 11.9 / 29.6 ms | 0 |
| skip both helpers | 3.0 / 6.0 ms | 688 / 594 |
| skip the face depth only | 12.4 / 33.6 ms | 479 / 377 |
| **skip the walk only (the default now)** | **3.0 / 6.5 ms** | **216 / 217** |
| walk without the face-gradient correction | 7.8 / 19.8 ms | 954 / 906 |
| exact skip of the walk for `line_point` strokes only | 11.9 / 30.6 ms | 0 / 0 |

Skipping the face depth saves nothing and causes about two thirds of the differences; skipping the walk is where the whole saving is, and its cost is the exact depth of its same-object neighbours, which cannot be made cheaper without losing accuracy. The differences are single light dots or short light segments appearing or disappearing at a boundary (crops in `private/step6/split/crop3_*.png`). Recipes: `private/timestamp-4k/simple.sh`, `private/step6/simple_shots.sh`, `private/step6/split_run.sh`.

Checks on the default-on build of 10 Nov 18:39:59: machine hash `600306c77cb04481`; guards 901/901 at Near/Far/Maximum with `F117_DECAL_SIMPLE=0`; live GPU checks 0 differing (also with 0); CPU against GPU 4K shots 0 differing (with 0); host acceptance 12/12 with the default (alone); CTest 846/846 on the previous build, the unit tests again on this one. Not yet done: a baseline for the simplified rule's own checksums, and timings of whole frames with it on.

## Recording a late frame without replaying the renderer (`F117_SKIP_COMPOSE_BEFORE`)

A trace at clock C normally replays the flight from the start with the renderer drawing every frame, 30 to 60 minutes at 4K. `F117_SKIP_COMPOSE_BEFORE=CLOCK` (test tooling, off unless set, in `src/host/main.c`) makes the host skip the Remastered composite (and the GPU scene begin) until the machine clock reaches CLOCK; the game's own picture is shown meanwhile. The machine and the game's logic are not touched. Used with CLOCK = target minus 300 million, a 4K frame takes about 6 minutes and a 1280 x 600 frame about 2.

Checked against full replays: the recorded trace files (every raster call, the CPU result and the replace inputs) are byte-identical for Near at 1280 x 600 (clocks 3.95 and 4.35 billion) and at 3840 x 2160 (clock 3.95 billion). Never use it for the gate, the lockstep tests, the picture guards, the presentation check or any machine-hash run: those must exercise the renderer on every frame.

## Part B, route B stage R1: Stage 2 in the app, a step's scene blended into every picture (`F117_STAGE2=1`, off by default; 15 November 2026, night)

**What it does.** At the first picture of each game-step interval the host runs the render copy once, at t = 1 (the step's own scene), and keeps it with the previous step's (`remaster_live_done_clone`, extended to carry the band state, window, completeness and HUD split). Every picture of the interval then gets its scene from `remaster_live_stage2_blend` (`remaster_live.c`): the primitives of the nearer step in their own order (so the painter order and the HUD split are kept), each moved towards its partner in the other step, and the band state blended by `band_blend` (height, pitch and roll on the shortest arc); the 2D layer (cockpit, HUD, the game's own picture and tags) is the nearer step's own picture (`drawlive_render`, `plan.stage2`), so **no copy and no picture-layer redraw happens per picture** (the worker's picture step is 0.00 ms). The band records are now `BAND_REC_FINE` long (zero beyond the base), so a blended record carries its continuous values. A step with no ready copy (composition skipped, first interval) falls back to the copy for that picture. `F117_STAGE2_LOG=1` prints counts and costs.

**Pairing, and two things that did not work.** A primitive is paired by (kind, vertex count, model, face, colour word); the k-th primitive of a key in the nearer step is paired with the best unused one among the k-th +- 12 of the same key in the other step, and refused when any vertex would move more than 96 game pixels on the screen (so a bad pairing draws unblended, not as a sliver across the picture). (1) Searching the whole key's list for the nearest first vertex took **114 ms a picture** (thousands of terrain polygons share one key). (2) The same search limited to a window of +- 48 game pixels in x took 64 ms. The ordinal window takes **15 ms a picture**: still far too slow (a sort of 36,000 keys per picture; the keys of the two step scenes can be sorted once per step, not per picture: next).

## Part B: hardware rasterisation with a pixel tolerance, design (17 November 2026; since built)

**Decision.** Owner, 17 Nov 21:48, after route B (exact compute passes, CPU setup per picture) stalled at 48 to 60% of late-flight frames over 16.7 ms (10 ms slice, delay 0.25: median 16.5, p95 28.3; far scenery on helper threads, pairing 9 ms and the copy 9 ms already landed, 08f89ee and 0acaed6): pictures drawn by the GPU's graphics pipeline may differ from the exact compute compositor "by a pixel here and there" (edges, dithering, how overlapping faces resolve). The compute compositor stays as the checker and a switchable fallback; the owner reviews clips and comparison sheets before default-on.

**Baseline of the existing offline rig** (`private/partb/hwtest/hwtest2.exe`, late flight `private/owner-211031/late.trc`, 1536 x 600): a plain depth test with colour, index and owner targets and no game rules differs from the CPU compositor in 63.8% of pixels (over 32 levels), the palette index in 65.0%. Cause (15 Nov, measured): the sea and ground colours come from the 67 AND/OR/stipple fills, which rewrite the palette index already in each pixel.

**Per-picture CPU work to remove.** The scene changes 15 times a second. Per step: upload both steps' paired primitives once (vertex buffers holding position A and position B, camera space), and per picture set t and issue a few draws; the vertex shader blends by t, clips and projects. Render copy stays on the machine thread in one slice per step.

**Rules and how the hardware draws them** (from `remaster_raster.c`, read; all are per pixel by what is already at it):
1. *Polygons* (`fill_triangle`): wins where `iz >= d * k`, k = 0.9999 (same object, later wins ties), 0.97 (ground over ground), 0 (over ground), 1.03 (ground over a standing object), 0 for the far dot. Plan: draw ground objects first in a pass of their own (owner bit 11), then the rest with depth compare and a depth bias for the 0.9999; the 0.97/1.03 cases by a stencil or by a second depth plane for the ground (own depth target, compared with the factor in the pixel shader reading the ground depth as a texture). Measure which cases matter before building all of them.
2. *Logic fills* (AND/OR on the palette index, STIPPLE): the index is kept in bit planes (two RGBA8 targets, one bit per channel, value 0 or 1); OR with value v is a MAX blend with (v bit), AND is a MIN blend, so the fill needs no read of its own target; depth test without depth write gives "only where it passes". Stipple (50% of the colour with the palette's entry) is a separate colour target blend at 0.5. The sea smoothing (`band_palette_sea`: the OR 0x80 on 0x70 to 0x7F) is resolved at the end from the final index and a "smoothed" flag bit, not at the fill.
3. *Strokes and dots* (`remaster_line`, `decal_hidden`, `sample_stroke_depth`): instanced quads of the stroke's width, depth-tested against the polygon depth with the decal tolerances (0.99 same object, 0.97 other) in the pixel shader reading the polygon depth and owner as textures; the neighbour-sampling rules (`point_behind_own_surface`, `decal_stroke_hidden`) approximated by a 3 x 3 test; the stroke-against-stroke order rule (`stroke_z`, `stroke_owner`) by the draw order.
4. *Bands* (sky and ground, 4 x 4 noise): one full-screen pass, as the existing `F117_GPU_BANDS_HW` (99.87% identical, measured 15 Nov).
5. *Shaded polygons* (`fill_triangle_shaded`): the interpolated colour with the 4 x 4 Bayer noise, exactly the hwtest pixel shader.
6. *Resolve*: palette lookup from the index planes, the smoothing, then the existing replace step and present.
7. *The 2D layer* (cockpit, HUD, merged original picture; 5.8 to 6 ms per picture on the worker today): once per step into its own texture, composited per picture.

**Order of work** (the goal's): build offline in hwtest against `late.trc`, `sea.trc`, `earlier.trc`, `middle.trc`, `hangar.trc`; report the differing pixels per rule (first the sea, which is most of the 64%), fix the large ones; then integrate behind `F117_HW_RASTER=1`, off by default, and A/B against route B; then M1 on both flights, then the picture gate.

## Part B: the hardware path in the app, first measurement (17 November 2026, night; `F117_HW_RASTER=1`, off by default)

`gpu_compose_begin` hands the records to `hw_begin` when the variable is set (and `hw_init` found its shaders; otherwise the compute path runs). Same inputs and outputs: the scene is drawn with the graphics pipeline into four RGBA8 targets (colour, index bits 0 to 3, index bits 4 to 7, flags: valid, touched by a logic fill, OR 0x80 count or stroke, drawn after the bands), a resolve pass looks the palette up and applies `band_palette_sea`, and a compute pass exports colour and the two "drawn" depths into the pixel buffers `gpu_compose_finish`'s replace step reads. Each picture still builds its vertices on the CPU from the records (4.5 ms, 138,000 triangles) and uploads them (2.1 ms): `F117_HW_TIMING`. In-app check against the compute compositor (`F117_GPU_COMPOSE_CHECK`): about 10,000 to 12,000 of 768,000 pixels differ (1.4%). Light check and gate pass with it off by default.

**Late flight, clocks 10.15 to 10.3 billion, interleaved ABAB, `F117_STAGE2=1 F117_PIPELINE=1 F117_CHOOSE_THREADS=8 F117_STAGE2_SLICE_MS=10 F117_STAGE2_DELAY=0.25`, other load under 3%:**

| | frames | mean | median | p95 | over 16.7 ms |
|---|---|---|---|---|---|
| compute path (hwC, hwE) | 131, 130 | 18.6, 18.7 | 16.1, 16.3 | 26.7, 26.9 | 44%, 44% |
| hardware path (hwB, hwD) | 175, 162 | 13.9, 14.9 | 11.8, 14.2 | 22.4, 23.6 | 21%, 28% |

Not 4K 60 yet. Worker timing in a hardware run (`F117_WORKER_TIMING`): the game's own 2D picture (`drawlive_render`) 8.1 ms, compose 3.4 ms, GPU wait 2.4 ms. The quarter of frames over 16.7 ms matches the copy's slice (one picture in four carries a 9 to 14 ms slice on the main thread). Next: the copy off the main thread's frame; the 2D layer once per step; scene buffers once per step with the blend in the vertex shader (handoff top lists the design); then M1 on both flights and the runway.

## 4K/60 hit-window diagnosis and non-visual throughput wins (29 November 2026)

Isolated hidden 4K (`3840 × 2160`, scale 9, Maximum, `F117_NO_VSYNC=1`) profiling on `session-20261110-125342` across steady flight (13.95–14.08 G) and the 14.1 G missile hit (14.08–14.16 G, `timing-4k-hit-novsync-20261129`, `timing-4k-hit-lazy-early-20261129`, `timing-4k-hit-opt3-20261129`):

1. **Why `gpu_span_ns` read 15–22+ ms vs ~3.3 ms of GPU work:** `GS(g)->t_begin` is stamped at the end of Stage A (`gpu_compose_begin`, setup thread, one frame ahead) and `gpu_span_ns = t_gpu - t_begin` ends at Stage B (`gpu_compose_finish`, worker thread), so it includes the full pipeline queue wait (~11 ms) plus CPU `drawlive_render` (8.72 ms median) plus Stage B (3.38 ms) — not GPU execution time. Hardware timestamps (`fused-tab-ab-20261129`, 282 frames on RTX 3060) show actual GPU work is **3.31 ms/frame**.
2. **Pre-create 4K wide targets at `VGAME.EXE` load** (`6fda332`, `main.c`): calls `wide_prepare(wide_width())` on `VGAME.EXE` load, removing the first-frame target creation stall (`3.37 ms` at load time instead of first flight frame).
3. **Fused HW `replace_hw_tex.hlsl` pass** (`6fda332`, `gpu_compose.c`, `F117_NO_FUSED_REPLACE=1` disables): merges `hw_export + replace + present_tex` (3 full-screen 4K passes, ~315 MB VRAM traffic) into 1 pass (~93 MB) on the GPU-present path (`wide_out == NULL`, `hud_n == 0`). Verified bit-exact (**0 differing pixels** across 4× 4K Tab shots, `fused-tab-ab-20261129`); GPU time for those passes dropped from **0.728 ms** (`0.287 + 0.290 + 0.151 ms`) to **0.205 ms** (**3.5× faster**).
4. **Default-on `F117_GPU_LAZY_FENCE` + `F117_STAGE2_EARLY_SLICE` + O(1) `disp->hi` pointer swap** (`gpu_compose.c`, `main.c`, `drawfeed.c`, `drawlist.c`):
   - `F117_GPU_LAZY_FENCE` (verified **0 differing pixels** across 4× 4K Tab shots in `lazy-only-ab-20261129`) eliminates the worker's synchronous `SDL_WaitForGPUFences` stall (`gpu_wait_ns` 2.48 ms median / 6.61 ms p95 → `0.00 ms`; `compose_ns` 3.38 → `0.98 ms`).
   - `F117_STAGE2_EARLY_SLICE` overlaps Stage 2's scene-copy slice with the worker window instead of serializing `worker wait (11.5–14.1 ms) + render copy (3.6–8.9 ms)`.
   - `draw_recs_ex` pointer-swaps `r->inter_hi` / `r->inter_tag` with `disp->hi` / `disp->tag` instead of `memcpy`ing 5.18–10.37 MB/frame (`picture_ns` 8.83 → `8.09 ms` median), and `drawlist.c` skips redundant `realloc()` when scale is unchanged.

| Build (4K unsynced, `session-20261110-125342`) | Steady (13.95–14.08 G) | Hit (14.08–14.16 G) | `> 20.9 ms` | Worker `total_ns` med / p95 |
|---|---|---|---|---|
| Baseline (`novsync`) | 45.3 fps (dt med 18.23, p95 53.00) | 49.5 fps (dt med 19.56, p95 24.05) | 17.3% / 16.9% | 12.33 / 16.74 ms |
| `+ lazy_fence + early_slice` | 72.3 fps (dt med 12.66, p95 18.17) | 70.5 fps (dt med 13.05, p95 18.39) | 0.6% / 2.1% | 9.73 / 11.44 ms |
| `+ hi pointer swap` (`opt3`, default) | **75.2 fps** (dt med 12.55, p95 17.39, max 17.71) | **75.8 fps** (dt med 12.49, p95 17.26, max 18.25) | **0.0% / 0.0%** | **9.18 / 11.03 ms** |
| `+ s2_rigid cache + s_adapt blend reserve + branchless guard` (`opt4`) | **77.2 fps** (dt med 12.08, p95 16.65, `>16.7` 4.8%) | **77.7 fps** (dt med 12.02, p95 16.25, `>16.7` 1.0%) | **0.0% / 0.0%** | **9.29 / 11.31 ms** |
| `+ F117_PREHUD=auto` default (`opt4-prehud`, 0 diff px) | **87.4 fps** (dt med 10.87, p95 14.73, max 15.69, `>16.7` **0.0%**) | **85.3 fps** (dt med 11.47, p95 14.90, max 15.93, `>16.7` **0.0%**) | **0.0% / 0.0%** | **6.89 / 9.67 ms** |
| `+ 11 visual defaults on` (`defaults-4k-timing-20261130`) | **158.7 fps** worker (tot med 6.07, p95 7.53, max 19.68) | **158.8 fps** worker (tot med 6.27, p95 7.25, max 7.92, `>16.7` **0.0%**) | **0.0% / 0.0%** (`>20.9`) | **6.14 / 7.46 ms** (all 703) |

With `F117_GPU_LAZY_FENCE` default on, `F117_PREHUD=auto`'s old steady-flight compose-fence tail is gone (`compose_ns` 1.20 ms median / 1.91 ms p95), and `prehud-opt4-ab-20261129` confirmed **0 differing pixels** across 4× 4K Tab shots (identical guest hash `79dd1fd1ee341948`). `F117_PREHUD=auto` is now the default (`F117_PREHUD=0` disables).

- **30 November 2026 verification with all 11 owner-approved visual switches enabled by default** (`defaults-4k-timing-20261130`, `session-20261110-125342` at 13.85–14.16 G, `F117_NO_VSYNC=1`, `F117_POKE=13000000000:41615:00`, `SDL_AUDIODRIVER=dummy`): steady worker median **6.07 ms** / p95 **7.53 ms** (`0.0% > 20.9 ms`), SA-N-4 hit worker median **6.27 ms** / p95 **7.25 ms** / max **7.92 ms** (`0.0% > 16.7 ms`, `gpu_wait = 0.00 ms`, compose median `0.75 ms`).

## The hardware path's lights against lines, and the default against the fast path (3 December 2026)

**Part B measured again**, full-screen 4K window, vsync on, no sound, four flights (`private/partb_idle.py`, build of 3 December 13:02). Pictures a second and intervals over 20.9 ms:

| Flight | Default | Fast path |
|---|---|---|
| runway | 59.8, 3.0% | 60.0, 7.1% |
| `session-20261203-103228` | 46.9, 47.7% | 59.5, 1.9% |
| `session-20261110-125342` | 46.5, 44.5% | 59.4, 1.4% |
| late | 59.6, 4.3% | 60.0, 1.2% |

The default gets slower as the scene grows (about 96,000 records late in a flight), not as the session gets longer: starting to draw at 14.8 G is as slow as having drawn everything before it. The time is the compositor's CPU setup (about 17 ms). `F117_HW_RASTER=1 F117_HW_CLIP_BANDS=1 F117_HW_GROUND_TIES=1` alone takes the median there from about 25 to 27 ms down to 17 (hidden runs); `F117_CHOOSE_THREADS=8` alone changes nothing.

**Missing lights, fixed** (`F117_HW_STROKE_DEPTH`, default on with the hardware path; 0 is the old way). The hardware path drew lines and lights in order, so a dark ground line drawn later covered the lights in front of it: rows of distant city lights were missing. The exact compositor compares the two by depth (`strokes_x.hlsl`, "stroke competition"). Now the lines come first, two textures keep the last and the nearest line at each pixel (depth, slope, object), and the lights' pixel shader applies that rule (`point_ps` in `hw.hlsl`). Pixels that differ clearly (more than 200, summed over R, G and B) from the exact compositor at 3840 x 1800, fixed cadence, before and after:

| Moment | Before | After |
|---|---|---|
| `session-20261203-103228`, 5 G / 10 G / 15 G | 91 / 440 / 693 | 14 / 21 / 41 |
| `session-20261110-125342`, 8 G / 13.95 G | 264 / 889 | 26 / 64 |
| late flight, 9.9 G | 34 | 10 |
| runway flight, 3 G / 4.8 G | 231 / 610 | 155 / 303 |

**Lights clipping into their own hangar, fixed** (the owner saw it in the review pictures). A light's dot is several pixels wide, so beside a building it was cut pixel by pixel and half of it stuck into the wall. The exact rule (`point_behind_own_surface`) hides the dot as a whole where its own object covers it, if the dot's centre is behind that surface by more than 1%. A fifth target, `surf`, now keeps each pixel's polygon (object and depth); it is cleared whenever the depth is, and `behind_own` in `hw.hlsl` applies the rule. Other objects are still compared pixel by pixel (3%). The runway flight's clearly differing pixels go from 155 / 303 to 61 / 164; the other six moments do not change.

**Strips of light beside buildings, fixed in both drawing methods** (the owner, 3 Dec: "even the default doesn't fully hide the light"). The exact rule (`decal_stroke_hidden`) also hides the part of a light that spills past the edge of the building in front of it. The default skipped that rule for speed (`F117_DECAL_SIMPLE`). Now a light whose centre is behind another object by more than 3% is hidden whole: once per light in the strokes shader's first pass (`hidden` = 2), and in `point_ps`. The stroke pass's time is unchanged within run-to-run noise (4.7 to 6.0 ms before, 4.9 to 6.0 after, three rounds on two flights). In the default, 40 strip pixels go on the runway flight; nothing else changes. Clearly differing pixels, hardware against the default: runway 3 G 10, 4.8 G 81, late 9.9 G 10; the other moments as above.

**Hardware drawing measured full screen** (3 December, 17:05 to 17:40, `private/partb_hw_idle.py`, idle PC, 4K window, vsync on, no sound, build `b1f6182`; one run each; pictures a second, share of intervals over 20.9 ms):

| Flight | Default | Hardware drawing | Hardware drawing and pipeline | Fast path (13:02 build) |
|---|---|---|---|---|
| `session-20261203-103228` | 47.3, 47.2% | 57.0, 12.0% | 57.6, 12.6% | 59.5, 1.9% |
| `session-20261110-125342` | 46.5, 44.5% (13:02) | 56.5, 14.7% | 57.0, 14.8% | 59.4, 1.4% |
| late | 59.6, 4.3% (13:02) | 60.0, 0.3% | | 60.0, 1.2% |
| runway | 59.8, 3.0% (13:02) | 60.0, 0.4% | | 60.0, 7.1% |

Hardware drawing takes the busy flights from about 47 to 57 pictures a second; the pipeline adds nothing measurable on top. The rest of the gap to 60 is what the fast path's Stage 2 removes. No run crashed or was interrupted.

**Left:** on the runway flight at 4.8 G a row of hangar lights sits exactly at the 3% line (ratio 0.970 to 0.975), so the two methods round them differently. The 3% allowance is the project's own choice (2 November), not the original's: the original paints in order. R72 checks it against the original.

## R39 frozen 4K rebaseline on 5 December

The renderer gate's frozen build was measured on the RTX 3060, 3840 × 2160,
scale 9, Maximum distance, Full model detail, wide view and the full fast
path from `private/partb/try_fastpath.bat`, with dummy audio. Each replay used
its recorded clock rate and an isolated copy of its initial save. The executable
SHA-256 was `C73DF04D2D7D7F5D59DD7EA271FB3C603BEA984842035943BF0F97B987F66E13`.
Logs, settings, and the per-run timing summaries are in
`D:/F117A-Scratch-Files/r39-20261205-a78baa42`.

The hidden unsynced throughput replay of the full late flight gave 38.1,
33.7 and 32.5 presentations/s at 8, 9 and 10 G. Corresponding interval p95s
were 40.2, 43.5 and 45.5 ms, and 278/635, 343/562 and 146/201 intervals
exceeded 20.9 ms. Enabling the CPU trace gave similar results. Its render
worker's total was 6.56 ms median and 8.52 ms p95 in late, and 8.29/10.45 ms
in the seeked `long2` hit-window trace.

In the late-flight branch trace, at 10,369,697,415 the Stage 2 pairing was
unusable despite both scenes being available. `NO-BLEND` was followed by the
synchronous legacy render-copy branch (`main.c`). Render-copy time was
32.79 ms of 40.68 ms pre-present work for that picture. A separate seeked
`long2` CPU trace saw 43.26 ms in the same Stage 2 block at 14,158,501,027,
out of 50.19 ms before presenting. The branch traces identify the fallback
cost. They leave open why the pairing failed to supply those intervals.

Hardware GPU timestamps used a separate profiled run per flight. The query
code waits on compose fences, and the diagnostic disables pipelining so that
one frame's query slots finish before the next frame starts. At late 9.1–10.37 G,
533 samples gave an upload-to-present GPU span of 8.65 ms median and 15.28 ms
p95. At `long2` 13.7–14.16 G, 148 samples gave 16.92 ms median and 20.36 ms
p95, with 8.93 ms median in hardware raster and 4.39 ms in the initial upload.
These are GPU spans in the profiled controls. The display timing uses the
ordinary asynchronous pipeline.

As a hidden diagnostic, `F117_STAGE2_START_HOLD=1` displayed a completed
endpoint if no blend was available and left the copy to continue in slices.
At late 10 G it raised throughput from 32.3 to 56.7 presentations/s and
lowered interval p95 from 46.0 to 34.0 ms. At the `long2` 14 G hit it raised
throughput from 21.2 to 27.5 presentations/s and lowered p95 from 94.2 to
62.8 ms. Both controls still missed the pacing limits. The switch changes
what the fast path displays and was used only for this diagnostic.

### Visible 4K/60 acceptance matrix

The matrix ran with the frozen executable, 60 Hz display mode, vsync on,
and full fast-path settings. The two quiet blocks started at 02:08 and 06:57
local time. Four quiet runs per flight qualified at 1.15–2.84% average
background CPU. Four quiet attempts above 3% were excluded and repeated.
Two loaded runs per flight qualified at 13.88–15.71% background CPU.

The initial `load.sh light` attempt launched VLC without active decoding.
Those five completed CPU-only runs are preserved separately. The repeat used
the same script and four CPU spinners, with FFmpeg looping the same 1080p
H.264 clip through D3D11VA. Windows measured about 14.7% utilization on the
video-decode engine in the control, and decoded-frame counts during each
loaded replay verified 29.83–30.23 frames/s. All five load processes stopped
before the second quiet block.

| Flight | Quiet presentations/s | Quiet intervals >20.9 ms | Loaded presentations/s | Loaded intervals >20.9 ms |
| --- | ---: | ---: | ---: | ---: |
| Late | 55.19 | 24.79% | 51.58 | 26.58% |
| Runway | 57.61 | 21.54% | 52.47 | 26.05% |
| Long1 | 54.30 | 26.41% | 47.82 | 35.80% |
| Long2 | 42.09 | 48.59% | 39.38 | 54.19% |
| Busy | 59.88 | 16.56% | 59.47 | 17.96% |
| Air-air | 45.56 | 21.69% | 45.19 | 21.25% |
| Secret airstrip | 56.53 | 6.50% | 54.88 | 5.36% |

The table aggregates intervals after each run's first five seconds. **Zero
of 42 runs passed**. Quiet had 294,653 of 697,329 post-warm-up intervals over
16.7 ms, and 39,281 over 33 ms including warm-up. Loaded had 153,738 of
336,962 over 16.7 ms after warm-up, and 23,411 over 33 ms including warm-up.
At late 10 G, quiet interval p95 was 35.29–36.25 ms and loaded was
38.10–38.30 ms. The longest quiet interval was 1,297.34 ms in the runway
1 G bucket on the first run. The other three quiet runway runs had maxima
of 107.60–108.33 ms. The outlier was untraced.

Each run's `result.json` records its first five seconds and subsequent
billion-clock buckets with interval counts, min, p50, p95, p99, max,
threshold counts, presentations/s and pre-present work p95. `summary.json`
also collects the main-thread CPU meter's 600-picture windows. The loaded
runs have a separate `decode-proof.json`. The 42-run count and per-flight
aggregation are in `private/renderer-bench/goal-probe-a78baa42/r39-acceptance-rollup.json`.
