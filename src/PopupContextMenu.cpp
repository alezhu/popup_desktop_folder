#include "pch.h"
#include "PopupContextMenu.h"

#include <windows.h>
#include <windowsx.h>
#include <shellapi.h>
#include <shlwapi.h>
#include <shlobj.h>
#include <algorithm>
#include <thread>
#include <vector>

#include "Log.h"

// --- static counter definitions ---

std::atomic<unsigned long long> PopupContextMenu::s_contextMenuStateCounter{ 0 };
std::atomic<unsigned long long> PopupContextMenu::s_cleanMenuTempCounter{ 0 };

// ================================================================
// Public API
// ================================================================

void PopupContextMenu::Initialize(HWND ownerHwnd, const Localization& localization,
	UINT_PTR menuTimerId, ClosePopupFn closePopupFn, ShellExecFn shellExecFn,
	ShowPropertiesFn showPropertiesFn)
{
	m_ownerHwnd = ownerHwnd;
	m_localization = &localization;
	m_menuTimerId = menuTimerId;
	m_closePopupFn = std::move(closePopupFn);
	m_shellExecFn = std::move(shellExecFn);
	m_showPropertiesFn = std::move(showPropertiesFn);
}

bool PopupContextMenu::ShowEntry(int index, const std::wstring& entryPath,
	POINT screenPoint, const Settings& settings, bool isBack)
{
	if (entryPath.empty())
	{
		return false;
	}

	m_contextMenuPath = entryPath;
	m_contextMenuScreenPoint = screenPoint;
	DebugLog(L"ShowEntry index=%d path=%s point=(%d,%d) simple=%d",
		index, entryPath.c_str(), screenPoint.x, screenPoint.y,
		settings.simpleContextMenu ? 1 : 0);

	if (settings.simpleContextMenu)
	{
		ShowCleanContextMenu();
	}
	else
	{
		StartFullContextMenu(true);
	}
	return true;
}

bool PopupContextMenu::ForwardMenuMessage(UINT msg, WPARAM wParam,
	LPARAM lParam, LRESULT& result)
{
	result = 0;
	if (m_cleanContextMenu3 != nullptr)
	{
		return SUCCEEDED(m_cleanContextMenu3->HandleMenuMsg2(msg, wParam, lParam, &result));
	}
	if (m_cleanContextMenu2 != nullptr)
	{
		result = m_cleanContextMenu2->HandleMenuMsg(msg, wParam, lParam);
		return true;
	}
	return false;
}

bool PopupContextMenu::HandleTimerTimeout(HWND ownerHwnd)
{
	if (const auto state = m_menuWorkerState; state && state->tracking.load())
	{
		// The shell menu is already up (the user may be
		// reading it); the completion message will clean up.
		return false;
	}
	DebugLog(L"Context menu worker timeout path=%s", m_contextMenuPath.c_str());
	bool fallbackToSimple = true;
	if (const auto state = m_menuWorkerState)
	{
		fallbackToSimple = state->fallbackToSimpleOnFailure;
		state->aborted.store(true);
		state->invokeCommand = 0;
		if (state->invokeEvent != nullptr)
		{
			SetEvent(state->invokeEvent);
		}
		m_menuWorkerState.reset();
	}
	m_active = false;
	if (fallbackToSimple)
	{
		ShowSimpleContextMenu();
	}
	else if (::IsWindow(ownerHwnd))
	{
		::SetForegroundWindow(ownerHwnd);
		::SetFocus(ownerHwnd);
	}
	return true;
}

