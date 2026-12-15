#include "pch.h"
#include "LayoutEngine.h"

#include <algorithm>
#include <cmath>

namespace
{
constexpr int kOuterPaddingPx = 8;
constexpr int kWindowMarginPx = 8;

int ClampInt(int value, int low, int high)
{
	return std::max(low, std::min(value, high));
}

int ComputeColumns(int count)
{
	if (count <= 0)
	{
		return 1;
	}
	return std::max(1, static_cast<int>(std::ceil(std::sqrt(static_cast<double>(count)))));
}

std::vector<RECT> BuildRelativeTiles(const LayoutInput& input, const TileMetrics& metrics, int& columns)
{
	std::vector<RECT> tiles;
	columns = 1;
	if (input.count <= 0)
	{
		return tiles;
	}

	const int tileW = metrics.tileWidthPx;
	const int tileH = metrics.tileHeightPx;
	const int gapX = metrics.gapXPx;
	const int gapY = metrics.gapYPx;

	if (input.mode == LayoutMode::Standard)
	{
		// Tiles are anchored with their top-left corner at the anchor
		// point: the popup grows down/right from the click point,
		// like a regular menu.
		for (int i = 0; i < input.count; ++i)
		{
			RECT rc{};
			rc.left = 0;
			rc.top = i * (tileH + gapY);
			rc.right = rc.left + tileW;
			rc.bottom = rc.top + tileH;
			tiles.push_back(rc);
		}
		return tiles;
	}

	// Grid (Columns): ceil(sqrt(n)) columns, filled row by row.
	// The inter-tile gap is uniform on both axes.
	columns = ComputeColumns(input.count);
	for (int i = 0; i < input.count; ++i)
	{
		const int col = i % columns;
		const int row = i / columns;
		RECT rc{};
		rc.left = col * (tileW + gapX);
		rc.top = row * (tileH + gapY);
		rc.right = rc.left + tileW;
		rc.bottom = rc.top + tileH;
		tiles.push_back(rc);
	}
	return tiles;
}
} // namespace

TileMetrics GetTileMetrics(int effectiveIconSizePx, LayoutMode layout, int standardWidthPx, bool showLabels, int spacingPx)
{
	TileMetrics metrics;
	metrics.iconSizePx = ClampInt(effectiveIconSizePx, 16, 256);
	metrics.showLabels = showLabels;

	// Positive spacing becomes a uniform inter-tile gap; negative
	// spacing instead shrinks the in-tile padding (half the delta
	// per side), keeping 0 exactly the historical layout.
	const int gap = std::max(0, spacingPx);
	metrics.gapXPx = gap;
	metrics.gapYPx = gap;
	const int paddingDelta = spacingPx < 0 ? spacingPx / 2 : 0;
	metrics.paddingPx = std::max(2, metrics.iconSizePx / 6 + paddingDelta);
	if (metrics.paddingPx < 6 && spacingPx >= 0)
	{
		metrics.paddingPx = 6;
	}

	if (layout == LayoutMode::Standard)
	{
		metrics.isList = true;
		if (!showLabels)
		{
			metrics.tileWidthPx = metrics.iconSizePx + 2 * metrics.paddingPx;
			metrics.tileHeightPx = metrics.tileWidthPx;
			metrics.labelHeightPx = 0;
			return metrics;
		}
		metrics.tileWidthPx = std::max(metrics.iconSizePx + 64, standardWidthPx);
		metrics.tileHeightPx = metrics.iconSizePx +
			std::max(2, 10 + (spacingPx < 0 ? spacingPx : 0));
		metrics.labelHeightPx = 0;
		return metrics;
	}

	if (!showLabels)
	{
		metrics.tileWidthPx = metrics.iconSizePx + 2 * metrics.paddingPx;
		metrics.tileHeightPx = metrics.tileWidthPx;
		metrics.labelHeightPx = 0;
		return metrics;
	}

	metrics.labelHeightPx = ClampInt(metrics.iconSizePx / 2, 30, 42);
	int minimumTileWidth = metrics.iconSizePx <= 32 ? 84 :
		(metrics.iconSizePx <= 64 ? 96 : 112);
	if (spacingPx < 0)
	{
		minimumTileWidth = std::max(metrics.iconSizePx + 2 * metrics.paddingPx,
			minimumTileWidth + spacingPx);
	}
	metrics.tileWidthPx = std::max(metrics.iconSizePx + 2 * metrics.paddingPx, minimumTileWidth);
	metrics.tileHeightPx = metrics.paddingPx + metrics.iconSizePx + 4 + metrics.labelHeightPx + metrics.paddingPx;
	return metrics;
}

