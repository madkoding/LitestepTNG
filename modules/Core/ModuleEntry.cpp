//-------------------------------------------------------------------------------------------------
// /Core/nCore.cpp
// The nModules Project
//
// Main .cpp file for the nCore module.
//-------------------------------------------------------------------------------------------------
#include "../ModuleKit/Scale.hpp"
#include "CoreMessages.h"
#include "ParsedText.hpp"
#include "MediaControl.h"
#include "ScaleSetting.h"
#include "TextFunctions.h"
#include "Version.h"

#include "../CoreCom/Core.h"
#include "FileSystemLoader.h"
void FileSystemLoaderShutdown(DWORD timeoutMs); // FileSystemLoader.cpp

#include "../ModuleKit/LiteStep.h"
#include "../ModuleKit/ErrorHandler.h"
#include "../ModuleKit/MonitorInfo.hpp"

#include "../ModuleKit/WindowBangs.h"
#include "../ModuleKit/StateBangs.h"
#include "../ModuleKit/BrushBangs.h"

#include "../Utilities/Versioning.h"

#include <strsafe.h>


// The messages we want from the core
static const UINT gLSMessages[] = { LM_GETREVID, LM_REFRESH, LM_APPCOMMAND, 0 };
HWND ghWndMsgHandler = nullptr;

// Class pointers
MonitorInfo gMonitorInfo;

// Constants
static const LPCWSTR gMsgHandler = L"LSnCore";

// When the [time] text function should send out change notifications.
UINT_PTR timeTimer;

// --- Explorer's taskbar, when LiteStep runs on top of Explorer -----------------
// Explorer's taskbars are kept hidden so the theme's own bars replace them. This is the
// default for every theme; "HideExplorerTaskbar false" keeps Windows' taskbar. Explorer
// stays the real shell (UWP apps, Settings, virtual desktops keep working); we only
// hide its windows, and put them back when the module unloads. Explorer re-shows a
// taskbar now and then (new monitor, Start menu), hence the timer.
static bool sHideExplorerTaskbar = true;

static BOOL CALLBACK ExplorerTaskbarProc(HWND window, LPARAM show) {
  WCHAR className[64] = L"";
  GetClassNameW(window, className, _countof(className));
  if (_wcsicmp(className, L"Shell_TrayWnd") != 0 &&
      _wcsicmp(className, L"Shell_SecondaryTrayWnd") != 0) {
    return TRUE;
  }

  // LiteStep's tray service owns a window of the same class; leave it alone.
  DWORD process = 0;
  GetWindowThreadProcessId(window, &process);
  if (process == GetCurrentProcessId()) {
    return TRUE;
  }

  // Async, so a busy Explorer cannot stall the shell thread.
  if (show) {
    if (!IsWindowVisible(window)) ShowWindowAsync(window, SW_SHOWNA);
  } else if (IsWindowVisible(window)) {
    ShowWindowAsync(window, SW_HIDE);
  }
  return TRUE;
}

static void ShowExplorerTaskbar(bool show) {
  EnumWindows(ExplorerTaskbarProc, show ? 1 : 0);
}


// Screen space for the theme's bars ("ReserveScreenTop" / "Bottom" / "Left" / "Right",
// pixels on the primary monitor; all zero = the whole monitor, so that the strip
// Explorer keeps for its hidden taskbar is not left empty). Explorer owns the work area
// and knows nothing about our bars:
// it reserves an edge for its own (hidden) taskbar and nothing for ours. We write the work
// area we want and write it again whenever Explorer recomputes it, which only happens on
// rare events (display change, taskbar settings). The change is deliberately NOT
// broadcast: Explorer reacts to that broadcast by recomputing its own value at once.
//
// Registering AppBars would be the textbook way, but SHAppBarMessage talks to the first
// Shell_TrayWnd it finds, and that is LiteStep's own tray service, not Explorer.
static int sReserve[4] = { 0, 0, 0, 0 }; // top, bottom, left, right
static bool sWorkAreaSaved = false;
static RECT sOriginalWorkArea;     // what Explorer had when we loaded

static bool DesiredWorkArea(RECT *desired) {
  POINT origin = { 0, 0 };
  MONITORINFO info = { sizeof(MONITORINFO) };
  if (!GetMonitorInfoW(MonitorFromPoint(origin, MONITOR_DEFAULTTOPRIMARY), &info)) {
    return false;
  }
  // The strips are the theme's pixels: at the primary monitor's UI scale.
  const float scale = Scale::ForMonitor(MonitorFromPoint(origin, MONITOR_DEFAULTTOPRIMARY));
  *desired = info.rcMonitor;
  desired->top += LONG(sReserve[0] * scale + 0.5f);
  desired->bottom -= LONG(sReserve[1] * scale + 0.5f);
  desired->left += LONG(sReserve[2] * scale + 0.5f);
  desired->right -= LONG(sReserve[3] * scale + 0.5f);
  return desired->bottom > desired->top && desired->right > desired->left;
}

