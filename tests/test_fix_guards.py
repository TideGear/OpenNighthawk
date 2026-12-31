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
    ("D136", "st4_pop_ds_retf"),                # POP DS and RETF at 006A; the keyboard handler starts after it
    ("D148", "end_transition_record"),          # its own code ends at 254E
    ("D119", "vgame_key_bay_doors_and_tail"),   # runs for the bay-door key only; its Home and End arms are never taken
    ("D209", "vgame_key_toggle_height_hold"), ("D210", "vgame_key_toggle_height_hold"),   # the tail D172 to D3F8 is not in this arm
    ("D209", "vgame_key_arm_select"), ("D210", "vgame_key_arm_select"),                   # nor in this one
    ("D208", "vgame_ai_engage_target"),         # its own code ends at 5851
    ("Q19", "st4_start_map_marks"),             # returns at 1AB5; the 42 there is a limit for the longest way
    ("D154", "asound_117_command_085f_data_by_bx_bits_2_3"),   # five instructions, to 086C
    ("D177", "vgame_open_file_handle"), ("D177R", "vgame_open_file_handle"),   # 0020h there is an open mode, no address
    # the last block is the routine's own return, a few bytes long, and the fix lies behind it
    ("D167", "vgame_release_store"), ("D169", "vgame_air_traffic"), ("D101", "start_theatre_page_open"),
    ("Q23", "start_edit_pilot_name"), ("Q13a", "vgame_ground_site_engage"), ("D34", "vgame_load_file_buffer"),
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


def functions(source):
    """Every function's body."""
    kind = r"^(?:static )?(?:inline )?(?:F117_\w+ )?(?:int|void|uint16_t|uint8_t|uint32_t) (\w+)\([^;{]*\)[ \t]*"
    whole = kind + r"(?:\r?\n\{(.*?)^\}|\{([^\r\n]*)\}\r?$|\{(.*?)^\})"
    return {f.group(1): f.group(2) or f.group(3) or f.group(4) or "" for f in re.finditer(whole, source, re.M | re.S)}


BLOCK = re.compile(r"\b[A-Z][A-Z0-9_]*\(\s*(\d+)\s*,\s*\(?(0x[0-9A-Fa-f]{1,4})\)?\s*\)")


class Reach:
    """The addresses a matched body, with the helpers it calls, says it runs: SM4_NEED(3, 0x4387) is three instructions
    at 4387. The census gives some routines less than their real size (END 3021: 56 bytes), so this is asked too."""
    def __init__(self, source):
        self.body, self.guard = functions(source), guards(source)
        self.block = {fn: sorted({(int(at, 16), int(n)) for n, at in BLOCK.findall(text)}) for fn, text in self.body.items()}

    def runs(self, fn, at, seen=None):
        seen = seen if seen is not None else set()
        if fn in seen or fn not in self.body or any(a <= at < b for a, b in self.guard.get(fn, [])):
            return False
        seen.add(fn)
        block = self.block[fn]
        for i, (start, count) in enumerate(block):
            stop = block[i + 1][0] if i + 1 < len(block) else 0x10000
            if start <= at < min(stop, start + 6 * count):          # an instruction here is six bytes at the most
                return True
        return any(self.runs(call, at, seen) for call in set(re.findall(r"\b([a-z]\w+)\(", self.body[fn])))


def unguarded(fixes, matched, size):
    """(fix, program, address, routine) for every fix a matched routine would run past. A routine the census gives no
    size is taken to end where the next one starts."""
    reach = Reach(matched)
    known, bodies, bad = guards(matched), {}, []
    for _, prog, seg, ip, fn in rows(matched):
        bodies.setdefault((prog, seg), []).append((ip, fn))
    for name, prog, seg, at, _ in rows(fixes):
        entries = sorted(bodies.get((prog, seg), []))
        nearest = max((ip for ip, _ in entries if ip <= at), default=0)
        for ip, fn in entries:
            length = size.get((prog.split(".")[0], seg, ip)) or (at + 1 - ip if ip == nearest else 0)
            if ip == at or (name, fn) in REVIEWED or any(a <= at < b for a, b in known.get(fn, [])):
                continue
            if ip < at < ip + length or reach.runs(fn, at):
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

    def test_the_census_size_is_not_trusted(self):
        fix = '{ "D1", "A.EXE", A_1, 0x0000, 0x0032, f, "x" },'
        body = ('static int tail(machine_t *m)\n{\n    XB(%d, 0x0030);\n    return 1;\n}\n'
                'static int main_(machine_t *m)\n{\n    return tail(m);\n}\n{ "matched", "A.EXE", A_1, 0x0000, 0x0010, main_, "m", 1 },')
        size = {("A", 0, 0x10): 4}
        self.assertEqual(unguarded(fix, body % 2, size), [("D1", "A.EXE", "0032", "main_")])
        self.assertEqual(unguarded(fix.replace("0x0032", "0x0036"), body % 1, size), [])


if __name__ == "__main__":
    unittest.main()
