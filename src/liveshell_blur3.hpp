// Isolated draft: fixed KERNEL2, unit scale, unmasked BLURALPHA1 only.
#pragma once
#include <cstddef>
#include <cstdint>
#include <limits>

namespace liveshell_blur3 {
enum class Axis : unsigned { Horizontal, Vertical };
namespace detail {
inline bool fail(const char*& error, const char* message) noexcept { error = message; return false; }
inline bool extent(int width, int height, std::size_t& bytes, const char*& error) noexcept {
    if (width < 1 || height < 1 || width > 2048 || height > 2048)
        return fail(error, "Invalid blur extent");
    const auto w = static_cast<std::size_t>(width), h = static_cast<std::size_t>(height);
    if (w > std::numeric_limits<std::size_t>::max() / h / 4)
        return fail(error, "Blur byte count overflow");
    bytes = w * h * 4;
    return true;
}
struct Range { std::uintptr_t begin, end; };
inline bool range(const void* data, std::size_t count, Range& result, const char*& error) noexcept {
    if (!data) return fail(error, "Null blur buffer");
    const auto address = reinterpret_cast<std::uintptr_t>(data);
    if (count > std::numeric_limits<std::uintptr_t>::max() - address)
        return fail(error, "Blur address range overflow");
    result = {address, address + count};
    return true;
}
inline bool overlap(const Range& a, const Range& b) noexcept { return a.begin < b.end && b.begin < a.end; }
inline void apply(const std::uint8_t* src, std::uint8_t* dst, int width, int height, Axis axis) noexcept {
    const auto stride = static_cast<std::size_t>(width) * 4;
    for (int y = 0; y < height; ++y) for (int x = 0; x < width; ++x) {
        const auto center = static_cast<std::size_t>(y) * stride + static_cast<std::size_t>(x) * 4;
        const auto offset = axis == Axis::Horizontal ? std::size_t(4) : stride;
        const bool first = axis == Axis::Horizontal ? x == 0 : y == 0;
        const bool last = axis == Axis::Horizontal ? x == width - 1 : y == height - 1;
        const auto left = first ? center : center - offset;
        const auto right = last ? center : center + offset;
        for (std::size_t c = 0; c < 4; ++c)
            dst[center + c] = static_cast<std::uint8_t>((unsigned(src[left + c]) + 2u * src[center + c] + src[right + c] + 2u) / 4u);
    }
}
}

// Caller owns exact width*height*4 readable/writable bytes, max2048x2048.
// No allocation, GL, Canvas, alpha premultiplication, or hidden-RGB exceptions.
// Error is a borrowed static literal, nullptr on success; storage is independent
// of all buffers. Flat address ranges must be representable by uintptr_t.
// Invalid input changes no buffer. Single pass requires disjoint src/dst.
inline bool pass(const std::uint8_t* src, std::size_t srcBytes, std::uint8_t* dst, std::size_t dstBytes,
                 int width, int height, Axis axis, const char*& error) noexcept {
    std::size_t bytes = 0;
    detail::Range input {}, output {};
    if (!detail::extent(width, height, bytes, error)) return false;
    if (srcBytes != bytes || dstBytes != bytes) return detail::fail(error, "Incorrect blur byte count");
    if (axis != Axis::Horizontal && axis != Axis::Vertical) return detail::fail(error, "Invalid blur axis");
    if (!detail::range(src, bytes, input, error) || !detail::range(dst, bytes, output, error)) return false;
    if (detail::overlap(input, output)) return detail::fail(error, "Blur pass buffers overlap");
    detail::apply(src, dst, width, height, axis);
    error = nullptr;
    return true;
}

// Horizontal then vertical, each independently half-up quantized to RGBA8.
// temp must be disjoint from input/output. Output can equal input EXACTLY or
// be disjoint, never partially overlap. Validate all three before either write.
inline bool two_pass(const std::uint8_t* src, std::size_t srcBytes, std::uint8_t* temp, std::size_t tempBytes,
                     std::uint8_t* out, std::size_t outBytes, int width, int height, const char*& error) noexcept {
    std::size_t bytes = 0;
    detail::Range input {}, scratch {}, output {};
    if (!detail::extent(width, height, bytes, error)) return false;
    if (srcBytes != bytes || tempBytes != bytes || outBytes != bytes) return detail::fail(error, "Incorrect blur byte count");
    if (!detail::range(src, bytes, input, error) || !detail::range(temp, bytes, scratch, error) ||
        !detail::range(out, bytes, output, error)) return false;
    if (detail::overlap(input, scratch) || detail::overlap(output, scratch) ||
        (input.begin != output.begin && detail::overlap(input, output)))
        return detail::fail(error, "Blur chain buffers overlap");
    detail::apply(src, temp, width, height, Axis::Horizontal);
    detail::apply(temp, out, width, height, Axis::Vertical);
    error = nullptr;
    return true;
}
}
