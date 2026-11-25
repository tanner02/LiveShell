// Ordered source-sized RGBA8 effects in a borrowed GL context. GPL-3.0.
#pragma once
#include "scene_extent_textures.hpp"
#include "scene_opacity_pass.hpp"
#include "scene_waterwaves_pass.hpp"
#include "scene_waterflow_pass.hpp"
#include "scene_waterripple_pass.hpp"
#include "scene_tint_pass.hpp"
#include "scene_pulse_pass.hpp"
#include "scene_spin_pass.hpp"
#include "scene_shake_pass.hpp"
#include "scene_shake_field.hpp"
#include "scene_blur3_pass.hpp"
#include "scene_precise_blur_pass.hpp"
#include "scene_local_contrast_pass.hpp"
#include "scene_foliagesway_pass.hpp"
#include "scene_shine_pass.hpp"
#include "scene_gradient_color_pass.hpp"
#include "scene_source_shader_graph.hpp"
#include "../../src/liveshell_layers.hpp"
#include <functional>
#include <limits>
#include <memory>

namespace liveshell_gpu_scene {
// Two transient GPU textures use <=32 MiB, separately from retained assets.
// Exact CPU fallback uses <=32 MiB of source-sized scratch for the whole chain
// and preserves per-pass RGBA8 quantization. A composition-backed fallback reads
// the required GPU inputs into bounded buffers. Ordinary texture-backed fallback
// reuses immutable host pixels. COPYBG may also read the prior composition.
// Assets must remain immutable and alive until renderer cleanup.
// Explicit cleanup/abandon only; destructor never calls GL.
class EffectChain {
public:
    struct TextureView {
        GLuint texture = 0;
        int width = 0, height = 0;
        const uint8_t* hostPixels = nullptr;
        bool valid() const {
            return texture && width >= 1 && width <= 2048 && height >= 1 && height <= 2048;
        }
    };
    struct Backdrop {
        TextureView image;
        liveshell_shine::BackdropTransform transform;
    };
    using ExternalTextures = SourceShaderGraph::ExternalTextures;

    static bool supported(const liveshell_layers::Effect& e, std::size_t assetCount, std::string& error) {
        namespace cpu = liveshell_layers::detail;
        auto fail = [&](const char* text) { error = text; return false; };
        if (e.type != "opacity" && e.type != "waterwaves" && e.type != "waterflow" && e.type != "waterripple" && e.type != "pulse" && e.type != "spin" && e.type != "shake" && e.type != "blurprecise3" && e.type != "blurprecise" && e.type != "blur" && e.type != "localcontrast" && e.type != "foliagesway" && e.type != "shine" && e.type != "godrays" && e.type != "gradientcolor" && e.type != "tint" && e.type != "textureblend" && e.type != "sourceshader" && e.type != "shadergraph")
            return fail("GPU named effect is not implemented");
        if (!liveshell_layers::valid_filter_options(e))
            return fail("Unsupported GPU filter parameters");
        if (!cpu::finite(e.speed) || !cpu::finite(e.phase) || !cpu::finite(e.amount) || !cpu::finite(e.power) ||
            !cpu::finite(e.center) || !cpu::finite(e.ratio) || !cpu::finite(e.masksize) || !cpu::finite(e.feather) ||
            !cpu::finite(e.axis) || !cpu::finite(e.bounds) || !cpu::finite(e.tintlow) || !cpu::finite(e.tinthigh) ||
            !cpu::finite(e.alpha) || e.ratio <= 1e-9 || e.feather < 0 || e.masksize < 0 ||
            e.bounds[1] <= e.bounds[0] || e.amount < 0 || e.power < 0 || e.power > 16)
            return fail("Invalid prepared GPU effect parameters");
        for (int index : {e.mask, e.timeOffset, e.flow, e.shineNoise, e.shineMask, e.gradientMask})
            if (index < -1 || (index >= 0 && std::size_t(index) >= assetCount)) return fail("Invalid prepared GPU effect map");
        if (e.type == "waterflow" || e.type == "waterripple" || e.type == "tint" || e.type == "textureblend" ||
            e.quarterBlur || e.shaderProgram >= 0) return true;
        if (e.type == "foliagesway") {
            if (!liveshell_foliagesway::valid(e.foliage) || e.foliageNoise < 0 ||
                std::size_t(e.foliageNoise) >= assetCount)
                return fail("Invalid prepared GPU foliage sway parameters or noise asset");
        } else if (e.foliageNoise != -1) {
            return fail("GPU foliage sway noise is unsupported for this effect");
        }
        for (double rate : {e.maskAnimationRate, e.timeOffsetAnimationRate, e.flowAnimationRate})
            if (!std::isfinite(rate) || rate < 0) return fail("Invalid prepared GPU map animation rate");
        for (const auto& scale : {e.timeOffsetUvScale, e.flowUvScale, e.maskUvScale})
            if (!cpu::finite(scale) || scale[0] <= 0 || scale[1] <= 0) return fail("Invalid prepared GPU effect coordinates");
        if (e.type != "opacity" && e.type != "waterwaves" && e.type != "shake" && e.type != "foliagesway" &&
            (e.mask != -1 || !e.maskFrames.empty() || e.maskAnimationRate != 1)) return fail("GPU effect mask is unsupported");
        if (e.type != "waterwaves" && e.type != "shake" &&
            (e.timeOffset != -1 || !e.timeOffsetFrames.empty() || e.timeOffsetAnimationRate != 1)) return fail("GPU effect phase map is unsupported");
        if (e.type != "waterwaves" && e.timeOffsetUvScale != std::array<double,2>{1,1}) return fail("GPU separate phase coordinates are unsupported");
        if (e.type != "shake" && (e.flow != -1 || !e.flowFrames.empty() || e.flowAnimationRate != 1 ||
            e.flowUvScale != std::array<double,2>{1,1} ||
            (e.type != "foliagesway" && e.maskUvScale != std::array<double,2>{1,1})))
            return fail("GPU effect flow coordinates are unsupported");
        if (e.type == "waterwaves") {
            auto p = e.water; if (!liveshell_waterwaves::prepare(p)) return fail("Invalid prepared GPU waterwaves parameters");
        }
        if (e.type == "shake" && !liveshell_shake::prepare(e.shake)) return fail("Invalid prepared GPU shake parameters");
        return true;
    }
    void initialize_assets(const std::vector<const liveshell_canvas::Canvas*>& assets) {
        update_assets(assets, 0);
    }
    void update_assets(const std::vector<const liveshell_canvas::Canvas*>& assets, std::size_t first) {
        redRanges_.resize(assets.size());
        for (std::size_t index = first; index < assets.size(); ++index)
            update_asset_range(index, *assets[index]);
    }
    void update_asset_range(std::size_t index, const liveshell_canvas::Canvas& image) {
        uint8_t low = 255, high = 0;
        for (std::size_t i = 0; i < image.pixels.size(); i += 4) {
            low = std::min(low, image.pixels[i]); high = std::max(high, image.pixels[i]);
        }
        redRanges_[index] = {low / 255., high / 255.};
    }
    bool initialize_shaders(const std::vector<liveshell_source_shader::Program>& programs,
                            const std::vector<liveshell_source_shader::Graph>& graphs,
                            std::size_t assetCount, std::string& error) {
        if (graphs.size() > liveshell_source_shader::maxGraphs ||
            std::any_of(graphs.begin(),graphs.end(),[&](const auto& g){return !liveshell_source_shader::valid(g,programs);})){
            error="Invalid source shader graph table";return false;
        }
        if (!sourceShaders_.initialize(programs,assetCount,error)) return false;
        for (const auto& graph : graphs) for (const auto& pass : graph.passes) {
            if (sourceShaders_.valid_projection_inputs(pass)) continue;
            std::string ignored;
            sourceShaders_.cleanup(ignored);
            error = "Source shader effect projection requires an active scene sampler";
            return false;
        }
        shaderGraphs_ = graphs;
        directShaders_ = {};
        layerInputAShaders_ = {};
        puppetLocalShaders_ = {};
        for (std::size_t i=0;i<programs.size();++i) {
            directShaders_[i] = !programs[i].inputs;
            layerInputAShaders_[i] = programs[i].layerInputA;
            puppetLocalShaders_[i] = programs[i].puppetLocal;
        }
        return true;
    }
    void begin_frame() noexcept { gpuPasses_ = cpuLayers_ = 0; }
    void begin_frame(double time, int width, int height,
                     const std::optional<liveshell_layers::ShaderPointer>& pointer = {},
                     const std::optional<liveshell_web_audio::Spectrum>& audioSpectrum = {},
                     const liveshell_scene_artwork::Indices& artworkIndices = liveshell_scene_artwork::no_indices) {
        begin_frame();
        graphScratch_.begin_frame(time, width, height);
        const bool continuous = shaderTime_ && time >= *shaderTime_ && width == shaderWidth_ && height == shaderHeight_;
        if (continuous && time == *shaderTime_) {
            shaderFrame_.audioSpectrum = audioSpectrum;
            shaderFrame_.artworkIndices = artworkIndices;
            return;
        }
        const auto sample = pointer.value_or(liveshell_layers::ShaderPointer{});
        const std::array<float, 2> position{float(sample.position[0]), float(sample.position[1])};
        shaderFrame_ = {continuous ? float(time - *shaderTime_) : 0.f,
                        position, continuous ? shaderFrame_.pointer : position, sample.pressed, audioSpectrum,
                        artworkIndices};
        shaderTime_ = time;
        shaderWidth_ = width;
        shaderHeight_ = height;
    }
    void reset_shader_history() {
        graphScratch_.reset_history();
        shaderTime_.reset();
        shaderFrame_ = {};
    }
    unsigned gpu_passes() const noexcept { return gpuPasses_; }
    unsigned cpu_layers() const noexcept { return cpuLayers_; }
    const auto& shader_graphs() const noexcept { return shaderGraphs_; }
    bool needs_shader_scene(const liveshell_layers::Layer& layer) const {
        for (const auto& effect : layer.effects) {
            if (effect.type != "shadergraph" || effect.shaderProgram < 0 ||
                std::size_t(effect.shaderProgram) >= shaderGraphs_.size()) continue;
            for (const auto& pass : shaderGraphs_[effect.shaderProgram].passes)
                if (std::find(pass.inputs.begin(),pass.inputs.end(),liveshell_source_shader::sceneInput) != pass.inputs.end())
                    return true;
        }
        return false;
    }

