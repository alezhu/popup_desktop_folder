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
	CHECK(IsValidAnimationDurationMs(0));
	CHECK(IsValidAnimationDurationMs(static_cast<DWORD>(kDefaultAnimationDurationMs)));
	CHECK(IsValidAnimationDurationMs(static_cast<DWORD>(kMaxAnimationDurationMs)));
	CHECK_FALSE(IsValidAnimationDurationMs(static_cast<DWORD>(kMaxAnimationDurationMs) + 1));
	CHECK(IsValidBypassKey(static_cast<DWORD>(BypassKey::None)));
	CHECK(IsValidBypassKey(static_cast<DWORD>(BypassKey::Control)));
	CHECK(IsValidBypassKey(static_cast<DWORD>(BypassKey::Shift)));
	// Alt is no longer a valid bypass key (deprecated value 2).
	CHECK_FALSE(IsValidBypassKey(static_cast<DWORD>(BypassKey::Alt)));
	CHECK_FALSE(IsValidBypassKey(4));
	CHECK(IsValidClickMode(static_cast<DWORD>(ClickMode::Single)));
	CHECK_FALSE(IsValidClickMode(static_cast<DWORD>(ClickMode::Single) + 1));
	CHECK(IsValidLabelShadowMode(static_cast<DWORD>(LabelShadowMode::Explorer)));
	CHECK(IsValidLabelShadowMode(static_cast<DWORD>(LabelShadowMode::Off)));
	CHECK_FALSE(IsValidLabelShadowMode(static_cast<DWORD>(LabelShadowMode::Off) + 1));
	CHECK(IsValidFontSmoothingMode(static_cast<DWORD>(FontSmoothingMode::Explorer)));
	CHECK(IsValidFontSmoothingMode(static_cast<DWORD>(FontSmoothingMode::Off)));
	CHECK_FALSE(IsValidFontSmoothingMode(static_cast<DWORD>(FontSmoothingMode::Off) + 1));
	CHECK(IsValidTileSpacingPx(kMinTileSpacingPx));
	CHECK(IsValidTileSpacingPx(0));
	CHECK(IsValidTileSpacingPx(kMaxTileSpacingPx));
	CHECK_FALSE(IsValidTileSpacingPx(kMinTileSpacingPx - 1));
	CHECK_FALSE(IsValidTileSpacingPx(kMaxTileSpacingPx + 1));
	CHECK(IsValidSinglePopupDelayMs(0));
	CHECK(IsValidSinglePopupDelayMs(static_cast<DWORD>(kMaxSinglePopupDelayMs)));
	CHECK_FALSE(IsValidSinglePopupDelayMs(static_cast<DWORD>(kMaxSinglePopupDelayMs) + 1));
	// Default delay derives from the Windows double-click time.
	CHECK(DefaultSinglePopupDelayMs() >= 100 && DefaultSinglePopupDelayMs() <= 400);
	CHECK(IsValidPopupBackgroundTransparency(0));
	CHECK(IsValidPopupBackgroundTransparency(100));
	CHECK_FALSE(IsValidPopupBackgroundTransparency(101));
	CHECK(IsValidPopupBackgroundBlur(0));
	CHECK(IsValidPopupBackgroundBlur(50));
	CHECK_FALSE(IsValidPopupBackgroundBlur(51));
	CHECK(IsValidPopupBackgroundMode(static_cast<DWORD>(PopupBackgroundMode::Legacy)));
	CHECK(IsValidPopupBackgroundMode(static_cast<DWORD>(PopupBackgroundMode::DwmAcrylic)));
	CHECK_FALSE(IsValidPopupBackgroundMode(static_cast<DWORD>(PopupBackgroundMode::DwmAcrylic) + 1));

	// Label font weight: halved while the drop shadow is on,
	// the system weight 1:1 while it is off.
	CHECK_EQUAL(ResolveLabelFontWeight(FW_NORMAL, true), FW_NORMAL / 2);
	CHECK_EQUAL(ResolveLabelFontWeight(FW_NORMAL, false), FW_NORMAL);
	CHECK_EQUAL(ResolveLabelFontWeight(FW_BOLD, true), FW_BOLD / 2);
	CHECK_EQUAL(ResolveLabelFontWeight(0, true), 0);
	// The LOGFONT compensation switches the stock Segoe UI to
	// its light face (numeric halving alone maps back to
	// Regular in GDI), leaves heavier weights and other faces
	// with the numeric halving, and is a no-op without shadow.
	{
		LOGFONTW segoe{};
		segoe.lfWeight = FW_NORMAL;
		wcscpy_s(segoe.lfFaceName, L"Segoe UI");
		ApplyLabelShadowWeightCompensation(segoe, true);
		CHECK(std::wstring(segoe.lfFaceName) == L"Segoe UI Light");
		CHECK_EQUAL(segoe.lfWeight, FW_LIGHT);
	}
	{
		LOGFONTW untouched{};
		untouched.lfWeight = FW_NORMAL;
		wcscpy_s(untouched.lfFaceName, L"Segoe UI");
		ApplyLabelShadowWeightCompensation(untouched, false);
		CHECK(std::wstring(untouched.lfFaceName) == L"Segoe UI");
		CHECK_EQUAL(untouched.lfWeight, FW_NORMAL);
	}
	{
		LOGFONTW other{};
		other.lfWeight = FW_BOLD;
		wcscpy_s(other.lfFaceName, L"Arial");
		ApplyLabelShadowWeightCompensation(other, true);
		CHECK(std::wstring(other.lfFaceName) == L"Arial");
		CHECK_EQUAL(other.lfWeight, FW_BOLD / 2);
	}
	{
		LOGFONTW heavy{};
		heavy.lfWeight = FW_BOLD;
		wcscpy_s(heavy.lfFaceName, L"Segoe UI");
		ApplyLabelShadowWeightCompensation(heavy, true);
		CHECK(std::wstring(heavy.lfFaceName) == L"Segoe UI");
		CHECK_EQUAL(heavy.lfWeight, FW_BOLD / 2);
	}

	// Bypass key mapping.
	CHECK_EQUAL(BypassVirtualKey(BypassKey::Control), static_cast<UINT>(VK_CONTROL));
	CHECK_EQUAL(BypassVirtualKey(BypassKey::Shift), static_cast<UINT>(VK_SHIFT));
	CHECK_EQUAL(BypassVirtualKey(BypassKey::None), 0u);

	// Legacy animation levels migrate to millisecond durations.
	CHECK_EQUAL(AnimationDurationMs(AnimationSpeed::Off), 0);
	CHECK_EQUAL(AnimationDurationMs(AnimationSpeed::Slow), 900);
	CHECK_EQUAL(AnimationDurationMs(AnimationSpeed::Normal), 450);
	CHECK_EQUAL(AnimationDurationMs(AnimationSpeed::Fast), 180);

	// Default settings load without errors and stay in range.
	Settings loaded;
	LoadSettings(loaded);
	CHECK(IsValidIconSizeMode(static_cast<DWORD>(loaded.iconSize)));
	CHECK(IsValidLayoutMode(static_cast<DWORD>(loaded.layout)));
	CHECK(IsValidAnimationDurationMs(static_cast<DWORD>(loaded.animationDurationMs)));
	CHECK(IsValidBypassKey(static_cast<DWORD>(loaded.bypassKey)));
	CHECK(IsValidClickMode(static_cast<DWORD>(loaded.clickMode)));
	CHECK_FALSE(loaded.language.empty());
	CHECK_FALSE(DefaultLanguageCode().empty());
	// Legacy numeric language values map to the locale file codes.
	CHECK_EQUAL(LegacyLanguageCode(0), std::wstring(L"en"));
	CHECK_EQUAL(LegacyLanguageCode(1), std::wstring(L"ru"));
	CHECK(LegacyLanguageCode(2).empty());
	CHECK(IsValidPopupBackgroundMode(static_cast<DWORD>(loaded.popupBackgroundMode)));
	CHECK(loaded.popupBackgroundTransparency >= 0 && loaded.popupBackgroundTransparency <= 100);

	// Defaults before any registry values are applied.
	const Settings defaults;
	CHECK_EQUAL(defaults.popupBackgroundBlurPx, 12);
	CHECK_EQUAL(defaults.popupBackgroundTransparency, 60);
	CHECK_EQUAL(static_cast<DWORD>(defaults.popupBackgroundMode), static_cast<DWORD>(PopupBackgroundMode::Legacy));
	CHECK(defaults.simpleContextMenu);
	CHECK(defaults.showLabels);
	CHECK_FALSE(defaults.hideBrokenShortcuts);
	CHECK(defaults.preloadIcons);
	CHECK_FALSE(defaults.runAtStartup);
	CHECK_FALSE(defaults.showSystemFiles);
	CHECK_FALSE(defaults.showHiddenFiles);
	CHECK_FALSE(defaults.openInExplorerOnDoubleClick);
	CHECK_EQUAL(static_cast<DWORD>(defaults.labelShadow), static_cast<DWORD>(LabelShadowMode::Explorer));
	CHECK_EQUAL(static_cast<DWORD>(defaults.fontSmoothing), static_cast<DWORD>(FontSmoothingMode::Explorer));
	CHECK_FALSE(defaults.customLabelColor);
	CHECK_EQUAL(defaults.tileSpacingPx, 0);
	CHECK(defaults.singlePopupDelayMs >= 100 && defaults.singlePopupDelayMs <= 400);
	CHECK_EQUAL(defaults.animationDurationMs, kDefaultAnimationDurationMs);
	CHECK(defaults.exceptionPatterns.empty());
	CHECK_EQUAL(static_cast<DWORD>(defaults.layout), static_cast<DWORD>(LayoutMode::Standard));

	// Round-trip through a scratch registry key.
	const WCHAR* scratchKey = L"Software\\PopupDesktopFoldersTests";
	Settings toSave;
	toSave.iconSize = IconSizeMode::Large;
	toSave.layout = LayoutMode::Columns;
	toSave.animationDurationMs = 333;
	toSave.bypassKey = BypassKey::Shift;
	toSave.clickMode = ClickMode::Single;
	toSave.language = L"ru";
	toSave.popupBackgroundTransparency = 35;
	toSave.popupBackgroundBlurPx = 20;
	toSave.popupBackgroundMode = PopupBackgroundMode::DwmAcrylic;
	toSave.simpleContextMenu = false;
	toSave.showLabels = false;
	toSave.hideBrokenShortcuts = true;
	toSave.preloadIcons = false;
	toSave.runAtStartup = true;
	toSave.showSystemFiles = true;
	toSave.showHiddenFiles = true;
	toSave.openInExplorerOnDoubleClick = true;
	toSave.exceptionPatterns = { L"*.ico", L".*", L"Thumbs.db" };
	toSave.labelShadow = LabelShadowMode::Off;
	toSave.fontSmoothing = FontSmoothingMode::On;
	toSave.customLabelColor = true;
	toSave.labelColor = RGB(10, 20, 30);
	toSave.tileSpacingPx = -12;
	toSave.singlePopupDelayMs = 180;
	// Legacy opacity-named value present before saving: the
	// save must delete it (superseded by the transparency key).
	{
		HKEY legacyKey = nullptr;
		CHECK(RegCreateKeyExW(HKEY_CURRENT_USER, scratchKey, 0, nullptr, 0, KEY_WRITE, nullptr, &legacyKey, nullptr) == ERROR_SUCCESS);
		if (legacyKey != nullptr)
		{
			DWORD legacy = 35;
			CHECK(RegSetValueExW(legacyKey, L"PopupBackgroundOpacity", 0, REG_DWORD,
				reinterpret_cast<const BYTE*>(&legacy), sizeof(legacy)) == ERROR_SUCCESS);
			RegCloseKey(legacyKey);
		}
	}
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
				return value;
			}
			return value;
		};
		CHECK_EQUAL(readValue(L"IconSizeMode"), static_cast<DWORD>(IconSizeMode::Large));
		CHECK_EQUAL(readValue(L"LayoutMode"), static_cast<DWORD>(LayoutMode::Columns));
		CHECK_EQUAL(readValue(L"AnimationDurationMs"), 333u);
		CHECK_EQUAL(readValue(L"BypassKey"), static_cast<DWORD>(BypassKey::Shift));
		CHECK_EQUAL(readValue(L"ClickMode"), static_cast<DWORD>(ClickMode::Single));
		// Language is stored as a REG_SZ locale file code.
		{
			DWORD type = 0;
			DWORD size = 0;
			CHECK(RegQueryValueExW(hKey, L"Language", nullptr, &type, nullptr, &size) == ERROR_SUCCESS);
			CHECK_EQUAL(type, static_cast<DWORD>(REG_SZ));
			std::vector<WCHAR> text(size / sizeof(WCHAR) + 1, L'\0');
			CHECK(RegQueryValueExW(hKey, L"Language", nullptr, &type,
				reinterpret_cast<LPBYTE>(text.data()), &size) == ERROR_SUCCESS);
			CHECK_EQUAL(std::wstring(text.data()), std::wstring(L"ru"));
		}
		CHECK_EQUAL(readValue(L"PopupBackgroundTransparency"), 35u);
		// Legacy opacity-named value deleted by the save
		// (readValue reports its 999 sentinel when absent).
		CHECK_EQUAL(readValue(L"PopupBackgroundOpacity"), 999u);
		CHECK_EQUAL(readValue(L"PopupBackgroundBlur"), 20u);
		CHECK_EQUAL(readValue(L"PopupBackgroundMode"), static_cast<DWORD>(PopupBackgroundMode::DwmAcrylic));
		CHECK_EQUAL(readValue(L"SimpleContextMenu"), 0u);
		CHECK_EQUAL(readValue(L"ShowLabels"), 0u);
		CHECK_EQUAL(readValue(L"HideBrokenShortcuts"), 1u);
		CHECK_EQUAL(readValue(L"PreloadIcons"), 0u);
		CHECK_EQUAL(readValue(L"RunAtStartup"), 1u);
		CHECK_EQUAL(readValue(L"ShowSystemFiles"), 1u);
		CHECK_EQUAL(readValue(L"ShowHiddenFiles"), 1u);
		CHECK_EQUAL(readValue(L"OpenInExplorerOnDoubleClick"), 1u);
		CHECK_EQUAL(readValue(L"LabelShadowMode"), static_cast<DWORD>(LabelShadowMode::Off));
		CHECK_EQUAL(readValue(L"FontSmoothingMode"), static_cast<DWORD>(FontSmoothingMode::On));
		CHECK_EQUAL(readValue(L"CustomLabelColor"), 1u);
		CHECK_EQUAL(readValue(L"LabelColor"), static_cast<DWORD>(RGB(10, 20, 30)));
		CHECK_EQUAL(readValue(L"TileSpacingPx"), static_cast<DWORD>(static_cast<INT32>(-12)));
		CHECK_EQUAL(readValue(L"SinglePopupDelayMs"), 180u);

		// Exception patterns round-trip as REG_MULTI_SZ.
		DWORD type = 0;
		DWORD size = 0;
		CHECK(RegQueryValueExW(hKey, L"ExceptionPatterns", nullptr, &type, nullptr, &size) == ERROR_SUCCESS);
		CHECK_EQUAL(type, static_cast<DWORD>(REG_MULTI_SZ));
		std::vector<WCHAR> multiSz(size / sizeof(WCHAR));
		CHECK(RegQueryValueExW(hKey, L"ExceptionPatterns", nullptr, &type,
			reinterpret_cast<LPBYTE>(multiSz.data()), &size) == ERROR_SUCCESS);
		std::vector<std::wstring> patterns;
		for (size_t pos = 0; pos < multiSz.size() && multiSz[pos] != L'\0';)
		{
			size_t end = pos;
			while (end < multiSz.size() && multiSz[end] != L'\0')
			{
				++end;
			}
			patterns.emplace_back(&multiSz[pos], end - pos);
			pos = end + 1;
		}
		CHECK_EQUAL(static_cast<int>(patterns.size()), 3);
		if (patterns.size() == 3)
		{
			CHECK_EQUAL(patterns[0], std::wstring(L"*.ico"));
			CHECK_EQUAL(patterns[1], std::wstring(L".*"));
			CHECK_EQUAL(patterns[2], std::wstring(L"Thumbs.db"));
		}
		RegCloseKey(hKey);
	}
	RegDeleteTreeW(HKEY_CURRENT_USER, scratchKey);

	// Empty pattern list removes the value instead of writing junk.
	{
		Settings noPatterns;
		noPatterns.exceptionPatterns.clear();
		CHECK(SaveSettings(HKEY_CURRENT_USER, scratchKey, noPatterns));
		HKEY emptyKey = nullptr;
		CHECK(RegOpenKeyExW(HKEY_CURRENT_USER, scratchKey, 0, KEY_READ, &emptyKey) == ERROR_SUCCESS);
		if (emptyKey != nullptr)
		{
			DWORD value = 7;
			DWORD size = sizeof(value);
			CHECK(RegQueryValueExW(emptyKey, L"ExceptionPatterns", nullptr, nullptr,
				reinterpret_cast<LPBYTE>(&value), &size) == ERROR_FILE_NOT_FOUND);
			RegCloseKey(emptyKey);
		}
		RegDeleteTreeW(HKEY_CURRENT_USER, scratchKey);
	}

	// Run-at-startup value write/query against a scratch key (the real
	// HKCU Run entry is never touched by tests).
	const WCHAR* runScratchKey = L"Software\\PopupDesktopFoldersTestsRun";
	const std::wstring exePath = L"C:\\Apps\\PopupDesktopFolders64.exe";
	CHECK(WriteRunAtStartupValue(HKEY_CURRENT_USER, runScratchKey, L"Popup Desktop Folders",
		QuotedPath(exePath), true));
	CHECK(QueryRunAtStartupValue(HKEY_CURRENT_USER, runScratchKey, L"Popup Desktop Folders", exePath));
	CHECK_FALSE(QueryRunAtStartupValue(HKEY_CURRENT_USER, runScratchKey, L"Popup Desktop Folders",
		L"C:\\Apps\\Other.exe"));
	CHECK(WriteRunAtStartupValue(HKEY_CURRENT_USER, runScratchKey, L"Popup Desktop Folders",
		QuotedPath(exePath), false));
	CHECK_FALSE(QueryRunAtStartupValue(HKEY_CURRENT_USER, runScratchKey, L"Popup Desktop Folders", exePath));
	RegDeleteTreeW(HKEY_CURRENT_USER, runScratchKey);
}
