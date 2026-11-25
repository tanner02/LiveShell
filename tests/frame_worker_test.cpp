#include "../src/liveshell_frame_worker.hpp"
#include <cassert>
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <functional>
#include <thread>
#include <vector>

using namespace liveshell_frame;
using namespace std::chrono_literals;

template<class Predicate> void eventually(Predicate predicate, int ms = 3000) {
    const auto until = std::chrono::steady_clock::now() + std::chrono::milliseconds(ms);
    while (!predicate()) {
        assert(std::chrono::steady_clock::now() < until);
        std::this_thread::sleep_for(1ms);
    }
}

struct Server {
    int listener;
    std::uint16_t port;
    std::atomic<bool> stopping{false};
    std::atomic<int> connections{0}, requests{0};
    std::thread thread;
    explicit Server(std::function<void(int, Request, int)> serve) {
        listener = socket(AF_INET, SOCK_STREAM, 0);
        assert(listener >= 0);
        auto address = loopback_address(0);
        assert(bind(listener, reinterpret_cast<sockaddr*>(&address), sizeof(address)) == 0);
        socklen_t size = sizeof(address);
        assert(getsockname(listener, reinterpret_cast<sockaddr*>(&address), &size) == 0);
        port = ntohs(address.sin_port);
        assert(listen(listener, 8) == 0);
        thread = std::thread([this, serve] {
            while (!stopping.load()) {
                pollfd p{listener, POLLIN, 0};
                if (poll(&p, 1, 20) <= 0) continue;
                const int fd = accept(listener, nullptr, nullptr);
                assert(fd >= 0);
                assert(nonblocking(fd));
                ++connections;
                while (!stopping.load()) {
                    std::uint8_t header[32];
                    if (!transfer(fd, header, 32, false, monotonic_us() + 1000000)) break;
                    Request request{};
                    assert(decode_request(header, 32, request));
                    const int index = ++requests;
                    serve(fd, request, index);
                }
                close(fd);
            }
        });
    }
    ~Server() {
        stopping.store(true);
        thread.join();
        close(listener);
    }
};

bool send_header(int fd, const Request& r, std::uint32_t seq, bool oversized = false,
                 bool fragmented = false) {
    Response response{seq, r.width, r.height, std::uint32_t(r.width) * r.height * 4};
    std::uint8_t bytes[32];
    assert(encode_response(response, bytes, sizeof(bytes)));
    if (oversized) detail::write(bytes + 16, max_frame_bytes + 1, 4);
    for (std::size_t i = 0; i < 32;) {
        const std::size_t count = fragmented ? 1 : 32;
        if (!transfer(fd, bytes + i, count, true, monotonic_us() + 1000000)) return false;
        i += count;
    }
    return true;
}
void frame(int fd, const Request& r, std::uint8_t value, bool fragments = false) {
    if (!send_header(fd, r, r.sequence, false, fragments)) return;
    std::vector<std::uint8_t> pixels(std::size_t(r.width) * r.height * 4, value);
    for (std::size_t i = 0; i < pixels.size();) {
        const auto count = fragments ? std::min<std::size_t>(997, pixels.size() - i) : pixels.size();
        if (!transfer(fd, pixels.data() + i, count, true, monotonic_us() + 1000000)) return;
        i += count;
    }
}
void submit(Worker& worker, std::uint64_t active) {
    eventually([&] { return worker.submit(320, 180, active); });
}
FrameView get(Worker& worker) {
    FrameView view;
    eventually([&] { return worker.acquire(view); });
    return view;
}
void check(const FrameView& view, std::uint8_t value) {
    assert(view.width == 320 && view.height == 180 && view.bytes == 320 * 180 * 4);
    assert(view.pixels && view.slot >= 0);
    for (std::uint32_t i = 0; i < view.bytes; ++i) assert(view.pixels[i] == value);
}

void normal_and_leases() {
    Server server([](int fd, Request r, int n) { frame(fd, r, std::uint8_t(n), true); });
    Worker worker(server.port);
    assert(!worker.submit(320, 180, 0));
    assert(worker.start());
    assert(!worker.start());
    assert(!worker.submit(1, 1, 0));
    assert(!worker.submit(320, 180, UINT64_MAX));
    assert(!worker.submit(320, 180, 0, 2));
    submit(worker, 10);
    auto first = get(worker);
    check(first, 1);
    assert(first.sequence == 1);
    assert(worker.requests_sent() == 1 && worker.frames_received() == 1);
    for (int n = 2; n <= 5; ++n) {
        submit(worker, 10 + n);
        auto next = get(worker);
        check(next, std::uint8_t(n));
        check(first, 1); // Held storage must never become a write destination.
        worker.release(next);
        assert(next.slot == -1 && next.pixels == nullptr);
    }
    submit(worker, 20);
    auto second = get(worker);
    check(second, 6);
    submit(worker, 21);
    std::this_thread::sleep_for(80ms);
    assert(server.requests.load() == 6);
    check(first, 1);
    check(second, 6);
    worker.release(second);
    worker.release(first);
    // A source clock reset reconnects and resets the wire sequence.
    submit(worker, 1);
    auto reset = get(worker);
    assert(reset.sequence == 1 && server.connections.load() == 2);
    worker.release(reset);
    worker.stop();
    assert(worker.status() == Status::Stopped);
}

