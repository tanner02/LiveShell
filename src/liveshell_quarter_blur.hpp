// Shared quarter-resolution downsample and Gaussian stages. GPL-3.0.
#pragma once

#include "liveshell_canvas.hpp"
#include "liveshell_precise_blur.hpp"

namespace liveshell_quarter_blur {

struct Params {
    std::array<int, 2> kernels{13, 13};
    std::array<double, 2> scale{1, 1};
    std::array<double, 3> color{1, 1, 1};
    std::array<double, 2> offset{0, 0};
    double alpha = 1;
    int composite = 0;
    bool blurAlpha = true;
};

inline int quarter(int extent) { return (extent + 3) / 4; }

inline bool valid(const Params& p) {
    const auto bounded = [](const auto& values, double low, double high) {
        return std::all_of(values.begin(), values.end(), [=](double x) { return x >= low && x <= high; });
    };
    return std::all_of(p.kernels.begin(), p.kernels.end(), [](int k) { return k == 3 || k == 7 || k == 13; }) &&
        bounded(p.scale, .01, 2) && bounded(p.color, 0, 1) && bounded(p.offset, -10, 10) &&
        p.alpha >= 0 && p.alpha <= 2 && p.composite >= 0 && p.composite <= 3;
}

inline bool valid_mask_coordinates(bool hasMask, const std::array<double, 2>& scale) {
    return hasMask ? scale[0] > 0 && scale[0] <= 1 && scale[1] > 0 && scale[1] <= 1 :
        scale == std::array<double, 2>{1, 1};
}

namespace detail {
inline constexpr double gaussian3[]{.5, .25};
inline constexpr double gaussian7[]{.214607, .189879, .131514, .071303};
inline constexpr double gaussian13[]{.171834, .156756, .119007, .075189, .039533, .017298, .006299};

// Keep the stage-entry raster immutable through the final full-size combine.
inline bool filter(const std::uint8_t* source, std::size_t sourceBytes, std::uint8_t* output,
                   std::size_t outputBytes, std::uint8_t* first, std::uint8_t* second,
                   std::size_t scratchBytes, int width, int height, const std::array<int, 2>& kernels,
                   const std::array<double, 2>& scale, const liveshell_canvas::Canvas* mask,
                   const char*& error) {
    namespace range = liveshell_precise_blur::detail;
    if (width < 1 || height < 1 || width > 2048 || height > 2048)
        return range::fail(error, "Invalid quarter blur extent");
    const auto fullBytes = std::size_t(width) * height * 4;
    const int qw = quarter(width), qh = quarter(height);
    const auto quarterBytes = std::size_t(qw) * qh * 4;
    if (sourceBytes != fullBytes || outputBytes != fullBytes || scratchBytes != quarterBytes)
        return range::fail(error, "Invalid quarter blur buffer size");
    std::array<range::Range, 4> ranges{};
    if (!range::range(source, fullBytes, ranges[0], error) || !range::range(output, fullBytes, ranges[1], error) ||
        !range::range(first, quarterBytes, ranges[2], error) || !range::range(second, quarterBytes, ranges[3], error))
        return false;
    for (std::size_t i = 0; i < ranges.size(); ++i)
        for (std::size_t j = 0; j < i; ++j)
            if (range::overlap(ranges[i], ranges[j])) return range::fail(error, "Quarter blur buffers overlap");
    if (mask) {
        range::Range maskRange{};
        if (mask->width < 1 || mask->height < 1 || mask->width > 2048 || mask->height > 2048 ||
            mask->pixels.size() != std::size_t(mask->width) * mask->height * 4 ||
            !range::range(mask->pixels.data(), mask->pixels.size(), maskRange, error))
            return range::fail(error, "Invalid quarter blur mask");
        for (std::size_t i = 1; i < ranges.size(); ++i)
            if (range::overlap(maskRange, ranges[i])) return range::fail(error, "Quarter blur mask overlaps output");
    }

    using liveshell_canvas::sample_straight_rgba;
    using liveshell_canvas::byte;
    for (int y = 0; y < qh; ++y) for (int x = 0; x < qw; ++x) {
        const double u = (x + .5) / qw, v = (y + .5) / qh;
        std::array<double, 4> weighted{};
        double weight = 0;
        for (double sy : {-1., 1.}) for (double sx : {-1., 1.}) {
            const auto rgba = sample_straight_rgba(source,width,height,u + sx / width,v + sy / height);
            for (int channel = 0; channel < 4; ++channel) weighted[channel] += rgba[channel] * rgba[3];
            weight += rgba[3];
        }
        const auto at = (std::size_t(y) * qw + x) * 4;
        for (int channel = 0; channel < 3; ++channel)
            first[at + channel] = byte(255 * weighted[channel] / std::max(.001, weight));
        first[at + 3] = byte(255 * weighted[3] / 4);
    }

    for (int axis = 0; axis < 2; ++axis) {
        const auto* input = axis == 0 ? first : second;
        auto* destination = axis == 0 ? second : first;
        const double dx = axis == 0 ? scale[0] / qw : 0, dy = axis == 1 ? scale[1] / qh : 0;
        const int kernel = kernels[axis], radius = kernel / 2;
        const auto* weights = kernel == 3 ? gaussian3 : kernel == 7 ? gaussian7 : gaussian13;
        for (int y = 0; y < qh; ++y) for (int x = 0; x < qw; ++x) {
            const double u = (x + .5) / qw, v = (y + .5) / qh;
            std::array<double, 4> result{};
            for (int tap = -radius; tap <= radius; ++tap) {
                const auto rgba = sample_straight_rgba(input,qw,qh,u + tap * dx,v + tap * dy);
                for (int channel = 0; channel < 4; ++channel) result[channel] += rgba[channel] * weights[std::abs(tap)];
            }
            const auto at = (std::size_t(y) * qw + x) * 4;
            for (int channel = 0; channel < 4; ++channel) destination[at + channel] = byte(255 * result[channel]);
        }
    }
    return true;
}
} // namespace detail

inline bool apply(const std::uint8_t* source, std::size_t bytes, std::uint8_t* output,
                  std::uint8_t* first, std::uint8_t* second, std::size_t scratchBytes,
                  int width, int height, const Params& p, const liveshell_canvas::Canvas* mask,
                  const std::array<double, 2>& maskScale, const char*& error) {
    if (!valid(p) || !valid_mask_coordinates(mask != nullptr, maskScale))
        return liveshell_precise_blur::detail::fail(error, "Invalid quarter blur parameters");
    if (!detail::filter(source, bytes, output, bytes, first, second, scratchBytes,
                        width, height, p.kernels, p.scale, mask, error)) return false;
    using liveshell_canvas::sample_straight_rgba;
    using liveshell_canvas::byte;
    const int qw = quarter(width), qh = quarter(height);
    const double du = p.composite ? p.offset[0] / qw : 0, dv = p.composite ? p.offset[1] / qh : 0;
    for (int y = 0; y < height; ++y) for (int x = 0; x < width; ++x) {
        const auto at = (std::size_t(y) * width + x) * 4;
        const double u = (x + .5) / width, v = (y + .5) / height;
        auto effect = sample_straight_rgba(first, qw, qh, u + du, v + dv);
        const double divisor = effect[3] > 0 ? effect[3] : 1.;
        std::array<double, 4> original{};
        for (int channel = 0; channel < 4; ++channel) original[channel] = source[at + channel] / 255.;
        for (int channel = 0; channel < 3; ++channel) effect[channel] *= p.color[channel] / divisor;
        const auto mix = [](double a, double b, double w) { return a + (b - a) * w; };
        if (p.composite == 1) {
            for (int channel = 0; channel < 3; ++channel)
                effect[channel] = mix(original[channel], effect[channel], effect[3] * p.alpha);
            effect[3] = std::max(effect[3] * std::clamp(p.alpha, 0., 1.), original[3]);
        } else if (p.composite == 2) {
            effect[3] *= std::clamp(p.alpha, 0., 1.);
            for (int channel = 0; channel < 4; ++channel)
                effect[channel] = mix(effect[channel], original[channel], original[3]);
        } else if (p.composite == 3) {
            effect[3] *= std::clamp(p.alpha, 0., 1.) * (1. - original[3]);
        }
        const double coverage = mask ? sample_straight_rgba(mask->pixels.data(), mask->width, mask->height,
                                                           u * maskScale[0], v * maskScale[1])[0] : 1.;
        for (int channel = 0; channel < 4; ++channel)
            output[at + channel] = byte(255 * mix(original[channel], effect[channel], coverage));
        if (!p.blurAlpha) output[at + 3] = source[at + 3];
    }
    error = nullptr;
    return true;
}
} // namespace liveshell_quarter_blur
