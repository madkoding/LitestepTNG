/* * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * *
 *  Window.hpp
 *  The nModules Project
 *
 *  Essentially, anything that needs to draw.
 *
 * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * */
#pragma once

#include <functional>
#include <memory>
#include "../Utilities/CommonD2D.h"
#include "WindowSettings.hpp"
#include "State.hpp"
#include "Overlay.hpp"
#include "MessageHandler.hpp"
#include <vector>
#include <unordered_set>
#include <list>
#include <map>
#include <string>
#include "../Utilities/UIDGenerator.hpp"
#include "Easing.h"
#include "../Core/IParsedText.hpp"
#include "IPainter.hpp"
#include "BrushSettings.hpp"
#include "../Utilities/PointerIterator.hpp"
#include "../Utilities/StopWatch.hpp"
#include "IBrushOwner.hpp"
#include "IStateRender.hpp"
#include "Rect.hpp"
#include <set>


class ShadowWindow;

class Window : MessageHandler, IDropTarget
{
    // typedefs
public:
    typedef PointerIterator<std::list<Overlay*>::iterator, Overlay> OVERLAY;
    typedef PointerIterator<std::list<IPainter*>::iterator, IPainter> PAINTER;

public:
    friend class UpdateLock;
    class UpdateLock
    {
        friend class Window;
    public:
        explicit UpdateLock(Window*);
        ~UpdateLock();

    public:
        void Unlock();

    private:
        Window *mWindow;
        bool mLocked;
    };

    // enums
public:
    // Reserved window messages.
    enum ReservedMessages
    {
        // Sent when the top-level parent has gone away. At this point, all
        // calls to RegisterUserMessage and SetCallbackTimer are invalidated.
        WM_TOPPARENTLOST = WM_USER,

        // Sent when the top-level parent has gone away. At this point, all
        // calls to RegisterUserMessage and SetCallbackTimer are invalidated.
        // However, the receiver can now feel free to re-register with either
        // of those functions.
        WM_NEWTOPPARENT,

        // Sent after the window has been resized.
        // HIGHWORD(wParam): new width
        // LOWORD(wParam): new height
        // lParam: Custom value sent to resize
        WM_SIZECHANGE,

        // Sent after the window has moved.
        // HIGHWORD(wParam): new x
        // LOWORD(wParam): new y
        // lParam: Custom value sent to move
        WM_POSITIONCHANGE,

        //
        WM_ANIMATIONPAINT,

        //
        WM_HIDDEN,

        // Sent to the handler of a top-level window that a module placed in screen pixels when
        // its UI scale changed (Windows' scale of its monitor, WM_DPICHANGED). The window has
        // kept its screen rectangle at the new scale; the module places it again by its own
        // rules (a taskbar copy spans its monitor, the tray grows from its right edge).
        WM_SCALECHANGE,

        // The first message aviailable for registration.
        WM_FIRSTREGISTERED
    };

    // Reserved window timers.
    enum ReservedTimers
    {
        //
        VT_ANIMATE,

        //
        VT_FIRSTREGISTERED
    };

    // Constructors & Destructor
public:
    // Constructor used for top-level windows.
    explicit Window(HWND parent, LPCTSTR windowClass, HINSTANCE instance, Settings *settings, MessageHandler *msgHandler);

    // Constructor used to create a window with a "Parent" setting.
    explicit Window(LPCTSTR parent, Settings *settings, MessageHandler *msgHandler);

    // Destructor
    virtual ~Window();

protected:
    // Used by nDesk.
    explicit Window(HWND window, LPCTSTR prefix, MessageHandler *msgHandler);

private:
    // Used to initalize common settings before the other constructors run.
    explicit Window(Settings *settings, MessageHandler *msgHandler);

    // Constructor used by CreateChild to create a child window.
    explicit Window(Window *parent, Settings *settings, MessageHandler *msgHandler);

    //
public:
    void AddBrushOwner(IBrushOwner *owner, LPCTSTR name);

    // Adds an overlay.
    OVERLAY AddOverlay(D2D1_RECT_F position, HBITMAP image, int zOrder = 5);
    OVERLAY AddOverlay(D2D1_RECT_F position, HICON icon, int zOrder = 5);
    OVERLAY AddOverlay(D2D1_RECT_F position, IWICBitmapSource *source, int zOrder = 5);

    // Adds custom painters
    PAINTER AddPrePainter(IPainter *painter);
    PAINTER AddPostPainter(IPainter *painter);
    // Takes a painter off this window (whoever added it deletes it afterwards).
    void RemovePainter(IPainter *painter);

    // Stops a timer.
    void ClearCallbackTimer(UINT_PTR);

    // Removes all overlays.
    void ClearOverlays();

