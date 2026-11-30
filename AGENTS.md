# AGENTS.md — LiteStepTNG

Context guide for AI agents (and humans) working on this repo. Read this first so you
don't re-derive what previous sessions already learned.

---

## 1. What this project is

LiteStepTNG is a modern x64 port/evolution of the classic **LiteStep** Windows shell
replacement, written in **C++14/17** with **Direct2D/DirectWrite** rendering. It runs on
top of Explorer, which stays the Windows shell (§3); the old mode that replaced
`explorer.exe` was removed on 2026-11-26.

- **Language/stack:** C++ (MSVC), Direct2D/DirectWrite, Win32, C++/WinRT (for media),
  V8 embedded in the Core module (JS scripting), TagLib (media metadata).
- **Build system:** MSBuild / Visual Studio 2022, `litestep.sln`, configuration
  `Release|x64` (also Debug).
- **UI framework:** the **nModules** suite — a set of module DLLs (`nLabel`, `nTaskbar`,
  `nTray`, `Popup/nPopup`, `StartMenu`, `Clock`, `Core`, etc.) that share a static lib
  **`ModuleKit`** linked into every module.

### Repo layout
```
litestep/          core shell executable (litestep.exe), themev2 engine
lsapi/             LiteStep API headers/defines (lsapi.h, lsapidefines.h)
modules/           the nModules module DLLs (see list below)
  ModuleKit/       shared static lib: Window, WindowSettings, bangs, MonitorInfo...
  Core/            nCore: dynamic text functions ([Time],[CPU],[NowPlaying]...), V8
  CoreCom/         thin client to talk to Core
  TaskBar/         nTaskbar: task buttons
  SysTray/         nTray: notification area
  Popup/           nPopup: popup menus (InfoItem, FolderItem, CommandItem, SeparatorItem)
  StartMenu/       start-menu popup variant (reuses Popup's item classes)
  Label/ Clock/    nLabel / clock labels
  HotKey/ VWM/ Icon/ Panels/ Wallpaper/ MediaInfo/ Calendar/ TaskSwitcher/
  Tiling/          nTiling: a border around the active window, optional tiling
  Update/          nUpdate: announces a new release and installs it (§6)
  External/        third-party (v8, etc.)
  Notify/          nNotify: Windows notifications as boxes on the desktop
  OSD/             nOSD: volume and brightness on-screen display
  Launcher/        nLauncher: type to find and start a program (Win+Space)
  Frames/          nFrames: skinned frames around other programs' windows (experimental)
  Utilities/       headers shared by modules (WindowActivation.h: forcing the foreground)
utility/           logger etc.
bin/Release_x64/   build output (DLLs + litestep.exe)
step.rc            the loader: includes theme-select.rc, the optional personal.rc, then
                   themes\<ThemeName>\theme.rc
theme-select.rc    ThemeName "<folder in themes\>"
personal.rc.example  template for personal.rc (see "Personal content" in §2)
themes/<Name>/     one folder per theme: theme.rc lists the theme's area files (source of
                   truth; deployed to the run folder by tools\deploy.ps1 — see §2 and §5)
config/            look-free pieces themes include: menus\ (programs, Windows settings,
                   capture, session, media), hotkeys.rc, media-players.rc, module-map.rc
                   (classic module names -> nModules; see §5)
tools/             deploy.ps1, smoke-test.ps1, switch-theme.ps1, install-theme.ps1, fetch-theme.ps1, theme-plan.ps1
                   (common.ps1 finds the run folder), rc_effective.py (what a theme configures;
                   see §5), tests\ (python -m unittest)
```

---

## 2. Build & deploy

**The repo is built in place, but the shell runs from a separate "run folder".** Building
does not update the running shell — the build has to be deployed there. The repo does not
know where that folder is: the scripts in `tools\` take `-LiteStepDir`, else the
`LITESTEP_DIR` environment variable, else the folder of the litestep.exe that is running.

### Build (PowerShell, from the repo root)
```powershell
# MSBuild.exe of Visual Studio 2022 (or its Build Tools); use its full path if it is not on PATH
msbuild litestep.sln /p:Configuration=Release /p:Platform=x64 /m /verbosity:minimal /nologo
# Output lands in bin\Release_x64\
```
- A change in **`ModuleKit`** (static lib) requires rebuilding **every** module that links
  it — build the whole solution, don't just build one module.
- Check for real errors with: `... 2>&1 | Select-String ': error|fatal error|error C'`.

### Deploy to the runtime
```powershell
.\tools\deploy.ps1                    # every built binary + the installed themes, then restart
.\tools\deploy.ps1 -Modules Core,VWM  # only those DLLs
.\tools\deploy.ps1 -ThemesOnly
```
It stops litestep (its DLLs are locked while it runs), copies, and starts it again.
Only themes already installed in the target are updated (`-Themes <name>` adds one).

**The repo is the source of the themes.** Edit `themes\<Name>\theme.rc` here and deploy;
do not edit the deployed copy in the run folder (older sessions did, and then copied it back).
Deploy also rewrites the plan (see below) of every theme installed in the run folder, since
the modules may have changed; a plan that fails is only a warning.

### Install a theme that is not in the repo (since 2026-11-27)
```powershell
.\tools\install-theme.ps1 <folder | file.zip> [-Force] [-LiteStepDir <run folder>]
.\tools\switch-theme.ps1 "<Name>"     # selects it and restarts; -NoRestart to only select
```
- `install-theme.ps1` checks the theme (a `theme.rc` at the root of the theme folder, no zip
  entry that escapes the extraction folder, the name not installed yet, ignoring case, unless
  `-Force`), copies it to `<run folder>\themes\<Name>`, writes its plan and prints it. It does
  not select the theme and does not restart LiteStep. A zip is extracted under `%TEMP%`
  first; only a checked theme reaches the run folder. Exit code 0 = installed, 1 = refused.
- `<Name>` is the folder name, because `step.rc` builds the theme's paths from it: a folder
  keeps its name; a zip with one top-level folder is unwrapped to it; a zip with `theme.rc` at
  its root takes the `name` of its `theme.json`, else the zip's file name. A manifest `name`
  that differs from the folder is only a warning. `-Force` keeps the installed folder's
  spelling, so `theme-select.rc` and the plan file still match it.
- `switch-theme.ps1` builds, writes and prints the plan before it rewrites
  `theme-select.rc`. Missing modules or fonts are reported but do not stop the switch: the
  shell runs without them.
- The plan is `<run folder>\plans\<Theme>.json`, one per theme (a shared file would keep only
  the last theme deployed). Format, statuses and the downloader's contract are in §5
  "Theme installation".
- Installing and switching download nothing by themselves. A classic theme's `*NetLoadModule`
  lines used to fetch modules from a mirror that no longer exists; now they go through the
  module map (§5) and what is still missing is reported.
- **`tools\fetch-theme.ps1 "<Name>" [-Fonts] [-Recycle]`** (since 2026-11-29) is the downloader:
  it reads the plan and fetches the `missing` items that carry a `url`;
  `switch-theme.ps1 "<Name>" -Fetch [-Fonts]` runs it between the plan and the switch. https only
  (`-AllowInsecure` adds http and file, for a mirror or a test); nothing is installed without a
  `sha256` that the download matches; a module is a 64-bit DLL or a zip holding exactly one
  `<name>.dll` (only that entry is taken out, through a stream); a font is a .ttf / .otf / .ttc
  or a zip of them, installed for the user only with `-Fonts` (copied to
  `%LOCALAPPDATA%\Microsoft\Windows\Fonts` and registered under HKCU); nothing that exists is
  overwritten; a download stays under `%TEMP%` until it has passed every check. The plan now
  carries `sha256` for fonts too (`requires.fonts[].sha256` in the manifest). Exit code 1 when
  an item was refused. `test_fetch_theme.py` covers it with `file:` urls and a scratch font
  folder (`-FontDir`); **a real https download and a real font registration were not run.**

### Personal content stays out of the repo
Nothing that belongs to one person or one computer goes into tracked files: no user names,
no absolute paths of an install, no lists of someone's programs. Such things live in the
run folder, which the deploy script never overwrites:
- `personal.rc` — plain settings that override the theme. `step.rc` includes it before the
  theme and the first definition of a key wins (`SettingsManager::_FindLine`); a missing
  file is skipped silently. `*` lines (menus, hotkeys) add to the theme's, they do not
  replace them, so a personal menu cannot be done this way.
- `games\` — shortcuts shown under JUEGOS (`!PopupFolder:"$LiteStepDir$games"`).
- `favorites\` — shortcuts shown under FAVORITOS, managed from the menu.

In a theme, use `$LiteStepDir$`, `$ThemeName$`, `$USERNAME$` and `%LOCALAPPDATA%`-style
paths instead of literal ones.

### Package and CI
`.\tools\package.ps1 -Version <v>` stages a build plus the themes into `dist\stage`. The themes
are the folders under `themes\` whose `theme.json` has `mode` `overlay` (or no `mode`), in
ordinal name order; a folder without `theme.json` is skipped with a warning, a `theme.json`
that is not valid JSON stops the build, and `original-2002\` / `drafts\` inside a theme are
left out (robocopy `/XD`). Since 2026-11-27 this replaces a hard-coded list; today it
yields the two themes in the repo, LiteStep Enhanced and Aurora (since 2026-11-29). The script still fails when `theme-select.rc` selects a
theme that does not ship. It produces `dist\LiteStepTNG-<v>-x64.zip` and, with Inno Setup 6
installed, `dist\LiteStepTNG-<v>-x64-setup.exe` (`installer\LiteStepTNG.iss` only packs the
staged folder — the list of what ships lives in the script). The installer is per user
(no admin), installs to `%LOCALAPPDATA%\Programs\LiteStepTNG`, optionally adds the `Run`
value, and on Windows 11 (when `ShellAppRuntime.exe` exists) offers an unticked task that
makes LiteStep this user's shell (HKCU Winlogon `Shell`, as `set-shell.ps1` writes; since
2026-11-27). The task shows ticked when that value already names this copy; updating with it
cleared, or uninstalling, deletes the value only if it still names this copy, so a shell the
user picked since is kept. It never overwrites
`theme-select.rc`, and stops only the LiteStep running from its own folder (`!Quit`
first, so Explorer's taskbar comes back; kill as a last resort).
**Installing over a running LiteStep** (since 2026-11-30): LiteStep is **not** stopped before the
copy. As the session's shell, Windows starts it again about a second after it exits (Winlogon's
`AutoRestartShell`, 1 by default): the 0.26.6 installer stopped it first, the old litestep.exe
came back, loaded every module, and the silent setup found its files in use ("The existing file
appears to be in use", then "Defaulting to Abort"; the user saw it). Now `PrepareToInstall` moves
the folder's `.exe` / `.dll` files (not `unins*`) into `.update-old\<time>\` — Windows lets a
running program's files be renamed, not overwritten — so the new files go in under free names
while the old LiteStep keeps running from the moved ones. At `ssPostInstall` every litestep.exe
whose path is under the folder (moved or not) is asked to quit, killed after 8 s, and
`.update-old` is deleted; anything Windows restarts after that is the new version. If the
install fails, `DeinitializeSetup` moves the files back (Setup has rolled back its own) and the
running LiteStep is never touched. `[UninstallDelete]` removes a leftover `.update-old`.
**Update mode** (`/LSUPDATE=1`, what nUpdate runs, silently; since 2026-11-29): LiteStep is
stopped with `!Quit keepshell` (a session shell keeps its ShellAppRuntime host instead of being
handed to Explorer), the shell value is never removed, and LiteStep runs again: when the user's
Winlogon `Shell` names this copy the setup waits up to 10 s for Windows to restart it (starting
one too would restart LiteStep twice: a manual start replaces the running one), else, or if
nothing came, it starts it itself. `/LSRESPAWNWAIT=<s>` sets that wait (for the manual test).
`/DTestBuild` (ISCC) builds the setup with another AppId and name, so a test install never takes
a real one's registration or Start menu entry.
`package.ps1` also writes `version.txt` into the package (`version=`, and `repo=` from
`-RepoUrl`) and `dist\SHA256SUMS.txt` (sha256sum format, the zip and the setup), which the
release publishes with the rest of `dist\`.

`.github\workflows\build.yml` (GitHub Actions, `windows-2022`) builds Release x64 and runs
that script on every push to `master` and every pull request, keeping the two files as
an artifact; pushing a tag `v<version>` publishes them as a GitHub release, and installed
copies (0.26.6 on) are offered it by nUpdate (§6).

**A clean clone must build.** The working tree here hides missing pieces (old binaries
in `bin\` are reused): `TagLib` was not in the solution and nobody noticed until a fresh
clone failed to link `MediaInfo`. To check before touching the build: `git clone` into a
scratch folder and build there.

### Test
The tools and the module resolver have unit tests: `python -m unittest discover -s tools\tests`
(the plan, install and switch scripts, `rc_effective.py`, the language files, the config
menus, and the std-only logic files compiled with g++ or `zig c++`:
`litestep\ModuleResolver.cpp`, the OSD, launcher and scale logic, and, through the shared
helper `tools	ests\cxx_logic.py`, `litestep\ThemeWatchLogic.cpp`, `lsapi\PaletteLogic.cpp`,
`Label\MeterLogic.cpp` and `CalendarLogic.cpp`, `Tiling\TilingLogic.cpp`,
`Wallpaper\VideoLogic.cpp`, `Notify\HistoryLogic.cpp`, `Label\TilesLogic.cpp`,
`Update\UpdateLogic.cpp`). A clean clone of the branch built
(22 binaries) on 2026-11-29, with the new `Tiling` project in the solution. The shell itself
has none: `.\tools\smoke-test.ps1` drives the running shell through its
bangs and inspects the resulting windows (modules loaded, notifications — only test boxes: `!NotifyClear test` — window frames,
sending a window to another desktop); `-IncludeDesktopSwitch` also switches desktops and
back, which moves the user's windows away for a couple of seconds. `-IncludeLauncher` also opens the program launcher, which takes the keyboard for a moment. Exit code = failed checks.

---

## 3. Runtime architecture (IMPORTANT — changed 2026-11-21 and 2026-11-26)

**Two modes, chosen by who owns the shell window when litestep starts.**
- **On top of Explorer** (the default, and the setup of this machine): Explorer is the shell,
  litestep is a program started from the `Run` key. Everything below is about this mode
  unless it says otherwise.
- **Session shell** (since 2026-11-26, `tools\set-shell.ps1 LiteStep`): litestep is the
  Winlogon shell and Explorer does not run. See "Session shell" below.
```
HKCU\Software\Microsoft\Windows NT\CurrentVersion\Winlogon\Shell   (no value; the HKLM default explorer.exe applies)
HKCU\Software\Microsoft\Windows\CurrentVersion\Run\LiteStep = "<run folder>\litestep.exe"
```
The earlier setup (litestep as the Winlogon shell, explorer not running) was abandoned
because too much of Windows depends on Explorer's immersive shell: UWP apps (Settings,
Calculator), `ms-settings:` links, media-key routing, native virtual desktops. See §8 for
what was tried. On 2026-11-26 the code for it was removed: the start-up prompt, closing
and restarting Explorer, `SetShellWindow`, the Winlogon prompt, `StartupRunner` (the Run
keys and Startup folder, which Explorer runs), `ExplorerService`, the logon sound, the
recovery menu's "Start Explorer as shell", the `LSOverlayMode` / `LSSetAsShell` /
`LSNoShellWarning` / `LSNoStartup` settings, the `Desk.dll` module and the themes that
needed it (`Windows11-Dark` was the same as Glass; `Windows-nModules` was ported).
`-nostartup`, `-startup`, `-explorer` and `-closeexplorer` are still accepted and ignored;
`-overlay` now means `-autostart` (see "Session shell"), so old `Run` values keep working. The tray service stays: it is
what gives nTray the icons. In safe mode litestep exits at once.

### Session shell (ShellAppRuntime)
The old shell mode failed because nothing provided Explorer's *immersive shell*: Store
apps started but their `ApplicationFrameHost` window stayed cloaked (§8). Windows 11 ships
`ShellAppRuntime.exe` (and `CustomShellHost.exe`), the hosts it uses for kiosk shells. On
2026-11-26, with Explorer closed, starting `ShellAppRuntime.exe` made it the owner of the
shell window, and Calculator and Settings opened and showed (activated through
`IApplicationActivationManager`; with no host at all, activation failed with 0x80040900).
How litestep uses it (`litestep.cpp`):
- `GetShellWindow()` is null at start-up => litestep is the session's shell. It starts
  `LSShellHost` (default `%WINDIR%\System32\ShellAppRuntime.exe`, `""` = none) before
  anything else and waits up to 10 s for it to own the shell window. litestep never calls
  `SetShellWindow`: the shell window must be the host's.
- The Run keys are run by ShellAppRuntime itself (about 40 s after sign-in, seen on the
  first real sign-in; it ignores Explorer's `StartupHasBeenRun` marker), so litestep does
  not run them: a `StartupRunner` tried on 2026-11-26 started them a second time.
  ShellAppRuntime also starts the `Run\LiteStep` entry: a litestep started with
  `-autostart` (or the older `-overlay`) exits when another one is running, instead of
  replacing it as a manual start does. The installer writes `-autostart`.
- nWallpaper paints the desktop (`DesktopBackground.cpp`, window class
  `LSDesktopBackground`) only when no window holds a `SHELLDLL_DefView`. ShellAppRuntime
  creates a `Progman` of its own, so "is there a Progman" is the wrong test. The window
  stays at the bottom and runs `DesktopRightClick` / `DesktopMiddleClick`; `OnDesktop`
  windows (ModuleKit) go right above it.
- `!Quit` (or `LR_EXPLORER`) stops the host and starts explorer.exe, which then becomes the
  shell. Sign-out and shut-down do not. Windows then starts the Winlogon shell again
  (`userinit` launched a new litestep one second later, seen 2026-11-27), which finds
  Explorer's shell window and runs on top of it: in this mode `!Quit` turns the session
  into the usual "Explorer + LiteStep on top" rather than closing LiteStep.
- A litestep restarted inside such a session (deploy, crash) is still the session's shell:
  it finds `LSShellHost` owning the shell window (`_FindRunningShellHost`) and keeps a
  handle to it for `!Quit`. Before that fix, a restarted litestep would have quit to a
  session with no UI.
- Tested without signing out (close Explorer gracefully with message 0x5B4 to its
  `Shell_TrayWnd`, so Windows does not restart it; then start litestep): host started,
  background painted, Calculator shown, `!Quit` handed the session back. A real sign-in
  worked ("funciona perfecto como shell", the user, 2026-11-26) apart from the Run entry
  restarting litestep, fixed above. Not checked one by one: `ms-settings:` links, toasts,
  media keys, Explorer folder windows.

Consequences:
- **Restart litestep with:** `Stop-Process -Name litestep -Force`, then
  `Start-Process <run folder>\litestep.exe`. Nothing respawns it.
- `litestep.exe !Bang args` (via `Start-Process ... -ArgumentList '!Bang args'`, so the
  command line starts with `!` unquoted) reaches the running instance in this mode and
  is the way to test bangs without touching the mouse.
- **Explorer's taskbar is hidden by nCore, by default in every theme** (`HideExplorerTaskbar
  false` in a theme keeps it; before 2026-11-23 the default was the other way round and
  Glass and Prototype-X showed Windows' taskbar): a
  1 s timer re-hides `Shell_TrayWnd` / `Shell_SecondaryTrayWnd`, and they are shown again
  when Core unloads. If litestep is killed or crashes the taskbar stays hidden until
  litestep (or Explorer) is restarted.
- **Work area:** `ReserveScreenTop` / `Bottom` / `Left` / `Right` (px, primary monitor;
  all zero = the whole monitor, so the strip Explorer keeps for its hidden taskbar is not
  left empty). Each theme reserves what its own bars need. Core
  writes `SPI_SETWORKAREA` **without** `SPIF_SENDCHANGE` and re-checks every second.
  Broadcasting the change makes Explorer recompute its own value immediately (a fight
  litestep loses). AppBars are not usable: `SHAppBarMessage` is answered by litestep's own
  `Shell_TrayWnd` (tray service) and crashed in `shcore.dll`.
- **Explorer's desktop view must stay Explorer's.** The removed `Desk.dll` took Explorer's
  `SHELLDLL_DefView` (the window that paints the wallpaper and the icons) and re-parented
  it into its own window; killing litestep destroyed it, leaving a flat grey desktop until
  explorer.exe restarted (2026-11-23). Nothing may re-parent that window again. Check with:
  does a top-level window (normally `Progman`) have a `SHELLDLL_DefView` child?
- **Desktop clicks:** the desktop is Explorer's. `DesktopRightClick <bang>` /
  `DesktopMiddleClick <bang>` (nHotKey, low-level mouse hook) run a bang for clicks on
  Explorer's desktop; SHIFT+click passes through to Explorer.
- **Fullscreen detection:** `litestep/FullscreenMonitor.cpp` ignores cloaked windows and
  the shell desktop (`Progman`, `WorkerW`, `GetShellWindow()`). Without that, focusing
  Explorer's desktop counted as a fullscreen app and every module dropped behind it —
  this is what made overlay mode look broken in earlier sessions.
- **Popups** call `SetForegroundWindow` (with an `AttachThreadInput` fallback) when shown,
  but closing on an outside click does not rely on activation (the user reported popups
  staying open with that alone): while a root popup is open, `Popup.cpp` installs a
  `WH_MOUSE_LL` hook and posts `WM_ACTIVATE(WA_INACTIVE, -1)` to the root for any button
  press that lands outside the module's popup windows.

### Verification workflow (no human in the loop)
There is no on-screen console; verify visually with screenshots. Pattern used throughout:
```powershell
# full-screen grab of the primary monitor
Add-Type -AssemblyName System.Windows.Forms,System.Drawing
$pb=[System.Windows.Forms.Screen]::PrimaryScreen.Bounds
$bmp=New-Object System.Drawing.Bitmap $pb.Width,$pb.Height
$g=[System.Drawing.Graphics]::FromImage($bmp); $g.CopyFromScreen(0,0,0,0,$bmp.Size); $g.Dispose()
$bmp.Save("$scratch\full.png")
```
A `crop.ps1` helper in the session scratchpad crops+scales a region for inspection. To
open menus for inspection, synthesize mouse clicks via `user32!SetCursorPos` + `mouse_event`
(the MENU button is the `MMenuHit` label; `!PopupContext` on left-click).

### Logging
Release builds compile out most logging; `litestep.log` is usually absent. For deep
debugging, instrument with a temporary file-logger (printf-style) and **remove the
scaffolding after** — see the taskbar fix in §6 for the method that worked.

---

## 4. The active theme: "LiteStep Enhanced" (port of the classic theme of that name)

Goal of the ongoing work: port Norman Kaczmarek's 2002 "LiteStep Enhanced" theme to this
build, matching the original theme's preview screenshot (1024×768; not part of the repo).

- **The theme is called "LiteStep Enhanced"; do not use any other name for it** (the user
  asked twice). Earlier sessions called the port by the original's internal `ThemeName`;
  the folder was renamed on 2026-11-23, and the work branch that carried the old name is gone
  (the repo has only `master`).
  All that is left of the old name is the `MM` prefix of the theme's variables and
  `original-2002\Theme.rc`, the author's untouched file. `theme.rc` builds its paths from
  `$ThemeName$`, so the folder name is the only place the name lives. In the repo the port
  shares `themes\LiteStep Enhanced\` with the 2002 original's files, whose `Theme.rc` is kept
  under `original-2002\` (its `Theme.rc`, Config, icons and the 69 .bmp images); an earlier,
  image-less port attempt is kept as `drafts\first-port.rc`. Neither is deployed.
- Deployed theme files: **`<run folder>\themes\LiteStep Enhanced\`** (`theme.rc` + area files, `images\`, `sounds\`; see §5 "Theme files").
- Selected via `theme-select.rc` in the run folder → `ThemeName "LiteStep Enhanced"`, included by
  `step.rc`. Aurora is switchable the same way. (Glass, Prototype-X and Windows-nModules
  were deleted on 2026-11-29 at the user's request; older notes below still name them.)
- Loader chain: `step.rc` → `theme-select.rc` (`ThemeName "X"`) → `themes\X\theme.rc`.

### Layout (matches the preview)
- **Start panel** (since 2026-11-29, `startmenu.rc`): the **MENU** button opens `MStartPanel`
  on a left click (the user asked for it in place of the list): search, the pinned programs
  of `favorites\` as a grid (`<Label>Tiles`, §6), Documents / Downloads / Settings, and a
  footer with the LiteStep menu (`!PopupContext`, also on a right click on the bar or the
  desktop), lock and the power menu. Skin: `popupframe.png` in `Edges` as the menus use it
  (the white header box shows the user's name), `quickbox.png` bars (style `MMStartItem`,
  which also hides the panel), names in the pixel font in capitals (`TilesUppercase`). A right
  click on MENU still opens the classic `!PopupStartMenu`.
- **Top bar:** clock+date (`MClockTime`/`MClockDate`), virtual desktops, **MENU** button
  (`MMenuHit`), username strip (`MUser`, injektion3.png; no text since 2026-11-26), now-playing
  (`MNowPlaying`, green, live), media controls (prev/play/stop/next on `injektion2.png`),
  TRACK/VOLUME. Left panel = `injektion.png`, right panel = `injektion2.png`.
- **Popup menu** (`*Popup` via `!PopupContext`): dark left rail with icons, beveled title,
  **purple uppercase text (`#FF814090`)**, separators, folder submenu ☐ box, selection
  highlight, red power icon, and a live **date/time box** at the bottom.
