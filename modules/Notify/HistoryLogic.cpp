// See HistoryLogic.h.
#include "HistoryLogic.h"

namespace {
    std::wstring Lower(const std::wstring& s) {
        std::wstring out;
        for (wchar_t c : s) {
            out += (c >= L'A' && c <= L'Z') ? wchar_t(c - L'A' + L'a') : c;
        }
        return out;
    }
}

namespace HistoryLogic {
    History::History(size_t capacity) : mCapacity(capacity < 1 ? 1 : capacity) {}

    void History::SetCapacity(size_t capacity) {
        mCapacity = capacity < 1 ? 1 : capacity;
        while (mEntries.size() > mCapacity) {
            mEntries.pop_back();
        }
    }

    void History::Add(const Entry& entry) {
        mEntries.push_front(entry);
        while (mEntries.size() > mCapacity) {
            mEntries.pop_back();
        }
    }

    void History::Clear() {
        mEntries.clear();
    }

    std::wstring History::Field(int index, const std::wstring& field) const {
        if (index < 1 || size_t(index) > mEntries.size()) {
            return std::wstring();
        }
        const Entry& entry = mEntries[size_t(index) - 1];
        const std::wstring name = Lower(field);
        if (name == L"app") return entry.app;
        if (name == L"title") return entry.title;
        if (name == L"text") return entry.text;
        if (name == L"time") return entry.time;
        return std::wstring();
    }

    int ParseIndex(const std::wstring& text) {
        size_t i = 0;
        while (i < text.size() && (text[i] == L' ' || text[i] == L'\t')) {
            ++i;
        }
        if (i == text.size()) {
            return 0;
        }
        long value = 0;
        for (; i < text.size(); ++i) {
            if (text[i] < L'0' || text[i] > L'9') {
                // Spaces after the number are fine; anything else is not a number.
                for (; i < text.size(); ++i) {
                    if (text[i] != L' ' && text[i] != L'\t') {
                        return 0;
                    }
                }
                break;
            }
            value = value * 10 + (text[i] - L'0');
            if (value > 100000) {
                return 0;
            }
        }
        return int(value);
    }
}
