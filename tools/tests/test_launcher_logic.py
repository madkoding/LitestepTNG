"""Builds tools\\tests\\launcher_logic_test.cpp with modules\\Launcher\\LauncherLogic.cpp (std-only) and runs
it. Uses g++, else `zig c++`; skipped when neither is installed."""
import os
import shutil
import subprocess
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, '..', '..'))
LAUNCHER = os.path.join(ROOT, 'modules', 'Launcher')
SOURCES = [os.path.join(LAUNCHER, 'LauncherLogic.cpp'), os.path.join(HERE, 'launcher_logic_test.cpp')]


def compiler():
    """The command that compiles C++14, or None."""
    if shutil.which('g++'):
        return ['g++']
    if shutil.which('zig'):
        return ['zig', 'c++']
    return None


class LauncherLogic(unittest.TestCase):
    def test_launcher_logic(self):
        cxx = compiler()
        if cxx is None:
            self.skipTest('neither g++ nor zig is installed')
        with tempfile.TemporaryDirectory() as tmp:
            exe = os.path.join(tmp, 'launcher_logic_test.exe' if os.name == 'nt' else 'launcher_logic_test')
            build = subprocess.run(cxx + ['-std=c++14', '-Wall', '-I' + LAUNCHER] + SOURCES + ['-o', exe],
                                   capture_output=True, text=True)
            self.assertEqual(build.returncode, 0, 'compile failed (%s):\n%s%s'
                             % (' '.join(cxx), build.stdout, build.stderr))
            run = subprocess.run([exe], capture_output=True, text=True)
            self.assertEqual(run.returncode, 0, 'launcher logic test failed (%s):\n%s%s'
                             % (' '.join(cxx), run.stdout, run.stderr))


if __name__ == '__main__':
    unittest.main()