LRESULT PopupContextMenu::HandleWorkerMessage(UINT code, unsigned long long messageId)
{
	DebugLog(L"HandleWorkerMessage code=%u id=%llu worker=%llu", code, messageId,
		m_menuWorkerState != nullptr ? m_menuWorkerState->id : 0ull);
	// A completion from an abandoned worker (timeout/destroy) or
	// from the clean menu after its "Full menu" item already
	// started the full menu carries a stale id and must not touch
	// the current menu's state.
	if (!m_menuWorkerState || m_menuWorkerState->id != messageId)
	{
		return 0;
	}
	if (m_menuTimerId != 0)
	{
		::KillTimer(m_ownerHwnd, m_menuTimerId);
	}
	if (code == 4)
	{
		// The worker built the shell menu: track it here, on the
		// thread that owns the popup window.
		const auto state = m_menuWorkerState;
		if (!state || state->aborted.load() || state->menu == nullptr)
		{
			return 0;
		}
		state->tracking.store(true);
		::SetForegroundWindow(m_ownerHwnd);
		const UINT command = TrackPopupMenuEx(state->menu,
			TPM_RIGHTBUTTON | TPM_RETURNCMD,
			state->screenPoint.x, state->screenPoint.y, m_ownerHwnd, nullptr);
		DebugLog(L"Full context menu tracked command=%u cut=%u copy=%u paste=%u",
			command, state->cutCommand, state->copyCommand, state->pasteCommand);
		::PostMessageW(m_ownerHwnd, WM_NULL, 0, 0);
		// Built-in clipboard verbs must not be invoked on the
		// worker thread: its STA historically did not pump
		// messages, so the shell's clipboard update silently
		// produced an empty clipboard. The worker now pumps while
		// populating submenus, but the clipboard data object is
		// still owned by the worker apartment and degraded (lost
		// CFSTR_SHELLIDLIST / Preferred DropEffect) when it exits.
		// Run cut/copy/paste here, on the long-lived UI thread.
		state->invokeCommand = 0;
		const char* interceptVerb = nullptr;
		if (command != 0 && state->cutCommand != 0 &&
			command == state->cutCommand)
		{
			interceptVerb = "cut";
		}
		else if (command != 0 && state->copyCommand != 0 &&
			command == state->copyCommand)
		{
			interceptVerb = "copy";
		}
		else if (command != 0 && state->pasteCommand != 0 &&
			command == state->pasteCommand)
		{
			interceptVerb = "paste";
		}
		if (interceptVerb != nullptr)
		{
			const bool ok = InvokeBuiltinVerbOnUiThread(state->path,
				interceptVerb);
			state->interceptInvoked.store(ok);
			DebugLog(L"Full menu builtin verb intercepted verb=%s ok=%d",
				interceptVerb, ok ? 1 : 0);
		}
		else if (command != 0)
		{
			state->invokeCommand = command;
		}
		if (state->invokeEvent != nullptr)
		{
			SetEvent(state->invokeEvent);
		}
		return 0;
	}
	if (code == 2)
	{
		// Building the shell menu failed (or COM was unavailable).
		const auto state = m_menuWorkerState;
		if (!state)
		{
			return 0;
		}
		const bool fallbackToSimple = state->fallbackToSimpleOnFailure;
		m_menuWorkerState.reset();
		m_active = false;
		if (!::IsWindow(m_ownerHwnd))
		{
			return 0;
		}
		if (fallbackToSimple)
		{
			ShowSimpleContextMenu();
		}
		else
		{
			::SetForegroundWindow(m_ownerHwnd);
			::SetFocus(m_ownerHwnd);
		}
		return 0;
	}
	// 0 = dismissed without a command, 3 = a command was invoked.
	if (!m_menuWorkerState)
	{
		return 0;
	}
	m_menuWorkerState.reset();
	m_active = false;

	if (!::IsWindow(m_ownerHwnd))
	{
		return 0;
	}
	if (code == 3)
	{
		// The verb acted on the entry (open, delete, properties, ...)
		if (m_closePopupFn)
		{
			m_closePopupFn(false);
		}
	}
	else
	{
		::SetForegroundWindow(m_ownerHwnd);
		::SetFocus(m_ownerHwnd);
	}
	return 0;
}

void PopupContextMenu::DestroyCleanup()
{
	if (const auto state = m_menuWorkerState)
	{
		state->aborted.store(true);
		state->invokeCommand = 0;
		if (state->invokeEvent != nullptr)
		{
			SetEvent(state->invokeEvent);
		}
		m_menuWorkerState.reset();
	}
	m_active = false;
	m_cleanContextMenu = nullptr;
	m_cleanContextMenu2 = nullptr;
	m_cleanContextMenu3 = nullptr;
	CleanupCleanMenuKeys();
	// The owning window is gone; never keep a stale HWND around for
	// the next popup incarnation (PopupWindow re-sets it via
	// SetOwnerHwnd() after recreating the window).
	m_ownerHwnd = nullptr;
}

int PopupContextMenu::ShowKeyboardContextMenu(
	const std::vector<std::wstring>& entryPaths,
	int selectedIndex, int hoverIndex)
{
	if (m_active || m_menuWorkerState || entryPaths.empty())
	{
		return -1;
	}
	int index = selectedIndex >= 0 ? selectedIndex : hoverIndex;
	if (index < 0 || index >= static_cast<int>(entryPaths.size()))
	{
		index = 0;
	}
	if (index < 0 || index >= static_cast<int>(entryPaths.size()))
	{
		return -1;
	}

	m_lastKeyboardMenuTick = GetTickCount64();

	// Use a simple tile approximation for the screen point
	// (the caller will recalculate the exact tile rect).
	return index;
}

// ================================================================
// Private menu implementations
// ================================================================

