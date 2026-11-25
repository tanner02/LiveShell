// Bounded value codec for an already evaluated planar scene. GPL-3.0.
// No script execution, filesystem access, native struct dumps, or GL calls.
#pragma once
#include "liveshell_layers.hpp"
#include "liveshell_prepared_protocol.hpp"
#include <cstring>
#include <utility>

namespace liveshell_prepared {
namespace scene_detail {
inline const char* const blends[] = {"source-over", "copy", "lighter", "multiply", "screen", "source-in", "destination-in", "destination-out"};
inline constexpr unsigned layer_color_blend_tag = sizeof(blends) / sizeof(blends[0]);
// Append-only vocabulary: old tags/layout remain byte-identical. A consumer
// without a new tag rejects it, allowing the main runtime to keep CPU playback.
inline const char* const effects[] = {"opacity", "waterwaves", "pulse", "spin", "shake", "blurprecise3", "blurprecise", "localcontrast", "foliagesway", "shine", "gradientcolor"};
inline constexpr std::size_t foliage_bytes = 2 + 7 * 8;
inline constexpr std::size_t shine_bytes = 2 * 2 + 4 + 1 + 13 * 8;
inline constexpr std::size_t god_rays_bytes = shine_bytes + 3 * 8 + 1;
inline constexpr std::size_t gradient_color_bytes = 2 + 1 + 10 * 8;
// Water Flow keeps its texture indices and UV scale in the base record.
inline constexpr std::size_t waterflow_bytes = 4 * 8 + 1;
inline constexpr std::size_t waterripple_bytes = 19 * 8 + 1;
inline constexpr std::size_t tint_bytes = 4 * 8 + 2;
inline constexpr std::size_t texture_blend_bytes = 8 + 1;
inline constexpr std::size_t quarter_blur_bytes = 8 * 8 + 4;
inline constexpr std::size_t shader_index_bytes = 1;
inline constexpr unsigned shader_pointer_flag = 1;
inline constexpr unsigned audio_spectrum_flag = 2;
inline constexpr unsigned artwork_flag = 4;
// Layer flag for ordinary effect inputs whose mesh carries normalized glyph quads.
inline constexpr unsigned raster_text_flag = 4;
inline constexpr unsigned particle_sheet_flag = 8;
inline constexpr unsigned particle_softness_flag = 16;
inline constexpr std::size_t particle_sheet_bytes = 6 * 8 + 1;
inline constexpr std::size_t particle_softness_bytes = 8;
inline constexpr unsigned projected_capture_flag = 0x8000;
inline constexpr unsigned processed_capture_flag = 0x4000;
inline constexpr unsigned viewport_capture_flag = 0x2000;
static_assert(liveshell_source_shader::maxGraphs <= (1u << (8 * shader_index_bytes)));
static_assert(liveshell_source_shader::maxPrograms <= (1u << (8 * shader_index_bytes)));
static_assert(liveshell_source_shader::maxCaptures < viewport_capture_flag);
inline constexpr std::size_t audio_spectrum_bytes = liveshell_web_audio::Spectrum{}.size() * 4;
// Wire-only tag: public effect type remains gradientcolor. Tag 10 retains its
// exact additive/default payload; tag 11 appends a nondefault blend mode byte.
inline constexpr unsigned gradient_blend_tag = 11;
inline constexpr unsigned waterflow_tag = 12;
inline constexpr unsigned waterripple_tag = 13;
inline constexpr unsigned tint_tag = 14;
inline constexpr unsigned texture_blend_tag = 15;
inline constexpr unsigned god_rays_tag = 16;
inline constexpr unsigned quarter_blur_tag = 17;
inline constexpr unsigned source_shader_tag = 18;
inline constexpr unsigned shader_graph_tag = 19;
inline constexpr unsigned live_source_shader_tag = 20;
inline constexpr unsigned live_shader_graph_tag = 21;
inline constexpr unsigned history_shader_graph_tag = 22;
inline constexpr unsigned precise_blur_preserve_alpha_tag = 23;
// Append a binary64 only for Waterwaves records with a nonzero perspective amount.
inline constexpr unsigned waterwaves_perspective_amount_flag = 1u << 5;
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
template<class Archive, class Sheet> inline void particle_sheet_values(Archive& archive, Sheet& sheet) {
    for (auto& x : sheet.first) archive(x);
    for (auto& x : sheet.next) archive(x);
    for (auto& x : sheet.extent) archive(x);
}
template<class Archive, class Params> inline void foliage_values(Archive& archive, Params& p) {
    archive(p.strength); archive(p.speed); archive(p.phase); archive(p.power);
    archive(p.ratio); archive(p.direction); archive(p.noiseScale);
}
template<class Archive, class Params> inline void shine_values(Archive& archive, Params& p) {
    archive(p.threshold); archive(p.noiseAmount); archive(p.noiseScale); archive(p.noiseSpeed);
    archive(p.length); archive(p.intensity); archive(p.direction); archive(p.speed);
    for (auto& x : p.color) archive(x);
    for (auto& x : p.blurScale) archive(x);
}
template<class Archive, class Params> inline void quarter_blur_values(Archive& archive, Params& p) {
    for (auto& x : p.scale) archive(x);
    for (auto& x : p.color) archive(x);
    for (auto& x : p.offset) archive(x);
    archive(p.alpha);
}
template<class Archive, class Params> inline void gradient_color_values(Archive& archive, Params& p) {
    archive(p.amount); archive(p.hueSpeed); archive(p.oscillate); archive(p.opacity);
    for (auto& x : p.color1) archive(x);
    for (auto& x : p.color2) archive(x);
}
template<class Archive, class Params> inline void waterflow_values(Archive& archive, Params& p) {
    archive(p.speed); archive(p.strength); archive(p.phaseScale); archive(p.feather);
}
template<class Archive, class Params> inline void waterripple_values(Archive& archive, Params& p) {
    archive(p.animationSpeed); archive(p.scale); archive(p.scrollSpeed); archive(p.direction);
    archive(p.ratio); archive(p.strength); archive(p.specularPower); archive(p.specularStrength);
    for (auto& x : p.specularColor) archive(x);
    for (auto& point : p.points) for (auto& x : point) archive(x);
}
template<class Archive, class Params> inline void tint_values(Archive& archive, Params& p) {
    for (auto& x : p.color) archive(x);
    archive(p.opacity);
}
inline bool asset(int value, std::size_t count, bool optional = false) {
    return (optional && value == -1) || (value >= 0 && std::size_t(value) < count);
}
inline bool artwork_layer(const liveshell_layers::Layer& layer) {
    return layer.puppet == -1 && layer.font == -1 && layer.text.empty() &&
        layer.nextFrameAsset == -1 &&
        !layer.atlasBorder && !layer.particleSprite && !layer.particleRibbon && !layer.particleSheet;
}
// Validate only draw-used state: animation lists/nodes/models were resolved by
// prepare() and are intentionally absent from this value message.
inline bool validate(const liveshell_layers::PreparedScene& frame, std::size_t assets,
                     std::uint32_t& vertices, std::uint32_t& indices, std::string& error) {
    using namespace liveshell_layers;
    vertices = indices = 0;
    for (const auto& image : frame.artwork)
        if (image && !liveshell_scene_artwork::valid(*image))
            return fail(error, "Invalid prepared artwork");
    const auto effectiveAssets = assets + liveshell_scene_artwork::count(frame.artwork);
    const auto artworkAsset = [&](int index) {
        return asset(index, effectiveAssets) && !asset(index, assets);
    };
    if (assets > 1024 || !validPreparedLayerBudget(frame.layers) || !validParticleCaptures(frame.layers) ||
        frame.geometry.size() != frame.layers.size() ||
        frame.outputWidth < 1 || frame.outputWidth > 2048 || frame.outputHeight < 1 || frame.outputHeight > 2048 ||
        !scalar(frame.authoredWidth) || !scalar(frame.authoredHeight) || frame.authoredWidth < 1e-6 || frame.authoredHeight < 1e-6 ||
        !scalar(frame.effectTime)) return fail(error, "Invalid prepared scene bounds");
    if (frame.shaderPointer && !validShaderPointer(*frame.shaderPointer))
        return fail(error, "Invalid prepared shader pointer");
    if (frame.audioSpectrum && !liveshell_web_audio::valid(*frame.audioSpectrum))
        return fail(error, "Invalid prepared audio spectrum");
    for (const auto x : frame.clearcolor) if (!scalar(x)) return fail(error, "Invalid prepared clear color");
    std::array<bool, liveshell_source_shader::maxCaptures> captureIds{};
    std::array<bool, liveshell_layers::maxShaderHistoryKey + 1> historyKeys{};
    std::size_t ribbonVertices=0;
    for (std::size_t i = 0; i < frame.layers.size(); ++i) {
        const auto& layer = frame.layers[i];
        if (layer.mediaArtwork != liveshell_scene_artwork::Provider::None)
            return fail(error, "Unresolved prepared layer artwork");
        if (layer.textMaxWidth || layer.textMaxRows || layer.textEllipsis)
            return fail(error, "Source text layout leaked into prepared layer");
        if (layer.emitter || layer.particleWarmupUs || layer.particleAtlas || layer.particleChildrenOnly ||
            layer.particleWorldSpace || !layer.particleChildren.empty())
            return fail(error, "Source particle emitter leaked into prepared layer");
        if (!validSpriteSampling(layer, assets)) return fail(error, "Invalid prepared sprite sampling");
        if (layer.copyBackground && !validCopyBackgroundLayer(layer)) return fail(error, "Invalid prepared Copy Background layer");
        bool finite = true;
        auto check = [&](double x) { finite = finite && scalar(x); };
        layer_values(check, layer);
        if (layer.particleQuadBasis) {
            for (double x : layer.particleQuadBasis->right) check(x);
            for (double x : layer.particleQuadBasis->up) check(x);
        }
        const bool composition = compositionLayer(layer);
        if (composition && !validCompositionLayer(layer))
            return fail(error, "Composition input requires an ordinary planar layer without animation");
        if (layer.viewportCapture && (!validViewportCapture(layer) || layer.width != frame.authoredWidth ||
            layer.height != frame.authoredHeight || layer.x != frame.authoredWidth * .5 ||
            layer.y != frame.authoredHeight * .5 || layer.angle != 0))
            return fail(error, "Invalid prepared viewport capture");
        if (layer.shaderCapture != -1 || layer.captureWhenHidden || layer.captureEffectOutput) {
            const int capture = layer.shaderCapture;
            if (!validShaderCaptureLayer(layer) || capture < 0 || capture >= liveshell_source_shader::maxCaptures || captureIds[capture])
                return fail(error, "Invalid prepared shader capture ID");
            captureIds[capture] = true;
        }
        if (!finite || (solidLayer(layer) ? !validSolidLayer(layer) : !asset(layer.asset, effectiveAssets, true)) ||
            (artworkAsset(layer.asset) && (!artwork_layer(layer) || layer.rasterText)) ||
            code(layer.blend, blends) < 0 || !validLayerColorBlend(layer) || layer.effects.size() > liveshell_source_shader::maxLayerEffects ||
            layer.width < 1e-6 || layer.height < 1e-6 || !scalar(layer.width * layer.scaleX) ||
            !scalar(layer.height * layer.scaleY) || layer.puppet < -1 || layer.puppet >= 128 || layer.font != -1 || !layer.text.empty())
            return fail(error, "Invalid prepared layer");
        for (const auto& e : layer.effects) {
            const bool waterflow = e.type == "waterflow";
            if (e.mediaArtwork != liveshell_scene_artwork::Provider::None)
                return fail(error, "Unresolved prepared effect artwork");
            if (artworkAsset(e.mask) || artworkAsset(e.timeOffset) ||
                (e.type != "textureblend" && artworkAsset(e.flow)))
                return fail(error, "Invalid prepared artwork effect texture");
            if (e.type != "waterwaves" && e.water.perspectiveAmount != 0)
                return fail(error, "Unexpected prepared Waterwaves perspective amount");
            if (!valid_filter_options(e))
                return fail(error, "Unsupported prepared filter options");
            if (e.historyKey) {
                if (historyKeys[e.historyKey]) return fail(error, "Duplicate shader history instance");
                historyKeys[e.historyKey] = true;
            }
            if (e.type == "sourceshader" || e.type == "shadergraph") {
                const int limit = e.type == "shadergraph" ? liveshell_source_shader::maxGraphs : liveshell_source_shader::maxPrograms;
                if ((layer.puppet >= 0 && e.type == "shadergraph") || e.shaderProgram < 0 || e.shaderProgram >= limit)
                    return fail(error, "Prepared shader effect has incompatible layer geometry or program index");
                continue;
            }
            if (e.type == "tint") {
                if (!asset(e.mask, assets, true))
                    return fail(error, "Invalid prepared Tint mask");
                continue;
            }
            if (e.type == "textureblend") {
                if (!asset(e.flow, effectiveAssets) || (artworkAsset(e.flow) && !artwork_layer(layer)))
                    return fail(error, "Invalid prepared Blend texture");
                continue;
            }
            if (e.quarterBlur) {
                if (layer.puppet >= 0 || !asset(e.mask, assets, true))
                    return fail(error, "Prepared Blur requires a planar layer and valid mask");
                continue;
            }
            if (e.type == "waterripple") {
                if (!asset(e.mask, assets, true) || !asset(e.flow, assets))
                    return fail(error, "Prepared Water Ripple requires valid textures");
                continue;
            }
            finite = true; effect_values(check, e);
            auto water = e.water;
            if (!finite || (!waterflow && e.type != "godrays" && code(e.type, effects) < 0) || !asset(e.mask, assets, true) ||
                !asset(e.timeOffset, assets, !waterflow) || !asset(e.flow, assets, !waterflow) ||
                e.ratio <= 1e-9 || e.feather < 0 || e.masksize < 0 || e.bounds[1] <= e.bounds[0] ||
                e.amount < 0 || e.power < 0 || e.power > 16 ||
                e.timeOffsetUvScale[0] <= 0 || e.timeOffsetUvScale[1] <= 0 ||
                e.flowUvScale[0] <= 0 || e.flowUvScale[1] <= 0 || e.maskUvScale[0] <= 0 || e.maskUvScale[1] <= 0 ||
                !liveshell_waterwaves::prepare(water) || !liveshell_shake::prepare(e.shake))
                return fail(error, "Invalid prepared effect");
            if ((e.type != "opacity" && e.type != "waterwaves" && e.type != "shake" && e.type != "foliagesway" && e.mask != -1) ||
                (e.type != "waterwaves" && e.type != "shake" && !waterflow && e.timeOffset != -1) ||
                (e.type != "waterwaves" && e.timeOffsetUvScale != std::array<double, 2>{1, 1}) ||
                (e.type != "shake" && !waterflow && (e.flow != -1 || e.flowUvScale != std::array<double, 2>{1, 1})) ||
                (e.type != "shake" && e.type != "foliagesway" && e.maskUvScale != std::array<double, 2>{1, 1}))
                return fail(error, "Unexpected prepared effect texture");
            if (e.type == "foliagesway" && !asset(e.foliageNoise, assets))
                return fail(error, "Invalid prepared foliage noise asset");
            if (e.shine && (layer.puppet >= 0 ||
                !asset(e.shineNoise, assets, true) || !asset(e.shineMask, assets, true)))
                return fail(error, "Invalid prepared Shine or God Rays assets or planar layer");
            if (e.type == "gradientcolor" && (!e.gradientColor || !e.gradientVisible ||
                !asset(e.gradientMask, assets, true)))
                return fail(error, "Invalid prepared Gradient Color assets");
            if (waterflow && layer.puppet >= 0)
                return fail(error, "Prepared Water Flow requires a planar layer");
        }
        const auto& mesh = frame.geometry[i];
        if (mesh.vertices.size() > 16384 || mesh.indices.size() % 3 || mesh.indices.size() > 32768u * 3 ||
            !validPlanarMesh(layer,mesh) ||
            (layer.rasterText && !validRasterText(layer, mesh)) ||
            (layer.puppet < 0 && !layer.particleRibbon && !layer.planarMesh && !layer.rasterText &&
                (!mesh.vertices.empty() || !mesh.indices.empty())) ||
            (layer.particleRibbon ? mesh.colors.size()!=mesh.vertices.size() : !mesh.colors.empty()))
            return fail(error, "Invalid prepared mesh bounds");
        if(layer.particleRibbon){
            ribbonVertices+=mesh.vertices.size();
            if(ribbonVertices>2*liveshell_particle2d::max_rope_points) return fail(error,"Prepared ribbon geometry budget exceeded");
            for(const auto& color:mesh.colors) for(double value:color)
                if(!(value>=0&&value<=1)) return fail(error,"Invalid prepared ribbon vertex color");
        }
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
inline constexpr std::uint16_t solid_source_word = 0xfffe;
inline constexpr std::uint16_t particle_run_word = 0xfffd;
inline constexpr unsigned run_visible = 1, run_atlas_border = 2, run_basis = 4,
    run_mix = 8, run_overbright = 16, run_sheet = 32, run_softness = 64;

inline unsigned layer_blend(const liveshell_layers::Layer& layer) {
    return layer.colorBlendMode ? layer_color_blend_tag + layer.colorBlendMode - 1 :
        unsigned(code(layer.blend, blends));
}
inline unsigned particle_run_flags(const liveshell_layers::Layer& layer) {
    return (layer.visible ? run_visible : 0) | (layer.atlasBorder ? run_atlas_border : 0) |
        (layer.particleQuadBasis ? run_basis : 0) | (layer.nextFrameAsset >= 0 ? run_mix : 0) |
        (layer.particleOverbright != 1 ? run_overbright : 0) |
        (layer.particleSheet ? run_sheet : 0) | (layer.particleSoftness ? run_softness : 0);
}
inline std::size_t particle_run_options(unsigned flags) {
    return (flags & run_mix ? 10 : 0) + (flags & run_overbright ? 8 : 0) +
        (flags & run_sheet ? particle_sheet_bytes : 0) + (flags & run_softness ? particle_softness_bytes : 0);
}
inline bool particle_run_eligible(const liveshell_layers::Layer& layer) {
    return layer.particleSprite && layer.asset >= 0 && layer.puppet < 0 && !layer.planarMesh &&
        !layer.rasterText && !layer.particleRibbon && !layer.particleRibbonRepeat && !layer.particleRefraction &&
        !layer.particleCaptureStart && !layer.copyBackground && !layer.viewportCapture &&
        !layer.captureWhenHidden && !layer.captureEffectOutput && layer.shaderCapture < 0 && layer.effects.empty();
}
inline bool same_number(double a, double b) {
    return std::memcmp(&a, &b, sizeof(double)) == 0;
}
inline bool same_particle_run_state(const liveshell_layers::Layer& a, const liveshell_layers::Layer& b,
                                    unsigned flags, unsigned blend) {
    if (!particle_run_eligible(b) || a.asset != b.asset || blend != layer_blend(b) ||
        flags != particle_run_flags(b)) return false;
    if ((flags & run_mix) && (a.nextFrameAsset != b.nextFrameAsset ||
        !same_number(a.nextFrameWeight, b.nextFrameWeight))) return false;
    if ((flags & run_overbright) && !same_number(a.particleOverbright, b.particleOverbright)) return false;
    if ((flags & run_softness) && !same_number(*a.particleSoftness, *b.particleSoftness)) return false;
    if (flags & run_sheet) {
        const auto& first = *a.particleSheet;
        const auto& next = *b.particleSheet;
        if (first.repeat != next.repeat) return false;
        for (std::size_t i = 0; i < 2; ++i) {
            if (!same_number(first.first[i], next.first[i]) || !same_number(first.next[i], next.next[i]) ||
                !same_number(first.extent[i], next.extent[i])) return false;
        }
    }
    return true;
}
template<class Archive, class Layer> inline void particle_draw_values(Archive& archive, Layer& layer) {
    layer_values(archive, layer);
    if (layer.particleQuadBasis) {
        for (auto& x : layer.particleQuadBasis->right) archive(x);
        for (auto& x : layer.particleQuadBasis->up) archive(x);
    }
}
inline std::array<double, 15> particle_draw_values(const liveshell_layers::Layer& layer) {
    std::array<double, 15> values{};
    std::size_t i = 0;
    auto save = [&](double value) { values[i++] = value; };
    particle_draw_values(save, layer);
    return values;
}
inline unsigned shared_value_count(unsigned mask) {
    unsigned count = 0;
    for (; mask; mask &= mask - 1) ++count;
    return count;
}
struct ParticleRun {
    std::size_t start, count, savings;
    unsigned blend, flags, shared;
};
inline std::vector<ParticleRun> particle_runs(const liveshell_layers::PreparedScene& frame) {
    std::vector<ParticleRun> runs;
    for (std::size_t i = 0; i < frame.layers.size();) {
        const auto& first = frame.layers[i];
        if (!particle_run_eligible(first)) {
            ++i;
            continue;
        }
        const unsigned flags = particle_run_flags(first), blend = layer_blend(first);
        const unsigned fields = flags & run_basis ? 15 : 11;
        unsigned shared = (1u << fields) - 1;
        const auto values = particle_draw_values(first);
        std::size_t end = i + 1;
        for (; end < frame.layers.size() && same_particle_run_state(first, frame.layers[end], flags, blend); ++end) {
            if (!shared) continue;
            const auto next = particle_draw_values(frame.layers[end]);
            for (unsigned field = 0; field < fields; ++field)
                if (!same_number(values[field], next[field])) shared &= ~(1u << field);
        }
        const auto count = end - i;
        if (count >= 2) {
            const auto savings = count * 16 - 10 +
                (count - 1) * (particle_run_options(flags) + shared_value_count(shared) * 8);
            runs.push_back({i, count, savings, blend, flags, shared});
        }
        i = end;
    }
    return runs;
}
inline void write_particle_run(Writer& w, const ParticleRun& run, const std::vector<liveshell_layers::Layer>& layers) {
    const auto& first = layers[run.start];
    w.integer(particle_run_word, 2);
    w.integer(run.count, 2);
    w.integer(first.asset, 2);
    w.integer(run.blend, 1);
    w.integer(run.flags, 1);
    w.integer(run.shared, 2);
    if (run.flags & run_mix) {
        w.integer(first.nextFrameAsset, 2);
        w.number(first.nextFrameWeight);
    }
    if (run.flags & run_overbright) w.number(first.particleOverbright);
    if (run.flags & run_sheet) {
        auto write = [&](double x) { w.number(x); };
        particle_sheet_values(write, *first.particleSheet);
        w.integer(first.particleSheet->repeat, 1);
    }
    if (run.flags & run_softness) w.number(*first.particleSoftness);
    const auto shared = [&](bool common, const liveshell_layers::Layer& layer) {
        unsigned field = 0;
        auto write = [&](double value) {
            if (bool(run.shared & (1u << field++)) == common) w.number(value);
        };
        particle_draw_values(write, layer);
    };
    shared(true, first);
    for (std::size_t i = run.start; i < run.start + run.count; ++i) shared(false, layers[i]);
}
inline bool read_particle_run(Reader& r, std::size_t assetCount, std::vector<liveshell_layers::Layer>& layers,
                              std::size_t& index) {
    const auto count = r.integer(2), asset = r.integer(2), blend = r.integer(1), flags = r.integer(1);
    const auto shared = unsigned(r.integer(2));
    const unsigned fields = flags & run_basis ? 15 : 11;
    if (!r.okay || count < 2 || count > layers.size() - index ||
        count > liveshell_particle2d::max_prepared_particles || asset >= assetCount ||
        blend >= layer_color_blend_tag + liveshell_color_blend::max_mode || flags & ~127u ||
        shared >= (1u << fields)) return false;
    const auto common = shared_value_count(shared);
    if (particle_run_options(flags) + (common + count * (fields - common)) * 8 > r.size - r.at) return false;
    liveshell_layers::Layer prototype;
    prototype.asset = int(asset);
    prototype.visible = (flags & run_visible) != 0;
    prototype.particleSprite = true;
    prototype.atlasBorder = (flags & run_atlas_border) != 0;
    if (blend < layer_color_blend_tag) prototype.blend = blends[blend];
    else prototype.colorBlendMode = int(blend - layer_color_blend_tag + 1);
    if (flags & run_basis) prototype.particleQuadBasis.emplace();
    if (flags & run_mix) {
        prototype.nextFrameAsset = int(r.integer(2));
        prototype.nextFrameWeight = r.number();
    }
    if (flags & run_overbright) {
        prototype.particleOverbright = r.number();
        if (prototype.particleOverbright == 1) return false;
    }
    if (flags & run_sheet) {
        auto& sheet = prototype.particleSheet.emplace();
        auto read = [&](double& value) { value = r.number(); };
        particle_sheet_values(read, sheet);
        const auto repeat = r.integer(1);
        if (repeat > 1) return false;
        sheet.repeat = repeat != 0;
    }
    if (flags & run_softness) prototype.particleSoftness = r.number();
    std::array<double, 15> values{};
    for (unsigned i = 0; i < fields; ++i)
        if (shared & (1u << i)) values[i] = r.number();
    for (std::size_t i = index; i < index + count; ++i) {
        auto& layer = layers[i];
        layer = prototype;
        unsigned field = 0;
        auto read = [&](double& value) {
            value = shared & (1u << field) ? values[field] : r.number();
            ++field;
        };
        particle_draw_values(read, layer);
    }
    index += count - 1; // Caller advances past the run's last layer.
    return r.okay;
}
} // namespace scene_detail

inline bool encode_scene(const liveshell_layers::PreparedScene& frame, std::size_t assetCount,
                         std::vector<std::uint8_t>& out, std::string& error, bool allowParticleRuns = false) {
    using namespace scene_detail;
    std::uint32_t vertices = 0, indices = 0;
    if (!validate(frame, assetCount, vertices, indices, error)) return false;
    Writer w;
    std::size_t effectCount = 0, extraEffectBytes = 0;
    for (const auto& layer : frame.layers) {
        effectCount += layer.effects.size();
        for (const auto& e : layer.effects) {
            if (e.water.perspectiveAmount != 0) extraEffectBytes += 8;
            if (e.type == "blurprecise") extraEffectBytes += 20;
            if (e.type == "localcontrast") extraEffectBytes += 16;
            if (e.type == "foliagesway") extraEffectBytes += foliage_bytes;
            if (e.type == "shine") extraEffectBytes += shine_bytes;
            if (e.type == "godrays") extraEffectBytes += god_rays_bytes;
            if (e.type == "gradientcolor") extraEffectBytes += gradient_color_bytes + (e.gradientColor->blendMode != 31);
            if (e.type == "waterflow") extraEffectBytes += waterflow_bytes;
            if (e.type == "waterripple") extraEffectBytes += waterripple_bytes;
            if (e.type == "tint") extraEffectBytes += tint_bytes;
            if (e.type == "textureblend") extraEffectBytes += texture_blend_bytes;
            if (e.quarterBlur) extraEffectBytes += quarter_blur_bytes;
            if (e.type == "sourceshader" || e.type == "shadergraph") extraEffectBytes += shader_index_bytes;
            if (e.historyKey) extraEffectBytes += 2;
            if (!e.shaderUniforms.empty() || e.historyKey) {
                ++extraEffectBytes;
                for (const auto& value : e.shaderUniforms)
                    extraEffectBytes += 3 + 8 * liveshell_source_shader::components(value.type);
            }
        }
    }
    const auto spriteMixBytes = 10 * std::count_if(frame.layers.begin(), frame.layers.end(),
        [](const auto& layer) { return layer.nextFrameAsset >= 0; });
    const auto spriteGainBytes = 8 * std::count_if(frame.layers.begin(), frame.layers.end(),
        [](const auto& layer) { return layer.particleOverbright != 1; });
    const auto spriteRefractionBytes = 10 * std::count_if(frame.layers.begin(), frame.layers.end(),
        [](const auto& layer) { return bool(layer.particleRefraction); });
    const auto spriteBasisBytes = 32 * std::count_if(frame.layers.begin(), frame.layers.end(),
        [](const auto& layer) { return bool(layer.particleQuadBasis); });
    const auto spriteSheetBytes = particle_sheet_bytes * std::count_if(frame.layers.begin(), frame.layers.end(),
        [](const auto& layer) { return layer.particleSheet.has_value(); });
    const auto spriteSoftnessBytes = particle_softness_bytes * std::count_if(frame.layers.begin(), frame.layers.end(),
        [](const auto& layer) { return layer.particleSoftness.has_value(); });
    std::size_t ribbonColorBytes=0;
    for(const auto& mesh:frame.geometry)ribbonColorBytes+=mesh.colors.size()*32;
    unsigned artworkSlots = 0;
    std::size_t artworkBytes = 0;
    for (std::size_t i = 0; i < frame.artwork.size(); ++i) {
        if (const auto& image = frame.artwork[i]) {
            artworkSlots |= 1u << i;
            artworkBytes += 4 + image->pixels.size();
        }
    }
    if (artworkSlots) ++artworkBytes;
    const auto runs = allowParticleRuns ? particle_runs(frame) : std::vector<ParticleRun>{};
    std::size_t savings = 0;
    for (const auto& run : runs) savings += run.savings;
    const auto encodedBytes = 80 + (frame.shaderPointer ? 17 : 0) +
        (frame.audioSpectrum ? audio_spectrum_bytes : 0) + artworkBytes +
        frame.layers.size() * 104 + effectCount * 400 + extraEffectBytes +
        spriteMixBytes + spriteGainBytes + spriteRefractionBytes + spriteBasisBytes + spriteSheetBytes + spriteSoftnessBytes +
        std::size_t(vertices) * 32 + std::size_t(indices) * 4 + ribbonColorBytes - savings;
    if (encodedBytes > max_body_bytes) return fail(error, "Prepared message byte limit");
    w.bytes.reserve(encodedBytes);
    const unsigned sceneFlags = (frame.shaderPointer ? shader_pointer_flag : 0) |
        (frame.audioSpectrum ? audio_spectrum_flag : 0) | (artworkSlots ? artwork_flag : 0) |
        (!runs.empty() ? compact_scene_flag : 0);
    w.integer(0x5350534c, 4); w.integer(1, 2); w.integer(sceneFlags, 2); // LSPS, value schema v1.
    w.integer(frame.outputWidth, 2); w.integer(frame.outputHeight, 2);
    w.integer(assetCount, 2); w.integer(frame.layers.size(), 2);
    w.number(frame.authoredWidth); w.number(frame.authoredHeight);
    for (const auto x : frame.clearcolor) w.number(x);
    w.number(frame.effectTime); w.integer(vertices, 4); w.integer(indices, 4);
    if (frame.shaderPointer) {
        for (double coordinate : frame.shaderPointer->position) w.number(coordinate);
        w.integer(frame.shaderPointer->pressed, 1);
    }
    if (frame.audioSpectrum) {
        for (const auto& sample : *frame.audioSpectrum) {
            std::uint32_t bits;
            std::memcpy(&bits, &sample, sizeof(bits));
            w.integer(bits, sizeof(bits));
        }
    }
    if (artworkSlots) {
        // A slot mask preserves current/previous identity even when one is empty.
        w.integer(artworkSlots, 1);
        for (const auto& image : frame.artwork) {
            if (!image) continue;
            w.integer(image->width, 2);
            w.integer(image->height, 2);
            w.bytes.insert(w.bytes.end(), image->pixels.begin(), image->pixels.end());
        }
    }
    auto number = [&](const double& x) { w.number(x); };
    std::size_t runIndex = 0;
    for (std::size_t i = 0; i < frame.layers.size(); ++i) {
        if (runIndex < runs.size() && runs[runIndex].start == i) {
            const auto& run = runs[runIndex++];
            write_particle_run(w, run, frame.layers);
            i += run.count - 1;
            continue;
        }
        const auto& layer = frame.layers[i]; const auto& mesh = frame.geometry[i];
        // The solid source uses a reserved layer-only asset word.
        // Bits other than the original mesh tag apply only to ordinary quads.
        const unsigned kind = unsigned(layer.puppet >= 0) | (layer.nextFrameAsset >= 0 ? 2u : 0u) |
            (layer.atlasBorder ? 4u : 0u) | (layer.particleSprite ? 8u : 0u) |
            (layer.particleOverbright != 1 ? 16u : 0u) | (layer.particleRefraction ? 32u : 0u) |
            (layer.particleCaptureStart ? 64u : 0u) | (layer.copyBackground ? 128u : 0u);
        // The high visibility-byte bit adds an optional basis to a particle quad.
        // Older consumers reject it before interpreting the optional bytes.
        const unsigned flags = unsigned(layer.visible) | (layer.planarMesh ? 2u : 0u) |
            (layer.rasterText ? raster_text_flag : 0u) | (layer.particleSheet ? particle_sheet_flag : 0u) |
            (layer.particleSoftness ? particle_softness_flag : 0u) |
            (layer.particleRibbonRepeat ? 32u : 0u) |
            (layer.particleRibbon ? 64u : 0u) | (layer.particleQuadBasis ? 128u : 0u);
        w.integer(liveshell_layers::solidLayer(layer) ? solid_source_word : texture(layer.asset), 2);
        w.integer(kind, 1); w.integer(flags, 1);
        const unsigned blend = layer_blend(layer);
        w.integer(blend, 1); w.integer(layer.effects.size(), 1);
        // Zero keeps the existing optional field byte-identical.
        w.integer((layer.shaderCapture + 1) | (layer.captureWhenHidden ? projected_capture_flag : 0u) |
            (layer.captureEffectOutput ? processed_capture_flag : 0u) |
            (layer.viewportCapture ? viewport_capture_flag : 0u), 2);
        w.integer(mesh.vertices.size(), 4); w.integer(mesh.indices.size(), 4);
        layer_values(number, layer);
        if (kind & 2) { w.integer(layer.nextFrameAsset, 2); w.number(layer.nextFrameWeight); }
        if (kind & 16) w.number(layer.particleOverbright);
        if (layer.particleRefraction) {
            w.integer(texture(layer.particleRefraction->normalAsset), 2);
            w.number(layer.particleRefraction->amount);
        }
        if (layer.particleQuadBasis) {
            for (double x : layer.particleQuadBasis->right) w.number(x);
            for (double x : layer.particleQuadBasis->up) w.number(x);
        }
        if (layer.particleSheet) {
            particle_sheet_values(number, *layer.particleSheet);
            w.integer(layer.particleSheet->repeat, 1);
        }
        if (layer.particleSoftness) w.number(*layer.particleSoftness);
        for (const auto& e : layer.effects) {
            unsigned type = e.type == "waterflow" ? waterflow_tag : unsigned(code(e.type, effects));
            if (e.type == "gradientcolor" && e.gradientColor->blendMode != 31) type = gradient_blend_tag;
            if (e.type == "waterripple") type = waterripple_tag;
            if (e.type == "tint") type = tint_tag;
            if (e.type == "textureblend") type = texture_blend_tag;
            if (e.type == "godrays") type = god_rays_tag;
            if (e.preserveBlurAlpha) type = precise_blur_preserve_alpha_tag;
            if (e.quarterBlur) type = quarter_blur_tag;
            if (e.type == "sourceshader") type = e.shaderUniforms.empty() ? source_shader_tag : live_source_shader_tag;
            if (e.type == "shadergraph") type = e.historyKey ? history_shader_graph_tag :
                e.shaderUniforms.empty() ? shader_graph_tag : live_shader_graph_tag;
            w.integer(type, 1);
            const auto flags = unsigned(e.water.dualWaves) | (unsigned(e.water.perspective) << 1) |
                (unsigned(e.shake.noise) << 2) | (unsigned(e.shake.direction) << 3) |
                (e.water.perspectiveAmount != 0 ? waterwaves_perspective_amount_flag : 0);
            w.integer(flags, 1); w.integer(texture(e.mask), 2);
            w.integer(texture(e.timeOffset), 2); w.integer(texture(e.flow), 2);
            effect_values(number, e);
            if (flags & waterwaves_perspective_amount_flag) w.number(e.water.perspectiveAmount);
            if (e.type == "blurprecise") {
                w.integer(std::uint32_t(e.blurKernel), 4);
            }
            if (e.type == "blurprecise" || e.type == "localcontrast") {
                w.number(e.blurScale[0]); w.number(e.blurScale[1]);
            }
            if (e.quarterBlur) {
                const auto& p = *e.quarterBlur;
                w.integer(p.kernels[0], 1); w.integer(p.kernels[1], 1);
                w.integer(p.composite, 1); w.integer(p.blurAlpha, 1);
                quarter_blur_values(number, p);
            }
            if (e.type == "foliagesway") {
                w.integer(texture(e.foliageNoise), 2);
                foliage_values(number, e.foliage);
            }
            if (e.shine) {
                w.integer(texture(e.shineNoise), 2); w.integer(texture(e.shineMask), 2);
                w.integer(e.shine->edges, 1); w.integer(e.shine->samples, 1);
                w.integer(e.shine->kernels[0], 1); w.integer(e.shine->kernels[1], 1);
                w.integer(e.shineCopyBackground, 1);
                shine_values(number, *e.shine);
                if (e.shine->godRays) {
                    const auto& rays = *e.shine->godRays;
                    w.number(rays.center[0]); w.number(rays.center[1]); w.number(rays.noiseSmoothness);
                    w.integer(rays.directional, 1);
                }
            }
            if (e.type == "gradientcolor") {
                w.integer(texture(e.gradientMask), 2); w.integer(e.gradientColor->axis, 1);
                gradient_color_values(number, *e.gradientColor);
                if (e.gradientColor->blendMode != 31) w.integer(e.gradientColor->blendMode, 1);
            }
            if (e.type == "waterflow") {
                waterflow_values(number, e.waterflow);
                w.integer(e.waterflow.linearBlend, 1);
            }
            if (e.type == "waterripple") {
                const auto& p = e.waterripple;
                waterripple_values(number, p);
                w.integer(unsigned(p.reverseScroll) | (unsigned(p.specular) << 1) |
                    (unsigned(p.perspective) << 2), 1);
            }
            if (e.type == "tint") {
                tint_values(number, *e.tint);
                w.integer(e.tint->blendMode, 1);
                w.integer(e.tint->opaqueNormal, 1);
            }
            if (e.type == "textureblend") {
                w.number(e.textureBlend->multiply);
                w.integer(e.textureBlend->blendMode, 1);
            }
            if (e.shaderProgram >= 0) w.integer(e.shaderProgram, shader_index_bytes);
            if (type == history_shader_graph_tag) w.integer(e.historyKey, 2);
            if (type == live_source_shader_tag || type == live_shader_graph_tag || type == history_shader_graph_tag) {
                w.integer(e.shaderUniforms.size(), 1);
                for (const auto& override : e.shaderUniforms) {
                    w.integer(override.pass, 1); w.integer(override.uniform, 1);
                    w.integer(unsigned(override.type), 1);
                    for (unsigned i = 0; i < liveshell_source_shader::components(override.type); ++i)
                        w.number(override.value[i]);
                }
            }
        }
        for (const auto& v : mesh.vertices) { w.number(v.x); w.number(v.y); w.number(v.u); w.number(v.v); }
        for (const auto index : mesh.indices) w.integer(index, 4);
        for(const auto& color:mesh.colors)for(double value:color)w.number(value);
    }
    if (!w.okay || w.bytes.size() != encodedBytes) return fail(error, "Prepared message byte limit");
    out = std::move(w.bytes); error.clear(); return true;
}

inline bool decode_scene(const std::uint8_t* data, std::size_t size, std::size_t assetCount,
                         liveshell_layers::PreparedScene& out, std::string& error) {
    using namespace scene_detail;
    if (!data || size < 80 || size > max_body_bytes || assetCount > 1024) return fail(error, "Prepared message size/asset limit");
    Reader r{data, size};
    if (r.integer(4) != 0x5350534c || r.integer(2) != 1) return fail(error, "Prepared schema version");
    const auto flags = r.integer(2);
    if (flags & ~(shader_pointer_flag | audio_spectrum_flag | artwork_flag | compact_scene_flag))
        return fail(error, "Prepared scene flags");
    liveshell_layers::PreparedScene candidate;
    candidate.outputWidth = int(r.integer(2)); candidate.outputHeight = int(r.integer(2));
    if (r.integer(2) != assetCount) return fail(error, "Prepared asset count mismatch");
    const auto layers = r.integer(2);
    if (layers > liveshell_layers::maxPreparedLayers) return fail(error, "Prepared layer count limit");
    candidate.authoredWidth = r.number(); candidate.authoredHeight = r.number();
    for (auto& x : candidate.clearcolor) x = r.number();
    candidate.effectTime = r.number();
    const auto expectedVertices = r.integer(4), expectedIndices = r.integer(4);
    if (expectedVertices > 65536 || expectedIndices > 131072u * 3) return fail(error, "Prepared geometry count limit");
    if (flags & shader_pointer_flag) {
        auto& pointer = candidate.shaderPointer.emplace();
        for (auto& coordinate : pointer.position) coordinate = r.number();
        const auto pressed = r.integer(1);
        if (!r.okay || pressed > 1 || !liveshell_layers::validShaderPointer(pointer))
            return fail(error, "Invalid prepared shader pointer");
        pointer.pressed = pressed == 1;
    }
    if (flags & audio_spectrum_flag) {
        auto& spectrum = candidate.audioSpectrum.emplace();
        for (auto& sample : spectrum) {
            const auto bits = std::uint32_t(r.integer(sizeof(std::uint32_t)));
            std::memcpy(&sample, &bits, sizeof(bits));
        }
        if (!r.okay) return fail(error, "Truncated prepared audio spectrum");
    }
    if (flags & artwork_flag) {
        const auto slots = r.integer(1);
        if (!r.okay || !slots || (slots >> candidate.artwork.size()))
            return fail(error, "Invalid prepared artwork slots");
        for (std::size_t i = 0; i < candidate.artwork.size(); ++i) {
            if (!(slots & (1u << i))) continue;
            const auto width = r.integer(2), height = r.integer(2);
            if (!r.okay || !width || !height || width > liveshell_scene_artwork::max_axis ||
                height > liveshell_scene_artwork::max_axis)
                return fail(error, "Invalid prepared artwork dimensions");
            const auto bytes = std::size_t(width * height * 4);
            if (bytes > size - r.at) return fail(error, "Truncated prepared artwork");
            auto& image = candidate.artwork[i].emplace();
            image.width = int(width);
            image.height = int(height);
            image.pixels.assign(data + r.at, data + r.at + bytes);
            r.at += bytes;
        }
    }
    candidate.layers.resize(layers); candidate.geometry.resize(layers);
    std::uint64_t totalVertices = 0, totalIndices = 0, ribbonVertices = 0;
    bool sawParticleRun = false;
    auto number = [&](double& x) { x = r.number(); };
    for (std::size_t i = 0; i < layers; ++i) {
        auto& layer = candidate.layers[i]; auto& mesh = candidate.geometry[i];
        const auto source = r.integer(2);
        if (source == particle_run_word) {
            if (!(flags & compact_scene_flag) || !read_particle_run(r, assetCount, candidate.layers, i))
                return fail(error, "Prepared particle run bounds");
            sawParticleRun = true;
            continue;
        }
        layer.asset = source == solid_source_word ? liveshell_layers::solidSourceAsset : texture(source);
        const auto kind = r.integer(1), flags = r.integer(1);
        const bool basis = (flags & 128) != 0, planarMesh = (flags & 2) != 0;
        const bool rasterText = (flags & raster_text_flag) != 0;
        const bool sheet = (flags & particle_sheet_flag) != 0;
        const bool softness = (flags & particle_softness_flag) != 0;
        const bool ribbon = (flags & 64) != 0, repeat = (flags & 32) != 0;
        const auto blend = r.integer(1), effectsCount = r.integer(1), captureCode = r.integer(2);
        const auto capture = captureCode & (viewport_capture_flag - 1);
        const bool captureWhenHidden = (captureCode & projected_capture_flag) != 0;
        const bool captureEffectOutput = (captureCode & processed_capture_flag) != 0;
        const bool viewportCapture = (captureCode & viewport_capture_flag) != 0;
        const auto vertices = r.integer(4), indices = r.integer(4);
        if (!r.okay || kind > 128 || ((kind & 1) && kind != 1) ||
            ((kind & (16 | 32)) && !(kind & 8) && !ribbon) || ((kind & 64) && !(kind & 32)) ||
            (basis && !(kind & 8)) || (repeat && !ribbon) ||
            (sheet && (!(kind & 8) || (kind & 4))) ||
            (softness && !(kind & 8)) ||
            (planarMesh && ((kind & ~128u) || basis || ribbon || effectsCount || capture || vertices != 4 || indices != 6)) ||
            (rasterText && ((kind & ~128u) || planarMesh || basis || ribbon || !effectsCount || capture)) ||
            (ribbon && (basis || (kind & ~16u) || effectsCount || capture)) ||
            blend >= layer_color_blend_tag + liveshell_color_blend::max_mode || effectsCount > liveshell_source_shader::maxLayerEffects ||
            capture > liveshell_source_shader::maxCaptures || ((captureWhenHidden || captureEffectOutput) && !capture) ||
            vertices > 16384 || indices > 32768u * 3 || indices % 3 ||
            (kind != 1 && !ribbon && !planarMesh && !rasterText && (vertices || indices)))
            return fail(error, "Prepared layer header bounds");
        if(ribbon)ribbonVertices+=vertices;
        if(ribbonVertices>2*liveshell_particle2d::max_rope_points)return fail(error,"Prepared ribbon geometry budget exceeded");
        totalVertices += vertices; totalIndices += indices;
        if (totalVertices > expectedVertices || totalIndices > expectedIndices ||
            88 + (kind & 2 ? 10 : 0) + (kind & 16 ? 8 : 0) + (kind & 32 ? 10 : 0) + (basis ? 32 : 0) +
            (sheet ? particle_sheet_bytes : 0) + (softness ? particle_softness_bytes : 0) +
            effectsCount * 400 + vertices * (ribbon ? 64 : 32) + indices * 4 > size - r.at)
            return fail(error, "Prepared layer byte/count bounds");
        layer.puppet = kind == 1 ? 0 : -1; layer.visible = (flags & 1) != 0;
        layer.planarMesh = planarMesh;
        layer.rasterText = rasterText;
        layer.atlasBorder = (kind & 4) != 0;
        layer.particleSprite = (kind & 8) != 0;
        layer.particleRibbon = ribbon; layer.particleRibbonRepeat = repeat;
        layer.copyBackground = (kind & 128) != 0;
        if (blend < layer_color_blend_tag) layer.blend = blends[blend];
        else layer.colorBlendMode = int(blend - layer_color_blend_tag + 1);
        layer.shaderCapture = int(capture) - 1;
        layer.captureWhenHidden = captureWhenHidden;
        layer.captureEffectOutput = captureEffectOutput;
        layer.viewportCapture = viewportCapture;
        layer_values(number, layer);
        if (kind & 2) { layer.nextFrameAsset = int(r.integer(2)); layer.nextFrameWeight = r.number(); }
        if (kind & 16) {
            layer.particleOverbright = r.number();
            if (layer.particleOverbright == 1) return fail(error, "Redundant prepared particle overbright");
        }
        if (kind & 32) {
            const int normal = int(r.integer(2));
            layer.particleRefraction = liveshell_particle2d::Refraction{normal == UINT16_MAX ? -1 : normal, r.number()};
            layer.particleCaptureStart = (kind & 64) != 0;
        }
        if (basis) {
            auto& quad = layer.particleQuadBasis.emplace();
            for (auto& x : quad.right) x = r.number();
            for (auto& x : quad.up) x = r.number();
        }
        if (sheet) {
            auto& sample = layer.particleSheet.emplace();
            particle_sheet_values(number, sample);
            const auto sheetRepeat = r.integer(1);
            if (!r.okay || sheetRepeat > 1) return fail(error, "Invalid prepared particle sheet record");
            sample.repeat = sheetRepeat != 0;
        }
        if (softness) layer.particleSoftness = r.number();
        layer.effects.resize(effectsCount);
        for (auto& e : layer.effects) {
            const auto type = r.integer(1), flags = r.integer(1);
            e.mask = texture(r.integer(2)); e.timeOffset = texture(r.integer(2)); e.flow = texture(r.integer(2));
            if (!r.okay || type > precise_blur_preserve_alpha_tag ||
                (flags & ~(31u | waterwaves_perspective_amount_flag)) || ((flags >> 3) & 3) > 2)
                return fail(error, "Prepared effect flags");
            if (type == gradient_blend_tag) e.type = "gradientcolor";
            else if (type == waterflow_tag) e.type = "waterflow";
            else if (type == waterripple_tag) e.type = "waterripple";
            else if (type == tint_tag) e.type = "tint";
            else if (type == texture_blend_tag) e.type = "textureblend";
            else if (type == god_rays_tag) e.type = "godrays";
            else if (type == quarter_blur_tag) e.type = "blur";
            else if (type == precise_blur_preserve_alpha_tag) { e.type = "blurprecise"; e.preserveBlurAlpha = true; }
            else if (type == source_shader_tag || type == live_source_shader_tag) e.type = "sourceshader";
            else if (type == shader_graph_tag || type == live_shader_graph_tag || type == history_shader_graph_tag) e.type = "shadergraph";
            else e.type = effects[type];
            e.water.dualWaves = flags & 1; e.water.perspective = flags & 2;
            e.shake.noise = flags & 4; e.shake.direction = int((flags >> 3) & 3);
            effect_values(number, e);
            if (flags & waterwaves_perspective_amount_flag) {
                if (e.type != "waterwaves") return fail(error, "Unexpected prepared Waterwaves perspective amount");
                e.water.perspectiveAmount = r.number();
                if (!r.okay || e.water.perspectiveAmount == 0)
                    return fail(error, "Invalid prepared Waterwaves perspective amount");
            }
            if (e.type == "blurprecise") {
                const auto kernel = r.integer(4);
                if (!r.okay || kernel > std::uint64_t(std::numeric_limits<int>::max()))
                    return fail(error, "Prepared blur kernel bounds");
                e.blurKernel = int(kernel);
            }
            if (e.type == "blurprecise" || e.type == "localcontrast") {
                e.blurScale[0] = r.number(); e.blurScale[1] = r.number();
            }
            if (type == quarter_blur_tag) {
                auto& p = e.quarterBlur.emplace();
                p.kernels[0] = int(r.integer(1)); p.kernels[1] = int(r.integer(1));
                p.composite = int(r.integer(1));
                const auto blurAlpha = r.integer(1);
                if (blurAlpha > 1) return fail(error, "Prepared Blur alpha flag bounds");
                p.blurAlpha = blurAlpha != 0;
                quarter_blur_values(number, p);
                if (!r.okay || !valid_filter_options(e)) return fail(error, "Prepared Blur parameter bounds");
            }
            if (e.type == "foliagesway") {
                e.foliageNoise = texture(r.integer(2));
                foliage_values(number, e.foliage);
            }
            if (e.type == "shine" || type == god_rays_tag) {
                e.shineNoise = texture(r.integer(2)); e.shineMask = texture(r.integer(2));
                liveshell_shine::Params p;
                p.edges = int(r.integer(1)); p.samples = int(r.integer(1));
                p.kernels[0] = int(r.integer(1)); p.kernels[1] = int(r.integer(1));
                const auto copyBackground = r.integer(1);
                if (!r.okay || copyBackground > 1)
                    return fail(error, "Prepared Shine or God Rays combo or copy background bounds");
                e.shineCopyBackground = copyBackground != 0;
                shine_values(number, p);
                if (type == god_rays_tag) {
                    auto& rays = p.godRays.emplace();
                    rays.center[0] = r.number(); rays.center[1] = r.number(); rays.noiseSmoothness = r.number();
                    const auto directional = r.integer(1);
                    if (directional > 1) return fail(error, "Prepared God Rays caster bounds");
                    rays.directional = directional != 0;
                }
                if (!r.okay || !liveshell_shine::valid(p))
                    return fail(error, "Prepared Shine or God Rays parameter bounds");
                e.shine = p;
            }
            if (e.type == "gradientcolor") {
                e.gradientMask = texture(r.integer(2));
                liveshell_gradient_color::Params p;
                p.axis = int(r.integer(1));
                gradient_color_values(number, p);
                if (type == gradient_blend_tag) {
                    p.blendMode = int(r.integer(1));
                    if (!r.okay || (p.blendMode != 0 && p.blendMode != 28))
                        return fail(error, "Prepared Gradient Color blend mode bounds");
                }
                if (!r.okay || p.axis > 1)
                    return fail(error, "Prepared Gradient Color parameter bounds");
                e.gradientColor = p;
            }
            if (type == waterflow_tag) {
                waterflow_values(number, e.waterflow);
                const auto linearBlend = r.integer(1);
                if (!r.okay || linearBlend > 1)
                    return fail(error, "Prepared Water Flow parameter bounds");
                e.waterflow.linearBlend = linearBlend != 0;
            }
            if (type == waterripple_tag) {
                auto& p = e.waterripple;
                waterripple_values(number, p);
                const auto mode = r.integer(1);
                if (!r.okay || (mode & ~7u))
                    return fail(error, "Prepared Water Ripple parameter bounds");
                p.reverseScroll = (mode & 1) != 0;
                p.specular = (mode & 2) != 0;
                p.perspective = (mode & 4) != 0;
            }
            if (type == tint_tag) {
                auto& parameters = e.tint.emplace();
                tint_values(number, parameters);
                parameters.blendMode = int(r.integer(1));
                const auto opaque = r.integer(1);
                if (!r.okay || opaque > 1) return fail(error, "Prepared Tint alpha mode");
                parameters.opaqueNormal = opaque != 0;
            }
            if (type == texture_blend_tag) {
                auto& parameters = e.textureBlend.emplace();
                parameters.multiply = r.number();
                parameters.blendMode = int(r.integer(1));
                if (!r.okay || !liveshell_texture_blend::valid(parameters))
                    return fail(error, "Prepared Blend parameter bounds");
            }
            if (e.type == "sourceshader" || e.type == "shadergraph") e.shaderProgram = int(r.integer(shader_index_bytes));
            if (type == history_shader_graph_tag) {
                const auto key = r.integer(2);
                if (!r.okay || !key || key > liveshell_layers::maxShaderHistoryKey)
                    return fail(error, "Prepared shader history key bounds");
                e.historyKey = std::uint16_t(key);
            }
            if (type == live_source_shader_tag || type == live_shader_graph_tag || type == history_shader_graph_tag) {
                const auto count = r.integer(1);
                if (!r.okay || (!count && type != history_shader_graph_tag) || count > liveshell_source_shader::maxOverrides)
                    return fail(error, "Prepared shader uniform count");
                for (std::uint64_t i = 0; i < count; ++i) {
                    auto& override = e.shaderUniforms.emplace_back();
                    override.pass = int(r.integer(1)); override.uniform = int(r.integer(1));
                    const auto kind = r.integer(1);
                    if (!r.okay || kind > unsigned(liveshell_source_shader::Type::Vec4))
                        return fail(error, "Prepared shader uniform type");
                    override.type = static_cast<liveshell_source_shader::Type>(kind);
                    for (unsigned j = 0; j < liveshell_source_shader::components(override.type); ++j)
                        override.value[j] = r.number();
                }
            }
            if (!r.okay || !liveshell_waterwaves::prepare(e.water)) return fail(error, "Prepared effect values");
        }
        if (vertices * (ribbon ? 64 : 32) + indices * 4 > size - r.at)
            return fail(error, "Prepared mesh byte bounds");
        mesh.vertices.resize(vertices); mesh.indices.resize(indices);
        for (auto& v : mesh.vertices) { v.x = r.number(); v.y = r.number(); v.u = r.number(); v.v = r.number(); }
        for (auto& index : mesh.indices) index = std::uint32_t(r.integer(4));
        if(ribbon){
            mesh.colors.resize(vertices);
            for(auto& color:mesh.colors)for(auto& value:color)value=r.number();
        }
        if (!r.okay) return fail(error, "Invalid/truncated prepared values");
    }
    if (!r.okay || r.at != size || totalVertices != expectedVertices || totalIndices != expectedIndices ||
        sawParticleRun != bool(flags & compact_scene_flag))
        return fail(error, "Prepared byte/count mismatch");
    std::uint32_t vertices = 0, indices = 0;
    if (!validate(candidate, assetCount, vertices, indices, error)) return false;
    out = std::move(candidate); error.clear(); return true;
}
} // namespace liveshell_prepared
