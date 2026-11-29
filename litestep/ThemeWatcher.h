// Reloads the shell when a configuration file it reads is saved (LSThemeWatch true).
#if !defined(THEMEWATCHER_H)
#define THEMEWATCHER_H

#include "../utility/IService.h"
#include <string>
#include <thread>
#include <windows.h>

// With `LSThemeWatch true` (default false) a thread watches the run folder and, once the
// .rc files the shell reads have been quiet for LSThemeWatchDelay ms (default 300), posts
// LM_RECYCLE to the main window with lParam = QuietRecycle. What counts as "a file the
// shell reads" is ThemeWatchLogic::Matters.
class ThemeWatcher : public IService
{
public:
    // lParam of the LM_RECYCLE / LR_RECYCLE this service posts: the recycle must not stop
    // at the "Recycle has been paused" box when SHIFT is down (it is while typing a capital).
    static const LPARAM QuietRecycle = 0x4C535457; // 'LSTW'

    ThemeWatcher();
    ~ThemeWatcher();

    HRESULT Start() override;
    HRESULT Stop() override;
    HRESULT Recycle() override; // the settings were read again: apply them

private:
    void ThreadProc(std::wstring folder, std::wstring theme, DWORD quietMs, HWND target);

    std::thread m_thread;
    HANDLE m_hStop; // manual-reset event; set = the thread must end
};

#endif // THEMEWATCHER_H
