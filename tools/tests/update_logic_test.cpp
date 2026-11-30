// Test of modules\Update\UpdateLogic (std-only). Built and run by test_update_logic.py.
// Exit code = number of failed checks.
#include "UpdateLogic.h"

#include <iostream>

using namespace UpdateLogic;

static int gFailures = 0;

static void Check(bool ok, const char *what) {
  if (!ok) {
    ++gFailures;
    std::cout << "FAIL " << what << "\n";
  }
}

static const char kRelease[] = R"({
  "url": "https://api.github.com/repos/madkoding/LitestepTNG/releases/1",
  "html_url": "https://github.com/madkoding/LitestepTNG/releases/tag/v0.26.6",
  "tag_name": "v0.26.6",
  "name": "LiteStep TNG 0.26.6 \"quoted\" é",
  "draft": false,
  "prerelease": false,
  "author": { "login": "x", "id": 1, "site_admin": false },
  "assets": [
    { "name": "fontnote.isi", "size": 10, "browser_download_url": "https://github.com/madkoding/LitestepTNG/releases/download/v0.26.6/fontnote.isi" },
    { "name": "LiteStepTNG-0.26.6-x64-setup.exe", "size": 5000000, "uploader": { "login": "y" },
      "browser_download_url": "https://github.com/madkoding/LitestepTNG/releases/download/v0.26.6/LiteStepTNG-0.26.6-x64-setup.exe" },
    { "name": "LiteStepTNG-0.26.6-x64.zip", "browser_download_url": "https://github.com/madkoding/LitestepTNG/releases/download/v0.26.6/LiteStepTNG-0.26.6-x64.zip" },
    { "name": "SHA256SUMS.txt", "browser_download_url": "https://github.com/madkoding/LitestepTNG/releases/download/v0.26.6/SHA256SUMS.txt" }
  ],
  "body": "[\"not\", {\"an\": \"asset\"}]\n- line"
})";

