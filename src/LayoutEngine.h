#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <windows.h>
#include <vector>

#include "AppSettings.h"

struct TileMetrics
{
	int iconSizePx = 48;
	int tileWidthPx = 96;
	int tileHeightPx = 96;
	int paddingPx = 8;
	int labelHeightPx = 28;
	// Extra gap between neighbouring tiles (0 = standard spacing).
	// Positive spacing widens the gaps; negative spacing instead
	// shrinks the in-tile padding (see GetTileMetrics).
	int gapXPx = 0;
	int gapYPx = 0;
	bool isList = false;
	bool showLabels = true;
};

// Metrics for the effective (already resolved) icon size. For the
// standard layout the width is supplied by the caller through
// LayoutInput::standardWidthPx because it depends on label text
// (ignored when labels are hidden). When showLabels is false tiles
// are square icon-only cells sized to the icon plus padding.
// spacingPx shifts the inter-icon distance from the standard: 0 is
// the historical layout, positive adds a uniform gap between tiles
// (both axes in the grid), negative shrinks in-tile padding.
TileMetrics GetTileMetrics(int effectiveIconSizePx, LayoutMode layout, int standardWidthPx = 320, bool showLabels = true, int spacingPx = 0);

struct LayoutInput
{
	int count = 0;
	int effectiveIconSizePx = 48;
	LayoutMode mode = LayoutMode::Standard;
	int standardWidthPx = 320;
	bool showLabels = true;
	int spacingPx = 0;
	POINT anchorScreen = {};
	RECT workArea = {};
};

struct LayoutResult
{
	// Tile rectangles in content coordinates: (0, 0) is the top-left
	// corner of the (possibly scrollable) content bounding box,
	// including the outer padding. Not yet shifted by the work-area
	// clamping and not yet scrolled.
	std::vector<RECT> tiles;
	SIZE contentSize = {};
	// Screen position of the content origin (0, 0) before clamping.
	POINT contentOriginScreen = {};
	// Screen position/size of the actual popup window.
	POINT windowOriginScreen = {};
	SIZE windowSize = {};
	bool scrollable = false;
	int maxScrollYPx = 0;
	int columns = 1;
};

LayoutResult ComputeLayout(const LayoutInput& input);

double EaseOutCubic(double t);
POINT LerpPoint(POINT from, POINT to, double t);
