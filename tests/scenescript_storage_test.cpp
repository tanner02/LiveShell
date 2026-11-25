// Host integration checks for SceneScript storage and scene replacement.
#include "../src/liveshell_content.hpp"
#include <array>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string>

namespace {
using liveshell_content::Engine;
namespace fs = std::filesystem;

void check(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}

struct TempDirectory {
    fs::path path;
    TempDirectory() {
        std::string name = (fs::temp_directory_path() / "liveshell-scene-storage-XXXXXX").string();
        check(::mkdtemp(name.data()) != nullptr, "create temporary scene storage directory");
        path = name;
    }
    ~TempDirectory() {
        std::error_code ignored;
        fs::remove_all(path, ignored);
    }
};

std::string quote(const std::string& text) {
    std::string result = "\"";
    for (char c : text) {
        switch (c) {
        case '\\': result += "\\\\"; break;
        case '"': result += "\\\""; break;
        case '\n': result += "\\n"; break;
        default: result += c; break;
        }
    }
    return result + '"';
}

void writeFile(const fs::path& path, const std::string& bytes) {
    std::ofstream file(path, std::ios::binary);
    file.write(bytes.data(), bytes.size());
    file.close();
    check(bool(file), "write " + path.string());
}

std::string readFile(const fs::path& path) {
    std::ifstream file(path, std::ios::binary);
    check(bool(file), "read " + path.string());
    return {std::istreambuf_iterator<char>(file), {}};
}

std::string bundle(const fs::path& directory, const std::string& name, const std::string& script,
                   int layerWidth = 4) {
    const std::string manifest = std::string(R"({"version":25,"type":"scene","width":320,"height":180,
 "assets":[{"name":"red","offset":0,"length":4,"width":1,"height":1}],
 "scene":{"width":4,"height":4,"clearcolor":[0,0,0,1],"nodes":[{"id":100,"parent":-1,"x":2,"y":2}],
 "layers":[{"asset":0,"node":0,"width":)") + std::to_string(layerWidth) + R"(,"height":4,"blend":"source-over"}],
 "scripting":{"objects":[{"node":0,"id":100,"name":"red","parent":-1,"origin":[2,2,0],"scale":[1,1,1],
 "angles":[0,0,0],"visible":true,"alpha":1,"color":[1,1,1],"size":[4,4],"nativeLayer":0}],
 "modules":[{"name":"check.js","source":)" + quote(script) + R"(}],
 "bindings":[{"node":0,"owner":"layer","property":"origin","module":"check.js","overrides":{}}],
 "users":[],"userProperties":{}}}})";
    std::string bytes = "LSWALL01";
    uint32_t length = uint32_t(manifest.size());
    for (int i = 0; i < 4; ++i) bytes += char((length >> (i * 8)) & 255);
    bytes += manifest;
    bytes.append("\xff\0\0\xff", 4);
    const auto path = directory / (name + ".lsw");
    writeFile(path, bytes);
    return path.string();
}

void load(Engine& engine, const std::string& scene, const std::string& storage = {}) {
    std::string error;
    check(engine.load(scene, error, storage), error);
}

void render(Engine& engine, double time) {
    std::array<uint8_t, 320 * 180 * 4> frame{};
    std::string error;
    check(engine.render(frame.data(), time, error), error);
    check(frame[0] == 255 && frame[1] == 0 && frame[2] == 0 && frame[3] == 255,
          "scripted storage fixture still renders");
}

std::string expectScore(const std::string& expected) {
    return "if(localStorage.get('score')!==" + expected + ")throw Error('unexpected screen score');";
}
} // namespace

