//-------------------------------------------------------------------------------------------------
// /Launcher/AppIndex.cpp
// The nModules Project
//
// The launcher's worker thread: the list of programs and their icons.
// The programs: the shell's Applications folder, the Start Menu shortcuts it leaves out, and
// the run folder's favorites\ and games\.
//-------------------------------------------------------------------------------------------------
#include "../ModuleKit/LiteStep.h"

#include "AppIndex.hpp"
#include "LauncherLogic.h"
#include "Messages.h"

#include "../Utilities/ThreadStop.h"

#include <atomic>
#include <condition_variable>
#include <mutex>
#include <set>
#include <thread>

#include <shellapi.h>
#include <ShlObj.h>
#include <Shlwapi.h>
#pragma comment(lib, "shlwapi.lib")

namespace {
  const WCHAR sUsageKey[] = L"Software\\LiteStepTNG\\Launcher\\Usage";
  const WCHAR sAppsPrefix[] = L"shell:AppsFolder\\";

  std::thread sWorker;
  std::atomic<bool> sRun(false);
  HWND sNotify = nullptr;

  std::mutex sMutex;
  std::condition_variable sWake;
  // Guarded by sMutex.
  bool sScanWanted = false;
  bool sScanning = false;
  std::vector<std::pair<LPARAM, std::wstring>> sIconQueue;
  int sIconPixels = 16;
  std::vector<AppEntry> sResult;
  LPARAM sResultGeneration = 0;
  ULONGLONG sLastScan = 0;


  /// Every installed application, classic and packaged: the shell's Applications folder.
  /// The same walk as Popup's ContentLoader (ReadApps), without the icons.
  void ReadApps(std::vector<AppEntry> &entries) {
    PIDLIST_ABSOLUTE folderId = nullptr;
    IShellFolder *desktop = nullptr, *folder = nullptr;
    if (FAILED(SHGetKnownFolderIDList(FOLDERID_AppsFolder, 0, nullptr, &folderId)) || folderId == nullptr) {
      return;
    }
    if (SUCCEEDED(SHGetDesktopFolder(&desktop))) {
      if (SUCCEEDED(desktop->BindToObject(folderId, nullptr, IID_IShellFolder, reinterpret_cast<LPVOID*>(&folder)))) {
        IEnumIDList *enumerator = nullptr;
        if (folder->EnumObjects(nullptr, SHCONTF_NONFOLDERS, &enumerator) == S_OK) {
          PITEMID_CHILD child = nullptr;
          while (sRun && enumerator->Next(1, &child, nullptr) == S_OK) {
            STRRET ret;
            LPWSTR name = nullptr, parsing = nullptr;
            if (SUCCEEDED(folder->GetDisplayNameOf(child, SHGDN_NORMAL, &ret)) &&
                SUCCEEDED(StrRetToStrW(&ret, child, &name)) &&
                SUCCEEDED(folder->GetDisplayNameOf(child, SHGDN_FORPARSING, &ret)) &&
                SUCCEEDED(StrRetToStrW(&ret, child, &parsing)) && name[0] != L'\0') {
              AppEntry entry;
              entry.name = name;
              entry.target = std::wstring(sAppsPrefix) + parsing;
              entry.usageKey = parsing;
              entry.launches = 0;
              entries.push_back(std::move(entry));
            }
            CoTaskMemFree(parsing);
            CoTaskMemFree(name);
            CoTaskMemFree(child);
          }
          enumerator->Release();
        }
        folder->Release();
      }
      desktop->Release();
    }
    CoTaskMemFree(folderId);
  }


