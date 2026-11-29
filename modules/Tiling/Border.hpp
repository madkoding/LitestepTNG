//-------------------------------------------------------------------------------------------------
// /Tiling/Border.hpp
// The nModules Project
//
// A coloured outline around the active window of another program.
//
// It is a window of its own, shaped as a ring (a window region) and kept right above the
// window it surrounds, outside that window's visible edge. Nothing is injected into the
// other program, and the mouse goes through the ring (WS_EX_TRANSPARENT) to the window's
// own invisible resize border, which lies under it.
//-------------------------------------------------------------------------------------------------
#pragma once

#include "../Utilities/Common.h"

class Border {
public:
  struct Look {
    COLORREF color = RGB(76, 194, 255);
    BYTE alpha = 255;
    int width = 2;   // px
    int radius = 8;  // px; the corner radius of the window it surrounds (0 = square)
    int gap = 0;     // px between the window's edge and the ring
  };

  Border();
  ~Border();

  void SetLook(const Look &look);

  // Surrounds `target` (its visible rectangle is `visible`, in screen coordinates), or
  // hides the ring when target is null.
  void Follow(HWND target, const RECT &visible);
  void Hide();

  HWND Window() const { return mWindow; }

private:
  void EnsureWindow();

  HWND mWindow;
  HBRUSH mBrush;
  Look mLook;
  SIZE mShapedFor; // the size the region was last made for
  bool mShapeDirty;
};
