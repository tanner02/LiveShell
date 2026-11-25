// Decode scene raster payloads into caller-owned RGBA8 storage. GPL-3.0.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace liveshell_raster_codec {
inline bool decodeQoi(const std::uint8_t* stored, std::size_t storedSize,
                      std::uint8_t* pixels, std::size_t pixelBytes,
                      std::uint32_t width, std::uint32_t height) noexcept {
    constexpr std::size_t headerBytes = 14;
    constexpr std::uint8_t padding[] = {0, 0, 0, 0, 0, 0, 0, 1};
    if (!stored || !pixels || !width || !height || width > 2048 || height > 2048 ||
        pixelBytes != std::size_t(width) * height * 4 || storedSize < headerBytes + sizeof(padding) + 1 ||
        storedSize > headerBytes + sizeof(padding) + pixelBytes / 4 * 5) return false;

    const auto be32 = [](const std::uint8_t* bytes) {
        return (std::uint32_t(bytes[0]) << 24) | (std::uint32_t(bytes[1]) << 16) |
               (std::uint32_t(bytes[2]) << 8) | std::uint32_t(bytes[3]);
    };
    const std::size_t end = storedSize - sizeof(padding);
    if (std::memcmp(stored, "qoif", 4) != 0 || be32(stored + 4) != width || be32(stored + 8) != height ||
        stored[12] != 4 || stored[13] != 0 || std::memcmp(stored + end, padding, sizeof(padding)) != 0) return false;

    using Pixel = std::array<std::uint8_t, 4>;
    std::array<Pixel, 64> index{};
    Pixel pixel{0, 0, 0, 255};
    std::size_t in = headerBytes;
    std::size_t out = 0;
    while (out < pixelBytes) {
        if (in == end) return false;
        const std::uint8_t opcode = stored[in++];
        unsigned run = 1;
        if (opcode == 0xfe || opcode == 0xff) {
            const std::size_t channels = opcode == 0xfe ? 3 : 4;
            if (end - in < channels) return false;
            std::memcpy(pixel.data(), stored + in, channels);
            in += channels;
        } else {
            switch (opcode >> 6) {
            case 0:
                pixel = index[opcode];
                break;
            case 1:
                pixel[0] = std::uint8_t(pixel[0] + ((opcode >> 4) & 3) - 2);
                pixel[1] = std::uint8_t(pixel[1] + ((opcode >> 2) & 3) - 2);
                pixel[2] = std::uint8_t(pixel[2] + (opcode & 3) - 2);
                break;
            case 2: {
                if (in == end) return false;
                const int green = (opcode & 63) - 32;
                const std::uint8_t extra = stored[in++];
                pixel[0] = std::uint8_t(pixel[0] + green + (extra >> 4) - 8);
                pixel[1] = std::uint8_t(pixel[1] + green);
                pixel[2] = std::uint8_t(pixel[2] + green + (extra & 15) - 8);
                break;
            }
            case 3:
                run += opcode & 63;
                break;
            }
        }
        if (run > (pixelBytes - out) / 4) return false;
        index[(pixel[0] * 3 + pixel[1] * 5 + pixel[2] * 7 + pixel[3] * 11) % 64] = pixel;
        while (run--) {
            std::memcpy(pixels + out, pixel.data(), 4);
            out += 4;
        }
    }
    return in == end;
}
} // namespace liveshell_raster_codec
