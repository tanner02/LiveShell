// Standalone CPU model of the recovered five-pass Shine equations. GPL-3.0.
// RGBA8 normalized intermediates, clamp/linear sampling, and caller-chosen
// half extents are oracle assumptions, not claims about the shipped renderer.
#pragma once

#include "liveshell_shine.hpp"
#include "liveshell_canvas.hpp"
#include "liveshell_precise_blur.hpp"
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <limits>

namespace liveshell_shine {

struct ImageView { const std::uint8_t* pixels = nullptr; int width = 0, height = 0; };
inline ImageView view(const liveshell_canvas::Canvas& canvas) {
    return {canvas.pixels.data(),canvas.width,canvas.height};
}

namespace cpu_detail {
using Pixel = std::array<double, 4>;
inline bool extent(int w, int h, std::size_t& bytes) noexcept {
    if (w < 1 || h < 1) return false;
    const auto width = std::size_t(w), height = std::size_t(h);
    if (width > std::numeric_limits<std::size_t>::max() / height / 4) return false;
    bytes = width * height * 4; return true;
}
inline std::uint8_t byte(double x) noexcept {
    return std::uint8_t(std::floor(std::clamp(x, 0., 1.) * 255. + .5));
}
inline void write(std::uint8_t* dst, std::size_t offset, const Pixel& p) noexcept {
    for (int c = 0; c < 4; ++c) dst[offset + c] = byte(p[c]);
}
// Pixel centers are (x+.5)/width. Wrap happens before indexing, so negative
// mirrored noise UVs also interpolate across the repeat seam.
inline Pixel sample(ImageView image, double u, double v, bool repeat = false) noexcept {
    return liveshell_canvas::sample_straight_rgba(image.pixels,image.width,image.height,u,v,repeat);
}
inline liveshell_precise_blur::Kernel kernel(int k) noexcept {
    using K = liveshell_precise_blur::Kernel;
    return k == 0 ? K::Thirteen : k == 1 ? K::Seven : K::Three;
}
} // namespace cpu_detail

// Caller owns exact source/output width*height*4 and halfWidth*halfHeight*4
// scratch capacities. Optional images are disabled by a null pixels pointer.
// Writes must be disjoint from every input and from one another. No allocation.
inline bool apply(ImageView source, std::uint8_t* output,
                  std::uint8_t* half1, std::uint8_t* half2,
                  int halfWidth, int halfHeight, const Params& p, double seconds,
                  ImageView noise, ImageView mask, ImageView backdrop,
                  const BackdropTransform& transform, const char*& error) noexcept {
    using namespace cpu_detail;
    const auto fail = [&](const char* message) { error = message; return false; };
    std::size_t fullBytes = 0, halfBytes = 0;
    if (!valid(p) || !valid(transform) || !std::isfinite(seconds) ||
        !std::isfinite(seconds * p.speed) ||
        !std::isfinite(seconds * p.noiseSpeed * p.noiseScale))
        return fail("Invalid Shine parameters or time");
    if (!extent(source.width, source.height, fullBytes) ||
        !extent(halfWidth, halfHeight, halfBytes) || halfWidth > 2048 || halfHeight > 2048)
        return fail("Invalid Shine extent");
    using Range = liveshell_precise_blur::detail::Range;
    Range writes[3]{};
    if (!liveshell_precise_blur::detail::range(output, fullBytes, writes[0], error) ||
        !liveshell_precise_blur::detail::range(half1, halfBytes, writes[1], error) ||
        !liveshell_precise_blur::detail::range(half2, halfBytes, writes[2], error)) return false;
    for (int i = 0; i < 3; ++i) for (int j = i + 1; j < 3; ++j)
        if (liveshell_precise_blur::detail::overlap(writes[i], writes[j]))
            return fail("Shine writable buffers overlap");
    if (!source.pixels) return fail("Null Shine source");
    for (const auto image : {source, noise, mask, backdrop}) {
        if (!image.pixels) continue;
        std::size_t bytes = 0; Range read{};
        if (!extent(image.width, image.height, bytes)) return fail("Invalid Shine image extent");
        if (!liveshell_precise_blur::detail::range(image.pixels, bytes, read, error)) return false;
        for (const auto writable : writes)
            if (liveshell_precise_blur::detail::overlap(read, writable))
                return fail("Shine input and writable buffers overlap");
    }
    const auto f = frame(p, halfWidth, halfHeight, seconds);
    // Stage 0: threshold premultiplied RGB. Noise only changes alpha.
    for (int y = 0; y < halfHeight; ++y) for (int x = 0; x < halfWidth; ++x) {
        const double u = (x + .5) / halfWidth, v = (y + .5) / halfHeight;
        auto pixel = sample(source, u, v);
        const double alpha = pixel[3];
        for (int c = 0; c < 3; ++c) pixel[c] *= alpha;
        const double gate = .11 * pixel[0] + .59 * pixel[1] + .3 * pixel[2] >= p.threshold ? 1. : 0.;
        const double coverage = gate * (mask.pixels ? sample(mask, u, v)[0] : 1.);
        pixel[3] = 1.;
        if (noise.pixels) {
            const double a = sample(noise, u * p.noiseScale + f.noiseScroll,
                                    v * p.noiseScale + f.noiseScroll, true)[0];
            const double b = sample(noise, -u * (.633 * p.noiseScale) + f.noiseScroll * .5,
                                    v * (.633 * p.noiseScale) - f.noiseScroll * .5, true)[0];
            pixel[3] = alpha * (1. - p.noiseAmount + p.noiseAmount * a * b);
            if (p.godRays) {
                const double width = p.godRays->noiseSmoothness;
                const double t = std::clamp((pixel[3] - (.5 - width)) / (2. * width), 0., 1.);
                pixel[3] = t * t * (3. - 2. * t);
            }
        }
        for (auto& c : pixel) c *= coverage;
        write(half1, (std::size_t(y) * halfWidth + x) * 4, pixel);
    }
    // Stage 1: independently gather each ray from its outer tip to its origin.
    const ImageView thresholded{half1, halfWidth, halfHeight};
    for (int y = 0; y < halfHeight; ++y) for (int x = 0; x < halfWidth; ++x) {
        const double u = (x + .5) / halfWidth, v = (y + .5) / halfHeight;
        Pixel sum{};
        const int rayCount = p.godRays ? 1 : p.edges;
        for (int ray = 0; ray < rayCount; ++ray) {
            auto offset = f.offsets[ray];
            if (p.godRays && !p.godRays->directional)
                offset = {(p.godRays->center[0] - u) * p.length, (p.godRays->center[1] - v) * p.length};
            for (int tap = 0; tap < f.taps; ++tap) {
                const double ramp = double(tap) / (f.taps - 1);
                const auto value = sample(thresholded, u + offset[0] * (1. - ramp),
                                          v + offset[1] * (1. - ramp));
                for (int c = 0; c < 4; ++c) sum[c] += value[c] * ramp;
            }
        }
        for (int c = 0; c < 4; ++c) sum[c] *= p.intensity * (.1 * 30. / f.taps) * (c < 3 ? p.color[c] : 1.);
        write(half2, (std::size_t(y) * halfWidth + x) * 4, sum);
    }
    // Stages 2 and 3: recovered Gaussian kernels and RGBA8 rounding.
    using liveshell_precise_blur::Axis;
    if (!liveshell_precise_blur::pass(half2, halfBytes, half1, halfBytes, halfWidth, halfHeight,
                                     Axis::Horizontal, kernel(p.kernels[0]), p.blurScale[0], error) ||
        !liveshell_precise_blur::pass(half1, halfBytes, half2, halfBytes, halfWidth, halfHeight,
                                     Axis::Vertical, kernel(p.kernels[1]), p.blurScale[1], error)) return false;
    // Stage 4: source-aligned albedo, optional earlier composition, additive blend.
    const ImageView raysImage{half2, halfWidth, halfHeight};
    for (int y = 0; y < source.height; ++y) for (int x = 0; x < source.width; ++x) {
        const auto at = (std::size_t(y) * source.width + x) * 4;
        const double u = (x + .5) / source.width, v = (y + .5) / source.height;
        const auto rays = sample(raysImage, u, v);
        Pixel albedo{};
        for (int c = 0; c < 4; ++c) albedo[c] = source.pixels[at + c] / 255.;
        if (backdrop.pixels) {
            const auto bg = sample(backdrop, transform.u[0] * u + transform.u[1] * v + transform.u[2],
                                   transform.v[0] * u + transform.v[1] * v + transform.v[2]);
            for (int c = 0; c < 3; ++c) albedo[c] = bg[c] * (1. - albedo[3]) + albedo[c] * albedo[3];
        }
        for (int c = 0; c < 3; ++c)
            albedo[c] = albedo[c] * (1. - rays[3]) + std::min(albedo[c] + rays[c], 1.) * rays[3];
        albedo[3] = std::min(albedo[3] + rays[3], 1.);
        write(output, at, albedo);
    }
    error = nullptr; return true;
}

} // namespace liveshell_shine
