//-------------------------------------------------------------------------------------------------
// /OSD/ModuleEntry.cpp
// The nModules Project
//
// nOSD entry points. An on-screen display: a short state in large letters ("VOLUMEN 58 %",
// "BRILLO 40 %") that shows on a change and hides by itself.
//
// RC settings (the window itself is skinned through OSD*: OSDX/Y/Width/Height, OSDFont,
// OSDFontSize, OSDFontColor, OSDTextShadow*, OSDShowAnimation*, OSDHideAnimation*...):
//   OSDDuration          ms the OSD stays after the last change (1500)
//   OSDBrightnessBottom  px between a brightness OSD and its monitor's work-area bottom (120)
//   OSDVolumeText / OSDMuteText / OSDBrightnessText  the labels (config\texts.rc: $Txt...$)
//   OSDVolumeWhenExplorer  also show volume changes when Explorer is the shell (false: it
//                          shows its own indicator for the keys)
//   OSDShowDesktop       show the new virtual desktop (nVWM) when it changes (false)
//   OSDDesktopText       its label (config\texts.rc: $TxtDesktop$)
//
// Bangs: !OSDShow "text", !OSDHide,
//        !OSDBrightness <+n | -n | n> (the monitor under the mouse; "all <...>" = every
//        monitor, shown on the one under the mouse)
//
// It does not subscribe to LM_FULLSCREENACTIVATED: that message is what sends every other
// module's windows behind a fullscreen app. The OSD stays above it, as Windows' own does.
//-------------------------------------------------------------------------------------------------
#include "../ModuleKit/LiteStep.h"
#include "../ModuleKit/LSModule.hpp"
#include "../Utilities/VWMMessages.h"

#include "Brightness.hpp"
#include "Messages.h"
#include "OsdLogic.h"
#include "OsdWindow.hpp"
#include "Version.h"
#include "VolumeWatcher.hpp"

#include <memory>
#include <string>

#include <shlwapi.h>
#pragma comment(lib, "shlwapi.lib")

// The LSModule class.
LSModule gLSModule(TEXT(MODULE_NAME), TEXT(MODULE_AUTHOR), MakeVersion(MODULE_VERSION));

// The messages we want from the core. No fullscreen messages: see above. The third one is
// nVWM's registered desktop message, whose number is only known at run time (initModuleW).
static UINT gLSMessages[] = { LM_GETREVID, LM_REFRESH, 0, 0 };

static std::unique_ptr<OsdWindow> sOsd;

static std::wstring sVolumeText, sMuteText, sBrightnessText, sDesktopText;
static bool sVolumeWhenExplorer, sShowDesktop;

// The last volume shown, so an event that changes neither (balance, one channel) shows nothing.
static int sLastPercent = -1;
static bool sLastMuted = false;


static void LoadSettings() {
  Settings settings(L"OSD");
  WCHAR buffer[MAX_LINE_LENGTH];
  settings.GetString(L"VolumeText", buffer, _countof(buffer), L"Volume");
  sVolumeText = buffer;
  settings.GetString(L"MuteText", buffer, _countof(buffer), L"Mute");
  sMuteText = buffer;
  settings.GetString(L"BrightnessText", buffer, _countof(buffer), L"Brightness");
  sBrightnessText = buffer;
  sVolumeWhenExplorer = settings.GetBool(L"VolumeWhenExplorer", false);
  settings.GetString(L"DesktopText", buffer, _countof(buffer), L"Desktop");
  sDesktopText = buffer;
  sShowDesktop = settings.GetBool(L"ShowDesktop", false);
}


/// <summary>
/// True when explorer.exe owns the shell window (the same test as Core's MediaControl).
/// Checked on every change, so a session handed to Explorer by !Quit is followed.
/// </summary>
static bool ExplorerIsShell() {
  HWND shell = GetShellWindow();
  if (shell == nullptr) return false;
  DWORD processId = 0;
  GetWindowThreadProcessId(shell, &processId);
  bool explorer = false;
  if (HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, processId)) {
    WCHAR path[MAX_PATH];
    DWORD length = _countof(path);
    if (QueryFullProcessImageNameW(process, 0, path, &length)) {
      explorer = _wcsicmp(PathFindFileNameW(path), L"explorer.exe") == 0;
    }
    CloseHandle(process);
  }
  return explorer;
}


static void OnVolume(int percent, bool muted) {
  if (percent == sLastPercent && muted == sLastMuted) {
    return;
  }
  sLastPercent = percent;
  sLastMuted = muted;
  if (!sOsd || (!sVolumeWhenExplorer && ExplorerIsShell())) {
    return;
  }
  std::wstring text = muted ? sMuteText : OsdLogic::FormatLevel(sVolumeText, percent);
  sOsd->ShowText(text.c_str(), OsdWindow::Where::Tray);
}


