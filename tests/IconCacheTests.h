#pragma once

#include "TestHarness.h"

#include <windows.h>
#include <atlcomcli.h>
#include <shlobj.h>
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
