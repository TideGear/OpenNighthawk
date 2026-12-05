"""Small, data-free checks for the renderer audit's evidence handling."""
import sys
import tempfile
import unittest
from pathlib import Path

import numpy as np
from PIL import Image

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import renderer_audit as audit


class TolerantMask(unittest.TestCase):
    def test_a_shifted_edge_is_not_a_difference_but_a_missing_object_is(self):
        a = np.zeros((200, 320, 3), dtype=np.uint8)
        a[:100] = (60, 20, 80)
        b = a.copy()
        b[:101] = (60, 20, 80)                     # the same edge, one pixel lower
        self.assertFalse(audit.tolerant_mask(a, b, 1).any())
        c = a.copy()
        c[150:156, 100:106] = (255, 255, 85)       # an object only one picture has
        self.assertTrue(audit.tolerant_mask(a, c, 1)[150:156, 100:106].any())


class AuditReport(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.root = Path(self.tmp.name)
        for mode in ("original", "enhanced", "remastered"):
            d = self.root / "runs" / "trial" / mode
            d.mkdir(parents=True)
            (d / "log.txt").write_text("stopped at icount 100; program VGAME.EXE; final hash 1234abcd\n")

    def picture(self, mode, pixels):
        Image.fromarray(pixels).save(self.root / "runs" / "trial" / mode / "1.ppm")

    def test_shoreline_candidate_is_listed_for_review(self):
        ref = np.zeros((200, 320, 3), dtype=np.uint8)
        candidate = ref.copy()
        ref[10:15, 10:15] = (0, 0, 200)
        candidate[10:15, 10:15] = (150, 80, 0)
        candidate[20:25, 20:25] = (200, 0, 0)
        self.picture("enhanced", ref)
        self.picture("remastered", candidate)
        self.assertEqual(audit.report(str(self.root), ["trial"]), 2)
        report = (self.root / "report.txt").read_text()
        self.assertIn("shoreline candidate (review)", report)
        self.assertIn("x  20.. 24", report)
        for number in (1, 2):
            crop = self.root / "regions" / "trial" / f"1_{number:04}.png"
            self.assertTrue(crop.is_file())
            self.assertIn(crop.relative_to(self.root).as_posix(), report)
            with Image.open(crop) as picture:
                self.assertEqual(picture.size, (18, 9))

    def test_mismatched_machine_states_rejected(self):
        image = np.zeros((200, 320, 3), dtype=np.uint8)
        self.picture("enhanced", image)
        self.picture("remastered", image)
        (self.root / "runs" / "trial" / "remastered" / "log.txt").write_text(
            "stopped at icount 100; program VGAME.EXE; final hash deadbeef\n")
        with self.assertRaisesRegex(ValueError, "end states differ"):
            audit.report(str(self.root), ["trial"])

    def test_wide_fallback_is_not_a_successful_comparison(self):
        image = np.zeros((200, 320, 3), dtype=np.uint8)
        self.picture("enhanced", image)
        self.picture("remastered", image)
        self.assertEqual(audit.report(str(self.root), ["trial"], view="wide"), 1)
        self.assertIn("wide candidate unavailable", (self.root / "report.txt").read_text())

    def test_native_picture_does_not_count_as_scaled_3d_coverage(self):
        image = np.zeros((200, 320, 3), dtype=np.uint8)
        self.picture("enhanced", image)
        self.picture("remastered", image)
        self.assertEqual(audit.report(str(self.root), ["trial"], expected_scale=9), 1)
        self.assertIn("scaled 3D comparison unavailable", (self.root / "report.txt").read_text())

    def test_uncompared_wide_margins_do_not_count_as_complete(self):
        self.picture("enhanced", np.zeros((200, 320, 3), dtype=np.uint8))
        self.picture("remastered", np.zeros((200, 426, 3), dtype=np.uint8))
        self.assertEqual(audit.report(str(self.root), ["trial"], view="wide"), 1)
        self.assertIn("wide margins not compared: 1", (self.root / "report.txt").read_text())

    def test_hardware_comparison_can_report_a_wide_margin(self):
        ref = np.zeros((200, 426, 3), dtype=np.uint8)
        candidate = ref.copy()
        candidate[10:15, 10:15] = (200, 0, 0)
        self.picture("enhanced", ref)
        self.picture("remastered", candidate)
        self.assertEqual(audit.report(str(self.root), ["trial"], comparison="hardware", view="wide"), 1)
        self.assertIn("x -43..-39", (self.root / "report.txt").read_text())

    def test_original_comparison_checks_candidate_width_before_downsampling(self):
        self.picture("original", np.zeros((200, 320, 3), dtype=np.uint8))
        narrow = np.zeros((400, 640, 3), dtype=np.uint8)
        narrow[40:50, 40:50] = (200, 0, 0)
        self.picture("remastered", narrow)
        self.assertEqual(audit.report(str(self.root), ["trial"], comparison="original", view="wide"), 1)
        self.assertIn("wide candidate unavailable", (self.root / "report.txt").read_text())

        wide = np.pad(narrow, ((0, 0), (80, 80), (0, 0)))
        self.picture("remastered", wide)
        self.assertEqual(audit.report(str(self.root), ["trial"], comparison="original", view="wide"), 2)
        report = (self.root / "report.txt").read_text()
        self.assertIn("x  20.. 24", report)
        self.assertIn("wide margins not compared: 1", report)
        self.assertNotIn("wide candidate unavailable", report)


if __name__ == "__main__":
    unittest.main()
