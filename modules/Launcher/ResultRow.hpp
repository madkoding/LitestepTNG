//-------------------------------------------------------------------------------------------------
// /Launcher/ResultRow.hpp
// The nModules Project
//
// One result of the launcher: a program's icon and name. Settings prefix: LauncherItem.
//-------------------------------------------------------------------------------------------------
#pragma once

#include "../ModuleKit/Drawable.hpp"
#include "../ModuleKit/StateRender.hpp"
#include "../ModuleKit/Window.hpp"

class LauncherWindow;

class ResultRow : public Drawable {
public:
  enum class States {
    Base,
    Selected,  // The row Enter would start; the mouse selects the row it is over.
    Count
  };

public:
  ResultRow(LauncherWindow *box, int index);

  // Shows a name, without an icon until SetIcon. nullptr hides the row.
  void SetName(LPCWSTR name);
  void SetIcon(HICON icon);
  void SetSelected(bool selected);

  // Layout units, relative to the box.
  void MoveTo(float y);

private:
  LRESULT WINAPI HandleMessage(HWND, UINT, WPARAM, LPARAM, LPVOID) override;

private:
  StateRender<States> mStateRender;
  LauncherWindow *mBox;
  int mIndex;
  D2D1_RECT_F mIconRect;
  bool mHasIcon;
};
