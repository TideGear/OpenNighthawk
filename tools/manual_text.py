#!/usr/bin/env python3
"""manual_text.py - the corrections to the text behind the game manual's scanned pages, as the C source the game is built with.

    py tools/manual_text.py WORDS FINAL OUT.c

The pages of the game's Manual.pdf are pictures with a text behind them that a scanner's software guessed ("conllict" for "conflict", "wqr" for
"war"), in an order of its own. The Manual tab's search needs the text as printed. That text belongs to the manual's owners and is not in this
repository: what is here is only the difference, which says nothing without the player's own PDF.

WORDS  the text behind the pages, one page a line: what `test_manual --words Manual.pdf` prints
FINAL  the corrected text with its places, private to the maintainer: {page: [paragraph: [line: [{t: word, b: [[x0, y0, x1, y1], ..], n}]]]} in
       points from the page's top left corner; a word split at a line's end has two boxes, and n letters (its hyphen with them) in the first
OUT.c  src/host/manualtext_data.c

src/host/manualtext.c describes the format and applies it; `test_manual --text Manual.pdf` prints what comes out, and this tool's
--check FINAL TEXT compares the two word for word and box for box.
"""
from __future__ import annotations

import base64
import json
import statistics
import struct
import sys
import zlib
from functools import lru_cache

import numpy as np

NEW, JUMP, LINE, SPLIT = 13, 0x10, 0x20, 0x40
MOST_EDITS = 11


@lru_cache(maxsize=None)
def edits(a: str, b: str) -> tuple:
    """The fewest changes that make b of a: (place in a, kind 0 other letter / 1 letter put in before / 2 letter taken out, letter)."""
    n, m = len(a), len(b)
    d = [list(range(m + 1))]
    for i in range(1, n + 1):
        r = [i]
        for j in range(1, m + 1):
            r.append(min(d[i - 1][j - 1] + (a[i - 1] != b[j - 1]), r[j - 1] + 1, d[i - 1][j] + 1))
        d.append(r)
    out, i, j = [], n, m
    while i or j:
        if i and j and d[i][j] == d[i - 1][j - 1] + (a[i - 1] != b[j - 1]):
            i, j = i - 1, j - 1
            if a[i] != b[j]:
                out.append((i, 0, b[j]))
        elif i and d[i][j] == d[i - 1][j] + 1:
            i -= 1
            out.append((i, 2, ''))
        else:
            j -= 1
            out.append((i, 1, b[j]))
    return tuple(reversed(out))


def letters(words: list[str]) -> np.ndarray:
    v = np.zeros((len(words), 38), np.int16)
    for i, w in enumerate(words):
        for c in w:
            v[i, ord(c) - 97 if c >= 'a' else ord(c) - 48 + 26 if c.isdigit() else 36 + (c == '-')] += 1
    return v


def plan(hidden: list[str], words: list[str]) -> list[int]:
    """For each word the hidden word it is best made of, or -1 to write it out: the cheapest way through the page."""
    m = len(hidden)
    if not m:
        return [-1] * len(words)
    vh, vw = letters(hidden), letters(words)
    lh = np.array([len(h) for h in hidden])
    best, back = np.full(m + 1, 0.0), []              # best[j]: the hidden word before j was used last
    best[1:] = 2.5
    for i, w in enumerate(words):
        least = (np.abs(vh - vw[i]).sum(axis=1) + np.abs(lh - len(w)) + 1) // 2
        cost = np.full(m, 1e6)
        for j in np.flatnonzero(least <= min(MOST_EDITS, max(1, len(w) * 0.6))):
            e = len(edits(hidden[j], w))
            if e <= MOST_EDITS:
                cost[j] = 1 + 2.2 * e
        far = int(best.argmin())
        come = np.where(best[:-1] <= best[far] + 2.5, np.arange(m), far)
        use = np.minimum(best[:-1], best[far] + 2.5) + cost
        stay = best + 2.5 + len(w)
        new, how = stay.copy(), np.full(m + 1, -1)
        better = use < stay[1:]
        new[1:][better] = use[better]
        how[1:][better] = come[better]
        back.append(how)
        best = new
    j, out = int(best.argmin()), []
    for how in reversed(back):
        if how[j] < 0:
            out.append(-1)
        else:
            out.append(j - 1)
            j = int(how[j])
    return out[::-1]


def varint(v: int) -> bytes:
    out = bytearray()
    while v > 127:
        out.append(v & 127 | 128)
        v >>= 7
    out.append(v)
    return bytes(out)


def signed(v: int) -> bytes:
    return varint(2 * v if v >= 0 else -2 * v - 1)


def half(v: float) -> int:
    return max(0, round(2 * v))


def pieces(block: list) -> list[list[dict]]:
    """A paragraph's lines, with a line cut where its words stand at different heights; the second part of a split word opens the next line."""
    out, carry = [], None
    for line in block:
        row = []
        if carry:
            row.append(carry)
            carry = None
        for w in line:
            row.append(dict(t=w['t'], b=w['b'][0], first=True, split=0))
            if len(w['b']) > 1:
                row[-1]['split'] = w['n']
                carry = dict(t='', b=w['b'][1], first=False, split=0)
        part = [row[0]]
        for u in row[1:]:
            p = part[-1]['b']
            tall = min(p[3] - p[1], u['b'][3] - u['b'][1])
            if abs((p[1] + p[3]) - (u['b'][1] + u['b'][3])) / 2 > 0.4 * tall or u['b'][0] < p[0]:
                out.append(part)
                part = []
            part.append(u)
        out.append(part)
    if carry:
        out.append([carry])
    return out


def sum_of(pages: list[str], h: int) -> int:
    for c in ''.join(pages).encode():
        h = (h ^ c) * 16777619 & 0xFFFFFFFF
    return h


