#!/usr/bin/env python3
"""Package a committed source tree, refusing known game/build artifacts.

Developer tool only: end users extract the result without Git. Windows and its launchers get a .zip; for Linux and macOS (docs/linux-macos.md) the same
checked files go into a .tar.gz, in one folder. It is no .zip so that no launcher for Windows can take it for its own.
"""
import argparse
import gzip
import hashlib
import io
import json
import pathlib
import re
import stat
import subprocess
import tarfile
import tempfile
import zipfile

ROOT = pathlib.Path(__file__).resolve().parents[1]
GAME_NAMES = {
    'f117.com', 'setup.exe', 'mps_logo.exe', 'player.exe', 'dswap.exe',
    'start.exe', 'vgame.exe', 'end.exe', 'mgraphic.exe', 'misc.exe',
    'asound.117', 'isound.117', 'rsound.117', 'nsound.117',
    'asound.log', 'isound.log', 'rsound.log', 'roster.fil',
}
REQUIRED_SOURCE_FILES = {
    'README.md', 'LICENSE', 'CMakeLists.txt', 'setup.cmd', 'tools/verify_install.py', 'recompiler/recomp.py',
    'prepare.cmd', 'tools/setup.ps1', 'tools/setup-wizard.ps1', 'tools/setup-mac.ps1', 'tools/mac_sounds.py', 'tools/mac_graphics.py',
    'tools/uninstall.ps1', 'tools/uninstall.cmd', 'tools/setup-library.ps1', 'tools/library.ps1', 'tools/library.cmd',
    'tools/play.ps1', 'tools/launcher-starter.ps1', 'tools/source-version.txt',
    'setup.sh', 'tools/setup_unix.py',
}


def check_archive(path):
    with zipfile.ZipFile(path) as archive:
        names = archive.namelist()
        for entry in archive.infolist():
            if stat.S_ISLNK(entry.external_attr >> 16):
                raise ValueError(f'Symlink forbidden in source archive: {entry.filename}')
        for name in names:
            p = pathlib.PurePosixPath(name)
            lower = p.name.lower()
            if p.is_absolute() or '..' in p.parts:
                raise ValueError(f'Unsafe archive path: {name}')
            if (lower in GAME_NAMES or lower.startswith('gen_') and lower.endswith('.c')
                    or lower in {'recomp_gen.c', 'recomp_gen.h'} and 'src/recomp' not in str(p)
                    or p.suffix.lower() in {'.exe', '.dll', '.obj', '.lib', '.rom', '.ppm', '.dxil', '.pdf'}
                    or any(part.lower() in {'private', 'generated', 'build', 'sessions', 'save-start', 'library'} for part in p.parts)):
                raise ValueError(f'Forbidden game/build artifact: {name}')
        missing = REQUIRED_SOURCE_FILES - set(names)
        if missing:
            raise ValueError(f'Missing source files: {sorted(missing)}')
        if not re.fullmatch(rb'\d+ [0-9a-f]{40}\s*', archive.read('tools/source-version.txt')):
            raise ValueError('tools/source-version.txt holds no commit time and id (git archive with export-subst writes them)')
        require_launcher_manifest(archive)
        return len(names)


def require_launcher_manifest(archive):
    try:
        manifest = json.loads(archive.read('recomplauncher.json'))
    except KeyError:
        raise ValueError('Missing recomplauncher.json at the release archive root') from None
    except json.JSONDecodeError as error:
        raise ValueError(f'Invalid root recomplauncher.json: {error}') from error
    if not isinstance(manifest, dict) or type(manifest.get('format')) is not int or manifest['format'] != 1:
        raise ValueError('Root recomplauncher.json must be a format 1 object')
    return manifest


def write_tar(original, candidate, folder):
    """The archive's files as FOLDER/... in a .tar.gz that is the same at every run."""
    with candidate.open('wb') as raw, gzip.GzipFile(filename='', mode='wb', fileobj=raw, mtime=0) as packed, tarfile.open(fileobj=packed, mode='w') as release:
        for entry in original.infolist():
            if entry.is_dir():
                continue
            info = tarfile.TarInfo(f'{folder}/{entry.filename}')
            info.size = entry.file_size
            info.mode = 0o755 if entry.external_attr >> 16 & 0o111 else 0o644
            info.mtime = int(original.read('tools/source-version.txt').split()[0])
            release.addfile(info, io.BytesIO(original.read(entry)))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--ref', default='HEAD')
    parser.add_argument('--out', required=True, type=pathlib.Path)
    args = parser.parse_args()
    out = args.out.resolve()
    if out == ROOT or ROOT in out.parents:
        parser.error('Release output must be outside the repository')
    for parent in out.parents:
        if any((parent / name).is_file() for name in ('VGAME.EXE', 'F117.COM', 'F-117A/VGAME.EXE')):
            parser.error('Release output must be outside game installations')
    if not out.name.endswith(('.zip', '.tar.gz')):
        parser.error('The output is a .zip (Windows) or a .tar.gz (Linux and macOS)')
    if out.exists() or out.with_suffix(out.suffix + '.sha256').exists():
        parser.error('Choose an unused release output path')
    commit = subprocess.check_output(['git', 'rev-parse', '--verify', args.ref + '^{commit}'], cwd=ROOT, text=True).strip()
    out.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=out.parent) as scratch:
        source = pathlib.Path(scratch) / 'committed.zip'
        candidate = pathlib.Path(scratch) / 'source.zip'
        subprocess.run(['git', 'archive', '--format=zip', '--output=' + str(source), commit], cwd=ROOT, check=True)
        count = check_archive(source)
        with zipfile.ZipFile(source) as original:
            if out.name.endswith('.tar.gz'):
                write_tar(original, candidate, out.name[:-len('.tar.gz')])
            else:
                with zipfile.ZipFile(candidate, 'w') as release:
                    release.comment = original.comment
                    for entry in original.infolist():
                        release.writestr(entry, original.read(entry))
        digest = hashlib.sha256(candidate.read_bytes()).hexdigest()
        candidate.rename(out)
    out.with_suffix(out.suffix + '.sha256').write_text(f'{digest}  {out.name}\ncommit {commit}\n', encoding='utf-8')
    print(f'{count} source archive entries; commit {commit}; SHA-256 {digest}')
    print('Artifact checks do not replace provenance review. This command does not publish a release.')


if __name__ == '__main__':
    main()
