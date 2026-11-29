"""Where a video goes so that it covers an area: modules/Wallpaper/VideoLogic.cpp, std-only,
built with g++ or `zig c++`."""
import os
import sys
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import cxx_logic  # noqa: E402


class VideoLogic(unittest.TestCase):
    def test_logic(self):
        cxx_logic.build_and_run(
            self, 'video_logic_test',
            ['modules/Wallpaper/VideoLogic.cpp', 'tools/tests/video_logic_test.cpp'],
            ['modules/Wallpaper'])


if __name__ == '__main__':
    unittest.main()
