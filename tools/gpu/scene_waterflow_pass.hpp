// Stock planar waterflow in a borrowed GL context. GPL-3.0.
#pragma once

#ifndef GL_GLEXT_PROTOTYPES
#define GL_GLEXT_PROTOTYPES 1
#endif
#include <GL/gl.h>
#include <GL/glext.h>

#include "../../src/liveshell_waterflow.hpp"
#include <string>

namespace liveshell_gpu_scene {

// Owns the GL program, VAO, FBO, and sampler. Call cleanup before context loss,
// or abandon_context afterward. The caller owns the level-zero RGBA8 textures
// and resets GL state after rendering. Input row zero stays in row zero.
class WaterflowPass {
public:
    WaterflowPass() = default;
    WaterflowPass(const WaterflowPass&) = delete;
    WaterflowPass& operator=(const WaterflowPass&) = delete;

    bool render_to(GLuint source, int width, int height, const liveshell_waterflow::Params& params,
                   double effectTime, GLuint flow, GLuint phase, GLuint destination, std::string& error,
                   const std::array<double, 2>& flowUvScale = {1, 1}) {
        error.clear();
        if (!source || !flow || !phase || !destination || width < 1 || height < 1 || width > 2048 || height > 2048)
            return reject(error, "Invalid Water Flow layout");
        if (source == destination || flow == destination || phase == destination)
            return reject(error, "Water Flow framebuffer feedback rejected");
        if (!liveshell_waterflow::prepare(params) || !std::isfinite(effectTime) ||
            !(flowUvScale[0] > 0 && flowUvScale[0] <= 1 && flowUvScale[1] > 0 && flowUvScale[1] <= 1))
            return reject(error, "Invalid Water Flow parameters, time, or flow map coordinates");
        if (!initialize(error) || !input(source, width, height, error) || !input(destination, width, height, error) ||
            !input(flow, 0, 0, error) || !input(phase, 0, 0, error)) return false;

        glBindFramebuffer(GL_FRAMEBUFFER, fbo_);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, destination, 0);
        glDrawBuffer(GL_COLOR_ATTACHMENT0);
        glReadBuffer(GL_COLOR_ATTACHMENT0);
        if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
            return reject(error, "Incomplete Water Flow framebuffer");
        glViewport(0, 0, width, height);
        for (GLenum state : {GL_BLEND, GL_DEPTH_TEST, GL_STENCIL_TEST, GL_CULL_FACE, GL_SCISSOR_TEST,
                             GL_DITHER, GL_FRAMEBUFFER_SRGB, GL_COLOR_LOGIC_OP, GL_RASTERIZER_DISCARD,
                             GL_SAMPLE_ALPHA_TO_COVERAGE, GL_SAMPLE_COVERAGE}) glDisable(state);
        glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
        glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
        glUseProgram(program_);
        glBindVertexArray(vao_);
        const GLuint inputs[] = {source, flow, phase};
        for (unsigned unit = 0; unit < 3; ++unit) {
            glActiveTexture(GL_TEXTURE0 + unit);
            glBindTexture(GL_TEXTURE_2D, inputs[unit]);
            glBindSampler(unit, sampler_);
        }

        const auto clock = liveshell_waterflow::frame(params, effectTime);
        glUniform1i(source_, 0);
        glUniform1i(flow_, 1);
        glUniform1i(phase_, 2);
        glUniform4f(cycles_, float(clock.cycles[0]), float(clock.cycles[1]),
                   float(clock.cycles[2]), float(clock.cycles[3]));
        glUniform2f(blend_, float(clock.blend[0]), float(clock.blend[1]));
        glUniform2f(flowUvScale_, float(flowUvScale[0]), float(flowUvScale[1]));
        glUniform1f(phaseScale_, float(params.phaseScale));
        glUniform1f(strength_, float(params.strength));
        if (!okay(error)) return false;
        glDrawArrays(GL_TRIANGLES, 0, 3);
        return okay(error);
    }

