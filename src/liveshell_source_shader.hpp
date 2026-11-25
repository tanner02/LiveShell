// Immutable inputs for a standalone planar material pass. GPL-3.0.
#pragma once
#include "liveshell_scene_artwork.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace liveshell_source_shader {
inline constexpr int legacyMaxPrograms = 24;
inline constexpr int schema91MaxPrograms = 32;
inline constexpr int maxPrograms = 64;
inline constexpr int legacyMaxGraphs = 24;
inline constexpr int maxGraphs = 96;
inline constexpr int legacyMaxGraphPasses = 8;
inline constexpr int legacyMaxGraphTargets = 4;
inline constexpr int maxGraphPasses = 24;
inline constexpr int maxGraphTargets = 12;
inline constexpr int orderedGraphVersion = 68;
inline constexpr int maxGraphScale = 8;
inline constexpr int maxGraphTargetExtent = 2048;
inline constexpr std::size_t maxTextureFrames = 256;
inline constexpr std::size_t maxSceneLayers = 512;
inline constexpr int legacyLayerEffects = 16, maxLayerEffects = 24;
inline constexpr unsigned maxHistoryKey = maxSceneLayers * maxLayerEffects;
inline constexpr std::size_t maxStageBytes = 192 * 1024;
inline constexpr std::size_t maxUniforms = 48;
inline constexpr std::size_t maxOverrides = 16;
inline constexpr int legacyMaxTextureSlot = 3;
inline constexpr int maxTextureSlot = 7;
inline constexpr int legacyMaxCaptures = 8;
inline constexpr int maxCaptures = 64;
inline constexpr int unbound = -2;
inline constexpr int entry = -1;
inline constexpr int sceneInput = -3;
inline constexpr int firstCapture = -4;
inline constexpr int repeatingEntry = firstCapture - maxCaptures;

inline int capture_index(int source) {
    return source <= firstCapture && source > firstCapture - maxCaptures ? firstCapture - source : -1;
}

enum class Type { Float, Int, Bool, Vec2, Vec3, Vec4 };

struct Uniform {
    std::string name;
    Type type = Type::Float;
    std::array<double, 4> value{};
};

struct UniformOverride {
    int pass = 0, uniform = 0;
    Type type = Type::Float;
    std::array<double, 4> value{};
};

struct TextureFrame {
    int asset = -1;
    double duration = 0;
};

struct Texture {
    int slot = 0, asset = -1;
    bool repeat = false;
    std::array<double, 2> uvScale{1, 1};
    liveshell_scene_artwork::Provider mediaArtwork=liveshell_scene_artwork::Provider::None;
    std::vector<TextureFrame> frames{};
};

struct Program {
    std::string vertex, fragment;
    std::vector<Uniform> uniforms;
    std::vector<Texture> textures;
    // Absence is the original direct pass with an implicit dynamic slot zero.
    std::optional<std::vector<int>> inputs{};
    bool effectProjection = false;
    bool sceneInputs = false;
    bool audioSpectrum = false;
    bool inverseMvp = false;
    bool localPixelGeometry = false;
    // For a standalone composition effect, slot zero uses the layer's original input.
    bool layerInputA = false;
    bool puppetLocal = false;
};

struct Pass {
    int program = -1, target = -1;
    std::array<int, maxTextureSlot + 1> inputs{unbound, unbound, unbound, unbound,
                                             unbound, unbound, unbound, unbound};
    int copySource = -1;
    int swapSource = -1;
};

enum class TargetFormat { Rgba8, R8, R16f, Rg16f, Rgba16f };

inline constexpr std::size_t target_bytes_per_pixel(TargetFormat format) {
    switch (format) {
        case TargetFormat::Rgba8: return 4;
        case TargetFormat::R8: return 1;
        case TargetFormat::R16f: return 2;
        case TargetFormat::Rg16f: return 4;
        case TargetFormat::Rgba16f: return 8;
    }
    return 0;
}

