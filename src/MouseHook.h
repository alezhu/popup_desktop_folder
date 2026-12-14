#pragma once

#include <windows.h>

#include "AppSettings.h"
#include "DesktopView.h"

struct PopupRequest
{
	POINT anchorScreen = {};
	int itemIndex = -1;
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
// It never resolves the full folder path or enumerates anything
// heavy: on an accepted trigger it only posts a PopupRequest to the
// main window, which does the shell work on its own thread.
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
	bool TryAcceptTrigger(POINT point, int& itemIndex, POINT& anchorScreen);
	bool IsBypassPressed() const;
	void ResetState();
	// Records a passed-through button-down as the first click of a
	// potential double-click pair (used for the dismiss click on a
	// desktop icon while the popup is visible, and for ordinary
	// first clicks). itemIndex is the already computed hit-test
	// result (-1 when the point is not on a desktop item).
	void RecordFirstClick(POINT point, int itemIndex);
	void PostCandidateRequest(int itemIndex, POINT candidatePoint);

	IDesktopClickSink* m_sink = nullptr;

	HHOOK m_hook = nullptr;

	bool m_hasFirstClick = false;
	DWORD m_firstClickTick = 0;
	POINT m_firstClickPoint = {};
	int m_firstClickIndex = -1;

	bool m_hasCandidate = false;
	POINT m_candidatePoint = {};
	int m_candidateIndex = -1;
	bool m_candidateDragCancelled = false;

	bool m_swallowedDown = false;
	bool m_synthesizedDragDown = false;

	// Burst suppression: after a trigger, further clicks on the
	// same desktop icon within a short window are swallowed whole
	// (down + up) instead of reaching Explorer, so a burst of
	// clicks cannot spill over into an Explorer double-click open
	// once the popup has closed. Not cleared by ResetState().
	RECT m_burstRect{};
	DWORD m_burstUntilTick = 0;
	bool m_burstActive = false;
	void ArmBurstSuppression(int itemIndex);
};
