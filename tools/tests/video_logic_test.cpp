// Test of modules\Wallpaper\VideoLogic (std-only). Built and run by test_video_logic.py.
// Exit code = number of failed checks.
#include "VideoLogic.h"

#include <iostream>

using namespace VideoLogic;

static int gFailures = 0;

static void Check(bool ok, const char* what) {
    if (!ok) {
        ++gFailures;
        std::cout << "FAIL " << what << "\n";
    }
}

static bool Is(const Rect& r, int left, int top, int right, int bottom) {
    return r.left == left && r.top == top && r.right == right && r.bottom == bottom;
}

int main() {
    // The same shape: the video is the area.
    Check(Is(Cover(1920, 1080, 1920, 1080), 0, 0, 1920, 1080), "same size");
    Check(Is(Cover(1920, 1080, 640, 360), 0, 0, 1920, 1080), "same shape, smaller video");
    Check(Is(Cover(1920, 1080, 3840, 2160), 0, 0, 1920, 1080), "same shape, larger video");

    // A 16:9 video on a square: the height fits, the sides hang over equally.
    {
        Rect r = Cover(440, 440, 640, 360); // width = 440 * 640 / 360 = 782.2 -> 783
        Check(r.top == 0 && r.bottom == 440, "wide video: the height fits");
        Check(r.right - r.left == 783, "wide video: scaled width, rounded up");
        Check(r.left == -171 && r.right == 612, "wide video: centred");
        Check(r.left <= 0 && r.right >= 440, "wide video: covers the width");
    }

    // A 16:9 video on an ultrawide monitor: the width fits, top and bottom hang over.
    {
        Rect r = Cover(3440, 1440, 1920, 1080); // height = 3440 * 1080 / 1920 = 1935
        Check(r.left == 0 && r.right == 3440, "narrow video: the width fits");
        Check(r.bottom - r.top == 1935, "narrow video: scaled height");
        Check(r.top == -247 && r.bottom == 1688, "narrow video: centred");
    }

    // A portrait video on a landscape area.
    {
        Rect r = Cover(1000, 500, 500, 1000); // height = 2000
        Check(Is(r, 0, -750, 1000, 1250), "portrait video");
    }

    // Unknown sizes: the area itself.
    Check(Is(Cover(800, 600, 0, 0), 0, 0, 800, 600), "no video size yet");
    Check(Is(Cover(800, 600, -5, 10), 0, 0, 800, 600), "a nonsense video size");
    Check(Is(Cover(0, 0, 640, 360), 0, 0, 0, 0), "no area");
    Check(Is(Cover(-10, 50, 640, 360), 0, 0, 0, 50), "a nonsense area");

    // Always covering, for many shapes.
    {
        bool covers = true;
        for (int aw = 100; aw <= 4000; aw += 317) {
            for (int ah = 100; ah <= 2200; ah += 211) {
                for (int vw = 160; vw <= 4096; vw += 733) {
                    for (int vh = 90; vh <= 2160; vh += 517) {
                        Rect r = Cover(aw, ah, vw, vh);
                        covers = covers && r.left <= 0 && r.top <= 0 && r.right >= aw && r.bottom >= ah;
                        // One side is exact: the picture is not larger than it has to be.
                        covers = covers && (r.right - r.left == aw || r.bottom - r.top == ah);
                    }
                }
            }
        }
        Check(covers, "the area is always covered, with one side exact");
    }

    if (gFailures == 0) {
        std::cout << "ok\n";
    }
    return gFailures;
}