  /// The files directly in a folder of the run folder (favorites\, games\). A file whose name
  /// is already known is left out: the favourites start as a copy of the taskbar pins.
  void ReadFolder(LPCWSTR subfolder, std::set<std::wstring> &known, std::vector<AppEntry> &entries) {
    WCHAR folder[MAX_PATH], pattern[MAX_PATH];
    if (!LiteStep::LSGetLitestepPathW(folder, _countof(folder))) {
      return;
    }
    PathAddBackslashW(folder);
    if (!PathAppendW(folder, subfolder) || !PathCombineW(pattern, folder, L"*")) {
      return;
    }

    WIN32_FIND_DATAW found;
    HANDLE search = FindFirstFileW(pattern, &found);
    if (search == INVALID_HANDLE_VALUE) {
      return;
    }
    do {
      if ((found.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM)) != 0) {
        continue;
      }
      WCHAR path[MAX_PATH], name[MAX_PATH];
      if (!PathCombineW(path, folder, found.cFileName) ||
          wcscpy_s(name, found.cFileName) != 0) {
        continue;
      }
      PathRemoveExtensionW(name);
      if (name[0] == L'\0' || !known.insert(LauncherLogic::Normalize(name)).second) {
        continue;
      }
      AppEntry entry;
      entry.name = name;
      entry.target = path;
      entry.usageKey = path;
      entry.launches = 0;
      entries.push_back(std::move(entry));
    } while (sRun && FindNextFileW(search, &found));
    FindClose(search);
  }


  /// The shortcuts of a Start Menu folder and its subfolders that the Applications folder
  /// left out (it skips some: a shortcut whose program asked not to be listed, for one).
  /// Compared by the name the shell shows, which is what the Applications folder uses too:
  /// the file is "Character Map.lnk" where the shell says "Mapa de caracteres".
  void ReadStartMenu(const std::wstring &folder, const std::wstring &skip, std::set<std::wstring> &known,
      std::vector<AppEntry> &entries, int depth) {
    WIN32_FIND_DATAW found;
    HANDLE search = FindFirstFileW((folder + L"\\*").c_str(), &found);
    if (search == INVALID_HANDLE_VALUE) {
      return;
    }
    do {
      const std::wstring path = folder + L"\\" + found.cFileName;
      if ((found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0) {
        // Not what starts with the session, and not without end through a link to a folder.
        if (found.cFileName[0] != L'.' && depth < 8 && _wcsicmp(path.c_str(), skip.c_str()) != 0 &&
            (found.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) == 0) {
          ReadStartMenu(path, skip, known, entries, depth + 1);
        }
        continue;
      }
      LPCWSTR extension = PathFindExtensionW(found.cFileName);
      if (_wcsicmp(extension, L".lnk") != 0 && _wcsicmp(extension, L".url") != 0) {
        continue;
      }
      SHFILEINFOW info = { 0 };
      if (!SHGetFileInfoW(path.c_str(), 0, &info, sizeof(info), SHGFI_DISPLAYNAME) ||
          info.szDisplayName[0] == L'\0' || !known.insert(LauncherLogic::Normalize(info.szDisplayName)).second) {
        continue;
      }
      AppEntry entry;
      entry.name = info.szDisplayName;
      entry.target = path;
      entry.usageKey = path;
      entry.launches = 0;
      entries.push_back(std::move(entry));
    } while (sRun && FindNextFileW(search, &found));
    FindClose(search);
  }


  void ReadStartMenus(std::set<std::wstring> &known, std::vector<AppEntry> &entries) {
    const KNOWNFOLDERID *menus[] = { &FOLDERID_Programs, &FOLDERID_CommonPrograms };
    const KNOWNFOLDERID *startups[] = { &FOLDERID_Startup, &FOLDERID_CommonStartup };
    for (int i = 0; i < 2; ++i) {
      LPWSTR menu = nullptr, startup = nullptr;
      if (SUCCEEDED(SHGetKnownFolderPath(*menus[i], 0, nullptr, &menu))) {
        SHGetKnownFolderPath(*startups[i], 0, nullptr, &startup);
        ReadStartMenu(menu, startup != nullptr ? startup : L"", known, entries, 0);
      }
      CoTaskMemFree(startup);
      CoTaskMemFree(menu);
    }
  }


  void ReadLaunchCounts(std::vector<AppEntry> &entries) {
    HKEY key;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, sUsageKey, 0, KEY_QUERY_VALUE, &key) != ERROR_SUCCESS) {
      return;
    }
    for (AppEntry &entry : entries) {
      DWORD count = 0, size = sizeof(count), type = 0;
      if (RegQueryValueExW(key, entry.usageKey.c_str(), nullptr, &type, reinterpret_cast<LPBYTE>(&count),
          &size) == ERROR_SUCCESS && type == REG_DWORD) {
        entry.launches = count;
      }
    }
    RegCloseKey(key);
  }


  void Scan() {
    std::vector<AppEntry> entries;
    ReadApps(entries);

    std::set<std::wstring> known;
    for (const AppEntry &entry : entries) {
      known.insert(LauncherLogic::Normalize(entry.name));
    }
    ReadStartMenus(known, entries);
    ReadFolder(L"favorites", known, entries);
    ReadFolder(L"games", known, entries);
    ReadLaunchCounts(entries);

    LPARAM generation;
    {
      std::lock_guard<std::mutex> lock(sMutex);
      sResult = std::move(entries);
      generation = ++sResultGeneration;
      sLastScan = GetTickCount64();
    }
    if (sRun) {
      PostMessageW(sNotify, WM_LAUNCHER_INDEX, 0, generation);
    }
  }


  HICON ExtractTargetIcon(const std::wstring &target, int pixels) {
    const UINT size = pixels > 20 ? SHGFI_LARGEICON : SHGFI_SMALLICON;
    SHFILEINFOW info = { 0 };
    if (target.compare(0, _countof(sAppsPrefix) - 1, sAppsPrefix) == 0) {
      PIDLIST_ABSOLUTE item = nullptr;
      if (FAILED(SHParseDisplayName(target.c_str(), nullptr, &item, 0, nullptr)) || item == nullptr) {
        return nullptr;
      }
      SHGetFileInfoW(reinterpret_cast<LPCWSTR>(item), 0, &info, sizeof(info), SHGFI_PIDL | SHGFI_ICON | size);
      ILFree(item);
    } else {
      SHGetFileInfoW(target.c_str(), 0, &info, sizeof(info), SHGFI_ICON | size);
    }
    return info.hIcon;
  }


  void WorkerLoop() {
    const HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

    while (sRun) {
      bool scan = false;
      std::pair<LPARAM, std::wstring> icon;
      int pixels = 16;
      bool haveIcon = false;
      {
        std::unique_lock<std::mutex> lock(sMutex);
        sWake.wait(lock, [] { return !sRun || sScanWanted || !sIconQueue.empty(); });
        if (!sRun) {
          break;
        }
        if (sScanWanted) {
          sScanWanted = false;
          sScanning = true;
          scan = true;
        } else {
          icon = std::move(sIconQueue.front());
          sIconQueue.erase(sIconQueue.begin());
          pixels = sIconPixels;
          haveIcon = true;
        }
      }

      if (scan) {
        Scan();
        std::lock_guard<std::mutex> lock(sMutex);
        sScanning = false;
      } else if (haveIcon) {
        HICON extracted = ExtractTargetIcon(icon.second, pixels);
        if (extracted != nullptr) {
          if (!sRun || !PostMessageW(sNotify, WM_LAUNCHER_ICON, WPARAM(extracted), icon.first)) {
            DestroyIcon(extracted);
          }
        }
      }
    }

    if (SUCCEEDED(com)) {
      CoUninitialize();
    }
  }
}


