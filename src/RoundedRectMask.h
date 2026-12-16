#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdint>

// Anti-aliased rounded-rectangle geometry shared by the layered
// popup window (per-pixel alpha mask) and the settings preview.
//
// The popup corners used to be cut with a binary (0/255) mask and a
// GDI RoundRect border, both of which rasterise with hard pixel
// steps ("staircase" aliasing) along the arcs. Instead, every pixel
// now gets a coverage value derived from the signed distance to the
// rounded-rect boundary at the pixel centre: pixels on the arc get
// partial alpha, so DWM blends them with whatever is behind the
// popup and the steps disappear into a smooth ramp. The 1px border
// is drawn from the same distance (the band just inside the edge),
// which keeps the straight edges solid while fading the border
// along the arcs.

// Signed distance from (px, py) to the boundary of the rounded rect
// [left, right] x [top, bottom] with the given corner radius:
// negative inside, positive outside, 0 on the boundary. Points and
// rect coordinates use the same continuous space (a pixel spans
// [x, x+1] x [y, y+1], so its centre is at (x+0.5, y+0.5)). The
// radius is clamped to half the smaller side.
inline double RoundedRectSignedDistance(double px, double py,
	double left, double top, double right, double bottom, double radius)
{
	const double width = right - left;
	const double height = bottom - top;
	if (width <= 0.0 || height <= 0.0)
	{
		return 1e9;
	}
	radius = std::max(0.0, std::min(radius, 0.5 * std::min(width, height)));
	const double centerX = 0.5 * (left + right);
	const double centerY = 0.5 * (top + bottom);
	const double qx = std::abs(px - centerX) - (0.5 * width - radius);
	const double qy = std::abs(py - centerY) - (0.5 * height - radius);
	const double outsideX = std::max(qx, 0.0);
	const double outsideY = std::max(qy, 0.0);
	return std::sqrt(outsideX * outsideX + outsideY * outsideY) +
		std::min(std::max(qx, qy), 0.0) - radius;
}

// Pixel coverage from a signed distance: 255 fully covered, 0 fully
// outside, partial within ~0.5px of the boundary.
inline uint8_t RoundedRectCoverageFromDistance(double distance)
{
	const double coverage = std::max(0.0, std::min(1.0, 0.5 - distance));
	return static_cast<uint8_t>(coverage * 255.0 + 0.5);
}

// Border coverage from a signed distance. The border is a 1px band
// just inside the edge (distances [-1, 0]); a pixel column on a
// straight edge (centre distance -0.5) is fully covered, so straight
// edges keep their solid 1px border, while pixels straddling the
// band along the arcs get a proportional partial blend.
inline uint8_t RoundedRectBorderCoverageFromDistance(double distance)
{
	const double overlap = std::min(distance + 0.5, 0.0) - std::max(distance - 0.5, -1.0);
	const double coverage = std::max(0.0, std::min(1.0, overlap));
	return static_cast<uint8_t>(coverage * 255.0 + 0.5);
}

// Composites one 32bpp ARGB pixel for UpdateLayeredWindow (which
// expects premultiplied alpha): blends the colour toward the border
// colour by borderCoverage, then sets/premultiplies the alpha by
// coverage. Fully covered pixels keep their colour with alpha 255;
// fully outside pixels become 0 (transparent).
inline uint32_t ApplyRoundedRectCoverage(uint32_t argb, uint8_t coverage,
	uint8_t borderCoverage, COLORREF borderColor)
{
	if (coverage == 0)
	{
		return 0;
	}
	if (coverage == 255 && borderCoverage == 0)
	{
		return argb | 0xFF000000u;
	}
	int blue = static_cast<int>(argb & 0xFFu);
	int green = static_cast<int>((argb >> 8) & 0xFFu);
	int red = static_cast<int>((argb >> 16) & 0xFFu);
	if (borderCoverage != 0)
	{
		const int weight = borderCoverage;
		const int inverse = 255 - weight;
		blue = (blue * inverse + static_cast<int>(GetBValue(borderColor)) * weight) / 255;
		green = (green * inverse + static_cast<int>(GetGValue(borderColor)) * weight) / 255;
		red = (red * inverse + static_cast<int>(GetRValue(borderColor)) * weight) / 255;
	}
	if (coverage != 255)
	{
		const int alpha = coverage;
		blue = (blue * alpha + 127) / 255;
		green = (green * alpha + 127) / 255;
		red = (red * alpha + 127) / 255;
	}
	return (static_cast<uint32_t>(coverage) << 24) |
		(static_cast<uint32_t>(red) << 16) |
		(static_cast<uint32_t>(green) << 8) |
		static_cast<uint32_t>(blue);
}

