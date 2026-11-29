//-------------------------------------------------------------------------------------------------
// /Tiling/ModuleEntry.cpp
// The nModules Project
//
// nTiling entry points. Two things for the windows of other programs, both off unless the
// theme (or personal.rc) turns them on:
//
// 1. A border around the active window.
//      TilingBorder true            TilingBorderColor #FF4CC2FF     TilingBorderWidth 2
//      TilingBorderRadius 8         TilingBorderGap 0
//
// 2. Tiling: the windows of each monitor share its work area without overlapping.
//      TilingEnabled true
//      TilingLayout Dwindle|MasterStack|Columns|Grid|Monocle       (default Dwindle)
//      TilingRatio 55               the first window's share, percent (Dwindle, MasterStack)
//      TilingOuterGap 8             px between the work area's edge and the windows
//      TilingInnerGap 8             px between two windows
//      TilingNewWindow End|Master   where a new window goes in the order (default End)
//      TilingDefault Tile|Float     what happens to a window no rule names (default Tile)
//      *TilingRule Float|Tile Class|Exe|Title <text>
//                                   Class and Exe must match (case does not matter), Title
//                                   must contain the text. The first rule that fits wins.
//
// Bangs (they act on the monitor of the active window):
//      !TilingToggle | !TilingOn | !TilingOff     off puts every window back where it was
//      !TilingLayout <name> | next
//      !TilingRatio <percent> | +n | -n
//      !TilingFloat                 takes the active window out of the tiling, or back in
//      !TilingSwap next|prev|master moves the active window in the order
//      !TilingFocus next|prev       activates the next tiled window
//      !TilingRetile                lays the windows out again
//
// What is tiled: visible, resizable top-level windows with a title bar that are not
// minimized, maximized, owned (dialogs), tool windows, cloaked, LiteStep's own or run as
// administrator (Windows does not let them be moved from here). A maximized window is left
// alone and the others keep their places under it.
//
// Windows are only followed (out-of-context WinEvent hooks) and moved (SetWindowPos); a
// window that is dragged or resized by hand snaps back when the mouse lets go, or changes
// places with the window it was dropped on.
//-------------------------------------------------------------------------------------------------
#include "../ModuleKit/LiteStep.h"
#include "../ModuleKit/LSModule.hpp"
#include "../ModuleKit/Settings.hpp"
#include "../ModuleKit/LiteralColorVal.hpp"
#include "../Utilities/WindowActivation.h"

#include "Border.hpp"
#include "TilingLogic.h"
#include "Version.h"

#include <dwmapi.h>
#include <algorithm>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

// The LSModule class.
LSModule gLSModule(TEXT(MODULE_NAME), TEXT(MODULE_AUTHOR), MakeVersion(MODULE_VERSION));

// The messages we want from the core.
static UINT gLSMessages[] = { LM_GETREVID, LM_REFRESH, 0 };

namespace {
  struct Rule {
    bool tile;
    enum class Kind { Class, Exe, Title } kind;
    std::wstring text;
  };

  struct MonitorState {
    TilingLogic::Layout layout;
    double ratio;
    std::vector<HWND> order;   // the tiled windows, first = master
    std::vector<HWND> applied; // the order the windows were last laid out in
    bool dirty;                // lay out again even if the order is the same
  };

  // Settings.
  bool sEnabled = false;
  bool sBorderEnabled = false;
  TilingLogic::Layout sDefaultLayout = TilingLogic::Layout::Dwindle;
  double sDefaultRatio = 0.55;
  int sOuterGap = 8, sInnerGap = 8;
  bool sNewWindowIsMaster = false;
  bool sDefaultTile = true;
  std::vector<Rule> sRules;

  // State.
  std::map<HMONITOR, MonitorState> sMonitors;
  std::set<HWND> sFloating; // taken out by !TilingFloat
  std::unique_ptr<Border> sBorder;
  std::vector<HWINEVENTHOOK> sHooks;

