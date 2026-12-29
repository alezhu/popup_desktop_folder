#include "pch.h"
#include "MouseHook.h"
#include "Messages.h"
#include "Log.h"

#include <windows.h>
#include <shlobj.h>
#include <algorithm>
#include <chrono>
#include <cmath>

namespace
{
MouseHook* g_activeHook = nullptr;

bool PointsClose(POINT a, POINT b, int tolerancePx)
{
	return std::abs(a.x - b.x) <= tolerancePx && std::abs(a.y - b.y) <= tolerancePx;
}

int DoubleClickTolerancePx()
{
	const int configured = GetSystemMetrics(SM_CXDOUBLECLK) / 2;
	return std::max(4, configured);
}

int DragThresholdPx()
{
	const int configured = GetSystemMetrics(SM_CXDRAG);
	return std::max(4, configured);
}

void PostPopupRequest(HWND window, PopupRequest request)
{
	if (window == nullptr)
	{
		return;
	}
	request.postTickMs = GetTickCount64();
	auto* heapRequest = new PopupRequest(std::move(request));
	if (!PostMessageW(window, WM_POPUPDESKTOPFOLDERS_REQUEST, 0, reinterpret_cast<LPARAM>(heapRequest)))
	{
		delete heapRequest;
	}
}
} // namespace

MouseHook::~MouseHook()
{
	Uninstall();
}

bool MouseHook::Install(IDesktopClickSink* sink)
{
	if (m_hookThread.joinable())
	{
		return true;
	}
	m_sink = sink;
	m_hookInstalled.store(false);
	HANDLE installedEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
	if (installedEvent == nullptr)
	{
		m_sink = nullptr;
		return false;
	}
	try
	{
		m_hookThread = std::thread([this, installedEvent] { HookThreadMain(installedEvent); });
	}
	catch (...)
	{
		CloseHandle(installedEvent);
		m_sink = nullptr;
		return false;
	}
	// The hook thread signals once the install attempt is done
	// (success or failure), so Install() only returns with the
	// hook already live — callbacks can arrive from this point on.
	WaitForSingleObject(installedEvent, INFINITE);
	CloseHandle(installedEvent);
	if (!m_hookInstalled.load())
	{
		m_hookThread.join();
		m_hookThreadId = 0;
		m_sink = nullptr;
		return false;
	}
	return true;
}

void MouseHook::HookThreadMain(HANDLE installedEvent)
{
	m_hookThreadId = GetCurrentThreadId();
	// Create the thread message queue up front: PostThreadMessage
	// (WM_QUIT from Uninstall) needs it to exist, and Install()
	// only returns after the event below is signaled.
	MSG queued{};
	PeekMessageW(&queued, nullptr, WM_USER, WM_USER, PM_NOREMOVE);

	// STA for the shell calls the trigger resolution makes here
	// (IShellLink in ResolveShortcutTarget, SHGetKnownFolderPath):
	// on the old UI-thread install the main thread's apartment
	// provided this implicitly.
	const HRESULT comResult = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
	const bool comInitialized = SUCCEEDED(comResult);

	g_activeHook = this;
	m_hook = SetWindowsHookExW(WH_MOUSE_LL, &MouseHook::HookProc,
		GetModuleHandleW(nullptr), 0);
	m_hookInstalled.store(m_hook != nullptr);
	SetEvent(installedEvent);

	if (m_hook != nullptr)
	{
		MSG message{};
		while (GetMessageW(&message, nullptr, 0, 0) > 0)
		{
			TranslateMessage(&message);
			DispatchMessageW(&message);
		}
		UnhookWindowsHookEx(m_hook);
		m_hook = nullptr;
	}
	if (g_activeHook == this)
	{
		g_activeHook = nullptr;
	}
	if (comInitialized)
	{
		CoUninitialize();
	}
}

void MouseHook::Uninstall()
{
	if (m_hookThread.joinable())
	{
		if (m_hookThreadId != 0)
		{
			PostThreadMessageW(m_hookThreadId, WM_QUIT, 0, 0);
		}
		m_hookThread.join();
		m_hookThreadId = 0;
	}
	// The hook thread is gone, so nothing else touches the pending
	// flag from the hook side; cancelling here stops a delayed
	// single-click post that is still sleeping.
	CancelPendingSinglePost();
	m_hookInstalled.store(false);
	if (g_activeHook == this)
	{
		g_activeHook = nullptr;
	}
	m_sink = nullptr;
	ResetState();
	m_burstActive = false;
}