/// <summary>
/// !OSDShow "text" -- shows any text above the tray.
/// </summary>
static void ShowBang(HWND, LPCWSTR args) {
  WCHAR text[MAX_LINE_LENGTH] = L"";
  LiteStep::GetToken(args, text, nullptr, FALSE);
  if (sOsd && text[0] != L'\0') {
    sOsd->ShowText(text, OsdWindow::Where::Tray);
  }
}


/// <summary>
/// !OSDBrightness +10 | -10 | 40 | all +10 ...
/// </summary>
static void BrightnessBang(HWND, LPCWSTR args) {
  OsdLogic::BrightnessArgs parsed;
  if (args == nullptr || !OsdLogic::ParseBrightnessArgs(args, parsed)) {
    return;
  }
  POINT cursor;
  GetCursorPos(&cursor);
  HMONITOR underMouse = MonitorFromPoint(cursor, MONITOR_DEFAULTTOPRIMARY);
  if (!parsed.all) {
    Brightness::Request(underMouse, parsed, true);
    return;
  }
  // Every monitor; the OSD shows the one under the mouse.
  std::pair<HMONITOR, OsdLogic::BrightnessArgs> request(underMouse, parsed);
  EnumDisplayMonitors(nullptr, nullptr, [] (HMONITOR monitor, HDC, LPRECT, LPARAM data) -> BOOL {
    auto *all = reinterpret_cast<std::pair<HMONITOR, OsdLogic::BrightnessArgs>*>(data);
    Brightness::Request(monitor, all->second, monitor == all->first);
    return TRUE;
  }, LPARAM(&request));
}


static void HideBang(HWND, LPCWSTR) {
  if (sOsd) {
    sOsd->HideNow();
  }
}


/// <summary>
/// Called by the LiteStep core when this module is loaded.
/// </summary>
EXPORT_CDECL(int) initModuleW(HWND parent, HINSTANCE instance, LPCWSTR /* path */) {
  // Before Initialize: creating the message window registers gLSMessages.
  gLSMessages[2] = VWMDesktopChangedMessage();

  if (!gLSModule.Initialize(parent, instance)) {
    return 1;
  }

  if (!gLSModule.ConnectToCore(MakeVersion(CORE_VERSION))) {
    return 1;
  }

  LoadSettings();
  sOsd.reset(new OsdWindow());
  VolumeWatcher::Start(gLSModule.GetMessageWindow());
  Brightness::Start(gLSModule.GetMessageWindow());

  LiteStep::AddBangCommand(L"!OSDShow", ShowBang);
  LiteStep::AddBangCommand(L"!OSDHide", HideBang);
  LiteStep::AddBangCommand(L"!OSDBrightness", BrightnessBang);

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

  case WM_OSD_VOLUME:
    OnVolume(int(wParam), lParam != 0);
    return 0;

  case WM_OSD_BRIGHTNESS:
    {
      // A laptop's own keys: Explorer, when it is the shell, shows its own indicator.
      if ((wParam & OSD_BRIGHTNESS_FROM_SYSTEM) != 0 && ExplorerIsShell()) {
        return 0;
      }
      int percent = int(wParam & 0xFFFF);
      if (percent == OSD_BRIGHTNESS_UNKNOWN) {
        percent = -1;
      }
      if (sOsd) {
        std::wstring text = OsdLogic::FormatLevel(sBrightnessText, percent);
        sOsd->ShowText(text.c_str(), OsdWindow::Where::MonitorBottom, HMONITOR(lParam));
      }
    }
    return 0;

  case WM_OSD_AUDIODEVICE:
    VolumeWatcher::Reattach();
    return 0;

  case WM_OSD_HIDDEN:
    if (sOsd) {
      sOsd->OnHidden();
    }
    return 0;

  case LM_REFRESH:
    // The skin or the language may have changed.
    LoadSettings();
    sOsd.reset(new OsdWindow());
    return 0;
  }

  if (message == VWMDesktopChangedMessage()) {
    if (sOsd && sShowDesktop) {
      std::wstring text = OsdLogic::FormatDesktop(sDesktopText, int(wParam));
      sOsd->ShowText(text.c_str(), OsdWindow::Where::Tray);
    }
    return 0;
  }
  return DefWindowProc(window, message, wParam, lParam);
}


/// <summary>
/// Called by the LiteStep core when this module is about to be unloaded.
/// </summary>
EXPORT_CDECL(void) quitModule(HINSTANCE /* instance */) {
  LiteStep::RemoveBangCommand(L"!OSDShow");
  LiteStep::RemoveBangCommand(L"!OSDHide");
  LiteStep::RemoveBangCommand(L"!OSDBrightness");
  Brightness::Stop();
  VolumeWatcher::Stop();
  sOsd.reset();
  gLSModule.DeInitalize();
}
