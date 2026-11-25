#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>

namespace liveshell_pacing {

enum class Kind : std::uint32_t {
    Tick = 1, Acquire = 2, Copy = 3, Upload = 4, Publish = 5, Report = 6, Submit = 7
};

struct Event {
    std::uint64_t at, duration, sequence, generation;
    std::uint32_t kind, flags;
};
static_assert(sizeof(Event) == 40, "trace event must be 40 bytes");

class Trace {
public:
    static constexpr std::size_t capacity = 16384;
    static constexpr std::uint64_t capture_us = 45000000;
    // Reserved marker on the final retained event when capacity ends capture.
    static constexpr std::uint32_t capacity_flag = 0x80000000u;
    struct FrozenInfo {
        std::uint64_t start, stop, elapsed;
        // overflow is 1 for capacity truncation, 0 for a timed capture. It is
        // not a dropped-event counter: frozen calls are deliberately ignored.
        std::uint32_t count, overflow;
    };

    Trace() noexcept {
        // Storage is already zero initialized. Force pages into memory before
        // capture, even if the optimizer would otherwise defer those stores.
        volatile unsigned char* bytes = reinterpret_cast<volatile unsigned char*>(events_.data());
        for (std::size_t i = 0; i < sizeof(events_); i += 64) bytes[i] = 0;
    }
    Trace(const Trace&) = delete;
    Trace& operator=(const Trace&) = delete;

    // Single UI thread only, as are record() and is_recording(). Call at tick
    // entry: a tick entered before the deadline may finish and be recorded.
    void observe(bool active, std::uint64_t now) noexcept {
        active_.store(active, std::memory_order_release);
        if (!armed_ && active) {
            armed_ = true;
            capturing_ = true;
            info_.start = now;
        }
        if (capturing_ && now >= info_.start && now - info_.start >= capture_us)
            freeze(now, false);
    }

    bool is_recording() const noexcept { return capturing_; }

    void record(Kind kind, std::uint64_t at, std::uint64_t duration,
                std::uint64_t sequence = 0, std::uint64_t generation = 0,
                std::uint32_t flags = 0) noexcept {
        if (!capturing_) return;
        events_[info_.count++] = Event{at, duration, sequence, generation,
                                     static_cast<std::uint32_t>(kind), flags};
        if (info_.count == capacity) {
            events_[capacity - 1].flags |= capacity_flag;
            const auto end = duration > UINT64_MAX - at ? UINT64_MAX : at + duration;
            freeze(end, true);
        }
    }

    // May be called on the background thread; immutable after release publish.
    bool frozen_info(FrozenInfo& out) const noexcept {
        if (state_.load(std::memory_order_acquire) == State::Waiting) return false;
        out = info_;
        return true;
    }