int main() try {
    const TempDirectory temp;
    const auto primary = (temp.path / "one.json").string();
    const auto separate = (temp.path / "two.json").string();
    const auto first = bundle(temp.path, "first", R"(
const previous=localStorage.get('score');
if(globalThis.localStorage!==localStorage)throw Error('global storage alias');
for(const name of ['__ls_scene_storage_configure','__ls_scene_storage_snapshot']){
    if(Reflect.ownKeys(globalThis).includes(name))throw Error('storage internals leaked');
}
if(previous!==undefined)throw Error('first load must start empty');
export function init(v){
    localStorage.set('score',1);
    localStorage.set('score',10,localStorage.LOCATION_GLOBAL);
    return v;
}
export function update(v){localStorage.set('score',2);return v;}
export function destroy(){
    if(localStorage.get('score')!==2)throw Error('destroy lacks final score');
    localStorage.set('score',3);
}
)");

    {
        Engine engine;
        load(engine, first, primary);
        const auto initial = bundle(temp.path, "initial", expectScore("1"));
        Engine reader;
        load(reader, initial, primary);
        render(engine, 0);
    }
    const auto saved = bundle(temp.path, "saved", expectScore("3") + R"(
if(localStorage.get('score',localStorage.LOCATION_SCREEN)!==3||
   localStorage.get('score',localStorage.LOCATION_GLOBAL)!==10)throw Error('scope isolation');
)");
    {
        Engine reader;
        load(reader, saved, primary);
        const auto empty = bundle(temp.path, "empty", expectScore("undefined") + R"(
if(localStorage.get('score',localStorage.LOCATION_GLOBAL)!==undefined)throw Error('wallpaper isolation');
)");
        load(reader, empty, separate);
        load(reader, empty);
    }

    const auto pending = bundle(temp.path, "pending", expectScore("undefined") + R"(
export function init(v){localStorage.set('score',4);return v;}
export function update(v){localStorage.set('score',5);return v;}
export function destroy(){localStorage.set('score',99);}
)");
    const auto latest = bundle(temp.path, "latest", expectScore("5"));
    const auto replacement = bundle(temp.path, "replacement", expectScore("5") + R"(
export function init(v){localStorage.set('replacement',true);return v;}
)");
    {
        Engine engine;
        load(engine, pending, separate);
        const auto initialBytes = readFile(separate);
        render(engine, 0);
        // Force stale on-disk data if a slow test host had time to flush the frame.
        writeFile(separate, initialBytes);
        load(engine, replacement, separate);
    }
    {
        Engine reader;
        load(reader, latest, separate);
    }
    const auto retire = bundle(temp.path, "retire", expectScore("5") + R"(
export function destroy(){localStorage.set('score',99);}
)");
    {
        Engine engine;
        load(engine, retire, separate);
        load(engine, latest, separate);
    }
    {
        Engine reader;
        load(reader, latest, separate);
    }

    const auto badInit = bundle(temp.path, "bad-init", R"(
export function init(){localStorage.set('score',80);throw Error('reject startup');}
)");
    const auto badRender = bundle(temp.path, "bad-render", R"(
export function init(v){localStorage.set('score',81);return v;}
export function destroy(){localStorage.set('score',82);}
)", 0);
    {
        Engine engine;
        load(engine, saved, primary);
        const auto initialBytes = readFile(primary);
        std::string error;
        const bool failedInit = !engine.load(badInit, error, primary);
        check(failedInit && error.find("reject startup") != std::string::npos, "reject failing init: " + error);
        const bool failedRender = !engine.load(badRender, error, primary);
        check(failedRender && error.find("invalid layer transform/color") != std::string::npos,
              "reject candidate after init at render validation: " + error);
        check(readFile(primary) == initialBytes, "rejected candidates preserve storage on disk");
        render(engine, 0);
    }

    const auto faultyFrame = bundle(temp.path, "faulty-frame", expectScore("3") + R"(
export function update(v){
    if(engine.runtime>0){
        localStorage.set('score',83);
        throw Error('reject frame');
    }
    localStorage.set('score',6);
    return v;
}
export function destroy(){localStorage.set('score',84);}
)");
    {
        Engine engine;
        load(engine, faultyFrame, primary);
        render(engine, 0);
        std::string error;
        const bool failedFrame = !engine.evaluateScene(0.5, error);
        check(failedFrame && error.find("reject frame") != std::string::npos, "reject failed frame: " + error);
        engine.clear();
        const auto acceptedFrame = bundle(temp.path, "accepted-frame", expectScore("6"));
        load(engine, acceptedFrame, primary);
    }

    {
        writeFile(primary, "{malformed snapshot");
        const auto empty = bundle(temp.path, "corrupt-empty", expectScore("undefined") + R"(
if(localStorage.get('score',localStorage.LOCATION_GLOBAL)!==undefined)throw Error('corrupt global storage');
)");
        const auto recover = bundle(temp.path, "recover", expectScore("undefined") + R"(
export function init(v){localStorage.set('score',7);return v;}
)");
        Engine engine;
        load(engine, empty, primary);
        check(engine.diagnostics().find("Invalid SceneScript local storage") != std::string::npos,
              "invalid storage is diagnosed before repair");
        load(engine, recover, primary);
        engine.clear();
        const auto recovered = bundle(temp.path, "recovered", expectScore("7"));
        load(engine, recovered, primary);
        const auto directory = temp.path / "directory-not-file";
        fs::create_directory(directory);
        load(engine, recover, directory.string());
        check(fs::is_directory(directory), "storage write failure preserves destination directory");
        check(engine.diagnostics().find("local storage") != std::string::npos,
              "storage I/O failure appears in diagnostics");
    }

    {
        const auto assetOnly = bundle(temp.path, "asset-only", "throw Error('executed authored JavaScript');");
        Engine engine;
        std::string error;
        check(engine.loadSceneAssets(assetOnly, error), error);
        check(engine.sceneAssets().size() == 1, "asset-only loading retains the raster");
        const bool failedNormal = !engine.load(assetOnly, error);
        check(failedNormal && error.find("executed authored JavaScript") != std::string::npos,
              "normal loading executes the asset-only control script: " + error);
    }
    std::cout << "SceneScript storage lifecycle and isolation checks passed.\n";
} catch (const std::exception& error) {
    std::cerr << "FAIL: " << error.what() << '\n';
    return 1;
}