LRESULT CALLBACK MouseHook::HookProc(int nCode, WPARAM wParam, LPARAM lParam)
{
	if (g_activeHook != nullptr)
	{
		return g_activeHook->HandleMessage(nCode, wParam, lParam);
	}
	return CallNextHookEx(nullptr, nCode, wParam, lParam);
}

bool MouseHook::IsBypassPressed() const
{
	if (m_sink == nullptr)
	{
		return false;
	}
	const UINT virtualKey = BypassVirtualKey(m_sink->GetSettings().bypassKey);
	return virtualKey != 0 && (GetAsyncKeyState(static_cast<int>(virtualKey)) & 0x8000) != 0;
}

bool MouseHook::IsAltPressed() const
{
	return (GetAsyncKeyState(VK_MENU) & 0x8000) != 0;
}

bool MouseHook::ExplorerUsesSingleClickToOpen() const
{
	SHELLSTATE state{};
	SHGetSetSettings(&state, SSF_DOUBLECLICKINWEBVIEW, FALSE);
	return state.fDoubleClickInWebView == 0;
}

void MouseHook::CancelPendingSinglePost()
{
	if (m_pendingSinglePost != nullptr)
	{
		m_pendingSinglePost->cancelled.store(true);
		m_pendingSinglePost.reset();
	}
}

void MouseHook::ResetState()
{
	m_hasFirstClick = false;
	m_firstClickIndex = -1;
	m_hasCandidate = false;
	m_candidateRequest = PopupRequest{};
	m_candidateDragCancelled = false;
	m_swallowedDown = false;
	m_synthesizedDragDown = false;
	// Deliberately does not clear the burst suppression state:
	// it must survive the ResetState on the swallowed UP.
}

void MouseHook::RecordFirstClick(POINT point, int itemIndex)
{
	ResetState();
	m_hasFirstClick = itemIndex >= 0;
	m_firstClickTick = GetTickCount();
	m_firstClickPoint = point;
	m_firstClickIndex = itemIndex;
}

void MouseHook::PostCandidateRequest(const PopupRequest& request, POINT clickPoint)
{
	// The request was fully resolved at candidate button-down; the
	// button-up only posts it (after the close posted earlier, so
	// queue order closes the old popup first).
	const bool singleMode = m_sink != nullptr &&
		m_sink->GetSettings().clickMode == ClickMode::Single;
	if (singleMode && !request.showProperties)
	{
		m_hasLastSingleTrigger = true;
		m_lastSingleTriggerTick = GetTickCount();
		m_lastSingleTriggerPoint = clickPoint;
		m_lastSingleTriggerIndex = request.itemIndex;
		m_lastSingleRequest = request;
	}
	ArmBurstSuppression(request);

	// With "open in Explorer on double-click" the second click of
	// a double-click must win over the popup the first click just
	// triggered. Posting immediately showed the popup for a moment
	// until the second click opened Explorer over it, so delay the
	// post briefly: the next button-down cancels it (see
	// HandleMessage) and TryTakeSingleDoubleClickOpen then posts
	// the Explorer open instead. Trade-off: the popup appears
	// later by the configured singlePopupDelayMs in this mode
	// only; a slower second click that
	// arrives after the popup already showed is still caught by
	// the by-point detection in the popup-visible branch.
	if (singleMode && m_sink->GetSettings().openInExplorerOnDoubleClick &&
		!request.showProperties && !request.openInExplorer &&
		m_sink->GetSettings().singlePopupDelayMs > 0)
	{
		try
		{
			auto pending = std::make_shared<PendingSinglePost>();
			m_pendingSinglePost = pending;
			const HWND messageWindow = m_sink->GetMessageWindow();
			const int delayMs = m_sink->GetSettings().singlePopupDelayMs;
			PopupRequest copy = request;
			std::thread([pending, messageWindow, delayMs, copy = std::move(copy)]() mutable
			{
				std::this_thread::sleep_for(std::chrono::milliseconds(delayMs));
				if (!pending->cancelled.load())
				{
					PostPopupRequest(messageWindow, std::move(copy));
				}
			}).detach();
			return;
		}
		catch (...)
		{
			m_pendingSinglePost.reset();
			// Fall through to the immediate post below.
		}
	}
	PostPopupRequest(m_sink->GetMessageWindow(), request);
}

