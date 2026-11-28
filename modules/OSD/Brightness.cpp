//-------------------------------------------------------------------------------------------------
// /OSD/Brightness.cpp
// The nModules Project
//
// DDC/CI calls take 50-100 ms each, more on a slow monitor: never on litestep's UI thread.
//-------------------------------------------------------------------------------------------------
#include "Brightness.hpp"
#include "Messages.h"

#include <physicalmonitorenumerationapi.h>
#include <highlevelmonitorconfigurationapi.h>
#include <wbemidl.h>
#include <comdef.h>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <map>
#include <mutex>
#include <set>
#include "../Utilities/ThreadStop.h"
#include <thread>
#include <vector>

#pragma comment(lib, "dxva2.lib")
#pragma comment(lib, "wbemuuid.lib")

using OsdLogic::BrightnessArgs;

namespace {
  struct Pending {
    BrightnessArgs args;
    bool show;
  };

  std::mutex sMutex;
  std::condition_variable sWake;
  std::map<HMONITOR, Pending> sQueue;   // guarded by sMutex
  bool sRun = false;                    // guarded by sMutex
  std::thread sWorker;
  std::atomic<HWND> sNotify{ nullptr };
  std::set<HMONITOR> sReported;         // worker thread only: monitors logged as unsupported



  // The WMI brightness event subscription, owned by the worker (defined below).
  bool SubscribeEvents(IWbemServices **services, IEnumWbemClassObject **events);
  void DrainEvents(IEnumWbemClassObject *events);


  void Post(HMONITOR monitor, int percent, bool fromSystem = false) {
    HWND notify = sNotify.load();
    if (notify != nullptr) {
      WPARAM wParam = WPARAM(percent < 0 ? OSD_BRIGHTNESS_UNKNOWN : percent);
      if (fromSystem) {
        wParam |= OSD_BRIGHTNESS_FROM_SYSTEM;
      }
      PostMessageW(notify, WM_OSD_BRIGHTNESS, wParam, LPARAM(monitor));
    }
  }


  /// <summary>
  /// DDC/CI: applies args to every physical monitor behind this display. The new percent of
  /// the first one, or -1 when none answers.
  /// </summary>
  int ApplyDdc(HMONITOR monitor, const BrightnessArgs &args) {
    DWORD count = 0;
    if (!GetNumberOfPhysicalMonitorsFromHMONITOR(monitor, &count) || count == 0) {
      return -1;
    }
    std::vector<PHYSICAL_MONITOR> physical(count);
    if (!GetPhysicalMonitorsFromHMONITOR(monitor, count, physical.data())) {
      return -1;
    }
    int result = -1;
    for (PHYSICAL_MONITOR &one : physical) {
      DWORD min = 0, current = 0, max = 0;
      if (!GetMonitorBrightness(one.hPhysicalMonitor, &min, &current, &max)) {
        continue;
      }
      int percent = OsdLogic::ApplyBrightness(OsdLogic::DeviceToPercent(current, min, max), args);
      if (SetMonitorBrightness(one.hPhysicalMonitor, OsdLogic::PercentToDevice(percent, min, max))
          && result < 0) {
        result = percent;
      }
    }
    DestroyPhysicalMonitors(count, physical.data());
    return result;
  }