  const UINT_PTR kRetileTimer = 1;   // a change is settled a moment later, once
  const UINT_PTR kWatchdogTimer = 2; // changes that come without an event (maximize, a new monitor)

  // Where a window was before it was first tiled, kept on the window itself so that it
  // survives a recycle: two properties of 32 + 32 bits.
  const WCHAR kHomePos[] = L"LSTileHomePos";
  const WCHAR kHomeSize[] = L"LSTileHomeSize";
  const ULONG_PTR kHomeBias = 0x40000000; // keeps a stored value from being 0 ("no property")


  long IntegrityLevel(HANDLE process) {
    long level = -1;
    HANDLE token = nullptr;
    if (OpenProcessToken(process, TOKEN_QUERY, &token)) {
      BYTE buffer[sizeof(TOKEN_MANDATORY_LABEL) + SECURITY_MAX_SID_SIZE];
      DWORD size = 0;
      if (GetTokenInformation(token, TokenIntegrityLevel, buffer, sizeof(buffer), &size)) {
        PSID sid = ((TOKEN_MANDATORY_LABEL *)buffer)->Label.Sid;
        level = (long)*GetSidSubAuthority(sid, *GetSidSubAuthorityCount(sid) - 1);
      }
      CloseHandle(token);
    }
    return level;
  }


