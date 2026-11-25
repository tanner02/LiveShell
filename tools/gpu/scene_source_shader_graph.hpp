// Layer-local scratch and previous-frame textures for ordered source shader graphs. GPL-3.0.
#pragma once
#include <map>
#include "scene_source_shader_pass.hpp"

namespace liveshell_gpu_scene {
class SourceShaderGraph {
public:
    using View = SourceShaderPass::TextureView;
    struct ExternalTextures {
        View scene;
        std::array<View, liveshell_source_shader::maxCaptures> layers{};
        std::optional<liveshell_shine::BackdropTransform> projection;
    };

    void begin_frame(double time, int width, int height) {
        if (sceneTime_ && (time < *sceneTime_ || width != sceneWidth_ || height != sceneHeight_))
            reset_history();
        sceneTime_ = time;
        sceneWidth_ = width;
        sceneHeight_ = height;
    }

    bool render(const liveshell_source_shader::Graph& graph, SourceShaderPass& shaders,
                GLuint source, GLuint destination, int width, int height,
                const std::vector<GLuint>& textures, const std::vector<const liveshell_canvas::Canvas*>& assets,
                double time, const ExternalTextures& external, std::string& error,
                const std::vector<liveshell_source_shader::UniformOverride>& overrides,
                std::uint16_t historyKey = 0, int graphIndex = -1,
                const SourceShaderFrameInputs& frame = {}) {
        if (render_passes(graph, shaders, source, destination, width, height, textures, assets,
                          time, external, error, overrides, historyKey, graphIndex, frame)) return true;
        reset_history();
        return false;
    }

    void reset_history() {
        for (auto& item : history_) release_history(item.second);
        history_.clear();
        sceneTime_.reset();
    }
    bool cleanup(std::string& error) {
        reset_history();
        for (auto& texture : scratch_) release(texture);
        if (targetFbo_) glDeleteFramebuffers(1, &targetFbo_);
        if (copyReadFbo_) glDeleteFramebuffers(1, &copyReadFbo_);
        targetFbo_ = copyReadFbo_ = 0;
        return okay(error);
    }
    void abandon_context() noexcept {
        scratch_ = {};
        history_.clear();
        sceneTime_.reset();
        historyBytes_ = 0;
        targetFbo_ = copyReadFbo_ = 0;
    }

private:
    static constexpr std::size_t maxBytes = 32u * 1024 * 1024;
    using TargetViews = std::array<View, liveshell_source_shader::maxGraphTargets>;
    using WrittenTargets = std::array<bool, liveshell_source_shader::maxGraphTargets>;
    struct History {
        TargetViews previous{}, current{};
        int graphIndex = -1, width = 0, height = 0;
        std::optional<double> time;
    };

    TargetViews scratch_{};
    std::map<std::uint16_t, History> history_;
    std::size_t historyBytes_ = 0;
    std::optional<double> sceneTime_;
    int sceneWidth_ = 0, sceneHeight_ = 0;
    GLuint targetFbo_ = 0, copyReadFbo_ = 0;

