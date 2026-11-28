# HiDPI / UI scale Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** A `Scale` setting (`auto` or a fixed percent) that makes everything LiteStep draws scale together, crisp, through Direct2D render-target DPI.

**Architecture:** Top-level `Window`s keep `mPosition`/`mSize` in physical pixels (PX) as today, so module code that places windows from screen coordinates stays right. What changes is the drawing space: a top-level window's render target is created at `96*s` DPI and its `drawingArea` is `mSize / s` in layout units (LU, = theme pixels). Children live in LU. ModuleKit converts at the boundaries: theme pixel values of a top-level rect (`Distance` px term × s), invalidation rects (LU → PX), `WM_PAINT` update rects (PX → LU), mouse coordinates (PX → LU), `GetScreenRect` (LU → PX), animation offsets (× s). Module code that mixes theme pixel constants into screen math multiplies them by the window's scale.

**Tech Stack:** C++17 / MSVC, Direct2D, Win32 per-monitor DPI (`GetDpiForMonitor`, `WM_DPICHANGED`), Python unittest + zig c++.

**Spec:** `docs\superpowers\specs\2026-11-28-hidpi-scale-design.md`

## Global Constraints
- Scale values: `auto` or a percent; clamped to 50-300 %; menu offers auto, 100, 125, 150, 175, 200.
- Precedence: `LSScale` rc line > `HKCU\Software\LiteStepTNG\Scale` (REG_SZ) > `auto`.
- At s = 1.0 every window rect must equal the baseline (`tools\window-snapshot.ps1`, taken before the branch on the same theme).
- A ModuleKit header change → build the whole solution (AGENTS.md §2).
- No synthetic mouse input on the user's desktop; posted messages only.
- Commits: madKoding identity, `Co-Authored-By: Claude Sonnet 5.5 <noreply@anthropic.com>`. Branch `feature/hidpi-scale` from `master`.

## Review Focus
1. A window moved by a module from one monitor to another with a different `auto` scale (taskbar copies, popups opened on a secondary monitor): it must re-scale, not keep the old DPI.
2. Mouse hit-testing in scaled children (popup items, taskbar buttons, tray icons, sliders): clicks land on the item under the cursor at s = 2.
3. Recycle after changing the scale: windows recreated at the new DPI, no stale render targets.
4. Shadow windows (`LSShadow`) and animations (show/hide offsets) at s ≠ 1.
5. s = 1.0 must be byte-for-byte the old geometry (no rounding drift from the new code paths).

---

### Task 1: Scale logic (std-only) with unit tests
**Files:** Create `modules\ModuleKit\ScaleLogic.h/.cpp`, `tools\tests\scale_logic_test.cpp`, `tools\tests\test_scale_logic.py`.
**Produces:** `namespace ScaleLogic { bool ParseScale(const std::wstring&, bool &isAuto, int &percent); float Resolve(const std::wstring &rcValue, const std::wstring &registryValue, unsigned monitorDpi); }` — rc wins if it parses, else registry, else auto; auto = dpi/96 (dpi 0 → 1.0); percent clamped 50-300 → /100. `int ToPhysical(float lu, float s)` rounding rule = `floorf(lu*s + 0.5f)`.
- [ ] RED test (parse "auto"/"AUTO"/" 150 "/"abc"/""; precedence; clamp 10→0.5, 999→3.0; dpi 144 → 1.5) → FAIL (missing file) → implement → GREEN → commit.

