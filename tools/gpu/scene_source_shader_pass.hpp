// Standalone GLSL pass in a borrowed GL context. GPL-3.0.
#pragma once
#ifndef GL_GLEXT_PROTOTYPES
#define GL_GLEXT_PROTOTYPES 1
#endif
#include <GL/gl.h>
#include <GL/glext.h>
#include "../../src/liveshell_canvas.hpp"
#include "../../src/liveshell_shine.hpp"
#include "../../src/liveshell_source_shader.hpp"
#include "../../src/liveshell_web_audio.hpp"
#include "scene_shader_projection.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace liveshell_gpu_scene {

struct SourceShaderStorage {
    GLint internalFormat;
    GLenum channels;
    GLenum pixelType;
};

inline SourceShaderStorage sourceShaderStorage(liveshell_source_shader::TargetFormat format) {
    using liveshell_source_shader::TargetFormat;
    switch (format) {
        case TargetFormat::Rgba8: return {GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE};
        case TargetFormat::R8: return {GL_R8, GL_RED, GL_UNSIGNED_BYTE};
        case TargetFormat::R16f: return {GL_R16F, GL_RED, GL_HALF_FLOAT};
        case TargetFormat::Rg16f: return {GL_RG16F, GL_RG, GL_HALF_FLOAT};
        case TargetFormat::Rgba16f: return {GL_RGBA16F, GL_RGBA, GL_HALF_FLOAT};
    }
    return {};
}

struct SourceShaderFrameInputs {
    float delta = 0;
    std::array<float, 2> pointer{.5f, .5f}, previousPointer{.5f, .5f};
    bool pressed = false;
    std::optional<liveshell_web_audio::Spectrum> audioSpectrum = {};
    liveshell_scene_artwork::Indices artworkIndices = liveshell_scene_artwork::no_indices;
};

// The caller owns the current context and textures.
// Cleanup is explicit while the context is live, as in the other scene passes.
class SourceShaderPass {
    static constexpr std::size_t slotCount = liveshell_source_shader::maxTextureSlot + 1;

public:
    struct TextureView {
        GLuint texture = 0;
        int width = 0, height = 0;
        liveshell_source_shader::TargetFormat format = liveshell_source_shader::TargetFormat::Rgba8;
        bool repeat = false;
    };

    SourceShaderPass() = default;
    SourceShaderPass(const SourceShaderPass&) = delete;
    SourceShaderPass& operator=(const SourceShaderPass&) = delete;

