#pragma once

#include <windows.h>
#include <cstdint>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

// Resolves desktop list items and answers questions about the
// Explorer desktop view (hit testing, current icon size).
//
// Items are matched to files by their display name against both
// desktop folders (per-user and public). This intentionally passes
// virtual items ("This PC", "Recycle Bin", ...) through untouched:
// they have no matching file on disk.
class DesktopView
{
public:
	DesktopView() = default;
	~DesktopView();

	DesktopView(const DesktopView&) = delete;
	DesktopView& operator=(const DesktopView&) = delete;

	// Fast check usable from the mouse hook: maps a display name to a
	// folder (or to a shortcut, whose target still has to be resolved)
	// using only attribute lookups plus a directory scan fallback.
	enum class QuickKind
	{
		NotFound,
		File,
		Folder,
		Shortcut
	};

	struct QuickResolveResult
	{
		QuickKind kind = QuickKind::NotFound;
		std::wstring path;
	};

	HWND GetListView();
	void InvalidateCache();

	// Returns the desktop item index under a screen point, or -1.
	int HitTest(POINT screenPoint);

	bool GetItemText(int index, std::wstring& text) const;
	bool GetItemRectScreen(int index, RECT& rectScreen) const;
	int GetExplorerIconSizePx() const;

	QuickResolveResult QuickResolveByName(const std::wstring& displayName) const;

	// Resolves the exact desktop list-view item at index through the
	// desktop shell view (IFolderView::Item), on a worker STA thread
	// so outgoing COM works even from the mouse-hook callback (an
	// input-sync call blocks direct out-of-proc COM activation).
	// Unlike the display-name lookup this distinguishes items that
	// share one shown name (for example "SAP.lnk" and the folder "SAP"
	// both displayed as "SAP"). Returns QuickKind::NotFound when the
	// shell view cannot be queried, the query times out, or the item
	// has no filesystem path (virtual items such as "This PC").
	QuickResolveResult ResolveItemByIndex(int index) const;

	// Resolves a shortcut to its target path (expanding environment
	// variables and relative paths). Used by the hook thread to
	// finish a trigger resolution and by the popup for nested
	// folder navigation.
	static bool ResolveShortcutTarget(const std::wstring& shortcutPath, std::wstring& targetPath, bool& targetIsDirectory);

	// True only when the shortcut resolves to a concrete filesystem
	// path that does not exist. Shortcuts whose target cannot be
	// read as a filesystem path at all (shell app links and the
	// like) are not considered broken.
	static bool IsBrokenShortcut(const std::wstring& shortcutPath);

	static std::vector<std::wstring> GetDesktopFolderPaths();

	// Builds the LVITEMW byte image to place in the target (Explorer)
	// process for an LVM_GETITEMTEXTW request.
	//
	// LVITEMW's layout depends on the pointer size of the process
	// that owns the list view: a 64-bit Explorer reads pszText at
	// offset 24 (8-byte pointer, 88-byte struct), a 32-bit one at
	// offset 20 (60-byte struct). Sending our own bitness's struct
	// across WOW64 therefore makes Explorer read a garbage pszText/
	// cchTextMax — this is why the x86 build did nothing on 64-bit
	// Windows (HitTest/GetItemRect were unaffected: LVHITTESTINFO
	// and RECT have identical layouts in both bitnesses). Building
	// the image by explicit offsets also avoids relying on this
	// compiler's alignment of 64-bit fields in a 32-bit process.
	// Exposed static (pure) so tests can pin both layouts.
	// Returns false for an unsupported targetPointerSize (not 4/8).
	static bool BuildRemoteLvItemText(size_t targetPointerSize, int index,
		std::uintptr_t textRemoteAddress, int cchTextMax,
		std::vector<unsigned char>& image);

private:
	HWND FindDesktopListView() const;
	HWND ResolveListView() const;

	// ListView messages that carry pointers (LVHITTESTINFO, LVITEM
	// text buffers, RECT) cannot use caller-process memory: Explorer
	// would dereference addresses that are meaningless in its own
	// address space. A small buffer is therefore allocated inside
	// the Explorer process and reused for every transfer. The
	// buffer and the cached list-view handle are guarded by
	// m_mutex: calls now arrive from the dedicated hook thread
	// (trigger resolution) and from the UI thread (Explorer icon
	// size when the icon preload starts), and the remote buffer
	// must never be used by both at once. Public entry points lock;
	// the private helpers below assume the lock is already held
	// (ReleaseRemoteBuffer locks itself, for the destructor).
	bool EnsureRemoteBuffer(HWND listView) const;
	bool WriteRemoteBuffer(const void* data, SIZE_T size, SIZE_T offset = 0) const;
	bool ReadRemoteBuffer(void* data, SIZE_T size, SIZE_T offset = 0) const;
	void ReleaseRemoteBuffer() const;

	mutable std::recursive_mutex m_mutex;
	mutable HWND m_listView = nullptr;
	mutable HANDLE m_targetProcess = nullptr;
	mutable DWORD m_targetPid = 0;
	mutable void* m_remoteBuffer = nullptr;
	// Pointer size of the target process (4 or 8), detected when the
	// remote buffer is allocated; sizeof(void*) when unknown/same.
	mutable size_t m_targetPointerSize = sizeof(void*);
};
