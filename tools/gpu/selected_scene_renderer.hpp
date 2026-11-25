// Render authoritative prepared values against one immutable selected source.
// Additive prototype: not wired into the fixed-scene v1 producer. GPL-3.0.
#pragma once
#include "scene_quad_renderer.hpp"
#include "web_canvas_renderer.hpp"
#include "source_transition_trace.hpp"
#include "../../src/liveshell_content.hpp"
#include "../../src/liveshell_frame_io.hpp"
#include "../../src/liveshell_prepared_scene.hpp"
#include "../../src/liveshell_scene_source.hpp"
#include <memory>
#include <new>
#include <cerrno>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace liveshell_prepared {
class SelectedSceneRenderer {
public:
    // Optional CPU monotonic timestamps at completed stage boundaries.
    struct StageTiming {
        std::uint64_t validated = 0;
        std::uint64_t sourcePrepared = 0;
        std::uint64_t targetBegun = 0;
        std::uint64_t drawerInitialized = 0;
        std::uint64_t drawn = 0;
        std::uint64_t readBack = 0;
        std::int64_t sourceTextureUs = -1;
        bool sourceReload = false;
        bool measureSourceTexture = false;
    };

    struct WebProfile {
        using Canvas = liveshell_web::CanvasRenderer;
        std::uint64_t frame;
        Canvas::Timings timing;
        Canvas::Counts counts;
        std::size_t pending;
        bool failed, budgetExceeded;
    };
    using WebProfileSink = void (*)(const Header&, const WebProfile&);

    SelectedSceneRenderer() = default;
    SelectedSceneRenderer(const SelectedSceneRenderer&) = delete;
    SelectedSceneRenderer& operator=(const SelectedSceneRenderer&) = delete;

