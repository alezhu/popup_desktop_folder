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
- **Version**: `1.0.0` — the single source of truth is the `VERSION` file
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
intercepted; a shortcut to a folder resolves to the target folder,
while shortcuts to files/programs pass through to Explorer untouched
(so their arguments and launch settings are preserved).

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
  `GetShellIcon` falls back to a low-quality icon (it is no longer
  cached, see `IconCache`, but every call would stay low-quality).
  `CoInitializeEx` is available transitively via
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
    shortcuts to folders): in both click modes `TryAcceptTrigger`
    rejects files and shortcuts to files/programs (including
    unresolvable shortcuts) and the click passes through untouched,
    so programs/files keep Explorer's native behavior — in single
    mode accepting one would open the target on button-up from a
    single click, and in double mode Explorer opens the `.lnk`
    itself with its arguments and launch settings intact.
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
  **Dedicated hook thread** (late 1.0.0-cycle perf fix): the hook is
  installed on its own thread with its own message loop
  (`HookThreadMain`, STA for the shell calls in trigger
  resolution), because `WH_MOUSE_LL` callbacks are delivered on
  the installing thread — on the UI thread every popup build
  froze global mouse input until it finished (the reported
  "mouse lags after double-click until the popup appears"). The
  hook thread now resolves the trigger fully — hit-test, item
  name, folder/shortcut resolution, icon rect, Explorer icon
  size, exactly one `SendMessageTimeout` each — and posts the
  finished `PopupRequest` (folder path included); the UI thread
  only builds the window. `Install()`
  waits on an event signaled by the hook thread once the install
  attempt completes; `Uninstall()` posts `WM_QUIT` and joins.
  Sink queries from the hook thread (`GetSettings()`,
  `IsPopupVisible()`/`IsPointInsidePopup()`) are unsynchronized
  reads of POD settings and the popup HWND — practically atomic,
  Win32 calls fail gracefully on a dying handle. Debug builds log
  `queueWaitMs`/`totalMs` (post → shown) per trigger for timing
  checks; `GetItemText` zeroes the remote text area with one
  2 KB `WriteProcessMemory` instead of 32 small writes.
  **Alt+trigger shows Properties** (Alt left the bypass list):
  `PopupRequest.showProperties` is set when Alt is held at the
  trigger moment — double mode on the accepted second down, single
  mode on the candidate up (both the ordinary and popup-visible
  completion paths), and on an outside down while the popup is
  visible; `itemPath` carries the desktop item itself (the `.lnk`)
  for the property page, and `MainWindow::HandlePopupRequest`
  dispatches `SHObjectProperties` before the other request kinds.
  **Shortcut-to-file pass-through**: shortcuts whose target is not a
  directory are rejected inside `TryAcceptTrigger` and never produce
  a `PopupRequest`, so Explorer opens the `.lnk` itself with its
  arguments, working directory and run settings (e.g. Chrome profile
  shortcuts). Opening the resolved target directly from here used to
  drop those settings and start the last-used profile.
  The trigger follows **Windows' own click-to-open setting**,
  not the app's ClickMode (`ExplorerUsesSingleClickToOpen` =
  `!SHELLSTATE.fDoubleClickInWebView` via `SHGetSetSettings`):
  Windows double-click → Alt+double-click shows Properties (in
  app Single mode both Alt clicks pass through untouched so
  Explorer does it natively; in app Double mode the accepted
  second down shows them; Alt+single does nothing in both app
  modes), Windows single-click → Alt+single-click shows them (in
  app Double mode intercepted as a candidate on the first down).
  **Open-in-Explorer on double-click** (single mode +
  `openInExplorerOnDoubleClick`): `PostCandidateRequest` remembers
  the click point/index/time/request (not cleared by
  `ResetState()`, like burst state) and **delays the popup post
  by `singlePopupDelayMs`** (General-tab slider 0..600 ms,
  default = half the Windows `GetDoubleClickTime()` clamped
  100..400, recomputed on load until the user sets a value) on a
  sleeper thread gated by a shared
  `PendingSinglePost` flag — any later button-down cancels it
  (`CancelPendingSinglePost` at the top of `HandleMessage`,
  cancelled in `Uninstall` after the hook thread joins), so a
  double-click never flashes the popup; a slower second click
  landing after the popup already showed (inside its rect, where
  the desktop hit-test cannot resolve the covered icon) is caught
  by-point via `TryTakeSingleDoubleClickOpenByPoint` in the
  popup-visible inside branch. Otherwise
  `TryTakeSingleDoubleClickOpen` turns a following down within
  `GetDoubleClickTime`/tolerance on the same item into an
  `openInExplorer` request; checked before burst suppression in
  both the popup-visible outside-down path (close already posted)
  and the ordinary path. Trade-off: in this mode a plain single
  click shows its popup `singlePopupDelayMs` late. Single-vs-
  double discrimination itself is the standard metrics
  (`GetDoubleClickTime`, `SM_CXDOUBLECLK` tolerance) — there is
  no user-visible message for double-clicks in a low-level hook,
  so timing against those metrics is the standard mechanism.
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
  client) so the pointer survives a 32-bit `LPARAM`.
  Folder path resolution: the exact list-view item is resolved by
  its index through the desktop shell view (`ResolveItemByIndex`:
  `IShellWindows::FindWindowSW(SWC_DESKTOP)` → `IServiceProvider`/
  `IShellBrowser::QueryActiveShellView` → `IFolderView::Item` →
  `IShellFolder::GetDisplayNameOf(SHGDN_FORPARSING)`), so items
  sharing one displayed name (e.g. `SAP.lnk` and folder `SAP` both
  shown as `SAP`) are told apart; virtual items have no filesystem
  path and return NotFound. **Important**: the shell query runs on a
  short-lived worker STA thread (100 ms wait) because a `WH_MOUSE_LL`
  callback runs inside an input-sync call where out-of-proc COM
  activation (`CLSID_ShellWindows`) fails with
  `RPC_E_CANTCALLOUT_ININPUTSYNCCALL` (verified by probe: direct call
  in a `SendMessage` handler returns NotFound, worker thread
  succeeds). If the shell view query fails or times out, fallback
  by item text: matched against real files in Desktop + Public Desktop
  (exact = 100, `.lnk` stem = 90, stem = 50); shortcuts resolved via
  `IShellLink` — targets are normalized (`%VAR%` expansion,
  relative → shortcut dir, non-raw fallback) so folder
  shortcuts/symlinks open as folders; unresolvable shortcuts fall
  back to opening the `.lnk` itself.
  Explorer icon size via `LVM_GETIMAGELIST` + `ImageList_GetIconSize`.
