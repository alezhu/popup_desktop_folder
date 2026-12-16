#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <windows.h>

#include <cstring>
#include <iterator>
#include <string>
#include <vector>

constexpr const WCHAR* POPUP_DESKTOP_FOLDERS_REG_KEY = L"Software\\PopupDesktopFolders";

enum class IconSizeMode : DWORD
{
	Explorer = 0,
	Small = 1,
	Medium = 2,
	Large = 3
};

enum class LayoutMode : DWORD
{
	Standard = 0,
	Columns = 1
};

// Legacy animation speed levels, kept only to migrate the stored
// `AnimationSpeed` registry value (written by older versions) to the
// millisecond duration below. Not offered in the UI anymore: the
// animation duration is now a slider with many values.
enum class AnimationSpeed : DWORD
{
	Off = 0,
	Slow = 1,
	Normal = 2,
	Fast = 3
};

inline constexpr int kMinAnimationDurationMs = 0;
inline constexpr int kMaxAnimationDurationMs = 1500;
inline constexpr int kDefaultAnimationDurationMs = 450;

enum class BypassKey : DWORD
{
	None = 0,
	Control = 1,
	// Deprecated: Alt is no longer offered as a bypass key (Alt+click
	// on a desktop folder shows the item's Properties, like Explorer).
	// The value is kept so a stored Alt migrates cleanly to Control
	// instead of aliasing Shift.
	Alt = 2,
	Shift = 3
};

enum class ClickMode : DWORD
{
	Double = 0,
	Single = 1
};

// Drop shadow under icon labels in popups: follow Explorer's
// desktop setting, always on, or always off.
enum class LabelShadowMode : DWORD
{
	Explorer = 0,
	On = 1,
	Off = 2
};

// Font smoothing for icon labels (ClearType-style antialiased
// rendering vs explicitly non-antialiased): follow the Windows
// font-smoothing setting, always on, or always off. Independent
// of the drop shadow above — Explorer's desktop look is a soft
// offset shadow plus smoothed glyphs, not a hard outline.
enum class FontSmoothingMode : DWORD
{
	Explorer = 0,
	On = 1,
	Off = 2
};

// How the popup's frosted background is produced:
// Legacy captures and blurs the screen area behind the popup once
// when it opens (works on every Windows version, the backdrop
// sliders below apply); DwmAcrylic lets DWM draw its live acrylic
// material behind the popup (Windows 11 only — the transparency/
// blur sliders do not apply there). A stored DwmAcrylic on a
// system without the DWM backdrop falls back to Legacy rendering
// (see ShouldUseDwmBackdrop in PopupBackdrop.h); the stored value
// is kept so the choice survives moving to a supported OS.
enum class PopupBackgroundMode : DWORD
{
	Legacy = 0,
	DwmAcrylic = 1
};

inline constexpr int kMinTileSpacingPx = -24;
inline constexpr int kMaxTileSpacingPx = 48;

inline constexpr int kMinSinglePopupDelayMs = 0;
inline constexpr int kMaxSinglePopupDelayMs = 600;

// Default delay before a single-click popup is shown (only used
// with Single mode + "open in Explorer on double-click", where the
// delay lets a second click cancel the popup): half of the
// Windows mouse double-click time, clamped. Recomputed on every
// load until the user sets their own value.
inline int DefaultSinglePopupDelayMs()
{
	const int halfDoubleClick = static_cast<int>(GetDoubleClickTime()) / 2;
	if (halfDoubleClick < 100)
	{
		return 100;
	}
	if (halfDoubleClick > 400)
	{
		return 400;
	}
	return halfDoubleClick;
}

// Default UI language as an ISO 639-1 code (the locale file stem in
// the locales folder), derived from the Windows UI language.
inline std::wstring DefaultLanguageCode()
{
	WCHAR localeName[LOCALE_NAME_MAX_LENGTH] = {};
	WCHAR code[16] = {};
	const LANGID lang = GetUserDefaultUILanguage();
	const LCID lcid = MAKELCID(lang, SORT_DEFAULT);
	if (LCIDToLocaleName(lcid, localeName, ARRAYSIZE(localeName), 0) > 0 &&
		GetLocaleInfoEx(localeName, LOCALE_SISO639LANGNAME, code, ARRAYSIZE(code)) > 0)
	{
		std::wstring result(code);
		for (WCHAR& ch : result)
		{
			if (ch >= L'A' && ch <= L'Z')
			{
				ch = static_cast<WCHAR>(ch - L'A' + L'a');
			}
		}
		if (!result.empty())
		{
			return result;
		}
	}
	return L"en";
}

