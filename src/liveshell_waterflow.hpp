// Stock planar waterflow shader math. GPL-3.0.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

namespace liveshell_waterflow {

struct Params {
    double speed = 1;
    double strength = 1;
    double phaseScale = 2;
    double feather = .4;
    bool linearBlend = false;

    bool operator==(const Params& other) const {
        return speed == other.speed && strength == other.strength &&
               phaseScale == other.phaseScale && feather == other.feather &&
               linearBlend == other.linearBlend;
    }
};

inline bool prepare(const Params& params) noexcept {
    return std::isfinite(params.speed) && std::abs(params.speed) <= 1e9 &&
           std::isfinite(params.strength) && std::abs(params.strength) <= 1e9 &&
           params.phaseScale >= 0 && params.phaseScale <= 1e9 &&
           params.feather >= .1 && params.feather <= .5;
}

struct Frame {
    std::array<double, 4> cycles{};
    std::array<double, 2> blend{};
};

inline double smoothstep(double low, double high, double value) noexcept {
    const double t = std::clamp((value - low) / (high - low), 0.0, 1.0);
    return t * t * (3 - 2 * t);
}

inline Frame frame(const Params& params, double seconds) noexcept {
    long double phase = 0;
    if (std::isfinite(seconds) && params.speed != 0) {
        const long double rate = params.speed;
        const long double product = static_cast<long double>(seconds) * rate;
        phase = std::isfinite(product)
            ? std::fmod(product, 1.L)
            : std::fmod(std::fmod(static_cast<long double>(seconds), 1.L / std::abs(rate)) * rate, 1.L);
    }
    const auto centeredCycle = [phase](long double offset) {
        const long double value = phase + offset;
        return static_cast<double>(value - std::floor(value) - .5L);
    };
    Frame result;
    // Reduce time before adding the offsets so the two phase pairs stay distinct.
    result.cycles = {centeredCycle(0), centeredCycle(.5L), centeredCycle(.25L), centeredCycle(.75L)};
    result.blend = {2 * std::abs(result.cycles[0]), 2 * std::abs(result.cycles[2])};
    // Older packaged assets use the linear triangle directly, while the stock
    // graph transforms both weights with the authored feather setting.
    if (!params.linearBlend) {
        for (double& weight : result.blend)
            weight = smoothstep(.5 - params.feather, .5 + params.feather, weight);
    }
    return result;
}

// The caller supplies the flow map's RG and the phase map's R at their own UVs.
// Source sampling and render-target quantization follow the surrounding effect chain.
template<class SampleSource>
std::array<double, 4> sample(const Params& params, const Frame& clock, double u, double v,
                             double flowRed, double flowGreen, double phaseRed, SampleSource&& source) {
    const double flowX = (flowRed - .498) * 2;
    const double flowY = (flowGreen - .498) * 2;
    if ((flowX == 0 && flowY == 0) || params.strength == 0) return source(u, v);

    const double stepX = flowX * params.strength * .1;
    const double stepY = flowY * params.strength * .1;
    const auto displaced = [&](double cycle) { return source(u + stepX * cycle, v + stepY * cycle); };
    const auto center = source(u, v);
    const auto first = displaced(clock.cycles[0]);
    const auto second = displaced(clock.cycles[1]);
    const auto third = displaced(clock.cycles[2]);
    const auto fourth = displaced(clock.cycles[3]);
    const double phaseBlend = smoothstep(.2, .8, phaseRed);
    const double flowAmount = std::hypot(flowX, flowY);
    const auto mix = [](double a, double b, double t) { return a + (b - a) * t; };
    std::array<double, 4> result;
    for (std::size_t channel = 0; channel < result.size(); ++channel) {
        const double pair1 = mix(first[channel], second[channel], clock.blend[0]);
        const double pair2 = mix(third[channel], fourth[channel], clock.blend[1]);
        // The stock shader allows RG diagonals to extrapolate before quantization.
        result[channel] = mix(center[channel], mix(pair1, pair2, phaseBlend), flowAmount);
    }
    return result;
}

} // namespace liveshell_waterflow
