//-------------------------------------------------------------------------------------------------
// /Launcher/Messages.h
// The nModules Project
//
// Messages posted to the launcher module's message window. LiteStep's own LM_ messages start
// at WM_APP; Notify uses WM_APP + 0x3A0x and OSD WM_APP + 0x3B0x.
//-------------------------------------------------------------------------------------------------
#pragma once

#include <windows.h>

// The box finished its exit animation.
#define WM_LAUNCHER_HIDDEN (WM_APP + 0x3C01)

// Close the box. wParam: 1 = give the foreground back to the window that had it.
#define WM_LAUNCHER_CLOSE (WM_APP + 0x3C02)

// The worker finished a list of programs. lParam: its generation.
#define WM_LAUNCHER_INDEX (WM_APP + 0x3C03)

// The worker extracted an icon. wParam: the HICON (the receiver owns it), lParam: request id.
#define WM_LAUNCHER_ICON (WM_APP + 0x3C04)

// A result row was clicked: start the program the box noted (LauncherWindow::StartClicked).
#define WM_LAUNCHER_START (WM_APP + 0x3C05)
