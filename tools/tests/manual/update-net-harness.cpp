// Manual check of nUpdate's network side (modules\Update\Net.cpp + UpdateLogic.cpp), without
// LiteStep: asks GitHub for the latest release of a repository, prints what ParseRelease made of
// it, downloads the installer it names and prints the SHA-256 that Net::Download computed. Run
// by tools\tests\manual\update-net.ps1, which compares that hash with Get-FileHash and, when the
// release has SHA256SUMS.txt, with the listed one.
//   update-net-harness.exe <owner/name> <download folder>
#include "Net.hpp"
#include "UpdateLogic.h"

#include <cstdio>

int wmain(int argc, wchar_t **argv) {
  if (argc < 3) {
    fwprintf(stderr, L"usage: update-net-harness <owner/name> <download folder>\n");
    return 2;
  }
  const std::string repo = UpdateLogic::RepoFromUrl(Net::Narrow(argv[1]));
  if (repo.empty()) {
    fwprintf(stderr, L"not a repository: %ls\n", argv[1]);
    return 2;
  }
  std::atomic<bool> cancel(false);
  std::string body;
  DWORD status = 0;
  std::wstring error;
  if (!Net::Get(Net::Widen("https://api.github.com/repos/" + repo + "/releases/latest"),
        L"application/vnd.github+json", 1024 * 1024, body, status, error, cancel)) {
    wprintf(L"check failed: %ls\n", error.c_str());
    return 1;
  }
  const UpdateLogic::Release release = UpdateLogic::ParseRelease(body);
  wprintf(L"valid=%d version=%hs page=%hs\nsetup=%hs\nsums=%hs\n", release.valid ? 1 : 0,
    release.version.c_str(), release.page.c_str(), release.setupUrl.c_str(), release.sumsUrl.c_str());
  if (!release.valid || release.setupUrl.empty()) {
    return 1;
  }

  if (!release.sumsUrl.empty()) {
    std::string sums;
    if (Net::Get(Net::Widen(release.sumsUrl), nullptr, 64 * 1024, sums, status, error, cancel)) {
      wprintf(L"listed=%hs\n", UpdateLogic::FindSha256(sums, release.setupName).c_str());
    } else {
      wprintf(L"sums failed: %ls\n", error.c_str());
    }
  }

  const std::wstring path = std::wstring(argv[2]) + L"\\" + Net::Widen(release.setupName);
  std::string hash;
  if (!Net::Download(Net::Widen(release.setupUrl), path, 512 * 1024 * 1024, hash, error, cancel)) {
    wprintf(L"download failed: %ls\n", error.c_str());
    return 1;
  }
  wprintf(L"file=%ls\nsha256=%hs\n", path.c_str(), hash.c_str());

  // Too small a limit must fail and leave no file behind.
  // (not "small": the Windows headers define it as char)
  const std::wstring tooSmall = std::wstring(argv[2]) + L"\\too-small.bin";
  const bool refused = !Net::Download(Net::Widen(release.setupUrl), tooSmall, 1024, hash, error, cancel) &&
    GetFileAttributesW(tooSmall.c_str()) == INVALID_FILE_ATTRIBUTES;
  wprintf(L"limit=%ls (%ls)\n", refused ? L"refused" : L"NOT REFUSED", error.c_str());
  // Plain http is refused before anything is sent.
  const bool http = !Net::Get(L"http://example.com/", nullptr, 1024, body, status, error, cancel);
  wprintf(L"http=%ls (%ls)\n", http ? L"refused" : L"NOT REFUSED", error.c_str());
  return refused && http ? 0 : 1;
}
