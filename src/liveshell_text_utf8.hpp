// Strict UTF-8 decoding and bounded single-line text runs.
#pragma once
#include <array>
#include <cstddef>

namespace liveshell_text_utf8 {
inline constexpr std::size_t max_run_length = 128;
struct Codepoints {
    std::array<unsigned, max_run_length> values{};
    std::size_t count = 0;
};

inline bool single_line_scalar(unsigned code) noexcept {
    return code >= 32 && code <= 0x10ffff && !(code >= 0x7f && code <= 0x9f) &&
           !(code >= 0xd800 && code <= 0xdfff) && code != 0x2028 && code != 0x2029;
}

inline bool next_scalar(const char* text,std::size_t size,std::size_t& offset,unsigned& scalar) noexcept {
    if (!text || offset >= size) return false;
    auto at = offset;
    const unsigned first = static_cast<unsigned char>(text[at++]);
    unsigned code = first, minimum = 0, count = 0;
    if (first >= 0xc2 && first <= 0xdf) {
        code = first & 0x1f;
        minimum = 0x80;
        count = 1;
    } else if (first >= 0xe0 && first <= 0xef) {
        code = first & 0xf;
        minimum = 0x800;
        count = 2;
    } else if (first >= 0xf0 && first <= 0xf4) {
        code = first & 7;
        minimum = 0x10000;
        count = 3;
    } else if (first >= 0x80) {
        return false;
    }
    if (count > size - at) return false;
    for (unsigned j = 0; j < count; ++j) {
        const unsigned byte = static_cast<unsigned char>(text[at++]);
        if ((byte & 0xc0) != 0x80) return false;
        code = (code << 6) | (byte & 0x3f);
    }
    if (code < minimum || code > 0x10ffff || (code >= 0xd800 && code <= 0xdfff)) return false;
    scalar = code;
    offset = at;
    return true;
}

inline bool decode(const char* text, std::size_t size, Codepoints& out) noexcept {
    if ((!text && size) || size > max_run_length * 4) return false;
    Codepoints decoded;
    std::size_t offset = 0;
    while (offset < size) {
        unsigned code;
        if (decoded.count == max_run_length || !next_scalar(text,size,offset,code) || !single_line_scalar(code)) return false;
        decoded.values[decoded.count++] = code;
    }
    out = decoded;
    return true;
}
} // namespace liveshell_text_utf8