- **Bottom:** tasks (`MTasks` = `nTaskbar`, full width), **lslnkmenu** category bar
  (OFFICE/GRAPHIC/MULTIMEDIA/INTERNET/TOOLS — image buttons that open `!PopupLnk*`),
  systray (`MTray` = `nTray`, bottom-right on `systray.png`).

### Key theme features implemented
- **Global UPPERCASE option:** `TextUppercase true` in theme.rc → honored in ModuleKit
  (see §6). The theme also uses the authentic font **`hooge 05_55`** (`MMFont`), installed
  on the machine by the user.
- **Live now-playing** from Windows media sessions (GSMTC) — see §6.
- **Live date/time inside the popup** via `!Info "FECHA:  [Time('%d . %m . %Y')]"` etc.
  (popup InfoItems already evaluate dynamic text — `PopupSettings.cpp` sets
  `infoDefaults.evaluateText = true`).
- **Folder submenu box:** `popupfolder.png` / `popupfolderhover.png` = base item images
  with a small square drawn in the fixed right edge; assigned only to folder items with
  `MMMenuFolderItemImageEdgesRight 16` + `MMMenuFolderItemTextOffsetRight 22`.
- **Popup skin = original pieces, do not "notch" them:** the popup *window* brush is
  `popupframe.png` (popuptop + popupnorm + popupbottom stacked, 178×54) in `Edges` mode
  (`ImageEdgesTop/Bottom 18`, `Left 64`, `Right 20`) with `MMMenuPaddingTop/Bottom 18`, so
  every popup (submenus and content popups like `!PopupThemes` too) gets the header and the
  cut-corner footer with no code. Items use the untouched `popupnorm`/`popupselect`
  (originals also kept as `.bak`; a rejected notched variant is in `*.png.notched`),
  separators use `popupseperator.png` at 18px, InfoItems are plain centered `popupnorm` rows.
  Folder items set the `Open` state image too, so the parent stays highlighted.
- **Pixel font rules (`hooge 05_55`):** it is designed for size 8 — use `FontSize 8` (16 for
  the clock), never 10 (renders 6.25px caps, blurry). Every top-level window that shows text
  sets `<Prefix>TextAntiAliasMode Aliased`, otherwise centered text lands on half pixels.
  Text colours sampled from the preview: popup `#FF40084A`, username `#FF500058` (on the
  `injektion3.png` strip, which is the `MUser` background), clock white.
- **Clock drop shadow:** the engine has stroke but no text shadow, so `MClockTimeSh` /
  `MClockDateSh` are black twin overlay labels offset +1,+1, listed *before* the white ones
  in `*MBarLeftOverlayLabel`. `MNowPlaying` is an overlay child of `MBarRight`, placed inside
  the dark box of `injektion2.png` (x 238..387, y 0..16).
- Classic magenta (`FF00FF`) skin regions were converted to alpha transparency across the
  PNG set; `popuptop2.png` keeps transparent notched corners.

---

## 5. nModules concepts you need (theme.rc authoring)

- **Image brushes:** `<Prefix>BrushType Image`, `<Prefix>Image "path"`,
  `<Prefix>ImageScalingMode Stretch|Tile|Edges`. For 9-slice use `Edges` +
  `<Prefix>ImageEdgesLeft/Top/Right/Bottom` (the edge px stay fixed, the center stretches).
  `Hover`/`Active` variants exist (`<Prefix>HoverImage`, ...).
- **Overlay labels:** `*<Parent>OverlayLabel child1 child2` creates child labels. The
  children must be defined contiguously after the parent and must **NOT** have their own
  `*nLabel` line (that double-creates them in `gAllLabels` and breaks z-order/visibility).
- **Dynamic text:** functions like `[Time('%H:%M:%S')]`, `[CPU]`, `[Memory]`,
  `[NowPlaying]` are registered in Core and re-evaluated via `DynamicTextChangeNotification`
  from Core's `WM_TIMER` (every 1000 ms). Only windows whose `evaluateText` is true parse
  them (labels/clock/popup-info default true).
- **Icons on menu items:** `.icon="file,index"` (uses `ExtractIcon`; works for exe/dll/ico).
  Parsed as the first token of a `*Popup`/`*PopupStartMenu`/`*nLabel`-menu line.
- **Encoding:** write `theme.rc` as **UTF-8 without BOM**. Do **not** use
  `Set-Content -Encoding ASCII` (it corrupts accents, e.g. `Configuración`). Use:
  `[System.IO.File]::WriteAllText($f,$t,(New-Object System.Text.UTF8Encoding($false)))`
  — or just the `Edit`/`Write` tools, which are safe.

### Shadows (since 2026-11-27)
- **Window shadows** (menus, notifications, bars, any top-level window):
  `<Prefix>ShadowPreset none|subtle|classic|win11|macos|material|raytraced|panel|dock|pill|tray`
  and per layer `<Prefix>Shadow<N>OffsetX|OffsetY|Blur|Spread|Opacity|Color|Enabled`, in px
  (a layer key changes layer N of the preset). `ModuleKit/ShadowWindow.cpp` draws them in a
  second window (class `LSShadow`: layered, click-through, kept right below its window,
  same topmost band): a window can only paint inside its own rectangle, so the old code,
  which drew scaled copies of the shape inside the window, never showed. The shape is the
  state's rounded rectangle, or, when the background is a picture, the picture's alpha laid
  out at the window's size exactly as `Brush` draws it (`ModuleKit/ShapeMask.cpp`: Stretch,
  Tile, Center, Fit, Fill and Edges, copying `Brush::ComputeEdgeData`'s mapping, where the
  middle of an Edges picture is scaled by the whole width), so LiteStep Enhanced's cut corners
  and diagonal panel edges cast a matching shadow (the user asked for it: a plain rectangle
  under them looked wrong). Spread grows a picture mask with a max filter. The shape is cut
  out of the shadow (as CSS does), so translucent windows do not show their own shadow.
  Check a shape by giving it `Shadow1Color #FFFF0000`, `Opacity 1`, `Blur 2`, `Spread 4` in
  personal.rc: a red outline that must hug the drawing. `OnDesktop` windows skip `LSShadow`
  windows when stacking.
- **Text shadow** (any window): `<Prefix>TextShadowColor` (default none),
  `TextShadowOffsetX|Y` (1), `TextShadowBlur` (px, 2; 0 = crisp copy).
- **Desktop icon picture**: `<Icons>IconImageShadowColor|OffsetX|OffsetY|Blur`.
- Text and picture shadows use Direct2D's shadow effect (`ModuleKit/DropShadow.cpp`), which
  needs an `ID2D1DeviceContext`: the D2D factory is created as `ID2D1Factory1`
  (`Factories.cpp`); with the 1.0 factory the render targets did not give one.
- Each theme keeps its shadows in `shadows.rc`, included last. The user found the first
  values too faint, then a wide spread "unnatural" (a grown shape reads as a glow): the
  presets are now two layers without spread, a soft key shadow below and a short contact
  shadow (2026-11-27).
- The shadow follows the window's entry and exit animations: `Window` keeps
  `mAnimationOpacity` and the shadow window takes it as its constant alpha
  (`UpdateLayeredWindow` without a bitmap); it used to wait hidden until the animation
  ended and then pop in.
- `Settings::GetLine` returns false when the value comes from a style (`Group`) although it
  fills the buffer: check the buffer, not the result (that hid every shadow set on a style).

