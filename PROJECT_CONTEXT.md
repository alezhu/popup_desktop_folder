# Project Context — PopupDesktopFolders

Persistent, shared technical knowledge about the project. Agent workflow
rules (commits, changelog, releases, git operations, build commands) live
in `AGENTS.md`; this file records how the project actually works, its
architecture and its non-obvious constraints. Keep it concise, structured
and up to date with the code — see "Project Knowledge and Agent Handoff"
in `AGENTS.md` for what to record here and what not to.

## Overview

- **Project**: PopupDesktopFolders
- **Path**: `E:\Projects\C\popup_desktop_folders\`
- **Version**: `0.1.0` — the single source of truth is the `VERSION` file
  (`VERSION` → CMake → exe version resource → About dialog). Release
  procedure (bumping, tagging) is in `AGENTS.md` under Releases / Version.
- **Stack**: C++20, MSVC (VS 18 2026), CMake (presets `x64`/`x86` ×
  `Debug`/`Release`; also `build.cmd [release]`, `clean.cmd`), ATL
  (`CWindowImpl` / `CDialogImpl` / `CComPtr`). Binaries:
  `bin\<CONFIG>\PopupDesktopFolders64.exe` (x64),
  `PopupDesktopFolders.exe` (x86). Build/test commands are in `AGENTS.md`
  under Build.
- **WTL is NOT used and must not be introduced**: the VS shipment has no
  `atlapp.h` header; `CAppModule` / `CMenu` / `CCoTaskMemPtr` are
  WTL-only — they are absent here and not needed. Use ATL + Win32 only.
- **Repository state**: public GitHub repository
  `alezhu/popup_desktop_folder` (singular name — the local folder is
  `popup_desktop_folders`); `main` is pushed there. Commits still
  happen only on an explicit user command; release steps (bumping,
  tagging) are in `AGENTS.md`. A `vX.Y.Z` tag (must match `VERSION`)
  triggers `.github/workflows/release.yml`: it builds Release
  x64/x86, runs the tests, builds one NSIS installer per arch
  (`installer/installer.nsi` parameterised by `/DARCH=x86|x64`;
  output `Popup-Desktop-Folders-Installer_<version>-<arch>.exe`,
  NSIS + the `nsProcess` plugin are fetched in the workflow), and
  publishes a GitHub Release whose notes are extracted
  from the matching `CHANGELOG.md` section by
  `.github/scripts/extract_release_notes.py` (falls back to
  `[Unreleased]` until the version section is cut). Agent rules are
  in `AGENTS.md` (adapted from `E:\Projects\C\ShiftSwitch\` without
  its "Problem Solved & Architectural Invariants" section);
  technical knowledge is in this file; work is tracked in
  `CHANGELOG.md` under `[Unreleased]`.

### What the program does

Clicking a folder on the Windows desktop shows a popup with the folder's
contents (icons as on the desktop) instead of opening Explorer. Holding
a configurable modifier key (Ctrl/Alt/Shift) opens the folder the usual
way. Files and virtual items ("This PC", "Recycle Bin") are not
intercepted; a shortcut to a folder resolves to the target folder, a
shortcut to a file opens the file.

## Architecture

Sources live in `src/`:

- `main.cpp` — `wWinMain` → `App` (`CApp`).
- `App.h` / `App.cpp` — singleton; `Local\PopupDesktopFolders` mutex
  against a second instance; COM STA; message loop; intercepts
  `TaskbarCreated` → `WM_TRAYICON_RESTORE`.
- `MainWindow.h` / `MainWindow.cpp` — hidden main window (ATL), tray
  (`Shell_NotifyIcon` v4): double-click = Settings; right-click menu
  Settings / About / Exit (`40001` / `40002` / `40003`). Messages: tray
  `WM_APP+1`, `PopupRequest WM_APP+100`, `Close WM_APP+101`
  (see `Messages.h`). Tray callback uses the `NOTIFYICON_VERSION_4`
  encoding: `LOWORD(lParam)` = event, `HIWORD(lParam)` = icon ID,
  `wParam` = anchor point (`GET_X_LPARAM`/`GET_Y_LPARAM`). Checking
  `wParam` against the icon ID is the legacy encoding and silently
  drops all tray events. Exactly one open dialog carries
  `WS_EX_APPWINDOW` at a time (`UpdateDialogTaskbarButtons`, Settings
  preferred; the other's button is restored via the dialog's
  `OnFinalMessage` callback when the preferred one closes), so two
  open dialogs show a single taskbar button. One physical
  right-click delivers **both**
  `WM_RBUTTONUP` and `WM_CONTEXTMENU`; the second event is dispatched
  inside the `TrackPopupMenu` modal loop, so `ShowTrayMenu` is guarded
  by `m_trayMenuActive` for the whole menu → dialog sequence —
  otherwise a nested menu reappears after the dialog closes. The
  Settings/About dialogs are **modeless singletons** owned by
  `MainWindow` (`m_settingsDialog`/`m_aboutDialog`): reopening brings
  the existing window to the front, and the message loop routes
  keyboard input via `IsDialogMessage` (`PreTranslateDialogMessage`).
- `MainWindow` also owns the icon-preload thread: `OnCreate` (and
  the Settings preload toggle, via callback) calls
  `StartIconPreloadIfEnabled()`, which resolves the effective
  icon size and launches `PreloadDesktopIcons` on a `std::thread`;
  the thread initializes COM as an MTA (`CoInitializeEx(nullptr,
  COINIT_MULTITHREADED)` + `CoUninitialize()`) before walking —
  the shell calls there (`SHGetFileInfo`/`SHGetImageList`/
  `SHGetKnownFolderPath`) need an apartment, and without one
  `GetShellIcon` would silently cache a low-quality fallback icon
  forever. `CoInitializeEx` is available transitively via
  `atlbase.h` (App.cpp/MainWindow.cpp use it without extra
  includes; no `ole2.h` despite `WIN32_LEAN_AND_MEAN`).
  `OnDestroy` (and the destructor, defensively) sets the cancel
  flag and joins, so exit never hangs on the walk. `StartIconPreloadIfEnabled()`
  is the single entry point for both settings edges: enabled starts the
  thread, disabled only stores the cancel flag (no join on the UI thread —
  the walk polls it between icons) and the thread is joined lazily before
  the next start or at exit.
- `MouseHook.h` / `MouseHook.cpp` — `WH_MOUSE_LL`. Two modes:
  - *Double* (default): 1st click passes through (selection), 2nd click
    within `GetDoubleClickTime`/distance is swallowed →
    `PopupRequest`.
  - *Single*: `down` is swallowed; on drag a `down` is synthesized via
    `SendInput`. Applies to **folders only** (real folders and
    shortcuts to folders): a shortcut-to-file resolution
    (`request.isShortcutToFile`) is rejected at both single-mode
    candidate sites and passed through untouched, so programs/files
    keep Explorer's native double-click — accepting it would open
    the target on button-up from a single click. Double mode still
    accepts shortcut-to-file on the second click and opens the
    target directly.
  Injected clicks are treated as physical (except our own synthesized
  `down`). While the popup is visible, inside clicks pass through and
  **reset state** (the trigger click's UP takes this branch, so
  without the reset a stale swallowed-down flag would swallow the
  dismiss click's UP and Explorer would keep rubber-band selecting).
  An *outside* left down posts the close **and seeds trigger
  tracking**: recorded as the first click of a pair (double mode) or
  as a single-click candidate (single mode), so a fresh double-click
  on any desktop folder (the popup's own or another) triggers the
  popup instead of letting Explorer pair the dismiss click with the
  next click and open the folder itself; in single mode the
  candidate completes on the outside up while the popup is still
  visible (close was posted first, so queue order closes, then
  shows). **Burst suppression**: a trigger arms a 900 ms window over
  the icon's rect; further left clicks inside the rect during the
  window are swallowed whole — also while the popup is visible,
  where they close it — so a burst cannot spill over into an
  Explorer double-click open (an expired window on the popup's own
  icon falls through to the first-click/candidate seeding above).
  Moving off the rect or holding the bypass key disables it;
  `ResetState()` must not clear it (only expiry/move-away/
  `Uninstall()` do).
  **Dedicated hook thread** (post-0.1.0 perf fix): the hook is
  installed on its own thread with its own message loop
  (`HookThreadMain`, STA for the shell calls in trigger
  resolution), because `WH_MOUSE_LL` callbacks are delivered on
  the installing thread — on the UI thread every popup build
  froze global mouse input until it finished (the reported
  "mouse lags after double-click until the popup appears"). The
  hook thread now resolves the trigger fully — hit-test, item
  name, folder/shortcut resolution, icon rect, Explorer icon
  size, exactly one `SendMessageTimeout` each — and posts the
  finished `PopupRequest` (folder path / shortcut-to-file flag
  included); the UI thread only builds the window. `Install()`
  waits on an event signaled by the hook thread once the install
  attempt completes; `Uninstall()` posts `WM_QUIT` and joins.
  Sink queries from the hook thread (`GetSettings()`,
  `IsPopupVisible()`/`IsPointInsidePopup()`) are unsynchronized
  reads of POD settings and the popup HWND — practically atomic,
  Win32 calls fail gracefully on a dying handle. Debug builds log
  `queueWaitMs`/`totalMs` (post → shown) per trigger for timing
  checks; `GetItemText` zeroes the remote text area with one
  2 KB `WriteProcessMemory` instead of 32 small writes.
- **DesktopView ownership**: `MainWindow` owns the single `DesktopView` instance. The mouse hook receives it via `IDesktopClickSink::GetDesktopView()`. Previously `MouseHook` owned its own `DesktopView`, which meant a second `OpenProcess` handle and a second `VirtualAllocEx` remote buffer in Explorer's address space — both were wasteful. Since the dedicated-hook-thread change the instance is used from two threads (hook thread: trigger resolution; UI thread: Explorer icon size at preload start), so the remote buffer and cached list-view handle are guarded by a recursive mutex in `DesktopView` (public entry points lock; `ResolveItemFolder` was removed — resolution now happens entirely on the hook thread).
- `DesktopView.h` / `DesktopView.cpp` — **most important component**:
  on Win11 after an Explorer restart the desktop is hosted under
  `WorkerW`, not `Progman` (search: `Progman` → fallback
  `EnumWindows` + `EnumChildWindows`, `SysListView32` under
  `SHELLDLL_DefView`). **All ListView messages carrying pointers**
  (`LVM_HITTEST` / `LVITEM` + text / `LVM_GETITEMRECT`) **must go
  through a buffer in Explorer's memory** (`VirtualAllocEx`, 16 KB,
  text at offset 8192) — local pointers do not work and can crash
  Explorer. HitTest additionally verifies
  `WindowFromPoint == listView`. **Cross-bitness**: when the x86 build
  runs under WOW64 against the 64-bit Explorer, `GetItemText` must
  build the remote `LVITEMW` in the *target's* bitness
  (`BuildRemoteLvItemText`: 88-byte struct, `pszText` at 24 for a
  64-bit target vs 60-byte/at 20 for 32-bit; sizes/offsets pinned by
  `DesktopViewTests`) — our own 32-bit struct made Explorer read a
  garbage `pszText`/`cchTextMax`, so item names always came back empty
  and no popup ever triggered. `LVHITTESTINFO` and `RECT` layouts are
  identical in both bitnesses, so HitTest/GetItemRect need no
  marshaling. Target pointer size is detected in `EnsureRemoteBuffer`
  via `IsWow64Process2` (dynamic lookup, fallback = our own size).
  This relies on `VirtualAllocEx` from a WOW64 process into a 64-bit
  one returning an address below 4 GB (verified by probe, and
  end-to-end against a 64-bit helper `SysListView32` from a 32-bit
  client) so the pointer survives a 32-bit `LPARAM`. Folder path resolution: item text →
  matched against real files in Desktop + Public Desktop (exact = 100,
  `.lnk` stem = 90, stem = 50); shortcuts resolved via `IShellLink` —
  targets are normalized (`%VAR%` expansion, relative → shortcut dir,
  non-raw fallback) so folder shortcuts/symlinks open as folders;
  unresolvable shortcuts fall back to opening the `.lnk` itself.
  Explorer icon size via `LVM_GETIMAGELIST` + `ImageList_GetIconSize`.
- `PopupWindow.h` / `PopupWindow.cpp` — ATL window
  `WS_POPUP | TOPMOST | LAYERED` painted into a 32bpp DIB and presented
  via `UpdateLayeredWindow` with per-pixel alpha (inside the rounded
  rect fully opaque, corners alpha 0). **Frosted-glass background**:
  at load, the screen area behind the future window is captured into
  a 32bpp DIB section, blurred at full resolution by three
  separable sliding-window box-blur passes (radius from the
  `PopupBackgroundBlur` setting in px @96dpi, default 12, 0 = no
  blur — a Gaussian approximation; the previous ×1/16 downscale +
  halftone upscale produced visible mosaic blocks, worst on short
  windows), saturation-boosted ×1.3, and composited over the theme
  color with the `PopupBackgroundOpacity` percent (0 = solid,
  default 60) into the result DIB (`CreateFrostedBackdrop`), blitted
  in `DrawBackground` under a border-only round rect so icons/text
  stay crisp. **Nested navigation**: folder entries (real folders,
  symlinks/junctions, and `.lnk` whose target is a folder —
  resolved lazily via `DesktopView::ResolveShortcutTarget`) rebuild
  the popup with their contents instead of opening Explorer, with a
  localized "← Back" pseudo-entry first (`m_pathStack`); holding
  the bypass key opens the folder in Explorer as before; Alt+click
  (checked first in `ActivateEntry`, before Back/bypass) shows the
  entry's system properties via `SHObjectProperties` instead.
  Rebuilds
  are deferred via a posted `WM_APP+1` message (`OnNavigate`, which
  consumes/clears `m_pendingNavigatePath`) and are done **in place**
  on the existing window — hide it, `DwmFlush()` so DWM composes a
  frame without it (otherwise the backdrop capture catches a ghost
  of the old popup), then `SetWindowPos` — never destroy/create the
  window inside its own handler: doing so lost the new window to
  focus/activation messages queued for the old incarnation (this
  was the "click on a folder inside the list errors out" bug, next
  to the stale `ignoreNextButtonUp` below). Enumeration happens
  before hiding, so a vanished target folder leaves the current
  popup untouched. While rebuilding, `m_rebuilding` suppresses the
  hide/show focus-loss dismissal in `OnKillFocus`/`OnActivateApp`.
  Icons come from `IconCache` (`GetShellIcon`); the `.lnk`
  extension is hidden in labels. **Icon-only mode**
  (`ShowLabels=0`): tiles are square icon-only cells, no text is
  drawn, and the entry name shows in a tracked system tooltip
  (`TOOLTIPS_CLASS`, one tool, `TTM_TRACKACTIVATE`, placed above
  the tile; updated on hover/keyboard/scroll, hidden on leave,
  close and rebuild). **Broken entries** (`HideBrokenShortcuts=1`):
  entries are filtered in `LoadFolder` via `IsBrokenEntry` (.lnk →
  `DesktopView::IsBrokenShortcut`, other links → target attributes
  invalid). Scatter animation from the click point
  (`easeOutCubic`, stagger); closing flies back to the point.
  `ignoreNextButtonUp` guards the trigger click's `up`, but it is
  also **cleared on the first button-down the popup receives**
  (the trigger down was swallowed by the hook, so any down here
  is a fresh click) — relying on the trigger `up` arriving was
  wrong near screen edges, where the cursor can sit just outside
  the popup rect, and ate the first real click inside the list.
  Focus via `AttachThreadInput` to the foreground window's
  thread. Wheel = scroll (list/grid), arrow keys / Enter / Esc,
  light/dark theme from the registry. **Entry context menu**:
  right-click (or Menu key / Shift+F10) shows the entry's menu
  instead of closing the popup — `OnRButtonDown` only selects,
  because destroying the window on button-down made the
  button-up/context-menu land on the desktop underneath. Two
  modes, switched by the `SimpleContextMenu` setting (default on):
  the clean mode shows the standard Explorer menu WITHOUT
  shell-extension items — `SHCreateDefaultContextMenu` (parent
  `IShellFolder` + child PIDL; the menu derives its data object
  itself) plus temporary HKCU keys mirroring
  only the static `shell` association subtrees of the relevant
  classes (ProgID, extension, `SystemFileAssociations\<ext>`,
  `*`, `AllFilesystemObjects`, `Directory`/`Folder` for folders;
  no `shellex`, so no handler DLLs load), with an extra appended
  "Full menu" item. This mode is built, tracked and invoked
  entirely on the UI thread (`ShowCleanContextMenu`): building it
  cannot hang on a handler, and same-thread tracking with
  `WM_INITMENU`/`INITMENUPOPUP`/`MEASUREITEM`/`DRAWITEM`/
  `MENUCHAR` forwarded to its `IContextMenu2/3` is required —
  invoking the default menu from another thread silently did
  nothing. (With no temp keys the default menu falls back to
  association info and loads ALL handlers anyway, so the temp
  keys are load-bearing; `RegCopyTreeW` fails with
  ACCESS_DENIED on `HKCR\*\shell` here — hence the manual
  recursive copy.) One quirk: `.lnk` entries get no separate
  "Open" item (lnkfile has no `shell` subtree); their first
  static verb is the default item. The full mode (direct, or via
  that item) builds the complete shell menu (`IContextMenu` of
  the entry's parent folder, Back entry = parent folder) on a
  dedicated STA worker thread (`MenuWorkerBody`) with a 3 s
  timeout, posts the built `HMENU` to the UI thread for tracking
  (`WM_APP+2`: 4 = built, 2 = failed, 3 = invoked, 0 = dismissed;
  `lParam` carries the worker state's id so stale completions
  from abandoned workers are ignored), and the worker invokes
  the chosen command via a signaled `invokeEvent` (the
  `IContextMenu` never leaves its apartment). Tracking **must**
  be on the UI thread that owns the popup window — tracking on
  the worker thread (the previous design) never displayed the
  menu at all. Both invoke paths use the basic
  `CMINVOKECOMMANDINFO` (the EX struct is rejected with
  `E_INVALIDARG` by the shell's default menu). On build
  failure/timeout a built-in Open/Properties/"Full menu" menu is
  shown as the ultimate fallback, except when the user picked
  "Full menu" from that same built-in menu, where the popup is
  just refocused. While any entry menu is tracked, the mouse
  hook passes left clicks through (`#32768` menu window check in
  `MouseHook`) — menus extend beyond the popup rect, and the
  outside-click dismissal used to close the popup from under
  the menu before an item outside the rect could be picked. Keyboard invocation is
  handled both in `OnKeyDown` (`VK_APPS` / Shift+F10, via
  `ShowKeyboardContextMenu`, which falls back to the first entry
  when nothing is selected/hovered yet) and in `WM_CONTEXTMENU`
  (with a tick guard swallowing the duplicate the system sends
  for the same keystroke). `m_contextMenuActive` suppresses
  focus-loss dismissal meanwhile; an invoked verb closes the
  popup, a dismissed menu refocuses it.
  For the full menu, `WM_INITMENU/MEASUREITEM/DRAWITEM/MENUCHAR`
  are deliberately not forwarded to `IContextMenu2/3` (they arrive
  on the UI thread while it tracks; forwarding would need
  cross-thread COM marshaling to the worker) — only owner-drawn
  extension items degrade. Instead the worker pre-triggers every
  submenu with `WM_INITMENUPOPUP` (snapshot via `CollectSubmenus`,
  called on `IContextMenu2` on the worker thread right after
  `QueryContextMenu`) and then **pumps its STA** with
  `MsgWaitForMultipleObjects` (invoke event + `QS_ALLINPUT`)
  instead of a bare `WaitForSingleObject`: handlers like SendTo
  populate their submenu asynchronously and marshal back into
  the menu object's apartment, which needs that pump to progress
  (verified by probe: SendTo fills to the full SendTo-folder list
  while the UI thread merely sleeps; with no pump it stalls after
  the first item, and with the old bare wait the submenu stayed
  an empty placeholder). Already-populated submenus ignore the
  extra `WM_INITMENUPOPUP`, so pre-triggering all of them is safe.
  Built-in clipboard verbs (cut/copy/paste) are **intercepted on
  the UI thread** in both menu flavours (`InvokeBuiltinVerbOnUiThread`):
  the worker resolves their top-level command ids by verb right
  after `QueryContextMenu` (`TryGetBuiltinVerbCommand`), and when
  the tracked command matches, the UI thread invokes the verb by
  name (`lpVerb="cut"` etc.) on a freshly created full
  `IContextMenu` (no `QueryContextMenu`, so no handlers load or
  can hang) after a once-per-thread `OleInitialize` (deliberately
  never paired with `OleUninitialize`: live testing showed the
  pairing tears down the OLE clipboard-owner window right after
  the invoke, so other processes get only the Ole Private Data
  markers and `CF_HDROP` renders as NULL) —
  `CoInitializeEx` alone on the UI thread does not initialize the
  OLE clipboard path for a never-queried object (probe-verified,
  as were string-name invokes for cut/copy/paste; integer-offset
  invokes without a prior query fail `E_INVALIDARG`). The clean
  menu's aKeys-built object silently no-ops cut/copy (invoke
  returns `S_OK`, clipboard untouched; delete/link/paste work) —
  the same intercept covers it. The worker is then signalled
  with `invokeCommand=0` + `interceptInvoked`. The clean menu
  also copies Microsoft's own SendTo
  (`AllFilesystemObjects`, `{7BA4C740-…}`) and Open With (`*`,
  `{09799AFB-…}`) `shellex` handlers into the temp keys
  (CLSID-checked `AddAllowlistedShellexHandler`); they are
  otherwise excluded with all other extensions, which left the
  clean menu with no Send to/Open with item at all (its
  `WM_INITMENUPOPUP` forwarding on the UI thread fills them
  during tracking, `IContextMenu3` included). Debug-only `DebugLog` traces cover
  activation/navigation/rebuild/focus/context-menu for diagnosis.
