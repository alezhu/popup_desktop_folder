#pragma once

#include "TestHarness.h"

#include <windows.h>

#include "../src/AppSettings.h"

inline void runAppSettingsTests()
{
	std::printf("AppSettings tests\n");

	// Enum validators accept the whole declared ranges and reject
	// values outside them.
	CHECK(IsValidIconSizeMode(0));
	CHECK(IsValidIconSizeMode(static_cast<DWORD>(IconSizeMode::Large)));
	CHECK_FALSE(IsValidIconSizeMode(static_cast<DWORD>(IconSizeMode::Large) + 1));
	CHECK(IsValidLayoutMode(static_cast<DWORD>(LayoutMode::Columns)));
	CHECK_FALSE(IsValidLayoutMode(static_cast<DWORD>(LayoutMode::Columns) + 1));
	CHECK(IsValidToggleSetting(0));
	CHECK(IsValidToggleSetting(1));
	CHECK_FALSE(IsValidToggleSetting(2));
	CHECK(IsValidAnimationSpeed(static_cast<DWORD>(AnimationSpeed::Fast)));
	CHECK_FALSE(IsValidAnimationSpeed(static_cast<DWORD>(AnimationSpeed::Fast) + 1));
	CHECK(IsValidBypassKey(static_cast<DWORD>(BypassKey::None)));
	CHECK(IsValidClickMode(static_cast<DWORD>(ClickMode::Single)));
	CHECK_FALSE(IsValidClickMode(static_cast<DWORD>(ClickMode::Single) + 1));
	CHECK(IsValidLanguageMode(static_cast<DWORD>(LanguageMode::Russian)));
	CHECK_FALSE(IsValidLanguageMode(static_cast<DWORD>(LanguageMode::Russian) + 1));
	CHECK(IsValidPopupBackgroundOpacity(0));
	CHECK(IsValidPopupBackgroundOpacity(100));
	CHECK_FALSE(IsValidPopupBackgroundOpacity(101));
	CHECK(IsValidPopupBackgroundBlur(0));
	CHECK(IsValidPopupBackgroundBlur(50));
	CHECK_FALSE(IsValidPopupBackgroundBlur(51));

	// Bypass key mapping.
	CHECK_EQUAL(BypassVirtualKey(BypassKey::Control), static_cast<UINT>(VK_CONTROL));
	CHECK_EQUAL(BypassVirtualKey(BypassKey::Alt), static_cast<UINT>(VK_MENU));
	CHECK_EQUAL(BypassVirtualKey(BypassKey::Shift), static_cast<UINT>(VK_SHIFT));
	CHECK_EQUAL(BypassVirtualKey(BypassKey::None), 0u);

	// Default settings load without errors and stay in range.
	Settings loaded;
	LoadSettings(loaded);
	CHECK(IsValidIconSizeMode(static_cast<DWORD>(loaded.iconSize)));
	CHECK(IsValidLayoutMode(static_cast<DWORD>(loaded.layout)));
	CHECK(IsValidAnimationSpeed(static_cast<DWORD>(loaded.animation)));
	CHECK(IsValidBypassKey(static_cast<DWORD>(loaded.bypassKey)));
	CHECK(IsValidClickMode(static_cast<DWORD>(loaded.clickMode)));
	CHECK(IsValidLanguageMode(static_cast<DWORD>(loaded.language)));
	CHECK(loaded.popupBackgroundOpacity >= 0 && loaded.popupBackgroundOpacity <= 100);

	// Defaults before any registry values are applied.
	const Settings defaults;
	CHECK_EQUAL(defaults.popupBackgroundBlurPx, 12);
	CHECK(defaults.simpleContextMenu);
	CHECK(defaults.showLabels);
	CHECK_FALSE(defaults.hideBrokenShortcuts);
	CHECK(defaults.preloadIcons);
	CHECK_EQUAL(static_cast<DWORD>(defaults.layout), static_cast<DWORD>(LayoutMode::Standard));

	// Round-trip through a scratch registry key.
	const WCHAR* scratchKey = L"Software\\PopupDesktopFoldersTests";
	Settings toSave;
	toSave.iconSize = IconSizeMode::Large;
	toSave.layout = LayoutMode::Columns;
	toSave.animation = AnimationSpeed::Slow;
	toSave.bypassKey = BypassKey::Alt;
	toSave.clickMode = ClickMode::Single;
	toSave.language = LanguageMode::Russian;
	toSave.popupBackgroundOpacity = 35;
	toSave.popupBackgroundBlurPx = 20;
	toSave.simpleContextMenu = false;
	toSave.showLabels = false;
	toSave.hideBrokenShortcuts = true;
	toSave.preloadIcons = false;
	CHECK(SaveSettings(HKEY_CURRENT_USER, scratchKey, toSave));

	HKEY hKey = nullptr;
	CHECK(RegOpenKeyExW(HKEY_CURRENT_USER, scratchKey, 0, KEY_READ, &hKey) == ERROR_SUCCESS);
	if (hKey != nullptr)
	{
		const auto readValue = [&hKey](const WCHAR* name) -> DWORD
		{
			DWORD value = 999;
			DWORD size = sizeof(value);
			DWORD type = 0;
			if (RegQueryValueExW(hKey, name, nullptr, &type,
				reinterpret_cast<LPBYTE>(&value), &size) != ERROR_SUCCESS)
			{
				return 999;
			}
			return value;
		};
		CHECK_EQUAL(readValue(L"IconSizeMode"), static_cast<DWORD>(IconSizeMode::Large));
		CHECK_EQUAL(readValue(L"LayoutMode"), static_cast<DWORD>(LayoutMode::Columns));
		CHECK_EQUAL(readValue(L"AnimationSpeed"), static_cast<DWORD>(AnimationSpeed::Slow));
		CHECK_EQUAL(readValue(L"BypassKey"), static_cast<DWORD>(BypassKey::Alt));
		CHECK_EQUAL(readValue(L"ClickMode"), static_cast<DWORD>(ClickMode::Single));
		CHECK_EQUAL(readValue(L"Language"), static_cast<DWORD>(LanguageMode::Russian));
		CHECK_EQUAL(readValue(L"PopupBackgroundOpacity"), 35u);
		CHECK_EQUAL(readValue(L"PopupBackgroundBlur"), 20u);
		CHECK_EQUAL(readValue(L"SimpleContextMenu"), 0u);
		CHECK_EQUAL(readValue(L"ShowLabels"), 0u);
		CHECK_EQUAL(readValue(L"HideBrokenShortcuts"), 1u);
		CHECK_EQUAL(readValue(L"PreloadIcons"), 0u);
		RegCloseKey(hKey);
	}
	RegDeleteTreeW(HKEY_CURRENT_USER, scratchKey);
}
