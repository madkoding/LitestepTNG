//-------------------------------------------------------------------------------------------------
// /Update/UpdateLogic.cpp
// The nModules Project
//-------------------------------------------------------------------------------------------------
#include "UpdateLogic.h"

#include <cctype>
#include <cstdlib>
#include <memory>
#include <utility>

namespace UpdateLogic {

namespace {
  // A small, strict JSON reader: enough for GitHub's release answer. A real parser (not a
  // text search) so that "assets" or "tag_name" inside the release notes cannot be taken for
  // the real fields.
  struct Json {
    enum class Type { Null, Bool, Number, String, Array, Object } type = Type::Null;
    bool boolean = false;
    std::string text; // String; Number keeps its text
    std::vector<Json> items; // Array
    std::vector<std::pair<std::string, Json>> members; // Object

    const Json *Get(const char *key) const {
      if (type != Type::Object) return nullptr;
      for (const auto &member : members) {
        if (member.first == key) return &member.second;
      }
      return nullptr;
    }
    std::string String(const char *key) const {
      const Json *value = Get(key);
      return value && value->type == Type::String ? value->text : std::string();
    }
    bool Bool(const char *key) const {
      const Json *value = Get(key);
      return value && value->type == Type::Bool && value->boolean;
    }
  };

  class Parser {
  public:
    explicit Parser(const std::string &text) : s(text), i(0) {}

    bool Document(Json &out) {
      Space();
      if (!Value(out, 0)) return false;
      Space();
      return i == s.size();
    }

  private:
    const std::string &s;
    size_t i;

    void Space() {
      while (i < s.size() && (s[i] == ' ' || s[i] == '\t' || s[i] == '\r' || s[i] == '\n')) ++i;
    }
    bool Literal(const char *word) {
      size_t n = 0;
      while (word[n]) ++n;
      if (s.compare(i, n, word) != 0) return false;
      i += n;
      return true;
    }
    static void Utf8(unsigned code, std::string &out) {
      if (code < 0x80) {
        out += char(code);
      } else if (code < 0x800) {
        out += char(0xC0 | (code >> 6));
        out += char(0x80 | (code & 0x3F));
      } else if (code < 0x10000) {
        out += char(0xE0 | (code >> 12));
        out += char(0x80 | ((code >> 6) & 0x3F));
        out += char(0x80 | (code & 0x3F));
      } else {
        out += char(0xF0 | (code >> 18));
        out += char(0x80 | ((code >> 12) & 0x3F));
        out += char(0x80 | ((code >> 6) & 0x3F));
        out += char(0x80 | (code & 0x3F));
      }
    }
    bool Hex4(unsigned &code) {
      if (i + 4 > s.size()) return false;
      code = 0;
      for (int k = 0; k < 4; ++k) {
        const char c = s[i++];
        code <<= 4;
        if (c >= '0' && c <= '9') code |= unsigned(c - '0');
        else if (c >= 'a' && c <= 'f') code |= unsigned(c - 'a' + 10);
        else if (c >= 'A' && c <= 'F') code |= unsigned(c - 'A' + 10);
        else return false;
      }
      return true;
    }
    bool String(std::string &out) {
      if (i >= s.size() || s[i] != '"') return false;
      ++i;
      while (i < s.size()) {
        const char c = s[i++];
        if (c == '"') return true;
        if ((unsigned char)c < 0x20) return false;
        if (c != '\\') {
          out += c;
          continue;
        }
        if (i >= s.size()) return false;
        const char e = s[i++];
        switch (e) {
        case '"': out += '"'; break;
        case '\\': out += '\\'; break;
        case '/': out += '/'; break;
        case 'b': out += '\b'; break;
        case 'f': out += '\f'; break;
        case 'n': out += '\n'; break;
        case 'r': out += '\r'; break;
        case 't': out += '\t'; break;
        case 'u': {
          unsigned code;
          if (!Hex4(code)) return false;
          if (code >= 0xD800 && code < 0xDC00 && i + 6 <= s.size() && s[i] == '\\' && s[i + 1] == 'u') {
            i += 2;
            unsigned low;
            if (!Hex4(low) || low < 0xDC00 || low > 0xDFFF) return false;
            code = 0x10000 + ((code - 0xD800) << 10) + (low - 0xDC00);
          }
          Utf8(code, out);
          break;
        }
        default:
          return false;
        }
      }
      return false;
    }
    bool Number(Json &out) {
      const size_t start = i;
      if (i < s.size() && s[i] == '-') ++i;
      bool digits = false;
      while (i < s.size() && (isdigit((unsigned char)s[i]) || s[i] == '.' || s[i] == 'e' || s[i] == 'E' || s[i] == '+' || s[i] == '-')) {
        digits = digits || isdigit((unsigned char)s[i]);
        ++i;
      }
      if (!digits) return false;
      out.type = Json::Type::Number;
      out.text = s.substr(start, i - start);
      return true;
    }
    bool Value(Json &out, int depth) {
      if (depth > 64 || i >= s.size()) return false;
      const char c = s[i];
      if (c == '{') {
        out.type = Json::Type::Object;
        ++i;
        Space();
        if (i < s.size() && s[i] == '}') { ++i; return true; }
        for (;;) {
          Space();
          std::string key;
          if (!String(key)) return false;
          Space();
          if (i >= s.size() || s[i] != ':') return false;
          ++i;
          Space();
          Json value;
          if (!Value(value, depth + 1)) return false;
          out.members.emplace_back(std::move(key), std::move(value));
          Space();
          if (i < s.size() && s[i] == ',') { ++i; continue; }
          if (i < s.size() && s[i] == '}') { ++i; return true; }
          return false;
        }
      }
      if (c == '[') {
        out.type = Json::Type::Array;
        ++i;
        Space();
        if (i < s.size() && s[i] == ']') { ++i; return true; }
        for (;;) {
          Space();
          Json value;
          if (!Value(value, depth + 1)) return false;
          out.items.push_back(std::move(value));
          Space();
          if (i < s.size() && s[i] == ',') { ++i; continue; }
          if (i < s.size() && s[i] == ']') { ++i; return true; }
          return false;
        }
      }
      if (c == '"') {
        out.type = Json::Type::String;
        return String(out.text);
      }
      if (Literal("true")) { out.type = Json::Type::Bool; out.boolean = true; return true; }
      if (Literal("false")) { out.type = Json::Type::Bool; out.boolean = false; return true; }
      if (Literal("null")) { out.type = Json::Type::Null; return true; }
      return Number(out);
    }
  };

