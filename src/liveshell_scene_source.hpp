// Bounded selected-scene descriptors. No filesystem or transport access. GPL-3.0.
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>

namespace liveshell_scene_source {

struct Descriptor {
    enum Kind : std::uint8_t { Scene, Web };
    std::uint64_t id = 0; // Opaque change token, not a hash or security credential.
    std::uint32_t bytes = 0;
    Kind kind = Scene;
    std::string name;
};
using Kind = Descriptor::Kind;

inline bool basename(std::string_view name) {
    if (name.size() < 5 || name.size() > 80 || name.substr(name.size() - 4) != ".lsw") return false;
    for (std::size_t i = 0; i < name.size() - 4; ++i) {
        const auto c = static_cast<unsigned char>(name[i]);
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
              (c >= '0' && c <= '9') || c == '_' || c == '-')) return false;
    }
    return true;
}

namespace detail {
inline bool reject(std::string& error, const char* reason) {
    error = reason;
    return false;
}
inline bool decimal(std::string_view token, std::uint64_t maximum, std::uint64_t& value) {
    if (token.empty() || (token.size() > 1 && token.front() == '0')) return false;
    std::uint64_t number = 0;
    for (const char c : token) {
        if (c < '0' || c > '9') return false;
        const auto digit = static_cast<std::uint64_t>(c - '0');
        if (number > maximum / 10 || (number == maximum / 10 && digit > maximum % 10)) return false;
        number = number * 10 + digit;
    }
    value = number;
    return true;
}
inline bool valid(const Descriptor& source, std::string& error) {
    if (source.id == 0) return reject(error, "Source ID must be nonzero");
    if (source.bytes < 12 || source.bytes > 32u * 1024u * 1024u)
        return reject(error, "Source size must be 12 bytes to 32 MiB");
    if (source.kind != Descriptor::Scene && source.kind != Descriptor::Web)
        return reject(error, "Unknown source kind");
    if (!basename(source.name)) return reject(error, "Invalid source basename");
    return true;
}
} // namespace detail

inline bool parse(const char* data, std::size_t size, Descriptor& out, std::string& error) {
    // Reject oversized input before examining or copying any caller bytes.
    if (!data || size == 0 || size > 128) return detail::reject(error, "Invalid source descriptor length");
    if (data[size - 1] != '\n') return detail::reject(error, "Source descriptor needs a final newline");
    const std::string_view line(data, size - 1);
    for (const auto c : line)
        if (static_cast<unsigned char>(c) < 32 || static_cast<unsigned char>(c) > 126)
            return detail::reject(error, "Invalid source descriptor character");
    std::string_view fields[5];
    std::size_t at = 0;
    for (std::size_t i = 0; i < 5; ++i) {
        const auto end = line.find(' ', at);
        if (i < 4) {
            if (end == std::string_view::npos || end == at)
                return detail::reject(error, "Invalid source descriptor fields");
            fields[i] = line.substr(at, end - at);
            at = end + 1;
        } else {
            if (end != std::string_view::npos || at == line.size())
                return detail::reject(error, "Invalid source descriptor fields");
            fields[i] = line.substr(at);
        }
    }
    if (fields[0] != "LSGS1") return detail::reject(error, "Unknown source descriptor version");
    std::uint64_t id = 0, bytes = 0;
    if (!detail::decimal(fields[1], UINT64_MAX, id)) return detail::reject(error, "Invalid source ID");
    if (!detail::decimal(fields[2], UINT32_MAX, bytes)) return detail::reject(error, "Invalid source size");
    Descriptor candidate;
    candidate.id = id;
    candidate.bytes = static_cast<std::uint32_t>(bytes);
    if (fields[3] == "scene") candidate.kind = Descriptor::Scene;
    else if (fields[3] == "web") candidate.kind = Descriptor::Web;
    else return detail::reject(error, "Unknown source kind");
    if (!basename(fields[4])) return detail::reject(error, "Invalid source basename");
    candidate.name.assign(fields[4].data(), fields[4].size());
    if (!detail::valid(candidate, error)) return false;
    out = std::move(candidate);
    error.clear();
    return true;
}

inline bool encode(const Descriptor& source, std::string& out, std::string& error) {
    if (!detail::valid(source, error)) return false;
    std::string candidate = "LSGS1 " + std::to_string(source.id) + " " + std::to_string(source.bytes) +
        (source.kind == Descriptor::Scene ? " scene " : " web ") + source.name + "\n";
    if (candidate.size() > 128) return detail::reject(error, "Source descriptor too long");
    out = std::move(candidate);
    error.clear();
    return true;
}

inline std::string snapshot_filename(std::uint64_t id) {
    if (id == 0) return {};
    std::string name = "source-0000000000000000.lsw";
    constexpr char hex[] = "0123456789abcdef";
    for (std::size_t i = 0; i < 16; ++i) {
        name[22 - i] = hex[id & 15];
        id >>= 4;
    }
    return name;
}

} // namespace liveshell_scene_source
