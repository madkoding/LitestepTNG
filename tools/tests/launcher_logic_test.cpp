// Test of modules\Launcher\LauncherLogic (std-only). Built and run by test_launcher_logic.py.
// Exit code = number of failed checks.
#include "LauncherLogic.h"

#include <iostream>
#include <string>
#include <vector>

using namespace LauncherLogic;

static int gFailures = 0;

#define CHECK(cond) \
  do { if (!(cond)) { ++gFailures; std::cerr << "FAIL line " << __LINE__ << ": " #cond "\n"; } } while (0)

// The names found for a query, best first.
static std::vector<std::wstring> Names(const std::vector<Candidate> &candidates,
    const std::wstring &query, size_t limit = 8) {
  std::vector<std::wstring> names;
  for (size_t index : Search(candidates, query, limit)) {
    names.push_back(candidates[index].name);
  }
  return names;
}

static std::vector<std::wstring> List(std::initializer_list<const wchar_t*> names) {
  return std::vector<std::wstring>(names.begin(), names.end());
}

static void TestNormalize() {
  // Accents written as escapes: the test does not depend on the file's encoding.
  CHECK(Normalize(L"  Cámara   Ñandú ") == L"camara nandu");
  CHECK(Normalize(L"ÀÉÎÕÜç") == L"aeiouc");
  CHECK(Normalize(L"计算器") == L"计算器");
  CHECK(Normalize(L"") == L"");
}

static void TestWordTier() {
  CHECK(WordTier(L"firefox", L"fire") == 0);
  CHECK(WordTier(L"mozilla firefox", L"fire") == 1);
  CHECK(WordTier(L"campfire", L"fire") == 2);
  CHECK(WordTier(L"notepad", L"fire") == NoMatch);
  // Punctuation separates words.
  CHECK(WordTier(L"visual-studio code", L"studio") == 1);
}

static void TestTier() {
  CHECK(Tier(L"visual studio code", L"vis code") == 1);
  CHECK(Tier(L"visual studio code", L"vis xyz") == NoMatch);
  CHECK(Tier(L"x", L"") == NoMatch);
}

static void TestSearchOrder() {
  // Starts with it, then a word starts with it, then contains it.
  CHECK(Names({ {L"Campfire", 0}, {L"Windows Firewall", 0}, {L"Firefox", 0} }, L"fire")
    == List({ L"Firefox", L"Windows Firewall", L"Campfire" }));
  // Same tier: what was started more often comes first.
  CHECK(Names({ {L"Firefox", 1}, {L"Firewall", 5} }, L"fire") == List({ L"Firewall", L"Firefox" }));
  // Same tier and count: the shorter name, then alphabetical.
  CHECK(Names({ {L"Paint 3D", 0}, {L"Paint", 0}, {L"Pages", 0} }, L"pa")
    == List({ L"Pages", L"Paint", L"Paint 3D" }));
  // A better tier beats any number of launches.
  CHECK(Names({ {L"Campfire", 99}, {L"Firefox", 0} }, L"fire") == List({ L"Firefox", L"Campfire" }));
}

static void TestSearchInput() {
  // The query is normalised like the names.
  CHECK(Names({ {L"Camara", 0} }, L"CÁM") == List({ L"Camara" }));
  CHECK(Names({ {L"Cámara", 0} }, L"camara") == List({ L"Cámara" }));
  CHECK(Names({ {L"Notepad", 0} }, L"fire").empty());
  CHECK(Names({}, L"fire").empty());

  std::vector<Candidate> many;
  for (int i = 0; i < 20; ++i) {
    many.push_back({ L"App " + std::to_wstring(i), 0 });
  }
  CHECK(Search(many, L"app", 8).size() == 8);
}

static void TestEmptyQuery() {
  // Only what has been started, most often first.
  CHECK(Names({ {L"A", 0}, {L"B", 3}, {L"C", 7} }, L"") == List({ L"C", L"B" }));
  CHECK(Names({ {L"A", 0}, {L"B", 3}, {L"C", 7} }, L"   ") == List({ L"C", L"B" }));
  CHECK(Names({ {L"A", 0} }, L"").empty());
}

static void TestEditing() {
  CHECK(Append(L"ab", L"c\r\nd") == L"abc");
  CHECK(Append(L"", std::wstring(100, L'x')).size() == MaxQueryLength);
  CHECK(Append(std::wstring(MaxQueryLength, L'x'), L"y").size() == MaxQueryLength);
  CHECK(Append(L"a", L"\t\x01" L"b") == L"ab");
  CHECK(Append(L"a", L"") == L"a");
  CHECK(DeleteChar(L"") == L"");
  CHECK(DeleteChar(L"ab") == L"a");
  CHECK(DeleteWord(L"visual studio  ") == L"visual ");
  CHECK(DeleteWord(L"one") == L"");
  CHECK(DeleteWord(L"") == L"");
}

int main() {
  TestNormalize();
  TestWordTier();
  TestTier();
  TestSearchOrder();
  TestSearchInput();
  TestEmptyQuery();
  TestEditing();
  if (gFailures == 0) std::cout << "all launcher logic checks passed\n";
  return gFailures;
}
