// Reusable exact-size textures for sequential local scene effects. GPL-3.0.
#pragma once

#include "frame_renderer.hpp"
#include "../../src/liveshell_canvas.hpp"
#include <algorithm>
#include <array>
#include <string>

namespace liveshell_gpu_scene {

template<std::size_t Count>
class SceneExtentTextures {
public:
    using Names = std::array<GLuint,Count>;
    explicit SceneExtentTextures(GLint filter) : filter_(filter) {}
    SceneExtentTextures(const SceneExtentTextures&) = delete;
    SceneExtentTextures& operator=(const SceneExtentTextures&) = delete;

    const Names* acquire(int width, int height, std::string& error) {
        if (width < 1 || height < 1 || width > axisLimit || height > axisLimit) {
            error = "Invalid scene texture extent";
            return nullptr;
        }
        const auto end = entries_.begin() + size_;
        const auto match = std::find_if(entries_.begin(), end, [=](const Entry& entry) {
            return entry.width == width && entry.height == height;
        });
        if (match != end) {
            std::rotate(entries_.begin(), match, match + 1);
            return &entries_.front().names;
        }

        // Keep the same peak storage as a single maximum-size texture set.
        const auto bytes = storageBytes(width, height);
        glActiveTexture(GL_TEXTURE0);
        glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
        while (size_ == entries_.size() || bytes > byteLimit - bytes_) {
            auto& entry = entries_[--size_];
            bytes_ -= storageBytes(entry.width, entry.height);
            // An unbound FBO can still reference an evicted texture. Release
            // its image storage before deleting its name.
            for (const auto name : entry.names) {
                glBindTexture(GL_TEXTURE_2D, name);
                glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 0, 0, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
            }
            glDeleteTextures(Count, entry.names.data());
            entry = {};
        }

        Entry entry{width, height, {}};
        glGenTextures(Count, entry.names.data());
        const bool created = std::all_of(entry.names.begin(), entry.names.end(), [](GLuint name) { return name != 0; });
        if (created) for (const auto name : entry.names) {
            glBindTexture(GL_TEXTURE_2D, name);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filter_);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filter_);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        }
        bool okay = created;
        while (glGetError() != GL_NO_ERROR) okay = false;
        if (!okay) {
            glDeleteTextures(Count, entry.names.data());
            error = "Could not allocate scene texture storage";
            return nullptr;
        }

        std::move_backward(entries_.begin(), entries_.begin() + size_, entries_.begin() + size_ + 1);
        entries_.front() = entry;
        ++size_;
        bytes_ += bytes;
        return &entries_.front().names;
    }

    void cleanup() {
        for (std::size_t i = 0; i < size_; ++i)
            glDeleteTextures(Count, entries_[i].names.data());
        abandon_context();
    }

    void abandon_context() {
        entries_ = {};
        size_ = bytes_ = 0;
    }

private:
    struct Entry {
        int width, height;
        Names names;
    };
    static constexpr int axisLimit = liveshell_canvas::Canvas::standardAxisLimit;
    static constexpr std::size_t storageBytes(int width, int height) {
        return std::size_t(width) * height * 4 * Count;
    }
    static constexpr std::size_t byteLimit = storageBytes(axisLimit, axisLimit);
    std::array<Entry,8> entries_{};
    std::size_t size_ = 0, bytes_ = 0;
    GLint filter_;
};

} // namespace liveshell_gpu_scene
