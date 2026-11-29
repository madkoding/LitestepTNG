//-------------------------------------------------------------------------------------------------
// /Label/Meter.hpp
// The nModules Project
//
// A number drawn inside a label as a bar, a graph of its last values, or a ring.
//
//   <Prefix>Meter "[CPU]"            any text nCore can evaluate that gives a number
//   <Prefix>MeterStyle Bar|Graph|Ring                             (default Bar)
//   <Prefix>MeterMin 0   <Prefix>MeterMax 100
//   <Prefix>MeterColor #FFFFFFFF     the bar, the line, the arc
//   <Prefix>MeterBackColor #00000000 the track behind a bar or a ring (none by default)
//   <Prefix>MeterFillColor           under a graph's line (default: MeterColor at a quarter
//                                    of its alpha; #00000000 for a bare line)
//   <Prefix>MeterX / MeterY / MeterWidth / MeterHeight
//                                    the meter's box inside the label (default: all of it;
//                                    a width or height of 0 or less = up to that edge)
//   <Prefix>MeterThickness 2         a graph's line, a ring's stroke
//   <Prefix>MeterCornerRadius 0      a bar's corners
//   <Prefix>MeterDirection Right|Left|Up|Down   which way a bar grows (default Right)
//   <Prefix>MeterSamples 60          how many values a graph shows
//   <Prefix>MeterInterval 1000       ms between readings
//
// It is drawn above the label's background and under its text, so the same label can show
// the number ("[CPU]%") over its own graph.
//-------------------------------------------------------------------------------------------------
#pragma once

#include "MeterLogic.h"

#include "../ModuleKit/IPainter.hpp"
#include "../Core/IParsedText.hpp"

class Settings;
class Window;

class Meter : public IPainter {
public:
  enum class Style { Bar, Graph, Ring };

  // Returns null when the label has no <Prefix>Meter.
  static Meter *Create(Settings *settings, Window *window);
  ~Meter();

  // Reads the source again. Returns true when the drawing changed.
  bool Sample();
  UINT Interval() const { return mInterval; }

  // IPainter
  void Paint(ID2D1RenderTarget *renderTarget) override;
  void DiscardDeviceResources() override;
  HRESULT ReCreateDeviceResources(ID2D1RenderTarget *renderTarget) override;
  void UpdatePosition(D2D1_RECT_F parentPosition) override;
  bool UpdateDWMColor(ARGB newColor, ID2D1RenderTarget *renderTarget) override;

private:
  Meter();
  D2D1_RECT_F Box() const;

  IParsedText *mSource;
  Style mStyle;
  double mMin, mMax;
  ARGB mColor, mBackColor, mFillColor;
  float mX, mY, mWidth, mHeight;
  float mThickness, mCornerRadius;
  MeterLogic::Direction mDirection;
  UINT mInterval;

  MeterLogic::History mHistory;
  bool mHasValue;
  D2D1_RECT_F mArea; // the label's rectangle, in its window's coordinates

  ID2D1SolidColorBrush *mBrush;
  ID2D1SolidColorBrush *mBackBrush;
  ID2D1SolidColorBrush *mFillBrush;
};
