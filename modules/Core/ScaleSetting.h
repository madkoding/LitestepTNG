//-------------------------------------------------------------------------------------------------
// /Core/ScaleSetting.h
// The nModules Project
//
// The UI scale setting (see ModuleKit\Scale.hpp).
//
// Bang:          !LSScale auto | <percent>   stores it in HKCU\Software\LiteStepTNG\Scale and
//                                            recycles, so every window is made at the new scale
// Text function: [Scale]   the current setting: "Automática (100 %)" or "150 %" (the label of
//                          auto is TxtScaleAuto). An LSScale line in the rc files wins.
//-------------------------------------------------------------------------------------------------
#pragma once

namespace ScaleSetting {
  void Register();
  void Unregister();
}
