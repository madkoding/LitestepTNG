//-------------------------------------------------------------------------------------------------
// /OSD/OsdWindow.hpp
// The nModules Project
//
// The on-screen display: one top-level window (prefix OSD) showing a short state, such as
// "VOLUMEN 58 %", that hides by itself after OSDDuration ms.
//-------------------------------------------------------------------------------------------------
#pragma once

#include "../ModuleKit/Drawable.hpp"
#include "../ModuleKit/StateRender.hpp"
#include "../ModuleKit/Window.hpp"

#include <string>

class OsdWindow : public Drawable {
public:
  enum class States {
    Base,
    Count
  };

  enum class Where {
    Tray,          // The theme's OSDX / OSDY: above the tray, on the primary monitor.
    MonitorBottom  // Centred near the bottom of the given monitor's work area.
  };

public:
  OsdWindow();
  ~OsdWindow();

  // Shows text (or updates it in place while visible) and restarts the hide delay.
  void ShowText(LPCWSTR text, Where where, HMONITOR monitor = nullptr);
  void HideNow();

  // The exit animation ended (WM_OSD_HIDDEN).
  void OnHidden();

private:
  LRESULT WINAPI HandleMessage(HWND, UINT, WPARAM, LPARAM, LPVOID) override;
  void Place(Where where, HMONITOR monitor);
  void StartHideTimer();
  void StopHideTimer();

private:
  StateRender<States> mStateRender;
  WindowSettings mWindowSettings;
  int mDuration;
  int mBrightnessBottom;
  UINT_PTR mHideTimer;
  bool mLeaving;

  // Where the window was last placed.
  Where mWhere = Where::Tray;
  HMONITOR mMonitor = nullptr;

  // A change that arrived during the exit animation; shown when it ends.
  bool mPending;
  std::wstring mPendingText;
  Where mPendingWhere;
  HMONITOR mPendingMonitor;
};