### UI scale / HiDPI (since 2026-11-28)
Spec and plan: `docs\superpowers\specs\2026-11-28-hidpi-scale-design.md`,
`docs\superpowers\plans\2026-11-28-hidpi-scale.md`.
- **Setting:** the menu's *Escala* submenu (`config\menus\scale.rc`, next to Themes in every
  theme) runs Core's `!LSScale auto|<percent>`, which writes `HKCU\Software\LiteStepTNG\Scale`
  (REG_SZ) and recycles. `LSScale` in an rc file (personal.rc) overrides it. `auto` = Windows'
  scale of each window's monitor; a percent (clamped 50-300) replaces it on every monitor.
  `[Scale]` shows the current value. `ModuleKit\ScaleLogic` is the std-only rule (tested by
  `test_scale_logic.py`), `ModuleKit\Scale` reads rc / registry / `GetDpiForMonitor`.
- **Units (the contract):** themes are written in *layout units* (LU) = physical pixels at
  100 %. A top-level `Window` keeps `GetSize`/`GetPosition` and its HWND in **physical
  pixels**; its render target is created at `96 * scale` DPI, so its content — children,
  text, images, `drawingArea`, mouse coordinates given to handlers — is in LU and Direct2D
  scales it. `GetScale()` and `GetLayoutSize()` (content size in LU) are what module code uses.
  - A top-level rect from the theme (`Distance`): pixel terms × the scale of the monitor it
    lands on; percentages still measure the primary monitor.
  - `SetPosition(float...)`, `Move(float...)`, `SetAnimation(float...)` on a top-level window
    take **screen pixels** (module code places windows from the cursor, the work area, other
    windows); the `Distance` overloads take theme units.
  - Module code that adds theme pixels (margins, gaps, offsets, sizes) to screen coordinates
    multiplies them by the scale (`Scale::ForRect` of the monitor involved, or `GetScale()`);
    code that lays out children from its window's size uses `GetLayoutSize()`, never
    `GetSize()` (at 200 % the desktop icons were placed off their window that way).
  - Frames uses `UseMonitorDpiOnly()`: it covers other programs' title bars, so it follows
    Windows' scale only, not LSScale.
- **Pictures:** `ImageInterpolation Linear|Nearest|Auto` (a plain theme-wide line, or per
  prefix); `Auto` = nearest-neighbour at whole scales ≥ 2, and at fractional scales (125-175 %)
  "sharp bilinear": `Brush` enlarges the picture by the next whole number with
  nearest-neighbour, as a bitmap of that many times the DPI (same size in layout units), and
  Direct2D only shrinks it. LiteStep Enhanced sets `Auto`. (Plain linear enlargement smeared
  its pixel art at 150 %; the user reported it.)
- **Overlays / icons** (`Overlay.cpp`) are resampled by WIC to their size in **screen pixels**
  and made at the render target's DPI, so Direct2D draws them 1:1 (they used to be resampled to
  their layout size and then stretched). Enlarging by a fraction goes nearest to a whole
  multiple first, then Fant down. `Window::AddOverlay(HICON)` first asks
  `CopyImage(..., LR_COPYFROMRESOURCE)` for the icon at the drawn size (tray icons, 16 px, came
  out blurry at 150 %). Desktop icons are requested at their size × scale.
- **Text:** `TextAntiAliasMode Aliased` (pixel fonts) becomes Grayscale at a fractional scale
  (`Window::EffectiveTextAntialiasMode`): a pixel font at 1.5 × its size has uneven strokes.
- **Theme step:** `LSScaleStep <percent>` snaps the scale to a multiple of it
  (`ScaleLogic::Snap`, ties go up, never below one step). LiteStep Enhanced sets 50: the user
  found 150 % and 200 % good and 125 % / 175 % "horrible" (at 1.25 every fourth pixel of the art
  doubles and 9-slice pieces fall on quarter pixels), so 125 → 150 and 175 → 200 there. The
  other themes have no step. `[Scale]` shows the effective value, and "[LSScale]" when an rc
  line overrides the menu.
- **Mixed-scale monitors** (laptop at 150 % + monitor at 100 %): a rect in layout units can fit
  monitors of two scales, so `Window::SetPosition` takes the first *self-consistent* scale
  (`ScaleLogic::SelfConsistent`): the target monitor's scale for a placement in screen pixels
  (a hint set by the float overloads and `SetAnimation(float...)`), then where the window
  already is, the primary, every monitor. Taskbar copies are placed in screen pixels on their
  monitor. A scale change discards the device resources. To try it without changing Windows'
  display settings: `HKCU\Software\LiteStepTNG  ScaleTestDpi = "\\.\DISPLAY3=144"` (auto mode
  only; device names from `Screen.AllScreens`), `!Recycle`, then delete the value. Checked
  2026-11-28 with the right monitor at 144: only its taskbar copy changed (26 → 39 px high, on
  its monitor); every other window equal to the baseline.
- **Checks:** `tools\window-snapshot.ps1` lists every LiteStep window rect; at 100 % it must
  equal a snapshot taken before a change. To try a scale without the menu:
  `litestep.exe "!LSScale 200"`, then `!LSScale auto` (both recycle). Verified 2026-11-28:
  100 % identical to the pre-branch baseline; 150 % and 200 %: bars, tray, taskbar copies,
  popups, notifications, OSD, desktop icons scaled and placed, smoke test passing at 200 %,
  a posted click landing on the scaled tray icon; mixed scales through `ScaleTestDpi` (above).
  Moving across monitors of different scales (right monitor really at 125 %): Frames, whose bar
  follows another program's window, went 31 -> 38 px high when `charmap` was moved there and
  back to 31 on the primary. A fixed LSScale (150 %) ignored the Windows change, as it should.
  LiteStep's own bars cannot be dragged; moved from another process with `SetWindowPos` they get
  no `WM_DPICHANGED` (per-monitor v1 awareness only sends it for user moves) and keep their
  scale until LiteStep places them again (a theme-placed bar refuses the move).
