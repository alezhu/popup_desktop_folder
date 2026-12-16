# Popup Desktop Folders

A small tray utility for Windows: clicking a folder on the desktop
does not open Explorer, but shows a popup window with the contents
of that folder as icons. Holding the configured key
(Ctrl / Alt / Shift) opens the folder in the usual way.

By default, double-click is used (the first click still selects
the icon as usual); single-click can be enabled in Settings.
Files and virtual desktop items ("This PC",
"Recycle Bin", etc.) are not intercepted and open as before;
a shortcut to a folder shows the contents of the target folder.

## Settings

Opened by double-clicking the tray icon or via the
"Settings…" item in the tray menu (right-click).

- **Icon size** — "As in Explorer" (the size is taken from the
  current desktop icon view), "Small" (32), "Medium" (48),
  "Large" (96).
- **Icon layout**
  - "Standard menu (vertical list)" — a vertical list, like a
    usual menu;
  - "Multiple columns (grid)" — a grid, with the number of
    columns ≈ √N.
- **Animation speed** — Off / Slow / Normal / Fast.
  Items scatter from the click point with a stagger, one after
  another; on close, they gather back.
- **Bypass key** — Ctrl, Alt, Shift, or none.
- **Click mode** — double-click or single-click.
- **Show icon labels** — if turned off, only the icons themselves
  are visible in the popup window; the item name is shown in a
  tooltip on hover.
- **Hide broken shortcuts** — if enabled, link items whose target
  does not exist are not shown in the list.
- **Standard context menu without Explorer extensions** — if enabled
  (the default), an item's context menu shows only the standard
  commands, without items from third-party shell extensions, with a
  "Full menu…" item for access to the full menu. If disabled,
  the full menu is built immediately.
- **Cache desktop icons at startup** — if enabled,
  at program startup a background thread caches icons
  of files from the desktop folders and their nested folders (one
  level deep), so that popups open with ready-made icons.

For lists and grids, when there is not enough space, mouse-wheel
scrolling is available. Keyboard: arrows — navigate, Enter —
open, Esc — close.

**Item context menu**: right-clicking an icon in the list
(or the Menu / Shift+F10 keys) opens the item's context menu
— the same as in Explorer. The mode is controlled by the
"Standard context menu without Explorer extensions" setting
(enabled by default):

- **Simple (default)** — standard commands ("Open",
  "Properties", "Copy", "Delete", etc.) without items from
  third-party shell extensions ("Add to archive", "Scan with
  antivirus", etc.). At the bottom of the menu there is a
  "Full menu…" item, which opens the full menu with extensions.
- **Full** — the usual context menu with all items from
  registered shell handlers (built in a background thread with
  a 3-second timeout; if building hangs, a built-in menu is shown
  as a fallback).

Right-clicking empty space inside the popup window does nothing
(the window stays open).

Settings are stored in `HKCU\Software\PopupDesktopFolders`.

## Building

CMake 3.20+ and Microsoft Visual C++ (Visual Studio) are required.
ATL is used for windows/dialogs (`CWindowImpl`, `CDialogImpl`,
`CComPtr` for shell COM); WTL is not required and is not
a dependency of the project.

```bat
build.cmd            :: Debug, x64 + x86
build.cmd release    :: Release, x64 + x86
```

or using presets:

```bat
cmake --preset x64-release
cmake --build --preset x64-release
ctest --preset x64-release
```

Binaries: `bin\<CONFIG>\PopupDesktopFolders64.exe` (x64) and
`bin\<CONFIG>\PopupDesktopFolders.exe` (x86), tests —
`bin\tests\<ARCH>\<CONFIG>\PopupDesktopFoldersTests.exe`.

The project version lives in the `VERSION` file (the single
source of truth) and from there ends up in CMake, the exe version
resource, the application manifest and the "About" window.

### Installer

Separate installers for x86 and x64 are built by the NSIS script
`installer/installer.nsi` from the Release binaries in `bin\Release\`;
NSIS 3 must be installed (`makensis.exe` in `PATH` or in the
standard folder `C:\Program Files (x86)\NSIS`):

```bat
build.cmd release
installer\build-installers.cmd
```

The script builds both installers:
`installer\Popup-Desktop-Folders-Installer_<version>-x86.exe` and
`-x64.exe` (inside — an exe of the required bitness, `locales/` and
`LICENSE`). The installer does not require administrator rights: it
installs the program to `%LOCALAPPDATA%\Programs\Popup Desktop Folders`,
creates a shortcut in the current user's Start menu, adds
autostart when signing in to Windows and launches the program after
installation. Reinstalling silently removes the
previous version; uninstallation is via Windows "Apps & features"
(removes the files, the shortcut and the autostart entry). On 32-bit
Windows the x64 installer refuses to run and suggests the
x86 version.

### GitHub release

Publishing a version: update `VERSION`, move entries from
`## [Unreleased]` into a `## [<version>] - <date>` section in
`CHANGELOG.md` and push the `vX.Y.Z` tag. The `Release`
workflow (`.github/workflows/release.yml`) builds Release x64/x86,
runs the tests, builds the two installers
`Popup-Desktop-Folders-Installer_<version>-x64.exe` / `-x86.exe`
(NSIS is installed in the workflow via Chocolatey, the `nsProcess`
plugin is downloaded separately) and creates a
GitHub Release with a description from the corresponding
`CHANGELOG.md` section (the
`.github/scripts/extract_release_notes.py` script; if there is no
version section yet, `[Unreleased]` is used). The tag must match
`VERSION`, otherwise the workflow will fail with an error.

## Limitations

- Works on Windows 10/11; virtual desktop items
  are not intercepted.
- Hidden files do not appear in folder contents.
