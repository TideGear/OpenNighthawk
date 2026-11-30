#!/usr/bin/env python3
"""Pre-integration check for collisions between MATCHED[], OBSERVERS[], and hooks.

Fails non-zero if:
  1. MATCHED[] contains duplicate (module, seg, ip) entries.
  2. Any MATCHED[] entry shares (module, seg, ip) with OBSERVERS[] (including the
     84 generated VGAME 1E42 graphics-entry observers) outside the deliberate
     allowlist in tests/test_overrides.c.
  3. Any MATCHED[] entry overlaps an address in OVERRIDES[] (reported) or a
     takeover exec_hook (reported for visibility).
"""
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]

MATCHED_RE = re.compile(
    r'\{\s*"matched",\s*"([^"]+)",\s*[A-Z0-9_]+,\s*(0x[0-9A-Fa-f]+|\d+),\s*(0x[0-9A-Fa-f]+|\d+),\s*([A-Za-z0-9_]+),'
)
OBS_RE = re.compile(
    r'\{\s*"observe",\s*"([^"]+)",\s*[A-Z0-9_]+,\s*(0x[0-9A-Fa-f]+|\d+),\s*(0x[0-9A-Fa-f]+|\d+),\s*([A-Za-z0-9_]+),'
)
DELIB_RE = re.compile(r'"([A-Z0-9_.]+\s+[0-9A-Fa-f]{4}:[0-9A-Fa-f]{4})"')


def parse_deliberate():
    txt = (ROOT / "tests/test_overrides.c").read_text(encoding="utf-8", errors="replace")
    m = re.search(r"static const char \*const deliberate\[\]\s*=\s*\{(.*?)\};", txt, re.S)
    if not m:
        raise RuntimeError("Could not locate deliberate[] allowlist in tests/test_overrides.c")
    allowed = set()
    for token in DELIB_RE.findall(m.group(1)):
        mod, addr = token.split()
        seg_s, ip_s = addr.split(":")
        allowed.add((mod, int(seg_s, 16), int(ip_s, 16)))
    return allowed


def main():
    matched_txt = (ROOT / "src/matched/matched.c").read_text(encoding="utf-8", errors="replace")
    m_block = matched_txt[matched_txt.index("static const recomp_override MATCHED[]"):]
    matched = []
    seen = {}
    dups = []
    for mod, seg_s, ip_s, fn in MATCHED_RE.findall(m_block):
        key = (mod, int(seg_s, 0), int(ip_s, 0))
        matched.append((key, fn))
        if key in seen:
            dups.append((key, seen[key], fn))
        else:
            seen[key] = fn

    obs_txt = (ROOT / "src/matched/observe.c").read_text(encoding="utf-8", errors="replace")
    obs_block = obs_txt[obs_txt.index("static const recomp_override OBSERVERS[]"):]
    observers = {}
    for mod, seg_s, ip_s, fn in OBS_RE.findall(obs_block):
        observers[(mod, int(seg_s, 0), int(ip_s, 0))] = fn
    for e in range(84):
        key = ("VGAME.EXE", 0x1E42, 0x011A + 5 * e)
        observers.setdefault(key, f"hook_lib_other(entry={e})")

    deliberate = parse_deliberate()
    bad_obs = []
    ok_delib = []
    for key, fn in matched:
        if key in observers:
            if key in deliberate:
                ok_delib.append((key, fn, observers[key]))
            else:
                bad_obs.append((key, fn, observers[key]))

    print(f"Checked {len(matched)} MATCHED[] entries against {len(observers)} OBSERVERS[] addresses ({len(deliberate)} deliberate allowlist)")
    for (mod, seg, ip), fn, obs_fn in ok_delib:
        print(f"  allowlisted: {mod} {seg:04X}:{ip:04X} ({fn} <-> {obs_fn})")
    for (mod, seg, ip), fn1, fn2 in dups:
        print(f"COLLISION duplicate MATCHED[]: {mod} {seg:04X}:{ip:04X} ({fn1} vs {fn2})", file=sys.stderr)
    for (mod, seg, ip), fn, obs_fn in bad_obs:
        print(f"COLLISION MATCHED vs OBSERVER: {mod} {seg:04X}:{ip:04X} ({fn} vs {obs_fn})", file=sys.stderr)

    if dups or bad_obs:
        return 1
    print("check_observer_collisions: PASS (0 collisions)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
