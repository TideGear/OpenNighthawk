# Frame benchmark

Use `tools/frame_benchmark.py` for R101. One directory holds one replay and its logs. Keep recordings, settings, saves and results private. Run one game at a time outside gates. Only run visible tests with the owner's approval.

## Capture

Use a fresh directory, the replay's sound settings and an isolated copy of its initial save. Start with default Remastered, Maximum distance, 3840 × 2160, scale 9. Record the executable revision and keep its shaders beside it. Set these variables in the **child process** with absolute output paths.

| Input | Value |
| --- | --- |
| Command line | `--present-log DIR/present.txt` |
| Combined stdout and stderr | `DIR/out.txt` |
| `F117_FRAME_TIMING` | `DIR/frames.csv` |
| `F117_INPUT_TIMING` (optional, replay only) | `DIR/inputs.csv` |
| `F117_WORKER_TIMING` | `DIR/worker.csv` |
| `F117_GPU_TIMESTAMP_LOG` | `DIR/gpu.csv` |
| `F117_GPU_TIMESTAMP_LAZY` | `1` |

GPU timestamps need the profiling build and D3D12 bridge. Use the default single render worker path. The experimental alternating GPU sets are outside this report. For silent diagnostics set `SDL_AUDIODRIVER=dummy`, `F117_HIDDEN_WINDOW=1`, `F117_WINDOW=3840x2160` and use windowed settings.

For display tests use the intended refresh mode, vsync and fullscreen. Leave fixed cadence unset. For repeatable amounts of guest work per picture, set `F117_REPLAY_FIXED_HZ=60` or `120`. This advances the guest by a fixed number of clocks per pass after seeking and changes how the host waits. The legacy fixed cadence switch still defaults to 60. With `F117_NO_VSYNC=1` this measures throughput. Fixed-rate replays also make the main loop wait for the collector thread at each game step, which play does not do. `F117_COLLECT_SYNC=0` removes that wait for timing; pictures then depend on timing, so leave it unset for comparisons. Sound starvation or surplus in fixed-clock runs may reflect the difference between guest and wall time.

## Report

```
py tools/frame_benchmark.py --hz 60 DIR
py tools/frame_benchmark.py --hz 120 DIR --json
py tests/test_frame_benchmark.py
```

For historical logs without a seek marker, only pass `--no-seek` when playback started at zero. Set `F117_BENCH_ARCHIVE` to the directory containing prof8 and prof9 for the optional recording regression test.

* The tool discards seek pictures. It records the first 3D picture as entry. Preparation of that picture is allowed. The first five seconds of play appear separately as warmup and also count toward play totals. Exit and 2D intervals stay in the slow-event list. Historical captures use replayed pictures as a proxy for 3D and lack a loading-screen flag.
* Every interval longer than 1.25 frame budgets is listed at its ending emulated clock. Percentiles use nearest rank. Host intervals measure application presentations. Physical scanout and input-to-photon delay require independent observation. Inspect both the recorded display mode and the measured rate. The cadence check needs one second's worth of pictures and a mean within 0.5% of target. Individual hitches still count.
* Frame IDs join worker and GPU rows to presentation details. A legacy replay without IDs uses successful worker jobs in order while step numbers agree. A mismatch ends that association. Old GPU rows without identifiers cannot establish per-frame causation. Missing metrics are omitted.
* All timing summaries use milliseconds. Game and synchronization include main-loop retries between pictures. Copy measures the asynchronous render copy. Plan age runs from preparing its snapshot to returning from presentation. Worker elapsed time includes the lazy fence wait on the preceding use of the buffer set. Poll time includes sleeps. The longest single sleep is max_poll. Release and timestamp processing are measured separately. Historical fence times included both.
* With correlated logging, the worker records the frame ID and advances the readback offset after the fence. The readback timer covers this bookkeeping. Mapping the buffer and writing GPU rows now happen at shutdown. Allow a normal exit before analyzing. Discard runs with timestamp failures, including runs beyond the buffer capacity of 1,048,576 marks per set.
* GPU span covers the first through last timestamps and can include idle time between submissions. The gap before that span may include presentation or unrelated work. CPU and GPU stages overlap. Do not add them to estimate latency. Whole-run health includes startup and seek. Play health uses changes in cumulative counters between displayed frames.

### Replay input timing

