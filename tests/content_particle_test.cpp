#include "../src/liveshell_content.hpp"
#include "../src/liveshell_prepared_scene.hpp"
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <utility>
#include <unistd.h>

namespace {
using liveshell_content::Engine;
using liveshell_layers::PreparedScene;
using Frame = std::array<std::uint8_t, 320 * 180 * 4>;
constexpr std::array<std::uint8_t, 8> pixels{179, 42, 55, 222, 31, 218, 125, 255};

void check(bool okay, const std::string& message) {
    if (okay) return;
    std::fprintf(stderr, "particle Engine FAIL: %s\n", message.c_str());
    std::exit(1);
}

struct Bundle {
    std::string path;
    explicit Bundle(const std::string& manifest, const std::uint8_t* raster=pixels.data(), std::size_t length=pixels.size()) {
        char name[] = "/tmp/liveshell-particle-content-XXXXXXXX";
        const int fd = mkstemp(name);
        check(fd >= 0, "mkstemp");
        path = name;
        FILE* file = fdopen(fd, "wb");
        check(file != nullptr, "fdopen");
        check(std::fwrite("LSWALL01", 1, 8, file) == 8, "write magic");
        for (unsigned shift = 0; shift < 32; shift += 8)
            check(std::fputc((manifest.size() >> shift) & 255, file) != EOF, "write length");
        check(std::fwrite(manifest.data(), 1, manifest.size(), file) == manifest.size(), "write manifest");
        check(std::fwrite(raster, 1, length, file) == length, "write raster");
        check(std::fclose(file) == 0, "close test bundle");
    }
    ~Bundle() { std::remove(path.c_str()); }
    Bundle(const Bundle&) = delete;
    Bundle& operator=(const Bundle&) = delete;
};

std::string replace(std::string text, const std::string& from, const std::string& to) {
    const auto index = text.find(from);
    check(index != std::string::npos, "test replacement anchor " + from);
    text.replace(index, from.size(), to);
    return text;
}

const std::string emitter = R"({"type":"sprite2d","seed":4294967295,"startUs":125000,"periodUs":250000,"lifetimeUs":[1000000,1000000],"fadeInUs":125000,"fadeOutUs":250000,"box":[[0,0],[0,0]],"velocity":[[32,0],[32,0]],"size":[[4,4],[4,4]],"color":[[1,0.5,1],[1,0.5,1]],"alpha":[0.8,0.8]})";
const std::string sprite = R"({"asset":0,"node":0,"width":1,"height":1,"blend":"source-over","emitter":)" + emitter + "}";
const std::string sibling = R"({"asset":1,"node":1,"width":6,"height":6,"blend":"source-over"})";

std::string manifest(const std::string& layers, const std::string& source,
                     const std::string& version = "15") {
    const auto scripting = source.empty() ? "" : std::string(R"(,"scripting":{"objects":[{"node":0,"id":40,"name":"Emitter","parent":-1,"origin":[80,90,0],"scale":[1,1,1],"angles":[0,0,0],"visible":true,"alpha":1,"color":[1,1,1],"size":[1,1],"nativeLayer":0},{"node":1,"id":41,"name":"Sibling","parent":-1,"origin":[240,90,0],"scale":[1,1,1],"angles":[0,0,0],"visible":true,"alpha":1,"color":[1,1,1],"size":[6,6],"nativeLayer":1}],"modules":[{"name":"move.js","source":")") + source + R"("}],"bindings":[{"owner":"layer","node":1,"property":"origin","module":"move.js","overrides":{}}],"users":[],"animations":[],"userProperties":{}})";
    return "{\"version\":" + version + R"(,"type":"scene","title":"Sprite particles","width":320,"height":180,"warnings":[],"assets":[{"name":"particle","width":1,"height":1,"length":4,"offset":0},{"name":"sibling","width":1,"height":1,"length":4,"offset":4}],"scene":{"width":320,"height":180,"clearcolor":[0,0,0,1],"nodes":[{"parent":-1,"x":80,"y":90},{"parent":-1,"x":240,"y":90}],"layers":[)" + layers + "]" + scripting + "}}";
}

const std::string canary = "throw Error('PARTICLE_SCRIPT_RAN');export function update(v){return v;}";

std::vector<std::uint8_t> prepared(Engine& engine, double seconds, PreparedScene& scene) {
    std::string error;
    check(engine.prepareCurrentScene(scene, 1920, 1080, seconds, error), error);
    std::vector<std::uint8_t> wire;
    check(liveshell_prepared::encode_scene(scene, engine.sceneAssetCount(), wire, error), error);
    return wire;
}

void checkLiveParticleAppearance() {
    const auto burst = replace(sprite, R"("periodUs":250000)", R"("periodUs":0,"burst":1)");
    const auto controlled = replace(burst, R"("emitter":)",
        R"("particleControls":{"size":1.5,"colorn":[0.5,1,0.25]},"emitter":)");
    auto source = manifest(controlled + "," + sibling,
        "export function update(size){"
        "if(thisObject.size!==size || thisLayer.size.x!==1)throw Error('particle size target');"
        "return engine.runtime<0.5?2:0;}", "150");
    source = replace(source, R"("owner":"layer","node":1,"property":"origin")",
        R"("owner":"particle","node":0,"property":"size")");
    source = replace(source, R"("}],"bindings":[)",
        R"("},{"name":"color.js","source":"export function update(color){if(thisObject.colorn.x!==color.x)throw Error('particle color target');return new Vec3(0.25,0.5,1);}"}],"bindings":[)");
    source = replace(source, R"("overrides":{}}],"users":[])",
        R"("overrides":{}},{"owner":"particle","node":0,"property":"colorn","module":"color.js","overrides":{}}],"users":[])");
    const Bundle bundle(source);
    const Bundle previous(replace(source, R"("version":150)", R"("version":149)"));
    const Bundle undeclared(replace(source, R"("particleControls":{"size":1.5,"colorn":[0.5,1,0.25]})",
        R"("particleControls":{"size":1.5})"));
    Engine engine, data;
    std::string error;
    check(!engine.load(previous.path, error) && error.find("Invalid particle appearance controls") != std::string::npos,
          "schema 149 rejects particle appearance controls");
    check(!engine.load(undeclared.path, error) && error.find("Particle appearance target is undeclared") != std::string::npos,
          "script descriptors require a declared particle appearance property");
    check(engine.load(bundle.path, error), error);
    check(data.loadSceneData(bundle.path, error), error);
    PreparedScene frame, decoded;
    prepared(engine, .25, frame);
    check(frame.layers.size() == 2 && frame.layers[0].width == 6 && frame.layers[0].height == 6 &&
          frame.layers[0].color == std::array<double, 3>{.5, .5, .25},
          "initial particle appearance composes with sampled sprite dimensions and color");

    check(engine.evaluateScene(.25, error), error);
    check(data.evaluateScene(.25, error), error);
    const auto wire = prepared(engine, .25, frame);
    check(wire == prepared(data, .25, decoded), "SceneData applies live particle appearance");
    check(liveshell_prepared::decode_scene(wire.data(), wire.size(), engine.sceneAssetCount(), decoded, error), error);
    check(decoded.layers.size() == 2 && decoded.layers[0].width == 8 && decoded.layers[0].height == 8 &&
          decoded.layers[0].color == std::array<double, 3>{.25, .25, 1},
          "SceneScript particle size and colorn reach prepared sprite quads");

    check(engine.evaluateScene(.5, error), error);
    prepared(engine, .5, frame);
    check(frame.layers.size() == 1 && frame.layers[0].asset == 1,
          "zero particle size hides the live root sprite and keeps its sibling drawable");
}

void checkLiveParticleTiming() {
    auto controlled = replace(sprite, R"("emitter":)",
        R"("particleControls":{"rate":1,"lifetime":1},"emitter":)");
    controlled = replace(controlled, R"("fadeInUs":125000,"fadeOutUs":250000)",
        R"("fadeInUs":0,"fadeOutUs":0)");
    auto source = manifest(controlled + "," + sibling, "export function update(origin){return origin;}", "151");
    source = replace(source, R"("users":[])",
        R"("users":[{"owner":"particle","node":0,"property":"rate","setting":{"value":1,"user":"rate"}},{"owner":"particle","node":0,"property":"lifetime","setting":{"value":1,"user":"life"}}])");
    source = replace(source, R"("userProperties":{})",
        R"("userProperties":{"rate":{"type":"slider","value":1},"life":{"type":"slider","value":1}})");

    const Bundle bundle(source);
    const Bundle previous(replace(source, R"("version":151)", R"("version":150)"));
    Engine authority;
    std::string error;
    check(!authority.loadSceneData(previous.path, error) && !error.empty(),
          "schema 150 rejects particle timing controls");
    check(authority.loadSceneData(bundle.path, error), error);
    check(authority.evaluateScene(.125, error), error);
    check(authority.setSceneUserProperties({{"rate", 0.}, {"life", .125}}, error), error);
    check(authority.evaluateScene(.25, error), error);
    check(authority.setSceneUserProperties({{"rate", .5}}, error), error);
    check(authority.evaluateScene(.5, error), error);
    check(authority.evaluateScene(.8125, error), error);

    PreparedScene frame;
    const auto first = prepared(authority, .8125, frame);
    check(frame.layers.size() == 3 && frame.layers[0].asset == 0 && frame.layers[1].asset == 0 &&
          frame.layers[2].asset == 1, "unrendered evaluations preserve the original and resumed births");
    const auto oldestX = frame.layers[0].x;
    check(std::abs(oldestX - frame.layers[1].x - 20.) < 1e-9,
          "the resumed particle moves from the birth scheduled with carried progress");
    check(prepared(authority, .8125, frame) == first,
          "preparing the same timestamp preserves both timing-controlled sprites");
    check(authority.evaluateScene(.875, error), error);
    prepared(authority, .875, frame);
    check(frame.layers.size() == 2 && frame.layers[0].asset == 0 && frame.layers[1].asset == 1 &&
          std::abs(frame.layers[0].x - oldestX - 2.) < 1e-9,
          "the short-lived birth expires while the original particle keeps moving");
}

void checkLiveParticleAudio() {
    const auto continuous = replace(
        replace(sprite, R"("periodUs":250000)", R"("periodUs":91125)"),
        R"("fadeInUs":125000,"fadeOutUs":250000)", R"("fadeInUs":0,"fadeOutUs":0)");
    const std::string audio = R"({"mode":3,"frequencyMin":14,"frequencyMax":15,"bounds":[0.1875,0.4375],"exponent":2})";
    const auto audioLayer = [&](const std::string& response) {
        return replace(continuous, R"("emitter":)", R"("particleAudio":)" + response + R"(,"emitter":)");
    };
    const auto center = audioLayer(audio);
    const auto reduced = replace(center, R"("emitter":)", R"("particleControls":{"rate":0.5},"emitter":)");
    const Bundle stereo(manifest(center + "," + sibling, "", "173"));
    const Bundle halfRate(manifest(reduced + "," + sibling, "", "173"));
    const Bundle left(manifest(audioLayer(replace(audio, R"("mode":3)", R"("mode":1)")) + "," + sibling, "", "173"));
    const Bundle right(manifest(audioLayer(replace(audio, R"("mode":3)", R"("mode":2)")) + "," + sibling, "", "173"));
    liveshell_web_audio::Spectrum spectrum{};
    for (int bin = 0; bin < 56; ++bin) spectrum[64 + bin] = 1.f;
    for (int bin = 56; bin < 60; ++bin) spectrum[bin] = .5f;
    for (int bin = 60; bin < 64; ++bin) spectrum[bin] = 1.f;
    liveshell_web_audio::Spectrum swapped{};
    for (int bin = 0; bin < 64; ++bin) {
        swapped[bin] = spectrum[64 + bin];
        swapped[64 + bin] = spectrum[bin];
    }
    Engine engine;
    std::string error;
    PreparedScene frame;

    // The left mean is 0.75, the right mean is zero, and their average is 0.375.
    // Center maps 0.375 to 27/32 with smoothstep and then squares it.
    // A 91,125 us period therefore takes 128 ms at that rate and 256 ms at half rate.
    for (const auto& [bundle, firstBirth] : std::array<std::pair<const Bundle*, double>, 4>{
             {{&left, .341125}, {&right, .341125}, {&stereo, .378}, {&halfRate, .506}}}) {
        check(engine.loadSceneData(bundle->path, error), error);
        check(engine.evaluateScene(0, error) && engine.evaluateScene(.25, error), error);
        prepared(engine, .25, frame);
        check(frame.layers.size() == 1 && frame.layers[0].asset == 1,
              "a missing audio spectrum leaves the emitter silent");
        check(engine.setSceneAudioSpectrum(bundle == &right ? swapped : spectrum),
              "a particle-only scene accepts a stereo spectrum");
        check(engine.evaluateScene(.25, error), error);
        check(engine.evaluateScene(firstBirth - .000002, error), error);
        prepared(engine, firstBirth - .000002, frame);
        check(frame.layers.size() == 1, "the audio band and channel set the time of the next birth");
        check(engine.setSceneAudioSpectrum({}), "accept a silent spectrum");
        check(engine.evaluateScene(firstBirth + .000002, error), error);
        prepared(engine, firstBirth + .000002, frame);
        check(frame.layers.size() == 2 && frame.layers[0].asset == 0 && frame.layers[1].asset == 1,
              "the preceding sample governs the elapsed interval");
        const auto birthX = frame.layers[0].x;
        check(engine.evaluateScene(firstBirth + .375, error), error);
        prepared(engine, firstBirth + .375, frame);
        check(frame.layers.size() == 2 && frame.layers[0].asset == 0 && frame.layers[0].x > birthX + 11,
              "silence stops new births while the existing particle continues moving");
    }

    check(engine.loadSceneData(right.path, error), error);
    check(engine.setSceneAudioSpectrum(spectrum), "a right-channel emitter accepts a stereo spectrum");
    check(engine.evaluateScene(0, error) && engine.evaluateScene(.75, error), error);
    prepared(engine, .75, frame);
    check(frame.layers.size() == 1 && frame.layers[0].asset == 1,
          "right-channel emission ignores both the left channel and bins outside the selected bands");

    for (const auto& malformed : {std::string("null"), std::string("[]"),
             replace(audio, R"("mode":3)", R"("mode":"3")"),
             replace(audio, R"("mode":3)", R"("mode":4)"),
             replace(audio, R"("frequencyMax":15)", R"("frequencyMax":16)"),
             replace(audio, R"("frequencyMax":15)", R"("frequencyMax":13)"),
             replace(audio, R"("frequencyMin":14)", R"("frequencyMin":14.5)"),
             replace(audio, "[0.1875,0.4375]", "[0.5,0]"),
             replace(audio, "[0.1875,0.4375]", "[0.5,0.5]"),
             replace(audio, R"(,"exponent":2)", ""),
             replace(audio, R"("exponent":2)", R"("exponent":0)")}) {
        const Bundle invalid(manifest(audioLayer(malformed), "", "173"));
        check(!engine.loadSceneData(invalid.path, error) && !error.empty(),
              "reject malformed particleAudio " + malformed);
    }
    const Bundle older(manifest(center, "", "172"));
    check(!engine.loadSceneData(older.path, error) && !error.empty(), "schema 172 rejects particle audio");
}

void checkLiveParticleRateCeiling() {
    auto baseline = replace(sprite, R"("emitter":)", R"("particleControls":{"rate":1},"emitter":)");
    baseline = replace(baseline, R"("fadeInUs":125000,"fadeOutUs":250000)", R"("fadeInUs":0,"fadeOutUs":0)");
    const auto controlled = replace(baseline, R"("emitter":)", R"("particleRateCeiling":2,"emitter":)");
    const auto peak = replace(controlled, R"("periodUs":250000)", R"("periodUs":125000)");
    auto slider = manifest(peak + "," + sibling, "export function update(origin){return origin;}", "152");
    slider = replace(slider, R"("users":[])",
        R"("users":[{"owner":"particle","node":0,"property":"rate","setting":{"value":1,"user":"rate"}}])");
    slider = replace(slider, R"("userProperties":{})",
        R"("userProperties":{"rate":{"type":"slider","value":1}})");
    auto script = manifest(peak + "," + sibling,
        "export function update(rate){return engine.runtime<0.25?1:2;}", "152");
    script = replace(script, R"("owner":"layer","node":1,"property":"origin")",
        R"("owner":"particle","node":0,"property":"rate")");

    const Bundle original(manifest(baseline + "," + sibling, "", "151"));
    const Bundle direct(slider);
    const Bundle scripted(script);
    Engine legacy, sliderEngine, scriptEngine;
    std::string error;
    check(legacy.loadSceneData(original.path, error), error);
    check(sliderEngine.loadSceneData(direct.path, error), error);
    check(scriptEngine.loadSceneData(scripted.path, error), error);
    PreparedScene frame;
    const auto expected = prepared(legacy, .25, frame);
    for (Engine* engine : {&sliderEngine, &scriptEngine}) {
        check(engine->evaluateScene(.125, error), error);
        check(prepared(*engine, .25, frame) == expected,
              "schema 152 authored rate 1 preserves the original birth cadence");
    }
    check(sliderEngine.setSceneUserProperties({{"rate", 2.}}, error), error);
    for (Engine* engine : {&sliderEngine, &scriptEngine}) {
        check(engine->evaluateScene(.25, error), error);
        check(engine->evaluateScene(.312499, error), error);
        prepared(*engine, .312499, frame);
        check(frame.layers.size() == 2, "rate change preserves the accumulated half-period");
        check(engine->evaluateScene(.3125, error), error);
        prepared(*engine, .3125, frame);
        check(frame.layers.size() == 3 && frame.layers[0].x == 86 && frame.layers[1].x == 80,
              "rate 2 creates a new birth while the original particle keeps moving");
        check(engine->evaluateScene(.4375, error), error);
        prepared(*engine, .4375, frame);
        check(frame.layers.size() == 4 && frame.layers[2].asset == 0 && frame.layers[2].x == 80,
              "future births use the normalized peak period");
    }
    check(sliderEngine.setSceneUserProperties({{"rate", 2.01}}, error), error);
    check(sliderEngine.evaluateScene(.5625, error), error);
    check(scriptEngine.evaluateScene(.5625, error), error);
    const auto peakWire = prepared(scriptEngine, .5625, frame);
    check(prepared(sliderEngine, .5625, frame) == peakWire,
          "an out-of-range direct rate retains the validated peak cadence");

    auto dense = replace(controlled, R"("periodUs":250000)", R"("periodUs":4000)");
    dense = replace(dense, R"([1000000,1000000])", R"([5119999,5120000])");
    dense = replace(dense, R"("particleControls":{"rate":1})", R"("particleControls":{"rate":2})");
    const Bundle denseBundle(manifest(dense, "", "152"));
    check(legacy.loadSceneData(denseBundle.path, error), error);
    check(legacy.evaluateScene(5.242, error), error);
    prepared(legacy, 5.242, frame);
    check(frame.layers.size() == 1280, "schema 152 supports 1280 independent variable-lifetime sprites at peak rate");

    for (const auto& invalid : {manifest(peak, "", "151"),
             manifest(replace(peak, R"("particleRateCeiling":2)", R"("particleRateCeiling":"2")"), "", "152"),
             manifest(replace(peak, R"("particleRateCeiling":2)", R"("particleRateCeiling":3)"), "", "152"),
             manifest(replace(peak, R"("particleControls":{"rate":1},)", ""), "", "152"),
             manifest(replace(peak, R"("particleControls":{"rate":1})", R"("particleControls":{"rate":2.01})"), "", "152"),
             manifest(replace(dense, R"([5119999,5120000])", R"([5120000,5120001])"), "", "152")}) {
        const Bundle rejected(invalid);
        check(!legacy.loadSceneData(rejected.path, error) && !error.empty(),
              "wide live particle rates require valid schema, controls, and peak candidate bounds");
    }
}

void checkLegacyParticleMaterial() {
    auto burst = replace(sprite, R"("periodUs":250000)", R"("periodUs":0,"burst":1)");
    burst = replace(burst, R"("color":[[1,0.5,1],[1,0.5,1]])", R"("color":[[0.25,0.5,1],[0.25,0.5,1]])");
    burst = replace(burst, R"("velocity":[[32,0],[32,0]])", R"("velocity":[[0,0],[0,0]])");
    burst = replace(burst, R"("blend":"source-over")", R"("blend":"lighter")");
    const auto material = replace(burst, R"("seed":)",
        R"("legacyAppearance":{"palette":[[1,0,0],[0,0,1]],"radialAxis":0},"seed":)");
    constexpr std::array<std::uint8_t,8> texels{115, 250, 31, 10, 31, 218, 125, 255};
    const Bundle bundle(manifest(material, "", "145"), texels.data(), texels.size());
    const Bundle old(manifest(material, "", "144"), texels.data(), texels.size());
    const Bundle unsupported(manifest(replace(material, R"("blend":"lighter")", R"("blend":"source-over")"), "", "145"));
    Engine engine;
    std::string error;
    check(engine.load(bundle.path, error), error);
    PreparedScene scene, decoded;
    const auto wire = prepared(engine, .25, scene);
    check(liveshell_prepared::decode_scene(wire.data(), wire.size(), engine.sceneAssetCount(), decoded, error), error);
    check(decoded.layers.size() == 1 && decoded.layers[0].particleSoftness == .5 &&
          decoded.layers[0].color == std::array<double,3>{.75,0,.25} && decoded.layers[0].alpha == .4,
          "legacy sprite transports local-depth softness, shared red palette factor and half alpha");
    Frame image{};
    check(engine.render(image.data(), .25, error), error);
    const double t=(115./255-.2)/.5;
    const double mask=t*t*(3-2*t);
    const auto* pixel=image.data()+4*(90*320+80);
    check(pixel[0]==liveshell_canvas::byte(255*.75*.4*mask*mask)&&pixel[1]==0&&
          pixel[2]==liveshell_canvas::byte(255*.25*.4*mask*mask)&&pixel[3]==255,
          "legacy sprite masks both additive color and alpha using sampled red");
    for(const Bundle* invalid:{&old,&unsupported}){
        check(!engine.load(invalid->path,error),"legacy particle material rejects invalid schema or blend");
        check(prepared(engine,.25,scene)==wire,"rejected legacy particle material preserves active scene");
    }
}

void checkStockParticleRasterControls() {
    const auto stock = replace(sprite, R"("seed":)", R"("frontFaceOnly":true,"alphaGain":3,"seed":)");
    constexpr std::array<std::uint8_t,8> texels{255,0,0,64,31,218,125,255};
    const auto source=manifest(stock,"","149");
    Engine engine;
    std::string error;
    const Bundle supported(source,texels.data(),texels.size());
    check(engine.load(supported.path,error),error);
    PreparedScene frame,decoded;
    const auto wire=prepared(engine,.25,frame);
    check(liveshell_prepared::decode_scene(wire.data(),wire.size(),engine.sceneAssetCount(),decoded,error)&&
          decoded.layers.size()==1&&std::abs(decoded.layers[0].alpha-2.4)<1e-6,
          "particle alpha gain reaches the renderer before the texture alpha sample");
    Frame output{};
    check(engine.render(output.data(),.25,error),error);
    const auto* pixel=output.data()+4*(90*320+84);
    check(pixel[0]==154&&pixel[1]==0&&pixel[2]==0&&pixel[3]==255,
          "sprite alpha gain multiplies texture alpha before final compositing");
    const auto mirror=replace(source,R"("x":80,"y":90)",R"("x":80,"y":90,"scaleX":-1)");
    const Bundle backFace(mirror);
    check(engine.load(backFace.path,error),error);
    prepared(engine,.25,frame);
    check(frame.layers.empty(),"single mirror culls the back-facing sprite");
    const Bundle frontFace(replace(mirror,R"("scaleX":-1)",R"("scaleX":-1,"scaleY":-1)"));
    check(engine.load(frontFace.path,error),error);
    check(prepared(engine,.25,frame).size()>0&&frame.layers.size()==1,"double mirror retains the front-facing sprite");
    for(const auto& invalid:{manifest(stock,"","148"),manifest(replace(stock,"true","false"),"","149"),
            manifest(replace(stock,R"("alphaGain":3)",R"("alphaGain":16.1)"),"","149")}){
        const Bundle rejected(invalid);
        check(!engine.load(rejected.path,error),"stock sprite raster controls enforce their schema and bounds");
    }
}

void checkExpandedPlanarSpriteLimits() {
    auto burst = replace(sprite, R"("periodUs":250000)", R"("periodUs":0,"burst":1)");
    burst = replace(burst, R"("fadeInUs":125000)", R"("fadeInUs":0)");
    burst = replace(burst, R"("velocity":[[32,0],[32,0]])", R"("velocity":[[1,0],[1,0]])");
    const auto longLived = replace(burst, "[1000000,1000000]", "[70000000,70000000]");
    const auto styled = replace(burst, R"("seed":)",
        R"("style":{"radius":[5,5],"radialAxes":[1,0],"rotationDegrees":[0,0],"warmupUs":0,"lifetimeFade":[0,0],"linkedSize":false},"seed":)");
    const auto wide = replace(styled, R"("radialAxes":[1,0])", R"("radialAxes":[4,0])");
    const Bundle baseline(manifest(styled, "", "143"));
    const Bundle longCurrent(manifest(longLived, "", "144"));
    const Bundle wideCurrent(manifest(wide, "", "144"));
    const Bundle longLegacy(manifest(longLived, "", "143"));
    const Bundle wideLegacy(manifest(wide, "", "143"));
    const Bundle longest(manifest(replace(longLived, "[70000000,70000000]", "[120000000,120000000]"), "", "144"));
    const Bundle tooLong(manifest(replace(longLived, "[70000000,70000000]", "[120000001,120000001]"), "", "144"));
    const Bundle tooWide(manifest(replace(wide, R"("radialAxes":[4,0])", R"("radialAxes":[4.01,0])"), "", "144"));
    const Bundle negativeAxis(manifest(replace(wide, R"("radialAxes":[4,0])", R"("radialAxes":[4,-0.01])"), "", "144"));

    Engine engine;
    PreparedScene scene;
    std::string error;
    check(engine.load(baseline.path, error), error);
    prepared(engine, .125, scene);
    check(scene.layers.size() == 1, "schema 143 prepares the planar radius baseline");
    const double offset = scene.layers[0].x - 80;
    check(std::abs(offset) > 1e-6, "fixed seed produces a nonzero radial offset");
    check(engine.load(wideCurrent.path, error), error);
    const auto wideWire = prepared(engine, .125, scene);
    check(scene.layers.size() == 1 && std::abs(scene.layers[0].x - 80 - 4 * offset) < 1e-10 &&
          std::abs(scene.layers[0].y - 90) < 1e-10,
          "schema 144 scales the planar radial offset up to four times its base value");
    for (const Bundle* invalid : {&wideLegacy, &tooWide, &negativeAxis}) {
        check(!engine.load(invalid->path, error) && !error.empty(), "reject out-of-range planar axes");
        check(prepared(engine, .125, scene) == wideWire, "rejected planar axes preserve the active scene");
    }

    check(engine.load(longest.path, error), error);
    check(engine.load(longCurrent.path, error), error);
    const auto longWire = prepared(engine, 65.125, scene);
    check(scene.layers.size() == 1 && std::abs(scene.layers[0].x - 145) < 1e-10 &&
          std::abs(scene.layers[0].y - 90) < 1e-10,
          "schema 144 prepares a moving seventy-second particle after sixty seconds");
    for (const Bundle* invalid : {&longLegacy, &tooLong}) {
        check(!engine.load(invalid->path, error) && !error.empty(), "reject out-of-range sprite lifetimes");
        check(prepared(engine, 65.125, scene) == longWire, "rejected lifetimes preserve the active scene");
    }
    prepared(engine, 70.125, scene);
    check(scene.layers.empty(), "the long-lived particle expires at its authored lifetime");
    check(prepared(engine, 65.125, scene) == longWire, "the long-lived particle rewinds deterministically");
}

void checkFullParticleSheet() {
    const std::string json = R"({"version":140,"type":"scene","width":320,"height":180,
      "assets":[{"name":"sheet","role":"particle-atlas","offset":0,"length":48,"width":4,"height":3}],
      "scene":{"width":320,"height":180,"clearcolor":[0,0,0,1],"nodes":[],"layers":[{
        "asset":0,"x":80.5,"y":90.5,"width":1,"height":1,"blend":"source-over",
        "emitter":{"type":"sprite2d","seed":1,"startUs":0,"periodUs":1000000,
          "lifetimeUs":[1000000,1000000],"fadeInUs":0,"fadeOutUs":0,"box":[[0,0],[0,0]],
          "velocity":[[0,0],[0,0]],"size":[[8,8],[8,8]],"color":[[1,1,1],[1,1,1]],"alpha":[1,1],
          "spriteFrames":{"mode":"sequence","assets":[0,0],
            "sheet":{"origins":[[1,0],[0.5,0]],"extent":[0.5,1],"repeat":true}}}}]}})";
    std::array<std::uint8_t, 48> texels{};
    for (std::size_t pixel = 0; pixel < texels.size() / 4; ++pixel) {
        texels[pixel * 4] = pixel % 4 < 2 ? 200 : 0;
        texels[pixel * 4 + 1] = pixel % 4 < 2 ? 0 : 100;
        texels[pixel * 4 + 3] = 255;
    }
    const Bundle bundle(json, texels.data(), texels.size());
    Engine engine;
    std::string error;
    check(engine.load(bundle.path, error), error);

    PreparedScene scene, decoded;
    const auto wire = prepared(engine, .25, scene);
    check(liveshell_prepared::decode_scene(wire.data(), wire.size(), 1, decoded, error), error);
    for (const auto* frame : {&scene, &decoded}) {
        check(frame->layers.size() == 1, "full particle sheet has one prepared sprite");
        const auto& layer = frame->layers.front();
        check(layer.asset == 0 && layer.nextFrameAsset == 0 && layer.nextFrameWeight == .5 &&
              layer.particleSheet && layer.particleSheet->first == std::array<double, 2>{1, 0} &&
              layer.particleSheet->next == std::array<double, 2>{.5, 0} &&
              layer.particleSheet->extent == std::array<double, 2>{.5, 1} && layer.particleSheet->repeat,
              "full particle sheet preserves distinct UV windows on the same asset through transport");
    }
    auto invalidWire = wire;
    invalidWire.at(invalidWire.size() - 1) = 2;
    check(!liveshell_prepared::decode_scene(invalidWire.data(), invalidWire.size(), 1, decoded, error),
          "prepared particle sheet rejects a non-boolean repeat byte");

    Frame pixels{};
    const auto center = (89 * 320 + 80) * 4;
    const auto expect = [&](double time, int red, int green) {
        check(engine.render(pixels.data(), time, error), error);
        check(pixels[center] == red && pixels[center + 1] == green &&
              pixels[center + 2] == 0 && pixels[center + 3] == 255,
              "software samples and blends the repeated full particle sheet");
    };
    expect(0, 200, 0);
    expect(.25, 100, 50);
    expect(.75, 0, 100);
    for (const auto& malformed : {replace(json, R"("version":140)", R"("version":139)"),
                                replace(json, R"("role":"particle-atlas")", R"("role":"color")"),
                                replace(json, R"("extent":[0.5,1])", R"("extent":[0,1])"),
                                replace(json, R"("origins":[[1,0],[0.5,0]])", R"("origins":[[1,0]])"),
                                replace(json, R"("repeat":true)", R"("repeat":1)")}) {
        const Bundle invalid(malformed, texels.data(), texels.size());
        check(!engine.load(invalid.path, error) && !error.empty(),
              "full particle sheet rejects old schema and malformed metadata");
    }
}

void checkEmitterVisibility() {
    auto json = manifest(sprite + "," + sibling,
        "export function update(visible){return visible && engine.runtime < 1;}", "79");
    json = replace(json, R"("node":1,"property":"origin")", R"("node":0,"property":"visible")");
    json = replace(json, R"("users":[])",
        R"JSON("users":[{"owner":"layer","node":0,"property":"visible","setting":{"value":true,"user":{"name":"mode","condition":"3"}}}])JSON");
    json = replace(json, R"("userProperties":{})",
        R"("userProperties":{"mode":{"type":"combo","options":[{"value":"0"},{"value":"3"}],"value":"0"}})");
    const Bundle bundle(json);
    Engine authority;
    std::string error;
    check(authority.loadSceneData(bundle.path, error), error);

    const auto checkFrame = [&](double seconds, std::size_t spriteCount) {
        check(authority.evaluateScene(seconds, error), error);
        PreparedScene frame, decoded;
        const auto wire = prepared(authority, seconds, frame);
        check(liveshell_prepared::decode_scene(wire.data(), wire.size(), authority.sceneAssetCount(), decoded, error), error);
        check(!decoded.layers.empty() && decoded.layers.back().asset == 1 &&
              !decoded.layers.back().particleSprite && decoded.layers.back().visible,
              "the sibling remains visible after the emitter in prepared draw order");
        std::size_t visibleSprites = 0;
        for (std::size_t i = 0; i + 1 < decoded.layers.size(); ++i) {
            const auto& layer = decoded.layers[i];
            check(layer.asset == 0 && layer.particleSprite, "the emitter uses its retained raster");
            if (layer.visible) ++visibleSprites;
        }
        check(visibleSprites == spriteCount,
              "visibility at " + std::to_string(seconds) + "s should prepare " +
              std::to_string(spriteCount) + " visible sprites, got " + std::to_string(visibleSprites));
    };
    checkFrame(.5, 0);
    check(authority.setSceneUserProperties({{"mode", std::string("3")}}, error), error);
    checkFrame(.625, 3);
    check(authority.setSceneUserProperties({{"mode", std::string("0")}}, error), error);
    checkFrame(.75, 0);
    check(authority.setSceneUserProperties({{"mode", std::string("3")}}, error), error);
    checkFrame(.875, 4);
    checkFrame(1., 0);
}

