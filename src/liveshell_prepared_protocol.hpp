// Selected-source GPU frames. Independent of the fixed-scene v1 probe. GPL-3.0.
#pragma once
#include "liveshell_web_audio.hpp"
#include "liveshell_web_properties.hpp"
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <optional>
#include <vector>

namespace liveshell_prepared {
inline constexpr std::size_t header_bytes = 64;
inline constexpr std::uint32_t max_body_bytes = 6u << 20;
inline constexpr std::uint32_t max_frame_bytes = 1920u * 1080u * 4u;
inline constexpr std::size_t web_body_bytes = 80;
inline constexpr std::size_t web_spectrum_body_bytes =
    web_body_bytes + liveshell_web_audio::Spectrum{}.size() * 4;
static_assert(sizeof(float) == 4 && std::numeric_limits<float>::is_iec559,
              "Web spectra require IEEE 754 binary32 floats");
static_assert(sizeof(double) == 8 && std::numeric_limits<double>::is_iec559,
              "Web pointer coordinates require IEEE 754 binary64 floats");
using WebPointer = std::array<double,2>;
inline bool valid_web_pointer(const WebPointer& pointer) {
    const auto [x,y] = pointer;
    return x >= 0 && x <= 1 && y >= 0 && y <= 1;
}
struct WebPlayback {
    std::uint64_t resume = 0;
    int fps = 30;
};
struct Header {
    std::uint32_t sequence = 0;
    std::uint64_t source = 0;
    std::uint16_t width = 0, height = 0, assets = 0;
    std::uint16_t status = 0; // Response: 0 RGBA8, 1 unavailable, 2 rejected.
    std::uint32_t bytes = 0;
    std::uint64_t active_us = 0;
};
namespace protocol_detail {
inline std::uint64_t read(const std::uint8_t* p, unsigned n) {
    std::uint64_t v = 0;
    for (unsigned i = 0; i < n; ++i) v |= std::uint64_t(p[i]) << (i * 8);
    return v;
}
inline void write(std::uint8_t* p, std::uint64_t v, unsigned n) {
    for (unsigned i = 0; i < n; ++i) p[i] = std::uint8_t(v >> (i * 8));
}
inline constexpr std::size_t max_web_settings_wire_bytes = 2 +
    liveshell_web_properties::maxBatchBytes + 5 * liveshell_web_properties::maxSettings;
constexpr std::uint8_t web_spectrum_flag = 1, web_pointer_flag = 2;
enum class WebSettingTag : std::uint8_t { Boolean, Number, String };

inline void append_web_settings(std::vector<std::uint8_t>& body,
                                const liveshell_web_properties::Batch& settings) {
    const auto append = [&](std::uint64_t value, unsigned size) {
        const auto offset = body.size();
        body.resize(offset + size);
        write(body.data() + offset,value,size);
    };
    append(settings.size(),2);
    for (const auto& [name,value] : settings) {
        append(name.size(),2);
        const auto tag = std::holds_alternative<bool>(value) ? WebSettingTag::Boolean :
            std::holds_alternative<double>(value) ? WebSettingTag::Number : WebSettingTag::String;
        body.push_back(std::uint8_t(tag));
        body.insert(body.end(),name.begin(),name.end());
        if (const auto* boolean = std::get_if<bool>(&value)) {
            body.push_back(*boolean ? 1 : 0);
        } else if (const auto* number = std::get_if<double>(&value)) {
            std::uint64_t bits;
            std::memcpy(&bits,number,sizeof(bits));
            append(bits,8);
        } else {
            const auto& string = std::get<std::string>(value);
            append(string.size(),2);
            body.insert(body.end(),string.begin(),string.end());
        }
    }
}

inline bool decode_web_settings(const std::uint8_t* p, std::size_t size,
                                liveshell_web_properties::Batch& settings) {
    using namespace liveshell_web_properties;
    if (size < 2 || size > max_web_settings_wire_bytes) return false;
    const auto count = read(p,2);
    if (!count || count > maxSettings) return false;
    p += 2;
    size -= 2;
    settings.reserve(count);
    for (std::size_t i = 0; i < count; ++i) {
        if (size < 3) return false;
        const auto nameSize = read(p,2);
        const auto tag = WebSettingTag(p[2]);
        p += 3;
        size -= 3;
        if (!nameSize || nameSize > maxNameBytes || nameSize > size) return false;
        std::string name(reinterpret_cast<const char*>(p),nameSize);
        p += nameSize;
        size -= nameSize;
        switch (tag) {
        case WebSettingTag::Boolean:
            if (!size || *p > 1) return false;
            settings.emplace_back(std::move(name),*p++ != 0);
            --size;
            break;
        case WebSettingTag::Number: {
            if (size < 8) return false;
            const auto bits = read(p,8);
            double number;
            std::memcpy(&number,&bits,sizeof(number));
            settings.emplace_back(std::move(name),number);
            p += 8;
            size -= 8;
            break;
        }
        case WebSettingTag::String: {
            if (size < 2) return false;
            const auto stringSize = read(p,2);
            p += 2;
            size -= 2;
            if (stringSize > maxStringBytes || stringSize > size) return false;
            settings.emplace_back(std::move(name),std::string(reinterpret_cast<const char*>(p),stringSize));
            p += stringSize;
            size -= stringSize;
            break;
        }
        default:
            return false;
        }
    }
    return size == 0 && valid(settings);
}
inline bool extent(const Header& h) {
    return (h.width == 320 && h.height == 180) || (h.width == 640 && h.height == 360) ||
           (h.width == 1280 && h.height == 720) || (h.width == 1920 && h.height == 1080);
}
inline bool common(const Header& h) {
    return h.sequence && h.source && extent(h) && h.active_us <= UINT64_C(1000000000000000);
}
inline bool valid(const Header& h, bool response) {
    if (!common(h)) return false;
    if (!response) return h.status == 0 && h.assets <= 1024 && h.bytes >= 80 && h.bytes <= max_body_bytes;
    if (h.assets != 0 || h.status > 2) return false;
    return h.status ? h.bytes == 0 : h.bytes == std::uint32_t(h.width) * h.height * 4;
}
inline bool encode(const Header& h, bool response, std::uint8_t* p, std::size_t n) {
    if (!p || n != header_bytes || !valid(h, response)) return false;
    std::memset(p, 0, n);
    std::memcpy(p, "LSPF", 4);
    write(p + 4, 2, 2); write(p + 6, response ? 2 : 1, 2);
    write(p + 8, header_bytes, 4); write(p + 12, h.sequence, 4);
    write(p + 16, h.source, 8); write(p + 24, h.width, 2); write(p + 26, h.height, 2);
    write(p + 28, h.assets, 2); write(p + 30, h.status, 2); write(p + 32, h.bytes, 4);
    write(p + 36, h.active_us, 8);
    return true;
}
inline bool decode(const std::uint8_t* p, std::size_t n, bool response, Header& out) {
    if (!p || n != header_bytes || std::memcmp(p, "LSPF", 4) || read(p + 4, 2) != 2 ||
        read(p + 6, 2) != (response ? 2u : 1u) || read(p + 8, 4) != header_bytes) return false;
    for (std::size_t i = 44; i < n; ++i) if (p[i]) return false;
    Header h;
    h.sequence = std::uint32_t(read(p + 12, 4)); h.source = read(p + 16, 8);
    h.width = std::uint16_t(read(p + 24, 2)); h.height = std::uint16_t(read(p + 26, 2));
    h.assets = std::uint16_t(read(p + 28, 2)); h.status = std::uint16_t(read(p + 30, 2));
    h.bytes = std::uint32_t(read(p + 32, 4)); h.active_us = read(p + 36, 8);
    if (!valid(h, response)) return false;
    out = h;
    return true;
}
} // namespace protocol_detail
inline bool valid_request(const Header& h) { return protocol_detail::valid(h, false); }
inline bool valid_response(const Header& h) { return protocol_detail::valid(h, true); }
inline bool encode_request(const Header& h, std::uint8_t* p, std::size_t n) { return protocol_detail::encode(h, false, p, n); }
inline bool encode_response(const Header& h, std::uint8_t* p, std::size_t n) { return protocol_detail::encode(h, true, p, n); }
inline bool decode_request(const std::uint8_t* p, std::size_t n, Header& h) { return protocol_detail::decode(p, n, false, h); }
inline bool decode_response(const std::uint8_t* p, std::size_t n, Header& h) { return protocol_detail::decode(p, n, true, h); }
// Optional control exchange before the first frame request on a connection.
// A legacy LSPF v2 server closes the connection on the unknown request type.
inline void encode_compact_scene_control(std::uint8_t (&wire)[header_bytes], bool acknowledgement) {
    std::memset(wire, 0, sizeof(wire));
    std::memcpy(wire, "LSPF", 4);
    using protocol_detail::write;
    write(wire + 4, 2, 2);
    write(wire + 6, acknowledgement ? 4 : 3, 2);
    write(wire + 8, header_bytes, 4);
}
inline bool is_compact_scene_control(const std::uint8_t (&wire)[header_bytes], bool acknowledgement) {
    std::uint8_t expected[header_bytes];
    encode_compact_scene_control(expected, acknowledgement);
    return std::memcmp(wire, expected, sizeof(wire)) == 0;
}
inline constexpr std::uint16_t compact_scene_flag = 8;
inline bool is_compact_scene_body(const std::uint8_t* body, std::size_t size) {
    return body && size >= 8 && std::memcmp(body, "LSPS", 4) == 0 &&
        (protocol_detail::read(body + 6, 2) & compact_scene_flag) != 0;
}
inline bool response_matches(const Header& response, const Header& request) {
    return valid_request(request) && valid_response(response) &&
        response.sequence == request.sequence && response.source == request.source &&
        response.width == request.width && response.height == request.height && response.active_us == request.active_us;
}
// Version 1 reserves everything after the epoch. Version 2 stores a little-endian
// resume serial and the FPS. Version 3 appends a little-endian float spectrum.
// Version 4 also carries two little-endian normalized pointer coordinates.
// Version 5 adds a nonempty settings batch after the optional spectrum and
// uses byte 5 to indicate spectrum (bit 0) and pointer (bit 1) presence.
inline void encode_web_body(std::uint8_t* body,std::uint64_t epoch) {
    std::memset(body,0,web_body_bytes);
    std::memcpy(body,"LSWB",4);
    body[4] = 1;
    protocol_detail::write(body+8,epoch,8);
}
inline bool encode_web_body(std::uint8_t* body,std::uint64_t epoch,const WebPlayback& playback) {
    if (!body || !epoch || playback.fps < 1 || playback.fps > 60) return false;
    encode_web_body(body,epoch);
    if (playback.resume || playback.fps != WebPlayback{}.fps) {
        body[4] = 2;
        protocol_detail::write(body+16,playback.resume,8);
        body[24] = std::uint8_t(playback.fps);
    }
    return true;
}
inline bool encode_web_body(std::vector<std::uint8_t>& body,std::uint64_t epoch,
                            const WebPlayback& playback,
                            const std::optional<liveshell_web_audio::Spectrum>& spectrum,
                            const std::optional<WebPointer>& pointer = {},
                            const liveshell_web_properties::Batch& settings = {}) {
    std::uint8_t prefix[web_body_bytes];
    if (!encode_web_body(prefix,epoch,playback) ||
            (spectrum && !liveshell_web_audio::valid(*spectrum)) ||
            (pointer && !valid_web_pointer(*pointer)) ||
            (!settings.empty() && !liveshell_web_properties::valid(settings))) return false;
    body.resize(spectrum ? web_spectrum_body_bytes : web_body_bytes);
    std::memcpy(body.data(),prefix,sizeof(prefix));
    if (spectrum) {
        body[4] = 3;
        body[24] = std::uint8_t(playback.fps);
        for (std::size_t i = 0; i < spectrum->size(); ++i) {
            std::uint32_t bits;
            std::memcpy(&bits,&(*spectrum)[i],sizeof(bits));
            protocol_detail::write(body.data()+web_body_bytes+i*4,bits,4);
        }
    }
    if (pointer) {
        body[4] = 4;
        body[24] = std::uint8_t(playback.fps);
        for (std::size_t i = 0; i < pointer->size(); ++i) {
            std::uint64_t bits;
            std::memcpy(&bits,&(*pointer)[i],sizeof(bits));
            protocol_detail::write(body.data()+32+i*8,bits,8);
        }
    }
    if (!settings.empty()) {
        body[4] = 5;
        body[5] = (spectrum ? protocol_detail::web_spectrum_flag : 0) |
            (pointer ? protocol_detail::web_pointer_flag : 0);
        body[24] = std::uint8_t(playback.fps);
        protocol_detail::append_web_settings(body,settings);
    }
    return true;
}
inline bool decode_web_body(const Header& header,const std::uint8_t* body,std::size_t size,
                            std::uint64_t& epoch,WebPlayback& playback,
                            std::optional<liveshell_web_audio::Spectrum>& spectrum,
                            std::optional<WebPointer>* pointer = nullptr,
                            liveshell_web_properties::Batch* settings = nullptr) {
    const bool web_extent = (header.width == 320 && header.height == 180) ||
                            (header.width == 640 && header.height == 360) ||
                            (header.width == 1920 && header.height == 1080);
    if (!body || size < web_body_bytes || header.bytes != size ||
            !web_extent || header.assets != 0 ||
            std::memcmp(body,"LSWB",4) || body[6] || body[7]) return false;
    const auto version = body[4];
    if (version < 1 || version > 5) return false;
    const bool extended = version == 5;
    constexpr auto allowedFlags = protocol_detail::web_spectrum_flag | protocol_detail::web_pointer_flag;
    if (extended ? (!settings || (body[5] & ~allowedFlags)) :
            (body[5] || (size != web_body_bytes && size != web_spectrum_body_bytes))) return false;
    const bool audio = extended ? (body[5] & protocol_detail::web_spectrum_flag) != 0 :
        size == web_spectrum_body_bytes;
    const bool hasPointer = extended ? (body[5] & protocol_detail::web_pointer_flag) != 0 : version == 4;
    const auto prefixSize = audio ? web_spectrum_body_bytes : web_body_bytes;
    if (size < prefixSize || (version < 4 && (version == 3) != audio) ||
            (hasPointer && !pointer)) return false;
    const auto value = protocol_detail::read(body+8,8);
    if (!value) return false;
    WebPlayback state;
    if (version >= 2) {
        state.resume = protocol_detail::read(body+16,8);
        state.fps = body[24];
        if (state.fps < 1 || state.fps > 60) return false;
    }
    for (std::size_t i = version == 1 ? 16 : 25; i < web_body_bytes; ++i)
        if (body[i] && (!hasPointer || i < 32 || i >= 48)) return false;
    std::optional<WebPointer> position;
    if (hasPointer) {
        position.emplace();
        for (std::size_t i = 0; i < position->size(); ++i) {
            const auto bits = protocol_detail::read(body+32+i*8,8);
            std::memcpy(&(*position)[i],&bits,sizeof(bits));
        }
        if (!valid_web_pointer(*position)) return false;
    }
    std::optional<liveshell_web_audio::Spectrum> decodedSpectrum;
    if (audio) {
        liveshell_web_audio::Spectrum bins;
        for (std::size_t i = 0; i < bins.size(); ++i) {
            const auto bits = std::uint32_t(protocol_detail::read(body+web_body_bytes+i*4,4));
            std::memcpy(&bins[i],&bits,sizeof(bits));
        }
        if (!liveshell_web_audio::valid(bins)) return false;
        decodedSpectrum = bins;
    }
    liveshell_web_properties::Batch decodedSettings;
    if (extended && !protocol_detail::decode_web_settings(body+prefixSize,size-prefixSize,decodedSettings))
        return false;
    epoch = value;
    playback = state;
    spectrum = decodedSpectrum;
    if (pointer) *pointer = position;
    if (settings) *settings = std::move(decodedSettings);
    return true;
}
inline bool decode_web_body(const Header& header,const std::uint8_t* body,std::size_t size,
                            std::uint64_t& epoch,WebPlayback& playback) {
    if (size != web_body_bytes) return false;
    std::optional<liveshell_web_audio::Spectrum> spectrum;
    return decode_web_body(header,body,size,epoch,playback,spectrum);
}
inline bool decode_web_body(const Header& header,const std::uint8_t* body,std::size_t size,std::uint64_t& epoch) {
    WebPlayback playback;
    return decode_web_body(header,body,size,epoch,playback);
}
} // namespace liveshell_prepared
