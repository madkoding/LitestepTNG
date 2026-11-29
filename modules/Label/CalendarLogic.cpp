// See CalendarLogic.h.
#include "CalendarLogic.h"

namespace CalendarLogic {
    bool IsLeapYear(int year) {
        return (year % 4 == 0 && year % 100 != 0) || year % 400 == 0;
    }

    int DaysInMonth(int year, int month) {
        static const int kDays[12] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
        if (month < 1 || month > 12) {
            return 0;
        }
        return month == 2 && IsLeapYear(year) ? 29 : kDays[month - 1];
    }

    int Weekday(int year, int month, int day) {
        // Sakamoto's method gives 0 = Sunday; shifted so that 0 = Monday.
        static const int kOffsets[12] = { 0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4 };
        int y = month < 3 ? year - 1 : year;
        int sundayBased = (y + y / 4 - y / 100 + y / 400 + kOffsets[month - 1] + day) % 7;
        return (sundayBased + 6) % 7;
    }

    void AddMonths(int& year, int& month, int delta) {
        int index = year * 12 + (month - 1) + delta;
        year = index / 12;
        month = index % 12;
        if (month < 0) { // C++ rounds towards zero
            month += 12;
            --year;
        }
        ++month;
    }

    std::vector<Cell> Grid(int year, int month, int firstWeekday, Date today) {
        std::vector<Cell> cells;
        cells.reserve(42);

        // Days of the previous month shown before day 1.
        const int lead = (Weekday(year, month, 1) - firstWeekday % 7 + 7) % 7;
        int y = year, m = month;
        AddMonths(y, m, -1);
        int d = DaysInMonth(y, m) - lead + 1;
        if (lead == 0) {
            y = year;
            m = month;
            d = 1;
        }

        for (int i = 0; i < 42; ++i) {
            Cell cell;
            cell.date.year = y;
            cell.date.month = m;
            cell.date.day = d;
            cell.inMonth = y == year && m == month;
            cell.today = y == today.year && m == today.month && d == today.day;
            cells.push_back(cell);
            if (++d > DaysInMonth(y, m)) {
                d = 1;
                AddMonths(y, m, 1);
            }
        }
        return cells;
    }

    int RowsUsed(const std::vector<Cell>& grid) {
        int rows = 0;
        for (size_t row = 0; row * 7 < grid.size(); ++row) {
            for (size_t col = 0; col < 7 && row * 7 + col < grid.size(); ++col) {
                if (grid[row * 7 + col].inMonth) {
                    rows = int(row) + 1;
                    break;
                }
            }
        }
        return rows;
    }
}
