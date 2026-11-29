// Test of modules\Tiling\TilingLogic (std-only). Built and run by test_tiling_logic.py.
// Exit code = number of failed checks.
#include "TilingLogic.h"

#include <cmath>
#include <iostream>
#include <string>

using namespace TilingLogic;

static int gFailures = 0;

static void Check(bool ok, const std::string& what) {
    if (!ok) {
        ++gFailures;
        std::cout << "FAIL " << what << "\n";
    }
}

static bool Overlap(const Rect& a, const Rect& b) {
    return a.left < b.right && b.left < a.right && a.top < b.bottom && b.top < a.bottom;
}

static long long Area(const Rect& r) {
    return (long long)r.Width() * r.Height();
}

// What every layout but Monocle must hold: inside the area less the outer gap, no overlap,
// no window closer to another than the inner gap, nothing of negative size.
static void CheckTiles(const std::vector<Rect>& rects, Rect area, int outer, int inner,
                       const std::string& name) {
    const Rect in = { area.left + outer, area.top + outer, area.right - outer, area.bottom - outer };
    for (size_t i = 0; i < rects.size(); ++i) {
        const Rect& r = rects[i];
        Check(r.Width() >= 0 && r.Height() >= 0, name + ": no negative size");
        Check(r.left >= in.left && r.top >= in.top && r.right <= in.right && r.bottom <= in.bottom,
              name + ": inside the area");
        for (size_t j = i + 1; j < rects.size(); ++j) {
            Check(!Overlap(r, rects[j]), name + ": no overlap");
            // Grown by one pixel less than the gap, it still must not reach a neighbour.
            if (inner > 0) {
                const int g = inner - 1;
                Check(!Overlap(Rect{ r.left - g, r.top - g, r.right + g, r.bottom + g }, rects[j]),
                      name + ": the inner gap is kept");
            }
        }
    }
}

