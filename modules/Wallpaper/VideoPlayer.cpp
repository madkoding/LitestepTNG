//-------------------------------------------------------------------------------------------------
// /Wallpaper/VideoPlayer.cpp
// The nModules Project
//-------------------------------------------------------------------------------------------------
#include "VideoPlayer.h"
#include "VideoLogic.h"

#include <d3d11.h>
#include <d3d10.h>
#include <dxgi1_2.h>
#include <dwmapi.h>
#include <mfapi.h>
#include <mfmediaengine.h>
#include <mferror.h>

#pragma comment(lib, "mfplat.lib")
#pragma comment(lib, "mfuuid.lib")
#pragma comment(lib, "oleaut32.lib")
#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "dxgi.lib")
#pragma comment(lib, "dwmapi.lib")

namespace {
  const wchar_t kHostClass[] = L"LSVideoHost";
  const wchar_t kSurfaceClass[] = L"LSVideoSurface";
  const UINT WM_ENGINE_EVENT = WM_APP + 0x51; // wParam = MF_MEDIA_ENGINE_EVENT
  const UINT WM_SURFACE_PAINTED = WM_APP + 0x52; // the surface was invalidated: draw again

  template <class T> void SafeRelease(T *&p) {
    if (p) {
      p->Release();
      p = nullptr;
    }
  }

  LRESULT CALLBACK SurfaceProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
    switch (message) {
    case WM_NCHITTEST:
      return HTTRANSPARENT; // the desktop under it gets the clicks
    case WM_ERASEBKGND:
      return 1;
    case WM_PAINT:
      // The swap chain draws into the window, not through WM_PAINT: validate, and have the
      // render thread present the current frame again (a paused video would stay unpainted).
      ValidateRect(window, nullptr);
      PostMessageW(GetParent(window), WM_SURFACE_PAINTED, 0, 0);
      return 0;
    }
    return DefWindowProcW(window, message, wParam, lParam);
  }

  void RegisterClasses(HINSTANCE instance, WNDPROC hostProc) {
    WNDCLASSEXW host = { sizeof(host) };
    host.lpfnWndProc = hostProc;
    host.hInstance = instance;
    host.hbrBackground = (HBRUSH)GetStockObject(BLACK_BRUSH);
    host.lpszClassName = kHostClass;
    RegisterClassExW(&host); // fails harmlessly when it already exists

    WNDCLASSEXW surface = { sizeof(surface) };
    surface.lpfnWndProc = SurfaceProc;
    surface.hInstance = instance;
    surface.hbrBackground = (HBRUSH)GetStockObject(BLACK_BRUSH);
    surface.lpszClassName = kSurfaceClass;
    RegisterClassExW(&surface);
  }

  // The adapter that drives the monitor of `window`, so the frames are decoded, copied and
  // shown on one GPU (this machine has two). Null = Direct3D's default.
  IDXGIAdapter1 *AdapterFor(HWND window) {
    const HMONITOR monitor = MonitorFromWindow(window, MONITOR_DEFAULTTOPRIMARY);
    IDXGIFactory1 *factory = nullptr;
    if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory)))) {
      return nullptr;
    }
    IDXGIAdapter1 *found = nullptr;
    IDXGIAdapter1 *adapter = nullptr;
    for (UINT a = 0; !found && factory->EnumAdapters1(a, &adapter) != DXGI_ERROR_NOT_FOUND; ++a) {
      IDXGIOutput *output = nullptr;
      for (UINT o = 0; !found && adapter->EnumOutputs(o, &output) != DXGI_ERROR_NOT_FOUND; ++o) {
        DXGI_OUTPUT_DESC desc;
        if (SUCCEEDED(output->GetDesc(&desc)) && desc.Monitor == monitor) {
          found = adapter;
          found->AddRef();
        }
        output->Release();
      }
      adapter->Release();
    }
    factory->Release();
    return found;
  }
}


// The engine reports from its own threads: the events are posted to the host window, and
// after the player is gone (mTarget = null) they go nowhere.
class VideoNotify : public IMFMediaEngineNotify {
public:
  explicit VideoNotify(HWND target) : mRefs(1), mTarget(target) {}

  void Detach() { mTarget.store(nullptr); }

