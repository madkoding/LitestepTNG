//-------------------------------------------------------------------------------------------------
// /Label/Label.hpp
// The nModules Project
//
// Declaration of the Label class.
//-------------------------------------------------------------------------------------------------
#pragma once

#include "../ModuleKit/Drawable.hpp"
#include "../ModuleKit/StateRender.hpp"
#include "../ModuleKit/Window.hpp"

#include <forward_list>
#include <unordered_map>

class Label : public Drawable {
public:
  explicit Label(LPCWSTR name);
  Label(LPCWSTR name, Drawable * parent);
  ~Label();

  // IDrawable
private:
  LRESULT WINAPI HandleMessage(HWND, UINT, WPARAM, LPARAM, LPVOID) override;

public:
  enum class States {
    Base,
    Hover,
    Pressed,
    Count
  };

private:
  void Initalize();

  // Slider support. A label becomes a slider with "<Prefix>Slider Volume|Track"; the knob
  // is another label (normally one of its overlays) named by "<Prefix>SliderHandle".
  void InitSlider();
  bool HandleSliderMessage(UINT message, WPARAM wParam, LPARAM lParam);
  int SliderPermilleFromX(int x);
  void PlaceSliderHandle(int permille);

  // Meter support. A label draws a number as a bar, a graph or a ring with
  // "<Prefix>Meter <text that gives a number>" (Meter.hpp).
  void InitMeter();

  // Month view support: "<Prefix>Calendar true" draws the current month (MonthView.hpp).
  void InitCalendar();

  // Grid of shortcuts: "<Prefix>Tiles <folder>" (Tiles.hpp).
  void InitTiles();

private:
  StateRender<States> mStateRender;
  std::forward_list<Label> mOverlays;
  int mButtonsPressed;

  // -1 when this label is not a slider, otherwise the "what" passed to nCore's
  // MediaGetPermille/MediaSetPermille (0 = master volume, 1 = track position).
  int mSliderSource;
  WCHAR mSliderHandle[64];
  UINT_PTR mSliderTimer;
  bool mSliderDragging;
  // Timer ticks to skip after the user sets a value, while the source catches up.
  int mSliderHold;
  int (__cdecl *mMediaGet)(int what);
  void (__cdecl *mMediaSet)(int what, int permille);

  // Null when this label has no meter.
  class Meter *mMeter;
  UINT_PTR mMeterTimer;

  // Null when this label has no month view.
  class MonthView *mCalendar;
  UINT_PTR mCalendarTimer;

  // Null when this label has no grid of shortcuts.
  class Tiles *mTiles;
  UINT_PTR mTilesTimer;
};

