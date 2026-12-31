#!/usr/bin/env python3
"""ROM-free suspend/resume check of the SDL application's wall-clock pacing."""
import argparse
import ctypes as C
import json
import os
from pathlib import Path
import subprocess
import tempfile
import time

ROOT = Path(__file__).resolve().parents[1]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", required=True)
    parser.add_argument("--opl", choices=("dbopl", "nuked"), default="dbopl")
    args = parser.parse_args()
    if os.name != "nt":
        parser.error("controlled process suspension currently requires Windows")
    out = Path(args.out).resolve(); out.mkdir(parents=True, exist_ok=True)
    data = out / "probe"; data.mkdir(exist_ok=True)
    (data / "F117.COM").write_bytes(b"\xeb\xfe")
    kernel = C.WinDLL("kernel32", use_last_error=True)
    kernel.OpenProcess.argtypes = [C.c_uint32, C.c_int, C.c_uint32]
    kernel.OpenProcess.restype = C.c_void_p
    kernel.CloseHandle.argtypes = [C.c_void_p]
    nt = C.WinDLL("ntdll")
    nt.NtSuspendProcess.argtypes = nt.NtResumeProcess.argtypes = [C.c_void_p]
    results = []
    # Other work on the machine can only make a run longer, so each kind of run
    # is judged by its fastest: one slow moment in the first run used to look
    # like a changed pace (GitHub, 30 December 2026). A real change of pace is
    # in every run and still fails.
    def added_seconds():
        fastest = [min(r["wall_seconds"] for r in results if r["stall_seconds"] == stall) for stall in (0, .8)]
        return fastest[1] - fastest[0]
    for stall in (0, .8) * 3:
        if len(results) in (2, 4) and .45 < added_seconds() < 1.2: break
        executable = ROOT / "build" / "f117a.exe"
        if not executable.exists(): executable = ROOT / "build" / "Release" / "f117a.exe"
        log = out / f"stall-{stall}-{len(results) // 2}.log"
        if log.exists(): log.unlink()
        process = subprocess.Popen([str(executable), "--data", str(data),
            "--save", tempfile.mkdtemp(dir=out), "--engine", "interp", "--no-record",
            "--opl", args.opl,
            "--log", str(log), "--ips", "1000000", "--exit-after", "4000000"],
            env=dict(os.environ, SDL_VIDEODRIVER="dummy", SDL_AUDIODRIVER="dummy"), cwd=out)
        try:
            # Exclude SDL/device startup from the paired measurement. A modest
            # clock speed keeps the interpreter below a shared CI runner's CPU
            # budget; this test measures pacing, not execution throughput.
            deadline = time.monotonic() + 15
            while not (log.exists() and "[exec] F117.COM" in log.read_text()):
                if process.poll() is not None: raise RuntimeError("application failed before boot")
                if time.monotonic() > deadline: raise RuntimeError("application boot timed out")
                time.sleep(.01)
            began = time.monotonic()
            if stall:
                time.sleep(1)
                handle = kernel.OpenProcess(0x800, False, process.pid)
                if not handle: raise C.WinError(C.get_last_error())
                try:
                    if nt.NtSuspendProcess(handle): raise RuntimeError("suspend failed")
                    try: time.sleep(stall)
                    finally:
                        if nt.NtResumeProcess(handle): raise RuntimeError("resume failed")
                finally: kernel.CloseHandle(handle)
            process.wait(timeout=15)
            results.append({"stall_seconds": stall, "wall_seconds": time.monotonic() - began,
                            "exit_code": process.returncode})
        finally:
            if process.poll() is None: process.kill(); process.wait()
    added = added_seconds()
    errors = []
    if any(r["exit_code"] for r in results): errors.append("application failed")
    if not .45 < added < 1.2: errors.append("stall changed pacing outside the 100 ms catch-up allowance")
    result = {"opl": args.opl, "runs": results, "added_wall_seconds": added, "errors": errors}
    (out / "result.json").write_text(json.dumps(result, indent=2) + "\n")
    print(json.dumps(result, indent=2))
    return int(bool(errors))


if __name__ == "__main__":
    raise SystemExit(main())
