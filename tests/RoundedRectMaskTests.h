#pragma once

#include "TestHarness.h"

#include <windows.h>

#include <cmath>
#include <cstdint>

#include "../src/RoundedRectMask.h"

namespace
{
bool Near(double a, double b, double tolerance)
{
	return std::abs(a - b) <= tolerance;
}

uint8_t CornerCoverage(int x, int y)
{
	const double distance = RoundedRectSignedDistance(x + 0.5, y + 0.5, 0.0, 0.0, 100.0, 100.0, 18.0);
	return RoundedRectCoverageFromDistance(distance);
}
} // namespace

inline void runRoundedRectMaskTests()
{
	std::printf("RoundedRectMask tests\n");

	// Signed distance: 0 on the boundary, negative inside,
	// positive outside (continuous rect [0,100] x [0,100], r=18).
	CHECK(Near(RoundedRectSignedDistance(50.0, 50.0, 0.0, 0.0, 100.0, 100.0, 18.0), -50.0, 1e-9));
	CHECK(Near(RoundedRectSignedDistance(0.0, 50.0, 0.0, 0.0, 100.0, 100.0, 18.0), 0.0, 1e-9));
	CHECK(Near(RoundedRectSignedDistance(0.5, 50.0, 0.0, 0.0, 100.0, 100.0, 18.0), -0.5, 1e-9));
	// The rect corner point itself sits outside the arc by
	// 18*(sqrt(2)-1) along the diagonal.
	CHECK(Near(RoundedRectSignedDistance(100.0, 100.0, 0.0, 0.0, 100.0, 100.0, 18.0),
		18.0 * (std::sqrt(2.0) - 1.0), 1e-9));
	// A point on the top-left arc (45 degrees from the corner centre).
	const double arc = 18.0 - 18.0 / std::sqrt(2.0);
	CHECK(Near(RoundedRectSignedDistance(arc, arc, 0.0, 0.0, 100.0, 100.0, 18.0), 0.0, 1e-9));
	// The window corner itself is well outside the arc.
	CHECK(RoundedRectSignedDistance(0.5, 0.5, 0.0, 0.0, 100.0, 100.0, 18.0) > 0.5);
	// The radius clamps to half the smaller side (10px wide rect).
	CHECK(Near(RoundedRectSignedDistance(0.5, 50.0, 0.0, 0.0, 10.0, 100.0, 18.0), -0.5, 1e-9));

	// Coverage: straight edges stay fully covered (pixel centres are
	// 0.5px inside), the corner pixel is fully out, and the arc
	// diagonal passes through partial values.
	CHECK_EQUAL(CornerCoverage(50, 50), static_cast<uint8_t>(255));
	CHECK_EQUAL(CornerCoverage(0, 50), static_cast<uint8_t>(255));
	CHECK_EQUAL(CornerCoverage(50, 0), static_cast<uint8_t>(255));
	CHECK_EQUAL(CornerCoverage(99, 50), static_cast<uint8_t>(255));
	CHECK_EQUAL(CornerCoverage(0, 0), static_cast<uint8_t>(0));
	CHECK_EQUAL(CornerCoverage(99, 99), static_cast<uint8_t>(0));
	CHECK(CornerCoverage(5, 5) > 0 && CornerCoverage(5, 5) < 255);
	CHECK_EQUAL(RoundedRectCoverageFromDistance(0.0), static_cast<uint8_t>(128));
	CHECK_EQUAL(RoundedRectCoverageFromDistance(-0.5), static_cast<uint8_t>(255));
	CHECK_EQUAL(RoundedRectCoverageFromDistance(0.5), static_cast<uint8_t>(0));
	CHECK_EQUAL(RoundedRectCoverageFromDistance(-10.0), static_cast<uint8_t>(255));
	CHECK_EQUAL(RoundedRectCoverageFromDistance(10.0), static_cast<uint8_t>(0));

	// The corner arc is anti-aliased: the 18x18 corner region holds
	// many partially covered pixels (a binary mask would have none),
	// symmetrically in all four corners, and coverage grows
	// monotonically along the diagonal from the corner inward.
	int partial = 0;
	for (int y = 0; y < 18; ++y)
	{
		for (int x = 0; x < 18; ++x)
		{
			const uint8_t coverage = CornerCoverage(x, y);
			if (coverage > 0 && coverage < 255)
			{
				++partial;
			}
		}
	}
	CHECK(partial >= 8);
	CHECK_EQUAL(CornerCoverage(5, 5), CornerCoverage(94, 5));
	CHECK_EQUAL(CornerCoverage(5, 5), CornerCoverage(5, 94));
	CHECK_EQUAL(CornerCoverage(5, 5), CornerCoverage(94, 94));
	for (int i = 0; i < 17; ++i)
	{
		CHECK(CornerCoverage(i, i) <= CornerCoverage(i + 1, i + 1));
	}

	// Border coverage: the 1px band just inside the edge is solid
	// on straight edges, absent one pixel in, and partial on the arc.
	CHECK_EQUAL(RoundedRectBorderCoverageFromDistance(-0.5), static_cast<uint8_t>(255));
	CHECK_EQUAL(RoundedRectBorderCoverageFromDistance(-1.5), static_cast<uint8_t>(0));
	CHECK_EQUAL(RoundedRectBorderCoverageFromDistance(0.0), static_cast<uint8_t>(128));
	CHECK_EQUAL(RoundedRectBorderCoverageFromDistance(0.5), static_cast<uint8_t>(0));
	CHECK_EQUAL(RoundedRectBorderCoverageFromDistance(-10.0), static_cast<uint8_t>(0));
	{
		const double leftEdge = RoundedRectSignedDistance(0.5, 50.0, 0.0, 0.0, 100.0, 100.0, 18.0);
		const double oneIn = RoundedRectSignedDistance(1.5, 50.0, 0.0, 0.0, 100.0, 100.0, 18.0);
		CHECK_EQUAL(RoundedRectBorderCoverageFromDistance(leftEdge), static_cast<uint8_t>(255));
		CHECK_EQUAL(RoundedRectBorderCoverageFromDistance(oneIn), static_cast<uint8_t>(0));
	}

	// Pixel composition for the layered window (premultiplied):
	// transparent outside, colour preserved inside, partial alpha
	// premultiplies, border colour blends before premultiplying.
	CHECK_EQUAL(ApplyRoundedRectCoverage(0xFF112233u, 0, 0, RGB(0, 0, 0)), 0u);
	CHECK_EQUAL(ApplyRoundedRectCoverage(0x00112233u, 255, 0, RGB(0, 0, 0)), 0xFF112233u);
	CHECK_EQUAL(ApplyRoundedRectCoverage(0xFFFFFFFFu, 128, 0, RGB(0, 0, 0)), 0x80808080u);
	CHECK_EQUAL(ApplyRoundedRectCoverage(0xFF000000u, 255, 255, RGB(10, 20, 30)), 0xFF0A141Eu);
	// Half border over black, then half alpha: each channel is
	// (border * 128 / 255) blended premultiplied by the alpha.
	CHECK_EQUAL(ApplyRoundedRectCoverage(0xFF000000u, 128, 128, RGB(255, 255, 255)), 0x80404040u);

	// DWM-mode matte reconstruction (ApplyDwmMatteCoverage): the
	// content is rendered over opaque black and white mattes
	// (GDI leaves alpha bytes untouched, hence the 00 alphas in
	// the inputs) and coverage is recovered per pixel.
	// Untouched background: black on black matte, white on white
	// matte -> coverage 0 -> fully transparent (acrylic shows).
	CHECK_EQUAL(ApplyDwmMatteCoverage(0x00000000u, 0x00FFFFFFu, 255, 0, RGB(0, 0, 0)), 0u);
	// Opaque content is identical over both mattes.
	CHECK_EQUAL(ApplyDwmMatteCoverage(0x00FF0000u, 0x00FF0000u, 255, 0, RGB(0, 0, 0)), 0xFFFF0000u);
	// Half-covered white text: premultiplied result is the black
	// matte value, alpha is the recovered half coverage.
	CHECK_EQUAL(ApplyDwmMatteCoverage(0x00808080u, 0x00FFFFFFu, 255, 0, RGB(0, 0, 0)), 0x80808080u);
	// The border stays visible over the transparent background:
	// full border coverage yields the opaque border colour.
	CHECK_EQUAL(ApplyDwmMatteCoverage(0x00000000u, 0x00FFFFFFu, 255, 255, RGB(10, 20, 30)), 0xFF0A141Eu);
	// Half border over opaque black content stays opaque.
	CHECK_EQUAL(ApplyDwmMatteCoverage(0x00000000u, 0x00000000u, 255, 128, RGB(255, 255, 255)), 0xFF808080u);
	// Half border over transparent background, then half corner
	// coverage: alpha and premultiplied colour both halve again.
	CHECK_EQUAL(ApplyDwmMatteCoverage(0x00000000u, 0x00FFFFFFu, 128, 128, RGB(255, 255, 255)), 0x40404040u);
	// Outside the rounded rect everything vanishes, whatever was
	// drawn or bordered.
	CHECK_EQUAL(ApplyDwmMatteCoverage(0x00FFFFFFu, 0x00FFFFFFu, 0, 255, RGB(255, 255, 255)), 0u);
	// Half corner coverage premultiplies opaque white content.
	CHECK_EQUAL(ApplyDwmMatteCoverage(0x00FFFFFFu, 0x00FFFFFFu, 128, 0, RGB(0, 0, 0)), 0x80808080u);
}
