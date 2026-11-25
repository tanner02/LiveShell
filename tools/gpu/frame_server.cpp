// Experimental standalone, demand-driven GPU frame producer. GPL-3.0-or-later.
#include "../../src/liveshell_frame_protocol.hpp"
#include "../../src/liveshell_frame_io.hpp"
#ifdef LIVESHELL_GPU_SCENE_PROBE
#include "scene_frame_renderer.hpp"
#else
#include "frame_renderer.hpp"
#endif
#ifdef LIVESHELL_GPU_SOURCE_ACCESS_PROBE
#include "scene_source_access_probe.hpp"
#endif
#include <cstdio>
#include <cstdlib>
#include <netinet/tcp.h>
#ifdef LIVESHELL_GPU_NATIVE_PACING_TRACE
#include "native_pacing_trace.hpp"
#endif

#ifdef LIVESHELL_PS5_OFFSCREEN_PROBE
// Ordinary networking initialization and socket API from libSceNet.
extern "C" int sceNetInit(void);
extern "C" int sceNetSocket(const char*, int, int, int);
extern "C" int sceNetSocketClose(int);
#endif

int main(int argc, char** argv) {
    using namespace liveshell_frame;
    constexpr unsigned port = 9052;
    unsigned seconds = 600;
#ifndef LIVESHELL_PS5_OFFSCREEN_PROBE
    if (argc != 2) { std::fprintf(stderr, "Usage: frame_server seconds(1..3600)\n"); return 2; }
    char* tail = nullptr;
    errno = 0;
    const auto parsed = std::strtoul(argv[1], &tail, 10);
    if (errno || tail == argv[1] || *tail || parsed < 1 || parsed > 3600) return 2;
    seconds = unsigned(parsed);
#else
    (void)argc; (void)argv;
#ifdef LIVESHELL_GPU_SOURCE_ACCESS_PROBE
    liveshell_gpu_scene::run_source_access_probe();
    std::fflush(stdout);
#endif
    std::printf("frame_server network_init=0x%08x\n", sceNetInit()); std::fflush(stdout);
#endif
    const int server = socket(AF_INET, SOCK_STREAM, 0);
    if (server < 0) {
        std::perror("frame_server POSIX socket");
#ifdef LIVESHELL_PS5_OFFSCREEN_PROBE
        const int direct = sceNetSocket("LiveShellFrameProbe", AF_INET, SOCK_STREAM, 0);
        std::printf("frame_server direct_sce_socket=%d\n", direct);
        if (direct >= 0) std::printf("frame_server direct_sce_close=%d\n", sceNetSocketClose(direct));
        std::fflush(stdout);
#endif
        return 2;
    }
    if (!nonblocking(server)) {
        std::perror("frame_server POSIX nonblocking setup"); close(server); return 2;
    }
    const int reuse = 1;
    if (setsockopt(server, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse))) {
        std::perror("frame_server socket options"); close(server); return 2;
    }
    const auto address = loopback_address(port);
    if (bind(server, reinterpret_cast<const sockaddr*>(&address), sizeof(address)) || listen(server, 1)) {
        std::perror("frame_server bind/listen"); close(server); return 2;
    }
    const auto start = monotonic_us();
    if (!start) { close(server); return 2; }
    const auto end = start + uint64_t(seconds) * 1000000;
    uint64_t frames = 0, connections = 0, rejected = 0, previous_frame = 0, bytes = 0;
#ifdef LIVESHELL_GPU_NATIVE_PACING_TRACE
    using NativeTrace = liveshell_native_pacing::NativeTrace;
    static NativeTrace pacing;
    uint64_t previous_record_end = 0;
#endif
    bool okay = true;
#ifdef LIVESHELL_GPU_SCENE_PROBE
    SceneFrameRenderer renderer;
#else
    GpuRenderer renderer;
