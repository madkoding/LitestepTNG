//-------------------------------------------------------------------------------------------------
// /Wallpaper/VideoPlayer.h
// The nModules Project
//
// A video played in a loop, without sound, covering an area of a window: the moving part of
// a video wallpaper. Windows' Media Engine (Media Foundation) decodes it into Direct3D textures
// ("frame server" mode); a thread of this class copies each new frame into a bit-block swap
// chain of a child window. It depends on nothing of LiteStep, so
// tools\tests\manual\video-player-harness.cpp can run it on its own.
//
// Why not the engine's own window mode: there the engine presents through a swap chain that
// Windows may put on a hardware overlay plane (MPO). With NVIDIA drivers and LiteStep's
// translucent windows above the video, that flickered black on screen (2026-11-29) while every
// screen capture, which reads DWM's composed frame, showed nothing wrong. A bit-block swap chain
// is never given an overlay plane: DWM composes it like any other window.
//-------------------------------------------------------------------------------------------------
#pragma once

#include <windows.h>
#include <atomic>
#include <thread>

struct IMFMediaEngine;
struct IMFDXGIDeviceManager;
struct ID3D11Device;
struct IDXGISwapChain1;

class VideoPlayer {
public:
  enum class State { Loading, Playing, Paused, Failed };

  // Starts playing `file` over `area` (client coordinates of `parent`). Null when Media
  // Foundation, Direct3D or the engine cannot be started; a file that cannot be played is
  // reported later, through GetState() == Failed.
  static VideoPlayer *Create(HWND parent, const RECT &area, LPCWSTR file, HINSTANCE instance);
  ~VideoPlayer();

  void SetArea(const RECT &area);
  void Pause(bool pause);

  State GetState() const { return mState; }
  double PositionSeconds() const;

private:
  VideoPlayer();
  static LRESULT CALLBACK HostProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam);
  void OnEngineEvent(DWORD event);
  void Layout();
  void RenderLoop();

  HINSTANCE mInstance;
  HWND mHost;     // the area
  HWND mSurface;  // the swap chain's window: the whole area
  IMFMediaEngine *mEngine;
  IMFDXGIDeviceManager *mManager;
  ID3D11Device *mDevice;
  IDXGISwapChain1 *mSwapChain;
  class VideoNotify *mNotify;
  State mState;
  bool mStartedMF;

  // Shared with the render thread.
  std::thread mThread;
  std::atomic<bool> mStop;
  std::atomic<bool> mWantPaused;
  std::atomic<bool> mRedraw;  // draw the current frame again (resized, metadata known)
  std::atomic<int> mWidth;    // the surface's size, set by Layout()
  std::atomic<int> mHeight;
};
