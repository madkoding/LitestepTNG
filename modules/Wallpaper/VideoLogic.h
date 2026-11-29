// Where a video goes so that it covers an area (a video wallpaper).
// Standard library only: tools\tests\video_logic_test.cpp builds it with g++ or zig.
#if !defined(VIDEOLOGIC_H)
#define VIDEOLOGIC_H

namespace VideoLogic {
    struct Rect {
        int left, top, right, bottom;
    };

    // The rectangle, relative to the area's top left corner, of a video of videoWidth x
    // videoHeight scaled to cover an area of areaWidth x areaHeight: its shape is kept, it
    // is centred, and what does not fit hangs outside the area equally on both sides
    // (as Windows' "Fill" does with a picture). An unknown video size (0) or an empty area
    // gives the area itself.
    Rect Cover(int areaWidth, int areaHeight, int videoWidth, int videoHeight);
}

#endif // VIDEOLOGIC_H