    bool render_passes(const liveshell_source_shader::Graph& graph, SourceShaderPass& shaders,
                       GLuint source, GLuint destination, int width, int height,
                       const std::vector<GLuint>& textures, const std::vector<const liveshell_canvas::Canvas*>& assets,
                       double time, const ExternalTextures& external, std::string& error,
                       const std::vector<liveshell_source_shader::UniformOverride>& overrides,
                       std::uint16_t historyKey, int graphIndex, const SourceShaderFrameInputs& frame) {
        for (const auto& value : overrides)
            if (value.pass < 0 || std::size_t(value.pass) >= graph.passes.size() ||
                graph.passes[value.pass].program < 0) {
                error = "Invalid source shader graph override pass";
                return false;
            }
        History* history = nullptr;
        if (bool(historyKey) != liveshell_source_shader::has_history(graph) ||
            historyKey > liveshell_source_shader::maxHistoryKey) {
            error = "Invalid source shader graph history key";
            return false;
        }
        if (historyKey) {
            history = &history_[historyKey];
            if (history->graphIndex != graphIndex || history->width != width || history->height != height ||
                (history->time && time < *history->time)) {
                release_history(*history);
                history->graphIndex = graphIndex;
                history->width = width;
                history->height = height;
            }
        }
        WrittenTargets written{};
        for (const auto& pass : graph.passes)
            if (pass.target >= 0 && pass.swapSource < 0) written[pass.target] = true;
        if (!prepare(graph, written, width, height, history, error)) return false;
        // Keep the inputs and draw destinations fixed during a same-time replay.
        // Trailing swaps rename the completed outputs when they become the previous frame.
        if (history && history->time && time > *history->time) {
            for (std::size_t target = 0; target < graph.targets.size(); ++target)
                if (written[target] && graph.targets[target].history)
                    std::swap(history->previous[target], history->current[target]);
            for (const auto& pass : graph.passes)
                if (pass.swapSource >= 0)
                    std::swap(history->previous[pass.swapSource], history->previous[pass.target]);
        }
        const View entryImage{source, width, height};
        const View finalImage{destination, width, height};
        auto visible = scratch_;
        if (history)
            for (std::size_t target = 0; target < graph.targets.size(); ++target)
                if (graph.targets[target].history) visible[target] = history->previous[target];
        for (std::size_t index = 0; index < graph.passes.size(); ++index) {
            const auto& pass = graph.passes[index];
            if (pass.swapSource >= 0) break;
            const View output = pass.target < 0 ? finalImage :
                graph.targets[pass.target].history ? history->current[pass.target] : scratch_[pass.target];
            if (pass.copySource >= 0) {
                if (!copy_target(visible[pass.copySource], output, error)) return false;
                visible[pass.target] = output;
                continue;
            }
            std::array<View, liveshell_source_shader::maxTextureSlot + 1> inputs{};
            for (std::size_t slot = 0; slot < inputs.size(); ++slot) {
                const int sourceIndex = pass.inputs[slot];
                if (sourceIndex >= 0) inputs[slot] = visible[sourceIndex];
                else if (sourceIndex == liveshell_source_shader::entry) inputs[slot] = entryImage;
                else if (sourceIndex == liveshell_source_shader::repeatingEntry) {
                    inputs[slot] = entryImage;
                    inputs[slot].repeat = true;
                }
                else if (sourceIndex == liveshell_source_shader::sceneInput) inputs[slot] = external.scene;
                else if (const int capture = liveshell_source_shader::capture_index(sourceIndex); capture >= 0)
                    inputs[slot] = external.layers[capture];
            }
            if (!shaders.render(inputs, output.texture, output.width, output.height, pass.program,
                                textures, assets, time, error, overrides, int(index),
                                external.projection ? &*external.projection : nullptr, output.format, frame,
                                pass.target < 0 ? std::array<GLfloat, 4>{} : clear_color(graph.targets[pass.target]))) return false;
            if (pass.target >= 0) visible[pass.target] = output;
        }
        if (history) history->time = time;
        return true;
    }

