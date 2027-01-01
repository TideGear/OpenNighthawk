#!/usr/bin/env python3
"""Setup for Linux and macOS (experimental): builds OpenNighthawk on this computer from the player's own copy of the game.

The counterpart of setup.ps1 and its wizard, for systems without PowerShell (docs/porting.md). The steps are the same: agree to the licences, check the
game's files, copy them to the install's library, translate the game's code, compile, install, write f117a.ini, add an entry to the desktop's menu.
The compiler, CMake, Ninja and the system's own libraries are the player's: setup says what is missing and how to get it, and never asks for administrator
rights. What it downloads (SDL and Munt; on Linux Microsoft's shader compiler and PDFium; on a Mac librashader) comes from the publishers and is checked by
SHA-256."""
import argparse
import hashlib
import os
import platform
import re
import shutil
import stat
import subprocess
import sys
import tarfile
import urllib.request
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
MAC = sys.platform == 'darwin'
HOME = Path.home()
MARKER = '.opennighthawk-install'

SDL = ('sdl-3.4.8.zip', 'https://codeload.github.com/libsdl-org/SDL/zip/refs/tags/release-3.4.8',
       '9ff97fce9ffb64abd071de3e177a26fa6c9f1283a56ed166889345666ba3ef9b', 'SDL-release-3.4.8')
MUNT = ('munt.zip', 'https://codeload.github.com/munt/munt/zip/6e7c01fba7e1d50c8fa705834889fd0eac136075',
        '596a889bf204fe522228a414127a92890ccce13e9bef431c445ac325a5ff5944', 'munt-6e7c01fba7e1d50c8fa705834889fd0eac136075')
DXC = ('dxc.tar.gz', 'https://github.com/microsoft/DirectXShaderCompiler/releases/download/v1.8.2502/linux_dxc_2025_02_20.x86_64.tar.gz',
       'e0580d90dbf6053a783ddd8d5153285f0606e5deaad17a7a6452f03acdf88c71', 'dxc')
# Two libraries the game loads if they are beside it: PDFium draws the manual's pages on Linux (macOS and Windows have their own way), and librashader
# the RetroArch shaders. librashader's author has no Linux file to download, but packages for the distributions (docs/linux-macos.md).
_PDFIUM = 'https://github.com/bblanchon/pdfium-binaries/releases/download/chromium%2F8244/'
PDFIUM = {'x86_64': ('pdfium-linux-x64.tgz', _PDFIUM + 'pdfium-linux-x64.tgz', 'ad5d71bf468039425f6022ddcb1e4e30059dba4f5b72c65a22cd1f9b4d9aff44', 'pdfium'),
          'aarch64': ('pdfium-linux-arm64.tgz', _PDFIUM + 'pdfium-linux-arm64.tgz', 'b9337879acbcac2d0369d7ff4b8d55a8bb6a32bfa1a77736743bcb5c2c64bfda', 'pdfium')}
_SHADERS = 'https://github.com/SnowflakePowered/librashader/releases/download/librashader-v0.12.0/'
LIBRASHADER = {'arm64': ('librashader.zip', _SHADERS + 'librashader-aarch64-macos-v0.12.0-optimized.zip', '49808004a4904f6a99e0231092dcfdfe52b7b61f68430a4c9f1e165749c4c90e', 'librashader'),
               'x86_64': ('librashader.zip', _SHADERS + 'librashader-x86_64-macos-v0.12.0-optimized.zip', '8b2a50cefacf4073e8fa4757bec30242a788068c4096a580d94430688c184767', 'librashader')}

