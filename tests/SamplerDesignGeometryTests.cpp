// SPDX-License-Identifier: GPL-3.0-or-later
#include "../SamplerDesignGeometry.h"
#include <iostream>

using namespace studio::sampler::designGeometry;
#define CHECK(x) do { if (!(x)) { std::cerr << "Failed at line " << __LINE__ << ": " #x "\n"; return 1; } } while (false)
int main()
{
    std::array selected { Rect{ 17, 23, 32, 24 }, Rect{ 64, 55, 40, 30 } };
    auto m = move(selected, {}, 4, 6);
    CHECK(m.dx == 7 && m.dy == 9);
    m = move(selected, {}, -2000, 2000, 960, 540, 8, -1);
    CHECK(m.dx == -17 && m.dy == 455);
    m = move(selected, {}, 1, -1, 960, 540, 0, -1);
    CHECK(m.dx == 1 && m.dy == -1);
    std::array singleton { Rect{ 100, 100, 60, 40 } };
    std::array sibling { Rect{ 210, 240, 40, 40 } };
    m = move(singleton, sibling, 48, 138);
    CHECK(m.dx == 50 && m.guideX == 210 && m.dy == 140 && m.guideY == 240);
    m = move(singleton, {}, 350, 150);
    CHECK(m.dx == 350 && m.guideX == 480 && m.dy == 150 && m.guideY == 270);
    m = move({}, sibling, 10, 10);
    CHECK(m.dx == 0 && m.dy == 0 && !m.guideX && !m.guideY);

    CHECK(alignLeft(selected) && selected[0].x == selected[1].x);
    CHECK(alignTop(selected) && selected[0].y == selected[1].y);
    CHECK(!alignTop(selected));
    std::array distributed { Rect{ 100, 8, 35, 20 }, Rect{ 20, 5, 20, 40 }, Rect{ 200, 3, 20, 30 } };
    CHECK(distributeHorizontally(distributed));
    CHECK(distributed[1].x == 20 && distributed[0].x == 102 && distributed[2].x == 200);
    CHECK(distributed[0].y == 8 && distributed[1].y == 5 && distributed[2].y == 3);
    CHECK(!distributeHorizontally(distributed));
    std::array overlapping { Rect{ 2, 0, 30, 20 }, Rect{ 4, 0, 30, 20 }, Rect{ 6, 0, 30, 20 } };
    CHECK(!distributeHorizontally(overlapping) && overlapping[1].x == 4);
    std::cout << "Sampler Design geometry checks passed.\n";
}