  STDMETHODIMP QueryInterface(REFIID iid, void **object) override {
    if (iid == __uuidof(IUnknown) || iid == __uuidof(IMFMediaEngineNotify)) {
      *object = static_cast<IMFMediaEngineNotify*>(this);
      AddRef();
      return S_OK;
    }
    *object = nullptr;
    return E_NOINTERFACE;
  }
  STDMETHODIMP_(ULONG) AddRef() override { return ULONG(++mRefs); }
  STDMETHODIMP_(ULONG) Release() override {
    const long refs = --mRefs;
    if (refs == 0) {
      delete this;
    }
    return ULONG(refs);
  }
  STDMETHODIMP EventNotify(DWORD event, DWORD_PTR, DWORD) override {
    if (HWND target = mTarget.load()) {
      PostMessageW(target, WM_ENGINE_EVENT, event, 0);
    }
    return S_OK;
  }

private:
  virtual ~VideoNotify() {}
  std::atomic<long> mRefs;
  std::atomic<HWND> mTarget;
};


VideoPlayer::VideoPlayer()
  : mInstance(nullptr)
  , mHost(nullptr)
  , mSurface(nullptr)
  , mEngine(nullptr)
  , mManager(nullptr)
  , mDevice(nullptr)
  , mSwapChain(nullptr)
  , mNotify(nullptr)
  , mState(State::Loading)
  , mStartedMF(false)
  , mStop(false)
  , mWantPaused(false)
  , mRedraw(true)
  , mWidth(0)
  , mHeight(0)
{
}


VideoPlayer *VideoPlayer::Create(HWND parent, const RECT &area, LPCWSTR file, HINSTANCE instance) {
  if (!parent || !file || !file[0]) {
    return nullptr;
  }
  if (FAILED(MFStartup(MF_VERSION, MFSTARTUP_LITE))) {
    return nullptr;
  }

  VideoPlayer *player = new VideoPlayer();
  player->mInstance = instance;
  player->mStartedMF = true;
  RegisterClasses(instance, HostProc);

  const int width = area.right - area.left, height = area.bottom - area.top;
  player->mHost = CreateWindowExW(WS_EX_NOPARENTNOTIFY, kHostClass, L"", WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN,
    area.left, area.top, width, height, parent, nullptr, instance, nullptr);
  if (player->mHost) {
    SetWindowLongPtrW(player->mHost, GWLP_USERDATA, (LONG_PTR)player);
    player->mSurface = CreateWindowExW(WS_EX_NOPARENTNOTIFY, kSurfaceClass, L"", WS_CHILD | WS_VISIBLE,
      0, 0, width, height, player->mHost, nullptr, instance, nullptr);
  }
  player->mWidth = width > 0 ? width : 1;
  player->mHeight = height > 0 ? height : 1;

  // One Direct3D device for the decoder and the swap chain, guarded for the engine's threads.
  HRESULT hr = player->mSurface ? S_OK : E_FAIL;
  if (SUCCEEDED(hr)) {
    IDXGIAdapter1 *adapter = AdapterFor(player->mHost);
    const D3D_FEATURE_LEVEL levels[] = { D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_1, D3D_FEATURE_LEVEL_10_0 };
    hr = D3D11CreateDevice(adapter, adapter ? D3D_DRIVER_TYPE_UNKNOWN : D3D_DRIVER_TYPE_HARDWARE, nullptr,
      D3D11_CREATE_DEVICE_VIDEO_SUPPORT | D3D11_CREATE_DEVICE_BGRA_SUPPORT,
      levels, ARRAYSIZE(levels), D3D11_SDK_VERSION, &player->mDevice, nullptr, nullptr);
    SafeRelease(adapter);
  }
  if (SUCCEEDED(hr)) {
    ID3D10Multithread *multithread = nullptr;
    if (SUCCEEDED(player->mDevice->QueryInterface(IID_PPV_ARGS(&multithread)))) {
      multithread->SetMultithreadProtected(TRUE);
      multithread->Release();
    }
    UINT token = 0;
    hr = MFCreateDXGIDeviceManager(&token, &player->mManager);
    if (SUCCEEDED(hr)) hr = player->mManager->ResetDevice(player->mDevice, token);
  }

  // A bit-block swap chain (see the header): never put on an overlay plane.
  if (SUCCEEDED(hr)) {
    IDXGIDevice *dxgiDevice = nullptr;
    IDXGIAdapter *dxgiAdapter = nullptr;
    IDXGIFactory2 *factory = nullptr;
    hr = player->mDevice->QueryInterface(IID_PPV_ARGS(&dxgiDevice));
    if (SUCCEEDED(hr)) hr = dxgiDevice->GetAdapter(&dxgiAdapter);
    if (SUCCEEDED(hr)) hr = dxgiAdapter->GetParent(IID_PPV_ARGS(&factory));
    if (SUCCEEDED(hr)) {
      DXGI_SWAP_CHAIN_DESC1 desc = {};
      desc.Width = UINT(player->mWidth.load());
      desc.Height = UINT(player->mHeight.load());
      desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
      desc.SampleDesc.Count = 1;
      desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
      desc.BufferCount = 1;
      desc.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;
      desc.AlphaMode = DXGI_ALPHA_MODE_IGNORE;
      hr = factory->CreateSwapChainForHwnd(player->mDevice, player->mSurface, &desc, nullptr, nullptr, &player->mSwapChain);
    }
    if (SUCCEEDED(hr)) factory->MakeWindowAssociation(player->mSurface, DXGI_MWA_NO_ALT_ENTER | DXGI_MWA_NO_WINDOW_CHANGES);
    SafeRelease(factory);
    SafeRelease(dxgiAdapter);
    SafeRelease(dxgiDevice);
  }

  IMFMediaEngineClassFactory *engineFactory = nullptr;
  IMFAttributes *attributes = nullptr;
  if (SUCCEEDED(hr)) {
    hr = CoCreateInstance(CLSID_MFMediaEngineClassFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&engineFactory));
  }
  if (SUCCEEDED(hr)) hr = MFCreateAttributes(&attributes, 3);
  if (SUCCEEDED(hr)) {
    player->mNotify = new VideoNotify(player->mHost);
    hr = attributes->SetUnknown(MF_MEDIA_ENGINE_CALLBACK, player->mNotify);
  }
  if (SUCCEEDED(hr)) hr = attributes->SetUnknown(MF_MEDIA_ENGINE_DXGI_MANAGER, player->mManager);
  if (SUCCEEDED(hr)) hr = attributes->SetUINT32(MF_MEDIA_ENGINE_VIDEO_OUTPUT_FORMAT, DXGI_FORMAT_B8G8R8A8_UNORM);
  if (SUCCEEDED(hr)) hr = engineFactory->CreateInstance(0, attributes, &player->mEngine);
  if (SUCCEEDED(hr)) {
    player->mEngine->SetLoop(TRUE);
    player->mEngine->SetMuted(TRUE);
    player->mEngine->SetAutoPlay(TRUE);
    BSTR source = SysAllocString(file);
    hr = source ? player->mEngine->SetSource(source) : E_OUTOFMEMORY;
    SysFreeString(source);
  }
  if (SUCCEEDED(hr)) hr = player->mEngine->Play();

  SafeRelease(attributes);
  SafeRelease(engineFactory);

  if (FAILED(hr)) {
    delete player;
    return nullptr;
  }
  player->mThread = std::thread(&VideoPlayer::RenderLoop, player);
  return player;
}


