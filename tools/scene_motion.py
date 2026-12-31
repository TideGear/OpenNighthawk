"""scene_motion.py LOG...: does everything in the main view (and in the right display) glide between two game steps?

LOG is written by the game with F117_SCENE_MOTION_LOG=FILE (F117_SCENE_MOTION_FROM=CLOCK), a diagnostic of Remastered. For every
three pictures of one game step it compares a corner's place in the middle picture with the straight line between the other two.
Gliding gives about 0; a place rounded to whole units, or corrected the wrong way, gives up to a unit. Printed by kind (models nearer
than 500 units by number, the rest together), in map units and in pixels at 4K. Things drawn over the scene (smoke, blasts, the wreck's
dot, tracer ends, the weapon's box, distant dots) are compared the same way, in pixels at 4K, with how far they moved in the same
pictures: "still" counts the pictures in which such a thing did not move at all although its neighbours did. "at the step" carries the end
of one step and the beginning of the next to the moment between them: what glides within a step and jumps from one to the next shows
there."""
import collections
import sys


def read(path):
    pictures, now = [], None
    for line in open(path):
        f = line.split()
        if f[0] == 'copy' and len(f) == 3:
            now = (int(f[1]), float(f[2]), {}, {})
            pictures.append(now)
        elif f[0] == 'p' and len(f) == 9 and now:
            key = ('main',) + tuple(f[1:5])
            now[2][key] = None if key in now[2] else tuple(map(int, f[5:8]))      # a face cut in parts: its parts cannot be told apart
        elif f[0] == 'm' and len(f) == 8 and now:
            seen = sum(1 for k in now[2] if k[0] == 'display' and k[1] == f[1])
            now[2][('display', f[1], str(seen))] = tuple(map(int, f[5:8]))
        elif f[0] == 'o' and len(f) == 6 and now:
            seen = sum(1 for k in now[3] if k[:2] == (f[1], f[2]))
            now[3][(f[1], f[2], seen)] = tuple(map(float, f[3:6]))
    return pictures


OVERLAY = {'s': 'smoke', 'S': 'far smoke', 'e': 'blast', 'w': "wreck's dot", 't': 'tracer end', 'h': 'tracer head', 'b': "weapon's box",
           'a': "aircraft's dot", 'p': "weapon's dot"}


def at_step(pictures, part, place):
    """How far, in pixels at 4K, a thing jumps between two steps: the last two pictures of a step carried on to its end against the
    first two of the next carried back to its beginning. A change of speed or course alone does not count."""
    out = collections.defaultdict(list)
    for a, b, c, d in zip(pictures, pictures[1:], pictures[2:], pictures[3:]):
        if not a[0] == b[0] != c[0] or c[0] != d[0] or not a[1] < b[1] or not c[1] < d[1] or b[1] < .6 or c[1] > .4:
            continue                                              # a picture was left out, or the views do not follow each other
        end, start = (1 - b[1]) / (b[1] - a[1]), c[1] / (d[1] - c[1])
        for key, p in c[part].items():
            q, r, p, t = (place(key, v) for v in (a[part].get(key), b[part].get(key), p, d[part].get(key)))
            if not q or not r or not p or not t:
                continue
            jump = max(abs(p[k] - (t[k] - p[k]) * start - r[k] - (r[k] - q[k]) * end) for k in range(2)) * 12
            if jump < 600:                                        # else another object took its number
                out[key].append(jump)
    return out


def spread(values):
    v = sorted(values)
    at = lambda q: v[min(len(v) - 1, int(len(v) * q))]
    return 'at the step: %d, middle %.2f, 95%% %.2f, most %.1f' % (len(v), at(.5), at(.95), v[-1]) if v else 'at the step: none'


def overlays(pictures):
    step_of = collections.defaultdict(list)
    for key, v in at_step(pictures, 3, lambda k, p: p if p and -120 <= p[0] < 440 and 0 <= p[1] < 200 else None).items():
        step_of[key[0]] += v
    off, moved, still = collections.defaultdict(list), collections.defaultdict(list), collections.Counter()
    for a, b, c in zip(pictures, pictures[1:], pictures[2:]):
        if not a[0] == b[0] == c[0] or not a[1] < b[1] < c[1]:
            continue
        w = (b[1] - a[1]) / (c[1] - a[1])
        for key, p in b[3].items():
            q, r = a[3].get(key), c[3].get(key)
            if not q or not r or not (-120 <= p[0] < 440 and 0 <= p[1] < 200):
                continue
            step = max(abs(r[k] - q[k]) for k in range(2)) * 12
            wrong = max(abs(p[k] - (q[k] + (r[k] - q[k]) * w)) for k in range(2)) * 12
            off[key[0]].append(wrong)
            moved[key[0]].append(step)
            still[key[0]] += step == 0
    for what in sorted(off):
        o, m = sorted(off[what]), sorted(moved[what])
        at = lambda v, q: v[min(len(v) - 1, int(len(v) * q))]
        print('  %-20s %7d places   moved in two pictures: middle %.2f, still %d   off the line at 4K: middle %.2f, 95%% %.2f, most %.1f'
              % (OVERLAY.get(what, what), len(o), at(m, .5), still[what], at(o, .5), at(o, .95), o[-1]))
        print('  %-20s %s' % ('', spread(step_of[what])))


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
                if not p or not q or not r or min(p[2], q[2], r[2]) <= 0 or abs(p[0]) > p[2] * .7 or abs(p[1]) > p[2] * .5:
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
        step_of = collections.defaultdict(list)

        def on_screen(key, p):
            if not p or p[2] <= 0 or abs(p[0]) > p[2] * .7 or abs(p[1]) > p[2] * .5:
                return None
            return p[0] / p[2] * 256, p[1] / p[2] * 256
        for key, v in at_step(pictures, 2, on_screen).items():
            step_of['display' if key[0] == 'display' else 'main, model ' + key[1]] += v
        for kind in sorted(units):
            u, s = sorted(units[kind]), sorted(pixels[kind])
            at = lambda v, q: v[min(len(v) - 1, int(len(v) * q))]
            print('  %-20s %7d corners  units: middle %.3f, 95%% %.3f, most %.2f   pixels at 4K: middle %.2f, 95%% %.2f, most %.1f'
                  % (kind, len(u), at(u, .5), at(u, .95), u[-1], at(s, .5), at(s, .95), s[-1]))
            print('  %-20s %s' % ('', spread(step_of['display' if kind[0] == 'd' else kind])))
        overlays(pictures)


if __name__ == '__main__':
    main()
