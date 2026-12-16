#pragma once

#include <windows.h>
#include <atlwin.h>
#include <cstdint>
#include <string>
#include <vector>

#include "AppSettings.h"
#include "FolderContents.h"
#include "LayoutEngine.h"
#include "Localization.h"
#include "PopupBackdrop.h"
#include "PopupContextMenu.h"

// The popup window itself: navigation, input, rendering/animation,
// tooltip and focus. Backdrop and entry context menu are delegated to
// PopupBackdrop / PopupContextMenu.
class PopupWindow : public CWindowImpl<PopupWindow>
{
public:
	DECLARE_WND_CLASS(L"PopupDesktopFoldersPopup")

	PopupWindow() = default;
	~PopupWindow() override;

	// --- Public API ---

	bool ShowFolder(HWND owner, const std::wstring& folderPath, POINT anchorScreen,
		const Settings& settings, int explorerIconSizePx, const Localization& localization);
	void ClosePopup(bool animated);

	BEGIN_MSG_MAP(PopupWindow)
		MESSAGE_HANDLER(WM_PAINT, OnPaint)
		MESSAGE_HANDLER(WM_ERASEBKGND, OnEraseBackground)
		MESSAGE_HANDLER(WM_TIMER, OnTimer)
		MESSAGE_HANDLER(WM_LBUTTONDOWN, OnLButtonDown)
		MESSAGE_HANDLER(WM_LBUTTONUP, OnLButtonUp)
		MESSAGE_HANDLER(WM_MOUSEMOVE, OnMouseMove)
		MESSAGE_HANDLER(WM_MOUSELEAVE, OnMouseLeave)
		MESSAGE_HANDLER(WM_MOUSEWHEEL, OnMouseWheel)
		MESSAGE_HANDLER(WM_KEYDOWN, OnKeyDown)
		MESSAGE_HANDLER(WM_RBUTTONDOWN, OnRButtonDown)
		MESSAGE_HANDLER(WM_CONTEXTMENU, OnContextMenu)
		MESSAGE_HANDLER(WM_INITMENU, OnInitMenu)
		MESSAGE_HANDLER(WM_INITMENUPOPUP, OnInitMenuPopup)
		MESSAGE_HANDLER(WM_MEASUREITEM, OnMeasureItem)
		MESSAGE_HANDLER(WM_DRAWITEM, OnDrawItem)
		MESSAGE_HANDLER(WM_MENUCHAR, OnMenuChar)
		MESSAGE_HANDLER(WM_ACTIVATEAPP, OnActivateApp)
		MESSAGE_HANDLER(WM_NCACTIVATE, OnNcActivate)
		MESSAGE_HANDLER(WM_SETFOCUS, OnSetFocus)
		MESSAGE_HANDLER(WM_KILLFOCUS, OnKillFocus)
		MESSAGE_HANDLER(WM_DESTROY, OnDestroy)
		MESSAGE_HANDLER(WM_APP + 1, OnNavigate)
		MESSAGE_HANDLER(WM_APP + 2, OnMenuWorkerMessage)
	END_MSG_MAP()

private:
	struct PopupEntry
	{
		std::wstring name;
		std::wstring path;
		bool isDirectory = false;
		bool isBack = false;
		HICON icon = nullptr;
	};

	// --- Message handlers (in msg_map order) ---

