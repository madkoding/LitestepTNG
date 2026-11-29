// See MeterLogic.h.
#include "MeterLogic.h"

#include <cmath>

namespace {
    bool IsDigit(wchar_t c) {
        return c >= L'0' && c <= L'9';
    }

    double Clamp01(double v) {
        return v < 0.0 ? 0.0 : v > 1.0 ? 1.0 : v;
    }
}

namespace MeterLogic {
    bool ParseNumber(const std::wstring& text, double* value) {
        size_t i = 0;
        while (i < text.size() && !IsDigit(text[i])) {
            ++i;
        }
        if (i == text.size()) {
            return false;
        }
        // A minus right before the number, not one that belongs to a word ("a-3" is 3,
        // "CPU -3" and "-3" are -3).
        bool negative = i > 0 && text[i - 1] == L'-' &&
            (i == 1 || text[i - 2] == L' ' || text[i - 2] == L'\t');

        double number = 0.0;
        for (; i < text.size() && IsDigit(text[i]); ++i) {
            number = number * 10.0 + (text[i] - L'0');
        }
        if (i + 1 < text.size() && (text[i] == L'.' || text[i] == L',') && IsDigit(text[i + 1])) {
            double scale = 0.1;
            for (++i; i < text.size() && IsDigit(text[i]); ++i, scale /= 10.0) {
                number += (text[i] - L'0') * scale;
            }
        }
        *value = negative ? -number : number;
        return true;
    }

    double Fraction(double value, double min, double max) {
        if (max <= min) {
            return 0.0;
        }
        return Clamp01((value - min) / (max - min));
    }

    History::History(size_t capacity) : mCapacity(capacity < 2 ? 2 : capacity) {
        mSamples.reserve(mCapacity);
    }

    void History::Push(double fraction) {
        if (mSamples.size() == mCapacity) {
            mSamples.erase(mSamples.begin());
        }
        mSamples.push_back(Clamp01(fraction));
    }

    double History::Latest() const {
        return mSamples.empty() ? 0.0 : mSamples.back();
    }

    std::vector<Point> GraphPoints(const History& history, float width, float height) {
        std::vector<Point> points;
        const std::vector<double>& samples = history.Samples();
        if (samples.empty() || width <= 0.0f || height <= 0.0f) {
            return points;
        }
        const float step = width / float(history.Capacity() - 1);
        const size_t count = samples.size();
        if (count == 1) {
            float y = height * float(1.0 - samples[0]);
            Point a = { width - step, y }, b = { width, y };
            points.push_back(a);
            points.push_back(b);
            return points;
        }
        points.reserve(count);
        for (size_t i = 0; i < count; ++i) {
            Point p = { width - step * float(count - 1 - i), height * float(1.0 - samples[i]) };
            points.push_back(p);
        }
        return points;
    }

    Point ArcEnd(float cx, float cy, float r, double fraction) {
        const double angle = Clamp01(fraction) * 2.0 * 3.14159265358979323846;
        Point p = { cx + r * float(std::sin(angle)), cy - r * float(std::cos(angle)) };
        return p;
    }

    Box BarFill(const Box& box, double fraction, Direction direction) {
        const float f = float(Clamp01(fraction));
        Box out = box;
        switch (direction) {
        case Direction::Right:
            out.right = box.left + (box.right - box.left) * f;
            break;
        case Direction::Left:
            out.left = box.right - (box.right - box.left) * f;
            break;
        case Direction::Up:
            out.top = box.bottom - (box.bottom - box.top) * f;
            break;
        case Direction::Down:
            out.bottom = box.top + (box.bottom - box.top) * f;
            break;
        }
        return out;
    }
}
