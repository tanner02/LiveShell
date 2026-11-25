// Normalized parameters for the five-pass 2D Shine and God Rays shaders. GPL-3.0.
#pragma once

#include <array>
#include <cmath>
#include <optional>

namespace liveshell_shine {

inline constexpr double turn = 6.283185307179586476925;
inline int half(int extent) { return (extent + 1) / 2; }

struct GodRays {
    std::array<double, 2> center{.5, .5};
    bool directional = false;
    double noiseSmoothness = .2;
};

struct Params {
    double threshold = .5, noiseAmount = .4, noiseScale = 3, noiseSpeed = .15;
    double length = .1, intensity = 1, direction = 0, speed = 0;
    std::array<double, 3> color{1, 1, 1};
    std::array<double, 2> blurScale{1, 1};
    std::array<int, 2> kernels{0, 0};
    int edges = 4, samples = 1;
    std::optional<GodRays> godRays;
};

inline bool valid(const Params& p) {
    const auto bounded = [](double value, double low, double high) {
        return value >= low && value <= high;
    };
    if (!bounded(p.threshold, 0, 1) || !bounded(p.noiseAmount, 0, 1) ||
        !bounded(p.noiseScale, 0, 10) || !bounded(p.noiseSpeed, -1, 1) ||
        !bounded(p.length, 0, 1) || !bounded(p.intensity, 0, 2) ||
        !bounded(p.direction, -64, 64) || !bounded(p.speed, -1, 1) ||
        p.edges < 2 || p.edges > 5 || p.samples < 0 || p.samples > 4)
        return false;
    for (const auto channel : p.color) if (!bounded(channel, 0, 1)) return false;
    for (int axis = 0; axis < 2; ++axis)
        if (!bounded(p.blurScale[axis], .01, 2) || p.kernels[axis] < 0 || p.kernels[axis] > 2)
            return false;
    if (p.godRays && (p.edges != 2 || p.samples < 3 || p.speed != 0 ||
        !bounded(p.godRays->center[0], 0, 1) ||
        !bounded(p.godRays->center[1], 0, 1) ||
        !bounded(p.godRays->noiseSmoothness, .01, .5)))
        return false;
    return true;
}

struct BackdropTransform {
    // Map layer UV into the earlier composition's UV. Both use top-left row zero.
    std::array<double, 3> u{1, 0, 0}, v{0, 1, 0};
};

inline bool valid(const BackdropTransform& t) {
    for (const auto& row : {t.u, t.v})
        for (const auto value : row)
            if (!std::isfinite(value) || std::abs(value) > 1e6) return false;
    return true;
}

struct Frame {
    std::array<std::array<double, 2>, 5> offsets{};
    double noiseScroll = 0;
    int taps = 0;
};

inline Frame frame(const Params& p, int halfWidth, int halfHeight, double seconds) {
    constexpr std::array<int, 5> tapCounts{4, 8, 15, 30, 50};
    const double rotation = std::remainder(seconds * p.speed + p.direction, turn);
    const double aspect = p.godRays ? 1. : double(halfWidth) / halfHeight;
    const auto offset = [&](double angle) {
        return std::array<double, 2>{
            -.5 * p.length * std::sin(angle), .5 * p.length * std::cos(angle) * aspect
        };
    };
    Frame result;
    result.offsets[0] = offset(rotation);
    if (p.edges % 2 == 0) {
        result.offsets[1] = offset(rotation + turn / 2);
        if (p.edges == 4) {
            result.offsets[2] = offset(rotation + turn / 4);
            result.offsets[3] = offset(rotation + turn * .75);
        }
    } else {
        for (int i = 1; i < p.edges; ++i)
            result.offsets[i] = offset(rotation + turn * i * (p.edges == 3 ? .3333 : .2));
    }
    result.taps = tapCounts[std::size_t(p.samples)];
    // The first lookup moves by one scroll unit, and the second by half a
    // scroll unit. Two full repeat periods preserve both tiled coordinates.
    result.noiseScroll = std::remainder(seconds * p.noiseSpeed * p.noiseScale, 2.);
    return result;
}

} // namespace liveshell_shine
