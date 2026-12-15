#pragma once

#include "TestHarness.h"

#include <windows.h>
#include <filesystem>
#include <fstream>
#include <string>

#include "../src/FolderContents.h"

inline void runFolderContentsTests()
{
	std::printf("FolderContents tests\n");

	// DOS wildcard matcher: `*`/`?`, case-insensitive, plain names exact.
	CHECK(WildcardMatchCaseInsensitive(L"*.ico", L"icon.ico"));
	CHECK(WildcardMatchCaseInsensitive(L"*.ICO", L"icon.ico"));
	CHECK_FALSE(WildcardMatchCaseInsensitive(L"*.ico", L"icon.png"));
	CHECK(WildcardMatchCaseInsensitive(L".*", L".hiddenFile"));
	CHECK_FALSE(WildcardMatchCaseInsensitive(L".*", L"visible"));
	CHECK(WildcardMatchCaseInsensitive(L"Thumbs.db", L"thumbs.DB"));
	CHECK_FALSE(WildcardMatchCaseInsensitive(L"Thumbs.db", L"Thumbs.db.bak"));
	CHECK(WildcardMatchCaseInsensitive(L"a?c.txt", L"abc.txt"));
	CHECK_FALSE(WildcardMatchCaseInsensitive(L"a?c.txt", L"ac.txt"));
	CHECK(WildcardMatchCaseInsensitive(L"*", L"anything.txt"));
	CHECK(WildcardMatchCaseInsensitive(L"a*z", L"abbbz"));
	CHECK_FALSE(WildcardMatchCaseInsensitive(L"a*z", L"abbb"));

	std::error_code ec;
	const std::filesystem::path root =
		std::filesystem::temp_directory_path(ec) / L"PopupDesktopFoldersTests";
	std::filesystem::remove_all(root, ec);
	std::filesystem::create_directories(root / L"bFolder", ec);
	std::filesystem::create_directories(root / L"aFolder", ec);
	{
		std::ofstream(root / L"10.txt") << "x";
		std::ofstream(root / L"2.txt") << "x";
		std::ofstream(root / L"a.txt") << "x";
		std::ofstream(root / L".hiddenFile") << "x";
		std::ofstream(root / L"sys.dat") << "x";
	}
	::SetFileAttributesW((root / L".hiddenFile").c_str(), FILE_ATTRIBUTE_HIDDEN);
	::SetFileAttributesW((root / L"sys.dat").c_str(), FILE_ATTRIBUTE_SYSTEM);

	const auto namesOf = [](const std::vector<FolderEntry>& entries)
	{
		std::vector<std::wstring> names;
		for (const FolderEntry& entry : entries)
		{
			names.push_back(entry.name);
		}
		return names;
	};
	const auto containsName = [&namesOf](const std::vector<FolderEntry>& entries, const WCHAR* name)
	{
		for (const std::wstring& entryName : namesOf(entries))
		{
			if (entryName == name)
			{
				return true;
			}
		}
		return false;
	};

	// Defaults: hidden and system entries are both skipped
	// (2 folders + 3 files).
	std::vector<FolderEntry> entries;
	const bool ok = EnumerateFolderContents(root.wstring(), entries);
	CHECK_TRUE(ok);
	CHECK_EQUAL(static_cast<int>(entries.size()), 5);
	if (entries.size() == 5)
	{
		// Folders first, sorted; files after, natural sort (2 before 10).
		CHECK(entries[0].isDirectory);
		CHECK_EQUAL(entries[0].name, std::wstring(L"aFolder"));
		CHECK(entries[1].isDirectory);
		CHECK_EQUAL(entries[1].name, std::wstring(L"bFolder"));
		CHECK_FALSE(entries[2].isDirectory);
		CHECK_EQUAL(entries[2].name, std::wstring(L"2.txt"));
		CHECK_EQUAL(entries[3].name, std::wstring(L"10.txt"));
		CHECK_EQUAL(entries[4].name, std::wstring(L"a.txt"));
		for (const FolderEntry& entry : entries)
		{
			CHECK(entry.name != L".hiddenFile");
			CHECK(entry.name != L"sys.dat");
			CHECK(!entry.path.empty());
		}
	}

	// showHiddenFiles / showSystemFiles opt in independently.
	{
		FolderEnumerationOptions options;
		options.showHiddenFiles = true;
		std::vector<FolderEntry> shown;
		CHECK_TRUE(EnumerateFolderContents(root.wstring(), shown, options));
		CHECK(containsName(shown, L".hiddenFile"));
		CHECK_FALSE(containsName(shown, L"sys.dat"));
	}
	{
		FolderEnumerationOptions options;
		options.showSystemFiles = true;
		std::vector<FolderEntry> shown;
		CHECK_TRUE(EnumerateFolderContents(root.wstring(), shown, options));
		CHECK(containsName(shown, L"sys.dat"));
		CHECK_FALSE(containsName(shown, L".hiddenFile"));
	}

	// Exception patterns: extension wildcard, dotfiles, plain name
	// (case-insensitive), and a folder pattern.
	{
		FolderEnumerationOptions options;
		const std::vector<std::wstring> patterns = { L"*.TXT", L"aFolder" };
		options.exclusionPatterns = &patterns;
		std::vector<FolderEntry> shown;
		CHECK_TRUE(EnumerateFolderContents(root.wstring(), shown, options));
		CHECK_FALSE(containsName(shown, L"a.txt"));
		CHECK_FALSE(containsName(shown, L"2.txt"));
		CHECK_FALSE(containsName(shown, L"aFolder"));
		CHECK(containsName(shown, L"bFolder"));
	}
	{
		FolderEnumerationOptions options;
		options.showHiddenFiles = true;
		const std::vector<std::wstring> patterns = { L".*" };
		options.exclusionPatterns = &patterns;
		std::vector<FolderEntry> shown;
		CHECK_TRUE(EnumerateFolderContents(root.wstring(), shown, options));
		CHECK_FALSE(containsName(shown, L".hiddenFile"));
		CHECK(containsName(shown, L"a.txt"));
	}

	// Nonexistent folder reports failure.
	std::vector<FolderEntry> failed;
	CHECK_FALSE(EnumerateFolderContents(root.wstring() + L"\\does-not-exist", failed));

	::SetFileAttributesW((root / L".hiddenFile").c_str(), FILE_ATTRIBUTE_NORMAL);
	::SetFileAttributesW((root / L"sys.dat").c_str(), FILE_ATTRIBUTE_NORMAL);
	std::filesystem::remove_all(root, ec);
}