/// <summary>
/// Makes the primary work area the monitor minus the strips reserved for the theme.
/// Does nothing when it already is, so it is cheap to call from the timer.
/// </summary>
static void EnforceWorkArea() {
  RECT desired, current;
  if (!DesiredWorkArea(&desired) ||
      !SystemParametersInfoW(SPI_GETWORKAREA, 0, &current, 0)) {
    return;
  }
  if (!sWorkAreaSaved) {
    sOriginalWorkArea = current;
    sWorkAreaSaved = true;
  }
  if (!EqualRect(&desired, &current)) {
    SystemParametersInfoW(SPI_SETWORKAREA, 0, &desired, 0);
  }
}

static void RestoreWorkArea() {
  if (sWorkAreaSaved) {
    SystemParametersInfoW(SPI_SETWORKAREA, 0, &sOriginalWorkArea, SPIF_SENDCHANGE);
    sWorkAreaSaved = false;
  }
}

// Service functions
EXPORT_CDECL(Window*) FindRegisteredWindow(LPCWSTR prefix);
extern void LoadCompleted(UINT64 id, LPVOID result);
extern void LoadItemCompleted(UINT64 id, LPVOID result);

extern void SendCoreMessage(UINT message, WPARAM, LPARAM);


/// <summary>
/// Gets the current core version.
/// </summary>
EXPORT_CDECL(VERSION) GetCoreVersion() {
  return MakeVersion(MODULE_VERSION);
}


/// <summary>
/// Gets current monitor information.
/// </summary>
EXPORT_CDECL(MonitorInfo&) FetchMonitorInfo() {
  return gMonitorInfo;
}


/// <summary>
/// Handles the main window's messages.
/// </summary>
/// <param name="hWnd">The window the message is for.</param>
/// <param name="uMsg">The type of message.</param>
/// <param name="wParam">wParam</param>
/// <param name="lParam">lParam</param>
static LRESULT WINAPI MainProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
  switch (message) {
  case LM_GETREVID:
    {
      size_t length;
      StringCchPrintfW((LPWSTR)lParam, 64, L"%s: ", TEXT(MODULE_NAME));
      length = lstrlenW((LPWSTR)lParam);
      GetVersionString(MakeVersion(MODULE_VERSION), (LPWSTR)lParam + length, 64 - length, false);

      if (SUCCEEDED(StringCchLengthW((LPWSTR)lParam, 64, &length))) {
        return length;
      }

      lParam = NULL;
    }
    return 0;

  case LM_REFRESH:
    MediaControl::Refresh();
    return 0;

  case LM_APPCOMMAND:
    // Volume and media keys reach the shell hook when no window handled them.
    return MediaControl::HandleAppCommand(lParam) ? TRUE : FALSE;

  case WM_SETTINGCHANGE:
    if (wParam == SPI_SETWORKAREA) {
      gMonitorInfo.Update();
      SendCoreMessage(NCORE_DISPLAYCHANGE, wParam, lParam);
    }
    SendCoreMessage(NCORE_SETTINGCHANGE, wParam, lParam);
    return 0;

  case WM_DISPLAYCHANGE:
    gMonitorInfo.Update();
    SendCoreMessage(NCORE_DISPLAYCHANGE, wParam, lParam);
    return 0;

  case WM_TIMER:
    if (wParam == timeTimer) {
      DynamicTextChangeNotification(L"Time", 0);
      DynamicTextChangeNotification(L"Time", 1);
      DynamicTextChangeNotification(L"WindowTitle", 1);
      TextFunctions::_Sample();
      DynamicTextChangeNotification(L"CPU", 0);
      DynamicTextChangeNotification(L"Memory", 0);
      DynamicTextChangeNotification(L"MemoryUsedGB", 0);
      MediaControl::Tick();
      DynamicTextChangeNotification(L"Volume", 0);
      DynamicTextChangeNotification(L"TrackPosition", 0);
      DynamicTextChangeNotification(L"GPU", 0);
      DynamicTextChangeNotification(L"VRAM", 0);
      DynamicTextChangeNotification(L"VRAMUsedGB", 0);
      if (sHideExplorerTaskbar) {
        ShowExplorerTaskbar(false);
        EnforceWorkArea();
      }
    }
    return 0;

  case NCORE_FILE_SYSTEM_LOAD_COMPLETE:
    LoadCompleted(UINT64(wParam), LPVOID(lParam));
    return 0;

  case NCORE_FILE_SYSTEM_ITEM_LOAD_COMPLETE:
    LoadItemCompleted(UINT64(wParam), LPVOID(lParam));
    return 0;
  }
  return DefWindowProcW(window, message, wParam, lParam);
}