void PopupContextMenu::ShowCleanContextMenu()
{
	if (!::IsWindow(m_ownerHwnd) || m_active || m_menuWorkerState ||
		m_contextMenuPath.empty())
	{
		return;
	}

	CComPtr<IContextMenu> contextMenu;
	std::vector<HKEY> cleanKeys;
	std::wstring cleanTempSubKey;
	if (!CreateCleanContextMenuForPath(m_ownerHwnd, m_contextMenuPath, contextMenu,
		cleanKeys, cleanTempSubKey))
	{
		for (HKEY key : cleanKeys)
		{
			if (key != nullptr)
			{
				RegCloseKey(key);
			}
		}
		if (!cleanTempSubKey.empty())
		{
			RegDeleteTreeW(HKEY_CURRENT_USER, cleanTempSubKey.c_str());
		}
		ShowSimpleContextMenu();
		return;
	}

	HMENU menu = CreatePopupMenu();
	bool built = menu != nullptr &&
		SUCCEEDED(contextMenu->QueryContextMenu(menu, 0, kContextMenuIdFirst,
			kContextMenuIdLast, CMF_NORMAL));
	// The aKeys-built default menu adds the built-in cut/copy/
	// paste items, but invoking them on this object silently
	// no-ops (the shell's data-object path is only wired up for
	// menus built from the real association info). Remember their
	// command ids so they can be intercepted below and invoked on
	// a fresh full object instead.
	struct VerbCommand
	{
		const char* verbNarrow;
		const wchar_t* verbWide;
		UINT command = 0;
	};
	VerbCommand interceptVerbs[] = {
		{ "cut", L"cut", 0 },
		{ "copy", L"copy", 0 },
		{ "paste", L"paste", 0 },
	};
	if (built)
	{
		for (auto& entry : interceptVerbs)
		{
			TryGetBuiltinVerbCommand(menu, contextMenu, entry.verbWide,
				kContextMenuIdFirst, kContextMenuIdLast, entry.command);
		}
		AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
		AppendMenuW(menu, MF_STRING, kFullMenuCommandId,
			Loc().Get(L"popup.full_menu").c_str());
	}
	if (!built)
	{
		if (menu != nullptr)
		{
			DestroyMenu(menu);
		}
		for (HKEY key : cleanKeys)
		{
			if (key != nullptr)
			{
				RegCloseKey(key);
			}
		}
		if (!cleanTempSubKey.empty())
		{
			RegDeleteTreeW(HKEY_CURRENT_USER, cleanTempSubKey.c_str());
		}
		ShowSimpleContextMenu();
		return;
	}

	m_cleanContextMenu = contextMenu;
	contextMenu->QueryInterface(IID_PPV_ARGS(&m_cleanContextMenu3));
	if (m_cleanContextMenu3 == nullptr)
	{
		contextMenu->QueryInterface(IID_PPV_ARGS(&m_cleanContextMenu2));
	}
	m_cleanMenuKeys = std::move(cleanKeys);
	m_cleanMenuTempSubKey = std::move(cleanTempSubKey);

	m_active = true;
	DebugLog(L"ShowCleanContextMenu path=%s point=(%d,%d)",
		m_contextMenuPath.c_str(), m_contextMenuScreenPoint.x, m_contextMenuScreenPoint.y);
	::SetForegroundWindow(m_ownerHwnd);
	const UINT command = TrackPopupMenuEx(menu, TPM_RIGHTBUTTON | TPM_RETURNCMD,
		m_contextMenuScreenPoint.x, m_contextMenuScreenPoint.y, m_ownerHwnd, nullptr);
	DebugLog(L"ShowCleanContextMenu tracked command=%u", command);
	::PostMessageW(m_ownerHwnd, WM_NULL, 0, 0);
	m_active = false;
	m_cleanContextMenu = nullptr;
	m_cleanContextMenu2 = nullptr;
	m_cleanContextMenu3 = nullptr;

	if (!::IsWindow(m_ownerHwnd))
	{
		DestroyMenu(menu);
		CleanupCleanMenuKeys();
		return;
	}
	if (command == kFullMenuCommandId)
	{
		DestroyMenu(menu);
		CleanupCleanMenuKeys();
		StartFullContextMenu(true);
		return;
	}

	bool invoked = false;
	const VerbCommand* intercepted = nullptr;
	for (const auto& entry : interceptVerbs)
	{
		if (entry.command != 0 && command == entry.command)
		{
			intercepted = &entry;
			break;
		}
	}
	if (intercepted != nullptr)
	{
		invoked = InvokeBuiltinVerbOnUiThread(m_contextMenuPath,
			intercepted->verbNarrow);
		DebugLog(L"ShowCleanContextMenu builtin verb intercepted verb=%s ok=%d",
			intercepted->verbNarrow, invoked ? 1 : 0);
	}
	else if (command >= kContextMenuIdFirst && command <= kContextMenuIdLast)
	{
		CMINVOKECOMMANDINFO invokeInfo{};
		invokeInfo.cbSize = sizeof(invokeInfo);
		invokeInfo.fMask = CMIC_MASK_ASYNCOK;
		invokeInfo.hwnd = m_ownerHwnd;
		invokeInfo.lpVerb = MAKEINTRESOURCEA(command - kContextMenuIdFirst);
		invokeInfo.nShow = SW_SHOWNORMAL;
		const HRESULT result = contextMenu->InvokeCommand(&invokeInfo);
		DebugLog(L"ShowCleanContextMenu invoke command=%u hr=0x%lx",
			command, static_cast<long>(result));
		invoked = SUCCEEDED(result);
	}
	DestroyMenu(menu);
	contextMenu = nullptr;
	CleanupCleanMenuKeys();

	if (!::IsWindow(m_ownerHwnd))
	{
		return;
	}
	if (invoked)
	{
		if (m_closePopupFn)
		{
			m_closePopupFn(false);
		}
	}
	else
	{
		::SetForegroundWindow(m_ownerHwnd);
		::SetFocus(m_ownerHwnd);
	}
}

void PopupContextMenu::ShowSimpleContextMenu()
{
	if (!::IsWindow(m_ownerHwnd) || m_contextMenuPath.empty())
	{
		return;
	}
	constexpr UINT kSimpleOpen = 1;
	constexpr UINT kSimpleProperties = 2;
	constexpr UINT kSimpleFullMenu = 3;

	HMENU menu = CreatePopupMenu();
	if (menu == nullptr)
	{
		return;
	}
	AppendMenuW(menu, MF_STRING | MF_DEFAULT, kSimpleOpen, Loc().Get(L"popup.open").c_str());
	AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
	AppendMenuW(menu, MF_STRING, kSimpleProperties, Loc().Get(L"popup.properties").c_str());
	AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
	AppendMenuW(menu, MF_STRING, kSimpleFullMenu, Loc().Get(L"popup.full_menu").c_str());

	m_active = true;
	::SetForegroundWindow(m_ownerHwnd);
	const UINT command = TrackPopupMenuEx(menu, TPM_RIGHTBUTTON | TPM_RETURNCMD,
		m_contextMenuScreenPoint.x, m_contextMenuScreenPoint.y, m_ownerHwnd, nullptr);
	DebugLog(L"ShowSimpleContextMenu command=%u path=%s", command, m_contextMenuPath.c_str());
	::PostMessageW(m_ownerHwnd, WM_NULL, 0, 0);
	DestroyMenu(menu);
	m_active = false;

	if (!::IsWindow(m_ownerHwnd))
	{
		return;
	}
	if (command == kSimpleOpen)
	{
		OpenEntryPath(m_contextMenuPath);
		if (m_closePopupFn)
		{
			m_closePopupFn(false);
		}
	}
	else if (command == kSimpleProperties)
	{
		if (m_showPropertiesFn)
		{
			m_showPropertiesFn(m_contextMenuPath);
		}
		else
		{
			SHObjectProperties(m_ownerHwnd, SHOP_FILEPATH, m_contextMenuPath.c_str(), nullptr);
		}
		if (m_closePopupFn)
		{
			m_closePopupFn(false);
		}
	}
	else if (command == kSimpleFullMenu)
	{
		StartFullContextMenu(false);
	}
	else
	{
		::SetForegroundWindow(m_ownerHwnd);
		::SetFocus(m_ownerHwnd);
	}
}

