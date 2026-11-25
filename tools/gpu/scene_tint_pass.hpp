// Source-texture-space Tint and texture Blend in a borrowed OpenGL context. GPL-3.0.
#pragma once
#include "scene_color_blend_glsl.hpp"

#ifndef GL_GLEXT_PROTOTYPES
#define GL_GLEXT_PROTOTYPES 1
#endif
#include <GL/gl.h>
#include <GL/glext.h>

#include "../../src/liveshell_tint.hpp"
#include "../../src/liveshell_texture_blend.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <string>

namespace liveshell_gpu_scene {

// Caller-owned source, destination, mask and overlay are level-zero RGBA8
// textures. Call cleanup with the context current, or abandon_context after
// context loss. The caller controls restoration of GL state.
class TintPass {
public:
    TintPass() = default;
    TintPass(const TintPass&) = delete;
    TintPass& operator=(const TintPass&) = delete;

    bool render_to(GLuint source, int width, int height, const liveshell_tint::Params& params,
                   GLuint mask, GLuint destination, std::string& error,
                   const std::array<double, 2>& maskUvScale = {1, 1}) {
        error.clear();
        if (!liveshell_tint::valid(params)) return reject(error, "Invalid Tint parameters");
        if (!prepare(source, width, height, mask, destination, params.blendMode, maskUvScale, error)) return false;
        glUniform1i(textured_, GL_FALSE);
        glUniform1i(opaqueNormal_, params.opaqueNormal);
        const auto tintChannel = [](double value) {
            // A nonzero authored value stays nonzero for Color Burn.
            return value == 0. ? 0.f : std::max(float(value), std::numeric_limits<float>::min());
        };
        glUniform4f(tint_, tintChannel(params.color[0]), tintChannel(params.color[1]),
                          tintChannel(params.color[2]), float(params.opacity));
        // Computing these before float conversion preserves the endpoints where
        // Dodge, Vivid Light and Reflect change branches.
        glUniform3f(tintComplement_, float(1. - params.color[0]), float(1. - params.color[1]),
                                     float(1. - params.color[2]));
        if (params.blendMode >= 26 && params.blendMode <= 29) {
            const auto hs = liveshell_color_blend::hue_saturation(params.color);
            glUniform3f(tintHsl_, float(hs[0]), float(hs[1]), float(liveshell_color_blend::lightness(params.color)));
        }
        if (params.blendMode == 17)
            glUniform3f(hardMix_, hard_mix_cutover(params.color[0]), hard_mix_cutover(params.color[1]),
                        hard_mix_cutover(params.color[2]));
        return draw(error);
    }

