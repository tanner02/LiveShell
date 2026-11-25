// Standalone selected-scene producer. Additive prototype, not packaged yet.
// Normal loopback networking and own immutable data files only. GPL-3.0.
#include "selected_scene_renderer.hpp"
#include "../../src/liveshell_frame_io.hpp"
#include <cstdio>
#include <cstdlib>
#include <fcntl.h>
#include <netinet/tcp.h>
#include <unistd.h>

#ifdef LIVESHELL_PS5_OFFSCREEN_PROBE
extern "C" int sceNetInit(void);
#endif

static bool read_source(const std::string& directory, liveshell_scene_source::Descriptor& out, std::string& error) {
    const auto path = directory + "/selected.txt";
    const int fd = open(path.c_str(), O_RDONLY | O_NONBLOCK | O_NOFOLLOW);
    if (fd < 0) { error = "Descriptor open errno=" + std::to_string(errno); return false; }
    struct stat st{}; unsigned char bytes[128]; std::size_t done = 0;
    const int statResult = fstat(fd, &st);
    bool okay = statResult == 0 && S_ISREG(st.st_mode) && st.st_size > 0 && st.st_size <= 128;
    if (!okay) error = "Descriptor stat result=" + std::to_string(statResult) + " errno=" + std::to_string(errno) +
        " mode=" + std::to_string(st.st_mode) + " size=" + std::to_string(st.st_size);
    while (okay && done < std::size_t(st.st_size)) {
        const auto n = read(fd, bytes + done, std::size_t(st.st_size) - done);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) { okay = false; error = "Descriptor read errno=" + std::to_string(errno); break; }
        done += std::size_t(n);
    }
    unsigned char extra;
    if (okay) {
        ssize_t count;
        do { count = read(fd, &extra, 1); } while (count < 0 && errno == EINTR);
        okay = count == 0;
        if (!okay) error = "Descriptor tail read errno=" + std::to_string(errno);
    }
    if (close(fd)) { okay = false; error = "Descriptor close errno=" + std::to_string(errno); }
    return okay && liveshell_scene_source::parse(reinterpret_cast<const char*>(bytes), done, out, error);
}

static long long elapsed_us(std::uint64_t start, std::uint64_t end) {
    return start && end >= start ? static_cast<long long>(end - start) : -1;
}

static void log_web_profile(const liveshell_prepared::Header& request,
                            const liveshell_prepared::SelectedSceneRenderer::WebProfile& profile) {
    using Clock = liveshell_web::CanvasRenderer::ProfileClock;
    const char* clock = "not_sampled";
    switch (profile.timing.clock) {
        case Clock::ThreadCpu: clock = "thread_cpu"; break;
        case Clock::Wall: clock = "wall"; break;
        case Clock::Unavailable: clock = "unavailable"; break;
        case Clock::NotSampled: break;
    }
    std::printf("selected_server event=web_canvas_profile seq=%u source=%llu frame=%llu active_us=%llu "
                "failed=%d budget_exceeded=%d clock=%s frame_us=%lld flush_us=%lld texture_us=%lld read_us=%lld "
                "operations=%zu batches=%zu fused=%zu textures=%zu uploads=%zu reads=%zu ellipses=%zu pending=%zu\n",
                request.sequence, static_cast<unsigned long long>(request.source),
                static_cast<unsigned long long>(profile.frame), static_cast<unsigned long long>(request.active_us),
                int(profile.failed), int(profile.budgetExceeded), clock,
                static_cast<long long>(profile.timing.frameUs), static_cast<long long>(profile.timing.flushUs),
                static_cast<long long>(profile.timing.textureUs), static_cast<long long>(profile.timing.readUs),
                profile.counts.operations, profile.counts.batches, profile.counts.fused, profile.counts.textures,
                profile.counts.uploads, profile.counts.reads, profile.counts.ellipses, profile.pending);
    std::fflush(stdout);
}

