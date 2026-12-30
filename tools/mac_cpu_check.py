#!/usr/bin/env python3
"""mac_cpu_check.py - our 68020 interpreter (src/mac/m68k.c) against another emulator (R144).

    py tools/mac_cpu_check.py --app MACAPP --dll build/m68k_check.dll [--states 40]

Every different instruction of the Macintosh program's own code (MACAPP: its resource fork, the user's own copy; py -m pip install unicorn
capstone) is run on its own from random registers and memory, in ours and in Unicorn (QEMU's 68020), and the registers, the condition codes
and the memory it wrote are compared. Branches are taken and not taken, shifts get every count that occurs. Not compared, because the
processor's manual leaves them undefined: the flags N and V of the decimal instructions, and everything but V after a division that
overflows. System calls and floating point are left out: ours stops on the one and the program's drawing code has none of the other.
"""
from __future__ import annotations

import argparse
import ctypes
import os
import random
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from mac_sounds import fork_from_container                          # noqa: E402
from mac_palette_check import resources                             # noqa: E402

SIZE, CODE, DATA, ALL = 0x40000, 0x100000, 0x20000, 0x2000000       # every run has its code at a new address: Unicorn keeps its translations


class State(ctypes.Structure):
    _fields_ = [('d', ctypes.c_uint32 * 8), ('a', ctypes.c_uint32 * 8), ('pc', ctypes.c_uint32), ('x', ctypes.c_uint8), ('n', ctypes.c_uint8),
                ('z', ctypes.c_uint8), ('v', ctypes.c_uint8), ('c', ctypes.c_uint8), ('mem', ctypes.c_void_p), ('size', ctypes.c_uint32),
                ('stop', ctypes.c_int), ('count', ctypes.c_uint64), ('user', ctypes.c_void_p), ('trap', ctypes.c_void_p), ('error', ctypes.c_char * 160)]


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--app', required=True)
    ap.add_argument('--dll', required=True)
    ap.add_argument('--states', type=int, default=40)
    ap.add_argument('--seed', type=int, default=1)
    a = ap.parse_args()
    import capstone
    import unicorn
    from unicorn import m68k_const as reg
    lib = ctypes.CDLL(os.path.abspath(a.dll))
    lib.m68k_run.argtypes = [ctypes.POINTER(State), ctypes.c_uint32, ctypes.c_uint64]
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
            seen.setdefault(bytes(i.bytes), '%s %s' % (i.mnemonic, i.op_str))
            at += len(i.bytes)
    rng = random.Random(a.seed)
    uc = unicorn.Uc(unicorn.UC_ARCH_M68K, unicorn.UC_MODE_BIG_ENDIAN)
    uc.ctl_set_cpu_model(reg.UC_CPU_M68K_M68020)
    uc.mem_map(0, ALL)
    dn = [reg.UC_M68K_REG_D0 + k for k in range(8)]
    an = [reg.UC_M68K_REG_A0 + k for k in range(8)]
    back = [bytes(rng.randrange(256) for _ in range(0x1000)) * (SIZE // 0x1000) for _ in range(2)]
    mine = ctypes.create_string_buffer(ALL)
    at_code = CODE
    bad: dict[str, list[str]] = {}
    ran = skipped = 0
    ours_no: dict[str, str] = {}
    for code, text in seen.items():
        name = text.split(' ')[0]
        for turn in range(a.states):
            base = bytearray(back[turn & 1])
            # addresses in the middle of memory, and small numbers often: loops, shifts and indexes then stay in range
            d = [rng.choice((rng.getrandbits(32), rng.randrange(-300, 300) & 0xFFFFFFFF, rng.randrange(0, 40), 0, 0x7FFF, 0xFFFF8000, 0x80, 0x80000000)) for _ in range(8)]
            ad = [DATA + 2 * rng.randrange(-0x800, 0x800) for _ in range(8)]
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
                continue
            try:
                if straight:
                    s.error = b''
                    lib.m68k_run(ctypes.byref(s), 0xFFFFFFFF, 1)
                uc.emu_start(code_at, s.pc, count=2 if straight else 1)                # not beyond it: what lies at a jump's target is not code
            except unicorn.UcError:
                skipped += 1
                continue
            theirs = [uc.reg_read(r) for r in dn + an] + [uc.reg_read(reg.UC_M68K_REG_PC)]
            ours = list(s.d) + list(s.a) + [s.pc]
            got, want = ctypes.string_at(mine, SIZE), bytes(uc.mem_read(0, SIZE))
            f1, f2 = want[0x7FF1] & 31, got[0x7FF1] & 31
            mask = 31
            if name.startswith(('abcd', 'sbcd', 'nbcd')):
                mask = 0x15
            if name.startswith('div') and (f1 & 2 or f2 & 2):
                mask = 2
            ran += 1
            why = ''
            if theirs != ours:
                why = 'registers ' + ' '.join('%s%d %X/%X' % ('dap'[k >> 3], k & 7, x, y) for k, (x, y) in enumerate(zip(theirs, ours)) if x != y)
            elif straight and (f1 ^ f2) & mask:
                why = 'flags XNZVC %s/%s' % (format(f1, '05b'), format(f2, '05b'))
            elif want[:0x7FF0] != got[:0x7FF0] or want[0x7FF2:] != got[0x7FF2:]:
                why = 'memory'
            if why:
                bad.setdefault(name, []).append('%s [%s] d %s a %s flags %s: %s' % (text, code.hex(), ' '.join('%X' % v for v in d), ' '.join('%X' % v for v in ad), format(flags, '05b'), why))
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
