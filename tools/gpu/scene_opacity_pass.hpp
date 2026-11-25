// Authored opacity effect in a borrowed OpenGL 3.3 context. GPL-3.0.
#pragma once
#ifndef GL_GLEXT_PROTOTYPES
#define GL_GLEXT_PROTOTYPES 1
#endif
#include <GL/gl.h>
#include <GL/glext.h>
#include <algorithm>
#include <cmath>
#include <limits>
#include <string>

namespace liveshell_gpu_scene {
// One owner thread, same borrowed context current for every GL operation.
// No context ownership or readback. Inputs: level-zero RGBA8 2D textures,
// at most 2048 per axis, with base level zero and identity RGBA swizzle.
// Owns one program, VAO, sampler,
// source-size RGBA8 texture and FBO (at most 16 MiB), no CPU pixel cache.
// The borrowed result becomes invalid after the next render/cleanup/context loss.
// render_to writes a caller-allocated destination, valid until the caller changes it.
// Row zero retains uploaded source row zero; no vertical flip or RGB resampling.
// Caller must reset framebuffer/read-draw buffer, viewport, program, VAO,
// active texture, texture/sampler bindings on units 0/1, unpack buffer, polygon
// mode, color mask, blend/depth/stencil/cull/scissor/dither/sRGB/logic-op/
// rasterizer-discard state. Input texture parameters are never modified.
// cleanup requires the live context. After context destruction abandon_context
// only. Destructor performs no GL calls. These operations are explicit.
class OpacityPass {
public:
    OpacityPass() = default;
    ~OpacityPass() = default;
    OpacityPass(const OpacityPass&) = delete;
    OpacityPass& operator=(const OpacityPass&) = delete;
    OpacityPass(OpacityPass&&) = delete;
    OpacityPass& operator=(OpacityPass&&) = delete;

