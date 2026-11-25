// Experimental native GPU frame presentation. Included on the UI thread.
// All network and native staging-buffer ownership belongs to the worker.
liveshell_prepared::Worker g_gpu_frame_worker;
struct GpuFrameSurface {
    Obj pixels = nullptr, textures[2]{}, assets[2]{};
    bool texture_ready[2]{};
    uint32_t pins[5]{};
    int pin_count = 0, front = 0;
    bool ready = false;
};
GpuFrameSurface g_gpu_scene_surface, g_gpu_web_surface;
bool g_gpu_frame_failed = false;
bool g_gpu_frame_started = false, g_gpu_frame_demand = false;
uint64_t g_gpu_frame_source_id = 0;
long g_gpu_frame_last_received = -1;
long g_gpu_frame_warm_started = -1, g_gpu_frame_warm_attempt = -1;

void gpu_frame_cancel() {
#ifdef LIVESHELL_GPU_PACING_TRACE
    // Follow existing demand decisions; tracing must not add visibility-file reads.
    if (g_gpu_frame_demand || g_gpu_pacing_trace.is_recording())
        g_gpu_pacing_trace.observe(false, gpu_pacing_clock());
#endif
#ifdef LIVESHELL_GPU_PACING_TRACE
    // A queued Image survives cancellation, so its trace identity must too.
    if (!g_scene_pending_gpu)
        g_scene_pending_gpu_sequence = g_scene_pending_gpu_generation = 0;
#endif
    if (g_gpu_frame_demand) {
        g_gpu_frame_worker.cancel();
        g_gpu_frame_demand = false;
        g_gpu_frame_last_received = -1;
        g_gpu_frame_warm_started = g_gpu_frame_warm_attempt = -1;
    }
}
void gpu_frame_select_source(uint64_t source) {
    if (source == g_gpu_frame_source_id) return;
    g_gpu_frame_worker.cancel();
    g_gpu_frame_demand = false;
    g_gpu_frame_source_id = source;
    g_gpu_frame_warm_started = g_gpu_frame_warm_attempt = -1;
    g_gpu_frame_last_received = -1;
    g_gpu_frame_failed = false;
    if (g_scene_pending_gpu) { g_scene_pending = -1; g_scene_pending_gpu = false; }
    g_scene_front_gpu = false;
#ifdef LIVESHELL_GPU_PACING_TRACE
    g_scene_pending_gpu_sequence = g_scene_pending_gpu_generation = 0;
#endif
}
bool gpu_frame_fail(const char* reason) {
    g_gpu_frame_failed = true;
    g_scene_failure = reason;
    gpu_frame_cancel();
    return false;
}
GpuFrameSurface& gpu_frame_surface(int width) {
    return width == 640 ? g_gpu_web_surface : g_gpu_scene_surface;
}
bool gpu_frame_pin(GpuFrameSurface& surface, Obj object) {
    if (!object || surface.pin_count >= 5) return false;
    const auto handle = mono_gchandle_new(object, 1);
    if (!handle) return false;
    surface.pins[surface.pin_count++] = handle;
    return true;
}
void gpu_frame_release_surface(GpuFrameSurface& surface) {
    for (int i = 0; i < 2; ++i) {
        if (surface.textures[i] && surface.texture_ready[i]) {
            Obj dispose = find_method_up(mono_object_get_class(surface.textures[i]), "Dispose", 0);
            if (dispose) invoke(dispose, surface.textures[i], nullptr, "GPU texture Dispose");
        }
    }
    while (surface.pin_count) mono_gchandle_free(surface.pins[--surface.pin_count]);
    surface = {};
}
void gpu_frame_setup_cleanup() {
    gpu_frame_cancel();
#ifdef LIVESHELL_GPU_PACING_TRACE
    g_scene_pending_gpu_sequence = g_scene_pending_gpu_generation = 0;
#endif
    gpu_frame_release_surface(g_gpu_scene_surface);
    gpu_frame_release_surface(g_gpu_web_surface);
    g_gpu_frame_warm_started = g_gpu_frame_warm_attempt = -1;
    g_gpu_frame_last_received = -1;
    // The worker is a bounded process-lifetime cache; cancellation invalidates
    // previous frames. It is not stopped/restarted during scene changes.
}
bool gpu_frame_start_worker() {
    if (g_gpu_frame_started) return true;
    if (!g_gpu_frame_worker.start(true)) return gpu_frame_fail("gpu-worker-start");
    g_gpu_frame_started = true;
    return true;
}
bool gpu_frame_setup(GpuFrameSurface& surface,int width,int height) {
    if (surface.ready) return true;
    if (g_gpu_frame_failed) return false;
    Obj core = open_image("/system_ex/common_ex/lib/Sce.PlayStation.Core.dll");
    Obj pui = open_image("/system_ex/common_ex/lib/Sce.PlayStation.PUI.dll");
    Obj texture = core ? mono_class_from_name(core, "Sce.PlayStation.Core.Graphics", "Texture2D") : nullptr;
    Obj asset = pui ? mono_class_from_name(pui, "Sce.PlayStation.PUI", "ImageAsset") : nullptr;
    Obj texture_ctor = texture ? mono_class_get_method_from_name(texture, ".ctor", 4) : nullptr;
    Obj asset_ctor = asset ? scene_method(asset, ".ctor", 1, 0, "Texture") : nullptr;
    if (!texture_ctor || !asset_ctor || !g_scene_set_pixels) return gpu_frame_fail("gpu-graphics-api");
    const size_t bytes = size_t(width) * height * 4;
    surface.pixels = mono_array_new(g_domain, mono_get_byte_class(), bytes);
    if (!gpu_frame_pin(surface,surface.pixels)) return gpu_frame_fail("gpu-pixels-pin");
    auto* pixels = static_cast<uint8_t*>(mono_array_addr_with_size(surface.pixels, 1, 0));
    if (!pixels) return gpu_frame_fail("gpu-pixels-address");
    std::memset(pixels, 0, bytes);
    int format = 1, level = 0;
    bool mipmap = false;
    void* dimensions[4] = {&width, &height, &mipmap, &format};
    for (int i = 0; i < 2; ++i) {
        surface.textures[i] = mono_object_new(g_domain, texture);
        if (!gpu_frame_pin(surface,surface.textures[i])) return gpu_frame_fail("gpu-texture-pin");
        if (!invoke(texture_ctor, surface.textures[i], dimensions, "GPU Texture2D")) return gpu_frame_fail("gpu-texture-ctor");
        surface.texture_ready[i] = true;
        void* upload[2] = {&level, surface.pixels};
        if (!invoke(g_scene_set_pixels, surface.textures[i], upload, "GPU initial pixels")) return gpu_frame_fail("gpu-initial-upload");
        surface.assets[i] = mono_object_new(g_domain, asset);
        if (!gpu_frame_pin(surface,surface.assets[i])) return gpu_frame_fail("gpu-asset-pin");
        void* args[1] = {surface.textures[i]};
        if (!invoke(asset_ctor, surface.assets[i], args, "GPU ImageAsset")) return gpu_frame_fail("gpu-asset-ctor");
    }
    if (!gpu_frame_start_worker()) return false;
    surface.ready = true;
    wp_log("GPU frame textures ready, source=%dx%d byte-array=%zu", width, height, bytes);
    return true;
}
bool gpu_frame_peer_ready() {
    const auto status = g_gpu_frame_worker.status();
    return status == liveshell_frame::Status::Ready || status == liveshell_frame::Status::Receiving;
}
bool gpu_frame_usable(long now) {
    return !g_gpu_frame_failed && (g_scene_front_gpu || g_scene_pending_gpu) &&
        g_gpu_frame_last_received >= 0 && now >= g_gpu_frame_last_received &&
        now - g_gpu_frame_last_received <= 250 && gpu_frame_peer_ready();
}
bool gpu_frame_recent(uint64_t submitted, long now, uint64_t limit_us = 100000) {
    if (!submitted || now < 0) return false;
    const uint64_t wall = static_cast<uint64_t>(now) * 1000;
    // now_ms floors the same CLOCK_MONOTONIC used by the enqueue timestamp.
    return submitted > wall ? submitted - wall < 1000 : wall - submitted <= limit_us;
}
bool gpu_frame_warming(long now) {
    return !g_gpu_frame_failed && gpu_frame_peer_ready() && g_gpu_frame_warm_started >= 0 &&
        now >= g_gpu_frame_warm_started && now - g_gpu_frame_warm_started <= 150;
}
bool gpu_frame_tick(uint64_t source, int request, long now,
                    const liveshell_prepared::Header* prepared = nullptr,
                    std::vector<uint8_t>* body = nullptr, int width = kGpuFrameWidth) {
    (void)request;
    gpu_frame_select_source(source);
    if (!source) { gpu_frame_cancel(); return false; }
    const bool compact = width == liveshell_scene::width;
    if (!compact && width != 640 && width != kGpuFrameWidth) return false;
    const int height = width * 9 / 16;
    auto& surface = gpu_frame_surface(width);
    const size_t frame_bytes = size_t(width) * height * 4;
    const bool request_due = prepared && body;
    if (request_due && (prepared->source != source || prepared->width != width ||
        prepared->height != height || prepared->bytes != body->size() ||
        !liveshell_prepared::valid_request(*prepared))) return false;
    // Completed snapshots follow UI refreshes; new work retains its own cadence.
    if (!(compact ? g_gpu_frame_started : surface.ready) && !request_due) return false;
    if (!(compact ? (!g_gpu_frame_failed && gpu_frame_start_worker()) : gpu_frame_setup(surface,width,height))) {
        if (!compact) gpu_frame_release_surface(surface);
        return false;
    }
    g_gpu_frame_demand = true;
#ifdef LIVESHELL_GPU_PACING_TRACE
    // Reached only after the existing visibility gates and successful setup.
    g_gpu_pacing_trace.observe(true, gpu_pacing_clock());
#endif
    if (g_gpu_frame_worker.status() == liveshell_frame::Status::Failed) {
        gpu_frame_fail("gpu-worker-failed");
        return false;
    }
    liveshell_prepared::FrameView view;
#ifdef LIVESHELL_GPU_PACING_TRACE
    const bool trace_acquire = g_gpu_pacing_trace.is_recording();
    const uint64_t acquire_start = trace_acquire ? gpu_pacing_clock() : 0;
#endif
    if (g_gpu_frame_worker.acquire(view)) {
        const bool same = view.generation == g_gpu_frame_worker.generation() && view.source == source;
        // The worker bounds each transaction to two seconds. A completed
        // current frame can be useful at lower rates without rewinding time.
        const bool in_time = gpu_frame_recent(view.submitted_us, now, 2250000);
        if (!same || !in_time || view.active_us < g_scene_presented_us) {
            // A CPU fallback may already have displayed a later state. Never
            // rewind it. Briefly hold that image only for a fast responding
            // peer, letting a newer queued GPU snapshot catch up. VM updates
            // and request submission below continue throughout this handoff.
            if (same && gpu_frame_recent(view.submitted_us, now) && view.active_us < g_scene_presented_us &&
                (g_gpu_frame_warm_started < 0 || now - g_gpu_frame_warm_started > 150) &&
                (g_gpu_frame_warm_attempt < 0 || now - g_gpu_frame_warm_attempt >= 1000)) {
                g_gpu_frame_warm_started = g_gpu_frame_warm_attempt = now;
            }
            g_gpu_frame_worker.release(view);
        } else {
#ifdef LIVESHELL_GPU_PACING_TRACE
        const uint64_t acquire_stop = trace_acquire ? gpu_pacing_clock() : 0;
        const uint64_t frame_sequence = view.sequence, frame_generation = view.generation;
        if (trace_acquire) {
            g_gpu_pacing_trace.record(liveshell_pacing::Kind::Acquire, acquire_start,
                                     acquire_stop >= acquire_start ? acquire_stop - acquire_start : 0,
                                     frame_sequence, frame_generation);
        }
#endif
        const uint64_t active_us = view.active_us;
        const bool valid = view.pixels && view.width == width && view.height == height &&
                           view.bytes == frame_bytes && view.generation == g_gpu_frame_worker.generation() && view.source == source;
        Obj staging_pixels = compact ? g_scene_pixels : surface.pixels;
        auto* pixels = valid ? static_cast<uint8_t*>(mono_array_addr_with_size(staging_pixels, 1, 0)) : nullptr;
        if (pixels) {
#ifdef LIVESHELL_GPU_PACING_TRACE
            liveshell_pacing::Scope copy_scope(g_gpu_pacing_trace, liveshell_pacing::Kind::Copy,
                                              gpu_pacing_clock, frame_sequence, frame_generation);
#endif
            std::memcpy(pixels, view.pixels, frame_bytes);
        }
        g_gpu_frame_worker.release(view);
        if (!pixels) {
            gpu_frame_fail(valid ? "gpu-pixels-address" : "gpu-frame-layout");
            return false;
        }
        const int back = 1 - (compact ? g_scene_front : surface.front);
        int level = 0;
        void* upload[2] = {&level, staging_pixels};
        Obj texture = compact ? g_scene_textures[back] : surface.textures[back];
#ifdef LIVESHELL_GPU_PACING_TRACE
        const bool trace_upload = g_gpu_pacing_trace.is_recording();
        const uint64_t upload_start = trace_upload ? gpu_pacing_clock() : 0;
        const bool uploaded = invoke(g_scene_set_pixels, texture, upload, "GPU frame pixels");
        if (trace_upload) {
            const uint64_t upload_stop = gpu_pacing_clock();
            g_gpu_pacing_trace.record(liveshell_pacing::Kind::Upload, upload_start,
                                     upload_stop >= upload_start ? upload_stop - upload_start : 0,
                                     frame_sequence, frame_generation, uploaded ? 1u : 0u);
        }
        if (!uploaded) {
#else
        if (!invoke(g_scene_set_pixels, texture, upload, "GPU frame pixels")) {
#endif
            gpu_frame_fail("gpu-frame-upload");
            return false;
        }
        g_gpu_frame_last_received = now;
        g_gpu_frame_warm_started = g_gpu_frame_warm_attempt = -1;
        g_scene_pending_us = active_us;
        g_scene_pending = back;
        g_scene_pending_gpu = true;
        g_scene_pending_gpu_width = width;
#ifdef LIVESHELL_GPU_PACING_TRACE
        g_scene_pending_gpu_sequence = frame_sequence;
        g_scene_pending_gpu_generation = frame_generation;
#endif
        }
    }
    if (request_due) {
#ifdef LIVESHELL_GPU_PACING_TRACE
        const bool trace_submit = g_gpu_pacing_trace.is_recording();
        const uint64_t submit_generation = g_gpu_frame_worker.generation();
        const uint64_t submit_start = trace_submit ? gpu_pacing_clock() : 0;
        const bool accepted = g_gpu_frame_worker.submit(*prepared, std::move(*body));
        if (trace_submit) {
            const uint64_t submit_stop = gpu_pacing_clock();
            g_gpu_pacing_trace.record(liveshell_pacing::Kind::Submit, submit_start,
                                     submit_stop >= submit_start ? submit_stop - submit_start : 0,
                                     0, submit_generation, accepted ? 1u : 0u);
        }
#else
        g_gpu_frame_worker.submit(*prepared, std::move(*body));
#endif
    }
    // Don't render a second, potentially expensive frame on the UI thread
    // while a connected helper is completing its bounded request. Keep the
    // previous presentation until it arrives or the worker reports failure.
    return gpu_frame_usable(now) || gpu_frame_warming(now) ||
        g_gpu_frame_worker.status() == liveshell_frame::Status::Receiving;
}
