// See TilingLogic.h.
#include "TilingLogic.h"

#include <cmath>
#include <cwchar>

namespace {
    double ClampRatio(double ratio) {
        return ratio < 0.1 ? 0.1 : ratio > 0.9 ? 0.9 : ratio;
    }

    std::wstring Lower(const std::wstring& s) {
        std::wstring out;
        for (wchar_t c : s) {
            out += (c >= L'A' && c <= L'Z') ? wchar_t(c - L'A' + L'a') : c;
        }
        return out;
    }

    // Splits `length` into two parts with `gap` between them, the first getting `share`.
    void Split(int length, int gap, double share, int* first, int* second) {
        int usable = length - gap;
        if (usable < 0) {
            usable = 0;
        }
        *first = int(std::floor(usable * share + 0.5));
        *second = usable - *first;
    }

    // Splits [start, start + length) into `parts` equal pieces with `gap` between them; the
    // last one takes the pixels that do not divide.
    std::vector<std::pair<int, int>> Even(int start, int length, int parts, int gap) {
        std::vector<std::pair<int, int>> out;
        int usable = length - gap * (parts - 1);
        if (usable < 0) {
            usable = 0;
            gap = 0;
        }
        const int each = usable / parts;
        int at = start;
        for (int i = 0; i < parts; ++i) {
            int size = i == parts - 1 ? start + (usable + gap * (parts - 1)) - at : each;
            if (size < 0) {
                size = 0;
            }
            out.push_back(std::make_pair(at, at + size));
            at += size + gap;
        }
        return out;
    }
}

namespace TilingLogic {
    bool ParseLayout(const std::wstring& name, Layout* out) {
        const std::wstring n = Lower(name);
        if (n == L"dwindle") { *out = Layout::Dwindle; return true; }
        if (n == L"masterstack" || n == L"master") { *out = Layout::MasterStack; return true; }
        if (n == L"columns") { *out = Layout::Columns; return true; }
        if (n == L"grid") { *out = Layout::Grid; return true; }
        if (n == L"monocle") { *out = Layout::Monocle; return true; }
        return false;
    }

    const wchar_t* LayoutName(Layout layout) {
        switch (layout) {
        case Layout::Dwindle: return L"Dwindle";
        case Layout::MasterStack: return L"MasterStack";
        case Layout::Columns: return L"Columns";
        case Layout::Grid: return L"Grid";
        case Layout::Monocle: return L"Monocle";
        }
        return L"";
    }

    Layout NextLayout(Layout layout) {
        switch (layout) {
        case Layout::Dwindle: return Layout::MasterStack;
        case Layout::MasterStack: return Layout::Columns;
        case Layout::Columns: return Layout::Grid;
        case Layout::Grid: return Layout::Monocle;
        case Layout::Monocle: return Layout::Dwindle;
        }
        return Layout::Dwindle;
    }

    std::vector<Rect> Arrange(Layout layout, int count, Rect area, int outerGap, int innerGap,
                              double ratio) {
        std::vector<Rect> rects;
        if (count <= 0) {
            return rects;
        }
        if (outerGap < 0) outerGap = 0;
        if (innerGap < 0) innerGap = 0;
        ratio = ClampRatio(ratio);

        Rect inner = { area.left + outerGap, area.top + outerGap, area.right - outerGap,
                       area.bottom - outerGap };
        if (inner.right < inner.left) inner.right = inner.left = (area.left + area.right) / 2;
        if (inner.bottom < inner.top) inner.bottom = inner.top = (area.top + area.bottom) / 2;

        if (count == 1 || layout == Layout::Monocle) {
            rects.assign(size_t(count), inner);
            return rects;
        }

        switch (layout) {
        case Layout::Dwindle: {
            Rect rest = inner;
            for (int i = 0; i < count; ++i) {
                if (i == count - 1) {
                    rects.push_back(rest);
                    break;
                }
                const double share = i == 0 ? ratio : 0.5;
                int first = 0, second = 0;
                Rect taken = rest;
                if (rest.Width() >= rest.Height()) {
                    Split(rest.Width(), innerGap, share, &first, &second);
                    taken.right = rest.left + first;
                    rest.left = rest.right - second;
                } else {
                    Split(rest.Height(), innerGap, share, &first, &second);
                    taken.bottom = rest.top + first;
                    rest.top = rest.bottom - second;
                }
                rects.push_back(taken);
            }
            break;
        }

        case Layout::MasterStack: {
            int first = 0, second = 0;
            Split(inner.Width(), innerGap, ratio, &first, &second);
            Rect master = inner;
            master.right = inner.left + first;
            rects.push_back(master);
            const std::vector<std::pair<int, int>> rows = Even(inner.top, inner.Height(), count - 1, innerGap);
            for (const std::pair<int, int>& row : rows) {
                Rect r = { inner.right - second, row.first, inner.right, row.second };
                rects.push_back(r);
            }
            break;
        }

        case Layout::Columns: {
            const std::vector<std::pair<int, int>> columns = Even(inner.left, inner.Width(), count, innerGap);
            for (const std::pair<int, int>& column : columns) {
                Rect r = { column.first, inner.top, column.second, inner.bottom };
                rects.push_back(r);
            }
            break;
        }

        case Layout::Grid: {
            int columns = int(std::ceil(std::sqrt(double(count))));
            int rows = (count + columns - 1) / columns;
            const std::vector<std::pair<int, int>> ys = Even(inner.top, inner.Height(), rows, innerGap);
            int placed = 0;
            for (int row = 0; row < rows; ++row) {
                // The last row may hold fewer windows: they share its whole width.
                const int inRow = row == rows - 1 ? count - placed : columns;
                const std::vector<std::pair<int, int>> xs = Even(inner.left, inner.Width(), inRow, innerGap);
                for (const std::pair<int, int>& x : xs) {
                    Rect r = { x.first, ys[size_t(row)].first, x.second, ys[size_t(row)].second };
                    rects.push_back(r);
                    ++placed;
                }
            }
            break;
        }

        case Layout::Monocle:
            break; // handled above
        }
        return rects;
    }

    int HitTest(const std::vector<Rect>& rects, int x, int y) {
        for (size_t i = 0; i < rects.size(); ++i) {
            const Rect& r = rects[i];
            if (x >= r.left && x < r.right && y >= r.top && y < r.bottom) {
                return int(i);
            }
        }
        return -1;
    }

    int Neighbour(int index, int count, int delta) {
        if (count <= 0) {
            return -1;
        }
        int next = (index + delta) % count;
        return next < 0 ? next + count : next;
    }

    Rect WithInvisibleBorder(Rect wanted, Rect window, Rect visible) {
        Rect out = { wanted.left - (visible.left - window.left), wanted.top - (visible.top - window.top),
                     wanted.right + (window.right - visible.right),
                     wanted.bottom + (window.bottom - visible.bottom) };
        return out;
    }

    double AdjustRatio(double current, const std::wstring& argument) {
        size_t i = 0;
        while (i < argument.size() && (argument[i] == L' ' || argument[i] == L'\t')) {
            ++i;
        }
        if (i == argument.size()) {
            return current;
        }
        const bool relative = argument[i] == L'+' || argument[i] == L'-';
        wchar_t* end = nullptr;
        const double value = std::wcstod(argument.c_str() + i, &end);
        if (end == argument.c_str() + i) {
            return current;
        }
        return ClampRatio(relative ? current + value / 100.0 : value / 100.0);
    }
}
