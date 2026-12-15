#pragma once

#include "TestHarness.h"

#include <windows.h>
#include <algorithm>
#include <cmath>
#include <set>

#include "../src/LayoutEngine.h"

namespace
{
bool RectsOverlap(const RECT& a, const RECT& b)
{
	return a.left < b.right && b.left < a.right && a.top < b.bottom && b.top < a.bottom;
}

bool AnyOverlap(const std::vector<RECT>& tiles)
{
	for (size_t i = 0; i < tiles.size(); ++i)
	{
		for (size_t j = i + 1; j < tiles.size(); ++j)
		{
			if (RectsOverlap(tiles[i], tiles[j]))
			{
				return true;
			}
		}
	}
	return false;
}

LayoutInput BaseInput(LayoutMode mode, int count)
{
	LayoutInput input;
	input.count = count;
	input.effectiveIconSizePx = 48;
	input.mode = mode;
	input.standardWidthPx = 300;
	input.anchorScreen = POINT{ 500, 500 };
	input.workArea = RECT{ 0, 0, 1000, 1000 };
	return input;
}
} // namespace

inline void runLayoutEngineTests()
{
	std::printf("LayoutEngine tests\n");

	// Icon size resolution.
	CHECK_EQUAL(ResolveIconSizePx(IconSizeMode::Small, 48), 32);
	CHECK_EQUAL(ResolveIconSizePx(IconSizeMode::Medium, 32), 48);
	CHECK_EQUAL(ResolveIconSizePx(IconSizeMode::Large, 32), 96);
	CHECK_EQUAL(ResolveIconSizePx(IconSizeMode::Explorer, 64), 64);
	CHECK_EQUAL(ResolveIconSizePx(IconSizeMode::Explorer, 0), 48);
	CHECK_EQUAL(ResolveIconSizePx(IconSizeMode::Explorer, 512), 128);

	// Animation durations.
	CHECK_EQUAL(AnimationDurationMs(AnimationSpeed::Off), 0);
	CHECK_EQUAL(AnimationDurationMs(AnimationSpeed::Slow), 900);
	CHECK_EQUAL(AnimationDurationMs(AnimationSpeed::Normal), 450);
	CHECK_EQUAL(AnimationDurationMs(AnimationSpeed::Fast), 180);

	// Metrics grow with the icon size.
	const TileMetrics small = GetTileMetrics(32, LayoutMode::Columns);
	const TileMetrics medium = GetTileMetrics(48, LayoutMode::Columns);
	const TileMetrics large = GetTileMetrics(96, LayoutMode::Columns);
	CHECK(small.tileWidthPx < medium.tileWidthPx);
	CHECK(medium.tileWidthPx < large.tileWidthPx);
	CHECK(small.tileHeightPx < medium.tileHeightPx);
	CHECK(medium.tileHeightPx < large.tileHeightPx);
	CHECK_FALSE(small.isList);
	CHECK(GetTileMetrics(48, LayoutMode::Standard, 300).isList);

	// Icon-only metrics (labels hidden): square tiles sized to
	// the icon plus padding, in both layouts.
	{
		const TileMetrics listNoLabels = GetTileMetrics(48, LayoutMode::Standard, 300, false);
		CHECK(listNoLabels.isList);
		CHECK_FALSE(listNoLabels.showLabels);
		CHECK_EQUAL(listNoLabels.tileWidthPx, 48 + 2 * listNoLabels.paddingPx);
		CHECK_EQUAL(listNoLabels.tileHeightPx, listNoLabels.tileWidthPx);
		CHECK_EQUAL(listNoLabels.labelHeightPx, 0);

		const TileMetrics gridNoLabels = GetTileMetrics(48, LayoutMode::Columns, 300, false);
		CHECK_FALSE(gridNoLabels.isList);
		CHECK_EQUAL(gridNoLabels.tileWidthPx, 48 + 2 * gridNoLabels.paddingPx);
		CHECK_EQUAL(gridNoLabels.tileHeightPx, gridNoLabels.tileWidthPx);
		CHECK_EQUAL(gridNoLabels.labelHeightPx, 0);
		CHECK(gridNoLabels.tileWidthPx < medium.tileWidthPx);
	}

	// Standard (menu) layout: a vertical list without overlaps.
	{
		const LayoutResult result = ComputeLayout(BaseInput(LayoutMode::Standard, 3));
		CHECK_EQUAL(static_cast<int>(result.tiles.size()), 3);
		CHECK_FALSE(AnyOverlap(result.tiles));
		CHECK_EQUAL(result.tiles[0].left, result.tiles[1].left);
		CHECK(result.tiles[1].top > result.tiles[0].top);
		CHECK(result.tiles[2].top > result.tiles[1].top);
		CHECK_EQUAL(result.contentSize.cx, 300 + 16);
		CHECK_EQUAL(result.columns, 1);
	}

	// Columns layout: ceil(sqrt(n)) columns, no overlaps.
	{
		const LayoutResult result = ComputeLayout(BaseInput(LayoutMode::Columns, 10));
		CHECK_EQUAL(result.columns, 4);
		CHECK_EQUAL(static_cast<int>(result.tiles.size()), 10);
		CHECK_FALSE(AnyOverlap(result.tiles));
		CHECK(result.contentSize.cx > result.contentSize.cy / 2);
	}

	// Columns placement near screen edges (work area 1000x1000):
	// near the left edge the window unfolds right from the icon
	// and is centered vertically on it; near the top edge it is
	// centered horizontally; in a corner it unfolds diagonally.
	{
		LayoutInput leftEdge = BaseInput(LayoutMode::Columns, 10);
		leftEdge.anchorScreen = POINT{ 60, 500 };
		const LayoutResult leftResult = ComputeLayout(leftEdge);
		CHECK_EQUAL(leftResult.windowOriginScreen.x, 60 - 8);
		CHECK(std::abs((leftResult.windowOriginScreen.y + leftResult.windowSize.cy / 2) - 500) <= 1);
		CHECK(leftResult.windowOriginScreen.x >= leftEdge.workArea.left);
		CHECK(leftResult.windowOriginScreen.x + leftResult.windowSize.cx <= leftEdge.workArea.right);

		LayoutInput topEdge = BaseInput(LayoutMode::Columns, 10);
		topEdge.anchorScreen = POINT{ 500, 60 };
		const LayoutResult topResult = ComputeLayout(topEdge);
		CHECK_EQUAL(topResult.windowOriginScreen.y, 60 - 8);
		CHECK(std::abs((topResult.windowOriginScreen.x + topResult.windowSize.cx / 2) - 500) <= 1);
		CHECK(topResult.windowOriginScreen.y >= topEdge.workArea.top);

		LayoutInput corner = BaseInput(LayoutMode::Columns, 10);
		corner.anchorScreen = POINT{ 60, 60 };
		const LayoutResult cornerResult = ComputeLayout(corner);
		CHECK_EQUAL(cornerResult.windowOriginScreen.x, 60 - 8);
		CHECK_EQUAL(cornerResult.windowOriginScreen.y, 60 - 8);

		LayoutInput farCorner = BaseInput(LayoutMode::Columns, 10);
		farCorner.anchorScreen = POINT{ 950, 950 };
		const LayoutResult farCornerResult = ComputeLayout(farCorner);
		CHECK_EQUAL(farCornerResult.windowOriginScreen.x, 950 + 8 - farCornerResult.windowSize.cx);
		CHECK_EQUAL(farCornerResult.windowOriginScreen.y, 950 + 8 - farCornerResult.windowSize.cy);
		CHECK(farCornerResult.windowOriginScreen.x + farCornerResult.windowSize.cx <= farCorner.workArea.right);
		CHECK(farCornerResult.windowOriginScreen.y + farCornerResult.windowSize.cy <= farCorner.workArea.bottom);
	}

	// Icon-only (labels hidden) layouts: square tiles, no overlaps,
	// single column for the list and sqrt columns for the grid.
	{
		LayoutInput listInput = BaseInput(LayoutMode::Standard, 3);
		listInput.showLabels = false;
		const LayoutResult listResult = ComputeLayout(listInput);
		CHECK_EQUAL(static_cast<int>(listResult.tiles.size()), 3);
		CHECK_FALSE(AnyOverlap(listResult.tiles));
		CHECK_EQUAL(listResult.tiles[0].right - listResult.tiles[0].left,
			listResult.tiles[0].bottom - listResult.tiles[0].top);
		CHECK_EQUAL(listResult.columns, 1);

		LayoutInput gridInput = BaseInput(LayoutMode::Columns, 10);
		gridInput.showLabels = false;
		const LayoutResult gridResult = ComputeLayout(gridInput);
		CHECK_EQUAL(gridResult.columns, 4);
		CHECK_EQUAL(static_cast<int>(gridResult.tiles.size()), 10);
		CHECK_FALSE(AnyOverlap(gridResult.tiles));
		CHECK_EQUAL(gridResult.tiles[0].right - gridResult.tiles[0].left,
			gridResult.tiles[0].bottom - gridResult.tiles[0].top);
		// Icon-only tiles are smaller than labelled grid tiles.
		const LayoutResult labelled = ComputeLayout(BaseInput(LayoutMode::Columns, 10));
		CHECK(gridResult.contentSize.cx < labelled.contentSize.cx);
	}

	// Single item still produces exactly one tile in every layout.
	for (LayoutMode mode : { LayoutMode::Standard, LayoutMode::Columns })
	{
		const LayoutResult result = ComputeLayout(BaseInput(mode, 1));
		CHECK_EQUAL(static_cast<int>(result.tiles.size()), 1);
	}

	// Empty folder: no tiles, minimal content.
	{
		const LayoutResult result = ComputeLayout(BaseInput(LayoutMode::Columns, 0));
		CHECK(result.tiles.empty());
		CHECK(result.contentSize.cx > 0);
		CHECK(result.contentSize.cy > 0);
	}

	// Tile spacing: 0 is the historical layout; positive adds a
	// uniform gap between tiles on both axes, negative shrinks
	// in-tile padding instead of producing negative gaps.
	{
		const TileMetrics spaced = GetTileMetrics(48, LayoutMode::Columns, 320, true, 12);
		CHECK_EQUAL(spaced.gapXPx, 12);
		CHECK_EQUAL(spaced.gapYPx, 12);
		const TileMetrics squeezed = GetTileMetrics(48, LayoutMode::Columns, 320, true, -12);
		CHECK_EQUAL(squeezed.gapXPx, 0);
		CHECK_EQUAL(squeezed.gapYPx, 0);
		CHECK(squeezed.paddingPx < spaced.paddingPx);
		CHECK(squeezed.tileWidthPx < spaced.tileWidthPx);
		CHECK(squeezed.tileHeightPx < spaced.tileHeightPx);

		LayoutInput gridWide = BaseInput(LayoutMode::Columns, 10);
		gridWide.spacingPx = 12;
		const LayoutResult wideResult = ComputeLayout(gridWide);
		const LayoutResult baseResult = ComputeLayout(BaseInput(LayoutMode::Columns, 10));
		CHECK(wideResult.contentSize.cx > baseResult.contentSize.cx);
		CHECK(wideResult.contentSize.cy > baseResult.contentSize.cy);
		CHECK_FALSE(AnyOverlap(wideResult.tiles));
		// Uniform grid gap: horizontal and vertical neighbour
		// distances grow by the same amount.
		CHECK_EQUAL(wideResult.tiles[1].left - wideResult.tiles[0].left -
			(baseResult.tiles[1].left - baseResult.tiles[0].left), 12);
		CHECK_EQUAL(wideResult.tiles[4].top - wideResult.tiles[0].top -
			(baseResult.tiles[4].top - baseResult.tiles[0].top), 12);

		LayoutInput listWide = BaseInput(LayoutMode::Standard, 3);
		listWide.spacingPx = 10;
		const LayoutResult listWideResult = ComputeLayout(listWide);
		CHECK(listWideResult.contentSize.cy >
			ComputeLayout(BaseInput(LayoutMode::Standard, 3)).contentSize.cy);

		LayoutInput listTight = BaseInput(LayoutMode::Standard, 3);
		listTight.spacingPx = -6;
		const LayoutResult tightResult = ComputeLayout(listTight);
		CHECK(tightResult.contentSize.cy <
			ComputeLayout(BaseInput(LayoutMode::Standard, 3)).contentSize.cy);
	}

	// Easing and interpolation clamp to [0, 1].
	CHECK(std::abs(EaseOutCubic(0.0) - 0.0) < 1e-9);
	CHECK(std::abs(EaseOutCubic(1.0) - 1.0) < 1e-9);
	CHECK(std::abs(EaseOutCubic(0.5) - 0.875) < 1e-9);
	CHECK(std::abs(EaseOutCubic(-1.0) - 0.0) < 1e-9);
	CHECK(std::abs(EaseOutCubic(2.0) - 1.0) < 1e-9);

	const POINT mid = LerpPoint(POINT{ 0, 0 }, POINT{ 100, 200 }, 0.5);
	CHECK_EQUAL(mid.x, 50);
	CHECK_EQUAL(mid.y, 100);
	CHECK_EQUAL(LerpPoint(POINT{ 0, 0 }, POINT{ 100, 200 }, 5.0).x, 100);
}
