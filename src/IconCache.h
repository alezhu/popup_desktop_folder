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
HICON GetShellIcon(const std::wstring& path, bool isDirectory, int requestedSizePx);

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
