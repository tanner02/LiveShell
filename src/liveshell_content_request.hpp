// Logical content.txt option values, not standalone filesystem paths. GPL-3.0.
#pragma once
#include "liveshell_scene_source.hpp"
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>

namespace liveshell_content_request {
struct Request {
    std::string name; // Empty is represented by "-".
    std::uint64_t revision = 0;
    std::uint64_t source = 0;
};

namespace detail {
inline bool reject(std::string& error, const char* reason) { error = reason; return false; }
inline bool decimal(std::string_view text, std::uint64_t& out) {
    if (text.empty() || (text.size() > 1 && text.front() == '0')) return false;
    std::uint64_t value = 0;
    for (const char c : text) {
        if (c < '0' || c > '9') return false;
        const auto digit = static_cast<std::uint64_t>(c - '0');
        if (value > UINT64_MAX / 10 || (value == UINT64_MAX / 10 && digit > UINT64_MAX % 10)) return false;
        value = value * 10 + digit;
    }
    out = value;
    return true;
}
inline bool valid(const Request& value, std::string& error) {
    if (!value.revision) return reject(error, "Content revision must be nonzero");
    if (value.name.empty()) {
        if (value.source) return reject(error, "Empty content must have source zero");
    } else if (!liveshell_scene_source::basename(value.name)) return reject(error, "Invalid content basename");
    return true;
}
} // namespace detail

// Error storage must be separate from input/output storage. Failures preserve
// the output; success replaces it and clears error. Bounded strings may allocate.
inline bool parse(const char* data, std::size_t size, Request& out, std::string& error) {
    if (!data || size == 0 || size > 124) return detail::reject(error, "Invalid content request length");
    if (data[size - 1] == '\n') --size;
    const std::string_view line(data, size);
    for (const char c : line)
        if (static_cast<unsigned char>(c) < 32 || static_cast<unsigned char>(c) > 126)
            return detail::reject(error, "Invalid content request character");
    std::string_view fields[3];
    std::size_t count = 0, at = 0;
    for (;;) {
        if (count == 3 || at == line.size()) return detail::reject(error, "Invalid content request fields");
        const auto end = line.find(' ', at);
        if (end == at) return detail::reject(error, "Invalid content request fields");
        fields[count++] = line.substr(at, end == std::string_view::npos ? end : end - at);
        if (end == std::string_view::npos) break;
        at = end + 1;
    }
    if (count < 2) return detail::reject(error, "Invalid content request fields");
    Request candidate;
    if (!detail::decimal(fields[1], candidate.revision)) return detail::reject(error, "Invalid content revision");
    if (count == 3 && !detail::decimal(fields[2], candidate.source)) return detail::reject(error, "Invalid source ID");
    if (fields[0] != "-") {
        if (!liveshell_scene_source::basename(fields[0])) return detail::reject(error, "Invalid content basename");
        candidate.name.assign(fields[0].data(), fields[0].size());
    }
    if (!detail::valid(candidate, error)) return false;
    out = std::move(candidate);
    error.clear();
    return true;
}

inline bool encode(const Request& value, std::string& out, std::string& error) {
    if (!detail::valid(value, error)) return false;
    std::string candidate = (value.name.empty() ? std::string("-") : value.name) + " " +
        std::to_string(value.revision) + " " + std::to_string(value.source) + "\n";
    if (candidate.size() > 124) return detail::reject(error, "Content request too long");
    out = std::move(candidate);
    error.clear();
    return true;
}
} // namespace liveshell_content_request
