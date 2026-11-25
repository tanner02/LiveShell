// Normalized 2D image and puppet drawing in a borrowed GL context. GPL-3.0.
#pragma once
#include "scene_color_blend_glsl.hpp"
#include "frame_renderer.hpp"
#include "scene_effect_chain.hpp"
#include "scene_vertex_stream.hpp"
#include "scene_mesh_batches.hpp"
#include "../../src/liveshell_frame_io.hpp"
#include "../../src/liveshell_layers.hpp"
#include <algorithm>
#include <string>
#include <vector>

namespace liveshell_gpu_scene {

// One thread owns this renderer and its current context. Call cleanup before
// destroying that context, or abandon_context after its owner destroys it.
// Prepared frames share the immutable asset list used at init and may append artwork.
// Image quads support ordered named effects.
// Precision-sensitive chains use canonical CPU effects with GPU composition.
// Planar puppets use ordered disjoint-triangle batches and RGBA8 shader
// composition. Opaque source-over/lighter scenes preserve overlapping primitive
// order and quantization; other puppet blends
// remain an explicit preflight failure.
class QuadRenderer {
public:
    QuadRenderer() = default;
    QuadRenderer(const QuadRenderer&) = delete;
    QuadRenderer& operator=(const QuadRenderer&) = delete;

    static bool supported(const liveshell_layers::PreparedScene& frame,
                          std::size_t assetCount, std::string& error) {
        using namespace liveshell_layers;
        error.clear();
        if (frame.outputWidth < 1 || frame.outputWidth > 2048 || frame.outputHeight < 1 ||
            frame.outputHeight > 2048 || !detail::finite(frame.authoredWidth) ||
            !detail::finite(frame.authoredHeight) || frame.authoredWidth < 1e-6 ||
            frame.authoredHeight < 1e-6 || !detail::finite(frame.clearcolor) ||
            !detail::finite(frame.effectTime) || frame.geometry.size() != frame.layers.size() ||
            assetCount > 1024) return reject(error, "Invalid prepared GPU scene");
        for (const auto& image : frame.artwork)
            if (image && !liveshell_scene_artwork::valid(*image))
                return reject(error, "Invalid GPU scene artwork");
        assetCount += liveshell_scene_artwork::count(frame.artwork);
        if (!VertexStream::validate(frame, error)) return false;
        if (frame.shaderPointer && !validShaderPointer(*frame.shaderPointer))
            return reject(error, "Invalid GPU shader pointer");
        if (frame.audioSpectrum && !liveshell_web_audio::valid(*frame.audioSpectrum))
            return reject(error, "Invalid GPU shader audio spectrum");
        if (!validParticleCaptures(frame.layers)) return reject(error, "Invalid GPU particle capture order");
        std::array<bool, maxShaderHistoryKey + 1> historyKeys{};
        bool puppets = false;
        std::size_t textArea = 0, textWork = 0;
        for (std::size_t i = 0; i < frame.layers.size(); ++i) {
            const auto& layer = frame.layers[i];
            puppets = puppets || layer.puppet >= 0;
            if (!validSpriteSampling(layer, assetCount)) return reject(error, "Invalid GPU sprite sampling");
            if (layer.effects.size() > liveshell_source_shader::maxLayerEffects)
                return reject(error, "GPU effect-chain length limit");
            for (const auto& effect : layer.effects) {
                if (!EffectChain::supported(effect,assetCount,error)) return false;
                if (effect.historyKey) {
                    if (historyKeys[effect.historyKey])
                        return reject(error, "Duplicate GPU shader graph history key");
                    historyKeys[effect.historyKey] = true;
                }
                if (effect.quarterBlur && layer.puppet != -1)
                    return reject(error, "Blur requires a planar layer");
                if (effect.type == "shadergraph" && layer.puppet != -1)
                    return reject(error, "Source shader graph requires a planar layer");
                if (effect.type == "waterflow" && layer.puppet != -1)
                    return reject(error, "Water Flow requires a planar layer");
            }
            const bool validSource = solidLayer(layer) ? validSolidLayer(layer) :
                compositionLayer(layer) ? validCompositionLayer(layer) :
                layer.asset >= 0 && std::size_t(layer.asset) < assetCount;
            if (!validSource || !validLayerColorBlend(layer) ||
                (layer.copyBackground && !validCopyBackgroundLayer(layer)) || mode(layer.blend) < 0 ||
                !detail::finite(layer.x) || !detail::finite(layer.y) ||
                !detail::finite(layer.width) || !detail::finite(layer.height) ||
                !detail::finite(layer.scaleX) || !detail::finite(layer.scaleY) ||
                !detail::finite(layer.angle) || !detail::finite(layer.alpha) ||
                !detail::finite(layer.color) || layer.width < 1e-6 || layer.height < 1e-6 ||
                !detail::finite(layer.width * layer.scaleX) ||
                !detail::finite(layer.height * layer.scaleY))
                return reject(error, "Invalid prepared GPU quad");
            if (layer.rasterText && active(layer)) {
                const auto extent = textRasterExtent(layer,frame.outputWidth,frame.outputHeight,
                    frame.authoredWidth,frame.authoredHeight);
                textArea += std::size_t(extent[0])*extent[1];
                if (textArea > (8u<<20)) return reject(error, "GPU text raster area budget exceeded");
                if (!textGlyphWork(frame.geometry[i],extent[0],extent[1],textWork))
                    return reject(error, "GPU text glyph raster work budget exceeded");
            }
        }
        if (puppets) {
            if (frame.clearcolor[3] < 1)
                return reject(error, "GPU puppet scenes require an opaque clear");
            for (const auto& layer : frame.layers)
                if (active(layer) && mode(layer.blend) != 0 && mode(layer.blend) != 2)
                    return reject(error, "GPU puppet scenes support source-over and lighter blends only");
        }
        return true;
    }

    // Captures are scoped to a prepared frame. Validate in actual draw order,
    // since authored SceneScript can reorder layers or change visibility.
    using CaptureConsumers = std::array<std::size_t, liveshell_source_shader::maxCaptures>;
    static bool supported_shader_captures(const liveshell_layers::PreparedScene& frame,
                    const std::vector<liveshell_source_shader::Graph>& graphs, std::string& error,
                    CaptureConsumers* lastConsumer = nullptr) {
        CaptureConsumers producers{}, consumers{};
        for (std::size_t index = 0; index < frame.layers.size(); ++index) {
            const auto& layer = frame.layers[index];
            if ((!active(layer) && !layer.captureWhenHidden) ||
                (layer.shaderCapture == -1 && !layer.captureWhenHidden && !layer.captureEffectOutput)) continue;
            const int capture = layer.shaderCapture;
            const auto projection = liveshell_layers::captureProjection(layer,frame.authoredWidth,frame.authoredHeight);
            if (capture < 0 || capture >= liveshell_source_shader::maxCaptures || producers[capture] ||
                !liveshell_layers::validShaderCaptureLayer(layer) || !liveshell_shine::valid(projection) ||
                (liveshell_layers::compositionLayer(layer) && !layer.captureWhenHidden &&
                 !liveshell_layers::identityProjection(projection)))
                return reject(error, "Invalid source shader layer capture");
            producers[capture] = index + 1;
        }
        // Find demand from the last layer backwards so an unused hidden
        // producer never requests its own captures or runs its effects.
        for (std::size_t remaining = frame.layers.size(); remaining; --remaining) {
            const auto& layer = frame.layers[remaining - 1];
            const bool drawLayer = active(layer);
            const bool hiddenRead = !drawLayer && layer.captureWhenHidden && layer.captureEffectOutput &&
                layer.shaderCapture >= 0 && consumers[layer.shaderCapture] != 0;
            const auto count = drawLayer ? layer.effects.size() :
                hiddenRead ? liveshell_layers::layerCaptureEffectCount(layer,true) : 0;
            for (std::size_t at = 0; at < count; ++at) {
                const auto& effect = layer.effects[at];
                if (effect.type != "shadergraph") continue;
                if (effect.shaderProgram < 0 || std::size_t(effect.shaderProgram) >= graphs.size())
                    return reject(error, "Prepared shader graph is absent from selected source");
                const auto& graph = graphs[effect.shaderProgram];
                if (bool(effect.historyKey) != liveshell_source_shader::has_history(graph))
                    return reject(error, "Invalid GPU shader graph history binding");
                for (const auto& pass : graph.passes)
                    for (int source : pass.inputs) {
                        const int capture = liveshell_source_shader::capture_index(source);
                        if (capture < 0) continue;
                        if (!producers[capture] || producers[capture] >= remaining)
                            return reject(error, "Source shader layer capture is unavailable in this draw order");
                        if (!consumers[capture]) consumers[capture] = remaining;
                    }
            }
        }
        if (lastConsumer) *lastConsumer = consumers;
        return true;
    }