  // Windows refuses to move the windows of a program of a higher integrity level (run as
  // administrator), and says nothing: such a window would be counted and never placed.
  bool CanControl(DWORD processId) {
    static const long ownLevel = IntegrityLevel(GetCurrentProcess());
    static std::map<DWORD, bool> cache; // a process does not change its level
    auto known = cache.find(processId);
    if (known != cache.end()) {
      return known->second;
    }
    bool can = false;
    if (HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, processId)) {
      long level = IntegrityLevel(process);
      CloseHandle(process);
      can = level >= 0 && level <= ownLevel;
    }
    if (cache.size() > 512) {
      cache.clear();
    }
    cache[processId] = can;
    return can;
  }


  std::wstring ExeName(DWORD processId) {
    std::wstring name;
    if (HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, processId)) {
      WCHAR path[MAX_PATH];
      DWORD length = _countof(path);
      if (QueryFullProcessImageNameW(process, 0, path, &length)) {
        LPCWSTR file = wcsrchr(path, L'\\');
        name = file ? file + 1 : path;
      }
      CloseHandle(process);
    }
    return name;
  }


  bool ContainsNoCase(const std::wstring &text, const std::wstring &part) {
    if (part.empty()) {
      return true;
    }
    auto found = std::search(text.begin(), text.end(), part.begin(), part.end(),
      [] (wchar_t a, wchar_t b) { return towlower(a) == towlower(b); });
    return found != text.end();
  }


  // What the rules say about a window: tile it or leave it.
  bool RulesSayTile(HWND window, DWORD processId) {
    if (sRules.empty()) {
      return sDefaultTile;
    }
    WCHAR className[256] = L"", title[256] = L"";
    GetClassNameW(window, className, _countof(className));
    std::wstring exe; // read only if a rule asks
    bool haveTitle = false;
    for (const Rule &rule : sRules) {
      bool fits = false;
      switch (rule.kind) {
      case Rule::Kind::Class:
        fits = _wcsicmp(rule.text.c_str(), className) == 0;
        break;
      case Rule::Kind::Exe:
        if (exe.empty()) {
          exe = ExeName(processId);
        }
        fits = _wcsicmp(rule.text.c_str(), exe.c_str()) == 0;
        break;
      case Rule::Kind::Title:
        if (!haveTitle) {
          GetWindowTextW(window, title, _countof(title));
          haveTitle = true;
        }
        fits = ContainsNoCase(title, rule.text);
        break;
      }
      if (fits) {
        return rule.tile;
      }
    }
    return sDefaultTile;
  }


  bool VisibleRect(HWND window, RECT *rect) {
    if (SUCCEEDED(DwmGetWindowAttribute(window, DWMWA_EXTENDED_FRAME_BOUNDS, rect, sizeof(*rect)))) {
      return true;
    }
    return GetWindowRect(window, rect) != FALSE;
  }


  // A window of another program that the user sees as an application window.
  bool IsApplicationWindow(HWND window) {
    if (!IsWindow(window) || !IsWindowVisible(window) || IsIconic(window)) {
      return false;
    }
    const LONG_PTR style = GetWindowLongPtrW(window, GWL_STYLE);
    const LONG_PTR exStyle = GetWindowLongPtrW(window, GWL_EXSTYLE);
    if ((style & WS_CHILD) || (exStyle & (WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE))) {
      return false;
    }
    if (GetWindow(window, GW_OWNER) != nullptr) {
      return false;
    }
    DWORD cloaked = 0;
    if (SUCCEEDED(DwmGetWindowAttribute(window, DWMWA_CLOAKED, &cloaked, sizeof(cloaked))) && cloaked != 0) {
      return false;
    }
    DWORD processId = 0;
    GetWindowThreadProcessId(window, &processId);
    if (processId == GetCurrentProcessId()) {
      return false;
    }
    if (window == GetShellWindow()) {
      return false;
    }
    WCHAR className[64] = L"";
    GetClassNameW(window, className, _countof(className));
    static const LPCWSTR kShellClasses[] = { L"Progman", L"WorkerW", L"Shell_TrayWnd",
      L"Shell_SecondaryTrayWnd", L"Windows.UI.Core.CoreWindow", L"XamlExplorerHostIslandWindow" };
    for (LPCWSTR shellClass : kShellClasses) {
      if (_wcsicmp(className, shellClass) == 0) {
        return false;
      }
    }
    return true;
  }


  // The monitor a window is tiled on, or null when it is not to be tiled.
  HMONITOR TileMonitor(HWND window) {
    if (!IsApplicationWindow(window) || IsZoomed(window) || sFloating.count(window)) {
      return nullptr;
    }
    const LONG_PTR style = GetWindowLongPtrW(window, GWL_STYLE);
    if ((style & WS_THICKFRAME) == 0 || (style & WS_CAPTION) != WS_CAPTION) {
      return nullptr; // fixed size, or no title bar: a dialog, a splash screen, a game
    }
    DWORD processId = 0;
    GetWindowThreadProcessId(window, &processId);
    if (!CanControl(processId) || !RulesSayTile(window, processId)) {
      return nullptr;
    }
    // A window nVWM parked on another desktop is far outside every monitor.
    return MonitorFromWindow(window, MONITOR_DEFAULTTONULL);
  }


  MonitorState &StateOf(HMONITOR monitor) {
    auto found = sMonitors.find(monitor);
    if (found == sMonitors.end()) {
      MonitorState fresh = { sDefaultLayout, sDefaultRatio, {}, {}, true };
      found = sMonitors.emplace(monitor, fresh).first;
    }
    return found->second;
  }


  void RememberHome(HWND window) {
    if (GetPropW(window, kHomeSize) != nullptr) {
      return; // already tiled once: the first place is the one to go back to
    }
    WINDOWPLACEMENT placement = { sizeof(placement) };
    RECT rect;
    if (!GetWindowRect(window, &rect)) {
      return;
    }
    const ULONG_PTR pos = (ULONG_PTR(ULONG(rect.left)) << 32) | ULONG(rect.top);
    const ULONG_PTR size = (ULONG_PTR(ULONG(rect.right - rect.left)) << 32) | ULONG(rect.bottom - rect.top);
    SetPropW(window, kHomePos, HANDLE(pos + kHomeBias));
    SetPropW(window, kHomeSize, HANDLE(size + kHomeBias));
  }


  void GoHome(HWND window) {
    HANDLE pos = GetPropW(window, kHomePos), size = GetPropW(window, kHomeSize);
    RemovePropW(window, kHomePos);
    RemovePropW(window, kHomeSize);
    if (!pos || !size || !IsWindow(window) || IsIconic(window) || IsZoomed(window)) {
      return;
    }
    const ULONG_PTR p = ULONG_PTR(pos) - kHomeBias, s = ULONG_PTR(size) - kHomeBias;
    SetWindowPos(window, nullptr, int(LONG(p >> 32)), int(LONG(p & 0xFFFFFFFF)),
      int(LONG(s >> 32)), int(LONG(s & 0xFFFFFFFF)), SWP_NOZORDER | SWP_NOACTIVATE | SWP_ASYNCWINDOWPOS);
  }


  TilingLogic::Rect ToLogic(const RECT &r) {
    TilingLogic::Rect out = { r.left, r.top, r.right, r.bottom };
    return out;
  }


  std::vector<TilingLogic::Rect> TilesOf(HMONITOR monitor, const MonitorState &state) {
    MONITORINFO info = { sizeof(info) };
    if (!GetMonitorInfoW(monitor, &info)) {
      return std::vector<TilingLogic::Rect>();
    }
    return TilingLogic::Arrange(state.layout, int(state.order.size()), ToLogic(info.rcWork),
      sOuterGap, sInnerGap, state.ratio);
  }


  /// Brings the order of every monitor up to date with the windows that exist, and lays
  /// out the monitors whose windows changed (or that are marked dirty).
  void Retile() {
    if (!sEnabled) {
      return;
    }

    // Which windows are tiled where, in z-order (top first).
    std::map<HMONITOR, std::vector<HWND>> present;
    EnumWindows([] (HWND window, LPARAM lParam) -> BOOL {
      auto &out = *reinterpret_cast<std::map<HMONITOR, std::vector<HWND>>*>(lParam);
      if (HMONITOR monitor = TileMonitor(window)) {
        out[monitor].push_back(window);
      }
      return TRUE;
    }, reinterpret_cast<LPARAM>(&present));

    // Monitors that lost every window still need their state brought up to date.
    for (auto &entry : sMonitors) {
      present[entry.first];
    }

    for (auto &entry : present) {
      const HMONITOR monitor = entry.first;
      const std::vector<HWND> &windows = entry.second;
      MonitorState &state = StateOf(monitor);

      // Keep the known order, drop what left, add what is new.
      std::vector<HWND> order;
      for (HWND window : state.order) {
        if (std::find(windows.begin(), windows.end(), window) != windows.end()) {
          order.push_back(window);
        }
      }
      // New windows, bottom of the z-order first, so that at start-up the window on top
      // ends up as the master (or the last, with TilingNewWindow End).
      for (auto it = windows.rbegin(); it != windows.rend(); ++it) {
        if (std::find(order.begin(), order.end(), *it) == order.end()) {
          if (sNewWindowIsMaster) {
            order.insert(order.begin(), *it);
          } else {
            order.push_back(*it);
          }
        }
      }
      state.order = order;

      if (!state.dirty && state.order == state.applied) {
        continue;
      }
      state.dirty = false;
      state.applied = state.order;

      const std::vector<TilingLogic::Rect> tiles = TilesOf(monitor, state);
      for (size_t i = 0; i < state.order.size() && i < tiles.size(); ++i) {
        HWND window = state.order[i];
        RECT now, visible;
        if (!GetWindowRect(window, &now) || !VisibleRect(window, &visible)) {
          continue;
        }
        RememberHome(window);
        const TilingLogic::Rect target = TilingLogic::WithInvisibleBorder(tiles[i], ToLogic(now), ToLogic(visible));
        if (target != ToLogic(now)) {
          // Asynchronous: a program that is not answering must not stall the shell.
          SetWindowPos(window, nullptr, target.left, target.top, target.Width(), target.Height(),
            SWP_NOZORDER | SWP_NOACTIVATE | SWP_ASYNCWINDOWPOS);
        }
      }
    }

    // Forget monitors that are gone.
    for (auto it = sMonitors.begin(); it != sMonitors.end();) {
      MONITORINFO info = { sizeof(info) };
      it = GetMonitorInfoW(it->first, &info) ? std::next(it) : sMonitors.erase(it);
    }
  }


  void ScheduleRetile(bool everything = false) {
    if (everything) {
      for (auto &entry : sMonitors) {
        entry.second.dirty = true;
      }
    }
    if (sEnabled) {
      SetTimer(gLSModule.GetMessageWindow(), kRetileTimer, 60, nullptr);
    }
  }


  void RestoreAll() {
    EnumWindows([] (HWND window, LPARAM) -> BOOL {
      if (GetPropW(window, kHomeSize) != nullptr) {
        GoHome(window);
      }
      return TRUE;
    }, 0);
    sMonitors.clear();
  }


  void SetEnabled(bool enabled) {
    if (enabled == sEnabled) {
      return;
    }
    sEnabled = enabled;
    if (sEnabled) {
      ScheduleRetile(true);
    } else {
      KillTimer(gLSModule.GetMessageWindow(), kRetileTimer);
      RestoreAll();
    }
  }


  void UpdateBorder() {
    if (!sBorder) {
      return;
    }
    HWND active = GetForegroundWindow();
    RECT visible;
    if (!sBorderEnabled || !active || !IsApplicationWindow(active) || IsZoomed(active) ||
        !VisibleRect(active, &visible)) {
      sBorder->Hide();
      return;
    }
    // A window that covers its monitor (a game, a video) gets no outline.
    MONITORINFO info = { sizeof(info) };
    if (GetMonitorInfoW(MonitorFromWindow(active, MONITOR_DEFAULTTONEAREST), &info) &&
        visible.left <= info.rcMonitor.left && visible.top <= info.rcMonitor.top &&
        visible.right >= info.rcMonitor.right && visible.bottom >= info.rcMonitor.bottom) {
      sBorder->Hide();
      return;
    }
    sBorder->Follow(active, visible);
  }


  // The state of the monitor the active window is on, and that window's place in it (-1).
  MonitorState *ActiveState(HWND *active, int *index) {
    *active = GetForegroundWindow();
    *index = -1;
    if (!*active) {
      return nullptr;
    }
    HMONITOR monitor = MonitorFromWindow(*active, MONITOR_DEFAULTTONEAREST);
    MonitorState &state = StateOf(monitor);
    auto found = std::find(state.order.begin(), state.order.end(), *active);
    if (found != state.order.end()) {
      *index = int(found - state.order.begin());
    }
    return &state;
  }


  /// A window was dropped after a drag or a resize: change places with the window under
  /// the mouse, if any, and put everything back on the grid.
  void DragEnded(HWND window) {
    if (!sEnabled) {
      return;
    }
    POINT cursor;
    GetCursorPos(&cursor);
    HMONITOR monitor = MonitorFromPoint(cursor, MONITOR_DEFAULTTONEAREST);
    MonitorState &state = StateOf(monitor);
    auto dragged = std::find(state.order.begin(), state.order.end(), window);
    if (dragged != state.order.end()) {
      const int over = TilingLogic::HitTest(TilesOf(monitor, state), cursor.x, cursor.y);
      if (over >= 0 && over < int(state.order.size()) && state.order[size_t(over)] != window) {
        std::iter_swap(dragged, state.order.begin() + over);
      }
    }
    ScheduleRetile(true);
  }


  void CALLBACK WinEventProc(HWINEVENTHOOK, DWORD event, HWND window, LONG object, LONG child, DWORD, DWORD) {
    if (object != OBJID_WINDOW || child != CHILDID_SELF || window == nullptr) {
      return;
    }
    switch (event) {
    case EVENT_SYSTEM_FOREGROUND:
      UpdateBorder();
      return;

    case EVENT_OBJECT_LOCATIONCHANGE:
      // Only the outline follows a moving window; the tiling waits for the drag to end.
      if (sBorderEnabled && window == GetForegroundWindow()) {
        UpdateBorder();
      }
      return;

    case EVENT_SYSTEM_MOVESIZEEND:
      DragEnded(window);
      UpdateBorder();
      return;

    case EVENT_OBJECT_DESTROY:
      sFloating.erase(window);
      // fall through
    case EVENT_OBJECT_SHOW:
    case EVENT_OBJECT_HIDE:
    case EVENT_OBJECT_CLOAKED:
    case EVENT_OBJECT_UNCLOAKED:
    case EVENT_SYSTEM_MINIMIZESTART:
    case EVENT_SYSTEM_MINIMIZEEND:
      if ((GetWindowLongPtrW(window, GWL_STYLE) & WS_CHILD) == 0 || event == EVENT_OBJECT_DESTROY) {
        ScheduleRetile();
        if (sBorderEnabled) {
          UpdateBorder();
        }
      }
      return;
    }
  }


  void Hook(DWORD first, DWORD last) {
    HWINEVENTHOOK hook = SetWinEventHook(first, last, nullptr, WinEventProc, 0, 0,
      WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
    if (hook != nullptr) {
      sHooks.push_back(hook);
    }
  }


  void LoadSettings() {
    using namespace LiteStep;

    sBorderEnabled = GetRCBoolDef(L"TilingBorder", FALSE) != FALSE;
    Border::Look look;
    {
      Settings settings(L"Tiling");
      LiteralColorVal defaultColor(0xFF4CC2FF);
      std::unique_ptr<IColorVal> color(settings.GetColor(L"BorderColor", &defaultColor));
      const ARGB argb = color ? color->Evaluate() : 0xFF4CC2FF;
      look.color = RGB((argb >> 16) & 0xFF, (argb >> 8) & 0xFF, argb & 0xFF);
      look.alpha = BYTE(argb >> 24);
    }
    look.width = GetRCInt(L"TilingBorderWidth", 2);
    look.radius = GetRCInt(L"TilingBorderRadius", 8);
    look.gap = GetRCInt(L"TilingBorderGap", 0);
    if (sBorderEnabled) {
      if (!sBorder) {
        sBorder.reset(new Border());
      }
      sBorder->SetLook(look);
    } else {
      sBorder.reset();
    }

    WCHAR buf[MAX_LINE_LENGTH];
    GetRCString(L"TilingLayout", buf, L"Dwindle", _countof(buf));
    sDefaultLayout = TilingLogic::Layout::Dwindle;
    TilingLogic::ParseLayout(buf, &sDefaultLayout);
    sDefaultRatio = TilingLogic::AdjustRatio(0.55, std::to_wstring(GetRCInt(L"TilingRatio", 55)));
    sOuterGap = (std::max)(0, GetRCInt(L"TilingOuterGap", 8));
    sInnerGap = (std::max)(0, GetRCInt(L"TilingInnerGap", 8));
    GetRCString(L"TilingNewWindow", buf, L"End", _countof(buf));
    sNewWindowIsMaster = _wcsicmp(buf, L"Master") == 0;
    GetRCString(L"TilingDefault", buf, L"Tile", _countof(buf));
    sDefaultTile = _wcsicmp(buf, L"Float") != 0;

    sRules.clear();
    IterateOverLines(L"*TilingRule", [] (LPCWSTR line) {
      WCHAR action[32], kind[32], text[MAX_LINE_LENGTH];
      LPWSTR tokens[] = { action, kind, text };
      if (CommandTokenize(line, tokens, _countof(tokens), nullptr) != 3) {
        return;
      }
      Rule rule;
      if (_wcsicmp(action, L"Tile") == 0) {
        rule.tile = true;
      } else if (_wcsicmp(action, L"Float") == 0) {
        rule.tile = false;
      } else {
        return;
      }
      if (_wcsicmp(kind, L"Class") == 0) {
        rule.kind = Rule::Kind::Class;
      } else if (_wcsicmp(kind, L"Exe") == 0) {
        rule.kind = Rule::Kind::Exe;
      } else if (_wcsicmp(kind, L"Title") == 0) {
        rule.kind = Rule::Kind::Title;
      } else {
        return;
      }
      rule.text = text;
      sRules.push_back(rule);
    });

    sMonitors.clear(); // layouts and ratios start from the settings again
    const bool enabled = GetRCBoolDef(L"TilingEnabled", FALSE) != FALSE;
    if (enabled) {
      sEnabled = true;
      ScheduleRetile(true);
    } else if (sEnabled) {
      SetEnabled(false);
    }
    UpdateBorder();
  }


  void AddBangs() {
    using LiteStep::AddBangCommand;

    AddBangCommand(L"!TilingToggle", [] (HWND, LPCWSTR) { SetEnabled(!sEnabled); });
    AddBangCommand(L"!TilingOn", [] (HWND, LPCWSTR) { SetEnabled(true); });
    AddBangCommand(L"!TilingOff", [] (HWND, LPCWSTR) { SetEnabled(false); });
    AddBangCommand(L"!TilingRetile", [] (HWND, LPCWSTR) { ScheduleRetile(true); });

    AddBangCommand(L"!TilingLayout", [] (HWND, LPCWSTR args) {
      HWND active; int index;
      if (MonitorState *state = ActiveState(&active, &index)) {
        WCHAR name[64];
        LPWSTR tokens[] = { name };
        if (LiteStep::CommandTokenize(args, tokens, 1, nullptr) < 1 || _wcsicmp(name, L"next") == 0) {
          state->layout = TilingLogic::NextLayout(state->layout);
        } else if (!TilingLogic::ParseLayout(name, &state->layout)) {
          return;
        }
        state->dirty = true;
        ScheduleRetile();
      }
    });

    AddBangCommand(L"!TilingRatio", [] (HWND, LPCWSTR args) {
      HWND active; int index;
      if (MonitorState *state = ActiveState(&active, &index)) {
        state->ratio = TilingLogic::AdjustRatio(state->ratio, args ? args : L"");
        state->dirty = true;
        ScheduleRetile();
      }
    });

    AddBangCommand(L"!TilingFloat", [] (HWND, LPCWSTR) {
      HWND active = GetForegroundWindow();
      if (!active || !IsApplicationWindow(active)) {
        return;
      }
      if (sFloating.erase(active) == 0) {
        sFloating.insert(active);
        GoHome(active); // back to where it was before it was tiled
      }
      ScheduleRetile();
    });

    AddBangCommand(L"!TilingSwap", [] (HWND, LPCWSTR args) {
      HWND active; int index;
      MonitorState *state = ActiveState(&active, &index);
      if (!state || index < 0 || state->order.size() < 2) {
        return;
      }
      WCHAR what[32] = L"next";
      LPWSTR tokens[] = { what };
      LiteStep::CommandTokenize(args, tokens, 1, nullptr);
      int other = _wcsicmp(what, L"master") == 0 ? 0
        : TilingLogic::Neighbour(index, int(state->order.size()), _wcsicmp(what, L"prev") == 0 ? -1 : 1);
      if (other >= 0 && other != index) {
        std::swap(state->order[size_t(index)], state->order[size_t(other)]);
        ScheduleRetile();
      }
    });

    AddBangCommand(L"!TilingFocus", [] (HWND, LPCWSTR args) {
      HWND active; int index;
      MonitorState *state = ActiveState(&active, &index);
      if (!state || state->order.empty()) {
        return;
      }
      WCHAR what[32] = L"next";
      LPWSTR tokens[] = { what };
      LiteStep::CommandTokenize(args, tokens, 1, nullptr);
      const int next = index < 0 ? 0
        : TilingLogic::Neighbour(index, int(state->order.size()), _wcsicmp(what, L"prev") == 0 ? -1 : 1);
      if (next >= 0) {
        WindowActivation::ForceForeground(state->order[size_t(next)]);
      }
    });
  }


  void RemoveBangs() {
    static const LPCWSTR kBangs[] = { L"!TilingToggle", L"!TilingOn", L"!TilingOff", L"!TilingRetile",
      L"!TilingLayout", L"!TilingRatio", L"!TilingFloat", L"!TilingSwap", L"!TilingFocus" };
    for (LPCWSTR bang : kBangs) {
      LiteStep::RemoveBangCommand(bang);
    }
  }
}


