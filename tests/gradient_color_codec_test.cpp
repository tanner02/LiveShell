#include "../src/liveshell_prepared_scene.hpp"
#include "fixtures/prepared_scene_v1_baseline.hpp"
#include <cstdlib>
#include <iostream>
#include <limits>

using namespace liveshell_layers;
static unsigned checks = 0;
static void need(bool value, const char* message) {
    ++checks;
    if (!value) { std::cerr << message << '\n'; std::abort(); }
}
static PreparedScene frame() {
    PreparedScene f; f.outputWidth = 32; f.outputHeight = 16;
    f.authoredWidth = 32; f.authoredHeight = 16;
    Layer l; l.asset = 0; l.width = 32; l.height = 16;
    Effect e; e.type = "gradientcolor"; e.gradientColor.emplace();
    l.effects.push_back(e); f.layers.push_back(l); f.geometry.emplace_back(); return f;
}
static std::vector<std::uint8_t> encode(const PreparedScene& f) {
    std::vector<std::uint8_t> bytes; std::string error;
    need(liveshell_prepared::encode_scene(f, 3, bytes, error), error.c_str());
    need(error.empty(), "encode clears error"); return bytes;
}
static void reject(const std::vector<std::uint8_t>& bytes) {
    auto out = frame(); out.effectTime = 77; const auto before = encode(out); std::string error;
    need(!liveshell_prepared::decode_scene(bytes.data(), bytes.size(), 3, out, error), "reject malformed Gradient Color");
    need(!error.empty() && encode(out) == before, "decode preserves output on failure");
}
static void rejectEncode(const PreparedScene& f) {
    std::vector<std::uint8_t> out{1, 2, 3}; std::string error;
    need(!liveshell_prepared::encode_scene(f, 3, out, error), "reject invalid Gradient Color input");
    need(!error.empty() && out == std::vector<std::uint8_t>({1, 2, 3}), "encode preserves output on failure");
}
static void number(std::vector<std::uint8_t>& b, std::size_t at, double x) {
    std::uint64_t bits; std::memcpy(&bits, &x, 8);
    for (unsigned i = 0; i < 8; ++i) b[at + i] = std::uint8_t(bits >> (8 * i));
}
int main() {
    std::string error;
    const auto legacyGradient = encode(frame());
    need(legacyGradient.size() == 667 && legacyGradient[184] == 10, "default additive retains tag10");
    PreparedScene legacyDecoded;
    need(liveshell_prepared::decode_scene(legacyGradient.data(), legacyGradient.size(), 3, legacyDecoded, error), "legacy gradient decode");
    need(legacyDecoded.layers[0].effects[0].gradientColor->blendMode == 31, "legacy tag10 defaults additive");
    for (int mode : {0, 28}) {
        auto f = frame(); f.layers[0].effects[0].gradientColor->blendMode = mode;
        const auto bytes = encode(f);
        auto expected = legacyGradient; expected[184] = 11; expected.push_back(std::uint8_t(mode));
        need(bytes == expected, "tag11 appends only nondefault blend byte");
        PreparedScene decoded;
        need(liveshell_prepared::decode_scene(bytes.data(), bytes.size(), 3, decoded, error), "new mode decode");
        const auto& effect = decoded.layers[0].effects[0];
        need(effect.type == "gradientcolor" && effect.gradientColor->blendMode == mode, "wire-only tag11 normalizes public type");
        need(encode(decoded) == bytes, "tag11 canonical roundtrip");
        for (std::size_t n = 667; n < bytes.size(); ++n) reject({bytes.begin(), bytes.begin() + n});
        for (int invalid = 0; invalid <= 255; ++invalid) if (invalid != 0 && invalid != 28) {
            auto bad = bytes; bad.back() = std::uint8_t(invalid); reject(bad);
        }
        auto bad = bytes; bad[184] = 10; reject(bad);
        // Suffix size must not consume the next effect's header or values.
        Effect opacity; opacity.type = "opacity"; opacity.alpha = .375;
        f.layers[0].effects.push_back(opacity);
        const auto chain = encode(f);
        need(chain[668] == 0, "effect following tag11 remains aligned");
        need(liveshell_prepared::decode_scene(chain.data(), chain.size(), 3, decoded, error), "mixed chain decode");
        need(decoded.layers[0].effects[1].alpha == .375 && encode(decoded) == chain, "mixed chain roundtrip");
    }
    for (int invalid : {-1, 1, 27, 29, 30, 32, 256}) {
        auto f = frame(); f.layers[0].effects[0].gradientColor->blendMode = invalid; rejectEncode(f);
    }
    for (int axis = 0; axis <= 1; ++axis) for (int mask : {-1, 0, 2}) {
        auto f = frame(); auto& e = f.layers[0].effects[0]; auto& p = *e.gradientColor;
        e.gradientMask = mask; p.axis = axis; p.amount = 1.25; p.hueSpeed = .375;
        p.oscillate = .75; p.opacity = .625;
        p.color1 = {.125, .375, .875}; p.color2 = {.25, .5, 1};
        const auto b = encode(f);
        need(b.size() == 667 && b[184] == 10 && b[4] == 1, "tag10 append-only schema and size");
        need(liveshell_prepared::protocol_detail::read(b.data() + 584, 2) == (mask < 0 ? 65535u : unsigned(mask)), "mask uint16 LE sentinel");
        need(b[586] == axis, "axis byte");
        const double values[]{p.amount,p.hueSpeed,p.oscillate,p.opacity,
            p.color1[0],p.color1[1],p.color1[2],p.color2[0],p.color2[1],p.color2[2]};
        auto expected = b;
        for (std::size_t i = 0; i < 10; ++i) number(expected, 587 + i * 8, values[i]);
        need(expected == b, "normalized binary64 control order");
        PreparedScene decoded;
        need(liveshell_prepared::decode_scene(b.data(), b.size(), 3, decoded, error), "Gradient Color decode");
        need(encode(decoded) == b, "exact byte roundtrip");
        // Composition capture uses the same effect suffix and retains its source sentinel.
        f.layers[0].asset = -1; const auto composition = encode(f);
        need(liveshell_prepared::decode_scene(composition.data(), composition.size(), 3, decoded, error), "composition decode");
        need(decoded.layers[0].asset == -1 && encode(decoded) == composition, "composition roundtrip");
        f.layers[0].frames = {{0, 1}}; rejectEncode(f);
        f.layers[0].frames.clear(); f.layers[0].asset = 0; f.layers[0].puppet = 0;
        f.geometry[0] = {{{0, 0, 0, 0}, {32, 0, 1, 0}, {0, 16, 0, 1}}, {0, 1, 2}};
        const auto puppet = encode(f);
        need(liveshell_prepared::decode_scene(puppet.data(), puppet.size(), 3, decoded, error), "puppet decode");
        need(decoded.layers[0].puppet == 0 && encode(decoded) == puppet, "puppet source-space roundtrip");
    }
    const auto good = encode(frame());
    for (std::size_t n = 0; n < good.size(); ++n) { auto b = good; b.resize(n); reject(b); }
    auto b = good; b.push_back(0); reject(b);
    for (unsigned mask : {3u, 65534u}) {
        b = good; liveshell_prepared::protocol_detail::write(b.data() + 584, mask, 2); reject(b);
    }
    for (unsigned axis : {2u, 255u}) { b = good; b[586] = std::uint8_t(axis); reject(b); }
    for (std::size_t i = 0; i < 10; ++i) {
        for (double invalid : {std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::infinity(), 1e10}) {
            b = good; number(b, 587 + 8 * i, invalid); reject(b);
        }
        b = good; number(b, 587 + 8 * i, -.01); reject(b);
        b = good; number(b, 587 + 8 * i, i == 0 ? 100.01 : 1.01); reject(b);
    }
    b = good; b[184] = 0; reject(b); // A legacy tag cannot consume an extra suffix.
    b = good; b[185] = 1; reject(b); // Unrelated base metadata is rejected.
    b = good; b[186] = 0; b[187] = 0; reject(b);
    auto f = frame(); f.layers[0].effects[0].gradientColor.reset(); rejectEncode(f);
    f = frame(); f.layers[0].effects[0].alpha = .5; rejectEncode(f);
    for (int mask : {-2, 3, 65536}) { f = frame(); f.layers[0].effects[0].gradientMask = mask; rejectEncode(f); }
    for (const char* type : {"opacity", "waterwaves", "pulse", "spin", "shake", "blurprecise3", "blurprecise", "localcontrast", "foliagesway", "shine"}) {
        f = frame(); f.layers[0].effects[0].type = type; rejectEncode(f);
    }
    f = frame(); auto& stray = f.layers[0].effects[0]; stray = Effect{}; stray.type = "opacity";
    stray.gradientMask = 0; rejectEncode(f);
    // Old consumers reject the appended vocabulary without mutating output.
    auto old = frame(); old.layers[0].effects.clear(); const auto oldBefore = encode(old);
    need(!liveshell_prepared_baseline::decode_scene(good.data(), good.size(), 3, old, error), "old decoder rejects tag10");
    need(encode(old) == oldBefore, "old decoder preserves output");
    for (const char* type : {"opacity", "waterwaves", "pulse", "spin", "shake", "blurprecise3"}) {
        f = frame(); auto& e = f.layers[0].effects[0]; e = Effect{}; e.type = type;
        const auto actual = encode(f); std::vector<std::uint8_t> baseline;
        need(liveshell_prepared_baseline::encode_scene(f, 3, baseline, error), "old baseline encode");
        need(actual == baseline, "legacy bytes unchanged");
    }
    std::cout << "PASS Gradient Color codec checks=" << checks << '\n';
}
