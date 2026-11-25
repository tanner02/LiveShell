#include "../tools/gpu/frame_renderer.hpp"
#include "../tools/gpu/scene_waterflow_pass.hpp"
#include "../src/liveshell_canvas.hpp"

#include <cassert>
#include <cstdio>

namespace waterflow = liveshell_waterflow;
using liveshell_canvas::Canvas;

static Canvas pattern(int width, int height, int seed) {
    Canvas image(width, height);
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            const std::size_t i = (std::size_t(y) * width + x) * 4;
            image.pixels[i] = uint8_t(x * 37 + y * 49 + seed * 11);
            image.pixels[i + 1] = uint8_t(x * 61 + y * 13 + seed * 29);
            image.pixels[i + 2] = uint8_t(x * 17 + y * 77 + seed * 23);
            image.pixels[i + 3] = uint8_t(x * 75 + y * 57);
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

static std::vector<uint8_t> read(GLuint texture, int width, int height) {
    std::vector<uint8_t> bytes(std::size_t(width) * height * 4);
    glBindTexture(GL_TEXTURE_2D, texture);
    glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, bytes.data());
    assert(glGetError() == GL_NO_ERROR);
    return bytes;
}

static Canvas oracle(const Canvas& source, const Canvas& flow, const Canvas& phase, const waterflow::Params& params,
                     double seconds, const std::array<double, 2>& flowUvScale, bool phaseRepeat = true) {
    const auto texture = [](const Canvas& image, double u, double v, bool repeat = false) {
        return liveshell_canvas::sample_straight_rgba(image.pixels.data(), image.width, image.height, u, v, repeat);
    };
    const auto sourceSampler = [&](double u, double v) { return texture(source, u, v); };
    Canvas output(source.width, source.height);
    const auto clock = waterflow::frame(params, seconds);
    for (int y = 0; y < output.height; ++y) {
        for (int x = 0; x < output.width; ++x) {
            const double u = (x + .5) / output.width, v = (y + .5) / output.height;
            const auto rg = texture(flow, u * flowUvScale[0], v * flowUvScale[1]);
            const double red = texture(phase, u * params.phaseScale, v * params.phaseScale, phaseRepeat)[0];
            const auto rgba = waterflow::sample(params, clock, u, v, rg[0], rg[1], red, sourceSampler);
            const std::size_t i = (std::size_t(y) * output.width + x) * 4;
            for (std::size_t c = 0; c < rgba.size(); ++c)
                output.pixels[i + c] = liveshell_canvas::byte(std::clamp(rgba[c], 0., 1.) * 255);
        }
    }
    return output;
}

int main() {
    liveshell_frame::GpuRenderer context;
    assert(context.begin_frame({1, 320, 180, 0}));
    const auto source = pattern(19, 13, 0), flow = pattern(5, 7, 3), phase = pattern(3, 2, 8);
    const GLuint sourceTexture = upload(source), flowTexture = upload(flow), phaseTexture = upload(phase);
    const GLuint outputTexture = upload(source);
    liveshell_gpu_scene::WaterflowPass pass;
    const std::array<double, 2> flowUvScale{.6, 5. / 7};
    std::string error;
    waterflow::Params params;
    params.speed = .71;
    params.phaseScale = 2.3;

    int peakError = 0;
    for (bool linearBlend : {false, true}) {
        params.linearBlend = linearBlend;
        for (double strength : {0., -.71, 9.}) {
            params.strength = strength;
            for (double seconds : {-.63, .29}) {
                const auto expected = oracle(source, flow, phase, params, seconds, flowUvScale);
                glEnable(GL_SCISSOR_TEST);
                glScissor(0, 0, 0, 0);
                glEnable(GL_RASTERIZER_DISCARD);
                glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
                if (!pass.render_to(sourceTexture, source.width, source.height, params, seconds,
                                    flowTexture, phaseTexture, outputTexture, error, flowUvScale)) {
                    std::fprintf(stderr, "%s\n", error.c_str());
                    return 1;
                }
                const auto output = read(outputTexture, source.width, source.height);
                if (strength == 0) assert(output == source.pixels);
                else assert(output != source.pixels);
                for (std::size_t i = 0; i < output.size(); ++i) {
                    const int delta = std::abs(int(output[i]) - int(expected.pixels[i]));
                    assert(delta <= 1);
                    peakError = std::max(peakError, delta);
                }
                if (strength == 0) continue;
                const auto clampedPhase = oracle(source, flow, phase, params, seconds, flowUvScale, false);
                const auto unscaledFlow = oracle(source, flow, phase, params, seconds, {1, 1});
                assert(expected.pixels != clampedPhase.pixels && expected.pixels != unscaledFlow.pixels);
            }
        }
    }
    assert(!pass.render_to(sourceTexture, source.width, source.height, params, 0,
                           flowTexture, phaseTexture, sourceTexture, error));
    assert(!pass.render_to(sourceTexture, source.width, source.height, params, 0,
                           flowTexture, 0, outputTexture, error));
    assert(read(sourceTexture, source.width, source.height) == source.pixels);
    assert(read(flowTexture, flow.width, flow.height) == flow.pixels);
    assert(read(phaseTexture, phase.width, phase.height) == phase.pixels);
    assert(pass.cleanup(error));
    for (GLuint texture : {sourceTexture, flowTexture, phaseTexture, outputTexture}) glDeleteTextures(1, &texture);
    context.cleanup();
    std::printf("Water Flow: 12 direct GPU frames, maximum channel error %d\n", peakError);
}
