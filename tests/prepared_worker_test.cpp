#include "../src/liveshell_prepared_worker.hpp"
#include <cassert>
#include <chrono>
#include <functional>
#include <iostream>
#include <thread>

using namespace liveshell_prepared;
using liveshell_frame::transfer;
using namespace std::chrono_literals;
template<class P> void eventually(P predicate) {
    const auto end = std::chrono::steady_clock::now() + 5s;
    while (!predicate()) { assert(std::chrono::steady_clock::now() < end); std::this_thread::sleep_for(1ms); }
}
struct Server {
    int listener; std::uint16_t port; std::thread thread;
    std::atomic<bool> stopping{false}, compact{false};
    std::atomic<unsigned> received{0}, probes{0};
    explicit Server(std::function<void(int, Header, const std::vector<std::uint8_t>&, unsigned)> serve) {
        listener = socket(AF_INET, SOCK_STREAM, 0); assert(listener >= 0);
        auto address = loopback_address(0);
        assert(!bind(listener, reinterpret_cast<sockaddr*>(&address), sizeof(address)));
        socklen_t size = sizeof(address); assert(!getsockname(listener, reinterpret_cast<sockaddr*>(&address), &size));
        port = ntohs(address.sin_port); assert(!listen(listener, 8));
        thread = std::thread([&, serve] {
            while (!stopping) {
                pollfd p{listener, POLLIN, 0}; if (poll(&p, 1, 20) <= 0) continue;
                const int fd = accept(listener, nullptr, nullptr); assert(fd >= 0 && nonblocking(fd));
                while (!stopping) {
                    std::uint8_t bytes[header_bytes]{};
                    if (!transfer(fd, bytes, sizeof(bytes), false, monotonic_us() + 1000000)) break;
                    if (is_compact_scene_control(bytes, false)) {
                        ++probes;
                        if (!compact) break;
                        encode_compact_scene_control(bytes, true);
                        if (!transfer(fd, bytes, sizeof(bytes), true, monotonic_us() + 1000000)) break;
                        continue;
                    }
                    Header h; assert(decode_request(bytes, sizeof(bytes), h));
                    std::vector<std::uint8_t> body(h.bytes);
                    if (!transfer(fd, body.data(), body.size(), false, monotonic_us() + 1000000)) break;
                    serve(fd, h, body, ++received);
                }
                close(fd);
            }
        });
    }
    ~Server() { stopping = true; thread.join(); close(listener); }
};
static void reply(int fd, Header h, std::uint8_t color, bool fragments = false) {
    h.assets = 0; h.bytes = std::uint32_t(h.width) * h.height * 4;
    std::uint8_t wire[header_bytes]; assert(encode_response(h, wire, sizeof(wire)));
    for (std::size_t at = 0; at < sizeof(wire);) {
        const std::size_t n = fragments ? 1 : sizeof(wire);
        if (!transfer(fd, wire + at, n, true, monotonic_us() + 1000000)) return;
        at += n;
    }
    std::vector<std::uint8_t> pixels(h.bytes, color);
    transfer(fd, pixels.data(), pixels.size(), true, monotonic_us() + 1000000);
}
static void reject(int fd, Header h, std::uint16_t status) {
    h.assets = 0; h.status = status; h.bytes = 0;
    std::uint8_t wire[header_bytes]; assert(encode_response(h, wire, sizeof(wire)));
    transfer(fd, wire, sizeof(wire), true, monotonic_us() + 1000000);
}
static Header header(std::uint64_t source = 1, std::uint64_t active = 0, std::uint32_t count = 80) {
    return {0, source, 320, 180, 1, 0, count, active};
}
static void submit(Worker& worker, Header h, std::uint8_t value) {
    std::vector<std::uint8_t> body(h.bytes, value);
    eventually([&] { return worker.submit(h, std::move(body)); }); assert(body.empty());
}
static FrameView get(Worker& worker, std::uint8_t value, std::uint64_t source) {
    FrameView view; eventually([&] { return worker.acquire(view); });
    assert(view.source == source && view.bytes == 320u * 180 * 4);
    for (std::uint32_t i = 0; i < view.bytes; ++i) assert(view.pixels[i] == value);
    return view;
}
static void compact_scene_negotiation() {
    Server server([](int fd, Header h, const auto& body, unsigned n) {
        assert(is_compact_scene_body(body.data(), body.size()) == (n == 3));
        reply(fd, h, std::uint8_t(n));
    });
    Worker worker(server.port);
    assert(worker.start(true) && !worker.compact_scene_available());
    submit(worker, header(1, 100), 1);
    auto view = get(worker, 1, 1);
    worker.release(view);
    assert(server.probes == 1 && !worker.compact_scene_available());

    server.compact = true;
    worker.cancel();
    submit(worker, header(2, 100), 2);
    view = get(worker, 2, 2);
    worker.release(view);
    assert(server.probes == 2 && worker.compact_scene_available());

    const auto submit_compact = [&](std::uint64_t active) {
        std::vector<std::uint8_t> body(80);
        std::memcpy(body.data(), "LSPS", 4);
        protocol_detail::write(body.data() + 4, 1, 2);
        protocol_detail::write(body.data() + 6, compact_scene_flag, 2);
        eventually([&] { return worker.submit(header(2, active), std::move(body)); });
    };
    submit_compact(200);
    view = get(worker, 3, 2);
    worker.release(view);

    // A time rewind reconnects without incrementing the generation. The
    // existing capability must not authorize sending to the replacement peer.
    server.compact = false;
    submit_compact(50);
    eventually([&] { return server.probes == 3 && !worker.compact_scene_available(); });
    submit(worker, header(2, 60), 4);
    view = get(worker, 4, 2);
    worker.release(view);
    assert(worker.requests_sent() == 4 && !worker.rejected_frames(worker.generation()));
    worker.stop();
}
static void normal_and_leases() {
    Server server([](int fd, Header h, const auto& body, unsigned n) {
        assert(body.front() == n && body.back() == n);
        reply(fd, h, std::uint8_t(n), true);
    });
    Worker worker(server.port); assert(worker.start() && !worker.start());
    submit(worker, header(), 1); auto first = get(worker, 1, 1);
    assert(first.active_us == 0 && first.submitted_us > 0 && first.submitted_us <= monotonic_us());
    submit(worker, header(1, 1000), 2); auto second = get(worker, 2, 1);
    assert(second.active_us == 1000 && second.submitted_us >= first.submitted_us && second.submitted_us <= monotonic_us());
    // Both buffers belong to consumer; no third receive can overwrite either.
    submit(worker, header(1, 2000), 3); std::this_thread::sleep_for(40ms);
    assert(first.pixels[0] == 1 && second.pixels[0] == 2 && server.received == 2);
    worker.release(first); worker.release(second);
    submit(worker, header(1, 3000), 3); auto third = get(worker, 3, 1); worker.release(third);
    assert(worker.requests_sent() == 3 && worker.frames_received() == 3 && server.probes == 0);
    worker.stop(); assert(worker.status() == Status::Stopped);
    std::vector<std::uint8_t> body(80, 9); assert(!worker.submit(header(), std::move(body)) && body.size() == 80);
}
static void stale_cancel_and_latest() {
    std::atomic<bool> release{false};
    Server server([&](int fd, Header h, const auto& body, unsigned n) {
        if (n == 1) while (!release) std::this_thread::sleep_for(1ms);
        reply(fd, h, body.front());
    });
    Worker worker(server.port); assert(worker.start());
    submit(worker, header(), 1); eventually([&] { return server.received == 1; });
    worker.cancel(); const auto generation = worker.generation();
    // Cancelled in-flight bytes cannot enter the next source's output lease.
    submit(worker, header(2, 0), 2); release = true;
    auto view = get(worker, 2, 2); assert(view.generation == generation); worker.release(view);
    // A held lease remains valid until release even when cancellation invalidates it.
    submit(worker, header(2, 100), 3); view = get(worker, 3, 2);
    worker.cancel(); assert(view.generation != worker.generation() && view.pixels[0] == 3); worker.release(view);
    worker.stop();
    // Latest pending request replaces intermediate work, without a backlog.
    release = false;
    Server latest([&](int fd, Header h, const auto& body, unsigned n) {
        if (n == 1) while (!release) std::this_thread::sleep_for(1ms);
        reply(fd, h, body.front());
    });
    Worker queue(latest.port); assert(queue.start()); submit(queue, header(), 1);
    eventually([&] { return latest.received == 1; });
    for (std::uint8_t i = 2; i <= 50; ++i) submit(queue, header(1, i), i);
    release = true;
    eventually([&] {
        if (!queue.acquire(view)) return false;
        if (view.pixels[0] == 50) return true;
        assert(view.pixels[0] == 1); queue.release(view); return false;
    });
    queue.release(view); assert(latest.received == 2); queue.stop();
}
static void wrong_response(unsigned mutation) {
    Server server([&](int fd, Header h, const auto&, unsigned n) {
        if (n == 1) {
            if (mutation == 0) ++h.source;
            if (mutation == 1) ++h.active_us;
            if (mutation == 2) ++h.sequence;
            if (mutation == 3) {
                reject(fd, h, 2); return;
            }
            if (mutation == 4 || mutation == 5) {
                h.assets = 0;
                if (mutation == 4) h.bytes = 320 * 180 * 4;
                else { h.status = 2; h.bytes = 0; }
                std::uint8_t wire[header_bytes]; assert(encode_response(h, wire, sizeof(wire)));
                protocol_detail::write(wire + 32, max_frame_bytes + 1, 4);
                transfer(fd, wire, sizeof(wire), true, monotonic_us() + 1000000); return;
            }
        }
        reply(fd, h, std::uint8_t(n));
    });
    Worker worker(server.port); assert(worker.start()); submit(worker, header(), 1);
    eventually([&] { return worker.status() == Status::Unavailable; });
    assert(worker.rejected_frames(worker.generation()) == (mutation == 3 ? 1u : 0u));
    assert(worker.frames_received() == 0); FrameView empty; assert(!worker.acquire(empty));
    submit(worker, header(), 2); auto view = get(worker, 2, 1); worker.release(view); worker.stop();
}
static void renderer_rejections() {
    std::atomic<bool> release_timeout{false};
    std::atomic<bool> release_stale_reply{false};
    Server server([&](int fd, Header h, const auto& body, unsigned n) {
        switch (n) {
            case 1: reject(fd, h, 1); break;
            case 2: assert(shutdown(fd, SHUT_WR) == 0); break;
            case 3:
                while (!release_timeout) std::this_thread::sleep_for(1ms);
                break;
            case 4: ++h.sequence; reject(fd, h, 2); break;
            case 5: reject(fd, h, 2); break;
            case 6: reply(fd, h, body.front()); break;
            case 7: reject(fd, h, 2); break;
            case 8:
                while (!release_stale_reply) std::this_thread::sleep_for(1ms);
                reject(fd, h, 2);
                break;
            case 9: reject(fd, h, 2); break;
            default: assert(false);
        }
    });
    Worker worker(server.port); assert(worker.start());
    const auto generation = worker.generation();
    const auto failed_request = [&](unsigned n, unsigned count) {
        submit(worker, header(1, n), 1);
        eventually([&] { return server.received == n && worker.status() == Status::Unavailable; });
        assert(worker.rejected_frames(generation) == count);
    };
    failed_request(1, 1);
    failed_request(2, 1);
    failed_request(3, 1);
    release_timeout = true;
    failed_request(4, 1);
    failed_request(5, 2);

    submit(worker, header(1, 6), 5);
    auto view = get(worker, 5, 1); worker.release(view);
    assert(worker.rejected_frames(generation) == 0);
    failed_request(7, 1);
    submit(worker, header(1, 8), 1);
    eventually([&] { return server.received == 8; });
    worker.cancel();
    const auto next_generation = worker.generation();
    assert(worker.rejected_frames(generation) == 0 && worker.rejected_frames(next_generation) == 0);
    release_stale_reply = true;
    submit(worker, header(2, 9), 1);
    eventually([&] { return server.received == 9 && worker.status() == Status::Unavailable; });
    assert(worker.rejected_frames(generation) == 0 && worker.rejected_frames(next_generation) == 1);
    worker.stop();
}
static void connection_failure_is_not_a_rejection() {
    const int socket_fd = socket(AF_INET, SOCK_STREAM, 0);
    assert(socket_fd >= 0);
    auto address = loopback_address(0);
    assert(bind(socket_fd, reinterpret_cast<sockaddr*>(&address), sizeof(address)) == 0);
    socklen_t size = sizeof(address);
    assert(getsockname(socket_fd, reinterpret_cast<sockaddr*>(&address), &size) == 0);
    Worker worker(ntohs(address.sin_port));
    assert(worker.start());
    submit(worker, header(), 1);
    eventually([&] { return worker.status() == Status::Unavailable; });
    assert(worker.requests_sent() == 0 && worker.rejected_frames(worker.generation()) == 0);
    worker.stop();
    close(socket_fd);
}
static void limits_and_stop() {
    Server server([](int fd, Header h, const auto& body, unsigned) {
        assert(body.size() == max_body_bytes && body.front() == 8 && body.back() == 8); reply(fd, h, 8);
    });
    Worker worker(server.port); assert(worker.start());
    std::vector<std::uint8_t> bad(79, 1); assert(!worker.submit(header(), std::move(bad)) && bad.size() == 79);
    bad.resize(80); bad.reserve(max_body_bytes + 1);
    assert(!worker.submit(header(), std::move(bad)) && bad.size() == 80 && bad.capacity() > max_body_bytes);
    bad = std::vector<std::uint8_t>(80, 1);
    auto invalid = header(); invalid.source = 0; bad.resize(80);
    assert(!worker.submit(invalid, std::move(bad)) && bad.size() == 80);
    submit(worker, header(1, 0, max_body_bytes), 8); auto view = get(worker, 8, 1); worker.release(view); worker.stop();
    Server hanging([](int, Header, const auto&, unsigned) { std::this_thread::sleep_for(200ms); });
    Worker cancelled(hanging.port); assert(cancelled.start()); submit(cancelled, header(), 1);
    eventually([&] { return hanging.received == 1; });
    const auto start = std::chrono::steady_clock::now(); cancelled.stop();
    assert(std::chrono::steady_clock::now() - start < 150ms);
}
static void rejected_replacement_preserves_pending() {
    std::atomic<bool> release{false};
    Server server([&](int fd, Header h, const auto& body, unsigned n) {
        if (n == 1) while (!release) std::this_thread::sleep_for(1ms);
        assert((n == 1 && body.front() == 11) || (n == 2 && body.front() == 22));
        reply(fd, h, body.front());
    });
    Worker worker(server.port); assert(worker.start());
    submit(worker, header(9), 11); eventually([&] { return server.received == 1; });
    // The worker is waiting on the first response, leaving exactly one valid
    // pending snapshot. Rejected replacements must neither consume their own
    // vectors nor replace that accepted snapshot.
    submit(worker, header(9, 100), 22);
    std::vector<std::uint8_t> bad(79, 33); const auto saved = bad;
    assert(!worker.submit(header(9, 200), std::move(bad)) && bad == saved);
    bad.assign(80, 44); const auto* pointer = bad.data();
    assert(!worker.submit(header(0, 200), std::move(bad)) && bad.size() == 80 && bad.data() == pointer && bad.front() == 44);
    bad.reserve(max_body_bytes + 1); pointer = bad.data(); const auto capacity = bad.capacity();
    assert(!worker.submit(header(9, 200), std::move(bad)) && bad.data() == pointer && bad.capacity() == capacity && bad.front() == 44);
    release = true; FrameView view;
    eventually([&] {
        if (!worker.acquire(view)) return false;
        if (view.pixels[0] == 22) return true;
        assert(view.pixels[0] == 11); worker.release(view); return false;
    });
    assert(view.source == 9 && view.bytes == 320u * 180 * 4);
    for (std::uint32_t i = 0; i < view.bytes; ++i) assert(view.pixels[i] == 22);
    worker.release(view); assert(server.received == 2); worker.stop();
}
int main() {
    normal_and_leases(); stale_cancel_and_latest(); compact_scene_negotiation();
    for (unsigned i = 0; i < 6; ++i) wrong_response(i);
    renderer_rejections(); connection_failure_is_not_a_rejection();
    limits_and_stop(); rejected_replacement_preserves_pending();
    std::cout << "prepared_worker PASS latest/leases/cancel/identity/bounds/recovery/renderer-rejections/rejected-replacement/compact-negotiation\n";
}
