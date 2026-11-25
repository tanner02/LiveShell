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
    Effect e; e.type = "shine"; e.shine = liveshell_shine::Params{};
    l.effects.push_back(e); f.layers.push_back(l); f.geometry.emplace_back(); return f;
}
static std::vector<std::uint8_t> encode(const PreparedScene& f) {
    std::vector<std::uint8_t> bytes; std::string error;
    need(liveshell_prepared::encode_scene(f, 3, bytes, error), error.c_str());
    need(error.empty(), "encode clears error"); return bytes;
}
static void reject(const std::vector<std::uint8_t>& bytes) {
    auto out = frame(); out.effectTime = 77; const auto before = encode(out); std::string error;
    need(!liveshell_prepared::decode_scene(bytes.data(), bytes.size(), 3, out, error), "reject malformed Shine");
    need(!error.empty() && encode(out) == before, "decode preserves output on failure");
}
static void rejectEncode(const PreparedScene& f) {
    std::vector<std::uint8_t> out{1, 2, 3}; std::string error;
    need(!liveshell_prepared::encode_scene(f, 3, out, error), "reject invalid Shine input");
    need(!error.empty() && out == std::vector<std::uint8_t>({1, 2, 3}), "encode preserves output on failure");
}
static void number(std::vector<std::uint8_t>& b, std::size_t at, double x) {
    std::uint64_t bits; std::memcpy(&bits, &x, 8);
    for (unsigned i = 0; i < 8; ++i) b[at + i] = std::uint8_t(bits >> (8 * i));
}
int main() {
    std::string error;
    for (int edges = 2; edges <= 5; ++edges) for (int samples = 0; samples <= 4; ++samples)
        for (int k0 = 0; k0 <= 2; ++k0) for (int k1 = 0; k1 <= 2; ++k1) {
            auto f = frame(); auto& e = f.layers[0].effects[0]; auto& p = *e.shine;
            p.edges = edges; p.samples = samples; p.kernels = {k0, k1};
            e.shineNoise = 1; e.shineMask = 2; e.shineCopyBackground = true;
            p.threshold = .31; p.noiseAmount = .57; p.noiseScale = 4.125; p.noiseSpeed = -.37;
            p.length = .17; p.intensity = 1.625; p.direction = -2.125; p.speed = .48;
            p.color = {.125, .375, .875}; p.blurScale = {.25, 1.75};
            const auto b = encode(f);
            need(b.size() == 697 && b[184] == 9 && b[4] == 1, "tag9 append-only schema and size");
            need(b[584] == 1 && b[585] == 0 && b[586] == 2 && b[587] == 0, "Shine indexes uint16 LE");
            need(b[588] == edges && b[589] == samples && b[590] == k0 && b[591] == k1 && b[592] == 1, "Shine combo/bool bytes");
            const double values[]{p.threshold,p.noiseAmount,p.noiseScale,p.noiseSpeed,p.length,p.intensity,p.direction,p.speed,
                                  p.color[0],p.color[1],p.color[2],p.blurScale[0],p.blurScale[1]};
            auto expected = b;
            for (std::size_t i = 0; i < 13; ++i) number(expected, 593 + i * 8, values[i]);
            need(expected == b, "normalized binary64 control order");
            PreparedScene decoded;
            need(liveshell_prepared::decode_scene(b.data(), b.size(), 3, decoded, error), "Shine decode");
            need(encode(decoded) == b, "Shine exact byte roundtrip");
        }
    const auto good = encode(frame());
    need(good[584] == 255 && good[585] == 255 && good[586] == 255 && good[587] == 255, "optional -1 sentinel");
    for (std::size_t n = 0; n < good.size(); ++n) { auto b = good; b.resize(n); reject(b); }
    auto b = good; b.push_back(0); reject(b);
    for (const auto at : {584u, 586u}) { b = good; b[at] = 3; b[at + 1] = 0; reject(b); }
    for (const auto at : {588u, 589u, 590u, 591u, 592u}) { b = good; b[at] = 255; reject(b); }
    for (const auto invalid : {0u, 1u, 6u}) { b = good; b[588] = std::uint8_t(invalid); reject(b); }
    b = good; b[589] = 5; reject(b);
    for (const auto at : {590u, 591u}) { b = good; b[at] = 3; reject(b); }
    b = good; b[592] = 2; reject(b);
    for (std::size_t i = 0; i < 13; ++i) {
        b = good; number(b, 593 + 8 * i, std::numeric_limits<double>::quiet_NaN()); reject(b);
        b = good; number(b, 593 + 8 * i, std::numeric_limits<double>::infinity()); reject(b);
    }
    b = good; number(b, 593, 1.01); reject(b);
    const double invalidControls[]{-.01,1.01,10.01,1.01,1.01,2.01,64.01,1.01,-.01,-.01,-.01,.009,.009};
    for (std::size_t i = 0; i < 13; ++i) { b = good; number(b, 593 + 8 * i, invalidControls[i]); reject(b); }
    b = good; b[80 + 2] = 1; reject(b); // A puppet may not carry Shine.
    auto f = frame(); f.layers[0].puppet = 0; rejectEncode(f);
    f = frame(); f.layers[0].effects[0].shineNoise = 3; rejectEncode(f);
    f = frame(); f.layers[0].effects[0].shineMask = -2; rejectEncode(f);
    f = frame(); f.layers[0].effects[0].shine.reset(); rejectEncode(f);
    f = frame(); f.layers[0].effects[0].alpha = .5; rejectEncode(f);
    for (const char* type : {"opacity", "waterwaves", "pulse", "spin", "shake", "blurprecise3", "blurprecise", "localcontrast", "foliagesway"}) {
        f = frame(); f.layers[0].effects[0].type = type; rejectEncode(f);
    }
    for (int stray = 0; stray < 3; ++stray) {
        f = frame(); auto& e = f.layers[0].effects[0]; e = Effect{}; e.type = "opacity";
        if (stray == 0) e.shineNoise = 0;
        if (stray == 1) e.shineMask = 0;
        if (stray == 2) e.shineCopyBackground = true;
        rejectEncode(f);
    }
    // The older codec must reject the appended tag while preserving its output.
    auto old = frame(); old.layers[0].effects.clear(); const auto oldBefore = encode(old);
    need(!liveshell_prepared_baseline::decode_scene(good.data(), good.size(), 3, old, error), "old decoder rejects tag9");
    need(encode(old) == oldBefore, "old decoder preserves output");
    // Legacy tags remain byte-exact to the retained pre-extension baseline.
    for (const char* type : {"opacity", "waterwaves", "pulse", "spin", "shake", "blurprecise3"}) {
        f = frame(); auto& e = f.layers[0].effects[0]; e = Effect{}; e.type = type;
        const auto actual = encode(f); std::vector<std::uint8_t> baseline;
        need(liveshell_prepared_baseline::encode_scene(f, 3, baseline, error), "old baseline encode");
        need(actual == baseline, "legacy tag bytes unchanged");
    }
    std::cout << "PASS Shine codec checks=" << checks << " combo_roundtrips=180\n";
}
