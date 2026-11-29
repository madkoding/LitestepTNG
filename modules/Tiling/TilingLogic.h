// Where tiled windows go: the rectangles of a layout, and the small decisions around them.
// Standard library only: tools\tests\tiling_logic_test.cpp builds it with g++ or zig.
#if !defined(TILINGLOGIC_H)
#define TILINGLOGIC_H

#include <string>
#include <vector>

namespace TilingLogic {
    struct Rect {
        int left, top, right, bottom;

        int Width() const { return right - left; }
        int Height() const { return bottom - top; }
        bool operator==(const Rect& o) const {
            return left == o.left && top == o.top && right == o.right && bottom == o.bottom;
        }
        bool operator!=(const Rect& o) const { return !(*this == o); }
    };

    enum class Layout {
        Dwindle,     // each new window takes half of what the last one had left (a spiral of halves)
        MasterStack, // one window on the left, the others stacked on the right
        Columns,     // side by side
        Grid,        // rows and columns as square as the count allows
        Monocle      // every window fills the area
    };

    // Case does not matter. False for an unknown name (out is left alone).
    bool ParseLayout(const std::wstring& name, Layout* out);
    const wchar_t* LayoutName(Layout layout);
    Layout NextLayout(Layout layout);

    // The rectangles of `count` windows in `area`, the first window first.
    //   outerGap: between the area's edges and the windows.
    //   innerGap: between two windows.
    //   ratio:    the share of the area the first window gets in Dwindle and MasterStack
    //             (clamped to 0.1 .. 0.9).
    // The rectangles never overlap (except in Monocle), stay inside the area, and together
    // with the gaps cover it exactly: divisions that do not come out even give the last
    // row or column the odd pixels. An area too small for the gaps gives windows of no
    // size rather than negative ones.
    std::vector<Rect> Arrange(Layout layout, int count, Rect area, int outerGap, int innerGap,
                              double ratio);

    // The index of the rectangle that holds x, y, or -1.
    int HitTest(const std::vector<Rect>& rects, int x, int y);

    // index moved by delta, wrapping around count. -1 when count is 0.
    int Neighbour(int index, int count, int delta);

    // A window's rectangle for a wanted visible rectangle. Windows 10 and 11 windows carry
    // an invisible border used for resizing: `window` is what GetWindowRect reports now and
    // `visible` what is seen of it (DWM's extended frame bounds); the result is `wanted`
    // grown by the same margins.
    Rect WithInvisibleBorder(Rect wanted, Rect window, Rect visible);

    // A new master share from an argument: "55" sets 55 %, "+5" / "-5" change it.
    // Clamped to 0.1 .. 0.9; an argument that is not a number returns `current`.
    double AdjustRatio(double current, const std::wstring& argument);
}

#endif // TILINGLOGIC_H
