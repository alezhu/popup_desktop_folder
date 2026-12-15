#include "pch.h"
#include "MainWindow.h"

#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#include <windowsx.h>
#include <memory>

#include "AboutDialog.h"
#include "App.h"
#include "IconCache.h"
#include "Log.h"
#include "SettingsDialog.h"
#include "resource.h"

namespace
{
constexpr UINT kTrayIconId = 1;

enum TrayMenuCommand : UINT
{
	ID_TRAY_SETTINGS = 40001,
	ID_TRAY_ABOUT = 40002,
	ID_TRAY_EXIT = 40003
};

void OpenPathShell(HWND owner, const std::wstring& path)
{
	SHELLEXECUTEINFOW executeInfo{};
	executeInfo.cbSize = sizeof(executeInfo);
	executeInfo.fMask = SEE_MASK_NOASYNC;
	executeInfo.hwnd = owner;
	executeInfo.lpVerb = L"open";
	executeInfo.lpFile = path.c_str();
	executeInfo.nShow = SW_SHOWNORMAL;
	ShellExecuteExW(&executeInfo);
}
} // namespace

MainWindow::~MainWindow()
{
	if (m_preloadThread.joinable())
	{
		m_preloadCancel.store(true);
		m_preloadThread.join();
	}
}

LRESULT MainWindow::OnCreate(UINT, WPARAM, LPARAM, BOOL&)
{
	const Localization& localization = CApp::getInstance().localization();
	m_settingsDialog.SetLocalization(localization);
	m_aboutDialog.SetLocalization(localization);
	m_settingsDialog.SetLanguageChangedCallback([this]
	{
		CApp::getInstance().reloadLocalization();
		if (m_aboutDialog.IsWindow())
		{
			m_aboutDialog.RefreshTexts();
		}
	});
	m_settingsDialog.SetClosedCallback([this] { UpdateDialogTaskbarButtons(); });
	m_settingsDialog.SetPreloadIconsChangedCallback([this] { StartIconPreloadIfEnabled(); });
	m_aboutDialog.SetClosedCallback([this] { UpdateDialogTaskbarButtons(); });

	m_trayIcon = reinterpret_cast<HICON>(LoadImageW(GetModuleHandleW(nullptr),
		MAKEINTRESOURCEW(IDI_APP), IMAGE_ICON,
		GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_DEFAULTCOLOR));
	if (m_trayIcon == nullptr)
	{
		m_trayIcon = LoadIconW(nullptr, IDI_APPLICATION);
	}

	AddTrayIcon();
	m_hook.Install(this);
	StartIconPreloadIfEnabled();
	return 0;
}

LRESULT MainWindow::OnDestroy(UINT msg, WPARAM wParam, LPARAM lParam, BOOL& handled)
{
	if (m_settingsDialog.IsWindow())
	{
		m_settingsDialog.DestroyWindow();
	}
	if (m_aboutDialog.IsWindow())
	{
		m_aboutDialog.DestroyWindow();
	}
	m_hook.Uninstall();
	if (m_preloadThread.joinable())
	{
		m_preloadCancel.store(true);
		m_preloadThread.join();
	}
	RemoveTrayIcon();
	if (m_popup.IsWindow())
	{
		m_popup.DestroyWindow();
	}
	PostQuitMessage(0);
	return DefWindowProc(msg, wParam, lParam);
}

bool MainWindow::AddTrayIcon()
{
	if (m_trayIconAdded || m_hWnd == nullptr)
	{
		return m_trayIconAdded;
	}

	NOTIFYICONDATAW notifyIcon{};
	notifyIcon.cbSize = sizeof(notifyIcon);
	notifyIcon.hWnd = m_hWnd;
	notifyIcon.uID = kTrayIconId;
	notifyIcon.uFlags = NIF_ICON | NIF_TIP | NIF_MESSAGE | NIF_SHOWTIP;
	notifyIcon.uCallbackMessage = WM_TRAYICON;
	notifyIcon.hIcon = m_trayIcon;
	wcsncpy_s(notifyIcon.szTip, L"Popup Desktop Folders", _TRUNCATE);

	if (!Shell_NotifyIconW(NIM_ADD, &notifyIcon))
	{
		return false;
	}
	notifyIcon.uVersion = NOTIFYICON_VERSION_4;
	Shell_NotifyIconW(NIM_SETVERSION, &notifyIcon);
	m_trayIconAdded = true;
	return true;
}

