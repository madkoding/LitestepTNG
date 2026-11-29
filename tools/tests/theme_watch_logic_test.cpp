// Test of litestep\ThemeWatchLogic (std-only). Built and run by test_theme_watch_logic.py.
// Exit code = number of failed checks.
#include "ThemeWatchLogic.h"

#include <iostream>

using namespace ThemeWatchLogic;

static int gFailures = 0;

static void Check(bool ok, const char* what) {
    if (!ok) {
        ++gFailures;
        std::cout << "FAIL " << what << "\n";
    }
}

int main() {
    const std::wstring theme = L"LiteStep Enhanced";

    Check(Matters(L"step.rc", theme), "step.rc");
    Check(Matters(L"personal.rc", theme), "personal.rc");
    Check(Matters(L"theme-select.rc", theme), "theme-select.rc");
    Check(Matters(L"config\\menus\\apps.rc", theme), "config menu");
    Check(Matters(L"lang/es.rc", theme), "forward slashes");
    Check(Matters(L"themes\\LiteStep Enhanced\\popups.rc", theme), "selected theme");
    Check(Matters(L"THEMES\\litestep enhanced\\LANG\\JA.RC", theme), "case does not matter");
    Check(Matters(L"\\step.rc", theme), "leading slash");

    Check(!Matters(L"themes\\Glass\\popups.rc", theme), "another theme");
    Check(!Matters(L"themes\\LiteStep Enhanced Two\\popups.rc", theme),
          "a theme whose name starts with the selected one");
    Check(!Matters(L"themes\\popups.rc", theme), "a file right under themes");
    Check(!Matters(L"themes\\Glass\\popups.rc", L""), "no theme selected");
    Check(!Matters(L"litestep.log", theme), "the log");
    Check(!Matters(L"plans\\Glass.json", theme), "a plan");
    Check(!Matters(L"themes\\LiteStep Enhanced\\images\\bar.png", theme), "a picture");
    Check(!Matters(L"personal.rc~", theme), "an editor backup");
    Check(!Matters(L"personal.rc.tmp", theme), "an editor temporary file");
    Check(!Matters(L"step.rc.bak-1", theme), "a backup");
    Check(!Matters(L".rc", theme), "a bare extension");
    Check(!Matters(L"config\\.rc", theme), "a bare extension in a folder");
    Check(!Matters(L"", theme), "nothing");

    Check(WaitBeforeReload(1000, 0, 300) < 0, "nothing pending");
    Check(WaitBeforeReload(1000, 900, 300) == 200, "200 ms left");
    Check(WaitBeforeReload(1200, 900, 300) == 0, "due exactly");
    Check(WaitBeforeReload(5000, 900, 300) == 0, "long overdue");

    if (gFailures == 0) {
        std::cout << "ok\n";
    }
    return gFailures;
}
