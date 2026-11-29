//-------------------------------------------------------------------------------------------------
// /ModuleKit/Backdrop.hpp
// The nModules Project
//
// What a top-level window shows behind its own drawing: the desktop as it is, or blurred.
//
//   <Prefix>Backdrop        none | blur | acrylic      (default none)
//   <Prefix>BackdropTint    colour laid over an acrylic backdrop (default #66000000)
//   <Prefix>BackdropCorner  none | small | round       (default none)
//   <Prefix>BlurBehind true is the older spelling of "Backdrop blur".
//
// The blur is DWM's: it covers the window's whole rectangle, whatever the window draws.
// BackdropCorner asks DWM to round that rectangle (small = 4 px, round = 8 px); a window
// with any other outline (cut corners, a picture with transparent parts) shows the blur in
// its transparent parts too. A window only shows its backdrop where it draws with an alpha
// below 255, so the theme decides how much with the colour of its background.
//-------------------------------------------------------------------------------------------------
#pragma once

#include "../Utilities/Common.h"
#include "IColorVal.hpp"

class Settings;

namespace Backdrop {
  enum class Kind { None, Blur, Acrylic };
  enum class Corner { None, Small, Round };

  struct Options {
    Kind kind = Kind::None;
    ARGB tint = 0x66000000;
    Corner corner = Corner::None;
  };

  Kind ParseKind(LPCWSTR text, Kind fallback);
  Corner ParseCorner(LPCWSTR text, Corner fallback);

  // Reads the keys above. blurBehind: the window's BlurBehind setting.
  Options Load(const ::Settings *settings, bool blurBehind);

  // The colour DWM's accent policy wants (0xAABBGGRR) for an ARGB tint. Acrylic with a
  // fully transparent tint is drawn wrong by DWM, so its alpha is at least 1.
  DWORD AccentColor(ARGB tint);

  // Applies the options to a top-level window. Returns false when Windows refuses or does
  // not have the call; the window then looks as it did without a backdrop.
  bool Apply(HWND window, const Options &options);
}