// Composites one pixel for the DWM-acrylic popup mode, where the
// content is rendered twice by GDI over opaque black and white
// mattes and the result must become a premultiplied ARGB pixel
// whose transparent areas let the DWM backdrop show through.
//
// GDI drawing is alpha-blind: FillRect/TextOut leave the alpha
// byte untouched (probe-verified), so a directly painted
// transparent DIB would present its content with alpha 0. The two
// matte renders recover the effective coverage instead: every
// drawing op blends source-over against the matte, so per channel
// whiteResult - blackResult == 255 * (1 - coverage) regardless of
// the drawn colour, and the black-matte result is already the
// premultiplied colour. Untouched background pixels (black on one
// matte, white on the other) recover coverage 0. The 1px border
// is then composited over the content (it must stay visible on
// the transparent background along the straight edges) and the
// rounded-corner coverage multiplies alpha and premultiplied
// colour, exactly as in ApplyRoundedRectCoverage. The mattes'
// own alpha bytes are ignored.
inline uint32_t ApplyDwmMatteCoverage(uint32_t blackMatte, uint32_t whiteMatte,
	uint8_t coverage, uint8_t borderCoverage, COLORREF borderColor)
{
	if (coverage == 0)
	{
		return 0;
	}
	const auto channel = [](uint32_t pixel, int shift) -> int
	{
		return static_cast<int>((pixel >> shift) & 0xFFu);
	};
	int diffSum = 0;
	for (int shift = 0; shift <= 16; shift += 8)
	{
		const int diff = channel(whiteMatte, shift) - channel(blackMatte, shift);
		diffSum += diff > 0 ? diff : 0;
	}
	// Average the three per-channel coverage estimates (they are
	// equal up to GDI rounding); clamp against rounding overshoot.
	int contentAlpha = 255 - (diffSum + 1) / 3;
	contentAlpha = std::max(0, std::min(255, contentAlpha));

	const auto blendOver = [](int source, int dest, int sourceAlpha) -> int
	{
		// Source-over in premultiplied 0..255 space (sourceAlpha
		// and values already scaled): src*alpha + dst*(1-alpha).
		return (source * sourceAlpha + dest * (255 - sourceAlpha) + 127) / 255;
	};

	int alpha = contentAlpha;
	int red = channel(blackMatte, 16);
	int green = channel(blackMatte, 8);
	int blue = channel(blackMatte, 0);
	if (borderCoverage != 0)
	{
		const int borderAlpha = borderCoverage;
		red = blendOver(static_cast<int>(GetRValue(borderColor)), red, borderAlpha);
		green = blendOver(static_cast<int>(GetGValue(borderColor)), green, borderAlpha);
		blue = blendOver(static_cast<int>(GetBValue(borderColor)), blue, borderAlpha);
		alpha = borderAlpha + (contentAlpha * (255 - borderAlpha) + 127) / 255;
	}
	if (alpha == 0)
	{
		return 0;
	}
	if (coverage != 255)
	{
		alpha = (alpha * coverage + 127) / 255;
		if (alpha == 0)
		{
			return 0;
		}
		red = (red * coverage + 127) / 255;
		green = (green * coverage + 127) / 255;
		blue = (blue * coverage + 127) / 255;
	}
	return (static_cast<uint32_t>(alpha) << 24) |
		(static_cast<uint32_t>(red) << 16) |
		(static_cast<uint32_t>(green) << 8) |
		static_cast<uint32_t>(blue);
}