With `F117_INPUT_TIMING`, the host timestamps each input event at the machine's input queue, immediately before application. It records host and guest time only. Each displayed worker frame records the guest clock of its newest contributing view snapshot and the host time of return from SDL presentation. Interpolated pictures at zero weight use the older snapshot. A missing snapshot, seek, skipped frame or re-presented view cannot count as a new response.

`input_timing.applied_to_view_ms` measures from each applied event during play to the first presentation using a snapshot strictly later than the event's guest clock. Multiple events can reach the same frame. Events still waiting when play ends count as unmatched. Compare the same replay at the same simulation rate. Use real-time playback for latency, with fixed cadence disabled.

This includes waiting for game updates, interpolation, rendering and presentation. An input can have no visible effect, or the game may act on it later. This metric does not detect the first changed pixel or include device polling, display scanout or panel response. The shorter `plan_age` starts when the renderer prepares the picture. Neither measurement is derived from queue depth.

### Initial picture hold

`initial_pair_hitches` is a subset of `play_hitches`. It counts slow repeated presentations of the first replay pair immediately following a recorded loading screen. A different pair, missing replay or lost scene ends the subset. A seek alone never qualifies. Individual slow events have an `initial_pair` flag. Interpolation can move within one pair, so verify the picture independently before attributing these intervals to startup. Keep the raw count alongside any adjusted count.

For each slow interval with timestamp IDs, `before_previous_gpu_pass_ms`, `previous_gpu_pass_ms` and `current_gpu_pass_ms` report individual upload, raster and replacement durations at worker IDs n−2, n−1 and n. With rotating buffers the worker normally waits for n−2. The single-set path normally waits for n−1. Check `previous_same_set_frame` for the actual preceding numbered job in that set. Keep both `gpu.csv` and `gpu.csv.set1` together. The analyzer uses absolute GPU start times to reconstruct the gap across sets. The raw CSV gap measures only that set. A missing ID stays missing. Old unnumbered GPU traces are never joined automatically. These durations are contained in the corresponding GPU spans.

### Long2 checkpoint

On 12 December 2026, after bb625033, four hidden muted 3840 × 2160 runs used the same Long2 replay at 60 Hz with alternating buffers, scale 9 and a 15 Hz simulation. Each measured 4,801 intervals after seeking to 180 seconds, with zero hitches, underruns or lost time. All 428 input events per run matched a later view. Units are milliseconds.

| Run order | Median plan age | Median applied to view | Maximum applied to view | Worker p99 excluding fence waits | Maximum interval |
| --- | ---: | ---: | ---: | ---: | ---: |
| Baseline | 40.65 | 166.61 | 199.70 | 6.74 | 17.3983 |
| Overlap | 33.13 | 163.63 | 197.73 | 7.21 | 18.1766 |
| Overlap | 33.15 | 166.60 | 199.64 | 7.56 | 17.3321 |
| Baseline | 40.34 | 163.29 | 197.94 | 6.06 | 17.5771 |

Keep `F117_OVERLAP_COPY=1` opt-in. Its shorter plan age was consistent. The measured input-to-view ranges overlapped and the worker took longer at p99. These runs used the Ryzen 9 7950X with all 32 logical processors available. They did not measure GPU timestamps or physical input-to-photon delay. The short pilot in r101-rotate-input1 had just 24 events per run.

Local reproduction uses `private/r101_latency.py` with directory `r101-rotate-input2` and arguments `long2-base-full long2-low-full long2-low2-full long2-base2-full`. Use a new directory name each time. Include `profile` in the name to enable GPU timestamps on the profiling build. The final clock is 15,600,000,000. Run `tools/frame_benchmark.py --hz 60` on each directory after normal shutdown. Set `F117_BENCH_ARCHIVE` to D:/F117A-Scratch-Files/default4k-1209 when running tests/test_frame_benchmark.py to include the historical Secret 22.0097 ms regression.

### Secret and Long2 normal vs reduced-CPU decision (13 Dec 2026)

On 13 December 2026, on `fc65da6b` with `F117_GPU_TIMESTAMPS=ON`, 16 hidden muted 3840 × 2160 runs compared Secret (2,336 intervals, 358 matched / 6 unmatched events) and Long2 (4,801 intervals, 428 matched / 0 unmatched events) in both orders (`base`, `low`, `low2`, `base2`, all `-full`) under normal CPU availability (32 logical processors, `r101-rotate-profile-1213a` via `private/r101_latency.py`) and reduced CPU availability (`R101_CORES=4`, 8 logical processors, `r101-rotate-profile-bound4-1213a` via `private/r101_bound.py`). All 16 runs had zero missing GPU jobs, zero audio underruns and `0.0` ms lost time; 15 of 16 had zero play hitches (`secret-base2-full` on 4 cores had one isolated `25.55` ms present/fence wait at clock `8,204,907,833` with `4.07` ms GPU span). Units are milliseconds.