    bool cleanup(std::string& error) {
        error.clear();
        if (!program_ && !vao_ && !fbo_ && !sampler_) return true;
        if (fbo_) glDeleteFramebuffers(1, &fbo_);
        if (sampler_) glDeleteSamplers(1, &sampler_);
        if (vao_) glDeleteVertexArrays(1, &vao_);
        if (program_) glDeleteProgram(program_);
        abandon_context();
        return okay(error);
    }

    void abandon_context() noexcept {
        program_ = vao_ = fbo_ = sampler_ = 0;
        source_ = flow_ = phase_ = cycles_ = blend_ = flowUvScale_ = phaseScale_ = strength_ = -1;
    }

private:
    static constexpr const char* fragment() {
        return R"GLSL(#version 330 core
uniform sampler2D sourceImage, flowImage, phaseImage;
uniform vec4 cycles;
uniform vec2 pairBlend, flowUvScale;
uniform float phaseScale, strength;
out vec4 color;

vec4 bilinear(sampler2D image, vec2 uv, bool repeatWrap) {
    ivec2 size = textureSize(image, 0);
    vec2 texel = (repeatWrap ? fract(uv) : clamp(uv, 0., 1.)) * vec2(size) - .5;
    ivec2 base = ivec2(floor(texel));
    vec2 fraction = fract(texel);
    ivec2 lower = repeatWrap ? (base + size) % size : clamp(base, ivec2(0), size - 1);
    ivec2 upper = repeatWrap ? (lower + 1) % size : clamp(base + 1, ivec2(0), size - 1);
    vec4 a = texelFetch(image, lower, 0);
    vec4 b = texelFetch(image, ivec2(upper.x, lower.y), 0);
    vec4 c = texelFetch(image, ivec2(lower.x, upper.y), 0);
    vec4 d = texelFetch(image, upper, 0);
    return mix(mix(a, b, fraction.x), mix(c, d, fraction.x), fraction.y);
}

void main() {
    vec4 center = texelFetch(sourceImage, ivec2(gl_FragCoord.xy), 0);
    vec2 uv = gl_FragCoord.xy / vec2(textureSize(sourceImage, 0));
    vec2 flow = (bilinear(flowImage, uv * flowUvScale, false).rg - vec2(.498)) * 2.;
    float amount = length(flow);
    if (strength == 0. || amount == 0.) {
        color = center;
        return;
    }

    vec2 offset = flow * strength * .1;
    vec4 first = mix(bilinear(sourceImage, uv + offset * cycles.x, false),
                     bilinear(sourceImage, uv + offset * cycles.y, false), pairBlend.x);
    vec4 second = mix(bilinear(sourceImage, uv + offset * cycles.z, false),
                      bilinear(sourceImage, uv + offset * cycles.w, false), pairBlend.y);
    float phase = bilinear(phaseImage, uv * phaseScale, true).r;
    vec4 result = mix(center, mix(first, second, smoothstep(.2, .8, phase)), amount);
    color = floor(clamp(result, 0., 1.) * 255. + .5) / 255.;
}
)GLSL";
    }

    static bool reject(std::string& error, const char* reason) {
        error = reason;
        return false;
    }

    static bool okay(std::string& error) {
        bool success = true;
        while (glGetError() != GL_NO_ERROR) success = false;
        if (!success) error = "Water Flow OpenGL error";
        return success;
    }

    static GLuint compile(GLenum kind, const char* code, std::string& error) {
        const GLuint shader = glCreateShader(kind);
        if (!shader) {
            reject(error, "Could not create Water Flow shader");
            return 0;
        }
        glShaderSource(shader, 1, &code, nullptr);
        glCompileShader(shader);
        GLint compiled = 0;
        glGetShaderiv(shader, GL_COMPILE_STATUS, &compiled);
        if (compiled) return shader;
        char log[1024]{};
        glGetShaderInfoLog(shader, sizeof(log), nullptr, log);
        error = std::string("Water Flow shader compile failed: ") + log;
        glDeleteShader(shader);
        return 0;
    }

    bool initialize(std::string& error) {
        if (program_) return true;
        GLint major = 0, minor = 0;
        glGetIntegerv(GL_MAJOR_VERSION, &major);
        glGetIntegerv(GL_MINOR_VERSION, &minor);
        if (!okay(error) || major < 3 || (major == 3 && minor < 3))
            return reject(error, "Water Flow requires a current OpenGL 3.3 context");

        constexpr const char* vertex = "#version 330 core\n"
            "void main(){vec2 p=vec2((gl_VertexID<<1)&2,gl_VertexID&2);"
            "gl_Position=vec4(p*2.0-1.0,0,1);}";
        const GLuint vs = compile(GL_VERTEX_SHADER, vertex, error);
        if (!vs) return false;
        const GLuint fs = compile(GL_FRAGMENT_SHADER, fragment(), error);
        if (fs) {
            program_ = glCreateProgram();
            if (program_) {
                glAttachShader(program_, vs);
                glAttachShader(program_, fs);
                glLinkProgram(program_);
            }
            glDeleteShader(fs);
        }
        glDeleteShader(vs);
        if (!fs) return false;
        GLint linked = 0;
        if (program_) glGetProgramiv(program_, GL_LINK_STATUS, &linked);
        if (linked) {
            source_ = glGetUniformLocation(program_, "sourceImage");
            flow_ = glGetUniformLocation(program_, "flowImage");
            phase_ = glGetUniformLocation(program_, "phaseImage");
            cycles_ = glGetUniformLocation(program_, "cycles");
            blend_ = glGetUniformLocation(program_, "pairBlend");
            flowUvScale_ = glGetUniformLocation(program_, "flowUvScale");
            phaseScale_ = glGetUniformLocation(program_, "phaseScale");
            strength_ = glGetUniformLocation(program_, "strength");
            glGenVertexArrays(1, &vao_);
            glGenFramebuffers(1, &fbo_);
            glGenSamplers(1, &sampler_);
            if (sampler_) {
                glSamplerParameteri(sampler_, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
                glSamplerParameteri(sampler_, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
            }
        }
        if (okay(error) && linked && vao_ && fbo_ && sampler_ && source_ >= 0 && flow_ >= 0 && phase_ >= 0 &&
            cycles_ >= 0 && blend_ >= 0 && flowUvScale_ >= 0 && phaseScale_ >= 0 && strength_ >= 0) return true;
        if (error.empty()) {
            char log[1024]{};
            if (program_ && !linked) glGetProgramInfoLog(program_, sizeof(log), nullptr, log);
            error = std::string("Could not initialize Water Flow pass: ") + log;
        }
        std::string ignored;
        cleanup(ignored);
        return false;
    }

    static bool input(GLuint texture, int width, int height, std::string& error) {
        if (!glIsTexture(texture)) return reject(error, "Invalid Water Flow texture");
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, texture);
        GLint w = 0, h = 0, format = 0, base = 0, swizzle[4]{};
        glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_WIDTH, &w);
        glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_HEIGHT, &h);
        glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_INTERNAL_FORMAT, &format);
        glGetTexParameteriv(GL_TEXTURE_2D, GL_TEXTURE_BASE_LEVEL, &base);
        glGetTexParameteriv(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_RGBA, swizzle);
        if (!okay(error)) return false;
        if (w < 1 || h < 1 || w > 2048 || h > 2048 || format != GL_RGBA8 || base != 0 ||
            swizzle[0] != GL_RED || swizzle[1] != GL_GREEN || swizzle[2] != GL_BLUE || swizzle[3] != GL_ALPHA ||
            (width && (w != width || h != height))) return reject(error, "Invalid Water Flow texture layout");
        return true;
    }

    GLuint program_ = 0, vao_ = 0, fbo_ = 0, sampler_ = 0;
    GLint source_ = -1, flow_ = -1, phase_ = -1, cycles_ = -1, blend_ = -1;
    GLint flowUvScale_ = -1, phaseScale_ = -1, strength_ = -1;
};

} // namespace liveshell_gpu_scene
