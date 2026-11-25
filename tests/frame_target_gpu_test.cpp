// Real Mesa EGL target borrowing and every-pixel top-down RGBA8 oracles.
#include "../tools/gpu/frame_renderer.hpp"
#include <cassert>
#include <cstdio>
#include <initializer_list>

using namespace liveshell_frame;
namespace {
unsigned long long checked = 0;
GLuint shader(GLenum type, const char* source) {
    const GLuint result = glCreateShader(type);
    glShaderSource(result, 1, &source, nullptr);
    glCompileShader(result);
    GLint good = 0;
    glGetShaderiv(result, GL_COMPILE_STATUS, &good);
    assert(good);
    return result;
}
void dirty() {
    glActiveTexture(GL_TEXTURE3);
    glEnable(GL_SCISSOR_TEST);
    glScissor(0, 0, 1, 1);
    glEnable(GL_DEPTH_TEST);
    glEnable(GL_CULL_FACE);
    glCullFace(GL_FRONT_AND_BACK);
    glEnable(GL_BLEND);
    glBlendFunc(GL_ZERO, GL_ZERO);
    glEnable(GL_DITHER);
    glEnable(GL_FRAMEBUFFER_SRGB);
    glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
    glBindVertexArray(0);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glViewport(1, 2, 3, 4);
    glPixelStorei(GL_PACK_ALIGNMENT, 8);
    glPixelStorei(GL_PACK_ROW_LENGTH, 2048);
    glPixelStorei(GL_PACK_SKIP_ROWS, 7);
    glPixelStorei(GL_PACK_SKIP_PIXELS, 9);
}
void state(const Request& request, GLuint fbo) {
    for (GLenum value : {GL_BLEND, GL_DITHER, GL_DEPTH_TEST, GL_CULL_FACE,
                         GL_SCISSOR_TEST, GL_FRAMEBUFFER_SRGB})
        assert(!glIsEnabled(value));
    GLint value = 0, viewport[4]{};
    glGetIntegerv(GL_ACTIVE_TEXTURE, &value); assert(value == GL_TEXTURE0);
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &value); assert(GLuint(value) == fbo);
    glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &value); assert(value != 0);
    glGetIntegerv(GL_VIEWPORT, viewport);
    assert(viewport[0] == 0 && viewport[1] == 0 && viewport[2] == request.width && viewport[3] == request.height);
    GLboolean mask[4]{};
    glGetBooleanv(GL_COLOR_WRITEMASK, mask);
    for (auto channel : mask) assert(channel);
}
void oracle(GpuRenderer& target, const Request& request, bool custom) {
    assert(target.pixels());
    for (unsigned y = 0; y < request.height; ++y) {
        for (unsigned x = 0; x < request.width; ++x) {
            const auto* p = target.pixels() + (std::size_t(y) * request.width + x) * 4;
            const unsigned bottom_y = request.height - 1 - y;
            const unsigned r = custom ? x % 251 : (x >= request.width / 2 ? 255 : 0);
            const unsigned g = custom ? bottom_y % 241 : (y < request.height / 2 ? 255 : 0);
            const unsigned b = custom ? 73 : unsigned((request.active_us / 500000) & 1) * 255;
            const unsigned a = custom ? 193 : 255;
            if (p[0] != r || p[1] != g || p[2] != b || p[3] != a) {
                std::fprintf(stderr, "target pixel mismatch custom=%d x=%u y=%u rgba=%u,%u,%u,%u expected=%u,%u,%u,%u\n",
                    custom, x, y, p[0], p[1], p[2], p[3], r, g, b, a);
                std::abort();
            }
            ++checked;
        }
    }
}
}

