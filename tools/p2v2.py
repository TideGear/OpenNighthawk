#!/usr/bin/env python3
"""p2v2.py - the whole-binary Phase 2 measure (owner, 2 December 2026).

P2 (the gameplay score) counts only bytes a validated route executes. P2v2 counts every code byte of the 17 game
code files, including code no route runs:

  universe      every instruction byte the translator finds (recompiler/discover.py, seeded with the route
                coverage), every byte a route ran, every byte of the reviewed static code (docs/census-code.tsv and
                the encoded SETUP code) and every byte a matched body covers
  excluded      bytes with a certificate: dead code (docs/census-dead.tsv rows, docs/census-dead-ranges.tsv, reviewed
                `dead-certified` entries) and data a person read (reviewed `data` entries); an excluded byte that a
                matched body covers stays in the universe and is credited
  credited      matched: inside an instruction a matched body runs, whether a route or only a fixture reaches it
                original: code that stays original by design rule (reviewed `stays-original` entries and the rows of
                docs/census-original.tsv)
  remaining     everything else, by status: machine-option-only, probable-dead, needs-route, other reviewed, and
                unreviewed (no entry at all)

score = credited / (universe - excluded). The rule that protects it is the census's: when in doubt a byte stays in
the denominator. tools/progress.py --census refreshes the figures in docs/progress.json and writes the remaining
runs to docs/p2v2-remaining.tsv.
"""
import collections
import glob
import os

import census_classify as cc

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
REMAINING = os.path.join(ROOT, "docs", "p2v2-remaining.tsv")
KINDS = ("matched_route", "matched_fixture_only", "original_by_design", "dead_certified", "data_reviewed",
         "machine_option_only", "probable_dead", "needs_route", "other_reviewed", "unreviewed")


def static_code(data_dir, route_dir):
    """{module: linear instruction bytes} the translator finds when seeded with the route coverage."""
    import sys
    sys.path.insert(0, os.path.join(ROOT, "recompiler"))
    from discover import Discovery
    from modules import load_all
    from recomp import read_coverage
    mlist = load_all(data_dir)
    seeds, _ = read_coverage(sorted(glob.glob(os.path.join(route_dir, "*.cov"))), mlist)
    out = collections.defaultdict(set)
    for m in mlist:
        name = m.name.upper().replace(".EXE", "")
        for r in Discovery(m, log=lambda *a, **k: None).run(coverage=seeds[m.name], heuristics=True, isolate=()):
            for ip, ins in r.insns.items():
                out[name].update(range(r.seg * 16 + ip, r.seg * 16 + ip + ins.length))
    return out


def classify(rows, covered, ran, mods, static, reviewed, entries, original):
    """Returns (by_module {module: Counter(kind)}, remaining runs [(module, linear, bytes, status)])."""
    ref = collections.defaultdict(lambda: collections.defaultdict(set))
    for e in entries:
        ref[e["module"]][e["status"]].update(range(e["start"], e["start"] + e["bytes"]))
    orig_rows = cc.original_bytes(rows, original)
    dead_rows = cc.read_dead()
    dead_ranges = cc.read_dead_ranges()
    dead = collections.defaultdict(set)
    for module, linear, size in rows:
        if (module, linear) in dead_rows:
            dead[module].update(range(linear, linear + size))
    by_module, runs = {}, []
    for m in sorted(cc.modules_scope()):
        cov, rn = covered.get(m, set()), ran.get(m, set())
        universe = static.get(m, set()) | rn | reviewed.get(m, set()) | cov
        count, remaining = collections.Counter(), {}
        for b in universe:
            if b in cov:
                kind = "matched_route" if b in rn else "matched_fixture_only"
            elif b in ref[m]["stays-original"] or b in orig_rows.get(m, ()):
                kind = "original_by_design"
            elif b in dead[m] or b in dead_ranges.get(m, ()) or b in ref[m]["dead-certified"]:
                kind = "dead_certified"
            elif b in ref[m]["data"]:
                kind = "data_reviewed"
            elif b in ref[m]["machine-option-only"]:
                kind = "machine_option_only"
            elif b in ref[m]["probable-dead"]:
                kind = "probable_dead"
            elif b in ref[m]["needs-route"]:
                kind = "needs_route"
            elif any(b in ref[m][s] for s in ref[m]):
                kind = "other_reviewed"
            else:
                kind = "unreviewed"
            count[kind] += 1
            if kind in ("machine_option_only", "probable_dead", "needs_route", "other_reviewed", "unreviewed"):
                remaining[b] = kind
        by_module[m] = count
        ordered = sorted(remaining)
        i = 0
        while i < len(ordered):
            j = i
            while j + 1 < len(ordered) and ordered[j + 1] == ordered[j] + 1 and remaining[ordered[j + 1]] == remaining[ordered[i]]:
                j += 1
            runs.append((m, ordered[i], j - i + 1, remaining[ordered[i]]))
            i = j + 1
    return by_module, runs


def run(detail, data_dir, route_dir):
    """The P2v2 figures, from the byte sets census_classify.run collected (detail), for docs/progress.json."""
    from encoded_code import reviewed_bytes
    from modules import load_all
    mods = {m.name.upper().replace(".EXE", ""): m for m in load_all(data_dir)}
    reviewed = cc.reviewed_code_bytes(mods)
    for module, span in reviewed_bytes(mods, data_dir, os.path.join(ROOT, "docs", "census-encoded-code.json"), reviewed).items():
        reviewed[module].update(span)
    rows, covered, ran = detail["rows"], detail["covered"], detail["ran"]
    by_module, runs = classify(rows, covered, ran, mods, static_code(data_dir, route_dir), reviewed,
                               cc.read_reference_reviewed(), cc.read_original())
    total = collections.Counter()
    for c in by_module.values():
        total.update(c)
    universe = sum(total.values())
    excluded = total["dead_certified"] + total["data_reviewed"]
    credited = total["matched_route"] + total["matched_fixture_only"] + total["original_by_design"]
    denominator = universe - excluded
    return dict(
        basis="every instruction byte the translator finds (route-seeded), the routes ran, reviewed static code or a matched body covers, in the 17 game code files",
        universe=universe, excluded=excluded, denominator=denominator, credited=credited,
        remaining=denominator - credited, score=credited / denominator if denominator else 0.0,
        kinds={k: total[k] for k in KINDS},
        by_module={m: {k: c[k] for k in KINDS if c[k]} for m, c in by_module.items()}), runs


def write_remaining(runs, path=REMAINING):
    with open(path, "w", encoding="utf-8", newline="\n") as f:
        f.write("# P2v2 remaining code bytes (written by tools/progress.py --census; do not edit): module, linear start (hex), bytes, status\n")
        for module, start, size, status in runs:
            f.write("%s\t%05X\t%d\t%s\n" % (module, start, size, status))
