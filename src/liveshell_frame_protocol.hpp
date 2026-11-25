#pragma once

#include <cstddef>
#include <cstdint>

// Fixed headers only: callers must collect all 32 bytes before decoding, then
// validate the response and request match before allocating or reading pixels.
namespace liveshell_frame {
inline constexpr std::size_t request_size = 32;
inline constexpr std::size_t response_size = 32;
inline constexpr std::uint32_t max_frame_bytes = 8294400;

struct Request {
    std::uint32_t sequence;
    std::uint16_t width, height;
    std::uint64_t active_us;
    std::uint32_t mode = 1;
};

struct Response {
    std::uint32_t sequence;
    std::uint16_t width, height;
    std::uint32_t frame_bytes;
    std::uint32_t format = 1, status = 0;
};

namespace detail {
inline bool dimensions(std::uint16_t width, std::uint16_t height) {
    return (width == 320 && height == 180) ||
           (width == 640 && height == 360) ||
           (width == 1280 && height == 720) ||
           (width == 1920 && height == 1080);
}
inline std::uint64_t read(const std::uint8_t* p, unsigned bytes) {
    std::uint64_t value = 0;
    for (unsigned i = 0; i < bytes; ++i)
        value |= std::uint64_t(p[i]) << (i * 8);
    return value;
}
inline void write(std::uint8_t* p, std::uint64_t value, unsigned bytes) {
    for (unsigned i = 0; i < bytes; ++i)
        p[i] = static_cast<std::uint8_t>(value >> (i * 8));
}
inline bool prefix(const std::uint8_t* p, std::size_t size, char kind) {
    return p && size == 32 && p[0] == 'L' && p[1] == 'S' &&
           p[2] == 'R' && p[3] == kind && read(p + 4, 2) == 1 &&
           read(p + 6, 2) == 32 && read(p + 28, 4) == 0;
}
inline void prefix(std::uint8_t* p, char kind, std::uint32_t sequence,
                   std::uint16_t width, std::uint16_t height) {
    p[0] = 'L'; p[1] = 'S'; p[2] = 'R'; p[3] = kind;
    write(p + 4, 1, 2); write(p + 6, 32, 2);
    write(p + 8, sequence, 4);
    write(p + 12, width, 2); write(p + 14, height, 2);
    write(p + 28, 0, 4);
}
} // namespace detail

inline bool valid_request(const Request& r) {
    return r.sequence != 0 && detail::dimensions(r.width, r.height) &&
           r.active_us <= UINT64_C(604800000000) && r.mode == 1;
}
inline bool valid_response(const Response& r) {
    if (r.sequence == 0 || !detail::dimensions(r.width, r.height) ||
        r.format != 1 || r.status > 2)
        return false;
    const std::uint64_t expected = std::uint64_t(r.width) * r.height * 4;
    return r.status == 0 ? expected <= max_frame_bytes && r.frame_bytes == expected
                         : r.frame_bytes == 0;
}
inline bool response_matches(const Response& response, const Request& request) {
    return valid_request(request) && valid_response(response) &&
           response.sequence == request.sequence &&
           response.width == request.width && response.height == request.height;
}
inline bool encode_request(const Request& r, std::uint8_t* out, std::size_t size) {
    if (!out || size != request_size || !valid_request(r)) return false;
    detail::prefix(out, 'Q', r.sequence, r.width, r.height);
    detail::write(out + 16, r.active_us, 8);
    detail::write(out + 24, r.mode, 4);
    return true;
}
inline bool decode_request(const std::uint8_t* in, std::size_t size, Request& out) {
    if (!detail::prefix(in, size, 'Q')) return false;
    const Request candidate{
        static_cast<std::uint32_t>(detail::read(in + 8, 4)),
        static_cast<std::uint16_t>(detail::read(in + 12, 2)),
        static_cast<std::uint16_t>(detail::read(in + 14, 2)),
        detail::read(in + 16, 8),
        static_cast<std::uint32_t>(detail::read(in + 24, 4))};
    if (!valid_request(candidate)) return false;
    out = candidate;
    return true;
}
inline bool encode_response(const Response& r, std::uint8_t* out, std::size_t size) {
    if (!out || size != response_size || !valid_response(r)) return false;
    detail::prefix(out, 'P', r.sequence, r.width, r.height);
    detail::write(out + 16, r.frame_bytes, 4);
    detail::write(out + 20, r.format, 4);
    detail::write(out + 24, r.status, 4);
    return true;
}
inline bool decode_response(const std::uint8_t* in, std::size_t size, Response& out) {
    if (!detail::prefix(in, size, 'P')) return false;
    const Response candidate{
        static_cast<std::uint32_t>(detail::read(in + 8, 4)),
        static_cast<std::uint16_t>(detail::read(in + 12, 2)),
        static_cast<std::uint16_t>(detail::read(in + 14, 2)),
        static_cast<std::uint32_t>(detail::read(in + 16, 4)),
        static_cast<std::uint32_t>(detail::read(in + 20, 4)),
        static_cast<std::uint32_t>(detail::read(in + 24, 4))};
    if (!valid_response(candidate)) return false;
    out = candidate;
    return true;
}
} // namespace liveshell_frame
