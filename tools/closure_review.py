#!/usr/bin/env python3
"""closure_review.py - enumerate every entry mechanism the P2 inventory must close (docs/closure-review.md).

    py -I tools/closure_review.py --data D:/GOG/F-117A --census D:/f117-gate/census.tsv
                                  --route-cover D:/f117-gate/route-cover-20261020b --out DIR

Read-only. Needs the unpacked images (recompiler/modules.py; set F117R_CPU_DLL to a copy of
f117cpu_api.dll when build/ has none). Writes DIR/sites.tsv (one row per site, with the mechanical
evidence) and DIR/summary.txt. The verdicts in docs/closure-review.md are this listing plus the
hand-checked notes in REVIEWED below; a site the script finds that REVIEWED does not name is
reported as `unresolved` with its reason; a stale REVIEWED key fails the run.

Known code is every instruction decoded from an inventory source, with its real code segment:
  - the module's declared entries and every validated route-capture instruction, walked under near
    and far control flow (recompiler/discover.py, heuristics off: no gap or prologue guesses);
  - census row entries, docs/census-code.tsv entries and non-data docs/reference-reviewed.tsv entries.
Encoded reviewed bytes are included in the inventory, but are not decoded and walked by this tool.
Inventory bytes are those sources' byte ranges (census rows, executed bytes, reviewed static, encoded
rows, reference entries, dead tables); a target is `in` when it starts an instruction of known code
inside them.

Sites, per module:
  ind-mem / ind-reg   FF /2 /3 /4 /5 (near and far, memory and register forms)
  retf-dispatch       RET/RETF/IRET straight after a PUSH (a pushed address used as a jump)
  vector-set          INT 21h with AH=25h; MOV to [0000:4n] through a segment register loaded with 0
  vector-get          INT 21h with AH=35h (the old handler a chain far-jump reaches)
  mouse-callback      INT 33h with AX=000Ch / 0014h
  cs-write            a store through a CS override, or through ES/DS/SS loaded from CS (PUSH CS; POP r /
                      MOV r,CS), and REP MOVS/STOS with ES from CS: writes into a code segment
  slot-table          runs of EA 0000:0000 entry slots (filled by the segment binder at start-up)
  changed-capture     a route capture whose bytes differ from the image (run-time modified code)
"""
import argparse
import collections
import glob
import hashlib
import json
import os
import re
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(ROOT, "recompiler"))

import census_classify as cc  # noqa: E402
import progress  # noqa: E402
from discover import Discovery  # noqa: E402
from x86dec import (DecodeError, K_CALLIND, K_INVALID, K_JMPIND, K_RET, S_CS, S_DS, S_ES, S_SS,  # noqa: E402
                    decode)

SEGREG = {0: "ES", 1: "CS", 2: "SS", 3: "DS"}


def load(data_dir):
    from modules import load_all
    return {progress.module_key(m.name): m for m in load_all(data_dir)}


def route_starts(route_dir, mods):
    """Accepted capture instructions {(module): {(seg, ip)}} and the changed ones, by the rules of
    census_classify.route_instructions (identity, image bytes outside relocations, bound slots and
    reviewed runtime jumps)."""
    rj = cc.read_runtime_jumps(mods)
    slots = {n: cc.slot_bytes(m.image) for n, m in mods.items()}
    reloc = {n: m.reloc_bytes() for n, m in mods.items()}
    records = collections.defaultdict(set)
    for path in sorted(glob.glob(os.path.join(route_dir, "*.cov"))):
        route = os.path.basename(path)[:-4]
        with open(path, encoding="utf-8") as source:
            for line in source:
                if not line.strip() or line.startswith("#"):
                    continue
                a = line.split()
                records[(progress.module_key(a[0]), int(a[1], 16), int(a[2], 16), int(a[3], 16),
                         bytes.fromhex(a[4]))].add(route)
    ok, changed = collections.defaultdict(set), []
    for (name, h, seg, ip, raw), routes in sorted(records.items()):
        mod = mods.get(name)
        if mod is None or mod.file_hash != h:
            changed.append((name, seg, ip, raw, "identity", routes))
            continue
        off = mod.off(seg, ip)
        try:
            ins = decode(mod.image, off, ip)
        except DecodeError:
            ins = None
        if ins is None or ins.kind == K_INVALID or off + ins.length > len(mod.image):
            changed.append((name, seg, ip, raw, "decode", routes))
            continue
        bound = mod.image[off:off + 5] == cc.SLOT and off in slots[name] and raw[0] == 0xEA
        reviewed = (name, seg, ip) in rj and mod.image[off:off + 5] == cc.SLOT and raw[0] == 0xEA
        if not (bound or reviewed) and any(mod.image[off + k] != raw[k] for k in range(min(4, ins.length))
                                           if off + k not in reloc[name]):
            changed.append((name, seg, ip, raw, "changed", routes))
            continue
        ok[name].add((seg, ip))
    return ok, changed


def inventory(mods, census, data_dir, starts):
    """{module: set of linear bytes} for every inventory source, and the seeds of known code."""
    inv, data_like, seeds = collections.defaultdict(set), collections.defaultdict(set), collections.defaultdict(list)
    for module, pairs in starts.items():
        mod = mods[module]
        for seg, ip in pairs:
            ins = decode(mod.image, mod.off(seg, ip), ip)
            inv[module].update(range(seg * 16 + ip, seg * 16 + ip + ins.length))
    rows = cc.load_rows(census)
    for module, linear, size in rows:
        inv[module].update(range(linear, linear + size))
        if size:                    # a zero-byte row is an entry the census walk could not decode: listed, not seeded
            seeds[module].append((linear, "census"))
    static = cc.reviewed_code_bytes(mods)
    for module, span in static.items():
        inv[module] |= span
    with open(cc.CODE_TABLE, encoding="utf-8") as source:
        for line in source:
            if line.strip() and not line.startswith("#"):
                f = line.split("\t")
                seeds[f[0]].append((int(f[1], 16) * 16 + int(f[2], 16), "census-code", int(f[1], 16)))
    from encoded_code import reviewed_bytes
    for module, span in reviewed_bytes(mods, data_dir, os.path.join(ROOT, "docs", "census-encoded-code.json"),
                                       static).items():
        inv[module] |= span
    for e in cc.read_reference_reviewed():
        span = range(e["start"], e["start"] + e["bytes"])
        if e["status"] == "data":
            data_like[e["module"]].update(span)
        else:
            inv[e["module"]].update(span)
            seeds[e["module"]].append((e["start"], "reference"))
    for module, span in cc.read_data_table().items():
        data_like[module] |= span
    executed = {m: set() for m in inv}
    for module, pairs in starts.items():
        mod = mods[module]
        for seg, ip in pairs:
            executed[module].update(range(seg * 16 + ip, seg * 16 + ip + decode(mod.image, mod.off(seg, ip), ip).length))
    for module in list(inv):            # data a person has read is not code, unless a route executed it
        inv[module] -= data_like[module] - executed.get(module, set())
        seeds[module] = [s for s in seeds[module] if s[0] not in data_like[module] or s[0] in executed[module]]
    dead = cc.read_dead_ranges()
    return rows, inv, data_like, dead, seeds


class Known:
    """Known code of one module: Discovery from entries, captures and inventory seeds, no heuristics. add() seeds
    further targets (resolved indirect targets, installed handlers) and walks them."""

    def __init__(self, mod, starts, seeds):
        self.m = mod
        d = Discovery(mod, log=lambda *a: None)
        d.run(coverage=sorted(starts), heuristics=False)
        self.d = d
        self.segs = sorted(set(d.code_segs) | {s for s, _ in starts})
        self.add([(item[2] if len(item) > 2 else None, item[0], item[1]) for item in seeds])

    def add(self, items):
        """items: (seg or None, linear, why). Returns the number of new instructions."""
        before = len(self.d.owner)
        for seg, linear, why in items:
            if seg is None:
                seg = self.seg_for(linear)
            if seg is None:
                continue
            ip = linear - seg * 16
            if 0 <= ip <= 0xFFFF:
                self.d.add_seed(seg, ip, why)
        self.d.drain()
        self.insns = {}             # linear -> (seg, ip, ins), first spelling wins
        for (seg, ip), r in sorted(self.d.owner.items()):
            self.insns.setdefault(seg * 16 + ip, (seg, ip, r.insns[ip]))
        return len(self.d.owner) - before

    def seg_for(self, linear):
        return max((s for s in self.segs if s * 16 <= linear and linear - s * 16 <= 0xFFFF), default=None)


def word(mod, seg, ip):
    o = mod.off(seg, ip)
    if 0 <= o and o + 2 <= len(mod.image):
        return struct.unpack("<H", mod.image[o:o + 2])[0]
    return None


# ---- instruction semantics (capstone gives operand access; x86dec gives the project's lengths) -------------------

_CS = None


def cs_insn(ins):
    global _CS
    import capstone
    if _CS is None:
        _CS = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_16)
        _CS.detail = True
    got = list(_CS.disasm(bytes(ins.raw), ins.ip))
    return got[0] if got and got[0].size == ins.length else None


def text(ins):
    c = cs_insn(ins)
    return ("%s %s" % (c.mnemonic, c.op_str)).strip() if c else ins.raw.hex()


def direct_mem(ins):
    """(offset, segment register name or None, width) of a [disp16] operand (mod 0 rm 6, or A0-A3 moffs)."""
    if ins.op in (0xA0, 0xA1, 0xA2, 0xA3):
        return ins.imm, SEGREG.get(ins.seg_ovr, "DS"), 1 + (ins.op & 1)
    m = ins.modrm
    if m is not None and not m.is_reg and m.mod == 0 and m.rm == 6:
        return m.disp, SEGREG.get(ins.seg_ovr, "DS"), None
    return None


def writes_memory(ins):
    """True when the instruction writes its modrm/moffs memory operand."""
    import capstone
    from capstone import x86 as X
    c = cs_insn(ins)
    if c is None:
        return False
    if ins.op in (0xA2, 0xA3):
        return True
    for o in c.operands:
        if o.type == X.X86_OP_MEM and (o.access & capstone.CS_AC_WRITE):
            return True
    return False


class Module:
    """Known code of one module in linear order, with helpers for cells, writers and look-backs."""

    def __init__(self, name, mod, known, inv):
        self.name, self.m, self.k, self.inv = name, mod, known, inv
        self.lins = sorted(known.insns)
        self.index = {lin: i for i, lin in enumerate(self.lins)}
        self.ds = known.d.dgroup if mod.kind == "exe" else None
        self.starts = set(known.insns)
        self._writers = None

    def ins(self, lin):
        return self.k.insns[lin]

    def back(self, lin, n=8):
        """Up to n preceding instructions in linear order that fall through into each other."""
        out, i = [], self.index[lin]
        cur = lin
        while i > 0 and len(out) < n:
            p = self.lins[i - 1]
            s, ip, pi = self.k.insns[p]
            if p + pi.length != cur:
                break
            out.append((p, s, ip, pi))
            cur, i = p, i - 1
        return out

    def seg_value(self, seg_name, seg):
        if seg_name == "CS":
            return seg
        if seg_name in ("DS", "SS"):
            return self.ds
        return None

    def writers(self):
        """{offset: [(lin, seg, ip, ins, segname)]} of every known instruction writing a [disp16] operand."""
        if self._writers is None:
            w = collections.defaultdict(list)
            for lin in self.lins:
                seg, ip, ins = self.k.insns[lin]
                d = direct_mem(ins)
                if d and writes_memory(ins):
                    w[d[0]].append((lin, seg, ip, ins, d[1]))
                    if (ins.op & 1) or ins.op in (0x8C, 0x8F, 0xC7, 0xA3) or ins.op in (0xC4, 0xC5):
                        w[(d[0] + 1) & 0xFFFF].append((lin, seg, ip, ins, d[1]))
            self._writers = w
        return self._writers

    def address_taken(self, off):
        """Known instructions with a 16-bit immediate equal to the cell offset (MOV reg/mem, PUSH, arithmetic)."""
        out = []
        for lin in self.lins:
            seg, ip, ins = self.k.insns[lin]
            if ins.imm_size == 2 and ins.imm == off and ins.op not in (0xE8, 0xE9, 0x9A, 0xEA):
                out.append((lin, seg, ip, ins))
            elif ins.op == 0x8D and ins.modrm and ins.modrm.mod == 0 and ins.modrm.rm == 6 and ins.modrm.disp == off:
                out.append((lin, seg, ip, ins))
        return out

    def static_word(self, seg, off):
        if seg is None:
            return None
        o = self.m.off(seg, off)
        if 0 <= o and o + 2 <= len(self.m.image):
            return struct.unpack("<H", self.m.image[o:o + 2])[0], (o in self.m.relocs)
        return None

    def value_written(self, lin):
        """What a writer stores: ('imm', v), ('cs', seg), ('oldvec', ah35 int), or ('computed', text)."""
        seg, ip, ins = self.k.insns[lin]
        if ins.op in (0xC7, 0xC6):
            return ("imm", ins.imm)
        if ins.op == 0x8C and ins.modrm.reg == 1:
            return ("cs", seg)
        src = None
        if ins.op in (0x89, 0x88):
            src = ins.modrm.reg
        elif ins.op in (0xA3, 0xA2):
            src = 0
        elif ins.op == 0x8C:
            sreg = ins.modrm.reg
            for p, s, pip, pi in self.back(lin):
                if pi.op == 0xCD and pi.imm == 0x21:
                    ah = self.ah_before(p)
                    if ah == 0x35:
                        return ("oldvec", self.al_before(p))
                    break
                if pi.op == 0x0E and sreg in (0, 3):   # push cs ... pop es/ds
                    return ("cs", s)
            return ("computed", text(ins))
        if src is not None:
            for p, s, pip, pi in self.back(lin):
                if pi.op == 0xB8 + src:
                    return ("imm", pi.imm) if (self.m.off(s, pip) + 1) not in self.m.relocs else ("seg", pi.imm)
                if pi.op == 0x8C and pi.modrm.is_reg and pi.modrm.rm == src and pi.modrm.reg == 1:
                    return ("cs", s)
                if pi.op == 0xCD and pi.imm == 0x21 and src == 3 and self.ah_before(p) == 0x35:
                    return ("oldvec", self.al_before(p))
                if self.sets_reg(pi, src):
                    break
        return ("computed", text(ins))

    @staticmethod
    def sets_reg(ins, r):
        c = cs_insn(ins)
        if c is None:
            return True
        try:
            _read, written = c.regs_access()
        except Exception:
            return True
        names = {0: ("ax", "al", "ah"), 1: ("cx", "cl", "ch"), 2: ("dx", "dl", "dh"), 3: ("bx", "bl", "bh"),
                 4: ("sp",), 5: ("bp",), 6: ("si",), 7: ("di",)}[r]
        if 0x70 <= ins.op <= 0x7F or ins.op == 0xE3:   # a conditional jump (JCXZ included) writes no register: the fall-through path keeps the value
            return False
        return any(c.reg_name(x) in names for x in written) or ins.op in (0xCD, 0xE8, 0x9A) or ins.kind != "normal"

    def ah_before(self, lin):
        for p, s, ip, pi in self.back(lin, 6):
            if pi.op == 0xB0:
                continue
            if pi.op == 0xB4:
                return pi.imm
            if pi.op == 0xB8:
                return pi.imm >> 8
            if self.sets_reg(pi, 0):
                return None
        return None

    def al_before(self, lin):
        for p, s, ip, pi in self.back(lin, 6):
            if pi.op == 0xB4:
                continue
            if pi.op == 0xB0:
                return pi.imm
            if pi.op == 0xB8:
                return pi.imm & 0xFF
            if self.sets_reg(pi, 0):
                return None
        return None


# ---- indirect transfer analysis -------------------------------------------------------------------------------------

REGS16 = ("ax", "cx", "dx", "bx", "sp", "bp", "si", "di")


