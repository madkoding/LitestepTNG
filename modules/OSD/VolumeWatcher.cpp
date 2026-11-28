//-------------------------------------------------------------------------------------------------
// /OSD/VolumeWatcher.cpp
// The nModules Project
//
// The callbacks arrive on the audio service's threads: they only post messages. Attaching
// to a device happens on the UI thread (Start, Reattach).
//-------------------------------------------------------------------------------------------------
#include "VolumeWatcher.hpp"
#include "Messages.h"

#include <mmdeviceapi.h>
#include <endpointvolume.h>

#include <atomic>
#include <cmath>

namespace {
  // Read by the audio threads; cleared by Stop before the callbacks are released.
  std::atomic<HWND> sNotify{ nullptr };
  IMMDeviceEnumerator *sEnumerator = nullptr;
  IAudioEndpointVolume *sVolume = nullptr;


  // Receives the volume and mute of the device being watched.
  class VolumeCallback : public IAudioEndpointVolumeCallback {
  public:
    ULONG STDMETHODCALLTYPE AddRef() override { return InterlockedIncrement(&mRefs); }
    ULONG STDMETHODCALLTYPE Release() override {
      ULONG refs = InterlockedDecrement(&mRefs);
      if (refs == 0) delete this;
      return refs;
    }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void **object) override {
      if (riid == __uuidof(IUnknown) || riid == __uuidof(IAudioEndpointVolumeCallback)) {
        *object = static_cast<IAudioEndpointVolumeCallback*>(this);
        AddRef();
        return S_OK;
      }
      *object = nullptr;
      return E_NOINTERFACE;
    }
    HRESULT STDMETHODCALLTYPE OnNotify(PAUDIO_VOLUME_NOTIFICATION_DATA data) override {
      HWND notify = sNotify.load();
      if (data != nullptr && notify != nullptr) {
        int percent = int(floorf(data->fMasterVolume * 100.0f + 0.5f));
        PostMessageW(notify, WM_OSD_VOLUME, WPARAM(percent), data->bMuted ? 1 : 0);
      }
      return S_OK;
    }

  private:
    volatile LONG mRefs = 1;
  };


  // Tells the UI thread when the default playback device changes.
  class DeviceCallback : public IMMNotificationClient {
  public:
    ULONG STDMETHODCALLTYPE AddRef() override { return InterlockedIncrement(&mRefs); }
    ULONG STDMETHODCALLTYPE Release() override {
      ULONG refs = InterlockedDecrement(&mRefs);
      if (refs == 0) delete this;
      return refs;
    }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void **object) override {
      if (riid == __uuidof(IUnknown) || riid == __uuidof(IMMNotificationClient)) {
        *object = static_cast<IMMNotificationClient*>(this);
        AddRef();
        return S_OK;
      }
      *object = nullptr;
      return E_NOINTERFACE;
    }
    HRESULT STDMETHODCALLTYPE OnDefaultDeviceChanged(EDataFlow flow, ERole role, LPCWSTR) override {
      HWND notify = sNotify.load();
      if (flow == eRender && role == eMultimedia && notify != nullptr) {
        PostMessageW(notify, WM_OSD_AUDIODEVICE, 0, 0);
      }
      return S_OK;
    }
    HRESULT STDMETHODCALLTYPE OnDeviceAdded(LPCWSTR) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE OnDeviceRemoved(LPCWSTR) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE OnDeviceStateChanged(LPCWSTR, DWORD) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE OnPropertyValueChanged(LPCWSTR, const PROPERTYKEY) override { return S_OK; }

  private:
    volatile LONG mRefs = 1;
  };


  VolumeCallback *sVolumeCallback = nullptr;
  DeviceCallback *sDeviceCallback = nullptr;


  void Detach() {
    if (sVolume != nullptr) {
      sVolume->UnregisterControlChangeNotify(sVolumeCallback);
      sVolume->Release();
      sVolume = nullptr;
    }
  }


  // Watches the current default playback device, if there is one.
  void Attach() {
    Detach();
    IMMDevice *device = nullptr;
    if (SUCCEEDED(sEnumerator->GetDefaultAudioEndpoint(eRender, eMultimedia, &device))) {
      if (SUCCEEDED(device->Activate(__uuidof(IAudioEndpointVolume), CLSCTX_ALL, nullptr,
          (void**)&sVolume))) {
        if (FAILED(sVolume->RegisterControlChangeNotify(sVolumeCallback))) {
          sVolume->Release();
          sVolume = nullptr;
        }
      }
      device->Release();
    }
  }
}


bool VolumeWatcher::Start(HWND notify) {
  Stop();
  if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
      __uuidof(IMMDeviceEnumerator), (void**)&sEnumerator))) {
    sEnumerator = nullptr;
    return false;
  }
  sNotify = notify;
  sVolumeCallback = new VolumeCallback();
  sDeviceCallback = new DeviceCallback();
  sEnumerator->RegisterEndpointNotificationCallback(sDeviceCallback);
  Attach();
  return true;
}


void VolumeWatcher::Reattach() {
  if (sEnumerator != nullptr) {
    Attach();
  }
}


void VolumeWatcher::Stop() {
  if (sEnumerator == nullptr) {
    return;
  }
  // No more posts to a window that may be about to go.
  sNotify = nullptr;
  Detach();
  sEnumerator->UnregisterEndpointNotificationCallback(sDeviceCallback);
  sEnumerator->Release();
  sEnumerator = nullptr;
  sVolumeCallback->Release();
  sVolumeCallback = nullptr;
  sDeviceCallback->Release();
  sDeviceCallback = nullptr;
}
