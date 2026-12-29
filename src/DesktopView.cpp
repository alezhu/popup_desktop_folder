#include "pch.h"
#include "DesktopView.h"
#include "Log.h"

#include <windows.h>
#include <commctrl.h>
#include <exdisp.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <shlguid.h>
#include <shlwapi.h>
#include <atlcomcli.h>
#include <algorithm>
#include <cstring>
#include <cwctype>
#include <memory>
#include <thread>

namespace
{
constexpr DWORD kHitTestTimeoutMs = 75;
constexpr SIZE_T kRemoteBufferSize = 16384;
constexpr SIZE_T kRemoteTextOffset = 8192;
constexpr int kRemoteTextCapacityChars = 1024;

BOOL CALLBACK FindDesktopListViewChildProc(HWND hwnd, LPARAM lParam)
{
	auto* found = reinterpret_cast<HWND*>(lParam);

	WCHAR className[64] = {};
	if (GetClassNameW(hwnd, className, static_cast<int>(ARRAYSIZE(className))) <= 0)
	{
		return TRUE;
	}

	if (wcscmp(className, L"SysListView32") == 0)
	{
		WCHAR parentClass[64] = {};
		const HWND parent = GetParent(hwnd);
		if (parent != nullptr && GetClassNameW(parent, parentClass, static_cast<int>(ARRAYSIZE(parentClass))) > 0 &&
			wcscmp(parentClass, L"SHELLDLL_DefView") == 0)
		{
			*found = hwnd;
			return FALSE;
		}
	}
	return TRUE;
}

BOOL CALLBACK FindDesktopListViewTopProc(HWND hwnd, LPARAM lParam)
{
	auto* found = reinterpret_cast<HWND*>(lParam);
	EnumChildWindows(hwnd, FindDesktopListViewChildProc, lParam);
	return *found == nullptr;
}

LRESULT SendToListView(HWND listView, UINT message, WPARAM wParam, LPARAM lParam)
{
	LRESULT result = 0;
	const LRESULT ok = SendMessageTimeoutW(listView, message, wParam, lParam,
		SMTO_ABORTIFHUNG | SMTO_NOTIMEOUTIFNOTHUNG, kHitTestTimeoutMs, reinterpret_cast<PDWORD_PTR>(&result));
	return ok != 0 ? result : 0;
}

std::wstring Lowercase(std::wstring value)
{
	std::transform(value.begin(), value.end(), value.begin(),
		[](WCHAR ch) { return static_cast<WCHAR>(::towlower(ch)); });
	return value;
}

bool EndsWithNoCase(const std::wstring& value, const WCHAR* suffix)
{
	const size_t suffixLength = wcslen(suffix);
	if (value.size() < suffixLength)
	{
		return false;
	}
	return _wcsicmp(value.c_str() + (value.size() - suffixLength), suffix) == 0;
}

std::wstring StemOf(const std::wstring& name)
{
	const size_t dot = name.rfind(L'.');
	if (dot == std::wstring::npos || dot == 0)
	{
		return name;
	}
	return name.substr(0, dot);
}

DWORD AttributesOf(const std::wstring& path)
{
	return GetFileAttributesW(path.c_str());
}

std::wstring JoinPath(const std::wstring& directory, const std::wstring& name)
{
	std::wstring result = directory;
	if (!result.empty() && result.back() != L'\\' && result.back() != L'/')
	{
		result += L'\\';
	}
	result += name;
	return result;
}

// Higher is better. 0 means "does not match the display name".
int MatchScore(const std::wstring& fileName, const std::wstring& displayName)
{
	if (_wcsicmp(fileName.c_str(), displayName.c_str()) == 0)
	{
		return 100;
	}
	if (EndsWithNoCase(fileName, L".lnk") && _wcsicmp(StemOf(fileName).c_str(), displayName.c_str()) == 0)
	{
		return 90;
	}
	if (_wcsicmp(StemOf(fileName).c_str(), displayName.c_str()) == 0)
	{
		return 50;
	}
	return 0;
}

// Pointer size (4 or 8) of another process, for building remote
// ListView structs in that process's bitness (see
// BuildRemoteLvItemText). Falls back to this process's own pointer
// size when the query API is unavailable or fails (native case).
size_t DeterminePointerSizeForProcess(HANDLE process)
{
	if (process == nullptr)
	{
		return sizeof(void*);
	}
	using IsWow64Process2Fn = BOOL(WINAPI*)(HANDLE, USHORT*, USHORT*);
	const auto isWow64Process2 = reinterpret_cast<IsWow64Process2Fn>(
		GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "IsWow64Process2"));
	if (isWow64Process2 == nullptr)
	{
		return sizeof(void*);
	}
	USHORT processMachine = IMAGE_FILE_MACHINE_UNKNOWN;
	USHORT nativeMachine = IMAGE_FILE_MACHINE_UNKNOWN;
	if (!isWow64Process2(process, &processMachine, &nativeMachine))
	{
		return sizeof(void*);
	}
	// processMachine is IMAGE_FILE_MACHINE_UNKNOWN for a process
	// running natively under its own architecture; then the native
	// machine decides. Everything except I386 uses 8-byte pointers
	// (x64/ARM64).
	const USHORT machine = processMachine != IMAGE_FILE_MACHINE_UNKNOWN
		? processMachine
		: nativeMachine;
	return machine == IMAGE_FILE_MACHINE_I386 ? 4 : 8;
}

