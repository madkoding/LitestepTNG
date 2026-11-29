// Colours for a theme, taken from the pixels of the wallpaper ($Wallpaper...$ variables).
// Standard library only: tools\tests\palette_logic_test.cpp builds it with g++ or zig.
#if !defined(PALETTELOGIC_H)
#define PALETTELOGIC_H

#include <cstdint>
#include <string>
#include <vector>

namespace PaletteLogic {
    struct Rgb {
        uint8_t r, g, b;
    };

    struct Hsl {
        double h; // 0..360
        double s; // 0..1
        double l; // 0..1
    };

    struct Palette {
        Rgb accent;       // the picture's dominant colour, made usable (see Compute)
        Rgb accentLight;  // the accent, lighter
        Rgb accentDark;   // the accent, darker
        Rgb dark;         // a near-black with the accent's hue: backgrounds of dark themes
        Rgb light;        // a near-white with the accent's hue: backgrounds of light themes
        Rgb onAccent;     // black or white, whichever reads better on the accent
        Rgb average;      // the plain average of the picture
        bool isDark;      // the picture is dark on average: light text reads on it
    };

    Hsl ToHsl(Rgb c);
    Rgb FromHsl(Hsl c);

    // Relative luminance (WCAG), 0..1.
    double Luminance(Rgb c);

    // The palette of a picture given as pixels (any number, any order; a 64x64 reduction is
    // plenty). The accent is the hue that carries most colour: every pixel votes for its
    // hue with the strength of its colour, so a small vivid area can win over a large dull
    // one, and greys do not vote. It is then brought into a range that works as a highlight
    // (saturation 0.40..0.90, lightness 0.45..0.62). A picture with no colour to speak of
    // gives a grey accent. No pixels at all gives the palette of a mid grey.
    Palette Compute(const std::vector<Rgb>& pixels);

    // "#FFRRGGBB", the form colours take in .rc files.
    std::wstring ToRc(Rgb c);
}

#endif // PALETTELOGIC_H
