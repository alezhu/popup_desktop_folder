#pragma once

#include <windows.h>

#include <atomic>
#include <memory>
#include <string>
#include <thread>

#include "AppSettings.h"
#include "DesktopView.h"

// Fully resolved trigger, produced on the hook thread: the folder to
// show (or the file to open when isShortcutToFile is set) is already
// known, so the main thread only has to build the popup window.
// itemRect/hasItemRect carry the desktop icon rectangle used to arm
// burst suppression without asking Explorer again.
struct PopupRequest
{
	POINT anchorScreen = {};
	int itemIndex = -1;
	RECT itemRect = {};
	bool hasItemRect = false;
	std::wstring folderPath;
	// Path of the desktop item itself (the .lnk for a shortcut);
	// used for Properties, where Explorer shows the item's own
	// property page rather than its target's.
	std::wstring itemPath;
	bool isShortcutToFile = false;
	// Alt+click: show the item's Properties instead of the popup.
	// Which click count triggers it follows Explorer's own
	// click-to-open setting (see ExplorerUsesSingleClickToOpen),
	// not this app's ClickMode.
	bool showProperties = false;
	// Single-click mode with "open in Explorer on double-click":
	// the second click of a double-click opens instead of popping up.
	bool openInExplorer = false;
	int explorerIconSizePx = 48;
	ULONGLONG postTickMs = 0;
};

class IDesktopClickSink
{
public:
	virtual ~IDesktopClickSink() = default;
	virtual HWND GetMessageWindow() const = 0;
	virtual const Settings& GetSettings() const = 0;
	virtual DesktopView& GetDesktopView() const = 0;
	virtual bool IsPopupVisible() const = 0;
	virtual bool IsPointInsidePopup(POINT point) const = 0;
};

// Low-level mouse hook that notices clicks on desktop folder icons.
//
// The hook runs on a dedicated thread with its own message loop:
// WH_MOUSE_LL callbacks are delivered on the installing thread, so
// installing the hook on the UI thread would stall global mouse
// input whenever the UI thread is busy building a popup (the
// callback cannot run until the build returns to the message loop).
// On its own thread the hook only does the cheap click state
// machine plus the (bounded, SendMessageTimeout-capped) Explorer
// queries needed to resolve the trigger, then posts a fully
// resolved PopupRequest to the main window, which builds the popup.
class MouseHook
{
public:
	MouseHook() = default;
	~MouseHook();

	MouseHook(const MouseHook&) = delete;
	MouseHook& operator=(const MouseHook&) = delete;

	bool Install(IDesktopClickSink* sink);
	void Uninstall();

private:
	static LRESULT CALLBACK HookProc(int nCode, WPARAM wParam, LPARAM lParam);
	LRESULT HandleMessage(int nCode, WPARAM wParam, LPARAM lParam);
	// Full trigger resolution, hook thread only: hit-tests the
	// point, reads the item name, resolves it to a folder (or a
	// shortcut-to-file to open) and fills the request — anchor,
	// icon rectangle, Explorer icon size — in one pass, so no
	// Explorer query is repeated on the main thread afterwards.
	// A resolved shortcut-to-file is reported via
	// request.isShortcutToFile (not a rejection): double-click
	// mode accepts it and opens the target, while single-click
	// mode must reject it so non-folder icons keep Explorer's
	// native double-click.
	bool TryAcceptTrigger(POINT point, PopupRequest& request);
	bool IsBypassPressed() const;
	bool IsAltPressed() const;
	// True when Explorer is set to open items on a single click
	// (SHELLSTATE fDoubleClickInWebView == 0). The Alt+click
	// Properties gesture follows this Windows setting — single
	// click when set, double click otherwise — regardless of the
	// app's own ClickMode.
	bool ExplorerUsesSingleClickToOpen() const;
	// Cancels a delayed single-click popup post (see
	// PostCandidateRequest) that has not fired yet.
	void CancelPendingSinglePost();
	// Single-click mode + openInExplorerOnDoubleClick: detects the
	// second click of a double-click on the folder whose popup the
	// previous single click just opened, and turns it into an
	// open-in-Explorer request. Consumes the remembered trigger.
	bool TryTakeSingleDoubleClickOpen(POINT point, PopupRequest& request);
	// Same detection by remembered click point only (no desktop
	// hit-test): used when the second click lands *inside* the
	// already-shown popup (the popup is anchored on the icon, so
	// it covers the desktop hit point and HitTest cannot resolve
	// it). The stored request of the triggering click is reused.
	bool TryTakeSingleDoubleClickOpenByPoint(POINT point, PopupRequest& request);
	void ResetState();
	// Message loop of the dedicated hook thread: installs the hook,
	// signals Install(), then pumps until WM_QUIT (posted by
	// Uninstall()) so the hook keeps being delivered promptly even
	// while the UI thread is busy building a popup.
	void HookThreadMain(HANDLE installedEvent);
	// Records a passed-through button-down as the first click of a
	// potential double-click pair (used for the dismiss click on a
	// desktop icon while the popup is visible, and for ordinary
	// first clicks). itemIndex is the already computed hit-test
	// result (-1 when the point is not on a desktop item).
	void RecordFirstClick(POINT point, int itemIndex);
	void PostCandidateRequest(const PopupRequest& request, POINT clickPoint);

	IDesktopClickSink* m_sink = nullptr;

	HHOOK m_hook = nullptr;
	std::thread m_hookThread;
	DWORD m_hookThreadId = 0;
	std::atomic<bool> m_hookInstalled{ false };

	bool m_hasFirstClick = false;
	DWORD m_firstClickTick = 0;
	POINT m_firstClickPoint = {};
	int m_firstClickIndex = -1;

	bool m_hasCandidate = false;
	POINT m_candidatePoint = {};
	// Trigger resolved at candidate button-down (single-click
	// mode), posted unchanged on button-up.
	PopupRequest m_candidateRequest;
	bool m_candidateDragCancelled = false;

	bool m_swallowedDown = false;
	bool m_synthesizedDragDown = false;

	// The most recent single-click trigger (posted popup), remembered
	// so the second click of a double-click can be detected for
	// open-in-Explorer. Deliberately not cleared by ResetState();
	// the double-click-time check makes a stale entry harmless.
	bool m_hasLastSingleTrigger = false;
	DWORD m_lastSingleTriggerTick = 0;
	POINT m_lastSingleTriggerPoint = {};
	int m_lastSingleTriggerIndex = -1;
	PopupRequest m_lastSingleRequest;

	// Delayed single-click post state: with "open in Explorer on
	// double-click" on, the candidate popup is posted after a
	// short delay so a following second click can cancel it
	// instead of flashing the popup before Explorer opens. The
	// shared flag lets the sleeper thread notice cancellation
	// without touching MouseHook after it is gone.
	struct PendingSinglePost
	{
		std::atomic<bool> cancelled{ false };
	};
	std::shared_ptr<PendingSinglePost> m_pendingSinglePost;

	// Burst suppression: after a trigger, further clicks on the
	// same desktop icon within a short window are swallowed whole
	// (down + up) instead of reaching Explorer, so a burst of
	// clicks cannot spill over into an Explorer double-click open
	// once the popup has closed. Not cleared by ResetState().
	RECT m_burstRect{};
	DWORD m_burstUntilTick = 0;
	bool m_burstActive = false;
	void ArmBurstSuppression(const PopupRequest& request);
};
