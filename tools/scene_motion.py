"""scene_motion.py LOG...: does everything in the main view (and in the right display) glide between two game steps?

LOG is written by the game with F117_SCENE_MOTION_LOG=FILE (F117_SCENE_MOTION_FROM=CLOCK), a diagnostic of Remastered. For every
three pictures of one game step it compares a corner's place in the middle picture with the straight line between the other two.
Gliding gives about 0; a place rounded to whole units, or corrected the wrong way, gives up to a unit. Printed by kind (models nearer
than 500 units by number, the rest together), in map units and in pixels at 4K."""
import collections
import sys


def read(path):
    pictures, now = [], None
    for line in open(path):
        f = line.split()
        if f[0] == 'copy' and len(f) == 3:
            now = (int(f[1]), float(f[2]), {})
            pictures.append(now)
        elif f[0] == 'p' and len(f) == 9 and now:
            now[2][('main',) + tuple(f[1:5])] = tuple(map(int, f[5:8]))
        elif f[0] == 'm' and len(f) == 8 and now:
            seen = sum(1 for k in now[2] if k[0] == 'display' and k[1] == f[1])
            now[2][('display', f[1], str(seen))] = tuple(map(int, f[5:8]))
    return pictures


def main():
    for path in sys.argv[1:]:
        pictures = read(path)
        units, pixels = collections.defaultdict(list), collections.defaultdict(list)
        for a, b, c in zip(pictures, pictures[1:], pictures[2:]):
            if not a[0] == b[0] == c[0] or not a[1] < b[1] < c[1]:
                continue
            w = (b[1] - a[1]) / (c[1] - a[1])
            for key, p in b[2].items():
                q, r = a[2].get(key), c[2].get(key)
                if not q or not r or min(p[2], q[2], r[2]) <= 0 or abs(p[0]) > p[2] * .7 or abs(p[1]) > p[2] * .5:
                    continue                                  # missing from one of the three, or outside the picture
                off = [p[k] - (q[k] + (r[k] - q[k]) * w) for k in range(3)]
                screen = [p[k] / p[2] - (q[k] / q[2] + (r[k] / r[2] - q[k] / q[2]) * w) for k in range(2)]
                if max(map(abs, screen)) * 256 * 12 > 60:
                    continue                                  # another copy of the same model took its number
                near = p[2] < 65536 * 500
                kind = ('main, model ' + key[1] if near else 'main, far') if key[0] == 'main' else 'display model ' + key[1]
                units[kind].append(max(map(abs, off)) / 65536 if key[0] == 'main' else max(map(abs, off)) / 32767)
                pixels[kind].append(max(map(abs, screen)) * 256 * 12)
        print(path, len(pictures), 'pictures')
        for kind in sorted(units):
            u, s = sorted(units[kind]), sorted(pixels[kind])
            at = lambda v, q: v[min(len(v) - 1, int(len(v) * q))]
            print('  %-20s %7d corners  units: middle %.3f, 95%% %.3f, most %.2f   pixels at 4K: middle %.2f, 95%% %.2f, most %.1f'
                  % (kind, len(u), at(u, .5), at(u, .95), u[-1], at(s, .5), at(s, .95), s[-1]))


if __name__ == '__main__':
    main()
