"""Run GitHub's Python test steps here, all at once, before a push: they are not part of ctest.

The list is read from .github/workflows/windows.yml, so a new step there is run here too. Hidden and silent.

    py tools/ci_steps.py [--build build] [--jobs 8] [--only NAME]
"""
import argparse
from concurrent.futures import ThreadPoolExecutor
import os
from pathlib import Path
import re
import subprocess
import sys
import time

ROOT = Path(__file__).resolve().parent.parent


def steps(workflow):
    """The `python tests/...` and `python tools/...` command lines of the workflow, in order, each once."""
    found = []
    for line in workflow.splitlines():
        match = re.match(r"\s*(?:- )?(?:run:\s*)?python ((?:tests|tools)/\S+\.py.*?)\s*$", line)
        if match and match[1] not in found:
            found.append(match[1])
    return found


def run(step, build):
    step_here = step if os.name == "nt" else re.sub(r"(build/Release/\S+)\.exe", r"\1", step)
    args = step_here.replace("build/Release/", build.rstrip("/") + "/").split()
    env = {k: v for k, v in os.environ.items() if not k.startswith("F117_")}
    env.update(SDL_VIDEODRIVER="dummy", SDL_AUDIODRIVER="dummy")
    began = time.monotonic()
    done = subprocess.run([sys.executable, *args], cwd=ROOT, env=env, capture_output=True, text=True, errors="replace")
    return step, done.returncode, time.monotonic() - began, done.stdout + done.stderr


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--build", default="build")
    parser.add_argument("--jobs", type=int, default=8)
    parser.add_argument("--only", default="")
    args = parser.parse_args()
    wanted = [s for s in steps((ROOT / ".github/workflows/windows.yml").read_text(encoding="utf-8")) if args.only in s]
    failed = 0
    with ThreadPoolExecutor(args.jobs) as pool:
        for step, code, seconds, output in pool.map(lambda s: run(s, args.build), wanted):
            print(f"{'pass' if code == 0 else 'FAIL'} {seconds:6.1f} s  {step.split()[0]}", flush=True)
            if code:
                failed += 1
                print(output[-3000:], flush=True)
    print(f"{len(wanted) - failed} of {len(wanted)} steps passed")
    return 1 if failed or not wanted else 0


if __name__ == "__main__":
    sys.exit(main())
