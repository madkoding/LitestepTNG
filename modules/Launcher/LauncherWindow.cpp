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

#include <algorithm>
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


// --- Closing on a click outside ------------------------------------------------
// Losing the activation closes the box, but a click elsewhere does not always take it away
// (Popup.cpp found the same for menus on top of Explorer). So while the box is open a
// low-level mouse hook watches for button presses outside it and asks the module to close
// it. The click itself is not touched. No box open = no hook.
static HWND sOpenBox = nullptr;
static HHOOK sOutsideClickHook = nullptr;

static LRESULT CALLBACK OutsideClickProc(int code, WPARAM wParam, LPARAM lParam) {
  if (code == HC_ACTION && sOpenBox != nullptr &&
      (wParam == WM_LBUTTONDOWN || wParam == WM_RBUTTONDOWN || wParam == WM_MBUTTONDOWN)) {
    const MSLLHOOKSTRUCT *info = reinterpret_cast<const MSLLHOOKSTRUCT*>(lParam);
    if (GetAncestor(WindowFromPoint(info->pt), GA_ROOT) != sOpenBox) {
      // Handled on the module's thread, not in the hook. The window that was clicked takes
      // the foreground: nothing to give back.
      PostMessageW(gLSModule.GetMessageWindow(), WM_LAUNCHER_CLOSE, 0, 0);
    }
  }
  return CallNextHookEx(sOutsideClickHook, code, wParam, lParam);
}

static void WatchOutsideClicks(HWND box) {
  sOpenBox = box;
  if (sOutsideClickHook == nullptr) {
    HMODULE module = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
      reinterpret_cast<LPCWSTR>(&OutsideClickProc), &module);
    sOutsideClickHook = SetWindowsHookExW(WH_MOUSE_LL, OutsideClickProc, module, 0);
  }
}

static void StopWatchingOutsideClicks(HWND box) {
  if (sOpenBox == box) {
    sOpenBox = nullptr;
    if (sOutsideClickHook != nullptr) {
      UnhookWindowsHookEx(sOutsideClickHook);
      sOutsideClickHook = nullptr;
    }
  }
}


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
    , mCaretShown(false)
    , mSelected(-1)
    , mNextIconRequest(1) {
  mStateRender.Load(sInitData, mSettings);
  mWindowSettings.Load(mSettings, &sBoxDefaults);
  mTop = mSettings->GetFloat(L"Top", 25.0f);

  WCHAR buffer[MAX_LINE_LENGTH];
  mSettings->GetString(L"PlaceholderText", buffer, _countof(buffer), L"Search");
  mPlaceholderText = buffer;
  mSettings->GetString(L"EmptyText", buffer, _countof(buffer), L"No results");
  mEmptyText = buffer;
  mMaxResults = std::max(1, std::min(32, mSettings->GetInt(L"MaxResults", 8)));
  mRescanSeconds = mSettings->GetInt(L"RescanSeconds", 60);
  mItemsTop = mSettings->GetFloat(L"ItemsTop", 28.0f);
  mItemHeight = mSettings->GetFloat(L"ItemHeight", 20.0f);
  mPaddingBottom = mSettings->GetFloat(L"PaddingBottom", 4.0f);

  mWindow->Initialize(mWindowSettings, &mStateRender);

  // ModuleKit's windows never take the focus. This one is typed into.
  HWND window = mWindow->GetWindowHandle();
  SetWindowLongPtrW(window, GWL_EXSTYLE, GetWindowLongPtrW(window, GWL_EXSTYLE) & ~WS_EX_NOACTIVATE);

  mInput.reset(new Part(this, L"Input"));
  mCaret.reset(new Part(this, L"Caret"));
  mEmpty.reset(new Part(this, L"Empty"));
  mEmpty->GetWindow()->SetText(mEmptyText.c_str());
  mEmpty->GetWindow()->Hide();
  for (int i = 0; i < mMaxResults; ++i) {
    mRows.emplace_back(new ResultRow(this, i));
    mRows.back()->MoveTo(mItemsTop + i * mItemHeight);
  }
  SetQuery(L"");

  // Also after a refresh: the list belongs to the window.
  AppIndex::RequestScan();
}


LauncherWindow::~LauncherWindow() {
  StopWatchingOutsideClicks(mWindow->GetWindowHandle());
  StopCaretTimer();
  AppIndex::RequestIcons({}, 16);
  DestroyIcons();
}


