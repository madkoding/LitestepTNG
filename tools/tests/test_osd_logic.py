"""Builds tools\\tests\\osd_logic_test.cpp with modules\\OSD\\OsdLogic.cpp (std-only) and runs
it. Uses g++, else `zig c++`; skipped when neither is installed."""
import os
import shutil
import subprocess
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, '..', '..'))
OSD = os.path.join(ROOT, 'modules', 'OSD')
SOURCES = [os.path.join(OSD, 'OsdLogic.cpp'), os.path.join(HERE, 'osd_logic_test.cpp')]


def compiler():
    """The command that compiles C++14, or None."""
    if shutil.which('g++'):
        return ['g++']
    if shutil.which('zig'):
        return ['zig', 'c++']
    return None


class OsdLogic(unittest.TestCase):
    def test_osd_logic(self):
        cxx = compiler()
        if cxx is None:
            self.skipTest('neither g++ nor zig is installed')
        with tempfile.TemporaryDirectory() as tmp:
            exe = os.path.join(tmp, 'osd_logic_test.exe' if os.name == 'nt' else 'osd_logic_test')
            build = subprocess.run(cxx + ['-std=c++14', '-Wall', '-I' + OSD] + SOURCES + ['-o', exe],
                                   capture_output=True, text=True)
            self.assertEqual(build.returncode, 0, 'compile failed (%s):\n%s%s'
                             % (' '.join(cxx), build.stdout, build.stderr))
            run = subprocess.run([exe], capture_output=True, text=True)
            self.assertEqual(run.returncode, 0, 'OSD logic test failed (%s):\n%s%s'
                             % (' '.join(cxx), run.stdout, run.stderr))


if __name__ == '__main__':
    unittest.main()
