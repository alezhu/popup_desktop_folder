#pragma once

#include <windows.h>
#include <atlwin.h>
#include <functional>
#include <string>

#include "Localization.h"
#include "VersionHelper.h"
#include "resource.h"

class AboutDialog : public CDialogImpl<AboutDialog>
{
public:
	enum { IDD = IDD_ABOUTBOX };

	void SetLocalization(const Localization& localization)
	{
		m_localization = &localization;
	}

	void SetClosedCallback(std::function<void()> callback)
	{
		m_onClosed = std::move(callback);
	}

	// Re-applies localized texts (used after a live language switch).
	void RefreshTexts()
	{
		SetWindowTextW(Loc().Get(L"about.title").c_str());

		WCHAR versionBuffer[256] = {};
		_snwprintf_s(versionBuffer, ARRAYSIZE(versionBuffer), _TRUNCATE,
			Loc().Get(L"about.version").c_str(), GetExecutableVersionString().c_str());
		SetDlgItemTextW(IDC_VERSION_TEXT, versionBuffer);

		SYSTEMTIME now{};
		GetLocalTime(&now);
		std::wstring copyright = L"Copyright © 2026";
		if (now.wYear > 2026)
		{
			copyright += L"-" + std::to_wstring(now.wYear);
		}
		copyright += L" Alexandr Zhuravlev";
		SetDlgItemTextW(IDC_COPYRIGHT_TEXT, copyright.c_str());

		SetDlgItemTextW(IDC_DESC_TEXT, Loc().Get(L"about.description").c_str());
	}

	// Modeless (see SettingsDialog): the OK button, Esc (IDCANCEL)
	// and the title-bar close button all just destroy the window.
	BEGIN_MSG_MAP(AboutDialog)
		MESSAGE_HANDLER(WM_INITDIALOG, OnInitDialog)
		MESSAGE_HANDLER(WM_CLOSE, OnClose)
		COMMAND_ID_HANDLER(IDOK, OnOk)
		COMMAND_ID_HANDLER(IDCANCEL, OnCancel)
	END_MSG_MAP()

private:
	const Localization& Loc() const
	{
		return m_localization != nullptr ? *m_localization : DefaultLocalization();
	}

	void OnFinalMessage(HWND) override
	{
		if (m_onClosed)
		{
			m_onClosed();
		}
	}

	LRESULT OnInitDialog(UINT, WPARAM, LPARAM, BOOL&)
	{
		RefreshTexts();
		CenterWindow();
		return TRUE;
	}

	LRESULT OnClose(UINT, WPARAM, LPARAM, BOOL&)
	{
		DestroyWindow();
		return 0;
	}

	LRESULT OnOk(WORD, WORD, HWND, BOOL&)
	{
		DestroyWindow();
		return 0;
	}

	LRESULT OnCancel(WORD, WORD, HWND, BOOL&)
	{
		DestroyWindow();
		return 0;
	}

	const Localization* m_localization = nullptr;
	std::function<void()> m_onClosed;
};
