# Changelog

All notable changes to this project are documented in this file.

The format is based on [Keep a Changelog](https://keepachangelog.com/en/1.1.0/),
and this project adheres to [Semantic Versioning](https://semver.org/spec/v2.0.0.html).

## [Unreleased]

### Added

- Initial version: double-clicking (or single-clicking, configurable) a folder on the Windows desktop shows its contents as an animated popup with desktop-style icons instead of opening Explorer; holding the configured modifier key (Ctrl/Alt/Shift) opens the folder as usual. Folders inside the popup open in place with a "Back" entry instead of launching Explorer.
- Configurable icon sizes: as in Explorer, small, medium and large.
- Configurable layouts: standard vertical menu (list) or multiple columns (grid), with mouse-wheel scrolling when the contents do not fit.
- Configurable animation speed, system tray icon with settings and about dialogs.
- Translucent frosted-glass popup background over a smoothly blurred desktop, with configurable opacity and blur amount.
- Optional icon-only popups: icon labels can be hidden in Settings, leaving only the icons with a tooltip showing the name on hover.
- Optional hiding of broken shortcut items whose target file does not exist.
- Desktop folder icons are cached in the background at startup so popups open with icons ready; this can be turned off in Settings.
- Popups open smoothly: after double-clicking a desktop folder, mouse movement no longer lags or stutters while the popup window is being prepared — the popup appears promptly and the cursor stays responsive throughout.
- New application icon (executable, system tray and About dialog) with folder artwork.
- Right-clicking a popup item shows the standard Explorer context menu without shell-extension items, plus a "Full menu" item that opens the complete menu with extensions; this can be turned off in Settings to show the full menu directly.
- Clicking a popup item with Alt held opens that item's system Properties instead of opening the item or navigating into the folder.
- Ready-to-run downloads: pushing a version tag (`vX.Y.Z`) automatically builds the release and publishes a GitHub release with x64 and x86 packages (program, localization files and license) whose description is taken from the matching section of this changelog.

### Changed

- Unified DesktopView ownership: the single `DesktopView` instance now lives in `MainWindow` and is shared with the mouse hook via `IDesktopClickSink::GetDesktopView()`. This eliminates a duplicate `OpenProcess` handle and a duplicate `VirtualAllocEx` remote buffer in Explorer's address space.

### Fixed

- Right-clicking a popup item again reliably shows the item's context menu after the popup code restructuring; it had silently stopped appearing altogether.
- The 32-bit build now works on 64-bit Windows: double-clicking a desktop folder shows its popup instead of opening Explorer (desktop item names could not be read across the 32/64-bit boundary).
- Clicking a desktop folder again while its popup is open (the same folder or a different one) no longer opens that folder in Explorer: the dismissing click now counts as the first click of the new double-click, so the next click shows the popup for the clicked folder instead.
- Right-clicking an item inside an open popup (or pressing the Menu key / Shift+F10) now reliably shows that item's context menu instead of closing the popup and showing the desktop context menu; the popup stays open underneath and closes after a menu command is used. If a shell extension hangs while building the full menu, a basic menu is shown instead of freezing.
- The language selector in Settings shows "English" and "Русский" again when the localization files are missing next to the program.
- Popups open faster and without stutter when the background icon preloading is still running: icon loading in the popup no longer waits for the preloading thread to finish extracting an unrelated icon.
- Background icon preload no longer caches lower-quality icons: preloading previously worked without a COM apartment on its worker thread, so the shell icon API could silently fall back to a smaller icon that then stayed cached and made some popups show icons smaller than chosen in Settings.
- The icon cache no longer leaks icon handles: requesting a popup icon no longer leaves a duplicate copy of the icon undisposed, so the program no longer accumulates unused system resources over time.
- Turning off background icon preloading in Settings now actually stops a preload that is already running instead of letting it finish caching every icon in the background.
- Right-clicking a popup item: Cut and Copy in the context menu now actually place the item on the clipboard, in both the simple menu and the full shell menu, and the Send to submenu is no longer empty (it is present in the simple menu too now, and its entries load in the full menu).

### Removed

- Fan, spiral and circle layouts. Only the vertical list and the grid remain; a previously saved fan/spiral/circle choice falls back to the vertical list.
