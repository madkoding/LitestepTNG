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
//
// Bangs: !OSDShow "text", !OSDHide
//
// It does not subscribe to LM_FULLSCREENACTIVATED: that message is what sends every other
// module's windows behind a fullscreen app. The OSD stays above it, as Windows' own does.
//-------------------------------------------------------------------------------------------------
#include "../ModuleKit/LiteStep.h"
#include "../ModuleKit/LSModule.hpp"

#include "Messages.h"
#include "OsdWindow.hpp"
#include "Version.h"

#include <memory>

// The LSModule class.
LSModule gLSModule(TEXT(MODULE_NAME), TEXT(MODULE_AUTHOR), MakeVersion(MODULE_VERSION));

// The messages we want from the core. No fullscreen messages: see above.
static UINT gLSMessages[] = { LM_GETREVID, LM_REFRESH, 0 };

static std::unique_ptr<OsdWindow> sOsd;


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


static void HideBang(HWND, LPCWSTR) {
  if (sOsd) {
    sOsd->HideNow();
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

  sOsd.reset(new OsdWindow());

  LiteStep::AddBangCommand(L"!OSDShow", ShowBang);
  LiteStep::AddBangCommand(L"!OSDHide", HideBang);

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

  case WM_OSD_HIDDEN:
    if (sOsd) {
      sOsd->OnHidden();
    }
    return 0;

  case LM_REFRESH:
    // The skin may have changed.
    sOsd.reset(new OsdWindow());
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
  sOsd.reset();
  gLSModule.DeInitalize();
}
