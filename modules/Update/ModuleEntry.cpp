//-------------------------------------------------------------------------------------------------
// /Update/ModuleEntry.cpp
// The nModules Project
//
// nUpdate: finds out when a new version of LiteStep TNG is published (a GitHub release, made by
// pushing a tag v<version>), tells the user with a box of nNotify and, when they click it,
// downloads the installer, checks it against the release's SHA256SUMS.txt and runs it. The
// installer (started with /LSUPDATE=1) closes LiteStep without handing the session to Explorer,
// replaces the files and starts LiteStep again.
//
// What it works with:
//   version.txt next to litestep.exe (written by tools\package.ps1): "version=" and "repo=".
//     A copy without it (built from the repo, like a development run folder) is never checked
//     automatically; !UpdateCheck says so.
//   Only a copy installed by the installer is updated by itself: its folder must be the one the
//     installer recorded (HKCU ...\Uninstall\{6F0B3C2E-...}_is1, InstallLocation). A copy
//     unpacked from the zip is told about the new version and the click opens the release page.
//
// RC settings:
//   UpdateAutoCheck true          look for a new version on its own
//   UpdateCheckHours 6            how often (hours, at least 1); kept across recycles
//   UpdateFirstCheckDelay 120     seconds after loading before the first look
//   UpdateRemindHours 24          the same version is announced again after this long
//   UpdateRepo "owner/name"       another repository than the one in version.txt
// Texts (config\texts.rc gives them in the session's language; "%v" is the version, or the
// reason in UpdateFailedText):
//   UpdateTitleText, UpdateAvailableText, UpdateAvailableManualText, UpdateDownloadingText,
//   UpdateInstallingText, UpdateUpToDateText, UpdateFailedText, UpdateCheckFailedText,
//   UpdateDevelopmentText
//
// Bangs: !UpdateCheck (look now and always answer), !UpdateInstall (download and install the
//        new version), !UpdateOpenPage (the release's page in the browser)
// Text:  [LiteStepVersion]
//
// Needs Notify.dll for the boxes (!NotifyShow); without it the bangs still work but nothing is
// shown.
//-------------------------------------------------------------------------------------------------
#include "../ModuleKit/LiteStep.h"
#include "../ModuleKit/LSModule.hpp"
#include "../ModuleKit/Settings.hpp"
#include "../CoreCom/Core.h"
#include "../Utilities/ThreadStop.h"

#include "Net.hpp"
#include "UpdateLogic.h"
#include "Version.h"

#include <atomic>
#include <ctime>
#include <memory>
#include <string>
#include <thread>
#include <strsafe.h>

// The LSModule class.
LSModule gLSModule(TEXT(MODULE_NAME), TEXT(MODULE_AUTHOR), MakeVersion(MODULE_VERSION));

// The messages we want from the core.
static UINT gLSMessages[] = { LM_GETREVID, LM_REFRESH, 0 };

// Above LiteStep's LM_ messages (which start at WM_APP) and the other modules' own.
#define WM_UPDATE_CHECKED    (WM_APP + 0x3B01) // lParam = CheckResult*
#define WM_UPDATE_DOWNLOADED (WM_APP + 0x3B02) // lParam = DownloadResult*

namespace {
  const UINT_PTR kCheckTimer = 1;
  const wchar_t kRegistryKey[] = L"Software\\LiteStepTNG\\Update";
  const wchar_t kUninstallKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\{6F0B3C2E-8D41-4E7A-9C55-2B7A1E4D9F30}_is1";
  const char kDefaultRepo[] = "madkoding/LitestepTNG";
  const wchar_t kNotifyKey[] = L"nUpdate"; // one box at a time: each replaces the last

  // Settings.
  bool sAutoCheck = true;
  long long sCheckSeconds = 6 * 3600, sFirstDelay = 120, sRemindSeconds = 24 * 3600;
  std::string sRepoSetting;
  std::wstring sTitle, sAvailable, sAvailableManual, sDownloading, sInstallingText, sUpToDate,
    sFailed, sCheckFailed, sDevelopment;

  // What this copy is.
  UpdateLogic::Stamp sStamp;
  std::wstring sDir;        // the run folder, with a trailing backslash
  bool sInstalled = false;  // installed by the installer, in this folder

  // The newest release found newer than this copy.
  UpdateLogic::Release sPending;

