// Spatial blur for premultiplied Canvas pixels. GPL-3.0.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <vector>

namespace liveshell_canvas_blur {

using Pixel = std::array<float, 4>;

inline bool validSigma(double sigma) {
    return sigma > 0 && sigma <= 128;
}

inline int boxWidth(double sigma) {
    return int(std::floor(sigma * 1.8799712059732504 + .5));
}

inline int radius(double sigma) {
    if (!validSigma(sigma)) return 0;
    if (sigma < 2) return int(std::ceil(3 * sigma));
    const int window = boxWidth(sigma);
    return (window - 1) / 2 + 2 * (window / 2);
}

struct Lines {
    int count, length;
    std::size_t step, lineStep;

    Lines(int width, int height, bool horizontal)
        : count(horizontal ? height : width), length(horizontal ? width : height),
          step(horizontal ? 1 : width), lineStep(horizontal ? width : 1) {}
};

inline void gaussianPass(const std::vector<Pixel>& input, std::vector<Pixel>& output,
    Lines lines, int reach, const std::array<double, 7>& weights) {
    for (int line = 0; line < lines.count; ++line) {
        const std::size_t base = line * lines.lineStep;
        for (int i = 0; i < lines.length; ++i) {
            std::array<double, 4> sum{};
            for (int offset = std::max(-reach, -i);
                offset <= std::min(reach, lines.length - 1 - i); ++offset) {
                const auto& sample = input[base + (i + offset) * lines.step];
                const double weight = weights[std::abs(offset)];
                for (std::size_t c = 0; c < sum.size(); ++c) sum[c] += sample[c] * weight;
            }
            auto& result = output[base + i * lines.step];
            for (std::size_t c = 0; c < sum.size(); ++c) result[c] = float(sum[c]);
        }
    }
}

inline void boxPass(const std::vector<Pixel>& input, std::vector<Pixel>& output,
    Lines lines, int left, int right) {
    const double scale = 1. / (left + right + 1);
    for (int line = 0; line < lines.count; ++line) {
        const std::size_t base = line * lines.lineStep;
        std::array<double, 4> sum{};
        for (int i = 0; i <= right && i < lines.length; ++i) {
            const auto& sample = input[base + i * lines.step];
            for (std::size_t c = 0; c < sum.size(); ++c) sum[c] += sample[c];
        }
        for (int i = 0; i < lines.length; ++i) {
            auto& result = output[base + i * lines.step];
            for (std::size_t c = 0; c < sum.size(); ++c) result[c] = float(sum[c] * scale);
            if (i >= left) {
                const auto& sample = input[base + (i - left) * lines.step];
                for (std::size_t c = 0; c < sum.size(); ++c) sum[c] -= sample[c];
            }
            if (i < lines.length - right - 1) {
                const auto& sample = input[base + (i + right + 1) * lines.step];
                for (std::size_t c = 0; c < sum.size(); ++c) sum[c] += sample[c];
            }
        }
    }
}

inline void apply(std::vector<Pixel>& pixels, std::vector<Pixel>& scratch,
    int width, int height, double sigma) {
    if (!validSigma(sigma) || width <= 0 || height <= 0 || &pixels == &scratch ||
        pixels.size() != std::size_t(width) * height || pixels.size() != scratch.size()) return;

    const Lines horizontal(width, height, true), vertical(width, height, false);
    if (sigma < 2) {
        const int reach = radius(sigma);
        const double exponent = -.5 / (sigma * sigma);
        std::array<double, 7> weights{};
        weights[0] = 1;
        double total = 1;
        for (int i = 1; i <= reach; ++i) {
            weights[i] = std::exp(i * i * exponent);
            total += 2 * weights[i];
        }
        for (double& weight : weights) weight /= total;
        gaussianPass(pixels, scratch, horizontal, reach, weights);
        gaussianPass(scratch, pixels, vertical, reach, weights);
        return;
    }

    // Opposite half-pixel shifts in the first two boxes center even windows.
    const int window = boxWidth(sigma);
    const int near = (window - 1) / 2, far = window / 2;
    boxPass(pixels, scratch, horizontal, near, far);
    boxPass(scratch, pixels, horizontal, far, near);
    boxPass(pixels, scratch, horizontal, far, far);
    boxPass(scratch, pixels, vertical, near, far);
    boxPass(pixels, scratch, vertical, far, near);
    boxPass(scratch, pixels, vertical, far, far);
}

inline bool visibleShadow(int width, int height, double sigma, double dx, double dy, double opacity) {
    return (sigma == 0 || validSigma(sigma)) &&
        dx > -width && dx < width && dy > -height && dy < height && opacity > 0;
}

inline void copyAlpha(const std::vector<Pixel>& input, std::vector<Pixel>& alpha) {
    for (std::size_t i = 0; i < input.size(); ++i) alpha[i] = {0, 0, 0, input[i][3]};
}

template<class WritePixel>
inline void shiftShadow(const std::vector<Pixel>& alpha, int width, int height,
    double dx, double dy, WritePixel writePixel) {
    const int shiftX = int(std::floor(dx)), shiftY = int(std::floor(dy));
    const double fractionX = dx - shiftX, fractionY = dy - shiftY;
    const int left = std::max(0, shiftX), top = std::max(0, shiftY);
    const int right = int(std::min(double(width), width + std::ceil(dx)));
    const int bottom = int(std::min(double(height), height + std::ceil(dy)));
    const auto sample = [&](int x, int y) -> double {
        if (x < 0 || x >= width || y < 0 || y >= height) return 0;
        return alpha[std::size_t(y) * width + x][3];
    };

    // The fractional part weights the tap one pixel back on each axis.
    for (int y = top; y < bottom; ++y) {
        const int sourceY = y - shiftY;
        for (int x = left; x < right; ++x) {
            const int sourceX = x - shiftX;
            const double near = sample(sourceX, sourceY) * (1 - fractionX) +
                sample(sourceX - 1, sourceY) * fractionX;
            const double far = sample(sourceX, sourceY - 1) * (1 - fractionX) +
                sample(sourceX - 1, sourceY - 1) * fractionX;
            const double coverage = std::clamp(near * (1 - fractionY) + far * fractionY, 0., 1.);
            writePixel(std::size_t(y) * width + x, coverage);
        }
    }
}

inline void shadowImage(const std::vector<Pixel>& input, std::vector<Pixel>& output,
    std::vector<Pixel>& scratch, int width, int height, double sigma, double dx, double dy,
    std::array<double, 4> rgba) {
    if (width <= 0 || height <= 0 || &input == &output || &input == &scratch || &output == &scratch ||
        input.size() != std::size_t(width) * height ||
        input.size() != output.size() || input.size() != scratch.size()) return;

    const bool visible = visibleShadow(width, height, sigma, dx, dy, rgba[3]);
    // The output plane doubles as the intermediate blur buffer.
    if (visible && sigma > 0) {
        copyAlpha(input, scratch);
        apply(scratch, output, width, height, sigma);
    }
    std::fill(output.begin(), output.end(), Pixel{});
    if (!visible) return;

    shiftShadow(sigma == 0 ? input : scratch, width, height, dx, dy,
        [&](std::size_t i, double coverage) {
            const double opacity = coverage * rgba[3];
            output[i] = {float(rgba[0] * opacity), float(rgba[1] * opacity),
                float(rgba[2] * opacity), float(opacity)};
        });
}

inline void dropShadow(std::vector<Pixel>& pixels, std::vector<Pixel>& scratch,
    int width, int height, double sigma, double dx, double dy, std::array<double, 4> rgba) {
    if (width <= 0 || height <= 0 || &pixels == &scratch ||
        pixels.size() != std::size_t(width) * height || pixels.size() != scratch.size() ||
        !visibleShadow(width, height, sigma, dx, dy, rgba[3])) return;

    std::vector<Pixel> mask;
    auto& alpha = sigma == 0 ? scratch : mask;
    alpha.resize(pixels.size());
    copyAlpha(pixels, alpha);
    if (sigma > 0) apply(alpha, scratch, width, height, sigma);

    shiftShadow(alpha, width, height, dx, dy, [&](std::size_t i, double coverage) {
        auto& pixel = pixels[i];
        if (pixel[3] >= 1) return;
        const double contribution = coverage * rgba[3] * (1 - pixel[3]);
        for (std::size_t c = 0; c < 3; ++c) pixel[c] += float(rgba[c] * contribution);
        pixel[3] += float(contribution);
    });
}

} // namespace liveshell_canvas_blur