	LRESULT OnPaint(UINT msg, WPARAM wParam, LPARAM lParam, BOOL& handled);
	LRESULT OnEraseBackground(UINT msg, WPARAM wParam, LPARAM lParam, BOOL& handled);
	LRESULT OnTimer(UINT msg, WPARAM wParam, LPARAM lParam, BOOL& handled);
	LRESULT OnLButtonDown(UINT msg, WPARAM wParam, LPARAM lParam, BOOL& handled);
	LRESULT OnLButtonUp(UINT msg, WPARAM wParam, LPARAM lParam, BOOL& handled);
	LRESULT OnMouseMove(UINT msg, WPARAM wParam, LPARAM lParam, BOOL& handled);
	LRESULT OnMouseLeave(UINT msg, WPARAM wParam, LPARAM lParam, BOOL& handled);
	LRESULT OnMouseWheel(UINT msg, WPARAM wParam, LPARAM lParam, BOOL& handled);
	LRESULT OnKeyDown(UINT msg, WPARAM wParam, LPARAM lParam, BOOL& handled);
	LRESULT OnRButtonDown(UINT msg, WPARAM wParam, LPARAM lParam, BOOL& handled);
	LRESULT OnContextMenu(UINT msg, WPARAM wParam, LPARAM lParam, BOOL& handled);
	LRESULT OnActivateApp(UINT msg, WPARAM wParam, LPARAM lParam, BOOL& handled);
	LRESULT OnNcActivate(UINT msg, WPARAM wParam, LPARAM lParam, BOOL& handled);
	LRESULT OnSetFocus(UINT msg, WPARAM wParam, LPARAM lParam, BOOL& handled);
	LRESULT OnKillFocus(UINT msg, WPARAM wParam, LPARAM lParam, BOOL& handled);
	LRESULT OnDestroy(UINT msg, WPARAM wParam, LPARAM lParam, BOOL& handled);
	LRESULT OnNavigate(UINT msg, WPARAM wParam, LPARAM lParam, BOOL& handled);

	// --- Entry context menu messages (forwarded to PopupContextMenu) ---

	LRESULT OnInitMenu(UINT msg, WPARAM wParam, LPARAM lParam, BOOL& handled);
	LRESULT OnInitMenuPopup(UINT msg, WPARAM wParam, LPARAM lParam, BOOL& handled);
	LRESULT OnMeasureItem(UINT msg, WPARAM wParam, LPARAM lParam, BOOL& handled);
	LRESULT OnDrawItem(UINT msg, WPARAM wParam, LPARAM lParam, BOOL& handled);
	LRESULT OnMenuChar(UINT msg, WPARAM wParam, LPARAM lParam, BOOL& handled);
	LRESULT OnMenuWorkerMessage(UINT msg, WPARAM wParam, LPARAM lParam, BOOL& handled);

	// --- Loading and navigation ---

	bool LoadFolder(const std::wstring& folderPath);
	void CleanupEntries();
	bool IsBypassPressed() const;
	bool IsAltPressed() const;
	bool ResolveEntryFolder(const PopupEntry& entry, std::wstring& folderPath) const;
	void OpenEntryPath(const std::wstring& path);
	void ActivateEntry(int index);
	void OpenEntry(int index);
	void ActivateSelectedOrHovered();

	// --- Entry context menu (delegates to PopupContextMenu) ---

	void ShowEntryContextMenu(int index, POINT screenPoint);
	void ShowKeyboardContextMenu();

	// --- Rendering / animation ---

	void PaintContents(HDC dc);
	void DrawBackground(HDC dc, const RECT& clientRect);
	void DrawEntry(HDC dc, int index, const RECT& tileRect, double progress);
	void DrawEmptyFolder(HDC dc, const RECT& clientRect);
	RECT GetPaintTileRect(int index) const;
	RECT GetAnimatedTileRect(int index, double& progressOut) const;
	int HitTestClient(POINT clientPoint) const;
	int AnimationProgress(int index, ULONGLONG now, double& easedOut) const;
	void StartAnimation();

	// --- Tooltip ---

	void EnsureTooltip();
	void DestroyTooltip();
	void HideTooltip();
	void UpdateTooltipForHover();

	// --- Focus / theme / input tracking ---

	void EnsureThemeColors();
	void TrackMouseLeaveOnce();

	// --- Localization / DIB cache helpers ---

	const Localization& Loc() const
	{
		return m_localization != nullptr ? *m_localization : DefaultLocalization();
	}
	void EnsureDibCache(int width, int height);
	void EnsureSecondDibCache(int width, int height);
	void EnsureRoundRectMasks(int width, int height);
	void CleanupDibCache();

	// --- DWM backdrop presentation helper ---

	void EnsureDwmActiveFrame();

	// --- Members: navigation state ---

	std::vector<PopupEntry> m_entries;
	bool m_emptyFolder = false;
	std::vector<std::wstring> m_pathStack;
	std::wstring m_currentFolder;
	std::wstring m_pendingNavigatePath;
	const Localization* m_localization = nullptr;
	int m_explorerIconSizePx = 48;
	// True while LoadFolder rebuilds the popup in place (nested
	// navigation): focus/activation loss caused by hiding and
	// repositioning the window must not dismiss it.
	bool m_rebuilding = false;
	POINT m_lastMouseClient = { -1, -1 };