bool MainWindow::RemoveTrayIcon()
{
	if (!m_trayIconAdded)
	{
		return true;
	}
	NOTIFYICONDATAW notifyIcon{};
	notifyIcon.cbSize = sizeof(notifyIcon);
	notifyIcon.hWnd = m_hWnd;
	notifyIcon.uID = kTrayIconId;
	const BOOL removed = Shell_NotifyIconW(NIM_DELETE, &notifyIcon);
	if (removed)
	{
		m_trayIconAdded = false;
	}
	return removed != FALSE;
}

void MainWindow::ShowTrayMenu(POINT point)
{
	// A single physical right-click on the tray icon delivers BOTH
	// WM_RBUTTONUP and WM_CONTEXTMENU under NOTIFYICON_VERSION_4.
	// The second event is dispatched by the TrackPopupMenu modal
	// loop (or by the dialog's modal loop) while the first menu —
	// and any dialog opened from it — is still active. Guard the
	// whole menu-to-dialog sequence against re-entry, otherwise a
	// nested second menu survives underneath the dialog and
	// reappears as soon as the dialog closes.
	if (m_trayMenuActive)
	{
		DebugLog(L"ShowTrayMenu ignored: already active");
		return;
	}
	m_trayMenuActive = true;

	HMENU menu = CreatePopupMenu();
	if (menu == nullptr)
	{
		m_trayMenuActive = false;
		return;
	}
	const Localization& localization = CApp::getInstance().localization();
	AppendMenuW(menu, MF_STRING, ID_TRAY_SETTINGS, localization.Get(L"tray.settings").c_str());
	AppendMenuW(menu, MF_STRING, ID_TRAY_ABOUT, localization.Get(L"tray.about").c_str());
	AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
	AppendMenuW(menu, MF_STRING, ID_TRAY_EXIT, localization.Get(L"tray.exit").c_str());

	SetForegroundWindow(m_hWnd);
	const UINT command = TrackPopupMenuEx(menu, TPM_RIGHTBUTTON | TPM_RETURNCMD,
		point.x, point.y, m_hWnd, nullptr);
	DestroyMenu(menu);
	::PostMessageW(m_hWnd, WM_NULL, 0, 0);

	switch (command)
	{
	case ID_TRAY_SETTINGS:
		ShowSettings();
		break;
	case ID_TRAY_ABOUT:
		ShowAbout();
		break;
	case ID_TRAY_EXIT:
		DestroyWindow();
		break;
	default:
		break;
	}

	m_trayMenuActive = false;
}

void MainWindow::ShowSettings()
{
	if (m_popup.IsWindow())
	{
		m_popup.DestroyWindow();
	}
	// Modeless and singleton: reopening brings the existing dialog
	// to the front instead of stacking a new one, and the dialog
	// stays usable while the user tests settings on the desktop.
	if (m_settingsDialog.IsWindow())
	{
		::BringWindowToTop(m_settingsDialog.m_hWnd);
		::SetForegroundWindow(m_settingsDialog.m_hWnd);
		return;
	}
	if (m_settingsDialog.Create(m_hWnd) != nullptr)
	{
		m_settingsDialog.ShowWindow(SW_SHOW);
		::SetForegroundWindow(m_settingsDialog.m_hWnd);
	}
	UpdateDialogTaskbarButtons();
}

void MainWindow::ShowAbout()
{
	if (m_popup.IsWindow())
	{
		m_popup.DestroyWindow();
	}
	if (m_aboutDialog.IsWindow())
	{
		::BringWindowToTop(m_aboutDialog.m_hWnd);
		::SetForegroundWindow(m_aboutDialog.m_hWnd);
		return;
	}
	if (m_aboutDialog.Create(m_hWnd) != nullptr)
	{
		m_aboutDialog.ShowWindow(SW_SHOW);
		::SetForegroundWindow(m_aboutDialog.m_hWnd);
	}
	UpdateDialogTaskbarButtons();
}