    bool initialize(std::string& error) {
        error.clear();
        if (program_) return true;
        GLint major = 0, minor = 0;
        glGetIntegerv(GL_MAJOR_VERSION, &major); glGetIntegerv(GL_MINOR_VERSION, &minor);
        if (!ok(error) || major < 3 || (major == 3 && minor < 3))
            return reject(error, "Opacity requires a current OpenGL 3.3 context");
        const char* vertex = "#version 330 core\n"
            "void main(){vec2 p=vec2((gl_VertexID<<1)&2,gl_VertexID&2);"
            "gl_Position=vec4(p*2.0-1.0,0,1);}";
        const char* fragment = "#version 330 core\n"
            "uniform sampler2D sourceImage,maskImage;uniform bool masked;"
            "uniform float alpha;out vec4 color;"
            "float coverage(vec2 uv){"
            "ivec2 n=textureSize(maskImage,0);vec2 p=uv*vec2(n)-0.5;"
            "ivec2 a=ivec2(floor(p));vec2 f=fract(p);"
            "float r00=texelFetch(maskImage,clamp(a,ivec2(0),n-1),0).r;"
            "float r10=texelFetch(maskImage,clamp(a+ivec2(1,0),ivec2(0),n-1),0).r;"
            "float r01=texelFetch(maskImage,clamp(a+ivec2(0,1),ivec2(0),n-1),0).r;"
            "float r11=texelFetch(maskImage,clamp(a+ivec2(1),ivec2(0),n-1),0).r;"
            "return mix(mix(r00,r10,f.x),mix(r01,r11,f.x),f.y); }"
            "void main(){vec4 s=texelFetch(sourceImage,ivec2(gl_FragCoord.xy),0);"
            "vec2 uv=gl_FragCoord.xy/vec2(textureSize(sourceImage,0));"
            "float m=masked?coverage(uv):1.0;"
            "color=vec4(s.rgb,clamp((s.a*alpha)*m,0.0,1.0));}";
        GLuint vs = shader(GL_VERTEX_SHADER, vertex, error);
        GLuint fs = vs ? shader(GL_FRAGMENT_SHADER, fragment, error) : 0;
        if (vs && fs) {
            program_ = glCreateProgram();
            glAttachShader(program_, vs); glAttachShader(program_, fs); glLinkProgram(program_);
        }
        if (vs) glDeleteShader(vs);
        if (fs) glDeleteShader(fs);
        GLint linked = 0;
        if (program_) glGetProgramiv(program_, GL_LINK_STATUS, &linked);
        if (!linked || !ok(error)) {
            if (error.empty()) {
                char log[1024]{};
                if (program_) glGetProgramInfoLog(program_, sizeof(log), nullptr, log);
                error = std::string("Opacity shader link failed: ") + log;
            }
            std::string ignored; cleanup(ignored); return false;
        }
        source_ = glGetUniformLocation(program_, "sourceImage");
        mask_ = glGetUniformLocation(program_, "maskImage");
        masked_ = glGetUniformLocation(program_, "masked");
        alpha_ = glGetUniformLocation(program_, "alpha");
        glGenVertexArrays(1, &vao_); glGenSamplers(1, &sampler_);
        glSamplerParameteri(sampler_, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glSamplerParameteri(sampler_, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glSamplerParameteri(sampler_, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glSamplerParameteri(sampler_, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glGenTextures(1, &texture_);
        glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, texture_);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glGenFramebuffers(1, &fbo_); glBindFramebuffer(GL_FRAMEBUFFER, fbo_);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture_, 0);
        if (!ok(error) || !vao_ || !sampler_ || !texture_ || !fbo_ || source_ < 0 || mask_ < 0 || masked_ < 0 || alpha_ < 0) {
            if (error.empty()) error = "Opacity resource initialization failed";
            std::string ignored; cleanup(ignored); return false;
        }
        return true;
    }

    bool render(GLuint source, int width, int height, double alpha, GLuint mask,
                GLuint& result, std::string& error) {
        result = 0; error.clear();
        if (!source || width < 1 || height < 1 || width > 2048 || height > 2048 || !std::isfinite(alpha))
            return reject(error, "Invalid opacity layout or alpha");
        if (texture_ && (source == texture_ || mask == texture_))
            return reject(error, "Opacity framebuffer feedback rejected");
        if (!input(source, width, height, error) || (mask && !input(mask, 0, 0, error))) return false;
        if (!initialize(error)) return false;
        glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, texture_);
        glBindFramebuffer(GL_FRAMEBUFFER, fbo_);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture_, 0);
        if (width != width_ || height != height_) {
            glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
            if (!ok(error) || glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
                return reject(error, "Opacity framebuffer allocation failed");
            width_ = width; height_ = height;
        }
        if (!draw(source, width, height, alpha, mask, error)) return false;
        result = texture_; return true;
    }

    // Destination storage belongs to the caller; no allocation or parameter
    // changes are performed on it. All layouts and feedback are checked before
    // attachment/drawing, so preflight failure preserves destination pixels.
    bool render_to(GLuint source, int width, int height, double alpha, GLuint mask,
                   GLuint destination, std::string& error) {
        error.clear();
        if (!source || !destination || width < 1 || height < 1 || width > 2048 || height > 2048 || !std::isfinite(alpha))
            return reject(error, "Invalid opacity layout or alpha");
        if (destination == source || (mask && destination == mask))
            return reject(error, "Opacity framebuffer feedback rejected");
        if (!input(source, width, height, error) || (mask && !input(mask, 0, 0, error)) ||
            !input(destination, width, height, error)) return false;
        if (!initialize(error)) return false;
        glBindFramebuffer(GL_FRAMEBUFFER, fbo_);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, destination, 0);
        if (!ok(error) || glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
            return reject(error, "Opacity destination framebuffer incomplete");
        return draw(source, width, height, alpha, mask, error);
    }

    bool render(GLuint source, int width, int height, double alpha,
                GLuint& result, std::string& error) {
        return render(source, width, height, alpha, 0, result, error);
    }

    bool cleanup(std::string& error) {
        error.clear();
        if (!program_ && !vao_ && !sampler_ && !texture_ && !fbo_) return true;
        if (fbo_) glDeleteFramebuffers(1, &fbo_);
        if (texture_) glDeleteTextures(1, &texture_);
        if (sampler_) glDeleteSamplers(1, &sampler_);
        if (vao_) glDeleteVertexArrays(1, &vao_);
        if (program_) glDeleteProgram(program_);
        abandon_context(); return ok(error);
    }
    void abandon_context() noexcept {
        program_ = vao_ = sampler_ = texture_ = fbo_ = 0;
        width_ = height_ = 0; source_ = mask_ = masked_ = alpha_ = -1;
    }
private:
    bool draw(GLuint source, int width, int height, double alpha, GLuint mask, std::string& error) {
        glDrawBuffer(GL_COLOR_ATTACHMENT0); glReadBuffer(GL_COLOR_ATTACHMENT0);
        glViewport(0, 0, width, height);
        for (GLenum state : {GL_BLEND, GL_DEPTH_TEST, GL_STENCIL_TEST, GL_CULL_FACE,
                            GL_SCISSOR_TEST, GL_DITHER, GL_FRAMEBUFFER_SRGB,
                            GL_COLOR_LOGIC_OP, GL_RASTERIZER_DISCARD}) glDisable(state);
        glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
        glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
        glUseProgram(program_); glBindVertexArray(vao_);
        glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, source); glBindSampler(0, sampler_);
        glActiveTexture(GL_TEXTURE1); glBindTexture(GL_TEXTURE_2D, mask); glBindSampler(1, sampler_);
        glUniform1i(source_, 0); glUniform1i(mask_, 1); glUniform1i(masked_, mask != 0);
        // Preserve alpha > 1; only conversion range is bounded, before final
        // per-pixel clamp. Nonnegative normalized source/mask cannot overflow.
        const double limit = std::numeric_limits<float>::max();
        glUniform1f(alpha_, static_cast<float>(std::max(-limit, std::min(limit, alpha))));
        if (!ok(error)) return false;
        glDrawArrays(GL_TRIANGLES, 0, 3);
        if (!ok(error)) return false;
        return true;
    }