/// <summary>
/// Called by the LiteStep core when this module is loaded.
/// </summary>
EXPORT_CDECL(int) initModuleW(HWND parent, HINSTANCE instance, LPCWSTR /* path */) {
  if (!gLSModule.Initialize(parent, instance)) {
    return 1;
  }
  if (!gLSModule.ConnectToCore(MakeVersion(CORE_VERSION))) {
    return 1;
  }

  LoadSettings();
  AddBangs();

  // Narrow ranges: one hook over everything would bring every focus and selection change
  // of every program to the shell's thread.
  Hook(EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND);
  Hook(EVENT_SYSTEM_MOVESIZEEND, EVENT_SYSTEM_MOVESIZEEND);
  Hook(EVENT_SYSTEM_MINIMIZESTART, EVENT_SYSTEM_MINIMIZEEND);
  Hook(EVENT_OBJECT_DESTROY, EVENT_OBJECT_HIDE);               // destroy, show, hide
  Hook(EVENT_OBJECT_LOCATIONCHANGE, EVENT_OBJECT_LOCATIONCHANGE);
  Hook(EVENT_OBJECT_CLOAKED, EVENT_OBJECT_UNCLOAKED);

  SetTimer(gLSModule.GetMessageWindow(), kWatchdogTimer, 1000, nullptr);
  return 0;
}


