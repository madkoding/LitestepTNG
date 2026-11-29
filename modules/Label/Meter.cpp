//-------------------------------------------------------------------------------------------------
// /Label/Meter.cpp
// The nModules Project
//-------------------------------------------------------------------------------------------------
#include "Meter.hpp"

#include "../ModuleKit/LiteStep.h"
#include "../ModuleKit/Settings.hpp"
#include "../ModuleKit/Window.hpp"
#include "../ModuleKit/Color.h"
#include "../ModuleKit/Factories.h"
#include "../ModuleKit/LiteralColorVal.hpp"
#include "../CoreCom/Core.h"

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
}


Meter::Meter()
  : mSource(nullptr)
  , mStyle(Style::Bar)
  , mMin(0.0), mMax(100.0)
  , mColor(0xFFFFFFFF), mBackColor(0), mFillColor(0)
  , mX(0), mY(0), mWidth(0), mHeight(0)
  , mThickness(2.0f), mCornerRadius(0.0f)
  , mDirection(MeterLogic::Direction::Right)
  , mInterval(1000)
  , mHistory(60)
  , mHasValue(false)
  , mBrush(nullptr), mBackBrush(nullptr), mFillBrush(nullptr)
{
  mArea = D2D1::RectF();
}


Meter::~Meter() {
  DiscardDeviceResources();
  SAFERELEASE(mSource);
}


Meter *Meter::Create(Settings *settings, Window *window) {
  UNREFERENCED_PARAMETER(window);

  WCHAR source[MAX_LINE_LENGTH];
  settings->GetString(L"Meter", source, _countof(source), L"");
  if (source[0] == L'\0') {
    return nullptr;
  }

  IParsedText *parsed = nCore::System::ParseText(source);
  if (!parsed) {
    return nullptr;
  }

  Meter *meter = new Meter();
  meter->mSource = parsed;

  WCHAR buf[32];
  settings->GetString(L"MeterStyle", buf, _countof(buf), L"Bar");
  if (_wcsicmp(buf, L"Graph") == 0) {
    meter->mStyle = Style::Graph;
  } else if (_wcsicmp(buf, L"Ring") == 0) {
    meter->mStyle = Style::Ring;
  }

  settings->GetString(L"MeterDirection", buf, _countof(buf), L"Right");
  if (_wcsicmp(buf, L"Left") == 0) {
    meter->mDirection = MeterLogic::Direction::Left;
  } else if (_wcsicmp(buf, L"Up") == 0) {
    meter->mDirection = MeterLogic::Direction::Up;
  } else if (_wcsicmp(buf, L"Down") == 0) {
    meter->mDirection = MeterLogic::Direction::Down;
  }

  meter->mMin = settings->GetFloat(L"MeterMin", 0.0f);
  meter->mMax = settings->GetFloat(L"MeterMax", 100.0f);
  meter->mColor = ReadColor(settings, L"MeterColor", 0xFFFFFFFF);
  meter->mBackColor = ReadColor(settings, L"MeterBackColor", 0x00000000);
  // Under a graph's line: the line's colour at a quarter of its alpha.
  const ARGB defaultFill = (((meter->mColor >> 24) / 4) << 24) | (meter->mColor & 0x00FFFFFF);
  meter->mFillColor = ReadColor(settings, L"MeterFillColor", defaultFill);
  meter->mX = settings->GetFloat(L"MeterX", 0.0f);
  meter->mY = settings->GetFloat(L"MeterY", 0.0f);
  meter->mWidth = settings->GetFloat(L"MeterWidth", 0.0f);
  meter->mHeight = settings->GetFloat(L"MeterHeight", 0.0f);
  meter->mThickness = (std::max)(0.5f, settings->GetFloat(L"MeterThickness", 2.0f));
  meter->mCornerRadius = (std::max)(0.0f, settings->GetFloat(L"MeterCornerRadius", 0.0f));
  meter->mInterval = UINT((std::max)(100, (std::min)(settings->GetInt(L"MeterInterval", 1000), 3600000)));
  meter->mHistory = MeterLogic::History(size_t((std::max)(2, (std::min)(settings->GetInt(L"MeterSamples", 60), 2000))));

  meter->Sample();
  return meter;
}