- `LayoutEngine.h` / `LayoutEngine.cpp` — pure, testable geometry,
  only two layouts remain (fan/spiral/circle were removed; stored
  registry values 2–4 fail `IsValidLayoutMode` and fall back to
  Standard): tile metrics from icon size; if the content fits the
  work area, the whole layout is shifted onto the screen rather
  than clipped at the edges. With labels hidden (`showLabels =
  false` in `LayoutInput`/`GetTileMetrics`) tiles are square
  icon-plus-padding cells in both layouts (list stays one column
  of squares). **Columns (grid) placement is zone-based** relative
  to the clicked icon: near the left/right edge it unfolds
  right/left from the icon and is centered vertically on it; near
  the top/bottom edge it unfolds down/up and is centered
  horizontally; in a corner both axes unfold diagonally toward
  the opposite side; in the middle it is centered on the icon.
  "Near" = anchor within half the window size of that edge; final
  clamping to the work area still applies, and scrollable grids
  start content at the window top. Known pre-existing quirk:
  scrollable Standard lists near the top edge keep their content
  origin at the anchor, so the first tile(s) can be cut off above
  the window until scrolled.
- `FolderContents` — hidden items skipped, folders first,
  `StrCmpLogicalW` sorting.
- `IconCache.h` / `IconCache.cpp` — process-wide, mutex-guarded
  shell icon cache (`GetShellIcon`: `SHGetFileInfo(SYSICONINDEX)` +
  `SHGetImageList` + `ImageList_GetIcon`, keyed by path + size
  bucket 32/48/256 + directory flag; icons are kept for the
  process lifetime, never destroyed — supersedes the old
  thread-local cache in `PopupWindow`). The cache mutex runs
  double-checked locking: it guards only the map lookup/insert,
  shell extraction runs unlocked so the UI thread's popup build
  never waits for the preload thread; a lost insert race leaks one
  duplicate handle (acceptable, icons are never destroyed).
  `PreloadDesktopIcons`
  warms it on a background thread (see `MainWindow`): immediate
  contents of both desktop folders plus immediate contents of
  each real folder found there (one level down), bounded to 2000
  entries per folder / 8000 total, cancellation polled between
  entries. Folder **shortcuts are not resolved** during preload
  (resolving every desktop `.lnk` was slow and could block on
  unreachable targets at exit; their contents load on demand).