def describe_cell(M, seg, off, segname, far):
    """Static value and writers of a [disp16] pointer cell. Returns (evidence text, value list or None)."""
    base = M.seg_value(segname, seg)
    words = [off] + ([(off + 2) & 0xFFFF] if far else [])
    ev, values = [], []
    known = True
    for k, w in enumerate(words):
        st = M.static_word(base, w)
        part = "seg" if k else "off"
        if st is None:
            ev.append("%s %s:%04X static ?" % (part, segname, w))
            known = False
            vals = []
        else:
            ev.append("%s %s:%04X static %04X%s" % (part, segname, w, st[0], " (reloc)" if st[1] else ""))
            vals = [("static", st[0])]
        for lin, s, ip, ins, sn in M.writers().get(w, []):
            d = direct_mem(ins)
            if d[0] != w:          # a word write that starts one byte below
                pass
            v = M.value_written(lin)
            ev.append("  writer %04X:%04X %s [%s:] -> %s" % (s, ip, text(ins), sn, "%s %s" % (v[0], v[1] if not isinstance(v[1], int) else "%04X" % v[1])))
            vals.append(v)
            if v[0] == "computed":
                known = False
        taken = [a for a in M.address_taken(w) if not (direct_mem(a[3]) and direct_mem(a[3])[0] == w)]
        if taken:
            ev.append("  address-taken %s" % ", ".join("%04X:%04X %s" % (a[1], a[2], text(a[3])) for a in taken[:6]))
        values.append(vals)
    return ev, values, known


def reg_source(M, lin, r):
    """The instruction that last set register r before lin in straight-line code, or None."""
    for p, s, ip, pi in M.back(lin, 12):
        if M.sets_reg(pi, r):
            return p, s, ip, pi
    return None


def table_bound(M, lin, r):
    """The highest index the dispatch can reach, from the nearest compare of the index register r (or AX before an XCHG) in the straight-line code
    before lin that is followed by the guarding JA / JAE / JG / JGE (its bound is the guard: JA skips above n, JAE at n or above); failing that, the
    nearest compare of any kind."""
    first = None
    for p, s, ip, pi in M.back(lin, 10):
        n = None
        if pi.op in (0x81, 0x83) and pi.modrm and pi.modrm.is_reg and pi.modrm.reg == 7 and pi.modrm.rm == r:
            n = pi.imm if pi.op == 0x81 else (pi.imm - 256 if pi.imm >= 0x80 else pi.imm)
        elif pi.op == 0x3D and r == 0:
            n = pi.imm
        elif pi.op in (0x80,) and pi.modrm and pi.modrm.is_reg and pi.modrm.reg == 7 and (pi.modrm.rm & 3) == r:
            n = pi.imm
        elif pi.op == 0x3C and r == 0:
            n = pi.imm
        if n is None:
            continue
        if first is None:
            first = (n, "%04X:%04X %s" % (s, ip, text(pi)))
        nx = M.k.insns.get(p + pi.length)
        if nx and nx[2].op in (0x77, 0x7F):
            return n, "%04X:%04X %s / ja" % (s, ip, text(pi))
        if nx and nx[2].op in (0x73, 0x7D):
            return n - 1, "%04X:%04X %s / jae" % (s, ip, text(pi))
    return first if first else (None, None)


def seg_from_cs(M, lin, sreg):
    """True when segment register sreg (0 ES, 3 DS, 2 SS) holds CS at lin: PUSH CS / POP sreg, or MOV r,CS ...
    MOV sreg,r, in the straight-line code before lin."""
    for p, s, ip, pi in M.back(lin, 16):
        if pi.op == 0x8E and pi.modrm.reg == sreg:
            if not pi.modrm.is_reg:
                return False
            src = reg_source(M, p, pi.modrm.rm)
            return bool(src and src[3].op == 0x8C and src[3].modrm.is_reg and src[3].modrm.reg == 1)
        if pi.op in (0x07, 0x1F, 0x17) and {0x07: 0, 0x1F: 3, 0x17: 2}[pi.op] == sreg:
            prev = M.back(p, 1)
            return bool(prev and prev[0][3].op == 0x0E)
        if (pi.op == 0xC4 and sreg == 0) or (pi.op == 0xC5 and sreg == 3):
            return False
    return False


def seg_value_at(M, lin, sreg):
    """The module segment sreg holds at lin when straight-line code shows it: CS, or a relocated immediate."""
    if seg_from_cs(M, lin, sreg):
        return M.ins(lin)[0]
    for p, s, ip, pi in M.back(lin, 16):
        if pi.op == 0x8E and pi.modrm.reg == sreg:
            if not pi.modrm.is_reg:
                return None
            src = reg_source(M, p, pi.modrm.rm)
            if src and 0xB8 <= src[3].op <= 0xBF and (M.m.off(src[1], src[2]) + 1) in M.m.relocs:
                return src[3].imm
            return None
        if pi.op in (0x07, 0x1F, 0x17) and {0x07: 0, 0x1F: 3, 0x17: 2}[pi.op] == sreg:
            return None
        if (pi.op == 0xC4 and sreg == 0) or (pi.op == 0xC5 and sreg == 3):
            return None
    return None


def seg_is_zero(M, lin, sreg):
    """True when sreg was loaded with zero (XOR r,r or MOV r,0 then MOV sreg,r) in the straight-line code."""
    for p, s, ip, pi in M.back(lin, 16):
        if pi.op == 0x8E and pi.modrm.reg == sreg:
            if not pi.modrm.is_reg:
                return False
            src = reg_source(M, p, pi.modrm.rm)
            if not src:
                return False
            si = src[3]
            if 0xB8 <= si.op <= 0xBF and si.imm == 0 and (M.m.off(src[1], src[2]) + 1) not in M.m.relocs:
                return True
            return si.op in (0x31, 0x33, 0x29, 0x2B) and si.modrm.is_reg and si.modrm.reg == si.modrm.rm
        if pi.op in (0x07, 0x1F, 0x17) and {0x07: 0, 0x1F: 3, 0x17: 2}[pi.op] == sreg:
            return False
        if (pi.op == 0xC4 and sreg == 0) or (pi.op == 0xC5 and sreg == 3):
            return False
    return False


# ---- target resolution ------------------------------------------------------------------------------------------------
# A target is ('code', seg, ip), ('null', why), ('external', why) or ('unknown', why).


def cell_targets(M, seg, d, far, values):
    """Targets of a pointer cell from its static value and writer values (describe_cell). A null target counts
    only when nothing writes the word; whether the call is guarded is shown by guard()."""
    offs = values[0]
    off_written = any(v[0] != "static" for v in offs)
    out = []
    if not far:
        for v in offs:
            if v[0] == "static":
                out.append(("null", "static 0") if v[1] == 0 else ("code", seg, v[1]))
            elif v[0] == "imm":
                out.append(("code", seg, v[1]))
            elif v[0] == "oldvec":
                out.append(("external", "old INT %02Xh vector" % v[1] if v[1] is not None else "old vector"))
            else:
                out.append(("unknown", v[1]))
        return out
    segs = []
    for v in values[1]:
        if v[0] == "static":
            st = M.static_word(M.seg_value(d[1], seg), (d[0] + 2) & 0xFFFF)
            if st and st[1]:
                segs.append(("seg", v[1]))
            elif v[1] == 0:
                segs.append(("null", 0))
            else:
                segs.append(("unknown", "unrelocated segment %04X" % v[1]))
        elif v[0] in ("cs", "seg"):
            segs.append(("seg", v[1]))
        elif v[0] == "oldvec":
            segs.append(("external", "old INT %02Xh vector" % v[1] if v[1] is not None else "old vector"))
        else:
            segs.append(("unknown", v[1]))
    for o in offs:
        for sg in segs:
            if o[0] == "oldvec" or sg[0] == "external":
                out.append(("external", sg[1] if sg[0] == "external" else "old vector"))
            elif o[0] == "static" and o[1] == 0 and not off_written:
                out.append(("null", "offset word static 0, never written"))
            elif sg[0] == "null":
                out.append(("null", "segment word static 0") if o[0] == "static" else ("unknown", "offset written, segment 0"))
            elif o[0] in ("static", "imm") and sg[0] == "seg":
                out.append(("code", sg[1], o[1]))
            else:
                out.append(("unknown", "%s / %s" % (o[1], sg[1])))
    return out


def vector_targets(M, lin):
    """INT 21h AH=25h: DS:DX when DX is an immediate and DS holds CS; a restore from a saved cell is external."""
    seg, ip, ins = M.ins(lin)
    dx = reg_source(M, lin, 2)
    if dx is None:
        return [("unknown", "DX not set in straight-line code")]
    di = dx[3]
    ds = seg_value_at(M, lin, 3)
    if di.op == 0xBA and ds is not None:
        return [("code", ds, di.imm)]
    if di.op == 0xC5:                       # lds dx, [cell]: restoring a vector saved by AH=35h
        d = direct_mem(di)
        if d is None:
            return [("unknown", "DS:DX from %s" % text(di))]
        vals = [M.value_written(w[0]) for k in (0, 2) for w in M.writers().get((d[0] + k) & 0xFFFF, [])]
        if not vals:
            base = M.seg_value(d[1], seg)
            off, sg = M.static_word(base, d[0]), M.static_word(base, (d[0] + 2) & 0xFFFF)
            if off and sg and sg[1]:
                return [("code", sg[0], off[0])]
            gd = never_set_flag_guard(M, lin)
            if gd:
                return [("external", "dead restore: %s" % gd)]
            return [("unknown", "DS:DX from %s, static %s:%s, never written" % (
                text(di), "%04X" % sg[0] if sg else "?", "%04X" % off[0] if off else "?"))]
        if vals and all(v[0] == "oldvec" for v in vals):
            return [("external", "restores the vector saved by INT 21h AH=35h (%s)" % text(di))]
        ws = [w for k in (0, 2) for w in M.writers().get((d[0] + k) & 0xFFFF, [])]
        if ws and all(vec_read_source(M, w[0]) for w in ws):
            return [("external", "restores the vector saved from the vector table (%s; every writer stores a word read from the vector table)" % text(di))]
        return [("unknown", "DS:DX from %s, writers %s" % (text(di), sorted(set(v[0] for v in vals))))]
    if di.op == 0x8B:                       # mov dx,[cell] with DS from mov ax,[cell2] / mov ds,ax: the saved vector words
        d = direct_mem(di)
        dsrc = None
        for p, s_, ip_, pi in M.back(lin, 12):
            if pi.op == 0x8E and pi.modrm.reg == 3 and pi.modrm.is_reg:
                dsrc = reg_source(M, p, pi.modrm.rm)
                break
        d2 = direct_mem(dsrc[3]) if dsrc and dsrc[3].op in (0x8B, 0xA1) else None
        if d and d2:
            ws = [w for c_ in (d[0], d2[0]) for w in M.writers().get(c_, [])]
            if ws and all(vec_read_source(M, w[0]) for w in ws):
                return [("external", "restores the vector saved from the vector table (cells %04X and %04X: every writer stores a word read from the vector table)" % (d2[0], d[0]))]
    if di.op == 0xBA:
        return [("unknown", "DX=%04X with DS not shown to be CS" % di.imm)]
    return [("unknown", "DX from %s" % text(di))]


def ivt_reader(M, entry, seg):
    """True when the near routine at seg:entry reads a vector-table pair into BX:AX: within 12 straight-line instructions of its entry
    it loads BX from [SI] and AX from [SI+2] with DS zero, and returns."""
    lin = seg * 16 + entry
    cur, loads = lin, set()
    for _ in range(12):
        if cur not in M.k.insns:
            return False
        s_, ip, pi = M.k.insns[cur]
        if pi.kind == K_RET:
            return loads == {0, 3}
        if pi.op == 0x8B and pi.modrm and not pi.modrm.is_reg and pi.modrm.rm == 4 and pi.modrm.mod in (0, 1) and pi.modrm.reg in (0, 3)                 and seg_is_zero(M, cur, 3):
            loads.add(pi.modrm.reg)
        elif pi.kind != "normal" and pi.op not in (0x1F,):
            return False
        cur += pi.length
    return False


def vec_read_source(M, lin):
    """True when the store at lin writes a register last loaded from the vector table (a [disp] below 400h with DS/ES zero, or
    ES:[bx] / ES:[bx+2] with ES zero): a saved vector."""
    seg, ip, ins = M.ins(lin)
    src = ins.modrm.reg if ins.op == 0x89 else (0 if ins.op == 0xA3 else None)
    if src is None:
        return False
    r = reg_source(M, lin, src)
    if r is not None and r[3].op == 0xE8 and src in (0, 3):
        return ivt_reader(M, r[3].target, r[1])
    if r is None or r[3].op not in (0x8B, 0xA1) or r[3].modrm is None and r[3].op != 0xA1:
        return False
    li = r[3]
    d = direct_mem(li)
    sreg = li.seg_ovr if li.seg_ovr >= 0 else 3
    if d and d[0] < 0x400 and sreg in (0, 3) and seg_is_zero(M, r[0], sreg):
        return True
    m = li.modrm
    return bool(m is not None and not m.is_reg and m.rm in (4, 5, 7) and sreg in (0, 3) and seg_is_zero(M, r[0], sreg))


def never_set_flag_guard(M, lin):
    """The text of a guard when the code before lin is CMP byte [flag],0 / JE past lin and the flag cell is static 0 with no writer and no address taken
    (the guarded block is dead), else None."""
    seg = M.ins(lin)[0]
    for p, s_, ip, pi in M.back(lin, 14):
        if pi.op == 0x80 and pi.modrm and not pi.modrm.is_reg and pi.modrm.reg == 7 and pi.imm == 0 and direct_mem(pi):
            nxt = M.k.insns.get(p + pi.length)
            if not nxt or nxt[2].op != 0x74 or nxt[2].target <= M.ins(lin)[1]:
                return None
            f = direct_mem(pi)[0]
            st = M.static_word(M.seg_value("DS", seg), f)
            if M.writers().get(f) or M.address_taken(f) or not st or st[0] & 0xFF:
                return None
            return "guard cmp byte [%04X],0 / je at %04X:%04X: the flag is static 0 and nothing writes or addresses it" % (f, s_, ip)
    return None


def ivt_targets(M, lin):
    """A direct vector-table store: the segment half is CS or a relocated segment; the offset half is an immediate or LEA
    (a handler, which must be inventoried code), a register restored from a cell that only saves vector-table words, or a
    word popped after the same operand was pushed earlier in the routine."""
    seg, ip, ins = M.ins(lin)
    if ins.op == 0x8C and ins.modrm.reg == 1:
        return [("external", "segment half: CS, the handler's own code segment")]
    if ins.op == 0xC7:
        end = M.m.off(seg, ip) + ins.length - 2
        if end in M.m.relocs:
            return [("external", "segment half: relocated segment word %04X (the module's code segment)" % ins.imm)]
        return None
    if ins.op == 0x8F:
        m = ins.modrm
        for p in reversed(M.lins[max(0, M.index[lin] - 60):M.index[lin]]):
            ps, pip, pi = M.k.insns[p]
            if pi.op == 0xFF and pi.modrm is not None and pi.modrm.reg == 6 and not pi.modrm.is_reg and                     (pi.modrm.mod, pi.modrm.rm, pi.modrm.disp, pi.seg_ovr) == (m.mod, m.rm, m.disp, ins.seg_ovr):
                return [("external", "restores the vector word pushed at %04X:%04X (%s)" % (ps, pip, text(pi)))]
        return None
    src = ins.modrm.reg if ins.op == 0x89 else (0 if ins.op == 0xA3 else None)
    if src is None:
        return None
    r = reg_source(M, lin, src)
    if r is None:
        return None
    pi = r[3]
    if 0xB8 <= pi.op <= 0xBF:
        if (M.m.off(r[1], r[2]) + 1) in M.m.relocs:
            return [("external", "segment half: relocated segment word %04X (the module's code segment)" % pi.imm)]
        return [("code", seg, pi.imm)]
    if pi.op == 0x8D and pi.modrm is not None and pi.modrm.mod == 0 and pi.modrm.rm == 6:
        return [("code", seg, pi.modrm.disp)]
    if pi.op == 0x8C and pi.modrm.is_reg and pi.modrm.reg == 1:
        return [("external", "segment half: CS")]
    if pi.op in (0x8B, 0xA1):
        d = direct_mem(pi)
        if d:
            ws = M.writers().get(d[0], [])
            if ws and all(vec_read_source(M, w[0]) for w in ws if w[0] != lin):
                return [("external", "restores the vector saved in the cell %04X (every writer stores a word read from the vector table: %s)" % (
                    d[0], ", ".join("%04X:%04X" % (w[1], w[2]) for w in ws)))]
    return None


