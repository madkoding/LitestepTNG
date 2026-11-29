// Test of modules\Notify\HistoryLogic (std-only). Built and run by test_history_logic.py.
// Exit code = number of failed checks.
#include "HistoryLogic.h"

#include <iostream>

using namespace HistoryLogic;

static int gFailures = 0;

static void Check(bool ok, const char* what) {
    if (!ok) {
        ++gFailures;
        std::cout << "FAIL " << what << "\n";
    }
}

static Entry Make(const wchar_t* app, const wchar_t* title) {
    Entry e;
    e.app = app;
    e.title = title;
    e.text = std::wstring(L"text of ") + title;
    e.time = L"10:00";
    return e;
}

int main() {
    History h(3);
    Check(h.Count() == 0 && h.Field(1, L"title").empty(), "empty history");

    h.Add(Make(L"Mail", L"one"));
    h.Add(Make(L"Chat", L"two"));
    Check(h.Count() == 2, "two entries");
    Check(h.Field(1, L"title") == L"two" && h.Field(2, L"title") == L"one", "newest first");
    Check(h.Field(1, L"app") == L"Chat" && h.Field(1, L"text") == L"text of two" &&
          h.Field(1, L"time") == L"10:00", "every field");
    Check(h.Field(1, L"TITLE") == L"two" && h.Field(1, L"App") == L"Chat", "field names ignore case");
    Check(h.Field(3, L"title").empty() && h.Field(0, L"title").empty() && h.Field(-1, L"title").empty(),
          "no entry at that index");
    Check(h.Field(1, L"colour").empty() && h.Field(1, L"").empty(), "unknown field");

    h.Add(Make(L"Mail", L"three"));
    h.Add(Make(L"Mail", L"four"));
    Check(h.Count() == 3 && h.Field(1, L"title") == L"four" && h.Field(3, L"title") == L"two",
          "the oldest leaves when it is full");

    h.SetCapacity(1);
    Check(h.Count() == 1 && h.Field(1, L"title") == L"four", "a smaller capacity keeps the newest");
    h.SetCapacity(0);
    h.Add(Make(L"Mail", L"five"));
    Check(h.Count() == 1 && h.Field(1, L"title") == L"five", "a capacity of 0 is 1");

    h.Clear();
    Check(h.Count() == 0 && h.Field(1, L"title").empty(), "cleared");

    Check(History(0).Count() == 0, "a history made with capacity 0 works");

    Check(ParseIndex(L"1") == 1 && ParseIndex(L"12") == 12 && ParseIndex(L" 3 ") == 3, "indexes");
    Check(ParseIndex(L"") == 0 && ParseIndex(L"  ") == 0 && ParseIndex(L"x") == 0 && ParseIndex(L"2x") == 0 &&
          ParseIndex(L"-1") == 0 && ParseIndex(L"1.5") == 0 && ParseIndex(L"1 2") == 0, "not an index");
    Check(ParseIndex(L"99999999999999999999") == 0, "an absurd index");

    if (gFailures == 0) {
        std::cout << "ok\n";
    }
    return gFailures;
}
