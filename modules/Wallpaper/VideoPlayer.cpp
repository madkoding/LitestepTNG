//-------------------------------------------------------------------------------------------------
// /Wallpaper/VideoPlayer.cpp
// The nModules Project
//-------------------------------------------------------------------------------------------------
#include "VideoPlayer.h"
#include "VideoLogic.h"

#include <mfapi.h>
#include <mfmediaengine.h>
#include <mferror.h>
#include <atomic>

#pragma comment(lib, "mfplat.lib")
#pragma comment(lib, "mfuuid.lib")
#pragma comment(lib, "oleaut32.lib")

namespace {
  const wchar_t kHostClass[] = L"LSVideoHost";
  const wchar_t kSurfaceClass[] = L"LSVideoSurface";
  const UINT WM_ENGINE_EVENT = WM_APP + 0x51; // wParam = MF_MEDIA_ENGINE_EVENT

  LRESULT CALLBACK SurfaceProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
    switch (message) {
    case WM_NCHITTEST:
      return HTTRANSPARENT; // the desktop under it gets the clicks
    case WM_ERASEBKGND:
      return 1;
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
  , mNotify(nullptr)
  , mState(State::Loading)
  , mWantPaused(false)
  , mStartedMF(false)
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

  player->mHost = CreateWindowExW(WS_EX_NOPARENTNOTIFY, kHostClass, L"", WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN,
    area.left, area.top, area.right - area.left, area.bottom - area.top, parent, nullptr, instance, nullptr);
  if (player->mHost) {
    SetWindowLongPtrW(player->mHost, GWLP_USERDATA, (LONG_PTR)player);
    player->mSurface = CreateWindowExW(WS_EX_NOPARENTNOTIFY, kSurfaceClass, L"", WS_CHILD | WS_VISIBLE,
      0, 0, area.right - area.left, area.bottom - area.top, player->mHost, nullptr, instance, nullptr);
  }

  IMFMediaEngineClassFactory *factory = nullptr;
  IMFAttributes *attributes = nullptr;
  HRESULT hr = player->mSurface ? S_OK : E_FAIL;
  if (SUCCEEDED(hr)) {
    hr = CoCreateInstance(CLSID_MFMediaEngineClassFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory));
  }
  if (SUCCEEDED(hr)) hr = MFCreateAttributes(&attributes, 3);
  if (SUCCEEDED(hr)) {
    player->mNotify = new VideoNotify(player->mHost);
    hr = attributes->SetUnknown(MF_MEDIA_ENGINE_CALLBACK, player->mNotify);
  }
  if (SUCCEEDED(hr)) hr = attributes->SetUINT64(MF_MEDIA_ENGINE_PLAYBACK_HWND, (UINT64)(ULONG_PTR)player->mSurface);
  if (SUCCEEDED(hr)) hr = factory->CreateInstance(0, attributes, &player->mEngine);
  if (SUCCEEDED(hr)) {
    player->mEngine->SetLoop(TRUE);
    player->mEngine->SetMuted(TRUE);
    player->mEngine->SetAutoPlay(TRUE);
    BSTR source = SysAllocString(file);
    hr = source ? player->mEngine->SetSource(source) : E_OUTOFMEMORY;
    SysFreeString(source);
  }
  if (SUCCEEDED(hr)) hr = player->mEngine->Play();

  if (attributes) attributes->Release();
  if (factory) factory->Release();

  if (FAILED(hr)) {
    delete player;
    return nullptr;
  }
  return player;
}


VideoPlayer::~VideoPlayer() {
  if (mNotify) {
    mNotify->Detach();
  }
  if (mEngine) {
    mEngine->Shutdown();
    mEngine->Release();
  }
  if (mNotify) {
    mNotify->Release();
  }
  if (mHost) {
    SetWindowLongPtrW(mHost, GWLP_USERDATA, 0);
    DestroyWindow(mHost); // the surface goes with it
  }
  if (mStartedMF) {
    MFShutdown();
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
  }
  return DefWindowProcW(window, message, wParam, lParam);
}


void VideoPlayer::OnEngineEvent(DWORD event) {
  switch (event) {
  case MF_MEDIA_ENGINE_EVENT_LOADEDMETADATA:
    Layout(); // the video's size is known from here on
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
  DWORD videoWidth = 0, videoHeight = 0;
  if (mEngine) {
    mEngine->GetNativeVideoSize(&videoWidth, &videoHeight);
  }
  MoveWindow(mSurface, 0, 0, client.right, client.bottom, TRUE);
  if (!mEngine || client.right <= 0 || client.bottom <= 0) {
    return;
  }

  // The engine does not follow its window: it keeps drawing where the window was when it
  // was created, with the whole picture letterboxed (moving a larger window under the area
  // only shifted that). It is told what to draw and where: the part of the picture that
  // covers the area, over the whole surface.
  const VideoLogic::Rect cover = VideoLogic::Cover(client.right, client.bottom, int(videoWidth), int(videoHeight));
  const float coverWidth = float(cover.right - cover.left), coverHeight = float(cover.bottom - cover.top);
  MFVideoNormalizedRect source = { 0.0f, 0.0f, 1.0f, 1.0f };
  if (coverWidth > 0.0f && coverHeight > 0.0f) {
    source.left = float(-cover.left) / coverWidth;
    source.top = float(-cover.top) / coverHeight;
    source.right = float(-cover.left + client.right) / coverWidth;
    source.bottom = float(-cover.top + client.bottom) / coverHeight;
  }
  RECT destination = { 0, 0, client.right, client.bottom };
  IMFMediaEngineEx *extended = nullptr;
  if (SUCCEEDED(mEngine->QueryInterface(IID_PPV_ARGS(&extended)))) {
    extended->UpdateVideoStream(&source, &destination, nullptr);
    extended->Release();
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