# As in setup-library.ps1: the game's own file types, and the MT-32 ROMs by SHA-1.
GAME_TYPES = {'.pic', '.pal', '.pan', '.3dg', '.3dt', '.3dx', '.wld', '.exe', '.com', '.117', '.log', '.fil', '.eps', '.ss'}
MT32_CONTROL = {'b083518fffb7f66b03c23b7eb4f868e62dc5a987', 'a553481f4e2794c10cfe597fef154eef0d8257de', 'e17a3a6d265bf1fa150312061134293d2b58288c',
                '5a5cb5a77d7d55ee69657c2f870416daed52dea7', '7b8c2a5ddb42fd0732e2f22b3340dcf5360edf92', '47b52adefedaec475c925e54340e37673c11707c',
                '2869cf4c235d671668cfcb62415e2ce8323ad4ed', '2c16432b6c73dd2a3947cba950a0f4c19d6180eb', '5837064c9df4741a55f7c4d8787ac158dff2d3ce',
                'a439fbb390da38cada95a7cbb1d6ca199cd66ef8', '73683d585cd6948cc19547942ca0e14a0319456d', 'dc1c5b1b90a4646d00f7daf3679733c7badc7077'}
MT32_PCM = {'f6b1eebc4b2d200ec6d3d21d51325d5b48c60252', '289cc298ad532b702461bfc738009d9ebe8025ea'}

APT = ('sudo apt install build-essential cmake ninja-build pkg-config libx11-dev libxext-dev libxrandr-dev libxcursor-dev libxfixes-dev libxi-dev libxss-dev '
       'libxkbcommon-dev libwayland-dev wayland-protocols libegl-dev libgl-dev libdrm-dev libgbm-dev libdecor-0-dev libasound2-dev libpulse-dev '
       'libpipewire-0.3-dev libudev-dev libdbus-1-dev')
DNF = ('sudo dnf install gcc gcc-c++ cmake ninja-build pkgconf-pkg-config libX11-devel libXext-devel libXrandr-devel libXcursor-devel libXfixes-devel '
       'libXi-devel libXScrnSaver-devel libxkbcommon-devel wayland-devel wayland-protocols-devel mesa-libEGL-devel mesa-libGL-devel libdrm-devel '
       'mesa-libgbm-devel libdecor-devel alsa-lib-devel pulseaudio-libs-devel pipewire-devel systemd-devel dbus-devel')
PACMAN = ('sudo pacman -S --needed base-devel cmake ninja pkgconf libx11 libxext libxrandr libxcursor libxfixes libxi libxss libxkbcommon wayland '
          'wayland-protocols mesa libdrm libdecor alsa-lib libpulse pipewire systemd-libs dbus')


class Stop(Exception):
    """Setup cannot go on; the text says why and what to do."""


def say(text):
    print('## ' + text, flush=True)


def package_command():
    """How this system installs what the build needs."""
    if MAC:
        return "xcode-select --install   (Apple's compiler), then: brew install cmake ninja   (https://brew.sh)"
    for tool, command in (('apt', APT), ('dnf', DNF), ('pacman', PACMAN)):
        if shutil.which(tool):
            return command
    return 'a C and C++ compiler, CMake 3.24 or newer, Ninja, pkg-config and the development files of X11, Wayland, EGL, ALSA, PulseAudio and udev'


def check_tools():
    missing = [t for t in ('cmake', 'ninja') if not shutil.which(t)]
    if not (shutil.which('cc') or shutil.which('gcc') or shutil.which('clang')):
        missing.append('a C compiler')
    if not (shutil.which('c++') or shutil.which('g++') or shutil.which('clang++')):
        missing.append('a C++ compiler')
    if not missing:
        found = re.search(r'(\d+)\.(\d+)', subprocess.run(['cmake', '--version'], capture_output=True, text=True).stdout)
        if not found or (int(found[1]), int(found[2])) < (3, 24):
            raise Stop(f'CMake {found[0] if found else "?"} is too old: 3.24 or newer is needed. "python3 -m pip install --user cmake" gives a new one.')
        return
    raise Stop('Missing: ' + ', '.join(missing) + '. Install what the build needs with:\n\n  ' + package_command() + '\n\nThen run setup again.')


