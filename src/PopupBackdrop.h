#pragma once

#include <windows.h>
#include <cstdint>
#include <vector>

#include "AppSettings.h"

// Captures the screen area behind a future popup window, applies a
// Gaussian-style box blur (three separable sliding-window passes),
// saturation boosts it ×1.3, and composites the result over the theme
// color at the configured transparency. The resulting DIB is used as the
// frosted-glass background of the layered popup window.
class PopupBackdrop
{
public:
	PopupBackdrop() = default;
	~PopupBackdrop() { Cleanup(); }
	PopupBackdrop(const PopupBackdrop&) = delete;
	PopupBackdrop& operator=(const PopupBackdrop&) = delete;
	PopupBackdrop(PopupBackdrop&&) = delete;
	PopupBackdrop& operator=(PopupBackdrop&&) = delete;

	// Builds or rebuilds the frosted backdrop for the given screen rect.
	// - backgroundColor: solid theme colour (RGB) blended over the blur.
	// - transparencyPercent: 0 (solid colour) to 100 (fully transparent,
	//   only the fully blurred behind shows).
	// - blurRadiusPx: blur radius in pixels at 96 DPI; scaled by dpi.
	// - dpi: current display DPI for scaling the blur radius.
	void Create(const RECT& windowRectScreen, COLORREF backgroundColor,
		int transparencyPercent, int blurRadiusPx, UINT dpi);

	// Frees all GDI resources created by Create().
	void Cleanup();

	// Returns the HDC containing the final composite, or nullptr if
	// Create() has not been called or failed.
	HDC GetDc() const { return m_backdropDc; }

private:
	// Per-pixel BGRA structure (32 bpp, top-down).
	struct BgraPixel
	{
		uint8_t b = 0;
		uint8_t g = 0;
		uint8_t r = 0;
		uint8_t a = 255;
	};

	static int ClampIndex(int value, int low, int high);

	// One sliding-window box blur pass along each row.
	static void BoxBlurHorizontal(const std::vector<BgraPixel>& src,
		std::vector<BgraPixel>& dst, int width, int height, int radius);

	static void BoxBlurVertical(const std::vector<BgraPixel>& src,
		std::vector<BgraPixel>& dst, int width, int height, int radius);

	// Three box-blur iterations approximate a Gaussian blur.
	static void BlurPixels(std::vector<BgraPixel>& pixels, int width,
		int height, int radius);

	HDC m_backdropDc = nullptr;
	HBITMAP m_backdropBitmap = nullptr;
	HGDIOBJ m_backdropOldBitmap = nullptr;
};

// --- DWM acrylic backdrop (Windows 11) ---
//
// The live alternative to the captured Legacy snapshot above:
// DWM draws its Desktop Acrylic material behind the whole popup
// window (DWMSBT_TRANSIENTWINDOW) and keeps it updated as the
// content behind the popup changes, at compositor/GPU cost
// inside dwm.exe instead of a capture+blur in this process.

// True when this OS supports the DWM system backdrop material
// (Windows 11, build 22621+). Probed once (cached): a build-number
// pre-check, then a throwaway hidden window the attribute is set
// on and read back — an unsupported attribute value is ignored
// or rejected by older DWM builds. Call from the UI thread.
bool IsDwmBackdropAvailable();

// Puts the transient-window acrylic backdrop on a popup window
// (plus: no DWM corner rounding and no DWM border line — in DWM
// mode the popup is square and draws neither rounded corners nor a
// border). Returns false when the backdrop attribute could not be
// applied; the caller then falls back to the Legacy snapshot
// backdrop.
bool ApplyDwmBackdrop(HWND hwnd);

// The mode the popup should actually render with: the stored
// choice, with DwmAcrylic falling back to Legacy where the DWM
// backdrop is unavailable (e.g. Windows 10).
bool ShouldUseDwmBackdrop(PopupBackgroundMode mode);
