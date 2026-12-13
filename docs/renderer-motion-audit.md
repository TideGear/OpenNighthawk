# Renderer motion audit (20 November 2026)

R45 is a picture fault. The owner reports that it is worst in flight, especially
banking, climbing and diving. Compare motion with the default renderer; a still
picture or a count of pixels toggling back is insufficient. The owner asked us to
inspect it directly, using onion skins and heat maps, rather than request more
visual diagnosis from him.

## Method

Existing fixed-cadence sequences cover runway clocks 1.645 and 3.886 billion and
the late flight's banks at 7.874 and 9.336 billion. Each contains 90 consecutive
pictures at half resolution, from a 4K window. D is default, S adds Stage 2,
H adds hardware rasterisation. Analysis and fresh experimental captures are kept
privately in `private/r45/`.

The capture filename is the loop's machine clock, not the time of the displayed
picture. Search temporal offsets before comparing images: both moving sequences
match the default best at -2 pictures with the tested pipeline and delay settings.
This alignment is for diagnosis, not an acceptance of that display delay.

Use magenta/green onion skins, spatial difference maps, and temporal acceleration
maps. Exclude the cockpit and HUD when comparing scenery. A temporal acceleration
map can locate a fault but cannot judge overall quality: normal edges, aliasing
and different pixel coverage also contribute. Track individual features as well.

## Light pairing and freezing

The runway flight at 3.886 billion shows rows of lights moving smoothly in D but
forming a sawtooth in S. An x-versus-time strip exposes the repeated holds and
jumps, which the previous toggle counter missed.

There are two causes in this sample:

* `stage2_blend_part` freezes a line/dot when its displacement exceeds 1.5 game
  pixels. Disabling that with `F117_STAGE2_LIGHT_MAX=1000000000` improves the
  movement of the leftmost tracked light but leaves other lights weaving.
* Pairing uses model, face, kind, vertex count and colour. Many different edges
  emitted by one material command share all of those. Nearest-edge matching can
  therefore move a light towards its neighbour and switch back at a step boundary.

Experimental `F117_STAGE2_MESH_KEY=1` includes the material command offset and the
edge index in the pairing key. Metadata is generated before visibility/filtering;
it survives native batch commits and scene copies. The flag also bypasses the
light-displacement freeze. It is off by default and changes no game state.

Across 80 pictures of the tracked leftmost light (half-resolution pixels):

| Path | Largest forward step | Mean absolute second difference |
|---|---:|---:|
| Default | 2 | 0.205 |
| Stage 2 before | 3 | 1.346 |
| Freeze disabled alone | 4 | 0.372 |
| Mesh key and no freeze | 2 | 0.154 |

The mesh-key strip removes the weaving as well as the holds in this sampled row.
This is evidence of a specific repair, not a claim that all in-flight jitter is
fixed. The bank at 7.874 billion still has differences against D: the whole-margin
mean colour residual rises from 0.209 to 0.275 levels with the mesh key, despite
the runway track improvement. Inspect motion and identities rather than declaring
that aggregate image error a pass. Serial/parallel pairing agreed in all 380
reported late-flight pairings. That run produced 42 scene frame hashes and ended
at clock 8.074 billion with machine hash `49271428ff50b9ed`.

## Hardware sky seams

At runway clock 1.645 billion, H has thin dark horizontal lines absent from S/D.
At half-resolution pixel (1000,213), D is RGB (81,38,95), H is (40,19,47), with
the neighbouring rows correct: this is a coverage gap, not a gradient-rounding
difference. A second line is visible near row 227.

The wide sky strips extend tens of thousands of pixels outside the canvas. New
experimental `F117_HW_CLIP_BANDS=1` clips shaded sky/ground polygons in double
precision to the viewport before conversion to hardware coordinates, carrying
their unrounded gradient colours through clipping. It is off by default.

A fresh 90-picture runway capture with this switch restores (1000,213) exactly
to (81,38,95), and both dark lines disappear in the compared crops. This is not
yet acceptance for banked/climbing/diving views. No performance claim is made.

## R46: parked aircraft beside the tower

The owner clarified that this is the parked aircraft left of the runway, near the
tower. Default-renderer scout pictures reproduce it: visible at clock
2,351,016,397, absent at 2,359,016,397, well inside the left margin. A second
aircraft by the tower stays visible. The disappearing aircraft is model 3; the
nearer request at position (636,-95,1020) disappears while the farther request
near (636,-95,2044) continues. Investigate the aircraft point test's vertical cut
as well as its horizontal cone; the terrain margin allowance is not that test.

## Validation status

The full gate passed: 845/845 unit tests, every route identical, both instruction
timing profiles (5,764,032 states each) and all three matched-routine seeds
(1,657 routines, about 6.99 million states each), zero mismatches. Additional
presentation checks passed 63/63 routes at N=1 (260,613 exact frames / 260,527
pairs) and boot N=4/9 (736 frames / 732 pairs); the runner did not change.
Host integration passed 12/12 and its evidence matches the executable.

A fresh 48-picture bank capture at 9.336 billion, with both experimental switches,
does **not** establish an overall motion pass. Its margin residual is higher
than the previous H capture (0.182 versus 0.055 mean levels in the sampled mask).
Scene frame hashes also show skipped step captures during this loaded run; the
existing Stage 2 fallback can extrapolate, clamp at t=1.5, then hold a scene.
Use `F117_STAGE2_TRACE` to distinguish stale/extrapolated scenes from pairing
errors in the next screen. The displayed plan's timestamps alone do not identify
which scene that fallback used. Do not dismiss the differences as PC load: the
native path must maintain its motion under normal use.

Neither experimental switch is enabled by default. R45 remains open. The R46
vertical-cull experiment and per-aircraft point-test logging are being built in
the isolated `codex/r46-aircraft-cull` worktree, not in the gated main tree.

A traced replay at 9.336 billion produced 101 Stage 2 decisions. Of 19
extrapolations, 17 occurred with both scenes available and two with a missing
scene. No held frames were logged. A candidate that polled for completed
pairings again immediately before scene selection passed 42 host and
presentation tests but did not pass the replay screen. It extrapolated on
26 of 101 decisions, 25 with both scenes available. The candidate was reverted.
Collect scene publication and pairing launch/completion times together next
to distinguish insufficient lead time from the cost of building the pairs.

A follow-up replay with both event and selection traces located the deadline
miss. It extrapolated three times (steps 2084, 2085 and 2087). All three scene
copies took three display iterations to finish and published on the very
iteration that first needed their new pairing. Pairing started immediately
after publication and finished 6.43 to 7.34 ms later. In the preceding
two-iteration cases the pair was already ready by the first selection.
The renderer needs the scene ready earlier, or needs reusable pairing work
prepared before its final scene is published. Tightening the display loop's
polling alone cannot recover that lead time. The earlier runs' higher miss
counts also show why a single capture is insufficient for acceptance.

A controlled replay with the existing asynchronous copy thread and the same
bank settings reported 101/101 proper blend decisions, versus 98/101 with
sliced copies in the event-trace run. The 44 aligned pictures had identical
margin residual scores against the default (0.05965 spatial, 0.06842 temporal).
The final machine hashes differed at the identical stop clock 9,436,000,000:
sliced ff17cf5012db1926, threaded 513e772390302dc8. This is a failed parity
screen, not evidence to enable the copy thread. Reproduce and locate the first
machine-state divergence before treating threaded deadline gains as usable.

Live replay checkpoints reproduced the machine-state divergence. With
F117_REPLAY_HASH_EVERY=100000000, the sliced and threaded runs shared 95
clock samples. The first 89 matched. The first mismatch was 9,000,009,691,
after both matched at 8,900,009,691 and after scene composition resumed at
8,936,000,000. The final sliced hash repeated exactly (ff17cf5012db1926).
The threaded hash differed both from sliced and from the earlier threaded
run (9e1239d952f44062 on repeat). This rules out a shutdown-only mismatch.
The next parity probe should compare live memory, CPU, I/O and scanout
separately within that window.

An aligned 46-picture temporal residual map shows the remaining visible
differences concentrated on the sloping horizon, small lights below it,
and the HUD. The analysis subtracts the default at each matched game time,
then measures how the residual changes from picture to picture.

The tighter replay probe compared 71 live checkpoints from clocks
8,935,009,691 through 9,005,009,691. All RAM hashes, IP, flags, and the two
logged scanout counters matched. The I/O accumulator first diverged at
8,954,009,691 and differed at 52 checkpoints. It folds port writes (including
their instruction clock) and DOS write bytes, so a shift in the clock of a
port write can change it without changing RAM. Other CPU registers and scanout
buffers were not separately fingerprinted in this probe.

The runtime audit found a shared verification cache keyed by module generation
rather than by the memory being verified. The snapshot thread could therefore
trust a live-memory verdict or publish a snapshot verdict for live execution.
Snapshot writes also bumped the live generation. The experimental repair
gives the existing copy thread a snapshot mode: verify translated regions
directly against private bytes, skip live invalidation and dispatch counters,
and avoid creating or dropping floating instances. This closes the identified
cache path, but parity and copy cost must be screened before crediting the fix.

The direct-verification snapshot candidate built and ran to completion,
but failed the narrowed parity screen. Over 71 identical checkpoint clocks
the first I/O mismatch was still at 8,954,009,691 (52 differing samples),
and RAM now differed at four samples. Final machine hashes at 9,005,000,000
were 5e6eb14eb9a9fc24 (sliced) and 27ea0de14676edf9 (candidate).
The candidate was reverted. The identified cache sharing alone does not
explain the divergence. Trace the live I/O events around the first
mismatch before choosing the next runtime change.

The host-only port trace reproduced the divergence with 179 writes in each
mode. The first mismatch was write 154, a MIDI byte E7 to port 0330 from
058D:0C82. The sliced run began the write at 8,957,137,883 and the threaded
run at 8,957,135,913, 1,970 instruction clocks earlier. The next three bytes
(65, 53, B7) had the same offset and values. The bus delay was still 43 clocks.
The immediately preceding two PIC writes and their cumulative I/O hashes
matched. This narrows the observed divergence to when the MIDI burst begins.
The trace covers CPU output callbacks, not BIOS calls that invoke pc_io_write
directly, or DOS file writes.

The owner's 20 Nov 14:28 runs (menus 2 and 3 with both earlier fixes) still showed motion that
advances and then steps back. The present log's (older + t) is the plan, not the drawn picture, so
F117_STAGE2_TRACE was replayed on the owner's runway session (clocks 3.22 to 3.47 billion). Only 1 to
24% of pictures had their own pairing; the rest extrapolated (clamped at t 1.5) or held the newest
pairing, which lies at least half a step behind the last extrapolation. The drawn position went back
half a step 6 to 44 times in 251 pictures (private/r45/s2_score.py). Event times showed why: a step's
scene was usable about six display frames after the step ended and was needed after about three. The
copy is about 7 ms of work, but at 4K its adaptive slices got the 1.5 ms minimum, the next copy started
a frame after the last finished, and a 0.3 ms pairing was noticed a frame late.

F117_STAGE2_EAGER (off by default) takes bits: 1 starts the next copy in the same frame, 2 gives the
needed copy a larger slice (F117_STAGE2_EAGER_SLICE), 4 waits up to 3 ms for the needed pairing.
Value 5 gave 69 to 71% own pairing, no held pictures and no backward steps in three runs, with 0, 0
and 2 frame gaps over 20 ms (baseline 0). Value 7 reached 100% but made one frame per step late (62 of
251) even with a 4 ms slice. The remaining misses are a step's first picture, extrapolated an eighth of
a step. Reaching 100% within the latency budget needs the copy off the main thread.

The owner's 15:03 look with EAGER=5: better; menu 2 still some scrub jitter, menu 3 none seen (the
runway stripes flicker there); in both, lights, some lines and edges still go wrong when banking.
F117_BLEND_CHECK with F117_STAGE2_TRUTH=1 judges Stage 2's own pairing and blend of the copies at
t = 0 and 1 against the copy at t (default renderer, owner's runway bank, 210 pictures, game pixels;
one is nine screen pixels at 4K). Paired lights: 61.5% within 0.5, 6.7% off by 4 to 16, 0.2% by 16 or
more. Unpaired lights (8% of lights, the fast movers): 7.2% off by 16 or more; unpaired polygons 4.1%.
Along each paired primitive's own a-to-b path the truth's median place follows t on average (0.119 at
0.127, 0.372 at 0.377, 0.631 at 0.624, 0.880 at 0.877), but within one picture the quartiles spread
widely (at t 0.377 about 0.21 to 0.38). The camera's turn and travel inside a step do not share one
time profile, so no single screen-space blend (or remap of t) can follow both; with wrong partners and
unpaired snaps this is what banks show. Scenery that does not move in the world could instead be
reprojected: back to world space with step a's camera, forward with the camera at t, no pairing.

