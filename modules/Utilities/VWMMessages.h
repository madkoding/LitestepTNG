//-------------------------------------------------------------------------------------------------
// /Utilities/VWMMessages.h
// The nModules Project
//
// What nVWM tells other modules. The message is registered by name and sent to LiteStep's
// main window, which forwards any message >= WM_USER to the modules that asked for it with
// LM_REGISTERMESSAGE (like the LM_ messages), so no change to lsapi is needed.
//-------------------------------------------------------------------------------------------------
#pragma once

#include <windows.h>

// Sent after nVWM switched desktops. wParam: the new desktop, zero-based. lParam: how many
// desktops there are. Not sent when VWM gathers windows on load or unload.
#define VWM_DESKTOP_CHANGED_MESSAGE L"LiteStepTNG.VWMDesktopChanged"

inline UINT VWMDesktopChangedMessage() {
  static const UINT message = RegisterWindowMessageW(VWM_DESKTOP_CHANGED_MESSAGE);
  return message;
}
