//-------------------------------------------------------------------------------------------------
// /Wallpaper/VideoPlayer.h
// The nModules Project
//
// A video played in a loop, without sound, covering an area of a window: the moving part of
// a video wallpaper. Windows' Media Engine (Media Foundation) decodes and draws it into a
// child window; this class only owns the windows and the engine. It depends on nothing of
// LiteStep, so tools\tests\manual\video-player-harness.cpp can run it on its own.
//-------------------------------------------------------------------------------------------------
#pragma once

#include <windows.h>

struct IMFMediaEngine;

class VideoPlayer {
public:
  enum class State { Loading, Playing, Paused, Failed };

  // Starts playing `file` over `area` (client coordinates of `parent`). Null when Media
  // Foundation or the engine cannot be started; a file that cannot be played is reported
  // later, through GetState() == Failed.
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

  HINSTANCE mInstance;
  HWND mHost;     // the area
  HWND mSurface;  // what the engine draws into: the whole area
  IMFMediaEngine *mEngine;
  class VideoNotify *mNotify;
  State mState;
  bool mWantPaused;
  bool mStartedMF;
};
