// Version10 fixed blur schema, actual Engine preparation/rendering and recovery.
#include "../src/liveshell_content.hpp"
#include "../src/liveshell_layers.hpp"
#include <array>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>
#include <unistd.h>

namespace {
unsigned checks = 0, rejected = 0;
void check(bool okay, const std::string& why) {
    ++checks;
    if (!okay) { std::fprintf(stderr, "content_blur3 FAIL %s\n", why.c_str()); std::exit(1); }
}
struct Bundle {
    std::string path;
    explicit Bundle(const std::string& json) {
        char name[] = "/tmp/liveshell-content-blur3-XXXXXXXX";
        const int fd = mkstemp(name); check(fd >= 0, "temporary bundle"); path = name;
        FILE* f = fdopen(fd, "wb"); check(f != nullptr, "bundle stream");
        check(std::fwrite("LSWALL01", 1, 8, f) == 8, "magic");
        const auto bytes = static_cast<std::uint32_t>(json.size());
        for (unsigned shift = 0; shift < 32; shift += 8) check(std::fputc((bytes >> shift) & 255, f) != EOF, "length");
        check(std::fwrite(json.data(), 1, json.size(), f) == json.size(), "manifest");
        const std::uint8_t pixel[4] = {80, 120, 200, 255};
        check(std::fwrite(pixel, 1, 4, f) == 4 && std::fclose(f) == 0, "pixel/close");
    }
    ~Bundle() { std::remove(path.c_str()); }
};
std::string manifest(unsigned version, const std::string& effect) {
    return "{\"version\":" + std::to_string(version) + R"(,"type":"scene","title":"Fixed blur","width":320,"height":180,"assets":[{"name":"constant","offset":0,"length":4,"width":1,"height":1}],"scene":{"width":4,"height":4,"clearcolor":[0,0,0,1],"nodes":[],"layers":[{"asset":0,"x":2,"y":2,"width":4,"height":4,"blend":"source-over","effects":[)" + effect + "]}]}}";
}
std::string versionLiteral(std::string json, const std::string& literal) {
    const auto at = json.find("\"version\":10"); check(at != std::string::npos, "version fixture substitution");
    json.replace(at, std::string("\"version\":10").size(), "\"version\":" + literal);
    return json;
}
void defaults(const liveshell_layers::PreparedScene& prepared) {
    check(prepared.layers.size() == 1 && prepared.layers[0].effects.size() == 1, "one retained blur effect");
    const auto& e = prepared.layers[0].effects[0]; const liveshell_layers::Effect d;
    check(e.type == "blurprecise3", "normalized type retained");
    check(e.masksize == .1 && e.masksize == d.masksize, "fresh default masksize, not generic parser default1");
    check(e.speed == d.speed && e.phase == d.phase && e.amount == d.amount && e.power == d.power &&
          e.center == d.center && e.ratio == d.ratio && e.feather == d.feather && e.axis == d.axis &&
          e.bounds == d.bounds && e.tintlow == d.tintlow && e.tinthigh == d.tinthigh && e.alpha == d.alpha,
          "all common fields retain struct defaults");
    check(e.mask == -1 && e.timeOffset == -1 && e.flow == -1 && e.maskFrames.empty() && e.timeOffsetFrames.empty() && e.flowFrames.empty() &&
          e.maskAnimationRate == 1 && e.timeOffsetAnimationRate == 1 && e.flowAnimationRate == 1 &&
          e.timeOffsetUvScale == d.timeOffsetUvScale && e.flowUvScale == d.flowUvScale && e.maskUvScale == d.maskUvScale,
          "no legacy mask/flow/phase metadata introduced");
}
void frame(liveshell_content::Engine& engine) {
    std::array<std::uint8_t, 320 * 180 * 4> output {};
    std::string error;
    check(engine.render(output.data(), 1, error), error);
    bool same = true;
    for (std::size_t i = 0; i < output.size(); i += 4)
        same = same && output[i] == 80 && output[i+1] == 120 && output[i+2] == 200 && output[i+3] == 255;
    check(same, "actual CPU render preserves constant filter all RGBA");
}
}
int main() {
    const std::string exact = R"({"type":"blurprecise3"})";
    Bundle good(manifest(10, exact)); std::string error;
    liveshell_content::Engine engine, data;
    check(engine.load(good.path, error), error); frame(engine);
    check(engine.evaluateScene(2, error), error);
    liveshell_layers::PreparedScene prepared;
    check(engine.prepareCurrentScene(prepared, 1920, 1080, 2, error), error); defaults(prepared);
    check(data.loadSceneData(good.path, error), error);
    check(data.prepareScene(prepared, 320, 180, 0, error), error); defaults(prepared);
    const auto retainedAssets = data.sceneAssets().data(); const auto* retainedFirst = data.sceneAssets()[0];
    const auto refuse = [&](const std::string& json, const char* reason) {
        Bundle invalid(json);
        check(!engine.load(invalid.path, error), reason); check(!error.empty(), "rejection reason");
        check(engine.title() == "Fixed blur", "failed candidate preserves title"); frame(engine);
        check(!data.loadSceneData(invalid.path, error), reason);
        check(data.sceneAssets().data() == retainedAssets && data.sceneAssets()[0] == retainedFirst, "failed candidate preserves exact retained asset ownership");
        check(data.prepareScene(prepared, 320, 180, 0, error), error); defaults(prepared); ++rejected;
    };
    refuse(manifest(9, exact), "v9 blur rejected");
    refuse(manifest(1, exact), "v1 blur rejected");
    refuse(manifest(17, exact), "v17 unsupported global version rejected");
    for (const char* version : {"\"10\"", "10.5", "[10]"})
        refuse(versionLiteral(manifest(10, exact), version), "new version10 requires exact numeric10");
    refuse(manifest(10, R"({"type":["blurprecise3"]})"), "array type must not coerce to blur string");
    for (const char* field : {"\"kernel\":2", "\"scale\":[1,1]", "\"mask\":-1", "\"alpha\":1", "\"unknown\":0",
        "\"masksize\":0.1", "\"speed\":1", "\"phase\":0", "\"flow\":-1", "\"__proto__\":{}", "\"\\u006bernel\":2"})
        refuse(manifest(10, std::string("{\"type\":\"blurprecise3\",") + field + '}'), "extra own key rejected even when its value is a default");
    // JSON own-property enumeration uses decoded names, not byte spellings.
    Bundle escaped(manifest(10, R"({"ty\u0070e":"blurprecise3"})"));
    check(engine.load(escaped.path, error), error); frame(engine);
    check(engine.evaluateScene(0, error) && engine.prepareCurrentScene(prepared, 320, 180, 0, error), error); defaults(prepared);
    // Asset-only accepts v10 rasters without interpreting scene model or authored
    // script lifecycle. These deliberately malformed values cannot be executed.
    const auto assetOnlyJson = std::string(R"({"version":10,"type":"scene","title":"Asset role","width":320,"height":180,"assets":[{"name":"constant","offset":0,"length":4,"width":1,"height":1}],"scene":{"nodes":"not a model","layers":"not a model","scripting":{"modules":[{"name":"must-not-run.js","source":"throw Error('must not run');"}],"bindings":"invalid"}}})");
    Bundle assetOnly(assetOnlyJson); liveshell_content::Engine assets;
    check(assets.loadSceneAssets(assetOnly.path, error), error);
    check(assets.sceneAssets().size() == 1 && assets.sceneAssets()[0]->pixels == std::vector<std::uint8_t>({80,120,200,255}), "asset-only full raster owned and unchanged");
    check(!assets.evaluateScene(0, error) && !assets.prepareScene(prepared, 320, 180, 0, error), "asset-only does not expose evaluation/model preparation");
    const auto* held = assets.sceneAssets()[0];
    Bundle tooNew(manifest(17, exact)); check(!assets.loadSceneAssets(tooNew.path, error), "asset-only still enforces global version cap");
    check(assets.sceneAssets().size() == 1 && assets.sceneAssets()[0] == held, "failed asset-only candidate preserves ownership");
    for (const char* version : {"\"10\"", "10.5", "[10]"}) {
        Bundle invalid(versionLiteral(assetOnlyJson, version));
        check(!assets.loadSceneAssets(invalid.path, error) && assets.sceneAssets()[0] == held, "asset-only also requires exact numeric10 and preserves old ownership");
    }
    // Scope the strict header gate to the new version; legacy coercion is retained.
    auto legacyJson = manifest(9, R"({"type":"opacity"})");
    const auto legacyAt = legacyJson.find("\"version\":9");
    check(legacyAt != std::string::npos, "legacy fixture substitution");
    legacyJson.replace(legacyAt, std::string("\"version\":9").size(), "\"version\":\"9\"");
    Bundle legacy(legacyJson); liveshell_content::Engine legacyEngine;
    check(legacyEngine.load(legacy.path, error), "legacy v9 string behavior unchanged"); frame(legacyEngine);
    std::printf("content_blur3 PASS checks=%u rejected_candidates=%u version10_exact_type=1 constant_RGBA=1 asset_only_no_VM=1\n", checks, rejected);
}