    bool initialize(const std::vector<const liveshell_canvas::Canvas*>& assets, std::string& error,
                    const std::vector<liveshell_source_shader::Program>& programs = {},
                    const std::vector<liveshell_source_shader::Graph>& graphs = {}) {
        error.clear();
        if (ready_ || closed_) return reject(error, "GPU quad renderer already initialized or closed");
        if (assets.size() > 1024) return reject(error, "GPU scene asset count limit");
        std::size_t bytes = 0;
        for (const auto* image : assets) {
            if (!image || !liveshell_layers::detail::valid(*image) ||
                image->pixels.size() > (16u << 20) || bytes > (32u << 20) - image->pixels.size())
                return reject(error, "GPU scene asset bounds or byte budget");
            bytes += image->pixels.size();
        }
        effects_.initialize_assets(assets);
        if (!effects_.initialize_shaders(programs, graphs, assets.size(), error)) return false;
        if (!program(quadProgram_, quadVertex(), quadFragment(), error) ||
            !program(directProgram_, quadVertex(), directFragment(), error) ||
            !program(compositeProgram_, screenVertex(), compositeFragment(), error) ||
            !program(meshProgram_, meshVertex(), meshFragment().c_str(), error)) return false;
        meshExtent_ = glGetUniformLocation(meshProgram_, "extent");
        meshSource_ = glGetUniformLocation(meshProgram_, "sourceImage");
        meshNextFrame_ = glGetUniformLocation(meshProgram_, "nextFrameImage");
        meshFrameWeight_ = glGetUniformLocation(meshProgram_, "nextFrameWeight");
        meshSheetMode_ = glGetUniformLocation(meshProgram_, "particleSheetMode");
        meshSheetOrigins_ = glGetUniformLocation(meshProgram_, "particleSheetOrigins");
        meshSheetExtent_ = glGetUniformLocation(meshProgram_, "particleSheetExtent");
        meshPrevious_ = glGetUniformLocation(meshProgram_, "previousImage");
        meshColor_ = glGetUniformLocation(meshProgram_, "layerColor");
        meshMode_ = glGetUniformLocation(meshProgram_, "blendMode");
        meshColorBlend_ = glGetUniformLocation(meshProgram_, "colorBlendMode");
        meshRound_ = glGetUniformLocation(meshProgram_, "roundToByte");
        meshParticleGain_ = glGetUniformLocation(meshProgram_, "particleGain");
        meshParticleSoftness_ = glGetUniformLocation(meshProgram_, "particleSoftness");
        meshRibbon_ = glGetUniformLocation(meshProgram_, "particleRibbon");
        meshRibbonRepeat_ = glGetUniformLocation(meshProgram_, "particleRibbonRepeat");
        meshNormal_ = glGetUniformLocation(meshProgram_, "particleNormal");
        meshScene_ = glGetUniformLocation(meshProgram_, "particleScene");
        meshRefraction_ = glGetUniformLocation(meshProgram_, "particleRefraction");
        meshRefractionBasis_ = glGetUniformLocation(meshProgram_, "particleRefractionBasis");
        meshRefractionStrength_ = glGetUniformLocation(meshProgram_, "particleRefractionStrength");
        quadExtent_ = glGetUniformLocation(quadProgram_, "extent");
        quadSource_ = glGetUniformLocation(quadProgram_, "sourceImage");
        quadPrecise_ = glGetUniformLocation(quadProgram_, "preciseSampling");
        directExtent_ = glGetUniformLocation(directProgram_, "extent");
        directSource_ = glGetUniformLocation(directProgram_, "sourceImage");
        directColor_ = glGetUniformLocation(directProgram_, "layerColor");
        directPrecise_ = glGetUniformLocation(directProgram_, "preciseSampling");
        compositeExtent_ = glGetUniformLocation(compositeProgram_, "extent");
        compositePrevious_ = glGetUniformLocation(compositeProgram_, "previousImage");
        compositeLayer_ = glGetUniformLocation(compositeProgram_, "layerImage");
        compositeCoverage_ = glGetUniformLocation(compositeProgram_, "coverageImage");
        compositeColor_ = glGetUniformLocation(compositeProgram_, "layerColor");
        compositeMode_ = glGetUniformLocation(compositeProgram_, "blendMode");
        if (meshExtent_ < 0 || meshSource_ < 0 || meshNextFrame_ < 0 || meshFrameWeight_ < 0 ||
            meshSheetMode_ < 0 || meshSheetOrigins_ < 0 || meshSheetExtent_ < 0 ||
            meshPrevious_ < 0 || meshColor_ < 0 || meshMode_ < 0 || meshColorBlend_ < 0 ||
            meshRound_ < 0 || meshParticleGain_ < 0 || meshParticleSoftness_ < 0 ||
            meshRibbon_ < 0 || meshRibbonRepeat_ < 0 ||
            meshNormal_ < 0 || meshScene_ < 0 ||
            meshRefraction_ < 0 || meshRefractionBasis_ < 0 || meshRefractionStrength_ < 0 ||
            quadExtent_ < 0 || quadSource_ < 0 || quadPrecise_ < 0 || directPrecise_ < 0 || directExtent_ < 0 || directSource_ < 0 ||
            directColor_ < 0 || compositeExtent_ < 0 || compositePrevious_ < 0 ||
            compositeLayer_ < 0 || compositeCoverage_ < 0 || compositeColor_ < 0 || compositeMode_ < 0)
            return reject(error, "Missing GPU scene uniform");
        glGenVertexArrays(1, &vao_);
        glBindVertexArray(vao_);
        glGenBuffers(1, &vbo_); glBindBuffer(GL_ARRAY_BUFFER, vbo_);
        glEnableVertexAttribArray(0); glEnableVertexAttribArray(1);
        glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), nullptr);
        glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), reinterpret_cast<void*>(2 * sizeof(float)));
        glGenVertexArrays(1, &particleVao_);
        glGenBuffers(1, &particleTintVbo_);
        if (!particleVao_ || !particleTintVbo_)
            return reject(error, "GPU particle draw resource allocation failed");
        glBindVertexArray(particleVao_);
        glEnableVertexAttribArray(0);
        glEnableVertexAttribArray(1);
        glEnableVertexAttribArray(2);
        glBindVertexArray(vao_);
        glGenSamplers(1, &linear_); glGenSamplers(1, &nearest_);
        for (const auto sampler : {linear_, nearest_}) {
            glSamplerParameteri(sampler, GL_TEXTURE_MIN_FILTER, sampler == linear_ ? GL_LINEAR : GL_NEAREST);
            glSamplerParameteri(sampler, GL_TEXTURE_MAG_FILTER, sampler == linear_ ? GL_LINEAR : GL_NEAREST);
            glSamplerParameteri(sampler, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            glSamplerParameteri(sampler, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        }
        unpack(); glActiveTexture(GL_TEXTURE0);
        assets_.resize(assets.size());
        staticAssetCount_ = assets.size();
        opaqueAssets_.resize(assets.size());
        assetExtents_.resize(assets.size());
        if (!assets_.empty()) glGenTextures(GLsizei(assets_.size()), assets_.data());
        for (std::size_t i = 0; i < assets.size(); ++i) {
            opaqueAssets_[i] = opaque(*assets[i]);
            assetExtents_[i] = {assets[i]->width, assets[i]->height};
            glBindTexture(GL_TEXTURE_2D, assets_[i]);
            textureParameters(GL_LINEAR);
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, assets[i]->width, assets[i]->height,
                         0, GL_RGBA, GL_UNSIGNED_BYTE, assets[i]->pixels.data());
        }
        glGenTextures(2, compositeTextures_); glGenFramebuffers(2, compositeFbos_);
        glGenTextures(1, &layerTexture_); glGenTextures(1, &coverageTexture_);
        glGenFramebuffers(1, &layerFbo_);
        if (!vao_ || !vbo_ || !linear_ || !nearest_ || !layerTexture_ || !coverageTexture_ || !layerFbo_ ||
            !compositeTextures_[0] || !compositeTextures_[1] || !compositeFbos_[0] || !compositeFbos_[1])
            return reject(error, "GPU scene resource allocation failed");
        for (const auto texture : assets_) if (!texture) return reject(error, "GPU asset texture allocation failed");
        if (!glOkay(error, "initialize GPU scene resources")) return false;
        hostAssets_ = assets;
        ready_ = true;
        return true;
    }

    // The caller keeps the source canvas alive and the render context current.
    bool refreshAsset(std::size_t index, std::string& error) {
        if (!ready_ || closed_ || index >= staticAssetCount_)
            return reject(error, "Invalid GPU scene asset slot");
        const auto& image = *hostAssets_[index];
        if (!image.valid() || assetExtents_[index] != std::array<int, 2>{image.width, image.height})
            return reject(error, "GPU scene asset extent changed");
        unpack();
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, assets_[index]);
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, image.width, image.height,
                        GL_RGBA, GL_UNSIGNED_BYTE, image.pixels.data());
        if (!glOkay(error, "refresh GPU scene asset")) return false;
        opaqueAssets_[index] = opaque(image);
        effects_.update_asset_range(index, image);
        return true;
    }

    bool draw(const liveshell_layers::PreparedScene& frame, GLuint targetFramebuffer, std::string& error,
              std::int64_t* sourceTextureUs = nullptr) {
        if (draw_frame(frame, targetFramebuffer, error, sourceTextureUs)) return true;
        effects_.reset_shader_history();
        return false;
    }

