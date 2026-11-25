// Source-sized foliage UV displacement in a borrowed GL context. GPL-3.0.
#pragma once
#ifndef GL_GLEXT_PROTOTYPES
#define GL_GLEXT_PROTOTYPES 1
#endif
#include <GL/gl.h>
#include <GL/glext.h>
#include "../../src/liveshell_foliagesway.hpp"
#include <algorithm>
#include <array>
#include <string>

namespace liveshell_gpu_scene {

// The caller owns source-sized RGBA8 textures and the current GL context.
// Cleanup is explicit while the context is live, as in the other scene passes.
class FoliageSwayPass {
public:
    FoliageSwayPass() = default;
    FoliageSwayPass(const FoliageSwayPass&) = delete;
    FoliageSwayPass& operator=(const FoliageSwayPass&) = delete;

    bool render_to(GLuint source, int width, int height,
                   const liveshell_foliagesway::Params& parameters, double seconds,
                   GLuint noise, GLuint destination, std::string& error,
                   GLuint mask = 0, std::array<double,2> maskUvScale = {1,1}) {
        error.clear();
        if (!source || !noise || !destination || source == destination || noise == destination || mask == destination ||
            width < 1 || height < 1 || width > 2048 || height > 2048 ||
            !liveshell_foliagesway::valid(parameters) || !std::isfinite(seconds) || std::abs(seconds) > 1e9 ||
            (mask ? !std::all_of(maskUvScale.begin(),maskUvScale.end(),[](double n){return n>0&&n<=1;}) :
                maskUvScale != std::array<double,2>{1,1})) {
            error = "Invalid foliage sway layout or parameters";
            return false;
        }
        if (!input(source, width, height, error) || !input(noise, 0, 0, error) || (mask && !input(mask, 0, 0, error)) ||
            !input(destination, width, height, error) || !initialize(error)) return false;
        glBindFramebuffer(GL_FRAMEBUFFER, fbo_);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, destination, 0);
        glDrawBuffer(GL_COLOR_ATTACHMENT0);
        glReadBuffer(GL_COLOR_ATTACHMENT0);
        if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
            error = "Incomplete foliage sway framebuffer";
            return false;
        }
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
        glBindSampler(0, samplers_[0]);
        glActiveTexture(GL_TEXTURE1);
        glBindTexture(GL_TEXTURE_2D, noise);
        glBindSampler(1, samplers_[1]);
        glActiveTexture(GL_TEXTURE2);
        glBindTexture(GL_TEXTURE_2D, mask);
        glBindSampler(2, samplers_[2]);

        const auto frame = liveshell_foliagesway::frame(parameters, width, height, seconds);
        glUniform1i(source_, 0);
        glUniform1i(noise_, 1);
        glUniform1i(mask_, 2);
        glUniform1i(hasMask_, mask != 0);
        glUniform2f(maskUvScale_, float(maskUvScale[0]), float(maskUvScale[1]));
        glUniform2f(rotation_, float(frame.cosine), float(frame.sine));
        glUniform2f(axis_, float(frame.axisX * frame.amplitude), float(frame.axisY * frame.amplitude));
        glUniform1f(phase_, float(parameters.phase));
        glUniform1f(power_, float(parameters.power));
        glUniform1f(noiseScale_, float(parameters.noiseScale));
        glUniform4f(waves_, float(frame.waves[0]), float(frame.waves[1]),
                   float(frame.waves[2]), float(frame.waves[3]));
        glUniform4f(crossWaves_, float(frame.crossWaves[0]), float(frame.crossWaves[1]),
                   float(frame.crossWaves[2]), float(frame.crossWaves[3]));
        glDrawArrays(GL_TRIANGLES, 0, 3);
        return okay(error);
    }

    bool cleanup(std::string& error) {
        if (program_) glDeleteProgram(program_);
        if (vao_) glDeleteVertexArrays(1, &vao_);
        if (fbo_) glDeleteFramebuffers(1, &fbo_);
        glDeleteSamplers(3, samplers_);
        abandon_context();
        return okay(error);
    }

    void abandon_context() noexcept {
        program_ = vao_ = fbo_ = samplers_[0] = samplers_[1] = samplers_[2] = 0;
        source_ = noise_ = rotation_ = axis_ = phase_ = power_ = noiseScale_ = waves_ = crossWaves_ = -1;
        mask_ = hasMask_ = maskUvScale_ = -1;
    }

