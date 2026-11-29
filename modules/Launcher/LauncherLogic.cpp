//-------------------------------------------------------------------------------------------------
// /Launcher/LauncherLogic.cpp
// The nModules Project
//
// Matching, ordering and text editing for the launcher. Standard library only.
//-------------------------------------------------------------------------------------------------
#include "LauncherLogic.h"

#include <algorithm>
#include <cwctype>

namespace {
  // The base letter of an accented Latin letter (U+00C0..U+017F), in lower case; any other
  // character in lower case. One letter in, one letter out: ligatures stay as they are.
  wchar_t Fold(wchar_t c) {
    // Latin-1 Supplement, U+00C0..U+00FF. '\0' = keep the character.
    static const char latin1[] =
      "aaaaaa\0ceeeeiiii" "\0nooooo\0ouuuuy\0\0"
      "aaaaaa\0ceeeeiiii" "\0nooooo\0ouuuuy\0y";
    // Latin Extended-A, U+0100..U+017F.
    static const char extendedA[] =
      "aaaaaaccccccccdd" "ddeeeeeeeeeegggg" "gggghhhhiiiiiiii" "ii\0\0jjkk\0lllllll"
      "lllnnnnnn\0\0\0oooo" "oo\0\0rrrrrrssssss" "ssttttttuuuuuuuu" "uuuuwwyyyzzzzzz\0";
    static_assert(sizeof(latin1) == 0x40 + 1, "one entry per character of U+00C0..U+00FF");
    static_assert(sizeof(extendedA) == 0x80 + 1, "one entry per character of U+0100..U+017F");
    char base = '\0';
    if (c >= 0x00C0 && c <= 0x00FF) {
      base = latin1[c - 0x00C0];
    } else if (c >= 0x0100 && c <= 0x017F) {
      base = extendedA[c - 0x0100];
    }
    return base != '\0' ? wchar_t(base) : wchar_t(std::towlower(c));
  }

  bool IsSpace(wchar_t c) {
    return c == L' ' || c == L'\t' || c == 0x00A0;
  }

  bool StartsWithAt(const std::wstring &text, size_t at, const std::wstring &word) {
    return text.compare(at, word.size(), word) == 0;
  }

  // One candidate that matched, with what the order depends on.
  struct Ranked {
    int tier;                        // 0 is best; always 0 when nothing was typed
    unsigned launches;
    size_t length;                   // of the normalised name
    const std::wstring *normalized;  // the normalised name
    size_t index;                    // in the candidates: the last tie-breaker
  };

  // True when a goes before b in the results.
  bool Better(const Ranked &a, const Ranked &b) {
    // Each line decides only when the two differ, so Better(x, x) is false: std::sort needs
    // a strict weak ordering.
    if (a.tier != b.tier) return a.tier < b.tier;
    if (a.launches != b.launches) return a.launches > b.launches;
    if (a.length != b.length) return a.length < b.length;
    if (*a.normalized != *b.normalized) return *a.normalized < *b.normalized;
    return a.index < b.index;
  }
}


std::wstring LauncherLogic::Normalize(const std::wstring &text) {
  std::wstring result;
  result.reserve(text.size());
  bool pendingSpace = false;
  for (wchar_t c : text) {
    if (IsSpace(c)) {
      pendingSpace = !result.empty();
      continue;
    }
    if (pendingSpace) {
      result.push_back(L' ');
      pendingSpace = false;
    }
    result.push_back(Fold(c));
  }
  return result;
}


int LauncherLogic::WordTier(const std::wstring &name, const std::wstring &word) {
  if (word.empty() || word.size() > name.size()) {
    return NoMatch;
  }
  if (StartsWithAt(name, 0, word)) {
    return 0;
  }
  bool found = false;
  for (size_t at = name.find(word, 1); at != std::wstring::npos; at = name.find(word, at + 1)) {
    if (!std::iswalnum(name[at - 1])) {
      return 1;
    }
    found = true;
  }
  return found ? 2 : NoMatch;
}


int LauncherLogic::Tier(const std::wstring &name, const std::wstring &query) {
  int worst = NoMatch;
  size_t start = 0;
  while (start < query.size()) {
    size_t end = query.find(L' ', start);
    if (end == std::wstring::npos) {
      end = query.size();
    }
    if (end > start) {
      int tier = WordTier(name, query.substr(start, end - start));
      if (tier == NoMatch) {
        return NoMatch;
      }
      worst = std::max(worst, tier);
    }
    start = end + 1;
  }
  return worst;
}


std::vector<size_t> LauncherLogic::Search(const std::vector<Candidate> &candidates,
    const std::wstring &query, size_t limit) {
  const std::wstring normalizedQuery = Normalize(query);

  std::vector<std::wstring> names;
  names.reserve(candidates.size());
  for (const Candidate &candidate : candidates) {
    names.push_back(Normalize(candidate.name));
  }

  std::vector<Ranked> ranked;
  for (size_t i = 0; i < candidates.size(); ++i) {
    int tier;
    if (normalizedQuery.empty()) {
      if (candidates[i].launches == 0) {
        continue;
      }
      tier = 0;
    } else {
      tier = Tier(names[i], normalizedQuery);
      if (tier == NoMatch) {
        continue;
      }
    }
    ranked.push_back({ tier, candidates[i].launches, names[i].size(), &names[i], i });
  }

  std::sort(ranked.begin(), ranked.end(), Better);

  std::vector<size_t> result;
  for (size_t i = 0; i < ranked.size() && i < limit; ++i) {
    result.push_back(ranked[i].index);
  }
  return result;
}


std::wstring LauncherLogic::Append(const std::wstring &query, const std::wstring &text) {
  std::wstring result = query;
  for (wchar_t c : text) {
    if (c == L'\r' || c == L'\n' || result.size() >= MaxQueryLength) {
      break;
    }
    if (c >= 0x20 && c != 0x7F) {
      result.push_back(c);
    }
  }
  return result;
}


std::wstring LauncherLogic::DeleteChar(const std::wstring &query) {
  return query.empty() ? query : query.substr(0, query.size() - 1);
}


std::wstring LauncherLogic::DeleteWord(const std::wstring &query) {
  size_t end = query.size();
  while (end > 0 && IsSpace(query[end - 1])) {
    --end;
  }
  while (end > 0 && !IsSpace(query[end - 1])) {
    --end;
  }
  return query.substr(0, end);
}
