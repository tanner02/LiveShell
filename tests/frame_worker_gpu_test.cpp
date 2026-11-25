// Real loopback Worker + real EGL/GL producer integration; no mock transports.
#include "../src/liveshell_frame_worker.hpp"
#include <atomic>
#include <cassert>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <thread>

namespace {
thread_local bool checking_ui = false;
std::atomic<unsigned> ui_allocations{0};
std::uint64_t max_ui_us = 0;
std::uint64_t pixel_checks = 0;
struct UiCall {
    std::uint64_t start = liveshell_frame::monotonic_us();
    UiCall() { checking_ui = true; }
    ~UiCall() {
        checking_ui = false;
        const auto elapsed = liveshell_frame::monotonic_us() - start;
        if (elapsed > max_ui_us) max_ui_us = elapsed;
    }
};
} // namespace

extern "C" {
void* __real_malloc(std::size_t);
void* __real_calloc(std::size_t, std::size_t);
void* __real_realloc(void*, std::size_t);
void* __wrap_malloc(std::size_t bytes) {
    if (checking_ui) ++ui_allocations;
    return __real_malloc(bytes);
}
void* __wrap_calloc(std::size_t count, std::size_t bytes) {
    if (checking_ui) ++ui_allocations;
    return __real_calloc(count, bytes);
}
void* __wrap_realloc(void* pointer, std::size_t bytes) {
    if (checking_ui) ++ui_allocations;
    return __real_realloc(pointer, bytes);
}
}

namespace {
using namespace liveshell_frame;
using namespace std::chrono_literals;
bool acquire(Worker& worker, FrameView& view) {
    UiCall guard;
    return worker.acquire(view);
}
void release(Worker& worker, FrameView& view) {
    UiCall guard;
    worker.release(view);
    assert(view.slot == -1 && !view.pixels);
}
void cancel(Worker& worker) { UiCall guard; worker.cancel(); }
void demand(Worker& worker, std::uint64_t active) {
    // Retry only a busy queue mutex, within this one explicit demand tick.
    const auto deadline = monotonic_us() + 100000;
    for (;;) {
        bool accepted;
        { UiCall guard; accepted = worker.submit(1920, 1080, active); }
        if (accepted) return;
        assert(monotonic_us() < deadline);
        std::this_thread::yield();
    }
}
FrameView receive(Worker& worker) {
    FrameView view;
    const auto deadline = monotonic_us() + 2500000;
    while (!acquire(worker, view)) {
        assert(worker.status() != Status::Failed && worker.status() != Status::Unavailable);
        assert(monotonic_us() < deadline);
        std::this_thread::sleep_for(1ms);
    }
    return view;
}
void oracle(const FrameView& view, std::uint64_t active, std::uint64_t gen) {
    assert(view.pixels && view.bytes == 8294400 && view.width == 1920 && view.height == 1080);
    assert(view.generation == gen && view.slot >= 0 && view.slot < 2);
    const unsigned blue = unsigned((active / 500000) & 1) * 255;
    for (unsigned y = 0; y < 1080; ++y) {
        for (unsigned x = 0; x < 1920; ++x) {
            const auto* pixel = view.pixels + (std::size_t(y) * 1920 + x) * 4;
            if (pixel[0] != (x >= 960 ? 255 : 0) || pixel[1] != (y < 540 ? 255 : 0) ||
                pixel[2] != blue || pixel[3] != 255) {
                std::fprintf(stderr, "pixel mismatch x=%u y=%u active_us=%llu rgba=%u,%u,%u,%u\n",
                    x, y, static_cast<unsigned long long>(active), pixel[0], pixel[1], pixel[2], pixel[3]);
                std::abort();
            }
            ++pixel_checks;
        }
    }
}
} // namespace

