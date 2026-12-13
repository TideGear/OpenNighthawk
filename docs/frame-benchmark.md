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

For display tests use the intended refresh mode, vsync and fullscreen. Leave fixed cadence unset. For repeatable amounts of guest work per picture, set `F117_REPLAY_FIXED_HZ=60` or `120`. This advances the guest by a fixed number of clocks per pass after seeking and changes how the host waits. The legacy fixed cadence switch still defaults to 60. With `F117_NO_VSYNC=1` this measures throughput. Sound starvation or surplus in fixed-clock runs may reflect the difference between guest and wall time.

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