struct FoundEntry
{
	std::wstring path;
	std::wstring fileName;
	DWORD attributes = FILE_ATTRIBUTE_NORMAL;
	int score = 0;
};

FoundEntry FindBestEntry(const std::wstring& displayName, const std::vector<std::wstring>& desktopFolders)
{
	FoundEntry best;
	for (const std::wstring& folder : desktopFolders)
	{
		const std::wstring pattern = JoinPath(folder, L"*");
		WIN32_FIND_DATAW data{};
		HANDLE hFind = FindFirstFileW(pattern.c_str(), &data);
		if (hFind == INVALID_HANDLE_VALUE)
		{
			continue;
		}
		do
		{
			if (wcscmp(data.cFileName, L".") == 0 || wcscmp(data.cFileName, L"..") == 0)
			{
				continue;
			}
			if ((data.dwFileAttributes & FILE_ATTRIBUTE_HIDDEN) != 0)
			{
				continue;
			}
			const int score = MatchScore(data.cFileName, displayName);
			if (score > best.score)
			{
				best.score = score;
				best.fileName = data.cFileName;
				best.path = JoinPath(folder, data.cFileName);
				best.attributes = data.dwFileAttributes;
			}
		}
		while (FindNextFileW(hFind, &data));
		FindClose(hFind);
	}
	return best;
}
} // namespace

HWND DesktopView::GetListView()
{
	std::lock_guard<std::recursive_mutex> lock(m_mutex);
	return ResolveListView();
}

void DesktopView::InvalidateCache()
{
	std::lock_guard<std::recursive_mutex> lock(m_mutex);
	m_listView = nullptr;
}

HWND DesktopView::FindDesktopListView() const
{
	const HWND progman = FindWindowW(L"Progman", nullptr);
	if (progman != nullptr)
	{
		const HWND defView = FindWindowExW(progman, nullptr, L"SHELLDLL_DefView", nullptr);
		if (defView != nullptr)
		{
			if (HWND listView = FindWindowExW(defView, nullptr, L"SysListView32", nullptr))
			{
				return listView;
			}
		}
	}

	// Windows 11 hosts the desktop view under a WorkerW top-level
	// window instead of Progman: search every top-level window's
	// children recursively for the desktop SysListView32.
	HWND found = nullptr;
	EnumWindows(FindDesktopListViewTopProc, reinterpret_cast<LPARAM>(&found));
	return found;
}

HWND DesktopView::ResolveListView() const
{
	if (m_listView != nullptr && IsWindow(m_listView))
	{
		WCHAR className[64] = {};
		if (GetClassNameW(m_listView, className, static_cast<int>(ARRAYSIZE(className))) > 0 &&
			wcscmp(className, L"SysListView32") == 0)
		{
			return m_listView;
		}
	}
	m_listView = FindDesktopListView();
	return m_listView;
}