def fetch(item, folder, archives):
    """Download (or take from archives) and unpack one source, checked. Returns its folder."""
    name, url, want, inside = item
    file = folder / name
    if archives:
        shutil.copyfile(Path(archives) / name, file)
    else:
        try:
            with urllib.request.urlopen(url) as r, file.open('wb') as f:
                shutil.copyfileobj(r, f)
        except OSError as e:                                # urllib's errors are OSErrors
            hint = ' On a Mac with Python from python.org, run its "Install Certificates.command" first.' if MAC and 'CERTIFICATE' in str(e) else ''
            raise Stop(f'{name} could not be downloaded from {url} ({e}).{hint}')
    if hashlib.sha256(file.read_bytes()).hexdigest() != want:
        raise Stop(f'The download of {name} is not the expected file. Setup stopped.')
    if name.endswith('.zip'):
        with zipfile.ZipFile(file) as z:
            z.extractall(folder if any(n.startswith(inside + '/') for n in z.namelist()) else folder / inside)
    else:
        (folder / inside).mkdir()
        with tarfile.open(file) as t:
            if hasattr(tarfile, 'data_filter'):
                t.extractall(folder / inside, filter='data')
            else:
                t.extractall(folder / inside)
    file.unlink()
    return folder / inside


def game_candidates(named=None):
    """Folders that hold VGAME.EXE: the one named, else where Steam, Heroic, Lutris and GOG's installer usually put it."""
    if named:
        roots = [Path(named).expanduser()]
    else:
        steam = [HOME / 'Library/Application Support/Steam'] if MAC else [HOME / '.local/share/Steam', HOME / '.steam/steam', HOME / '.var/app/com.valvesoftware.Steam/.local/share/Steam']
        libraries = []
        for s in steam:
            libraries.append(s)
            vdf = s / 'steamapps/libraryfolders.vdf'
            if vdf.is_file():
                libraries += [Path(p.replace('\\\\', '/')) for p in re.findall(r'"path"\s+"([^"]+)"', vdf.read_text(errors='replace'))]
        roots = [p for lib in libraries for p in (lib / 'steamapps/common').glob('*F-117A*')]
        roots += [p for base in (HOME / 'Games', HOME / 'GOG Games', HOME / 'Games/Heroic', HOME / 'Downloads') if base.is_dir() for p in base.glob('*F-117A*')]
    seen = []
    for root in roots:
        for d in (root, root / 'F-117A'):
            if find_file(d, 'VGAME.EXE') and d.resolve() not in seen:
                seen.append(d.resolve())
    return seen


def find_file(folder, name):
    """A file whatever the case of its name; None when it is not there."""
    try:
        return next((p for p in folder.iterdir() if p.name.lower() == name.lower() and p.is_file()), None)
    except OSError:
        return None


def verified(folder):
    return subprocess.run([sys.executable, str(ROOT / 'tools/verify_install.py'), '--data', str(folder)]).returncode == 0


def replace_folder(part, fill):
    """Fill a new folder beside part, then swap it in: a failure leaves the old one as it was."""
    new, old = part.with_name(part.name + '.new'), part.with_name(part.name + '.old')
    for p in (new, old):
        if p.exists():
            shutil.rmtree(p)
    new.mkdir(parents=True)
    try:
        fill(new)
    except BaseException:
        shutil.rmtree(new, ignore_errors=True)
        raise
    if part.exists():
        part.rename(old)
    new.rename(part)
    if old.exists():
        shutil.rmtree(old)


def import_game(game, library, check=verified):
    def fill(into):
        files = [p for p in game.iterdir() if p.is_file() and p.suffix.lower() in GAME_TYPES and not p.name.lower().startswith('unins')]
        for p in files:
            shutil.copyfile(p, into / p.name.upper())       # one spelling, for systems that tell upper from lower case
        if not files or not check(into):
            raise Stop('The copy of the game files does not match the verified version.')
    replace_folder(library / 'dos', fill)


def import_mt32(source, library):
    roms = []
    for p in sorted(Path(source).expanduser().iterdir()):
        if p.is_file() and p.stat().st_size <= 2 << 20:
            h = hashlib.sha1(p.read_bytes()).hexdigest()
            if h in MT32_CONTROL or h in MT32_PCM:
                roms.append((p, h))
    if not any(h in MT32_CONTROL for _, h in roms) or not any(h in MT32_PCM for _, h in roms):
        raise Stop('no MT-32 control ROM with its PCM ROM was recognised there')

    def fill(into):
        for p, _ in roms:
            shutil.copyfile(p, into / p.name)
    replace_folder(library / 'mt32-roms', fill)
    return len(roms)


