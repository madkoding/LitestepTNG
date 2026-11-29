// Which file changes in the run folder make the shell reload (LSThemeWatch).
// Standard library only: tools\tests\theme_watch_logic_test.cpp builds it with g++ or zig.
#if !defined(THEMEWATCHLOGIC_H)
#define THEMEWATCHLOGIC_H

#include <string>

namespace ThemeWatchLogic {
    // relativePath: a path below the run folder, as ReadDirectoryChangesW reports it
    // ("themes\Glass\popups.rc"; either slash, any case). themeName: the selected theme's
    // folder name. True for a configuration file the running shell reads: any .rc file
    // outside themes\, or one inside the selected theme. Files of other themes, plans, logs
    // and editors' temporary files (popups.rc~, popups.rc.tmp) do not count.
    bool Matters(const std::wstring& relativePath, const std::wstring& themeName);

    // The reload is due once `quietMs` have passed since the last change that mattered, so
    // that a save of several files (or an editor that writes a file twice) reloads once.
    // lastChangeMs == 0 means "no change pending". Returns the ms still to wait: 0 = reload
    // now, a negative value = nothing pending.
    long long WaitBeforeReload(unsigned long long nowMs, unsigned long long lastChangeMs,
                               unsigned long long quietMs);
}

#endif // THEMEWATCHLOGIC_H