int main() {
    assert(eglGetCurrentContext() == EGL_NO_CONTEXT);
    {
        GpuRenderer invalid;
        assert(!invalid.has_context() && invalid.framebuffer() == 0 && !invalid.make_current());
        assert(eglGetCurrentContext() == EGL_NO_CONTEXT);
        assert(!invalid.begin_frame(Request{0, 320, 180, 0}));
        assert(!invalid.has_context() && !invalid.pixels());
        assert(eglGetCurrentContext() == EGL_NO_CONTEXT);
        assert(invalid.cleanup() && invalid.cleanup());
        assert(!invalid.begin_frame(Request{1, 320, 180, 0}));
    }
    GpuRenderer target;
    const unsigned widths[]{320, 640, 1280, 1920};
    const unsigned heights[]{180, 360, 720, 1080};
    for (unsigned i = 0; i < 8; ++i) {
        Request request{i + 1, std::uint16_t(widths[i % 4]), std::uint16_t(heights[i % 4]), std::uint64_t(i / 4) * 500000};
        if (target.has_context()) dirty();
        assert(target.render(request));
        oracle(target, request, false);
    }
    assert(target.make_current());
    const GLuint vs = shader(GL_VERTEX_SHADER,
        "#version 330 core\nvoid main(){vec2 p=vec2((gl_VertexID<<1)&2,gl_VertexID&2);gl_Position=vec4(p*2.0-1.0,0,1);}");
    const GLuint fs = shader(GL_FRAGMENT_SHADER,
        "#version 330 core\nout vec4 color;void main(){ivec2 p=ivec2(gl_FragCoord.xy);color=vec4(p.x%251,p.y%241,73,193)/255.0;}");
    const GLuint program = glCreateProgram();
    glAttachShader(program, vs); glAttachShader(program, fs); glLinkProgram(program);
    GLint linked = 0;
    glGetProgramiv(program, GL_LINK_STATUS, &linked); assert(linked);
    GLuint vao = 0, pack = 0;
    glGenVertexArrays(1, &vao);
    glGenBuffers(1, &pack);
    const GLuint owned_fbo = target.framebuffer();
    auto* const owned_pixels = target.pixels();
    for (unsigned i = 0; i < 4; ++i) {
        Request request{20 + i, std::uint16_t(widths[i]), std::uint16_t(heights[i]), 0};
        dirty();
        assert(target.begin_frame(request));
        assert(target.framebuffer() == owned_fbo && target.pixels() == owned_pixels);
        state(request, owned_fbo);
        glClearColor(0.25f, 0.5f, 0.75f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        glUseProgram(program);
        glBindVertexArray(vao);
        glDrawArrays(GL_TRIANGLES, 0, 3);
        // The consumer leaves a foreign read target and hazardous pack state.
        dirty();
        glBindBuffer(GL_PIXEL_PACK_BUFFER, pack);
        glBufferData(GL_PIXEL_PACK_BUFFER, 16, nullptr, GL_STREAM_READ);
        assert(target.read_frame());
        oracle(target, request, true);
        GLint value = -1;
        glGetIntegerv(GL_PIXEL_PACK_BUFFER_BINDING, &value); assert(value == 0);
        glGetIntegerv(GL_PACK_ALIGNMENT, &value); assert(value == 1);
        for (GLenum name : {GL_PACK_ROW_LENGTH, GL_PACK_SKIP_ROWS, GL_PACK_SKIP_PIXELS}) {
            glGetIntegerv(name, &value); assert(value == 0);
        }
    }
    assert(target.make_current());
    glDeleteBuffers(1, &pack);
    glDeleteVertexArrays(1, &vao);
    glDeleteProgram(program);
    glDeleteShader(fs); glDeleteShader(vs);
    assert(glGetError() == GL_NO_ERROR);
    assert(target.cleanup() && target.cleanup());
    assert(!target.has_context() && !target.framebuffer() && !target.pixels());
    assert(!target.make_current() && !target.read_frame());
    assert(!target.begin_frame(Request{100, 320, 180, 0}));
    assert(eglGetCurrentContext() == EGL_NO_CONTEXT);
    {
        GpuRenderer failed;
        assert(failed.begin_frame(Request{1, 320, 180, 0}));
        glEnable(0xffffffff); // Deterministic GL error exercises read failure teardown.
        assert(!failed.read_frame());
        assert(!failed.has_context() && !failed.framebuffer() && !failed.pixels());
        assert(failed.cleanup() && failed.cleanup());
        assert(eglGetCurrentContext() == EGL_NO_CONTEXT);
    }
    {
        GpuRenderer failed;
        assert(failed.begin_frame(Request{1, 320, 180, 0}));
        glEnable(0xffffffff);
        assert(!failed.begin_frame(Request{2, 640, 360, 0}));
        assert(!failed.has_context() && !failed.framebuffer() && !failed.pixels());
        assert(failed.cleanup() && failed.cleanup());
        assert(eglGetCurrentContext() == EGL_NO_CONTEXT);
    }
    std::printf("frame_target_gpu result=PASS checked_pixels=%llu\n", checked);
}