    // Exactly one background exporter. sink(const char*) consumes each null-
    // terminated line synchronously (without newline); its pointer is temporary.
    // A new active observation pauses between lines. No reset/rearm is offered.
    template<class Sink>
    std::size_t export_step(Sink&& sink, std::size_t max_lines = 16) {
        if (active_.load(std::memory_order_acquire) || max_lines == 0) return 0;
        const auto state = state_.load(std::memory_order_acquire);
        if (state == State::Waiting || state == State::Complete) return 0;
        state_.store(State::Exporting, std::memory_order_release);
        std::size_t emitted = 0;
        while (emitted < max_lines && !active_.load(std::memory_order_acquire)) {
            Line line;
            if (!began_) {
                line.text("LCPT1 BEGIN run="); line.decimal(info_.start);
                line.text(" count="); line.decimal(info_.count);
                line.text(" elapsed="); line.decimal(info_.elapsed);
                line.text(" overflow="); line.decimal(info_.overflow);
                line.text(" schema=1 stop="); line.decimal(info_.stop);
                sink(line.bytes.data());
                began_ = true;
            } else if (cursor_ < info_.count) {
                const auto remaining = info_.count - cursor_;
                const auto count = remaining < 10 ? remaining : 10;
                line.text("LCPT1 DATA run="); line.decimal(info_.start);
                line.text(" index="); line.decimal(cursor_);
                line.text(" count="); line.decimal(count); line.text(" hex=");
                auto checksum = checksum_;
                for (std::uint32_t i = 0; i < count; ++i) {
                    const Event& event = events_[cursor_ + i];
                    append_field(line, checksum, event.at, 8);
                    append_field(line, checksum, event.duration, 8);
                    append_field(line, checksum, event.sequence, 8);
                    append_field(line, checksum, event.generation, 8);
                    append_field(line, checksum, event.kind, 4);
                    append_field(line, checksum, event.flags, 4);
                }
                sink(line.bytes.data());
                checksum_ = checksum;
                cursor_ += count;
            } else {
                line.text("LCPT1 END run="); line.decimal(info_.start);
                line.text(" count="); line.decimal(info_.count);
                line.text(" checksum=");
                for (int shift = 28; shift >= 0; shift -= 4)
                    line.hex_digit(static_cast<unsigned>(checksum_ >> shift) & 15);
                sink(line.bytes.data());
                state_.store(State::Complete, std::memory_order_release);
                ++emitted;
                break;
            }
            ++emitted;
        }
        return emitted;
    }

private:
    enum class State : unsigned { Waiting, Frozen, Exporting, Complete };
    struct Line {
        // Maximum DATA size: 800 hex characters plus <100 header characters.
        std::array<char, 1000> bytes{};
        std::size_t size = 0;
        void text(const char* value) noexcept { while (*value) bytes[size++] = *value++; }
        void decimal(std::uint64_t value) noexcept {
            char digits[20]; unsigned count = 0;
            do { digits[count++] = static_cast<char>('0' + value % 10); value /= 10; } while (value);
            while (count) bytes[size++] = digits[--count];
        }
        void hex_digit(unsigned value) noexcept { bytes[size++] = "0123456789abcdef"[value]; }
    };
    static void append_field(Line& line, std::uint32_t& checksum,
                             std::uint64_t value, unsigned bytes) noexcept {
        for (unsigned i = 0; i < bytes; ++i) {
            const auto byte = static_cast<std::uint8_t>(value >> (i * 8));
            line.hex_digit(byte >> 4); line.hex_digit(byte & 15);
            checksum = (checksum ^ byte) * 16777619u;
        }
    }
    void freeze(std::uint64_t stop, bool overflow) noexcept {
        capturing_ = false;
        info_.stop = stop;
        info_.elapsed = stop >= info_.start ? stop - info_.start : 0;
        info_.overflow = overflow ? 1u : 0u;
        state_.store(State::Frozen, std::memory_order_release);
    }

    std::array<Event, capacity> events_{};
    FrozenInfo info_{}; // UI writes only before Frozen; background acquire reads.
    std::atomic<bool> active_{false};
    std::atomic<State> state_{State::Waiting};
    bool armed_ = false, capturing_ = false; // UI only.
    bool began_ = false;                    // Exporter only, below.
    std::uint32_t cursor_ = 0, checksum_ = 2166136261u;
};

class Scope {
public:
    using Clock = std::uint64_t (*)();
    Scope(Trace& trace, Kind kind, Clock clock, std::uint64_t sequence = 0,
          std::uint64_t generation = 0, std::uint32_t flags = 0) noexcept
        : trace_(trace.is_recording() && clock ? &trace : nullptr), kind_(kind),
          clock_(clock), sequence_(sequence), generation_(generation), flags_(flags) {
        if (trace_) start_ = clock_();
    }
    ~Scope() noexcept {
        if (trace_ && trace_->is_recording()) {
            const auto stop = clock_();
            trace_->record(kind_, start_, stop >= start_ ? stop - start_ : 0,
                           sequence_, generation_, flags_);
        }
    }
    Scope(const Scope&) = delete;
    Scope& operator=(const Scope&) = delete;
private:
    Trace* trace_;
    Kind kind_;
    Clock clock_;
    std::uint64_t start_ = 0, sequence_, generation_;
    std::uint32_t flags_;
};

} // namespace liveshell_pacing