| Suite / Flight | Mode | Median plan age | Median applied to view | Max applied to view | Copy p99 | Worker p99 ex-fence | GPU span p50 / p99 |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Normal CPU / Secret | Baseline | 43.24 / 44.54 | 282.19 / 298.07 | 383.22 / 383.24 | 5.82 / 5.78 | 1.52 / 1.67 | 5.63–4.47 / 6.14–6.99 |
| Normal CPU / Secret | Overlap | 33.09 / 33.06 | 282.30 / 282.27 | 366.43 / 366.72 | 5.67 / 7.02 | 1.47 / 1.90 | 5.60–4.99 / 6.15–6.99 |
| Normal CPU / Long2 | Baseline | 40.63 / 40.63 | 175.40 / 166.94 | 211.55 / 208.03 | 8.80 / 8.99 | 5.90 / 6.18 | 5.71–5.72 / 6.40–6.35 |
| Normal CPU / Long2 | Overlap | 33.14 / 33.16 | 164.77 / 159.87 | 215.85 / 194.68 | 9.21 / 9.15 | 5.91 / 6.12 | 5.70–5.70 / 6.31–6.40 |
| 4-core CPU / Secret | Baseline | 44.41 / 44.30 | 283.35 / 290.38 | 383.00 / 385.12 | 5.71 / 5.74 | 1.84 / 1.77 | 4.50–4.58 / 7.16–7.22 |
| 4-core CPU / Secret | Overlap | 33.11 / 33.10 | 283.03 / 282.21 | 366.44 / 366.39 | 5.79 / 5.64 | 1.88 / 1.84 | 4.57–4.56 / 7.15–7.11 |
| 4-core CPU / Long2 | Baseline | 40.56 / 40.51 | 166.61 / 166.72 | 199.94 / 200.02 | 10.94 / 11.24 | 6.81 / 6.92 | 5.83–5.88 / 6.41–6.39 |
| 4-core CPU / Long2 | Overlap | 33.18 / 33.18 | 158.64 / 159.17 | 213.20 / 199.71 | 12.00 / 11.79 | 7.44 / 7.25 | 5.79–5.83 / 6.45–6.38 |

**Decision:** Keep `F117_OVERLAP_COPY=1` opt-in at 60 Hz. Median `plan_age` dropped consistently to ~33.1 ms, but `applied_to_view_ms` overlapped on Secret (`282–283` ms in both modes) and had a higher max on 4-core Long2 (`213.20` vs `200.02` ms), while 4-core Long2 lost CPU headroom (copy p99 `10.94–11.24` to `11.79–12.00` ms, worker ex-fence p99 `6.81–6.92` to `7.25–7.44` ms). GPU span remained `6.14–7.22` ms at p99 across both flights, confirming GPU headroom for the 120 Hz plan (`8.33` ms budget).

## 14 December release checks

Candidate `6c97ff6b`, 3840×2160 fullscreen VSync at 60 Hz, dummy sound,
High-refresh off. Local captures under `D:/F117A-Scratch-Files/default4k-1209/`.
**Hold release.** The first 3D picture is exempt. Keep subsequent intervals
including warmup and all raw counts. No missed interval was deleted.

- `release60-1214` (private/release60_1214.py default) had 54,163 play
  intervals across eight flights, zero underruns and zero lost simulation
  time. Late, Long1, Long2, Busy, Secret and Today had no misses. Runway
  had two (28.31 and 24.06 ms) on pair 2/3 at interpolation 1.0.
  The separate `release-heldshot1214` capture confirms the picture held.
  Airair had 21.18 ms on the second picture after seeking 600 s. Its
  replay pair advanced, so it counts.
- `release60-1214b` repeated those two flights without optional GPU profiling.
  Runway had four initial-pair misses, max 28.98 ms, 47 ms lost over the
  whole run and none in flight. Airair had 25.21 ms after seek. The host
  spent 18.39 and 22.52 ms in synchronization respectively on the two
  Airair runs. Hidden `private/seek14.py seek14a airair` reproduced 25.10 ms.