void LauncherWindow::DestroyIcons() {
  for (auto &icon : mIcons) {
    DestroyIcon(icon.second);
  }
  mIcons.clear();
  mIconOrder.clear();
  mIconRequests.clear();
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
  // As high as the text field and the rows it shows (QueryChanged keeps it so).
  const float height = floorf((mItemsTop + float(mResults.size()) * mItemHeight + mPaddingBottom) * scale);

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
  // The box opens under the mouse's monitor, often under the pointer itself.
  GetCursorPos(&mLastMouse);
  mClickedTarget.clear();
  // Programs installed or removed since the list was read.
  if (AppIndex::AgeSeconds() > DWORD(std::max(0, mRescanSeconds))) {
    AppIndex::RequestScan();
  }
  {
    Window::UpdateLock lock(mWindow);
    SetQuery(L"");
    Place();
  }
  mWindow->Show();
  WindowActivation::ForceForeground(window);
  SetFocus(window);
  WatchOutsideClicks(window);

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
  StopWatchingOutsideClicks(mWindow->GetWindowHandle());
  StopCaretTimer();
  // Nothing to extract for a box nobody sees.
  mIconRequests.clear();
  AppIndex::RequestIcons({}, 16);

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

  QueryChanged();
}


/// <summary>
/// Runs the search and shows what it found: the rows, the selection, the box's height.
/// </summary>
void LauncherWindow::QueryChanged() {
  mResults = LauncherLogic::Search(mCandidates, mQuery, size_t(mMaxResults));
  const bool nothingFound = mResults.empty() && !LauncherLogic::Normalize(mQuery).empty() &&
    !mCandidates.empty();

  Window::UpdateLock lock(mWindow);
  for (size_t row = 0; row < mRows.size(); ++row) {
    if (row < mResults.size()) {
      const AppEntry &entry = mEntries[mResults[row]];
      mRows[row]->SetName(entry.name.c_str());
      auto icon = mIcons.find(entry.target);
      if (icon != mIcons.end()) {
        mRows[row]->SetIcon(icon->second);
        mIconOrder.remove(entry.target);
        mIconOrder.push_front(entry.target);
      }
    } else {
      mRows[row]->SetName(nullptr);
    }
    mRows[row]->SetSelected(false);
  }
  mSelected = mResults.empty() ? -1 : 0;
  if (mSelected == 0) {
    mRows[0]->SetSelected(true);
  }

  if (nothingFound) {
    mEmpty->GetWindow()->Show();
  } else {
    mEmpty->GetWindow()->Hide();
  }

  // The box is as high as what it shows. Its size is in screen pixels.
  const float rows = nothingFound ? 1.0f : float(mResults.size());
  const float height = floorf((mItemsTop + rows * mItemHeight + mPaddingBottom) * mWindow->GetScale());
  if (height != mWindow->GetSize().height) {
    mWindow->Resize(mWindow->GetSize().width, height);
  }
  mWindow->Repaint();

  RequestIcons();
}


/// <summary>
/// Asks the worker for the icons of the rows that have none yet.
/// </summary>
void LauncherWindow::RequestIcons() {
  std::vector<std::pair<LPARAM, std::wstring>> wanted;
  mIconRequests.clear();
  for (size_t index : mResults) {
    const std::wstring &target = mEntries[index].target;
    if (mIcons.find(target) == mIcons.end()) {
      const LPARAM id = mNextIconRequest++;
      mIconRequests[id] = target;
      wanted.emplace_back(id, target);
    }
  }
  // Always sent: an empty list drops the requests for rows that are no longer shown.
  AppIndex::RequestIcons(wanted, int(16.0f * mWindow->GetScale() + 0.5f));
}


void LauncherWindow::OnIcon(HICON icon, LPARAM requestId) {
  auto request = mIconRequests.find(requestId);
  if (request == mIconRequests.end() || mIcons.find(request->second) != mIcons.end()) {
    // For rows that are gone, or asked for twice.
    DestroyIcon(icon);
    return;
  }
  const std::wstring target = request->second;
  mIconRequests.erase(request);

  mIcons[target] = icon;
  mIconOrder.push_front(target);
  while (mIconOrder.size() > 64) {
    auto oldest = mIcons.find(mIconOrder.back());
    if (oldest != mIcons.end()) {
      DestroyIcon(oldest->second);
      mIcons.erase(oldest);
    }
    mIconOrder.pop_back();
  }

  for (size_t row = 0; row < mResults.size() && row < mRows.size(); ++row) {
    if (mEntries[mResults[row]].target == target) {
      mRows[row]->SetIcon(icon);
    }
  }
}


