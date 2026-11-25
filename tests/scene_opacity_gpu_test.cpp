// Actual Mesa opacity pixels against the authored CPU effect; no device code.
#include "../tools/gpu/frame_renderer.hpp"
#include "../tools/gpu/scene_opacity_pass.hpp"
#include "../src/liveshell_layers.hpp"
#include <limits>
#include <vector>

using liveshell_canvas::Canvas;
using liveshell_gpu_scene::OpacityPass;
namespace {
unsigned frames = 0;
std::size_t checked = 0;
void require(bool value, const std::string& message) {
    if (!value) { std::fprintf(stderr, "opacity oracle: %s\n", message.c_str()); std::abort(); }
}
Canvas pattern(int w, int h, bool mask = false) {
    Canvas image(w, h);
    require(image.width == w && image.height == h, "valid pattern dimensions");
    for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) {
        const std::size_t at = (std::size_t(y) * w + x) * 4;
        image.pixels[at] = uint8_t((x * 73 + y * 47) % 256);
        image.pixels[at + 1] = uint8_t((x * 11 + y * 113 + 31) % 256);
        image.pixels[at + 2] = uint8_t((x * 173 + y * 17 + 99) % 256);
        image.pixels[at + 3] = mask ? 0 : uint8_t((x * 29 + y * 61) % 256);
    }
    return image;
}
GLuint upload(const Canvas& image) {
    GLuint texture = 0; glGenTextures(1, &texture);
    glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, texture);
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1); glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
    glPixelStorei(GL_UNPACK_SKIP_ROWS, 0); glPixelStorei(GL_UNPACK_SKIP_PIXELS, 0);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, image.width, image.height, 0,
                 GL_RGBA, GL_UNSIGNED_BYTE, image.pixels.data());
    // Leave default mipmap filtering and repeat wrap. The pass must establish
    // its own sampling rules without modifying borrowed texture parameters.
    require(glGetError() == GL_NO_ERROR, "upload source/mask"); return texture;
}
std::vector<uint8_t> read(GLuint texture, int w, int h) {
    std::vector<uint8_t> bytes(std::size_t(w) * h * 4);
    glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, texture);
    GLint actualW = 0, actualH = 0;
    glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_WIDTH, &actualW);
    glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_HEIGHT, &actualH);
    require(actualW == w && actualH == h, "output layout matches readback extent");
    glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
    glPixelStorei(GL_PACK_ALIGNMENT, 1); glPixelStorei(GL_PACK_ROW_LENGTH, 0);
    glPixelStorei(GL_PACK_SKIP_ROWS, 0); glPixelStorei(GL_PACK_SKIP_PIXELS, 0);
    glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, bytes.data());
    require(glGetError() == GL_NO_ERROR, "test-only output readback"); return bytes;
}
void hostile_state() {
    glEnable(GL_BLEND); glBlendFunc(GL_ZERO, GL_ZERO);
    glEnable(GL_SCISSOR_TEST); glScissor(0, 0, 0, 0);
    glEnable(GL_DEPTH_TEST); glEnable(GL_STENCIL_TEST); glEnable(GL_CULL_FACE);
    glEnable(GL_FRAMEBUFFER_SRGB); glEnable(GL_DITHER);
    glEnable(GL_RASTERIZER_DISCARD); glEnable(GL_COLOR_LOGIC_OP);
    glLogicOp(GL_CLEAR); glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
    glPolygonMode(GL_FRONT_AND_BACK, GL_LINE); glViewport(0, 0, 1, 1);
}
GLuint compare(OpacityPass& pass, const Canvas& source, const Canvas* mask, double alpha) {
    const GLuint input = upload(source), map = mask ? upload(*mask) : 0;
    std::vector<uint8_t> expected(source.pixels.size());
    liveshell_layers::Effect effect; effect.type = "opacity"; effect.alpha = alpha;
    liveshell_layers::detail::effect(effect, source.pixels.data(), expected.data(),
        source.width, source.height, 1, 0, mask);
    hostile_state();
    GLuint result = 123; std::string error;
    require(pass.render(input, source.width, source.height, alpha, map, result, error), error);
    require(result && result != input && result != map, "owned distinct output");
    const auto actual = read(result, source.width, source.height);
    for (std::size_t at = 0; at < actual.size(); ++at) {
        const int tolerance = at % 4 == 3 ? 1 : 0;
        if (std::abs(int(actual[at]) - int(expected[at])) > tolerance) {
            std::fprintf(stderr, "opacity pixel mismatch frame=%u alpha=%.17g mask=%d at=%zu CPU=%u GPU=%u\n",
                frames, alpha, map != 0, at, expected[at], actual[at]); std::abort();
        }
        ++checked;
    }
    require(read(input, source.width, source.height) == source.pixels, "source pixels unchanged");
    if (mask) require(read(map, mask->width, mask->height) == mask->pixels, "mask pixels unchanged");
    glBindTexture(GL_TEXTURE_2D, input);
    GLint filter = 0, wrap = 0;
    glGetTexParameteriv(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, &filter);
    glGetTexParameteriv(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, &wrap);
    require(filter == GL_NEAREST_MIPMAP_LINEAR && wrap == GL_REPEAT, "input texture parameters unchanged");
    glDeleteTextures(1, &input); if (map) glDeleteTextures(1, &map);
    ++frames; return result;
}
void rejection(OpacityPass& pass, GLuint previous, int w, int h, GLuint source,
               int inputW, int inputH, double alpha, GLuint mask) {
    const auto before = read(previous, w, h);
    GLuint result = 123; std::string error;
    require(!pass.render(source, inputW, inputH, alpha, mask, result, error) &&
            result == 0 && !error.empty(), "invalid render fails with zero result and error");
    require(read(previous, w, h) == before, "rejection preserves existing output pixels/layout");
}
std::vector<GLint> parameters(GLuint texture) {
    glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, texture);
    std::vector<GLint> values;
    for (GLenum name : {GL_TEXTURE_MIN_FILTER, GL_TEXTURE_MAG_FILTER, GL_TEXTURE_WRAP_S,
                        GL_TEXTURE_WRAP_T, GL_TEXTURE_BASE_LEVEL, GL_TEXTURE_MAX_LEVEL,
                        GL_TEXTURE_SWIZZLE_R, GL_TEXTURE_SWIZZLE_G, GL_TEXTURE_SWIZZLE_B,
                        GL_TEXTURE_SWIZZLE_A}) {
        GLint value = 0; glGetTexParameteriv(GL_TEXTURE_2D, name, &value); values.push_back(value);
    }
    require(glGetError() == GL_NO_ERROR, "texture parameter snapshot"); return values;
}
void chaining() {
    const Canvas source = pattern(13, 9), mask = pattern(3, 5, true);
    const GLuint input = upload(source), map = upload(mask);
    const GLuint ping = upload(pattern(13, 9)), pong = upload(pattern(13, 9));
    const auto sourceParams = parameters(input), maskParams = parameters(map);
    const auto pingParams = parameters(ping), pongParams = parameters(pong);
    OpacityPass pass; std::string error; GLuint owned = 0;
    hostile_state();
    require(pass.render_to(input, 13, 9, 1., 0, pong, error), error);
    require(read(pong, 13, 9) == source.pixels, "lazy unmasked external render preserves all channels");
    require(pass.render(input, 13, 9, .625, map, owned, error), error);
    const auto ownedBefore = read(owned, 13, 9);
    hostile_state();
    require(pass.render_to(input, 13, 9, .625, map, ping, error), error);
    require(read(ping, 13, 9) == ownedBefore, "distinct caller destination matches owned result");
    require(read(owned, 13, 9) == ownedBefore, "external render preserves owned result");
    // A borrowed owned result can seed a chain. Quantize the CPU result after
    // every stage, as each GPU stage writes RGBA8 rather than accumulating float.
    Canvas expected(13, 9); expected.pixels = ownedBefore;
    GLuint current = owned;
    for (double alpha : {.625, 1.75, .375, 2., .625, .75, 1.25, .5}) {
        GLuint destination = current == ping ? pong : ping;
        Canvas next(13, 9);
        liveshell_layers::Effect effect; effect.type = "opacity"; effect.alpha = alpha;
        liveshell_layers::detail::effect(effect, expected.pixels.data(), next.pixels.data(),
            13, 9, 1, 0, &mask);
        hostile_state();
        require(pass.render_to(current, 13, 9, alpha, map, destination, error), error);
        const auto actual = read(destination, 13, 9);
        for (std::size_t at = 0; at < actual.size(); ++at) {
            require(std::abs(int(actual[at]) - int(next.pixels[at])) <= (at % 4 == 3 ? 1 : 0),
                    "ping-pong chain matches per-stage RGBA8 quantization");
            ++checked;
        }
        expected = next; current = destination; ++frames;
    }
    const auto pingBefore = read(ping, 13, 9), pongBefore = read(pong, 13, 9);
    auto rejectTo = [&](GLuint src, int w, int h, double alpha, GLuint m, GLuint dst) {
        const auto inputBefore = read(input, 13, 9), maskBefore = read(map, 3, 5);
        require(!pass.render_to(src, w, h, alpha, m, dst, error) && !error.empty(),
                "external destination preflight reports failure");
        require(read(ping, 13, 9) == pingBefore && read(pong, 13, 9) == pongBefore &&
                read(owned, 13, 9) == ownedBefore && read(input, 13, 9) == inputBefore &&
                read(map, 3, 5) == maskBefore, "preflight preserves destinations and feedback inputs");
    };
    rejectTo(input, 13, 9, 1., map, input); // Source feedback.
    rejectTo(input, 13, 9, 1., ping, ping); // Mask feedback, with matching extent.
    rejectTo(input, 13, 9, 1., map, 0);
    rejectTo(input, 13, 9, 1., map, map); // Wrong destination extent and feedback.
    rejectTo(input, 12, 9, 1., map, ping);
    rejectTo(0, 13, 9, 1., map, ping);
    rejectTo(input, 13, 9, std::numeric_limits<double>::quiet_NaN(), map, ping);
    GLuint invalid = 0; glGenTextures(1, &invalid);
    rejectTo(input, 13, 9, 1., map, invalid);
    rejectTo(invalid, 13, 9, 1., map, ping);
    rejectTo(input, 13, 9, 1., invalid, ping);
    glBindTexture(GL_TEXTURE_2D, invalid);
    rejectTo(input, 13, 9, 1., map, invalid); // Texture object with no level-zero storage.
    glBindTexture(GL_TEXTURE_2D, invalid);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB8, 13, 9, 0, GL_RGB, GL_UNSIGNED_BYTE, nullptr);
    const auto badFormatBefore = read(invalid, 13, 9);
    rejectTo(input, 13, 9, 1., map, invalid);
    require(read(invalid, 13, 9) == badFormatBefore, "wrong format destination pixels unchanged");
    const GLuint wrongExtent = upload(pattern(12, 9));
    const auto wrongBefore = read(wrongExtent, 12, 9);
    rejectTo(input, 13, 9, 1., map, wrongExtent);
    require(read(wrongExtent, 12, 9) == wrongBefore, "wrong extent destination storage unchanged");
    glBindTexture(GL_TEXTURE_2D, pong); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_BASE_LEVEL, 1);
    rejectTo(input, 13, 9, 1., map, pong);
    glBindTexture(GL_TEXTURE_2D, pong); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_BASE_LEVEL, 0);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_R, GL_BLUE);
    rejectTo(input, 13, 9, 1., map, pong);
    glBindTexture(GL_TEXTURE_2D, pong); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_R, GL_RED);
    // Returning to the owned API must reattach its own texture, even at the
    // same cached extent, and leave the last external destination untouched.
    GLuint result = 0;
    require(pass.render(input, 13, 9, .625, map, result, error) && result == owned, error);
    require(read(result, 13, 9) == ownedBefore && read(ping, 13, 9) == pingBefore &&
            read(pong, 13, 9) == pongBefore, "owned render reattaches cached storage after chaining");
    require(parameters(input) == sourceParams && parameters(map) == maskParams &&
            parameters(ping) == pingParams && parameters(pong) == pongParams,
            "external rendering preserves source mask and destination parameters");
    require(read(input, 13, 9) == source.pixels && read(map, 3, 5) == mask.pixels,
            "chain preserves original source and mask pixels");
    require(pass.cleanup(error), error);
    require(glIsTexture(ping) && glIsTexture(pong) && !glIsTexture(owned),
            "cleanup retains caller destinations and releases owned result");
    for (GLuint texture : {input, map, ping, pong, invalid, wrongExtent}) glDeleteTextures(1, &texture);
}

}
int main() {
    OpacityPass invalidBeforeContext; std::string initialError; GLuint invalidResult = 123;
    require(!invalidBeforeContext.render(0, 0, 0, 1., invalidResult, initialError) &&
            invalidResult == 0 && !initialError.empty(), "invalid input rejected before lazy initialization");
    require(invalidBeforeContext.cleanup(initialError), "uninitialized cleanup needs no context");
    liveshell_frame::GpuRenderer context;
    require(context.begin_frame({1, 320, 180, 0}), "Mesa GL context");
    std::printf("scene_opacity GL_RENDERER=%s\n", glGetString(GL_RENDERER));
    chaining();
    const Canvas source = pattern(13, 9), mask = pattern(3, 5, true);
    OpacityPass pass; std::string error;
    // First render is lazy; different dimensions exercise resize and reuse.
    compare(pass, source, nullptr, .625);
    require(pass.initialize(error) && pass.initialize(error), "explicit initialization is idempotent");
    for (double alpha : {0., .625, 1., 2., -.5,
                         std::numeric_limits<double>::max(), -std::numeric_limits<double>::max()}) {
        compare(pass, source, nullptr, alpha);
        compare(pass, source, &mask, alpha);
    }
    Canvas zeros(2, 3), red(1, 1); red.pixels = {255, 0, 0, 0};
    compare(pass, source, &zeros, 2.);
    compare(pass, source, &red, .625); // Nonzero mask red with zero alpha.
    compare(pass, pattern(1, 1), &mask, 2.);
    compare(pass, pattern(127, 63), &mask, .625);
    compare(pass, pattern(2048, 2048), nullptr, .625); // Exact 16 MiB output limit.
    const GLuint previous = compare(pass, source, &mask, .625);
    const GLuint input = upload(source), validMask = upload(mask);
    rejection(pass, previous, 13, 9, input, 0, 9, 1, 0);
    rejection(pass, previous, 13, 9, input, -1, 9, 1, 0);
    rejection(pass, previous, 13, 9, input, 2049, 9, 1, 0);
    rejection(pass, previous, 13, 9, input, 13, 2049, 1, 0);
    rejection(pass, previous, 13, 9, input, 12, 9, 1, validMask);
    rejection(pass, previous, 13, 9, input, 13, 9, std::numeric_limits<double>::quiet_NaN(), 0);
    rejection(pass, previous, 13, 9, input, 13, 9, std::numeric_limits<double>::infinity(), 0);
    rejection(pass, previous, 13, 9, input, 13, 9, -std::numeric_limits<double>::infinity(), 0);
    rejection(pass, previous, 13, 9, 0, 13, 9, 1, 0);
    rejection(pass, previous, 13, 9, previous, 13, 9, 1, 0);
    rejection(pass, previous, 13, 9, input, 13, 9, 1, previous);
    GLuint unallocated = 0; glGenTextures(1, &unallocated);
    rejection(pass, previous, 13, 9, unallocated, 13, 9, 1, 0);
    rejection(pass, previous, 13, 9, input, 13, 9, 1, unallocated);
    GLuint oversized = 0; glGenTextures(1, &oversized); glBindTexture(GL_TEXTURE_2D, oversized);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 2049, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    rejection(pass, previous, 13, 9, input, 13, 9, 1, oversized);
    glDeleteTextures(1, &oversized);
    GLuint badFormat = 0; glGenTextures(1, &badFormat); glBindTexture(GL_TEXTURE_2D, badFormat);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB8, 13, 9, 0, GL_RGB, GL_UNSIGNED_BYTE, nullptr);
    rejection(pass, previous, 13, 9, badFormat, 13, 9, 1, 0);
    rejection(pass, previous, 13, 9, input, 13, 9, 1, badFormat);
    glDeleteTextures(1, &badFormat);
    // Swizzled inputs would change source RGB/alpha or mask red even with
    // texelFetch. Reject without changing their parameters or prior output.
    const GLint changedSwizzle[]{GL_BLUE, GL_GREEN, GL_RED, GL_ONE};
    const GLint identitySwizzle[]{GL_RED, GL_GREEN, GL_BLUE, GL_ALPHA};
    const auto identityBefore = read(previous, 13, 9);
    for (GLuint changed : {input, validMask}) {
        glBindTexture(GL_TEXTURE_2D, changed);
        glTexParameteriv(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_RGBA, changedSwizzle);
        rejection(pass, previous, 13, 9, input, 13, 9, 1, validMask);
        glBindTexture(GL_TEXTURE_2D, changed);
        GLint actualSwizzle[4]{};
        glGetTexParameteriv(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_RGBA, actualSwizzle);
        for (int channel = 0; channel < 4; ++channel)
            require(actualSwizzle[channel] == changedSwizzle[channel], "rejection preserves input swizzle");
        glTexParameteriv(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_RGBA, identitySwizzle);
    }
    GLuint identityResult = 0;
    require(pass.render(input, 13, 9, .625, validMask, identityResult, error) && identityResult == previous,
            "restored identity source and mask swizzles are accepted");
    require(read(identityResult, 13, 9) == identityBefore, "restored identity swizzles reproduce original output");
    glBindTexture(GL_TEXTURE_2D, validMask); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_BASE_LEVEL, 1);
    rejection(pass, previous, 13, 9, input, 13, 9, 1, validMask);
    glDeleteTextures(1, &input); glDeleteTextures(1, &validMask); glDeleteTextures(1, &unallocated);
    require(pass.cleanup(error) && pass.cleanup(error), "idempotent cleanup");
    require(!glIsTexture(previous), "cleanup releases output texture");
    // Reuse after explicit cleanup is supported; no hidden process-global state.
    compare(pass, source, &mask, .625);
    require(pass.cleanup(error), error);
    OpacityPass abandoned;
    compare(abandoned, source, nullptr, 1.);
    require(context.cleanup(), "context owner teardown");
    abandoned.abandon_context(); abandoned.abandon_context();
    require(abandoned.cleanup(error), "abandoned zero-resource cleanup needs no context");
    std::printf("scene_opacity_gpu result=PASS frames=%u checked_channels=%zu alpha_tolerance=1 rgb_tolerance=0\n", frames, checked);
}