    // Conservative float-path selection, not a universal numerical proof.
    // Discontinuous exponents, large clocks/scales, cancellation and horizons
    // use the canonical CPU operation, without reducing the accepted domain.
    // Pixel oracles establish measured tolerances for the ordinary shader path.
    static bool float_candidate(const liveshell_layers::Effect& e, double time,
                                int width, int height,
                                const std::vector<const liveshell_canvas::Canvas*>& assets) {
        const auto& p = e.water;
        if (p.exponent < 1 || (p.dualWaves && p.exponent2 < 1)) return false;
        const auto clock = liveshell_waterwaves::frame(p, time);
        if (std::abs(clock.clock) > 1e6L || (p.dualWaves && std::abs(clock.clock2) > 1e6L)) return false;
        double projection = 1, motionBound = 1, centeredMotionBound = .5;
        if (p.perspective) {
            for (double v : p.inverse.values) if (std::abs(v) > 16) return false;
            double minDepth = std::numeric_limits<double>::max(), maxDepth = -minDepth;
            double numerator = 1, centeredNumerator = 0;
            for (double u : {0., 1.}) for (double v : {0., 1.}) {
                const auto q = liveshell_homography2d::transform(p.inverse, u, v);
                minDepth = std::min(minDepth, q[2]); maxDepth = std::max(maxDepth, q[2]);
                numerator = std::max({numerator, std::abs(q[0]), std::abs(q[1])});
                centeredNumerator = std::max({centeredNumerator, std::abs(q[0] - .5 * q[2]),
                                              std::abs(q[1] - .5 * q[2])});
            }
            if (minDepth >= .25 || (maxDepth <= -.25 && p.perspectiveAmount != 0)) {
                const double depth = minDepth >= .25 ? minDepth : -maxDepth;
                motionBound = numerator / depth;
                centeredMotionBound = centeredNumerator / depth;
                projection = motionBound * (1 + 1 / depth);
            }
            else if (maxDepth <= -.25) projection = 0;
            else return false;
        }
        // At output texel centers the map shader computes the integer tap and
        // its fractional residual separately. Mask and phase error comes
        // from residual interpolation and normalization, independent of map
        // dimensions. Native-size unit maps fetch their red channel directly.
        const double epsilon = std::numeric_limits<float>::epsilon();
        double coverageError = 0, phaseRedError = 0;
        if (e.mask >= 0) {
            const auto& mask = *assets[std::size_t(e.mask)];
            coverageError = (mask.width == width && mask.height == height ? 1 : 16) * epsilon;
        }
        if (e.timeOffset >= 0) {
            if (e.timeOffsetUvScale[0] > 16 || e.timeOffsetUvScale[1] > 16) return false;
            const auto& phase = *assets[std::size_t(e.timeOffset)];
            const bool direct = phase.width == width && phase.height == height &&
                e.timeOffsetUvScale == std::array<double,2>{1,1};
            phaseRedError = (direct ? 1 : 16) * epsilon;
        }
        double spatial = projection * std::max(std::abs(p.scale), p.dualWaves ? std::abs(p.scale2) : 0.);
        double strengthBound = p.strength * p.strength, strengthError = 0;
        if (p.perspectiveAmount != 0) {
            // An absolute bound also covers negative amounts and cancellation.
            // Fully negative depth retains projected strength modulation.
            const double amount = std::abs(p.perspectiveAmount);
            const double centeredBound = 2 * centeredMotionBound;
            spatial += amount * projection * (2 * motionBound + centeredBound);
            strengthBound += amount * centeredBound;
            strengthError = 16 * epsilon * amount * (centeredBound + projection);
        }
        const double turn = static_cast<double>(liveshell_waterwaves::turn);
        double basePhaseError = 32 * epsilon * (1 + spatial);
        if (!p.perspective) {
            // The planar shader adds integer phase steps modulo a full turn.
            // Origin and per-pixel steps each round by at most half a unit.
            const double fixedPointError = (width + height - 1) * turn * 0x1p-33;
            const double clockBound = static_cast<double>(std::max(std::abs(clock.clock),
                p.dualWaves ? std::abs(clock.clock2) : 0.L));
            const double canonicalPhaseError = 8 * std::numeric_limits<double>::epsilon() *
                (1 + clockBound + 2 * spatial);
            // Only the reduced base phase, phase map and modulation are added in float.
            const double phaseMapBound = e.timeOffset >= 0 ? turn : 0.;
            basePhaseError = fixedPointError + canonicalPhaseError +
                32 * epsilon * (1 + turn + phaseMapBound + 2 * std::abs(p.perspectiveAmount));
        }
        const double phaseError = basePhaseError + turn * phaseRedError;
        // For p >= 1, the slope of the signed power of sine is bounded by sqrt(p).
        // Its maximum occurs at sin^2(phase) = (p-1)/p. Each factor is bounded
        // by 1, so a dual wave can add its two phase-to-amplitude error bounds.
        const double slopeBound = std::sqrt(p.exponent) + (p.dualWaves ? std::sqrt(p.exponent2) : 0.);
        const double waveError = phaseError * slopeBound;
        // The displaced sample is evaluated in source texels, using the
        // integer fragment index as the exact center. Relative rounding of
        // strength, direction and displacement scales with amplitude.
        const double texelError = std::max(width, height) *
            ((waveError + coverageError + 8 * epsilon) * strengthBound + strengthError + 4 * epsilon);
        return std::isfinite(texelError) && texelError <= 1. / 512;
    }

