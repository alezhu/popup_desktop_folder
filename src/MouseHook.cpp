#include "pch.h"
#include "MouseHook.h"
#include "Messages.h"
#include "Log.h"

#include <windows.h>
#include <algorithm>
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

void PostPopupRequest(HWND window, POINT anchorScreen, int itemIndex)
{
	if (window == nullptr)
	{
		return;
	}
	auto* request = new PopupRequest{ anchorScreen, itemIndex };
	if (!PostMessageW(window, WM_POPUPDESKTOPFOLDERS_REQUEST, 0, reinterpret_cast<LPARAM>(request)))
	{
		delete request;
	}
}
} // namespace

MouseHook::~MouseHook()
{
	Uninstall();
}

bool MouseHook::Install(IDesktopClickSink* sink)
{
	if (m_hook != nullptr)
	{
		return true;
	}
	m_sink = sink;
	g_activeHook = this;
	m_hook = SetWindowsHookExW(WH_MOUSE_LL, &MouseHook::HookProc,
		GetModuleHandleW(nullptr), 0);
	if (m_hook == nullptr)
	{
		g_activeHook = nullptr;
		m_sink = nullptr;
		return false;
	}
	return true;
}

void MouseHook::Uninstall()
{
	if (m_hook != nullptr)
	{
		UnhookWindowsHookEx(m_hook);
		m_hook = nullptr;
	}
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

void MouseHook::ResetState()
{
	m_hasFirstClick = false;
	m_firstClickIndex = -1;
	m_hasCandidate = false;
	m_candidateIndex = -1;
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

void MouseHook::PostCandidateRequest(int itemIndex, POINT candidatePoint)
{
	// Recompute the anchor from the item rectangle on this thread;
	// it is one fast message to Explorer.
	POINT anchor = candidatePoint;
	RECT itemRect{};
	if (m_sink->GetDesktopView().GetItemRectScreen(itemIndex, itemRect))
	{
		anchor = POINT{ (itemRect.left + itemRect.right) / 2, (itemRect.top + itemRect.bottom) / 2 };
	}
	ArmBurstSuppression(itemIndex);
	PostPopupRequest(m_sink->GetMessageWindow(), anchor, itemIndex);
}

void MouseHook::ArmBurstSuppression(int itemIndex)
{
	RECT itemRect{};
	if (m_sink->GetDesktopView().GetItemRectScreen(itemIndex, itemRect))
	{
		InflateRect(&itemRect, 4, 4);
		m_burstRect = itemRect;
		m_burstActive = true;
		m_burstUntilTick = GetTickCount() + 900;
	}
}

bool MouseHook::TryAcceptTrigger(POINT point, int& itemIndex, POINT& anchorScreen)
{
	DesktopView& desktop = m_sink->GetDesktopView();
	const int index = desktop.HitTest(point);
	if (index < 0)
	{
		return false;
	}

	std::wstring displayName;
	if (!desktop.GetItemText(index, displayName))
	{
		return false;
	}

	const DesktopView::QuickResolveResult quick = desktop.QuickResolveByName(displayName);
	DebugLog(L"TryAccept point=(%d,%d) index=%d kind=%d path=%s", point.x, point.y, index,
		static_cast<int>(quick.kind), quick.path.c_str());
	if (quick.kind != DesktopView::QuickKind::Folder &&
		quick.kind != DesktopView::QuickKind::Shortcut)
	{
		return false;
	}

	RECT itemRect{};
	if (desktop.GetItemRectScreen(index, itemRect))
	{
		anchorScreen = POINT{ (itemRect.left + itemRect.right) / 2, (itemRect.top + itemRect.bottom) / 2 };
	}
	else
	{
		anchorScreen = point;
	}
	itemIndex = index;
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
					int itemIndex = -1;
					POINT anchor{};
					if (!TryAcceptTrigger(point, itemIndex, anchor))
					{
						ResetState();
						return passThrough();
					}
					ResetState();
					m_hasCandidate = true;
					m_candidatePoint = point;
					m_candidateIndex = itemIndex;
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
				const int candidateIndex = m_candidateIndex;
				const POINT candidatePoint = m_candidatePoint;
				ResetState();
				if (candidateIndex >= 0 && !bypassPressed)
				{
					PostCandidateRequest(candidateIndex, candidatePoint);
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
			int itemIndex = -1;
			POINT anchor{};
			if (!TryAcceptTrigger(point, itemIndex, anchor))
			{
				ResetState();
				return passThrough();
			}
			m_hasCandidate = true;
			m_candidatePoint = point;
			m_candidateIndex = itemIndex;
			m_candidateDragCancelled = false;
			m_swallowedDown = true;
			m_synthesizedDragDown = false;
			// The anchor (icon centre) is recomputed on the main
			// thread from the stored point if needed; the stored
			// point is only used for drag detection here.
			return 1;
		}

		// Double-click mode: the first click passes through and
		// selects the icon as usual. A matching second click is
		// swallowed and turns into a popup request.
		const DWORD now = GetTickCount();
		const DWORD doubleClickTime = GetDoubleClickTime();
		const int tolerance = DoubleClickTolerancePx();
		if (m_hasFirstClick && m_firstClickIndex >= 0 &&
			now - m_firstClickTick <= doubleClickTime &&
			PointsClose(point, m_firstClickPoint, tolerance))
		{
			int itemIndex = -1;
			POINT anchor{};
			// Hit-test again: the index at this point is authoritative.
			const int currentIndex = desktop.HitTest(point);
			const bool accepted = currentIndex == m_firstClickIndex &&
				TryAcceptTrigger(point, itemIndex, anchor);
			DebugLog(L"LBUTTONDOWN second current=%d first=%d accepted=%d", currentIndex, m_firstClickIndex, accepted ? 1 : 0);
			if (accepted)
			{
				ResetState();
				m_hasFirstClick = false;
				m_swallowedDown = true;
				ArmBurstSuppression(itemIndex);
				PostPopupRequest(messageWindow, anchor, itemIndex);
				return 1;
			}
		}

		const int index = desktop.HitTest(point);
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
			const int candidateIndex = m_candidateIndex;
			const POINT candidatePoint = m_candidatePoint;
			ResetState();

			if (wasCandidate && candidateIndex >= 0 && !IsBypassPressed())
			{
				PostCandidateRequest(candidateIndex, candidatePoint);
			}
			return 1;
		}
		return passThrough();
	}

	default:
		return passThrough();
	}
}
