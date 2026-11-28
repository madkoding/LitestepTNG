// Test of modules\OSD\OsdLogic (std-only). Built and run by test_osd_logic.py.
// Exit code = number of failed checks.
#include "OsdLogic.h"

#include <iostream>
#include <string>

using namespace OsdLogic;

static int gFailures = 0;

#define CHECK(cond) \
  do { if (!(cond)) { ++gFailures; std::cerr << "FAIL line " << __LINE__ << ": " #cond "\n"; } } while (0)

static BrightnessArgs Rel(int v) { BrightnessArgs a; a.relative = true; a.value = v; return a; }
static BrightnessArgs Abs(int v) { BrightnessArgs a; a.relative = false; a.value = v; return a; }

static void TestParse() {
  BrightnessArgs a;
  CHECK(ParseBrightnessArgs(L"+10", a) && a.relative && a.value == 10 && !a.all);
  CHECK(ParseBrightnessArgs(L" -5 ", a) && a.relative && a.value == -5 && !a.all);
  CHECK(ParseBrightnessArgs(L"40", a) && !a.relative && a.value == 40 && !a.all);
  CHECK(ParseBrightnessArgs(L"all +10", a) && a.all && a.relative && a.value == 10);
  CHECK(ParseBrightnessArgs(L"all 40", a) && a.all && !a.relative && a.value == 40);
  CHECK(!ParseBrightnessArgs(L"", a));
  CHECK(!ParseBrightnessArgs(L"abc", a));
  CHECK(!ParseBrightnessArgs(L"all", a));
  CHECK(!ParseBrightnessArgs(L"+", a));
  CHECK(!ParseBrightnessArgs(L"10x", a));
}

static void TestApply() {
  CHECK(ApplyBrightness(95, Rel(10)) == 100);
  CHECK(ApplyBrightness(5, Rel(-10)) == 0);
  CHECK(ApplyBrightness(50, Abs(40)) == 40);
  CHECK(ApplyBrightness(50, Abs(140)) == 100);
}

static void TestMerge() {
  BrightnessArgs m = Merge(Rel(10), Rel(10));
  CHECK(m.relative && m.value == 20);
  m = Merge(Abs(40), Rel(10));
  CHECK(!m.relative && m.value == 50);
  m = Merge(Abs(95), Rel(10));
  CHECK(!m.relative && m.value == 100);
  m = Merge(Rel(10), Abs(30));
  CHECK(!m.relative && m.value == 30);
}

static void TestDevice() {
  CHECK(PercentToDevice(50, 0, 100) == 50);
  CHECK(PercentToDevice(50, 0, 255) == 128);
  CHECK(PercentToDevice(0, 10, 90) == 10);
  CHECK(PercentToDevice(100, 10, 90) == 90);
  CHECK(DeviceToPercent(128, 0, 255) == 50);
  CHECK(DeviceToPercent(7, 7, 7) == 100);
  CHECK(DeviceToPercent(90, 10, 90) == 100);
}

static void TestFormat() {
  CHECK(FormatLevel(L"VOLUMEN", 58) == L"VOLUMEN 58 %");
  CHECK(FormatLevel(L"BRILLO", -1) == L"BRILLO --");
  CHECK(FormatLevel(L"BRILLO", 0) == L"BRILLO 0 %");
  // Desktops are numbered from 1 on screen; VWM counts from 0.
  CHECK(FormatDesktop(L"ESCRITORIO", 0) == L"ESCRITORIO 1");
  CHECK(FormatDesktop(L"ESCRITORIO", 3) == L"ESCRITORIO 4");
}

int main() {
  TestParse();
  TestApply();
  TestMerge();
  TestDevice();
  TestFormat();
  if (gFailures == 0) std::cout << "all OSD logic checks passed\n";
  return gFailures;
}
