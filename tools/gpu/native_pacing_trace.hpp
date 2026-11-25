#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace liveshell_native_pacing {

enum Flag : std::uint32_t {
    FrameComplete = 1, PostLogRan = 2, RenderFailure = 4, EncodeFailure = 8,
    HeaderFailure = 16, BodyFailure = 32, RuntimeLimitBeforeRender = 64,
    Capacity = 0x80000000u
};

struct Record {
    std::uint64_t at, active_us;
    std::uint32_t sequence, flags;
    std::uint32_t receive_us, throttle_us, render_us, header_us, body_us,
                  log_us, between_us, reserved[3];
};
static_assert(sizeof(Record) == 64, "native pacing record must be 64 bytes");

// One producer owns this object throughout capture and export. The caller must
// close its client before export_to(); this class does no I/O or clock reads.
class NativeTrace {
public:
    static constexpr std::size_t capacity = 1400;
    static constexpr std::uint64_t capture_us = 45000000;
    struct FrozenInfo {
        std::uint64_t start, stop, elapsed;
        std::uint32_t count, overflow;
    };

    NativeTrace() noexcept {
        volatile unsigned char* bytes = reinterpret_cast<volatile unsigned char*>(records_.data());
        for (std::size_t i = 0; i < sizeof(records_); i += 64) bytes[i] = 0;
    }
    NativeTrace(const NativeTrace&) = delete;
    NativeTrace& operator=(const NativeTrace&) = delete;

    // Call only for a validated request. The first request arms capture once.
    void observe(std::uint64_t at) noexcept {
        if (!armed_) {
            armed_ = capturing_ = true;
            info_.start = at;
        } else if (capturing_ && expired(at)) freeze(at, false);
    }
    bool is_recording() const noexcept { return capturing_; }

    void record(const Record& record, std::uint64_t end) noexcept {
        if (!capturing_) return;
        if (record.at < info_.start) return;
        if (expired(record.at)) { freeze(record.at, false); return; }
        records_[info_.count++] = record;
        if (info_.count == capacity) {
            records_[capacity - 1].flags |= Capacity;
            freeze(end, true);
        } else if (expired(end)) freeze(end, false);
    }

    // Preserve an early disconnected/failed connection as a partial capture.
    void finish(std::uint64_t now) noexcept {
        if (capturing_) freeze(now, false);
    }
    bool frozen_info(FrozenInfo& out) const noexcept {
        if (!frozen_) return false;
        out = info_;
        return true;
    }

    static std::uint32_t span(std::uint64_t begin, std::uint64_t end) noexcept {
        if (end < begin) return 0;
        const auto elapsed = end - begin;
        return elapsed > UINT32_MAX ? UINT32_MAX : static_cast<std::uint32_t>(elapsed);
    }

    // Synchronous temporary null-terminated lines, no newline. Returns true
    // exactly once after freezing; subsequent exports are suppressed.
    template<class Sink>
    bool export_to(Sink&& sink) {
        if (!frozen_ || exported_) return false;
        {
            Line line;
            line.text("LNPT1 BEGIN run="); line.decimal(info_.start);
            line.text(" stop="); line.decimal(info_.stop);
            line.text(" elapsed="); line.decimal(info_.elapsed);
            line.text(" count="); line.decimal(info_.count);
            line.text(" overflow="); line.decimal(info_.overflow);
            line.text(" schema=1 record_bytes=64");
            sink(line.bytes.data());
        }
        std::uint32_t checksum = 2166136261u;
        for (std::uint32_t index = 0; index < info_.count;) {
            const auto remaining = info_.count - index;
            const std::uint32_t count = remaining < 5 ? remaining : 5;
            Line line;
            line.text("LNPT1 DATA run="); line.decimal(info_.start);
            line.text(" index="); line.decimal(index);
            line.text(" count="); line.decimal(count); line.text(" hex=");
            for (std::uint32_t i = 0; i < count; ++i) {
                const Record& record = records_[index + i];
                field(line, checksum, record.at, 8);
                field(line, checksum, record.active_us, 8);
                field(line, checksum, record.sequence, 4);
                field(line, checksum, record.flags, 4);
                field(line, checksum, record.receive_us, 4);
                field(line, checksum, record.throttle_us, 4);
                field(line, checksum, record.render_us, 4);
                field(line, checksum, record.header_us, 4);
                field(line, checksum, record.body_us, 4);
                field(line, checksum, record.log_us, 4);
                field(line, checksum, record.between_us, 4);
                for (unsigned j = 0; j < 3; ++j) field(line, checksum, record.reserved[j], 4);
            }
            sink(line.bytes.data());
            index += count;
        }
        {
            Line line;
            line.text("LNPT1 END run="); line.decimal(info_.start);
            line.text(" count="); line.decimal(info_.count);
            line.text(" checksum=");
            for (int shift = 28; shift >= 0; shift -= 4)
                line.hex_digit(static_cast<unsigned>(checksum >> shift) & 15);
            sink(line.bytes.data());
        }
        exported_ = true;
        return true;
    }

private:
    struct Line {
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
    static void field(Line& line, std::uint32_t& checksum,
                      std::uint64_t value, unsigned bytes) noexcept {
        for (unsigned i = 0; i < bytes; ++i) {
            const auto byte = static_cast<std::uint8_t>(value >> (8 * i));
            line.hex_digit(byte >> 4); line.hex_digit(byte & 15);
            checksum = (checksum ^ byte) * 16777619u;
        }
    }
    bool expired(std::uint64_t at) const noexcept {
        return at >= info_.start && at - info_.start >= capture_us;
    }
    void freeze(std::uint64_t at, bool overflow) noexcept {
        capturing_ = false;
        frozen_ = true;
        info_.stop = at < info_.start ? info_.start : at;
        info_.elapsed = info_.stop - info_.start;
        info_.overflow = overflow ? 1u : 0u;
    }

    std::array<Record, capacity> records_{};
    FrozenInfo info_{};
    bool armed_ = false, capturing_ = false, frozen_ = false, exported_ = false;
};

} // namespace liveshell_native_pacing
