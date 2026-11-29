// Runs modules\Wallpaper\VideoPlayer on its own, outside LiteStep: a small window that
// does not take the keyboard, a video covering it, the player's state printed once a second.
//
//   video-player-harness <video file> [seconds, default 6] [x y width height]
//
// Built and run by tools\tests\manual\video-player.ps1. Exit code 0 when the video reached
// "playing" and its position moved forward; 1 otherwise.
#include "VideoPlayer.h"

#include <cstdio>
#include <cstdlib>

static LRESULT CALLBACK Proc(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
  return DefWindowProcW(window, message, wParam, lParam);
}

int wmain(int argc, wchar_t **argv) {
  if (argc < 2) {
    std::printf("usage: video-player-harness <video file> [seconds] [x y width height]\n");
    return 1;
  }
  const int seconds = argc > 2 ? _wtoi(argv[2]) : 6;
  const int x = argc > 6 ? _wtoi(argv[3]) : 60, y = argc > 6 ? _wtoi(argv[4]) : 120;
  const int width = argc > 6 ? _wtoi(argv[5]) : 480, height = argc > 6 ? _wtoi(argv[6]) : 480;

  CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
  HINSTANCE instance = GetModuleHandleW(nullptr);
  WNDCLASSEXW windowClass = { sizeof(windowClass) };
  windowClass.lpfnWndProc = Proc;
  windowClass.hInstance = instance;
  windowClass.hbrBackground = (HBRUSH)GetStockObject(DKGRAY_BRUSH);
  windowClass.lpszClassName = L"LSVideoHarness";
  RegisterClassExW(&windowClass);
  HWND window = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_TOPMOST, L"LSVideoHarness",
    L"LSVideoHarness", WS_POPUP | WS_CLIPCHILDREN, x, y, width, height, nullptr, nullptr, instance, nullptr);
  ShowWindow(window, SW_SHOWNOACTIVATE);

  // The video covers the window less a 20 px margin, so the clipping can be seen.
  RECT area = { 20, 20, width - 20, height - 20 };
  VideoPlayer *player = VideoPlayer::Create(window, area, argv[1], instance);
  if (!player) {
    std::printf("the player could not be created\n");
    return 1;
  }

  bool played = false;
  double first = -1.0, last = -1.0;
  const DWORD start = GetTickCount();
  DWORD nextReport = start + 1000;
  bool resized = false;
  while (GetTickCount() - start < DWORD(seconds) * 1000) {
    MSG message;
    while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
      TranslateMessage(&message);
      DispatchMessageW(&message);
    }
    if (GetTickCount() >= nextReport) {
      nextReport += 1000;
      const int state = int(player->GetState());
      const double position = player->PositionSeconds();
      std::printf("state %d (0 loading, 1 playing, 2 paused, 3 failed), position %.2f s\n", state, position);
      std::fflush(stdout);
      if (player->GetState() == VideoPlayer::State::Playing) {
        played = true;
        if (first < 0.0) first = position;
        last = position;
      }
      // Half way: a smaller area, to see the video follow it.
      if (!resized && GetTickCount() - start > DWORD(seconds) * 500) {
        resized = true;
        RECT smaller = { 20, 20, width - 20, height / 2 };
        player->SetArea(smaller);
        std::printf("area changed\n");
      }
    }
    Sleep(10);
  }
  delete player;
  DestroyWindow(window);
  CoUninitialize();

  const bool ok = played && last != first;
  std::printf(ok ? "ok\n" : "the video did not play\n");
  return ok ? 0 : 1;
}