void LauncherWindow::OnIndex(LPARAM generation) {
  std::vector<AppEntry> entries;
  if (!AppIndex::TakeResult(generation, entries)) {
    return;
  }
  // What the person has chosen stays chosen: this list arrives on its own, a moment after
  // the box opened, when they may already have moved down the rows.
  std::wstring chosen;
  if (mSelected >= 0 && size_t(mSelected) < mResults.size()) {
    chosen = mEntries[mResults[mSelected]].target;
  }

  mEntries = std::move(entries);
  mCandidates.clear();
  mCandidates.reserve(mEntries.size());
  for (const AppEntry &entry : mEntries) {
    mCandidates.push_back({ entry.name, entry.launches });
  }
  // The rows point into the old list.
  mResults.clear();
  mIconRequests.clear();
  mClickedTarget.clear();
  if (mOpen) {
    QueryChanged();
    for (size_t row = 0; row < mResults.size(); ++row) {
      if (!chosen.empty() && mEntries[mResults[row]].target == chosen) {
        SelectRow(int(row));
        break;
      }
    }
  }
}


/// <summary>
/// The mouse moved over a row: that row is selected, if the pointer really moved.
/// </summary>
void LauncherWindow::MouseOverRow(int row) {
  POINT cursor;
  GetCursorPos(&cursor);
  if (cursor.x == mLastMouse.x && cursor.y == mLastMouse.y) {
    return;
  }
  mLastMouse = cursor;
  SelectRow(row);
}


void LauncherWindow::SelectRow(int row) {
  if (row == mSelected || row < 0 || size_t(row) >= mResults.size()) {
    return;
  }
  Window::UpdateLock lock(mWindow);
  if (mSelected >= 0 && size_t(mSelected) < mRows.size()) {
    mRows[mSelected]->SetSelected(false);
  }
  mSelected = row;
  mRows[mSelected]->SetSelected(true);
}


void LauncherWindow::StartRowLater(int row) {
  if (!mOpen || row < 0 || size_t(row) >= mResults.size()) {
    return;
  }
  // The program, not the row number: the rows may show something else by the time the
  // message is handled (a new list arrived, a key was typed).
  mClickedTarget = mEntries[mResults[row]].target;
  PostMessageW(gLSModule.GetMessageWindow(), WM_LAUNCHER_START, 0, 0);
}


void LauncherWindow::StartClicked() {
  const std::wstring clicked = mClickedTarget;
  mClickedTarget.clear();
  for (size_t row = 0; !clicked.empty() && row < mResults.size(); ++row) {
    if (mEntries[mResults[row]].target == clicked) {
      StartRow(int(row));
      return;
    }
  }
}


/// <summary>
/// Starts the program of a row and closes the box.
/// </summary>
void LauncherWindow::StartRow(int row) {
  if (!mOpen || row < 0 || size_t(row) >= mResults.size()) {
    return;
  }
  AppEntry &entry = mEntries[mResults[row]];
  AppIndex::CountLaunch(entry);
  mCandidates[mResults[row]].launches = entry.launches;
  const std::wstring target = entry.target;

  // The program takes the foreground: nothing to give back.
  Close(false);
  // On a thread of its own (LSExecuteEx): a slow start does not hold the shell.
  LiteStep::LSExecuteEx(nullptr, nullptr, target.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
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
    if (!mOpen) {
      return 0;
    }
    switch (wParam) {
    case VK_ESCAPE:
      Close(true);
      break;

    case VK_DOWN:
      if (!mResults.empty()) {
        SelectRow((mSelected + 1) % int(mResults.size()));
      }
      break;

    case VK_UP:
      if (!mResults.empty()) {
        SelectRow((mSelected + int(mResults.size()) - 1) % int(mResults.size()));
      }
      break;

    case VK_RETURN:
      StartRow(mSelected);
      break;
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

  case WM_CLOSE:
    // Alt+F4, now that the window has the keyboard: DefWindowProc would destroy the window
    // and leave the module without its box until the next recycle.
    Close(true);
    return 0;
  }

  mEventHandler->HandleMessage(window, message, wParam, lParam);
  return DefWindowProc(window, message, wParam, lParam);
}
