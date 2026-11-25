// Five-pass 2D Shine and God Rays shaders using caller-owned RGBA8 textures. GPL-3.0.
#pragma once

#include "../../src/liveshell_shine.hpp"
#ifndef GL_GLEXT_PROTOTYPES
#define GL_GLEXT_PROTOTYPES 1
#endif
#include <GL/gl.h>
#include <GL/glext.h>
#include <string>

namespace liveshell_shine {

class GpuPass {
public:
    GpuPass() = default;
    GpuPass(const GpuPass&) = delete;
    GpuPass& operator=(const GpuPass&) = delete;

    // Input, output and both render target extents are supplied explicitly.
    // Textures use straight, top-row-first RGBA8, with the default swizzle.
    // Background coordinates are resolved by the 2D scene caller.
    bool render(GLuint source, GLuint destination, int width, int height,
                int halfWidth, int halfHeight, GLuint noise, GLuint mask, GLuint backdrop,
                const BackdropTransform& transform, const Params& parameters,
                double seconds, std::string& error) {
        error.clear();
        if (!source || !destination || source == destination || destination == noise ||
            destination == mask || destination == backdrop || width < 1 || width > 2048 ||
            height < 1 || height > 2048 || halfWidth < 1 || halfWidth > 2048 ||
            halfHeight < 1 || halfHeight > 2048 || !valid(parameters) ||
            (backdrop && !valid(transform)) || !std::isfinite(seconds) || std::abs(seconds) > 1e9) {
            error = "Invalid Shine texture layout or parameters";
            return false;
        }
        if (!initialize(error) || !resize(halfWidth, halfHeight, error)) return false;

        for (const GLenum state : {GL_BLEND, GL_DEPTH_TEST, GL_STENCIL_TEST, GL_CULL_FACE,
                GL_SCISSOR_TEST, GL_DITHER, GL_FRAMEBUFFER_SRGB, GL_COLOR_LOGIC_OP,
                GL_RASTERIZER_DISCARD, GL_SAMPLE_ALPHA_TO_COVERAGE, GL_SAMPLE_COVERAGE})
            glDisable(state);
        glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
        glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
        glBindFramebuffer(GL_FRAMEBUFFER, framebuffer_);
        glDrawBuffer(GL_COLOR_ATTACHMENT0);
        glReadBuffer(GL_COLOR_ATTACHMENT0);
        glUseProgram(program_);
        glBindVertexArray(vao_);

        bind(4, backdrop, clamp_);
        bind(3, mask, clamp_);
        bind(2, noise, repeat_);
        bind(1, source, clamp_);
        bind(0, source, clamp_);
        const auto values = frame(parameters, halfWidth, halfHeight, seconds);
        constexpr Location offsetLocations[]{Offset0, Offset1, Offset2, Offset3, Offset4};
        for (int ray = 0; ray < parameters.edges; ++ray) {
            glUniform2f(uniform(offsetLocations[ray]),GLfloat(values.offsets[ray][0]),
                        GLfloat(values.offsets[ray][1]));
        }
        glUniform4f(uniform(Light), GLfloat(parameters.threshold), GLfloat(parameters.noiseAmount),
                    GLfloat(parameters.noiseScale), GLfloat(values.noiseScroll));
        glUniform3f(uniform(RayColor), GLfloat(parameters.color[0]), GLfloat(parameters.color[1]),
                    GLfloat(parameters.color[2]));
        glUniform1f(uniform(RayIntensity), GLfloat(parameters.intensity * 3. / values.taps));
        glUniform1i(uniform(Rays), parameters.edges);
        glUniform1i(uniform(Taps), values.taps);
        const auto& godRays = parameters.godRays;
        glUniform1i(uniform(Caster), godRays ? (godRays->directional ? 2 : 1) : 0);
        if (godRays) {
            glUniform3f(uniform(Radial), GLfloat(godRays->center[0]), GLfloat(godRays->center[1]),
                        GLfloat(parameters.length));
            glUniform1f(uniform(NoiseSmoothness), GLfloat(godRays->noiseSmoothness));
        }
        glUniform1i(uniform(UseNoise), noise != 0);
        glUniform1i(uniform(UseMask), mask != 0);
        glUniform1i(uniform(UseBackdrop), backdrop != 0);
        if (backdrop) {
            glUniform3f(uniform(BackdropU), GLfloat(transform.u[0]), GLfloat(transform.u[1]), GLfloat(transform.u[2]));
            glUniform3f(uniform(BackdropV), GLfloat(transform.v[0]), GLfloat(transform.v[1]), GLfloat(transform.v[2]));
        }

        const GLuint inputs[] = {source, scratch_[0], scratch_[1], scratch_[0], scratch_[1]};
        const GLuint outputs[] = {scratch_[0], scratch_[1], scratch_[0], scratch_[1], destination};
        for (int stage = 0; stage < 5; ++stage) {
            const int w = stage == 4 ? width : halfWidth;
            const int h = stage == 4 ? height : halfHeight;
            glBindTexture(GL_TEXTURE_2D, inputs[stage]);
            glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, outputs[stage], 0);
            if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
                error = "Incomplete Shine framebuffer";
                return false;
            }
            glViewport(0, 0, w, h);
            glUniform2f(uniform(Extent), GLfloat(w), GLfloat(h));
            glUniform1i(uniform(Stage), stage);
            if (stage == 2 || stage == 3) {
                const int axis = stage - 2;
                const auto delta = GLfloat(parameters.blurScale[axis] / (axis ? h : w));
                glUniform2f(uniform(Step), axis == 0 ? delta : 0, axis == 1 ? delta : 0);
                glUniform1i(uniform(Kernel), parameters.kernels[axis]);
            }
            glDrawArrays(GL_TRIANGLES, 0, 3);
        }
        return okay(error);
    }

    bool cleanup(std::string& error) {
        if (program_) glDeleteProgram(program_);
        if (framebuffer_) glDeleteFramebuffers(1, &framebuffer_);
        if (vao_) glDeleteVertexArrays(1, &vao_);
        const GLuint samplers[]{clamp_, repeat_};
        if (clamp_ || repeat_) glDeleteSamplers(2, samplers);
        if (scratch_[0] || scratch_[1]) glDeleteTextures(2, scratch_.data());
        abandon_context();
        return okay(error);
    }

    void abandon_context() noexcept {
        framebuffer_ = program_ = vao_ = clamp_ = repeat_ = 0;
        scratch_.fill(0);
        uniforms_.fill(-1);
        width_ = height_ = 0;
    }

