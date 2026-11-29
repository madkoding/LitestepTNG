"""The colours taken from the wallpaper ($Wallpaper...$): lsapi/PaletteLogic.cpp, std-only,
built with g++ or `zig c++`."""
import os
import sys
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import cxx_logic  # noqa: E402


class PaletteLogic(unittest.TestCase):
    def test_logic(self):
        cxx_logic.build_and_run(
            self, 'palette_logic_test',
            ['lsapi/PaletteLogic.cpp', 'tools/tests/palette_logic_test.cpp'],
            ['lsapi'])


if __name__ == '__main__':
    unittest.main()
