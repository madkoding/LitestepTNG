//-------------------------------------------------------------------------------------------------
// /ModuleKit/Scale.cpp
// The nModules Project
//-------------------------------------------------------------------------------------------------
#include "LiteStep.h"
#include "Scale.hpp"
#include "ScaleLogic.h"

#include <ShellScalingApi.h>
#include <string>

#pragma comment(lib, "shcore.lib")

namespace {
  bool sLoaded = false;
  std::wstring sRcValue;
  std::wstring sRegistryValue;
  int sStepPercent = 0;
  std::wstring sTestDpi;   // ScaleTestDpi, see Scale.hpp

  void Load() {
    if (sLoaded) {
      return;
    }
    sLoaded = true;

    WCHAR buffer[64] = L"";
    LiteStep::GetRCString(L"LSScale", buffer, L"", _countof(buffer));
    sRcValue = buffer;
    // A theme that only looks right at some scales (pixel art) sets LSScaleStep (percent).
    sStepPercent = LiteStep::GetRCInt(L"LSScaleStep", 0);

    WCHAR value[64] = L"";
    DWORD size = sizeof(value);
    if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\LiteStepTNG", L"Scale", RRF_RT_REG_SZ,
        nullptr, value, &size) == ERROR_SUCCESS) {
      sRegistryValue = value;
    } else {
      sRegistryValue.clear();
    }

    WCHAR test[512] = L"";
    size = sizeof(test);
    if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\LiteStepTNG", L"ScaleTestDpi", RRF_RT_REG_SZ,
        nullptr, test, &size) == ERROR_SUCCESS) {
      sTestDpi = test;
    } else {
      sTestDpi.clear();
    }
  }

  // The DPI ScaleTestDpi gives this monitor, or 0.
  UINT TestDpi(HMONITOR monitor) {
    if (sTestDpi.empty() || monitor == nullptr) {
      return 0;
    }
    MONITORINFOEXW info = {};
    info.cbSize = sizeof(info);
    if (!GetMonitorInfoW(monitor, &info)) {
      return 0;
    }
    const std::wstring device = std::wstring(info.szDevice) + L"=";
    const size_t at = sTestDpi.find(device);
    if (at == std::wstring::npos || (at > 0 && sTestDpi[at - 1] != L';')) {
      return 0;
    }
    return UINT(_wtoi(sTestDpi.c_str() + at + device.size()));
  }
}


float Scale::ForMonitor(HMONITOR monitor) {
  Load();
  UINT dpiX = 0, dpiY = 0;
  if (monitor == nullptr || FAILED(GetDpiForMonitor(monitor, MDT_EFFECTIVE_DPI, &dpiX, &dpiY))) {
    dpiX = 0;
  }
  if (const UINT test = TestDpi(monitor)) {
    dpiX = test;
  }
  return ScaleLogic::Snap(ScaleLogic::Resolve(sRcValue, sRegistryValue, dpiX), sStepPercent);
}


float Scale::ForRect(const RECT &rect) {
  return ForMonitor(MonitorFromRect(&rect, MONITOR_DEFAULTTOPRIMARY));
}


float Scale::MonitorDpiForRect(const RECT &rect) {
  UINT dpiX = 0, dpiY = 0;
  HMONITOR monitor = MonitorFromRect(&rect, MONITOR_DEFAULTTOPRIMARY);
  Load();
  if (const UINT test = TestDpi(monitor)) {
    return float(test) / 96.0f;
  }
  if (FAILED(GetDpiForMonitor(monitor, MDT_EFFECTIVE_DPI, &dpiX, &dpiY)) || dpiX == 0) {
    return 1.0f;
  }
  return float(dpiX) / 96.0f;
}


void Scale::Reload() {
  sLoaded = false;
}
