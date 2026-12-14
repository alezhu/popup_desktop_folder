#pragma once

#include <windows.h>
#include <atlwin.h>
#include <commctrl.h>
#include <functional>
#include <initializer_list>
#include <utility>

#include "AppSettings.h"
#include "Localization.h"
#include "resource.h"

class SettingsDialog : public CDialogImpl<SettingsDialog>
{
public:
	enum { IDD = IDD_SETTINGS };

	explicit SettingsDialog(Settings& settings)
		: m_settings(settings)
	{
	}

	void SetLocalization(const Localization& localization)
	{
		m_localization = &localization;
	}

	void SetLanguageChangedCallback(std::function<void()> callback)
	{
		m_onLanguageChanged = std::move(callback);
	}

	void SetClosedCallback(std::function<void()> callback)
	{
		m_onClosed = std::move(callback);
	}

	void SetPreloadIconsChangedCallback(std::function<void()> callback)
	{
		m_onPreloadIconsChanged = std::move(callback);
	}

	// Modeless dialog with live apply: every combo change writes
	// through to the shared Settings and saves immediately, so the
	// user can keep the dialog open and test on the desktop.
	BEGIN_MSG_MAP(SettingsDialog)
		MESSAGE_HANDLER(WM_INITDIALOG, OnInitDialog)
		MESSAGE_HANDLER(WM_CLOSE, OnClose)
		MESSAGE_HANDLER(WM_HSCROLL, OnHScroll)
		COMMAND_HANDLER(IDC_COMBO_ICON_SIZE, CBN_SELCHANGE, OnIconSizeChanged)
		COMMAND_HANDLER(IDC_COMBO_LAYOUT, CBN_SELCHANGE, OnLayoutChanged)
		COMMAND_HANDLER(IDC_COMBO_ANIMATION, CBN_SELCHANGE, OnAnimationChanged)
		COMMAND_HANDLER(IDC_COMBO_BYPASS_KEY, CBN_SELCHANGE, OnBypassKeyChanged)
		COMMAND_HANDLER(IDC_COMBO_CLICK_MODE, CBN_SELCHANGE, OnClickModeChanged)
		COMMAND_HANDLER(IDC_COMBO_LANGUAGE, CBN_SELCHANGE, OnLanguageChanged)
		COMMAND_HANDLER(IDC_CHK_SHOW_LABELS, BN_CLICKED, OnShowLabelsChanged)
		COMMAND_HANDLER(IDC_CHK_HIDE_BROKEN, BN_CLICKED, OnHideBrokenChanged)
		COMMAND_HANDLER(IDC_CHK_PRELOAD_ICONS, BN_CLICKED, OnPreloadIconsChanged)
		COMMAND_HANDLER(IDC_CHK_SIMPLE_CONTEXT_MENU, BN_CLICKED, OnSimpleContextMenuChanged)
		COMMAND_ID_HANDLER(IDCANCEL, OnCloseButton)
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

	LRESULT OnHScroll(UINT, WPARAM, LPARAM lParam, BOOL& handled)
	{
		const HWND slider = reinterpret_cast<HWND>(lParam);
		if (slider == GetDlgItem(IDC_SLIDER_OPACITY))
		{
			const int position = static_cast<int>(SendMessageW(slider, TBM_GETPOS, 0, 0));
			if (position >= 0 && position <= 100 && position != m_settings.popupBackgroundOpacity)
			{
				m_settings.popupBackgroundOpacity = position;
				SaveSettings(m_settings);
			}
			return 0;
		}
		if (slider == GetDlgItem(IDC_SLIDER_BLUR))
		{
			const int position = static_cast<int>(SendMessageW(slider, TBM_GETPOS, 0, 0));
			if (position >= 0 && IsValidPopupBackgroundBlur(static_cast<DWORD>(position)) &&
				position != m_settings.popupBackgroundBlurPx)
			{
				m_settings.popupBackgroundBlurPx = position;
				SaveSettings(m_settings);
			}
			return 0;
		}
		handled = FALSE;
		return 0;
	}

