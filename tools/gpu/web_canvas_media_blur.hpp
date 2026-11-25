// Region-local blur of straight RGBA8 Canvas media. GPL-3.0.
#pragma once

#include "../../src/liveshell_canvas_blur.hpp"

namespace liveshell_web {

class CanvasMediaBlur {
public:
    static std::size_t sampleWork(int width, int height, double sigma) {
        const int radius = liveshell_canvas_blur::radius(sigma);
        const int window = liveshell_canvas_blur::boxWidth(sigma);
        const int samples = sigma < 2 ? 2 * (2 * radius + 1) : 2 * (2 * window + 2 * (window / 2) + 1);
        return std::size_t(width) * height * samples;
    }

    static bool supports(int width, int height, double sigma) {
        if (width <= 0 || height <= 0 || width > 4096 || height > 4096 ||
            !liveshell_canvas_blur::validSigma(sigma)) return false;
        return liveshell_canvas_blur::radius(sigma) <= 45 && std::size_t(width) * height <= (512u << 10) &&
            sampleWork(width, height, sigma) <= (24u << 20);
    }

    bool initialize() {
        if (program_) return true;
        constexpr const char* vertex = R"GLSL(#version 330 core
void main() {
    const vec2 points[3] = vec2[3](vec2(-1,-1),vec2(3,-1),vec2(-1,3));
    gl_Position = vec4(points[gl_VertexID],0,1);
}
)GLSL";
        constexpr const char* fragment = R"GLSL(#version 330 core
uniform sampler2D image;
uniform ivec2 axis, extent;
uniform int nearReach, farReach;
uniform float boxScale;
uniform float weights[7];
uniform bool premultiply, unpremultiply;
out vec4 pixel;

vec4 roundedBytes(vec4 value) {
    value = clamp(value,0.,255.);
    return floor(value) + step(vec4(.5),fract(value));
}

void main() {
    ivec2 p = ivec2(gl_FragCoord.xy);
    int index = p.x * axis.x + p.y * axis.y;
    int length = extent.x * axis.x + extent.y * axis.y;
    vec4 sum = vec4(0.);
    for (int i = max(-nearReach,-index); i <= min(farReach,length-1-index); ++i) {
        vec4 sampleColor = texelFetch(image,p+i*axis,0);
        if (premultiply) sampleColor.rgb *= sampleColor.a;
        sum += boxScale > 0. ? sampleColor : sampleColor * weights[abs(i)];
    }
    if (boxScale > 0.) sum *= boxScale;
    if (unpremultiply) {
        vec4 bytes = roundedBytes(vec4(sum.a > 0. ? (sum.rgb * 255.) / sum.a : vec3(0.),sum.a * 255.));
        sum = bytes.a > 0. ? bytes / 255. : vec4(0.);
    }
    pixel = sum;
}
)GLSL";
        const GLuint vs = compile(GL_VERTEX_SHADER, vertex), fs = compile(GL_FRAGMENT_SHADER, fragment);
        GLint linked = 0;
        if (vs && fs) {
            program_ = glCreateProgram();
            if (program_) {
                glAttachShader(program_, vs);
                glAttachShader(program_, fs);
                glLinkProgram(program_);
                glGetProgramiv(program_, GL_LINK_STATUS, &linked);
            }
        }
        if (vs) glDeleteShader(vs);
        if (fs) glDeleteShader(fs);
        if (linked) {
            glGenTextures(GLsizei(scratch_.size()), scratch_.data());
            if (scratch_[0] && scratch_[1]) return true;
        }
        release();
        return false;
    }

    // Both textures are complete straight-alpha RGBA8 images of the supplied extent.
    // The caller owns restoration of GL state and checks GL errors before using the result.
    bool render(GLuint vao, GLuint fbo, GLuint source, GLuint destination,
                int width, int height, double sigma) {
        if (!program_ || !vao || !fbo || !source || !destination || source == destination ||
            !supports(width, height, sigma)) return false;
        const bool gaussian = sigma < 2;
        const int passCount = gaussian ? 2 : 6;
        glActiveTexture(GL_TEXTURE0);
        glBindSampler(0, 0);
        glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
        const std::array<int, 2> extent{width, height};
        for (int i = 0; i < (gaussian ? 1 : 2); ++i) {
            if (sizes_[i] == extent) continue;
            glBindTexture(GL_TEXTURE_2D, scratch_[i]);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA32F, width, height, 0, GL_RGBA, GL_FLOAT, nullptr);
            GLint actualWidth = 0, actualHeight = 0;
            glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_WIDTH, &actualWidth);
            glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_HEIGHT, &actualHeight);
            if (actualWidth != width || actualHeight != height) return false;
            sizes_[i] = extent;
        }

        for (GLenum state : {GL_SCISSOR_TEST, GL_BLEND, GL_DEPTH_TEST, GL_STENCIL_TEST, GL_CULL_FACE,
                GL_DITHER, GL_FRAMEBUFFER_SRGB, GL_COLOR_LOGIC_OP, GL_RASTERIZER_DISCARD}) glDisable(state);
        glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
        glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
        glBindVertexArray(vao);
        glUseProgram(program_);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, fbo);
        glDrawBuffer(GL_COLOR_ATTACHMENT0);
        glViewport(0, 0, width, height);
        glUniform1i(uniform("image"), 0);
        glUniform2i(uniform("extent"), width, height);

        const int radius = liveshell_canvas_blur::radius(sigma);
        if (gaussian) {
            const auto weights = gaussianWeights(sigma, radius);
            glUniform1fv(uniform("weights[0]"), GLsizei(weights.size()), weights.data());
        }
        const int box = liveshell_canvas_blur::boxWidth(sigma);
        const int near = (box - 1) / 2, far = box / 2;
        const GLint axisLocation = uniform("axis"), nearLocation = uniform("nearReach"),
            farLocation = uniform("farReach"), scaleLocation = uniform("boxScale"),
            inputLocation = uniform("premultiply"), outputLocation = uniform("unpremultiply");
        for (int pass = 0; pass < passCount; ++pass) {
            const bool first = pass == 0, last = pass + 1 == passCount;
            const bool horizontal = pass < passCount / 2;
            const int boxPass = pass % 3;
            const int left = gaussian ? radius : (boxPass == 0 ? near : far);
            const int right = gaussian ? radius : (boxPass == 1 ? near : far);
            glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D,
                last ? destination : scratch_[pass % 2], 0);
            if (glCheckFramebufferStatus(GL_DRAW_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) return false;
            glBindTexture(GL_TEXTURE_2D, first ? source : scratch_[(pass - 1) % 2]);
            glUniform2i(axisLocation, horizontal, !horizontal);
            glUniform1i(nearLocation, left);
            glUniform1i(farLocation, right);
            glUniform1f(scaleLocation, gaussian ? 0.f : 1.f / (left + right + 1));
            glUniform1i(inputLocation, first);
            glUniform1i(outputLocation, last);
            glDrawArrays(GL_TRIANGLES, 0, 3);
        }
        return true;
    }

    void release() {
        if (program_) glDeleteProgram(program_);
        glDeleteTextures(GLsizei(scratch_.size()), scratch_.data());
        abandon();
    }

    void abandon() {
        program_ = 0;
        scratch_ = {};
        sizes_ = {};
    }

private:
    GLint uniform(const char* name) const { return glGetUniformLocation(program_, name); }

    static GLuint compile(GLenum type, const char* source) {
        const GLuint shader = glCreateShader(type);
        if (!shader) return 0;
        glShaderSource(shader, 1, &source, nullptr);
        glCompileShader(shader);
        GLint compiled = 0;
        glGetShaderiv(shader, GL_COMPILE_STATUS, &compiled);
        if (compiled) return shader;
        glDeleteShader(shader);
        return 0;
    }

    static std::array<float, 7> gaussianWeights(double sigma, int radius) {
        const double exponent = -.5 / (sigma * sigma);
        std::array<double, 7> weights{1.};
        double total = 1.;
        for (int i = 1; i <= radius; ++i) {
            weights[i] = std::exp(i * i * exponent);
            total += 2 * weights[i];
        }
        std::array<float, 7> result{};
        for (int i = 0; i <= radius; ++i) result[i] = float(weights[i] / total);
        return result;
    }

    GLuint program_ = 0;
    std::array<GLuint, 2> scratch_{};
    std::array<std::array<int, 2>, 2> sizes_{};
};

} // namespace liveshell_web
