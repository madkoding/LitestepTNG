//-------------------------------------------------------------------------------------------------
// /Launcher/LauncherWindow.cpp
// The nModules Project
//
// The launcher's box.
//-------------------------------------------------------------------------------------------------
#include "LauncherWindow.hpp"
#include "LauncherLogic.h"
#include "Messages.h"

#include "../ModuleKit/LiteStep.h"
#include "../ModuleKit/LSModule.hpp"
#include "../ModuleKit/Scale.hpp"
#include "../Utilities/WindowActivation.h"

#include <cmath>

#include <dwmapi.h>
#pragma comment(lib, "dwmapi.lib")

extern LSModule gLSModule;

// Above everything and hidden until asked for. What it shows is typed by the user or is the
// name of a program: never parsed for [dynamic text].
static const WindowSettings sBoxDefaults([] (WindowSettings &defaults) {
  defaults.width = 360;
  defaults.height = 36;
  defaults.alwaysOnTop = true;
  defaults.evaluateText = false;
});

static const WindowSettings sPartDefaults([] (WindowSettings &defaults) {
  defaults.clickThrough = true;
  defaults.evaluateText = false;
});

static const StateRender<LauncherWindow::States>::InitData sInitData(
    [] (StateRender<LauncherWindow::States>::InitData &initData) {
  initData[LauncherWindow::States::Placeholder].prefix = L"Placeholder";
  // Nothing is painted unless the theme says so.
  for (auto &state : initData) {
    state.defaults.brushSettings[::State::BrushType::Background].color = Color::Create(0x00000000);
  }
});


/// <summary>
/// The window a person would say they were in: the highest one in the stacking order that is
/// another program's, visible, not minimized and able to take the focus.
/// </summary>
static HWND TopUserWindow() {
  HWND found = nullptr;
  EnumWindows([] (HWND window, LPARAM data) -> BOOL {
    DWORD process = 0;
    GetWindowThreadProcessId(window, &process);
    const LONG_PTR exStyle = GetWindowLongPtrW(window, GWL_EXSTYLE);
    BOOL cloaked = FALSE;
    RECT rect;
    if (process == GetCurrentProcessId() || !IsWindowVisible(window) || IsIconic(window) ||
        (exStyle & (WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE)) != 0 ||
        (SUCCEEDED(DwmGetWindowAttribute(window, DWMWA_CLOAKED, &cloaked, sizeof(cloaked))) && cloaked) ||
        !GetWindowRect(window, &rect) || IsRectEmpty(&rect)) {
      return TRUE;
    }
    *reinterpret_cast<HWND*>(data) = window;
    return FALSE;
  }, LPARAM(&found));
  return found;
}


LauncherWindow::Part::Part(LauncherWindow *box, LPCWSTR name) : Drawable(box, name) {
  mStateRender.Load(sInitData, mSettings);
  WindowSettings windowSettings;
  windowSettings.Load(mSettings, &sPartDefaults);
  mWindow->Initialize(windowSettings, &mStateRender);
  mWindow->Show();
}


LRESULT WINAPI LauncherWindow::Part::HandleMessage(HWND window, UINT message, WPARAM wParam,
    LPARAM lParam, LPVOID) {
  // The keys are the box's: ModuleKit gives them to the part under the mouse and to the box.
  if (message >= WM_KEYFIRST && message <= WM_KEYLAST) {
    return 0;
  }
  mEventHandler->HandleMessage(window, message, wParam, lParam);
  return DefWindowProc(window, message, wParam, lParam);
}


LauncherWindow::LauncherWindow()
    : Drawable(L"Launcher")
    , mOpen(false)
    , mLeaving(false)
    , mOpenWhenHidden(false)
    , mPreviousForeground(nullptr)
    , mCaretTimer(0)
    , mCaretShown(false) {
  mStateRender.Load(sInitData, mSettings);
  mWindowSettings.Load(mSettings, &sBoxDefaults);
  mTop = mSettings->GetFloat(L"Top", 25.0f);

  WCHAR buffer[MAX_LINE_LENGTH];
  mSettings->GetString(L"PlaceholderText", buffer, _countof(buffer), L"Search");
  mPlaceholderText = buffer;

  mWindow->Initialize(mWindowSettings, &mStateRender);

  // ModuleKit's windows never take the focus. This one is typed into.
  HWND window = mWindow->GetWindowHandle();
  SetWindowLongPtrW(window, GWL_EXSTYLE, GetWindowLongPtrW(window, GWL_EXSTYLE) & ~WS_EX_NOACTIVATE);

  mInput.reset(new Part(this, L"Input"));
  mCaret.reset(new Part(this, L"Caret"));
  SetQuery(L"");
}


