//-------------------------------------------------------------------------------------------------
// /Launcher/LauncherLogic.h
// The nModules Project
//
// The parts of the launcher that need no Windows: comparing what was typed with the program
// names, ordering the results, and editing the typed text.
// Standard library only, so tools\tests\launcher_logic_test.cpp builds it with g++ or zig c++.
//-------------------------------------------------------------------------------------------------
#pragma once

#include <cstddef>
#include <string>
#include <vector>

namespace LauncherLogic {
  // A program that can be found: its name as shown, and how often the launcher started it.
  struct Candidate {
    std::wstring name;
    unsigned launches;
  };

  const int NoMatch = -1;

  // The typed text is never longer than this.
  const size_t MaxQueryLength = 64;

  // Lower case, Latin accents folded to their base letter ("Cámara" -> "camara"), runs of
  // spaces collapsed, trimmed. Other scripts are left as they are.
  std::wstring Normalize(const std::wstring &text);

  // How well one typed word fits a name (both normalised): 0 = the name starts with it,
  // 1 = a word of the name starts with it, 2 = the name contains it, NoMatch.
  int WordTier(const std::wstring &normalizedName, const std::wstring &normalizedWord);

  // Every typed word must fit; the result is the worst of their tiers. NoMatch when one
  // does not fit, or when nothing was typed.
  int Tier(const std::wstring &normalizedName, const std::wstring &normalizedQuery);

  // Indexes into candidates, best first, at most limit. Order: tier, then more launches,
  // then the shorter name, then alphabetical. With nothing typed: the candidates that have
  // been started, most often first.
  std::vector<size_t> Search(const std::vector<Candidate> &candidates, const std::wstring &query,
    size_t limit);

  // Editing the typed text. Append stops at a line break, drops control characters and
  // keeps the result within MaxQueryLength.
  std::wstring Append(const std::wstring &query, const std::wstring &text);
  std::wstring DeleteChar(const std::wstring &query);
  // Removes the spaces at the end, then the last word.
  std::wstring DeleteWord(const std::wstring &query);
}
