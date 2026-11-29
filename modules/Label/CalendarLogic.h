// The days a month view shows (<Prefix>Calendar on a label).
// Standard library only: tools\tests\calendar_logic_test.cpp builds it with g++ or zig.
#if !defined(CALENDARLOGIC_H)
#define CALENDARLOGIC_H

#include <vector>

namespace CalendarLogic {
    struct Date {
        int year, month, day; // month 1..12, day 1..31
    };

    bool IsLeapYear(int year);
    int DaysInMonth(int year, int month);

    // 0 = Monday ... 6 = Sunday (proleptic Gregorian calendar).
    int Weekday(int year, int month, int day);

    // The month `delta` months away from year/month (delta may be negative or large).
    void AddMonths(int& year, int& month, int delta);

    struct Cell {
        Date date;
        bool inMonth; // false for the days of the previous and next month that fill the rows
        bool today;
    };

    // The 42 cells (six weeks of seven days, row by row) of the view of year/month.
    // firstWeekday: the weekday of the first column, 0 = Monday ... 6 = Sunday. The first
    // row is the week that holds day 1, so a month never starts on the second row.
    std::vector<Cell> Grid(int year, int month, int firstWeekday, Date today);

    // How many of the six rows hold a day of the month (4, 5 or 6): a view may leave the
    // empty ones out.
    int RowsUsed(const std::vector<Cell>& grid);
}

#endif // CALENDARLOGIC_H
