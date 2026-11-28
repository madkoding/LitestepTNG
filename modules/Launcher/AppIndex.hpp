//-------------------------------------------------------------------------------------------------
// /Launcher/AppIndex.hpp
// The nModules Project
//
// The programs the launcher can find, read on a worker thread: reading the shell's
// Applications folder and extracting icons takes too long for the shell's UI thread.
//-------------------------------------------------------------------------------------------------
#pragma once

#include <string>
#include <utility>
#include <vector>

#include <Windows.h>

struct AppEntry {
  std::wstring name;      // As shown.
  std::wstring target;    // What starts it: "shell:AppsFolder\<parsing name>" or a file's path.
  std::wstring usageKey;  // Its name in the registry's launch counts.
  unsigned launches;      // How often the launcher started it.
};

namespace AppIndex {
  // Starts the worker. It posts WM_LAUNCHER_INDEX and WM_LAUNCHER_ICON to notify.
  void Start(HWND notify);

  // Stops the worker. Icons it posted and nobody received are the caller's to destroy.
  void Stop();

  // Reads the list again; WM_LAUNCHER_INDEX follows. Does nothing while one is being read.
  void RequestScan();

  // On WM_LAUNCHER_INDEX: moves the finished list into entries. False if generation (the
  // message's lParam) is not the latest list.
  bool TakeResult(LPARAM generation, std::vector<AppEntry> &entries);

  // Seconds since a list was last finished; MAXDWORD before the first one.
  DWORD AgeSeconds();

  // One more launch of the entry, remembered in the registry.
  void CountLaunch(AppEntry &entry);

  // Asks for the icons of these targets, each with the id its WM_LAUNCHER_ICON will carry.
  // Replaces the requests that were not started yet. pixels: the size they are drawn at.
  void RequestIcons(const std::vector<std::pair<LPARAM, std::wstring>> &wanted, int pixels);
}
