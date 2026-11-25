// Normalized layer-local contrast. GPL-3.0.
#pragma once

#include "liveshell_quarter_blur.hpp"

namespace liveshell_local_contrast {

struct Parameters {
    double strength = 1;
    std::array<double, 2> scale{1, 1};
};

inline bool valid(const Parameters& parameters) {
    return std::isfinite(parameters.strength) && parameters.strength >= .01 && parameters.strength <= 5 &&
           std::all_of(parameters.scale.begin(), parameters.scale.end(),
                       [](double scale) { return std::isfinite(scale) && scale >= .01 && scale <= 2; });
}

using liveshell_quarter_blur::quarter;

// The source binding stays live from downsampling through recombination.
// Each pass writes straight RGBA8, including color under transparent pixels.
// The caller supplies four disjoint buffers at the exact listed sizes.
inline bool apply(const std::uint8_t* source, std::size_t sourceBytes, std::uint8_t* output,
                  std::size_t outputBytes, std::uint8_t* first, std::uint8_t* second,
                  std::size_t scratchBytes, int width, int height, const Parameters& parameters,
                  const char*& error) {
    if (!valid(parameters))
        return liveshell_precise_blur::detail::fail(error, "Invalid local contrast parameters");
    if (!liveshell_quarter_blur::detail::filter(source, sourceBytes, output, outputBytes,
            first, second, scratchBytes, width, height, {13, 13}, parameters.scale, nullptr, error)) return false;
    const int qw = quarter(width), qh = quarter(height);
    using liveshell_canvas::sample_straight_rgba;
    using liveshell_canvas::byte;

    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            const auto blurred = sample_straight_rgba(first,qw,qh,(x + .5) / width,(y + .5) / height);
            const auto at = (std::size_t(y) * width + x) * 4;
            for (int channel = 0; channel < 3; ++channel) {
                const double original = source[at + channel];
                output[at + channel] = byte(original + (original - blurred[channel] * 255) * parameters.strength);
            }
            output[at + 3] = source[at + 3];
        }
    }
    error = nullptr;
    return true;
}

} // namespace liveshell_local_contrast
