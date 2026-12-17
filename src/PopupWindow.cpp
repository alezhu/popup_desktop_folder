#include "pch.h"
#include "PopupWindow.h"

#include <windows.h>
#include <windowsx.h>
#include <commctrl.h>
#include <shellapi.h>
#include <shlobj.h>

#include <ShellScalingApi.h>
#include <dwmapi.h>
#include <algorithm>
#include <cmath>
#include <cstdlib>

#include "DesktopView.h"
#include "IconCache.h"
#include "Log.h"
#include "RoundedRectMask.h"

namespace {
    // Window timer slots assigned by PopupWindow.
    constexpr UINT_PTR kAnimationTimerId = 1;
    constexpr UINT kAnimationTimerMs = 16;
    constexpr int kCornerRadiusPx = 18;
    // The context-menu worker timeout timer slot; PopupContextMenu is
    // given it via Initialize() and owns the SetTimer/KillTimer pairing.
    constexpr UINT_PTR kContextMenuTimerId = 2;

    // --- Entry helpers ---

    // Directory containing the item at the given path, used as the
    // working directory for launching it from the popup.
    std::wstring ParentDirectoryForPath(const std::wstring &path) {
        const size_t slash = path.find_last_of(L"\\/");
        if (slash == std::wstring::npos) {
            return {};
        }
        if (slash == 2 && path.size() > 2 && path[1] == L':') {
            return path.substr(0, 3);
        }
        if (slash == 0) {
            return path.substr(0, 1);
        }
        return path.substr(0, slash);
    }

    bool EndsWithNoCaseForPopup(const std::wstring &value, const WCHAR *suffix) {
        const size_t suffixLength = wcslen(suffix);
        if (value.size() < suffixLength) {
            return false;
        }
        return _wcsicmp(value.c_str() + (value.size() - suffixLength), suffix) == 0;
    }

    // An entry is broken when it is a shortcut whose target does not
    // exist, or a link (symlink/junction) whose target is gone. Plain
    // files and folders returned by enumeration exist by definition.
    bool IsBrokenEntry(const FolderEntry &entry) {
        if (EndsWithNoCaseForPopup(entry.path, L".lnk")) {
            return DesktopView::IsBrokenShortcut(entry.path);
        }
        return GetFileAttributesW(entry.path.c_str()) == INVALID_FILE_ATTRIBUTES;
    }

    // --- DPI / theme helpers ---

    UINT GetDpiForPoint(POINT point) {
        const HMONITOR monitor = MonitorFromPoint(point, MONITOR_DEFAULTTONEAREST);
        UINT dpiX = 96;
        UINT dpiY = 96;
        if (monitor != nullptr &&
            SUCCEEDED(GetDpiForMonitor(monitor, MDT_EFFECTIVE_DPI, &dpiX, &dpiY)) && dpiX > 0) {
            return dpiX;
        }
        return 96;
    }

    bool SystemUsesDarkTheme() {
        DWORD lightTheme = 1;
        DWORD size = sizeof(lightTheme);
        const LSTATUS status = RegGetValueW(HKEY_CURRENT_USER,
                                            L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                                            L"AppsUseLightTheme", RRF_RT_REG_DWORD, nullptr,
                                            reinterpret_cast<PVOID>(&lightTheme), &size);
        return status == ERROR_SUCCESS && lightTheme == 0;
    }

    // --- Layout helper (used only by LoadFolder) ---

    int MeasureStandardWidth(HDC dc, const std::vector<FolderEntry> &entries, HFONT font, int iconSizePx, UINT dpi) {
        const int scale = static_cast<int>(dpi);
        auto scaled = [scale](int value) { return MulDiv(value, scale, 96); };

        HFONT oldFont = nullptr;
        if (font != nullptr) {
            oldFont = static_cast<HFONT>(SelectObject(dc, font));
        }

        int maxText = 0;
        for (const FolderEntry &entry: entries) {
            SIZE textSize{};
            if (GetTextExtentPoint32W(dc, entry.name.c_str(), static_cast<int>(entry.name.size()), &textSize)) {
                maxText = std::max(maxText, static_cast<int>(textSize.cx));
            }
        }

        if (oldFont != nullptr) {
            SelectObject(dc, oldFont);
        }

        const int width = iconSizePx + scaled(8) + maxText + scaled(16);
        return std::max(scaled(240), std::min(scaled(460), width));
    }
} // namespace

PopupWindow::~PopupWindow() {
    if (IsWindow()) {
        DestroyWindow();
    }
    CleanupEntries();
    CleanupDibCache();
}

void PopupWindow::CleanupDibCache() {
    if (m_cachedDibDc != nullptr) {
        if (m_cachedDibOldBitmap != nullptr) {
            SelectObject(m_cachedDibDc, m_cachedDibOldBitmap);
        }
        DeleteDC(m_cachedDibDc);
        m_cachedDibDc = nullptr;
        m_cachedDibOldBitmap = nullptr;
    }
    if (m_cachedDib != nullptr) {
        DeleteObject(m_cachedDib);
        m_cachedDib = nullptr;
    }
    m_cachedDibBits = nullptr;
    m_cachedDibWidth = 0;
    m_cachedDibHeight = 0;
    if (m_cachedDibDc2 != nullptr) {
        if (m_cachedDibOldBitmap2 != nullptr) {
            SelectObject(m_cachedDibDc2, m_cachedDibOldBitmap2);
        }
        DeleteDC(m_cachedDibDc2);
        m_cachedDibDc2 = nullptr;
        m_cachedDibOldBitmap2 = nullptr;
    }
    if (m_cachedDib2 != nullptr) {
        DeleteObject(m_cachedDib2);
        m_cachedDib2 = nullptr;
    }
    m_cachedDibBits2 = nullptr;
    m_cachedDibWidth2 = 0;
    m_cachedDibHeight2 = 0;
    m_roundRectAlphaMask.clear();
    m_roundRectAlphaMask.shrink_to_fit();
    m_roundRectBorderMask.clear();
    m_roundRectBorderMask.shrink_to_fit();
}

void PopupWindow::CleanupEntries() {
    m_backdrop.Cleanup();
    m_useDwmBackdrop = false;
    m_entries.clear();
    if (m_font != nullptr) {
        DeleteObject(m_font);
        m_font = nullptr;
    }
}

void PopupWindow::EnsureThemeColors() {
    if (SystemUsesDarkTheme()) {
        m_backgroundColor = RGB(43, 43, 43);
        m_borderColor = RGB(90, 90, 90);
        m_textColor = RGB(245, 245, 245);
        m_hoverColor = RGB(62, 62, 62);
    } else {
        m_backgroundColor = RGB(249, 249, 249);
        m_borderColor = RGB(205, 205, 205);
        m_textColor = RGB(17, 17, 17);
        m_hoverColor = RGB(229, 241, 251);
    }
    m_selectedBorderColor = RGB(0, 120, 215);
}

bool PopupWindow::ShowFolder(HWND owner, const std::wstring &folderPath, POINT anchorScreen,
                             const Settings &settings, int explorerIconSizePx, const Localization &localization) {
    UNREFERENCED_PARAMETER(owner);

    m_settings = settings;
    m_anchorScreen = anchorScreen;
    m_explorerIconSizePx = explorerIconSizePx;
    m_localization = &localization;
    m_pathStack.clear();
    m_pathStack.push_back(folderPath);
    m_ignoreNextButtonUp = true;

    // Initialize the context menu handler.
    // (Re-initializes on each ShowFolder so callbacks always point
    // to the current PopupWindow instance.) Note m_hWnd is not valid
    // yet at this point — the window is created inside LoadFolder()
    // below (and ATL clears m_hWnd when a previous popup was
    // destroyed) — so LoadFolder/ShowEntryContextMenu refresh the
    // owner via SetOwnerHwnd() once the window exists.
    m_contextMenu.Initialize(m_hWnd, localization, kContextMenuTimerId,
                             [this](bool animated) { ClosePopup(animated); },
                             [this](const std::wstring &path) { OpenEntryPath(path); },
                             [this](const std::wstring &path) {
                                 SHObjectProperties(m_hWnd, SHOP_FILEPATH, path.c_str(), nullptr);
                             });

    return LoadFolder(folderPath);
}

// DWM draws the active acrylic material only while the window is
// framed active (GetWindowInfo.dwWindowStatus has WS_ACTIVECAPTION,
// set/cleared by WM_NCACTIVATE) — keyboard focus alone is not the
// signal. Force that state with lParam -1 (no non-client repaint;
// the popup has no system frame) so the backdrop never falls back
// to the inactive material on show, rebuild or a transient
// foreground handoff.
void PopupWindow::EnsureDwmActiveFrame() {
    if (m_useDwmBackdrop && IsWindow()) {
        ::DefWindowProcW(m_hWnd, WM_NCACTIVATE, TRUE, -1);
    }
}

