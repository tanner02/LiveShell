#include "../tools/gpu/frame_renderer.hpp"
#include "../tools/gpu/scene_waterripple_pass.hpp"
#include "../src/liveshell_canvas.hpp"

#include <algorithm>
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <vector>

namespace ripple = liveshell_waterripple;
using liveshell_canvas::Canvas;

static Canvas pattern(int width, int height, int seed) {
    Canvas image(width, height);
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            const std::size_t at = (std::size_t(y) * width + x) * 4;
            image.pixels[at] = uint8_t(x * 37 + y * 49 + seed * 11);
            image.pixels[at + 1] = uint8_t(x * 61 + y * 13 + seed * 29);
            image.pixels[at + 2] = uint8_t(x * 17 + y * 77 + seed * 23);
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

static std::vector<uint8_t> read(GLuint texture, const Canvas& image) {
    std::vector<uint8_t> bytes(image.pixels.size());
    glBindTexture(GL_TEXTURE_2D, texture);
    glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, bytes.data());
    assert(glGetError() == GL_NO_ERROR);
    return bytes;
}

static Canvas oracle(const Canvas& source, const Canvas& normal, const Canvas* mask, const ripple::Params& params,
                     double seconds, const std::array<double, 2>& maskUvScale, bool normalRepeat = true) {
    const auto texture = [](const Canvas& image, double u, double v, bool repeat = false) {
        return liveshell_canvas::sample_straight_rgba(image.pixels.data(), image.width, image.height, u, v, repeat);
    };
    const auto sourceSampler = [&](double u, double v) { return texture(source, u, v); };
    const auto normalSampler = [&](double u, double v) { return texture(normal, u, v, normalRepeat); };
    Canvas output(source.width, source.height);
    const auto clock = ripple::frame(params, source.width, source.height, seconds);
    liveshell_homography2d::Matrix inverse;
    assert(ripple::prepare(params, inverse));
    for (int y = 0; y < output.height; ++y) {
        for (int x = 0; x < output.width; ++x) {
            const double u = (x + .5) / output.width, v = (y + .5) / output.height;
            const double coverage = mask ? texture(*mask, u * maskUvScale[0], v * maskUvScale[1])[0] : 1.;
            const auto rgba = ripple::sample(params, clock, inverse, u, v, coverage, normalSampler, sourceSampler);
            const std::size_t at = (std::size_t(y) * output.width + x) * 4;
            for (std::size_t c = 0; c < rgba.size(); ++c)
                output.pixels[at + c] = liveshell_canvas::byte(std::clamp(rgba[c], 0., 1.) * 255);
        }
    }
    return output;
}

int main() {
    liveshell_frame::GpuRenderer context;
    assert(context.begin_frame({1, 320, 180, 0}));
    const auto source = pattern(19, 13, 0), normal = pattern(5, 7, 3), mask = pattern(3, 2, 8);
    const Canvas emptyMask(1, 1);
    const GLuint sourceTexture = upload(source), normalTexture = upload(normal), maskTexture = upload(mask);
    const GLuint outputTexture = upload(source), emptyMaskTexture = upload(emptyMask);
    liveshell_gpu_scene::WaterripplePass pass;
    const std::array<double, 2> maskUvScale{.6, 1.25};
    std::string error;
    ripple::Params params;
    params.scale = 2.4;
    params.ratio = .78;
    params.animationSpeed = -.71;
    params.scrollSpeed = .37;
    params.direction = .42;
    params.strength = -.29;
    params.specularPower = 2.3;
    params.specularStrength = .7;
    params.specularColor = {.2, .7, .4};
    params.points = {{{-.11, .03}, {1.17, -.07}, {.87, 1.13}, {.08, .91}}};

    int peakError = 0, frameCount = 0;
    const auto compare = [&](double seconds, GLuint maskId, const Canvas* maskImage) {
        const auto expected = oracle(source, normal, maskImage, params, seconds, maskUvScale);
        glEnable(GL_SCISSOR_TEST);
        glScissor(0, 0, 0, 0);
        glEnable(GL_RASTERIZER_DISCARD);
        glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
        if (!pass.render_to(sourceTexture, source.width, source.height, params, seconds,
                            normalTexture, maskId, outputTexture, error, maskUvScale)) {
            std::fprintf(stderr, "%s\n", error.c_str());
            std::abort();
        }
        const auto output = read(outputTexture, source);
        for (std::size_t i = 0; i < output.size(); ++i) {
            const int delta = std::abs(int(output[i]) - int(expected.pixels[i]));
            if (delta > 1) {
                std::fprintf(stderr, "Frame %d, channel %zu: expected %u, got %u\n",
                             frameCount, i, unsigned(expected.pixels[i]), unsigned(output[i]));
                std::abort();
            }
            peakError = std::max(peakError, delta);
        }
        ++frameCount;
        return output;
    };

    for (unsigned branches = 0; branches < 16; ++branches) {
        params.reverseScroll = (branches & 1) != 0;
        params.perspective = (branches & 2) != 0;
        params.specular = (branches & 4) != 0;
        const bool masked = (branches & 8) != 0;
        for (double seconds : {-.63, 123456789.29}) {
            assert(compare(seconds, masked ? maskTexture : 0, masked ? &mask : nullptr) != source.pixels);
        }
    }
    const auto expected = oracle(source, normal, &mask, params, -.63, maskUvScale);
    assert(oracle(source, normal, &mask, params, -.63, {1, 1}).pixels != expected.pixels);
    assert(oracle(source, normal, &mask, params, -.63, maskUvScale, false).pixels != expected.pixels);
    params.reverseScroll = false;
    assert(oracle(source, normal, &mask, params, -.63, maskUvScale).pixels != expected.pixels);

    // This homography crosses an exact horizon at v=.5.
    params.points = {{{0, 0}, {1, 0}, {.5, .25}, {0, .25}}};
    params.specularPower = 0;
    const auto horizon = compare(-.31, maskTexture, &mask);
    const auto centerRow = std::size_t(source.height / 2) * source.width * 4;
    assert(std::equal(horizon.data() + centerRow, horizon.data() + centerRow + source.width * 4,
                      source.pixels.data() + centerRow));
    params.perspective = false;
    assert(compare(0, emptyMaskTexture, &emptyMask) != source.pixels);
    params.specular = false;
    assert(compare(0, emptyMaskTexture, &emptyMask) == source.pixels);
    params.strength = 0;
    assert(compare(0, 0, nullptr) == source.pixels);

    assert(!pass.render_to(sourceTexture, source.width, source.height, params, 0, normalTexture, 0,
                           sourceTexture, error));
    assert(!pass.render_to(sourceTexture, source.width, source.height, params, 0, 0, 0, outputTexture, error));
    assert(!pass.render_to(sourceTexture, source.width, source.height, params, 0, normalTexture, outputTexture,
                           outputTexture, error));
    assert(!pass.render_to(sourceTexture, source.width, source.height, params,
                           std::numeric_limits<double>::infinity(), normalTexture, 0, outputTexture, error));
    assert(read(sourceTexture, source) == source.pixels);
    assert(read(normalTexture, normal) == normal.pixels);
    assert(read(maskTexture, mask) == mask.pixels);
    assert(pass.cleanup(error) && pass.cleanup(error));
    for (GLuint texture : {sourceTexture, normalTexture, maskTexture, emptyMaskTexture, outputTexture})
        glDeleteTextures(1, &texture);
    assert(context.cleanup());
    std::printf("Water Ripple: %d direct GPU frames, maximum channel error %d\n", frameCount, peakError);
}