  std::string Trim(const std::string &text) {
    size_t a = 0, b = text.size();
    while (a < b && isspace((unsigned char)text[a])) ++a;
    while (b > a && isspace((unsigned char)text[b - 1])) --b;
    return text.substr(a, b - a);
  }

  std::vector<std::string> Lines(const std::string &text) {
    std::vector<std::string> lines;
    size_t start = 0;
    while (start <= text.size()) {
      size_t end = text.find('\n', start);
      if (end == std::string::npos) end = text.size();
      std::string line = text.substr(start, end - start);
      if (!line.empty() && line.back() == '\r') line.pop_back();
      lines.push_back(line);
      start = end + 1;
    }
    return lines;
  }

  bool IsDigits(const std::string &text) {
    if (text.empty()) return false;
    for (char c : text) {
      if (!isdigit((unsigned char)c)) return false;
    }
    return true;
  }

  // Semantic-versioning order of two pre-release texts ("rc.2" < "rc.10" < "rc.a").
  int ComparePre(const std::string &a, const std::string &b) {
    size_t i = 0, j = 0;
    for (;;) {
      const size_t ea = a.find('.', i), eb = b.find('.', j);
      const std::string pa = a.substr(i, ea == std::string::npos ? std::string::npos : ea - i);
      const std::string pb = b.substr(j, eb == std::string::npos ? std::string::npos : eb - j);
      const bool na = IsDigits(pa), nb = IsDigits(pb);
      int order = 0;
      if (na && nb) {
        if (pa.size() != pb.size()) order = pa.size() < pb.size() ? -1 : 1;
        else order = pa.compare(pb) < 0 ? -1 : (pa.compare(pb) > 0 ? 1 : 0);
      } else if (na != nb) {
        order = na ? -1 : 1; // numbers come before words
      } else {
        order = pa.compare(pb) < 0 ? -1 : (pa.compare(pb) > 0 ? 1 : 0);
      }
      if (order != 0) return order;
      const bool endA = ea == std::string::npos, endB = eb == std::string::npos;
      if (endA || endB) return endA == endB ? 0 : (endA ? -1 : 1);
      i = ea + 1;
      j = eb + 1;
    }
  }

