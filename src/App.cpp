#include "pch.h"
#include "App.h"

#include "MainWindow.h"
#include "Messages.h"

#include <commctrl.h>

CApp& CApp::getInstance()
{
	static CApp singleton{};
	return singleton;
}

HINSTANCE CApp::handle() const
{
	return m_hInstance;
}

Settings& CApp::settings()
{
	return m_settings;
}

const Localization& CApp::localization() const
{
	return m_localization;
}

void CApp::reloadLocalization()
{
	m_settings.language = ResolveLanguageCode(m_settings.language);
	m_localization = LoadLocalization(m_settings.language);
}

namespace
{
struct SingleInstanceMutex
{
	HANDLE handle = nullptr;

	~SingleInstanceMutex()
	{
		if (handle != nullptr)
		{
			CloseHandle(handle);
		}
	}
};
} // namespace

int CApp::start(HINSTANCE hInstance)
{
	m_hInstance = hInstance;
	LoadSettings(m_settings);
	// The installer writes the Run entry; Task Manager can remove it
	// behind our back. Trust the real entry over the stored setting.
	{
		const bool wasRunAtStartup = m_settings.runAtStartup;
		SyncRunAtStartupSetting(m_settings);
		if (m_settings.runAtStartup != wasRunAtStartup)
		{
			SaveSettings(m_settings);
		}
	}
	reloadLocalization();

	INITCOMMONCONTROLSEX initCommonControls{ sizeof(initCommonControls), ICC_LISTVIEW_CLASSES | ICC_STANDARD_CLASSES | ICC_BAR_CLASSES | ICC_TAB_CLASSES };
	InitCommonControlsEx(&initCommonControls);

	SingleInstanceMutex mutex;
	mutex.handle = CreateMutexW(nullptr, TRUE, L"Local\\PopupDesktopFolders");
	if (mutex.handle == nullptr || GetLastError() == ERROR_ALREADY_EXISTS)
	{
		return 0;
	}

	const HRESULT comResult = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
	if (FAILED(comResult))
	{
		return 1;
	}

	int exitCode = 1;
	{
		MainWindow mainWindow(m_settings);
		RECT initialRect{ 0, 0, 0, 0 };
		if (mainWindow.Create(nullptr, initialRect, L"Popup Desktop Folders",
			WS_OVERLAPPED | WS_CLIPCHILDREN) == nullptr)
		{
			CoUninitialize();
			return 1;
		}

		const HWND mainWindowHandle = mainWindow.m_hWnd;
		const UINT taskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");

		MSG message{};
		while (GetMessageW(&message, nullptr, 0, 0) > 0)
		{
			if (taskbarCreated != 0 && message.message == taskbarCreated &&
				message.hwnd == mainWindowHandle)
			{
				PostMessageW(mainWindowHandle, WM_TRAYICON_RESTORE, 0, 0);
				continue;
			}
			if (mainWindow.PreTranslateDialogMessage(&message))
			{
				continue;
			}
			TranslateMessage(&message);
			DispatchMessageW(&message);
		}
		exitCode = static_cast<int>(message.wParam);
	}

	CoUninitialize();
	return exitCode;
}
