"""tools/setup_unix.py: the parts that need no game, no network and no compiler (made-up files only)."""
import hashlib
import importlib.util
import io
import re
import shutil
import subprocess
import sys
import tarfile
import tempfile
import unittest
import zipfile
from pathlib import Path
from unittest import mock

ROOT = Path(__file__).resolve().parent.parent
spec = importlib.util.spec_from_file_location('setup_unix', ROOT / 'tools/setup_unix.py')
S = importlib.util.module_from_spec(spec)
spec.loader.exec_module(S)


class SetupUnix(unittest.TestCase):
    def setUp(self):
        t = tempfile.TemporaryDirectory()
        self.addCleanup(t.cleanup)
        self.dir = Path(t.name).resolve()

    def game(self):
        g = self.dir / 'Copy' / 'F-117A'
        g.mkdir(parents=True)
        for n in ('vgame.exe', 'Start.EXE', 'flight.pic', 'goglog.ini', 'unins000.exe', 'Manual.pdf'):
            (g / n).write_bytes(b'%PDF-1.4' if n.endswith('pdf') else n.encode())
        return g

    def test_game_found_and_copied(self):
        g = self.game()
        self.assertEqual(S.game_candidates(str(g.parent)), [g])
        lib = self.dir / 'library'
        S.import_game(g, lib, check=lambda d: True)
        self.assertEqual(sorted(p.name for p in (lib / 'dos').iterdir()), ['FLIGHT.PIC', 'START.EXE', 'VGAME.EXE'])
        self.assertTrue(S.import_manual(g, lib))
        self.assertTrue((lib / 'manual/Manual.pdf').is_file())

    def test_a_bad_copy_leaves_the_old_one(self):
        g, lib = self.game(), self.dir / 'library'
        S.import_game(g, lib, check=lambda d: True)
        (g / 'NEW.PIC').write_bytes(b'x')
        with self.assertRaises(S.Stop):
            S.import_game(g, lib, check=lambda d: False)
        self.assertFalse((lib / 'dos/NEW.PIC').exists())
        self.assertTrue((lib / 'dos/VGAME.EXE').exists())
        self.assertEqual([p.name for p in lib.iterdir()], ['dos'])

    def test_unknown_roms_are_refused(self):
        roms = self.dir / 'roms'
        roms.mkdir()
        (roms / 'a.rom').write_bytes(b'not a rom')
        with self.assertRaises(S.Stop):
            S.import_mt32(roms, self.dir / 'library')

    def test_settings(self):
        text = '; data = C:\\x\n;data = C:\\GOG\nfix = D4\nmt32-roms = a\nmt32-roms = b\n'
        out = S.set_options(text, {'data': 'library/dos', 'mt32-roms': 'library/mt32-roms', 'mac-sounds': 'library/mac-sounds'})
        self.assertEqual(out, 'data = library/dos\n;data = C:\\GOG\nfix = D4\nmt32-roms = library/mt32-roms\nmac-sounds = library/mac-sounds\n')
        install = self.dir / 'install'
        (install / 'library/dos').mkdir(parents=True)
        S.write_settings(install, install / 'library')
        active = [l for l in (install / 'f117a.ini').read_text(encoding='utf-8').splitlines() if l and l[0] not in ';#[']
        self.assertIn('data = library/dos', active)
        self.assertFalse([l for l in active if l.startswith('mt32-roms')])
        self.assertEqual(S.set_options((install / 'f117a.ini').read_text(encoding='utf-8'), {}), (install / 'f117a.ini').read_text(encoding='utf-8'))

    def test_downloads_are_checked(self):
        archives, work = self.dir / 'archives', self.dir / 'work'
        archives.mkdir()
        work.mkdir()
        b = io.BytesIO()
        with zipfile.ZipFile(b, 'w') as z:
            z.writestr('Thing-1/CMakeLists.txt', 'x')
        (archives / 'thing.zip').write_bytes(b.getvalue())
        good = hashlib.sha256(b.getvalue()).hexdigest()
        self.assertTrue((S.fetch(('thing.zip', '', good, 'Thing-1'), work, archives) / 'CMakeLists.txt').is_file())
        with self.assertRaises(S.Stop):
            S.fetch(('thing.zip', '', '0' * 64, 'Thing-1'), work, archives)

    def test_the_sources_are_the_builds_own(self):
        cmake, ps = (ROOT / 'CMakeLists.txt').read_text(encoding='utf-8'), (ROOT / 'tools/setup-sources.ps1').read_text(encoding='utf-8')
        for item in (S.SDL, S.MUNT):
            self.assertIn(item[1], ps)
            self.assertIn(item[2], ps)
        self.assertIn(S.MUNT[1].rsplit('/', 1)[1], cmake)
        self.assertIn(S.DXC[2], (ROOT / '.github/workflows/linux.yml').read_text(encoding='utf-8'))
        library = (ROOT / 'tools/setup-library.ps1').read_text(encoding='utf-8')
        for h in S.MT32_CONTROL | S.MT32_PCM:
            self.assertIn(h, library)

    def test_the_optional_libraries(self):
        """PDFium (a tar with its licences) on Linux, librashader (a zip without a folder) on a Mac: beside the game, whatever the processor."""
        archives, install = self.dir / 'archives', self.dir / 'game'
        archives.mkdir()
        install.mkdir()
        (install / 'libpdfium.so').write_bytes(b'old')
        tar, z = io.BytesIO(), io.BytesIO()
        with tarfile.open(fileobj=tar, mode='w:gz') as t:
            for name in ('LICENSE', 'licenses/zlib.txt', 'lib/libpdfium.so'):
                info = tarfile.TarInfo(name)
                info.size = len(name)
                t.addfile(info, io.BytesIO(name.encode()))
        with zipfile.ZipFile(z, 'w') as f:
            f.writestr('librashader.dylib', 'd')
        for mac, machine, name, data, file in ((False, 'x86_64', 'p.tgz', tar, 'libpdfium.so'), (True, 'arm64', 'l.zip', z, 'librashader.dylib')):
            (archives / name).write_bytes(data.getvalue())
            work = self.dir / ('mac' if mac else 'linux')
            (work / 'sources').mkdir(parents=True)
            item = {machine: (name, '', hashlib.sha256(data.getvalue()).hexdigest(), 'inside')}
            with mock.patch.object(S, 'MAC', mac), mock.patch.object(S, 'LIBRASHADER' if mac else 'PDFIUM', item), mock.patch.object(S.platform, 'machine', lambda: machine):
                self.assertEqual(S.optional_library(work, install, archives), install / file)
        self.assertEqual((install / 'libpdfium.so').read_bytes(), b'lib/libpdfium.so')
        self.assertTrue((install / 'licences/pdfium/LICENSE').is_file() and (install / 'licences/pdfium/zlib.txt').is_file())
        with mock.patch.object(S, 'MAC', False), mock.patch.object(S.platform, 'machine', lambda: 'riscv64'):
            self.assertIsNone(S.optional_library(self.dir, install, archives))

    def test_menu_entries(self):
        install = self.dir / 'My Games' / '100% "Night"'
        with mock.patch.object(S, 'MAC', False):
            text = S.menu_entry(install, self.dir / 'applications').read_text(encoding='utf-8')
        self.assertIn('100%% \\"Night\\"', text)
        self.assertIn('Type=Application', text)
        with mock.patch.object(S, 'MAC', True):
            app = S.menu_entry(self.dir / "it's", self.dir / 'Applications')
        self.assertIn("'\\''s", (app / 'Contents/MacOS/OpenNighthawk').read_text())
        import plistlib
        self.assertEqual(plistlib.loads((app / 'Contents/Info.plist').read_bytes())['CFBundleExecutable'], 'OpenNighthawk')

    def test_an_extra_step_may_fail(self):
        blocked = self.dir / 'blocked'
        blocked.write_text('a file where a folder is needed')
        self.assertIsNone(S.extra('Menu entry', lambda: S.menu_entry(self.dir / 'games', blocked / 'applications')))
        self.assertEqual(S.extra('Menu entry', lambda: 5), 5)

    def test_no_agreement_no_download(self):
        with mock.patch.object(S, 'check_tools'), mock.patch.object(S, 'fetch') as fetch, mock.patch.object(S.os, 'geteuid', lambda: 1000, create=True), \
                mock.patch.object(sys, 'argv', ['setup']), mock.patch.object(sys, 'stdin', io.StringIO('')):
            with self.assertRaises(S.Stop):
                S.main()
            fetch.assert_not_called()

    @unittest.skipUnless(shutil.which('cmake'), 'needs CMake')
    def test_the_checked_sdl_wins_over_the_systems(self):
        """Issue #12: the project's own lines that choose SDL, run as a script with a made-up system package."""
        lines = (ROOT / 'CMakeLists.txt').read_text(encoding='utf-8')
        self.assertEqual(lines.count('find_package(SDL3'), 1)
        choice = re.search(r'(?:  if\(NOT FETCHCONTENT_SOURCE_DIR_SDL3\)\n  )?  find_package\(SDL3.*?FetchContent_MakeAvailable\(SDL3\)\n  endif\(\)\n', lines, re.S)[0]
        (self.dir / 'SDL3Config.cmake').write_text('set(from system)\n')
        script = self.dir / 'choice.cmake'
        script.write_text('cmake_minimum_required(VERSION 3.24)\nmacro(FetchContent_Declare)\nendmacro()\nmacro(FetchContent_MakeAvailable)\n  set(from source)\nendmacro()\n'
                          + choice.replace('include(FetchContent)', '') + 'message("SDL from ${from}")\n')
        for options, expected in (([], 'system'), (['-DFETCHCONTENT_SOURCE_DIR_SDL3=' + self.dir.as_posix()], 'source')):
            r = subprocess.run(['cmake', '-DSDL3_DIR=' + self.dir.as_posix()] + options + ['-P', str(script)], capture_output=True, text=True)
            self.assertEqual(r.returncode, 0, r.stderr)
            self.assertIn('SDL from ' + expected, r.stderr)


if __name__ == '__main__':
    unittest.main()
