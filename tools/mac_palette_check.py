#!/usr/bin/env python3
"""mac_palette_check.py - our Macintosh flight colours against the Macintosh program's own code (R144).

    py tools/mac_palette_check.py --app MACAPP --vgame VGAME_IMAGE --model build/test_mac_palette.exe

MACAPP is the resource fork of the Macintosh program ('F117a Stealth Fighter 2.0', release 2.3.2; AppleDouble, AppleSingle or a raw
fork, as an unpacked archive leaves it) and VGAME_IMAGE the raw image tools/unpack.py --dump-bin makes of the DOS VGAME.EXE. Both are
the user's own copies; nothing of them is written anywhere.

The program's 68000 code is run in an emulator (py -m pip install unicorn), its global data unpacked by the same rules its start-up code uses
(CODE 1:00118): the table set-up (CODE 2:0580C), the theatre rows and the first table (CODE 2:05D8C), the steps before the start
(CODE 13:06D74's loop), the clock's steps (CODE 13:07468) and the outside view's eight colours (CODE 2:05FC2), for both times of day
by the clock and by hand, the three theatre kinds, every start count and clocks into the night. After each stretch the colours for entries 60h-FFh are read from its colour table and compared with
the ones our program shows for the same flight (tests/test_mac_palette.c --model, which steps the DOS palette as VGAME does).
"""
from __future__ import annotations

import argparse
import os
import struct
import subprocess
import sys
import tempfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from mac_sounds import fork_from_container                          # noqa: E402

A5 = 0x200000                                                       # where the global data ends; the segments are loaded below it
CTAB_HANDLE, CTAB = 0x300000, 0x300100
STACK, RETURN, STRINGS = 0x3F0000, 0x3FF000, 0x10000
SEG = {n: 0x20000 + 0x10000 * n for n in range(1, 14)}
G_NIGHT, G_BY_HAND, G_KIND, G_COCKPIT, G_CLOCK = 0xFFFFB8E2, 0xFFFFE72C, 0xFFFFE716, 0xFFFFB8E4, 0xFFFFCC7E
G_CTAB, G_QUIET = 0xFFFFAC7E, 0xFFFFCB68


def resources(fork: bytes):
    d_off, m_off, d_len, m_len = struct.unpack('>IIII', fork[:16])
    m = fork[m_off:m_off + m_len]
    t_off = struct.unpack('>H', m[24:26])[0]
    t = m[t_off:]
    for i in range(struct.unpack('>H', t[:2])[0] + 1):
        kind, count, refs = struct.unpack('>4sHH', t[2 + 8 * i:10 + 8 * i])
        for k in range(count + 1):
            e = t[refs + 12 * k:refs + 12 * k + 8]
            rid = struct.unpack('>h', e[:2])[0]
            at = d_off + (struct.unpack('>I', e[4:8])[0] & 0xFFFFFF)
            n = struct.unpack('>I', fork[at:at + 4])[0]
            yield kind, rid, fork[at + 4:at + 4 + n]


class Mac:
    """The program's memory and the emulator."""

    def __init__(self, fork: bytes):
        from unicorn import Uc, UC_ARCH_M68K, UC_HOOK_INTR, UC_MODE_BIG_ENDIAN
        from unicorn.m68k_const import UC_CPU_M68K_M68020
        from unicorn import m68k_const as reg
        self.reg = reg
        res = {(k, i): d for k, i, d in resources(fork)}
        code0 = res[b'CODE', 0]
        below = struct.unpack('>I', code0[4:8])[0]
        data, zero = res[b'DATA', 0], res[b'ZERO', 0]
        world, i, j = bytearray(), 0, 0
        while len(world) < below:                                   # CODE 1:00142: words, a zero word followed by a run of zeroes
            w = data[i:i + 2]
            i += 2
            world += w
            if w == b'\0\0':
                n = struct.unpack('>H', zero[j:j + 2])[0]
                j += 2
                world += bytes(n)
        if len(world) != below:
            raise SystemExit('the global data does not unpack to its size: not the program this check knows')
        self.uc = Uc(UC_ARCH_M68K, UC_MODE_BIG_ENDIAN)
        self.uc.ctl_set_cpu_model(UC_CPU_M68K_M68020)               # the program needs a 68020
        self.uc.mem_map(0, 0x400000)
        self.world = bytes(world)
        self.table = code0[16:]
        for n in SEG:
            self.uc.mem_write(SEG[n], self.relocate(res[b'CODE', n], res.get((b'CREL', n), b''), STRINGS) if (b'CODE', n) in res else b'')
        self.uc.mem_write(STRINGS, res[b'STRS', 0])
        self.uc.mem_write(A5 + 0x20, self.jump_table())
        self.uc.mem_write(RETURN, b'\x4e\x71' * 8)
        self.traps = []
        self.uc.hook_add(UC_HOOK_INTR, self.trap)
        self.reset()

    @staticmethod
    def relocate(code: bytes, crel: bytes, strings: int) -> bytes:
        """CODE 1:00194: a list of offsets of 32-bit addresses; an odd one is relative to the strings, an even one to A5."""
        b = bytearray(code)
        for k in range(0, len(crel) - 1, 2):
            at = struct.unpack('>H', crel[k:k + 2])[0]
            add = strings if at & 1 else A5
            at &= 0xFFFE
            v = struct.unpack('>I', b[at:at + 4])[0]
            b[at:at + 4] = struct.pack('>I', (v + add) & 0xFFFFFFFF)
        return bytes(b)

    def jump_table(self) -> bytes:
        out = bytearray()
        for k in range(0, len(self.table) - 7, 8):
            offset, _, seg, _ = struct.unpack('>HHHH', self.table[k:k + 8])
            out += struct.pack('>HHI', seg, 0x4EF9, SEG.get(seg, RETURN) + 4 + offset)   # the entry as the segment loader leaves it: jmp
        return bytes(out)

    def reset(self) -> None:
        self.uc.mem_write(A5 - len(self.world), self.world)
        self.uc.mem_write(CTAB_HANDLE, struct.pack('>I', CTAB))
        self.uc.mem_write(CTAB, bytes(8 + 8 * 256))
        self.put(G_CTAB, CTAB_HANDLE, 4)
        self.put(G_QUIET, 1, 2)                                     # the screen is not touched: only the colour table is wanted

    def at(self, a: int) -> int:
        return (A5 + a) & 0xFFFFFFFF

    def put(self, a: int, v: int, n: int) -> None:
        self.uc.mem_write(self.at(a), v.to_bytes(n, 'big'))

    def trap(self, uc, intno, _user) -> None:
        pc = uc.reg_read(self.reg.UC_M68K_REG_PC)
        raise RuntimeError('exception %d at %X' % (intno, pc))

    def call(self, seg: int, at: int, args: bytes = b'') -> None:
        r = self.reg
        sp = STACK - len(args) - 4
        self.uc.mem_write(sp, struct.pack('>I', RETURN) + args)
        self.uc.reg_write(r.UC_M68K_REG_A7, sp)
        self.uc.reg_write(r.UC_M68K_REG_A5, A5)
        self.uc.reg_write(r.UC_M68K_REG_A6, STACK + 0x100)
        self.uc.emu_start(SEG[seg] + at, RETURN)
        if self.uc.reg_read(r.UC_M68K_REG_PC) != RETURN:
            raise RuntimeError('CODE %d:%05X did not return' % (seg, at))

    def colours(self) -> str:
        b = self.uc.mem_read(CTAB + 8 + 8 * 0x60, 8 * 0xA0)
        return ''.join('%02X%02X%02X' % (b[8 * k + 2], b[8 * k + 4], b[8 * k + 6]) for k in range(0xA0))


