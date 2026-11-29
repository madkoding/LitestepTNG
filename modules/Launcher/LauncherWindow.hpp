//-------------------------------------------------------------------------------------------------
// /Launcher/LauncherWindow.hpp
// The nModules Project
//
// The launcher's box: a text field where the name of a program is typed, and under it the
// programs that match.
//-------------------------------------------------------------------------------------------------
#pragma once

#include "../ModuleKit/Drawable.hpp"
#include "../ModuleKit/StateRender.hpp"
#include "../ModuleKit/Window.hpp"

#include "AppIndex.hpp"
#include "LauncherLogic.h"
#include "ResultRow.hpp"

#include <list>
#include <map>
#include <memory>
#include <string>
#include <vector>

class LauncherWindow : public Drawable {
public:
  enum class States {
    Base,
    Placeholder,  // The text field while nothing is typed.
    Count
  };

  /// <summary>
  /// A piece of the box that only draws: the text field (LauncherInput), the caret
  /// (LauncherCaret) and the "no results" row (LauncherEmpty). The mouse goes through it.
  /// </summary>
  class Part : public Drawable {
  public:
    Part(LauncherWindow *box, LPCWSTR name);
    StateRender<States> &GetStateRender() { return mStateRender; }

  private:
    LRESULT WINAPI HandleMessage(HWND, UINT, WPARAM, LPARAM, LPVOID) override;

  private:
    StateRender<States> mStateRender;
  };

public:
  LauncherWindow();
  ~LauncherWindow();

  void Toggle();
  void Open();
  // restoreForeground: give the foreground back to the window that had it when the box opened.
  void Close(bool restoreForeground);
  bool IsOpen() const { return mOpen; }

  // The exit animation ended (WM_LAUNCHER_HIDDEN).
  void OnHidden();

  const std::wstring &Query() const { return mQuery; }

  // The worker finished a list of programs (WM_LAUNCHER_INDEX) or an icon (WM_LAUNCHER_ICON).
  void OnIndex(LPARAM generation);
  void OnIcon(HICON icon, LPARAM requestId);

  // From the rows: the mouse moved over one, or one was clicked.
  void MouseOverRow(int row);
  void StartRowLater(int row);
  // The click that StartRowLater noted (WM_LAUNCHER_START).
  void StartClicked();

private:
  LRESULT WINAPI HandleMessage(HWND, UINT, WPARAM, LPARAM, LPVOID) override;

  void Place();
  void SelectRow(int row);
  void StartRow(int row);
  void SetQuery(const std::wstring &query);
  void QueryChanged();
  void RequestIcons();
  void DestroyIcons();
  void OnChar(wchar_t character);
  void Paste();
  void ShowCaret(bool show);
  void StopCaretTimer();

private:
  StateRender<States> mStateRender;
  WindowSettings mWindowSettings;
  std::unique_ptr<Part> mInput, mCaret, mEmpty;
  std::vector<std::unique_ptr<ResultRow>> mRows;

  // The programs, and the same list as the search wants it.
  std::vector<AppEntry> mEntries;
  std::vector<LauncherLogic::Candidate> mCandidates;
  // What the rows show: indexes into mEntries. mSelected is a row, or -1.
  std::vector<size_t> mResults;
  int mSelected;
  // Where the pointer was when the box opened or the mouse last chose a row: Windows also
  // sends WM_MOUSEMOVE when a window appears or changes under a pointer that is at rest.
  POINT mLastMouse;
  // The program of the row that was clicked, until its WM_LAUNCHER_START arrives.
  std::wstring mClickedTarget;

  // Icons by target, the most recently shown first in mIconOrder; and the requests the
  // worker has not answered yet, by id.
  std::map<std::wstring, HICON> mIcons;
  std::list<std::wstring> mIconOrder;
  std::map<LPARAM, std::wstring> mIconRequests;
  LPARAM mNextIconRequest;

  // Layout units: where the rows start, how high one is, and what is left under the last.
  float mItemsTop, mItemHeight, mPaddingBottom;
  int mMaxResults;
  int mRescanSeconds;
  std::wstring mEmptyText;

  std::wstring mQuery;
  std::wstring mPlaceholderText;
  // Percent of the work area's height above the box.
  float mTop;

  bool mOpen;
  // In its exit animation, which cannot be stopped: a request to open waits for its end.
  bool mLeaving;
  bool mOpenWhenHidden;
  // The window that had the foreground when the box opened.
  HWND mPreviousForeground;

  UINT_PTR mCaretTimer;
  bool mCaretShown;
};
