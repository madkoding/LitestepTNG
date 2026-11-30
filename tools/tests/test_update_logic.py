"""The update checker's rules (nUpdate): modules/Update/UpdateLogic.cpp, std-only, built with
g++ or `zig c++`."""
import os
import sys
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import cxx_logic  # noqa: E402


class UpdateLogic(unittest.TestCase):
    def test_logic(self):
        cxx_logic.build_and_run(
            self, 'update_logic_test',
            ['modules/Update/UpdateLogic.cpp', 'tools/tests/update_logic_test.cpp'],
            ['modules/Update'])


if __name__ == '__main__':
    unittest.main()
