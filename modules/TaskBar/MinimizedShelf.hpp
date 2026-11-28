//-------------------------------------------------------------------------------------------------
// /TaskBar/MinimizedShelf.hpp
// The nModules Project
//
// Minimized windows as thumbnails over their own task buttons: each minimized window gets a
// small window, right above its button (below it for a taskbar at the top of the screen),
// that shows the window's content (a DWM thumbnail). The thumbnails follow their buttons when
// the taskbar lays its buttons out again. Clicking one restores its window, and minimizing
// animates into it. A thumbnail grows out of its button when it appears and shrinks back
// into it when its window comes back (the window's Show/HideAnimation* settings, which also
// fade and slide the background).
//
// RC (prefix MinimizedShelf):
//   MinimizedShelfEnabled true|false     default false
//   MinimizedShelfThumbHeight <px>       the most a thumbnail's content may be high, default 110
//   MinimizedShelfMaxThumbWidth <px>     the most it may be wide, default 220; it is as wide as
//                                        its button when the button is narrower
//   MinimizedShelfGap <px>               between the thumbnail and its button, default 6
//   MinimizedShelfPadding <px>           around the content, inside the background, default 6
//   and every window setting (Color, CornerRadius*, ShadowPreset, ShowAnimation*...) for the
//   thumbnails, which are kept on the desktop (OnDesktop; the themes set DesktopLayer 1 to
//   keep them above the desktop icons) unless the theme says otherwise.
//-------------------------------------------------------------------------------------------------
#pragma once

#include "../ModuleKit/Drawable.hpp"
#include "../ModuleKit/StateRender.hpp"

#include <dwmapi.h>
#include <memory>
#include <unordered_map>
#include <vector>

class MinimizedShelf {
public:
  enum class States {
    Base,
    Count
  };

public:
  MinimizedShelf();
  ~MinimizedShelf();

  /// <summary>Shows the windows that are already minimized.</summary>
  void Start();

  /// <summary>A window was minimized.</summary>
  void Add(HWND window);

  /// <summary>A window was restored or closed.</summary>
  void Remove(HWND window);

  /// <summary>Drops windows that are no longer minimized and picks up any that are.</summary>
  void Refresh();

  /// <summary>Moves the thumbnails to where their buttons are now.</summary>
  void Reposition(bool onlyMoved = false);

  /// <summary>
  /// Where the window's thumbnail is, or will be if it is being minimized now, in screen
  /// coordinates: the target of the minimize animation.
  /// </summary>
  bool GetSlot(HWND window, LPRECT rect);

private:
  // One minimized window's thumbnail.
  class Thumb : public Drawable {
  public:
    Thumb(MinimizedShelf *shelf, HWND target);
    ~Thumb();
    HWND GetTarget() const { return mTarget; }
    HTHUMBNAIL GetThumbnail() const { return mThumbnail; }
    // Puts the window at rect (screen) with the content inside the padding. atBottom: the
    // button is below the thumbnail, so the content grows from (and shrinks to) the bottom.
    void Place(const RECT &rect, int padding, bool atBottom);
    // Leaves with the exit animation; IsGone() once it is over.
    void Close();
    bool IsGone() const { return mGone; }
    LRESULT WINAPI HandleMessage(HWND, UINT, WPARAM, LPARAM, LPVOID) override;

  private:
    enum class Animation { None, In, Out };
    void StartAnimation(Animation animation);
    void StepAnimation();
    // Sets the DWM thumbnail at a share of its full size and opacity (1 = all of it).
    void ApplyThumbnail(float shown);

  private:
    StateRender<States> mStateRender;
    HWND mTarget;
    HTHUMBNAIL mThumbnail;
    RECT mPlaced;
    int mPadding;
    bool mAtBottom;
    bool mGone;
    Animation mAnimation;
    StopWatch mAnimationClock;
    int mShowDuration;
    int mHideDuration;
  };

  bool Accepts(HWND window) const;
  // The thumbnail's window rectangle (screen) for this window, from its task button.
  // padding: out, the padding in screen pixels (the theme's Padding at that monitor's scale).
  bool ComputeRect(HWND window, HTHUMBNAIL thumbnail, RECT &rect, bool *atBottom = nullptr,
    int *padding = nullptr) const;
  // Lets a thumbnail leave with its animation instead of deleting it at once.
  void Retire(std::unique_ptr<Thumb> thumb);
  // Deletes the thumbnails whose exit animation is over.
  void SweepClosing();
  void UpdateTimer();
  static void CALLBACK TimerProc(HWND, UINT, UINT_PTR, DWORD);

private:
  std::vector<std::unique_ptr<Thumb>> mThumbs;
  std::vector<std::unique_ptr<Thumb>> mClosing;
  UINT_PTR mTimer;
  // The button rectangle each thumbnail was last placed for, and timer passes since a full one.
  std::unordered_map<HWND, RECT> mLastButton;
  int mQuietPasses = 0;
  int mThumbHeight;
  int mMaxThumbWidth;
  int mGap;
  int mPadding;
};

// The shelf, when the theme turns it on (MinimizedShelfEnabled true).
extern std::unique_ptr<MinimizedShelf> gMinimizedShelf;