void PopupContextMenu::CleanupCleanMenuKeys()
{
	for (HKEY key : m_cleanMenuKeys)
	{
		if (key != nullptr)
		{
			RegCloseKey(key);
		}
	}
	m_cleanMenuKeys.clear();
	if (!m_cleanMenuTempSubKey.empty())
	{
		RegDeleteTreeW(HKEY_CURRENT_USER, m_cleanMenuTempSubKey.c_str());
		m_cleanMenuTempSubKey.clear();
	}
}

void PopupContextMenu::StartFullContextMenu(bool fallbackToSimpleOnFailure)
{
	if (!::IsWindow(m_ownerHwnd) || m_active || m_menuWorkerState ||
		m_contextMenuPath.empty())
	{
		return;
	}

	auto state = std::make_shared<MenuWorkerState>();
	state->id = s_contextMenuStateCounter.fetch_add(1) + 1;
	state->ownerHwnd = m_ownerHwnd;
	state->path = m_contextMenuPath;
	state->screenPoint = m_contextMenuScreenPoint;
	state->fallbackToSimpleOnFailure = fallbackToSimpleOnFailure;
	state->invokeEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
	if (state->invokeEvent == nullptr)
	{
		DebugLog(L"StartFullContextMenu CreateEvent failed err=%u", GetLastError());
		if (fallbackToSimpleOnFailure)
		{
			ShowSimpleContextMenu();
		}
		else
		{
			::SetForegroundWindow(m_ownerHwnd);
			::SetFocus(m_ownerHwnd);
		}
		return;
	}

	m_menuWorkerState = state;
	m_active = true;
	DebugLog(L"StartFullContextMenu id=%llu path=%s point=(%d,%d) fallbackSimple=%d",
		state->id, m_contextMenuPath.c_str(),
		m_contextMenuScreenPoint.x, m_contextMenuScreenPoint.y,
		fallbackToSimpleOnFailure ? 1 : 0);
	::SetForegroundWindow(m_ownerHwnd);
	if (m_menuTimerId != 0)
	{
		::SetTimer(m_ownerHwnd, m_menuTimerId, kContextMenuTimeoutMs, nullptr);
	}
	std::thread([state] { MenuWorkerBody(state); }).detach();
}

void PopupContextMenu::OpenEntryPath(const std::wstring& path)
{
	if (m_shellExecFn)
	{
		m_shellExecFn(path);
		return;
	}
	SHELLEXECUTEINFOW executeInfo{};
	executeInfo.cbSize = sizeof(executeInfo);
	executeInfo.fMask = SEE_MASK_NOASYNC;
	executeInfo.hwnd = m_ownerHwnd;
	executeInfo.lpVerb = L"open";
	executeInfo.lpFile = path.c_str();
	executeInfo.nShow = SW_SHOWNORMAL;
	ShellExecuteExW(&executeInfo);
}

// ================================================================
// Static helpers
// ================================================================

bool PopupContextMenu::CreateContextMenuForPath(HWND owner,
	const std::wstring& path, CComPtr<IContextMenu>& contextMenu)
{
	contextMenu = nullptr;

	CComPtr<IShellFolder> desktopFolder;
	if (FAILED(SHGetDesktopFolder(&desktopFolder)) || desktopFolder == nullptr)
	{
		return false;
	}

	CoTaskMemPidl absolutePidl;
	if (FAILED(SHParseDisplayName(path.c_str(), nullptr, &absolutePidl.pidl, 0, nullptr)) ||
		absolutePidl.pidl == nullptr)
	{
		return false;
	}

	LPCITEMIDLIST child = reinterpret_cast<LPCITEMIDLIST>(ILFindLastID(absolutePidl.pidl));
	CoTaskMemPidl parentPidl;
	if (child != nullptr)
	{
		parentPidl.pidl = ILCloneFull(absolutePidl.pidl);
		if (parentPidl.pidl != nullptr &&
			ILRemoveLastID(reinterpret_cast<PUIDLIST_RELATIVE>(parentPidl.pidl)) == FALSE)
		{
			CoTaskMemFree(parentPidl.pidl);
			parentPidl.pidl = nullptr;
		}
	}
	if (child == nullptr || parentPidl.pidl == nullptr)
	{
		return false;
	}

	CComPtr<IShellFolder> parentFolder;
	HRESULT result = desktopFolder->BindToObject(parentPidl.pidl, nullptr, IID_PPV_ARGS(&parentFolder));
	if (FAILED(result) || parentFolder == nullptr)
	{
		return false;
	}

	result = parentFolder->GetUIObjectOf(owner, 1, &child, IID_IContextMenu, nullptr,
		reinterpret_cast<void**>(&contextMenu));
	return SUCCEEDED(result) && contextMenu != nullptr;
}

