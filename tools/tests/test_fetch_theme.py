"""tools\\fetch-theme.ps1 downloads what a theme's plan lists as missing.

Every case uses a scratch run folder and file: urls (with -AllowInsecure), so nothing goes
out to the network and the real run folder and fonts are not touched (fonts go to a scratch
folder through -FontDir). The "DLLs" are the smallest files the plan's PE reader accepts."""
import hashlib
import json
import os
import struct
import sys
import zipfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from test_install_theme import ScratchRunFolder  # noqa: E402


def pe(bits):
    """The start of a PE file of that width: what Get-DllArchitecture reads."""
    data = bytearray(256)
    data[0:2] = b'MZ'
    struct.pack_into('<I', data, 0x3C, 0x40)
    data[0x40:0x44] = b'PE\0\0'
    struct.pack_into('<H', data, 0x44, 0x8664 if bits == 64 else 0x14C)
    struct.pack_into('<H', data, 0x40 + 24, 0x20B if bits == 64 else 0x10B)
    return bytes(data)


TTF = b'\x00\x01\x00\x00' + b'\0' * 60


def sha(data):
    return hashlib.sha256(data).hexdigest()


class FetchTheme(ScratchRunFolder):
    def make_theme(self, modules=(), fonts=()):
        """A theme 'needy' in the run folder that loads `modules` and whose manifest lists
        them and `fonts` (dicts with name, url, sha256), and its plan."""
        folder = self.theme_path('needy')
        os.makedirs(folder)
        with open(os.path.join(folder, 'theme.rc'), 'w', encoding='utf-8') as f:
            f.write('LoadModule $LiteStepDir$Label.dll\n')
            for m in modules:
                f.write('LoadModule $LiteStepDir$%s.dll\n' % m['name'])
        manifest = {'name': 'needy', 'version': '1.0', 'author': 'test', 'mode': 'overlay',
                    'requires': {'modules': [{'name': 'Label', 'url': None, 'sha256': None}] + list(modules),
                                 'fonts': list(fonts)}}
        with open(os.path.join(folder, 'theme.json'), 'w', encoding='utf-8') as f:
            json.dump(manifest, f)

    def source(self, name, data):
        """A file in the source folder; returns (file url, sha256)."""
        path = os.path.join(self.src, name)
        with open(path, 'wb') as f:
            f.write(data)
        return 'file:///' + path.replace('\\', '/'), sha(data)

    def fetch(self, *args):
        return self.tool('fetch-theme.ps1', 'needy', '-AllowInsecure', *args)

    def status(self):
        return {i['name']: i['status'] for i in self.plan('needy')['items']}

    def in_run(self, name):
        return os.path.isfile(os.path.join(self.run_dir, name))

    def test_a_dll_with_the_right_checksum_is_installed(self):
        url, digest = self.source('Extra.dll', pe(64))
        self.make_theme([{'name': 'Extra', 'url': url, 'sha256': digest}])
        run = self.fetch()
        self.assert_ok(run)
        self.assertTrue(self.in_run('Extra.dll'))
        self.assertEqual(self.status(), {'Label': 'ok', 'Extra': 'ok'})
        self.assertIn('fetched', run.stdout)

    def test_a_wrong_checksum_is_refused(self):
        url, _ = self.source('Extra.dll', pe(64))
        self.make_theme([{'name': 'Extra', 'url': url, 'sha256': '0' * 64}])
        run = self.fetch()
        self.assert_refused(run)
        self.assertFalse(self.in_run('Extra.dll'))
        self.assertEqual(self.status()['Extra'], 'missing')
        self.assertIn('does not match', run.stdout)

    def test_no_checksum_is_refused(self):
        url, _ = self.source('Extra.dll', pe(64))
        self.make_theme([{'name': 'Extra', 'url': url, 'sha256': None}])
        run = self.fetch()
        self.assert_refused(run)
        self.assertFalse(self.in_run('Extra.dll'))

    def test_only_https_without_the_switch(self):
        url, digest = self.source('Extra.dll', pe(64))
        self.make_theme([{'name': 'Extra', 'url': url, 'sha256': digest}])
        run = self.tool('fetch-theme.ps1', 'needy')
        self.assert_refused(run)
        self.assertFalse(self.in_run('Extra.dll'))
        self.assertIn('not https', run.stdout)

    def test_a_32_bit_dll_is_refused(self):
        url, digest = self.source('Extra.dll', pe(32))
        self.make_theme([{'name': 'Extra', 'url': url, 'sha256': digest}])
        run = self.fetch()
        self.assert_refused(run)
        self.assertFalse(self.in_run('Extra.dll'))
        self.assertIn('32-bit', run.stdout)

    def test_something_that_is_not_a_dll_is_refused(self):
        url, digest = self.source('Extra.dll', b'just some text, long enough to read a header from' * 4)
        self.make_theme([{'name': 'Extra', 'url': url, 'sha256': digest}])
        run = self.fetch()
        self.assert_refused(run)
        self.assertFalse(self.in_run('Extra.dll'))

    def test_only_the_named_dll_leaves_a_zip(self):
        path = os.path.join(self.src, 'extra.zip')
        with zipfile.ZipFile(path, 'w') as z:
            z.writestr('readme.txt', 'hello')
            z.writestr('bin/Extra.dll', pe(64))
            z.writestr('../evil.dll', pe(64))
            z.writestr('Other.dll', pe(64))
        with open(path, 'rb') as f:
            data = f.read()
        self.make_theme([{'name': 'Extra', 'url': 'file:///' + path.replace('\\', '/'), 'sha256': sha(data)}])
        before = set(os.listdir(self.run_dir))
        run = self.fetch()
        self.assert_ok(run)
        # (plans\ is where the plan is written.)
        self.assertEqual(set(os.listdir(self.run_dir)) - before - {'plans'}, {'Extra.dll'})
        self.assertFalse(os.path.exists(os.path.join(self.tmp, 'evil.dll')))
        with open(os.path.join(self.run_dir, 'Extra.dll'), 'rb') as f:
            self.assertEqual(f.read(), pe(64))

    def test_a_zip_without_the_dll_is_refused(self):
        path = os.path.join(self.src, 'extra.zip')
        with zipfile.ZipFile(path, 'w') as z:
            z.writestr('Other.dll', pe(64))
        with open(path, 'rb') as f:
            data = f.read()
        self.make_theme([{'name': 'Extra', 'url': 'file:///' + path.replace('\\', '/'), 'sha256': sha(data)}])
        run = self.fetch()
        self.assert_refused(run)
        self.assertFalse(self.in_run('Other.dll'))

    def test_an_item_without_a_url_is_left_alone(self):
        self.make_theme([{'name': 'Extra', 'url': None, 'sha256': None}])
        run = self.fetch()
        self.assert_ok(run)
        self.assertEqual(self.status()['Extra'], 'missing')
        self.assertIn('no url', run.stdout)

    def test_nothing_missing(self):
        self.make_theme()
        run = self.fetch()
        self.assert_ok(run)
        self.assertIn('nothing is missing', run.stdout)

    def test_fonts_only_when_asked(self):
        url, digest = self.source('Test Font.ttf', TTF)
        font = {'name': 'LSTNG No Such Font', 'url': url, 'sha256': digest, 'note': ''}
        self.make_theme(fonts=[font])
        fonts = os.path.join(self.tmp, 'fonts')
        run = self.fetch('-FontDir', fonts)
        self.assert_ok(run)
        self.assertFalse(os.path.exists(os.path.join(fonts, 'Test Font.ttf')))
        self.assertIn('-Fonts', run.stdout)

        run = self.fetch('-Fonts', '-FontDir', fonts)
        self.assert_ok(run)
        with open(os.path.join(fonts, 'Test Font.ttf'), 'rb') as f:
            self.assertEqual(f.read(), TTF)

    def test_a_font_that_is_not_a_font_is_refused(self):
        url, digest = self.source('Test Font.ttf', b'not a font at all')
        self.make_theme(fonts=[{'name': 'LSTNG No Such Font', 'url': url, 'sha256': digest, 'note': ''}])
        fonts = os.path.join(self.tmp, 'fonts')
        run = self.fetch('-Fonts', '-FontDir', fonts)
        self.assert_refused(run)
        self.assertFalse(os.path.exists(os.path.join(fonts, 'Test Font.ttf')))

    def test_an_unknown_theme_stops(self):
        run = self.tool('fetch-theme.ps1', 'no-such-theme')
        self.assert_refused(run)


if __name__ == '__main__':
    import unittest
    unittest.main()