### Task 2: ModuleKit scale plumbing
**Files:** Create `modules\ModuleKit\Scale.hpp/.cpp` (`float Scale::ForMonitor(HMONITOR)`, reads `LSScale` rc + registry once per load; `GetDpiForMonitor` through `Utilities\ShellHelper.h`); modify `Window.hpp/.cpp`, `Distance.hpp/.cpp`, `ModuleKit.vcxproj(.filters)`.
**Produces:** `float Window::GetScale() const` (children: their top-level's); `D2D1_SIZE_F Window::GetLayoutSize() const` (top-level: mSize/s; child: mSize); `float Distance::Evaluate(float parentLength, float scale)` (old one-arg = scale 1).
- [ ] Before: baseline snapshot exists (done before the branch).
- [ ] Implement: top-level `SetPosition` evaluates px terms × s (s from `Scale::ForMonitor` of the monitor under the rect's centre; if the evaluated rect lands on a monitor with another scale, evaluate once more with that one); render target DPI = 96*s (recreate on change); `drawingArea` = LU; children's parent size = parent `GetLayoutSize()`; `Repaint(LPCRECT)` top-level branch converts LU→PX (outward rounding); `WM_PAINT` converts the update rect PX→LU; mouse (`WM_MOUSEFIRST..WM_MOUSELAST` except wheel) divides client coords by s at the top level; `GetScreenRect` maps LU→PX; show/hide animation offsets × s; `Hide`, `UpdateDWMColor` regions LU→PX via Repaint helpers; `WM_DPICHANGED` → re-run `SetPosition` with the stored settings.
- [ ] Verify s = 1: build all, deploy, `window-snapshot.ps1` equals the baseline; smoke test passes.
- [ ] Verify s = 2: `LSScale 200` in run-folder `personal.rc`, recycle: tray and bars twice the size (rects), screenshots crisp; posted clicks land (popup item, VWM button); remove the line, recycle, snapshot equals baseline again.
- [ ] Commit.

### Task 3: Shadows, image interpolation
**Files:** `ShadowWindow.cpp`, `ShapeMask.cpp`, `Brush.cpp`/`BrushSettings.cpp`, LiteStep Enhanced `styles.rc` (or the prefixes that use images).
- [ ] Shadow layers: offset/blur/spread × s; mask at PX size with the brush mapping in LU × s.
- [ ] `<Prefix>ImageInterpolation Auto|Linear|Nearest` (default Linear); Auto = nearest when s is whole. LiteStep Enhanced sets Auto.
- [ ] Verify at s = 2 (screenshot: pixel art crisp, shadows hug), s = 1 baseline. Commit.

### Task 4: Module audit
For each file in the spec's audit list: find theme-pixel constants used in screen math and multiply by the window's `GetScale()`; screen-derived values stay PX. Notify (margins, spacing), OSD (`BrightnessBottom`), Popup (offsets when opening next to parent/cursor), StartMenu, SysTray (`MinWidth`, grow step, icon spacing if in screen math), TaskBar (per-monitor copies via `LSSetVariable`: write LU so `Distance` scales them, or PX with the copy's scale; `MinimizedShelf` gap/padding/sizes), TaskSwitcher, Icon (tile layout is child LU → check drag image and rubber band), VWM transition (PX captures), Core `ReserveScreen*` (× primary scale), Tooltip/Balloon/WindowThumbnail (DWM thumbnail rect PX).
- [ ] Each change verified at s = 2 by screenshot/rect; s = 1 baseline unchanged. Commit per module group.

### Task 5: Setting, bang, menu, texts
**Files:** Core (`!LSScale <auto|n>` writes the registry then `!Recycle`; `[Scale]` dynamic text: "Automática"/"150 %"), `config\menus\*` (both variants; `test_config_menus.py`), `lang\*.rc` (`TxtScale`, `TxtScaleAuto`), theme menus that include the settings menu.
- [ ] RED: `test_lang` / `test_config_menus` with the menu lines first → add texts → GREEN. Bang verified by registry read + recycle. Commit.

### Task 6: Icons at physical size
Popup `.icon=` and folder icons, TaskBar window icons, Icon/Core `FileSystemLoader`, TaskSwitcher: request size × s (`SHGetImageList` jumbo / `IShellItemImageFactory` size / `LoadImage` size). Tray icons stay as given.
- [ ] Verify at s = 2 by screenshot (icons crisp), s = 1 unchanged. Commit.

### Task 7: Frames per target DPI
`Frames/WindowFrame.cpp`: geometry and render target use the target window's DPI (`GetDpiForWindow`), not LiteStep's scale.
- [ ] Verify with charmap (smoke test's frame check) at LSScale 200: frame still hugs the caption. Commit.

### Task 8: Docs, full checks, merge
- [ ] AGENTS.md §5 (LU/PX contract, setting), §6 bullet; full solution build, clean clone build, unit tests, smoke; PR to master, CI green, merge.