	LRESULT OnLanguageChanged(UINT, int, CWindow, BOOL&)
	{
		DWORD value = 0;
		if (ReadCombo(IDC_COMBO_LANGUAGE, value) && IsValidLanguageMode(value))
		{
			const auto language = static_cast<LanguageMode>(value);
			if (language != m_settings.language)
			{
				m_settings.language = language;
				SaveSettings(m_settings);
				if (m_onLanguageChanged)
				{
					m_onLanguageChanged();
				}
				RefreshTexts();
			}
		}
		return 0;
	}

	LRESULT OnClose(UINT, WPARAM, LPARAM, BOOL&)
	{
		DestroyWindow();
		return 0;
	}

	LRESULT OnCloseButton(WORD, WORD, HWND, BOOL&)
	{
		DestroyWindow();
		return 0;
	}

	LRESULT OnIconSizeChanged(UINT, int, CWindow, BOOL&)
	{
		DWORD value = 0;
		if (ReadCombo(IDC_COMBO_ICON_SIZE, value) && IsValidIconSizeMode(value))
		{
			m_settings.iconSize = static_cast<IconSizeMode>(value);
			SaveSettings(m_settings);
		}
		return 0;
	}

	LRESULT OnLayoutChanged(UINT, int, CWindow, BOOL&)
	{
		DWORD value = 0;
		if (ReadCombo(IDC_COMBO_LAYOUT, value) && IsValidLayoutMode(value))
		{
			m_settings.layout = static_cast<LayoutMode>(value);
			SaveSettings(m_settings);
		}
		return 0;
	}

	LRESULT OnAnimationChanged(UINT, int, CWindow, BOOL&)
	{
		DWORD value = 0;
		if (ReadCombo(IDC_COMBO_ANIMATION, value) && IsValidAnimationSpeed(value))
		{
			m_settings.animation = static_cast<AnimationSpeed>(value);
			SaveSettings(m_settings);
		}
		return 0;
	}

	LRESULT OnBypassKeyChanged(UINT, int, CWindow, BOOL&)
	{
		DWORD value = 0;
		if (ReadCombo(IDC_COMBO_BYPASS_KEY, value) && IsValidBypassKey(value))
		{
			m_settings.bypassKey = static_cast<BypassKey>(value);
			SaveSettings(m_settings);
		}
		return 0;
	}

	LRESULT OnClickModeChanged(UINT, int, CWindow, BOOL&)
	{
		DWORD value = 0;
		if (ReadCombo(IDC_COMBO_CLICK_MODE, value) && IsValidClickMode(value))
		{
			m_settings.clickMode = static_cast<ClickMode>(value);
			SaveSettings(m_settings);
		}
		return 0;
	}

	bool ReadCheckBox(int controlId) const
	{
		return SendMessageW(GetDlgItem(controlId), BM_GETCHECK, 0, 0) == BST_CHECKED;
	}

	LRESULT OnShowLabelsChanged(UINT, int, CWindow, BOOL&)
	{
		const bool checked = ReadCheckBox(IDC_CHK_SHOW_LABELS);
		if (checked != m_settings.showLabels)
		{
			m_settings.showLabels = checked;
			SaveSettings(m_settings);
		}
		return 0;
	}

	LRESULT OnHideBrokenChanged(UINT, int, CWindow, BOOL&)
	{
		const bool checked = ReadCheckBox(IDC_CHK_HIDE_BROKEN);
		if (checked != m_settings.hideBrokenShortcuts)
		{
			m_settings.hideBrokenShortcuts = checked;
			SaveSettings(m_settings);
		}
		return 0;
	}

	LRESULT OnPreloadIconsChanged(UINT, int, CWindow, BOOL&)
	{
		const bool checked = ReadCheckBox(IDC_CHK_PRELOAD_ICONS);
		if (checked != m_settings.preloadIcons)
		{
			m_settings.preloadIcons = checked;
			SaveSettings(m_settings);
			// Fire on both directions: unchecking must stop a
			// preload that is already running, not only start it.
			if (m_onPreloadIconsChanged)
			{
				m_onPreloadIconsChanged();
			}
		}
		return 0;
	}

