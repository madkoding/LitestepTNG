//-------------------------------------------------------------------------------------------------
// /Update/UpdateLogic.h
// The nModules Project
//
// The rules of nUpdate that need no Windows: versions, the release GitHub describes, the
// checksum list, the version stamp of a packaged copy, when to remind. Standard library only,
// so tools\tests\test_update_logic.py builds it with g++ or zig c++.
//-------------------------------------------------------------------------------------------------
#pragma once

#include <string>
#include <vector>

namespace UpdateLogic {
  // "v1.2.3", "1.2", "1.2.3-rc1" (a pre-release, older than 1.2.3), "1.2.3+build" (build ignored).
  struct Version {
    bool valid = false;
    std::vector<int> numbers;
    std::string pre; // empty = a release
  };
  Version ParseVersion(const std::string &text);
  // <0, 0, >0 as a is older, equal, newer than b. Missing numbers count as 0 (1.2 == 1.2.0).
  int Compare(const Version &a, const Version &b);
  // True when `latest` is a valid version newer than a valid `current`.
  bool IsNewer(const std::string &latest, const std::string &current);

  // What a packaged copy says about itself: version.txt next to litestep.exe, written by
  // tools\package.ps1 ("version=0.26.6", "repo=owner/name", one per line). A copy built from
  // the repo has none: it is a development copy and is never updated.
  struct Stamp {
    std::string version;
    std::string repo;
  };
  Stamp ParseStamp(const std::string &text);

  // "https://github.com/owner/name", with or without ".git" or a trailing slash, or already
  // "owner/name". Empty when it is not a GitHub repository.
  std::string RepoFromUrl(const std::string &url);
  // Only letters, digits, '-', '_' and '.' on both sides of one '/': safe in a URL path.
  bool IsValidRepo(const std::string &repo);

  // The newest release, from GitHub's /repos/<repo>/releases/latest answer.
  struct Release {
    bool valid = false;
    std::string tag;       // "v0.26.6"
    std::string version;   // "0.26.6"
    std::string page;      // html_url: the release's page
    std::string setupName, setupUrl; // LiteStepTNG-<version>-x64-setup.exe
    std::string sumsUrl;   // SHA256SUMS.txt
    bool draft = false, prerelease = false;
  };
  Release ParseRelease(const std::string &json);

  // The SHA-256 (lower case hex) listed for `fileName` in a "sha256sum" style list
  // ("<hex>  <name>" or "<hex> *<name>"); empty when it is not there.
  std::string FindSha256(const std::string &sums, const std::string &fileName);

  // Whether a new version is announced: always a version not announced before; the same one
  // again after `remindSeconds` (the user closed the box and kept the old version).
  bool ShouldNotify(const std::string &notifiedVersion, long long notifiedAt,
    const std::string &version, long long now, long long remindSeconds);

  // Seconds to wait before the next automatic check: the first one at least `firstDelay`
  // after loading, then every `interval` from the last one (kept across recycles).
  long long NextCheckDelay(long long lastCheck, long long now, long long interval, long long firstDelay);
  // Whether the timer that fired is the check's (it may be one step of a wait longer than a
  // timer can take): never checked, the clock went back, or `interval` has passed.
  bool CheckIsDue(long long lastCheck, long long now, long long interval);

  // A text of the theme with "%v" replaced by the version.
  std::wstring Fill(const std::wstring &text, const std::wstring &version);
}