void MainWindow::UpdateDialogTaskbarButtons()
{
	// Both dialog templates declare WS_EX_APPWINDOW, which would
	// give each open dialog its own taskbar button. Keep exactly
	// one button for the pair: the preferred visible dialog
	// (Settings first, then About) carries the style, the other
	// loses it until the preferred one closes.
	const HWND preferred = m_settingsDialog.IsWindow()
		? m_settingsDialog.m_hWnd
		: (m_aboutDialog.IsWindow() ? m_aboutDialog.m_hWnd : nullptr);
	const auto apply = [preferred](CWindow& dialog)
	{
		if (!dialog.IsWindow())
		{
			return;
		}
		const HWND hwnd = dialog.m_hWnd;
		const LONG_PTR style = ::GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
		const LONG_PTR wanted = hwnd == preferred
			? (style | WS_EX_APPWINDOW)
			: (style & ~static_cast<LONG_PTR>(WS_EX_APPWINDOW));
		if (wanted != style)
		{
			::SetWindowLongPtrW(hwnd, GWL_EXSTYLE, wanted);
			::SetWindowPos(hwnd, nullptr, 0, 0, 0, 0,
				SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_FRAMECHANGED | SWP_NOACTIVATE);
		}
	};
	apply(m_settingsDialog);
	apply(m_aboutDialog);
}

bool MainWindow::PreTranslateDialogMessage(MSG* message)
{
	if (message == nullptr)
	{
		return false;
	}
	if (m_settingsDialog.IsWindow() && ::IsDialogMessageW(m_settingsDialog.m_hWnd, message))
	{
		return true;
	}
	if (m_aboutDialog.IsWindow() && ::IsDialogMessageW(m_aboutDialog.m_hWnd, message))
	{
		return true;
	}
	return false;
}

void MainWindow::OpenPath(const std::wstring& path) const
{
	OpenPathShell(m_hWnd, path);
}

void MainWindow::StartIconPreloadIfEnabled()
{
	if (!m_settings.preloadIcons)
	{
		// Toggled off (or disabled at startup): signal the running
		// walk to stop. Cancellation is polled between icons, so a
		// join here would leave the UI frozen for the icon
		// currently being extracted — the thread joins lazily,
		// before the next start or at exit.
		m_preloadCancel.store(true);
		return;
	}
	if (m_preloadRunning.load())
	{
		return;
	}
	if (m_preloadThread.joinable())
	{
		m_preloadThread.join();
	}
	const int explorerIconSize = m_desktopView.GetExplorerIconSizePx();
	const int effectiveSize = ResolveIconSizePx(m_settings.iconSize, explorerIconSize);
	m_preloadCancel.store(false);
	m_preloadRunning.store(true);
	m_preloadThread = std::thread([this, effectiveSize]
	{
		// The shell icon APIs on this thread (SHGetFileInfo /
		// SHGetImageList / SHGetKnownFolderPath) need a COM
		// apartment. Without one SHGetImageList fails with
		// CO_E_NOTINITIALIZED and GetShellIcon silently falls back
		// to the SHGFI_LARGEICON icon, which is smaller than the
		// requested size — and that low-quality HICON then gets
		// cached forever and is returned to popups opened later on
		// the main thread. MTA is sufficient here: no interface
		// pointer survives across threads.
		const HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
		PreloadDesktopIcons(effectiveSize, &m_preloadCancel);
		m_preloadRunning.store(false);
		if (SUCCEEDED(hr))
		{
			CoUninitialize();
		}
	});
	DebugLog(L"StartIconPreloadIfEnabled size=%d", effectiveSize);
}