void checkCircleSequence() {
    const std::string sequence = R"({"count":3,"bounds":[0.125,0.875],"speedMin":[24,12],"speedMax":[24,12]})";
    auto layer = replace(sprite, R"("velocity":[[32,0],[32,0]])", R"("velocity":[[0,0],[0,0]])");
    layer = replace(layer, R"("lifetimeUs":[1000000,1000000],"fadeInUs":125000,"fadeOutUs":250000)",
                    R"("lifetimeUs":[200000,200000],"fadeInUs":0,"fadeOutUs":0)");
    layer = replace(layer, R"("seed":)",
                    R"("style":{"radius":[8,8],"radialAxes":[1,1],"rotationDegrees":[0,0],"warmupUs":0,"lifetimeFade":[0,0],"linkedSize":false},"controlOrigin":{"space":"local","offset":[4,2]},"circleSequence":)" +
                    sequence + R"(,"seed":)");
    const Bundle bundle(manifest(layer, "", "88"));
    Engine engine;
    PreparedScene scene, decoded;
    std::string error;
    check(engine.load(bundle.path, error), error);
    const auto checkCenter = [](const PreparedScene& frame, unsigned index, double age,
                                double centerX = 84, double centerY = 92) {
        check(frame.layers.size() == 1 && frame.layers[0].particleSprite,
              "the circle sequence prepares one active sprite");
        const double angle = 2 * std::acos(-1.) * (.125 + .75 * (index % 3) / 3.);
        const double radial = 8 + 24 * age;
        const double tangent = 12 * age;
        const auto& particle = frame.layers[0];
        check(std::abs(particle.x - (centerX + radial * std::cos(angle) - tangent * std::sin(angle))) < 1e-9 &&
              std::abs(particle.y - (centerY + radial * std::sin(angle) + tangent * std::cos(angle))) < 1e-9,
              "the circle sequence advances and wraps with rotated launch in authored Y-up order");
    };
    constexpr double age = .0625;
    std::vector<std::uint8_t> firstWire;
    for (unsigned index = 0; index <= 3; ++index) {
        const double birth = .125 + .25 * index;
        prepared(engine, birth, scene);
        checkCenter(scene, index, 0);
        auto wire = prepared(engine, birth + age, scene);
        checkCenter(scene, index, age);
        if (index == 0) firstWire = std::move(wire);
    }
    check(prepared(engine, .125 + age, scene) == firstWire,
          "seeking backward reproduces the circle sequence position and launch");
    check(liveshell_prepared::decode_scene(firstWire.data(), firstWire.size(), engine.sceneAssetCount(), decoded, error), error);
    checkCenter(decoded, 0, age);

    const Bundle legacy(manifest(layer, "", "87"));
    check(!engine.load(legacy.path, error) && !error.empty(), "schema 87 rejects circle sequence metadata");
    for (const auto& malformed : {std::string("null"), replace(sequence, R"("count":3)", R"("count":0)"),
                                  replace(sequence, R"("count":3)", R"("count":1.5)"),
                                  replace(sequence, "[0.125,0.875]", "[0.875,0.125]"),
                                  replace(sequence, R"("speedMin":[24,12])", R"("speedMin":[24])"),
                                  replace(sequence, R"("speedMax":[24,12])", R"("speedMax":[0,0])"),
                                  replace(sequence, R"("count":3)", R"("count":3,"extra":0)")}) {
        const Bundle invalid(manifest(replace(layer, sequence, malformed), "", "88"));
        check(!engine.load(invalid.path, error) && !error.empty(),
              "reject malformed circle sequence " + malformed);
    }
    check(prepared(engine, .125 + age, scene) == firstWire,
          "rejected circle sequences preserve the prepared scene");

    const auto pointerLayer = replace(layer, R"("space":"local")", R"("space":"pointer")");
    const Bundle pointerLegacy(manifest(pointerLayer, "", "112"));
    check(!engine.load(pointerLegacy.path, error) && !error.empty() &&
          prepared(engine, .125 + age, scene) == firstWire,
          "schema 112 rejects external circle centers and keeps the active scene");
    const Bundle pointer(manifest(pointerLayer, "", "113"));
    check(engine.load(pointer.path, error), error);
    check(engine.setScenePointer(.25, .25) && engine.evaluateScene(.125, error), error);
    prepared(engine, .125, scene);
    checkCenter(scene, 0, 0, 84, 137);
    check(engine.setScenePointer(.75, .75) && engine.evaluateScene(.125 + age, error), error);
    const auto pointerFirst = prepared(engine, .125 + age, scene);
    checkCenter(scene, 0, age, 84, 137);
    const auto pointerSecond = prepared(engine, .375, scene);
    checkCenter(scene, 1, 0, 244, 47);
    check(engine.evaluateScene(.125, error) && prepared(engine, .125 + age, scene) == pointerFirst &&
          prepared(engine, .375, scene) == pointerSecond, "external circle births replay after rewind");

    const Bundle world(manifest(replace(layer, R"("space":"local")", R"("space":"world")"), "", "113"));
    check(engine.load(world.path, error), error);
    prepared(engine, .125, scene);
    checkCenter(scene, 0, 0, 164, 92);
}

void checkRootEmitterBudget() {
    const auto repeatedLayers = [](const std::string& layer, int count) {
        std::string layers = layer;
        for (int index = 1; index < count; ++index) layers += "," + layer;
        return layers;
    };
    std::string error;
    const Bundle legacy(manifest(repeatedLayers(sprite, 9), "", "113"));
    const Bundle expanded(manifest(repeatedLayers(sprite, 16), "", "114"));
    const Bundle tooMany(manifest(repeatedLayers(sprite, 17), "", "114"));
    Engine engine;
    check(!engine.load(legacy.path, error) && error.find("emitter limit") != std::string::npos,
          "schema 113 keeps the eight-root particle limit");
    check(engine.loadSceneData(expanded.path, error), error);
    PreparedScene frame, decoded;
    const auto wire = prepared(engine, .125, frame);
    check(frame.layers.size() == 16, "schema 114 prepares all sixteen roots");
    check(liveshell_prepared::decode_scene(wire.data(), wire.size(), engine.sceneAssetCount(), decoded, error) &&
          decoded.layers.size() == 16, "sixteen active roots survive prepared transport");
    check(!engine.loadSceneData(tooMany.path, error) && error.find("emitter limit") != std::string::npos &&
          prepared(engine, .125, frame) == wire, "a seventeenth root leaves the active scene intact");

    const auto pooledEmitter = replace(replace(emitter, R"("lifetimeUs":[1000000,1000000])",
        R"("lifetimeUs":[1000000,1500000])"), R"("seed":)", R"("poolLimit":1,"seed":)");
    const std::string child = R"({"asset":0,"blend":"source-over","scale":[1,1],"mode":"static","emitter":)" +
        replace(pooledEmitter, R"("startUs":125000)", R"("startUs":0)") + "}";
    auto children = replace(child, "4294967295", "1");
    for (int seed = 2; seed <= 4; ++seed) children += "," + replace(child, "4294967295", std::to_string(seed));
    const auto pooledGroup = replace(replace(sprite, emitter, pooledEmitter), R"("emitter":)",
        R"("particleChildren":[)" + children + R"(],"emitter":)");
    const auto fortyPools = repeatedLayers(pooledGroup, 8);
    const Bundle atPoolLimit(manifest(fortyPools + "," + sprite, "", "114"));
    const Bundle beyondPoolLimit(manifest(fortyPools + "," + replace(sprite, emitter, pooledEmitter), "", "114"));
    check(engine.load(atPoolLimit.path, error), error);
    const auto poolWire = prepared(engine, .375, frame);
    check(frame.layers.size() == 42, "forty saturated variable-lifetime pools and an ordinary root play together");
    check(!engine.load(beyondPoolLimit.path, error) && error.find("independent replay pool budget") != std::string::npos &&
          prepared(engine, .375, frame) == poolWire, "the forty-first pool leaves active playback intact");
}

void checkPlanarVortex() {
    const std::string vortex = R"({"target":{"space":"local","offset":[-10,-3]},"offset":[2,3],"distance":[4,12],"speed":[120,0],"centerForce":60})";
    auto layer = replace(sprite, R"("velocity":[[32,0],[32,0]])", R"("velocity":[[0,0],[0,0]])");
    layer = replace(layer, R"("fadeInUs":125000)", R"("fadeInUs":0)");
    layer = replace(layer, R"("seed":)", R"("vortex":)" + vortex + R"(,"seed":)");
    const Bundle bundle(manifest(layer, "", "89"));
    Engine engine;
    PreparedScene scene;
    std::string error;
    check(engine.load(bundle.path, error), error);

    const auto checkPosition = [](const PreparedScene& frame, double x, double y) {
        check(frame.layers.size() == 1 && frame.layers[0].particleSprite &&
              std::abs(frame.layers[0].x - x) < 1e-9 &&
              std::abs(frame.layers[0].y - y) < 1e-9, "planar vortex prepares the expected sprite position");
    };
    prepared(engine, .140, scene);
    checkPosition(scene, 80, 90);
    const auto firstWire = prepared(engine, .150, scene);
    // The first full tick advances the old (zero) velocity, then applies (-1, +1).
    // Only the 1/120 second tail displaces the sprite at this sample.
    constexpr double tail = 1. / 120.;
    checkPosition(scene, 80 - tail, 90 + tail);
    prepared(engine, .200, scene);
    check(prepared(engine, .150, scene) == firstWire, "planar vortex rewinds deterministically");
    PreparedScene decoded;
    check(liveshell_prepared::decode_scene(firstWire.data(), firstWire.size(), engine.sceneAssetCount(), decoded, error), error);
    checkPosition(decoded, 80 - tail, 90 + tail);

    const Bundle legacy(manifest(layer, "", "88"));
    check(!engine.load(legacy.path, error) && !error.empty(), "schema 88 rejects planar vortex metadata");
    for (const auto& malformed : {std::string("null"),
                                  replace(vortex, R"("space":"local")", R"("space":"screen")"),
                                  replace(vortex, R"("offset":[2,3])", R"("offset":[2])"),
                                  replace(vortex, R"("distance":[4,12])", R"("distance":[12,4])"),
                                  replace(vortex, R"("speed":[120,0])", R"("speed":[120])"),
                                  replace(vortex, R"("centerForce":60)", R"("centerForce":60,"extra":0)")}) {
        const Bundle invalid(manifest(replace(layer, vortex, malformed), "", "89"));
        check(!engine.load(invalid.path, error) && !error.empty(), "reject malformed planar vortex " + malformed);
    }
    check(prepared(engine, .150, scene) == firstWire, "rejected planar vortices preserve the prepared scene");
}

void checkControlPoints() {
    auto stationary = replace(sprite, "[[32,0],[32,0]]", "[[0,0],[0,0]]");
    stationary = replace(stationary, "\"fadeInUs\":125000", "\"fadeInUs\":0");
    stationary = replace(stationary, "\"periodUs\":250000", "\"periodUs\":500000");
    const auto withControls = [&](const std::string& controls) {
        return replace(stationary, "\"seed\":", controls + ",\"seed\":");
    };
    const std::string point = R"({"space":"local","offset":[4,2]})";
    const std::string force = R"({"target":{"space":"local","offset":[20,2]},"origin":[2,0],"strength":80,"distance":64})";
    const auto atOrigin = withControls("\"controlOrigin\":" + point);
    const auto withForce = withControls("\"controlOrigin\":" + point + ",\"controlForces\":[" + force + "]");
    const Bundle attract(manifest(withForce, "", "74"));
    Engine engine;
    PreparedScene scene;
    std::string error;
    check(engine.load(attract.path, error), error);
    prepared(engine, .125, scene);
    check(scene.layers.size() == 1 && scene.layers[0].x == 84 && scene.layers[0].y == 92,
          "local control point offsets the particle birth");
    const auto attracted = prepared(engine, .375, scene);
    constexpr double fixedStep = 1. / 60.;
    constexpr double displacement = 80 * fixedStep * fixedStep * (14 * 15 / 2);
    check(scene.layers.size() == 1 && std::abs(scene.layers[0].x - (84 + displacement)) < 1e-10 &&
          scene.layers[0].y == 92, "positive force applies a fixed-step impulse toward the target");
    prepared(engine, 1.375, scene);
    check(prepared(engine, .375, scene) == attracted, "fixed attraction rewinds deterministically");

    for (const auto& variant : {std::string(R"("strength":-80,"distance":64)"),
                                std::string(R"("strength":80,"distance":1)")}) {
        const auto layer = replace(withForce, R"("strength":80,"distance":64)", variant);
        const Bundle bundle(manifest(layer, "", "74"));
        check(engine.load(bundle.path, error), error);
        prepared(engine, .375, scene);
        const double expected = variant.find("-80") != std::string::npos ? 84 - displacement : 84;
        check(scene.layers.size() == 1 && scene.layers[0].y == 92 &&
              std::abs(scene.layers[0].x - expected) < 1e-10,
              "negative force repels and a target outside the force distance leaves the particle stationary");
    }

    for (const auto& layer : {atOrigin, withControls("\"controlForces\":[" + force + "]")}) {
        const Bundle legacy(manifest(layer, "", "73"));
        check(!engine.load(legacy.path, error) && !error.empty(),
              "schema 73 rejects each control-point field");
    }
    for (const auto* malformed : {"null", "[]", R"({"space":"screen","offset":[0,0]})",
                                  R"({"space":"pointer\u0000","offset":[0,0]})",
                                  R"({"space":"local","offset":[0,0,0]})",
                                  R"({"space":"world","offset":[0,0],"id":0})"}) {
        const Bundle invalid(manifest(replace(atOrigin, point, malformed), "", "74"));
        check(!engine.load(invalid.path, error) && !error.empty(),
              std::string("reject malformed control origin ") + malformed);
    }
    for (const auto& malformed : {std::string("null"), std::string("[]"), std::string("[null]"),
                                  "[" + force + "," + force + "," + force + "," + force + "," + force + "]",
                                  "[" + replace(force, "\"strength\":80", "\"strength\":1e999") + "]",
                                  "[" + replace(force, "\"distance\":64", "\"distance\":-1") + "]",
                                  "[" + replace(force, "\"origin\":[2,0]", "\"unused\":[2,0]") + "]"}) {
        const Bundle invalid(manifest(replace(withForce, "[" + force + "]", malformed), "", "74"));
        check(!engine.load(invalid.path, error) && !error.empty(),
              "reject malformed control forces " + malformed);
    }

    const Bundle world(manifest(
        withControls(R"("controlOrigin":{"space":"world","offset":[5,-7]})"), "", "74"));
    check(engine.load(world.path, error), error);
    prepared(engine, .125, scene);
    check(scene.layers.size() == 1 && scene.layers[0].x == 165 && scene.layers[0].y == 83,
          "world control origin is centered on the scene instead of the emitter");

    const Bundle pointer(manifest(
        withControls(R"("controlOrigin":{"space":"pointer","offset":[0,0]})"), "", "74"));
    check(engine.load(pointer.path, error), error);
    check(engine.setScenePointer(.25, .5) && engine.evaluateScene(.125, error), error);
    const auto firstBirth = prepared(engine, .125, scene);
    check(scene.layers.size() == 1 && scene.layers[0].x == 80,
          "first birth uses the pointer recorded at its timestamp");
    check(engine.setScenePointer(.75, .5) && engine.evaluateScene(.625, error), error);
    const auto secondBirth = prepared(engine, .625, scene);
    check(scene.layers.size() == 2 && std::min(scene.layers[0].x, scene.layers[1].x) == 80 &&
          std::max(scene.layers[0].x, scene.layers[1].x) == 240,
          "pointer motion affects new births without moving existing particles");
    check(engine.evaluateScene(.125, error) && prepared(engine, .125, scene) == firstBirth &&
          prepared(engine, .625, scene) == secondBirth, "pointer-controlled births replay after rewind");
}

void checkRopes() {
    const std::string chain = R"({"trailSeconds":0,"uvScale":2,"segments":4,"subdivision":2,"scroll":false,"smooth":true,"fadeAlpha":false,"fadeSize":false,"repeat":false})";
    const std::string trail = R"({"trailSeconds":0.5,"uvScale":2,"segments":4,"subdivision":2,"scroll":true,"smooth":false,"fadeAlpha":true,"fadeSize":true,"repeat":true})";
    const auto withRope = [](const std::string& options) {
        return replace(sprite, "\"seed\":", "\"rope\":" + options + ",\"seed\":");
    };
    const Bundle chainBundle(manifest(withRope(chain) + "," + sibling, "", "73"));
    const Bundle trailBundle(manifest(withRope(trail), "", "73"));
    Engine engine;
    PreparedScene scene, decoded;
    std::string error;
    constexpr int preparedScale = 1920 / 320;
    check(engine.load(chainBundle.path, error), error);
    prepared(engine, .375, scene);
    check(scene.layers.size() == 2 && scene.layers[0].particleRibbon,
          "chain produces geometry with two live centers");
    prepared(engine, .125, scene);
    check(scene.layers.size() == 1 && scene.layers[0].asset == 1,
          "chain with one live center leaves the sibling alone");
    const auto chainWire = prepared(engine, .625, scene);
    check(scene.layers.size() == 2 && scene.layers[0].particleRibbon && !scene.layers[0].particleRibbonRepeat &&
          !scene.layers[0].particleSprite && scene.layers[1].asset == 1,
          "chain prepares one ribbon before the ordinary sibling");
    const auto& chainMesh = scene.geometry[0];
    check(chainMesh.vertices.size() == 10 && chainMesh.indices.size() == 24 && chainMesh.colors.size() == 10,
          "chain prepares its subdivided strip with parallel color data");
    check(chainMesh.vertices.front().x == 96 * preparedScale && chainMesh.vertices.back().x == 80 * preparedScale &&
          chainMesh.vertices.front().v == 2 && chainMesh.vertices.back().v == 0 &&
          std::abs(chainMesh.vertices.front().y - chainMesh.vertices[1].y) == 8 * preparedScale &&
          chainMesh.colors.front() == std::array<double, 4>{1, .5, 1, .8} && chainMesh.colors.back()[3] == 0,
          "chain geometry retains oldest-first centers, width, UV and lifetime tint");
    Frame actual{};
    check(engine.render(actual.data(), .625, error), error);
    const auto pixel = [&](unsigned x, unsigned y) { return actual[4 * (y * 320 + x)]; };
    check(pixel(92, 90) > 0 && pixel(92, 84) == 0 && pixel(240, 90) > 0,
          "CPU renders inside the chain width and preserves the sibling");
    prepared(engine, 3.625, scene);
    check(prepared(engine, .625, scene) == chainWire, "chain rewind reproduces prepared bytes");

    check(engine.load(trailBundle.path, error), error);
    const auto trailWire = prepared(engine, .625, scene);
    check(scene.layers.size() == 1 && scene.layers[0].particleRibbon && scene.layers[0].particleRibbonRepeat,
          "history trails batch into a single repeating ribbon layer");
    const auto& trailMesh = scene.geometry[0];
    check(trailMesh.vertices.size() == 36 && trailMesh.indices.size() == 96 && trailMesh.colors.size() == 36,
          "trail batches two separate history strips and skips the zero-age birth");
    check(trailMesh.indices[48] == 18 && trailMesh.vertices[0].x == 80 * preparedScale &&
          trailMesh.vertices[16].x == 96 * preparedScale &&
          trailMesh.vertices[0].v == 2.5 && trailMesh.vertices[16].v == .5 &&
          trailMesh.vertices[18].v == 1.5 && trailMesh.vertices[34].v == .5,
          "trail separates paths and scrolls both full-length and growing history UVs");
    check(trailMesh.colors[0][3] == 0 && trailMesh.colors[8][3] == .8 && trailMesh.colors[16][3] == 0 &&
          trailMesh.vertices[16].y == trailMesh.vertices[17].y &&
          std::abs(trailMesh.vertices[8].y - trailMesh.vertices[9].y) == 8 * preparedScale,
          "trail history preserves alpha and size falloff independently of particle lifetime fade");
    check(liveshell_prepared::decode_scene(trailWire.data(), trailWire.size(), 2, decoded, error), error);
    check(decoded.layers[0].particleRibbon && decoded.layers[0].particleRibbonRepeat &&
          decoded.geometry[0].indices == trailMesh.indices && decoded.geometry[0].colors == trailMesh.colors,
          "prepared round trip preserves ribbon flags, triangle indices and vertex colors");
    prepared(engine, 2.625, scene);
    check(prepared(engine, .625, scene) == trailWire, "trail rewind reproduces prepared bytes");

    const Bundle legacy(manifest(withRope(chain), "", "72"));
    check(!engine.load(legacy.path, error) && !error.empty(), "schema 72 rejects rope metadata");
    for (const auto& malformed : {std::string("null"), replace(chain, "\"subdivision\":2", "\"subdivision\":9"),
                                  replace(chain, "\"fadeSize\":false", "\"fadeSize\":true"),
                                  replace(trail, "\"segments\":4", "\"segments\":0"),
                                  replace(trail, "\"uvScale\":2", "\"uvScale\":65")}) {
        const Bundle invalid(manifest(withRope(malformed), "", "73"));
        check(!engine.load(invalid.path, error) && !error.empty(), "schema 73 rejects malformed rope controls");
    }
    auto heavy = replace(withRope(trail), "\"segments\":4,\"subdivision\":2", "\"segments\":32,\"subdivision\":8");
    heavy = replace(heavy, "\"periodUs\":250000", "\"periodUs\":100000");
    const Bundle heavyBundle(manifest(heavy, "", "73"));
    const Bundle overBudget(manifest(heavy + "," + replace(heavy, "\"node\":0", "\"node\":1"), "", "73"));
    check(!engine.load(overBudget.path, error) && error.find("Particle rope point budget exceeded") != std::string::npos,
          "the rope point budget applies across emitters");
    check(prepared(engine, .625, scene) == trailWire, "rejected loads preserve prepared rope geometry");
    check(engine.load(heavyBundle.path, error), error);

    const auto diagonal = replace(withRope(trail), "[[32,0],[32,0]]", "[[32,12],[32,12]]");
    const auto withScale = [&](const std::string& version, int x, int y, int parent = -1) {
        const auto node = std::string(R"({"parent":)") + std::to_string(parent) +
            R"(,"x":80,"y":90,"scaleX":)" + std::to_string(x) +
            R"(,"scaleY":)" + std::to_string(y) + "}";
        return replace(manifest(diagonal, "", version), R"({"parent":-1,"x":80,"y":90})", node);
    };
    const Bundle positive(withScale("82", 2, 3));
    check(engine.load(positive.path, error), error);
    prepared(engine, .625, scene);
    check(scene.geometry.size() == 1 && scene.geometry[0].vertices.size() == 36,
          "positive nonuniform scale prepares the diagonal history strips");
    const auto positiveMesh = scene.geometry[0];
    constexpr double originX = 80 * preparedScale;
    constexpr double originY = 90 * preparedScale;
    for (const auto& signs : {std::array<int, 2>{-1, 1}, {1, -1}, {-1, -1}}) {
        const Bundle signedScale(withScale("83", 2 * signs[0], 3 * signs[1]));
        check(engine.load(signedScale.path, error), error);
        const auto signedWire = prepared(engine, .625, scene);
        check(liveshell_prepared::decode_scene(signedWire.data(), signedWire.size(), 2, decoded, error), error);
        check(decoded.layers.size() == 1 && decoded.layers[0].particleRibbon &&
              decoded.layers[0].particleRibbonRepeat && decoded.geometry.size() == 1,
              "schema 83 carries a signed repeat ribbon through prepared scene decoding");
        const auto& signedMesh = decoded.geometry[0];
        check(signedMesh.vertices.size() == positiveMesh.vertices.size() &&
              signedMesh.indices == positiveMesh.indices && signedMesh.colors == positiveMesh.colors,
              "signed scale preserves triangle order and per-vertex lifetime tint");
        for (std::size_t i = 0; i < positiveMesh.vertices.size(); ++i) {
            const auto& before = positiveMesh.vertices[i];
            const auto& after = signedMesh.vertices[i];
            check(std::abs(after.x - (originX + signs[0] * (before.x - originX))) < 1e-9 &&
                  std::abs(after.y - (originY + signs[1] * (before.y - originY))) < 1e-9 &&
                  after.u == before.u && after.v == before.v,
                  "signed scale reflects the full diagonal strip about its root and follows each vertex UV");
        }
    }
    const Bundle unsignedSchema(withScale("82", -2, 3));
    check(!engine.load(unsignedSchema.path, error) && error.find("schema 83") != std::string::npos,
          "schema 82 rejects a negative rope scale");
    for (const auto& invalid : {withScale("83", 0, 3), withScale("83", -2, 0), withScale("83", -2, 3, 1)}) {
        const Bundle invalidScale(invalid);
        check(!engine.load(invalidScale.path, error) && error.find("root with nonzero planar scale") != std::string::npos,
              "schema 83 rejects zero scale on either axis and parented rope nodes");
    }
}

void checkTimingPlayback() {
    using namespace liveshell_particle2d;
    Emitter emitter;
    emitter.period_us = 250000;
    emitter.lifetime_min_us = emitter.lifetime_max_us = 2000000;
    TimingPlayback timing;
    const char* error = nullptr;
    const auto advance = [&](std::uint64_t time, double rate, double lifetime) {
        const bool advanced = timing.advance(emitter, time, rate, lifetime, error);
        check(advanced, error ? error : "advance particle timing");
    };
    const auto birth = [&](std::size_t position, std::uint64_t index, std::uint64_t time, std::uint32_t lifetime) {
        check(timing.births().size() > position, "scheduled particle exists");
        const auto& sample = timing.births()[position];
        check(sample.index == index && sample.time == time && sample.lifetime == lifetime,
              "scheduled particle has the expected index, birth timestamp and lifetime");
    };
    advance(0, 1, 1);
    birth(0, 0, 0, 2000000);
    advance(125000, .5, .5);
    advance(250000, 0, .5);
    advance(1000000, .5, .5);
    advance(1124999, .5, .5);
    check(timing.births().size() == 1, "a rate pause preserves fractional progress without emitting");
    advance(1125000, .5, 0);
    check(timing.births().size() == 2, "resuming consumes the remaining fractional interval");
    birth(0, 0, 0, 2000000);
    birth(1, 1, 1125000, 1000000);
    advance(1125000, .5, .25);
    check(timing.births().size() == 2, "sampling the same timestamp preserves existing births");
    birth(1, 1, 1125000, 1000000);
    check(!timing.advance(emitter, 1200000, 2.5, 1, error) && error,
          "timed playback rejects an out-of-range control");
    check(!timing.advance(emitter, max_emitter_time_us + UINT32_MAX + 1, 0, 0, error) && error,
          "timed playback rejects a timestamp outside the supported range");
    check(timing.births().size() == 2, "rejected samples preserve the active birth list");
    birth(0, 0, 0, 2000000);
    birth(1, 1, 1125000, 1000000);
    advance(1625000, .5, .25);
    birth(2, 2, 1625000, 500000);
    advance(625000, .5, .25);
    check(timing.births().size() == 1, "rewind rebuilds playback from the current controls");
    birth(0, 1, 500000, 500000);
    advance(625000, .5, .25);
    check(timing.births().size() == 1, "a repeated timestamp adds no births or elapsed time");
    birth(0, 1, 500000, 500000);

    timing = TimingPlayback{};
    emitter.poolLimit = 1;
    emitter.lifetime_min_us = emitter.lifetime_max_us = 750000;
    advance(0, 1, 1);
    advance(250000, 1, .5);
    check(timing.births().size() == 1, "a full pool keeps its existing particle");
    birth(0, 0, 0, 750000);
    advance(749999, 1, .5);
    birth(0, 0, 0, 750000);
    advance(750000, 1, 0);
    check(timing.births().size() == 1, "expiry frees a pool slot at the next birth boundary");
    birth(0, 3, 750000, 375000);
    advance(1250000, 1, 1);
    check(timing.births().empty(), "dropped births and zero-lifetime births leave no pending particles");
    advance(1500000, 1, 1);
    birth(0, 6, 1500000, 750000);

    timing = TimingPlayback{};
    emitter.poolLimit.reset();
    emitter.start_us = 125000;
    emitter.delay_us = 250000;
    emitter.duration_us = 550000;
    emitter.burst = 2;
    advance(374999, 0, 1);
    check(timing.births().empty(), "the configured burst waits until the emitter delay ends");
    advance(375000, 0, 1);
    check(timing.births().size() == 2, "zero rate preserves the configured burst");
    birth(0, 0, 375000, 750000);
    birth(1, 1, 375000, 750000);
    advance(425000, .5, 1);
    advance(925000, .5, 1);
    check(timing.births().size() == 2, "the emission cutoff excludes a recurring birth on its boundary");
    advance(1125000, .5, 1);
    check(timing.births().empty(), "the configured burst expires at its stored lifetime");

    timing = TimingPlayback{};
    emitter = Emitter{};
    emitter.period_us = 100;
    emitter.lifetime_min_us = emitter.lifetime_max_us = 1000;
    emitter.burst = max_analytical_particles - 1;
    advance(0, 1, 1);
    advance(50, 1, .25);
    check(!timing.advance(emitter, 250, 0, 0, error) && error &&
          std::string(error) == "Timed particle capacity exceeded",
          "timing rolls back an overflow after appending a birth");
    check(timing.births().size() == emitter.burst, "capacity overflow preserves the existing burst");
    for (std::size_t i = 0; i < emitter.burst; ++i) birth(i, i, 0, 1000);
    advance(100, 0, 1);
    birth(emitter.burst, emitter.burst, 100, 250);
    advance(250, .5, 1);
    advance(449, .5, 1);
    check(timing.births().size() == emitter.burst, "shorter lifetime frees the newest slot first");
    advance(450, 0, 1);
    birth(emitter.burst, emitter.burst + 1, 450, 1000);
    advance(1000, 0, 1);
    check(timing.births().size() == 1, "older burst expires together after the freed slot was reused");
    birth(0, emitter.burst + 1, 450, 1000);
}