private:
    bool draw_frame(const liveshell_layers::PreparedScene& frame, GLuint targetFramebuffer, std::string& error,
                    std::int64_t* sourceTextureUs) {
        if (sourceTextureUs) *sourceTextureUs = 0;
        if (!ready_ || closed_) return reject(error, "GPU quad renderer is not ready");
        if (!targetFramebuffer) return reject(error, "Missing GPU target framebuffer");
        CaptureConsumers lastConsumer{};
        if (!supported(frame, staticAssetCount_, error) ||
            !supported_shader_captures(frame,effects_.shader_graphs(),error,&lastConsumer)) return false;
        liveCaptures_.fill(false);
        if (!updateArtwork(frame.artwork, error)) return false;
        if (!liveshell_layers::scaled_blur_work(frame.layers,hostAssets_,error,
                frame.outputWidth,frame.outputHeight,frame.authoredWidth,frame.authoredHeight)) return false;
        effects_.begin_frame(frame.effectTime, frame.outputWidth, frame.outputHeight,
                             frame.shaderPointer, frame.audioSpectrum, artworkIndices_);
        particleBatches_ = particleSnapshotPixels_ = particleDrawCalls_ = 0;
        particleTintsUploaded_ = false;
        preciseScene_ = false;
        for (const auto& layer : frame.layers) {
            if (layer.nextFrameAsset >= 0 && assetExtents_[layer.asset] != assetExtents_[layer.nextFrameAsset])
                return reject(error, "Mismatched GPU sprite frame extents");
            if (layer.puppet >= 0 || layer.colorBlendMode || layer.nextFrameAsset >= 0 || layer.atlasBorder || layer.particleSheet ||
                liveshell_layers::drawsCopyBackground(layer) || layer.rasterText ||
                liveshell_layers::compositionLayer(layer) || liveshell_layers::solidLayer(layer))
                preciseScene_ = true;
            for (const auto& e : layer.effects) if (e.type != "opacity") preciseScene_ = true;
        }
        bool puppetScene = false;
        for (const auto& layer : frame.layers) if (layer.puppet >= 0) puppetScene = true;
        const bool direct = opaqueDirect(frame);
        const bool needsLayer = !puppetScene && std::any_of(frame.layers.begin(),frame.layers.end(),[&](const auto& layer) {
            return active(layer) && !layer.particleSprite && !layer.particleRibbon && !layer.planarMesh &&
                !layer.colorBlendMode && !composeQuadDirectly(mode(layer.blend));
        });
        if (!uploadVertices(frame, error)) return false;
        if (!glOkay(error, "upload GPU scene vertices")) return false;
        if (!direct && !resize(frame.outputWidth, frame.outputHeight, needsLayer, error)) return false;
        glViewport(0, 0, frame.outputWidth, frame.outputHeight);
        glDisable(GL_BLEND); glDisable(GL_DEPTH_TEST); glDisable(GL_CULL_FACE);
        glDisable(GL_SCISSOR_TEST); glDisable(GL_DITHER); glDisable(GL_FRAMEBUFFER_SRGB);
        glDisable(GL_STENCIL_TEST); glDisable(GL_COLOR_LOGIC_OP); glDisable(GL_RASTERIZER_DISCARD);
        glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
        glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
        glBindVertexArray(vao_);
        if (direct) return drawOpaque(frame, targetFramebuffer, error, sourceTextureUs);
        glBindFramebuffer(GL_FRAMEBUFFER, compositeFbos_[0]);
        glDrawBuffer(GL_COLOR_ATTACHMENT0);
        GLfloat clear[4];
        for (int i = 0; i < 4; ++i) clear[i] = GLfloat(liveshell_layers::detail::clamp(frame.clearcolor[i]));
        glClearBufferfv(GL_COLOR, 0, clear);
        int front = 0;
        EffectChain::ExternalTextures external{};
        for (std::size_t index = 0; index < frame.layers.size(); ++index) {
            const auto& layer = frame.layers[index];
            if (layer.particleSprite) {
                const std::size_t end = drawParticleRun(frame, index, front, puppetScene, error);
                if (end == index) return false;
                index = end - 1;
                continue;
            }
            const bool drawLayer = active(layer);
            if (!drawLayer && !layer.captureWhenHidden) continue;
            const bool saveCapture = layer.shaderCapture >= 0 && lastConsumer[layer.shaderCapture] != 0;
            if (!drawLayer && !saveCapture) continue;
            const int blend = mode(layer.blend);
            GLuint source = 0;
            EffectChain::Backdrop backdrop;
            EffectChain::TextureView capture;
            bool fullscreenCapture = false;
            const bool composition = liveshell_layers::compositionLayer(layer);
            const bool saveProcessed = saveCapture && liveshell_layers::capturesProcessedRaster(layer);
            const bool copyForDraw = liveshell_layers::drawsCopyBackground(layer);
            const bool copyForCapture = layer.copyBackground && saveCapture;
            const bool copiesBackdrop = std::any_of(layer.effects.begin(),layer.effects.end(),
                [](const auto& effect){return effect.shineCopyBackground;});
            if (layer.rasterText && !uploadTextRaster(frame,index,error)) return false;
            if (composition || copyForDraw || copyForCapture || copiesBackdrop) {
                const auto projection = liveshell_layers::captureProjection(layer,frame.authoredWidth,frame.authoredHeight);
                if (!liveshell_shine::valid(projection)) return reject(error,"Invalid GPU composition projection");
                backdrop.image = {compositeTextures_[front],width_,height_};
                backdrop.transform = projection;
                // The scene FBO's upper row is at high V. Source texture UV
                // and the portable projection both use row zero at the top.
                backdrop.transform.v = {-projection.v[0],-projection.v[1],1.-projection.v[2]};
                auto& storage = saveCapture && !saveProcessed ? layerCaptures_[layer.shaderCapture] : compositionCapture_;
                if (composition) {
                    const auto extent = liveshell_layers::compositionExtent(layer,width_,height_,
                        frame.authoredWidth,frame.authoredHeight);
                    const bool identity = liveshell_layers::identityProjection(projection);
                    if (!captureComposition(front,extent,backdrop.transform,identity,storage,error)) return false;
                    capture = storage;
                    fullscreenCapture = identity && extent[0] == width_ && extent[1] == height_;
                } else if (copyForDraw || copyForCapture) {
                    const auto extent = layer.rasterText ?
                        std::array<int,2>{textRasterTexture_.width,textRasterTexture_.height} : assetExtents_[layer.asset];
                    const GLuint overlay = layer.rasterText ? textRasterTexture_.texture : assets_[layer.asset];
                    if (!captureComposition(front,extent,backdrop.transform,false,storage,error,overlay)) return false;
                    if (copyForDraw) capture = storage;
                }
                // Named captures retain the base pass before effects draw to the scene.
                if (saveCapture && !saveProcessed) {
                    external.layers[layer.shaderCapture] = {storage.texture,storage.width,storage.height};
                    liveCaptures_[layer.shaderCapture] = true;
                }
            }
            if (!drawLayer && !saveProcessed) {
                glViewport(0, 0, width_, height_);
                continue;
            }
            if (liveshell_layers::solidLayer(layer)) {
                if (!fillSolidTexture(layer,capture,error)) return false;
            }
            if (layer.rasterText && !copyForDraw) {
                capture = textRasterTexture_;
                capture.hostPixels = textRaster_.pixels.data();
            }
            external.scene = {};
            external.projection.reset();
            if (std::any_of(layer.effects.begin(), layer.effects.end(), [](const auto& effect) {
                    return effect.shaderProgram >= 0;
                }))
                external.projection = liveshell_layers::layerProjection(layer,frame.authoredWidth,frame.authoredHeight);
            if (effects_.needs_shader_scene(layer)) {
                if (fullscreenCapture) external.scene = {capture.texture,capture.width,capture.height};
                else {
                    if (!captureComposition(front,{width_,height_},{},true,shaderSceneCapture_,error)) return false;
                    external.scene = {shaderSceneCapture_.texture,shaderSceneCapture_.width,shaderSceneCapture_.height};
                }
            }
            EffectChain::CaptureStage captureStage;
            if (saveProcessed) captureStage = [&](EffectChain::TextureView input) {
                const auto id = layer.shaderCapture;
                auto& storage = layerCaptures_[id];
                const liveshell_shine::BackdropTransform local{{1,0,0},{0,1,0}};
                if (!captureComposition(front,{input.width,input.height},local,false,storage,error,0,input.texture)) return false;
                external.layers[id] = {storage.texture,storage.width,storage.height};
                liveCaptures_[id] = true;
                return true;
            };
            if (!sourceTexture(layer, frame.effectTime, source, error, sourceTextureUs,
                               copiesBackdrop ? &backdrop : nullptr,capture.valid() ? &capture : nullptr,&external,
                               captureStage,!drawLayer)) return false;
            for (std::size_t id = 0; id < lastConsumer.size(); ++id)
                if (lastConsumer[id] == index + 1) {
                    liveCaptures_[id] = false;
                    external.layers[id] = {};
                }
            if (!drawLayer) {
                glViewport(0, 0, width_, height_);
                continue;
            }
            if (capture.valid() || copyForCapture || !layer.effects.empty()) {
                glViewport(0, 0, width_, height_);
                glBindVertexArray(vao_);
            }
            for (std::size_t pass = 0; pass < batches_.count(index); ++pass) {
                const auto& batch = batches_.batch(batches_.first(index) + pass);
                if (puppetScene || layer.particleRibbon || layer.planarMesh || layer.colorBlendMode || composeQuadDirectly(blend)) {
                    // Preserve all uncovered pixels, then sample the immutable
                    // source and prior RGBA8 directly while drawing this batch.
                    // No floating sample attachment or MRT is needed.
                    const int back = 1 - front;
                    glBindFramebuffer(GL_READ_FRAMEBUFFER, compositeFbos_[front]); glReadBuffer(GL_COLOR_ATTACHMENT0);
                    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, compositeFbos_[back]); glDrawBuffer(GL_COLOR_ATTACHMENT0);
                    glBlitFramebuffer(0, 0, width_, height_, 0, 0, width_, height_, GL_COLOR_BUFFER_BIT, GL_NEAREST);
                    glBindFramebuffer(GL_FRAMEBUFFER, compositeFbos_[back]); glDrawBuffer(GL_COLOR_ATTACHMENT0);
                    bindMeshBlend(front, puppetScene || layer.particleRibbon || layer.planarMesh);
                    drawMeshBlend(layer, source, batch.first, batch.count);
                    front = back;
                    continue;
                }
                clearLayerAttachments();
                glUseProgram(quadProgram_);
                glUniform2f(quadExtent_, GLfloat(width_), GLfloat(height_)); glUniform1i(quadSource_, 0);
                glUniform1i(quadPrecise_, preciseScene_ || !layer.effects.empty());
                bindTexture(0, source, linear_);
                glDrawArrays(GL_TRIANGLES, GLint(batch.first), GLsizei(batch.count));
                const int back = 1 - front;
                glBindFramebuffer(GL_FRAMEBUFFER, compositeFbos_[back]);
                glDrawBuffer(GL_COLOR_ATTACHMENT0);
                glUseProgram(compositeProgram_);
                glUniform2f(compositeExtent_, GLfloat(width_), GLfloat(height_));
                glUniform1i(compositePrevious_, 0); glUniform1i(compositeLayer_, 1); glUniform1i(compositeCoverage_, 2);
                setLayerColor(compositeColor_, layer);
                glUniform1i(compositeMode_, blend);
                bindTexture(0, compositeTextures_[front], nearest_);
                bindTexture(1, layerTexture_, nearest_); bindTexture(2, coverageTexture_, nearest_);
                glDrawArrays(GL_TRIANGLES, 0, 3);
                front = back;
            }
        }
        if (!glOkay(error, "draw and composite GPU scene")) return false;
        glBindFramebuffer(GL_READ_FRAMEBUFFER, compositeFbos_[front]); glReadBuffer(GL_COLOR_ATTACHMENT0);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, targetFramebuffer); glDrawBuffer(GL_COLOR_ATTACHMENT0);
        glBlitFramebuffer(0, 0, width_, height_, 0, 0, width_, height_, GL_COLOR_BUFFER_BIT, GL_NEAREST);
        if (!glOkay(error, "copy completed GPU scene")) return false;
        lastPath_ = puppetScene ? "mesh-composite" : "composite";
        return true;
    }

public:
    const char* last_path() const { return lastPath_; }
    unsigned last_gpu_effect_passes() const { return effects_.gpu_passes(); }
    unsigned last_cpu_effect_layers() const { return effects_.cpu_layers(); }
    std::size_t last_composition_batches() const { return batches_.size() + particleBatches_; }
    std::size_t last_mesh_pair_checks() const { return batches_.triangle_pair_checks(); }
    std::size_t last_particle_snapshot_pixels() const { return particleSnapshotPixels_; }
    std::size_t last_particle_draw_calls() const { return particleDrawCalls_; }

    bool cleanup() {
        if (closed_) return cleanup_ok_;
        std::string effect_error;
        const bool effect_cleaned = effects_.cleanup(effect_error);
        for (std::size_t i = 0; i < staticAssetCount_; ++i)
            if (assets_[i]) glDeleteTextures(1, &assets_[i]);
        for (const auto& slot : artworkSlots_)
            if (slot.texture) glDeleteTextures(1, &slot.texture);
        glDeleteTextures(2, compositeTextures_); glDeleteFramebuffers(2, compositeFbos_);
        if (compositionCapture_.texture) glDeleteTextures(1,&compositionCapture_.texture);
        if (shaderSceneCapture_.texture) glDeleteTextures(1,&shaderSceneCapture_.texture);
        if (particleSceneCapture_.texture) glDeleteTextures(1,&particleSceneCapture_.texture);
        solidTextures_.cleanup();
        if (textRasterTexture_.texture) glDeleteTextures(1,&textRasterTexture_.texture);
        for (const auto& capture : layerCaptures_) if (capture.texture) glDeleteTextures(1,&capture.texture);
        if (captureFbo_) glDeleteFramebuffers(1,&captureFbo_);
        if (captureProgram_) glDeleteProgram(captureProgram_);
        if (layerTexture_) glDeleteTextures(1, &layerTexture_);
        if (coverageTexture_) glDeleteTextures(1, &coverageTexture_);
        if (layerFbo_) glDeleteFramebuffers(1, &layerFbo_);
        if (vbo_) glDeleteBuffers(1, &vbo_);
        if (colorVbo_) glDeleteBuffers(1, &colorVbo_);
        if (particleTintVbo_) glDeleteBuffers(1, &particleTintVbo_);
        if (vao_) glDeleteVertexArrays(1, &vao_);
        if (particleVao_) glDeleteVertexArrays(1, &particleVao_);
        if (linear_) glDeleteSamplers(1, &linear_);
        if (nearest_) glDeleteSamplers(1, &nearest_);
        if (quadProgram_) glDeleteProgram(quadProgram_);
        if (directProgram_) glDeleteProgram(directProgram_);
        if (compositeProgram_) glDeleteProgram(compositeProgram_);
        if (meshProgram_) glDeleteProgram(meshProgram_);
        std::string error;
        const bool resources_cleaned = glOkay(error, "delete GPU scene resources");
        cleanup_ok_ = effect_cleaned && resources_cleaned;
        abandon_context(); return cleanup_ok_;
    }
    void abandon_context() {
        // The context owner has already reclaimed these GL objects, or cleanup
        // deleted them while current. Never make GL calls through stale names.
        assets_.clear();
        opaqueAssets_.clear();
        assetExtents_.clear();
        hostAssets_.clear();
        staticAssetCount_ = 0;
        artworkSlots_ = {};
        artworkIndices_ = liveshell_scene_artwork::no_indices;
        artworkDirty_ = false;
        vertices_.reset();
        batches_.reset();
        effects_.abandon_context();
        for (auto& x : compositeTextures_) x = 0;
        for (auto& x : compositeFbos_) x = 0;
        captureFbo_=captureProgram_=0;
        compositionCapture_={};shaderSceneCapture_={};particleSceneCapture_={};layerCaptures_={};
        solidTextures_.abandon_context();
        textRasterTexture_={};textRaster_.resize(0,0);
        captureExtent_=captureSource_=captureU_=captureV_=captureOverlay_=captureMerge_=-1;
        layerTexture_=coverageTexture_=layerFbo_=vao_=vbo_=linear_=nearest_=quadProgram_=directProgram_=compositeProgram_=meshProgram_=0;
        vboBytes_=0;
        colorVbo_=0; colorVboBytes_=0;
        particleVao_=particleTintVbo_=0;
        particleTints_.clear();
        ready_=false; closed_=true; width_=height_=layerWidth_=layerHeight_=0;
    }

