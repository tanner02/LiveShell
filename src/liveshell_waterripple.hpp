// CPU reference math for a normalized Water Ripple stage. GPL-3.0.
#pragma once

#include "liveshell_homography2d.hpp"

namespace liveshell_waterripple {
using Point = liveshell_homography2d::Point;
using Color = std::array<double, 4>;

struct Params {
    double animationSpeed = .15, scale = 1, scrollSpeed = 0, direction = 0, ratio = 1, strength = .1;
    bool reverseScroll = false, specular = false, perspective = false;
    double specularPower = 1, specularStrength = 1;
    std::array<double, 3> specularColor{1, 1, 1};
    std::array<Point, 4> points{{{0, 0}, {1, 0}, {1, 1}, {0, 1}}};

    bool operator==(const Params& p) const noexcept {
        return animationSpeed == p.animationSpeed && scale == p.scale && scrollSpeed == p.scrollSpeed &&
               direction == p.direction && ratio == p.ratio && strength == p.strength &&
               reverseScroll == p.reverseScroll && specular == p.specular && perspective == p.perspective &&
               specularPower == p.specularPower && specularStrength == p.specularStrength &&
               specularColor == p.specularColor && points == p.points;
    }
};

inline bool prepare(const Params& p, liveshell_homography2d::Matrix& inverse) noexcept {
    for (double value : {p.animationSpeed, p.scale, p.scrollSpeed, p.direction, p.ratio, p.strength,
                         p.specularPower, p.specularStrength, p.specularColor[0], p.specularColor[1],
                         p.specularColor[2]})
        if (!std::isfinite(value)) return false;
    if (std::abs(p.animationSpeed) > 16 || p.scale < 0 || p.scale > 64 ||
        std::abs(p.scrollSpeed) > 16 || std::abs(p.direction) > 1e6 || p.ratio < 0 || p.ratio > 64 ||
        std::abs(p.strength) > 16 || p.specularPower < 0 || p.specularPower > 100 ||
        p.specularStrength < 0 || p.specularStrength > 16)
        return false;
    for (double value : p.specularColor)
        if (value < 0 || value > 1) return false;
    for (const auto& point : p.points)
        for (double coordinate : point)
            if (!std::isfinite(coordinate) || std::abs(coordinate) > 1e9) return false;
    inverse = {};
    return !p.perspective || liveshell_homography2d::inverseQuad(p.points, inverse);
}

inline double wrap_time(double seconds, double rate) noexcept {
    if (rate == 0) return 0;
    const long double phase = static_cast<long double>(seconds) * rate;
    if (std::isfinite(phase)) return static_cast<double>(std::remainder(phase, 1.L));
    return std::remainder(std::remainder(seconds, 1. / std::abs(rate)) * rate, 1.);
}

struct Frame {
    Point scale, first, second;
};

inline Frame frame(const Params& p, int width, int height, double seconds) noexcept {
    const Point scale{p.scale * width / height, p.scale * p.ratio};
    const double intrinsic = p.animationSpeed * p.animationSpeed;
    const double scroll = p.scrollSpeed * p.scrollSpeed * (p.reverseScroll ? -1. : 1.);
    const Point drift{-std::sin(p.direction) * scroll, std::cos(p.direction) * scroll};
    return {scale,
            {wrap_time(seconds, (drift[0] + intrinsic) * scale[0]),
             wrap_time(seconds, (drift[1] + intrinsic) * scale[1])},
            {wrap_time(seconds, (drift[0] - intrinsic) * scale[0]),
             wrap_time(seconds, (drift[1] - intrinsic) * scale[1])}};
}

template<class SampleNormal, class SampleSource>
Color sample(const Params& p, const Frame& f, const liveshell_homography2d::Matrix& inverse,
             double u, double v, double mask, SampleNormal&& normal, SampleSource&& source) {
    Point uv{u, v};
    if (p.perspective) {
        const auto projected = liveshell_homography2d::transform(inverse, u, v);
        if (projected[2] == 0) return source(u, v);
        uv = {projected[0] / projected[2], projected[1] / projected[2]};
        if (projected[2] < 0) mask = 0;
    }
    if (!p.specular && (mask == 0 || p.strength == 0)) return source(u, v);
    const Point scaled{uv[0] * f.scale[0], uv[1] * f.scale[1]};
    if (!std::isfinite(scaled[0]) || !std::isfinite(scaled[1])) return source(u, v);
    const auto a = normal(scaled[0] + f.first[0], scaled[1] + f.first[1]);
    const auto b = normal(scaled[0] * 1.333 + f.second[0], scaled[1] * 1.333 + f.second[1]);
    const double nx = 2 * (a[0] + b[0] - 1), ny = 2 * (a[1] + b[1] - 1), nz = 2 * a[2] - 1;
    const double length = std::hypot(nx, ny, nz);
    const Point direction = length > 0 ? Point{nx / length, ny / length} : Point{0, 0};
    const double amplitude = p.strength * p.strength * mask;
    auto color = source(u + direction[0] * amplitude, v + direction[1] * amplitude);
    if (p.specular) {
        const double dx = .5 - u, dy = -v, distance = std::hypot(dx, dy);
        if (distance > 0) {
            const double facing = std::max(0., (direction[0] * dx + direction[1] * dy) / distance);
            const double light = facing * std::max(0., -dy / distance);
            const double highlight = std::pow(light, p.specularPower) * p.specularStrength * color[3];
            for (std::size_t i = 0; i < 3; ++i) color[i] += highlight * p.specularColor[i];
        }
    }
    return color;
}
}
