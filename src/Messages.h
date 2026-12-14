#pragma once

#include <windows.h>

// Posted by the mouse hook with a heap-allocated PopupRequest in
// lParam. Ownership transfers to the main window.
constexpr UINT WM_POPUPDESKTOPFOLDERS_REQUEST = WM_APP + 100;
constexpr UINT WM_POPUPDESKTOPFOLDERS_CLOSE = WM_APP + 101;
constexpr UINT WM_TRAYICON = WM_APP + 1;
constexpr UINT WM_TRAYICON_RESTORE = WM_APP + 2;
