"""Boundary accounting in the read-only Phase 2 closure scan."""
import sys
import unittest
from pathlib import Path
from types import SimpleNamespace

ROOT = Path(__file__).resolve().parents[1]
sys.path[:0] = [str(ROOT / "tools"), str(ROOT / "recompiler")]
from closure_review import flow_gaps


class FlowGapsTests(unittest.TestCase):
    def test_partial_and_overlapping_instructions_count_uncovered_bytes_once(self):
        known = {"M": SimpleNamespace(insns={
            10: (0, 10, SimpleNamespace(length=4)),
            12: (0, 12, SimpleNamespace(length=3)),
        })}
        self.assertEqual(flow_gaps(known, {"M": {10, 12, 13}})["M"],
                         [[0, 11, 1, 1], [0, 14, 1, 1]])

    def test_contiguous_bytes_merge_without_double_counting_instructions(self):
        known = {"M": SimpleNamespace(insns={
            17: (1, 1, SimpleNamespace(length=3)),
            19: (1, 3, SimpleNamespace(length=2)),
        })}
        self.assertEqual(flow_gaps(known, {"M": set()})["M"], [[1, 17, 4, 2]])

    def test_bytes_read_as_data_leave_no_gap(self):
        known = {"M": SimpleNamespace(insns={
            17: (1, 1, SimpleNamespace(length=3)),
            19: (1, 3, SimpleNamespace(length=2)),
        })}
        self.assertEqual(flow_gaps(known, {"M": set()}, {"M": {17, 18, 19}})["M"], [[1, 20, 1, 1]])
        self.assertEqual(flow_gaps(known, {"M": set()}, {"M": {17, 18, 19, 20}})["M"], [])


if __name__ == "__main__":
    unittest.main()
