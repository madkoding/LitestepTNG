//-------------------------------------------------------------------------------------------------
// /ModuleKit/Overlay.cpp
// The nModules Project
//
// An overlay for a drawable window. An image or an icon.
//-------------------------------------------------------------------------------------------------
#include "Factories.h"
#include "LiteStep.h"
#include "Overlay.hpp"

#include "../Utilities/CommonD2D.h"

#include <Wincodec.h>
#include <algorithm>

using namespace D2D1;


Overlay::Overlay(D2D1_RECT_F position, D2D1_RECT_F parentPosition, IWICBitmapSource* source, int zOrder) {
  this->position = position;
  this->source = source;
  this->brush = nullptr;
  this->renderTarget = nullptr;
  this->zOrder = zOrder;
  UpdatePosition(parentPosition);
}


Overlay::~Overlay() {
  DiscardDeviceResources();
  SAFERELEASE(this->source);
}


HRESULT Overlay::ReCreateDeviceResources(ID2D1RenderTarget* renderTarget) {
  IWICBitmapScaler* scaler = NULL;
  IWICFormatConverter* converter = NULL;
  IWICImagingFactory* factory = NULL;
  ID2D1Bitmap* bitmap = NULL;
  UINT width, height;

  HRESULT hr = S_OK;

  this->renderTarget = renderTarget;

  if (renderTarget != NULL && this->source != NULL) {
    ASSERT(this->brush == NULL);

    // Create our helper objects.
    hr = Factories::GetWICFactory(reinterpret_cast<LPVOID*>(&factory));
    if (SUCCEEDED(hr)) {
      hr = factory->CreateBitmapScaler(&scaler);
    }
    if (SUCCEEDED(hr)) {
      hr = factory->CreateFormatConverter(&converter);
    }

    // Resize the source to the overlay's size in screen pixels (its layout size times the UI
    // scale, which is the render target's DPI / 96), and make the bitmap at that DPI: Direct2D
    // then draws it pixel for pixel instead of stretching a layout-sized copy.
    FLOAT dpiX = 96.0f, dpiY = 96.0f;
    renderTarget->GetDpi(&dpiX, &dpiY);
    const float scale = dpiX / 96.0f;
    const UINT targetWidth = (std::max)(1u, (UINT)((position.right - position.left) * scale + 0.5f));
    const UINT targetHeight = (std::max)(1u, (UINT)((position.bottom - position.top) * scale + 0.5f));
    IWICBitmapScaler* prescaler = NULL;
    IWICBitmapSource* scalerInput = source;
    if (SUCCEEDED(hr)) {
      hr = source->GetSize(&width, &height);
    }
    // Enlarging by a fraction (a 16 px tray icon to 24 px) with a smooth filter blurs it:
    // first enlarge it by whole pixels (nearest), then shrink that smoothly to the target.
    if (SUCCEEDED(hr) && width > 0 && height > 0 && (targetWidth > width || targetHeight > height) &&
        (targetWidth % width != 0 || targetHeight % height != 0)) {
      const UINT factor = (targetWidth + width - 1) / width;
      if (SUCCEEDED(factory->CreateBitmapScaler(&prescaler)) &&
          SUCCEEDED(prescaler->Initialize(source, width * factor, height * factor, WICBitmapInterpolationModeNearestNeighbor))) {
        scalerInput = prescaler;
      }
    }
    if (SUCCEEDED(hr)) {
      const bool integerEnlarge = targetWidth >= width && width > 0 && targetWidth % width == 0 &&
        scalerInput == source;
      hr = scaler->Initialize(scalerInput, targetWidth, targetHeight,
        integerEnlarge ? WICBitmapInterpolationModeNearestNeighbor :
        (scalerInput != source ? WICBitmapInterpolationModeFant : WICBitmapInterpolationModeCubic));
    }

    // Convert it to an ID2D1Bitmap
    if (SUCCEEDED(hr)) {
      hr = converter->Initialize(scaler, GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, NULL, 0.f, WICBitmapPaletteTypeMedianCut);
    }
    if (SUCCEEDED(hr)) {
      D2D1_BITMAP_PROPERTIES properties = D2D1::BitmapProperties(
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), dpiX, dpiY);
      hr = renderTarget->CreateBitmapFromWicBitmap(converter, &properties, &bitmap);
    }
    SAFERELEASE(prescaler);

    // Create a brush based on the bitmap
    if (SUCCEEDED(hr)) {
      hr = renderTarget->CreateBitmapBrush(bitmap, &this->brush);
    }

    // Move the origin of the brush to match the overlay position
    if (SUCCEEDED(hr)) {
      this->brush->SetTransform(Matrix3x2F::Translation(this->drawingPosition.left, this->drawingPosition.top));
    }

    // Release stuff
    SAFERELEASE(scaler);
    SAFERELEASE(converter);
    SAFERELEASE(bitmap);
  }

  return hr;
}


void Overlay::DiscardDeviceResources() {
  mShadowCache.Reset();
  SAFERELEASE(this->brush);
  this->renderTarget = nullptr;
}


void Overlay::UpdatePosition(D2D1_RECT_F parentPosition) {
  this->drawingPosition = this->position;
  this->drawingPosition.left += parentPosition.left;
  this->drawingPosition.right += parentPosition.left;
  this->drawingPosition.top += parentPosition.top;
  this->drawingPosition.bottom += parentPosition.top;

  // Move the origin of the brush to match the overlay position
  if (this->brush) {
    this->brush->SetTransform(Matrix3x2F::Identity());
    this->brush->SetTransform(Matrix3x2F::Translation(this->drawingPosition.left, this->drawingPosition.top));
  }
}


void Overlay::Paint(ID2D1RenderTarget* renderTarget) {
  if (this->brush != NULL) {
    renderTarget->FillRectangle(this->drawingPosition, this->brush);
  }
}


void Overlay::PaintShadow(ID2D1RenderTarget* renderTarget) {
  if (this->brush != NULL && mShadow.Enabled()) {
    ID2D1Bitmap *bitmap = nullptr;
    this->brush->GetBitmap(&bitmap);
    // A faded overlay (a dragged icon's ghost) casts a fainter shadow.
    DropShadow::PaintBitmapShadow(renderTarget, bitmap, this->drawingPosition, mShadow, &mShadowCache,
      this->brush->GetOpacity());
    SAFERELEASE(bitmap);
  }
}


void Overlay::SetShadow(const DropShadow::Params &shadow) {
  mShadow = shadow;
}


void Overlay::SetSource(IWICBitmapSource* source) {
  mShadowCache.Reset();
  SAFERELEASE(this->brush);
  SAFERELEASE(this->source);
  this->source = source;
  ReCreateDeviceResources(this->renderTarget);
}


ID2D1BitmapBrush *Overlay::GetBrush() {
  return brush;
}


int Overlay::GetZOrder() {
  return this->zOrder;
}


bool Overlay::UpdateDWMColor(ARGB, ID2D1RenderTarget*) {
  return false;
}

