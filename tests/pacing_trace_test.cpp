#include "../src/liveshell_pacing_trace.hpp"
#include <cassert>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <limits>
#include <memory>
#include <new>
#include <string>
#include <thread>
#include <vector>

using namespace liveshell_pacing;

static bool forbid_allocation = false;
void* operator new(std::size_t count) {
    assert(!forbid_allocation);
    if (void* p = std::malloc(count ? count : 1)) return p;
    throw std::bad_alloc();
}
void* operator new[](std::size_t count) { return ::operator new(count); }
void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t) noexcept { std::free(p); }

static std::uint64_t fake_time = 0;
static unsigned clock_calls = 0;
static std::uint64_t fake_clock() { ++clock_calls; return fake_time; }

static std::uint64_t field(const std::string& line, const std::string& key, int base = 10) {
    const auto start = line.find(key + "=");
    assert(start != std::string::npos);
    return std::stoull(line.substr(start + key.size() + 1), nullptr, base);
}
static std::uint64_t little(const std::vector<unsigned char>& bytes, std::size_t at, unsigned count) {
    std::uint64_t result = 0;
    for (unsigned i = 0; i < count; ++i) result |= std::uint64_t(bytes.at(at + i)) << (i * 8);
    return result;
}
struct Export {
    std::vector<std::string> lines;
    std::vector<unsigned char> bytes;
    std::uint32_t checksum = 2166136261u;
    void sink(const char* line) { assert(std::strlen(line) < 1000); lines.emplace_back(line); }
    void verify(std::size_t expected_count, std::uint64_t run) {
        assert(lines.size() == 2 + (expected_count + 9) / 10);
        assert(lines.front().find("LCPT1 BEGIN ") == 0);
        assert(field(lines.front(), "run") == run);
        assert(field(lines.front(), "schema") == 1);
        assert(field(lines.front(), "count") == expected_count);
        std::size_t seen = 0;
        for (std::size_t i = 1; i + 1 < lines.size(); ++i) {
            const auto& line = lines[i];
            assert(line.find("LCPT1 DATA ") == 0);
            assert(field(line, "run") == run);
            assert(field(line, "index") == seen);
            const auto count = field(line, "count");
            assert(count > 0 && count <= 10);
            const auto hex = line.substr(line.find("hex=") + 4);
            assert(hex.size() == count * 80);
            for (std::size_t j = 0; j < hex.size(); j += 2) {
                auto digit = [](char c) -> unsigned {
                    assert((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'));
                    return c <= '9' ? c - '0' : c - 'a' + 10;
                };
                const auto byte = static_cast<unsigned char>(16 * digit(hex[j]) + digit(hex[j + 1]));
                bytes.push_back(byte);
                checksum = (checksum ^ byte) * 16777619u;
            }
            seen += count;
        }
        assert(seen == expected_count);
        assert(bytes.size() == expected_count * 40);
        assert(lines.back().find("LCPT1 END ") == 0);
        assert(field(lines.back(), "count") == expected_count);
        assert(field(lines.back(), "run") == run);
        assert(field(lines.back(), "checksum", 16) == checksum);
    }
};

static void deadline_scope_and_wire() {
    auto trace = std::make_unique<Trace>();
    Trace::FrozenInfo info{};
    assert(!trace->frozen_info(info));
    clock_calls = 0;
    forbid_allocation = true;
    {
        Scope idle(*trace, Kind::Tick, fake_clock);
        trace->record(Kind::Copy, 1, 2);
        trace->observe(false, 99);
    }
    assert(clock_calls == 0 && !trace->is_recording());
    trace->observe(true, 100);
    fake_time = 0x0102030405060708ULL;
    {
        Scope scope(*trace, Kind::Tick, fake_clock, 0x1122334455667788ULL,
                    0x8877665544332211ULL, 0x12345678);
        fake_time += 42;
    }
    trace->observe(false, 100 + Trace::capture_us - 1);
    assert(trace->is_recording());
    {
        fake_time = 100 + Trace::capture_us - 1;
        Scope last(*trace, Kind::Tick, fake_clock);
        fake_time += 50; // Finishes after the deadline, before next tick entry.
    }
    trace->observe(false, 100 + Trace::capture_us + 49);
    assert(!trace->is_recording());
    trace->record(Kind::Submit, 9, 9);
    { Scope frozen(*trace, Kind::Submit, fake_clock); }
    assert(clock_calls == 4);
    assert(trace->frozen_info(info));
    assert(info.start == 100 && info.stop == 100 + Trace::capture_us + 49);
    assert(info.elapsed == Trace::capture_us + 49 && info.count == 2 && info.overflow == 0);
    trace->observe(true, 999999999);
    forbid_allocation = false;
    Export output;
    auto sink = [&](const char* line) { output.sink(line); };
    assert(trace->export_step(sink) == 0); // Frozen but active.
    trace->observe(false, 1000000000);
    assert(trace->export_step(sink, 0) == 0);
    assert(trace->export_step(sink, 1) == 1);
    assert(trace->export_step(sink, 1) == 1);
    assert(trace->export_step(sink, 1) == 1);
    assert(trace->export_step(sink) == 0);
    output.verify(2, 100);
    assert(little(output.bytes, 0, 8) == 0x0102030405060708ULL);
    assert(little(output.bytes, 8, 8) == 42);
    assert(little(output.bytes, 16, 8) == 0x1122334455667788ULL);
    assert(little(output.bytes, 24, 8) == 0x8877665544332211ULL);
    assert(little(output.bytes, 32, 4) == 1);
    assert(little(output.bytes, 36, 4) == 0x12345678);
    assert(little(output.bytes, 48, 8) == 50);
    assert(field(output.lines.front(), "stop") == info.stop);
    trace->observe(true, 2000000000);
    assert(!trace->is_recording()); // Never rearms.
}

static void capacity_and_pause() {
    auto trace = std::make_unique<Trace>();
    forbid_allocation = true;
    trace->observe(true, 77);
    for (std::size_t i = 0; i < Trace::capacity; ++i)
        trace->record(Kind::Copy, 77 + i, 3, i, i * 2, 5);
    assert(!trace->is_recording());
    for (unsigned i = 0; i < 100; ++i) trace->record(Kind::Copy, i, 0);
    Trace::FrozenInfo info{};
    assert(trace->frozen_info(info));
    assert(info.count == Trace::capacity && info.overflow == 1);
    assert(info.stop == 77 + Trace::capacity - 1 + 3);
    forbid_allocation = false;
    Export output;
    trace->observe(false, info.stop);
    auto pausing_sink = [&](const char* line) {
        output.sink(line);
        trace->observe(true, info.stop + 1); // Pause between callbacks.
    };
    assert(trace->export_step(pausing_sink, 16) == 1);
    assert(trace->export_step(pausing_sink, 16) == 0);
    trace->observe(false, info.stop + 2);
    auto sink = [&](const char* line) { output.sink(line); };
    assert(trace->export_step(sink) == 16);
    while (const auto emitted = trace->export_step(sink, 7)) assert(emitted <= 7);
    output.verify(Trace::capacity, 77);
    assert(field(output.lines.front(), "overflow") == 1);
    for (std::size_t i = 0; i < Trace::capacity; ++i) {
        assert(little(output.bytes, i * 40, 8) == 77 + i);
        assert(little(output.bytes, i * 40 + 16, 8) == i);
        assert(little(output.bytes, i * 40 + 24, 8) == i * 2);
        assert(little(output.bytes, i * 40 + 32, 4) == 3);
        assert(little(output.bytes, i * 40 + 36, 4) ==
               (i + 1 == Trace::capacity ? 5u | Trace::capacity_flag : 5u));
    }
}

static void empty_and_overflow_time() {
    auto trace = std::make_unique<Trace>();
    trace->observe(true, 0);
    trace->observe(false, Trace::capture_us);
    Export output;
    assert(trace->export_step([&](const char* line) { output.sink(line); }) == 2);
    output.verify(0, 0);
    assert(output.checksum == 2166136261u);
    trace = std::make_unique<Trace>();
    trace->observe(true, UINT64_MAX - 10);
    trace->observe(false, 4); // Clock regression/wrap cannot accidentally freeze.
    assert(trace->is_recording());
    for (std::size_t i = 0; i < Trace::capacity; ++i)
        trace->record(Kind::Report, UINT64_MAX - 3, 8);
    Trace::FrozenInfo info{};
    assert(trace->frozen_info(info) && info.stop == UINT64_MAX && info.elapsed == 10);
}

static void cross_thread_publication() {
    auto trace = std::make_unique<Trace>();
    std::atomic<bool> done{false};
    std::thread exporter([&] {
        Trace::FrozenInfo info{};
        while (!trace->frozen_info(info)) std::this_thread::yield();
        assert(info.count == 123 && info.start == 50);
        Export output;
        auto sink = [&](const char* line) { output.sink(line); };
        while (output.lines.empty() || output.lines.back().find("LCPT1 END ") != 0)
            trace->export_step(sink, 3);
        output.verify(123, 50);
        done.store(true, std::memory_order_release);
    });
    trace->observe(true, 50);
    for (unsigned i = 0; i < 123; ++i) trace->record(Kind::Acquire, i, i + 1, i + 2);
    trace->observe(true, 50 + Trace::capture_us);
    trace->observe(false, 51 + Trace::capture_us);
    while (!done.load(std::memory_order_acquire)) std::this_thread::yield();
    exporter.join();
}

int main() {
    deadline_scope_and_wire();
    capacity_and_pause();
    empty_and_overflow_time();
    cross_thread_publication();
    std::cout << "pacing trace tests passed\n";
}