bool PopupContextMenu::CreateCleanContextMenuForPath(HWND owner,
	const std::wstring& path, CComPtr<IContextMenu>& contextMenu,
	std::vector<HKEY>& cleanKeys, std::wstring& tempSubKey)
{
	contextMenu = nullptr;
	cleanKeys.clear();
	tempSubKey.clear();

	CoTaskMemPidl absolutePidl;
	if (FAILED(SHParseDisplayName(path.c_str(), nullptr, &absolutePidl.pidl, 0, nullptr)) ||
		absolutePidl.pidl == nullptr)
	{
		return false;
	}

	CComPtr<IShellFolder> parentFolder;
	PCUITEMID_CHILD child = nullptr;
	if (FAILED(SHBindToParent(absolutePidl.pidl, IID_PPV_ARGS(&parentFolder), &child)) ||
		parentFolder == nullptr || child == nullptr)
	{
		return false;
	}

	const std::wstring ext = PathFindExtensionW(path.c_str());
	const bool isDirectory =
		(GetFileAttributesW(path.c_str()) & FILE_ATTRIBUTE_DIRECTORY) != 0;

	std::vector<std::wstring> classNames;
	const auto addClass = [&classNames](const std::wstring& name)
	{
		if (!name.empty() &&
			std::find(classNames.begin(), classNames.end(), name) == classNames.end())
		{
			classNames.push_back(name);
		}
	};
	if (!ext.empty())
	{
		WCHAR progId[512] = {};
		DWORD progIdSize = sizeof(progId);
		if (RegGetValueW(HKEY_CLASSES_ROOT, ext.c_str(), nullptr, RRF_RT_REG_SZ, nullptr,
			progId, &progIdSize) == ERROR_SUCCESS && progId[0] != L'\0')
		{
			addClass(progId);
		}
		addClass(ext);
		addClass(L"SystemFileAssociations\\" + ext);
	}
	addClass(L"*");
	addClass(L"AllFilesystemObjects");
	if (isDirectory)
	{
		addClass(L"Directory");
		addClass(L"Folder");
	}

	const unsigned long long tempNo = s_cleanMenuTempCounter.fetch_add(1) + 1;
	tempSubKey = L"Software\\Classes\\PopupDesktopFoldersClean\\" + std::to_wstring(tempNo);
	std::vector<std::pair<std::wstring, HKEY>> keysByClass;
	for (size_t i = 0; i < classNames.size(); ++i)
	{
		HKEY tempKey = nullptr;
		if (TryCopyCleanClassShell(classNames[i],
			tempSubKey + L"\\" + std::to_wstring(i), tempKey) && tempKey != nullptr)
		{
			cleanKeys.push_back(tempKey);
			keysByClass.push_back({ classNames[i], tempKey });
		}
	}
	if (cleanKeys.empty())
	{
		tempSubKey.clear();
	}
	// SendTo and Open With are Microsoft's own shellex handlers,
	// not third-party extensions; the clean menu is meant to match
	// Explorer's standard menu, so copy just those two (CLSID-
	// checked) into the temp keys. Without them the clean menu
	// has no "Send to" / "Open with" submenu at all.
	for (const auto& entry : keysByClass)
	{
		if (entry.first == L"AllFilesystemObjects")
		{
			AddAllowlistedShellexHandler(entry.second,
				L"AllFilesystemObjects", L"SendTo",
				L"{7BA4C740-9E81-11CF-99D3-00AA004AE837}");
		}
		else if (entry.first == L"*")
		{
			AddAllowlistedShellexHandler(entry.second, L"*",
				L"Open With",
				L"{09799AFB-AD67-11d1-ABCD-00C04FC30936}");
		}
	}

	DEFCONTEXTMENU defContextMenu{};
	defContextMenu.hwnd = owner;
	defContextMenu.pcmcb = nullptr;
	defContextMenu.pidlFolder = nullptr;
	defContextMenu.psf = parentFolder;
	defContextMenu.cidl = 1;
	defContextMenu.apidl = &child;
	defContextMenu.punkAssociationInfo = nullptr;
	defContextMenu.cKeys = static_cast<UINT>(cleanKeys.size());
	defContextMenu.aKeys = cleanKeys.empty() ? nullptr : cleanKeys.data();

	const HRESULT result = SHCreateDefaultContextMenu(&defContextMenu, IID_IContextMenu,
		reinterpret_cast<void**>(&contextMenu));
	return SUCCEEDED(result) && contextMenu != nullptr;
}