struct Target {
    int scale = 1, width = 0, height = 0, fit = 0;
    TargetFormat format = TargetFormat::Rgba8;
    bool repeat = false;
    bool history = false;
    std::optional<std::array<double, 4>> clear;

    Target() = default;
    Target(int downscale) : scale(downscale) {}
};

inline bool valid(const Target& target) {
    if (!target_bytes_per_pixel(target.format)) return false;
    if (target.clear) {
        const bool unorm = target.format == TargetFormat::Rgba8 || target.format == TargetFormat::R8;
        const double min = unorm ? 0.0 : -65504.0;
        const double max = unorm ? 1.0 : 65504.0;
        for (const double component : *target.clear)
            if (!(component >= min && component <= max)) return false;
    }
    if (target.fit != 0)
        return target.fit >= 1 && target.fit <= maxGraphTargetExtent &&
               !target.scale && !target.width && !target.height && !target.repeat;
    if (target.scale != 0)
        return target.scale >= 1 && target.scale <= maxGraphScale && !target.width && !target.height &&
               !target.repeat;
    return target.width >= 1 && target.width <= maxGraphTargetExtent &&
           target.height >= 1 && target.height <= maxGraphTargetExtent;
}

inline std::array<int, 2> target_extent(const Target& target, int width, int height) {
    if (target.fit > 0) {
        const int longest = std::max(width, height);
        if (longest <= target.fit) return {std::max(1, width), std::max(1, height)};
        // Fit only downsizes. Round each proportional axis to the nearest pixel, with a minimum of one.
        const auto fit_axis = [&](int axis) {
            return std::max(1, int((std::int64_t(axis) * target.fit + longest / 2) / longest));
        };
        return {fit_axis(width), fit_axis(height)};
    }
    if (target.scale) {
        const auto scale_axis = [&](int axis) {
            return axis / target.scale + (axis % target.scale > 0);
        };
        return {scale_axis(width), scale_axis(height)};
    }
    return {target.width, target.height};
}

struct Graph {
    std::vector<Target> targets;
    std::vector<Pass> passes;
};

inline bool has_history(const Graph& graph) {
    return std::any_of(graph.targets.begin(), graph.targets.end(), [](const Target& target) {
        return target.history;
    });
}

inline bool dynamic_slot(const Program& p, int slot) {
    return p.inputs ? std::find(p.inputs->begin(), p.inputs->end(), slot) != p.inputs->end() : slot == 0;
}

inline unsigned components(Type type) {
    switch (type) {
        case Type::Float: case Type::Int: case Type::Bool: return 1;
        case Type::Vec2: return 2;
        case Type::Vec3: return 3;
        case Type::Vec4: return 4;
    }
    return 0;
}

inline bool valid_value(Type type, const std::array<double, 4>& value) {
    const auto count = components(type);
    if (!count) return false;
    for (unsigned i = 0; i < count; ++i) {
        const double x = value[i];
        if (!std::isfinite(x) || std::abs(x) > 1e9 ||
            (type == Type::Int && x != std::floor(x)) ||
            (type == Type::Bool && x != 0 && x != 1)) return false;
    }
    return true;
}

inline bool valid_overrides(const std::vector<UniformOverride>& values, bool graph) {
    if (values.size() > maxOverrides) return false;
    for (std::size_t i = 0; i < values.size(); ++i) {
        const auto& o = values[i];
        if (o.pass < 0 || o.pass >= (graph ? maxGraphPasses : 1) ||
            o.uniform < 0 || std::size_t(o.uniform) >= maxUniforms || !valid_value(o.type, o.value))
            return false;
        for (std::size_t j = 0; j < i; ++j)
            if (values[j].pass == o.pass && values[j].uniform == o.uniform) return false;
    }
    return true;
}