bool PopupWindow::LoadFolder(const std::wstring &folderPath) {
    const bool reuseWindow = IsWindow();
    DebugLog(L"LoadFolder begin path=%s reuse=%d hwnd=%p stack=%d", folderPath.c_str(), reuseWindow ? 1 : 0,
             reinterpret_cast<void *>(m_hWnd), static_cast<int>(m_pathStack.size()));

    // Enumerate first: if this fails, an already visible popup
    // stays untouched (navigating into a vanished folder must
    // not kill the current one).
    std::vector<FolderEntry> folderEntries;
    FolderEnumerationOptions enumerationOptions;
    enumerationOptions.showHiddenFiles = m_settings.showHiddenFiles;
    enumerationOptions.showSystemFiles = m_settings.showSystemFiles;
    enumerationOptions.exclusionPatterns = &m_settings.exceptionPatterns;
    if (!EnumerateFolderContents(folderPath, folderEntries, enumerationOptions)) {
        DebugLog(L"LoadFolder enumerate failed path=%s", folderPath.c_str());
        if (!reuseWindow) {
            CleanupEntries();
        }
        return false;
    }
    if (m_settings.hideBrokenShortcuts) {
        folderEntries.erase(
            std::remove_if(folderEntries.begin(), folderEntries.end(), [](const FolderEntry &entry) {
                return IsBrokenEntry(entry);
            }),
            folderEntries.end());
    }
    DebugLog(L"LoadFolder enumerated %d entries", static_cast<int>(folderEntries.size()));

    if (reuseWindow) {
        // Rebuild in place instead of destroying and recreating
        // the window from inside its own message handler (nested
        // navigation): a destroy/create cycle here loses the new
        // window to focus/activation messages queued for the old
        // incarnation. Hide first so the backdrop capture below
        // sees the desktop, not a ghost of the previous popup,
        // and let DWM compose one frame without us.
        m_rebuilding = true;
        ::KillTimer(m_hWnd, kAnimationTimerId);
        m_animationRunning = false;
        m_closing = false;
        HideTooltip();
        ShowWindow(SW_HIDE);
        DwmFlush();
    }
    CleanupEntries();

    m_currentFolder = folderPath;
    m_hoverIndex = -1;
    m_pressedIndex = -1;
    m_selectedIndex = -1;
    m_scrollYPx = 0;
    m_closing = false;
    m_animationRunning = false;
    m_emptyFolder = false;
    m_mouseTracking = false;
    m_hasFocus = false;
    m_lastMouseClient = POINT{-1, -1};
    m_durationMs = m_settings.animationDurationMs;
    m_dpi = GetDpiForPoint(m_anchorScreen);

    // Background source for this incarnation: the DWM acrylic
    // material when the setting asks for it and this OS supports
    // it (Windows 11), otherwise the Legacy captured snapshot.
    // Provisional until ApplyDwmBackdrop confirms on the actual
    // window below (a failure there falls back to the snapshot);
    // the font quality right below already follows it.
    const bool wantDwmBackdrop = ShouldUseDwmBackdrop(m_settings.popupBackgroundMode);
    m_useDwmBackdrop = wantDwmBackdrop;

    EnsureThemeColors();
    m_textColor = ResolveLabelColor(m_settings, m_textColor);

    // Label font: the desktop icon-title font Explorer itself uses
    // (WindowMetrics\IconFont — face and size; weight halved
    // while the shadow is on via the family's light face, 1:1
    // with it off — see ApplyLabelShadowWeightCompensation),
    // falling back to Segoe UI 9pt. Rendering quality: ClearType only
    // with smoothing on and shadow off (ClearType assumes an
    // opaque solid background); with the shadow on over the
    // frosted backdrop Explorer uses grayscale AA instead, and
    // with smoothing off the text is non-antialiased.
    // The DWM acrylic mode also forces grayscale AA: there is no
    // opaque background at paint time (the content alpha is
    // reconstructed from the black/white mattes — see OnPaint),
    // and ClearType's per-channel subpixel coverage would break
    // that reconstruction and fringe over the unknown acrylic.
    const bool smoothingOn = ResolveFontSmoothing(m_settings.fontSmoothing);
    const bool shadowOn = ResolveLabelShadow(m_settings.labelShadow);
    const BYTE fontQuality = !smoothingOn
                                 ? static_cast<BYTE>(NONANTIALIASED_QUALITY)
                                 : static_cast<BYTE>(shadowOn || wantDwmBackdrop ? ANTIALIASED_QUALITY : CLEARTYPE_QUALITY);
    LOGFONTW iconTitleFont{};
    m_haveLabelLogFont = LoadDesktopIconTitleFont(iconTitleFont);
    if (m_haveLabelLogFont) {
        // Use the registry height as-is: Explorer creates the
        // desktop label font from this LOGFONT directly without
        // DPI scaling (the stored height is already in device
        // pixels for the current DPI), so scaling it here made
        // popup labels visibly larger than desktop ones.
        ApplyLabelShadowWeightCompensation(iconTitleFont, shadowOn);
        m_labelLogFont = iconTitleFont;
        iconTitleFont.lfQuality = fontQuality;
        m_font = CreateFontIndirectW(&iconTitleFont);
    }
    if (m_font == nullptr) {
        const int fontHeight = -MulDiv(9, static_cast<int>(m_dpi), 72);
        const int fallbackWeight = ResolveLabelFontWeight(FW_NORMAL, shadowOn);
        // Same compensation as the registry path (see
        // ApplyLabelShadowWeightCompensation): the explicit
        // light face, since weight 200 alone maps back to
        // Regular for Segoe UI.
        const bool fallbackLight = shadowOn && fallbackWeight <= 200;
        const WCHAR* fallbackFace = fallbackLight ? L"Segoe UI Light" : L"Segoe UI";
        const int fallbackCreateWeight = fallbackLight ? FW_LIGHT : fallbackWeight;
        m_font = CreateFontW(fontHeight, 0, 0, 0, fallbackCreateWeight, FALSE, FALSE, FALSE,
                             DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, fontQuality,
                             DEFAULT_PITCH | FF_DONTCARE, fallbackFace);
        // Record the fallback metrics for the GDI+ shadow pass.
        m_labelLogFont = {};
        m_labelLogFont.lfHeight = fontHeight;
        m_labelLogFont.lfWeight = fallbackCreateWeight;
        wcsncpy_s(m_labelLogFont.lfFaceName, fallbackFace, _TRUNCATE);
        m_haveLabelLogFont = true;
    }
    if (m_font == nullptr) {
        m_font = static_cast<HFONT>(GetStockObject(DEFAULT_GUI_FONT));
    }

    HMONITOR monitor = MonitorFromPoint(m_anchorScreen, MONITOR_DEFAULTTONEAREST);
    MONITORINFO monitorInfo{sizeof(monitorInfo)};
    m_workArea = RECT{0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN)};
    if (monitor != nullptr && GetMonitorInfoW(monitor, &monitorInfo)) {
        m_workArea = monitorInfo.rcWork;
    }

    m_effectiveIconSizePx = ResolveIconSizePx(m_settings.iconSize, m_explorerIconSizePx);

    if (folderEntries.empty() && m_pathStack.size() <= 1) {
        m_emptyFolder = true;
        m_layout = LayoutResult{};
        m_layout.contentSize = SIZE{MulDiv(260, static_cast<int>(m_dpi), 96), MulDiv(76, static_cast<int>(m_dpi), 96)};
        m_layout.windowSize = m_layout.contentSize;
        m_layout.contentOriginScreen = POINT{
            m_anchorScreen.x - m_layout.contentSize.cx / 2,
            m_anchorScreen.y - m_layout.contentSize.cy / 2
        };
        m_layout.windowOriginScreen = m_layout.contentOriginScreen;
        m_layout.windowOriginScreen.x = std::max(m_workArea.left + 8,
                                                 std::min(m_layout.windowOriginScreen.x,
                                                          m_workArea.right - 8 - m_layout.windowSize.cx));
        m_layout.windowOriginScreen.y = std::max(m_workArea.top + 8,
                                                 std::min(m_layout.windowOriginScreen.y,
                                                          m_workArea.bottom - 8 - m_layout.windowSize.cy));
        m_layout.contentOriginScreen = m_layout.windowOriginScreen;
    } else {
        m_entries.reserve(folderEntries.size());
        for (const FolderEntry &entry: folderEntries) {
            PopupEntry popupEntry;
            popupEntry.name = entry.name;
            // Explorer never shows the .lnk extension; match that.
            if (popupEntry.name.size() > 4 &&
                _wcsicmp(popupEntry.name.c_str() + popupEntry.name.size() - 4, L".lnk") == 0) {
                popupEntry.name.resize(popupEntry.name.size() - 4);
            }
            popupEntry.path = entry.path;
            popupEntry.isDirectory = entry.isDirectory;
            popupEntry.icon = GetShellIcon(entry.path, entry.isDirectory, m_effectiveIconSizePx);
            m_entries.push_back(popupEntry);
        }

        if (m_pathStack.size() > 1) {
            PopupEntry backEntry;
            backEntry.name = Loc().Get(L"popup.back");
            backEntry.isDirectory = true;
            backEntry.isBack = true;
            const std::wstring &parentPath = m_pathStack[m_pathStack.size() - 2];
            // The Back entry represents the parent folder itself, so
            // it carries its path for the context menu (activation
            // still goes through the isBack branch).
            backEntry.path = parentPath;
            backEntry.icon = GetShellIcon(parentPath, true, m_effectiveIconSizePx);
            m_entries.insert(m_entries.begin(), backEntry);
        }

        int standardWidth = 320;
        if (m_settings.layout == LayoutMode::Standard && m_settings.showLabels) {
            HDC screenDc = ::GetDC(nullptr);
            if (screenDc != nullptr) {
                standardWidth = MeasureStandardWidth(screenDc, folderEntries, m_font,
                                                     m_effectiveIconSizePx, m_dpi);
                ::ReleaseDC(nullptr, screenDc);
            }
        }

        const int spacingPx = MulDiv(m_settings.tileSpacingPx, static_cast<int>(m_dpi), 96);
        m_metrics = GetTileMetrics(m_effectiveIconSizePx, m_settings.layout, standardWidth, m_settings.showLabels,
                                   spacingPx);

        LayoutInput input;
        input.count = static_cast<int>(m_entries.size());
        input.effectiveIconSizePx = m_effectiveIconSizePx;
        input.mode = m_settings.layout;
        input.standardWidthPx = standardWidth;
        input.showLabels = m_settings.showLabels;
        input.spacingPx = spacingPx;
        input.anchorScreen = m_anchorScreen;
        input.workArea = m_workArea;
        m_layout = ComputeLayout(input);
    }

    RECT windowRect{
        m_layout.windowOriginScreen.x,
        m_layout.windowOriginScreen.y,
        m_layout.windowOriginScreen.x + m_layout.windowSize.cx,
        m_layout.windowOriginScreen.y + m_layout.windowSize.cy
    };

    // Legacy snapshot backdrop, captured while the window is
    // hidden (reuse) or not yet shown (create), so the capture
    // sees the desktop and not a ghost of this popup. In DWM
    // mode DWM draws the acrylic material instead — nothing to
    // capture here; a failed ApplyDwmBackdrop below creates this
    // same snapshot as the fallback, still before showing.
    if (!wantDwmBackdrop && m_settings.popupBackgroundTransparency > 0) {
        m_backdrop.Create(windowRect, m_backgroundColor,
                          m_settings.popupBackgroundTransparency, m_settings.popupBackgroundBlurPx, m_dpi);
    }

    const auto applyBackdropOrFallback = [this, wantDwmBackdrop, &windowRect]() {
        if (!wantDwmBackdrop) {
            return;
        }
        if (ApplyDwmBackdrop(m_hWnd)) {
            m_useDwmBackdrop = true;
            return;
        }
        DebugLog(L"LoadFolder ApplyDwmBackdrop failed, falling back to Legacy backdrop");
        m_useDwmBackdrop = false;
        if (m_settings.popupBackgroundTransparency > 0) {
            m_backdrop.Create(windowRect, m_backgroundColor,
                              m_settings.popupBackgroundTransparency,
                              m_settings.popupBackgroundBlurPx, m_dpi);
        }
    };

    if (reuseWindow) {
        const auto failReuseShow = [this]() {
            DebugLog(L"LoadFolder reuse SetWindowPos failed err=%u", GetLastError());
            m_rebuilding = false;
            DestroyWindow();
            CleanupEntries();
            return false;
        };
        // Reposition while still hidden (the rebuild path above
        // hid the window and flushed DWM without us), apply the
        // backdrop/fallback, mark the DWM frame active before the
        // window can be composed, then show.
        if (::SetWindowPos(m_hWnd, HWND_TOPMOST, windowRect.left, windowRect.top,
                           windowRect.right - windowRect.left, windowRect.bottom - windowRect.top,
                           0) == FALSE) {
            return failReuseShow();
        }
        applyBackdropOrFallback();
        EnsureDwmActiveFrame();
        if (::SetWindowPos(m_hWnd, HWND_TOPMOST, 0, 0, 0, 0,
                           SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW) == FALSE) {
            return failReuseShow();
        }
    } else {
        const HWND created = Create(nullptr, windowRect, nullptr, WS_POPUP,
                                    WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_LAYERED);
        DebugLog(L"LoadFolder Create=%p err=%u", reinterpret_cast<void *>(created), GetLastError());
        if (created == nullptr) {
            CleanupEntries();
            return false;
        }

        // Not shown yet: apply the DWM backdrop (or its Legacy
        // snapshot fallback) before the first frame. Mark the DWM
        // frame active before showing so the first composed frame
        // already asks DWM for the active acrylic material rather
        // than flashing the inactive fallback until activation.
        applyBackdropOrFallback();
        EnsureDwmActiveFrame();

        // No window region / constant alpha: OnPaint presents
        // through UpdateLayeredWindow with per-pixel alpha: Legacy
        // mode also gets rounded corners (alpha 0 outside the round
        // rect), while in DWM mode the popup is square and the
        // transparent interior pixels let DWM's acrylic material
        // show through wherever no content was drawn.
        ShowWindow(SW_SHOWNOACTIVATE);
        SetWindowPos(HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
    }
    // The window now exists (created above, or reused in place):
    // point the context menu handler at it. Initialize() in
    // ShowFolder ran before creation, when m_hWnd was still null.
    m_contextMenu.SetOwnerHwnd(m_hWnd);
    BringWindowToTop();
    // The foreground window currently belongs to Explorer (the user
    // clicked the desktop), so a plain SetForegroundWindow call from
    // this process would be refused. Temporarily attach to the
    // foreground thread's input queue to take activation legally.
    if (HWND foreground = ::GetForegroundWindow()) {
        DWORD foregroundPid = 0;
        const DWORD foregroundThread = GetWindowThreadProcessId(foreground, &foregroundPid);
        const DWORD currentThread = GetCurrentThreadId();
        const bool attached = foregroundThread != 0 && foregroundThread != currentThread &&
                              AttachThreadInput(currentThread, foregroundThread, TRUE) != FALSE;
        ::SetActiveWindow(m_hWnd);
        SetForegroundWindow(m_hWnd);
        ::SetFocus(m_hWnd);
        if (attached) {
            AttachThreadInput(currentThread, foregroundThread, FALSE);
        }
    } else {
        ::SetActiveWindow(m_hWnd);
        SetForegroundWindow(m_hWnd);
        ::SetFocus(m_hWnd);
    }

    if (m_useDwmBackdrop) {
        // Now visible and activated: keep the frame active and
        // re-assert the backdrop attributes on the shown window so
        // DWM attaches the material (it can be ignored while hidden
        // and is reset by some DWM builds on hide/show), before the
        // first real frame presents content.
        if (!ApplyDwmBackdrop(m_hWnd)) {
            DebugLog(L"LoadFolder ApplyDwmBackdrop after show failed");
        }
        EnsureDwmActiveFrame();
    }

    StartAnimation();
    ::InvalidateRect(m_hWnd, nullptr, FALSE);
    if (!m_settings.showLabels) {
        EnsureTooltip();
    }
    m_rebuilding = false;
    DebugLog(L"LoadFolder shown hwnd=%p visible=%d stack=%d entries=%d", reinterpret_cast<void *>(m_hWnd),
             ::IsWindowVisible(m_hWnd) ? 1 : 0, static_cast<int>(m_pathStack.size()),
             static_cast<int>(m_entries.size()));
    return true;
}

