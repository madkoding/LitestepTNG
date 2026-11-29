//-------------------------------------------------------------------------------------------------
// /Tiling/Border.cpp
// The nModules Project
//-------------------------------------------------------------------------------------------------
#include "Border.hpp"

#include "../ModuleKit/LiteStep.h"
#include "../ModuleKit/LSModule.hpp"

extern LSModule gLSModule;

static const WCHAR kBorderClass[] = L"LSTilingBorder";

static LRESULT CALLBACK BorderProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
  switch (message) {
  case WM_ERASEBKGND:
    return 1; // WM_PAINT fills everything

  case WM_PAINT: {
    // The colour is all there is. It has to be painted here: Windows only asks for the
    // background from inside BeginPaint, and a WM_PAINT that just validated left every
    // part of the ring that appeared when the window grew unpainted (only the top edge,
    // painted when the window was first shown, had colour).
    PAINTSTRUCT paint;
    HDC dc = BeginPaint(window, &paint);
    HBRUSH brush = (HBRUSH)GetWindowLongPtrW(window, GWLP_USERDATA);
    if (dc && brush) {
      RECT client;
      GetClientRect(window, &client);
      FillRect(dc, &client, brush);
    }
    EndPaint(window, &paint);
    return 0;
  }
  case WM_NCHITTEST:
    return HTTRANSPARENT;
  }
  return DefWindowProcW(window, message, wParam, lParam);
}


Border::Border()
  : mWindow(nullptr)
  , mBrush(nullptr)
  , mShapeDirty(true)
{
  mShapedFor.cx = mShapedFor.cy = 0;
}


Border::~Border() {
  if (mWindow) {
    DestroyWindow(mWindow);
  }
  if (mBrush) {
    DeleteObject(mBrush);
  }
  UnregisterClassW(kBorderClass, gLSModule.GetInstance());
}


void Border::EnsureWindow() {
  if (mWindow) {
    return;
  }
  WNDCLASSEXW windowClass = { sizeof(windowClass) };
  windowClass.lpfnWndProc = BorderProc;
  windowClass.hInstance = gLSModule.GetInstance();
  windowClass.lpszClassName = kBorderClass;
  RegisterClassExW(&windowClass);

  mWindow = CreateWindowExW(WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
    kBorderClass, L"", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, gLSModule.GetInstance(), nullptr);
  if (mWindow) {
    SetWindowLongPtrW(mWindow, GWLP_USERDATA, (LONG_PTR)mBrush);
    SetLayeredWindowAttributes(mWindow, 0, mLook.alpha, LWA_ALPHA);
  }
}


void Border::SetLook(const Look &look) {
  mLook = look;
  if (mLook.width < 1) mLook.width = 1;
  if (mLook.radius < 0) mLook.radius = 0;
  if (mLook.gap < 0) mLook.gap = 0;
  if (mBrush) {
    DeleteObject(mBrush);
  }
  mBrush = CreateSolidBrush(mLook.color);
  mShapeDirty = true;
  if (mWindow) {
    SetWindowLongPtrW(mWindow, GWLP_USERDATA, (LONG_PTR)mBrush);
    SetLayeredWindowAttributes(mWindow, 0, mLook.alpha, LWA_ALPHA);
    InvalidateRect(mWindow, nullptr, TRUE);
  }
}


void Border::Follow(HWND target, const RECT &visible) {
  if (!target) {
    Hide();
    return;
  }
  EnsureWindow();
  if (!mWindow) {
    return;
  }

  const int reach = mLook.gap + mLook.width;
  const int x = visible.left - reach, y = visible.top - reach;
  const int width = (visible.right - visible.left) + 2 * reach;
  const int height = (visible.bottom - visible.top) + 2 * reach;
  if (width <= 2 * mLook.width || height <= 2 * mLook.width) {
    Hide();
    return;
  }

  if (mShapeDirty || mShapedFor.cx != width || mShapedFor.cy != height) {
    // A ring: the outer outline less the hole. (CreateRoundRectRgn takes the ellipse's
    // width and height, and leaves out the right and bottom edge: hence + 1.)
    const int outerRadius = mLook.radius > 0 ? mLook.radius + reach : 0;
    const int innerRadius = mLook.radius > 0 ? mLook.radius + mLook.gap : 0;
    HRGN ring = outerRadius > 0
      ? CreateRoundRectRgn(0, 0, width + 1, height + 1, outerRadius * 2, outerRadius * 2)
      : CreateRectRgn(0, 0, width, height);
    HRGN hole = innerRadius > 0
      ? CreateRoundRectRgn(mLook.width, mLook.width, width - mLook.width + 1, height - mLook.width + 1,
          innerRadius * 2, innerRadius * 2)
      : CreateRectRgn(mLook.width, mLook.width, width - mLook.width, height - mLook.width);
    CombineRgn(ring, ring, hole, RGN_DIFF);
    DeleteObject(hole);
    SetWindowRgn(mWindow, ring, TRUE); // the window owns the region from here on
    mShapedFor.cx = width;
    mShapedFor.cy = height;
    mShapeDirty = false;
    InvalidateRect(mWindow, nullptr, FALSE); // a new shape: paint all of it
  }

  // Right above the window it surrounds, so the window's own shadow does not fall on the
  // ring (right below it, a pure red ring measured 230 instead of 255 on the screen).
  // "Right above" is "after the window that is above it".
  UINT flags = SWP_NOACTIVATE | SWP_SHOWWINDOW | SWP_NOSENDCHANGING;
  HWND above = GetWindow(target, GW_HWNDPREV);
  if (above == mWindow) {
    flags |= SWP_NOZORDER; // already there
  } else if (above == nullptr) {
    // Nothing above the window: the top of its band (topmost windows have their own).
    above = (GetWindowLongPtrW(target, GWL_EXSTYLE) & WS_EX_TOPMOST) ? HWND_TOPMOST : HWND_TOP;
  }
  // The ring must be in the window's band, or "after the window above it" lands it in
  // the wrong one.
  const bool targetTopmost = (GetWindowLongPtrW(target, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0;
  const bool ringTopmost = (GetWindowLongPtrW(mWindow, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0;
  if (targetTopmost != ringTopmost) {
    SetWindowPos(mWindow, targetTopmost ? HWND_TOPMOST : HWND_NOTOPMOST, 0, 0, 0, 0,
      SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOSENDCHANGING);
    above = GetWindow(target, GW_HWNDPREV);
    flags &= ~SWP_NOZORDER;
    if (above == mWindow) {
      flags |= SWP_NOZORDER;
    } else if (above == nullptr) {
      above = targetTopmost ? HWND_TOPMOST : HWND_TOP;
    }
  }
  SetWindowPos(mWindow, above, x, y, width, height, flags);
}


void Border::Hide() {
  if (mWindow && IsWindowVisible(mWindow)) {
    ShowWindow(mWindow, SW_HIDE);
  }
}
