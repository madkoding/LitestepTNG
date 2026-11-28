//-------------------------------------------------------------------------------------------------
// /ModuleKit/ScaleLogic.h
// The nModules Project
//
// The UI scale without Windows: reading a scale value ("auto" or a percent), choosing between
// the rc line, the registry and the monitor's DPI, and turning layout units into pixels.
// Standard library only, so tools\tests\scale_logic_test.cpp builds it with g++ or zig c++.
//-------------------------------------------------------------------------------------------------
#pragma once

#include <string>

namespace ScaleLogic {
  // "auto" (any case) or a percent ("150", "150%"), with blanks around. False for anything else.
  bool ParseScale(const std::wstring &value, bool &isAuto, int &percent);

  // The scale factor: the rc value if it parses, else the registry value if it parses, else
  // auto. Auto = monitorDpi / 96 (1.0 when the DPI is unknown, 0). A percent is clamped to
  // 50..300 and divided by 100.
  float Resolve(const std::wstring &rcValue, const std::wstring &registryValue, unsigned monitorDpi);

  // Layout units to whole physical pixels: lu * scale, rounded to the nearest.
  int ToPhysical(float lu, float scale);
}
