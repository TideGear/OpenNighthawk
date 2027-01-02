# GPU compositor for Remastered

How the Remastered picture is drawn on the graphics card, and what has been measured. The dated working notes of 4 November to 3 December 2026
are in [archive/gpu-compositor-log-20261203.md](archive/gpu-compositor-log-20261203.md); source comments that name a section not found here mean that file.

**Current state (6 December 2026)**

- The GPU compositor draws and presents by default (`F117_GPU_COMPOSE`, `F117_GPU_PRESENT`). The CPU compositor (`src/present/remaster_raster.c`) is the checker and the fallback.
- **Hardware drawing** is the shipped default. `F117_HW_RASTER=0` selects the exact compute compositor used by the picture guards. Clipped bands, ground ties, point-light instancing (`F117_HW_POINT_INSTANCES=0` disables), recording depth bounds (`F117_RECORD_DEPTH_BOUND=0`), parallel recording with borrowed line spans (`F117_RECORD_PARALLEL=0`, `F117_RECORD_SPANS=0`), Stage 2 projectile tail merge (`F117_STAGE2_PROJ_TAIL=0`), and startup compositor/target warmup are also enabled by default.
- **The default at 4K (10 Dec 2026, R101):** the render copy fell from 11.2 to 8.3 ms and busy flights reach 60 pictures a second again; section at the end. The collector thread (`F117_COLLECT_THREAD`) is now on by default.
- **The fast path** adds Stage 2 (one scene per game step, blended into every picture) and the pipeline (`F117_STAGE2=1 F117_PIPELINE=1`). It is opt-in.
- **A late picture never holds the game up** (9 Dec 2026, issue #4, R95): on the default path, while the worker still draws, the loop waits at most 1 ms and runs the game on, so the game keeps real time and its sound does not run dry; the picture is shown when done. The pipeline, Stage 2, seeks, fixed-cadence replays (the guards) and every picture check (`F117_REMASTER_THREADCHECK`, the compose, blend and pairing checks) wait as before; `F117_LATE_PICTURE_WAIT=1` restores the wait. `--present-log` has a row only for a pass that showed a picture.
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

**Since R189 (2 January 2027)** the simplified rule and hardware drawing also ask at the line's middle: beside its own object a line shows only where its middle does. Only the walk round that middle is still left out. Hardware drawing gives every corner of a line its place across and along the line (`hw_line_away` in `hw_vertex.h`), and the pixel's program finds the nearest place on the middle from that, never beyond the line's ends (`line_middle` in `hw.hlsl`). Five views of an airfield at 5120 x 2400: hardware differs from the processor in 70 to 195 pixels, the exact program with the simplified rule in 6 to 69.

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
3. *Strokes and dots* (`remaster_line`, `decal_hidden`, `sample_stroke_depth`): instanced quads of the stroke's width, depth-tested against the polygon depth with the decal tolerances (0.99 same object; another object 0.9999, and 1.03 for a line of the ground: R186, 0.97 before) in the pixel shader reading the polygon depth and owner as textures; the neighbour-sampling rules (`point_behind_own_surface`, `decal_stroke_hidden`) approximated by a 3 x 3 test; the stroke-against-stroke order rule (`stroke_z`, `stroke_owner`) by the draw order.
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

**Left:** on the runway flight at 4.8 G a row of hangar lights sits exactly at the 3% line (ratio 0.970 to 0.975), so the two methods round them differently. The 3% allowance was the project's own choice (2 November), not the original's: the original paints in order. **Gone since 1 January (R186)**: it let a runway's edge line cover whole buildings and the jet on the runway from a few km away. In hardware drawing the lines now look up the polygons' owner and depth (`line_hidden` in `hw.hlsl`), so they are drawn in a pass of their own.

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

### Hidden comparison on the R70 reference

Replayed late from 9.85 G, Long2 from 13.80 G and busy from 7.50 G at
3840 × 2160, scale 9, Maximum, Full and wide. The isolated 4c845511 binary
had SHA-256 `0AF8F92C5014C1DCC7981B5A3007E8B0EFA1AB1DF5C09149DA3E187039D06B36`.
The reproducible inputs and results are in
`D:/F117A-Scratch-Files/r39-20261205-4c845511`.

In the branch trace, the fast path reported `NO-BLEND` in 283 of 289 late
pictures, 143 of 147 Long2 pictures, and 561 of the first 600 busy pictures.
No pairing worker completion appeared in those event windows. At late
10,389,130,191 both scene slots were present and the synchronous render-copy
branch took 33.21 ms of 40.71 ms before present. The shipped default was
faster in these windows: 54.1 versus 31.8 presentations/s in the late 10 G
bucket and 33.7 versus 21.7 in the Long2 14 G bucket, using separate runs
with CPU timing but without Stage 2 event logging.

The GPU timestamp control ran with pipelining disabled and measured a
median/p95 upload-to-present span of 8.26/15.07 ms on late (242 samples),
17.87/20.79 ms on Long2 (125), and 4.33/6.56 ms on busy (1,925). Long2's
initial upload alone reached 4.40/5.37 ms and hardware raster 9.44/12.02 ms.
These spans use instrumented GPU fences. See the ordinary replay intervals
for pacing; the timestamp run does not measure asynchronous display pacing.

The one-switch controls in the same late/Long2 buckets gave 41.9/26.9
presentations/s with hardware raster off, 56.0/34.9 with pipeline only, and
60.2/49.9 with Stage 2 only. The Stage 2-only control uses sliced scene
copies. Its interval p95 was 24.71/28.49 ms. The hardware path remains the
shipped default.

The missing scene had a cause in `rerun_begin`. The precise HUD marker
wrapper saved the chained graphics hook in thread-local storage on the
main thread. The scene copy worker called the wrapper with its own empty
slot. The copy executed the guest frame but collected no scene. The
candidate stores the hook with the copy job and resets marker capture on
the thread executing it. The rerun isolation test now runs the hooked
guest fixture on the copy worker and requires its graphics callback.

On the first candidate branch trace, late counted 5 of 600 pictures
without a blend, with 130 pairing completions reported. Long2 counted 6 of
431 without a blend, with 94 completions. At late 10 G, the branch trace
improved from 32.1 to 103.7 presentations/s and p95 intervals from 46.77 to
11.37 ms. The candidate and its reports are in
`D:/F117A-Scratch-Files/r39-20261205-marker-handoff`.

Two further isolated runs distinguish picture pacing from hardware spans.
This uses candidate executable SHA-256
`9D006B9A615D564F0D5A1863A6FA1588E849349E6BB2A5A650ED7E1CD58993D4`.
The ordinary run keeps the pipeline on and excludes the first five seconds
after the seek. The timestamp run disables the pipeline and adds GPU fences.
Its spans cover the capture window, including warm-up.

| Window | Ordinary intervals p95 | Over 16.7 ms | Timestamp GPU p50 / p95 / p99 |
| --- | ---: | ---: | ---: |
| Late | 11.63 ms | 4 / 409 | 5.08 / 6.21 / 11.62 ms |
| Long2 | 33.48 ms | 23 / 72 | 6.72 / 8.54 / 21.06 ms |
| Busy | 5.36 ms | 0 / 4,661 | 3.92 / 5.32 / 6.38 ms |

At Long2 clock 14,119,555,836 the ordinary run spent 33.35 ms before
present. It waited 19.73 ms on the render worker, spent 6.42 ms on the
render copy (6.3 ms in the Stage 2 blend and restricted projectile copy
combined), and took 4.13 ms for the machine
step. Several neighboring pictures waited 14–22 ms on the worker. In the
R70 reference's shipped default, several comparable pictures spent about
25–37 ms before present with negligible worker wait and up to 16.19 ms for
the machine step, including 9.48 ms collecting the draw feed. The two paths
therefore need separate attribution. The candidate timestamp tail still
crosses 10 ms. See `probe-rollup.json` in both capture folders for the windows,
warm-up statistics and raw diagnostics.

The pipeline event trace repeats the Long2 wait near 14.11 G. One worker
stage B ran for 23.65 ms, including 22.41 ms of main-thread wait, while the
preceding setup semaphore wait took 0.01 ms. There were no stage A starts
during that stretch. Across the 300-event trace, stage B median was
21.86 ms (28 completed pairs), main-thread worker wait median 16.63 ms (29),
and setup wait median 0.02 ms (28). Where stage A ran, its seven complete
samples had a 13.49 ms median. The hit path sets `late_flash_palette` and skips GPU
setup on stage A so stage B can read the latest DAC entry 0Dh. That sends
GPU setup through the synchronous composition path during the hit.
Disabling the pipeline in a separate run reduced the 14 G interval p95 from
33.00 to 22.30 ms but reduced throughput from 58.49 to 53.77 presentations/s.
It also changes how the late hit palette is sampled and is diagnostic only.

With only `F117_STAGE2_HIT_PALETTE=0` changed (run `long2-8`), the 14 G
bucket reached 77.72 presentations/s and 15.10 ms interval p95. One of 234
intervals exceeded 16.7 ms. That switch bypasses the late DAC update, so the
result measures the cost of serializing setup behind the palette update.
Keep the existing DAC sampling in any optimization. The hardware vertex
builder already stores indexed and true-colour data separately, but
stipple, colour pairs and shaded bands can bake palette values into
vertices. A late-palette hardware path needs proof for those cases or a
fallback. Enabling only `F117_COLLECT_THREAD=1` on the shipped default (run
`long2-9`) reached 38.50 presentations/s and 32.26 ms p95 at 14 G. All 116
intervals in that bucket exceeded 16.7 ms.

All targets built on the copy-worker candidate and reproduced the frozen
executable hash. The Near and Maximum statehash checks returned
`dd47aec12ff0547b` on both the old and candidate builds, and 862 of 862
non-lockstep CTests passed. The extracted logs are
`private/renderer-bench/goal-probe-a78baa42/r39-marker-statehash.txt` and
`private/renderer-bench/goal-probe-a78baa42/r39-marker-ctest.txt`.

#### Point geometry control

An experimental hardware builder emitted two triangles directly for point
strokes instead of sorting duplicate corners into a hull. The paired
GPU-chain renders were byte-identical for the three captured raster traces
in `D:/F117A-Scratch-Files/r39-20261205-point-pictures`. In the live hidden
4K runs, the reported vertex-build means fell by 0.05–0.21 ms. The frame
intervals below exclude the first five seconds after the seek.

| Flight | Default p95, control → quad | Fast p95, control → quad | Fast intervals over 16.7 ms, control → quad |
| --- | ---: | ---: | ---: |
| Late | 25.85 → 25.96 ms | 11.94 → 11.93 ms | 3/399 → 2/404 |
| Long2 | 40.18 → 38.97 ms | 33.48 → 31.83 ms | 23/70 → 23/73 |
| Busy | 11.03 → 10.86 ms | 5.26 → 5.34 ms | 0/4,711 → 0/4,685 |

Busy fast-path p99 also rose from 6.38 to 11.62 ms in this pair. The
Long2 miss count remained the same, and the pacing gain varied by flight
and path. The prototype was removed from the working candidate. Logs and
the rollup are in `D:/F117A-Scratch-Files/r39-20261205-point-quad`.

#### Scene recording control

On the frozen copy-worker build, disabling the recorder's line helper alone
raised Long2's 14 G interval p95 from 32.69 to 34.08 ms and reduced throughput
from 58.21 to 55.08 presentations/s. With the helper, the recorder's last
120-picture sample spent 3.37 ms on the caller's work and 0.85 ms waiting for
the line helper before merging. The diagnostic split-versus-serial check
reported zero differing recordings in its first 120 comparisons. It runs
both recorders and changes cadence, so it does not rule out a difference at
the boundary where late-DAC stage B recording can overlap stage A. Logs are
in `hidden-trace/long2-14`, `long2-15` and `long2-16` under the frozen run root.

The Long2 palette control in the renderer audit confirms that the original
late update keeps the fast path on the shipped default's flash phase. The
setup-worker improvement must preserve that sampling. Before sharing work
between A and B, check recorder ownership at the transition. The Windows
line recorder uses one shared job, and the setup caller's palette override
is thread-local. The scene records and late palette-dependent uploads need
separate ownership if both stages call the recorder at once.

Passing the two ordered record spans directly (`F117_RECORD_SPANS=1`)
removed the record-buffer merge. At 24 matched display clocks per flight,
all 72 captures from Late, Long2 and Busy were byte-identical to the
contiguous recorder. In the hidden unsynced comparison, post-seek p95 was
13.13 → 11.93 ms for Late, 33.51 → 33.19 ms for Long2, and 5.23 → 5.13 ms
for Busy. Long2 stage A mean fell from 12.98 to 12.52 ms, while throughput
fell from 51.56 to 50.83 presentations/s. The merge is a measurable cost,
but removing it did not clear the Long2 pacing misses. Evidence is under
`D:/F117A-Scratch-Files/r39-20261205-record-spans`.

#### Defer flash colour resolve

An opt-in prototype (`F117_STAGE2_LATE_RESOLVE=1`) starts hardware raster
on stage A, tags surfaces and strokes that use DAC entry `0x0D`, then
uploads that entry and resolves the colour on stage B. The main thread
still samples the entry after stage A at the existing release point.
Colour pairs and band gradients involving `0x0D`, stipple fills and
legacy line rules keep the existing stage B setup.

In the fixed-cadence Long2 hit at `14,114,040,637`, all 24 paired
half-size captures were byte-identical at matching display clocks and
scene phases. The trace recorded 23 early raster submissions and no
eligibility fallbacks in its sample. Busy also matched on all 24 captures
with no late palette events. Late rendered 24 captures in each arm but
the scene phases differed. A second comparison through the normal GPU
presentation path used full-size Tab captures. All eight matched phases
and PNGs per flight were byte-identical in Long2 and Late. Evidence is
under `D:/F117A-Scratch-Files/r39-20261205-late-resolve`. The all-target
build reproduced the frozen executable SHA-256, and all 862 non-lockstep
CTests passed. The state-hash guard returned `dd47aec12ff0547b` in both
engines at Near and Maximum.

In the isolated hidden 4K Long2 comparison, post-seek p95 fell from 31.89
to 14.93 ms and intervals over 16.7 ms fell from 25 of 71 to zero of 104.
Throughput rose from 52.31 to 76.30 presentations/s. Both early-raster
runs had zero misses in the 14 G bucket. Stage A still averaged 12.73 and
12.92 ms in the two runs. This clears the hit's serial setup stall in
the measured window, while the setup CPU remains above the 10 ms target.
In the repeat's traced hit window, median stage B work fell from 23.11 to
5.81 ms and median main-thread wait for the result fell from 16.79 to
4.06 ms. The next comparison enabled record spans as well. Median stage
A time at the hit fell from 12.76 to 11.73 ms in that pair.

Per-set timestamp logs now let the normal two-stage pipeline finish each
query on its existing fence. `F117_GPU_TIMESTAMP_LOG=path` writes set 0
to `path` and set 1 to `path.set1`. `F117_GPU_TIMESTAMP_LAZY=1` collects
the query when the set is reused, keeping the normal asynchronous finish.
Sum the intervals within the two command buffers and exclude the interval
ending at `picture_upload_begin`, which includes queue wait and may contain
work from another picture. Across 103 deferred frames at the Long2 hit,
GPU work was 4.83 ms median, 4.91 ms p95 and 4.97 ms maximum. The gap
between submissions was separately 2.46 ms median and 5.42 ms p95.

An in-memory recorder trial that skipped clearing unused vertex slots did
not improve CPU setup. With early raster and record spans already enabled,
stage A mean moved from 11.95 to 12.37 ms. Post-seek interval p95 moved
from 14.56 to 14.99 ms, with one interval over 16.7 ms in the trial versus
zero in the control. The trial was removed. Evidence and the per-set GPU
logs are under `D:/F117A-Scratch-Files/r39-20261205-live-fields`.

#### Find the depth limit during scene recording

An isolated trial computed the same maximum of inverse depth scale over
near depth during recording, then skipped the compositor's full scan.
Eight matched full-size 4K captures per flight were byte-identical across
Long2, Late and Busy. The diagnostic comparison of the bounds at the
Long2 hit found no difference.

In a separate traced pair, from guest clock 14,070,000,000, Long2's stage A
median fell from 13.43 to 11.77 ms and p95 from 15.14 to 13.02 ms, with 22
samples in each arm. In the untraced 14 G bucket, the two control runs
presented 79.65–79.76 fps vs 83.50–84.50 with the trial. Intervals over
16.7 ms ranged from 0 to 1 per control and 0 to 2 per trial. Late's 10 G
p95 fell from 11.75 to 11.20 ms. Busy still had 8 intervals over 16.7 ms
with the trial vs 6 in the control at 7 G. The trial still exceeds the
10 ms CPU goal at the hit and stays in the worktree. Evidence is under
`private/renderer-bench/goal-probe-a78baa42/r39-record-depth-trial`.

#### Upload one instance per point light

The worktree trial uploads one 40-byte record per square point light
where the CPU used to upload six 40-byte vertices. Its vertex shader
uses the CPU's original bounds and depth to emit the same two triangles.
The draw order, point depth tests and late palette resolve stay in place.
All eight full-size captures per flight matched across Late, Long2 and
Busy with scene steps and fractions matched.

With the depth trial enabled in both arms, Late at 10 G ran at
11.29–11.34 ms p95 in the two controls and 10.32–10.58 ms with instancing.
Throughput rose from about 107 to 116 presentations/s with zero intervals
over 16.7 ms in all four runs. In one pair, Long2 at 14 G improved from
14.47 to 13.83 ms p95, with intervals over 16.7 ms going from 1/255 to
0/272. Busy at 7 G moved from 5.39 to 5.49 ms p95, with 11/6,273 vs
7/6,327 intervals over 16.7 ms. These are hidden unsynced presentation
intervals. Per-stage CPU timing and visible acceptance remain pending.
Frozen hashes and logs are in
`private/renderer-bench/goal-probe-a78baa42/r39-point-instances-trial`.

The visible acceptance runs should retain the app's guest-clock log and
compare it with display intervals. The app logs when its present call
returns. At 60 Hz, small variations in that return time can cross 16.7 ms
without proving that a refresh was missed. Capture the displayed intervals
and dropped presents in a pilot, then verify the clock alignment before
using them for each billion-clock bucket. [PresentMon metric definitions](https://github.com/GameTechDev/PresentMon/blob/main/README-ConsoleApplication.md#csv-columns)

#### Parallel recording, projectile tail merge, startup warmup, and 42-run visible matrix (6 December 2026)

Five lossless optimizations from the R39 worktree plus startup warmup were
ported to `master` (`g_rlive_base = ~0u` fixed the pre-allocation hook sentinel
before `VGAME.EXE` loaded) and enabled by default (each disableable with `=0`):

1. **Point-light instancing** (`F117_HW_POINT_INSTANCES=0` disables; `src/present/gpu/hw.hlsl`, `gpu_compose.c`).
2. **Depth bound during recording** (`F117_RECORD_DEPTH_BOUND=0` disables).
3. **Parallel scene recording and borrowed line spans** (`F117_RECORD_PARALLEL=0`, `F117_RECORD_SPANS=0` disable; 4 workers split `remaster_frame` primitives into thread-local `gpu_trace_span` slices without a merge copy). On hidden 4K runs, `long2 14.1 G` Stage A CPU dropped to `6.884 ms` median / `8.337 ms` p95 (`8.477 ms` max) and Stage B to `7.471 ms` median / `8.706 ms` p95; `late 9.5 G` Stage A dropped to `5.272 ms` median / `6.398 ms` p95 (`6.798 ms` / `7.625 ms` Stage B). Lazy GPU timestamps measured `4.18 ms` median / `4.85 ms` p95 (`5.44 ms` max) at `long2`.
4. **Stage 2 projectile tail merge** (`F117_STAGE2_PROJ_TAIL=0` disables; `remaster_live.c`), clearing all slow frames `>= 12 ms` at `long2 14G` (`283` frames, `94.13 fps`, `p50 10.27 ms`, `p95 13.48 ms`, `max 15.49 ms`, `0/283 > 16.7 ms` in `r39-candidate-trial/timing.json`).
5. **Startup compositor/target/scene warmup** (`hw_init` in `compose_new`, `hw_ensure_tex` in `gpu_compose_make_targets`, startup `gpu_compose_start`/`wide_prepare`/`remaster_live_new` in `main.c`), eliminating the `53–68 ms` first-frame GPU/target allocation stalls (`warm-up` `max 3.81 ms` on hidden unseeked `runway`). All 24 phase-matched 4K captures (`late`, `long2`, `busy`) remained byte-identical.

**Visible pilot and 42-run quiet/loaded matrix (`3840x2160 @ 60 Hz`, `vsync=1`, `scale=9`, fast path):**

- **Visible pilot** (`runway`, `bg 2.31%`, `r39-visible-pilot`): `2G` steady composed flight sustained `59.997 fps` (`p50 16.71 ms`, `p95 17.19 ms`, `max 19.25 ms`, `0 > 20.9 ms`, `0 > 33 ms`). `PresentMon_x64.exe` exited `rc=1` silently in an unelevated shell because ETW display tracing requires Administrator privileges, so actual displayed flip intervals could not be captured yet.
- **42 qualified visible runs + 7 hidden unsynced throughput runs** (`private/renderer-bench/goal-probe-a78baa42/r39-candidate-matrix`: 14 `quiet-a` at `23:47–01:56`, `bg 1.45–2.91%`; 14 `loaded` at `02:00–03:52` under `load.sh light`, `bg 14.81–20.43%`; 14 `quiet-b` at `05:03–06:55`, `bg 1.51–2.19%`):
  - **`long2` (`1G–21G` composed, including `14G` missile hit):** `59.99–60.00 fps` through `20G`, `0 > 33 ms` across all `1G–21G` quiet composed stretches (`max 16.8–20.0 ms`); `hidden-unsynced` min composed `113.25 fps` (`17G`, `p95 10.12 ms`).
  - **`late` (`2G–10G` composed):** `59.98–59.99 fps`, `0 > 33 ms` quiet and loaded (`max 18.1–19.1 ms`); `hidden-unsynced` min composed `142.97 fps` (`10G`, `p95 8.01 ms`).
  - **`runway` (`2G` composed):** `59.99–60.00 fps`, `0 > 33 ms` quiet and loaded (`max 18.0–19.8 ms`); `hidden-unsynced` `2G` `186.80 fps` (`p95 6.37 ms`).
  - **`long1` (`2G–3G` composed) and `secret` (`4G–7G` composed):** `long1` `3G` had `2–11 > 33 ms` (`max 34.3–37.0 ms`), `hidden-unsynced >= 185.19 fps`; `secret` `5G` had `0–5 > 33 ms` quiet (`1` loaded), `hidden-unsynced >= 93.50 fps` (`p95 13.91 ms`, `max 22.0 ms`).
- **Remaining R39 acceptance blockers (R39 stays OPEN):**
  1. **`airair 5G–7G`:** drops to `33.00–33.12 fps` quiet (`7G` `p95 174.52–176.66 ms`, `max 314.5–350.0 ms`, `454–483 > 33 ms`) and `29.04–29.42 fps` loaded (`max 403.3–431.7 ms`); `hidden-unsynced` `7G` reaches `89.29 fps` (`p95 12.78 ms`) yet still hits `453 > 33 ms` spikes up to `336.5 ms`.
  2. **`START.EXE` / uncomposed `0G–1G`:** `machine_run` has no per-frame wall-time budget, causing `71.6–152.7 ms` quiet (`up to 233.1 ms` loaded) spikes before composed flight begins (`hidden-unsynced` `0G–1G` `max 29.7–99.8 ms`).
  3. **`busy`:** `73–117 > 33 ms` across `1G–8G` quiet (`min_comp_fps 31.92` on `quiet-b` `8G`, `max 36.4 ms` composed, `0G max 73.4 ms`) and `28–138 > 33 ms` loaded composed; `hidden-unsynced` sustained `>= 192.41 fps` (`max 8.3 ms` composed, `0 > 33 ms`), likely indicating a visible vsync / desktop interaction rather than raw throughput.
  4. **`runway 3G` (`rep=0` exit transition):** `58 > 20.9 ms`, `1 > 33 ms` (`max 34.6 ms` in pilot).
  5. **Host `present.txt` vsync jitter & PresentMon:** normal 60 Hz vsync return jitter places `~40–55%` of steady `60.00 fps` intervals slightly above `16.70 ms`, requiring elevated `PresentMon_x64.exe` ETW capture to verify true displayed intervals.

On 6 December 2026, after rebuilding all targets on `master`, `gate_20261206_r39_final` passed alone (`GATE-PASS`; stage 1: 20 min, stage 2: 7 min; `f117a.exe` SHA-256 `0ED9A2D59B6E6A2BA0FE9724236A3AB74000446B3EED3AB1E619BCF133DF6A37`; `dd47aec12ff0547b` state hash; all 12 guard streams `IDENTICAL`; 34/34 ONTests runtime binaries hash-matched). Standalone `ctest -E func_lockstep` passed `862/862`, all `63/63` route parity pairs matched `IDENTICAL`, and unsharded `func_lockstep` compared `5,615,865` states across `2,600` routines with `0` mismatches.

#### Remaining spike fixes: D3D12 `submitLock`, startup hold, warmup, overrides, slice cap, and DOS read-seek (6 December 2026)

Diagnosis on `r39-spike-diag` found that the overnight `airair 5G–7G` (`140–350 ms`) and `runway 3G` failures came from a stale frozen binary predating the `g_rlive_base = ~0u` commit (`6b10be9e`), plus six remaining spike causes fixed in code:

1. **D3D12 `submitLock` contention (`busy`/`long1`/`secret` `1 ms / 33 ms` `vsync=1` sawtooth):** `src/present/gpu_compose.c` (`lazy_fence_wait`, opt-out `F117_GPU_FENCE_POLL=0`) polls lock-free `SDL_QueryGPUFence` with `SDL_DelayNS(250000)` (500 ms safety cap) before `SDL_WaitForGPUFences` so Stage A never blocks inside SDL3 D3D12's `renderer->submitLock`, and `src/host/main.c` moved the 600-frame `work_meter_frame_cyc` sort/`fprintf` past `SDL_RenderPresent`.
2. **Wasted `g_vgame_start_hold` main-thread compose & 315 MB CPU pool allocation (`44–76 ms` on first 2 frames of `VGAME.EXE`):** `src/present/remaster_live.c` (`remaster_live_compose`) moved the 315 MB CPU raster pool below the GPU fast-path return, and `src/host/main.c` skips synchronous `remaster_apply` + `convert_fine`/`remaster_true_colour` while `start_hold_discard` is active (preserving R53/R67/R89 release criteria).
3. **First-frame thread/GPU buffer warmup & unused 465 MB fallback buffers (`picture 1` & `picture 2`: `24–30 ms` -> `<= 12 ms`):** Added `remaster_live_warmup()` (`src/present/remaster_live.h` / `remaster_live.c`), `setup_pool_ensure` / eager per-set GPU buffers in `gpu_compose_make_targets()` while deferring unused `pixbufs[]` / `s->down` buffers off the fused HW path (`src/present/gpu_compose.c`), and `s2_warmup()` + `proj_scene` warmup in `src/host/main.c`.
4. **Quadratic `place_overrides()` module-load stall (`PLAYER.EXE` 49 ms, `START.EXE` 18 ms, `VGAME.EXE` 21 ms -> `< 1 ms`):** `src/recomp/recomp.c` replaced the `O(N_ov * N_regions * N_runs)` loop with collect + `qsort` + binary search.
5. **Unbounded `while (H.m.cpu.icount < target)` catch-up loop (`START.EXE` / uncomposed `0G–1G` up to `71–233 ms`):** `src/host/main.c` added an 8 ms wall-time cap (`F117_RUN_SLICE_CAP_MS=0` disables) after at least one slice outside `--seek` and fixed-cadence replay.
6. **DOS `INT 21h AH=3Fh` read-seek thrashing (`stflt.3dx`/`lb.3DX`/`photo.3dx` loading: `35.6 + 29.9 ms` -> `< 12 ms`):** `src/machine/machine.h` (`dos_file.cached_size`) and `src/machine/dos_files.c` cache file length lazily across sequential small reads instead of seeking to EOF twice per read.

**Post-fix verification (`build\f117a.exe` SHA-256 `1C4A2129F7ABE4858CC8EDA7E69DCC6A955ABA5E5E671AFFB6AFDD03FB96EF6B`):**

- **Hidden `long2 0..900M` (`25,658` frames, `F117_NO_VSYNC=1`):** `0 > 33 ms`, only 2 frames `> 12 ms` (`841.91M: 12.03 ms`, `842.22M: 23.36 ms` during `VGAME` loads), all composed frames `<= 12 ms`, `[setup] 60 pictures: mean 3.82 ms, worst 7.04, 0 over 12 ms`, `[work-meter]` `median 0.06 p99 0.57 max 0.81 ms; over 33: 0`.
- **Hidden 7-flight checks & 4K captures (`after_dosfix/suite7`, `pictures_24`):** `busy_v` (`max 18.27 ms`, `0 > 20`, `0 > 33`; `compose_ns` `0.68–0.81 ms`, `wait for the worker` `2.78–2.95 ms`), `long1_v` (`max 20.44 ms`, `0 > 33`), `secret_v` (`max 30.40 ms`, `0 > 33`), `long2_14g` (`p95 12.85`, `max 17.55`, `0 > 20`), `airair_5g` (`max 14.69`, `0 > 20`), `airair_75g` (`max 13.49`, `0 > 20`), `late_95g` (`max 11.16`, `0 > 20`), `runway_all` (`0..4.7G`, `48,952` frames, `p95 6.22`, `[work-meter]` `0 > 33`). All 24/24 phase-matched 4K captures (`long2`, `late`, `busy`) matched byte-identically.
- **Visible `3840x2160 @ 60 Hz`, `vsync=1` checks (`after_dosfix/visible`):** `busy_1g` (`59.99 fps`, `p50 16.63`, `p95 17.46`, `max 23.83`, `0 > 33 ms` — sawtooth eliminated), `long2_0g` (`59.94 fps`, `max 30.74`, `0 > 33 ms`), `long2_14g` (`59.98 fps`, `max 20.30`, `0 > 20.9 ms`, `0 > 33 ms`), `airair_75g` (`60.00 fps`, `max 28.09`, `0 > 33 ms`, composed `[work-meter]` `median 4.09 ms, p99 5.41 ms, max 5.60 ms; self-caused 0; over 33: 0`).
- **Full regression gates:** `private/step6/gate.sh gate_20261206_r39_spikes` returned **GATE-PASS** (stage 1: 20 min, stage 2: 10 min; `dd47aec12ff0547b`; 12/12 guard streams `IDENTICAL`; 3,481 live pictures `0` diff per distance; both 4608x1800 shots `0` diff; 12/12 host acceptance; 12-shard `func_lockstep` `0` mismatching; `805/805` + `57/57` CTest). Standalone `ctest -E func_lockstep` (`862/862`), `63/63` route parity pairs (`IDENTICAL`), unsharded `func_lockstep` (`2,600` routines, `5,615,865` states, `0` mismatching), and `34/34` Desktop/ONTests SHA-256 hashes all passed.
- **Remaining to close R39:** `PresentMon_x64.exe` requires Administrator ETW privileges (exited `rc=1` unelevated); a frozen elevated capture kit (`D:\F117A-Scratch-Files\r39-presentmon-20261206\run_presentmon.ps1`) is prepared to capture display-side ETW intervals (`MsBetweenDisplayChange`) alongside `present.txt` across the fresh 42-run visible matrix.

#### Startup composed warmup and `airair 4G`/`7G` HW overflow fixes (7 December 2026)

Diagnosed the two remaining causes from the 6 Dec elevated PresentMon `quick` run (`runs/quick-20261206-pre-fix`):

1. **Universal ~0.2 s first-composed GPU spike (`long2 14.8 s`, `runway 22.6 s`, `busy 34.4 s`, `airair 338.2 s`):** Hoisted `F117_STAGE2_START_HOLD` above boot copies and used async `s2_pair_launch()` instead of synchronous `remaster_stage2_pair()` under `s2_start_hold` (`src/host/main.c`), pre-allocated `32 MB` `hw.vb` + `36 MB` `hw.up` under `hw_on()`, and added `gpu_compose_warmup_pass()` (`F117_GPU_HOLD_WARMUP=0` disables; `src/present/gpu_compose.h`, `src/present/gpu_compose.c`) so first-pass shader/render-target setup completes while the loading screen holds (`runway` `28.84 s` was confirmed an external one-off OS/DWM stall absent in repeat runs).
2. **`airair` (`airair_type7`) `4G` (`4.76 G`) & `7G` (`7.93 G`) stalls (`76 + 56` missed refreshes, `MsGPUActive` up to `53.4 ms`):** `far_scenery` pushes `~41k` objects (`122k–138k` records / `~200k` triangles), overflowing `HW_SEGS = 8192` and falling back to the `196 ms` compute compositor. Replaced the fixed `hw_seg_t seg[8192]` array with dynamically growing `vec seg` (`hw_seg_push`, pre-reserved `1024`, freed in `gpu_compose_destroy`) and added lossless post-`hw_tie_counted` NDC `[-1, 1]` viewport culling in `hw_build_job` (`src/present/gpu_compose.c`).
3. **Discarded micro-optimization trials:** Three additional ideas were prototyped and dropped before delivery — asymmetric upper-sky `far_cull` (`F117_FAR_UP_ASYM=1` clipped lower margins on `long2` because `+Y` is up in F-117A camera space), while HW pipeline/stencil state deduplication + parallel `s2_rigid_objects` showed only `~0.11 ms` difference within host variance (`13.32` vs `13.43 ms` `airair` p95).

**Verification (`build\f117a.exe` SHA-256 `ABB61D00CDF255B9EADD46167302F08018E3075B6CD30A7838253974C4FAC277`):**

- **Hidden 7-flight timing (`suite7_final`, identical C source):** `0` self-caused frames `> 33 ms` across all 7 flights (`airair` `0..9.6 G` `p50 5.72 / p95 12.21 / max 28.44 ms`, start `max 8.18 ms`, `4G` `p95 14.44 ms`, `7G` `p95 16.42 ms`, worker `p95 7.63 ms`; `busy` `p95 8.28`; `late` `p95 10.62`; `long1` `p95 11.08`; `long2` `p95 14.89`; `secret` `p95 13.27`; `runway` `p95 9.84`, `1` OS-preempted `>33`). Post-revert recheck (`suite7_recheck`, `airair` on `ABB61D00...`): `0` self-caused `> 33 ms` (`1` OS-preempted `34.09 ms`, worker `p50 5.54 / p95 8.14 ms`).
- **Parity, gates & kit refresh:** `24/24` byte-identical 4K captures, Quick CTest `42/42` (`6.85 s`), `63/63` route parity `IDENTICAL`, isolated `private/step6/gate.sh gate_20261207_r39_final` (`F117_FLAT_UNSCALE=0`) **GATE-PASS**, `ONTests` (`34/34`) and `r39-presentmon-20261206\frozen\` (`35/35`, `runs\quick` archived as `runs\quick-20261206-pre-fix`) refreshed for elevated PresentMon verification.

#### Fused HW resolve, edge bbox scissor, full PSO warmup, and CPU Stage-2/record headroom (7 December 2026, later)

Seven further lossless GPU + CPU optimizations landed behind opt-out env vars (`=0` disables each):

1. **Fuse `hw_resolve` into `replace_hw_tex.hlsl` (`F117_FUSE_HW_RESOLVE=1`):** `src/present/gpu/replace_hw_tex.hlsl` and `src/present/gpu_compose.c` bind `pt[0..3]` and `tpal` directly in `preplace_tex`, skipping the full-screen `tout` render-target pass (`~66 MB/frame`) and skipping resolve work on unreplaced cockpit/HUD pixels while keeping fallback to `hw_resolve` when `wide_out`/`pexport` or `F117_FUSE_HW_RESOLVE=0` applies (`CMakeLists.txt` adds `band_palette.h` dependency).
2. **Point-light bounding-box scissor & clean-skip on `edge[0..1]` (`F117_HW_EDGE_SCISSOR=1`):** `hw_build_job` computes the active `is_point` bounding box per chunk; `hw_begin` unions it into `SDL_SetGPUScissor` on the two `edge[0..1]` line-info passes and skips re-clearing clean `edge[0..1]` textures when `info_count == 0` (`src/present/gpu_compose.c`).
3. **Dual-set all-PSO + `preplace_tex` warmup (`F117_GPU_HOLD_WARMUP=1`):** `gpu_compose_warmup_pass()` initializes both `set[0..1]`, all active HW pipelines (`< HK_POINT`, `HK_EDGE_*`, `HK_POINT`), and `preplace_tex` (`targets[0..1]`) during the loading hold (`src/present/gpu_compose.c`).
4. **CPU `picture_ns` optimizations (`src/present/remaster_live.c`):** (a) bit-exact inline `s2_clamp32()` eliminating `ucrtbase!llround` calls; (b) in-place `*dst = *src` output in `stage2_blend_part()` with env lookups hoisted out of the loop; (c) targeted scalar zero-init in `rec_par_job()` eliminating the `320`-byte `memset` per `gpu_trace_rec`; (d) reusable scratch buffers + parallel skip-constant-byte LSD radix sort (`F117_STAGE2_PAIR_RADIX=1`) in `stage2_pair_run()`.

**Verification (`build\f117a.exe` SHA-256 `84385B8BA140B15683871F36E0619E48336135CE9FF2B41A32D06BCBC2E98684`):**

- **Phase A alone (`suite7_phaseA`, `airair` `0..9.6 G`):** `wall 316.4 s -> 291.9 s`, `comp` `p50 6.54 -> 5.66 ms` (`-13.5%`), `p95 13.43 -> 12.38 ms`, `>16.7: 438 -> 100` (`-77%`), `>33: 0`, `airair[7G]` `p95 18.36 -> 16.58 ms` (`>16.7: 146 -> 59`).
- **Combined Phase A+B (`suite7_lossless_all`, all 7 flights strictly alone):** `0` self-caused frames `> 33 ms` post-seek across all 7 flights; `airair` (`0..9.6 G`, `n=36,313`): `wall 272.2 s` (`-14.0%`), `comp p50 5.39 ms` (`~185 fps`), `p95 11.82 ms`, `>16.7: 42` (`0` worker frames `>16.7`, `15` CPU bursts `19–22 ms`, `27` OS-preempted), `airair[start]` `p50 3.85 / p95 7.22 / max 8.00 ms`, `airair[4G]` `p50 8.03 / p95 13.95 ms` (`>16.7: 7`), `airair[7G]` `p50 8.73 / p95 15.93 ms` (`>16.7: 12`, down from `146`), `worker p50 4.96 / p95 7.44` (`pic p50 4.06 / p95 6.25`, `cmp p50 0.91`); other 6 flights `worker p95`: `runway 5.79`, `late 6.58`, `long2 8.60`, `long1 6.57`, `busy 5.42`, `secret 8.28 ms` (`secret >16.7` `70 -> 3`).
- **Parity & Gate:** `580/580` Stage-2 pairings (`F117_STAGE2_PAIR_CHECK=1`: `0 differ`), `24/24` byte-identical 4K captures, Quick CTest `42/42` (`10.36 s`), `63/63` route parity `IDENTICAL`, isolated `private/step6/gate.sh gate_20261207_lossless_opts` (`F117_FLAT_UNSCALE=0`) **GATE-PASS** (`stage 1 17 min, stage 2 9 min`), and `34/34` ONTests & PresentMon `frozen/` refreshed.


## The default renderer at 4K 60 (9-10 December 2026, R101)

Measured in a visible full-screen 3840x2160 window at 60 Hz with vsync, Draw distance Maximum, sound to a dummy device, each flight replayed from a seek with the first 5 s
left out; the PC idle for 45 s before each run and the GPU near idle (logged). Scripts and results: `D:/F117A-Scratch-Files/default4k-1209/` (`baseline.py`, `base*/result.txt`).

**Before** (build 47bf37e2, the default a player gets, against the opt-in fast path): the default gave 59.9 (runway), 57.3 (busy), 47.6 (late), 48.8 (long1), 41.8 (secret),
39.3 (airair), 36.8 (3 Dec flight) and 33.6 (long2) pictures a second; the fast path 57.7 to 60.0. The 7 December PresentMon proof that closed R39 was the fast path, not the default.

**Where the time went** (`F117_LOOP_TIMING`, `F117_PROFILE`, `F117_WIDE_WALK_STATS`, `F117_SLOW_FRAME_TRACE`): the GPU is not the limit (8 to 10 ms a picture, `F117_GPU_TIMESTAMP_LOG` with
`F117_GPU_TIMESTAMP_LAZY=1`; without the lazy switch the log itself waits on the GPU every picture). The worker takes 8.8 ms. The machine's thread did three things in turn: the game's step (3 to 4 ms),
on every fourth picture the draw-feed collection (4.4 ms), and the render copy (11.2 ms on the busy part of long2: 7.8 ms of it the far scenery, whose `qsort` of about 23,000 picks alone took
1.9 ms). Almost all of the 991 passes over 16.7 ms in a long2 run were passes that closed a game step. Overlapping the copy with the worker (the old wait) does not help: both use the CPU's helper
threads, and each then takes about twice as long (the worker 8.8 to 16 ms). The late-picture skip of issue #4 (R95) leaves them in turn, which is why it is the better setting.

**Changes, all with the same output** (`F117_COPY_FP`: the fingerprints of all 1,527 render copies of long2 from 0.9 to 12.6 G, fixed cadence, identical to the build before; two runs of one build are
identical, so the check is sound):

| Change | Effect |
|---|---|
| The pick sort is the platform `qsort`'s own algorithm (`src/present/farsort.h`, the Universal CRT's median-of-three quicksort) on 16-byte records with the comparison inlined; `farsort_selfcheck` compares it with the platform `qsort` before the first use and a platform whose `qsort` differs keeps its own. `F117_PICK_QSORT=1` calls `qsort` itself. Test `present_far_sort`: 5,808 arrays, ties plentiful, 0 differ | 1.9 ms to 0.75 ms |
| The native placements on the helper threads take 16 picks at a time from a shared counter (`nat_part`), not equal blocks: the picks are sorted farthest first, so the nearest, most detailed ones came last and one thread finished alone | placing 3.1 ms to 1.4 ms (with the next row) |
| `F117_CHOOSE_THREADS` (the copy's pool: choosing, placing, committing) defaults to 8 with 16 or more logical cores on a large picture, as the composite's, else 4 | about 1 ms |
| The collector thread (`F117_COLLECT_THREAD`, the replay of each closed game frame on a helper) is on by default; `=0` turns it off; fixed-cadence replays use its synchronised mode | 4.4 ms off every fourth pass |
| The 60 ms of silence that starts the sound queue is queued whenever feeding starts (the start of the loop, the end of a seek, a return to normal speed), not once before the start-up work (R98) | 1 to 4 dry spells a run to none |

The copy went from 11.2 to 8.3 ms (hidden, long2 at 12 to 14.4 G); the far scenery from 7.8 to 4.8 ms.

**After** (visible, the committed build 8270ddce, the late-picture skip on, all eight flights, `D:/F117A-Scratch-Files/default4k-1209/base4/result.txt`; before in brackets: pictures a second, share of
intervals over 20.9 ms):

| Flight | After | Before |
|---|---|---|
| runway | 60.0, 0.16% | (59.9, 0.2%) |
| busy | 60.0, 0.12% | (57.3, 7.1%) |
| long1 | 59.5, 1.1% | (48.8, 39%) |
| late | 59.2, 3.3% | (47.6, 39%) |
| 3 Dec flight | 56.3, 7.0% | (36.8, 100%) |
| secret | 54.3, 21.6%, none over 33.4 ms | (41.8, 47%, 948 over 33.4 ms) |
| long2 | 49.4, 33% (three other runs: 55.7 to 55.8, 9.9 to 10.2%) | (33.6, 100%) |
| airair | 46.0, 32%, 1,095 over 33.4 ms, p99 58.7 ms | (39.3, 38%, 2,656 over 33.4 ms) |

The sound ran dry 0 times and the game fell behind real time by 0 ms in every run. The worker's p99 is 11 to 14 ms (17.5 on secret). Runs of one flight vary by several fps (the GPU was 12% busy before
these runs and 1 to 10% before earlier ones; Windows and the vendor overlay account for some); read a difference of under 5 fps as noise.

**Slow copies at the turns** (commit 94b99387). About 4% of copies cost 11 to 14 ms: the batch declined the picks whose model template was captured under an older light (`F117_FAR_SLOW=MS` prints each slow copy's split and the decline reasons; reason 4, "light differs"), and the one-at-a-time path placed them. Now, after the game's own placement of a pick refreshes a template, the declined picks are made again by the batch (`F117_FAR_REBATCH=0` turns it off): 365 slow copies in one turn became 6, fingerprints identical on four flights (31,377 copies).

**The game window was behind another window** (commit be66e2e2). A game started by a script or a launcher opened behind the window in use, and Windows composed it instead of flipping it to the screen: the same long2 run gave 57.9 pictures a second in front and 51.1 behind VS Code. That was why the first run after a rest was fast and a repeat slow, and it skewed the measurements above. The game now takes the foreground when it starts (`F117_NO_FOREGROUND=1` leaves it; hidden windows are left alone), and the present log's display line records `fullscreen=` and `foreground=`.

**Objects of several parts, natively** (R101, 10 Dec). Airair's slow stretches were about 110 objects a copy with turning or separate parts (radar sites), always placed by the game's emulated code (11.5 ms a slow copy). They now have templates of their own, kept by the detail level the game picks by depth (its part stream gives the parts and their pivots): a part's matrices and light come from the template, its translation is the base's plus the template's constant difference (`120A:043C`), its eye the base eye less the pivot through the part's own rotation (`1452:021B`). A template holds while the camera, the light and each part's angle word (the settings table at `[7D4E]`) are unchanged; a part that turned sends the object back to the game. The darkening byte is the one the game's own placement sets (by the drawn level's depth), so nothing changes on screen: see below. Checks: `F117_MULTI_CHECK=1` rebuilds each game-placed object's pose from the template and compares every pose word (2,632 objects, 0 differ); the copies' primitives are identical on airair (`F117_COPY_FP`, `F117_COPY_DUMP=N` writes copy N's primitives and records). Hidden, airair 0.6 to 4.2 G: copies over 6 ms of far scenery 641 to 262, their mean 16.4 to 6.8 ms, the most 34.8 to 20.3 ms. Two things differ from before: the game's own records for those objects (its fills, `X 46`, and the geometry records `G` and `V`) are not made, as for every object placed natively; and the copy runs fewer emulated instructions, so in 1 of 145 pictures a cockpit lamp (BRAKE) went out one picture later. `F117_NATIVE_MULTI=0` turns it off. The fade (owner, 10 Dec 16:41, after before/after pictures): every far object now has R47's fade by its true depth, also those the game places itself (the first of each model in a copy, which the game's own `E2B6` darkened by the drawn level's depth) and those of several parts: while the renderer reads a game-placed far pick, `DS:48C4` holds the pick's own darkening byte (`rerun_far_darken`) and is put back at once, so the copy's state is unchanged. On airair it darkens 7 to 12 distant specks a picture; `F117_FAR_FADE_ALL=0` restores the game's fade for them.

**Measured again with the game in front** (visible, build be66e2e2, before the multi-part change, `base7/result.txt`; pictures a second, share of intervals over 20.9 ms, interval p99, worker p99):

| Flight | Result |
|---|---|
| runway | 60.0, 0.03%, 18.9 ms, 12.7 ms |
| late | 60.0, 0.04%, 19.0 ms, 12.7 ms |
| long1 | 60.0, 0.08%, 18.9 ms, 12.3 ms |
| busy | 60.0, 0.10%, 18.7 ms, 13.8 ms |
| 3 Dec flight | 59.8, 0.05%, 18.9 ms, 10.9 ms |
| secret | 59.5, 3.3%, 22.6 ms, 17.3 ms |
| long2 | 57.4, 0.85%, 20.7 ms, 10.7 ms |
| airair | 49.5, 28.6%, 49.1 ms (760 over 33.4 ms), 12.7 ms |

The sound never ran dry and the game never fell behind real time. Sixty is held on five flights; the 12 ms p99 is not met anywhere: the machine's thread runs the game step (3 to 4 ms) and the render copy (about 8 ms) back to back every picture.

**Next (owner, 10 Dec).** (1) Run the render copy one picture ahead on its own thread, its output identical (one frame of latency, which the owner accepts). The opt-in fast path is not this: `F117_PIPELINE` pipelines the worker's setup (it added nothing measurable on its own) and `F117_STAGE2` replaces the per-picture copy with per-step scenes blended, which changes the output. (2) Then make the copy cheaper, each step proven the same way, towards 120.

**The copy one picture ahead** (`F117_COPY_AHEAD=1`, opt-in while it is measured). At the end of a pass that handed a picture to the worker, the main thread publishes and plans the next picture, as the early copy would at the start of the next pass, and a thread of its own (`render-copy`, `copy_ahead_main`) runs that picture's copy while the main thread presents and runs the game's next step; the next pass takes the finished copy where the early copy ran. For a given clock the plan, and so the copy, is the one the default makes; the picture is drawn one pass later (one frame of latency). The copy works on snapshot machines and writes only its record list and the copy's scene instance (`rerun.c`'s per-copy state is already per thread for Stage 2's copy thread); the main thread waits for it (`copy_ahead_drain`) before a seek, a live setting change and the end, and the copy is not started during a seek. Check: long2 from the start, fixed cadence, the 758 copies after the first 60 (the start of a run is not repeatable, with or without it) identical in order to the default's. `F117_COPY_AHEAD_LOG=1` prints the copy's time on its thread and the loop's wait for it.

**The default's main thread per picture** (visible, build 1084558d, `cost_ns` of the present log; median, p95, p99 ms): runway 6.2, 7.5, 8.0; late 6.2, 7.6, 16.2; long1 6.6, 8.1, 16.0; busy 5.6, 16.2, 16.8; 3 Dec flight 7.6, 16.0, 17.4; long2 8.5, 18.2, 19.8; secret 5.2, 19.0, 21.1; airair 7.5, 13.1, 22.3. The slow passes are the ones that run a copy. The worker's p99 (12.4 to 17.4 ms) is mostly its GPU setup (`gpu_begin`, 6 to 8.5 ms median, building the vertices on the CPU; the GPU itself takes about 6 ms a picture) and the 2D picture (3 to 4 ms). The helper pools together (the composite's 8, the copy's 8, the GPU setup's 8) oversubscribe the 7950X's 16 cores when they overlap: hidden, long2 at 12 G, 6 + 6 instead of 8 + 8 took the worker from 10.5 / 13.4 to 8.9 / 10.6 ms (median / p99) and the copy from 8.5 to 8.0 ms. `F117_SETUP_THREADS` sets the GPU setup's pool.

**Two measuring faults, 10 Dec.** (1) The stats counted pictures from 5 s after the first one, but a replay seeks flat out to its start point first and shows pictures meanwhile (airair 53 s of them, to clock 5.4 G; long2 and secret similar): the numbers mixed the seek with the flight, and the copy ahead is off during a seek by design. `D:/F117A-Scratch-Files/default4k-1209/restat.py` counts from 5 s after "replay seek done". (2) The taskbar stayed over the full-screen game after another window had had the focus for a moment (a dialog, a script's console): Windows then composes the game. Sampling the window at the screen's bottom edge showed it on top for 40 s of an airair run while the game was in front. The game now marks its window as full screen (`ITaskbarList2::MarkFullscreenWindow`) and, while full screen and in front, checks the bottom edge once a second, marking it again and putting the taskbar back under it; the log's last lines give the checks and the times it was found on top (`[taskbar]`); `F117_NO_FULLSCREEN_MARK=1` leaves it.

**The copy ahead, measured** (visible, `base9`, counted from 5 s after the seek; pictures a second, share of intervals over 20.9 ms, the main thread's p99 per picture; the default of `base8` in brackets): airair 60.0, 0.03%, 1.0 ms (55.9, 15.1%, 13.3); long2 60.0, 0.00%, 1.2 (58.4, 0.28%, 10.7); secret 60.0, 0.05%, 1.0 (60.0, 0.00%, 6.3); busy, late, long1 and the 3 Dec flight 60.0, at most 0.02%, 1.0 to 1.3 (60.0, at most 0.04%, 7.7 to 9.0); runway 59.9, 0.23%, 1.0 (59.9, 0.35%, 8.1): its late intervals are all at 1.30 to 1.35 G, the entry into the flight's 3D view, with or without the copy ahead. The worker's total is one frame (median 16.6 ms) with the copy ahead: its GPU setup waits there for the GPU to finish the buffer set's previous picture, which the display's vsync holds back (`fence_ns`, a new last column of `F117_WORKER_TIMING`, gives that wait). These runs were taken before the taskbar fix.
each slow copy's split and the decline reasons; reason 4, "light differs", is the whole cause). The one-at-a-time path then places them (9 to 12 ms) after the game's own placement of the first of each
model refreshes its template. They are the turns, where the camera-space light changes every picture. The exact fix re-runs the batch for a model's later picks after its first game-placed pick.
Airair and secret stall the machine's thread for 30 to 60 ms at a time (1,095 intervals over 33.4 ms on airair; the worker is not the cause, p99 13.7 ms); that is not traced yet. The target (60 pictures a second with a p99 of 12 ms) is met on runway and busy and nearly on long1 and late.

**Hot moments, the taskbar and the worker's split** (10 Dec evening, build e816dd62 with the fade; `D:/F117A-Scratch-Files/default4k-1209/basehot`, `hid`, `restat.py`). Visible full screen 4K, airair 5.4 to 6.0 G (counted from 5 s of wall time after the seek): default 52.4 pictures a second, 34% of intervals over 20.9 ms, main p99 13.1 ms; copy ahead 60.0, 0.03%, main p99 1.0. The worker with the copy ahead: total p99 18.1 ms, of it the fence wait (vsync-held) p99 11.5, its work (total less the fence) median 10.8, p99 14.4, over the 12 ms target. In the busy stretch the setup after the fence is about 7 ms a picture (vertices built 0.8 median, 3.2 p99; uploaded 1.3, 3.4: up to 517,000 vertices of 40 bytes, about 20 MB a picture), the game's picture 3.9 (p99 4.7 to 5.6), the composite 0.7 to 1.5. The vertices are built and uploaded for every picture, and must be: the render copy runs for every picture and places the scene between two game steps (`drawlive_prepare_rerun`, the plan's `t`), so each picture's scene differs (tried 10 Dec: keyed reuse of a scene's vertices found no picture of a kept scene on long2; reverted). Packing the colour (4 floats) is not lossless: band vertices carry interpolated colours and line-information vertices carry slopes in that field. Helper pools (hidden, same window): composite/copy/setup 8/8/8, 6/6/6, 6/6/4, 8/8/4 and 4/4/4 give the same work p99 (14.1 to 14.4 ms) and 60.0 pictures a second: the pools are not oversubscribed in a way that matters, so they stay as they are. Hidden runs match visible ones here (a888 hidden 60.0, 0.05%, work p99 14.1). **Taskbar:** the game's own check found the shell's taskbar on top at the bottom edge in every check (119 of 119, airair) with the window full screen and in front, and the 7 Dec PresentMon capture shows every present "Composed: Flip", never independent flip; marking the window full screen does not change that. `F117_FULLSCREEN_TOPMOST=1` (experiment: topmost while full screen and in front) and `F117_TASKBAR_DIAG=1` (rectangles and styles, once) are in the working tree, not yet tried visibly. **Measuring faults found:** `baseline_hot.py` gave long2 a seek of 1150 s, past its end clock (the flights run at different rates: airair 9 MIPS, long2 60), so its hot-moment rows were all seek; it is now 172 s. `restat.py` counted "5 s" as 45 million clocks, 0.75 s on 60 MIPS flights (earlier rows of 60 MIPS flights therefore include more of the start than intended); it now counts 5 s of wall time from the first picture after the seek.

**The copy ahead was the default from 10 to 19 Dec** (R101, owner 10 Dec; now off at 60 Hz, see [no added frame](#no-added-frame)). One difference was found and fixed first: the worker was handed the current pass's frame (its palette) with the previous pass's plan, so at a palette change the 3D view took the newer palette (1 picture in 901 of the guards' flight, 4.118 G, at dusk); the frame the plan was made from is now kept with it (`g_ca.frame`). The copies were already identical (`F117_COPY_FP`, 2,824 of 2,824, one pass later). Now every guard picture is the default's one picture later (900 of 900, Near, Far and Maximum, with and without the far aircraft). The guards turn the copy ahead off (`guards.sh`, as for hardware drawing) and the gate adds the check one picture later (`ahead`, `SHIFT=1`); gate `caheaddef` passed. Visible full screen 4K, eight flights (`base10`, counted from 5 s after each seek; pictures a second, share over 20.9 ms, intervals over 33.4 ms, main p99, the worker's work p99 with the fence wait apart): runway 60.0, 0.00%, 0, 1.0, 6.9; late 60.0, 0.00%, 0, 1.0, 8.7; long1 60.0, 0.03%, 0, 1.1, 8.2; long2 60.0, 0.02%, 0, 1.3, 10.1; busy 60.0, 0.01%, 1, 1.0, 7.2; airair 60.0, 0.03%, 1, 1.0, 13.3; secret 60.0, 0.10%, 2, 1.0, 13.1; 3 Dec flight 60.0, 0.00%, 0, 1.0, 9.0. Sound never dry, the game never behind real time. Open: the four intervals over 33.4 ms (airair 6.467 G 45.5 ms, busy 7.791 G 39.5, secret 8.422 G 43.4 with the main thread at 0.6 to 1.0 ms, and secret 8.466 G 35.0 with a 34.4 ms main pass), none at a 3D entry; the worker's work over 12 ms on airair and secret (their busy stretches; median 5.5 to 5.9); the taskbar on top in every check of every run but the first after the PC was idle (runway: 0 of 79), with the game in the foreground in all eight.

<a id="no-added-frame"></a>**No added frame at 60 Hz** (R101, 19 Dec; the owner's budget: one added frame allowed, none preferred). The copy ahead shows each picture one pass later, so once the picture had its own thread the question was whether 4K still held 60 without it. Hidden 4K hot windows (`D:/F117A-Scratch-Files/lat1219`; pictures a second, interval p99 ms, plan age ms: from the state a picture is built from to its hand-off, the display's own delay not included), copy ahead then none: airair 60.0, 17.1, 43.2 then 60.0, 17.3, 26.7; long2 60.1, 17.0, 42.2 then 60.1, 17.0, 25.7; secret 60.0, 17.2, 44.0 then 60.0, 17.2, 27.4. Visible full screen 4K, eight flights, copy ahead off (`release60-1219`; pictures a second, slowest interval ms, hitches): runway 60.04, 18.9, 0; late 60.00, 17.2, 0; long1 59.99, 33.6, 1; long2 60.02, 19.5, 0; busy 59.98, 33.5, 2; airair 60.00, 18.8, 0; secret 60.00, 18.9, 0; 3 Dec flight 60.00, 17.5, 0; sound never dry. The copy-ahead run of 18 Dec (`release60-1218`) had 16 hitches (runway 1, long1 1, busy 4, airair 10). The health line's "pictures late" equals the picture count in both runs, so it says nothing here. The copy ahead stays on with High-refresh, where the two copies in flight (`F117_COPY_AHEAD2`) build on it, and `F117_COPY_AHEAD=1` or `=0` forces it either way; the gate still checks it one picture later (`ahead`); the guards pin it off as before. Gate `zerolat` passed.

<a id="copy-beside-a-late-picture"></a>**The copy beside a late picture** (R101, 30 Dec; `F117_TIGHT_COPY=0` turns it off). Issue #4's late-picture check stands before the early copy, so since 9 Dec the copy started only when the worker had finished: one after the other. That fits a refresh while both are short. With the Macintosh graphics in the heaviest stretch of airair (clock 5.98 to 6.12 G) drawing took 7.6 ms and the copy 12.6, and the flight fell to 47 pictures a second; the DOS graphics stood at the edge (59.1). Now, when the last pictures' drawing (without its wait for the GPU) and copy together exceed the refresh less 3 ms, the main thread makes the next copy while the worker still draws, on itself, and leaves it where the copy ahead leaves its own (`tight_copy`, main.c); the same pairing of plan and palette, and the same discards. The game runs on after the copy as before. A left-over copy older than a quarter of a second is dropped. Visible 4K: airair 60.00 with either graphics, no interval over 18.4 ms ([table](mac-graphics.md#speed-at-4k)); plan age in that stretch 31.7 ms (35.1 before), elsewhere 31.6 (31.0 to 31.4 before). Fixed-cadence replays, seeks and picture checks never take this path, so the guards do not cover it; the copy itself is the one they cover. The plan age of 31 ms is higher than the 27 measured on 19 Dec, before this change too; not looked into. Gate `tight1230` passed.

<a id="one-frame-and-hitches"></a>**One frame in flight, and the last hitches** (R101, 19 Dec). *One frame:* SDL's GPU renderer asks for one frame in flight, but its Direct3D 12 backend keeps one fence per swapchain buffer and has at least two, so two frames could queue. [tools/sdl-one-frame.inc](../tools/sdl-one-frame.inc), applied to the pinned SDL 3.4.8 by [cmake/GpuTimestamps.cmake](../cmake/GpuTimestamps.cmake) (`F117_SDL_ONE_FRAME`, on), also waits for the newest presented frame; `F117_SDL_TWO_FRAMES=1` restores SDL's own. PresentMon, visible 4K: present to GPU done 33.3 to 16.5 ms, present to display 49.0 to 32.8 ms, Independent Flip. Eight flights with it (`D:/F117A-Scratch-Files/hitch1219/runs5`, power setting below): 60.0 pictures a second on all, slowest interval 16.8 to 17.3 ms, 0 hitches, sound never dry. *Hitches:* with the copy ahead off or on, 1 or 2 single 33 ms intervals in a 3-minute flight remained (busy, long1). At each, PresentMon shows the late picture finished on the GPU in time yet shown a refresh late; the GPU timestamps (`F117_GPU_TIMESTAMP_LOG`) show every GPU job about 35% slower from that moment; `nvidia-smi -lms 20` shows the RTX 3060's memory clock stepping 5001 to 810 MHz for about 250 ms every 5 s at 40-45% load (power management *Normal*). Not the cause: buffer growth (only at start), the compositor (Independent Flip throughout), the copy ahead, a deeper queue (two frames hitched too). With *Prefer maximum performance* the clocks stay at P0 and the eight flights had none. A program cannot hold the clocks through Direct3D, so the README tells players the setting. An SDL-only change refreshes `build/SDL3.dll` only when `f117a` relinks (the copy is its post-build step): touch a source after changing the patch.

**The picture beside the setup** (R101, 10 Dec; `F117_PICTURE_THREAD=0` turns it off). The worker started the GPU's scene (vertex build, upload, command recording: 1.5 to 8 ms) and only then drew the game's own picture (4 to 5 ms), though neither reads what the other writes (the setup reads the render copy's scene, the picture the steps' records; `F117_PIPELINE`'s setup thread already ran the two side by side). The picture now has its own thread (`present-picture`) and the worker waits for it after the setup; `picture_ns` in the worker log is then the wait past the setup. Gate `picthread` passed, every guard picture identical. Hidden 4K, worker work (fence wait apart), before and after: airair p50 6.0 to 2.1, p99 13.7 to 9.6, pictures over 12 ms 861 to 0-3 of 9,000; secret p99 12.6 to 8.5; busy 7.4 to 4.0. The rare 25-45 ms worker stalls (the intervals over 33.4 ms) were, by `F117_HW_TIMING=1`'s `[hw-slow]` line, in recording the GPU command list, not in the build, the map or the copy; in four runs since, none over 20 ms, and the slowest (8-9 ms) were in recording the copy pass, three upload calls (the thread descheduled, or SDL's own work: not found).

**Visible, with the picture beside the setup** (`base11`, build 7f5e9d5d, 10 Dec 21:05; full screen 4K, eight flights, counted from 5 s after each seek; share over 20.9 ms, intervals over 33.4 ms, main p99, the worker's work p99): runway 0.00%, 0, 1.0, 3.2; late 0.00%, 0, 1.0, 4.8; long1 0.00%, 0, 1.1, 4.9; long2 0.04%, 0, 1.0, 6.8; busy 0.02%, 0, 1.0, 3.5; airair 0.01%, 0, 1.0, 8.2; secret 0.00%, 0, 1.0, 8.7; 3 Dec flight 0.00%, 0, 1.1, 5.8. All 60.0 pictures a second, interval p99 17.3 to 17.8 ms, sound never dry, never behind real time. The rest of the worker's 16.5 ms is the wait for the GPU's previous picture, paced by vsync. Left: the taskbar was on top in every check of seven flights (runway 0 of 79), and the owner saw it.

**Taskbar and the rare stall** (R101, 10 Dec, gate `palalign`, guards identical). The taskbar: the game window is now topmost while it is full screen and in front (`F117_FULLSCREEN_TOPMOST=0` turns it off), and drops that at once when it leaves the front, full screen or view. Visible, late, busy and airair (`base12`): the taskbar on top 0 of 83, 172 and 274 checks (before: every check), 60.0 pictures a second. The rare 25-45 ms worker stall, seen once more there (airair 5.964 G, 44 ms, the GPU setup 29 ms past its fence wait): SDL's D3D12 upload makes a new buffer (`D3D12_INTERNAL_CreateBuffer`) for every texture upload whose source offset is not a multiple of 512 (`D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT`, SDL_gpu_d3d12.c), and the palette's offset in the scene's upload was the vertices' size; now it starts at the next 512-byte boundary. `F117_HW_TIMING=1`'s `[hw-slow]` had put every slow upload in recording, and the 8-9 ms ones in the copy pass that holds that upload. Checked hidden after the change (4K, `F117_HW_TIMING=1`): no `[hw-slow]` line in four runs (airair twice, busy, secret; before, one or two a run), the worker's work at most 13.1 ms (before 30 to 49 at the stalls). Same window, same hour, the build before the change: p99 11.9 ms and two slow uploads; after: 11.5 and none. Both are about 2 ms above the 20:20 runs (9.6): the PC was slower that evening, not the code.

**Visible, final** (`base13`, build 91693930, 10 Dec 23:18; eight flights, counted from 5 s after each seek; share over 20.9 ms, main p99, the worker's work p99): runway 0.00%, 1.0, 3.2; late 0.00%, 1.4, 4.5; long1 0.00%, 1.1, 4.5; long2 0.00%, 1.0, 6.5; busy 0.00%, 1.0, 3.3; airair 0.01%, 1.0, 7.9; secret 0.00%, 1.0, 8.2; 3 Dec flight 0.00%, 1.5, 5.5. All 60.0 pictures a second, none over 33.4 ms, the taskbar on top in 0 checks of any flight. One picture over 20.9 ms in flight in all eight (airair 6.921 G, 21.2 ms); before the taskbar and palette changes five (`base11`). The rest over 20.9 ms are the 3D entry (runway) and the screens after secret's flight, which do not count.

**The one picture over 20.9 ms (11 Dec).** airair 6.9207 G, in `base11` and `base13`. `F117_SLOW_FRAME_TRACE=1` (hidden, `hid.py airair 766` to
6.925 G) now also prints the build's steps for each slow pass: collect, wait, apply, publish and plan each under 0.01 ms; the copy 4 to 9.2 ms; the rest
under 0.6 ms. The copy line counts the wait for the copy-ahead thread, which there takes about 14 ms (`F117_PROFILE=1 F117_PROFILE_SLOW=4`): terrain
walk to far scenery done 8.5 ms (`F117_FAR_SLOW=3`: choosing 1.0, sorting about 42,000 picks 1.6, batch 3.2, commit 1.8), far scenery to the HUD
pass 3.8 ms, the rest 2 ms. There is no stall of its own: the copy is at its peak, and the fix is the cheaper copy (step 4).

**Step 4, where the far scenery's time goes (11 Dec, hidden airair 6.0 to 7.2 G, temporary cycle counters, not kept).** The batch's helpers are busy alike
(work summed over the 8 helpers about 56 M cycles a batch, wall 7.7 M). By pick: the scene reader `remaster_scene_add_at` 60% (its own steps, about 1,740
cycles a call making 6.5 primitives: model lookup and pose 23%, vertices 24%, materials and emit 45%, the ground test 8%), finishing 18%, the pose patch
(three 632-byte copies) 14%, the template search 7%. No single step dominates: the template search, a smaller pose patch and the ground test cached by
mesh would save about a fifth together. A copy pool of 16 threads instead of 8 (16 cores, 32 logical) made the batch 20% faster (wall 8.3 to 6.7 M
cycles), as the extra threads are hyperthreads. Hidden replays are not picture-deterministic run to run (5 of 11 Tab pictures differed between two runs
with the same settings; `F117_COPY_FP` includes object serial numbers, which drift with timing), so such changes are proved by the gate's guards, not by
two hidden runs. A large cut needs less work per pick: instancing (each far object as a model and a transform, the primitives made once per model and
camera) or keeping unchanged objects between copies. Tried and dropped: copying only a primitive's used vertices in the commit (most far primitives use 1 or 2 of 16 slots) left the commit as it was (0.84 to 0.85 ms a copy, 1.4 ms median at slow copies): the partly written cache lines cost as much as whole ones.

**Step 4, instancing: the design question (11 Dec, not started; owner's go-ahead first).** Today each far pick is made into primitives on the copy's helpers
(camera-space vertices, `remaster_prim`, about 240 bytes each, 6.5 a pick), committed into the frame, paired across steps by `mesh_item` (Stage 2 blend),
turned into `gpu_trace_rec` records in painter order and rasterised. Instancing would carry a far pick as (mesh, part poses, translation, darken, shrink)
and expand it late. What has to hold: (1) the vertices the GPU draws equal today's integer camera-space ones (the rotated offsets are already cached per
mesh and matrix, `entry->offsets`; the translation add is exact), so the expansion can be moved, not changed; (2) the per-pick decisions that depend on the
translation stay on the CPU or move with it: back-face and material choice (`scene_mesh_materials`), the far-dot darkening, the ground test, the
out-of-range cull; (3) the Stage 2 pairing and the painter order see the same items (expanded lazily, or keyed per pick instead of per primitive).
The cheapest first stage: keep everything per pick on the CPU but stop materialising primitives for picks whose model and pose repeat, emitting
references into one expanded copy per (mesh, matrix, light) plus the translation, and expand only where the trace records are built. Gate guards prove
it; the airair 6.92 G peak and the eight visible flights measure it.

**Step 4, how often far picks repeat (11 Dec, hidden airair 5.4 to 6.93 G, temporary counter, not kept).** Of the drawn picks in each batch of 2,048 or more, keyed by (bank, model, shrink, level, darken, the game's darken): 8,145 batches, on average 15,130 drawn from 138 distinct keys making 21,911 primitives; the largest, at 6.927 G (the slow picture's peak), 41,422 drawn from 345 keys making 134,271 primitives. So nearly every pick repeats a model, shrink and shade another pick in the same batch already made, and only the translation differs. What still depends on the translation in the scene reader (back faces, material choice, any branch on distance in the model's own code, the far-dot darkening, the ground test) decides whether a made pick can be reused exactly; the scene reader would have to report those decisions per pick. The batch is about 3.2 ms of the 14 ms peak (scene reader 60% of it), so instancing could save about 2 ms there; the rest of the peak is the game's own drawing (3.6 to 8.2 ms) and the commit.

**Step 4, a scene memo tried (11 Dec, not kept).** The exact first stage of that reuse: per mesh (one part, no shared vertices), the last pick's primitives kept with the pose's settings, palette, base shade, matrix, darken and the planes' visibility and shades; a pick equal in all of those took them with every vertex moved by the translation difference (32-bit wrapping) and its own request number. Exact: `F117_SCENE_MEMO_CHECK`, every hit also made fresh and compared field by field, 58 million hits on hidden airair 5.4 to 6.93 G, 0 differ (four slots per mesh: 56 million, 0 differ). No gain worth its code: copies with over 6 ms of far scenery, batch median 2.7 to 2.6 ms, 95th percentile 3.1 to 3.1, the far scenery's total median 6.8 to 6.7-6.8; four slots did not raise the hits. The material walk is not what holds the batch; the rest of the pick (pose patch, part completion, vertex and plane evaluation, the far-dot test, finish) and the slowest helper's last chunk are.

**Step 4, what a smaller primitive would give (11 Dec, timing only).** A build with room for 4 vertices a primitive instead of 16 (about 96 bytes instead of 240; wrong pictures for faces of more than 4, so a bound, not a candidate), hidden airair 5.4 to 6.93 G, every copy's far scenery: median 3.0 to 2.7 ms, 95th percentile 7.0 to 5.7, batch 95th percentile 2.8 to 2.4; at the 6.92 G peak 6.9 to 5.2 ms (commit 2.0 to 0.8, batch 3.0 to 2.7). So a compact primitive (a few vertices inline, the rest of a large face in a side pool of the frame) would take about 1.7 ms off the peak's far scenery, and less off every other stage that moves primitives; about 110 places read the vertices directly. Alone it does not reach 120 (the peak copy about 14 to 12 ms).

**Step 4 (a), the primitive at 8 vertices (11 Dec).** No side pool was needed: `tools/model_census.c` (now also printing the largest material commands) over every shipped bank (`*.3DX`, every model and detail level) finds polygon commands of at most 6 edges and 6 distinct vertices, so a chained face has at most 7 vertices and an unchained one at most 6; lines are 2 a primitive, the far lights 4, and no bank holds a dot command. The frames of four flights (airair 6.92 G, long2, busy, runway) had 2 to 6. So `REMASTER_PRIM_VERTICES` is 8 and the fields are reordered without padding: 136 bytes a primitive instead of 240. The cap stays, and says so once if a face ever has more (`prim_capped`). Nothing reads past a primitive's `n`, and every compare and fingerprint goes field by field, so the pictures cannot change. Hidden airair 5.4 to 6.93 G, alternating runs (the machine slower than in the morning's runs): the far scenery at the 6.92 G peak 9.5-10.3 to 6.3-7.4 ms (commit 2.4-2.8 to 1.2-1.3), its 95th percentile 8.8 to 7.7-7.8 ms. Renderer gate `r101prim8`: GATE-PASS (hashes equal, CPU, GPU and ahead checksums identical at near, far and maximum, live 0 pixels in 3481 pictures, lockstep 0 mismatching, ctest 805 + 63 pass).

**Step 4, where the peak copy goes after (a) (11 Dec, hidden airair 6.4 to 6.95 G, about 3,640 copies, `F117_PROFILE=1 F117_PROFILE_SLOW=0.01` per copy, `F117_SKIP_COMPOSE_BEFORE=6300000000`).** Median / p90 / most, ms: the copy 6.6 / 10.5 / 14.7; start 1.1 / 1.4 / 1.7; far scenery 2.2 / 5.3 / 7.3 (`F117_FAR_SLOW=0.01`: sort 0.8 / 1.5, batch 0.9 / 2.5, commit 0.1 / 1.0); the game's own near drawing 2.3 / 3.4 / 6.9; HUD 0.8 / 0.9 / 1.5. The game's software rasterizer is not in the copy's stretches (terrain models' own faces are skipped, `F117_NATIVE_SKIP_OWN_FACES`). Visible 4K with copy-ahead (the default): airair 1.09 to 1.32% of pictures over 20.9 ms, long2 0.15 to 0.26%, late 0.02%, the 3 Dec flight 0; each late picture is a pass with the game step (about 5.5 ms) whose copy-ahead copy was not finished (about 5 ms more), so the hand-off missed the refresh (`F117_SLOW_FRAME_TRACE`). The worker's 15 ms fence wait in those 60 Hz runs is display pacing: GPU timestamps (hidden, vsync off, `F117_GPU_TIMESTAMP_LOG`) at airair's peak give about 2.4 ms median and 4.4 ms p95 of GPU work a picture (hardware raster 1.7 / 3.3); long2 13.6 to 14.2 G gave only 52 hardware pictures, raster 3.6 median and 8.0 p95, near the 120 budget.

**Step 4 (c), the native walk measured and parked (11 Dec).** `F117_NATIVE_WALK=1 F117_NATIVE_ORDER=1` (the game's own cells drawn by the far scenery's code instead of the game's walk; off by default) at airair's peak: the game's near drawing 2.3 / 3.4 / 6.9 to 1.7 / 1.9 / 2.9 ms (median / p90 / most), so replacing the walk is worth about 0.6 ms typical and 1.5 ms at p90; the far stretch rose 2.2 to 4.0 ms median only because the own-cells-last order falls back from the radix sort to qsort. Matching the game walk took: its own-cell cull with the copy's tables and no widening (the far scenery's widened cone and lowered allowance had kept extra lights in the margins), one drawing per step that visits a cell (steps 9 to 14 read on into the table and test the whole cell first, E3AC class 7 at its centre; 0775 stops before step 15), the far scenery's own pick of cells only steps 9 to 14 visit kept as without the mode, and the game's cells after all the far scenery in its visiting order. That took the long2 shots from about 10,900 differing 4K pixels to about 2,900 and the per-copy placement compare (game walk against native, `owncmp.py`) to zero extra native placements; left: a ring-1 model 80 object from copy 49 on, and the model range test (2 (|z| + 1) < [7D5E] does not match the far scenery's depth, so it is off). Parked as `D:/F117A-Scratch-Files/parked/native-walk-20261211.patch` (with the copy sampler, `F117_COPY_SAMPLE`) behind the far scenery, which has the larger tail.

**Step 4, the copy's pool at 12 threads (11 Dec, default with 24 or more logical cores; `F117_CHOOSE_THREADS=N`, now up to 16).** With 4 threads instead of 8 the batch's p90 at airair's peak went from 2.5 to 4.5 ms, so the batch was still short of threads. The pool may now hold 16 (`PAR_HELPERS` 15) and the native batch takes all of it (`remaster_live_set_batch_parts`); the Stage 2 blend and the commit keep at most 8 parts. Hidden airair 6.4 to 6.95 G, median / p90 / p99: the batch 0.9 / 2.5 / 3.0 to 0.8 / 1.8 / 2.2 ms, the far scenery 2.2 / 5.2 / 6.3 to 2.1 / 4.5 / 5.6, the copy 6.7 / 10.6 to 6.5 / 9.9 (most 21.7 to 13.5); 16 threads gained nothing more and slowed the sort a little. The picks are merged in pick order, so the count cannot change a picture: long2 12.0 to 12.3 G, 1,227 copy fingerprints identical at 8 and 12 threads (run one at a time; two runs side by side change the cadence, not the output). Renderer gate `r101-pool12`: GATE-PASS (lockstep 0 mismatching, ctest 805 + 63 pass).

**Step 4, two more copy cuts and the plan for 120 (11 Dec, late).** A host sampler on the copy thread (parked patch, `docs/r101-120-plan.md`) found a diagnostic switch (`F117_MODEL_LOG`) read with `getenv` on every model request when unset (2.4% of the copy thread): read once now (0199952f; airair 6.4-6.95 G copy median 6.4 to 6.2 ms, p90 9.9 to 9.7). The far scenery's placement records are now built, and after the batch put in the sorted order, on the copy's pool instead of the copy thread (`F117_FAR_PREP_PAR=0` one thread; far scenery p90 4.4 to 4.2 ms, p99 5.6 to 5.3; copy fingerprints identical, 1,527 copies). No other present-side item on the copy thread is worth more than about 0.3 ms, so the owner's plan for 120 (11 Dec 22:31) is a GPU timestamp check at 120, then two render copies in flight at 120 Hz only (identical pictures, 16.7 ms latency), with far-scenery instancing under a tolerance as the fallback: `docs/r101-120-plan.md`.

**Step 4, airair's "late pictures" were the replay's seek, and three lossless tries that gained nothing (11 Dec, evening).** Every visible interval over 20.9 ms of airair (157, the 1.13%) and of long2 (1) fell inside the replay's seek (airair 3.5-5.4 G, the seek done at 5.4 G; long2 9.9 G, done at 10.8 G), where the copy ahead is off by design and each pass copies inline (`[copy-ahead] not started: ... seek 1`). The measuring script counted from 5 s after the first replayed picture, inside the seek; it now counts from the seek's end (`replay seek done at clock`). Counted so (base runs prof7, 11 Dec, build 20f028fe, visible 4K 60): airair 60.0 a second, interval p99 17.6, most 18.3 ms; long2 60.0, p99 18.1, most 19.1 ms; none over 20.9 ms. Before that was found, three lossless cuts were tried on the seek window's copies and reverted: in the slowest tenth (about 40,000 picks) the batch keeps its 12 threads full, about 26 thread-ms (building the primitives 13.9, finishing 2.0, the sort 1.7, the dark-dot filter about 2, the range test about 1), so a cut shortens the wall by its size over 12; (1) the exact sort shared with the batch's threads once their picks run out (each partition range sorted by `farsort_exact` with the same moves; 3,920 tie-heavy arrays matched qsort): sort p90 1.7 to 1.6 ms, batch unchanged; (2) the template lookups on compact keys: no change; (3) the native walk of (c): the copy 7.6 / 9.8 to 9.05 / 12.0 ms there.

**Step 4, the sort beside the batch (11 Dec, default on; `F117_FAR_SORT_OVERLAP=0` turns it off).** The far scenery's sort (2.2 to 2.7 ms at airair's
peak) ran alone on the copy thread while the batch's helpers waited. Each pick is made alone, whatever its place, so the batch now places the picks in
their order before the sort while the calling thread sorts them as its own share of the batch (`remaster_live_batch_first`), and the results are put
in the sorted order after (`remaster_live_native_permute`); the commits, the game's own placements and every serial number keep the sorted order. The
deferral bits cleared for the game's placement (at most 256 distinct class bytes, in the sorted order) are the same set in any order when there are
no more than 256; with more, they are cleared after the sort, and only when every class byte lies outside what the helpers read (DS 48C4, 4EE6,
7B28 to 7DFF, the part angle words from [7D4E], and every model bank), else the old order is kept. Hidden airair 0.6 to 7.2 G, copies with over
6 ms of far scenery: 1,818 to 1,521, their median 9.2 to 8.5 ms, 95th percentile 11.5 to 10.4 ms; the worst at 6.92 G 12.8 to 11.8-12.1 ms. The
commit grew by about 1 ms at the peak (it now reads the helpers' output out of order), which keeps the gain there to about 1 ms. Gate `r101sort`:
GATE-PASS, every guard checksum identical (CPU, GPU, copy ahead, at the three distances), 0 live pixels differ, lockstep 0 mismatches. Visible airair (`base14`, build ed58c00e, two runs, counted from 5 s after the seek at 5.4 G): 60.0 a second, 0.01% over 20.9 ms, none over 33.4, worker p99 17.5 (work 8.0), as `base13`. No picture over 20.9 ms at 6.92 G in either run; run 2 had one at 6.7069 G (27.9 ms), so the one slow picture in flight moves from run to run and is not fixed by this step. The many intervals of 21 to 28 ms at 3.0 to 5.4 G in the raw log are the seek, as in `base13`.


### R101 frame timing audit, 11 December

The [frame benchmark](frame-benchmark.md) counts every interval after the first 3D picture, including the first five seconds. Older measurements above often excluded that window. The post-seek 22.0097 ms interval on Secret at 8412332874 was the 4,269th replayed picture, with steps 4111/4112. The successful worker job sequence agrees through this point. Worker 4269 took 22.0190 ms with 21.1019 ms inside the old fence helper. Its timer included cleanup and logging. The 33.7 ms interval at 8.466 G followed the clear at the end of 3D. Neither of the two historical reruns reproduced the earlier hitch.

New captures join worker jobs, GPU timestamps and presented plans by ID. In a silent hidden 4K replay of Secret after its seek, the synced run averaged 60.005 fps. Five of 2,336 play intervals exceeded 20.833 ms at different clocks. The worst took 29.33 ms at 8217126154. Worker 2908 spent 26.04 ms polling the fence, 0.076 ms waiting after polling and 0.023 ms on timestamp readback. The preceding GPU span was 16.854 ms after an 11.513 ms gap. The undisturbed guest-clock run with vsync off averaged 182.99 fps and peaked at 8.845 ms over 7,126 intervals. Neither run lost game time or starved dummy audio during play.

The fixed 120 Hz workload advanced a median 75,000 guest clocks per picture and ran uncapped at 208.38 presentations per second. Dummy audio ran dry 70 times during this artificial timing test. It does not qualify as a 120 Hz display or audio check. These traces point to variable queue and GPU timing. They cannot identify the original hitch's precise trigger, and another session was using the machine. No extra buffering, driver setting or change to default pacing was applied.

### 11 December full-screen check

On the 60 Hz 3840 × 2160 display, all eight flights met the mean cadence check. These are the default renderer runs in r101-visible-v2 (first five) and v3 (last three, after restarting Airair following user input). Audio used the dummy device. The machine was shared with another session. All eight had zero recorded play underruns or lost guest time.

| Flight | FPS | Max play ms | Over 20.833 ms |
|---|---:|---:|---:|
| Runway | 59.9722 | 46.1805 | 5 |
| Late | 60.0001 | 19.8931 | 0 |
| Long1 | 59.9976 | 19.0382 | 0 |
| Long2 | 59.9581 | 127.5927 | 1 |
| Busy | 59.9985 | 18.3563 | 0 |
| Airair | 60.0037 | 19.1922 | 0 |
| Secret | 60.0032 | 17.8196 | 0 |
| Today | 60.0041 | 20.1099 | 0 |

Secret's nearest recorded clock was 8412301947 at 16.5834 ms. The old hitch did not repeat. Runway's slow frames followed first presentation, so all five count. Long2 worker 3158 at 13135452912 spent 111.174 ms in timestamp readback and logging, with only 11.059 ms in fence wait. The correlated profiler now delays mapping and writing until shutdown. A first hidden trial lacked the explicit shutdown flush and its GPU log was empty. Discard that trial for GPU attribution.

The corrected hidden runs (r101-v3) have complete GPU data. Maximum worker-side timestamp bookkeeping was 0.0017 ms over 4,800 Long2 play intervals and 0.0015 ms over 2,336 Secret intervals. Long2 still had one 24.582 ms interval at 14836696145. Secret had three at 8142950301, 8186154667 and 8304961283, respectively 21.237, 21.681 and 22.178 ms. Fence waits were 19.451 to 20.562 ms while preceding GPU spans were 6.820 to 6.868 ms. Those spans alone cannot account for the waits. Scheduling and queue contention remain possible. Neither flight lost guest time or ran dry during play.

### Runway entry, 12 December

At the change from step 3 to 4 the feed had closed the first picture during a blocking wait. A render copy still waited for the next phase beyond its 15 million instruction budget. It timed out after presenting and lost distant scenery for one picture. Only for such a held snapshot with a successor beyond the limit, the synchronous copy can now finish at present if the collector has a main scene, band and HUD boundary. The first composed picture also waits for its GPU fence before leaving loading. Later submissions keep their normal queueing.

In D:/F117A-Scratch-Files/default4k-1209/ compare r101-compare2 and r101-compareheld2. Only 1351 M changed in 18 samples, by 11,928 pixels at the horizon. Adjacent changes of 12,147 and 12,116 pixels fell to 268 and 194. Fixed Hz now synchronizes collection like fixed cadence. Paired runs at each of 60 and 120 Hz matched all 18 images and the final machine hash 3029ce599a3e80ac at 1390 M.

Full-screen r101-visible-v4/runway_default took 15.71 ms at the step change including 4.99 ms of copy work. Eight earlier intervals still missed after first presentation, peaking at 26.15 ms. GPU spans initially around 22 ms fell to about 5 ms. The measurements do not establish why. Identical screenshots did not imply identical raster inputs, so no scene cache was retained.

Combined build with SEA recommended passed private/step6/r101default1212 (868 tests, 5,615,851 lockstep states, zero mismatches). All 63 routes passed presentation_check.py --mode rerun --scales 1 against fresh interpreter baselines in D:/F117A-Scratch-Files/r101-default-routes1212.

### 12 December full-screen recheck

D:/F117A-Scratch-Files/default4k-1209/r101-visible-v5, default 4K/60, all eight, no interruptions, audio underruns or lost time. Six raw misses. Runway had four at frames 21–24 (24.52–28.11 ms), 32–112 ms after entry within the initial pair. Separate fixed captures showed the initial picture held still. Report these as startup. Step 3 to 4 took 16.62 ms. Long2 had two moving-play misses at 12744436236 and 14503573980 (21.97 and 22.27 ms, fence waits 15.10 and 15.05 ms, prior GPU spans 9.65 and 10.42 ms). Cause unresolved. All other flights were clean including Secret at 17.5811 ms maximum.

### Secret GPU timing investigation, 12 December

Under D:/F117A-Scratch-Files/default4k-1209, five hidden paced Secret runs (secret-sync in r101-v3, r101-repeat1212, r101-period1212, r101-clock1212, r101-aligned1212) had 3, 2, 6, 3 and 4 misses. All 18 coincided with picture upload rising from 0.51–0.53 ms on job n−2 to 1.53–1.73 ms on n−1, the job whose fence worker n waits for. The clocks moved. In r101-period1212 seven waits over 18 ms fell exactly 252 frames apart. The uncapped diagnostic (secret-free) peaked at 9.2632 ms over 6,879 intervals and is ineligible for display acceptance.

In prof8 there are 4,538 composed jobs, starting at worker 3, with no holes through 4269. The first 4,538 timestamp groups precede 80 resolve groups. In order, worker 4268 maps to group 4266. Upload there rose from 0.54 to 1.53 ms for 12 jobs then fell to 0.39 ms. This is strong circumstantial evidence for the same event. Historical GPU IDs and hardware clocks were not recorded.

In r101-aligned1212 NVML graphics and memory clocks were sampled every ~6 ms, aligned using the minimum observed offset between completed frame timestamps and their CSV becoming readable. Sampling is coarse in practice (clock updates roughly every 250 ms). All four Secret misses preceded a reported memory clock change from 5001 to 810 MHz by 49–148 ms, followed by recovery to 5001. This fits a GPU power-state change but cannot establish exact transition time or causality. No system settings changed. The two full-screen Long2 misses lack this signature. Neither recurred in two hidden checks (maxima 19.0431 and 19.5324 ms). External contention remains unproven. Keep both visible misses on record.

### Temperature and background-load check, 12 December

Hidden 4K/60, same pre-HUD code, NVML sampling. Secret in r101-thermal1212 had five misses over 2,336 play intervals, max 22.0586 ms at 60 °C, flight range 60–62 °C. After the owner closed the other recomp project, Plex and Steam, r101-quiet1212/secret-sync still had five misses, max 22.0765 ms, flight range 55–57 °C. Long2 in r101-quiet1212 had zero misses over 4,800 intervals, maximum 18.8382 ms. No audio underruns or lost time. Both GPU thermal slowdown counters remained at zero. No CPU temperature trace. Background load was not isolated by process. These checks do not qualify full-screen pacing.

### Alternating GPU buffers

At startup the Remastered GPU worker now alternates its two existing scratch sets for a 59–61 Hz display with vsync 1. The older pipeline has its own set selection. F117_ROTATE_BUFFERS=0 restores the single set and 1 forces rotation on the ordinary GPU worker. Each set retains its fence. A short delay completing the previous picture can now overlap work on the next one. Presentation still uses SDL's one-frame limit. The cost is additional latency from planning to the return from present, measured below. This does not measure physical button-to-screen response.

12 December, D:/F117A-Scratch-Files/default4k-1209/r101-visible-rotate1 against r101-visible-v5, same 4K/60 full-screen flight windows, Maximum, vsync, timestamps. Forced rotation before enabling it by default. All eight had complete GPU samples, no audio starvation and no lost game time. Runway's four slow intervals occurred during the initial static picture, verified separately. All other intervals in play were below 20.833 ms.

| Flight | Max ms including initial hold | Median plan age before → after (ms) |
|---|---:|---:|
| Runway | 26.23 | 33.73 → 42.79 |
| Late | 16.95 | 33.89 → 41.63 |
| Long1 | 16.96 | 33.86 → 41.80 |
| Long2 | 17.14 | 33.91 → 40.53 |
| Busy | 16.96 | 33.76 → 42.74 |
| Airair | 17.38 | 33.81 → 42.99 |
| Secret | 16.92 | 33.64 → 43.25 |
| Today | 17.06 | 33.92 → 40.85 |

Two r101-ident1 sequences (Runway and Long2) were still seeking because their recordings use 60M clocks/s. Repeated both after seek in r101-ident2 using the input header rate. Eight 4K images per flight matched across buffer modes for Runway and Long2 there and Secret in r101-ident1. Final hashes matched (ab5e9ade7ccd8c02, 24c19ade25b42a35 and df958ce6fc249747 respectively). In r101-rotate-direct1 disabling the copy ahead reduced median plan age to 27.74 and 24.72 ms for Secret and Long2, but Long2 missed at 21.07 ms. Retained copy ahead.

Peak moving plan age was 44.2618 ms on Runway, versus 74.586 ms during the initial hold. Runway peaked at 16.9719 ms per interval after the hold. The final default selection was confirmed in r101-default-final1212 with zero misses for hidden Secret (19.9728 ms) and Long2 (17.5471 ms). The combined gate r101buffers1212 passed 868 tests, host acceptance and 5,615,851 lockstep states without a mismatch.

### Later render-copy planning at 60 Hz

The experiment starts the threaded copy after advancing the game, while the previous draw can still be running. A late draw can still yield to the game and audio. The copy holds the same snapshot and palette together. In r101-ident2 all 24 fixed-clock 4K shots matched the rotating-buffer path one replay frame earlier across Runway, Long2 and Secret, with identical final hashes.

Full-screen 3840×2160, r101-visible-low1 compared with r101-visible-rotate1. Times in ms. Plan age starts at interpolation planning and ends at software presentation. It excludes input sampling and display scanout.

| Flight | Intervals | Maximum | Plan age median before → after | GPU span p99 before → after |
|---|---:|---:|---:|---:|
| Runway | 3397 | 19.25 | 42.79 → 33.16 | 6.08 → 6.15 |
| Late | 4299 | 16.92 | 41.63 → 33.16 | 6.13 → 6.14 |
| Long1 | 8999 | 17.00 | 41.80 → 33.16 | 6.14 → 6.15 |
| Long2 | 4801 | 17.95 | 40.53 → 33.16 | 6.33 → 6.27 |
| Busy | 8999 | 17.07 | 42.74 → 33.17 | 5.90 → 5.92 |
| Airair | 13334 | 16.96 | 42.99 → 32.85 | 6.25 → 6.25 |
| Secret | 2336 | 16.93 | 43.25 → 33.15 | 5.72 → 5.71 |
| Today | 7999 | 17.51 | 40.85 → 33.15 | 6.24 → 6.22 |

Zero intervals over 20.833 ms in 54,164, including 47 in Runway's initial pair. Peak plan age including that pair was 46.083 ms. All eight runs had complete GPU correlations, zero audio underruns and zero game time lost. Long2 game p99 rose from 3.43 to 4.84 ms in this comparison.

F117_OVERLAP_COPY=1 opts in when rotating buffers and the copy thread are active. Unset or 0 keeps the earlier planning default. In r101-rotate-profile-pairs1 the same binary ran hidden Long2 in baseline, overlap, overlap, baseline order. All four held 60 Hz with zero misses. Mean game times were 1.204, 1.202, 1.315 and 1.236 ms. Game p99 varied even between controls (3.55 and 5.40 ms). Worker time excluding fence waits at p99 was 6.78, 7.00, 7.13 and 6.54 ms. Keep the additional worker headroom by default. These are elapsed times, not CPU utilization.

## The display's own size (16 December 2026)

Always on with the GPU renderer since the evening of 16 December (the owner: "I don't think we need an option"); before that the option `--remaster-resolution display` (Video: 3-D resolution; R107), stretched by default. Below, "stretched" is the old picture. Until this date every "4K" picture and timing in these documents was a 3840 x 1800 canvas that the display
stretched to 3840 x 2160: Picture detail step n is 200n lines, and the game's pixels are 1.2 times as tall as wide.

- **How.** The canvas (`tw` x 200n) and all the geometry stay as they were. `gpu_compose_in.rw`, `rh` give the size of the raster targets and of the finished texture, so
  the same triangles fall on more pixels and no proportion can change. Values a pixel across are scaled (line depth slopes, light centres, the lights' scissor). A light under
  four pixels is rounded to whole pixels, so it does not change between one and two as it moves. `replace_hw_tex.hlsl` takes the scene at its own pixel and the game's
  picture (cockpit, HUD, text) through the same linear stretch the display applied before.
- **Size.** The window's own when the step is the one that fits its height (`240n <= lines < 240(n + 1)`), else `240n` lines. A window with no more lines than the canvas
  keeps the canvas.
- **4:3.** Windows no wider than 4:3, and Remastered view 4:3, use the CPU compositor in `stretched`. In `display` they are a wide picture without margins, in a 4:3 box,
  on the hardware path.
- **Limits.** Hardware drawing with GPU present only. The compute compositor draws the canvas; its picture is then stretched (`remaster_stretch`).
- **Without the GPU** (16 December, evening; the owner: "I rather have it be true resolution than the weird stretch"). The CPU compositor draws the scene at the same size
  (`draw_scene_ex` with separate scales across and down) and `own_part` puts the game's picture over it as `own_size_px` does. Lines and lights keep the game pixel's
  shape, 1.2 times as tall as wide (`remaster_target.pen_ky`). Against the GPU's pictures (Runway, Long2, 3840 x 2160, eight pictures): 0.004 to 0.02% of pixels differ by
  more than 8 levels (0.07 to 0.14% with square lines and lights). The checks of one compositor against the other keep the canvas, and so do the guards:
  their baselines are the canvas's, so `guards.sh` sets `F117_OWN_SIZE=0` (the canvas, stretched; a checker switch only), as it pins hardware drawing and the
  copy ahead off. Host acceptance's moving scenes take the default; their regions, given on the 1280 x 600 view, are scaled to the 16:9 picture and measured in its own pixels (18 Dec: scaling the picture down to 600 rows by nearest pixel dropped one row in six, cut 3 x 3 lights to 6 pixels and pushed `hangar-lights-and-flags` from about 93% to 70% of frames, under its 75%; measured in the picture's own pixels the same captures give 91 to 95%). The first gate of this build
  (`r107own1216`) failed only there: every guard picture and four scenes came out at the window's size. With the switch and the scaling,
  those stages passed again on the same build (`r107own1216b`: 15 of 15 guard sets identical; `r107own1216c`: host acceptance 12 of 12).
  `F117_GPU_COMPOSE_CHECK` and `F117_REMASTER_THREADCHECK` turn it off. A window resized between a picture's two halves drops that picture's GPU half.

**Checks** (hidden replays, fixed cadence, eight flights, four pictures each; `D:/F117A-Scratch-Files/fullheight/shots.py`, `cmp.py`):

- `stretched`: 12 wide and 12 4:3 pictures identical to the build before, 0 pixels different.
- `display` against the old picture stretched, 3840 x 2160: no vertical shift, 0.02 to 0.37% of pixels differ by more than 8 levels, all at edges and small lights.
- A light at the edge of the object that hides it can appear or go (two on Runway at 2.628 G). The same lights come and go between steps 8, 9, 10 and 12 of the old way:
  one pixel at the light's centre decides.
- Lights in motion (Today, 40 pictures): change from picture to picture 5.0% of their brightness against 5.2% before.
- 1920 x 1080, 2560 x 1600, 3440 x 1440, 5120 x 1440, 1366 x 768, 1600 x 1024, 1600 x 1200 and 1280 x 1024: the scene is drawn at the window's size (its 4:3 box in the last two).
- 216 window resizes in one flight: no failure.

**Speed** (16 December, idle PC, hidden window, no vsync, two copies in flight, 120 Hz cadence, `F117_COLLECT_SYNC=0`; one run each, `bench/t4k_stretched` and
`bench/t4k_display`; hitches are intervals over 10.42 ms in flight):

| Flight | Stretched: pictures a second, hitches, longest ms | Display: the same |
|---|---|---|
| Runway | 228.3, 0, 7.43 | 225.5, 0, 7.01 |
| Late | 195.0, 0, 8.19 | 196.8, 0, 8.17 |
| Long1 | 200.4, 0, 8.64 | 204.1, 0, 7.71 |
| Long2 | 166.2, 0, 9.02 | 167.0, 0, 8.92 |
| Busy | 225.5, 0, 8.49 | 225.1, 0, 8.07 |
| Airair | 182.5, 0, 9.85 | 181.1, 0, 9.67 |
| Secret | 241.2, 0, 6.59 | 241.6, 0, 6.65 |
| Today | 178.4, 1, 10.51 | 180.0, 0, 8.21 |

No game time lost in any run. Outside that count, the last 1.5 s of Secret (176 pictures after the 3-D scene is cleared) are composed on the main thread in one go. That route read
each finished picture back and uploaded it again: median 9.2 ms stretched, 13.9 ms in `display`. In `display` it is now shown from the texture, as on the worker's route: 5.7 ms
(`t4k2_display`; 14 pictures there identical). One picture there waits 35 to 170 ms, at clock 8.46615 G: VGAME.EXE has ended, END.EXE is starting, and the render copy
runs into its startup code (`[rerun] blocked DOS vector`). It is not in flight; stretched had a 41 ms interval at the same place.
A hidden window does not show the cost of delivery, so:

**Full screen at 3840 x 2160, 60 Hz, vsync** (16 December, 18:40 to 19:00, idle PC, game in front, `remaster-resolution = display`, the other settings as a player has them;
`D:/F117A-Scratch-Files/r101-120-1215d/vis.py`, `bench/vis_display`; one run each, not interrupted; late is over 20.83 ms):

| Flight | Pictures a second | Pictures timed | Late | p99, longest ms |
|---|---|---|---|---|
| Runway | 59.99 | 3,392 | 3 (all in the opening pictures) | 16.86, 33.14 |
| Late | 60.00 | 4,299 | 1 | 16.78, 23.96 |
| Long1 | 60.00 | 8,999 | 0 | 16.79, 16.96 |
| Long2 | 60.03 | 4,802 | 2 | 16.75, 34.11 |
| Busy | 60.00 | 8,999 | 0 | 16.80, 16.91 |
| Airair | 60.01 | 13,334 | 0 | 16.79, 18.44 |
| Secret | 60.00 | 2,336 | 0 | 16.81, 16.88 |
| Today | 60.00 | 7,999 | 0 | 16.77, 17.18 |

No game time lost, no sound gaps. Late's one is 0.1 s after the replay's seek. Long2's two (34.11 ms at 11.0596 G, 26.14 ms at 11.0666 G) are 4.3 and 4.4 s after its seek; in
the first the game's own step took 28 ms, the worker 16.5 ms as usual. Not explained, and not compared with a stretched run that evening (the 12 December stretched run had two on Long2 at other clocks).
The `[health] at exit` line's "pictures late" counts nearly every picture in these runs and in those of 12 December: it counts a picture that is not ready on a loop pass, not one
shown late.

### The late pictures of that run (16 December, evening)

**The opening of a mission: fixed.** The menus and the loading screen leave the graphics card in its lowest power state (RTX 3060: 210 MHz graphics, 405 MHz memory; about 1,800 and
7,501 under load, read through NVML). It sped up only after about a quarter of a second of real work, so the first three to five pictures of a mission took 20 to 46 ms. The loading screen's
warm-up (`gpu_compose_warmup_pass`) now also runs the full-size last step over the empty targets, 32 to 96 times a batch, one batch at a time, for the 0.8 s the loading screen is up.
Runway, hidden, 60 Hz with vsync: 3 to 5 late pictures in every run before, 0 in five runs of five after; no game time lost. 110 opening pictures and 32 later ones identical to the
build before. `F117_HOLD_WARMUP_LOAD=N` fixes the number (0: the old behaviour).

**The others: not repeated.** In the first full-screen run a step that takes 3 to 7 ms took 18 to 35 ms about 13 times on six flights: the render copy mostly, the game's own step
sometimes. The card was not slow. Three of them showed as late pictures (Late 1, Long2 2); the rest were absorbed. `F117_STALL_DIAG=MS` writes each step over MS milliseconds with its
thread's own CPU time, page faults and file operations. Run again full screen the same evening (20:30 to 20:50, this build, `bench/v3_base` and `v3_prio`), with the diagnostic and a
recorder of the other programs' CPU time: Runway, Late, Long1, Long2 and Airair at normal priority, then the last four with `F117_PROCESS_PRIORITY=3` (above-normal priority, no power
throttling): **0 late pictures in all nine runs** (34,829 pictures timed at normal priority, longest 16.97 ms; 31,433 at the higher one, longest 17.01 ms), no game time lost. The only
steps over 15 ms were each flight's first render copy, which builds its templates (20 to 26 ms, page faults 7,500 to 21,000), as expected. The earlier stalls' cause is not known;
the priority change is not needed and stays a test switch.

<a id="one-village-many-times"></a>
## One village, many times (R181, 1 January 2027)

Central Europe at 4K and Maximum distance ran at 36 pictures a second on the screen while nine other flights held 60. It was not new: the released build and older ones measure the same. An earlier hidden run had called it fast only because its "0 pictures late" line cannot see a steady 36.

Over its villages a picture holds 47,000 to 54,000 distant objects, 876,000 primitives, 119 MB written twice and read twice. One village model makes 23,000 of the objects, each about three pixels wide. Four changes, none of which changes a pixel:

| Change | Off or checked with |
|---|---|
| Two objects of one model and version whose faces show the same sides have the same primitives, moved by the difference of their places (32-bit sums, so exactly). Each helper draws the first of a kind and only notes the rest (`memo_find`) | `F117_FAR_MEMO=0`; `F117_FAR_MEMO_CHECK=1` draws each again and compares |
| The frame keeps the note, not the copies; the vertex build makes each primitive as it reads it (`remaster_frame_at`). Whatever reads the whole frame calls `remaster_frame_settle` first | `F117_FAR_LAZY=0` |
| The nearest possible depth is noted while placing instead of looked for over the whole scene; the upload buffer is filled beside the draw calls | `F117_RECORD_DEPTH_BOUND_CHECK=1` |
| A triangle that has no pixel's centre inside it, or within 0.04 of a pixel, is not sent: more than half of them. Ground patches with something left out between them stay separate draws | `F117_HW_UNSEEN=0` |

| Central Europe, 4K, Maximum | Before | After |
|---|---|---|
| Pictures a second on the screen; hitches in 49 s | 36.0; 1,602 | 60.0; 0 |
| Worker, median and p99 | 16.7, 25.4 ms | 9.8, 12.1 ms |
| Graphics card, median and p99 | 9.3, 11.7 ms | 7.9, 9.2 ms |
| Render copy, median and p99 | 24.1, 31.6 ms | 10.6, 13.7 ms |
| Triangles a picture | 930,000 | 429,000 |

**The whole check afterwards** (the gated build, visible full screen, 1 Jan 03:10 to 03:53, ten flights, 22 minutes counted): every flight 60.00 pictures a second, no hitch, the longest time a picture stayed up 17.0 ms. Worker p99 11.9 to 13.7 ms, graphics card p99 3.6 to 9.2 ms, of 16.7.
One correction: `airair` needs its own fixes (none). With all of them on its recorded flight ends early: on 31 December it flew only two thirds of the counted part, and the first run of 1 January none of it. The figures above are from the run that flies all of it (13,335 pictures).

**Proof.** 6,886 hardware-drawn 4K pictures, ten flights and one flight in each of the nine theatres, old build against new: none differs. On Vulkan, 724 pictures of four flights: none differs. About 160 million objects drawn again and compared: none differs. Repeat with `pixall.py` (see [repeated processes](repeated-processes.md#presentation-checks)).