void checkLongTimingSeeks() {
    using namespace liveshell_particle2d;
    Emitter emitter;
    emitter.seed = 83;
    emitter.period_us = 1000;
    emitter.start_us = 101;
    emitter.delay_us = 250002;
    emitter.duration_us = 45500000;
    emitter.lifetime_min_us = 7000;
    emitter.lifetime_max_us = 27000;
    emitter.lifetimeExponent = 1.75;
    emitter.burst = 5;
    const auto begin = emitter.start_us + emitter.delay_us;
    const auto seek = begin + 45000249;
    const auto cutoff = begin + emitter.duration_us;
    const char* error = nullptr;
    const auto advance = [&](TimingPlayback& timing, std::uint64_t at, double rate, double life) {
        const bool advanced = timing.advance(emitter, at, rate, life, error);
        check(advanced, error ? error : "advance long timed playback");
    };
    const auto compare = [](const TimingPlayback& actual, const std::vector<TimedBirth>& expected) {
        check(actual.births().size() == expected.size(), "long timed seek matches stepped live count");
        for (std::size_t i = 0; i < expected.size(); ++i) {
            const auto& birth = actual.births()[i];
            check(birth.index == expected[i].index && birth.time == expected[i].time &&
                  birth.lifetime == expected[i].lifetime, "long timed seek matches stepped birth details");
        }
    };

    for (const auto rate : {2., 1.625}) {
        emitter.poolLimit = rate == 2. ? std::optional<std::uint32_t>{64} : std::nullopt;
        constexpr double life = .75;
        TimingPlayback stepped, direct, forward;
        advance(stepped, 0, rate, life);
        for (std::uint64_t at = 20003; at < seek; at += 20003)
            advance(stepped, at, rate, life);
        advance(stepped, seek, rate, life);
        const auto atSeek = stepped.births();
        check(!atSeek.empty() && atSeek.front().index > 65536, "stepped playback advances beyond replay budget");
        advance(direct, seek, rate, life);
        compare(direct, atSeek);
        advance(forward, 0, rate, life);
        advance(forward, begin + 8321, rate, life);
        advance(forward, seek, rate, life);
        compare(forward, atSeek);
        auto steppedCutoff = stepped;
        TimingPlayback directCutoff;
        advance(steppedCutoff, cutoff, rate, life);
        advance(directCutoff, cutoff, rate, life);
        compare(directCutoff, steppedCutoff.births());
        check(!directCutoff.births().empty() && directCutoff.births().back().time < cutoff,
              "long timed seek excludes births at or after the emission cutoff");
        for (const auto at : {seek + 701, seek + 1603}) {
            advance(stepped, at, 1.25, 1.5);
            advance(direct, at, 1.25, 1.5);
            advance(forward, at, 1.25, 1.5);
            compare(direct, stepped.births());
            compare(forward, stepped.births());
        }
        advance(direct, seek, rate, life);
        compare(direct, atSeek);
    }

    emitter.trail = Trail{.25, 2, 16};
    emitter.denseTrailEmission = true;
    emitter.rate_hz = 30000;
    emitter.period_us = 1000000 / emitter.rate_hz;
    emitter.poolLimit = emitter.burst;
    constexpr double exactRate = 1.625;
    TimingPlayback saturatedStepped, saturatedCold, saturatedForward;
    advance(saturatedStepped, 0, exactRate, 1);
    for (auto at = begin + 17003; at < seek; at += 17003)
        advance(saturatedStepped, at, exactRate, 1);
    advance(saturatedStepped, seek, exactRate, 1);
    const auto saturatedAtSeek = saturatedStepped.births();
    check(saturatedAtSeek.size() == emitter.burst && saturatedAtSeek.front().index > 65536,
          "exact saturated playback fills the pool beyond the scheduled-attempt budget");
    advance(saturatedCold, seek, exactRate, 1);
    advance(saturatedForward, begin + 8321, exactRate, 1);
    advance(saturatedForward, seek, exactRate, 1);
    compare(saturatedCold, saturatedAtSeek);
    compare(saturatedForward, saturatedAtSeek);
    for (const auto at : {seek + 701, seek + 1603, cutoff}) {
        advance(saturatedStepped, at, 1.25, .75);
        advance(saturatedCold, at, 1.25, .75);
        advance(saturatedForward, at, 1.25, .75);
        compare(saturatedCold, saturatedStepped.births());
        compare(saturatedForward, saturatedStepped.births());
    }
    advance(saturatedCold, seek, exactRate, 1);
    compare(saturatedCold, saturatedAtSeek);

    emitter.burst = 0;
    emitter.poolLimit = 1;
    emitter.lifetime_min_us = 34;
    emitter.lifetime_max_us = 35;
    TimingPlayback busy;
    advance(busy, begin + 2001, 1, 1);
    auto recovered = busy;
    check(!busy.advance(emitter, begin + 5000000, 0, 0, error) && error &&
          std::string(error) == "Timed particle seek exceeds replay budget",
          "a long exact seek with more than 65,536 admitted births exceeds the replay budget");
    compare(busy, recovered.births());
    for (const auto at : {begin + 2002, begin + 2987, begin + 30001}) {
        advance(busy, at, 1, 1);
        advance(recovered, at, 1, 1);
        compare(busy, recovered.births());
    }

    emitter = Emitter{};
    emitter.period_us = 1000;
    emitter.lifetime_min_us = emitter.lifetime_max_us = 1;
    TimingPlayback distant;
    constexpr auto lastCycle = max_emitter_time_us / 2000 - 1;
    constexpr auto distantBirth = lastCycle * 2000 + 1334;
    advance(distant, distantBirth, 1.5, 1);
    compare(distant, {{lastCycle * 3 + 2, distantBirth, 1}});
    advance(distant, distantBirth + 1, 1.5, 1);
    compare(distant, {});
    advance(distant, max_emitter_time_us, 1.5, 1);
    compare(distant, {{(lastCycle + 1) * 3, max_emitter_time_us, 1}});

    emitter.lifetime_min_us = emitter.lifetime_max_us = 24000;
    emitter.poolLimit = 24;
    TimingPlayback full;
    advance(full, 30000, 1, 1);
    check(full.births().size() == 24, "nominal schedule fills its exact pool without dropping births");
    advance(full, 70000000, 1, 1);
    std::vector<TimedBirth> expected;
    for (std::uint64_t id = 69977; id <= 70000; ++id)
        expected.push_back({id, id * 1000, 24000});
    compare(full, expected);
}

void checkSaturatedTimingPlayback() {
    using namespace liveshell_particle2d;
    Emitter emitter;
    emitter.seed = 38;
    emitter.period_us = 100;
    emitter.lifetime_min_us = 75000;
    emitter.lifetime_max_us = 210000;
    emitter.poolLimit = max_analytical_particles;
    TimingPlayback timing;
    std::vector<TimedBirth> expected;
    std::uint64_t index = 0, credit = 0, through = 0;
    unsigned rateQuarters = 0;
    double life = 1;
    bool saturated = false, reused = false;
    const auto expire = [&](std::uint64_t at) {
        expected.erase(std::remove_if(expected.begin(), expected.end(), [at](const TimedBirth& birth) {
            return birth.time + birth.lifetime <= at;
        }), expected.end());
    };
    const auto emit = [&](std::uint64_t at) {
        const auto id = index++;
        const auto lifetime = std::uint32_t(std::llround(detail::lifetime(emitter, id) * life));
        expire(at);
        if (!lifetime) return;
        if (expected.size() == *emitter.poolLimit) {
            saturated = true;
            return;
        }
        reused |= saturated;
        expected.push_back({id, at, lifetime});
    };
    emit(0);
    const auto step = [&](std::uint64_t at, unsigned newRateQuarters, double newLife) {
        for (; through < at; ++through) {
            credit += rateQuarters;
            if (credit >= emitter.period_us * 4) {
                credit -= emitter.period_us * 4;
                emit(through + 1);
            }
        }
        expire(at);
        const char* error = nullptr;
        check(timing.advance(emitter, at, newRateQuarters / 4., newLife, error), "advance saturated timing");
        const auto& actual = timing.births();
        check(actual.size() == expected.size(), "saturated timing matches reference live count");
        for (std::size_t i = 0; i < expected.size(); ++i) {
            check(actual[i].index == expected[i].index && actual[i].time == expected[i].time &&
                  actual[i].lifetime == expected[i].lifetime, "saturated timing preserves reference order and births");
        }
        rateQuarters = newRateQuarters;
        life = newLife;
    };
    step(0, 6, 1);
    for (std::uint64_t at = 17003; at < 450000; at += 17003) {
        const auto tick = (at / 17003) % 8;
        step(at, tick == 0 ? 0 : tick == 1 ? 5 : 6, tick == 4 ? 0 : tick == 5 ? .5 : 1);
        if (tick == 5) step(at, 6, .75);
    }
    check(saturated && reused, "15,000 births per second reference fills and reuses the timing pool");
}

void checkPools() {
    using namespace liveshell_particle2d;
    Emitter fixed;
    fixed.extendedBudget = true;
    fixed.poolLimit = 1;
    fixed.fade_in_us = 0;
    fixed.lifetime_min_us = fixed.lifetime_max_us = 2500000;
    std::array<Particle, max_dense_particles> particles{};
    std::size_t live = 0;
    const char* error = nullptr;
    const auto get = [&](const Emitter& e, std::uint64_t t, PoolPlayback* playback = nullptr) {
        check(evaluate(e,t,particles.data(),particles.size(),live,error,playback),error?error:"pool playback");
    };
    get(fixed,2000000);
    check(live==1&&particles[0].birth_index==0,"a scheduled birth does not displace a living particle");
    get(fixed,2500000);
    check(!live,"a full pool drops pending births instead of queueing them");
    get(fixed,3000000);
    check(live==1&&particles[0].birth_index==3,"the next scheduled birth fills the released slot");
    get(fixed,UINT64_C(1000000000000000));
    check(live==1&&particles[0].birth_index==999999999,"fixed-lifetime saturation seeks without history");

    Emitter mixedFixed = fixed;
    mixedFixed.period_us = 10000;
    mixedFixed.lifetime_min_us = mixedFixed.lifetime_max_us = 24765;
    mixedFixed.burst = 1;
    mixedFixed.poolLimit = 2;
    get(mixedFixed, 34764);
    check(live==2&&particles[0].birth_us==10000&&particles[1].birth_us==30000,
          "fixed mixed pool retains an early periodic birth until its exact expiry");
    get(mixedFixed, 34765);
    check(live==1&&particles[0].birth_us==30000,
          "fixed mixed pool expires early births between periodic slot boundaries");

    Emitter variable = fixed;
    variable.poolLimit = 13;
    variable.period_us = 66667;
    variable.lifetime_min_us = 15000000;
    variable.lifetime_max_us = 23000000;
    PoolPlayback playback;
    const auto compare = [&](std::uint64_t t) {
        // Independent slot-by-slot reference including every skipped attempt.
        std::vector<std::pair<std::uint64_t,std::uint32_t>> expected;
        const auto expire = [&](std::uint64_t now) {
            expected.erase(std::remove_if(expected.begin(),expected.end(),[&](const auto& birth) {
                return now - birth.first * variable.period_us >= birth.second;
            }),expected.end());
        };
        for (std::uint64_t n=0;n<=t/variable.period_us;++n) {
            expire(n*variable.period_us);
            if (expected.size()<*variable.poolLimit) expected.emplace_back(n,detail::lifetime(variable,n));
        }
        expire(t);
        get(variable,t,&playback);
        check(live==expected.size(),"cached pool count matches the slot-by-slot reference");
        for (std::size_t i=0;i<live;++i)
            check(particles[i].birth_index==expected[i].first&&particles[i].lifetime_us==expected[i].second,
                  "cached pool admits the same births in the same order");
    };
    for (std::uint64_t t=0;t<80000000;t+=230123) compare(t);
    for (std::uint64_t t:{79999999,79999999,79999998,15300841,145103,85338904}) compare(t);
    const auto oldLive=live;
    const auto oldBirth=particles[0].birth_index;
    check(!evaluate(variable,UINT64_C(1000000000000000),particles.data(),particles.size(),live,error,&playback)&&
          live==oldLive&&particles[0].birth_index==oldBirth,"a rejected long jump preserves the previous output");
    compare(85400111);
    variable.lifetimeExponent=2;
    compare(85400111);
    compare(90000111);
    compare(20000111);
    variable.lifetimeExponent=.5;
    compare(20000111);
    variable.poolLimit=2;
    compare(15500000);
    variable.poolLimit=0;
    compare(15500000);
    variable.denseEmission=true;
    variable.poolLimit=500;
    variable.period_us=8333;
    variable.lifetime_min_us=4000000;
    variable.lifetime_max_us=8000000;
    for(const auto time:{9000000,10000000,11000000,9500000}) compare(time);

    // A finite variable pool must replay only the admitted part of the
    // unlimited schedule, including when a post-window sample is rewound.
    variable.poolLimit=2;
    variable.period_us=100000;
    variable.lifetime_min_us=220000;
    variable.lifetime_max_us=470000;
    const auto unlimited=variable;
    variable.delay_us=130000;
    variable.duration_us=635000;
    for(const std::uint64_t elapsed:{800000,0,500000,1000000,640000,900000,1105000}){
        get(unlimited,elapsed);
        std::vector<std::uint64_t> expected;
        for(std::size_t i=0;i<live;++i)
            if(particles[i].birth_us<variable.duration_us)expected.push_back(particles[i].birth_index);
        get(variable,elapsed+variable.delay_us,&playback);
        check(live==expected.size(),"delayed finite pool retains exactly the births before the cutoff");
        for(std::size_t i=0;i<live;++i)
            check(particles[i].birth_index==expected[i]&&particles[i].birth_us>=variable.delay_us,
                  "delayed finite pool preserves birth order through rewinds");
    }
}

void checkOscillatingForces() {
    using namespace liveshell_particle2d;
    Emitter emitter;
    emitter.lifetime_min_us=emitter.lifetime_max_us=200000;
    emitter.fade_in_us=0;
    emitter.extendedBudget=true;
    auto& wave=emitter.oscillatePosition.emplace();
    wave.frequency={1,1}; wave.scale={4,4}; wave.phase={0,0}; wave.mask={1,0};
    auto& turbulence=emitter.turbulence.emplace();
    turbulence.speed={5,5}; turbulence.phase={0,0}; turbulence.scale=.02;
    turbulence.timeScale=0; turbulence.mask={1,1};
    emitter.controlForces.push_back({{ControlSpace::Local,{20,10}}, {0,0}, 30, 100});

    const char* error=nullptr;
    check(valid(emitter,error),"validate combined turbulence, attraction, and oscillation");
    const auto shift=[](double t){return 4*(std::cos(tau*t/.2)-1);};
    constexpr double step=1./60.;
    emitter.controlForces.push_back({{ControlSpace::Local,{-15,12}}, {0,0}, 20, 100});
    for(bool afterOscillation:{false,true}){
        emitter.controlForces.back().afterOscillation=afterOscillation;
        std::array<double,2> position{}, velocity{};
        for(int tick=0;tick<3;++tick){
            position[0]+=velocity[0]*step;
            position[1]+=velocity[1]*step;
            const double previousX=position[0]+shift(tick*step), y=position[1];
            const auto curl=detail::curlDirection(previousX*.04,y*.04,0);
            const double firstDx=20-previousX,firstDy=10-y;
            const double secondX=position[0]+shift((tick+int(afterOscillation))*step);
            const double secondDx=-15-secondX,secondDy=12-y;
            const double firstImpulse=30*step/std::hypot(firstDx,firstDy);
            const double secondImpulse=20*step/std::hypot(secondDx,secondDy);
            velocity[0]+=5*step*curl[0]+firstImpulse*firstDx+secondImpulse*secondDx;
            velocity[1]+=5*step*curl[1]+firstImpulse*firstDy+secondImpulse*secondDy;
        }
        position[0]+=shift(.05);
        const auto sample=detail::particle(emitter,0,0,50000,200000);
        for(size_t axis=0;axis<2;++axis){
            check(std::abs(sample.position[axis]-position[axis])<1e-12,"mixed force orders affect subsequent displacement");
            check(std::abs(sample.velocity[axis]-velocity[axis])<1e-12,"each force samples its own oscillator offset");
        }
    }
    emitter.rope = Rope{.1};
    emitter.sizeChange = LifetimeChange<1>{0,1,{1},{2}};
    emitter.colorChange = LifetimeChange<3>{0,1,{1,.8,.6},{.5,.6,1}};
    emitter.alphaChange = LifetimeChange<1>{0,1,{1},{.25}};
    std::array<Particle,1> live{};
    std::vector<detail::MotionHistory> history;
    size_t count=0;
    constexpr std::uint64_t headAge=55000;
    check(evaluate(emitter,headAge,live.data(),live.size(),count,error,nullptr,nullptr,&history,false) &&
        count==1 && history.size()==1 && history[0].steps.size()==4,"record the parent motion once");
    const auto& head=live[0];
    for(const auto age:std::array<std::uint64_t,8>{0,16001,16667,25000,33333,45000,50000,headAge}){
        const auto cached=detail::trailSample(emitter,head,age,history[0]);
        const auto replayed=detail::particle(emitter,head.birth_index,head.birth_us,age,head.lifetime_us);
        check(cached.position==replayed.position && cached.size==replayed.size &&
              cached.color==replayed.color && cached.alpha==replayed.alpha,
              "cached rope sample matches replay at age "+std::to_string(age));
    }
    const auto motionBound=motion_tick_bound(emitter);
    const auto pointBound=rope_point_bound(emitter);
    emitter.rope->segments=32;
    check(motionBound==36 && motion_tick_bound(emitter)==motionBound &&
          rope_point_bound(emitter)>pointBound,"rope segment count affects geometry without adding motion ticks");
    emitter.rope.reset();
    emitter.controlForces.pop_back();
    emitter.period_us=1000000;
    emitter.lifetime_max_us=20000000;
    emitter.poolLimit=10;
    check(motion_tick_bound(emitter)==24000 && motion_tick_bound(emitter,true)==18600,
          "historical parent bound accounts for distinct birth slots");
    emitter.burst=3;
    check(motion_tick_bound(emitter,true)==20640,"shared burst age is charged for every birth");

    emitter.burst=0;
    emitter.turbulence.reset();
    emitter.period_us=100000;
    emitter.lifetime_max_us=10000000;
    emitter.poolLimit=100;
    check(motion_tick_bound(emitter)==60000,"legacy force bound charges every particle at maximum age");
    check(!valid(emitter,error),"legacy force exceeds the per-frame tick budget");
    emitter.controlForces.front().afterOscillation=true;
    check(motion_tick_bound(emitter)==30300,"ordered force bound accounts for distinct periodic births");
    check(valid(emitter,error),"ordered force with spaced births fits the per-frame tick budget");
    emitter.oscillatePosition.reset();
    check(!valid(emitter,error),"ordered force requires a position oscillator");
}
void checkMotionPlayback() {
    using namespace liveshell_particle2d;
    Emitter emitter;
    emitter.period_us = 50000;
    emitter.lifetime_min_us = emitter.lifetime_max_us = 200000;
    emitter.fade_in_us = 20000;
    emitter.fade_out_us = 30000;
    emitter.extendedBudget = true;
    emitter.rope = Rope{.1};
    emitter.velocity = {{-2, 1}, {4, 6}};
    auto& wave = emitter.oscillatePosition.emplace();
    wave.frequency = {1, 1};
    wave.scale = {4, 4};
    wave.phase = {0, 0};
    wave.mask = {1, 0};
    auto& turbulence = emitter.turbulence.emplace();
    turbulence.speed = {3, 5};
    turbulence.phase = {0, .2};
    turbulence.scale = .02;
    turbulence.timeScale = .3;
    turbulence.mask = {1, 1};
    emitter.controlForces.push_back({{ControlSpace::Pointer, {0, 0}}, {0, 0}, 30, 200, true});

    liveshell_particle_pointer::Trace trace;
    ControlContext control;
    control.trace = &trace;
    control.sceneSize = {80, 60};
    control.origin = {40, 30};
    control.inverseScale = {1, 1};

    MotionPlayback playback;
    std::array<Particle, 4> expected{}, cached{};
    std::vector<detail::MotionHistory> expectedHistory, cachedHistory;
    std::size_t expectedCount = 0, cachedCount = 0;
    const char* error = nullptr;
    const auto compare = [&](std::uint64_t time, std::size_t count, const std::string& label,
                             bool includeHistory = false) {
        check(evaluate(emitter, time, expected.data(), expected.size(), expectedCount, error,
                       nullptr, &control, includeHistory ? &expectedHistory : nullptr, false) &&
              evaluate(emitter, time, cached.data(), cached.size(), cachedCount, error,
                       nullptr, &control, includeHistory ? &cachedHistory : nullptr, false, &playback),
              label + ": evaluate motion");
        check(expectedCount == count && cachedCount == count, label + ": live particle counts");
        if (includeHistory)
            check(expectedHistory.size() == count && cachedHistory.size() == count,
                  label + ": live history counts");
        for (std::size_t i = 0; i < count; ++i) {
            const auto& a = expected[i];
            const auto& b = cached[i];
            check(a.birth_index == b.birth_index && a.birth_us == b.birth_us &&
                  a.age_us == b.age_us && a.lifetime_us == b.lifetime_us &&
                  a.position == b.position && a.velocity == b.velocity && a.size == b.size &&
                  a.color == b.color && a.alpha == b.alpha && a.rotationDegrees == b.rotationDegrees,
                  label + ": exact particle parity");
            if (!includeHistory) continue;
            const auto& aSteps = expectedHistory[i].steps;
            const auto& bSteps = cachedHistory[i].steps;
            check(aSteps.size() == bSteps.size(), label + ": complete tick count");
            for (std::size_t step = 0; step < aSteps.size(); ++step)
                check(aSteps[step].position == bSteps[step].position &&
                      aSteps[step].velocity == bSteps[step].velocity, label + ": exact tick parity");
            check(expectedHistory[i].positionAt(a.age_us / 2, a.lifetime_us) ==
                  cachedHistory[i].positionAt(b.age_us / 2, b.lifetime_us),
                  label + ": exact fractional rope sample parity");
        }
    };

    check(trace.record(0, {.15, .25}), "record initial motion pointer");
    compare(17003, 1, "first fractional evaluation");
    compare(21111, 1, "advance within the same tick");
    compare(49209, 1, "advance across ticks");
    compare(49209, 1, "repeat the same time");
    compare(48727, 1, "seek for historical rope samples with a playback cache supplied", true);
    compare(89567, 2, "advance with a new birth");
    const auto beforeMove = expected[0].velocity;
    check(trace.record(65000, {.85, .75}), "record moving motion pointer");
    compare(89567, 2, "new input inside cached ticks");
    check(expected[0].velocity != beforeMove, "moving pointer affects completed motion");

    const auto beforeReplacement = expected[0].velocity;
    check(trace.record(65000, {.75, .15}), "replace motion pointer sample");
    compare(89567, 2, "same-timestamp pointer replacement");
    check(expected[0].velocity != beforeReplacement, "replacement changes cached-age motion");
    const auto beforeLookahead = expected[0].velocity;
    check(trace.record(95000, {.1, .9}), "record a future motion pointer sample");
    compare(89567, 2, "evaluate before the next pointer timestamp");
    check(expected[0].velocity == beforeLookahead, "future input preserves earlier motion");
    compare(100391, 3, "evaluate after the next pointer timestamp");
    const auto withFutureInput = expected[0].velocity;
    check(trace.record(95000, {.85, .65}), "replace the future motion pointer sample");
    compare(100391, 3, "evaluate a replacement after lookahead");
    check(expected[0].velocity != withFutureInput, "future sample affects motion after its timestamp");
    compare(19109, 1, "rewind with retained pointer samples");
    compare(100391, 3, "advance again after rewind");

    const auto beforeTransform = expected[0].velocity;
    control.origin = {33, 25};
    control.inverseScale = {.5, 1.5};
    compare(100391, 3, "change the pointer transform at the same time");
    check(expected[0].velocity != beforeTransform, "transform change affects motion");
    const auto beforeEviction = expected[0].velocity;
    for (std::size_t i = 0; i < liveshell_particle_pointer::Trace::maxSamples; ++i)
        check(trace.record(110000 + i, {i % 2 ? .2 : .8, .4}), "fill motion pointer history");
    check(trace.at(0) == liveshell_particle_pointer::Point{.5, .5}, "old pointer samples were evicted");
    compare(100391, 3, "evaluate past births after trace eviction");
    check(expected[0].velocity != beforeEviction, "pointer eviction changes replayed motion");

    compare(198609, 4, "retain births immediately before expiry");
    compare(204609, 4, "expire the oldest birth while retaining newer births");
    check(expected[0].birth_index == 1, "oldest birth expires at its lifetime");
    compare(901391, 4, "jump forward beyond old birth lifetimes");
    check(expected[0].birth_index == 15, "jump retains only live births");
    const auto beforeSeed = expected[0].velocity;
    ++emitter.seed;
    compare(901391, 4, "change the seed at the same time");
    check(expected[0].velocity != beforeSeed, "seed change affects cached-age motion");
    const auto beforeForce = expected[0].velocity;
    emitter.controlForces[0].strength *= 2;
    compare(901391, 4, "change the emitter force at the same time");
    check(expected[0].velocity != beforeForce, "emitter force edit affects cached-age motion");

    const auto beforeTrim = expected[0].velocity;
    check(trace.record(970000, {.3, .8}) &&
          trace.advance(liveshell_particle_pointer::Trace::windowUs + 970000),
          "trim motion pointer history by age");
    check(trace.at(901391) == liveshell_particle_pointer::Point{.5, .5}, "expired pointer samples were trimmed");
    compare(901391, 4, "evaluate past births after the trace window advances");
    check(expected[0].velocity != beforeTrim, "trace window expiry changes replayed motion");

    const auto beforeTraceReplacement = expected[0].velocity;
    liveshell_particle_pointer::Trace replacement;
    check(replacement.record(0, {.75, .15}), "record a replacement pointer trace");
    trace = replacement;
    compare(901391, 4, "replace the trace at the same address");
    check(expected[0].velocity != beforeTraceReplacement, "trace replacement invalidates cached motion");
}

void checkSpacedTurbulence() {
    auto layer = replace(sprite, R"("startUs":125000,"periodUs":250000,"lifetimeUs":[1000000,1000000])",
        R"("startUs":0,"periodUs":100000,"lifetimeUs":[9000000,9000000])");
    layer = replace(layer,R"("seed":)",
        R"("turbulence":{"speed":[100,100],"phase":[0,0],"scale":0.5,"timeScale":0,"mask":[1,1]},"seed":)");
    const auto pair = layer + "," + replace(layer,R"("node":0)",R"("node":1)");
    const Bundle source(manifest(pair,"","166"));
    const Bundle previous(manifest(pair,"","165"));
    const Bundle third(manifest(pair+","+layer,"","166"));
    const Bundle timed(manifest(replace(layer,R"("emitter":)",R"("particleControls":{"rate":1},"emitter":)"),"","166"));
    const Bundle interactive(manifest(replace(layer,R"("seed":)",
        R"("controlOrigin":{"space":"pointer","offset":[0,0]},"seed":)"),"","166"));
    Engine engine;
    std::string error;
    check(engine.loadSceneData(source.path,error), error);
    PreparedScene frame;
    const auto cold = prepared(engine,8.999999,frame);
    check(frame.layers.size()==180,"two sparse turbulent roots fit the existing expensive-step ceiling");
    const auto forward = prepared(engine,9.015789,frame);
    check(forward!=cold,"spaced turbulent sprites continue moving");
    check(prepared(engine,8.999999,frame)==cold&&prepared(engine,9.015789,frame)==forward,
          "spaced turbulence reproduces prepared bytes after rewind");
    for(const auto* rejected:{&previous,&third,&timed,&interactive})
        check(!engine.loadSceneData(rejected->path,error)&&error.find("step budget")!=std::string::npos,
              "large turbulence rejects the previous schema, aggregate overflow, live timing and pointer control");
    check(prepared(engine,8.999999,frame)==cold,"failed turbulence loads preserve the active scene");

    const auto timedLayer=replace(layer,R"("emitter":)",
        R"("particleControls":{"rate":1,"lifetime":1},"emitter":)");
    const auto timedTrail=replace(timedLayer,R"("seed":)",
        R"("trail":{"length":0.25,"minLength":2,"maxLength":16},"seed":)");
    for(const auto& fixture:{timedLayer,timedTrail}){
        const Bundle schema167(manifest(fixture,"","167"));
        const Bundle schema168(manifest(fixture,"","168"));
        check(!engine.loadSceneData(schema167.path,error)&&error.find("step budget")!=std::string::npos,
              "schema 167 applies the unspaced limit to timed turbulence");
        check(engine.loadSceneData(schema168.path,error),error);
        const auto first=prepared(engine,8.999999,frame);
        check(frame.layers.size()==90,"schema 168 prepares every live timed turbulent sprite");
        const auto next=prepared(engine,9.015789,frame);
        check(next!=first&&prepared(engine,8.999999,frame)==first&&prepared(engine,9.015789,frame)==next,
              "timed turbulent geometry reproduces prepared bytes after rewind");
    }
}

void checkWideTimedTurbulentTrails() {
    auto layer = replace(sprite, R"("startUs":125000,"periodUs":250000,"lifetimeUs":[1000000,1000000])",
        R"("startUs":0,"periodUs":100000,"lifetimeUs":[9000000,9000000])");
    layer = replace(layer, R"("fadeInUs":125000,"fadeOutUs":250000)", R"("fadeInUs":0,"fadeOutUs":0)");
    layer = replace(layer, R"("emitter":)",
        R"("particleRateCeiling":2,"particleControls":{"rate":1,"lifetime":1},"emitter":)");
    layer = replace(layer, R"("seed":)",
        R"("trail":{"length":0.25,"minLength":2,"maxLength":16},"turbulence":{"speed":[100,100],"phase":[0,0],"scale":0.5,"timeScale":0.3,"mask":[1,1]},"seed":)");
    auto source = manifest(layer + "," + sibling, "export function update(origin){return origin;}", "169");
    source = replace(source, R"("users":[])",
        R"("users":[{"owner":"particle","node":0,"property":"rate","setting":{"value":1,"user":"rate"}},{"owner":"particle","node":0,"property":"lifetime","setting":{"value":1,"user":"life"}}])");
    source = replace(source, R"("userProperties":{})",
        R"("userProperties":{"rate":{"type":"slider","value":1},"life":{"type":"slider","value":1}})");
    const Bundle current(source);
    const Bundle previous(replace(source, R"("version":169)", R"("version":168)"));
    const Bundle overBudget(replace(source, R"("periodUs":100000)", R"("periodUs":50000)"));
    Engine engine;
    std::string error;
    check(!engine.loadSceneData(previous.path, error) && !error.empty(),
          "schema 168 rejects the wider live rate on an independent turbulent trail");
    check(!engine.loadSceneData(overBudget.path, error) && error.find("step budget") != std::string::npos,
          "schema 169 reserves turbulent trail motion at peak rate");
    check(engine.loadSceneData(current.path, error), error);

    PreparedScene frame;
    const auto sample = [&](double seconds, std::size_t births) {
        check(engine.evaluateScene(seconds, error), error);
        const auto wire = prepared(engine, seconds, frame);
        check(frame.layers.size() == births + 1 && frame.layers.back().asset == 1,
              "expected live trail birth count at " + std::to_string(seconds));
        return wire;
    };
    sample(0., 1);
    const auto beforeChange = sample(.15, 1);
    check(engine.setSceneUserProperties({{"rate", 2.}, {"life", .01}}, error), error);
    sample(.15, 1);
    sample(.174999, 1);
    sample(.175, 2);
    check(engine.setSceneUserProperties({{"rate", 0.}}, error), error);
    sample(.175, 2);
    sample(.264999, 2);
    sample(.265, 1);

    check(engine.setSceneUserProperties({{"rate", 1.}, {"life", 1.}}, error), error);
    check(sample(.15, 1) == beforeChange, "rewind restores the prepared trail at its authored timing");
}

void checkExactRateTrails() {
    using namespace liveshell_particle2d;
    auto layer = replace(sprite, R"("startUs":125000,"periodUs":250000,"lifetimeUs":[1000000,1000000])",
        R"("startUs":0,"periodUs":33,"rateHz":30000,"lifetimeUs":[2000,2000])");
    layer = replace(layer, R"("fadeInUs":125000,"fadeOutUs":250000)", R"("fadeInUs":0,"fadeOutUs":0)");
    layer = replace(layer, R"("seed":)",
        R"("trail":{"length":0.25,"minLength":2,"maxLength":16},"poolLimit":128,"seed":)");
    Engine engine;
    std::string error;
    const auto legacyLayer = replace(layer, R"("periodUs":33,"rateHz":30000)", R"("periodUs":500)");
    const Bundle previous(manifest(replace(legacyLayer, R"("periodUs":500)", R"("periodUs":500,"rateHz":30000)"), "", "169"));
    const Bundle legacy(manifest(legacyLayer, "", "169"));
    check(engine.loadSceneData(legacy.path, error), error);
    check(!engine.loadSceneData(previous.path, error) && !error.empty(), "schema 169 rejects exact trail rates");
    for (const auto invalid : {R"("periodUs":500,"rateHz":2000)", R"("periodUs":33,"rateHz":30001)",
                               R"("periodUs":66,"rateHz":15000.5)"}) {
        const Bundle rejected(manifest(replace(layer, R"("periodUs":33,"rateHz":30000)", invalid), "", "170"));
        check(!engine.loadSceneData(rejected.path, error) && !error.empty(), "schema 170 rejects invalid exact trail rates");
    }
    const Bundle mismatched(manifest(replace(layer, R"("periodUs":33)", R"("periodUs":34)"), "", "170"));
    check(!engine.loadSceneData(mismatched.path, error) && !error.empty(), "schema 170 rejects an inconsistent rate and period");

    const auto saturated = replace(
        replace(layer, R"("lifetimeUs":[2000,2000])", R"("lifetimeUs":[50000,70000])"),
        R"("poolLimit":128)", R"("poolLimit":768)");
    const Bundle oldPool(manifest(saturated, "", "170"));
    const Bundle expandedPool(manifest(saturated, "", "171"));
    check(!engine.loadSceneData(oldPool.path, error) && !error.empty(),
          "schema 170 rejects a 768-slot saturated variable-lifetime trail");
    check(engine.loadSceneData(expandedPool.path, error), error);
    PreparedScene expandedFrame;
    const auto expandedWire = prepared(engine, .04, expandedFrame);
    check(expandedFrame.layers.size() == 768, "schema 171 prepares the full 768-slot trail pool");
    prepared(engine, .12, expandedFrame);
    check(prepared(engine, .04, expandedFrame) == expandedWire,
          "expanded saturated trail geometry reproduces prepared bytes after rewind");

    Emitter emitter;
    emitter.trail = Trail{.25, 2, 16};
    emitter.denseTrailEmission = true;
    emitter.lifetime_min_us = emitter.lifetime_max_us = 2000;
    emitter.poolLimit = 128;
    TimingPlayback timing;
    const char* timingError = nullptr;
    const auto advance = [&](std::uint64_t time, double rate) {
        const auto okay = timing.advance(emitter, time, rate, 1, timingError);
        check(okay, timingError ? timingError : "advance exact trail timing");
    };
    const auto checkWindow = [&](std::uint64_t seconds, std::uint64_t rate) {
        const auto& births = timing.births();
        const auto liveCount = rate * emitter.lifetime_max_us / 1000000;
        check(births.size() == liveCount, "exact trail rate fills the expected lifetime window");
        const auto firstIndex = seconds * rate + 1 - liveCount;
        for (std::size_t i = 0; i < births.size(); ++i) {
            const auto index = firstIndex + i;
            const auto time = (index * 1000000 + rate - 1) / rate;
            check(births[i].index == index && births[i].time == time && births[i].lifetime == 2000,
                  "exact trail timing preserves each index and rounds each birth up to the next microsecond");
        }
    };

    for (const auto rate : {15000u, 30000u}) {
        auto fixture = replace(layer, R"("periodUs":33)", "\"periodUs\":" + std::to_string(1000000 / rate));
        fixture = replace(fixture, R"("rateHz":30000)", "\"rateHz\":" + std::to_string(rate));
        const Bundle current(manifest(fixture, "", "170"));
        check(engine.loadSceneData(current.path, error), error);
        PreparedScene frame;
        const auto wire = prepared(engine, 1., frame);
        check(frame.layers.size() == rate / 500, "prepared exact trail rate fills the expected lifetime window");
        prepared(engine, .123456, frame);
        check(prepared(engine, 1., frame) == wire, "exact trail geometry reproduces prepared bytes after rewind");

        emitter.rate_hz = rate;
        emitter.period_us = 1000000 / rate;
        timing = TimingPlayback{};
        advance(0, 1);
        advance(1000000, 1);
        checkWindow(1, rate);
        advance(3600000000, 1);
        checkWindow(3600, rate);
        advance(1000000, 1);
        checkWindow(1, rate);
    }

    emitter.rate_hz = 15000;
    emitter.period_us = 1000000 / emitter.rate_hz;
    timing = TimingPlayback{};
    advance(0, 1);
    advance(25, .5);
    advance(108, .5);
    check(timing.births().size() == 1, "the slower rate waits for the remaining fractional credit");
    advance(109, .5);
    check(timing.births().size() == 2 && timing.births()[1].index == 1 && timing.births()[1].time == 109,
          "the slower rate preserves fractional credit accumulated before the change");

    emitter.lifetime_min_us = emitter.lifetime_max_us = 67;
    timing = TimingPlayback{};
    advance(200, 1);
    check(timing.births().size() == 2 && concurrent_bound(emitter) == 2,
          "exact pool reservation covers a lifetime window away from the initial phase");

    emitter.rate_hz = 30000;
    emitter.period_us = 1000000 / emitter.rate_hz;
    timing = TimingPlayback{};
    advance(max_emitter_time_us, 1);
    check(!timing.births().empty() && timing.births().back().time == max_emitter_time_us &&
          timing.births().back().index == max_emitter_time_us / 1000000 * emitter.rate_hz,
          "exact trails retain the last birth at the maximum emitter timestamp");
}