Reprojection (F117_STAGE2_REPROJECT=1, off by default). Each copy now keeps the view matrix at DS:7B28
and the attitude at DS:2DEE..2DF2 from its first model request (one matrix per frame in 1,900 frames).
Fitted on 714 matrices: M = R diag(1, ys, 1) with R = diag(1, -1, -1) Ry(heading) Rx(pitch) Rz(roll),
ys about 0.75, worst element error 0.0009; a camera-space vertex is v = M^T w. A blended picture takes
each scenery primitive of the nearer step back to world directions with that step's camera, moves it by
the camera's travel (t of the way; the median of w_a - w_b over paired primitives per depth scale,
computed on the pairing thread), and forward with the camera at t (each angle moved as the rerun moves
it). A pair whose own travel differs from the median by more than the rounding tolerance but less than
a quarter terrain cell (2^18 in these units) is treated as moving and blended in world space. HUD and
flat overlays keep the screen blend.

The offline model check exposed the wrong partners: within a depth scale the per-pair travel clusters
at the true travel and at offsets of one terrain cell (2^20 units) in x or z, repeated lights (models
37 and 39) paired with the same light in the next cell during fast banks. Against the default
renderer's copy at t (owner's runway bank, 210 pictures): paired lights within 0.5 game pixels 61.5% to
90.8%, off by 4 or more 6.9% to 1.0%; paired polygons 61.3% to 88.8%; unpaired lights 13.9% to 61.9%.
By depth scale 4, 16 and 64: 97.6 to 98.7% within 0.5. Scale 1 (the nearest ring) is at 71.6%; its
worst cases are primitives at depths 10 to 120 with vertices far off the screen, and a few near lights
whose place in the reference copy is not linear in t. Live (EAGER=5): blend 0.56 ms a picture, pairing
0.7 to 1.0 ms (was 0.3), own pairing 60 to 71% across three runs (host timing varies).

Owner's 16:07 look (menus 1, 2, 3 with reprojection) and the comparison against the default. Capture
harness: private/r45/cmp.sh (every picture of a 120-picture window at the same clocks in each mode,
half size, on D:), cmp_tags.py and cmp_analyze.py. The default against a second default capture:
0 differing pixels and 0 flips in six windows, so the comparison is exact. Findings:
- With reprojection the ground in the left margin went blue in the bank (100% of the margin wrong in
  6 pictures): a primitive clipped at its own step's near plane has an edge that moved with another
  camera opens a gap. Primitives with a vertex nearer than 4 near-plane units (F117_STAGE2_REPROJECT_NEAR)
  now keep the screen blend: worst margin 100% to 0.9%, the bank window's extra flips 965k to 35k.
- Forced-ready (EAGER=7 with an unlimited slice) menus 2 and 3 agree with the live runs, so what
  remains is in the pictures, not in late scenes. Menu 3 against menu 2: within 5% on flips and
  0.01% on wrong pixels (the hardware path is in use; the stripe flicker is local, not yet isolated).
- F117_STAGE2_DELAY=0.25 (a deliberate display delay) shows as about one picture of lag against the
  default (0.88% to 0.67% wrong pixels at delay 0).
- Reprojection adds flips along the horizon and runway edges in the takeoff windows (47k to 133k at
  2.9 billion, 28k to 72k at 2.6 billion), measured in 27-level steps at half-pixel edges, about 0.05
  game pixel: far below visible. Fine truth buckets (game pixels, takeoff window): reprojected paired
  scenery within 0.1 for 80% and within 0.25 for 100% (screen blend: 74% and 97%); unpaired lights
  within 0.25 for 94%, 4 or more off for 4 to 5%; held pictures 48% and 87%. The angles are now moved
  in whole units as rerun.c does; the 0.1 to 0.25 band did not move.

Still open: menu 2's scrub jitter (30% of pictures use the extrapolation until the copy thread has
parity), menu 3's painted-stripe flicker, the coastline jitter, a distant light in the default and in
both menus, and R46.

Copy thread parity, 20 Nov 18:40 to 19:10. Port-write traces over the same 25-million-clock window
(private/r45/bank_ports.sh): the live machine's 179 port writes with the thread off and with the
waiting mode (F117_COPY_THREAD=2) are identical to the clock; the free-running thread (1) differs,
and differs at a different place in each run, so a race, not a computation. A per-slice trace of the
live machine's registers (F117_REPLAY_SLICE_TRACE=FROM,UNTIL, in the machine log) over 425 slices: of
eight thread-on runs seven part from the thread-off run at slice 307 (clock 8,953,069,691, a loop at
087b:0f2a whose counters differ, ending the slice at the same clock) and one is identical, and the
seven differ from each other there. So the live machine does a different amount of that loop's work
in the same clocks: one run executes it through a different engine or with a different clock charge.
Ruled out: the retrace status (port 3DA) is a function of the machine's own clock; matched.c has no
writable statics; a private copy of the runtime's per-region verdicts and code-write generations for
the copy thread (reset each job) did not change it (six runs, all part at slice 307; reverted).
Not yet tried: the copy thread interpreted only, to separate the recompiled runtime from the CPU
layer; instruction-level traces of slice 307 in two runs.

