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
	}
	::SetFileAttributesW((root / L".hiddenFile").c_str(), FILE_ATTRIBUTE_HIDDEN);

	std::vector<FolderEntry> entries;
	const bool ok = EnumerateFolderContents(root.wstring(), entries);
	CHECK_TRUE(ok);
	// 2 folders + 3 files; the hidden file is skipped.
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
			CHECK(!entry.path.empty());
		}
	}

	// Nonexistent folder reports failure.
	std::vector<FolderEntry> failed;
	CHECK_FALSE(EnumerateFolderContents(root.wstring() + L"\\does-not-exist", failed));

	std::filesystem::remove_all(root, ec);
}
