#include "pch.h"
#include "IconCache.h"

#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <commoncontrols.h>
#include <algorithm>
#include <map>
#include <mutex>
#include <vector>

#include "DesktopView.h"
#include "FolderContents.h"
#include "Log.h"

namespace
{
constexpr size_t kMaxPreloadIconsPerFolder = 2000;
constexpr size_t kMaxPreloadIconsTotal = 8000;

std::mutex g_iconCacheMutex;
std::map<std::wstring, HICON> g_iconCache;

bool IsCancelled(const std::atomic<bool>* cancelRequested)
{
	return cancelRequested != nullptr && cancelRequested->load();
}

} // namespace

HICON GetShellIcon(const std::wstring& path, bool isDirectory, int requestedSizePx)
{
	const int bucket = requestedSizePx >= 96 ? 256 : (requestedSizePx >= 48 ? 48 : 32);
	std::wstring cacheKey = path;
	cacheKey += L'|';
	cacheKey += std::to_wstring(bucket);
	cacheKey += isDirectory ? L"|d" : L"|f";

	// Double-checked locking: the mutex only guards the map, never the
	// shell extraction below. Holding it during SHGetFileInfo /
	// SHGetImageList would stall the UI thread (which builds a popup
	// on the same cache) behind the background preload thread. Two
	// threads may therefore extract the same icon concurrently; the
	// first one to finish wins the cache slot, the other keeps its own
	// handle alive for the caller and the duplicate is never destroyed,
	// matching the "icons live for the process lifetime" policy.
	{
		std::lock_guard<std::mutex> lock(g_iconCacheMutex);
		const auto cached = g_iconCache.find(cacheKey);
		if (cached != g_iconCache.end())
		{
			return cached->second;
		}
	}

	HICON icon = nullptr;

	SHFILEINFOW fileInfo{};
	const UINT flags = SHGFI_ICON | SHGFI_USEFILEATTRIBUTES | SHGFI_SYSICONINDEX |
		(requestedSizePx >= 48 ? SHGFI_LARGEICON : SHGFI_SMALLICON);
	if (SHGetFileInfoW(path.c_str(),
		isDirectory ? FILE_ATTRIBUTE_DIRECTORY : FILE_ATTRIBUTE_NORMAL,
		&fileInfo, sizeof(fileInfo), flags) != 0)
	{
		const int imageListId = requestedSizePx >= 96 ? SHIL_JUMBO :
			(requestedSizePx >= 48 ? SHIL_EXTRALARGE : SHIL_LARGE);
		void* imageListVoid = nullptr;
		if (SUCCEEDED(SHGetImageList(imageListId, IID_IImageList, &imageListVoid)) && imageListVoid != nullptr)
		{
			const HIMAGELIST imageList = static_cast<HIMAGELIST>(imageListVoid);
			icon = ImageList_GetIcon(imageList, static_cast<int>(fileInfo.iIcon), ILD_TRANSPARENT);
			static_cast<IUnknown*>(imageListVoid)->Release();
		}
		if (icon == nullptr)
		{
			// SHGetFileInfo already produced a usable icon; ownership
			// of its handle passes into the cache.
			icon = fileInfo.hIcon;
		}
		else if (fileInfo.hIcon != nullptr)
		{
			// ImageList_GetIcon returned its own new icon, so the
			// redundant handle from SHGetFileInfo must be freed.
			DestroyIcon(fileInfo.hIcon);
		}
	}

	if (icon == nullptr)
	{
		icon = LoadIconW(nullptr, IDI_APPLICATION);
	}
	if (icon != nullptr)
	{
		std::lock_guard<std::mutex> lock(g_iconCacheMutex);
		// If a parallel extraction of the same key won the race, keep
		// returning our handle (valid, leak-until-exit) rather than the
		// cached one, so the caller's icon always matches this call.
		g_iconCache.emplace(cacheKey, icon);
	}
	return icon;
}

void PreloadDesktopIcons(int requestedSizePx, const std::atomic<bool>* cancelRequested)
{
	size_t total = 0;
	const auto cacheEntries = [&total, requestedSizePx, cancelRequested](const std::vector<FolderEntry>& entries)
	{
		size_t processed = 0;
		for (const FolderEntry& entry : entries)
		{
			if (processed >= kMaxPreloadIconsPerFolder || total >= kMaxPreloadIconsTotal ||
				IsCancelled(cancelRequested))
			{
				break;
			}
			GetShellIcon(entry.path, entry.isDirectory, requestedSizePx);
			++processed;
			++total;
		}
	};

	const std::vector<std::wstring> desktopFolders = DesktopView::GetDesktopFolderPaths();
	DebugLog(L"PreloadDesktopIcons begin size=%d folders=%d", requestedSizePx,
		static_cast<int>(desktopFolders.size()));
	for (const std::wstring& folder : desktopFolders)
	{
		if (IsCancelled(cancelRequested) || total >= kMaxPreloadIconsTotal)
		{
			break;
		}
		std::vector<FolderEntry> entries;
		if (!EnumerateFolderContents(folder, entries))
		{
			continue;
		}
		cacheEntries(entries);

		// One level down: contents of each real folder on the
		// desktop. Folder shortcuts are deliberately not resolved
		// here: resolving every desktop .lnk is slow and can block
		// on unreachable targets, while their icons (and their
		// target folder contents) load on demand just fine.
		for (const FolderEntry& entry : entries)
		{
			if (IsCancelled(cancelRequested) || total >= kMaxPreloadIconsTotal)
			{
				break;
			}
			if (!entry.isDirectory)
			{
				continue;
			}
			std::vector<FolderEntry> subEntries;
			if (EnumerateFolderContents(entry.path, subEntries))
			{
				cacheEntries(subEntries);
			}
		}
	}
	DebugLog(L"PreloadDesktopIcons done cached=%d cancelled=%d", static_cast<int>(total),
		IsCancelled(cancelRequested) ? 1 : 0);
}
