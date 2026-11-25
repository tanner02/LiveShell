// Integer 3-tap RGBA8 blur in a borrowed OpenGL 3.3 context. GPL-3.0.
#pragma once
#ifndef GL_GLEXT_PROTOTYPES
#define GL_GLEXT_PROTOTYPES 1
#endif
#include <GL/gl.h>
#include <GL/glext.h>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <string>

namespace liveshell_gpu_scene {
// One owner thread/current borrowed context. Owns program, VAO, sampler, FBO;
// borrows distinct source-sized level-zero RGBA8 textures, identity swizzle,
// base level zero, extents 1..2048. No readback/borrowed texture mutation/flip.
// All channels, including alpha and hidden RGB, are rounded half-up per pass.
// Destructor performs NO GL. cleanup requires the live context; after context
// loss call abandon_context. Caller resets GL state after every call, including
// failures, as with the existing scene passes. Counts diagnose issued draws.
class Blur3Pass {
public:
    Blur3Pass() = default;
    ~Blur3Pass() = default;
    Blur3Pass(const Blur3Pass&) = delete;
    Blur3Pass& operator=(const Blur3Pass&) = delete;
    Blur3Pass(Blur3Pass&&) = delete;
    Blur3Pass& operator=(Blur3Pass&&) = delete;
    std::uint64_t draw_count() const noexcept { return draws_; }
    std::size_t resource_count() const noexcept {
        return std::size_t(program_ != 0) + std::size_t(vao_ != 0) +
            std::size_t(sampler_ != 0) + std::size_t(fbo_ != 0);
    }
    bool initialize(std::string& error) {
        error.clear();
        if (program_) return true;
        GLint major = 0, minor = 0;
        glGetIntegerv(GL_MAJOR_VERSION, &major); glGetIntegerv(GL_MINOR_VERSION, &minor);
        if (!ok(error) || major < 3 || (major == 3 && minor < 3))
            return reject(error, "Blur3 requires current OpenGL 3.3 context");
        const char* vertex = "#version 330 core\n"
            "void main(){vec2 p=vec2((gl_VertexID<<1)&2,gl_VertexID&2);"
            "gl_Position=vec4(p*2.-1.,0,1);}";
        const char* fragment = "#version 330 core\n"
            "uniform sampler2D sourceImage;uniform ivec2 stepAxis;out vec4 color;"
            "uvec4 bytesAt(ivec2 p){ivec2 hi=textureSize(sourceImage,0)-ivec2(1);"
            "return uvec4(floor(texelFetch(sourceImage,clamp(p,ivec2(0),hi),0)*255.+.5));}"
            "void main(){ivec2 p=ivec2(gl_FragCoord.xy);"
            "uvec4 sum=bytesAt(p-stepAxis)+2u*bytesAt(p)+bytesAt(p+stepAxis);"
            "uvec4 b=(sum+uvec4(2u))/4u;color=vec4(b)/255.;}";
        const GLuint vs = shader(GL_VERTEX_SHADER, vertex, error);
        const GLuint fs = vs ? shader(GL_FRAGMENT_SHADER, fragment, error) : 0;
        if (vs && fs) {
            program_ = glCreateProgram(); glAttachShader(program_, vs);
            glAttachShader(program_, fs); glLinkProgram(program_);
        }
        if (vs) glDeleteShader(vs);
        if (fs) glDeleteShader(fs);
        GLint linked = 0;
        if (program_) glGetProgramiv(program_, GL_LINK_STATUS, &linked);
        if (!linked || !ok(error)) {
            if (error.empty()) {
                char log[1024]{};
                if (program_) glGetProgramInfoLog(program_, sizeof(log), nullptr, log);
                error = std::string("Blur3 shader link failed: ") + log;
            }
            release_failed(); return false;
        }
        source_ = glGetUniformLocation(program_, "sourceImage");
        axis_ = glGetUniformLocation(program_, "stepAxis");
        glGenVertexArrays(1, &vao_); glGenSamplers(1, &sampler_); glGenFramebuffers(1, &fbo_);
        glSamplerParameteri(sampler_, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glSamplerParameteri(sampler_, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glSamplerParameteri(sampler_, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glSamplerParameteri(sampler_, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        if (!ok(error) || resource_count() != 4 || source_ < 0 || axis_ < 0) {
            if (error.empty()) error = "Blur3 resource initialization failed";
            release_failed(); return false;
        }
        return true;
    }
    bool render_to(GLuint source, int width, int height, bool vertical,
                   GLuint destination, std::string& error) {
        error.clear();
        if (!source || !destination || width < 1 || height < 1 || width > 2048 || height > 2048)
            return reject(error, "Invalid Blur3 extent or texture name");
        if (source == destination) return reject(error, "Blur3 framebuffer feedback rejected");
        if (!input(source, width, height, error) || !input(destination, width, height, error)) return false;
        if (!initialize(error)) return false;
        glBindFramebuffer(GL_FRAMEBUFFER, fbo_);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, destination, 0);
        glDrawBuffer(GL_COLOR_ATTACHMENT0); glReadBuffer(GL_COLOR_ATTACHMENT0);
        if (!ok(error) || glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
            return reject(error, "Blur3 destination framebuffer incomplete");
        glViewport(0, 0, width, height);
        for (GLenum state : {GL_BLEND, GL_DEPTH_TEST, GL_STENCIL_TEST, GL_CULL_FACE, GL_SCISSOR_TEST,
             GL_DITHER, GL_FRAMEBUFFER_SRGB, GL_COLOR_LOGIC_OP, GL_RASTERIZER_DISCARD,
             GL_SAMPLE_ALPHA_TO_COVERAGE, GL_SAMPLE_COVERAGE}) glDisable(state);
        glPolygonMode(GL_FRONT_AND_BACK, GL_FILL); glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
        glUseProgram(program_); glBindVertexArray(vao_);
        glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, source); glBindSampler(0, sampler_);
        glUniform1i(source_, 0); glUniform2i(axis_, vertical ? 0 : 1, vertical ? 1 : 0);
        if (!ok(error)) return false;
        glDrawArrays(GL_TRIANGLES, 0, 3); ++draws_;
        return ok(error);
    }
    bool cleanup(std::string& error) {
        error.clear();
        if (!resource_count()) return true;
        if (fbo_) glDeleteFramebuffers(1, &fbo_);
        if (sampler_) glDeleteSamplers(1, &sampler_);
        if (vao_) glDeleteVertexArrays(1, &vao_);
        if (program_) glDeleteProgram(program_);
        abandon_context(); return ok(error);
    }
    void abandon_context() noexcept { program_ = vao_ = sampler_ = fbo_ = 0; source_ = axis_ = -1; }
private:
    void release_failed() { std::string ignored; cleanup(ignored); }
    static bool reject(std::string& error, const char* why) { error = why; return false; }
    static bool ok(std::string& error) {
        bool good = true; while (glGetError() != GL_NO_ERROR) good = false;
        if (!good) error = "Blur3 OpenGL error";
        return good;
    }
    static GLuint shader(GLenum type, const char* text, std::string& error) {
        const GLuint id = glCreateShader(type);
        if (!id) { reject(error, "Blur3 shader creation failed"); return 0; }
        glShaderSource(id, 1, &text, nullptr); glCompileShader(id);
        GLint compiled = 0; glGetShaderiv(id, GL_COMPILE_STATUS, &compiled);
        if (!compiled || !ok(error)) {
            char log[1024]{}; glGetShaderInfoLog(id, sizeof(log), nullptr, log);
            error = std::string("Blur3 shader compile failed: ") + log; glDeleteShader(id); return 0;
        }
        return id;
    }
    static bool input(GLuint texture, int width, int height, std::string& error) {
        if (!glIsTexture(texture)) return reject(error, "Invalid Blur3 texture");
        glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, texture);
        GLint w = 0, h = 0, format = 0, base = 0, swizzle[4]{};
        glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_WIDTH, &w);
        glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_HEIGHT, &h);
        glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_INTERNAL_FORMAT, &format);
        glGetTexParameteriv(GL_TEXTURE_2D, GL_TEXTURE_BASE_LEVEL, &base);
        glGetTexParameteriv(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_RGBA, swizzle);
        if (!ok(error)) return false;
        if (w != width || h != height || format != GL_RGBA8 || base != 0 ||
            swizzle[0] != GL_RED || swizzle[1] != GL_GREEN || swizzle[2] != GL_BLUE || swizzle[3] != GL_ALPHA)
            return reject(error, "Invalid Blur3 texture layout");
        return true;
    }
    GLuint program_ = 0, vao_ = 0, sampler_ = 0, fbo_ = 0;
    GLint source_ = -1, axis_ = -1;
    std::uint64_t draws_ = 0; // Lifetime count survives cleanup/abandon.
};
} // namespace liveshell_gpu_scene
