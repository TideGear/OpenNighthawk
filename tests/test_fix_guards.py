"""A fix placed inside a matched routine only works if the routine steps aside for it.

The matched body runs the whole routine in one go, past the fix's address, so a fix in the middle never happens in the
game while every test that starts at the fix itself still passes. Such a body must decline with fix_inside() over a range
that holds the address. A fix at the routine's own entry replaces the body and needs nothing."""
import re
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
# Reviewed: the address is inside the census size but the body does not run past it.
REVIEWED = {
    ("Q4", "vgame_axis_normalise"),             # declines by itself on the zero divisor both hooks exist for
    ("D114", "vgame_key_toggle_height_hold"),   # one arm of the key dispatcher, CB77 to CB97; the size is the dispatcher's
    ("D119", "vgame_key_toggle_height_hold"),   # the same arm; D2CC and D2D4 are two other keys' arms
    ("D119", "vgame_key_arm_select"),           # hands back at the arm's address; its own code ends at D02A
    ("D4", "st4_near_ret_only"),                # a single RET at 8EDB
}
ROW = r'\{\s*"(\w+)",\s*"([\w.]+)",\s*\w+,\s*(0x\w+),\s*(0x\w+),\s*(\w+),'


def rows(source):
    return [(i, prog, int(seg, 16), int(ip, 16), fn) for i, prog, seg, ip, fn in re.findall(ROW, source)]


def sizes(text):
    """Census sizes in bytes, by (program, segment, address)."""
    out = {}
    for line in text.splitlines():
        cell = line.split("\t")
        if line.startswith("#") or len(cell) < 4 or ":" not in cell[1] or not cell[3].isdigit():
            continue
        seg, ip = cell[1].split(":")
        out[cell[0].split(".")[0], int(seg, 16), int(ip, 16)] = int(cell[3])
    return out


def guards(source):
    """The fix_inside ranges of each function."""
    out = {}
    for body in re.finditer(r"^(?:static )?int (\w+)\([^;{]*\)\r?\n\{\r?\n(.*?)^\}", source, re.M | re.S):
        out[body.group(1)] = [(int(a, 16), int(b, 16)) for a, b in
                              re.findall(r"fix_inside\(c,\s*(0x\w+),\s*(0x\w+)\)", body.group(2))]
    return out


def unguarded(fixes, matched, size):
    """(fix, program, address, routine) for every fix a matched routine would run past. A routine the census gives no
    size is taken to end where the next one starts."""
    known, bodies, bad = guards(matched), {}, []
    for _, prog, seg, ip, fn in rows(matched):
        bodies.setdefault((prog, seg), []).append((ip, fn))
    for name, prog, seg, at, _ in rows(fixes):
        entries = sorted(bodies.get((prog, seg), []))
        nearest = max((ip for ip, _ in entries if ip <= at), default=0)
        for ip, fn in entries:
            length = size.get((prog.split(".")[0], seg, ip)) or (at + 1 - ip if ip == nearest else 0)
            if ip < at < ip + length and (name, fn) not in REVIEWED and not any(a <= at < b for a, b in known.get(fn, [])):
                bad.append((name, prog, "%04X" % at, fn))
    return bad


class FixGuards(unittest.TestCase):
    def test_every_fix_inside_a_matched_routine_is_guarded(self):
        fixes = (ROOT / "src/fixes/fixes.c").read_text(encoding="utf-8")
        matched = (ROOT / "src/matched/matched.c").read_text(encoding="utf-8")
        size = sizes((ROOT / "docs/code-read.tsv").read_text(encoding="utf-8"))
        self.assertGreater(len(rows(fixes)), 80)
        self.assertGreater(len(rows(matched)), 2000)
        self.assertGreater(len(size), 1000)
        self.assertEqual(unguarded(fixes, matched, size), [])

    def test_a_missing_guard_is_found(self):
        fix = '{ "D1", "A.EXE", A_1, 0x0000, 0x0019, f, "x" },'
        body = 'static int main_(machine_t *m)\n{\n%s    return 1;\n}\n{ "matched", "A.EXE", A_1, 0x0000, 0x0010, main_, "m", 1 },'
        size = {("A", 0, 0x10): 32}
        self.assertEqual(unguarded(fix, body % "", size), [("D1", "A.EXE", "0019", "main_")])
        self.assertEqual(unguarded(fix, body % "    if (fix_inside(c, 0x0011, 0x0030)) return 0;\n", size), [])


if __name__ == "__main__":
    unittest.main()
