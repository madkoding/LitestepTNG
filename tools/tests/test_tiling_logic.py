"""Where tiled windows go: modules/Tiling/TilingLogic.cpp, std-only, built with g++ or
`zig c++`."""
import os
import sys
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import cxx_logic  # noqa: E402


class TilingLogic(unittest.TestCase):
    def test_logic(self):
        cxx_logic.build_and_run(
            self, 'tiling_logic_test',
            ['modules/Tiling/TilingLogic.cpp', 'tools/tests/tiling_logic_test.cpp'],
            ['modules/Tiling'])


if __name__ == '__main__':
    unittest.main()