// Maps the legacy numeric `Language` registry value (0 = English,
// 1 = Russian) written by older versions to a locale file code.
inline std::wstring LegacyLanguageCode(DWORD value)
{
	switch (value)
	{
	case 0:
		return L"en";
	case 1:
		return L"ru";
	default:
		return std::wstring();
	}
}

struct Settings
{
	IconSizeMode iconSize = IconSizeMode::Explorer;
	LayoutMode layout = LayoutMode::Standard;
	// Popup open/close animation duration in milliseconds:
	// 0 = animation off. Migrated from the legacy AnimationSpeed
	// levels on load (Slow=900, Normal=450, Fast=180).
	int animationDurationMs = kDefaultAnimationDurationMs;
	BypassKey bypassKey = BypassKey::Control;
	ClickMode clickMode = ClickMode::Double;
	// Locale file code in the locales folder (the .ini file stem,
	// e.g. "en" or "ru"); the list of available languages is
	// discovered from the files themselves.
	std::wstring language = L"en";
	// Popup background transparency, percent: 0 = solid theme
	// color, 100 = fully transparent (only the frosted backdrop
	// behind shows). Stored value of the legacy
	// PopupBackgroundOpacity key already meant this share in
	// the popup drawing, so migration keeps the same number.
	int popupBackgroundTransparency = 60;
	// Backdrop blur radius for the frosted popup background, in
	// pixels at 96 DPI (scaled by the display DPI when used):
	// 0 = no blur (sharp capture), higher = stronger blur.
	// Legacy mode only: the DWM acrylic material has its own
	// fixed blur.
	int popupBackgroundBlurPx = 12;
	// Frosted background source (see PopupBackgroundMode).
	PopupBackgroundMode popupBackgroundMode = PopupBackgroundMode::Legacy;
	// Show the standard Explorer entry context menu WITHOUT
	// shell-extension items (SHCreateDefaultContextMenu with
	// only static `shell` association keys), plus a "Full menu"
	// item. When off, the full shell menu (with extensions) is
	// shown directly.
	bool simpleContextMenu = true;
	// Draw text labels next to / under the icons. When off, entries
	// are icon-only tiles and the name shows in a tooltip on hover.
	bool showLabels = true;
	// Skip entries whose shortcut/link target does not exist.
	bool hideBrokenShortcuts = false;
	// Cache icons for desktop folder contents on a background
	// thread at startup (and when toggled on in Settings).
	bool preloadIcons = true;
	// Start with Windows: mirrored to the HKCU Run value (same entry
	// the installer writes). Synced from the actual Run key at
	// startup, so a manually removed entry unchecks itself here.
	bool runAtStartup = false;
	// Show entries with the FILE_ATTRIBUTE_SYSTEM attribute (off by
	// default: system files/folders stay hidden, like in Explorer).
	bool showSystemFiles = false;
	// Show entries with the FILE_ATTRIBUTE_HIDDEN attribute (off by
	// default: hidden files/folders stay hidden, like in Explorer).
	bool showHiddenFiles = false;
	// Single-click mode only: a second click (a double-click on the
	// same desktop folder) opens the folder in Explorer instead of
	// showing the popup again. Disabled (and greyed out) otherwise.
	bool openInExplorerOnDoubleClick = false;
	// DOS-style name patterns (`*`/`?` wildcards, case-insensitive)
	// for files/folders excluded from popup listings. A pattern
	// without wildcards matches the exact name only.
	std::vector<std::wstring> exceptionPatterns;
	// Drop shadow under icon labels (see LabelShadowMode).
	LabelShadowMode labelShadow = LabelShadowMode::Explorer;
	// Font-smoothing halo around icon labels (FontSmoothingMode).
	FontSmoothingMode fontSmoothing = FontSmoothingMode::Explorer;
	// Custom icon-label color instead of the theme text color.
	bool customLabelColor = false;
	COLORREF labelColor = RGB(0, 0, 0);
	// Extra distance between popup tiles in pixels at 96 DPI,
	// negative shrinks below the standard spacing, positive grows
	// it (grid gaps are uniform horizontally and vertically).
	int tileSpacingPx = 0;
	// Delay before a single-click popup appears when "open in
	// Explorer on double-click" is on, in milliseconds: a second
	// click within the delay cancels the popup and opens Explorer
	// instead. 0 = show immediately (flash on double-click).
	int singlePopupDelayMs = DefaultSinglePopupDelayMs();
};

