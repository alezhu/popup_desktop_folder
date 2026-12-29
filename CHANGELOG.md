# Changelog

All notable changes to this project are documented in this file.

The format is based on [Keep a Changelog](https://keepachangelog.com/en/1.1.0/),
and this project adheres to [Semantic Versioning](https://semver.org/spec/v2.0.0.html).

## [1.2.2] - 2026-12-29

### Fixed

- Clicking a desktop shortcut no longer activates the wrong item when another desktop item has the same displayed name (for example, a shortcut `SAP.lnk` and a folder `SAP`): the clicked item itself is used, so a shortcut to a file keeps its normal Explorer behavior instead of opening the same-named folder, and Alt-click shows the shortcut's own Properties.

## [1.2.1] - 2026-12-29

### Fixed

- Desktop shortcuts to programs and files are no longer intercepted in double-click mode: the click is passed to Windows Explorer, so the shortcut launches with its own parameters and settings (for example, Chrome shortcuts for different profiles open their own profile instead of the last-used one). Previously the program launched the shortcut target directly and its arguments were lost.

## [1.2.0] - 2026-12-17

### Changed

- Programs and documents opened from a popup now start with the folder containing the item as their working directory, so files next to the item are found regardless of where the program itself was launched from.

## [1.1.0] - 2026-12-16

### Changed

- The language list in Settings is now built automatically from the language files in the `locales` folder next to the program, so additional languages can be added by placing a new `locales\<code>.ini` file there (with its display name in the `[main]` section, `language=...`). The previously selected language is kept after updating.

### Fixed

- In the Settings window, the tab page and the labels, checkboxes and sliders on it now use the system's tab-page background, so the controls blend into the page and the tab borders remain visible.

## [1.0.0] - 2026-12-16

### Added

- Initial version: double-clicking (or single-clicking, configurable) a folder on the Windows desktop shows its contents as an animated popup with desktop-style icons instead of opening Explorer; holding the configured modifier key (Ctrl or Shift) opens the folder as usual. Alt-clicking a desktop item opens its Properties window just like in Explorer, following the Windows click-to-open setting (Alt+double-click when Windows is set to double-click, Alt+single-click when it is set to single-click), regardless of the popup click mode. Folders inside the popup open in place with a "Back" entry instead of launching Explorer. Clicking a desktop folder while a popup is already open — the same folder or a different one — shows the popup for the clicked folder instead of opening it in Explorer. Other desktop icons (programs, files and their shortcuts) keep their usual double-click behavior in both click modes; single-click mode applies to folders only.
- Both the 64-bit and 32-bit builds are supported, including the 32-bit build on 64-bit Windows.
- Configurable icon sizes: as in Explorer, small, medium and large.
- Configurable layouts: standard vertical menu (list) or multiple columns (grid), with mouse-wheel scrolling when the contents do not fit.
- Configurable popup open/close animation duration (0 ms disables the animation), system tray icon with settings and about dialogs.
- Interface in English and Russian, switchable in Settings; the language selector in Settings shows "English" and "Русский" even if the localization files next to the program are missing.
- Translucent frosted-glass popup background over a smoothly blurred desktop, with configurable transparency and blur amount. The popup's rounded corners and its one-pixel border are smoothly anti-aliased — including in the live example on the Display tab — so the corner rounding no longer shows visible pixel steps.
- Optional icon-only popups: icon labels can be hidden in Settings, leaving only the icons with a tooltip showing the name on hover.
- Optional hiding of broken shortcut items whose target file does not exist.
- Desktop folder icons are cached in the background at startup so popups open with icons ready and at the size chosen in Settings; popups open without waiting for this background caching to finish, and turning the caching off in Settings also stops background caching that is already in progress. Cached icons follow the items they belong to: if a file or folder is replaced, edited or gets new contents — for example a shortcut without an icon is replaced by a shortcut with one — the popup shows the current icon on its next opening instead of the old one, and an icon that could not be read is tried again instead of staying blank; changing the file filters in Settings also refreshes the cached icons.
- Popups open smoothly: after double-clicking a desktop folder, mouse movement no longer lags or stutters while the popup window is being prepared — the popup appears promptly and the cursor stays responsive throughout.
- New application icon (executable, system tray and About dialog) with folder artwork.
- Right-clicking a popup item (or pressing the Menu key / Shift+F10) shows the standard Explorer context menu for that item without shell-extension items, plus a "Full menu" item that opens the complete menu with extensions; the "Use simple menu" option in Settings can be turned off to show the full menu directly. Both menus support Cut and Copy, placing the item on the clipboard, and the Send to submenu, which is also present in the standard menu. The popup stays open underneath the menu and closes after a menu command is used; if a shell extension hangs while building the full menu, a basic menu is shown instead of the popup freezing.
- Clicking a popup item with Alt held opens that item's system Properties instead of opening the item or navigating into the folder.
- Windows installers for x86 and x64: per-architecture setup programs instead of zip archives. Installing needs no administrator rights: it adds a Start menu shortcut for the current user, enables autostart at sign-in, starts the program, and the program can be removed from the Windows Apps settings afterwards.
- Settings are grouped into General, Display and Exceptions tabs. The Display tab shows a live example popup that follows the icon size, layout, background transparency/blur, label visibility and animation duration settings as they change, including replaying the scatter animation when the animation duration slider is moved.
- A "Start with Windows" option in Settings enables or disables launching the program at sign-in, operating on the same autostart entry the installer creates.
- Optional showing of system and hidden files/folders inside popups (both off by default, as in Explorer).
- An Exceptions tab for excluding files and folders from popups by name pattern: DOS-style wildcards are supported, so `*.ico` hides all icons files, `.*` hides all dotfiles, and a plain name hides exactly that file or folder. Patterns can be added, edited and removed.
- In single-click mode, an optional "Open in Explorer on double-click" checkbox: a single click shows the popup as before, and the second click of a double-click opens the folder in Explorer instead. How long the popup waits before appearing in this mode is configurable in Settings (by default half of the Windows mouse double-click time), so a double-click never flashes the popup before Explorer opens.
- Icon label appearance options on the Display tab: a soft drop shadow under labels and a font-smoothing choice for the label text itself (each following the corresponding Explorer/Windows setting, forced on, or forced off), a custom label color picked from a color palette (the theme color is used by default), and a spacing slider that shrinks or widens the distance between icons around the standard spacing — in the grid layout the extra distance is the same horizontally and vertically.
- The background transparency and blur sliders on the Display tab show their current values as fractions from 0 to 1 next to the sliders.
- Optional Windows 11 DWM acrylic popup background: the top of the Display tab gains a "Mode" selector — "Legacy (Windows 10)" keeps the captured snapshot blur, while "DWM (Windows 11)" lets Windows draw its live acrylic material behind the popup, so the background follows changes on the desktop while the popup stays open. In DWM mode the popup is square without the rounded corners and border, and the acrylic is shown from the first frame without a flash of the plain desktop and stays in place while the popup is open. The transparency and blur sliders apply to Legacy only and are greyed out in DWM mode; on Windows 10 the DWM option is not offered, the selector shows Legacy and is disabled, and Legacy is used.
