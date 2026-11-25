#include "../tools/gpu/frame_renderer.hpp"
#include "../tools/gpu/scene_tint_pass.hpp"
#include "../src/liveshell_canvas.hpp"

#include <algorithm>
#include <array>
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <vector>

namespace tint = liveshell_tint;
namespace texture_blend = liveshell_texture_blend;
using liveshell_canvas::Canvas;

static Canvas pattern(int width, int height, int seed) {
    Canvas image(width, height);
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            const std::size_t at = (std::size_t(y) * width + x) * 4;
            image.pixels[at] = uint8_t(x * 37 + y * 49 + seed);
            image.pixels[at + 1] = uint8_t(x * 61 + y * 13 + seed * 3);
            image.pixels[at + 2] = uint8_t(x * 17 + y * 77 + seed * 7);
            image.pixels[at + 3] = uint8_t(x * 75 + y * 57);
        }
    }
    return image;
}

static GLuint upload(const Canvas& image) {
    GLuint texture = 0;
    glGenTextures(1, &texture);
    glBindTexture(GL_TEXTURE_2D, texture);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, image.width, image.height, 0, GL_RGBA, GL_UNSIGNED_BYTE,
                 image.pixels.data());
    assert(glGetError() == GL_NO_ERROR);
    return texture;
}

static std::vector<uint8_t> read(GLuint texture, const Canvas& layout) {
    std::vector<uint8_t> pixels(layout.pixels.size());
    glBindTexture(GL_TEXTURE_2D, texture);
    glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
    assert(glGetError() == GL_NO_ERROR);
    return pixels;
}

static Canvas oracle(const Canvas& source, const Canvas* mask, const tint::Params& params,
                     const std::array<double, 2>& scale) {
    Canvas result(source.width, source.height);
    for (int y = 0; y < source.height; ++y) {
        for (int x = 0; x < source.width; ++x) {
            const std::size_t at = (std::size_t(y) * source.width + x) * 4;
            const double u = (x + .5) / source.width, v = (y + .5) / source.height;
            const double coverage = mask ? liveshell_canvas::sample_straight_rgba(
                mask->pixels.data(), mask->width, mask->height, u * scale[0], v * scale[1], false)[0] : 1.;
            std::array<double, 4> base;
            for (std::size_t c = 0; c < base.size(); ++c) base[c] = source.pixels[at + c] / 255.;
            const auto rgba = tint::apply(params, base, coverage);
            for (std::size_t c = 0; c < rgba.size(); ++c)
                result.pixels[at + c] = liveshell_canvas::byte(std::clamp(rgba[c], 0., 1.) * 255);
        }
    }
    return result;
}

