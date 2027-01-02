# Renderer benchmark and guard scripts

Scripts for the Remastered renderer's speed work (plan and results: [../../docs/gpu-compositor.md](../../docs/gpu-compositor.md), last section; the goal and next steps: the top of [../../handoff.md](../../handoff.md)).
They are Git Bash scripts for the owner's Windows machine and need the game install (`GAME`, default `D:/GOG/F-117A`, never written) and the recorded runway flight.

- `bench.sh NAME DISTANCE [NAME=value ...]`: replays the runway flight (clocks 3.9 to 4.8 billion) and prints the mean, p50, p95 and p99 of the work per frame (`cost_ns` of `--present-log`).
  `MODE=gpu` runs a hidden Direct3D 11 window; `WIN=3840x2160 PSCALE=9` is 4K. Extra `NAME=value` arguments become environment variables (`F117_GPU_COMPOSE=1 F117_GPU_PRESENT=1 F117_NO_VSYNC=1`
  for the GPU path; with vsync on the GPU renderer blocks in its draw calls, so benchmark with `F117_NO_VSYNC=1`).
- `guards.sh checksums TAG`: composed-image checksums at fixed cadence at Near, Far and Maximum, compared with the stored baseline; `guards.sh baseline` rewrites the baseline from the current build;
  `guards.sh statehash` prints the replay's final machine hash for the ONTests build and the current one.

A speed change is accepted only when every distance prints `IDENTICAL` and the final machine hashes agree.

**Data, kept out of the repository** in `private/renderer-bench/` (git-ignored): `session-20261103-154444/` (the recorded flight: `input.log` and `save-start`), `f117a.ini` (the ONTests ini, whose fix list the
replay needs: without it the replay crashes near clock 3.54 billion, owner issue R28) and `baseline/hash_base_{near,far,maximum}.txt` (taken from the build at `03c6631`; 901 checksums each). If they are lost,
regenerate the baseline with `guards.sh baseline` from a build at or before `85ec934`; the flight is the owner's session `20261103-154444` under `%APPDATA%\OpenNighthawk\sessions`.

## R106 Runway references (14 December 2026)

The historical files above remain unchanged. Set `BASE` explicitly for current
checks. The local gate uses these two directories under `private/renderer-bench/`.
Each has three 901-line files. CPU and GPU share each set. Copy-ahead uses
the aircraft-on set with `SHIFT=1 F117_COPY_AHEAD=1` (900 aligned pairs).

```bash
B="$PWD/private/renderer-bench"
BASE="$B/baseline-farair-r106" bash tools/renderer_bench/guards.sh checksums cpu
BASE="$B/baseline-r106" bash tools/renderer_bench/guards.sh checksums cpu0 F117_WIDE_FAR_AIRCRAFT=0
```

Only the same 22 picture hashes per file changed. Disabling the extended
FE6F water cut reproduced all 15 historical comparisons. Machine-state and
lockstep expectations are unchanged. To recover missing references, use
`guards.sh baseline` with a fresh temporary BASE for each aircraft setting
(export `F117_WIDE_FAR_AIRCRAFT=1` or `0`) using the R106 build and the
same private replay and INI. Verify SHA-256 before installing the files.

```text
5d7b48ee765cb3ad82b7a26362e7591f20d9f937c8bf7f7facf517275712e80c  baseline-farair-r106/hash_base_far.txt
5d7b48ee765cb3ad82b7a26362e7591f20d9f937c8bf7f7facf517275712e80c  baseline-farair-r106/hash_base_maximum.txt
3b46cc71a74b62962952f3eb3b32154cecd0a3ec186242cdf8ff001a140f284c  baseline-farair-r106/hash_base_near.txt
5d7b48ee765cb3ad82b7a26362e7591f20d9f937c8bf7f7facf517275712e80c  baseline-r106/hash_base_far.txt
5d7b48ee765cb3ad82b7a26362e7591f20d9f937c8bf7f7facf517275712e80c  baseline-r106/hash_base_maximum.txt
3b46cc71a74b62962952f3eb3b32154cecd0a3ec186242cdf8ff001a140f284c  baseline-r106/hash_base_near.txt
```

## Timing