inline bool IsValidSinglePopupDelayMs(DWORD value)
{
	return value <= static_cast<DWORD>(kMaxSinglePopupDelayMs);
}

inline bool IsValidLabelShadowMode(DWORD value)
{
	return value <= static_cast<DWORD>(LabelShadowMode::Off);
}

inline bool IsValidTileSpacingPx(int value)
{
	return value >= kMinTileSpacingPx && value <= kMaxTileSpacingPx;
}

// Explorer's "Drop shadows for icon labels on the desktop" option
// (HKCU Explorer\Advanced\ListviewShadow, default on).
inline bool ExplorerLabelShadowEnabled()
{
	DWORD value = 1;
	DWORD size = sizeof(value);
	const LSTATUS status = RegGetValueW(HKEY_CURRENT_USER,
		L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Advanced",
		L"ListviewShadow", RRF_RT_REG_DWORD, nullptr, &value, &size);
	return status != ERROR_SUCCESS || value != 0;
}

inline bool ResolveLabelShadow(LabelShadowMode mode)
{
	switch (mode)
	{
	case LabelShadowMode::On:
		return true;
	case LabelShadowMode::Off:
		return false;
	case LabelShadowMode::Explorer:
	default:
		return ExplorerLabelShadowEnabled();
	}
}

// Label font weight to create: while the drop shadow is on
// (resolved shadow state — the explicit On mode, or Explorer
// mode with ListviewShadow on), the system icon-title weight
// is halved to compensate for the shadow impressions thickening
// every glyph; with the shadow off it is used 1:1.
inline int ResolveLabelFontWeight(int systemWeight, bool shadowOn)
{
	return shadowOn ? systemWeight / 2 : systemWeight;
}

// Applies the shadow weight compensation to a LOGFONT copy:
// the numeric halving above, plus — for the stock Segoe UI,
// whose GDI font mapper renders every weight <= 400 as the
// Regular face (100..400 are pixel-identical, probe-verified,
// so a plain 400->200 changes nothing on screen) — the
// explicit light face of the family once the halved weight
// drops to 200 or below. Other faces keep the numeric halving
// only. No-op while the shadow is off (weight 1:1).
inline void ApplyLabelShadowWeightCompensation(LOGFONTW& font, bool shadowOn)
{
	if (!shadowOn)
	{
		return;
	}
	font.lfWeight = ResolveLabelFontWeight(font.lfWeight, shadowOn);
	if (font.lfWeight <= 200 && ::wcscmp(font.lfFaceName, L"Segoe UI") == 0)
	{
		::wcscpy_s(font.lfFaceName, L"Segoe UI Light");
		font.lfWeight = FW_LIGHT;
	}
}

inline COLORREF ResolveLabelColor(const Settings& settings, COLORREF themeTextColor)
{
	return settings.customLabelColor ? settings.labelColor : themeTextColor;
}

// The desktop icon-title font Explorer itself uses, from
// HKCU\Control Panel\Desktop\WindowMetrics\IconFont (REG_BINARY
// LOGFONTW). SPI_GETICONTITLELOGFONT returns a zeroed struct on
// some systems (observed on Win11 here), so the registry value is
// the reliable source. Height is at 96 DPI; callers scale it.
inline bool LoadDesktopIconTitleFont(LOGFONTW& font)
{
	font = {};
	BYTE buffer[sizeof(LOGFONTW)] = {};
	DWORD size = sizeof(buffer);
	const LSTATUS status = RegGetValueW(HKEY_CURRENT_USER,
		L"Control Panel\\Desktop\\WindowMetrics", L"IconFont",
		RRF_RT_REG_BINARY, nullptr, buffer, &size);
	if (status != ERROR_SUCCESS || size < sizeof(LOGFONTW))
	{
		return false;
	}
	std::memcpy(&font, buffer, sizeof(font));
	return font.lfHeight != 0 && font.lfFaceName[0] != L'\0';
}

