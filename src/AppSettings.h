#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <windows.h>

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

enum class AnimationSpeed : DWORD
{
	Off = 0,
	Slow = 1,
	Normal = 2,
	Fast = 3
};

enum class BypassKey : DWORD
{
	None = 0,
	Control = 1,
	Alt = 2,
	Shift = 3
};

enum class ClickMode : DWORD
{
	Double = 0,
	Single = 1
};

enum class LanguageMode : DWORD
{
	English = 0,
	Russian = 1
};

inline LanguageMode DefaultLanguageMode()
{
	const LANGID lang = GetUserDefaultUILanguage();
	return PRIMARYLANGID(lang) == LANG_RUSSIAN ? LanguageMode::Russian : LanguageMode::English;
}

struct Settings
{
	IconSizeMode iconSize = IconSizeMode::Explorer;
	LayoutMode layout = LayoutMode::Standard;
	AnimationSpeed animation = AnimationSpeed::Normal;
	BypassKey bypassKey = BypassKey::Control;
	ClickMode clickMode = ClickMode::Double;
	LanguageMode language = LanguageMode::English;
	// Backdrop blend strength for the popup background, percent:
	// 0 = solid theme color, 100 = fully visible frosted backdrop.
	int popupBackgroundOpacity = 60;
	// Backdrop blur radius for the frosted popup background, in
	// pixels at 96 DPI (scaled by the display DPI when used):
	// 0 = no blur (sharp capture), higher = stronger blur.
	int popupBackgroundBlurPx = 12;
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
};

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

inline bool IsValidBypassKey(DWORD value)
{
	return value <= static_cast<DWORD>(BypassKey::Shift);
}

inline bool IsValidClickMode(DWORD value)
{
	return value <= static_cast<DWORD>(ClickMode::Single);
}

inline bool IsValidLanguageMode(DWORD value)
{
	return value <= static_cast<DWORD>(LanguageMode::Russian);
}

inline bool IsValidPopupBackgroundOpacity(DWORD value)
{
	return value <= 100;
}

inline bool IsValidPopupBackgroundBlur(DWORD value)
{
	return value <= 50;
}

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
	settings.language = DefaultLanguageMode();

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

	DWORD value = 0;
	if (readDword(L"IconSizeMode", value) && IsValidIconSizeMode(value))
	{
		settings.iconSize = static_cast<IconSizeMode>(value);
	}
	if (readDword(L"LayoutMode", value) && IsValidLayoutMode(value))
	{
		settings.layout = static_cast<LayoutMode>(value);
	}
	if (readDword(L"AnimationSpeed", value) && IsValidAnimationSpeed(value))
	{
		settings.animation = static_cast<AnimationSpeed>(value);
	}
	if (readDword(L"BypassKey", value) && IsValidBypassKey(value))
	{
		settings.bypassKey = static_cast<BypassKey>(value);
	}
	if (readDword(L"ClickMode", value) && IsValidClickMode(value))
	{
		settings.clickMode = static_cast<ClickMode>(value);
	}
	if (readDword(L"Language", value) && IsValidLanguageMode(value))
	{
		settings.language = static_cast<LanguageMode>(value);
	}
	if (readDword(L"PopupBackgroundOpacity", value) && IsValidPopupBackgroundOpacity(value))
	{
		settings.popupBackgroundOpacity = static_cast<int>(value);
	}
	if (readDword(L"PopupBackgroundBlur", value) && IsValidPopupBackgroundBlur(value))
	{
		settings.popupBackgroundBlurPx = static_cast<int>(value);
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

	writeDword(L"IconSizeMode", static_cast<DWORD>(settings.iconSize));
	writeDword(L"LayoutMode", static_cast<DWORD>(settings.layout));
	writeDword(L"AnimationSpeed", static_cast<DWORD>(settings.animation));
	writeDword(L"BypassKey", static_cast<DWORD>(settings.bypassKey));
	writeDword(L"ClickMode", static_cast<DWORD>(settings.clickMode));
	writeDword(L"Language", static_cast<DWORD>(settings.language));
	writeDword(L"PopupBackgroundOpacity", static_cast<DWORD>(settings.popupBackgroundOpacity));
	writeDword(L"PopupBackgroundBlur", static_cast<DWORD>(settings.popupBackgroundBlurPx));
	writeDword(L"SimpleContextMenu", settings.simpleContextMenu ? 1u : 0u);
	writeDword(L"ShowLabels", settings.showLabels ? 1u : 0u);
	writeDword(L"HideBrokenShortcuts", settings.hideBrokenShortcuts ? 1u : 0u);
	writeDword(L"PreloadIcons", settings.preloadIcons ? 1u : 0u);

	RegCloseKey(hKey);
	return true;
}

inline bool SaveSettings(const Settings& settings)
{
	return SaveSettings(HKEY_CURRENT_USER, POPUP_DESKTOP_FOLDERS_REG_KEY, settings);
}
