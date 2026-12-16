#include "pch.h"
#include "PopupBackdrop.h"

#include <windowsx.h>
#include <dwmapi.h>
#include <algorithm>
#include <cstring>
#include <mutex>

int PopupBackdrop::ClampIndex(int value, int low, int high)
{
	return std::max(low, std::min(value, high));
}

// One sliding-window box blur pass along each row. Edge pixels are
// replicated so the divisor stays constant at the borders.
void PopupBackdrop::BoxBlurHorizontal(const std::vector<BgraPixel>& src,
	std::vector<BgraPixel>& dst, int width, int height, int radius)
{
	const int divisor = 2 * radius + 1;
	for (int y = 0; y < height; ++y)
	{
		const BgraPixel* rowSrc = &src[static_cast<size_t>(y) * static_cast<size_t>(width)];
		BgraPixel* rowDst = &dst[static_cast<size_t>(y) * static_cast<size_t>(width)];
		int sumR = 0;
		int sumG = 0;
		int sumB = 0;
		for (int k = -radius; k <= radius; ++k)
		{
			const BgraPixel& pixel = rowSrc[ClampIndex(k, 0, width - 1)];
			sumR += pixel.r;
			sumG += pixel.g;
			sumB += pixel.b;
		}
		for (int x = 0; x < width; ++x)
		{
			rowDst[x].r = static_cast<uint8_t>(sumR / divisor);
			rowDst[x].g = static_cast<uint8_t>(sumG / divisor);
			rowDst[x].b = static_cast<uint8_t>(sumB / divisor);
			rowDst[x].a = rowSrc[x].a;
			const BgraPixel& sub = rowSrc[ClampIndex(x - radius, 0, width - 1)];
			const BgraPixel& add = rowSrc[ClampIndex(x + radius + 1, 0, width - 1)];
			sumR += add.r - sub.r;
			sumG += add.g - sub.g;
			sumB += add.b - sub.b;
		}
	}
}

void PopupBackdrop::BoxBlurVertical(const std::vector<BgraPixel>& src,
	std::vector<BgraPixel>& dst, int width, int height, int radius)
{
	const int divisor = 2 * radius + 1;
	for (int x = 0; x < width; ++x)
	{
		int sumR = 0;
		int sumG = 0;
		int sumB = 0;
		for (int k = -radius; k <= radius; ++k)
		{
			const BgraPixel& pixel = src[static_cast<size_t>(ClampIndex(k, 0, height - 1)) * static_cast<size_t>(width) + static_cast<size_t>(x)];
			sumR += pixel.r;
			sumG += pixel.g;
			sumB += pixel.b;
		}
		for (int y = 0; y < height; ++y)
		{
			BgraPixel& out = dst[static_cast<size_t>(y) * static_cast<size_t>(width) + static_cast<size_t>(x)];
			const BgraPixel& center = src[static_cast<size_t>(y) * static_cast<size_t>(width) + static_cast<size_t>(x)];
			out.r = static_cast<uint8_t>(sumR / divisor);
			out.g = static_cast<uint8_t>(sumG / divisor);
			out.b = static_cast<uint8_t>(sumB / divisor);
			out.a = center.a;
			const BgraPixel& sub = src[static_cast<size_t>(ClampIndex(y - radius, 0, height - 1)) * static_cast<size_t>(width) + static_cast<size_t>(x)];
			const BgraPixel& add = src[static_cast<size_t>(ClampIndex(y + radius + 1, 0, height - 1)) * static_cast<size_t>(width) + static_cast<size_t>(x)];
			sumR += add.r - sub.r;
			sumG += add.g - sub.g;
			sumB += add.b - sub.b;
		}
	}
}

