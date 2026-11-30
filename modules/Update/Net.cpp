//-------------------------------------------------------------------------------------------------
// /Update/Net.cpp
// The nModules Project
//-------------------------------------------------------------------------------------------------
#include "Net.hpp"

#include <winhttp.h>
#include <bcrypt.h>

#include <vector>

#pragma comment(lib, "winhttp.lib")
#pragma comment(lib, "bcrypt.lib")

namespace {
  const wchar_t kUserAgent[] = L"LiteStepTNG-Updater";
  const int kTimeoutMs = 20000; // each of: resolve, connect, send, every read

  struct Handle {
    HINTERNET h = nullptr;
    Handle() {}
    explicit Handle(HINTERNET handle) : h(handle) {}
    ~Handle() { if (h) WinHttpCloseHandle(h); }
    Handle(const Handle &) = delete;
    Handle &operator=(const Handle &) = delete;
  };

  std::wstring LastError(LPCWSTR what) {
    wchar_t text[96];
    swprintf_s(text, L"%ls (%lu)", what, GetLastError());
    return text;
  }

  class Sha256 {
  public:
    Sha256() {
      mOk = BCryptOpenAlgorithmProvider(&mAlgorithm, BCRYPT_SHA256_ALGORITHM, nullptr, 0) >= 0 &&
        BCryptCreateHash(mAlgorithm, &mHash, nullptr, 0, nullptr, 0, 0) >= 0;
    }
    ~Sha256() {
      if (mHash) BCryptDestroyHash(mHash);
      if (mAlgorithm) BCryptCloseAlgorithmProvider(mAlgorithm, 0);
    }
    bool Add(const BYTE *data, ULONG size) {
      return mOk && BCryptHashData(mHash, const_cast<BYTE*>(data), size, 0) >= 0;
    }
    std::string Hex() {
      BYTE digest[32];
      if (!mOk || BCryptFinishHash(mHash, digest, sizeof(digest), 0) < 0) return std::string();
      static const char digits[] = "0123456789abcdef";
      std::string hex;
      for (BYTE b : digest) {
        hex += digits[b >> 4];
        hex += digits[b & 15];
      }
      return hex;
    }
  private:
    BCRYPT_ALG_HANDLE mAlgorithm = nullptr;
    BCRYPT_HASH_HANDLE mHash = nullptr;
    bool mOk = false;
  };

