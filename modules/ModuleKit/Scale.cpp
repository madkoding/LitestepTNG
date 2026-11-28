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

  void Load() {
    if (sLoaded) {
      return;
    }
    sLoaded = true;

    WCHAR buffer[64] = L"";
    LiteStep::GetRCString(L"LSScale", buffer, L"", _countof(buffer));
    sRcValue = buffer;

    WCHAR value[64] = L"";
    DWORD size = sizeof(value);
    if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\LiteStepTNG", L"Scale", RRF_RT_REG_SZ,
        nullptr, value, &size) == ERROR_SUCCESS) {
      sRegistryValue = value;
    } else {
      sRegistryValue.clear();
    }
  }
}


float Scale::ForMonitor(HMONITOR monitor) {
  Load();
  UINT dpiX = 0, dpiY = 0;
  if (monitor == nullptr || FAILED(GetDpiForMonitor(monitor, MDT_EFFECTIVE_DPI, &dpiX, &dpiY))) {
    dpiX = 0;
  }
  return ScaleLogic::Resolve(sRcValue, sRegistryValue, dpiX);
}


float Scale::ForRect(const RECT &rect) {
  return ForMonitor(MonitorFromRect(&rect, MONITOR_DEFAULTTOPRIMARY));
}


float Scale::MonitorDpiForRect(const RECT &rect) {
  UINT dpiX = 0, dpiY = 0;
  HMONITOR monitor = MonitorFromRect(&rect, MONITOR_DEFAULTTOPRIMARY);
  if (FAILED(GetDpiForMonitor(monitor, MDT_EFFECTIVE_DPI, &dpiX, &dpiY)) || dpiX == 0) {
    return 1.0f;
  }
  return float(dpiX) / 96.0f;
}


bool Scale::IsAuto() {
  Load();
  // Two different DPIs give the same answer only when a fixed value is set.
  return ScaleLogic::Resolve(sRcValue, sRegistryValue, 96) !=
    ScaleLogic::Resolve(sRcValue, sRegistryValue, 192);
}


void Scale::Reload() {
  sLoaded = false;
}
