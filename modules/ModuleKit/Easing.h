//-------------------------------------------------------------------------------------------------
// /ModuleKit/Easing.h
// The nModules Project
//
// Functions for calculating easings.
//-------------------------------------------------------------------------------------------------
#pragma once

#include "../Utilities/Common.h"

namespace Easing {
  enum class Type {
    Linear,
    Squared,
    Cubic,
    Quadractic,
    Bounce,
    Elastic,
    Sine,
    EaseOut,      // fast start, soft landing (cubic)
    EaseInOut,    // soft start and landing (cubic)
    EaseOutExpo,  // very fast start, long soft tail
    EaseOutBack   // goes a little past the end and settles back
  };

  float Transform(float progress, Type easingType);
  Type EasingFromString(LPCWSTR str);
}