LauncherWindow::~LauncherWindow() {
  StopCaretTimer();
}


/// <summary>
/// Centred on the work area of the monitor under the mouse, mTop percent of its height down.
/// </summary>
void LauncherWindow::Place() {
  POINT cursor;
  GetCursorPos(&cursor);
  HMONITOR monitor = MonitorFromPoint(cursor, MONITOR_DEFAULTTOPRIMARY);
  MONITORINFO info = { sizeof(MONITORINFO) };
  GetMonitorInfoW(monitor, &info);

  // The theme's size is in layout units, at that monitor's UI scale. Percentages measure the
  // primary monitor, as for every top-level window.
  const float scale = Scale::ForMonitor(monitor);
  const POINT origin = { 0, 0 };
  MONITORINFO primary = { sizeof(MONITORINFO) };
  GetMonitorInfoW(MonitorFromPoint(origin, MONITOR_DEFAULTTOPRIMARY), &primary);
  const float width = mWindowSettings.width.Evaluate(
    float(primary.rcMonitor.right - primary.rcMonitor.left), scale);
  const float height = mWindowSettings.height.Evaluate(
    float(primary.rcMonitor.bottom - primary.rcMonitor.top), scale);

  const RECT &area = info.rcWork;
  const float x = floorf(area.left + (area.right - area.left - width) / 2.0f);
  const float y = floorf(area.top + (area.bottom - area.top) * mTop / 100.0f);
  mWindow->SetPosition(x, y, width, height);
}


void LauncherWindow::Toggle() {
  if (mLeaving) {
    mOpenWhenHidden = !mOpenWhenHidden;
  } else if (mOpen) {
    Close(true);
  } else {
    Open();
  }
}


void LauncherWindow::Open() {
  if (mLeaving) {
    mOpenWhenHidden = true;
    return;
  }
  if (mOpen) {
    return;
  }
  mOpen = true;

  HWND window = mWindow->GetWindowHandle();
  mPreviousForeground = GetForegroundWindow();
  if (mPreviousForeground == window) {
    mPreviousForeground = nullptr;
  }
  {
    Window::UpdateLock lock(mWindow);
    Place();
    SetQuery(L"");
  }
  mWindow->Show();
  WindowActivation::ForceForeground(window);
  SetFocus(window);

  ShowCaret(true);
  const UINT blink = GetCaretBlinkTime();
  if (blink != 0 && blink != INFINITE) {
    mCaretTimer = mWindow->SetCallbackTimer(blink, this);
  }
}


void LauncherWindow::Close(bool restoreForeground) {
  if (!mOpen) {
    mOpenWhenHidden = false;
    return;
  }
  mOpen = false;
  StopCaretTimer();

  mLeaving = true;
  mWindow->HideAnimated([] () {
    PostMessageW(gLSModule.GetMessageWindow(), WM_LAUNCHER_HIDDEN, 0, 0);
  });

  if (restoreForeground && GetForegroundWindow() == mWindow->GetWindowHandle()) {
    // A bang run from a command line opens the box while the foreground is changing hands:
    // what was remembered may be nothing, or a window that no longer exists.
    HWND target = mPreviousForeground;
    if (target == nullptr || !IsWindow(target) || !IsWindowVisible(target)) {
      target = TopUserWindow();
    }
    if (target != nullptr) {
      WindowActivation::ForceForeground(target);
    }
  }
  mPreviousForeground = nullptr;
}


void LauncherWindow::OnHidden() {
  mLeaving = false;
  if (mOpenWhenHidden) {
    mOpenWhenHidden = false;
    Open();
  }
}