VideoPlayer::~VideoPlayer() {
  mStop = true;
  if (mThread.joinable()) {
    mThread.join();
  }
  if (mNotify) {
    mNotify->Detach();
  }
  if (mEngine) {
    mEngine->Shutdown();
  }
  SafeRelease(mEngine);
  if (mNotify) {
    mNotify->Release();
    mNotify = nullptr;
  }
  SafeRelease(mSwapChain);
  SafeRelease(mManager);
  SafeRelease(mDevice);
  if (mHost) {
    SetWindowLongPtrW(mHost, GWLP_USERDATA, 0);
    DestroyWindow(mHost); // the surface goes with it
  }
  if (mStartedMF) {
    MFShutdown();
  }
}


// Once per display refresh (DwmFlush): when the engine has a new frame, or the surface was
// resized, the part of the picture that covers the surface is copied into the back buffer and
// presented. Paused, it only wakes up to redraw.
void VideoPlayer::RenderLoop() {
  const HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
  int bufferWidth = mWidth, bufferHeight = mHeight;

  while (!mStop) {
    if (mWantPaused && !mRedraw) {
      Sleep(50);
      continue;
    }
    if (FAILED(DwmFlush())) {
      Sleep(16);
    }

    const int width = mWidth, height = mHeight;
    bool draw = mRedraw.exchange(false);
    if (width != bufferWidth || height != bufferHeight) {
      if (SUCCEEDED(mSwapChain->ResizeBuffers(0, UINT(width), UINT(height), DXGI_FORMAT_UNKNOWN, 0))) {
        bufferWidth = width;
        bufferHeight = height;
      }
      draw = true;
    }
    LONGLONG time = 0;
    if (mEngine->OnVideoStreamTick(&time) == S_OK) {
      draw = true;
    }
    if (!draw) {
      continue;
    }

    DWORD videoWidth = 0, videoHeight = 0;
    if (FAILED(mEngine->GetNativeVideoSize(&videoWidth, &videoHeight)) || videoWidth == 0 || videoHeight == 0) {
      continue; // nothing decoded yet
    }
    // Fill, as Windows does with a picture: the part of the picture that covers the surface.
    const VideoLogic::Rect cover = VideoLogic::Cover(bufferWidth, bufferHeight, int(videoWidth), int(videoHeight));
    const float coverWidth = float(cover.right - cover.left), coverHeight = float(cover.bottom - cover.top);
    MFVideoNormalizedRect source = { 0.0f, 0.0f, 1.0f, 1.0f };
    if (coverWidth > 0.0f && coverHeight > 0.0f) {
      source.left = float(-cover.left) / coverWidth;
      source.top = float(-cover.top) / coverHeight;
      source.right = float(-cover.left + bufferWidth) / coverWidth;
      source.bottom = float(-cover.top + bufferHeight) / coverHeight;
    }
    RECT destination = { 0, 0, bufferWidth, bufferHeight };
    const MFARGB black = { 0, 0, 0, 255 };

    ID3D11Texture2D *backBuffer = nullptr;
    if (SUCCEEDED(mSwapChain->GetBuffer(0, IID_PPV_ARGS(&backBuffer)))) {
      if (SUCCEEDED(mEngine->TransferVideoFrame(backBuffer, &source, &destination, &black))) {
        mSwapChain->Present(0, 0);
      }
      backBuffer->Release();
    }
  }

  if (SUCCEEDED(com)) {
    CoUninitialize();
  }
}


