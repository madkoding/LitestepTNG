"""Builds tools/tests/thread_stop_test.cpp with modules/Utilities/ThreadStop.h and runs it.
Windows only (the header waits on a thread handle). Uses g++, else `zig c++`; skipped when
neither is installed."""
import os
import shutil
import subprocess
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
# The test includes the header by path: modules/Utilities as an include folder would put its
# Math.h in front of <math.h> on a file system that ignores case.


def compiler():
    """The command that compiles C++17, or None."""
    if shutil.which('g++'):
        return ['g++']
    if shutil.which('zig'):
        return ['zig', 'c++']
    return None


class ThreadStop(unittest.TestCase):
    @unittest.skipUnless(os.name == 'nt', 'Windows only')
    def test_join_or_abandon(self):
        cxx = compiler()
        if cxx is None:
            self.skipTest('neither g++ nor zig is installed')
        with tempfile.TemporaryDirectory() as tmp:
            exe = os.path.join(tmp, 'thread_stop_test.exe')
            build = subprocess.run(cxx + ['-std=c++17', os.path.join(HERE, 'thread_stop_test.cpp'), '-o', exe],
                                   capture_output=True, text=True)
            self.assertEqual(build.returncode, 0, 'compile failed (%s):\n%s%s'
                             % (' '.join(cxx), build.stdout, build.stderr))
            run = subprocess.run([exe], capture_output=True, text=True)
            self.assertEqual(run.returncode, 0, 'thread stop test failed (%s):\n%s%s'
                             % (' '.join(cxx), run.stdout, run.stderr))


if __name__ == '__main__':
    unittest.main()