    using CaptureStage = std::function<bool(TextureView)>;

    bool render(const liveshell_layers::Layer& layer, double time,
                const std::vector<GLuint>& textures,
                const std::vector<const liveshell_canvas::Canvas*>& assets,
                GLuint& result, std::string& error, const Backdrop* backdrop = nullptr,
                const TextureView* capture = nullptr, const ExternalTextures* external = nullptr,
                const CaptureStage& captureStage = {}, bool captureOnly = false) {
        if (render_layer(layer, time, textures, assets, result, error, backdrop, capture, external, captureStage, captureOnly))
            return true;
        reset_shader_history();
        return false;
    }

private:
    bool render_layer(const liveshell_layers::Layer& layer, double time,
                      const std::vector<GLuint>& textures,
                      const std::vector<const liveshell_canvas::Canvas*>& assets,
                      GLuint& result, std::string& error, const Backdrop* backdrop,
                      const TextureView* capture, const ExternalTextures* external, const CaptureStage& captureStage,
                      bool captureOnly) {
        result=0;
        const bool composition = liveshell_layers::compositionLayer(layer);
        const bool solid = liveshell_layers::solidLayer(layer);
        const bool copyForDraw = liveshell_layers::drawsCopyBackground(layer);
        const bool validSource = solid ? liveshell_layers::validSolidLayer(layer) :
            composition ? liveshell_layers::validCompositionLayer(layer) :
            layer.asset >= 0 && std::size_t(layer.asset) < assets.size();
        if ((layer.copyBackground && !liveshell_layers::validCopyBackgroundLayer(layer)) ||
            ((solid || composition || copyForDraw || layer.rasterText) ?
                !capture || !capture->valid() : capture != nullptr) || !validSource ||
            textures.size()!=assets.size()||layer.effects.size()>liveshell_source_shader::maxLayerEffects) {
            error="Invalid GPU effect-chain layout";return false;
        }
        const auto captureAfter = liveshell_layers::layerCaptureEffectCount(layer,captureOnly);
        const auto count = captureOnly ? captureAfter : layer.effects.size();
        bool copiesBackdrop = false, usesHistory = false, validLayerInputAPrefix = true;
        std::optional<std::size_t> layerInputA;
        for (std::size_t i = 0; i < count; ++i) {
            const auto& e = layer.effects[i];
            if(!supported(e,assets.size(),error))return false;
            if(e.shaderProgram>=0){
                const auto index = std::size_t(e.shaderProgram);
                const bool exists = e.type == "shadergraph" ? index < shaderGraphs_.size() :
                    index < directShaders_.size() && directShaders_[index];
                if (!exists || (layer.puppet>=0 && (e.type=="shadergraph"||!puppetLocalShaders_[index]))) {
                    error="Invalid GPU shader reference or layer geometry";return false;
                }
                if (e.type == "shadergraph") {
                    const bool history = liveshell_source_shader::has_history(shaderGraphs_[index]);
                    if (history != bool(e.historyKey)) {
                        error = "Invalid GPU shader graph history binding";
                        return false;
                    }
                    usesHistory = usesHistory || history;
                } else if (layerInputAShaders_[index]) {
                    if (e.type != "sourceshader" || !composition || !validLayerInputAPrefix) {
                        error = "Layer input A requires a standalone composition shader preceded only by Local Contrast and Water Waves";
                        return false;
                    }
                    layerInputA = i;
                }
            }
            validLayerInputAPrefix = validLayerInputAPrefix && e.shaderProgram < 0 &&
                (e.type == "localcontrast" || e.type == "waterwaves");
            if(e.shine&&layer.puppet!=-1){error="Shine and God Rays require planar image layers";return false;}
            if(e.quarterBlur&&layer.puppet!=-1){error="Blur requires a planar image layer";return false;}
            if (e.type == "waterflow" && layer.puppet != -1) {
                error = "Water Flow requires a planar layer"; return false;
            }
            copiesBackdrop = copiesBackdrop || e.shineCopyBackground;
        }
        if(copiesBackdrop&&(!backdrop||!backdrop->image.valid()||!liveshell_shine::valid(backdrop->transform))){
            error="Missing valid earlier composition for Shine or God Rays";return false;
        }
        if(redRanges_.size()!=assets.size())initialize_assets(assets);
        liveshell_shine::ImageView image;
        if (capture) {
            if (solid && liveshell_layers::solidExtent(layer) != std::array<int,2>{capture->width,capture->height}) {
                error="GPU solid source does not match its layer extent";return false;
            }
            // Raster text captures use the layer raster extent rather than the glyph atlas extent.
            if (copyForDraw && !layer.rasterText &&
                (capture->width != assets[layer.asset]->width || capture->height != assets[layer.asset]->height)) {
                error="GPU Copy Background source does not match its asset extent";return false;
            }
            result = capture->texture;
            image = {capture->hostPixels,capture->width,capture->height};
        } else {
            const auto index = std::size_t(layer.asset);
            result = textures[index];
            image = liveshell_shine::view(*assets[index]);
        }
        if (count==0) return !captureStage||captureStage({result,image.width,image.height});
        const auto imageBytes = std::size_t(image.width) * image.height * 4;
        // Selection already happened in prepare; omit retained frame lists.
        std::array<liveshell_layers::Effect,liveshell_source_shader::maxLayerEffects> effects;
        std::array<CachedShake,16> cachedShakes{};
        std::array<bool,liveshell_source_shader::maxLayerEffects> prepareSpinMasks{};
        std::array<GLuint,liveshell_source_shader::maxLayerEffects> spinMasks{};
        const double aspect=layer.width/layer.height;
        for(std::size_t i=0;i<count;++i)effects[i]=resolved(layer.effects[i]);
        bool fallback = false;
        for(std::size_t i=0;i<count;++i){auto& e=effects[i];
            if(e.type=="waterwaves"){
                if(!liveshell_waterwaves::prepare(e.water)){error="Invalid GPU waterwaves parameters";return false;}
                if(!float_candidate(e,time,image.width,image.height,assets))fallback=true;
            }else if(e.type=="waterripple"&&e.waterripple.perspective){
                liveshell_homography2d::Matrix inverse;
                if(!liveshell_waterripple::prepare(e.waterripple,inverse)){
                    error="Invalid GPU Water Ripple projection";return false;
                }
                // Depth is affine in UV. A corner range near or across zero
                // can turn a finite repeating coordinate into a float horizon.
                double minimum=std::numeric_limits<double>::infinity(),maximum=-minimum;
                for(double u:{0.,1.})for(double v:{0.,1.}){
                    const double depth=liveshell_homography2d::transform(inverse,u,v)[2];
                    minimum=std::min(minimum,depth);maximum=std::max(maximum,depth);
                }
                if(minimum<=.05&&maximum>=-.05)fallback=true;
            }else if(e.type=="pulse"){
                if(!PulsePass::float_candidate(e,time,image.width,image.height))fallback=true;
            }else if(e.type=="spin"){
                const auto route=spin_route(e,aspect,image.width,image.height);
                prepareSpinMasks[i]=route==SpinRoute::CachedMask;
                if (route==SpinRoute::Cpu) fallback=true;
            }else if(e.type=="shake"){
                if (!shake_candidate(e,time,image.width,image.height,assets) &&
                    !cached_shake(e,time,image.width,image.height,assets,cachedShakes[i]))
                    fallback = true;
            }
        }
        const auto* targets = targetTextures_.acquire(image.width, image.height, error);
        if (!targets) return false;
        const auto& target = *targets;
        if (!fallback && std::any_of(prepareSpinMasks.begin(),prepareSpinMasks.begin()+count,
                                     [](bool prepare) { return prepare; })) {
            spin_.begin_layer();
            for (std::size_t i=0; i<count; ++i) {
                if (!prepareSpinMasks[i]) continue;
                spinMasks[i]=spin_.prepare_mask(image.width,image.height,effects[i],aspect);
                if (!spinMasks[i]) {
                    fallback=true;
                    break;
                }
            }
        }
        if (!fallback) {
            std::size_t tableEntries = 0, phaseWork = 0;
            constexpr std::size_t phaseWorkLimit = 16384;
            for (auto& shake : cachedShakes) {
                if (!shake.key.flow) continue;
                shake.field = shake_texture(shake.key);
                if (!shake.field || !shake.field->texture) {
                    fallback = true;
                    break;
                }
                const auto count = shake.field->phases.size();
                const auto work = count * (shake.noisy ? 4 : 1);
                if (work > phaseWorkLimit - phaseWork) {
                    fallback = true;
                    break;
                }
                phaseWork += work;
                tableEntries = std::max(tableEntries, count);
            }
            if (!fallback && tableEntries && !reserve_shake_table(tableEntries)) fallback = true;
        }
        if (fallback) {
            if (captureStage) {
                error = "Processed raster capture requires a GPU effect chain";
                return false;
            }
            if (usesHistory) {
                error = "Source shader graph history requires a GPU effect chain";
                return false;
            }
            // These copies are only needed for exceptional whole-chain CPU
            // evaluation. A GPU chain always keeps composition pixels on GPU.
            liveshell_shine::ImageView cpuBackdrop;
            if (capture && !image.pixels) {
                if (!readTexture(*capture,readback_[0],error)) return false;
                image.pixels = readback_[0].data();
            }
            if (copiesBackdrop) {
                const auto& prior = backdrop->image;
                const bool same = capture && capture->texture == prior.texture &&
                    image.width == prior.width && image.height == prior.height;
                if (!same && !readTexture(prior,readback_[1],error)) return false;
                cpuBackdrop = {same ? image.pixels : readback_[1].data(),prior.width,prior.height};
            }
            scratch(0,imageBytes);
            if (count > 1 || effects[0].type == "blurprecise3" || effects[0].type == "blurprecise") scratch(1,imageBytes);
            const uint8_t* source = image.pixels;
            GLuint gpuSource = layer.puppet >= 0 && effects[0].shaderProgram >= 0 ? result : 0;
            const auto upload = [&](GLuint texture) {
                unpack(); glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, texture);
                glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, image.width, image.height, GL_RGBA, GL_UNSIGNED_BYTE, source);
                return okay(error);
            };
            for (std::size_t i = 0; i < count; ++i) {
                const auto& e = effects[i];
                if (e.shaderProgram >= 0) {
                    if (layer.puppet < 0) continue;
                    if (!gpuSource) {
                        if (!upload(target[0])) return false;
                        gpuSource = target[0];
                    }
                    const auto destination = gpuSource == target[0] ? target[1] : target[0];
                    if (!sourceShaders_.render(gpuSource, destination, image.width, image.height, e.shaderProgram,
                            textures, assets, time, error, e.shaderUniforms, nullptr, shaderFrame_)) return false;
                    gpuSource = destination;
                    ++gpuPasses_;
                    continue;
                }
                if (gpuSource) {
                    if (!readTexture({gpuSource,image.width,image.height},readback_[0],error)) return false;
                    source = readback_[0].data();
                    gpuSource = 0;
                }
                auto* destination = source == scratch_[0].get() ? scratch_[1].get() : scratch_[0].get();
                if (e.shine) {
                    const int hw = liveshell_shine::half(image.width), hh = liveshell_shine::half(image.height);
                    const size_t bytes = 4 * size_t(hw) * hh;
                    for (auto& buffer : reducedScratch_) if (buffer.size() < bytes) buffer.resize(bytes);
                    const auto map = [&](int index) {
                        return index < 0 ? liveshell_shine::ImageView{} : liveshell_shine::view(*assets[std::size_t(index)]);
                    };
                    const char* reason = nullptr;
                    const auto prior = e.shineCopyBackground ? cpuBackdrop : liveshell_shine::ImageView{};
                    const auto mapping = e.shineCopyBackground ? backdrop->transform : liveshell_shine::BackdropTransform{};
                    if (!liveshell_shine::apply({source,image.width,image.height},destination,
                            reducedScratch_[0].data(),reducedScratch_[1].data(),hw,hh,*e.shine,time,
                            map(e.shineNoise),map(e.shineMask),prior,mapping,reason)) {
                        error = reason; return false;
                    }
                    source = destination;
                } else if (e.type == "localcontrast" || e.quarterBlur) {
                    const auto bytes = imageBytes;
                    const auto quarterBytes = 4 * std::size_t(liveshell_quarter_blur::quarter(image.width)) *
                        liveshell_quarter_blur::quarter(image.height);
                    for (auto& buffer : reducedScratch_)
                        if (buffer.size() < quarterBytes) buffer.resize(quarterBytes);
                    const char* reason = nullptr;
                    const bool applied = e.quarterBlur ?
                        liveshell_quarter_blur::apply(source,bytes,destination,reducedScratch_[0].data(),
                            reducedScratch_[1].data(),quarterBytes,image.width,image.height,*e.quarterBlur,
                            e.mask < 0 ? nullptr : assets[std::size_t(e.mask)],e.maskUvScale,reason) :
                        liveshell_local_contrast::apply(source,bytes,destination,bytes,reducedScratch_[0].data(),
                            reducedScratch_[1].data(),quarterBytes,image.width,image.height,{e.amount,e.blurScale},reason);
                    if (!applied) {
                        error = reason; return false;
                    }
                    source = destination;
                } else if (e.type == "blurprecise3" || e.type == "blurprecise") {
                    auto* final = destination == scratch_[0].get() ? scratch_[1].get() : scratch_[0].get();
                    const char* reason = nullptr; const auto bytes = imageBytes;
                    const bool blurred = e.type == "blurprecise3"
                        ? liveshell_blur3::two_pass(source,bytes,destination,bytes,final,bytes,image.width,image.height,reason)
                        : liveshell_precise_blur::two_pass(source,bytes,destination,bytes,final,bytes,image.width,image.height,
                            static_cast<liveshell_precise_blur::Kernel>(e.blurKernel),e.blurScale[0],e.blurScale[1],reason,e.preserveBlurAlpha);
                    if (!blurred) {
                        error = reason ? reason : "CPU blur fallback failed"; return false;
                    }
                    source = final;
                } else {
                    liveshell_layers::detail::effect(e, source, destination, image.width, image.height,
                        layer.width / layer.height, time, e.mask < 0 ? nullptr : assets[std::size_t(e.mask)],
                        e.timeOffset < 0 ? nullptr : assets[std::size_t(e.timeOffset)],
                        e.flow < 0 ? nullptr : assets[std::size_t(e.flow)],
                        e.foliageNoise < 0 ? nullptr : assets[std::size_t(e.foliageNoise)],
                        e.gradientMask < 0 ? nullptr : assets[std::size_t(e.gradientMask)]);
                    source = destination;
                }
            }
            if (!gpuSource && !upload(target[0])) return false;
            result = gpuSource ? gpuSource : target[0]; ++cpuLayers_; return true;
        }
        GLuint source = result;
        GLuint sourceA = result;
        for (std::size_t i = 0; i < count; ++i) {
            if (captureStage && i == captureAfter && !captureStage({source,image.width,image.height})) return false;
            // The capture starts in A. Each supported prefix effect flips the
            // logical A/B slot once, regardless of its internal GPU passes.
            if (layerInputA && i <= *layerInputA) {
                if (i % 2 == 0) sourceA = source;
                if (i == *layerInputA) source = sourceA;
            }
            const auto& e = effects[i]; const GLuint destination = source == target[0] ? target[1] : target[0];
            const GLuint mask = e.mask < 0 ? 0 : textures[std::size_t(e.mask)];
            if (e.shaderProgram >= 0) {
                if (e.type == "shadergraph") {
                    const auto& graph = shaderGraphs_[e.shaderProgram];
                    const ExternalTextures empty{};
                    if (!graphScratch_.render(graph,sourceShaders_,source,destination,image.width,image.height,
                            textures,assets,time,external ? *external : empty,error,e.shaderUniforms,
                            e.historyKey,e.shaderProgram,shaderFrame_)) return false;
                    gpuPasses_ += unsigned(std::count_if(graph.passes.begin(), graph.passes.end(),
                        [](const auto& pass) { return pass.swapSource < 0; }));
                    source = destination; continue;
                }
                if (!sourceShaders_.render(source,destination,image.width,image.height,e.shaderProgram,
                        textures,assets,time,error,e.shaderUniforms,
                        external && external->projection ? &*external->projection : nullptr,shaderFrame_)) return false;
            } else if (e.shine) {
                const auto texture = [&](int index) { return index < 0 ? 0 : textures[std::size_t(index)]; };
                const auto* input = e.shineCopyBackground ? backdrop : nullptr;
                if (!shine_.render(source,destination,image.width,image.height,liveshell_shine::half(image.width),
                        liveshell_shine::half(image.height),texture(e.shineNoise),texture(e.shineMask),
                        input ? input->image.texture : 0,input ? input->transform : liveshell_shine::BackdropTransform{},
                        *e.shine,time,error)) return false;
                source = destination; gpuPasses_ += 5; continue;
            } else if (e.gradientColor) {
                const GLuint gradientMask=e.gradientMask<0?0:textures[std::size_t(e.gradientMask)];
                if (!gradient_.render_to(source,destination,gradientMask,image.width,image.height,
                        *e.gradientColor,time,error)) return false;
            } else if (e.type == "localcontrast" || e.quarterBlur) {
                const bool applied = e.quarterBlur ?
                    contrast_.render_to(source,destination,image.width,image.height,*e.quarterBlur,mask,e.maskUvScale,error) :
                    contrast_.render_to(source,destination,image.width,image.height,{e.amount,e.blurScale},error);
                if (!applied) return false;
                source = destination; gpuPasses_ += 4; continue;
            } else if (e.type == "blurprecise") {
                if (!preciseBlur_.render_to(source,image.width,image.height,false,e.blurKernel,e.blurScale[0],destination,error,e.preserveBlurAlpha)) return false;
                source = destination; ++gpuPasses_;
                const GLuint final = source == target[0] ? target[1] : target[0];
                if (!preciseBlur_.render_to(source,image.width,image.height,true,e.blurKernel,e.blurScale[1],final,error,e.preserveBlurAlpha)) return false;
                source = final; ++gpuPasses_; continue;
            } else if (e.type == "blurprecise3") {
                if (!blur3_.render_to(source,image.width,image.height,false,destination,error)) return false;
                source = destination; ++gpuPasses_;
                const GLuint final = source == target[0] ? target[1] : target[0];
                if (!blur3_.render_to(source,image.width,image.height,true,final,error)) return false;
                source = final; ++gpuPasses_; continue;
            } else if (e.type == "opacity") {
                if (!opacity_.render_to(source, image.width, image.height, e.alpha, mask, destination, error)) return false;
            } else if (e.type == "foliagesway") {
                const GLuint noise = textures[std::size_t(e.foliageNoise)];
                if (!foliage_.render_to(source, image.width, image.height, e.foliage, time, noise, destination, error,
                                        mask, e.maskUvScale))
                    return false;
            }else if(e.type=="waterwaves"){
                const GLuint phase=e.timeOffset<0?0:textures[std::size_t(e.timeOffset)];
                if(!water_.render_to(source,image.width,image.height,e,time,mask,phase,destination,error))return false;
            } else if (e.type == "waterflow") {
                const GLuint flow = textures[std::size_t(e.flow)], phase = textures[std::size_t(e.timeOffset)];
                if (!waterflow_.render_to(source,image.width,image.height,e.waterflow,time,flow,phase,destination,error,
                                          e.flowUvScale)) return false;
            } else if (e.type == "waterripple") {
                const GLuint normal = textures[std::size_t(e.flow)], mask = e.mask < 0 ? 0 : textures[std::size_t(e.mask)];
                if (!waterripple_.render_to(source,image.width,image.height,e.waterripple,time,normal,mask,destination,
                                            error,e.maskUvScale)) return false;
            } else if (e.type == "tint") {
                if (!tint_.render_to(source,image.width,image.height,*e.tint,mask,destination,error,e.maskUvScale))
                    return false;
            } else if (e.type == "textureblend") {
                const auto overlay = textures[std::size_t(e.flow)];
                if (!tint_.render_texture_to(source,image.width,image.height,*e.textureBlend,overlay,destination,error,
                                             e.flowUvScale)) return false;
            }else if(e.type=="pulse"){
                if(!pulse_.render_to(source,image.width,image.height,e,time,destination,error))return false;
            }else if(e.type=="spin"){
                if(!spin_.render_to(source,image.width,image.height,e,aspect,time,destination,error,spinMasks[i]))return false;
            }else if(e.type=="shake"){
                const auto& cached = cachedShakes[i];
                if (cached.field) {
                    const double* scalar = cached.scalar ? &*cached.scalar : nullptr;
                    if (cached.key.indexed) {
                        if (!upload_shake_table(*cached.field,e.shake,time,error) ||
                            !shake_.render_cached_phase_to(source,image.width,image.height,e,time,
                                cached.field->texture,shakeTable_,destination,error,mask))
                            return false;
                    } else if (!shake_.render_cached_to(source,image.width,image.height,e,time,
                            cached.field->texture,destination,error,scalar,mask)) return false;
                } else {
                    const GLuint phase=e.timeOffset<0?0:textures[std::size_t(e.timeOffset)];
                    const GLuint flow=e.flow<0?0:textures[std::size_t(e.flow)];
                    if(!shake_.render_to(source,image.width,image.height,e,time,flow,phase,mask,destination,error))return false;
                }
            }else{error="GPU named effect is not implemented";return false;}
            source = destination; ++gpuPasses_;
        }
        result = source;
        return !captureStage||count!=captureAfter||captureStage({source,image.width,image.height});
    }