LRESULT CALLBACK VideoPlayer::HostProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
  switch (message) {
  case WM_NCHITTEST:
    return HTTRANSPARENT;

  case WM_ENGINE_EVENT:
    if (VideoPlayer *player = (VideoPlayer*)GetWindowLongPtrW(window, GWLP_USERDATA)) {
      player->OnEngineEvent(DWORD(wParam));
    }
    return 0;

  case WM_SURFACE_PAINTED:
    if (VideoPlayer *player = (VideoPlayer*)GetWindowLongPtrW(window, GWLP_USERDATA)) {
      player->mRedraw = true;
    }
    return 0;
  }
  return DefWindowProcW(window, message, wParam, lParam);
}


void VideoPlayer::OnEngineEvent(DWORD event) {
  switch (event) {
  case MF_MEDIA_ENGINE_EVENT_LOADEDMETADATA:
    mRedraw = true; // the video's size is known from here on
    break;
  case MF_MEDIA_ENGINE_EVENT_PLAYING:
    mState = State::Playing;
    if (mWantPaused && mEngine) {
      mEngine->Pause();
    }
    break;
  case MF_MEDIA_ENGINE_EVENT_PAUSE:
    mState = State::Paused;
    break;
  case MF_MEDIA_ENGINE_EVENT_ERROR:
    mState = State::Failed;
    // Out of the way: whatever is under the area (the still wallpaper) shows again.
    if (mHost) {
      ShowWindow(mHost, SW_HIDE);
    }
    break;
  }
}


void VideoPlayer::Layout() {
  if (!mHost || !mSurface) {
    return;
  }
  RECT client;
  GetClientRect(mHost, &client);
  MoveWindow(mSurface, 0, 0, client.right, client.bottom, TRUE);
  if (client.right > 0 && client.bottom > 0) {
    mWidth = client.right;
    mHeight = client.bottom;
    mRedraw = true;
  }
}


void VideoPlayer::SetArea(const RECT &area) {
  if (mHost) {
    MoveWindow(mHost, area.left, area.top, area.right - area.left, area.bottom - area.top, TRUE);
    Layout();
  }
}


void VideoPlayer::Pause(bool pause) {
  mWantPaused = pause;
  if (!mEngine || mState == State::Failed) {
    return;
  }
  if (pause) {
    mEngine->Pause();
  } else {
    mEngine->Play();
  }
}


double VideoPlayer::PositionSeconds() const {
  return mEngine ? mEngine->GetCurrentTime() : 0.0;
}
