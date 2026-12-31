"""The graphics card programs for macOS, from the same sources as the others (docs/porting.md).

    py tools/make_metal.py --dxc DXC --shadercross SHADERCROSS     write src/present/gpu/metal/*.msl
    py tools/make_metal.py --check                                 are they made from the sources as they are now?

Windows and Linux compile the .hlsl files when the game is built. A Mac has no compiler for them, so the Metal text is made here once and kept
in the repository: HLSL to SPIR-V with Microsoft's public dxc (the command CMakeLists.txt uses for Vulkan), then to Metal with SDL_shadercross
(github.com/libsdl-org/SDL_shadercross, built with SPIRV-Cross), which numbers textures and buffers the way SDL expects. sources.sha256 holds a
sum of everything that went in; the check compares it, so a changed program cannot leave an old Metal one behind.

The three exact programs work in 64-bit fractions, which no Mac graphics card has: they are left out, and hardware drawing does without them."""
import argparse
import hashlib
import re
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
GPU = ROOT / 'src/present/gpu'
OUT = GPU / 'metal'
SUMS = OUT / 'sources.sha256'
LEFT_OUT = {'bands_x', 'polys_x', 'strokes_x'}
MSL_VERSION = '2.1.0'                       # macOS 10.14


def programs():
    """(name, source, profile, entry) from CMakeLists.txt, the one list of them."""
    text = (ROOT / 'CMakeLists.txt').read_text(encoding='utf-8')
    block = re.search(r'foreach\(program (.*?)\)\n', text, re.S).group(1)
    return [tuple(p.split(':')) for p in block.split() if p.split(':')[0] not in LEFT_OUT]


def source_sum():
    h = hashlib.sha256(MSL_VERSION.encode())
    files = sorted({GPU / f'{p[1]}.hlsl' for p in programs()}) + [GPU / 'vulkan.hlsli', ROOT / 'src/present/band_palette.h']
    for f in files:
        h.update(f.name.encode() + b'\0' + f.read_bytes().replace(b'\r\n', b'\n') + b'\0')
    h.update(repr(programs()).encode())
    return h.hexdigest()


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--check', action='store_true')
    ap.add_argument('--dxc')
    ap.add_argument('--shadercross')
    a = ap.parse_args()
    if a.check:
        missing = [p[0] for p in programs() if not (OUT / f'gpu_{p[0]}.msl').is_file()]
        old = not SUMS.is_file() or SUMS.read_text().strip() != source_sum()
        if missing or old:
            print('The Metal programs', f'lack {", ".join(missing)}' if missing else 'are older than their sources', '(run tools/make_metal.py)')
            return 1
        print(f'{len(programs())} Metal programs are made from the sources as they are')
        return 0
    if not a.dxc or not a.shadercross:
        ap.error('--dxc and --shadercross are needed')
    OUT.mkdir(exist_ok=True)
    with tempfile.TemporaryDirectory() as tmp:
        for name, source, profile, entry in programs():
            spv, msl = Path(tmp) / 'p.spv', Path(tmp) / 'p.msl'
            subprocess.run([a.dxc, '-nologo', '-spirv', '-fspv-target-env=vulkan1.0', '-fvk-use-dx-layout', '-T', profile, '-E', entry, '-Fo', str(spv),
                            str(GPU / f'{source}.hlsl')], check=True)
            stage = {'cs': 'compute', 'vs': 'vertex', 'ps': 'fragment'}[profile[:2]]
            subprocess.run([a.shadercross, str(spv), '-s', 'SPIRV', '-d', 'MSL', '-t', stage, '-e', entry, '-o', str(msl), '--msl-version', MSL_VERSION], check=True)
            text = msl.read_bytes().rstrip(b'\0').replace(b'\r\n', b'\n').rstrip() + b'\n'
            wanted = 'main0' if entry == 'main' else entry
            if not re.search(rb'\b' + wanted.encode() + rb'\(', text):
                raise SystemExit(f'{name}: no function {wanted}')
            (OUT / f'gpu_{name}.msl').write_bytes(f'// Made by tools/make_metal.py from src/present/gpu/{source}.hlsl ({entry}). Do not edit.\n'.encode() + text)
    SUMS.write_bytes(source_sum().encode() + b'\n')
    print(f'{len(programs())} programs written to {OUT}')
    return 0


if __name__ == '__main__':
    sys.exit(main())
