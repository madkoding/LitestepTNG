// Test of modules\Label\MeterLogic (std-only). Built and run by test_meter_logic.py.
// Exit code = number of failed checks.
#include "MeterLogic.h"

#include <cmath>
#include <iostream>

using namespace MeterLogic;

static int gFailures = 0;

static void Check(bool ok, const char* what) {
    if (!ok) {
        ++gFailures;
        std::cout << "FAIL " << what << "\n";
    }
}

static bool Near(double a, double b) {
    return std::fabs(a - b) < 1e-4;
}

static bool Parses(const wchar_t* text, double expected) {
    double v = -999.0;
    return ParseNumber(text, &v) && Near(v, expected);
}

int main() {
    // Numbers in texts.
    Check(Parses(L"13", 13), "plain number");
    Check(Parses(L"CPU 13%", 13), "number in a text");
    Check(Parses(L"7,5 GB", 7.5), "decimal comma");
    Check(Parses(L"7.25", 7.25), "decimal point");
    Check(Parses(L"-3.5", -3.5), "negative");
    Check(Parses(L"T -4 C", -4), "negative after a space");
    Check(Parses(L"core-2 81", 2), "a dash inside a word is not a minus");
    Check(Parses(L"100%", 100), "percent sign");
    Check(Parses(L"3. next", 3), "a point that ends a sentence");
    Check(Parses(L"1,234", 1.234), "one decimal mark only");
    {
        double v = 5.0;
        Check(!ParseNumber(L"", &v), "empty text");
        Check(!ParseNumber(L"--", &v), "no digit");
        Check(!ParseNumber(L"n/a", &v), "words only");
        Check(v == 5.0, "a failed parse leaves the value alone");
    }

    // Fractions.
    Check(Near(Fraction(50, 0, 100), 0.5), "half");
    Check(Near(Fraction(150, 0, 100), 1.0), "clamped above");
    Check(Near(Fraction(-5, 0, 100), 0.0), "clamped below");
    Check(Near(Fraction(30, 20, 40), 0.5), "a range that does not start at 0");
    Check(Near(Fraction(5, 10, 10), 0.0), "empty range");
    Check(Near(Fraction(5, 10, 0), 0.0), "inverted range");

    // History.
    {
        History h(3);
        Check(Near(h.Latest(), 0.0), "latest of nothing");
        h.Push(0.1); h.Push(0.2); h.Push(0.3);
        Check(h.Samples().size() == 3 && Near(h.Latest(), 0.3), "three samples");
        h.Push(0.4);
        Check(h.Samples().size() == 3 && Near(h.Samples()[0], 0.2) && Near(h.Latest(), 0.4),
              "the oldest sample leaves");
        h.Push(7.0);
        Check(Near(h.Latest(), 1.0), "samples are clamped");
        Check(History(0).Capacity() == 2 && History(1).Capacity() == 2, "at least two samples");
    }

    // Graph points.
    {
        History h(5); // step = 100 / 4 = 25
        Check(GraphPoints(h, 100, 40).empty(), "no samples, no points");
        h.Push(0.5);
        std::vector<Point> p = GraphPoints(h, 100, 40);
        Check(p.size() == 2 && Near(p[0].x, 75) && Near(p[1].x, 100) && Near(p[0].y, 20) &&
              Near(p[1].y, 20), "one sample: a short flat line at the right");
        h.Push(1.0);
        p = GraphPoints(h, 100, 40);
        Check(p.size() == 2 && Near(p[0].x, 75) && Near(p[0].y, 20) && Near(p[1].x, 100) &&
              Near(p[1].y, 0), "two samples: newest on the right edge, 1 at the top");
        h.Push(0.0); h.Push(0.0); h.Push(0.0); h.Push(0.25);
        p = GraphPoints(h, 100, 40);
        Check(p.size() == 5 && Near(p[0].x, 0) && Near(p[4].x, 100), "full history spans the box");
        Check(Near(p[4].y, 30) && Near(p[3].y, 40), "0 at the bottom");
        Check(GraphPoints(h, 0, 40).empty() && GraphPoints(h, 100, 0).empty(), "no box, no points");
    }

    // Ring.
    {
        Point top = ArcEnd(50, 50, 10, 0.0);
        Check(Near(top.x, 50) && Near(top.y, 40), "the arc starts at the top");
        Point right = ArcEnd(50, 50, 10, 0.25);
        Check(Near(right.x, 60) && Near(right.y, 50), "a quarter is 3 o'clock");
        Point bottom = ArcEnd(50, 50, 10, 0.5);
        Check(Near(bottom.x, 50) && Near(bottom.y, 60), "half is 6 o'clock");
        Point left = ArcEnd(50, 50, 10, 0.75);
        Check(Near(left.x, 40) && Near(left.y, 50), "three quarters is 9 o'clock");
    }

    // Bars.
    {
        const Box box = { 10, 20, 110, 40 };
        Box r = BarFill(box, 0.25, Direction::Right);
        Check(Near(r.left, 10) && Near(r.right, 35) && Near(r.top, 20) && Near(r.bottom, 40), "bar to the right");
        Box l = BarFill(box, 0.25, Direction::Left);
        Check(Near(l.left, 85) && Near(l.right, 110), "bar to the left");
        Box u = BarFill(box, 0.5, Direction::Up);
        Check(Near(u.top, 30) && Near(u.bottom, 40), "bar upwards");
        Box d = BarFill(box, 0.5, Direction::Down);
        Check(Near(d.top, 20) && Near(d.bottom, 30), "bar downwards");
        Box none = BarFill(box, -1, Direction::Right);
        Check(Near(none.right, none.left), "an empty bar has no width");
        Box full = BarFill(box, 9, Direction::Right);
        Check(Near(full.right, 110), "a full bar is the box");
    }

    if (gFailures == 0) {
        std::cout << "ok\n";
    }
    return gFailures;
}