- `AppSettings.h` — registry `HKCU\Software\PopupDesktopFolders`, values:
  - `IconSizeMode`: Explorer=0, Small=1 (32 px), Medium=2 (48 px),
    Large=3 (96 px)
  - `LayoutMode`: Standard=0, Columns=1 (legacy 2–4 = fan/spiral/
    circle are now invalid and fall back to Standard on load)
  - `AnimationSpeed`: Off=0, Slow=1 (900 ms), Normal=2 (450 ms),
    Fast=3 (180 ms)
  - `BypassKey`: None=0, Control=1, Alt=2, Shift=3
  - `ClickMode`: Double=0, Single=1
  - `Language`: English=0, Russian=1 (absent ⇒ OS UI language)
  - `PopupBackgroundOpacity`: 0..100, frosted-backdrop blend percent
    (default 60)
  - `PopupBackgroundBlur`: 0..50, frosted-backdrop blur radius in
    px at 96 DPI (default 12; 0 = no blur)
  - `SimpleContextMenu`: 1/0, show the standard Explorer entry
    context menu without shell-extension items (with a
    "Full menu" item) instead of the full shell menu directly
    (default 1)
  - `ShowLabels`: 1/0, draw icon labels (default 1; off = icon-only
    tiles + hover tooltip)
  - `HideBrokenShortcuts`: 1/0, skip entries whose shortcut/link
    target does not exist (default 0)
  - `PreloadIcons`: 1/0, background icon preload at startup
    (default 1)
