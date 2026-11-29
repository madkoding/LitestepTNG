//-------------------------------------------------------------------------------------------------
// /ModuleKit/Backdrop.cpp
// The nModules Project
//-------------------------------------------------------------------------------------------------
#include "LiteStep.h"
#include "Backdrop.hpp"
#include "Settings.hpp"
#include "LiteralColorVal.hpp"

#include <dwmapi.h>
#include <memory>

namespace {
  // user32!SetWindowCompositionAttribute is not in the SDK. It is what Windows' own shell
  // uses for the blur behind its flyouts; the documented DWMWA_SYSTEMBACKDROP_TYPE only
  // acts on a window with a frame, and ModuleKit's windows are bare WS_POPUPs.
  enum AccentState {
    ACCENT_DISABLED = 0,
    ACCENT_ENABLE_BLURBEHIND = 3,
    ACCENT_ENABLE_ACRYLICBLURBEHIND = 4
  };

  struct AccentPolicy {
    int accentState;
    int accentFlags;
    DWORD gradientColor; // 0xAABBGGRR
    int animationId;
  };

  struct WindowCompositionAttributeData {
    int attribute;
    void *data;
    SIZE_T size;
  };

  const int WCA_ACCENT_POLICY = 19;

  typedef BOOL (WINAPI *SetWindowCompositionAttributeProc)(HWND, WindowCompositionAttributeData*);

  SetWindowCompositionAttributeProc GetSetter() {
    static SetWindowCompositionAttributeProc proc = (SetWindowCompositionAttributeProc)
      GetProcAddress(GetModuleHandleW(L"user32.dll"), "SetWindowCompositionAttribute");
    return proc;
  }

  // dwmapi.h of older SDKs lacks these.
  const DWORD kDWMWA_WINDOW_CORNER_PREFERENCE = 33;
  const int kDWMWCP_DONOTROUND = 1;
  const int kDWMWCP_ROUND = 2;
  const int kDWMWCP_ROUNDSMALL = 3;
}

namespace Backdrop {
  Kind ParseKind(LPCWSTR text, Kind fallback) {
    if (_wcsicmp(text, L"none") == 0) return Kind::None;
    if (_wcsicmp(text, L"blur") == 0) return Kind::Blur;
    if (_wcsicmp(text, L"acrylic") == 0) return Kind::Acrylic;
    return fallback;
  }

  Corner ParseCorner(LPCWSTR text, Corner fallback) {
    if (_wcsicmp(text, L"none") == 0) return Corner::None;
    if (_wcsicmp(text, L"small") == 0) return Corner::Small;
    if (_wcsicmp(text, L"round") == 0) return Corner::Round;
    return fallback;
  }

  Options Load(const ::Settings *settings, bool blurBehind) {
    Options options;
    WCHAR buf[64];

    // GetString's result is false for a value that comes from a style (Group) although
    // the buffer is filled: read the buffer.
    settings->GetString(L"Backdrop", buf, _countof(buf), L"");
    options.kind = ParseKind(buf, blurBehind ? Kind::Blur : Kind::None);

    settings->GetString(L"BackdropCorner", buf, _countof(buf), L"");
    options.corner = ParseCorner(buf, Corner::None);

    LiteralColorVal defaultTint(options.tint);
    std::unique_ptr<IColorVal> tint(settings->GetColor(L"BackdropTint", &defaultTint));
    if (tint) {
      options.tint = tint->Evaluate();
    }
    return options;
  }

  DWORD AccentColor(ARGB tint) {
    DWORD a = (tint >> 24) & 0xFF, r = (tint >> 16) & 0xFF, g = (tint >> 8) & 0xFF, b = tint & 0xFF;
    if (a == 0) {
      a = 1;
    }
    return (a << 24) | (b << 16) | (g << 8) | r;
  }

  bool Apply(HWND window, const Options &options) {
    SetWindowCompositionAttributeProc setter = GetSetter();
    if (!setter || !window) {
      return false;
    }

    AccentPolicy policy = { 0 };
    switch (options.kind) {
    case Kind::Blur:
      policy.accentState = ACCENT_ENABLE_BLURBEHIND;
      break;
    case Kind::Acrylic:
      policy.accentState = ACCENT_ENABLE_ACRYLICBLURBEHIND;
      policy.gradientColor = AccentColor(options.tint);
      break;
    default:
      policy.accentState = ACCENT_DISABLED;
      break;
    }

    WindowCompositionAttributeData data = { WCA_ACCENT_POLICY, &policy, sizeof(policy) };
    bool ok = setter(window, &data) != FALSE;

    // Fails quietly before Windows 11, where DWM cannot round a window.
    int corner = kDWMWCP_DONOTROUND;
    if (options.kind != Kind::None) {
      if (options.corner == Corner::Small) corner = kDWMWCP_ROUNDSMALL;
      if (options.corner == Corner::Round) corner = kDWMWCP_ROUND;
    }
    DwmSetWindowAttribute(window, kDWMWA_WINDOW_CORNER_PREFERENCE, &corner, sizeof(corner));

    return ok;
  }
}