Worker-stage diagnostics: set `F117_WORKER_TIMING` to an output CSV path. The presentation worker writes one row per job, with `frame`, `got`, `composed`, `gpu_begin_ns`, `picture_ns`, `compose_ns`, `total_ns`, `gpu_wait_ns` (how long the compose call blocked on the GPU fence) and `gpu_span_ns` (from the scene's submission to that fence; it overlaps the picture layer). The stages measure CPU elapsed time around GPU begin/submission, `drawlive_render`, and `remaster_apply_ex`. Their sum is `total_ns`; the semaphore wait and CSV write are excluded. `got` and `composed` identify jobs that produced and composed a picture. The file is buffered and closes when the worker exits.

These are elapsed times on the worker thread, including waits inside each call. They are not CPU execution time or GPU timestamp measurements: GPU work can overlap picture drawing, and composition can wait for it. Keep diagnostic runs separate from acceptance timing runs, since CSV output adds work. Leave the variable unset for normal play and performance acceptance. Compare picture checksums and the final machine hash with diagnostics enabled before accepting an instrumentation change.

## R125 references, 24 December 2026

Remastered places level ground pieces unrounded (`F117_LEVEL_EXACT`), so ground edges move by a fraction of a pixel in every picture:
in 24 pictures of 1280x600 at most 340 of 768,000 pixels changed. The gate uses `baseline-farair-r125` and `baseline-r125`. With
`F117_LEVEL_EXACT=0` the same build matched all six r108 files.

```text
eb77ecc17700e732db2bc110ae60cb0e5e96e985ee66e193078efd4e56656960  far and maximum, both folders
d3a68319a8d65090eadfcc04ef3b1a4ece3c5ec25be03ba2bdc1ce2eef693708  near, both folders
```

## R106 reversed: references r180, 31 December 2026

Distant shallow water is drawn again ([why](../../docs/coastline-reconstruction.md)). 18 of the 901 pictures changed at each distance, and all 51 of the gun
flight. With only the old rule put back, the same build matched the references before it (r178) on all of them. The gate uses `baseline-farair-r180` and
`baseline-r180`; `baseline-guns` was renewed.

```text
f585c3c1067505c801422739e9988ff0fa1f925e8d8a487c523560c103fbd26a  far and maximum, both folders
c9f82a679895894697fe2d4a08ce23e02c39d127ca60ea1e1e6f5fda4c03ba12  near, both folders
```

## R189 and R191, lights behind their own building: references r191, 2 January 2027

A building hides its own lights and lines (the room of 3% is now three steps of the model's grid), and lines of light shrink like lamps. All 901 pictures
were compared at each distance, with those of the gun flight and of csig1001's. With `F117_OWN_MARGIN=0 F117_GLOW_REACH=0` the build matched every reference r186, and
3,453 hardware-drawn 4K pictures of 20 flights. The gate uses `baseline-farair-r191` and `baseline-r191`; `baseline-guns` and the pictures of `baseline-csig` were renewed.

```text
c8a05fddbf4d6d2f2880c9d83e9090ce7c6fe58db1022ef6715ea1873242d3a1  far and maximum, both folders
38f0d0140362b32f0ee314d5c3703cccd0b60929a82211937f45dbca82a6ac8e  near, both folders
```

## R186, lines hidden by what stands in front of them: references r186, 1 January 2027

Another object in front hides a line or a light, without the 3% margin of before, and the parachutes' cords are a third as thick. All 901 pictures changed at
each distance, as did those of the gun flight and of csig1001's. With `F117_HIDDEN_LINES=0 F117_CORD_REACH=0` the build matched every reference r185, and
4,597 hardware-drawn 4K pictures of 20 flights. The gate used `baseline-farair-r186` and `baseline-r186`; `baseline-guns` and the pictures of `baseline-csig` were renewed.

```text
b6c26e74446f5d875d53cadb347d81bed4852051dd55ab0bd21ac58f87f427d3  far and maximum, both folders
d96e0e40f661e5129bd63c1d1b34e1f601a08cf1d638d721c9bfbbdc080af901  near, both folders
```

## R185, sizes by distance: references r185, 1 January 2027

Lights, lines and parachute cords have a real size and shrink beyond their own distance ([the list](../../docs/line-and-dot-sizes.md)). All 901 pictures
changed at each distance, as did those of the gun flight and of csig1001's. With `F117_MOVING_REACH=0 F117_SCENERY_REACH=0` the build matched every
reference before it, and the release's own 2,187 hardware-drawn 4K pictures. The gate used `baseline-farair-r185` and `baseline-r185`; `baseline-guns`
and the pictures of `baseline-csig` were renewed.

```text
7f85ed32cd97f86521c963439622ff402e238d1d84f8a42ea276434861d8f310  far and maximum, both folders
bdd1bab7fd5023c1bf156052aff9cc806623fb27c232f7f3bc460737665d316c  near, both folders
```