void checkTimedSpacedTurbulencePlayback() {
    using namespace liveshell_particle2d;
    Emitter emitter;
    emitter.extendedBudget=true;
    emitter.period_us=100000;
    emitter.lifetime_min_us=emitter.lifetime_max_us=9000000;
    emitter.trail=Trail{.25,2,16};
    emitter.velocity={{32,0},{32,0}};
    auto& turbulence=emitter.turbulence.emplace();
    turbulence.speed={100,100};
    turbulence.scale=.5;
    turbulence.timeScale=.3;
    turbulence.mask={1,1};

    TimingPlayback timing;
    MotionPlayback playback;
    std::array<Particle,90> cold{},cached{};
    const char* error=nullptr;
    const auto advance=[&](std::uint64_t time,double rate,double life){
        const auto okay=timing.advance(emitter,time,rate,life,error);
        check(okay,error?error:"advance timed turbulence");
    };
    const auto compare=[&](std::uint64_t time,std::size_t count){
        std::size_t coldCount=0,cachedCount=0;
        check(timing.hasNominalCadence(emitter,time),"the sampled timeline preserves nominal cadence");
        check(evaluate(emitter,time,cold.data(),cold.size(),coldCount,error,nullptr,nullptr,nullptr,false,
                       nullptr,MotionBudget::SpacedTurbulence,&timing),"evaluate timed turbulence without checkpoints");
        check(evaluate(emitter,time,cached.data(),cached.size(),cachedCount,error,nullptr,nullptr,nullptr,false,
                       &playback,MotionBudget::SpacedTurbulence,&timing),"evaluate timed turbulence with checkpoints");
        check(coldCount==count&&cachedCount==count,"expected number of timed particles");
        for(std::size_t i=0;i<count;++i)
            check(cold[i].birth_index==cached[i].birth_index&&cold[i].birth_us==cached[i].birth_us&&
                  cold[i].lifetime_us==cached[i].lifetime_us&&cold[i].position==cached[i].position&&
                  cold[i].velocity==cached[i].velocity&&cold[i].alpha==cached[i].alpha,
                  "timed turbulent trail motion and appearance match a cold evaluation");
    };
    advance(0,1,1);
    advance(125000,.5,.5);
    compare(125000,2);
    advance(275000,0,.5);
    compare(275000,3);
    check(cached[0].lifetime_us==9000000&&cached[1].lifetime_us==9000000&&
          cached[2].birth_us==275000&&cached[2].lifetime_us==4500000,
          "lifetime changes affect subsequent births and rate changes retain partial progress");
    advance(500000,1,.25);
    compare(500000,3);
    advance(600321,1,.25);
    compare(600321,4);
    check(cached[3].birth_us==600000&&cached[3].lifetime_us==2250000,
          "resumed emission samples the new lifetime");
    advance(12345,1,.25);
    compare(12345,1);
    check(cached[0].lifetime_us==2250000,"rewind reconstructs birth lifetime from the reset controls");

    advance(100000,2,1);
    advance(200000,1,1);
    check(!timing.hasNominalCadence(emitter,200000),
          "a nominal current rate cannot validate an earlier faster interval");
    std::size_t count=0;
    check(!evaluate(emitter,200000,cold.data(),cold.size(),count,error,nullptr,nullptr,nullptr,false,
                    &playback,MotionBudget::SpacedTurbulence,&timing),
          "faster timing cannot use the spaced budget");
    advance(0,1,1);
    compare(0,1);
    check(!timing.hasNominalCadence(emitter,1),"cadence proof applies only at the evaluated timestamp");
    auto other=emitter;
    ++other.seed;
    check(!timing.hasNominalCadence(other,0),"cadence proof belongs to the evaluated emitter");
    advance(1,1,1.25);
    check(timing.hasNominalCadence(emitter,1),"future lifetime settings do not alter completed births");
    advance(100000,1,1);
    check(!timing.hasNominalCadence(emitter,100000)&&timing.births().back().lifetime==11250000,
          "the spaced bound cannot count particles born with a longer lifetime");
}

void checkSpriteTilt() {
    auto layer = replace(sprite, R"("startUs":125000,"periodUs":250000)", R"("startUs":0,"periodUs":0,"burst":1)");
    layer = replace(layer, R"("seed":)",
        R"("spriteTilt":{"rotation":[[60,0],[60,0]],"velocity":[[0,120],[0,120]],"acceleration":[0,0],"drag":0},"seed":)");
    const Bundle source(manifest(layer, "", "165"));
    const Bundle previous(manifest(layer, "", "164"));
    const Bundle invalid(manifest(replace(layer, R"("velocity":[[0,120],[0,120]])",
        R"("velocity":[[0,120],[0,10001]])"), "", "165"));
    Engine engine;
    std::string error;
    check(engine.loadSceneData(source.path,error), error);
    PreparedScene frame;
    const auto beginning = prepared(engine,0,frame);
    check(frame.layers.size()==1 && bool(frame.layers[0].particleQuadBasis), "sprite tilt produces an affine quad");
    const auto& basis = *frame.layers[0].particleQuadBasis;
    check(std::abs(basis.right[0]-4)<1e-9 && std::abs(basis.right[1])<1e-9 &&
          std::abs(basis.up[0])<1e-9 && std::abs(basis.up[1]-2)<1e-9, "initial X tilt foreshortens the local up vector");
    const auto tilted = prepared(engine,.5,frame);
    const auto& rotating = *frame.layers[0].particleQuadBasis;
    check(std::abs(rotating.right[0]-2)<1e-9 && std::abs(rotating.up[0]-3)<1e-9 &&
          std::abs(rotating.up[1]-2)<1e-9, "Y angular velocity produces screen-space shear and foreshortening");
    prepared(engine,.75,frame);
    check(frame.layers.empty(), "edge-on tilted sprite yields no drawable geometry");
    check(prepared(engine,.5,frame)==tilted && prepared(engine,0,frame)==beginning,
          "tilt produces identical prepared bytes after rewind");
    for (const auto* rejected : {&previous,&invalid})
        check(!engine.loadSceneData(rejected->path,error) && !error.empty(), "reject invalid or previous-schema sprite tilt");

    const Bundle rolled(manifest(replace(layer, R"("seed":)",
        R"("style":{"radius":[0,0],"radialAxes":[1,1],"rotationDegrees":[90,90],"linkedSize":true,"lifetimeFade":[0,0],"warmupUs":0},"seed":)"), "", "165"));
    check(engine.loadSceneData(rolled.path,error), error);
    prepared(engine,.5,frame);
    const auto& rolledBasis = *frame.layers[0].particleQuadBasis;
    check(std::abs(rolledBasis.right[0]-3)<1e-9 && std::abs(rolledBasis.right[1]-2)<1e-9 &&
          std::abs(rolledBasis.up[0]+2)<1e-9 && std::abs(rolledBasis.up[1])<1e-9,
          "Z rotation precedes X and Y projection in the authored tangent order");
    const Bundle culled(manifest(replace(layer, R"("seed":)", R"("frontFaceOnly":true,"seed":)"), "", "165"));
    check(engine.loadSceneData(culled.path,error), error);
    prepared(engine,.5,frame);
    check(frame.layers.size()==1, "front-face-only sprite retains a positive projected winding");
    prepared(engine,.875,frame);
    check(frame.layers.empty(), "front-face-only sprite culls a negative projected winding");
}

void checkIndependentEventSpawnLifetime() {
    const auto style = R"("style":{"radius":[0,0],"radialAxes":[1,1],"rotationDegrees":[0,0],"linkedSize":false,"lifetimeFade":[0,0],"warmupUs":250000},"seed":)";
    auto parent = replace(emitter, R"("seed":)", style);
    parent = replace(parent, R"("periodUs":250000,"lifetimeUs":[1000000,1000000])",
        R"("periodUs":250000,"delayUs":125000,"durationUs":510000,"poolLimit":1,"lifetimeUs":[500000,500000])");
    parent = replace(parent, R"("box":[[0,0],[0,0]])", R"("box":[[3,0],[3,0]])");
    auto leaf = replace(emitter, R"("startUs":125000,"periodUs":250000,"lifetimeUs":[1000000,1000000])",
        R"("startUs":0,"periodUs":0,"burst":1,"delayUs":625000,"lifetimeUs":[750000,750000])");
    leaf = replace(leaf, R"("velocity":[[32,0],[32,0]])", R"("velocity":[[0,0],[0,0]])");
    leaf = replace(leaf, R"("fadeInUs":125000,"fadeOutUs":250000)", R"("fadeInUs":0,"fadeOutUs":0)");
    const auto root = replace(sprite, emitter, parent);
    const auto layer = replace(root, R"("emitter":)",
        R"("particleChildren":[{"asset":1,"blend":"lighter","scale":[1,1],"emitter":)" + leaf + R"(}],"emitter":)");

    Engine engine;
    std::string error;
    PreparedScene frame;
    const Bundle previous(manifest(layer, "", "174"));
    const Bundle current(manifest(layer, "", "175"));
    check(!engine.load(previous.path, error) && !error.empty(), "schema 174 rejects a Spawn child that outlives its parent");
    check(engine.load(current.path, error), error);
    prepared(engine, .624999, frame);
    check(frame.layers.size() == 1 && frame.layers[0].asset == 0, "Spawn waits for the child's delay");
    prepared(engine, .625, frame);
    check(frame.layers.size() == 2 && frame.layers[1].asset == 1 && frame.layers[1].x == 83,
          "Spawn starts at the expired parent's birth anchor after delay and parent prewarm");
    prepared(engine, .875, frame);
    check(frame.layers.size() == 2 && frame.layers[1].asset == 1,
          "a birth rejected by the fixed saturated parent pool emits no Spawn child");
    const auto overlap = prepared(engine, 1.125, frame);
    check(frame.layers.size() == 2 && frame.layers[0].asset == 1 && frame.layers[1].asset == 1 &&
          frame.layers[0].x == 83 && frame.layers[1].x == 83,
          "children of both accepted births overlap after all parents expire");
    prepared(engine, 1.375, frame);
    check(frame.layers.size() == 1 && frame.layers[0].asset == 1, "first independent Spawn expires on its own boundary");
    prepared(engine, 1.875, frame);
    check(frame.layers.empty(), "last independent Spawn expires on its own boundary");
    check(prepared(engine, 1.125, frame) == overlap, "rewind reproduces independent Spawn children exactly");

    const Bundle variable(manifest(replace(layer, "[500000,500000]", "[499999,500000]"), "", "175"));
    const Bundle live(manifest(replace(layer, R"("particleChildren":)",
        R"("particleControls":{"rate":1,"lifetime":1},"particleChildren":)"), "", "175"));
    check(!engine.load(variable.path, error) && !error.empty(), "Spawn rejects variable-lifetime saturated parents");
    check(!engine.load(live.path, error) && !error.empty(), "Spawn rejects live parent timing");
    check(prepared(engine, 1.125, frame) == overlap, "rejected parent timing preserves the independent Spawn scene");
}

void checkEventDeath() {
    auto parent = replace(emitter, R"("lifetimeUs":[1000000,1000000])",
        R"("poolLimit":1,"lifetimeUs":[500000,500000])");
    const auto noFade = [](const std::string& description) {
        return replace(description, R"("fadeInUs":125000,"fadeOutUs":250000)",
            R"("fadeInUs":0,"fadeOutUs":0)");
    };
    parent = noFade(parent);
    const auto leaf = noFade(replace(emitter, R"("startUs":125000,"periodUs":250000)",
        R"("startUs":0,"periodUs":0,"burst":1)"));
    const auto root = replace(sprite, emitter, parent);
    const auto layer = replace(root, R"("emitter":)",
        R"("particleChildren":[{"asset":1,"blend":"lighter","mode":"eventdeath","scale":[1,1],"offset":[3,0],"emitter":)" +
        leaf + R"(}],"emitter":)");

    Engine engine, cold;
    std::string error;
    PreparedScene frame, coldFrame;
    const Bundle previous(manifest(layer, "", "177"));
    const Bundle current(manifest(layer, "", "178"));
    check(!engine.load(previous.path, error) && !error.empty(), "schema 177 rejects Event Death");
    check(engine.load(current.path, error), error);
    prepared(engine, .624999, frame);
    check(frame.layers.size() == 1 && frame.layers[0].asset == 0,
          "Event Death waits until the parent expires");
    prepared(engine, .625, frame);
    check(frame.layers.size() == 2 && frame.layers[0].asset == 0 &&
          frame.layers[1].asset == 1 && std::abs(frame.layers[1].x - 99) < 1e-9 && frame.layers[1].y == 90,
          "Event Death starts at the parent's terminal position plus the child offset at exact expiry");
    prepared(engine, .875, frame);
    check(frame.layers.size() == 2 && frame.layers[1].asset == 1 && std::abs(frame.layers[1].x - 107) < 1e-9,
          "the child continues moving after its parent expires and a suppressed parent birth emits no child");
    const auto overlap = prepared(engine, 1.125, frame);
    check(frame.layers.size() == 3 && frame.layers[0].asset == 0 &&
          frame.layers[1].asset == 1 && std::abs(frame.layers[1].x - 115) < 1e-9 &&
          frame.layers[2].asset == 1 && std::abs(frame.layers[2].x - 99) < 1e-9,
          "children of distinct parent deaths overlap and draw in death order");
    prepared(engine, 1.625, frame);
    check(frame.layers.size() == 3 && frame.layers[0].asset == 0 &&
          std::abs(frame.layers[1].x - 115) < 1e-9 && std::abs(frame.layers[2].x - 99) < 1e-9,
          "each Event Death child expires on its own exact lifetime boundary");
    check(prepared(engine, 1.125, frame) == overlap, "rewind reproduces the Event Death children exactly");
    check(cold.loadSceneData(current.path, error), error);
    check(prepared(cold, 1.125, coldFrame) == overlap, "cold seek reconstructs Event Death from expired parents");

    auto worldParent = replace(parent, R"("periodUs":250000)", R"("periodUs":0,"burst":1)");
    worldParent = replace(worldParent, R"("poolLimit":1,)", "");
    auto worldLayer = replace(layer, parent, worldParent);
    worldLayer = replace(worldLayer, R"("mode":"eventdeath")", R"("mode":"eventdeath","worldSpace":true)");
    const Bundle world(replace(manifest(worldLayer + "," + sibling,
        "export function update(v){return new Vec3(engine.runtime<0.625?80:engine.runtime===0.625?160:240,90,0);}",
        "178"), R"("owner":"layer","node":1,"property":"origin")", R"("owner":"layer","node":0,"property":"origin")"));
    check(engine.load(world.path, error), error);
    check(engine.evaluateScene(.125, error), error);
    prepared(engine, .125, frame);
    check(engine.evaluateScene(.625, error), error);
    prepared(engine, .625, frame);
    check(frame.layers.size() == 2 && frame.layers[0].asset == 1 &&
          frame.layers[0].blend == "lighter" && std::abs(frame.layers[0].x - 179) < 1e-9,
          "world-space Event Death anchors at the root's transform at parent expiry");
    check(engine.evaluateScene(.875, error), error);
    prepared(engine, .875, frame);
    check(frame.layers.size() == 2 && frame.layers[0].blend == "lighter" &&
          std::abs(frame.layers[0].x - 187) < 1e-9,
          "world-space Event Death continues moving independently of its scripted root");
}

void checkEventDeathOrderWithVariableLifetimes() {
    auto parent = replace(emitter, R"("seed":4294967295,"startUs":125000,"periodUs":250000,"lifetimeUs":[1000000,1000000])",
        R"("seed":5,"startUs":125000,"periodUs":250000,"durationUs":490000,"lifetimeUs":[200000,800000])");
    parent = replace(parent, R"("fadeInUs":125000,"fadeOutUs":250000)", R"("fadeInUs":0,"fadeOutUs":0)");
    auto leaf = replace(emitter, R"("startUs":125000,"periodUs":250000)",
        R"("startUs":0,"periodUs":0,"burst":1)");
    leaf = replace(leaf, R"("fadeInUs":125000,"fadeOutUs":250000)", R"("fadeInUs":0,"fadeOutUs":0)");
    leaf = replace(leaf, R"([[32,0],[32,0]])", R"([[0,0],[0,0]])");
    const auto layer = replace(replace(sprite, emitter, parent), R"("emitter":)",
        R"("particleChildren":[{"asset":1,"blend":"lighter","mode":"eventdeath","scale":[1,1],"offset":[3,0],"emitter":)" +
        leaf + R"(}],"emitter":)");
    const Bundle bundle(manifest(layer, "", "178"));
    Engine engine;
    std::string error;
    PreparedScene frame;
    check(engine.load(bundle.path, error), error);

    // Seed 5 gives the first two parents lifetimes of 574851 and 256669 microseconds.
    // Their births are .125 and .375, so the second birth dies first at .631669.
    constexpr double secondTerminalX = 83 + 32 * .256669;
    constexpr double firstTerminalX = 83 + 32 * .574851;
    prepared(engine, .631669, frame);
    check(frame.layers.size() == 2 && frame.layers[0].asset == 0 &&
          frame.layers[1].asset == 1 && std::abs(frame.layers[1].x - secondTerminalX) < 1e-9,
          "the later parent birth triggers Event Death first at its sampled expiry");
    prepared(engine, .699851, frame);
    check(frame.layers.size() == 2 && frame.layers[0].asset == 1 && frame.layers[1].asset == 1 &&
          std::abs(frame.layers[0].x - secondTerminalX) < 1e-9 &&
          std::abs(frame.layers[1].x - firstTerminalX) < 1e-9,
          "Event Death draws overlapping children in expiry order when parent lifetimes vary");
}

void checkWorldSpaceEventSpawn() {
    const auto burst = replace(emitter, R"("periodUs":250000)", R"("periodUs":0,"burst":1)");
    auto parent = replace(burst, "[1000000,1000000]", "[500000,500000]");
    parent = replace(parent, "[[0,0],[0,0]]", "[[3,0],[3,0]]");
    const auto leaf = replace(replace(burst, R"("startUs":125000)", R"("startUs":0)"),
        "[[32,0],[32,0]]", "[[0,0],[0,0]]");
    const auto shortLeaf = replace(replace(leaf, "[1000000,1000000]", "[500000,500000]"),
        R"("seed":4294967295)", R"("seed":71)");
    const auto root = replace(sprite, emitter, parent);
    const auto layer = replace(root, R"("emitter":)",
        R"("particleChildren":[{"asset":1,"blend":"lighter","scale":[1,1],"worldSpace":true,"emitter":)" +
        leaf + R"(},{"asset":1,"blend":"lighter","scale":[1,1],"emitter":)" + shortLeaf + R"(}],"emitter":)");
    const auto scripted = [&](const std::string& emitterLayer, const std::string& version) {
        return replace(manifest(emitterLayer + "," + sibling,
            "export function update(v){const moved=engine.runtime>=0.25;"
            "thisLayer.angles=new Vec3(0,0,moved?90:0);return new Vec3(moved?160:80,90,0);}", version),
            R"("owner":"layer","node":1,"property":"origin")",
            R"("owner":"layer","node":0,"property":"origin")");
    };

    Engine engine;
    std::string error;
    PreparedScene frame;
    const Bundle previous(scripted(layer, "176"));
    const Bundle current(scripted(layer, "177"));
    const Bundle worldRoot(scripted(replace(layer, R"("particleChildren":)",
        R"("particleWorldSpace":true,"particleChildren":)"), "177"));
    const auto sample = [&](double time) {
        check(engine.evaluateScene(time, error), error);
        prepared(engine, time, frame);
    };
    check(!engine.load(previous.path, error) && !error.empty(), "schema 176 rejects a world-space Spawn child");
    check(engine.load(current.path, error), error);
    sample(.125);
    sample(.375);
    check(frame.layers.size() == 4 && frame.layers[0].x == 160 && frame.layers[0].y == 101 &&
          frame.layers[1].x == 83 && frame.layers[1].y == 90 && frame.layers[1].angle == 0 &&
          frame.layers[2].x == 160 && frame.layers[2].y == 93 && frame.layers[2].angle == 90,
          "world-space Spawn stays at the parent birth pose while the root and ordinary Spawn move and rotate");
    sample(.625);
    check(frame.layers.size() == 2 && frame.layers[0].asset == 1 && frame.layers[0].x == 83,
          "independent world-space Spawn retains the parent birth pose after the parent expires");
    check(engine.load(worldRoot.path, error), error);
    sample(.125);
    sample(.375);
    check(frame.layers.size() == 4 && frame.layers[0].x == 91 &&
          frame.layers[1].x == 83 && frame.layers[2].x == 83,
          "a world-space root also holds its own particle and ordinary Spawn at the birth pose");

    const auto controlledParent = replace(parent, R"("seed":)",
        R"("controlOrigin":{"space":"world","offset":[-60,30]},"seed":)");
    const Bundle worldControl(scripted(replace(layer, parent, controlledParent), "177"));
    check(engine.load(worldControl.path, error), error);
    sample(.125);
    sample(.375);
    check(frame.layers.size() == 4 && std::abs(frame.layers[1].x - 103) < 1e-9 &&
          std::abs(frame.layers[1].y - 120) < 1e-9,
          "a world control point is resolved in the Event Spawn birth transform");
}

void checkComposedSpriteTilt() {
    const auto burst = replace(emitter, R"("startUs":125000,"periodUs":250000)",
        R"("startUs":0,"periodUs":0,"burst":1)");
    const auto rolled = replace(burst, R"("seed":)",
        R"("style":{"radius":[0,0],"radialAxes":[1,1],"rotationDegrees":[90,90],"linkedSize":true,"lifetimeFade":[0,0],"warmupUs":0},"seed":)");
    const auto tilted = replace(rolled, R"("seed":)",
        R"("spriteTilt":{"rotation":[[60,0],[60,0]],"velocity":[[0,120],[0,120]],"acceleration":[0,0],"drag":0},"seed":)");
    const auto root = replace(sprite, emitter, rolled);
    const auto addChild = [](const std::string& layer, const std::string& mode, const std::string& leaf) {
        return replace(layer, R"("emitter":)", R"("particleChildren":[{"asset":1,"blend":"lighter","scale":[1,1],)" +
            mode + R"("emitter":)" + leaf + R"(}],"emitter":)");
    };
    const auto eventSpawn = addChild(root, "", burst);
    const auto tiltedRoot = replace(eventSpawn, rolled, tilted);
    const auto follow = [&](const std::string& leaf, const std::string& version) {
        return replace(manifest(addChild(root, R"("mode":"eventfollow","angle":90,)", leaf), "", version),
            R"("x":80,"y":90)", R"("x":80,"y":90,"scaleX":2,"scaleY":3)");
    };
    const auto world = replace(root, R"("emitter":)", R"("particleWorldSpace":true,"emitter":)");
    const auto tiltedWorld = replace(world, rolled, tilted);

    Engine engine;
    PreparedScene frame, baseline;
    std::string error;
    const auto checkComposition = [&](const std::string& plain, const std::string& composed,
                                     std::size_t tiltedIndex, std::size_t count,
                                     const std::array<double, 2>& right, const std::array<double, 2>& up) {
        const Bundle reference(plain);
        const Bundle source(composed);
        check(engine.loadSceneData(reference.path, error), error);
        prepared(engine, .5, baseline);
        check(engine.loadSceneData(source.path, error), error);
        const auto beginning = prepared(engine, 0, frame);
        const auto wire = prepared(engine, .5, frame);
        check(frame.layers.size() == count && baseline.layers.size() == count,
              "composed tilt preserves the prepared sprite count");
        for (std::size_t i = 0; i < count; ++i)
            check(frame.layers[i].asset == baseline.layers[i].asset &&
                  frame.layers[i].x == baseline.layers[i].x && frame.layers[i].y == baseline.layers[i].y,
                  "composed tilt preserves sprite ordering and centers");
        const auto& quad = frame.layers[tiltedIndex];
        check(quad.particleQuadBasis.has_value(), "composed tilt prepares a quad basis");
        const auto& basis = *quad.particleQuadBasis;
        for (std::size_t axis = 0; axis < 2; ++axis)
            check(std::abs(basis.right[axis] - right[axis]) < 1e-9 &&
                  std::abs(basis.up[axis] - up[axis]) < 1e-9,
                  "composed tilt projects Z, X and Y rotations in the sprite's affine frame");
        prepared(engine, .75, frame);
        check(prepared(engine, 0, frame) == beginning && prepared(engine, .5, frame) == wire,
              "composed tilt prepares identical bytes after rewind");
    };
    checkComposition(manifest(eventSpawn, "", "174"), manifest(tiltedRoot, "", "174"), 0, 2, {3, 2}, {-2, 0});
    checkComposition(follow(rolled, "174"), follow(tilted, "174"), 1, 2, {-4, 9}, {0, -6});
    checkComposition(manifest(world, "", "174"), manifest(tiltedWorld, "", "174"), 0, 1, {3, 2}, {-2, 0});
    for (const auto& fixture : {manifest(tiltedRoot, "", "173"), follow(tilted, "173"),
                               manifest(tiltedWorld, "", "173")}) {
        const Bundle previous(fixture);
        check(!engine.loadSceneData(previous.path, error) && !error.empty(),
              "schema 173 rejects composed Sprite Tilt");
    }
}

void checkEmitterProjection() {
    auto burst = replace(emitter, R"("startUs":125000,"periodUs":250000)",
        R"("startUs":0,"periodUs":0,"burst":1)");
    burst = replace(burst, R"("fadeInUs":125000,"fadeOutUs":250000)", R"("fadeInUs":0,"fadeOutUs":0)");
    const auto moving = replace(replace(burst, "[[0,0],[0,0]]", "[[6,8],[6,8]]"),
        "[[32,0],[32,0]]", "[[0,32],[0,32]]");
    const auto tilted = replace(moving, R"("seed":)",
        R"("spriteTilt":{"rotation":[[60,0],[60,0]],"velocity":[[0,0],[0,0]],"acceleration":[0,0],"drag":0},"seed":)");
    const auto layer = replace(sprite, emitter, tilted);
    const auto projection = [](const std::string& layer, const std::string& value) {
        return replace(layer, R"("emitter":)", R"("particleProjection":)" + value + R"(,"emitter":)");
    };
    const auto projected = projection(layer, "[-1.0471975511965976,0,1]");

    Engine engine;
    std::string error;
    PreparedScene frame;
    const Bundle source(manifest(projected, "", "176"));
    check(engine.loadSceneData(source.path, error), error);
    const auto beginning = prepared(engine, 0, frame);
    check(frame.layers.size() == 1 && std::abs(frame.layers[0].y - 94) < 1e-9,
          "emitter projection foreshortens the birth box's Y coordinate");
    const auto movingFrame = prepared(engine, .5, frame);
    check(frame.layers.size() == 1 && std::abs(frame.layers[0].x - 86) < 1e-9 &&
          std::abs(frame.layers[0].y - 102) < 1e-9,
          "emitter projection foreshortens Y motion around the layer origin");
    check(frame.layers[0].particleQuadBasis.has_value(), "emitter projection prepares a quad basis");
    const auto& basis = *frame.layers[0].particleQuadBasis;
    check(std::abs(basis.right[0] - 4) < 1e-9 && std::abs(basis.right[1]) < 1e-9 &&
          std::abs(basis.up[0]) < 1e-9 && std::abs(basis.up[1] - 4) < 1e-9,
          "opposing emitter and sprite X rotations restore the full sprite height");
    check(prepared(engine, 0, frame) == beginning && prepared(engine, .5, frame) == movingFrame,
          "emitter projection prepares identical bytes after rewind");

    const Bundle depthScaled(manifest(projection(layer, "[-1.0471975511965976,0,4]"), "", "176"));
    check(engine.loadSceneData(depthScaled.path, error), error);
    prepared(engine, .5, frame);
    check(frame.layers[0].particleQuadBasis && std::abs(frame.layers[0].particleQuadBasis->up[1] - 13) < 1e-9,
          "depth scale contributes before the object's tilt projects the sprite tangent");

    const auto leaf = replace(burst, "[[32,0],[32,0]]", "[[0,0],[0,0]]");
    const auto withChild = replace(projected, R"("emitter":)",
        R"("particleChildren":[{"asset":1,"blend":"lighter","scale":[1,1],"emitter":)" +
        leaf + R"(}],"emitter":)");
    const Bundle childSource(manifest(withChild, "", "176"));
    check(engine.loadSceneData(childSource.path, error), error);
    prepared(engine, .5, frame);
    check(frame.layers.size() == 2 && frame.layers[1].asset == 1 &&
          std::abs(frame.layers[1].x - 86) < 1e-9 && std::abs(frame.layers[1].y - 94) < 1e-9 &&
          !frame.layers[1].particleQuadBasis.has_value(),
          "Spawn child stays at the birth anchor with its own quad in the projected parent plane");

    const Bundle identity(manifest(projection(layer, "[0,0,4]"), "", "176"));
    const Bundle previous(manifest(projected, "", "175"));
    const Bundle singular(manifest(projection(layer, "[1.5707963267948966,0,4]"), "", "176"));
    const Bundle twoAxes(manifest(projection(layer, "[0.1,0.2,4]"), "", "176"));
    for (const auto* rejected : {&previous, &singular, &twoAxes, &identity})
        check(!engine.loadSceneData(rejected->path, error) && !error.empty(),
              "reject emitter projection with a previous schema, a singular axis, or other than one rotated axis");
}

void checkLargeVortex() {
    auto layer = replace(sprite, R"("seed":4294967295,"startUs":125000,"periodUs":250000,"lifetimeUs":[1000000,1000000])",
        R"("seed":462,"startUs":0,"periodUs":2000,"poolLimit":1000,"lifetimeUs":[8000000,16000000],"largeVortex":true)");
    layer = replace(layer, R"("seed":)",
        R"("vortex":{"target":{"space":"local","offset":[0,0]},"offset":[0,-1430],"distance":[0,0],"speed":[0,15],"centerForce":0},"seed":)");
    const Bundle source(manifest(layer, "", "164"));
    const Bundle previous(manifest(layer, "", "163"));
    const Bundle missingFlag(manifest(replace(layer, R"(,"largeVortex":true)", ""), "", "164"));
    const Bundle tooMany(manifest(replace(layer, R"("poolLimit":1000)", R"("poolLimit":1025)"), "", "164"));
    const Bundle farTooMuchMotion(manifest(replace(layer, "16000000", "18000000"), "", "164"));
    const Bundle wrongTarget(manifest(replace(layer, R"("space":"local")", R"("space":"pointer")"), "", "164"));
    const Bundle timed(manifest(replace(layer, R"("emitter":)", R"("particleControls":{"rate":1},"emitter":)"), "", "164"));
    const Bundle pair(manifest(layer + "," + replace(layer,R"("node":0)",R"("node":1)"), "", "164"));
    Engine engine;
    std::string error;
    check(engine.loadSceneData(source.path,error), error);
    PreparedScene frame;
    const auto initial = prepared(engine,18,frame);
    check(frame.layers.size() == 1000, "prewarm fills the large variable-lifetime pool");
    const auto next = prepared(engine,18.016667,frame);
    check(next != initial, "large vortex particles advance");
    check(prepared(engine,18,frame) == initial && prepared(engine,18.016667,frame) == next,
          "large vortex replay reproduces the prepared bytes after rewind");
    for (const auto* rejected : {&previous,&missingFlag,&tooMany,&farTooMuchMotion,&wrongTarget,&timed,&pair})
        check(!engine.loadSceneData(rejected->path,error) && !error.empty(), "reject out-of-profile large vortex");
    check(prepared(engine,18,frame) == initial, "failed large vortex loads preserve playback");
}

