// SPDX-License-Identifier: GPL-3.0-only
#ifndef LIVESHELL_HOMOGRAPHY2D_HPP
#define LIVESHELL_HOMOGRAPHY2D_HPP

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

namespace liveshell_homography2d {

using Point = std::array<double, 2>;

struct Matrix {
    std::array<double, 9> values{1, 0, 0, 0, 1, 0, 0, 0, 1};
};

namespace detail {
// Pivots must exceed 1e-12 of their original row's largest coefficient.
// This rejects numerically unresolved systems rather than amplifying their
// rounding error. Matrix coefficients are additionally bounded to 1e18.
constexpr double pivotTolerance = 1e-12;
constexpr double coefficientLimit = 1e18;

template <std::size_t N, std::size_t R>
inline bool eliminate(std::array<std::array<double, N + R>, N>& a) noexcept
{
    std::array<double, N> scales{};
    for (std::size_t row = 0; row < N; ++row) {
        for (std::size_t col = 0; col < N; ++col)
            scales[row] = std::max(scales[row], std::abs(a[row][col]));
        if (!std::isfinite(scales[row]) || scales[row] == 0)
            return false;
    }
    for (std::size_t col = 0; col < N; ++col) {
        std::size_t pivot = col;
        double ratio = 0;
        for (std::size_t row = col; row < N; ++row) {
            const double candidate = std::abs(a[row][col]) / scales[row];
            if (candidate > ratio) {
                ratio = candidate;
                pivot = row;
            }
        }
        if (!std::isfinite(ratio) || ratio <= pivotTolerance)
            return false;
        std::swap(a[pivot], a[col]);
        std::swap(scales[pivot], scales[col]);
        const double divisor = a[col][col];
        for (std::size_t j = 0; j < N + R; ++j) {
            a[col][j] /= divisor;
            if (!std::isfinite(a[col][j]))
                return false;
        }
        for (std::size_t row = 0; row < N; ++row) {
            if (row == col)
                continue;
            const double factor = a[row][col];
            for (std::size_t j = 0; j < N + R; ++j) {
                a[row][j] -= factor * a[col][j];
                if (!std::isfinite(a[row][j]))
                    return false;
            }
        }
    }
    return true;
}

inline bool bounded(const Matrix& matrix) noexcept
{
    for (double value : matrix.values)
        if (!std::isfinite(value) || std::abs(value) > coefficientLimit)
            return false;
    return true;
}
} // namespace detail

// Returns the inverse of the square-to-quad homography with forward H33=1.
// The inverse is deliberately not normalized: its denominator sign matters.
// Input coordinates are limited to +/-1e9; failure leaves out unchanged.
inline bool inverseQuad(const std::array<Point, 4>& points, Matrix& out) noexcept
{
    for (const Point& point : points)
        for (double value : point)
            if (!std::isfinite(value) || std::abs(value) > 1e9)
                return false;

    const Point a{points[1][0] - points[2][0], points[1][1] - points[2][1]};
    const Point b{points[3][0] - points[2][0], points[3][1] - points[2][1]};
    const Point delta{points[0][0] - points[1][0] + points[2][0] - points[3][0],
                      points[0][1] - points[1][1] + points[2][1] - points[3][1]};
    const double determinant = a[0] * b[1] - a[1] * b[0];
    Matrix forward;
    if (determinant == 0 || (delta[0] == 0 && delta[1] == 0)) {
        // Compatibility fallback intentionally uses the first three points.
        forward.values = {points[1][0] - points[0][0], points[2][0] - points[1][0], points[0][0],
                          points[1][1] - points[0][1], points[2][1] - points[1][1], points[0][1],
                          0, 0, 1};
    } else {
        // Requiring H(1,1) to reach p2 yields a*g + b*h = delta.
        std::array<std::array<double, 3>, 2> system{{
            {a[0], b[0], delta[0]}, {a[1], b[1], delta[1]}}};
        if (!detail::eliminate<2, 1>(system))
            return false;
        const double g = system[0][2];
        const double h = system[1][2];
        forward.values = {points[1][0] * (1 + g) - points[0][0],
                          points[3][0] * (1 + h) - points[0][0], points[0][0],
                          points[1][1] * (1 + g) - points[0][1],
                          points[3][1] * (1 + h) - points[0][1], points[0][1],
                          g, h, 1};
    }
    if (!detail::bounded(forward))
        return false;

    std::array<std::array<double, 6>, 3> augmented{};
    for (std::size_t row = 0; row < 3; ++row) {
        for (std::size_t col = 0; col < 3; ++col)
            augmented[row][col] = forward.values[row * 3 + col];
        augmented[row][row + 3] = 1;
    }
    if (!detail::eliminate<3, 3>(augmented))
        return false;
    Matrix candidate;
    for (std::size_t row = 0; row < 3; ++row)
        for (std::size_t col = 0; col < 3; ++col)
            candidate.values[row * 3 + col] = augmented[row][col + 3];
    if (!detail::bounded(candidate))
        return false;
    out = candidate;
    return true;
}

inline std::array<double, 3> transform(const Matrix& matrix, double u, double v) noexcept
{
    const auto& m = matrix.values;
    return {m[0] * u + m[1] * v + m[2],
            m[3] * u + m[4] * v + m[5],
            m[6] * u + m[7] * v + m[8]};
}

} // namespace liveshell_homography2d
#endif
