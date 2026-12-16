#pragma once

#include "TestHarness.h"

#include <windows.h>
#include <atlcomcli.h>
#include <shlobj.h>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>

#include "../src/DesktopView.h"
#include "../src/IconCache.h"

inline void runIconCacheTests()
{
	std::printf("IconCache tests\n");

	HRESULT comResult = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
	const bool comInitialized = SUCCEEDED(comResult);

	std::error_code ec;
	const std::filesystem::path root =
		std::filesystem::temp_directory_path(ec) / L"PopupDesktopFoldersIconTests";
	std::filesystem::remove_all(root, ec);
	std::filesystem::create_directories(root, ec);
	const std::filesystem::path filePath = root / L"sample.txt";
	{
		std::ofstream(filePath) << "x";
	}
	const std::wstring fileWide = filePath.wstring();

	// Same path + size bucket returns the very same cached icon.
	const HICON first = GetShellIcon(fileWide, false, 48);
	CHECK(first != nullptr);
	const HICON second = GetShellIcon(fileWide, false, 48);
	CHECK_EQUAL(second, first);
	// The directory flag is part of the cache key.
	const HICON asDirectory = GetShellIcon(fileWide, true, 48);
	CHECK(asDirectory != nullptr);

	// A changed item invalidates its cached icon: the same path is
	// extracted again once the file has been replaced or edited, so a
	// new .lnk dropped over an old one shows its own icon.
	{
		std::ofstream(filePath, std::ios::trunc) << "yy";
	}
	std::filesystem::last_write_time(filePath,
		std::filesystem::last_write_time(filePath) + std::chrono::seconds(5), ec);
	const HICON afterEdit = GetShellIcon(fileWide, false, 48);
	CHECK(afterEdit != nullptr);
	CHECK(afterEdit != first);
	// ... and the refreshed icon is cached again under the new stamp.
	CHECK_EQUAL(GetShellIcon(fileWide, false, 48), afterEdit);

	// Clearing the cache (done when the listing filters change) forces
	// the next call to extract again.
	ClearShellIconCache();
	const HICON afterClear = GetShellIcon(fileWide, false, 48);
	CHECK(afterClear != nullptr);
	CHECK(afterClear != afterEdit);

	// A folder's stamp follows its contents, so the folder's own icon
	// is refreshed when something is added to it.
	const std::filesystem::path subFolder = root / L"sub";
	std::filesystem::create_directories(subFolder, ec);
	const std::wstring subFolderWide = subFolder.wstring();
	const HICON folderBefore = GetShellIcon(subFolderWide, true, 48);
	CHECK(folderBefore != nullptr);
	CHECK_EQUAL(GetShellIcon(subFolderWide, true, 48), folderBefore);
	{
		std::ofstream(subFolder / L"inside.txt") << "z";
	}
	std::filesystem::last_write_time(subFolder,
		std::filesystem::last_write_time(subFolder) + std::chrono::seconds(5), ec);
	const HICON folderAfter = GetShellIcon(subFolderWide, true, 48);
	CHECK(folderAfter != nullptr);
	CHECK(folderAfter != folderBefore);

	// A shortcut whose target file is gone is broken; one whose
	// target exists is not. (Creating a real .lnk needs the shell
	// link COM objects, available here after CoInitializeEx.)
	if (comInitialized)
	{
		const std::filesystem::path linkPath = root / L"sample.lnk";
		CComPtr<IShellLinkW> link;
		CHECK(SUCCEEDED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER,
			IID_PPV_ARGS(&link))) && link != nullptr);
		if (link != nullptr)
		{
			CHECK(SUCCEEDED(link->SetPath(fileWide.c_str())));
			CComPtr<IPersistFile> persistFile;
			CHECK(SUCCEEDED(link->QueryInterface(IID_PPV_ARGS(&persistFile))) && persistFile != nullptr);
			if (persistFile != nullptr)
			{
				CHECK(SUCCEEDED(persistFile->Save(linkPath.c_str(), TRUE)));
			}
		}
		CHECK_FALSE(DesktopView::IsBrokenShortcut(linkPath.wstring()));
		std::filesystem::remove(filePath, ec);
		CHECK(DesktopView::IsBrokenShortcut(linkPath.wstring()));
	}

	std::filesystem::remove_all(root, ec);
	if (comInitialized)
	{
		CoUninitialize();
	}
}
