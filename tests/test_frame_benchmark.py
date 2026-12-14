"""Run with python -m unittest discover -s tests -p test_frame_benchmark.py."""
import os
from pathlib import Path
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from frame_benchmark import analyze, gpu_spans, input_latency, summary


class Timing(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.d = Path(temp.name)
        (self.d / "out.txt").write_text("replay seek done at clock 10, wall 99 ms\n")

    def record(self, hz=60, extra=()):
        ns = 0
        with (self.d / "present.txt").open("w") as f:
            f.write("host_ns icount older newer t replayed cost_ns\n")
            f.write("# display refresh=60 vsync=1 fullscreen=1 foreground=1\n")
            seq = [(90_000_000, 1)] * 11 + [(round(1e9 / hz), 1)] * (7 * hz)
            for clock, (dt, got) in enumerate(seq + list(extra)):
                ns += dt
                f.write(f"{ns} {clock} 1 2 0.5 {got} 50\n")

    def test_input_to_view(self):
        p = self.d / "inputs.csv"
        self.assertIsNone(input_latency(p, []))
        p.write_text("host_ns,clock\n1,1\n2000000,10\n3000000,11\n7000000,13\n")
        pics = [("entry", 1000000, 2), ("warmup", 4000000, 10), ("warmup", 5000000, 0),
                ("flight", 6000000, 12), ("flight", 8000000, 12),
                ("exit", 9000000, 14), ("entry", 10000000, 15)]
        self.assertEqual(input_latency(p, pics), dict(applied_to_view_ms=summary([4, 3]), unmatched=1))
        p.write_text("host_ns,clock\n1,2\n2,1\n")
        with self.assertRaises(ValueError):
            input_latency(p, pics)

    def test_secret(self):
        self.record(extra=[(22_009_700, 1)] + [(30_000_000, 0)] * 4)
        report = analyze(self.d)
        self.assertEqual(report["intervals_ms"]["flight"]["max"], 22.0097)
        self.assertEqual([e["phase"] for e in report["slow"]], ["flight", "exit", "2d", "2d", "2d"])
        self.assertEqual(report["slow"][0]["clock"], 431)

    def test_dropped_frame_is_not_exit(self):
        self.record(extra=[(33_000_000, 0), (35_000_000, 1)])
        self.assertEqual([s["phase"] for s in analyze(self.d)["slow"]], ["flight", "flight"])
        self.record(extra=[(33_000_000, 0)] * 5 + [(35_000_000, 1)] * 4)
        self.assertEqual(analyze(self.d)["play_hitches"], 9)

    def test_bad_gpu_capture(self):
        self.record()
        (self.d / "gpu.csv").write_text("from,to,gpu_ms,frame,gap_before_ms\nGPU timestamp map failed\n")
        with self.assertRaises(ValueError):
            analyze(self.d)

    def test_two_gpu_sets(self):
        path = self.d / "gpu.csv"
        header = "from,to,gpu_ms,frame,gap_before_ms,start_ms\n"
        path.write_text(header + "hw_upload_begin,download_end,6,41,-1,10\n"
                                 "hw_upload_begin,download_end,7,43,27,43\n")
        second = self.d / "gpu.csv.set1"
        second.write_text(header + "hw_upload_begin,download_end,5,42,-1,27\n")
        spans, gaps, _, prior = gpu_spans(path)
        self.assertEqual(spans, {41: 6, 42: 5, 43: 7})
        self.assertEqual(gaps, {42: 11, 43: 11})
        self.assertEqual(prior, {43: 41})
        second.write_text(path.read_text())
        with self.assertRaises(ValueError):
            gpu_spans(path)

    def test_first_scene_only(self):
        self.record()
        log = (self.d / "present.txt").read_text().splitlines()
        with (self.d / "frames.csv").open("w") as f:
            f.write("host_ns,frame,seeking,dry,lost_ms,loading,scene,clear\n")
            for k, line in enumerate(log[2:]):
                f.write(f"{line.split()[0]},0,{int(k < 10)},0,0,{int(k<13)},{int(k>=13)},0\n")
        for i in range(13, len(log)):
            ns, rest = log[i].split(" ", 1)
            log[i] = f"{int(ns) + 10000000 * min(i-12,4)} {rest}"
        (self.d / "present.txt").write_text("\n".join(log))
        trace = (self.d / "frames.csv").read_text().splitlines()
        for k, line in enumerate(log[2:]):
            trace[k+1] = line.split()[0] + "," + trace[k+1].split(",", 1)[1]
        (self.d / "frames.csv").write_text("\n".join(trace))
        r = analyze(self.d)
        self.assertEqual([e["phase"] for e in r["slow"]], ["loading", "loading", "entry", "warmup"])
        self.assertEqual(r["play_hitches"], 1)
        self.assertEqual(r["initial_pair_hitches"], 1)
        self.assertTrue(r["slow"][-1]["initial_pair"])
        # Once a new pair appears, even a return to the old pair is play.
        log[16] = log[16].replace(" 1 2 0.5 ", " 2 3 0.5 ")
        (self.d / "present.txt").write_text("\n".join(log))
        r = analyze(self.d)
        self.assertEqual(r["initial_pair_ms"], {})
        self.assertEqual(r["play_hitches"], 1)

    def test_missing_seek_and_trace(self):
        self.record()
        (self.d / "out.txt").write_text("")
        with self.assertRaises(ValueError):
            analyze(self.d)
        (self.d / "frames.csv").write_text("host_ns,frame\n")
        with self.assertRaises(ValueError):
            analyze(self.d, no_seek=True)

    def test_correlated_metrics(self):
        self.record(extra=[(22_009_700, 1)])
        lines = (self.d / "present.txt").read_text().splitlines()[2:]
        with (self.d / "frames.csv").open("w") as f:
            f.write("host_ns,frame,seeking,dry,lost_ms,loading,scene,clear,plan_age_ns,copy_ns\n")
            for i, line in enumerate(lines):
                last = i == len(lines)-1
                f.write(f"{line.split()[0]},{42 if last else 0},0,{int(last)},0,0,1,0,31000000,5100000\n")
        (self.d / "worker.csv").write_text(
            "frame,got,composed,total_ns,step,fence_ns,poll_ns,readback_ns\n"
            "42,1,1,22019000,2,21101900,21000000,12000\n")
        (self.d / "gpu.csv").write_text("from,to,gpu_ms,frame,gap_before_ms\n")
        with self.assertRaises(ValueError):
            analyze(self.d)
        (self.d / "gpu.csv").write_text(
            "from,to,gpu_ms,frame,gap_before_ms\n"
            "picture_upload_begin,picture_upload_end,0.54,40,10.0\n"
            "picture_upload_end,download_end,1.0,40,10.0\n"
            "picture_upload_begin,picture_upload_end,1.53,41,11.1\n"
            "picture_upload_end,download_end,3.97,41,11.1\n"
            "hw_upload_begin,hw_upload_end,0.1,42,12.2\n"
            "hw_upload_end,download_end,5.0,42,12.2\n")
        report = analyze(self.d)
        event = report["slow"][0]
        self.assertEqual(report["health_flight"]["underruns"], 1)
        self.assertAlmostEqual(event["wait_after_poll"], .1019)
        self.assertEqual(event["readback"], .012)
        self.assertEqual(event["previous_gpu_span"], 5.5)
        self.assertEqual(event["before_previous_gpu_pass_ms"]["picture_upload"], .54)
        self.assertEqual(event["previous_gpu_pass_ms"]["picture_upload"], 1.53)
        self.assertEqual(event["current_gpu_pass_ms"], {"hw_upload": .1})
        self.assertEqual(event["gpu_span"], 5.1)
        self.assertEqual(event["plan_age"], 31)
        self.assertEqual(event["copy"], 5.1)
        with (self.d / "gpu.csv").open("a") as f:
            f.write("hw_upload_begin,hw_upload_end,0.1,43,0\n")
        with self.assertRaises(ValueError):
            analyze(self.d)

    def test_cadence_and_threshold(self):
        self.record(120, [(10_500_000, 1)])
        report = analyze(self.d, 120)
        self.assertTrue(report["cadence_matches"])
        self.assertFalse(report["display_run"])
        self.assertEqual(len(report["slow"]), 1)
        self.assertFalse(analyze(self.d)["cadence_matches"])
        self.assertEqual(summary(range(1000))["p99.9"], 998)

    def test_skip_compose_excluded_from_flight(self):
        self.record(120, [(10_500_000, 1)])
        lines = (self.d / "present.txt").read_text().splitlines()[2:]
        # First 10 are seeking (clock < 10); next 20 are composed=0 skip_compose (with slow intervals);
        # remaining frames are composed=1 with 1 slow frame at the end.
        with (self.d / "frames.csv").open("w") as f, (self.d / "worker.csv").open("w") as wf:
            f.write("host_ns,frame,seeking,dry,lost_ms,loading,scene,clear\n")
            wf.write("frame,got,composed,total_ns,step,fence_ns\n")
            for i, line in enumerate(lines):
                ns = int(line.split()[0])
                fr = i + 1
                f.write(f"{ns},{fr},{int(i < 10)},0,0,0,1,0\n")
                composed = 0 if 10 <= i < 30 else 1
                wf.write(f"{fr},1,{composed},1000000,2,100000\n")
        # Make skip_compose frames slow (20ms) so they would trigger hitches if counted.
        log = (self.d / "present.txt").read_text().splitlines()
        new_log = log[:2]
        ns = 0
        for i, line in enumerate(lines):
            dt = 20_000_000 if 11 <= i < 30 else (10_500_000 if i == len(lines) - 1 else round(1e9 / 120))
            ns += dt
            rest = line.split(" ", 1)[1]
            new_log.append(f"{ns} {rest}")
        (self.d / "present.txt").write_text("\n".join(new_log))
        trace = (self.d / "frames.csv").read_text().splitlines()
        for k, line in enumerate(new_log[2:]):
            trace[k + 1] = line.split()[0] + "," + trace[k + 1].split(",", 1)[1]
        (self.d / "frames.csv").write_text("\n".join(trace))
        r = analyze(self.d, 120)
        self.assertIn("skip_compose", r["intervals_ms"])
        self.assertEqual(r["intervals_ms"]["skip_compose"]["count"], 19)
        self.assertEqual(r["play_hitches"], 1)
        self.assertEqual(r["flight_ms"]["worker_minus_fence"]["count"], r["play_ms"]["count"])

    @unittest.skipUnless(os.environ.get("F117_BENCH_ARCHIVE"), "private recordings unavailable")
    def test_archived_flights(self):
        root = Path(os.environ["F117_BENCH_ARCHIVE"])
        paths = sorted((root / "prof8").glob("*_default"))
        self.assertEqual(len(paths), 8)
        for d in paths + [root / "prof9" / name for name in ("secret_run1", "secret_default")]:
            report = analyze(d, no_seek=d.name == "runway_default")
            self.assertTrue(report["cadence_matches"], d)
            hitches = [e for e in report["slow"] if e["phase"] == "flight"]
            if d == root / "prof8/secret_default":
                self.assertEqual(len(hitches), 1)
                event = hitches[0]
                self.assertEqual((event["clock"], event["ms"], event["frame"], event["fence"]),
                                 (8412332874, 22.0097, 4269, 21.1019))
            else:
                self.assertFalse(hitches, d)


if __name__ == "__main__":
    unittest.main()
