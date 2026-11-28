# HiDPI support and a UI scale setting

## Why
LiteStep draws everything 1:1 in physical pixels. `litestep.exe` declares itself per-monitor DPI
aware (`litestep.vcxproj`: `PerMonitorHighDPIAware`), so Windows does not enlarge it, and
ModuleKit creates every Direct2D render target at a fixed 96 DPI (`Window.cpp`,
`CreateHwndRenderTarget`). On a laptop with Windows' scale at 150 % every bar, menu, font and the
OSD come out at the 100 % size: too small. The user wants both:
1. LiteStep to look right on other people's HiDPI screens (Windows at 125-200 %; the installer
   ships to them), and
2. to enlarge it on their own monitors, which are at 100 % (3440x1440 primary, two 900x1600).

## Goals
- A setting **Scale**: `Automática` (follow Windows' scale of the monitor each window is on) or a
  fixed percentage (`100 125 150 175 200`) that replaces Windows' value on every monitor. The user
  chose this over a multiplier on top of Windows' scale.
- Everything LiteStep draws scales together, so a theme designed at 100 % keeps its proportions:
  positions, sizes, fonts, images (incl. 9-slice edges), text offsets, corner radii, outlines,
  text shadows, window shadows (`ShadowWindow`), animation offsets, popups, tray, taskbar,
  notifications, OSD, desktop icons, frames, minimized thumbnails, task switcher, VWM transition.
- Changed from the popup menu (a `Escala` submenu), applied at once (recycle), remembered in
  `HKCU\Software\LiteStepTNG\Scale` (like `MediaPlayer`). An `LSScale auto|<percent>` line in
  `personal.rc` overrides the menu's choice (designer's call: offered to the user, near-free).
- With `Automática`, a window that ends up on a monitor with another scale re-lays itself out.

