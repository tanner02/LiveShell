// Native decode checks for an authored 64x48 baseline JPEG. GPL-3.0.
#include "../src/liveshell_web_jpeg.hpp"
#include "fixtures/quadrants_jpeg.hpp"

#include <algorithm>
#include <array>
#include <cassert>
#include <cstdlib>
#include <iostream>

namespace {
using Bytes = std::vector<std::uint8_t>;
using namespace test_jpeg;

Bytes pad_jpeg(const Bytes& jpeg, std::size_t length) {
    assert(length >= jpeg.size() + 4);
    Bytes padded(jpeg.begin(), jpeg.begin() + 2);
    padded.reserve(length);
    for (auto remaining = length - jpeg.size(); remaining;) {
        const auto segment = remaining <= 65537 ? remaining : std::min<std::size_t>(65537, remaining - 4);
        padded.insert(padded.end(), {0xff, 0xfe, std::uint8_t((segment - 2) >> 8),
                                      std::uint8_t(segment - 2)});
        padded.resize(padded.size() + segment - 4);
        remaining -= segment;
    }
    padded.insert(padded.end(), jpeg.begin() + 2, jpeg.end());
    assert(padded.size() == length);
    return padded;
}
} // namespace

int main() {
    const Bytes jpeg(quadrants_jpeg, quadrants_jpeg + sizeof(quadrants_jpeg));
    const Bytes filled(width * height * 4, 117);
    Bytes pixels = filled;
    const auto decode = [&](const Bytes& image) {
        return liveshell_web::decode_video_jpeg(image.data(), image.size(), width, height, pixels);
    };
    assert(decode(jpeg));
    const auto check_pixel = [&](unsigned x, unsigned y, std::array<int,3> expected) {
        const auto* pixel = pixels.data() + 4 * (y * width + x);
        for (unsigned i = 0; i < expected.size(); ++i)
            assert(std::abs(int(pixel[i]) - expected[i]) <= 3);
        assert(pixel[3] == 255);
    };
    check_pixel(16, 12, {255,0,0});
    check_pixel(48, 12, {0,255,0});
    check_pixel(16, 36, {0,0,255});
    check_pixel(48, 36, {255,255,255});
    const auto expected = pixels;
    int bitmapWidth=0,bitmapHeight=0;
    const auto bitmap=liveshell_web::decode_web_bitmap(jpeg.data(),jpeg.size(),bitmapWidth,bitmapHeight);
    assert(bitmap&&bitmapWidth==width&&bitmapHeight==height);
    assert(std::equal(expected.begin(),expected.end(),bitmap.get()));
    for (auto at = 3u; at < pixels.size(); at += 4) assert(pixels[at] == 255);
    const auto cap = liveshell_web::max_video_jpeg_bytes;
    assert(decode(pad_jpeg(jpeg, cap)) && pixels == expected);

    pixels = filled;
    assert(!decode(pad_jpeg(jpeg, cap + 1)) && pixels == filled);
    assert(!liveshell_web::decode_video_jpeg(nullptr, jpeg.size(), width, height, pixels));
    assert(!liveshell_web::decode_video_jpeg(jpeg.data(), jpeg.size(), width, height - 1, pixels));
    assert(!liveshell_web::decode_video_jpeg(jpeg.data(), jpeg.size(), 641, height, pixels));
    assert(!liveshell_web::decode_video_jpeg(jpeg.data(), jpeg.size(), 0, height, pixels));
    Bytes wrong_size(width * height * 4 - 1, 117);
    assert(!liveshell_web::decode_video_jpeg(jpeg.data(), jpeg.size(), width, height, wrong_size));
    assert(std::all_of(wrong_size.begin(), wrong_size.end(), [](auto value) { return value == 117; }));

    for (std::size_t cut = 0; cut < jpeg.size(); ++cut)
        assert(!liveshell_web::decode_video_jpeg(jpeg.data(), cut, width, height, pixels) && pixels == filled);
    constexpr std::array<std::uint8_t,2> sof{0xff,0xc0};
    const auto found = std::search(jpeg.begin(), jpeg.end(), sof.begin(), sof.end());
    assert(found != jpeg.end() && jpeg.end() - found >= 10);
    const auto offset = std::size_t(found - jpeg.begin());
    Bytes malformed = jpeg;
    malformed[offset + 1] = 0xc2;
    assert(!decode(malformed) && pixels == filled);
    malformed[offset + 1] = 0xc1;
    assert(!decode(malformed) && pixels == filled);
    malformed = jpeg;
    malformed[offset + 7] = 0x02;
    malformed[offset + 8] = 0x81;
    assert(!decode(malformed) && pixels == filled);
    malformed = jpeg;
    malformed[offset + 2] = malformed[offset + 3] = 0xff;
    assert(!decode(malformed) && pixels == filled);
    malformed = jpeg;
    malformed.push_back(0);
    assert(!decode(malformed) && pixels == filled);
    malformed=jpeg;
    malformed[offset+7]=0x20;
    malformed[offset+8]=0;
    assert(!liveshell_web::decode_web_bitmap(malformed.data(),malformed.size(),bitmapWidth,bitmapHeight));
    constexpr std::array<std::uint8_t,8> invalidPng{0x89,'P','N','G',13,10,26,10};
    assert(!liveshell_web::decode_web_bitmap(invalidPng.data(),invalidPng.size(),bitmapWidth,bitmapHeight));
    std::cout << "Bounded baseline Web JPEG decode and rejection checks passed\n";
}