  bool IsRepoPart(const std::string &part) {
    if (part.empty() || part == "." || part == "..") return false;
    for (char c : part) {
      if (!(isalnum((unsigned char)c) || c == '-' || c == '_' || c == '.')) return false;
    }
    return true;
  }
}


Version ParseVersion(const std::string &input) {
  Version version;
  std::string text = Trim(input);
  if (!text.empty() && (text[0] == 'v' || text[0] == 'V')) text.erase(0, 1);
  const size_t plus = text.find('+');
  if (plus != std::string::npos) text.erase(plus);
  const size_t dash = text.find('-');
  if (dash != std::string::npos) {
    version.pre = text.substr(dash + 1);
    text.erase(dash);
    if (version.pre.empty()) return Version();
  }
  size_t start = 0;
  for (;;) {
    const size_t dot = text.find('.', start);
    const std::string part = text.substr(start, dot == std::string::npos ? std::string::npos : dot - start);
    if (!IsDigits(part) || part.size() > 9) return Version();
    version.numbers.push_back(atoi(part.c_str()));
    if (dot == std::string::npos) break;
    start = dot + 1;
  }
  version.valid = true;
  return version;
}


int Compare(const Version &a, const Version &b) {
  const size_t count = a.numbers.size() > b.numbers.size() ? a.numbers.size() : b.numbers.size();
  for (size_t k = 0; k < count; ++k) {
    const int x = k < a.numbers.size() ? a.numbers[k] : 0;
    const int y = k < b.numbers.size() ? b.numbers[k] : 0;
    if (x != y) return x < y ? -1 : 1;
  }
  if (a.pre.empty() != b.pre.empty()) return a.pre.empty() ? 1 : -1; // the release is newer
  return a.pre.empty() ? 0 : ComparePre(a.pre, b.pre);
}


bool IsNewer(const std::string &latest, const std::string &current) {
  const Version a = ParseVersion(latest), b = ParseVersion(current);
  return a.valid && b.valid && Compare(a, b) > 0;
}


Stamp ParseStamp(const std::string &input) {
  Stamp stamp;
  std::string text = input;
  if (text.compare(0, 3, "\xEF\xBB\xBF") == 0) text.erase(0, 3);
  for (const std::string &line : Lines(text)) {
    const size_t equals = line.find('=');
    if (equals == std::string::npos) continue;
    const std::string key = Trim(line.substr(0, equals));
    const std::string value = Trim(line.substr(equals + 1));
    if (key == "version") stamp.version = value;
    else if (key == "repo") stamp.repo = value;
  }
  return stamp;
}


std::string RepoFromUrl(const std::string &input) {
  std::string text = Trim(input);
  const std::string prefixes[] = { "https://github.com/", "http://github.com/", "https://www.github.com/" };
  bool url = false;
  for (const std::string &prefix : prefixes) {
    if (text.compare(0, prefix.size(), prefix) == 0) {
      text.erase(0, prefix.size());
      url = true;
      break;
    }
  }
  if (!url && text.find("://") != std::string::npos) return std::string();
  while (!text.empty() && text.back() == '/') text.pop_back();
  if (text.size() > 4 && text.compare(text.size() - 4, 4, ".git") == 0) text.erase(text.size() - 4);
  return IsValidRepo(text) ? text : std::string();
}


bool IsValidRepo(const std::string &repo) {
  const size_t slash = repo.find('/');
  if (slash == std::string::npos || repo.find('/', slash + 1) != std::string::npos) return false;
  return IsRepoPart(repo.substr(0, slash)) && IsRepoPart(repo.substr(slash + 1));
}


Release ParseRelease(const std::string &json) {
  Release release;
  Json root;
  if (!Parser(json).Document(root) || root.type != Json::Type::Object) return release;

  release.tag = root.String("tag_name");
  release.version = release.tag;
  if (!release.version.empty() && (release.version[0] == 'v' || release.version[0] == 'V')) release.version.erase(0, 1);
  if (!ParseVersion(release.version).valid) return Release();
  release.page = root.String("html_url");
  release.draft = root.Bool("draft");
  release.prerelease = root.Bool("prerelease");

  // Only the files of this version, and only over https.
  const std::string setupName = "LiteStepTNG-" + release.version + "-x64-setup.exe";
  if (const Json *assets = root.Get("assets")) {
    if (assets->type == Json::Type::Array) {
      for (const Json &asset : assets->items) {
        const std::string name = asset.String("name");
        const std::string url = asset.String("browser_download_url");
        if (url.compare(0, 8, "https://") != 0) continue;
        if (name == setupName) {
          release.setupName = name;
          release.setupUrl = url;
        } else if (name == "SHA256SUMS.txt") {
          release.sumsUrl = url;
        }
      }
    }
  }
  release.valid = true;
  return release;
}


std::string FindSha256(const std::string &sums, const std::string &fileName) {
  for (const std::string &raw : Lines(sums)) {
    const std::string line = Trim(raw);
    if (line.size() < 66) continue;
    std::string hash = line.substr(0, 64);
    bool hex = true;
    for (char &c : hash) {
      if (!isxdigit((unsigned char)c)) { hex = false; break; }
      c = char(tolower((unsigned char)c));
    }
    if (!hex || (line[64] != ' ' && line[64] != '\t')) continue;
    size_t at = 64;
    while (at < line.size() && (line[at] == ' ' || line[at] == '\t')) ++at;
    if (at < line.size() && line[at] == '*') ++at;
    if (line.substr(at) == fileName) return hash;
  }
  return std::string();
}


bool ShouldNotify(const std::string &notifiedVersion, long long notifiedAt,
    const std::string &version, long long now, long long remindSeconds) {
  if (version != notifiedVersion) return true;
  if (now < notifiedAt) return true; // the clock went back: do not stay quiet for ever
  return now - notifiedAt >= remindSeconds;
}


long long NextCheckDelay(long long lastCheck, long long now, long long interval, long long firstDelay) {
  if (lastCheck <= 0 || lastCheck > now) return firstDelay;
  const long long next = lastCheck + interval - now;
  return next > firstDelay ? next : firstDelay;
}


bool CheckIsDue(long long lastCheck, long long now, long long interval) {
  return lastCheck <= 0 || lastCheck > now || now - lastCheck >= interval;
}


std::wstring Fill(const std::wstring &text, const std::wstring &version) {
  std::wstring out;
  for (size_t k = 0; k < text.size(); ++k) {
    if (text[k] == L'%' && k + 1 < text.size() && text[k + 1] == L'v') {
      out += version;
      ++k;
    } else {
      out += text[k];
    }
  }
  return out;
}

} // namespace UpdateLogic
