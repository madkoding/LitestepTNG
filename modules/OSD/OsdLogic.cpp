//-------------------------------------------------------------------------------------------------
// /OSD/OsdLogic.cpp
// The nModules Project
//-------------------------------------------------------------------------------------------------
#include "OsdLogic.h"

#include <cwctype>

namespace {
  int Clamp(int value) {
    return value < 0 ? 0 : (value > 100 ? 100 : value);
  }

  void SkipBlanks(const std::wstring &s, size_t &i) {
    while (i < s.size() && std::iswspace(s[i])) ++i;
  }
}


bool OsdLogic::ParseBrightnessArgs(const std::wstring &args, BrightnessArgs &out) {
  BrightnessArgs result;
  size_t i = 0;
  SkipBlanks(args, i);

  if (args.compare(i, 3, L"all") == 0 && (i + 3 == args.size() || std::iswspace(args[i + 3]))) {
    result.all = true;
    i += 3;
    SkipBlanks(args, i);
  }

  int sign = 1;
  if (i < args.size() && (args[i] == L'+' || args[i] == L'-')) {
    result.relative = true;
    sign = args[i] == L'-' ? -1 : 1;
    ++i;
  }

  size_t digitsStart = i;
  long value = 0;
  while (i < args.size() && args[i] >= L'0' && args[i] <= L'9') {
    if (value < 100000) value = value * 10 + (args[i] - L'0');
    ++i;
  }
  if (i == digitsStart) {
    return false;
  }
  SkipBlanks(args, i);
  if (i != args.size()) {
    return false;
  }

  result.value = int(value) * sign;
  out = result;
  return true;
}


int OsdLogic::ApplyBrightness(int currentPercent, const BrightnessArgs &args) {
  return Clamp(args.relative ? currentPercent + args.value : args.value);
}


OsdLogic::BrightnessArgs OsdLogic::Merge(const BrightnessArgs &earlier, const BrightnessArgs &later) {
  if (!later.relative) {
    return later;
  }
  BrightnessArgs merged = earlier;
  if (earlier.relative) {
    merged.value = earlier.value + later.value;
  } else {
    merged.value = Clamp(earlier.value + later.value);
  }
  return merged;
}


unsigned long OsdLogic::PercentToDevice(int percent, unsigned long min, unsigned long max) {
  if (max <= min) {
    return min;
  }
  return min + ((max - min) * (unsigned long)Clamp(percent) + 50) / 100;
}


int OsdLogic::DeviceToPercent(unsigned long value, unsigned long min, unsigned long max) {
  if (max <= min) {
    return 100;
  }
  if (value <= min) return 0;
  if (value >= max) return 100;
  return int(((value - min) * 100 + (max - min) / 2) / (max - min));
}


std::wstring OsdLogic::FormatLevel(const std::wstring &label, int percent) {
  if (percent < 0) {
    return label + L" --";
  }
  return label + L" " + std::to_wstring(percent) + L" %";
}


std::wstring OsdLogic::FormatDesktop(const std::wstring &label, int desk) {
  return label + L" " + std::to_wstring(desk + 1);
}
