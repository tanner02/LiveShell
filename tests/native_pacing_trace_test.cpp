#include "../tools/gpu/native_pacing_trace.hpp"
#include <cassert>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <memory>
#include <new>
#include <string>
#include <vector>

using namespace liveshell_native_pacing;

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

static std::uint64_t value(const std::string& line, const char* key, int base = 10) {
    const std::string prefix = std::string(key) + '=';
    const auto at = line.find(prefix);
    assert(at != std::string::npos);
    return std::stoull(line.substr(at + prefix.size()), nullptr, base);
}
static std::uint64_t little(const std::vector<unsigned char>& bytes, std::size_t at, unsigned count) {
    std::uint64_t result = 0;
    for (unsigned i = 0; i < count; ++i) result |= std::uint64_t(bytes.at(at + i)) << (8 * i);
    return result;
}
struct Output {
    std::vector<std::string> lines;
    std::vector<unsigned char> bytes;
    std::size_t total = 0;
    void sink(const char* line) {
        const auto length = std::strlen(line);
        assert(length < 1000);
        total += length + 1; // Include a logger's newline.
        lines.emplace_back(line);
    }
    void verify(std::size_t count, std::uint64_t run) {
        assert(lines.size() == 2 + (count + 4) / 5);
        assert(lines.front().find("LNPT1 BEGIN ") == 0);
        assert(value(lines.front(), "run") == run);
        assert(value(lines.front(), "count") == count);
        assert(value(lines.front(), "schema") == 1);
        assert(value(lines.front(), "record_bytes") == 64);
        std::size_t seen = 0;
        std::uint32_t checksum = 2166136261u;
        for (std::size_t i = 1; i + 1 < lines.size(); ++i) {
            const auto& line = lines[i];
            assert(line.find("LNPT1 DATA ") == 0);
            assert(value(line, "run") == run && value(line, "index") == seen);
            const auto chunk = value(line, "count");
            assert(chunk >= 1 && chunk <= 5);
            const auto hex = line.substr(line.find("hex=") + 4);
            assert(hex.size() == chunk * 128);
            for (std::size_t j = 0; j < hex.size(); j += 2) {
                auto digit = [](char c) -> unsigned {
                    assert((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'));
                    return c <= '9' ? c - '0' : c - 'a' + 10;
                };
                const auto byte = static_cast<unsigned char>(16 * digit(hex[j]) + digit(hex[j + 1]));
                bytes.push_back(byte);
                checksum = (checksum ^ byte) * 16777619u;
            }
            seen += chunk;
        }
        assert(seen == count && bytes.size() == count * 64);
        assert(lines.back().find("LNPT1 END ") == 0);
        assert(value(lines.back(), "run") == run && value(lines.back(), "count") == count);
        assert(value(lines.back(), "checksum", 16) == checksum);
    }
};

static void deadline_and_wire() {
    auto trace = std::make_unique<NativeTrace>();
    NativeTrace::FrozenInfo info{};
    Output output;
    auto sink = [&](const char* line) { output.sink(line); };
    assert(!trace->export_to(sink) && !trace->frozen_info(info));
    forbid_allocation = true;
    trace->finish(1); // An unarmed process does not create a capture.
    trace->record(Record{}, 1);
    assert(!trace->is_recording());
    const std::uint64_t run = 0x0102030405060708ULL;
    trace->observe(run);
    trace->observe(run + NativeTrace::capture_us - 1);
    assert(trace->is_recording());
    Record record{run + NativeTrace::capture_us - 1, 0x1122334455667788ULL,
                  0x12345678, FrameComplete | PostLogRan,
                  1, 2, 3, 4, 5, 6, 7, {8, 9, 10}};
    trace->record(record, run + NativeTrace::capture_us + 123);
    assert(!trace->is_recording());
    trace->record(record, UINT64_MAX);
    trace->observe(UINT64_MAX);
    trace->finish(UINT64_MAX);
    assert(trace->frozen_info(info) && info.count == 1 && info.overflow == 0);
    assert(info.start == run && info.stop == run + NativeTrace::capture_us + 123);
    forbid_allocation = false;
    assert(trace->export_to(sink) && !trace->export_to(sink));
    output.verify(1, run);
    assert(value(output.lines.front(), "stop") == info.stop);
    assert(value(output.lines.front(), "elapsed") == NativeTrace::capture_us + 123);
    assert(little(output.bytes, 0, 8) == record.at);
    assert(little(output.bytes, 8, 8) == record.active_us);
    assert(little(output.bytes, 16, 4) == record.sequence);
    assert(little(output.bytes, 20, 4) == (FrameComplete | PostLogRan));
    for (unsigned i = 0; i < 10; ++i) assert(little(output.bytes, 24 + i * 4, 4) == i + 1);
}

static void early_and_boundary() {
    auto trace = std::make_unique<NativeTrace>();
    trace->observe(50);
    trace->record(Record{50, 100, 1, BodyFailure, 0, 0, 0, 0, 5, 0, 0, {0, 0, 0}}, 55);
    trace->finish(56);
    NativeTrace::FrozenInfo info{};
    assert(trace->frozen_info(info) && info.count == 1 && info.elapsed == 6 && info.overflow == 0);
    Output output;
    assert(trace->export_to([&](const char* line) { output.sink(line); }));
    output.verify(1, 50);
    assert(little(output.bytes, 20, 4) == BodyFailure);
    trace = std::make_unique<NativeTrace>();
    trace->observe(0);
    trace->observe(NativeTrace::capture_us);
    trace->record(Record{}, NativeTrace::capture_us + 1);
    assert(trace->frozen_info(info) && info.count == 0 && info.stop == NativeTrace::capture_us);
    output = Output{};
    assert(trace->export_to([&](const char* line) { output.sink(line); }));
    output.verify(0, 0);
    assert(value(output.lines.back(), "checksum", 16) == 2166136261u);
    trace = std::make_unique<NativeTrace>();
    trace->observe(10);
    Record late{}; late.at = 10 + NativeTrace::capture_us;
    trace->record(late, late.at + 100);
    assert(trace->frozen_info(info) && info.count == 0 && info.stop == late.at);
}

static void capacity_and_bound() {
    auto trace = std::make_unique<NativeTrace>();
    const auto run = UINT64_MAX - 2000; // Longest decimal run fields.
    forbid_allocation = true;
    trace->observe(run);
    for (std::size_t i = 0; i < NativeTrace::capacity; ++i) {
        Record record{};
        record.at = run + i;
        record.active_us = UINT64_MAX;
        record.sequence = static_cast<std::uint32_t>(i + 1);
        record.flags = FrameComplete | PostLogRan;
        trace->record(record, record.at + 1);
    }
    assert(!trace->is_recording());
    NativeTrace::FrozenInfo info{};
    assert(trace->frozen_info(info) && info.count == NativeTrace::capacity && info.overflow == 1);
    for (unsigned i = 0; i < 20; ++i) trace->record(Record{}, 0);
    trace->observe(0);
    trace->finish(0);
    forbid_allocation = false;
    Output output;
    assert(trace->export_to([&](const char* line) { output.sink(line); }));
    output.verify(NativeTrace::capacity, run);
    // Include a conservative 32-byte logger prefix per line, plus newlines.
    assert(output.total + output.lines.size() * 32 < 220 * 1024);
    assert(value(output.lines.front(), "overflow") == 1);
    for (std::size_t i = 0; i < NativeTrace::capacity; ++i) {
        assert(little(output.bytes, i * 64, 8) == run + i);
        assert(little(output.bytes, i * 64 + 16, 4) == i + 1);
        assert(little(output.bytes, i * 64 + 20, 4) ==
               ((FrameComplete | PostLogRan) | (i + 1 == NativeTrace::capacity ? Capacity : 0u)));
    }
}

static void durations_and_regression() {
    assert(NativeTrace::span(4, 3) == 0);
    assert(NativeTrace::span(4, 4) == 0);
    assert(NativeTrace::span(4, 6) == 2);
    assert(NativeTrace::span(0, UINT32_MAX) == UINT32_MAX);
    assert(NativeTrace::span(0, UINT64_MAX) == UINT32_MAX);
    assert(NativeTrace::span(UINT64_MAX - 1, UINT64_MAX) == 1);
    auto trace = std::make_unique<NativeTrace>();
    trace->observe(UINT64_MAX - 10);
    trace->observe(0);
    assert(trace->is_recording());
    Record record{}; record.at = UINT64_MAX - 9;
    trace->record(record, UINT64_MAX);
    trace->finish(0);
    NativeTrace::FrozenInfo info{};
    assert(trace->frozen_info(info) && info.count == 1 && info.stop == info.start && info.elapsed == 0);
}

int main() {
    deadline_and_wire();
    early_and_boundary();
    capacity_and_bound();
    durations_and_regression();
    std::cout << "native pacing trace tests passed\n";
}
