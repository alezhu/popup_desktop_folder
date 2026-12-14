#pragma once

#include <windows.h>
#include <atlwin.h>
#include <atomic>
#include <thread>

#include "AboutDialog.h"
#include "AppSettings.h"
#include "DesktopView.h"
#include "Messages.h"
#include "MouseHook.h"
#include "PopupWindow.h"
#include "SettingsDialog.h"

class MainWindow : public CWindowImpl<MainWindow>, public IDesktopClickSink
{
public:
	DECLARE_WND_CLASS(L"PopupDesktopFoldersMain")

	explicit MainWindow(Settings& settings)
		: m_settings(settings)
		, m_settingsDialog(settings)
	{
	}

	~MainWindow() override;

	// Routes keyboard messages to the modeless dialogs (required
	// for Tab/Esc handling); call from the message loop before
	// TranslateMessage/DispatchMessage.
	bool PreTranslateDialogMessage(MSG* message);

	BEGIN_MSG_MAP(MainWindow)
		MESSAGE_HANDLER(WM_CREATE, OnCreate)
		MESSAGE_HANDLER(WM_DESTROY, OnDestroy)
		MESSAGE_HANDLER(WM_POPUPDESKTOPFOLDERS_REQUEST, OnPopupRequest)
		MESSAGE_HANDLER(WM_POPUPDESKTOPFOLDERS_CLOSE, OnPopupClose)
		MESSAGE_HANDLER(WM_TRAYICON, OnTrayIcon)
		MESSAGE_HANDLER(WM_TRAYICON_RESTORE, OnTrayIconRestore)
		MESSAGE_HANDLER(WM_COMMAND, OnCommand)
	END_MSG_MAP()

	// IDesktopClickSink
	HWND GetMessageWindow() const override
	{
		return m_hWnd;
	}

	const Settings& GetSettings() const override
	{
		return m_settings;
	}

	DesktopView& GetDesktopView() const override
	{
		return m_desktopView;
	}

	// Called from the hook thread: only HWND-sized reads of the
	// popup handle plus Win32 calls that fail gracefully on a
	// handle being destroyed concurrently.
	bool IsPopupVisible() const override
	{
		return m_popup.IsWindow() && ::IsWindowVisible(m_popup.m_hWnd) != FALSE;
	}

	bool IsPointInsidePopup(POINT point) const override
	{
		if (!m_popup.IsWindow())
		{
			return false;
		}
		RECT rect{};
		if (!::GetWindowRect(m_popup.m_hWnd, &rect))
		{
			return false;
		}
		return PtInRect(&rect, point) != FALSE;
	}

private:
	LRESULT OnCreate(UINT msg, WPARAM wParam, LPARAM lParam, BOOL& handled);
	LRESULT OnDestroy(UINT msg, WPARAM wParam, LPARAM lParam, BOOL& handled);
	LRESULT OnPopupRequest(UINT msg, WPARAM wParam, LPARAM lParam, BOOL& handled);
	LRESULT OnPopupClose(UINT, WPARAM, LPARAM, BOOL&);
	LRESULT OnTrayIcon(UINT msg, WPARAM wParam, LPARAM lParam, BOOL& handled);
	LRESULT OnTrayIconRestore(UINT, WPARAM, LPARAM, BOOL&);
	LRESULT OnCommand(UINT msg, WPARAM wParam, LPARAM lParam, BOOL& handled);

	bool AddTrayIcon();
	bool RemoveTrayIcon();
	void ShowTrayMenu(POINT point);
	void ShowSettings();
	void ShowAbout();
	// Keeps a single taskbar button for the dialogs: exactly one
	// visible dialog (Settings preferred) carries WS_EX_APPWINDOW.
	void UpdateDialogTaskbarButtons();
	void HandlePopupRequest(const PopupRequest& request);
	void OpenPath(const std::wstring& path) const;
	// Launches the background icon preload when enabled and not
	// already running (startup, or toggled on in Settings); when
	// disabled, cancels a running preload instead.
	void StartIconPreloadIfEnabled();

	Settings& m_settings;
	SettingsDialog m_settingsDialog;
	AboutDialog m_aboutDialog;
	MouseHook m_hook;
	mutable DesktopView m_desktopView;
	PopupWindow m_popup;

	HICON m_trayIcon = nullptr;
	bool m_trayIconAdded = false;
	bool m_trayMenuActive = false;

	std::thread m_preloadThread;
	std::atomic<bool> m_preloadRunning{ false };
	std::atomic<bool> m_preloadCancel{ false };
};