	LRESULT OnSimpleContextMenuChanged(UINT, int, CWindow, BOOL&)
	{
		const bool checked = ReadCheckBox(IDC_CHK_SIMPLE_CONTEXT_MENU);
		if (checked != m_settings.simpleContextMenu)
		{
			m_settings.simpleContextMenu = checked;
			SaveSettings(m_settings);
		}
		return 0;
	}

	// Re-applies all localized texts and control contents from the
	// current settings (used after a live language switch).
	void RefreshTexts()
	{
		SetWindowTextW(Loc().Get(L"settings.title").c_str());
		SetDlgItemTextW(IDCANCEL, Loc().Get(L"settings.close").c_str());

		SetDlgItemTextW(IDC_LBL_ICON_SIZE, Loc().Get(L"settings.icon_size").c_str());
		SetDlgItemTextW(IDC_LBL_LAYOUT, Loc().Get(L"settings.layout").c_str());
		SetDlgItemTextW(IDC_LBL_ANIMATION, Loc().Get(L"settings.animation").c_str());
		SetDlgItemTextW(IDC_LBL_BYPASS_KEY, Loc().Get(L"settings.bypass_key").c_str());
		SetDlgItemTextW(IDC_LBL_CLICK_MODE, Loc().Get(L"settings.click_mode").c_str());
		SetDlgItemTextW(IDC_LBL_LANGUAGE, Loc().Get(L"settings.language").c_str());
		SetDlgItemTextW(IDC_LBL_OPACITY, Loc().Get(L"settings.opacity").c_str());
		SetDlgItemTextW(IDC_LBL_BLUR, Loc().Get(L"settings.blur").c_str());
		SetDlgItemTextW(IDC_CHK_SHOW_LABELS, Loc().Get(L"settings.show_labels").c_str());
		SetDlgItemTextW(IDC_CHK_HIDE_BROKEN, Loc().Get(L"settings.hide_broken_shortcuts").c_str());
		SetDlgItemTextW(IDC_CHK_PRELOAD_ICONS, Loc().Get(L"settings.preload_icons").c_str());
		SetDlgItemTextW(IDC_CHK_SIMPLE_CONTEXT_MENU, Loc().Get(L"settings.simple_context_menu").c_str());
		SendMessageW(GetDlgItem(IDC_CHK_SHOW_LABELS), BM_SETCHECK,
			m_settings.showLabels ? BST_CHECKED : BST_UNCHECKED, 0);
		SendMessageW(GetDlgItem(IDC_CHK_HIDE_BROKEN), BM_SETCHECK,
			m_settings.hideBrokenShortcuts ? BST_CHECKED : BST_UNCHECKED, 0);
		SendMessageW(GetDlgItem(IDC_CHK_PRELOAD_ICONS), BM_SETCHECK,
			m_settings.preloadIcons ? BST_CHECKED : BST_UNCHECKED, 0);
		SendMessageW(GetDlgItem(IDC_CHK_SIMPLE_CONTEXT_MENU), BM_SETCHECK,
			m_settings.simpleContextMenu ? BST_CHECKED : BST_UNCHECKED, 0);

		FillCombo(IDC_COMBO_ICON_SIZE,
			{
				{ Loc().Get(L"settings.icon_size.explorer").c_str(), static_cast<DWORD>(IconSizeMode::Explorer) },
				{ Loc().Get(L"settings.icon_size.small").c_str(), static_cast<DWORD>(IconSizeMode::Small) },
				{ Loc().Get(L"settings.icon_size.medium").c_str(), static_cast<DWORD>(IconSizeMode::Medium) },
				{ Loc().Get(L"settings.icon_size.large").c_str(), static_cast<DWORD>(IconSizeMode::Large) }
			},
			static_cast<DWORD>(m_settings.iconSize));

		FillCombo(IDC_COMBO_LAYOUT,
			{
				{ Loc().Get(L"settings.layout.standard").c_str(), static_cast<DWORD>(LayoutMode::Standard) },
				{ Loc().Get(L"settings.layout.columns").c_str(), static_cast<DWORD>(LayoutMode::Columns) }
			},
			static_cast<DWORD>(m_settings.layout));

		FillCombo(IDC_COMBO_ANIMATION,
			{
				{ Loc().Get(L"settings.animation.off").c_str(), static_cast<DWORD>(AnimationSpeed::Off) },
				{ Loc().Get(L"settings.animation.slow").c_str(), static_cast<DWORD>(AnimationSpeed::Slow) },
				{ Loc().Get(L"settings.animation.normal").c_str(), static_cast<DWORD>(AnimationSpeed::Normal) },
				{ Loc().Get(L"settings.animation.fast").c_str(), static_cast<DWORD>(AnimationSpeed::Fast) }
			},
			static_cast<DWORD>(m_settings.animation));

		FillCombo(IDC_COMBO_BYPASS_KEY,
			{
				{ L"Ctrl", static_cast<DWORD>(BypassKey::Control) },
				{ L"Alt", static_cast<DWORD>(BypassKey::Alt) },
				{ L"Shift", static_cast<DWORD>(BypassKey::Shift) },
				{ Loc().Get(L"settings.bypass.none").c_str(), static_cast<DWORD>(BypassKey::None) }
			},
			static_cast<DWORD>(m_settings.bypassKey));

		FillCombo(IDC_COMBO_CLICK_MODE,
			{
				{ Loc().Get(L"settings.click_mode.double").c_str(), static_cast<DWORD>(ClickMode::Double) },
				{ Loc().Get(L"settings.click_mode.single").c_str(), static_cast<DWORD>(ClickMode::Single) }
			},
			static_cast<DWORD>(m_settings.clickMode));

		FillCombo(IDC_COMBO_LANGUAGE,
			{
				{ Loc().Get(L"settings.language.english").c_str(), static_cast<DWORD>(LanguageMode::English) },
				{ Loc().Get(L"settings.language.russian").c_str(), static_cast<DWORD>(LanguageMode::Russian) }
			},
			static_cast<DWORD>(m_settings.language));

		if (HWND slider = GetDlgItem(IDC_SLIDER_OPACITY))
		{
			SendMessageW(slider, TBM_SETRANGE, TRUE, MAKELPARAM(0, 100));
			SendMessageW(slider, TBM_SETPOS, TRUE,
				static_cast<LPARAM>(m_settings.popupBackgroundOpacity));
		}

		if (HWND slider = GetDlgItem(IDC_SLIDER_BLUR))
		{
			SendMessageW(slider, TBM_SETRANGE, TRUE, MAKELPARAM(0, 50));
			SendMessageW(slider, TBM_SETPOS, TRUE,
				static_cast<LPARAM>(m_settings.popupBackgroundBlurPx));
		}
	}

