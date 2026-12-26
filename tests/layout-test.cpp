// Stand-alone check of the grid maths: g++ -std=c++17 -Isrc tests/layout-test.cpp && ./a.out
#include "tile-layout.hpp"

#include <cstdio>

static int failed = 0;

static void check(bool ok, const char *what, const TileLayoutParams &p)
{
	if (ok)
		return;
	failed++;
	std::printf("FAIL %s: count=%d view=%.0fx%.0f aspect=%.3f reserve=%.0f\n", what, p.count, p.viewW, p.viewH,
		    p.aspect, p.scrollBarW);
}

int main()
{
	const double aspects[] = {16.0 / 9.0, 4.0 / 3.0, 1.0, 9.0 / 16.0, 32.0 / 9.0};
	int cases = 0;
	for (double aspect : aspects) {
		for (int count = 0; count <= 60; count++) {
			for (int w = 1; w <= 2600; w += 37) {
				for (int h = 1; h <= 1000; h += 43) {
					cases++;
					TileLayoutParams p;
					p.count = count;
					p.viewW = w;
					p.viewH = h;
					p.aspect = aspect;
					p.scrollBarW = 14;
					const TileLayout l = computeTileLayout(p);
					if (l.cols == 0)
						continue;
					check(l.cols * l.rows >= count, "every scene has a cell", p);
					check(l.tileW > 0 && l.videoH > 0, "tiles have a size", p);
					if (w > 60)
						check(l.offsetX + l.cols * l.tileW + (l.cols - 1) * p.gap <= w + 0.01,
						      "fits the width", p);

					// The scroll bar must settle: whatever it is now, following the layout's
					// answer twice has to give the same answer.
					bool bar = l.contentH > h + 0.01;
					int flips = 0;
					for (int i = 0; i < 6; i++) {
						TileLayoutParams q = p;
						q.viewW = bar ? w - 14 : w;
						q.scrollBarW = bar ? 0 : 14;
						const bool next = computeTileLayout(q).contentH > h + 0.01;
						flips += next != bar;
						bar = next;
					}
					check(flips <= 1, "scroll bar settles", p);
				}
			}
		}
	}
	std::printf("%d cases, %d failed\n", cases, failed);
	return failed ? 1 : 0;
}
