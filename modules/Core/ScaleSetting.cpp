//-------------------------------------------------------------------------------------------------
// /Core/ScaleSetting.cpp
// The nModules Project
//-------------------------------------------------------------------------------------------------
#include "../ModuleKit/LiteStep.h"
#include "../ModuleKit/Scale.hpp"
#include "../ModuleKit/ScaleLogic.h"
#include "ParsedText.hpp"
#include "ScaleSetting.h"

#include <strsafe.h>
#include <string>

static const WCHAR kKey[] = L"Software\\LiteStepTNG";
static const WCHAR kValue[] = L"Scale";


/// <summary>
/// The value that decides the scale: the rc line if it parses, else the registry's.
/// </summary>
static std::wstring CurrentValue() {
  WCHAR rc[64] = L"";
  LiteStep::GetRCString(L"LSScale", rc, L"", _countof(rc));
  bool isAuto = false;
  int percent = 0;
  if (ScaleLogic::ParseScale(rc, isAuto, percent)) {
    return rc;
  }
  WCHAR value[64] = L"";
  DWORD size = sizeof(value);
  if (RegGetValueW(HKEY_CURRENT_USER, kKey, kValue, RRF_RT_REG_SZ, nullptr, value, &size) ==
      ERROR_SUCCESS && ScaleLogic::ParseScale(value, isAuto, percent)) {
    return value;
  }
  return L"auto";
}


/// <summary>
/// [Scale]: "Automática (125 %)" (Windows' scale of the primary monitor) or "150 %".
/// </summary>
static size_t __cdecl ScaleText(LPCWSTR, UCHAR, LPWSTR*, LPWSTR dest, size_t cchDest) {
  bool isAuto = false;
  int percent = 0;
  ScaleLogic::ParseScale(CurrentValue(), isAuto, percent);

  const POINT origin = { 0, 0 };
  const int effective = int(Scale::ForMonitor(MonitorFromPoint(origin, MONITOR_DEFAULTTOPRIMARY)) * 100.0f + 0.5f);
  WCHAR text[128];
  // An LSScale line in the rc files (personal.rc) wins over the menu: say so.
  WCHAR rc[64] = L"";
  LiteStep::GetRCString(L"LSScale", rc, L"", _countof(rc));
  bool rcAuto = false;
  int rcPercent = 0;
  const LPCWSTR fromRc = ScaleLogic::ParseScale(rc, rcAuto, rcPercent) ? L" [LSScale]" : L"";
  if (isAuto) {
    WCHAR label[64];
    LiteStep::GetRCString(L"TxtScaleAuto", label, L"Automatic", _countof(label));
    StringCchPrintfW(text, _countof(text), L"%s (%d %%)%s", label, effective, fromRc);
  } else {
    StringCchPrintfW(text, _countof(text), L"%d %%%s", effective, fromRc);
  }
  StringCchCopyW(dest, cchDest, text);
  return wcslen(dest);
}


/// <summary>
/// !LSScale auto | 150
/// </summary>
static void ScaleBang(HWND, LPCWSTR args) {
  WCHAR value[64] = L"";
  LiteStep::GetToken(args, value, nullptr, FALSE);
  bool isAuto = false;
  int percent = 0;
  if (!ScaleLogic::ParseScale(value, isAuto, percent)) {
    return;
  }
  WCHAR stored[16];
  if (isAuto) {
    StringCchCopyW(stored, _countof(stored), L"auto");
  } else {
    StringCchPrintfW(stored, _countof(stored), L"%d", percent);
  }
  RegSetKeyValueW(HKEY_CURRENT_USER, kKey, kValue, REG_SZ, stored,
    DWORD((wcslen(stored) + 1) * sizeof(WCHAR)));

  // Every window is made at its scale: recycle (posted, so this bang returns first).
  PostMessageW(LiteStep::GetLitestepWnd(), LM_RECYCLE, LR_RECYCLE, 0);
}


void ScaleSetting::Register() {
  RegisterDynamicTextFunction(L"Scale", 0, ScaleText, true);
  LiteStep::AddBangCommand(L"!LSScale", ScaleBang);
}


void ScaleSetting::Unregister() {
  LiteStep::RemoveBangCommand(L"!LSScale");
  UnRegisterDynamicTextFunction(L"Scale", 0);
}
