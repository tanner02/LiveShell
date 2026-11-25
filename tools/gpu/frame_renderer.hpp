#pragma once

#ifndef GL_GLEXT_PROTOTYPES
#define GL_GLEXT_PROTOTYPES 1
#endif
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GL/gl.h>
#include <GL/glext.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include "../../src/liveshell_frame_protocol.hpp"

namespace liveshell_frame {

// Single-thread owner. The server must call cleanup() before destroying this
// object; construction and destruction do not create or destroy a GPU context.
// Consumers borrow the context/framebuffer without ownership on this same thread.
// Delete consumer-owned GL resources before cleanup(). Any failure can destroy
// the context, invalidating all consumer GL names; never delete them afterward.
class GpuRenderer {
public:
    GpuRenderer() = default;
    GpuRenderer(const GpuRenderer&) = delete;
    GpuRenderer& operator=(const GpuRenderer&) = delete;
    GpuRenderer(GpuRenderer&&) = delete;
    GpuRenderer& operator=(GpuRenderer&&) = delete;

    // Never initializes or resizes a target. False means no context is available.
    bool make_current() {
        if (!ready_ || failed_ || closed_) return false;
        if (!egl_check(eglMakeCurrent(display_, surface_, surface_, context_),
                       "make renderer current")) return fail();
        return true;
    }

    bool has_context() const { return ready_ && !failed_ && !closed_; }
    GLuint framebuffer() const { return has_context() ? fbo_ : 0; }

    // Validate before lazy initialization; establish the owned target for drawing.
    bool begin_frame(const Request& request) {
        if (failed_ || closed_) return false;
        if (!valid_request(request)) return fail();
        if (!ready_ && !initialize()) return fail();
        if (!make_current()) return false;
        glBindVertexArray(vao_);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, texture_);
        glBindFramebuffer(GL_FRAMEBUFFER, fbo_);
        if (width_ != request.width || height_ != request.height) {
            glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, request.width, request.height,
                         0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
            const GLenum status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
            if (!gl_ok("resize owned RGBA8 framebuffer")) return fail();
            if (status != GL_FRAMEBUFFER_COMPLETE) {
                std::fprintf(stderr, "Incomplete frame framebuffer: 0x%x\n", status);
                return fail();
            }
            width_ = request.width;
            height_ = request.height;
        }
        glDrawBuffer(GL_COLOR_ATTACHMENT0);
        glReadBuffer(GL_COLOR_ATTACHMENT0);
        glViewport(0, 0, width_, height_);
        glDisable(GL_DITHER);
        glDisable(GL_BLEND);
        glDisable(GL_DEPTH_TEST);
        glDisable(GL_CULL_FACE);
        glDisable(GL_SCISSOR_TEST);
        glDisable(GL_FRAMEBUFFER_SRGB);
        glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
        return gl_ok("begin owned frame") ? true : fail();
    }

    bool render(const Request& request) {
        if (!begin_frame(request)) return false;
        glUseProgram(program_);
        glUniform2f(extent_, static_cast<GLfloat>(width_), static_cast<GLfloat>(height_));
        glUniform1f(phase_, static_cast<GLfloat>((request.active_us / 500000) & 1));
        glDrawArrays(GL_TRIANGLES, 0, 3);
        if (!gl_ok("requested frame draw")) return fail();
        return read_frame();
    }

    // Read only the owned target into owned top-down RGBA8 CPU storage. Foreign
    // read framebuffer and pack state are deliberately not retained.
    bool read_frame() {
        if (failed_ || closed_) return false;
        if (!ready_ || !width_ || !height_) return fail();
        if (!make_current()) return false;
        glBindFramebuffer(GL_READ_FRAMEBUFFER, fbo_);
        glReadBuffer(GL_COLOR_ATTACHMENT0);
        glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
        glPixelStorei(GL_PACK_ALIGNMENT, 1);
        glPixelStorei(GL_PACK_ROW_LENGTH, 0);
        glPixelStorei(GL_PACK_SKIP_ROWS, 0);
        glPixelStorei(GL_PACK_SKIP_PIXELS, 0);
        glReadPixels(0, 0, width_, height_, GL_RGBA, GL_UNSIGNED_BYTE, pixels_);
        if (!gl_ok("requested frame readback")) return fail();

        const std::size_t row_bytes = std::size_t(width_) * 4;
        for (unsigned y = 0; y < height_ / 2; ++y) {
            auto* top = pixels_ + std::size_t(y) * row_bytes;
            auto* bottom = pixels_ + std::size_t(height_ - 1 - y) * row_bytes;
            std::memcpy(row_, top, row_bytes);
            std::memcpy(top, bottom, row_bytes);
            std::memcpy(bottom, row_, row_bytes);
        }
        return true;
    }