/// <summary>
/// Sets the typed text, shows it (or the placeholder) and puts the caret after it.
/// </summary>
void LauncherWindow::SetQuery(const std::wstring &query) {
  mQuery = query;

  Window::UpdateLock lock(mWindow);
  Window *input = mInput->GetWindow();
  // Measured with the typed text, also when the placeholder is what will be shown.
  input->SetText(mQuery.c_str());
  SIZE size = { 0, 0 };
  const D2D1_RECT_F field = input->GetDrawingRect();
  const D2D1_RECT_F box = mWindow->GetDrawingRect();
  input->GetDesiredSize(int(field.right - field.left), int(field.bottom - field.top), &size);

  if (mQuery.empty()) {
    mInput->GetStateRender().ActivateState(States::Placeholder, input);
    input->SetText(mPlaceholderText.c_str());
  } else {
    mInput->GetStateRender().ClearState(States::Placeholder, input);
  }
  input->Repaint();

  // The theme gives the caret its size and its Y; X follows the text.
  Window *caret = mCaret->GetWindow();
  const D2D1_RECT_F caretRect = caret->GetDrawingRect();
  caret->Move((field.left - box.left) + float(size.cx), caretRect.top - box.top);
  ShowCaret(true);
}


void LauncherWindow::OnChar(wchar_t character) {
  switch (character) {
  case 0x08:  // Backspace
    SetQuery(LauncherLogic::DeleteChar(mQuery));
    break;

  case 0x7F:  // Ctrl+Backspace
    SetQuery(LauncherLogic::DeleteWord(mQuery));
    break;

  case 0x16:  // Ctrl+V
    Paste();
    break;

  default:
    if (character >= 0x20) {
      SetQuery(LauncherLogic::Append(mQuery, std::wstring(1, character)));
    }
    break;
  }
}


/// <summary>
/// Appends the clipboard's text, up to its first line break.
/// </summary>
void LauncherWindow::Paste() {
  if (!IsClipboardFormatAvailable(CF_UNICODETEXT) || !OpenClipboard(mWindow->GetWindowHandle())) {
    return;
  }
  std::wstring text;
  if (HANDLE data = GetClipboardData(CF_UNICODETEXT)) {
    if (LPCWSTR chars = static_cast<LPCWSTR>(GlobalLock(data))) {
      // No more than the field can take, and never past the end of the block.
      const size_t available = GlobalSize(data) / sizeof(WCHAR);
      size_t length = 0;
      while (length < available && length < LauncherLogic::MaxQueryLength && chars[length] != L'\0') {
        ++length;
      }
      text.assign(chars, length);
      GlobalUnlock(data);
    }
  }
  CloseClipboard();
  if (!text.empty()) {
    SetQuery(LauncherLogic::Append(mQuery, text));
  }
}


void LauncherWindow::ShowCaret(bool show) {
  mCaretShown = show;
  if (show) {
    mCaret->GetWindow()->Show();
  } else {
    mCaret->GetWindow()->Hide();
  }
}


void LauncherWindow::StopCaretTimer() {
  if (mCaretTimer != 0) {
    mWindow->ClearCallbackTimer(mCaretTimer);
    mCaretTimer = 0;
  }
}


LRESULT WINAPI LauncherWindow::HandleMessage(HWND window, UINT message, WPARAM wParam, LPARAM lParam,
    LPVOID) {
  switch (message) {
  case WM_TIMER:
    if (wParam == mCaretTimer) {
      ShowCaret(!mCaretShown);
      return 0;
    }
    break;

  case WM_CHAR:
    if (mOpen) {
      OnChar(wchar_t(wParam));
    }
    return 0;

  case WM_KEYDOWN:
    if (mOpen && wParam == VK_ESCAPE) {
      Close(true);
    }
    return 0;

  case WM_ACTIVATE:
    // Another window took the foreground (Alt+Tab, a program that opened).
    if (LOWORD(wParam) == WA_INACTIVE && mOpen) {
      Close(false);
    }
    return 0;

  case WM_MOUSEACTIVATE:
    return MA_ACTIVATE;
  }

  mEventHandler->HandleMessage(window, message, wParam, lParam);
  return DefWindowProc(window, message, wParam, lParam);
}
