#!/usr/bin/env python3
"""mac_cpu_check.py - our 68020 interpreter (src/mac/m68k.c) against another emulator (R144).

    py tools/mac_cpu_check.py --app MACAPP --dll build/m68k_check.dll [--states 24]

Every different instruction of the Macintosh program's own code (MACAPP: its resource fork, the user's own copy; py -m pip install unicorn
capstone) is run on its own from random registers and memory, in ours and in Unicorn (QEMU's 68020), and the registers, the condition codes
and the memory it wrote are compared. Branches are taken and not taken, shifts get every count that occurs. Not compared, because the
processor's manual leaves them undefined: the flags N and V of the decimal instructions (which get decimal digits only), and everything
but V after a division that overflows. System calls and floating point are left out: ours stops on the one and the program's drawing code
has none of the other. Left out too is what the other emulator gets wrong (see misread); tests/test_mac_machine.c holds ours to the
manual there.

    py tools/mac_cpu_check.py --dll build/m68k_check.dll --vectors tests/m68k_vectors.h

writes the table of that test instead: instructions picked at random from the processor's whole set (none comes from the Macintosh
program), each with a number for what the other emulator made of it. The DLL is src/mac/m68k.c with m68k_run exported (cl /LD /O2 m68k.c
/link /EXPORT:m68k_run).
"""
from __future__ import annotations

import argparse
import ctypes
import os
import random
import struct
import sys
from concurrent.futures import ProcessPoolExecutor

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from mac_sounds import fork_from_container                          # noqa: E402
from mac_palette_check import resources                             # noqa: E402

SIZE, CODE, DATA, ALL = 0x40000, 0x100000, 0x20000, 0x2000000       # every run has its code at a new address: Unicorn keeps its translations


class State(ctypes.Structure):
    _fields_ = [('d', ctypes.c_uint32 * 8), ('a', ctypes.c_uint32 * 8), ('pc', ctypes.c_uint32), ('x', ctypes.c_uint8), ('n', ctypes.c_uint8),
                ('z', ctypes.c_uint8), ('v', ctypes.c_uint8), ('c', ctypes.c_uint8), ('mem', ctypes.c_void_p), ('size', ctypes.c_uint32),
                ('stop', ctypes.c_int), ('count', ctypes.c_uint64), ('user', ctypes.c_void_p), ('trap', ctypes.c_void_p), ('error', ctypes.c_char * 160)]


DECIMAL = ('abcd', 'sbcd', 'nbcd')
VMEM, VCODE = 0x10000, 0xF000                                       # the table's runs: 64 KB of memory, the instruction at F000h


def misread(code: bytes) -> bool:
    """What QEMU does against the processor's manual (found with random instructions, 29 Dec 2026; read against its translate.c). It
    tells arithmetic from logical word shifts of memory by bit 3, which belongs to the address form, and never sets V for such an asl;
    -(a7) moves by one byte instead of two in subx, addx, abcd and sbcd; jsr (a7) jumps to the address after the push."""
    word = code[0] << 8 | code[1]
    if word & 0xFCC0 == 0xE0C0:
        logical, left = word >> 9 & 1, word >> 8 & 1
        return logical != (word >> 3 & 1) or bool(left and not logical)
    if word >> 12 in (8, 9, 0xC, 0xD) and word & 0x1F8 == 0x108:
        return word & 7 == 7 or word >> 9 & 7 == 7
    return word == 0x4E97


def undefined(name: str, flags: int) -> int:
    """The flags to compare."""
    return 0x15 if name.startswith(DECIMAL) else 2 if name.startswith('div') and flags & 2 else 31


def vector_state(n: int, decimal: bool):
    """Registers, flags and memory of row n of the table; tests/test_mac_machine.c makes the same ones."""
    x = (n * 2654435761 + 1) & 0xFFFFFFFF
    def rnd():
        nonlocal x
        x ^= x << 13 & 0xFFFFFFFF
        x ^= x >> 17
        x ^= x << 5 & 0xFFFFFFFF
        return x
    only = 0x77777777 if decimal else 0xFFFFFFFF
    d = []
    for _ in range(8):
        kind, v = rnd() % 6, rnd()
        d.append((v if kind < 2 else v % 40 if kind == 2 else 0 if kind == 3 else (v % 600 - 300) & 0xFFFFFFFF if kind == 4 else 0xFFFF8000) & only)
    a = [0x5000 + 2 * (rnd() % 0x400) for _ in range(8)]
    flags = rnd() & 31
    return d, a, flags


