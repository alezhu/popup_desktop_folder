# Changelog

All notable changes to this project are documented in this file.

The format is based on [Keep a Changelog](https://keepachangelog.com/en/1.1.0/),
and this project adheres to [Semantic Versioning](https://semver.org/spec/v2.0.0.html).

## [Unreleased]

### Added

- Initial version: double-clicking (or single-clicking, configurable) a folder on the Windows desktop shows its contents as an animated popup with desktop-style icons instead of opening Explorer; holding the configured modifier key (Ctrl/Alt/Shift) opens the folder as usual. Folders inside the popup open in place with a "Back" entry instead of launching Explorer. Clicking a desktop folder while a popup is already open — the same folder or a different one — shows the popup for the clicked folder instead of opening it in Explorer. Other desktop icons (programs, files and their shortcuts) keep their usual double-click behavior in both click modes; single-click mode applies to folders only.
- Both the 64-bit and 32-bit builds are supported, including the 32-bit build on 64-bit Windows.
- Configurable icon sizes: as in Explorer, small, medium and large.
- Configurable layouts: standard vertical menu (list) or multiple columns (grid), with mouse-wheel scrolling when the contents do not fit.
- Configurable animation speed, system tray icon with settings and about dialogs.
- Interface in English and Russian, switchable in Settings; the language selector in Settings shows "English" and "Русский" even if the localization files next to the program are missing.
- Translucent frosted-glass popup background over a smoothly blurred desktop, with configurable opacity and blur amount.
- Optional icon-only popups: icon labels can be hidden in Settings, leaving only the icons with a tooltip showing the name on hover.
- Optional hiding of broken shortcut items whose target file does not exist.
- Desktop folder icons are cached in the background at startup so popups open with icons ready and at the size chosen in Settings; popups open without waiting for this background caching to finish, and turning the caching off in Settings also stops background caching that is already in progress.
- Popups open smoothly: after double-clicking a desktop folder, mouse movement no longer lags or stutters while the popup window is being prepared — the popup appears promptly and the cursor stays responsive throughout.
- New application icon (executable, system tray and About dialog) with folder artwork.
- Right-clicking a popup item (or pressing the Menu key / Shift+F10) shows the standard Explorer context menu for that item without shell-extension items, plus a "Full menu" item that opens the complete menu with extensions; this can be turned off in Settings to show the full menu directly. Both menus support Cut and Copy, placing the item on the clipboard, and the Send to submenu, which is also present in the standard menu. The popup stays open underneath the menu and closes after a menu command is used; if a shell extension hangs while building the full menu, a basic menu is shown instead of the popup freezing.
- Clicking a popup item with Alt held opens that item's system Properties instead of opening the item or navigating into the folder.
- Windows installers for x86 and x64: per-architecture setup programs instead of zip archives. Installing needs no administrator rights: it adds a Start menu shortcut for the current user, enables autostart at sign-in, starts the program, and the program can be removed from the Windows Apps settings afterwards.
