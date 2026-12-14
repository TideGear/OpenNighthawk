"""Analyze replay runs. See docs/frame-benchmark.md for capture settings."""
import argparse
import csv
import json
import math
import statistics
from pathlib import Path
import re
from collections import defaultdict


def summary(values):
    v = sorted(values)
    if not v:
        return {}
    return {"count": len(v), "median": round(statistics.median(v), 6), **{
        key: round(v[math.ceil(len(v) * q) - 1], 6) for key, q in
        (("p90", .9), ("p95", .95), ("p99", .99), ("p99.9", .999), ("max", 1))
    }}


def rows(file):
    if file.exists():
        with file.open(encoding="utf-8-sig", newline="") as stream:
            yield from csv.DictReader(stream)


def gpu_spans(path):
    """Merge both scratch sets in worker order. Per-set gaps include other jobs."""
    spans, gaps, passes, starts, prior = {}, {}, {}, {}, {}
    for file in (path, path.with_name(path.name + ".set1")):
        durations, idle, stages, first = gpu_set(file)
        if spans.keys() & durations.keys():
            raise ValueError("Duplicate GPU job across buffer sets")
        keys = list(durations)
        prior.update(zip(keys[1:], keys))
        if spans and durations:
            gaps.clear()
        else:
            gaps.update(idle)
        spans.update(durations)
        starts.update(first)
        passes.update(stages)
    for frame, start in starts.items():
        if frame - 1 in starts:
            # A pipelined scene can overlap its predecessor's resolve.
            gaps[frame] = max(0.0, start - starts[frame - 1] - spans[frame - 1])
    return spans, gaps, passes, prior


def gpu_set(path):
    """Sum adjacent timestamp intervals, including any gap between GPU submissions."""
    spans, gaps, end = {}, {}, {}
    passes = defaultdict(dict)
    starts = {}
    for row in rows(path):
        if not row.get("to") or ("frame" in row and not row["frame"]):
            raise ValueError(f"Invalid GPU trace row: {row}")
        if not row.get("frame"):
            continue  # Old GPU captures cannot be joined across dropped or uncomposed frames.
        key = int(row["frame"])
        if key:
            if row.get("start_ms") and key not in starts:
                starts[key] = float(row["start_ms"])
                if not math.isfinite(starts[key]):
                    raise ValueError("Invalid GPU start time")
            if key in end and (end[key] == "download_end" or row["from"] != end[key]):
                raise ValueError(f"Broken GPU timing sequence for worker {key}")
            end[key] = row["to"]
            value = float(row["gpu_ms"])
            if not math.isfinite(value) or value < 0:
                raise ValueError("Invalid GPU timestamp")
            if float(row.get("gap_before_ms", -1)) >= 0:
                gaps[key] = float(row["gap_before_ms"])
            spans[key] = spans.get(key, 0) + value
            for label in ("hw_upload", "hw_raster", "picture_upload", "replace"):
                if row["to"] == label + "_end":
                    passes[key][label] = value
                    break
    if any(label != "download_end" for label in end.values()):
        raise ValueError("Incomplete GPU timing sequence")
    return spans, gaps, passes, starts


def input_latency(path, pictures):
    """Match applied replay events to the first later view used by a presentation."""
    if not path.exists():
        return None
    if not pictures:
        raise ValueError("Input timing requires matching presentation timestamps")
    events = [(int(r["host_ns"]), int(r["clock"])) for r in rows(path)]
    if any(a > b or c > d for (a, c), (b, d) in zip(events, events[1:])):
        raise ValueError("Input timing is out of order")
    delays, pending, pos, missed = [], [], 0, 0
    for phase, returned, view in pictures:
        if phase not in ("warmup", "flight"):
            missed += len(pending)
            pending.clear()
            while pos < len(events) and events[pos][0] <= returned:
                pos += 1
            continue
        while pos < len(events) and events[pos][0] <= returned:
            pending.append(events[pos])
            pos += 1
        if view:
            count = 0
            for when, clock in pending:
                if clock >= view:
                    break
                delays.append((returned - when) / 1e6)
                count += 1
            del pending[:count]
    return dict(applied_to_view_ms=summary(delays), unmatched=missed + len(pending))


