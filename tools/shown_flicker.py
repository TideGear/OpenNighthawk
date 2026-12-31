"""shown_flicker.py LOG [FIELDS]: flashes in what the window showed (F117_SHOWN_LOG, src/host/main.c).

A flash: for one to eight pictures many of the 16 x 9 fields differ from the pictures before and after, which agree
with each other. Also printed: every change of the kind or the size of the picture shown."""
import sys

rows = []
for line in open(sys.argv[1]):
    f = line.split()
    rows.append((int(f[0]), float(f[1]), ' '.join(f[2:6]) + ' got ' + f[7], ' '.join(f[8:13]), list(map(float, f[13:]))))
need = int(sys.argv[2]) if len(sys.argv) > 2 else 30
print(len(rows), 'pictures, longest gap %.1f ms' % max(b[1] - a[1] for a, b in zip(rows, rows[1:])))
for a, b in zip(rows, rows[1:]):
    if a[2] != b[2]:
        print('  clock %d: %s -> %s (%s)' % (b[0], a[2], b[2], b[3]))


def apart(p, q, limit):
    return [i for i, (x, y) in enumerate(zip(p[4], q[4])) if abs(x - y) > limit]


for i in range(1, len(rows) - 1):
    for n in range(1, 9):
        if i + n >= len(rows):
            break
        out = apart(rows[i - 1], rows[i], .8)
        back = apart(rows[i + n - 1], rows[i + n], .8)
        ends = apart(rows[i - 1], rows[i + n], .8)
        if len(out) >= need and len(back) >= need and len(ends) < len(out) // 3:
            mean = sum(rows[i][4][k] - rows[i - 1][4][k] for k in out) / len(out)
            print('flash of %d pictures (%.0f ms) at clock %d: %d of 144 fields, brightness %+.1f; %s' %
                  (n, rows[i + n][1] - rows[i][1], rows[i][0], len(out), mean, rows[i][3]))
            break