def table_targets(M, lin, ins):
    """jmp/call word [CS:] [bx+disp] with a bound found: the table words (index already doubled by the code)."""
    seg = M.ins(lin)[0]
    m = ins.modrm
    r = {7: 3, 4: 6, 5: 7}.get(m.rm)
    if r is None or m.mod != 2 or ins.modrm.reg not in (2, 4):
        return None, "not a word table form"
    tseg = seg if ins.seg_ovr == S_CS else M.seg_value(SEGREG.get(ins.seg_ovr, "DS"), seg)
    if tseg is None and ins.seg_ovr < 0 and seg_from_cs(M, lin, 3):
        tseg = seg                         # DS holds CS (MOV AX,CS / MOV DS,AX in the driver overlays)
    n, why = table_bound(M, lin, r)
    if n is None:                          # the bound is on AX when the index moved over by XCHG BX,AX / MOV r,AX before the doubling
        for p, s_, ip_, pi in M.back(lin, 10):
            if pi.op == 0x90 + r or (pi.op == 0x8B and pi.modrm and pi.modrm.is_reg and pi.modrm.rm == 0 and pi.modrm.reg == r):
                n, why = table_bound(M, p, 0)
                break
    if n is None or tseg is None or n < 0 or n > 127:
        return None, "no bound found"
    out = []
    for k in range(n + 1):
        w = M.static_word(tseg, (m.disp + 2 * k) & 0xFFFF)
        if w is None:
            return None, "table outside image"
        out.append(("code", seg, w[0]))
    return out, "%d entries at %04X:%04X, bound %s" % (n + 1, tseg, m.disp, why)


def guard(M, lin, off):
    """A zero test of the cell word before the site: CMP [off],0 or MOV CX,[off] ... JCXZ, in the 24 instructions
    before it."""
    i = M.index[lin]
    for p in M.lins[max(0, i - 24):i]:
        s, ip, pi = M.k.insns[p]
        d = direct_mem(pi)
        if d and d[0] == off and pi.op in (0x83, 0x81, 0x80) and pi.modrm.reg == 7 and pi.imm == 0:
            return "%04X:%04X %s" % (s, ip, text(pi))
        if d and d[0] == off and pi.op == 0x8B and pi.modrm.reg == 1:
            nxt = M.lins[M.index[p] + 1]
            if M.k.insns[nxt][2].op == 0xE3:
                return "%04X:%04X %s; jcxz" % (s, ip, text(pi))
    return None


def code_bytes_of(K):
    out = set()
    for lin, (s, ip, ins) in K.insns.items():
        out.update(range(lin, lin + ins.length))
    return out


def auto_verdict(site, inv, K, M, codeset):
    """closed when every target is inventoried code that starts a known instruction, an external (DOS/BIOS) vector,
    or a null pointer word nothing writes behind a zero test; else None (needs a reviewed entry)."""
    kind = site["kind"]
    if kind == "vector-get":
        return "closed", "reads a vector; no transfer"
    if kind == "cs-write":
        dm = site.get("operand")
        if dm is not None and not any((dm + k) in codeset for k in range(site.get("width", 2))):
            return "closed", "data-in-code: the operand %04X:%04X is no instruction byte of known code" % (site["seg"], dm - site["seg"] * 16)
        return None
    tg = site["targets"]
    if not tg:
        return None
    notes = []
    for t in tg:
        if t[0] == "code":
            lin = t[1] * 16 + t[2]
            if lin in K.insns and lin not in inv and K.insns[lin][2].kind == K_RET:
                notes.append("%04X:%04X bare RET" % (t[1], t[2]))      # a one-instruction body (reviewed in the flow gap list)
                continue
            if lin not in inv or lin not in K.insns:
                return None
            notes.append("%04X:%04X" % (t[1], t[2]))
        elif t[0] == "external":
            notes.append(t[1])
        elif t[0] == "null":
            g = site.get("guard")
            if not g:
                return None
            notes.append("null (%s; zero test %s)" % (t[1], g))
        else:
            return None
    return "closed", "; ".join(sorted(set(notes)))



# ---- C run-time idioms ---------------------------------------------------------------------------------------------------
INITTERM_BYTES = bytes.fromhex("3bf7730a4f4f8b0de3f6ffd1")   # CMP SI,DI / JAE end / DEC DI / DEC DI / MOV CX,[DI] / JCXZ next / CALL CX


FAR_INITTERM_BYTES = bytes.fromhex("3bf7730e83ef048b050b450274f2ff1d")   # CMP SI,DI / JAE end / SUB DI,4 / MOV AX,[DI] / OR AX,[DI+2] / JE next / CALL FAR [DI]


def stack_stub_verdict(site, M):
    """The C library's int86 / intdos thunk: the routine assembles INT n / RETF on its own stack (MOV byte [bp+x],0CDh ... MOV byte [bp+y],0CBh), stores
    SS and LEA of that frame word into the far pointer [bp+d] and calls it. 'closed' when all five pieces are in the 60 instructions before the call."""
    ins = M.ins(site["lin"])[2]
    m = ins.modrm
    if ins.kind != K_CALLIND or m is None or m.is_reg or m.reg != 3 or m.rm != 6 or m.mod == 0:
        return None
    d = ((m.disp + 0x80) & 0xFF) - 0x80 if m.mod == 1 else m.disp
    if d >= 0:
        return None
    seen = set()
    pos_ = M.index[site["lin"]]
    window = []
    for k_ in range(pos_ - 1, max(0, pos_ - 80), -1):         # the 80 known instructions before the call by address (the two arms of the CB store are not contiguous)
        l_ = M.lins[k_]
        window.append((l_, M.k.insns[l_][0], M.k.insns[l_][1], M.k.insns[l_][2]))
    for p, s_, ip_, pi in window:
        pm = pi.modrm
        if pi.op == 0xC6 and pm and not pm.is_reg and pm.rm == 6 and pm.mod == 1 and pi.imm in (0xCD, 0xCB):
            seen.add(pi.imm)
        elif pi.op == 0x8C and pm and not pm.is_reg and pm.reg == 2 and pm.rm == 6 and pm.mod == 1 and ((pm.disp + 0x80) & 0xFF) - 0x80 == d + 2:
            seen.add("ss")
        elif pi.op == 0x8D and pm and not pm.is_reg and pm.rm == 6 and pm.mod == 1:
            seen.add("lea")
        elif pi.op == 0x89 and pm and not pm.is_reg and pm.rm == 6 and pm.mod == 1 and pm.reg == 0 and ((pm.disp + 0x80) & 0xFF) - 0x80 == d:
            seen.add("ptr")
    if seen >= {0xCD, 0xCB, "ss", "lea", "ptr"}:
        return "closed", "int86 / intdos thunk: the target is the INT n / RETF stub the routine assembles on its own stack frame (MOV byte [bp+x],0CDh and 0CBh, SS and LEA stored into [bp%+d]): the transfer is the software interrupt n named by the caller's argument, a DOS/BIOS service" % d
    return None


def dead_far_cell_verdict(site, M):
    """A far call through the cell pair [O], [O+2] whose segment word is tested by MOV CX,[O+2] / JCXZ before the call, where the segment word is static 0
    and every writer of it (MOV [O+2],CS) lies behind CMP word [O],0 / JE and the offset word O is static 0, never written, never addressed: the segment
    stays 0, the JCXZ always skips the call."""
    if site.get("lin") is None:
        return None
    seg, ip, ins = M.ins(site["lin"])
    d = direct_mem(ins)
    if ins.kind != K_CALLIND or not d or ins.modrm.reg != 3:
        return None
    o, sg = d[0], (d[0] + 2) & 0xFFFF
    base = M.seg_value(d[1], seg)
    so, ss_ = M.static_word(base, o), M.static_word(base, sg)
    if not so or not ss_ or so[0] != 0 or ss_[0] != 0 or M.writers().get(o) or M.address_taken(o):
        return None
    jz = False
    for p, s_, ip_, pi in M.back(site["lin"], 8):
        if pi.op == 0xE3:
            prev = M.back(p, 1)
            dm = direct_mem(prev[0][3]) if prev else None
            jz = bool(prev and prev[0][3].op == 0x8B and dm and dm[0] == sg and prev[0][3].modrm.reg == 1)
            break
    if not jz:
        return None
    ws = M.writers().get(sg, [])
    if not ws:
        if M.address_taken(sg):
            return None
        return "closed", "dead far call: guarded by MOV CX,[%04X] / JCXZ; both words of the cell are static 0, never written and never addressed in the module, so the segment word stays 0 and the call never runs" % sg
    for w in ws:
        if w[3].op != 0x8C or w[3].modrm.reg != 1:
            return None
        okw = False
        for p, s_, ip_, pi in M.back(w[0], 6):
            nx = M.k.insns.get(p + pi.length)
            dm = direct_mem(pi)
            if pi.op in (0x81, 0x83) and pi.modrm and pi.modrm.reg == 7 and dm and dm[0] == o and pi.imm == 0 and nx and nx[2].op == 0x74 and nx[2].target > w[2]:
                okw = True
                break
        if not okw:
            return None
    return "closed", "dead far call: guarded by MOV CX,[%04X] / JCXZ; the segment word is static 0 and is only written (MOV [%04X],CS at %s) behind CMP word [%04X],0 / JE, and the offset word is static 0, never written and never addressed, so the call never runs" % (
        sg, sg, ", ".join("%04X:%04X" % (w[1], w[2]) for w in ws), o)


def cell_idiom_verdict(site, M):
    """Two cell idioms that are returns / chains, not computed transfers: (1) JMP [cell] / LJMP [cell] whose every writer is POP [cell] (the routine
    stashes its own return address and leaves through it, the stack-check and far-call helpers); (2) an LJMP / LCALL [cell] chain through the vector saved
    from the vector table: every writer of both words stores a register read from the vector table (a saved original handler)."""
    if site.get("lin") is None:
        return None
    seg, ip, ins = M.ins(site["lin"])
    d = direct_mem(ins)
    if not d or ins.kind not in (K_JMPIND, K_CALLIND):
        return None
    far = ins.modrm.reg in (3, 5)
    words = [d[0]] + ([(d[0] + 2) & 0xFFFF] if far else [])
    ws = [w for c_ in words for w in M.writers().get(c_, [])]
    if not ws:
        return None
    if all(w[3].op == 0x8F for w in ws) and ins.kind == K_JMPIND:
        return "closed", "returns through the address the routine POPped into [%04X]%s (%s): a RET-style transfer to the caller's continuation" % (
            d[0], " and [%04X]" % words[1] if far else "", ", ".join("%04X:%04X" % (w[1], w[2]) for w in ws))
    if far and all(vec_read_source(M, w[0]) for w in ws):
        return "closed", "chains to the original vector saved in [%04X]/[%04X]: every writer stores a word read from the vector table (%s)" % (
            words[0], words[1], ", ".join("%04X:%04X" % (w[1], w[2]) for w in ws))
    return None


def callback_arg_verdict(site, M, inv, K):
    """CALL near [BP+d] of a stacked argument, behind CMP word [BP+d],0 / JE: every near caller of the routine pushes, for that argument, either zero or an
    immediate (or a register loaded with one) naming an inventoried entry."""
    if site.get("lin") is None:
        return None
    seg, ip, ins = M.ins(site["lin"])
    m = ins.modrm
    if ins.kind != K_CALLIND or m is None or m.is_reg or m.reg != 2 or m.rm != 6 or m.mod != 1 or m.disp < 4 or m.disp >= 0x80 or m.disp & 1:
        return None
    idx = (m.disp - 4) // 2
    guarded = False
    for p, s_, ip_, pi in M.back(site["lin"], 4):
        nx = M.k.insns.get(p + pi.length)
        if pi.op == 0x83 and pi.modrm and not pi.modrm.is_reg and pi.modrm.rm == 6 and pi.modrm.mod == 1 and pi.modrm.disp == m.disp and pi.imm == 0 and nx and nx[2].op == 0x74:
            guarded = True
    if not guarded:
        return None
    entry = None
    pos = M.index[site["lin"]]
    for k in range(pos, max(0, pos - 400), -1):
        l = M.lins[k]
        i0 = M.k.insns[l][2]
        if i0.op == 0x55 and M.k.insns.get(l + 1) and M.k.insns[l + 1][2].op == 0x8B and M.k.insns[l + 1][2].modrm and M.k.insns[l + 1][2].modrm.is_reg and                 M.k.insns[l + 1][2].modrm.reg == 5 and M.k.insns[l + 1][2].modrm.rm == 4:
            entry = l
            break
        if i0.kind == K_RET and k < pos:
            return None
    if entry is None:
        return None
    eip = M.k.insns[entry][1]
    callers = [l for l in M.lins if M.ins(l)[2].kind == "call" and M.ins(l)[2].target == eip and M.ins(l)[0] == M.ins(entry)[0]]
    if not callers:
        return None
    parts = []
    for cl in callers:
        pushes = []
        for p, s_, ip_, pi in M.back(cl, 24):
            if 0x50 <= pi.op <= 0x57:
                pushes.append((p, 0x100 | (pi.op & 7)))
            elif pi.op in (0x68, 0x6A):
                pushes.append((p, pi.imm))
            elif pi.op == 0xFF and pi.modrm and pi.modrm.reg == 6:
                pushes.append((p, None))
            elif pi.kind != "normal" or pi.op in (0x83, 0x81) and pi.modrm and pi.modrm.is_reg and pi.modrm.rm == 4:
                break
        if len(pushes) <= idx:
            return None
        p, v = pushes[idx]
        if v is None:
            return None
        if v >= 0x100 and v < 0x108:
            src = reg_source(M, p, v & 7)
            if not src:
                return None
            si = src[3]
            if 0xB8 <= si.op <= 0xBF and si.op - 0xB8 == (v & 7):
                v = si.imm
            elif si.op in (0x31, 0x33, 0x29, 0x2B) and si.modrm and si.modrm.is_reg and si.modrm.reg == si.modrm.rm:
                v = 0
            else:
                return None
        if v != 0:
            lin = M.ins(cl)[0] * 16 + v
            if lin not in inv or lin not in K.insns:
                return None
        parts.append("%04X:%04X pushes %s" % (M.ins(cl)[0], M.ins(cl)[1], "0 (skipped by the test)" if v == 0 else "%04X" % v))
    return "closed", "optional callback argument [BP+%d] tested against zero before the call; every caller of the routine at %04X (%s) passes zero or an inventoried entry" % (m.disp, eip, "; ".join(parts))