inline const Uniform* find_uniform(const std::vector<Program>& programs, const std::vector<Graph>& graphs,
                                  bool graph, int index, int pass, int uniform) {
    if (graph) {
        if (index < 0 || std::size_t(index) >= graphs.size() || pass < 0 ||
            std::size_t(pass) >= graphs[index].passes.size()) return nullptr;
        const auto& graphPass = graphs[index].passes[pass];
        if (graphPass.copySource >= 0 || graphPass.swapSource >= 0) return nullptr;
        index = graphPass.program;
    } else if (pass != 0) return nullptr;
    if (index < 0 || std::size_t(index) >= programs.size() || uniform < 0 ||
        std::size_t(uniform) >= programs[index].uniforms.size()) return nullptr;
    return &programs[index].uniforms[uniform];
}

inline bool uniform_name(std::string_view name, bool sceneInputs) {
    const auto letter = [](char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_'; };
    if (name.empty() || name.size() > 64 || !letter(name.front()) || name.substr(0, 3) == "gl_" ||
        name == "g_Time" || name == "g_ModelViewProjectionMatrix" || name == "g_ModelViewProjectionMatrixInverse" ||
        name == "g_EffectModelViewProjectionMatrix" || name.substr(0, 9) == "g_Texture") return false;
    if (sceneInputs && (name == "g_Frametime" || name == "g_PointerPosition" ||
        name == "g_PointerPositionLast" || name == "g_PointerState" ||
        name == "g_EffectTextureProjectionMatrixInverse")) return false;
    for (char c : name) if (!letter(c) && !(c >= '0' && c <= '9')) return false;
    return true;
}

inline bool valid(const Program& p, std::size_t assetCount) {
    for (const auto* stage : {&p.vertex, &p.fragment})
        if (stage->size() > maxStageBytes || stage->compare(0, 18, "#version 330 core\n") != 0 ||
            stage->find('\0') != std::string::npos) return false;
    if ((p.effectProjection && !p.inputs) || (p.layerInputA && p.inputs) ||
        (p.localPixelGeometry && (p.inputs || p.layerInputA)) ||
        (p.puppetLocal && (p.inputs || p.effectProjection || p.sceneInputs || p.audioSpectrum ||
            p.inverseMvp || p.localPixelGeometry || p.layerInputA)) ||
        p.uniforms.size() > maxUniforms ||
        p.textures.size() > maxTextureSlot + std::size_t(p.inputs.has_value()))
        return false;
    for (std::size_t i = 0; i < p.uniforms.size(); ++i) {
        const auto& u = p.uniforms[i];
        if (!valid_value(u.type, u.value) || !uniform_name(u.name,p.sceneInputs)) return false;
        if (p.audioSpectrum) {
            constexpr std::string_view prefix = "g_AudioSpectrum";
            const std::string_view name = u.name;
            if (name.substr(0, prefix.size()) == prefix) {
                const auto suffix = name.substr(prefix.size());
                if (suffix == "16Left" || suffix == "16Right" || suffix == "32Left" ||
                    suffix == "32Right" || suffix == "64Left" || suffix == "64Right") return false;
            }
        }
        for (std::size_t j = 0; j < i; ++j) if (p.uniforms[j].name == u.name) return false;
    }
    std::array<bool, maxTextureSlot + 1> used{};
    if (p.inputs) {
        if (p.inputs->size() > used.size()) return false;
        for (const auto slot : *p.inputs) {
            if (slot < 0 || slot > maxTextureSlot || used[slot]) return false;
            used[slot] = true;
        }
    } else used[0] = true;
    for (const auto& t : p.textures) {
        if (t.slot < 0 || t.slot > maxTextureSlot || used[t.slot] || t.asset < 0 ||
            std::size_t(t.asset) >= assetCount ||
            (t.mediaArtwork!=liveshell_scene_artwork::Provider::None&&
             (p.puppetLocal||t.slot==0||!liveshell_scene_artwork::isProvider(t.mediaArtwork))) ||
            !(t.uvScale[0] > 0 && t.uvScale[0] <= 1 && t.uvScale[1] > 0 && t.uvScale[1] <= 1))
            return false;
        if (!t.frames.empty()) {
            if (p.puppetLocal||t.mediaArtwork!=liveshell_scene_artwork::Provider::None||
                t.uvScale!=std::array<double,2>{1,1}||t.frames.size()<2||t.frames.size()>maxTextureFrames||
                t.frames.front().asset!=t.asset) return false;
            double end=0;
            for (const auto& frame : t.frames) {
                if (frame.asset<0||std::size_t(frame.asset)>=assetCount||
                    !(frame.duration>0&&frame.duration<=60)||!(end+frame.duration>end)) return false;
                end+=frame.duration;
            }
        }
        used[t.slot] = true;
    }
    return true;
}

inline bool same_copy_layout(const Target& source, const Target& destination) {
    return source.fit == destination.fit && source.scale == destination.scale && source.width == destination.width &&
           source.height == destination.height && source.format == destination.format;
}

inline bool valid(const Graph& graph, const std::vector<Program>& programs, bool externalInputs = true,
                  bool ordered = true) {
    if (graph.targets.size() > std::size_t(ordered ? maxGraphTargets : legacyMaxGraphTargets) ||
        graph.passes.empty() || graph.passes.size() > std::size_t(ordered ? maxGraphPasses : legacyMaxGraphPasses))
        return false;
    for (const auto& target : graph.targets) if (!valid(target)) return false;
    std::array<bool, maxGraphTargets> written{};
    std::array<bool, maxGraphTargets> swapped{};
    bool finalSeen = false;
    const auto local = [&](int target) { return target >= 0 && std::size_t(target) < graph.targets.size(); };
    const auto noInputs = [](const Pass& pass) {
        return std::all_of(pass.inputs.begin(), pass.inputs.end(), [](int input) { return input == unbound; });
    };
    for (const auto& pass : graph.passes) {
        if (pass.swapSource >= 0) {
            const int source = pass.swapSource, destination = pass.target;
            if (!ordered || !finalSeen || pass.program != -1 || pass.copySource != -1 || !noInputs(pass) ||
                !local(source) || !local(destination) || source == destination ||
                !graph.targets[source].history ||
                !graph.targets[destination].history || !same_copy_layout(graph.targets[source], graph.targets[destination]) ||
                graph.targets[source].repeat != graph.targets[destination].repeat)
                return false;
            swapped[source] = swapped[destination] = true;
            continue;
        }
        if (pass.swapSource != -1 || finalSeen || (pass.target != -1 && !local(pass.target)))
            return false;
        finalSeen = pass.target == -1;
        if (pass.copySource >= 0) {
            const int source = pass.copySource;
            if (finalSeen || pass.program != -1 || source == pass.target || !local(source) ||
                (!graph.targets[source].history && !written[source]) ||
                !same_copy_layout(graph.targets[source], graph.targets[pass.target]) ||
                !noInputs(pass))
                return false;
        } else {
            if (pass.copySource != -1 || pass.program < 0 || std::size_t(pass.program) >= programs.size())
                return false;
            const auto& program = programs[pass.program];
            if (program.layerInputA) return false;
            if (program.effectProjection &&
                std::find(pass.inputs.begin(), pass.inputs.end(), sceneInput) == pass.inputs.end()) return false;
            for (int slot = 0; slot <= maxTextureSlot; ++slot) {
                const int source = pass.inputs[slot];
                if ((source != unbound) != dynamic_slot(program, slot)) return false;
                if (source == entry || source == repeatingEntry || source == unbound) continue;
                if (externalInputs && (source == sceneInput || capture_index(source) >= 0)) continue;
                if (!local(source)) return false;
                const bool history = graph.targets[source].history;
                if (source == pass.target) {
                    if (!history || (ordered && written[source])) return false;
                } else if (!history && !written[source]) return false;
            }
        }
        if (pass.target >= 0) {
            if (!ordered && written[pass.target] && graph.targets[pass.target].history) return false;
            written[pass.target] = true;
        }
    }
    for (std::size_t target = 0; target < graph.targets.size(); ++target)
        if (graph.targets[target].history && !written[target] && !swapped[target]) return false;
    return finalSeen;
}
} // namespace liveshell_source_shader