private:
    static bool opaque(const liveshell_canvas::Canvas& image) {
        for (std::size_t at = 3; at < image.pixels.size(); at += 4)
            if (image.pixels[at] != 255) return false;
        return true;
    }

    struct ArtworkSlot {
        GLuint texture = 0;
        liveshell_canvas::Canvas image{0, 0};
        bool opaque = false;
    };

    bool updateArtwork(const liveshell_scene_artwork::Pair& artwork, std::string& error) {
        using namespace liveshell_scene_artwork;
        const Indices indices{
            assetIndex(artwork, Provider::Current, staticAssetCount_),
            assetIndex(artwork, Provider::Previous, staticAssetCount_)
        };
        artworkDirty_ = artworkDirty_ || indices != artworkIndices_;
        for (std::size_t i = 0; i < artwork.size(); ++i) {
            auto& slot = artworkSlots_[i];
            const auto& image = artwork[i];
            if (!image) {
                if (slot.texture) {
                    artworkDirty_ = true;
                    glDeleteTextures(1, &slot.texture);
                    slot = ArtworkSlot{};
                }
                continue;
            }
            if (slot.texture && slot.image.width == image->width && slot.image.height == image->height &&
                slot.image.pixels == image->pixels) continue;
            artworkDirty_ = true;
            unpack();
            glActiveTexture(GL_TEXTURE0);
            if (!slot.texture) glGenTextures(1, &slot.texture);
            if (!slot.texture) return reject(error, "GPU artwork texture allocation failed");
            glBindTexture(GL_TEXTURE_2D, slot.texture);
            textureParameters(GL_LINEAR);
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, image->width, image->height, 0,
                         GL_RGBA, GL_UNSIGNED_BYTE, image->pixels.data());
            if (!glOkay(error, "upload GPU scene artwork")) {
                glDeleteTextures(1, &slot.texture);
                slot = ArtworkSlot{};
                return false;
            }
            slot.image.width = image->width;
            slot.image.height = image->height;
            slot.image.pixels = image->pixels;
            slot.opaque = opaque(slot.image);
        }
        if (!artworkDirty_) return true;
        artworkIndices_ = indices;
        const auto assetCount = staticAssetCount_ + count(artwork);
        assets_.resize(assetCount);
        hostAssets_.resize(assetCount);
        assetExtents_.resize(assetCount);
        opaqueAssets_.resize(assetCount);
        for (std::size_t i = 0; i < artwork.size(); ++i) {
            if (indices[i] < 0) continue;
            const auto& slot = artworkSlots_[i];
            const auto index = std::size_t(indices[i]);
            assets_[index] = slot.texture;
            hostAssets_[index] = &slot.image;
            assetExtents_[index] = {slot.image.width, slot.image.height};
            opaqueAssets_[index] = slot.opaque;
        }
        effects_.update_assets(hostAssets_, staticAssetCount_);
        artworkDirty_ = false;
        return true;
    }

    struct PixelRect { int left, bottom, right, top; };

    static bool intersects(const PixelRect& a, const PixelRect& b) {
        return a.left < b.right && b.left < a.right && a.bottom < b.top && b.bottom < a.top;
    }

    static PixelRect enclosingRect(const PixelRect& a, const PixelRect& b) {
        return {std::min(a.left, b.left), std::min(a.bottom, b.bottom),
                std::max(a.right, b.right), std::max(a.top, b.top)};
    }

    static std::size_t rectPixels(const PixelRect& rect) {
        return std::size_t(rect.right - rect.left) * (rect.top - rect.bottom);
    }

    static bool sameParticleDrawState(const liveshell_layers::Layer& first, const liveshell_layers::Layer& next) {
        if (first.particleRefraction || next.particleRefraction || first.particleRibbon || next.particleRibbon ||
            first.asset != next.asset || first.nextFrameAsset != next.nextFrameAsset ||
            first.nextFrameWeight != next.nextFrameWeight || first.blend != next.blend ||
            first.colorBlendMode != next.colorBlendMode || first.particleOverbright != next.particleOverbright ||
            first.particleSoftness != next.particleSoftness ||
            first.particleSheet.has_value() != next.particleSheet.has_value()) return false;
        if (!first.particleSheet) return true;
        const auto& a = *first.particleSheet;
        const auto& b = *next.particleSheet;
        return a.first == b.first && a.next == b.next && a.extent == b.extent && a.repeat == b.repeat;
    }

    // Bounds use the same float vertices as the draw. Two pixels cover clip
    // space rounding at the viewport edges and the rasterizer's subpixel grid.
    PixelRect particleRect(std::size_t first) const {
        const auto* data = vertices_.data() + first * 4;
        double minX = data[0], maxX = data[0], minY = data[1], maxY = data[1];
        for (std::size_t vertex = 1; vertex < 6; ++vertex) {
            const double x = data[vertex * 4], y = data[vertex * 4 + 1];
            minX = std::min(minX, x); maxX = std::max(maxX, x);
            minY = std::min(minY, y); maxY = std::max(maxY, y);
        }
        const auto limit = [](double a, int extent) { return int(std::clamp(a, 0.0, double(extent))); };
        return {limit(std::floor(minX) - 2, width_), height_ - limit(std::ceil(maxY) + 2, height_),
                limit(std::ceil(maxX) + 2, width_), height_ - limit(std::floor(minY) - 2, height_)};
    }

    std::size_t drawParticleRun(const liveshell_layers::PreparedScene& frame, std::size_t index,
                                int front, bool round, std::string& error) {
        const bool refractive = frame.layers[index].particleRefraction.has_value();
        // LiveShell snapshots the preceding composition at each emitter boundary.
        // Overlap batches within the emitter keep using this same scene texture.
        if (refractive && !captureComposition(front, {width_, height_}, {}, true, particleSceneCapture_, error))
            return index;
        struct Sprite { PixelRect rect; std::size_t index, batch, wave; };
        constexpr auto batchLimit = liveshell_particle2d::max_particles;
        // Close a planning chunk at a source-order batch boundary. An open
        // batch may extend the chunk by at most batchLimit - 1 sprites.
        std::array<Sprite, 2 * batchLimit - 1> sprites;
        std::array<PixelRect, sprites.size()> batchAreas, waveAreas;
        std::size_t count = 0, batchStart = 0, lastBatch = 0;
        const auto drawBatch = [&](std::size_t start, std::size_t end, const PixelRect& area) {
            const int snapshot = 1 - front;
            glBindFramebuffer(GL_READ_FRAMEBUFFER, compositeFbos_[front]); glReadBuffer(GL_COLOR_ATTACHMENT0);
            glBindFramebuffer(GL_DRAW_FRAMEBUFFER, compositeFbos_[snapshot]); glDrawBuffer(GL_COLOR_ATTACHMENT0);
            glBlitFramebuffer(area.left, area.bottom, area.right, area.top, area.left, area.bottom,
                              area.right, area.top, GL_COLOR_BUFFER_BIT, GL_NEAREST);
            glBindFramebuffer(GL_FRAMEBUFFER, compositeFbos_[front]); glDrawBuffer(GL_COLOR_ATTACHMENT0);
            glEnable(GL_SCISSOR_TEST);
            glScissor(area.left, area.bottom, area.right - area.left, area.top - area.bottom);
            bindMeshBlend(snapshot, round);
            if (refractive) bindTexture(4, particleSceneCapture_.texture, nearest_);
            for (std::size_t i = start; i < end;) {
                const auto layerIndex = sprites[i].index;
                const auto& layer = frame.layers[layerIndex];
                const auto firstVertex = vertices_.first(layerIndex);
                std::size_t run = 1;
                bool sameTint = true;
                while (i + run < end) {
                    const auto next = sprites[i + run].index;
                    if (next != layerIndex + run || vertices_.first(next) != firstVertex + 6 * run ||
                        !sameParticleDrawState(layer, frame.layers[next])) break;
                    const auto& entry = frame.layers[next];
                    sameTint = sameTint && entry.color == layer.color && entry.alpha == layer.alpha;
                    ++run;
                }
                if (sameTint) {
                    drawMeshBlend(layer, assets_[layer.asset], firstVertex, 6 * run);
                } else {
                    drawDisjointSprites(frame, layerIndex, firstVertex, run);
                }
                ++particleDrawCalls_;
                i += run;
            }
            glDisable(GL_SCISSOR_TEST);
            ++particleBatches_;
            particleSnapshotPixels_ += rectPixels(area);
        };
        const auto flush = [&] {
            if (!count) return;
            std::size_t lastWave = 0;
            waveAreas[0] = sprites[0].rect;
            for (std::size_t i = 1; lastBatch && i < count; ++i) {
                auto& sprite = sprites[i];
                for (std::size_t j = i; j > 0;) {
                    const auto& prior = sprites[--j];
                    if (!intersects(sprite.rect, prior.rect)) continue;
                    sprite.wave = std::max(sprite.wave, prior.wave + 1);
                    if (sprite.wave > lastWave) break;
                }
                auto& wave = waveAreas[sprite.wave];
                wave = sprite.wave > lastWave ? sprite.rect : enclosingRect(wave, sprite.rect);
                lastWave = std::max(lastWave, sprite.wave);
            }

            // Only overlapping sprites carry dependencies. A sprite may move
            // ahead of a disjoint earlier sprite without changing either pixel result.
            // Keep the source-order plan when spreading a wave would add more
            // than one viewport of snapshot pixels across the entire chunk.
            const bool fewerWaves = lastWave < lastBatch;
            std::size_t wavePixels = 0, batchPixels = 0;
            if (fewerWaves) {
                for (std::size_t i = 0; i <= lastWave; ++i) wavePixels += rectPixels(waveAreas[i]);
                for (std::size_t i = 0; i <= lastBatch; ++i) batchPixels += rectPixels(batchAreas[i]);
            }
            const bool useWaves = fewerWaves && wavePixels <= batchPixels + std::size_t(width_) * height_;
            if (useWaves) {
                std::stable_sort(sprites.begin(), sprites.begin() + count,
                                 [](const Sprite& a, const Sprite& b) { return a.wave < b.wave; });
            }
            for (std::size_t start = 0; start < count;) {
                const auto group = useWaves ? sprites[start].wave : sprites[start].batch;
                std::size_t end = start + 1;
                while (end < count && group == (useWaves ? sprites[end].wave : sprites[end].batch)) ++end;
                drawBatch(start, end, useWaves ? waveAreas[group] : batchAreas[group]);
                start = end;
            }
            count = batchStart = lastBatch = 0;
        };
        do {
            if (!active(frame.layers[index])) continue;
            const auto rect = particleRect(vertices_.first(index));
            if (rect.left == rect.right || rect.bottom == rect.top) continue;
            const bool newBatch = count - batchStart == batchLimit ||
                std::any_of(sprites.begin() + batchStart, sprites.begin() + count,
                            [&](const Sprite& prior) { return intersects(rect, prior.rect); });
            if (newBatch && count >= batchLimit) flush();
            if (count && newBatch) {
                batchStart = count;
                ++lastBatch;
            }
            auto& batch = batchAreas[lastBatch];
            batch = count == batchStart ? rect : enclosingRect(batch, rect);
            sprites[count++] = {rect, index, lastBatch, 0};
        } while (++index < frame.layers.size() && frame.layers[index].particleSprite &&
                 !frame.layers[index].particleCaptureStart &&
                 frame.layers[index].particleRefraction.has_value() == refractive);
        flush();
        return index;
    }

    void drawDisjointSprites(const liveshell_layers::PreparedScene& frame, std::size_t firstLayer,
                             std::size_t firstVertex, std::size_t count) {
        constexpr std::size_t channels = 4, verticesPerSprite = 6;
        constexpr std::size_t tintStride = verticesPerSprite * channels;
        if (!particleTintsUploaded_) {
            particleTints_.resize(frame.layers.size() * tintStride);
            for (std::size_t i = 0; i < frame.layers.size(); ++i) {
                const auto& layer = frame.layers[i];
                if (!layer.particleSprite || !active(layer)) continue;
                const GLfloat tint[] = {GLfloat(layer.color[0]), GLfloat(layer.color[1]),
                                        GLfloat(layer.color[2]), GLfloat(layer.alpha)};
                for (std::size_t vertex = 0; vertex < verticesPerSprite; ++vertex)
                    std::copy_n(tint, channels, particleTints_.data() + i * tintStride + vertex * channels);
            }
            glBindBuffer(GL_ARRAY_BUFFER, particleTintVbo_);
            glBufferData(GL_ARRAY_BUFFER, GLsizeiptr(particleTints_.size() * sizeof(GLfloat)),
                         particleTints_.data(), GL_STREAM_DRAW);
            particleTintsUploaded_ = true;
        }

        glBindVertexArray(particleVao_);
        glBindBuffer(GL_ARRAY_BUFFER, vbo_);
        const auto offset = firstVertex * 4 * sizeof(GLfloat);
        glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(GLfloat), reinterpret_cast<void*>(offset));
        glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(GLfloat),
                              reinterpret_cast<void*>(offset + 2 * sizeof(GLfloat)));
        glBindBuffer(GL_ARRAY_BUFFER, particleTintVbo_);
        glVertexAttribPointer(2, 4, GL_FLOAT, GL_FALSE, 0,
                              reinterpret_cast<void*>(firstLayer * tintStride * sizeof(GLfloat)));

        const auto& layer = frame.layers[firstLayer];
        // The mesh shader already multiplies by vertex color for ribbons.
        // All six vertices of each sprite carry the same tint.
        bindMeshLayer(layer, assets_[layer.asset], true);
        glUniform4f(meshColor_, 1, 1, 1, 1);
        glDrawArrays(GL_TRIANGLES, 0, GLsizei(verticesPerSprite * count));
        glBindVertexArray(vao_);
    }

    void bindMeshBlend(int previous, bool round) const {
        glUseProgram(meshProgram_);
        glUniform2f(meshExtent_, GLfloat(width_), GLfloat(height_));
        glUniform1i(meshSource_, 0); glUniform1i(meshPrevious_, 1); glUniform1i(meshNextFrame_, 2);
        glUniform1i(meshNormal_, 3); glUniform1i(meshScene_, 4);
        // Mesh scenes explicitly round to preserve their primitive ordering semantics.
        glUniform1i(meshRound_, round);
        bindTexture(1, compositeTextures_[previous], nearest_);
    }

    static void setLayerColor(GLint uniform, const liveshell_layers::Layer& layer) {
        // The solid source already contains the live layer color and alpha.
        if (liveshell_layers::solidLayer(layer)) glUniform4f(uniform, 1, 1, 1, 1);
        else glUniform4f(uniform, GLfloat(layer.color[0]), GLfloat(layer.color[1]),
                         GLfloat(layer.color[2]), GLfloat(layer.alpha));
    }

    void bindMeshLayer(const liveshell_layers::Layer& layer, GLuint source, bool useVertexTint = false) const {
        glUniform1f(meshFrameWeight_, GLfloat(layer.nextFrameWeight));
        glUniform1i(meshSheetMode_, layer.particleSheet ? (layer.particleSheet->repeat ? 2 : 1) : 0);
        if (layer.particleSheet) {
            const auto& sheet = *layer.particleSheet;
            glUniform4f(meshSheetOrigins_, GLfloat(sheet.first[0]), GLfloat(sheet.first[1]),
                       GLfloat(sheet.next[0]), GLfloat(sheet.next[1]));
            glUniform2f(meshSheetExtent_, GLfloat(sheet.extent[0]), GLfloat(sheet.extent[1]));
        }
        glUniform1f(meshParticleGain_, GLfloat(layer.particleOverbright));
        // Zero is a valid authored softness. A negative uniform disables the transform.
        glUniform1f(meshParticleSoftness_, GLfloat(layer.particleSoftness.value_or(-1.)));
        glUniform1i(meshRibbon_, layer.particleRibbon || useVertexTint);
        glUniform1i(meshRibbonRepeat_, layer.particleRibbonRepeat);
        glUniform1i(meshRefraction_, layer.particleRefraction.has_value());
        if (layer.particleRefraction) {
            const double angle = std::remainder(layer.angle, 360.) * (liveshell_layers::detail::pi / 180.);
            const double c = std::cos(angle), s = std::sin(angle);
            // The capture helper flips the scene framebuffer into top-down rows.
            if (layer.particleQuadBasis) {
                const auto tangents = liveshell_layers::projectedRefractionTangents(layer, c, s);
                glUniform4f(meshRefractionBasis_, GLfloat(tangents[0]), GLfloat(tangents[1]),
                           GLfloat(tangents[2]), GLfloat(tangents[3]));
            } else {
                const double sx = std::copysign(1., layer.scaleX), sy = std::copysign(1., layer.scaleY);
                glUniform4f(meshRefractionBasis_, GLfloat(c * sx), GLfloat(s * sx), GLfloat(-s * sy), GLfloat(c * sy));
            }
            glUniform1f(meshRefractionStrength_,
                        GLfloat(layer.particleRefraction->amount * std::clamp(layer.alpha, 0., 1.)));
            if (layer.particleRefraction->normalAsset >= 0)
                bindTexture(3, assets_[layer.particleRefraction->normalAsset], nearest_);
        }
        glUniform1i(meshMode_, mode(layer.blend));
        glUniform1i(meshColorBlend_, layer.colorBlendMode);
        bindTexture(0, source, nearest_);
        if (layer.nextFrameAsset >= 0) bindTexture(2, assets_[layer.nextFrameAsset], nearest_);
    }

    void drawMeshBlend(const liveshell_layers::Layer& layer, GLuint source, std::size_t first, std::size_t count) const {
        bindMeshLayer(layer, source);
        setLayerColor(meshColor_, layer);
        if (layer.particleRibbon) glEnableVertexAttribArray(2);
        glDrawArrays(GL_TRIANGLES, GLint(first), GLsizei(count));
        if (layer.particleRibbon) glDisableVertexAttribArray(2);
    }

    static bool active(const liveshell_layers::Layer& layer) {
        return layer.visible && !(layer.alpha <= 0 && liveshell_layers::skipZeroLayerAlpha(layer)) &&
            std::abs(layer.scaleX) >= 1e-12 && std::abs(layer.scaleY) >= 1e-12;
    }
    bool composeQuadDirectly(int blend) const {
        return preciseScene_ && (blend == 0 || blend == 2);
    }
    bool opaqueDirect(const liveshell_layers::PreparedScene& frame) const {
        if (frame.clearcolor[3] < 1) return false;
        // Fixed-function blend rounding accumulates across puppet/quad layers.
        // Shader composition keeps the same RGBA8 boundary as the CPU oracle.
        for (const auto& layer : frame.layers) if (VertexStream::usesMesh(layer)) return false;
        for (const auto& layer : frame.layers) {
            if (layer.particleRefraction) return false;
            if (!active(layer)) continue;
            if (layer.particleSprite || layer.rasterText || liveshell_layers::solidLayer(layer)) return false;
            const int blend = mode(layer.blend);
            // Only opaque replacement is safe here. Fixed-function rounding
            // accumulates across faint source-over and additive layers, even
            // when each effect pass has already produced the correct bytes.
            // Keep their per-layer RGBA8 boundary in the canonical shader path.
            if (layer.colorBlendMode || layer.nextFrameAsset >= 0 || (blend != 0 && blend != 1) || layer.alpha < 1 ||
                liveshell_layers::drawsCopyBackground(layer) || liveshell_layers::compositionLayer(layer) ||
                !opaqueAssets_[std::size_t(layer.asset)] || !layer.effects.empty()) return false;
        }
        return true;
    }
    bool sourceTexture(const liveshell_layers::Layer& layer, double time, GLuint& texture, std::string& error,
                       std::int64_t* elapsed, const EffectChain::Backdrop* backdrop = nullptr,
                       const EffectChain::TextureView* capture = nullptr,
                       const EffectChain::ExternalTextures* external = nullptr,
                       const EffectChain::CaptureStage& captureStage = {}, bool captureOnly = false) {
        if (!elapsed || *elapsed < 0)
            return effects_.render(layer,time,assets_,hostAssets_,texture,error,backdrop,capture,external,captureStage,captureOnly);
        const auto start = liveshell_frame::monotonic_us();
        const bool ready = effects_.render(layer,time,assets_,hostAssets_,texture,error,backdrop,capture,external,captureStage,captureOnly);
        const auto end = liveshell_frame::monotonic_us();
        if (start && end >= start) *elapsed += static_cast<std::int64_t>(end - start);
        else *elapsed = -1;
        return ready;
    }
    bool fillSolidTexture(const liveshell_layers::Layer& layer, EffectChain::TextureView& view, std::string& error) {
        const auto extent = liveshell_layers::solidExtent(layer);
        const auto* names = solidTextures_.acquire(extent[0],extent[1],error);
        if (!names) return false;
        view = {names->front(),extent[0],extent[1]};
        if (!captureFbo_) glGenFramebuffers(1, &captureFbo_);
        if (!captureFbo_) return reject(error,"Could not allocate GPU solid source framebuffer");
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER,captureFbo_);
        glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,view.texture,0);
        glDrawBuffer(GL_COLOR_ATTACHMENT0);
        if (glCheckFramebufferStatus(GL_DRAW_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
            return reject(error,"Incomplete GPU solid source");
        // Apply the portable byte rounding before GL converts to RGBA8.
        const auto normalizedByte = [](double value) {
            return GLfloat(liveshell_canvas::byte(liveshell_layers::detail::clamp(value)*255.)) / 255.f;
        };
        const GLfloat color[] = {normalizedByte(layer.color[0]), normalizedByte(layer.color[1]),
                                 normalizedByte(layer.color[2]), normalizedByte(layer.alpha)};
        glClearBufferfv(GL_COLOR,0,color);
        return glOkay(error,"fill GPU solid source");
    }
    bool uploadTextRaster(const liveshell_layers::PreparedScene& frame,std::size_t index,std::string& error) {
        const auto& layer = frame.layers[index];
        const auto extent = liveshell_layers::textRasterExtent(layer,frame.outputWidth,frame.outputHeight,
            frame.authoredWidth,frame.authoredHeight);
        if ((textRaster_.width != extent[0] || textRaster_.height != extent[1]) &&
            !textRaster_.resize(extent[0],extent[1])) return reject(error,"Invalid GPU text raster extent");
        if (!liveshell_layers::rasterTextPixels(textRaster_,*hostAssets_[layer.asset],frame.geometry[index],error)) return false;

        auto& view = textRasterTexture_;
        if (!view.texture) glGenTextures(1,&view.texture);
        if (!view.texture) return reject(error,"Could not allocate GPU text raster texture");
        unpack(); glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D,view.texture);
        if (view.width != extent[0] || view.height != extent[1]) {
            textureParameters(GL_LINEAR);
            glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,extent[0],extent[1],0,GL_RGBA,GL_UNSIGNED_BYTE,textRaster_.pixels.data());
        } else {
            glTexSubImage2D(GL_TEXTURE_2D,0,0,0,extent[0],extent[1],GL_RGBA,GL_UNSIGNED_BYTE,textRaster_.pixels.data());
        }
        if (!glOkay(error,"upload GPU text raster")) return false;
        view.width=extent[0];view.height=extent[1];
        return true;
    }
    bool captureComposition(int front,const std::array<int,2>& extent,
                            const liveshell_shine::BackdropTransform& transform,bool identity,
                            EffectChain::TextureView& captured,std::string& error,GLuint overlay=0,GLuint localSource=0) {
        if (!captured.texture) glGenTextures(1,&captured.texture);
        if (!captureFbo_) glGenFramebuffers(1,&captureFbo_);
        if (!captured.texture || !captureFbo_) return reject(error,"Could not allocate GPU composition capture");
        if (extent[0]!=captured.width || extent[1]!=captured.height) {
            const auto bytes = [](const auto& t) { return std::size_t(t.width)*t.height*4; };
            std::size_t used = bytes(compositionCapture_) + bytes(shaderSceneCapture_) + bytes(particleSceneCapture_);
            for (const auto& target : layerCaptures_) used += bytes(target);
            used -= bytes(captured);
            const std::size_t required = std::size_t(extent[0])*extent[1]*4;
            constexpr std::size_t limit = 64u<<20;
            // Keep reusable allocations until they compete with a current capture.
            for (std::size_t id = 0; used + required > limit && id < layerCaptures_.size(); ++id) {
                auto& candidate = layerCaptures_[id];
                if (liveCaptures_[id] || &candidate == &captured || !candidate.texture) continue;
                used -= bytes(candidate);
                glDeleteTextures(1, &candidate.texture);
                candidate = {};
            }
            if (used + required > limit)
                return reject(error,"GPU composition capture byte budget");
            glActiveTexture(GL_TEXTURE0);glBindTexture(GL_TEXTURE_2D,captured.texture);
            glBindBuffer(GL_PIXEL_UNPACK_BUFFER,0);
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
            glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,extent[0],extent[1],0,GL_RGBA,GL_UNSIGNED_BYTE,nullptr);
            if (!glOkay(error,"allocate GPU composition capture")) return false;
            captured.width=extent[0];captured.height=extent[1];
        }
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER,captureFbo_);
        glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,captured.texture,0);
        glDrawBuffer(GL_COLOR_ATTACHMENT0);
        if (glCheckFramebufferStatus(GL_DRAW_FRAMEBUFFER)!=GL_FRAMEBUFFER_COMPLETE)
            return reject(error,"Incomplete GPU composition capture");
        if (!localSource && !overlay && identity && captured.width==width_ && captured.height==height_) {
            glBindFramebuffer(GL_READ_FRAMEBUFFER,compositeFbos_[front]);glReadBuffer(GL_COLOR_ATTACHMENT0);
            glBlitFramebuffer(0,height_,width_,0,0,0,captured.width,captured.height,GL_COLOR_BUFFER_BIT,GL_NEAREST);
        } else {
            if (!captureProgram_) {
                if (!program(captureProgram_,screenVertex(),captureFragment(),error)) return false;
                captureExtent_=glGetUniformLocation(captureProgram_,"extent");
                captureSource_=glGetUniformLocation(captureProgram_,"previousImage");
                captureU_=glGetUniformLocation(captureProgram_,"mapU");
                captureV_=glGetUniformLocation(captureProgram_,"mapV");
                captureOverlay_=glGetUniformLocation(captureProgram_,"overlayImage");
                captureMerge_=glGetUniformLocation(captureProgram_,"mergeOverlay");
                if (captureExtent_<0 || captureSource_<0 || captureU_<0 || captureV_<0 ||
                    captureOverlay_<0 || captureMerge_<0)
                    return reject(error,"Missing GPU capture uniforms");
            }
            glViewport(0,0,captured.width,captured.height);
            glUseProgram(captureProgram_);glBindVertexArray(vao_);
            glUniform2f(captureExtent_,GLfloat(captured.width),GLfloat(captured.height));
            glUniform1i(captureSource_,0);
            glUniform1i(captureOverlay_,1);
            glUniform1i(captureMerge_,overlay!=0);
            glUniform3f(captureU_,GLfloat(transform.u[0]),GLfloat(transform.u[1]),GLfloat(transform.u[2]));
            glUniform3f(captureV_,GLfloat(transform.v[0]),GLfloat(transform.v[1]),GLfloat(transform.v[2]));
            bindTexture(0,localSource ? localSource : compositeTextures_[front],localSource ? nearest_ : linear_);
            bindTexture(1,overlay,nearest_);
            glActiveTexture(GL_TEXTURE0);
            glDrawArrays(GL_TRIANGLES,0,3);
        }
        if (!glOkay(error,"capture composed GPU layers")) return false;
        return true;
    }
    bool uploadVertices(const liveshell_layers::PreparedScene& frame, std::string& error) {
        // One upload preserves all original indexed primitive/layer ordering.
        // Do not overwrite the shared buffer between draws within a frame.
        if (!vertices_.prepare(frame, error, &assetExtents_) || !batches_.prepare(frame, vertices_, error)) return false;
        glBindBuffer(GL_ARRAY_BUFFER, vbo_);
        const std::size_t vertexBytes = vertices_.float_count() * sizeof(float);
        if (vertexBytes > vboBytes_) {
            // Keep room for subsequent particle births without reserving
            // the largest possible scene when a wallpaper starts.
            const auto capacity = std::max(vertexBytes, std::min(VertexStream::MaxBytes, 2 * vboBytes_));
            glBufferData(GL_ARRAY_BUFFER, GLsizeiptr(capacity), nullptr, GL_STREAM_DRAW);
            if (!glOkay(error, "grow GPU scene vertex buffer")) return false;
            vboBytes_ = capacity;
        }
        if (vertexBytes)
            glBufferSubData(GL_ARRAY_BUFFER, 0, GLsizeiptr(vertexBytes), vertices_.data());
        if (vertices_.color_float_count()) {
            if (!colorVbo_) glGenBuffers(1, &colorVbo_);
            glBindVertexArray(vao_);
            glBindBuffer(GL_ARRAY_BUFFER, colorVbo_);
            const std::size_t bytes = vertices_.color_float_count() * sizeof(float);
            if (bytes > colorVboBytes_) {
                glBufferData(GL_ARRAY_BUFFER, GLsizeiptr(bytes), vertices_.color_data(), GL_STREAM_DRAW);
                colorVboBytes_ = bytes;
            } else {
                glBufferSubData(GL_ARRAY_BUFFER, 0, GLsizeiptr(bytes), vertices_.color_data());
            }
            glVertexAttribPointer(2, 4, GL_FLOAT, GL_FALSE, 0, nullptr);
        }
        return true;
    }
    void clearLayerAttachments() {
        glBindFramebuffer(GL_FRAMEBUFFER, layerFbo_);
        const GLfloat zero[4]{};
        // Some backends only accelerate a clear with a single color buffer.
        // glClearBuffer's index is the draw-buffer slot, not attachment number.
        glDrawBuffer(GL_COLOR_ATTACHMENT0); glClearBufferfv(GL_COLOR, 0, zero);
        glDrawBuffer(GL_COLOR_ATTACHMENT1); glClearBufferfv(GL_COLOR, 0, zero);
        const GLenum buffers[]{GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1};
        glDrawBuffers(2, buffers);
    }
    bool drawOpaque(const liveshell_layers::PreparedScene& frame, GLuint target, std::string& error,
                    std::int64_t* sourceTextureUs) {
        glBindFramebuffer(GL_FRAMEBUFFER, target);
        glDrawBuffer(GL_COLOR_ATTACHMENT0);
        if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
            return reject(error, "Incomplete GPU target framebuffer");
        if (!glOkay(error, "prepare opaque GPU scene")) return false;
        GLfloat clear[4];
        for (int i = 0; i < 4; ++i) clear[i] = GLfloat(liveshell_layers::detail::clamp(frame.clearcolor[i]));
        glClearBufferfv(GL_COLOR, 0, clear);
        glUseProgram(directProgram_);
        glUniform2f(directExtent_, GLfloat(frame.outputWidth), GLfloat(frame.outputHeight));
        glUniform1i(directSource_, 0);
        glBlendEquationSeparate(GL_FUNC_ADD, GL_FUNC_ADD);
        for (std::size_t index = 0; index < frame.layers.size(); ++index) {
            const auto& layer = frame.layers[index];
            if (!active(layer)) continue;
            GLuint sourceTextureName = 0;
            if (!sourceTexture(layer, frame.effectTime, sourceTextureName, error, sourceTextureUs)) return false;
            if (!layer.effects.empty()) {
                glBindFramebuffer(GL_FRAMEBUFFER, target);
                glDrawBuffer(GL_COLOR_ATTACHMENT0);
                glViewport(0, 0, frame.outputWidth, frame.outputHeight);
                glBindVertexArray(vao_);
                glUseProgram(directProgram_);
                glUniform2f(directExtent_, GLfloat(frame.outputWidth), GLfloat(frame.outputHeight));
                glUniform1i(directSource_, 0);
            }
            const int blend = mode(layer.blend);
            if (blend == 1) glDisable(GL_BLEND);
            else {
                glEnable(GL_BLEND);
                const GLenum source = blend == 3 ? GL_DST_COLOR : GL_ONE;
                const GLenum destination = blend == 2 ? GL_ONE :
                    (blend == 4 ? GL_ONE_MINUS_SRC_COLOR : GL_ONE_MINUS_SRC_ALPHA);
                glBlendFuncSeparate(source, destination, GL_ONE,
                                    blend == 2 ? GL_ONE : GL_ONE_MINUS_SRC_ALPHA);
            }
            setLayerColor(directColor_, layer);
            glUniform1i(directPrecise_, preciseScene_ || !layer.effects.empty());
            bindTexture(0, sourceTextureName, linear_);
            glDrawArrays(GL_TRIANGLES, GLint(vertices_.first(index)), GLsizei(vertices_.count(index)));
        }
        glDisable(GL_BLEND);
        if (!glOkay(error, "draw opaque GPU quads")) return false;
        lastPath_ = "direct-opaque";
        return true;
    }
    static bool reject(std::string& error, const char* text) { error=text; return false; }
    static int mode(const std::string& blend) {
        if(blend=="source-over")return 0;
        if(blend=="copy")return 1;
        if(blend=="lighter")return 2;
        if(blend=="multiply")return 3;
        if(blend=="screen")return 4;
        if(blend=="source-in")return 5;
        if(blend=="destination-in")return 6;
        if(blend=="destination-out")return 7;
        return -1;
    }
    static bool glOkay(std::string& error, const char* where) {
        GLenum first = GL_NO_ERROR;
        for (GLenum next; (next=glGetError())!=GL_NO_ERROR;) if(first==GL_NO_ERROR)first=next;
        if(first==GL_NO_ERROR)return true;
        char text[160]; std::snprintf(text,sizeof(text),"%s: GL error 0x%x",where,first);error=text;return false;
    }
    static bool shader(GLuint& object, GLenum type, const char* source, std::string& error) {
        object=glCreateShader(type); if(!object)return reject(error,"Create scene shader failed");
        glShaderSource(object,1,&source,nullptr); glCompileShader(object);
        GLint compiled=0;glGetShaderiv(object,GL_COMPILE_STATUS,&compiled);
        if(!compiled){char log[2048]{};glGetShaderInfoLog(object,sizeof(log)-1,nullptr,log);error="Scene shader compile: ";error+=log;return false;}
        return glOkay(error,"compile GPU scene shader");
    }
    static bool program(GLuint& object, const char* vertex, const char* fragment, std::string& error) {
        GLuint vs=0,fs=0;
        bool okay=shader(vs,GL_VERTEX_SHADER,vertex,error)&&shader(fs,GL_FRAGMENT_SHADER,fragment,error);
        if(okay){object=glCreateProgram();if(!object)okay=reject(error,"Create scene program failed");}
        if(okay){glAttachShader(object,vs);glAttachShader(object,fs);glLinkProgram(object);GLint linked=0;glGetProgramiv(object,GL_LINK_STATUS,&linked);
            if(!linked){char log[2048]{};glGetProgramInfoLog(object,sizeof(log)-1,nullptr,log);error="Scene program link: ";error+=log;okay=false;}}
        if(vs)glDeleteShader(vs);
        if(fs)glDeleteShader(fs);
        return okay&&glOkay(error,"link GPU scene program");
    }
    static void unpack() {
        glBindBuffer(GL_PIXEL_UNPACK_BUFFER,0);glPixelStorei(GL_UNPACK_ALIGNMENT,1);
        glPixelStorei(GL_UNPACK_ROW_LENGTH,0);glPixelStorei(GL_UNPACK_SKIP_ROWS,0);glPixelStorei(GL_UNPACK_SKIP_PIXELS,0);
    }
    static void textureParameters(GLint filter) {
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,filter);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,filter);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
    }
    static void bindTexture(unsigned unit,GLuint texture,GLuint sampler) {
        glActiveTexture(GL_TEXTURE0+unit);glBindTexture(GL_TEXTURE_2D,texture);glBindSampler(unit,sampler);
    }
    bool resize(int width,int height,bool needsLayer,std::string& error) {
        if(width==width_&&height==height_&&(!needsLayer||(width==layerWidth_&&height==layerHeight_)))return true;
        width_=height_=0;
        if(needsLayer)layerWidth_=layerHeight_=0;
        unpack();glActiveTexture(GL_TEXTURE0);
        for(int i=0;i<2;++i){glBindTexture(GL_TEXTURE_2D,compositeTextures_[i]);textureParameters(GL_NEAREST);
            glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,width,height,0,GL_RGBA,GL_UNSIGNED_BYTE,nullptr);
            glBindFramebuffer(GL_FRAMEBUFFER,compositeFbos_[i]);glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,compositeTextures_[i],0);
            glDrawBuffer(GL_COLOR_ATTACHMENT0);if(glCheckFramebufferStatus(GL_FRAMEBUFFER)!=GL_FRAMEBUFFER_COMPLETE)return reject(error,"Incomplete GPU composite framebuffer");}
        if(needsLayer){
            glBindTexture(GL_TEXTURE_2D,layerTexture_);textureParameters(GL_NEAREST);
            // Preserve sub-half-float alpha through straight-RGBA composition.
            // One layer target is bounded to 64 MiB at the existing 2048-square cap.
            glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA32F,width,height,0,GL_RGBA,GL_FLOAT,nullptr);
            glBindTexture(GL_TEXTURE_2D,coverageTexture_);textureParameters(GL_NEAREST);
            glTexImage2D(GL_TEXTURE_2D,0,GL_R8,width,height,0,GL_RED,GL_UNSIGNED_BYTE,nullptr);
            glBindFramebuffer(GL_FRAMEBUFFER,layerFbo_);
            glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,layerTexture_,0);
            glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT1,GL_TEXTURE_2D,coverageTexture_,0);
            const GLenum buffers[]{GL_COLOR_ATTACHMENT0,GL_COLOR_ATTACHMENT1};glDrawBuffers(2,buffers);
            if(glCheckFramebufferStatus(GL_FRAMEBUFFER)!=GL_FRAMEBUFFER_COMPLETE)return reject(error,"Incomplete GPU layer framebuffer");
        }
        if(!glOkay(error,"resize GPU scene framebuffers"))return false;
        width_=width;height_=height;
        if(needsLayer){layerWidth_=width;layerHeight_=height;}
        return true;
    }
    static const char* quadVertex() { return
        "#version 330 core\nlayout(location=0)in vec2 position;layout(location=1)in vec2 uv;uniform vec2 extent;out vec2 texcoord;"
        "void main(){gl_Position=vec4(position.x/extent.x*2.-1.,1.-position.y/extent.y*2.,0.,1.);texcoord=uv;}\n"; }
    static const char* meshVertex() { return
        "#version 330 core\nlayout(location=0)in vec2 position;layout(location=1)in vec2 uv;"
        "layout(location=2)in vec4 vertexColor;uniform vec2 extent;out vec2 texcoord;out vec4 ribbonColor;"
        "void main(){gl_Position=vec4(position.x/extent.x*2.-1.,1.-position.y/extent.y*2.,0.,1.);"
        "texcoord=uv;ribbonColor=vertexColor;}\n"; }
    static const char* quadFragment() { return
        "#version 330 core\nin vec2 texcoord;uniform sampler2D sourceImage;uniform bool preciseSampling;layout(location=0)out vec4 pixel;layout(location=1)out float coverage;"
        "vec4 sampleSource(){ivec2 n=textureSize(sourceImage,0);vec2 p=clamp(texcoord,0.,1.)*vec2(n)-.5;ivec2 a=ivec2(floor(p));vec2 f=fract(p);"
        "return mix(mix(texelFetch(sourceImage,clamp(a,ivec2(0),n-1),0),texelFetch(sourceImage,clamp(a+ivec2(1,0),ivec2(0),n-1),0),f.x),"
        "mix(texelFetch(sourceImage,clamp(a+ivec2(0,1),ivec2(0),n-1),0),texelFetch(sourceImage,clamp(a+ivec2(1),ivec2(0),n-1),0),f.x),f.y);}"
        "void main(){pixel=preciseSampling?sampleSource():texture(sourceImage,texcoord);coverage=1.;}\n"; }
    static const char* directFragment() { return
        "#version 330 core\nin vec2 texcoord;uniform sampler2D sourceImage;uniform bool preciseSampling;uniform vec4 layerColor;layout(location=0)out vec4 pixel;"
        "vec4 sampleSource(){ivec2 n=textureSize(sourceImage,0);vec2 p=clamp(texcoord,0.,1.)*vec2(n)-.5;ivec2 a=ivec2(floor(p));vec2 f=fract(p);"
        "return mix(mix(texelFetch(sourceImage,clamp(a,ivec2(0),n-1),0),texelFetch(sourceImage,clamp(a+ivec2(1,0),ivec2(0),n-1),0),f.x),"
        "mix(texelFetch(sourceImage,clamp(a+ivec2(0,1),ivec2(0),n-1),0),texelFetch(sourceImage,clamp(a+ivec2(1),ivec2(0),n-1),0),f.x),f.y);}"
        "void main(){vec4 s=preciseSampling?sampleSource():texture(sourceImage,texcoord);vec3 source=clamp(s.rgb*layerColor.rgb,0.,1.);"
        "float sa=clamp(s.a*layerColor.a,0.,1.);pixel=vec4(source*sa,sa);}\n"; }
    static std::string meshFragment() { return
        std::string("#version 330 core\nin vec2 texcoord;in vec4 ribbonColor;uniform sampler2D sourceImage,previousImage,nextFrameImage,particleNormal,particleScene;"
        "uniform vec4 layerColor,particleRefractionBasis;uniform vec2 extent;uniform float nextFrameWeight,particleGain,particleRefractionStrength;"
        "uniform float particleSoftness;"
        "uniform int blendMode,colorBlendMode,particleSheetMode;uniform vec4 particleSheetOrigins;uniform vec2 particleSheetExtent;"
        "uniform bool roundToByte,particleRefraction,particleRibbon,particleRibbonRepeat;out vec4 pixel;\n")+colorBlendFunctions+
        "vec4 sampleImage(sampler2D image,vec2 uv){ivec2 n=textureSize(image,0);vec2 p=clamp(uv,0.,1.)*vec2(n)-.5;ivec2 a=ivec2(floor(p));vec2 f=fract(p);"
        "return mix(mix(texelFetch(image,clamp(a,ivec2(0),n-1),0),texelFetch(image,clamp(a+ivec2(1,0),ivec2(0),n-1),0),f.x),"
        "mix(texelFetch(image,clamp(a+ivec2(0,1),ivec2(0),n-1),0),texelFetch(image,clamp(a+ivec2(1),ivec2(0),n-1),0),f.x),f.y);}"
        "vec4 sampleParticleFrame(sampler2D image,vec2 origin){"
        "if(particleSheetMode==0)return sampleImage(image,texcoord);"
        "vec2 uv=origin+texcoord*particleSheetExtent;"
        "if(particleSheetMode==1)return sampleImage(image,uv);"
        "ivec2 n=textureSize(image,0);vec2 p=fract(uv)*vec2(n)-.5;"
        "ivec2 a=ivec2(floor(p)),lo=(a+n)%n,hi=(a+1)%n;vec2 f=fract(p);"
        "return mix(mix(texelFetch(image,lo,0),texelFetch(image,ivec2(hi.x,lo.y),0),f.x),"
        "mix(texelFetch(image,ivec2(lo.x,hi.y),0),texelFetch(image,hi,0),f.x),f.y);}"
        "vec4 sampleRibbon(){ivec2 n=textureSize(sourceImage,0);"
        "vec2 p=vec2(clamp(texcoord.x,0.,1.),fract(texcoord.y))*vec2(n)-.5;ivec2 a=ivec2(floor(p));vec2 f=fract(p);"
        "int x0=clamp(a.x,0,n.x-1),x1=clamp(a.x+1,0,n.x-1),y0=(a.y+n.y)%n.y,y1=(a.y+1)%n.y;"
        "return mix(mix(texelFetch(sourceImage,ivec2(x0,y0),0),texelFetch(sourceImage,ivec2(x1,y0),0),f.x),"
        "mix(texelFetch(sourceImage,ivec2(x0,y1),0),texelFetch(sourceImage,ivec2(x1,y1),0),f.x),f.y);}"
        "void main(){vec4 d=texelFetch(previousImage,ivec2(gl_FragCoord.xy),0);"
        "vec4 s=particleRibbonRepeat?sampleRibbon():sampleParticleFrame(sourceImage,particleSheetOrigins.xy);"
        "vec4 tint=layerColor*(particleRibbon?ribbonColor:vec4(1.));"
        "if(nextFrameWeight>0.)s=mix(s,sampleParticleFrame(nextFrameImage,particleSheetOrigins.zw),nextFrameWeight);"
        "if(particleSoftness>=0.){float spread=0.4*particleSoftness;s=vec4(smoothstep(0.4-spread,0.5+spread,s.r));}"
        "float sa=clamp(s.a*tint.a,0.,1.);"
        "if(particleRefraction){vec2 offset=vec2(0.);"
        "if(particleRefractionStrength!=0.){vec4 normal=sampleImage(particleNormal,texcoord);vec2 xy=normal.ag*2.-1.;"
        "offset=vec2(dot(particleRefractionBasis.xy,xy),dot(particleRefractionBasis.zw,xy))*(normal.r*particleRefractionStrength);}"
        "vec2 sceneUV=vec2(gl_FragCoord.x,extent.y-gl_FragCoord.y)/extent;"
        "s.rgb*=sampleImage(particleScene,sceneUV+offset).rgb;}"
        "vec3 source=clamp(s.rgb*tint.rgb,0.,1.)*particleGain;"
        "if(colorBlendMode!=0){vec3 rgb=applyTexturedColorBlend(colorBlendMode,d.rgb,source,sa);"
        "pixel=vec4(floor(clamp(rgb,0.,1.)*255.+.5)/255.,d.a);return;}"
        "float fd=blendMode==2?1.:1.-sa;float a=min(1.,sa+d.a*fd);"
        "pixel=vec4(a>0.?(source*sa+d.rgb*d.a*fd)/a:vec3(0.),a);if(roundToByte)pixel=floor(clamp(pixel,0.,1.)*255.+.5)/255.;}\n"; }
    static const char* screenVertex() { return
        "#version 330 core\nvoid main(){vec2 p=vec2((gl_VertexID<<1)&2,gl_VertexID&2);gl_Position=vec4(p*2.-1.,0.,1.);}\n"; }
    static const char* captureFragment() { return
        "#version 330 core\nuniform sampler2D previousImage,overlayImage;uniform bool mergeOverlay;"
        "uniform vec2 extent;uniform vec3 mapU,mapV;out vec4 pixel;"
        "vec4 byteRound(vec4 c){return floor(clamp(c,0.,1.)*255.+.5)/255.;}"
        "vec4 samplePrevious(vec2 uv){ivec2 n=textureSize(previousImage,0);"
        "vec2 p=clamp(uv,0.,1.)*vec2(n)-.5;ivec2 a=ivec2(floor(p));vec2 f=fract(p);"
        "ivec2 lo=clamp(a,ivec2(0),n-1),hi=clamp(a+1,ivec2(0),n-1);"
        "return mix(mix(texelFetch(previousImage,lo,0),texelFetch(previousImage,ivec2(hi.x,lo.y),0),f.x),"
        "mix(texelFetch(previousImage,ivec2(lo.x,hi.y),0),texelFetch(previousImage,hi,0),f.x),f.y);}"
        "void main(){vec3 p=vec3(gl_FragCoord.xy/extent,1.);vec2 uv=vec2(dot(mapU,p),dot(mapV,p));"
        "if(!mergeOverlay){pixel=texture(previousImage,uv);return;}"
        "vec4 d=byteRound(samplePrevious(uv)),s=texelFetch(overlayImage,ivec2(gl_FragCoord.xy),0);"
        "float dw=d.a*(1.-s.a),a=s.a+dw;"
        "pixel=byteRound(vec4(a>0.?(s.rgb*s.a+d.rgb*dw)/a:vec3(0.),a));}\n"; }
    static const char* compositeFragment() { return
        "#version 330 core\nuniform sampler2D previousImage,layerImage,coverageImage;uniform vec2 extent;uniform vec4 layerColor;uniform int blendMode;out vec4 pixel;"
        "void main(){vec2 uv=gl_FragCoord.xy/extent;vec4 d=texture(previousImage,uv);"
        "if(blendMode!=5&&blendMode!=6&&texture(coverageImage,uv).r<.5){pixel=d;return;}"
        "vec4 s=texture(layerImage,uv);float sa=clamp(s.a*layerColor.a,0.,1.),da=d.a;vec3 source=clamp(s.rgb*layerColor.rgb,0.,1.);"
        "if(blendMode==3||blendMode==4){float a=sa+da*(1.-sa);vec3 b=blendMode==3?source*d.rgb:source+d.rgb-source*d.rgb;"
        "vec3 p=sa*(1.-da)*source+da*(1.-sa)*d.rgb+sa*da*b;pixel=vec4(a>0.?p/a:vec3(0.),a);return;}"
        "float fs=1.,fd=1.-sa;if(blendMode==1)fd=0.;else if(blendMode==2)fd=1.;else if(blendMode==5){fs=da;fd=0.;}"
        "else if(blendMode==6){fs=0.;fd=sa;}else if(blendMode==7){fs=0.;fd=1.-sa;}"
        "float a=min(1.,sa*fs+da*fd);pixel=vec4(a>0.?(source*sa*fs+d.rgb*da*fd)/a:vec3(0.),a);}\n"; }
    std::vector<GLuint> assets_;
    std::vector<bool> opaqueAssets_;
    std::vector<std::array<int, 2>> assetExtents_;
    std::vector<const liveshell_canvas::Canvas*> hostAssets_;
    std::size_t staticAssetCount_ = 0;
    std::array<ArtworkSlot, 2> artworkSlots_{};
    liveshell_scene_artwork::Indices artworkIndices_ = liveshell_scene_artwork::no_indices;
    bool artworkDirty_ = false;
    EffectChain effects_;
    VertexStream vertices_;
    MeshBatches batches_;
    GLuint compositeTextures_[2]{},compositeFbos_[2]{};
    GLuint captureFbo_=0,captureProgram_=0;
    EffectChain::TextureView compositionCapture_,shaderSceneCapture_,particleSceneCapture_;
    SceneExtentTextures<1> solidTextures_{GL_LINEAR};
    EffectChain::TextureView textRasterTexture_;
    liveshell_canvas::Canvas textRaster_{0,0};
    std::array<EffectChain::TextureView,liveshell_source_shader::maxCaptures> layerCaptures_{};
    std::array<bool, liveshell_source_shader::maxCaptures> liveCaptures_{};
    GLint captureExtent_=-1,captureSource_=-1,captureU_=-1,captureV_=-1,captureOverlay_=-1,captureMerge_=-1;
    GLuint layerTexture_=0,coverageTexture_=0,layerFbo_=0,vao_=0,vbo_=0,linear_=0,nearest_=0;
    std::size_t vboBytes_=0;
    GLuint quadProgram_=0,directProgram_=0,compositeProgram_=0,meshProgram_=0;
    GLint meshExtent_=-1,meshSource_=-1,meshPrevious_=-1,meshColor_=-1,meshMode_=-1,meshColorBlend_=-1,meshRound_=-1;
    GLint meshNextFrame_=-1,meshFrameWeight_=-1;
    GLint meshSheetMode_=-1,meshSheetOrigins_=-1,meshSheetExtent_=-1;
    GLint meshParticleGain_=-1,meshParticleSoftness_=-1;
    GLint meshRibbon_=-1,meshRibbonRepeat_=-1;
    GLuint colorVbo_=0;
    std::size_t colorVboBytes_=0;
    GLuint particleVao_=0,particleTintVbo_=0;
    std::vector<GLfloat> particleTints_;
    bool particleTintsUploaded_=false;
    GLint meshNormal_=-1,meshScene_=-1,meshRefraction_=-1,meshRefractionBasis_=-1,meshRefractionStrength_=-1;
    GLint directExtent_=-1,directSource_=-1,directColor_=-1,directPrecise_=-1;
    GLint quadExtent_=-1,quadSource_=-1,quadPrecise_=-1,compositeExtent_=-1,compositePrevious_=-1,compositeLayer_=-1;
    GLint compositeCoverage_=-1,compositeColor_=-1,compositeMode_=-1;
    int width_=0,height_=0,layerWidth_=0,layerHeight_=0;
    std::size_t particleBatches_=0,particleSnapshotPixels_=0,particleDrawCalls_=0;
    const char* lastPath_="composite";
    bool ready_=false,closed_=false,cleanup_ok_=true,preciseScene_=false;
};
} // namespace liveshell_gpu_scene
