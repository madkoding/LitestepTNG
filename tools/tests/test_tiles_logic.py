"""The grid of shortcuts in a label (<Prefix>Tiles): modules/Label/TilesLogic.cpp, std-only,
built with g++ or `zig c++`."""
import os
import sys
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import cxx_logic  # noqa: E402


class TilesLogic(unittest.TestCase):
    def test_logic(self):
        cxx_logic.build_and_run(
            self, 'tiles_logic_test',
            ['modules/Label/TilesLogic.cpp', 'tools/tests/tiles_logic_test.cpp'],
            ['modules/Label'])


if __name__ == '__main__':
    unittest.main()
