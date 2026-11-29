// See PaletteLogic.h.
#include "PaletteLogic.h"

#include <algorithm>
#include <cmath>

namespace {
    const int kBuckets = 24; // 15 degrees of hue each

    double Clamp(double v, double lo, double hi) {
        return v < lo ? lo : v > hi ? hi : v;
    }

    uint8_t ToByte(double v) {
        return static_cast<uint8_t>(Clamp(std::floor(v * 255.0 + 0.5), 0.0, 255.0));
    }

    double Channel(double p, double q, double t) {
        if (t < 0.0) t += 1.0;
        if (t > 1.0) t -= 1.0;
        if (t < 1.0 / 6.0) return p + (q - p) * 6.0 * t;
        if (t < 1.0 / 2.0) return q;
        if (t < 2.0 / 3.0) return p + (q - p) * (2.0 / 3.0 - t) * 6.0;
        return p;
    }

    double Linear(uint8_t channel) {
        double c = channel / 255.0;
        return c <= 0.04045 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4);
    }
}

namespace PaletteLogic {
    Hsl ToHsl(Rgb c) {
        double r = c.r / 255.0, g = c.g / 255.0, b = c.b / 255.0;
        double mx = (std::max)(r, (std::max)(g, b)), mn = (std::min)(r, (std::min)(g, b));
        Hsl out = { 0.0, 0.0, (mx + mn) / 2.0 };
        double d = mx - mn;
        if (d <= 0.0) {
            return out;
        }
        out.s = out.l > 0.5 ? d / (2.0 - mx - mn) : d / (mx + mn);
        if (mx == r) {
            out.h = (g - b) / d + (g < b ? 6.0 : 0.0);
        } else if (mx == g) {
            out.h = (b - r) / d + 2.0;
        } else {
            out.h = (r - g) / d + 4.0;
        }
        out.h *= 60.0;
        return out;
    }

    Rgb FromHsl(Hsl c) {
        double h = std::fmod(c.h, 360.0);
        if (h < 0.0) h += 360.0;
        h /= 360.0;
        double s = Clamp(c.s, 0.0, 1.0), l = Clamp(c.l, 0.0, 1.0);
        if (s <= 0.0) {
            uint8_t v = ToByte(l);
            Rgb grey = { v, v, v };
            return grey;
        }
        double q = l < 0.5 ? l * (1.0 + s) : l + s - l * s;
        double p = 2.0 * l - q;
        Rgb out = { ToByte(Channel(p, q, h + 1.0 / 3.0)), ToByte(Channel(p, q, h)),
                    ToByte(Channel(p, q, h - 1.0 / 3.0)) };
        return out;
    }

    double Luminance(Rgb c) {
        return 0.2126 * Linear(c.r) + 0.7152 * Linear(c.g) + 0.0722 * Linear(c.b);
    }

    Palette Compute(const std::vector<Rgb>& pixels) {
        double weight[kBuckets] = { 0 };
        double sumR[kBuckets] = { 0 }, sumG[kBuckets] = { 0 }, sumB[kBuckets] = { 0 };
        double totalR = 0, totalG = 0, totalB = 0, totalWeight = 0;

        for (const Rgb& px : pixels) {
            totalR += px.r;
            totalG += px.g;
            totalB += px.b;

            int mx = (std::max)(int(px.r), (std::max)(int(px.g), int(px.b)));
            int mn = (std::min)(int(px.r), (std::min)(int(px.g), int(px.b)));
            int chroma = mx - mn;
            if (chroma < 24) {
                continue; // a grey: no hue worth a vote
            }
            Hsl hsl = ToHsl(px);
            double w = std::pow(chroma / 255.0, 1.5);
            if (hsl.l < 0.12 || hsl.l > 0.92) {
                w *= 0.2; // nearly black or white: the hue hardly shows
            }
            int bucket = int(hsl.h / (360.0 / kBuckets)) % kBuckets;
            weight[bucket] += w;
            sumR[bucket] += w * px.r;
            sumG[bucket] += w * px.g;
            sumB[bucket] += w * px.b;
            totalWeight += w;
        }

        Palette out;
        size_t n = pixels.size();
        if (n == 0) {
            Rgb grey = { 128, 128, 128 };
            out.average = grey;
        } else {
            Rgb average = { static_cast<uint8_t>(totalR / n + 0.5),
                            static_cast<uint8_t>(totalG / n + 0.5),
                            static_cast<uint8_t>(totalB / n + 0.5) };
            out.average = average;
        }
        out.isDark = Luminance(out.average) < 0.22; // about sRGB 128: mid grey counts as light

        Hsl accent = { 0.0, 0.0, 0.55 };
        // "Colour to speak of": the votes add up to what 0.5 % of the picture would give
        // if it were fully saturated.
        if (n != 0 && totalWeight >= 0.005 * double(n)) {
            int best = 0;
            double bestScore = -1.0;
            for (int i = 0; i < kBuckets; ++i) {
                // Neighbours count for half, so a hue split by a bucket border is not
                // beaten by a weaker one that happens to sit inside a single bucket.
                double score = weight[i] + 0.5 * (weight[(i + 1) % kBuckets] +
                                                  weight[(i + kBuckets - 1) % kBuckets]);
                if (score > bestScore) {
                    bestScore = score;
                    best = i;
                }
            }
            double w = 0, r = 0, g = 0, b = 0;
            for (int d = -1; d <= 1; ++d) {
                int i = (best + d + kBuckets) % kBuckets;
                w += weight[i];
                r += sumR[i];
                g += sumG[i];
                b += sumB[i];
            }
            Rgb mean = { static_cast<uint8_t>(r / w + 0.5), static_cast<uint8_t>(g / w + 0.5),
                         static_cast<uint8_t>(b / w + 0.5) };
            accent = ToHsl(mean);
            accent.s = Clamp(accent.s, 0.40, 0.90);
            accent.l = Clamp(accent.l, 0.45, 0.62);
        }

        out.accent = FromHsl(accent);
        Hsl lighter = { accent.h, accent.s, Clamp(accent.l + 0.18, 0.0, 0.85) };
        Hsl darker = { accent.h, accent.s, Clamp(accent.l - 0.18, 0.15, 1.0) };
        out.accentLight = FromHsl(lighter);
        out.accentDark = FromHsl(darker);

        double tint = (std::min)(accent.s, 0.25);
        Hsl dark = { accent.h, tint, 0.10 };
        Hsl light = { accent.h, tint, 0.93 };
        out.dark = FromHsl(dark);
        out.light = FromHsl(light);

        // Contrast with black is (L + 0.05) / 0.05, with white 1.05 / (L + 0.05).
        double l = Luminance(out.accent);
        bool blackReadsBetter = (l + 0.05) / 0.05 >= 1.05 / (l + 0.05);
        Rgb black = { 0, 0, 0 }, white = { 255, 255, 255 };
        out.onAccent = blackReadsBetter ? black : white;
        return out;
    }

    std::wstring ToRc(Rgb c) {
        static const wchar_t kHex[] = L"0123456789ABCDEF";
        std::wstring out = L"#FF";
        const uint8_t parts[3] = { c.r, c.g, c.b };
        for (uint8_t part : parts) {
            out += kHex[part >> 4];
            out += kHex[part & 15];
        }
        return out;
    }
}
