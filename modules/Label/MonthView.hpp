//-------------------------------------------------------------------------------------------------
// /Label/MonthView.hpp
// The nModules Project
//
// The current month drawn inside a label: a row of weekday names and the days below it,
// today marked with a disc.
//
//   <Prefix>Calendar true
//   <Prefix>CalendarFirstDay Locale|Monday|Sunday            (default Locale)
//   <Prefix>CalendarFont "Segoe UI"   <Prefix>CalendarFontSize 11
//   <Prefix>CalendarColor #FFFFFFFF          the days of the month
//   <Prefix>CalendarDimColor #55FFFFFF       the days of the months before and after
//                                            (#00000000 leaves them out)
//   <Prefix>CalendarHeaderColor #AAFFFFFF    the weekday names
//   <Prefix>CalendarTodayColor #FF4CC2FF     the disc behind today
//   <Prefix>CalendarTodayTextColor #FF000000
//   <Prefix>CalendarX / CalendarY / CalendarWidth / CalendarHeight
//                                    the view's box inside the label (default: all of it;
//                                    a width or height of 0 or less = up to that edge)
//
// The weekday names and the first day of the week come from the theme's language
// ($Language$), else from Windows' regional format. A title is another label:
// "[Time('%B %Y')]".
//-------------------------------------------------------------------------------------------------
#pragma once

#include "CalendarLogic.h"

#include "../ModuleKit/IPainter.hpp"

#include <dwrite.h>
#include <string>

class Settings;

class MonthView : public IPainter {
public:
  // Returns null when the label has no <Prefix>Calendar true.
  static MonthView *Create(Settings *settings);
  ~MonthView();

  // Looks at the date. Returns true when the day changed since the last look.
  bool Tick();

  // IPainter
  void Paint(ID2D1RenderTarget *renderTarget) override;
  void DiscardDeviceResources() override;
  HRESULT ReCreateDeviceResources(ID2D1RenderTarget *renderTarget) override;
  void UpdatePosition(D2D1_RECT_F parentPosition) override;
  bool UpdateDWMColor(ARGB newColor, ID2D1RenderTarget *renderTarget) override;

private:
  MonthView();

  int mFirstWeekday; // 0 = Monday ... 6 = Sunday
  std::wstring mDayNames[7]; // Monday first
  ARGB mColor, mDimColor, mHeaderColor, mTodayColor, mTodayTextColor;
  float mX, mY, mWidth, mHeight;
  CalendarLogic::Date mToday;
  D2D1_RECT_F mArea;

  IDWriteTextFormat *mFormat;
  ID2D1SolidColorBrush *mBrush, *mDimBrush, *mHeaderBrush, *mTodayBrush, *mTodayTextBrush;
};
