//-------------------------------------------------------------------------------------------------
// /OSD/OsdWindow.cpp
// The nModules Project
//
// The on-screen display window.
//-------------------------------------------------------------------------------------------------
#include "OsdWindow.hpp"
#include "Messages.h"

#include "../ModuleKit/Scale.hpp"
#include "../ModuleKit/LiteStep.h"
#include "../ModuleKit/LSModule.hpp"

#include <cmath>

extern LSModule gLSModule;

// Above everything, never in the way of the mouse, hidden until something happens. The text
// comes from the module, not from the theme, so it is not parsed for [dynamic text].
static const WindowSettings sDefaults([] (WindowSettings &defaults) {
  defaults.width = 260;
  defaults.height = 48;
  defaults.alwaysOnTop = true;
  defaults.clickThrough = true;
  defaults.evaluateText = false;
});

static const StateRender<OsdWindow::States>::InitData sInitData(
    [] (StateRender<OsdWindow::States>::InitData &initData) {
  for (auto &state : initData) {
    // Text only, unless the theme gives it a background.
    state.defaults.brushSettings[::State::BrushType::Background].color = Color::Create(0x00000000);
    state.defaults.brushSettings[::State::BrushType::Text].color = Color::Create(0xFFFFFFFF);
  }
});


OsdWindow::OsdWindow()
    : Drawable(L"OSD")
    , mHideTimer(0)
    , mLeaving(false)
    , mPending(false)
    , mPendingWhere(Where::Tray)
    , mPendingMonitor(nullptr) {
  mStateRender.Load(sInitData, mSettings);
  mWindowSettings.Load(mSettings, &sDefaults);
  mDuration = mSettings->GetInt(L"Duration", 1500);
  mBrightnessBottom = mSettings->GetInt(L"BrightnessBottom", 120);
  mWindow->Initialize(mWindowSettings, &mStateRender);

  // ModuleKit's ClickThrough only routes the mouse between child windows: a top-level window
  // still takes every click in its rectangle. The OSD must never be in the way, so the mouse
  // goes through it (WS_EX_TRANSPARENT needs WS_EX_LAYERED). The entry and exit animations
  // only remove WS_EX_LAYERED when they added it, so this stays.
  HWND window = mWindow->GetWindowHandle();
  SetWindowLongPtrW(window, GWL_EXSTYLE,
    GetWindowLongPtrW(window, GWL_EXSTYLE) | WS_EX_LAYERED | WS_EX_TRANSPARENT);
  SetLayeredWindowAttributes(window, 0, 255, LWA_ALPHA);
}


OsdWindow::~OsdWindow() {
  StopHideTimer();
}


void OsdWindow::Place(Where where, HMONITOR monitor) {
  if (where == Where::Tray || monitor == nullptr) {
    mWindow->SetPosition(mWindowSettings.x, mWindowSettings.y, mWindowSettings.width,
      mWindowSettings.height);
    return;
  }

  MONITORINFO info = { sizeof(MONITORINFO) };
  if (!GetMonitorInfoW(monitor, &info)) {
    Place(Where::Tray, nullptr);
    return;
  }
  // Pixels, worked out against that monitor: percentages in the theme measure against the
  // primary one.
  // The theme's size and OSDBrightnessBottom are layout units: at that monitor's UI scale.
  const float scale = Scale::ForMonitor(monitor);
  // Percentages measure the primary monitor, as for every top-level window.
  const POINT origin = { 0, 0 };
  MONITORINFO primary = { sizeof(MONITORINFO) };
  GetMonitorInfoW(MonitorFromPoint(origin, MONITOR_DEFAULTTOPRIMARY), &primary);
  const D2D1_SIZE_F size = D2D1::SizeF(
    mWindowSettings.width.Evaluate(float(primary.rcMonitor.right - primary.rcMonitor.left), scale),
    mWindowSettings.height.Evaluate(float(primary.rcMonitor.bottom - primary.rcMonitor.top), scale));
  const RECT &area = info.rcWork;
  const float x = floorf(area.left + (area.right - area.left - size.width) / 2.0f);
  const float y = float(area.bottom) - mBrightnessBottom * scale - size.height;
  mWindow->SetPosition(x, y, size.width, size.height);
}


void OsdWindow::ShowText(LPCWSTR text, Where where, HMONITOR monitor) {
  if (mLeaving) {
    // Cannot be stopped half way: shown again as soon as it is gone.
    mPending = true;
    mPendingText = text;
    mPendingWhere = where;
    mPendingMonitor = monitor;
    return;
  }

  const bool visible = mWindow->IsVisible();
  {
    // One paint for the whole update: a slider drag sends dozens of these a second, and
    // every unlocked change repaints synchronously (waiting for the display).
    Window::UpdateLock lock(mWindow);
    // Moving a visible OSD that stays in place would also snap it out of its entry animation.
    if (!visible || where != mWhere || monitor != mMonitor) {
      Place(where, monitor);
      mWhere = where;
      mMonitor = monitor;
    }
    mWindow->SetText(text);
  }
  if (!visible) {
    mWindow->Show();
  } else {
    // SetText (without [dynamic text]) only stores the text: it does not repaint.
    mWindow->Repaint();
  }
  StartHideTimer();
}


void OsdWindow::HideNow() {
  StopHideTimer();
  mPending = false;
  if (mWindow->IsVisible() && !mLeaving) {
    mLeaving = true;
    mWindow->HideAnimated([] () {
      PostMessageW(gLSModule.GetMessageWindow(), WM_OSD_HIDDEN, 0, 0);
    });
  }
}


void OsdWindow::OnHidden() {
  mLeaving = false;
  if (mPending) {
    mPending = false;
    ShowText(mPendingText.c_str(), mPendingWhere, mPendingMonitor);
  }
}


void OsdWindow::StartHideTimer() {
  StopHideTimer();
  mHideTimer = mWindow->SetCallbackTimer(UINT(mDuration > 0 ? mDuration : 1), this);
}


void OsdWindow::StopHideTimer() {
  if (mHideTimer != 0) {
    mWindow->ClearCallbackTimer(mHideTimer);
    mHideTimer = 0;
  }
}


LRESULT WINAPI OsdWindow::HandleMessage(HWND window, UINT message, WPARAM wParam, LPARAM lParam,
    LPVOID) {
  if (message == WM_TIMER && wParam == mHideTimer) {
    HideNow();
    return 0;
  }
  mEventHandler->HandleMessage(window, message, wParam, lParam);
  return DefWindowProc(window, message, wParam, lParam);
}