void checkDenseMotionBudget() {
    using namespace liveshell_particle2d;
    const char* reason = nullptr;
    Emitter sample;
    sample.extendedBudget = true;
    sample.fade_in_us = 0;
    sample.period_us = 100000;
    sample.lifetime_min_us = sample.lifetime_max_us = 1000000;
    sample.burst = 3;
    sample.controlForces.push_back({{ControlSpace::Local,{10,0}}, {0,0}, 30, 100});
    check(motion_tick_bound(sample, false, MotionBudget::Expanded) == 438,
          "exact bound counts the shared burst and distinct periodic births");
    std::array<Particle,12> particles;
    std::size_t live = 0, ticks = 0;
    check(evaluate(sample, 999999, particles.data(), particles.size(), live, reason), "evaluate at oldest age");
    for(std::size_t i=0;i<live;++i)ticks+=particles[i].age_us*60/1000000;
    check(ticks == 438, "exact bound reaches the maximum live age without counting expired births");
    sample.poolLimit = 4;
    sample.lifetime_min_us = 500000;
    check(motion_tick_bound(sample, false, MotionBudget::Expanded) == 230,
          "skipped births in saturated variable-lifetime pools still charge by slot spacing");

    sample.poolLimit.reset();
    sample.burst = 0;
    sample.denseEmission = true;
    sample.period_us = 40000;
    sample.lifetime_min_us = 3300000;
    sample.lifetime_max_us = 11000000;
    check(motion_tick_bound(sample, false, MotionBudget::Expanded) == 90915 &&
          !valid(sample, reason) && valid(sample, reason, false, MotionBudget::Expanded),
          "high-work planar control force requires the expanded bound");
    check(!valid(sample, reason, true, MotionBudget::Expanded), "world anchors keep the legacy bound");
    sample.turbulence = Turbulence{{10,10},{0,0},.1,0,{1,1}};
    check(!valid(sample, reason, false, MotionBudget::Expanded), "turbulence keeps the legacy bound even with caching");

    auto dense = replace(sprite, R"("periodUs":250000,"lifetimeUs":[1000000,1000000])",
        R"("periodUs":40000,"lifetimeUs":[3300000,11000000])");
    dense = replace(dense, R"("seed":)",
        R"("controlForces":[{"target":{"space":"local","offset":[10,0]},"origin":[0,0],"strength":30,"distance":100}],"seed":)");
    const Bundle legacy(manifest(dense, "", "114"));
    const Bundle expanded(manifest(dense, "", "115"));
    const Bundle excessive(manifest(dense + "," + replace(dense, R"("node":0)", R"("node":1)"), "", "115"));
    Engine engine;
    std::string error;
    check(!engine.loadSceneData(legacy.path,error) && error.find("motion step budget") != std::string::npos,
          "schema 114 keeps the old motion budget");
    check(engine.loadSceneData(expanded.path,error), error);
    PreparedScene frame;
    const auto wire=prepared(engine,4,frame);
    check(frame.layers.size()>64, "schema 115 runs the dense root through normal preparation");
    prepared(engine,4.017,frame);
    check(prepared(engine,4,frame)==wire, "expanded effect reproduces prepared output after a seek");
    check(!engine.loadSceneData(excessive.path,error) && error.find("turbulence step budget") != std::string::npos &&
          prepared(engine,4,frame)==wire, "the expanded aggregate bound rejects two dense roots");

    const std::string force =
        R"("controlForces":[{"target":{"space":"local","offset":[10,0]},"origin":[0,0],"strength":30,"distance":100}],"seed":)";
    const std::string turbulence =
        R"("turbulence":{"speed":[120,120],"phase":[0,0],"scale":0.5,"timeScale":0,"mask":[1,1]},"seed":)";
    const auto motionBurst = [&](int count, int lifetimeUs, const std::string& motion) {
        const auto life = std::to_string(lifetimeUs);
        auto layer = replace(sprite, R"("periodUs":250000,"lifetimeUs":[1000000,1000000])",
            R"("periodUs":0,"burst":)" + std::to_string(count) + R"(,"lifetimeUs":[)" + life + "," + life + "]");
        layer = replace(layer, R"("fadeInUs":125000,"fadeOutUs":250000)", R"("fadeInUs":0,"fadeOutUs":0)");
        return replace(layer, R"("seed":)", motion);
    };
    // Each turbulence root reserves 128 * 192 ticks. The cached root adds 128 * 768 ticks.
    const auto restricted = motionBurst(128, 3200000, turbulence);
    const auto restrictedPair = restricted + "," + replace(restricted, R"("node":0)", R"("node":1)");
    const auto combined = restrictedPair + "," + motionBurst(128, 12800001, force);
    const auto checkBoundary = [&](const std::string& layers, const std::string& overflowMotion,
                                   std::size_t expectedParticles) {
        const Bundle previous(manifest(layers, "", "140"));
        const Bundle current(manifest(layers, "", "141"));
        const Bundle over(manifest(layers + "," + motionBurst(1, 16668, overflowMotion), "", "141"));
        check(!engine.loadSceneData(previous.path, error) && error == "Particle turbulence step budget exceeded",
              "schema 140 rejects the higher aggregate motion boundary");
        check(engine.loadSceneData(current.path, error), error);
        const auto boundaryWire = prepared(engine, .125, frame);
        check(frame.layers.size() == expectedParticles,
              "schema 141 prepares all bursts at the aggregate motion boundary");
        check(!engine.loadSceneData(over.path, error) && error == "Particle turbulence step budget exceeded",
              "schema 141 rejects one extra aggregate motion tick");
        check(prepared(engine, .125, frame) == boundaryWire,
              "rejecting aggregate motion overflow preserves the active scene");
    };
    checkBoundary(restrictedPair, turbulence, 256);
    checkBoundary(combined, force, 384);
    for (const auto& layer : {motionBurst(128, 4283334, turbulence), motionBurst(128, 17083335, force)}) {
        const Bundle overEmitter(manifest(layer, "", "141"));
        check(!engine.loadSceneData(overEmitter.path, error) && error == "Particle motion step budget exceeded",
              "schema 141 retains the per-emitter motion limits");
    }
}
void checkRootWorldSpace() {
    using namespace liveshell_layers;
    const Canvas asset(1, 1);
    const std::vector<const Canvas*> assets{&asset};
    Scene source;
    source.width = 320;
    source.height = 180;
    source.nodes.resize(2);
    source.nodes[0].x = 80;
    source.nodes[0].y = 90;
    source.nodes[1].parent = 0;
    source.nodes[1].x = 10;

    Layer world;
    world.node = 1;
    world.width = world.height = 1;
    auto& emitter = world.emitter.emplace();
    emitter.extendedBudget = true;
    emitter.period_us = 250000;
    emitter.lifetime_min_us = emitter.lifetime_max_us = 1000000;
    emitter.fade_in_us = 0;
    emitter.velocity = {{32, 0}, {32, 0}};
    world.particleWorldSpace = true;
    auto local = world;
    local.particleWorldSpace = false;
    source.layers = {world, local};

    ParticlePlayback playback;
    PreparedScene frame;
    std::string error;
    const auto sample = [&](double time) {
        const bool ready = prepare(frame, source, assets, 320, 180, time, error,
                                   PrepareTarget::Software, nullptr, &playback);
        check(ready, error);
        std::vector<double> positions;
        for (const auto& quad : frame.layers) {
            check(quad.particleSprite && !quad.particleWorldSpace && !quad.emitter,
                  "root world-space control is cleared from prepared particle quads");
            positions.push_back(quad.x);
        }
        return positions;
    };

    check(sample(0) == std::vector<double>{90, 90}, "both roots launch from the composed node pose");
    source.nodes[0].x = 160;
    const std::vector<double> moved{98, 170, 178, 170};
    check(sample(.25) == moved, "old world particle keeps its birth pose while local particles move with the root");
    check(sample(.25) == moved, "repeated preparation preserves world-space particle positions");
    source.cameraX = 12;
    check(sample(.25) == std::vector<double>{86, 158, 166, 158},
          "the current camera shifts particles from both birth poses");
    source.nodes[0].x = 180;
    check(sample(.25) == std::vector<double>{86, 178, 186, 178},
          "updating a sample at the same time replaces that birth pose");
    check(sample(0) == std::vector<double>{178, 178}, "a backward seek starts with a fresh birth pose");
    source.nodes[0].x = 220;
    check(sample(.375) == std::vector<double>{190, 182, 230, 222},
          "a birth between frames uses the most recent preceding root pose");

    source.cameraX = 0;
    source.nodes[0].x = 50;
    world.node = 0;
    world.emitter->rope = liveshell_particle2d::Rope{};
    world.emitter->rope->trailSeconds = 1;
    source.layers = {world};
    playback.clear();
    check(prepare(frame, source, assets, 320, 180, 0, error,
                  PrepareTarget::Gpu, nullptr, &playback), error);
    source.nodes[0].x = 230;
    check(prepare(frame, source, assets, 320, 180, .25, error,
                  PrepareTarget::Gpu, nullptr, &playback), error);
    check(prepare(frame, source, assets, 320, 180, .375, error,
                  PrepareTarget::Gpu, nullptr, &playback), error);
    check(frame.layers.size() == 1 && frame.layers.front().particleRibbon &&
          !frame.layers.front().particleWorldSpace, "world-space trails share one prepared ribbon");
    bool oldTrail = false, newTrail = false;
    for (const auto& vertex : frame.geometry.front().vertices) {
        oldTrail |= vertex.x >= 49 && vertex.x <= 63;
        newTrail |= vertex.x >= 229 && vertex.x <= 235;
    }
    check(oldTrail && newTrail, "each rope trail uses its particle's own birth transform");
}
void checkParticlePerspective() {
    using namespace liveshell_layers;
    const Canvas asset(1, 1);
    const std::vector<const Canvas*> assets{&asset};
    Scene scene;
    scene.width=scene.height=1000;
    Layer source;
    source.x=600;source.y=500;
    source.width=source.height=1;
    auto& emitter=source.emitter.emplace();
    emitter.extendedBudget=true;
    emitter.period_us=10000000;
    emitter.lifetime_min_us=emitter.lifetime_max_us=3000000;
    auto& depth=emitter.perspective.emplace();
    depth.position={500,500};
    depth.velocity={500,500};
    depth.fov=90;
    scene.layers={source};
    PreparedScene frame;
    std::string error;
    const auto sample=[&](double seconds){
        check(prepare(frame,scene,assets,320,180,seconds,error),error);
    };
    sample(0.);
    check(frame.layers.size()==1&&std::abs(frame.layers[0].x-600)<1e-9&&
          std::abs(frame.layers[0].scaleX-1)<1e-9,"initial perspective position and size");
    sample(.5);
    check(frame.layers.size()==1&&std::abs(frame.layers[0].x-700)<1e-9&&
          std::abs(frame.layers[0].scaleY-2)<1e-9,"forward depth motion enlarges and displaces the screen quad");
    sample(1.);
    check(frame.layers.empty(),"particles crossing the camera plane are clipped");
    scene.layers[0].emitter->perspective->far=400;
    sample(0.);
    check(frame.layers.empty(),"particles outside the far plane are clipped");

    auto& oscillating=*scene.layers[0].emitter;
    oscillating.perspective->far=10000;
    oscillating.perspective->velocity={0,0};
    oscillating.perspective->positionWaveDepth=.5;
    auto& oscillator=oscillating.oscillatePosition.emplace();
    oscillator.frequency={1,1};oscillator.scale={100,100};oscillator.phase={0,0};oscillator.mask={0,0};
    sample(0.);
    check(frame.layers.size()==1&&std::abs(frame.layers[0].scaleX-1)<1e-9,
          "depth oscillator has zero offset at birth");
    sample(1.5);
    check(frame.layers.size()==1&&std::abs(frame.layers[0].scaleX-5./6)<1e-9&&
          std::abs(frame.layers[0].x-(500+100*5./6))<1e-9,
          "depth oscillator changes projected position and size at half life");
    oscillating.perspective->far=550;
    sample(1.5);
    check(frame.layers.empty(),"depth oscillation is applied before far-plane clipping");

    const auto layer=replace(sprite,R"("seed":)",R"("perspective":{"position":[100,100],"inset":[0,0,0],"velocity":[10,10],"gravity":2,"radialAxis":0,"radialSign":0,"origin":1,"scale":1,"fov":90,"near":0.01,"far":10000},"seed":)");
    const Bundle current(manifest(layer,"","123")),previous(manifest(layer,"","122"));
    Engine engine;
    check(engine.load(current.path,error),error);
    check(!prepared(engine,.25,frame).empty()&&frame.layers.size()==1&&
        frame.layers[0].particleSprite,"schema 123 prepares perspective data through the source loader");
    check(!engine.load(previous.path,error),"older source schemas reject perspective data");
    const auto depthLayer=replace(layer,R"("far":10000},"seed":)",
        R"("far":10000,"positionWaveDepth":-0.5},"oscillatePosition":{"frequency":[1,1],"scale":[100,100],"phase":[0,0],"mask":[0,0]},"seed":)");
    const Bundle depthCurrent(manifest(depthLayer,"","127")),depthPrevious(manifest(depthLayer,"","126"));
    check(engine.load(depthCurrent.path,error)&&!prepared(engine,.25,frame).empty(),
          "schema 127 admits oscillating depth through the ordinary source loader");
    check(!engine.load(depthPrevious.path,error),"schema 126 rejects depth oscillator fields");
}
void checkProjectedParticleForces() {
    auto projected = replace(sprite, "[[32,0],[32,0]]", "[[0,0],[0,0]]");
    projected = replace(projected, R"("periodUs":250000)", R"("periodUs":500000)");
    projected = replace(projected, R"("seed":)",
        R"("perspective":{"position":[100,100],"inset":[0,0,0],"velocity":[10,10],"gravity":2,"radialAxis":0,"radialSign":0,"origin":1,"scale":1,"fov":90,"near":0.01,"far":10000},"seed":)");
    constexpr double sampleTime = .375;
    const Bundle baseline(manifest(projected, "", "127"));
    Engine engine;
    PreparedScene frame, decoded;
    std::string error;
    check(engine.load(baseline.path, error), error);
    auto currentWire = prepared(engine, sampleTime, frame);
    check(frame.layers.size() == 1 && frame.layers[0].particleSprite, "projected force fixture prepares one sprite");
    const auto unforced = frame.layers[0];
    constexpr double age = .25;
    constexpr double step = 1. / 60.;
    constexpr double gravityWeight = step * step * (14 * 15 / 2);
    constexpr double depth = 1 + 100 + 10 * age + 2 * gravityWeight;
    check(std::abs(unforced.scaleX - 90 / (1000 - depth)) < 1e-12,
          "the projected fixture has the expected analytically animated depth");

    struct ForceCase {
        const char* field;
        const char* json;
        double upperDisplacement;
    };
    const ForceCase forces[] = {
        {"turbulence", R"({"speed":[120,120],"phase":[0,0],"scale":0.002,"timeScale":0.01,"mask":[1,0]})", 4},
        {"turbulentVelocity", R"({"speed":[100,100],"phase":[0,0],"scale":0,"timeScale":1,"forward":[0,1],"offset":0})", 26},
        {"controlForces", R"([{"target":{"space":"local","offset":[20,0]},"origin":[0,0],"strength":80,"distance":64}])", 3},
        {"vortex", R"({"target":{"space":"local","offset":[-10,0]},"offset":[0,0],"distance":[4,12],"speed":[120,0],"centerForce":60})", 5},
    };
    for (const auto& force : forces) {
        const std::string name = force.field;
        const auto layer = replace(projected, R"("seed":)", "\"" + name + "\":" + force.json + R"(,"seed":)");
        const Bundle previous(manifest(layer, "", "127")), current(manifest(layer, "", "128"));
        check(!engine.load(previous.path, error) && !error.empty(), "schema 127 rejects projected " + name);
        check(prepared(engine, sampleTime, frame) == currentWire, "rejected projected " + name + " preserves playback");
        check(engine.load(current.path, error), error);
        prepared(engine, .25, frame);
        currentWire = prepared(engine, sampleTime, frame);
        check(frame.layers.size() == 1 && frame.layers[0].particleSprite, "schema 128 prepares projected " + name);
        const auto& particle = frame.layers[0];
        const double dx = (particle.x - unforced.x) / unforced.scaleX;
        const double dy = (particle.y - unforced.y) / unforced.scaleY;
        check(std::hypot(dx, dy) > 1e-6 && std::hypot(dx, dy) < force.upperDisplacement,
              "projected " + name + " applies bounded XY displacement");
        check(particle.scaleX == unforced.scaleX && particle.scaleY == unforced.scaleY,
              "projected " + name + " preserves analytical depth");
        if (name == "turbulentVelocity")
            check(std::abs(dx) < 1e-10 && std::abs(dy - 100 * age) < 1e-10,
                  "projected turbulent launch follows its fixed forward direction and speed");
        if (name == "controlForces") {
            check(std::abs(dx - 80 * gravityWeight) < 1e-10 && std::abs(dy) < 1e-10,
                  "projected attraction applies fixed-step impulses toward its local target");
        }
        check(liveshell_prepared::decode_scene(currentWire.data(), currentWire.size(), engine.sceneAssetCount(), decoded, error), error);
        check(decoded.layers.size() == 1 && decoded.layers[0].x == particle.x && decoded.layers[0].y == particle.y &&
              decoded.layers[0].scaleX == particle.scaleX && decoded.layers[0].scaleY == particle.scaleY,
              "projected " + name + " survives prepared transport");
        prepared(engine, .5, frame);
        check(prepared(engine, sampleTime, frame) == currentWire, "projected " + name + " rewinds deterministically");
    }
}

void checkProjectedParticleParent() {
    const auto layer = replace(sprite, R"("seed":)",
        R"("perspective":{"position":[500,500],"inset":[0,0,0],"velocity":[0,0],"gravity":0,"radialAxis":0,"radialSign":0,"origin":0,"scale":1,"fov":90,"near":0.01,"far":10000},"seed":)");
    const auto parented = [&](const char* version) {
        return replace(manifest(layer, "", version),
            R"({"parent":-1,"x":80,"y":90},{"parent":-1,"x":240,"y":90})",
            R"({"parent":1,"x":12,"y":7},{"parent":-1,"x":170,"y":75,"angle":90})");
    };
    const Bundle current(parented("129")), previous(parented("128"));
    const Bundle hidden(replace(parented("129"), R"("angle":90})", R"("angle":90,"visible":false})"));
    Engine engine;
    PreparedScene frame;
    std::string error;
    check(engine.load(current.path, error), error);
    const auto wire = prepared(engine, .25, frame);
    check(frame.layers.size() == 1 && frame.layers[0].particleSprite && frame.layers[0].visible,
          "schema 129 prepares a projected sprite with a visible scene parent");
    // The parent rotates the local position and the four pixels of particle travel into screen Y.
    constexpr double lens = 90. / 500.;
    const auto& particle = frame.layers[0];
    check(std::abs(particle.x - (160 + 3 * lens)) < 1e-10 &&
          std::abs(particle.y - (90 + lens)) < 1e-10 && particle.angle == 90,
          "projected particles inherit the scene parent's translation and Z rotation before lens projection");
    check(!engine.load(previous.path, error) && error.find("schema 129") != std::string::npos,
          "schema 128 rejects a projected sprite with a scene parent");
    check(prepared(engine, .25, frame) == wire, "rejected projected parent preserves playback");
    check(engine.load(hidden.path, error), error);
    prepared(engine, .25, frame);
    for (const auto& layer : frame.layers)
        check(!layer.visible, "a hidden scene parent hides its projected particles");
}

void checkProjectedStaticParticleChildren() {
    const std::string parentPerspective =
        R"("perspective":{"position":[245,245],"inset":[0,0,0],"velocity":[0,0],"gravity":0,"radialAxis":0,"radialSign":0,"origin":10,"scale":2,"fov":60,"near":0.01,"far":10000},)";
    const std::string childPerspective = replace(
        replace(parentPerspective, "[245,245]", "[120,120]"), R"("velocity":[0,0])", R"("velocity":[100,100])");
    const auto parent = replace(sprite, R"("seed":)", parentPerspective + R"("seed":)");
    auto leaf = replace(emitter, R"("startUs":125000,"periodUs":250000)", R"("startUs":0,"periodUs":0,"burst":1)");
    leaf = replace(leaf, R"("seed":)",
        childPerspective +
        R"("style":{"radius":[0,0],"radialAxes":[1,1],"rotationDegrees":[0,0],"warmupUs":125000,"lifetimeFade":[0,0],"linkedSize":false},"seed":)");
    const auto layer = replace(parent, R"("emitter":)",
        R"("particleChildren":[{"mode":"static","asset":1,"blend":"lighter","offset":[12,8],"angle":90,"scale":[2,1],"emitter":)" +
        leaf + R"(}],"emitter":)");
    const Bundle current(manifest(layer, "", "139")), previous(manifest(layer, "", "138"));
    Engine engine;
    PreparedScene frame, decoded;
    std::string error;
    check(engine.load(current.path, error), error);
    prepared(engine, .124999, frame);
    check(frame.layers.empty(), "projected Static children wait for their parent to activate");
    const double focal = 90. / std::tan(std::acos(-1.) / 6.);
    const auto checkChild = [&](double age) {
        check(frame.layers.size() == 2 && frame.layers[0].asset == 0 && frame.layers[1].asset == 1,
              "schema 139 prepares both projected root and Static child");
        const auto& child = frame.layers[1];
        const double lens = focal / (1000. - (250. + 200. * age));
        check(child.particleSprite && child.blend == "lighter" && child.angle == 90 &&
              std::abs(child.x - (160. - 68. * lens)) < 1e-10 &&
              std::abs(child.y - (90. + (8. + 64. * age) * lens)) < 1e-10 &&
              std::abs(child.scaleX - 2. * lens) < 1e-10 && std::abs(child.scaleY - lens) < 1e-10,
              "projected Static child uses its own depth and local motion with the authored link transform");
    };
    prepared(engine, .125, frame);
    checkChild(.125);
    const auto wire = prepared(engine, .25, frame);
    checkChild(.25);
    check(std::abs(frame.layers[0].scaleX - focal / 500.) < 1e-10,
          "projected parent retains its independent depth");
    check(liveshell_prepared::decode_scene(wire.data(), wire.size(), 2, decoded, error) &&
          decoded.layers.size() == 2 && decoded.layers[1].x == frame.layers[1].x &&
          decoded.layers[1].y == frame.layers[1].y && decoded.layers[1].scaleX == frame.layers[1].scaleX,
          "projected Static child geometry survives prepared transport");
    prepared(engine, .5, frame);
    check(!engine.load(previous.path, error) &&
          error.find("Projected Static particle children require schema 139") != std::string::npos,
          "schema 138 rejects projected Static children");
    check(prepared(engine, .25, frame) == wire, "projected Static child rewinds after a rejected load");

    const auto noWarmup = replace(layer, R"("warmupUs":125000)", R"("warmupUs":0)");
    for (const auto& invalid : {
            replace(noWarmup, R"("mode":"static",)", R"("mode":"eventfollow",)"),
            replace(noWarmup, R"("mode":"static",)", ""),
            replace(layer, childPerspective, replace(childPerspective, R"("fov":60)", R"("fov":90)")),
            replace(layer, childPerspective, replace(childPerspective, R"("origin":10)", R"("origin":11)"))}) {
        const Bundle rejected(manifest(invalid, "", "139"));
        check(!engine.load(rejected.path, error) && !error.empty(),
              "projected children require a Static link, inherited depth transform and the parent camera");
    }
    const Bundle clipped(manifest(
        replace(layer, childPerspective, replace(childPerspective, "[120,120]", "[550,550]")), "", "139"));
    check(engine.load(clipped.path, error), error);
    prepared(engine, .25, frame);
    check(frame.layers.size() == 1 && frame.layers[0].asset == 0,
          "a projected child behind the camera is clipped independently of its parent");
}

void checkDenseSpriteTrails() {
    auto trail = replace(sprite, R"("seed":)",
        R"("trail":{"length":0.25,"minLength":2,"maxLength":16},"poolLimit":1024,"seed":)");
    trail = replace(trail, R"("periodUs":250000)", R"("periodUs":800)");
    trail = replace(trail, R"("fadeInUs":125000,"fadeOutUs":250000)", R"("fadeInUs":0,"fadeOutUs":0)");
    const auto second = replace(trail, R"("asset":0,"node":0)", R"("asset":1,"node":1)");
    const auto pair = trail + "," + second;
    Engine engine;
    std::string error;
    const Bundle dense(manifest(pair, "", "124"));
    check(engine.load(dense.path, error), error);
    PreparedScene frame, decoded;
    const auto wire = prepared(engine, 1.0625, frame);
    check(frame.layers.size() == 2048, "schema 124 prepares 1024 trail quads per root");
    check(liveshell_prepared::decode_scene(wire.data(), wire.size(), engine.sceneAssetCount(), decoded, error), error);
    check(decoded.layers.size() == frame.layers.size(), "all dense trail quads survive prepared transport");
    for (std::size_t i = 0; i < decoded.layers.size(); ++i) {
        const auto& layer = decoded.layers[i];
        check(layer.particleSprite && !layer.particleRibbon && layer.asset == (i < 1024 ? 0 : 1),
              "prepared transport preserves independent root sprite runs");
    }

    auto legacyTrail = replace(trail, R"("periodUs":800)", R"("periodUs":1000)");
    legacyTrail = replace(legacyTrail, R"("poolLimit":1024)", R"("poolLimit":256)");
    legacyTrail = replace(legacyTrail, R"([1000000,1000000])", R"([256000,256000])");
    const Bundle legacy(manifest(legacyTrail, "", "123"));
    check(engine.load(legacy.path, error), error);
    prepared(engine, 1.0625, frame);
    check(frame.layers.size() == 256, "schema 123 still prepares its 256-quad trail limit");
    const Bundle fastest(manifest(replace(trail, R"("periodUs":800)", R"("periodUs":500)"), "", "124"));
    check(engine.load(fastest.path, error), error);
    const auto fastestWire = prepared(engine, 1.0625, frame);
    check(frame.layers.size() == 1024, "schema 124 accepts trail births at 2000 Hz");

    for (const auto& invalid : {
             manifest(replace(trail, R"("periodUs":800)", R"("periodUs":1000)"), "", "123"),
             manifest(replace(legacyTrail, R"("periodUs":1000)", R"("periodUs":800)"), "", "123"),
             manifest(replace(trail, R"("periodUs":800)", R"("periodUs":499)"), "", "124"),
             manifest(replace(trail, R"("poolLimit":1024)", R"("poolLimit":1025)"), "", "124"),
             manifest(replace(trail, R"([1000000,1000000])", R"([900000,1000000])"), "", "124"),
             manifest(pair + "," + sprite, "", "124"),
         }) {
        const Bundle rejected(invalid);
        check(!engine.load(rejected.path, error) && !error.empty(), "dense trail budget or schema violation is rejected");
    }
    check(prepared(engine, 1.0625, frame) == fastestWire, "rejected trail budgets preserve the current scene");
}

void checkExpandedAnalyticalTrails() {
    using namespace liveshell_particle2d;
    auto trail = replace(sprite, R"("startUs":125000,"periodUs":250000,"lifetimeUs":[1000000,1000000])",
        R"("startUs":0,"periodUs":33,"rateHz":30000,"lifetimeUs":[240000,280000])");
    trail = replace(trail, R"("fadeInUs":125000,"fadeOutUs":250000)", R"("fadeInUs":0,"fadeOutUs":0)");
    trail = replace(trail, R"("seed":)",
        R"("trail":{"length":0.25,"minLength":2,"maxLength":16},"poolLimit":4096,"seed":)");
    const auto smallerTrail = replace(trail, R"("poolLimit":4096)", R"("poolLimit":1024)");
    const auto overLimit = replace(trail, R"("poolLimit":4096)", R"("poolLimit":4097)");
    const auto burst = replace(sprite, R"("periodUs":250000)", R"("periodUs":0,"burst":1)");
    const auto forced = replace(trail, R"("seed":)",
        R"("turbulence":{"speed":[1,1],"phase":[0,0],"scale":0.5,"timeScale":0.3,"mask":[1,1]},"seed":)");
    const auto scene = [](const std::vector<std::string>& sources, const std::string& version) {
        std::string layers, nodes;
        for (std::size_t index = 0; index < sources.size(); ++index) {
            if (index) { layers += ','; nodes += ','; }
            layers += replace(sources[index], R"("node":0)", R"("node":)" + std::to_string(index));
            nodes += R"({"parent":-1,"x":80,"y":90})";
        }
        return replace(manifest(layers, "", version),
            R"({"parent":-1,"x":80,"y":90},{"parent":-1,"x":240,"y":90})", nodes);
    };

    Engine engine;
    std::string error;
    const auto reject = [&](const std::string& source, const char* reason, const char* expected = "") {
        const Bundle bundle(source);
        check(!engine.loadSceneData(bundle.path, error) && !error.empty() &&
              error.find(expected) != std::string::npos, reason);
    };
    reject(manifest(trail, "", "171"), "schema 171 rejects a 4096-slot exact trail");
    reject(manifest(overLimit, "", "172"), "schema 172 rejects a 4097-slot exact trail");
    reject(manifest(forced, "", "172"), "integrated motion cannot use expanded analytical trail capacity");
    reject(scene({smallerTrail, smallerTrail, smallerTrail, smallerTrail, smallerTrail}, "172"),
          "a scene without an expanded trail retains the 4096-particle budget",
          "above 4096 requires a large analytical trail emitter");
    reject(scene({trail, trail, burst}, "172"),
          "a scene with expanded trails rejects an additional particle beyond 8192",
          "particle candidate budget exceeded");

    const Bundle single(manifest(trail, "", "172"));
    check(engine.loadSceneData(single.path, error), error);
    PreparedScene frame;
    const auto saturated = prepared(engine, .2, frame);
    check(frame.layers.size() == max_large_analytical_trail_particles,
          "schema 172 prepares all 4096 variable-lifetime trail slots under saturation");
    const auto forward = prepared(engine, .32, frame);
    check(forward != saturated, "trail geometry changes as the saturated pool turns over");
    check(prepared(engine, .2, frame) == saturated &&
          prepared(engine, .32, frame) == forward,
          "expanded saturated trail restores prepared bytes after rewind and forward replay");

    Engine cold;
    check(cold.loadSceneData(single.path, error), error);
    check(prepared(cold, .32, frame) == forward,
          "a cold seek matches forward playback within the expanded trail replay budget");

    const Bundle pair(scene({trail, trail}, "172"));
    check(engine.loadSceneData(pair.path, error), error);
    const auto wire = prepared(engine, .2, frame);
    check(frame.layers.size() == max_prepared_particles, "two expanded trails prepare 8192 particles");
    PreparedScene decoded;
    check(liveshell_prepared::decode_scene(wire.data(), wire.size(), engine.sceneAssetCount(), decoded, error) &&
          decoded.layers.size() == max_prepared_particles, "8192 analytical trail particles survive transport");
}

