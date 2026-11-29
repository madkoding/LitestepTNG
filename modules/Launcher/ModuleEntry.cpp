//-------------------------------------------------------------------------------------------------
// /Launcher/ModuleEntry.cpp
// The nModules Project
//
// nLauncher entry points. A box in the middle of the screen where the name of a program is
// typed: the list narrows with every key and Enter starts the chosen one.
//
// RC settings (the box is skinned through Launcher*, its parts through LauncherInput*,
// LauncherCaret*):
//   LauncherTop              percent of the work area's height above the box (25)
//   LauncherMaxResults       rows shown at most (8)
//   LauncherItemsTop         where the first row starts, in the box (28)
//   LauncherItemHeight       the height of a row (20)
//   LauncherPaddingBottom    what is left of the box under the last row (4)
//   LauncherRescanSeconds    the list of programs is read again when the box opens and the
//                            list is older than this (60)
//   LauncherPlaceholderText  shown in the empty text field (config\texts.rc: $TxtLauncherSearch$)
//   LauncherEmptyText        the row shown when nothing matches ($TxtLauncherNoResults$)
// The rows are LauncherItem* (state Selected; IconX, IconY, IconSize), the "nothing matches"
// row is LauncherEmpty*.
//
// What it finds: the shell's Applications folder (classic and Store programs), the Start
// Menu shortcuts that folder leaves out, and the shortcuts in the run folder's favorites\
// and games\.
//
// Bangs: !LauncherToggle, !LauncherShow, !LauncherHide, !LauncherRescan
//
// The fullscreen messages are tracked only to stay out of the way: the box does not open on
// a monitor where a fullscreen program is active (taking a game's keyboard is worse than no
// launcher). The window itself is not restacked on them; it is hidden unless asked for.
//-------------------------------------------------------------------------------------------------
#include "../ModuleKit/LiteStep.h"
#include "../ModuleKit/LSModule.hpp"

#include "AppIndex.hpp"
#include "LauncherWindow.hpp"
#include "Messages.h"
#include "Version.h"

#include <memory>
#include <set>

// The LSModule class.
LSModule gLSModule(TEXT(MODULE_NAME), TEXT(MODULE_AUTHOR), MakeVersion(MODULE_VERSION));

// The messages we want from the core.
static UINT gLSMessages[] = { LM_GETREVID, LM_REFRESH, LM_FULLSCREENACTIVATED,
    LM_FULLSCREENDEACTIVATED, 0 };

static std::unique_ptr<LauncherWindow> sLauncher;

// The monitors with an active fullscreen program.
static std::set<HMONITOR> sFullscreenMonitors;


/// <summary>
/// True when a fullscreen program is active on the monitor the box would open on.
/// </summary>
static bool FullscreenUnderMouse() {
  POINT cursor;
  GetCursorPos(&cursor);
  return sFullscreenMonitors.count(MonitorFromPoint(cursor, MONITOR_DEFAULTTOPRIMARY)) != 0;
}


static void ToggleBang(HWND, LPCWSTR) {
  // An open box can always be closed.
  if (sLauncher && (sLauncher->IsOpen() || !FullscreenUnderMouse())) {
    sLauncher->Toggle();
  }
}


static void ShowBang(HWND, LPCWSTR) {
  if (sLauncher && !FullscreenUnderMouse()) {
    sLauncher->Open();
  }
}


static void RescanBang(HWND, LPCWSTR) {
  AppIndex::RequestScan();
}


static void HideBang(HWND, LPCWSTR) {
  if (sLauncher) {
    sLauncher->Close(true);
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

  // Before the window: it asks for the list of programs.
  AppIndex::Start(gLSModule.GetMessageWindow());
  sLauncher.reset(new LauncherWindow());

  LiteStep::AddBangCommand(L"!LauncherRescan", RescanBang);
  LiteStep::AddBangCommand(L"!LauncherToggle", ToggleBang);
  LiteStep::AddBangCommand(L"!LauncherShow", ShowBang);
  LiteStep::AddBangCommand(L"!LauncherHide", HideBang);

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

  case WM_LAUNCHER_HIDDEN:
    if (sLauncher) {
      sLauncher->OnHidden();
    }
    return 0;

  case WM_LAUNCHER_CLOSE:
    if (sLauncher) {
      sLauncher->Close(wParam != 0);
    }
    return 0;

  case LM_FULLSCREENACTIVATED:
    sFullscreenMonitors.insert(HMONITOR(wParam));
    return 0;

  case LM_FULLSCREENDEACTIVATED:
    sFullscreenMonitors.erase(HMONITOR(wParam));
    return 0;

  case WM_LAUNCHER_INDEX:
    if (sLauncher) {
      sLauncher->OnIndex(lParam);
    }
    return 0;

  case WM_LAUNCHER_ICON:
    if (sLauncher) {
      sLauncher->OnIcon(HICON(wParam), lParam);
    } else {
      DestroyIcon(HICON(wParam));
    }
    return 0;

  case WM_LAUNCHER_START:
    if (sLauncher) {
      sLauncher->StartClicked();
    }
    return 0;

  case LM_REFRESH:
    // The skin or the language may have changed.
    sLauncher.reset(new LauncherWindow());
    return 0;
  }
  return DefWindowProc(window, message, wParam, lParam);
}


/// <summary>
/// Called by the LiteStep core when this module is about to be unloaded.
/// </summary>
EXPORT_CDECL(void) quitModule(HINSTANCE /* instance */) {
  LiteStep::RemoveBangCommand(L"!LauncherToggle");
  LiteStep::RemoveBangCommand(L"!LauncherShow");
  LiteStep::RemoveBangCommand(L"!LauncherHide");
  LiteStep::RemoveBangCommand(L"!LauncherRescan");
  AppIndex::Stop();
  // Removes the mouse hook and the caret timer with it.
  sLauncher.reset();
  sFullscreenMonitors.clear();
  // Icons the worker posted and nobody will receive.
  MSG message;
  while (PeekMessageW(&message, gLSModule.GetMessageWindow(), WM_LAUNCHER_ICON, WM_LAUNCHER_ICON, PM_REMOVE)) {
    DestroyIcon(HICON(message.wParam));
  }
  gLSModule.DeInitalize();
}