  /// <summary>
  /// WMI (built-in panels): reads WmiMonitorBrightness and calls WmiSetBrightness on the
  /// first active instance. -1 when the machine has none. Worker thread (COM initialised).
  /// </summary>
  int ApplyWmi(const BrightnessArgs &args) {
    IWbemLocator *locator = nullptr;
    IWbemServices *services = nullptr;
    int result = -1;
    if (FAILED(CoCreateInstance(CLSID_WbemLocator, nullptr, CLSCTX_INPROC_SERVER, IID_IWbemLocator,
        (void**)&locator))) {
      return -1;
    }
    if (SUCCEEDED(locator->ConnectServer(_bstr_t(L"ROOT\\WMI"), nullptr, nullptr, nullptr, 0,
        nullptr, nullptr, &services))) {
      CoSetProxyBlanket(services, RPC_C_AUTHN_WINNT, RPC_C_AUTHZ_NONE, nullptr,
        RPC_C_AUTHN_LEVEL_CALL, RPC_C_IMP_LEVEL_IMPERSONATE, nullptr, EOAC_NONE);

      int current = -1;
      IEnumWbemClassObject *items = nullptr;
      if (SUCCEEDED(services->CreateInstanceEnum(_bstr_t(L"WmiMonitorBrightness"), 0, nullptr,
          &items))) {
        IWbemClassObject *item = nullptr;
        ULONG got = 0;
        if (items->Next(2000, 1, &item, &got) == S_OK && got == 1) {
          _variant_t value;
          if (SUCCEEDED(item->Get(L"CurrentBrightness", 0, &value, nullptr, nullptr))) {
            current = int(long(value));
          }
          item->Release();
        }
        items->Release();
      }

      if (current >= 0) {
        int percent = OsdLogic::ApplyBrightness(current, args);
        IEnumWbemClassObject *methods = nullptr;
        if (SUCCEEDED(services->CreateInstanceEnum(_bstr_t(L"WmiMonitorBrightnessMethods"), 0,
            nullptr, &methods))) {
          IWbemClassObject *instance = nullptr;
          ULONG got = 0;
          if (methods->Next(2000, 1, &instance, &got) == S_OK && got == 1) {
            _variant_t path;
            IWbemClassObject *cls = nullptr, *inDef = nullptr, *in = nullptr;
            if (SUCCEEDED(instance->Get(L"__PATH", 0, &path, nullptr, nullptr)) &&
                SUCCEEDED(services->GetObject(_bstr_t(L"WmiMonitorBrightnessMethods"), 0, nullptr,
                  &cls, nullptr)) &&
                SUCCEEDED(cls->GetMethod(L"WmiSetBrightness", 0, &inDef, nullptr)) &&
                SUCCEEDED(inDef->SpawnInstance(0, &in))) {
              _variant_t timeout = long(0);
              _variant_t level = long(percent);
              level.ChangeType(VT_UI1);
              in->Put(L"Timeout", 0, &timeout, 0);
              in->Put(L"Brightness", 0, &level, 0);
              if (SUCCEEDED(services->ExecMethod(path.bstrVal, _bstr_t(L"WmiSetBrightness"), 0,
                  nullptr, in, nullptr, nullptr))) {
                result = percent;
              }
            }
            if (in) in->Release();
            if (inDef) inDef->Release();
            if (cls) cls->Release();
            instance->Release();
          }
          methods->Release();
        }
      }
      services->Release();
    }
    locator->Release();
    return result;
  }