inline bool IsValidFontSmoothingMode(DWORD value)
{
	return value <= static_cast<DWORD>(FontSmoothingMode::Off);
}

// Windows-wide font smoothing ("Smooth edges of screen fonts" in
// Performance Options), as Explorer's desktop labels follow it.
inline bool ExplorerFontSmoothingEnabled()
{
	BOOL enabled = FALSE;
	return SystemParametersInfoW(SPI_GETFONTSMOOTHING, 0, &enabled, 0) != FALSE &&
		enabled != FALSE;
}

inline bool ResolveFontSmoothing(FontSmoothingMode mode)
{
	switch (mode)
	{
	case FontSmoothingMode::On:
		return true;
	case FontSmoothingMode::Off:
		return false;
	case FontSmoothingMode::Explorer:
	default:
		return ExplorerFontSmoothingEnabled();
	}
}

inline bool IsValidIconSizeMode(DWORD value)
{
	return value <= static_cast<DWORD>(IconSizeMode::Large);
}

inline bool IsValidLayoutMode(DWORD value)
{
	return value <= static_cast<DWORD>(LayoutMode::Columns);
}

inline bool IsValidToggleSetting(DWORD value)
{
	return value <= 1;
}

inline bool IsValidAnimationSpeed(DWORD value)
{
	return value <= static_cast<DWORD>(AnimationSpeed::Fast);
}

inline bool IsValidAnimationDurationMs(DWORD value)
{
	return value <= static_cast<DWORD>(kMaxAnimationDurationMs);
}

inline bool IsValidBypassKey(DWORD value)
{
	// Alt (2) is intentionally not valid anymore; a stored Alt
	// migrates to the default (Control) on load.
	return value == static_cast<DWORD>(BypassKey::None) ||
		value == static_cast<DWORD>(BypassKey::Control) ||
		value == static_cast<DWORD>(BypassKey::Shift);
}

inline bool IsValidClickMode(DWORD value)
{
	return value <= static_cast<DWORD>(ClickMode::Single);
}

inline bool IsValidPopupBackgroundTransparency(DWORD value)
{
	return value <= 100;
}

inline bool IsValidPopupBackgroundBlur(DWORD value)
{
	return value <= 50;
}

inline bool IsValidPopupBackgroundMode(DWORD value)
{
	return value <= static_cast<DWORD>(PopupBackgroundMode::DwmAcrylic);
}

// Maps a legacy AnimationSpeed level to a duration in milliseconds
// (settings migration only; the UI now edits the duration directly).
inline int AnimationDurationMs(AnimationSpeed speed)
{
	switch (speed)
	{
	case AnimationSpeed::Off:
		return 0;
	case AnimationSpeed::Slow:
		return 900;
	case AnimationSpeed::Fast:
		return 180;
	case AnimationSpeed::Normal:
	default:
		return 450;
	}
}

// Fixed desktop-style icon edge in pixels. Explorer mode has no fixed
// size: it follows the icon size currently used on the desktop.
inline int FixedIconSizePx(IconSizeMode mode)
{
	switch (mode)
	{
	case IconSizeMode::Small:
		return 32;
	case IconSizeMode::Large:
		return 96;
	case IconSizeMode::Medium:
		return 48;
	case IconSizeMode::Explorer:
	default:
		return 0;
	}
}

inline int ResolveIconSizePx(IconSizeMode mode, int explorerIconSizePx)
{
	const int fixedSize = FixedIconSizePx(mode);
	int size = fixedSize > 0 ? fixedSize : explorerIconSizePx;
	if (size < 16)
	{
		size = 48;
	}
	if (size > 128)
	{
		size = 128;
	}
	return size;
}

inline UINT BypassVirtualKey(BypassKey key)
{
	switch (key)
	{
	case BypassKey::Control:
		return VK_CONTROL;
	case BypassKey::Alt:
		return VK_MENU;
	case BypassKey::Shift:
		return VK_SHIFT;
	case BypassKey::None:
	default:
		return 0;
	}
}

