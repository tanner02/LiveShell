// SPDX-License-Identifier: GPL-3.0-only
#include "../src/liveshell_homography2d.hpp"

#include <cassert>
#include <limits>

using namespace liveshell_homography2d;

namespace {
bool near(double a, double b)
{
    return std::abs(a - b) <= 1e-10 * std::max({1.0, std::abs(a), std::abs(b)});
}

void expectPoint(const Matrix& inverse, const Point& point, double u, double v)
{
    const auto result = transform(inverse, point[0], point[1]);
    assert(result[2] != 0);
    assert(near(result[0] / result[2], u));
    assert(near(result[1] / result[2], v));
}

void checkCorners(const std::array<Point, 4>& points)
{
    Matrix inverse;
    assert(inverseQuad(points, inverse));
    expectPoint(inverse, points[0], 0, 0);
    expectPoint(inverse, points[1], 1, 0);
    expectPoint(inverse, points[2], 1, 1);
    expectPoint(inverse, points[3], 0, 1);
}

void rejects(const std::array<Point, 4>& points)
{
    Matrix sentinel;
    sentinel.values = {2, 3, 5, 7, 11, 13, 17, 19, 23};
    const auto before = sentinel.values;
    assert(!inverseQuad(points, sentinel));
    assert(sentinel.values == before);
}
} // namespace

int main()
{
    const std::array<Point, 4> square{{{0, 0}, {1, 0}, {1, 1}, {0, 1}}};
    checkCorners(square);
    Matrix inverse;
    assert(inverseQuad(square, inverse));
    assert(inverse.values == Matrix{}.values);
    const auto raw = transform(Matrix{{2, 3, 4, 5, 6, 7, 8, 9, 10}}, 2, 3);
    assert((raw == std::array<double, 3>{17, 35, 53}));

    // Translation, shear, and a reflection all retain affine denominator 1.
    const std::array<Point, 4> affine{{{7, -4}, {5, -3}, {8, 2}, {10, 1}}};
    checkCorners(affine);
    assert(inverseQuad(affine, inverse));
    expectPoint(inverse, {7 - 2 * .3 + 3 * .7, -4 + .3 + 5 * .7}, .3, .7);
    assert(near(transform(inverse, 2, 3)[2], 1));

    // Forward H = [2,0,0; 0,2,0; 0,1,1].
    const std::array<Point, 4> trapezoid{{{0, 0}, {2, 0}, {1, 1}, {0, 1}}};
    checkCorners(trapezoid);
    assert(inverseQuad(trapezoid, inverse));
    for (double u : {.1, .4, .9})
        for (double v : {.2, .5, .8})
            expectPoint(inverse, {2 * u / (v + 1), 2 * v / (v + 1)}, u, v);

    // Forward H = [1,0,0; 0,1,0; -2,0,1] crosses infinity.
    const std::array<Point, 4> crossing{{{0, 0}, {-1, 0}, {-1, -1}, {0, 1}}};
    checkCorners(crossing);
    assert(inverseQuad(crossing, inverse));
    expectPoint(inverse, {-1.5, -.5}, .75, .25);
    assert(near(transform(inverse, -1.5, -.5)[2], -2));
    assert(near(transform(inverse, -.5, 0)[2], 0));

    // det==0 even though the first three points define a valid affine map.
    const std::array<Point, 4> fallback{{{0, 0}, {1, 0}, {1, 1}, {1, 2}}};
    assert(inverseQuad(fallback, inverse));
    assert(inverse.values == Matrix{}.values);

    rejects({{{0, 0}, {1, 0}, {2, 0}, {3, 0}}});
    rejects({{{0, 0}, {1, 1}, {2, 2 + 1e-14}, {1, 1 + 1e-14}}});
    auto invalid = square;
    invalid[0][0] = std::numeric_limits<double>::quiet_NaN();
    rejects(invalid);
    invalid = square;
    invalid[2][1] = std::numeric_limits<double>::infinity();
    rejects(invalid);
    invalid = square;
    invalid[3][1] = 1e9 + 1;
    rejects(invalid);
    // A resolvable row pivot can still produce an unbounded inverse.
    rejects({{{0, 0}, {1e-19, 0}, {1e-19, 1e-19}, {0, 1e-19}}});
}
