#pragma once

#include "liveshell_frame_worker.hpp"
#include "liveshell_prepared_protocol.hpp"
#include <vector>
#include <utility>
#include <netinet/tcp.h>
#include "liveshell_frame_io.hpp"
#include <atomic>
#include <climits>
#include <cstdlib>
#include <initializer_list>
#include <pthread.h>

namespace liveshell_prepared {
using Status = liveshell_frame::Status;
using liveshell_frame::monotonic_us;
using liveshell_frame::loopback_address;
using liveshell_frame::nonblocking;
struct FrameView {
    const std::uint8_t* pixels = nullptr;
    std::uint32_t bytes = 0;
    std::uint16_t width = 0, height = 0;
    std::uint32_t sequence = 0;
    std::uint64_t generation = 0;
    int slot = -1;
    std::uint64_t source = 0;
    std::uint64_t active_us = 0, submitted_us = 0;
};

// One UI consumer owns each acquired lease until release. Do not copy leases or
// pass them to another Worker. Call cancel on source changes and check both
// generation and source before display. Release all leases before stop/destruction; do
// not call any methods concurrently with start, stop, or destruction. start is
// one-shot. submit/acquire/release/cancel never wait for a peer or allocate.
// cancel invalidates a lease's generation, but its pixels remain owned until
// release. The consumer should check generation before displaying old leases.
class Worker {
public:
    explicit Worker(std::uint16_t port = 9052) : port_(port) {
        mutex_ok_ = pthread_mutex_init(&mutex_, nullptr) == 0;
        cond_ok_ = pthread_cond_init(&cond_, nullptr) == 0;
        if (!mutex_ok_ || !cond_ok_) status_.store(Status::Failed);
    }
    ~Worker() {
        stop();
        if (cond_ok_) pthread_cond_destroy(&cond_);
        if (mutex_ok_) pthread_mutex_destroy(&mutex_);
    }
    Worker(const Worker&) = delete;
    Worker& operator=(const Worker&) = delete;
    Worker(Worker&&) = delete;
    Worker& operator=(Worker&&) = delete;

    bool start(bool negotiateCompactScene = false) {
        if (started_ || !mutex_ok_ || !cond_ok_ || stopping_.load()) return false;
        started_ = true;
        negotiate_compact_scene_ = negotiateCompactScene;
        accepting_.store(true);
        if (pthread_create(&thread_, nullptr, entry, this) != 0) {
            accepting_.store(false);
            status_.store(Status::Failed);
            return false;
        }
        joinable_ = true;
        return true;
    }
    // Caller encodes a value snapshot on its owning thread. An accepted call
    // transfers its vector; a rejected call leaves caller bytes unchanged.
    // At most one pending and one in-flight body (capacity <=6MiB each) are
    // retained. The caller may own another candidate. No peer I/O runs
    // here. Replacing pending data discards work instead of queuing a backlog.
    bool submit(Header request, std::vector<std::uint8_t>&& body) {
        request.sequence = 1;
        if (!valid_request(request) || body.size() != request.bytes || body.capacity() > max_body_bytes ||
            !accepting_.load() || pthread_mutex_trylock(&mutex_) != 0) return false;
        const bool accepted = accepting_.load();
        if (accepted) {
            pending_ = request;
            pending_body_ = std::move(body);
            pending_submitted_us_ = monotonic_us();
            pending_generation_ = generation_.load();
            has_pending_ = true;
            pthread_cond_signal(&cond_);
        }
        pthread_mutex_unlock(&mutex_);
        return accepted;
    }
    void cancel() {
        generation_.fetch_add(1);
        if (cond_ok_) pthread_cond_signal(&cond_);
    }
    bool acquire(FrameView& view) {
        if (view.slot != -1 || stopping_.load() || !accepting_.load()) return false;
        int chosen = -1;
        for (int i = 0; i != 2; ++i) {
            int expected = READY;
            if (!slots_[i].state.compare_exchange_strong(expected, READING,
                    std::memory_order_acquire, std::memory_order_relaxed)) continue;
            // Metadata may only be inspected after claiming ownership.
            if (slots_[i].view.generation != generation_.load() ||
                (chosen >= 0 && slots_[i].order < slots_[chosen].order)) {
                slots_[i].state.store(FREE, std::memory_order_release);
            } else {
                if (chosen >= 0) slots_[chosen].state.store(FREE, std::memory_order_release);
                chosen = i;
            }
        }
        if (chosen < 0) return false;
        if (slots_[chosen].view.generation != generation_.load()) {
            slots_[chosen].state.store(FREE, std::memory_order_release);
            return false;
        }
        view = slots_[chosen].view;
        view.slot = chosen;
        return true;
    }
    void release(FrameView& view) {
        if (view.slot >= 0 && view.slot < 2 && view.pixels == slots_[view.slot].pixels) {
            int expected = READING;
            slots_[view.slot].state.compare_exchange_strong(expected, FREE,
                std::memory_order_release, std::memory_order_relaxed);
        }
        view = FrameView{};
    }
    void stop() {
        accepting_.store(false);
        stopping_.store(true);
        if (cond_ok_) pthread_cond_signal(&cond_);
        if (joinable_) { pthread_join(thread_, nullptr); joinable_ = false; }
        if (status_.load() != Status::Failed) status_.store(Status::Stopped);
    }
    Status status() const { return status_.load(); }
    bool compact_scene_available() const {
        return accepting_.load() && compact_scene_generation_.load() == generation_.load();
    }
    std::uint64_t generation() const { return generation_.load(); }
    std::uint64_t requests_sent() const { return requests_sent_.load(); }
    std::uint64_t frames_received() const { return frames_received_.load(); }
    unsigned rejected_frames(std::uint64_t generation) const {
        if (rejection_generation_.load() != generation) return 0;
        const auto count = rejected_frames_.load();
        // The worker publishes the count before its generation. A reader of
        // the old generation may observe the new count only after cancellation.
        return generation_.load() == generation ? count : 0;
    }

private:
    enum { FREE, WRITING, READY, READING };
    struct Slot {
        std::atomic<int> state{FREE};
        std::uint8_t* pixels = nullptr;
        FrameView view{};
        std::uint64_t order = 0;
    } slots_[2];
    std::uint16_t port_;
    pthread_t thread_{};
    pthread_mutex_t mutex_{};
    pthread_cond_t cond_{};
    bool mutex_ok_ = false, cond_ok_ = false, started_ = false, joinable_ = false;
    bool negotiate_compact_scene_ = false;
    bool has_pending_ = false;
    Header pending_{};
    std::vector<std::uint8_t> pending_body_;
    std::uint64_t pending_generation_ = 0;
    std::uint64_t pending_submitted_us_ = 0;
    std::atomic<bool> accepting_{false}, stopping_{false};
    std::atomic<std::uint64_t> generation_{1};
    std::atomic<std::uint64_t> compact_scene_generation_{0};
    std::atomic<std::uint64_t> requests_sent_{0}, frames_received_{0};
    std::atomic<std::uint64_t> rejection_generation_{0};
    std::atomic<unsigned> rejected_frames_{0};
    std::atomic<Status> status_{Status::Idle};