void PopupContextMenu::CopyRegistrySubtreeRecursive(HKEY srcKey, HKEY dstKey)
{
	DWORD valueCount = 0;
	if (RegQueryInfoKeyW(srcKey, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr,
		&valueCount, nullptr, nullptr, nullptr, nullptr) == ERROR_SUCCESS)
	{
		for (DWORD i = 0; i < valueCount; ++i)
		{
			WCHAR name[512] = {};
			DWORD nameLength = ARRAYSIZE(name);
			DWORD type = 0;
			std::vector<unsigned char> data(8192);
			DWORD dataLength = static_cast<DWORD>(data.size());
			LSTATUS status = RegEnumValueW(srcKey, i, name, &nameLength, nullptr, &type,
				data.data(), &dataLength);
			if (status == ERROR_MORE_DATA)
			{
				data.assign(dataLength, 0);
				nameLength = ARRAYSIZE(name);
				status = RegEnumValueW(srcKey, i, name, &nameLength, nullptr, &type,
					data.data(), &dataLength);
			}
			if (status == ERROR_SUCCESS)
			{
				RegSetValueExW(dstKey, name, 0, type, data.data(), dataLength);
			}
		}
	}

	DWORD subKeyCount = 0;
	if (RegQueryInfoKeyW(srcKey, nullptr, nullptr, nullptr, &subKeyCount, nullptr, nullptr,
		nullptr, nullptr, nullptr, nullptr, nullptr) == ERROR_SUCCESS)
	{
		std::vector<std::wstring> subKeyNames;
		for (DWORD i = 0; i < subKeyCount; ++i)
		{
			WCHAR name[512] = {};
			DWORD nameLength = ARRAYSIZE(name);
			if (RegEnumKeyExW(srcKey, i, name, &nameLength, nullptr, nullptr, nullptr,
				nullptr) == ERROR_SUCCESS)
			{
				subKeyNames.push_back(name);
			}
		}
		for (const std::wstring& subKeyName : subKeyNames)
		{
			HKEY srcSubKey = nullptr;
			HKEY dstSubKey = nullptr;
			if (RegOpenKeyExW(srcKey, subKeyName.c_str(), 0, KEY_READ, &srcSubKey) != ERROR_SUCCESS ||
				RegCreateKeyExW(dstKey, subKeyName.c_str(), 0, nullptr, 0,
					KEY_READ | KEY_WRITE, nullptr, &dstSubKey, nullptr) != ERROR_SUCCESS)
			{
				if (srcSubKey != nullptr)
				{
					RegCloseKey(srcSubKey);
				}
				continue;
			}
			CopyRegistrySubtreeRecursive(srcSubKey, dstSubKey);
			RegCloseKey(srcSubKey);
			RegCloseKey(dstSubKey);
		}
	}
}

bool PopupContextMenu::TryCopyCleanClassShell(const std::wstring& className,
	const std::wstring& tempClassSubKey, HKEY& tempClassKeyOut)
{
	tempClassKeyOut = nullptr;

	HKEY srcClass = nullptr;
	if (RegOpenKeyExW(HKEY_CLASSES_ROOT, className.c_str(), 0, KEY_READ, &srcClass) != ERROR_SUCCESS)
	{
		return false;
	}
	HKEY srcShell = nullptr;
	const bool hasShell = RegOpenKeyExW(srcClass, L"shell", 0, KEY_READ, &srcShell) == ERROR_SUCCESS;
	if (srcShell != nullptr)
	{
		RegCloseKey(srcShell);
	}
	if (!hasShell)
	{
		RegCloseKey(srcClass);
		return false;
	}

	HKEY dstClass = nullptr;
	if (RegCreateKeyExW(HKEY_CURRENT_USER, tempClassSubKey.c_str(), 0, nullptr, 0,
		KEY_READ | KEY_WRITE, nullptr, &dstClass, nullptr) != ERROR_SUCCESS)
	{
		RegCloseKey(srcClass);
		return false;
	}
	HKEY dstShell = nullptr;
	LSTATUS copyStatus = ERROR_INVALID_PARAMETER;
	if (RegCreateKeyExW(dstClass, L"shell", 0, nullptr, 0,
		KEY_READ | KEY_WRITE, nullptr, &dstShell, nullptr) == ERROR_SUCCESS)
	{
		HKEY srcShellKey = nullptr;
		if (RegOpenKeyExW(srcClass, L"shell", 0, KEY_READ, &srcShellKey) == ERROR_SUCCESS)
		{
			CopyRegistrySubtreeRecursive(srcShellKey, dstShell);
			RegCloseKey(srcShellKey);
			copyStatus = ERROR_SUCCESS;
		}
		RegCloseKey(dstShell);
	}
	RegCloseKey(srcClass);
	if (copyStatus != ERROR_SUCCESS)
	{
		RegCloseKey(dstClass);
		RegDeleteTreeW(HKEY_CURRENT_USER, tempClassSubKey.c_str());
		return false;
	}
	tempClassKeyOut = dstClass;
	return true;
}

void PopupContextMenu::AddAllowlistedShellexHandler(HKEY tempClassKey,
	const wchar_t* srcClass, const wchar_t* handlerName,
	const wchar_t* expectedClsid)
{
	if (tempClassKey == nullptr)
	{
		return;
	}
	const std::wstring srcSubKey = std::wstring(srcClass) +
		L"\\ShellEx\\ContextMenuHandlers\\" + handlerName;
	HKEY srcKey = nullptr;
	if (RegOpenKeyExW(HKEY_CLASSES_ROOT, srcSubKey.c_str(), 0, KEY_READ,
		&srcKey) != ERROR_SUCCESS)
	{
		return;
	}
	WCHAR clsid[128] = {};
	DWORD clsidSize = sizeof(clsid);
	DWORD type = 0;
	const LSTATUS readStatus = RegQueryValueExW(srcKey, nullptr, nullptr,
		&type, reinterpret_cast<LPBYTE>(clsid), &clsidSize);
	RegCloseKey(srcKey);
	if (readStatus != ERROR_SUCCESS || type != REG_SZ ||
		_wcsicmp(clsid, expectedClsid) != 0)
	{
		DebugLog(L"AddAllowlistedShellexHandler skipped class=%s handler=%s clsid=%s",
			srcClass, handlerName, clsid);
		return;
	}
	HKEY dstKey = nullptr;
	const std::wstring dstSubKey = std::wstring(L"ShellEx\\ContextMenuHandlers\\") +
		handlerName;
	if (RegCreateKeyExW(tempClassKey, dstSubKey.c_str(), 0, nullptr, 0,
		KEY_READ | KEY_WRITE, nullptr, &dstKey, nullptr) != ERROR_SUCCESS)
	{
		return;
	}
	RegSetValueExW(dstKey, nullptr, 0, type,
		reinterpret_cast<const BYTE*>(clsid), clsidSize);
	RegCloseKey(dstKey);
	DebugLog(L"AddAllowlistedShellexHandler class=%s handler=%s clsid=%s",
		srcClass, handlerName, clsid);
}