- `PopupWindow.h` / `PopupWindow.cpp` — ATL window
  `WS_POPUP | TOPMOST | LAYERED` painted into a 32bpp DIB and presented
  via `UpdateLayeredWindow` with per-pixel alpha (inside the rounded
  rect fully opaque; corner arcs anti-aliased — see below).
  **Rounded corners / border anti-aliasing** (`RoundedRectMask.h`,
  pure header shared with the settings preview): the old binary
  0/255 corner mask plus a GDI `RoundRect` 1px border produced
  visible pixel steps along the arcs. `EnsureRoundRectMasks` now
  caches, per pixel, a signed-distance-derived alpha coverage and a
  border blend factor (1px band just inside the edge: solid on
  straight edges, partial on the arcs, 0 one pixel in). `DrawBackground`
  only fills the whole rect (frosted blit or solid `FillRect` — no
  GDI `RoundRect` anymore, so smoothed edge pixels never show stale
  DIB contents); `OnPaint` then blends the border colour and
  premultiplies alpha (`ApplyRoundedRectCoverage`, premultiplied as
  `UpdateLayeredWindow` expects) before presenting. Masks rebuild
  only on size change; geometry/premultiply pinned by
  `RoundedRectMaskTests`.
  **Frosted-glass background**:
  at load, the screen area behind the future window is captured into
  a 32bpp DIB section, blurred at full resolution by three
  separable sliding-window box-blur passes (radius from the
  `PopupBackgroundBlur` setting in px @96dpi, default 12, 0 = no
  blur — a Gaussian approximation; the previous ×1/16 downscale +
  halftone upscale produced visible mosaic blocks, worst on short
  windows), saturation-boosted ×1.3, and composited over the theme
  color with the `PopupBackgroundTransparency` percent (0 = solid,
  default 60) into the result DIB (`CreateFrostedBackdrop`), blitted
  whole-rect in `DrawBackground` (border/corners applied afterwards
  in `OnPaint`, above) so icons/text stay crisp. **DWM acrylic mode**
  (`PopupBackgroundMode=DwmAcrylic`, Win11 only): no capture at all —
  `ApplyDwmBackdrop` (PopupBackdrop.cpp) sets
  `DWMWA_SYSTEMBACKDROP_TYPE=DWMSBT_TRANSIENTWINDOW` (Desktop Acrylic,
  live-updated by DWM as the desktop behind changes) plus
  `DWMWCP_DONOTROUND` + `DWMWA_COLOR_NONE`; in DWM mode the popup
  is square and draws neither rounded corners nor a border. Applied
  while the window is hidden/not yet shown in
  `LoadFolder`, with the Legacy snapshot created as fallback when the
  set/read-back fails (`m_useDwmBackdrop`). **Active-caption state**:
  DWM only draws the active acrylic material while the window is
  framed active (`GetWindowInfo().dwWindowStatus & WS_ACTIVECAPTION`,
  set/cleared by `WM_NCACTIVATE`); keyboard focus alone is not the
  signal (and the inactive state is what caused the initial
  no-acrylic flash and random drop-outs on Win11). `LoadFolder` calls
  `EnsureDwmActiveFrame()` (`DefWindowProc(WM_NCACTIVATE, TRUE, -1)`;
  probe-verified to set `WS_ACTIVECAPTION` even on a hidden/layered
  top-level window) before showing and again after activation, and
  `OnNcActivate` forces `TRUE` while `m_useDwmBackdrop` so transient
  deactivation (context menu, in-place rebuild, foreground handoff)
  does not swap in the inactive fallback (real focus loss still
  closes through `WM_ACTIVATEAPP`/`WM_KILLFOCUS`). After show and
  activation `LoadFolder` re-runs `ApplyDwmBackdrop` once because DWM
  can ignore attributes set on hidden windows and some builds reset
  the backdrop on hide/show. The window stays
  `WS_EX_LAYERED` + `UpdateLayeredWindow`: untouched pixels are
  presented with alpha 0 so the acrylic shows through. GDI is
  alpha-blind (probe-verified: FillRect/TextOut leave the alpha byte
  untouched, DrawIconEx writes it), so the content is painted over
  opaque black and white matte DIBs (`m_cachedDib`/`m_cachedDib2`) and
  `ApplyDwmMatteCoverage` (RoundedRectMask.h) reconstructs per-pixel
  premultiplied alpha (white−black per channel = 255·(1−coverage))
  with no border/corner compositing. Labels force grayscale AA
  in this mode (ClearType assumes an opaque background and its
  per-channel subpixel coverage would break the matte math). The
  transparency/blur sliders are Legacy-only (greyed out in DWM mode,
  fixed approximation in the preview). Availability is probed once
  (`IsDwmBackdropAvailable`: RtlGetVersion build ≥ 22621 + set/read-back
  on a throwaway window); on Win10 it returns false, only Legacy
  renders, and the Display-tab "Mode" selector shows Legacy disabled. **Nested navigation**:
  folder entries (real folders, symlinks/junctions, and `.lnk` whose
  target is a folder —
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
  `OpenEntryPath` launches entries via `ShellExecuteExW` with
  `lpDirectory` set to the directory containing the item (its parent
  folder), so programs/documents opened from the popup resolve
  relative paths next to the item.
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
  Standard): tile metrics from icon size (plus optional
  `spacingPx`: positive = uniform inter-tile gap on both axes,
  negative = shrunken in-tile padding, 0 = historical);
  if the content fits the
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
- `FolderContents` — `EnumerateFolderContents(path, entries,
  FolderEnumerationOptions{showHiddenFiles, showSystemFiles,
  exclusionPatterns*})`: hidden items skipped unless
  `showHiddenFiles`, system items skipped unless `showSystemFiles`
  (both off by default), names matching a DOS-wildcard exclusion
  pattern (`WildcardMatchCaseInsensitive` in the header: `*`/`?`,
  case-insensitive; no wildcards = exact name) skipped always;
  folders first, `StrCmpLogicalW` sorting. Icon preload enumerates
  with defaults (system entries no longer warmed).
