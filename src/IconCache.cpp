#include "pch.h"
#include "IconCache.h"

#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <commoncontrols.h>
#include <algorithm>
#include <cstdint>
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

// Identity of the file or folder a cached icon was extracted from.
// GetShellIcon re-extracts the icon whenever this changes, so an item
// replaced or edited while the process runs (a new .lnk copied over an
// old one, a file whose icon was unavailable before) shows its current
// icon in the next popup. A directory's last-write time moves when its
// contents change, which refreshes the folder's own icon too.
//
// The last-access time is deliberately not part of the stamp: reading
// a file would then invalidate its icon. Creation time and size are
// included besides the last-write time so a replacement that kept the
// source's modification time is still detected in most cases.
struct FileStamp
{
	uint64_t creationTime = 0;
	uint64_t lastWriteTime = 0;
	uint64_t size = 0;

	bool operator==(const FileStamp& other) const
	{
		return creationTime == other.creationTime && lastWriteTime == other.lastWriteTime && size == other.size;
	}
};

uint64_t FileTimeValue(const FILETIME& time)
{
	return (static_cast<uint64_t>(time.dwHighDateTime) << 32) | time.dwLowDateTime;
}

// A path that cannot be queried (missing, inaccessible, virtual)
// yields the all-zero stamp, which matches every later call — such
// paths keep their icon cached exactly as before.
FileStamp GetFileStamp(const std::wstring& path)
{
	WIN32_FILE_ATTRIBUTE_DATA data{};
	if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &data))
	{
		return FileStamp{};
	}
	FileStamp stamp;
	stamp.creationTime = FileTimeValue(data.ftCreationTime);
	stamp.lastWriteTime = FileTimeValue(data.ftLastWriteTime);
	stamp.size = (static_cast<uint64_t>(data.nFileSizeHigh) << 32) | data.nFileSizeLow;
	return stamp;
}

struct CachedIcon
{
	HICON icon = nullptr;
	FileStamp stamp;
};

std::mutex g_iconCacheMutex;
std::map<std::wstring, CachedIcon> g_iconCache;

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

	// Stamped before extraction: if the item changes while the shell is
	// reading it, the icon is stored under the older stamp and the next
	// call simply extracts again instead of serving the new content's
	// icon as if it were the old one.
	const FileStamp stamp = GetFileStamp(path);

	// Double-checked locking: the mutex only guards the map, never the
	// shell extraction below. Holding it during SHGetFileInfo /
	// SHGetImageList would stall the UI thread (which builds a popup
	// on the same cache) behind the background preload thread. Two
	// threads may therefore extract the same icon concurrently; the
	// last one to finish wins the cache slot, the other keeps its own
	// handle alive for the caller and the duplicate is never destroyed,
	// matching the "icons live for the process lifetime" policy.
	{
		std::lock_guard<std::mutex> lock(g_iconCacheMutex);
		const auto cached = g_iconCache.find(cacheKey);
		if (cached != g_iconCache.end() && cached->second.stamp == stamp)
		{
			return cached->second.icon;
		}
	}

	HICON icon = nullptr;
	// Only icons that really came out of the shell image list are
	// cached. The fallback below (SHGetFileInfo's own handle when the
	// image list is unavailable, and the stock application icon) is
	// returned for this call but not remembered, so a later call — from
	// a thread whose COM apartment is initialized, or after the shell
	// recovered — can still extract the real icon.
	bool cacheable = false;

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
			cacheable = icon != nullptr;
		}
		if (icon == nullptr)
		{
			// SHGetFileInfo already produced a usable icon; ownership
			// of its handle passes to the caller.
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
	if (icon != nullptr && cacheable)
	{
		std::lock_guard<std::mutex> lock(g_iconCacheMutex);
		g_iconCache[cacheKey] = CachedIcon{icon, stamp};
	}
	return icon;
}

void ClearShellIconCache()
{
	// Handles stay valid for whoever is still drawing them (they are
	// never destroyed); only the lookup entries are dropped.
	std::lock_guard<std::mutex> lock(g_iconCacheMutex);
	g_iconCache.clear();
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
