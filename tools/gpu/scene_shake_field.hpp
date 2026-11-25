// Static shake map coefficients sampled at source texel centers. GPL-3.0.
#pragma once

#include "../../src/liveshell_layers.hpp"

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <new>
#include <optional>
#include <unordered_map>
#include <utility>
#include <vector>

namespace liveshell_shake_field {

using Coefficient = std::array<float, 4>;
constexpr int max_dimension = 1024;
constexpr std::size_t max_phase_values = 65536;
static_assert(std::numeric_limits<float>::is_iec559 && sizeof(float) == 4 &&
              sizeof(Coefficient) == 16, "RGBA32F requires four consecutive binary32 values");
static_assert(max_phase_values <= (std::size_t{1} << std::numeric_limits<float>::digits),
              "Phase indices must be exact in RGBA32F");

namespace detail {
template<typename EncodePhase>
inline bool build(int width, int height, const liveshell_canvas::Canvas& flow,
                  const liveshell_canvas::Canvas* phase,
                  const std::array<double, 2>& flowUvScale, EncodePhase encodePhase,
                  std::unique_ptr<Coefficient[]>& out) {
    if (width <= 0 || height <= 0 || width > max_dimension || height > max_dimension) {
        return false;
    }
    if (!liveshell_layers::detail::valid(flow)) {
        return false;
    }
    if (phase && !liveshell_layers::detail::valid(*phase)) {
        return false;
    }
    if (!liveshell_layers::detail::finite(flowUvScale) ||
        flowUvScale[0] <= 0 || flowUvScale[1] <= 0) {
        return false;
    }

    const std::size_t count = std::size_t(width) * height;
    std::unique_ptr<Coefficient[]> field(new (std::nothrow) Coefficient[count]);
    if (!field) {
        return false;
    }
    for (int y = 0; y < height; ++y) {
        const double mapV = ((y + .5) / height) * flowUvScale[1];
        for (int x = 0; x < width; ++x) {
            const double mapU = ((x + .5) / width) * flowUvScale[0];
            const auto direction = liveshell_layers::detail::sample(
                flow.pixels.data(), flow.width, flow.height, mapU, mapV);
            Coefficient value{
                static_cast<float>((direction[0] - .498) * 2),
                static_cast<float>((direction[1] - .498) * 2),
                0.f, 1.f
            };
            if (phase && !encodePhase(liveshell_layers::detail::sample(
                    phase->pixels.data(), phase->width, phase->height, mapU, mapV)[0], value))
                return false;
            for (float channel : value) {
                if (!std::isfinite(channel)) {
                    return false;
                }
            }
            field[std::size_t(y) * width + x] = value;
        }
    }
    out = std::move(field);
    return true;
}
} // namespace detail

// Output rows have the same order as the source Canvas. In RGBA order each
// entry holds centered flow R, centered flow G, then sine and cosine of phase.
// The caller owns this allocation and any upload or cache lifetime.
inline bool build(int width, int height, const liveshell_canvas::Canvas& flow,
                  const liveshell_canvas::Canvas* phase,
                  const std::array<double, 2>& flowUvScale,
                  std::unique_ptr<Coefficient[]>& out) {
    return detail::build(width, height, flow, phase, flowUvScale, [](double red, Coefficient& value) {
        const long double angle = std::remainder(static_cast<long double>(red), 1.L) *
                                  liveshell_shake::turn;
        value[2] = static_cast<float>(std::sin(angle));
        value[3] = static_cast<float>(std::cos(angle));
        return true;
    }, out);
}

// RG holds centered flow and B indexes the canonical CPU phase reds. Assign
// indices on first occurrence in source row order and preserve exact sampled
// doubles so the CPU can evaluate nonlinear easing and bounds for each phase.
inline bool build_indexed(int width, int height, const liveshell_canvas::Canvas& flow,
                          const liveshell_canvas::Canvas& phase,
                          const std::array<double, 2>& flowUvScale,
                          std::unique_ptr<Coefficient[]>& out,
                          std::vector<double>& phases) try {
    std::unordered_map<double, std::size_t> indices;
    std::vector<double> values;
    if (!detail::build(width, height, flow, &phase, flowUvScale,
            [&](double red, Coefficient& value) {
                const auto entry = indices.try_emplace(red, values.size());
                if (entry.second) {
                    if (values.size() == max_phase_values) return false;
                    values.push_back(red);
                }
                value[2] = static_cast<float>(entry.first->second);
                value[3] = 0.f;
                return true;
            }, out)) return false;
    phases = std::move(values);
    return true;
} catch (const std::bad_alloc&) {
    return false;
}

// A byte represents a map whose red channel is uniform. An empty byte means no
// phase map. The clock must be a reduced frame from liveshell_shake::frame.
// For a nonzero byte this uses its ideal red value. The caller's precision
// gate must account for residual bilinear roundoff amplified by narrow bounds.
inline bool uniform_scalar(const liveshell_shake::Params& params,
                           const liveshell_shake::Frame& clock,
                           std::optional<std::uint8_t> red, double& out) {
    if (!liveshell_shake::prepare(params)) {
        return false;
    }
    const double phaseRed = red.value_or(0) / 255.0;
    const bool nonlinear = params.friction != std::array<double, 2>{1, 1};
    const long double offset = std::remainder(static_cast<long double>(phaseRed), 1.L) *
                               liveshell_shake::turn;
    const auto check_clock = [&](long double temporal) {
        if (!std::isfinite(temporal) || std::abs(temporal) > liveshell_shake::turn / 2) {
            return false;
        }
        // Four rounded bilinear products and their sum can perturb the red of
        // a solid map. Allow 256 double epsilons in angle/cosine space to cover
        // weight and accumulation rounding, a turn of scaling and phase addition.
        // With no map or a black map the canonical phase is exactly zero.
        constexpr long double cosine_guard = 256 * std::numeric_limits<double>::epsilon();
        if (nonlinear && phaseRed != 0 &&
            std::abs(std::cos(temporal + offset)) <= cosine_guard) {
            return false;
        }
        return true;
    };
    if (params.noise) {
        for (long double temporal : clock.noisePhases) {
            if (!check_clock(temporal)) {
                return false;
            }
        }
    } else if (!check_clock(clock.phase)) {
        return false;
    }
    const double scalar = liveshell_shake::scalar(params, clock, phaseRed);
    if (!std::isfinite(scalar)) {
        return false;
    }
    out = scalar;
    return true;
}

} // namespace liveshell_shake_field