    // Creates a new child window.
    Window *CreateChild(Settings *childSettings, MessageHandler *msgHandler);

    // Disables forwarding of mouse events to children.
    void DisableMouseForwarding();

    // Enables forwarding of mouse events to children.
    void EnableMouseForwarding();

    //
    void FullscreenActivated(HMONITOR, HWND);

    //
    void FullscreenDeactivated(HMONITOR);

    //
    IBrushOwner *GetBrushOwner(LPCTSTR name);

    // Returns the current drawing settings.
    WindowSettings *GetDrawingSettings();

    // Gets the "desired" size for a given width and height.
    void GetDesiredSize(int maxWidth, int maxHeight, LPSIZE size);

    // Returns the position of this window, relative to its top-level parent.
    D2D1_RECT_F GetDrawingRect();

    //
    ID2D1RenderTarget *GetRenderTarget();

    //
    D2D1_POINT_2F const &GetPosition() const;
    D2D1_SIZE_F const &GetSize() const;

    // The UI scale this window draws at (its top-level window's; 1.0 = 100 %). A top-level
    // window's GetSize/GetPosition are physical pixels; its content (children, text, images,
    // GetDrawingRect) is in layout units, which Direct2D scales by this.
    float GetScale() const;

    // Before Initialize: this top-level window follows Windows' scale of its monitor only,
    // ignoring LSScale (it has to match another program's window).
    void UseMonitorDpiOnly();

    // The size of this window's content in layout units: the size children measure their
    // percentages against.
    D2D1_SIZE_F GetLayoutSize() const;

    // Returns the screen-coordinate position of this window.
    void GetScreenRect(LPRECT rect);

    //
    State *GetState(LPCTSTR stateName);

    //
    IStateWindowData *GetWindowData();

    // Returns the handle to the top-level window in this window stack.
    HWND GetWindowHandle();

    // Retrives the "parsed" text.
    LPCWSTR GetText();

    // Handles window messages.
    LRESULT WINAPI HandleMessage(HWND, UINT, WPARAM, LPARAM, LPVOID) override;

    // Hides this window.
    void Hide();

    // Hides the window with its exit animation (HideAnimationDuration...), then calls
    // done. Without an exit animation it hides at once and calls done right away.
    void HideAnimated(std::function<void()> done);

    // Initializes the Window.
    void Initialize(WindowSettings &windowSettings, IStateRender *stateRender);

    //
    bool IsChild();

    // Returns whether or not this window is visible.
    bool IsVisible();

    // Moves this window.
    void Move(float x, float y);
    void Move(Distance x, Distance y);

    //
    void PopUpdateLock(UpdateLock *lock);
    void PushUpdateLock(UpdateLock *lock);

    // Stops capturing mouse input.
    void ReleaseMouseCapture();

    // Registers a user message
    UINT RegisterUserMessage(MessageHandler* msgHandler);

    // Unregisters a user message
    void ReleaseUserMessage(UINT message);

    // Removes the specified overlay
    void RemoveOverlay(OVERLAY overlay);

    // Forces this window to redraw.
    void Repaint(LPCRECT region);
    void Repaint(const D2D1_RECT_F *region = nullptr);

    // Resizes the window.
    void Resize(float width, float height);
    void Resize(Distance width, Distance height);

    //
    void SetAlwaysOnTop(bool value);

    // Performs an animation.
    void SetAnimation(Distance x, Distance y, Distance width, Distance height, int duration, Easing::Type easing);
    // Like SetPosition(float...): on a top-level window, screen pixels.
    void SetAnimation(float x, float y, float width, float height, int duration, Easing::Type easing);

    // Registers a timer
    UINT_PTR SetCallbackTimer(UINT elapse, MessageHandler* msgHandler);

    // Sends FrameClock::Message() to the handler once per display refresh until StopFrames.
    // Calling it again for the same handler has no effect.
    void RequestFrames(MessageHandler *handler);

    // Stops the frames requested by the handler.
    void StopFrames(MessageHandler *handler);

    // <Prefix>DismissOnClickOutside true (top-level windows; default false): while the
    // window is shown, a mouse button pressed anywhere outside it hides it (with its exit
    // animation). For panels opened from a button. True for a moment after such a
    // dismissal: the press that closed the panel may be on the button that toggles it,
    // and its release must not open the panel again.
    bool WasJustDismissed() const;

    // Set by the state render while this window fades from one state's look to another
    // (TransitionDuration): the window is then repainted on every frame.
    void SetStateTransitioning(bool value) { mStateTransitioning = value; }

    //
    void SetClickThrough(bool value);

    // Sets the message handler for this window.
    void SetMessageHandler(MessageHandler *msgHandler);

