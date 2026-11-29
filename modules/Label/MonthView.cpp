//-------------------------------------------------------------------------------------------------
// /Label/MonthView.cpp
// The nModules Project
//-------------------------------------------------------------------------------------------------
#include "MonthView.hpp"

#include "../ModuleKit/LiteStep.h"
#include "../ModuleKit/Settings.hpp"
#include "../ModuleKit/Color.h"
#include "../ModuleKit/Factories.h"
#include "../ModuleKit/LiteralColorVal.hpp"

#include <algorithm>
#include <memory>

namespace {
  ARGB ReadColor(Settings *settings, LPCWSTR key, ARGB fallback) {
    LiteralColorVal defaultColor(fallback);
    std::unique_ptr<IColorVal> color(settings->GetColor(key, &defaultColor));
    return color ? color->Evaluate() : fallback;
  }

  void MakeBrush(ID2D1RenderTarget *renderTarget, ARGB color, ID2D1SolidColorBrush **brush) {
    SAFERELEASE(*brush);
    if ((color >> 24) != 0) {
      renderTarget->CreateSolidColorBrush(Color::ARGBToD2D(color), brush);
    }
  }

  CalendarLogic::Date Today() {
    SYSTEMTIME now;
    GetLocalTime(&now);
    CalendarLogic::Date date = { now.wYear, now.wMonth, now.wDay };
    return date;
  }
}


MonthView::MonthView()
  : mFirstWeekday(0)
  , mColor(0xFFFFFFFF), mDimColor(0x55FFFFFF), mHeaderColor(0xAAFFFFFF)
  , mTodayColor(0xFF4CC2FF), mTodayTextColor(0xFF000000)
  , mX(0), mY(0), mWidth(0), mHeight(0)
  , mFormat(nullptr)
  , mBrush(nullptr), mDimBrush(nullptr), mHeaderBrush(nullptr), mTodayBrush(nullptr), mTodayTextBrush(nullptr)
{
  mToday = Today();
  mArea = D2D1::RectF();
}


MonthView::~MonthView() {
  DiscardDeviceResources();
  SAFERELEASE(mFormat);
}


MonthView *MonthView::Create(Settings *settings) {
  if (!settings->GetBool(L"Calendar", false)) {
    return nullptr;
  }

  MonthView *view = new MonthView();

  // The theme's language ("es", "pt-BR"...), else Windows' regional format.
  WCHAR language[LOCALE_NAME_MAX_LENGTH] = { 0 };
  LiteStep::GetRCString(L"Language", language, L"", _countof(language));
  LPCWSTR locale = LOCALE_NAME_USER_DEFAULT;
  WCHAR probe[8];
  if (language[0] && GetLocaleInfoEx(language, LOCALE_IFIRSTDAYOFWEEK, probe, _countof(probe)) > 0) {
    locale = language;
  }

  // LOCALE_SSHORTESTDAYNAME1 is Monday, and LOCALE_IFIRSTDAYOFWEEK counts from Monday = 0:
  // the same numbering as CalendarLogic.
  for (int i = 0; i < 7; ++i) {
    WCHAR name[32] = { 0 };
    if (GetLocaleInfoEx(locale, LOCALE_SSHORTESTDAYNAME1 + i, name, _countof(name)) > 0) {
      view->mDayNames[i] = name;
    }
  }

  WCHAR buf[64];
  settings->GetString(L"CalendarFirstDay", buf, _countof(buf), L"Locale");
  if (_wcsicmp(buf, L"Monday") == 0) {
    view->mFirstWeekday = 0;
  } else if (_wcsicmp(buf, L"Sunday") == 0) {
    view->mFirstWeekday = 6;
  } else if (GetLocaleInfoEx(locale, LOCALE_IFIRSTDAYOFWEEK, probe, _countof(probe)) > 0) {
    view->mFirstWeekday = (std::max)(0, (std::min)(_wtoi(probe), 6));
  }

  view->mColor = ReadColor(settings, L"CalendarColor", view->mColor);
  view->mDimColor = ReadColor(settings, L"CalendarDimColor", view->mDimColor);
  view->mHeaderColor = ReadColor(settings, L"CalendarHeaderColor", view->mHeaderColor);
  view->mTodayColor = ReadColor(settings, L"CalendarTodayColor", view->mTodayColor);
  view->mTodayTextColor = ReadColor(settings, L"CalendarTodayTextColor", view->mTodayTextColor);
  view->mX = settings->GetFloat(L"CalendarX", 0.0f);
  view->mY = settings->GetFloat(L"CalendarY", 0.0f);
  view->mWidth = settings->GetFloat(L"CalendarWidth", 0.0f);
  view->mHeight = settings->GetFloat(L"CalendarHeight", 0.0f);

  WCHAR font[MAX_PATH];
  settings->GetString(L"CalendarFont", font, _countof(font), L"Segoe UI");
  const float fontSize = (std::max)(4.0f, settings->GetFloat(L"CalendarFontSize", 11.0f));

  IDWriteFactory *factory = nullptr;
  if (SUCCEEDED(Factories::GetDWriteFactory(reinterpret_cast<LPVOID*>(&factory))) && factory) {
    if (SUCCEEDED(factory->CreateTextFormat(font, nullptr, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL,
        DWRITE_FONT_STRETCH_NORMAL, fontSize, L"", &view->mFormat))) {
      view->mFormat->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
      view->mFormat->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
      view->mFormat->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    }
  }
  return view;
}