    bool current(std::uint64_t gen) const {
        return !stopping_.load() && generation_.load() == gen;
    }
    // Timed condition waits also cover signals sent without holding the mutex.
    void pause() {
        timespec until{};
        clock_gettime(CLOCK_REALTIME, &until);
        until.tv_nsec += 20000000;
        if (until.tv_nsec >= 1000000000) { ++until.tv_sec; until.tv_nsec -= 1000000000; }
        pthread_cond_timedwait(&cond_, &mutex_, &until);
    }
    bool wait(int fd, short events, std::uint64_t deadline, std::uint64_t gen) {
        while (current(gen)) {
            const auto now = monotonic_us();
            if (!now || now >= deadline) return false;
            pollfd p{fd, events, 0};
            auto ms = (deadline - now + 999) / 1000;
            const int result = poll(&p, 1, int(ms > 20 ? 20 : ms));
            if (result < 0 && errno == EINTR) continue;
            if (result < 0 || (p.revents & (POLLERR | POLLNVAL))) return false;
            if (result && (p.revents & events)) return current(gen);
            if (p.revents & POLLHUP) return false;
        }
        return false;
    }
    bool io(int fd, std::uint8_t* data, std::size_t bytes, bool writing,
            std::uint64_t deadline, std::uint64_t gen) {
        std::size_t done = 0;
        while (done < bytes) {
            if (!wait(fd, writing ? POLLOUT : POLLIN, deadline, gen)) return false;
#ifdef MSG_NOSIGNAL
            constexpr int flags = MSG_NOSIGNAL;
#else
            constexpr int flags = 0;
#endif
            const auto n = writing ? send(fd, data + done, bytes - done, flags) :
                                     recv(fd, data + done, bytes - done, 0);
            if (n < 0 && (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK)) continue;
            if (n <= 0) return false;
            done += std::size_t(n);
        }
        return current(gen);
    }
    int connect_socket(std::uint64_t gen) {
        if (!current(gen)) return -1;
        const int fd = socket(AF_INET, SOCK_STREAM, 0);
        if (fd < 0) return -1;
        bool ok = nonblocking(fd);
        const int noDelay = 1;
        ok = ok && setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &noDelay, sizeof(noDelay)) == 0;
        const auto address = loopback_address(port_);
        const auto deadline = monotonic_us() + 500000;
        if (ok && connect(fd, reinterpret_cast<const sockaddr*>(&address), sizeof(address)) != 0) {
            ok = errno == EINPROGRESS && wait(fd, POLLOUT, deadline, gen);
            int error = 0;
            socklen_t size = sizeof(error);
            ok = ok && getsockopt(fd, SOL_SOCKET, SO_ERROR, &error, &size) == 0 && error == 0;
        }
        if (!ok || !current(gen)) { close(fd); return -1; }
        return fd;
    }
    int claim() {
        for (int state : {FREE, READY}) {
            for (int i = 0; i != 2; ++i) {
                int expected = state;
                if (slots_[i].state.compare_exchange_strong(expected, WRITING,
                        std::memory_order_acquire, std::memory_order_relaxed)) return i;
            }
        }
        return -1;
    }
    static void* entry(void* self) { static_cast<Worker*>(self)->run(); return nullptr; }
    void run() {
        for (auto& slot : slots_) {
            slot.pixels = static_cast<std::uint8_t*>(std::malloc(max_frame_bytes));
            if (!slot.pixels) {
                accepting_.store(false);
                status_.store(Status::Failed);
                for (auto& cleanup : slots_) { std::free(cleanup.pixels); cleanup.pixels = nullptr; }
                return;
            }
        }
        int fd = -1;
        const auto disconnect = [&] {
            compact_scene_generation_.store(0);
            if (fd >= 0) close(fd);
            fd = -1;
        };
        std::uint32_t sequence = 0;
        std::uint64_t connection_gen = generation_.load(), last_active = 0, retry_at = 0, order = 0;
        while (!stopping_.load()) {
            if (connection_gen != generation_.load()) {
                disconnect();
                sequence = 0;
                connection_gen = generation_.load();
                status_.store(Status::Idle);
            }
            pthread_mutex_lock(&mutex_);
            if (!has_pending_ || (fd < 0 && monotonic_us() < retry_at)) {
                pause();
                pthread_mutex_unlock(&mutex_);
                continue;
            }
            Header request = pending_;
            auto body = std::move(pending_body_);
            const auto submitted = pending_submitted_us_;
            const auto gen = pending_generation_;
            has_pending_ = false;
            pthread_mutex_unlock(&mutex_);
            if (!current(gen)) continue;
            // Cancellation can race the idle-loop generation check and the
            // queue handoff. A new-generation request always needs a new TCP
            // stream, even if the worker picked it up during that window.
            if (connection_gen != gen) {
                disconnect();
                sequence = 0;
                connection_gen = gen;
            }
            const int slot = claim();
            if (slot < 0) continue; // Both leases belong to the consumer.
            if (fd >= 0 && (request.active_us < last_active || sequence == UINT32_MAX)) {
                disconnect();
            }
            if (fd < 0) {
                status_.store(Status::Connecting);
                retry_at = monotonic_us() + 250000;
                fd = connect_socket(gen);
                sequence = 0;
                connection_gen = gen;
                if (fd >= 0 && negotiate_compact_scene_) {
                    std::uint8_t control[header_bytes];
                    encode_compact_scene_control(control, false);
                    const auto probe_deadline = monotonic_us() + 100000;
                    if (io(fd, control, sizeof(control), true, probe_deadline, gen) &&
                        io(fd, control, sizeof(control), false, probe_deadline, gen) &&
                        is_compact_scene_control(control, true)) {
                        compact_scene_generation_.store(gen);
                    } else {
                        disconnect();
                        fd = connect_socket(gen);
                    }
                }
            }
            bool ok = fd >= 0 && current(gen);
            if (ok && is_compact_scene_body(body.data(), body.size()) &&
                compact_scene_generation_.load() != gen) {
                slots_[slot].state.store(FREE, std::memory_order_release);
                continue;
            }
            request.sequence = ++sequence;
            last_active = request.active_us;
            std::uint8_t header[header_bytes]{};
            Header response{};
            const auto deadline = monotonic_us() + 2000000;
            if (ok) {
                status_.store(Status::Receiving);
                ok = encode_request(request, header, sizeof(header)) &&
                     io(fd, header, sizeof(header), true, deadline, gen) &&
                     io(fd, body.data(), body.size(), true, deadline, gen);
                if (ok) requests_sent_.fetch_add(1);
                const bool matched = ok && io(fd, header, sizeof(header), false, deadline, gen) &&
                                     decode_response(header, sizeof(header), response) &&
                                     response_matches(response, request);
                if (matched && response.status != 0 && current(gen)) {
                    const auto count = rejected_frames(gen);
                    rejected_frames_.store(count == UINT_MAX ? count : count + 1);
                    rejection_generation_.store(gen);
                }
                ok = matched && response.status == 0 &&
                     io(fd, slots_[slot].pixels, response.bytes, false, deadline, gen);
            }
            if (ok && current(gen)) {
                rejected_frames_.store(0);
                frames_received_.fetch_add(1);
                auto& output = slots_[slot];
                output.view = {output.pixels, response.bytes, response.width,
                               response.height, response.sequence, gen, slot, response.source, response.active_us, submitted};
                output.order = ++order;
                output.state.store(READY, std::memory_order_release);
                status_.store(Status::Ready);
            } else {
                slots_[slot].state.store(FREE, std::memory_order_release);
                disconnect();
                status_.store(current(gen) ? Status::Unavailable : Status::Idle);
            }
        }
        disconnect();
        for (auto& slot : slots_) { std::free(slot.pixels); slot.pixels = nullptr; }
    }
};
} // namespace liveshell_prepared
