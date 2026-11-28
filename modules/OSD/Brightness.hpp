//-------------------------------------------------------------------------------------------------
// /OSD/Brightness.hpp
// The nModules Project
//
// Changes a monitor's brightness on a worker thread: DDC/CI (external monitors) through
// dxva2, else WMI (laptop panels). Each change applied is posted as WM_OSD_BRIGHTNESS.
// Also listens to WMI's brightness events, so a laptop's own keys show the OSD.
//-------------------------------------------------------------------------------------------------
#pragma once

#include "OsdLogic.h"

#include <windows.h>

namespace Brightness {
  void Start(HWND notify);
  void Stop();

  // Queues a change for one monitor. Requests still waiting for the same monitor are merged
  // (a held key does not pile up slow DDC/CI calls). showOsd: post the result (false for the
  // other monitors of an "all" request).
  void Request(HMONITOR monitor, const OsdLogic::BrightnessArgs &args, bool showOsd);
}