  // Opens a GET of an https URL and reads the status; the caller reads the body. Redirects
  // (GitHub sends downloads to its storage host) are followed, never to plain http.
  bool Open(const std::wstring &url, LPCWSTR accept, Handle &session, Handle &connection, Handle &request,
      DWORD &status, std::wstring &error) {
    URL_COMPONENTS parts = { sizeof(parts) };
    wchar_t host[256] = L"", path[2048] = L"";
    parts.lpszHostName = host;
    parts.dwHostNameLength = _countof(host);
    parts.lpszUrlPath = path;
    parts.dwUrlPathLength = _countof(path);
    wchar_t extra[2048] = L"";
    parts.lpszExtraInfo = extra;
    parts.dwExtraInfoLength = _countof(extra);
    if (!WinHttpCrackUrl(url.c_str(), 0, 0, &parts) || parts.nScheme != INTERNET_SCHEME_HTTPS) {
      error = L"not an https address";
      return false;
    }

    session.h = WinHttpOpen(kUserAgent, WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!session.h) {
      // Before Windows 8.1 there is no automatic proxy type.
      session.h = WinHttpOpen(kUserAgent, WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    }
    if (!session.h) {
      error = LastError(L"WinHttpOpen");
      return false;
    }
    WinHttpSetTimeouts(session.h, kTimeoutMs, kTimeoutMs, kTimeoutMs, kTimeoutMs);
    DWORD protocols = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2;
#ifdef WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_3
    protocols |= WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_3;
#endif
    if (!WinHttpSetOption(session.h, WINHTTP_OPTION_SECURE_PROTOCOLS, &protocols, sizeof(protocols))) {
      protocols = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2;
      WinHttpSetOption(session.h, WINHTTP_OPTION_SECURE_PROTOCOLS, &protocols, sizeof(protocols));
    }
    DWORD redirects = WINHTTP_OPTION_REDIRECT_POLICY_DISALLOW_HTTPS_TO_HTTP;
    WinHttpSetOption(session.h, WINHTTP_OPTION_REDIRECT_POLICY, &redirects, sizeof(redirects));

    connection.h = WinHttpConnect(session.h, host, parts.nPort, 0);
    if (!connection.h) {
      error = LastError(L"WinHttpConnect");
      return false;
    }
    const std::wstring object = std::wstring(path) + extra;
    request.h = WinHttpOpenRequest(connection.h, L"GET", object.c_str(), nullptr, WINHTTP_NO_REFERER,
      WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE);
    if (!request.h) {
      error = LastError(L"WinHttpOpenRequest");
      return false;
    }
    std::wstring headers;
    if (accept && *accept) {
      headers = std::wstring(L"Accept: ") + accept + L"\r\n";
    }
    if (!WinHttpSendRequest(request.h, headers.empty() ? WINHTTP_NO_ADDITIONAL_HEADERS : headers.c_str(),
          headers.empty() ? 0 : DWORD(-1), WINHTTP_NO_REQUEST_DATA, 0, 0, 0) ||
        !WinHttpReceiveResponse(request.h, nullptr)) {
      error = LastError(L"no answer");
      return false;
    }
    DWORD size = sizeof(status);
    status = 0;
    WinHttpQueryHeaders(request.h, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
      WINHTTP_HEADER_NAME_BY_INDEX, &status, &size, WINHTTP_NO_HEADER_INDEX);
    if (status != 200) {
      wchar_t text[48];
      swprintf_s(text, L"HTTP %lu", status);
      error = text;
      return false;
    }
    return true;
  }

  // Reads the body in pieces; `sink` takes each one and returns false to stop.
  template <class Sink>
  bool ReadBody(HINTERNET request, size_t maxBytes, std::wstring &error, const std::atomic<bool> &cancel, Sink sink) {
    std::vector<BYTE> buffer(64 * 1024);
    size_t total = 0;
    for (;;) {
      if (cancel) {
        error = L"cancelled";
        return false;
      }
      DWORD read = 0;
      if (!WinHttpReadData(request, buffer.data(), DWORD(buffer.size()), &read)) {
        error = LastError(L"download interrupted");
        return false;
      }
      if (read == 0) {
        return true;
      }
      total += read;
      if (total > maxBytes) {
        error = L"the file is larger than expected";
        return false;
      }
      if (!sink(buffer.data(), read)) {
        error = LastError(L"could not write the file");
        return false;
      }
    }
  }
}


bool Net::Get(const std::wstring &url, LPCWSTR accept, size_t maxBytes, std::string &body,
    DWORD &status, std::wstring &error, const std::atomic<bool> &cancel) {
  Handle session, connection, request;
  body.clear();
  if (!Open(url, accept, session, connection, request, status, error)) {
    return false;
  }
  return ReadBody(request.h, maxBytes, error, cancel, [&body] (const BYTE *data, DWORD size) {
    body.append(reinterpret_cast<const char*>(data), size);
    return true;
  });
}


bool Net::Download(const std::wstring &url, const std::wstring &path, size_t maxBytes,
    std::string &sha256, std::wstring &error, const std::atomic<bool> &cancel) {
  Handle session, connection, request;
  DWORD status = 0;
  sha256.clear();
  if (!Open(url, nullptr, session, connection, request, status, error)) {
    return false;
  }
  HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (file == INVALID_HANDLE_VALUE) {
    error = LastError(L"could not create the file");
    return false;
  }
  Sha256 hash;
  const bool ok = ReadBody(request.h, maxBytes, error, cancel, [file, &hash] (const BYTE *data, DWORD size) {
    DWORD written = 0;
    return WriteFile(file, data, size, &written, nullptr) && written == size && hash.Add(data, size);
  });
  CloseHandle(file);
  if (ok) {
    sha256 = hash.Hex();
  }
  if (!ok || sha256.empty()) {
    if (ok) error = L"could not hash the file";
    DeleteFileW(path.c_str());
    return false;
  }
  return true;
}


std::wstring Net::Widen(const std::string &utf8) {
  if (utf8.empty()) return std::wstring();
  const int size = MultiByteToWideChar(CP_UTF8, 0, utf8.data(), int(utf8.size()), nullptr, 0);
  std::wstring out(size_t(size > 0 ? size : 0), L'\0');
  if (size > 0) MultiByteToWideChar(CP_UTF8, 0, utf8.data(), int(utf8.size()), &out[0], size);
  return out;
}


std::string Net::Narrow(const std::wstring &text) {
  if (text.empty()) return std::string();
  const int size = WideCharToMultiByte(CP_UTF8, 0, text.data(), int(text.size()), nullptr, 0, nullptr, nullptr);
  std::string out(size_t(size > 0 ? size : 0), '\0');
  if (size > 0) WideCharToMultiByte(CP_UTF8, 0, text.data(), int(text.size()), &out[0], size, nullptr, nullptr);
  return out;
}