LayoutResult ComputeLayout(const LayoutInput& input)
{
	LayoutResult result;
	const TileMetrics metrics = GetTileMetrics(input.effectiveIconSizePx, input.mode, input.standardWidthPx, input.showLabels, input.spacingPx);

	int columns = 1;
	std::vector<RECT> relativeTiles = BuildRelativeTiles(input, metrics, columns);
	result.columns = columns;

	RECT bbox{ 0, 0, 0, 0 };
	if (!relativeTiles.empty())
	{
		bbox = relativeTiles.front();
		for (const RECT& rc : relativeTiles)
		{
			bbox.left = std::min(bbox.left, rc.left);
			bbox.top = std::min(bbox.top, rc.top);
			bbox.right = std::max(bbox.right, rc.right);
			bbox.bottom = std::max(bbox.bottom, rc.bottom);
		}
	}

	const int contentWidth = (bbox.right - bbox.left) + 2 * kOuterPaddingPx;
	const int contentHeight = (bbox.bottom - bbox.top) + 2 * kOuterPaddingPx;
	result.contentSize = SIZE{ contentWidth, contentHeight };

	result.contentOriginScreen = POINT{
		input.anchorScreen.x + bbox.left - kOuterPaddingPx,
		input.anchorScreen.y + bbox.top - kOuterPaddingPx
	};

	result.tiles.reserve(relativeTiles.size());
	for (const RECT& rc : relativeTiles)
	{
		RECT shifted = rc;
		shifted.left += kOuterPaddingPx - bbox.left;
		shifted.right += kOuterPaddingPx - bbox.left;
		shifted.top += kOuterPaddingPx - bbox.top;
		shifted.bottom += kOuterPaddingPx - bbox.top;
		result.tiles.push_back(shifted);
	}

	const int workWidth = std::max(0, static_cast<int>(input.workArea.right - input.workArea.left));
	const int workHeight = std::max(0, static_cast<int>(input.workArea.bottom - input.workArea.top));
	const int availableWidth = std::max(1, workWidth - 2 * kWindowMarginPx);
	const int availableHeight = std::max(1, workHeight - 2 * kWindowMarginPx);

	// Both remaining layouts (list and grid) scroll vertically.
	result.scrollable = contentHeight > availableHeight;

	const int windowWidth = std::min(contentWidth, availableWidth);
	const int windowHeight = std::min(contentHeight, availableHeight);
	result.windowSize = SIZE{ windowWidth, windowHeight };
	result.maxScrollYPx = result.scrollable ? std::max(0, contentHeight - windowHeight) : 0;

	int originX = result.contentOriginScreen.x;
	int originY = result.contentOriginScreen.y;
	if (input.mode == LayoutMode::Columns)
	{
		// Grid placement relative to the clicked desktop icon:
		// near the left/right screen edge the window unfolds
		// right/left from the icon and is centered vertically on
		// it; near the top/bottom edge it unfolds down/up and is
		// centered horizontally; in a corner this degenerates to
		// a diagonal unfold from the corner toward the opposite
		// side. In the middle the window is centered on the icon.
		// The clamp below still guarantees the window fits.
		const bool nearLeft = input.anchorScreen.x - input.workArea.left < windowWidth / 2;
		const bool nearRight = input.workArea.right - input.anchorScreen.x < windowWidth / 2;
		const bool nearTop = input.anchorScreen.y - input.workArea.top < windowHeight / 2;
		const bool nearBottom = input.workArea.bottom - input.anchorScreen.y < windowHeight / 2;

		originX = nearLeft && !nearRight
			? input.anchorScreen.x - kOuterPaddingPx
			: nearRight && !nearLeft
				? input.anchorScreen.x + kOuterPaddingPx - windowWidth
				: input.anchorScreen.x - windowWidth / 2;
		originY = nearTop && !nearBottom
			? input.anchorScreen.y - kOuterPaddingPx
			: nearBottom && !nearTop
				? input.anchorScreen.y + kOuterPaddingPx - windowHeight
				: input.anchorScreen.y - windowHeight / 2;
	}
	if (windowWidth >= availableWidth)
	{
		originX = input.workArea.left + kWindowMarginPx;
	}
	else
	{
		originX = ClampInt(originX,
			input.workArea.left + kWindowMarginPx,
			input.workArea.right - kWindowMarginPx - windowWidth);
	}
	if (windowHeight >= availableHeight)
	{
		originY = input.workArea.top + kWindowMarginPx;
	}
	else
	{
		originY = ClampInt(originY,
			input.workArea.top + kWindowMarginPx,
			input.workArea.bottom - kWindowMarginPx - windowHeight);
	}
	result.windowOriginScreen = POINT{ originX, originY };

	// When the whole content fits the work area, translate the
	// layout itself by the clamping shift instead of cutting it
	// off. (Scrollable layouts keep their content origin on the
	// vertical axis; scrolling handles the overflow there.)
	if (contentWidth <= availableWidth)
	{
		result.contentOriginScreen.x = originX;
	}
	if (!result.scrollable && contentHeight <= availableHeight)
	{
		result.contentOriginScreen.y = originY;
	}
	if (input.mode == LayoutMode::Columns && result.scrollable)
	{
		// Scrollable grid starts at the top of its content (the
		// centered/unfolded origin above would otherwise cut off
		// the first rows above the window).
		result.contentOriginScreen.y = originY;
	}

	return result;
}

double EaseOutCubic(double t)
{
	t = std::max(0.0, std::min(1.0, t));
	const double inverse = 1.0 - t;
	return 1.0 - inverse * inverse * inverse;
}

POINT LerpPoint(POINT from, POINT to, double t)
{
	const double clamped = std::max(0.0, std::min(1.0, t));
	return POINT{
		static_cast<int>(std::lround(static_cast<double>(from.x) + (static_cast<double>(to.x - from.x) * clamped))),
		static_cast<int>(std::lround(static_cast<double>(from.y) + (static_cast<double>(to.y - from.y) * clamped)))
	};
}
