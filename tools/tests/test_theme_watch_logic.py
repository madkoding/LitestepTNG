"""The rule that decides which file changes reload the shell (LSThemeWatch):
litestep/ThemeWatchLogic.cpp, std-only, built with g++ or `zig c++`."""
import os
import sys
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import cxx_logic  # noqa: E402


class ThemeWatchLogic(unittest.TestCase):
    def test_logic(self):
        cxx_logic.build_and_run(
            self, 'theme_watch_logic_test',
            ['litestep/ThemeWatchLogic.cpp', 'tools/tests/theme_watch_logic_test.cpp'],
            ['litestep'])


if __name__ == '__main__':
    unittest.main()
