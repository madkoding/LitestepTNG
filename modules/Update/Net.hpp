//-------------------------------------------------------------------------------------------------
// /Update/Net.hpp
// The nModules Project
//
// What nUpdate needs from the network and from Windows' cryptography: an https GET into
// memory, an https download into a file with its SHA-256, both bounded in size and time.
// Runs on nUpdate's worker thread; nothing here touches LiteStep.
//-------------------------------------------------------------------------------------------------
#pragma once

#include <Windows.h>

#include <atomic>
#include <string>

namespace Net {
  // GET `url` (https only) into `body`, at most `maxBytes`. False with `error` set otherwise;
  // `status` is the HTTP status when an answer came.
  bool Get(const std::wstring &url, LPCWSTR accept, size_t maxBytes, std::string &body,
    DWORD &status, std::wstring &error, const std::atomic<bool> &cancel);

  // Downloads `url` (https only) into `path` (replaced), at most `maxBytes`, and gives the
  // SHA-256 of what was written, lower case hex. The file is deleted when it fails.
  bool Download(const std::wstring &url, const std::wstring &path, size_t maxBytes,
    std::string &sha256, std::wstring &error, const std::atomic<bool> &cancel);

  std::wstring Widen(const std::string &utf8);
  std::string Narrow(const std::wstring &text);
}
