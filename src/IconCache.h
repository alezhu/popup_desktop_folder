#pragma once

#include <windows.h>
#include <atomic>
#include <string>

// Process-wide shell icon cache, safe to call from any thread.
// Icons are extracted once per (path, size bucket, directory flag)
// and kept for the process lifetime (never destroyed), matching
// the previous thread-local cache in PopupWindow. The cache mutex
// only guards the lookup/insert; shell extraction runs unlocked,
// so a UI-thread popup never waits for the background preload.
//
// Entries are revalidated against the item's file stamp (creation
// time, last-write time and size) on every call: replacing a file in
// place — for example dropping a new .lnk with an icon over one whose
// icon could not be extracted — invalidates the cached icon and the
// next call extracts it again. A folder's stamp changes when its
// contents change, so a folder icon is refreshed as well.
HICON GetShellIcon(const std::wstring& path, bool isDirectory, int requestedSizePx);

// Drops every cached icon so the next GetShellIcon call extracts it
// from the shell again. Icon handles are never destroyed (a popup may
// still be drawing one), so this only forgets the map entries. Called
// when the listing filters change, since they change which entries a
// folder shows and therefore which icons were worth keeping.
void ClearShellIconCache();

// Warms the cache with icons for the immediate contents of both
// desktop folders (per-user and public) and for the immediate
// contents of each real folder found there (one level down;
// folder shortcuts are not resolved during preload — see the
// .cpp — their contents load on demand). Bounded so a huge
// folder cannot stall startup forever:
// at most kMaxPreloadIconsPerFolder entries per folder and
// kMaxPreloadIconsTotal icons overall. Intended for a background
// thread; cancelRequested (when non-null) is polled between
// entries so shutdown can stop the walk promptly.
void PreloadDesktopIcons(int requestedSizePx, const std::atomic<bool>* cancelRequested = nullptr);
