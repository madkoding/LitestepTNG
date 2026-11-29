//-------------------------------------------------------------------------------------------------
// /Launcher/ResultRow.cpp
// The nModules Project
//
// One result of the launcher.
//-------------------------------------------------------------------------------------------------
#include "ResultRow.hpp"
#include "LauncherWindow.hpp"

// A program's name is shown as it is: never parsed for [dynamic text].
static const WindowSettings sDefaults([] (WindowSettings &defaults) {
  defaults.width = Distance(0.0f, 1.0f);  // 100 %
  defaults.height = 20;
  defaults.evaluateText = false;
});

static const StateRender<ResultRow::States>::InitData sInitData(
    [] (StateRender<ResultRow::States>::InitData &initData) {
  initData[ResultRow::States::Selected].prefix = L"Selected";
  for (auto &state : initData) {
    state.defaults.brushSettings[::State::BrushType::Background].color = Color::Create(0x00000000);
  }
});


ResultRow::ResultRow(LauncherWindow *box, int index)
    : Drawable(box, L"Item"), mBox(box), mIndex(index), mHasIcon(false) {
  mStateRender.Load(sInitData, mSettings);
  WindowSettings windowSettings;
  windowSettings.Load(mSettings, &sDefaults);
  mWindow->Initialize(windowSettings, &mStateRender);

  const float size = mSettings->GetFloat(L"IconSize", 16.0f);
  mIconRect.left = mSettings->GetFloat(L"IconX", 4.0f);
  mIconRect.top = mSettings->GetFloat(L"IconY", 2.0f);
  mIconRect.right = mIconRect.left + size;
  mIconRect.bottom = mIconRect.top + size;
}


void ResultRow::SetName(LPCWSTR name) {
  if (mHasIcon) {
    mWindow->ClearOverlays();
    mHasIcon = false;
  }
  if (name == nullptr) {
    mWindow->Hide();
    return;
  }
  mWindow->SetText(name);
  mWindow->Show();
  // SetText without [dynamic text] only stores the text.
  mWindow->Repaint();
}


void ResultRow::SetIcon(HICON icon) {
  if (mHasIcon) {
    mWindow->ClearOverlays();
    mHasIcon = false;
  }
  if (icon != nullptr) {
    // The overlay keeps its own copy.
    mWindow->AddOverlay(mIconRect, icon);
    mHasIcon = true;
  }
  mWindow->Repaint();
}


void ResultRow::SetSelected(bool selected) {
  if (selected) {
    mStateRender.ActivateState(States::Selected, mWindow);
  } else {
    mStateRender.ClearState(States::Selected, mWindow);
  }
}


void ResultRow::MoveTo(float y) {
  const D2D1_RECT_F rect = mWindow->GetDrawingRect();
  const D2D1_RECT_F box = mBox->GetWindow()->GetDrawingRect();
  mWindow->Move(rect.left - box.left, y);
}


LRESULT WINAPI ResultRow::HandleMessage(HWND window, UINT message, WPARAM wParam, LPARAM lParam,
    LPVOID) {
  // The keys are the box's: ModuleKit gives them to the row under the mouse and to the box.
  if (message >= WM_KEYFIRST && message <= WM_KEYLAST) {
    return 0;
  }

  switch (message) {
  case WM_MOUSEMOVE:
    mBox->MouseOverRow(mIndex);
    break;

  case WM_LBUTTONUP:
    // Posted, not called: starting a program closes the box this click is being handled by.
    mBox->StartRowLater(mIndex);
    return 0;
  }

  mEventHandler->HandleMessage(window, message, wParam, lParam);
  return DefWindowProc(window, message, wParam, lParam);
}