    static std::size_t bytes(const View& image) {
        return std::size_t(image.width) * image.height * liveshell_source_shader::target_bytes_per_pixel(image.format);
    }
    static void release(View& image) {
        if (image.texture) glDeleteTextures(1, &image.texture);
        image = {};
    }
    void release_history(History& history) {
        for (auto* views : {&history.previous, &history.current})
            for (auto& texture : *views) {
                historyBytes_ -= bytes(texture);
                release(texture);
            }
        history = {};
    }
    static bool okay(std::string& error) {
        bool good = true;
        while (glGetError() != GL_NO_ERROR) good = false;
        if (!good) error = "Source shader graph texture error";
        return good;
    }
    static bool same_storage(const View& image, const View& extent) {
        return image.texture && image.width == extent.width && image.height == extent.height &&
            image.format == extent.format;
    }
    static bool allocate(View& image, const View& extent, std::string& error) {
        const auto storage = sourceShaderStorage(extent.format);
        if (!storage.internalFormat) { error = "Invalid source shader graph storage format"; return false; }
        glGenTextures(1, &image.texture);
        if (!image.texture) { error = "Could not allocate source shader graph texture"; return false; }
        glBindTexture(GL_TEXTURE_2D, image.texture);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glTexImage2D(GL_TEXTURE_2D, 0, storage.internalFormat, extent.width, extent.height, 0,
                     storage.channels, storage.pixelType, nullptr);
        if (!okay(error)) { release(image); return false; }
        image = {image.texture, extent.width, extent.height, extent.format, extent.repeat};
        return true;
    }
    bool copy_target(const View& source, const View& destination, std::string& error) {
        if (!source.texture || !destination.texture || source.texture == destination.texture ||
            source.width != destination.width || source.height != destination.height || source.format != destination.format) {
            error = "Incompatible source shader graph copy targets";
            return false;
        }
        if (!targetFbo_) glGenFramebuffers(1, &targetFbo_);
        if (!copyReadFbo_) glGenFramebuffers(1, &copyReadFbo_);
        if (!targetFbo_ || !copyReadFbo_) { error = "Could not allocate source shader copy framebuffers"; return false; }
        glBindFramebuffer(GL_READ_FRAMEBUFFER, copyReadFbo_);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, targetFbo_);
        glFramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, source.texture, 0);
        glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, destination.texture, 0);
        glReadBuffer(GL_COLOR_ATTACHMENT0);
        glDrawBuffer(GL_COLOR_ATTACHMENT0);
        const bool complete = glCheckFramebufferStatus(GL_READ_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE &&
            glCheckFramebufferStatus(GL_DRAW_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
        if (complete) {
            glDisable(GL_SCISSOR_TEST);
            glBlitFramebuffer(0, 0, source.width, source.height, 0, 0, destination.width, destination.height,
                              GL_COLOR_BUFFER_BIT, GL_NEAREST);
        }
        glFramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, 0, 0);
        glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, 0, 0);
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        if (!okay(error)) return false;
        if (!complete) error = "Incomplete source shader copy framebuffer";
        return complete;
    }
    static std::array<GLfloat, 4> clear_color(const liveshell_source_shader::Target& target) {
        if (!target.clear) return {};
        const auto& [red, green, blue, alpha] = *target.clear;
        return {GLfloat(red), GLfloat(green), GLfloat(blue), GLfloat(alpha)};
    }
    bool clear_history(const View& image, const std::array<GLfloat, 4>& color, std::string& error) {
        if (!targetFbo_) glGenFramebuffers(1, &targetFbo_);
        if (!targetFbo_) { error = "Could not allocate source shader history framebuffer"; return false; }
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, targetFbo_);
        glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, image.texture, 0);
        glDrawBuffer(GL_COLOR_ATTACHMENT0);
        const bool complete = glCheckFramebufferStatus(GL_DRAW_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
        if (complete) {
            glDisable(GL_SCISSOR_TEST);
            glDisable(GL_DITHER);
            glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
            glClearBufferfv(GL_COLOR, 0, color.data());
        }
        glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, 0, 0);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
        if (!okay(error)) return false;
        if (!complete) error = "Incomplete source shader history framebuffer";
        return complete;
    }
    bool prepare(const liveshell_source_shader::Graph& graph, const WrittenTargets& written, int width, int height,
                 History* history, std::string& error) {
        TargetViews required{};
        std::size_t total = historyBytes_;
        for (std::size_t index = 0; index < graph.targets.size(); ++index) {
            const auto& target = graph.targets[index];
            if (!written[index] && !target.history) continue;
            const auto [targetWidth, targetHeight] = liveshell_source_shader::target_extent(target, width, height);
            const auto& extent = required[index] = {0, targetWidth, targetHeight, target.format, target.repeat};
            if (!target.history) total += bytes(extent);
            else {
                if (!history->previous[index].texture) total += bytes(extent);
                if (written[index] && !history->current[index].texture) total += bytes(extent);
            }
        }
        if (total > maxBytes) { error = "Source shader graph texture budget"; return false; }
        for (std::size_t index = 0; index < scratch_.size(); ++index) {
            auto& image = scratch_[index];
            const bool needed = required[index].width && !graph.targets[index].history;
            if (needed) {
                if (!same_storage(image, required[index])) release(image);
            } else if (bytes(image) > maxBytes - total) release(image);
            else total += bytes(image);
        }
        glActiveTexture(GL_TEXTURE0);
        glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
        for (std::size_t index = 0; index < graph.targets.size(); ++index) {
            const auto& extent = required[index];
            if (!extent.width) continue;
            if (graph.targets[index].history) {
                const auto ensure = [&](View& image) {
                    if (image.texture) return true;
                    if (!allocate(image, extent, error)) return false;
                    historyBytes_ += bytes(image);
                    return clear_history(image, clear_color(graph.targets[index]), error);
                };
                if (!ensure(history->previous[index]) || (written[index] && !ensure(history->current[index]))) return false;
            } else {
                auto& image = scratch_[index];
                if (!image.texture && !allocate(image, extent, error)) return false;
                image.repeat = extent.repeat;
            }
        }
        return okay(error);
    }
};
} // namespace liveshell_gpu_scene
