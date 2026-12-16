#pragma once

#include <windows.h>
#include <atlwin.h>
#include <commctrl.h>
#include <commdlg.h>
#include <knownfolders.h>
#include <shlobj.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <cstdint>
#include <functional>
#include <initializer_list>
#include <string>
#include <utility>
#include <vector>

#include "AppSettings.h"
#include "IconCache.h"
#include "LayoutEngine.h"
#include "Localization.h"
#include "PopupBackdrop.h"
#include "RoundedRectMask.h"
#include "resource.h"

// Modeless settings dialog with live apply, organized in three tabs:
// General (click mode, bypass key, language and the behaviour
// checkboxes), Display (icon size, layout, animation duration
// slider, background transparency/blur and the labels toggle, with a live
// popup preview) and Exceptions (DOS-wildcard name patterns excluded
// from popup listings). Every change writes through to the shared
// Settings and saves immediately, so the user can keep the dialog
// open and test on the desktop. All controls live on the one dialog;
// showing a tab only toggles the visibility of its control group.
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

	BEGIN_MSG_MAP(SettingsDialog)
		MESSAGE_HANDLER(WM_INITDIALOG, OnInitDialog)
		MESSAGE_HANDLER(WM_CLOSE, OnClose)
		MESSAGE_HANDLER(WM_HSCROLL, OnHScroll)
		MESSAGE_HANDLER(WM_NOTIFY, OnNotify)
		MESSAGE_HANDLER(WM_CTLCOLORDLG, OnCtlColorBackground)
		MESSAGE_HANDLER(WM_CTLCOLORSTATIC, OnCtlColorBackground)
		MESSAGE_HANDLER(WM_CTLCOLORBTN, OnCtlColorBackground)
		MESSAGE_HANDLER(WM_DRAWITEM, OnDrawItem)
		MESSAGE_HANDLER(WM_TIMER, OnTimer)
		MESSAGE_HANDLER(WM_KEYDOWN, OnKeyDown)
		COMMAND_HANDLER(IDC_COMBO_ICON_SIZE, CBN_SELCHANGE, OnIconSizeChanged)
		COMMAND_HANDLER(IDC_COMBO_LAYOUT, CBN_SELCHANGE, OnLayoutChanged)
		COMMAND_HANDLER(IDC_COMBO_BYPASS_KEY, CBN_SELCHANGE, OnBypassKeyChanged)
		COMMAND_HANDLER(IDC_COMBO_LANGUAGE, CBN_SELCHANGE, OnLanguageChanged)
		COMMAND_HANDLER(IDC_RADIO_CLICK_DOUBLE, BN_CLICKED, OnClickModeRadio)
		COMMAND_HANDLER(IDC_RADIO_CLICK_SINGLE, BN_CLICKED, OnClickModeRadio)
		COMMAND_HANDLER(IDC_CHK_SHOW_LABELS, BN_CLICKED, OnShowLabelsChanged)
		COMMAND_HANDLER(IDC_CHK_HIDE_BROKEN, BN_CLICKED, OnHideBrokenChanged)
		COMMAND_HANDLER(IDC_CHK_PRELOAD_ICONS, BN_CLICKED, OnPreloadIconsChanged)
		COMMAND_HANDLER(IDC_CHK_SIMPLE_CONTEXT_MENU, BN_CLICKED, OnSimpleContextMenuChanged)
		COMMAND_HANDLER(IDC_CHK_RUN_AT_STARTUP, BN_CLICKED, OnRunAtStartupChanged)
		COMMAND_HANDLER(IDC_CHK_SHOW_SYSTEM_FILES, BN_CLICKED, OnShowSystemFilesChanged)
		COMMAND_HANDLER(IDC_CHK_SHOW_HIDDEN_FILES, BN_CLICKED, OnShowHiddenFilesChanged)
		COMMAND_HANDLER(IDC_CHK_OPEN_EXPLORER_ON_DOUBLE, BN_CLICKED, OnOpenExplorerOnDoubleChanged)
		COMMAND_HANDLER(IDC_COMBO_LABEL_SHADOW, CBN_SELCHANGE, OnLabelShadowChanged)
		COMMAND_HANDLER(IDC_COMBO_FONT_SMOOTHING, CBN_SELCHANGE, OnFontSmoothingChanged)
		COMMAND_HANDLER(IDC_COMBO_BACKGROUND_MODE, CBN_SELCHANGE, OnBackgroundModeChanged)
		COMMAND_HANDLER(IDC_CHK_CUSTOM_LABEL_COLOR, BN_CLICKED, OnCustomLabelColorChanged)
		COMMAND_ID_HANDLER(IDC_BTN_LABEL_COLOR, OnLabelColorButton)
		COMMAND_HANDLER(IDC_LIST_EXCEPTIONS, LBN_SELCHANGE, OnExceptionSelectionChanged)
		COMMAND_HANDLER(IDC_LIST_EXCEPTIONS, LBN_DBLCLK, OnExceptionDoubleClicked)
		COMMAND_ID_HANDLER(IDC_BTN_EXC_ADD, OnExceptionAdd)
		COMMAND_ID_HANDLER(IDC_BTN_EXC_EDIT, OnExceptionEdit)
		COMMAND_ID_HANDLER(IDC_BTN_EXC_DELETE, OnExceptionDelete)
		COMMAND_ID_HANDLER(IDOK, OnEnterPressed)
		COMMAND_ID_HANDLER(IDCANCEL, OnCloseButton)
	END_MSG_MAP()

