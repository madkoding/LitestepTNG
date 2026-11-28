//-------------------------------------------------------------------------------------------------
// /OSD/Messages.h
// The nModules Project
//
// Messages posted to the OSD module's message window. LiteStep's own LM_ messages start at
// WM_APP; Notify uses WM_APP + 0x3A0x.
//-------------------------------------------------------------------------------------------------
#pragma once

#include <windows.h>

// The master volume changed. wParam: percent 0..100, lParam: 1 = muted.
#define WM_OSD_VOLUME (WM_APP + 0x3B01)

// A brightness change. wParam: percent 0..100 or OSD_BRIGHTNESS_UNKNOWN, plus
// OSD_BRIGHTNESS_FROM_SYSTEM when Windows reported it (a laptop's own keys) rather than a
// bang. lParam: HMONITOR.
#define WM_OSD_BRIGHTNESS (WM_APP + 0x3B02)
#define OSD_BRIGHTNESS_UNKNOWN 0xFFFF
#define OSD_BRIGHTNESS_FROM_SYSTEM 0x10000

// The OSD window finished its exit animation.
#define WM_OSD_HIDDEN (WM_APP + 0x3B03)

// The default playback device changed: attach to the new one (from the UI thread).
#define WM_OSD_AUDIODEVICE (WM_APP + 0x3B04)