def import_manual(game, library):
    for folder in (game, game.parent):
        for p in sorted(folder.glob('*'), key=lambda q: (q.name.lower() != 'manual.pdf', q.name)):
            if p.suffix.lower() == '.pdf' and 'manual' in p.stem.lower() and p.is_file() and b'%PDF-' in p.read_bytes()[:1024]:
                replace_folder(library / 'manual', lambda into: shutil.copyfile(p, into / 'Manual.pdf'))
                return p
    return None


def import_mac(source, library, work):
    """The Mac release's sounds and graphics, from an unpacked copy or, with unar installed, its archive. Returns what came in."""
    source, got = Path(source).expanduser(), set()

    def take(folder):
        for part, script in (('mac-sounds', 'mac_sounds.py'), ('mac-graphics', 'mac_graphics.py')):
            if part not in got and subprocess.run([sys.executable, str(ROOT / 'tools' / script), str(folder), '--out', str(library / part)]).returncode == 0:
                got.add(part)
    take(source)
    if len(got) < 2:
        kinds = {'.sit', '.sitx', '.sea', '.hqx', '.bin', '.cpt', '.zip'}
        archives = [source] if source.is_file() else [p for p in source.rglob('*') if p.suffix.lower() in kinds]
        if archives and not shutil.which('unar'):
            say('The Mac archive needs the program unar to unpack it (package unar; on a Mac: brew install unar).')
            archives = []
        n = 0
        while archives and len(got) < 2 and n < 40:
            n += 1
            into = work / f'mac-{n}'
            if subprocess.run(['unar', '-q', '-k', 'visible', '-o', str(into), str(archives.pop(0))]).returncode == 0:
                take(into)
                archives += [p for p in into.rglob('*') if p.suffix.lower() in kinds - {'.zip'}]
    return got


def set_options(text, options):
    """f117a.ini's text with these keys set: an active line is replaced, else the first commented example becomes the line, else one is added."""
    lines = text.rstrip('\n').split('\n')
    for key, value in options.items():
        active = [i for i, l in enumerate(lines) if re.match(rf'\s*{re.escape(key)}\s*=', l)]
        example = [i for i, l in enumerate(lines) if re.match(rf'\s*;\s*{re.escape(key)}\s*=', l)]
        at = (active or example or [None])[0]
        if at is None:
            lines.append(f'{key} = {value}')
        else:
            lines[at] = f'{key} = {value}'
            for i in reversed(active[1:]):
                del lines[i]
    return '\n'.join(lines).rstrip('\n') + '\n'


def write_settings(install, library):
    ini = install / 'f117a.ini'
    text = (ini if ini.is_file() else ROOT / 'f117a.example.ini').read_text(encoding='utf-8')
    options = {'data': 'library/dos'}
    for key, part in (('mt32-roms', 'mt32-roms'), ('mac-sounds', 'mac-sounds'), ('mac-graphics-files', 'mac-graphics')):
        if (library / part).is_dir():
            options[key] = 'library/' + part
    ini.write_text(set_options(text, options), encoding='utf-8')


def run(command, log, env=None):
    log.write('\n$ ' + ' '.join(map(str, command)) + '\n')
    log.flush()
    if subprocess.run([str(c) for c in command], stdout=log, stderr=subprocess.STDOUT, env=env).returncode:
        raise Stop(f'This step failed: {Path(str(command[0])).name} {command[1]}. The whole output is in {log.name}')


