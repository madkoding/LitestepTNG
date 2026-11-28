/* * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * *
 *  TaskButton.cpp
 *  The nModules Project
 *
 *  Implementation of the TaskButton class. Represents a taskbar button.
 *
 * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * */
#include "../ModuleKit/LiteStep.h"
#include <strsafe.h>
#include "../CoreCom/Core.h"
#include "../ModuleKit/LSModule.hpp"
#include "Taskbar.hpp"
#include "TaskButton.hpp"
#include <shellapi.h>
#include <cmath>

extern BOOL gActiveWindowTracking;
extern LSModule gLSModule;


/// <summary>
/// Constructor
/// </summary>
TaskButton::TaskButton(Drawable* parent, HWND watchedWindow, ButtonSettings &btnSettings)
  : Drawable(parent, L"Button")
  , mButtonSettings(btnSettings) {

  mWatchedWindow = watchedWindow;

  mWindow->Initialize(mButtonSettings.mWindowSettings, &mButtonSettings.mStateRender);

  // Initalize variables
  mMouseIsOver = false;
  mIsFlashing = false;

  // Reset the system menu for the window
  mMenu = GetSystemMenu(mWatchedWindow, FALSE);
  if (!IsMenu(mMenu)) {
    GetSystemMenu(mWatchedWindow, TRUE);
    mMenu = GetSystemMenu(mWatchedWindow, FALSE);
  }

  // Check if we're minimized
  if (IsIconic(watchedWindow)) {
    ActivateState(State::Minimized);
  }
}


/// <summary>
/// Destructor
/// </summary>
TaskButton::~TaskButton() {
  if (mIsFlashing) {
    mWindow->ClearCallbackTimer(mFlashTimer);
  }
}


/// <summary>
/// Sets the icon of this button.
/// </summary>
void TaskButton::SetIcon(HICON icon) {
  if (mButtonSettings.mNoIcons) {
    return;
  }

  mWindow->RemoveOverlay(mIcon);
  mIcon.mValid = false;

  if (icon == nullptr) {
    icon = LoadIcon(NULL, IDI_APPLICATION);
  }
  if (icon != nullptr) {
    mIcon = mWindow->AddOverlay(mButtonSettings.mIconRect, icon, 10);
  }
  mWindow->Repaint();
}


/// <summary>
/// Sets the overlay icon of this button.
/// </summary>
void TaskButton::SetOverlayIcon(HICON overlayIcon) {
  if (mButtonSettings.mNoIcons) {
    return;
  }

  mWindow->RemoveOverlay(mIconOverlay);
  mIconOverlay.mValid = false;
  if (overlayIcon != nullptr) {
    mIconOverlay = mWindow->AddOverlay(mButtonSettings.mOverlayIconRect, overlayIcon, 20);
  }
  mWindow->Repaint();
}


/// <summary>
/// Sets the text of this button.
/// </summary>
void TaskButton::SetText(LPCWSTR title) {
  mWindow->SetText(title);
  mWindow->Repaint();
}


/// <summary>
/// Sets the progress state of this button.
/// </summary>
void TaskButton::SetProgressState(TBPFLAG /* state */) {}


/// <summary>
/// Sets the progress value of this button.
/// </summary>
void TaskButton::SetProgressValue(USHORT /* progress */) {}


/// <summary>
/// Moves and resizes the taaskbutton.
/// </summary>
void TaskButton::Reposition(FLOAT x, FLOAT y, FLOAT width, FLOAT height) {
  mCurrentRect[0] = x; mCurrentRect[1] = y; mCurrentRect[2] = width; mCurrentRect[3] = height;
  mWindow->SetPosition(x, y, width, height);
}


/// <summary>
/// Sets where the button belongs. Without animation it jumps there. With animation an
/// existing button starts from wherever it is now (so a layout change in the middle of
/// an animation continues smoothly) and a new button grows out of its final position.
/// </summary>
void TaskButton::SetTarget(FLOAT x, FLOAT y, FLOAT width, FLOAT height, bool animate) {
  mTargetRect[0] = x; mTargetRect[1] = y; mTargetRect[2] = width; mTargetRect[3] = height;

  if (!animate) {
    mPlaced = true;
    Reposition(x, y, width, height);
    return;
  }

  if (!mPlaced) {
    mPlaced = true;
    Reposition(x, y, 1.0f, height);
  }
  for (int i = 0; i < 4; ++i) {
    mFromRect[i] = mCurrentRect[i];
  }
}