// Three box-blur iterations approximate a Gaussian blur and give a
// smooth frosted-glass backdrop at any window size. (Downscaling
// to a tiny bitmap and stretching back up, the previous approach,
// produces visible mosaic blocks instead.)
void PopupBackdrop::BlurPixels(std::vector<BgraPixel>& pixels, int width, int height, int radius)
{
	if (radius <= 0 || width <= 0 || height <= 0)
	{
		return;
	}
	std::vector<BgraPixel> tmp(pixels.size());
	for (int iteration = 0; iteration < 3; ++iteration)
	{
		BoxBlurHorizontal(pixels, tmp, width, height, radius);
		BoxBlurVertical(tmp, pixels, width, height, radius);
	}
}

void PopupBackdrop::Cleanup()
{
	if (m_backdropDc != nullptr)
	{
		if (m_backdropBitmap != nullptr && m_backdropOldBitmap != nullptr)
		{
			SelectObject(m_backdropDc, m_backdropOldBitmap);
		}
		if (m_backdropBitmap != nullptr)
		{
			DeleteObject(m_backdropBitmap);
		}
		DeleteDC(m_backdropDc);
	}
	m_backdropDc = nullptr;
	m_backdropBitmap = nullptr;
	m_backdropOldBitmap = nullptr;
}

void PopupBackdrop::Create(const RECT& windowRectScreen, COLORREF backgroundColor,
	int transparencyPercent, int blurRadiusPx, UINT dpi)
{
	Cleanup();

	const int transparency = std::max(0, std::min(100, transparencyPercent));
	if (transparency <= 0)
	{
		return;
	}
	const int width = std::max(1, static_cast<int>(windowRectScreen.right - windowRectScreen.left));
	const int height = std::max(1, static_cast<int>(windowRectScreen.bottom - windowRectScreen.top));

	HDC screenDc = ::GetDC(nullptr);
	if (screenDc == nullptr)
	{
		return;
	}

	BITMAPINFO bitmapInfo{};
	bitmapInfo.bmiHeader.biSize = sizeof(bitmapInfo.bmiHeader);
	bitmapInfo.bmiHeader.biWidth = width;
	bitmapInfo.bmiHeader.biHeight = -height; // top-down
	bitmapInfo.bmiHeader.biPlanes = 1;
	bitmapInfo.bmiHeader.biBitCount = 32;
	bitmapInfo.bmiHeader.biCompression = BI_RGB;

	// 1) Capture what is currently behind the future popup window
	//    into a directly accessible 32bpp DIB section.
	void* captureBits = nullptr;
	HBITMAP captureBitmap = CreateDIBSection(screenDc, &bitmapInfo, DIB_RGB_COLORS, &captureBits, nullptr, 0);
	HDC captureDc = CreateCompatibleDC(screenDc);
	if (captureBitmap == nullptr || captureBits == nullptr || captureDc == nullptr)
	{
		if (captureBitmap != nullptr)
		{
			DeleteObject(captureBitmap);
		}
		if (captureDc != nullptr)
		{
			DeleteDC(captureDc);
		}
		::ReleaseDC(nullptr, screenDc);
		return;
	}
	HGDIOBJ oldCapture = SelectObject(captureDc, captureBitmap);
	std::vector<BgraPixel> pixels(static_cast<size_t>(width) * static_cast<size_t>(height));
	const BOOL captured = BitBlt(captureDc, 0, 0, width, height, screenDc,
		windowRectScreen.left, windowRectScreen.top, SRCCOPY);
	if (captured)
	{
		// Top-down 32bpp scanlines are tightly packed (width * 4).
		std::memcpy(pixels.data(), captureBits, pixels.size() * sizeof(BgraPixel));
	}
	SelectObject(captureDc, oldCapture);
	DeleteObject(captureBitmap);
	DeleteDC(captureDc);
	if (!captured)
	{
		::ReleaseDC(nullptr, screenDc);
		return;
	}

	// 2) Smooth Gaussian-style blur at full resolution: three
	//    separable box-blur passes. The radius comes from the
	//    PopupBackgroundBlur setting (pixels at 96 DPI, scaled by
	//    the display DPI) so the frosted look is consistent across
	//    displays and window sizes (the old 1/16 downscale
	//    produced mosaic blocks, worst on short windows).
	const int blurPx = std::max(0, std::min(50, blurRadiusPx));
	const int radius = blurPx <= 0 ? 0 : std::max(1, MulDiv(blurPx, static_cast<int>(dpi), 96));
	BlurPixels(pixels, width, height, radius);

	// 3) Composite into the result DIB: slight saturation boost
	//    (Acrylic-style) on the blurred capture, blended over
	//    the solid theme color by the configured transparency
	//    (the capture's share; 100 = theme color gone entirely).
	void* resultBits = nullptr;
	HBITMAP resultBitmap = CreateDIBSection(screenDc, &bitmapInfo, DIB_RGB_COLORS, &resultBits, nullptr, 0);
	HDC resultDc = CreateCompatibleDC(screenDc);
	if (resultBitmap == nullptr || resultBits == nullptr || resultDc == nullptr)
	{
		if (resultBitmap != nullptr)
		{
			DeleteObject(resultBitmap);
		}
		if (resultDc != nullptr)
		{
			DeleteDC(resultDc);
		}
		::ReleaseDC(nullptr, screenDc);
		return;
	}

	const int themeR = GetRValue(backgroundColor);
	const int themeG = GetGValue(backgroundColor);
	const int themeB = GetBValue(backgroundColor);
	const int alpha = transparency * 255 / 100;
	const int inverseAlpha = 255 - alpha;
	BgraPixel* output = static_cast<BgraPixel*>(resultBits);
	for (size_t i = 0; i < pixels.size(); ++i)
	{
		const BgraPixel& pixel = pixels[i];
		const int luminance = (77 * pixel.r + 150 * pixel.g + 29 * pixel.b) >> 8;
		const auto saturate = [luminance](int channel)
		{
			const int boosted = luminance + (channel - luminance) * 13 / 10;
			return std::max(0, std::min(255, boosted));
		};
		output[i].r = static_cast<uint8_t>((saturate(pixel.r) * alpha + themeR * inverseAlpha) / 255);
		output[i].g = static_cast<uint8_t>((saturate(pixel.g) * alpha + themeG * inverseAlpha) / 255);
		output[i].b = static_cast<uint8_t>((saturate(pixel.b) * alpha + themeB * inverseAlpha) / 255);
		output[i].a = 255;
	}

	HGDIOBJ oldResult = SelectObject(resultDc, resultBitmap);
	m_backdropDc = resultDc;
	m_backdropBitmap = resultBitmap;
	m_backdropOldBitmap = oldResult;
	::ReleaseDC(nullptr, screenDc);
}

