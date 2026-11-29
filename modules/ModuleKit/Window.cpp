/* * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * *
 *  Window.cpp
 *  The nModules Project
 *
 *  A generic drawable window.
 *
 * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * */
#include "Color.h"
#include "ErrorHandler.h"
#include "Factories.h"
#include "FrameClock.hpp"
#include "Backdrop.hpp"
#include "LiteStep.h"
#include "MessageHandler.hpp"
#include "Window.hpp"
#include "ShadowWindow.hpp"
#include "WindowSettings.hpp"

#include "../CoreCom/Core.h"

#include "../Utilities/CommonD2D.h"
#include "../Utilities/Math.h"
#include "../Utilities/StringUtils.h"
#include "Scale.hpp"
#include "ScaleLogic.h"

#include <algorithm>
#include <d3d11.h>
#include <dxgi1_2.h>
#include <dwmapi.h>
#include <dwrite.h>
#include <strsafe.h>
#include <Wincodec.h>
#include <windowsx.h>


using std::map;


// Window property of OnDesktop windows: their DesktopLayer + 1 (0 = not an OnDesktop window).
static const WCHAR kDesktopLayerProp[] = L"LSDesktopLayer";

static bool IsShadowWindow(HWND window)
{
    WCHAR className[32];
    return GetClassNameW(window, className, _countof(className)) &&
        wcscmp(className, ShadowWindow::ClassName()) == 0;
}

/// <summary>
/// Where an OnDesktop window goes in the stacking order: right above the desktop and above
/// every OnDesktop window of a lower DesktopLayer. The desktop is nWallpaper's background
/// window (LSDesktopBackground) when there is one, else the bottom (Explorer's desktop is
/// under everything). Returns the window to insert after, or nullptr when the window is
/// already in place. Without layers, two OnDesktop windows took turns at the bottom (each
/// restack put the window right above the desktop), so the desktop icons, which cover the
/// whole desktop, hid the minimized thumbnails every other click.
/// </summary>
static HWND DesktopInsertAfter(HWND self)
{
    const UINT_PTR layer = UINT_PTR(GetPropW(self, kDesktopLayerProp));
    HWND below = FindWindowW(L"LSDesktopBackground", nullptr);
    if (below == nullptr)
    {
        // Climb from the bottom instead.
        below = GetWindow(self, GW_HWNDLAST);
        if (below == nullptr || below == self)
        {
            return nullptr;
        }
        const UINT_PTR bottomLayer = UINT_PTR(GetPropW(below, kDesktopLayerProp));
        if (bottomLayer == 0 || bottomLayer >= layer)
        {
            // Explorer's desktop, or nothing lower than this window: go under everything.
            HWND first = GetWindow(below, GW_HWNDPREV);
            return first == self ? nullptr : HWND_BOTTOM;
        }
    }
    for (;;)
    {
        // The next window up, past drop shadows (each sits right below its own window) and
        // hidden windows (a hidden window without a layer used to stop the climb, so a new
        // thumbnail went under the desktop icons).
        // The window itself is passed over too: where it is now must not decide where it goes
        // (a thumbnail created hidden sat right on the background, and being "already right
        // above the desktop" kept it under the icons).
        HWND first = GetWindow(below, GW_HWNDPREV);
        HWND next = first;
        while (next != nullptr && (next == self || IsShadowWindow(next) || !IsWindowVisible(next)))
        {
            next = GetWindow(next, GW_HWNDPREV);
        }
        // Climb over OnDesktop windows of a lower layer (property = layer + 1).
        const UINT_PTR nextLayer = next != nullptr ? UINT_PTR(GetPropW(next, kDesktopLayerProp)) : 0;
        if (nextLayer != 0 && nextLayer < layer)
        {
            below = next;
            continue;
        }
        // Its place: between `below` and `next`. Already there?
        for (HWND w = first; w != nullptr && w != next; w = GetWindow(w, GW_HWNDPREV))
        {
            if (w == self)
            {
                return nullptr;
            }
        }
        return first != nullptr ? first : HWND_TOP;
    }
}

/// <summary>
/// Constructor used to create a DrawableWindow for a pre-existing window. Used by nDesk.
/// </summary>
/// <param name="drawable">Pointer to the drawable which should be updated.</param>
void Window::TextChangeHandler(LPVOID drawable) {
  // Core reports every function of a tick one after another, and several labels usually
  // share a top-level window: only invalidate here, so the window paints (and presents)
  // once when the tick is over instead of once per label.
  ++sDeferredRepaints;
  ((Window*)drawable)->UpdateText(true);
  --sDeferredRepaints;
}


// Above zero while Repaint() must only invalidate. Only touched on the UI thread.
int Window::sDeferredRepaints = 0;

// The top-level windows that hold resources made with the module's shared device.
std::unordered_set<Window*> Window::sDeviceWindows;


/// <summary>
/// Makes the swap chain's buffer the target of the device context.
/// </summary>
HRESULT Window::BindSwapChainBuffer()
{
    IDXGISurface *surface = nullptr;
    HRESULT hr = mSwapChain->GetBuffer(0, IID_PPV_ARGS(&surface));
    if (SUCCEEDED(hr))
    {
        // Layout units are drawn at 96 * scale DPI.
        D2D1_BITMAP_PROPERTIES1 properties = D2D1::BitmapProperties1(
            D2D1_BITMAP_OPTIONS_TARGET | D2D1_BITMAP_OPTIONS_CANNOT_DRAW,
            D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
            96.0f * mScale, 96.0f * mScale);
        ID2D1Bitmap1 *bitmap = nullptr;
        hr = mRenderTarget->CreateBitmapFromDxgiSurface(surface, &properties, &bitmap);
        if (SUCCEEDED(hr))
        {
            mRenderTarget->SetTarget(bitmap);
            mRenderTarget->SetDpi(96.0f * mScale, 96.0f * mScale);
            bitmap->Release();
        }
        surface->Release();
    }
    return hr;
}


/// <summary>
/// The shared device is gone (driver update, graphics card reset, a remote session): every
/// window of this module releases what it made with it and paints again with a new one.
/// </summary>
void Window::HandleDeviceLost()
{
    const std::unordered_set<Window*> windows(sDeviceWindows);
    for (Window *window : windows)
    {
        if (sDeviceWindows.count(window) != 0)
        {
            window->DiscardDeviceResources();
            InvalidateRect(window->window, nullptr, FALSE);
        }
    }
    Factories::DiscardDevices();
}


/// <summary>
/// Common constructor. Called by the other constructors to initalize common settings.
/// </summary>
/// <param name="settings">The settings to use.</param>
/// <param name="msgHandler">The default message handler for this window.</param>
Window::Window(Settings* settings, MessageHandler* msgHandler)
    : activeChild(nullptr)
    , mAnimating(false)
    , initialized(false)
    , isTrackingMouse(false)
    , msgHandler(msgHandler)
    , parsedText(nullptr)
    , mParent(nullptr)
    , mRenderTarget(nullptr)
    , mSettings(settings)
    , text(nullptr)
    , visible(nullptr)
    , mDontForwardMouse(false)
    , mCaptureHandler(nullptr)
    , mIsChild(false)
    , mNeedsUpdate(false)
    , timerIDs(nullptr)
    , userMsgIDs(nullptr)
    , window(nullptr)
    , mCoveredByFullscreen(false)
    , mWindowData(nullptr)
    , mStateRender(nullptr)
{
    ZeroMemory(&this->drawingArea, sizeof(this->drawingArea));
}


/// <summary>
/// Constructor used to create a DrawableWindow for a pre-existing window. Used by nDesk.
/// </summary>
/// <param name="window">The window to draw to.</param>
/// <param name="prefix">The settings prefix to use.</param>
/// <param name="msgHandler">The default message handler for this window.</param>
Window::Window(HWND window, LPCTSTR prefix, MessageHandler *msgHandler)
    : Window(new Settings(prefix), msgHandler)
{
    this->timerIDs = new UIDGenerator<UINT_PTR>(1);
    this->userMsgIDs = new UIDGenerator<UINT>(WM_FIRSTREGISTERED);
    this->window = window;

    this->initialized = true;
    this->visible = true;

    // Configure the mouse tracking struct
    ZeroMemory(&this->trackMouseStruct, sizeof(TRACKMOUSEEVENT));
    this->trackMouseStruct.cbSize = sizeof(TRACKMOUSEEVENT);
    this->trackMouseStruct.hwndTrack = this->window;
    this->trackMouseStruct.dwFlags = TME_LEAVE;
    this->trackMouseStruct.dwHoverTime = 200;
}


/// <summary>
/// Constructor used to create a window with a "Parent" setting.
/// </summary>
/// <param name="parent">The name of the parent's window.</param>
/// <param name="settings">The settings to use.</param>
/// <param name="msgHandler">The default message handler for this window.</param>
Window::Window(LPCTSTR parent, Settings *settings, MessageHandler *msgHandler)
    : Window(new Settings(settings), msgHandler)
{
    StringCchCopy(mParentName, _countof(mParentName), parent);
    mParent = nCore::System::FindRegisteredWindow(mParentName);
    mIsChild = true;
    if (mParent)
    {
        mParent->children.push_back(this);
        this->window = mParent->window;
    }
    else
    {
        nCore::System::AddWindowRegistrationListener(mParentName, this);
    }
}


/// <summary>
/// Constructor used by LSModule to create a top-level window.
/// </summary>
/// <param name="parent">The window to use as a parent for this top-level window.</param>
/// <param name="windowClass">The windowclass to use for the top-level window.</param>
/// <param name="instance">Used for creating the window.</param>
/// <param name="settings">The settings to use.</param>
/// <param name="msgHandler">The default message handler for this window.</param>
Window::Window(HWND /* parent */, LPCTSTR windowClass, HINSTANCE instance, Settings* settings, MessageHandler* msgHandler)
    : Window(new Settings(settings), msgHandler)
{
    this->timerIDs = new UIDGenerator<UINT_PTR>(1);
    this->userMsgIDs = new UIDGenerator<UINT>(WM_FIRSTREGISTERED);

    // Create the window
    // No WS_EX_COMPOSITED: it is GDI double buffering, useless for a window Direct2D draws,
    // and with it a WM_PAINT was never over for Windows (that takes BeginPaint/EndPaint on
    // the buffered DC). A hidden window with a pending area (the OSD after its first use,
    // the desktop icons) then got WM_PAINT about 30 times a second for ever, and so did the
    // windows stacked with it: 5 windows painting 32 times a second each while idle.
    this->window = MessageHandler::CreateMessageWindowEx(WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW,
        windowClass, settings->GetPrefix(), WS_POPUP, 0, 0, 0, 0, NULL, NULL, instance, this);
    SetWindowPos(this->window, 0, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_FRAMECHANGED);
    SetWindowLongPtr(this->window, GWLP_USERDATA, MAGIC_DWORD);

    // Configure the mouse tracking struct
    ZeroMemory(&this->trackMouseStruct, sizeof(TRACKMOUSEEVENT));
    this->trackMouseStruct.cbSize = sizeof(TRACKMOUSEEVENT);
    this->trackMouseStruct.hwndTrack = this->window;
    this->trackMouseStruct.dwFlags = TME_LEAVE;
    this->trackMouseStruct.dwHoverTime = 200;

    // All frame :p
    MARGINS m;
    ZeroMemory(&m, sizeof(m));
    m.cyTopHeight = INT_MAX;
    DwmExtendFrameIntoClientArea(this->window, &m);

    // It is possible that we have a parent set. This will either be "VirtualDesktop", or "Monitor[0-9]+"
    TCHAR parent[MAX_RCCOMMAND];
    mSettings->GetString(L"Parent", parent, _countof(parent), L"");
    {
        if (_wcsnicmp(parent, L"Monitor", _countof(L"Monitor") - 1) == 0)
        {
        }
        else // VirtualDesktop
        {
        }
    }
}