void PopupWindow::StartAnimation() {
    if (m_durationMs <= 0 || m_emptyFolder || m_entries.empty()) {
        m_animationRunning = false;
        return;
    }
    m_animationStartTick = GetTickCount64();
    m_animationRunning = true;
    ::SetTimer(m_hWnd, kAnimationTimerId, kAnimationTimerMs, nullptr);
}

void PopupWindow::ClosePopup(bool animated) {
    DebugLog(L"ClosePopup animated=%d isWindow=%d closing=%d", animated ? 1 : 0, IsWindow() ? 1 : 0, m_closing ? 1 : 0);
    HideTooltip();
    if (!IsWindow()) {
        return;
    }
    if (animated && m_durationMs > 0 && !m_entries.empty() && !m_closing) {
        m_closing = true;
        m_animationRunning = true;
        m_closeDurationMs = std::min(220, std::max(70, m_durationMs / 2));
        m_animationStartTick = GetTickCount64();
        ::SetTimer(m_hWnd, kAnimationTimerId, kAnimationTimerMs, nullptr);
        ::InvalidateRect(m_hWnd, nullptr, FALSE);
        return;
    }
    DestroyWindow();
}

int PopupWindow::AnimationProgress(int index, ULONGLONG now, double &easedOut) const {
    easedOut = 1.0;
    if (!m_animationRunning || m_entries.empty()) {
        return 1000;
    }

    const ULONGLONG elapsed = now >= m_animationStartTick ? now - m_animationStartTick : 0;

    if (m_closing) {
        const double total = std::max(1, m_closeDurationMs);
        double progress = static_cast<double>(elapsed) / total;
        progress = std::max(0.0, std::min(1.0, progress));
        easedOut = EaseOutCubic(progress);
        return static_cast<int>(progress * 1000.0);
    }

    const int count = static_cast<int>(m_entries.size());
    const int duration = std::max(1, m_durationMs);
    int staggerMs = 0;
    if (count > 1) {
        staggerMs = std::min(24, duration / (count * 2 + 1));
    }
    const int staggerTotal = staggerMs * std::max(0, count - 1);
    int itemDuration = duration - staggerTotal;
    if (itemDuration < 50) {
        itemDuration = 50;
        staggerMs = 0;
    }

    const ULONGLONG itemStart = static_cast<ULONGLONG>(index * staggerMs);
    double progress = 0.0;
    if (elapsed > itemStart) {
        progress = static_cast<double>(elapsed - itemStart) / static_cast<double>(itemDuration);
    }
    progress = std::max(0.0, std::min(1.0, progress));
    easedOut = EaseOutCubic(progress);
    return static_cast<int>(progress * 1000.0);
}

RECT PopupWindow::GetPaintTileRect(int index) const {
    RECT tile = m_layout.tiles[static_cast<size_t>(index)];
    const int offsetX = m_layout.windowOriginScreen.x - m_layout.contentOriginScreen.x;
    const int offsetY = m_layout.windowOriginScreen.y - m_layout.contentOriginScreen.y;
    tile.left += offsetX;
    tile.right += offsetX;
    tile.top += offsetY - m_scrollYPx;
    tile.bottom += offsetY - m_scrollYPx;
    return tile;
}