bool IsDwmBackdropAvailable()
{
	static std::once_flag onceFlag;
	static bool available = false;
	std::call_once(onceFlag, []
	{
		// DWMWA_SYSTEMBACKDROP_TYPE needs Windows 11 build 22621+
		// (DWMSBT_TRANSIENTWINDOW's documented minimum). RtlGetVersion
		// reports the real OS build (GetVersionEx lies via the
		// application manifest; ours has no supportedOS entry, so
		// it would report 10.0.19045-style values on newer systems).
		using RtlGetVersionFn = LONG(WINAPI*)(OSVERSIONINFOEXW*);
		const HMODULE ntdll = ::GetModuleHandleW(L"ntdll.dll");
		if (ntdll == nullptr)
		{
			return;
		}
		const auto rtlGetVersion = reinterpret_cast<RtlGetVersionFn>(
			reinterpret_cast<void*>(::GetProcAddress(ntdll, "RtlGetVersion")));
		if (rtlGetVersion == nullptr)
		{
			return;
		}
		OSVERSIONINFOEXW versionInfo{};
		versionInfo.dwOSVersionInfoSize = sizeof(versionInfo);
		if (rtlGetVersion(&versionInfo) != 0 ||
			versionInfo.dwMajorVersion < 10 || versionInfo.dwMinorVersion != 0 ||
			versionInfo.dwBuildNumber < 22621)
		{
			return;
		}

		// Probe for real: set the attribute on a throwaway hidden
		// window and read it back. Builds that carry the attribute
		// number but no backdrop support reject it or report
		// DWMSBT_NONE back.
		WNDCLASSEXW windowClass{};
		windowClass.cbSize = sizeof(windowClass);
		windowClass.lpfnWndProc = DefWindowProcW;
		windowClass.hInstance = ::GetModuleHandleW(nullptr);
		windowClass.lpszClassName = L"PopupDesktopFoldersDwmProbe";
		if (::RegisterClassExW(&windowClass) == 0 &&
			::GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
		{
			return;
		}
		const HWND probe = ::CreateWindowExW(0, windowClass.lpszClassName, nullptr,
			WS_POPUP, 0, 0, 1, 1, nullptr, nullptr, windowClass.hInstance, nullptr);
		if (probe == nullptr)
		{
			return;
		}
		const auto trySetAndReadBack = [probe]()
		{
			DWM_SYSTEMBACKDROP_TYPE requested = DWMSBT_TRANSIENTWINDOW;
			if (FAILED(::DwmSetWindowAttribute(probe, DWMWA_SYSTEMBACKDROP_TYPE,
					&requested, sizeof(requested))))
			{
				return false;
			}
			DWM_SYSTEMBACKDROP_TYPE actual = DWMSBT_NONE;
			return SUCCEEDED(::DwmGetWindowAttribute(probe,
				DWMWA_SYSTEMBACKDROP_TYPE, &actual, sizeof(actual))) &&
				actual == DWMSBT_TRANSIENTWINDOW;
		};
		available = trySetAndReadBack();
		if (!available)
		{
			// Hedge: a DWM build that only honours the attribute
			// on a visible window — retry once shown (1x1 at the
			// screen corner, destroyed immediately after).
			::ShowWindow(probe, SW_SHOWNOACTIVATE);
			available = trySetAndReadBack();
		}
		::DestroyWindow(probe);
	});
	return available;
}

bool ApplyDwmBackdrop(HWND hwnd)
{
	if (hwnd == nullptr || !::IsWindow(hwnd))
	{
		return false;
	}
	DWM_SYSTEMBACKDROP_TYPE backdrop = DWMSBT_TRANSIENTWINDOW;
	if (FAILED(::DwmSetWindowAttribute(hwnd, DWMWA_SYSTEMBACKDROP_TYPE,
			&backdrop, sizeof(backdrop))))
	{
		return false;
	}
	DWM_SYSTEMBACKDROP_TYPE actual = DWMSBT_NONE;
	if (FAILED(::DwmGetWindowAttribute(hwnd, DWMWA_SYSTEMBACKDROP_TYPE,
			&actual, sizeof(actual))) || actual != DWMSBT_TRANSIENTWINDOW)
	{
		return false;
	}
	// The DWM popup is square (no rounded corners and no 1px border
	// are drawn in this mode), so DWM must neither round the window
	// itself nor draw its own border line over the acrylic. Legacy
	// mode draws its own anti-aliased rounded corners and border.
	const DWM_WINDOW_CORNER_PREFERENCE cornerPreference = DWMWCP_DONOTROUND;
	::DwmSetWindowAttribute(hwnd, DWMWA_WINDOW_CORNER_PREFERENCE,
		&cornerPreference, sizeof(cornerPreference));
	const COLORREF noBorder = DWMWA_COLOR_NONE;
	::DwmSetWindowAttribute(hwnd, DWMWA_BORDER_COLOR, &noBorder, sizeof(noBorder));
	return true;
}

bool ShouldUseDwmBackdrop(PopupBackgroundMode mode)
{
	return mode == PopupBackgroundMode::DwmAcrylic && IsDwmBackdropAvailable();
}