    bool render_texture_to(GLuint source, int width, int height, const liveshell_texture_blend::Params& params,
                           GLuint overlay, GLuint destination, std::string& error,
                           const std::array<double, 2>& textureUvScale = {1, 1}) {
        error.clear();
        if (!overlay || !liveshell_texture_blend::valid(params))
            return reject(error, "Invalid texture Blend parameters or overlay");
        if (!prepare(source, width, height, overlay, destination, params.blendMode, textureUvScale, error)) return false;
        glUniform1i(textured_, GL_TRUE);
        glUniform4f(tint_, 0.f, 0.f, 0.f, float(params.multiply));
        return draw(error);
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
        source_ = auxiliary_ = hasAuxiliary_ = uvScale_ = textured_ = blendMode_ = opaqueNormal_ = tint_ = hardMix_ = -1;
        tintComplement_ = tintHsl_ = -1;
    }

private:
    bool prepare(GLuint source, int width, int height, GLuint auxiliary, GLuint destination, int blendMode,
                 const std::array<double, 2>& uvScale, std::string& error) {
        if (!source || !destination || width < 1 || height < 1 || width > 2048 || height > 2048)
            return reject(error, "Invalid Tint or Blend layout");
        if (destination == source || destination == auxiliary)
            return reject(error, "Tint or Blend framebuffer feedback rejected");
        if (!std::isfinite(uvScale[0]) || uvScale[0] <= 0 || !std::isfinite(uvScale[1]) || uvScale[1] <= 0)
            return reject(error, "Invalid Tint or Blend texture coordinates");
        if (!initialize(error) || !input(source, width, height, error) ||
            !input(destination, width, height, error) || (auxiliary && !input(auxiliary, 0, 0, error))) return false;

        glBindFramebuffer(GL_FRAMEBUFFER, fbo_);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, destination, 0);
        glDrawBuffer(GL_COLOR_ATTACHMENT0);
        glReadBuffer(GL_COLOR_ATTACHMENT0);
        if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
            return reject(error, "Incomplete Tint or Blend framebuffer");
        glViewport(0, 0, width, height);
        for (GLenum state : {GL_BLEND, GL_DEPTH_TEST, GL_STENCIL_TEST, GL_CULL_FACE, GL_SCISSOR_TEST,
                             GL_DITHER, GL_FRAMEBUFFER_SRGB, GL_COLOR_LOGIC_OP, GL_RASTERIZER_DISCARD,
                             GL_SAMPLE_ALPHA_TO_COVERAGE, GL_SAMPLE_COVERAGE}) glDisable(state);
        glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
        glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
        glUseProgram(program_);
        glBindVertexArray(vao_);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, source);
        glBindSampler(0, sampler_);
        glActiveTexture(GL_TEXTURE1);
        glBindTexture(GL_TEXTURE_2D, auxiliary ? auxiliary : source);
        glBindSampler(1, sampler_);
        glUniform1i(source_, 0);
        glUniform1i(auxiliary_, 1);
        glUniform1i(hasAuxiliary_, auxiliary != 0);
        // With larger scales even the first source pixel hits the clamped edge.
        glUniform2f(uvScale_, float(std::min(uvScale[0], 2. * width)),
                              float(std::min(uvScale[1], 2. * height)));
        glUniform1i(blendMode_, blendMode);
        return true;
    }

    static bool draw(std::string& error) {
        if (!okay(error)) return false;
        glDrawArrays(GL_TRIANGLES, 0, 3);
        return okay(error);
    }

    static std::string fragment() {
        return std::string(R"GLSL(#version 330 core
uniform sampler2D sourceImage, auxiliaryImage;
uniform bool hasAuxiliary, textured, opaqueNormal;
uniform vec2 uvScale;
uniform int blendMode;
uniform vec4 tint;
uniform vec3 hardMixCutover, tintComplement, tintHsl;
out vec4 color;

vec4 sampleAuxiliary(vec2 uv) {
    ivec2 size = textureSize(auxiliaryImage, 0);
    vec2 texel = clamp(uv, 0., 1.) * vec2(size) - .5;
    ivec2 base = ivec2(floor(texel));
    vec2 fraction = fract(texel);
    ivec2 lo = clamp(base, ivec2(0), size - 1);
    ivec2 hi = clamp(base + 1, ivec2(0), size - 1);
    vec4 a = texelFetch(auxiliaryImage, lo, 0);
    vec4 b = texelFetch(auxiliaryImage, ivec2(hi.x, lo.y), 0);
    vec4 c = texelFetch(auxiliaryImage, ivec2(lo.x, hi.y), 0);
    vec4 d = texelFetch(auxiliaryImage, hi, 0);
    return mix(mix(a, b, fraction.x), mix(c, d, fraction.x), fraction.y);
}

)GLSL") + colorBlendFunctions + R"GLSL(
vec3 blend(vec3 base, vec3 tintColor, float weight) {
    if (textured) return applyTexturedColorBlend(blendMode, base, tintColor, weight);
    if (blendMode == 5) return min(base, tintColor);
    if (blendMode == 10) return max(base, tintColor);
    if (blendMode == 31) return base + tintColor * weight;
    if (blendMode == 32) return base + base * tintColor * weight;
    vec3 blended;
    if (blendMode == 17) {
        // Vivid Light crosses .5 at base + blend color = 1. Zero blend color
        // uses Color Burn's dark endpoint, even over a white base.
        blended = step(hardMixCutover, floor(base * 255. + .5));
    } else if (blendMode == 30) {
        blended = max(max(base.r, base.g), base.b) * tintColor;
    } else if (blendMode >= 26 && blendMode <= 29) {
        vec3 baseHsl = toHsl(base);
        vec3 blendHsl = tintHsl;
        if (blendMode == 26 || blendMode == 28) baseHsl.x = blendHsl.x;
        if (blendMode == 27 || blendMode == 28) baseHsl.y = blendHsl.y;
        if (blendMode == 29) baseHsl.z = blendHsl.z;
        blended = fromHsl(baseHsl);
    } else {
        blended = vec3(channelBlend(blendMode, base.r, tintColor.r, tintComplement.r),
                       channelBlend(blendMode, base.g, tintColor.g, tintComplement.g),
                       channelBlend(blendMode, base.b, tintColor.b, tintComplement.b));
    }
    return mix(base, blended, weight);
}

void main() {
    vec4 source = texelFetch(sourceImage, ivec2(gl_FragCoord.xy), 0);
    vec2 uv = gl_FragCoord.xy / vec2(textureSize(sourceImage, 0));
    vec4 auxiliary = hasAuxiliary ? sampleAuxiliary(uv * uvScale) : vec4(1.);
    float coverage = textured ? auxiliary.a : auxiliary.r;
    vec3 result = blend(source.rgb, textured ? auxiliary.rgb : tint.rgb, tint.a * coverage);
    float alpha = !textured && blendMode == 0 && opaqueNormal ? 1. : source.a;
    color = floor(clamp(vec4(result, alpha), 0., 1.) * 255. + .5) / 255.;
}
)GLSL";
    }

    // Hard Mix has a discontinuity at vivid light .5. Determine the first
    // bright byte using the CPU reference's tie behavior, before float upload.
    static int hard_mix_cutover(double tint) {
        int low = 0, high = 256;
        while (low < high) {
            const int mid = (low + high) / 2;
            if (liveshell_color_blend::channel(17, mid / 255., tint) == 0.) low = mid + 1;
            else high = mid;
        }
        return low;
    }

    static bool reject(std::string& error, const char* reason) {
        error = reason;
        return false;
    }

    static bool okay(std::string& error) {
        bool success = true;
        while (glGetError() != GL_NO_ERROR) success = false;
        if (!success) error = "Tint OpenGL error";
        return success;
    }

    static GLuint compile(GLenum kind, const char* code, std::string& error) {
        const GLuint shader = glCreateShader(kind);
        if (!shader) {
            reject(error, "Could not create Tint shader");
            return 0;
        }
        glShaderSource(shader, 1, &code, nullptr);
        glCompileShader(shader);
        GLint compiled = 0;
        glGetShaderiv(shader, GL_COMPILE_STATUS, &compiled);
        if (compiled) return shader;
        char log[1024]{};
        glGetShaderInfoLog(shader, sizeof(log), nullptr, log);
        error = std::string("Tint shader compile failed: ") + log;
        glDeleteShader(shader);
        return 0;
    }

    bool initialize(std::string& error) {
        if (program_) return true;
        GLint major = 0, minor = 0;
        glGetIntegerv(GL_MAJOR_VERSION, &major);
        glGetIntegerv(GL_MINOR_VERSION, &minor);
        if (!okay(error) || major < 3 || (major == 3 && minor < 3))
            return reject(error, "Tint requires a current OpenGL 3.3 context");

        constexpr const char* vertex = "#version 330 core\n"
            "void main(){vec2 p=vec2((gl_VertexID<<1)&2,gl_VertexID&2);"
            "gl_Position=vec4(p*2.-1.,0.,1.);}";
        const GLuint vs = compile(GL_VERTEX_SHADER, vertex, error);
        if (!vs) return false;
        const GLuint fs = compile(GL_FRAGMENT_SHADER, fragment().c_str(), error);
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
            auxiliary_ = glGetUniformLocation(program_, "auxiliaryImage");
            hasAuxiliary_ = glGetUniformLocation(program_, "hasAuxiliary");
            uvScale_ = glGetUniformLocation(program_, "uvScale");
            textured_ = glGetUniformLocation(program_, "textured");
            blendMode_ = glGetUniformLocation(program_, "blendMode");
            opaqueNormal_ = glGetUniformLocation(program_, "opaqueNormal");
            tint_ = glGetUniformLocation(program_, "tint");
            hardMix_ = glGetUniformLocation(program_, "hardMixCutover");
            tintComplement_ = glGetUniformLocation(program_, "tintComplement");
            tintHsl_ = glGetUniformLocation(program_, "tintHsl");
            glGenVertexArrays(1, &vao_);
            glGenFramebuffers(1, &fbo_);
            glGenSamplers(1, &sampler_);
            if (sampler_) {
                glSamplerParameteri(sampler_, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
                glSamplerParameteri(sampler_, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
            }
            if (okay(error) && vao_ && fbo_ && sampler_ && source_ >= 0 && auxiliary_ >= 0 && hasAuxiliary_ >= 0 &&
                uvScale_ >= 0 && textured_ >= 0 && blendMode_ >= 0 && opaqueNormal_ >= 0 && tint_ >= 0 &&
                hardMix_ >= 0 && tintComplement_ >= 0 && tintHsl_ >= 0) return true;
        }
        if (error.empty()) {
            char log[1024]{};
            if (program_ && !linked) glGetProgramInfoLog(program_, sizeof(log), nullptr, log);
            error = std::string("Could not initialize Tint pass: ") + log;
        }
        std::string ignored;
        cleanup(ignored);
        return false;
    }

    static bool input(GLuint texture, int width, int height, std::string& error) {
        if (!glIsTexture(texture)) return reject(error, "Invalid Tint texture");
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
            (width && (w != width || h != height))) return reject(error, "Invalid Tint texture layout");
        return true;
    }

    GLuint program_ = 0, vao_ = 0, fbo_ = 0, sampler_ = 0;
    GLint source_ = -1, auxiliary_ = -1, hasAuxiliary_ = -1, uvScale_ = -1, textured_ = -1,
          blendMode_ = -1, opaqueNormal_ = -1, tint_ = -1, hardMix_ = -1,
          tintComplement_ = -1, tintHsl_ = -1;
};

} // namespace liveshell_gpu_scene