DesktopView::~DesktopView()
{
	ReleaseRemoteBuffer();
}

void DesktopView::ReleaseRemoteBuffer() const
{
	std::lock_guard<std::recursive_mutex> lock(m_mutex);
	if (m_remoteBuffer != nullptr && m_targetProcess != nullptr)
	{
		VirtualFreeEx(m_targetProcess, m_remoteBuffer, 0, MEM_RELEASE);
	}
	if (m_targetProcess != nullptr)
	{
		CloseHandle(m_targetProcess);
	}
	m_remoteBuffer = nullptr;
	m_targetProcess = nullptr;
	m_targetPid = 0;
	m_targetPointerSize = sizeof(void*);
}

bool DesktopView::EnsureRemoteBuffer(HWND listView) const
{
	DWORD pid = 0;
	if (listView == nullptr || GetWindowThreadProcessId(listView, &pid) == 0 || pid == 0)
	{
		return false;
	}
	if (m_remoteBuffer != nullptr && m_targetProcess != nullptr && pid == m_targetPid)
	{
		return true;
	}

	ReleaseRemoteBuffer();

	m_targetProcess = OpenProcess(
		PROCESS_VM_OPERATION | PROCESS_VM_READ | PROCESS_VM_WRITE | PROCESS_QUERY_INFORMATION,
		FALSE, pid);
	if (m_targetProcess == nullptr)
	{
		DebugLog(L"EnsureRemoteBuffer OpenProcess pid=%u err=%u", pid, GetLastError());
		return false;
	}
	m_targetPid = pid;
	m_targetPointerSize = DeterminePointerSizeForProcess(m_targetProcess);
	if (m_targetPointerSize != sizeof(void*))
	{
		DebugLog(L"EnsureRemoteBuffer cross-bitness pid=%u targetPtrSize=%u ourPtrSize=%u",
			pid, static_cast<unsigned>(m_targetPointerSize),
			static_cast<unsigned>(sizeof(void*)));
	}
	m_remoteBuffer = VirtualAllocEx(m_targetProcess, nullptr, kRemoteBufferSize,
		MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
	if (m_remoteBuffer == nullptr)
	{
		DebugLog(L"EnsureRemoteBuffer VirtualAllocEx pid=%u err=%u", pid, GetLastError());
		ReleaseRemoteBuffer();
		return false;
	}
	return true;
}

bool DesktopView::WriteRemoteBuffer(const void* data, SIZE_T size, SIZE_T offset) const
{
	if (m_targetProcess == nullptr || m_remoteBuffer == nullptr ||
		offset > kRemoteBufferSize || size > kRemoteBufferSize - offset)
	{
		return false;
	}
	const BYTE* remoteAddress = static_cast<const BYTE*>(m_remoteBuffer) + offset;
	SIZE_T written = 0;
	return WriteProcessMemory(m_targetProcess, const_cast<BYTE*>(remoteAddress), data, size, &written) != FALSE &&
		written == size;
}

bool DesktopView::ReadRemoteBuffer(void* data, SIZE_T size, SIZE_T offset) const
{
	if (m_targetProcess == nullptr || m_remoteBuffer == nullptr ||
		offset > kRemoteBufferSize || size > kRemoteBufferSize - offset)
	{
		return false;
	}
	const BYTE* remoteAddress = static_cast<const BYTE*>(m_remoteBuffer) + offset;
	SIZE_T read = 0;
	return ReadProcessMemory(m_targetProcess, remoteAddress, data, size, &read) != FALSE &&
		read == size;
}

int DesktopView::HitTest(POINT screenPoint)
{
	std::lock_guard<std::recursive_mutex> lock(m_mutex);
	const HWND listView = ResolveListView();
	if (listView == nullptr)
	{
		return -1;
	}

	POINT clientPoint = screenPoint;
	if (!ScreenToClient(listView, &clientPoint))
	{
		return -1;
	}

	// The same screen coordinates may belong to a maximized window
	// covering the desktop. Only clicks that really land on the
	// desktop list view (or a child of it) count as desktop clicks.
	const HWND windowAtPoint = WindowFromPoint(screenPoint);
	WCHAR windowClass[64] = {};
	if (windowAtPoint != nullptr)
	{
		GetClassNameW(windowAtPoint, windowClass, static_cast<int>(ARRAYSIZE(windowClass)));
	}
	DebugLog(L"HitTest point=(%d,%d) windowAtPoint=%p class=%s listView=%p", screenPoint.x, screenPoint.y,
		reinterpret_cast<void*>(windowAtPoint), windowClass, reinterpret_cast<void*>(listView));
	if (windowAtPoint == nullptr ||
		(windowAtPoint != listView && !IsChild(listView, windowAtPoint)))
	{
		return -1;
	}

	LVHITTESTINFO hit{};
	hit.pt = clientPoint;
	if (!EnsureRemoteBuffer(listView) || !WriteRemoteBuffer(&hit, sizeof(hit)))
	{
		DebugLog(L"HitTest remote buffer unavailable");
		return -1;
	}
	const LRESULT index = SendToListView(listView, LVM_HITTEST, 0,
		reinterpret_cast<LPARAM>(m_remoteBuffer));
	LVHITTESTINFO hitBack{};
	if (!ReadRemoteBuffer(&hitBack, sizeof(hitBack)))
	{
		DebugLog(L"HitTest readback failed");
		return -1;
	}
	DebugLog(L"HitTest result index=%d flags=%u iItem=%d client=(%d,%d)", static_cast<int>(index), hitBack.flags, hitBack.iItem, clientPoint.x, clientPoint.y);
	if (index < 0 || (hitBack.flags & LVHT_ONITEM) == 0)
	{
		return -1;
	}
	return hitBack.iItem >= 0 ? hitBack.iItem : static_cast<int>(index);
}

bool DesktopView::BuildRemoteLvItemText(size_t targetPointerSize, int index,
	std::uintptr_t textRemoteAddress, int cchTextMax,
	std::vector<unsigned char>& image)
{
	// LVITEMW offsets that differ by target bitness (tagLVITEMW in
	// CommCtrl.h): mask/iItem agree in both, but pszText sits at 20
	// with a 4-byte pointer in a 32-bit process and at 24 with an
	// 8-byte pointer in a 64-bit one (cchTextMax follows it at
	// 24/32). Struct sizes are 60/88 including the trailing
	// group/column fields, which GETITEMTEXT does not read but
	// which we zero-fill anyway so Explorer never sees stale bytes.
	struct Layout
	{
		size_t structSize;
		size_t pszTextOffset;
		size_t cchTextMaxOffset;
	};
	Layout layout{};
	if (targetPointerSize == 8)
	{
		layout = { 88, 24, 32 };
	}
	else if (targetPointerSize == 4)
	{
		layout = { 60, 20, 24 };
	}
	else
	{
		image.clear();
		return false;
	}

	image.assign(layout.structSize, 0);
	const UINT mask = LVIF_TEXT;
	const int itemIndex = index;
	const int capacity = cchTextMax;
	std::memcpy(image.data() + 0, &mask, sizeof(mask));
	std::memcpy(image.data() + 4, &itemIndex, sizeof(itemIndex));
	if (targetPointerSize == 8)
	{
		const uint64_t textPointer = static_cast<uint64_t>(textRemoteAddress);
		std::memcpy(image.data() + layout.pszTextOffset, &textPointer, sizeof(textPointer));
	}
	else
	{
		const uint32_t textPointer = static_cast<uint32_t>(textRemoteAddress);
		std::memcpy(image.data() + layout.pszTextOffset, &textPointer, sizeof(textPointer));
	}
	std::memcpy(image.data() + layout.cchTextMaxOffset, &capacity, sizeof(capacity));
	return true;
}

bool DesktopView::GetItemText(int index, std::wstring& text) const
{
	std::lock_guard<std::recursive_mutex> lock(m_mutex);
	const HWND listView = ResolveListView();
	if (listView == nullptr || index < 0)
	{
		return false;
	}

	if (!EnsureRemoteBuffer(listView))
	{
		return false;
	}

	// Zero the remote text area, then point LVITEM.pszText at it.
	// One 2 KB write instead of 32 small ones: each
	// WriteProcessMemory is a cross-process syscall on the hook
	// thread, directly delaying mouse input delivery.
	constexpr BYTE zeros[kRemoteTextCapacityChars * sizeof(WCHAR)] = {};
	if (!WriteRemoteBuffer(zeros, sizeof(zeros), kRemoteTextOffset))
	{
		return false;
	}

	// Build LVITEMW in the *target* process's bitness. Under WOW64
	// (this x86 process, 64-bit Explorer) our own LVITEMW would put
	// pszText/cchTextMax at the wrong offsets for Explorer to read.
	// The remote buffer address itself fits: VirtualAllocEx from a
	// WOW64 process into a 64-bit one hands back an address below
	// 4 GB, so it survives the 32-bit LPARAM of the message intact.
	const std::uintptr_t textRemoteAddress = reinterpret_cast<std::uintptr_t>(m_remoteBuffer) +
		static_cast<std::uintptr_t>(kRemoteTextOffset);
	if (m_targetPointerSize == 4 &&
		textRemoteAddress > static_cast<std::uintptr_t>(0xFFFFFFFF))
	{
		// A 64-bit process addressing a 32-bit target above 4 GB
		// could only send Explorer a truncated pointer; fail the
		// query instead of handing it a wild address.
		return false;
	}
	std::vector<unsigned char> itemImage;
	if (!BuildRemoteLvItemText(m_targetPointerSize, index, textRemoteAddress,
		kRemoteTextCapacityChars, itemImage) ||
		!WriteRemoteBuffer(itemImage.data(), itemImage.size()))
	{
		return false;
	}
	SendToListView(listView, LVM_GETITEMTEXTW, static_cast<WPARAM>(index),
		reinterpret_cast<LPARAM>(m_remoteBuffer));

	std::vector<WCHAR> buffer(static_cast<size_t>(kRemoteTextCapacityChars) + 1, L'\0');
	if (!ReadRemoteBuffer(buffer.data(),
		static_cast<SIZE_T>(kRemoteTextCapacityChars) * sizeof(WCHAR), kRemoteTextOffset))
	{
		return false;
	}
	text.assign(buffer.data());
	return !text.empty();
}

bool DesktopView::GetItemRectScreen(int index, RECT& rectScreen) const
{
	std::lock_guard<std::recursive_mutex> lock(m_mutex);
	const HWND listView = ResolveListView();
	if (listView == nullptr || index < 0)
	{
		return false;
	}

	if (!EnsureRemoteBuffer(listView))
	{
		return false;
	}

	// LVIR_LABEL goes into RECT.left before the call; the rectangle
	// itself is written back by Explorer.
	RECT rect{};
	rect.left = LVIR_LABEL;
	if (!WriteRemoteBuffer(&rect, sizeof(rect)))
	{
		return false;
	}
	if (SendToListView(listView, LVM_GETITEMRECT, static_cast<WPARAM>(index),
		reinterpret_cast<LPARAM>(m_remoteBuffer)) == FALSE)
	{
		return false;
	}
	if (!ReadRemoteBuffer(&rect, sizeof(rect)))
	{
		return false;
	}
	rectScreen = rect;
	if (!ClientToScreen(listView, reinterpret_cast<POINT*>(&rectScreen.left)) ||
		!ClientToScreen(listView, reinterpret_cast<POINT*>(&rectScreen.right)))
	{
		return false;
	}
	return true;
}

int DesktopView::GetExplorerIconSizePx() const
{
	std::lock_guard<std::recursive_mutex> lock(m_mutex);
	const HWND listView = ResolveListView();
	if (listView == nullptr)
	{
		return 48;
	}

	const HIMAGELIST imageList = reinterpret_cast<HIMAGELIST>(
		SendToListView(listView, LVM_GETIMAGELIST, LVSIL_NORMAL, 0));
	if (imageList == nullptr)
	{
		return 48;
	}

	int width = 0;
	int height = 0;
	if (ImageList_GetIconSize(imageList, &width, &height) && width > 0)
	{
		return width;
	}
	return 48;
}

std::vector<std::wstring> DesktopView::GetDesktopFolderPaths()
{
	std::vector<std::wstring> folders;

	const auto addKnownFolder = [&folders](REFKNOWNFOLDERID folderId)
	{
		PWSTR path = nullptr;
		if (SUCCEEDED(SHGetKnownFolderPath(folderId, 0, nullptr, &path)) && path != nullptr)
		{
			std::wstring value = path;
			CoTaskMemFree(path);
			const std::wstring lowerValue = Lowercase(value);
			if (std::find_if(folders.begin(), folders.end(), [&lowerValue](const std::wstring& f) { return Lowercase(f) == lowerValue; }) == folders.end())
			{
				folders.push_back(value);
			}
		}
	};

	addKnownFolder(FOLDERID_Desktop);
	addKnownFolder(FOLDERID_PublicDesktop);
	return folders;
}

DesktopView::QuickResolveResult DesktopView::QuickResolveByName(const std::wstring& displayName) const
{
	QuickResolveResult result;
	if (displayName.empty())
	{
		return result;
	}

	const std::vector<std::wstring> folders = GetDesktopFolderPaths();

	// Attribute-only fast path: exact name, then the .lnk form.
	for (const std::wstring& folder : folders)
	{
		const std::wstring exact = JoinPath(folder, displayName);
		const DWORD attrs = AttributesOf(exact);
		if (attrs != INVALID_FILE_ATTRIBUTES)
		{
			if ((attrs & FILE_ATTRIBUTE_DIRECTORY) != 0)
			{
				result.kind = QuickKind::Folder;
				result.path = exact;
				return result;
			}
			result.kind = EndsWithNoCase(exact, L".lnk") ? QuickKind::Shortcut : QuickKind::File;
			result.path = exact;
			return result;
		}

		const std::wstring linkPath = JoinPath(folder, displayName + L".lnk");
		if (AttributesOf(linkPath) != INVALID_FILE_ATTRIBUTES)
		{
			result.kind = QuickKind::Shortcut;
			result.path = linkPath;
			return result;
		}
	}

	// Fallback (hidden extensions, renamed shortcuts): scan the
	// desktop folders and match by display name.
	const FoundEntry found = FindBestEntry(displayName, folders);
	if (found.score == 0)
	{
		return result;
	}
	if ((found.attributes & FILE_ATTRIBUTE_DIRECTORY) != 0)
	{
		result.kind = QuickKind::Folder;
	}
	else if (EndsWithNoCase(found.fileName, L".lnk"))
	{
		result.kind = QuickKind::Shortcut;
	}
	else
	{
		result.kind = QuickKind::File;
	}
	result.path = found.path;
	return result;
}

namespace
{
// Resolves the desktop view item on the calling thread. Must run on a
// thread that is free to make outgoing COM calls: a WH_MOUSE_LL hook
// callback is dispatched inside an input-sync call, where out-of-proc
// COM activation (CLSID_ShellWindows) fails with
// RPC_E_CANTCALLOUT_ININPUTSYNCCALL. That is why the public entry
// point below offloads this work to a worker STA thread.
DesktopView::QuickResolveResult ResolveItemByIndexOnThread(int index)
{
	DesktopView::QuickResolveResult result;
	if (index < 0)
	{
		return result;
	}

	CComPtr<IShellWindows> shellWindows;
	HRESULT hr = CoCreateInstance(CLSID_ShellWindows, nullptr, CLSCTX_ALL, IID_PPV_ARGS(&shellWindows));
	if (FAILED(hr) || shellWindows == nullptr)
	{
		DebugLog(L"ResolveItemByIndex CoCreateInstance(ShellWindows) hr=0x%08X", static_cast<unsigned>(hr));
		return result;
	}

	VARIANT location;
	VariantInit(&location);
	V_VT(&location) = VT_I4;
	V_I4(&location) = CSIDL_DESKTOP;
	VARIANT root;
	VariantInit(&root);
	long shellHwnd = 0;
	CComPtr<IDispatch> dispatch;
	const HRESULT findResult = shellWindows->FindWindowSW(&location, &root, SWC_DESKTOP,
		&shellHwnd, SWFO_NEEDDISPATCH, &dispatch);
	if (FAILED(findResult) || dispatch == nullptr)
	{
		return result;
	}

	CComPtr<IServiceProvider> serviceProvider;
	if (FAILED(dispatch->QueryInterface(IID_PPV_ARGS(&serviceProvider))) || serviceProvider == nullptr)
	{
		return result;
	}
	CComPtr<IShellBrowser> browser;
	if (FAILED(serviceProvider->QueryService(SID_STopLevelBrowser, IID_PPV_ARGS(&browser))) || browser == nullptr)
	{
		return result;
	}
	CComPtr<IShellView> view;
	if (FAILED(browser->QueryActiveShellView(&view)) || view == nullptr)
	{
		return result;
	}
	CComPtr<IFolderView> folderView;
	if (FAILED(view->QueryInterface(IID_PPV_ARGS(&folderView))) || folderView == nullptr)
	{
		return result;
	}

	PITEMID_CHILD pidl = nullptr;
	if (FAILED(folderView->Item(index, &pidl)) || pidl == nullptr)
	{
		return result;
	}
	CComPtr<IShellFolder> folder;
	if (FAILED(folderView->GetFolder(IID_PPV_ARGS(&folder))) || folder == nullptr)
	{
		CoTaskMemFree(pidl);
		return result;
	}

	// SHGDN_FORPARSING yields the full filesystem path for file/folder
	// items (and a "::{GUID}" display name for virtual items, which
	// has no file attributes and is treated as not found below).
	STRRET strret{};
	const HRESULT nameResult = folder->GetDisplayNameOf(pidl, SHGDN_FORPARSING, &strret);
	PWSTR name = nullptr;
	HRESULT copyResult = E_FAIL;
	if (SUCCEEDED(nameResult))
	{
		copyResult = StrRetToStrW(&strret, pidl, &name);
	}
	CoTaskMemFree(pidl);
	if (FAILED(copyResult) || name == nullptr)
	{
		return result;
	}

	const std::wstring path = name;
	CoTaskMemFree(name);
	const DWORD attrs = AttributesOf(path);
	if (attrs == INVALID_FILE_ATTRIBUTES)
	{
		return result;
	}

	result.path = path;
	if ((attrs & FILE_ATTRIBUTE_DIRECTORY) != 0)
	{
		result.kind = DesktopView::QuickKind::Folder;
	}
	else if (EndsWithNoCase(path, L".lnk"))
	{
		result.kind = DesktopView::QuickKind::Shortcut;
	}
	else
	{
		result.kind = DesktopView::QuickKind::File;
	}
	DebugLog(L"ResolveItemByIndex index=%d kind=%d path=%s", index, static_cast<int>(result.kind), result.path.c_str());
	return result;
}

struct ResolveItemState
{
	HANDLE done = nullptr;
	DesktopView::QuickResolveResult result;

	~ResolveItemState()
	{
		if (done != nullptr)
		{
			CloseHandle(done);
		}
	}
};
} // namespace

DesktopView::QuickResolveResult DesktopView::ResolveItemByIndex(int index) const
{
	if (index < 0)
	{
		return {};
	}

	// On the hook thread (inside a WH_MOUSE_LL callback) outgoing COM
	// calls are blocked by the input-sync call the hook runs in, so
	// the shell query has to be done on a separate STA thread. The
	// short timeout keeps the mouse hook responsive and falls back to
	// the display-name lookup if the shell does not answer.
	auto state = std::make_shared<ResolveItemState>();
	state->done = CreateEventW(nullptr, TRUE, FALSE, nullptr);
	if (state->done == nullptr)
	{
		return {};
	}
	try
	{
		std::thread([state, index]
		{
			const HRESULT initResult = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
			state->result = ResolveItemByIndexOnThread(index);
			if (SUCCEEDED(initResult))
			{
				CoUninitialize();
			}
			SetEvent(state->done);
		}).detach();
	}
	catch (...)
	{
		return {};
	}
	if (WaitForSingleObject(state->done, 100) != WAIT_OBJECT_0)
	{
		DebugLog(L"ResolveItemByIndex index=%d timed out", index);
		return {};
	}
	return state->result;
}

bool DesktopView::ResolveShortcutTarget(const std::wstring& shortcutPath, std::wstring& targetPath, bool& targetIsDirectory)
{
	targetPath.clear();
	targetIsDirectory = false;

	CComPtr<IShellLinkW> link;
	if (FAILED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER,
		IID_PPV_ARGS(&link))) || link == nullptr)
	{
		return false;
	}

	CComPtr<IPersistFile> persistFile;
	if (FAILED(link->QueryInterface(IID_PPV_ARGS(&persistFile))) || persistFile == nullptr)
	{
		return false;
	}
	if (FAILED(persistFile->Load(shortcutPath.c_str(), STGM_READ)))
	{
		return false;
	}

	WCHAR target[MAX_PATH] = {};
	WIN32_FIND_DATAW findData{};
	if (FAILED(link->GetPath(target, static_cast<int>(ARRAYSIZE(target)), &findData, SLGP_RAWPATH)) ||
		target[0] == L'\0')
	{
		return false;
	}

	// SLGP_RAWPATH returns the stored path verbatim: environment
	// variables stay unexpanded ("%USERPROFILE%\Documents") and the
	// path may be relative to the shortcut's folder. Normalize both
	// before classifying the target, otherwise a folder shortcut is
	// mistaken for a file and opened in Explorer instead of showing
	// the popup.
	targetPath = target;
	const DWORD expandedLength = ExpandEnvironmentStringsW(targetPath.c_str(), nullptr, 0);
	if (expandedLength > 1)
	{
		std::vector<WCHAR> expanded(expandedLength, L'\0');
		if (ExpandEnvironmentStringsW(targetPath.c_str(), expanded.data(),
			static_cast<DWORD>(expanded.size())) == expandedLength)
		{
			targetPath = expanded.data();
		}
	}
	if (PathIsRelativeW(targetPath.c_str()))
	{
		const size_t separator = shortcutPath.find_last_of(L"\\/");
		if (separator != std::wstring::npos)
		{
			targetPath = JoinPath(shortcutPath.substr(0, separator), targetPath);
		}
	}

	const DWORD attrs = AttributesOf(targetPath);
	if (attrs != INVALID_FILE_ATTRIBUTES)
	{
		targetIsDirectory = (attrs & FILE_ATTRIBUTE_DIRECTORY) != 0;
	}
	else
	{
		// The raw target does not exist as stored (e.g. a mapped
		// drive letter): retry without SLGP_RAWPATH, which asks the
		// shell for a resolvable UNC/expanded form.
		WCHAR resolved[MAX_PATH] = {};
		WIN32_FIND_DATAW resolvedData{};
		if (SUCCEEDED(link->GetPath(resolved, static_cast<int>(ARRAYSIZE(resolved)), &resolvedData, 0)) &&
			resolved[0] != L'\0' && AttributesOf(resolved) != INVALID_FILE_ATTRIBUTES)
		{
			targetPath = resolved;
			targetIsDirectory = (resolvedData.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0 ||
				(AttributesOf(targetPath) & FILE_ATTRIBUTE_DIRECTORY) != 0;
		}
		else
		{
			targetIsDirectory = (findData.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
		}
	}
	DebugLog(L"ResolveShortcutTarget shortcut=%s target=%s isDir=%d", shortcutPath.c_str(), targetPath.c_str(),
		targetIsDirectory ? 1 : 0);
	return true;
}

bool DesktopView::IsBrokenShortcut(const std::wstring& shortcutPath)
{
	std::wstring targetPath;
	bool targetIsDirectory = false;
	if (!ResolveShortcutTarget(shortcutPath, targetPath, targetIsDirectory) || targetPath.empty())
	{
		return false;
	}
	return AttributesOf(targetPath) == INVALID_FILE_ATTRIBUTES;
}
