# On-screen display for volume and brightness (OSD module)

## Why
LiteStep now runs as the session shell (ShellAppRuntime, no Explorer shell). Since
2026-11-28 Core handles the keyboard's volume and media keys (`MediaControl::HandleAppCommand`),
but Explorer's on-screen volume indicator is gone with Explorer: pressing a volume key
changes the volume with no feedback. The user wants that feedback back, in LiteStep's own
look, and the same for screen brightness.

The user's words: an OSD "sobre el tray, con letras grandes que indiquen estados como
porcentaje de brillo (pantalla) o porcentaje de volumen. Letras blancas, sombreado", and
"seria un nuevo modulo para osd".

## Goals
- A new module `OSD.dll` (`modules\OSD\`), loaded by every theme, styled by each theme.
- A box above the tray (brightness: on the monitor that changed, see "Which monitor") with
  large white text and a text shadow, e.g. `VOLUMEN 58 %`,
  `SILENCIO`, `BRILLO 40 %`. Appears on a change, hides by itself after a short delay;
  a new change while it is visible updates the text and restarts the delay.
- Volume: shown on **any** change of the default playback device's master volume or mute,
  whatever caused it (keyboard keys through Core, the theme's VOLUME slider, Windows' mixer,
  another app).
- Brightness: LiteStep changes it (the user's machine is a desktop with three external
  monitors, which report nothing when their own buttons are used), through bangs bound to
  hotkeys, and shows the OSD.
- Works both as the session shell and on top of Explorer.

## Non-goals
- No OSD for media track changes, caps lock, or other states now (`!OSDShow` leaves room).
- No brightness change from the monitors' own buttons (nothing to listen to).
- No change to Core's key handling.

## Anti-goals
- The shell must never freeze: DDC/CI calls take 50-100 ms each and some monitors hang
  longer; they must not run on litestep's UI thread.
- An idle OSD costs nothing: no timer, no thread polling while hidden (the audio callback and
  a WMI subscription are event-driven).
- On top of Explorer, Explorer shows its own volume OSD. Two OSDs at once would look broken:
  see "Explorer is the shell" below.

## Approaches
- **A. A self-contained `OSD.dll` (chosen).** One ModuleKit window; the module listens to
  the audio endpoint itself (`IAudioEndpointVolumeCallback`), changes and reads brightness on a
  worker thread, and exposes bangs. No coupling to Core.
- B. Core notifies the OSD of volume changes. Rejected: couples two modules, and changes
  that do not go through Core (Windows' mixer, other apps) would show nothing.
- C. Theme labels (nLabel) driven by bangs. Rejected: the user asked for a module, and a
  label cannot listen to the audio endpoint.
The user approved A.

## Design

### Module layout (follow `modules\Notify\` as the template)
- `modules\OSD\OSD.vcxproj` (+ `.filters`, `OSD.rc`, `Version.h`), linking ModuleKit like
  Notify; added to `litestep.sln`. `stdcpp17` like Notify/Core if needed.
- `ModuleEntry.cpp`: `initModuleW` / `quitModule`, `LM_GETREVID`, `LM_REFRESH`, bangs.
- `OsdWindow.{hpp,cpp}`: the box, a `Drawable` with prefix `OSD` (top-level window), text
  through the standard window text settings, so the theme sets font, size, colour,
  `TextShadow*`, background, `ShowAnimation*` / `HideAnimation*`, position and size the usual
  way.
- `VolumeWatcher.{hpp,cpp}`: `IMMNotificationClient` (default device changed) +
  `IAudioEndpointVolumeCallback` on the default render endpoint (`eRender`, `eMultimedia`, as
  Core uses). Callbacks arrive on an audio thread: post a message to the module window with
  the new level (0..100, rounded) and mute flag; never touch windows from the callback.
- `Brightness.{hpp,cpp}`: a worker thread with a request queue (same pattern as Core's media
  queue: mutex + vector). See below.

### What is shown
- Volume: `<OSDVolumeText> <n> %`, or `<OSDMuteText>` when muted.
- Brightness: `<OSDBrightnessText> <n> %`.
- The label texts come from the language files: `TxtVolume` exists; add `TxtMute` and
  `TxtBrightness` to every `lang\*.rc` (same keys everywhere; `tools\tests\test_lang.py`).
  Defaults `OSDVolumeText "$TxtVolume$"` etc. go in `config\texts.rc`, as `nPopupPinText` does.
- Optional level bar: a child part `OSDBar` (prefix `OSDBar`) whose width is the percentage of
  the box's inner width, hidden unless the theme sets `OSDBarHidden false`. Builder's call
  whether to include it in the first version; text alone meets the request.

### Timing
- `OSDDuration` ms visible after the last change (default 1500).
- Shown with the window's `ShowAnimation*`; hidden with `Window::HideAnimated`. A change
  during the exit animation brings it back (cancel / reshow).
- The volume callback fires on every step of a slider drag: update the text in place, do not
  replay the entry animation while visible.
- Do not show the OSD for the initial value read on load.

### Brightness
- Bangs: `!OSDBrightness <+n | -n | n>` (relative or absolute percent), on the monitor under
  the mouse (`MonitorFromPoint(GetCursorPos)`); `!OSDBrightness all <...>` for every monitor
  (builder's call on the exact syntax; keep it simple).
- External monitors: DDC/CI through `dxva2` (`GetPhysicalMonitorsFromHMONITOR`,
  `GetMonitorBrightness`, `SetMonitorBrightness`; min/max from `GetMonitorBrightness`, map to
  0..100). Run on the worker thread; post the resulting percent back to the module window,
  which shows the OSD. Coalesce: if several requests for the same monitor are queued (key
  repeat), apply only the net result.
- Internal panels (laptops): `WmiSetBrightness` / `WmiMonitorBrightness` in `root\wmi`, used
  when DDC/CI reports nothing for that monitor. Also subscribe to
  `WmiMonitorBrightnessEvent` so the laptop's own brightness keys show the OSD. On this
  machine WMI returns "not supported": the subscription must fail quietly.
- A monitor that supports neither: show `<OSDBrightnessText> --` (or nothing; builder's call)
  and log once.
- Hotkeys in `config\hotkeys.rc` (shared by all themes): `*HotKey CTRLALT PAGEUP
  !OSDBrightness +10` and `*HotKey CTRLALT PAGEDOWN !OSDBrightness -10` (nHotKey's names;
  `PGUP`/`PGDN` also work). Ctrl+Alt+PageUp/PageDown: free in the themes and in Windows.

### Explorer is the shell
When `explorer.exe` owns the shell window (`GetShellWindow()`, same check as
`ExplorerIsShell` in `Core\MediaControl.cpp`), Explorer shows its own volume flyout for the
keys. Then the OSD does **not** show volume changes (`OSDVolumeWhenExplorer false` default;
checked on each change). Brightness from the bangs is always shown (Explorer has no part
in it).
*Designer's call:* this suppresses every volume change on top of Explorer, also the slider
and the mixer, for which Explorer shows nothing. Telling key-driven changes apart would need
a keyboard hook or a link to Core (the audio callback carries no source), against approach A.
The user runs LiteStep as the session shell, where every change is shown.

### Which monitor (decided by the user)
- Volume (and `!OSDShow`): above the tray, on the primary monitor, at the theme's `OSDX/OSDY`.
- Brightness: on the monitor whose brightness changed, centred horizontally near its bottom
  edge (`OSDBrightnessBottom` px above that monitor's work-area bottom, default 120). One
  window, moved before it is shown (geometry computed from that monitor's work area, in
  pixels, as TaskBar does for its per-monitor copies: top-level percentages measure against
  the primary monitor). If the monitor that changed is the primary, the same rule applies
  (centred at the bottom), not the tray position.
- `!OSDBrightness all <...>`: shown once, on the monitor under the mouse, with that monitor's
  new value.
- A volume change while a brightness OSD is visible moves the window back to the tray
  position (the newest state wins), and vice versa.

### Position and look (each theme's `osd.rc`)
- Every theme: `LoadModule $LiteStepDir$OSD.dll` in `general.rc` (after Notify) and
  `include "...\osd.rc"` in `theme.rc`, next to `notify.rc`.
- Placed above the tray, right edge on the tray's right edge (the tray grows left, its right
  edge is fixed). LiteStep Enhanced: tray is `MTrayX 100%-204`, `MTrayY 100%-51`; so e.g.
  `OSDX 100%-<w>`, `OSDY 100%-51-<h>-<gap>`. Other themes: same idea from their tray position.
- White text, large (the user said "letras grandes"; ~28-36 px, builder's call per theme
  font), `OSDTextShadowColor` dark, blur ~3. LiteStep Enhanced: keep its pixel-font rules
  (AGENTS.md §4: `hooge 05_55` only at multiples of 8; aliased) or use the clock font at 16/32.
  Background: transparent or a subtle panel, theme's call; the user asked for text + shadow.
- `OSDClickThrough true`, `OSDAlwaysOnTop true`, no shadow window needed
  (`OSDShadowPreset none`) unless the theme wants one.
- *Designer's call:* it shows over fullscreen windows too (games, fullscreen video), as
  Windows' own volume indicator does. ModuleKit's fullscreen handling
  (`Window::FullscreenActivated`, `mCoveredByFullscreen`, `Window.cpp` ~592-620) stacks every
  top-level window behind a fullscreen app, topmost ones included. That only happens to windows
  whose module subscribes to `LM_FULLSCREENACTIVATED` and forwards it (Notify does), and
  `mCoveredByFullscreen` is set nowhere else. So the OSD module simply does **not** subscribe to
  `LM_FULLSCREENACTIVATED` / `DEACTIVATED`: `Window::Show` puts it at the top of the topmost
  band. No ModuleKit change. (Exclusive-mode fullscreen games bypass the desktop compositor and
  show nothing on top, as with Windows' own OSD.)
- *Designer's call:* Prototype-X's tray is at the top edge (`PXTrayY 0`): there the OSD goes
  just **below** the tray, right edge aligned. It may overlap Notify's top-right column for its
  1.5 s; the module knows nothing about Notify.

### Bangs
- `!OSDBrightness ...` (above).
- `!OSDShow "text"`: show any text with the same timing (testing, and other states later).
- `!OSDHide`.

### Testing
- `tools\smoke-test.ps1`: if `OSD.dll` is loaded, `!OSDShow "smoke"` makes a visible
  `OSD` window; it hides after `OSDDuration`.
- Volume: `keybd_event(VK_VOLUME_UP)` then `VK_VOLUME_DOWN` (net zero), check the OSD window
  is visible with the right text; also a change made through `IAudioEndpointVolume` from a
  test process (not through Core).
- Brightness on this machine: `!OSDBrightness +10` then `-10` (net zero); confirm with
  `GetMonitorBrightness` from a test process. Never leave a monitor changed.
- `python -m unittest discover -s tools\tests` (lang keys).
- A clean clone must build (AGENTS.md §2): the new project must be in the solution.

### Docs
- AGENTS.md: §1 repo layout (`OSD/`), §6 a bullet for the module, keys and limits.

## Left to the builder
- Exact sizes, gap and fonts per theme; whether the level bar ships now.
- Bang syntax details for brightness ("all"), and the unsupported-monitor display.
- File split inside the module beyond the parts named above.