void AppIndex::Start(HWND notify) {
  if (sRun) {
    return;
  }
  sNotify = notify;
  sRun = true;
  sWorker = std::thread(WorkerLoop);
}


void AppIndex::Stop() {
  if (!sRun) {
    return;
  }
  {
    std::lock_guard<std::mutex> lock(sMutex);
    sRun = false;
    sScanWanted = false;
    sIconQueue.clear();
  }
  sWake.notify_all();
  // A shell folder of another program (a network drive, a slow shell extension) can keep the
  // worker busy: the shell's UI thread does not wait for it for ever.
  ThreadStop::JoinOrAbandon(sWorker, 1500, &sRun);
}


void AppIndex::RequestScan() {
  {
    std::lock_guard<std::mutex> lock(sMutex);
    if (sScanning || sScanWanted) {
      return;
    }
    sScanWanted = true;
  }
  sWake.notify_all();
}


bool AppIndex::TakeResult(LPARAM generation, std::vector<AppEntry> &entries) {
  std::lock_guard<std::mutex> lock(sMutex);
  if (generation != sResultGeneration) {
    return false;
  }
  entries = std::move(sResult);
  sResult.clear();
  return true;
}


DWORD AppIndex::AgeSeconds() {
  std::lock_guard<std::mutex> lock(sMutex);
  if (sLastScan == 0) {
    return MAXDWORD;
  }
  return DWORD((GetTickCount64() - sLastScan) / 1000);
}


void AppIndex::CountLaunch(AppEntry &entry) {
  ++entry.launches;
  HKEY key;
  if (RegCreateKeyExW(HKEY_CURRENT_USER, sUsageKey, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &key,
      nullptr) == ERROR_SUCCESS) {
    const DWORD count = entry.launches;
    RegSetValueExW(key, entry.usageKey.c_str(), 0, REG_DWORD, reinterpret_cast<const BYTE*>(&count),
      sizeof(count));
    RegCloseKey(key);
  }
}


void AppIndex::RequestIcons(const std::vector<std::pair<LPARAM, std::wstring>> &wanted, int pixels) {
  {
    std::lock_guard<std::mutex> lock(sMutex);
    sIconQueue = wanted;
    sIconPixels = pixels;
  }
  sWake.notify_all();
}
