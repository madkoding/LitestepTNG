//-------------------------------------------------------------------------------------------------
// /Utilities/ThreadStop.h
// The nModules Project
//
// Stopping a worker thread from the UI thread without waiting for it for ever.
//-------------------------------------------------------------------------------------------------
#pragma once

#include <thread>
#include <Windows.h>

namespace ThreadStop {
  /// <summary>
  /// Joins a thread that has been told to stop, waiting at most timeoutMs. A module unloads on
  /// the shell's UI thread, which also runs the mouse and keyboard hooks: a worker stuck in
  /// another program (a monitor that does not answer, a hung media or notification service)
  /// must not freeze it. Past the limit the thread is left to end by itself and the module that
  /// holds codeInModule is pinned, so the code the thread runs stays mapped after the unload.
  /// </summary>
  /// <returns>True if the thread ended in time.</returns>
  inline bool JoinOrAbandon(std::thread &thread, DWORD timeoutMs, const void *codeInModule) {
    if (!thread.joinable()) {
      return true;
    }
    if (WaitForSingleObject(thread.native_handle(), timeoutMs) == WAIT_OBJECT_0) {
      thread.join();
      return true;
    }
    HMODULE pinned = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_PIN | GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS,
      static_cast<LPCWSTR>(codeInModule), &pinned);
    thread.detach();
    return false;
  }
}