  /// <summary>
  /// True when the display is a built-in panel (a laptop's). WMI brightness only knows
  /// those, so an external monitor without DDC/CI must not fall back to it: that would
  /// change the laptop's panel instead.
  /// </summary>
  bool IsBuiltIn(HMONITOR monitor) {
    MONITORINFOEXW info = {};
    info.cbSize = sizeof(info);
    if (!GetMonitorInfoW(monitor, &info)) {
      return false;
    }
    UINT32 pathCount = 0, modeCount = 0;
    if (GetDisplayConfigBufferSizes(QDC_ONLY_ACTIVE_PATHS, &pathCount, &modeCount) != ERROR_SUCCESS) {
      return false;
    }
    std::vector<DISPLAYCONFIG_PATH_INFO> paths(pathCount);
    std::vector<DISPLAYCONFIG_MODE_INFO> modes(modeCount);
    if (QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS, &pathCount, paths.data(), &modeCount,
        modes.data(), nullptr) != ERROR_SUCCESS) {
      return false;
    }
    for (UINT32 i = 0; i < pathCount; ++i) {
      DISPLAYCONFIG_SOURCE_DEVICE_NAME source = {};
      source.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME;
      source.header.size = sizeof(source);
      source.header.adapterId = paths[i].sourceInfo.adapterId;
      source.header.id = paths[i].sourceInfo.id;
      if (DisplayConfigGetDeviceInfo(&source.header) == ERROR_SUCCESS &&
          _wcsicmp(source.viewGdiDeviceName, info.szDevice) == 0) {
        DISPLAYCONFIG_VIDEO_OUTPUT_TECHNOLOGY tech = paths[i].targetInfo.outputTechnology;
        if (tech == DISPLAYCONFIG_OUTPUT_TECHNOLOGY_INTERNAL ||
            tech == DISPLAYCONFIG_OUTPUT_TECHNOLOGY_DISPLAYPORT_EMBEDDED ||
            tech == DISPLAYCONFIG_OUTPUT_TECHNOLOGY_UDI_EMBEDDED) {
          return true;
        }
      }
    }
    return false;
  }


  void Apply(HMONITOR monitor, const Pending &pending) {
    int percent = ApplyDdc(monitor, pending.args);
    if (percent < 0 && IsBuiltIn(monitor)) {
      percent = ApplyWmi(pending.args);
    }
    if (percent < 0 && sReported.insert(monitor).second) {
      OutputDebugStringW(L"OSD: this monitor answers neither DDC/CI nor WMI brightness\n");
    }
    if (pending.show) {
      Post(monitor, percent);
    }
  }


  void WorkerLoop() {
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    IWbemServices *eventServices = nullptr;
    IEnumWbemClassObject *events = nullptr;
    SubscribeEvents(&eventServices, &events);

    std::unique_lock<std::mutex> lock(sMutex);
    for (;;) {
      auto ready = [] { return !sRun || !sQueue.empty(); };
      if (events != nullptr) {
        sWake.wait_for(lock, std::chrono::milliseconds(250), ready);
      } else {
        sWake.wait(lock, ready);
      }
      if (!sRun) {
        break;
      }
      if (events != nullptr) {
        lock.unlock();
        DrainEvents(events);
        lock.lock();
      }
      if (sQueue.empty()) {
        continue;
      }
      // One monitor at a time; requests that arrive meanwhile merge into the queue.
      auto first = sQueue.begin();
      HMONITOR monitor = first->first;
      Pending pending = first->second;
      sQueue.erase(first);
      lock.unlock();
      Apply(monitor, pending);
      lock.lock();
    }
    sQueue.clear();
    lock.unlock();
    if (events != nullptr) events->Release();
    if (eventServices != nullptr) eventServices->Release();
    CoUninitialize();
  }


  /// <summary>
  /// Subscribes to WmiMonitorBrightnessEvent (a laptop panel changed by its own keys),
  /// semisynchronously: the worker polls it, so nothing outlives the worker. An asynchronous
  /// sink could be called back by WMI after the module is unloaded. Most desktops have no
  /// such class: then it returns false, quietly.
  /// </summary>
  bool SubscribeEvents(IWbemServices **services, IEnumWbemClassObject **events) {
    *services = nullptr;
    *events = nullptr;
    IWbemLocator *locator = nullptr;
    if (FAILED(CoCreateInstance(CLSID_WbemLocator, nullptr, CLSCTX_INPROC_SERVER, IID_IWbemLocator,
        (void**)&locator))) {
      return false;
    }
    if (SUCCEEDED(locator->ConnectServer(_bstr_t(L"ROOT\\WMI"), nullptr, nullptr, nullptr, 0,
        nullptr, nullptr, services))) {
      CoSetProxyBlanket(*services, RPC_C_AUTHN_WINNT, RPC_C_AUTHZ_NONE, nullptr,
        RPC_C_AUTHN_LEVEL_CALL, RPC_C_IMP_LEVEL_IMPERSONATE, nullptr, EOAC_NONE);
      if (FAILED((*services)->ExecNotificationQuery(_bstr_t(L"WQL"),
          _bstr_t(L"SELECT * FROM WmiMonitorBrightnessEvent"),
          WBEM_FLAG_RETURN_IMMEDIATELY | WBEM_FLAG_FORWARD_ONLY, nullptr, events))) {
        *events = nullptr;
        (*services)->Release();
        *services = nullptr;
      }
    }
    locator->Release();
    return *events != nullptr;
  }


  /// <summary>
  /// Posts every brightness event waiting in the subscription, without blocking.
  /// </summary>
  void DrainEvents(IEnumWbemClassObject *events) {
    for (;;) {
      IWbemClassObject *event = nullptr;
      ULONG got = 0;
      if (events->Next(WBEM_NO_WAIT, 1, &event, &got) != WBEM_S_NO_ERROR || got != 1) {
        return;
      }
      _variant_t value;
      if (SUCCEEDED(event->Get(L"Brightness", 0, &value, nullptr, nullptr))) {
        // A built-in panel: the primary monitor on a laptop.
        POINT origin = { 0, 0 };
        Post(MonitorFromPoint(origin, MONITOR_DEFAULTTOPRIMARY), int(long(value)), true);
      }
      event->Release();
    }
  }
}


void Brightness::Start(HWND notify) {
  Stop();
  sNotify = notify;
  {
    std::lock_guard<std::mutex> lock(sMutex);
    sRun = true;
  }
  sWorker = std::thread(WorkerLoop);
}


void Brightness::Stop() {
  sNotify = nullptr;
  {
    std::lock_guard<std::mutex> lock(sMutex);
    sRun = false;
  }
  sWake.notify_all();
  // DDC/CI and WMI calls can take seconds while the monitors are being re-enumerated,
  // which is when a display change makes LiteStep recycle.
  ThreadStop::JoinOrAbandon(sWorker, 1500, &sRun);
}


void Brightness::Request(HMONITOR monitor, const BrightnessArgs &args, bool showOsd) {
  {
    std::lock_guard<std::mutex> lock(sMutex);
    if (!sRun) {
      return;
    }
    auto queued = sQueue.find(monitor);
    if (queued == sQueue.end()) {
      sQueue[monitor] = Pending{ args, showOsd };
    } else {
      queued->second.args = OsdLogic::Merge(queued->second.args, args);
      queued->second.show = queued->second.show || showOsd;
    }
  }
  sWake.notify_one();
}