def vector_mark(regs, pc: int, flags: int, mem: bytes) -> int:
    h = 2166136261
    for v in [*regs, pc, flags, *struct.unpack('>%dI' % (len(mem) // 4), mem)]:
        h = ((h ^ v) * 16777619) & 0xFFFFFFFF
    return h


def vectors(lib, path: str, seed: int) -> int:
    import capstone
    import unicorn
    from unicorn import m68k_const as reg
    md = capstone.Cs(capstone.CS_ARCH_M68K, capstone.CS_MODE_M68K_020 | capstone.CS_MODE_BIG_ENDIAN)
    dn = [reg.UC_M68K_REG_D0 + k for k in range(8)]
    an = [reg.UC_M68K_REG_A0 + k for k in range(8)]
    rng = random.Random(seed)
    of: dict[str, int] = {}
    rows, differ = [], []
    plain = bytes((i * i * 7 + i * 31 + (i >> 3)) & 0xFF for i in range(VMEM))
    for _ in range(400000):
        if len(rows) == 900:
            break
        word = rng.randrange(0x10000)
        if word >> 12 in (0xA, 0xF) or misread(struct.pack('>H', word)):
            continue
        ext = [rng.choice((rng.randrange(0x10000), rng.randrange(0x40), rng.randrange(0x4000, 0x6000))) for _ in range(4)]
        for k, w in enumerate(ext):                                 # as an index word: not one the manual calls reserved
            if w & 0x100 and (not w & 0x30 or w & 8 or w & 7 == 4 or w & 0x44 == 0x44):
                ext[k] = w & ~0x100
        i = next(md.disasm(struct.pack('>5H', word, *ext), 0, 1), None)
        if i is None or i.mnemonic == 'dc.w' or of.get(i.mnemonic, 0) >= 8:
            continue
        name, code = i.mnemonic, bytes(i.bytes)
        if name.startswith('sbcd') or word & 0xF1FF == 0x013C or word == 0x4E5F:
            continue                                                # capstone reads sbcd and btst dn,#n a word too long; what unlk a7 leaves is not defined
        decimal = name.startswith(DECIMAL)
        d, a, flags = vector_state(len(rows), decimal)
        mem = bytearray(b & 0x77 for b in plain) if decimal else bytearray(plain)
        mem[VCODE:VCODE + 48] = (code + b'\x42\xf8\x7f\xf0' + b'\x4e\x71' * 24)[:48]          # then move.w ccr,$7FF0
        mine = ctypes.create_string_buffer(bytes(mem), VMEM)
        s = State()
        s.d[:], s.a[:], s.pc = d, a, VCODE
        s.x, s.n, s.z, s.v, s.c = (flags >> k & 1 for k in (4, 3, 2, 1, 0))
        s.mem, s.size = ctypes.addressof(mine), VMEM
        lib.m68k_run(ctypes.byref(s), 0xFFFFFFFF, 1)
        if s.error and b'still running' not in s.error:
            continue                                                # ours has only what the program needs; an address outside the memory
        uc = unicorn.Uc(unicorn.UC_ARCH_M68K, unicorn.UC_MODE_BIG_ENDIAN)
        uc.ctl_set_cpu_model(reg.UC_CPU_M68K_M68020)
        uc.mem_map(0, VMEM)
        uc.mem_write(0, bytes(mem))
        for k in range(8):
            uc.reg_write(dn[k], d[k])
        uc.reg_write(reg.UC_M68K_REG_SR, 0x2700 | flags)
        for k in range(8):
            uc.reg_write(an[k], a[k])
        try:
            uc.emu_start(VCODE, 0xFFFFFFFF, count=1)
            pc = uc.reg_read(reg.UC_M68K_REG_PC)
            regs = [uc.reg_read(r) for r in dn + an]
            after = bytes(uc.mem_read(0, VMEM))
            if pc == VCODE + len(code):
                uc.emu_start(pc, 0xFFFFFFFF, count=1)
                fl = uc.mem_read(0x7FF1, 1)[0] & 31
            else:
                fl = flags                                          # a jump leaves them alone
        except unicorn.UcError:
            continue
        mask = undefined(name, fl)
        want = vector_mark(regs, pc, fl & mask, after)
        got = vector_mark(list(s.d) + list(s.a), s.pc, (s.x << 4 | s.n << 3 | s.z << 2 | s.v << 1 | s.c) & mask, bytes(mine))
        if want != got:
            differ.append('%s [%s]' % (i.mnemonic + ' ' + i.op_str, code.hex()))
            continue
        of[name] = of.get(name, 0) + 1
        words = struct.unpack('>%dH' % (len(code) // 2), code)
        rows.append('{%d,%d,%d,0x%08X,{%s}}, /* %s %s */' % (len(words), mask, decimal, want, ','.join('0x%04X' % v for v in words), i.mnemonic, i.op_str))
    print('%d rows, %d kinds of instruction, %d differ' % (len(rows), len(of), len(differ)))
    for line in differ[:20]:
        print('   ', line)
    if differ:
        return 1
    with open(path, 'w', encoding='ascii', newline='\n') as f:
        f.write('/* Written by tools/mac_cpu_check.py --vectors: random 68020 instructions and what another emulator (Unicorn %s) made of them.\n'
                ' * None comes from the Macintosh program. {words, flags to compare, decimal digits only, mark of the result, {the instruction}} */\n' % unicorn.__version__)
        f.write('\n'.join(rows) + '\n')
    return 0


def compare(part) -> tuple:
    """Some of the instructions, each from STATES starting points, in both."""
    items, dll, states, seed = part
    import unicorn
    from unicorn import m68k_const as reg
    lib = ctypes.CDLL(dll)
    lib.m68k_run.argtypes = [ctypes.POINTER(State), ctypes.c_uint32, ctypes.c_uint64]
    rng = random.Random(seed)
    uc = unicorn.Uc(unicorn.UC_ARCH_M68K, unicorn.UC_MODE_BIG_ENDIAN)
    uc.ctl_set_cpu_model(reg.UC_CPU_M68K_M68020)
    uc.mem_map(0, ALL)
    dn = [reg.UC_M68K_REG_D0 + k for k in range(8)]
    an = [reg.UC_M68K_REG_A0 + k for k in range(8)]
    back = [bytes(rng.randrange(256) for _ in range(0x1000)) * (SIZE // 0x1000) for _ in range(2)]
    digits = bytes(b & 0x77 for b in back[0])
    mine = ctypes.create_string_buffer(ALL)
    far, nothing, touched = ctypes.addressof(mine) + SIZE, bytes(CODE - SIZE), []       # memory a run starts with empty
    uc.hook_add(unicorn.UC_HOOK_MEM_WRITE, lambda *_: touched.append(1), begin=SIZE, end=CODE - 1)

    def far_memory() -> bool:
        """The same in both? Then empty in both for the next run."""
        got = ctypes.string_at(far, len(nothing))
        if not touched and got == nothing:
            return True
        same = got == bytes(uc.mem_read(SIZE, len(nothing)))
        ctypes.memmove(far, nothing, len(nothing))
        uc.mem_write(SIZE, nothing)
        touched.clear()
        return same
    at_code = CODE
    bad: dict[str, list[str]] = {}
    ran = skipped = 0
    ours_no: dict[str, str] = {}
    for code, text in items:
        name = text.split(' ')[0]
        for turn in range(states):
            base = bytearray(digits if name.startswith(DECIMAL) else back[turn & 1])
            # addresses in the middle of memory, and small numbers often: loops, shifts and indexes then stay in range
            d = [rng.choice((rng.getrandbits(32), rng.randrange(-300, 300) & 0xFFFFFFFF, rng.randrange(0, 40), 0, 0x7FFF, 0xFFFF8000, 0x80, 0x80000000)) for _ in range(8)]
            ad = [DATA + 2 * rng.randrange(-0x800, 0x800) for _ in range(8)]
            if name.startswith(DECIMAL):
                d = [v & 0x77777777 for v in d]
            flags = rng.randrange(32)
            code_at, at_code = at_code, at_code + 32
            if at_code > ALL:
                raise SystemExit('too many runs for the memory: fewer --states')
            c = bytearray(code)
            # absolute addresses are the program's globals: bring them into this memory
            for k in range(2, len(c) - 3, 2):
                v = struct.unpack('>I', c[k:k + 4])[0]
                if v >= 0xFFFC0000:
                    c[k:k + 4] = struct.pack('>I', DATA + (v & 0xFFF))
            put = (bytes(c) + b'\x42\xf8\x7f\xf0' + b'\x4e\x71' * 16)[:32]      # then move.w ccr,$7FF0: the flags as a program sees them
            uc.mem_write(0, bytes(base))
            uc.mem_write(code_at, put)
            for k in range(8):
                uc.reg_write(dn[k], d[k])
                uc.reg_write(an[k], ad[k])
            uc.reg_write(reg.UC_M68K_REG_SR, 0x2700 | flags)
            uc.reg_write(an[7], ad[7])
            ctypes.memmove(mine, bytes(base), SIZE)
            ctypes.memmove(ctypes.addressof(mine) + code_at, put, 32)
            s = State()
            s.d[:], s.a[:], s.pc = d, ad, code_at
            s.x, s.n, s.z, s.v, s.c = flags >> 4 & 1, flags >> 3 & 1, flags >> 2 & 1, flags >> 1 & 1, flags & 1
            s.mem, s.size = ctypes.addressof(mine), ALL
            lib.m68k_run(ctypes.byref(s), 0xFFFFFFFF, 1)
            straight = s.pc == code_at + len(c)
            err = s.error.decode()
            if err and 'still running' not in err:
                if 'outside' in err or 'division by zero' in err:
                    skipped += 1
                else:
                    ours_no[name] = err
                far_memory()                                        # what it wrote before it stopped
                continue
            try:
                if straight:
                    s.error = b''
                    lib.m68k_run(ctypes.byref(s), 0xFFFFFFFF, 1)
                uc.emu_start(code_at, s.pc, count=2 if straight else 1)                # not beyond it: what lies at a jump's target is not code
            except unicorn.UcError:
                skipped += 1
                far_memory()                                        # what either wrote where theirs refused
                continue
            theirs = [uc.reg_read(r) for r in dn + an] + [uc.reg_read(reg.UC_M68K_REG_PC)]
            ours = list(s.d) + list(s.a) + [s.pc]
            got, want = ctypes.string_at(mine, SIZE), bytes(uc.mem_read(0, SIZE))
            f1, f2 = want[0x7FF1] & 31, got[0x7FF1] & 31
            mask = undefined(name, f1 | f2)
            ran += 1
            why, far_same = '', far_memory()
            if theirs != ours:
                why = 'registers ' + ' '.join('%s%d %X/%X' % ('dap'[k >> 3], k & 7, x, y) for k, (x, y) in enumerate(zip(theirs, ours)) if x != y)
            elif straight and (f1 ^ f2) & mask:
                why = 'flags XNZVC %s/%s' % (format(f1, '05b'), format(f2, '05b'))
            elif want[:0x7FF0] != got[:0x7FF0] or want[0x7FF2:] != got[0x7FF2:] or not far_same:
                why = 'memory'
            if why:
                bad.setdefault(name, []).append('%s [%s] d %s a %s flags %s: %s' % (text, code.hex(), ' '.join('%X' % v for v in d), ' '.join('%X' % v for v in ad), format(flags, '05b'), why))
    return ran, skipped, ours_no, bad


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--app')
    ap.add_argument('--dll', required=True)
    ap.add_argument('--states', type=int, default=24)
    ap.add_argument('--seed', type=int, default=1)
    ap.add_argument('--vectors')
    a = ap.parse_args()
    if a.vectors:
        lib = ctypes.CDLL(os.path.abspath(a.dll))
        lib.m68k_run.argtypes = [ctypes.POINTER(State), ctypes.c_uint32, ctypes.c_uint64]
        return vectors(lib, a.vectors, a.seed)
    if not a.app:
        ap.error('--app is needed')
    import capstone
    fork = fork_from_container(open(a.app, 'rb').read())
    md = capstone.Cs(capstone.CS_ARCH_M68K, capstone.CS_MODE_M68K_020 | capstone.CS_MODE_BIG_ENDIAN)
    seen: dict[bytes, str] = {}
    for kind, rid, data in resources(fork):
        if kind != b'CODE' or rid < 2:
            continue
        at = 4
        while at < len(data) - 1:
            if data[at] >> 4 in (0xA, 0xF):                         # system calls, floating point
                at += 2
                continue
            i = next(md.disasm(data[at:at + 22], 0, 1), None)
            if i is None or i.mnemonic == 'dc.w':
                at += 2
                continue
            if not misread(bytes(i.bytes)):
                seen.setdefault(bytes(i.bytes), '%s %s' % (i.mnemonic, i.op_str))
            at += len(i.bytes)
    items, n = list(seen.items()), 48                               # in pieces, side by side: a minute's work in a few seconds
    pieces = [(items[k::n], os.path.abspath(a.dll), a.states, a.seed * 1000 + k) for k in range(n)]
    ran = skipped = 0
    ours_no: dict[str, str] = {}
    bad: dict[str, list[str]] = {}
    with ProcessPoolExecutor(max(1, min(12, (os.cpu_count() or 2) // 2))) as pool:
        for r, s, no, differ in pool.map(compare, pieces):
            ran, skipped = ran + r, skipped + s
            ours_no.update(no)
            for name, lines in differ.items():
                bad.setdefault(name, []).extend(lines)
    print('%d different instructions, %d runs compared, %d left out (an address outside the memory, a division by zero)' % (len(seen), ran, skipped))
    for n, e in sorted(ours_no.items()):
        print('ours does not have %s: %s' % (n, e))
    for n, e in sorted(bad.items()):
        print('%s: %d differ, such as' % (n, len(e)))
        for line in e[:2]:
            print('   ', line)
    return 1 if bad else 0


if __name__ == '__main__':
    sys.exit(main())
