// See ThemeWatchLogic.h.
#include "ThemeWatchLogic.h"

namespace {
    std::wstring Normalise(const std::wstring& s) {
        std::wstring out;
        out.reserve(s.size());
        for (wchar_t c : s) {
            if (c == L'/') {
                c = L'\\';
            } else if (c >= L'A' && c <= L'Z') {
                c = wchar_t(c - L'A' + L'a');
            }
            out += c;
        }
        return out;
    }

    bool StartsWith(const std::wstring& s, const std::wstring& prefix) {
        return s.size() >= prefix.size() && s.compare(0, prefix.size(), prefix) == 0;
    }

    bool EndsWith(const std::wstring& s, const std::wstring& suffix) {
        return s.size() >= suffix.size() &&
            s.compare(s.size() - suffix.size(), suffix.size(), suffix) == 0;
    }
}

namespace ThemeWatchLogic {
    bool Matters(const std::wstring& relativePath, const std::wstring& themeName) {
        std::wstring path = Normalise(relativePath);
        while (!path.empty() && path[0] == L'\\') {
            path.erase(0, 1);
        }
        if (!EndsWith(path, L".rc") || path.size() == 3 || path[path.size() - 4] == L'\\') {
            return false; // not an .rc file, or a file named just ".rc"
        }
        const std::wstring themes = L"themes\\";
        if (!StartsWith(path, themes)) {
            return true; // step.rc, personal.rc, theme-select.rc, config\, lang\ ...
        }
        if (themeName.empty()) {
            return false;
        }
        return StartsWith(path, themes + Normalise(themeName) + L"\\");
    }

    long long WaitBeforeReload(unsigned long long nowMs, unsigned long long lastChangeMs,
                               unsigned long long quietMs) {
        if (lastChangeMs == 0) {
            return -1;
        }
        unsigned long long due = lastChangeMs + quietMs;
        return nowMs >= due ? 0 : static_cast<long long>(due - nowMs);
    }
}
