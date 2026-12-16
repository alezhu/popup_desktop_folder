#pragma once

#include "TestHarness.h"

#include <windows.h>

#include <string>
#include <vector>

#include "../src/Localization.h"

namespace localization_test_detail
{
	inline bool WriteFileText(const std::wstring& path, const std::string& text)
	{
		const HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr,
			CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
		if (file == INVALID_HANDLE_VALUE)
		{
			return false;
		}
		DWORD written = 0;
		const BOOL ok = WriteFile(file, text.data(), static_cast<DWORD>(text.size()), &written, nullptr);
		CloseHandle(file);
		return ok != FALSE && written == text.size();
	}
}

inline void runLocalizationTests()
{
	std::printf("Localization tests\n");

	// The fixed [settings.language] names are gone; language names come
	// from the locale files' [main] language values.
	const auto defaults = DefaultEnglishStrings();
	CHECK_EQUAL(defaults.count(L"settings.language.english"), static_cast<size_t>(0));
	CHECK_EQUAL(defaults.count(L"settings.language.russian"), static_cast<size_t>(0));
	CHECK_EQUAL(defaults.count(L"settings.language"), static_cast<size_t>(1));

	// Build a temporary locales folder next to the test executable.
	const std::wstring localesDir = localization_detail::LocalesDirectory();
	const std::wstring alphaPath = localesDir + L"zz_test_alpha.ini";
	const std::wstring betaPath = localesDir + L"zz_test_beta.ini";
	const std::wstring strayPath = localesDir + L"zz_test_stray.ini";
	const bool dirExisted = GetFileAttributesW(localesDir.c_str()) != INVALID_FILE_ATTRIBUTES;
	if (!dirExisted)
	{
		CreateDirectoryW(localesDir.c_str(), nullptr);
	}

	const bool wroteAlpha = localization_test_detail::WriteFileText(alphaPath,
		"[main]\n"
		"language=Zeta\n"
		"\n"
		"[popup]\n"
		"empty=Zeta folder is empty\n");
	const bool wroteBeta = localization_test_detail::WriteFileText(betaPath,
		"[main]\n"
		"language=Alpha\n");
	// A stray ini without [main] language is ignored.
	const bool wroteStray = localization_test_detail::WriteFileText(strayPath,
		"[popup]\n"
		"empty=Stray\n");
	CHECK(wroteAlpha);
	CHECK(wroteBeta);
	CHECK(wroteStray);

	const std::vector<LanguageEntry> languages = DiscoverLanguages();
	bool zetaFileFound = false;
	bool alphaFileFound = false;
	bool strayFound = false;
	for (size_t i = 0; i < languages.size(); ++i)
	{
		if (languages[i].code == L"zz_test_alpha")
		{
			zetaFileFound = languages[i].name == L"Zeta";
		}
		else if (languages[i].code == L"zz_test_beta")
		{
			alphaFileFound = languages[i].name == L"Alpha";
		}
		else if (languages[i].code == L"zz_test_stray")
		{
			strayFound = true;
		}
	}
	CHECK(zetaFileFound);
	CHECK(alphaFileFound);
	CHECK_FALSE(strayFound);
	CHECK(languages.size() >= 2);
	// The list is sorted by display name: Alpha before Zeta.
	bool orderOk = true;
	for (size_t i = 1; i < languages.size(); ++i)
	{
		if (CompareStringOrdinal(languages[i - 1].name.c_str(), -1,
			languages[i].name.c_str(), -1, TRUE) == CSTR_GREATER_THAN)
		{
			orderOk = false;
		}
	}
	CHECK(orderOk);

	CHECK_EQUAL(ResolveLanguageCode(L"zz_test_alpha", languages), std::wstring(L"zz_test_alpha"));
	CHECK_EQUAL(ResolveLanguageCode(L"missing_locale", languages), ResolveLanguageCode(L"", languages));

	const Localization zeta = LoadLocalization(L"zz_test_alpha");
	CHECK_EQUAL(zeta.language, std::wstring(L"zz_test_alpha"));
	CHECK_EQUAL(zeta.Get(L"popup.empty"), std::wstring(L"Zeta folder is empty"));
	// Missing keys fall back to the built-in English strings.
	CHECK_EQUAL(zeta.Get(L"popup.back"), std::wstring(L"← Back"));

	DeleteFileW(alphaPath.c_str());
	DeleteFileW(betaPath.c_str());
	DeleteFileW(strayPath.c_str());
	if (!dirExisted)
	{
		RemoveDirectoryW(localesDir.c_str());
	}
}