/// <summary>
/// Moves the button to the given point of its animation. Whole pixels, so the skin and
/// the pixel font stay sharp while it moves.
/// </summary>
void TaskButton::StepAnimation(float progress) {
  FLOAT rect[4];
  for (int i = 0; i < 4; ++i) {
    rect[i] = floorf(mFromRect[i] + (mTargetRect[i] - mFromRect[i]) * progress + 0.5f);
  }
  if (progress >= 1.0f) {
    for (int i = 0; i < 4; ++i) rect[i] = mTargetRect[i];
  }
  Reposition(rect[0], rect[1], rect[2], rect[3]);
}


/// <summary>
/// Activates this button.
/// </summary>
void TaskButton::Activate() {
  ActivateState(State::Active);
  ClearState(State::Minimized);

  if (mIsFlashing) {
    ClearState(State::Flashing);
    mWindow->ClearCallbackTimer(mFlashTimer);
    mIsFlashing = false;
  }
}


/// <summary>
/// Deactivates this button.
/// </summary>
void TaskButton::Deactivate() {
  ClearState(State::Active);
}


/// <summary>
/// Tells this button to start flashing.
/// </summary>
void TaskButton::Flash() {
  if (!mIsFlashing) {
    mIsFlashing = true;
    ActivateState(State::Flashing);
    mFlashTimer = mWindow->SetCallbackTimer(mButtonSettings.mFlashInterval, this);
  }
}


/// <summary>
/// Shows this button.
/// </summary>
void TaskButton::Show() {
  mWindow->Show();
}


/// <summary>
/// Shows the context menu for this task button.
/// </summary>
void TaskButton::ShowMenu() {
  // The menu runs its own message loop, and during it this button (its window closes, it
  // moves to another monitor) or the whole taskbar (a display change, a refresh) can be
  // deleted: the menu must not run inside one of the button's handlers. The module's window
  // shows it, from handles only.
  PostMessage(gLSModule.GetMessageWindow(), TaskMenuMessage(), (WPARAM)mWatchedWindow,
    (LPARAM)mWindow->GetWindowHandle());
}


UINT TaskButton::TaskMenuMessage() {
  static const UINT message = RegisterWindowMessageW(L"LiteStepTNG.TaskButtonMenu");
  return message;
}


/// <summary>
/// Shows the system menu of a task window. Uses no TaskButton: see ShowMenu.
/// </summary>
void TaskButton::ShowMenuFor(HWND mWatchedWindow, HWND owner) {
  if (!IsWindow(mWatchedWindow)) {
    return;
  }
  HMENU mMenu = GetSystemMenu(mWatchedWindow, FALSE);
  if (!IsMenu(mMenu)) {
    return;
  }

  WINDOWPLACEMENT wp;

  ZeroMemory(&wp, sizeof(WINDOWPLACEMENT));
  wp.length = sizeof(WINDOWPLACEMENT);
  GetWindowPlacement(mWatchedWindow, &wp);

  // Select which menu items are enabled
  EnableMenuItem(mMenu, SC_RESTORE, MF_BYCOMMAND | (wp.showCmd != SW_SHOWNORMAL ? MF_ENABLED : MF_GRAYED));
  EnableMenuItem(mMenu, SC_MOVE, MF_BYCOMMAND | (wp.showCmd == SW_SHOWNORMAL ? MF_ENABLED : MF_GRAYED));
  EnableMenuItem(mMenu, SC_SIZE, MF_BYCOMMAND | (wp.showCmd == SW_SHOWNORMAL ? MF_ENABLED : MF_GRAYED));
  EnableMenuItem(mMenu, SC_MINIMIZE, MF_BYCOMMAND | (wp.showCmd != SW_SHOWMINIMIZED ? MF_ENABLED : MF_GRAYED));
  EnableMenuItem(mMenu, SC_MOVE, MF_BYCOMMAND | (wp.showCmd != SW_SHOWMAXIMIZED ? MF_ENABLED : MF_GRAYED));

  // let application modify menu
  PostMessage(mWatchedWindow, WM_INITMENU, (WPARAM)mMenu, 0);
  PostMessage(mWatchedWindow, WM_INITMENUPOPUP, (WPARAM)mMenu, MAKELPARAM(0, TRUE));

  POINT pt;
  GetCursorPos(&pt);

  int command = TrackPopupMenu(mMenu, TPM_RETURNCMD | TPM_RIGHTBUTTON, pt.x, pt.y, 0,
    IsWindow(owner) ? owner : gLSModule.GetMessageWindow(), NULL);
  if (command != 0 && IsWindow(mWatchedWindow)) {
    PostMessage(mWatchedWindow, WM_SYSCOMMAND, (WPARAM)command, MAKELPARAM(pt.x, pt.y));
  }
}