bool MouseHook::TryTakeSingleDoubleClickOpen(POINT point, PopupRequest& request)
{
	if (!m_hasLastSingleTrigger)
	{
		return false;
	}
	const DWORD now = GetTickCount();
	if (now - m_lastSingleTriggerTick > GetDoubleClickTime() ||
		!PointsClose(point, m_lastSingleTriggerPoint, DoubleClickTolerancePx()))
	{
		return false;
	}
	// Folders only, like the single-click candidate itself:
	// shortcuts to files/programs are rejected inside
	// TryAcceptTrigger and keep Explorer's native behaviour.
	if (!TryAcceptTrigger(point, request) ||
		request.itemIndex != m_lastSingleTriggerIndex)
	{
		return false;
	}
	request.openInExplorer = true;
	m_hasLastSingleTrigger = false;
	m_lastSingleTriggerIndex = -1;
	return true;
}

bool MouseHook::TryTakeSingleDoubleClickOpenByPoint(POINT point, PopupRequest& request)
{
	if (!m_hasLastSingleTrigger)
	{
		return false;
	}
	const DWORD now = GetTickCount();
	if (now - m_lastSingleTriggerTick > GetDoubleClickTime() ||
		!PointsClose(point, m_lastSingleTriggerPoint, DoubleClickTolerancePx()))
	{
		return false;
	}
	request = m_lastSingleRequest;
	request.openInExplorer = true;
	request.showProperties = false;
	m_hasLastSingleTrigger = false;
	m_lastSingleTriggerIndex = -1;
	return true;
}

void MouseHook::ArmBurstSuppression(const PopupRequest& request)
{
	if (request.hasItemRect)
	{
		RECT itemRect = request.itemRect;
		InflateRect(&itemRect, 4, 4);
		m_burstRect = itemRect;
		m_burstActive = true;
		m_burstUntilTick = GetTickCount() + 900;
	}
}

bool MouseHook::TryAcceptTrigger(POINT point, PopupRequest& request)
{
	request = PopupRequest{};
	DesktopView& desktop = m_sink->GetDesktopView();
	const int index = desktop.HitTest(point);
	// Recorded even on the rejection paths below: the double-click
	// branch reuses it as the first-click index instead of asking
	// Explorer a second time.
	request.itemIndex = index;
	if (index < 0)
	{
		return false;
	}

	std::wstring displayName;
	if (!desktop.GetItemText(index, displayName))
	{
		return false;
	}

	// Use the exact desktop item at the hit-test index first: display
	// names are ambiguous when two items share one shown name (for
	// example "SAP.lnk" and the folder "SAP" both display as "SAP"),
	// and the name lookup would pick one of them regardless of which
	// icon was actually clicked. Fall back to the name lookup only if
	// the shell view cannot be queried.
	DesktopView::QuickResolveResult quick = desktop.ResolveItemByIndex(index);
	if (quick.kind == DesktopView::QuickKind::NotFound)
	{
		quick = desktop.QuickResolveByName(displayName);
	}
	DebugLog(L"TryAccept point=(%d,%d) index=%d kind=%d path=%s", point.x, point.y, index,
		static_cast<int>(quick.kind), quick.path.c_str());
	request.itemPath = quick.path;
	if (quick.kind == DesktopView::QuickKind::Folder)
	{
		request.folderPath = quick.path;
	}
	else if (quick.kind == DesktopView::QuickKind::Shortcut)
	{
		// Resolve the shortcut target right here (STA hook thread):
		// the main thread used to redo the name lookup, the folder
		// scan and this COM resolution after the post. Only
		// shortcuts to folders are ours; a shortcut to a file or
		// program (or one that cannot be resolved) is left to
		// Explorer untouched so its arguments and launch settings
		// are preserved.
		std::wstring target;
		bool targetIsDirectory = false;
		if (!DesktopView::ResolveShortcutTarget(quick.path, target, targetIsDirectory) ||
			!targetIsDirectory)
		{
			return false;
		}
		request.folderPath = target;
	}
	else
	{
		return false;
	}

	RECT itemRect{};
	if (desktop.GetItemRectScreen(index, itemRect))
	{
		request.itemRect = itemRect;
		request.hasItemRect = true;
		request.anchorScreen = POINT{ (itemRect.left + itemRect.right) / 2, (itemRect.top + itemRect.bottom) / 2 };
	}
	else
	{
		request.anchorScreen = point;
	}
	request.explorerIconSizePx = desktop.GetExplorerIconSizePx();
	return true;
}

