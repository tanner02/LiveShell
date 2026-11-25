// Scaled 3/7/13 kernel manual-linear RGBA8 blur in a borrowed OpenGL 3.3 context. GPL-3.0.
#pragma once
#ifndef GL_GLEXT_PROTOTYPES
#define GL_GLEXT_PROTOTYPES 1
#endif
#include <GL/gl.h>
#include <GL/glext.h>
#include <cstddef>
#include <cmath>
#include <cstdint>
#include <initializer_list>
#include <string>

namespace liveshell_gpu_scene {
// One owner thread/current borrowed context. Owns program, VAO, sampler, FBO;
// borrows distinct source-sized level-zero RGBA8 textures, identity swizzle,
// base level zero, extents 1..2048. No readback/borrowed texture mutation/flip.
// Filtered channels, including hidden RGB, are rounded half-up per pass.
// Alpha can retain the input pixel's original byte on each pass.
// Destructor performs NO GL. cleanup requires the live context; after context
// loss call abandon_context. Caller resets GL state after every call, including
// failures, as with the existing scene passes. Counts diagnose issued draws.
class PreciseBlurPass {
public:
    PreciseBlurPass() = default;
    ~PreciseBlurPass() = default;
    PreciseBlurPass(const PreciseBlurPass&) = delete;
    PreciseBlurPass& operator=(const PreciseBlurPass&) = delete;
    PreciseBlurPass(PreciseBlurPass&&) = delete;
    PreciseBlurPass& operator=(PreciseBlurPass&&) = delete;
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
            return reject(error, "PreciseBlur requires current OpenGL 3.3 context");
        const char* vertex = "#version 330 core\n"
            "void main(){vec2 p=vec2((gl_VertexID<<1)&2,gl_VertexID&2);"
            "gl_Position=vec4(p*2.-1.,0,1);}";
        const char* fragment = R"GLSL(#version 330 core
uniform sampler2D sourceImage;
uniform ivec2 stepAxis;
uniform int kernelSize;
uniform float sampleScale;
uniform bool preserveAlpha;
out vec4 color;
vec4 bytesAt(ivec2 p) {
    ivec2 hi=textureSize(sourceImage,0)-ivec2(1);
    return floor(texelFetch(sourceImage,clamp(p,ivec2(0),hi),0)*255.0+0.5);
}
vec4 linearAt(ivec2 p,float offset) {
    float displacement=offset*sampleScale;
    int lo=int(floor(displacement));
    float fraction=displacement-float(lo);
    return mix(bytesAt(p+stepAxis*lo),bytesAt(p+stepAxis*(lo+1)),fraction);
}
void main() {
    ivec2 p=ivec2(gl_FragCoord.xy);
    vec4 sum=vec4(0.0);
    if(kernelSize==3) {
        sum=linearAt(p,1.0)*0.25+linearAt(p,0.0)*0.5+linearAt(p,-1.0)*0.25;
    } else if(kernelSize==7) {
        sum=linearAt(p,2.3515644035337887)*0.2028175528299753
            +linearAt(p,0.469433779698372)*0.4044856614512112
            +linearAt(p,-1.4091998770852121)*0.3213933537319605
            +linearAt(p,-3.0)*0.0713034319868530;
    } else {
        sum=linearAt(p,0.0)*0.1976406528809576
            +linearAt(p,1.4091998770852122)*0.2959855056006557
            +linearAt(p,-1.4091998770852122)*0.2959855056006557
            +linearAt(p,3.2979348079914822)*0.0935333619980593
            +linearAt(p,-3.2979348079914822)*0.0935333619980593
            +linearAt(p,5.2062900776825969)*0.0116608059608062
            +linearAt(p,-5.2062900776825969)*0.0116608059608062;
    }
    if(preserveAlpha) sum.a=bytesAt(p).a;
    color=clamp(floor(sum+0.5),0.0,255.0)/255.0;
})GLSL";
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
                error = std::string("PreciseBlur shader link failed: ") + log;
            }
            release_failed(); return false;
        }
        source_ = glGetUniformLocation(program_, "sourceImage");
        axis_ = glGetUniformLocation(program_, "stepAxis");
        kernel_ = glGetUniformLocation(program_, "kernelSize");
        scale_ = glGetUniformLocation(program_, "sampleScale");
        preserveAlpha_ = glGetUniformLocation(program_, "preserveAlpha");
        glGenVertexArrays(1, &vao_); glGenSamplers(1, &sampler_); glGenFramebuffers(1, &fbo_);
        glSamplerParameteri(sampler_, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glSamplerParameteri(sampler_, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glSamplerParameteri(sampler_, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glSamplerParameteri(sampler_, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        if (!ok(error) || resource_count() != 4 || source_ < 0 || axis_ < 0 || kernel_ < 0 ||
            scale_ < 0 || preserveAlpha_ < 0) {
            if (error.empty()) error = "PreciseBlur resource initialization failed";
            release_failed(); return false;
        }
        return true;
    }
    bool render_to(GLuint source, int width, int height, bool vertical, int kernel, double scale,
                   GLuint destination, std::string& error, bool preserveAlpha = false) {
        error.clear();
        if ((kernel != 3 && kernel != 7 && kernel != 13) ||
            !std::isfinite(scale) || scale < 0.01 || scale > 2.0)
            return reject(error, "Invalid PreciseBlur kernel or scale");
        if (!source || !destination || width < 1 || height < 1 || width > 2048 || height > 2048)
            return reject(error, "Invalid PreciseBlur extent or texture name");
        if (source == destination) return reject(error, "PreciseBlur framebuffer feedback rejected");
        if (!input(source, width, height, error) || !input(destination, width, height, error)) return false;
        if (!initialize(error)) return false;
        glBindFramebuffer(GL_FRAMEBUFFER, fbo_);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, destination, 0);
        glDrawBuffer(GL_COLOR_ATTACHMENT0); glReadBuffer(GL_COLOR_ATTACHMENT0);
        if (!ok(error) || glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
            return reject(error, "PreciseBlur destination framebuffer incomplete");
        glViewport(0, 0, width, height);
        for (GLenum state : {GL_BLEND, GL_DEPTH_TEST, GL_STENCIL_TEST, GL_CULL_FACE, GL_SCISSOR_TEST,
             GL_DITHER, GL_FRAMEBUFFER_SRGB, GL_COLOR_LOGIC_OP, GL_RASTERIZER_DISCARD,
             GL_SAMPLE_ALPHA_TO_COVERAGE, GL_SAMPLE_COVERAGE}) glDisable(state);
        glPolygonMode(GL_FRONT_AND_BACK, GL_FILL); glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
        glUseProgram(program_); glBindVertexArray(vao_);
        glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, source); glBindSampler(0, sampler_);
        glUniform1i(source_, 0); glUniform2i(axis_, vertical ? 0 : 1, vertical ? 1 : 0);
        glUniform1i(kernel_, kernel); glUniform1f(scale_, static_cast<float>(scale));
        glUniform1i(preserveAlpha_, preserveAlpha ? 1 : 0);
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
    void abandon_context() noexcept {
        program_ = vao_ = sampler_ = fbo_ = 0;
        source_ = axis_ = kernel_ = scale_ = preserveAlpha_ = -1;
    }
private:
    void release_failed() { std::string ignored; cleanup(ignored); }
    static bool reject(std::string& error, const char* why) { error = why; return false; }
    static bool ok(std::string& error) {
        bool good = true; while (glGetError() != GL_NO_ERROR) good = false;
        if (!good) error = "PreciseBlur OpenGL error";
        return good;
    }
    static GLuint shader(GLenum type, const char* text, std::string& error) {
        const GLuint id = glCreateShader(type);
        if (!id) { reject(error, "PreciseBlur shader creation failed"); return 0; }
        glShaderSource(id, 1, &text, nullptr); glCompileShader(id);
        GLint compiled = 0; glGetShaderiv(id, GL_COMPILE_STATUS, &compiled);
        if (!compiled || !ok(error)) {
            char log[1024]{}; glGetShaderInfoLog(id, sizeof(log), nullptr, log);
            error = std::string("PreciseBlur shader compile failed: ") + log; glDeleteShader(id); return 0;
        }
        return id;
    }
    static bool input(GLuint texture, int width, int height, std::string& error) {
        if (!glIsTexture(texture)) return reject(error, "Invalid PreciseBlur texture");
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
            return reject(error, "Invalid PreciseBlur texture layout");
        return true;
    }
    GLuint program_ = 0, vao_ = 0, sampler_ = 0, fbo_ = 0;
    GLint source_ = -1, axis_ = -1, kernel_ = -1, scale_ = -1, preserveAlpha_ = -1;
    std::uint64_t draws_ = 0; // Lifetime count survives cleanup/abandon.
};
} // namespace liveshell_gpu_scene
