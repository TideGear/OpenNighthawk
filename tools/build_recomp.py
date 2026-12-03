#!/usr/bin/env python3
"""build_recomp.py - from your own copy of the game to a recompiled build.

    py tools/build_recomp.py --data "D:\\GOG\\F-117A" [--work DIR] [--no-parity]

1. Translate every code file of the install (recompiler/recomp.py), seeded
   with any coverage already gathered.
2. Build the app and core with the translation, then run the unit tests.
3. Play the scripted routes in tools/routes/ headless and record every
   instruction the build still had to interpret inside a known module.
4. Translate again with that coverage, and rebuild.
5. Parity: replay each route under the interpreter and the recompiled code
   and require the same checkpoints every 50 million clocks and final
   state - memory, registers and output - on the same clock counts.
6. Run every translated instruction, routes or not, from random states
   through the generated code and the interpreter (tests/insn_lockstep.c).

Everything this writes is derived from your copy of the game and goes to the
work directory (default %USERPROFILE%\\f117-recomp-local), never into the
repository.
"""
from __future__ import annotations

import argparse
import atexit
import concurrent.futures
import glob
import hashlib
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
import threading
import time

import route_damage
from run_route import check_route, route_args, prepare_roster, roster_seed

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)


_T0 = time.time()
_LAST = [time.time()]
_COMMAND_LOG_LOCK = threading.Lock()


def lap(label):
    """Print the wall time since the previous lap, so a run shows where it goes."""
    now = time.time()
    print("  [%s took %.0f s; %.0f s since start]" % (label, now - _LAST[0], now - _T0))
    _LAST[0] = now


def run(cmd, **kw):
    # Parallel route workers share stdout; TextIOWrapper writes are not a
    # thread-safe record boundary. Keep each command and its newline together.
    with _COMMAND_LOG_LOCK:
        print("  $ " + " ".join(('"%s"' % c) if " " in c else c for c in cmd))
    return subprocess.run(cmd, **kw)


def sync_tree(new, gen):
    """Copy the files of `new` into `gen`, touching only those whose bytes
    differ (so the build tool, which goes by modification time, recompiles
    only what changed), and remove files `new` no longer has. True when
    anything changed."""
    changed = False
    os.makedirs(gen, exist_ok=True)
    names = set(os.listdir(new))
    for name in names:
        src, dst = os.path.join(new, name), os.path.join(gen, name)
        if os.path.isfile(dst):
            with open(src, "rb") as a, open(dst, "rb") as b:
                if a.read() == b.read():
                    continue
        shutil.copyfile(src, dst)
        changed = True
    for name in os.listdir(gen):
        if name not in names:
            os.remove(os.path.join(gen, name))
            changed = True
    return changed


def recompile(data, gen, coverage_files):
    """Translate into a scratch directory and bring `gen` up to date from it.
    True when any generated file changed."""
    scratch = gen + ".new"
    shutil.rmtree(scratch, ignore_errors=True)
    cmd = [sys.executable, os.path.join(ROOT, "recompiler", "recomp.py"), "--data", data, "--out", scratch]
    for c in coverage_files:
        cmd += ["--coverage", c]
    if run(cmd).returncode != 0:
        sys.exit("recompile failed")
    changed = sync_tree(scratch, gen)
    shutil.rmtree(scratch, ignore_errors=True)
    return changed


def build(gen, unit_jobs=8, run_tests=True):
    # A prior core-only build must not silently omit the five host tests.
    r = run(["cmd", "/c", ".\\tools\\build.cmd", "-DF117R_BUILD_APP=ON",
             "-DF117R_GEN_DIR=" + gen.replace("\\", "/")],
            capture_output=True, text=True, cwd=ROOT)
    tail = (r.stdout or "")[-1500:]
    if r.returncode != 0 or "BUILD OK" not in tail:
        print(tail)
        sys.exit("build failed")
    print("  build OK")
    if run_tests:
        unit_tests(unit_jobs)