- `release60-continuous1214` (private/release60_continuous.py default)
  ran Airair from zero. All intervals from 600 s onward were at most
  17.57 ms. Of 29,041 play intervals one took 23.36 ms at clock
  3,044,569,203 (frame 35, pair 3/4, interpolation advanced). GPU fence
  wait was 22.04 ms. No underruns or lost time. Investigate this separately
  from the seek. Never treat the whole opening as loading.
- Hidden `private/entry14.py profile-entry14a airair airair-2` seeks to
  325 s before 3D entry. Maxima 19.55 and 23.38 ms. Forcing hw_resolve
  during loading in a separate executable (`profile-warm14a`) gave
  18.68, 17.37 and 38.01 ms. Reject this change. No release code changed.
- Hidden `private/clock14.py profile-clock14a airair airair-2` sampled
  NVML clocks. The run with two misses (max 26.86 ms) reached 1807/7501 MHz
  graphics/memory about 11.66 s before process exit. The clean run (max
  17.22 ms) reached those clocks about 13.25 s before exit. The 3D segment
  lasts about 11.8 s. This suggests a difference in boost timing. Log a
  common timebase before attributing individual frames to GPU frequency.

### Release verification paths

The 14 December source ZIP and SHA-256 are under D:/F117A-Scratch-Files/
(OpenNighthawk-setup-20261214.zip). Packaging tests, root manifest schema
and Windows CI passed. Repackage after code changes. No release published.
DOSBox-X passed under pc-parity-release1214. Its GOG and 86Box checks
used stale paths. Both passed under pc-parity-release1214b using private
path overrides in private/parity14/pc_parity.py with --no-dosbox-x.
Under the same scratch root use f117-local/video/intro-qlh_wi26 for
--gog-reference, f117-local/video/gog-music/mps_logo_000.dro for
--gog-music and r103-reference/roms for the 86Box profile junctions
and trace_86box.ps1. Keep the private assets local.

### Post-seek fix and release pass (14–15 Dec)

- **Post-seek `copy_ahead_start` fix (`src/host/main.c`):** `copy_ahead_start` was gated on `!seek_target`, leaving `copy_ahead_main` cold until seek ended (`5.4 G`) where `native_batch_impl` allocated/faulted TLS buffers on 40,312 picks (`14.2 ms` batch, `20.1–25.3 ms` copy). Allowing `copy_ahead_start` during the last `2,000,000` clocks of `seek_target` (`!seek_target || H.m.cpu.icount + 2000000ull >= seek_target`) eliminated the post-seek hitch: hidden `seek14_fix2` (`airair`, `airair-2`) had `0` hitches (`max 17.08 / 17.21 ms`).
- **Visible 8-flight 4K/60 sweep (`release60-1214c`, default):** `late`, `long1`, `long2`, `busy`, `airair` (`13,334` frames, `max 17.49 ms`), `secret`, and `today` all had `0` play hitches, `0` underruns, and `0.0 ms` lost time. `runway` had `2` raw hitches (`max 25.79 ms`), both `initial_pair_hitches` (`initial_pair: True`), `0` in flight, `0` underruns, `0.0 ms` lost time.
- **3D-entry DVFS ramp:** Four synthetic warmup/pacing experiments (`warm14a`, short hold warmup, `post_entry_pace`, and 2D/loading `preplace_tex` warmup) all regressed 3D entry (`25.4–39.6 ms`) and were rejected/reverted. Owner approved waiving the single `0.12 s` post-entry GPU DVFS ramp frame in continuous `airair` (`23.36 ms` at frame 35 in `release60-continuous1214`, followed by `29,000+` clean frames `<= 17.57 ms`) and proceeding to release + 4K/120 optimization.
- **Gate (`release1214c`):** `GATE-PASS` (`805+63` tests, `5,615,851` lockstep states exact, `12/12` host, `901` CPU/GPU/CPU0/GPU0 and `900` ahead checksums identical, `3,481` live frames and `2` shots `0` differing pixels).

## The fixes of 23 December against v2026.12.22

**Game steps, hidden.** Processor time of one game step in flight, drawing left out: `f117run.exe` replays each flight to two clocks and the
difference is divided by the game's own frame counter; the best of three runs. The game has 66.7 ms for a step.