#endif
    std::printf("frame_server event=ready port=%u loopback_only=1 seconds=%u\n", port, seconds); std::fflush(stdout);
    while (monotonic_us() < end) {
        if (!wait_fd(server, POLLIN, end)) break;
        sockaddr_in peer{}; socklen_t peer_size = sizeof(peer);
        const int client = accept(server, reinterpret_cast<sockaddr*>(&peer), &peer_size);
        if (client < 0) { if (errno == EAGAIN || errno == EINTR) continue; okay = false; break; }
        if (ntohl(peer.sin_addr.s_addr) != INADDR_LOOPBACK || !nonblocking(client)) { close(client); ++rejected; continue; }
        // Response headers and final payload fragments must not wait for the
        // peer's delayed ACK. This applies only to this owned frame connection.
        const int no_delay = 1;
        int actual_no_delay = 0;
        socklen_t no_delay_size = sizeof(actual_no_delay);
        const int set_no_delay = setsockopt(client, IPPROTO_TCP, TCP_NODELAY, &no_delay, sizeof(no_delay));
        const int get_no_delay = set_no_delay == 0 ?
            getsockopt(client, IPPROTO_TCP, TCP_NODELAY, &actual_no_delay, &no_delay_size) : -1;
        if (set_no_delay != 0 || get_no_delay != 0 || no_delay_size != sizeof(actual_no_delay) || actual_no_delay == 0) {
            std::fprintf(stderr, "frame_server tcp_nodelay failed set=%d get=%d value=%d size=%u errno=%d\n",
                         set_no_delay, get_no_delay, actual_no_delay, unsigned(no_delay_size), errno);
            close(client); okay = false; break;
        }
        std::printf("frame_server tcp_nodelay verified=1 value=%d\n", actual_no_delay);
        std::fflush(stdout);
        ++connections;
        uint32_t last_sequence = 0;
        uint64_t last_time = 0;
        while (monotonic_us() < end) {
            uint8_t wire[request_size]{};
            const auto now = monotonic_us();
            const auto deadline = now + 2000000 < end ? now + 2000000 : end;
            if (!transfer(client, wire, sizeof(wire), false, deadline)) break;
            Request request{};
            if (!decode_request(wire, sizeof(wire), request) ||
                request.sequence <= last_sequence || request.active_us < last_time) { ++rejected; break; }
#ifdef LIVESHELL_GPU_NATIVE_PACING_TRACE
            const auto received = monotonic_us();
            pacing.observe(now);
            liveshell_native_pacing::Record timing{};
            timing.at = now;
            timing.active_us = request.active_us;
            timing.sequence = request.sequence;
            timing.receive_us = NativeTrace::span(now, received);
            timing.between_us = previous_record_end ? NativeTrace::span(previous_record_end, now) : 0;
            const auto finish_timing = [&]() {
                const auto finished = monotonic_us();
                pacing.record(timing, finished);
                previous_record_end = finished;
            };
#endif
            // Backpressure: one frame at a time, never a catch-up rendering burst.
            const auto due = previous_frame + 34000;
            while (monotonic_us() < due && monotonic_us() < end) {
                timespec delay{0, 1000000}; nanosleep(&delay, nullptr);
            }
            if (monotonic_us() >= end) {
#ifdef LIVESHELL_GPU_NATIVE_PACING_TRACE
                timing.throttle_us = NativeTrace::span(received, monotonic_us());
                timing.flags |= 64u; // Runtime limit before rendering.
                finish_timing();
#endif
                break;
            }
            previous_frame = monotonic_us();
#ifdef LIVESHELL_GPU_NATIVE_PACING_TRACE
            timing.throttle_us = NativeTrace::span(received, previous_frame);
            const bool rendered = renderer.render(request);
            timing.render_us = NativeTrace::span(previous_frame, monotonic_us());
            if (!rendered) { timing.flags |= 4u; finish_timing(); okay = false; break; }
#else
            if (!renderer.render(request)) { okay = false; break; }
#endif
            Response response{};
            response.sequence = request.sequence; response.width = request.width; response.height = request.height;
            response.frame_bytes = uint32_t(request.width) * uint32_t(request.height) * 4;
            uint8_t reply[response_size]{};
            if (!encode_response(response, reply, sizeof(reply))) {
#ifdef LIVESHELL_GPU_NATIVE_PACING_TRACE
                timing.flags |= 8u;
                finish_timing();
#endif
                okay = false; break;
            }
            const auto transfer_deadline = monotonic_us() + 2000000;
#ifdef LIVESHELL_GPU_NATIVE_PACING_TRACE
            const auto header_start = monotonic_us();
            const bool header_sent = transfer(client, reply, sizeof(reply), true, transfer_deadline);
            const auto header_done = monotonic_us();
            timing.header_us = NativeTrace::span(header_start, header_done);
            if (!header_sent) { timing.flags |= 16u; finish_timing(); break; }
            const bool body_sent = transfer(client, renderer.pixels(), response.frame_bytes, true, transfer_deadline);
            timing.body_us = NativeTrace::span(header_done, monotonic_us());
            if (!body_sent) { timing.flags |= 32u; finish_timing(); break; }
#else
            if (!transfer(client, reply, sizeof(reply), true, transfer_deadline) ||
                !transfer(client, renderer.pixels(), response.frame_bytes, true, transfer_deadline)) break;
#endif
            ++frames; bytes += response.frame_bytes; last_sequence = request.sequence; last_time = request.active_us;
#ifdef LIVESHELL_GPU_NATIVE_PACING_TRACE
            const auto log_start = monotonic_us();
#endif
            if (frames <= 8 || frames % 30 == 0) {
                std::printf("frame_server event=frame count=%llu seq=%u dimensions=%ux%u active_us=%llu bytes=%u\n",
                    static_cast<unsigned long long>(frames), request.sequence, request.width, request.height,
                    static_cast<unsigned long long>(request.active_us), response.frame_bytes); std::fflush(stdout);
            }
#ifdef LIVESHELL_GPU_NATIVE_PACING_TRACE
            if (frames <= 8 || frames % 30 == 0) {
                timing.flags |= 2u;
                timing.log_us = NativeTrace::span(log_start, monotonic_us());
            }
            timing.flags |= 1u; // Completed response, including ordinary logging.
            finish_timing();
#endif
        }
        close(client);
#ifdef LIVESHELL_GPU_NATIVE_PACING_TRACE
        // No trace formatting or writes between visible requests. Normal demand
        // cancellation closes the client before this bounded one-shot export.
        pacing.finish(monotonic_us());
        pacing.export_to([](const char* line) { std::printf("%s\n", line); });
        std::fflush(stdout);
#endif
        if (!okay) break;
    }
    close(server);
    const bool cleaned = renderer.cleanup();
    if (!cleaned) okay = false;
    std::printf("frame_server result=%s frames=%llu bytes=%llu connections=%llu rejected=%llu cleanup=%s\n",
        okay ? "PASS" : "FAIL", static_cast<unsigned long long>(frames), static_cast<unsigned long long>(bytes),
        static_cast<unsigned long long>(connections), static_cast<unsigned long long>(rejected), cleaned ? "PASS" : "FAIL");
    std::fflush(stdout);
    return okay ? 0 : 1;
}