  // One job at a time on the worker.
  std::thread sWorker;
  std::atomic<bool> sBusy(false), sCancel(false);
  bool sInstalling = false; // the setup was started: LiteStep is about to be closed by it

  struct CheckResult {
    bool manual = false, ok = false;
    std::wstring error;
    UpdateLogic::Release release;
  };
  struct DownloadResult {
    bool ok = false;
    std::wstring error, setup;
  };


  long long Now() {
    return (long long)std::time(nullptr);
  }

  std::wstring Text(LPCWSTR key, LPCWSTR fallback) {
    WCHAR value[MAX_LINE_LENGTH];
    Settings(L"Update").GetString(key, value, _countof(value), fallback);
    return value;
  }

  long long ReadQword(LPCWSTR name) {
    ULONGLONG value = 0;
    DWORD size = sizeof(value);
    if (RegGetValueW(HKEY_CURRENT_USER, kRegistryKey, name, RRF_RT_REG_QWORD, nullptr, &value, &size) != ERROR_SUCCESS) {
      return 0;
    }
    return (long long)value;
  }

  void WriteQword(LPCWSTR name, long long value) {
    ULONGLONG data = (ULONGLONG)value;
    RegSetKeyValueW(HKEY_CURRENT_USER, kRegistryKey, name, REG_QWORD, &data, sizeof(data));
  }

  std::wstring ReadString(HKEY root, LPCWSTR key, LPCWSTR name) {
    WCHAR value[MAX_PATH * 2] = L"";
    DWORD size = sizeof(value);
    if (RegGetValueW(root, key, name, RRF_RT_REG_SZ, nullptr, value, &size) != ERROR_SUCCESS) {
      return std::wstring();
    }
    return value;
  }

  // A folder as a full path with one trailing backslash, for comparing two of them.
  std::wstring NormalFolder(const std::wstring &folder) {
    if (folder.empty()) return folder;
    WCHAR full[MAX_PATH * 2];
    std::wstring out = GetFullPathNameW(folder.c_str(), _countof(full), full, nullptr) ? full : folder;
    while (!out.empty() && (out.back() == L'\\' || out.back() == L'/')) out.pop_back();
    return out + L"\\";
  }

  std::string Repo() {
    const std::string candidates[] = { sRepoSetting, sStamp.repo, kDefaultRepo };
    for (const std::string &candidate : candidates) {
      const std::string repo = UpdateLogic::RepoFromUrl(candidate);
      if (!repo.empty()) return repo;
    }
    return kDefaultRepo;
  }

  // A box of nNotify (!NotifyShow), replacing the last one of this module. A click runs
  // `command` ("" = it only closes).
  void ShowBox(const std::wstring &text, LPCWSTR command) {
    auto clean = [] (std::wstring value) {
      for (wchar_t &c : value) {
        if (c == L'"') c = L'\'';
      }
      return value;
    };
    std::wstring bang = L"!NotifyShow \"LiteStep\" \"" + clean(sTitle) + L"\" \"" + clean(text) + L"\" \"" +
      (command ? command : L"") + L"\" \"" + kNotifyKey + L"\"";
    LiteStep::LSExecute(nullptr, bang.c_str(), SW_SHOWNORMAL);
  }