- `Localization.h` — UI strings: built-in English defaults overridden
  by `locales\en.ini`/`locales\ru.ini` next to the exe (UTF-8 ini,
  `[section]` + `key=value`, `\n` unescapes to a newline; composite
  keys are `section.key`). Loaded once into the `CApp` singleton
  (`reloadLocalization()` re-reads it live — dialogs hold a reference
  to the stable `Localization` object and call `RefreshTexts()` after
  a language switch; CMake copies `locales/` next to the binary).
  Resource templates themselves are English; all runtime texts
  (dialogs, tray menu, popup empty/back labels) go through it.
- `SettingsDialog.h` / `AboutDialog.h` — ATL `CDialogImpl`, texts set at
  runtime from `Localization`, centered with `CenterWindow()` **without**
  a parent (the main window is hidden, 0×0). **Modeless** (`Create()` +
  `ShowWindow`, close = `DestroyWindow()` from button/Esc/`WM_CLOSE`):
  Settings applies live on every combo `CBN_SELCHANGE`, on the
  four checkboxes (`BN_CLICKED`: show labels / hide broken
  shortcuts / preload icons — the preload callback fires on both
  edges, so turning preload off cancels a running walk — / simple
  context menu) and on the opacity and blur trackbars `WM_HSCROLL` (writes
  the shared `Settings` from `MainWindow`
  and saves to the registry immediately — no OK/Cancel, the dialog can
  stay open while testing on the desktop; the Language combo reloads
  localization immediately via a callback into `MainWindow`/`CApp`).
  Both dialog templates carry `WS_EX_APPWINDOW` so they get a taskbar
  button despite the hidden owner (exactly one at a time — see
  `MainWindow`). ATL command handler signature:
  `(WORD, WORD, HWND, BOOL&)`; combo handlers use
  `COMMAND_HANDLER(id, CBN_SELCHANGE, …)`. ATL `Create()` takes `RECT`
  **by value** (not `const&`); inside `CWindow` classes global Win32
  calls such as `SetFocus`/`GetDC` must be written with `::` — notably
  `PostMessageW`/`SendMessageW` resolve to ATL `CWindow` members, so
  free-function calls with an explicit HWND need `::`.
