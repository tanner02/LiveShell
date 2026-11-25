// Bounded value codec for an already evaluated planar scene. GPL-3.0.
// No script execution, filesystem access, native struct dumps, or GL calls.
#pragma once
#include "../../src/liveshell_layers.hpp"
#include "../../src/liveshell_prepared_protocol.hpp"
#include <cstring>
#include <utility>

namespace liveshell_prepared_baseline {
using namespace liveshell_prepared;
namespace scene_detail {
inline const char* const blends[] = {"source-over", "copy", "lighter", "multiply", "screen", "source-in", "destination-in", "destination-out"};
// Append-only vocabulary: old tags/layout remain byte-identical. A consumer
// without tag 5 rejects it, allowing the main runtime to keep CPU playback.
inline const char* const effects[] = {"opacity", "waterwaves", "pulse", "spin", "shake", "blurprecise3"};
template<std::size_t N> inline int code(const std::string& name, const char* const (&names)[N]) {
    for (std::size_t i = 0; i < N; ++i) if (name == names[i]) return int(i);
    return -1;
}
inline bool scalar(double v) { return std::isfinite(v) && std::abs(v) <= 1e9; }
inline bool fail(std::string& error, const char* text) { error = text; return false; }
struct Writer {
    std::vector<std::uint8_t> bytes;
    bool okay = true;
    void integer(std::uint64_t value, unsigned count) {
        if (!okay || bytes.size() > max_body_bytes - count) { okay = false; return; }
        const auto at = bytes.size(); bytes.resize(at + count);
        protocol_detail::write(bytes.data() + at, value, count);
    }
    void number(double value) {
        static_assert(sizeof(double) == 8 && std::numeric_limits<double>::is_iec559, "IEEE binary64 required");
        std::uint64_t bits = 0; std::memcpy(&bits, &value, 8); integer(bits, 8);
    }
};
struct Reader {
    const std::uint8_t* data;
    std::size_t size, at = 0;
    bool okay = true;
    std::uint64_t integer(unsigned count) {
        if (!okay || count > size - at) { okay = false; return 0; }
        const auto value = protocol_detail::read(data + at, count); at += count; return value;
    }
    double number() {
        const auto bits = integer(8); double value = 0; std::memcpy(&value, &bits, 8);
        if (!scalar(value)) okay = false;
        return value;
    }
};
template<class Archive, class Effect> inline void effect_values(Archive& archive, Effect& e) {
    archive(e.speed); archive(e.phase); archive(e.amount); archive(e.power);
    for (auto& x : e.center) archive(x);
    archive(e.ratio); archive(e.masksize); archive(e.feather); archive(e.axis);
    for (auto& x : e.bounds) archive(x);
    for (auto& x : e.tintlow) archive(x);
    for (auto& x : e.tinthigh) archive(x);
    archive(e.alpha);
    for (auto& x : e.timeOffsetUvScale) archive(x);
    for (auto& x : e.flowUvScale) archive(x);
    for (auto& x : e.maskUvScale) archive(x);
    auto& w = e.water;
    archive(w.speed); archive(w.scale); archive(w.exponent); archive(w.strength); archive(w.direction);
    archive(w.speed2); archive(w.scale2); archive(w.offset2); archive(w.exponent2); archive(w.direction2);
    for (auto& p : w.points) for (auto& x : p) archive(x);
    archive(e.shake.speed); archive(e.shake.strength);
    for (auto& x : e.shake.friction) archive(x);
    for (auto& x : e.shake.bounds) archive(x);
}
template<class Archive, class Layer> inline void layer_values(Archive& archive, Layer& l) {
    archive(l.x); archive(l.y); archive(l.width); archive(l.height);
    archive(l.scaleX); archive(l.scaleY); archive(l.angle); archive(l.alpha);
    for (auto& x : l.color) archive(x);
}
inline bool asset(int value, std::size_t count, bool optional = false) {
    return (optional && value == -1) || (value >= 0 && std::size_t(value) < count);
}
// Validate only draw-used state: animation lists/nodes/models were resolved by
// prepare() and are intentionally absent from this value message.
inline bool validate(const liveshell_layers::PreparedScene& frame, std::size_t assets,
                     std::uint32_t& vertices, std::uint32_t& indices, std::string& error) {
    using namespace liveshell_layers;
    vertices = indices = 0;
    if (assets > 1024 || frame.layers.size() > 128 || frame.geometry.size() != frame.layers.size() ||
        frame.outputWidth < 1 || frame.outputWidth > 2048 || frame.outputHeight < 1 || frame.outputHeight > 2048 ||
        !scalar(frame.authoredWidth) || !scalar(frame.authoredHeight) || frame.authoredWidth < 1e-6 || frame.authoredHeight < 1e-6 ||
        !scalar(frame.effectTime)) return fail(error, "Invalid prepared scene bounds");
    for (const auto x : frame.clearcolor) if (!scalar(x)) return fail(error, "Invalid prepared clear color");
    for (std::size_t i = 0; i < frame.layers.size(); ++i) {
        const auto& layer = frame.layers[i];
        bool finite = true;
        auto check = [&](double x) { finite = finite && scalar(x); };
        layer_values(check, layer);
        if (!finite || !asset(layer.asset, assets) || code(layer.blend, blends) < 0 || layer.effects.size() > 16 ||
            layer.width < 1e-6 || layer.height < 1e-6 || !scalar(layer.width * layer.scaleX) ||
            !scalar(layer.height * layer.scaleY) || layer.puppet < -1 || layer.puppet >= 128 || layer.font != -1 || !layer.text.empty())
            return fail(error, "Invalid prepared layer");
        for (const auto& e : layer.effects) {
            if (e.type == "blurprecise3" && !fixed_blur3(e))
                return fail(error, "Unsupported fixed prepared blur parameters");
            finite = true; effect_values(check, e);
            auto water = e.water;
            if (!finite || code(e.type, effects) < 0 || !asset(e.mask, assets, true) ||
                !asset(e.timeOffset, assets, true) || !asset(e.flow, assets, true) ||
                e.ratio <= 1e-9 || e.feather < 0 || e.masksize < 0 || e.bounds[1] <= e.bounds[0] ||
                e.amount < 0 || e.power < 0 || e.power > 16 ||
                e.timeOffsetUvScale[0] <= 0 || e.timeOffsetUvScale[1] <= 0 ||
                e.flowUvScale[0] <= 0 || e.flowUvScale[1] <= 0 || e.maskUvScale[0] <= 0 || e.maskUvScale[1] <= 0 ||
                !liveshell_waterwaves::prepare(water) || !liveshell_shake::prepare(e.shake))
                return fail(error, "Invalid prepared effect");
            if ((e.type != "opacity" && e.type != "waterwaves" && e.type != "shake" && e.mask != -1) ||
                (e.type != "waterwaves" && e.type != "shake" && e.timeOffset != -1) ||
                (e.type != "waterwaves" && e.timeOffsetUvScale != std::array<double, 2>{1, 1}) ||
                (e.type != "shake" && (e.flow != -1 || e.flowUvScale != std::array<double, 2>{1, 1} || e.maskUvScale != std::array<double, 2>{1, 1})))
                return fail(error, "Unexpected prepared effect texture");
        }
        const auto& mesh = frame.geometry[i];
        if (mesh.vertices.size() > 16384 || mesh.indices.size() % 3 || mesh.indices.size() > 32768u * 3 ||
            (layer.puppet < 0 && (!mesh.vertices.empty() || !mesh.indices.empty())))
            return fail(error, "Invalid prepared mesh bounds");
        vertices += std::uint32_t(mesh.vertices.size()); indices += std::uint32_t(mesh.indices.size());
        if (vertices > 65536 || indices > 131072u * 3) return fail(error, "Prepared geometry total limit");
        for (const auto& v : mesh.vertices)
            if (!scalar(v.x) || !scalar(v.y) || !scalar(v.u) || !scalar(v.v)) return fail(error, "Invalid prepared vertex");
        for (const auto index : mesh.indices) if (index >= mesh.vertices.size()) return fail(error, "Invalid prepared index");
    }
    return true;
}
inline std::uint16_t texture(int index) { return index < 0 ? UINT16_MAX : std::uint16_t(index); }
inline int texture(std::uint64_t index) { return index == UINT16_MAX ? -1 : int(index); }
} // namespace scene_detail

inline bool encode_scene(const liveshell_layers::PreparedScene& frame, std::size_t assetCount,
                         std::vector<std::uint8_t>& out, std::string& error) {
    using namespace scene_detail;
    std::uint32_t vertices = 0, indices = 0;
    if (!validate(frame, assetCount, vertices, indices, error)) return false;
    Writer w;
    std::size_t effectCount = 0;
    for (const auto& layer : frame.layers) effectCount += layer.effects.size();
    const auto encodedBytes = 80 + frame.layers.size() * 104 + effectCount * 400 +
        std::size_t(vertices) * 32 + std::size_t(indices) * 4;
    if (encodedBytes > max_body_bytes) return fail(error, "Prepared message byte limit");
    w.bytes.reserve(encodedBytes);
    w.integer(0x5350534c, 4); w.integer(1, 2); w.integer(0, 2); // LSPS, value schema v1.
    w.integer(frame.outputWidth, 2); w.integer(frame.outputHeight, 2);
    w.integer(assetCount, 2); w.integer(frame.layers.size(), 2);
    w.number(frame.authoredWidth); w.number(frame.authoredHeight);
    for (const auto x : frame.clearcolor) w.number(x);
    w.number(frame.effectTime); w.integer(vertices, 4); w.integer(indices, 4);
    auto number = [&](const double& x) { w.number(x); };
    for (std::size_t i = 0; i < frame.layers.size(); ++i) {
        const auto& layer = frame.layers[i]; const auto& mesh = frame.geometry[i];
        w.integer(layer.asset, 2); w.integer(layer.puppet >= 0, 1); w.integer(layer.visible, 1);
        w.integer(code(layer.blend, blends), 1); w.integer(layer.effects.size(), 1); w.integer(0, 2);
        w.integer(mesh.vertices.size(), 4); w.integer(mesh.indices.size(), 4);
        layer_values(number, layer);
        for (const auto& e : layer.effects) {
            w.integer(code(e.type, effects), 1);
            const auto flags = unsigned(e.water.dualWaves) | (unsigned(e.water.perspective) << 1) |
                (unsigned(e.shake.noise) << 2) | (unsigned(e.shake.direction) << 3);
            w.integer(flags, 1); w.integer(texture(e.mask), 2);
            w.integer(texture(e.timeOffset), 2); w.integer(texture(e.flow), 2);
            effect_values(number, e);
        }
        for (const auto& v : mesh.vertices) { w.number(v.x); w.number(v.y); w.number(v.u); w.number(v.v); }
        for (const auto index : mesh.indices) w.integer(index, 4);
    }
    if (!w.okay || w.bytes.size() != encodedBytes) return fail(error, "Prepared message byte limit");
    out = std::move(w.bytes); error.clear(); return true;
}

inline bool decode_scene(const std::uint8_t* data, std::size_t size, std::size_t assetCount,
                         liveshell_layers::PreparedScene& out, std::string& error) {
    using namespace scene_detail;
    if (!data || size < 80 || size > max_body_bytes || assetCount > 1024) return fail(error, "Prepared message size/asset limit");
    Reader r{data, size};
    if (r.integer(4) != 0x5350534c || r.integer(2) != 1 || r.integer(2) != 0) return fail(error, "Prepared schema version");
    liveshell_layers::PreparedScene candidate;
    candidate.outputWidth = int(r.integer(2)); candidate.outputHeight = int(r.integer(2));
    if (r.integer(2) != assetCount) return fail(error, "Prepared asset count mismatch");
    const auto layers = r.integer(2);
    if (layers > 128) return fail(error, "Prepared layer count limit");
    candidate.authoredWidth = r.number(); candidate.authoredHeight = r.number();
    for (auto& x : candidate.clearcolor) x = r.number();
    candidate.effectTime = r.number();
    const auto expectedVertices = r.integer(4), expectedIndices = r.integer(4);
    if (expectedVertices > 65536 || expectedIndices > 131072u * 3) return fail(error, "Prepared geometry count limit");
    candidate.layers.resize(layers); candidate.geometry.resize(layers);
    std::uint64_t totalVertices = 0, totalIndices = 0;
    auto number = [&](double& x) { x = r.number(); };
    for (std::size_t i = 0; i < layers; ++i) {
        auto& layer = candidate.layers[i]; auto& mesh = candidate.geometry[i];
        layer.asset = int(r.integer(2)); const auto puppet = r.integer(1), visible = r.integer(1);
        const auto blend = r.integer(1), effectsCount = r.integer(1), reserved = r.integer(2);
        const auto vertices = r.integer(4), indices = r.integer(4);
        if (!r.okay || puppet > 1 || visible > 1 || blend >= 8 || effectsCount > 16 || reserved ||
            vertices > 16384 || indices > 32768u * 3 || indices % 3 || (!puppet && (vertices || indices)))
            return fail(error, "Prepared layer header bounds");
        totalVertices += vertices; totalIndices += indices;
        if (totalVertices > expectedVertices || totalIndices > expectedIndices ||
            88 + effectsCount * 400 + vertices * 32 + indices * 4 > size - r.at)
            return fail(error, "Prepared layer byte/count bounds");
        layer.puppet = puppet ? 0 : -1; layer.visible = visible != 0; layer.blend = blends[blend];
        layer_values(number, layer); layer.effects.resize(effectsCount);
        for (auto& e : layer.effects) {
            const auto type = r.integer(1), flags = r.integer(1);
            e.mask = texture(r.integer(2)); e.timeOffset = texture(r.integer(2)); e.flow = texture(r.integer(2));
            if (!r.okay || type >= sizeof(effects)/sizeof(effects[0]) || (flags & ~31u) || ((flags >> 3) & 3) > 2)
                return fail(error, "Prepared effect flags");
            e.type = effects[type]; e.water.dualWaves = flags & 1; e.water.perspective = flags & 2;
            e.shake.noise = flags & 4; e.shake.direction = int((flags >> 3) & 3);
            effect_values(number, e);
            if (!r.okay || !liveshell_waterwaves::prepare(e.water)) return fail(error, "Prepared effect values");
        }
        mesh.vertices.resize(vertices); mesh.indices.resize(indices);
        for (auto& v : mesh.vertices) { v.x = r.number(); v.y = r.number(); v.u = r.number(); v.v = r.number(); }
        for (auto& index : mesh.indices) index = std::uint32_t(r.integer(4));
        if (!r.okay) return fail(error, "Invalid/truncated prepared values");
    }
    if (!r.okay || r.at != size || totalVertices != expectedVertices || totalIndices != expectedIndices)
        return fail(error, "Prepared byte/count mismatch");
    std::uint32_t vertices = 0, indices = 0;
    if (!validate(candidate, assetCount, vertices, indices, error)) return false;
    out = std::move(candidate); error.clear(); return true;
}
} // namespace liveshell_prepared