RECT PopupWindow::GetAnimatedTileRect(int index, double &progressOut) const {
    RECT target = GetPaintTileRect(index);
    double eased = 1.0;
    AnimationProgress(index, GetTickCount64(), eased);
    progressOut = eased;

    if (!m_animationRunning) {
        return target;
    }

    const int tileWidth = target.right - target.left;
    const int tileHeight = target.bottom - target.top;

    const int offsetX = m_layout.windowOriginScreen.x - m_layout.contentOriginScreen.x;
    const int offsetY = m_layout.windowOriginScreen.y - m_layout.contentOriginScreen.y;
    const POINT anchorContent{
        m_anchorScreen.x - m_layout.contentOriginScreen.x + offsetX,
        m_anchorScreen.y - m_layout.contentOriginScreen.y + offsetY - m_scrollYPx
    };
    const POINT anchorTileTopLeft{
        anchorContent.x - tileWidth / 2,
        anchorContent.y - tileHeight / 2
    };

    const POINT from{anchorTileTopLeft.x, anchorTileTopLeft.y};
    const POINT to{target.left, target.top};
    const POINT current = m_closing ? LerpPoint(to, from, eased) : LerpPoint(from, to, eased);

    RECT result = target;
    result.left = current.x;
    result.top = current.y;
    result.right = current.x + tileWidth;
    result.bottom = current.y + tileHeight;
    return result;
}

int PopupWindow::HitTestClient(POINT clientPoint) const {
    if (m_emptyFolder) {
        return -1;
    }
    for (int i = static_cast<int>(m_entries.size()) - 1; i >= 0; --i) {
        if (PtInRect(&m_layout.tiles[static_cast<size_t>(i)],
                     POINT{
                         clientPoint.x - (m_layout.windowOriginScreen.x - m_layout.contentOriginScreen.x),
                         clientPoint.y - (m_layout.windowOriginScreen.y - m_layout.contentOriginScreen.y) + m_scrollYPx
                     })) {
            // The quick content-space test above is exact for the
            // non-overlapping layouts; verify with the paint rect
            // for the overlapping polar layouts.
            const RECT paintTile = GetPaintTileRect(i);
            if (PtInRect(&paintTile, clientPoint)) {
                return i;
            }
        }
    }
    return -1;
}

void PopupWindow::DrawBackground(HDC dc, const RECT &clientRect) {
    // DWM-acrylic mode: there is no background to draw — OnPaint
    // pre-fills the matte DIBs (opaque black/white) and the
    // reconstructed alpha leaves untouched pixels transparent so
    // DWM's live acrylic material shows through. The mattes are
    // filled in OnPaint because this function does not know which
    // matte the dc belongs to.
    if (m_useDwmBackdrop) {
        UNREFERENCED_PARAMETER(dc);
        UNREFERENCED_PARAMETER(clientRect);
        return;
    }
    // The background fills the whole client rect; the rounded
    // corners, the 1px border and their anti-aliasing are applied
    // afterwards in OnPaint from the cached coverage masks (the
    // old GDI RoundRect fill/border left hard pixel steps along
    // the arcs, and unfitted corner pixels could keep stale DIB
    // contents showing through the smoothed edge).
    if (HDC backdropDc = m_backdrop.GetDc()) {
        // Frosted backdrop captured at open time (blurred desktop
        // blended over the theme color by the transparency setting).
        BitBlt(dc, clientRect.left, clientRect.top,
               clientRect.right - clientRect.left, clientRect.bottom - clientRect.top,
               backdropDc, 0, 0, SRCCOPY);
        return;
    }

    HBRUSH brush = CreateSolidBrush(m_backgroundColor);
    FillRect(dc, &clientRect, brush);
    DeleteObject(brush);
}

void PopupWindow::DrawEntry(HDC dc, int index, const RECT &tileRect, double progress) {
    const PopupEntry &entry = m_entries[static_cast<size_t>(index)];
    const bool isHovered = index == m_hoverIndex;
    const bool isSelected = index == m_selectedIndex;

    if (isHovered || isSelected) {
        HBRUSH brush = CreateSolidBrush(m_hoverColor);
        HPEN pen = CreatePen(PS_SOLID, 1, isSelected ? m_selectedBorderColor : m_hoverColor);
        HGDIOBJ oldBrush = SelectObject(dc, brush);
        HGDIOBJ oldPen = SelectObject(dc, pen);
        RoundRect(dc, tileRect.left + 2, tileRect.top + 2, tileRect.right - 1, tileRect.bottom - 1, 10, 10);
        SelectObject(dc, oldBrush);
        SelectObject(dc, oldPen);
        DeleteObject(brush);
        DeleteObject(pen);
    }

    const double iconScale = m_animationRunning ? (0.35 + 0.65 * std::max(0.0, std::min(1.0, progress))) : 1.0;
    const double shrinkForClosing = m_closing && m_animationRunning ? (1.0 - 0.65 * progress) : 1.0;
    const int drawnIconSize = std::max(8, static_cast<int>(std::lround(
                                           static_cast<double>(m_effectiveIconSizePx) * iconScale * shrinkForClosing)));

    int iconX = tileRect.left;
    int iconY = tileRect.top;

    if (m_metrics.isList && m_settings.showLabels) {
        iconX = tileRect.left + MulDiv(8, static_cast<int>(m_dpi), 96);
        iconY = tileRect.top + ((tileRect.bottom - tileRect.top) - drawnIconSize) / 2;
    } else if (!m_settings.showLabels) {
        // Icon-only tile: center the icon in the square cell.
        iconX = tileRect.left + ((tileRect.right - tileRect.left) - drawnIconSize) / 2;
        iconY = tileRect.top + ((tileRect.bottom - tileRect.top) - drawnIconSize) / 2;
    } else {
        iconX = tileRect.left + ((tileRect.right - tileRect.left) - drawnIconSize) / 2;
        iconY = tileRect.top + m_metrics.paddingPx +
                ((m_effectiveIconSizePx - drawnIconSize) / 2);
    }

    if (entry.icon != nullptr) {
        DrawIconEx(dc, iconX, iconY, entry.icon, drawnIconSize, drawnIconSize, 0, nullptr, DI_NORMAL);
    }

    if (!m_settings.showLabels) {
        return;
    }

    // Label via DrawShadowText (comctl32 — the same call the
    // desktop SysListView32 uses), in two passes over the same
    // rect: a far shadow pass at (2,2) drawn fully black (its
    // main text is covered by the second pass), then the normal
    // (1,1) shadow pass with the real text on top. The union
    // keeps the (1,1) fringe at the top-left while extending the
    // bottom-right fringe to 2px — a single offset shift would
    // trade one corner against the other. The font is
    // grayscale-antialiased while the shadow is on (see font
    // creation in LoadFolder).
    const bool labelShadow = ResolveLabelShadow(m_settings.labelShadow);
    const auto drawLabel = [&](const RECT &textRect, UINT format) {
        HFONT oldFont = m_font != nullptr ? static_cast<HFONT>(SelectObject(dc, m_font)) : nullptr;
        const COLORREF oldColor = SetTextColor(dc, m_textColor);
        const int oldBkMode = SetBkMode(dc, TRANSPARENT);
        if (labelShadow) {
            constexpr int offset = 1;
            const int onePx = std::max(1, MulDiv(1, static_cast<int>(m_dpi), 96));
            RECT farRect = textRect;
            OffsetRect(&farRect, offset, offset);
            farRect.bottom += 2;
            farRect.right += 2;
            DrawShadowText(dc, entry.name.c_str(), -1, &farRect, format,
                            RGB(80, 80, 80), RGB(0, 0, 0), onePx * offset * 2, onePx * offset );
            RECT labelRect = textRect;
            labelRect.bottom += 3;
            labelRect.right += 3;
            DrawShadowText(dc, entry.name.c_str(), -1, &labelRect, format,
                           m_textColor, RGB(0, 0, 0), onePx * offset, onePx * offset);
        } else {
            RECT labelRect = textRect;
            DrawTextW(dc, entry.name.c_str(), -1, &labelRect, format);
        }
        SetBkMode(dc, oldBkMode);
        SetTextColor(dc, oldColor);
        if (oldFont != nullptr) {
            SelectObject(dc, oldFont);
        }
    };

    if (m_metrics.isList) {
        RECT textRect{};
        textRect.left = tileRect.left + MulDiv(8, static_cast<int>(m_dpi), 96) +
                        m_effectiveIconSizePx + MulDiv(10, static_cast<int>(m_dpi), 96);
        textRect.top = tileRect.top;
        textRect.right = tileRect.right - MulDiv(12, static_cast<int>(m_dpi), 96);
        textRect.bottom = tileRect.bottom;
        drawLabel(textRect, DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX | DT_LEFT | DT_NOCLIP);
    } else {
        RECT textRect{};
        textRect.left = tileRect.left + 4;
        textRect.top = tileRect.top + m_metrics.paddingPx + m_effectiveIconSizePx + 4;
        textRect.right = tileRect.right - 4;
        textRect.bottom = tileRect.bottom - 2;
        drawLabel(textRect, DT_CENTER | DT_WORDBREAK | DT_END_ELLIPSIS | DT_NOPREFIX);
    }
}

