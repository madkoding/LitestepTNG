# LiteStepTNG as a 2026 desktop: roadmap

Date: 2026-11-29. Branch: `feat/modern-shell`.

## Why

The user wants LiteStepTNG to reach what customised desktops look like and do in 2026
(Hyprland with a Quickshell shell on Linux; Seelen UI, GlazeWM / Komorebi with YASB or Zebar
on Windows) and to keep going from there, with one condition: **old configurations keep
working**, so that people can still bring their themes over.

## What "today's level" is

Read from those projects (web search, 2026-11-29) and from what they are known for:

| What a current rice has | LiteStepTNG today |
|---|---|
| Blur / acrylic behind bars, menus, notifications | `BlurBehind` is read and never applied |
| Looks that fade between states (hover, pressed) | A state change is an instant swap |
| Colours taken from the wallpaper | Fixed colours per theme |
| Edit the config, see it at once | Edit, deploy, `!Recycle` by hand |
| Widgets: graphs, calendar, cover art, control centre, notification history | Labels with dynamic text, a launcher, an OSD, notification boxes |
| Tiling, a border on the active window | Floating only; Frames is experimental |
| One-command theme install with downloads, live wallpapers | Install and plan exist; no downloader |

## Goals

1. A theme written today looks and behaves the same after every phase, untouched.
2. Each new look is one or two `.rc` lines a theme author can add to an existing theme.
3. Each phase ships on its own: built, deployed, checked on the running shell.

## Non-goals

- Translating the keys of 2002 modules (`label.dll`, `popup2.dll`). Decided earlier
  (AGENTS.md §5): a classic theme is ported by rewriting it for the nModules.
- Replacing DWM. Windows' compositor owns every window; LiteStep decorates its own windows
  and moves other programs' windows, nothing more.
- A web or Qt UI layer (see Approaches).

## Anti-goals

- A default that changes an existing theme's look.
- A second theme language that makes `.rc` themes second class.
- Effects that cost idle CPU (the 2026-11-28 audit removed an idle paint loop; nothing here
  may bring one back: animations run on `FrameClock` and stop when they end).

## The compatibility rule

- Every new key defaults to "off" or to the old behaviour.
- `SettingsManager` takes the first definition of a key, so a theme that never sets a new key
  gets the module's default.
- Checked per phase with what the repo already has: `tools\rc_effective.py` (the theme
  configures the same), `tools\window-snapshot.ps1` (every window where it was),
  `tools\smoke-test.ps1`, the unit tests.
- One exception, on purpose: `BlurBehind true` starts to work. Only `Windows-nModules` sets
  it, and it sets it because it wants the blur.

## Approaches

**A. Extend the `.rc` keys.** New keys for backdrop, transitions, palette. Full
compatibility, small steps. Limit: no new kinds of widget without C++.

**B. A, then widgets.** The same engine work, then a widget module on top. The first plan
was to script widgets with the V8 in Core. **V8 is switched off in this build**
(`Scripting.cpp`, `InitV8` returns false) and the embedded copy speaks the 2013 API, so that
is not "already there". Instead: declarative widget elements in `.rc` first (graph, meter,
picture from a data source, panel), bound to Core's data functions. A small script engine
(QuickJS-ng: one C library, MIT) is a later step, only if the declarative elements run out.

**C. A web or Qt layer** (WebView2 as Seelen and Zebar do, or QML). Fast to build widgets
in, but it splits themes into two worlds, costs hundreds of MB, and loses what LiteStep is.

**Picked: B, starting with A** (the user said to go on with the recommendation). C is ruled
out by the compatibility condition.

## Phases

### 1. Engine

- **Theme watch.** `LSThemeWatch true` (default false): litestep watches the run folder's
  `.rc` files (`step.rc`, `personal.rc`, `theme-select.rc`, `config\`, `lang\`, the selected
  theme) and recycles 300 ms after the last change. Recycle is the reload: it is what every
  module already survives.
- **Backdrop plumbing.** ModuleKit can ask DWM for a blurred backdrop on a top-level window.

### 2. Looks in `.rc`

- **Backdrop.** `<Prefix>Backdrop none|blur|acrylic` (+ `BackdropTint <colour>`,
  `BackdropCorner none|small|round`). `BlurBehind true` = `Backdrop blur`.
- **State transitions.** `<Prefix>TransitionDuration <ms>` (default 0) cross-fades a window
  from its old state to the new one (hover, pressed, selected), with `TransitionEasing`.
- **Wallpaper palette.** lsapi sets `$WallpaperAccent$`, `$WallpaperDark$`,
  `$WallpaperLight$`, `$WallpaperOnAccent$`… before the theme is read, from the current
  wallpaper; `LSPaletteWatch true` recycles when the wallpaper changes.

### 3. Widgets

- New declarative elements bound to Core data: a history graph, a meter bar, a picture from
  a source (cover art of the playing track).
- Panels: a control centre and a notification history, opened by a bang.

### 4. Windows

- A border window around the active window (colour, width, radius from the theme).
- Optional tiling module: layouts as pure, tested logic; windows moved with the methods VWM
  and Frames already use.

### 5. Ecosystem

- The downloader of `missing` plan items (contract in AGENTS.md §5).
- Animated wallpapers.

Each phase gets its own notes in AGENTS.md when it lands; phases 3 to 5 get their own
design file before they are built.

## Where it stands (2026-11-29, end of the first pass)

Everything below is on the branch `feat/modern-shell`; the details and what was and was not
checked are in AGENTS.md (§5 "Modern looks", §6 Tiling and the video wallpaper, §2 the
downloader).

| Phase | Done | Left |
|---|---|---|
| 1. Engine | Theme watch; backdrop | A reload that does not unload the modules (recycle takes about two seconds) |
| 2. Looks | Backdrop blur / acrylic, state transitions, four easings, wallpaper colours; the theme Aurora | Blur that follows a window's own outline (cut corners); gradients and borders that animate |
| 3. Widgets | Meters (bar, graph, ring), month view, panels that close on a click outside, a notification history, Aurora's control centre and notification centre | Cover art of the playing track; other months in the month view; a history that survives a reload; a script engine |
| 4. Windows | A border around the active window; tiling with five layouts, rules and bangs | Tiling tried with real programs; animated moves; per-desktop layouts with nVWM |
| 5. Ecosystem | `fetch-theme.ps1`; a video wallpaper in a session shell | A real https download and a manifest with real urls; video behind Explorer's icons and on every monitor |

## Calls made without asking

- Recycle-on-save instead of a true in-place reload: far smaller, and safe.
- The backdrop uses the accent policy of `SetWindowCompositionAttribute` (undocumented,
  used by most Windows customisation tools): the documented `DWMWA_SYSTEMBACKDROP_TYPE`
  wants a framed window, and LiteStep's are bare `WS_POPUP`s. If the call is missing or
  fails, the window is drawn as before.
- Declarative widgets before any script engine.
- The downloader is a tool (`tools\fetch-theme.ps1`), not a module: it runs between the plan
  and the switch, as the other theme tools do.
- A new theme, Aurora, shows the new looks; the four older themes were left exactly as they
  were.
- The video wallpaper only where LiteStep paints the desktop (a session shell).
