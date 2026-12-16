#pragma once

#include <windows.h>

#include <map>
#include <string>
#include <vector>

#include "AppSettings.h"

// UI strings resolved through an ini file in "locales\<lang>.ini"
// next to the executable (en.ini / ru.ini in the repository).
// Built-in English defaults guarantee the UI works without the
// ini files; a present ini file overrides the defaults, and a
// missing key falls back to the English default.
struct Localization
{
	LanguageMode language = LanguageMode::English;
	std::map<std::wstring, std::wstring> strings;

	std::wstring Get(const WCHAR* key) const
	{
		const auto it = strings.find(key);
		return it != strings.end() ? it->second : std::wstring(key);
	}
};

inline std::map<std::wstring, std::wstring> DefaultEnglishStrings()
{
	return {
		{ L"tray.settings", L"Settings…" },
		{ L"tray.about", L"About" },
		{ L"tray.exit", L"Exit" },
		{ L"settings.title", L"Settings — Popup Desktop Folders" },
		{ L"settings.tab_general", L"General" },
		{ L"settings.tab_display", L"Display" },
		{ L"settings.tab_exceptions", L"Exceptions" },
		{ L"settings.icon_size", L"Icon size:" },
		{ L"settings.layout", L"Layout:" },
		{ L"settings.animation", L"Animation speed:" },
		{ L"settings.bypass_key", L"Open in Explorer:" },
		{ L"settings.click_mode", L"Click mode:" },
		{ L"settings.language", L"Language:" },
		{ L"settings.transparency", L"Background transparency:" },
		{ L"settings.blur", L"Background blur:" },
		{ L"settings.background_mode", L"Mode:" },
		{ L"settings.background_mode.legacy", L"Legacy (Windows 10)" },
		{ L"settings.background_mode.dwm", L"DWM (Windows 11)" },
		{ L"settings.show_labels", L"Show icon labels" },
		{ L"settings.hide_broken_shortcuts", L"Hide broken shortcuts" },
		{ L"settings.preload_icons", L"Cache desktop icons at startup" },
		{ L"settings.simple_context_menu", L"Use simple menu" },
		{ L"settings.run_at_startup", L"Start with Windows" },
		{ L"settings.show_system_files", L"Show system files/folders" },
		{ L"settings.show_hidden_files", L"Show hidden files/folders" },
		{ L"settings.open_in_explorer_on_double", L"Open in Explorer on double-click" },
		{ L"settings.preview", L"Preview" },
		{ L"settings.label_shadow", L"Label shadow:" },
		{ L"settings.label_shadow.explorer", L"Follow system" },
		{ L"settings.label_shadow.on", L"On" },
		{ L"settings.label_shadow.off", L"Off" },
		{ L"settings.custom_label_color", L"Custom label color" },
		{ L"settings.popup_delay", L"Popup delay:" },
		{ L"settings.font_smoothing", L"Font smoothing:" },
		{ L"settings.tile_spacing", L"Icon spacing:" },
		{ L"settings.exc_hint", L"Name patterns (DOS wildcards * and ? are supported). Matching files and folders are not shown in popups." },
		{ L"settings.exc_add", L"Add" },
		{ L"settings.exc_edit", L"Edit" },
		{ L"settings.exc_delete", L"Delete" },
		{ L"settings.exc_save", L"Save" },
		{ L"settings.close", L"Close" },
		{ L"settings.icon_size.explorer", L"As in Explorer" },
		{ L"settings.icon_size.small", L"Small" },
		{ L"settings.icon_size.medium", L"Medium" },
		{ L"settings.icon_size.large", L"Large" },
		{ L"settings.layout.standard", L"Standard menu (vertical list)" },
		{ L"settings.layout.columns", L"Multiple columns (grid)" },
		{ L"settings.animation.off", L"Off" },
		{ L"settings.bypass.none", L"None" },
		{ L"settings.click_mode.double", L"Double-click" },
		{ L"settings.click_mode.single", L"Single-click" },
		{ L"settings.language.english", L"English" },
		{ L"settings.language.russian", L"Русский" },
		{ L"about.title", L"About — Popup Desktop Folders" },
		{ L"about.version", L"Popup Desktop Folders, version %s" },
		{ L"about.description", L"Popup contents of desktop folders instead of opening\nthem in Explorer. Hold Ctrl (configurable) to open\na folder the usual way." },
		{ L"popup.empty", L"The folder is empty" },
		{ L"popup.back", L"← Back" },
		{ L"popup.open", L"Open" },
		{ L"popup.properties", L"Properties" },
		{ L"popup.full_menu", L"Full menu" },
	};
}

inline const Localization& DefaultLocalization()
{
	static const Localization localization{ LanguageMode::English, DefaultEnglishStrings() };
	return localization;
}