    bool initialize(const std::vector<liveshell_source_shader::Program>& programs,
                    std::size_t assetCount, std::string& error) {
        error.clear();
        if (vao_ || programs.size() > liveshell_source_shader::maxPrograms)
            return fail(error, "Invalid source shader initialization");
        if (programs.empty()) return true;
        linked_.reserve(programs.size());
        for (std::size_t i = 0; i < programs.size(); ++i) {
            const auto& program = programs[i];
            if (!liveshell_source_shader::valid(program, assetCount)) {
                error = "Invalid source shader metadata";
            } else {
                auto& linked = linked_.emplace_back();
                linked.id = link(program, error);
                if (linked.id && reflect(program, linked, error)) continue;
            }
            error = "Source shader program " + std::to_string(i) + ": " + error;
            std::string ignored;
            cleanup(ignored);
            return false;
        }

        const auto vertices = quad_vertices(vertexExtent_);
        glGenVertexArrays(1, &vao_);
        glGenBuffers(1, &vbo_);
        glGenFramebuffers(1, &fbo_);
        glGenSamplers(GLsizei(samplers_.size()), samplers_.data());
        if (vao_ && vbo_ && fbo_ && samplers_[0] && samplers_[1]) {
            glBindVertexArray(vao_);
            glBindBuffer(GL_ARRAY_BUFFER, vbo_);
            glBufferData(GL_ARRAY_BUFFER, sizeof(vertices), vertices.data(), GL_DYNAMIC_DRAW);
            glEnableVertexAttribArray(0);
            glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(vertices[0]), nullptr);
            glEnableVertexAttribArray(1);
            glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(vertices[0]),
                                  reinterpret_cast<const void*>(3 * sizeof(GLfloat)));
            glBindVertexArray(0);
            glBindBuffer(GL_ARRAY_BUFFER, 0);
            for (std::size_t i = 0; i < samplers_.size(); ++i) {
                const GLenum wrap = i == 0 ? GL_CLAMP_TO_EDGE : GL_REPEAT;
                glSamplerParameteri(samplers_[i], GL_TEXTURE_WRAP_S, wrap);
                glSamplerParameteri(samplers_[i], GL_TEXTURE_WRAP_T, wrap);
                glSamplerParameteri(samplers_[i], GL_TEXTURE_MIN_FILTER, GL_LINEAR);
                glSamplerParameteri(samplers_[i], GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            }
            glGetIntegerv(GL_MAX_CLIP_DISTANCES, &clipDistances_);
            if (okay(error)) return true;
        } else {
            error = "Could not allocate source shader GL objects";
        }
        std::string ignored;
        cleanup(ignored);
        return false;
    }

    bool valid_projection_inputs(const liveshell_source_shader::Pass& pass) const {
        if (pass.copySource >= 0 || pass.swapSource >= 0) return true;
        const auto& program = linked_[pass.program];
        if (program.effectMvp < 0) return true;
        for (std::size_t slot = 0; slot < slotCount; ++slot)
            if (pass.inputs[slot] == liveshell_source_shader::sceneInput && program.textures[slot].sampler >= 0)
                return true;
        return false;
    }

    bool render(GLuint source, GLuint destination, int width, int height, int programIndex,
                const std::vector<GLuint>& textures,
                const std::vector<const liveshell_canvas::Canvas*>& assets,
                double time, std::string& error,
                const std::vector<liveshell_source_shader::UniformOverride>& overrides = {},
                const liveshell_shine::BackdropTransform* projection = nullptr,
                const SourceShaderFrameInputs& frame = {}) {
        if (!source || source == destination)
            return fail(error, "Invalid source shader pass layout or clock");
        return render(std::array<TextureView, slotCount>{{{source, width, height}}},
                      destination, width, height, programIndex, textures, assets, time, error, overrides, 0,
                      projection, liveshell_source_shader::TargetFormat::Rgba8, frame);
    }

    bool render(const std::array<TextureView, slotCount>& dynamicInputs,
                GLuint destination, int width, int height, int programIndex,
                const std::vector<GLuint>& textures,
                const std::vector<const liveshell_canvas::Canvas*>& assets,
                double time, std::string& error,
                const std::vector<liveshell_source_shader::UniformOverride>& overrides = {}, int pass = 0,
                const liveshell_shine::BackdropTransform* projection = nullptr,
                liveshell_source_shader::TargetFormat format = liveshell_source_shader::TargetFormat::Rgba8,
                const SourceShaderFrameInputs& frame = {},
                const std::array<GLfloat, 4>& clear = {}) {
        error.clear();
        if (!destination || width < 1 || height < 1 ||
            width > 2048 || height > 2048 || !std::isfinite(time) || std::abs(time) > 1e9 ||
            programIndex < 0 || std::size_t(programIndex) >= linked_.size() ||
            textures.size() != assets.size())
            return fail(error, "Invalid source shader pass layout or clock");
        const auto& program = linked_[std::size_t(programIndex)];
        if (!program.audio.empty() && frame.audioSpectrum && !liveshell_web_audio::valid(*frame.audioSpectrum))
            return fail(error, "Invalid source shader audio spectrum");
        if (program.effectMvp >= 0 && (!projection || !liveshell_shine::valid(*projection)))
            return fail(error, "Invalid source shader effect projection");
        std::array<float, 16> inverse{};
        if (program.inverseProjection >= 0 &&
            (!projection || !makeEffectTextureProjectionInverse(*projection, inverse)))
            return fail(error, "Invalid source shader inverse effect projection");
        std::array<const std::array<double,4>*,liveshell_source_shader::maxUniforms> uniformValues{};
        for (const auto& override : overrides) {
            if (override.pass != pass) continue;
            if (override.uniform < 0 || std::size_t(override.uniform) >= program.types.size() ||
                program.types[override.uniform] != override.type || uniformValues[override.uniform] ||
                !liveshell_source_shader::valid_value(override.type,override.value))
                return fail(error,"Invalid source shader uniform override");
            uniformValues[override.uniform] = &override.value;
        }
        std::array<GLuint, slotCount> inputs{};
        std::array<std::array<GLfloat, 4>, slotCount> sizes{};
        if (!input(destination, width, height, error, format)) return false;
        for (std::size_t slot = 0; slot < slotCount; ++slot) {
            const auto& binding = program.textures[slot];
            const auto& dynamic = dynamicInputs[slot];
            const bool active = binding.sampler >= 0 || binding.resolution >= 0;
            if (binding.dynamic) {
                if (!active && !dynamic.texture) continue;
                if (dynamic.texture == destination)
                    return fail(error, "Invalid source shader texture binding or feedback");
                if (!input(dynamic.texture, dynamic.width, dynamic.height, error, dynamic.format)) return false;
                inputs[slot] = dynamic.texture;
                sizes[slot] = {GLfloat(dynamic.width), GLfloat(dynamic.height),
                               GLfloat(dynamic.width), GLfloat(dynamic.height)};
                continue;
            }
            if (!active) continue;
            const int artwork = liveshell_scene_artwork::assetIndex(frame.artworkIndices, binding.artwork);
            const auto index = std::size_t(artwork >= 0 ? artwork : binding.assetAt(time));
            if (index >= assets.size() || !assets[index] || textures[index] == destination)
                return fail(error, "Invalid source shader texture binding or feedback");
            const auto& image = *assets[index];
            inputs[slot] = textures[index];
            if (!input(inputs[slot], image.width, image.height, error)) return false;
            // Map metadata records the logical extent as a fraction of stored pixels.
            const auto scale = artwork >= 0 ? std::array<double, 2>{1, 1} : binding.scale;
            sizes[slot] = {GLfloat(image.width), GLfloat(image.height),
                           GLfloat(image.width * scale[0]), GLfloat(image.height * scale[1])};
        }

        glBindFramebuffer(GL_FRAMEBUFFER, fbo_);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, destination, 0);
        glDrawBuffer(GL_COLOR_ATTACHMENT0);
        glReadBuffer(GL_COLOR_ATTACHMENT0);
        if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
            glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, 0, 0);
            glBindFramebuffer(GL_FRAMEBUFFER, 0);
            return fail(error, "Incomplete source shader framebuffer");
        }
        glViewport(0, 0, width, height);
        for (GLenum state : {GL_BLEND, GL_DEPTH_TEST, GL_STENCIL_TEST, GL_CULL_FACE, GL_SCISSOR_TEST,
                GL_DITHER, GL_FRAMEBUFFER_SRGB, GL_COLOR_LOGIC_OP, GL_RASTERIZER_DISCARD,
                GL_SAMPLE_ALPHA_TO_COVERAGE, GL_SAMPLE_COVERAGE, GL_SAMPLE_MASK})
            glDisable(state);
        for (GLint i = 0; i < clipDistances_; ++i) glDisable(GL_CLIP_DISTANCE0 + GLenum(i));
        glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
        glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
        // Discarded or uncovered pixels retain the target's declared clear color.
        glClearBufferfv(GL_COLOR, 0, clear.data());
        glUseProgram(program.id);
        glBindVertexArray(vao_);
        // The first texture row is the authored top edge. Pixel geometry is
        // Y-up while that row is rasterized at the framebuffer's low GL Y.
        const std::array<int,2> extent=program.localPixelGeometry?
            std::array<int,2>{width,-height}:std::array<int,2>{2,2};
        if(extent!=vertexExtent_){
            const auto vertices=quad_vertices(extent);
            glBindBuffer(GL_ARRAY_BUFFER,vbo_);
            glBufferSubData(GL_ARRAY_BUFFER,0,sizeof(vertices),vertices.data());
            glBindBuffer(GL_ARRAY_BUFFER,0);
            vertexExtent_=extent;
        }
        const GLfloat mvp[]={2.f/extent[0],0,0,0, 0,2.f/extent[1],0,0, 0,0,1,0, 0,0,0,1};
        const GLfloat inverseMvp[]={extent[0]*.5f,0,0,0, 0,extent[1]*.5f,0,0, 0,0,1,0, 0,0,0,1};
        if(program.mvp>=0)glUniformMatrix4fv(program.mvp,1,GL_FALSE,mvp);
        if(program.inverseMvp>=0)glUniformMatrix4fv(program.inverseMvp,1,GL_FALSE,inverseMvp);
        if (program.effectMvp >= 0) {
            const auto& [ux, uy, u0] = projection->u;
            const auto& [vx, vy, v0] = projection->v;
            // Convert the top-down layer UV affine map to clip coordinates.
            const GLfloat matrix[] = {
                GLfloat(ux), GLfloat(vx), 0, 0, GLfloat(uy), GLfloat(vy), 0, 0,
                0, 0, 1, 0, GLfloat(ux + uy + 2*u0 - 1), GLfloat(vx + vy + 2*v0 - 1), 0, 1
            };
            glUniformMatrix4fv(program.effectMvp, 1, GL_FALSE, matrix);
        }
        if (program.time >= 0) glUniform1f(program.time, GLfloat(time));
        if (program.delta >= 0) glUniform1f(program.delta, frame.delta);
        if (program.pointer >= 0) glUniform2fv(program.pointer, 1, frame.pointer.data());
        if (program.previousPointer >= 0) glUniform2fv(program.previousPointer, 1, frame.previousPointer.data());
        if (program.pointerState >= 0) glUniform4f(program.pointerState, 0.f, 0.f, frame.pressed ? 1.f : 0.f, 0.f);
        if (program.inverseProjection >= 0) glUniformMatrix4fv(program.inverseProjection, 1, GL_FALSE, inverse.data());
        for (const auto& audio : program.audio) upload_audio(audio, frame.audioSpectrum);
        for (const auto& uniform : program.uniforms) {
            const auto* value = uniformValues[uniform.index];
            set_uniform(uniform,value ? *value : uniform.value);
        }
        for (std::size_t slot = 0; slot < slotCount; ++slot) {
            const auto& binding = program.textures[slot];
            if (binding.resolution >= 0) glUniform4fv(binding.resolution, 1, sizes[slot].data());
            if (binding.sampler < 0) continue;
            glActiveTexture(GL_TEXTURE0 + GLenum(slot));
            glBindTexture(GL_TEXTURE_2D, inputs[slot]);
            const bool repeat = binding.dynamic ? dynamicInputs[slot].repeat : binding.repeat;
            glBindSampler(GLuint(slot), samplers_[repeat ? 1 : 0]);
            glUniform1i(binding.sampler, GLint(slot));
        }
        glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
        for (std::size_t slot = 0; slot < slotCount; ++slot) {
            if (program.textures[slot].sampler < 0) continue;
            glActiveTexture(GL_TEXTURE0 + GLenum(slot));
            glBindTexture(GL_TEXTURE_2D, 0);
            glBindSampler(GLuint(slot), 0);
        }
        glActiveTexture(GL_TEXTURE0);
        glBindVertexArray(0);
        glUseProgram(0);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, 0, 0);
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        return okay(error);
    }

    bool cleanup(std::string& error) {
        for (const auto& program : linked_) if (program.id) glDeleteProgram(program.id);
        if (vao_) glDeleteVertexArrays(1, &vao_);
        if (vbo_) glDeleteBuffers(1, &vbo_);
        if (fbo_) glDeleteFramebuffers(1, &fbo_);
        if (samplers_[0] || samplers_[1]) glDeleteSamplers(GLsizei(samplers_.size()), samplers_.data());
        abandon_context();
        error.clear();
        return okay(error);
    }

    void abandon_context() noexcept {
        linked_.clear();
        vao_ = vbo_ = fbo_ = 0;
        samplers_ = {};
        clipDistances_ = 0;
        vertexExtent_={2,2};
    }