/// <summary>
/// Handles the main window's messages.
/// </summary>
LRESULT WINAPI LSMessageHandler(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
  using LiteStep::GetLitestepWnd;

  switch (message) {
  case WM_CREATE:
    SendMessage(GetLitestepWnd(), LM_REGISTERMESSAGE, (WPARAM)window, (LPARAM)gLSMessages);
    return 0;

  case WM_DESTROY:
    SendMessage(GetLitestepWnd(), LM_UNREGISTERMESSAGE, (WPARAM)window, (LPARAM)gLSMessages);
    return 0;

  case WM_TIMER:
    if (wParam == kRetileTimer) {
      KillTimer(window, kRetileTimer);
      Retile();
    } else if (wParam == kWatchdogTimer) {
      // Maximizing, restoring and moving to another monitor come as plain moves: the set
      // of tiled windows is compared once a second (a monitor whose set is the same is
      // not touched).
      Retile();
      if (sBorderEnabled) {
        UpdateBorder();
      }
    }
    return 0;

  case WM_DISPLAYCHANGE:
  case WM_SETTINGCHANGE:
    // The work area may have changed.
    ScheduleRetile(true);
    return 0;

  case LM_REFRESH:
    LoadSettings();
    return 0;
  }
  return DefWindowProc(window, message, wParam, lParam);
}


/// <summary>
/// Called by the LiteStep core when this module is about to be unloaded.
/// </summary>
EXPORT_CDECL(void) quitModule(HINSTANCE /* instance */) {
  RemoveBangs();
  KillTimer(gLSModule.GetMessageWindow(), kRetileTimer);
  KillTimer(gLSModule.GetMessageWindow(), kWatchdogTimer);
  for (HWINEVENTHOOK hook : sHooks) {
    UnhookWinEvent(hook);
  }
  sHooks.clear();
  // The windows stay where they are (a recycle must not make them jump twice); each keeps
  // its first place in its properties, for the next !TilingOff.
  sMonitors.clear();
  sBorder.reset();
  gLSModule.DeInitalize();
}