void latest_pending_and_ready_cancel() {
    std::atomic<bool> unblock{false};
    std::atomic<bool> first_request{false};
    std::atomic<std::uint64_t> second_active{0};
    Server server([&](int fd, Request r, int n) {
        if (n == 1) {
            first_request.store(true);
            eventually([&] { return unblock.load(); });
        } else {
            assert(n == 2);
            second_active.store(r.active_us);
        }
        frame(fd, r, std::uint8_t(n));
    });
    Worker worker(server.port);
    assert(worker.start());
    submit(worker, 1);
    eventually([&] { return first_request.load(); });
    for (int n = 2; n <= 100; ++n) submit(worker, n);
    unblock.store(true);
    eventually([&] { return second_active.load() != 0; });
    assert(second_active.load() == 100);
    // Leave both frames READY and allow the consumer to select the newest.
    std::this_thread::sleep_for(80ms);
    auto newest = get(worker);
    check(newest, 2);
    worker.cancel();
    assert(newest.generation != worker.generation());
    check(newest, 2); // Cancellation does not revoke physical lease ownership.
    worker.release(newest);
    FrameView empty;
    assert(!worker.acquire(empty));
    std::this_thread::sleep_for(80ms);
    assert(server.requests.load() == 2);
    worker.stop();
}

void rejected_frames() {
    for (int kind = 0; kind != 3; ++kind) {
        Server server([kind](int fd, Request r, int) {
            if (kind == 0) {
                send_header(fd, r, r.sequence);
                std::uint8_t partial[7]{};
                transfer(fd, partial, sizeof(partial), true, monotonic_us() + 1000000);
                shutdown(fd, SHUT_WR);
            } else {
                send_header(fd, r, r.sequence + (kind == 1), kind == 2);
            }
        });
        Worker worker(server.port);
        assert(worker.start());
        submit(worker, 0);
        eventually([&] { return worker.status() == Status::Unavailable; });
        FrameView view;
        assert(!worker.acquire(view));
        assert(worker.requests_sent() == 1 && worker.frames_received() == 0);
        worker.stop();
    }
}

void cancellation_and_timing() {
    std::atomic<bool> body_started{false}, disconnected{false};
    Server server([&](int fd, Request r, int n) {
        if (n != 1) { frame(fd, r, 77); return; }
        assert(send_header(fd, r, r.sequence));
        std::uint8_t partial[7]{};
        assert(transfer(fd, partial, sizeof(partial), true, monotonic_us() + 1000000));
        body_started.store(true);
        eventually([&] {
            std::uint8_t byte;
            const auto count = recv(fd, &byte, 1, 0);
            return count == 0;
        });
        disconnected.store(true);
    });
    Worker worker(server.port);
    assert(worker.start());
    submit(worker, 0);
    eventually([&] { return body_started.load(); });
    auto begin = std::chrono::steady_clock::now();
    // This loop's time must be independent of a stalled body transfer.
    for (int i = 0; i < 1000; ++i) {
        worker.submit(320, 180, 1);
        FrameView view;
        assert(!worker.acquire(view));
    }
    const auto old = worker.generation();
    worker.cancel();
    assert(worker.generation() == old + 1);
    assert(std::chrono::steady_clock::now() - begin < 200ms);
    eventually([&] { return disconnected.load(); });
    std::this_thread::sleep_for(300ms);
    assert(server.requests.load() == 1); // cancel never schedules another request.
    FrameView empty;
    assert(!worker.acquire(empty));
    submit(worker, 2);
    auto next = get(worker);
    check(next, 77);
    assert(next.generation == old + 1 && next.sequence == 1);
    worker.release(next);
    worker.cancel();
    worker.stop();
}

void stop_and_backoff() {
    Server slow([](int, Request, int) { std::this_thread::sleep_for(500ms); });
    Worker worker(slow.port);
    assert(worker.start());
    submit(worker, 0);
    eventually([&] { return slow.requests.load() == 1; });
    auto begin = std::chrono::steady_clock::now();
    worker.stop();
    assert(std::chrono::steady_clock::now() - begin < 200ms);

    Server bad([](int fd, Request r, int) { send_header(fd, r, r.sequence + 1); });
    Worker retry(bad.port);
    assert(retry.start());
    begin = std::chrono::steady_clock::now();
    while (std::chrono::steady_clock::now() - begin < 900ms) {
        retry.submit(320, 180, 0);
        std::this_thread::sleep_for(1ms);
    }
    assert(bad.connections.load() >= 2 && bad.connections.load() <= 4);
    retry.cancel();
    std::this_thread::sleep_for(300ms);
    const int count = bad.connections.load();
    std::this_thread::sleep_for(300ms);
    assert(bad.connections.load() == count);
    retry.stop();
}

void stopped_worker_rejects_unclaimed_ready_frame() {
    Server server([](int fd, Request r, int) { frame(fd, r, 91); });
    Worker worker(server.port);
    assert(worker.start());
    submit(worker, 0);
    // Leave a complete frame READY: no consumer lease exists when stop frees
    // the backing buffers. A later acquire must never expose that storage.
    eventually([&] { return worker.status() == Status::Ready; });
    assert(worker.frames_received() == 1);
    worker.stop();
    FrameView view;
    assert(!worker.acquire(view));
    assert(view.slot == -1 && view.pixels == nullptr && view.bytes == 0);
    assert(!worker.submit(320, 180, 1));
}

int main() {
    normal_and_leases();
    rejected_frames();
    latest_pending_and_ready_cancel();
    cancellation_and_timing();
    stop_and_backoff();
    stopped_worker_rejects_unclaimed_ready_frame();
    std::puts("frame worker tests passed");
}
