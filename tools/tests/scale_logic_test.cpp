// Test of modules\ModuleKit\ScaleLogic (std-only). Built and run by test_scale_logic.py.
// Exit code = number of failed checks.
#include "ScaleLogic.h"

#include <cmath>
#include <iostream>

using namespace ScaleLogic;

static int gFailures = 0;

#define CHECK(cond) \
  do { if (!(cond)) { ++gFailures; std::cerr << "FAIL line " << __LINE__ << ": " #cond "\n"; } } while (0)

static bool Near(float a, float b) { return std::fabs(a - b) < 0.0001f; }

int main() {
  bool isAuto = false;
  int percent = 0;
  CHECK(ParseScale(L"auto", isAuto, percent) && isAuto);
  CHECK(ParseScale(L"AUTO", isAuto, percent) && isAuto);
  CHECK(ParseScale(L" 150 ", isAuto, percent) && !isAuto && percent == 150);
  CHECK(ParseScale(L"125%", isAuto, percent) && !isAuto && percent == 125);
  CHECK(!ParseScale(L"abc", isAuto, percent));
  CHECK(!ParseScale(L"", isAuto, percent));
  CHECK(!ParseScale(L"150x", isAuto, percent));

  // Precedence: the rc line, then the registry, then auto.
  CHECK(Near(Resolve(L"200", L"150", 96), 2.0f));
  CHECK(Near(Resolve(L"", L"150", 96), 1.5f));
  CHECK(Near(Resolve(L"", L"", 144), 1.5f));
  CHECK(Near(Resolve(L"auto", L"200", 120), 1.25f));
  CHECK(Near(Resolve(L"junk", L"175", 96), 1.75f));   // an rc value that does not parse is ignored
  CHECK(Near(Resolve(L"", L"", 0), 1.0f));            // no DPI known: 100 %

  // Clamped to 50-300 %.
  CHECK(Near(Resolve(L"10", L"", 96), 0.5f));
  CHECK(Near(Resolve(L"999", L"", 96), 3.0f));

  // Layout units to physical pixels.
  CHECK(ToPhysical(204.0f, 1.0f) == 204);
  CHECK(ToPhysical(204.0f, 1.5f) == 306);
  CHECK(ToPhysical(25.0f, 1.25f) == 31);   // 31.25

  if (gFailures == 0) std::cout << "all scale logic checks passed\n";
  return gFailures;
}