int main() {
    liveshell_frame::GpuRenderer context;
    assert(context.begin_frame({1, 320, 180, 0}));
    auto source = pattern(19, 13, 17);
    const std::array<uint8_t, 12> endpoints{0, 0, 0, 0, 255, 255, 255, 73, 0, 127, 255, 201};
    std::copy(endpoints.begin(), endpoints.end(), source.pixels.begin());
    const auto mask = pattern(3, 2, 47);
    Canvas zeroRed(1, 1);
    zeroRed.pixels = {0, 255, 255, 255};
    const GLuint sourceTexture = upload(source), maskTexture = upload(mask), outputTexture = upload(source);
    const GLuint zeroRedTexture = upload(zeroRed);
    const std::array<double, 2> scale{.61, 1.24};
    liveshell_gpu_scene::TintPass pass;
    std::string error;
    int frames = 0, maxDelta = 0;
    const auto compare = [&](const tint::Params& params, GLuint maskId, const Canvas* maskImage,
                             const std::array<double, 2>& maskScale) {
        const auto expected = oracle(source, maskImage, params, maskScale);
        glEnable(GL_SCISSOR_TEST);
        glScissor(0, 0, 0, 0);
        glEnable(GL_BLEND);
        glEnable(GL_RASTERIZER_DISCARD);
        glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
        if (!pass.render_to(sourceTexture, source.width, source.height, params, maskId,
                            outputTexture, error, maskScale)) {
            std::fprintf(stderr, "%s\n", error.c_str());
            std::abort();
        }
        const auto actual = read(outputTexture, source);
        for (std::size_t i = 0; i < actual.size(); ++i) {
            const int delta = std::abs(int(actual[i]) - int(expected.pixels[i]));
            if (delta > 1 || (i % 4 == 3 && delta != 0)) {
                std::fprintf(stderr, "Mode %d, frame %d, channel %zu: expected %u, got %u\n",
                             params.blendMode, frames, i, unsigned(expected.pixels[i]), unsigned(actual[i]));
                std::abort();
            }
            maxDelta = std::max(maxDelta, delta);
        }
        ++frames;
        return actual;
    };

    for (int mode = 0; mode <= 32; ++mode) {
        tint::Params params{mode, {.78, .13, .52}, .67};
        compare(params, 0, nullptr, scale);
        compare(params, maskTexture, &mask, scale);
        params.color = {0, .5, 1};
        compare(params, maskTexture, &mask, {1, 1});
    }
    compare({17, {100 / 255., 200 / 255., 50 / 255.}, .75}, 0, nullptr, scale);
    const double nearWhite = std::nextafter(1., 0.);
    const double nearBlack = std::numeric_limits<double>::min();
    for (int mode : {3, 8, 14, 21})
        compare({mode, {nearBlack, nearWhite, 1}, .74}, 0, nullptr, scale);
    for (int mode = 26; mode <= 29; ++mode)
        compare({mode, {nearWhite, nearWhite - 1e-12, 1}, .73}, maskTexture, &mask, scale);
    assert(oracle(source, &mask, {30, {.77, .23, .4}, .65}, scale).pixels !=
           oracle(source, &mask, {30, {.77, .23, .4}, .65}, {1, 1}).pixels);
    assert(compare({30, {0, 1, 1}, 1}, zeroRedTexture, &zeroRed, scale) == source.pixels);
    assert(compare({0, {0, 1, 1}, 1, false}, zeroRedTexture, &zeroRed, scale) == source.pixels);
    auto opaque = source.pixels;
    for (std::size_t i = 3; i < opaque.size(); i += 4) opaque[i] = 255;
    assert(compare({0, {0, 1, 1}, 1}, zeroRedTexture, &zeroRed, scale) == opaque);
    assert(compare({5, {0, 1, 1}, 0}, zeroRedTexture, &zeroRed, scale) != source.pixels);
    assert(compare({10, {0, 1, 1}, 0}, zeroRedTexture, &zeroRed, scale) != source.pixels);
    compare({31, {1, .9, .8}, 1}, 0, nullptr, scale);
    compare({32, {1, .9, .8}, 1}, 0, nullptr, scale);

    int blendedFrames = 0;
    const auto compareTexture = [&](const texture_blend::Params& params, const std::array<double, 2>& uvScale) {
        if (!pass.render_texture_to(sourceTexture, source.width, source.height, params, maskTexture,
                                    outputTexture, error, uvScale)) {
            std::fprintf(stderr, "%s\n", error.c_str());
            std::abort();
        }
        const auto actual = read(outputTexture, source);
        for (int y = 0; y < source.height; ++y) {
            for (int x = 0; x < source.width; ++x) {
                const std::size_t at = (std::size_t(y) * source.width + x) * 4;
                const auto sample = liveshell_canvas::sample_straight_rgba(mask.pixels.data(), mask.width, mask.height,
                    (x + .5) / source.width * uvScale[0], (y + .5) / source.height * uvScale[1]);
                const std::array<double, 4> rgba{source.pixels[at] / 255., source.pixels[at + 1] / 255.,
                                               source.pixels[at + 2] / 255., source.pixels[at + 3] / 255.};
                const auto expected = texture_blend::apply(params, rgba, sample);
                for (std::size_t c = 0; c < 4; ++c) {
                    const int target = liveshell_canvas::byte(std::clamp(expected[c], 0., 1.) * 255.);
                    const int delta = std::abs(int(actual[at + c]) - target);
                    if (delta > (c == 3 ? 0 : 1)) {
                        std::fprintf(stderr, "Texture Blend mode %d at (%d,%d), channel %zu: expected %d, got %u\n",
                                     params.blendMode, x, y, c, target, unsigned(actual[at + c]));
                        std::abort();
                    }
                    maxDelta = std::max(maxDelta, delta);
                }
            }
        }
        ++blendedFrames;
        return actual;
    };
    for (int mode = 0; mode <= 32; ++mode) {
        compareTexture({mode, .61}, scale);
        compareTexture({mode, 1.72}, {1.3, .46});
    }
    assert(compareTexture({0, 0.}, scale) == source.pixels);
    assert(compareTexture({0, 1.}, scale) != compareTexture({0, 1.}, {1, 1}));
    assert(pass.render_texture_to(sourceTexture, source.width, source.height, {17, 1.}, zeroRedTexture,
                                  outputTexture, error));
    const auto hardMix = read(outputTexture, source);
    const std::array<uint8_t, 8> hardMixEndpoints{0, 255, 255, 0, 0, 255, 255, 73};
    assert(std::equal(hardMixEndpoints.begin(), hardMixEndpoints.end(), hardMix.begin()));
    ++blendedFrames;
    compare({17, {100 / 255., 200 / 255., 50 / 255.}, .75}, maskTexture, &mask, scale);

    const auto lastResult = read(outputTexture, source);
    tint::Params params;
    assert(!pass.render_to(sourceTexture, source.width, source.height, params, 0, sourceTexture, error));
    assert(!pass.render_to(sourceTexture, source.width, source.height, params,
                           outputTexture, outputTexture, error));
    assert(!pass.render_to(sourceTexture, source.width - 1, source.height, params, 0, outputTexture, error));
    assert(!pass.render_to(sourceTexture, source.width, source.height, params, maskTexture,
                           outputTexture, error, {1, std::numeric_limits<double>::infinity()}));
    params.blendMode = 33;
    assert(!pass.render_to(sourceTexture, source.width, source.height, params, 0, outputTexture, error));
    assert(!pass.render_texture_to(sourceTexture, source.width, source.height, {}, 0, outputTexture, error));
    assert(!pass.render_texture_to(sourceTexture, source.width, source.height, {}, maskTexture, sourceTexture, error));
    assert(!pass.render_texture_to(sourceTexture, source.width, source.height, {}, outputTexture, outputTexture, error));
    assert(!pass.render_texture_to(sourceTexture, source.width, source.height, {2, 2.1}, maskTexture, outputTexture, error));
    assert(!pass.render_texture_to(sourceTexture, source.width, source.height, {}, maskTexture, outputTexture, error, {0, 1}));
    assert(read(outputTexture, source) == lastResult);
    assert(read(sourceTexture, source) == source.pixels);
    assert(read(maskTexture, mask) == mask.pixels);
    assert(pass.cleanup(error) && pass.cleanup(error));
    for (GLuint texture : {sourceTexture, maskTexture, zeroRedTexture, outputTexture})
        glDeleteTextures(1, &texture);
    assert(context.cleanup());
    std::printf("Tint: %d direct GPU frames, Blend: %d direct GPU frames, maximum channel error %d\n",
                frames, blendedFrames, maxDelta);
}
