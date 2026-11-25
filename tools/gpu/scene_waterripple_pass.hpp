// Water Ripple in a borrowed GL context. GPL-3.0.
#pragma once

#ifndef GL_GLEXT_PROTOTYPES
#define GL_GLEXT_PROTOTYPES 1
#endif
#include <GL/gl.h>
#include <GL/glext.h>

#include "../../src/liveshell_waterripple.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <iterator>
#include <string>
#include <utility>

namespace liveshell_gpu_scene {

// Call cleanup before context loss, or abandon_context afterward. Caller-owned
// input and destination textures are level-zero RGBA8 with identity swizzles.
class WaterripplePass {
public:
    WaterripplePass() = default;
    WaterripplePass(const WaterripplePass&) = delete;
    WaterripplePass& operator=(const WaterripplePass&) = delete;

    bool render_to(GLuint source, int width, int height, const liveshell_waterripple::Params& params,
                   double effectTime, GLuint normal, GLuint mask, GLuint destination, std::string& error,
                   const std::array<double, 2>& maskUvScale = {1, 1}) {
        error.clear();
        if (!source || !normal || !destination || width < 1 || height < 1 || width > 2048 || height > 2048)
            return reject(error, "Invalid Water Ripple layout");
        if (destination == source || destination == normal || destination == mask)
            return reject(error, "Water Ripple framebuffer feedback rejected");
        liveshell_homography2d::Matrix inverse;
        if (!liveshell_waterripple::prepare(params, inverse) || !std::isfinite(effectTime) ||
            !std::isfinite(maskUvScale[0]) || !std::isfinite(maskUvScale[1]) ||
            maskUvScale[0] <= 0 || maskUvScale[1] <= 0)
            return reject(error, "Invalid Water Ripple parameters, time, or mask coordinates");
        if (!initialize(error) || !input(source, width, height, error) || !input(destination, width, height, error) ||
            !input(normal, 0, 0, error) || (mask && !input(mask, 0, 0, error))) return false;

        glBindFramebuffer(GL_FRAMEBUFFER, fbo_);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, destination, 0);
        glDrawBuffer(GL_COLOR_ATTACHMENT0);
        glReadBuffer(GL_COLOR_ATTACHMENT0);
        if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
            return reject(error, "Incomplete Water Ripple framebuffer");
        glViewport(0, 0, width, height);
        for (GLenum state : {GL_BLEND, GL_DEPTH_TEST, GL_STENCIL_TEST, GL_CULL_FACE, GL_SCISSOR_TEST,
                             GL_DITHER, GL_FRAMEBUFFER_SRGB, GL_COLOR_LOGIC_OP, GL_RASTERIZER_DISCARD,
                             GL_SAMPLE_ALPHA_TO_COVERAGE, GL_SAMPLE_COVERAGE}) glDisable(state);
        glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
        glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
        glUseProgram(program_);
        glBindVertexArray(vao_);
        const GLuint inputs[] = {source, normal, mask ? mask : normal};
        for (unsigned unit = 0; unit < 3; ++unit) {
            glActiveTexture(GL_TEXTURE0 + unit);
            glBindTexture(GL_TEXTURE_2D, inputs[unit]);
            glBindSampler(unit, sampler_);
        }
        const auto ripple = liveshell_waterripple::frame(params, width, height, effectTime);
        glUniform1i(source_, 0);
        glUniform1i(normal_, 1);
        glUniform1i(mask_, 2);
        glUniform1i(hasMask_, mask != 0);
        // Beyond twice the source extent, the first texel center already
        // reaches the clamped mask edge.
        glUniform2f(maskUvScale_, float(std::min(maskUvScale[0], 2. * width)),
                                  float(std::min(maskUvScale[1], 2. * height)));
        glUniform2f(scale_, float(ripple.scale[0]), float(ripple.scale[1]));
        glUniform4f(offsets_, float(ripple.first[0]), float(ripple.first[1]),
                              float(ripple.second[0]), float(ripple.second[1]));
        glUniform1f(amplitude_, float(params.strength * params.strength));
        glUniform1i(perspective_, params.perspective);
        std::array<GLfloat, 9> matrix;
        std::transform(inverse.values.begin(), inverse.values.end(), matrix.begin(),
                       [](double value) { return GLfloat(value); });
        // The CPU matrix stores its rows consecutively.
        glUniformMatrix3fv(inverse_, 1, GL_FALSE, matrix.data());
        glUniform1i(specular_, params.specular);
        glUniform2f(highlight_, float(params.specularPower), float(params.specularStrength));
        glUniform3f(tint_, float(params.specularColor[0]), float(params.specularColor[1]),
                          float(params.specularColor[2]));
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
    }

private:
    static constexpr const char* fragment() {
        return R"GLSL(#version 330 core
uniform sampler2D sourceImage, normalImage, maskImage;
uniform bool hasMask, perspective, specular;
uniform vec2 maskUvScale, rippleScale, highlight;
uniform vec4 offsets;
uniform float amplitude;
uniform mat3 inverseRows;
uniform vec3 tint;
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
    vec2 rippleUv = uv;
    float mask = hasMask ? bilinear(maskImage, uv * maskUvScale, false).r : 1.;
    if (perspective) {
        vec3 projected = vec3(uv, 1.) * inverseRows;
        if (projected.z == 0.) {
            color = center;
            return;
        }
        rippleUv = projected.xy / projected.z;
        if (projected.z < 0.) mask = 0.;
    }

    vec2 scaled = rippleUv * rippleScale;
    vec2 second = scaled * 1.333 + offsets.zw;
    float displacement = mask * amplitude;
    if ((!specular && displacement == 0.) || any(isnan(second)) || any(isinf(second))) {
        color = center;
        return;
    }

    vec3 a = bilinear(normalImage, scaled + offsets.xy, true).rgb;
    vec2 b = bilinear(normalImage, second, true).rg;
    vec3 normal = vec3(2. * (a.xy + b - 1.), 2. * a.z - 1.);
    float magnitude = length(normal);
    vec2 direction = magnitude > 0. ? normal.xy / magnitude : vec2(0.);
    vec4 result = displacement == 0. ? center : bilinear(sourceImage, uv + direction * displacement, false);
    if (specular) {
        vec2 lightDirection = normalize(vec2(.5, 0.) - uv);
        float light = max(0., dot(direction, lightDirection)) * max(0., -lightDirection.y);
        float intensity = highlight.x == 0. ? 1. : pow(light, highlight.x);
        result.rgb += intensity * highlight.y * result.a * tint;
    }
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
        if (!success) error = "Water Ripple OpenGL error";
        return success;
    }

