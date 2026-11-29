// See ThemeWatcher.h.
#include "ThemeWatcher.h"
#include "ThemeWatchLogic.h"
#include "../lsapi/lsapi.h"
#include "../utility/debug.hpp"
#include <algorithm>
#include <vector>


ThemeWatcher::ThemeWatcher()
    : m_hStop(CreateEventW(nullptr, TRUE, FALSE, nullptr))
{
}


ThemeWatcher::~ThemeWatcher()
{
    Stop();
    if (m_hStop)
    {
        CloseHandle(m_hStop);
    }
}


HRESULT ThemeWatcher::Start()
{
    if (m_thread.joinable() || !m_hStop)
    {
        return S_OK;
    }
    if (!GetRCBoolW(L"LSThemeWatch", TRUE)) // TRUE = "the key is there and not false"
    {
        return S_OK;
    }

    wchar_t folder[MAX_PATH] = { 0 };
    if (!LSGetLitestepPathW(folder, _countof(folder)) || !folder[0])
    {
        return S_OK;
    }
    wchar_t theme[MAX_PATH] = { 0 };
    GetRCStringW(L"ThemeName", theme, L"", _countof(theme));
    int quiet = GetRCIntW(L"LSThemeWatchDelay", 300);
    quiet = (std::max)(50, (std::min)(quiet, 10000));

    ResetEvent(m_hStop);
    m_thread = std::thread(&ThemeWatcher::ThreadProc, this, std::wstring(folder),
        std::wstring(theme), DWORD(quiet), GetLitestepWnd());
    return S_OK;
}


HRESULT ThemeWatcher::Stop()
{
    if (m_thread.joinable())
    {
        SetEvent(m_hStop);
        m_thread.join();
    }
    return S_OK;
}


HRESULT ThemeWatcher::Recycle()
{
    // The setting, the theme or the delay may have changed.
    Stop();
    return Start();
}


void ThemeWatcher::ThreadProc(std::wstring folder, std::wstring theme, DWORD quietMs, HWND target)
{
    HANDLE hDir = CreateFileW(folder.c_str(), FILE_LIST_DIRECTORY,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
        FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OVERLAPPED, nullptr);
    if (hDir == INVALID_HANDLE_VALUE)
    {
        return;
    }

    OVERLAPPED overlapped = { 0 };
    overlapped.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    std::vector<BYTE> buffer(64 * 1024);
    const DWORD filter = FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_LAST_WRITE |
        FILE_NOTIFY_CHANGE_SIZE;
    ULONGLONG lastChange = 0; // tick of the last change that matters; 0 = none pending

    bool reading = overlapped.hEvent != nullptr &&
        ReadDirectoryChangesW(hDir, buffer.data(), DWORD(buffer.size()), TRUE, filter,
            nullptr, &overlapped, nullptr) != FALSE;

    while (reading)
    {
        long long wait = ThemeWatchLogic::WaitBeforeReload(GetTickCount64(), lastChange, quietMs);
        if (wait == 0)
        {
            // Quiet for long enough. This thread is stopped and started again by the
            // recycle it asks for (Recycle()), so it keeps watching meanwhile and a save
            // during the recycle is not lost.
            lastChange = 0;
            PostMessageW(target, LM_RECYCLE, LR_RECYCLE, QuietRecycle);
            continue;
        }

        HANDLE handles[2] = { m_hStop, overlapped.hEvent };
        DWORD result = WaitForMultipleObjects(2, handles, FALSE, wait < 0 ? INFINITE : DWORD(wait));
        if (result == WAIT_OBJECT_0)
        {
            break; // stop
        }
        if (result == WAIT_TIMEOUT)
        {
            continue; // the quiet time is over: the top of the loop posts the recycle
        }
        if (result != WAIT_OBJECT_0 + 1)
        {
            break;
        }

        DWORD bytes = 0;
        if (!GetOverlappedResult(hDir, &overlapped, &bytes, FALSE))
        {
            break;
        }
        if (bytes == 0)
        {
            // The buffer overflowed (a deploy copying hundreds of files): something
            // changed and we do not know what. Reload.
            lastChange = GetTickCount64();
        }
        for (DWORD offset = 0; bytes != 0;)
        {
            const FILE_NOTIFY_INFORMATION *info =
                reinterpret_cast<const FILE_NOTIFY_INFORMATION*>(buffer.data() + offset);
            std::wstring name(info->FileName, info->FileNameLength / sizeof(wchar_t));
            if (ThemeWatchLogic::Matters(name, theme))
            {
                lastChange = GetTickCount64();
            }
            if (info->NextEntryOffset == 0)
            {
                break;
            }
            offset += info->NextEntryOffset;
        }

        ResetEvent(overlapped.hEvent);
        reading = ReadDirectoryChangesW(hDir, buffer.data(), DWORD(buffer.size()), TRUE,
            filter, nullptr, &overlapped, nullptr) != FALSE;
    }

    // A read may still be pending: cancel it and wait for it before the buffer goes away.
    CancelIo(hDir);
    if (overlapped.hEvent)
    {
        DWORD ignored = 0;
        GetOverlappedResult(hDir, &overlapped, &ignored, TRUE);
        CloseHandle(overlapped.hEvent);
    }
    CloseHandle(hDir);
}