inline bool LoadSettings(Settings& settings)
{
	settings = Settings{};
	settings.language = DefaultLanguageCode();

	HKEY hKey = nullptr;
	if (RegOpenKeyExW(HKEY_CURRENT_USER, POPUP_DESKTOP_FOLDERS_REG_KEY, 0, KEY_READ, &hKey) != ERROR_SUCCESS)
	{
		return false;
	}

	const auto readDword = [&hKey](const WCHAR* name, DWORD& value)
	{
		DWORD type = 0;
		DWORD size = sizeof(value);
		if (RegQueryValueExW(hKey, name, nullptr, &type, reinterpret_cast<LPBYTE>(&value), &size) != ERROR_SUCCESS ||
			type != REG_DWORD || size != sizeof(value))
		{
			return false;
		}
		return true;
	};

	const auto readString = [&hKey](const WCHAR* name, std::wstring& value)
	{
		DWORD type = 0;
		DWORD size = 0;
		if (RegQueryValueExW(hKey, name, nullptr, &type, nullptr, &size) != ERROR_SUCCESS ||
			type != REG_SZ || size < sizeof(WCHAR))
		{
			return false;
		}
		std::vector<WCHAR> buffer(size / sizeof(WCHAR) + 1, L'\0');
		if (RegQueryValueExW(hKey, name, nullptr, &type,
			reinterpret_cast<LPBYTE>(buffer.data()), &size) != ERROR_SUCCESS || type != REG_SZ)
		{
			return false;
		}
		std::wstring text(buffer.data(), size / sizeof(WCHAR));
		while (!text.empty() && text.back() == L'\0')
		{
			text.pop_back();
		}
		if (text.empty())
		{
			return false;
		}
		value = text;
		return true;
	};

	DWORD value = 0;
	if (readDword(L"IconSizeMode", value) && IsValidIconSizeMode(value))
	{
		settings.iconSize = static_cast<IconSizeMode>(value);
	}
	if (readDword(L"LayoutMode", value) && IsValidLayoutMode(value))
	{
		settings.layout = static_cast<LayoutMode>(value);
	}
	if (readDword(L"AnimationDurationMs", value) && IsValidAnimationDurationMs(value))
	{
		settings.animationDurationMs = static_cast<int>(value);
	}
	else if (readDword(L"AnimationSpeed", value) && IsValidAnimationSpeed(value))
	{
		// Legacy level from an older version: migrate to milliseconds.
		settings.animationDurationMs =
			AnimationDurationMs(static_cast<AnimationSpeed>(value));
	}
	{
		DWORD bypassValue = 0;
		if (readDword(L"BypassKey", bypassValue) && IsValidBypassKey(bypassValue))
		{
			settings.bypassKey = static_cast<BypassKey>(bypassValue);
		}
		else if (bypassValue == static_cast<DWORD>(BypassKey::Alt))
		{
			// Stored Alt from an older version: no longer offered, fall
			// back to the default bypass key.
			settings.bypassKey = BypassKey::Control;
		}
	}
	if (readDword(L"ClickMode", value) && IsValidClickMode(value))
	{
		settings.clickMode = static_cast<ClickMode>(value);
	}
	{
		std::wstring language;
		if (readString(L"Language", language))
		{
			settings.language = language;
		}
		else if (readDword(L"Language", value))
		{
			// Legacy numeric value from older versions (0 = English, 1 = Russian).
			const std::wstring legacy = LegacyLanguageCode(value);
			if (!legacy.empty())
			{
				settings.language = legacy;
			}
		}
	}
	if (readDword(L"PopupBackgroundTransparency", value) && IsValidPopupBackgroundTransparency(value))
	{
		settings.popupBackgroundTransparency = static_cast<int>(value);
	}
	else if (readDword(L"PopupBackgroundOpacity", value) && IsValidPopupBackgroundTransparency(value))
	{
		// Legacy key: its number already was the transparency
		// share in the popup drawing, so it migrates as-is.
		settings.popupBackgroundTransparency = static_cast<int>(value);
	}
	if (readDword(L"PopupBackgroundBlur", value) && IsValidPopupBackgroundBlur(value))
	{
		settings.popupBackgroundBlurPx = static_cast<int>(value);
	}
	if (readDword(L"PopupBackgroundMode", value) && IsValidPopupBackgroundMode(value))
	{
		settings.popupBackgroundMode = static_cast<PopupBackgroundMode>(value);
	}
	if (readDword(L"SimpleContextMenu", value) && IsValidToggleSetting(value))
	{
		settings.simpleContextMenu = value != 0;
	}
	if (readDword(L"ShowLabels", value) && IsValidToggleSetting(value))
	{
		settings.showLabels = value != 0;
	}
	if (readDword(L"HideBrokenShortcuts", value) && IsValidToggleSetting(value))
	{
		settings.hideBrokenShortcuts = value != 0;
	}
	if (readDword(L"PreloadIcons", value) && IsValidToggleSetting(value))
	{
		settings.preloadIcons = value != 0;
	}
	if (readDword(L"RunAtStartup", value) && IsValidToggleSetting(value))
	{
		settings.runAtStartup = value != 0;
	}
	if (readDword(L"ShowSystemFiles", value) && IsValidToggleSetting(value))
	{
		settings.showSystemFiles = value != 0;
	}
	if (readDword(L"ShowHiddenFiles", value) && IsValidToggleSetting(value))
	{
		settings.showHiddenFiles = value != 0;
	}
	if (readDword(L"OpenInExplorerOnDoubleClick", value) && IsValidToggleSetting(value))
	{
		settings.openInExplorerOnDoubleClick = value != 0;
	}
	if (readDword(L"LabelShadowMode", value) && IsValidLabelShadowMode(value))
	{
		settings.labelShadow = static_cast<LabelShadowMode>(value);
	}
	if (readDword(L"FontSmoothingMode", value) && IsValidFontSmoothingMode(value))
	{
		settings.fontSmoothing = static_cast<FontSmoothingMode>(value);
	}
	if (readDword(L"CustomLabelColor", value) && IsValidToggleSetting(value))
	{
		settings.customLabelColor = value != 0;
	}
	if (readDword(L"LabelColor", value))
	{
		settings.labelColor = static_cast<COLORREF>(value);
	}
	if (readDword(L"TileSpacingPx", value))
	{
		const int spacing = static_cast<int>(static_cast<INT32>(value));
		if (IsValidTileSpacingPx(spacing))
		{
			settings.tileSpacingPx = spacing;
		}
	}
	if (readDword(L"SinglePopupDelayMs", value) && IsValidSinglePopupDelayMs(value))
	{
		settings.singlePopupDelayMs = static_cast<int>(value);
	}

	// Exception patterns are stored as REG_MULTI_SZ (a sequence of
	// NUL-terminated strings ending with an empty string).
	{
		DWORD type = 0;
		DWORD size = 0;
		if (RegQueryValueExW(hKey, L"ExceptionPatterns", nullptr, &type, nullptr, &size) == ERROR_SUCCESS &&
			type == REG_MULTI_SZ && size >= sizeof(WCHAR))
		{
			std::vector<BYTE> buffer(size);
			if (RegQueryValueExW(hKey, L"ExceptionPatterns", nullptr, &type,
				buffer.data(), &size) == ERROR_SUCCESS && type == REG_MULTI_SZ)
			{
				const WCHAR* text = reinterpret_cast<const WCHAR*>(buffer.data());
				const size_t charCount = size / sizeof(WCHAR);
				size_t pos = 0;
				while (pos < charCount && text[pos] != L'\0')
				{
					size_t end = pos;
					while (end < charCount && text[end] != L'\0')
					{
						++end;
					}
					if (end > pos)
					{
						settings.exceptionPatterns.emplace_back(text + pos, end - pos);
					}
					pos = end + 1;
				}
			}
		}
	}

	RegCloseKey(hKey);
	return true;
}