public:
    bool cleanup(std::string& error) {
        std::string opacityError,waterError,pulseError,spinError,shakeError,blurError,preciseBlurError;
        const bool a=opacity_.cleanup(opacityError),b=water_.cleanup(waterError);
        const bool c=pulse_.cleanup(pulseError),d=spin_.cleanup(spinError),e=shake_.cleanup(shakeError);
        targetTextures_.cleanup();
        if (readbackFbo_) glDeleteFramebuffers(1,&readbackFbo_);
        for (const auto& field : shakeFields_)
            if (field.texture) glDeleteTextures(1, &field.texture);
        if (shakeTable_) glDeleteTextures(1, &shakeTable_);
        std::string contrastError, foliageError, shineError, gradientError, waterflowError, waterrippleError, tintError, shaderError, graphError;
        const bool f=blur3_.cleanup(blurError),h=preciseBlur_.cleanup(preciseBlurError),
            i=contrast_.cleanup(contrastError),j=foliage_.cleanup(foliageError),k=shine_.cleanup(shineError),
            l=gradient_.cleanup(gradientError),m=waterflow_.cleanup(waterflowError),
            n=waterripple_.cleanup(waterrippleError),o=tint_.cleanup(tintError),
            p=sourceShaders_.cleanup(shaderError),q=graphScratch_.cleanup(graphError),g=okay(error);
        if (!a) error = opacityError; else if (!b) error = waterError;
        else if(!c)error=pulseError;else if(!d)error=spinError;else if(!e)error=shakeError;else if(!f)error=blurError;else if(!h)error=preciseBlurError;
        else if(!i)error=contrastError;
        else if(!j)error=foliageError;
        else if(!k)error=shineError;
        else if(!l)error=gradientError;
        else if(!m)error=waterflowError;
        else if(!n)error=waterrippleError;
        else if(!o)error=tintError;
        else if(!p)error=shaderError;
        else if(!q)error=graphError;
        abandon_context();return a&&b&&c&&d&&e&&f&&g&&h&&i&&j&&k&&l&&m&&n&&o&&p&&q;
    }
    void abandon_context() noexcept {
        opacity_.abandon_context();water_.abandon_context();
        waterflow_.abandon_context();
        waterripple_.abandon_context();
        tint_.abandon_context();
        pulse_.abandon_context();spin_.abandon_context();shake_.abandon_context();blur3_.abandon_context();preciseBlur_.abandon_context();redRanges_.clear();
        contrast_.abandon_context();
        foliage_.abandon_context();
        shine_.abandon_context();
        gradient_.abandon_context();
        sourceShaders_.abandon_context();
        graphScratch_.abandon_context();
        shaderTime_.reset();
        shaderFrame_ = {};
        shaderGraphs_.clear();
        directShaders_ = {};
        layerInputAShaders_ = {};
        puppetLocalShaders_ = {};
        reducedScratch_ = {};
        readbackFbo_ = 0;
        readback_ = {};
        shakeFields_ = {};
        shakeFieldCount_ = shakeFieldBytes_ = 0;
        shakeTable_ = 0;
        shakeTableRows_ = 0;
        shakeTableValues_ = {};
        targetTextures_.abandon_context();
        for (auto& pixels : scratch_) pixels.reset();
        scratchBytes_[0]=scratchBytes_[1]=0;
        begin_frame();
    }