namespace localization_detail
{

inline std::wstring Trim(const std::wstring& value)
{
	size_t begin = 0;
	while (begin < value.size() && (value[begin] == L' ' || value[begin] == L'\t' ||
		value[begin] == L'\r' || value[begin] == L'\n'))
	{
		++begin;
	}
	size_t end = value.size();
	while (end > begin && (value[end - 1] == L' ' || value[end - 1] == L'\t' ||
		value[end - 1] == L'\r' || value[end - 1] == L'\n'))
	{
		--end;
	}
	return value.substr(begin, end - begin);
}

inline std::wstring Unescape(const std::wstring& value)
{
	std::wstring result;
	result.reserve(value.size());
	for (size_t i = 0; i < value.size(); ++i)
	{
		if (value[i] == L'\\' && i + 1 < value.size() && value[i + 1] == L'n')
		{
			result += L'\n';
			++i;
		}
		else
		{
			result += value[i];
		}
	}
	return result;
}

inline std::map<std::wstring, std::wstring> ParseIniFile(const std::wstring& path)
{
	std::map<std::wstring, std::wstring> result;
	HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
		OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
	if (file == INVALID_HANDLE_VALUE)
	{
		return result;
	}
	std::vector<char> bytes;
	char buffer[8192];
	DWORD read = 0;
	while (ReadFile(file, buffer, sizeof(buffer), &read, nullptr) && read > 0)
	{
		bytes.insert(bytes.end(), buffer, buffer + read);
	}
	CloseHandle(file);
	if (bytes.empty())
	{
		return result;
	}

	std::wstring text;
	if (bytes.size() >= 2 && bytes[0] == static_cast<char>(0xFF) && bytes[1] == static_cast<char>(0xFE))
	{
		// UTF-16LE with BOM.
		const wchar_t* wide = reinterpret_cast<const wchar_t*>(bytes.data() + 2);
		text.assign(wide, (bytes.size() - 2) / sizeof(wchar_t));
	}
	else
	{
		const int wideLength = MultiByteToWideChar(CP_UTF8, 0, bytes.data(),
			static_cast<int>(bytes.size()), nullptr, 0);
		if (wideLength <= 0)
		{
			return result;
		}
		std::vector<WCHAR> wide(static_cast<size_t>(wideLength) + 1, L'\0');
		MultiByteToWideChar(CP_UTF8, 0, bytes.data(), static_cast<int>(bytes.size()),
			wide.data(), wideLength);
		text.assign(wide.data());
		if (!text.empty() && text.front() == 0xFEFF)
		{
			text.erase(text.begin());
		}
	}

	std::wstring section;
	size_t pos = 0;
	while (pos <= text.size())
	{
		const size_t newline = text.find(L'\n', pos);
		const std::wstring rawLine = text.substr(pos,
			newline == std::wstring::npos ? std::wstring::npos : newline - pos);
		pos = newline == std::wstring::npos ? text.size() + 1 : newline + 1;
		const std::wstring line = Trim(rawLine);
		if (line.empty() || line.front() == L'#' || line.front() == L';')
		{
			continue;
		}
		if (line.front() == L'[')
		{
			const size_t close = line.find(L']');
			if (close != std::wstring::npos)
			{
				section = Trim(line.substr(1, close - 1));
			}
			continue;
		}
		const size_t equals = line.find(L'=');
		if (equals == std::wstring::npos)
		{
			continue;
		}
		const std::wstring key = Trim(line.substr(0, equals));
		const std::wstring value = Unescape(Trim(line.substr(equals + 1)));
		if (!key.empty())
		{
			result[section.empty() ? key : section + L"." + key] = value;
		}
	}
	return result;
}

inline std::wstring LocalizationIniPath(LanguageMode mode)
{
	WCHAR modulePath[MAX_PATH] = {};
	const DWORD length = GetModuleFileNameW(nullptr, modulePath, MAX_PATH);
	std::wstring directory;
	if (length > 0)
	{
		directory.assign(modulePath, length);
		const size_t separator = directory.find_last_of(L"\\/");
		directory = separator == std::wstring::npos ? std::wstring() : directory.substr(0, separator + 1);
	}
	directory += L"locales\\";
	directory += mode == LanguageMode::Russian ? L"ru.ini" : L"en.ini";
	return directory;
}

} // namespace localization_detail

inline Localization LoadLocalization(LanguageMode mode)
{
	Localization localization;
	localization.language = mode;
	localization.strings = DefaultEnglishStrings();
	for (const auto& entry : localization_detail::ParseIniFile(
		localization_detail::LocalizationIniPath(mode)))
	{
		localization.strings[entry.first] = entry.second;
	}
	return localization;
}