inline bool SaveSettings(HKEY hRootKey, const WCHAR* subKey, const Settings& settings)
{
	HKEY hKey = nullptr;
	if (RegCreateKeyExW(hRootKey, subKey, 0, nullptr, 0, KEY_WRITE, nullptr, &hKey, nullptr) != ERROR_SUCCESS)
	{
		return false;
	}

	const auto writeDword = [&hKey](const WCHAR* name, DWORD value)
	{
		RegSetValueExW(hKey, name, 0, REG_DWORD, reinterpret_cast<const BYTE*>(&value), sizeof(value));
	};

	const auto writeString = [&hKey](const WCHAR* name, const std::wstring& value)
	{
		const std::wstring text = value.empty() ? std::wstring(L"en") : value;
		RegSetValueExW(hKey, name, 0, REG_SZ, reinterpret_cast<const BYTE*>(text.c_str()),
			static_cast<DWORD>((text.size() + 1) * sizeof(WCHAR)));
	};

	writeDword(L"IconSizeMode", static_cast<DWORD>(settings.iconSize));
	writeDword(L"LayoutMode", static_cast<DWORD>(settings.layout));
	writeDword(L"AnimationDurationMs", static_cast<DWORD>(settings.animationDurationMs));
	// The legacy AnimationSpeed value is superseded by the duration.
	RegDeleteValueW(hKey, L"AnimationSpeed");
	writeDword(L"BypassKey", static_cast<DWORD>(settings.bypassKey));
	writeDword(L"ClickMode", static_cast<DWORD>(settings.clickMode));
	writeString(L"Language", settings.language);
	writeDword(L"PopupBackgroundTransparency", static_cast<DWORD>(settings.popupBackgroundTransparency));
	// The legacy opacity-named value is superseded by the
	// transparency one (same number, same popup look).
	RegDeleteValueW(hKey, L"PopupBackgroundOpacity");
	writeDword(L"PopupBackgroundBlur", static_cast<DWORD>(settings.popupBackgroundBlurPx));
	writeDword(L"PopupBackgroundMode", static_cast<DWORD>(settings.popupBackgroundMode));
	writeDword(L"SimpleContextMenu", settings.simpleContextMenu ? 1u : 0u);
	writeDword(L"ShowLabels", settings.showLabels ? 1u : 0u);
	writeDword(L"HideBrokenShortcuts", settings.hideBrokenShortcuts ? 1u : 0u);
	writeDword(L"PreloadIcons", settings.preloadIcons ? 1u : 0u);
	writeDword(L"RunAtStartup", settings.runAtStartup ? 1u : 0u);
	writeDword(L"ShowSystemFiles", settings.showSystemFiles ? 1u : 0u);
	writeDword(L"ShowHiddenFiles", settings.showHiddenFiles ? 1u : 0u);
	writeDword(L"OpenInExplorerOnDoubleClick", settings.openInExplorerOnDoubleClick ? 1u : 0u);
	writeDword(L"LabelShadowMode", static_cast<DWORD>(settings.labelShadow));
	writeDword(L"FontSmoothingMode", static_cast<DWORD>(settings.fontSmoothing));
	writeDword(L"CustomLabelColor", settings.customLabelColor ? 1u : 0u);
	writeDword(L"LabelColor", static_cast<DWORD>(settings.labelColor));
	writeDword(L"TileSpacingPx", static_cast<DWORD>(settings.tileSpacingPx));
	writeDword(L"SinglePopupDelayMs", static_cast<DWORD>(settings.singlePopupDelayMs));

	if (settings.exceptionPatterns.empty())
	{
		RegDeleteValueW(hKey, L"ExceptionPatterns");
	}
	else
	{
		// REG_MULTI_SZ: each pattern NUL-terminated, plus a final
		// empty string (an extra NUL) as the terminator.
		std::vector<WCHAR> multiSz;
		for (const std::wstring& pattern : settings.exceptionPatterns)
		{
			multiSz.insert(multiSz.end(), pattern.begin(), pattern.end());
			multiSz.push_back(L'\0');
		}
		multiSz.push_back(L'\0');
		RegSetValueExW(hKey, L"ExceptionPatterns", 0, REG_MULTI_SZ,
			reinterpret_cast<const BYTE*>(multiSz.data()),
			static_cast<DWORD>(multiSz.size() * sizeof(WCHAR)));
	}

	RegCloseKey(hKey);
	return true;
}

