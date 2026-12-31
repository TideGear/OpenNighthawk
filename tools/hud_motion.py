"""hud_motion.py LOG...: which two-dimensional items glide between the game's steps and which jump.

LOG is written by F117_COPY_DRAW_LOG (src/present/rerun.c): the records each in-between picture's copy drew, with the
return addresses of who drew them. Per caller: in how many step pairs its values changed from one step to the next, and
in how many of those they also changed between the pictures inside the step. "jumps" never changes inside a step.
A record that Remastered draws at an exact place (R155) has that place, in 256ths of an old pixel, after its own values."""
import collections
import sys


def read(path):
    copies, cur, exact = [], None, ()
    for line in open(path):
        f = line.split()
        if f[0] == 'copy':
            cur = (int(f[1]), float(f[2]), collections.defaultdict(list))
            copies.append(cur)
            exact = ()
        elif cur and f[0] == 'g':
            exact = tuple(map(int, f[2:]))
        elif cur and f[0] not in 'BV':
            chain = f[1].split(',')
            cur[2][f[0] + ' ' + ','.join(chain[:4])].append(tuple(map(int, f[2:])) + exact)
            exact = ()
    return copies


def main():
    steps = collections.OrderedDict()
    for path in sys.argv[1:]:
        for clock, t, rec in read(path):
            steps.setdefault((path, clock), []).append((t, rec))
    keys = list(steps)
    seen, moved, glided, size, example = (collections.Counter(), collections.Counter(), collections.Counter(),
                                          collections.Counter(), {})
    for a, b in zip(keys, keys[1:]):
        if a[0] != b[0] or len(steps[a]) < 2:
            continue
        first, last, after = steps[a][0][1], steps[a][-1][1], steps[b][0][1]
        for site, v in first.items():
            seen[site] += 1
            w, z = last.get(site), after.get(site)
            if w is None or z is None or len(w) != len(v) or len(z) != len(v):
                continue
            if v != z or w != z:
                moved[site] += 1
                if w != v:
                    glided[site] += 1
                d = max((abs(p - q) for x, y in zip(v, z) for p, q in zip(x, y)), default=0)
                size[site] = max(size[site], min(d, 9999))
                example.setdefault(site, (v[0][:9], z[0][:9]))
    print('%-34s %6s %6s %6s %6s  %s' % ('kind and callers', 'steps', 'moved', 'glided', 'most', 'verdict; first record in two steps'))
    for site in sorted(seen, key=lambda s: (s.split(',')[-1], s)):
        m, g = moved[site], glided[site]
        verdict = 'still' if not m else 'glides' if g > .6 * m else 'JUMPS' if g < .1 * m else 'partly'
        print('%-34s %6d %6d %6d %6d  %s %s' % (site, seen[site], m, g, size[site], verdict, example.get(site, '')))


main()