LRESULT MouseHook::HandleMessage(int nCode, WPARAM wParam, LPARAM lParam)
{
	const auto passThrough = [this, nCode, wParam, lParam]()
	{
		return CallNextHookEx(m_hook, nCode, wParam, lParam);
	};

	if (nCode != HC_ACTION || m_sink == nullptr)
	{
		return passThrough();
	}

	const auto* mouse = reinterpret_cast<const MSLLHOOKSTRUCT*>(lParam);
	if ((mouse->flags & LLKHF_INJECTED) != 0)
	{
		// Our own synthesized button-down (started when a drag was
		// rescued in single-click mode) must reach Explorer as-is.
		// Other injected clicks (automation tools, remote control)
		// are treated like physical clicks.
		if (wParam == WM_LBUTTONDOWN && m_synthesizedDragDown)
		{
			m_synthesizedDragDown = false;
			return passThrough();
		}
	}

	// Any physical button-down supersedes a delayed single-click
	// popup post that has not fired yet (the second click of a
	// double-click, a click on another folder, an empty-desktop
	// click): cancel it here, before the branches below decide
	// what this click means. The remembered last-trigger fields
	// used by TryTakeSingleDoubleClickOpen are not affected.
	if (wParam == WM_LBUTTONDOWN)
	{
		CancelPendingSinglePost();
	}

	// Clicks on our own popup belong to the popup window. A click
	// outside it dismisses the popup and continues to its target,
	// but the dismiss click must also seed the trigger tracking
	// below. Passing it through while forgetting it (the old
	// behavior) let Explorer pair the dismiss click with the next
	// click of a fresh double-click on a desktop folder — the same
	// folder the popup came from or any other one — and open that
	// folder itself. Recording the dismiss click as the first click
	// of the pair (double-click mode) or as a single-click candidate
	// makes the following click trigger the popup instead, so
	// Explorer never sees a double-click pair.
	if (m_sink->IsPopupVisible())
	{
		if (wParam == WM_LBUTTONDOWN || wParam == WM_LBUTTONUP)
		{
			const POINT point = mouse->pt;
			if (m_sink->IsPointInsidePopup(point))
			{
				// Single-click mode + "open in Explorer on
				// double-click": a slow second click can land after
				// the popup already appeared (the popup is anchored
				// on the icon, so the point is inside it and the
				// desktop hit-test cannot resolve it). Detect it by
				// the remembered trigger point instead: close the
				// popup and open the folder in Explorer.
				if (wParam == WM_LBUTTONDOWN &&
					m_sink->GetSettings().clickMode == ClickMode::Single &&
					m_sink->GetSettings().openInExplorerOnDoubleClick &&
					!IsAltPressed())
				{
					PopupRequest request;
					if (TryTakeSingleDoubleClickOpenByPoint(point, request))
					{
						PostMessageW(m_sink->GetMessageWindow(),
							WM_POPUPDESKTOPFOLDERS_CLOSE, 0, 0);
						ResetState();
						m_swallowedDown = true;
						PostPopupRequest(m_sink->GetMessageWindow(), std::move(request));
						return 1;
					}
				}
				// Both events pass through untouched, so neither was
				// swallowed by this hook. Drop any stale
				// swallowed-down state left over from the trigger
				// click (its UP reached the popup through this very
				// branch, bypassing the LBUTTONUP case below that
				// clears the flag). If the stale flag survived, it
				// would swallow the UP of the outside dismiss click
				// — whose DOWN did reach Explorer — leaving Explorer
				// believing the button is still pressed and
				// rubber-band selecting on mouse motion.
				ResetState();
				return passThrough();
			}

			if (FindWindowW(L"#32768", nullptr) != nullptr)
			{
				// A context menu is currently tracked (the popup
				// entry menus are tracked with the popup as owner,
				// and a menu usually extends beyond the popup
				// rect). The click belongs to the menu: pass it
				// through untouched instead of treating it as an
				// outside dismiss click below, which closed the
				// popup from under the menu before the item
				// could be picked.
				ResetState();
				return passThrough();
			}

			if (wParam == WM_LBUTTONDOWN)
			{
				PostMessageW(m_sink->GetMessageWindow(), WM_POPUPDESKTOPFOLDERS_CLOSE, 0, 0);
				if (IsBypassPressed())
				{
					ResetState();
					return passThrough();
				}

				// Alt+click on a desktop folder while its popup is up:
				// show the item's Properties, but only when Explorer
				// itself would do so on a single click (Windows
				// single-click-to-open). With Windows double-click,
				// this click is just the first of the pair: pass it
				// through (the popup close above still dismisses)
				// and let the second Alt click reach Explorer,
				// whose Alt+double-click opens Properties.
				if (IsAltPressed() && !ExplorerUsesSingleClickToOpen())
				{
					ResetState();
					return passThrough();
				}
				if (IsAltPressed())
				{
					PopupRequest request;
					if (!TryAcceptTrigger(point, request))
					{
						ResetState();
						return passThrough();
					}
					request.showProperties = true;
					ResetState();
					m_swallowedDown = true;
					PostPopupRequest(m_sink->GetMessageWindow(), std::move(request));
					return 1;
				}

				// Single-click mode + "open in Explorer on
				// double-click": the second click of a double-click
				// (the popup's close was already posted above) opens
				// the folder in Explorer instead of showing the
				// popup again. Checked before burst suppression,
				// which would otherwise swallow this click.
				if (m_sink->GetSettings().clickMode == ClickMode::Single &&
					m_sink->GetSettings().openInExplorerOnDoubleClick)
				{
					PopupRequest request;
					if (TryTakeSingleDoubleClickOpen(point, request))
					{
						ResetState();
						m_swallowedDown = true;
						PostPopupRequest(m_sink->GetMessageWindow(), std::move(request));
						return 1;
					}
				}

				const DWORD nowTick = GetTickCount();
				if (m_burstActive && static_cast<LONG>(nowTick - m_burstUntilTick) > 0)
				{
					m_burstActive = false;
				}
				if (m_burstActive && PtInRect(&m_burstRect, point))
				{
					// Spillover click of the burst that opened the
					// popup, landing back on its desktop icon:
					// swallow it whole (the UP matches via
					// m_swallowedDown below) so Explorer cannot
					// pair it with the trigger's first click.
					m_burstUntilTick = nowTick + 900;
					ResetState();
					m_swallowedDown = true;
					return 1;
				}

				if (m_sink->GetSettings().clickMode == ClickMode::Single)
				{
					// Single-click applies to folders only: a
					// shortcut to a file is rejected here exactly
					// like a plain file, so the dismiss click (and
					// a following double-click) reaches Explorer
					// untouched instead of launching the target
					// on this single click.
					PopupRequest request;
					if (!TryAcceptTrigger(point, request))
					{
						ResetState();
						return passThrough();
					}
					ResetState();
					m_hasCandidate = true;
					m_candidatePoint = point;
					m_candidateRequest = std::move(request);
					m_candidateDragCancelled = false;
					m_swallowedDown = true;
					m_synthesizedDragDown = false;
					return 1;
				}

				RecordFirstClick(point, m_sink->GetDesktopView().HitTest(point));
				return passThrough();
			}

			// WM_LBUTTONUP outside the popup.
			if (m_swallowedDown && m_hasCandidate)
			{
				// Completes the single-click candidate started by
				// the outside button-down above (the popup close
				// was already posted before this request, so the
				// queue order closes the old popup first).
				const bool bypassPressed = IsBypassPressed();
				const bool altPressed = IsAltPressed();
				const bool altProperties = altPressed && ExplorerUsesSingleClickToOpen();
				PopupRequest candidate = m_candidateRequest;
				if (altProperties)
				{
					candidate.showProperties = true;
				}
				ResetState();
				// Alt held but Windows is double-click: this single
				// click is not a Properties gesture (those need the
				// second click), so drop the candidate silently.
				if (!bypassPressed && (!altPressed || altProperties))
				{
					PostCandidateRequest(candidate, point);
				}
				return 1;
			}
			if (m_swallowedDown)
			{
				// Stale trigger UP (its DOWN was swallowed to open
				// the popup) or the UP of a burst-swallowed DOWN
				// above: swallow it and drop the stale state. (If
				// the point were inside the popup, the branch
				// above passes it to the popup instead, where
				// m_ignoreNextButtonUp guards it.)
				ResetState();
				return 1;
			}
			// The DOWN passed through and was recorded as a first
			// click; keep that state intact for the next click.
			// (If the popup has already been destroyed by the time
			// the UP arrives, it never reaches this branch and the
			// ordinary LBUTTONUP case likewise leaves it alone.)
			return passThrough();
		}
		return passThrough();
	}

	const HWND messageWindow = m_sink->GetMessageWindow();
	const Settings& settings = m_sink->GetSettings();
	const POINT point = mouse->pt;

	// Single-click mode + "open in Explorer on double-click", popup
	// not visible (already closed or failed to appear): the second
	// click of a double-click on the just-popped folder opens it in
	// Explorer. Checked before burst suppression, which would
	// otherwise swallow this click.
	if (wParam == WM_LBUTTONDOWN && settings.clickMode == ClickMode::Single &&
		settings.openInExplorerOnDoubleClick && !IsBypassPressed() && !IsAltPressed())
	{
		PopupRequest request;
		if (TryTakeSingleDoubleClickOpen(point, request))
		{
			ResetState();
			m_swallowedDown = true;
			PostPopupRequest(messageWindow, std::move(request));
			return 1;
		}
	}

	if (m_burstActive)
	{
		const DWORD nowTick = GetTickCount();
		if (static_cast<LONG>(nowTick - m_burstUntilTick) > 0)
		{
			m_burstActive = false;
		}
		else if (wParam == WM_MOUSEMOVE)
		{
			if (!PtInRect(&m_burstRect, point))
			{
				m_burstActive = false;
			}
		}
		else if (wParam == WM_LBUTTONDOWN && PtInRect(&m_burstRect, point) && !IsBypassPressed())
		{
			// Continuation of the click burst that opened (and
			// possibly already closed) the popup: swallow the
			// whole click so Explorer never assembles a
			// double-click pair out of the spillover clicks.
			// The matching UP is swallowed via m_swallowedDown.
			m_burstUntilTick = nowTick + 900;
			ResetState();
			m_swallowedDown = true;
			return 1;
		}
	}

	switch (wParam)
	{
	case WM_LBUTTONDOWN:
	{
		DesktopView& desktop = m_sink->GetDesktopView();
		if (IsBypassPressed())
		{
			ResetState();
			m_synthesizedDragDown = false;
			return passThrough();
		}

		if (settings.clickMode == ClickMode::Single)
		{
			// Single-click applies to folders only (real folders
			// and shortcuts to folders). A shortcut to a file or
			// program must keep Explorer's native double-click:
			// accepting it here would swallow the button-down and
			// open the target on button-up, launching every such
			// icon from a single click. Reject it like a plain
			// file (TryAcceptTrigger already does) and let the
			// click pass through for selection/drag/double-click.
			// Alt held with Windows set to double-click-to-open is
			// likewise not our trigger: pass both clicks through
			// so Explorer's own Alt+double-click shows Properties.
			if (IsAltPressed() && !ExplorerUsesSingleClickToOpen())
			{
				ResetState();
				return passThrough();
			}
			PopupRequest request;
			if (!TryAcceptTrigger(point, request))
			{
				ResetState();
				return passThrough();
			}
			ResetState();
			m_hasCandidate = true;
			// The stored point is only used for drag detection;
			// the resolved request is posted unchanged on up.
			m_candidatePoint = point;
			m_candidateRequest = std::move(request);
			m_candidateDragCancelled = false;
			m_swallowedDown = true;
			m_synthesizedDragDown = false;
			return 1;
		}

		// Double-click mode: the first click passes through and
		// selects the icon as usual. A matching second click is
		// swallowed and turns into a popup request.
		// Exception: with Alt held and Windows set to
		// single-click-to-open, Explorer shows Properties on this
		// very first click — intercept it as a candidate (posted
		// as Properties on button-up, drag still works) instead
		// of passing it through to be recorded as a first click.
		if (IsAltPressed() && ExplorerUsesSingleClickToOpen())
		{
			PopupRequest request;
			if (!TryAcceptTrigger(point, request))
			{
				ResetState();
				return passThrough();
			}
			ResetState();
			m_hasCandidate = true;
			m_candidatePoint = point;
			m_candidateRequest = std::move(request);
			m_candidateDragCancelled = false;
			m_swallowedDown = true;
			m_synthesizedDragDown = false;
			return 1;
		}
		const DWORD now = GetTickCount();
		const DWORD doubleClickTime = GetDoubleClickTime();
		const int tolerance = DoubleClickTolerancePx();
		PopupRequest request;
		bool triedTrigger = false;
		if (m_hasFirstClick && m_firstClickIndex >= 0 &&
			now - m_firstClickTick <= doubleClickTime &&
			PointsClose(point, m_firstClickPoint, tolerance))
		{
			// One hit-test inside TryAcceptTrigger is authoritative
			// for both the pair match and the resolution (the old
			// code hit-tested here and again inside the accept).
			triedTrigger = true;
			const bool accepted = TryAcceptTrigger(point, request) &&
				request.itemIndex == m_firstClickIndex;
			DebugLog(L"LBUTTONDOWN second current=%d first=%d accepted=%d tick=%llu", request.itemIndex, m_firstClickIndex, accepted ? 1 : 0,
				static_cast<unsigned long long>(GetTickCount64()));
			if (accepted)
			{
				// Alt+double-click: show the item's Properties
				// instead of the popup, like Explorer — but only
				// when Windows itself is set to double-click (with
				// Windows single-click, Alt+click already showed
				// Properties on the first click above, so reaching
				// here with Alt held means the first click was a
				// plain one and this second click is a fresh
				// single-click gesture, not a Properties one).
				// (Alt is no longer a bypass key, so this used to
				// be lost.)
				request.showProperties =
					IsAltPressed() && !ExplorerUsesSingleClickToOpen();
				ResetState();
				m_hasFirstClick = false;
				m_swallowedDown = true;
				ArmBurstSuppression(request);
				PostPopupRequest(messageWindow, std::move(request));
				return 1;
			}
		}

		// Reuse the trigger attempt's hit-test result when there was
		// one instead of asking Explorer again.
		const int index = triedTrigger ? request.itemIndex : desktop.HitTest(point);
		DebugLog(L"LBUTTONDOWN first hit index=%d point=(%d,%d) tick=%u", index, point.x, point.y, now);
		RecordFirstClick(point, index);
		return passThrough();
	}

	case WM_MOUSEMOVE:
	{
		if (m_hasCandidate && !m_candidateDragCancelled && m_swallowedDown)
		{
			const int threshold = DragThresholdPx();
			if (!PointsClose(point, m_candidatePoint, threshold))
			{
				// The user is dragging. Explorer never saw the
				// original button-down, so synthesize one now and
				// let the following move/up start a real drag.
				m_candidateDragCancelled = true;
				m_swallowedDown = false;
				m_synthesizedDragDown = true;

				INPUT input{};
				input.type = INPUT_MOUSE;
				input.mi.dx = static_cast<LONG>(point.x);
				input.mi.dy = static_cast<LONG>(point.y);
				input.mi.dwFlags = MOUSEEVENTF_ABSOLUTE | MOUSEEVENTF_LEFTDOWN;
				SendInput(1, &input, sizeof(input));
				return passThrough();
			}
			// Still a click in progress: keep swallowing moves so
			// Explorer does not start its own drag tracking.
			return 1;
		}
		return passThrough();
	}

	case WM_LBUTTONUP:
	{
		if (m_synthesizedDragDown)
		{
			m_synthesizedDragDown = false;
			ResetState();
			return passThrough();
		}

		if (m_swallowedDown)
		{
			const bool wasCandidate = m_hasCandidate;
			const bool altPressed = IsAltPressed();
			const bool altProperties = altPressed && ExplorerUsesSingleClickToOpen();
			PopupRequest candidate = m_candidateRequest;
			if (altProperties)
			{
				candidate.showProperties = true;
			}
			ResetState();

			// Alt held but Windows is double-click: not a
			// Properties gesture on a single click — drop the
			// candidate instead of popping up.
			if (wasCandidate && !IsBypassPressed() &&
				(!altPressed || altProperties))
			{
				PostCandidateRequest(candidate, point);
			}
			return 1;
		}
		return passThrough();
	}

	default:
		return passThrough();
	}
}