void MainWindow::HandlePopupRequest(const PopupRequest& request)
{
	if (m_popup.IsWindow())
	{
		m_popup.DestroyWindow();
	}

	// The hook thread already resolved the trigger (folder path,
	// shortcut-to-file, Explorer icon size) before posting, so
	// nothing here talks to Explorer again: the remaining work is
	// building the popup window, and the mouse stays responsive
	// throughout because the hook no longer shares this thread.
	const ULONGLONG handledTick = GetTickCount64();
	DebugLog(L"PopupRequest index=%d shortcutToFile=%d path=%s anchor=(%d,%d) queueWaitMs=%llu",
		request.itemIndex, request.isShortcutToFile ? 1 : 0, request.folderPath.c_str(),
		request.anchorScreen.x, request.anchorScreen.y,
		static_cast<unsigned long long>(handledTick - request.postTickMs));
	if (request.showProperties)
	{
		// Alt+trigger-click on a desktop folder: the item's own
		// Properties page (the .lnk itself for a shortcut), like
		// Explorer's Alt+double-click.
		const std::wstring& path = !request.itemPath.empty() ? request.itemPath : request.folderPath;
		SHObjectProperties(m_hWnd, SHOP_FILEPATH, path.c_str(), nullptr);
		return;
	}
	if (request.openInExplorer)
	{
		OpenPath(request.folderPath);
		return;
	}
	if (request.isShortcutToFile)
	{
		OpenPath(request.folderPath);
		return;
	}

	const bool shown = m_popup.ShowFolder(m_hWnd, request.folderPath, request.anchorScreen, m_settings,
		request.explorerIconSizePx, CApp::getInstance().localization());
	DebugLog(L"ShowFolder result=%d explorerIcon=%d totalMs=%llu", shown ? 1 : 0, request.explorerIconSizePx,
		static_cast<unsigned long long>(GetTickCount64() - request.postTickMs));
}

LRESULT MainWindow::OnPopupRequest(UINT, WPARAM, LPARAM lParam, BOOL&)
{
	std::unique_ptr<PopupRequest> request(reinterpret_cast<PopupRequest*>(lParam));
	if (request != nullptr)
	{
		HandlePopupRequest(*request);
	}
	return 0;
}

LRESULT MainWindow::OnPopupClose(UINT, WPARAM, LPARAM, BOOL&)
{
	if (m_popup.IsWindow())
	{
		m_popup.ClosePopup(false);
	}
	return 0;
}

LRESULT MainWindow::OnTrayIcon(UINT, WPARAM wParam, LPARAM lParam, BOOL&)
{
	// AddTrayIcon() negotiates NOTIFYICON_VERSION_4, whose callback
	// encoding differs from the legacy one: LOWORD(lParam) is the
	// mouse/notification event, HIWORD(lParam) is the icon ID, and
	// wParam packs the icon anchor point (GET_X_LPARAM/GET_Y_LPARAM).
	// The legacy encoding (wParam = icon ID) is kept only as a
	// fallback in case NIM_SETVERSION ever fails.
	const bool isVersion4 = HIWORD(lParam) == kTrayIconId;
	if (!isVersion4 && wParam != kTrayIconId)
	{
		return 0;
	}

	const UINT mouseMessage = LOWORD(lParam);
	DebugLog(L"OnTrayIcon event=0x%04x version4=%d wParam=0x%p lParam=0x%p",
		mouseMessage, isVersion4 ? 1 : 0,
		reinterpret_cast<void*>(wParam), reinterpret_cast<void*>(lParam));
	switch (mouseMessage)
	{
	case WM_LBUTTONDBLCLK:
		ShowSettings();
		break;

	case WM_RBUTTONUP:
	case WM_CONTEXTMENU:
	{
		POINT point{};
		if (isVersion4)
		{
			const auto packed = static_cast<LPARAM>(wParam);
			point = POINT{ GET_X_LPARAM(packed), GET_Y_LPARAM(packed) };
		}
		else
		{
			::GetCursorPos(&point);
		}
		ShowTrayMenu(point);
		break;
	}

	default:
		break;
	}
	return 0;
}

LRESULT MainWindow::OnTrayIconRestore(UINT, WPARAM, LPARAM, BOOL&)
{
	// Explorer restarted and dropped our tray icon.
	m_trayIconAdded = false;
	AddTrayIcon();
	return 0;
}

LRESULT MainWindow::OnCommand(UINT, WPARAM, LPARAM, BOOL&)
{
	return 0;
}
