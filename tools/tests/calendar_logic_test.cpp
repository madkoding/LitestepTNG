// Test of modules\Label\CalendarLogic (std-only). Built and run by test_calendar_logic.py.
// Exit code = number of failed checks.
#include "CalendarLogic.h"

#include <iostream>

using namespace CalendarLogic;

static int gFailures = 0;

static void Check(bool ok, const char* what) {
    if (!ok) {
        ++gFailures;
        std::cout << "FAIL " << what << "\n";
    }
}

int main() {
    Check(IsLeapYear(2024) && !IsLeapYear(2026) && !IsLeapYear(1900) && IsLeapYear(2000), "leap years");
    Check(DaysInMonth(2026, 2) == 28 && DaysInMonth(2024, 2) == 29 && DaysInMonth(2026, 11) == 30 &&
          DaysInMonth(2026, 12) == 31, "days in a month");
    Check(DaysInMonth(2026, 0) == 0 && DaysInMonth(2026, 13) == 0, "no such month");

    // Known dates: 0 = Monday.
    Check(Weekday(2026, 11, 29) == 6, "2026-11-29 is a Sunday");
    Check(Weekday(2026, 11, 1) == 6, "2026-11-01 is a Sunday");
    Check(Weekday(2024, 2, 29) == 3, "2024-02-29 is a Thursday");
    Check(Weekday(2000, 1, 1) == 5, "2000-01-01 is a Saturday");
    Check(Weekday(2026, 1, 1) == 3, "2026-01-01 is a Thursday");

    {
        int y = 2026, m = 11;
        AddMonths(y, m, 1);
        Check(y == 2026 && m == 12, "next month");
        AddMonths(y, m, 1);
        Check(y == 2027 && m == 1, "over the end of the year");
        AddMonths(y, m, -1);
        Check(y == 2026 && m == 12, "back over the start of the year");
        AddMonths(y, m, -24);
        Check(y == 2024 && m == 12, "two years back");
        y = 2026; m = 1;
        AddMonths(y, m, -13);
        Check(y == 2024 && m == 12, "thirteen months back from January");
    }

    const Date today = { 2026, 11, 29 };

    // November 2026 starts on a Sunday. Weeks from Monday: six lead days, six rows.
    {
        std::vector<Cell> g = Grid(2026, 11, 0, today);
        Check(g.size() == 42, "42 cells");
        Check(g[0].date.month == 10 && g[0].date.day == 26 && !g[0].inMonth, "lead days of October");
        Check(g[6].date.month == 11 && g[6].date.day == 1 && g[6].inMonth, "day 1 in the Sunday column");
        Check(g[34].date.day == 29 && g[34].today, "today is marked");
        Check(g[35].date.day == 30 && g[35].inMonth, "the 30th opens the sixth row");
        Check(g[36].date.month == 12 && g[36].date.day == 1 && !g[36].inMonth, "then December");
        int todays = 0;
        for (const Cell& c : g) todays += c.today ? 1 : 0;
        Check(todays == 1, "one today");
        Check(RowsUsed(g) == 6, "six rows used");
    }

    // The same month with weeks from Sunday: no lead days, five rows.
    {
        std::vector<Cell> g = Grid(2026, 11, 6, today);
        Check(g[0].date.month == 11 && g[0].date.day == 1, "day 1 in the first cell");
        Check(g[29].date.day == 30 && g[30].date.month == 12 && g[30].date.day == 1, "November then December");
        Check(RowsUsed(g) == 5, "five rows used");
    }

    // February 2026 starts on a Sunday too: 28 days from Sunday fill four rows exactly.
    {
        std::vector<Cell> g = Grid(2026, 2, 6, today);
        Check(RowsUsed(g) == 4, "four rows used");
        Check(g[27].date.day == 28 && g[28].date.month == 3 && g[28].date.day == 1, "February then March");
        int todays = 0;
        for (const Cell& c : g) todays += c.today ? 1 : 0;
        Check(todays == 0, "no today in another month");
    }

    // January: the lead days belong to December of the year before.
    {
        std::vector<Cell> g = Grid(2026, 1, 0, today);
        Check(g[0].date.year == 2025 && g[0].date.month == 12 && g[0].date.day == 29, "lead days of last year");
        Check(g[3].date.year == 2026 && g[3].date.day == 1 && g[3].inMonth, "day 1 on Thursday");
    }

    // December: the trailing days belong to January of the next year.
    {
        std::vector<Cell> g = Grid(2026, 12, 0, today);
        Check(g[41].date.year == 2027 && g[41].date.month == 1, "trailing days of next year");
    }

    // A leap February.
    {
        std::vector<Cell> g = Grid(2024, 2, 0, today);
        bool has29 = false;
        for (const Cell& c : g) has29 = has29 || (c.inMonth && c.date.day == 29);
        Check(has29, "29 February 2024");
    }

    if (gFailures == 0) {
        std::cout << "ok\n";
    }
    return gFailures;
}