bool PopupContextMenu::TryGetBuiltinVerbCommand(HMENU menu,
	IContextMenu* contextMenu, const wchar_t* verbWide, UINT idFirst,
	UINT idLast, UINT& commandOut)
{
	commandOut = 0;
	if (menu == nullptr || contextMenu == nullptr)
	{
		return false;
	}
	const int count = GetMenuItemCount(menu);
	for (int i = 0; i < count; ++i)
	{
		const UINT id = GetMenuItemID(menu, static_cast<UINT>(i));
		if (id < idFirst || id > idLast)
		{
			continue;
		}
		WCHAR verb[256] = {};
		if (FAILED(contextMenu->GetCommandString(id - idFirst, GCS_VERBW,
			nullptr, reinterpret_cast<LPSTR>(verb), ARRAYSIZE(verb))))
		{
			continue;
		}
		if (_wcsicmp(verb, verbWide) == 0)
		{
			commandOut = id;
			return true;
		}
	}
	return false;
}

void PopupContextMenu::CollectSubmenus(HMENU menu,
	std::vector<std::pair<HMENU, WORD>>& out, int depth)
{
	if (menu == nullptr || depth > 3)
	{
		return;
	}
	const int count = GetMenuItemCount(menu);
	for (int i = 0; i < count; ++i)
	{
		HMENU subMenu = GetSubMenu(menu, i);
		if (subMenu != nullptr)
		{
			out.push_back({ subMenu, static_cast<WORD>(i) });
			CollectSubmenus(subMenu, out, depth + 1);
		}
	}
}

bool PopupContextMenu::InvokeBuiltinVerbOnUiThread(const std::wstring& path,
	const char* verb)
{
	CComPtr<IContextMenu> freshMenu;
	if (!CreateContextMenuForPath(m_ownerHwnd, path, freshMenu))
	{
		DebugLog(L"InvokeBuiltinVerbOnUiThread create failed verb=%s path=%s",
			verb, path.c_str());
		return false;
	}
	// A fresh object that never went through QueryContextMenu
	// maps the verb by name itself, but its clipboard path needs
	// OLE initialized on this thread (CoInitializeEx alone on the
	// UI thread is not enough). Initialize once per thread and
	// deliberately do not OleUninitialize afterwards: pairing it
	// right after the invoke tears down the OLE clipboard window
	// that owns the just-set clipboard data object, leaving the
	// clipboard with only the Ole Private Data markers and no
	// owner to render CF_HDROP & co. for other processes
	// (live-verified failure mode). The UI thread lives for the
	// process lifetime, so the single extra reference is benign.
	thread_local bool oleInitialized = false;
	HRESULT oleResult = S_OK;
	if (!oleInitialized)
	{
		oleResult = OleInitialize(nullptr);
		oleInitialized = SUCCEEDED(oleResult);
	}
	CMINVOKECOMMANDINFO invokeInfo{};
	invokeInfo.cbSize = sizeof(invokeInfo);
	invokeInfo.fMask = CMIC_MASK_ASYNCOK;
	invokeInfo.hwnd = m_ownerHwnd;
	invokeInfo.lpVerb = verb;
	invokeInfo.nShow = SW_SHOWNORMAL;
	const HRESULT result = freshMenu->InvokeCommand(&invokeInfo);
	DebugLog(L"InvokeBuiltinVerbOnUiThread verb=%s hr=0x%lx oleHr=0x%lx path=%s",
		verb, static_cast<long>(result), static_cast<long>(oleResult),
		path.c_str());
	return SUCCEEDED(result);
}

