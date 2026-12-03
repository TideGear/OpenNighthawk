"""A matched routine that shares its entry with a drawing observer must record the drawing before it can decline.

When it declines (no room before the next event or slice end) the original code draws, and the observer's own hook at
that entry does not run. A missing record made the Remastered picture drop to the 4:3 original for a tenth of a second."""
import re
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
# These are called in the middle of a body, at a place with its own observer hook for when the body stops there.
MID_BODY = {"observe_vertex", "observe_map_marker"}


def late_observers(source):
    """(function, observer) pairs where a decline can come before the record."""
    bad = []
    for body in re.finditer(r"^(?:static )?int (\w+)\([^;{]*\)\r?\n\{\r?\n(.*?)^\}", source, re.M | re.S):
        call = next((c for c in re.finditer(r"\b(observe_\w+)\(m\b", body.group(2)) if c.group(1) not in MID_BODY), None)
        if call and re.search(r"\breturn 0;", body.group(2)[:call.start()]):
            bad.append((body.group(1), call.group(1)))
    return bad


class ObserveOrder(unittest.TestCase):
    def test_records_come_before_a_decline(self):
        source = (ROOT / "src/matched/matched.c").read_text(encoding="utf-8")
        self.assertIn("observe_outline_begin(m)", source)
        self.assertEqual(late_observers(source), [])

    def test_a_late_record_is_found(self):
        text = "static int f(machine_t *m)\n{\n    if (!room(c, 2)) return 0;\n    observe_lib_other(m);\n}\n"
        self.assertEqual(late_observers(text), [("f", "observe_lib_other")])


if __name__ == "__main__":
    unittest.main()