inline bool SaveSettings(const Settings& settings)
{
	return SaveSettings(HKEY_CURRENT_USER, POPUP_DESKTOP_FOLDERS_REG_KEY, settings);
}

// --- "Start with Windows" (HKCU Run entry) ---
//
// The value name matches the one the NSIS installer writes
// ("Popup Desktop Folders"), so the in-app toggle and the installer
// operate on the same entry. The command is the quoted path of the
// running executable, so toggling from a portable copy repoints the
// entry at that copy.

inline constexpr const WCHAR* RUN_REG_KEY = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
inline constexpr const WCHAR* RUN_VALUE_NAME = L"Popup Desktop Folders";

inline std::wstring CurrentExePath()
{
	WCHAR buffer[1024] = {};
	const DWORD length = GetModuleFileNameW(nullptr, buffer, static_cast<DWORD>(std::size(buffer)));
	if (length == 0)
	{
		return std::wstring();
	}
	return std::wstring(buffer, length);
}

inline std::wstring QuotedPath(const std::wstring& path)
{
	return L"\"" + path + L"\"";
}

inline bool WriteRunAtStartupValue(HKEY rootKey, const WCHAR* subKey, const WCHAR* valueName,
	const std::wstring& commandLine, bool enable)
{
	if (enable)
	{
		HKEY hKey = nullptr;
		if (RegCreateKeyExW(rootKey, subKey, 0, nullptr, 0, KEY_WRITE, nullptr, &hKey, nullptr) != ERROR_SUCCESS)
		{
			return false;
		}
		const LSTATUS status = RegSetValueExW(hKey, valueName, 0, REG_SZ,
			reinterpret_cast<const BYTE*>(commandLine.c_str()),
			static_cast<DWORD>((commandLine.size() + 1) * sizeof(WCHAR)));
		RegCloseKey(hKey);
		return status == ERROR_SUCCESS;
	}
	HKEY hKey = nullptr;
	if (RegOpenKeyExW(rootKey, subKey, 0, KEY_SET_VALUE, &hKey) != ERROR_SUCCESS)
	{
		return true; // Nothing to remove.
	}
	const LSTATUS status = RegDeleteValueW(hKey, valueName);
	RegCloseKey(hKey);
	return status == ERROR_SUCCESS || status == ERROR_FILE_NOT_FOUND;
}

