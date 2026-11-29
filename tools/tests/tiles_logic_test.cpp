// Test of modules\Label\TilesLogic (std-only). Built and run by test_tiles_logic.py.
// Exit code = number of failed checks.
#include "TilesLogic.h"

#include <cmath>
#include <iostream>

using namespace TilesLogic;

static int gFailures = 0;

static void Check(bool ok, const char* what) {
    if (!ok) {
        ++gFailures;
        std::cout << "FAIL " << what << "\n";
    }
}

static bool Near(float a, float b) {
    return std::fabs(a - b) < 1e-3f;
}

int main() {
    // Which files.
    Check(IsTileFile(L"Code.lnk") && IsTileFile(L"Steam game.URL") && IsTileFile(L"app.appref-ms"), "shortcuts");
    Check(!IsTileFile(L"desktop.ini") && !IsTileFile(L"notes.txt") && !IsTileFile(L"tool.exe"), "not shortcuts");
    Check(!IsTileFile(L".lnk") && !IsTileFile(L""), "no name");
    Check(!IsTileFile(L"lnk"), "an extension without its dot");

    // Names.
    Check(DisplayName(L"Code.lnk") == L"Code", "extension removed");
    Check(DisplayName(L"Visual Studio Code.LNK") == L"Visual Studio Code", "extension case");
    Check(DisplayName(L"Firefox - Shortcut.lnk") == L"Firefox", "English shortcut suffix");
    Check(DisplayName(L"Firefox - Acceso directo.lnk") == L"Firefox", "Spanish shortcut suffix");
    Check(DisplayName(L"My game.url") == L"My game", "a .url");
    Check(DisplayName(L"Notes - draft.lnk") == L"Notes - draft", "a dash that is part of the name");
    Check(DisplayName(L" - Shortcut.lnk") == L" - Shortcut", "nothing would be left");
    Check(DisplayName(L"README") == L"README", "no extension");

    // Sorting.
    {
        std::vector<std::wstring> names = { L"zoom", L"Alpha", L"beta", L"Beta", L"alpha" };
        SortByName(names);
        Check(names[0] == L"Alpha" && names[1] == L"alpha" && names[2] == L"beta" && names[3] == L"Beta" &&
              names[4] == L"zoom", "alphabetical, ignoring case, stable");
    }

    // Grid.
    {
        std::vector<Box> g = Grid(8, 432, 228, 72, 76, 6);
        Check(g.size() == 8, "eight tiles fit");
        Check(Near(g[0].left, 0) && Near(g[0].top, 0) && Near(g[0].right, 72) && Near(g[0].bottom, 76), "first cell");
        Check(Near(g[5].left, 360) && Near(g[6].left, 0) && Near(g[6].top, 76), "the seventh starts the second row");

        g = Grid(30, 432, 228, 72, 76, 6);
        Check(g.size() == 18, "three rows of six; the rest left out");

        g = Grid(3, 500, 100, 72, 76, 6);
        Check(g.size() == 3 && Near(g[0].left, 34), "centred: (500 - 6 x 72) / 2");

        g = Grid(10, 200, 400, 72, 76, 6);
        Check(g.size() == 10 && Near(g[1].left - g[0].left, 72) && Near(g[2].left, g[0].left) && Near(g[2].top, 76),
              "a narrow box takes fewer columns (two here)");

        Check(Grid(0, 432, 228, 72, 76, 6).empty(), "no tiles");
        Check(Grid(5, 60, 228, 72, 76, 6).empty(), "narrower than a cell");
        Check(Grid(5, 432, 50, 72, 76, 6).empty(), "lower than a cell");
        Check(Grid(5, 432, 228, 0, 76, 6).empty(), "no cell size");
        Check(Grid(2, 432, 228, 72, 76, 0).size() == 2, "columns below 1 count as 1");
    }

    // Hit test.
    {
        std::vector<Box> g = Grid(4, 144, 152, 72, 76, 2);
        Check(HitTest(g, 10, 10) == 0 && HitTest(g, 100, 10) == 1 && HitTest(g, 10, 100) == 2 &&
              HitTest(g, 143, 151) == 3, "each cell");
        Check(HitTest(g, 144, 10) == -1 && HitTest(g, -1, 10) == -1, "outside");
    }

    if (gFailures == 0) {
        std::cout << "ok\n";
    }
    return gFailures;
}
