//-------------------------------------------------------------------------------------------------
// /ModuleKit/ScaleLogic.cpp
// The nModules Project
//-------------------------------------------------------------------------------------------------
#include "ScaleLogic.h"

#include <cmath>
#include <cwctype>

namespace {
  bool ToScale(const std::wstring &value, unsigned monitorDpi, float &scale) {
    bool isAuto = false;
    int percent = 0;
    if (!ScaleLogic::ParseScale(value, isAuto, percent)) {
      return false;
    }
    if (isAuto) {
      scale = monitorDpi == 0 ? 1.0f : float(monitorDpi) / 96.0f;
    } else {
      percent = percent < 50 ? 50 : (percent > 300 ? 300 : percent);
      scale = float(percent) / 100.0f;
    }
    return true;
  }
}


bool ScaleLogic::ParseScale(const std::wstring &value, bool &isAuto, int &percent) {
  size_t begin = 0, end = value.size();
  while (begin < end && std::iswspace(value[begin])) ++begin;
  while (end > begin && std::iswspace(value[end - 1])) --end;
  std::wstring text = value.substr(begin, end - begin);
  if (text.empty()) {
    return false;
  }

  std::wstring lower;
  for (wchar_t c : text) lower += wchar_t(std::towlower(c));
  if (lower == L"auto") {
    isAuto = true;
    return true;
  }

  if (!lower.empty() && lower.back() == L'%') {
    lower.pop_back();
  }
  if (lower.empty() || lower.size() > 4) {
    return false;
  }
  int number = 0;
  for (wchar_t c : lower) {
    if (c < L'0' || c > L'9') {
      return false;
    }
    number = number * 10 + (c - L'0');
  }
  isAuto = false;
  percent = number;
  return true;
}


float ScaleLogic::Resolve(const std::wstring &rcValue, const std::wstring &registryValue,
    unsigned monitorDpi) {
  float scale = 1.0f;
  if (ToScale(rcValue, monitorDpi, scale) || ToScale(registryValue, monitorDpi, scale)) {
    return scale;
  }
  return monitorDpi == 0 ? 1.0f : float(monitorDpi) / 96.0f;
}


int ScaleLogic::ToPhysical(float lu, float scale) {
  return int(std::floor(lu * scale + 0.5f));
}


float ScaleLogic::SelfConsistent(const std::vector<float> &candidates,
    const std::function<float(float)> &landedScale) {
  for (float scale : candidates) {
    if (landedScale(scale) == scale) {
      return scale;
    }
  }
  return candidates.empty() ? 1.0f : candidates.front();
}


float ScaleLogic::Snap(float scale, int stepPercent) {
  if (stepPercent <= 0) {
    return scale;
  }
  const float step = float(stepPercent) / 100.0f;
  float snapped = std::floor(scale / step + 0.5f + 0.0001f) * step;
  if (snapped < step) {
    snapped = step;
  }
  return snapped;
}
