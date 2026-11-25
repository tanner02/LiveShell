#include "../tools/gpu/scene_vertex_stream.hpp"
#include "../src/liveshell_prepared_scene.hpp"
#include <cassert>
#include <iostream>
#include <limits>
using liveshell_gpu_scene::VertexStream;
using liveshell_layers::PreparedScene;

static PreparedScene frame(std::size_t layers = 1, bool puppet = false) {
    PreparedScene f;
    f.outputWidth = 200; f.outputHeight = 300;
    f.authoredWidth = 100; f.authoredHeight = 100;
    f.layers.resize(layers); f.geometry.resize(layers);
    for (auto& l : f.layers) {
        l.width = 20; l.height = 10; l.x = 25; l.y = 40;
        l.puppet = puppet ? 0 : -1;
    }
    return f;
}
static void reject(const PreparedScene& f) {
    std::string error;
    VertexStream stream;
    assert(!VertexStream::validate(f, error) && !error.empty());
    assert(!stream.prepare(f, error) && !error.empty());
    assert(stream.float_count() == 0 && stream.storage_capacity_bytes() == 0);
}
static void ordinary() {
    VertexStream stream; std::string error = "stale";
    auto f = frame();
    assert(stream.prepare(f, error) && error.empty());
    // Independently calculated axis-aligned corners: left/right 30/70,
    // top/bottom 165/195 output pixels, canonical two-triangle order.
    const float expected[]{30,165,0,0, 70,165,1,0, 70,195,1,1,
                           30,165,0,0, 70,195,1,1, 30,195,0,1};
    assert(stream.first(0) == 0 && stream.count(0) == 6 && stream.float_count() == 24);
    for (std::size_t i = 0; i < 24; ++i) assert(stream.data()[i] == expected[i]);
    f.layers[0].angle = 90; f.layers[0].scaleX = -2; f.layers[0].scaleY = 3;
    f.layers[0].visible = false; // Packing preserves invisible layers too.
    assert(stream.prepare(f, error));
    const float rotated[]{20,120,0,0, 20,240,1,0, 80,240,1,1,
                          20,120,0,0, 80,240,1,1, 80,120,0,1};
    for (std::size_t i = 0; i < 24; ++i) assert(std::abs(stream.data()[i] - rotated[i]) < 1e-5);
    assert(f.layers[0].angle == 90 && f.layers[0].scaleX == -2 && !f.layers[0].visible);
}
static void indexedAndReuse() {
    VertexStream stream; std::string error;
    auto f = frame(3);
    f.layers[1].puppet = 0; f.layers[1].angle = 200; f.layers[1].scaleX = -5;
    f.geometry[1] = {{{7,11,-3,8},{19,13,2,-4},{23,29,9,12}}, {2,1,0,0,1,2,1,1,1}};
    const auto source = f.geometry[1];
    f.layers[2].puppet = 127; // Empty puppet mesh is valid.
    assert(stream.prepare(f, error));
    assert(stream.first(0) == 0 && stream.count(0) == 6);
    assert(stream.first(1) == 6 && stream.count(1) == 6);
    assert(stream.first(2) == 12 && stream.count(2) == 0);
    for (std::size_t i = 0; i < 6; ++i) {
        const auto& v = source.vertices[source.indices[i]];
        const float expected[]{float(v.x),float(v.y),float(v.u),float(v.v)};
        for (int c = 0; c < 4; ++c) assert(stream.data()[(6+i)*4+c] == expected[c]);
    }
    assert(f.geometry[1].indices == source.indices);
    for (std::size_t i = 0; i < source.vertices.size(); ++i) {
        const auto& a = source.vertices[i]; const auto& b = f.geometry[1].vertices[i];
        assert(a.x == b.x && a.y == b.y && a.u == b.u && a.v == b.v);
    }
    const auto pointer = stream.data(); const auto capacity = stream.storage_capacity_bytes();
    for (int i = 0; i < 100; ++i) {
        assert(stream.prepare(frame(), error));
        assert(stream.data() == pointer && stream.storage_capacity_bytes() == capacity);
    }
    f.geometry[1].indices.push_back(0);
    assert(!stream.prepare(f, error));
    assert(stream.float_count() == 0 && stream.first(1) == 0 && stream.count(1) == 0);
    assert(stream.storage_capacity_bytes() == capacity);
    assert(stream.prepare(frame(0), error) && stream.float_count() == 0);
    stream.reset(); assert(!stream.data() && stream.storage_capacity_bytes() == 0);
}
static void nonuniformTrail() {
    liveshell_layers::Scene scene;
    scene.width = scene.height = 100;
    auto& layer = scene.layers.emplace_back();
    layer.x = layer.y = 40;
    layer.width = layer.height = 1;
    layer.scaleX = 2; layer.scaleY = 3;
    auto& emitter = layer.emitter.emplace();
    emitter.extendedBudget = true;
    emitter.fade_in_us = 0;
    emitter.velocity = {{3, 4}, {3, 4}};
    emitter.size = {{20, 10}, {20, 10}};
    emitter.trail = liveshell_particle2d::Trail{.2, 0, 10};
    liveshell_canvas::Canvas image(1, 1), output(100, 100);
    std::fill(image.pixels.begin(), image.pixels.end(), 255);
    const std::vector<const liveshell_canvas::Canvas*> assets{&image};
    std::string error;
    PreparedScene prepared, decoded;
    assert(liveshell_layers::prepare(prepared, scene, assets, 320, 180, 0, error,
                                    liveshell_layers::PrepareTarget::Gpu));
    assert(prepared.layers.size() == 1 && prepared.layers[0].particleQuadBasis);
    std::vector<std::uint8_t> wire;
    assert(liveshell_prepared::encode_scene(prepared, 1, wire, error));
    assert(liveshell_prepared::decode_scene(wire.data(), wire.size(), 1, decoded, error));
    VertexStream stream;
    assert(stream.prepare(decoded, error));
    // Local right and up scale to (32,-36) and (12,24), respectively.
    const float expected[]{96,54,0,0, 198.4f,118.8f,1,0, 160,162,1,1,
                           96,54,0,0, 160,162,1,1, 57.6f,97.2f,0,1};
    for (std::size_t i = 0; i < 24; ++i) assert(std::abs(stream.data()[i] - expected[i]) < 1e-5);
    assert(liveshell_layers::render(output, scene, assets, 0, error));
    assert(output.pixels[(60*100+40)*4] == 255 && output.pixels[(32*100+30)*4] == 255);
    assert(output.pixels[(31*100+20)*4] == 0);
    auto malformed = wire;
    malformed[83] |= 2; // Reserved layer visibility flag.
    assert(!liveshell_prepared::decode_scene(malformed.data(), malformed.size(), 1, decoded, error));
    assert(!liveshell_prepared::decode_scene(wire.data(), wire.size() - 1, 1, decoded, error));
    decoded.layers[0].particleQuadBasis->up = decoded.layers[0].particleQuadBasis->right;
    assert(!liveshell_prepared::encode_scene(decoded, 1, wire, error));
    reject(decoded);
    auto& mirrored = *prepared.layers[0].particleQuadBasis;
    mirrored.right[1] *= -1;
    mirrored.up[1] *= -1;
    assert(liveshell_prepared::encode_scene(prepared, 1, wire, error));
    assert(liveshell_prepared::decode_scene(wire.data(), wire.size(), 1, decoded, error));
    assert(decoded.layers[0].particleQuadBasis->determinant() < 0 && stream.prepare(decoded, error));
    for (std::size_t i = 0; i < 24; ++i) {
        const float reflected = i % 4 == 1 ? 216.f - expected[i] : expected[i];
        assert(std::abs(stream.data()[i] - reflected) < 1e-5);
    }
    layer.scaleY = 2;
    assert(liveshell_layers::prepare(prepared, scene, assets, 100, 100, 0, error,
                                    liveshell_layers::PrepareTarget::Gpu));
    assert(!prepared.layers[0].particleQuadBasis);
}
static void validation() {
    auto f = frame(); f.layers.resize(257); f.geometry.resize(257); reject(f);
    f = frame(); f.geometry.clear(); reject(f);
    for (int n : {-1,0,2049,std::numeric_limits<int>::max()}) {
        f = frame(); f.outputWidth = n; reject(f);
        f = frame(); f.outputHeight = n; reject(f);
    }
    for (double n : {0., 1e-7, std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::infinity()}) {
        f = frame(); f.authoredWidth = n; reject(f);
        f = frame(); f.authoredHeight = n; reject(f);
    }
    for (int n : {-2,128,std::numeric_limits<int>::max()}) { f = frame(); f.layers[0].puppet = n; reject(f); }
    f = frame(); f.geometry[0].vertices.push_back({}); reject(f);
    f = frame(); f.geometry[0].indices.push_back(0); reject(f);
    f = frame(1,true); f.geometry[0].vertices.resize(16385); reject(f);
    f = frame(1,true); f.geometry[0].vertices.resize(1); f.geometry[0].indices.resize(32769*3,0); reject(f);
    f = frame(1,true); f.geometry[0].indices = {0,0,0}; reject(f);
    f = frame(1,true); f.geometry[0].vertices.resize(1); f.geometry[0].indices = {0}; reject(f);
    for (double value : {std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::infinity(), 1e9+1, -1e9-1}) {
        for (int c = 0; c < 4; ++c) {
            f = frame(1,true); liveshell_mesh2d::Vertex v{};
            if (c == 0) v.x = value;
            if (c == 1) v.y = value;
            if (c == 2) v.u = value;
            if (c == 3) v.v = value;
            f.geometry[0].vertices.push_back(v); reject(f); // Unused vertices are validated.
        }
    }
    f = frame(); f.layers[0].angle = std::numeric_limits<double>::quiet_NaN(); reject(f);
    f = frame(); f.layers[0].width = 0; reject(f);
    f = frame(); f.layers[0].scaleX = 1e9; reject(f);
    // Finite authored sizes can overflow the exact existing double quad math.
    f = frame(); f.authoredHeight = std::numeric_limits<double>::max(); reject(f);
}
static void budgets() {
    auto f = frame(128);
    for (int i = 0; i < 4; ++i) {
        f.layers[i].puppet = i;
        f.geometry[i].vertices.resize(16384);
        f.geometry[i].vertices[0] = {0,0,0,0};
        f.geometry[i].vertices[1] = {10,0,1,0};
        f.geometry[i].vertices[2] = {0,10,0,1};
        f.geometry[i].indices.resize(32768*3);
        for (std::size_t at = 0; at < f.geometry[i].indices.size(); ++at)
            f.geometry[i].indices[at] = std::uint32_t(at%3);
    }
    VertexStream stream; std::string error;
    assert(stream.prepare(f, error));
    assert(stream.float_count() == (131072*3 + 124*6)*4);
    assert(stream.storage_capacity_bytes() == stream.float_count()*sizeof(float));
    assert(stream.storage_capacity_bytes() <= VertexStream::MaxBytes);
    assert(VertexStream::MaxVertices == 420864 && VertexStream::MaxFloats == 1683456);
    assert(VertexStream::MaxBytes == 6733824);
    const auto pointer = stream.data();
    assert(stream.prepare(f, error) && stream.data() == pointer);
    f.layers[4].puppet = 4; f.geometry[4].vertices.resize(1); reject(f);
    f.geometry[0].vertices.resize(1); f.geometry[1].vertices.resize(1);
    f.geometry[2].vertices.resize(1); f.geometry[3].vertices.resize(1);
    for (int i = 0; i < 4; ++i) std::fill(f.geometry[i].indices.begin(),f.geometry[i].indices.end(),0);
    f.geometry[4].indices = {0,0,0}; reject(f); // Global triangle excess independent of vertices.
    f = frame(1,true); f.geometry[0] = {{{1e9,-1e9,-1e9,1e9}}, {0,0,0}};
    assert(stream.prepare(f,error) && stream.count(0) == 0); // Degenerate filtered at inclusive XYUV bounds.
    constexpr auto ordinaryLimit = liveshell_layers::maxOrdinaryLayers;
    constexpr auto preparedLimit = liveshell_layers::maxPreparedLayers;
    static_assert(ordinaryLimit == 512 && preparedLimit == 4608);
    f = frame(preparedLimit,false);
    for (std::size_t i = ordinaryLimit; i < f.layers.size(); ++i) f.layers[i].particleSprite = true;
    const auto last = preparedLimit - 1;
    assert(stream.prepare(f,error) && stream.first(last) == last*6 && stream.count(last) == 6);
    f.layers[ordinaryLimit - 1].particleSprite = true;
    reject(f); // One extra tagged quad exceeds the sprite budget at the same total count.
    f.layers[ordinaryLimit - 1].particleSprite = f.layers[ordinaryLimit].particleSprite = false;
    reject(f); // One extra ordinary layer exceeds its budget at the same total count.
    f.layers[ordinaryLimit].particleSprite = true;
    f.layers.push_back(f.layers.back());
    f.geometry.emplace_back();
    reject(f); // One extra layer exceeds the total budget.
}
static void filteringAndPrecision() {
    auto f = frame(1,true); auto& m = f.geometry[0];
    m = {{{0,0,0,0},{1,0,1,0},{0,1,0,1},{1e-6,0,0,0},{0,1e-6,0,0},
          {0,1.000001e-6,0,0}}, {0,1,2,0,0,0,0,3,4,0,3,5,2,1,0}};
    VertexStream stream; std::string error;
    assert(stream.prepare(f,error));
    assert(VertexStream::drawable_vertex_count(m) == 9 && stream.count(0) == 9);
    assert(stream.storage_capacity_bytes() == 9*4*sizeof(float));
    // Normal, just-above-threshold, reverse normal; repeated/tiny triangles omitted.
    assert(stream.data()[4] == 1 && stream.data()[12+4] == float(1e-6));
    assert(stream.data()[24] == 0 && stream.data()[25] == 1);
    m.indices = {0,0,0,0,3,4};
    assert(stream.prepare(f,error) && stream.count(0) == 0);
    f = frame(1,true);
    f.geometry[0] = {{{1e8,1e8,0,0},{1e8+1,1e8,0,0},{1e8,1e8+1,0,0}}, {0,1,2}};
    reject(f);
    assert(!VertexStream::validate(f,error) && error == "Scene mesh triangle collapses at float precision");
    f.geometry[0].indices = {0,0,0}; // Original CPU-noop is accepted even at large coordinates.
    assert(stream.prepare(f,error) && stream.count(0) == 0);
}
int main() {
    ordinary(); indexedAndReuse(); nonuniformTrail(); validation(); budgets(); filteringAndPrecision();
    std::cout << "scene vertex stream tests passed\n";
}