void PopupContextMenu::MenuWorkerBody(std::shared_ptr<MenuWorkerState> state)
{
	const auto postMenuMessage = [&state](UINT code)
	{
		::PostMessageW(state->ownerHwnd, WM_APP + 2, code,
			static_cast<LPARAM>(state->id));
	};
	if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)))
	{
		postMenuMessage(2);
		return;
	}
	// Force creation of this thread's message queue so the pump
	// below (and incoming cross-apartment COM calls) can run
	// even if no window message has arrived yet.
	{
		MSG createMessage{};
		::PeekMessageW(&createMessage, nullptr, 0, 0, PM_NOREMOVE);
	}

	CComPtr<IContextMenu> contextMenu;
	HMENU popupMenu = nullptr;
	bool ok = CreateContextMenuForPath(state->ownerHwnd, state->path, contextMenu);
	if (ok)
	{
		popupMenu = CreatePopupMenu();
		ok = popupMenu != nullptr &&
			SUCCEEDED(contextMenu->QueryContextMenu(popupMenu, 0,
				kContextMenuIdFirst, kContextMenuIdLast, CMF_NORMAL));
	}
	if (!ok || state->aborted.load())
	{
		if (popupMenu != nullptr)
		{
			DestroyMenu(popupMenu);
		}
		if (!state->aborted.load())
		{
			postMenuMessage(2);
		}
		CoUninitialize();
		return;
	}

	// Resolve the built-in clipboard verb commands so the UI
	// thread can intercept cut/copy/paste after tracking (see
	// HandleWorkerMessage) instead of invoking them here.
	TryGetBuiltinVerbCommand(popupMenu, contextMenu, L"cut",
		kContextMenuIdFirst, kContextMenuIdLast, state->cutCommand);
	TryGetBuiltinVerbCommand(popupMenu, contextMenu, L"copy",
		kContextMenuIdFirst, kContextMenuIdLast, state->copyCommand);
	TryGetBuiltinVerbCommand(popupMenu, contextMenu, L"paste",
		kContextMenuIdFirst, kContextMenuIdLast, state->pasteCommand);

	// Pre-trigger the dynamic submenus (Send to, Open with,
	// sharing, ...). Their handlers populate asynchronously on
	// WM_INITMENUPOPUP — SendTo enumerates the SendTo folder on
	// a background task and marshals back into this apartment —
	// so triggering them here and then pumping (below) while the
	// UI thread tracks the menu fills them in the background,
	// exactly like Explorer filling them on hover. Handlers for
	// already-populated submenus ignore the message, so calling
	// it for every submenu is a no-op for those. The UI thread
	// deliberately does not forward WM_INITMENUPOPUP: the menu
	// object lives on this thread, and a cross-thread call from
	// the UI modal loop would need this pump anyway.
	{
		CComPtr<IContextMenu2> contextMenu2;
		CComPtr<IContextMenu3> contextMenu3;
		contextMenu->QueryInterface(IID_PPV_ARGS(&contextMenu2));
		if (contextMenu2 == nullptr)
		{
			contextMenu->QueryInterface(IID_PPV_ARGS(&contextMenu3));
		}
		std::vector<std::pair<HMENU, WORD>> submenus;
		CollectSubmenus(popupMenu, submenus, 0);
		for (const auto& entry : submenus)
		{
			if (contextMenu2 != nullptr)
			{
				contextMenu2->HandleMenuMsg(WM_INITMENUPOPUP,
					reinterpret_cast<WPARAM>(entry.first),
					MAKELPARAM(entry.second, 0));
			}
			else if (contextMenu3 != nullptr)
			{
				LRESULT messageResult = 0;
				contextMenu3->HandleMenuMsg2(WM_INITMENUPOPUP,
					reinterpret_cast<WPARAM>(entry.first),
					MAKELPARAM(entry.second, 0), &messageResult);
			}
		}
		DebugLog(L"MenuWorkerBody pre-triggered submenus count=%zu",
			submenus.size());
	}

	state->menu = popupMenu;
	state->contextMenu = contextMenu;
	if (!::PostMessageW(state->ownerHwnd, WM_APP + 2, 4,
		static_cast<LPARAM>(state->id)))
	{
		DestroyMenu(popupMenu);
		state->menu = nullptr;
		state->contextMenu = nullptr;
		contextMenu = nullptr;
		CoUninitialize();
		return;
	}

	// Pump this STA instead of blocking in WaitForSingleObject:
	// asynchronous submenu population (and any other incoming
	// cross-apartment COM call) marshals back into this thread
	// and needs a message loop to make progress, while the UI
	// thread tracks the menu and finally signals invokeEvent.
	bool invoked = false;
	bool quit = false;
	while (!quit && !state->aborted.load())
	{
		const DWORD waitResult = MsgWaitForMultipleObjects(1,
			&state->invokeEvent, FALSE, INFINITE, QS_ALLINPUT);
		if (waitResult == WAIT_OBJECT_0)
		{
			const UINT command = state->invokeCommand;
			if (!state->aborted.load() &&
				command >= kContextMenuIdFirst &&
				command <= kContextMenuIdLast)
			{
				CMINVOKECOMMANDINFO invokeInfo{};
				invokeInfo.cbSize = sizeof(invokeInfo);
				invokeInfo.fMask = CMIC_MASK_ASYNCOK;
				invokeInfo.hwnd = state->ownerHwnd;
				invokeInfo.lpVerb = MAKEINTRESOURCEA(
					command - kContextMenuIdFirst);
				invokeInfo.nShow = SW_SHOWNORMAL;
				const HRESULT result = contextMenu->InvokeCommand(&invokeInfo);
				DebugLog(L"MenuWorkerBody invoke command=%u hr=0x%lx",
					command, static_cast<long>(result));
				invoked = SUCCEEDED(result);
			}
			quit = true;
		}
		else if (waitResult == WAIT_OBJECT_0 + 1)
		{
			MSG threadMessage{};
			while (::PeekMessageW(&threadMessage, nullptr, 0, 0, PM_REMOVE))
			{
				if (threadMessage.message == WM_QUIT)
				{
					quit = true;
					break;
				}
				TranslateMessage(&threadMessage);
				DispatchMessageW(&threadMessage);
			}
		}
		else
		{
			DebugLog(L"MenuWorkerBody MsgWait failed result=%lu err=%u",
				waitResult, GetLastError());
			break;
		}
	}
	if (state->interceptInvoked.load())
	{
		invoked = true;
	}

	if (!state->aborted.load())
	{
		postMenuMessage(invoked ? 3 : 0);
	}
	DestroyMenu(popupMenu);
	state->menu = nullptr;
	state->contextMenu = nullptr;
	contextMenu = nullptr;
	CoUninitialize();
}
