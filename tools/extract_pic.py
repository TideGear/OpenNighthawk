"""extract_pic.py - decode the game's .PIC pictures losslessly to indexed PNGs.

    py tools/extract_pic.py --data "D:\\GOG\\F-117A" --out DIR [--palette PALETTES.PAL[:N]] NAME.PIC ...

The decoder follows the game's own (matched.c: lzw_reset, pic_rle_row,
pic_lzw_step): a header word whose low byte is the maximum code width (negative:
negated, one byte per pixel; positive: two 4-bit pixels per byte, low nibble
first), LSB-first LZW codes from 9 bits, then 90h run-length bytes (90h 00 is a
literal 90h, 90h n repeats the last byte to n copies). A picture is 320 x 200.
Each PNG is 8-bit indexed with the 256-entry palette (6-bit DAC values scaled by
v*255//63), so every pixel keeps its game index; index 0, where the 3-D scene
shows through, is marked transparent (78 and 79 are the cockpit's opaque black); the raw indices are also
written as NAME.idx (64,000 bytes) for exact round trips.
"""
import argparse
import os
import struct
import zlib

W, H = 320, 200


def decode(data, npix=W * H):
    pos = 0

    def word():
        nonlocal pos
        v = data[pos] | (data[pos + 1] << 8) if pos + 1 < len(data) else (data[pos] if pos < len(data) else 0)
        pos += 2
        return v

    hdr = word()
    lo = hdr & 0xFF
    nibble = lo < 0x80
    maxw = lo if nibble else (0x100 - lo)
    buf, rem = hdr, 8
    prefix = [0xFFFF] * 0x800
    suffix = [0] * 0x800

    def reset():
        for i in range(0x800):
            prefix[i] = 0xFFFF
        for i in range(0x100):
            suffix[i] = i
        return 9, 0x1FF, 0x100

    width, mask, nxt = reset()
    prev = first = 0
    stack = []

    def lzw_byte():
        nonlocal buf, rem, width, mask, nxt, prev, first
        if stack:
            return stack.pop()
        bx = (buf >> (16 - rem)) & 0xFFFF if rem else 0
        cl = rem
        while cl < width:
            ax = word()
            buf = ax
            bx = (bx | (ax << cl)) & 0xFFFF
            cl += 16
        rem = cl - width
        code = bx & mask
        cx = code
        if code >= nxt:               # KwKwK: previous string plus its first byte
            cx = nxt
            stack.append(first)
            ax = prev
        else:
            ax = code
        while prefix[ax] != 0xFFFF:
            stack.append(suffix[ax])
            ax = prefix[ax]
        root = suffix[ax]
        first = root
        suffix[nxt] = root
        prefix[nxt] = prev
        nxt += 1
        if nxt > mask:
            width += 1
            mask = (mask << 1) | 1
        if width > maxw:
            width, mask, nxt = reset()
        prev = cx
        return root

    out = bytearray()
    run = last = 0
    while len(out) < npix:
        if run:
            b = last
            run = (run - 1) & 0xFF
        else:
            b = lzw_byte()
            if b != 0x90:
                last = b
            else:
                n = lzw_byte()
                if n == 0:
                    b = last = 0x90
                else:
                    run = (n - 1 - 1) & 0xFF
                    b = last
        if nibble:
            out.append(b & 0x0F)
            out.append(b >> 4)
        else:
            out.append(b)
    return bytes(out[:npix])


def png(path, idx, pal):
    def chunk(t, d):
        return struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d) & 0xFFFFFFFF)
    rows = b"".join(b"\0" + idx[y * W:(y + 1) * W] for y in range(H))
    plte = bytes(v * 255 // 63 for v in pal)
    with open(path, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", W, H, 8, 3, 0, 0, 0))
                + chunk(b"PLTE", plte) + chunk(b"tRNS", b"\0") + chunk(b"IDAT", zlib.compress(rows, 9)) + chunk(b"IEND", b""))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--data", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--palette", default="PALETTES.PAL:0", help="FILE[:N], N = 768-byte palette number")
    ap.add_argument("pics", nargs="+")
    a = ap.parse_args()
    pf, _, n = a.palette.partition(":")
    raw = open(os.path.join(a.data, pf), "rb").read()
    k = int(n or 0)
    pal = raw[k * 768:(k + 1) * 768]
    os.makedirs(a.out, exist_ok=True)
    for name in a.pics:
        idx = decode(open(os.path.join(a.data, name), "rb").read())
        base = os.path.join(a.out, os.path.splitext(name)[0])
        open(base + ".idx", "wb").write(idx)
        png(base + ".png", idx, pal)
        print(name, "->", base + ".png", "indices used:", len(set(idx)))


if __name__ == "__main__":
    main()
