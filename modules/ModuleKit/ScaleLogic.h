//-------------------------------------------------------------------------------------------------
// /ModuleKit/ScaleLogic.h
// The nModules Project
//
// The UI scale without Windows: reading a scale value ("auto" or a percent), choosing between
// the rc line, the registry and the monitor's DPI, and turning layout units into pixels.
// Standard library only, so tools\tests\scale_logic_test.cpp builds it with g++ or zig c++.
//-------------------------------------------------------------------------------------------------
#pragma once

#include <functional>
#include <string>
#include <vector>

namespace ScaleLogic {
  // "auto" (any case) or a percent ("150", "150%"), with blanks around. False for anything else.
  bool ParseScale(const std::wstring &value, bool &isAuto, int &percent);

  // The scale factor: the rc value if it parses, else the registry value if it parses, else
  // auto. Auto = monitorDpi / 96 (1.0 when the DPI is unknown, 0). A percent is clamped to
  // 50..300 and divided by 100.
  float Resolve(const std::wstring &rcValue, const std::wstring &registryValue, unsigned monitorDpi);

  // The scale to lay a window out at: the first candidate s for which the window, evaluated at
  // s, lands on a monitor whose scale is s (landedScale(s)); else the first candidate. Put the
  // most likely scale first (for a window placed from screen pixels, its target monitor's).
  float SelfConsistent(const std::vector<float> &candidates, const std::function<float(float)> &landedScale);

  // A theme that only looks right at some scales (pixel art at whole and half pixels) sets a
  // step in percent: the scale snaps to the nearest multiple of it (a tie goes up), never
  // below one step. stepPercent <= 0: unchanged.
  float Snap(float scale, int stepPercent);

  // Layout units to whole physical pixels: lu * scale, rounded to the nearest.
  int ToPhysical(float lu, float scale);
}