bool MonthView::Tick() {
  const CalendarLogic::Date now = Today();
  if (now.year == mToday.year && now.month == mToday.month && now.day == mToday.day) {
    return false;
  }
  mToday = now;
  return true;
}


void MonthView::Paint(ID2D1RenderTarget *renderTarget) {
  if (!mFormat) {
    return;
  }
  D2D1_RECT_F box;
  box.left = mArea.left + mX;
  box.top = mArea.top + mY;
  box.right = mWidth > 0.0f ? box.left + mWidth : mArea.right + mWidth;
  box.bottom = mHeight > 0.0f ? box.top + mHeight : mArea.bottom + mHeight;
  const float cellWidth = (box.right - box.left) / 7.0f;
  const float cellHeight = (box.bottom - box.top) / 7.0f; // the names and six weeks
  if (cellWidth <= 0.0f || cellHeight <= 0.0f) {
    return;
  }

  auto cellRect = [&] (int row, int column) {
    return D2D1::RectF(box.left + cellWidth * column, box.top + cellHeight * row,
      box.left + cellWidth * (column + 1), box.top + cellHeight * (row + 1));
  };

  if (mHeaderBrush) {
    for (int column = 0; column < 7; ++column) {
      const std::wstring &name = mDayNames[(mFirstWeekday + column) % 7];
      renderTarget->DrawText(name.c_str(), UINT32(name.size()), mFormat, cellRect(0, column), mHeaderBrush);
    }
  }

  const std::vector<CalendarLogic::Cell> grid = CalendarLogic::Grid(mToday.year, mToday.month, mFirstWeekday, mToday);
  for (int i = 0; i < int(grid.size()); ++i) {
    const CalendarLogic::Cell &cell = grid[i];
    const D2D1_RECT_F rect = cellRect(1 + i / 7, i % 7);
    ID2D1SolidColorBrush *brush = cell.inMonth ? mBrush : mDimBrush;
    if (cell.today) {
      if (mTodayBrush) {
        const float radius = (std::min)(cellWidth, cellHeight) / 2.0f - 1.0f;
        renderTarget->FillEllipse(D2D1::Ellipse(D2D1::Point2F((rect.left + rect.right) / 2.0f,
          (rect.top + rect.bottom) / 2.0f), radius, radius), mTodayBrush);
      }
      if (mTodayTextBrush) {
        brush = mTodayTextBrush;
      }
    }
    if (!brush) {
      continue;
    }
    WCHAR text[8];
    const int length = swprintf_s(text, L"%d", cell.date.day);
    renderTarget->DrawText(text, UINT32(length), mFormat, rect, brush);
  }
}


void MonthView::DiscardDeviceResources() {
  SAFERELEASE(mBrush);
  SAFERELEASE(mDimBrush);
  SAFERELEASE(mHeaderBrush);
  SAFERELEASE(mTodayBrush);
  SAFERELEASE(mTodayTextBrush);
}


HRESULT MonthView::ReCreateDeviceResources(ID2D1RenderTarget *renderTarget) {
  if (!renderTarget) {
    return S_OK;
  }
  MakeBrush(renderTarget, mColor, &mBrush);
  MakeBrush(renderTarget, mDimColor, &mDimBrush);
  MakeBrush(renderTarget, mHeaderColor, &mHeaderBrush);
  MakeBrush(renderTarget, mTodayColor, &mTodayBrush);
  MakeBrush(renderTarget, mTodayTextColor, &mTodayTextBrush);
  return S_OK;
}


void MonthView::UpdatePosition(D2D1_RECT_F parentPosition) {
  mArea = parentPosition;
}


bool MonthView::UpdateDWMColor(ARGB, ID2D1RenderTarget *) {
  return false;
}