    // Captures mouse input.
    void SetMouseCapture(MessageHandler *captureHandler = nullptr);

    // Sets the paragraph alignment of this Window.
    void SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT alignment);

    // Specifies a new parent for this child.
    void SetParent(Window *newParent);

    // Sets the position of this Window, relative to its parent.
    void SetPosition(RECT rect);
    void SetPosition(D2D1_RECT_F rect);
    void SetPosition(float x, float y, float width, float height, LPARAM extra = 0);
    void SetPosition(Distance x, Distance y, Distance width, Distance height, LPARAM extra = 0);

    // Sets the text of this window.
    void SetText(LPCWSTR text);

    // Sets the text alignment of this Window.
    void SetTextAlignment(DWRITE_TEXT_ALIGNMENT alignment);

    // Sets the text offsets for all states.
    void SetTextOffsets(float left, float top, float right, float bottom);

    // Shows this window.
    void Show(int nCmdShow = SW_SHOWNOACTIVATE);

    // Sizes the window to fit the text.
    void SizeToText(int maxWidth, int maxHeight, int minWidth = 0, int minHeight = 0);

    // Forcibly updates the text.
    void UpdateText(bool onlyIfChanged = false);


    // IUnknown
public:
    ULONG WINAPI AddRef();
    HRESULT WINAPI QueryInterface(REFIID riid, void **ppvObject);
    ULONG WINAPI Release();


    // IDropTarget
public:
    HRESULT WINAPI DragEnter(IDataObject *dataObj, DWORD keyState, POINTL point, DWORD *effect) override;
    HRESULT WINAPI DragOver(DWORD keyState, POINTL point, DWORD *effect) override;
    HRESULT WINAPI DragLeave() override;
    HRESULT WINAPI Drop(IDataObject *dataObj, DWORD keyState, POINTL point, DWORD *effect) override;


protected:
    // Paints this window.
    void Paint(bool &inAnimation, D2D1_RECT_F *updateRect);

    // Paints all overlays.
    void PaintOverlays(D2D1_RECT_F *updateRect);

    // Paints all children.
    void PaintChildren(bool &inAnimation, D2D1_RECT_F *updateRect);

    // The render target to draw to.
    // A device context on the module's shared device (Factories::GetDevices). A top-level
    // window owns it and the swap chain it draws to; children use their parent's.
    ID2D1DeviceContext *mRenderTarget;
    struct IDXGISwapChain1 *mSwapChain = nullptr;

    // Binds the swap chain's buffer as the context's target, at the window's scale.
    HRESULT BindSwapChainBuffer();
    // A device was lost: every top-level window of the module drops what it made with it.
    static void HandleDeviceLost();
    static std::unordered_set<Window*> sDeviceWindows;

    // Discards device-dependent stuff.
    void DiscardDeviceResources();

    // (Re)Creates D2D device-dependent stuff.
    HRESULT ReCreateDeviceResources();

private:
    // Called by IParsedText objects when we should update the text.
    static void TextChangeHandler(LPVOID drawable);
    static int sDeferredRepaints;

    // Sends a message to every child window, all the way down the tree.
    void SendToAll(HWND, UINT, WPARAM, LPARAM, LPVOID);

    // Called when the DWM color has changed. Windows should invalidate
    // if appropriate, but not update, in response to this.
    bool UpdateDWMColor(ARGB newColor);

private:
    //
    void Animate();

    // Removes the specified child.
    void RemoveChild(Window* child);

    //
    void ParentLeft();
    void UpdateParentVariables();

protected:
    //
    bool mNeedsUpdate;

    // Paints in a row whose EndDraw asked for a new render target.
    int mPaintFailures = 0;

    // Settings.
    Settings* mSettings;

    //
    D2D1_SIZE_F mSize;
    D2D1_POINT_2F mPosition;

private:
    // Top-level only: the UI scale and the DPI the render target was made for.
    float mScale = 1.0f;
    float mRenderTargetScale = 1.0f;
    // Set by the screen-pixel overloads for the next SetPosition: the target monitor's scale.
    float mPlacementScaleHint = 0.0f;
    // The same for an animation in screen pixels: every step is placed with it.
    float mAnimationScaleHint = 0.0f;
    // The window has been placed once (mScale is the scale of where it is).
    bool mPlaced = false;
    // The last placement came from screen pixels (a module), not from the theme's settings.
    bool mPlacedFromScreen = false;
    bool mMonitorDpiOnly = false;
    // The scale for a top-level rectangle in screen pixels (LSScale or Windows' DPI).
    float ScaleForRect(const RECT &rect) const;
    D2D1_TEXT_ANTIALIAS_MODE EffectiveTextAntialiasMode() const;

    // Layout units of this window's content to physical pixels of its top-level window,
    // rounded outwards (for invalidation).
    RECT ToPhysical(LPCRECT layout) const;
    // Re-evaluates the position from the stored settings (the scale changed).
    void ReapplyScale();