def build(data, work, log, archives, jobs):
    say('Downloading SDL and Munt source code (18 MB)')
    sources = work / 'sources'
    sources.mkdir(parents=True)
    sdl, munt = fetch(SDL, sources, archives), fetch(MUNT, sources, archives)
    options = []
    if not MAC:
        if platform.machine() in ('x86_64', 'AMD64'):
            say("Downloading Microsoft's shader compiler (45 MB)")
            dxc = fetch(DXC, sources, archives) / 'bin/dxc'
            dxc.chmod(dxc.stat().st_mode | stat.S_IXUSR)
            options = [f'-DF117R_DXC_SPIRV={dxc}']
        else:
            say('There is no shader compiler for this processor: the game will draw its 3D pictures with the processor instead of the graphics card')
            options = ['-DF117R_SPIRV=OFF']
    say('Preparing the translator')
    common = ['cmake', '-S', ROOT, '-G', 'Ninja', '-DCMAKE_BUILD_TYPE=Release']
    run(common + ['-B', work / 'bootstrap', '-DF117R_BUILD_APP=OFF', '-DF117R_BUILD_TESTS=ON'], log)
    run(['cmake', '--build', work / 'bootstrap', '--target', 'f117cpu_api', '--parallel', jobs], log)
    libraries = [p for p in (work / 'bootstrap').glob('*f117cpu_api.*') if p.suffix in ('.so', '.dylib')]
    if len(libraries) != 1:
        raise Stop('The unpacking library was not built.')
    say("Translating the game's code from your copy")
    run([sys.executable, ROOT / 'recompiler/recomp.py', '--data', data, '--out', work / 'generated', '--jobs', min(jobs, 3)], log,
        dict(os.environ, F117R_CPU_DLL=str(libraries[0])))
    say('Compiling OpenNighthawk (the longest step, several minutes)')
    run(common + ['-B', work / 'build', '-DF117R_BUILD_TESTS=OFF', f'-DF117R_GEN_DIR={work / "generated"}', f'-DFETCHCONTENT_SOURCE_DIR_SDL3={sdl}',
                  f'-DF117R_MT32EMU_SOURCE={munt / "mt32emu"}', '-DSDL_X11_XTEST=OFF'] + options, log)
    run(['cmake', '--build', work / 'build', '--target', 'f117a', '--parallel', jobs], log)
    return work / 'build'


def optional_library(work, install, archives):
    """The manual's pages on Linux, RetroArch shaders on a Mac. The game is complete without them."""
    machine = platform.machine().replace('AMD64', 'x86_64')
    item = (LIBRASHADER if MAC else PDFIUM).get(machine)
    if not item:
        say(f'There is no {"librashader" if MAC else "PDFium"} for this processor ({machine})')
        return None
    say('Downloading librashader, for RetroArch shaders (12 MB)' if MAC else "Downloading PDFium, for the manual's pages (4 MB)")
    got = fetch(item, work / 'sources', archives)
    library = got / ('librashader.dylib' if MAC else 'lib/libpdfium.so')
    target = install / library.name
    target.unlink(missing_ok=True)                          # a running program keeps its old file
    shutil.copyfile(library, target)
    if (got / 'LICENSE').is_file():                         # PDFium's own, and those of the libraries inside it
        licences = install / 'licences' / 'pdfium'
        shutil.rmtree(licences, ignore_errors=True)
        licences.mkdir(parents=True)
        shutil.copyfile(got / 'LICENSE', licences / 'LICENSE')
        for p in sorted((got / 'licenses').glob('*')):
            shutil.copyfile(p, licences / p.name)
    return target


def install_program(built, install):
    """The program, its two libraries under the names it asks for, and the graphics card programs."""
    install.mkdir(parents=True, exist_ok=True)
    wanted = [built / 'f117a'] + [p for p in built.iterdir() if p.suffix in ('.spv', '.msl')]
    pattern = r'lib(SDL3|mt32emu)\.\d+\.dylib$' if MAC else r'lib(SDL3|mt32emu)\.so\.\d+$'
    libraries = [p for p in built.rglob('lib*') if re.match(pattern, p.name)]
    if len({p.name for p in libraries}) != 2:
        raise Stop('The build did not make the SDL and Munt libraries.')
    for p in wanted + libraries:
        target = install / p.name
        if target.exists():
            target.unlink()                                 # a running program keeps its old file
        shutil.copy2(p.resolve(), target)
    shutil.copyfile(ROOT / 'tools/source-version.txt', install / 'source-version.txt')
    shutil.copyfile(ROOT / 'f117a.example.ini', install / 'f117a.example.ini')
    (install / MARKER).write_text('OpenNighthawk install made by setup\n')


