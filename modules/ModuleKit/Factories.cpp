/* * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * *
 *  Factories.cpp
 *  The nModules Project
 *
 *  Manages Direct2D/DirectWrite/... factories
 *
 * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * */
#include "Factories.h"
#include "LiteStep.h"

#include "../Utilities/CommonD2D.h"

#include <d2d1_1.h>
#include <d3d11.h>
#include <dxgi1_2.h>
#include <dwrite.h>
#include <wincodec.h>

#pragma comment(lib, "d3d11.lib")


static IDWriteFactory *sDWFactory = nullptr;
static ID2D1Factory *sD2DFactory = nullptr;
static IWICImagingFactory *sWICFactory = nullptr;
static ID3D11Device *sD3DDevice = nullptr;
static const wchar_t kSharedDeviceProp[] = L"LiteStepTNG.SharedD3D11Device";
static ID2D1Device *sD2DDevice = nullptr;


/// <summary>
/// Releases all allocated factories.
/// </summary>
void Factories::Release() {
  DiscardDevices();
  SAFERELEASE(sDWFactory);
  SAFERELEASE(sD2DFactory);
  SAFERELEASE(sWICFactory);
}


/// <summary>
/// Fetches a DirectWrite factory.
/// </summary>
HRESULT Factories::GetDWriteFactory(LPVOID *factory) {
  if (sDWFactory == nullptr) {
    HRESULT hr;
    RETURNONFAIL(hr, DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
      reinterpret_cast<IUnknown**>(&sDWFactory)));
  }
  *factory = sDWFactory;
  return S_OK;
}


/// <summary>
/// Fetches a Direct2D factory.
/// </summary>
HRESULT Factories::GetD2DFactory(LPVOID *factory) {
  if (sD2DFactory == nullptr) {
    D2D1_FACTORY_OPTIONS d2dFactoryOptions;
    ZeroMemory(&d2dFactoryOptions, sizeof(D2D1_FACTORY_OPTIONS));
#if defined(_DEBUG)
    wchar_t debugToggle[2] = { 0 };
    if (GetEnvironmentVariableW(L"LS_D2D_DEBUG", debugToggle, _countof(debugToggle)) > 0 && debugToggle[0] != L'0')
    {
        d2dFactoryOptions.debugLevel = D2D1_DEBUG_LEVEL_INFORMATION;
    }
#endif

    HRESULT hr;
    // A Direct2D 1.1 factory (it is still used as an ID2D1Factory): only its render targets
    // give an ID2D1DeviceContext, which effects such as DropShadow's need.
    RETURNONFAIL(hr, D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, __uuidof(ID2D1Factory1),
      &d2dFactoryOptions, reinterpret_cast<LPVOID*>(&sD2DFactory)));
  }
  *factory = sD2DFactory;
  return S_OK;
}


/// <summary>
/// Fetches the devices shared by the windows of this module, creating them if needed.
/// </summary>
HRESULT Factories::GetDevices(ID3D11Device **d3dDevice, ID2D1Device **d2dDevice) {
  if (sD3DDevice == nullptr || sD2DDevice == nullptr) {
    DiscardDevices();

    ID2D1Factory *factory = nullptr;
    HRESULT hr;
    RETURNONFAIL(hr, GetD2DFactory(reinterpret_cast<LPVOID*>(&factory)));

    // Direct2D needs BGRA support. The graphics card first, the software rasterizer if it
    // cannot be had (a remote session, a broken driver).
    // Only the UI thread draws: no locking, and no worker threads inside the driver.
    const UINT flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT | D3D11_CREATE_DEVICE_SINGLETHREADED |
      D3D11_CREATE_DEVICE_PREVENT_INTERNAL_THREADING_OPTIMIZATIONS;
    // One Direct3D device for the whole process, not one per module: the graphics driver
    // starts about five threads for each. Every module has its own copy of this code, so
    // the device is handed around as a property of LiteStep's main window, which holds a
    // reference of its own (the device outlives the modules across a recycle). All of them
    // draw on the UI thread.
    HWND host = LiteStep::GetLitestepWnd();
    ID3D11Device *shared = host != nullptr ? static_cast<ID3D11Device*>(GetPropW(host, kSharedDeviceProp)) : nullptr;
    if (shared != nullptr && FAILED(shared->GetDeviceRemovedReason())) {
      // Lost: the next one replaces it.
      RemovePropW(host, kSharedDeviceProp);
      shared->Release();
      shared = nullptr;
    }
    if (shared != nullptr) {
      shared->AddRef();
      sD3DDevice = shared;
      hr = S_OK;
    } else {
      hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, flags, nullptr, 0,
        D3D11_SDK_VERSION, &sD3DDevice, nullptr, nullptr);
      if (FAILED(hr)) {
        hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, flags, nullptr, 0,
          D3D11_SDK_VERSION, &sD3DDevice, nullptr, nullptr);
      }
      if (FAILED(hr)) {
        return hr;
      }
      if (host != nullptr && SetPropW(host, kSharedDeviceProp, sD3DDevice)) {
        sD3DDevice->AddRef(); // the property's reference
      }
    }

    IDXGIDevice *dxgiDevice = nullptr;
    hr = sD3DDevice->QueryInterface(&dxgiDevice);
    if (SUCCEEDED(hr)) {
      hr = static_cast<ID2D1Factory1*>(factory)->CreateDevice(dxgiDevice, &sD2DDevice);
      dxgiDevice->Release();
    }
    if (FAILED(hr)) {
      DiscardDevices();
      return hr;
    }
  }
  *d3dDevice = sD3DDevice;
  *d2dDevice = sD2DDevice;
  return S_OK;
}


/// <summary>
/// Releases the shared devices.
/// </summary>
void Factories::DiscardDevices() {
  SAFERELEASE(sD2DDevice);
  SAFERELEASE(sD3DDevice);
}


/// <summary>
/// Fetches a WIC factory.
/// </summary>
HRESULT Factories::GetWICFactory(LPVOID *factory) {
  if (sWICFactory == nullptr) {
    HRESULT hr;
    RETURNONFAIL(hr, CoCreateInstance(CLSID_WICImagingFactory1, nullptr, CLSCTX_INPROC_SERVER,
      IID_IWICImagingFactory, reinterpret_cast<LPVOID*>(&sWICFactory)));
  }
  *factory = sWICFactory;
  return S_OK;
}