def masks(pages: list[str]):
    """What lies over the letters of a word written out: from the PDF's text, so that without the PDF they say nothing."""
    key = sum_of(pages, 0x4D545831)
    while True:
        key = (key * 1103515245 + 12345) & 0xFFFFFFFF
        yield key >> 16 & 127


def encode(pages: list[str], final: dict) -> tuple[bytes, dict]:
    mask = masks(pages)
    word, letter, jump, line_, width = (bytearray() for _ in range(5))
    count = dict(words=0, same=0, changed=0, new=0, jumps=0, pieces=0)
    length = 0
    for p, page in enumerate(pages):
        hidden, at = page.split(), 0
        blocks = [pieces(b) for b in final.get(str(p + 1), []) if b]
        words = [u['t'] for b in blocks for r in b for u in r if u['first']]
        use, k = plan(hidden, words), 0
        y = x = 0
        for b in blocks:
            for r in b:
                y0 = half(statistics.median(u['b'][1] for u in r))
                y1 = half(statistics.median(u['b'][3] for u in r))
                x0 = half(r[0]['b'][0])
                line_ += signed(y0 - y) + varint(y1 - y0) + signed(x0 - x)
                y, x, end = y0, x0, x0
                for j, u in enumerate(r):
                    a, z = half(u['b'][0]), half(u['b'][2])
                    if j:
                        width += signed(a - end)
                    width += varint(max(1, z - a))
                    end = a + max(1, z - a)
                    count['pieces'] += 1
                    if not u['first']:
                        continue
                    t, h = u['t'], use[k]
                    k += 1
                    length += len(t) + 1
                    count['words'] += 1
                    op = (0 if j else LINE) | (SPLIT if u['split'] else 0)
                    if h < 0:
                        op |= NEW
                        letter += bytes(ord(c) ^ next(mask) | (128 if n == len(t) - 1 else 0) for n, c in enumerate(t))
                        count['new'] += 1
                    else:
                        e, last = edits(hidden[h], t), 0
                        op |= 1 + len(e)
                        count['changed' if e else 'same'] += 1
                        if h != at:
                            op |= JUMP
                            jump += signed(h - at)
                            count['jumps'] += 1
                        at = h + 1
                        for place, kind, c in e:
                            letter += bytes([(place - last) * 3 + kind]) + c.encode()
                            last = place + (kind != 1)
                    if u['split']:
                        letter.append(u['split'])
                    word.append(op)
        word.append(0)
    head = struct.pack('<4sIIII5I', b'MTX1', len(pages), sum_of(pages, 0x811C9DC5), count['pieces'], length, *(len(s) for s in (word, letter, jump, line_, width)))
    print({k: len(v) for k, v in dict(word=word, letter=letter, jump=jump, line=line_, width=width).items()})
    return head + bytes(word + letter + jump + line_ + width), count


def write_source(path: str, raw: bytes) -> None:
    packed = zlib.compress(raw, 9)
    text = base64.b64encode(packed).decode()
    rows = [text[i:i + 140] for i in range(0, len(text), 140)]
    with open(path, 'w', encoding='utf-8', newline='\n') as f:
        f.write('/* manualtext_data.c - written by tools/manual_text.py; do not edit. Corrections to the text behind the pages of the game\'s Manual.pdf, which mean\n'
                ' * nothing without that file (src/host/manualtext.c). Compressed with zlib, in base64. */\n'
                '#include "manualtext.h"\n\n'
                f'const uint32_t manualtext_packed = {len(packed)}, manualtext_unpacked = {len(raw)};\n'
                f'const char *const manualtext_rows[] = {{\n')
        f.writelines(f'    "{r}",\n' for r in rows)
        f.write('    0\n};\n')
    print(len(raw), 'bytes, packed', len(packed), 'in', len(rows), 'rows')


def flat(final: dict, page: int) -> list[tuple]:
    out = []
    for b in (b for b in final.get(str(page), []) if b):
        for r in pieces(b):
            y0, y1 = half(statistics.median(u['b'][1] for u in r)), half(statistics.median(u['b'][3] for u in r))
            for u in r:
                a, z = half(u['b'][0]), half(u['b'][2])
                t = u['t'][:u['split'] or None] if u['first'] else rest
                rest = u['t'][u['split']:] if u['split'] else ''
                out.append((t, a, y0, max(a + 1, z), y1))
    return out


def check(final: dict, path: str) -> int:
    """`test_manual --text` prints: page, letters, x0, y0, x1, y1 (half points), a line for each piece of a word."""
    got: dict[int, list] = {}
    for row in open(path, encoding='utf-8'):
        p, t, *b = row.split()
        got.setdefault(int(p), []).append((t, *map(int, b)))
    bad = 0
    for p in range(1, max(list(got) + [int(k) for k in final]) + 1):
        want = flat(final, p)
        if want != got.get(p, []):
            bad += 1
            if bad < 6:
                print('page', p, 'differs:', next(((a, b) for a, b in zip(want, got.get(p, [])) if a != b), (len(want), len(got.get(p, [])))))
    print(sum(len(v) for v in got.values()), 'pieces,', bad, 'pages differ')
    return bad != 0


def main() -> int:
    if len(sys.argv) == 4 and sys.argv[1] == '--check':
        return check(json.load(open(sys.argv[2])), sys.argv[3])
    if len(sys.argv) != 4:
        print(__doc__)
        return 2
    pages = [r.strip('\r\n') for r in open(sys.argv[1], encoding='ascii')]
    raw, count = encode(pages, json.load(open(sys.argv[2])))
    print(count)
    write_source(sys.argv[3], raw)
    return 0


if __name__ == '__main__':
    sys.exit(main())