def menu_entry(install, base=None):
    """An entry in the desktop's menu (Linux) or a small application in ~/Applications (macOS). Returns its path."""
    if MAC:
        app = (base or HOME / 'Applications') / 'OpenNighthawk.app'
        (app / 'Contents/MacOS').mkdir(parents=True, exist_ok=True)
        start = app / 'Contents/MacOS/OpenNighthawk'
        start.write_text('#!/bin/sh\nexec ' + "'" + str(install / 'f117a').replace("'", "'\\''") + "'\n")
        start.chmod(0o755)
        (app / 'Contents/Info.plist').write_text('<?xml version="1.0" encoding="UTF-8"?>\n<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">\n'
                                                 '<plist version="1.0"><dict><key>CFBundleExecutable</key><string>OpenNighthawk</string><key>CFBundleIdentifier</key><string>opennighthawk.local</string>'
                                                 '<key>CFBundleName</key><string>OpenNighthawk</string><key>CFBundlePackageType</key><string>APPL</string><key>NSHighResolutionCapable</key><true/></dict></plist>\n')
        return app
    folder = base or Path(os.environ.get('XDG_DATA_HOME') or HOME / '.local/share') / 'applications'
    folder.mkdir(parents=True, exist_ok=True)
    entry = folder / 'opennighthawk.desktop'
    program = re.sub(r'(["`$\\])', r'\\\1', str(install / 'f117a')).replace('%', '%%')
    entry.write_text('[Desktop Entry]\nType=Application\nName=OpenNighthawk\nComment=F-117A Nighthawk Stealth Fighter 2.0\n'
                     f'Exec="{program}"\nPath={install}\nCategories=Game;Simulation;\nTerminal=false\n', encoding='utf-8')
    return entry


def extra(what, step):
    """Run a step the finished game can do without: if it fails, say so and go on. Returns the step's result, or None."""
    try:
        return step()
    except Exception as e:
        say(f'{what}: this did not work, the rest is not affected ({e})')
        return None