private:
    struct ShakeKey {
        const liveshell_canvas::Canvas* flow = nullptr;
        const liveshell_canvas::Canvas* phase = nullptr;
        std::array<double,2> scale{};
        int width = 0, height = 0;
        bool indexed = false;

        bool operator==(const ShakeKey& other) const {
            return flow == other.flow && phase == other.phase && scale == other.scale &&
                   width == other.width && height == other.height && indexed == other.indexed;
        }
    };

    struct ShakeField {
        ShakeKey key;
        std::vector<double> phases;
        GLuint texture = 0;
    };

    struct CachedShake {
        ShakeKey key;
        std::optional<double> scalar;
        const ShakeField* field = nullptr;
        bool noisy = false;
    };

    bool cached_shake(const liveshell_layers::Effect& e, double time, int width, int height,
                      const std::vector<const liveshell_canvas::Canvas*>& assets,
                      CachedShake& cached) const {
        const auto& p = e.shake;
        const double gap = std::abs(p.bounds[1] - p.bounds[0]);
        const bool masked = e.mask >= 0;
        if (e.flow < 0 || p.strength == 0 ||
            width > liveshell_shake_field::max_dimension || height > liveshell_shake_field::max_dimension ||
            std::abs(p.strength) > 1 ||
            std::abs(p.bounds[0]) > 16 || std::abs(p.bounds[1]) > 16 ||
            e.flowUvScale[0] > 16 || e.flowUvScale[1] > 16 ||
            (masked && (e.maskUvScale[0] > 16 || e.maskUvScale[1] > 16)))
            return false;

        const auto* phase = e.timeOffset < 0 ? nullptr : assets[std::size_t(e.timeOffset)];
        const auto range = e.timeOffset < 0 ? std::array<double,2>{0,0} : redRanges_[std::size_t(e.timeOffset)];
        const bool uniform = range[0] == range[1];
        if (uniform && phase && range[0] != 0 && gap < .125) return false;
        const bool analytic = !uniform && !masked && gap >= .125 && std::abs(p.strength) <= .25 &&
            p.friction == std::array<double,2>{1,1};
        const bool indexed = !uniform && !analytic;
        // Canonical tables and uniform scalars apply the nonlinear bounds in
        // double. Only the analytic shader still amplifies scalar rounding.
        const double amplitude = p.strength * p.strength;
        const double sourceExtent = std::max(width,height);
        const double maskExtent = masked ? std::max(
            assets[std::size_t(e.mask)]->width * e.maskUvScale[0],
            assets[std::size_t(e.mask)]->height * e.maskUvScale[1]) : 0;
        const double scalarError = analytic ? 32 * (1 + std::abs(p.bounds[0]) + std::abs(p.bounds[1])) / gap : 0;
        const double texelError = std::numeric_limits<float>::epsilon() *
            (sourceExtent * (4 + (8 + scalarError) * amplitude) + maskExtent * (8 + 8 * amplitude));
        if (texelError > 1. / 512) return false;

        if (uniform) {
            const auto red = phase ? std::optional<std::uint8_t>(phase->pixels[0]) : std::nullopt;
            double scalar;
            if (!liveshell_shake_field::uniform_scalar(p,liveshell_shake::frame(p,time),red,scalar))
                return false;
            cached.scalar = scalar;
        }
        cached.key = {assets[std::size_t(e.flow)], uniform ? nullptr : phase, e.flowUvScale, width, height, indexed};
        cached.noisy = p.noise;
        return true;
    }

    const ShakeField* shake_texture(const ShakeKey& key) {
        for (std::size_t i = 0; i < shakeFieldCount_; ++i)
            if (shakeFields_[i].key == key) return &shakeFields_[i];

        constexpr std::size_t byteLimit = 48u << 20;
        const auto bytes = std::size_t(key.width) * key.height * sizeof(liveshell_shake_field::Coefficient);
        if (shakeFieldCount_ == shakeFields_.size() || bytes > byteLimit - shakeFieldBytes_) return nullptr;

        std::unique_ptr<liveshell_shake_field::Coefficient[]> coefficients;
        // Retain successes and failures until scene cleanup so an unsupported
        // or high-diversity phase map never rebuilds its field each frame.
        auto& field = shakeFields_[shakeFieldCount_++];
        field.key = key;
        const bool built = key.indexed ?
            liveshell_shake_field::build_indexed(key.width,key.height,*key.flow,*key.phase,key.scale,coefficients,field.phases) :
            liveshell_shake_field::build(key.width,key.height,*key.flow,key.phase,key.scale,coefficients);
        const auto phaseBytes = field.phases.capacity() * sizeof(double);
        if (!built || phaseBytes > byteLimit - shakeFieldBytes_ - bytes) {
            std::vector<double>().swap(field.phases);
            return &field;
        }
        glGenTextures(1,&field.texture);
        unpack();
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D,field.texture);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
        glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA32F,key.width,key.height,0,GL_RGBA,GL_FLOAT,coefficients.get());
        std::string error;
        if (!okay(error)) {
            if (field.texture) glDeleteTextures(1,&field.texture);
            field.texture = 0;
        }
        if (field.texture) shakeFieldBytes_ += bytes + phaseBytes;
        else std::vector<double>().swap(field.phases);
        return &field;
    }

    static constexpr int shakeTableWidth = 256;
    bool reserve_shake_table(std::size_t count) {
        const int rows = int((count + shakeTableWidth - 1) / shakeTableWidth);
        if (rows <= shakeTableRows_) return true;
        if (!shakeTable_) glGenTextures(1,&shakeTable_);
        if (!shakeTable_) return false;
        shakeTableValues_.resize(std::size_t(rows) * shakeTableWidth);
        unpack();
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D,shakeTable_);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
        glTexImage2D(GL_TEXTURE_2D,0,GL_R32F,shakeTableWidth,rows,0,GL_RED,GL_FLOAT,nullptr);
        std::string error;
        if (!okay(error)) { shakeTableRows_ = 0; return false; }
        shakeTableRows_ = rows;
        return true;
    }
    bool upload_shake_table(const ShakeField& field,const liveshell_shake::Params& params,double time,
                            std::string& error) {
        const auto clock = liveshell_shake::frame(params,time);
        for (std::size_t i = 0; i < field.phases.size(); ++i)
            shakeTableValues_[i] = float(liveshell_shake::scalar(params,clock,field.phases[i]));
        const int rows = int((field.phases.size() + shakeTableWidth - 1) / shakeTableWidth);
        if (!rows || rows > shakeTableRows_) { error = "Invalid cached Shake scalar table"; return false; }
        unpack();
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D,shakeTable_);
        glTexSubImage2D(GL_TEXTURE_2D,0,0,0,shakeTableWidth,rows,GL_RED,GL_FLOAT,shakeTableValues_.data());
        return okay(error);
    }

    void scratch(unsigned index,std::size_t bytes) {
        if(scratchBytes_[index]>=bytes)return;
        // Exact-sized allocation avoids vector growth exceeding the promised
        // 16 MiB per image. Free old storage first to bound transition peaks.
        scratch_[index].reset();scratchBytes_[index]=0;
        scratch_[index].reset(new uint8_t[bytes]);scratchBytes_[index]=bytes;
    }
    bool readTexture(const TextureView& image,std::vector<uint8_t>& pixels,std::string& error) {
        if (!readbackFbo_) glGenFramebuffers(1,&readbackFbo_);
        if (!readbackFbo_) { error = "Could not allocate scene fallback readback"; return false; }
        glBindFramebuffer(GL_READ_FRAMEBUFFER,readbackFbo_);
        glFramebufferTexture2D(GL_READ_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,image.texture,0);
        glReadBuffer(GL_COLOR_ATTACHMENT0);
        if (glCheckFramebufferStatus(GL_READ_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
            error = "Incomplete scene fallback readback"; return false;
        }
        pixels.resize(std::size_t(image.width)*image.height*4);
        glBindBuffer(GL_PIXEL_PACK_BUFFER,0);
        glPixelStorei(GL_PACK_ALIGNMENT,1);glPixelStorei(GL_PACK_ROW_LENGTH,0);
        glPixelStorei(GL_PACK_SKIP_ROWS,0);glPixelStorei(GL_PACK_SKIP_PIXELS,0);
        glReadPixels(0,0,image.width,image.height,GL_RGBA,GL_UNSIGNED_BYTE,pixels.data());
        glFramebufferTexture2D(GL_READ_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,0,0);
        return okay(error);
    }
    static liveshell_layers::Effect resolved(const liveshell_layers::Effect& e) {
        liveshell_layers::Effect r;
        r.type=e.type;r.blurKernel=e.blurKernel;r.blurScale=e.blurScale;r.preserveBlurAlpha=e.preserveBlurAlpha;
        r.speed=e.speed;r.phase=e.phase;r.amount=e.amount;r.power=e.power;
        r.shaderProgram=e.shaderProgram;
        r.historyKey=e.historyKey;
        r.shaderUniforms=e.shaderUniforms;
        r.center=e.center;r.ratio=e.ratio;r.masksize=e.masksize;r.feather=e.feather;r.axis=e.axis;
        r.bounds=e.bounds;r.tintlow=e.tintlow;r.tinthigh=e.tinthigh;r.alpha=e.alpha;r.mask=e.mask;
        r.water=e.water;r.timeOffset=e.timeOffset;r.timeOffsetUvScale=e.timeOffsetUvScale;
        r.shake=e.shake;r.flow=e.flow;r.flowUvScale=e.flowUvScale;r.maskUvScale=e.maskUvScale;
        r.waterflow=e.waterflow;
        r.quarterBlur=e.quarterBlur;
        r.waterripple=e.waterripple;
        r.tint=e.tint;
        r.textureBlend=e.textureBlend;
        r.foliage=e.foliage;r.foliageNoise=e.foliageNoise;
        r.shine=e.shine;r.shineNoise=e.shineNoise;r.shineMask=e.shineMask;r.shineCopyBackground=e.shineCopyBackground;
        r.gradientColor=e.gradientColor;r.gradientMask=e.gradientMask;
        return r;
    }
    // Measured ordinary float paths. Extreme valid values retain canonical
    // whole-chain CPU evaluation; these estimates are not universal proofs.
    enum class SpinRoute { Shader, CachedMask, Cpu };
    static SpinRoute spin_route(const liveshell_layers::Effect& e,double aspect,int width,int height) {
        if(aspect<.25||aspect>4||e.ratio<.25||e.ratio>4||
           std::abs(e.center[0])>2||std::abs(e.center[1])>2||e.masksize>4||e.feather>4)return SpinRoute::Cpu;
        const double epsilon=std::numeric_limits<float>::epsilon();
        // For a centered unit-ratio spin with no axis rotation, a radial
        // mask extending past every corner is exactly one across the image.
        // Keep a rounding margin at the boundary, then budget only the
        // coordinate math. This path avoids a false narrow-feather rejection.
        if (e.center == std::array<double,2>{.5,.5} && e.ratio == 1 && e.axis == 0 &&
                aspect >= 1 && aspect <= 2) {
            const double radius = std::hypot(.5*aspect,.5);
            const double margin = 64*epsilon*(1+radius+e.masksize);
            if (e.masksize-e.feather > radius+margin &&
                    16*epsilon*std::max(width,height) <= 1./512) return SpinRoute::Shader;
        }
        const double condition=(1+std::max(std::abs(e.center[0]),std::abs(e.center[1])))*
            std::max(aspect,1/aspect)*std::pow(std::max(e.ratio,1/e.ratio),2);
        const double coordinateError=16*epsilon*condition*std::max(width,height);
        if (!std::isfinite(coordinateError) || coordinateError>1./512) return SpinRoute::Cpu;
        const double radialError=16*epsilon*condition*1.5/(2*e.feather+.00001);
        return coordinateError+radialError<=1./512 ? SpinRoute::Shader : SpinRoute::CachedMask;
    }
    bool shake_candidate(const liveshell_layers::Effect& e,double time,int width,int height,
                         const std::vector<const liveshell_canvas::Canvas*>& assets) const {
        const auto& p=e.shake;
        if(float(p.bounds[1])==float(p.bounds[0]))return false;
        if(e.flow<0||p.strength==0)return true; // exact shader identity branch
        const double gap=std::abs(p.bounds[1]-p.bounds[0]);
        if(gap<.125||std::abs(p.bounds[0])>16||std::abs(p.bounds[1])>16)return false;
        for(double v:{e.flowUvScale[0],e.flowUvScale[1],e.maskUvScale[0],e.maskUvScale[1]})if(v>16)return false;
        const double epsilon=std::numeric_limits<float>::epsilon();
        const auto extent=[&](int index,const std::array<double,2>& scale){return index<0?0.:
            assets[std::size_t(index)]->width*scale[0]+assets[std::size_t(index)]->height*scale[1];};
        const double phaseExtent=extent(e.timeOffset,e.flowUvScale),flowExtent=extent(e.flow,e.flowUvScale),maskExtent=extent(e.mask,e.maskUvScale);
        const double phaseError=32*epsilon*(1+6.284*phaseExtent);
        const bool linear=p.friction==std::array<double,2>{1,1};
        if(!linear){
            const auto clock=liveshell_shake::frame(p,time);
            const auto range=e.timeOffset<0?std::array<double,2>{0,0}:redRanges_[std::size_t(e.timeOffset)];
            const auto safe=[&](long double phase){
                const double lo=double(phase)+range[0]*double(liveshell_shake::turn)-phaseError;
                const double hi=double(phase)+range[1]*double(liveshell_shake::turn)+phaseError;
                for(int k=-4;k<=4;++k){const double boundary=(k+.5)*liveshell_layers::detail::pi;if(boundary>=lo&&boundary<=hi)return false;}
                return true;
            };
            if(p.noise){for(long double phase:clock.noisePhases)if(!safe(phase))return false;}
            else if(!safe(clock.phase))return false;
        }
        const double scalarError=(phaseError*(linear?1:32)*(p.noise?2:1)+16*epsilon*(1+std::abs(p.bounds[0])+std::abs(p.bounds[1])))/gap;
        const double displacementError=(2*scalarError+16*epsilon*(1+flowExtent))*p.strength*p.strength;
        const double pixelError=displacementError*(std::max(width,height)+maskExtent)+8*epsilon*(std::max(width,height)+maskExtent);
        return std::isfinite(pixelError)&&pixelError<=1./512;
    }
    static void unpack() {
        glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0); glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        glPixelStorei(GL_UNPACK_ROW_LENGTH, 0); glPixelStorei(GL_UNPACK_SKIP_ROWS, 0); glPixelStorei(GL_UNPACK_SKIP_PIXELS, 0);
    }
    static bool okay(std::string& error) {
        bool result = true; while (glGetError() != GL_NO_ERROR) result = false;
        if (!result) error = "GPU effect-chain resource error";
        return result;
    }
    OpacityPass opacity_;
    WaterwavesPass water_;
    WaterflowPass waterflow_;
    WaterripplePass waterripple_;
    TintPass tint_;
    PulsePass pulse_;
    SpinPass spin_;
    ShakePass shake_;
    Blur3Pass blur3_;
    PreciseBlurPass preciseBlur_;
    LocalContrastPass contrast_;
    FoliageSwayPass foliage_;
    GradientColorPass gradient_;
    liveshell_shine::GpuPass shine_;
    SourceShaderPass sourceShaders_;
    SourceShaderGraph graphScratch_;
    SourceShaderFrameInputs shaderFrame_;
    std::optional<double> shaderTime_;
    int shaderWidth_ = 0, shaderHeight_ = 0;
    std::vector<liveshell_source_shader::Graph> shaderGraphs_;
    std::array<bool, liveshell_source_shader::maxPrograms> directShaders_{};
    std::array<bool, liveshell_source_shader::maxPrograms> layerInputAShaders_{};
    std::array<bool, liveshell_source_shader::maxPrograms> puppetLocalShaders_{};
    std::array<std::vector<std::uint8_t>,2> reducedScratch_;
    GLuint readbackFbo_ = 0;
    std::array<std::vector<std::uint8_t>,2> readback_;
    std::vector<std::array<double,2>> redRanges_;
    std::array<ShakeField,16> shakeFields_{};
    std::size_t shakeFieldCount_ = 0, shakeFieldBytes_ = 0;
    std::vector<float> shakeTableValues_;
    GLuint shakeTable_ = 0;
    int shakeTableRows_ = 0;
    SceneExtentTextures<2> targetTextures_{GL_NEAREST};
    std::unique_ptr<uint8_t[]> scratch_[2];
    std::size_t scratchBytes_[2]{};
    unsigned gpuPasses_ = 0, cpuLayers_ = 0;
};
} // namespace liveshell_gpu_scene
