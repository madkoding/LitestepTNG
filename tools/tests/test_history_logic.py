"""The notifications that have arrived, for [NotifyHistory(...)]: modules/Notify/HistoryLogic.cpp,
std-only, built with g++ or `zig c++`."""
import os
import sys
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import cxx_logic  # noqa: E402


class HistoryLogic(unittest.TestCase):
    def test_logic(self):
        cxx_logic.build_and_run(
            self, 'history_logic_test',
            ['modules/Notify/HistoryLogic.cpp', 'tools/tests/history_logic_test.cpp'],
            ['modules/Notify'])


if __name__ == '__main__':
    unittest.main()