private:
    enum Location {
        Input, Source, Noise, Mask, Backdrop, Extent, Stage, Light, Offset0, Offset1, Offset2, Offset3, Offset4, RayColor,
        RayIntensity, Rays, Taps, UseMask, UseNoise, UseBackdrop, BackdropU, BackdropV,
        Step, Kernel, Caster, Radial, NoiseSmoothness, LocationCount
    };

    GLint uniform(Location id) const { return uniforms_[id]; }

    static constexpr const char* fragment() {
        return R"GLSL(#version 330 core
uniform sampler2D inputImage, sourceImage, noiseImage, maskImage, backdropImage;
uniform vec2 extent, blurStep, offsets[5];
uniform int stage, rayCount, taps, kernel, caster;
uniform vec4 light;
uniform vec3 rayColor, backdropU, backdropV, radial;
uniform float rayIntensity, noiseSmoothness;
uniform bool useMask, useNoise, useBackdrop;
out vec4 color;

vec4 isolateHighlights(vec2 uv) {
    vec4 original = texture(inputImage, uv);
    vec3 premultiplied = original.rgb * original.a;
    float coverage = useMask ? texture(maskImage, uv).r : 1.;
    coverage *= step(light.x, dot(premultiplied, vec3(.11, .59, .3)));
    float intensity = 1.;
    if (useNoise) {
        vec2 first = uv * light.z + light.w;
        vec2 second = vec2(-uv.x, uv.y) * (.633 * light.z) + vec2(light.w, -light.w) * .5;
        float scroll = texture(noiseImage, first).r * texture(noiseImage, second).r;
        intensity = mix(original.a, original.a * scroll, light.y);
        if (caster != 0)
            intensity = smoothstep(.5 - noiseSmoothness, .5 + noiseSmoothness, intensity);
    }
    return vec4(premultiplied, intensity) * coverage;
}

vec4 gather(vec2 uv, vec2 radius) {
    vec4 total = vec4(0);
    float drop = float(taps - 1);
    vec2 sampleUV = uv + radius;
    vec2 delta = radius / drop;
    for (int tap = 0; tap < taps; ++tap) {
        total += texture(inputImage, sampleUV) * (float(tap) / drop);
        sampleUV -= delta;
    }
    return total;
}

vec4 castRays(vec2 uv) {
    if (caster != 0) {
        // A radial sample travels a fraction of the vector to its center.
        vec2 radius = caster == 1 ? (radial.xy - uv) * radial.z : offsets[0];
        return gather(uv, radius) * vec4(rayColor, 1) * rayIntensity;
    }
    vec4 rays = vec4(0);
    for (int ray = 0; ray < rayCount; ++ray)
        rays += gather(uv, offsets[ray]);
    return rays * vec4(rayColor, 1) * rayIntensity;
}

vec4 gaussian(vec2 uv) {
    if (kernel == 2)
        return texture(inputImage, uv + blurStep) * .25 +
               texture(inputImage, uv) * .5 + texture(inputImage, uv - blurStep) * .25;
    if (kernel == 1)
        return texture(inputImage, uv + blurStep * 2.3515644035337887) * .2028175528299753 +
               texture(inputImage, uv + blurStep * .469433779698372) * .4044856614512112 +
               texture(inputImage, uv - blurStep * 1.4091998770852121) * .3213933537319605 +
               texture(inputImage, uv - blurStep * 3.) * .0713034319868530;
    vec2 a = blurStep * 1.4091998770852122;
    vec2 b = blurStep * 3.2979348079914822;
    vec2 c = blurStep * 5.2062900776825969;
    return texture(inputImage, uv) * .1976406528809576 +
           texture(inputImage, uv + a) * .2959855056006557 +
           texture(inputImage, uv - a) * .2959855056006557 +
           texture(inputImage, uv + b) * .0935333619980593 +
           texture(inputImage, uv - b) * .0935333619980593 +
           texture(inputImage, uv + c) * .0116608059608062 +
           texture(inputImage, uv - c) * .0116608059608062;
}

vec4 combine(vec2 uv) {
    vec4 rays = texture(inputImage, uv);
    vec4 original = texelFetch(sourceImage, ivec2(gl_FragCoord.xy), 0);
    if (useBackdrop) {
        vec3 point = vec3(uv, 1.);
        vec2 coord = vec2(dot(backdropU, point), dot(backdropV, point));
        original.rgb = mix(texture(backdropImage, coord).rgb, original.rgb, original.a);
    }
    return vec4(mix(original.rgb, min(original.rgb + rays.rgb, 1.), rays.a),
                min(original.a + rays.a, 1.));
}

void main() {
    vec2 uv = gl_FragCoord.xy / extent;
    if (stage == 0) color = isolateHighlights(uv);
    else if (stage == 1) color = castRays(uv);
    else if (stage == 4) color = combine(uv);
    else color = gaussian(uv);
}
)GLSL";
    }

    static bool okay(std::string& error) {
        bool success = true;
        while (glGetError() != GL_NO_ERROR) success = false;
        if (!success && error.empty()) error = "Shine OpenGL error";
        return success;
    }

    static void bind(unsigned unit, GLuint texture, GLuint sampler) {
        glActiveTexture(GL_TEXTURE0 + unit);
        glBindTexture(GL_TEXTURE_2D, texture);
        glBindSampler(unit, sampler);
    }

    static GLuint shader(GLenum type, const char* code, std::string& error) {
        const GLuint name = glCreateShader(type);
        if (name) {
            glShaderSource(name, 1, &code, nullptr);
            glCompileShader(name);
            GLint compiled = 0;
            glGetShaderiv(name, GL_COMPILE_STATUS, &compiled);
            if (compiled) return name;
            GLchar log[1024]{};
            glGetShaderInfoLog(name, sizeof log, nullptr, log);
            error = std::string("Shine shader: ") + log;
            glDeleteShader(name);
        } else error = "Could not create Shine shader";
        return 0;
    }

    bool initialize(std::string& error) {
        if (program_) return true;
        constexpr const char* vertex = "#version 330 core\n"
            "void main(){vec2 p=vec2((gl_VertexID<<1)&2,gl_VertexID&2);"
            "gl_Position=vec4(p*2.0-1.0,0,1);}";
        const GLuint vs = shader(GL_VERTEX_SHADER, vertex, error);
        const GLuint fs = vs ? shader(GL_FRAGMENT_SHADER, fragment(), error) : 0;
        if (fs) {
            program_ = glCreateProgram();
            glAttachShader(program_, vs);
            glAttachShader(program_, fs);
            glLinkProgram(program_);
        }
        if (vs) glDeleteShader(vs);
        if (fs) glDeleteShader(fs);
        GLint linked = 0;
        if (program_) glGetProgramiv(program_, GL_LINK_STATUS, &linked);
        if (!linked) {
            if (program_ && error.empty()) {
                GLchar log[1024]{};
                glGetProgramInfoLog(program_, sizeof log, nullptr, log);
                error = std::string("Shine program: ") + log;
            }
            return initialization_failed(error);
        }
        const char* names[]{"inputImage", "sourceImage", "noiseImage", "maskImage", "backdropImage",
            "extent", "stage", "light", "offsets[0]", "offsets[1]", "offsets[2]", "offsets[3]", "offsets[4]",
            "rayColor", "rayIntensity", "rayCount",
            "taps", "useMask", "useNoise", "useBackdrop", "backdropU", "backdropV", "blurStep", "kernel",
            "caster", "radial", "noiseSmoothness"};
        static_assert(std::size(names) == LocationCount);
        for (std::size_t i = 0; i < uniforms_.size(); ++i) {
            uniforms_[i] = glGetUniformLocation(program_, names[i]);
            if (uniforms_[i] < 0) return initialization_failed(error);
        }
        glUseProgram(program_);
        for (int unit = 0; unit < 5; ++unit) glUniform1i(uniforms_[unit], unit);
        glGenVertexArrays(1, &vao_);
        glGenFramebuffers(1, &framebuffer_);
        GLuint samplers[2]{};
        glGenSamplers(2, samplers);
        clamp_ = samplers[0];
        repeat_ = samplers[1];
        for (const GLuint sampler : samplers) {
            glSamplerParameteri(sampler, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
            glSamplerParameteri(sampler, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            const GLint wrap = sampler == repeat_ ? GL_REPEAT : GL_CLAMP_TO_EDGE;
            glSamplerParameteri(sampler, GL_TEXTURE_WRAP_S, wrap);
            glSamplerParameteri(sampler, GL_TEXTURE_WRAP_T, wrap);
        }
        if (!okay(error) || !clamp_ || !repeat_ || !vao_ || !framebuffer_)
            return initialization_failed(error);
        return true;
    }

    bool initialization_failed(std::string& error) {
        if (error.empty()) error = "Could not initialize Shine resources";
        std::string ignored;
        cleanup(ignored);
        return false;
    }

    bool resize(int width, int height, std::string& error) {
        if (width == width_ && height == height_) return true;
        if (scratch_[0] || scratch_[1]) glDeleteTextures(2, scratch_.data());
        scratch_.fill(0);
        width_ = height_ = 0;
        glGenTextures(2, scratch_.data());
        glActiveTexture(GL_TEXTURE0);
        glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
        for (const GLuint target : scratch_) {
            glBindTexture(GL_TEXTURE_2D, target);
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        }
        if (!okay(error) || !scratch_[0] || !scratch_[1]) return false;
        width_ = width;
        height_ = height;
        return true;
    }

    GLuint framebuffer_ = 0, program_ = 0, vao_ = 0, clamp_ = 0, repeat_ = 0;
    std::array<GLuint, 2> scratch_{};
    std::array<GLint, LocationCount> uniforms_{};
    int width_ = 0, height_ = 0;
};

} // namespace liveshell_shine