    static GLuint compile(GLenum kind, const char* code, std::string& error) {
        const GLuint shader = glCreateShader(kind);
        if (!shader) {
            reject(error, "Could not create Water Ripple shader");
            return 0;
        }
        glShaderSource(shader, 1, &code, nullptr);
        glCompileShader(shader);
        GLint compiled = 0;
        glGetShaderiv(shader, GL_COMPILE_STATUS, &compiled);
        if (compiled) return shader;
        char log[1024]{};
        glGetShaderInfoLog(shader, sizeof(log), nullptr, log);
        error = std::string("Water Ripple shader compile failed: ") + log;
        glDeleteShader(shader);
        return 0;
    }

    bool initialize(std::string& error) {
        if (program_) return true;
        GLint major = 0, minor = 0;
        glGetIntegerv(GL_MAJOR_VERSION, &major);
        glGetIntegerv(GL_MINOR_VERSION, &minor);
        if (!okay(error) || major < 3 || (major == 3 && minor < 3))
            return reject(error, "Water Ripple requires a current OpenGL 3.3 context");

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
            const std::pair<const char*, GLint*> uniforms[] = {
                {"sourceImage", &source_}, {"normalImage", &normal_}, {"maskImage", &mask_},
                {"hasMask", &hasMask_}, {"maskUvScale", &maskUvScale_}, {"rippleScale", &scale_},
                {"offsets", &offsets_}, {"amplitude", &amplitude_}, {"perspective", &perspective_},
                {"inverseRows", &inverse_}, {"specular", &specular_}, {"highlight", &highlight_}, {"tint", &tint_}
            };
            for (const auto& uniform : uniforms) *uniform.second = glGetUniformLocation(program_, uniform.first);
            glGenVertexArrays(1, &vao_);
            glGenFramebuffers(1, &fbo_);
            glGenSamplers(1, &sampler_);
            if (sampler_) {
                glSamplerParameteri(sampler_, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
                glSamplerParameteri(sampler_, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
            }
            if (okay(error) && vao_ && fbo_ && sampler_ &&
                std::all_of(std::begin(uniforms), std::end(uniforms),
                            [](const auto& uniform) { return *uniform.second >= 0; })) return true;
        }
        if (error.empty()) {
            char log[1024]{};
            if (program_ && !linked) glGetProgramInfoLog(program_, sizeof(log), nullptr, log);
            error = std::string("Could not initialize Water Ripple pass: ") + log;
        }
        std::string ignored;
        cleanup(ignored);
        return false;
    }

    static bool input(GLuint texture, int width, int height, std::string& error) {
        if (!glIsTexture(texture)) return reject(error, "Invalid Water Ripple texture");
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
            (width && (w != width || h != height))) return reject(error, "Invalid Water Ripple texture layout");
        return true;
    }

    GLuint program_ = 0, vao_ = 0, fbo_ = 0, sampler_ = 0;
    GLint source_ = -1, normal_ = -1, mask_ = -1, hasMask_ = -1, maskUvScale_ = -1, scale_ = -1,
          offsets_ = -1, amplitude_ = -1, perspective_ = -1, inverse_ = -1, specular_ = -1,
          highlight_ = -1, tint_ = -1;
};

} // namespace liveshell_gpu_scene