int main() {
    const Rect screen = { 0, 0, 1920, 1040 };

    // Names.
    {
        Layout l = Layout::Grid;
        Check(ParseLayout(L"dwindle", &l) && l == Layout::Dwindle, "parse dwindle");
        Check(ParseLayout(L"MasterStack", &l) && l == Layout::MasterStack, "parse MasterStack");
        Check(ParseLayout(L"MASTER", &l) && l == Layout::MasterStack, "parse master");
        Check(ParseLayout(L"Columns", &l) && l == Layout::Columns, "parse columns");
        Check(ParseLayout(L"grid", &l) && l == Layout::Grid, "parse grid");
        Check(ParseLayout(L"Monocle", &l) && l == Layout::Monocle, "parse monocle");
        l = Layout::Grid;
        Check(!ParseLayout(L"spiral", &l) && l == Layout::Grid, "unknown name leaves the layout");
        Layout walk = Layout::Dwindle;
        for (int i = 0; i < 5; ++i) walk = NextLayout(walk);
        Check(walk == Layout::Dwindle, "five steps come back to the first layout");
        Check(std::wstring(LayoutName(Layout::MasterStack)) == L"MasterStack", "name of a layout");
        Layout back;
        Check(ParseLayout(LayoutName(Layout::Columns), &back) && back == Layout::Columns, "a name parses back");
    }

    // Nothing and one.
    for (Layout layout : { Layout::Dwindle, Layout::MasterStack, Layout::Columns, Layout::Grid, Layout::Monocle }) {
        Check(Arrange(layout, 0, screen, 8, 8, 0.5).empty(), "no windows, no rectangles");
        std::vector<Rect> one = Arrange(layout, 1, screen, 10, 6, 0.6);
        Check(one.size() == 1 && one[0] == Rect{ 10, 10, 1910, 1030 }, "one window fills the area less the outer gap");
    }

    // Master and stack.
    {
        std::vector<Rect> r = Arrange(Layout::MasterStack, 3, screen, 0, 0, 0.5);
        Check(r.size() == 3 && r[0] == Rect{ 0, 0, 960, 1040 }, "master is the left half");
        Check(r[1] == Rect{ 960, 0, 1920, 520 } && r[2] == Rect{ 960, 520, 1920, 1040 }, "two stacked on the right");
        r = Arrange(Layout::MasterStack, 2, screen, 10, 10, 0.6);
        // usable width 1900 - 10 = 1890; master 1134
        Check(r[0] == Rect{ 10, 10, 1144, 1030 } && r[1] == Rect{ 1154, 10, 1910, 1030 }, "gaps and ratio");
    }

    // Dwindle: halves of what is left, splitting the longer side.
    {
        std::vector<Rect> r = Arrange(Layout::Dwindle, 4, screen, 0, 0, 0.5);
        Check(r.size() == 4 && r[0] == Rect{ 0, 0, 960, 1040 }, "first: left half");
        Check(r[1] == Rect{ 960, 0, 1920, 520 }, "second: top of the right half (it is taller than wide)");
        Check(r[2] == Rect{ 960, 520, 1440, 1040 } && r[3] == Rect{ 1440, 520, 1920, 1040 }, "third and fourth share the rest");
        long long total = 0;
        for (const Rect& x : r) total += Area(x);
        Check(total == Area(screen), "without gaps the windows cover the area");
    }

    // Columns and grid.
    {
        std::vector<Rect> r = Arrange(Layout::Columns, 3, Rect{ 0, 0, 1000, 500 }, 0, 0, 0.5);
        Check(r[0].Width() == 333 && r[1].Width() == 333 && r[2].Width() == 334 && r[2].right == 1000,
              "the last column takes the odd pixel");
        r = Arrange(Layout::Grid, 4, screen, 0, 0, 0.5);
        Check(r.size() == 4 && r[0] == Rect{ 0, 0, 960, 520 } && r[3] == Rect{ 960, 520, 1920, 1040 }, "2 x 2");
        r = Arrange(Layout::Grid, 5, screen, 0, 0, 0.5);
        Check(r.size() == 5 && r[0].Width() == 640 && r[3].Width() == 960 && r[4].right == 1920,
              "five: three above, two below sharing the width");
        r = Arrange(Layout::Grid, 2, screen, 0, 0, 0.5);
        Check(r[0] == Rect{ 0, 0, 960, 1040 }, "two in a grid are side by side");
    }

    // Monocle.
    {
        std::vector<Rect> r = Arrange(Layout::Monocle, 3, screen, 12, 30, 0.5);
        Check(r.size() == 3 && r[0] == r[1] && r[1] == r[2] && r[0] == Rect{ 12, 12, 1908, 1028 }, "all fill the area");
    }

    // The general rules, over many counts, gaps and odd sizes.
    for (Layout layout : { Layout::Dwindle, Layout::MasterStack, Layout::Columns, Layout::Grid }) {
        for (int count = 2; count <= 9; ++count) {
            for (int gap : { 0, 7 }) {
                const Rect odd = { -1917, 33, 6, 1111 }; // a monitor to the left, odd sizes
                std::vector<Rect> r = Arrange(layout, count, odd, gap, gap, 0.37);
                const std::string name = std::string("layout ") + std::to_string(int(layout)) + " x" +
                    std::to_string(count) + " gap " + std::to_string(gap);
                Check(int(r.size()) == count, name + ": one rectangle per window");
                CheckTiles(r, odd, gap, gap, name);
                if (gap == 0) {
                    long long total = 0;
                    for (const Rect& x : r) total += Area(x);
                    Check(total == Area(odd), name + ": covers the area");
                }
            }
        }
    }

    // An area too small for its gaps.
    {
        std::vector<Rect> r = Arrange(Layout::Columns, 4, Rect{ 0, 0, 20, 20 }, 30, 30, 0.5);
        bool sane = r.size() == 4;
        for (const Rect& x : r) sane = sane && x.Width() >= 0 && x.Height() >= 0;
        Check(sane, "no negative sizes in an area smaller than the gaps");
    }

    // The ratio is clamped.
    {
        std::vector<Rect> r = Arrange(Layout::MasterStack, 2, Rect{ 0, 0, 1000, 500 }, 0, 0, 5.0);
        Check(r[0].Width() == 900, "ratio clamped to 0.9");
        r = Arrange(Layout::MasterStack, 2, Rect{ 0, 0, 1000, 500 }, 0, 0, -1.0);
        Check(r[0].Width() == 100, "ratio clamped to 0.1");
    }

    // Hit test and neighbours.
    {
        std::vector<Rect> r = Arrange(Layout::Columns, 2, Rect{ 0, 0, 1000, 500 }, 0, 0, 0.5);
        Check(HitTest(r, 10, 10) == 0 && HitTest(r, 499, 10) == 0 && HitTest(r, 500, 10) == 1, "hit test");
        Check(HitTest(r, 1000, 10) == -1 && HitTest(r, -1, 10) == -1, "outside every rectangle");
        Check(Neighbour(0, 3, 1) == 1 && Neighbour(2, 3, 1) == 0 && Neighbour(0, 3, -1) == 2, "neighbours wrap");
        Check(Neighbour(1, 3, -4) == 0 && Neighbour(0, 0, 1) == -1 && Neighbour(0, 1, 1) == 0, "neighbour edge cases");
    }

    // Invisible borders: a window whose visible part is 7 px inside it left, right and below.
    {
        const Rect window = { 93, 100, 907, 607 }, visible = { 100, 100, 900, 600 };
        Rect r = WithInvisibleBorder(Rect{ 0, 0, 960, 1040 }, window, visible);
        Check(r == Rect{ -7, 0, 967, 1047 }, "grown by the invisible border");
        Rect same = WithInvisibleBorder(Rect{ 5, 5, 50, 50 }, visible, visible);
        Check(same == Rect{ 5, 5, 50, 50 }, "no border, no change");
    }

    // Ratio arguments.
    {
        Check(std::fabs(AdjustRatio(0.5, L"60") - 0.6) < 1e-9, "set");
        Check(std::fabs(AdjustRatio(0.5, L"+5") - 0.55) < 1e-9, "more");
        Check(std::fabs(AdjustRatio(0.5, L" -10") - 0.4) < 1e-9, "less, with a space");
        Check(std::fabs(AdjustRatio(0.5, L"+90") - 0.9) < 1e-9, "clamped above");
        Check(std::fabs(AdjustRatio(0.5, L"3") - 0.1) < 1e-9, "clamped below");
        Check(std::fabs(AdjustRatio(0.5, L"wide") - 0.5) < 1e-9, "not a number");
        Check(std::fabs(AdjustRatio(0.5, L"") - 0.5) < 1e-9, "nothing");
    }

    if (gFailures == 0) {
        std::cout << "ok\n";
    }
    return gFailures;
}
