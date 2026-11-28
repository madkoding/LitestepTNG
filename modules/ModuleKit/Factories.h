/* * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * *
 *  Factories.h
 *  The nModules Project
 *
 *  Manages Direct2D/DirectWrite/WIC factories.
 *
 * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * */
#pragma once

#include "../Utilities/Common.h"

struct ID3D11Device;
struct ID2D1Device;

namespace Factories {
  HRESULT GetDWriteFactory(LPVOID *factory);
  HRESULT GetD2DFactory(LPVOID *factory);
  HRESULT GetWICFactory(LPVOID *factory);

  // The Direct3D and Direct2D devices every window of this module draws with. Not AddRef'd.
  // The Direct3D device is one for the whole process (an ID2D1HwndRenderTarget makes one for
  // each window, with its own driver threads and memory); the Direct2D device is this
  // module's, since each module has its own Direct2D factory.
  HRESULT GetDevices(ID3D11Device **d3dDevice, ID2D1Device **d2dDevice);

  // Drops those devices after a device loss; the next GetDevices makes new ones. Everything
  // made with the old ones must be released by its owner first.
  void DiscardDevices();
  void Release();
}