    // The directory and descriptor come from the owner's source store. It must
    // never replace a source-ID filename's contents. No arbitrary remote paths.
    // Returns the response status (0 ready, 1 unavailable, 2 rejected). Only a
    // zero return exposes a complete new frame; other results publish no pixels.
    unsigned render(const Header& request, const std::uint8_t* data, std::size_t size,
                    const liveshell_scene_source::Descriptor& source,
                    const std::string& directory, std::string& error, StageTiming* timing = nullptr,
                    WebProfileSink webProfile = nullptr) {
        frameReady_ = false;
        error.clear();
        if (closed_ || failed_) return reject(error, "Selected renderer closed", 1);
        using Descriptor = liveshell_scene_source::Descriptor;
        const bool web = source.kind == Descriptor::Web;
        if (!valid_request(request) || request.bytes != size || source.id != request.source ||
            (!web && source.kind != Descriptor::Scene) || !liveshell_scene_source::basename(source.name) ||
            source.bytes < 12 || source.bytes > 32u * 1024u * 1024u)
            return reject(error, "Selected source/request mismatch", 2);
        if (directory.empty() || directory.size() > 2048 || directory.find('\0') != std::string::npos)
            return reject(error, "Invalid selected source directory", 2);
        liveshell_layers::PreparedScene frame;
        // Effect time remains the authority's full binary64 value. The integer
        // timestamp is an identity/logging stamp, with at most one us truncation.
        const double stampedTime = request.active_us / 1000000.0;
        std::uint64_t epoch = 0;
        WebPlayback playback;
        std::optional<liveshell_web_audio::Spectrum> spectrum;
        std::optional<WebPointer> pointer;
        liveshell_web_properties::Batch settings;
        std::size_t webBytes = 0;
        const bool expandedWeb = web && request.width != 320;
        if (web) {
            if (!decode_web_body(request,data,size,epoch,playback,spectrum,&pointer,&settings))
                return reject(error,"Invalid selected web frame request",2);
            webBytes = std::size_t(request.width) * request.height * 4;
        } else {
            if (!decode_scene(data, size, request.assets, frame, error)) return 2;
            if (frame.outputWidth != request.width || frame.outputHeight != request.height ||
                std::abs(frame.effectTime - stampedTime) > 1.0001e-6)
                return reject(error, "Prepared header/body mismatch", 2);
            if (!liveshell_gpu_scene::QuadRenderer::supported(frame, request.assets, error)) return 2;
        }
        const bool sameWebRecovery = web && webRecovery_.source == source.id && webRecovery_.epoch == epoch;
        const auto recordWebFailure = [&](bool exhausted) {
            if (expandedWeb)
                webRecovery_ = {source.id, epoch, request.active_us, playback.resume,
                                request.width, request.height, exhausted};
            else
                failedSource_ = source.id;
        };
        if (sameWebRecovery && failedSource_ != source.id) {
            if (request.width != webRecovery_.width || request.height != webRecovery_.height)
                return reject(error,"Selected web extent changed without a new epoch",2);
            if (playback.resume < webRecovery_.resume)
                return reject(error,"Selected web resume serial moved backwards",2);
            if (webRecovery_.exhausted)
                return reject(error,"Selected web frame previously failed",1);
            if (request.active_us <= webRecovery_.failedTime)
                return reject(error,"Selected web time did not advance after a frame timeout",2);
        }
        const bool reload = loadedSource_ != source.id || (web && epoch != webEpoch_);
        if (timing) {
            timing->validated = liveshell_frame::monotonic_us();
            timing->sourceReload = reload;
        }
        if (reload) {
            source_transition_trace().transition(loadedSource_, source.id, request.sequence);
        }
        source_transition_trace().begin_frame(request.sequence);
        if (reload) {
            // Avoid old+new full-raster transition peaks. CPU fallback remains
            // available in the authority if loading the replacement fails.
            source_transition_trace().stage("before_release");
            if (!release_source()) return terminal(error, "Previous GPU source cleanup failed");
            source_transition_trace().stage("after_release");
            if (failedSource_ == source.id) return reject(error, "Selected asset load previously failed", 1);
            const auto path = directory + "/" + liveshell_scene_source::snapshot_filename(source.id);
            struct stat st{};
            // Native folder-app lstat returned EPERM for this readable cache.
            // The ordinary open/fstat route already validates the descriptor;
            // keep the same no-symlink, regular-file and exact-size guarantees.
            const int sourceFd = open(path.c_str(), O_RDONLY | O_NONBLOCK | O_NOFOLLOW);
            int metadataError = sourceFd < 0 ? errno : 0;
            bool checked = false;
            if (sourceFd >= 0) {
                const int result = fstat(sourceFd, &st);
                if (result) metadataError = errno;
                const int closed = close(sourceFd);
                if (closed) metadataError = errno;
                checked = result == 0 && closed == 0 && S_ISREG(st.st_mode) && st.st_size == source.bytes;
            }
            if (!checked) {
                failedSource_ = source.id;
                error = "Selected snapshot descriptor check errno=" + std::to_string(metadataError) +
                    " mode=" + std::to_string(st.st_mode) + " size=" + std::to_string(st.st_size) +
                    " expected=" + std::to_string(source.bytes);
                return 1;
            }
            source_transition_trace().stage("before_source_init");
            engine_ = std::make_unique<liveshell_content::Engine>();
            if (web) {
                webPixels_.reset(new (std::nothrow) std::uint8_t[webBytes]);
                if (!webPixels_) return reject(error,"Selected web frame allocation failed",1);
                const liveshell_frame::Request extent{request.sequence,request.width,request.height,0};
                if (!target_.begin_frame(extent)) return terminal(error,"Selected web GPU target failed");
                webDrawer_ = std::make_unique<liveshell_web::CanvasRenderer>();
                const std::string emptyStorage;
                const auto& initialStorage = source.id == webStorageSource_ ? webStorage_ : emptyStorage;
                if (!engine_->loadWeb(path,*webDrawer_,error,request.width,request.height,playback.fps,initialStorage)) {
                    if (!release_source()) return terminal(error,nullptr);
                    recordWebFailure(true);
                    return 1;
                }
                webEpoch_ = epoch;
                webPlayback_ = playback;
                webWidth_ = request.width;
                webHeight_ = request.height;
            } else {
                if (!engine_->loadSceneAssets(path, error)) {
                    engine_.reset(); failedSource_ = source.id;
                    return 1;
                }
                if (engine_->sceneAssets().size() != request.assets) {
                    engine_.reset();
                    return reject(error, "Selected asset count mismatch", 2);
                }
                drawer_ = std::make_unique<liveshell_gpu_scene::QuadRenderer>();
            }
            loadedSource_ = source.id; failedSource_ = 0;
            source_transition_trace().stage("after_source_init");
        }
        if (web != bool(webDrawer_)) return reject(error,"Cached selected source kind mismatch",2);
        if (web) {
            if (request.width != webWidth_ || request.height != webHeight_)
                return reject(error,"Selected web extent changed without a new epoch",2);
            if (timing) timing->sourcePrepared = liveshell_frame::monotonic_us();
            if (webTime_ != UINT64_MAX && request.active_us < webTime_)
                return reject(error,"Selected web time moved backwards",2);
            if (playback.resume < webPlayback_.resume)
                return reject(error,"Selected web resume serial moved backwards",2);
            source_transition_trace().stage("before_target");
            if (!target_.make_current()) return terminal(error,"Selected web GPU context unavailable");
            if (!settings.empty() && settings != webAcceptedSettings_) {
                if (!engine_->setWebUserProperties(settings,error)) return 2;
                webAcceptedSettings_ = std::move(settings);
            }
            if (timing) timing->targetBegun = timing->drawerInitialized = liveshell_frame::monotonic_us();
            const auto before = webDrawer_->counts();
            const bool resumed = playback.resume != webPlayback_.resume;
            const bool playbackChanged = resumed || playback.fps != webPlayback_.fps;
            const bool advance = request.active_us != webTime_ || playbackChanged;
            if (pointer) webRequestedPointer_ = pointer;
            const bool movePointer = advance && webRequestedPointer_ &&
                webRequestedPointer_ != webDeliveredPointer_;
            const auto frameNumber = webProfile && expandedWeb && advance ? ++webProfileFrame_ : 0;
            // Retain a whole-frame measurement for the first failure, even if
            // it precedes the fixed window for detailed Canvas samples.
            const bool captureFailure = frameNumber != 0 && !webProfileFailure_;
            const bool withinWindow = frameNumber >= 320 && frameNumber <= 370;
            const bool sample = withinWindow && frameNumber % 5 == 0 && webProfileSamples_ < 11;
            const bool measure = captureFailure || sample;
            if (measure) webDrawer_->begin_profile(withinWindow);
            source_transition_trace().stage("before_web_draw_readback");
            // The authority sends no requests while hidden. Recreate the
            // pending playback transition before the next visible frame.
            const bool playbackReady = !playbackChanged ||
                ((!resumed || engine_->setWebPlayback(true,webPlayback_.fps,error)) &&
                 engine_->setWebPlayback(false,playback.fps,error));
            const bool audioReady = !advance || !spectrum || (playbackReady && engine_->setWebAudioSpectrum(*spectrum));
            if (playbackReady && !audioReady) error = "Cannot deliver selected Web audio spectrum";
            const bool pointerReady = !movePointer || (playbackReady && audioReady &&
                engine_->setWebPointer((*webRequestedPointer_)[0],(*webRequestedPointer_)[1]));
            if (playbackReady && audioReady && !pointerReady) error = "Cannot deliver selected Web pointer";
            const bool rendered = playbackReady && audioReady && pointerReady &&
                (!advance || engine_->renderWeb(webPixels_.get(),webBytes,stampedTime,error));
            source_transition_trace().stage("after_web_draw_readback");
            const auto measured = measure ? webDrawer_->end_profile() : WebProfile::Canvas::Timings{};
            const auto& after = webDrawer_->counts();
            const bool budgetExceeded = !rendered && expandedWeb && engine_->webFrameBudgetExceeded();
            if ((!rendered && captureFailure) || (rendered && sample)) {
                const WebProfile::Canvas::Counts delta{
                    after.operations-before.operations, after.batches-before.batches, after.fused-before.fused,
                    after.textures-before.textures, after.uploads-before.uploads, after.reads-before.reads,
                    after.ellipses-before.ellipses};
                if (rendered) ++webProfileSamples_;
                else webProfileFailure_ = true;
                webProfile(request,{frameNumber,measured,delta,webDrawer_->pending_operations(),!rendered,budgetExceeded});
            }
            if (!rendered) {
                if (!release_source()) return terminal(error,nullptr);
                if (budgetExceeded) {
                    // Rebuild on a strictly later frame. The authority assigns a
                    // new epoch to every new selection, including a reselected ID.
                    recordWebFailure(sameWebRecovery);
                } else recordWebFailure(true);
                return 1;
            }
            webTime_ = request.active_us;
            webPlayback_ = playback;
            if (movePointer) webDeliveredPointer_ = webRequestedPointer_;
            webOps_ = after.operations-before.operations;
            webFused_ = after.fused-before.fused;
            webEllipses_ = after.ellipses-before.ellipses;
            if (timing) timing->drawn = timing->readBack = liveshell_frame::monotonic_us();
            frameReady_ = true;
            return 0;
        }
        if (engine_->sceneAssets().size() != request.assets)
            return reject(error, "Cached selected asset count mismatch", 2);
        const auto& programs = engine_->scenePrograms();
        const auto& graphs = engine_->sceneShaderGraphs();
        for (const auto& layer : frame.layers)
            for (const auto& effect : layer.effects) {
                if (effect.shaderProgram < 0) continue;
                const auto index = std::size_t(effect.shaderProgram);
                const bool exists = effect.type == "shadergraph" ? index < graphs.size() :
                    index < programs.size() && !programs[index].inputs;
                if (!exists)
                    return reject(error, "Prepared shader is absent from selected source", 2);
                for (const auto& value : effect.shaderUniforms) {
                    const auto* uniform = liveshell_source_shader::find_uniform(programs,graphs,
                        effect.type=="shadergraph",effect.shaderProgram,value.pass,value.uniform);
                    if (!uniform || uniform->type != value.type)
                        return reject(error, "Prepared shader uniform does not match selected source", 2);
                }
            }
        if (!liveshell_gpu_scene::QuadRenderer::supported_shader_captures(frame,graphs,error)) return 2;
        std::vector<std::size_t> changedTextures;
        if (!engine_->updateSceneTextures(frame.effectTime, changedTextures, error)) {
            failedSource_ = source.id;
            if (!release_source()) return terminal(error, "Failed scene texture source cleanup");
            return 1;
        }
        if (timing) timing->sourcePrepared = liveshell_frame::monotonic_us();
        // This borrowed target API predates selected scenes. Its clock is unused
        // here; all scene/effect values above come from the authority.
        const liveshell_frame::Request extent{request.sequence, request.width, request.height, 0};
        source_transition_trace().stage("before_target");
        if (!target_.begin_frame(extent)) return terminal(error, "Selected GPU target failed");
        if (timing) timing->targetBegun = liveshell_frame::monotonic_us();
        if (!ready_) {
            initAttempted_ = true;
            source_transition_trace().stage("before_drawer_init");
            if (!drawer_->initialize(engine_->sceneAssets(), error, programs, graphs)) {
                if (programs.empty()) return terminal(error, nullptr);
                // A source-specific shader link/binding failure can be followed
                // by a new selection in this same GPU context.
                failedSource_ = source.id;
                if (!release_source()) return terminal(error, "Failed shader source cleanup");
                return 1;
            }
            ready_ = true;
            source_transition_trace().stage("after_drawer_init");
        } else {
            for (const auto index : changedTextures)
                if (!drawer_->refreshAsset(index, error)) return terminal(error, nullptr);
        }
        if (timing) timing->drawerInitialized = liveshell_frame::monotonic_us();
        auto* sourceTextureUs = timing && timing->measureSourceTexture ? &timing->sourceTextureUs : nullptr;
        source_transition_trace().stage("before_draw");
        if (!drawer_->draw(frame, target_.framebuffer(), error, sourceTextureUs)) return terminal(error, nullptr);
        source_transition_trace().stage("after_draw");
        if (timing) timing->drawn = liveshell_frame::monotonic_us();
        source_transition_trace().stage("before_readback");
        if (!target_.read_frame()) return terminal(error, "Selected GPU readback failed");
        source_transition_trace().stage("after_readback");
        if (timing) timing->readBack = liveshell_frame::monotonic_us();
        frameReady_ = true;
        return 0;
    }
    std::uint8_t* pixels() {
        return closed_ || failed_ || !frameReady_ ? nullptr : webDrawer_ ? webPixels_.get() : target_.pixels();
    }
    std::size_t web_operations() const { return frameReady_ && webDrawer_ ? webOps_ : 0; }
    std::size_t web_fused() const { return frameReady_ && webDrawer_ ? webFused_ : 0; }
    std::size_t web_ellipses() const { return frameReady_ && webDrawer_ ? webEllipses_ : 0; }
    liveshell_web::CanvasRenderer::Counts web_canvas_counts() const {
        return webDrawer_ ? webDrawer_->counts() : liveshell_web::CanvasRenderer::Counts{};
    }
    std::size_t web_context_switches() const { return webDrawer_ ? webDrawer_->webGLContextSwitches() : 0; }
    // Bounded response diagnostics refer only to a complete accepted frame.
    unsigned gpu_effect_passes() const { return closed_ || failed_ || !frameReady_ || !drawer_ ? 0 : drawer_->last_gpu_effect_passes(); }
    unsigned cpu_effect_layers() const { return closed_ || failed_ || !frameReady_ || !drawer_ ? 0 : drawer_->last_cpu_effect_layers(); }
    bool terminal_failure() const { return failed_; }
    std::uint64_t loaded_source() const { return loadedSource_; }
    bool cleanup() {
        if (closed_) return cleanupOkay_;
        source_transition_trace().event("before_cleanup");
        frameReady_ = false;
        if (!release_source()) cleanupOkay_ = false;
        if (!target_.cleanup()) cleanupOkay_ = false;
        closed_ = true;
        source_transition_trace().event("after_cleanup", cleanupOkay_ ? "okay" : "failed");
        return cleanupOkay_;
    }
private:
    static unsigned reject(std::string& error, const char* text, unsigned status) { error = text; return status; }
    unsigned terminal(std::string& error, const char* text) {
        if (text) error = text;
        source_transition_trace().event("terminal", error.c_str());
        failed_ = true; cleanup(); return 1;
    }
    bool release_source() {
        bool okay = true;
        if (webDrawer_) {
            if (engine_ && loadedSource_) {
                webStorageSource_ = loadedSource_;
                webStorage_ = engine_->webStorageSnapshot();
            }
            const bool current = target_.has_context() && target_.make_current();
            if (!current) webDrawer_->abandon_context();
            engine_.reset();
            okay = current && webDrawer_->cleanup();
            webDrawer_.reset();
        }
        webPixels_.reset();
        webTime_ = UINT64_MAX;
        webEpoch_ = 0;
        webPlayback_ = {};
        webRequestedPointer_.reset();
        webDeliveredPointer_.reset();
        webAcceptedSettings_.clear();
        webProfileFrame_ = 0;
        webWidth_ = webHeight_ = 0;
        if (drawer_) {
            if (target_.has_context() && target_.make_current()) okay = drawer_->cleanup();
            else if (initAttempted_) { drawer_->abandon_context(); okay = false; }
            // If initialization never began there are no GL resources to release.
            drawer_.reset();
        }
        engine_.reset(); loadedSource_ = 0; ready_ = false; initAttempted_ = false;
        return okay;
    }
    liveshell_frame::GpuRenderer target_;
    std::unique_ptr<liveshell_content::Engine> engine_;
    std::unique_ptr<liveshell_gpu_scene::QuadRenderer> drawer_;
    std::unique_ptr<liveshell_web::CanvasRenderer> webDrawer_;
    std::unique_ptr<std::uint8_t[]> webPixels_;
    std::uint16_t webWidth_ = 0, webHeight_ = 0;
    std::uint64_t webTime_ = UINT64_MAX, webEpoch_ = 0;
    std::uint64_t webStorageSource_ = 0;
    std::string webStorage_;
    WebPlayback webPlayback_;
    std::optional<WebPointer> webRequestedPointer_, webDeliveredPointer_;
    liveshell_web_properties::Batch webAcceptedSettings_;
    struct WebRecovery {
        std::uint64_t source = 0, epoch = 0, failedTime = 0, resume = 0;
        std::uint16_t width = 0, height = 0;
        bool exhausted = false;
    } webRecovery_;
    std::size_t webOps_ = 0, webFused_ = 0, webEllipses_ = 0;
    std::uint64_t webProfileFrame_ = 0;
    unsigned webProfileSamples_ = 0;
    bool webProfileFailure_ = false;
    std::uint64_t loadedSource_ = 0, failedSource_ = 0;
    bool ready_ = false, initAttempted_ = false, failed_ = false, closed_ = false, cleanupOkay_ = true, frameReady_ = false;
};
} // namespace liveshell_prepared