void checkExpandedAnalyticalSprites() {
    const auto fast = replace(sprite, R"("periodUs":250000)", R"("periodUs":4000)");
    const auto large = replace(fast, R"([1000000,1000000])", R"([5000000,5000000])");
    const auto small = replace(fast, R"([1000000,1000000])", R"([2000000,2000000])");
    const auto scene = [](const std::vector<std::string>& sources, const std::string& version) {
        std::string layers, nodes;
        for (size_t index = 0; index < sources.size(); ++index) {
            if (index) { layers += ','; nodes += ','; }
            layers += replace(sources[index], R"("node":0)", R"("node":)" + std::to_string(index));
            nodes += R"({"parent":-1,"x":80,"y":90})";
        }
        return replace(manifest(layers, "", version),
            R"({"parent":-1,"x":80,"y":90},{"parent":-1,"x":240,"y":90})", nodes);
    };
    Engine engine;
    std::string error;
    const Bundle original(scene({large,large,large}, "147"));
    check(engine.load(original.path, error), error);
    PreparedScene frame, decoded;
    const auto wire = prepared(engine, 5.5, frame);
    check(frame.layers.size() == 3750, "schema 147 keeps three independent 1250-sprite schedules");
    check(liveshell_prepared::decode_scene(wire.data(), wire.size(), engine.sceneAssetCount(), decoded, error) &&
          decoded.layers.size() == 3750, "large analytical sprite frame survives transport");
    const auto brief = replace(large, R"([5000000,5000000])", R"([4999999,5000000])");
    const auto forced = replace(large, R"("seed":)",
        R"("turbulence":{"phase":[0,0],"speed":[1,1],"scale":1,"timeScale":1,"mask":[1,0]},"seed":)");
    const auto excessive = replace(large, R"([5000000,5000000])", R"([5120001,5120001])");
    for (const auto& invalid : {scene({large}, "146"), scene({brief}, "147"),
             scene({forced}, "147"), scene({excessive}, "147"),
             scene({small,small,small,small,small}, "147"), scene({large,large,large,small}, "147")}) {
        const Bundle rejected(invalid);
        check(!engine.load(rejected.path, error) && !error.empty(),
              "analytical sprite capacity is schema-gated and preserves replay and scene bounds");
    }
    prepared(engine, 7, frame);
    check(prepared(engine, 5.5, frame) == wire, "large analytical sprite preparation rewinds exactly");
    const auto variable = replace(fast, R"([1000000,1000000])", R"([3999999,4000000])");
    const Bundle variableOld(scene({variable}, "159"));
    check(!engine.load(variableOld.path, error), "older schemas keep the variable-lifetime particle limit");
    const auto saturated = replace(variable, R"("seed":)", R"("poolLimit":999,"seed":)");
    const Bundle saturatedBundle(scene({saturated}, "160"));
    check(!engine.load(saturatedBundle.path, error), "large saturated variable pools still need bounded replay");
    const auto controlledVariable = replace(variable, R"("emitter":)",
        R"("particleControls":{"size":1.5},"emitter":)");
    const Bundle variableBundle(scene({controlledVariable,variable,variable}, "160"));
    check(engine.load(variableBundle.path, error), error);
    const auto variableWire = prepared(engine, 4.125, frame);
    check(frame.layers.size() == 3000, "three independent variable-lifetime emitters prepare 1000 sprites each");
    check(frame.layers.front().width == 6, "variable-lifetime sprites retain live appearance controls");
    check(liveshell_prepared::decode_scene(variableWire.data(), variableWire.size(), engine.sceneAssetCount(), decoded, error) &&
          decoded.layers.size() == 3000, "variable-lifetime sprites survive prepared transport");
    prepared(engine, 7, frame);
    check(prepared(engine, 4.125, frame) == variableWire, "large variable-lifetime sprite preparation rewinds exactly");
    const Bundle hidden(replace(scene({large,large}, "147"), R"("x":80,"y":90})",
        R"("x":80,"y":90,"visible":false})"));
    check(engine.load(hidden.path, error), error);
    prepared(engine, 5.5, frame);
    check(frame.layers.size() == 1250, "hidden analytical roots reserve capacity but produce no quads");
}
} // namespace

