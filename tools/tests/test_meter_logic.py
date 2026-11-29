"""The arithmetic of a label's meter (<Prefix>Meter): modules/Label/MeterLogic.cpp, std-only,
built with g++ or `zig c++`."""
import os
import sys
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import cxx_logic  # noqa: E402


class MeterLogic(unittest.TestCase):
    def test_logic(self):
        cxx_logic.build_and_run(
            self, 'meter_logic_test',
            ['modules/Label/MeterLogic.cpp', 'tools/tests/meter_logic_test.cpp'],
            ['modules/Label'])


if __name__ == '__main__':
    unittest.main()