  void LoadSettings() {
    Settings settings(L"Update");
    sAutoCheck = settings.GetBool(L"AutoCheck", true);
    sCheckSeconds = (long long)(std::max)(1, settings.GetInt(L"CheckHours", 6)) * 3600;
    sFirstDelay = (std::max)(10, settings.GetInt(L"FirstCheckDelay", 120));
    sRemindSeconds = (long long)(std::max)(1, settings.GetInt(L"RemindHours", 24)) * 3600;
    WCHAR repo[256];
    settings.GetString(L"Repo", repo, _countof(repo), L"");
    sRepoSetting = Net::Narrow(repo);

    sTitle = Text(L"TitleText", L"LiteStep");
    sAvailable = Text(L"AvailableText", L"LiteStep %v is available. Click to install it; LiteStep restarts.");
    sAvailableManual = Text(L"AvailableManualText", L"LiteStep %v is available. Click to open its download page.");
    sDownloading = Text(L"DownloadingText", L"Downloading LiteStep %v...");
    sInstallingText = Text(L"InstallingText", L"Installing LiteStep %v. LiteStep restarts in a moment.");
    sUpToDate = Text(L"UpToDateText", L"LiteStep %v is up to date.");
    sFailed = Text(L"FailedText", L"The update failed: %v. Click to open the download page.");
    sCheckFailed = Text(L"CheckFailedText", L"Could not look for updates: %v");
    sDevelopment = Text(L"DevelopmentText", L"A development copy (no version.txt): it is not updated.");

    // What this copy is: the stamp next to litestep.exe, and whether the installer put it here.
    WCHAR dir[MAX_PATH] = L"";
    LiteStep::LSGetLitestepPathW(dir, _countof(dir));
    sDir = NormalFolder(dir);
    sStamp = UpdateLogic::Stamp();
    HANDLE file = CreateFileW((sDir + L"version.txt").c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (file != INVALID_HANDLE_VALUE) {
      char buffer[1024];
      DWORD read = 0;
      if (ReadFile(file, buffer, sizeof(buffer) - 1, &read, nullptr)) {
        sStamp = UpdateLogic::ParseStamp(std::string(buffer, read));
      }
      CloseHandle(file);
    }
    const std::wstring installed = ReadString(HKEY_CURRENT_USER, kUninstallKey, L"InstallLocation");
    sInstalled = !installed.empty() && _wcsicmp(NormalFolder(installed).c_str(), sDir.c_str()) == 0;
  }

  void Schedule() {
    const HWND window = gLSModule.GetMessageWindow();
    KillTimer(window, kCheckTimer);
    if (!sAutoCheck || sStamp.version.empty()) {
      return;
    }
    const long long delay = UpdateLogic::NextCheckDelay(ReadQword(L"LastCheck"), Now(), sCheckSeconds, sFirstDelay);
    // SetTimer takes at most USER_TIMER_MAXIMUM ms (24.8 days): a longer wait is done in steps.
    const long long ms = delay * 1000;
    SetTimer(window, kCheckTimer, UINT(ms < USER_TIMER_MAXIMUM ? ms : USER_TIMER_MAXIMUM), nullptr);
  }

  // Starts `job` on the worker unless one is running. The worker posts its result to the
  // module's window; a result that cannot be posted (the module is going) is dropped.
  template <class Job>
  bool StartJob(Job job) {
    if (sBusy) {
      return false;
    }
    if (sWorker.joinable()) {
      sWorker.join(); // the last job has posted its result: it is over
    }
    sBusy = true;
    sCancel = false;
    sWorker = std::thread([job] () {
      job();
      sBusy = false;
    });
    return true;
  }

  void StartCheck(bool manual) {
    if (sInstalling) {
      return;
    }
    if (sStamp.version.empty()) {
      if (manual) {
        ShowBox(sDevelopment, L"!UpdateOpenPage");
      }
      return;
    }
    const std::wstring url = Net::Widen("https://api.github.com/repos/" + Repo() + "/releases/latest");
    const HWND window = gLSModule.GetMessageWindow();
    StartJob([url, window, manual] () {
      std::unique_ptr<CheckResult> result(new CheckResult());
      result->manual = manual;
      std::string body;
      DWORD status = 0;
      if (Net::Get(url, L"application/vnd.github+json", 1024 * 1024, body, status, result->error, sCancel)) {
        result->release = UpdateLogic::ParseRelease(body);
        result->ok = result->release.valid;
        if (!result->ok) {
          result->error = L"unexpected answer";
        }
      } else if (status == 404) {
        result->error = L"no release published";
      }
      if (PostMessage(window, WM_UPDATE_CHECKED, 0, (LPARAM)result.get())) {
        result.release();
      }
    });
  }

  void OnChecked(const CheckResult &result) {
    WriteQword(L"LastCheck", Now());
    Schedule();

    if (!result.ok) {
      if (result.manual) {
        ShowBox(UpdateLogic::Fill(sCheckFailed, result.error), L"!UpdateOpenPage");
      }
      return;
    }

    const UpdateLogic::Release &release = result.release;
    if (release.draft || release.prerelease || !UpdateLogic::IsNewer(release.version, sStamp.version)) {
      if (result.manual) {
        ShowBox(UpdateLogic::Fill(sUpToDate, Net::Widen(sStamp.version)), L"");
      }
      return;
    }

    sPending = release;
    const std::wstring notified = ReadString(HKEY_CURRENT_USER, kRegistryKey, L"NotifiedVersion");
    if (!result.manual && !UpdateLogic::ShouldNotify(Net::Narrow(notified), ReadQword(L"NotifiedAt"),
          release.version, Now(), sRemindSeconds)) {
      return;
    }
    const std::wstring version = Net::Widen(release.version);
    RegSetKeyValueW(HKEY_CURRENT_USER, kRegistryKey, L"NotifiedVersion", REG_SZ, version.c_str(),
      DWORD((version.size() + 1) * sizeof(wchar_t)));
    WriteQword(L"NotifiedAt", Now());

    const bool canInstall = sInstalled && !release.setupUrl.empty() && !release.sumsUrl.empty();
    ShowBox(UpdateLogic::Fill(canInstall ? sAvailable : sAvailableManual, version),
      canInstall ? L"!UpdateInstall" : L"!UpdateOpenPage");
  }

  void OpenPage() {
    std::string page = sPending.valid ? sPending.page : std::string();
    if (page.compare(0, 8, "https://") != 0) {
      page = "https://github.com/" + Repo() + "/releases/latest";
    }
    LiteStep::LSExecute(nullptr, Net::Widen(page).c_str(), SW_SHOWNORMAL);
  }

  void StartInstall() {
    if (sInstalling) {
      return;
    }
    if (!sPending.valid) {
      StartCheck(true); // nothing known yet: look, and the box offers the install
      return;
    }
    if (!sInstalled || sPending.setupUrl.empty() || sPending.sumsUrl.empty()) {
      OpenPage();
      return;
    }

    // %TEMP%\LiteStepTNG-update\<setup name>
    WCHAR temp[MAX_PATH] = L"";
    GetTempPathW(_countof(temp), temp);
    const std::wstring folder = std::wstring(temp) + L"LiteStepTNG-update\\";
    CreateDirectoryW(folder.c_str(), nullptr);
    const std::wstring setup = folder + Net::Widen(sPending.setupName);
    const std::wstring sumsUrl = Net::Widen(sPending.sumsUrl), setupUrl = Net::Widen(sPending.setupUrl);
    const std::string setupName = sPending.setupName;
    const HWND window = gLSModule.GetMessageWindow();

    const bool started = StartJob([=] () {
      std::unique_ptr<DownloadResult> result(new DownloadResult());
      result->setup = setup;
      std::string sums, hash;
      DWORD status = 0;
      if (!Net::Get(sumsUrl, nullptr, 64 * 1024, sums, status, result->error, sCancel)) {
        result->error = L"SHA256SUMS.txt: " + result->error;
      } else {
        const std::string expected = UpdateLogic::FindSha256(sums, setupName);
        if (expected.empty()) {
          result->error = L"SHA256SUMS.txt does not list the installer";
        } else if (Net::Download(setupUrl, setup, 512 * 1024 * 1024, hash, result->error, sCancel)) {
          if (hash == expected) {
            result->ok = true;
          } else {
            DeleteFileW(setup.c_str());
            result->error = L"the download does not match its checksum";
          }
        }
      }
      if (PostMessage(window, WM_UPDATE_DOWNLOADED, 0, (LPARAM)result.get())) {
        result.release();
      }
    });
    if (started) {
      ShowBox(UpdateLogic::Fill(sDownloading, Net::Widen(sPending.version)), L"");
    }
  }

  void OnDownloaded(const DownloadResult &result) {
    const std::wstring version = Net::Widen(sPending.version);
    if (!result.ok) {
      ShowBox(UpdateLogic::Fill(sFailed, result.error), L"!UpdateOpenPage");
      return;
    }

    // The installer closes LiteStep ("!Quit keepshell"), installs over this folder (the one it
    // recorded) keeping the user's choices, and starts LiteStep again.
    const std::wstring folder = result.setup.substr(0, result.setup.find_last_of(L'\\') + 1);
    std::wstring command = L"\"" + result.setup + L"\" /VERYSILENT /SUPPRESSMSGBOXES /NORESTART /NOCANCEL /LSUPDATE=1 /LOG=\"" +
      folder + L"setup.log\"";
    STARTUPINFOW startup = { sizeof(startup) };
    PROCESS_INFORMATION process = {};
    if (!CreateProcessW(nullptr, &command[0], nullptr, nullptr, FALSE, 0, nullptr, folder.c_str(), &startup, &process)) {
      WCHAR reason[64];
      StringCchPrintfW(reason, _countof(reason), L"the installer did not start (%lu)", GetLastError());
      ShowBox(UpdateLogic::Fill(sFailed, reason), L"!UpdateOpenPage");
      return;
    }
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    sInstalling = true;
    KillTimer(gLSModule.GetMessageWindow(), kCheckTimer);
    ShowBox(UpdateLogic::Fill(sInstallingText, version), L"");
  }

  size_t __cdecl VersionText(LPCWSTR, UCHAR, LPWSTR *, LPWSTR dest, size_t cchDest) {
    const std::wstring version = sStamp.version.empty() ? std::wstring(L"dev") : Net::Widen(sStamp.version);
    StringCchCopyW(dest, cchDest, version.c_str());
    return wcslen(dest);
  }
}


/// <summary>
/// Called by the LiteStep core when this module is loaded.
/// </summary>
EXPORT_CDECL(int) initModuleW(HWND parent, HINSTANCE instance, LPCWSTR /* path */) {
  if (!gLSModule.Initialize(parent, instance)) {
    return 1;
  }
  if (!gLSModule.ConnectToCore(MakeVersion(CORE_VERSION))) {
    return 1;
  }

  LoadSettings();
  LiteStep::AddBangCommand(L"!UpdateCheck", [] (HWND, LPCWSTR) { StartCheck(true); });
  LiteStep::AddBangCommand(L"!UpdateInstall", [] (HWND, LPCWSTR) { StartInstall(); });
  LiteStep::AddBangCommand(L"!UpdateOpenPage", [] (HWND, LPCWSTR) { OpenPage(); });
  nCore::System::RegisterDynamicTextFunction(L"LiteStepVersion", 0, VersionText, false);
  Schedule();
  return 0;
}


/// <summary>
/// Handles the main window's messages.
/// </summary>
LRESULT WINAPI LSMessageHandler(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
  using LiteStep::GetLitestepWnd;

  switch (message) {
  case WM_CREATE:
    SendMessage(GetLitestepWnd(), LM_REGISTERMESSAGE, (WPARAM)window, (LPARAM)gLSMessages);
    return 0;

  case WM_DESTROY:
    SendMessage(GetLitestepWnd(), LM_UNREGISTERMESSAGE, (WPARAM)window, (LPARAM)gLSMessages);
    return 0;

  case WM_TIMER:
    if (wParam == kCheckTimer) {
      KillTimer(window, kCheckTimer);
      if (UpdateLogic::CheckIsDue(ReadQword(L"LastCheck"), Now(), sCheckSeconds)) {
        StartCheck(false); // reschedules when its answer arrives
      } else {
        Schedule(); // one step of a longer wait, or a manual check moved the time
      }
    }
    return 0;

  case WM_UPDATE_CHECKED:
    {
      std::unique_ptr<CheckResult> result((CheckResult*)lParam);
      OnChecked(*result);
    }
    return 0;

  case WM_UPDATE_DOWNLOADED:
    {
      std::unique_ptr<DownloadResult> result((DownloadResult*)lParam);
      OnDownloaded(*result);
    }
    return 0;

  case LM_REFRESH:
    LoadSettings();
    Schedule();
    return 0;
  }
  return DefWindowProc(window, message, wParam, lParam);
}


/// <summary>
/// Called by the LiteStep core when this module is about to be unloaded.
/// </summary>
EXPORT_CDECL(void) quitModule(HINSTANCE /* instance */) {
  KillTimer(gLSModule.GetMessageWindow(), kCheckTimer);
  LiteStep::RemoveBangCommand(L"!UpdateCheck");
  LiteStep::RemoveBangCommand(L"!UpdateInstall");
  LiteStep::RemoveBangCommand(L"!UpdateOpenPage");
  nCore::System::UnRegisterDynamicTextFunction(L"LiteStepVersion", 0);
  // A download in progress stops at its next read; one stuck in the network is left to end
  // by itself (WinHTTP's timeouts) with this DLL pinned.
  sCancel = true;
  ThreadStop::JoinOrAbandon(sWorker, 3000, (const void*)&StartCheck);
  sBusy = false;
  gLSModule.DeInitalize();
}
