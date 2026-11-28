//-------------------------------------------------------------------------------------------------
// /OSD/VolumeWatcher.hpp
// The nModules Project
//
// Follows the master volume and mute of the default playback device, whatever changes them
// (keys, sliders, Windows' mixer, other programs), and posts WM_OSD_VOLUME on each change.
//-------------------------------------------------------------------------------------------------
#pragma once

#include <windows.h>

namespace VolumeWatcher {
  // Starts watching; changes are posted to notify. False when there is no audio device
  // service (no OSD for volume then).
  bool Start(HWND notify);

  // The default device changed (WM_OSD_AUDIODEVICE): watch the new one. UI thread only.
  void Reattach();

  void Stop();
}