	void FillCombo(int controlId, std::initializer_list<std::pair<const WCHAR*, DWORD>> items, DWORD selectedValue)
	{
		HWND combo = GetDlgItem(controlId);
		if (combo == nullptr)
		{
			return;
		}
		SendMessageW(combo, CB_RESETCONTENT, 0, 0);
		int selectedIndex = 0;
		int index = 0;
		for (const auto& item : items)
		{
			const int inserted = static_cast<int>(SendMessageW(combo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(item.first)));
			if (inserted >= 0)
			{
				SendMessageW(combo, CB_SETITEMDATA, static_cast<WPARAM>(inserted), static_cast<LPARAM>(item.second));
				if (item.second == selectedValue)
				{
					selectedIndex = inserted;
				}
			}
			++index;
		}
		SendMessageW(combo, CB_SETCURSEL, static_cast<WPARAM>(selectedIndex), 0);
	}

	bool ReadCombo(int controlId, DWORD& value) const
	{
		HWND combo = GetDlgItem(controlId);
		if (combo == nullptr)
		{
			return false;
		}
		const LRESULT selected = SendMessageW(combo, CB_GETCURSEL, 0, 0);
		if (selected < 0)
		{
			return false;
		}
		const LRESULT data = SendMessageW(combo, CB_GETITEMDATA, static_cast<WPARAM>(selected), 0);
		value = static_cast<DWORD>(data);
		return true;
	}

	Settings& m_settings;
	const Localization* m_localization = nullptr;
	std::function<void()> m_onLanguageChanged;
	std::function<void()> m_onClosed;
	std::function<void()> m_onPreloadIconsChanged;
};