- **Windows' scale changes at run time** (`WM_DPICHANGED`, also what a window gets when dragged
  to a monitor of another scale): `Window` re-reads the scale settings (`Scale::Reload`) and
  lays out again. A window placed from the theme re-evaluates its settings; a window a module
  placed in screen pixels keeps its rectangle at the new scale and gets
  `Window::WM_SCALECHANGE`, so the module places it again by its own rules (taskbar copies:
  `RequestTaskbarRebuild`; the tray: `Tray::ComputeTargets` from the theme geometry it kept,
  then `Relayout`). Checked by sending `WM_DPICHANGED` with `SendMessageTimeout` together with
  `ScaleTestDpi`: the right taskbar copy went 26 -> 39 px and back, the top bar 48 -> 72, the
  tray 212x25 -> 318x38, all back to the baseline. **`PostMessage(WM_DPICHANGED)` from another
  process fails with error 1159 (ERROR_MESSAGE_SYNC_ONLY)**: its lParam is a pointer, so it
  must be sent; an earlier test that posted it silently delivered nothing.
  **Verified with a real Windows scale change** (2026-11-28, with the user's OK): the right
  monitor set to 125 % through `DisplayConfigSetDeviceInfo` (undocumented type -4,
  `DISPLAYCONFIG_SOURCE_DPI_SCALE_SET`; relative to the recommended scale, and a current value
  below the minimum means "the recommended one": here +1 = 125 %, and the original value, -2,
  restored it). With LiteStep on auto and no recycle, `GetDpiForMonitor` read 120 and only that
  monitor's taskbar copy changed (26 -> 39 px: 125 % snapped to 150 % by LSScaleStep 50); the
  process survived; back at 96 every rect matched the start. Read DPIs from a per-monitor aware
  thread (`SetThreadDpiAwarenessContext(-4)`): an unaware PowerShell always sees 96.

### Modern looks: backdrop, transitions, wallpaper colours, widgets (since 2026-11-29)
Roadmap and reasons: `docs\superpowers\specs\2026-11-29-modern-shell-roadmap.md`. The user wants
LiteStepTNG at the level of 2026 customised desktops (Hyprland + Quickshell, Seelen UI) **without
breaking existing configurations**: every key below defaults to off or to the old behaviour, and
the four older themes are untouched (their `rc_effective.py` dumps are equal before and after).
The theme that uses all of it is **Aurora** (`themes\Aurora`, built from the former Glass): floating
islands 8 px from the edges, each its own window. Since 2026-11-30 only at the bottom (the user
found the top bar redundant): start, tasks as icons only, a tray that grows left from a fixed
right edge, the bell, the clock; its own desktop icons (`icons.rc`, Icon.dll), because the ones
Windows draws do not follow LiteStep's UI scale.
- **Backdrop** (`ModuleKit\Backdrop.cpp`; top-level windows): `<Prefix>Backdrop none|blur|acrylic`,
  `BackdropTint <colour>` (acrylic only), `BackdropCorner none|small|round` (DWM rounds the
  window: 4 / 8 px; pair it with `CornerRadiusX/Y` of the same size so the shadow matches).
  `BlurBehind true`, read and never applied before, now means `Backdrop blur` (only
  the deleted Windows-nModules set it). It is DWM's accent policy (`user32!SetWindowCompositionAttribute`,
  undocumented but what Windows' own flyouts use): the documented `DWMWA_SYSTEMBACKDROP_TYPE`
  wants a framed window and ModuleKit's are bare `WS_POPUP`s. The blur covers the window's whole
  rectangle, so a window with cut corners or a picture with transparent parts shows blur there
  too: it is for rectangular and rounded windows. A window shows its backdrop where it draws
  with alpha below 255: the theme's background colour decides how much.
- **State transitions** (`ModuleKit\StateRender.hpp`): `<Prefix>TransitionDuration <ms>` (default
  0) and `TransitionEasing` (default `EaseOut`) fade a window from the look of the state it
  leaves to the look of the one it enters (hover, pressed, active, selected). Read at the prefix
  of the element that has the states (`TaskbarMainButtonTransitionDuration`,
  `MenuStyleItemTransitionDuration`). It is a true mix, old x (1 - t) + new x t, added inside a
  layer of opacity 0.999 (Direct2D turns a layer of opacity 1 into a plain clip, and the sum
  must not be made over the parent's drawing). The first version drew the new look over the old
  one, each at its share: two looks that are the same then dimmed in the middle of the fade
  (a translucent background let more through, text lost a quarter). Found by sampling a pixel of
  a test label whose pressed look equalled its base look; that is the check to repeat. A fade
  turned back half way continues from where it is.
- **Easings** (`Easing.cpp`): `EaseOut`, `EaseInOut`, `EaseOutExpo`, `EaseOutBack` next to
  `Linear`, `Cubic`, `Sine`.
- **Wallpaper colours** (`lsapi\WallpaperPalette.cpp`, logic in `PaletteLogic.cpp`): before the
  configuration is read, lsapi sets `$WallpaperAccent$`, `$WallpaperAccentLight$`,
  `$WallpaperAccentDark$`, `$WallpaperDark$`, `$WallpaperLight$`, `$WallpaperOnAccent$`,
  `$WallpaperAverage$` (`#FFRRGGBB`) and `$WallpaperIsDark$` (`true`/`false`). The accent is the
  hue that carries most colour in a 64x64 reduction of the picture (each pixel votes with the
  strength of its colour, greys do not vote), brought into a usable range; a picture with no
  colour gives a grey. Make them translucent with `SetAlpha($WallpaperDark$,150)` (no spaces: a
  `$Var$` expands to its first token). The result is cached in `HKCU\Software\LiteStepTNG\Palette`
  under the wallpaper's path, size and time, so a recycle does not read the picture again.
  `LSPaletteWatch true` recycles 700 ms after Windows announces a wallpaper change, if the
  wallpaper really is another one (so a theme that sets its own wallpaper on load does not loop).
  lsapi does not link the library with the WIC GUIDs: they are written out in the file.
- **Theme watch** (`litestep\ThemeWatcher.cpp`, rule in `ThemeWatchLogic.cpp`): `LSThemeWatch true`
  (put it in personal.rc while working on a theme) recycles `LSThemeWatchDelay` ms (300) after an
  `.rc` file the shell reads is saved in the run folder: anything outside `themes\`, or inside
  the selected theme. Other themes, pictures, plans and editors' temporary files do not count.
  Measured: 2.2 s from the save to the new windows. Its recycle skips the "Recycle has been
  paused" box that SHIFT brings up (SHIFT is down while typing a capital).
- **Meters in a label** (`Label\Meter.cpp`, `MeterLogic.cpp`): `<Label>Meter "[CPU]"` draws any
  text nCore can evaluate to a number as `MeterStyle Bar|Graph|Ring`; keys in the header of
  `Meter.hpp` (`MeterMin/Max`, `MeterColor`, `MeterBackColor`, `MeterFillColor`, `MeterX/Y/Width/
  Height`, `MeterThickness`, `MeterCornerRadius`, `MeterDirection`, `MeterSamples`,
  `MeterInterval`). Drawn above the label's background and under its text, so one label shows
  `"CPU [CPU]%"` over its own graph. New number sources in Core: `[Volume]`, `[TrackPosition]`.
- **Month view in a label** (`Label\MonthView.cpp`, `CalendarLogic.cpp`): `<Label>Calendar true`
  draws the current month, today on a disc; weekday names and first day of the week from
  `$Language$`, else Windows' regional format. Keys in the header of `MonthView.hpp`. No
  navigation to other months yet. (The `Calendar` module in `modules\Calendar` is still an
  empty skeleton; this does not use it.)
- **Panels**: a hidden top-level label with overlay children, opened with
  `!nLabelToggle <label>`. `<Prefix>DismissOnClickOutside true` (ModuleKit, any top-level window)
  hides it, with its exit animation, on a mouse press outside it: one `WH_MOUSE_LL` hook per
  module, installed only while such a window is shown. The press that closes the panel may be
  on the button that toggles it, so `Show` and `Toggle` do nothing for 400 ms after such a
  dismissal. Aurora's `ControlCenter` (`widgets.rc`, opened from the clock island): month,
  volume slider with a filled track, CPU / RAM / GPU rings, music.
- **A grid of shortcuts in a label** (`Label\Tiles.cpp`, `TilesLogic.cpp`; 2026-11-29):
  `<Label>Tiles "<folder>"` draws the `.lnk` / `.url` / `.appref-ms` files of a folder as icons
  with their names, in name order (without " - Shortcut" and its translations); a click opens
  one (`LSExecuteEx`, then `TilesLaunchCommand`). Keys in the header of `Tiles.hpp`. Icons come
  from the system image list (extra large, jumbo only above 48 px: a program with small icons
  only comes out of the jumbo list as a 32 px icon in a corner, so such an icon (nothing
  visible outside its top-left 48 px) falls back to the extra large one; at 200 % every tile
  asks for more than 48 px) and are the label's overlays,
  so such a label has no overlays of its own. The folder is looked at every two seconds
  (its time changes when a shortcut is added or removed). Aurora's **start panel**
  (`startmenu.rc`, left click on the start button; right click = the classic
  `!PopupStartMenu`) shows `$LiteStepDir$favorites` this way, under a search field that opens
  the launcher, with Documents / Downloads / Settings, the user's name, lock and the power
  menu (`!PopupPower`, not a one-click shutdown). Every item hides the panel through the style
  `AuroraStartItem`, whose `On` line adds to each member's. Texts `TxtPinned`, `TxtDocuments`,
  `TxtDownloads`, `TxtNoPinned`. Checked on screen with ten pinned programs; **not checked**:
  a click on a tile, the hover, a folder change while it is open, the empty text.
- **Notification history** (`Notify\ModuleEntry.cpp`, `HistoryLogic.cpp`): nNotify keeps the
  last `NotifyHistorySize` (20) notifications that arrived, newest first, in memory (gone on a
  recycle), and gives them as texts: `[NotifyHistory('1', 'title')]` (fields `app`, `title`,
  `text`, `time`; `'2'` is the one before), `[NotifyCount]`; `!NotifyHistoryClear`. A theme
  builds its own list from labels: Aurora's `NotifyCenter` (four rows above the bell island next to the clock).
  Rows past the last notification are blank. `!NotifyTest` boxes count too.
- **Two arguments of a text function need a space after the comma**: `[F('a', 'b')]`.
  `Core\ParsedText.cpp` rejects `[F('a','b')]` and the label then shows the text as written
  (seen with the first version of the notification centre). Arguments are always in single
  quotes.
- **`!<module>Show|Hide|Toggle` take the first token as the window's name.** They used to look up
  the raw argument text, which never matched a name with a trailing space or quotes (as it
  arrives from a command line): `!nLabelHide TopBar` did nothing while `!nLabelSetText` worked.
  `Hide` and `Toggle` now use the window's exit animation when it has one.
- **Style names**: Aurora's styles are `AuroraIsland`, `AuroraIconButton`, `AuroraUiText`,
  `AuroraPanel`, `AuroraInnerText`, `AuroraGraph`, `AuroraRing`, `AuroraChip`; none is a prefix
  of another (the rule in "Theme files").
- **Checked on the running shell** (2026-11-29, session shell): blur and acrylic on test labels
  and on Aurora's islands, menu, notification; the fade by pixel samples; the palette following
  a test wallpaper and back; the control centre on screen, closed by the user's own click; the
  theme watch with saves of the selected theme, another theme and a picture. **Not checked**:
  hover fades with a real mouse (a posted `WM_MOUSEMOVE` is followed at once by a mouse-leave,
  so hover cannot be held without the cursor; pressed can, with a posted `WM_LBUTTONDOWN`);
  the backdrop on Windows 10; Aurora at a UI scale above 100 %, on top of Explorer, and its
  taskbar copies on the other monitors; `LSPaletteWatch` with a slideshow wallpaper.

### Theme files (layout since 2026-11-25)
- `theme.rc` is a header plus `include` lines; each area has its own file of ~50–150 lines
  (`general.rc`, `styles.rc`, `bar-*.rc`, `popups.rc` = menu skin, `menus.rc`, `notify.rc`…).
- **Order rule.** Plain settings: the FIRST definition wins (`SettingsManager::_FindLine`), so
  `personal.rc` (included by `step.rc` first) overrides everything and a theme value must come
  before a shared default it wants to override. Star lines (`*Popup`, `*HotKey`…), `LoadModule`
  and `<Prefix>On` / `<Prefix>Hide` are read line by line: file order is item order.
- **Styles.** `<Label>Group <Style>`: the label takes every key of the style it does not set
  (`Settings.cpp`; child prefixes follow: `PGroup S` makes `PItemX` fall back to `SItemX`).
  `<Prefix>On` lines of a style ADD to every member's handlers. The engine reads `Group` only
  at the exact prefix a module builds; the checker cannot know those prefixes and tries every
  split of a name, so keep style names from being a prefix of one another (`MMText` vs
  `MMTextCenter`) or it reports names that do not exist.
- **`config\`** is shared and repo-owned (mirrored by deploy, packaged). Menu pieces come in
  two variants (`apps.rc` for `*Popup`, `apps-startmenu.rc` for `*PopupStartMenu`):
  star keys cannot be built from variables and `include` does not work inside a
  `Prefix { }` block. `tools\tests\test_config_menus.py` keeps the variants equal. Icons are
  the theme's: `.icon="$IconExplorer$"` etc. A `$Var$` expands to the FIRST TOKEN of its value
  with the outer quotes removed (`GetTokenW` in `VarExpansionEx`), so quote any value with
  spaces (`IconApp "C:\Program Files\App\app.exe,0"`); unquoted it becomes `C:\Program`.
  A bare key or `""` expands to nothing: no icon.
- **Personal menus** cannot be added through `personal.rc`: it is read before the theme's
  `*Popup !New` lines, and a root-level `*Popup` line that is not `!New` is dropped;
  `*PopupStartMenu` lines there land at the top of the start menu.
- **Check every theme edit** with `tools\rc_effective.py`: dump before, edit, dump after, diff.
  ```
  python tools\rc_effective.py dump --root . --theme "LiteStep Enhanced" > before.txt
  python tools\rc_effective.py diff before.txt after.txt --ignore-new <newstyleprefix>
  ```
  It models includes, first-wins, `Prefix { }` blocks with `@`, star lines, `$Var$` at read
  time (first token, unquoted) and `Group` chains; it refuses `if` blocks and files that are
  not UTF-8. "Equal" means the theme configures exactly the same — check that both dumps are
  not nearly empty (a wrong theme name makes every include miss on both sides).
  `python -m unittest discover -s tools\tests` runs its tests and the config-menu check.

### Theme installation: module map, manifest, plan (since 2026-11-27)
Spec: `docs\superpowers\specs\2026-11-26-theme-install-design.md`. The user wants a theme
that names classic modules to load the nModules instead, and room for a later module that
downloads what a theme still needs. The resolver in litestep is the source of truth; the
manifest and the plan only describe and report.
- **Module map.** `config\module-map.rc` holds `*ModuleAlias <classic-name> <Target>` lines
  (target = DLL name without `.dll`, a folder of `modules\`): `label`, `lsslider` -> Label;
  `popup`, `popup2`, `lslnkmenu` -> Popup; `taskbar`, `taskbar3` -> TaskBar; `vtray` ->
  SysTray; `ckvwm` -> VWM; `shortcut`, `shortcut2`, `jdesk` -> Icon. No alias may target
  `Desk` (§3); `test_module_map.py` checks that, that every target has a project under
  `modules\`, and that no name appears twice. `geekamp`, `lsxcommand`, `textedit` have no
  nModule and are reported missing.
- **First line wins.** `step.rc` includes the map right after `personal.rc`, and the first
  `*ModuleAlias` for a name wins, so a line in `personal.rc` overrides the map;
  `*ModuleAlias popup2 popup2` keeps the original. A theme's own `*ModuleAlias` lines come
  after the map, so they only add names the map lacks. The repo owns the map: deploy and the
  installer overwrite it.
- **Name normalisation** (the same in `ModuleResolver.cpp` and `theme-plan.ps1`, pinned by
  `tools\tests\fixtures\module-names.txt`): file name only (up to the last `\`, `/` or `$`),
  lower case, no `.dll`, no trailing `-` + text that starts with a digit: `label-1.99` ->
  `label`, `textedit-2.4l-13` -> `textedit`, `ls-mute` stays. `taskbar3` and `popup2` have no
  dash, so the map lists both spellings.
- **Resolution** of one module line: no alias -> loaded as written. The line already names
  the target (its file name equals the target and its folder is none, the run folder or a
  `$Variable$`, as in `$LiteStepDir$Popup.dll`) -> as written, so the repo's themes load
  exactly as before. Else `<run folder>\<Target>.dll` exists -> that is loaded ("nModules
  win", even when the original DLL is present). Else the original exists -> the original is
  loaded and logged (fallback: a preference, not a ban). Else the line is skipped and logged.
  A name with no folder (`label-1.99`) stands for `<run folder>\label-1.99.dll` when checking
  whether the original exists. An unmapped `LoadModule` line is passed to `LoadLibrary`
  exactly as written, as before; an unmapped `*NetLoadModule` / `*NetInstallModule` name is
  expanded that way (`ModuleResolver::ResolveNet`: `LoadLibrary` does not add `.dll` to a
  name with a dot) and skipped and logged when the file is not there, so `geekamp-1.9.7`
  never reaches the loader's modal "Could not locate module". Two lines that stand for the
  same file (`LoadModule Label` and `*NetLoadModule label-1.99`; compared by the expanded
  full path, `ModuleManager::_LocationKey`) load it once: the second is skipped and logged.
- **nCore is loaded for mapped modules.** Every nModule needs Core.dll and a 2002 theme never
  loads it (each mapped module would show a modal "There was a problem connecting to
  nCore!"). At start-up and recycle (`_LoadModules`, not `!LoadModule`), when any line was
  mapped and no queued module's file name is `Core.dll`, `<run folder>\Core.dll` is put at the
  front of the queue and logged (`_AddCoreForNModules`); the plan starts with a matching
  `Core` item (`note: "loaded for the nModules"`, `ok` or `missing`).
- **32-bit modules.** Classic modules are 32-bit; LiteStepTNG is x64. The plan reads the PE
  header of each DLL it would report `ok` and reports a 32-bit one `blocked` (`reason:
  "32-bit module; LiteStepTNG is 64-bit"`; unreadable or non-PE files, like the tests' empty
  stand-ins, keep their status). The shell skips and logs a 32-bit DLL named by a `*Net` line
  instead of letting `Module::Init` show its modal; a `LoadModule` line still gets that box.
- **Order:** every `LoadModule` line first (so a theme's explicit order, Core first, is never
  disturbed), then `*NetLoadModule`, then `*NetInstallModule` lines. On the Net lines the
  second token is the name; any flags after it are ignored.
- **Classic configuration is not translated.** Swapping the DLL does not make a 2002 theme
  look right: its `*Label`/`*Popup` lines use keys the nModules do not read. Native themes
  are the target.
- **Manifest `themes\<Name>\theme.json`** (optional; every repo theme has one):
  `name`, `version`, `author`, `mode` (`overlay`, the default, or `shell`),
  `requires.modules[]` (`name`, `url`, `sha256`) and `requires.fonts[]` (`name`, `url`,
  `note`). `url` and `sha256` are reserved for the downloader: copied into the plan, never
  fetched. List only fonts Windows does not ship (LiteStep Enhanced: `hooge 05_55`;
  Prototype-X: `Exo 2`). With a manifest, its modules come first and the scan of the
  theme's files (`LoadModule` / `*NetLoadModule` / `*NetInstallModule`, following
  `include`, expanding `$LiteStepDir$` and `$ThemeName$`) only adds what it forgot, with a
  warning. Without one (or with invalid JSON, also a warning) the scan is all there is and
  no fonts are checked. `package.ps1` ships the `overlay` themes.
- **Plan contract** `<run folder>\plans\<Theme>.json` (UTF-8, rewritten on every install,
  switch and deploy of that theme):
  ```json
  { "theme": "LiteStep Enhanced", "generated": "2026-11-27T12:00:00Z",
    "items": [
      { "kind": "module", "name": "label-1.99", "status": "mapped", "resolved": "Label.dll" },
      { "kind": "module", "name": "Notify", "status": "ok", "resolved": "Notify.dll" },
      { "kind": "module", "name": "popup2", "status": "ok", "resolved": "popup2.dll",
        "note": "original used, nModule not installed" },
      { "kind": "module", "name": "geekamp-1.9.7", "status": "missing", "url": null, "sha256": null },
      { "kind": "module", "name": "Desk", "status": "blocked", "reason": "takes over Explorer's desktop" },
      { "kind": "font", "name": "hooge 05_55", "status": "missing", "note": "...", "url": null } ],
    "warnings": [ "theme.json does not list Label, which the theme loads." ] }
  ```
  `name` is the name as the theme wrote it (a `missing` alias target is named after the
  nModule, with `note: "replaces <name>"`); `generated` is UTC. Statuses: `ok` (the DLL or
  font is there), `mapped` (replaced by an nModule that is there), `missing` (needed, not
  there, not mappable), `blocked` (must not or cannot load: `Desk` unless the manifest says
  `shell`, or a 32-bit DLL). `items` and `warnings` are always arrays. Fonts count as installed when a
  family name is in the HKLM or HKCU `...\Fonts` registry key or in
  `%LOCALAPPDATA%\Microsoft\Windows\Fonts`.
- **Where the downloader plugs in.** A switch runs: plan -> (with `-Fetch`: download the
  `missing` items, `tools\fetch-theme.ps1`, §2) -> write `theme-select.rc` -> restart. The
  downloader reads only the plan: it acts on `missing` items and writes into the run folder
  (`-Recycle` asks the running shell to reload); it does not need to know about aliases,
  because the resolver maps names at load time.
- **Desk.dll is refused at runtime** (2026-11-27), on any line, while Explorer's desktop view
  exists (a top-level window with a `SHELLDLL_DefView` child; `ExplorerDesktopIsPresent` in
  `ModuleManager.cpp`): it would take that view (§3). In a session where LiteStep is the shell
  there is no such view and it is not refused. Checked both ways: on a session shell it reached
  the loader; with a fake `SHELLDLL_DefView` window held by a test process, the log said
  "would take Explorer's desktop; skipping it".
- **Installer font note** (2026-11-27): `package.ps1` writes it from the shipped themes'
  `requires.fonts` into `dist\fontnote.isi`, included by `installer\LiteStepTNG.iss`; no fonts =
  no note.

### Languages (since 2026-11-26)
- Supported: `en` (default and fallback), `es pt fr de it zh ja` (zh = Simplified for every
  `zh-*`). `lsapi\lsapiInit.cpp` sets `SystemLanguage` from the first preferred UI language
  (display language, not the regional format); `step.rc` sets `Language $SystemLanguage$`
  after `personal.rc`, so `Language ja` in personal.rc forces one (handy for testing; remove
  it after). A regional code there (`pt-BR`) works: when an included file such as
  `lang\pt-BR.rc` does not exist, lsapi reads `lang\pt.rc` (`BaseLanguageFile` in
  `SettingsFileParser.cpp`; `rc_effective.py` and Core's month names do the same).
- Texts: `lang\<code>.rc`, one `Txt<Name> "<text>"` per text (78 today), included by step.rc
  before the theme, English after it (a missing text shows in English). Themes and
  `config\menus` write `"$TxtExplorer$"` etc., never literal words; product names
  (Word, Firefox…) and CPU/GPU/RAM/VRAM are not translated. `config\texts.rc`, included after
  the theme, gives every theme the modules' own texts (loading row, favourites).
- Adding a text: a row in every `lang\*.rc` (same keys everywhere — `test_lang.py`). Adding a
  language: a new `lang\<code>.rc`, the code in `lsapiInit.cpp`'s list, the C runtime locale
  in `Core\TextFunctions.cpp`, and `CODES` in the test.
- Clocks: each theme keeps its date format; `[Time]` uses the locale of `$Language$`, so
  `%B %A %b %a` follow it (Core reads it on load: a language change needs a recycle).
- Fonts: a theme's `lang\<code>.rc` (only the languages that need one) may override the
  theme's own keys; LiteStep Enhanced's zh/ja set `MMFont`/`MMFontSmall`/`MMFontSize`/
  `MMTextAA` (the pixel font has no CJK glyphs). The clock keeps `MMClockFont` and its panel
  stays aliased. Themes on Segoe UI rely on DirectWrite's font fallback.
- StartMenu names a content entry's settings after what it lists (`PopupStartMenuPrograms`,
  `…Recent`, `…Computer`), not after its title, which is translated.
- zh and ja texts were written by the implementer; have a native speaker review them.

---

## 6. Source changes made (and why) — do not regress these

All are in `modules/` unless noted. Run `git diff` for exact hunks.

- **TaskBar layout bug (fixed):** `TaskBar/Taskbar.cpp` `Relayout()` computed
  `lines = floorf(...)` which became **0** when the taskbar is shorter than one button row,
  making `buttonSize` negative so every task button rendered at width −2 (invisible). Fix:
  `lines = std::max(1.0f, lines);` in **both** the horizontal and vertical branches.
  Lesson: the bug looked like a shell/overlay/monitor problem; instrumenting the data path
  (AddExisting → AddWindow → AddTask → Relayout) found it in one pass. Instrument, confirm
  with a refutable observation, fix the cause, remove scaffolding.
- **Global UPPERCASE:** `ModuleKit/WindowSettings.{hpp,cpp}` add a `bool textUppercase`
  (read from `TextUppercase`, with RC default); `ModuleKit/Window.cpp` applies `CharUpperW`
  in the non-evaluate branches of `SetText`/`UpdateText`.
- **Now-playing:** `Core/MediaControl.cpp` (split out of `TextFunctions.cpp`, which now only
  has the time and system-meter functions) adds a `[NowPlaying]` dynamic function backed by
  a background thread using **GSMTC** (`winrt Windows.Media.Control`), formatting
  `"Artist - Title"`. `Core/ModuleEntry.cpp` fires `DynamicTextChangeNotification(L"NowPlaying",0)`
  in `WM_TIMER`. `Core/Core.vcxproj` needed `LanguageStandard=stdcpp17`,
  `#pragma comment(lib,"windowsapp.lib")`, and `_ENFORCE_MATCHING_ALLOCATORS=0`.
- **GPU meters (Core):** `Core/GpuMeter.cpp` adds `[GPU]`, `[VRAM]` (percent) and
  `[VRAMUsedGB]`, next to the existing `[CPU]` / `[Memory]`. A thread reads the PDH
  counters Task Manager uses (`\GPU Engine(*)\Utilization Percentage`, busiest engine;
  `\GPU Adapter Memory(*)\Dedicated Usage`) for the adapter with the most dedicated
  memory (DXGI; with integrated plus discrete graphics, that is the discrete card). The theme shows CPU/GPU/RAM/VRAM
  as `MMeter*` overlay labels in the dark box of `injektion.png` (x 180..287, y 1..18)
  that the original used for a quick launch.
- **Media control (Core):** `Core/MediaControl.cpp` — the GSMTC thread also runs queued
  transport commands and tracks the play position. Bangs: `!MediaPlayPause`, `!MediaPlay`,
  `!MediaPause`, `!MediaStop`, `!MediaNext`, `!MediaPrev`, `!MediaSeek <0-100>`,
  `!MediaVolume <0-100 | +n | -n>` (master volume via `IAudioEndpointVolume`). Exports
  `MediaGetPermille(what)` / `MediaSetPermille(what, permille)` (0 = volume, 1 = track).
  Do **not** use `!KeyCombo MEDIA_*` for player buttons: simulated media keys are routed
  by explorer.exe and go nowhere when litestep is the shell.
  **The keyboard's own volume and media keys** reach every shell hook window as
  `HSHELL_APPCOMMAND` when no window handled them; litestep turns that into `LM_APPCOMMAND`,
  which no module listened to, so in a session shell (ShellAppRuntime) the keys did nothing.
  Core now registers it (`MediaControl::HandleAppCommand`): volume up/down use the device's
  step (`VolumeStepUp/Down`, 2 %), mute toggles, play/pause/stop/next/prev go to the media
  queue. It does nothing when `GetShellWindow()` belongs to explorer.exe, which handles them
  itself (checked on every key, so a session handed over by `!Quit` is followed). The
  feedback on screen is the OSD module's (below). Checked with `keybd_event(VK_VOLUME_UP...)`: 56 % -> 58 % -> 56 %, mute on/off;
  a test window registered with `RegisterShellHookWindow` shows the `APPCOMMAND` codes.
- **Media player rotation (Core):** `*MediaPlayer <Name> "<exe | shell:AppsFolder\id>" [match]`
  lines list the players in rotation order; only installed ones are kept (several lines
  with one name = alternative paths). The selected one decides which media session the
  buttons, the track slider and `[NowPlaying]` follow (GSMTC session whose
  `SourceAppUserModelId` contains the match text; classic Winamp is driven through its
  `Winamp v1.x` window instead). `!MediaPlayerNext` / `!MediaPlayer <name>` select and run
  `MediaPlayer<Name>Command`; the theme uses `!nSetImage MPlayerIcon ...` there to swap the
  icon (`player_winamp|spotify|tidal.png`, 21x17, drawn on the panel's own background).
  `!MediaPlayerLaunch` opens it; pressing play with the player closed opens it too. The
  choice is stored in `HKCU\Software\LiteStepTNG\MediaPlayer`. The start-up command runs on
  Core's first timer tick, because the labels do not exist while Core loads. The rotation
  was verified with stand-in paths and the controls against one real player (TIDAL); the
  Winamp and Spotify control paths were not run against the real programs.
- **Slider labels (Label):** `<Prefix>Slider Volume|Track` + `<Prefix>SliderHandle <label>`
  turn an nLabel into a slider; the handle is normally an overlay child with
  `ClickThrough true`. It polls Core every 500 ms, click/drag sets the value (track seek
  only on release). `Label/ModuleEntry.cpp` also registers the standard window bangs as
  `!nLabelMove|Show|Hide|SetText... <label> [args]`.
- **Virtual desktops (VWM):** `VWM/ModuleEntry.cpp` was an empty stub and did not export
  its entry points. It now parks the windows of other desktops 20000 px to the right and
  tags them with the window property `LSVWMDesk`; it gathers everything on load and on
  unload so a recycle never strands a window. Bangs `!VWMDesk <n>`, `!VWMNext`,
  `!VWMPrev`, `!VWMGather`, `!VWMSend <n> [hwnd]` (sends the active window, or the given
  handle, to desktop n without following it; the theme binds it to right-click on the
  1-4 buttons and Win+Shift+1..4, which reach nHotKey through its keyboard-hook fallback
  because Explorer owns those combinations); `VWM/Transition.cpp` is the switch effect
  (`VWMTransition`, `VWMTransitionDuration`, `VWMTransitionDistance`): a screen capture of
  each monitor's work area shown in a topmost click-through layered window, which slides
  and fades after the switch — other programs' windows are never animated. Capturing
  costs about 40 ms per monitor before the switch starts. Parking stores the window's
  original x in the `LSVWMHomeX` property and un-parking restores that absolute position:
  the moves are asynchronous, and "current position minus the offset" stranded slow
  (Electron) windows 20000 px off screen, untagged, when two switches came back to back —
  they then showed up on the wrong desktop still tagged as parked, and clicking them
  switched back. `Gather` (on load and `!VWMGather`) also rescues untagged windows found a
  whole number of offsets away; RC `VWMDesktops`, `VWMDesk<N>Command`. Activating a parked
  window (taskbar, Alt+Tab) switches to its desktop. Windows' own virtual desktops need
  explorer.exe and are not available.
- **Pinned apps popup:** `!PopupPinned` (content source `PINNED` in `Popup/ContentPopup.cpp`)
  lists the Windows taskbar pins: the `.lnk` files in
  `%APPDATA%\Microsoft\Internet Explorer\Quick Launch\User Pinned\TaskBar` plus packaged
  (Store) apps, which have no shortcut and are found by scanning the binary
  `HKCU\...\Explorer\Taskband\Favorites` for `PackageFamilyName!AppId` at both UTF-16
  alignments. Packaged apps are named/iconed via `shell:AppsFolder\<id>` and launched with
  `explorer.exe "shell:AppsFolder\<id>"`. Reloaded on every open (content popups are dynamic).
- **Favorites (supersedes the read-only taskbar list above):** `!PopupPinned` now lists
  `$LiteStepDir$favorites\`, LiteStep's own folder of shortcuts (`namespace Favorites` in
  `Popup/ContentPopup.cpp`). It is created on first use and seeded with the Windows taskbar
  pins (copied `.lnk` files, plus a generated shortcut per packaged app via
  `IShellLink::SetIDList`). Right-clicking a file-backed `CommandItem` shows a system
  context menu: "add to favorites" (copies the file there) or, for a favorite, "remove"
  (deletes it). Menu texts: `nPopupPinText` / `nPopupUnpinText`. `Popup::SuspendAutoClose`
  keeps the popup open while that system menu is up. Windows itself offers no API to pin
  to its taskbar, hence a separate list.
- **All applications:** `!PopupApps` (source `APPS`) lists the shell's Applications folder
  (`FOLDERID_AppsFolder`), the only place that includes packaged/Store apps; a good part
  of those (Calculator, Terminal...) have no Start Menu shortcut and are
  absent from `!PopupPrograms`. Items launch with `explorer.exe "shell:AppsFolder\<name>"`
  and can be added to the favorites (`Favorites::AddApp` writes a shortcut by IDList).
  First open costs ~2.5 s of icon extraction; the popup is then kept loaded (47 ms).
  The theme has no entry for it: the user had it removed (too long for a
  popup), so the bang exists but no menu uses it.
  The theme's JUEGOS submenu is the `games\` folder of the run folder (shortcuts: `.url` with
  `steam://rungameid/<id>` for Steam, `.lnk` to `shell:AppsFolder\<id>` for Store apps, which
  then show the app's own icon), so games are added or removed there, not in the theme.
- **Content popups load off the UI thread:** reading a folder and extracting its icons on
  litestep's main thread stalled the whole system's mouse (the low-level mouse hooks of
  nHotKey and the popups run on that thread). `Popup/ContentLoader.cpp` reads any source
  except `THEMES` into plain `ContentEntry` records (strings, extracted `HICON`s, ID lists of
  folders to watch) on a worker thread (own STA, pins its module); `ContentPopup` shows a
  `LoadingItem` meanwhile (info-row skin, `<Popup>LoadingText`, the theme sets `CARGANDO`, and
  a spinner stepped by `FrameClock`, both hidden for the first 150 ms) and builds the items
  when `LiteStepTNG.PopupContentLoaded` arrives. A generation number drops results of loads
  that were closed, unloaded or destroyed; kept popups (`keepLoaded`) finish loading while
  hidden. The arrival must run under `Window::UpdateLock`: without it every item added to a
  visible popup repainted it synchronously (800 ms for 20 items). Measured: opening
  `!PopupApps` cold blocked the main thread 1757 ms before, 93 ms after; System32 (~5000
  items) still blocks once for ~0.5 s while its item windows are created.
- **`!PopupFolder:"path"` with spaces:** the rest of the line is the path; the parser used
  to read a piece of it as the settings prefix, which corrupted the whole root popup.
- **Content popup caching:** content popups are "dynamic": `PostClose` used to free every item
  (and so every cached icon) and the next open re-enumerated and re-extracted everything
  (~300 ms for Programs). `ContentPopup::keepLoaded` now keeps the Programs / Start Menu
  popups and any path popup under the Programs folders in memory (28 ms on later opens);
  delete/rename notifications mark them `stale` and they rebuild on the next show.
  `!PopupRecentDocuments` lists only the newest `MaxRecentItems` (default 20) shortcuts by
  modification time, newest first, instead of the whole Recent folder (hundreds of entries on a used system).
- **Notifications (new module `modules/Notify`, `Notify.dll`):** shows the Windows toast
  notifications as boxes stacked top-down on the right edge of the work area.
  `Listener.cpp` polls `UserNotificationListener` (WinRT, works unpackaged here; its
  `NotificationChanged` event does not, hence the polling) on an MTA thread and posts
  added/removed ids to the module window. Each `NotificationBox` is a top-level Drawable
  (prefix `NotifyBox`) with child parts `Title` (app), `Text`, `Time`, `Close`; the X posts
  `WM_NOTIFY_DISMISS` and, with `NotifyDismissFromSystem true`, also removes the toast from
  the Windows notification centre. Layout/overflow is in `ModuleEntry.cpp`
  (`Relayout`; `NotifyOverflow DropOldest|Wait` decides what happens when the column is full).
  The close button's picture is 10x10, so the box also has an invisible `CloseArea` part
  (34x20 in the theme) that closes too: a near miss used to land on the box, which opens
  the program and closes the box, and looked as if the X had opened the program. Clicks
  can be tested without the mouse by posting `WM_MOUSEMOVE`/`WM_LBUTTONDOWN`/`WM_LBUTTONUP`
  with client coordinates to the box window. Bangs `!NotifyTest ["app" ["title" ["text"]]]` and
  `!NotifyClear` test it without the mouse. Clicking a box goes to its app
  (`AppActivation.cpp`: finds a window by AppUserModelID, else launches
  `shell:AppsFolder\<id>`; a toast's own action cannot be invoked from outside) and, with
  `NotifyClickDismisses true`, closes it. `NotifySound` is a .wav played on arrival
  (`themes\LiteStep Enhanced\sounds\notify.wav`, generated). With Windows in
  "Do not disturb" there is no Windows banner or sound, but toasts still reach the listener,
  so the boxes can replace the banners. To raise a test toast from a script, use the
  AppUserModelID of an app whose notifications are enabled in Windows (e.g. Terminal's). Private messages must stay clear of the `LM_`
  range, which starts at `WM_APP` (32768). Needs `stdcpp17` like Core.
  Boxes are animated: they enter with `NotifyBoxShowAnimation*` (slide in from the right,
  `ShowAnimationOffsetX`), leave with `NotifyBoxHideAnimation*` (`Window::HideAnimated`; a
  closing box moves to `sClosing` and is deleted on `WM_NOTIFY_CLOSED` when the animation
  ends), and the others close up with `Window::SetAnimation` (`NotifyMoveDuration`, ms).
  Every theme loads it and styles it in its own `notify.rc` (LiteStep Enhanced with the
  popup frame images, the others with colours, `CornerRadius*` and a Segoe Fluent Icons X,
  U+E711, as the `Close` part's text). `NotifyTimeFormat` is formatted without the theme's
  language, so month and day names come out in English: keep it numeric.
- **Window frames (new module `modules/Frames`, `Frames.dll`, experimental):** covers the
  native title bar of other programs' windows with a skinned one (prefix `Frame`, parts
  `FrameTitle|Min|Max|Close`, `Active*` keys for the foreground window). Nothing is
  injected: WinEvent hooks (out of context, narrow ranges) report moves, shows, title and
  z-order changes, and each bar is re-stacked right above its target (it is not made an
  owned window, which would tie the shell's input queue to the other program). Only
  windows with a standard caption get one: `WindowFrame::GetNativeBarRect` skips those whose
  client area starts above the caption's bottom (browsers, Terminal, Electron, Store apps).
  Drag = `WM_NCLBUTTONDOWN/HTCAPTION` posted to the target, buttons = `WM_SYSCOMMAND`,
  right click = system menu. Known limits: the bar trails a dragged window, elevated
  windows ignore its clicks, borders are not skinned. `!FramesToggle`, `*FramesExclude`.
  Since 2026-11-23 the look is the popup frame around the whole window: `WindowFrame::Body`
  (prefix `FrameBody`, `windowframe.png` = `popupframe.png` with a 31px top edge) is a
  second top-level window drawn OUTSIDE the target (`FrameBodyInset*`), with the content
  cut out by a window region and `WS_EX_LAYERED|WS_EX_TRANSPARENT` so clicks reach the
  target's native resize borders; the interactive bar is transparent on top of it. The bar
  moves the target itself (`SetWindowPos` while the button is down): posting
  `WM_NCLBUTTONDOWN` does not work, the mouse stays over our bar. Minimize/maximize are
  only offered when the target has the matching style (forcing SC_MAXIMIZE on a fixed-size
  dialog ignores the work area). Z-order: activation raises the target above its bar, and
  top-level reorders are reported for the desktop (not OBJID_WINDOW), hence the settle
  passes and the 500 ms watchdog.  Maximized: the native caption is 23px, not 31 (the frame's top hangs off the screen), so
  the decoration shrinks to the strip over the caption, laid out from the window's own
  corner; bar and decoration share one `outer` rect and the theme positions title/buttons
  relative to it. Skipped: windows of a higher integrity level (elevated; `SetWindowPos`
  and posted commands are refused, and a posted test message "succeeds" anyway), and
  full-screen windows (frame covers the monitor without `IsZoomed`). To test without the
  mouse: a WinForms window in its own powershell process, driven with `ShowWindow` /
  `SetWindowPos`.  Verified without the mouse (bar appears, follows a move, hides on minimize, stacks
  correctly between two overlapping windows); drag, buttons and the Active look were not.
- **Desktop icons (Icon module, first use in this build):** the theme's `MIcons` group shows
  the Desktop folder over the whole work area of the primary monitor, filled from the top
  right corner downwards (`MIconsX/Y/Width/Height` choose the area: the whole desktop, as
  the user wants it, or just a strip; `Start TopRight`,
  `PrimaryDirection Vertical`), in the theme's font. Three things were added for running
  on top of Explorer: a generic window setting `<Prefix>OnDesktop true` in ModuleKit (the
  window is kept at the bottom of the stacking order, which is right above the shell's
  desktop; implies not topmost); `<Prefix>ReplaceExplorerIcons true`, which hides
  Explorer's own icon view (`SysListView32` under `SHELLDLL_DefView`) while the group is
  visible and shows only what Explorer would (files of the user and common Desktop
  directories, system objects enabled under `HideDesktopIcons`); and `!DesktopIcons
  [show|hide|toggle]`. `MIconsHidden true` (e.g. in personal.rc) turns it off.
  `<Prefix>IconOffsetTop` leaves room above the icon inside its tile. Dragging is in
  `Icon/TileGroupDrag.cpp`: a tile that is pressed and moved posts a message to its group,
  which runs `SHDoDragDrop` with the folder's `IDataObject` (drag out to folders, programs,
  the Recycle Bin); the group is a drop target that hands foreign drops to the folder's
  own `IDropTarget` and, for one of its own icons, only notes the point and returns
  `DROPEFFECT_NONE` — returning MOVE there would let the drag source delete the files.
  Dropping an icon on another slot swaps them; slots are kept per icon (parsing name) in
  `HKCU\Software\LiteStepTNG\IconOrder\<prefix>`. Only the remembered-order loading was
  verified without the mouse (write a slot value, reload); the gestures were not. The drag
  carries a picture of the item (`IDragSourceHelper::InitializeFromBitmap` with the image
  from `IShellItemImageFactory`). Core's `FileSystemLoader` asks that same factory for a
  content preview first (`SIIGBF_THUMBNAILONLY`: pictures, videos, documents) and falls
  back to the icon paths; shell thumbnails can come with an all-zero alpha channel, which
  `Utilities/BitmapAlpha.h` repairs. A folder kept in the cloud (a OneDrive Desktop)
  never reports `SHCNE_CREATE`/`DELETE` for its files, only `SHCNE_UPDATEITEM` for the
  folder itself, so on a folder-level notice the group rescans and diffs (`Rescan`,
  debounced 400 ms). Found with a temporary file log in `HandleChangeNotify`. An "item
  updated" notice used to clear the tile's picture and load nothing (`Tile::UpdateIcon`
  was a stub), so the pictures vanished one by one and only the captions stayed; it now
  reloads the picture and keeps the old one until the new one arrives (`ReloadThumbnail`,
  `ItemLoaded` for an existing tile). **The group cancels its pending loads when it is
  destroyed** (`mPendingLoads`, `nCore::CancelLoad`): Core keeps a pointer to the requester per
  request and called a destroyed group back when a load finished during a recycle. A display
  change (any Windows display-config change recycles LiteStep) made it crash twice on
  2026-11-28: `BEX64`, execution in the heap from `Core.dll`'s `LoadCompleted` path, found by
  reading `%LOCALAPPDATA%\CrashDumps\litestep.exe.<pid>.dmp` (module list, exception record,
  stack scan; `capstone` + `pefile` disassembly of `Core.dll`, since Release builds have no
  PDB). Core now also erases completed requests (the map only grew) and gives the load thread
  its own reference to the abort flag (a cancel freed it while the thread read it).
  Reproduce without touching files:
  `SHChangeNotify(SHCNE_UPDATEITEM, SHCNF_PATHW, <path>)` and `SHCNE_ASSOCCHANGED`. The module
  crashed on load before: `TileGroup::mWorkingFolder` was not initialised and `SetFolder`
  released it. **A module that faults in `initModuleW` is unloaded but its windows remain,
  so litestep dies a moment later with the fault in `<Module>.dll_unloaded`** — and then
  Explorer's taskbar and icons stay hidden. When deploying a module that has not run
  before, check that litestep is still alive afterwards and be ready to disable the module
  in the deployed theme.rc.
- **Wallpaper (Wallpaper module):** the wallpaper is Windows' own, drawn by Explorer.
  `ThemeWallpaper "<file>"` (+ `ThemeWallpaperStyle`) gives a theme its picture, applied on
  load; a theme without it leaves the user's choice alone. When a theme's picture goes up,
  the one the user had is remembered (`HKCU\Software\LiteStepTNG`: `UserWallpaper`,
  `ThemeWallpaperApplied`) and comes back when a theme without a wallpaper loads, unless
  the user has picked another meanwhile. Wallpapers are set with
  `SystemParametersInfo(SPI_SETDESKWALLPAPER, ..., SPIF_UPDATEINIFILE|SPIF_SENDCHANGE)` on a
  worker thread; the old code wrote the registry value and broadcast by hand, which makes
  Explorer redraw nothing. Verify through `SPI_GETDESKWALLPAPER` while switching themes.
- **A video wallpaper (Wallpaper module; 2026-11-29):** `WallpaperVideo "<file>"` plays the file
  in a loop, without sound, over the primary monitor. **Only when LiteStep is the session's
  shell**: it is a child of the `LSDesktopBackground` window, which exists only then; next to
  Explorer the desktop is Explorer's and the setting does nothing (putting a window behind
  Explorer's icons was not attempted: see §3 on its desktop view). The other monitors keep the
  picture, which also shows on the primary one until the video starts and if it cannot be played.
  - `VideoPlayer.{h,cpp}` uses Windows' Media Engine (`IMFMediaEngine`, Media Foundation) in
    **frame-server mode**: the engine decodes into Direct3D 11 textures (its own device, on the
    adapter that drives the area's monitor, multithread-protected, shared through an
    `IMFDXGIDeviceManager`), and a thread of the player waits on `DwmFlush`, asks
    `OnVideoStreamTick` for a new frame and copies it with `TransferVideoFrame` into a
    **bit-block** swap chain (`DXGI_SWAP_EFFECT_DISCARD`) of a child window: the part of the
    picture that covers the area (`VideoLogic::Cover`, std-only, `test_video_logic.py`), as
    Windows' "Fill" does with a picture. It depends on nothing of LiteStep:
    `tools\tests\manual\video-player.ps1` builds it with `video-player-harness.cpp` (cl.exe) and
    plays a file, or an ffmpeg test pattern, in a small window that does not take the keyboard.
  - **Why not the engine's window mode** (`MF_MEDIA_ENGINE_PLAYBACK_HWND`, the first version):
    the user saw black flicker, growing over time, on the NVIDIA card, while 28 minutes of pixel
    sampling and the engine's event log (no error) showed nothing. A screen capture reads DWM's
    composed frame; the engine's flip-model swap chain can be put on a hardware overlay plane
    (MPO), mixed later by the display hardware, under LiteStep's translucent icon layer. A
    bit-block swap chain is never given an overlay plane. Do not go back to window mode or to
    a flip-model swap chain for the video. (Window mode also kept drawing where the window was
    when the engine was created, until told otherwise with `UpdateVideoStream`.)
  - The surface validates its `WM_PAINT` and asks the thread to present the current frame again
    (a paused video would stay unpainted after an invalidation).
  - The engine reports from its own threads: the events are posted to the host window
    (`VideoNotify`). Media Foundation may still hold that object when the module is unloaded,
    so `Wallpaper.dll` is pinned from the first video on.
  - Both child windows answer `WM_NCHITTEST` with `HTTRANSPARENT`: the desktop under them keeps
    its right and middle click. The desktop icons (an `OnDesktop` window) stay above the video.
  - It pauses while a full-screen program covers the primary monitor
    (`LM_FULLSCREENACTIVATED`); `!WallpaperVideoPause` / `!WallpaperVideoPlay` do it by hand.
  - For checks from a script, the background window carries the properties `LSVideoState`
    (state + 1: 1 loading, 2 playing, 3 paused, 4 failed) and `LSVideoMs` (position + 1),
    refreshed every two seconds while a video exists.
  - Checked in a session shell with a six second 1280x720 H.264 file: playing and looping,
    pause and play, two `!Recycle` (same process, playing again), back to the picture when the
    setting was removed; on screen it covered the primary monitor under the icons and bars.
    **Not checked**: CPU and GPU cost over time, a file that cannot be decoded, a display
    change while it plays, other codecs, a primary monitor that is not at 0,0.
- **Entry/exit animations (ModuleKit):** `<Prefix>ShowAnimationDuration|Offset|OffsetX` (fade
  and slide in when a hidden window is shown) and `<Prefix>HideAnimationDuration|Offset|OffsetX`,
  used by `Window::HideAnimated(done)` (fade and slide out, then hide and call done; without a
  duration it hides at once). Both run on `FrameClock`.
- **The tray follows its icons (SysTray, `Tray.cpp`):** `OverflowAction Size*` used to grow
  the tray only past the size the theme gave it. `<Tray>MinWidth` / `MinHeight` (default:
  that size, so other themes keep growing only) is now the floor: LiteStep Enhanced sets
  `MTrayMinWidth 72`, so its tray grows left with each icon and shrinks when one goes, the
  right edge fixed, and draws `systraydark.png` in `Edges` mode (left 52, right 10) so only
  the dark box stretches. Glass, Windows-nModules and Prototype-X keep grow-only: their tray
  sits next to the taskbar inside the bar, and shrinking would leave a gap. Checked with
  three `NotifyIcon`s from a test process: 212 px, 254 px with them, 212 px after.
- **On-screen display (new module `modules/OSD`, `OSD.dll`; 2026-11-28):** large white shadowed
  text (`VOLUMEN 58 %`, `SILENCIO`, `BRILLO 40 %`) that shows on a change and hides after
  `OSDDuration` ms (1500). Spec and plan: `docs\superpowers\specs\2026-11-28-osd-design.md`,
  `docs\superpowers\plans\2026-11-28-osd.md`. One top-level window, prefix `OSD`, styled by each
  theme's `osd.rc` (included after `notify.rc`).
  - **Volume** (`VolumeWatcher.cpp`): `IAudioEndpointVolumeCallback` on the default render
    endpoint plus `IMMNotificationClient` to follow a device change; any change shows (keys,
    the theme's slider, Windows' mixer, other programs), above the tray at the theme's
    `OSDX/OSDY`. The callbacks only post (`WM_OSD_VOLUME`); attaching runs on the UI thread. An
    event that changes neither level nor mute shows nothing. With explorer.exe owning the shell
    window it shows nothing (`OSDVolumeWhenExplorer false`): Explorer has its own indicator.
  - **Brightness** (`Brightness.cpp`): `!OSDBrightness <+n | -n | n | all ...>` on the monitor
    under the mouse; `config\hotkeys.rc` binds Ctrl+Alt+PageUp / PageDown to +10 / -10. A worker
    thread applies it through DDC/CI (dxva2; slow, tens to hundreds of ms) or, only for a
    built-in panel (`QueryDisplayConfig` output technology internal/embedded), WMI
    `WmiSetBrightness`; requests still queued for a monitor merge (`OsdLogic::Merge`). The OSD
    shows centred `OSDBrightnessBottom` px (120) above that monitor's work-area bottom; a monitor
    that answers neither shows `BRILLO --`. A WMI `WmiMonitorBrightnessEvent` subscription shows
    a laptop's own key changes (fails quietly on desktops; not shown while Explorer is the
    shell, which has its own indicator). It is semisynchronous and owned by the worker, which
    polls it every 250 ms: an asynchronous sink on the UI thread could be called back by WMI
    after the DLL is unloaded (review finding; not reproducible on this desktop). Two DDC/CI clients at once collide:
    a read from another program right after a write fails (err 203) and the write can be lost;
    LiteStep alone did not lose any (ten `+1` in a burst ended exactly +10).
  - **Over fullscreen apps:** the module does not subscribe to `LM_FULLSCREENACTIVATED`, the
    message that makes the other modules restack their windows behind a fullscreen app.
  - **A change during the exit animation** is shown again when it ends (`WM_OSD_HIDDEN`):
    ModuleKit cannot cancel `HideAnimated`.
  - **The mouse goes through it:** ModuleKit's `ClickThrough` only routes input between child
    windows; a top-level window still takes every click in its rectangle. `OsdWindow` adds
    `WS_EX_LAYERED | WS_EX_TRANSPARENT` itself (smoke check "the OSD lets the mouse through").
    Cost measured with a 100-change volume flood: one UI-thread stall of ~88 ms when the OSD
    appears (was ~23 ms without the layered style); updates while visible stay fast (one paint
    per update under `Window::UpdateLock`, no re-placing when the position is unchanged).
    Gotcha: `Window::SetText` without `evaluateText` only stores the text and does not repaint;
    dropping the `Repaint()` after it left a visible OSD showing its first text (desktop 2 on
    every switch). Smoke check "the visible OSD paints a new text".
  - **Desktop** (`OSDShowDesktop`, false in the module, true in every theme's `osd.rc`): after a
    nVWM switch, `ESCRITORIO 2` above the tray. nVWM posts the registered message
    `LiteStepTNG.VWMDesktopChanged` (`modules\Utilities\VWMMessages.h`; wParam = zero-based
    desktop, lParam = count) to LiteStep's main window, which forwards any message >= `WM_USER`
    to the modules that registered it with `LM_REGISTERMESSAGE`; OSD puts the number into its
    `gLSMessages` before `gLSModule.Initialize`. Not sent on gather (load/unload). Checked by
    posting that message to `TApplication`/`LiteStep` (no switch, so no window moved).
  - Texts: `OSDVolumeText` / `OSDMuteText` / `OSDBrightnessText` / `OSDDesktopText` in
    `config\texts.rc` from `TxtVolume` / `TxtMute` / `TxtBrightness` / `TxtDesktop`. Bangs
    `!OSDShow "text"`, `!OSDHide`.
  - The pure logic (`OsdLogic.cpp`) is std-only and tested by `test_osd_logic.py` (g++ or
    `zig c++`, like the module resolver); `smoke-test.ps1` checks `!OSDShow`.
  - Verified on screen: keys up/down/mute, a 20-change burst from another process (text ended
    on the final value), brightness +10/-10 on the primary monitor (all three monitors here
    answer DDC/CI), `!Recycle` twice during a brightness burst.
- **Program launcher (new module `modules/Launcher`, `Launcher.dll`; 2026-11-28):** Win+Space
  (`*HotKey WIN SPACE !LauncherToggle` in `config\hotkeys.rc`) shows a box in the middle of the
  monitor under the mouse; typing narrows a list of programs, Up/Down or the mouse choose,
  Enter or a click starts one, Esc closes. Spec and plan:
  `docs\superpowers\specs\2026-11-28-launcher-design.md`,
  `docs\superpowers\plans\2026-11-28-launcher.md`. One top-level window, prefix `Launcher`,
  with parts `LauncherInput` (state `Placeholder`), `LauncherCaret`, `LauncherItem` (state
  `Selected`; `IconX|IconY|IconSize`) and `LauncherEmpty`; each theme styles it in its
  `launcher.rc` (included after `osd.rc`). Bangs `!LauncherToggle|Show|Hide|Rescan`.
  - **Win+Space and nHotKey.** Windows owns the combination (input language), so it goes
    through nHotKey's keyboard-hook fallback, which swallows the key. Explorer would then see
    Win alone and open Start on release: every fallback hotkey before this one had Shift or
    Ctrl in it, and that second key is what prevented it. `LowLevelKeyboardProc` now injects
    a press of the unassigned key `0xE8` when the only modifier is Win. The user tried it with
    real keys in a session shell: the bang ran and nothing else happened. Not tried on top of
    Explorer, where Start exists.
  - **It takes the keyboard focus,** which no other ModuleKit window does: it removes
    `WS_EX_NOACTIVATE` (as popups do), calls `ForceForeground`, and reads `WM_CHAR` /
    `WM_KEYDOWN` (ModuleKit gives key messages to the child under the mouse *and* to the
    window's handler, so the parts ignore them). Backspace, Ctrl+Backspace and Ctrl+V arrive as
    `WM_CHAR` 0x08, 0x7F and 0x16. The caret is a child part moved to the text's measured
    width (`Window::GetDesiredSize`); there is no cursor movement or selection, and trailing
    spaces do not move it (DirectWrite does not measure them).
  - **Closing gives the foreground back** to the window that had it, or, when that is not
    known (a bang from a command line opens the box while the foreground changes hands, and
    the first test left the focus on the desktop icons), to the highest visible window of
    another program (`TopUserWindow`). It closes on Esc, on losing the activation, and on a
    button press outside it: a `WH_MOUSE_LL` hook that exists only while the box is open, as
    Popup's. A toggle during the exit animation is applied when it ends (OSD's pattern).
  - **The list** (`AppIndex.cpp`, a worker thread with its own STA, stopped with
    `JoinOrAbandon`): the shell's Applications folder as `Popup\ContentLoader.cpp` reads it,
    without icons; then the Start Menu shortcuts it leaves out (it skips some: three on the
    development machine, found when the user reported programs missing), compared by the
    shell's *display* name, since the file is `Character Map.lnk` where the shell and the
    Applications folder say "Mapa de caracteres" (by file name 41 looked missing); then the
    run folder's `favorites\` and `games\`. Startup folders are skipped. Read at load and
    again when the box opens with a list older than `LauncherRescanSeconds` (60). Icons are
    extracted only for the rows on screen and the last 64 are kept.
  - **Matching** is `LauncherLogic.cpp`, std-only, tested by `test_launcher_logic.py`: accents
    folded, every typed word must fit, three tiers (the name starts with it, a word of the
    name does, the name contains it), then more launches, the shorter name, alphabetical. The
    box shows `LauncherMaxResults` (8) rows, so the order is what makes a program findable:
    with the comparator still a stub, "c" showed 8 arbitrary programs of 124. Launch counts:
    `HKCU\Software\LiteStepTNG\Launcher\Usage`; with nothing typed the box lists what was
    started most.
  - **Starting** is `LSExecuteEx` on `shell:AppsFolder\<parsing name>` itself (or on the
    shortcut's path), not `explorer.exe "shell:AppsFolder\..."` as `!PopupApps` does: in a
    session shell a new explorer.exe may take the shell window. Checked with Calculator (a
    Store app) and Character Map; a shortcut deleted after it was listed closes the box and
    shows no error.
  - It does not open on a monitor where a fullscreen program is active (it tracks
    `LM_FULLSCREENACTIVATED` only for that).
  - **Three ways Enter started the wrong program or the box died** (found by the branch
    review, reproduced, fixed): Windows sends `WM_MOUSEMOVE` when a window appears or resizes
    under a pointer at rest, and the box opens under the mouse and resizes on every key, so
    the row under the pointer took the selection from the first one (a row now selects only
    when `GetCursorPos` changed); the rescan that starts when the box opens reset the
    selection to the first row when it landed (the chosen program is now kept across the
    swap); and `WM_CLOSE` (Alt+F4, possible now that a ModuleKit window has the keyboard)
    reached `DefWindowProc`, which destroyed the window until the next recycle (it now
    closes the box). A click notes the program, not the row number. Reproduce each by posting
    to the box: `WM_MOUSEMOVE` over a row, `!LauncherRescan` after `VK_DOWN`, `WM_CLOSE`.
  - **Testing without the keyboard:** `!LauncherShow`, then `WM_CHAR` / `WM_KEYDOWN` posted to
    the window of class `LSLauncherDrawable` (title `Launcher`), then `!LauncherHide`. The
    user's own clicks close the box (the hook), so post Enter right after the text: a first
    attempt waited a second and found the box already closed. Posting `VK_RETURN` starts the
    selected program. `smoke-test.ps1 -IncludeLauncher` does the harmless part.
  - Checked in a session shell with LiteStep Enhanced: the above, `!Recycle` with the box
    open, during the first scan and with icon requests pending (same process), GDI and USER
    objects bounded by the icon cache. Not checked: the other three themes' skins on screen,
    a UI scale above 100 %, running on top of Explorer, IME input. Handles rose 20-50 per
    recycle over seven recycles and were not attributed (five rescans did not move them).
- **The volume icon (SysTray, `TrayIcon.cpp`):** the tray service loads `stobject.dll`'s
  service object inside litestep, and it adds Windows' legacy icons from DLLs in litestep's own
  process: Bluetooth (`bthprops.cpl`, works) and volume (`SndVolSSO.dll`, whose click handler
  does nothing on Windows 11: no menu, no flyout; Explorer's own volume button opens Quick
  Settings instead). Clicks reached the icon and were forwarded correctly (checked with a
  temporary log in `SendCallback`); the SSO ignored them. The tray now handles that icon
  itself, recognised by the module owning its window (`GWLP_HINSTANCE` == `SndVolSSO.dll`; the
  tooltip is translated): left click runs `SndVol.exe -f MAKELPARAM(x, y)`, the classic flyout
  anchored above the icon; right click shows a menu with `TxtVolumeMixer`
  (`ms-settings:apps-volume`) and `TxtSound` (`ms-settings:sound`).
  `ms-actioncenter:controlcenter` (Quick Settings) was tried first and opens nothing while
  Explorer's taskbar is hidden. Tray clicks can be tested without the mouse by posting
  `WM_MOUSEMOVE` + button messages with client coordinates to the `MTray` window; a menu
  shown that way opens at the real cursor (`GetCursorPos`), so look for a `#32768` window.
- **A taskbar on every monitor (TaskBar, `ModuleEntry.cpp`):** `<Taskbar>EveryMonitor true`
  (every theme sets it) with more than one monitor keeps the taskbar on the primary
  monitor's windows (`Monitor 0` unless the theme names one) and creates a copy
  `<Taskbar>Screen<n>` per other monitor (MonitorInfo numbering, 0 = primary), which lists
  only that monitor's windows: the old `Monitor` filter, with `LM_MONITORCHANGED` moving a
  button when its window changes monitor. Before creating a copy the module writes, with
  `LSSetVariable`, `<copy>Group <Taskbar>` (it inherits every key, Button and Thumbnail
  children included), `<copy>Monitor <n>` and `<copy>X/Y/Width/Height` in pixels: top-level
  windows measure percentages against the primary monitor, so the copy's geometry is worked
  out against its own monitor here (`<Taskbar>ScreenX/ScreenY/ScreenWidth/ScreenHeight`
  override it; Glass, Windows-nModules and Prototype-X use the full width, since their
  primary bar leaves room for a start button and a tray). Explorer's secondary taskbars are
  hidden by nCore, so the other monitors had no taskbar before. With
  `<Taskbar>ReserveScreen` (default true) a 1 s timer keeps each copy's edge out of its
  monitor's work area (`SPI_SETWORKAREA` without broadcast, as Core does for the primary;
  restored with a broadcast on unload). `NCORE_DISPLAYCHANGE` with a different monitor
  layout rebuilds every taskbar. Window positions are now rounded with `floorf`: `int(x+0.5f)`
  truncated toward zero, so a bar on a monitor left of the primary started 1 px late.
  Verified on three monitors: a window moved from the left monitor to the primary left the
  left copy's bar and appeared on the primary one; the secondary work areas shrank by 26 px.
- **Minimized windows as thumbnails (TaskBar, `MinimizedShelf.cpp`):** with
  `MinimizedShelfEnabled true` (every theme sets it, in `minimized.rc`) each minimized task
  window gets a small `OnDesktop` window (prefix `MinimizedShelf`) right above its own task
  button (below it for a taskbar in the top half of the monitor), showing a DWM thumbnail of
  its content: DWM keeps a minimized window's last frame. As wide as the button within
  `MaxThumbWidth`, at most `ThumbHeight` high, `Gap` from the button, `Padding` around the
  content. A first version put them all in one row above the taskbar; the user wanted each over
  its task. The thumbnails follow their buttons (a 120 ms timer while any exist, since the
  taskbar slides its buttons); `WindowManager::GetButtonRect` gives the button.
  Minimize/restore come from `EVENT_SYSTEM_MINIMIZESTART/END` (out of context); windows
  minimized earlier are picked up after `AddExisting` and in the maintenance pass; windows
  parked by nVWM are skipped. `GetMinRect` answers with the thumbnail's rectangle, so the
  minimize animation flies into it. A click restores the window (`ShowWindowAsync(SW_RESTORE)`
  + `ForceForeground`). Verified on screen: Explorer and WhatsApp, minimized, each showed its
  content over its own button. Windows' window animations were off on this machine; the user
  had them turned on (Performance options) on 2026-11-27.
  **Animated:** a thumbnail grows out of its button when its window is minimized and shrinks
  back into it when the window returns. The window's `ShowAnimation*`/`HideAnimation*`
  (themes: 220/180 ms, offset 10 toward the button, -10 in Prototype-X whose taskbar is at
  the top) fade and slide the background; `Thumb::ApplyThumbnail` scales the DWM content
  (55 % to 100 %, pinned to the button's side) and its opacity on the same curves, driven by
  `Window::RequestFrames`. A restored window's thumbnail moves to `mClosing` and is deleted
  by the 120 ms timer once `IsGone()`. The exit starts about 180 ms after the restore:
  `EVENT_SYSTEM_MINIMIZEEND` arrives when Windows' own restore animation ends.
  **Desktop layers:** the icon group covers the whole desktop and is OnDesktop too, and each
  OnDesktop window used to restack itself right above the desktop, so the icons and the
  thumbnails took turns at the bottom and every other click on a thumbnail landed on the icons
  (found with a read-only `WH_MOUSE_LL` monitor logging the window under each press and
  LiteStep's capture). `<Prefix>DesktopLayer <n>` (default 0, read in `Window::Initialize`,
  kept as the window property `LSDesktopLayer` = n+1) keeps an OnDesktop window above every
  OnDesktop window of a lower layer; the themes set `MinimizedShelfDesktopLayer 1`.
  `DesktopInsertAfter` climbs from the background over shadows, hidden windows, the window
  itself and lower layers. Check without the mouse: minimize a window of your own process and
  compare the z-order positions of `MinimizedShelf` and `MIcons` while restacking each.
  **Lost mouse capture:** a press on the icon group starts a rectangle selection that holds
  the capture, and the right press that opens the menu is one. A capture that ended without
  its release (taken by another window, a drag) left `Window::mCaptureHandler` set and the
  selection open, so the next click (the first one on the menu or a thumbnail) went to the
  icons. Now `Window` clears the handler on `WM_CAPTURECHANGED`, `TileGroup` cancels the
  selection on it (and a press during a stale selection starts a new one), and `Popup::Show`
  releases a capture held by any non-popup window. Checked without the mouse
  (`WM_RBUTTONDOWN` posted to MIcons, then `!PopupContext`, read `GetGUIThreadInfo`).
- Build with `/nr:false` when waiting for MSBuild to finish: `/m` leaves worker nodes
  (`MSBuild.exe`) running for reuse, so "wait until MSBuild exits" never ends. Never pipe
  MSBuild's output through a command that can be moved to the background: when nobody reads
  the pipe any more, the `cl.exe` processes block writing to it and hang with no CPU. Write to
  a log (`/flp:LogFile=...`) and start it with `Start-Process -PassThru` + `WaitForExit(ms)`.
  For a fix in a few modules, build only their `.vcxproj` (ModuleKit first,
  `/p:SolutionDir=<repo>\ /p:BuildProjectReferences=false`): seconds instead of minutes. A
  change in a ModuleKit header recompiles every module; a change in a `.cpp` only relinks.
- **Taskbar animation:** `<Taskbar>AnimationDuration` (ms) slides task buttons to their new
  place when tasks are added/removed (`TaskButton::SetTarget/StepAnimation`, timer in
  `Taskbar`). The thumbnail's own `ThumbnailAnimate` and the popup `ShowAnimation*` settings
  are theme-only.
- **Animations paced by the display (`ModuleKit/FrameClock`):** every animation (window
  entry `ShowAnimation*`, `SetAnimation` moves, the taskbar slide, the VWM transition) steps
  once per refresh. While anything is subscribed, a thread waits on `DwmFlush()` and posts
  the registered message `LiteStepTNG.FrameTick` (`FrameClock::Message()`); a window has at
  most one tick queued and must `FrameClock::Ack` it, so a busy UI thread drops frames
  instead of queueing them. No subscribers = no thread. `Window::RequestFrames/StopFrames`
  forward ticks to a `MessageHandler`; `LSModule::DeInitalize` stops the clock. New
  animations should use this, not `SetTimer` (rounded to ~15.6 ms), and measure progress
  with `StopWatch` (QPC), not `GetTickCount64` (same 15.6 ms steps). Before, moves repainted
  in a loop blocked on vsync inside `EndDraw`. Measured on a 74 Hz monitor: 13.3–13.5 ms
  per step, nothing posted once the animation ends.
- **Classic module names load nModules (litestep, `ModuleResolver.{h,cpp}`,
  `ModuleManager.cpp`; 2026-11-27):** `ModuleManager::_LoadModules` reads the `*ModuleAlias`
  lines (`_ReadAliases`, first per name wins), then queues the `LoadModule` lines, then the
  `*NetLoadModule` and `*NetInstallModule` lines (before, `SettingsFileParser.cpp` only logged
  those). Every location goes through `_MakeModule` -> `ModuleResolver::Resolve` (rules in §5
  "Theme installation"); `_QueueModule` drops a second line that resolves to the same file.
  Each substitution, fallback and skip is written with `Logger::Log` (`Modules: ...`).
  `ModuleResolver` uses only the standard library, so `tools\tests\module_resolver_test.cpp`
  builds it with g++ or `zig c++` (`test_module_resolver.py`, skipped without a compiler).
  `tools\tests\fixtures\theme-classic-demo\` is a scratch theme for checking it in a running
  shell: `*NetLoadModule label-1.99` (mapped), `*NetLoadModule geekamp-1.9.7` (no alias, not
  installed: skipped) and no Core line, so Core.dll must be loaded implicitly; after switching
  to it, `Core.dll` and `Label.dll` must be in litestep's modules and litestep must own no
  `#32770` dialog window. `smoke-test.ps1` counts aliased modules among the ones it expects
  loaded.
- **Stability and speed audit (2026-11-28):** measured on the running shell, then fixed.
  - **Idle paint loop (the big one).** Every ModuleKit window was created with
    `WS_EX_COMPOSITED` (GDI double buffering, from the original nModules). With it a
    `WM_PAINT` is only over for Windows after `BeginPaint`/`EndPaint`, which a Direct2D window
    never calls: once a window had a pending area that could not be validated (the hidden OSD
    after its first use; the desktop icons) it got `WM_PAINT` about 32 times a second for
    ever, and so did the windows stacked with it. Five windows painted 32 times a second each
    while idle; the UI thread was out of its message loop 26-70 % of the time, with the
    low-level mouse and keyboard hooks on it. The style is gone (`Window.cpp`, TaskSwitcher),
    a `WM_PAINT` for a hidden window or with an empty update area goes to `DefWindowProc`, and
    a paint whose device resources fail is validated instead of retried for ever. After: 99 %
    of the samples in the message loop, 2-3 % of a core idle (was 7-9 %, 18 % with the loop
    unthrottled). Do not bring `WS_EX_COMPOSITED` back.
  - **How it was found** (reuse it): a sampler that suspends the UI thread, reads RIP and the
    stack and resumes (no symbols needed: the chain of modules is enough to see "blocked in
    Present"), then a temporary per-window `WM_PAINT` counter in `Window::HandleMessage`
    written to a file every 10 s. Process CPU alone hid it: a thread waiting for vsync uses
    none.
  - Paint: render targets present immediately (`D2D1_PRESENT_OPTIONS_IMMEDIATELY`; the default
    waits for the next refresh inside `EndDraw`); a dynamic-text notification only repaints a
    label whose text changed, and only invalidates (`Window::sDeferredRepaints`), so labels
    sharing a window paint once per tick.
  - TaskBar: a redraw with the same icon handle or title does nothing (a terminal animating
    its title redrew ten times a second); the scan for minimized windows runs once a second,
    not four times.
  - HotKey: the keyboard-hook fallback posts `WM_FALLBACKHOTKEY` instead of running the
    command inside the hook (Windows drops a hook slower than `LowLevelHooksTimeout`).
  - litestep: `LM_RECYCLE` only sets a flag and closes any menu; `Run()` recycles between
    messages (it used to unload the DLL whose modal loop was on the stack). A module whose
    init fails is pinned, not unmapped. `FullscreenMonitor`: `m_bReHide` is consumed (it
    re-hid the modules every 100 ms after the first recycle) and one fullscreen window leaving
    no longer forgets the others on that monitor. `litestep.log` rotates at 1 MB
    (`litestep.old.log`).
  - Lifetimes: `Window::SetText` releases the parsed text (it deleted it, leaving Core a
    dangling user); Core's loader threads hold a reference to Core.dll and
    `FileSystemLoaderShutdown` runs at unload; TaskSwitcher's `WM_GETICON` callback checks the
    thumbnail still exists; StartMenu released an `IExtractIconW` twice;
    `Utilities/ThreadStop.h` `JoinOrAbandon` bounds the joins of the media, notification and
    brightness threads, and the WinRT calls of the media thread wait three seconds at most.
  - Other programs: activating or raising their windows is asynchronous
    (`SWP_ASYNCWINDOWPOS`, `ShowWindowAsync`), `ForceForeground` does not attach to a hung
    window, and Icon listens to the clipboard (`AddClipboardFormatListener`) instead of being
    a link in the viewer chain. `[Time('...')]` checks its format first (`wcsftime` ends the
    process on an unknown conversion).
  - Second pass, same day: a program is started on a thread of its own (`LSExecuteExW`;
    `ShellExecuteEx` blocked the UI thread from tens of ms to seconds, and the caller now
    always gets "started"); a task button's system menu is shown by the module's window from
    handles only (`TaskButton::ShowMenuFor`: the button or the whole taskbar can be deleted
    while the menu's loop runs); AppBar notifications go through `SendMessageTimeout` from a
    list of values, not of `AppBar` pointers; `WM_COPYDATA` blocks for tray icons and bangs
    are checked for size and the bang strings terminated in a copy; the 120 ms thumbnail
    timer only re-places a thumbnail whose button moved (everything once a second); a state
    only builds a path geometry when a corner is rounded.
  - Checked: window snapshot equal, smoke test, unit tests, screenshots. Provoked on the
    running shell without the mouse: `!nLabelSetText` over a `[Time]` text with an invalid
    format (survived; whether the label took the text was not looked at), `!Execute
    [charmap.exe]` (started), `WM_RBUTTONUP` posted to `MTasks` (a `#32768` menu appeared,
    `WM_CANCELMODE` closed it), `!Recycle` alone and with that menu open (same process, menu
    closed, windows equal). Threads and handles do not grow from one recycle to the next
    (113-122 threads, about 1900 handles; 88 and 1450 on a fresh start).
  - **One Direct3D device for the whole process** (third pass, same day). A top-level window
    was an `ID2D1HwndRenderTarget`, which makes a Direct3D device of its own, and the graphics
    driver starts about five threads for each. Now `Factories::GetDevices` gives every module
    the same `ID3D11Device` (created single-threaded, with no driver worker threads; handed
    from module to module as the property `LiteStepTNG.SharedD3D11Device` of LiteStep's main
    window, which keeps a reference, so it survives a recycle) and each module's own
    `ID2D1Device` on it (a module has its own Direct2D factory). A window draws through an
    `ID2D1DeviceContext` on a swap chain (`CreateSwapChainForHwnd`, bit-block model, one
    buffer, `SEQUENTIAL`: the buffer keeps what was drawn, so a paint still redraws only its
    update area, and DWM takes its alpha as it did the render target's) and presents with
    `Present(0, 0)`. A lost device (`DXGI_ERROR_DEVICE_REMOVED` / `RESET`) makes every window
    of the module drop its resources (`Window::HandleDeviceLost`); a lost shared device is
    replaced by whoever asks next. Measured on a fresh start: 42 threads (was 88), about 1000
    handles (was 1450), 152 MB private (was 248). One device per module was tried first and
    was worse than before (60 driver threads for 12 devices, 124 without the single-threaded
    flags): the gain is in sharing it across the DLLs. Checked: screenshots equal to the old
    renderer (bars, cut corners, a popup, icons), window snapshot equal, two recycles, smoke
    test. Not checked: a real device loss, a remote session.
  - **Shadows are kept** (`DropShadow::Cache`): the soft shadow of a text (in the state's
    `WindowData`, reset with the text layout) and of an overlay picture (in the `Overlay`) is
    rendered once into a bitmap and drawn from it; it is made again when its source, size,
    blur, colour, render target or the device changes
    (`DropShadow::DeviceResourcesDiscarded`). The icons' area was the same to the pixel
    before and after (largest difference 4 of 765).
  - `tools\tests\test_thread_stop.py` builds and runs a test of `ThreadStop::JoinOrAbandon`
    (it includes the header by path: `modules\Utilities` as an include folder puts its
    `Math.h` in front of `<math.h>`).
  - **A program that is not responding** was provoked with `tools/tests/manual/hung-window-clicks.ps1`
    (it starts `hung-window.ps1`: a minimized window whose thread then sleeps; once
    `IsHungAppWindow` says so, it posts a click to that window's thumbnail, a left and a
    right click to its task button, and pings the shell with `SendMessageTimeout` after
    each): the shell answered in 0-2 ms every time and the system menu opened and closed.
    Two things learnt writing it: a window of a process started hidden is not found by its
    title here, so the test window writes its handle to a log; and the thumbnail to click is
    the one that was not there before the test window, never "the rightmost" (a first
    attempt restored one of the user's windows that way).
  - **The late icon reply after Alt+Tab** was provoked with
    `tools/tests/manual/alt-tab-late-icon.ps1`: with a hung window in the list it shows the
    switcher and hides it at once, twice (the second switch returns to the window that was
    active), then ends the hung program, which delivers the pending replies to thumbnails
    that no longer exist. It takes the foreground, so it waits for `-IdleSeconds` without
    keyboard or mouse and only then makes the hung window. Run on 2026-11-28 after 47 s
    idle: switcher shown and hidden both times, the shell answered in 0 ms, the foreground
    went back to the original window, LiteStep was the same process afterwards.
  - The keyboard-hook hotkeys (Win+Shift+1..4, Win+Ctrl+arrows, Win+Shift+S) cannot be
    provoked by a test: the hook ignores injected keys, so they need a real key press. The
    user tried them on the final build on 2026-11-28: they work.
- **Tiling and the active window's border (new module `modules/Tiling`, `Tiling.dll`;
  2026-11-29):** both off unless a theme asks (Aurora: the border on, tiling on Ctrl+Alt+T).
  Keys and bangs are listed at the top of `Tiling\ModuleEntry.cpp`.
  - **Border** (`Border.cpp`, `TilingBorder true`, `TilingBorderColor|Width|Radius|Gap`): a
    window of its own shaped as a ring (a window region), layered, click-through
    (`WS_EX_TRANSPARENT`), kept right above the active window and outside its visible edge
    (DWM's extended frame bounds), so the mouse reaches the window's invisible resize border
    under it. No ring for a maximized window or one that covers its monitor. It is painted in
    `WM_PAINT` with `BeginPaint`: a `WM_PAINT` that only validated left everything unpainted
    except what the first show had erased, and only the top edge had colour (found by
    `tools\tests\manual\tiling-border.ps1`, which samples the four edges; it takes the keyboard
    for two seconds and so waits for an idle machine).
  - **Tiling** (`TilingEnabled true`): `TilingLayout Dwindle|MasterStack|Columns|Grid|Monocle`,
    `TilingRatio`, `TilingOuterGap`, `TilingInnerGap`, `TilingNewWindow End|Master`. What is
    tiled: visible, resizable top-level windows with a title bar that are not minimized,
    maximized, owned, tool windows, cloaked, LiteStep's own, run as administrator (as in Frames:
    Windows refuses to move them and says nothing), or parked by nVWM (outside every monitor).
    `TilingDefault Tile|Float` and `*TilingRule Float|Tile Class|Exe|Title <text>` (first match
    wins) choose; `TilingDefault Float` plus `Tile` rules is how it was tested on a desktop in
    use without touching the user's windows.
  - The rectangles are `TilingLogic.cpp` (std-only, `test_tiling_logic.py`): never overlapping,
    inside the work area, odd pixels to the last row or column. A window is placed by its
    *visible* rectangle: `WithInvisibleBorder` grows the target by the margins between
    `GetWindowRect` and the extended frame bounds.
  - **When it lays out**: only when the set or order of a monitor's tiled windows changes
    (show, hide, destroy, minimize, cloak events, a 1 s watchdog for maximize and monitor
    changes), on a bang, or when a drag ends (`EVENT_SYSTEM_MOVESIZEEND`: the window changes
    places with the one under the mouse, and everything snaps back). Not on every move: a
    window with a minimum size never reaches its rectangle and would be moved for ever.
    Moves are `SWP_ASYNCWINDOWPOS`.
  - **`!TilingOff` puts every window back** where it was before it was first tiled. That place
    is kept on the window itself (properties `LSTileHomePos` / `LSTileHomeSize`, 32 + 32 bits
    each, plus a bias so a stored value is never 0), so it survives a recycle; on unload the
    windows stay where they are.
  - Checked with three test windows (2026-11-29): Dwindle with 10 px gaps to the pixel, the
    relayout when one closed, `!TilingOff` back to the exact first rectangles, `!TilingOn`.
    The border: the four edges pure red in the manual test. **Not checked**: real programs
    (minimum sizes, Electron), the drag swap, `!TilingLayout|Ratio|Swap|Focus|Float` (they act
    on the monitor of the active window, which was the user's), several monitors, nVWM desktop
    switches while tiled.
  - To load a module that the selected theme does not load, for a test:
    `litestep.exe "!ReloadModule <run folder>\Tiling.dll"` (there is no `!LoadModule` bang), after
    a `!Recycle` that has read its settings from personal.rc. A `LoadModule` line in personal.rc
    would come before the theme's `Core.dll`.
- **Updates (new module `modules/Update`, `Update.dll`; 2026-11-29):** loaded by both themes
  right after Notify. Keys, texts and bangs at the top of `Update\ModuleEntry.cpp`.
  - **What a copy is:** `version.txt` next to litestep.exe (from `package.ps1`). No file = a
    development copy (the run folder of this machine): never checked by itself, `!UpdateCheck`
    says so. Only a copy in the folder the installer recorded (HKCU `...\Uninstall\{6F0B3C2E-
    8D41-4E7A-9C55-2B7A1E4D9F30}_is1`, `InstallLocation`) installs by itself; a zip copy gets
    "click to open the download page".
  - **Checking:** a worker thread asks `https://api.github.com/repos/<repo>/releases/latest`
    (WinHTTP, `Net.cpp`; https only, 20 s timeouts, answers and files bounded in size), 120 s
    after loading and then every `UpdateCheckHours` (6) from the last check, kept in
    `HKCU\Software\LiteStepTNG\Update` (`LastCheck`) so recycles do not ask again. The latest
    endpoint leaves out drafts and pre-releases. The same version is announced again after
    `UpdateRemindHours` (24; `NotifiedVersion`, `NotifiedAt`). The rules (versions with
    pre-release order, a strict JSON reader, the checksum list, the stamp, the timing) are
    `UpdateLogic.cpp`, std-only, `test_update_logic.py`.
  - **The box** is nNotify's: `!NotifyShow "app" "title" "text" ["command" ["key"]]` (new in
    Notify; a click runs the command instead of going to an app, an empty command only closes
    the box, the same key replaces the previous box). nUpdate uses the key `nUpdate`, so
    "available", "downloading", "failed" follow one another in one box. `!NotifyClear test` also
    closes these boxes (same made-up id range).
  - **Installing** (`!UpdateInstall`, the box's click): downloads `SHA256SUMS.txt` and the
    release's `LiteStepTNG-<version>-x64-setup.exe` into `%TEMP%\LiteStepTNG-update\`, hashing
    while it writes (BCrypt), and runs the setup only if the hash is the listed one:
    `/VERYSILENT /SUPPRESSMSGBOXES /NORESTART /NOCANCEL /LSUPDATE=1 /LOG=...\setup.log`. The
    installer's update mode (§2) moves the files in use aside, installs, then closes every
    LiteStep of the folder with `!Quit keepshell` (`LR_QUIT_KEEPSESSION` in `lsapidefines.h`:
    `m_bHandShellToExplorer` stays false, `Stop()` only closes its handle to the host) and makes
    sure the new one runs (Windows restarts a session shell itself), which finds the host
    (`_FindRunningShellHost`). A release without `SHA256SUMS.txt` (0.26.5 and earlier) is
    never installed, only offered as a page. The checksums come from the same release, so they
    catch a broken or swapped download, not a compromised repository (the setup is not signed).
  - `[LiteStepVersion]` gives the stamp's version, `dev` without one. The menus have *Check for
    updates* (`TxtCheckUpdates`) under Themes / Scale.
  - **Checked** (2026-11-29, session shell): `!UpdateCheck` on the development copy (the
    "development copy" box); with a test `version.txt` saying 0.26.4, against the real GitHub:
    0.26.5 found and offered as a page (not installed here); `!NotifyShow` replacing by key and
    a click on a box with no command closing it without running anything;
    `tools\tests\manual\update-net.ps1` (Net.cpp and UpdateLogic built on their own: the real
    0.26.5 setup downloaded through GitHub's redirect, its hash equal to `Get-FileHash`, a too
    small limit and plain http refused); `tools\tests\manual\update-installer.ps1` (the real
    `.iss`, `/DTestBuild`, built around two versions of a stand-in litestep.exe that logs what it
    is asked and which version it is, installed under %TEMP% with no task; 2026-11-30: an update
    with the stand-in running replaced its file in use; with a job restarting the stand-in as
    soon as none runs, as Windows does for the session's shell, the update ended with exactly
    one copy of the new version; an update made to fail (a file held open) put the moved files
    back and left the running copy alone; the uninstall sent `!Quit`; the user's Shell and Run
    values unchanged. The same test against the 0.26.6 `.iss` (`-Script`) failed as the user
    saw: "file in use", Abort, the old version running twice); `!Quit keepshell` on the real
    session (LiteStep gone in
    1.3 s, ShellAppRuntime the same process, no explorer.exe, a new litestep took the session
    with the video wallpaper playing). **Not checked:** a whole update from one published
    release to the next (the first release with nUpdate is the first that can be updated; the
    next tag is the real test), the installer's update mode over Explorer, a proxy that needs
    credentials, GitHub's rate limit (60 unauthenticated requests an hour per address: a check
    every six hours is far below it).
  - Testing gotcha: in PowerShell 5 `Start-Process -Wait` also waits for the process's
    children. The update's setup starts LiteStep as one, so a test that waited with it hung
    until the stand-in quit; wait on `(Start-Process -PassThru).WaitForExit()`.
- **StartMenu `.icon=` parsing:** `StartMenu/ModuleEntry.cpp` now parses a leading
  `.icon="file,idx"` token on menu entries (previously only nPopup did), passing the icon to
  Command/Folder items.
- Other touched files (see `git diff --stat`): `litestep/litestep.cpp`,
  `Popup/ContentPopup.*`, `Popup/ModuleEntry.cpp`, `SysTray/Tray.cpp`, `HotKey/ModuleEntry.cpp`,
  `lsapi/*`, `step.rc` — supporting the above and theme wiring.

---

## 7. Gotchas / lessons

- **Read the source before writing a feature.** The popup date/time box needed no code — the
  Popup module already evaluated `[Time]` in InfoItems. Grep first.
- **Aspect ratio differs from the preview.** The reference is 1024×768 (4:3); development
  was done on an ultrawide (21:9) monitor. Element positions use `100%`-relative coordinates, so judge the match
  by relative placement (edges/corners) and styling, not by pixel-identical coordinates.
- **Build logs** (`build*.log`) and `step.rc.bak-*` in the working tree are throwaway; don't
  commit them.
- **The V8 in Core is switched off.** `Core\Scripting.cpp`'s `InitV8` returns false and the
  copy under `External\v8` speaks the 2013 API: "V8 is embedded" does not mean themes can be
  scripted. The 2026-11-29 roadmap chose declarative pieces in `.rc` (meters, month view,
  panels) instead; a small engine (QuickJS-ng) is a later option.
- **A changed ModuleKit header rebuilds every module (about four minutes).** Batch such changes
  and build once; a module of its own (`Label`, `Tiling`) builds in seconds.
- The user authorized source changes to achieve parity ("Si necesitas cambiar el source
  hazlo"). Prefer a robust source fix over a theme-only workaround when the bug is in the
  engine (e.g. the `lines=0` clamp vs. just resizing the bar).

---

## 8. Known remaining / open items

- **UWP apps (Settings, Calculator, `ms-settings:` links) do not open with litestep as
  shell — RESOLVED 2026-11-21 by making Explorer the shell (§3); kept for the record.** The popup launches them fine (`SystemSettings.exe`
  starts) but the `ApplicationFrameWindow` stays DWM-cloaked (`DWMWA_CLOAKED` = 2, shell
  cloak); only explorer's immersive shell uncloaks it. Classic Win32 and packaged-Win32
  apps (Control Panel, Snipping Tool, Terminal, Notepad) open normally. What was tried:
  - Uncloaking from another process: `DWMWA_CLOAK` → access denied; `WCA_CLOAK` → no effect.
  - Explorer started in shell mode next to litestep (temporary HKCU `Shell` flip): taskbar
    and Progman appear, but no UWP host, because litestep owns the shell window.
  - `LSSetAsShell false` in step.rc + bare `explorer.exe` (no registry change needed;
    explorer then takes the shell window): frames uncloak but apps hang on the splash, the
    `CoreWindow` never attaches to the frame. Same or worse with `LSDisableTrayService`.
  - Explorer alone (litestep not running): Calculator loads fine.
  So litestep's presence in shell mode blocks explorer's immersive shell; the cause inside
  litestep is not identified (not the shell window, not the tray service). Untested next
  step: explorer as the real Winlogon shell with litestep in overlay mode.
  **Workaround used then (replaced on 2026-11-25 by `ms-settings:` pages in
  `config\menus\windows-settings.rc`, now that Explorer is the shell):** the config menus used classic Win32
  panels instead of `ms-settings:` — `control.exe` + `sysdm.cpl`, `mmsys.cpl`, `ncpa.cpl`,
  `timedate.cpl`, `intl.cpl`, `appwiz.cpl`, `powercfg.cpl`, `main.cpl`, `firewall.cpl`,
  `/name Microsoft.NetworkAndSharingCenter`, `/name Microsoft.UserAccounts`, `sndvol.exe`,
  `rundll32 sysdm.cpl,EditEnvironmentVariables`, and the `explorer.exe shell:::{GUID}`
  folders for Devices and Printers / Desktop Background. All verified to open a real
  window on Windows 11. `desk.cpl` redirects to the Settings app and `bthprops.cpl`
  errors, so Display, Bluetooth and Windows Update have no working entry.
  `litestep.exe !Bang` from a command line does not reach the running instance here
  (its `FindWindow` for the main window fails), so it cannot be used to test bangs.
  Gotcha: `explorer.exe ms-settings:` launchers linger as stuck processes. (Shell mode
  and its start-up prompt were removed on 2026-11-26, §3.)
- **Do not synthesize mouse input while the user is at the machine** (they are usually
  using it): a test right-click landed on their browser. Verify with `WindowFromPoint` that
  the target belongs to litestep, and prefer screenshots of what the user already has open.
- Click paths of the 2026-11-21 media/slider/VWM work (player buttons, slider drag, desktop
  switching) were built and load correctly but were only verified passively (knob follows
  the track and the volume); the user tests the clicks.
- `modules/Popup/ContentPopup.cpp` has a `TODO(human)` in `FormatThemeTitle` (how to mark
  the active theme in `!PopupThemes`); the lslnk popup title position inside the white
  header box (`MMMenuLnk*` in theme.rc) was not visually verified.

- **Theme installation follow-ups** (§5 "Theme installation", §6 resolver): the downloader
  exists (`tools\fetch-theme.ps1`) but no theme's manifest has a real `url` yet, and it has
  only run against local files; a 32-bit DLL named
  by a `LoadModule` line still shows `Module::Init`'s modal (only `*Net` lines are skipped);
  translating classic module configuration is a non-goal. (A classic theme without Core now
  gets it implicitly, see §5.)

- Full side-by-side screen-vs-preview parity was still being tightened at last session end;
  the structural match is complete (all elements present, placed, and styled). Residual
  differences are PNG-skin micro-details, not layout or function.
- `modules/TaskBar/Taskbar.cpp` (the `lines` clamp) is the only code change ready to commit
  on its own merits; the rest are theme assets/config under `themes\LiteStep Enhanced\`
  plus the feature source above.