int main() {
    checkLiveParticleAppearance();
    checkLiveParticleTiming();
    checkLiveParticleAudio();
    checkLiveParticleRateCeiling();
    checkFullParticleSheet();
    checkExpandedPlanarSpriteLimits();
    checkLegacyParticleMaterial();
    checkStockParticleRasterControls();
    std::string error;
    checkEmitterVisibility();
    checkRootWorldSpace();
    checkParticlePerspective();
    checkProjectedParticleForces();
    checkProjectedParticleParent();
    checkProjectedStaticParticleChildren();
    checkDenseSpriteTrails();
    checkExpandedAnalyticalSprites();
    checkOscillatingForces();
    checkMotionPlayback();
    checkDenseMotionBudget();
    checkLargeVortex();
    checkSpriteTilt();
    checkComposedSpriteTilt();
    checkEmitterProjection();
    checkIndependentEventSpawnLifetime();
    checkEventDeath();
    checkEventDeathOrderWithVariableLifetimes();
    checkWorldSpaceEventSpawn();
    checkSpacedTurbulence();
    checkWideTimedTurbulentTrails();
    checkExactRateTrails();
    checkExpandedAnalyticalTrails();
    checkTimedSpacedTurbulencePlayback();
    {
        const auto burstSprite=replace(sprite,"\"periodUs\":250000",R"("periodUs":0,"burst":256)");
        const auto pair=burstSprite+","+replace(burstSprite,"\"node\":0","\"node\":1");
        const Bundle previous(manifest(pair,"","78")), expanded(manifest(pair,"","79"));
        const Bundle excessive(manifest(pair+","+sprite,"","79"));
        const Bundle oversizedEmitter(manifest(replace(burstSprite,"\"burst\":256","\"burst\":257"),"","79"));
        Engine engine;
        check(!engine.load(previous.path,error),"previous schema retains its aggregate cap");
        check(!engine.load(oversizedEmitter.path,error),"per-emitter cap still limits burst size");
        check(engine.load(expanded.path,error),error);
        PreparedScene frame, decoded;
        const auto wire=prepared(engine,.375,frame);
        check(frame.layers.size()==512,"two independent emitters prepare 512 sprites");
        check(liveshell_prepared::decode_scene(wire.data(),wire.size(),engine.sceneAssetCount(),decoded,error) &&
              decoded.layers.size()==512,"expanded sprites survive prepared transport");
        check(!engine.load(excessive.path,error),"aggregate reservation above 512 is rejected");
        check(prepared(engine,.375,frame)==wire,"rejected aggregate preserves current scene");
    }
    checkPools();
    checkTimingPlayback();
    checkLongTimingSeeks();
    checkSaturatedTimingPlayback();
    checkRopes();
    checkControlPoints();
    checkCircleSequence();
    checkRootEmitterBudget();
    checkPlanarVortex();
    using liveshell_particle2d::detail::movementWeights;
    for(double drag:{0., 1e-8, 2., 60., 80., -.08}) for(std::uint64_t age:{16000u,16667u,250000u,1000037u,59000000u}) {
        const auto ticks=age*60;
        const double step=1./60, tail=double(ticks%1000000)/60000000.;
        double position=0, velocity=-5;
        for(std::uint64_t tick=0;tick<ticks/1000000;++tick){
            position+=velocity*step;
            velocity=(velocity-5*step)*std::max(0.,1-drag*step);
        }
        position+=velocity*tail;
        const auto weights=movementWeights(age,drag);
        check(std::abs(-5*weights.velocity-5*weights.gravity-position)<1e-6,
              "constant-time movement matches sequential 60 Hz step oracle");
    }
    Bundle valid(manifest(sprite + "," + sibling,
                         "let tick=0;export function update(v){return new Vec3(240+(++tick),90,0);}"));
    Engine normal, data, assets;
    check(normal.load(valid.path, error), error);
    check(data.loadSceneData(valid.path, error), error);
    PreparedScene scene, fromData;
    prepared(normal, 0, scene);
    check(scene.layers.size() == 1 && scene.layers[0].asset == 1 && scene.layers[0].x == 240,
          "future emitter is empty at load and does not replace sibling");
    check(normal.evaluateScene(.625, error), error);
    check(data.evaluateScene(.625, error), error);
    const auto wire = prepared(normal, .625, scene);
    check(wire == prepared(data, .625, fromData), "normal and SceneData output match");
    check(scene.layers.size() == 4 && scene.layers[0].x == 96 && scene.layers[1].x == 88 &&
          scene.layers[2].x == 80 && scene.layers[2].alpha == 0 && scene.layers[3].x == 241,
          "oldest-first births, fade starts at zero and sibling script ticks once");
    check(scene.layers[0].color == std::array<double, 3>{1, .5, 1} && scene.layers[0].alpha == .8,
          "particle tint and alpha survive preparation");
    check(prepared(normal, .625, scene) == wire, "repeat prepare never advances script or emitter clock");
    const auto draw = [](const char* x) {
        return std::string(R"({"asset":0,"x":)") + x + R"(,"y":90,"width":4,"height":4,"color":[1,0.5,1],"alpha":0.8,"blend":"source-over"})";
    };
    Bundle flattened(manifest(draw("96") + "," + draw("88") +
        R"(,{"asset":1,"x":241,"y":90,"width":6,"height":6,"blend":"source-over"})", "", "14"));
    Engine old;
    check(old.load(flattened.path, error), error);
    Frame actual{}, expected{};
    check(normal.renderCurrentScene(actual.data(), .625, error), error);
    check(old.render(expected.data(), .625, error), error);
    check(actual == expected, "320x180 exact bytes match hand-expanded legacy scene");

    Bundle thrower(manifest(sprite + "," + sibling, canary));
    Engine control;
    check(!control.load(thrower.path, error) && error.find("PARTICLE_SCRIPT_RAN") != std::string::npos,
          "valid emitter reaches script canary");
    check(assets.loadSceneAssets(thrower.path, error), "asset-only mode skips the script canary");
    check(assets.sceneAssets().size() == 2 && assets.sceneAssets()[0]->pixels[3] == pixels[3],
          "asset-only mode retains original raster");
    check(!assets.prepareCurrentScene(scene, 1920, 1080, .625, error), "asset-only cannot simulate");

    const auto canaryManifest = manifest(sprite + "," + sibling, canary);
    const auto reject = [&](const std::string& json, const char* reason) {
        const Bundle bad(json);
        check(!normal.load(bad.path, error) && error.find(reason) != std::string::npos, error);
        check(!data.loadSceneData(bad.path, error) && error.find(reason) != std::string::npos, error);
        check(prepared(normal, .625, scene) == wire && prepared(data, .625, fromData) == wire,
              "failed loads retain both previously prepared scenes and script state");
    };
    reject(manifest(sprite + "," + sibling, canary, "14"), "require wallpaper version 15");
    reject(manifest(sprite + "," + sibling, canary, "65535"), "Unsupported wallpaper version");
    reject(manifest(sprite + "," + sibling, canary, "\"15\""), "exact numeric version");
    for (const auto& bad : {
        replace(emitter, "\"type\":\"sprite2d\"", "\"type\":\"sprite2d\\u0000\""),
        replace(emitter, "\"seed\":4294967295", "\"seed\":4294967296"),
        replace(emitter, "\"seed\":4294967295", "\"seed\":\"1\""),
        replace(emitter, "\"startUs\":125000", "\"startUs\":125000.5"),
        replace(emitter, "\"startUs\":125000", "\"startUs\":1000000000000001"),
        replace(emitter, "\"periodUs\":250000,", ""),
        replace(emitter, "\"periodUs\":250000", "\"periodUs\":250000,\"extra\":1"),
        replace(emitter, "[1000000,1000000]", "[1000000]"),
        replace(emitter, "[[32,0],[32,0]]", "[[32,null],[32,0]]"),
        replace(emitter, "[0.8,0.8]", "[true,0.8]"), std::string("null")})
        reject(replace(canaryManifest, emitter, bad), "Invalid sprite2d emitter manifest fields");
    reject(replace(canaryManifest, "[0.8,0.8]", "[0.8,2]"), "Invalid particle alpha range");
    reject(replace(canaryManifest, "\"asset\":0", "\"asset\":\"0\""), "requires a color raster");
    reject(replace(canaryManifest, "\"name\":\"particle\"", "\"name\":\"particle\",\"role\":\"data\""), "requires a color raster");
    reject(replace(canaryManifest, "\"width\":1,\"height\":1,\"blend\"", "\"width\":2,\"height\":1,\"blend\""), "unsupported particle emitter layer controls");
    std::string many = sprite;
    for (int i = 1; i < 9; ++i) many += "," + sprite;
    reject(manifest(many, canary), "particle emitter limit exceeded");

    const std::string style = R"({"radius":[4,8],"radialAxes":[1,0.25],"rotationDegrees":[-25,10],"linkedSize":true,"lifetimeFade":[0.125,0.625],"warmupUs":500000})";
    auto styled = replace(emitter, "\"fadeInUs\":125000,\"fadeOutUs\":250000", "\"fadeInUs\":0,\"fadeOutUs\":0");
    styled = replace(styled, "[[4,4],[4,4]]", "[[4,8],[8,16]]");
    styled = replace(styled, "[0.8,0.8]}", "[0.8,0.8],\"style\":" + style + "}");
    const std::string styledLayer = replace(sprite, emitter, styled);
    const Bundle styledBundle(manifest(styledLayer + "," + sibling, ""));
    Engine styledEngine;
    check(styledEngine.load(styledBundle.path, error), error);
    prepared(styledEngine, .124999, scene);
    check(scene.layers.size() == 1, "warm-up leaves a delayed emitter inactive until its start");
    const auto styledWire = prepared(styledEngine, .125, scene);
    check(scene.layers.size() == 4 && scene.effectTime == .125, "warm-up advances only emitter time");
    // Independent Python witnesses use the published seed streams, annulus
    // equation, size interpolation and physical birth times.
    constexpr std::array<std::array<double, 6>, 3> expectedStyle{{
        {94.0510648491486,88.10436042626726,5.910053537227213,11.820107074454427,3.094319934025407,.64},
        {92.26451917680926,88.47801532011539,7.225073141977191,14.450146283954382,-5.039478013059124,.8},
        {74.4696816855266,90.90487238838628,6.247512945905328,12.495025891810656,-17.25903358659707,0}
    }};
    for (std::size_t i = 0; i < expectedStyle.size(); ++i) {
        const auto& layer = scene.layers[i];
        const std::array<double, 6> fields{layer.x,layer.y,layer.width,layer.height,layer.angle,layer.alpha};
        for (std::size_t k = 0; k < fields.size(); ++k)
            check(std::abs(fields[k] - expectedStyle[i][k]) < 1e-10, "annulus, shared aspect, rotation and lifetime fade witness");
        check(!layer.emitter && !layer.particleWarmupUs && layer.height == 2 * layer.width,
              "prepared sprite has stable aspect and no source simulation state");
    }
    prepared(styledEngine, 2, scene);
    check(prepared(styledEngine, .125, scene) == styledWire, "styled scene seek preserves deterministic warm-up");
    const auto styledCanary = manifest(styledLayer + "," + sibling, canary);
    reject(replace(styledCanary, "\"warmupUs\":500000", "\"warmupUs\":60000001"), "Invalid sprite2d emitter manifest fields");
    reject(replace(styledCanary, "\"linkedSize\":true", "\"linkedSize\":1"), "Invalid sprite2d emitter manifest fields");
    reject(replace(styledCanary, "\"radius\":[4,8]", "\"radius\":[8,4]"), "Invalid particle radial spread");
    reject(replace(styledCanary, "\"rotationDegrees\":[-25,10]", "\"rotationDegrees\":[-361,10]"), "Invalid particle rotation range");
    reject(replace(styledCanary, "\"lifetimeFade\":[0.125,0.625]", "\"lifetimeFade\":[0.5,0.625]"), "Invalid particle lifetime fade fractions");
    reject(replace(styledCanary, "\"fadeInUs\":0", "\"fadeInUs\":1"), "Invalid particle lifetime fade fractions");
    const std::string animation = R"("spriteFrames":{"mode":"sequence","assets":[0,1]},)";
    const auto atlasLayer=replace(sprite,"\"seed\":",animation+"\"seed\":");
    const auto animatedManifest=manifest(atlasLayer,"","47");
    const Bundle atlasBundle(animatedManifest);
    Engine atlasEngine;
    check(atlasEngine.load(atlasBundle.path,error),error);
    const auto mixedWire=prepared(atlasEngine,.375,scene);
    check(scene.layers.size()==2&&scene.layers[0].asset==0&&scene.layers[0].nextFrameAsset==1&&
          scene.layers[0].nextFrameWeight==.5&&!scene.layers[0].particleAtlas&&scene.layers[1].nextFrameAsset==-1,
          "sequence interpolates over individual lifetimes and leaves newborn at frame zero");
    check(liveshell_prepared::decode_scene(mixedWire.data(),mixedWire.size(),2,fromData,error)&&
          fromData.layers[0].nextFrameAsset==1&&fromData.layers[0].nextFrameWeight==.5,
          "sequence sample survives prepared transport");
    check(atlasEngine.render(actual.data(),.375,error),error);
    const auto* pixel=actual.data()+(89*320+88)*4;
    check(pixel[0]==79&&pixel[1]==49&&pixel[2]==67&&pixel[3]==255,"straight RGBA atlas interpolation precedes tint and opacity");
    prepared(atlasEngine,.625,scene);
    check(scene.layers[0].asset==1&&scene.layers[0].nextFrameAsset==-1,"last frame clamps at lifetime boundary");
    const auto steppedLayer=replace(atlasLayer,R"("mode":"sequence")",R"("mode":"sequence","blendFrames":false)");
    const Bundle steppedAtlas(manifest(steppedLayer,"","77"));
    check(atlasEngine.load(steppedAtlas.path,error),error);
    const auto steppedWire=prepared(atlasEngine,.375,scene);
    check(scene.layers[0].asset==0&&scene.layers[0].nextFrameAsset==-1&&scene.layers[0].nextFrameWeight==0,
          "stepped atlas holds the current cell at fractional age");
    prepared(atlasEngine,.625,scene);
    check(scene.layers[0].asset==1&&scene.layers[0].nextFrameAsset==-1,"stepped atlas advances at the same boundary");
    check(prepared(atlasEngine,.375,scene)==steppedWire,"stepped atlas rewinds deterministically");
    for(const auto& bad:{manifest(steppedLayer,"","76"),
        manifest(replace(steppedLayer,"\"blendFrames\":false","\"blendFrames\":true"),"","77"),
        manifest(replace(steppedLayer,"\"sequence\"","\"randomframe\""),"","77")}){
        const Bundle invalid(bad);
        check(!atlasEngine.load(invalid.path,error),"stepped atlas rejects old schema or unsupported mode");
    }
    const auto scaledLayer=replace(atlasLayer,R"("mode":"sequence")",R"("mode":"sequence","sequenceMultiplier":3)");
    const Bundle fasterAtlas(manifest(scaledLayer,"","78"));
    check(atlasEngine.load(fasterAtlas.path,error),error);
    const auto fasterWire=prepared(atlasEngine,.25,scene);
    check(scene.layers[0].asset==0&&scene.layers[0].nextFrameAsset==1&&scene.layers[0].nextFrameWeight==.75,
          "sequence multiplier accelerates the current blend");
    prepared(atlasEngine,.375,scene);
    check(scene.layers[0].asset==1&&scene.layers[0].nextFrameAsset==-1,
          "sequence holds the last cell until the cycle wraps");
    prepared(atlasEngine,.5,scene);
    check(scene.layers[0].asset==0&&scene.layers[0].nextFrameAsset==1&&scene.layers[0].nextFrameWeight==.25,
          "sequence wraps before lifetime expiry");
    check(prepared(atlasEngine,.25,scene)==fasterWire,"multiplied atlas rewinds deterministically");
    const Bundle slowerAtlas(manifest(replace(scaledLayer,"\"sequenceMultiplier\":3","\"sequenceMultiplier\":0.5"),"","78"));
    check(atlasEngine.load(slowerAtlas.path,error),error);
    prepared(atlasEngine,.875,scene);
    check(scene.layers[0].asset==0&&scene.layers[0].nextFrameWeight==.75,"fractional multiplier slows the sequence");
    const Bundle fasterSteppedAtlas(manifest(replace(scaledLayer,"\"sequenceMultiplier\":3",
        "\"sequenceMultiplier\":3,\"blendFrames\":false"),"","78"));
    check(atlasEngine.load(fasterSteppedAtlas.path,error),error);
    prepared(atlasEngine,.5,scene);
    check(scene.layers[0].asset==0&&scene.layers[0].nextFrameAsset==-1,"stepped cycles wrap without blending");
    for(const auto& bad:{manifest(scaledLayer,"","77"),
        manifest(replace(scaledLayer,"\"sequenceMultiplier\":3","\"sequenceMultiplier\":0"),"","78"),
        manifest(replace(scaledLayer,"\"sequenceMultiplier\":3","\"sequenceMultiplier\":65"),"","78"),
        manifest(replace(scaledLayer,"\"sequence\"","\"randomframe\""),"","78")}){
        const Bundle invalid(bad);
        check(!atlasEngine.load(invalid.path,error),"sequence multiplier rejects old schema, bad values or random mode");
    }
    const Bundle randomAtlas(replace(animatedManifest,"\"sequence\"","\"randomframe\""));
    check(atlasEngine.load(randomAtlas.path,error),error);
    prepared(atlasEngine,.375,scene);
    prepared(atlasEngine,.499999,fromData);
    check(scene.layers[0].asset==fromData.layers[0].asset&&scene.layers[0].nextFrameAsset==-1&&
          fromData.layers[0].nextFrameAsset==-1,"random frame stays fixed for each birth");
    const auto motionManifest=manifest(replace(sprite,"\"seed\":",R"("motion":{"gravity":[0,-5],"drag":2},"seed":)"),"","48");
    const Bundle motionBundle(motionManifest);
    check(atlasEngine.load(motionBundle.path,error),error);
    prepared(atlasEngine,.375,scene);
    const auto expectedMotion=movementWeights(250000,2);
    check(std::abs(scene.layers[0].x-(80+32*expectedMotion.velocity))<1e-10&&
          std::abs(scene.layers[0].y-(90-5*expectedMotion.gravity))<1e-10,"gravity and drag reach prepared sprite geometry");
    const Bundle badMotion(replace(motionManifest,"\"drag\":2","\"drag\":-10000"));
    check(!atlasEngine.load(badMotion.path,error)&&error.find("scene coordinates")!=std::string::npos,
          "unstable negative drag is rejected before preparing sprites");
    for(const auto& bad:{replace(animatedManifest,"\"version\":47","\"version\":46"),
                         replace(animatedManifest,"\"sequence\"","\"animate\""),
                         replace(animatedManifest,"[0,1]}","[1,0]}"),
                         replace(animatedManifest,"[0,1]}","[0,2]}")}){
     const Bundle invalid(bad);
     check(!atlasEngine.load(invalid.path,error)&&!error.empty(),"invalid atlas is rejected");
    }
    const std::string paddedManifest=R"({"version":48,"type":"scene","width":320,"height":180,
      "assets":[{"name":"first","role":"particle-atlas","offset":0,"length":163216,"width":202,"height":202},
                {"name":"second","role":"particle-atlas","offset":163216,"length":163216,"width":202,"height":202}],
      "scene":{"width":320,"height":180,"clearcolor":[0,0,0,1],"nodes":[],"layers":[{
       "asset":0,"x":300,"y":90,"width":1,"height":1,"blend":"source-over",
       "emitter":{"type":"sprite2d","seed":1,"startUs":0,"periodUs":1000000,"lifetimeUs":[1000000,1000000],
         "fadeInUs":0,"fadeOutUs":0,"box":[[0,0],[0,0]],"velocity":[[0,0],[0,0]],"size":[[400,400],[400,400]],
         "color":[[1,1,1],[1,1,1]],"alpha":[1,1],"spriteFrames":{"mode":"sequence","assets":[0,1],"border":1}}}]}})";
    std::vector<std::uint8_t> padded(202*202*8);
    for(std::size_t i=0;i<padded.size();i+=4){padded[i]=(i/4)%202==0?200:40;padded[i+3]=255;}
    const Bundle paddedBundle(paddedManifest,padded.data(),padded.size());
    check(atlasEngine.load(paddedBundle.path,error)&&atlasEngine.render(actual.data(),0,error),error);
    check(actual[(90*320+100)*4]==80,"software load retains exact border above the ordinary proxy extent");
    const auto paddedWire=prepared(atlasEngine,0,scene);
    check(liveshell_prepared::decode_scene(paddedWire.data(),paddedWire.size(),2,fromData,error)&&
          fromData.layers[0].atlasBorder&&fromData.layers[0].nextFrameAsset==-1,"border-only sprite survives prepared transport");
    const std::string oscillator = R"("oscillatePosition":{"frequency":[1,1],"scale":[20,20],"phase":[0,0],"mask":[1,0.5]},)";
    const auto oscillatorLayer=replace(sprite,"\"seed\":",oscillator+"\"seed\":");
    const Bundle oscillatorBundle(manifest(oscillatorLayer+","+sibling,"","49"));
    check(atlasEngine.load(oscillatorBundle.path,error),error);
    const auto oscillatorWire=prepared(atlasEngine,.625,scene);
    check(scene.layers.size()==4&&scene.layers[0].particleSprite&&scene.layers[0].x==56&&scene.layers[0].y==70&&
          scene.layers[2].x==80&&scene.layers[2].y==90&&!scene.layers[3].particleSprite,
          "half-life oscillator follows axis mask and leaves birth and ordinary layer unchanged");
    prepared(atlasEngine,.875,scene);
    check(prepared(atlasEngine,.625,scene)==oscillatorWire,"rewind reuses the same per-birth oscillator");
    const auto denseEmitter=replace(replace(emitter,"\"periodUs\":250000","\"periodUs\":100000"),
        "[1000000,1000000]","[20000000,20000000]");
    const auto denseLayer=replace(sprite,emitter,denseEmitter);
    const Bundle denseBundle(manifest(denseLayer+","+sibling,"","49"));
    check(atlasEngine.load(denseBundle.path,error),error);
    const auto denseWire=prepared(atlasEngine,30,scene);
    check(scene.layers.size()==201&&scene.layers[0].particleSprite&&!scene.layers.back().particleSprite,
          "schema 49 carries more than 128 live sprites without counting the sibling against the sprite budget");
    check(liveshell_prepared::decode_scene(denseWire.data(),denseWire.size(),2,fromData,error)&&
          fromData.layers.size()==201&&fromData.layers[199].particleSprite&&!fromData.layers[200].particleSprite,
          "expanded sprites retain their draw-order position and tag over the prepared transport");
    for(const auto& bad:{manifest(oscillatorLayer,"","48"),manifest(denseLayer,"","48"),
                         manifest(denseLayer+","+denseLayer,"","49"),
                         manifest(replace(oscillatorLayer,"[1,0.5]}","[1.01,0.5]}"),"","49")}){
        const Bundle invalid(bad);
        check(!atlasEngine.load(invalid.path,error)&&!error.empty(),"particle schema and total budget enforced before playback");
        check(prepared(atlasEngine,30,scene)==denseWire,"failed load preserves the previous dense scene");
    }
    const auto capped=replace(denseLayer,"\"seed\":",R"("poolLimit":2,"seed":)");
    const auto highRate=replace(replace(capped,"\"poolLimit\":2","\"poolLimit\":500"),
                                "\"periodUs\":100000","\"periodUs\":8333");
    const Bundle highRateBundle(manifest(highRate+","+sibling,"","93"));
    check(atlasEngine.load(highRateBundle.path,error),error);
    const auto highRateWire=prepared(atlasEngine,5,scene);
    check(scene.layers.size()==501&&scene.layers[499].particleSprite&&!scene.layers.back().particleSprite,
          "dense emission reserves all 500 live sprites alongside an ordinary layer");
    check(liveshell_prepared::decode_scene(highRateWire.data(),highRateWire.size(),2,fromData,error)&&
          fromData.layers.size()==501,"dense sprites survive the prepared protocol");
    const Bundle oldHighRateBundle(manifest(highRate,"","92"));
    check(!atlasEngine.load(oldHighRateBundle.path,error),"older versions retain the smaller per-emitter cap");
    const auto denseLimit=replace(replace(highRate,"\"poolLimit\":500","\"poolLimit\":512"),
                                  "\"periodUs\":8333","\"periodUs\":1000");
    const Bundle denseLimitBundle(manifest(denseLimit,"","93"));
    check(atlasEngine.load(denseLimitBundle.path,error),error);
    prepared(atlasEngine,1,scene);
    check(scene.layers.size()==512,"dense sprite emission accepts exactly 512 particles at 1 ms intervals");
    for(const auto& bad:{replace(denseLimit,"\"poolLimit\":512","\"poolLimit\":513"),
                         replace(denseLimit,"\"periodUs\":1000","\"periodUs\":999")}){
        const Bundle invalid(manifest(bad,"","93"));
        check(!atlasEngine.load(invalid.path,error),"dense emission rejects pools or rates beyond the schema limit");
    }
    const auto aggregateBurst = replace(replace(replace(sprite, "\"node\":0", "\"node\":1"),
        "\"seed\":4294967295", "\"seed\":17"),
        "\"periodUs\":250000", R"("periodUs":0,"burst":256)");
    const auto aggregate = denseLimit + "," + aggregateBurst;
    const Bundle legacyAggregate(manifest(aggregate, "", "101"));
    const Bundle expandedAggregate(manifest(aggregate, "", "102"));
    const auto extra = replace(sprite, "\"periodUs\":250000", R"("periodUs":0,"burst":1)");
    const Bundle excessiveAggregate(manifest(aggregate + "," + extra, "", "102"));
    const Bundle excessiveEmitter(manifest(replace(denseLimit, "\"poolLimit\":512", "\"poolLimit\":513"), "", "102"));
    check(!atlasEngine.load(legacyAggregate.path, error) && error == "particle candidate budget exceeded",
          "schema 101 rejects an aggregate reservation above 512 particles");
    check(atlasEngine.load(expandedAggregate.path, error), error);
    const auto aggregateWire = prepared(atlasEngine, 1, scene);
    check(scene.layers.size() == 768, "schema 102 prepares all 768 particles");
    check(liveshell_prepared::decode_scene(aggregateWire.data(), aggregateWire.size(), 2, fromData, error) &&
          fromData.layers.size() == 768 && fromData.layers.back().particleSprite,
          "all 768 particles survive the prepared protocol");
    check(!atlasEngine.load(excessiveAggregate.path, error) && error == "particle candidate budget exceeded",
          "schema 102 rejects an aggregate reservation of 769 particles");
    check(!atlasEngine.load(excessiveEmitter.path, error), "schema 102 retains the 512-particle dense pool limit");
    check(prepared(atlasEngine, 1, scene) == aggregateWire, "rejected particle budgets preserve the current scene");

    std::string rootLayers = extra;
    for (std::size_t count = 1; count < 16; ++count) rootLayers += "," + extra;
    const Bundle legacyRootLimit(manifest(rootLayers, "", "137"));
    rootLayers += "," + extra;
    const Bundle legacyRootOverflow(manifest(rootLayers, "", "137"));
    const Bundle expandedRootCount(manifest(rootLayers, "", "138"));
    for (std::size_t count = 17; count < 24; ++count) rootLayers += "," + extra;
    const Bundle expandedRootLimit(manifest(rootLayers, "", "138"));
    const Bundle expandedRootOverflow(manifest(rootLayers + "," + extra, "", "138"));
    check(atlasEngine.load(legacyRootLimit.path, error), error);
    check(!atlasEngine.load(legacyRootOverflow.path, error) && error == "particle emitter limit exceeded",
          "schema 137 rejects 17 root emitters with one burst particle each");
    check(atlasEngine.load(expandedRootCount.path, error), error);
    check(atlasEngine.load(expandedRootLimit.path, error), error);
    const auto expandedRootWire = prepared(atlasEngine, .5, scene);
    check(scene.layers.size() == 24, "schema 138 prepares particles from all 24 root emitters");
    check(!atlasEngine.load(expandedRootOverflow.path, error) && error == "particle emitter limit exceeded",
          "schema 138 rejects 25 root emitters with one burst particle each");
    check(prepared(atlasEngine, .5, scene) == expandedRootWire,
          "rejecting the 25th root emitter preserves the current scene");

    const Bundle previousRootLimit(manifest(rootLayers, "", "140"));
    const Bundle previousRootOverflow(manifest(rootLayers + "," + extra, "", "140"));
    check(atlasEngine.load(previousRootLimit.path, error), error);
    check(prepared(atlasEngine, .5, scene) == expandedRootWire,
          "schema 140 still prepares particles from 24 root emitters");
    check(!atlasEngine.load(previousRootOverflow.path, error) && error == "particle emitter limit exceeded",
          "schema 140 rejects 25 root emitters with one burst particle each");

    for (std::size_t count = 24; count < 32; ++count) rootLayers += "," + extra;
    const Bundle currentRootLimit(manifest(rootLayers, "", "141"));
    const Bundle currentRootOverflow(manifest(rootLayers + "," + extra, "", "141"));
    check(atlasEngine.load(currentRootLimit.path, error), error);
    const auto currentRootWire = prepared(atlasEngine, .5, scene);
    check(scene.layers.size() == 32, "schema 141 prepares particles from all 32 root emitters");
    check(liveshell_prepared::decode_scene(currentRootWire.data(), currentRootWire.size(),
                                          atlasEngine.sceneAssetCount(), fromData, error), error);
    check(fromData.layers.size() == 32, "all 32 root particles survive prepared transport");
    for (const auto& layer : fromData.layers)
        check(layer.particleSprite, "each transported layer is a particle sprite");
    check(!atlasEngine.load(currentRootOverflow.path, error) && error == "particle emitter limit exceeded",
          "schema 141 rejects 33 root emitters with one burst particle each");
    check(prepared(atlasEngine, .5, scene) == currentRootWire,
          "rejecting the 33rd root emitter preserves the current scene");

    const auto timed=replace(sprite,"\"periodUs\":250000",R"("periodUs":250000,"delayUs":250000,"durationUs":500000)");
    const Bundle timingBundle(manifest(timed,"","94"));
    check(atlasEngine.load(timingBundle.path,error),error);
    for(const auto& sample:std::array<std::pair<double,std::size_t>,8>{{
          {.374999,0},{.375,1},{.625,2},{.875,2},{1.375,1},{1.625,0},{2.,0},{.625,2}}}){
        prepared(atlasEngine,sample.first,scene);
        check(scene.layers.size()==sample.second,"timed emitter excludes cutoff birth and lets living particles finish");
    }
    for(const auto& bad:{manifest(timed,"","93"),
                         manifest(replace(timed,"\"delayUs\":250000","\"delayUs\":-1"),"","94"),
                         manifest(replace(timed,"\"durationUs\":500000","\"durationUs\":1.5"),"","94")}){
        const Bundle invalid(bad);
        check(!atlasEngine.load(invalid.path,error),"reject invalid or older emitter window metadata");
    }
    const Bundle cappedBundle(manifest(capped+","+sibling,"","50"));
    check(atlasEngine.load(cappedBundle.path,error),error);
    prepared(atlasEngine,5,scene);
    check(scene.layers.size()==3&&scene.layers[0].x>scene.layers[1].x&&scene.layers.back().asset==1,
          "source admission reserves the authored pool alongside ordinary layers");
    auto burst=replace(sprite,"\"periodUs\":250000",R"("periodUs":0,"burst":1)");
    burst=replace(burst,"\"seed\":",R"("oscillateAlpha":{"frequency":[1,1],"scale":[0.25,1],"phase":[0,0]},"oscillateSize":{"frequency":[1,1],"scale":[0,2],"phase":[0,0]},"seed":)");
    const Bundle burstBundle(manifest(burst+","+sibling,"","50"));
    check(atlasEngine.load(burstBundle.path,error),error);
    prepared(atlasEngine,.124999,scene);
    check(scene.layers.size()==1,"one-shot waits for its start time");
    const auto burstWire=prepared(atlasEngine,.375,scene);
    check(scene.layers.size()==2&&std::abs(scene.layers[0].alpha-.5)<1e-12&&std::abs(scene.layers[0].width-4)<1e-12,
          "alpha and size oscillation use lifetime phase and compose with initial values");
    prepared(atlasEngine,.625,scene);
    check(scene.layers.size()==1,"zero size omits only the animated sprite");
    prepared(atlasEngine,1.125,scene);
    check(scene.layers.size()==1,"one-shot has expired without replacing its birth");
    check(prepared(atlasEngine,.375,scene)==burstWire,"rewind reproduces the one-shot state");

    auto mixedEmission = replace(sprite, R"("periodUs":250000)", R"("periodUs":250000,"burst":2)");
    mixedEmission = replace(mixedEmission, R"("fadeInUs":125000)", R"("fadeInUs":0)");
    const Bundle mixedEmissionBundle(manifest(mixedEmission + "," + sibling, "", "71"));
    check(atlasEngine.load(mixedEmissionBundle.path, error), error);
    prepared(atlasEngine, .124999, scene);
    check(scene.layers.size() == 1, "mixed emission waits for the emitter start");
    prepared(atlasEngine, .125, scene);
    check(scene.layers.size() == 3 && scene.layers[0].x == 80 && scene.layers[1].x == 80,
          "mixed emission places the entire burst at the emitter start");
    prepared(atlasEngine, .374999, scene);
    check(scene.layers.size() == 3, "the first recurring birth waits one full period");
    const auto mixedEmissionWire = prepared(atlasEngine, .375, scene);
    check(scene.layers.size() == 4 && scene.layers[0].x == 88 && scene.layers[1].x == 88 &&
          scene.layers[2].x == 80 && scene.layers[3].asset == 1,
          "the first recurring birth follows the burst in draw order");
    prepared(atlasEngine, 1.125, scene);
    check(scene.layers.size() == 5 && scene.layers[0].x == 104 && scene.layers[3].x == 80,
          "the recurring stream continues after the original burst expires");
    for (const auto& bad : {manifest(mixedEmission, "", "70"),
                            manifest(replace(mixedEmission, R"("burst":2)", R"("burst":0)"), "", "71"),
                            manifest(replace(mixedEmission, R"("burst":2)", R"("burst":257)"), "", "71"),
                            manifest(replace(mixedEmission, R"("burst":2)", R"("burst":2,"poolLimit":1)"), "", "71")}) {
        const Bundle invalid(bad);
        check(!atlasEngine.load(invalid.path, error) && !error.empty(), "reject invalid mixed emission manifest");
        check(prepared(atlasEngine, .375, scene) == mixedEmissionWire,
              "a failed mixed emission load preserves deterministic playback");
    }
    const auto mixedPool = replace(mixedEmission, R"("burst":2)", R"("burst":2,"poolLimit":2)");
    for (const auto* lifetimes : {"[1000000,1000000]", "[999999,1000000]"}) {
        const Bundle pooled(manifest(replace(mixedPool, "[1000000,1000000]", lifetimes), "", "71"));
        check(atlasEngine.load(pooled.path, error), error);
        const auto initial = prepared(atlasEngine, .125, scene);
        check(scene.layers.size() == 2, "the mixed burst can fill the pool");
        prepared(atlasEngine, .875, scene);
        check(scene.layers.size() == 2 && scene.layers[0].x == 104 && scene.layers[1].x == 104,
              "recurring births cannot displace the burst in a full pool");
        prepared(atlasEngine, 1.125, scene);
        check(scene.layers.size() == 1 && scene.layers[0].x == 80,
              "the next recurring birth fills the pool after expiration without replaying dropped births");
        check(prepared(atlasEngine, .125, scene) == initial, "rewind reproduces the mixed burst in a saturated pool");
    }

    const auto changes = R"("sizeChange":{"time":[0.25,0.75],"start":[1],"end":[0]},"alphaChange":{"time":[0,1],"start":[1],"end":[0]},"colorChange":{"time":[0,2],"start":[0,1,1],"end":[1,0,0]},"seed":)";
    auto transitioning = replace(sprite,"\"seed\":",changes);
    transitioning = replace(transitioning,"\"periodUs\":250000",R"("periodUs":0,"burst":1)");
    transitioning = replace(transitioning,R"("fadeInUs":125000,"fadeOutUs":250000)",R"("fadeInUs":0,"fadeOutUs":0)");
    const Bundle changesBundle(manifest(transitioning+","+sibling,"","51"));
    check(atlasEngine.load(changesBundle.path,error),error);
    const auto changeWire=prepared(atlasEngine,.625,scene);
    check(scene.layers.size()==2&&scene.layers[0].width==2&&scene.layers[0].alpha==.4&&
          scene.layers[0].color==std::array<double,3>{.25,.375,.75},"independent lifetime transitions multiply initialized values");
    check(liveshell_prepared::decode_scene(changeWire.data(),changeWire.size(),2,fromData,error)&&
          fromData.layers[0].color==scene.layers[0].color,"lifetime changes resolve before renderer handoff");
    check(atlasEngine.render(actual.data(),.625,error),error);
    const auto transitionPixel=(89*320+95)*4;
    check(actual[transitionPixel]>actual[transitionPixel+1]&&actual[transitionPixel+2]>actual[transitionPixel+1],
          "the normalized size, opacity and color reach a rendered pixel");
    prepared(atlasEngine,.875,scene);
    check(scene.layers.size()==1,"zero-size transition keeps the sibling drawable");
    check(atlasEngine.render(actual.data(),.875,error)&&actual[transitionPixel]==0,
          "software playback drops the fully shrunk sprite");
    const Bundle oldChanges(manifest(transitioning,"","50"));
    check(!atlasEngine.load(oldChanges.path,error),"schema 50 rejects transition metadata");
    const auto combinedAlpha = replace(transitioning, R"("seed":)",
        R"("style":{"radius":[0,0],"radialAxes":[1,1],"rotationDegrees":[0,0],"linkedSize":false,"lifetimeFade":[0.125,0.625],"warmupUs":0},"seed":)");
    const Bundle oldCombinedAlpha(manifest(combinedAlpha, "", "97"));
    check(!atlasEngine.load(oldCombinedAlpha.path, error) && !error.empty(),
          "schema 97 rejects combined fractional lifetime fade and alpha change");
    const Bundle combinedAlphaBundle(manifest(combinedAlpha, "", "98"));
    check(atlasEngine.load(combinedAlphaBundle.path, error), error);
    // A one-second particle born at .125 has age fractions .0625 and .625 at these times.
    for (const auto& [seconds, expectedAlpha] : std::array<std::pair<double, double>, 2>{{
             {.1875, .8 * (.0625 / .125) * (1 - .0625)},
             {.75, .8 * ((1 - .625) / .625) * (1 - .625)},
         }}) {
        prepared(atlasEngine, seconds, scene);
        check(scene.layers.size() == 1 && std::abs(scene.layers[0].alpha - expectedAlpha) < 1e-12,
              "schema 98 multiplies initialized alpha by lifetime fade and alpha change");
    }
    auto stagedSize=replace(transitioning,
        R"("sizeChange":{"time":[0.25,0.75],"start":[1],"end":[0]})",
        R"("sizeChange":{"time":[0.5,1],"start":[1],"end":[0]},"additionalSizeChanges":[{"time":[0,0.5],"start":[0],"end":[1]}],"sizeExponent":5,"alphaExponent":2)");
    stagedSize=replace(stagedSize,"[[4,4],[4,4]]","[[4,4],[12,12]]");
    stagedSize=replace(stagedSize,"[0.8,0.8]","[0.2,0.8]");
    const Bundle sizeStages(manifest(stagedSize,"","54"));
    check(atlasEngine.load(sizeStages.path,error),error);
    prepared(atlasEngine,.125,scene);
    check(scene.layers.empty(),"the first size stage starts collapsed");
    const auto peak=prepared(atlasEngine,.625,scene);
    const auto unit=[](unsigned stream){
        return double(liveshell_particle2d::detail::r32(4294967295u,0,stream))/4294967296.;
    };
    const double width=4+8*std::pow(unit(5),5), opacity=.2+.6*std::pow(unit(10),2);
    check(scene.layers.size()==1&&std::abs(scene.layers[0].width-width)<1e-12&&
          std::abs(scene.layers[0].alpha-opacity*.5)<1e-12,"exponent biases the initial value before lifetime scaling");
    for(double seconds:{.375,.875}){
        prepared(atlasEngine,seconds,scene);
        check(scene.layers.size()==1&&std::abs(scene.layers[0].width-width*.5)<1e-12,
              "the complementary size intervals grow and shrink independent of serialized order");
    }
    check(prepared(atlasEngine,.625,scene)==peak,"size stages replay deterministically");
    for(const auto& bad:{manifest(stagedSize,"","53"),
                         manifest(replace(stagedSize,"\"sizeExponent\":5","\"sizeExponent\":0"),"","54"),
                         manifest(replace(stagedSize,"[0,0.5]","[0,0.6]"),"","54")}){
        const Bundle invalid(bad);
        check(!atlasEngine.load(invalid.path,error)&&!error.empty(),"invalid exponent, transition overlap or schema");
    }
    const auto biasWithoutVersion=replace(sprite,"\"periodUs\":250000,\"lifetimeUs\":[1000000,1000000]",
        R"("periodUs":0,"burst":1,"lifetimeUs":[1000000,2000000],"lifetimeExponent":2)");
    const Bundle biasedLifetime(manifest(biasWithoutVersion,"","76"));
    check(atlasEngine.load(biasedLifetime.path,error),error);
    const auto lifeUs=1000000+std::uint64_t(unit(0)*unit(0)*1000001);
    const double expiry=.125+double(lifeUs)/1000000;
    const auto beforeExpiry=prepared(atlasEngine,expiry-.000001,scene);
    check(scene.layers.size()==1,"biased particle is alive immediately before its sampled expiry");
    prepared(atlasEngine,expiry,scene);
    check(scene.layers.empty(),"biased particle expires at its sampled lifetime");
    for(const auto& bad:{manifest(biasWithoutVersion,"","75"),
                         manifest(replace(biasWithoutVersion,"\"lifetimeExponent\":2","\"lifetimeExponent\":0"),"","76"),
                         manifest(replace(biasWithoutVersion,"\"lifetimeExponent\":2","\"lifetimeExponent\":65"),"","76")}){
        const Bundle invalid(bad);
        check(!atlasEngine.load(invalid.path,error)&&!error.empty(),"reject unsupported schema or lifetime exponent bounds");
    }
    check(prepared(atlasEngine,expiry-.000001,scene)==beforeExpiry,"biased lifetime rewinds after rejected loads");
    const auto oscillatingForce=replace(sprite,"\"seed\":",
        R"("oscillatePosition":{"frequency":[1,1],"scale":[4,4],"phase":[0,0],"mask":[1,0]},)"
        R"("controlForces":[{"target":{"space":"local","offset":[20,10]},"origin":[0,0],"strength":30,"distance":100}],)"
        R"("seed":)");
    const Bundle newForce(manifest(oscillatingForce,"","76")), oldForce(manifest(oscillatingForce,"","75"));
    check(atlasEngine.load(newForce.path,error),error);
    const auto legacyForceWire=prepared(atlasEngine,.195,scene);
    check(!atlasEngine.load(oldForce.path,error),"older schema rejects an oscillating force chain");
    const auto orderedForce=replace(oscillatingForce,R"("strength":30)",R"("afterOscillation":true,"strength":30)");
    const auto explicitLegacyForce=replace(orderedForce,R"("afterOscillation":true)",R"("afterOscillation":false)");
    const Bundle orderedBundle(manifest(orderedForce,"","82")), omittedOrderBundle(manifest(oscillatingForce,"","82"));
    check(atlasEngine.load(omittedOrderBundle.path,error),error);
    check(prepared(atlasEngine,.195,scene)==legacyForceWire,"omitting force order preserves the legacy sample");
    check(atlasEngine.load(orderedBundle.path,error),error);
    const auto orderedForceWire=prepared(atlasEngine,.195,scene);
    check(orderedForceWire!=legacyForceWire,"manifest force order affects the prepared particle");
    for(const auto& bad:{manifest(orderedForce,"","81"),manifest(explicitLegacyForce,"","82"),
                         manifest(replace(orderedForce,R"("afterOscillation":true)",R"("afterOscillation":1)"),"","82")}){
        const Bundle invalid(bad);
        check(!atlasEngine.load(invalid.path,error)&&!error.empty(),"reject pre-82 or noncanonical force order");
    }
    check(prepared(atlasEngine,.195,scene)==orderedForceWire,"ordered force replays after rejected loads");
    auto leaf=replace(emitter,"\"startUs\":125000,\"periodUs\":250000",R"("startUs":0,"periodUs":0,"burst":1)");
    leaf=replace(leaf,"[1000000,1000000]","[500000,500000]");
    const auto children=R"("particleChildren":[{"asset":1,"blend":"lighter","scale":[2,1],"emitter":)"+leaf+R"(}],"emitter":)";
    const auto withChild=replace(sprite,"\"emitter\":",children);
    const Bundle childBundle(manifest(withChild,"","52"));
    Engine withChildEngine;
    check(withChildEngine.load(childBundle.path,error),error);
    const auto childrenWire=prepared(withChildEngine,.5,scene);
    check(scene.layers.size()==4&&scene.layers[0].x==92&&scene.layers[1].x==84&&
          scene.layers[2].asset==1&&scene.layers[2].x==104&&scene.layers[2].scaleX==2&&
          scene.layers[2].blend=="lighter"&&scene.layers[3].x==88,
          "each child starts at a parent birth and moves in its own scaled frame");
    check(liveshell_prepared::decode_scene(childrenWire.data(),childrenWire.size(),2,fromData,error)&&
          fromData.layers[2].particleSprite&&fromData.layers[2].particleChildren.empty(),
          "children cross the renderer boundary only as fully evaluated sprites");
    prepared(withChildEngine,.625,scene);
    check(scene.layers.size()==5&&scene.layers[3].x==96,"child expires on its own exact lifetime boundary");
    check(prepared(withChildEngine,.5,scene)==childrenWire,"rewind reconstructs the same child births");
    const auto following=replace(withChild,R"("asset":1,"blend":"lighter")",
        R"("asset":1,"blend":"lighter","mode":"eventfollow","offset":[3,0],"angle":90)");
    const Bundle followBundle(manifest(following,"","53"));
    check(withChildEngine.load(followBundle.path,error),error);
    const auto followWire=prepared(withChildEngine,.5,scene);
    check(scene.layers.size()==4&&std::abs(scene.layers[2].x-95)<1e-12&&scene.layers[2].y==114&&scene.layers[2].angle==90&&
          std::abs(scene.layers[3].x-87)<1e-12&&scene.layers[3].y==98,
          "follow anchors each rotated child at the current parent position");
    prepared(withChildEngine,1.25,scene);
    check(prepared(withChildEngine,.5,scene)==followWire,"follow state survives rewind");

    const auto tintedFollow=replace(following,R"("blend":"source-over",)",
        R"("blend":"source-over","color":[0.5,0.75,0.25],"alpha":0.5,)");
    const auto childrenOnly=replace(tintedFollow,R"("particleChildren":)",
        R"("particleChildrenOnly":true,"particleChildren":)");
    const Bundle oldFollowBundle(manifest(tintedFollow,"","99"));
    const Bundle oldChildrenOnlyBundle(manifest(childrenOnly,"","99"));
    const Bundle childrenOnlyBundle(manifest(childrenOnly,"","101"));
    Engine childrenOnlyEngine;
    check(childrenOnlyEngine.load(oldFollowBundle.path,error),error);
    const auto oldFollowWire=prepared(childrenOnlyEngine,.5,scene);
    check(scene.layers.size()==4&&scene.layers[0].asset==0&&scene.layers[1].asset==0,
          "schema 99 draws the parent alongside its event children");
    check(!childrenOnlyEngine.load(oldChildrenOnlyBundle.path,error)&&!error.empty(),
          "schema 99 rejects the children-only particle flag");
    check(prepared(childrenOnlyEngine,.5,scene)==oldFollowWire,"rejected flag preserves schema 99 playback");
    check(childrenOnlyEngine.load(childrenOnlyBundle.path,error),error);
    const auto childrenOnlyWire=prepared(childrenOnlyEngine,.5,scene);
    check(liveshell_prepared::decode_scene(childrenOnlyWire.data(),childrenOnlyWire.size(),2,fromData,error)&&
          fromData.layers.size()==2&&fromData.layers[0].asset==1&&fromData.layers[1].asset==1&&
          std::abs(fromData.layers[0].x-95)<1e-12&&fromData.layers[0].y==114&&
          std::abs(fromData.layers[1].x-87)<1e-12&&fromData.layers[1].y==98&&
          fromData.layers[0].color==std::array<double,3>{.5,.375,.25}&&
          std::abs(fromData.layers[0].alpha-.2)<1e-12&&std::abs(fromData.layers[1].alpha-.4)<1e-12,
          "only the tinted and faded children of the moving parent reach the renderer");
    prepared(childrenOnlyEngine,1.25,scene);
    check(prepared(childrenOnlyEngine,.5,scene)==childrenOnlyWire,"children-only playback survives rewind");

    const std::string fades=R"("fadeInUs":125000,"fadeOutUs":250000)";
    const std::string noFades=R"("fadeInUs":0,"fadeOutUs":0)";
    const auto continuousLeaf=replace(replace(leaf,fades,noFades),
        R"("periodUs":0,"burst":1)",R"("periodUs":250000,"burst":1)");
    const auto burstParent=replace(replace(emitter,fades,noFades),
        R"("startUs":125000,"periodUs":250000)",R"("startUs":125000,"periodUs":0,"burst":1)");
    const auto continuousFollow=replace(replace(following,leaf,continuousLeaf),emitter,burstParent);
    const Bundle continuousFollowBundle(manifest(continuousFollow,"","75"));
    check(withChildEngine.load(continuousFollowBundle.path,error),error);
    prepared(withChildEngine,.125,scene);
    check(scene.layers.size()==2&&scene.layers[1].x==83&&scene.layers[1].y==90,
          "mixed follow starts with a single child burst");
    const auto continuousWire=prepared(withChildEngine,.875,scene);
    check(scene.layers.size()==3&&scene.layers[0].x==104&&
          scene.layers[1].x==107&&scene.layers[1].y==106&&
          scene.layers[2].x==107&&scene.layers[2].y==90,
          "recurring children age from their own births while following the same moving parent");
    check(liveshell_prepared::decode_scene(continuousWire.data(),continuousWire.size(),2,fromData,error)&&
          fromData.layers[1].particleSprite&&fromData.layers[1].particleChildren.empty(),
          "continuous follow reaches the renderer through existing prepared sprites");
    prepared(withChildEngine,1.125,scene);
    check(scene.layers.empty(),"continuous children disappear with the parent at its exact expiration");
    check(prepared(withChildEngine,.875,scene)==continuousWire,"continuous follow rewinds deterministically");
    const Bundle oldContinuousFollow(manifest(continuousFollow,"","74"));
    check(!withChildEngine.load(oldContinuousFollow.path,error),"schema 74 rejects recurring event follow");
    const auto recurringLeaf=replace(continuousLeaf,R"("periodUs":250000,"burst":1)",R"("periodUs":250000)");
    const Bundle recurringFollowBundle(manifest(replace(continuousFollow,continuousLeaf,recurringLeaf),"","75"));
    check(withChildEngine.load(recurringFollowBundle.path,error),error);
    prepared(withChildEngine,.125,scene);
    check(scene.layers.size()==2,"periodic-only Follow emits its first child at parent birth");
    check(prepared(withChildEngine,.875,scene)==continuousWire,
          "periodic-only and mixed Follow have the same cadence after one starting particle");
    {
        const auto perturbedLeaf = replace(continuousLeaf, R"("seed":)",
            R"("turbulence":{"speed":[25,25],"phase":[0,0.2],"scale":0.25,"timeScale":0.1,"mask":[1,0]},"seed":)");
        const auto perturbedFollow = replace(continuousFollow, continuousLeaf, perturbedLeaf);
        const Bundle corrected(manifest(perturbedFollow, "", "148"));
        const Bundle previous(manifest(perturbedFollow, "", "147"));
        Engine followEngine;
        check(followEngine.load(corrected.path, error), error);
        const auto turned = prepared(followEngine, .875, scene);
        check(scene.layers.size()==3&&scene.layers[0].x==104&&std::abs(scene.layers[1].y-106)>1e-3,
              "Event Follow turbulence affects child motion in its local coordinates");
        check(!followEngine.load(previous.path,error),"older source schema rejects Event Follow turbulence");
        prepared(followEngine, 1.125, scene);
        check(scene.layers.empty()&&prepared(followEngine,.875,scene)==turned,
              "turbulent children expire with their parent and rewind exactly");
        const auto fastParent = replace(emitter, R"("periodUs":250000)", R"("periodUs":25000)");
        auto frequentChild = replace(perturbedLeaf, R"("periodUs":250000)", R"("periodUs":100000)");
        frequentChild = replace(frequentChild, R"([500000,500000])", R"([2000000,2000000])");
        const auto tooMuchWork = replace(replace(following, emitter, fastParent), leaf, frequentChild);
        const Bundle overloaded(manifest(tooMuchWork,"","148"));
        check(!followEngine.load(overloaded.path,error)&&error.find("Event Follow turbulence step budget")!=std::string::npos,
              "turbulence charges all overlapping parent schedules");

        const auto warmLeaf = replace(continuousLeaf, R"("seed":)",
            R"("style":{"radius":[0,0],"radialAxes":[1,1],"rotationDegrees":[0,0],"linkedSize":false,"lifetimeFade":[0,0],"warmupUs":375000},"seed":)");
        const auto warmFollow = replace(continuousFollow, continuousLeaf, warmLeaf);
        const auto warmWorld = replace(warmFollow,R"("mode":"eventfollow")",R"("mode":"eventfollow","worldSpace":true)");
        const Bundle warmLocalBundle(manifest(warmFollow, "", "148"));
        const Bundle warmWorldBundle(manifest(warmWorld, "", "148"));
        const Bundle oldWarmBundle(manifest(warmFollow, "", "147"));
        check(followEngine.load(warmLocalBundle.path,error),error);
        prepared(followEngine,.125,scene);
        check(scene.layers.size()==3&&scene.layers[1].y==114&&scene.layers[2].y==98,
              "prewarmed children already have distinct ages at parent birth");
        check(followEngine.load(warmWorldBundle.path,error),error);
        prepared(followEngine,.375,scene);
        check(scene.layers.size()==3&&std::abs(scene.layers[1].x-83)<1e-12&&std::abs(scene.layers[2].x-87)<1e-12,
              "worldspace prewarm clamps earlier anchors to parent birth and offsets subsequent anchors");
        check(!followEngine.load(oldWarmBundle.path,error),"older source schema rejects Event Follow prewarm");

        for(int verticalScale : {3, -3}){
            const Bundle stretched(replace(manifest(continuousFollow,"","75"), R"("x":80,"y":90)",
                R"("x":80,"y":90,"scaleX":2,"scaleY":)" + std::to_string(verticalScale)));
            check(followEngine.load(stretched.path,error),error);
            const auto stretchedWire=prepared(followEngine,.875,scene);
            check(liveshell_prepared::decode_scene(stretchedWire.data(),stretchedWire.size(),2,fromData,error),error);
            const auto& quad=fromData.layers.at(1);
            check(quad.particleQuadBasis.has_value(),"rotated Follow child transports a quad basis");
            check(std::abs(quad.x-134)<1e-6&&std::abs(quad.y-(90+16*verticalScale))<1e-6&&
                  std::abs(quad.particleQuadBasis->right[1]-quad.width*2*verticalScale)<1e-6&&
                  std::abs(quad.particleQuadBasis->up[0]+quad.height*2)<1e-6,
                  "rotated Follow child applies signed parent scale at " + std::to_string(quad.x) + ", " +
                      std::to_string(quad.y) + " with axes " + std::to_string(quad.particleQuadBasis->right[1]) +
                      ", " + std::to_string(quad.particleQuadBasis->up[0]));
        }
    }
    const auto timedLeaf=replace(recurringLeaf,R"("periodUs":250000)",
        R"("periodUs":250000,"delayUs":250000,"durationUs":250000)");
    auto timedFollow=replace(continuousFollow,continuousLeaf,timedLeaf);
    timedFollow=replace(timedFollow,R"("mode":"eventfollow")",R"("mode":"eventfollow","worldSpace":true)");
    const Bundle timedFollowBundle(manifest(timedFollow,"","94"));
    check(withChildEngine.load(timedFollowBundle.path,error),error);
    prepared(withChildEngine,.25,scene);
    check(scene.layers.size()==1,"Follow child waits on the parent particle clock");
    prepared(withChildEngine,.625,scene);
    check(scene.layers.size()==2&&scene.layers[1].x==91,"Follow anchors the child at its delayed birth position");
    prepared(withChildEngine,.875,scene);
    check(scene.layers.size()==1,"Follow child survives cutoff and then expires");

    const Bundle staggeredFollow(manifest(replace(following,leaf,continuousLeaf),"","75"));
    check(withChildEngine.load(staggeredFollow.path,error),error);
    prepared(withChildEngine,.5,scene);
    check(scene.layers.size()==5&&scene.layers[2].x==95&&scene.layers[2].y==114&&
          scene.layers[3].x==95&&scene.layers[3].y==98&&scene.layers[4].x==87&&scene.layers[4].y==98,
          "each live parent starts and advances an independent Follow schedule");
    const auto pooledLeaf=replace(replace(continuousLeaf,"[500000,500000]","[499999,500000]"),
        R"("burst":1)",R"("burst":1,"poolLimit":1)");
    const Bundle pooledFollow(manifest(replace(following,leaf,pooledLeaf),"","75"));
    check(withChildEngine.load(pooledFollow.path,error),error);
    const auto pooledFollowWire=prepared(withChildEngine,.5,scene);
    check(scene.layers.size()==4&&scene.layers[2].x==95&&scene.layers[2].y==114&&
          scene.layers[3].x==87&&scene.layers[3].y==98,"each parent has its own saturated Follow pool");
    prepared(withChildEngine,.625,scene);
    check(scene.layers.size()==6&&scene.layers[3].x==99&&scene.layers[3].y==90&&
          scene.layers[4].x==91&&scene.layers[4].y==106&&scene.layers[5].x==83&&scene.layers[5].y==90,
          "the next recurring child fills its parent's pool after expiration");
    check(prepared(withChildEngine,.5,scene)==pooledFollowWire,"variable-lifetime Follow pools rewind deterministically");

    const auto fastLeaf=replace(replace(continuousLeaf,"[500000,500000]","[2000000,2000000]"),
        R"("periodUs":250000)",R"("periodUs":10000)");
    const Bundle heavyFollowBundle(manifest(replace(following,leaf,fastLeaf),"","75"));
    check(!withChildEngine.load(heavyFollowBundle.path,error)&&error.find("particle candidate budget exceeded")!=std::string::npos,
          "continuous Follow counts overlapping schedules from every live parent in the candidate budget");
    const auto longLeaf=replace(continuousLeaf,"[500000,500000]","[1250000,1250000]");
    const Bundle longFollowBundle(manifest(replace(continuousFollow,continuousLeaf,longLeaf),"","75"));
    check(withChildEngine.load(longFollowBundle.path,error),error);
    prepared(withChildEngine,1.124999,scene);
    check(scene.layers.size()==5,"long-lived child sprites remain while the parent is alive");
    prepared(withChildEngine,1.125,scene);
    check(scene.layers.empty(),"long-lived child sprites are clipped to the parent lifetime");

    const auto worldFollow=replace(continuousFollow,R"("mode":"eventfollow")",R"("mode":"eventfollow","worldSpace":true)");
    const Bundle worldFollowBundle(manifest(worldFollow,"","75"));
    check(withChildEngine.load(worldFollowBundle.path,error),error);
    prepared(withChildEngine,.25,scene);
    check(scene.layers.size()==2&&scene.layers[0].x==84&&scene.layers[1].x==83&&scene.layers[1].y==98,
          "world-space child keeps the first parent birth anchor");
    const auto worldWire=prepared(withChildEngine,.875,scene);
    check(scene.layers.size()==3&&scene.layers[1].x==99&&scene.layers[1].y==106&&
          scene.layers[2].x==107&&scene.layers[2].y==90,
          "world-space recurring children keep each historical parent anchor");
    prepared(withChildEngine,1.125,scene);
    check(scene.layers.empty()&&prepared(withChildEngine,.875,scene)==worldWire,
          "world-space children expire with the parent and rewind deterministically");
    for(const auto& bad:{
        manifest(replace(following,R"("mode":"eventfollow")",R"("mode":"eventfollow","worldSpace":true)"),"","74"),
        manifest(replace(worldFollow,R"("worldSpace":true)",R"("worldSpace":false)"),"","75"),
        manifest(replace(worldFollow,R"("mode":"eventfollow")",R"("mode":"static")"),"","75")}){
        const Bundle invalid(bad);
        check(!withChildEngine.load(invalid.path,error),"worldSpace requires true and a schema 75 Follow link");
    }

    for(const auto* parentRenderer:{
        R"("trail":{"length":0.25,"minLength":2,"maxLength":16},)",
        R"("rope":{"trailSeconds":0.5,"uvScale":2,"segments":4,"subdivision":2,"scroll":true,"smooth":false,"fadeAlpha":true,"fadeSize":true,"repeat":true},)"}){
        const auto renderedParent=replace(emitter,R"("seed":)",std::string(parentRenderer)+R"("seed":)");
        const auto renderedFollow=replace(following,emitter,renderedParent);
        const Bundle oldRenderedFollow(manifest(renderedFollow,"","74"));
        check(!withChildEngine.load(oldRenderedFollow.path,error),"schema 74 rejects Follow on a trail or rope");
        const Bundle renderedFollowBundle(manifest(renderedFollow,"","75"));
        check(withChildEngine.load(renderedFollowBundle.path,error),error);
        prepared(withChildEngine,.5,scene);
        check(scene.layers.size()>=3&&scene.layers[scene.layers.size()-2].asset==1&&
              std::abs(scene.layers[scene.layers.size()-2].x-95)<1e-12&&
              scene.layers.back().asset==1&&std::abs(scene.layers.back().x-87)<1e-12,
              "trail and rope rendering preserve each live particle's Follow anchor");
    }

    auto stationary=replace(withChild,R"("asset":1,"blend":"lighter")",
        R"("asset":1,"blend":"lighter","mode":"static","offset":[-5,10])");
    stationary=replace(stationary,R"("periodUs":0,"burst":1)",R"("periodUs":250000)");
    stationary=replace(stationary,R"("startUs":125000,"periodUs":250000)",R"("startUs":125000,"periodUs":0)");
    const Bundle staticBundle(manifest(stationary,"","53"));
    check(withChildEngine.load(staticBundle.path,error),error);
    prepared(withChildEngine,.124999,scene);
    check(scene.layers.empty(),"static child waits for source activation");
    const auto staticWire=prepared(withChildEngine,.5,scene);
    check(scene.layers.size()==2&&scene.layers[0].asset==1&&scene.layers[0].x==99&&scene.layers[0].y==100&&
          scene.layers[1].x==83,"static child emits independently with zero parent births and a shared origin");
    prepared(withChildEngine,2,scene);
    check(prepared(withChildEngine,.5,scene)==staticWire,"independent continuous child rewinds");
    const auto animatedLeaf=replace(leaf,"\"seed\":",
        R"("spriteFrames":{"mode":"sequence","assets":[1,2],"border":1},"seed":)");
    auto childAtlasManifest=manifest(replace(withChild,leaf,animatedLeaf),"","55");
    childAtlasManifest=replace(childAtlasManifest,R"({"name":"sibling","width":1,"height":1,"length":4,"offset":4})",
        R"({"name":"first","role":"particle-atlas","width":3,"height":3,"length":36,"offset":4},{"name":"second","role":"particle-atlas","width":3,"height":3,"length":36,"offset":40})");
    std::vector<std::uint8_t> childRaster(76,255);
    for(std::size_t i=4;i<childRaster.size();i+=4) {
        childRaster[i]=i<40?100:200;
        childRaster[i+1]=childRaster[i+2]=0;
    }
    const Bundle childAtlasBundle(childAtlasManifest,childRaster.data(),childRaster.size());
    check(withChildEngine.load(childAtlasBundle.path,error),error);
    const auto atlasChildWire=prepared(withChildEngine,.25,scene);
    check(scene.layers.size()==2&&scene.layers[1].asset==1&&scene.layers[1].nextFrameAsset==2&&
          scene.layers[1].atlasBorder&&scene.layers[1].nextFrameWeight==.5,
          "child sprite sequence uses the child's own lifetime and halo-adjusted cells");
    check(liveshell_prepared::decode_scene(atlasChildWire.data(),atlasChildWire.size(),3,fromData,error)&&
          fromData.layers[1].atlasBorder&&fromData.layers[1].nextFrameAsset==2,
          "child atlas emits the existing prepared renderer record");
    const auto childTrailManifest=replace(
        replace(childAtlasManifest,"\"version\":55","\"version\":97"),animatedLeaf,
        replace(animatedLeaf,"\"seed\":",R"("trail":{"length":0.25,"minLength":2,"maxLength":16},"seed":)"));
    const Bundle oldChildTrailBundle(replace(childTrailManifest,"\"version\":97","\"version\":96"),
                                     childRaster.data(),childRaster.size());
    check(!withChildEngine.load(oldChildTrailBundle.path,error)&&!error.empty(),
          "schema 96 rejects a child sprite trail");
    check(prepared(withChildEngine,.25,scene)==atlasChildWire&&
          scene.layers[1].width==4&&scene.layers[1].height==4&&!scene.layers[1].particleQuadBasis,
          "the ordinary child stays unstretched after rejection");
    const Bundle childTrailBundle(childTrailManifest,childRaster.data(),childRaster.size());
    check(withChildEngine.load(childTrailBundle.path,error),error);
    const auto childTrailWire=prepared(withChildEngine,.25,scene);
    check(scene.layers.size()==2&&scene.layers[0].asset==0&&scene.layers[0].height==4&&
          !scene.layers[0].particleQuadBasis&&scene.layers[1].width==4&&scene.layers[1].height==32&&
          scene.layers[1].particleQuadBasis&&
          scene.layers[1].particleQuadBasis->right==std::array<double,2>{0,-4}&&
          scene.layers[1].particleQuadBasis->up==std::array<double,2>{64,0}&&
          scene.layers[1].asset==1&&scene.layers[1].nextFrameAsset==2&&scene.layers[1].nextFrameWeight==.5,
          "schema 97 stretches and orients the child along its velocity while preserving its sprite sequence");
    prepared(withChildEngine,.375,scene);
    check(prepared(withChildEngine,.25,scene)==childTrailWire,"child sprite trail rewinds deterministically");
    check(liveshell_prepared::decode_scene(childTrailWire.data(),childTrailWire.size(),3,fromData,error)&&
          fromData.layers[1].particleQuadBasis&&
          fromData.layers[1].particleQuadBasis->up==std::array<double,2>{64,0},
          "child sprite trail preserves its stretched basis in the GPU helper record");
    check(withChildEngine.render(actual.data(),.25,error),error);
    const auto trailPixel=(89*320+67)*4;
    const auto trailRed=actual[trailPixel];
    check(withChildEngine.load(childAtlasBundle.path,error),error);
    check(withChildEngine.render(actual.data(),.25,error),error);
    check(trailRed>actual[trailPixel],"the software trail paints beyond the ordinary child sprite");
    const auto mixPixel=(89*320+88)*4;
    check(actual[mixPixel]==120&&actual[mixPixel+1]==0&&actual[mixPixel+2]==0,
          "software mixes the child atlas cells before applying child alpha");
    const auto randomChildManifest=replace(childAtlasManifest,"\"sequence\"","\"randomframe\"");
    const Bundle randomChildBundle(randomChildManifest,childRaster.data(),childRaster.size());
    check(withChildEngine.load(randomChildBundle.path,error),error);
    prepared(withChildEngine,.2,scene);
    const auto randomCell=scene.layers[1].asset;
    prepared(withChildEngine,.3,scene);
    check(scene.layers[1].asset==randomCell&&scene.layers[1].nextFrameAsset==-1&&scene.layers[1].atlasBorder,
          "random child cell stays fixed until the child expires");
    for(const auto& bad:{replace(childAtlasManifest,"\"version\":55","\"version\":54"),
                         replace(childAtlasManifest,"\"assets\":[1,2]","\"assets\":[2,1]"),
                         replace(childAtlasManifest,"\"assets\":[1,2]","\"assets\":[1,0]")}){
        const Bundle invalid(bad,childRaster.data(),childRaster.size());
        check(!withChildEngine.load(invalid.path,error)&&!error.empty(),"child atlas schema, first frame and role enforced");
    }
    const auto gainLeaf=replace(leaf,"\"seed\":",R"("overbright":3,"seed":)");
    const auto gainParent=replace(emitter,"\"seed\":",R"("overbright":2,"seed":)");
    const auto gainScene=replace(replace(replace(withChild,leaf,gainLeaf),emitter,gainParent),
        R"("blend":"source-over")",R"("blend":"lighter")");
    const Bundle gainBundle(manifest(gainScene,"","56"));
    check(withChildEngine.load(gainBundle.path,error),error);
    const auto gainWire=prepared(withChildEngine,.25,scene);
    check(scene.layers.size()==2&&scene.layers[0].particleOverbright==2&&scene.layers[1].particleOverbright==3,
          "parent and child use independently authored material gain");
    check(liveshell_prepared::decode_scene(gainWire.data(),gainWire.size(),2,fromData,error)&&
          fromData.layers[0].particleOverbright==2&&fromData.layers[1].particleOverbright==3,
          "gain survives the packed GPU request without altering the ordinary layer layout");
    for(const auto& bad:{manifest(gainScene,"","55"),
                         manifest(replace(gainScene,"\"overbright\":3","\"overbright\":17"),"","56"),
                         manifest(replace(gainScene,R"("blend":"lighter")",R"("blend":"source-over")"),"","56")}){
        const Bundle invalid(bad);
        check(!withChildEngine.load(invalid.path,error)&&!error.empty(),"overbright schema, value and blend enforced");
    }
    auto translucentGainScene=gainScene;
    for(int n=0;n<2;++n)
        translucentGainScene=replace(translucentGainScene,R"("blend":"lighter")",R"("blend":"source-over")");
    const Bundle translucentGainBundle(manifest(translucentGainScene,"","87"));
    check(withChildEngine.load(translucentGainBundle.path,error),error);
    const auto translucentWire=prepared(withChildEngine,.25,scene);
    check(liveshell_prepared::decode_scene(translucentWire.data(),translucentWire.size(),2,fromData,error)&&
          fromData.layers.size()==2&&fromData.layers[0].blend=="source-over"&&fromData.layers[1].blend=="source-over"&&
          fromData.layers[0].particleOverbright==2&&fromData.layers[1].particleOverbright==3,
          "translucent gain on parent and child survives the packed GPU request");
    const Bundle oldTranslucentGainBundle(manifest(translucentGainScene,"","86"));
    check(!withChildEngine.load(oldTranslucentGainBundle.path,error)&&error.find("schema 87")!=std::string::npos,
          "legacy schema rejects translucent overbright");
    const auto angular=R"("angularMotion":{"velocity":[-120,-120],"acceleration":60,"drag":0.35},"seed":)";
    const auto turning=replace(sprite,"\"seed\":",angular);
    const Bundle angularBundle(manifest(turning,"","57"));
    check(withChildEngine.load(angularBundle.path,error),error);
    const auto rotationWire=prepared(withChildEngine,.302321,scene);
    constexpr std::uint64_t angularAge=177321;
    double angle=0, velocity=-120;
    const auto ticks=angularAge*60;
    for(std::uint64_t tick=0;tick<ticks/1000000;++tick){
        angle+=velocity/60;
        velocity=(velocity+1)*(1-.35/60);
    }
    angle+=velocity*(ticks%1000000)/60000000.;
    check(scene.layers.size()==1&&std::abs(scene.layers[0].angle-angle)<1e-10,
          "angular rotation matches the independent sequential 60 Hz recurrence");
    prepared(withChildEngine,1.75,scene);
    check(prepared(withChildEngine,.302321,scene)==rotationWire,"angular motion rewinds without advancing its RNG");
    check(liveshell_prepared::decode_scene(rotationWire.data(),rotationWire.size(),2,fromData,error)&&
          fromData.layers[0].angle==scene.layers[0].angle,"rotation travels through the ordinary prepared transform");
    for(const auto& bad:{manifest(turning,"","56"),
                         manifest(replace(turning,"[-120,-120]","[0,-120]"),"","57"),
                         manifest(replace(turning,"\"drag\":0.35","\"drag\":-10000"),"","57")}){
        const Bundle invalid(bad);
        check(!withChildEngine.load(invalid.path,error)&&!error.empty(),"angular version, malformed range and unstable drag");
    }
    const auto refractive=replace(sprite,"\"emitter\":",
        R"("particleRefraction":{"normalAsset":1,"amount":0.125},"emitter":)");
    const auto refractionManifest=replace(manifest(refractive,"","58"),
        R"("name":"sibling")",R"("name":"normal","role":"data")");
    const Bundle refractionBundle(refractionManifest);
    check(withChildEngine.load(refractionBundle.path,error),error);
    const auto refractedWire=prepared(withChildEngine,.5,scene);
    check(scene.layers.size()==2&&scene.layers[0].particleCaptureStart&&!scene.layers[1].particleCaptureStart&&
          scene.layers[1].particleRefraction->normalAsset==1,"one snapshot starts a refractive source's sprite run");
    check(liveshell_prepared::decode_scene(refractedWire.data(),refractedWire.size(),2,fromData,error)&&
          fromData.layers[0].particleCaptureStart&&fromData.layers[1].particleRefraction->amount==.125,
          "refraction sampling survives prepared handoff");
    auto invalidRun=scene;invalidRun.layers[0].particleCaptureStart=false;
    std::vector<std::uint8_t> invalidWire;
    check(!liveshell_prepared::encode_scene(invalidRun,2,invalidWire,error),"refraction requires an initial snapshot");
    const auto captureOnlyManifest=replace(replace(replace(refractionManifest,"\"version\":58","\"version\":135"),
        "\"normalAsset\":1","\"normalAsset\":-1"),"\"amount\":0.125","\"amount\":0");
    const Bundle captureOnly(captureOnlyManifest);
    check(withChildEngine.load(captureOnly.path,error),error);
    const auto captureWire=prepared(withChildEngine,.5,scene);
    check(liveshell_prepared::decode_scene(captureWire.data(),captureWire.size(),2,fromData,error)&&
          fromData.layers[0].particleCaptureStart&&fromData.layers[1].particleRefraction&&
          fromData.layers[1].particleRefraction->normalAsset==-1&&fromData.layers[1].particleRefraction->amount==0,
          "absent normal index retains scene capture through prepared transport");
    const Bundle captureLegacy(replace(captureOnlyManifest,"\"version\":135","\"version\":134"));
    check(!withChildEngine.load(captureLegacy.path,error),"old schema rejects a refraction capture without a normal");
    const Bundle captureWithOffset(replace(captureOnlyManifest,"\"amount\":0","\"amount\":0.1"));
    check(!withChildEngine.load(captureWithOffset.path,error),"an absent normal requires zero displacement");
    check(prepared(withChildEngine,.5,scene)==captureWire,"rejected refraction controls preserve playback");
    for(const auto& bad:{replace(refractionManifest,"\"version\":58","\"version\":57"),
                         manifest(refractive,"","58"),
                         replace(refractionManifest,"\"amount\":0.125","\"amount\":2"),
                         replace(refractionManifest,"\"blend\":\"source-over\"","\"blend\":\"lighter\"")}){
        const Bundle invalid(bad);
        check(!withChildEngine.load(invalid.path,error)&&!error.empty(),"refraction schema, normal role, amount and blend");
    }
    const auto additiveRefraction=replace(replace(replace(refractionManifest,
        "\"version\":58","\"version\":95"),"\"amount\":0.125","\"amount\":2"),
        "\"blend\":\"source-over\"","\"blend\":\"lighter\"");
    const Bundle additiveRefractionBundle(additiveRefraction);
    check(withChildEngine.load(additiveRefractionBundle.path,error),error);
    const auto additiveRefractionWire=prepared(withChildEngine,.5,scene);
    check(liveshell_prepared::decode_scene(additiveRefractionWire.data(),additiveRefractionWire.size(),2,fromData,error)&&
          !fromData.layers.empty()&&fromData.layers.front().blend=="lighter"&&
          fromData.layers.front().particleRefraction&&fromData.layers.front().particleRefraction->amount==2,
          "strong additive refraction survives prepared handoff");
    const auto refractiveGain=replace(refractionManifest,"\"seed\":",R"("overbright":1.2,"seed":)");
    const Bundle oldRefractiveGainBundle(refractiveGain);
    check(!withChildEngine.load(oldRefractiveGainBundle.path,error)&&error.find("schema 87")!=std::string::npos,
          "legacy refraction schema rejects translucent overbright");
    const Bundle refractiveGainBundle(replace(refractiveGain,"\"version\":58","\"version\":87"));
    check(withChildEngine.load(refractiveGainBundle.path,error),error);
    const auto refractiveGainWire=prepared(withChildEngine,.5,scene);
    check(liveshell_prepared::decode_scene(refractiveGainWire.data(),refractiveGainWire.size(),2,fromData,error)&&
          fromData.layers[0].particleOverbright==1.2&&fromData.layers[0].particleCaptureStart&&
          fromData.layers[1].particleOverbright==1.2&&fromData.layers[1].particleRefraction->amount==.125,
          "refractive gain preserves the prepared snapshot and displacement");
    const std::string trail = R"({"length":0.25,"minLength":2,"maxLength":16})";
    const auto trailLayer = replace(sprite, "\"seed\":", "\"trail\":" + trail + ",\"seed\":");
    const Bundle trailBundle(manifest(trailLayer, "", "59"));
    check(withChildEngine.load(trailBundle.path, error), error);
    prepared(withChildEngine, .3, scene);
    check(scene.layers.size() == 1 && scene.layers[0].width == 4 && scene.layers[0].height == 32 &&
          std::abs(scene.layers[0].angle + 90) < 1e-10, "schema 59 applies the authored trail");
    auto fastTrail = replace(trailLayer, "\"periodUs\":250000", "\"periodUs\":1000");
    fastTrail = replace(fastTrail, "[1000000,1000000]", "[200000,200000]");
    fastTrail = replace(fastTrail, "\"fadeInUs\":125000,\"fadeOutUs\":250000", "\"fadeInUs\":0,\"fadeOutUs\":0");
    fastTrail = replace(fastTrail, "[[32,0],[32,0]]", "[[-15000,0],[15000,0]]");
    const Bundle fastTrailBundle(manifest(fastTrail, "", "59"));
    check(withChildEngine.load(fastTrailBundle.path, error), error);
    prepared(withChildEngine, .3755, scene);
    check(scene.layers.size() == 200, "a bounded fast trail supports 200 scheduled sprites");
    const Bundle excessiveTrailBundle(manifest(replace(fastTrail, "[200000,200000]", "[300000,300000]"), "", "59"));
    check(!withChildEngine.load(excessiveTrailBundle.path, error) && !error.empty(),
          "a fast trail rejects a schedule exceeding the raw candidate budget");
    const Bundle oldTrailBundle(manifest(trailLayer, "", "58"));
    check(!withChildEngine.load(oldTrailBundle.path, error) &&
          error.find("Invalid sprite2d emitter manifest fields") != std::string::npos,
          "schema 58 rejects trail metadata");
    for(const auto* malformed : {"null", "[]", R"({"length":0.25,"minLength":2})",
                                 R"({"length":0.25,"minLength":2,"maxLength":16,"extra":0})",
                                 R"({"length":"0.25","minLength":2,"maxLength":16})",
                                 R"({"length":1e999,"minLength":2,"maxLength":16})",
                                 R"({"length":-0.25,"minLength":2,"maxLength":16})",
                                 R"({"length":17,"minLength":2,"maxLength":16})",
                                 R"({"length":0.25,"minLength":-1,"maxLength":16})",
                                 R"({"length":0.25,"minLength":2,"maxLength":65})",
                                 R"({"length":0.25,"minLength":16,"maxLength":2})"}){
        const Bundle invalid(manifest(replace(trailLayer, trail, malformed), "", "59"));
        check(!withChildEngine.load(invalid.path, error) && !error.empty(),
              std::string("reject malformed trail ") + malformed);
    }
    const auto longTrailManifest = [&](const std::string& bounds, const std::string& version) {
        return manifest(replace(trailLayer, trail, bounds), "", version);
    };
    const Bundle legacyMaxTrail(longTrailManifest(R"({"length":3.125,"minLength":2,"maxLength":64})", "133"));
    check(withChildEngine.load(legacyMaxTrail.path, error), error);
    prepared(withChildEngine, .3, scene);
    check(scene.layers.size() == 1 && scene.layers[0].height == 4 * 64,
          "schema 133 clamps trails to its authored maximum of 64");
    const Bundle minimumAtLimit(longTrailManifest(R"({"length":3.125,"minLength":1024,"maxLength":1024})", "134"));
    check(withChildEngine.load(minimumAtLimit.path, error), error);
    prepared(withChildEngine, .3, scene);
    check(scene.layers.size() == 1 && scene.layers[0].height == 4 * 1024,
          "schema 134 accepts a minimum and maximum of 1024");
    const Bundle longTrail(longTrailManifest(R"({"length":3.125,"minLength":2,"maxLength":1024})", "134"));
    check(withChildEngine.load(longTrail.path, error), error);
    const auto longTrailWire = prepared(withChildEngine, .3, scene);
    check(scene.layers.size() == 1 && scene.layers[0].width == 4 && scene.layers[0].height == 4 * 100 &&
          std::abs(scene.layers[0].angle + 90) < 1e-10, "schema 134 prepares the full 100x stretch along velocity");
    check(liveshell_prepared::decode_scene(longTrailWire.data(), longTrailWire.size(), 2, fromData, error) &&
          fromData.layers.size() == 1 && fromData.layers[0].height == 4 * 100,
          "prepared transport preserves the 100x trail stretch");
    const Bundle overLegacyLimit(longTrailManifest(R"({"length":3.125,"minLength":2,"maxLength":65})", "133"));
    check(!withChildEngine.load(overLegacyLimit.path, error) && !error.empty(), "schema 133 rejects a maximum of 65");
    const Bundle overLongLimit(longTrailManifest(R"({"length":3.125,"minLength":2,"maxLength":1025})", "134"));
    check(!withChildEngine.load(overLongLimit.path, error) && !error.empty(), "schema 134 rejects a maximum of 1025");
    check(prepared(withChildEngine, .3, scene) == longTrailWire, "rejected long trail bounds preserve playback");
    const std::string radial = R"({"speed":[-40,-40],"sign":[1,1]})";
    auto radialLayer = replace(sprite, "\"seed\":", "\"radialEmission\":" + radial + ",\"seed\":");
    const std::string radialStyle =
        R"({"radius":[5,5],"radialAxes":[1,1],"rotationDegrees":[0,0],"warmupUs":0,"lifetimeFade":[0,0],"linkedSize":false})";
    radialLayer = replace(radialLayer, "\"seed\":", "\"style\":" + radialStyle + ",\"seed\":");
    radialLayer = replace(radialLayer, "\"box\":[[0,0],[0,0]]", "\"box\":[[3,4],[3,4]]");
    radialLayer = replace(radialLayer, "\"velocity\":[[32,0],[32,0]]", "\"velocity\":[[0,0],[0,0]]");
    radialLayer = replace(radialLayer, "\"periodUs\":250000", "\"periodUs\":500000");
    radialLayer = replace(radialLayer, "\"fadeInUs\":125000", "\"fadeInUs\":0");
    const Bundle radialBundle(manifest(radialLayer, "", "60"));
    check(withChildEngine.load(radialBundle.path, error), error);
    prepared(withChildEngine, .125, scene);
    check(scene.layers.size() == 1, "the radial emitter spawns one visible particle at birth");
    const double radialX = scene.layers[0].x - 83, radialY = scene.layers[0].y - 94;
    check(radialX >= 0 && radialY >= 0 && std::abs(std::hypot(radialX, radialY) - 5) < 1e-10,
          "signed radial spawn starts in the selected quadrant");
    const auto radialWire = prepared(withChildEngine, .375, scene);
    check(scene.layers.size() == 1 && std::abs(scene.layers[0].x - (83 - radialX)) < 1e-10 &&
          std::abs(scene.layers[0].y - (94 - radialY)) < 1e-10,
          "schema 60 applies signed radial motion to prepared position");
    prepared(withChildEngine, 2, scene);
    check(prepared(withChildEngine, .375, scene) == radialWire, "rewind reproduces radial launch");
    const Bundle oldRadialBundle(manifest(radialLayer, "", "59"));
    check(!withChildEngine.load(oldRadialBundle.path, error) && !error.empty(),
          "schema 59 rejects radial emission metadata");
    const Bundle mixedVelocityBundle(manifest(replace(radialLayer, "\"velocity\":[[0,0],[0,0]]",
                                                      "\"velocity\":[[0,0],[0,1]]"), "", "60"));
    check(!withChildEngine.load(mixedVelocityBundle.path, error) && !error.empty(),
          "radial launch rejects concurrent rectangular launch velocity");
    const Bundle noRadialAxesBundle(manifest(replace(radialLayer, "\"radialAxes\":[1,1]",
                                                     "\"radialAxes\":[0,0]"), "", "60"));
    check(!withChildEngine.load(noRadialAxesBundle.path, error) && !error.empty(),
          "nonzero radial speed requires an active axis");
    for (const auto* malformed : {"null", "[]", R"({"speed":[0,40]})",
                                  R"({"speed":[0,40],"sign":[1,0],"extra":0})",
                                  R"({"speed":[0,1e999],"sign":[1,0]})",
                                  R"({"speed":[40,0],"sign":[1,0]})",
                                  R"({"speed":[-10001,40],"sign":[1,0]})",
                                  R"({"speed":[0,10001],"sign":[1,0]})",
                                  R"({"speed":[0,40],"sign":[-2,1]})",
                                  R"({"speed":[0,40],"sign":[0.5,1]})",
                                  R"({"speed":[0,40],"sign":[1,0,1]})"}) {
        const Bundle invalid(manifest(replace(radialLayer, radial, malformed), "", "60"));
        check(!withChildEngine.load(invalid.path, error) && !error.empty(),
              std::string("reject malformed radial emission ") + malformed);
    }
    check(prepared(withChildEngine, .375, scene) == radialWire,
          "failed radial emission loads preserve the previously prepared scene");
    auto fastRadial = replace(radialLayer, "\"seed\":", "\"trail\":" + trail + ",\"seed\":");
    fastRadial = replace(fastRadial, "[-40,-40]", "[-20000,20000]");
    const Bundle fastRadialBundle(manifest(fastRadial, "", "60"));
    check(withChildEngine.load(fastRadialBundle.path, error), error);
    prepared(withChildEngine, .375, scene);
    check(scene.layers.size() == 1 && std::isfinite(scene.layers[0].angle),
          "radial launch supports the wider velocity bounds of a trail");
    const Bundle excessiveRadialBundle(manifest(replace(fastRadial, "[-20000,20000]",
                                                        "[-20001,20000]"), "", "60"));
    check(!withChildEngine.load(excessiveRadialBundle.path, error) && !error.empty(),
          "radial launch rejects speed beyond the trail velocity bound");
    const std::string turbulence = R"({"speed":[100,150],"phase":[0,5],"scale":0.002,"timeScale":0.01,"mask":[1,0]})";
    const std::string turbulentVelocity =
        R"({"speed":[100,250],"phase":[0,0.1],"scale":0.1,"timeScale":1,"forward":[0,1],"offset":-0.5})";
    const auto quietEmitter = replace(sprite, "[[32,0],[32,0]]", "[[0,0],[0,0]]");
    const auto turbulenceLayer = replace(quietEmitter, "\"seed\":", "\"turbulence\":" + turbulence + ",\"seed\":");
    const auto turbulentVelocityLayer = replace(quietEmitter, "\"seed\":",
        "\"turbulentVelocity\":" + turbulentVelocity + ",\"seed\":");
    const auto combinedTurbulenceLayer = replace(turbulenceLayer, "\"seed\":",
        "\"turbulentVelocity\":" + turbulentVelocity + ",\"seed\":");
    const Bundle combinedTurbulenceBundle(manifest(combinedTurbulenceLayer, "", "72"));
    check(withChildEngine.load(combinedTurbulenceBundle.path, error), error);
    const auto turbulentWire = prepared(withChildEngine, .375, scene);
    check(!scene.layers.empty(), "schema 72 prepares a scene with both turbulence fields");
    for (const auto& layer : {turbulenceLayer, turbulentVelocityLayer}) {
        const Bundle legacy(manifest(layer, "", "71"));
        check(!withChildEngine.load(legacy.path, error) && !error.empty(),
              "schema 71 rejects each turbulence field");
    }
    for (const auto* malformed : {"null", "[]", R"({"speed":[100,150],"phase":[0,5],"scale":0.002,"mask":[1,0]})",
                                  R"({"speed":[100,150],"phase":[0,5],"scale":0.002,"timeScale":0.01,"mask":[1,0],"extra":0})",
                                  R"({"speed":[100,150],"phase":[0,5],"scale":0.002,"timeScale":0.01,"mask":[1,0,0]})",
                                  R"({"speed":[100,1e999],"phase":[0,5],"scale":0.002,"timeScale":0.01,"mask":[1,0]})"}) {
        const Bundle invalid(manifest(replace(turbulenceLayer, turbulence, malformed), "", "72"));
        check(!withChildEngine.load(invalid.path, error) && !error.empty(),
              std::string("reject malformed turbulence ") + malformed);
    }
    for (const auto& malformed : {std::string("null"), replace(turbulentVelocity, "-0.5", "\"-0.5\""),
             replace(turbulentVelocity, "[0,1]", "[0,1,0]"),
             replace(turbulentVelocity, "\"offset\":-0.5", "\"right\":[0,0,1]"),
             replace(turbulentVelocity, "\"offset\":-0.5", "\"offset\":-0.5,\"extra\":0")}) {
        const Bundle invalid(manifest(replace(turbulentVelocityLayer, turbulentVelocity, malformed), "", "72"));
        check(!withChildEngine.load(invalid.path, error) && !error.empty(),
              "reject malformed turbulent velocity " + malformed);
    }
    for (const auto& malformed : {replace(turbulence, "[100,150]", "[150,100]"),
             replace(turbulence, "[100,150]", "[0,10001]"),
             replace(turbulence, "[0,5]", "[-10001,5]"),
             replace(turbulence, "0.002", "16.01"),
             replace(turbulence, "0.01", "10001"),
             replace(turbulence, "[1,0]", "[1.01,0]")}) {
        const Bundle invalid(manifest(replace(turbulenceLayer, turbulence, malformed), "", "72"));
        check(!withChildEngine.load(invalid.path, error) && !error.empty(),
              "reject out-of-range turbulence " + malformed);
    }
    for (const auto& malformed : {replace(turbulentVelocity, "[100,250]", "[-1,250]"),
             replace(turbulentVelocity, "\"scale\":0.1", "\"scale\":2.01"),
             replace(turbulentVelocity, "[0,1]", "[0,0]"),
             replace(turbulentVelocity, "-0.5", "-7")}) {
        const Bundle invalid(manifest(replace(turbulentVelocityLayer, turbulentVelocity, malformed), "", "72"));
        check(!withChildEngine.load(invalid.path, error) && !error.empty(),
              "reject out-of-range turbulent velocity " + malformed);
    }
    const auto quietLeaf = replace(leaf, "[[32,0],[32,0]]", "[[0,0],[0,0]]");
    const auto turbulentLeaf = replace(quietLeaf, "\"seed\":",
        "\"turbulentVelocity\":" + turbulentVelocity + ",\"seed\":");
    const Bundle turbulentChild(manifest(replace(withChild, leaf, turbulentLeaf), "", "72"));
    check(withChildEngine.load(turbulentChild.path, error), error);
    prepared(withChildEngine, .5, scene);
    check(scene.layers.size() == 4 && scene.layers[2].asset == 1 && scene.layers[2].x != 80 &&
          scene.layers[2].y != 90, "event child evaluates its turbulent launch");
    check(withChildEngine.load(combinedTurbulenceBundle.path, error), error);
    const auto forcedLeaf = replace(quietLeaf, "\"seed\":", "\"turbulence\":" + turbulence + ",\"seed\":");
    const Bundle forcedChild(manifest(replace(withChild, leaf, forcedLeaf), "", "72"));
    check(!withChildEngine.load(forcedChild.path, error) && !error.empty(),
          "event child rejects the turbulence operator");
    check(prepared(withChildEngine, .375, scene) == turbulentWire,
          "failed turbulence loads preserve the previously prepared scene");
    const auto latticeForce = replace(replace(replace(turbulence, "[100,150]", "[120,120]"), "[0,5]", "[0,0]"),
                                      "\"scale\":0.002,\"timeScale\":0.01", "\"scale\":0.5,\"timeScale\":0");
    for (const auto x : {1, 2}) {
        const auto position = "[" + std::to_string(x) + ",0]";
        const auto layer = replace(replace(turbulenceLayer, turbulence, latticeForce),
                                   "\"box\":[[0,0],[0,0]]", "\"box\":[" + position + "," + position + "]");
        const Bundle forceBundle(manifest(layer, "", "72"));
        check(withChildEngine.load(forceBundle.path, error), error);
        prepared(withChildEngine, .15, scene);
        // At the lattice corners (1,0) and (2,0), the field gradients are
        // diagonal with opposite signs. The first tick adds velocity only.
        // The remaining half tick uses that velocity with Y masked out.
        const double deltaX = (x == 1 ? -1 : 1) / (60 * std::sqrt(2.));
        check(scene.layers.size() == 1 && std::abs(scene.layers[0].x - (80 + x + deltaX)) < 1e-9 &&
              scene.layers[0].y == 90, "planar force preserves its signed mask and position-first integration");
    }
    const auto boundedForce = replace(turbulenceLayer, "[1000000,1000000]", "[9000000,9000000]");
    const Bundle boundedForceBundle(manifest(boundedForce, "", "72"));
    check(withChildEngine.load(boundedForceBundle.path, error), error);
    const auto secondForce = replace(boundedForce, "\"node\":0", "\"node\":1");
    for(const char* version : {"72", "115"}) {
        const Bundle excessiveForceBundle(manifest(boundedForce + "," + secondForce, "", version));
        check(!withChildEngine.load(excessiveForceBundle.path, error) &&
              error.find("Particle turbulence step budget exceeded") != std::string::npos,
              "the turbulence step budget applies across emitters in schema " + std::string(version));
    }
    for(const auto& bad:{manifest(withChild,"","51"),
                         manifest(following,"","52"),
                         manifest(replace(following,"eventfollow","eventdeath"),"","53"),
                         manifest(replace(withChild,"[500000,500000]","[1000001,1000001]"),"","52"),
                         manifest(replace(withChild,"\"asset\":1","\"asset\":2"),"","52"),
                         manifest(replace(withChild,"\"scale\":[2,1]","\"scale\":[0,1]"),"","52")}){
        const Bundle invalid(bad);
        check(!withChildEngine.load(invalid.path,error)&&!error.empty(),"invalid child schema, lifetime, asset or scale");
    }
    for(const auto& bad:{manifest(capped,"","49"),manifest(burst,"","49"),
                         manifest(replace(capped,"\"poolLimit\":2","\"poolLimit\":257"),"","50"),
                         manifest(replace(burst,"\"periodUs\":0","\"periodUs\":125000"),"","50")}){
        const Bundle invalid(bad);
        check(!atlasEngine.load(invalid.path,error)&&!error.empty(),"pool and burst fields must satisfy the schema and schedule");
    }
    std::puts("particle Engine PASS: SceneScript index, deterministic preparation, exact frame, version, malformed metadata, asset-only isolation");
}