int main() {
  // Versions.
  Check(ParseVersion("v1.2.3").valid && ParseVersion("v1.2.3").numbers.size() == 3, "v prefix");
  Check(!ParseVersion("").valid && !ParseVersion("v").valid && !ParseVersion("abc").valid, "not versions");
  Check(!ParseVersion("1..2").valid && !ParseVersion("1.2.").valid, "empty number");
  Check(ParseVersion("1.2.3-rc1").pre == "rc1", "pre-release");
  Check(ParseVersion("1.2.3+abc").pre.empty() && ParseVersion("1.2.3+abc").valid, "build ignored");
  Check(IsNewer("0.26.6", "0.26.5"), "patch");
  Check(IsNewer("v0.27.0", "0.26.9"), "minor, with v");
  Check(IsNewer("0.26.10", "0.26.9"), "numbers, not text");
  Check(!IsNewer("0.26.5", "0.26.5"), "equal");
  Check(!IsNewer("0.26.4", "0.26.5"), "older");
  Check(!IsNewer("1.2", "1.2.0") && !IsNewer("1.2.0", "1.2"), "1.2 == 1.2.0");
  Check(IsNewer("1.2.3", "1.2.3-rc1"), "a release after its pre-release");
  Check(!IsNewer("1.2.3-rc1", "1.2.3"), "a pre-release before its release");
  Check(IsNewer("1.2.3-rc2", "1.2.3-rc1"), "two pre-releases");
  Check(!IsNewer("garbage", "0.26.5"), "invalid latest");
  Check(IsNewer("0.26.6", "0.0.0-dev.12"), "after a development build");
  Check(!IsNewer("0.26.6", ""), "no current version");

  // The stamp.
  Stamp stamp = ParseStamp("\xEF\xBB\xBFversion=0.26.6\r\nrepo=madkoding/LitestepTNG\r\n; comment\r\n");
  Check(stamp.version == "0.26.6" && stamp.repo == "madkoding/LitestepTNG", "stamp with BOM and CRLF");
  stamp = ParseStamp("  version = 1.0 \nother=x\n");
  Check(stamp.version == "1.0" && stamp.repo.empty(), "stamp spaces, unknown key");
  Check(ParseStamp("").version.empty(), "empty stamp");

  // Repositories.
  Check(RepoFromUrl("https://github.com/madkoding/LitestepTNG") == "madkoding/LitestepTNG", "repo url");
  Check(RepoFromUrl("https://github.com/madkoding/LitestepTNG.git/") == "madkoding/LitestepTNG", ".git and slash");
  Check(RepoFromUrl("madkoding/LitestepTNG") == "madkoding/LitestepTNG", "already a slug");
  Check(RepoFromUrl("https://gitlab.com/a/b").empty(), "not GitHub");
  Check(RepoFromUrl("https://github.com/a").empty(), "no repository name");
  Check(IsValidRepo("a-b_c.d/e.f") && !IsValidRepo("a/b/c") && !IsValidRepo("a/b?x") && !IsValidRepo("/b") && !IsValidRepo("a/"), "valid repos");
  Check(!IsValidRepo("a/..") && !IsValidRepo("../b"), "dot names");

  // The release.
  Release release = ParseRelease(kRelease);
  Check(release.valid, "release parsed");
  Check(release.tag == "v0.26.6" && release.version == "0.26.6", "tag and version");
  Check(release.page == "https://github.com/madkoding/LitestepTNG/releases/tag/v0.26.6", "page");
  Check(release.setupName == "LiteStepTNG-0.26.6-x64-setup.exe", "setup name");
  Check(release.setupUrl == "https://github.com/madkoding/LitestepTNG/releases/download/v0.26.6/LiteStepTNG-0.26.6-x64-setup.exe", "setup url");
  Check(release.sumsUrl == "https://github.com/madkoding/LitestepTNG/releases/download/v0.26.6/SHA256SUMS.txt", "sums url");
  Check(!release.draft && !release.prerelease, "flags");
  Release noAssets = ParseRelease(R"({"tag_name":"v1.0.0","html_url":"https://x","assets":[],"prerelease":true})");
  Check(noAssets.valid && noAssets.setupUrl.empty() && noAssets.sumsUrl.empty() && noAssets.prerelease, "no assets");
  Check(!ParseRelease("").valid && !ParseRelease("{").valid && !ParseRelease("[1,2]").valid, "not a release");
  Check(!ParseRelease(R"({"message":"Not Found"})").valid, "GitHub error answer");
  Check(!ParseRelease(R"({"tag_name":"latest"})").valid, "a tag that is not a version");
  Release other = ParseRelease(R"({"tag_name":"v2.0.0","assets":[{"name":"LiteStepTNG-1.0.0-x64-setup.exe","browser_download_url":"https://x/old.exe"}]})");
  Check(other.valid && other.setupUrl.empty(), "the setup of another version is not taken");
  Release http = ParseRelease(R"({"tag_name":"v2.0.0","assets":[{"name":"LiteStepTNG-2.0.0-x64-setup.exe","browser_download_url":"http://x/a.exe"},{"name":"SHA256SUMS.txt","browser_download_url":"http://x/s"}]})");
  Check(http.valid && http.setupUrl.empty() && http.sumsUrl.empty(), "only https downloads");

  // Checksums.
  const std::string hash = "9F86D081884C7D659A2FEAA0C55AD015A3BF4F1B2B0B822CD15D6C15B0F00A08";
  const std::string lower = "9f86d081884c7d659a2feaa0c55ad015a3bf4f1b2b0b822cd15d6c15b0f00a08";
  const std::string sums = "0000000000000000000000000000000000000000000000000000000000000000  LiteStepTNG-0.26.6-x64.zip\r\n"
    + hash + " *LiteStepTNG-0.26.6-x64-setup.exe\r\n";
  Check(FindSha256(sums, "LiteStepTNG-0.26.6-x64-setup.exe") == lower, "binary mode, upper case");
  Check(FindSha256(lower + "  a.exe\n", "a.exe") == lower, "text mode");
  Check(FindSha256(sums, "LiteStepTNG-0.26.6-x64-setup").empty(), "the whole name must match");
  Check(FindSha256("abc  a.exe\n", "a.exe").empty(), "too short");
  Check(FindSha256(std::string(64, 'g') + "  a.exe\n", "a.exe").empty(), "not hex");

  // Reminders.
  Check(ShouldNotify("", 0, "0.26.6", 1000, 86400), "first time");
  Check(!ShouldNotify("0.26.6", 1000, "0.26.6", 2000, 86400), "same version, too soon");
  Check(ShouldNotify("0.26.6", 1000, "0.26.6", 1000 + 86400, 86400), "same version, a day later");
  Check(ShouldNotify("0.26.6", 1000, "0.26.7", 1001, 86400), "a newer version at once");
  Check(ShouldNotify("0.26.6", 5000, "0.26.6", 1000, 86400), "the clock went back");

  // When to check.
  Check(NextCheckDelay(0, 100000, 21600, 90) == 90, "never checked: the first delay");
  Check(NextCheckDelay(100000 - 60, 100000, 21600, 90) == 21600 - 60, "checked a minute ago");
  Check(NextCheckDelay(100000 - 30000, 100000, 21600, 90) == 90, "overdue: the first delay");
  Check(NextCheckDelay(200000, 100000, 21600, 90) == 90, "a check in the future");
  Check(CheckIsDue(0, 100000, 21600), "due: never checked");
  Check(CheckIsDue(100000 - 21600, 100000, 21600), "due: the interval has passed");
  Check(!CheckIsDue(100000 - 60, 100000, 21600), "not due: one step of a long wait");
  Check(CheckIsDue(200000, 100000, 21600), "due: the clock went back");

  // Texts.
  Check(Fill(L"LiteStep %v disponible", L"0.26.6") == L"LiteStep 0.26.6 disponible", "fill");
  Check(Fill(L"%v y %v", L"1") == L"1 y 1", "fill twice");
  Check(Fill(L"sin version", L"1") == L"sin version", "nothing to fill");

  if (gFailures == 0) {
    std::cout << "ok\n";
  }
  return gFailures;
}