/// <summary>
/// Places the rect of this button into the 2 POINTS structures pointed to by lpPoints.
/// </summary>
void TaskButton::GetMinRect(LPPOINTS points) {
  RECT r;
  mWindow->GetScreenRect(&r);
  points[0].x = (short)r.left;
  points[0].y = (short)r.top;
  points[1].x = (short)r.right;
  points[1].y = (short)r.bottom;
}


void TaskButton::ActivateState(State state) {
  mButtonSettings.mStateRender.ActivateState(state, mWindow);
}


void TaskButton::ClearState(State state) {
  mButtonSettings.mStateRender.ClearState(state, mWindow);
}


void TaskButton::ToggleState(State state) {
  mButtonSettings.mStateRender.ToggleState(state, mWindow);
}


void TaskButton::MoveMouseToWindow() {
  WINDOWPLACEMENT placement;
  RECT &rect = placement.rcNormalPosition;
  GetWindowPlacement(mWatchedWindow, &placement);
  SetCursorPos((rect.left + rect.right) / 2, (rect.top + rect.bottom) / 2);
}


/// <summary>
/// Handles window messages for this button.
/// </summary>
LRESULT WINAPI TaskButton::HandleMessage(HWND window, UINT message, WPARAM wParam, LPARAM lParam, LPVOID) {
  switch (message) {
  case WM_LBUTTONUP:
    {
      if (IsIconic(mWatchedWindow)) {
        // Asynchronous: a synchronous call waits for the window's thread, and a program
        // that is not responding would freeze the shell (and the mouse) with it.
        SetWindowPos(mWatchedWindow, HWND_TOP, 0, 0, 0, 0,
          SWP_NOSIZE | SWP_NOMOVE | SWP_NOACTIVATE | SWP_ASYNCWINDOWPOS);
        PostMessage(mWatchedWindow, WM_SYSCOMMAND, SC_RESTORE, 0);
        SetForegroundWindow(mWatchedWindow);
        if (gActiveWindowTracking != FALSE) {
          MoveMouseToWindow();
        }
      } else if (GetForegroundWindow() == mWatchedWindow) {
        PostMessage(mWatchedWindow, WM_SYSCOMMAND, SC_MINIMIZE, 0);
        ActivateState(State::Minimized);
      } else {
        SetForegroundWindow(mWatchedWindow);
        if (gActiveWindowTracking != FALSE) {
          MoveMouseToWindow();
        }
      }
      ((Taskbar*)mParent)->HideThumbnail();
    }
    return 0;

  case WM_RBUTTONUP:
    {
      SetWindowPos(mWatchedWindow, HWND_TOP, 0, 0, 0, 0, SWP_NOSIZE | SWP_NOMOVE | SWP_ASYNCWINDOWPOS);
      ShowMenu();
    }
    return 0;

  case WM_MOUSEMOVE:
    {
      if (!mMouseIsOver) {
        mMouseIsOver = true;
        ActivateState(State::Hover);

        RECT r;
        mWindow->GetScreenRect(&r);
        ((Taskbar*)mParent)->ShowThumbnail(mWatchedWindow, &r);
      }
    }
    return 0;

  case WM_MOUSELEAVE:
    {
      mMouseIsOver = false;
      ClearState(State::Hover);
      ((Taskbar*)mParent)->HideThumbnail();
    }
    return 0;

  case WM_TIMER:
    {
      if (wParam == mFlashTimer) {
        if (mIsFlashing) {
          ToggleState(State::Flashing);
        } else {
          mWindow->ClearCallbackTimer(mFlashTimer);
        }
      }
    }
    return 0;

  default:
    return DefWindowProc(window, message, wParam, lParam);
  }
}