- `IconCache.h` / `IconCache.cpp` — process-wide, mutex-guarded
  shell icon cache (`GetShellIcon`: `SHGetFileInfo(SYSICONINDEX)` +
  `SHGetImageList` + `ImageList_GetIcon`, keyed by path + size
  bucket 32/48/256 + directory flag; icons are kept for the
  process lifetime, never destroyed — supersedes the old
  thread-local cache in `PopupWindow`). Each map entry also stores a
  `FileStamp` (creation time, last-write time, size from
  `GetFileAttributesExW`, taken **before** extraction; access time
  excluded so reading never invalidates) and a call only reuses the
  icon when the current stamp matches — replacing a `.lnk` in place
  (or editing any item, or a folder whose contents changed, since a
  directory's last-write time moves on add/remove) re-extracts on the
  next call instead of serving the stale icon forever. Only icons
  returned by `ImageList_GetIcon` are cached: the fallbacks
  (`SHGetFileInfo`'s own handle when the image list fails, stock
  `IDI_APPLICATION`) are returned for that call but not remembered, so
  a failed/low-quality extraction is retried instead of being pinned
  for the process lifetime. `ClearShellIconCache()` drops the map
  entries (handles stay valid for anyone still drawing them) and is
  called from `SettingsDialog` when a listing filter changes
  (show hidden/system, hide broken shortcuts, exception patterns).
  The cache mutex runs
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
  - `AnimationDurationMs`: 0..1500 (0 = off, default 450). The
    legacy `AnimationSpeed` levels (Off=0/Slow=1 900 ms/Normal=2
    450 ms/Fast=3 180 ms) are read only when the duration value is
    absent/invalid and migrated; saving deletes the legacy value.
  - `BypassKey`: None=0, Control=1, Shift=3. Alt=2 is deprecated
    (no longer offered/valid): a stored Alt migrates to Control on
    load; Alt+trigger-click shows Properties instead (MouseHook).
  - `ClickMode`: Double=0, Single=1
  - `Language`: REG_SZ locale code = stem of `locales\<code>.ini`
    (e.g. `en`/`ru`); absent ⇒ the OS UI language code
    (`DefaultLanguageCode()` via `GetUserDefaultUILanguage` +
    ISO 639-1). The legacy REG_DWORD value (0 = English, 1 =
    Russian) migrates to `en`/`ru` on load; save writes REG_SZ
  - `PopupBackgroundTransparency`: 0..100, frosted-backdrop
    transparency percent = share of the blurred capture behind
    the popup (0 = solid theme colour, 100 = theme colour gone;
    default 60). Renamed from `PopupBackgroundOpacity` (the
    popup drawing always used the number as this scene share;
    the Display preview used it inverted and now matches);
    the legacy key migrates on load with the same number and
    is deleted on save
  - `PopupBackgroundBlur`: 0..50, frosted-backdrop blur radius in
    px at 96 DPI (default 12; 0 = no blur)
  - `PopupBackgroundMode`: Legacy=0 (default) / DwmAcrylic=1,
    frosted-background source (see the PopupWindow bullet). The
    stored value is kept even where DWM acrylic is unavailable;
    rendering resolves it via `ShouldUseDwmBackdrop` (PopupBackdrop.h)
    and the Settings combo only offers the DWM item when
    `IsDwmBackdropAvailable()` (Win11 build 22621+ probe)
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
  - `RunAtStartup`: 1/0 mirror of the HKCU Run entry (value name
    `Popup Desktop Folders`, same as the installer — see the
    autostart helpers in `AppSettings.h`:
    `IsRunAtStartupEnabled` compares the stored command with the
    current exe path, `SetRunAtStartup` writes/deletes it,
    `SyncRunAtStartupSetting` reconciles the setting with the real
    entry at startup in `App::start`)
  - `ShowSystemFiles` / `ShowHiddenFiles`: 1/0 (default 0)
  - `OpenInExplorerOnDoubleClick`: 1/0 (default 0), single-click
    mode only
  - `ExceptionPatterns`: REG_MULTI_SZ of DOS-wildcard name patterns
    excluded from popup listings (absent = none)
  - `LabelShadowMode`: Explorer=0/On=1/Off=2 drop shadow under
    icon labels via comctl32 `DrawShadowText` (the call the
    desktop SysListView32 uses) in two passes over the same
    rect: a far black pass at offset (2,2) scaled, then the
    normal (1,1) pass with the real text on top — the union
    keeps the top-left fringe while extending the bottom-right
    to 2px (hand-rolled alpha-mask blur and GDI+ shadow variants
    were tried in between and rejected by the user as too faint
    / misaligned; a later single-pass simplification was also
    reverted at the user's direct request — the two-pass
    drawing stands. While the *resolved* shadow is on (mode
    `On`, or `Explorer` with ListviewShadow on), the created
    label font's weight is halved from the system LOGFONT
    weight (`ApplyLabelShadowWeightCompensation` in
    `AppSettings.h`, applied in the popup and the preview,
    fallback font included); shadow off keeps the system
    weight 1:1. The numeric halving alone is a no-op for the
    stock Segoe UI — GDI renders weights 100..400 pixel-
    identical as Regular (probe-verified), so once the halved
    weight reaches 200 the helper switches the face to
    `Segoe UI Light` / `FW_LIGHT` (white core ≈56% of Regular
    at -15px); other faces keep the numeric halving only);
    Explorer follows `HKCU\...\Explorer\Advanced\ListviewShadow`
    (`ResolveLabelShadow`/`ExplorerLabelShadowEnabled` in
    `AppSettings.h`, default on when absent). The combo labels
    the Explorer value "Follow system" (ru: «Следовать
    системе») for both this mode and `FontSmoothingMode`
  - `FontSmoothingMode`: Explorer=0/On=1/Off=2 font rendering
    quality for icon labels (`CLEARTYPE_QUALITY` when on and the
    shadow is off, grayscale `ANTIALIASED_QUALITY` when on with
    shadow — ClearType assumes an opaque solid background,
    `NONANTIALIASED_QUALITY` when off; a font property, not an
    extra draw layer; independent of the shadow); Explorer
    follows `SPI_GETFONTSMOOTHING`
    (`ResolveFontSmoothing`/`ExplorerFontSmoothingEnabled`).
    Label font itself is the desktop icon-title font from
    `HKCU\Control Panel\Desktop\WindowMetrics\IconFont`
    (`LoadDesktopIconTitleFont` in `AppSettings.h`, height scaled
    by display DPI in the popup; `SPI_GETICONTITLELOGFONT`
    returns a zeroed struct on this Win11 system and must not be
    trusted), used by both the popup and the preview; the popup
    uses `lfHeight` unscaled (Explorer does too — scaling it by
    DPI made popup labels larger than desktop ones)
  - `CustomLabelColor`: 1/0 + `LabelColor`: COLORREF (default black,
    unused unless custom; `ResolveLabelColor` falls back to the
    theme text color)
  - `TileSpacingPx`: signed −24..48 px at 96 DPI (stored as DWORD of
    the signed value), 0 = historical spacing
  - `SinglePopupDelayMs`: 0..600 (absent = `DefaultSinglePopupDelayMs`
    = half the Windows double-click time, clamped 100..400)
- `Localization.h` — UI strings: built-in English defaults overridden
  by `locales\<code>.ini` next to the exe (UTF-8 ini, `[section]` +
  `key=value`, `\n` unescapes to a newline; composite keys are
  `section.key`). The Settings language list is discovered dynamically
  from the `*.ini` files in `locales\` (`DiscoverLanguages`): each
  file's display name comes from its `[main]` section
  `language=...` value; files without it are ignored; no files ⇒
  built-in English fallback entry. The selected code is resolved via
  `ResolveLanguageCode` (requested → OS default → `en` → first
  available). Loaded once into the `CApp` singleton
  (`reloadLocalization()` re-reads it live — dialogs hold a reference
  to the stable `Localization` object and call `RefreshTexts()` after
  a language switch; CMake copies `locales/` next to the binary).
  There is no `[settings.language]` section anymore: `settings.language`
  is only the "Language:" label key; combo item names come from the
  locale files. The legacy `Language` DWORD is migrated to the code.
  Resource templates themselves are English; all runtime texts
  (dialogs, tray menu, popup empty/back labels) go through it.
- `SettingsDialog.h` / `AboutDialog.h` — ATL `CDialogImpl`, texts set at
  runtime from `Localization`, centered with `CenterWindow()` **without**
  a parent (the main window is hidden, 0×0). **Modeless** (`Create()` +
  `ShowWindow`, close = `DestroyWindow()` from button/Esc/`WM_CLOSE`):
  Settings applies live on every combo `CBN_SELCHANGE`, on the
  checkboxes (`BN_CLICKED`: show labels / hide broken
  shortcuts / preload icons — the preload callback fires on both
  edges, so turning preload off cancels a running walk — / simple
  context menu / run at startup (writes the HKCU Run entry, reverts
  the checkbox on failure) / show system / show hidden / open in
  Explorer on double-click) and on the animation/transparency/blur
  trackbars `WM_HSCROLL` (writes the shared `Settings` from
  `MainWindow` and saves to the registry immediately — no
  OK/Cancel, the dialog can stay open while testing on the desktop;
  the Language combo reloads localization immediately via a callback
  into `MainWindow`/`CApp`). **Three tabs** (`SysTabControl32`
  `IDC_TAB_SETTINGS`, `TCN_SELCHANGE`): all page controls live on
  the one dialog template and `SetActivePage` only toggles their
  visibility (General: click-mode autoradios + bypass/language
  combos + behaviour checkboxes, the open-in-Explorer checkbox
  enabled only in Single mode; Display: icon size/layout combos,
  animation-duration slider 0..1500 ms with a value label,
  transparency/blur sliders, labels checkbox, and an owner-drawn live
  preview `IDC_PREVIEW` (`WM_DRAWITEM`) that renders sample desktop
  entries with the current settings — synthetic scene blurred and
  blended per transparency/blur, tiles via `GetTileMetrics`, scatter
  animation replayed on entering the tab and when the animation
  slider changes (`TB_THUMBTRACK` excluded — it restarts on
  release/keys); Exceptions: listbox + edit + Add/Edit/Delete with
  an inline editing state (Add becomes Save, Enter in the edit
  commits via the synthesized `IDOK`, double-click edits,
  case-insensitive duplicates rejected), persisted immediately).
  Display additionally has the background-mode selector ("Mode",
  first row above icon size; on Windows 10 it shows Legacy disabled),
  fraction value labels next to the
  transparency (0.00–1.00) and blur (radius normalized 0..50 px →
  0..1) sliders, a label-shadow mode combo immediately followed
  by the font-smoothing combo (the two sit in adjacent rows;
  both offer Explorer/On/Off internally, labelled "Follow
  system" for the Explorer value), a custom-label-color
  checkbox + owner-drawn swatch button (`ChooseColorW`), and an
  icon-spacing slider (−24..+48 px, 0 = standard). **Tab background**: `OnInitDialog` calls
  `EnableThemeDialogTexture(m_hWnd, ETDT_ENABLETAB)` so the current
  visual theme paints the dialog background as a tab page
  (`TABP_BODY`) and the standard controls get the matching
  background automatically (high contrast included). Do **not** add
  `WM_CTLCOLOR*` handlers or fill the tab body manually: hard-coded
  `COLOR_WINDOW`/`COLOR_3DFACE` disagreed with the tab control's own
  body on Windows 11, and subclassing/filling or region-clipping the
  tab control either covered the sibling page controls or hid the
  tab borders. The tab control stays fully visible with its themed
  frame. `uxtheme` is linked for `EnableThemeDialogTexture`.
  **Language-switch repaint**: rebuilding tab items repaints the
  tab over its sibling controls and erased them until hovered;
  `RefreshTexts` ends with
  `RedrawWindow(RDW_INVALIDATE|RDW_ERASE|RDW_ALLCHILDREN)`.
  Preview corners use the same anti-aliased rounded-rect coverage
  and border blend as the real Legacy popup (`RoundedRectMask.h`) so
  the blended scene does not spill square corners and the preview arcs
  match the popup's smooth rounding (border is blended into the
  preview scene pixels; no GDI `RoundRect` stroke is drawn there).
  In DWM preview mode the popup rect is drawn square with no border,
  matching the real DWM popup.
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
  manifest `PerMonitorV2`. The manifest is the template
  `src/PopupDesktopFolders.manifest.in`; `src/CMakeLists.txt`
  `configure_file`s it into the build dir and adds the generated
  file to the target sources (MSVC passes it to the linker as a
  manifest dependency). Its `assemblyIdentity` version is written
  as `@PROJECT_VERSION_MAJOR@.@PROJECT_VERSION_MINOR@.@PROJECT_VERSION_PATCH@.0`,
  so it follows `VERSION` like the resource version and is never
  edited by hand; `CMAKE_CONFIGURE_DEPENDS` on `VERSION` also
  re-runs the configure step when the version is bumped.

Other repository files: `tests/` (TestHarness as in ShiftSwitch:
LayoutEngine / AppSettings / Localization / FolderContents / RoundedRectMask),
`locales/en.ini` +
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
- Test quirk: `IconCacheTests` uses the shared temp dir
  `%TEMP%\PopupDesktopFoldersIconTests` (wiped and recreated at start),
  so do not run `ctest` for several presets in parallel — they race on
  that dir and can spuriously fail `IsBrokenShortcut` checks.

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

## Verified Status (1.0.0)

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
  layouts, large icons, Settings and About (1.0.0), Esc closes. Smoke
  scripts live outside the repo:
  `%TEMP%\opencode\smoke_existing.py`, `smoke_layouts.py` (Python
  scripts need `SetProcessDpiAwarenessContext(-4)`, otherwise
  coordinates are scaled ×1.25).
- In the exe: `FileVersion`/`ProductVersion` = 1.0.0 (the embedded
  manifest identity version follows `VERSION` too, see Resources).
  Registry settings were reset to defaults after testing.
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
- Settings-tabs batch live-verified on the real desktop (x64
  Release, DPI 125%, scripts `%TEMP%\opencode\live_tabs_verify.py`
  + `live_exc_verify.py`, screenshots in
  `%TEMP%\opencode\live_tabs\`): three tabs switch and hide/show
  their groups; General radios write `ClickMode` and enable
  `OpenInExplorerOnDoubleClick` only in Single mode; Run-at-startup
  checkbox writes/deletes the quoted-exe Run value and reverts
  cleanly; show-system/show-hidden toggles write the registry
  (filtering covered by unit tests); Display preview renders real
  desktop entries with layout/opacity/blur applied live and the
  animation slider writes `AnimationDurationMs` (legacy
  `AnimationSpeed=0` migrated to Off); Alt+double-click a desktop
  folder opens its Properties window (no popup, no bypass);
  single-click popup works, and in Single mode with the checkbox
  on, the second click of a double-click opens the folder in
  Explorer (CabinetWClass). Exceptions Add/Edit(Save)/Delete
  verified with real mouse clicks (`*.ico` edited to `*.tmp`,
  `.*` deleted); registry values and the Run entry were restored
  afterwards and the fixed Release binary left running.
  **Live-test trap**: never `SendMessage` a pointer-carrying
  message (e.g. `TCM_GETITEMRECT`) into this process from a
  Python/std test harness — cross-process pointers are not
  marshaled for such messages and the tab control crashes writing
  through the foreign pointer (looks exactly like an app COMCTL32
  crash, confirmed via cdb stack: COMCTL32 write while dispatching
  the sent message). Click tabs by dialog-rect fractions instead.
- Follow-up fixes live-verified (x64 Release, scripts
  `%TEMP%\opencode\live_tabs2_verify.py` + `live_bg_color.py`,
  screenshots in `%TEMP%\opencode\live_tabs2\`): tab body now
  paints the system dialog face (no white page, no label bands);
  language switch RU↔EN keeps every control visible without
  hover; preview corners follow the rounded popup region;
  opacity/blur fraction labels track their sliders (0.64/0.30 in
  shots); label-shadow combo writes `LabelShadowMode` and the
  preview renders the shadow; custom color via ChooseColor
  writes `LabelColor=RGB(255,0,0)` and the preview labels render
  red with shadow; spacing slider writes `TileSpacingPx`
  (±24/−12/0 exercised, registry-checked). Real popup re-opened
  with the new settings. Registry restored after the tests; fixed
  Release binary left running. All four build configurations
  (`ctest`) pass.
- Follow-up fixes live-verified (scripts
  `%TEMP%\opencode\live_fixes3.py` + `live_bg_color.py`, shots in
  `%TEMP%\opencode\live_fixes3\` and `live_tabs2\`): with Windows
  set to double-click and the app in Single mode, Alt+single on a
  folder opens nothing (no popup, no Properties), Alt+double on
  the folder **and** on a file (`bios.cmd`) opens Properties;
  double-click in Single+open-in-Explorer mode never shows the
  popup (polled visibility over the whole gesture) and Explorer
  opens the folder; tab body pixels match the dialog strip
  exactly (240,240,240 — subclass fill, see SettingsDialog);
  label shadow in popup and preview (strengthened to two passes,
  then walked back and finally changed to a 1px all-directions
  halo contour — the "font smoothing on" desktop look — after the
  user found the 2px version drifted too far; see the next
  entries). During
  diagnosis a stray synthetic click at
  (0,0) from the old `live_tab_repro.py` opened the Start menu
  and Process Explorer behind the dialog — that script's
  cross-process `TCM_GETITEMRECT` crash path is the same trap
  noted above; don't reuse it as-is.
- Second follow-up live-verified (`live_fixes4.py`, shots in
  `%TEMP%\opencode\live_fixes4\`): the `DCX_CLIPSIBLINGS` tab fill
  no longer paints over page controls — Display controls are
  fully visible immediately after the tab click with no hover;
  label shadow is a single 1px pass again; the General-tab
  popup-delay slider shows the system-derived default (250 ms at
  a 500 ms Windows double-click time) and double-click in
  Single+open mode produced no popup visibility in polling while
  Explorer opened, single click still pops up. Registry restored
  (delay value absent again, so the default tracks the Windows
  setting); fixed Release binary left running. All four
  configurations build and `ctest` passes.
- Third follow-up live-verified (`live_fixes5.py`, shots in
  `%TEMP%\opencode\live_fixes5\`): subclass tab fill now covers
  the header surround too (four strips around the header items'
  bounding box) with sibling invalidation — General and Display
  bodies are uniformly the dialog face color (pixel-matched
  240,240,240) with all controls crisp on open and on tab switch;
  label shadow at that point was the 1px-in-all-directions black
  halo (font-smoothing desktop look) in popup and preview,
  replacing the diagonal drop shadow. Registry restored; fixed
  Release binary left running. All four configurations build and
  `ctest` passes.
- Fourth follow-up live-verified (`live_fixes6.py`, shots in
  `%TEMP%\opencode\live_fixes6\`): the tab fill/subclass was
  removed entirely at the user's request — tab bodies are the
  themed default white again, with `WM_CTLCOLOR*` returning the
  `COLOR_WINDOW` brush so label/button text backgrounds match
  the body and show no rectangles; the diagonal drop shadow was
  restored as its own setting and the 1px halo became a separate
  "Font smoothing" setting (Explorer/On/Off, Explorer follows
  `SPI_GETFONTSMOOTHING`) — preview verified with smoothing
  Off (shadow only), On (halo+shadow), and shadow Off + smoothing
  On (halo only). Registry restored; fixed Release binary left
  running. All four configurations build and `ctest` passes.
- Fifth follow-up live-verified (`live_fixes7.py`, shots in
  `%TEMP%\opencode\live_fixes7\`): the halo-as-smoothing was
  replaced per the user's Explorer screenshot — labels now get
  the font-smoothing *rendering quality* (ClearType vs
  non-antialiased, chosen at font creation in popup and preview)
  and the drop shadow became a soft two-step grey shadow offset
  2px/1px down-right (distinct soft shadow in the preview crop,
  no contour). Combinations exercised via the combos (smoothing
  Off/On, shadow Off). Registry restored; fixed Release binary
  left running. All four configurations build and `ctest` passes.
- Sixth follow-up live-verified (`live_fixes8.py`, shot in
  `%TEMP%\opencode\live_fixes8\`): comparing popup labels against
  Explorer desktop labels side by side, the user found the
  two-step shadow read as a hard contour/ghost. Labels then used a
  single mid-grey shadow pass at (1,1) and the actual desktop
  icon-title font from `WindowMetrics\IconFont` (Segoe UI,
  height scaled by DPI; `SPI_GETICONTITLELOGFONT` returns a
  zeroed LOGFONT on this machine — a silently wrong font if
  trusted). Registry restored; fixed Release binary left running.
  All four configurations build and `ctest` passes.
- Seventh follow-up live-verified (`live_fixes8.py` rerun, shot in
  `%TEMP%\opencode\live_fixes8\`): per the user's description of
  Explorer's pipeline, the shadow is now a real alpha-mask blur
  (`LabelShadowText.h`: coverage mask from a white raster, two
  box-blur passes ~2px, offset (2,2)-scaled down/right,
  translucent-black composite under the glyphs) and the main
  text switches to grayscale AA while the shadow is on
  (ClearType only with smoothing on + shadow off). Popup crop
  shows solid white glyphs with only a soft blurred shadow
  bottom-right, matching the desktop labels in the user's
  screenshot. Registry restored; fixed Release binary left
  running. All four configurations build and `ctest` passes.
- Eighth follow-up live-verified (`live_fixes8.py` rerun, shot in
  `%TEMP%\opencode\live_fixes8\`): per the user's explicit
  instruction the hand-rolled alpha-mask shadow was replaced
  with comctl32 `DrawShadowText` (offset (1,2) scaled, black
  shadow, grayscale-AA font while shadow is on — the exact call
  and parameters the desktop list view uses; manifest already
  carries the Common-Controls v6 dependency). The popup crop
  shows solid white glyphs with the system shadow only
  bottom-right, matching the desktop labels in the user's
  screenshot. The desktop title font still comes from
  `WindowMetrics\IconFont` (SPI returns a zeroed LOGFONT on this
  machine). Registry restored; fixed Release binary left
  running. All four configurations build and `ctest` passes.
- Ninth follow-up live-verified (`live_fixes8.py` again, shot in
  `%TEMP%\opencode\live_fixes8\`): the user still found the
  `DrawShadowText` and then GDI+ efforts un-Explorer-like (GDI+
  shadow glyphs drifted horizontally from the GDI main text).
  The shadow is now the GDI alpha-mask pipeline (same-font
  raster, 2-pass box blur, offset (1,1)-scaled, strength 170)
  with grayscale AA main text while shadow is on; the popup crop
  shows solid glyphs with only a soft blurred fringe
  bottom-right, matching the desktop labels in the user's
  screenshot. Registry restored; fixed Release binary left
  running. All four configurations build and `ctest` passes.
- Tenth follow-up live-verified (`live_fixes8.py` again, shot in
  `%TEMP%\opencode\live_fixes8\`): at the user's direction the
  alpha-mask shadow was replaced back with comctl32
  `DrawShadowText` (offset (1,1) scaled, black), but drawn into
  a RECT widened by 1px right/down so the shadow is not clipped
  at the rect edge (the mask version's shadow was nearly
  invisible at strength 170 after blur). Popup crop shows the
  solid glyphs with the system shadow fringe bottom-right, as
  in the earlier accepted version. Registry restored; fixed
  Release binary left running. All four configurations build and
  `ctest` passes.
- Shadow two-pass tweak live-verified (`live_fixes8.py` again,
  shot in `%TEMP%\opencode\live_fixes8\`): RECT widening
  reverted; `DrawShadowText` is now called twice over the same
  rect — a far black pass at (2,2) scaled under a normal (1,1)
  pass with the real text — so the bottom-right fringe extends
  to 2px while the top-left keeps its (1,1) fringe (a single
  offset shift trades one corner against the other). Same in
  the preview at fixed (2,2)/(1,1). Popup crop shows the
  extended bottom-right fringe with unchanged top-left.
  Registry restored; fixed Release binary left running.
- Label boldness report (popup labels read bolder than
  desktop icon labels; font LOGFONT itself is identical —
  registry weight 400 — an offscreen GDI probe showed the
  white glyph core unchanged across shadow variants, with the
  extra offset impressions widening only the dark fringe):
  a single-pass simplification was tried and then reverted at
  the user's direct request, so the two-pass shadow above
  stands as it was — popup far pass grey-at-(1,1) with its
  shadow at (3,3) in an offset/widened rect, preview far pass
  black on the same rect at (2,2) — in both the popup and the
  Display preview. Compensation then landed instead: while
  the resolved shadow is on, the created label font weight is
  halved from the system LOGFONT weight in the popup and the
  preview via `ResolveLabelFontWeight`/
  `ApplyLabelShadowWeightCompensation`; shadow off keeps the
  weight 1:1. Follow-up: the plain numeric 400→200 changed
  nothing on screen (weights 100..400 render pixel-identical
  for Segoe UI — probe), so the helper now also switches the
  stock face to `Segoe UI Light`; the user was also running
  the stale `bin\Debug` build while only Release had been
  rebuilt. Same batch: the background slider was renamed
  everywhere from opacity to transparency (popup already used
  the number as the scene share; the preview's inverted
  formula now matches, legacy registry key migrates), and the
  shadow/smoothing combos' Explorer value was relabelled
  "Follow system" with the two combos moved into adjacent
  rows. Unit-tested (`AppSettingsTests`), builds + `ctest`
  pass in all presets (the x64-debug app initially failed to
  link — LNK1104, the exe locked by the running instance;
  the instance was closed at the user's request, Debug
  rebuilt and the new binary relaunched); live look still
  pending.

- Rounded-corner/border anti-aliasing live-verified (x64 Release,
  script `%TEMP%\opencode\live_aa_corners.py`, shots in
  `%TEMP%\opencode\aa_corners\`): the `SolidWorks` desktop folder
  popup (Single mode, one click) and the Display-tab preview both
  show the corner arcs and the 1px border ramping through
  intermediate shades into the desktop/scene behind (10x nearest
  crops checked), with no bright premultiply halo at the edge.
  Popup closed with Esc, settings closed untouched, windows
  restored, new Release binary left running. Builds (x64/x86
  Debug/Release) and `ctest` pass; `RoundedRectMaskTests` pin the
  signed-distance coverage, border band and premultiplication.

## Known Limitations / Next Steps

- Popup background selector live-verified on Windows 10 (x64
  Release, script `%TEMP%\opencode\live_dwm_bg_phase*.py`, shots in
  `%TEMP%\opencode\live_dwm_bg\`): Display tab shows the "Режим
  работы" combo with only Legacy selected, transparency/blur sliders enabled,
  the Legacy popup renders with snapshot blur, nested folder click and
  Back reuse the same popup window, and Esc closes it; registry restored
  (the absent `PopupBackgroundMode` value deleted again), new Release
  binary left running.
- DWM acrylic mode (`PopupBackgroundMode=DwmAcrylic`) is **not yet
  live-verified on Windows 11**: the development machine here is
  Windows 10 (build 19045), where the availability probe correctly
  reports unavailable and only Legacy renders (verified by a console
  probe against the built `PopupBackdrop.cpp`). The design assumes
  `DWMSBT_TRANSIENTWINDOW` is drawn behind a `WS_EX_LAYERED` window
  whose untouched pixels are alpha 0, and that the two-matte alpha
  reconstruction looks right over the live acrylic (the DWM popup is square with no border/corners)
  — both need a
  visual check on a real Win11 desktop (first frame, matte-reconstructed
  text/icons, border/corners, background following a wallpaper/window
  change behind the open popup, plus no no-acrylic flash or drop-outs
  from the active-caption fix, which is not live-verified here).
- Icon preload walks only real folders one level down from the
  desktop folders (folder shortcuts load on demand), and is
  capped (2000/folder, 8000 total) so a huge folder cannot stall
  it forever; it is best-effort warm-up, not a guarantee.
- Autostart: the in-app "Start with Windows" checkbox (General
  tab) writes/deletes the same HKCU Run entry the installer creates
  (value name `Popup Desktop Folders`, quoted current-exe path).
  The checkbox reflects the real entry for the *running* exe, so a
  portable/dev copy shows unchecked while the installer entry for
  the installed copy exists; toggling repoints the entry at the
  running exe. `App::start` syncs the setting from the real entry.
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
  `m_backdrop.Create(windowRect, backgroundColor, transparency, blur, dpi)`.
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
