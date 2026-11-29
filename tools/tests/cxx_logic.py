"""Shared by the tests that build a std-only C++ file of the shell with its test program and
run it. Uses g++, else `zig c++`; the test is skipped when neither is installed."""
import os
import shutil
import subprocess
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, '..', '..'))


def compiler():
    """The command that compiles C++14, or None."""
    if shutil.which('g++'):
        return ['g++']
    if shutil.which('zig'):
        return ['zig', 'c++']
    return None


def build_and_run(case, name, sources, include_dirs, args=()):
    """Builds `sources` (paths relative to the repo root) into a program called `name` and
    runs it; a compile error or a non-zero exit code fails `case` (a unittest.TestCase)."""
    cxx = compiler()
    if cxx is None:
        case.skipTest('neither g++ nor zig is installed')
    with tempfile.TemporaryDirectory() as tmp:
        exe = os.path.join(tmp, name + ('.exe' if os.name == 'nt' else ''))
        build = subprocess.run(
            cxx + ['-std=c++14', '-Wall']
            + ['-I' + os.path.join(ROOT, d) for d in include_dirs]
            + [os.path.join(ROOT, s) for s in sources] + ['-o', exe],
            capture_output=True, text=True)
        case.assertEqual(build.returncode, 0, 'compile failed (%s):\n%s%s'
                         % (' '.join(cxx), build.stdout, build.stderr))
        run = subprocess.run([exe] + list(args), capture_output=True, text=True)
        case.assertEqual(run.returncode, 0, '%s failed:\n%s%s'
                         % (name, run.stdout, run.stderr))
