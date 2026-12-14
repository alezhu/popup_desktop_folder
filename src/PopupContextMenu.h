#pragma once

#include <windows.h>
#include <atlcomcli.h>
#include <shlobj.h>
#include <atomic>
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "AppSettings.h"
#include "Localization.h"

class PopupContextMenu
{
public:
	// Callback signatures
	using ClosePopupFn = std::function<void(bool)>;
	using ShellExecFn = std::function<void(const std::wstring&)>;
	using ShowPropertiesFn = std::function<void(const std::wstring&)>;

	PopupContextMenu() = default;
	~PopupContextMenu() { DestroyCleanup(); }
	PopupContextMenu(const PopupContextMenu&) = delete;
	PopupContextMenu& operator=(const PopupContextMenu&) = delete;
	PopupContextMenu(PopupContextMenu&&) = delete;
	PopupContextMenu& operator=(PopupContextMenu&&) = delete;

	// Must be called before any Show*() to set the localization
	// source and the callbacks for closing etc. ownerHwnd may still be
	// null here: PopupWindow calls Initialize() from ShowFolder(),
	// before LoadFolder() creates the window (ATL clears m_hWnd on
	// destroy), so the real owner is refreshed via SetOwnerHwnd()
	// once the window exists and again before every ShowEntry().
	// - menuTimerId: the window's timer slot reserved for the menu
	//   worker timeout (PopupWindow assigns kContextMenuTimerId).
	void Initialize(HWND ownerHwnd, const Localization& localization,
		UINT_PTR menuTimerId, ClosePopupFn closePopupFn, ShellExecFn shellExecFn,
		ShowPropertiesFn showPropertiesFn);

	// Points the menu at the popup's current HWND. Ignores null so a
	// not-yet-created (or already destroyed) window handle can never
	// overwrite a valid owner.
	void SetOwnerHwnd(HWND ownerHwnd)
	{
		if (ownerHwnd != nullptr)
		{
			m_ownerHwnd = ownerHwnd;
		}
	}

	// Shows the context menu for a given entry index.
	// Called from OnContextMenu / OnRButtonDown / keyboard handler.
	// - entryPath: the filesystem path of the entry (or parent for Back).
	// - screenPoint: where to show the menu.
	// - settings: current app settings (for SimpleContextMenu flag).
	// - isBack: whether this is the Back pseudo-entry.
	// Returns true if a menu was shown, false if blocked or invalid.
	bool ShowEntry(int index, const std::wstring& entryPath,
		POINT screenPoint, const Settings& settings, bool isBack);

	// True while a context menu is being built or tracked;
	// PopupWindow uses this in OnActivateApp/OnKillFocus to suppress
	// focus-loss dismissal.
	bool IsActive() const { return m_active; }

	// Tick recorded by ShowKeyboardContextMenu; used by PopupWindow's
	// OnContextMenu to swallow the duplicate WM_CONTEXTMENU.
	ULONGLONG LastKeyboardMenuTick() const { return m_lastKeyboardMenuTick; }
	void ClearKeyboardMenuTick() { m_lastKeyboardMenuTick = 0; }

	// Menu-message forwarding: PopupWindow calls these from its
	// message map entries for WM_INITMENU/WM_INITMENUPOPUP/
	// WM_MEASUREITEM/WM_DRAWITEM/WM_MENUCHAR.
	bool ForwardMenuMessage(UINT msg, WPARAM wParam, LPARAM lParam,
		LRESULT& result);

	// Handles WM_APP+2 (menu worker completion).
	LRESULT HandleWorkerMessage(UINT code, unsigned long long messageId);

	// Handles timer timeout for the context menu worker.
	// Returns true if the timeout was handled (menu worker abandoned).
	bool HandleTimerTimeout(HWND ownerHwnd);

	// Cleanup on PopupWindow::OnDestroy: aborts worker, releases COM pointers,
	// cleans up temp registry keys.
	void DestroyCleanup();

	// Keyboard invocation (Menu key / Shift+F10).
	// Returns the index of the entry the menu was shown for, or -1.
	// Sets m_lastKeyboardMenuTick for duplicate suppression.
	int ShowKeyboardContextMenu(const std::vector<std::wstring>& entryPaths,
		int selectedIndex, int hoverIndex);

private:
	// --- Internal types ---

	struct MenuWorkerState
	{
		unsigned long long id = 0;
		HWND ownerHwnd = nullptr;
		std::wstring path;
		POINT screenPoint = {};
		std::atomic<bool> aborted{ false };
		std::atomic<bool> tracking{ false };
		// Set by the UI thread when it invoked a built-in
		// clipboard verb (cut/copy/paste) itself instead of
		// delegating to the worker (see InvokeBuiltinVerbOnUiThread).
		std::atomic<bool> interceptInvoked{ false };
		HANDLE invokeEvent = nullptr;
		UINT invokeCommand = 0;
		// Top-level command ids of the built-in clipboard verbs,
		// resolved by the worker right after QueryContextMenu
		// (0 = the verb is not present in this menu).
		UINT cutCommand = 0;
		UINT copyCommand = 0;
		UINT pasteCommand = 0;
		HMENU menu = nullptr;
		CComPtr<IContextMenu> contextMenu;
		bool fallbackToSimpleOnFailure = true;

