# Program launcher: type to find and run a program (Launcher module)

## Why
The user wants to find and start a program from the keyboard, "como un spotlight, pero con
el diseño del tema, que pueda levantar con la combinacion de teclas Win+Spacebar", as "un
nuevo modulo". Today a program is started through the menus (several clicks) or through
Windows' own Start search, which opens Windows' UI instead of LiteStep's and is not there at
all when LiteStep is the session shell.

## Goals
- A new module `Launcher.dll` (`modules\Launcher\`), loaded by every theme and styled by each
  theme in its own `launcher.rc`.
- Win+Space shows a box in the middle of the screen with a text field. Typing filters the
  installed programs as you type; Up/Down choose, Enter starts the chosen one, Esc closes.
- It searches **programs only** (the user picked this scope): everything in the shell's
  Applications folder (classic and Store apps), plus the shortcuts in the run folder's
  `favorites\` and `games\`.
- It looks like the theme: in LiteStep Enhanced, the popup frame, `popupnorm`/`popupselect`
  rows, the pixel font, uppercase text.
- Works on top of Explorer and as the session shell.

## Non-goals
- No file search, no web search, no calculator, no bangs or menu entries as results.
- No rich text editing: no selection, no mouse caret placement, no undo, no inline IME
  composition (see "Text field").
- No fuzzy (typo-tolerant) matching.

## Anti-goals
- The shell must never stall: enumerating the Applications folder and extracting icons
  (about 2.5 s cold for all icons, measured for `!PopupApps`) never run on the UI thread,
  where the low-level mouse and keyboard hooks live.
- Opening must feel instant: the box appears at once on Win+Space, with or without the index
  ready. No waiting row for 2 seconds on first use.
- Idle costs nothing: no timer and no thread while the box is hidden.
- It must not look like a Windows control dropped on the theme.

## Approaches
1. **Own module, everything drawn by ModuleKit (chosen by the user).** A top-level `Drawable`
   with child parts for the text field and the result rows; the module handles the keys
   itself. Looks native in every theme; the matching logic is std-only and tested like
   `OsdLogic`. Cost: the text field has to be written (kept basic).
2. **Type-to-filter inside `!PopupApps`.** Little code, but it stays a menu at the cursor
   with one window per app (hundreds); the user already had that list removed from the theme
   as too long. Not a launcher.
3. **Own module with a native `EDIT` control.** Selection, clipboard and IME for free, but a
   GDI child window on a Direct2D swap-chain window takes neither the skin nor the alpha, and
   the pixel font would render differently from the rest: the opposite of "con el diseño del
   tema".

## What it looks like
```
┌──────────────────────────────────┐
│  FIRE_                           │   LauncherInput (+ LauncherCaret)
├──────────────────────────────────┤
│ ▣ FIREFOX                        │   LauncherItem, Selected state
│ ▣ FIREWALL DE WINDOWS            │   LauncherItem
│ ▣ CAMPFIRE                       │
└──────────────────────────────────┘
```
Empty query: the field shows a dimmed placeholder (`LauncherPlaceholderText`) and the rows
show the programs started most often from the launcher (none the first time: only the field).
The box is as tall as the field plus the rows it shows, at most `LauncherMaxResults` (8).
A query with no match shows one row with `LauncherEmptyText`, not selectable.

## Behaviour (my calls unless marked "user")
- **Hotkey (user):** `*HotKey WIN SPACE !LauncherToggle` in `config\hotkeys.rc`, so every
  theme gets it and `personal.rc` can add another. Win+Space is Windows' "switch input
  language": `RegisterHotKey` is expected to fail and nHotKey's keyboard-hook fallback to
  take it, as it does for Win+Shift+1..4. The user was told they lose that Windows shortcut
  (Win+Ctrl+Space and Alt+Shift remain) and went ahead. `SPACE` is a key name nHotKey knows.
  The hook ignores injected keys, so only a real key press can verify the hotkey; everything
  else is tested through the bangs.
- **Start must not open (nHotKey change, my call).** Every fallback hotkey verified so far
  has a second modifier (Shift, Ctrl), and that key press is what stops Explorer from
  opening Start when Win is released. With Win+Space the hook swallows Space, so Explorer
  sees a bare Win press: Start would open and take the foreground, closing the launcher at
  once. Fix in `HotKey\ModuleEntry.cpp` `LowLevelKeyboardProc`: when it swallows the key of
  an entry whose only modifier is Win, it injects a press and release of the unassigned key
  `0xE8` (`SendInput`; the hook already passes injected keys through), which Explorer counts
  as "a key was pressed with Win". This also covers `WIN X`. **This is the first thing to
  build and have the user try with real keys**, with a stand-in command
  (`*HotKey WIN SPACE !OSDShow "..."`), before the module exists: Start stays closed, the
  input language does not change. If it cannot be made to work, stop and ask the user for
  another combination.
- **Bangs:** `!LauncherToggle`, `!LauncherShow`, `!LauncherHide`, `!LauncherRescan`.
- **Where:** centred horizontally on the work area of the monitor under the mouse, top edge
  at `LauncherTop` (default 25 %) of that work area's height, so the box grows downward as
  rows appear without the field moving. Size from the theme (`LauncherWidth`, row heights) in
  layout units, at that monitor's scale (`Scale::ForMonitor`, as `OsdWindow::Place` does).
- **Focus:** ModuleKit windows are `WS_EX_NOACTIVATE`. Like `Popup.cpp`, the launcher removes
  that style from its window and takes the foreground with
  `WindowActivation::ForceForeground` when shown; it needs real keyboard focus, since it
  reads `WM_CHAR`/`WM_KEYDOWN` (litestep's loop already calls `TranslateMessage`). It
  remembers the window that had the foreground and gives it back when closed without
  starting anything.
- **Closing:** Esc, the toggle, starting a program, or losing activation
  (`WM_ACTIVATE` with `WA_INACTIVE`: Alt+Tab, another window taking the foreground), or a
  mouse press outside the box. The last one does not rely on activation: for popups that
  alone left them open on top of Explorer (`Popup.cpp`, AGENTS.md §3), so the launcher does
  what Popup does, a `WH_MOUSE_LL` hook installed only while the box is visible that posts a
  close for any button press outside its window, removed on hide and at unload. Closing
  clears the query. Entry/exit use the window's `ShowAnimation*` /
  `HideAnimated`.
- **Fullscreen:** when a fullscreen program is active (`LM_FULLSCREENACTIVATED` for the
  monitor under the mouse), the toggle does nothing: stealing the focus from a game is worse
  than no launcher. The module tracks that message only for this; its window is hidden
  anyway.
- **Keys:** printable characters append; Backspace deletes one character, Ctrl+Backspace the
  last word; Ctrl+V appends the clipboard's text up to the first line break; Up/Down move the
  selection and wrap; Enter starts the selected row; Esc closes. The first row is selected
  after every query change. The query is limited to 64 characters.
- **Mouse:** hovering a row selects it, a click starts it.
- **Starting:** an Applications-folder entry is started with `LSExecuteEx` on
  `shell:AppsFolder\<parsing name>` itself (ShellExecute resolves it in-process), a shortcut
  file with `LSExecuteEx` on its path; both are already asynchronous (`LSExecuteExW` starts
  on its own thread). Not through `explorer.exe "shell:AppsFolder\..."` as `!PopupApps` does:
  in a session shell a new explorer.exe may take the shell window (AGENTS.md §3). Check with
  a Store app (Calculator) and a classic one; if the direct form fails for either, fall back
  to Popup's command. The box closes first, without restoring the old foreground window.
- **Both modes are required.** The user's machine runs LiteStep as the session shell
  (Winlogon `Shell` = litestep, ShellAppRuntime as the host), so that is where it is
  verified first; on top of Explorer is what a fresh install gets. Nothing in the design
  needs Explorer. In the session shell there is no Start menu and Windows' language switch
  may not exist either: the `0xE8` key is harmless there.

## Text field
`LauncherInput` is a child part whose text is the query (or the placeholder, drawn with the
`Placeholder` state's colour). `evaluateText` is false everywhere in this module: program
names may contain `[brackets]`. The theme's `TextUppercase` then applies by itself.

`LauncherCaret` is a small child part (a filled rectangle, theme-sized) placed right after
the query's text and blinking at `GetCaretBlinkTime()` while the box is visible (a callback
timer, stopped on hide). The caret is always at the end: there is no cursor movement. The
text's width comes from `Window::GetDesiredSize`, which already measures a window's text.
Key messages go to the child under the mouse first: the parts pass them on to the box.

IME (zh/ja): the system's default composition window is used and the committed characters
arrive as `WM_CHAR`. Not inline, not styled. Accepted.

## Index
`AppIndex` owns a worker thread (own STA, pins the module, stopped with
`ThreadStop::JoinOrAbandon` at unload) started when the module loads:
- Enumerates `FOLDERID_AppsFolder` exactly as `Popup\ContentLoader.cpp` `ReadApps` does, but
  **without icons**: display name + parsing name. Then the files directly in
  `$LiteStepDir$favorites\` and `$LiteStepDir$games\` (display name without extension,
  command = the path). A missing folder is skipped.
- A favourite or game whose normalised name equals an Applications-folder entry's is dropped
  (the favourites are seeded from the taskbar pins, so most are duplicates).
- **Added during the build:** the Applications folder leaves out some Start Menu shortcuts
  (the user reported programs missing; three on their machine). The Start Menu folders
  (user and common, Startup skipped) are walked after it, and a shortcut is added unless its
  shell display name is already listed.
- The finished list is posted to the module window and swapped in on the UI thread; a list
  for an older generation is dropped. Searching before the first list arrives shows no rows;
  when it arrives while the box is open, the current query is run again.
- **Freshness:** on every show, if the index is older than `LauncherRescanSeconds` (60), a
  rescan starts in the background and swaps in when done; the box shows the old list
  meanwhile. `!LauncherRescan` forces one. No shell change notifications.
- The code is a copy of the small enumeration, not a shared library: `ContentLoader` is tied
  to Popup's `ContentEntry` / `Favorites`. Do not refactor Popup for this.

**Icons** are loaded only for the rows on screen: the UI thread asks the worker for the
icons of the visible entries (by entry id + generation); the worker gets them
(`SHGetFileInfo` with the PIDL or path, at the row's icon size x scale) and posts each back;
the row gets it with `Window::AddOverlay(HICON)`. Icons are cached per entry (up to 64, least
recently shown dropped, `DestroyIcon` on drop and at unload). A row whose icon has not
arrived shows its text only. Requests for rows no longer shown may be skipped.

## Matching (`LauncherLogic`, std-only)
`modules\Launcher\LauncherLogic.{h,cpp}`: standard library only, tested by
`tools\tests\launcher_logic_test.cpp` + `test_launcher_logic.py` (g++ or `zig c++`, like
`OsdLogic`).
- **Normalise** name and query: lower case, Latin accents folded to their base letter through
  a small table (so `camara` finds `Cámara`), runs of spaces collapsed, trimmed. Other
  scripts are compared as they are.
- The query is split into words; **every** word must match the name. A word matches at tier
  0 when the name starts with it, tier 1 when a word of the name starts with it (words are
  split at spaces and punctuation), tier 2 when the name merely contains it. An entry's tier
  is the worst of its query words' tiers.
- **Order (user approved the outline):** tier, then more launches from the launcher first,
  then the shorter name, then alphabetical.
- Empty query: the entries with a launch count, most launched first.
- Functions: normalise, score one entry, and "top N for a query" over a list of
  (name, launch count). A few hundred entries: a linear scan per keystroke is fine.

**Launch counts** live in `HKCU\Software\LiteStepTNG\Launcher\Usage`, one `REG_DWORD` per
entry, named by its parsing name (or file path), read once at load and written on each
launch. Entries that no longer exist are left there.

## Settings
Module: `LauncherMaxResults` (8), `LauncherTop` (25 %), `LauncherRescanSeconds` (60),
`LauncherPlaceholderText`, `LauncherEmptyText` (both in `config\texts.rc` from new texts
`TxtLauncherSearch` and `TxtLauncherNoResults`, added to every `lang\*.rc`; `test_lang.py`
keeps them equal).
Skin (ordinary ModuleKit prefixes): `Launcher` (the box: width, brush, paddings, animations,
shadow), `LauncherInput` (+ `Placeholder` state), `LauncherCaret`, `LauncherItem` (height,
`Hover` and `Selected` states, icon size and text offset), `LauncherEmpty`.

## Themes
Each of the four themes: `LoadModule $LiteStepDir$Launcher.dll` in `general.rc`, a
`launcher.rc` included after `osd.rc`, a line in `shadows.rc`, and `Launcher` in
`theme.json`. LiteStep Enhanced uses `popupframe.png` in `Edges` mode with the popup's
paddings and fonts (`$MMFont$`, size 8, `$MMTextAA$`), `popupnorm`/`popupselect` rows and the
popup text colour; the other three use their popup colours and corner radii. Check each with
`tools\rc_effective.py` (only new `Launcher*` keys and the `LoadModule` line may differ).

## Verification
- Unit tests for `LauncherLogic` (tiers, accents, several words, ordering, empty query).
- `smoke-test.ps1 -IncludeLauncher` (off by default, like `-IncludeDesktopSwitch`: showing
  the box takes the keyboard from whatever the user is typing in for a moment):
  `!LauncherShow` shows the window; `WM_CHAR` posted to it changes the rows (the window's
  height changes); `!LauncherHide` hides it and the foreground returns to the window that had
  it. It never presses Enter. The default run only checks that `Launcher.dll` is loaded.
- On screen (screenshots, no synthetic mouse): the box in each theme, at 100 % and 200 %.
- By the user, with real keys: Win+Space opens and closes it, the input language does not
  switch, typing + Enter starts a program, a click elsewhere closes it.
- The mode this machine is not in at the time (on top of Explorer, where the Start-menu
  question lives) is checked if the user agrees to switch for it; otherwise it is recorded as
  not checked.
- Not expected to be checked: IME input.

## Changed while building
- The messages are `WM_APP + 0x3C0x` (OSD has `0x3B0x`).
- Rows have one extra state, `Selected`: the mouse selects the row it is over, so there is no
  separate hover.
- Tasks 4 and 5 of the plan were built together, to restart the user's shell fewer times.
- Not done: the on-screen check of Glass, Prototype-X and Windows-nModules, and of a scale
  above 100 % (both need the user's OK: they restart or rescale the running shell).

## Left to the builder
- Class and file layout inside `modules\Launcher\` (OSD and Notify are the models: project
  file, `Version.h`, `.rc`, solution entry with a new GUID, `stdcpp17` only if needed).
- How rows are reused or recreated when the result count changes, and the resize under
  `Window::UpdateLock`.
- The exact skin values of the three non-pixel themes.
- `AGENTS.md`: a §6 entry and the repo-layout line, written when the work is verified.
