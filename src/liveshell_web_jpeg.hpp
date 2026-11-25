// Decode bounded Web wallpaper video frames and bitmap images. GPL-3.0.
#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <vector>

namespace liveshell_web {
inline constexpr int max_video_jpeg_dimension = 640;
inline constexpr std::size_t max_video_jpeg_bytes = 1u << 20;
inline constexpr int max_web_bitmap_axis=4096;
inline constexpr std::size_t max_web_bitmap_bytes=16u<<20;
inline constexpr std::size_t max_web_decoder_allocation=32u<<20;
}

// stb_image v2.32 from nothings/stb@9f755b604db3492df2cbeb39bf84b81e3e3932e3.
// Keep the third-party header unchanged, with both upstream licenses intact.
// Some damaged JPEGs are partially decoded. Zero the decoder's scratch planes
// so pixels left untouched by a damaged scan cannot expose previous allocations.
#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_JPEG
#define STBI_ONLY_PNG
#define STBI_NO_STDIO
#define STBI_NO_SIMD
#define STBI_NO_LINEAR
#define STBI_NO_FAILURE_STRINGS
#define STBI_MAX_DIMENSIONS liveshell_web::max_web_bitmap_axis
#define STBI_MALLOC(size) ((size)<=liveshell_web::max_web_decoder_allocation?std::calloc(1, (size)):nullptr)
#define STBI_REALLOC(pointer, size) ((size)<=liveshell_web::max_web_decoder_allocation?std::realloc((pointer), (size)):nullptr)
#define STBI_FREE(pointer) std::free(pointer)
#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wunused-value"
#endif
#include "stb_image.h"
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif
#undef STBI_FREE
#undef STBI_REALLOC
#undef STBI_MALLOC
#undef STBI_MAX_DIMENSIONS
#undef STBI_NO_FAILURE_STRINGS
#undef STBI_NO_LINEAR
#undef STBI_NO_SIMD
#undef STBI_NO_STDIO
#undef STBI_ONLY_JPEG
#undef STBI_ONLY_PNG
#undef STB_IMAGE_IMPLEMENTATION
#undef STB_IMAGE_STATIC

namespace liveshell_web {
namespace video_jpeg_detail {
inline unsigned read_be16(const std::uint8_t* bytes) noexcept {
    return (unsigned(bytes[0]) << 8) | bytes[1];
}

// Only accept one complete baseline scan (one gray or three color components).
// This is the subset emitted by the clip importer.
inline bool baseline_frame(const std::uint8_t* bytes, std::size_t size,
                           int width, int height) noexcept {
    if (size < 4 || read_be16(bytes) != 0xffd8) return false;
    std::array<std::uint8_t,3> component_ids{};
    unsigned components = 0;
    for (std::size_t at = 2; at < size;) {
        if (bytes[at++] != 0xff) return false;
        while (at < size && bytes[at] == 0xff) ++at;
        if (size - at < 3) return false;
        const unsigned marker = bytes[at++];
        const unsigned length = read_be16(bytes + at);
        if (length < 2 || length > size - at) return false;
        const auto* payload = bytes + at + 2;
        at += length;
        if (marker == 0xc0) {
            if (components || length < 8 || payload[0] != 8 ||
                read_be16(payload + 1) != unsigned(height) ||
                read_be16(payload + 3) != unsigned(width)) return false;
            components = payload[5];
            if ((components != 1 && components != 3) || length != 8 + components * 3)
                return false;
            unsigned blocks = 0;
            for (unsigned i = 0; i < components; ++i) {
                const auto* component = payload + 6 + i * 3;
                const auto known = component_ids.begin() + i;
                const unsigned h = component[1] >> 4, v = component[1] & 15;
                if (std::find(component_ids.begin(), known, component[0]) != known ||
                    !h || h > 4 || !v || v > 4 || component[2] > 3) return false;
                component_ids[i] = component[0];
                blocks += h * v;
            }
            if (blocks > 10) return false;
        } else if (marker == 0xda) {
            if (!components || length != 6 + components * 2 || payload[0] != components ||
                payload[1 + components * 2] != 0 || payload[2 + components * 2] != 63 ||
                payload[3 + components * 2] != 0) return false;
            unsigned saw = 0;
            for (unsigned i = 0; i < components; ++i) {
                const auto end = component_ids.begin() + components;
                const auto found = std::find(component_ids.begin(), end, payload[1 + i * 2]);
                if (found == end) return false;
                const unsigned bit = 1u << (found - component_ids.begin());
                if (saw & bit) return false;
                saw |= bit;
            }
            const auto entropy_start = at;
            while (at < size) {
                if (bytes[at++] != 0xff) continue;
                const auto scan_marker_at = at - 1;
                while (at < size && bytes[at] == 0xff) ++at;
                if (at == size) return false;
                const unsigned scan_marker = bytes[at++];
                if (scan_marker == 0xd9) return at == size && scan_marker_at > entropy_start;
                if (scan_marker != 0 && (scan_marker < 0xd0 || scan_marker > 0xd7))
                    return false;
            }
            return false;
        } else if (marker != 0xc4 && marker != 0xdb && marker != 0xdd && marker != 0xfe &&
                   (marker < 0xe0 || marker > 0xef)) {
            return false;
        }
    }
    return false;
}
} // namespace video_jpeg_detail

inline bool decode_video_jpeg(const std::uint8_t* bytes, std::size_t count, int expectedWidth,
                              int expectedHeight, std::vector<std::uint8_t>& rgba) noexcept {
    if (!bytes || count > max_video_jpeg_bytes ||
        expectedWidth < 1 || expectedWidth > max_video_jpeg_dimension ||
        expectedHeight < 1 || expectedHeight > max_video_jpeg_dimension ||
        rgba.size() != std::size_t(expectedWidth) * expectedHeight * 4 ||
        !video_jpeg_detail::baseline_frame(bytes, count, expectedWidth, expectedHeight)) return false;
    int width = 0, height = 0;
    auto* image = stbi_load_from_memory(bytes, int(count), &width, &height, nullptr, STBI_rgb_alpha);
    const bool valid = image && width == expectedWidth && height == expectedHeight;
    if (valid) std::memcpy(rgba.data(), image, rgba.size());
    stbi_image_free(image);
    return valid;
}

using BitmapPixels=std::unique_ptr<std::uint8_t,decltype(&stbi_image_free)>;
inline BitmapPixels decode_web_bitmap(const std::uint8_t* data,std::size_t bytes,int& width,int& height) noexcept {
    const auto empty=[]{return BitmapPixels(nullptr,stbi_image_free);};
    if(!data||bytes<8||bytes>(8u<<20))return empty();
    constexpr std::uint8_t png[]{0x89,'P','N','G',13,10,26,10};
    if(std::memcmp(data,png,sizeof(png))!=0&&(data[0]!=0xff||data[1]!=0xd8))return empty();
    int components=0;
    if(!stbi_info_from_memory(data,int(bytes),&width,&height,&components)||
        width<=0||height<=0||width>max_web_bitmap_axis||height>max_web_bitmap_axis||
        std::size_t(width)*height*4>max_web_bitmap_bytes)return empty();
    const int expectedWidth=width,expectedHeight=height;
    BitmapPixels pixels(stbi_load_from_memory(data,int(bytes),&width,&height,nullptr,STBI_rgb_alpha),stbi_image_free);
    if(width!=expectedWidth||height!=expectedHeight)return empty();
    return pixels;
}
} // namespace liveshell_web