def struct_callback_verdict(site, M, inv, K):
    """CALL near [BP+d] of a stacked argument, behind CMP word [BP+d],0 / JE: every near caller of the routine pushes, for that argument, either zero or an
    immediate (or a register loaded with one) naming an inventoried entry."""
    if site.get("lin") is None:
        return None
    seg, ip, ins = M.ins(site["lin"])
    m = ins.modrm
    if ins.kind != K_CALLIND or m is None or m.is_reg or m.reg != 2 or m.rm != 7 or m.mod != 0:
        return None
    bsrc = reg_source(M, site["lin"], 3)
    if not bsrc or bsrc[3].op != 0x8B or not bsrc[3].modrm or bsrc[3].modrm.rm != 6 or bsrc[3].modrm.mod != 1 or bsrc[3].modrm.disp < 4 or bsrc[3].modrm.disp >= 0x80 or bsrc[3].modrm.disp & 1:
        return None
    idx = (bsrc[3].modrm.disp - 4) // 2
    guarded = False
    for p, s_, ip_, pi in M.back(site["lin"], 4):
        nx = M.k.insns.get(p + pi.length)
        if pi.op == 0x83 and pi.modrm and not pi.modrm.is_reg and pi.modrm.rm == 7 and pi.modrm.mod == 0 and pi.imm == 0 and nx and nx[2].op == 0x74:
            guarded = True
    if not guarded:
        return None
    entry = None
    pos = M.index[site["lin"]]
    for k in range(pos, max(0, pos - 400), -1):
        l = M.lins[k]
        i0 = M.k.insns[l][2]
        if i0.op == 0x55 and M.k.insns.get(l + 1) and M.k.insns[l + 1][2].op == 0x8B and M.k.insns[l + 1][2].modrm and M.k.insns[l + 1][2].modrm.is_reg and                 M.k.insns[l + 1][2].modrm.reg == 5 and M.k.insns[l + 1][2].modrm.rm == 4:
            entry = l
            break
        if i0.kind == K_RET and k < pos:
            return None
    if entry is None:
        return None
    eip = M.k.insns[entry][1]
    callers = [l for l in M.lins if M.ins(l)[2].kind == "call" and M.ins(l)[2].target == eip and M.ins(l)[0] == M.ins(entry)[0]]
    if not callers:
        return None
    parts = []
    for cl in callers:
        pushes = []
        for p, s_, ip_, pi in M.back(cl, 24):
            if 0x50 <= pi.op <= 0x57:
                pushes.append((p, 0x100 | (pi.op & 7)))
            elif pi.op in (0x68, 0x6A):
                pushes.append((p, pi.imm))
            elif pi.op == 0xFF and pi.modrm and pi.modrm.reg == 6:
                pushes.append((p, None))
            elif pi.kind != "normal" or pi.op in (0x83, 0x81) and pi.modrm and pi.modrm.is_reg and pi.modrm.rm == 4:
                break
        if len(pushes) <= idx:
            return None
        p, v = pushes[idx]
        if v is None:
            return None
        if v >= 0x100 and v < 0x108:
            src = reg_source(M, p, v & 7)
            if not src:
                return None
            si = src[3]
            if 0xB8 <= si.op <= 0xBF and si.op - 0xB8 == (v & 7):
                v = si.imm
            elif si.op in (0x31, 0x33, 0x29, 0x2B) and si.modrm and si.modrm.is_reg and si.modrm.reg == si.modrm.rm:
                v = 0
            else:
                return None
        st = M.static_word(M.seg_value("DS", M.ins(cl)[0]), v)
        if not st or M.writers().get(v) or M.writers().get(v + 1):
            return None
        if st[0] != 0:
            lin = M.ins(cl)[0] * 16 + st[0]
            if lin not in inv or lin not in K.insns:
                return None
        parts.append("%04X:%04X passes the record at %04X (first word %04X)" % (M.ins(cl)[0], M.ins(cl)[1], v, st[0]))
    return "closed", "record callback: the argument [BP+%d] points to a record whose first word is a near function pointer, called only when non-zero; every caller of the routine at %04X (%s) passes a static record that nothing writes, with a zero or inventoried first word" % (bsrc[3].modrm.disp, eip, "; ".join(parts))


def far_initterm_verdict(site, M, inv, K):
    """The far exit / initialiser table walk (the _initterm twin for far pointers): every caller's range [SI, DI) holds only null far pointers
    nothing writes, or inventoried entries; the call is guarded by the OR AX,[DI+2] / JE test."""
    seg, ip = site["seg"], site["ip"]
    at = M.m.off(seg, (ip - 14) & 0xFFFF)
    if M.m.image[at:at + 16] != FAR_INITTERM_BYTES:
        return None
    entry = (ip - 14) & 0xFFFF
    callers = [l for l in M.lins if M.ins(l)[2].kind == "call" and M.ins(l)[2].target == entry]
    if not callers:
        return None
    parts = []
    for cl in callers:
        si, di = reg_source(M, cl, 6), reg_source(M, cl, 7)
        if not si or not di or si[3].op != 0xBE or di[3].op != 0xBF:
            return None
        lo, hi = si[3].imm, di[3].imm
        if hi < lo or (hi - lo) & 3:
            return None
        for w in range(lo, hi, 4):
            ev, vals, ok = describe_cell(M, M.ins(cl)[0], w, "DS", True)
            for t in cell_targets(M, M.ins(cl)[0], (w, "DS", None), True, vals):
                if t[0] == "null":
                    continue
                if t[0] == "code" and t[1] * 16 + t[2] in inv and t[1] * 16 + t[2] in K.insns:
                    continue
                return None
        parts.append("%04X:%04X [%04X,%04X)" % (M.ins(cl)[0], M.ins(cl)[1], lo, hi))
    return "closed", "far exit / initialiser table walk (at %04X): every caller's range %s holds only null far pointers nothing writes or inventoried entries; the call is guarded by OR AX,[DI+2] / JE" % (entry, ", ".join(parts))


def idiom_verdict(site, M, inv, K):
    """('closed', note) for the two C run-time register transfers the start-up code owns: a return through a popped address (POP r ... JMP r:
    the stack-check and alloca helpers hand the caller's own continuation back) and the exit / initialiser table walk (_initterm: every word in
    [SI, DI) of each caller's immediates is zero, never written, or an inventoried near entry). None otherwise."""
    if site.get("lin") is None:
        return None
    if site["kind"] == "ind-mem":
        return far_initterm_verdict(site, M, inv, K) or stack_stub_verdict(site, M) or callback_arg_verdict(site, M, inv, K) or struct_callback_verdict(site, M, inv, K)
    if site["kind"] != "ind-reg":
        return None
    ins = M.ins(site["lin"])[2]
    m = ins.modrm
    if m is None or not m.is_reg:
        return None
    r = m.rm
    src = reg_source(M, site["lin"], r)
    if src and ins.kind == K_JMPIND and src[3].op == 0x58 + r:
        return "closed", "returns through the address POPped at %04X:%04X (POP %s ... JMP %s, the stack-check / alloca idiom): the target is the caller's own continuation, a RET" % (
            src[1], src[2], REGS16[r], REGS16[r])
    if ins.kind == K_CALLIND and r == 1:
        seg, ip = site["seg"], site["ip"]
        at = M.m.off(seg, (ip - 10) & 0xFFFF)
        if M.m.image[at:at + 12] != INITTERM_BYTES:
            return None
        entry = (ip - 10) & 0xFFFF
        callers = [l for l in M.lins if M.ins(l)[2].kind == "call" and M.ins(l)[2].target == entry]
        if not callers:
            return None
        parts = []
        for cl in callers:
            si, di = reg_source(M, cl, 6), reg_source(M, cl, 7)
            if not si or not di or si[3].op != 0xBE or di[3].op != 0xBF:
                return None
            lo, hi = si[3].imm, di[3].imm
            if hi < lo or (hi - lo) & 1:
                return None
            for w in range(lo, hi, 2):
                ev, vals, ok = describe_cell(M, M.ins(cl)[0], w, "DS", False)
                tg = cell_targets(M, M.ins(cl)[0], (w, "DS", None), False, vals)
                for t in tg:
                    if t[0] == "null":
                        continue
                    if t[0] == "code" and t[1] * 16 + t[2] in inv and t[1] * 16 + t[2] in K.insns:
                        continue
                    return None
            parts.append("%04X:%04X [%04X,%04X)" % (M.ins(cl)[0], M.ins(cl)[1], lo, hi))
        return "closed", "exit / initialiser table walk (_initterm at %04X): every caller's range %s holds only null words nothing writes or inventoried entries; the call is guarded by JCXZ" % (entry, ", ".join(parts))
    return None


# ---- slot tables --------------------------------------------------------------------------------------------------------
# Each program holds a table of 5-byte far-jump slots (EA 0000:0000) at DGROUP:BASE + 5 * index; its segment binder writes the entry
# offsets of the overlays it loads into the slots first .. first + count - 1 of each overlay's header (words at 18h..22h: first index at
# 1Ch, count at 22h; the entries follow at 24h). MPS_LOGO has its own 7-byte thunk table at 00DA:004Bh + 7 * index filled by the 0491
# binder from the logo drivers' headers (index 100, eleven entries; docs/census-runtime-jumps.tsv). Which overlays a program loads is the
# slot review of 21 October 2026 (docs/closure-review.md "Slot tables"); the bases and the header ranges are re-derived here from the
# bytes: the binder pattern (BB base / BF 1C 00 26 8B 05 B2 05 F6 E2 03 D8 BF 22 00) must carry the table base, every overlay header must carry
# its range, every header entry must be inventoried known code, and a slot that no binder writes must be named by no relocated far pointer.
SLOT_PROGRAMS = {
    "DSWAP": (0x08DC, 5, ("MGRAPHIC", "MISC")),
    "END": (0x23FA, 5, ("MGRAPHIC", "MISC", "SOUND")),
    "START": (0x69B8, 5, ("MGRAPHIC", "MISC", "SOUND")),
    "VGAME": (0x011A, 5, ("MGRAPHIC", "MISC", "SOUND")),
    "SETUP": (0x08A6, 5, ("MISC",)),
    "PLAYER": (0x11C0, 5, ("SOUND",)),
}
SLOT_BINDER = re.compile(rb"\xBB(..)\xBF\x1C\x00\x26\x8B\x05\xB2\x05\xF6\xE2\x03\xD8\xBF\x22\x00", re.S)
SLOT_OVERLAYS = {"MGRAPHIC": ("MGRAPHIC",), "MISC": ("MISC",), "SOUND": ("ASOUND.117", "ISOUND.117", "RSOUND.117", "NSOUND.117")}
_RJ = None


def runtime_jump_lins():
    """{(module, linear)} of the reviewed runtime far-jump operands (docs/census-runtime-jumps.tsv: module, FNV64, segment, IP, ...): the EA at
    that address is a template whose operand the program's saved-vector code writes."""
    global _RJ
    if _RJ is None:
        _RJ = set()
        for line in open(cc.RUNTIME_JUMPS, encoding="utf-8"):
            a = line.rstrip("\n").split("\t")
            if line.strip() and not line.startswith("#") and len(a) >= 4:
                _RJ.add((progress.module_key(a[0]), int(a[2], 16) * 16 + int(a[3], 16)))
    return _RJ


def overlay_header(mods, name):
    im = mods[name].image
    first, count = struct.unpack("<HH", im[0x1C:0x1E] + im[0x22:0x24])
    ents = [struct.unpack("<H", im[0x24 + 2 * k:0x26 + 2 * k])[0] for k in range(count)]
    return first, count, ents


def slot_verdict(site, mods, known, inv, dgroup):
    """('closed', note) when every slot of the run is bound by the program's binder to an inventoried entry or is bound by none and named by no
    relocated far pointer; None otherwise."""
    name = site["module"]
    if site["lin"] is None:
        return None
    if name == "MPS_LOGO":
        lin0, stride, binds, dg = 0x00DA * 16 + 0x4B, 7, ("LOG",), 0x00DA
    elif name in SLOT_PROGRAMS and dgroup.get(name):
        base, stride, binds = SLOT_PROGRAMS[name]
        dg = dgroup[name]
        lin0 = dg * 16 + base
        hits = [(m.start(), struct.unpack("<H", m.group(1))[0]) for m in SLOT_BINDER.finditer(mods[name].image)]
        if [h[1] for h in hits] != [base]:
            return None
    else:
        return None
    n = int(site["form"].split()[0])
    i0, rem = divmod(site["lin"] - lin0, stride)
    if rem or i0 < 0:
        if (name, site["lin"]) in runtime_jump_lins():
            return "closed", "saved-vector chain far-jump template: its operand is written by the cs-write sites pinned in docs/census-runtime-jumps.tsv"
        return None
    ranges = []
    for b in binds:
        if b == "LOG":
            ranges.append((100, 111, "the logo drivers' headers through the 00DA:0491 binder (docs/census-runtime-jumps.tsv)"))
            continue
        ovs = SLOT_OVERLAYS[b]
        heads = [overlay_header(mods, o) for o in ovs]
        first, count = heads[0][0], heads[0][1]
        if any((h[0], h[1]) != (first, count) for h in heads):
            return None
        for o, h in zip(ovs, heads):
            for e in h[2]:
                lins = [l for l, (sg, ip, ins) in known[o].insns.items() if ip == e]
                if not lins or not any(l in inv[o] for l in lins):
                    return None
        ranges.append((first, first + count, "%s header (first %d, %d entries, every entry inventoried known code)" % ("/".join(ovs), first, count)))
    refs = collections.defaultdict(list)
    im = mods[name].image
    for rr in sorted(mods[name].relocs):
        if rr < 2 or rr + 2 > len(im):
            continue
        seg = im[rr] | (im[rr + 1] << 8)
        off = im[rr - 2] | (im[rr - 1] << 8)
        if seg != dg:
            continue
        for i in range(i0, i0 + n):
            lo = lin0 - dg * 16 + stride * i
            if (stride == 5 and off == lo) or (stride == 7 and lo - 2 <= off <= lo + 4):
                refs[i].append(rr)
    bound, dead = [], []
    for i in range(i0, i0 + n):
        r = next((r for r in ranges if r[0] <= i < r[1]), None)
        if r:
            bound.append((i, r[2]))
        elif refs.get(i):
            return None
        else:
            dead.append(i)
    parts = []
    if bound:
        parts.append("slots %d-%d bound by the binder from the %s" % (bound[0][0], bound[-1][0], bound[0][1]))
    if dead:
        parts.append("slots %d-%d: no overlay range binds them and no relocated far pointer names them" % (dead[0], dead[-1]))
    return "closed", "; ".join(parts)


RAN = {}