def unit_tests(jobs=8):
    """Run the unit tests, including generated-code fixtures, in independent processes.
    The full func_lockstep run belongs to the separate matched-routine step."""
    cache = os.path.join(ROOT, "build", "CMakeCache.txt")
    ctest = shutil.which("ctest")
    if os.path.exists(cache):
        for line in open(cache, errors="replace"):
            if line.startswith("CMAKE_CTEST_COMMAND:"):
                ctest = line.split("=", 1)[1].strip()
    if not ctest:
        sys.exit("ctest not found (no CMAKE_CTEST_COMMAND in build/CMakeCache.txt)")
    r = run([ctest, "--test-dir", os.path.join(ROOT, "build"), "-E", "func_lockstep",
             "--parallel", str(max(1, jobs)), "--output-on-failure"],
            capture_output=True, text=True)
    if r.returncode != 0:
        print((r.stdout or "")[-3000:])
        sys.exit("unit tests failed")
    passed = re.search(r"\d+% tests passed, \d+ tests failed out of \d+", r.stdout or "")
    print("  unit tests: " + (passed.group(0) if passed else "passed"))
    r = run([sys.executable, os.path.join(ROOT, "tests", "test_observe_order.py")], capture_output=True, text=True)
    if r.returncode != 0:
        print((r.stderr or "")[-3000:])
        sys.exit("a matched routine can decline before it records its drawing")


def headless(engine, data, work, name, args, extra, route, exe=None, env=None):
    """One route on one engine. exe/env name another runner (a private copy: see snapshot_runner)."""
    exe = exe or os.path.join(ROOT, "build", "f117run.exe")
    rundir = os.path.join(work, "runs", "%s_%s" % (name, engine))
    os.makedirs(rundir, exist_ok=True)
    # Each replay starts from the install's roster, including after a
    # coverage run or an earlier pipeline that edited/saved a pilot.
    save = tempfile.mkdtemp(prefix="save-", dir=rundir)
    prepare_roster(route, data, engine, save, rundir, env)
    # Ordinary parity routes start with fixes off; fix-specific arguments
    # and replay headers below deliberately turn on only their test cases.
    cmd = [exe, "--fix", "none", "--engine", engine, "--data", data, "--save", save,
           "--log", os.path.join(rundir, "run.log")] + args + extra
    r = run(cmd, capture_output=True, text=True)
    with open(os.path.join(rundir, "runner.txt"), "w") as f:
        f.write((r.stdout or "") + (r.stderr or ""))
    m = re.search(r"stopped at icount (\d+) .*final hash ([0-9a-f]+)", r.stdout or "")
    if not m or r.returncode:
        print(r.stdout[-2000:], r.stderr[-2000:])
        sys.exit("run failed")
    with open(os.path.join(rundir, "run.log")) as log:
        errors = check_route(route, log.read(), save)
    if errors:
        sys.exit("route failed: " + "; ".join(errors))
    interp = re.search(r"interpreted (\d+)", r.stdout)
    checkpoints = tuple(re.findall(r"^\[hash\] (\d+) ([0-9a-f]+) (.*)$", r.stdout, re.M))
    return int(m.group(1)), m.group(2), int(interp.group(1)) if interp else -1, checkpoints, save, os.path.join(rundir, "run.log")


# A matched routine placed inside a translated region sends the rest of that region to the interpreter, with the same
# results but several times slower (START.EXE's timer wait: a third of the clock, choppy menus, 3 Dec 2026). Healthy runs are under 3%.
MAX_INTERPRETED = 0.10


def mostly_translated(clock, interpreted):
    return interpreted <= MAX_INTERPRETED * clock


# ---- cached interpreter results ---------------------------------------------
# The interpreter's run of a route is a pure function of the game files, the
# route and the interpreter's own code (the CPU, the machine, the runner and
# the fixes): a route plays on its own virtual clock. The matched routines and
# the recompiler never run under it, so a commit that changes only
# src/matched/matched.c cannot change any interpreter result, and the
# interpreter half of parity (the slower half) can be reused.

INTERP_INDEPENDENT = {os.path.join("src", "matched", "matched.c")}
CACHE_MAX_AGE_DAYS = 14


