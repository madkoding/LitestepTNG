//-------------------------------------------------------------------------------------------------
// /Launcher/LauncherWindow.hpp
// The nModules Project
//
// The launcher's box: a text field where the name of a program is typed.
//-------------------------------------------------------------------------------------------------
#pragma once

#include "../ModuleKit/Drawable.hpp"
#include "../ModuleKit/StateRender.hpp"
#include "../ModuleKit/Window.hpp"

#include <memory>
#include <string>

class LauncherWindow : public Drawable {
public:
  enum class States {
    Base,
    Placeholder,  // The text field while nothing is typed.
    Count
  };

  /// <summary>
  /// A piece of the box that only draws: the text field (LauncherInput) and the caret
  /// (LauncherCaret). The mouse goes through it.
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

private:
  LRESULT WINAPI HandleMessage(HWND, UINT, WPARAM, LPARAM, LPVOID) override;

  void Place();
  void SetQuery(const std::wstring &query);
  void OnChar(wchar_t character);
  void Paste();
  void ShowCaret(bool show);
  void StopCaretTimer();

private:
  StateRender<States> mStateRender;
  WindowSettings mWindowSettings;
  std::unique_ptr<Part> mInput, mCaret;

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
