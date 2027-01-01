#!/usr/bin/env python3
"""Compiles every C and C++ source file, tests and tools included, for Linux (x86-64), macOS (Apple silicon) and Windows with Zig, the compiler the
setup downloads (docs/porting.md). Windows is in it because players build with Zig while the developer's own build uses Visual Studio, which takes code
that Zig refuses: on 31 December 2026 a __DATE__ in the log would have stopped every install. It only compiles: no system libraries are linked and nothing is run.

  py tools/port_check.py --zig ZIG.EXE --sdl SDL3/include [--gen GENERATED_DIR] [--target linux|macos|windows]

--gen adds the recompiled game code. Exit code 1 when a file fails. Files that belong to Windows (WINDOWS_ONLY) are left out.
matched.c and the game code are read and checked but not turned into machine code (that takes minutes and finds nothing more).
"""
import argparse, concurrent.futures, os, pathlib, subprocess, sys, tempfile

REPO = pathlib.Path(__file__).resolve().parent.parent
TARGETS = {"linux": "x86_64-linux-gnu", "macos": "aarch64-macos", "windows": "x86_64-windows-gnu"}
WINDOWS_ONLY = {"gpu_timestamps.cpp"}          # Direct3D 12's own timers, a measuring tool that is off in every build for players
INCLUDES = ["src/cpu", "src/machine", "src/recomp", "src/fixes", "src/matched", "src/host", "src/present", "src/mac",
            "third_party/dosbox-dbopl", "third_party/nuked-opl3", "third_party"]


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--zig", required=True)
    ap.add_argument("--sdl", required=True, help="SDL3's include folder")
    ap.add_argument("--gen", help="the folder with the recompiled game code")
    ap.add_argument("--target", choices=sorted(TARGETS))
    ap.add_argument("--jobs", type=int, default=min(12, max(1, (os.cpu_count() or 4) // 2)))
    a = ap.parse_args()
    a.sdl = os.path.abspath(a.sdl)
    a.gen = a.gen and os.path.abspath(a.gen)
    a.zig = os.path.abspath(a.zig) if os.path.exists(a.zig) else a.zig

    files = [p for d in ("src", "third_party", "tests", "tools") for e in ("*.c", "*.cpp") for p in sorted((REPO / d).rglob(e))
             if p.name not in WINDOWS_ONLY]
    if a.gen:
        files += sorted(pathlib.Path(a.gen).glob("gen_*.c"))
    targets = [a.target] if a.target else sorted(TARGETS)
    failed = []
    with tempfile.TemporaryDirectory() as tmp:
        def one(job):
            k, target, path = job
            cpp = path.suffix == ".cpp"
            light = path.name == "matched.c" or path.name.startswith("gen_")
            cmd = [a.zig, "c++" if cpp else "cc", "-target", TARGETS[target], "-std=c++17" if cpp else "-std=c11", "-O0", "-Wno-everything", "-Werror=date-time",
                   "-D_DEFAULT_SOURCE", "-ferror-limit=50"]
            cmd += ["-fsyntax-only"] if light else ["-c", "-o", str(pathlib.Path(tmp) / f"{k}.o")]
            cmd += [f"-I{REPO / i}" for i in INCLUDES] + [f"-I{a.sdl}"] + ([f"-I{a.gen}"] if a.gen else []) + [str(path)]
            khronos = pathlib.Path(a.sdl).parent / "src/video/khronos"
            if path.name == "rashader.c" and target != "macos" and khronos.is_dir():      # as CMakeLists.txt does with SDL's source; the Mac's Metal part needs Apple's headers
                cmd += ["-DF117_RASHADER_VULKAN", f"-I{khronos}"]
            r = subprocess.run(cmd, capture_output=True, text=True, encoding="utf-8", errors="replace", cwd=tmp)
            errors = [x for x in r.stderr.splitlines() if "error:" in x]
            if light and errors and all(x.endswith("error: FileNotFound") for x in errors):
                return target, path, 0, ""         # Zig looks for the object file that a mere check does not write
            return target, path, r.returncode, r.stderr
        jobs = [(k, t, p) for k, (t, p) in enumerate((t, p) for t in targets for p in files)]
        jobs.sort(key=lambda j: -j[2].stat().st_size)
        with concurrent.futures.ThreadPoolExecutor(a.jobs) as pool:
            for target, path, rc, err in pool.map(one, jobs):
                if rc:
                    failed.append((target, path))
                    lines = [s for s in err.splitlines() if "error" in s][:12] or err.splitlines()[:12]
                    print(f"{target}: {path.name} fails\n  " + "\n  ".join(lines))
    for t in targets:
        n = sum(1 for f in failed if f[0] == t)
        print(f"{t} ({TARGETS[t]}): {len(files) - n} of {len(files)} files compile")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