private:
	enum TabPage : int
	{
		TabGeneral = 0,
		TabDisplay = 1,
		TabExceptions = 2
	};

	static constexpr UINT_PTR kPreviewTimerId = 1;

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

	LRESULT OnCloseButton(WORD, WORD, HWND, BOOL&)
	{
		DestroyWindow();
		return 0;
	}

	// Enter (the default-button command IsDialogMessage synthesizes)
	// in the exception edit commits the pattern instead of doing
	// nothing.
	LRESULT OnEnterPressed(WORD, WORD, HWND, BOOL& handled)
	{
		if (::GetFocus() == GetDlgItem(IDC_EDIT_EXCEPTION))
		{
			CommitExceptionEdit();
			handled = TRUE;
		}
		return 0;
	}

	LRESULT OnKeyDown(UINT, WPARAM wParam, LPARAM, BOOL& handled)
	{
		if (wParam == VK_RETURN && ::GetFocus() == GetDlgItem(IDC_EDIT_EXCEPTION))
		{
			CommitExceptionEdit();
			handled = TRUE;
			return 0;
		}
		handled = FALSE;
		return 0;
	}

	LRESULT OnNotify(UINT, WPARAM, LPARAM lParam, BOOL& handled)
	{
		const NMHDR* header = reinterpret_cast<const NMHDR*>(lParam);
		if (header != nullptr && header->idFrom == IDC_TAB_SETTINGS &&
			header->code == TCN_SELCHANGE)
		{
			SetActivePage(TabCtrl_GetCurSel(header->hwndFrom), true);
			handled = TRUE;
			return 0;
		}
		handled = FALSE;
		return 0;
	}

	// Labels/buttons get the tab body's own (white) background so
	// their rectangles are invisible on it — the text backgrounds
	// are effectively transparent over the default tab page color.
	LRESULT OnCtlColorBackground(UINT, WPARAM wParam, LPARAM, BOOL& handled)
	{
		::SetBkColor(reinterpret_cast<HDC>(wParam), ::GetSysColor(COLOR_WINDOW));
		handled = TRUE;
		return reinterpret_cast<LRESULT>(::GetSysColorBrush(COLOR_WINDOW));
	}

	LRESULT OnTimer(UINT, WPARAM wParam, LPARAM, BOOL& handled)
	{
		if (wParam != kPreviewTimerId)
		{
			handled = FALSE;
			return 0;
		}
		const ULONGLONG elapsed = GetTickCount64() >= m_previewAnimStartTick
			? GetTickCount64() - m_previewAnimStartTick : 0;
		InvalidatePreview();
		if (m_settings.animationDurationMs <= 0 ||
			elapsed >= static_cast<ULONGLONG>(m_settings.animationDurationMs))
		{
			::KillTimer(m_hWnd, kPreviewTimerId);
			m_previewAnimRunning = false;
			InvalidatePreview();
		}
		handled = TRUE;
		return 0;
	}

	LRESULT OnDrawItem(UINT, WPARAM, LPARAM lParam, BOOL& handled)
	{
		const DRAWITEMSTRUCT* item = reinterpret_cast<const DRAWITEMSTRUCT*>(lParam);
		if (item == nullptr)
		{
			handled = FALSE;
			return 0;
		}
		if (item->CtlID == IDC_BTN_LABEL_COLOR)
		{
			DrawLabelColorSwatch(item);
			handled = TRUE;
			return TRUE;
		}
		if (item->CtlID != IDC_PREVIEW)
		{
			handled = FALSE;
			return 0;
		}
		DrawPreview(item->hDC, item->rcItem);
		handled = TRUE;
		return TRUE;
	}

	void DrawLabelColorSwatch(const DRAWITEMSTRUCT* item)
	{
		const bool disabled = (item->itemState & ODS_DISABLED) != 0;
		const COLORREF color = disabled ? RGB(240, 240, 240)
			: (m_settings.customLabelColor ? m_settings.labelColor : RGB(255, 255, 255));
		HBRUSH brush = ::CreateSolidBrush(color);
		if (brush != nullptr)
		{
			::FillRect(item->hDC, &item->rcItem, brush);
			::DeleteObject(brush);
		}
		HBRUSH frameBrush = ::CreateSolidBrush(RGB(0, 0, 0));
		if (frameBrush != nullptr)
		{
			::FrameRect(item->hDC, &item->rcItem, frameBrush);
			::DeleteObject(frameBrush);
		}
	}

	LRESULT OnHScroll(UINT, WPARAM wParam, LPARAM lParam, BOOL& handled)
	{
		const HWND slider = reinterpret_cast<HWND>(lParam);
		const int code = LOWORD(wParam);
		if (slider == GetDlgItem(IDC_SLIDER_ANIMATION))
		{
			const int position = static_cast<int>(SendMessageW(slider, TBM_GETPOS, 0, 0));
			if (position >= kMinAnimationDurationMs &&
				IsValidAnimationDurationMs(static_cast<DWORD>(position)))
			{
				if (position != m_settings.animationDurationMs)
				{
					m_settings.animationDurationMs = position;
					SaveSettings(m_settings);
				}
				UpdateAnimationValueText();
				// Replay the preview animation on release/keyboard
				// steps, not on every thumb-track tick while dragging.
				if (code != TB_THUMBTRACK)
				{
					StartPreviewAnimation();
				}
				else
				{
					InvalidatePreview();
				}
			}
			return 0;
		}
		if (slider == GetDlgItem(IDC_SLIDER_TRANSPARENCY))
		{
			const int position = static_cast<int>(SendMessageW(slider, TBM_GETPOS, 0, 0));
			if (position >= 0 && position <= 100 && position != m_settings.popupBackgroundTransparency)
			{
				m_settings.popupBackgroundTransparency = position;
				SaveSettings(m_settings);
				UpdateTransparencyValueText();
				InvalidatePreview();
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
				UpdateBlurValueText();
				InvalidatePreview();
			}
			return 0;
		}
		if (slider == GetDlgItem(IDC_SLIDER_POPUP_DELAY))
		{
			const int position = static_cast<int>(SendMessageW(slider, TBM_GETPOS, 0, 0));
			if (IsValidSinglePopupDelayMs(static_cast<DWORD>(position >= 0 ? position : -1)) &&
				position != m_settings.singlePopupDelayMs)
			{
				m_settings.singlePopupDelayMs = position;
				SaveSettings(m_settings);
				UpdatePopupDelayValueText();
			}
			return 0;
		}
		if (slider == GetDlgItem(IDC_SLIDER_SPACING))
		{
			const int position = static_cast<int>(SendMessageW(slider, TBM_GETPOS, 0, 0));
			if (IsValidTileSpacingPx(position) && position != m_settings.tileSpacingPx)
			{
				m_settings.tileSpacingPx = position;
				SaveSettings(m_settings);
				UpdateSpacingValueText();
				InvalidatePreview();
			}
			return 0;
		}
		handled = FALSE;
		return 0;
	}

	LRESULT OnLanguageChanged(UINT, int, CWindow, BOOL&)
	{
		DWORD index = 0;
		if (ReadCombo(IDC_COMBO_LANGUAGE, index) && static_cast<size_t>(index) < m_languages.size())
		{
			const std::wstring language = m_languages[index].code;
			if (!LanguageCodeEquals(language, m_settings.language))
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

	LRESULT OnIconSizeChanged(UINT, int, CWindow, BOOL&)
	{
		DWORD value = 0;
		if (ReadCombo(IDC_COMBO_ICON_SIZE, value) && IsValidIconSizeMode(value))
		{
			m_settings.iconSize = static_cast<IconSizeMode>(value);
			SaveSettings(m_settings);
			InvalidatePreview();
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
			InvalidatePreview();
		}
		return 0;
	}

	LRESULT OnBackgroundModeChanged(UINT, int, CWindow, BOOL&)
	{
		DWORD value = 0;
		if (ReadCombo(IDC_COMBO_BACKGROUND_MODE, value) && IsValidPopupBackgroundMode(value))
		{
			const auto mode = static_cast<PopupBackgroundMode>(value);
			// The DWM item is only offered when the backdrop is
			// available; guard anyway so a stored/selected value
			// can never enable it on an unsupported system.
			if (mode == PopupBackgroundMode::DwmAcrylic && !IsDwmBackdropAvailable())
			{
				return 0;
			}
			m_settings.popupBackgroundMode = mode;
			SaveSettings(m_settings);
			UpdateBackgroundControlsEnabled();
			InvalidatePreview();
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

	LRESULT OnClickModeRadio(UINT, int, CWindow, BOOL&)
	{
		const bool doubleChecked =
			SendMessageW(GetDlgItem(IDC_RADIO_CLICK_DOUBLE), BM_GETCHECK, 0, 0) == BST_CHECKED;
		const auto mode = doubleChecked ? ClickMode::Double : ClickMode::Single;
		if (mode != m_settings.clickMode)
		{
			m_settings.clickMode = mode;
			SaveSettings(m_settings);
		}
		// "Open in Explorer on double-click" only applies to the
		// single-click mode.
		::EnableWindow(GetDlgItem(IDC_CHK_OPEN_EXPLORER_ON_DOUBLE),
			mode == ClickMode::Single ? TRUE : FALSE);
		UpdatePopupDelayEnabled();
		return 0;
	}

	bool ReadCheckBox(int controlId) const
	{
		return SendMessageW(GetDlgItem(controlId), BM_GETCHECK, 0, 0) == BST_CHECKED;
	}

	void SetCheckBox(int controlId, bool checked)
	{
		SendMessageW(GetDlgItem(controlId), BM_SETCHECK,
			checked ? BST_CHECKED : BST_UNCHECKED, 0);
	}

	// The listing filters decide which entries a popup shows and which
	// of them the background preload warms, so changing one drops the
	// cached icons: the next popup extracts them again for the new
	// listing (see IconCache.h — icons are otherwise revalidated
	// against the item's own file stamp on every call).
	static void InvalidateIconsForFilterChange()
	{
		ClearShellIconCache();
	}

	LRESULT OnShowLabelsChanged(UINT, int, CWindow, BOOL&)
	{
		const bool checked = ReadCheckBox(IDC_CHK_SHOW_LABELS);
		if (checked != m_settings.showLabels)
		{
			m_settings.showLabels = checked;
			SaveSettings(m_settings);
			InvalidatePreview();
		}
		return 0;
	}

	LRESULT OnLabelShadowChanged(UINT, int, CWindow, BOOL&)
	{
		DWORD value = 0;
		if (ReadCombo(IDC_COMBO_LABEL_SHADOW, value) && IsValidLabelShadowMode(value))
		{
			m_settings.labelShadow = static_cast<LabelShadowMode>(value);
			SaveSettings(m_settings);
			InvalidatePreview();
		}
		return 0;
	}

	LRESULT OnFontSmoothingChanged(UINT, int, CWindow, BOOL&)
	{
		DWORD value = 0;
		if (ReadCombo(IDC_COMBO_FONT_SMOOTHING, value) && IsValidFontSmoothingMode(value))
		{
			m_settings.fontSmoothing = static_cast<FontSmoothingMode>(value);
			SaveSettings(m_settings);
			InvalidatePreview();
		}
		return 0;
	}

	LRESULT OnCustomLabelColorChanged(UINT, int, CWindow, BOOL&)
	{
		const bool checked = ReadCheckBox(IDC_CHK_CUSTOM_LABEL_COLOR);
		if (checked != m_settings.customLabelColor)
		{
			m_settings.customLabelColor = checked;
			SaveSettings(m_settings);
		}
		::EnableWindow(GetDlgItem(IDC_BTN_LABEL_COLOR), checked ? TRUE : FALSE);
		::InvalidateRect(GetDlgItem(IDC_BTN_LABEL_COLOR), nullptr, TRUE);
		InvalidatePreview();
		return 0;
	}

	LRESULT OnLabelColorButton(WORD, WORD, HWND, BOOL&)
	{
		CHOOSECOLORW chooseColor{};
		chooseColor.lStructSize = sizeof(chooseColor);
		chooseColor.hwndOwner = m_hWnd;
		chooseColor.rgbResult = m_settings.labelColor;
		chooseColor.lpCustColors = m_customColors;
		chooseColor.Flags = CC_RGBINIT | CC_FULLOPEN;
		if (::ChooseColorW(&chooseColor))
		{
			m_settings.labelColor = chooseColor.rgbResult;
			m_settings.customLabelColor = true;
			SaveSettings(m_settings);
			SetCheckBox(IDC_CHK_CUSTOM_LABEL_COLOR, true);
			::EnableWindow(GetDlgItem(IDC_BTN_LABEL_COLOR), TRUE);
			::InvalidateRect(GetDlgItem(IDC_BTN_LABEL_COLOR), nullptr, TRUE);
			InvalidatePreview();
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
			InvalidateIconsForFilterChange();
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

	LRESULT OnRunAtStartupChanged(UINT, int, CWindow, BOOL&)
	{
		const bool checked = ReadCheckBox(IDC_CHK_RUN_AT_STARTUP);
		if (SetRunAtStartup(checked))
		{
			m_settings.runAtStartup = checked;
			SaveSettings(m_settings);
		}
		else
		{
			// Registry write failed: show the real state again.
			const bool actual = IsRunAtStartupEnabled();
			m_settings.runAtStartup = actual;
			SetCheckBox(IDC_CHK_RUN_AT_STARTUP, actual);
		}
		return 0;
	}

	LRESULT OnShowSystemFilesChanged(UINT, int, CWindow, BOOL&)
	{
		const bool checked = ReadCheckBox(IDC_CHK_SHOW_SYSTEM_FILES);
		if (checked != m_settings.showSystemFiles)
		{
			m_settings.showSystemFiles = checked;
			SaveSettings(m_settings);
			InvalidateIconsForFilterChange();
		}
		return 0;
	}

	LRESULT OnShowHiddenFilesChanged(UINT, int, CWindow, BOOL&)
	{
		const bool checked = ReadCheckBox(IDC_CHK_SHOW_HIDDEN_FILES);
		if (checked != m_settings.showHiddenFiles)
		{
			m_settings.showHiddenFiles = checked;
			SaveSettings(m_settings);
			InvalidateIconsForFilterChange();
		}
		return 0;
	}

	LRESULT OnOpenExplorerOnDoubleChanged(UINT, int, CWindow, BOOL&)
	{
		const bool checked = ReadCheckBox(IDC_CHK_OPEN_EXPLORER_ON_DOUBLE);
		if (checked != m_settings.openInExplorerOnDoubleClick)
		{
			m_settings.openInExplorerOnDoubleClick = checked;
			SaveSettings(m_settings);
		}
		UpdatePopupDelayEnabled();
		return 0;
	}

	// --- Exceptions tab ---

	static std::wstring TrimPatternText(const std::wstring& value)
	{
		size_t begin = 0;
		while (begin < value.size() && (value[begin] == L' ' || value[begin] == L'\t' ||
			value[begin] == L'\r' || value[begin] == L'\n'))
		{
			++begin;
		}
		size_t end = value.size();
		while (end > begin && (value[end - 1] == L' ' || value[end - 1] == L'\t' ||
			value[end - 1] == L'\r' || value[end - 1] == L'\n'))
		{
			--end;
		}
		return value.substr(begin, end - begin);
	}

	int SelectedExceptionIndex() const
	{
		const LRESULT selected = SendMessageW(GetDlgItem(IDC_LIST_EXCEPTIONS), LB_GETCURSEL, 0, 0);
		if (selected < 0 || selected >= static_cast<LRESULT>(m_settings.exceptionPatterns.size()))
		{
			return -1;
		}
		return static_cast<int>(selected);
	}

	void RefreshExceptionsList()
	{
		HWND list = GetDlgItem(IDC_LIST_EXCEPTIONS);
		if (list == nullptr)
		{
			return;
		}
		SendMessageW(list, LB_RESETCONTENT, 0, 0);
		for (const std::wstring& pattern : m_settings.exceptionPatterns)
		{
			SendMessageW(list, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(pattern.c_str()));
		}
		m_editingExceptionIndex = -1;
		SetDlgItemTextW(IDC_EDIT_EXCEPTION, L"");
		SetDlgItemTextW(IDC_BTN_EXC_ADD, Loc().Get(L"settings.exc_add").c_str());
	}

	void CancelExceptionEdit()
	{
		m_editingExceptionIndex = -1;
		SetDlgItemTextW(IDC_EDIT_EXCEPTION, L"");
		SetDlgItemTextW(IDC_BTN_EXC_ADD, Loc().Get(L"settings.exc_add").c_str());
	}

	void BeginEditSelectedException()
	{
		const int selected = SelectedExceptionIndex();
		if (selected < 0)
		{
			return;
		}
		m_editingExceptionIndex = selected;
		SetDlgItemTextW(IDC_EDIT_EXCEPTION,
			m_settings.exceptionPatterns[static_cast<size_t>(selected)].c_str());
		SetDlgItemTextW(IDC_BTN_EXC_ADD, Loc().Get(L"settings.exc_save").c_str());
		HWND edit = GetDlgItem(IDC_EDIT_EXCEPTION);
		if (edit != nullptr)
		{
			::SetFocus(edit);
			SendMessageW(edit, EM_SETSEL, 0, static_cast<LPARAM>(-1));
		}
	}

	void CommitExceptionEdit()
	{
		WCHAR buffer[512] = {};
		if (::GetDlgItemTextW(m_hWnd, IDC_EDIT_EXCEPTION, buffer, static_cast<int>(std::size(buffer))) <= 0)
		{
			return;
		}
		const std::wstring pattern = TrimPatternText(buffer);
		if (pattern.empty())
		{
			return;
		}
		for (size_t i = 0; i < m_settings.exceptionPatterns.size(); ++i)
		{
			if (static_cast<int>(i) != m_editingExceptionIndex &&
				_wcsicmp(m_settings.exceptionPatterns[i].c_str(), pattern.c_str()) == 0)
			{
				return; // Duplicate (case-insensitive): keep editing.
			}
		}
		if (m_editingExceptionIndex >= 0 &&
			m_editingExceptionIndex < static_cast<int>(m_settings.exceptionPatterns.size()))
		{
			m_settings.exceptionPatterns[static_cast<size_t>(m_editingExceptionIndex)] = pattern;
		}
		else
		{
			m_settings.exceptionPatterns.push_back(pattern);
		}
		SaveSettings(m_settings);
		InvalidateIconsForFilterChange();
		RefreshExceptionsList();
	}

	LRESULT OnExceptionSelectionChanged(UINT, int, CWindow, BOOL&)
	{
		// Moving the selection abandons an in-progress edit.
		if (m_editingExceptionIndex >= 0)
		{
			CancelExceptionEdit();
		}
		return 0;
	}

	LRESULT OnExceptionDoubleClicked(UINT, int, CWindow, BOOL&)
	{
		BeginEditSelectedException();
		return 0;
	}

	LRESULT OnExceptionAdd(WORD, WORD, HWND, BOOL&)
	{
		CommitExceptionEdit();
		return 0;
	}

	LRESULT OnExceptionEdit(WORD, WORD, HWND, BOOL&)
	{
		BeginEditSelectedException();
		return 0;
	}

	LRESULT OnExceptionDelete(WORD, WORD, HWND, BOOL&)
	{
		const int selected = SelectedExceptionIndex();
		if (selected < 0)
		{
			return 0;
		}
		m_settings.exceptionPatterns.erase(
			m_settings.exceptionPatterns.begin() + selected);
		SaveSettings(m_settings);
		InvalidateIconsForFilterChange();
		RefreshExceptionsList();
		const int count = static_cast<int>(m_settings.exceptionPatterns.size());
		if (count > 0)
		{
			SendMessageW(GetDlgItem(IDC_LIST_EXCEPTIONS), LB_SETCURSEL,
				static_cast<WPARAM>(std::min(selected, count - 1)), 0);
		}
		return 0;
	}

	// --- Tab page visibility ---

	void SetActivePage(int tab, bool playPreviewAnimation)
	{
		if (tab < TabGeneral || tab > TabExceptions)
		{
			tab = TabGeneral;
		}
		m_activeTab = tab;
		if (HWND tabControl = GetDlgItem(IDC_TAB_SETTINGS))
		{
			TabCtrl_SetCurSel(tabControl, tab);
		}
		const auto showGroup = [this](std::initializer_list<int> controlIds, bool show)
		{
			for (const int controlId : controlIds)
			{
				if (HWND control = GetDlgItem(controlId))
				{
					::ShowWindow(control, show ? SW_SHOW : SW_HIDE);
				}
			}
		};
		showGroup({
			IDC_GRP_CLICK_MODE, IDC_RADIO_CLICK_DOUBLE, IDC_RADIO_CLICK_SINGLE,
			IDC_CHK_OPEN_EXPLORER_ON_DOUBLE, IDC_LBL_POPUP_DELAY,
			IDC_SLIDER_POPUP_DELAY, IDC_LBL_POPUP_DELAY_VALUE,
			IDC_LBL_BYPASS_KEY, IDC_COMBO_BYPASS_KEY,
			IDC_LBL_LANGUAGE, IDC_COMBO_LANGUAGE, IDC_CHK_SIMPLE_CONTEXT_MENU,
			IDC_CHK_HIDE_BROKEN, IDC_CHK_PRELOAD_ICONS, IDC_CHK_RUN_AT_STARTUP,
			IDC_CHK_SHOW_SYSTEM_FILES, IDC_CHK_SHOW_HIDDEN_FILES },
			tab == TabGeneral);
		showGroup({
			IDC_LBL_ICON_SIZE, IDC_COMBO_ICON_SIZE, IDC_LBL_LAYOUT, IDC_COMBO_LAYOUT,
			IDC_LBL_ANIMATION, IDC_SLIDER_ANIMATION, IDC_LBL_ANIMATION_VALUE,
			IDC_LBL_TRANSPARENCY, IDC_SLIDER_TRANSPARENCY, IDC_LBL_TRANSPARENCY_VALUE,
			IDC_LBL_BLUR, IDC_SLIDER_BLUR, IDC_LBL_BLUR_VALUE,
			IDC_CHK_SHOW_LABELS, IDC_LBL_LABEL_SHADOW, IDC_COMBO_LABEL_SHADOW,
			IDC_CHK_CUSTOM_LABEL_COLOR, IDC_BTN_LABEL_COLOR,
			IDC_LBL_SPACING, IDC_SLIDER_SPACING, IDC_LBL_SPACING_VALUE,
			IDC_LBL_FONT_SMOOTHING, IDC_COMBO_FONT_SMOOTHING,
			IDC_LBL_BACKGROUND_MODE, IDC_COMBO_BACKGROUND_MODE,
			IDC_GRP_PREVIEW, IDC_PREVIEW },
			tab == TabDisplay);
		showGroup({
			IDC_LBL_EXCEPTIONS_HINT, IDC_LIST_EXCEPTIONS, IDC_EDIT_EXCEPTION,
			IDC_BTN_EXC_ADD, IDC_BTN_EXC_EDIT, IDC_BTN_EXC_DELETE },
			tab == TabExceptions);

		if (tab != TabDisplay)
		{
			::KillTimer(m_hWnd, kPreviewTimerId);
			m_previewAnimRunning = false;
		}
		else if (playPreviewAnimation)
		{
			StartPreviewAnimation();
		}
	}

	// --- Live preview (Display tab) ---

	void InvalidatePreview()
	{
		if (HWND preview = GetDlgItem(IDC_PREVIEW))
		{
			::InvalidateRect(preview, nullptr, FALSE);
		}
	}

	void StartPreviewAnimation()
	{
		if (m_settings.animationDurationMs <= 0)
		{
			m_previewAnimRunning = false;
			InvalidatePreview();
			return;
		}
		m_previewAnimStartTick = GetTickCount64();
		m_previewAnimRunning = true;
		::SetTimer(m_hWnd, kPreviewTimerId, 16, nullptr);
		InvalidatePreview();
	}

	void UpdateAnimationValueText()
	{
		const std::wstring text = m_settings.animationDurationMs <= 0
			? Loc().Get(L"settings.animation.off")
			: std::to_wstring(m_settings.animationDurationMs) + L" ms";
		SetDlgItemTextW(IDC_LBL_ANIMATION_VALUE, text.c_str());
	}

	// Formats a 0..100 percent value as a 0..1 fraction ("0.79").
	static std::wstring FormatFraction01(int percent)
	{
		percent = std::max(0, std::min(100, percent));
		std::wstring text = std::to_wstring(percent / 100) + L".";
		const int remainder = percent % 100;
		if (remainder < 10)
		{
			text += L"0";
		}
		text += std::to_wstring(remainder);
		return text;
	}

	void UpdateTransparencyValueText()
	{
		SetDlgItemTextW(IDC_LBL_TRANSPARENCY_VALUE,
			FormatFraction01(m_settings.popupBackgroundTransparency).c_str());
	}

	void UpdateBlurValueText()
	{
		// Blur radius 0..50 px shown normalized onto 0..1.
		SetDlgItemTextW(IDC_LBL_BLUR_VALUE,
			FormatFraction01(m_settings.popupBackgroundBlurPx * 2).c_str());
	}

	void UpdateSpacingValueText()
	{
		const int value = m_settings.tileSpacingPx;
		const std::wstring text = value > 0
			? L"+" + std::to_wstring(value) + L" px"
			: std::to_wstring(value) + L" px";
		SetDlgItemTextW(IDC_LBL_SPACING_VALUE, text.c_str());
	}

	void UpdatePopupDelayValueText()
	{
		SetDlgItemTextW(IDC_LBL_POPUP_DELAY_VALUE,
			(std::to_wstring(m_settings.singlePopupDelayMs) + L" ms").c_str());
	}

	// The transparency/blur sliders only apply to the Legacy
	// snapshot backdrop; the DWM acrylic material has its own
	// fixed tint and blur, so in DWM mode they are greyed out
	// (their values are kept for when Legacy is selected again).
	void UpdateBackgroundControlsEnabled()
	{
		// The background mode selector is only meaningful where DWM
		// acrylic exists (Windows 11); on unsupported systems (Windows 10)
		// it shows Legacy disabled.
		::EnableWindow(GetDlgItem(IDC_COMBO_BACKGROUND_MODE),
			IsDwmBackdropAvailable() ? TRUE : FALSE);
		const bool enabled = !ShouldUseDwmBackdrop(m_settings.popupBackgroundMode);
		::EnableWindow(GetDlgItem(IDC_LBL_TRANSPARENCY), enabled ? TRUE : FALSE);
		::EnableWindow(GetDlgItem(IDC_SLIDER_TRANSPARENCY), enabled ? TRUE : FALSE);
		::EnableWindow(GetDlgItem(IDC_LBL_TRANSPARENCY_VALUE), enabled ? TRUE : FALSE);
		::EnableWindow(GetDlgItem(IDC_LBL_BLUR), enabled ? TRUE : FALSE);
		::EnableWindow(GetDlgItem(IDC_SLIDER_BLUR), enabled ? TRUE : FALSE);
		::EnableWindow(GetDlgItem(IDC_LBL_BLUR_VALUE), enabled ? TRUE : FALSE);
	}

	// The delay slider only matters in Single mode with
	// "open in Explorer on double-click" checked.
	void UpdatePopupDelayEnabled()
	{
		const bool enabled = m_settings.clickMode == ClickMode::Single &&
			m_settings.openInExplorerOnDoubleClick;
		::EnableWindow(GetDlgItem(IDC_LBL_POPUP_DELAY), enabled ? TRUE : FALSE);
		::EnableWindow(GetDlgItem(IDC_SLIDER_POPUP_DELAY), enabled ? TRUE : FALSE);
		::EnableWindow(GetDlgItem(IDC_LBL_POPUP_DELAY_VALUE), enabled ? TRUE : FALSE);
	}

	struct PreviewEntry
	{
		std::wstring name;
		HICON icon = nullptr;
	};

	void EnsurePreviewEntries()
	{
		if (m_previewBuilt)
		{
			return;
		}
		m_previewBuilt = true;

		std::wstring desktopPath;
		PWSTR knownPath = nullptr;
		if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Desktop, 0, nullptr, &knownPath)) &&
			knownPath != nullptr)
		{
			desktopPath = knownPath;
			CoTaskMemFree(knownPath);
		}

		if (!desktopPath.empty())
		{
			std::wstring pattern = desktopPath;
			if (!pattern.empty() && pattern.back() != L'\\' && pattern.back() != L'/')
			{
				pattern += L'\\';
			}
			pattern += L'*';
			WIN32_FIND_DATAW data{};
			HANDLE find = FindFirstFileW(pattern.c_str(), &data);
			if (find != INVALID_HANDLE_VALUE)
			{
				std::wstring base = pattern.substr(0, pattern.size() - 1);
				do
				{
					if (wcscmp(data.cFileName, L".") == 0 || wcscmp(data.cFileName, L"..") == 0 ||
						(data.dwFileAttributes & FILE_ATTRIBUTE_HIDDEN) != 0)
					{
						continue;
					}
					PreviewEntry entry;
					entry.name = data.cFileName;
					if (entry.name.size() > 4 &&
						_wcsicmp(entry.name.c_str() + entry.name.size() - 4, L".lnk") == 0)
					{
						entry.name.resize(entry.name.size() - 4);
					}
					const bool isDirectory =
						(data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
					entry.icon = GetShellIcon(base + data.cFileName, isDirectory, 48);
					m_previewEntries.push_back(entry);
				}
				while (FindNextFileW(find, &data) && m_previewEntries.size() < 6);
				FindClose(find);
			}
		}

		// Pad with sample names so the preview always shows a popup.
		const wchar_t* sampleNames[] = { L"Documents", L"Photo.png", L"Music", L"Notes.txt", L"Archive.zip", L"Project" };
		for (const wchar_t* sampleName : sampleNames)
		{
			if (m_previewEntries.size() >= 6)
			{
				break;
			}
			PreviewEntry entry;
			entry.name = sampleName;
			entry.icon = GetShellIcon(desktopPath.empty() ? L"C:\\Windows" : desktopPath,
				wcscmp(sampleName, L"Documents") == 0 || wcscmp(sampleName, L"Music") == 0 ||
				wcscmp(sampleName, L"Project") == 0, 48);
			m_previewEntries.push_back(entry);
		}
	}

	static bool PreviewUsesDarkTheme()
	{
		DWORD lightTheme = 1;
		DWORD size = sizeof(lightTheme);
		const LSTATUS status = RegGetValueW(HKEY_CURRENT_USER,
			L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
			L"AppsUseLightTheme", RRF_RT_REG_DWORD, nullptr,
			reinterpret_cast<PVOID>(&lightTheme), &size);
		return status == ERROR_SUCCESS && lightTheme == 0;
	}

	struct PreviewPixel
	{
		uint8_t b = 0;
		uint8_t g = 0;
		uint8_t r = 0;
		uint8_t a = 255;
	};

	// One horizontal + one vertical box-blur pass over the synthetic
	// scene, radius scaled down to preview size. Mirrors the real
	// backdrop effect closely enough for a live preview.
	static void BlurPreviewPixels(std::vector<PreviewPixel>& pixels, int width, int height, int radius)
	{
		if (radius <= 0 || width <= 0 || height <= 0)
		{
			return;
		}
		std::vector<PreviewPixel> tmp(pixels.size());
		const auto clampIndex = [](int value, int low, int high)
		{
			return std::max(low, std::min(value, high));
		};
		const int divisor = 2 * radius + 1;
		for (int y = 0; y < height; ++y)
		{
			const PreviewPixel* row = &pixels[static_cast<size_t>(y) * static_cast<size_t>(width)];
			PreviewPixel* outRow = &tmp[static_cast<size_t>(y) * static_cast<size_t>(width)];
			int sumR = 0, sumG = 0, sumB = 0;
			for (int k = -radius; k <= radius; ++k)
			{
				const PreviewPixel& pixel = row[clampIndex(k, 0, width - 1)];
				sumR += pixel.r; sumG += pixel.g; sumB += pixel.b;
			}
			for (int x = 0; x < width; ++x)
			{
				outRow[x].r = static_cast<uint8_t>(sumR / divisor);
				outRow[x].g = static_cast<uint8_t>(sumG / divisor);
				outRow[x].b = static_cast<uint8_t>(sumB / divisor);
				outRow[x].a = 255;
				const PreviewPixel& sub = row[clampIndex(x - radius, 0, width - 1)];
				const PreviewPixel& add = row[clampIndex(x + radius + 1, 0, width - 1)];
				sumR += add.r - sub.r; sumG += add.g - sub.g; sumB += add.b - sub.b;
			}
		}
		for (int y = 0; y < height; ++y)
		{
			for (int x = 0; x < width; ++x)
			{
				int sumR = 0, sumG = 0, sumB = 0;
				for (int k = -radius; k <= radius; ++k)
				{
					const PreviewPixel& pixel = tmp[static_cast<size_t>(clampIndex(y + k, 0, height - 1)) * static_cast<size_t>(width) + static_cast<size_t>(x)];
					sumR += pixel.r; sumG += pixel.g; sumB += pixel.b;
				}
				PreviewPixel& out = pixels[static_cast<size_t>(y) * static_cast<size_t>(width) + static_cast<size_t>(x)];
				out.r = static_cast<uint8_t>(sumR / divisor);
				out.g = static_cast<uint8_t>(sumG / divisor);
				out.b = static_cast<uint8_t>(sumB / divisor);
				out.a = 255;
			}
		}
	}

	double PreviewEasedProgress(int index) const
	{
		if (!m_previewAnimRunning || m_previewEntries.empty() ||
			m_settings.animationDurationMs <= 0)
		{
			return 1.0;
		}
		const ULONGLONG now = GetTickCount64();
		const ULONGLONG elapsed = now >= m_previewAnimStartTick ? now - m_previewAnimStartTick : 0;
		const int count = static_cast<int>(m_previewEntries.size());
		const int duration = std::max(1, m_settings.animationDurationMs);
		int staggerMs = 0;
		if (count > 1)
		{
			staggerMs = std::min(24, duration / (count * 2 + 1));
		}
		const int staggerTotal = staggerMs * std::max(0, count - 1);
		int itemDuration = duration - staggerTotal;
		if (itemDuration < 50)
		{
			itemDuration = 50;
			staggerMs = 0;
		}
		const ULONGLONG itemStart = static_cast<ULONGLONG>(index * staggerMs);
		double progress = 0.0;
		if (elapsed > itemStart)
		{
			progress = static_cast<double>(elapsed - itemStart) / static_cast<double>(itemDuration);
		}
		progress = std::max(0.0, std::min(1.0, progress));
		return EaseOutCubic(progress);
	}

	void DrawPreview(HDC dc, const RECT& rc)
	{
		EnsurePreviewEntries();
		const int width = std::max(1, static_cast<int>(rc.right - rc.left));
		const int height = std::max(1, static_cast<int>(rc.bottom - rc.top));

		COLORREF backgroundColor = RGB(249, 249, 249);
		COLORREF borderColor = RGB(205, 205, 205);
		COLORREF textColor = RGB(17, 17, 17);
		if (PreviewUsesDarkTheme())
		{
			backgroundColor = RGB(43, 43, 43);
			borderColor = RGB(90, 90, 90);
			textColor = RGB(245, 245, 245);
		}
		textColor = ResolveLabelColor(m_settings, textColor);
		const bool labelShadow = ResolveLabelShadow(m_settings.labelShadow);
		const bool fontSmoothing = ResolveFontSmoothing(m_settings.fontSmoothing);
		// In DWM mode the real backdrop is the system acrylic
		// material (fixed blur/tint, live), so the preview shows a
		// fixed approximation of it and greys the sliders out.
		const bool dwmPreview = ShouldUseDwmBackdrop(m_settings.popupBackgroundMode);

		// Synthetic "desktop behind the popup": a gradient sky with a
		// sun and hard-edged hills, so the blur slider visibly
		// softens it and the transparency slider visibly shows more or
		// less of it through the popup background.
		std::vector<PreviewPixel> pixels(static_cast<size_t>(width) * static_cast<size_t>(height));
		const int sunX = width * 3 / 4;
		const int sunY = height / 5;
		const int sunR = std::max(6, std::min(width, height) / 6);
		for (int y = 0; y < height; ++y)
		{
			const double t = height > 1 ? static_cast<double>(y) / (height - 1) : 0.0;
			for (int x = 0; x < width; ++x)
			{
				PreviewPixel pixel;
				pixel.r = static_cast<uint8_t>(70 + static_cast<int>(120 * t));
				pixel.g = static_cast<uint8_t>(115 + static_cast<int>(35 * t));
				pixel.b = static_cast<uint8_t>(175 - static_cast<int>(70 * t));
				const double hillY = height * 0.72 - std::sin(static_cast<double>(x) * 0.045) * 9.0;
				if (y > hillY)
				{
					pixel.r = 86;
					pixel.g = 132;
					pixel.b = 96;
				}
				const int dx = x - sunX;
				const int dy = y - sunY;
				if (dx * dx + dy * dy <= sunR * sunR)
				{
					pixel.r = 244;
					pixel.g = 204;
					pixel.b = 116;
				}
				pixels[static_cast<size_t>(y) * static_cast<size_t>(width) + static_cast<size_t>(x)] = pixel;
			}
		}
		// Fixed preview blur in DWM mode (the 12px default at
		// preview scale): the system material's blur is not
		// adjustable from the app.
		const int blurRadius = dwmPreview ? 4
			: (m_settings.popupBackgroundBlurPx <= 0
				? 0
				: std::max(1, m_settings.popupBackgroundBlurPx / 3));
		BlurPreviewPixels(pixels, width, height, blurRadius);

		// The example popup rect inside the preview control.
		RECT popup{ rc.left + 8, rc.top + 10, rc.right - 8, rc.bottom - 10 };
		// Fixed preview tint share in DWM mode: an approximation
		// of the Desktop Acrylic wash (the real material is the
		// system's, not adjustable from here).
		const int transparency = dwmPreview ? 70
			: std::max(0, std::min(100, m_settings.popupBackgroundTransparency));
		const int themeR = GetRValue(backgroundColor);
		const int themeG = GetGValue(backgroundColor);
		const int themeB = GetBValue(backgroundColor);
		const int borderR = GetRValue(borderColor);
		const int borderG = GetGValue(borderColor);
		const int borderB = GetBValue(borderColor);
		for (int y = 0; y < height; ++y)
		{
			for (int x = 0; x < width; ++x)
			{
				const int screenX = rc.left + x;
				const int screenY = rc.top + y;
				PreviewPixel& pixel =
					pixels[static_cast<size_t>(y) * static_cast<size_t>(width) + static_cast<size_t>(x)];
				// Legacy preview: same anti-aliased rounded-rect
				// coverage as the real popup (RoundedRectMask.h) —
				// the theme blend fades out across the corner arcs
				// instead of stopping at a binary pixel step, and
				// the 1px border is blended from the same signed
				// distance (solid on straight edges, partial on the
				// arcs) instead of the old GDI RoundRect stroke.
				// DWM preview: the real popup is square with no
				// border, so the whole popup rect is filled and no
				// border is blended.
				int coverage = 0;
				int borderCoverage = 0;
				if (dwmPreview)
				{
					if (screenX >= popup.left && screenX < popup.right &&
						screenY >= popup.top && screenY < popup.bottom)
					{
						coverage = 255;
					}
				}
				else
				{
					const double distance = RoundedRectSignedDistance(
						screenX + 0.5, screenY + 0.5,
						static_cast<double>(popup.left), static_cast<double>(popup.top),
						static_cast<double>(popup.right), static_cast<double>(popup.bottom), 12.0);
					coverage = RoundedRectCoverageFromDistance(distance);
					borderCoverage = RoundedRectBorderCoverageFromDistance(distance);
				}
				if (coverage > 0)
				{
					// Transparency share = the scene (blurred
					// behind), exactly as in PopupBackdrop:
					// the theme colour gets the rest.
					const int themeWeight = (100 - transparency) * coverage;
					const int sceneWeight = 100 * 255 - themeWeight;
					pixel.r = static_cast<uint8_t>((pixel.r * sceneWeight + themeR * themeWeight) / (100 * 255));
					pixel.g = static_cast<uint8_t>((pixel.g * sceneWeight + themeG * themeWeight) / (100 * 255));
					pixel.b = static_cast<uint8_t>((pixel.b * sceneWeight + themeB * themeWeight) / (100 * 255));
				}
				if (borderCoverage > 0)
				{
					const int inverse = 255 - borderCoverage;
					pixel.r = static_cast<uint8_t>((pixel.r * inverse + borderR * borderCoverage) / 255);
					pixel.g = static_cast<uint8_t>((pixel.g * inverse + borderG * borderCoverage) / 255);
					pixel.b = static_cast<uint8_t>((pixel.b * inverse + borderB * borderCoverage) / 255);
				}
			}
		}

		// Present the scene through a DIB section.
		HDC memDc = CreateCompatibleDC(dc);
		HBITMAP bitmap = nullptr;
		void* bits = nullptr;
		if (memDc != nullptr)
		{
			BITMAPINFO bitmapInfo{};
			bitmapInfo.bmiHeader.biSize = sizeof(bitmapInfo.bmiHeader);
			bitmapInfo.bmiHeader.biWidth = width;
			bitmapInfo.bmiHeader.biHeight = -height;
			bitmapInfo.bmiHeader.biPlanes = 1;
			bitmapInfo.bmiHeader.biBitCount = 32;
			bitmapInfo.bmiHeader.biCompression = BI_RGB;
			bitmap = CreateDIBSection(dc, &bitmapInfo, DIB_RGB_COLORS, &bits, nullptr, 0);
		}
		if (memDc == nullptr || bitmap == nullptr || bits == nullptr)
		{
			if (bitmap != nullptr) DeleteObject(bitmap);
			if (memDc != nullptr) DeleteDC(memDc);
			HBRUSH fallbackBrush = CreateSolidBrush(backgroundColor);
			if (fallbackBrush != nullptr)
			{
				FillRect(dc, &rc, fallbackBrush);
				DeleteObject(fallbackBrush);
			}
			return;
		}
		HGDIOBJ oldBitmap = SelectObject(memDc, bitmap);
		std::memcpy(bits, pixels.data(), pixels.size() * sizeof(PreviewPixel));
		BitBlt(dc, rc.left, rc.top, width, height, memDc, 0, 0, SRCCOPY);

		// Tiles: same metrics as the real popup, clipped by layout.
		const int popupWidth = popup.right - popup.left;
		const int effectiveIconSize = ResolveIconSizePx(m_settings.iconSize, 48);
		const TileMetrics metrics = GetTileMetrics(effectiveIconSize, m_settings.layout,
			std::max(120, popupWidth - 16), m_settings.showLabels, m_settings.tileSpacingPx);
		const int count = static_cast<int>(m_previewEntries.size());
		const bool isList = m_settings.layout == LayoutMode::Standard;
		const int columns = isList ? 1
			: std::max(1, static_cast<int>(std::ceil(std::sqrt(static_cast<double>(std::max(1, count))))));
		const int tileWidth = isList ? std::max(40, popupWidth - 16) : metrics.tileWidthPx;
		const int tileHeight = metrics.tileHeightPx;
		const int gridWidth = columns * tileWidth + std::max(0, columns - 1) * metrics.gapXPx;
		const int startX = isList ? popup.left + 8
			: popup.left + std::max(4, (popupWidth - gridWidth) / 2);
		const int startY = popup.top + 8;

		const POINT popupCenter{ (popup.left + popup.right) / 2, (popup.top + popup.bottom) / 2 };

		HRGN clip = CreateRectRgnIndirect(&popup);
		HGDIOBJ oldClip = clip != nullptr ? SelectObject(dc, clip) : nullptr;

		// Grayscale AA in DWM mode too, mirroring the real popup
		// (no opaque background behind the labels there).
		const BYTE fontQuality = !fontSmoothing
			? static_cast<BYTE>(NONANTIALIASED_QUALITY)
			: static_cast<BYTE>(labelShadow || dwmPreview ? ANTIALIASED_QUALITY : CLEARTYPE_QUALITY);
		// Same desktop icon-title font as the real popup (its
		// registry height is at the preview's 96-DPI basis).
		if (!m_previewFontLoaded)
		{
			m_previewFontLoaded = true;
			if (!LoadDesktopIconTitleFont(m_previewLabelFont))
			{
				m_previewLabelFont = {};
				m_previewLabelFont.lfHeight = -MulDiv(9, 96, 72);
				m_previewLabelFont.lfWeight = FW_NORMAL;
				wcsncpy_s(m_previewLabelFont.lfFaceName, L"Segoe UI", _TRUNCATE);
			}
		}
		HFONT font = nullptr;
		{
			// Halve the weight on the copy only (the cached
			// m_previewLabelFont keeps the system weight, so
			// repeated paints never halve it twice).
			LOGFONTW iconTitleFont = m_previewLabelFont;
			ApplyLabelShadowWeightCompensation(iconTitleFont, labelShadow);
			iconTitleFont.lfQuality = fontQuality;
			font = ::CreateFontIndirectW(&iconTitleFont);
		}
		if (font == nullptr)
		{
			const bool fallbackLight = labelShadow &&
				ResolveLabelFontWeight(FW_NORMAL, labelShadow) <= 200;
			font = CreateFontW(-MulDiv(9, 96, 72), 0, 0, 0,
				fallbackLight ? FW_LIGHT : ResolveLabelFontWeight(FW_NORMAL, labelShadow), FALSE, FALSE, FALSE,
				DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, fontQuality,
				DEFAULT_PITCH | FF_DONTCARE, fallbackLight ? L"Segoe UI Light" : L"Segoe UI");
		}
		HFONT oldFont = font != nullptr ? static_cast<HFONT>(SelectObject(dc, font)) : nullptr;
		const COLORREF oldTextColor = SetTextColor(dc, textColor);
		const int oldBkMode = SetBkMode(dc, TRANSPARENT);

		for (int i = 0; i < count; ++i)
		{
			const int col = isList ? 0 : i % columns;
			const int row = isList ? i : i / columns;
			RECT tile{
				startX + col * (tileWidth + metrics.gapXPx),
				startY + row * (tileHeight + metrics.gapYPx),
				startX + col * (tileWidth + metrics.gapXPx) + tileWidth,
				startY + row * (tileHeight + metrics.gapYPx) + tileHeight
			};
			const double eased = PreviewEasedProgress(i);
			if (m_previewAnimRunning)
			{
				const POINT from{ popupCenter.x - tileWidth / 2, popupCenter.y - tileHeight / 2 };
				const POINT current = LerpPoint(from, POINT{ tile.left, tile.top }, eased);
				tile.right = current.x + tileWidth;
				tile.bottom = current.y + tileHeight;
				tile.left = current.x;
				tile.top = current.y;
			}
			const double iconScale = m_previewAnimRunning ? (0.35 + 0.65 * eased) : 1.0;
			const int drawnIconSize = std::max(8, static_cast<int>(std::lround(
				static_cast<double>(effectiveIconSize) * iconScale)));

			if (tile.bottom <= popup.top || tile.top >= popup.bottom ||
				tile.right <= popup.left || tile.left >= popup.right)
			{
				continue;
			}

			int iconX = tile.left;
			int iconY = tile.top;
			if (m_settings.showLabels && isList)
			{
				iconX = tile.left + 8;
				iconY = tile.top + ((tile.bottom - tile.top) - drawnIconSize) / 2;
			}
			else if (!m_settings.showLabels)
			{
				iconX = tile.left + ((tile.right - tile.left) - drawnIconSize) / 2;
				iconY = tile.top + ((tile.bottom - tile.top) - drawnIconSize) / 2;
			}
			else
			{
				iconX = tile.left + ((tile.right - tile.left) - drawnIconSize) / 2;
				iconY = tile.top + metrics.paddingPx + ((effectiveIconSize - drawnIconSize) / 2);
			}
			const PreviewEntry& entry = m_previewEntries[static_cast<size_t>(i)];
			if (entry.icon != nullptr)
			{
				DrawIconEx(dc, iconX, iconY, entry.icon, drawnIconSize, drawnIconSize, 0, nullptr, DI_NORMAL);
			}

			if (m_settings.showLabels)
			{
				RECT textRect{};
				UINT format = 0;
				if (isList)
				{
					textRect.left = tile.left + 8 + effectiveIconSize + 10;
					textRect.top = tile.top;
					textRect.right = tile.right - 12;
					textRect.bottom = tile.bottom;
					format = DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX;
				}
				else
				{
					textRect.left = tile.left + 4;
					textRect.top = tile.top + metrics.paddingPx + effectiveIconSize + 4;
					textRect.right = tile.right - 4;
					textRect.bottom = tile.bottom - 2;
					format = DT_CENTER | DT_WORDBREAK | DT_END_ELLIPSIS | DT_NOPREFIX;
				}
				// Two-pass DrawShadowText like the real popup (see
				// PopupWindow): far (2,2) black pass, then (1,1)
				// with the real text on top, same rect.
				if (labelShadow)
				{
					RECT farRect = textRect;
					DrawShadowText(dc, entry.name.c_str(), -1, &farRect, format,
						RGB(0, 0, 0), RGB(0, 0, 0), 2, 2);
					RECT shadowRect = textRect;
					DrawShadowText(dc, entry.name.c_str(), -1, &shadowRect, format,
						textColor, RGB(0, 0, 0), 1, 1);
				}
				else
				{
					DrawTextW(dc, entry.name.c_str(), -1, &textRect, format);
				}
			}
		}

		SetBkMode(dc, oldBkMode);
		SetTextColor(dc, oldTextColor);
		if (oldFont != nullptr)
		{
			SelectObject(dc, oldFont);
		}
		if (font != nullptr)
		{
			DeleteObject(font);
		}
		if (clip != nullptr)
		{
			if (oldClip != nullptr)
			{
				SelectObject(dc, oldClip);
			}
			DeleteObject(clip);
		}

		// In Legacy mode the popup border is already blended into the
		// scene pixels above (anti-aliased, like the real popup); DWM
		// mode has no border and no rounded corners. The tiles never
		// reach the popup edge, so no stroke is drawn here.

		SelectObject(memDc, oldBitmap);
		DeleteObject(bitmap);
		DeleteDC(memDc);
	}

	// --- Texts / control contents ---

	void RefreshTexts()
	{
		SetWindowTextW(Loc().Get(L"settings.title").c_str());
		SetDlgItemTextW(IDCANCEL, Loc().Get(L"settings.close").c_str());

		// Tabs (texts rebuilt on a language switch; the current page
		// is preserved).
		int activeTab = TabGeneral;
		if (HWND tabControl = GetDlgItem(IDC_TAB_SETTINGS))
		{
			const int current = TabCtrl_GetCurSel(tabControl);
			if (current >= TabGeneral && current <= TabExceptions)
			{
				activeTab = current;
			}
			TabCtrl_DeleteAllItems(tabControl);
			const std::wstring generalText = Loc().Get(L"settings.tab_general");
			const std::wstring displayText = Loc().Get(L"settings.tab_display");
			const std::wstring exceptionsText = Loc().Get(L"settings.tab_exceptions");
			const wchar_t* tabTexts[] = {
				generalText.c_str(),
				displayText.c_str(),
				exceptionsText.c_str()
			};
			for (int i = 0; i < 3; ++i)
			{
				TCITEMW item{};
				item.mask = TCIF_TEXT;
				item.pszText = const_cast<wchar_t*>(tabTexts[i]);
				TabCtrl_InsertItem(tabControl, i, &item);
			}
			TabCtrl_SetCurSel(tabControl, activeTab);
		}

		// General tab.
		SetDlgItemTextW(IDC_GRP_CLICK_MODE, Loc().Get(L"settings.click_mode").c_str());
		SetDlgItemTextW(IDC_RADIO_CLICK_DOUBLE, Loc().Get(L"settings.click_mode.double").c_str());
		SetDlgItemTextW(IDC_RADIO_CLICK_SINGLE, Loc().Get(L"settings.click_mode.single").c_str());
		SetDlgItemTextW(IDC_CHK_OPEN_EXPLORER_ON_DOUBLE, Loc().Get(L"settings.open_in_explorer_on_double").c_str());
		SendMessageW(GetDlgItem(IDC_RADIO_CLICK_DOUBLE), BM_SETCHECK,
			m_settings.clickMode == ClickMode::Double ? BST_CHECKED : BST_UNCHECKED, 0);
		SendMessageW(GetDlgItem(IDC_RADIO_CLICK_SINGLE), BM_SETCHECK,
			m_settings.clickMode == ClickMode::Single ? BST_CHECKED : BST_UNCHECKED, 0);
		::EnableWindow(GetDlgItem(IDC_CHK_OPEN_EXPLORER_ON_DOUBLE),
			m_settings.clickMode == ClickMode::Single ? TRUE : FALSE);
		SetCheckBox(IDC_CHK_OPEN_EXPLORER_ON_DOUBLE, m_settings.openInExplorerOnDoubleClick);
		SetDlgItemTextW(IDC_LBL_POPUP_DELAY, Loc().Get(L"settings.popup_delay").c_str());
		if (HWND slider = GetDlgItem(IDC_SLIDER_POPUP_DELAY))
		{
			SendMessageW(slider, TBM_SETRANGE, TRUE, MAKELPARAM(kMinSinglePopupDelayMs, kMaxSinglePopupDelayMs));
			SendMessageW(slider, TBM_SETPAGESIZE, 0, 50);
			SendMessageW(slider, TBM_SETPOS, TRUE,
				static_cast<LPARAM>(m_settings.singlePopupDelayMs));
		}
		UpdatePopupDelayValueText();
		UpdatePopupDelayEnabled();

		SetDlgItemTextW(IDC_LBL_BYPASS_KEY, Loc().Get(L"settings.bypass_key").c_str());
		SetDlgItemTextW(IDC_LBL_LANGUAGE, Loc().Get(L"settings.language").c_str());
		SetDlgItemTextW(IDC_CHK_SIMPLE_CONTEXT_MENU, Loc().Get(L"settings.simple_context_menu").c_str());
		SetDlgItemTextW(IDC_CHK_HIDE_BROKEN, Loc().Get(L"settings.hide_broken_shortcuts").c_str());
		SetDlgItemTextW(IDC_CHK_PRELOAD_ICONS, Loc().Get(L"settings.preload_icons").c_str());
		SetDlgItemTextW(IDC_CHK_RUN_AT_STARTUP, Loc().Get(L"settings.run_at_startup").c_str());
		SetDlgItemTextW(IDC_CHK_SHOW_SYSTEM_FILES, Loc().Get(L"settings.show_system_files").c_str());
		SetDlgItemTextW(IDC_CHK_SHOW_HIDDEN_FILES, Loc().Get(L"settings.show_hidden_files").c_str());
		// The checkbox reflects the real Run entry (installer-created
		// or manually removed behind our back), not just the setting.
		SetCheckBox(IDC_CHK_RUN_AT_STARTUP, IsRunAtStartupEnabled());
		SetCheckBox(IDC_CHK_HIDE_BROKEN, m_settings.hideBrokenShortcuts);
		SetCheckBox(IDC_CHK_PRELOAD_ICONS, m_settings.preloadIcons);
		SetCheckBox(IDC_CHK_SIMPLE_CONTEXT_MENU, m_settings.simpleContextMenu);
		SetCheckBox(IDC_CHK_SHOW_SYSTEM_FILES, m_settings.showSystemFiles);
		SetCheckBox(IDC_CHK_SHOW_HIDDEN_FILES, m_settings.showHiddenFiles);

		if (m_settings.bypassKey == BypassKey::Alt)
		{
			m_settings.bypassKey = BypassKey::Control;
			SaveSettings(m_settings);
		}

		FillCombo(IDC_COMBO_BYPASS_KEY,
			{
				{ L"Ctrl", static_cast<DWORD>(BypassKey::Control) },
				{ L"Shift", static_cast<DWORD>(BypassKey::Shift) },
				{ Loc().Get(L"settings.bypass.none").c_str(), static_cast<DWORD>(BypassKey::None) }
			},
			static_cast<DWORD>(m_settings.bypassKey));

		FillLanguageCombo();

		// Display tab.
		SetDlgItemTextW(IDC_LBL_ICON_SIZE, Loc().Get(L"settings.icon_size").c_str());
		SetDlgItemTextW(IDC_LBL_LAYOUT, Loc().Get(L"settings.layout").c_str());
		SetDlgItemTextW(IDC_LBL_ANIMATION, Loc().Get(L"settings.animation").c_str());
		SetDlgItemTextW(IDC_LBL_TRANSPARENCY, Loc().Get(L"settings.transparency").c_str());
		SetDlgItemTextW(IDC_LBL_BLUR, Loc().Get(L"settings.blur").c_str());
		SetDlgItemTextW(IDC_LBL_BACKGROUND_MODE, Loc().Get(L"settings.background_mode").c_str());
		SetDlgItemTextW(IDC_CHK_SHOW_LABELS, Loc().Get(L"settings.show_labels").c_str());
		SetDlgItemTextW(IDC_GRP_PREVIEW, Loc().Get(L"settings.preview").c_str());
		SetCheckBox(IDC_CHK_SHOW_LABELS, m_settings.showLabels);
		SetDlgItemTextW(IDC_LBL_LABEL_SHADOW, Loc().Get(L"settings.label_shadow").c_str());
		SetDlgItemTextW(IDC_CHK_CUSTOM_LABEL_COLOR, Loc().Get(L"settings.custom_label_color").c_str());
		SetDlgItemTextW(IDC_LBL_SPACING, Loc().Get(L"settings.tile_spacing").c_str());
		SetDlgItemTextW(IDC_LBL_FONT_SMOOTHING, Loc().Get(L"settings.font_smoothing").c_str());
		SetCheckBox(IDC_CHK_CUSTOM_LABEL_COLOR, m_settings.customLabelColor);
		::EnableWindow(GetDlgItem(IDC_BTN_LABEL_COLOR),
			m_settings.customLabelColor ? TRUE : FALSE);

		FillCombo(IDC_COMBO_LABEL_SHADOW,
			{
				{ Loc().Get(L"settings.label_shadow.explorer").c_str(), static_cast<DWORD>(LabelShadowMode::Explorer) },
				{ Loc().Get(L"settings.label_shadow.on").c_str(), static_cast<DWORD>(LabelShadowMode::On) },
				{ Loc().Get(L"settings.label_shadow.off").c_str(), static_cast<DWORD>(LabelShadowMode::Off) }
			},
			static_cast<DWORD>(m_settings.labelShadow));

		FillCombo(IDC_COMBO_FONT_SMOOTHING,
			{
				{ Loc().Get(L"settings.label_shadow.explorer").c_str(), static_cast<DWORD>(FontSmoothingMode::Explorer) },
				{ Loc().Get(L"settings.label_shadow.on").c_str(), static_cast<DWORD>(FontSmoothingMode::On) },
				{ Loc().Get(L"settings.label_shadow.off").c_str(), static_cast<DWORD>(FontSmoothingMode::Off) }
			},
			static_cast<DWORD>(m_settings.fontSmoothing));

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

		// DWM acrylic exists only on Windows 11: the item is not
		// offered where the probe fails (e.g. Windows 10), leaving
		// Legacy as the only choice, and
		// UpdateBackgroundControlsEnabled disables the combo there.
		// A stored DwmAcrylic value on such a system shows as Legacy
		// here (no item matches it) but stays stored —
		// ShouldUseDwmBackdrop resolves it to Legacy rendering until
		// the OS supports it.
		if (IsDwmBackdropAvailable())
		{
			FillCombo(IDC_COMBO_BACKGROUND_MODE,
				{
					{ Loc().Get(L"settings.background_mode.legacy").c_str(), static_cast<DWORD>(PopupBackgroundMode::Legacy) },
					{ Loc().Get(L"settings.background_mode.dwm").c_str(), static_cast<DWORD>(PopupBackgroundMode::DwmAcrylic) }
				},
				static_cast<DWORD>(m_settings.popupBackgroundMode));
		}
		else
		{
			FillCombo(IDC_COMBO_BACKGROUND_MODE,
				{
					{ Loc().Get(L"settings.background_mode.legacy").c_str(), static_cast<DWORD>(PopupBackgroundMode::Legacy) }
				},
				static_cast<DWORD>(m_settings.popupBackgroundMode));
		}

		if (HWND slider = GetDlgItem(IDC_SLIDER_ANIMATION))
		{
			SendMessageW(slider, TBM_SETRANGE, TRUE, MAKELPARAM(kMinAnimationDurationMs, kMaxAnimationDurationMs));
			SendMessageW(slider, TBM_SETPAGESIZE, 0, 150);
			SendMessageW(slider, TBM_SETPOS, TRUE,
				static_cast<LPARAM>(m_settings.animationDurationMs));
		}
		UpdateAnimationValueText();

		if (HWND slider = GetDlgItem(IDC_SLIDER_TRANSPARENCY))
		{
			SendMessageW(slider, TBM_SETRANGE, TRUE, MAKELPARAM(0, 100));
			SendMessageW(slider, TBM_SETPOS, TRUE,
				static_cast<LPARAM>(m_settings.popupBackgroundTransparency));
		}

		if (HWND slider = GetDlgItem(IDC_SLIDER_BLUR))
		{
			SendMessageW(slider, TBM_SETRANGE, TRUE, MAKELPARAM(0, 50));
			SendMessageW(slider, TBM_SETPOS, TRUE,
				static_cast<LPARAM>(m_settings.popupBackgroundBlurPx));
		}
		UpdateTransparencyValueText();
		UpdateBlurValueText();
		// DWM mode greys the Legacy-only sliders out (also on a
		// language-switch refresh, which rebuilds the combo above).
		UpdateBackgroundControlsEnabled();

		if (HWND slider = GetDlgItem(IDC_SLIDER_SPACING))
		{
			SendMessageW(slider, TBM_SETRANGE, TRUE, MAKELPARAM(kMinTileSpacingPx, kMaxTileSpacingPx));
			SendMessageW(slider, TBM_SETPAGESIZE, 0, 8);
			SendMessageW(slider, TBM_SETPOS, TRUE,
				static_cast<LPARAM>(m_settings.tileSpacingPx));
		}
		UpdateSpacingValueText();

		// Exceptions tab.
		SetDlgItemTextW(IDC_LBL_EXCEPTIONS_HINT, Loc().Get(L"settings.exc_hint").c_str());
		SetDlgItemTextW(IDC_BTN_EXC_EDIT, Loc().Get(L"settings.exc_edit").c_str());
		SetDlgItemTextW(IDC_BTN_EXC_DELETE, Loc().Get(L"settings.exc_delete").c_str());
		RefreshExceptionsList();

		SetActivePage(activeTab, false);

		// Rebuilding the tab items repaints the tab control over its
		// sibling child controls (they overlap the tab body), which
		// leaves them erased until the mouse happens to hover them
		// (visible after a live language switch). Force every child
		// to repaint with the refreshed texts.
		::RedrawWindow(m_hWnd, nullptr, nullptr,
			RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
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
		}
		SendMessageW(combo, CB_SETCURSEL, static_cast<WPARAM>(selectedIndex), 0);
	}

	// The language names come from each locale file's [main] language
	// value; the item data is the index into m_languages.
	void FillLanguageCombo()
	{
		m_languages = DiscoverLanguages();
		HWND combo = GetDlgItem(IDC_COMBO_LANGUAGE);
		if (combo == nullptr)
		{
			return;
		}
		SendMessageW(combo, CB_RESETCONTENT, 0, 0);
		const std::wstring selectedCode = ResolveLanguageCode(m_settings.language, m_languages);
		int selectedIndex = 0;
		for (size_t i = 0; i < m_languages.size(); ++i)
		{
			const int inserted = static_cast<int>(SendMessageW(combo, CB_ADDSTRING, 0,
				reinterpret_cast<LPARAM>(m_languages[i].name.c_str())));
			if (inserted >= 0)
			{
				SendMessageW(combo, CB_SETITEMDATA, static_cast<WPARAM>(inserted), static_cast<LPARAM>(i));
				if (LanguageCodeEquals(m_languages[i].code, selectedCode))
				{
					selectedIndex = inserted;
				}
			}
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
	std::vector<LanguageEntry> m_languages;
	std::function<void()> m_onLanguageChanged;
	std::function<void()> m_onClosed;
	std::function<void()> m_onPreloadIconsChanged;

	int m_activeTab = TabGeneral;
	int m_editingExceptionIndex = -1;

	std::vector<PreviewEntry> m_previewEntries;
	LOGFONTW m_previewLabelFont{};
	bool m_previewFontLoaded = false;
	COLORREF m_customColors[16] = {};
	bool m_previewBuilt = false;
	bool m_previewAnimRunning = false;
	ULONGLONG m_previewAnimStartTick = 0;
};