def file_digest(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for block in iter(lambda: f.read(1 << 20), b""):
            h.update(block)
    return h.hexdigest()


def tree_digest(root, skip=()):
    """One hash over every file under root (relative path and bytes), except `skip`."""
    h = hashlib.sha256()
    for base, dirs, files in os.walk(root):
        dirs.sort()
        for name in sorted(files):
            full = os.path.join(base, name)
            rel = os.path.relpath(full, root)
            if rel in skip or "__pycache__" in rel:
                continue
            h.update(rel.encode() + b"|" + file_digest(full).encode() + b";")
    return h.hexdigest()


ADD_TEST = re.compile(r"add_test\((?:[^()]|\([^()]*\))*\)")


def build_digest(path):
    """The build file without its add_test registrations, whole-line comments and blank lines: a test
    entry builds nothing and changes no program a route runs, but every Phase 2 pass adds one (with a
    comment), which made each gate redo the coverage pass and every interpreter run."""
    with open(path, encoding="utf-8") as f:
        lines = ADD_TEST.sub("", f.read()).splitlines()
    kept = [l.rstrip() for l in lines if l.strip() and not l.lstrip().startswith("#")]
    return hashlib.sha256("\n".join(kept).encode()).hexdigest()


TEXT_SOURCE_SUFFIXES = {".c", ".h", ".cc", ".cpp", ".cxx", ".hh", ".hpp", ".hxx", ".inc", ".s", ".asm", ".py", ".txt", ".json", ".cmake", ".def", ".rc"}


def normalized_source_digest(root, skip=()):
    """Hash source trees after normalizing text line endings, for cross-worktree validation."""
    h = hashlib.sha256()
    for base, dirs, files in os.walk(root):
        dirs.sort()
        for name in sorted(files):
            full = os.path.join(base, name)
            rel = os.path.relpath(full, root)
            if rel in skip or "__pycache__" in rel:
                continue
            with open(full, "rb") as source:
                content = source.read()
            if os.path.splitext(name)[1].lower() in TEXT_SOURCE_SUFFIXES:
                content = content.replace(b"\r\n", b"\n").replace(b"\r", b"\n")
            h.update(rel.encode() + b"|" + hashlib.sha256(content).hexdigest().encode() + b";")
    return h.hexdigest()


def interpreter_key(data, cache_source=None):
    """What every interpreter result depends on, apart from the route itself."""
    h = hashlib.sha256()
    source_path = os.path.join(ROOT, "src")
    skip = {os.path.relpath(os.path.join(ROOT, s), source_path) for s in INTERP_INDEPENDENT}
    if cache_source:
        if normalized_source_digest(source_path, skip) != normalized_source_digest(cache_source, skip):
            raise ValueError("interpreter cache source reference differs beyond line endings and excluded files")
        source_path = cache_source
    h.update(tree_digest(source_path, skip).encode())
    h.update(build_digest(os.path.join(ROOT, "CMakeLists.txt")).encode())
    h.update(tree_digest(data).encode())
    return h.hexdigest()


def route_cache_key(route, base_key):
    """The route's whole file (milestones included), any file it replays, and its seed chain."""
    h = hashlib.sha256(base_key.encode())
    todo, seen = [route], set()
    while todo:
        r = todo.pop()
        if r in seen:
            continue
        seen.add(r)
        with open(r, "rb") as route_file:
            h.update(route_file.read())
        for a in route_args(r):
            if os.path.isfile(a):
                h.update(file_digest(a).encode())
        seed = roster_seed(r)
        if seed:
            todo.append(seed)
    return h.hexdigest()[:40]


def coverage_key(data, routes):
    """What decides which instructions the routes make the recompiled engine interpret: the translator,
    the sources other than the matched routines (a matched routine only takes the place of original
    instructions that already ran, so it cannot add code the coverage has not seen; a wrong one fails
    parity or lockstep), the game files and every route with what it replays."""
    h = hashlib.sha256(interpreter_key(data).encode())
    h.update(tree_digest(os.path.join(ROOT, "recompiler")).encode())
    base = hashlib.sha256(b"coverage").hexdigest()
    for r in routes:
        h.update(route_cache_key(r, base).encode())
    return h.hexdigest()


def coverage_verified(path, key, gen_digest):
    """True when the stored record says a coverage pass with this key, ending on exactly this generated
    code, found nothing to add: repeating it would add nothing either."""
    try:
        with open(path) as f:
            rec = json.load(f)
    except (OSError, ValueError):
        return False
    return rec.get("key") == key and rec.get("gen") == gen_digest


def record_coverage_verified(path, key, gen_digest):
    os.makedirs(os.path.dirname(os.path.abspath(path)), exist_ok=True)
    with open(path, "w") as f:
        json.dump({"key": key, "gen": gen_digest}, f)


def cached_interp(cache_dir, key, name, rundir, route):
    """A stored interpreter result as headless() would return it, or None."""
    entry = os.path.join(cache_dir, key)
    meta_path = os.path.join(entry, "result.json")
    if not os.path.isfile(meta_path):
        return None
    with open(meta_path) as meta_file:
        meta = json.load(meta_file)
    if time.time() - meta["stored"] > CACHE_MAX_AGE_DAYS * 86400:
        return None
    os.makedirs(rundir, exist_ok=True)
    save = tempfile.mkdtemp(prefix="save-", dir=rundir)
    for f in os.listdir(os.path.join(entry, "save")):
        shutil.copyfile(os.path.join(entry, "save", f), os.path.join(save, f))
    log = os.path.join(rundir, "run.log")
    shutil.copyfile(os.path.join(entry, "run.log"), log)
    with open(log) as lf:
        errors = check_route(route, lf.read(), save)
    if errors:
        sys.exit("route failed (cached interpreter run): " + "; ".join(errors))
    cp = tuple(tuple(c) for c in meta["checkpoints"])
    return meta["icount"], meta["hash"], meta["interpreted"], cp, save, log


def store_interp(cache_dir, key, result):
    icount, digest, interpreted, checkpoints, save, log = result
    entry = os.path.join(cache_dir, key)
    shutil.rmtree(entry, ignore_errors=True)
    os.makedirs(os.path.join(entry, "save"))
    for f in os.listdir(save):
        p = os.path.join(save, f)
        if os.path.isfile(p) and os.path.getsize(p) < (1 << 20):
            shutil.copyfile(p, os.path.join(entry, "save", f))
    shutil.copyfile(log, os.path.join(entry, "run.log"))
    with open(os.path.join(entry, "result.json"), "w") as meta_file:
        json.dump(dict(icount=icount, hash=digest, interpreted=interpreted, checkpoints=[list(c) for c in checkpoints],
                       stored=time.time()), meta_file)


def snapshot_runner(work):
    """A private copy of the first build's runner and its libraries, for the interpreter runs that
    start during coverage: the second build replaces build/f117run.exe while they run. The
    interpreter never runs translated code, so either build gives the same interpreter results
    (the interpreter cache rests on the same fact); the parity step still compares them with the
    final build's recompiled runs."""
    dst = os.path.join(work, "interp-runner")
    shutil.rmtree(dst, ignore_errors=True)
    os.makedirs(dst)
    for src in [os.path.join(ROOT, "build", "f117run.exe")] + glob.glob(os.path.join(ROOT, "build", "*.dll")):
        shutil.copy2(src, dst)
    exe = os.path.join(dst, "f117run.exe")
    return exe, dict(os.environ, F117R_RUN_EXE=exe)


def session_groups(routes):
    """Group routes that play the same session: the same options (so the same
    inputs, budget, clock and replay file) and the same seed roster. Only
    their `# expect-` milestones differ, and those are read from the log and
    the saved files, so one run per engine serves them all; each route's
    milestones are checked against it. The first route (by name) leads."""
    groups = {}
    for r in routes:
        groups.setdefault((tuple(route_args(r)), roster_seed(r)), []).append(r)
    return list(groups.values())


def expected_cost(route, engine=None):
    """A rough relative run time, for starting the longest runs first: the
    clock budget, times 3 for the interpreter. Order never changes a result
    (each run is a child process on its own virtual clock)."""
    args = route_args(route)
    steps = int(args[args.index("--steps") + 1]) if "--steps" in args else 0
    return steps * (3 if engine == "interp" else 1)


def parallel(jobs, items, work, cost=None, name=None):
    """Run work(item) for every item on `jobs` threads (each is a child process,
    on its own virtual clock, so the results do not depend on the load) and
    return the results in item order; the first failure is raised after the
    others finish. With `cost`, the most expensive items are started first. With `name`, the wall
    time of the longest items is printed afterwards: when the longest alone is close to the whole
    stage, more workers cannot shorten it."""
    spans = {}
    offsets = {}                # name -> (seconds after the stage began when it started, when it ended)
    started = time.time()

    def guarded(item):
        t0 = time.time()
        try:
            return work(item), None
        except SystemExit as e:
            return None, e
        finally:
            spans[name(item) if name else None] = time.time() - t0
            offsets[name(item) if name else None] = (t0 - started, time.time() - started)
    order = sorted(range(len(items)), key=lambda i: -cost(items[i])) if cost else range(len(items))
    results = [None] * len(items)
    with concurrent.futures.ThreadPoolExecutor(max_workers=max(1, jobs)) as pool:
        futures = {i: pool.submit(guarded, items[i]) for i in order}
        for i, f in futures.items():
            results[i] = f.result()
    if name:
        wall = time.time() - started
        longest = sorted(spans.items(), key=lambda kv: -kv[1])[:4]
        print("  [%d jobs on %d workers: %.0f s wall, %.0f s of work, lower bound %.0f s; longest %s]" % (
            len(items), jobs, wall, sum(spans.values()), max(max(spans.values(), default=0), sum(spans.values()) / max(1, jobs)),
            ", ".join("%s %.0f s" % kv for kv in longest)))
        print("  [start and end, seconds into the stage: %s]" % ", ".join(
            "%s %.0f-%.0f" % (k, *offsets[k]) for k, _ in longest))
    for _, error in results:
        if error is not None:
            raise error
    return [value for value, _ in results]


def rotating_seed():
    """A matched-lockstep seed that changes with every commit gated (from HEAD's hash), so successive
    gates test new random states beside the two fixed seeds; it is printed, so a failure reproduces."""
    try:
        head = subprocess.run(["git", "rev-parse", "HEAD"], cwd=ROOT, capture_output=True, text=True).stdout.strip()
        return "0x" + (head[:12] or "1234")
    except OSError:
        return "0x1234"


# key, executable, states, extra arguments; func* run tools/func_lockstep_par.py, the matched lockstep in
# parallel shards (each routine has its own random stream, so the shards test what one run would).
LOCKSTEPS = (("insn", "insn_lockstep.exe", "64", ()),
             ("insn386", "insn_lockstep.exe", "64", ("--timing386",)),
             ("func", "func_lockstep.exe", "4000", ("--verbose",)),
             ("func2", "func_lockstep.exe", "4000", ("--verbose", "--seed", "0xC0FFEE")),
             ("func3", "func_lockstep.exe", "4000", ("--verbose", "--seed", rotating_seed())))


def start_locksteps(work):
    """Locksteps depend only on the build, so they start as soon as it exists and run beside the
    coverage and parity routes; their output goes to files (an unread pipe could fill and stall them)."""
    procs = {}
    for key, exe_name, states, extra in LOCKSTEPS:
        exe = os.path.join(ROOT, "build", exe_name)
        cmd = [exe, "--states", states] + list(extra)
        if key.startswith("func"):
            cmd = [sys.executable, os.path.join(HERE, "func_lockstep_par.py"), "--exe", exe, "--jobs", "8"] + cmd[1:]
        print("  $ " + " ".join('"%s"' % c if " " in c else c for c in cmd) + " (in the background)")
        log = open(os.path.join(work, "%s_lockstep.log" % key), "w+")
        # func --verbose: its per-routine lines name the "routes only" routines step 8 checks
        procs[key] = (subprocess.Popen(cmd, stdout=log, stderr=subprocess.STDOUT, text=True), log)
    return procs


def routes_only_unrun(func_out, runs_dir):
    """The matched routines func_lockstep cannot test ("not testable here (routes only)") that no
    recompiled route ran: each route's f117run output ends with a "[matched] MODULE SEG:IP ...: ran N
    times" line per routine that ran (recomp_report). Such a routine has no evidence at all."""
    only = []
    for line in func_out.splitlines():
        if "routes only" in line:
            m = re.match(r"(\S+)\s+([0-9A-F]{4}):([0-9A-F]{4})\s+(.*?)\s{2,}", line)
            if m:
                only.append((m.group(1).upper(), m.group(2), m.group(3), m.group(4)))
    ran = set()
    for name in os.listdir(runs_dir) if os.path.isdir(runs_dir) else []:
        p = os.path.join(runs_dir, name, "runner.txt")
        if name.endswith("_recomp") and os.path.exists(p):
            for line in open(p, errors="replace"):
                m = re.match(r"\[matched\] (\S+) ([0-9A-F]{4}):([0-9A-F]{4}) .*: ran (\d+) times", line)
                if m and int(m.group(4)):
                    ran.add((m.group(1).upper(), m.group(2), m.group(3)))
    return ["%s %s:%s %s" % k for k in only if k[:3] not in ran]


def overruns(runs_dir):
    """The "[matched] OVERRUN" lines of the recompiled routes' output (recomp_report): a matched
    routine that came back past its event limit claimed too little room, and the original would have
    taken an interrupt or event inside it. Routes-only routines meet no other room check."""
    found = []
    for name in sorted(os.listdir(runs_dir)) if os.path.isdir(runs_dir) else []:
        p = os.path.join(runs_dir, name, "runner.txt")
        if name.endswith("_recomp") and os.path.exists(p):
            found += ["%s: %s" % (name, line.strip()) for line in open(p, errors="replace")
                      if line.startswith("[matched] OVERRUN")]
    return found


def stop_locksteps(procs):
    for proc, log in procs.values():
        if proc.poll() is None:
            proc.kill()
        proc.wait()
        log.close()
    procs.clear()


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--data", required=True, help="the game's install directory (holds F117.COM)")
    ap.add_argument("--work", default=os.path.join(os.path.expanduser("~"), "f117-recomp-local"))
    ap.add_argument("--jobs", type=int, default=max(1, min(24, (os.cpu_count() or 2) * 3 // 4)),
                    help="routes to run at once in the coverage and parity steps (1 = one at a time)")
    ap.add_argument("--unit-jobs", type=int, default=max(1, min(8, os.cpu_count() or 1)),
                    help="unit tests to run at once before the route workers start (default: up to 8; 1 = serial)")
    ap.add_argument("--seed-coverage", metavar="DIR",
                    help="start from the *.cov files of an earlier run's coverage directory, so the first "
                         "translation is already complete and the second build can be skipped")
    ap.add_argument("--interp-cache", metavar="DIR", default=os.path.join(os.path.expanduser("~"), "f117-recomp-local", "interp-cache"),
                    help="reuse interpreter results while the interpreter's inputs are unchanged ('' turns it off)")
    ap.add_argument("--interp-cache-source", metavar="DIR",
                    help="use a same-base src tree for cache lookup only when it matches the current src tree after "
                         "text line-ending normalization, excluding matched.c")
    ap.add_argument("--verify-interp-cache", action="store_true",
                    help="run every interpreter route fresh and require it to equal the cached result")
    ap.add_argument("--no-parity", action="store_true")
    ap.add_argument("--no-coverage", action="store_true")
    ap.add_argument("--coverage-record", metavar="FILE", default=os.path.join(os.path.expanduser("~"), "f117-recomp-local", "coverage-verified.json"),
                    help="where a finished coverage pass leaves its key, so an identical later gate skips the pass "
                         "('' turns the skip off)")
    ap.add_argument("--parity-only", action="store_true", help="check the current build without translating or rebuilding")
    ap.add_argument("--no-lockstep", action="store_true",
                    help="with --parity-only, reuse separately verified same-base instruction and routine locksteps")
    ap.add_argument("--overlap-jobs", type=int, default=8,
                    help="interpreter parity runs started during coverage, from a private copy of the first build's "
                         "runner (0 = wait for the parity step, as before); same runs, same comparisons")
    ap.add_argument("--no-reuse-coverage-runs", action="store_true",
                    help="run the recompiled half of parity again even when coverage added no translated code (by "
                         "default the coverage runs, which ran that same build with the same checkpoints, are the "
                         "recompiled half)")
    ap.add_argument("--check-coverage-reuse", action="store_true",
                    help="run the recompiled half anyway and require it to equal the coverage runs route by route "
                         "(the proof that reusing them changes no verdict)")
    a = ap.parse_args()
    route_damage.set_master(a.data)
    if a.parity_only and a.no_parity:
        ap.error("--parity-only and --no-parity cannot be combined")
    if a.no_lockstep and not a.parity_only:
        ap.error("--no-lockstep requires --parity-only")
    if a.interp_cache_source and not a.interp_cache:
        ap.error("--interp-cache-source requires --interp-cache")

    gen = os.path.join(a.work, "gen")
    covdir = os.path.join(a.work, "coverage")
    os.makedirs(covdir, exist_ok=True)
    if a.seed_coverage:
        for cov in glob.glob(os.path.join(a.seed_coverage, "*.cov")):
            dst = os.path.join(covdir, os.path.basename(cov))
            if not os.path.exists(dst):
                shutil.copyfile(cov, dst)
    routes = sorted(glob.glob(os.path.join(HERE, "routes", "*.args")))
    groups = session_groups(routes)
    lead = {r: g[0] for g in groups for r in g}
    shared = [g for g in groups if len(g) > 1]
    for g in shared:
        print("  one session serves %s" % ", ".join(os.path.splitext(os.path.basename(r))[0] for r in g))

    if not a.parity_only:
        print("1. translate")
        recompile(a.data, gen, sorted(glob.glob(os.path.join(covdir, "*.cov"))))
        print("2. build")
        # The unit tests run after the interpreter overlap below has started (same tests, same
        # verdict): they never touch the private runner snapshot, and the interpreter half of the
        # slowest route is the gate's critical path, so every second it starts earlier is one
        # the whole gate does not wait.
        build(gen, a.unit_jobs, run_tests=False)
    lockstep = {}
    atexit.register(stop_locksteps, lockstep)
    skip_coverage = False
    key = gen_digest = None
    if not a.no_coverage and not a.parity_only and a.coverage_record:
        key, gen_digest = coverage_key(a.data, routes), tree_digest(gen)
        skip_coverage = coverage_verified(a.coverage_record, key, gen_digest)
        if skip_coverage:
            print("3. coverage: skipped - the same inputs and generated code already gave a pass that added nothing")
    leads = [g[0] for g in groups]
    base_key = interpreter_key(a.data, a.interp_cache_source) if (a.interp_cache and not a.no_parity) else None
    cache_stats = {"hit": 0, "miss": 0}
    stats_lock = threading.Lock()

    def interp_run(r, exe=None, env=None):
        """The interpreter half of a route's parity, from the cache or fresh (and, with
        --verify-interp-cache, fresh and held to the cache)."""
        name = os.path.splitext(os.path.basename(r))[0]
        rundir = os.path.join(a.work, "runs", "%s_interp" % name)
        hit = None
        if a.interp_cache:
            key = route_cache_key(r, base_key)
            hit = cached_interp(a.interp_cache, key, name, rundir, r)
            if hit and not a.verify_interp_cache:
                with stats_lock:
                    cache_stats["hit"] += 1
                return hit
        fresh = headless("interp", a.data, a.work, name, route_args(r), ["--hash-every", "50000000"], r, exe, env)
        if a.interp_cache:
            if hit and fresh[:4] != hit[:4]:
                sys.exit("interpreter cache is STALE for %s: cached %s/%s, fresh %s/%s" % (
                    name, hit[0], hit[1], fresh[0], fresh[1]))
            store_interp(a.interp_cache, key, fresh)
            with stats_lock:
                cache_stats["miss"] += 1
        return fresh

    early, early_pool = {}, None
    coverage_runs = {}          # route -> the coverage run, when it ran the final build (step 4)
    if (not a.no_coverage and not a.parity_only and not skip_coverage and not a.no_parity
            and a.overlap_jobs > 0):
        exe, env = snapshot_runner(a.work)
        early_pool = concurrent.futures.ThreadPoolExecutor(max_workers=a.overlap_jobs)
        # If an earlier step fails, do not start the queued runs on the way out.
        atexit.register(early_pool.shutdown, wait=False, cancel_futures=True)
        early_started = time.time()
        for r in sorted(leads, key=lambda r: -expected_cost(r, "interp")):
            early[r] = early_pool.submit(interp_run, r, exe, env)
        print("  %d interpreter parity runs started beside coverage on %d workers (private runner %s)" % (
            len(early), a.overlap_jobs, exe))
    if not a.parity_only:
        unit_tests(a.unit_jobs)
        lap("translate and build")
    if not a.no_parity and not a.no_lockstep:
        lockstep.update(start_locksteps(a.work))
    if not a.no_coverage and not a.parity_only and not skip_coverage:
        print("3. coverage")
        cov_results = {}
        reuse = not a.no_parity and not a.no_reuse_coverage_runs

        def cover(r):
            name = os.path.splitext(os.path.basename(r))[0]
            # Appended to, never replaced: a build records only what it had
            # to INTERPRET, so code an earlier capture got translated is
            # absent from this one - dropping the old file would lose it.
            cov = os.path.join(covdir, name + ".cov")
            # With the parity step's checkpoints, a coverage run is that step's recompiled run whenever the
            # coverage adds no translated code (the build does not change): see step 5.
            extra = ["--coverage", cov] + (["--hash-every", "50000000"] if reuse else [])
            result = headless("recomp", a.data, a.work, name, route_args(r), extra, r)
            cov_results[r] = result
            icount, h, interp = result[:3]
            return name, icount, interp
        for name, icount, interp in parallel(a.jobs, [g[0] for g in groups], cover, cost=expected_cost,
                                             name=lambda r: os.path.splitext(os.path.basename(r))[0]):
            print("  %-20s %d clocks, %d interpreted" % (name, icount, interp))
        lap("coverage")
        print("4. translate again, build again")
        if recompile(a.data, gen, sorted(glob.glob(os.path.join(covdir, "*.cov")))):
            # The locksteps ran the first build; the rebuild replaces their executables.
            stop_locksteps(lockstep)
            build(gen, a.unit_jobs)
            if not a.no_parity and not a.no_lockstep:
                lockstep.update(start_locksteps(a.work))
        else:
            print("  the coverage added no translated code: the generated files are byte-identical, "
                  "so the first build stands")
            if reuse:
                coverage_runs = cov_results
            if a.coverage_record:
                record_coverage_verified(a.coverage_record, key, gen_digest)
        lap("second translate and build")
    if not a.no_parity:
        print("5. parity")
        bad = 0

        def replay(job):
            r, engine = job
            name = os.path.splitext(os.path.basename(r))[0]
            if engine == "interp":
                return interp_run(r)
            if r in coverage_runs and not a.check_coverage_reuse:
                return coverage_runs[r]
            fresh = headless(engine, a.data, a.work, name, route_args(r), ["--hash-every", "50000000"], r)
            if r in coverage_runs and fresh[:4] != coverage_runs[r][:4]:
                sys.exit("coverage run of %s differs from its parity run: %s/%s vs %s/%s" % (
                    name, coverage_runs[r][0], coverage_runs[r][1], fresh[0], fresh[1]))
            return fresh
        if coverage_runs and not a.check_coverage_reuse:
            print("  the recompiled half is the coverage runs (the same build, the same checkpoints)")
        elif coverage_runs:
            print("  checking: every recompiled parity run must equal its coverage run")
        engines = ("recomp",) if early else ("interp", "recomp")
        jobs = [(r, e) for r in leads for e in engines]
        done = parallel(a.jobs, jobs, replay, cost=lambda j: expected_cost(j[0], j[1]),
                        name=lambda j: "%s/%s" % (os.path.splitext(os.path.basename(j[0]))[0], j[1]))
        if early:
            # The interpreter halves started beside coverage: collect them (a failure inside one
            # exits here, as it would have in the parity pool).
            interp = {r: f.result() for r, f in early.items()}
            early_pool.shutdown()
            print("  [interpreter runs beside coverage finished %.0f s after they started]" % (time.time() - early_started))
            by_lead = {r: (interp[r], done[k]) for k, r in enumerate(leads)}
        else:
            by_lead = {r: (done[2 * k], done[2 * k + 1]) for k, r in enumerate(leads)}
        slow = []
        for g in groups:
            ri, rr = by_lead[g[0]]
            same = ri[:2] == rr[:2] and ri[3] == rr[3]
            for r in g:
                name = os.path.splitext(os.path.basename(r))[0]
                # Every route in the group is held to its own milestones on
                # the shared run (the leader's were checked as it ran).
                if r != g[0]:
                    for engine, run_result in zip(("interp", "recomp"), (ri, rr)):
                        with open(run_result[5]) as log:
                            errors = check_route(r, log.read(), run_result[4])
                        if errors:
                            sys.exit("route %s failed on the shared %s session: %s" % (name, engine, "; ".join(errors)))
                bad += not same
                print("  %-20s interp %d/%s  recomp %d/%s (%d interpreted)  %s" % (
                    name, ri[0], ri[1], rr[0], rr[1], rr[2], "IDENTICAL" if same else "DIFFERENT"))
                print("    %d checkpoints compared" % len(ri[3]))
                if not mostly_translated(rr[0], rr[2]):
                    slow.append(name)
        if a.interp_cache:
            print("  interpreter results: %d reused, %d run" % (cache_stats["hit"], cache_stats["miss"]))
        lap("parity")
        if bad:
            sys.exit("%d route(s) differ between the engines" % bad)
        if slow:
            sys.exit("over %d%% of the clock interpreted (find it with F117R_MISS_PROFILE=1): %s" % (100 * MAX_INTERPRETED, ", ".join(slow)))
        lockstep_checks = () if a.no_lockstep else (
                (6, "insn", "every translated instruction against the interpreter",
                 "translated instructions differ from the interpreter"),
                ("6b", "insn386", "every translated instruction under the 386 timing profile",
                 "translated instructions differ under the 386 timing profile"),
                (7, "func", "every matched routine against the original",
                 "matched routines differ from the original"),
                ("7b", "func2", "every matched routine at seed 0xC0FFEE",
                 "matched routines differ from the original at seed 0xC0FFEE"),
                ("7c", "func3", "every matched routine at this commit's seed %s" % LOCKSTEPS[4][3][2],
                 "matched routines differ from the original at seed %s" % LOCKSTEPS[4][3][2]))
        for number, key, what, message in lockstep_checks:
            print("%s. %s" % (number, what))
            proc, log = lockstep[key]
            proc.wait()
            log.seek(0)
            out = log.read()
            last = out.strip().splitlines()[-1:] or ["(no output)"]
            print("  " + last[0])
            if proc.returncode != 0:
                print("\n".join(l for l in out.splitlines() if "MISMATCH" in l))
                sys.exit(message)
            lap(what)
            if key == "func":
                func_out = out
        if a.no_lockstep:
            print("6-8. lockstep and routes-only checks reused from the verified same-base gate")
        else:
            print("8. every routes-only matched routine runs on a route")
            unrun = routes_only_unrun(func_out, os.path.join(a.work, "runs"))
            if unrun:
                for name in unrun:
                    print("  NOT RUN: " + name)
                sys.exit("%d matched routine(s) have no evidence: the lockstep cannot test them and no route runs them"
                         % len(unrun))
            print("  every routes-only routine ran on at least one route")
        print("9. no matched routine runs past its event limit on a route")
        over = overruns(os.path.join(a.work, "runs"))
        if over:
            for line in over:
                print("  " + line)
            sys.exit("%d matched routine(s) ran past the event limit" % len(over))
        print("  none did")
    print("done: %s" % os.path.join(ROOT, "build", "f117a.exe"))


if __name__ == "__main__":
    main()
