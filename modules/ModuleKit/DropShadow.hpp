//-------------------------------------------------------------------------------------------------
// /ModuleKit/DropShadow.hpp
// The nModules Project
//
// Drop shadows that follow what is drawn (text, a picture with transparency), painted in the
// same render target, under the thing itself. Shadows of whole top-level windows are
// ShadowWindow's job; these are for things inside a window, like a desktop icon's picture
// and caption.
//-------------------------------------------------------------------------------------------------
#pragma once

#include <d2d1.h>
#include <dwrite.h>

namespace DropShadow {
  struct Params {
    D2D1_COLOR_F color = { 0, 0, 0, 0 };  // transparent = no shadow
    float offsetX = 1;
    float offsetY = 1;
    float blur = 2;                        // px; the gaussian's sigma is blur / 2

    bool Enabled() const { return color.a > 0; }
  };

  /// <summary>
  /// A finished shadow, kept by whoever owns the thing that casts it, so that a repaint draws
  /// one bitmap instead of building an offscreen target and a blur effect again (a desktop
  /// icon has two of these, and a selection rectangle repaints the icons under it on every
  /// mouse move). It remembers what it was made from and is made again when that changes.
  /// The owner calls Reset() when it releases the source: a new object can get the address
  /// of the old one.
  /// </summary>
  struct Cache {
    Cache() = default;
    Cache(const Cache &) {}                               // a copy starts empty
    Cache &operator=(const Cache &) { Reset(); return *this; }
    ~Cache() { Reset(); }
    void Reset();

    ID2D1Bitmap *bitmap = nullptr;   // the shadow, margin px larger than the source on each side
    float margin = 0;
    // What it was made from.
    const void *source = nullptr;
    ID2D1RenderTarget *target = nullptr;
    unsigned epoch = 0;
    float width = 0, height = 0, blur = 0;
    D2D1_COLOR_F color = { 0, 0, 0, 0 };
  };

  /// <summary>
  /// To be called when device resources are discarded: every cache made before is stale.
  /// </summary>
  void DeviceResourcesDiscarded();

  /// <summary>
  /// Paints the shadow of a bitmap that is drawn into dest (scaled to it).
  /// Needs Direct2D 1.1 (Windows 8 and later); does nothing without it.
  /// With a cache the shadow is kept; opacity then fades it (a dragged icon's ghost).
  /// </summary>
  void PaintBitmapShadow(ID2D1RenderTarget *target, ID2D1Bitmap *bitmap, const D2D1_RECT_F &dest, const Params &params,
    Cache *cache = nullptr, float opacity = 1.0f, const void *cacheSource = nullptr);

  /// <summary>
  /// Paints the shadow of a text layout drawn at origin. Without blur it is the text again,
  /// in the shadow colour, offset; with blur it goes through the Direct2D shadow effect.
  /// </summary>
  void PaintTextShadow(ID2D1RenderTarget *target, IDWriteTextLayout *layout, D2D1_POINT_2F origin, const Params &params,
    Cache *cache = nullptr);
}