	// --- Members: delegated components ---

	PopupBackdrop m_backdrop;
	PopupContextMenu m_contextMenu;

	// --- Members: tooltip ---

	HWND m_tooltip = nullptr;
	std::wstring m_tooltipText;
	bool m_tooltipToolAdded = false;

	// --- Members: layout / metrics ---

	Settings m_settings{};
	LOGFONTW m_labelLogFont{};
	bool m_haveLabelLogFont = false;
	LayoutResult m_layout{};
	TileMetrics m_metrics{};
	POINT m_anchorScreen = {};
	RECT m_workArea = {};
	int m_effectiveIconSizePx = 48;
	UINT m_dpi = 96;

	// --- Members: interaction state ---

	int m_hoverIndex = -1;
	int m_pressedIndex = -1;
	int m_selectedIndex = -1;
	int m_scrollYPx = 0;
	bool m_mouseTracking = false;
	bool m_hasFocus = false;
	bool m_ignoreNextButtonUp = false;

	// --- Members: animation ---

	bool m_closing = false;
	// When non-zero, AnimationProgress uses this tick instead of
	// GetTickCount64(): OnPaint sets it so both matte passes in
	// DWM mode (and the single Legacy pass) sample the exact same
	// animation frame — a tick boundary between the two matte
	// paints would shift tiles by a pixel and halo the
	// reconstruction at the moving icon edges.
	ULONGLONG m_frameTickOverride = 0;
	int m_durationMs = 0;
	int m_closeDurationMs = 0;
	ULONGLONG m_animationStartTick = 0;
	bool m_animationRunning = false;

	// --- Members: theme colors ---

	HFONT m_font = nullptr;
	COLORREF m_backgroundColor = RGB(249, 249, 249);
	COLORREF m_borderColor = RGB(205, 205, 205);
	COLORREF m_textColor = RGB(17, 17, 17);
	COLORREF m_hoverColor = RGB(229, 241, 251);
	COLORREF m_selectedBorderColor = RGB(0, 120, 215);

	// --- Members: cached DIB / round-rect mask ---

	// Cached DIB for the per-pixel-alpha roundrect mask:
	// lazily (re)created in OnPaint when the client area size
	// changes, avoiding a heap allocation + pixel scan on every
	// frame during animation (~60 fps). In DWM-acrylic mode this
	// DIB is the black matte (and the final present source).
	HBITMAP m_cachedDib = nullptr;
	HDC m_cachedDibDc = nullptr;
	HGDIOBJ m_cachedDibOldBitmap = nullptr;
	void* m_cachedDibBits = nullptr;
	int m_cachedDibWidth = 0;
	int m_cachedDibHeight = 0;

	// Second DIB cache, used only in DWM-acrylic mode as the
	// white matte: the content is painted over both mattes and
	// the per-pixel alpha is reconstructed from the pair (GDI
	// leaves the alpha byte untouched — see
	// ApplyDwmMatteCoverage in RoundedRectMask.h).
	HBITMAP m_cachedDib2 = nullptr;
	HDC m_cachedDibDc2 = nullptr;
	HGDIOBJ m_cachedDibOldBitmap2 = nullptr;
	void* m_cachedDibBits2 = nullptr;
	int m_cachedDibWidth2 = 0;
	int m_cachedDibHeight2 = 0;

	// True while this popup incarnation renders its background
	// from the live DWM acrylic backdrop instead of the Legacy
	// captured snapshot in m_backdrop. Decided in LoadFolder
	// (stored setting + IsDwmBackdropAvailable + a successful
	// ApplyDwmBackdrop on the created/reused window).
	bool m_useDwmBackdrop = false;

	// Cached anti-aliased rounded-rect masks, one byte per pixel:
	// per-pixel alpha coverage (0..255 from the signed distance to
	// the rounded edge, see RoundedRectMask.h) and the 1px border
	// blend factor along the edge. Rebuilt when the size changes;
	// the per-frame pass then only applies these bytes instead of
	// recomputing the distance for every pixel.
	std::vector<uint8_t> m_roundRectAlphaMask;
	std::vector<uint8_t> m_roundRectBorderMask;
};