def inside(path, folder):
    return path == folder or folder in path.parents


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--data', help='the folder of your GOG or Steam copy of F-117A (it is only read)')
    ap.add_argument('--install-dir', help='where OpenNighthawk goes (default: ~/Games/OpenNighthawk)')
    ap.add_argument('--mt32-roms', help='a folder with your MT-32 ROMs, for Roland music')
    ap.add_argument('--mac-source', help="your copy of the Mac release, for its sounds and graphics")
    ap.add_argument('--no-menu-entry', action='store_true', help='add nothing to the desktop menu')
    ap.add_argument('--accept-licences', action='store_true', help='agree to the licences without being asked')
    ap.add_argument('--work', help='the folder to build in (about 1.5 GB; default: ~/.cache/OpenNighthawk/setup-work); removed afterwards')
    ap.add_argument('--archives', help='a folder that already holds the downloads')
    ap.add_argument('--jobs', type=int, default=min(os.cpu_count() or 2, 12))
    a = ap.parse_args()
    print('OpenNighthawk setup for Linux and macOS. EXPERIMENTAL: read docs/linux-macos.md for what has been tested.\n')
    if os.geteuid() == 0 and not a.install_dir:
        raise Stop('Run setup as yourself, not as root: it needs no administrator rights.')
    check_tools()

    print('Setup downloads these from their publishers, checks each one and builds with them: SDL (zlib licence), Munt (LGPL-2.1)'
          + (' and librashader (MPL-2.0)' if MAC else ', the DirectX Shader Compiler (LLVM, MIT and Microsoft terms) and PDFium (Apache-2.0 and others)') + '.\nFull texts: docs/provenance.md and each download.')
    if not a.accept_licences:
        if not sys.stdin.isatty():
            raise Stop('Setup needs your agreement to these licences. Run it again with --accept-licences to agree without being asked.')
        if input('Type yes to agree and continue: ').strip().lower() != 'yes':
            raise Stop('Not agreed, so nothing was downloaded.')

    named = a.data
    candidates = game_candidates(named)
    if not candidates and not named and sys.stdin.isatty():
        named = input('Folder of your GOG or Steam copy of F-117A (it holds VGAME.EXE): ').strip().strip('\'"')
        candidates = game_candidates(named) if named else []
    say('Checking your game files')
    game = next((c for c in candidates if verified(c)), None)
    if not game:
        raise Stop('No verified copy of F-117A was found. Give its folder with --data. GOG\'s installer can be unpacked with the program innoextract.')
    say(f'Game files verified: {game}')

    install = Path(a.install_dir).expanduser().resolve() if a.install_dir else HOME / 'Games/OpenNighthawk'
    work = Path(a.work).expanduser().resolve() if a.work else Path(os.environ.get('XDG_CACHE_HOME') or HOME / '.cache') / 'OpenNighthawk/setup-work'
    library = install / 'library'
    for p, what in ((install, 'install folder'), (work, 'work folder')):
        if (inside(p, game) and not inside(game, library)) or inside(p, ROOT):
            raise Stop(f'Choose another {what}: it must not be inside the game\'s folder or this source folder.')
    if install.exists() and any(install.iterdir()) and not (install / MARKER).is_file():
        raise Stop(f'{install} already holds something else. Choose an empty or new folder with --install-dir.')
    if work.exists():
        if any(work.iterdir()) and not (work / '.opennighthawk-work').is_file():
            raise Stop(f'{work} is not a folder setup made. Choose another with --work.')
        shutil.rmtree(work)
    work.mkdir(parents=True)
    (work / '.opennighthawk-work').write_text('')
    free = shutil.disk_usage(work).free
    if free < 1_500_000_000:
        raise Stop(f'Setup needs about 1.5 GB free in {work} while it builds; {free / 1e9:.1f} GB is free. Another place: --work.')

    install.mkdir(parents=True, exist_ok=True)
    (install / MARKER).write_text('OpenNighthawk install made by setup\n')
    manual = import_manual(game, library)
    say(f'Manual copied: {manual}' if manual else 'No manual (Manual.pdf) in the game folder')
    if game != (library / 'dos').resolve():
        import_game(game, library)
        say('Game files copied to the library and checked')
    if a.mt32_roms:
        try:
            say(f'MT-32 ROMs copied to the library: {import_mt32(a.mt32_roms, library)} files')
        except (Stop, OSError) as e:
            say(f'MT-32 ROMs not copied: {e}')
    log_path = install / 'logs' / 'setup.log'
    log_path.parent.mkdir(exist_ok=True)
    with log_path.open('w', encoding='utf-8') as log:
        built = build(library / 'dos', work, log, a.archives, max(1, a.jobs))
    say(f'Installing to {install}')
    install_program(built, install)
    extra('RetroArch shaders' if MAC else "The manual's pages", lambda: optional_library(work, install, a.archives))
    if a.mac_source:
        got = extra('Mac files', lambda: import_mac(a.mac_source, library, work)) or set()
        say('Mac sounds ' + ('imported' if 'mac-sounds' in got else 'not found') + ', Mac graphics files ' + ('imported' if 'mac-graphics' in got else 'not found (they need release 2.1)'))
    write_settings(install, library)
    entry = None if a.no_menu_entry else extra('Menu entry', lambda: menu_entry(install))
    if entry:
        say(f'Menu entry: {entry}')
    shutil.rmtree(work, ignore_errors=True)
    say(f'Done. Start the game with {install / "f117a"}' + (' or from your menu' if entry else '') + '.')
    print(f'To remove OpenNighthawk, delete {install}' + (' and the menu entry' if entry else '') + '. Your pilots and recorded flights are kept elsewhere (docs/linux-macos.md).')
    return 0


if __name__ == '__main__':
    try:
        sys.exit(main())
    except Stop as e:
        print(f'\nSetup did not finish: {e}', file=sys.stderr)
        sys.exit(1)
    except KeyboardInterrupt:
        print('\nSetup was stopped.', file=sys.stderr)
        sys.exit(1)