## Non-goals
- Crisp pixel art at non-integer scales. LiteStep Enhanced's images and its pixel font
  (`hooge 05_55`, crisp only at multiples of 8 px) will look soft at 125/150/175 %; at 200 % they
  are crisp (nearest-neighbour, see "Exceptions and picture quality"). Accepted and said in the
  docs, not prevented (designer's call, shown to the user).
- Crisp tray icons above Windows' own scale (programs give one icon at the system DPI).
- Scaling other programs' windows, Windows' own UI, or the wallpaper.
- Free-form percentages from the menu (the rc line accepts any value 50-300).

## Anti-goals
- A blurry LiteStep: the scale must be done by Direct2D at the target resolution, not by Windows
  stretching a bitmap (rejected approach C).
- Anything left unscaled next to scaled things (a 100 % tray inside a 150 % bar). Every module that
  computes screen positions itself is in scope (audit list below).
- Breaking the current look at 100 %: at scale 1.0 every window must be pixel-identical to today.

## Approaches
- **A. Scale in the Direct2D render target (chosen).** Each top-level window gets a scale `s`
  (Windows' DPI of its monitor / 96, or the fixed value). Its render target is created at
  `96*s` DPI, so everything drawn inside it, children included (children draw into their
  top-level's target), is in device-independent units equal to today's theme pixels and Direct2D
  enlarges it. ModuleKit converts between theme units and physical pixels for the window rect and
  mouse input.
- B. Multiply every pixel value when the theme is read. Rejected: hundreds of reads across modules,
  not every number is a length, per-monitor scale would need re-reading the theme per window.
- C. Let Windows stretch LiteStep (DPI-unaware). Rejected: blurry, and no fixed percentage.
The user approved A.

## Design

### Units (the contract)
- **Layout units (LU)**: what themes write and what ModuleKit stores for a window's content,
  children positions and sizes. At scale 1.0, 1 LU = 1 physical pixel (today).
- **Physical pixels (PX)**: the HWND rect, `GetWindowRect`, the work area, the cursor, other
  programs' windows.
- `Distance` evaluates a top-level window's `X/Y/Width/Height` as
  `percent * monitor_px + pixels * s` (the commented-out "dips" term in `Distance.cpp` is this).
  Children: unchanged, in LU against the parent's size in LU.
- `Window` keeps `mSize`/`mPosition` in LU (children) and exposes for top-level windows:
  - `float GetScale() const`
  - `D2D1_SIZE_F GetSize()` stays LU; new `RECT GetScreenRect()` (exists: verify it returns PX)
  - new `void SetScreenRect(const RECT &px)` / `MoveScreen(int x, int y)` for module code that
    computes positions from the screen (cursor, work area, other windows). Existing
    `SetPosition(float...)`/`Move(float...)` on a top-level window keep meaning LU, scaled.
  - mouse messages: `WM_*BUTTON*`, `WM_MOUSEMOVE`, wheel, `WM_NCHITTEST` coordinates divided by
    `s` before child routing / hit tests.
- Shadows (`ShadowWindow`, `ShapeMask`): mask at the window's PX size; preset offsets, blur and
  spread multiplied by `s`.

### Exceptions and picture quality (designer's calls)
- **Frames follows the covered window, not LiteStep's scale.** Its bar must sit exactly over
  another program's native caption (31 px normal / 23 px maximized at 100 %, in PX at that
  window's DPI) and line up with its resize borders. Frames uses the DPI of the target window's
  monitor (`GetDpiForWindow` on the target) for its geometry and render target, whatever the
  LiteStep scale is. A fixed LiteStep scale above Windows' would otherwise make the frame larger
  than the caption and cover the program's content.
- **Icons are loaded at their drawn size in PX** (theme size × `s`), not stretched: Popup
  `.icon=` / folder items, Icon/Core `FileSystemLoader` (thumbnails and icons), TaskBar window
  icons, task switcher. When a window's scale changes they are reloaded. Exception: **tray icons**
  come from other programs at the system DPI and cannot be requested larger; above Windows' scale
  they are upscaled (accepted).
- **Pixel-art pictures:** a per-window image setting `<Prefix>ImageInterpolation Auto|Linear|
  Nearest` (default `Linear`, today's look). `Auto` = nearest-neighbour when `s` is a whole number
  (200 %), linear otherwise. LiteStep Enhanced sets `Auto` on its image brushes (in `styles.rc` or
  its top-level prefixes); Glass, Prototype-X and Windows-nModules keep `Linear`. `Brush.cpp` sets
  the bitmap brush interpolation; `ShapeMask` follows it, since it copies the brush's mapping.
  This is what makes "crisp at 200 %" true for LiteStep Enhanced.

### Where the scale comes from
- A single function in ModuleKit (shared by all modules), e.g. `Scale::ForMonitor(HMONITOR)`:
  `LSScale` rc value if set; else the registry value; else `auto`. `auto` =
  `GetDpiForMonitor(MDT_EFFECTIVE_DPI) / 96` (already declared in `Utilities\ShellHelper.h`).
  Fixed = percent / 100, clamped to 0.5-3.0.
- The pure part (parse `auto|<n>`, precedence rc > registry > auto, clamp) is std-only and unit
  tested with `zig c++`, like `OsdLogic` / `ModuleResolver`.
- A top-level window takes the scale of the monitor under its centre when it is positioned. On
  `WM_DPICHANGED` (auto only) or when a move puts it on another monitor, it recreates its render
  target at the new DPI and re-evaluates its rect. Fixed scale: identical on all monitors.

### Changing it
- Core gets `!LSScale <auto|percent>`: writes the registry, then `!Recycle`.
- Menu: `config\menus\` gets a `Escala` submenu (both the `*Popup` and `*PopupStartMenu`
  variants; `test_config_menus.py` keeps them equal) with `Automática` and the five percentages,
  placed in each theme's settings/config menu. Texts `TxtScale`, `TxtScaleAuto` in every
  `lang\*.rc`. The current value is shown (e.g. an info row `[Scale]` from a Core dynamic text
  function, or a mark; builder's call within what nPopup supports).

### Module audit (screen-coordinate code to convert to PX-aware calls)
From a grep for cursor / work area / monitor / window-rect use:
Notify (column layout), OSD (MonitorBottom placement, tray placement), Popup (`Popup.cpp`,
`CommandItem.cpp`: opening at the cursor / next to the parent item, outside-click hook), StartMenu,
SysTray (`Tray.cpp` grow/shrink, `TrayIcon.cpp` `GetScreenRect` for `Shell_NotifyIconGetRect`
and the v4 callback coordinates), TaskBar (`ModuleEntry.cpp` per-monitor copies written with
`LSSetVariable` in pixels: must write LU or PX consistently with the new `Distance` rule;
`MinimizedShelf.cpp`; `TaskButton.cpp`; `WindowManager.cpp` `GetMinRect`), TaskSwitcher,
Icon (`Tile*.cpp`, drag image, rubber band), Frames (`WindowFrame.cpp` follows other windows: PX),
VWM (`Transition.cpp` captures PX), Panels, Wallpaper (`DesktopBackground.cpp` already handles
`WM_DPICHANGED`), ModuleKit `Tooltip.cpp`, `Balloon.cpp`, `WindowThumbnail.cpp` (DWM thumbnail
rects are PX), Core (`ReserveScreen*` work-area reservation: theme values are LU, multiply by the
primary monitor's scale).

### Testing
- Unit: the scale resolution logic and `Distance` evaluation with a scale (std-only parts).
- At scale 1.0 nothing may change: compare window rects of every LiteStep top-level window
  (class, title, rect) before and after the branch, same theme; and screenshots of the bars.
- Smoke (`tools\smoke-test.ps1`): with a fixed scale of 200 set for the run (personal.rc line or
  registry, restored afterwards), a known theme window (e.g. the tray) is twice its 100 % size;
  the OSD and a notification test box appear at twice their size; clicks still land (hit-test via
  posted mouse messages to a scaled popup item).
- Manual on this machine: switch the menu to 125/150/200 % and back; screenshots of bars, menus,
  tray, notifications, OSD. Windows' own per-monitor scale cannot be changed without the user, so
  `auto` with a non-100 % monitor is checked by the user (or by temporarily setting one secondary
  monitor to 125 % in Windows' settings, with their OK).

### Docs
AGENTS.md: the unit contract (LU vs PX) in §5, the setting and menu, the per-module notes in §6.

## Left to the builder
- How the current value is marked in the menu.
- Exact API names, as long as the LU/PX contract above holds.
- Order of the module audit (suggested: ModuleKit core + shadows, then bars/tray/taskbar of the
  active theme, then popups, notifications/OSD, icons, the rest).