def analyze(directory, hz=60, no_seek=False):
    if hz not in (60, 120):
        raise ValueError("Expected 60 or 120 Hz")
    d = Path(directory)
    log = (d / "out.txt").read_text(errors="replace")
    if re.search(r"\[gpu-timestamp\].*(?:failed|invalid|unavailable|disabled)", log):
        raise ValueError("GPU timestamp capture failed, see out.txt")
    marks = re.findall(r"^replay seek done at clock (\d+)", log, re.M)
    meta = re.search(r"\[benchmark\] fixed_hz=(\d+) seek=([\d.]+) hidden=(\d+)", log)
    if len(marks) > 1 or (not marks and not (no_seek or (meta and float(meta[2]) == 0))):
        raise ValueError("Need one completed seek or an explicit --no-seek recording")
    if not marks and meta and float(meta[2]):
        raise ValueError("Requested seek did not complete")
    seek = int(marks[0]) if marks else 0
    lines = (d / "present.txt").read_text().splitlines()
    display = dict(re.findall(r"(\w+)=(\S+)", next((s for s in lines if s.startswith("# display")), "")))
    presentations = [s.split() for s in lines[1:] if s and not s.startswith("#")]
    detail = list(rows(d / "frames.csv"))
    if (d / "frames.csv").exists() and len(detail) != len(presentations):
        raise ValueError("Incomplete frame timing log")
    workers = {}
    for row in rows(d / "worker.csv"):
        key = int(row["frame"])
        if key in workers:
            raise ValueError(f"Duplicate worker job {key}")
        workers[key] = row
    gpu, gaps, passes, prior = gpu_spans(d / "gpu.csv")
    missing = []
    if detail and (d / "gpu.csv").exists() and workers:
        missing = [k for k, row in workers.items() if int(row["composed"]) and k not in gpu]
        # Earlier lazy captures left the last submitted job pending at shutdown.
        if missing and (not gpu or missing != [max(workers)]):
            raise ValueError(f"Missing GPU timestamps for {len(missing)} jobs starting at {missing[0]}")
    # For old captures only, use replayed-frame ordinal and verify against each worker step.
    successful = iter(r for r in workers.values() if r["got"] == "1")
    samples = []
    ordinal_ok = True
    for i, fields in enumerate(presentations):
        ns, clock, _, step = map(int, fields[:4])
        got = int(fields[5])
        trace = detail[i] if detail else {}
        if trace and int(trace["host_ns"]) != ns:
            raise ValueError("Mismatched presentation and frame logs")
        if trace:
            worker = workers.get(int(trace["frame"]))
            if int(trace["frame"]) and worker is None:
                raise ValueError(f"Missing worker job at {clock}")
        else:
            worker = next(successful, None) if got and ordinal_ok else None
            if worker and int(worker["step"]) != step:
                ordinal_ok = False
                worker = None
        if worker and got and (int(worker["step"]) != step or not int(worker["got"])):
            raise ValueError(f"Worker mismatch at {clock}")
        if clock < seek or int(trace.get("seeking", 0)):
            continue
        samples.append((ns, clock, got, trace, worker, tuple(fields[2:4])))
    times = defaultdict(list)
    stages = defaultdict(list)
    events = []
    pictures = []
    first = None
    flight_health = {"underruns": 0, "lost_ms": 0.0} if detail else None
    previous = None
    health = re.search(r"\[health\] at exit.*sound ran dry (\d+) times; game fell behind real time by ([\d.]+) ms", log)
    # The first 3D presentation ends the entry allowance. After a seek
    # the scene may already be live. Never grant a five-second exemption.
    # Historical traces lack the loading flag. Keep uncertain warm-up
    # intervals in the totals and tag short trailing scene fragments.
    active = False
    ended = False
    scenes = [int(t.get("scene", got)) for _, _, got, t, _, _ in samples]
    initial_pair = None
    initial_intervals = []
    # A short residual picture can follow a clear. Never discard a
    # sustained return to flight, even when a loading flag is absent.
    last_run = max((j for j in range(len(scenes)-2) if all(scenes[j:j+3])), default=-1)
    for i, (ns, clock, got, trace, worker, pair) in enumerate(samples):
        scene = int(trace.get("scene", got))
        skip_compose = worker is not None and not int(worker["composed"])
        if int(trace.get("loading", 0)) and not active:
            phase = "loading"
        elif scene and skip_compose and not active:
            phase = "skip_compose"
        elif scene and not active:
            if ended and i > last_run:
                phase = "exit"  # residual scene after clear, no new load
            else:
                phase = "entry"
                initial_pair = pair if got and i and int(samples[i-1][3].get("loading", 0)) else None
                first = ns
                active = True
                ended = False
        elif active and not scene and (int(trace.get("clear", 0)) or
                (not trace and i > last_run and scenes[i:i+3] == [0, 0, 0])):
            phase = "exit"
            active = False
            ended = True
        elif active:
            phase = "warmup" if ns - first <= 5e9 else "flight"
        else:
            phase = "2d"
        if phase == "loading":
            ended = False
        if "return_ns" in trace:
            returned = int(trace["return_ns"])
            if returned:
                pictures.append((phase, returned, int(trace["view_clock"]) if got and scene else 0))
        if previous is None:
            previous = ns
            continue
        dt = (ns - previous) / 1e6
        previous = ns
        if dt <= 0:
            raise ValueError("Non-increasing host time")
        times[phase].append(dt)
        # A repeated pair can still interpolate motion. Report the subset,
        # never silently discard it without independent picture evidence.
        if not got or not scene or pair != initial_pair or phase not in ("entry", "warmup", "flight"):
            initial_pair = None
        initial = initial_pair is not None and phase != "entry"
        if initial:
            initial_intervals.append(dt)
        metrics = {}
        for name in ("game", "copy", "sync", "present", "plan_age"):
            value = int(trace.get(name + "_ns", 0))
            if trace and (value or name not in ("copy", "plan_age")):
                metrics[name] = value / 1e6
        if worker:
            frame = int(worker["frame"])
            total = int(worker["total_ns"])
            fence = int(worker["fence_ns"])
            metrics["worker"] = total / 1e6
            if int(worker["composed"]) and fence <= total:
                metrics["fence"] = fence / 1e6
                metrics["worker_minus_fence"] = (total - fence) / 1e6
            for name in ("max_poll", "poll", "release", "readback"):
                if name + "_ns" in worker:
                    metrics[name] = int(worker[name + "_ns"]) / 1e6
            if "poll" in metrics and "fence" in metrics:
                metrics["wait_after_poll"] = metrics["fence"] - metrics["poll"]
            if frame in gaps:
                metrics["gpu_gap"] = gaps[frame]
            if frame in gpu:
                metrics["gpu_span"] = gpu[frame]
            if frame - 1 in gaps:
                metrics["previous_gpu_gap"] = gaps[frame - 1]
            if frame - 1 in gpu:
                metrics["previous_gpu_span"] = gpu[frame - 1]
        if phase in ("warmup", "flight"):
            metrics["guest_clocks"] = clock - samples[i - 1][1]
            if trace:
                prev_trace = samples[i-1][3]
                flight_health["underruns"] += int(trace["dry"]) - int(prev_trace["dry"])
                flight_health["lost_ms"] += float(trace["lost_ms"]) - float(prev_trace["lost_ms"])
            for key, value in metrics.items():
                stages[key].append(value)
        if dt > 1250 / hz:
            if worker:
                if frame in prior:
                    metrics["previous_same_set_frame"] = prior[frame]
                for offset, name in ((-2, "before_previous"), (-1, "previous"), (0, "current")):
                    if frame + offset in passes:
                        metrics[name + "_gpu_pass_ms"] = passes[frame + offset]
            events.append(dict(clock=clock, phase=phase, ms=dt, initial_pair=initial,
                               frame=int(worker["frame"]) if worker else None, **metrics))
    flight = times["warmup"] + times["flight"]
    fps = 1000 * len(flight) / sum(flight) if flight else None
    refresh = float(display.get("refresh", 0))
    fixed = int(meta[1]) if meta else None
    visible = display.get("foreground") == "1" and display.get("fullscreen") == "1"
    guest_clocks = stages.pop("guest_clocks", [])
    cadence = bool(fps and len(flight) >= hz and abs(fps / hz - 1) < .005)
    return dict(run=d.name, hz=hz, fixed_hz=fixed, display=display, seek=seek,
                missing_gpu_jobs=missing,
                cadence_matches=cadence, display_run=bool(visible and not fixed and
                not (meta and int(meta[3])) and display.get("vsync") == "1" and abs(refresh-hz) < .5),
                worker_link=("none" if not workers else "id" if detail else
                             "ordinal" if ordinal_ok else "partial ordinal"),
                fps=round(fps, 4) if fps else None, threshold_ms=1250 / hz,
                play_ms=summary(flight), play_hitches=sum(t > 1250/hz for t in flight),
                input_timing=input_latency(d / "inputs.csv", pictures),
                initial_pair_ms=summary(initial_intervals),
                initial_pair_hitches=sum(t > 1250/hz for t in initial_intervals),
                intervals_ms={k: summary(v) for k, v in times.items() if v},
                guest_clocks_per_picture=summary(guest_clocks),
                flight_ms={k: summary(v) for k, v in stages.items()},
                health_flight=flight_health, health_whole_run=dict(underruns=int(health[1]), lost_ms=float(health[2])) if health else None,
                slow=events)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("directory", nargs="+", type=Path)
    parser.add_argument("--hz", type=int, choices=[60, 120], default=60)
    parser.add_argument("--no-seek", action="store_true", help="explicitly allow a recording from startup")
    parser.add_argument("--json", action="store_true")
    args = parser.parse_args()
    reports = [analyze(d, args.hz, args.no_seek) for d in args.directory]
    if args.json:
        print(json.dumps(reports, indent=2))
    else:
        for report in reports:
            for key, value in report.items():
                if key == "slow":
                    for event in value:
                        print("slow", event)
                else:
                    print(key, value)


if __name__ == "__main__":
    main()