int main(int argc, char** argv) {
    using namespace liveshell_frame;
    using liveshell_prepared::Header;
    auto& trace = liveshell_prepared::source_transition_trace();
    trace.event("startup");
    std::printf("selected_server event=source_transition_trace available=%d bytes_max=12288 mode=%s file_reason=%s file_errno=%d\n",
        int(trace.available()), trace.mode(), trace.file_reason(), trace.file_error());
    std::fflush(stdout);
    unsigned seconds = 0;
    std::string directory;
#ifdef LIVESHELL_PS5_OFFSCREEN_PROBE
    (void)argc; (void)argv;
    directory = "/data/LiveShell/video/.content/.gpu";
    std::printf("selected_server network_init=0x%08x\n", sceNetInit());
#else
    if (argc != 3) { std::fprintf(stderr, "Usage: selected_frame_server seconds(1..3600) snapshot-directory\n");
        trace.event("exit_failure", "argument_count"); return 2; }
    char* tail = nullptr; errno = 0;
    const auto parsed = std::strtoul(argv[1], &tail, 10);
    if (errno || tail == argv[1] || *tail || parsed < 1 || parsed > 3600) {
        trace.event("exit_failure", "invalid_duration"); return 2;
    }
    seconds = unsigned(parsed); directory = argv[2];
    if (directory.empty() || directory.size() > 2048 || directory.find('\0') != std::string::npos) {
        trace.event("exit_failure", "invalid_directory"); return 2;
    }
#endif
    const int listener = socket(AF_INET, SOCK_STREAM, 0);
    if (listener < 0) { trace.event("exit_failure", "listener_socket"); return 2; }
    const int one = 1;
    const auto address = loopback_address(9052);
    if (!nonblocking(listener) || setsockopt(listener, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one)) ||
        bind(listener, reinterpret_cast<const sockaddr*>(&address), sizeof(address)) || listen(listener, 1)) {
        trace.event("exit_failure", "listener_setup"); close(listener); return 2;
    }
    const auto start = monotonic_us();
    if (!start) { trace.event("exit_failure", "monotonic_clock"); close(listener); return 2; }
    const auto end = seconds ? start + std::uint64_t(seconds) * 1000000 : UINT64_MAX;
    std::uint64_t frames = 0, rejected = 0, unavailable = 0, connections = 0, previousFrame = 0;
    unsigned diagnosticFailures = 0;
    constexpr unsigned sourcesToSample = 2;
    constexpr unsigned samplesPerSource = 8;
    struct { std::uint64_t source = 0; unsigned samples = 0; } stageSources[sourcesToSample];
    unsigned stageSamples = 0;
    liveshell_prepared::SelectedSceneRenderer renderer;
    bool okay = true;
    std::printf("selected_server event=ready protocol=2 port=9052 loopback_only=1 demand_driven=1 seconds=%u\n", seconds);
    std::fflush(stdout);
    while (monotonic_us() < end) {
        // Finite idle waits keep an unbounded helper asleep without arithmetic
        // against an infinite I/O deadline. Idle never initializes the GPU.
        pollfd pending{listener, POLLIN, 0};
        const int available = poll(&pending, 1, 1000);
        if (available < 0 && errno == EINTR) continue;
        if (available < 0 || (pending.revents & (POLLERR | POLLNVAL | POLLHUP))) {
            trace.event("terminal", "listener_poll"); okay = false; break;
        }
        if (!available || !(pending.revents & POLLIN)) continue;
        sockaddr_in peer{}; socklen_t peerSize = sizeof(peer);
        const int client = accept(listener, reinterpret_cast<sockaddr*>(&peer), &peerSize);
        if (client < 0) { if (errno == EAGAIN || errno == EINTR) continue;
            trace.event("terminal", "listener_accept"); okay = false; break;
        }
        if (peerSize != sizeof(peer) || peer.sin_family != AF_INET || ntohl(peer.sin_addr.s_addr) != INADDR_LOOPBACK ||
            !nonblocking(client) || setsockopt(client, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one))) {
            close(client); ++rejected; continue;
        }
        ++connections;
        std::uint32_t lastSequence = 0;
        bool compactScene = false;
        for (;;) {
            const auto now = monotonic_us();
            if (!now || now >= end) break;
            std::uint8_t wire[liveshell_prepared::header_bytes]{};
            const auto receiveEnd = std::min(end, now + 2000000);
            if (!transfer(client, wire, sizeof(wire), false, receiveEnd)) break;
            if (!lastSequence && !compactScene && liveshell_prepared::is_compact_scene_control(wire, false)) {
                liveshell_prepared::encode_compact_scene_control(wire, true);
                if (!transfer(client, wire, sizeof(wire), true, receiveEnd)) break;
                compactScene = true;
                continue;
            }
            Header request;
            if (!liveshell_prepared::decode_request(wire, sizeof(wire), request) || request.sequence <= lastSequence) {
                ++rejected; break;
            }
            // Decode the bounded fixed header before allocating the value body.
            std::vector<std::uint8_t> body(request.bytes);
            if (!transfer(client, body.data(), body.size(), false, receiveEnd)) break;
            if (!compactScene && liveshell_prepared::is_compact_scene_body(body.data(), body.size())) {
                ++rejected; break;
            }
            const auto due = previousFrame + 34000;
            while (monotonic_us() < due && monotonic_us() < end) {
                timespec delay{0, 1000000}; nanosleep(&delay, nullptr);
            }
            if (monotonic_us() >= end) break;
            previousFrame = monotonic_us();
            liveshell_scene_source::Descriptor source;
            std::string error;
            const bool haveSource = read_source(directory, source, error);
            // Allow eight attempts each for the first two selected sources.
            // Stale IDs and missing descriptors never consume a source slot.
            unsigned sample = 0;
            if (stageSamples < sourcesToSample * samplesPerSource && haveSource &&
                source.id == request.source) {
                for (auto& capture : stageSources) {
                    if (capture.source == 0) capture.source = source.id;
                    if (capture.source != source.id) continue;
                    if (capture.samples < samplesPerSource) {
                        sample = ++capture.samples;
                        ++stageSamples;
                    }
                    break;
                }
            }
            const bool sampleStages = sample != 0;
            const auto descriptorRead = sampleStages ? monotonic_us() : 0;
            liveshell_prepared::SelectedSceneRenderer::StageTiming timing;
            timing.measureSourceTexture = sample == 2;
            const unsigned status = haveSource ?
                renderer.render(request, body.data(), body.size(), source, directory, error,
                                sampleStages ? &timing : nullptr, log_web_profile) : 1;
            if (status && haveSource && source.id == request.source && diagnosticFailures < 8) {
                ++diagnosticFailures;
                std::printf("selected_server event=render_failure seq=%u source=%llu status=%u frames=%llu reason=%.240s\n",
                    request.sequence, static_cast<unsigned long long>(request.source), status,
                    static_cast<unsigned long long>(frames), error.c_str());
                std::fflush(stdout);
                trace.event("render_failure", error.c_str());
            }
            Header response = request; response.assets = 0; response.status = std::uint16_t(status);
            response.bytes = status ? 0 : std::uint32_t(request.width) * request.height * 4;
            if (!liveshell_prepared::encode_response(response, wire, sizeof(wire))) {
                trace.event("terminal", "response_encode"); okay = false; break;
            }
            const auto sendStart = monotonic_us();
            const auto sendEnd = std::min(end, sendStart + 2000000);
            const bool sent = transfer(client, wire, sizeof(wire), true, sendEnd) &&
                (status || transfer(client, renderer.pixels(), response.bytes, true, sendEnd));
            if (haveSource && source.id == request.source) trace.stage(sent ? "response_sent" : "response_send_failed");
            if (sampleStages) {
                const auto sendDone = monotonic_us();
                std::printf("selected_server event=stage_timing sample=%u seq=%u source=%llu status=%u sent=%d source_reload=%d "
                            "descriptor_us=%lld validation_us=%lld source_prepare_us=%lld target_begin_us=%lld "
                            "drawer_init_us=%lld draw_us=%lld source_texture_us=%lld readback_us=%lld send_us=%lld total_us=%lld\n",
                    sample, request.sequence, static_cast<unsigned long long>(request.source), status, int(sent),
                    int(timing.sourceReload), elapsed_us(previousFrame, descriptorRead), elapsed_us(descriptorRead, timing.validated),
                    elapsed_us(timing.validated, timing.sourcePrepared), elapsed_us(timing.sourcePrepared, timing.targetBegun),
                    elapsed_us(timing.targetBegun, timing.drawerInitialized), elapsed_us(timing.drawerInitialized, timing.drawn),
                    timing.drawn ? static_cast<long long>(timing.sourceTextureUs) : -1LL,
                    elapsed_us(timing.drawn, timing.readBack), elapsed_us(sendStart, sendDone), elapsed_us(previousFrame, sendDone));
            }
            if (!sent) {
                if (sampleStages) std::fflush(stdout);
                break;
            }
            lastSequence = request.sequence;
            if (!status) ++frames;
            else if (status == 1) ++unavailable;
            else ++rejected;
            // No per-frame or per-connection steady-state logging. These first
            // eight outcomes are bounded independently of the helper lifetime.
            if (frames + unavailable + rejected <= 8) {
                std::printf("selected_server event=response seq=%u source=%llu status=%u bytes=%u gpu_passes=%u cpu_layers=%u reason=%s\n", request.sequence,
                    static_cast<unsigned long long>(request.source), status, response.bytes,
                    status ? 0u : renderer.gpu_effect_passes(), status ? 0u : renderer.cpu_effect_layers(), error.empty() ? "none" : error.c_str());
            }
            if (sampleStages && !status && source.kind == liveshell_scene_source::Descriptor::Web) {
                std::printf("selected_server event=web_canvas seq=%u source=%llu operations=%zu fused=%zu ellipses=%zu\n",
                    request.sequence,static_cast<unsigned long long>(request.source),
                    renderer.web_operations(),renderer.web_fused(),renderer.web_ellipses());
            }
            if (sampleStages || frames + unavailable + rejected <= 8) std::fflush(stdout);
            if (renderer.terminal_failure()) { okay = false; break; }
        }
        close(client);
        if (!okay) break;
    }
    close(listener);
    const bool cleaned = renderer.cleanup();
    trace.event(okay && cleaned ? "normal_exit" : "exit_failure", cleaned ? "loop_finished" : "cleanup_failed");
    std::printf("selected_server result=%s frames=%llu unavailable=%llu rejected=%llu connections=%llu cleanup=%d\n",
        okay && cleaned ? "PASS" : "FAIL", static_cast<unsigned long long>(frames), static_cast<unsigned long long>(unavailable),
        static_cast<unsigned long long>(rejected), static_cast<unsigned long long>(connections), int(cleaned));
    std::fflush(stdout);
    return okay && cleaned ? 0 : 1;
}
