/*
vMix Multiview Dock for OBS Studio
Copyright (C) 2026 Game Evo

This program is free software; you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation; either version 2 of the License, or
(at your option) any later version.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License along
with this program. If not, see <https://www.gnu.org/licenses/>
*/

#pragma once

#include <algorithm>
#include <cmath>

// Pure grid maths, no Qt or OBS types, so tests/layout-test.cpp can check it alone.
// All values are logical (DPI independent) pixels.

struct TileLayout {
	int cols = 0;
	int rows = 0;
	double tileW = 0.0;
	double videoH = 0.0;   // height of the picture
	double tileH = 0.0;    // picture plus the name bar
	double offsetX = 0.0;  // left edge of the first tile
	double offsetY = 0.0;  // top edge of the first tile
	double contentH = 0.0; // full height, larger than the view when it has to scroll
};

struct TileLayoutParams {
	int count = 0;
	double viewW = 0.0;
	double viewH = 0.0;
	double aspect = 16.0 / 9.0;
	double labelH = 20.0;
	double gap = 6.0;
	double minTileW = 128.0;
	// Width the scroll bar will take once it appears. Counting it in advance gives the scrolling grid the same
	// layout with and without the bar, so the bar cannot flicker on and off.
	double scrollBarW = 0.0;
};

// Picks the column count that gives the biggest tiles with every scene on screen. When that would make tiles narrower
// than minTileW, it keeps them readable instead and lets the grid scroll.
inline TileLayout computeTileLayout(const TileLayoutParams &p)
{
	TileLayout best;
	if (p.count <= 0 || p.viewW <= 2 * p.gap || p.viewH <= 2 * p.gap || p.aspect <= 0.0)
		return best;

	auto finish = [&p](TileLayout &l) {
		l.videoH = l.tileW / p.aspect;
		l.tileH = l.videoH + p.labelH;
		l.contentH = l.rows * l.tileH + (l.rows + 1) * p.gap;
		const double usedW = l.cols * l.tileW + (l.cols - 1) * p.gap;
		l.offsetX = std::max(p.gap, (p.viewW - usedW) / 2.0);
		l.offsetY = std::max(p.gap, (p.viewH - l.contentH) / 2.0 + p.gap);
	};

	for (int cols = 1; cols <= p.count; cols++) {
		const int rows = (p.count + cols - 1) / cols;
		const double byWidth = (p.viewW - (cols + 1) * p.gap) / cols;
		const double cellH = (p.viewH - (rows + 1) * p.gap) / rows;
		const double byHeight = (cellH - p.labelH) * p.aspect;
		const double w = std::min(byWidth, byHeight);
		if (w > best.tileW) {
			best.cols = cols;
			best.rows = rows;
			best.tileW = w;
		}
	}

	const double scrollW = p.viewW - p.scrollBarW;
	const double wanted = p.aspect >= 1.0 ? p.minTileW : std::max(p.minTileW * p.aspect, p.minTileW * 0.6);
	const double floorW = std::max(1.0, std::min(wanted, scrollW - 2 * p.gap));
	if (best.tileW < floorW) {
		const int fit = static_cast<int>(std::floor((scrollW - p.gap) / (floorW + p.gap)));
		best.cols = std::clamp(fit, 1, p.count);
		best.rows = (p.count + best.cols - 1) / best.cols;
		// Fewer scenes than columns: do not blow a tile up past what the height can show.
		const double byWidth = (scrollW - (best.cols + 1) * p.gap) / best.cols;
		best.tileW = best.cols == p.count ? floorW : std::max(floorW, byWidth);
	}

	finish(best);
	return best;
}
