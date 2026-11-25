#include "../src/liveshell_shine_cpu.hpp"
#include "../tools/gpu/frame_renderer.hpp"
#include "../tools/gpu/scene_shine_pass.hpp"

#include <cassert>
#include <cstdio>
#include <cstdlib>

namespace {

using liveshell_canvas::Canvas;
using liveshell_shine::GpuPass;
using liveshell_shine::Params;

GLuint upload(const Canvas& image) {
    GLuint texture = 0;
    glGenTextures(1, &texture);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, texture);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, image.width, image.height, 0,
                 GL_RGBA, GL_UNSIGNED_BYTE, image.pixels.data());
    assert(texture && glGetError() == GL_NO_ERROR);
    return texture;
}

Canvas render(GpuPass& pass, const Canvas& source, const Params& params, double seconds,
              const Canvas* noise = nullptr, const Canvas* mask = nullptr) {
    Canvas actual(source.width, source.height);
    const GLuint textures[]{upload(source), upload(actual), noise ? upload(*noise) : 0,
                            mask ? upload(*mask) : 0};
    const int width = liveshell_shine::half(source.width);
    const int height = liveshell_shine::half(source.height);
    std::string error;
    if (!pass.render(textures[0], textures[1], source.width, source.height, width, height,
                     textures[2], textures[3], 0, {}, params, seconds, error)) {
        std::fprintf(stderr, "%s\n", error.c_str());
        std::abort();
    }
    glReadPixels(0, 0, source.width, source.height, GL_RGBA, GL_UNSIGNED_BYTE, actual.pixels.data());
    assert(glGetError() == GL_NO_ERROR);
    glDeleteTextures(4, textures);
    return actual;
}

Canvas compare(GpuPass& pass, const Canvas& source, const Params& params, double seconds,
               const Canvas* noise = nullptr, const Canvas* mask = nullptr) {
    auto actual = render(pass, source, params, seconds, noise, mask);
    Canvas expected(source.width, source.height);
    const int width = liveshell_shine::half(source.width);
    const int height = liveshell_shine::half(source.height);
    Canvas first(width, height), second(width, height);
    const char* error = nullptr;
    using liveshell_shine::ImageView;
    using liveshell_shine::view;
    assert(liveshell_shine::apply(view(source), expected.pixels.data(), first.pixels.data(),
        second.pixels.data(), width, height, params, seconds,
        noise ? view(*noise) : ImageView{}, mask ? view(*mask) : ImageView{}, {}, {}, error));
    int maxError = 0;
    for (std::size_t i = 0; i < actual.pixels.size(); ++i)
        maxError = std::max(maxError, std::abs(int(actual.pixels[i]) - int(expected.pixels[i])));
    std::fprintf(stderr, "%s %dx%d quality=%d noise=%d mask=%d max_error=%d\n",
        params.godRays ? (params.godRays->directional ? "directional" : "radial") : "shine",
        source.width, source.height, params.samples, noise != nullptr, mask != nullptr, maxError);
    assert(maxError <= 4);
    return actual;
}

} // namespace

int main() {
    liveshell_frame::GpuRenderer context;
    assert(context.begin_frame({1, 320, 180, 0}));
    GpuPass pass;
    Canvas source(31, 17), noise(7, 5), mask(9, 13);
    for (int y = 0; y < source.height; ++y) {
        for (int x = 0; x < source.width; ++x) {
            const auto i = std::size_t(y * source.width + x) * 4;
            source.pixels[i] = (x * 37 + y * 5 + 12) % 256;
            source.pixels[i + 1] = (x * 2 + y * 35 + 45) % 256;
            source.pixels[i + 2] = (x * 47 + y * 19 + 33) % 256;
            source.pixels[i + 3] = (x + y) % 4 ? (x * 3 + y * 37 + 71) % 256 : 0;
        }
    }
    for (auto* image : {&noise, &mask}) {
        for (int y = 0; y < image->height; ++y) {
            for (int x = 0; x < image->width; ++x) {
                const auto i = std::size_t(y * image->width + x) * 4;
                image->pixels[i] = (x * 58 + y * 31 + image->height) % 256;
                image->pixels[i + 3] = 255;
            }
        }
    }

    Params legacy;
    legacy.threshold = 0;
    const auto original = compare(pass, source, legacy, .73, &noise, &mask);
    Params rays = legacy;
    rays.godRays.emplace();
    rays.godRays->center = {.22, .63};
    rays.godRays->noiseSmoothness = .12;
    rays.length = .65;
    rays.intensity = .77;
    rays.color = {.65, .82, .49};
    rays.kernels = {1, 1};
    rays.edges = 2;
    rays.samples = 3;
    const auto radial = compare(pass, source, rays, .73, &noise, &mask);
    const auto noNoise = compare(pass, source, rays, .73, nullptr, &mask);
    assert(radial.pixels != noNoise.pixels);
    rays.godRays->directional = true;
    rays.direction = .71;
    assert(compare(pass, source, rays, .73, &noise, &mask).pixels != radial.pixels);
    rays.samples = 4;
    compare(pass, source, rays, -.37, &noise);

    Canvas single(1, 1);
    single.pixels = {64, 128, 192, 128};
    Params centered;
    centered.threshold = 0;
    centered.godRays.emplace();
    centered.edges = 2;
    centered.samples = 3;
    centered.intensity = .22;
    // Zero-distance rays accumulate at the center. Gain is .22 * 1.5.
    const auto center = render(pass, single, centered, 0);
    assert(center.pixels == std::vector<std::uint8_t>({68, 135, 203, 212}));
    assert(compare(pass, source, legacy, .73, &noise, &mask).pixels == original.pixels);

    std::string error;
    assert(pass.cleanup(error));
    assert(context.cleanup());
}