def enumerate_sites(mods, known, inv, changed):
    """Every site of known code, as dicts with the mechanical evidence."""
    sites = []

    def site(name, lin, seg, ip, kind, form, txt, evidence, auto="review", targets=None):
        sites.append(dict(module=name, lin=lin, seg=seg, ip=ip, kind=kind, form=form, text=txt,
                          ran=lin in RAN.get(name, ()), in_inventory=lin in inv.get(name, ()),
                          evidence=evidence, targets=targets or [], auto=auto))

    for name in sorted(known):
        K = known[name]
        M = Module(name, mods[name], K, inv[name])
        for lin in M.lins:
            seg, ip, ins = K.insns[lin]

            def add(kind, form, evidence, auto="review", targets=None):
                site(name, lin, seg, ip, kind, form, text(ins), evidence, auto, targets)

            if ins.kind in (K_JMPIND, K_CALLIND):
                m = ins.modrm
                far = m.reg in (3, 5)
                form = ("far " if far else "near ") + ("call" if m.reg in (2, 3) else "jmp")
                if m.is_reg:
                    src = reg_source(M, lin, m.rm)
                    ev, tg = ["reg %s" % REGS16[m.rm]], None
                    if src:
                        ev.append("set by %04X:%04X %s" % (src[1], src[2], text(src[3])))
                        d = direct_mem(src[3])
                        if d and src[3].op in (0x8B, 0xA1):
                            e2, vals, ok = describe_cell(M, src[1], d[0], d[1], False)
                            ev += e2
                            tg = cell_targets(M, seg, d, False, vals)
                    add("ind-reg", form, ev, "review", tg)
                    if tg:
                        sites[-1]["guard"] = guard(M, src[0], d[0]) or (
                            "jcxz" if M.k.insns[M.lins[M.index[src[0]] + 1]][2].op == 0xE3 else None)
                    continue
                d = direct_mem(ins)
                if d:
                    ev, vals, ok = describe_cell(M, seg, d[0], d[1], far)
                    add("ind-cell", form, ev, "known-writers" if ok else "computed-writer",
                        cell_targets(M, seg, d, far, vals))
                    sites[-1]["guard"] = guard(M, lin, d[0])
                    continue
                tt, why = table_targets(M, lin, ins)
                add("ind-mem", form, [why], "table" if tt else "review", tt)
            elif ins.kind == K_RET:
                b = M.back(lin, 1)
                if b and (0x50 <= b[0][3].op <= 0x57 or b[0][3].op in (0x06, 0x0E, 0x16, 0x1E, 0x68, 0x6A)
                          or (b[0][3].op == 0xFF and b[0][3].modrm.reg == 6)):
                    add("retf-dispatch", text(ins), ["%04X:%04X %s" % (x[1], x[2], text(x[3])) for x in M.back(lin, 6)])
            elif ins.op == 0xCD and ins.imm == 0x21:
                ah = M.ah_before(lin)
                if ah in (0x25, 0x35):
                    al = M.al_before(lin)
                    ev = ["AH=%02X AL=%s" % (ah, "%02X" % al if al is not None else "?")]
                    if ah == 0x25:
                        dx = reg_source(M, lin, 2)
                        ev.append("DX set by %s; DS=CS %s" % ("%04X:%04X %s" % (dx[1], dx[2], text(dx[3])) if dx
                                                               else "?", seg_from_cs(M, lin, 3)))
                        add("vector-set", "int 21h", ev, "review", vector_targets(M, lin))
                    else:
                        add("vector-get", "int 21h", ev)
            elif ins.op == 0xCD and ins.imm == 0x33:
                ax = None
                for p, s, ip2, pi in M.back(lin, 6):
                    if pi.op == 0xB8:
                        ax = pi.imm
                        break
                    if M.sets_reg(pi, 0):
                        break
                if ax is None or ax in (0x0C, 0x14, 0x18):
                    add("mouse-callback", "int 33h", ["AX=%s" % ("%04X" % ax if ax is not None else "?")])
            stringop = ins.op in (0xAA, 0xAB, 0xA4, 0xA5)
            if stringop or writes_memory(ins):
                m = ins.modrm
                if stringop:
                    sreg = 0
                elif ins.seg_ovr >= 0:
                    sreg = ins.seg_ovr
                elif m is not None and not m.is_reg and (m.rm in (2, 3) or (m.rm == 6 and m.mod)):
                    sreg = 2
                else:
                    sreg = 3
                dm = direct_mem(ins)
                if sreg == 1 or (sreg in (0, 3) and seg_from_cs(M, lin, sreg)):
                    add("cs-write", "%s via %s" % ("string store" if stringop else "store", SEGREG[sreg]),
                        ["operand %s" % ("CS:%04X" % dm[0] if dm else "computed")])
                    if dm:
                        sites[-1]["operand"] = seg * 16 + dm[0]
                        sites[-1]["width"] = 1 if (ins.op & 1) == 0 and ins.op not in (0x8C, 0x8F) else 2
                elif sreg in (0, 3) and seg_is_zero(M, lin, sreg) and (dm is None or dm[0] < 0x400):
                    add("ivt-write", "store via %s=0" % SEGREG[sreg],
                        ["operand %s" % ("0000:%04X (INT %02Xh)" % (dm[0], dm[0] // 4) if dm else "computed")],
                        "review", ivt_targets(M, lin))
        img = mods[name].image
        slots = sorted(cc.slot_bytes(img, minimum=1))
        start = prev = None
        for o in slots + [None]:
            if o is not None and prev is not None and o == prev + 1:
                prev = o
                continue
            if start is not None:
                lin = start + mods[name].origin
                site(name, lin, None, None, "slot-table", "%d slots" % ((prev + 1 - start) // 5), "EA 0000:0000", [])
            start = prev = o
    for name, seg, ip, raw, why, routes in changed:
        site(name, seg * 16 + ip, seg, ip, "changed-capture", why, raw.hex(), sorted(routes)[:3])
    return sites


def flow_gaps(known, inv, data=None):
    """Runs of distinct known instruction bytes outside every inventory source.

    An instruction can straddle an inventory boundary or overlap another
    instruction. Count each uncovered byte once, including uncovered tails of
    instructions whose first byte is already inventoried.

    `data` ({module: bytes}) is what a person has read as data (docs/census-data.tsv, reviewed data rows) or certified
    unreachable (docs/census-dead-ranges.tsv) and no route executed: a walk that decoded text, a table or a dead arm
    as instructions leaves no gap there.
    """
    out = {}
    for name, K in known.items():
        missing = {}
        for lin in sorted(K.insns):
            s, ip, ins = K.insns[lin]
            for byte in range(lin, lin + ins.length):
                if byte not in inv[name] and byte not in (data or {}).get(name, ()):
                    missing.setdefault(byte, []).append((s, lin))
        runs = []
        for byte, owners in sorted(missing.items()):
            seg = owners[0][0]
            if runs and runs[-1][0] == seg and runs[-1][1] + runs[-1][2] == byte:
                runs[-1][2] += 1
                runs[-1][3].update(lin for _, lin in owners)
            else:
                runs.append([seg, byte, 1, {lin for _, lin in owners}])
        out[name] = [[seg, lin, size, len(instructions)] for seg, lin, size, instructions in runs]
    return out


UNRESOLVED_WHY = {
    "ind-cell": "a writer stores a computed value, or a static null has no zero test",
    "ind-mem": "table or pointer without a mechanically found bound or writer set",
    "ind-reg": "register target not traced to a closed cell",
    "retf-dispatch": "pushed target not traced",
    "vector-set": "handler address not traced to a closed value",
    "ivt-write": "direct vector-table store; value not traced",
    "mouse-callback": "INT 33h registration; ES:DX not traced",
    "cs-write": "computed store into a code segment, or a store onto instruction bytes",
    "slot-table": "per-slot binder and caller closure not established here",
    "changed-capture": "captured bytes differ from the image",
}


def capture_verdict(s, mods):
    stub = next((m.image for m in mods.values() if m.kind == "floating"), b"")
    raw = bytes.fromhex(s["text"])
    if s["ip"] >= 14 and stub[s["ip"]:s["ip"] + 4] == raw:
        return "closed", "LZEXE 0.91 stub before its copy (packed representation, rejected by census_classify)"
    if raw == bytes(4):
        return "not-code", "zero window: unbacked capture from the damaged-driver route, rejected"
    return None


def site_key(s):
    return "%s %s %s" % (s["module"], s["kind"], "%04X:%04X" % (s["seg"], s["ip"]) if s["seg"] is not None
                         else "L%05X" % s["lin"])


def analyse(data_dir, census, route_dir):
    global RAN
    mods = load(data_dir)
    starts, changed = route_starts(route_dir, mods)
    rows, inv, data_like, dead, seeds = inventory(mods, census, data_dir, starts)
    RAN = {}
    for name, pairs in starts.items():
        m = mods[name]
        RAN[name] = set()
        for seg, ip in pairs:
            RAN[name].update(range(seg * 16 + ip, seg * 16 + ip + decode(m.image, m.off(seg, ip), ip).length))
    known = {n: Known(m, starts.get(n, set()), seeds.get(n, [])) for n, m in mods.items() if m.kind != "floating"}
    extra = collections.defaultdict(list)
    for key, (verdict, note, targets) in REVIEWED.items():
        name = key.split()[0]
        for seg, ip in targets:
            extra[name].append((seg, seg * 16 + ip, "reviewed target"))
    for name, items in extra.items():
        known[name].add(items)
    while True:
        sites = enumerate_sites(mods, known, inv, changed)
        new = 0
        per = collections.defaultdict(list)
        for s in sites:
            for t in s["targets"]:
                if t[0] == "code":
                    per[s["module"]].append((t[1], t[1] * 16 + t[2], "resolved target"))
        for name, items in per.items():
            new += known[name].add(items)
        if not new:
            break
    helpers = {n: Module(n, mods[n], known[n], inv[n]) for n in known}
    codesets = {n: code_bytes_of(known[n]) for n in known}
    for s in sites:
        key = site_key(s)
        if key in REVIEWED:
            s["verdict"], s["note"] = REVIEWED[key][0], REVIEWED[key][1]
            s["reviewed"] = True
            continue
        s["reviewed"] = False
        name = s["module"]
        av = auto_verdict(s, inv[name], known[name], helpers[name], codesets[name]) if name in known else None
        if av is None and s["kind"] == "ind-cell" and name in known:
            av = dead_far_cell_verdict(s, helpers[name]) or cell_idiom_verdict(s, helpers[name])
        if av is None and s["kind"] in ("ind-reg", "ind-mem") and name in known:
            av = idiom_verdict(s, helpers[name], inv[name], known[name])
        if av is None and s["kind"] == "slot-table":
            av = slot_verdict(s, mods, known, inv, {n: K.d.dgroup for n, K in known.items() if mods[n].kind == "exe"})
        if av is None and s["kind"] == "changed-capture":
            av = capture_verdict(s, mods)
        s["verdict"], s["note"] = av if av else ("unresolved", UNRESOLVED_WHY[s["kind"]])
    stale = sorted(set(REVIEWED) - {site_key(s) for s in sites})
    return dict(mods=mods, sites=sites, known=known, inv=inv, data_like=data_like, dead=dead, rows=rows,
                gaps=flow_gaps(known, inv, {n: (data_like.get(n, set()) | dead.get(n, set())) - RAN.get(n, set()) for n in set(data_like) | set(dead)}), stale=stale, changed=changed)


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--data", required=True)
    ap.add_argument("--census", required=True)
    ap.add_argument("--route-cover", required=True)
    ap.add_argument("--out", required=True)
    a = ap.parse_args()
    os.makedirs(a.out, exist_ok=True)
    r = analyse(a.data, a.census, a.route_cover)
    sites = r["sites"]
    with open(os.path.join(a.out, "sites.tsv"), "w", encoding="utf-8") as f:
        f.write("module\tkind\tseg:ip\tlinear\tform\tinstruction\tran\tin_inventory\tverdict\tnote\ttargets\tevidence\n")
        for s in sites:
            tg = "; ".join("%04X:%04X" % (t[1], t[2]) if t[0] == "code" else "%s:%s" % t for t in s["targets"])
            f.write("\t".join([s["module"], s["kind"], site_key(s).split()[-1], "%05X" % s["lin"], s["form"], s["text"],
                               str(int(s["ran"])), str(int(s["in_inventory"])), s["verdict"], s["note"], tg,
                               " | ".join(s["evidence"])]) + "\n")
    with open(os.path.join(a.out, "flow-gaps.tsv"), "w", encoding="utf-8") as f:
        f.write("module\tseg:ip\tlinear\tbytes\tinstructions\tverdict\n")
        for name, runs in sorted(r["gaps"].items()):
            for seg, lin, n, k in runs:
                key = "%s gap %04X:%04X" % (name, seg, lin - seg * 16)
                f.write("%s\t%04X:%04X\t%05X\t%d\t%d\t%s\n" % (name, seg, lin - seg * 16, lin, n, k,
                                                             GAPS.get(key, ("unresolved",))[0]))
    counts = collections.Counter((s["kind"], s["verdict"]) for s in sites)
    lines = ["sites by kind and verdict"]
    for (kind, verdict), n in sorted(counts.items()):
        lines.append("  %-16s %-26s %5d" % (kind, verdict, n))
    gap_counts = collections.Counter()
    for name, runs in r["gaps"].items():
        for seg, lin, n, k in runs:
            gap_counts[GAPS.get("%s gap %04X:%04X" % (name, seg, lin - seg * 16), ("unresolved",))[0]] += n
    lines.append("known code outside the inventory, bytes by verdict: %s" % dict(sorted(gap_counts.items())))
    if r["stale"]:
        lines.append("stale reviewed keys (no such site): %s" % ", ".join(r["stale"]))
    unrev = [site_key(s) for s in sites if s["verdict"] == "unresolved"]
    lines.append("unresolved sites: %d (each listed with its reason in sites.tsv)" % len(unrev))
    open(os.path.join(a.out, "summary.txt"), "w", encoding="utf-8").write("\n".join(lines) + "\n")
    print("\n".join(lines[:60]))
    return 1 if r["stale"] else 0


# Hand-checked verdicts: key -> (verdict, note, extra code targets to walk [(seg, ip)]). Verdicts: closed,
# closed-by-route-only, not-code, unresolved.
REVIEWED = {
    # SETUP's MGRAPHIC range of the overlay table is never bound (SETUP binds only MISC, slots 90-95). Slots 0-46 and 48-83 are certified dead in
    # docs/census-dead-ranges.tsv; slots 5 and 47 are named by far calls at SETUP 0x0598 0x05C3 0x06D0 0x07DE (slot 5) and 0x0633 0x075C 0x0838
    # (slot 47) whose containing functions (0562 0582 05A3 05CE 070A 0811) are referenced by no E8/E9 call, word or far pointer, are not reached by
    # a call walk from the entry 0000:1518 and ran in no route (slot review of 21 October 2026, S7 and D4).
    "ASOUND.LOG ivt-write 0000:04CD": ("closed", "installs INT 8 with the AdLib driver's STI-first timer handler 042F (design-rule gap closed in GAPS); the segment half is stored by the next instruction from CS", []),
    "ISOUND.117 cs-write 019C:090F": ("closed", "self-modifying operand: stores the compare immediate (CMP SI,imm) of the sequencer timer handler (CS:08F5), the engine's own variable cell; the matched record chunk and start (sfx_isr_group, 0AE6 / 090C) write it and the five-seed lockstep fixtures exempt exactly that cell", []),
    "ISOUND.117 cs-write 019C:0921": ("closed", "self-modifying operand: stores the record cursor (the MOV SI,imm of the record chunk) (CS:0906), the engine's own variable cell; the matched record chunk and start (sfx_isr_group, 0AE6 / 090C) write it and the five-seed lockstep fixtures exempt exactly that cell", []),
    "ISOUND.117 cs-write 019C:0B13": ("closed", "self-modifying operand: stores the compare immediate (CMP SI,imm) of the sequencer timer handler (CS:08F5), the engine's own variable cell; the matched record chunk and start (sfx_isr_group, 0AE6 / 090C) write it and the five-seed lockstep fixtures exempt exactly that cell", []),
    "ISOUND.117 cs-write 019C:0B16": ("closed", "self-modifying operand: stores the record cursor (the MOV SI,imm of the record chunk) (CS:0906), the engine's own variable cell; the matched record chunk and start (sfx_isr_group, 0AE6 / 090C) write it and the five-seed lockstep fixtures exempt exactly that cell", []),
    "ISOUND.117 cs-write 019C:0B1A": ("closed", "self-modifying operand: stores the record cursor (the MOV SI,imm of the record chunk) (CS:0906), the engine's own variable cell; the matched record chunk and start (sfx_isr_group, 0AE6 / 090C) write it and the five-seed lockstep fixtures exempt exactly that cell", []),
    "ISOUND.117 cs-write 019C:0B22": ("closed", "self-modifying operand: stores the reload count (the MOV CH,imm of the sequencer timer handler) (CS:08EF), the engine's own variable cell; the matched record chunk and start (sfx_isr_group, 0AE6 / 090C) write it and the five-seed lockstep fixtures exempt exactly that cell", []),
    "RSOUND.117 cs-write 023E:0735": ("closed", "self-modifying operand: stores the compare immediate (CMP SI,imm) of the sequencer timer handler (CS:071B), the engine's own variable cell; the matched record chunk and start (sfx_isr_group, 0AE6 / 090C) write it and the five-seed lockstep fixtures exempt exactly that cell", []),
    "RSOUND.117 cs-write 023E:0747": ("closed", "self-modifying operand: stores the record cursor (the MOV SI,imm of the record chunk) (CS:072C), the engine's own variable cell; the matched record chunk and start (sfx_isr_group, 0AE6 / 090C) write it and the five-seed lockstep fixtures exempt exactly that cell", []),
    "RSOUND.117 cs-write 023E:0939": ("closed", "self-modifying operand: stores the compare immediate (CMP SI,imm) of the sequencer timer handler (CS:071B), the engine's own variable cell; the matched record chunk and start (sfx_isr_group, 0AE6 / 090C) write it and the five-seed lockstep fixtures exempt exactly that cell", []),
    "RSOUND.117 cs-write 023E:093C": ("closed", "self-modifying operand: stores the record cursor (the MOV SI,imm of the record chunk) (CS:072C), the engine's own variable cell; the matched record chunk and start (sfx_isr_group, 0AE6 / 090C) write it and the five-seed lockstep fixtures exempt exactly that cell", []),
    "RSOUND.117 cs-write 023E:0940": ("closed", "self-modifying operand: stores the record cursor (the MOV SI,imm of the record chunk) (CS:072C), the engine's own variable cell; the matched record chunk and start (sfx_isr_group, 0AE6 / 090C) write it and the five-seed lockstep fixtures exempt exactly that cell", []),
    "RSOUND.117 cs-write 023E:0948": ("closed", "self-modifying operand: stores the reload count (the MOV CH,imm of the sequencer timer handler) (CS:0715), the engine's own variable cell; the matched record chunk and start (sfx_isr_group, 0AE6 / 090C) write it and the five-seed lockstep fixtures exempt exactly that cell", []),
    "ASOUND.117 ivt-write 01B6:1ACB": ("closed", "the IRQ hook (1AA5, matched) stores the handler offset its caller passes in AX: the two callers are 19B3 (LEA AX,[1B39]: the probe handler) and 1C1B (LEA AX,[1B51]: the playback handler), found by scanning the module for every E8 to 1AA5; both handlers are reviewed below as code", [(0x01B6, 0x1B39), (0x01B6, 0x1B51)]),
    "VGAME ivt-write 0FB2:0816": ("closed", "restores INT 0 (divide error) with the old vector words the floating-point emulator bracket pushed at 0FB2:06AA (offset) and 06AF (segment) before it installed its own handler 084E at 06B8 / 06BC; the pops at 0816 / 081B and 083F / 0844 are the error-path exits of that bracket (hand review of 0FB2:06A6..0850, stack discipline across the bracket; not a mechanical proof)", []),
    "VGAME ivt-write 0FB2:081B": ("closed", "restores INT 0 (divide error) with the old vector words the floating-point emulator bracket pushed at 0FB2:06AA (offset) and 06AF (segment) before it installed its own handler 084E at 06B8 / 06BC; the pops at 0816 / 081B and 083F / 0844 are the error-path exits of that bracket (hand review of 0FB2:06A6..0850, stack discipline across the bracket; not a mechanical proof)", []),
    "VGAME ivt-write 0FB2:083F": ("closed", "restores INT 0 (divide error) with the old vector words the floating-point emulator bracket pushed at 0FB2:06AA (offset) and 06AF (segment) before it installed its own handler 084E at 06B8 / 06BC; the pops at 0816 / 081B and 083F / 0844 are the error-path exits of that bracket (hand review of 0FB2:06A6..0850, stack discipline across the bracket; not a mechanical proof)", []),
    "VGAME ivt-write 0FB2:0844": ("closed", "restores INT 0 (divide error) with the old vector words the floating-point emulator bracket pushed at 0FB2:06AA (offset) and 06AF (segment) before it installed its own handler 084E at 06B8 / 06BC; the pops at 0816 / 081B and 083F / 0844 are the error-path exits of that bracket (hand review of 0FB2:06A6..0850, stack discipline across the bracket; not a mechanical proof)", []),
    "DSWAP ind-cell 0000:0AF7": ("closed", "the data unpacker's buffer-refill callback: the cell [2470] is static 0 and is stored an inventoried refill routine (immediates 06EA and 06C1) by the unpacker's two initialisation functions before the decode loop that calls it (CMP SI,[limit] / JB / PUSH BX CX DX / CALL [cell]) runs; the same unpacker is linked into DSWAP, END and START (identical byte sequences at the call sites). Hand review of the three copies, not a mechanical proof", []),
    "DSWAP ind-cell 0000:0BF8": ("closed", "the data unpacker's buffer-refill callback: the cell [2470] is static 0 and is stored an inventoried refill routine (immediates 06EA and 06C1) by the unpacker's two initialisation functions before the decode loop that calls it (CMP SI,[limit] / JB / PUSH BX CX DX / CALL [cell]) runs; the same unpacker is linked into DSWAP, END and START (identical byte sequences at the call sites). Hand review of the three copies, not a mechanical proof", []),
    "END ind-cell 0000:484B": ("closed", "the data unpacker's buffer-refill callback: the cell [3F80] is static 0 and is stored an inventoried refill routine (immediates 4160 and 4137) by the unpacker's two initialisation functions before the decode loop that calls it (CMP SI,[limit] / JB / PUSH BX CX DX / CALL [cell]) runs; the same unpacker is linked into DSWAP, END and START (identical byte sequences at the call sites). Hand review of the three copies, not a mechanical proof", []),
    "END ind-cell 0000:494C": ("closed", "the data unpacker's buffer-refill callback: the cell [3F80] is static 0 and is stored an inventoried refill routine (immediates 4160 and 4137) by the unpacker's two initialisation functions before the decode loop that calls it (CMP SI,[limit] / JB / PUSH BX CX DX / CALL [cell]) runs; the same unpacker is linked into DSWAP, END and START (identical byte sequences at the call sites). Hand review of the three copies, not a mechanical proof", []),
    "START ind-cell 0000:88AB": ("closed", "the data unpacker's buffer-refill callback: the cell [8D6A] is static 0 and is stored an inventoried refill routine (immediates 81C6 and 819D) by the unpacker's two initialisation functions before the decode loop that calls it (CMP SI,[limit] / JB / PUSH BX CX DX / CALL [cell]) runs; the same unpacker is linked into DSWAP, END and START (identical byte sequences at the call sites). Hand review of the three copies, not a mechanical proof", []),
    "START ind-cell 0000:89AC": ("closed", "the data unpacker's buffer-refill callback: the cell [8D6A] is static 0 and is stored an inventoried refill routine (immediates 81C6 and 819D) by the unpacker's two initialisation functions before the decode loop that calls it (CMP SI,[limit] / JB / PUSH BX CX DX / CALL [cell]) runs; the same unpacker is linked into DSWAP, END and START (identical byte sequences at the call sites). Hand review of the three copies, not a mechanical proof", []),
    "DSWAP ind-mem 0000:1717": ("closed", "state dispatch of the C library printf / scanf state machine: the next state is the high nibble of a byte of the library's class/state table (8 states), JMP CS:[BX+16B6]; the 8 table words (all in the routine, each a state arm) are listed as reviewed targets. Hand review of the library code, not a mechanical bound", [(0x0000, 0x171C), (0x0000, 0x1727), (0x0000, 0x173B), (0x0000, 0x176F), (0x0000, 0x179B), (0x0000, 0x17A3), (0x0000, 0x17CC), (0x0000, 0x17FE)]),
    "END ind-mem 0000:56C9": ("closed", "state dispatch of the C library printf / scanf state machine: the next state is the high nibble of a byte of the library's class/state table (8 states), JMP CS:[BX+5668]; the 8 table words (all in the routine, each a state arm) are listed as reviewed targets. Hand review of the library code, not a mechanical bound", [(0x0000, 0x56CE), (0x0000, 0x56D9), (0x0000, 0x56ED), (0x0000, 0x5721), (0x0000, 0x574D), (0x0000, 0x5755), (0x0000, 0x577E), (0x0000, 0x57B0)]),
    "PLAYER ind-mem 0000:2277": ("closed", "state dispatch of the C library printf / scanf state machine: the next state is the high nibble of a byte of the library's class/state table (6 states), JMP CS:[BX+222E]; the 6 table words (all in the routine, each a state arm) are listed as reviewed targets. Hand review of the library code, not a mechanical bound", [(0x0000, 0x22A7), (0x0000, 0x22AF), (0x0000, 0x22BB)]),
    "MPS_LOGO ind-mem 0146:1036": ("closed", "state dispatch of the C library printf / scanf state machine: the next state is the high nibble of a byte of the library's class/state table (8 states), JMP CS:[BX+0FD4]; the 8 table words (all in the routine, each a state arm) are listed as reviewed targets. Hand review of the library code, not a mechanical bound", [(0x0146, 0x103B), (0x0146, 0x1046), (0x0146, 0x105A), (0x0146, 0x108E), (0x0146, 0x10BA), (0x0146, 0x10C2), (0x0146, 0x10EB), (0x0146, 0x111D)]),
    "START ind-mem 0000:9D57": ("closed", "state dispatch of the C library printf / scanf state machine: the next state is the high nibble of a byte of the library's class/state table (8 states), JMP CS:[BX+9CF6]; the 8 table words (all in the routine, each a state arm) are listed as reviewed targets. Hand review of the library code, not a mechanical bound", [(0x0000, 0x9D5C), (0x0000, 0x9D67), (0x0000, 0x9D7B), (0x0000, 0x9DAF), (0x0000, 0x9DDB), (0x0000, 0x9DE3), (0x0000, 0x9E0C), (0x0000, 0x9E3E)]),
    "PLAYER ind-mem 0000:1ACF": ("closed", "state dispatch of the C library printf / scanf state machine: the next state is the high nibble of a byte of the library's class/state table (8 states), JMP CS:[BX+1A6E]; the 8 table words (all in the routine, each a state arm) are listed as reviewed targets. Hand review of the library code, not a mechanical bound", [(0x0000, 0x1AD4), (0x0000, 0x1ADF), (0x0000, 0x1AF3), (0x0000, 0x1B27), (0x0000, 0x1B53), (0x0000, 0x1B5B), (0x0000, 0x1B84), (0x0000, 0x1BB6)]),
    "MPS_LOGO ind-mem 0146:1B1F": ("closed", "state dispatch of the C library printf / scanf state machine: the next state is the high nibble of a byte of the library's class/state table (6 states), JMP CS:[BX+1AD0]; the 6 table words (all in the routine, each a state arm) are listed as reviewed targets. Hand review of the library code, not a mechanical bound", [(0x0146, 0x1B4F), (0x0146, 0x1B57), (0x0146, 0x1B64)]),
    "SETUP mouse-callback 0237:0021": ("closed", "INT 33h function 0 (XOR AX,AX: reset / presence test): registers no handler", []),
    'PLAYER ind-mem 0000:229B': ('closed', 'Hand review (2 December 2026), not a mechanical proof: the C library signal()/raise() machinery: signal() (PLAYER 24DE) has no E8/E9/9A or word reference anywhere in the module, so the handler tables keep their static contents (0 = SIG_DFL), the SIGFPE hook cells [1CC4]/[1CC6] stay 0 (the only store of the segment word, 11A0, lies behind CMP [1CC4],0 / JE and the offset word is never written), and raise() tests [1CC4] | [1CC6] before every hook path; the INT 23h handler 25A2 is installed only by signal() (2544). This site lies on the paths gated by those tests or by the unreferenced signal().', []),
    'PLAYER ind-cell 0000:22AA': ('closed', 'Hand review (2 December 2026), not a mechanical proof: the C library signal()/raise() machinery: signal() (PLAYER 24DE) has no E8/E9/9A or word reference anywhere in the module, so the handler tables keep their static contents (0 = SIG_DFL), the SIGFPE hook cells [1CC4]/[1CC6] stay 0 (the only store of the segment word, 11A0, lies behind CMP [1CC4],0 / JE and the offset word is never written), and raise() tests [1CC4] | [1CC6] before every hook path; the INT 23h handler 25A2 is installed only by signal() (2544). This site lies on the paths gated by those tests or by the unreferenced signal().', []),
    'PLAYER ind-cell 0000:256D': ('closed', 'Hand review (2 December 2026), not a mechanical proof: the C library signal()/raise() machinery: signal() (PLAYER 24DE) has no E8/E9/9A or word reference anywhere in the module, so the handler tables keep their static contents (0 = SIG_DFL), the SIGFPE hook cells [1CC4]/[1CC6] stay 0 (the only store of the segment word, 11A0, lies behind CMP [1CC4],0 / JE and the offset word is never written), and raise() tests [1CC4] | [1CC6] before every hook path; the INT 23h handler 25A2 is installed only by signal() (2544). This site lies on the paths gated by those tests or by the unreferenced signal().', []),
    'PLAYER ind-cell 0000:260B': ('closed', 'Hand review (2 December 2026), not a mechanical proof: the C library signal()/raise() machinery: signal() (PLAYER 24DE) has no E8/E9/9A or word reference anywhere in the module, so the handler tables keep their static contents (0 = SIG_DFL), the SIGFPE hook cells [1CC4]/[1CC6] stay 0 (the only store of the segment word, 11A0, lies behind CMP [1CC4],0 / JE and the offset word is never written), and raise() tests [1CC4] | [1CC6] before every hook path; the INT 23h handler 25A2 is installed only by signal() (2544). This site lies on the paths gated by those tests or by the unreferenced signal().', []),
    'PLAYER ind-cell 0000:261E': ('closed', 'Hand review (2 December 2026), not a mechanical proof: the C library signal()/raise() machinery: signal() (PLAYER 24DE) has no E8/E9/9A or word reference anywhere in the module, so the handler tables keep their static contents (0 = SIG_DFL), the SIGFPE hook cells [1CC4]/[1CC6] stay 0 (the only store of the segment word, 11A0, lies behind CMP [1CC4],0 / JE and the offset word is never written), and raise() tests [1CC4] | [1CC6] before every hook path; the INT 23h handler 25A2 is installed only by signal() (2544). This site lies on the paths gated by those tests or by the unreferenced signal().', []),
    'PLAYER ind-mem 0000:2633': ('closed', 'Hand review (2 December 2026), not a mechanical proof: the C library signal()/raise() machinery: signal() (PLAYER 24DE) has no E8/E9/9A or word reference anywhere in the module, so the handler tables keep their static contents (0 = SIG_DFL), the SIGFPE hook cells [1CC4]/[1CC6] stay 0 (the only store of the segment word, 11A0, lies behind CMP [1CC4],0 / JE and the offset word is never written), and raise() tests [1CC4] | [1CC6] before every hook path; the INT 23h handler 25A2 is installed only by signal() (2544). This site lies on the paths gated by those tests or by the unreferenced signal().', []),
    'PLAYER vector-set 0000:14D6': ('closed', "Hand review (2 December 2026), not a mechanical proof: PLAYER's set-vector helper (14CA, INT 21h AH=25h with the far handler from [BP+6]); its four callers (05B7, 05C9, 05DC, 05EE) pass the Ctrl-Break handler 0560 for INT 1Bh and INT 23h, or the vectors saved by the get-vector helper at 05A4 ([208E]/[2090]) and at 0593 ([1E76]/[1E78]).", [(0x0000, 0x0560)]),
    'END vector-set 0000:5020': ('closed', 'Hand review (2 December 2026), not a mechanical proof: restores INT 0 from the words [5114]/[5116] that 4EC1/4EC5 store right after INT 21h AH=35h AL=0 (the saved divide-error vector).', []),
    'START vector-set 0000:8CFE': ('closed', 'Hand review (2 December 2026), not a mechanical proof: restores INT 8 from CS:[8D6D]/[8D6F], stored at 8CC9/8CCE right after INT 21h AH=35h AL=8 in the install routine at 8CC0 (the saved timer vector); the other writers are the chain far-jump template pinned in docs/census-runtime-jumps.tsv.', []),
    'MPS_LOGO vector-set 0146:027F': ('closed', "Hand review (2 December 2026), not a mechanical proof: the INT 0 restore of MPS_LOGO's exit path (026E: CMP byte [0228],0 / JE skips it): [0228] is static 0 and written nowhere (the only word equal to 0228 is a CMP AX,0228h), so the restore through [022A] never runs.", []),
    'MPS_LOGO ind-cell 0146:0154': ('closed', "Hand review (2 December 2026), not a mechanical proof: MPS_LOGO's own signal() (1CB8) and raise() (1ADE) have no E8/E9/9A or word reference in the module, and the FP hook cells [0478]/[047A] and [0480]/[0482] are static 0 and written nowhere; the startup call at 013E/0154 is skipped by MOV CX,[047A] / JCXZ at 0127. Site 0154 lies on those paths (raise() handler call, FP-hook stubs 1DE0..1E24).", []),
    'MPS_LOGO ind-mem 0146:1B43': ('closed', "Hand review (2 December 2026), not a mechanical proof: MPS_LOGO's own signal() (1CB8) and raise() (1ADE) have no E8/E9/9A or word reference in the module, and the FP hook cells [0478]/[047A] and [0480]/[0482] are static 0 and written nowhere; the startup call at 013E/0154 is skipped by MOV CX,[047A] / JCXZ at 0127. Site 1B43 lies on those paths (raise() handler call, FP-hook stubs 1DE0..1E24).", []),
    'MPS_LOGO ind-cell 0146:1B52': ('closed', "Hand review (2 December 2026), not a mechanical proof: MPS_LOGO's own signal() (1CB8) and raise() (1ADE) have no E8/E9/9A or word reference in the module, and the FP hook cells [0478]/[047A] and [0480]/[0482] are static 0 and written nowhere; the startup call at 013E/0154 is skipped by MOV CX,[047A] / JCXZ at 0127. Site 1B52 lies on those paths (raise() handler call, FP-hook stubs 1DE0..1E24).", []),
    'MPS_LOGO ind-cell 0146:1DFA': ('closed', "Hand review (2 December 2026), not a mechanical proof: MPS_LOGO's own signal() (1CB8) and raise() (1ADE) have no E8/E9/9A or word reference in the module, and the FP hook cells [0478]/[047A] and [0480]/[0482] are static 0 and written nowhere; the startup call at 013E/0154 is skipped by MOV CX,[047A] / JCXZ at 0127. Site 1DFA lies on those paths (raise() handler call, FP-hook stubs 1DE0..1E24).", []),
    'MPS_LOGO ind-cell 0146:1E0D': ('closed', "Hand review (2 December 2026), not a mechanical proof: MPS_LOGO's own signal() (1CB8) and raise() (1ADE) have no E8/E9/9A or word reference in the module, and the FP hook cells [0478]/[047A] and [0480]/[0482] are static 0 and written nowhere; the startup call at 013E/0154 is skipped by MOV CX,[047A] / JCXZ at 0127. Site 1E0D lies on those paths (raise() handler call, FP-hook stubs 1DE0..1E24).", []),
    'MPS_LOGO ind-mem 0146:1E24': ('closed', "Hand review (2 December 2026), not a mechanical proof: MPS_LOGO's own signal() (1CB8) and raise() (1ADE) have no E8/E9/9A or word reference in the module, and the FP hook cells [0478]/[047A] and [0480]/[0482] are static 0 and written nowhere; the startup call at 013E/0154 is skipped by MOV CX,[047A] / JCXZ at 0127. Site 1E24 lies on those paths (raise() handler call, FP-hook stubs 1DE0..1E24).", []),
    'MPS_LOGO ind-cell 0146:0892': ('closed', 'Hand review (2 December 2026), not a mechanical proof: CMP word [0262],0 / JE at 088B skips the call; the cell [0260]/[0262] is static 0 and written nowhere in the module.', []),
    'MPS_LOGO ind-cell 0146:02B6': ('closed', 'Hand review (2 December 2026), not a mechanical proof: MOV AX,[022E] / INC AX / JNE: the jump through [022E] runs only when the word is not FFFFh; the cell is static FFFF:FFFF and written nowhere.', []),
    'MPS_LOGO ind-cell 00DA:001C': ('closed', "MPS_LOGO thunk dispatcher (00DA:000E): the POP CS:[001F] at 0015 rewrites this jump's operand with the return address of the thunk's CALL 000E, so the jump goes through the far pointer in the thunk's own words (the EA templates at 004B + 7 * index filled by the 0491 binder); census-runtime-jumps.tsv and the slot review cover those templates.", []),
    'MPS_LOGO ind-cell 00DA:0035': ('closed', "Same dispatcher, the [7B] != 0 arm: POP CS:[0038] at 0026 rewrites this call's operand with the thunk's return address; the call goes through the thunk's own far pointer (see 00DA:001C).", []),
    'MPS_LOGO mouse-callback 00DA:0500': ('closed', "Hand review (2 December 2026), not a mechanical proof: the mouse-cursor module of MPS_LOGO (00DA:04DA, 0523, 0533, 054A, 0570, 05A7, 05E8, 0602, 0668 and the callback 0677) has no reference: the program's 9A calls into 00DA name only the thunks 0088/00B9/0129 (called from the cursor routines themselves), 0307/030E/0315 (sound), 0352, 0491 and 04C4; the dispatcher's [7B] flag, whose cursor arm calls 0636, is written only inside that module (05A1/05B5/05D5); the 0636 calls through thunk slots 16 and 32 (an MGRAPHIC range MPS_LOGO never binds) are therefore not reached. INT 33h AX=0Ch here would install the handler 0677, itself reached only through that module.", []),
    'MPS_LOGO mouse-callback 00DA:0611': ('closed', "Hand review (2 December 2026), not a mechanical proof: the mouse-cursor module of MPS_LOGO (00DA:04DA, 0523, 0533, 054A, 0570, 05A7, 05E8, 0602, 0668 and the callback 0677) has no reference: the program's 9A calls into 00DA name only the thunks 0088/00B9/0129 (called from the cursor routines themselves), 0307/030E/0315 (sound), 0352, 0491 and 04C4; the dispatcher's [7B] flag, whose cursor arm calls 0636, is written only inside that module (05A1/05B5/05D5); the 0636 calls through thunk slots 16 and 32 (an MGRAPHIC range MPS_LOGO never binds) are therefore not reached. This INT 33h is the generic wrapper 0602.", []),
    'MPS_LOGO ind-cell 00DA:063E': ('closed', "Hand review (2 December 2026), not a mechanical proof: the mouse-cursor module of MPS_LOGO (00DA:04DA, 0523, 0533, 054A, 0570, 05A7, 05E8, 0602, 0668 and the callback 0677) has no reference: the program's 9A calls into 00DA name only the thunks 0088/00B9/0129 (called from the cursor routines themselves), 0307/030E/0315 (sound), 0352, 0491 and 04C4; the dispatcher's [7B] flag, whose cursor arm calls 0636, is written only inside that module (05A1/05B5/05D5); the 0636 calls through thunk slots 16 and 32 (an MGRAPHIC range MPS_LOGO never binds) are therefore not reached.", []),
    'MPS_LOGO ind-cell 00DA:065C': ('closed', "Hand review (2 December 2026), not a mechanical proof: the mouse-cursor module of MPS_LOGO (00DA:04DA, 0523, 0533, 054A, 0570, 05A7, 05E8, 0602, 0668 and the callback 0677) has no reference: the program's 9A calls into 00DA name only the thunks 0088/00B9/0129 (called from the cursor routines themselves), 0307/030E/0315 (sound), 0352, 0491 and 04C4; the dispatcher's [7B] flag, whose cursor arm calls 0636, is written only inside that module (05A1/05B5/05D5); the 0636 calls through thunk slots 16 and 32 (an MGRAPHIC range MPS_LOGO never binds) are therefore not reached.", []),
    'SETUP ind-mem 0000:1E46': ('closed', 'Hand review (2 December 2026), not a mechanical proof: the 14-byte tail at 1E3B (the C1 routine) has no call or word reference (the only match of 1E3B is a coincidence inside CMP BX,[0788] at 0B5A), so the far jump through CS:[003B] never runs.', []),
    'SETUP slot-table L02F5A': ('closed', "Hand review (2 December 2026), not a mechanical proof: slot 108 (the only live-looking one, the lcall 024C:0AC2 of the timer handler at 1086) runs only when [0E34] != 1. [0E34] is stored 1 at 0FC0, before the handler is installed (0FF0); the install routine's own calibration (111A, called only from 0FD8) rewrites it only behind CMP [0E34],1 / JE; its other stores (101F: = [0E37], 1037: = 1) have no call or word reference. The handler therefore always sees 1 and skips the call. The other slots of the run are not bound by any binder of SETUP and are named by no relocated far pointer.", []),
    'MGRAPHIC ind-reg 019C:046D': ('closed', "Hand review (2 December 2026), not a mechanical proof: JMP SI returns through the return address POPped into SI at 03E8 (CALL 03E8 helper); SI is untouched between 03E8 and 046D, so the transfer is the caller's own continuation (a RET).", []),
    'ISOUND.LOG ind-mem 0000:072B': ('not-code', 'initialised data cells in the driver data area after the copyright string (the bytes FF 68 2C ... lie in the zero-filled cell area 06F5..0770); no known code transfers control to them', []),
    'END ind-mem 0000:197E': ('closed', 'Hand review (2 December 2026), not a mechanical proof: the menu / dialog runner at 1901 calls its [BP+6] callback; its callers (229D, 3712, 3895, 3AF8, 3BCB, 3BA2) pass 2200h, 3682h, 372Fh, 3B41h, zero (skipped by CMP [BP+6],0 / JE) or a word of the table at DS:1036 (1013h, 1018h, 1021h for the three entries the index byte selects).', [(0x0000, 0x2200), (0x0000, 0x3682), (0x0000, 0x372F), (0x0000, 0x3B41), (0x0000, 0x1013), (0x0000, 0x1018), (0x0000, 0x1021)]),
    'VGAME ind-mem 0000:CE88': ('closed', 'Hand review (2 December 2026), not a mechanical proof: the index is (AX - 0231h) / 0101h after JA-guards (AX - 231h <= 707h) and a zero-remainder test, so 0..7; the eight table words at CE8D are the targets.', [(0x0000, 0xC968), (0x0000, 0xC96F), (0x0000, 0xC961), (0x0000, 0xC944), (0x0000, 0xC973), (0x0000, 0xC977), (0x0000, 0xCB77), (0x0000, 0xC9AE)]),
    'VGAME ind-mem 1377:0047': ('closed', 'Hand review (2 December 2026), not a mechanical proof: video-mode driver dispatch: [85F2] holds the offset of one of four function records at 1377:0070, 007C, 0088, 0094, stored only by the four set-mode routines (lea bx at 00D5/010D/0129/0150/017B); the only caller of the mode selector (1377:000C, a single 9A at VGAME 0000:0091 after PUSH 004Dh, the letter M) reaches only the record at 007C (the E, C and T records are selected by the letters E, C, T that nothing pushes); the call goes to word +2 of the selected record.', [(0x1377, 0x0287)]),
    'VGAME ind-mem 1377:0050': ('closed', 'Hand review (2 December 2026), not a mechanical proof: video-mode driver dispatch: [85F2] holds the offset of one of four function records at 1377:0070, 007C, 0088, 0094, stored only by the four set-mode routines (lea bx at 00D5/010D/0129/0150/017B); the only caller of the mode selector (1377:000C, a single 9A at VGAME 0000:0091 after PUSH 004Dh, the letter M) reaches only the record at 007C (the E, C and T records are selected by the letters E, C, T that nothing pushes); the call goes to word +4 of the selected record.', [(0x1377, 0x01E0)]),
    'VGAME ind-mem 1377:0059': ('closed', 'Hand review (2 December 2026), not a mechanical proof: video-mode driver dispatch: [85F2] holds the offset of one of four function records at 1377:0070, 007C, 0088, 0094, stored only by the four set-mode routines (lea bx at 00D5/010D/0129/0150/017B); the only caller of the mode selector (1377:000C, a single 9A at VGAME 0000:0091 after PUSH 004Dh, the letter M) reaches only the record at 007C (the E, C and T records are selected by the letters E, C, T that nothing pushes); the call goes to word +6 of the selected record.', [(0x1377, 0x046F)]),
    'VGAME ind-mem 1377:0062': ('closed', 'Hand review (2 December 2026), not a mechanical proof: video-mode driver dispatch: [85F2] holds the offset of one of four function records at 1377:0070, 007C, 0088, 0094, stored only by the four set-mode routines (lea bx at 00D5/010D/0129/0150/017B); the only caller of the mode selector (1377:000C, a single 9A at VGAME 0000:0091 after PUSH 004Dh, the letter M) reaches only the record at 007C (the E, C and T records are selected by the letters E, C, T that nothing pushes); the call goes to word +8 of the selected record.', [(0x1377, 0x0B09)]),
    'F117.COM ind-cell 0000:021C': ('closed', "Hand review (2 December 2026), not a mechanical proof: launcher (design rule 'launcher stays original'): far pointer cells [04ED]/[04EF] are filled at 0100..010B from the header words of the loaded program image (ES:[24h], ES:[18h]); the target is that program's entry, outside F117.COM.", []),
    'F117.COM ind-cell 0000:025A': ('closed', "Hand review (2 December 2026), not a mechanical proof: launcher: far pointer [060C]/[060E] filled at 0483/048C from the loaded child's header words; the target is outside F117.COM.", []),
    'F117.COM ind-cell 0000:03C2': ('closed', "Hand review (2 December 2026), not a mechanical proof: launcher: far pointer [04F1]/[04F3] filled at 0111/0117 from the loaded child's header word ES:[28h]; the target is outside F117.COM.", []),
    'MPS_LOGO ind-cell 0146:1D58': ('closed', "Hand review (2 December 2026), not a mechanical proof: the SIGFPE hook call of MPS_LOGO's signal() (1CB8, no reference anywhere in the module); the cell [0478]/[047A] is static 0 and written nowhere, and signal() has no caller", []),
    "SETUP slot-table L02D66": ("closed", "unbound MGRAPHIC range of SETUP's slot table: dead ranges certified in docs/census-dead-ranges.tsv; slots 5 and 47 are named only by the unreferenced functions 0562 0582 05A3 05CE 070A 0811 (static dead-caller argument, docs/closure-review.md Slot tables)", []),
    "VGAME changed-capture 0000:8D0B": ("not-code", "wrong-program record: the window is START's, not VGAME's "
                                         "(docs/progress.md, rejected records)", []),
    # Nine retf-dispatch sites: 7 MSVC CRT PSP DOS-exit tails (xor ax,ax; push es; push ax; retf -> PSP:0000 INT 20h)
    # and 2 MPS_LOGO medium-model stack helpers returning to far callers (push dx; push cx; retf).
    "DSWAP retf-dispatch 0000:0C8A": ("closed", "CRT _exit PSP:0000 INT 20h return (xor ax,ax; push es; push ax; retf)", []),
    "END retf-dispatch 0000:4DDE": ("closed", "CRT _exit PSP:0000 INT 20h return (xor ax,ax; push es; push ax; retf)", []),
    "MPS_LOGO retf-dispatch 0146:0022": ("closed", "CRT _exit PSP:0000 INT 20h return (xor ax,ax; push es; push ax; retf)", []),
    "PLAYER retf-dispatch 0000:10A2": ("closed", "CRT _exit PSP:0000 INT 20h return (xor ax,ax; push es; push ax; retf)", []),
    "SETUP retf-dispatch 0000:1522": ("closed", "CRT _exit PSP:0000 INT 20h return (xor ax,ax; push es; push ax; retf)", []),
    "START retf-dispatch 0000:8EE8": ("closed", "CRT _exit PSP:0000 INT 20h return (xor ax,ax; push es; push ax; retf)", []),
    "VGAME retf-dispatch 0000:E6CA": ("closed", "CRT _exit PSP:0000 INT 20h return (xor ax,ax; push es; push ax; retf)", []),
    "MPS_LOGO retf-dispatch 0146:02A8": ("closed", "_aFchkstk returns to far caller (push dx; push cx; retf)", []),
    "MPS_LOGO retf-dispatch 0146:1A5F": ("closed", "stackavail returns to far caller (push dx; push cx; retf)", []),
    # All 24 cs-write sites: 12 pinned runtime far-jump operands (docs/census-runtime-jumps.tsv),
    # 2 MPS_LOGO 00DA thunk displacement writes, 4 sound ISR immediate DS-save operand writes,
    # F117.COM data buffer write (05F5+ in 04E5..07B9 data area), and 5 MGRAPHIC scratch table/buffer writes.
    "END cs-write 0000:4BAD": ("closed", "writes saved INT 8 chain far-jump operand at CS:4C51 (census-runtime-jumps.tsv)", []),
    "END cs-write 0000:4BB2": ("closed", "writes saved INT 8 chain far-jump operand at CS:4C53 (census-runtime-jumps.tsv)", []),
    "PLAYER cs-write 026B:0036": ("closed", "writes saved INT 8 chain far-jump operand at CS:020D (census-runtime-jumps.tsv)", []),
    "PLAYER cs-write 026B:003B": ("closed", "writes saved INT 8 chain far-jump operand at CS:020F (census-runtime-jumps.tsv)", []),
    "SETUP cs-write 0000:0FE1": ("closed", "writes saved INT 8 chain far-jump operand at CS:10AF (census-runtime-jumps.tsv)", []),
    "SETUP cs-write 0000:0FE6": ("closed", "writes saved INT 8 chain far-jump operand at CS:10B1 (census-runtime-jumps.tsv)", []),
    "START cs-write 0000:8CC9": ("closed", "writes saved INT 8 chain far-jump operand at CS:8D6D (census-runtime-jumps.tsv)", []),
    "START cs-write 0000:8CCE": ("closed", "writes saved INT 8 chain far-jump operand at CS:8D6F (census-runtime-jumps.tsv)", []),
    "VGAME cs-write 0000:1C2F": ("closed", "writes saved INT 8 chain far-jump operand at CS:1CFD (census-runtime-jumps.tsv)", []),
    "VGAME cs-write 0000:1C34": ("closed", "writes saved INT 8 chain far-jump operand at CS:1CFF (census-runtime-jumps.tsv)", []),
    "VGAME cs-write 1132:003B": ("closed", "writes saved INT 9 chain far-jump operand at CS:0181 (census-runtime-jumps.tsv)", []),
    "VGAME cs-write 1132:003F": ("closed", "writes saved INT 9 chain far-jump operand at CS:0183 (census-runtime-jumps.tsv)", []),
    "MPS_LOGO cs-write 00DA:0015": ("closed", "thunk dispatcher writes disp16 operand of ljmp cs:[disp] at 00DA:001F", []),
    "MPS_LOGO cs-write 00DA:0026": ("closed", "thunk dispatcher writes disp16 operand of lcall cs:[disp] at 00DA:0038", []),
    "ISOUND.117 cs-write 019C:0B07": ("closed", "writes 16-bit immediate operand of mov ax,imm inside ISR at 019C:0B52", []),
    "ISOUND.117 cs-write 019C:0B0E": ("closed", "writes 16-bit immediate operand of mov si,imm inside ISR at 019C:0B4F", []),
    "RSOUND.117 cs-write 023E:092D": ("closed", "writes 16-bit immediate operand of mov ax,imm inside ISR at 023E:0978", []),
    "RSOUND.117 cs-write 023E:0934": ("closed", "writes 16-bit immediate operand of mov si,imm inside ISR at 023E:0975", []),
    "F117.COM cs-write 0000:01E2": ("closed", "copies command-tail driver path into F117.COM data area 05F5+ (DS=CS)", []),
    "MGRAPHIC cs-write 019C:079D": ("closed", "writes MGRAPHIC selector word table CS:[bx*2+0x787] (table in CS data)", []),
    "MGRAPHIC cs-write 019C:0DA7": ("closed", "clears MGRAPHIC RAM row buffer ES:DI starting at 0868 (ES set dynamically)", []),
    "MGRAPHIC cs-write 019C:0DAB": ("closed", "copies into MGRAPHIC RAM row buffer ES:DI at 0868 (ES set dynamically)", []),
    "MGRAPHIC cs-write 019C:0DAF": ("closed", "zero-pads MGRAPHIC RAM row buffer ES:DI at 0868 (ES set dynamically)", []),
    "MGRAPHIC cs-write 019C:12CE": ("closed", "writes MGRAPHIC selector word table CS:[bx*2+0x787] (table in CS data)", []),
}

# Hand-checked flow gaps: "MODULE gap SEG:IP" -> (verdict, note).
GAPS = {
    "END gap 0000:0276": ("closed", "1-byte census boundary slip (sub sp,4 at 0276..0278); matched in matched.c & named-cover"),
    "END gap 0000:14CF": ("closed", "1-byte census boundary slip (mov bp,sp at 14CF..14D0); matched in matched.c & named-cover"),
    "END gap 0000:4182": ("closed", "1-byte census boundary slip (mov bp,sp at 4182..4183); matched in matched.c & named-cover"),
    "END gap 0000:4F92": ("closed", "1-byte census boundary slip (mov bp,sp at 4F92..4F93); matched in matched.c & named-cover"),
    "PLAYER gap 0000:1B9B": ("closed", "1-byte census boundary slip: CMP AL,4Eh at 1B9B..1B9C of the printf flag arm; the census rows 1AD4 (199 B) and 1B9C (26 B) leave its opcode byte 3Ch between them. The row after it (1B9C) is the matched code; the byte is part of the same arm and is read by the original instruction fetch"),
    "PLAYER gap 0000:15B1": ("closed", "1-byte census boundary slip (mul cx at 15B1..15B2); matched in matched.c & named-cover"),
    "VGAME gap 0000:E8F3": ("closed", "1-byte census boundary slip (pop di at E8F3 before E8F4..E8F6); matched in matched.c & named-cover"),
    "VGAME gap 0000:000C": ("not-code", "zero padding bytes (00 00 00 00) in CRT null header 0000..000F"),
    "END gap 0000:4EB9": ("not-code", "relocated DGROUP segment data (fa 05 00) after non-returning call [_exit] before 4EBC"),
    "PLAYER gap 0000:117D": ("not-code", "3-byte CRT DGROUP word (a3 02 00) after non-returning call [_exit] before 1180"),
    "START gap 0000:8FC3": ("not-code", "relocated DGROUP segment data (95 0a 00) after non-returning call [_exit] before 8FC6"),
    "ASOUND.117 gap 01B6:19D3": ("closed", "hardware wait loop (design rule, docs/census-original.tsv): CMP [190Dh],0 / JNE / LOOP, 4000h passes on a flag only the card IRQ handler sets; the DMA test around it (19B3 prefix, 19DC/19DF tail) is matched and proved, the loop stays original code"),
    "ASOUND.117 gap 01B6:1B37": ("closed", "POPF / RET epilogue shared by the IRQ unhook (1AF6) early exit and its last block (1B0D, matched and proved up to this join): a fixture entered here pops the harness return word as the flags word (TF set), so only the two original instructions remain; no state of its own"),
    "DSWAP gap 0225:09E0": ("closed", "binder-filled far-jump slot 52 of the overlay table at DGROUP:08DC (EA 0000:0000 template, 5 bytes each): the binder writes the overlay header entry offsets into it at load (MGRAPHIC entry 52); the target is a matched/closed overlay entry"),
    "DSWAP gap 0225:09EA": ("closed", "binder-filled far-jump slot 54 of the overlay table at DGROUP:08DC (EA 0000:0000 template, 5 bytes each): the binder writes the overlay header entry offsets into it at load (MGRAPHIC entry 54); the target is a matched/closed overlay entry"),
    "DSWAP gap 0225:0AA3": ("closed", "binder-filled far-jump slot 91 of the overlay table at DGROUP:08DC (EA 0000:0000 template, 5 bytes each): the binder writes the overlay header entry offsets into it at load (MISC entry 1); the target is a matched/closed overlay entry"),
    "END gap 05FA:24FE": ("closed", "binder-filled far-jump slot 52 of the overlay table at DGROUP:23FA (EA 0000:0000 template, 5 bytes each): the binder writes the overlay header entry offsets into it at load (MGRAPHIC entry 52); the target is a matched/closed overlay entry"),
    "END gap 05FA:2508": ("closed", "binder-filled far-jump slot 54 of the overlay table at DGROUP:23FA (EA 0000:0000 template, 5 bytes each): the binder writes the overlay header entry offsets into it at load (MGRAPHIC entry 54); the target is a matched/closed overlay entry"),
    "END gap 05FA:25CB": ("closed", "binder-filled far-jump slot 93 of the overlay table at DGROUP:23FA (EA 0000:0000 template, 5 bytes each): the binder writes the overlay header entry offsets into it at load (MISC entry 3); the target is a matched/closed overlay entry"),
    "ISOUND.117 gap 019C:0B57": ("closed", "hardware wait loop (design rule, docs/census-original.tsv): CMP CL,0 / JE spins until the timer handler sets CL; the start (0AE6, 0B42) and its tail (0B5C) are matched and proved, the loop stays original code"),
    "ASOUND.117 gap 01B6:18EE": ("closed", "bare RET (C3): the target of the do-nothing command slots of the overlay's function table (18EF); no state of its own, AX as the caller left it"),
    "ASOUND.117 gap 01B6:1A18": ("closed", "hardware wait loop (design rule, docs/census-original.tsv): the DSP write with wait polls the status port [58]+0Ch for bit 7 clear up to 1000h passes with STI / CLI around each read, then writes AH; the callers 1C81 and 1C94 are matched and proved with this routine as a counted stub"),
    "ASOUND.117 gap 01B6:1A3D": ("closed", "hardware wait loop (design rule, docs/census-original.tsv): the second half of the DSP write with wait at 1A18 (poll the status port until bit 7 clears, write AH, POP SI / POPF / RET)"),
    "ASOUND.117 gap 01B6:1B84": ("closed", "STI-first IRQ handler tail (design rule, docs/census-original.tsv: the handler 1B51 opens with STI, so a body cannot do more than the original): CALL 1BE3 (the next block, matched), JNE past, CALL 1AF6 (the IRQ unhook, matched), the EOI, the nine POPs and IRET"),
    "ASOUND.LOG gap 0000:042F": ("closed", "STI-first timer interrupt (design rule, docs/census-original.tsv: VGAME 01C9B, START 08D0B, END 04BEF): the AdLib driver's INT 8 handler opens with STI, so the run loop admits one more instruction after it and a body cannot do more than the original; its work is matched and proved in the routines it calls (the two frequency-pair writes 0321, the noise step 0333, the tick service 0344) and the handler body stays original code"),
    "ISOUND.LOG gap 0000:06F5": ("not-code", "initialised data cells in the driver data area after the copyright string (zero fill with isolated cell values 01h 07h 02h 12h and the logo note bytes); no known code transfers control to or addresses these bytes"),
    "ISOUND.LOG gap 0000:0703": ("not-code", "initialised data cells in the driver data area after the copyright string (zero fill with isolated cell values 01h 07h 02h 12h and the logo note bytes); no known code transfers control to or addresses these bytes"),
    "ISOUND.LOG gap 0000:0713": ("not-code", "initialised data cells in the driver data area after the copyright string (zero fill with isolated cell values 01h 07h 02h 12h and the logo note bytes); no known code transfers control to or addresses these bytes"),
    "ISOUND.LOG gap 0000:071B": ("not-code", "initialised data cells in the driver data area after the copyright string (zero fill with isolated cell values 01h 07h 02h 12h and the logo note bytes); no known code transfers control to or addresses these bytes"),
    "ISOUND.LOG gap 0000:072B": ("not-code", "initialised data cells in the driver data area after the copyright string (zero fill with isolated cell values 01h 07h 02h 12h and the logo note bytes); no known code transfers control to or addresses these bytes"),
    "MPS_LOGO gap 00DA:0088": ("closed", "MPS_LOGO overlay thunk table entry: CALL 000Eh (the thunk dispatcher, matched) followed by the displacement words it patches and an unbound far-jump template slot (EA 0000:0000) the dispatcher fills (cs-write entries 00DA:0015 and 00DA:0026 closed above); the table is bound at run time"),
    "MPS_LOGO gap 00DA:00B9": ("closed", "MPS_LOGO overlay thunk table entry: CALL 000Eh (the thunk dispatcher, matched) followed by the displacement words it patches and an unbound far-jump template slot (EA 0000:0000) the dispatcher fills (cs-write entries 00DA:0015 and 00DA:0026 closed above); the table is bound at run time"),
    "MPS_LOGO gap 00DA:0129": ("closed", "MPS_LOGO overlay thunk table entry: CALL 000Eh (the thunk dispatcher, matched) followed by the displacement words it patches and an unbound far-jump template slot (EA 0000:0000) the dispatcher fills (cs-write entries 00DA:0015 and 00DA:0026 closed above); the table is bound at run time"),
    "MPS_LOGO gap 0146:0101": ("closed", "C start-up exit(255) arm (design rule 'C start-up', docs/census-original.tsv): after the CRT signature test (word == D6D6h) the optional hook call and PUSH 00FFh / CALL [_exit], a non-returning path; it stays original code with the rest of the start-up"),
    "RSOUND.117 gap 023E:097D": ("closed", "hardware wait loop (design rule, docs/census-original.tsv): CMP CL,0 / JE spins until the timer handler sets CL; the start (090C, 0968) and its tail (0732) are matched and proved, the loop stays original code"),
    "SETUP gap 0000:15F0": ("closed", "C start-up exit(255) arm (design rule 'C start-up', docs/census-original.tsv): after the CRT signature test (word == D6D6h) the optional hook call and PUSH 00FFh / CALL [_exit], a non-returning path; it stays original code with the rest of the start-up"),
    "SETUP gap 024C:0AC2": ("closed", "far-jump slot 108 of the overlay table at DGROUP:08A6 is an unbound template (EA 0000:0000): no shipped overlay binds index 108 and no direct far call names it (slot review, docs/closure-review.md)"),
    "START gap 0A95:6ABC": ("closed", "binder-filled far-jump slot 52 of the overlay table at DGROUP:69B8 (EA 0000:0000 template, 5 bytes each): the binder writes the overlay header entry offsets into it at load (MGRAPHIC entry 52); the target is a matched/closed overlay entry"),
    "START gap 0A95:6AD0": ("closed", "binder-filled far-jump slot 56 of the overlay table at DGROUP:69B8 (EA 0000:0000 template, 5 bytes each): the binder writes the overlay header entry offsets into it at load (MGRAPHIC entry 56); the target is a matched/closed overlay entry"),
    "START gap 0A95:6B89": ("closed", "binder-filled far-jump slot 93 of the overlay table at DGROUP:69B8 (EA 0000:0000 template, 5 bytes each): the binder writes the overlay header entry offsets into it at load (MISC entry 3); the target is a matched/closed overlay entry"),
    "VGAME gap 0000:E79B": ("closed", "C start-up exit(255) arm (design rule 'C start-up', docs/census-original.tsv): after the CRT signature test (word == D6D6h) the optional hook call and PUSH 00FFh / CALL [_exit], a non-returning path; it stays original code with the rest of the start-up"),
    "VGAME gap 1E42:021E": ("closed", "binder-filled far-jump slot 52 of the overlay table at DGROUP:011A (EA 0000:0000 template, 5 bytes each): the binder writes the overlay header entry offsets into it at load (MGRAPHIC entry 52); the target is a matched/closed overlay entry"),
    "VGAME gap 1E42:0228": ("closed", "binder-filled far-jump slot 54 of the overlay table at DGROUP:011A (EA 0000:0000 template, 5 bytes each): the binder writes the overlay header entry offsets into it at load (MGRAPHIC entry 54); the target is a matched/closed overlay entry"),
    "VGAME gap 1E42:02EB": ("closed", "binder-filled far-jump slot 93 of the overlay table at DGROUP:011A (EA 0000:0000 template, 5 bytes each): the binder writes the overlay header entry offsets into it at load (MISC entry 3); the target is a matched/closed overlay entry"),
}


if __name__ == "__main__":
    sys.exit(main())