/// <summary>
/// Constructor used by CreateChild to create a child window.
/// </summary>
/// <param name="parent">The parent of this window.</param>
/// <param name="settings">The settings to use.</param>
/// <param name="msgHandler">The default message handler for this window.</param>
Window::Window(Window* parent, Settings* settings, MessageHandler* msgHandler)
    : Window(new Settings(settings), msgHandler)
{
    mParent = parent;
    mIsChild = true;
    this->window = parent->window;
}


/// <summary>
/// Destroys all children and frees allocated resources.
/// </summary>
Window::~Window() {
  this->initialized = false;
  if (mParent) {
    mParent->RemoveChild(this);
  } else if (mIsChild) {
    nCore::System::RemoveWindowRegistrationListener(mParentName, this);
  }

  // Clear all update locks, to prevent crashes
  for (UpdateLock *lock : mActiveLocks) {
    lock->mLocked = false;
  }

  // Register with the core
  if (mWindowSettings.registerWithCore) {
    nCore::System::UnRegisterWindow(mSettings->GetPrefix());
  }

  if (!mIsChild && this->window) {
    WatchForOutsideClicks(false);
    FrameClock::Unsubscribe(this->window);
    DestroyWindow(this->window);
  }

  SAFERELEASE(this->parsedText);

  DiscardDeviceResources();

  // Delete all overlays
  ClearOverlays();

  // Let the children know that we are vanishing
  for (Window *child : this->children) {
    child->ParentLeft();
  }

  if (!mIsChild) {
    sDeviceWindows.erase(this);
    SAFERELEASE(mRenderTarget);
    SAFERELEASE(mSwapChain);
    SAFEDELETE(this->timerIDs);
    SAFEDELETE(this->userMsgIDs);
  }

  SAFEDELETE(mWindowData);
  SAFEDELETE(mSettings);
  free((LPVOID)this->text);
}


/// <summary>
/// Adds a brush owner.
/// </summary>
void Window::AddBrushOwner(IBrushOwner *owner, LPCTSTR name) {
  mBrushOwners[name] = owner;
}


/// <summary>
/// Adds an overlay icon.
/// </summary>
/// <param name="position">Where to place the overlay, relative to the parent.</param>
/// <param name="icon">The icon to use as an overlay.</param>
/// <returns>An object which can be used to modify/remove this overlay.</returns>
Window::OVERLAY Window::AddOverlay(D2D1_RECT_F position, HICON icon, int zOrder) {
  IWICBitmap *source = nullptr;
  IWICImagingFactory *factory = nullptr;

  Factories::GetWICFactory(reinterpret_cast<LPVOID*>(&factory));

  // At a UI scale above 100 % the icon is drawn larger than it was made (tray icons are
  // 16 px). If it was loaded from a resource, Windows can give the same icon at the size it
  // is drawn at: much sharper than enlarging the small one.
  HICON larger = nullptr;
  const float scale = GetScale();
  const int wanted = int((position.right - position.left) * scale + 0.5f);
  if (scale > 1.0f && wanted > 0 && icon != nullptr) {
    ICONINFO info = {};
    if (GetIconInfo(icon, &info)) {
      BITMAP bitmap = {};
      const int current = (info.hbmColor && GetObject(info.hbmColor, sizeof(bitmap), &bitmap)) ? bitmap.bmWidth : 0;
      if (info.hbmColor) DeleteObject(info.hbmColor);
      if (info.hbmMask) DeleteObject(info.hbmMask);
      if (current > 0 && current < wanted) {
        larger = (HICON)CopyImage(icon, IMAGE_ICON, wanted, wanted, LR_COPYFROMRESOURCE);
      }
    }
  }

  // Generate a WIC bitmap and call the overloaded AddOverlay function
  factory->CreateBitmapFromHICON(larger != nullptr ? larger : icon, &source);
  if (larger != nullptr) {
    DestroyIcon(larger);
  }
  return AddOverlay(position, source, zOrder);
}


/// <summary>
/// Adds an overlay image.
/// </summary>
/// <param name="position">Where to place the overlay, relative to the parent.</param>
/// <param name="bitmap">The bitmap to use as an overlay.</param>
/// <returns>An object which can be used to modify/remove this overlay.</returns>
Window::OVERLAY Window::AddOverlay(D2D1_RECT_F position, HBITMAP bitmap, int zOrder) {
  IWICBitmap *source = nullptr;
  IWICImagingFactory *factory = nullptr;

  Factories::GetWICFactory(reinterpret_cast<LPVOID*>(&factory));

  // Generate a WIC bitmap and call the overloaded AddOverlay function
  factory->CreateBitmapFromHBITMAP(bitmap, nullptr, WICBitmapUseAlpha, &source);
  return AddOverlay(position, source, zOrder);
}


/// <summary>
/// Adds an overlay image.
/// </summary>
/// <param name="position">Where to place the overlay, relative to the parent.</param>
/// <param name="source">The bitmap to use as an overlay.</param>
/// <returns>An object which can be used to modify/remove this overlay.</returns>
Window::OVERLAY Window::AddOverlay(D2D1_RECT_F position, IWICBitmapSource *source, int zOrder) {
  Overlay *overlay = new Overlay(position, this->drawingArea, source, zOrder);
  overlay->ReCreateDeviceResources(mRenderTarget);

  OVERLAY iter;
  for (iter = this->overlays.begin(); iter != this->overlays.end() && iter->GetZOrder() < overlay->GetZOrder(); ++iter);
  return this->overlays.insert(iter.mIter, overlay);
}


/// <summary>
/// Adds a custom painter which is called after children and overlays.
/// </summary>
/// <param name="painter">The painter.</param>
/// <returns>An object which can be used to modify/remove this painter.</returns>
Window::PAINTER Window::AddPostPainter(IPainter* painter) {
  PAINTER ret = this->postPainters.insert(this->postPainters.end(), painter);
  ret->ReCreateDeviceResources(mRenderTarget);
  ret->UpdatePosition(this->drawingArea);

  return ret;
}


// DismissOnClickOutside: the top-level windows of this module that are shown and want to be
// hidden by a press outside them, and the mouse hook that exists only while there are any.
static std::set<HWND> sDismissWindows;
static HHOOK sDismissHook = nullptr;

static UINT DismissMessage()
{
    static UINT message = RegisterWindowMessageW(L"LiteStepTNG.WindowDismiss");
    return message;
}

static LRESULT CALLBACK DismissMouseProc(int code, WPARAM wParam, LPARAM lParam)
{
    // A low-level hook must return at once: look and post, nothing else.
    if (code == HC_ACTION && (wParam == WM_LBUTTONDOWN || wParam == WM_RBUTTONDOWN ||
        wParam == WM_MBUTTONDOWN || wParam == WM_XBUTTONDOWN))
    {
        const POINT point = reinterpret_cast<MSLLHOOKSTRUCT*>(lParam)->pt;
        for (HWND window : sDismissWindows)
        {
            RECT rect;
            if (GetWindowRect(window, &rect) && !PtInRect(&rect, point))
            {
                PostMessage(window, DismissMessage(), 0, 0);
            }
        }
    }
    return CallNextHookEx(nullptr, code, wParam, lParam);
}


/// <summary>
/// Starts or stops hiding this window on a press outside it.
/// </summary>
void Window::WatchForOutsideClicks(bool watch)
{
    if (mIsChild || !this->window)
    {
        return;
    }
    if (watch)
    {
        sDismissWindows.insert(this->window);
        if (!sDismissHook)
        {
            sDismissHook = SetWindowsHookExW(WH_MOUSE_LL, DismissMouseProc, GetModuleHandleW(nullptr), 0);
        }
    }
    else
    {
        sDismissWindows.erase(this->window);
        if (sDismissWindows.empty() && sDismissHook)
        {
            UnhookWindowsHookEx(sDismissHook);
            sDismissHook = nullptr;
        }
    }
}


/// <summary>
/// True for a moment after a press outside the window hid it.
/// </summary>
bool Window::WasJustDismissed() const
{
    return mDismissedAt != 0 && GetTickCount64() - mDismissedAt < 400;
}


/// <summary>
/// Takes a painter off this window. The window no longer calls it; its owner deletes it.
/// </summary>
void Window::RemovePainter(IPainter *painter)
{
    this->prePainters.remove(painter);
    this->postPainters.remove(painter);
}


/// <summary>
/// Adds a custom painter which is called before children and overlays.
/// </summary>
/// <param name="painter">The painter.</param>
/// <returns>An object which can be used to modify/remove this painter.</returns>
Window::PAINTER Window::AddPrePainter(IPainter* painter)
{
    PAINTER ret = this->prePainters.insert(this->prePainters.end(), painter);
    ret->ReCreateDeviceResources(mRenderTarget);
    ret->UpdatePosition(this->drawingArea);

    return ret;
}


/// <summary>
/// Starts the entry animation: makes the window layered and fully transparent,
/// then each display refresh fades it in while sliding it into place.
/// </summary>
void Window::BeginShowAnimation() {
  LONG_PTR exStyle = GetWindowLongPtr(this->window, GWL_EXSTYLE);
  mShowAnimationAddedLayered = (exStyle & WS_EX_LAYERED) == 0;
  if (mShowAnimationAddedLayered) {
    SetWindowLongPtr(this->window, GWL_EXSTYLE, exStyle | WS_EX_LAYERED);
  }
  SetLayeredWindowAttributes(this->window, 0, 0, LWA_ALPHA);

  mShowAnimating = true;
  mShowAnimationClock.Clock();
  StepShowAnimation();
  UpdateFrameSubscription();
}