private:
    static constexpr const char* fragment() {
        return R"GLSL(#version 330 core
uniform sampler2D sourceImage, noiseImage, maskImage;
uniform bool hasMask;
uniform vec2 rotation, axis, maskUvScale;
uniform float phaseScale, power, noiseScale;
uniform vec4 waves, crossWaves;
out vec4 color;

vec4 signedWave(vec4 angles) {
    vec4 s = sin(angles);
    if (power == 0.) return sign(s);
    return pow(abs(s), vec4(power)) * sign(s);
}

void main() {
    ivec2 pixel = ivec2(gl_FragCoord.xy);
    if (all(equal(axis, vec2(0)))) {
        color = texelFetch(sourceImage, pixel, 0);
        return;
    }
    vec2 uv = gl_FragCoord.xy / vec2(textureSize(sourceImage, 0));
    float coverage = hasMask ? texture(maskImage, uv * maskUvScale).r : 1.;
    if (coverage == 0.) {
        color = texelFetch(sourceImage, pixel, 0);
        return;
    }
    vec2 rotatedUv = mat2(rotation.x, rotation.y, -rotation.y, rotation.x) * uv;
    float green = texture(noiseImage, uv * noiseScale).g;
    float phase = (green * 6.2831853071795864769 + dot(rotatedUv, vec2(10, 5))) * phaseScale;
    float horizontal = dot(signedWave(phase + waves), vec4(1));
    float vertical = dot(signedWave(phase + crossWaves), vec4(1));
    vec2 displacedUv = uv + axis * vec2(horizontal, vertical) * coverage;
    color = texture(sourceImage, displacedUv);
}
)GLSL";
    }

    static bool okay(std::string& error) {
        bool good = true;
        while (glGetError() != GL_NO_ERROR) good = false;
        if (!good) error = "Foliage sway OpenGL error";
        return good;
    }

    static bool input(GLuint texture, int width, int height, std::string& error) {
        if (!glIsTexture(texture)) {
            error = "Invalid foliage sway texture";
            return false;
        }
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
            swizzle[0] != GL_RED || swizzle[1] != GL_GREEN || swizzle[2] != GL_BLUE ||
            swizzle[3] != GL_ALPHA || (width && (w != width || h != height))) {
            error = "Invalid foliage sway texture layout";
            return false;
        }
        return true;
    }

    static GLuint compile(GLenum kind, const char* code, std::string& error) {
        const GLuint shader = glCreateShader(kind);
        if (!shader) {
            error = "Could not create foliage sway shader";
            return 0;
        }
        glShaderSource(shader, 1, &code, nullptr);
        glCompileShader(shader);
        GLint compiled = 0;
        glGetShaderiv(shader, GL_COMPILE_STATUS, &compiled);
        if (compiled) return shader;
        char log[1024]{};
        glGetShaderInfoLog(shader, sizeof(log), nullptr, log);
        error = std::string("Foliage sway shader compile failed: ") + log;
        glDeleteShader(shader);
        return 0;
    }

    bool initialize(std::string& error) {
        if (program_) return true;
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
            noise_ = glGetUniformLocation(program_, "noiseImage");
            mask_ = glGetUniformLocation(program_, "maskImage");
            hasMask_ = glGetUniformLocation(program_, "hasMask");
            maskUvScale_ = glGetUniformLocation(program_, "maskUvScale");
            rotation_ = glGetUniformLocation(program_, "rotation");
            axis_ = glGetUniformLocation(program_, "axis");
            phase_ = glGetUniformLocation(program_, "phaseScale");
            power_ = glGetUniformLocation(program_, "power");
            noiseScale_ = glGetUniformLocation(program_, "noiseScale");
            waves_ = glGetUniformLocation(program_, "waves");
            crossWaves_ = glGetUniformLocation(program_, "crossWaves");
            glGenVertexArrays(1, &vao_);
            glGenFramebuffers(1, &fbo_);
            glGenSamplers(3, samplers_);
            if (samplers_[0] && samplers_[1] && samplers_[2]) {
                for (GLuint sampler : samplers_) {
                    glSamplerParameteri(sampler, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
                    glSamplerParameteri(sampler, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
                }
                glSamplerParameteri(samplers_[0], GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
                glSamplerParameteri(samplers_[0], GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
                glSamplerParameteri(samplers_[1], GL_TEXTURE_WRAP_S, GL_REPEAT);
                glSamplerParameteri(samplers_[1], GL_TEXTURE_WRAP_T, GL_REPEAT);
                glSamplerParameteri(samplers_[2], GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
                glSamplerParameteri(samplers_[2], GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
            }
        }
        if (okay(error) && linked && vao_ && fbo_ && samplers_[0] && samplers_[1] && samplers_[2] &&
            source_ >= 0 && noise_ >= 0 && rotation_ >= 0 && axis_ >= 0 &&
            phase_ >= 0 && power_ >= 0 && noiseScale_ >= 0 && waves_ >= 0 && crossWaves_ >= 0 &&
            mask_ >= 0 && hasMask_ >= 0 && maskUvScale_ >= 0) return true;
        if (error.empty()) error = "Could not initialize foliage sway pass";
        std::string ignored;
        cleanup(ignored);
        return false;
    }

    GLuint program_ = 0, vao_ = 0, fbo_ = 0, samplers_[3]{};
    GLint mask_ = -1, hasMask_ = -1, maskUvScale_ = -1;
    GLint source_ = -1, noise_ = -1, rotation_ = -1, axis_ = -1;
    GLint phase_ = -1, power_ = -1, noiseScale_ = -1;
    GLint waves_ = -1, crossWaves_ = -1;
};

} // namespace liveshell_gpu_scene