		MenuWorkerState() = default;
		MenuWorkerState(const MenuWorkerState&) = delete;
		MenuWorkerState& operator=(const MenuWorkerState&) = delete;
		~MenuWorkerState()
		{
			if (invokeEvent != nullptr)
			{
				CloseHandle(invokeEvent);
			}
		}
	};

	// --- Static helpers (also used in anonymous namespace helpers) ---

	struct CoTaskMemPidl
	{
		PIDLIST_ABSOLUTE pidl = nullptr;
		CoTaskMemPidl() = default;
		CoTaskMemPidl(const CoTaskMemPidl&) = delete;
		CoTaskMemPidl& operator=(const CoTaskMemPidl&) = delete;
		~CoTaskMemPidl()
		{
			if (pidl != nullptr)
			{
				CoTaskMemFree(pidl);
			}
		}
	};

	static bool CreateContextMenuForPath(HWND owner,
		const std::wstring& path, CComPtr<IContextMenu>& contextMenu);

	static bool CreateCleanContextMenuForPath(HWND owner,
		const std::wstring& path, CComPtr<IContextMenu>& contextMenu,
		std::vector<HKEY>& cleanKeys, std::wstring& tempSubKey);

	static void CopyRegistrySubtreeRecursive(HKEY srcKey, HKEY dstKey);
	static bool TryCopyCleanClassShell(const std::wstring& className,
		const std::wstring& tempClassSubKey, HKEY& tempClassKeyOut);
	// Copies a single allow-listed shellex context-menu handler
	// (Microsoft's own SendTo / Open With) from the real class key
	// into a clean temp class key, but only when its CLSID matches
	// the expected well-known value. The clean menu otherwise loads
	// no shellex handlers; without this, SendTo/OpenWith submenus
	// are missing from the clean menu entirely.
	static void AddAllowlistedShellexHandler(HKEY tempClassKey,
		const wchar_t* srcClass, const wchar_t* handlerName,
		const wchar_t* expectedClsid);
	// Finds the top-level item whose verb (GetCommandString
	// GCS_VERBW) exactly matches verbWide; returns its command id.
	static bool TryGetBuiltinVerbCommand(HMENU menu, IContextMenu* contextMenu,
		const wchar_t* verbWide, UINT idFirst, UINT idLast, UINT& commandOut);
	// Collects (submenu, position-in-parent) pairs for every
	// submenu in the menu tree (snapshot taken before any
	// WM_INITMENUPOPUP forwarding mutates item counts).
	static void CollectSubmenus(HMENU menu,
		std::vector<std::pair<HMENU, WORD>>& out, int depth);

	static void MenuWorkerBody(std::shared_ptr<MenuWorkerState> state);

	// --- Internal methods ---

	void ShowCleanContextMenu();
	void ShowSimpleContextMenu();
	void CleanupCleanMenuKeys();
	void StartFullContextMenu(bool fallbackToSimpleOnFailure);
	void OpenEntryPath(const std::wstring& path);
	// Invokes a built-in clipboard verb ("cut"/"copy"/"paste") on
	// the UI thread through a freshly created full context-menu
	// object (no QueryContextMenu, so no shell-extension handlers
	// load and nothing can hang). The clean menu's object (built
	// with temporary aKeys) silently no-ops these verbs, and the
	// full menu's object lives on the worker STA, where invoking
	// them from a non-pumping thread leaves the clipboard empty;
	// both paths therefore intercept cut/copy/paste here. The verb
	// is passed by name, which the shell maps itself; the call
	// needs OleInitialize on this thread (done once, never paired
	// with OleUninitialize — that would destroy the clipboard
	// owner window right after setting the clipboard).
	bool InvokeBuiltinVerbOnUiThread(const std::wstring& path,
		const char* verb);

	HWND m_ownerHwnd = nullptr;
	const Localization* m_localization = nullptr;
	UINT_PTR m_menuTimerId = 0;

	// Callbacks into PopupWindow
	ClosePopupFn m_closePopupFn;
	ShellExecFn m_shellExecFn;
	ShowPropertiesFn m_showPropertiesFn;

	// Active flag: true while a menu is being built or tracked
	bool m_active = false;

	// Full context menu worker state
	std::shared_ptr<MenuWorkerState> m_menuWorkerState;

	// Clean context menu state
	CComPtr<IContextMenu> m_cleanContextMenu;
	CComPtr<IContextMenu2> m_cleanContextMenu2;
	CComPtr<IContextMenu3> m_cleanContextMenu3;
	std::vector<HKEY> m_cleanMenuKeys;
	std::wstring m_cleanMenuTempSubKey;

	// Shared across all menu flavours
	std::wstring m_contextMenuPath;
	POINT m_contextMenuScreenPoint = {};

	// Keyboard-invocation tick for duplicate suppression
	ULONGLONG m_lastKeyboardMenuTick = 0;

	// Monotonic counters for menu worker state ids and clean-class temp keys
	static std::atomic<unsigned long long> s_contextMenuStateCounter;
	static std::atomic<unsigned long long> s_cleanMenuTempCounter;

	// Command id ranges
	static constexpr UINT kContextMenuIdFirst = 0x1000;
	static constexpr UINT kContextMenuIdLast = 0x7FFF;
	static constexpr UINT kFullMenuCommandId = 0x8000;
	static constexpr UINT kContextMenuTimeoutMs = 3000;

	const Localization& Loc() const
	{
		return m_localization != nullptr ? *m_localization : DefaultLocalization();
	}
};
