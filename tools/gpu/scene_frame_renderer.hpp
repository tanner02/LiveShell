// Standalone scene evaluation and GPU quads, sharing the proven frame transport.
#pragma once
#include "scene_quad_renderer.hpp"
#include "../../src/liveshell_content.hpp"
#include <chrono>

namespace liveshell_frame {
class SceneFrameRenderer {
    using Clock = std::chrono::steady_clock;
public:
    SceneFrameRenderer() = default;
    SceneFrameRenderer(const SceneFrameRenderer&) = delete;
    SceneFrameRenderer& operator=(const SceneFrameRenderer&) = delete;
    bool render(const Request& request) {
        if (closed_ || failed_) return false;
        if (!valid_request(request)) return fail("Invalid scene frame request");
        const auto began = Clock::now();
        std::string error;
        if (!loaded_) {
#ifdef LIVESHELL_PS5_OFFSCREEN_PROBE
            const char* path = "/app0/liveshell-gpu-scene.lsw";
#else
            const char* path = std::getenv("LIVESHELL_GPU_SCENE_FILE");
            if (!path || !*path) return fail("LIVESHELL_GPU_SCENE_FILE is required for the host scene test");
#endif
            if (!engine_.loadSceneData(path, error)) return fail(error.c_str());
            loaded_ = true;
            std::size_t bytes = 0;
            for (const auto* asset : engine_.sceneAssets()) bytes += asset->pixels.size();
            std::printf("scene_frame event=loaded assets=%zu stored_rgba_bytes=%zu normalized_2d=1 opaque_puppet_blends=source-over,lighter\n",
                        engine_.sceneAssets().size(), bytes);
            std::fflush(stdout);
        }
        if (!engine_.prepareScene(prepared_, request.width, request.height, request.active_us / 1000000.0, error) ||
            !liveshell_gpu_scene::QuadRenderer::supported(prepared_, engine_.sceneAssets().size(), error))
            return fail(error.c_str());
        std::vector<std::size_t> changedTextures;
        if (!engine_.updateSceneTextures(prepared_.effectTime, changedTextures, error)) return fail(error.c_str());
        const auto evaluated = Clock::now();
        if (!target_.begin_frame(request)) return fail("Scene GPU target setup failed");
        const auto targetReady = Clock::now();
        if (!ready_) {
            if (!drawer_.initialize(engine_.sceneAssets(), error, engine_.scenePrograms(),
                                    engine_.sceneShaderGraphs())) return fail(error.c_str());
            ready_ = true;
        } else {
            for (const auto index : changedTextures)
                if (!drawer_.refreshAsset(index, error)) return fail(error.c_str());
        }
        const auto uploaded = Clock::now();
        if (!drawer_.draw(prepared_, target_.framebuffer(), error)) return fail(error.c_str());
        const auto drawn = Clock::now();
        if (!target_.read_frame()) return fail("Scene GPU frame readback failed");
        const auto read = Clock::now();
        if (++frames_ <= 8 || frames_ % 30 == 0) {
            std::printf("scene_frame event=timing frame=%llu path=%s evaluate_us=%lld target_us=%lld upload_us=%lld draw_call_us=%lld readback_us=%lld gpu_effect_passes=%u cpu_effect_layers=%u composition_batches=%zu mesh_pair_checks=%zu\n",
                static_cast<unsigned long long>(frames_), drawer_.last_path(),
                elapsed(began,evaluated), elapsed(evaluated,targetReady), elapsed(targetReady,uploaded),
                elapsed(uploaded,drawn), elapsed(drawn,read), drawer_.last_gpu_effect_passes(), drawer_.last_cpu_effect_layers(), drawer_.last_composition_batches(), drawer_.last_mesh_pair_checks());
            std::fflush(stdout);
        }
        return true;
    }
    std::uint8_t* pixels() { return target_.pixels(); }
    bool cleanup() {
        if (closed_) return cleanup_ok_;
        closed_ = true;
        if (target_.has_context()) {
            if (target_.make_current()) {
                if (!drawer_.cleanup()) cleanup_ok_ = false;
            } else {
                drawer_.abandon_context(); cleanup_ok_ = false;
            }
        } else {
            drawer_.abandon_context();
        }
        if (!target_.cleanup()) cleanup_ok_ = false;
        engine_.clear();
        return cleanup_ok_;
    }
private:
    static long long elapsed(Clock::time_point begin, Clock::time_point end) {
        return std::chrono::duration_cast<std::chrono::microseconds>(end-begin).count();
    }
    bool fail(const char* message) {
        std::fprintf(stderr, "scene_frame event=failed reason=%s\n", message);
        failed_ = true;
        cleanup();
        return false;
    }
    liveshell_content::Engine engine_;
    liveshell_layers::PreparedScene prepared_;
    liveshell_gpu_scene::QuadRenderer drawer_;
    GpuRenderer target_;
    std::uint64_t frames_=0;
    bool loaded_=false,ready_=false,failed_=false,closed_=false,cleanup_ok_=true;
};
} // namespace liveshell_frame