    std::uint8_t* pixels() { return pixels_; }

    bool cleanup() {
        if (closed_) return cleanup_ok_;
        closed_ = true;
        bool current = false;
        if (context_ != EGL_NO_CONTEXT) {
            current = egl_check(eglMakeCurrent(display_, surface_, surface_, context_),
                                "make cleanup context current");
            if (!current) cleanup_ok_ = false;
        }
        if (current) {
            if (fbo_) glDeleteFramebuffers(1, &fbo_);
            if (texture_) glDeleteTextures(1, &texture_);
            if (vao_) glDeleteVertexArrays(1, &vao_);
            if (program_) glDeleteProgram(program_);
            if (fs_) glDeleteShader(fs_);
            if (vs_) glDeleteShader(vs_);
            if (!gl_ok("delete frame renderer objects")) cleanup_ok_ = false;
            if (!egl_check(eglMakeCurrent(display_, EGL_NO_SURFACE, EGL_NO_SURFACE,
                                          EGL_NO_CONTEXT), "unbind renderer context"))
                cleanup_ok_ = false;
        }
        if (context_ != EGL_NO_CONTEXT &&
            !egl_check(eglDestroyContext(display_, context_), "destroy renderer context"))
            cleanup_ok_ = false;
        if (surface_ != EGL_NO_SURFACE &&
            !egl_check(eglDestroySurface(display_, surface_), "destroy renderer pbuffer"))
            cleanup_ok_ = false;
        if (initialized_ && !egl_check(eglTerminate(display_), "terminate renderer display"))
            cleanup_ok_ = false;
        if (touched_ && !egl_check(eglReleaseThread(), "release renderer thread"))
            cleanup_ok_ = false;
        std::free(pixels_);
        pixels_ = nullptr;
        display_ = EGL_NO_DISPLAY;
        surface_ = EGL_NO_SURFACE;
        context_ = EGL_NO_CONTEXT;
        fbo_ = texture_ = vao_ = program_ = fs_ = vs_ = 0;
        ready_ = initialized_ = false;
        return cleanup_ok_;
    }

private:
    static bool gl_ok(const char* where) {
        bool ok = true;
        for (GLenum error; (error = glGetError()) != GL_NO_ERROR;) {
            std::fprintf(stderr, "GL error at %s: 0x%x\n", where, error);
            ok = false;
        }
        return ok;
    }
    static bool egl_check(EGLBoolean result, const char* where) {
        if (result) return true;
        std::fprintf(stderr, "EGL failure at %s: 0x%x\n", where, eglGetError());
        return false;
    }
    static bool compile(GLuint& shader, GLenum type, const char* source) {
        shader = glCreateShader(type);
        if (!shader) { gl_ok("create frame shader"); return false; }
        glShaderSource(shader, 1, &source, nullptr);
        glCompileShader(shader);
        GLint compiled = 0;
        glGetShaderiv(shader, GL_COMPILE_STATUS, &compiled);
        char log[2048]{};
        GLsizei size = 0;
        glGetShaderInfoLog(shader, sizeof(log) - 1, &size, log);
        if (size > 0) std::fprintf(stderr, "Frame shader log: %s\n", log);
        return gl_ok("compile frame shader") && compiled != 0;
    }
    bool fail() {
        failed_ = true;
        cleanup();
        return false;
    }
    bool initialize() {
        static const char* vertex =
            "#version 330 core\n"
            "void main(){ vec2 p=vec2((gl_VertexID<<1)&2,gl_VertexID&2);"
            "gl_Position=vec4(p*2.0-1.0,0.0,1.0); }\n";
        static const char* fragment =
            "#version 330 core\n"
            "uniform vec2 extent; uniform float phase; out vec4 color;\n"
            "void main(){ vec2 q=gl_FragCoord.xy/extent;"
            "color=vec4(step(0.5,q.x),step(0.5,q.y),phase,1.0); }\n";
        const EGLint desired[]{EGL_CONFIG_ID, 2, EGL_SURFACE_TYPE, EGL_PBUFFER_BIT,
                               EGL_RENDERABLE_TYPE, EGL_OPENGL_BIT, EGL_NONE};
        const EGLint fallback[]{EGL_SURFACE_TYPE, EGL_PBUFFER_BIT,
                                EGL_RENDERABLE_TYPE, EGL_OPENGL_BIT, EGL_NONE};
        const EGLint pbuffer[]{EGL_WIDTH, 16, EGL_HEIGHT, 16, EGL_NONE};
        const EGLint attributes[]{EGL_CONTEXT_MAJOR_VERSION_KHR, 3,
            EGL_CONTEXT_MINOR_VERSION_KHR, 3, EGL_CONTEXT_OPENGL_PROFILE_MASK_KHR,
            EGL_CONTEXT_OPENGL_CORE_PROFILE_BIT_KHR, EGL_NONE};
        touched_ = true;
        display_ = eglGetDisplay(EGL_DEFAULT_DISPLAY);
        if (display_ == EGL_NO_DISPLAY) {
            egl_check(EGL_FALSE, "get renderer display"); return false;
        }
        if (!egl_check(eglInitialize(display_, nullptr, nullptr), "initialize renderer display"))
            return false;
        initialized_ = true;
        if (!egl_check(eglBindAPI(EGL_OPENGL_API), "bind OpenGL API")) return false;
        EGLConfig config{};
        EGLint count = 0;
        if (!egl_check(eglChooseConfig(display_, desired, &config, 1, &count), "choose renderer config"))
            return false;
        if (!count && !egl_check(eglChooseConfig(display_, fallback, &config, 1, &count),
                                 "choose fallback renderer config")) return false;
        if (!count) { std::fprintf(stderr, "No PBUFFER/OPENGL EGL config\n"); return false; }
        surface_ = eglCreatePbufferSurface(display_, config, pbuffer);
        if (surface_ == EGL_NO_SURFACE) {
            egl_check(EGL_FALSE, "create renderer pbuffer"); return false;
        }
        context_ = eglCreateContext(display_, config, EGL_NO_CONTEXT, attributes);
        if (context_ == EGL_NO_CONTEXT) {
            egl_check(EGL_FALSE, "create renderer context"); return false;
        }
        if (!egl_check(eglMakeCurrent(display_, surface_, surface_, context_),
                       "initialize current renderer context")) return false;
        GLint major = 0, minor = 0, profile = 0;
        glGetIntegerv(GL_MAJOR_VERSION, &major);
        glGetIntegerv(GL_MINOR_VERSION, &minor);
        glGetIntegerv(GL_CONTEXT_PROFILE_MASK, &profile);
        if (!gl_ok("renderer context properties")) return false;
        if (major < 3 || (major == 3 && minor < 3) || !(profile & GL_CONTEXT_CORE_PROFILE_BIT)) {
            std::fprintf(stderr, "Need OpenGL >=3.3 core; got %d.%d mask=%x\n", major, minor, profile);
            return false;
        }
        pixels_ = static_cast<std::uint8_t*>(std::malloc(max_frame_bytes));
        if (!pixels_) { std::fprintf(stderr, "Frame staging allocation failed\n"); return false; }
        if (!compile(vs_, GL_VERTEX_SHADER, vertex) || !compile(fs_, GL_FRAGMENT_SHADER, fragment))
            return false;
        program_ = glCreateProgram();
        if (!program_) { gl_ok("create frame program"); return false; }
        glAttachShader(program_, vs_);
        glAttachShader(program_, fs_);
        glLinkProgram(program_);
        GLint linked = 0;
        glGetProgramiv(program_, GL_LINK_STATUS, &linked);
        char log[2048]{};
        GLsizei size = 0;
        glGetProgramInfoLog(program_, sizeof(log) - 1, &size, log);
        if (size > 0) std::fprintf(stderr, "Frame program log: %s\n", log);
        if (!gl_ok("link frame program") || !linked) return false;
        extent_ = glGetUniformLocation(program_, "extent");
        phase_ = glGetUniformLocation(program_, "phase");
        if (extent_ < 0 || phase_ < 0) {
            std::fprintf(stderr, "Missing frame shader uniforms\n"); return false;
        }
        glGenVertexArrays(1, &vao_);
        glGenTextures(1, &texture_);
        glBindTexture(GL_TEXTURE_2D, texture_);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glGenFramebuffers(1, &fbo_);
        glBindFramebuffer(GL_FRAMEBUFFER, fbo_);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture_, 0);
        if (!gl_ok("create reusable frame objects") || !vao_ || !texture_ || !fbo_) return false;
        ready_ = true;
        return true;
    }

    EGLDisplay display_ = EGL_NO_DISPLAY;
    EGLSurface surface_ = EGL_NO_SURFACE;
    EGLContext context_ = EGL_NO_CONTEXT;
    GLuint vs_ = 0, fs_ = 0, program_ = 0, vao_ = 0, texture_ = 0, fbo_ = 0;
    GLint extent_ = -1, phase_ = -1;
    std::uint16_t width_ = 0, height_ = 0;
    std::uint8_t* pixels_ = nullptr;
    std::uint8_t row_[7680]{};
    bool touched_ = false, initialized_ = false, ready_ = false;
    bool failed_ = false, closed_ = false, cleanup_ok_ = true;
};
} // namespace liveshell_frame