- `Log.h` — `DebugLog` only in `_DEBUG`, writes
  `%TEMP%\PopupDesktopFolders.log`.
- Resources: `PopupDesktopFolders.rc` (version from
  `VERSION_MAJOR/MINOR/PATCH`), `app.ico` generated by
  `tools/generate_icon.py` (Pillow) from
  `tools/popup_desktop_folder.png` (cropped to the alpha >= 128
  bounding box, padded to a square with a 4% margin),
  manifest `PerMonitorV2`.

Other repository files: `tests/` (TestHarness as in ShiftSwitch:
LayoutEngine / AppSettings / FolderContents), `locales/en.ini` +
`locales/ru.ini` (copied next to the binary by a CMake POST_BUILD
step), `installer/installer.nsi` (one parametric NSIS script built
twice, `/DARCH=x86|x64`; `Version.nsh` in the repo root parses
`VERSION` for it; `installer/build-installers.cmd` builds both
locally from `bin\Release\`), `.github/workflows/build.yml` (CMake CI matrix),
`.github/workflows/release.yml` (tag-triggered release build +
GitHub Release from CHANGELOG, see Repository state), `README.md`
(English) / `README.ru.md` (Russian), `LICENSE` MIT. The app links `msimg32` (for `AlphaBlend`).

## Build and environment

- Compiler: Microsoft Visual C++ (MSVC) from Visual Studio (VS 18 2026).
- CMake presets: `x64-release`, `x64-debug`, `x86-release`, `x86-debug`;
  alternatively `build.cmd` (defaults to Debug) or
  `build.cmd release` builds all architectures via CMake; `clean.cmd`
  cleans (default preserves `bin\` and the installer executables;
  `--all` removes them too). Exact commands: `AGENTS.md` under Build.
- Binaries: `bin\<CONFIG>\PopupDesktopFolders64.exe` (x64),
  `PopupDesktopFolders.exe` (x86).

### Installer (NSIS, per-arch)

- Adapted from `E:\Projects\C\ShiftSwitch\installer\installer.nsi`,
  but **two separate installers** instead of ShiftSwitch's single
  universal one: one parametric script compiled with
  `/DARCH=x86` / `/DARCH=x64` (locally via
  `installer\build-installers.cmd`, in CI via the Release matrix).
  Output: `Popup-Desktop-Folders-Installer_<version>-<arch>.exe`.
- Contents: only that arch's exe + `locales\` + `LICENSE` (the app
  has no DLLs, so ShiftSwitch's `*.dll` handling was dropped; the
  exe is picked by exact name from `SOURCE_DIR`, default
  `..\bin\Release` relative to the script).
- Per-user installer (`RequestExecutionLevel user`, no UAC — the
  app itself needs no elevation: manifest without
  `requestedExecutionLevel`, no `HKLM` writes, all settings in
  `HKCU`), no wizard pages (as in ShiftSwitch): installs to
  `$LOCALAPPDATA\Programs\Popup Desktop Folders` (same dir for
  both archs), current-user Start menu shortcut, `HKCU` uninstall
  key shared by both archs (so installing one arch silently
  uninstalls the other via the old `UninstallString`), kills the
  running exe (`nsProcess`) before copying and on uninstall,
  launches the app (unelevated, like an autostart copy) at the end.
- The x64 installer aborts on 32-bit Windows (`.onInit` +
  `RunningX64`); the x86 installer runs everywhere.
- Autostart: a single `HKCU` Run entry written by the installer;
  the uninstaller deletes it. ShiftSwitch's `HKLM`/`/ALLUSERS`
  mode was dropped together with the admin level.
- Uninstall deletes the exe (with a short unlock-retry loop),
  `locales\`, `LICENSE`, the uninstaller itself and the install
  dir, plus shortcuts and the uninstall registry key. There is no
  in-app way to toggle autostart (see Known Limitations).

## Verified Status (0.1.0)

- Builds x64 + x86, Release and Debug, succeed; `ctest` passes in both
  bitnesses.
- Both NSIS installers (x86/x64) compile cleanly with `makensis`;
  their contents were verified by listing the archives (7z) and
  checking the contained exe's PE machine type matches the
  installer arch. A live install/uninstall run was **not** done
  (the per-user installer needs no admin, but installing is a live
  desktop run) — first manual install should be watched for the
  autostart entry and the launch.
- Live smoke test on a real machine (DPI 125%, desktop in
  `D:\Sync\OneDrive\Desktop`): double-click a folder → popup in all 5
  layouts, large icons, Settings and About (0.1.0), Esc closes. Smoke
  scripts live outside the repo:
  `%TEMP%\opencode\smoke_existing.py`, `smoke_layouts.py` (Python
  scripts need `SetProcessDpiAwarenessContext(-4)`, otherwise
  coordinates are scaled ×1.25).
- In the exe: `FileVersion`/`ProductVersion` = 0.1.0. Registry settings
  were reset to defaults after testing.
- Later batches verified live: NOTIFYICON_VERSION_4 tray decoding +
  duplicate-event guard; modeless live-apply settings (registry
  written on combo change while the dialog stays open);
  `WS_EX_APPWINDOW` taskbar buttons; folder `.lnk`/symlink resolution
  (enumerated all 116 live desktop items through the real
  `DesktopView` code — env-var/relative targets normalized);
  frosted popup background screenshots; live EN↔RU language switch
  (dialog + tray menu re-render immediately, registry updated);
  single taskbar button with Settings+About both open (About gains
  the button when Settings closes). Unit tests cover the grid
  placement zones, the new settings fields, icon-only metrics and
  the icon cache / broken-shortcut detection (147 checks).
  Latest batch (live-verified on the real desktop, DPI 125%):
  nested navigation + Back fixed and verified — first click inside
  the list now navigates (previously eaten by the stale
  trigger-up guard), in-place rebuild keeps the same HWND visible;
  frosted background rebuilt as a full-resolution Gaussian-style
  blur (screenshots show a smooth glass wash at opacity 85, no
  mosaic blocks); icon-only list with tracked tooltip verified
  ("BioCAD" / "← Назад" tips above the tiles); broken-shortcut
  filtering verified live (SAP popup dropped its one dead
  OpenVPN shortcut, 15 → 14 entries) and in unit tests with a
  real created-then-broken `.lnk`; background preload completes
  (343 icons, <8 s, debug log) and cancels cleanly on exit;
  Settings dialog screenshot shows only list/grid layouts and the
  three new checkboxes in their default states, and programmatic
  `BM_CLICK` toggles were verified to write the registry
  immediately. Registry values were restored after live tests.
  Builds x64+x86 Debug/Release and `ctest` pass in all presets.
  **Still pending live GUI verification**: click-burst suppression
  and Ctrl-bypass opening a nested folder in Explorer (both code
  paths unchanged by the latest batch).
  Regression fixes after the PopupContextMenu extraction, live-verified
  on the real desktop: with the x86 Release build under WOW64,
  double-clicking the SolidWorks desktop folder showed its popup
  (cross-bit `LVITEMW` marshaling in `DesktopView`) and right-clicking
  a popup entry showed the clean entry context menu (owner HWND
  refreshed after window creation; screenshots
  `live_x86_popup.png`/`live_x86_menu.png` in `%TEMP%\opencode\xprobe\`,
  script `live_verify.py` there); and with the fixed x64 Debug build
  under the user's `SimpleContextMenu=0` setting, right-clicking the
  `eDrawings…lnk` entry showed the full shell menu via the worker path
  (`StartFullContextMenu`/`Full context menu tracked` in the debug
  log, `live_verify2.py`/`live_x64dbg_menu.png` there). Note: after
  the first live run the still-old Debug binary was relaunched to
  "restore" the tray app, so the user's follow-up test hit the
  pre-fix build again — always leave the *fixed* binary running.
  Builds x64/x86 Release+Debug compile and `ctest` passes in all
  presets.
- Entry-menu Cut/Copy/SendTo fix live-verified on the real desktop
  (x64 Debug, DPI 125%, script `%TEMP%\opencode\ctxfix_live3.py`,
  screenshots `ctxfix3_*.png` there): in both the clean and the
  full menu, Copy puts `CF_HDROP` + `Preferred DropEffect=5` on
  the clipboard and Cut puts `CF_HDROP` + DropEffect=2 (MOVE),
  read back cross-process; the Send to submenu shows the full
  destination list in both flavours (it was absent in the clean
  menu and an empty placeholder in the full menu). The first live
  attempt exposed the `OleUninitialize` pairing bug described in
  the PopupWindow bullet (invoke `S_OK`, clipboard left with only
  Ole Private Data markers, cross-process renders NULL) — fixed
  by initializing OLE once per UI thread. Registry values and
  the desktop were restored after the test; the fixed Debug
  binary was left running. Console probes used for the diagnosis
  (kept outside the repo in `%TEMP%\opencode\ctxprobe*.cpp`):
  aKeys-built default menu no-ops cut/copy while the real
  association-built menu works; SendTo fills asynchronously and
  needs the menu object's apartment pumped; a worker STA blocked
  in `WaitForSingleObject` invokes clipboard verbs to an empty
  clipboard.

## Known Limitations / Next Steps

- Icon preload walks only real folders one level down from the
  desktop folders (folder shortcuts load on demand), and is
  capped (2000/folder, 8000 total) so a huge folder cannot stall
  it forever; it is best-effort warm-up, not a guarantee.
- No in-app autostart toggle: starting the exe manually does not
  register autostart — only the NSIS installer adds the Run entry
  (see Installer below), and removing it is done through the
  installer/uninstaller, not from Settings.
- Single-click mode + drag and multi-monitor need more thorough
  testing.
- Full entry shell context menus: on this machine
  `QueryContextMenu` for *folders* blocks indefinitely in a fresh
  process (an Autodesk handler's delay-load initialization never
  completes outside Explorer; files answer in milliseconds) — the
  clean menu avoids shell extensions entirely (including for
  folders), and the 3 s worker timeout for the full menu abandons
  a hung build (falling back to the built-in menu / refocus as
  described above). Owner-drawn extension items are not
  forwarded (see PopupWindow).
- Live GUI re-verification of the redesigned entry context menu
  passed on the real desktop: menu by right-click, Shift+F10 and
  Menu key (including right after opening with no prior
  selection), "Full menu" opening the full shell menu, direct
  full mode with the setting off, Alt+click opening system
  properties, and the blur slider writing the setting (settings
  dialog and popup screenshots + debug log). The previous
  worker-tracked design never displayed the menu on the real
  desktop. Still pending live re-verification: the popup-visible
  re-click fix (code paths unchanged by that batch).
- Live verification of the clean (`SHCreateDefaultContextMenu`)
  menu also passed: standard verbs without extension items for
  both a `.lnk` and a folder entry (fast, no hang), invoke of
  Properties from the clean menu works (same-thread tracking +
  forwarded `HandleMenuMsg2` + basic `CMINVOKECOMMANDINFO` —
  worker-thread invoking and the EX struct both silently failed
  / `E_INVALIDARG`), and clicking "Full menu" with the mouse
  works after the hook fix above (menu clicks outside the popup
  rect previously closed the popup under the menu). A console
  probe (`%TEMP%\opencode\cleanmenu_probe.cpp`, not in repo)
  built the menus without showing them as a pre-check.
### PopupBackdrop — Extracted (Phase 1 done, Dec 2026)

- **Новый класс**, файлы `PopupBackdrop.h/.cpp`.
- Перенесено: `BgraPixel`, `BoxBlurHorizontal`, `BoxBlurVertical`,
  `BlurPixels`, `ClampIndex`, `CreateFrostedBackdrop` → `PopupBackdrop::Create`,
  `CleanupBackdrop` → `PopupBackdrop::Cleanup`.
- PopupWindow владеет `PopupBackdrop m_backdrop` вместо трёх отдельных полей.
- В PopupWindow.cpp: вызов `CreateFrostedBackdrop(...)` заменён на
  `m_backdrop.Create(windowRect, backgroundColor, opacity, blur, dpi)`.
- `DrawBackground` читает через `m_backdrop.GetDc()`.
- Added to CMakeLists.txt, builds + tests pass on x64-release.

### PopupContextMenu — Extracted (Phase 2 done, Dec 2026)

- **Новый класс**, файлы `PopupContextMenu.h/.cpp`.
- Перенесено из PopupWindow: `MenuWorkerState`, `MenuWorkerBody`,
  `CreateContextMenuForPath`, `CreateCleanContextMenuForPath`,
  `ShowCleanContextMenu`, `ShowSimpleContextMenu`, `StartFullContextMenu`,
  `CleanupCleanMenuKeys`, `ForwardMenuMessage`, `CoTaskMemPidl`,
  `CopyRegistrySubtreeRecursive`, `TryCopyCleanClassShell`, атомарные
  счётчики, константы диапазонов команд меню.
- PopupWindow владеет `PopupContextMenu m_contextMenu`; инициализируется в
  `ShowFolder` лямбдами-коллбэками: `ClosePopup`, `OpenEntryPath`,
  `SHObjectProperties`.
- PopupWindow сохранил тонкие делегаты: `ShowEntryContextMenu`,
  `ShowKeyboardContextMenu`, `OnMenuWorkerMessage`, `OnTimer` (таймаут),
  `OnInitMenu`..`OnMenuChar` (forward в PopupContextMenu), `OnDestroy`
  (`DestroyCleanup`), `OnActivateApp`/`OnKillFocus` (`IsActive()`).
- Таймер таймаута воркера ставит сам PopupContextMenu через
  `m_menuTimerId` (передан из PopupWindow = `kContextMenuTimerId`).
- **Owner HWND lifecycle (load-bearing)**: `PopupWindow::ShowFolder`
  calls `Initialize(m_hWnd, ...)` *before* `LoadFolder` creates the
  window — `m_hWnd` is still null (ATL clears it on destroy), so the
  cached owner was invalid and every entry menu silently returned
  early (`IsWindow` check) after the Phase 2 extraction. The owner
  must be refreshed via `PopupContextMenu::SetOwnerHwnd(m_hWnd)`
  after the window is created/reused in `LoadFolder` and again before
  each `ShowEntry`; `DestroyCleanup` clears it so a stale HWND from a
  previous popup incarnation is never reused.
- Added to CMakeLists.txt, все 4 конфигурации собираются, тесты проходят.

### PopupWindow — Current State (post Phase 1+2+3)

- `PopupWindow.cpp` 1676 строк, `PopupWindow.h` 228 строк (методы и поля
  сгруппированы в `.h` по темам: message handlers, navigation, rendering,
  tooltip, focus, DIB cache).
- Осталось: навигация, ввод, рендер, анимация, tooltip, focus, glue +
  владение PopupBackdrop/PopupContextMenu.
- Рефакторинг PopupWindow завершён (3 фазы): PopupWindow (glue) +
  PopupBackdrop + PopupContextMenu.
- **Debug ATL trap (fixed Dec 2026)**: bare ATL `CWindow` member calls
  (`InvalidateRect`/`KillTimer`/`SetTimer`) `ATLASSERT(::IsWindow(m_hWnd))`
  in Debug (`atlwin.h:1268` for `InvalidateRect`). Reachable when
  `ClosePopup(true)` destroys the window synchronously (animation Off ⇒
  `m_durationMs == 0`): `ActivateEntry` → `ClosePopup` → `DestroyWindow`,
  then the caller's trailing member call (e.g. `OnLButtonUp`'s
  `InvalidateRect` after `ActivateEntry`) asserts on the dead window and
  the Debug build dies on the CRT dialog (Abort). Release was unaffected
  (assert compiled out; `::InvalidateRect(nullptr,…)` is a harmless
  FALSE). Fix: all such calls in `PopupWindow.cpp` use the global form
  (`::InvalidateRect(m_hWnd,…)`, `::KillTimer(m_hWnd,…)`,
  `::SetTimer(m_hWnd,…)`). Rule: never bare-call ATL `CWindow` methods on
  a path that may have destroyed the window; the global form fails
  gracefully on a null/stale HWND.