/// <summary>
/// One frame of the entry animation. Uses an ease-out cubic curve so the window
/// moves fast at first and settles gently, like the Windows 11 flyouts.
/// </summary>
void Window::StepShowAnimation() {
  if (!mShowAnimating) {
    return;
  }

  float t = Clamp(0.0f, mShowAnimationClock.GetTime() * 1000.0f / mWindowSettings.showAnimationDuration, 1.0f);
  float eased = 1.0f - (1.0f - t) * (1.0f - t) * (1.0f - t);

  SetLayeredWindowAttributes(this->window, 0, BYTE(255.0f * eased + 0.5f), LWA_ALPHA);
  mAnimationOpacity = eased;

  // Slide relative to mPosition, so a resize/move during the animation is respected.
  if (mWindowSettings.showAnimationOffset != 0 || mWindowSettings.showAnimationOffsetX != 0) {
    float offsetY = mWindowSettings.showAnimationOffset * mScale * (1.0f - eased);
    float offsetX = mWindowSettings.showAnimationOffsetX * mScale * (1.0f - eased);
    SetWindowPos(this->window, nullptr, int(floorf(mPosition.x + offsetX + 0.5f)), int(floorf(mPosition.y + offsetY + 0.5f)),
      0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
  }
  UpdateShadow();

  if (t >= 1.0f) {
    EndShowAnimation();
  }
}


/// <summary>
/// Finishes the entry animation and restores the window to its normal (non-layered) state.
/// </summary>
void Window::EndShowAnimation() {
  mShowAnimating = false;
  mAnimationOpacity = 1.0f;
  UpdateFrameSubscription();

  if (mShowAnimationAddedLayered) {
    SetWindowLongPtr(this->window, GWL_EXSTYLE, GetWindowLongPtr(this->window, GWL_EXSTYLE) & ~WS_EX_LAYERED);
    mShowAnimationAddedLayered = false;
  } else {
    SetLayeredWindowAttributes(this->window, 0, 255, LWA_ALPHA);
  }

  SetWindowPos(this->window, nullptr, int(floorf(mPosition.x + 0.5f)), int(floorf(mPosition.y + 0.5f)), 0, 0,
    SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
  RedrawWindow(this->window, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW);
  UpdateShadow();
}


/// <summary>
/// Performs an animation step.
/// </summary>
void Window::Animate() {
  float progress = Easing::Transform(Clamp(0.0f, mAnimationClock.GetTime() / mAnimationDuration, 1.0f), mAnimationEasing);

  if (progress >= 1.0f) {
    mAnimating = false;
  }

  Rect step;
  step.left = mAnimationStart.left + (mAnimationTarget.left - mAnimationStart.left)*progress;
  step.top = mAnimationStart.top + (mAnimationTarget.top - mAnimationStart.top)*progress;
  step.right = mAnimationStart.right + (mAnimationTarget.right - mAnimationStart.right)*progress;
  step.bottom = mAnimationStart.bottom + (mAnimationTarget.bottom - mAnimationStart.bottom)*progress;

  mPlacementScaleHint = mAnimationScaleHint;
  SetPosition(step.left, step.top, step.right - step.left, step.bottom - step.top);
  if (!mAnimating) {
    mAnimationScaleHint = 0.0f;
  }
}


/// <summary>
/// Clears the specified callback timer, stoping the timer and unregistering the timer ID from the handler that owns it.
/// </summary>
/// <param name="timer">The ID of the timer to clear.</param>
void Window::ClearCallbackTimer(UINT_PTR timer)
{
    if (!mIsChild)
    {
        KillTimer(this->window, timer);
        this->timers.erase(timer);
        this->timerIDs->ReleaseID(timer);
    }
    else if(mParent)
    {
        mParent->ClearCallbackTimer(timer);
    }
}


/// <summary>
/// Removes all overlays from the window.
/// </summary>
void Window::ClearOverlays()
{
    for (Overlay *overlay : this->overlays)
    {
        delete overlay;
    }
    this->overlays.clear();
}


/// <summary>
/// Creates a child window.
/// </summary>
/// <param name="childSettings">The settings the child window should use.</param>
/// <param name="msgHandler">The default message handler for the child window.</param>
/// <returns>The child window.</returns>
Window *Window::CreateChild(Settings* childSettings, MessageHandler* msgHandler)
{
    Window* child = new Window(this, childSettings, msgHandler);
    children.push_back(child);
    return child;
}


/// <summary>
/// Discards all device dependent resources.
/// </summary>
void Window::DiscardDeviceResources()
{
    if (!mIsChild)
    {
        DropShadow::DeviceResourcesDiscarded();
        sDeviceWindows.erase(this);
        if (mRenderTarget)
        {
            mRenderTarget->SetTarget(nullptr);
        }
        SAFERELEASE(mRenderTarget);
        SAFERELEASE(mSwapChain);
    }
    else
    {
        mRenderTarget = nullptr;
    }

    for (IPainter *painter : this->prePainters)
    {
        painter->DiscardDeviceResources();
    }
    for (Overlay *overlay : this->overlays)
    {
        overlay->DiscardDeviceResources();
    }
    mStateRender->DiscardDeviceResources();
    for (IPainter *painter : this->postPainters)
    {
        painter->DiscardDeviceResources();
    }

    // Discard resources for all children as well.
    for (Window *child : this->children)
    {
        child->DiscardDeviceResources();
    }
}


/// <summary>
/// Disables forwarding of mouse events to children.
/// </summary>
void Window::DisableMouseForwarding()
{
    mDontForwardMouse = true;
}


/// <summary>
/// Enables forwarding of mouse events to children.
/// </summary>
void Window::EnableMouseForwarding()
{
    mDontForwardMouse = false;
}


/// <summary>
/// Should be called when a fullscreen window has
/// </summary>
void Window::FullscreenActivated(HMONITOR monitor, HWND fullscreenWindow)
{
    if (!mIsChild && IsVisible())
    {
        if (MonitorFromWindow(this->window, MONITOR_DEFAULTTONULL) == monitor)
        {
            mCoveredByFullscreen = true;
            if (mWindowSettings.alwaysOnTop && visible)
            {
                SetWindowPos(this->window, fullscreenWindow, 0, 0, 0, 0, SWP_NOSIZE | SWP_NOMOVE | SWP_NOACTIVATE);
            }
        }
    }
}


/// <summary>
/// Enables forwarding of mouse events to children.
/// </summary>
void Window::FullscreenDeactivated(HMONITOR monitor)
{
    if (!mIsChild && mCoveredByFullscreen)
    {
        if (MonitorFromWindow(this->window, MONITOR_DEFAULTTONULL) == monitor)
        {
            mCoveredByFullscreen = false;
            if (mWindowSettings.alwaysOnTop)
            {
                SetWindowPos(this->window, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOSIZE | SWP_NOMOVE | SWP_NOACTIVATE);
            }
        }
    }
}


IBrushOwner *Window::GetBrushOwner(LPCTSTR name)
{
    auto owner = mBrushOwners.find(name);
    if (owner != mBrushOwners.end())
    {
        return owner->second;
    }
    return GetState(name);
}


/// <summary>
/// Gets the "Desired" size of the window, given the specified constraints.
/// </summary>
/// <param name="maxWidth">Out. The maximum width to return.</param>
/// <param name="maxHeight">Out. The maximum height to return.</param>
/// <param name="size">Out. The desired size will be placed in this SIZE.</param>
void Window::GetDesiredSize(int maxWidth, int maxHeight, LPSIZE size)
{
    mStateRender->GetDesiredSize(maxWidth, maxHeight, size, this);
}


/// <summary>
/// Returns the drawing settings for the default state.
/// </summary>
/// <returns>The drawing settings for the default state.</returns>
WindowSettings* Window::GetDrawingSettings()
{
    return &mWindowSettings;
}


/// <summary>
///
/// </summary>
D2D1_RECT_F Window::GetDrawingRect()
{
    return this->drawingArea;
}


ID2D1RenderTarget *Window::GetRenderTarget()
{
    return mRenderTarget;
}


D2D1_POINT_2F const &Window::GetPosition() const
{
    return mPosition;
}


D2D1_SIZE_F const &Window::GetSize() const
{
    return mSize;
}


/// <summary>
/// Gets the screen position of the window.
/// </summary>
/// <param name="rect">Out. The screen position of this window will be placed in this rect.</param>
void Window::GetScreenRect(LPRECT rect)
{
    RECT r;
    GetWindowRect(this->window, &r);
    const float scale = GetScale();
    if (scale == 1.0f)
    {
        rect->left = r.left + (LONG)this->drawingArea.left;
        rect->top = r.top + (LONG)this->drawingArea.top;
        rect->right = r.left + (LONG)this->drawingArea.right;
        rect->bottom = r.top + (LONG)this->drawingArea.bottom;
        return;
    }
    rect->left = r.left + (LONG)floorf(this->drawingArea.left * scale + 0.5f);
    rect->top = r.top + (LONG)floorf(this->drawingArea.top * scale + 0.5f);
    rect->right = r.left + (LONG)floorf(this->drawingArea.right * scale + 0.5f);
    rect->bottom = r.top + (LONG)floorf(this->drawingArea.bottom * scale + 0.5f);
}


/// <summary>
/// The UI scale of this window's top-level window.
/// </summary>
float Window::GetScale() const
{
    const Window *top = this;
    while (top->mIsChild && top->mParent != nullptr)
    {
        top = top->mParent;
    }
    return top->mScale;
}


/// <summary>
/// The theme's text antialiasing, except that Aliased (pixel fonts) becomes Grayscale at a
/// fractional scale: a pixel font at 1.5 times its size has uneven, jagged strokes.
/// </summary>
D2D1_TEXT_ANTIALIAS_MODE Window::EffectiveTextAntialiasMode() const
{
    if (mWindowSettings.textAntiAliasMode == D2D1_TEXT_ANTIALIAS_MODE_ALIASED && mScale != floorf(mScale))
    {
        return D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE;
    }
    return mWindowSettings.textAntiAliasMode;
}


void Window::UseMonitorDpiOnly()
{
    mMonitorDpiOnly = true;
}


float Window::ScaleForRect(const RECT &rect) const
{
    return mMonitorDpiOnly ? Scale::MonitorDpiForRect(rect) : Scale::ForRect(rect);
}


/// <summary>
/// The size of this window's content in layout units.
/// </summary>
D2D1_SIZE_F Window::GetLayoutSize() const
{
    if (mIsChild || mScale == 1.0f)
    {
        return mSize;
    }
    return D2D1::SizeF(mSize.width / mScale, mSize.height / mScale);
}


/// <summary>
/// Layout units of the content to physical pixels of the top-level window, rounded outwards.
/// </summary>
RECT Window::ToPhysical(LPCRECT layout) const
{
    const float scale = GetScale();
    if (scale == 1.0f)
    {
        return *layout;
    }
    RECT r = {
        (LONG)floorf(layout->left * scale), (LONG)floorf(layout->top * scale),
        (LONG)ceilf(layout->right * scale), (LONG)ceilf(layout->bottom * scale) };
    return r;
}


/// <summary>
/// The scale of this top-level window may have changed (another monitor, another DPI):
/// lays it out again from its settings.
/// </summary>
void Window::ReapplyScale()
{
    if (mIsChild)
    {
        return;
    }
    if (!mPlacedFromScreen)
    {
        // Placed from the theme: its settings say where at any scale.
        SetPosition(mWindowSettings.x, mWindowSettings.y, mWindowSettings.width, mWindowSettings.height);
        return;
    }
    // Placed by a module from the screen: keep the rectangle at the new scale, then let the
    // module place it again by its own rules.
    RECT current = { LONG(mPosition.x), LONG(mPosition.y), LONG(mPosition.x + mSize.width), LONG(mPosition.y + mSize.height) };
    if (ScaleForRect(current) == mScale)
    {
        return;
    }
    SetPosition(mPosition.x, mPosition.y, mSize.width, mSize.height);
    this->msgHandler->HandleMessage(this->window, WM_SCALECHANGE, 0, 0, this);
}


/// <summary>
/// Returns the current text of this window.
/// </summary>
/// <returns>The current parsed text.</returns>
LPCWSTR Window::GetText()
{
    return this->text;
}


/// <summary>
/// Returns the window handle of the top-level window this window belongs to.
/// </summary>
/// <returns>the window handle.</returns>
HWND Window::GetWindowHandle()
{
    return this->window;
}


/// <summary>
/// Returns the specified state, if it exists.
/// </summary>
State *Window::GetState(LPCTSTR stateName)
{
    return mStateRender->GetState(stateName);
}


/// <summary>
/// Returns the data states use to render to this window.
/// </summary>
IStateWindowData *Window::GetWindowData()
{
    return mWindowData;
}


/// <summary>
/// Handles window messages for this drawablewindow. Any messages forwarded from here will have the extra parameter set to this.
/// </summary>
/// <param name="window">The handle of the window this message was sent to.</param>
/// <param name="msg">The message.</param>
/// <param name="wParam">Message data.</param>
/// <param name="lParam">Message data</param>
/// <param name="extra">Message data. Not used.</param>
/// <returns>Something</returns>
LRESULT WINAPI Window::HandleMessage(HWND window, UINT msg, WPARAM wParam, LPARAM lParam, LPVOID extra)
{
    UNREFERENCED_PARAMETER(extra);

    // Forward mouse messages to the lowest level child window which the mouse is over.
    if (msg >= WM_MOUSEFIRST && msg <= WM_MOUSELAST && !mDontForwardMouse)
    {
        UpdateLock updateLock(this);

        // The children and the handlers work in layout units. The wheel messages carry screen
        // coordinates and are left as they are.
        if (!mIsChild && mScale != 1.0f && msg != WM_MOUSEWHEEL && msg != WM_MOUSEHWHEEL)
        {
            lParam = MAKELPARAM(
                (short)floorf(GET_X_LPARAM(lParam) / mScale),
                (short)floorf(GET_Y_LPARAM(lParam) / mScale));
        }

        int xPos = GET_X_LPARAM(lParam);
        int yPos = GET_Y_LPARAM(lParam);
        if (msg == WM_MOUSEWHEEL || msg == WM_MOUSEHWHEEL)
        {
            // Screen coordinates: find the child under them in layout units (the message
            // itself is passed on unchanged).
            POINT point = { xPos, yPos };
            ScreenToClient(window, &point);
            const float scale = GetScale();
            xPos = int(floorf(point.x / scale));
            yPos = int(floorf(point.y / scale));
        }
        MessageHandler *handler = nullptr;

        if (mCaptureHandler == nullptr)
        {
            for (Window *child : this->children)
            {
                if (!child->mWindowSettings.clickThrough)
                {
                    D2D1_RECT_F pos = child->drawingArea;
                    if (xPos >= pos.left && xPos <= pos.right && yPos >= pos.top && yPos <= pos.bottom)
                    {
                        handler = child;
                        break;
                    }
                }
            }

            if (msg == WM_MOUSEMOVE)
            {
                if (!mIsChild && !isTrackingMouse)
                {
                    isTrackingMouse = true;
                    TrackMouseEvent(&this->trackMouseStruct);
                }
                if (handler != activeChild)
                {
                    if (activeChild != nullptr)
                    {
                        activeChild->HandleMessage(window, WM_MOUSELEAVE, 0, 0, this);
                    }
                    else
                    {
                        this->msgHandler->HandleMessage(window, WM_MOUSEMOVE, wParam, lParam, this);
                    }
                    activeChild = (Window*)handler;
                }
            }
        }
        else
        {
            handler = mCaptureHandler;
        }

        if (handler == nullptr)
        {
            handler = this->msgHandler;
        }

        // Let our messagehandler deal with it.
        return handler->HandleMessage(window, msg, wParam, lParam, this);
    }

    // Forward keyboard messages to the active child
    if (msg >= WM_KEYFIRST && msg <= WM_KEYLAST)
    {
        UpdateLock updateLock(this);
        if (activeChild != nullptr)
        {
            activeChild->HandleMessage(window, msg, wParam, lParam, this);
        }
    }

    // The capture went to another window (or was released): stop routing the mouse to the
    // handler that asked for it. Without this a lost capture (a drag, another window taking
    // it) left every later click going to that handler. The message still reaches msgHandler.
    if (msg == WM_CAPTURECHANGED && !mIsChild && HWND(lParam) != window)
    {
        mCaptureHandler = nullptr;
    }

    // Handle DrawableWindow messages.
    switch (msg)
    {
    case WM_MOUSELEAVE:
        {
            UpdateLock updateLock(this);
            isTrackingMouse = false;
            if (activeChild != nullptr)
            {
                activeChild->HandleMessage(window, WM_MOUSELEAVE, 0, 0, this);
                activeChild = nullptr;
            }
        }
        break;

    case WM_ERASEBKGND:
        {
        }
        return 1;

    case WM_DPICHANGED:
        if (!mIsChild)
        {
            // The rectangle Windows suggests assumes Windows' own scaling: lay out again, with
            // the scale settings read afresh (the display settings just changed).
            Scale::Reload();
            ReapplyScale();
            return 0;
        }
        break;

    case WM_PAINT:
        {
            bool inAnimation = false;
            RECT updateRect;

            UpdateLock lock(this);

            if (GetUpdateRect(window, &updateRect, FALSE) == FALSE)
            {
                // A WM_PAINT with nothing to update (Windows sends them to the windows
                // under a WS_EX_TRANSPARENT one, among other cases) only ends with
                // BeginPaint and EndPaint; unanswered, it comes back at once.
                DefWindowProc(window, msg, wParam, lParam);
            }
            else
            {
                HRESULT deviceResult = S_OK;
                if (!IsWindowVisible(this->window))
                {
                    // Nothing to show, but the request must be consumed with BeginPaint and
                    // EndPaint (DefWindowProc does both): ValidateRect does not end it for a
                    // hidden layered window, and Windows then asked for this paint about 30
                    // times a second for ever, and for the windows under it too when it is
                    // WS_EX_TRANSPARENT (the OSD). Showing the window invalidates it again.
                    DefWindowProc(window, msg, wParam, lParam);
                }
                else if ((deviceResult = ReCreateDeviceResources()) == S_OK)
                {
                    D2D1_RECT_F d2dUpdateRect = D2D1::RectF(
                        (FLOAT)updateRect.left / mScale, (FLOAT)updateRect.top / mScale,
                        (FLOAT)updateRect.right / mScale, (FLOAT)updateRect.bottom / mScale);

                    mRenderTarget->BeginDraw();
                    mRenderTarget->PushAxisAlignedClip(&d2dUpdateRect, D2D1_ANTIALIAS_MODE_ALIASED);
                    mRenderTarget->Clear();

                    Paint(inAnimation, &d2dUpdateRect);

                    mRenderTarget->PopAxisAlignedClip();

                    // If EndDraw fails we need to recreate all device-dependent resources
                    HRESULT drawResult = mRenderTarget->EndDraw();
                    if (SUCCEEDED(drawResult))
                    {
                        // At once, without waiting for the display's refresh: this thread
                        // also runs the mouse and keyboard hooks, and DWM composes the
                        // desktop, so nothing tears.
                        drawResult = mSwapChain->Present(0, 0);
                        if (drawResult == DXGI_STATUS_OCCLUDED)
                        {
                            drawResult = S_OK;
                        }
                    }
                    if (drawResult == DXGI_ERROR_DEVICE_REMOVED || drawResult == DXGI_ERROR_DEVICE_RESET)
                    {
                        // The device is shared: every window of the module starts again.
                        ++mPaintFailures;
                        HandleDeviceLost();
                        if (mPaintFailures > 2)
                        {
                            ValidateRect(this->window, nullptr);
                        }
                    }
                    else if (drawResult == D2DERR_RECREATE_TARGET)
                    {
                        ++mPaintFailures;
                        DiscardDeviceResources();
                        // Not validated: the next WM_PAINT draws with new resources. But a
                        // target that keeps failing must not turn into a paint loop.
                        if (mPaintFailures > 2)
                        {
                            ValidateRect(this->window, nullptr);
                        }
                    }
                    else
                    {
                        mPaintFailures = 0;
                        ValidateRect(this->window, nullptr);
                    }
                }
                else
                {
                    // No device resources (a lost device, a display being reconfigured).
                    // Without this the unpainted area asked for WM_PAINT for ever, each one
                    // trying to create the render target again; the next real invalidation
                    // tries again.
                    ValidateRect(this->window, nullptr);
                }

                UpdateShadow();

                // Paint actual owned/child windows.
                //EnumChildWindows(this->window, [] (HWND hwnd, LPARAM) -> BOOL
                //{
                //    SendMessage(hwnd, WM_PAINT, 0, 0);
                //    return TRUE;
                //}, 0);

            }

            // We just painted, don't update
            mNeedsUpdate = false;

            // Animations advance on the next display refresh (OnFrame), not by
            // repainting in a loop: a top-level move steps there, and a child that
            // moved during this paint gets the next frame repainted.
            mChildAnimating = inAnimation;
            UpdateFrameSubscription();
        }
        return 0;

    case WM_TIMER:
        {
            UpdateLock updateLock(this);
            map<UINT_PTR, MessageHandler*>::const_iterator iter = timers.find(wParam);
            if (iter != timers.end())
            {
                return iter->second->HandleMessage(window, msg, wParam, lParam, this);
            }
        }
        return 0;

    case WM_DWMCOLORIZATIONCOLORCHANGED:
        {
            UpdateLock updateLock(this);

            // When the intensity is really high, the alpha drops to 0 :/
            if (wParam >> 24 == 0 && wParam != 0)
            {
                wParam |= 0xFF000000;
            }

            if (UpdateDWMColor(ARGB(wParam)))
            {
                UpdateWindow(this->window);
            }
        }
        return 0;

    case WM_WINDOWPOSCHANGING:
        {
            if (mWindowSettings.alwaysOnTop)
            {
                LPWINDOWPOS windowPos = LPWINDOWPOS(lParam);
                if (!mCoveredByFullscreen)
                {
                    windowPos->hwndInsertAfter = HWND_TOPMOST;
                }
            }
            else if (mWindowSettings.onDesktop)
            {
                // Whatever asks for it, the window stays right above the desktop.
                LPWINDOWPOS windowPos = LPWINDOWPOS(lParam);
                HWND insertAfter = DesktopInsertAfter(window);
                if (insertAfter == nullptr)
                {
                    windowPos->flags |= SWP_NOZORDER;
                }
                else
                {
                    windowPos->hwndInsertAfter = insertAfter;
                    windowPos->flags &= ~SWP_NOZORDER;
                }
            }
        }
        return 0;

    case WM_ANIMATIONPAINT:
        {
            //PostMessage(window, WM_PAINT, 0, 0);
        }
        return 0;
    }

    // Moved, resized, shown, hidden or restacked: the shadow follows.
    if (msg == WM_WINDOWPOSCHANGED)
    {
        UpdateShadow();
    }

    if (msg == FrameClock::Message())
    {
        OnFrame();
        return 0;
    }
    if (msg == DismissMessage())
    {
        if (!mIsChild && mDismissOnClickOutside && IsWindowVisible(this->window))
        {
            mDismissedAt = GetTickCount64();
            HideAnimated(nullptr);
        }
        return 0;
    }
    if (msg == FrameClock::SubscriptionMessage())
    {
        if (wParam)
        {
            FrameClock::Subscribe(window);
        }
        else
        {
            FrameClock::Unsubscribe(window);
        }
        return 0;
    }

    // Forward registered user messages.
    if (msg >= WM_FIRSTREGISTERED)
    {
        UpdateLock updateLock(this);
        map<UINT,MessageHandler*>::const_iterator handler = this->userMessages.find(msg);
        if (handler != this->userMessages.end())
        {
            return handler->second->HandleMessage(window, msg, wParam, lParam, this);
        }
    }

    // Let the default messagehandler deal with anything else, if it is initialized.
    if (this->msgHandler && this->msgHandler->mInitialized)
    {
        return this->msgHandler->HandleMessage(window, msg, wParam, lParam, this);
    }
    else
    {
        return DefWindowProc(window, msg, wParam, lParam);
    }
}



/// <summary>
/// Shows the drop shadow of a top-level window under it (see ShadowWindow.hpp).
/// </summary>
void Window::UpdateShadow()
{
    if (mIsChild || !this->initialized || this->window == nullptr || mStateRender == nullptr || mWindowData == nullptr)
    {
        return;
    }
    ShadowShape shape;
    mStateRender->GetShadowShape(mWindowData, shape, mScale);
    if (shape.layers.empty() && !mShadow)
    {
        return;
    }
    if (mScale != 1.0f)
    {
        // The shape and the layers are layout units; the shadow window is screen pixels.
        const float s = mScale;
        shape.rect = D2D1::RectF(shape.rect.left * s, shape.rect.top * s, shape.rect.right * s, shape.rect.bottom * s);
        for (State::CornerRadius *corner : { &shape.radii.topLeft, &shape.radii.topRight, &shape.radii.bottomRight, &shape.radii.bottomLeft })
        {
            corner->x *= s;
            corner->y *= s;
        }
        for (State::ShadowLayer &layer : shape.layers)
        {
            layer.offsetX *= s;
            layer.offsetY *= s;
            layer.blurRadius *= s;
            layer.spread *= s;
        }
    }
    if (!mShadow)
    {
        mShadow.reset(new ShadowWindow());
    }
    mShadow->Update(this->window, shape, this->visible, mAnimationOpacity);
}

/// <summary>
/// Hides the window.
/// </summary>
void Window::Hide()
{
    this->visible = false;
    if (!mIsChild)
    {
        WatchForOutsideClicks(false);
        if (mShowAnimating)
        {
            EndShowAnimation();
        }
        ShowWindow(this->window, SW_HIDE);
        PostMessage(this->window, WM_HIDDEN, 0, 0);
    }
    else
    {
        RECT r = { (LONG)drawingArea.left, (LONG)drawingArea.top, (LONG)drawingArea.right, (LONG)drawingArea.bottom };
        if (mParent != nullptr)
        {
            mParent->Repaint(&r);
        }
    }
}


/// <summary>
/// Hides the window with its exit animation, then calls done.
/// </summary>
void Window::HideAnimated(std::function<void()> done)
{
    if (mIsChild || mWindowSettings.hideAnimationDuration <= 0 || !IsWindowVisible(this->window))
    {
        Hide();
        if (done)
        {
            done();
        }
        return;
    }
    if (mHideAnimating)
    {
        // Already leaving: the newest caller is told when it is gone.
        mHideDone = done;
        return;
    }
    if (mShowAnimating)
    {
        EndShowAnimation();
    }

    LONG_PTR exStyle = GetWindowLongPtr(this->window, GWL_EXSTYLE);
    mHideAnimationAddedLayered = (exStyle & WS_EX_LAYERED) == 0;
    if (mHideAnimationAddedLayered)
    {
        SetWindowLongPtr(this->window, GWL_EXSTYLE, exStyle | WS_EX_LAYERED);
    }
    SetLayeredWindowAttributes(this->window, 0, 255, LWA_ALPHA);

    mHideDone = done;
    mHideAnimating = true;
    mShowAnimationClock.Clock();
    UpdateFrameSubscription();
}


/// <summary>
/// One frame of the exit animation: an ease-in curve, so the window starts slowly and
/// leaves fast, fading out while it slides by HideAnimationOffset[X].
/// </summary>
void Window::StepHideAnimation()
{
    float t = Clamp(0.0f, mShowAnimationClock.GetTime() * 1000.0f / mWindowSettings.hideAnimationDuration, 1.0f);
    float eased = t * t * t;

    mAnimationOpacity = 1.0f - eased;
    SetLayeredWindowAttributes(this->window, 0, BYTE(255.0f * mAnimationOpacity + 0.5f), LWA_ALPHA);
    if (mWindowSettings.hideAnimationOffset != 0 || mWindowSettings.hideAnimationOffsetX != 0)
    {
        SetWindowPos(this->window, nullptr,
            int(floorf(mPosition.x + mWindowSettings.hideAnimationOffsetX * mScale * eased + 0.5f)),
            int(floorf(mPosition.y + mWindowSettings.hideAnimationOffset * mScale * eased + 0.5f)),
            0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    }
    UpdateShadow();

    if (t < 1.0f)
    {
        return;
    }

    mHideAnimating = false;
    UpdateFrameSubscription();
    Hide();
    // Back to normal for the next time it is shown.
    if (mHideAnimationAddedLayered)
    {
        SetWindowLongPtr(this->window, GWL_EXSTYLE, GetWindowLongPtr(this->window, GWL_EXSTYLE) & ~WS_EX_LAYERED);
        mHideAnimationAddedLayered = false;
    }
    else
    {
        SetLayeredWindowAttributes(this->window, 0, 255, LWA_ALPHA);
    }
    mAnimationOpacity = 1.0f;
    SetWindowPos(this->window, nullptr, int(floorf(mPosition.x + 0.5f)), int(floorf(mPosition.y + 0.5f)), 0, 0,
        SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);

    std::function<void()> done;
    done.swap(mHideDone);
    if (done)
    {
        done();
    }
}


/// <summary>
/// Initializes this window.
/// </summary>
void Window::Initialize(WindowSettings &windowSettings, IStateRender *stateRender)
{
    mWindowSettings = windowSettings;

    // Load the base state
    mStateRender = stateRender;
    mWindowData = mStateRender->CreateWindowData(this);

    // Register with the core.
    if (mWindowSettings.registerWithCore)
    {
        nCore::System::RegisterWindow(mSettings->GetPrefix(), this);
    }

    // Put the window in its correct position.
    SetPosition(mWindowSettings.x, mWindowSettings.y,
        mWindowSettings.width, mWindowSettings.height);

    // Create D2D resources.
    ReCreateDeviceResources();

    // AlwaysOnTop
    if (!mIsChild && mWindowSettings.alwaysOnTop)
    {
        ::SetParent(this->window, nullptr);
        SetWindowPos(this->window, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOSIZE | SWP_NOMOVE | SWP_NOACTIVATE);
    }

    // OnDesktop
    if (!mIsChild && mWindowSettings.onDesktop)
    {
        // <Prefix>DesktopLayer (default 0): an OnDesktop window stays above every OnDesktop
        // window of a lower layer (the desktop icons are 0).
        const int desktopLayer = (std::max)(0, mSettings->GetInt(L"DesktopLayer", 0));
        SetPropW(this->window, kDesktopLayerProp, HANDLE(UINT_PTR(desktopLayer) + 1));
        HWND insertAfter = DesktopInsertAfter(this->window);
        if (insertAfter != nullptr)
        {
            SetWindowPos(this->window, insertAfter, 0, 0, 0, 0, SWP_NOSIZE | SWP_NOMOVE | SWP_NOACTIVATE);
        }
    }

    // Backdrop (blur behind the window). Off unless the theme asks for it.
    if (!mIsChild)
    {
        mDismissOnClickOutside = mSettings->GetBool(L"DismissOnClickOutside", false);
        Backdrop::Options backdrop = Backdrop::Load(mSettings, mWindowSettings.blurBehind);
        if (backdrop.kind != Backdrop::Kind::None)
        {
            Backdrop::Apply(this->window, backdrop);
        }
    }

    // Set the text.
    SetText(mWindowSettings.text);

    this->initialized = true;
}


/// <summary>
/// Check if this window is currently visible.
/// </summary>
/// <returns>True if this window and all its ancestors are visible.</returns>
bool Window::IsChild()
{
    return mIsChild;
}


/// <summary>
/// Check if this window is currently visible.
/// </summary>
/// <returns>True if this window and all its ancestors are visible.</returns>
bool Window::IsVisible()
{
    if (mParent)
    {
        return this->visible && mParent->IsVisible();
    }
    return this->visible;
}


/// <summary>
/// Moves the window.
/// </summary>
/// <param name="x">The x coordinate to move the window to. Relative to the parent.</param>
/// <param name="y">The y coordinate to move the window to. Relative to the parent.</param>
void Window::Move(float x, float y)
{
    SetPosition(x, y, mSize.width, mSize.height);
}


/// <summary>
/// Moves the window.
/// </summary>
/// <param name="x">The x coordinate to move the window to. Relative to the parent.</param>
/// <param name="y">The y coordinate to move the window to. Relative to the parent.</param>
void Window::Move(Distance x, Distance y)
{
    SetPosition(x, y, mWindowSettings.width, mWindowSettings.height);
}


/// <summary>
/// Removes the specified child.
/// </summary>
void Window::Paint(bool &inAnimation, D2D1_RECT_F *updateRect)
{
    UpdateLock lock(this);
    if (this->visible && RectIntersectArea(updateRect, &this->drawingArea) > 0)
    {
        mRenderTarget->PushAxisAlignedClip(this->drawingArea, D2D1_ANTIALIAS_MODE_ALIASED);

        // Paint the active state's background.
        mStateRender->Paint(mRenderTarget, mWindowData);

        // Pre painters.
        for (IPainter *painter : this->prePainters)
        {
            painter->Paint(mRenderTarget);
        }

        // The overlays' shadows go under the text; the overlays themselves above it.
        for (Overlay *overlay : this->overlays)
        {
            overlay->PaintShadow(mRenderTarget);
        }

        // Paint the active state's text.
        mStateRender->PaintText(mRenderTarget, mWindowData);

        // Paint all overlays.
        PaintOverlays(updateRect);

        // Paint all children.
        PaintChildren(inAnimation, updateRect);

        // Post painters.
        for (IPainter *painter : this->postPainters)
        {
            painter->Paint(mRenderTarget);
        }

        inAnimation |= mAnimating || mStateTransitioning;
        if (mAnimating && mIsChild)
        {
            Animate();
        }

        mRenderTarget->PopAxisAlignedClip();
    }
}


/// <summary>
/// Paints all child windows.
/// </summary>
void Window::PaintChildren(bool &inAnimation, D2D1_RECT_F *updateRect)
{
    for (Window *child : this->children)
    {
        child->Paint(inAnimation, updateRect);
    }
}


/// <summary>
/// Paints all overlays.
/// </summary>
void Window::PaintOverlays(D2D1_RECT_F *updateRect)
{
    UNREFERENCED_PARAMETER(updateRect);

    for (Overlay *overlay : this->overlays)
    {
        overlay->Paint(mRenderTarget);
    }
}


/// <summary>
/// Called by the parent when it is passing away.
/// </summary>
void Window::ParentLeft()
{
    mParent = nullptr;
    UpdateParentVariables();
    SendToAll(nullptr, WM_TOPPARENTLOST, 0, 0, this);

    if (*mParentName != '\0')
    {
        nCore::System::AddWindowRegistrationListener(mParentName, this);
    }
}


/// <summary>
/// Registers an user message (>= WM_USER) which will be forwarded to the specified handler.
/// </summary>
/// <param name="msgHandler">The handler which will receive the message.</param>
/// <returns>The assigned message ID.</returns>
UINT Window::RegisterUserMessage(MessageHandler* msgHandler)
{
    if (!mIsChild)
    {
        UINT ret = this->userMsgIDs->GetNewID();
        this->userMessages.insert(std::pair<UINT, MessageHandler*>(ret, msgHandler));
        return ret;
    }
    else if (mParent)
    {
        return mParent->RegisterUserMessage(msgHandler);
    }
    else
    {
        TRACE("RegisterUserMessage failed!");
        return 0;
    }
}


/// <summary>
/// Releases a user message. It will no longer be forwarded to the specified handler if received.
/// </summary>
/// <param name="message">The ID of the message to release.</param>
void Window::ReleaseUserMessage(UINT message)
{
    if (!mIsChild)
    {
        this->userMessages.erase(message);
        this->userMsgIDs->ReleaseID(message);
    }
    else if (mParent)
    {
        mParent->ReleaseUserMessage(message);
    }
}


/// <summary>
/// Resize the window.
/// </summary>
/// <param name="width">The width to resize the window to.</param>
/// <param name="height">The height to resize the window to.</param>
void Window::Resize(float width, float height)
{
    SetPosition(mPosition.x, mPosition.y, width, height);
}


/// <summary>
/// Resize the window.
/// </summary>
/// <param name="width">The width to resize the window to.</param>
/// <param name="height">The height to resize the window to.</param>
void Window::Resize(Distance width, Distance height)
{
    SetPosition(mWindowSettings.x, mWindowSettings.y, width, height);
}


/// <summary>
/// (Re)Creates all device-dependent resources.
/// </summary>
/// <returns>S_OK if successful, an error code otherwise.</returns>
HRESULT Window::ReCreateDeviceResources()
{
    HRESULT hr = S_OK;

    if (!mRenderTarget)
    {
        if (!mIsChild)
        {
            // A device context and a swap chain on the module's shared device. This is what
            // an ID2D1HwndRenderTarget is inside, except that each of those makes a Direct3D
            // device of its own (driver threads and memory per window).
            ID3D11Device *d3dDevice = nullptr;
            ID2D1Device *d2dDevice = nullptr;
            hr = Factories::GetDevices(&d3dDevice, &d2dDevice);

            IDXGIDevice *dxgiDevice = nullptr;
            IDXGIAdapter *adapter = nullptr;
            IDXGIFactory2 *dxgiFactory = nullptr;
            if (SUCCEEDED(hr)) hr = d3dDevice->QueryInterface(&dxgiDevice);
            if (SUCCEEDED(hr)) hr = dxgiDevice->GetAdapter(&adapter);
            if (SUCCEEDED(hr)) hr = adapter->GetParent(IID_PPV_ARGS(&dxgiFactory));
            if (SUCCEEDED(hr))
            {
                // The bit-block model with one buffer: what was drawn stays in the buffer,
                // so a paint only redraws its update area, and DWM takes the alpha channel
                // of a window whose frame covers the client area (the transparent parts).
                DXGI_SWAP_CHAIN_DESC1 description = { 0 };
                description.Width = (std::max)(1u, UINT(mSize.width + 0.5f));
                description.Height = (std::max)(1u, UINT(mSize.height + 0.5f));
                description.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
                description.SampleDesc.Count = 1;
                description.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
                description.BufferCount = 1;
                description.Scaling = DXGI_SCALING_STRETCH;
                description.SwapEffect = DXGI_SWAP_EFFECT_SEQUENTIAL;
                description.AlphaMode = DXGI_ALPHA_MODE_UNSPECIFIED;
                hr = dxgiFactory->CreateSwapChainForHwnd(d3dDevice, this->window, &description,
                    nullptr, nullptr, &mSwapChain);
            }
            if (SUCCEEDED(hr))
            {
                dxgiFactory->MakeWindowAssociation(this->window, DXGI_MWA_NO_WINDOW_CHANGES);
                hr = d2dDevice->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, &mRenderTarget);
            }
            if (SUCCEEDED(hr))
            {
                hr = BindSwapChainBuffer();
            }
            SAFERELEASE(dxgiFactory);
            SAFERELEASE(adapter);
            SAFERELEASE(dxgiDevice);

            if (SUCCEEDED(hr))
            {
                mRenderTarget->SetTextAntialiasMode(EffectiveTextAntialiasMode());
                mRenderTargetScale = mScale;
                sDeviceWindows.insert(this);
            }
            else
            {
                SAFERELEASE(mRenderTarget);
                SAFERELEASE(mSwapChain);
                if (hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET)
                {
                    HandleDeviceLost();
                }
            }
        }
        else
        {
            if (!mParent) // We are a child with a missing parent
            {
                return S_FALSE;
            }
            if (!mParent->mRenderTarget) // We are a child of a parent who either failed to create the render target, or is missing its parent.
            {
                return S_FALSE;
            }
            mRenderTarget = mParent->mRenderTarget;
        }

        if (SUCCEEDED(hr))
        {
            for (IPainter *painter : this->prePainters)
            {
                RETURNONFAIL(hr, painter->ReCreateDeviceResources(mRenderTarget));
            }

            RETURNONFAIL(hr, mStateRender->ReCreateDeviceResources(mRenderTarget));
            mStateRender->UpdatePosition(this->drawingArea, mWindowData);

            for (Overlay *overlay : this->overlays)
            {
                RETURNONFAIL(hr, overlay->ReCreateDeviceResources(mRenderTarget));
            }

            for (IPainter *painter : this->postPainters)
            {
                RETURNONFAIL(hr, painter->ReCreateDeviceResources(mRenderTarget));
            }

            // Recreate resources for all children as well.
            for (Window *child : this->children)
            {
                RETURNONFAIL(hr, child->ReCreateDeviceResources());
            }
        }
    }

    return hr;
}


/// <summary>
/// Releases a SetMouseCapture
/// </summary>
void Window::PopUpdateLock(UpdateLock *lock)
{
    if (!mIsChild)
    {
        mActiveLocks.erase(lock);
        if (mActiveLocks.empty() && mNeedsUpdate)
        {
            mNeedsUpdate = false;
            UpdateWindow(GetWindowHandle());
        }
    }
    else if (mParent)
    {
        mParent->PopUpdateLock(lock);
    }
}


/// <summary>
/// Releases a SetMouseCapture
/// </summary>
void Window::PushUpdateLock(UpdateLock *lock)
{
    if (!mIsChild)
    {
        mActiveLocks.insert(lock);
        lock->mWindow = this;
    }
    else if (mParent)
    {
        mParent->PushUpdateLock(lock);
    }
}


/// <summary>
/// Releases a SetMouseCapture
/// </summary>
void Window::ReleaseMouseCapture()
{
    if (!mIsChild)
    {
        ReleaseCapture();
        this->mCaptureHandler = nullptr;
    }
    else if(mParent)
    {
        mParent->ReleaseMouseCapture();
    }
}


/// <summary>
/// Removes the specified child.
/// </summary>
/// <param name="child">The child to remove.</param>
void Window::RemoveChild(Window *child)
{
    this->children.remove(child);
    if (child == this->activeChild)
    {
        this->activeChild = nullptr;
    }
}


/// <summary>
/// Removes the specified overlay.
/// </summary>
/// <param name="overlay">The overlay to remove.</param>
void Window::RemoveOverlay(OVERLAY overlay)
{
    if (overlay.mValid)
    {
        delete *overlay.mIter;
        this->overlays.erase(overlay.mIter);
    }
}


/// <summary>
/// Repaints the window.
/// </summary>
/// <param name="region">The area of the window to repaint. If NULL, the whole window is repainted.</param>
void Window::Repaint(LPCRECT region)
{
    if (this->initialized && this->visible)
    {
        if (mIsChild)
        {
            if (mParent != nullptr)
            {
                if (region != nullptr)
                {
                    mParent->Repaint(region);
                }
                else
                {
                    RECT r = { (LONG)drawingArea.left, (LONG)drawingArea.top, (LONG)drawingArea.right, (LONG)drawingArea.bottom };
                    mParent->Repaint(&r);
                }
            }
        }
        else {
            // Regions come from the content, in layout units.
            RECT physical;
            if (region != nullptr)
            {
                physical = ToPhysical(region);
            }
            InvalidateRect(this->window, region != nullptr ? &physical : nullptr, TRUE);
            if (sDeferredRepaints > 0)
            {
                // WM_PAINT arrives when the queue is empty.
            }
            else if (mActiveLocks.empty())
            {
                UpdateWindow(this->window);
            }
            else
            {
                mNeedsUpdate = true;
            }
        }
    }
}


/// <summary>
/// Repaints the window.
/// </summary>
/// <param name="region">The area of the window to repaint. If NULL, the whole window is repainted.</param>
void Window::Repaint(const D2D1_RECT_F *region)
{
    if (this->initialized && this->visible)
    {
        RECT r;
        if (region == nullptr)
        {
            region = &this->drawingArea;
        }

        r.left = (LONG)(region->left - 1.5f);
        r.top = (LONG)(region->top - 1.5f);
        r.bottom = (LONG)(region->bottom + 1.5f);
        r.right = (LONG)(region->right + 1.5f);

        Repaint(&r);
    }
}


/// <summary>
/// Modifies the AlwaysOnTop setting
/// </summary>
void Window::SetAlwaysOnTop(bool value)
{
    bool oldValue = mWindowSettings.alwaysOnTop;
    mWindowSettings.alwaysOnTop = value;
    if (!mIsChild && !mCoveredByFullscreen)
    {
        if (value)
        {
            SetWindowPos(this->window, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOSIZE | SWP_NOMOVE | SWP_NOACTIVATE);
        }
        else if (oldValue)
        {
            SetWindowPos(this->window, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOSIZE | SWP_NOMOVE | SWP_NOACTIVATE);
        }
    }
}


/// <summary>
/// Starts a new animation, or updates the parameters of the current one.
/// </summary>
/// <param name="x">The x coordinate to animate to.</param>
/// <param name="y">The y coordinate to animate to.</param>
/// <param name="width">The width to animate to.</param>
/// <param name="height">The height to animate to.</param>
/// <param name="duration">The number of milliseconds to complete the animation in.</param>
/// <param name="easing">The easing to use.</param>
void Window::SetAnimation(float x, float y, float width, float height, int duration, Easing::Type easing)
{
    if (!mIsChild)
    {
        // Screen pixels, kept as layout units at the scale of the monitor they end on.
        RECT target = { LONG(x), LONG(y), LONG(x + width), LONG(y + height) };
        const float scale = ScaleForRect(target);
        mAnimationScaleHint = scale;
        SetAnimation(Distance(x / scale), Distance(y / scale), Distance(width / scale), Distance(height / scale), duration, easing);
        return;
    }
    SetAnimation(Distance(x), Distance(y), Distance(width), Distance(height), duration, easing);
}


void Window::SetAnimation(Distance x, Distance y, Distance width, Distance height, int duration, Easing::Type easing)
{
    mAnimationTarget = Rect(x, y, x + width, y + height);
    mAnimationStart = Rect(mWindowSettings.x, mWindowSettings.y, mWindowSettings.x + mWindowSettings.width, mWindowSettings.y + mWindowSettings.height);
    mAnimationEasing = easing;
    mAnimationClock.Clock();
    mAnimationDuration = duration / 1000.0f;
    mAnimating = true;

    if (!mIsChild)
    {
        UpdateFrameSubscription();
    }
    Repaint();
}


/// <summary>
/// Sends FrameClock::Message() to the handler once per display refresh.
/// </summary>
void Window::RequestFrames(MessageHandler *handler)
{
    if (mIsChild)
    {
        if (mParent)
        {
            mParent->RequestFrames(handler);
        }
        return;
    }
    mFrameHandlers.insert(handler);
    UpdateFrameSubscription();
}


/// <summary>
/// Stops the frames requested by the handler.
/// </summary>
void Window::StopFrames(MessageHandler *handler)
{
    if (mIsChild)
    {
        if (mParent)
        {
            mParent->StopFrames(handler);
        }
        return;
    }
    mFrameHandlers.erase(handler);
    UpdateFrameSubscription();
}


/// <summary>
/// Subscribes the top-level window to FrameClock while anything needs frames, and
/// unsubscribes it as soon as nothing does, so an idle window gets no ticks.
/// </summary>
void Window::UpdateFrameSubscription()
{
    if (mIsChild || !this->window)
    {
        return;
    }
    bool wanted = mShowAnimating || mHideAnimating || mAnimating || mChildAnimating || !mFrameHandlers.empty();
    if (wanted != mFrameSubscribed)
    {
        mFrameSubscribed = wanted;
        // Through the window procedure, so the module that owns the window does it.
        SendMessage(this->window, FrameClock::SubscriptionMessage(), wanted ? TRUE : FALSE, 0);
    }
}


/// <summary>
/// One display refresh: advances every animation of this window and its children.
/// </summary>
void Window::OnFrame()
{
    FrameClock::Ack(this->window);
    if (mIsChild)
    {
        return;
    }

    if (mShowAnimating)
    {
        StepShowAnimation();
    }
    if (mHideAnimating)
    {
        StepHideAnimation();
    }
    if (mAnimating)
    {
        Animate();
    }
    if (mChildAnimating)
    {
        // The children step inside Paint, and the paint updates mChildAnimating. A hidden
        // window gets no WM_PAINT, so it would keep the clock running for nothing.
        if (IsWindowVisible(this->window))
        {
            Repaint();
        }
        else
        {
            mChildAnimating = false;
        }
    }

    // A handler may stop its frames from inside the call.
    std::set<MessageHandler*> handlers(mFrameHandlers);
    for (MessageHandler *handler : handlers)
    {
        if (mFrameHandlers.count(handler))
        {
            handler->HandleMessage(this->window, FrameClock::Message(), 0, 0, this);
        }
    }

    UpdateFrameSubscription();
}


/// <summary>
/// Creates a new timer which is forwarded to the specified handler.
/// </summary>
/// <param name="elapse">The uElapse parameter of SetTimer.</param>
/// <param name="msgHandler">The handler WM_TIMER messags with this ID are sent to.</param>
/// <returns>The assigned timer ID.</returns>
UINT_PTR Window::SetCallbackTimer(UINT elapse, MessageHandler* msgHandler)
{
    if (!mIsChild)
    {
        UINT_PTR ret = SetTimer(this->window, this->timerIDs->GetNewID(), elapse, NULL);
        this->timers.insert(std::pair<UINT_PTR, MessageHandler*>(ret, msgHandler));
        return ret;
    }
    else if (mParent)
    {
        return mParent->SetCallbackTimer(elapse, msgHandler);
    }
    else
    {
        TRACE("SetCallbackTimer failed!");
        return 0;
    }
}


/// <summary>
/// Modifies the ClickThrough setting
/// </summary>
void Window::SetClickThrough(bool value)
{
    mWindowSettings.clickThrough = value;
}


/// <summary>
/// Redirects input to the selected message handler, regardless of where the mouse is.
/// </summary>
void Window::SetMouseCapture(MessageHandler *captureHandler)
{
    if (!mIsChild)
    {
        SetCapture(this->window);
        this->mCaptureHandler = captureHandler;
    }
    else if (mParent) { // Just ignore this request if we are a child without a parent.
        mParent->SetMouseCapture(captureHandler == nullptr ? this : captureHandler);
    }
}


/// <summary>
/// Moves and resizes the window.
/// </summary>
/// <param name="rect">The new position of the window.</param>
void Window::SetPosition(RECT rect)
{
    SetPosition((float)rect.left, (float)rect.top, (float)(rect.right - rect.left), (float)(rect.bottom - rect.top));
}


/// <summary>
/// Moves and resizes the window.
/// </summary>
/// <param name="rect">The new position of the window.</param>
void Window::SetPosition(D2D1_RECT_F rect)
{
    SetPosition(rect.left, rect.top, rect.right - rect.left, rect.bottom - rect.top);
}


/// <summary>
/// Send the specified message to all children, all the way down the tree.
/// </summary>
void Window::SendToAll(HWND window, UINT msg, WPARAM wParam, LPARAM lParam, LPVOID data)
{
    this->msgHandler->HandleMessage(window, msg, wParam, lParam, data);
    for (Window *child : this->children)
    {
        child->SendToAll(window, msg, wParam, lParam, data);
    }
}

// Called when the DWM color has changed. Windows should invalidate
// if appropriate, but not update, in response to this.
bool Window::UpdateDWMColor(ARGB newColor)
{
    bool ret = false;

    // It's important that ret is on the right hand side, to prevent short-circuiting
    for (IPainter *painter : this->prePainters)
    {
        ret = painter->UpdateDWMColor(newColor, mRenderTarget) || ret;
    }

    ret = mStateRender->UpdateDWMColor(newColor, mRenderTarget) || ret;

    for (IPainter *painter : this->postPainters)
    {
        ret = painter->UpdateDWMColor(newColor, mRenderTarget) || ret;
    }

    if (ret)
    {
        RECT r = { (LONG)drawingArea.left, (LONG)drawingArea.top, (LONG)drawingArea.right, (LONG)drawingArea.bottom };
        RECT physical = ToPhysical(&r);
        InvalidateRect(this->window, &physical, TRUE);
    }

    for (Window *child : this->children)
    {
        ret = child->UpdateDWMColor(newColor) || ret;
    }

    return ret;
}


/// <summary>
/// Updates variables which are dependent on the parent window.
/// </summary>
void Window::UpdateParentVariables()
{
    if (mParent)
    {
        this->window = mParent->window;
    }
    else
    {
        this->window = nullptr;
    }

    for (Window *child : this->children)
    {
        child->UpdateParentVariables();
    }
}


/// <summary>
/// Specifies a new parent for this child.
/// </summary>
void Window::SetParent(Window *newParent)
{
    ASSERT(mParent == nullptr);

    mParent = newParent;
    mParent->children.push_back(this);

    UpdateParentVariables();
    SendToAll(this->window, WM_NEWTOPPARENT, 0, 0, this);

    SetPosition(mWindowSettings.x, mWindowSettings.y,
        mWindowSettings.width, mWindowSettings.height);
    ReCreateDeviceResources();
    Repaint();
}


/// <summary>
/// Moves and resizes the window.
/// </summary>
/// <param name="x">The x coordinate to move the window to. Relative to the parent.</param>
/// <param name="y">The y coordinate to move the window to. Relative to the parent.</param>
/// <param name="width">The width to resize the window to.</param>
/// <param name="height">The height to resize the window to.</param>
void Window::SetPosition(float x, float y, float width, float height, LPARAM extra) {
  if (!mIsChild) {
    // Screen pixels (module code places top-level windows from the screen). Kept as layout
    // units at the scale of the monitor they land on, so a later scale change re-lays them out.
    RECT target = { LONG(x), LONG(y), LONG(x + width), LONG(y + height) };
    const float scale = ScaleForRect(target);
    mPlacementScaleHint = scale;
    SetPosition(Distance(x / scale), Distance(y / scale), Distance(width / scale), Distance(height / scale), extra);
    mPlacedFromScreen = true;
    return;
  }
  SetPosition(Distance(x), Distance(y), Distance(width), Distance(height), extra);
}


/// <summary>
/// Moves and resizes the window.
/// </summary>
/// <param name="x">The x coordinate to move the window to. Relative to the parent.</param>
/// <param name="y">The y coordinate to move the window to. Relative to the parent.</param>
/// <param name="width">The width to resize the window to.</param>
/// <param name="height">The height to resize the window to.</param>
void Window::SetPosition(Distance x, Distance y, Distance width, Distance height, LPARAM extra) {
  UpdateLock lock(this);

  // Invalidate the current area.
  Repaint();

  // Update the drawing settings.
  mWindowSettings.x = x;
  mWindowSettings.y = y;
  mWindowSettings.width = width;
  mWindowSettings.height = height;

  // Determine the width and height of the parent
  D2D1_SIZE_F parentSize = D2D1::SizeF(0, 0);
  D2D1_SIZE_F newSize;
  D2D1_POINT_2F newPosition;
  bool scaleChanged = false;
  if (!mIsChild) {
    // TODO(Erik): This should be based on the size of the monitor the window is on.
    MonitorInfo &monitorInfo = nCore::FetchMonitorInfo();
    const MonitorInfo::Monitor &primaryMonitor = monitorInfo.GetMonitor(0);
    parentSize = D2D1::SizeF((FLOAT)primaryMonitor.width, (FLOAT)primaryMonitor.height);

    // The theme's pixels are layout units: multiplied by the scale of the monitor the window
    // lands on. Percentages measure the primary monitor, as before. Evaluated with the
    // primary monitor's scale first, then again if the window lands on another scale.
    // A scale is right when the window, laid out at it, lands on a monitor of that scale. A
    // rect in layout units can be "right" on two monitors of different scales, so the order
    // of the candidates matters: the target monitor of a placement in screen pixels, then
    // where the window already is, then the primary monitor, then every other monitor.
    if (mPlacementScaleHint <= 0.0f) {
      // From the theme's settings (a screen-pixel placement sets the hint).
      mPlacedFromScreen = false;
    }
    auto evaluate = [&] (float s) {
      newSize = D2D1::SizeF(width.Evaluate(parentSize.width, s), height.Evaluate(parentSize.height, s));
      newPosition = D2D1::Point2F(x.Evaluate(parentSize.width, s), y.Evaluate(parentSize.height, s));
    };
    std::vector<float> candidates;
    if (mPlacementScaleHint > 0.0f) {
      candidates.push_back(mPlacementScaleHint);
    }
    if (mPlaced) {
      candidates.push_back(mScale);
    }
    const RECT primaryRect = { 0, 0, 1, 1 };
    candidates.push_back(ScaleForRect(primaryRect));
    for (const MonitorInfo::Monitor &monitor : monitorInfo.GetMonitors()) {
      candidates.push_back(ScaleForRect(monitor.rect));
    }
    mPlacementScaleHint = 0.0f;
    const float scale = ScaleLogic::SelfConsistent(candidates, [&] (float s) {
      evaluate(s);
      RECT landed = { LONG(newPosition.x), LONG(newPosition.y),
        LONG(newPosition.x + newSize.width), LONG(newPosition.y + newSize.height) };
      return ScaleForRect(landed);
    });
    evaluate(scale);
    scaleChanged = scale != mScale;
    mScale = scale;
    mPlaced = true;
  } else {
    if (mParent) {
      parentSize = mParent->GetLayoutSize();
    }
    newSize = D2D1::SizeF(width.Evaluate(parentSize.width), height.Evaluate(parentSize.height));
    newPosition = D2D1::Point2F(x.Evaluate(parentSize.width), y.Evaluate(parentSize.height));
  }

  //
  bool isResize = newSize.height != mSize.height || newSize.width != mSize.width;
  bool isMove = newPosition.x != mPosition.x || newPosition.y != mPosition.y;

  // Update mSize and mPosition
  mSize = newSize;
  mPosition = newPosition;

  // Position the window and/or set the backarea.
  if (!mIsChild) {
    SetWindowPos(this->window, 0, int(floorf(mPosition.x + 0.5f)), int(floorf(mPosition.y + 0.5f)), int(mSize.width + 0.5f), int(mSize.height + 0.5f), SWP_NOZORDER | SWP_NOACTIVATE);
    // The content is laid out in layout units: Direct2D draws them at 96 * scale DPI.
    this->drawingArea = D2D1::RectF(0, 0, mSize.width / mScale, mSize.height / mScale);
    if (mRenderTarget && mSwapChain) {
      // The buffer cannot be resized while the context draws to it.
      mRenderTarget->SetTarget(nullptr);
      HRESULT resized = mSwapChain->ResizeBuffers(0, (std::max)(1u, UINT(mSize.width + 0.5f)),
        (std::max)(1u, UINT(mSize.height + 0.5f)), DXGI_FORMAT_UNKNOWN, 0);
      if (SUCCEEDED(resized)) {
        resized = BindSwapChainBuffer();
      }
      if (resized == DXGI_ERROR_DEVICE_REMOVED || resized == DXGI_ERROR_DEVICE_RESET) {
        HandleDeviceLost();
      } else if (FAILED(resized) || mRenderTargetScale != mScale) {
        // Pictures and icons were made for the old DPI (their resampling, interpolation):
        // drop everything; the next paint makes it again at the new scale.
        DiscardDeviceResources();
      }
    }
  } else if(mParent) {
    this->drawingArea = D2D1::RectF(
      mParent->drawingArea.left + mPosition.x,
      mParent->drawingArea.top + mPosition.y,
      mParent->drawingArea.left + mPosition.x + mSize.width,
      mParent->drawingArea.top + mPosition.y + mSize.height
    );
  }

  // Update all paintables.
  mStateRender->UpdatePosition(this->drawingArea, mWindowData);
  for (Overlay *overlay : this->overlays) {
    overlay->UpdatePosition(this->drawingArea);
  }
  for (IPainter *painter : this->prePainters) {
    painter->UpdatePosition(this->drawingArea);
  }
  for (IPainter *painter : this->postPainters) {
    painter->UpdatePosition(this->drawingArea);
  }
  if (isResize || mIsChild || scaleChanged) {
    for (Window *child : this->children) {
      child->Move(child->mWindowSettings.x, child->mWindowSettings.y);
    }
  }

  // Invalidate the new area.
  Repaint();

  //
  if (isResize) {
    this->msgHandler->HandleMessage(GetWindowHandle(), WM_SIZECHANGE, MAKEWPARAM(mSize.width, mSize.height), extra, this);
  }

  //
  if (isMove) {
    this->msgHandler->HandleMessage(GetWindowHandle(), WM_POSITIONCHANGE, MAKEWPARAM(mPosition.x, mPosition.y), extra, this);
  }
}


/// <summary>
/// Shows the window.
/// </summary>
void Window::Show(int nCmdShow)
{
    if (!mIsChild)
    {
        // Only animate a real hidden -> visible transition (not re-shows of an
        // already visible window, e.g. a thumbnail moving between buttons).
        if (mWindowSettings.showAnimationDuration > 0 && nCmdShow != SW_HIDE &&
            !IsWindowVisible(this->window))
        {
            BeginShowAnimation();
        }
        ShowWindow(this->window, nCmdShow);
        if (mDismissOnClickOutside && nCmdShow != SW_HIDE)
        {
            WatchForOutsideClicks(true);
        }
        if (mWindowSettings.alwaysOnTop)
        {
            SetWindowPos(this->window, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOSIZE | SWP_NOMOVE | SWP_NOACTIVATE);
        }
        else if (mWindowSettings.onDesktop)
        {
            HWND insertAfter = DesktopInsertAfter(this->window);
            if (insertAfter != nullptr)
            {
                SetWindowPos(this->window, insertAfter, 0, 0, 0, 0, SWP_NOSIZE | SWP_NOMOVE | SWP_NOACTIVATE);
            }
        }
    }
    this->visible = true;
}


/// <summary>
/// Sizes the window to fit its current text.
/// </summary>
/// <param name="maxWidth">The maximum width to size the window to.</param>
/// <param name="maxHeight">The maximum height to size the window to.</param>
/// <param name="minWidth">The minimum width to size the window to.</param>
/// <param name="minHeight">The minimum height to size the window to.</param>
void Window::SizeToText(int maxWidth, int maxHeight, int minWidth, int minHeight)
{
    SIZE s;
    GetDesiredSize(maxWidth, maxHeight, &s);
    s.cx = std::max(s.cx, (long)minWidth);
    s.cy = std::max(s.cy, (long)minHeight);
    if (mIsChild)
    {
        this->SetPosition(mPosition.x, mPosition.y, (float)s.cx, (float)s.cy);
    }
    else
    {
        // The text is measured in layout units; the window's size is in screen pixels.
        this->SetPosition(mPosition.x, mPosition.y, s.cx * mScale, s.cy * mScale);
    }
}


/// <summary>
/// Sets the text for this window.
/// </summary>
/// <param name="text">The text for this window.</param>
void Window::SetText(LPCWSTR text)
{
    if (mWindowSettings.evaluateText)
    {
        SAFERELEASE(this->parsedText);
        this->parsedText = (IParsedText*)nCore::System::ParseText(text);
        this->parsedText->SetChangeHandler(TextChangeHandler, this);
        UpdateText();
    }
    else
    {
        this->text = StringUtils::ReallocOverwrite(const_cast<LPWSTR>(this->text), text);
        if (mWindowSettings.textUppercase && this->text)
        {
            CharUpperW(const_cast<LPWSTR>(this->text));
        }
        mStateRender->UpdateText(mWindowData);
    }
}


/// <summary>
/// Sets the text offsets for all states.
/// </summary>
/// <param name="left">The text offset from the left.</param>
/// <param name="top">The text offset from the top.</param>
/// <param name="right">The text offset from the right.</param>
/// <param name="bottom">The text offset from the bottom.</param>
void Window::SetTextOffsets(float left, float top, float right, float bottom)
{
    mStateRender->SetTextOffsets(left, top, right, bottom);
}


/// <summary>
/// Forcibly updates the text.
/// </summary>
void Window::UpdateText(bool onlyIfChanged)
{
    if (mWindowSettings.evaluateText)
    {
        WCHAR buf[4096];
        this->parsedText->Evaluate(buf, 4096);
        if (onlyIfChanged && this->text != nullptr)
        {
            // Most ticks change nothing (a date, a meter that stays at 3 %): no new text
            // layout and no paint for those.
            if (mWindowSettings.textUppercase)
            {
                CharUpperW(buf);
            }
            if (wcscmp(this->text, buf) == 0)
            {
                return;
            }
        }
        this->text = StringUtils::ReallocOverwrite(const_cast<LPWSTR>(this->text), buf);
    }
    else
    {
        this->text = StringUtils::ReallocOverwrite(const_cast<LPWSTR>(this->text), mWindowSettings.text);
    }
    if (mWindowSettings.textUppercase && this->text)
    {
        CharUpperW(const_cast<LPWSTR>(this->text));
    }
    mStateRender->UpdateText(mWindowData);
    Repaint();
}

