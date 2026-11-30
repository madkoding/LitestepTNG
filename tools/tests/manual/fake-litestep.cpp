// A stand-in for litestep.exe, for update-installer.ps1: it writes what it is asked to do into
// fake-litestep.log next to itself. Started without arguments it "runs" until another copy is
// started with a bang (as the installer does with "!Quit" or "!Quit keepshell"), which only
// writes its arguments and wakes the running one, which then exits.
#include <windows.h>

#include <cstdio>
#include <cstdlib>
#include <string>

// Built twice by the test (/DFAKE_V=1 and 2), so the log shows which files an update left.
#ifndef FAKE_V
#define FAKE_V 0
#endif

int WINAPI wWinMain(HINSTANCE, HINSTANCE, LPWSTR, int) {
  wchar_t log[MAX_PATH];
  GetModuleFileNameW(nullptr, log, MAX_PATH);
  wcscpy_s(wcsrchr(log, L'\\') + 1, MAX_PATH - (wcsrchr(log, L'\\') + 1 - log), L"fake-litestep.log");
  // Several copies write at once: retry while another one has the file open.
  auto write = [&log] (const std::wstring &line) {
    for (int attempt = 0; attempt < 50; ++attempt) {
      FILE *file = _wfsopen(log, L"a", _SH_DENYWR);
      if (file) {
        fwprintf(file, L"%ls\n", line.c_str());
        fclose(file);
        return;
      }
      Sleep(20);
    }
  };
  if (GetEnvironmentVariableW(L"FAKE_LITESTEP_TRACE", nullptr, 0)) {
    wchar_t tag[64];
    swprintf_s(tag, L"[pid %lu, %llu ms] ", GetCurrentProcessId(), GetTickCount64());
    const std::wstring prefix = tag;
    write(prefix + GetCommandLineW());
  }

  std::wstring args;
  for (int i = 1; i < __argc; ++i) {
    if (i > 1) args += L' ';
    args += __wargv[i];
  }
  // Auto-reset: one bang wakes one running copy.
  HANDLE quit = CreateEventW(nullptr, FALSE, FALSE, L"Local\\LiteStepTNG-fake-litestep-quit");
  if (!args.empty()) {
    write(L"bang: " + args);
    SetEvent(quit);
    return 0;
  }
  write(L"start v" + std::to_wstring(FAKE_V));
  const DWORD error = quit ? 0 : GetLastError();
  const DWORD result = WaitForSingleObject(quit, 5 * 60 * 1000);
  if (result != WAIT_OBJECT_0) {
    wchar_t why[96];
    swprintf_s(why, L"wait ended with %lu (event error %lu, wait error %lu)", result, error, GetLastError());
    write(why);
  }
  write(L"quit");
  return 0;
}