private:
    using Type = liveshell_source_shader::Type;

    struct TextureBinding {
        struct FrameEnd { double time; int asset; };
        GLint sampler = -1, resolution = -1;
        int asset = -1;
        bool dynamic = false;
        bool repeat = false;
        std::array<double, 2> scale{1, 1};
        liveshell_scene_artwork::Provider artwork = liveshell_scene_artwork::Provider::None;
        std::vector<FrameEnd> frames;

        int assetAt(double time) const {
            if (frames.empty()) return asset;
            const auto duration=frames.back().time;
            const auto remainder=std::fmod(time,duration);
            const auto position=remainder<0?remainder+duration:remainder;
            const auto frame=std::upper_bound(frames.begin(),frames.end(),position,
                [](double value,const FrameEnd& end){return value<end.time;});
            return frame!=frames.end()?frame->asset:frames.back().asset;
        }
    };

    struct UniformBinding {
        GLint location;
        Type type;
        std::size_t index;
        std::array<double, 4> value;
    };

    struct AudioUniform {
        std::string_view name;
        int bands;
        std::size_t channelOffset;
    };

    static constexpr AudioUniform audioUniforms[] = {
        {"g_AudioSpectrum16Left[0]", 16, 0}, {"g_AudioSpectrum16Right[0]", 16, 64},
        {"g_AudioSpectrum32Left[0]", 32, 0}, {"g_AudioSpectrum32Right[0]", 32, 64},
        {"g_AudioSpectrum64Left[0]", 64, 0}, {"g_AudioSpectrum64Right[0]", 64, 64},
    };

    struct AudioBinding {
        GLint location;
        GLsizei count;
        int bands;
        std::size_t channelOffset;
    };

    struct Linked {
        GLuint id = 0;
        GLint mvp = -1, inverseMvp = -1, effectMvp = -1, time = -1;
        GLint delta = -1, pointer = -1, previousPointer = -1, pointerState = -1, inverseProjection = -1;
        std::array<TextureBinding, slotCount> textures{};
        std::vector<UniformBinding> uniforms;
        std::vector<Type> types;
        std::vector<AudioBinding> audio;
        bool localPixelGeometry = false;
    };

    using QuadVertices = std::array<std::array<GLfloat,5>,4>;
    static QuadVertices quad_vertices(const std::array<int,2>& extent) {
        const GLfloat x=extent[0]*.5f,y=extent[1]*.5f;
        return {{{-x,-y,0,0,0},{x,-y,0,1,0},{-x,y,0,0,1},{x,y,0,1,1}}};
    }

    static bool fail(std::string& error, const char* message) {
        error = message;
        return false;
    }

    static bool okay(std::string& error) {
        bool good = true;
        while (glGetError() != GL_NO_ERROR) good = false;
        if (!good) error = "Source shader OpenGL error";
        return good;
    }

    static bool input(GLuint texture, int width, int height, std::string& error,
                      liveshell_source_shader::TargetFormat expected = liveshell_source_shader::TargetFormat::Rgba8) {
        if (!glIsTexture(texture) || width < 1 || height < 1 || width > 2048 || height > 2048)
            return fail(error, "Invalid source shader texture");
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, texture);
        GLint w = 0, h = 0, format = 0, base = 0;
        std::array<GLint, 4> swizzle{};
        glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_WIDTH, &w);
        glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_HEIGHT, &h);
        glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_INTERNAL_FORMAT, &format);
        glGetTexParameteriv(GL_TEXTURE_2D, GL_TEXTURE_BASE_LEVEL, &base);
        glGetTexParameteriv(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_RGBA, swizzle.data());
        if (!okay(error)) return false;
        const auto expectedFormat = sourceShaderStorage(expected).internalFormat;
        if (!expectedFormat || w != width || h != height || format != expectedFormat || base != 0 ||
            swizzle != std::array<GLint, 4>{GL_RED, GL_GREEN, GL_BLUE, GL_ALPHA})
            return fail(error, "Invalid source shader texture layout");
        return true;
    }

    static GLuint compile(GLenum stage, const std::string& source, std::string& error) {
        const GLuint shader = glCreateShader(stage);
        if (!shader) {
            error = "Could not create source shader stage";
            return 0;
        }
        const GLchar* code = source.data();
        const auto length = GLint(source.size());
        glShaderSource(shader, 1, &code, &length);
        glCompileShader(shader);
        GLint compiled = 0;
        glGetShaderiv(shader, GL_COMPILE_STATUS, &compiled);
        if (compiled) return shader;
        GLchar log[1024]{};
        glGetShaderInfoLog(shader, sizeof(log), nullptr, log);
        error = std::string(stage == GL_VERTEX_SHADER ? "Vertex" : "Fragment") + " compile failed: " + log;
        glDeleteShader(shader);
        return 0;
    }

    static GLuint link(const liveshell_source_shader::Program& program, std::string& error) {
        const GLuint vertex = compile(GL_VERTEX_SHADER, program.vertex, error);
        if (!vertex) return 0;
        const GLuint fragment = compile(GL_FRAGMENT_SHADER, program.fragment, error);
        const GLuint id = fragment ? glCreateProgram() : 0;
        if (id) {
            glAttachShader(id, vertex);
            glAttachShader(id, fragment);
            glBindAttribLocation(id, 0, "a_Position");
            glBindAttribLocation(id, 1, "a_TexCoord");
            glBindFragDataLocation(id, 0, "ls_FragColor");
            glLinkProgram(id);
            glDetachShader(id, vertex);
            glDetachShader(id, fragment);
        }
        glDeleteShader(vertex);
        if (fragment) glDeleteShader(fragment);
        if (!id) {
            if (error.empty()) error = "Could not create source shader program";
            return 0;
        }
        GLint linked = 0;
        glGetProgramiv(id, GL_LINK_STATUS, &linked);
        if (linked) return id;
        GLchar log[1024]{};
        glGetProgramInfoLog(id, sizeof(log), nullptr, log);
        error = std::string("Link failed: ") + log;
        glDeleteProgram(id);
        return 0;
    }

    static GLenum gl_type(Type type) {
        switch (type) {
            case Type::Float: return GL_FLOAT;
            case Type::Int: return GL_INT;
            case Type::Bool: return GL_BOOL;
            case Type::Vec2: return GL_FLOAT_VEC2;
            case Type::Vec3: return GL_FLOAT_VEC3;
            case Type::Vec4: return GL_FLOAT_VEC4;
        }
        return GL_NONE;
    }

    static bool reflect(const liveshell_source_shader::Program& program, Linked& linked, std::string& error) {
        if (glGetFragDataLocation(linked.id, "ls_FragColor") != 0 ||
            glGetFragDataIndex(linked.id, "ls_FragColor") != 0)
            return fail(error, "Missing source shader fragment output at location 0");
        for (const auto& uniform : program.uniforms) linked.types.push_back(uniform.type);
        GLint count = 0;
        glGetProgramiv(linked.id, GL_ACTIVE_ATTRIBUTES, &count);
        for (GLint i = 0; i < count; ++i) {
            GLchar name[128]{};
            GLint size = 0;
            GLenum type = GL_NONE;
            glGetActiveAttrib(linked.id, GLuint(i), sizeof(name), nullptr, &size, &type, name);
            const std::string_view attribute(name);
            const GLint location = glGetAttribLocation(linked.id, name);
            if (size == 1 && ((attribute == "a_Position" && type == GL_FLOAT_VEC3 && location == 0) ||
                              (attribute == "a_TexCoord" && type == GL_FLOAT_VEC2 && location == 1))) continue;
            error = std::string("Unsupported active attribute: ") + name;
            return false;
        }
        for (std::size_t slot = 0; slot < slotCount; ++slot)
            linked.textures[slot].dynamic = liveshell_source_shader::dynamic_slot(program, int(slot));
        for (const auto& texture : program.textures) {
            auto& binding = linked.textures[std::size_t(texture.slot)];
            binding.asset = texture.asset;
            binding.repeat = texture.repeat;
            binding.scale = texture.uvScale;
            binding.artwork = texture.mediaArtwork;
            double end=0;
            binding.frames.reserve(texture.frames.size());
            for (const auto& frame : texture.frames) {
                end+=frame.duration;
                binding.frames.push_back({end,frame.asset});
            }
        }
        glGetProgramiv(linked.id, GL_ACTIVE_UNIFORMS, &count);
        for (GLint i = 0; i < count; ++i) {
            GLchar name[128]{};
            GLint size = 0;
            GLenum type = GL_NONE;
            glGetActiveUniform(linked.id, GLuint(i), sizeof(name), nullptr, &size, &type, name);
            const GLint location = glGetUniformLocation(linked.id, name);
            const std::string_view uniform(name);
            const auto* audio = find_audio_uniform(uniform);
            if (audio && program.audioSpectrum && location >= 0 &&
                type == GL_FLOAT && size >= 1 && size <= audio->bands) {
                linked.audio.push_back({location, size, audio->bands, audio->channelOffset});
                continue;
            }
            if (!audio && size == 1 && location >= 0 && bind_uniform(program, linked, name, type, location)) continue;
            error = std::string("Unsupported or unbound active uniform: ") + name;
            return false;
        }
        if (program.effectProjection && linked.effectMvp < 0)
            return fail(error, "Missing active source shader effect projection");
        if(program.localPixelGeometry&&(linked.mvp<0||glGetAttribLocation(linked.id,"a_Position")!=0))
            return fail(error,"Local pixel geometry requires active position and MVP");
        linked.localPixelGeometry=program.localPixelGeometry;
        // Driver linking can discard uniforms reported by offline reflection,
        // including scene inputs used only by a discarded vertex varying.
        return okay(error);
    }

    static const AudioUniform* find_audio_uniform(std::string_view name) {
        for (const auto& audio : audioUniforms)
            if (audio.name == name) return &audio;
        return nullptr;
    }

    static void upload_audio(const AudioBinding& binding,
                             const std::optional<liveshell_web_audio::Spectrum>& spectrum) {
        std::array<GLfloat, 64> values{};
        if (spectrum) {
            const float* channel = spectrum->data() + binding.channelOffset;
            if (binding.bands == 64) {
                glUniform1fv(binding.location, binding.count, channel);
                return;
            }
            const int binsPerBand = 64 / binding.bands;
            for (int band = 0; band < binding.count; ++band) {
                for (int bin = 0; bin < binsPerBand; ++bin)
                    values[band] += channel[band * binsPerBand + bin];
                values[band] /= float(binsPerBand);
            }
        }
        glUniform1fv(binding.location, binding.count, values.data());
    }

    static bool bind_uniform(const liveshell_source_shader::Program& program, Linked& linked,
                             std::string_view name, GLenum type, GLint location) {
        if (name == "g_ModelViewProjectionMatrix" && type == GL_FLOAT_MAT4) {
            linked.mvp = location;
            return true;
        }
        if (name == "g_ModelViewProjectionMatrixInverse" && type == GL_FLOAT_MAT4 &&
            program.inverseMvp) {
            linked.inverseMvp = location;
            return true;
        }
        if (name == "g_EffectModelViewProjectionMatrix" && type == GL_FLOAT_MAT4 &&
            program.effectProjection) {
            linked.effectMvp = location;
            return true;
        }
        if (name == "g_Time" && type == GL_FLOAT) {
            linked.time = location;
            return true;
        }
        if (program.sceneInputs) {
            if (name == "g_Frametime" && type == GL_FLOAT) { linked.delta = location; return true; }
            if (name == "g_PointerPosition" && type == GL_FLOAT_VEC2) { linked.pointer = location; return true; }
            if (name == "g_PointerPositionLast" && type == GL_FLOAT_VEC2) { linked.previousPointer = location; return true; }
            if (name == "g_PointerState" && type == GL_FLOAT_VEC4) { linked.pointerState = location; return true; }
            if (name == "g_EffectTextureProjectionMatrixInverse" && type == GL_FLOAT_MAT4) {
                linked.inverseProjection = location;
                return true;
            }
        }
        constexpr std::string_view texturePrefix = "g_Texture";
        if (name.size() > texturePrefix.size() && name.substr(0, texturePrefix.size()) == texturePrefix) {
            const int slot = name[texturePrefix.size()] - '0';
            if (slot < 0 || std::size_t(slot) >= slotCount) return false;
            const auto suffix = name.substr(texturePrefix.size() + 1);
            auto& binding = linked.textures[std::size_t(slot)];
            if (!binding.dynamic && binding.asset < 0) return false;
            if (suffix.empty() && type == GL_SAMPLER_2D) {
                binding.sampler = location;
                return true;
            }
            if (suffix == "Resolution" && type == GL_FLOAT_VEC4) {
                binding.resolution = location;
                return true;
            }
            return false;
        }
        const auto uniform = std::find_if(program.uniforms.begin(), program.uniforms.end(),
            [&](const auto& candidate) { return candidate.name == name; });
        if (uniform == program.uniforms.end() || gl_type(uniform->type) != type) return false;
        linked.uniforms.push_back({location, uniform->type, std::size_t(uniform - program.uniforms.begin()), uniform->value});
        return true;
    }

    static void set_uniform(const UniformBinding& uniform, const std::array<double,4>& v) {
        const GLint loc = uniform.location;
        switch (uniform.type) {
            case Type::Float: glUniform1f(loc, GLfloat(v[0])); break;
            case Type::Int: case Type::Bool: glUniform1i(loc, GLint(v[0])); break;
            case Type::Vec2: glUniform2f(loc, GLfloat(v[0]), GLfloat(v[1])); break;
            case Type::Vec3: glUniform3f(loc, GLfloat(v[0]), GLfloat(v[1]), GLfloat(v[2])); break;
            case Type::Vec4: glUniform4f(loc, GLfloat(v[0]), GLfloat(v[1]), GLfloat(v[2]), GLfloat(v[3])); break;
        }
    }

    std::vector<Linked> linked_;
    GLuint vao_ = 0, vbo_ = 0, fbo_ = 0;
    std::array<GLuint, 2> samplers_{};
    std::array<int,2> vertexExtent_{2,2};
    GLint clipDistances_ = 0;
};

} // namespace liveshell_gpu_scene
