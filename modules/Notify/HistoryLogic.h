// The notifications that have arrived, newest first, for the [NotifyHistory(...)] texts.
// Standard library only: tools\tests\history_logic_test.cpp builds it with g++ or zig.
#if !defined(HISTORYLOGIC_H)
#define HISTORYLOGIC_H

#include <cstddef>
#include <deque>
#include <string>

namespace HistoryLogic {
    struct Entry {
        std::wstring app;   // the program that sent it
        std::wstring title;
        std::wstring text;
        std::wstring time;  // when it arrived, already as text
    };

    class History {
    public:
        // Keeps the newest `capacity` entries (at least 1).
        explicit History(size_t capacity);

        void SetCapacity(size_t capacity);
        void Add(const Entry& entry);
        void Clear();
        size_t Count() const { return mEntries.size(); }

        // A field of the index-th entry, 1 = the newest. field: "app", "title", "text" or
        // "time" (case does not matter). Empty for an index with no entry or an unknown
        // field, so a theme's rows beyond the last notification are simply blank.
        std::wstring Field(int index, const std::wstring& field) const;

    private:
        size_t mCapacity;
        std::deque<Entry> mEntries; // front = newest
    };

    // "3" -> 3. Anything that is not a whole number above 0 -> 0 (no entry).
    int ParseIndex(const std::wstring& text);
}

#endif // HISTORYLOGIC_H