void PopupWindow::DrawEmptyFolder(HDC dc, const RECT &clientRect) {
    HFONT oldFont = nullptr;
    if (m_font != nullptr) {
        oldFont = static_cast<HFONT>(SelectObject(dc, m_font));
    }
    const COLORREF oldColor = SetTextColor(dc, m_textColor);
    const int oldBkMode = SetBkMode(dc, TRANSPARENT);
    RECT textRect = clientRect;
    DrawTextW(dc, Loc().Get(L"popup.empty").c_str(), -1, &textRect,
              DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    SetTextColor(dc, oldColor);
    SetBkMode(dc, oldBkMode);
    if (oldFont != nullptr) {
        SelectObject(dc, oldFont);
    }
}

void PopupWindow::PaintContents(HDC dc) {
    RECT clientRect{};
    GetClientRect(&clientRect);
    DrawBackground(dc, clientRect);

    if (m_emptyFolder) {
        DrawEmptyFolder(dc, clientRect);
        return;
    }

    for (int i = 0; i < static_cast<int>(m_entries.size()); ++i) {
        double progress = 1.0;
        const RECT tileRect = GetAnimatedTileRect(i, progress);
        if (tileRect.right <= clientRect.left || tileRect.left >= clientRect.right ||
            tileRect.bottom <= clientRect.top || tileRect.top >= clientRect.bottom) {
            continue;
        }
        // Simple clipping to the client area for partly off-screen tiles.
        HRGN clip = CreateRectRgnIndirect(&clientRect);
        HGDIOBJ oldClip = nullptr;
        if (clip != nullptr) {
            oldClip = SelectObject(dc, clip);
        }
        DrawEntry(dc, i, tileRect, progress);
        if (clip != nullptr) {
            SelectObject(dc, oldClip);
            DeleteObject(clip);
        }
    }
}

void PopupWindow::TrackMouseLeaveOnce() {
    if (m_mouseTracking) {
        return;
    }
    TRACKMOUSEEVENT tracking{};
    tracking.cbSize = sizeof(tracking);
    tracking.dwFlags = TME_LEAVE;
    tracking.hwndTrack = m_hWnd;
    if (TrackMouseEvent(&tracking)) {
        m_mouseTracking = true;
    }
}

void PopupWindow::EnsureTooltip() {
    if (m_tooltip != nullptr && ::IsWindow(m_tooltip)) {
        return;
    }
    m_tooltip = CreateWindowExW(WS_EX_TOPMOST, TOOLTIPS_CLASSW, nullptr,
                                WS_POPUP | TTS_ALWAYSTIP | TTS_NOPREFIX,
                                CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT,
                                m_hWnd, nullptr, GetModuleHandleW(nullptr), nullptr);
    if (m_tooltip != nullptr) {
        // Allow long file names to show on one line when possible.
        ::SendMessageW(m_tooltip, TTM_SETMAXTIPWIDTH, 0, static_cast<LPARAM>(MulDiv(640, static_cast<int>(m_dpi), 96)));
    }
}

void PopupWindow::DestroyTooltip() {
    if (m_tooltip != nullptr) {
        if (::IsWindow(m_tooltip)) {
            HideTooltip();
            ::DestroyWindow(m_tooltip);
        }
        m_tooltip = nullptr;
    }
    m_tooltipToolAdded = false;
    m_tooltipText.clear();
}

void PopupWindow::HideTooltip() {
    if (m_tooltip == nullptr || !::IsWindow(m_tooltip) || m_tooltipText.empty()) {
        return;
    }
    TOOLINFOW toolInfo{};
    toolInfo.cbSize = sizeof(toolInfo);
    toolInfo.hwnd = m_hWnd;
    toolInfo.uId = 1;
    toolInfo.lpszText = m_tooltipText.data();
    ::SendMessageW(m_tooltip, TTM_TRACKACTIVATE, FALSE, reinterpret_cast<LPARAM>(&toolInfo));
}

void PopupWindow::UpdateTooltipForHover() {
    if (m_settings.showLabels || m_closing || m_rebuilding || m_tooltip == nullptr || !::IsWindow(m_tooltip)) {
        HideTooltip();
        return;
    }
    if (m_hoverIndex < 0 || m_hoverIndex >= static_cast<int>(m_entries.size())) {
        HideTooltip();
        return;
    }

    if (m_tooltipToolAdded) {
        TOOLINFOW oldToolInfo{};
        oldToolInfo.cbSize = sizeof(oldToolInfo);
        oldToolInfo.hwnd = m_hWnd;
        oldToolInfo.uId = 1;
        ::SendMessageW(m_tooltip, TTM_DELTOOL, 0, reinterpret_cast<LPARAM>(&oldToolInfo));
        m_tooltipToolAdded = false;
    }

    const PopupEntry &entry = m_entries[static_cast<size_t>(m_hoverIndex)];
    m_tooltipText = entry.name;

    TOOLINFOW toolInfo{};
    toolInfo.cbSize = sizeof(toolInfo);
    toolInfo.hwnd = m_hWnd;
    toolInfo.uId = 1;
    toolInfo.lpszText = m_tooltipText.data();
    toolInfo.rect = GetPaintTileRect(m_hoverIndex);
    ::SendMessageW(m_tooltip, TTM_ADDTOOL, 0, reinterpret_cast<LPARAM>(&toolInfo));
    m_tooltipToolAdded = true;
    ::SendMessageW(m_tooltip, TTM_TRACKACTIVATE, TRUE, reinterpret_cast<LPARAM>(&toolInfo));

    // Place the tip above the tile (below it when there is no room
    // above), centered on the tile and clamped to the work area.
    RECT tipRect{};
    if (::GetWindowRect(m_tooltip, &tipRect)) {
        RECT tileRect = GetPaintTileRect(m_hoverIndex);
        POINT tileTopLeft{tileRect.left, tileRect.top};
        POINT tileBottomRight{tileRect.right, tileRect.bottom};
        ::ClientToScreen(m_hWnd, &tileTopLeft);
        ::ClientToScreen(m_hWnd, &tileBottomRight);
        const int tipWidth = tipRect.right - tipRect.left;
        const int tipHeight = tipRect.bottom - tipRect.top;
        const int tileCenterX = (tileTopLeft.x + tileBottomRight.x) / 2;
        int tipX = tileCenterX - tipWidth / 2;
        int tipY = tileTopLeft.y - tipHeight - 4;
        if (tipY < m_workArea.top) {
            tipY = tileBottomRight.y + 4;
        }
        const int workLeft = static_cast<int>(m_workArea.left);
        const int workTop = static_cast<int>(m_workArea.top);
        const int workRight = static_cast<int>(m_workArea.right);
        const int workBottom = static_cast<int>(m_workArea.bottom);
        tipX = std::max(workLeft, std::min(tipX, std::max(workLeft, workRight - tipWidth)));
        tipY = std::max(workTop, std::min(tipY, std::max(workTop, workBottom - tipHeight)));
        ::SetWindowPos(m_tooltip, HWND_TOPMOST, tipX, tipY, 0, 0, SWP_NOSIZE | SWP_NOACTIVATE);
    }
}

bool PopupWindow::IsBypassPressed() const {
    const UINT virtualKey = BypassVirtualKey(m_settings.bypassKey);
    return virtualKey != 0 && (GetAsyncKeyState(static_cast<int>(virtualKey)) & 0x8000) != 0;
}

bool PopupWindow::IsAltPressed() const {
    return (GetAsyncKeyState(VK_MENU) & 0x8000) != 0;
}

bool PopupWindow::ResolveEntryFolder(const PopupEntry &entry, std::wstring &folderPath) const {
    if (entry.isDirectory) {
        // Real folders and symlinks/junctions to folders.
        folderPath = entry.path;
        return true;
    }
    if (entry.path.size() > 4 &&
        _wcsicmp(entry.path.c_str() + entry.path.size() - 4, L".lnk") == 0) {
        std::wstring target;
        bool targetIsDirectory = false;
        if (DesktopView::ResolveShortcutTarget(entry.path, target, targetIsDirectory) && targetIsDirectory) {
            folderPath = target;
            return true;
        }
    }
    return false;
}

void PopupWindow::OpenEntryPath(const std::wstring &path) {
    const std::wstring workingDirectory = ParentDirectoryForPath(path);
    SHELLEXECUTEINFOW executeInfo{};
    executeInfo.cbSize = sizeof(executeInfo);
    executeInfo.fMask = SEE_MASK_NOASYNC;
    executeInfo.hwnd = m_hWnd;
    executeInfo.lpVerb = L"open";
    executeInfo.lpFile = path.c_str();
    if (!workingDirectory.empty()) {
        executeInfo.lpDirectory = workingDirectory.c_str();
    }
    executeInfo.nShow = SW_SHOWNORMAL;
    ShellExecuteExW(&executeInfo);
}

void PopupWindow::ShowEntryContextMenu(int index, POINT screenPoint) {
    if (m_closing || index < 0 || index >= static_cast<int>(m_entries.size())) {
        return;
    }
    const PopupEntry &entry = m_entries[static_cast<size_t>(index)];
    if (entry.path.empty()) {
        return;
    }
    HideTooltip();
    // Belt and braces: never show a menu against a stale owner HWND
    // (e.g. one captured before this window incarnation existed).
    m_contextMenu.SetOwnerHwnd(m_hWnd);
    m_contextMenu.ShowEntry(index, entry.path, screenPoint, m_settings, entry.isBack);
}

void PopupWindow::ShowKeyboardContextMenu() {
    if (m_closing || m_entries.empty()) {
        return;
    }
    // Gather entryPaths for the context menu's keyboard placement.
    std::vector<std::wstring> entryPaths;
    entryPaths.reserve(m_entries.size());
    for (const auto &entry: m_entries) {
        entryPaths.push_back(entry.path);
    }

    const int index = m_contextMenu.ShowKeyboardContextMenu(entryPaths,
                                                            m_selectedIndex, m_hoverIndex);
    if (index < 0) {
        return;
    }

    RECT tileRect = GetPaintTileRect(index);
    POINT screenPoint{
        (tileRect.left + tileRect.right) / 2,
        (tileRect.top + tileRect.bottom) / 2
    };
    ::ClientToScreen(m_hWnd, &screenPoint);
    m_hoverIndex = index;
    m_selectedIndex = index;
    UpdateTooltipForHover();
    ::InvalidateRect(m_hWnd, nullptr, FALSE);
    DebugLog(L"ShowKeyboardContextMenu index=%d point=(%d,%d)", index, screenPoint.x, screenPoint.y);
    ShowEntryContextMenu(index, screenPoint);
}

// PopupContextMenu forwarding: PopupWindow receives menu messages
// from its message map and forwards them to m_contextMenu.
LRESULT PopupWindow::OnMenuWorkerMessage(UINT, WPARAM wParam, LPARAM lParam, BOOL &) {
    const UINT code = static_cast<UINT>(wParam);
    const unsigned long long messageId = static_cast<unsigned long long>(lParam);
    return m_contextMenu.HandleWorkerMessage(code, messageId);
}

// Activates a popup entry: folders (and folder shortcuts/symlinks)
// rebuild the popup with their contents instead of opening
// Explorer; holding the configured bypass key keeps the normal
// Explorer behavior. Holding Alt instead shows the entry's system
// properties (like Alt+double-click in Explorer) and takes
// precedence over both the in-popup navigation/back and the
// bypass key. The rebuild itself is deferred to a posted
// message so the current button-up handler finishes first.
void PopupWindow::ActivateEntry(int index) {
    if (index < 0 || index >= static_cast<int>(m_entries.size())) {
        return;
    }
    const PopupEntry entry = m_entries[static_cast<size_t>(index)];
    DebugLog(L"ActivateEntry index=%d name=%s path=%s isDir=%d isBack=%d bypass=%d alt=%d", index, entry.name.c_str(),
             entry.path.c_str(), entry.isDirectory ? 1 : 0, entry.isBack ? 1 : 0,
             IsBypassPressed() ? 1 : 0, IsAltPressed() ? 1 : 0);

    if (IsAltPressed() && !entry.path.empty()) {
        DebugLog(L"ActivateEntry Alt properties path=%s", entry.path.c_str());
        SHObjectProperties(m_hWnd, SHOP_FILEPATH, entry.path.c_str(), nullptr);
        ClosePopup(false);
        return;
    }

    if (entry.isBack) {
        ::PostMessageW(m_hWnd, WM_APP + 1, 1, 0);
        return;
    }

    std::wstring folderPath;
    if (ResolveEntryFolder(entry, folderPath)) {
        if (IsBypassPressed()) {
            OpenEntryPath(folderPath);
            ClosePopup(true);
        } else {
            m_pendingNavigatePath = folderPath;
            ::PostMessageW(m_hWnd, WM_APP + 1, 0, 0);
        }
        return;
    }

    OpenEntryPath(entry.path);
    ClosePopup(true);
}

void PopupWindow::OpenEntry(int index) {
    if (index < 0 || index >= static_cast<int>(m_entries.size())) {
        return;
    }
    OpenEntryPath(m_entries[static_cast<size_t>(index)].path);
}

void PopupWindow::ActivateSelectedOrHovered() {
    int index = m_selectedIndex;
    if (index < 0) {
        index = m_hoverIndex;
    }
    if (index >= 0) {
        ActivateEntry(index);
    }
}

LRESULT PopupWindow::OnNavigate(UINT, WPARAM wParam, LPARAM, BOOL &) {
    DebugLog(L"OnNavigate wParam=%d pending=%s stack=%d hwnd=%p", static_cast<int>(wParam),
             m_pendingNavigatePath.c_str(), static_cast<int>(m_pathStack.size()), reinterpret_cast<void *>(m_hWnd));
    if (wParam == 1) {
        m_pendingNavigatePath.clear();
        if (m_pathStack.size() > 1) {
            m_pathStack.pop_back();
            m_ignoreNextButtonUp = false;
            LoadFolder(m_pathStack.back());
        }
        return 0;
    }
    if (!m_pendingNavigatePath.empty()) {
        const std::wstring target = m_pendingNavigatePath;
        m_pendingNavigatePath.clear();
        m_pathStack.push_back(target);
        m_ignoreNextButtonUp = false;
        LoadFolder(target);
    }
    return 0;
}

void PopupWindow::EnsureDibCache(int width, int height) {
    if (m_cachedDib != nullptr && m_cachedDibWidth == width && m_cachedDibHeight == height) {
        return;
    }

    // Size changed (or first call): free the old DIB and create a new one.
    if (m_cachedDibDc != nullptr) {
        if (m_cachedDibOldBitmap != nullptr) {
            SelectObject(m_cachedDibDc, m_cachedDibOldBitmap);
        }
        DeleteDC(m_cachedDibDc);
        m_cachedDibDc = nullptr;
        m_cachedDibOldBitmap = nullptr;
    }
    if (m_cachedDib != nullptr) {
        DeleteObject(m_cachedDib);
        m_cachedDib = nullptr;
    }
    m_cachedDibBits = nullptr;

    m_cachedDibWidth = width;
    m_cachedDibHeight = height;

    HDC screenDc = ::GetDC(nullptr);
    if (screenDc == nullptr) {
        return;
    }

    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(bmi.bmiHeader);
    bmi.bmiHeader.biWidth = width;
    bmi.bmiHeader.biHeight = -height; // top-down
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    m_cachedDib = CreateDIBSection(screenDc, &bmi, DIB_RGB_COLORS, &m_cachedDibBits, nullptr, 0);
    ::ReleaseDC(nullptr, screenDc);

    if (m_cachedDib != nullptr && m_cachedDibBits != nullptr) {
        // Lazily create the memory DC so we can select into it; the
        // DIB is reusable across frames until the size changes.
        m_cachedDibDc = CreateCompatibleDC(nullptr);
        if (m_cachedDibDc != nullptr) {
            m_cachedDibOldBitmap = SelectObject(m_cachedDibDc, m_cachedDib);
        }
    }
}

void PopupWindow::EnsureSecondDibCache(int width, int height) {
    if (m_cachedDib2 != nullptr && m_cachedDibWidth2 == width && m_cachedDibHeight2 == height) {
        return;
    }

    if (m_cachedDibDc2 != nullptr) {
        if (m_cachedDibOldBitmap2 != nullptr) {
            SelectObject(m_cachedDibDc2, m_cachedDibOldBitmap2);
        }
        DeleteDC(m_cachedDibDc2);
        m_cachedDibDc2 = nullptr;
        m_cachedDibOldBitmap2 = nullptr;
    }
    if (m_cachedDib2 != nullptr) {
        DeleteObject(m_cachedDib2);
        m_cachedDib2 = nullptr;
    }
    m_cachedDibBits2 = nullptr;

    m_cachedDibWidth2 = width;
    m_cachedDibHeight2 = height;

    HDC screenDc = ::GetDC(nullptr);
    if (screenDc == nullptr) {
        return;
    }

    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(bmi.bmiHeader);
    bmi.bmiHeader.biWidth = width;
    bmi.bmiHeader.biHeight = -height; // top-down
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    m_cachedDib2 = CreateDIBSection(screenDc, &bmi, DIB_RGB_COLORS, &m_cachedDibBits2, nullptr, 0);
    ::ReleaseDC(nullptr, screenDc);

    if (m_cachedDib2 != nullptr && m_cachedDibBits2 != nullptr) {
        m_cachedDibDc2 = CreateCompatibleDC(nullptr);
        if (m_cachedDibDc2 != nullptr) {
            m_cachedDibOldBitmap2 = SelectObject(m_cachedDibDc2, m_cachedDib2);
        }
    }
}

void PopupWindow::EnsureRoundRectMasks(int width, int height) {
    const size_t pixelCount = static_cast<size_t>(width) * static_cast<size_t>(height);
    if (m_roundRectAlphaMask.size() == pixelCount && m_cachedDibWidth == width && m_cachedDibHeight == height) {
        return;
    }

    // Anti-aliased coverage from the signed distance at each pixel
    // centre (see RoundedRectMask.h): edge pixels along the corner
    // arcs get partial alpha/border values instead of the old
    // binary in/out step, so DWM blends them smoothly with the
    // desktop behind the popup.
    m_roundRectAlphaMask.resize(pixelCount);
    m_roundRectBorderMask.resize(pixelCount);
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            const double distance = RoundedRectSignedDistance(
                x + 0.5, y + 0.5, 0.0, 0.0,
                static_cast<double>(width), static_cast<double>(height),
                static_cast<double>(kCornerRadiusPx));
            const size_t index = static_cast<size_t>(y) * static_cast<size_t>(width) + static_cast<size_t>(x);
            m_roundRectAlphaMask[index] = RoundedRectCoverageFromDistance(distance);
            m_roundRectBorderMask[index] = RoundedRectBorderCoverageFromDistance(distance);
        }
    }
}

