// Test of lsapi\PaletteLogic (std-only). Built and run by test_palette_logic.py.
// Exit code = number of failed checks.
#include "PaletteLogic.h"

#include <cmath>
#include <iostream>
#include <vector>

using namespace PaletteLogic;

static int gFailures = 0;

static void Check(bool ok, const char* what) {
    if (!ok) {
        ++gFailures;
        std::cout << "FAIL " << what << "\n";
    }
}

static std::vector<Rgb> Fill(size_t count, Rgb colour) {
    return std::vector<Rgb>(count, colour);
}

static void Append(std::vector<Rgb>& to, size_t count, Rgb colour) {
    to.insert(to.end(), count, colour);
}

// The distance between two hues, 0..180.
static double HueGap(double a, double b) {
    double d = std::fabs(a - b);
    return d > 180.0 ? 360.0 - d : d;
}

static bool Same(Rgb a, Rgb b) {
    return a.r == b.r && a.g == b.g && a.b == b.b;
}

int main() {
    const Rgb red = { 220, 30, 30 }, blue = { 30, 60, 220 }, grey = { 120, 120, 120 };
    const Rgb black = { 0, 0, 0 }, white = { 255, 255, 255 };

    // HSL there and back.
    {
        const Rgb samples[] = { red, blue, grey, black, white, { 12, 200, 99 }, { 250, 240, 10 } };
        for (Rgb c : samples) {
            Rgb back = FromHsl(ToHsl(c));
            Check(std::abs(back.r - c.r) <= 1 && std::abs(back.g - c.g) <= 1 &&
                  std::abs(back.b - c.b) <= 1, "HSL round trip");
        }
        Check(HueGap(ToHsl(red).h, 0.0) < 2.0, "red is hue 0");
        Check(HueGap(ToHsl(blue).h, 231.0) < 3.0, "blue is about hue 231");
    }

    // A picture of one colour.
    {
        Palette p = Compute(Fill(4096, red));
        Hsl a = ToHsl(p.accent);
        Check(HueGap(a.h, 0.0) < 4.0, "red picture: red accent");
        Check(a.s >= 0.39 && a.s <= 0.91, "accent saturation in range");
        Check(a.l >= 0.44 && a.l <= 0.63, "accent lightness in range");
        Check(ToHsl(p.accentLight).l > a.l, "accentLight is lighter");
        Check(ToHsl(p.accentDark).l < a.l, "accentDark is darker");
        Check(ToHsl(p.dark).l < 0.15, "dark is near black");
        Check(ToHsl(p.light).l > 0.88, "light is near white");
        Check(HueGap(ToHsl(p.dark).h, a.h) < 8.0, "dark keeps the hue");
        Check(Same(p.average, red), "average of one colour is that colour");
    }

    // A small vivid area wins over a large grey one; greys do not vote.
    {
        std::vector<Rgb> px = Fill(3600, grey);
        Append(px, 400, blue);
        Palette p = Compute(px);
        Check(HueGap(ToHsl(p.accent).h, ToHsl(blue).h) < 6.0, "10 % blue on grey: blue accent");
    }

    // The stronger of two hues wins.
    {
        std::vector<Rgb> px = Fill(3000, blue);
        Append(px, 1000, red);
        Check(HueGap(ToHsl(Compute(px).accent).h, ToHsl(blue).h) < 6.0, "more blue than red");
        px = Fill(1000, blue);
        Append(px, 3000, red);
        Check(HueGap(ToHsl(Compute(px).accent).h, 0.0) < 6.0, "more red than blue");
    }

    // A dull colour that covers everything still gives its hue, made usable.
    {
        const Rgb dullGreen = { 70, 100, 72 };
        Palette p = Compute(Fill(4096, dullGreen));
        Hsl a = ToHsl(p.accent);
        Check(HueGap(a.h, ToHsl(dullGreen).h) < 8.0, "dull green: green accent");
        Check(a.s >= 0.39, "dull colour is made more saturated");
    }

    // No colour: a grey accent, not an invented hue.
    {
        Palette p = Compute(Fill(4096, grey));
        Check(p.accent.r == p.accent.g && p.accent.g == p.accent.b, "grey picture: grey accent");
        Check(p.dark.r == p.dark.g && p.dark.g == p.dark.b, "grey picture: grey dark");
        Palette none = Compute(std::vector<Rgb>());
        Check(none.accent.r == none.accent.g && none.accent.g == none.accent.b, "no pixels: grey");
        Check(Same(none.average, Rgb{ 128, 128, 128 }), "no pixels: mid grey average");
    }

    // Light or dark picture.
    {
        Check(Compute(Fill(100, black)).isDark, "black picture is dark");
        Check(!Compute(Fill(100, white)).isDark, "white picture is not dark");
        Check(Compute(Fill(100, Rgb{ 40, 40, 60 })).isDark, "night sky is dark");
        Check(!Compute(Fill(100, Rgb{ 200, 210, 230 })).isDark, "day sky is not dark");
    }

    // The text colour for the accent is the one with more contrast.
    {
        const Rgb yellow = { 240, 220, 20 }, navy = { 20, 30, 150 };
        Check(Same(Compute(Fill(100, yellow)).onAccent, black), "black on a yellow accent");
        Check(Same(Compute(Fill(100, navy)).onAccent, white), "white on a navy accent");
    }

    Check(ToRc(Rgb{ 0, 171, 255 }) == L"#FF00ABFF", "rc form");
    Check(ToRc(black) == L"#FF000000", "rc form of black");

    if (gFailures == 0) {
        std::cout << "ok\n";
    }
    return gFailures;
}