bool Meter::Sample() {
  WCHAR text[256] = { 0 };
  double value = 0.0;
  if (!mSource || !mSource->Evaluate(text, _countof(text)) || !MeterLogic::ParseNumber(text, &value)) {
    // No number yet (a source that is still starting): keep what is drawn.
    return false;
  }
  const double before = mHistory.Latest();
  const bool first = !mHasValue;
  mHasValue = true;
  mHistory.Push(MeterLogic::Fraction(value, mMin, mMax));
  // A graph moves on every reading; a bar or a ring only when the value does.
  return mStyle == Style::Graph || first || mHistory.Latest() != before;
}


D2D1_RECT_F Meter::Box() const {
  D2D1_RECT_F box;
  box.left = mArea.left + mX;
  box.top = mArea.top + mY;
  box.right = mWidth > 0.0f ? box.left + mWidth : mArea.right + mWidth;
  box.bottom = mHeight > 0.0f ? box.top + mHeight : mArea.bottom + mHeight;
  return box;
}


void Meter::Paint(ID2D1RenderTarget *renderTarget) {
  const D2D1_RECT_F box = Box();
  const float width = box.right - box.left, height = box.bottom - box.top;
  if (!mHasValue || width <= 0.0f || height <= 0.0f) {
    return;
  }

  switch (mStyle) {
  case Style::Bar: {
    if (mBackBrush) {
      renderTarget->FillRoundedRectangle(D2D1::RoundedRect(box, mCornerRadius, mCornerRadius), mBackBrush);
    }
    if (mBrush) {
      const MeterLogic::Box whole = { box.left, box.top, box.right, box.bottom };
      const MeterLogic::Box fill = MeterLogic::BarFill(whole, mHistory.Latest(), mDirection);
      if (fill.right > fill.left && fill.bottom > fill.top) {
        // Clipped to the track's shape, so a short fill keeps the track's round end
        // instead of becoming a blob narrower than its own corners.
        ID2D1Factory *factory = nullptr;
        ID2D1RoundedRectangleGeometry *track = nullptr;
        renderTarget->GetFactory(&factory);
        if (mCornerRadius > 0.0f && factory && SUCCEEDED(factory->CreateRoundedRectangleGeometry(
            D2D1::RoundedRect(box, mCornerRadius, mCornerRadius), &track))) {
          renderTarget->PushLayer(D2D1::LayerParameters(box, track), nullptr);
          renderTarget->FillRectangle(D2D1::RectF(fill.left, fill.top, fill.right, fill.bottom), mBrush);
          renderTarget->PopLayer();
        } else {
          renderTarget->FillRectangle(D2D1::RectF(fill.left, fill.top, fill.right, fill.bottom), mBrush);
        }
        SAFERELEASE(track);
        SAFERELEASE(factory);
      }
    }
    break;
  }

  case Style::Graph: {
    const std::vector<MeterLogic::Point> points = MeterLogic::GraphPoints(mHistory, width, height);
    if (points.size() < 2) {
      break;
    }
    ID2D1Factory *factory = nullptr;
    renderTarget->GetFactory(&factory);
    if (!factory) {
      break;
    }
    renderTarget->PushAxisAlignedClip(box, D2D1_ANTIALIAS_MODE_ALIASED);

    if (mFillBrush) {
      ID2D1PathGeometry *area = nullptr;
      ID2D1GeometrySink *sink = nullptr;
      if (SUCCEEDED(factory->CreatePathGeometry(&area)) && SUCCEEDED(area->Open(&sink))) {
        sink->BeginFigure(D2D1::Point2F(box.left + points.front().x, box.bottom), D2D1_FIGURE_BEGIN_FILLED);
        for (const MeterLogic::Point &p : points) {
          sink->AddLine(D2D1::Point2F(box.left + p.x, box.top + p.y));
        }
        sink->AddLine(D2D1::Point2F(box.left + points.back().x, box.bottom));
        sink->EndFigure(D2D1_FIGURE_END_CLOSED);
        sink->Close();
        renderTarget->FillGeometry(area, mFillBrush);
      }
      SAFERELEASE(sink);
      SAFERELEASE(area);
    }

    if (mBrush) {
      ID2D1PathGeometry *line = nullptr;
      ID2D1GeometrySink *sink = nullptr;
      if (SUCCEEDED(factory->CreatePathGeometry(&line)) && SUCCEEDED(line->Open(&sink))) {
        // Half a line's width inside the box, so a value of 0 or 100 % is not cut in half.
        const float inset = mThickness / 2.0f;
        const float scaleY = height > mThickness ? (height - mThickness) / height : 1.0f;
        sink->BeginFigure(D2D1::Point2F(box.left + points.front().x, box.top + inset + points.front().y * scaleY),
          D2D1_FIGURE_BEGIN_HOLLOW);
        for (size_t i = 1; i < points.size(); ++i) {
          sink->AddLine(D2D1::Point2F(box.left + points[i].x, box.top + inset + points[i].y * scaleY));
        }
        sink->EndFigure(D2D1_FIGURE_END_OPEN);
        sink->Close();
        renderTarget->DrawGeometry(line, mBrush, mThickness);
      }
      SAFERELEASE(sink);
      SAFERELEASE(line);
    }

    renderTarget->PopAxisAlignedClip();
    SAFERELEASE(factory);
    break;
  }

  case Style::Ring: {
    const float cx = (box.left + box.right) / 2.0f, cy = (box.top + box.bottom) / 2.0f;
    const float radius = (std::min)(width, height) / 2.0f - mThickness / 2.0f;
    if (radius <= 0.0f) {
      break;
    }
    if (mBackBrush) {
      renderTarget->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), radius, radius), mBackBrush, mThickness);
    }
    const double fraction = mHistory.Latest();
    if (!mBrush || fraction <= 0.0) {
      break;
    }
    if (fraction >= 0.999) {
      renderTarget->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), radius, radius), mBrush, mThickness);
      break;
    }
    ID2D1Factory *factory = nullptr;
    ID2D1PathGeometry *arc = nullptr;
    ID2D1GeometrySink *sink = nullptr;
    ID2D1StrokeStyle *roundEnds = nullptr;
    renderTarget->GetFactory(&factory);
    if (factory && SUCCEEDED(factory->CreatePathGeometry(&arc)) && SUCCEEDED(arc->Open(&sink))) {
      const MeterLogic::Point end = MeterLogic::ArcEnd(cx, cy, radius, fraction);
      sink->BeginFigure(D2D1::Point2F(cx, cy - radius), D2D1_FIGURE_BEGIN_HOLLOW);
      sink->AddArc(D2D1::ArcSegment(D2D1::Point2F(end.x, end.y), D2D1::SizeF(radius, radius), 0.0f,
        D2D1_SWEEP_DIRECTION_CLOCKWISE, fraction > 0.5 ? D2D1_ARC_SIZE_LARGE : D2D1_ARC_SIZE_SMALL));
      sink->EndFigure(D2D1_FIGURE_END_OPEN);
      sink->Close();
      factory->CreateStrokeStyle(D2D1::StrokeStyleProperties(D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND),
        nullptr, 0, &roundEnds);
      renderTarget->DrawGeometry(arc, mBrush, mThickness, roundEnds);
    }
    SAFERELEASE(roundEnds);
    SAFERELEASE(sink);
    SAFERELEASE(arc);
    SAFERELEASE(factory);
    break;
  }
  }
}


void Meter::DiscardDeviceResources() {
  SAFERELEASE(mBrush);
  SAFERELEASE(mBackBrush);
  SAFERELEASE(mFillBrush);
}


HRESULT Meter::ReCreateDeviceResources(ID2D1RenderTarget *renderTarget) {
  if (!renderTarget) {
    return S_OK; // a child whose top-level window has no target yet: asked again later
  }
  MakeBrush(renderTarget, mColor, &mBrush);
  MakeBrush(renderTarget, mBackColor, &mBackBrush);
  MakeBrush(renderTarget, mFillColor, &mFillBrush);
  return S_OK;
}


void Meter::UpdatePosition(D2D1_RECT_F parentPosition) {
  mArea = parentPosition;
}


bool Meter::UpdateDWMColor(ARGB, ID2D1RenderTarget *) {
  return false;
}