R46 fixed (default, off with F117_WIDE_AIR_UP=100). The aircraft loop's point test (VGAME B5DC from 9BDF) cuts on the
screen rows the original cockpit hides; beside the cockpit those rows are visible in the wide margins, so the parked
jet (model 3) vanished whenever its centre was low in the view. For an aircraft outside the game's 45-degree cone
(|x'| > |z'| from the game's own matrix) the y row of the test is divided by 3; inside the cone nothing changes.
Runway replay 2,350 to 2,440 million (90 pictures, default renderer): the jet is drawn in the margin where it was
missing; the 4:3 area changes only where the jet's own wing tips cross its left edge (7,995 pixels in 18 pictures).
Presentation tests 29/29.

Far white dot on takeoff (owner, 21:40). The margin dot of a far aircraft (units past 4,800: the game draws none) had three faults.
(1) rerun.c built the aircraft matrix array the other way round and multiplied by its transpose; the verified margin-dot
prediction uses the game's [component][axis] orientation (the word at B082 + 6c + 2a). (2) B082 is copied from the aircraft's
state at each game step, so within a step all four pictures put the dot in one place (logged 327,337 x4 then 306,346 x4) while
the scene's matrix at 7B28 changes every picture (measured with F117_FAR_AIR_MATRIX_LOG: B082 constant, 7B28 moving). Relation
measured on the takeoff bank: B082[c][a] = 2 x 7B28 word, the second column (vertical) divided by 0.75, rows 1 and 2 negated
(0.8%). The dot is now projected at the overlay flush from 7B28 (324,337 319,340 314,342 ...), landing where the step matrix
does at each step. (3) The hardware path (menu 3) drew the dot as a distant polygon: ground earlier in the frame hid most of it
and the strokes, which the hardware path draws after all polygons, covered the rest. Now HK_DOT draws it ignoring depth with
stencil 1; every other polygon sets stencil 0 where it lands; the strokes skip stencil 1 (the compute path's owner F7FE rules).
Menu 3 draws the full square like the default (close-ups at 2,610, 2,640 and 2,660 million). Open: the game's own dots and tests
for aircraft inside 4,800 still use the step's B082 in the in-between pictures.

Owner's 22:23-22:24 shots (menu 2) and the open items, 20 Nov 23:30. Replay screens on the owner's runway session
(scripts in private/r45/owner-motion, captures moved to D:/F117A-Scratch-Files/r45-owner-motion: run.sh, five 60-picture windows at 1,638, 2,868, 3,378, 3,466 and 4,100 million, fixed cadence, half size,
rows 0-879), measured against the default renderer one picture back by feature tracks (features.py: per-picture mean edge distance of a
feature mask in half-size pixels; series.py prints the per-picture values; water.py counts sea interruptions per column).
Four switches, all off by default and set in private/partb/try_fastpath.bat for the owner's look:
- F117_STAGE2_TARGET_VIEW=1: the scenery the terrain walk placed (prim flag `terrain`) and flat ground objects are moved from
  the cached scene's camera to the camera at the picture's own time (eye BA3C/C056, height 2DF4 + 24, attitude 2DEE..2DF2,
  moved from the two step snapshots as rerun.c nudges them), and the sky bands are rebuilt for that camera. An extrapolated
  picture or a late scene no longer slides between steps. Back and forward both go through the fitted camera model
  (s2_cam_at); with the copy's true matrix for the inverse (F117_STAGE2_VIEW_TRUE=1) the model's error did not cancel and the
  lights sat a quarter pixel off. With the target view the scene switch stays on the older step until t 1
  (F117_STAGE2_STABLE_NB=0: at 0.5 as before; measured: no difference).
  Road edge near 3.6G (22-24-02): error 1.07, p95 4.20 to 0.07, 0.15. Gray area (22-24-15): 0.11, p95 0.46 to 0.01, 0.07.
  Coast water jerk p95 0.03 to 0.01. Brown band in the sea (22-23-54): worst picture 424 sea interruptions (default 157) to 156.
  Building lights (22-24-04): the 'scurry' is one picture at 3,482 million where the crosshair cluster was 2.09 pixels off;
  now 0.53 at most; mean 0.12 to 0.09 (crosshair cluster), 0.06 to 0.11 (left cluster, jerk p95 0.24 to 0.19).
- F117_FAR_AIR_DEPTH=1 (all menus): the far aircraft dot is an ordinary depth-tested polygon (owner F7FD) at its own depth
  instead of a layer painted over what the terrain walk drew, so nearer terrain dots and the coastline cover it: 16 to 14
  pixels in every picture of the takeoff window in menus 1, 2 and 3 (the two covered pixels are the coastline's).
- F117_HW_GROUND_TIES=1 (menu 3): a ground polygon (owner bit 11) also wins over earlier ground within 3% of depth (the
  exact compositor's k = 0.97 rule), drawn as a second pass of the ground segment limited to stencil bit 2 (ground); other
  polygons clear the bit. Runway window: the hardware path drew 0 stripe pixels in all 60 pictures, now 5,642 (default 5,642).
  The far dot before takeoff did not flicker at fixed cadence in either build (16 and 15 pixels in all 60 pictures, 1,400 million); at live cadence (F117_REPLAY_FIXED_CADENCE unset, menu 3) it is missing for a stretch, 1,405 to 1,440 million (27 of 40 pictures old build, 34 of 40 new): a whole run of scenes without it, not per-picture flicker. Not chased: the owner ranks it lowest (20 Nov 23:19, 'not sure it's an issue').
- The hardware segment list fails over to the compute path instead of silently dropping segments past 8,192.
The game state is identical in every screen (final hash 543f276fcf80a018 at 4,210 million). The default renderer is unchanged
with the switches off (session-start exe against this build, menu 1: 0 differing pixels over 30 pictures, same machine hash).
Diagnostic: F117_PRESENT_SHOTS_FROM takes a comma list (COUNT pictures per clock), F117_PRESENT_SHOTS_ROWS=N keeps the top N rows.

Owner's 23:32-23:33 shots (menu 3 run 20261120-233336-path3; clocks from its present log, about 1.8, 2.4, 4.3 and 5.0-5.2 G), 21 Nov 00:30.
Captures: D:/F117A-Scratch-Files/r45-owner-motion/s4_* (four windows, 180 pictures each), flick.py (wrong pixels against the
default one picture back, and excess flips: pixels changing between pictures more often than in the default). The hardware path
(menu 3) still approximated the exact compositor's depth rules (remaster_raster.c 260-277, decal_hidden). Now, all on with
F117_HW_GROUND_TIES (each with its own off switch):
- Over the ground (owner bit 11) a polygon always wins (k = 0): HK_UNDER, a pre-pass of each polygon segment that sets the depth of
  ground pixels it covers to the far plane and clears their mark (F117_HW_GROUND_UNDER=0 off). The gray pads around the buildings
  vanished into the green field in menu 3 (owner: "patches of color around the buildings flickered"); now as the default; window
  4.95 G excess flips 275,851 to 213,594 (menu 2 198,873).
- Ground over another object only where clearly in front (k = 1.03): object polygons (owner not 0, HK_OBJ) mark stencil bit 2;
  ground is drawn normally where the bit is clear and at depth / 1.03 where it is set (HK_GROUND_OBJ).
- A ground object never hides another object's lines: a second line pass over ground pixels without the depth test
  (HK_LINE_GROUND). The hangars' yellow door stripes (one game pixel, lines) had a gray row of the apron through them (owner
  23-32-26: "thin horizontal gray line through the yellow line"); rows 489-490 at x 2664 were 36,36,36, now 199,174,4 as the default.
- A later face of the same object wins a tie within 0.01% (k = 0.9999): its depth is scaled when built (F117_HW_POLY_TIE=0 off).
- Lines have screen-aligned square ends, as the default stamps them (owner: "the ends of the line should be squares that are flat
  on top"): each line is the hull of its two end squares (F117_HW_SQUARE_LINES=0: the old rotated quad).
- One render pass until each depth reset instead of one per segment.
Window results (median wrong pixels a picture against the default, before these rules to after): runway 1.74 G 1,784 to 1,169;
parked jets 2.33 G 6,399 to 6,099; green field 4.26 G 5,209 to 5,204; buildings 4.95 G 6,303 to 6,275; excess flips lower in all four.
Stage 2 (menus 2 and 3): with the target view, models that stay still in the world (the parked jets) now take the same camera as
the terrain instead of the scene pair's (F117_STAGE2_VIEW_STATIC=0 off); F117_STAGE2_FORCE_EXTRAP=T (diagnostic) makes pictures
at t below T use the previous interval's pairing, as when the copy is late. With half the pictures extrapolated, the parked jets'
area: median 204 to 158, mean 328 to 255 wrong pixels. The green field at 4.3 G (owner 23-33-08) appears over four pictures
identically in the default, menu 2 and menu 3 (0, 546, 1,633, 2,488 pixels): the game's own ring boundary, not reproduced as a
fast-path fault.
4K 60 check (owner's request, 21 Nov 00:30): visible 4K window, vsync, menu 3 settings, runway replay 1.5 to 5.2 G, ABAB with
the rules above off and on (private/partb/vis2.sh, vis2.py; D:/F117A-Scratch-Files/vis2/r1). Per run about 3,700 frames,
median 16.59 to 16.61 ms, p99 19.4 to 19.7 ms both ways; frames over 20.9 ms: off 0 and 2, on 1 and 3; one frame of 36 ms in
the second "on" run (none over 31.7 in the others). The GPU raster pass, sampled 11 to 13 pictures a run: median 2.8 to 9.9 ms
(both ways within that range), the sample too small to resolve a difference.

Parked jets jitter during takeoff, menus 2 and 3 (owner, 21 Nov 13:40; everything else on the 00:40 checklist confirmed fixed).
Cause: the camera's travel between two step scenes is measured per depth scale from a sample of about 4,096 paired primitives
(s2_travel), and a scale with fewer than 8 samples was dropped. Near the tower the parked jets are the only primitives at scale 128
(31 faces), so from about 2.41 G on the scale was dropped and the jets fell back to the screen blend with their partners, while the
ground took the camera at the picture's own time. On time (fixed cadence) the two agree; at live speed, with late scenes extrapolated
to t 1.5 during the rotation's pitch bounce (game pitch 768, 1024, 648), they do not. Fix (default on in Stage 2,
F117_STAGE2_TRAVEL_SCALE=0 restores the old way): a scale without a measured travel takes the nearest measured scale's travel times the
ratio of the scales. Where both were measured the rule holds: 128 = 2 x 64 (753,848 against 755,924 along the travel) and 64 = 4 x 16
(0.3%); scale 1 (the game's own drawing, a mix) does not fit and is used only when nothing else was measured.
Diagnostic F117_STAGE2_PATH_LOG=1: per blended picture each model object that is neither terrain nor flat, with the blend path of its
faces (p0 terrain view, p1 still model on the terrain's camera, p2 moving, p4/p5 screen blend, p6 no travel for its scale, p7/p8 unpaired),
its mean screen place, nearest vertex, scale, and `dev`, the largest distance in game pixels of a drawn first vertex from the still-model
place; with [s2-travel] lines comparing each scale's measured travel with the best-sampled one's.
Live runway replay 2.25 to 2.48 G (private/r45/owner-motion/jets4.sh, D:/F117A-Scratch-Files/r45-owner-motion/jd_*), two runs each way,
jet faces on screen: old way 11 and 11 pictures more than 1 game pixel off the ground's camera, worst 25.2 and 23.9 game pixels; new way
0 and 0, worst 0.3. At fixed cadence menu 2 matched menu 1 picture for picture before and after (16-picture strip at 2.404 G).
The parked jets' size is the game's: the aircraft loop (VGAME 9A7C) draws aircraft at twice the size, and as models out to twice the
distance, only in the cockpit view ([368C]) with altitude plus the nearest airfield's distance ([9922]) above 1,500; on the runway it does not.

The far white dot before takeoff (owner's circle, 21 Nov 14:21: the dot on the horizon far right, half-size picture about x 1725, y 236).
What it is (F117_WIDE_DOTS_LOG, which now also prints the unit's place and the eye's): unit 3 of the aircraft table, model class 2, at
(25,670, 15,400), first seen at altitude 18 and climbing (223 by 1.459 G) while moving south: an aircraft taking off from another
field. The game draws no aircraft past 4,800 (octagonal range); this one is at range 10,237 (about 9,260 straight-line map units, depth
7,679), so only the Remastered far-aircraft overlay shows it (Draw distance Maximum), at one game pixel (depth under 8,191, the one
far-size rule). Its rate, 60 map units and 205 altitude units in about 2.9 s of game time, is a believable climb-out (about 400 knots,
4,200 ft/min) if an altitude unit is a foot and a map unit 32 feet (the game's alt >> 5), which puts it near 90 km away; inferred from
that consistency, not from a stated scale. Geometry: 7 map units up against the eye's 0.75 at 9,260 away is 0.04 degrees above the
horizon, 0.17 game pixel: it belongs on the horizon row, and in the game's flat world nothing lies between, so drawing it is
consistent with the overlay's rule. As realism it is generous: a fighter at that range is below the eye's resolution, at dusk with no
lights. The original's own dots (one game pixel out to 4,800, about 47 km) are the same kind of aid.
The blinking (menus 2 and 3, live speed only): whole step scenes had no far dots (F117_STAGE2_PATH_LOG [s2-fardot]: dots 0). The kept
dots (rerun.c g_pend, g_air_late) were one shared list; a Stage 2 scene copy runs in slices across display frames, and when another
copy reached its flush between the scene's walk hook and its own flush it took the scene's dots (102 such flushes in a 95-million-clock
window). Now each kept dot carries its machine, a flush takes only its own machine's, a machine's new frame drops what its last frame
left, and the lists are per thread (copy thread); F117_FAR_AIR_SHARED=1 restores the shared list. Live replay 1.38 to 1.475 G, 50
pictures each: missing in 23 (menu 2) and 19 (menu 3) before, 0 and 0 after; menu 1 at fixed cadence 0 differing pixels over 80
pictures, machine hash 17f6c1d6c7063363 both; presentation and host tests 42/42.

Far aircraft dots by real size (owner, 21 Nov 14:32, the recommendation taken). Far light size Perspective (the default): an aircraft beyond the
game's 4,800 is one game pixel at depth 256, where the aircraft loop swaps its model for a dot ([DEBE] = z' >> 3 above -32, matched.c 34700,
VGAME 9BDF), and 256 / depth beyond, never under one screen pixel (remaster_live_overlay_rect grows it): at 4K one screen pixel from about
2,300, so every far aircraft. Lights keep the shared rule (one game pixel to 8,191, then 8,191 / depth): a light is seen by its brightness, an
aircraft at dusk by its size. Original: the shared rule for both, unchanged. Menu 1, 1.38 to 1.46 G, 80 pictures: only the dot's 24 half-size
pixels a picture change (the 9 x 9 block at 4K becomes one pixel; Desktop\ONShots\20261121-1449-far-aircraft-dot-before-after.png); with
Original 0 differing pixels; machine hash 17f6c1d6c7063363 in all four runs. Note: an aircraft crossing 4,800 still changes from the game's own
full-game-pixel dot to one screen pixel; the game's own dots inside 4,800 are untouched (option b would shrink those too).
Stage 2 blend: each part looks the travel of a depth scale up once (same values). Tried and reverted: preferring a well-sampled scale (32+) over
a scale's own few samples made the parked jets worse (17 to 33 live pictures over a game pixel off a run). Still open: in some pairings 8 of a
parked jet's ~30 faces are judged moving (its own scale measured from 8 samples, all the jet's), and in a held stretch (t 1.000 for five
pictures) they slide up to 34 game pixels; 0, 0, 2, 5 and 1 live pictures in five runs (11 a run before the travel fix).
Rigid-object vote (21 Nov 15:45, src/present/remaster_live.c): model faces vote still or moving per object request (s2_rigid_objects). Before the
parallel blend, the faces of each model object vote; the majority of those with a test decides for all faces of that object.
Guard added: a face judged moving whose partner is missing or not reprojectable falls back to still (cannot slide without partner).
Live runway replay 2.25 to 2.48 G (private/r45/owner-motion/rigid.sh, jr_1..jr_4): in four runs (753-756 on-screen jet pictures each),
pictures with any face judged moving dropped to 0 across all four runs (0, 0, 0, 0; baseline 11/run; travel fix alone 0-5/run).
Over 1 game pixel off: 3, 2, 2, 2 pictures. Diagnostic F117_BLEND_TIMING added to instrument the vote and parallel blend duration.
Residual explained (24 Nov): every one of those pictures is the same three faces of the near parked jet (model 3) as the camera passes it,
2.43 to 2.45 G: depth down to 2.8 units, so s2_reprojectable refuses them (a vertex nearer than F117_STAGE2_REPROJECT_NEAR, 4: the near-plane
gap rule of 20 Nov) and, unpaired, they are held (path 7). F117_STAGE2_PATH_LOG now prints the screen box of the faces over a game pixel off
(devfaces): x -13,509 to -1,088, y 249 to 2,703 game pixels in every such picture, wholly outside the wide view (about x -53 to 373), so no
screen pixel shows them; the jet's other 30 faces are 0.00 off. Four live runs with that build (jd_1..jd_4, 797-806 pictures each): faces judged
moving 0, on-screen faces over a game pixel off 0 (off-screen only: 3, 2, 3, 3 pictures); final machine hash 6f1c98e5411558b6 in all, as
before the vote. Menu 1 against HEAD (2e31094, built from it): 32 pictures 2.25 to 2.48 G byte-identical, same machine hash. Also fixed: the
F117_BLEND_TIMING line had a literal newline in its string and used SDL_GetTicksNS in a library f117run links without SDL (the tree did not
build); it now uses now_ms. Captures: D:/F117A-Scratch-Files/r45-owner-motion/jd_*, m1_head, m1_new.

R39 and 4K 60 on the owner's late flight (session-20261108-211031, 21 Nov 14:27-14:47; private/partb/late4k.sh, late4k.py, slowsplit.py;
D:/F117A-Scratch-Files/late4k). Visible 4K window, vsync on (60 Hz), Maximum, Model detail Full, wide, ABAB, CPU load 5-7% mean. Frames over
20.9 ms (a missed vsync) by stretch, two runs each:
  menu 1 (default): 2-8 G 12-24%; 8-9 G 84-85% (median 22.4 ms); 9-10 G 100% (25.6); 10-10.4 G 100% (27.7). Whole flight 31.7%.
  menu 3 (Stage 2 + hardware raster, try_fastpath.bat): 2-9 G 0.6-2.7% (median 16.2-16.4); 9-10 G 15-16% (17.6); 10-10.4 G 27-31% (19.0-19.3).
  Whole flight 4.0-4.3%. Both: about 30 frames over 31.7 ms in the first stretch (loading).
R39 reproduced in the default: the cost climbs with the scene from 7 G. The fast path holds 60 to 9 G and not after. Traced menu 3
(F117_SLOW_FRAME_TRACE, frames costing over 12 ms): the worker wait (GPU side) is the same early and late (median 11.7 and 11.1 ms); what grows
is main-thread CPU: the Stage 2 blend p90 1.1 to 5.5 ms and the copy's commit p90 5.3 to 8.7 ms. The travel fix is not the cause (with it off:
blend median 1.40 both, 735 against 744 slow frames). So 4K 60 is not safe at the end of this flight; the remedies are the planned ones: the copy
off the main thread (the copy thread's parity race, slice 307) and the blend on more helpers or off the critical path.

Step 2a, the late blend cost (24 Nov; private/partb/late4k_diag.sh: late4k2.sh's menu 3, hidden, F117_SLOW_FRAME_TRACE and F117_BLEND_TIMING=0,
D:/F117A-Scratch-Files/late4k/d1..d3). The trace's "blend" phase in main.c is drawlive_stage2_view plus the whole remaster_live_stage2_blend call.
Split (d3, per billion clocks, median/p90 ms): through 8 G the call is 0.90/1.13 to 1.49/1.77 (vote 0.15 to 0.25, parallel blend 0.76 to 1.24,
both growing with the primitives, 35,000 to 63,000) and drawlive_stage2_view 0.03. From 9 G the call's p90 is 5.38 (10 G: 5.71) while the vote
(p90 0.32) and the parallel blend (p90 1.67) stay small: the rest is the output array's growth. remaster_live_stage2_blend grew its output to
exactly the new count (realloc to nr->n); late in the flight the scene grows nearly every step (63,000 to 75,000 primitives, about 250 bytes
each), so 256 of 867 pictures at 9 G and 153 of 310 after 10 G reallocated and moved about 18 MB, 3.6 to 4.0 ms each. Not helper contention
and not unsplit work (the blend ran on the copy's pool, 8 parts, every time). The vote added 0.15 to 0.3 ms (d2 against d1, the build before it).
Fix: grow by half again (s2_grow_cap; F117_EXACT_GROW=1 the old way), also in remaster_live_done_clone (the scene copies grew the same way).
Result (d4, same script): growths 256 at 9 G to 4, 153 after 10 G to 0; the blend phase median/p90 after 10 G 2.30/5.70 to 1.80/2.10 ms (9 G:
1.80/5.40 to 1.70/2.00); before 9 G unchanged. Exact: late flight at fixed cadence (private/partb/late_exact.sh), 32 pictures from 9.5 G
byte-identical with F117_EXACT_GROW=1 and without (two runs), final machine hash 172ae2ba9497b651 in all three; presentation and host tests
42/42. The d4 run's machine load was 17.8% mean (d1 2.9%), so its frame totals are not an M1 number. The vote (0.31/0.37 ms after 10 G) is
left serial: too small to be worth splitting. What still grows late is the copy's slice (p90 5.5 to 5.8 ms after 9 G): step 3, the copy thread.

Step 3, the copy thread's parity race: cause found and fixed (24 Nov; private/r45/bank_slice2.sh, D:/F117A-Scratch-Files/copy-race). The copy run
interpreted only (F117_COPY_INTERP=1, diagnostic: the copy never enters the recompiled-code runtime) still parted from the thread-off run (four runs:
at slice 307 and at 8,957,069,691), so the runtime's shared tables were not the cause. The parted slices showed the live machine ahead in the same
clocks: one slice in other code (087b:06d2/06ec, MGRAPHIC, against 0f2a), the next at the same block copy (087b:121c) with less of it left. The cause:
rerun.c's g_walk_busy (rerun_extra_active: the copy's far-scenery placement is running) was a plain static beside the thread-local g_coarse_busy. With
the copy on its own thread, the live machine's model hook (remaster_live_exec, k == 1) saw the copy's placement as its own and skipped the live
game's drawing of that model's faces (it pops the return), so the live game drew less, ran ahead and its screen and machine hash changed; it also
skipped the live frame's camera capture (k == 0). Only with F117_COPY_THREAD=1 (off by default): the default and the sliced copy were never
affected. Fix: g_walk_busy is thread-local (F117_TLS), as is the diagnostic remaster_prim_source. Slice traces 8.935 to 8.96 G, copy thread on,
four runs: 425 of 425 slices identical to the thread-off run, final hash 3371c8426c7bbb59 in all (without the fix every run differed: 2 to 4
slices, four different final hashes). New diagnostic: F117_REPLAY_INSN_TRACE=FROM,UNTIL,FILE (the live machine stepped and logged per instruction).
Proof: whole late flight to 10.37 G at fixed cadence, menu 3 (private/partb/late_exact.sh with F117_REPLAY_HASH_EVERY=100000000), copy thread
on twice and off once: 104 of 104 hash checkpoints identical, final hash e2868f7906ab544e in all three; copy-thread crash loop 6 of 6. Full gate
gate_ct2: everything passed except the far-aircraft guards, whose 13 Nov baseline predated b22d0c9's dot size (the build before 24 Nov gives the
same 28 differing pictures, and all 2,703 of its checksums equal this build's; with the far aircraft off all equal the original baseline): baseline
regenerated from 2e31094 (old kept as baseline-farair-20261113), and this gate's CPU and GPU guard outputs equal it at all three distances.

Visible 4K 60 A/B on the late flight, 24 Nov 16:25-16:32 (private/partb/late4k_diag.sh HIDDEN=0, menu 3, vsync, one valid pair; the owner quit the two b runs,
so they exited at the logo). Frames over 20.9 ms, whole / 9-10 G / 10-10.4 G: copy thread off 0.70% /
1.90% / 2.70% (2-9 G 0 to 0.5%); copy thread on 1.93% / 5.33% / 8.89% (from 6 G 1 to 4.4%). So on screen the copy thread makes it worse; with
it off, after the 24 Nov blend fix, the end of the flight is near the goal (21 Nov: 15-16% and 27-31%). Earlier runs that day reported as
visible (late4k v1, ab_*) were hidden: the app hides the window whenever F117_HIDDEN_WINDOW is set, even to 0 (script fixed), so they do not count.

R47, mountain lines that darken on approach (owner, 24 Nov 16:31; late flight, menus 1, 2 and 3 alike, copy thread off and on). Found with
F117_LINE_SERIES=FROM,UNTIL (new diagnostic: per composed picture, lines by shrink and source and the far-size width sums by shrink) and Tab shots
every 100 M (private/partb/late_shots.sh): no sudden change in line counts, but at 8,908,669,691 exactly 188 lines move from shrink 4 to shrink 2
(total unchanged), and the coast's mountains turn from light grey faces to dark faces with heavy outlines between 8.8 and 8.9 G (owner confirmed on
the sheet). Their line width is continuous (width sums 48.1 before, 48.3 after), so not the far-size rule. Cause: rerun.c gives each far pick the
game's fade by depth (far_detail, VGAME 1039:011A, the darken byte that darkens shaded colours) from zh in the drawn level's units, 4 times coarser
per level, so far objects read 4 or 16 times nearer, are faded too little (too light), and darken at once when they move to a finer level, again
at each level change. Switch F117_FAR_FADE (rerun.c): 0 the drawn level's depth (today, the default until the owner chooses); 1 the own ring's depth
(the game's fade carried on past its reach); 2 the own ring's depth held at the game's reach (8191). Late flight (D:/F117A-Scratch-Files/late-shots/
fade0..2): brightest land (90th percentile) at 8.2 / 8.6 / 8.906 / 9.25 G: 0: 28 / 28 / 28 / 23.7; 1: 21 / 21 / 22 / 23.7; 2: 21 / 22 / 22 / 23.7: with
1 or 2 the far mountains already have the shade they have close up, so nothing pops; all three agree close up. Machine hash identical in all three;
the cost is a shift and a compare per far pick, the drawing is the same. Runway flight (also dusk, day_fade0..2): options 1 and 2 change 600 to
2,500 pixels a picture after takeoff, none black. Sheets: Desktop\ONShots\20261124-165529-R47-mountain-fade-far-vs-close.png and
20261124-170024-R47-mountain-fade-daylight.png (dusk despite the name). Recommended: 1 (the game's own rule by true distance, no invented cut-off),
after a check on a daylight flight that the farthest mountains do not go too dark (2 never darkens past the game's reach edge).

## R48: see-through ridge at draw distance Maximum (24 Nov 2026)

Owner crop, Persian Gulf route secret_airstrip_return, 4.0 G: far sea and coast lights inside a near ridge. Original 320 x 200 and Remastered at draw distance Original: solid ridge. Probe (F117_REMASTER_PROBE_BOX=162,56,180,68, PROBE_FROM 4.0 G): the ridge is model 10 at true depth 6.4 M with flat = 1 (a ground object); the far scenery over it is models 40 and 42 at 60 to 80 M, not flat. The ground rule (remaster_raster.c, polys*.hlsl, strokes*.hlsl, hw.hlsl: a ground object never hides another object) let them through. The ground test (remaster_scene.c) called an object level when every polygon was within 25.8 degrees (cosine 0.9). F117_FLAT_LOG=1 on that flight and on the runway flight 20261103-154444: ground objects (runways, aprons, roads, sea, desert tiles; models 0-8, 14-36, 59-62, 71, 79-84) have least cosine 0.9727 or more; the hills (models 10, 11, and 9 on the runway flight) 0.9627 or less. Threshold now 0.9677 (14.6 degrees), F117_FLAT_COS overrides. Result: 4.0 G ridge solid; of four shots 3.5-5.0 G two change (4.0, 4.5: lights and edges along the hills now hidden), two identical; machine hash e235e56696343634 both ways; F117_FLAT_COS=0.9 equals the earlier default picture. Limits: two flights measured; a future level object tilted between 13.4 and 14.6 degrees, or a hill under 14.6, would still be classed by angle alone.

## Flicker scanner, standing check (25 Nov 2026)

Tools (private/partb/flicker, untracked): scan.sh FLIGHT EXE [STEP] (fixed cadence, menus 1 and 3, 24 consecutive pictures per window), analyse.py, selftest.py, live.sh (live pace). Two measures. **A-B-A** (a pixel that differs from both neighbours while they agree, 16-pixel blocks, menu 3 at least 12 events and menu 1 at most 2) finds true back-and-forth flicker. **TEXTURE** (new, from R49: its fine lines on a hangar door gave 0 A-B-A events) flags blocks whose median edge-pixel count over the window is at least 96 of 256 in menu 3 and at most 24 in menu 1, i.e. dense fine structure on a face menu 1 draws plain; an outline that moved a pixel (menu 3 draws the picture at its own time) does not reach it. `selftest.py` (no game run) checks: clean data flags nothing, an injected A-B-A flicker is flagged by A-B-A, injected steady fine lines are flagged by TEXTURE and not by A-B-A, the stored R49 old-way capture flags its door (796 edge pixels in menu 3, 0 in menu 1) and the fixed capture flags nothing. Not proven: that A-B-A flags the runway-stripe flicker of 20 Nov (`F117_HW_GROUND_TIES=0` gave 0 events at 1.1-2.6 G and 3.7-4.2 G; the clocks of that flicker are not recorded).

First scan of all seven test flights (exe with the R49 fix, 0.5 G steps, 1 G on the two long flights): **0 A-B-A events everywhere**; TEXTURE regions after the density rule: late 2, runway 7, busy 18, airair 19, secret 0, long1 6, long2 15 (not yet all triaged). Most sit on the horizon row (menu 3 draws more far lights and ground detail than menu 1 there: content, not flicker; to be sorted by looking). **Finding F1 (a real menu-3-only difference):** long2 session 20261110-125342, 14.1 G: the game draws a yellow flash and a dark aircraft silhouette (HIT BY SA-N-4) for 18 consecutive pictures (about 139,000 yellow pixels, menu 1); menu 3 never draws it in that window. Probe at the first picture (F117_REMASTER_PROBE_BOX=0,40,140,120): menu 1's frame has 11 model-15 primitives (owner AA621000, scale 32, true depth 28,000 to 60,000, one polygon behind the eye, colour word FF0D); menu 3's frame has none. Explanation consistent with it, NOT proven: the effect is drawn in only a few of the game's views (18 pictures is about 1.03 M clocks) and Stage 2 builds its scene once per 4 M-clock step, so a short effect between two step scenes is never in one. Needs the owner's decision (it is the design of Stage 2, not a defect of one rule). **F1 initial timing diagnosis (25 Nov 12:30, F117_STAGE2_TRACE at 14.1 G, long2, menu 3; superseded by the distinct-picture trace below):** step scenes 3306 and 3307 are built at about 14.0975 G and 14.1015 G (a step is 4 M clocks); the flash lives from 14.1 G + 57,073 to about 14.1011 G, entirely between them, so no step scene contains it and the in-between pictures (interval 3306-3307, t 0.64 to 0.88, 'proper') show only the blend of two flash-free scenes. It is a game object with a sub-step life. Options with no added latency, none built: (1) a per-picture legacy copy (menu 1's way, the NO-BLEND path) only on pictures where a short-lived object exists, about 20 ms on those pictures (about 18 late frames at a hit event); (2) a restricted copy that walks only the short-lived objects and is composed over the blend in depth order (needs which game table holds the effect, not yet read; layering to be proven behind and in front); (3) leave it as a Stage 2 limit. Rejected: a scene per game view (undoes Stage 2's speed), delaying the picture to the next step (adds latency, catches only effects that span a boundary). Scan outputs: D:/F117A-Scratch-Files/flicker/scanall (reports re_*.txt, crops in each flight's regions folder).

**PATCH measure and F2 (25 Nov 12:45).** A third measure, PATCH (analyse.py): per picture, 16-pixel blocks in which at least half the pixels differ between menu 1 and menu 3 by more than 60 (sum |RGB|); a picture is flagged when at least 40 such blocks form one 8-connected group (an object one menu draws and the other does not). selftest.py adds: an injected solid patch is flagged, clean data is not. Run over the stored scans (D:/F117A-Scratch-Files/flicker/scanall/p_*.txt): late, runway, secret nothing; busy 2.6, 4.6, 5.1 G; airair 6.1, 6.6, 7.1, 7.6, 8.1 G; long1 3.1 G; long2 6.1 and 14.1 G (the F1 flash, 23 of 24 pictures, 405 blocks). Busy 5.1 G looked like ground shifted by the picture-time difference (not yet proven for the others). **F2 (real, menu 3 only, not yet diagnosed):** on the Vietnam route airair_type7 from 6.1 to 8.1 G menu 3 draws the ground band below the horizon sea blue where menu 1 draws it dark green, in every flagged window (24 of 24 pictures, up to 842 blocks); crops in D:/F117A-Scratch-Files/flicker/airair/regions/*_patch.png. A split run (menu 2; menu 3 with F117_HW_RASTER=0; menu 3; 6.1 G + 12 pictures) decides which layer turns it blue. **F2 reclassified (25 Nov 13:20): the DEFAULT renderer (menu 1) is the one in error.** The original presentation at airair 6.1 G + 12 pictures (--presentation original, 320 x 200 shot in D:/F117A-Scratch-Files/r47-day/g_orig) shows sea blue below the horizon; the MFD map puts the aircraft offshore heading about 135 (out to sea). Menus 2 and 3, and menu 3 with F117_HW_RASTER=0, all draw it blue; menu 1 draws green land. A probe (F117_REMASTER_PROBE_BOX=0,60,320,96 at that clock) found no logic fills (FDxx) and no primitives in the box in either menu 1's or menu 2's frame, so the probed frame is not where the blue comes from; band_state.c uses the game's fixed ground base 0x70 in both its exact and fine paths, so the band code is not the difference. Not yet known: which drawing paints the sea in Stage 2 and the original and is missing in menu 1. Splits (13:40, one shot each at 6.1 G + 12 pictures): menu 1 is green at draw distance Original, Far and Maximum, and with F117_WIDE_DOTS=0; Stage 2 (menu 2) is blue with F117_STAGE2_TARGET_VIEW=0 and with F117_STAGE2_REPROJECT=0 as well. The sea in this game is large OR 0x80 fills (ground index 0x7E becomes the sea's 0xFE; R36 trace, docs/gpu-compositor.md): menu 1's per-picture copy produces no sea fill here, Stage 2's step copy does. **Cause narrowed (14:30):** menu 1 with F117_FAR_WALKER=1 (the game's own terrain walker instead of the native far scenery, rerun.c far_scenery) draws the sea (30,50,83); F117_WIDE_SCENERY=0, F117_NATIVE_RANGE_CULL=0 and F117_NATIVE_REFRESH_PART=0 each stay green (0,48,0). So the native far-scenery path loses the sea's OR 0x80 fills that the game's walker produces; how (the walker draws them itself rather than as model instances, or an instance class the native picker skips) is not yet read. Next: read the walker's drawing at its call (04E6, matched.c) for the OR fills, then make the native path emit them or hand those cells to the game, exactly; prove menu 1 = the original's picture over the 6.1-8.1 G stretch, then the guards and the gate (this changes the default's pictures).

**R50 follow-up (25 Nov).** The 04E6 walker uses the tile index at 0871 and emits its entries through E2B6, including the ring-4 base entry on the centre-cell path at 0725. The far-walker probe emits OR 0x80 polygons from models 20 and 58. Warming the render copy from 6.057 G with seek reproduced the green centre in menu 1 at 6.100685 G (RGB 0,48,0), while the far walker (30,50,83), Stage 2 (32,52,85), and the original (32,52,85) drew sea there. Starting composition just before 6.1 G instead gave blue in menu 1 with either walker, so the walker toggle alone does not identify where the fill is lost. Placement traces also show two eye positions in a frame (forward view and the camera display). Compare the fills before and after the HUD boundary in the completed copy.

**Scanner triage (25 Nov).** Reviewed the TEXTURE crops against the reports for all seven flights. The reports list 67 regions (airair 19, busy 18, late 2, long1 6, long2 15, runway 7, secret 0). The flagged areas show the R50 sea mismatch, the F1 hit flash, displaced horizon and lights, cockpit or HUD edges, and existing scenery. No additional R49-style fine lines on a plain surface were visible in the crops. The remaining busy PATCH window at 5.10 G shows the same shoreline, roads and lights at different vertical positions. In its half-size PATCH crop, the mean absolute RGB-channel error after another 2x reduction falls from 15.65 at the same picture index to 2.91 when menu 3 pictures 20 and 23 are compared with menu 1 picture 0. The other non-F1, non-R50 PATCH windows (busy 2.60/4.60 G, long1 3.10 G, long2 6.10 G) were already classified as picture-time offsets.

**R50 cause (25 Nov).** The trace shows a complete forward scene (origin 159,52, 1,149 primitives, 23 OR 0x80 fills) followed by the complete camera-MFD scene (origin 207,139, 3,304 primitives, 18 OR fills) from the same copy. Original draw distance and disabling own-face skipping also complete both scenes. The MFD's scene overwrites the forward scene in the collector's single compositor slot, so the forward horizon falls back to a green band. The old far walker reaches the copy's end with only the forward scene completed at that picture, explaining why its toggle appeared to restore the sea. VGAME BCEF starts the camera view through D826 with view block [4070]; C251 calls its terrain walk and C32B finishes it. The collector now keeps the main scene and stages its HUD split with the primitives. Since the camera image is blitted into the picture layer, its guest terrain walk and faces must run, including in render copies. The first version preserved the forward scene but still skipped guest faces inside the MFD; the screenshot comparison exposed that omission and prompted the guest-drawing change.

**F1 source (25 Nov).** The original replay reaches the moving-object pass at 14.099655973 G and calls BB0D from 9DDE with SI=0038 (projectile slot 2 of the 1Ch-byte records at 3C3A) and BX=0090 (weapon type 8 times 12h). The C436 lookup returns model 000F. This is the visible SA-N-4 projectile model. The hit path at 6F1B changes the projectile's life word at slot +0Eh to 2*S and records the effect position, so a near-camera glimpse does not establish that the slot itself was born and died during the display interval. The distinct-frame replay shows menu 1's broad yellow model face at 14.100 G; menu 3's first picture has a dark silhouette, followed by a yellow face at 14.101 and 14.102 G, with a different size and position. At 14.100 G both plans use scenes 3306?3307, at t=0.748 in menu 1 and t=0.423 in menu 3. Thus the first frame differs and the projectile persists into later pictures. A restricted redraw must check the existing model request before inserting or replacing it. The earlier Tab-queue scanner could issue several shots for a single presentation because 57,073 requested clocks are shorter than the replay's 60-Hz host frame. The scanner now captures 24 distinct pictures, validates the clock lists and exact counts for both menus, and uses the actual clocks in its reports.

**Distinct-frame scan, late flight 2.25 G.** No TEXTURE flags on the R49 door. Six A-B-A regions on the fixed R49 executable, previously hidden by duplicate samples. The hangar's vertical yellow stripe only passes through each screen position, which makes a one-pixel A-B-A even though the stripe moves monotonically (half-size left edge 187,183,179,176,172,168,164,160,155,151 in menu 1; 194,191,187,183,179,176,172,168,164,160 in menu 3). Four regions flag the HUD tape around 2.263 G. Menu 3 briefly moves a readout before the next settled position; menu 1 transitions once in this window. Splitting HUD interpolation and the pre-HUD snapshot path before classifying it. The sixth flag is at the light near the horizon. Evidence: late/run.bYkIDOnS. The scanner self-test passes and the gate now runs fresh captures; the full gate has yet to run.

**R50 replay verification.** Menus 1 and 3 at 3840 x 1800, 24 distinct same-clock pictures in each of five windows at 6.1, 6.6, 7.1, 7.6 and 8.1 G. The sea mismatch no longer trips PATCH in any of the 120 comparisons (previously 24/24 in each window). The report still lists 15 A-B-A and two TEXTURE regions, mainly camera-MFD content and moving features. Replay machine hashes match between the menus at every sampled checkpoint in those runs. Both old-versus-fixed menu 1 checkpoints in the 6.1 G replay also match. The sheet at Desktop/ONShots/20261125-153907-R50-Vietnam-sea-final.png shows the original and the two fixed menus, including the restored camera MFD. The new unit case checks live collection, direct copy and deferred copy. It passes with the rerun isolation test; the combined gate remains due.

**F1 restricted-copy measurements (25 Nov).** The Stage 2 trace logs the planned picture. The present log records the displayed one. At 14.100 G menu 3 displays interval 3305?3306 at t=0.921, planned two 60 Hz display frames earlier. Menu 1 displays 3306?3307 at t=0.748. An isolated copy of slot 2 with a diagnostic phase offset cut PATCH from 18 of 24 pictures to 9 of 24 (f1-extended.LPkziXZb and f1-extended.uRQBDBRH). In the first picture each menu draws exactly 193,225 solid flash pixels in the top-left crop. Menu 1 draws them at RGB 255,255,85 and menu 3 at RGB 255,85,85. The frame probe confirms the same colour word FF0D, and the software compositor shows the same palette-phase change (f1-extended.QGCrf8K1). MGRAPHIC 019C:125C cycles DAC entry 0Dh. The stage A compositor resolves it against the palette captured for the queued job. The restricted copy took 7.68 ms in the parallel correctness replay. The colour phase, later picture differences and the depth-layer proof remain open.

**R47 daytime-transition candidate (25 Nov).** The START mission generator chooses mission byte 0x33 before VGAME starts. Changing the Vietnam replay's boot-time seed from 700000003000000 to 700000004000000 generated a dispatch with the same theatre and launch clock. VGAME initialized [368A] to 0 at 3.10, 3.15 and 3.20 G. The original dispatch gave 1. VGAME 4973 chooses the day target at DS:164A for this dispatch and takes 2 ? (([E30C] + [E31E]) & 15) startup steps toward it. E530 moves each six-bit palette channel by one per step. In flight 4E5F continues to advance the sky entries 80h?8Fh at mission clock phase 10h modulo 40h. At 3.25 G the live sky's average absolute distance is 29.44 six-bit levels from the day target and 2.94 from the night target. Sky entry 88h is RGB 48,36,77 versus the reached day target of 109,186,235. A zero mission flag selects the destination palette. The candidate pictures still show the low-light transition and do not qualify for R47 daylight review.

**Latest F1 palette check.** The restricted copy's queued picture now samples DAC entry 0Dh from the captured scanout at compositor release. In f1-extended.prcoltMs the first two yellow faces have the same solid pixel counts as menu 1 (193,225 and 133,605). The unchanged PATCH test still flags four clocks at 14.103, 14.107, 14.111 and 14.123 G. The comparison at the final clock also contains a horizon displacement. The copy is experimental and the depth proof and full gate are pending.

**Daylight flight and replay.** The Vietnam dispatch reached the day palette while parked using the original cockpit's navigation clock controls, then took off. The read-only observer recorded a zero difference from the day target across sky entries 80h through 8Fh while airborne. The pilot turned west onto heading 282 degrees and crossed the coast around 9.4 G. Recording and original frames are in D:/F117A-Scratch-Files/r47-day/pilot-daylight-ffe84457. The first six app comparisons are invalid: the benchmark INI enabled the real-time cadence override and the aircraft crashed before the capture clocks. Six reruns use the recording's original cadence and fixes off. Check their app frames before presenting any fade comparison.

**F1 phase sensitivity.** In f1-extended.dQCatCe8, reducing the diagnostic phase adjustment from 0.0775 to 0.059 cleared the three remaining flash PATCH regions. The unmodified scanner reported one picture at 14.123 G. The side-by-side crop remaining-patch.png shows the same shoreline and lights shifted vertically at the right edge. The flash is outside that region. This isolates the visual residue to a separate timing difference. The diagnostic phase offset is not a production fix, and the depth-layer proof remains open.


## Resumed rounding audit, 28 November 2026

R63: the owner approved exact alignment with the 3D scene in the resumed
Codex chat. Keep the precise paths opt-in until their visual review; do not
restore the original integer projection bias as a default.

R62: the original `F117_FAR_EXACT_LOG` calculation measured lateral
camera-space error divided by reference depth. That misses perspective
error caused by depth. The corrected checker compares both complete
`256 * coordinate / depth` projections and excludes origins behind the eye.
Its shared camera matrix and origin-only scope cannot prove all vertex
transforms or timing correct. The historical millions-of-origins counts
remain historical evidence, not a closure certificate.

R61 caller inventory checked directly against `src/matched/matched.c`:

| B5DC return | Original consumer | Requirement for the precise path |
|---|---|---|
| A335 | B171 ground weapon-lock marker | Preserve selected weapon, lock state, colour and size rules. |
| A4BE | B0C2 laser-guided-bomb lead diamond | This is a lead point, not a ground detection ring. Preserve the heading-derived offset and own altitude. |
| A4ED | B4F5 ground detection ring and label | Preserve countdown-dependent margin and label. |
| A9DD | B171 target-camera mode ground marker, size 8 | Check its display/view transform separately from the forward HUD. |
| AADF | B171 air lock | Preserve weapon effectiveness and aim-window decisions. |
| AD26 | B4F5 air detection ring and label | Preserve selected detector and countdown. |
| ADDF | B171 bomb impact marker, size 5, locked, pen 29h | Preserve the original off-window fallback pinned to the HUD bottom. |
| AE8D | Bomb steering bracket | Position is not the whole geometry: preserve clamped size and deliberate alternate-frame flashing when too low. |
| AFE9 | B0C2 radio-beacon lead diamond | Preserve lead point and beacon-specific conditions. |
| B00B | B4F5 radio-beacon label/ring | Preserve frame-count modulo S margin and bearing-message timing. |

These ten paths are not interchangeable copies of the weapon box. In
particular, moving every line after a projection would also move fixed
bracket geometry or text and could erase deliberate flashing. Each needs
an original/default/precise comparison at a reproducible moment, including
visibility transitions and clipping. No R61 fix or completion is claimed by
this inventory.


The corrected R62 replay completed with exit 0, in scratch
`D:/F117A-Scratch-Files/codex-r62-20261128`. Final periodic summaries:
ring 1 3,342,674 front-facing origins, maximum 0.0595 game pixels;
ring 2 1,804,770, maximum 0.0164; ring 3 352,556, maximum 0.0000
at the printed precision. No projectable ring-4 sample was reported.
These counts are periodic running summaries, not exact final totals.
The result supports small origin-placement error on this bank. It does
not settle vertex transforms, timing or independent camera accuracy.

`F117_MARKER_AUDIT=1` traces the ten R61 projections and subsequent library
lines. The graphics driver uses BP as scratch; a first frame-chain trace
was invalid. The corrected reader finds the 8868/VGAME far-return pair,
checks 881F's bounds and ABI, and reads its unclipped endpoints. Its near
return identifies box/hexagon/diamond edges; the marker/label caller then
identifies the projected item. Fixed bracket lines, the pinned impact
fallback and the separately controlled weapon-in-flight box are excluded.
The focused ground trace found 33 complete six-edge hexagons (198 lines).

### R61 candidate: precise geometry on the HUD timeline

`F117_HUD_MARKERS_PRECISE=1` adds a read-only live B5DC watch using one
existing free live slot. Render copies reuse that address, preserving
capacity for the far walk and exact projectile/flare hooks. Live and
speculative projection contexts are separate across machine slices.
N records retain their seven original values and add the source, fractional
centre (16.16), original centre, unclipped endpoints and compact/front flags.
The coarse drawing and N=1 replay use the original values. Fine replay draws
the same shape/colour at the fractional centre, clipped to the HUD; paired
fractional centres interpolate even when original endpoints are unchanged.
There is no added render copy and no simulation write.

A first candidate put the replacement lines into the 3D scene and suppressed
their old fine mirror. Stage 2's scene clock then lost the ring for two
pictures: rejected. The replacement is now in the HUD replay records, with
its own timing and original discrete visibility/lock/size rules. The
candidate does not change the fixed steering bracket or deliberate flashing.

Ground-ring evidence: Korea sess2, seek 363 s, compose from 3.268 G, exit
3.285 G, requested shots 3.279/3.280/3.281/3.282 G, 3840x2160 window (game
captures 3840x1800), scale 9, Maximum, Full, wide, hidden fixed cadence.
Scratch folders codex-r61-hud-m1-precise-20261128 and
codex-r61-hud-s2-{default,precise}-20261128. All runs exit 0. Stage 2's four
pairs differ by 0, 226, 491, 482 pixels, confined to the ring; all eight shots
are full resolution, with one ring and the reference's presence/absence.
Pair in `[shot]` log order: sorting filenames swapped two same-second shots
in an earlier comparison and created false whole-scene differences.

Tests cover all ten ABI source mappings, nested labels, frameless diamonds,
wrapped stacks, wrong-segment/signature rejection and read-only capture;
coarse/N=1 parity, fractional stroke clipping and centre interpolation while
coarse endpoints stay fixed. The final full build and focused
presentation_hud_lines/presentation_rerun_isolation tests pass.

Not closure: real captures of the other nine cases, compact HUD, labels,
short-lived visibility/occlusion, combined precise switches, motion across
more frames, state hashes, guards/full regression gate and cost. Fractional
centres currently interpolate between game frames in Stage 2; independent
alignment against the picture camera still needs measurement.

Additional hidden fixtures on the same frozen build reached A335 ground
lock, A4BE LGB lead, AE8D steering diamond, AADF air lock, AD26 air ring,
A9DD camera marker, AFE9 beacon lead and B00B beacon ring. These are staged
drawing tests, not route credit. Full-resolution default/precise pairs:
ground-lock differences 0/0/3469/3117 pixels; LGB 0/0/4854/4146;
air-lock-v2 0/0/4386/5284. Differences stay in the marker regions and the
original presence/absence matches. Crop sheets were inspected.

**Blocking candidate defects found by the additional fixtures:** compact
air markers use fine (150.989,66.851) against game (141,73); the helper's
extra zoom division appears to duplicate scaling already in 7B28. A9DD
uses fine (158.107,53.052) against game (122,79), after the camera display
has replaced that scene matrix. Do not accept or enable this candidate.
Read B5DC's forward matrix/origin rules and preserve the picture's forward
camera independently of later MFD setup; verify both cases again after the
frozen gate. Existing precise-effect paths share fine_screen_point and need
the same compact/MFD audit before their acceptance.

Fixture recipe: Korea DS verified by F117_VIEW_LOG is 37BC. The player at
3.2775 G is (25904,17067), so target (25280,5312) cannot satisfy the beacon's
3200-unit range limit; beacon-v2 uses (25800,15000) and reaches both callers.
Air unit 0 needs its scene-unit motion longs at C172/C176 initialized along
with integer x/y/z at C16C/C16E/C170; otherwise its update resets x/y to zero.
Detailed commands are in private/partb/codex_marker_run.ps1 and the local
scratch folders codex-r61-{ground-lock,lgb,air-lock-v2,camera,beacon-v2,
air-compact}-precise-20261128. Compare in shot-log order.

Next implementation lead, read against original D826: the existing 1450
watch runs after D9A2 builds the scene camera and D9E7 sets its origin,
before the terrain/models/MFD can replace 7B28. Preserve that forward scene
matrix in separate live/copy contexts at this watch; project markers from
it without applying compact scaling twice. B082 alone is a step camera in
intermediate copies, so switching to it would restore the motion defect.
The correction is now written but unbuilt: live and copy watches capture that camera separately; all copies use a wrapper so 4:3 is covered too. Tests now exercise subsequent matrix replacement, compact depth scaling, read-only watches and unsupported-view fallback. MSVC syntax-only checks passed; executable tests and captures are pending the queued build. The currently running gate covers the archived earlier source, not this correction.

R63 correction: exact alignment remains owner-approved. The original's
integer projection is not uniformly a half-pixel pull toward the centre.
IDIV can discard nearly one quotient unit; B5DC's vertical conversion is
`q - (q >> 2)` (e.g. q=3 gives 3, while exact 3q/4 is 2.25). Camera/altitude
quantization is a separate error, especially near the eye. Do not apply the
old blanket bound to the total offset.

**29 Nov correction and gate status.** The frozen candidate gate completed
`GATE-FAIL`: all twelve 901-picture CPU/GPU guard sets, all three live GPU
picture checks, 1657 lockstep routines (3,499,369 states, zero mismatches),
and all 845 CTests passed. The scanner flagged 20 regions in air/late windows
and nine at the 14.10 G hit; `input-live` failed because the paused SETUP
cursor blinked between screenshots. The latter host defect was fixed and
committed separately. The frozen executable and source are archived locally;
its passing checks do not validate the subsequent R61 camera corrections.

The current candidate build (SHA256
`876456249085218907FD305D546B1A1EDE1DB7D5D2B4DBEDF708965B8B43EE70`)
captures the forward camera at 1450 in separate live and copy contexts,
ignores camera-MFD 1450 calls identified by view block [4070], and uses the
matrix's existing compact scaling once. The focused HUD-line and rerun tests
pass. In corrected 4K captures, compact air fine centre (141.478,73.202)
is beside game (141,73), and target-camera fine (122.438,79.106) is beside
game (122,79). Default/precise changed pixels in shot-log order are
0/0/1008/1177 for compact air and 0/0/2894/2594 for the camera marker;
the inspected crops keep the geometry on its reference marker. These are
staged drawing checks. Exact per-picture scene-camera alignment, labels,
visible impact geometry, all real visibility/occlusion and flash transitions,
combined switches, cost and a clean current-source gate remain open.
Existing precise effects share the legacy projection helper and still need
their own compact/MFD audit.

The current build's hidden 4:3 air-lock pair (fresh isolated `air43` scratch
folders, same staged unit and four shot clocks) exited 0 with matching final
machine hash `1d35c713a8ce4149`. Both PNGs are 2880×1800; in shot-log order
default/precise changes are 0/0/4386/5284 pixels, bounded to the two marker
regions at x 1016–1187, y 634–773. The inspected crop keeps the red lock
ring present in both modes. This verifies the copy watch's 4:3 path for this
fixture, not all 4:3 marker cases or timing acceptance.

The same build's hidden Stage 2 ground-lock pair (`s2-ground`, wide, staged
target) also exited 0 with matching machine hash `5899ef85a4da1cf9`.
Default/precise changes in shot order are 0/3342/3492/3117 pixels, bounded
to x 1523–1640 and y 657–764. The inspected sheet shows the white square,
lead diamond and red detection ring in both modes at the last three shots;
there is no dropped or duplicate marker. This is presence and locality
evidence; no independent per-picture scene-camera or pace measurement yet.

The corrected candidate's full gate flagged one region at 2.25 G
(`gate.OYeqY0CO/late`, half-size x 192–207, y 208–271). Comparing that
region at the same clock differs by 220 pixels at the flagged picture.
Pairing each menu 3 capture with menu 1 two captures earlier (2,000,000
guest clocks, about 33 ms) gives 21 exact pairs out of 22 and six changed
pixels in the remaining pair. The yellow line's centroid also moves in
the same order and by the same distances after this shift. This flag
primarily measures playback delay. R51's other windows and the live
latency budget still need separate verification.

A fixed-offset comparison helper now lives locally at
`private/partb/flicker/region_delay.py`. It compares the same interior
pictures at each offset and prints the actual clock deltas. As a control
on the earlier frozen build's 6.60 G texture region 0
(x 1792–1919, y 112–143), shifting by 450,000 clocks cuts changed pixels
from 39,968 to 17,219 across 19 pictures, but no pair is pixel exact.
Playback delay explains part of that difference. The remaining pixels
still need classification. This comparison excludes the first four and
last captures so every tested offset uses the same sample.

The earlier 7.60 G region (x 1424–1583, y 688–703) is the cockpit
attitude indicator's blue horizon boundary. In the region sheet, the
white aircraft symbol stays fixed while the boundary drops and returns
in menu 3. Across the same 19 interior captures, the best tested
fixed shift (450,000 clocks) leaves 729 changed pixels versus 1,086
at the same clock. The corrected build reproduces the region byte
for byte across all 24 captures in each menu, with matching clocks.
The source trace leads from VGAME 17B4 to 0FB2:01E6. The instrument
clears its 32×28 local window, then passes four corners to the span
rasterizer. That entry has a U observer, and the interpolator pairs U
records by colour and ordinal and rounds each interpolated corner.
Capture that specific call's U record and the corresponding span fill
on both sides of the transition to distinguish pairing or rounding
from a jump already present in the source corners.

The local diagnostic in interp.c passes MSVC syntax checking. After
the frozen gate finishes and the app is rebuilt, use the single-window
scanner with START=END=7600000000 and set
`EXTRA3=F117_TRACE_SPAN_POLYGONS=7590000000`. Read the menu 3 log for
`[span-quad]` lines, which list the two source clocks, colour, ordinal,
weight and all eight coordinate triples (source/source/output).
The trace covers paired quads only. A missing record calls for
checking the original frame records and span fills separately.

The deferred runner `private/codex-span-after-gate.ps1` is active in
tool session 12614. It waits for GATE-DONE and checks for remaining
game processes before building and running that single window. Its
output goes to `private/codex-span-after-gate.log`.

For the earlier 6.10 G scanner region at x 1264–1279, y 352–367,
a shift of 450,000 clocks reduces changed pixels from 389 to 69 across
the same 19 interior pictures, with 16 exact pairs. The other flagged
region at x 1744–1759, y 176–191 is already exact at all offsets in this
interior sample. Its flagged picture was number 1, outside the sample,
so this check does not classify that event. A separate start-of-window
check finds 5, 25 and 25 differing pixels in the first three menu 3
captures against all six initial menu 1 captures, then an exact match
from picture 3 through picture 5. The wider crop shows a small dark dot
moving steadily right in both menus, offset between them. The 16×16
flag box only sees the brief passage of the displaced dot. This case
calls for tracking the dot across the wider image rather than treating
the fixed block's A-B-A event as disappearance.

The corrected build matches all 24 whole captures per menu at 6.10 G
against the earlier gate. Tracking the first six dot centroids in a
wider crop gives a Stage 2 offset of about 20–21 half-size pixels at
the same clock. Three captures later (450,000 clocks), its centre is
within one half-size pixel on each axis of the first three menu 1
centres. The dot is present in all six pictures in both menus.

At the drawing end of the attitude indicator trace, hires.c retains
the U corners until the matching-colour Q span fill. The fine refill
adds the Q page origin to the corners and checks their footprint
against the source spans. Inspect Q as well if the U corners alone
cannot explain the photographed boundary.

The same trace switch now logs paired Q fills as `[span-fill]`, with
both source clocks, ordinal, mode, source origins and source/output row
ranges. MSVC syntax checking passed; replay verification is pending.

At 8.10 G, the first six menu 1 captures match byte for byte between
the two frozen gates. Menu 3 differs by 403,336 and 263,593 half-size
pixels in the first two captures and by roughly 18,000–20,000 in the
next four. Both menu 3 runs exit successfully with final hash
`0b165de8690b8619`, and the first two captures report the same planned
interval and weights. Those plan records do not identify the scene
pair actually drawn. An isolated replay with `F117_STAGE2_TRACE` can
resolve whether the early difference follows a held or extrapolated
scene, before attributing it to the R61 source changes.

At 7.60 G, a column through the left side of the instrument
(half-size x=1460, rows 680–709) shows the lighter blue area rising
from 12 to 14 pixels in menu 1 at clock 7602162919 and staying at 14
through the end of the sampled span (7603362919). Menu 3 counts for
the seven pictures on the same planned interval 4054–4055 are
12, 14, 12, 12, 14, 12, 14 as the planned weight advances from
0.084 to 0.884. The reversals occur on both sides of the 0.5 skeleton
switch. Compare the trace at those exact clocks to see whether the
polygon corners, span fill, or replay path flips.

The revised gate's 14.10 G hit window flags 18 of 24 pictures for
PATCH (earlier gate: 11). In the top-left 432×464 half-size crop,
both menu 1 runs have identical per-picture red-pixel counts
(R > 130, G and B < 110). The first burst over 20,000 red pixels
spans pictures 2–7. In the revised menu 3 run the first such burst
spans pictures 5–8, then returns intermittently. The earlier menu 3
run first exceeds that count at picture 23. The same window therefore
has substantial run-to-run variation in the fast path, including the
visible red and dark geometry in pictures 6–7. The cross-run count
does not identify a cause. A controlled repeat with scene selection,
projectile presence and palette phase logged is needed.

For that same crop, no fixed shift can account for the full revised
menu 3 sequence: menu 1 spends six pictures above the threshold and
menu 3 spends ten. Of shifts from two captures earlier to eight later,
the best are three and four captures later, each leaving six
disagreements. All four runs ended at clock 14126000000 with the same
guest hash, `9ea65d93660d0bd7`.

R61 air marker alignment now has a horizontal position correction in
the working copy. The air lock selects AIR_TARGET and the detection
ring selects ~DETECTOR. Both originally pass the unit's whole map
coordinates to B5DC, while the air model's BB0D call reads its motion
longs at C172/C176 plus the unit offset. The marker uses those same
horizontal longs when their coarse values and the unit's height agree
with the call. The guard retains the existing projection on a mismatch.
The focused regression case covers both callers, including stale
motion and the read-only contract. Syntax checking passed. Runtime
proof, the model's 16-unit altitude adjustment, dot alignment and
Stage 2's picture camera remain open.

Air marker records also carry the verified air unit index alongside
the compact and front flags. The fractional centre blend compares
that field and holds the selected frame's centre when the selected
unit changes. The focused screen-centre test now covers two distinct
air indices with the same caller and line geometry. Both changed test
sources passed syntax checking. Ground-target identity, slot reuse and
live transition captures remain open.

The two focused test executables passed after compiling the changed
sources with MSVC and linking to the frozen support libraries in
`private/codex-marker-unit-20261129`. This verifies the synthetic
horizontal, stale-data and target-index cases while the gate still
owns the app executable. A replay with intentional fractional
positions and a target switch remains due.

Ground marker records now carry their caller-specific identity as well.
Ground lock, camera, steering and lead cues use GROUND_TARGET. The
ground detection ring uses DETECTOR, and the beacon ring reads the
beacon target in its own stack frame. The synthetic test gives these
three sources distinct indices and passed with the updated rerun and
line tests. The instrument replay is running on the earlier diagnostic
build, so this ground-marker change still needs an app build and a
target-switch capture.

The staged fractional-air replay compared the archived gate executable
with the diagnostic build at four shot clocks. Both ended with guest
hash `b63762f289161b49`. Thirteen matched projection clocks changed
for each of AADF and AD26. At the first matched change both callers move
from (122.448580, 77.908014) to (122.461832, 77.907932).
The shot pairs differ by 0/0/0/576 pixels, with the last difference
bounded to x 1496–1667 and y 634–768. This verifies that the staged
fractional coordinate reaches the normal app's marker projection.
The fixture keeps the same target throughout.

The first ground switch scout seeded two nearby coordinate records
and added the normal N designate input at clocks 3280250000 and
3280790000. It exited cleanly, but all 33 A335 projections still
pointed at (25280,5312,0). This fixture does not verify a switch.
The two coordinate edits alone do not establish that both targets
are eligible for designation in the selected mode.

With the target camera enabled, two closer targets and eligible flags
on slot 1, the same N input switches the selected target in the
menu 1 scout. The A335 trace contains 22 projections of
(25800,15000,0), target key 1, then 11 of (25750,14400,0), target key 2.
The guest ends at 3285000000 with hash `55058b4a14bd0f23`.
The successful fixture is `codex-r61-ground-switch-near-scout-20261129`.
The Stage 2 run uses the same input and captures 26 consecutive
displayed pictures starting at 3280500000. The first PNG scout ended
its captures too early, so the follow-up samples through 3284250000.
On the half-size image, the white lock box's bottom edge moves
directly from x 764–821 at y 402 (3283200000) to x 751–817 at y 400
(3283350000), then stays at the latter location through the end of
the window. The two adjacent crops show one box each. The Stage 2
guest hash matches the menu 1 fixture, `55058b4a14bd0f23`.
This verifies the displayed transition for the staged ground lock.

The first air-switch scouts did not verify a transition. N left the
air lock on unit 0. B marks the air target for reselection in the
original dispatcher. The B scout emitted 25 AADF projections, all
for unit 0, including after the key. A read-only dump at 3280350000
shows both staged position records and their eligibility words still
present. The next fixture explicitly bounds the active table to two
units to test whether the second slot was outside the original scan.
The readback confirmed a count of two at 3281550000, but all 25
projected locks still name unit 0. The table bound is therefore
insufficient to make this fixture switch targets.

The Stage 2 scene-camera candidate passes both stationary-point unit
cases. A translated identity camera reprojects a borrowed record
without changing the published source. A rolled camera updates an
owned interpolated record in place, without growing its value pool.
These cover projection and ownership. The integrated Stage 2 camera
replay and same-build control both completed at 3285000000 with hash
`55058b4a14bd0f23`. Their four shot pairs differ by
4328/5358/6270/6270 pixels, all within marker regions. The scene
projection moves the target centre about 1.6 game pixels left and
0.35 up in this fixture. The inspected sheet shows the target box
and detection ring shifted while the steering diamond retains its
old path. This visible separation needs resolution before acceptance.
The staged target is not tied to a visible scene object, so this does
not independently prove its anchor. The marker-scene logs include
world point and depth for comparison with a known model placement.

The broader fractional-span scan's completed 7.10 G window has zero
A-B-A regions, with 5,119 menu 1 and 3,695 menu 3 events, the same
counts as the earlier gate. All 24 menu 1 captures match the earlier
run byte for byte. Fifteen menu 3 captures match. The remaining nine
show that event totals alone can miss picture differences.

The broader run's 24 menu 3 captures at 7.60 G also match the
short fractional-span run pixel for pixel in the instrument region.
Compared with the archived menu 1 captures at the same clocks,
the broader run has one separate 13-event flag at half-size
x 16–31, y 720–735. Its 16-pixel dark dot moves two pixels left
and one pixel down per capture in both menus. The first two
menu 1 centroids exactly match menu 3 three captures later.
The new menu 1 run has not reached this window, so the full
scanner comparison remains pending. The current menu 1 run later
completed the 7.60 G window. All 24 of its captures match the archived
reference byte for byte, confirming the comparison for that window.

At 8.10 G the broader run's 24 menu 3 captures give 46 A-B-A
regions against the archived menu 1 source, with no PATCH flags
when using the scanner's playback lag allowance. The worst regions
include a diagonal shoreline and small lights above the cockpit.
The strongest box (half-size x 960–1055, y 336–415) has 850
raw events versus 466 in the earlier menu 3 run. Both builds
show an opening spike in picture 1, and the candidate has more
events in later pictures too. The crop cannot distinguish a change
caused by the fractional spans from Stage 2 scene timing. Verify
actual scene selection and compare controlled on/off repeats.

The two broader replay processes completed with 120 captures each,
identical capture clock lists and matching final guest hash
`0b165de8690b8619` at 8103900000. The scanner's final report is
separate from this capture and machine verification. It confirms 2,
2, 0, 1 and 46 A-B-A regions at 6.10, 6.60, 7.10, 7.60 and
8.10 G, respectively, plus the eight reported texture regions at
6.60 G. The summary's count of 21 is capped by the number of regions
the scanner prints per window. No PATCH flag was reported.

The 7.60 G instrument trace completed and reproduced all 1,083
scanner events in the flagged region. At the reversals, both
instrument fills keep origin 45065 and rows 0–28 on both sides
of the pair. The dark-blue quad stays paired to the same two
source calls, at 7599457891 and 7600581895, but its rounded
endpoints advance in discrete steps. One edge spans from about
x −22,564 to +22,596 to fill the 32-pixel instrument window.
The current experiment retains each vertex's fractional interpolation
residual for the fine rasterizer, with the original rounded U and Q
footprint checks preserved. Build and three focused CTests pass.
The isolated comparison with `F117_SPAN_FINE_INTERP=1` completed
in `flicker/airair/run.x4dECx6G`. Across the same 24 capture clocks
the flagged region fell from 1,083 events to zero and the window
reported zero regions. In pictures 13–19 the same column now counts
12, 12, 12, 13, 13, 13, 14 light-blue pixels. Both menus ended at
7603900000 with guest hash `d3fe37f6f43ce8ed`. The switch remains
opt-in pending broader span checks and visual review.
The local review clip `private/codex-attitude-fractional-review.gif`
shows all 24 matching clocks side by side at four pictures per second.

The scene-anchor diagnostic exposed a source-camera discrepancy in the
first R63 candidate. For native model 9 at scene world (829312,962432,0),
the actual Stage 2 terrain blend put its origin about (0.120,-0.089)
game pixel from the candidate's direct target-camera projection. The
source vertices use the guest's true camera, while the terrain blend
undoes the fitted source camera before applying the fitted target camera.
The revised opt-in marker projection now follows that same source camera,
inverse and view translation. A probe placed at the model's native origin
and blended as terrain compared 170 samples (including marker frames) in
`codex-r63-model9-anchor-serial-20261129`: maximum absolute differences
were 0.000002106 and 0.000001969 game pixel. This is a staged stationary
origin, not evidence for all faces, clipping, compact mode or moving
objects. The replay's guest hash `e70646074d1e61d0` matches the same
staged fixture without the probe. The probe adds a diagnostic dot and
serial scenery collection was used to retain it through the sequence.

Compact mode (`[294B] != 0`) doubles column 2 of `DS:7B28` in
`vgame_model_matrix` and moves the viewport origin to `(159, 60)`.
`s2_cam_at` previously hardcoded `o->s[2] = 1.0`; it now reads the
actual z-column norm when it departs from unity (keeping normal mode
bit-identical) and passes `marker_view->compact` so `interp_project_markers`
skips the one-frame transition while Stage 2's cached scene still holds
the prior mode. `interp_inbetween_ex` also linearly interpolates the
stored world coordinates (`INTERP_MARKER_WORLD`) for matching target
keys so moving air markers (`AADF`, `AD26`) and bomb impact (`ADDF`)
project through the same scene camera without interpolating across a
target-ID change. In `r63-model9-compact-v2-20261129` (170 samples,
guest hash `c01eff1f6dd658f9`), the compact model-9 probe matches the
scene projection within 0.000002067 and 0.000001969 game pixel, and all
66 compact `[marker-scene]` records (`A335`, `A4ED`, `AE8D`) align with no transition jump. Focused unit tests (`test_present_lines`,
`test_rerun`, `test_remaster_live`) pass.

Controlled 8.10 G fractional-span replay (`codex_span_810_control.sh`,
`D:/F117A-Scratch-Files/flicker/span810.6hH6eftP`, frozen
`private/exe_codex_span_broad/f117a.exe`, `airair_type7`, 24 matching capture
clocks 8100012931–8103462931, both arms exit 0 with identical guest hash
`0b165de8690b8619`): both `off` and `on` (`F117_SPAN_FINE_INTERP=1`) stayed in
Stage 2 `held use_t 1.000 ok 1 have_scenes 0` across all 27 `[s2-trace]` lines
at 8.10 G. Comparing the center 1920×900 region across all 24 frames shows
nearly identical A-B-A counts: `off` 10,643 total / 1,406 in the flagged box
(x 960–1055, y 336–415; picture-1 spike 150) vs `on` 10,718 total / 1,483 in
the flagged box (picture-1 spike 151); frame-to-frame differences between `off`
and `on` are ~3,150–3,390 px, almost entirely in HUD/instrument spans
(`y < 516`). This confirms the 8.10 G A-B-A regions are Stage 2 scene-timing
behavior already present with `F117_SPAN_FINE_INTERP` off, not a regression
from fractional span interpolation.

R62 per-vertex exactness check (`F117_FAR_EXACT_LOG=4`, `F117_FAR_PAR=0`,
`D:/F117A-Scratch-Files/r62-exact-20261129-clean`, `session-20261110-125342`
12.50–13.64 G, exit 0) recovered each primitive vertex's local offset via
`int_m^-1` and measured the combined error of integer origin placement and the
`>> 15` `7B4C` matrix refresh in exact perspective screen pixels (`[far-exact-final]`
at exit): ring 1 — 3,346,354 objects (mean 0.00002, 0.00002 px, max 0.05957),
253,781,918 vertices (mean 0.00001, 0.00001 px, max 0.05586); ring 2 —
1,806,848 objects (mean 0.00001, 0.00000 px, max 0.01638), 12,741,218 vertices
(mean 0.00006, 0.00006 px, max 0.01647); ring 3 — 352,940 objects (mean
0.00000, 0.00000 px, max 0.00001), 1,351,260 vertices (mean 0.00017, 0.00018 px,
max 0.00344). Across 5,506,142 objects and 267,874,396 vertices, both origins
and vertex transforms stay under 0.06 game px.

### R70 cockpit map warning strokes

The 5 December replay of `session-20261203-131708` traced VGAME `8719h`
through `87C1h` and the boxed-line routine `114A:0070h`. The work-page copy
shows the previous step's warning. Each new joined segment is clipped and
drawn on both pages. The display therefore shows two successive warning
sizes while the warning grows, and can show one outline at either end of
the effect. The earlier single-ring fix dropped the live pass and drew
analytic arcs from the work-page geometry.

The revised feed keeps each pass and its native clipped endpoints.
Corresponding segments match by caller and angle within the same warning.
Each pass walks its own pair of native line rasters and moves their cells
at the same interpolation fraction. At an endpoint the raster is exact.
The focused `presentation_map_marker` test compares the fine warning
pixels against coarse library line replay and exercises doubled outlines,
an omitted segment, the triangle, and fractional contact movement.

Hidden fixed-cadence Maximum captures cover 25 yellow and 33 red pictures
at one million guest-clock intervals. At 7,552,000,001 the yellow left edge
continues across the sea. The red comparisons at 13,192,000,001 and
13,208,000,001 recover the split outline. These are same-clock captures.
At 13,212,000,001 Original has already reached the ending single outline
while Remastered still shows the growing pair on its delayed render
timeline. The red clip includes the transition to the single outline.
The coarse replay matched all 1,109 yellow-run and 2,523 red-run logic
frames. The pictures and clips are in Desktop/ONShots as
`20261205-r70-{yellow,red}-two-pass-comparison.png` and
`20261205-r70-{yellow,red}-slow-motion.gif`.

The first gate replay changed 184 of 901 pictures per stream, from
4,242,016,397 through 4,625,016,397. The twelve CPU/GPU streams reduced to
two distinct before/after hash sequences. Replayed both on the archived
and candidate builds and reproduced every changed checksum. Each sequence
changed 19,029 pixels total, all within the cockpit map and with a red
warning colour on one side of every difference. The pinned picture at
3,900,016,397 retained `1ac75450abab3eab`. Backed up the original guards and
updated only the 184 proved rows per baseline file. The capture and backup
are in `D:/F117A-Scratch-Files/r70-guard-proof-20261205`. The first run
also finished both statehash distances, the live CPU/GPU comparisons and
lockstep before it was stopped to run the gate with the proved checksums.

All eight rerun comparisons remained exact at scales 4 and 9 across
`airair_type7`, `camera_gradients`, `display_tour` and `hud_layout_toggle`.
The runner hash was unchanged. The report is in
`D:/F117A-Scratch-Files/r70-rerun-20261205/verdict.json`.

The isolated gate reproduced all 901 checksums in each of its twelve
guard streams with the proved baselines. Statehash matched the interpreter
at Near and Maximum (`dd47aec12ff0547b`), all 3,481 live pictures at each
distance matched CPU versus GPU, and both 4K-width shots matched exactly.
Lockstep compared 5,615,865 states across 2,600 routines with zero
mismatches. The 862 remaining CTests passed after the all-target build.
Host acceptance passed all 12 checks and validated the evidence. The run
ended with `GATE-PASS` at 14:35 in `private/step6/gate_20261205_r70_verified.txt`.
A3 was not repeated for this map change.
The Desktop/ONTests refresh verified all 33 runtime files. Its executable
SHA-256 is `0af8f92c5014c1dcc7981b5a3007e8b0efa1ab1df5c09149da3e187039d06b36`.


#### 7 December 2026 follow-up: smooth warning strokes (`R70`) & own-level wide-margin `far_cull` (`R90`)

During the 7 December 4K PresentMon verification, the owner flagged pixelated cockpit map radar pulses (while requesting dot pulses remain dots) and a bottom-left mountain disappearing in `airair_type7` just before `5,635,212,755`:

1. **`R70` smooth map warning strokes (`src/present/hud_overlay.c`, `tests/test_map_marker.c`):** `draw_map_arc` now renders joined warning segments (`0x87BD`) with `thick_line` in fine output coordinates (plus `MAP_ARC_BLEND` endpoint interpolation) instead of `map_arc_cells` staircase rectangles, while preserving unjoined pulses (`0x8746`, `join == 0`) and equal-endpoint segments as individual `fill_rect` dots (`smooth_arc_and_dot_pulses` in `test_map_marker.c`). Before/after checks on `session-20261203-131708` (`7,552M` yellow, `13,192M`/`13,208M` red) and `session-20261110-125342` (`5,534M-5,592M` `long2` yellow growth sequence) show smooth vector arcs, preserved dot pulses, and `0` CPU-vs-GPU differing pixels inside the MAP window (`Desktop/ONShots/20261207-map-warning-arcs-before-after.png`). Pixel proof across all `127` changed guard frames (`4,375,016,397..4,699,016,397`, rows `476..800`) confirmed `4,013` differing pixels in both `near` and `far` (`D:/F117A-Scratch-Files/r70-smooth-arcs-proof-20261207/proof.json`), `0` outside the MAP window (`[382, 613) x [330, 510)`), and `0` non-warning pixels; backups were saved and only those 127 rows were updated in `baseline` and `baseline-farair`.
2. **`R90` own-level wide-margin `far_cull` (`src/present/rerun.c`):** `far_scenery` clamps both allowance tables to `32600 - far_plane` (`2600`), while `far_cull` only widened `across` and `up` when `shift > 0`, culling own-level (`shift == 0`) far mountains in the wide bottom-left margin during banks (`airair_type7` `5,580M-5,630M`). Removing `shift > 0 &&` from both wide-cone checks restored the exact `3,509` bottom-left pixels at `5,610M` (`0` differing pixels vs `F117_CULL_SKIP=3`, `Desktop/ONShots/20261207-bottom-left-mountain-before-after.png`).
3. **Gate & runtime refresh (`3FB2D7B765BB3C055FEA39829E5173C800D59091A2FDA64552A563B7FA8C14CD`):** `private/step6/gate.sh gate_20261207_mtn_map_arcs` passed statehash (`dd47aec12ff0547b`), live GPU-vs-CPU (`0` diff in `3,481x3`), `4608x1800` shots (`0` diff), 12/12 host acceptance, `func_lockstep` (`2,600` routines, `5,615,865` states, `0` mismatching), `805/805` + `57/57` CTests, and all 12/12 guard streams across all 901 rows (verified byte-identical after normalizing the 6 updated baseline files to Unix LF). Both `Desktop\ONTests\` (`30` updated runtime files) and `r39-presentmon-20261206\frozen\` (`35`-entry `sha256.json`, `verify_frozen(): OK`) were refreshed and verified.

### R102 projected HUD centres, 12 December

B5DC starts at (160,52) or (160,60) in compact mode. The saved camera and alternate scene camera both added 0.5 to each continuous coordinate. Drawlist N records subtract the coarse centre from that fine centre, translate the four raw endpoint coordinates, then multiply by scale. The stroke rasterizer already samples at pixel centres. The additional displacement reached the image unchanged. Removed it from both projections while retaining the legacy effects wrapper, original replay, fixed panel strokes, map art, labels and aircraft-dot path. Tests exercise the ten recognised call sites, compact mode, moving and stationary points, camera rotation and transfer to the GPU stroke sink at scales 4 and 9.

Korea sess2 in D:/F117A-Scratch-Files/r102-{pre,post}1212-{wide,compact,stage,original}, fixed cadence, samples at 3279 through 3282 M. All 33 wide and 33 compact points and the alternate path's 5 captured and 36 reprojected points moved exactly half a game pixel up and left. The compact fixture selected zoom on the isolated replay at 3277050000. Only the marker region differed (last sample 883, 64 and 184 pixels respectively). Original matched all four samples. Hashes at 3285 M matched before and after, 3f4d75873b5e86cf for normal and 2d3eb7a5cec51671 for compact. Desktop/ONShots/20261212-R102-HUD-alignment.html embeds the comparisons.

The 12 Dec rerun presentation check at scale 1 passed all 63 routes against the interpreter baselines with 260,610 frames, 260,524 pairs and zero drops. See D:/F117A-Scratch-Files/r102hud-routes1212/verdict.json.
