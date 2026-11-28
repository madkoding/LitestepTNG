"""Builds tools\\tests\\scale_logic_test.cpp with modules\\ModuleKit\\ScaleLogic.cpp (std-only) and runs
it. Uses g++, else `zig c++`; skipped when neither is installed."""
import os
import shutil
import subprocess
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, '..', '..'))
KIT = os.path.join(ROOT, 'modules', 'ModuleKit')
SOURCES = [os.path.join(KIT, 'ScaleLogic.cpp'), os.path.join(HERE, 'scale_logic_test.cpp')]


def compiler():
    """The command that compiles C++14, or None."""
    if shutil.which('g++'):
        return ['g++']
    if shutil.which('zig'):
        return ['zig', 'c++']
    return None


class ScaleLogic(unittest.TestCase):
    def test_scale_logic(self):
        cxx = compiler()
        if cxx is None:
            self.skipTest('neither g++ nor zig is installed')
        with tempfile.TemporaryDirectory() as tmp:
            exe = os.path.join(tmp, 'scale_logic_test.exe' if os.name == 'nt' else 'scale_logic_test')
            build = subprocess.run(cxx + ['-std=c++14', '-Wall', '-I' + KIT] + SOURCES + ['-o', exe],
                                   capture_output=True, text=True)
            self.assertEqual(build.returncode, 0, 'compile failed (%s):\n%s%s'
                             % (' '.join(cxx), build.stdout, build.stderr))
            run = subprocess.run([exe], capture_output=True, text=True)
            self.assertEqual(run.returncode, 0, 'scale logic test failed (%s):\n%s%s'
                             % (' '.join(cxx), run.stdout, run.stderr))


if __name__ == '__main__':
    unittest.main()