def mac_flight(mac: Mac, night: int, by_hand: int, kind: int, n: int, clocks: list[int]) -> list[str]:
    mac.reset()
    mac.put(G_NIGHT, night, 2)
    mac.put(G_BY_HAND, by_hand, 2)
    mac.put(G_COCKPIT, 0, 2)
    mac.put(G_KIND, kind, 2)
    mac.call(2, 0x580C)                                             # once, when the program starts
    mac.call(2, 0x5D8C)                                             # when the flight is set up
    table = 0xFFFEC676 if night else 0xFFFEBE36
    for _ in range(0 if by_hand else 2 * n):                        # CODE 13:06DDA: the steps before the start
        mac.call(2, 0x602C, struct.pack('>IHH', mac.at(table), 0x50, 0xB0))
    out, t = [], 0
    for upto in clocks:
        while t < upto:
            t += 1
            if t & 15 == 0:                                         # it leaves at once for any other value
                mac.put(G_CLOCK, t, 2)
                mac.call(13, 0x7468)
        mac.call(2, 0x5FC2)                                         # the view goes outside: 98h-9Fh are put back
        out.append(mac.colours())
    return out


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--app', required=True)
    ap.add_argument('--vgame', required=True)
    ap.add_argument('--model', required=True)
    a = ap.parse_args()
    fork = fork_from_container(open(a.app, 'rb').read())
    if not fork:
        raise SystemExit(a.app + ' holds no resource fork')
    mac = Mac(fork)
    image = open(a.vgame, 'rb').read()
    row = mac.world[-(0x1000000 - 0xFEBE36):][1:96:2]                # its day table's first colours, one byte a value
    at = image.find(row)
    if at < 0:
        raise SystemExit('the DOS program does not hold the same tables')
    ds = image[at - (0x164A + 0xF0):][:0x10000]
    clocks = [0, 15, 16, 17, 48, 200, 1000] + list(range(1712, 4000, 16))      # every step while the colours come to rest, for every start count
    flights = [(night, 0, kind, n) for night in (0, 1) for kind in (0, 1, 2) for n in range(16)]
    flights += [(night, 1, kind, 0) for night in (0, 1) for kind in (0, 1, 2)]           # the time of day set by hand (Alt-N in the DOS game)
    with tempfile.TemporaryDirectory() as tmp:
        path = os.path.join(tmp, 'ds.bin')
        with open(path, 'wb') as f:
            f.write(ds.ljust(0x10000, b'\0'))
        asked = ''.join('%d %d %d %d %d 0\n' % (night, by_hand, kind, n, t) for night, by_hand, kind, n in flights for t in clocks)
        ours = subprocess.run([a.model, '--model', path], input=asked, capture_output=True, text=True, check=True).stdout.split()
    if len(ours) != len(flights) * len(clocks):
        raise SystemExit('the model answered %d of %d' % (len(ours), len(flights) * len(clocks)))
    bad = compared = 0
    for i, (night, by_hand, kind, n) in enumerate(flights):
        theirs = mac_flight(mac, night, by_hand, kind, n, clocks)
        for j, t in enumerate(clocks):
            for k in range(0xA0):
                x, y = theirs[j][6 * k:6 * k + 6], ours[i * len(clocks) + j][6 * k:6 * k + 6]
                compared += 1
                if x != y:
                    bad += 1
                    if bad <= 20:
                        print('night %d by hand %d theatre kind %d start count %d clock %d entry %02X: Macintosh %s, ours %s' % (night, by_hand, kind, n, t, 0x60 + k, x, y))
    print('%d colours compared in %d flights, %d differ' % (compared, len(flights), bad))
    return 1 if bad else 0


if __name__ == '__main__':
    sys.exit(main())
