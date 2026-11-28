//-------------------------------------------------------------------------------------------------
// /OSD/OsdLogic.h
// The nModules Project
//
// The parts of the OSD that need no Windows: reading !OSDBrightness arguments, applying and
// merging brightness requests, converting to a monitor's own scale, and the shown text.
// Standard library only, so tools\tests\osd_logic_test.cpp builds it with g++ or zig c++.
//-------------------------------------------------------------------------------------------------
#pragma once

#include <string>

namespace OsdLogic {
  // One brightness request: "+10" (relative), "40" (absolute), "all ..." (every monitor).
  struct BrightnessArgs {
    bool all = false;
    bool relative = false;
    int value = 0;
  };

  // Parses the arguments of !OSDBrightness. False when there is no number, or junk.
  bool ParseBrightnessArgs(const std::wstring &args, BrightnessArgs &out);

  // The new percentage for a monitor at currentPercent, clamped to 0..100.
  int ApplyBrightness(int currentPercent, const BrightnessArgs &args);

  // One request with the effect of earlier followed by later (same "all").
  BrightnessArgs Merge(const BrightnessArgs &earlier, const BrightnessArgs &later);

  // Between a percentage and a monitor's own min..max scale, linear and rounded.
  unsigned long PercentToDevice(int percent, unsigned long min, unsigned long max);
  int DeviceToPercent(unsigned long value, unsigned long min, unsigned long max);

  // "VOLUMEN 58 %"; a negative percent (not available) gives "BRILLO --".
  std::wstring FormatLevel(const std::wstring &label, int percent);

  // "ESCRITORIO 2" for zero-based desktop 1 (VWM counts from 0, people from 1).
  std::wstring FormatDesktop(const std::wstring &label, int desk);
}
