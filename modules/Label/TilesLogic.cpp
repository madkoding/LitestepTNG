// See TilesLogic.h.
#include "TilesLogic.h"

#include <algorithm>

namespace {
    wchar_t Lower(wchar_t c) {
        return (c >= L'A' && c <= L'Z') ? wchar_t(c - L'A' + L'a') : c;
    }

    std::wstring Lower(const std::wstring& s) {
        std::wstring out;
        out.reserve(s.size());
        for (wchar_t c : s) {
            out += Lower(c);
        }
        return out;
    }

    bool EndsWith(const std::wstring& s, const std::wstring& suffix) {
        return s.size() >= suffix.size() && s.compare(s.size() - suffix.size(), suffix.size(), suffix) == 0;
    }

    const wchar_t* const kExtensions[] = { L".lnk", L".url", L".appref-ms" };

    // What Windows appends to a shortcut's name, in the languages the themes are in.
    const wchar_t* const kShortcutSuffixes[] = {
        L" - shortcut", L" - acceso directo", L" - atalho", L" - raccourci", L" - verknüpfung",
        L" - collegamento", L" - 快捷方式", L" - ショートカット" };
}

namespace TilesLogic {
    bool IsTileFile(const std::wstring& fileName) {
        const std::wstring name = Lower(fileName);
        for (const wchar_t* extension : kExtensions) {
            if (EndsWith(name, extension) && name.size() > std::wstring(extension).size()) {
                return true;
            }
        }
        return false;
    }

    std::wstring DisplayName(const std::wstring& fileName) {
        std::wstring name = fileName;
        const std::wstring lower = Lower(name);
        for (const wchar_t* extension : kExtensions) {
            if (EndsWith(lower, extension)) {
                name.erase(name.size() - std::wstring(extension).size());
                break;
            }
        }
        const std::wstring lowerName = Lower(name);
        for (const wchar_t* suffix : kShortcutSuffixes) {
            const std::wstring s = suffix;
            // (Lower() leaves letters outside A-Z alone, so "Verknüpfung" compares as written.)
            if (EndsWith(lowerName, s) && name.size() > s.size()) {
                name.erase(name.size() - s.size());
                break;
            }
        }
        return name;
    }

    bool NameLess(const std::wstring& a, const std::wstring& b) {
        return Lower(a) < Lower(b);
    }

    void SortByName(std::vector<std::wstring>& names) {
        std::stable_sort(names.begin(), names.end(), NameLess);
    }

    std::vector<Box> Grid(int count, float width, float height, float cellWidth, float cellHeight,
                          int columns) {
        std::vector<Box> boxes;
        if (count <= 0 || cellWidth <= 0.0f || cellHeight <= 0.0f || width < cellWidth || height < cellHeight) {
            return boxes;
        }
        int fit = int(width / cellWidth);
        if (columns < 1) columns = 1;
        if (columns > fit) columns = fit;
        const int rows = int(height / cellHeight);
        const int shown = (std::min)(count, rows * columns);
        const float left = (width - cellWidth * float(columns)) / 2.0f;
        boxes.reserve(size_t(shown));
        for (int i = 0; i < shown; ++i) {
            const int row = i / columns, column = i % columns;
            Box box = { left + cellWidth * float(column), cellHeight * float(row),
                        left + cellWidth * float(column + 1), cellHeight * float(row + 1) };
            boxes.push_back(box);
        }
        return boxes;
    }

    int HitTest(const std::vector<Box>& boxes, float x, float y) {
        for (size_t i = 0; i < boxes.size(); ++i) {
            const Box& b = boxes[i];
            if (x >= b.left && x < b.right && y >= b.top && y < b.bottom) {
                return int(i);
            }
        }
        return -1;
    }
}