inline bool QueryRunAtStartupValue(HKEY rootKey, const WCHAR* subKey, const WCHAR* valueName,
	const std::wstring& exePath)
{
	HKEY hKey = nullptr;
	if (RegOpenKeyExW(rootKey, subKey, 0, KEY_QUERY_VALUE, &hKey) != ERROR_SUCCESS)
	{
		return false;
	}
	WCHAR buffer[1024] = {};
	DWORD size = static_cast<DWORD>(sizeof(buffer));
	DWORD type = 0;
	const LSTATUS status = RegQueryValueExW(hKey, valueName, nullptr, &type,
		reinterpret_cast<LPBYTE>(buffer), &size);
	RegCloseKey(hKey);
	if (status != ERROR_SUCCESS || type != REG_SZ || size == 0)
	{
		return false;
	}
	std::wstring stored(buffer, size / sizeof(WCHAR));
	while (!stored.empty() && (stored.back() == L'\0' || stored.back() == L' ' || stored.back() == L'"'))
	{
		stored.pop_back();
	}
	while (!stored.empty() && (stored.front() == L' ' || stored.front() == L'"'))
	{
		stored.erase(stored.begin());
	}
	return _wcsicmp(stored.c_str(), exePath.c_str()) == 0;
}

inline bool IsRunAtStartupEnabled()
{
	return QueryRunAtStartupValue(HKEY_CURRENT_USER, RUN_REG_KEY, RUN_VALUE_NAME, CurrentExePath());
}

inline bool SetRunAtStartup(bool enable)
{
	return WriteRunAtStartupValue(HKEY_CURRENT_USER, RUN_REG_KEY, RUN_VALUE_NAME,
		QuotedPath(CurrentExePath()), enable);
}

// Reconciles the setting with the real Run entry (which the installer
// creates and Task Manager can remove behind our back).
inline void SyncRunAtStartupSetting(Settings& settings)
{
	settings.runAtStartup = IsRunAtStartupEnabled();
}