private:
    // The child window the mouse is currently over.
    Window* activeChild;

    // True if we are currently animating.
    bool mAnimating;

    // The easing we are using for the current animation.
    Easing::Type mAnimationEasing;

    // How long, in seconds, the animation should last.
    float mAnimationDuration;

    // If we are currently doing an animation, the position at the start of the animation.
    Rect mAnimationStart;

    // If we are currently doing an animation, how far along we are.
    StopWatch mAnimationClock;

    // If we are currently doing an animation, the position target of the animation.
    Rect mAnimationTarget;

    // Entry (show) animation: fade-in + short slide, one step per display refresh.
    void BeginShowAnimation();
    void StepShowAnimation();
    void EndShowAnimation();
    bool mShowAnimating = false;
    void StepHideAnimation();
    bool mHideAnimating = false;
    bool mHideAnimationAddedLayered = false;
    std::function<void()> mHideDone;
    // How opaque the window is during its entry/exit animation; the shadow follows it.
    float mAnimationOpacity = 1.0f;
    bool mShowAnimationAddedLayered = false;
    StopWatch mShowAnimationClock;

    // Display-refresh ticks (FrameClock). Only the top-level window subscribes; children
    // forward their requests to it.
    void UpdateFrameSubscription();

    // The drop shadow of a top-level window whose state has shadow layers
    // (<Prefix>ShadowPreset, <Prefix>Shadow<N>...). Created on first use.
    std::unique_ptr<ShadowWindow> mShadow;
    void UpdateShadow();
    void OnFrame();
    // A child animated during the last paint, so the next frame must repaint.
    bool mChildAnimating = false;
    bool mStateTransitioning = false;

    // DismissOnClickOutside (see WasJustDismissed).
    bool mDismissOnClickOutside = false;
    ULONGLONG mDismissedAt = 0;
    void WatchForOutsideClicks(bool watch);
    // Handlers that asked for frames with RequestFrames.
    std::set<MessageHandler*> mFrameHandlers;
    bool mFrameSubscribed = false;

    // The children of this Window.
    std::list<Window*> children;

    // The area we draw in.
    D2D1_RECT_F drawingArea;

    // The drawing settings.
    WindowSettings mWindowSettings;

    //
    IStateRender *mStateRender;

    //
    IStateWindowData *mWindowData;

    // If Initalize has been called.
    bool initialized;

    // If the mouse is above the top-level window.
    bool isTrackingMouse;

    // The object which should handle mouse event messages.
    MessageHandler* msgHandler;

    // All current overlays.
    std::list<Overlay*> overlays;

    // The Window which is this windows parent.
    Window *mParent;

    // The current text of this window.
    IParsedText* parsedText;

    // Painters called after children and overlays are painted.
    std::list<IPainter*> postPainters;

    // Painters called before children and overlays are painted.
    std::list<IPainter*> prePainters;

    // Timer ID generator.
    UIDGenerator<UINT_PTR>* timerIDs;

    // Registered timer ID's.
    std::map<UINT_PTR, MessageHandler*> timers;

    // Used by the top-level window to track the mouse.
    TRACKMOUSEEVENT trackMouseStruct;

    // User msg ID generator.
    UIDGenerator<UINT>* userMsgIDs;

    // Registered user messages.
    std::map<UINT, MessageHandler*> userMessages;

    // Whether or not we are visible.
    bool visible;

    // The HWND we are rendering to.
    HWND window;

    // The text we are currently drawing.
    LPCWSTR text;

    // The name of this windows parent, if it uses a Parent setting.
    TCHAR mParentName[64];

    // True if this is a child window.
    bool mIsChild;

    // True if this window should handle all mouse events itself, rather than forwarding them to its children.
    bool mDontForwardMouse;

    // If we are capturing mouse input, the message handler which will receieve it.
    MessageHandler *mCaptureHandler;

    // True when there is a fullscreen window covering this label. Only valid when this is a top level window.
    bool mCoveredByFullscreen;

    //
    std::map<std::wstring, IBrushOwner*> mBrushOwners;

    // All currently active locks.
    std::set<UpdateLock*> mActiveLocks;

public:
    // Registers a part of this window as a drop-region
    void AddDropRegion(LPRECT region, IDropTarget *handler);
    void RemoveDropRegion(LPRECT region, IDropTarget *handler);

private:
    struct DropRegion
    {
        RECT rect;
        IDropTarget *handler;
    };

    std::list<DropRegion> mDropRegions;
};