    static bool reject(std::string& error, const char* text) { error = text; return false; }
    static bool ok(std::string& error) {
        bool success = true;
        while (glGetError() != GL_NO_ERROR) success = false;
        if (!success) error = "Opacity OpenGL error";
        return success;
    }
    static GLuint shader(GLenum type, const char* source, std::string& error) {
        GLuint value = glCreateShader(type);
        if (!value) { reject(error, "Opacity shader creation failed"); return 0; }
        glShaderSource(value, 1, &source, nullptr); glCompileShader(value);
        GLint compiled = 0; glGetShaderiv(value, GL_COMPILE_STATUS, &compiled);
        if (!compiled || !ok(error)) {
            char log[1024]{}; glGetShaderInfoLog(value, sizeof(log), nullptr, log);
            error = std::string("Opacity shader compile failed: ") + log;
            glDeleteShader(value); return 0;
        }
        return value;
    }
    static bool input(GLuint texture, int width, int height, std::string& error) {
        if (!glIsTexture(texture)) return reject(error, "Invalid opacity texture");
        glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, texture);
        GLint w = 0, h = 0, format = 0, base = 0, swizzle[4]{};
        glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_WIDTH, &w);
        glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_HEIGHT, &h);
        glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_INTERNAL_FORMAT, &format);
        glGetTexParameteriv(GL_TEXTURE_2D, GL_TEXTURE_BASE_LEVEL, &base);
        glGetTexParameteriv(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_RGBA, swizzle);
        if (!ok(error)) return false;
        if (w < 1 || h < 1 || w > 2048 || h > 2048 || format != GL_RGBA8 || base != 0 ||
            swizzle[0] != GL_RED || swizzle[1] != GL_GREEN ||
            swizzle[2] != GL_BLUE || swizzle[3] != GL_ALPHA ||
            (width && (w != width || h != height))) return reject(error, "Invalid opacity texture layout");
        return true;
    }
    GLuint program_ = 0, vao_ = 0, sampler_ = 0, texture_ = 0, fbo_ = 0;
    GLint source_ = -1, mask_ = -1, masked_ = -1, alpha_ = -1;
    int width_ = 0, height_ = 0;
};
} // namespace liveshell_gpu_scene