/// <summary>
/// Creates the main message handler.
/// </summary>
/// <param name="instance">The instance to attach this message handler to.</param>
static bool CreateMainWindow(HINSTANCE instance) {
  WNDCLASSEXW wc;
  ZeroMemory(&wc, sizeof(WNDCLASSEXW));
  wc.cbSize = sizeof(WNDCLASSEXW);
  wc.lpfnWndProc = MainProc;
  wc.hInstance = instance;
  wc.lpszClassName = gMsgHandler;
  wc.style = CS_NOCLOSE;

  if (!RegisterClassExW(&wc)) {
    ErrorHandler::Error(ErrorHandler::Level::Critical, L"Failed to register nCore's window class!");
    return false;
  }

  ghWndMsgHandler = CreateWindowExW(WS_EX_TOOLWINDOW, gMsgHandler, L"", WS_POPUP,
    0, 0, 0, 0, nullptr, nullptr, instance, nullptr);

  if (!ghWndMsgHandler) {
    ErrorHandler::Error(ErrorHandler::Level::Critical, L"Failed to create nCore's message handler!");
    UnregisterClassW(gMsgHandler, instance);
    return false;
  }

  // Let other modules get the instance using FindWindow + GetWindowLongPtr()
  SetWindowLongPtrW(ghWndMsgHandler, GWLP_USERDATA, (LONG_PTR)instance);
  SendMessageW(LiteStep::GetLitestepWnd(), LM_REGISTERMESSAGE, (WPARAM)ghWndMsgHandler, (LPARAM)gLSMessages);

  return true;
}


/// <summary>
/// Called by the LiteStep core when this module is loaded.
/// </summary>
/// <param name="parent"></param>
/// <param name="instance">Handle to this module's instance.</param>
/// <param name="path">Path to the LiteStep directory.</param>
/// <returns>0 on success, non-zero on error.</returns>
/// <remarks>
/// If this function returns non-zero, the module will be unloaded immediately, without
/// going through quitModule.
/// </remarks>
EXPORT_CDECL(int) initModuleW(HWND parent, HINSTANCE instance, LPCWSTR path) {
  UNREFERENCED_PARAMETER(parent);
  UNREFERENCED_PARAMETER(path);

  // Initialize
  if (!CreateMainWindow(instance)) {
    return 1;
  }

  TextFunctions::_Register();
  MediaControl::Register();
  ScaleSetting::Register();
  timeTimer = SetTimer(ghWndMsgHandler, 1, 1000, nullptr);

  sHideExplorerTaskbar = GetRCBoolDefW(L"HideExplorerTaskbar", TRUE) != FALSE;
  if (sHideExplorerTaskbar) {
    ShowExplorerTaskbar(false);
    sReserve[0] = LiteStep::GetRCInt(L"ReserveScreenTop", 0);
    sReserve[1] = LiteStep::GetRCInt(L"ReserveScreenBottom", 0);
    sReserve[2] = LiteStep::GetRCInt(L"ReserveScreenLeft", 0);
    sReserve[3] = LiteStep::GetRCInt(L"ReserveScreenRight", 0);
    EnforceWorkArea();
  }

  // We need to be connected to the core for some of the functions in nShared to work... xD
  nCore::Connect(MakeVersion(MODULE_VERSION));

  // Register window bangs
  WindowBangs::Register(L"n", FindRegisteredWindow);
  StateBangs::Register(L"n", FindRegisteredWindow);
  BrushBangs::Register(L"n", FindRegisteredWindow);


  return 0;
}


/// <summary>
/// Called by the LiteStep core when this module is about to be unloaded.
/// </summary>
/// <param name="instance">Handle to this module's instance.</param>
EXPORT_CDECL(void) quitModule(HINSTANCE instance) {

  WindowBangs::UnRegister(L"n");
  StateBangs::UnRegister(L"n");
  BrushBangs::UnRegister(L"n");

  // Deinitalize
  if (ghWndMsgHandler) {
    KillTimer(ghWndMsgHandler, timeTimer);
    SendMessageW(LiteStep::GetLitestepWnd(), LM_UNREGISTERMESSAGE, (WPARAM)ghWndMsgHandler, (LPARAM)gLSMessages);
    DestroyWindow(ghWndMsgHandler);
  }

  FileSystemLoaderShutdown(500);
  ScaleSetting::Unregister();
  MediaControl::Unregister();
  TextFunctions::_Unregister();

  if (sHideExplorerTaskbar) {
    RestoreWorkArea();
    ShowExplorerTaskbar(true);
  }

  UnregisterClassW(gMsgHandler, instance);
}






