//-------------------------------------------------------------------------------------------------
// /ModuleKit/Scale.hpp
// The nModules Project
//
// The UI scale of LiteStep's windows. Themes are written in layout units (LU), which equal
// physical pixels at 100 %. A top-level window draws its content at 96 * scale DPI, so its
// layout units are scaled by Direct2D; its own rectangle stays in physical pixels.
//
// Where the scale comes from (first that is set):
//   LSScale auto | <percent>                       a line in the rc files (personal.rc)
//   HKCU\Software\LiteStepTNG  Scale  (REG_SZ)     written by Core's !LSScale (the menu)
//   auto                                           Windows' scale of the window's monitor
// Diagnostic: HKCU\Software\LiteStepTNG  ScaleTestDpi  "\\.\DISPLAY1=144;..." makes auto
// treat those monitors as having that DPI, to try mixed-scale layouts without changing
// Windows' display settings. Leave it unset otherwise.
// A theme may set LSScaleStep <percent>: the scale snaps to a multiple of it (LiteStep
// Enhanced: 50, its pixel art only looks right at whole and half pixels).
//-------------------------------------------------------------------------------------------------
#pragma once

#include "../Utilities/Common.h"

namespace Scale {
  // The scale for a window on this monitor (1.0 = 100 %).
  float ForMonitor(HMONITOR monitor);

  // The scale for a window whose physical rectangle is this.
  float ForRect(const RECT &rect);

  // Windows' own scale of the monitor (its DPI / 96), whatever LSScale says. For windows that
  // must match other programs' windows (Frames covers their title bars).
  float MonitorDpiForRect(const RECT &rect);

  // Reads LSScale and the registry again (they are cached on first use).
  void Reload();
}