LRESULT PopupWindow::OnPaint(UINT, WPARAM, LPARAM, BOOL &) {
    PAINTSTRUCT paint{};
    HDC dc = BeginPaint(&paint);
    RECT clientRect{};
    GetClientRect(&clientRect);
    const int width = std::max(1, static_cast<int>(clientRect.right));
    const int height = std::max(1, static_cast<int>(clientRect.bottom));

    // Reuse the cached DIB section across frames: it is (re)created
    // only when the window size changes (e.g. navigation), not on
    // every WM_PAINT.  This avoids a heap allocation for the bitmap
    // header + backing memory + a full-screen pixel scan on every
    // animation frame (~60 fps on a wide monitor).
    EnsureDibCache(width, height);
    if (m_useDwmBackdrop) {
        EnsureSecondDibCache(width, height);
    }
    EnsureRoundRectMasks(width, height);

    if (m_cachedDibDc == nullptr || m_cachedDibBits == nullptr ||
        (m_useDwmBackdrop && (m_cachedDibDc2 == nullptr || m_cachedDibBits2 == nullptr))) {
        EndPaint(&paint);
        return 0;
    }

    if (m_useDwmBackdrop) {
        // Paint the contents over opaque black and white mattes.
        // GDI leaves the alpha byte untouched (FillRect/TextOut
        // on a cleared DIB keep alpha 0), so the content alpha
        // cannot be painted directly; it is reconstructed from
        // the matte pair in the loop below, leaving untouched
        // pixels transparent for DWM's acrylic backdrop to show
        // through. DrawBackground is a no-op in this mode.
        HBRUSH blackBrush = CreateSolidBrush(RGB(0, 0, 0));
        if (blackBrush != nullptr) {
            FillRect(m_cachedDibDc, &clientRect, blackBrush);
            DeleteObject(blackBrush);
        }
        HBRUSH whiteBrush = CreateSolidBrush(RGB(255, 255, 255));
        if (whiteBrush != nullptr) {
            FillRect(m_cachedDibDc2, &clientRect, whiteBrush);
            DeleteObject(whiteBrush);
        }
        // One animation tick for both matte passes (see
        // m_frameTickOverride): the reconstruction assumes the
        // two paints drew identical content.
        m_frameTickOverride = GetTickCount64();
        PaintContents(m_cachedDibDc);
        PaintContents(m_cachedDibDc2);
        m_frameTickOverride = 0;
    } else {
        m_frameTickOverride = GetTickCount64();
        PaintContents(m_cachedDibDc);
        m_frameTickOverride = 0;
    }
    EndPaint(&paint);

    // Apply the cached anti-aliased masks in Legacy mode: blend each
    // pixel toward the border colour along the edge band and set its
    // alpha from the corner coverage (premultiplied, as
    // UpdateLayeredWindow expects). Interior pixels are untouched
    // apart from the alpha force to 255; corner-arc pixels get
    // partial alpha so the rounding blends smoothly with the desktop
    // instead of showing binary pixel steps. In DWM mode the popup is
    // square with no drawn border or rounded corners, and alpha comes
    // solely from the black/white matte reconstruction (untouched
    // background pixels stay fully transparent).
    const uint8_t *alphaMask = m_roundRectAlphaMask.data();
    const uint8_t *borderMask = m_roundRectBorderMask.data();
    DWORD *pixels = static_cast<DWORD *>(m_cachedDibBits);
    DWORD *mattePixels = m_useDwmBackdrop ? static_cast<DWORD *>(m_cachedDibBits2) : nullptr;
    const size_t pixelCount = static_cast<size_t>(width) * static_cast<size_t>(height);
    for (size_t i = 0; i < pixelCount; ++i) {
        pixels[i] = m_useDwmBackdrop
                        ? ApplyDwmMatteCoverage(pixels[i], mattePixels[i])
                        : ApplyRoundedRectCoverage(pixels[i], alphaMask[i], borderMask[i],
                                                   m_borderColor);
    }

    RECT windowRect{};
    ::GetWindowRect(m_hWnd, &windowRect);
    POINT destination{windowRect.left, windowRect.top};
    SIZE size{width, height};
    POINT source{0, 0};
    BLENDFUNCTION blend{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
    HDC screenDc = ::GetDC(nullptr);
    if (screenDc != nullptr) {
        UpdateLayeredWindow(m_hWnd, screenDc, &destination, &size, m_cachedDibDc, &source, 0,
                            &blend, ULW_ALPHA);
        ::ReleaseDC(nullptr, screenDc);
    }

    return 0;
}

LRESULT PopupWindow::OnEraseBackground(UINT, WPARAM, LPARAM, BOOL &) {
    return 1;
}

LRESULT PopupWindow::OnTimer(UINT msg, WPARAM wParam, LPARAM, BOOL &handled) {
    if (wParam == kContextMenuTimerId) {
        ::KillTimer(m_hWnd, kContextMenuTimerId);
        m_contextMenu.HandleTimerTimeout(m_hWnd);
        handled = TRUE;
        return 0;
    }
    if (wParam != kAnimationTimerId) {
        handled = FALSE;
        return 0;
    }

    const ULONGLONG now = m_frameTickOverride != 0 ? m_frameTickOverride : GetTickCount64();
    const ULONGLONG elapsed = now >= m_animationStartTick ? now - m_animationStartTick : 0;
    const int limit = m_closing ? m_closeDurationMs : m_durationMs;

    ::InvalidateRect(m_hWnd, nullptr, FALSE);
    if (static_cast<long long>(elapsed) >= limit) {
        ::KillTimer(m_hWnd, kAnimationTimerId);
        if (m_closing) {
            DestroyWindow();
        } else {
            m_animationRunning = false;
            ::InvalidateRect(m_hWnd, nullptr, FALSE);
        }
    }
    handled = TRUE;
    return 0;
}

LRESULT PopupWindow::OnLButtonDown(UINT, WPARAM, LPARAM lParam, BOOL &) {
    // A button-down reaching the popup is always a fresh user
    // click: the desktop click that opened the popup had its down
    // swallowed by the mouse hook, so it can never produce one
    // here. Clear the trigger-up guard now — its button-up may
    // have landed outside the popup (e.g. just above it near a
    // screen edge) and never arrived, which used to eat the
    // first real click inside the list.
    m_ignoreNextButtonUp = false;
    if (m_closing) {
        return 0;
    }
    const POINT point{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
    m_lastMouseClient = point;
    m_pressedIndex = HitTestClient(point);
    if (m_pressedIndex >= 0) {
        m_selectedIndex = m_pressedIndex;
    }
    ::SetCapture(m_hWnd);
    ::InvalidateRect(m_hWnd, nullptr, FALSE);
    return 0;
}

LRESULT PopupWindow::OnLButtonUp(UINT, WPARAM, LPARAM lParam, BOOL &) {
    DebugLog(L"OnLButtonUp ignore=%d pressed=%d closing=%d", m_ignoreNextButtonUp ? 1 : 0, m_pressedIndex,
             m_closing ? 1 : 0);
    if (m_ignoreNextButtonUp) {
        // The button-up that belongs to the desktop double-click
        // which opened this popup must not dismiss it. (No
        // button-down preceded it here: the hook swallowed that.)
        m_ignoreNextButtonUp = false;
        m_pressedIndex = -1;
        return 0;
    }
    const POINT point{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
    const int pressed = m_pressedIndex;
    m_pressedIndex = -1;
    if (::GetCapture() == m_hWnd) {
        ReleaseCapture();
    }

    if (m_closing) {
        return 0;
    }

    const int hit = HitTestClient(point);
    if (pressed >= 0 && hit == pressed) {
        ActivateEntry(pressed);
    } else if (pressed < 0 && hit < 0) {
        // A click on the popup background dismisses it.
        ClosePopup(true);
    }
    ::InvalidateRect(m_hWnd, nullptr, FALSE);
    return 0;
}

LRESULT PopupWindow::OnMouseMove(UINT, WPARAM, LPARAM lParam, BOOL &) {
    const POINT point{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
    m_lastMouseClient = point;
    const int hit = HitTestClient(point);
    if (hit != m_hoverIndex) {
        m_hoverIndex = hit;
        if (hit >= 0) {
            m_selectedIndex = hit;
        }
        UpdateTooltipForHover();
        ::InvalidateRect(m_hWnd, nullptr, FALSE);
    }
    TrackMouseLeaveOnce();
    return 0;
}

LRESULT PopupWindow::OnMouseLeave(UINT, WPARAM, LPARAM, BOOL &) {
    m_mouseTracking = false;
    m_hoverIndex = -1;
    m_lastMouseClient = POINT{-1, -1};
    HideTooltip();
    ::InvalidateRect(m_hWnd, nullptr, FALSE);
    return 0;
}

LRESULT PopupWindow::OnMouseWheel(UINT, WPARAM wParam, LPARAM, BOOL &) {
    if (!m_layout.scrollable) {
        return 0;
    }
    const int delta = GET_WHEEL_DELTA_WPARAM(wParam);
    const int step = std::max(24, m_metrics.tileHeightPx) * 3;
    const int next = m_scrollYPx - (delta / 120) * step;
    m_scrollYPx = std::max(0, std::min(m_layout.maxScrollYPx, next));
    if (m_lastMouseClient.x >= 0) {
        m_hoverIndex = HitTestClient(m_lastMouseClient);
        if (m_hoverIndex >= 0) {
            m_selectedIndex = m_hoverIndex;
        }
    }
    UpdateTooltipForHover();
    ::InvalidateRect(m_hWnd, nullptr, FALSE);
    return 0;
}

LRESULT PopupWindow::OnKeyDown(UINT, WPARAM wParam, LPARAM, BOOL &) {
    const int count = static_cast<int>(m_entries.size());
    if (wParam == VK_ESCAPE) {
        ClosePopup(true);
        return 0;
    }
    // Menu key / Shift+F10: show the entry context menu for the
    // selected (or hovered, or first) entry. The system may also
    // deliver a WM_CONTEXTMENU for the same keystroke; the tick
    // recorded by ShowKeyboardContextMenu makes OnContextMenu
    // swallow that duplicate.
    if (wParam == VK_APPS ||
        (wParam == VK_F10 && (GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0)) {
        ShowKeyboardContextMenu();
        return 0;
    }
    if (count == 0) {
        return 0;
    }

    int step = 1;
    switch (wParam) {
        case VK_RETURN:
        case VK_SPACE:
            ActivateSelectedOrHovered();
            return 0;
        case VK_DOWN:
            step = std::max(1, m_layout.columns);
            break;
        case VK_RIGHT:
            step = 1;
            break;
        case VK_UP:
            step = -std::max(1, m_layout.columns);
            break;
        case VK_LEFT:
            step = -1;
            break;
        case VK_NEXT:
            step = std::max(1, m_layout.columns) * 3;
            break;
        case VK_PRIOR:
            step = -std::max(1, m_layout.columns) * 3;
            break;
        default:
            return 0;
    }

    if (m_selectedIndex < 0) {
        m_selectedIndex = 0;
    } else {
        m_selectedIndex = std::max(0, std::min(count - 1, m_selectedIndex + step));
    }
    m_hoverIndex = m_selectedIndex;
    UpdateTooltipForHover();
    ::InvalidateRect(m_hWnd, nullptr, FALSE);
    return 0;
}

LRESULT PopupWindow::OnRButtonDown(UINT, WPARAM, LPARAM lParam, BOOL &) {
    // A right-button press on an entry must NOT close the popup:
    // destroying the window here made the following button-up (and
    // its WM_CONTEXTMENU) land on the desktop underneath, so the
    // desktop menu appeared instead. The entry is only selected
    // here; the shell context menu is shown from OnContextMenu.
    if (m_closing || m_contextMenu.IsActive()) {
        return 0;
    }
    const POINT point{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
    m_lastMouseClient = point;
    const int hit = HitTestClient(point);
    if (hit >= 0) {
        m_hoverIndex = hit;
        m_selectedIndex = hit;
        UpdateTooltipForHover();
        ::InvalidateRect(m_hWnd, nullptr, FALSE);
    }
    return 0;
}

LRESULT PopupWindow::OnContextMenu(UINT, WPARAM, LPARAM lParam, BOOL &) {
    if (m_contextMenu.IsActive() || m_closing) {
        return 0;
    }
    POINT screenPoint{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
    int index = -1;
    if (screenPoint.x == -1 && screenPoint.y == -1) {
        // Keyboard invocation (Menu key / Shift+F10) that arrived
        // as WM_CONTEXTMENU rather than WM_KEYDOWN: if the
        // keydown handler just showed the menu for this same
        // keystroke, swallow the duplicate.
        if (m_contextMenu.LastKeyboardMenuTick() != 0 &&
            GetTickCount64() - m_contextMenu.LastKeyboardMenuTick() <= 250) {
            m_contextMenu.ClearKeyboardMenuTick();
            return 0;
        }
        m_contextMenu.ClearKeyboardMenuTick();
        // Use the selected (or hovered, or first) entry and place
        // the menu at its tile. Falling back to the first entry
        // matters right after the popup opens, before anything
        // was hovered or selected with the keyboard.
        index = m_selectedIndex >= 0 ? m_selectedIndex : m_hoverIndex;
        if ((index < 0 || index >= static_cast<int>(m_entries.size())) && !m_entries.empty()) {
            index = 0;
        }
        if (index >= 0 && index < static_cast<int>(m_entries.size())) {
            RECT tileRect = GetPaintTileRect(index);
            screenPoint = POINT{
                (tileRect.left + tileRect.right) / 2,
                (tileRect.top + tileRect.bottom) / 2
            };
            ::ClientToScreen(m_hWnd, &screenPoint);
        }
    } else {
        POINT clientPoint = screenPoint;
        ::ScreenToClient(m_hWnd, &clientPoint);
        index = HitTestClient(clientPoint);
    }

    if (index >= 0 && index < static_cast<int>(m_entries.size())) {
        m_hoverIndex = index;
        m_selectedIndex = index;
        ::InvalidateRect(m_hWnd, nullptr, FALSE);
        ShowEntryContextMenu(index, screenPoint);
    }
    // No entry under the point: swallow the message (the popup
    // stays open and the desktop menu must not appear through it).
    return 0;
}

// The clean menu is built, tracked and invoked on the UI thread,
// and its IContextMenu2/3 need the WM_INITMENU-style forwarding —
// PopupContextMenu handles whether each message applies and returns
// whether it consumed the message. See PopupContextMenu for the
// full-shell-menu exception (worker thread, not forwarded).
LRESULT PopupWindow::OnInitMenu(UINT msg, WPARAM wParam, LPARAM lParam, BOOL &handled) {
    LRESULT result = 0;
    if (m_contextMenu.ForwardMenuMessage(msg, wParam, lParam, result)) {
        handled = TRUE;
        return result;
    }
    handled = FALSE;
    return 0;
}

LRESULT PopupWindow::OnInitMenuPopup(UINT msg, WPARAM wParam, LPARAM lParam, BOOL &handled) {
    LRESULT result = 0;
    if (m_contextMenu.ForwardMenuMessage(msg, wParam, lParam, result)) {
        handled = TRUE;
        return result;
    }
    handled = FALSE;
    return 0;
}

LRESULT PopupWindow::OnMeasureItem(UINT msg, WPARAM wParam, LPARAM lParam, BOOL &handled) {
    LRESULT result = 0;
    if (m_contextMenu.ForwardMenuMessage(msg, wParam, lParam, result)) {
        handled = TRUE;
        return result;
    }
    handled = FALSE;
    return 0;
}

LRESULT PopupWindow::OnDrawItem(UINT msg, WPARAM wParam, LPARAM lParam, BOOL &handled) {
    LRESULT result = 0;
    if (m_contextMenu.ForwardMenuMessage(msg, wParam, lParam, result)) {
        handled = TRUE;
        return result;
    }
    handled = FALSE;
    return 0;
}

LRESULT PopupWindow::OnMenuChar(UINT msg, WPARAM wParam, LPARAM lParam, BOOL &handled) {
    LRESULT result = 0;
    if (m_contextMenu.ForwardMenuMessage(msg, wParam, lParam, result)) {
        handled = TRUE;
        return result;
    }
    handled = FALSE;
    return 0;
}

LRESULT PopupWindow::OnActivateApp(UINT, WPARAM wParam, LPARAM, BOOL &) {
    DebugLog(L"OnActivateApp active=%d hasFocus=%d closing=%d hwnd=%p", static_cast<int>(wParam), m_hasFocus ? 1 : 0,
             m_closing ? 1 : 0, reinterpret_cast<void *>(m_hWnd));
    if (wParam == FALSE && m_hasFocus && !m_closing && !m_rebuilding && !m_contextMenu.IsActive()) {
        ClosePopup(false);
    }
    return 0;
}

LRESULT PopupWindow::OnNcActivate(UINT, WPARAM wParam, LPARAM lParam, BOOL &handled) {
    if (!m_useDwmBackdrop) {
        handled = FALSE;
        return 0;
    }
    // DWM swaps the acrylic material for its inactive fallback when
    // the active-caption state clears (WS_ACTIVECAPTION), which
    // Windows signals with WM_NCACTIVATE(FALSE). Keep the frame
    // active for the whole DWM popup lifetime so transient
    // deactivation (context menu, rebuilding, foreground handoff)
    // does not make the acrylic disappear — real focus tracking
    // and dismissal still run through WM_ACTIVATEAPP/WM_KILLFOCUS.
    UNREFERENCED_PARAMETER(wParam);
    UNREFERENCED_PARAMETER(lParam);
    ::DefWindowProcW(m_hWnd, WM_NCACTIVATE, TRUE, -1);
    handled = TRUE;
    return TRUE;
}

LRESULT PopupWindow::OnSetFocus(UINT, WPARAM, LPARAM, BOOL &) {
    m_hasFocus = true;
    return 0;
}

LRESULT PopupWindow::OnKillFocus(UINT, WPARAM, LPARAM, BOOL &) {
    DebugLog(L"OnKillFocus closing=%d rebuilding=%d hwnd=%p", m_closing ? 1 : 0, m_rebuilding ? 1 : 0,
             reinterpret_cast<void *>(m_hWnd));
    m_hasFocus = false;
    if (!m_closing && !m_rebuilding && !m_contextMenu.IsActive()) {
        ClosePopup(false);
    }
    return 0;
}

LRESULT PopupWindow::OnDestroy(UINT msg, WPARAM wParam, LPARAM lParam, BOOL &handled) {
    DebugLog(L"OnDestroy hwnd=%p", reinterpret_cast<void *>(m_hWnd));
    DestroyTooltip();
    ::KillTimer(m_hWnd, kAnimationTimerId);
    ::KillTimer(m_hWnd, kContextMenuTimerId);
    m_contextMenu.DestroyCleanup();
    CleanupEntries();
    m_animationRunning = false;
    return DefWindowProc(msg, wParam, lParam);
}