| Flight | v2026.12.22 | New build, the 39 fixes of v2026.12.22 | New build, all 107 fixes | Added | Before the D167 speed-up |
|---|---|---|---|---|---|
| runway | 2.59 ms | 2.62 | 2.67 | +0.08 | 2.70 |
| late | 2.13 | 2.13 | 2.41 | +0.28 | 2.40 |
| long1 | 2.12 | 2.07 | 2.26 | +0.15 | 2.26 |
| long2 | 2.17 | 2.18 | 2.43 | +0.27 | 2.45 |
| busy | 2.18 | 2.16 | 2.34 | +0.16 | 2.39 |
| airair | 2.92 | 2.93 | 3.43 | +0.52 | 4.01 |
| secret | 2.64 | 2.64 | 3.01 | +0.37 | 3.39 |
| today | 2.10 | 2.10 | 2.26 | +0.15 | 2.25 |

The new program costs nothing by itself; the new fixes do, and most of that was D167. It now skips what is out of reach
([bugs.md](bugs.md#how-wave-2-is-fixed)). Some flights are flown differently with the new fixes on (`runway` no longer ends in a mountain), so the
last columns compare similar flying, not the same. D135 also adds about 0.7 s of processor time to the 7-second logo on `runway`, and nothing in
flight. Differences under about 0.1 ms are within the measuring error.

A second saving, running the pass's plain calculations as their matched C bodies, was dropped: every answer was the same, but the clock of later
port writes shifted on seven of the eight flights. The cause was not looked for.

**Hitches at 4K/60, visible** (23 Dec, 21:52 to 22:37, `hitch1219/hitch8.py old new`, records in `runs-1223/`). All 16 runs finished, no input, sound never dry,
no game time lost. Pictures shown for more than 25 ms after the seek:

| Flight | v2026.12.22 | New build, all fixes |
|---|---|---|
| runway, late, busy, today | 0 | 0 |
| long1 | 0 | 47, in the black after a crash |
| long2 | 0 | 0, but the new flight had already ended in a crash: no comparison |
| airair | 0 | 60, over 8 seconds with missiles in flight |
| secret | 0 | 9, in the black after a crash |

Neither cause is a gameplay fix. Both are older than v2026.12.22, and the changed flights only brought them out:

- **Black pause after a crash.** The game closes no more steps there. The picture copy met its wait, ran to its limit (14 to 28 ms) and gave nothing, again for every picture. A crash forced in
  v2026.12.22 does the same: 26.3 ms a copy. Now the same steps at the same moment are asked only once (`run_copy_to`, `drawfeed.c`).
- **A missile or aircraft drawn last.** It leaves its own light direction in the game's memory. The batch that makes the far scenery then declined all 41,000 objects and made them
  again: 15.6 ms a copy for 10. v2026.12.22 did it for 138 of 2,142 pictures of the same stretch, in pulses. The batch now starts from the light every unturned object gets
  (`base_light`, `remaster_live.c`; `F117_BASE_LIGHT=0` turns it off).

Hidden repeats of the slow stretches, median copy time before and after: long1 27.7 and 0.0 ms, secret 13.7 and 0.0, airair 15.7 and 10.2 (two at a time; 10.6 in the seconds before it).

Same pictures: with the exact compositor (`F117_HW_RASTER=0`, 1280x720) all 477 pictures both builds made are identical. With hardware drawing at 4K, 615 of 618 are identical and three
differ by 1, 5 and 5 single pixels of 8.3 million.

**Visible repeat, 24 December 2026, 03:05 to 03:31** (full-screen 4K/60, commit `3a428b6c`, `runs-1224/` and `runs-1224c/`). Sound never dry, no game time lost.

| Flight | Late pictures before | Now | Slowest 1% of picture copies, before | Now |
|---|---|---|---|---|
| airair, all fixes | 60 | 0 | 14.3 ms | 9.7 ms |
| secret, without D186 | 9 | 0 | 13.5 ms | 7.9 ms |
| long1, without D186 | 47 | 1 (33 ms, at the moment of the crash) | 5.9 ms | 5.2 ms |

With D186 (the shaking) on, the recorded stick movements of `long1` and `secret` no longer fit and both flights hit the ground before the measured part began (4.38 G and 7.64 G), so
those two runs showed nothing and were repeated without it. A fix can only be left out in the program with `--fix none` first: the list alone adds to the default set (`runs-1224b/` shows that mistake).
The other five flights were not repeated that night. All eight, with v2026.12.24 and with terrain masking off and on, followed on 24 and 25 December: [terrain-masking.md, Speed](terrain-masking.md#speed).