int main() {
    Worker worker;
    assert(worker.start());
    auto due = std::chrono::steady_clock::now();
    const auto sample_start = monotonic_us();
    std::uint64_t active = 0;
    FrameView held;
    for (unsigned frame = 0; frame < 32; ++frame) {
        std::this_thread::sleep_until(due);
        active = std::uint64_t(frame) * 34000;
        demand(worker, active);
        auto view = receive(worker);
        oracle(view, active, worker.generation());
        assert(view.sequence == frame + 1);
        if (frame == 0) {
            held = view;
            view = FrameView{}; // Transfer the one lease to the held-view variable.
        } else {
            if (frame == 1) {
                assert(view.slot != held.slot);
                oracle(held, 0, worker.generation()); // Real I/O never overwrote the held lease.
                release(worker, held);
            }
            release(worker, view);
        }
        // Do not catch up with bursts if rendering/oracle work missed a tick.
        due += 34ms;
        if (due < std::chrono::steady_clock::now()) due = std::chrono::steady_clock::now() + 34ms;
    }
    const auto sample_us = monotonic_us() - sample_start;
    const auto sample_received = worker.frames_received();
    assert(sample_received == 32 && worker.requests_sent() == 32);
    std::printf("worker_gpu sample_frames=%llu sample_us=%llu received_fps=%.3f demand_interval_ms=34\n",
        static_cast<unsigned long long>(sample_received), static_cast<unsigned long long>(sample_us),
        double(sample_received) * 1000000.0 / double(sample_us));

    // Cancel after a real request header has been sent, with its body either in
    // flight or READY. No further submit occurs during the idle observation.
    std::this_thread::sleep_until(due);
    const auto sent_before = worker.requests_sent();
    active += 34000;
    demand(worker, active);
    const auto send_deadline = monotonic_us() + 1000000;
    while (worker.requests_sent() == sent_before) {
        assert(monotonic_us() < send_deadline);
        std::this_thread::sleep_for(1ms);
    }
    const auto old_generation = worker.generation();
    cancel(worker);
    assert(worker.generation() == old_generation + 1);
    const auto idle_sent = worker.requests_sent();
    const auto idle_until = monotonic_us() + 650000;
    while (monotonic_us() < idle_until) {
        FrameView stale;
        assert(!acquire(worker, stale));
        assert(worker.requests_sent() == idle_sent);
        std::this_thread::sleep_for(1ms);
    }
    // Repeated UI operations have bounded CPU cost independent of the peer.
    timespec cpu_start{}, cpu_end{};
    assert(clock_gettime(CLOCK_THREAD_CPUTIME_ID, &cpu_start) == 0);
    for (unsigned i = 0; i < 10000; ++i) { FrameView empty; assert(!acquire(worker, empty)); }
    assert(clock_gettime(CLOCK_THREAD_CPUTIME_ID, &cpu_end) == 0);
    const auto ui_cpu_ns = (cpu_end.tv_sec - cpu_start.tv_sec) * INT64_C(1000000000) + cpu_end.tv_nsec - cpu_start.tv_nsec;
    assert(ui_cpu_ns < 100000000 && max_ui_us < 100000 && ui_allocations.load() == 0);

    // Resume at exactly the same animation clock: wall-clock idle is excluded.
    for (unsigned frame = 0; frame < 3; ++frame) {
        if (frame) { std::this_thread::sleep_for(34ms); active += 34000; }
        demand(worker, active);
        auto view = receive(worker);
        assert(view.sequence == frame + 1);
        oracle(view, active, worker.generation());
        release(worker, view);
    }
    assert(worker.requests_sent() == 36);
    const auto stop_start = monotonic_us();
    worker.stop();
    const auto stop_us = monotonic_us() - stop_start;
    assert(stop_us < 250000 && worker.status() == Status::Stopped);
    std::printf("worker_gpu result=PASS validated_frames=35 pixel_checks=%llu tx=%llu rx=%llu idle_ms=650 ui_allocations=%u max_ui_us=%llu ui_cpu_ns=%lld stop_us=%llu\n",
        static_cast<unsigned long long>(pixel_checks), static_cast<unsigned long long>(worker.requests_sent()),
        static_cast<unsigned long long>(worker.frames_received()), ui_allocations.load(),
        static_cast<unsigned long long>(max_ui_us), static_cast<long long>(ui_cpu_ns), static_cast<unsigned long long>(stop_us));
}
