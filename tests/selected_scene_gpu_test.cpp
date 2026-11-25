#include "../tools/gpu/selected_scene_renderer.hpp"
#include <cassert>
#include <chrono>
#include <filesystem>
#include <iostream>
#include <fstream>

using namespace liveshell_prepared;
namespace fs = std::filesystem;
static unsigned cases = 0;
static bool noFrame(SelectedSceneRenderer& renderer) {
    return !renderer.pixels() && renderer.gpu_effect_passes() == 0 && renderer.cpu_effect_layers() == 0;
}

static void sourceShader(const fs::path& directory, SelectedSceneRenderer& selected) {
    const auto snapshot = [&](std::uint64_t id, bool malformed) {
        const std::string fragment = malformed ? R"(#version 330 core\nnot GLSL)" :
            R"(#version 330 core\nin vec2 uv; uniform sampler2D g_Texture0; uniform float g_Time; uniform vec3 u_Gain; out vec4 ls_FragColor; void main() { vec4 p = texture(g_Texture0,uv); ls_FragColor = vec4((g_Time < .5 ? p.rgb : p.bgr) * u_Gain,p.a); })";
        const std::string manifest = R"({"version":32,"type":"scene","title":"Shader source","width":320,"height":180,
         "assets":[{"name":"pixel","offset":0,"length":4,"width":1,"height":1}],
         "shaders":[{"vertex":"#version 330 core\nin vec3 a_Position; in vec2 a_TexCoord; uniform mat4 g_ModelViewProjectionMatrix; out vec2 uv; void main() { uv = a_TexCoord; gl_Position = g_ModelViewProjectionMatrix * vec4(a_Position,1); }",
          "fragment":")" + fragment + R"(","uniforms":[{"name":"u_Gain","type":"vec3","value":[1,0.5,1]}],"textures":[]}],
         "scene":{"width":4,"height":4,"clearcolor":[0,0,0,1],"nodes":[],"layers":[
           {"asset":0,"x":2,"y":2,"width":4,"height":4,"blend":"source-over","effects":[{"type":"sourceshader","program":0}]}]}})";
        const auto path = directory / liveshell_scene_source::snapshot_filename(id);
        assert(!fs::exists(path));
        std::ofstream file(path, std::ios::binary);
        assert(file);
        file.write("LSWALL01", 8);
        for (unsigned shift = 0; shift < 32; shift += 8) file.put(char((manifest.size() >> shift) & 255));
        file.write(manifest.data(), std::streamsize(manifest.size()));
        const char pixel[]{80, 120, char(200), char(255)};
        file.write(pixel, sizeof(pixel));
        file.close();
        assert(file);
        return liveshell_scene_source::Descriptor{id, std::uint32_t(fs::file_size(path)),
            liveshell_scene_source::Descriptor::Scene, "SourceShader.lsw"};
    };
    const auto valid = snapshot(50, false), badSource = snapshot(51, true), recovered = snapshot(52, false);
    liveshell_content::Engine authority;
    std::string error;
    assert(authority.loadSceneData((directory / liveshell_scene_source::snapshot_filename(valid.id)).string(), error));
    assert(authority.scenePrograms().size() == 1 && authority.sceneAssets().size() == 1);
    liveshell_layers::PreparedScene frame;
    std::vector<std::uint8_t> body;
    Header request{1, valid.id, 320, 180, 1, 0, 0, 0};
    const auto prepare = [&](double seconds) {
        assert(authority.prepareScene(frame, 320, 180, seconds, error));
        assert(encode_scene(frame, 1, body, error));
        request.bytes = std::uint32_t(body.size());
        request.active_us = std::uint64_t(seconds * 1000000);
    };
    const auto render = [&](const auto& source) {
        request.source = source.id;
        return selected.render(request, body.data(), body.size(), source, directory.string(), error);
    };
    const auto check = [&](const std::array<std::uint8_t, 4>& expected) {
        assert(selected.pixels() && selected.gpu_effect_passes() == 1 && selected.cpu_effect_layers() == 0);
        for (std::size_t i = 0; i < 320 * 180 * 4; i += 4)
            assert(std::equal(expected.begin(), expected.end(), selected.pixels() + i));
    };
    prepare(0);
    assert(render(valid) == 0);
    check({80, 60, 200, 255});
    frame.layers[0].effects[0].shaderProgram = 1;
    assert(encode_scene(frame, 1, body, error));
    request.bytes = std::uint32_t(body.size());
    assert(render(valid) == 2 && noFrame(selected) && !selected.terminal_failure());
    prepare(1);
    assert(render(badSource) == 1 && noFrame(selected) && !selected.terminal_failure());
    assert(render(badSource) == 1 && error == "Selected asset load previously failed");
    assert(render(recovered) == 0);
    check({200, 60, 80, 255});
}

static void liveShaderUniform(const fs::path& directory, SelectedSceneRenderer& selected, bool graph, bool sharedTimeline=false) {
    using liveshell_source_shader::Type;
    const std::string programInputs = graph ? R"(,"inputs":[0])" : "";
    const std::string graphs = graph ? R"(,"shaderGraphs":[{"targets":[1],"passes":[
        {"program":0,"target":0,"inputs":[{"slot":0,"source":-1}]},
        {"program":0,"target":-1,"inputs":[{"slot":0,"source":0}]}]}])" : "";
    const std::string effectType = graph ? "shadergraph" : "sourceshader";
    const std::string script = sharedTimeline ?
        "export function init(v){ const a=thisObject.getAnimation(); if(!a||a.name!=='gain'||a.isPlaying()||v.x!==1) throw Error('wrong bound clock'); a.play(); } "
        "export function update(v){ if(engine.runtime===1){ if(v.x!==.75) throw Error('expected sampled gain'); return new Vec3(1,.5,.5); } if(engine.runtime===2) return new Vec3(Infinity,0,0); return v; }" :
        "export function init(v){ if(!(v instanceof Vec3)||v.x!==1||v.y!==0.5||v.z!==1) throw Error('wrong initial gain'); return new Vec3(0.5,0.5,1); } export function update(v){ return engine.runtime===1 ? new Vec3(1,0.5,0.5) : engine.runtime===2 ? new Vec3(Infinity,0,0) : engine.runtime===3 ? new Vec3(0.5,1,0.5) : v; }";
    const std::string handle = R"JSON(,"step":false,"front":{"x":0,"y":0,"enabled":false},"back":{"x":0,"y":0,"enabled":false}})JSON";
    const std::string timeline = sharedTimeline ? R"JSON(
        {"node":0,"owner":"effect","effect":0,"property":"shaderUniform","pass":0,"uniform":0,
         "valueType":"vec3","initial":[1,0.5,1],"relative":false,"parent":null,
         "options":{"name":"gain","fps":1,"length":3,"mode":"single","wraploop":false,"startpaused":true},
         "channels":[[{"frame":0,"value":1)JSON" + handle + R"JSON(,{"frame":1,"value":0.75)JSON" + handle +
         R"JSON(,{"frame":2,"value":0.5)JSON" + handle + R"JSON(,{"frame":3,"value":0.25)JSON" + handle + "],[],[]]}" : "";
    const std::string manifest = std::string(R"JSON({"version":)JSON") + (sharedTimeline ? "37" : "35") +
      R"JSON(,"type":"scene","title":"Live shader uniform","width":320,"height":180,
      "assets":[{"name":"pixel","offset":0,"length":4,"width":1,"height":1}],
      "shaders":[{"vertex":"#version 330 core\nin vec3 a_Position; in vec2 a_TexCoord; uniform mat4 g_ModelViewProjectionMatrix; out vec2 uv; void main(){ uv=a_TexCoord; gl_Position=g_ModelViewProjectionMatrix*vec4(a_Position,1); }",
      "fragment":"#version 330 core\nin vec2 uv; uniform sampler2D g_Texture0; uniform vec3 u_Gain; out vec4 ls_FragColor; void main(){ vec4 p=texture(g_Texture0,uv); ls_FragColor=vec4(p.rgb*u_Gain,p.a); }",
      "uniforms":[{"name":"u_Gain","type":"vec3","value":[1,0.5,1]}],"textures":[])JSON" + programInputs + "}]" + graphs +
      R"JSON(,"scene":{"width":4,"height":4,"clearcolor":[0,0,0,1],"nodes":[{"parent":-1,"x":2,"y":2}],
       "layers":[{"node":0,"asset":0,"width":4,"height":4,"blend":"source-over","effects":[{"type":")JSON" + effectType +
      R"JSON(","program":0}]}],
       "scripting":{"objects":[{"node":0,"id":50,"name":"Owner","parent":-1,"origin":[2,2,0],"scale":[1,1,1],
        "angles":[0,0,0],"visible":true,"alpha":1,"color":[1,1,1],"size":[4,4],"nativeLayer":0}],
        "modules":[{"name":"gain.js","source":")JSON" + script + R"JSON("}],
        "bindings":[{"node":0,"owner":"effect","effect":0,"property":"shaderUniform","pass":0,"uniform":0,
         "valueType":"vec3","initial":[1,0.5,1],"module":"gain.js","overrides":{}}],
        "users":[],"animations":[)JSON" + timeline + R"JSON(],"userProperties":{}}}})JSON";
    const std::uint64_t sourceId = sharedTimeline ? 57 : graph ? 56 : 55;
    const auto path = directory / liveshell_scene_source::snapshot_filename(sourceId);
    const auto write = [](const fs::path& destination, const std::string& json) {
        std::ofstream file(destination, std::ios::binary);
        assert(file);
        file.write("LSWALL01", 8);
        for (unsigned shift = 0; shift < 32; shift += 8) file.put(char((json.size() >> shift) & 255));
        file.write(json.data(), std::streamsize(json.size()));
        const char pixel[]{80, 120, char(200), char(255)};
        file.write(pixel, sizeof(pixel));
        file.close();
        assert(file);
    };
    write(path, manifest);
    const liveshell_scene_source::Descriptor source{sourceId, std::uint32_t(fs::file_size(path)),
        liveshell_scene_source::Descriptor::Scene, "LiveShaderUniform.lsw"};
    liveshell_content::Engine authority;
    std::string error;
    if (sharedTimeline) {
        const auto oldPath = directory / "shader-timeline-schema36.lsw";
        auto oldManifest = manifest;
        oldManifest.replace(oldManifest.find("37"), 2, "36");
        write(oldPath, oldManifest);
        assert(!authority.loadSceneData(oldPath.string(), error));
        assert(error.find("Duplicate shader uniform bindings") != std::string::npos);
    }
    assert(authority.loadSceneData(path.string(), error));
    assert(authority.scenePrograms().size() == 1);
    assert(authority.sceneShaderGraphs().size() == (graph ? 1u : 0u));
    std::vector<std::uint8_t> body;
    Header request{1, source.id, 320, 180, 1, 0, 0, 0};
    const auto render = [&](const liveshell_layers::PreparedScene& frame) {
        assert(encode_scene(frame, 1, body, error));
        request.bytes = std::uint32_t(body.size());
        return selected.render(request, body.data(), body.size(), source, directory.string(), error);
    };
    const std::array<double, 4> initialGain{.5, .5, 1, 0}, updatedGain{1, .5, .5, 0}, finalGain{.5, 1, .5, 0};
    const std::array<double, 4> staticGain{1, .5, 1, 0};
    const std::array<std::array<double, 4>, 4> timelineGain{staticGain,updatedGain,
        std::array<double, 4>{.5,.5,1,0},std::array<double, 4>{.25,.5,1,0}};
    for (unsigned seconds = 0; seconds <= 3; ++seconds) {
        liveshell_layers::PreparedScene frame;
        assert(authority.prepareScene(frame, 320, 180, seconds, error));
        request.active_us = std::uint64_t(seconds) * 1000000;
        assert(frame.layers.size() == 1 && frame.layers[0].effects.size() == 1);
        const auto& controls = frame.layers[0].effects[0].shaderUniforms;
        assert(controls.size() == 1 && controls[0].pass == 0 && controls[0].uniform == 0 && controls[0].type == Type::Vec3);
        const auto& expectedGain = sharedTimeline ? timelineGain[seconds] :
            seconds == 0 ? initialGain : seconds == 3 ? finalGain : updatedGain;
        assert(controls[0].value == expectedGain);
        assert(authority.scenePrograms()[0].uniforms[0].value == staticGain);
        if (seconds == 2) {
            assert(authority.diagnostics().find("Invalid SceneScript update results retain the previous property value") != std::string::npos);
            auto malformed = frame;
            auto& override = malformed.layers[0].effects[0].shaderUniforms[0];
            override.type = Type::Float;
            assert(render(malformed) == 2 && noFrame(selected) && !selected.terminal_failure());
            override.type = Type::Vec3;
            override.uniform = 1;
            assert(render(malformed) == 2 && noFrame(selected) && !selected.terminal_failure());
        }
        assert(render(frame) == 0);
        assert(selected.pixels() && selected.gpu_effect_passes() == (graph ? 2u : 1u) && selected.cpu_effect_layers() == 0);
        // The graph's second pass uses the same program and its original gain.
        const std::array<std::uint8_t, 4> expected{
            std::uint8_t(80 * expectedGain[0]), std::uint8_t((graph ? 60 : 120) * expectedGain[1]),
            std::uint8_t(200 * expectedGain[2]), 255};
        for (std::size_t i = 0; i < 320 * 180 * 4; i += 4)
            assert(std::equal(expected.begin(), expected.end(), selected.pixels() + i));
    }
}

static void materialProperties(const fs::path& directory, SelectedSceneRenderer& selected) {
    const std::string manifest = R"JSON({"version":39,"type":"scene","title":"Material properties","width":320,"height":180,
      "assets":[{"name":"pixel","offset":0,"length":4,"width":1,"height":1}],
      "shaders":[{"vertex":"#version 330 core\nin vec3 a_Position; in vec2 a_TexCoord; uniform mat4 g_ModelViewProjectionMatrix; out vec2 uv; void main(){ uv=a_TexCoord; gl_Position=g_ModelViewProjectionMatrix*vec4(a_Position,1); }",
      "fragment":"#version 330 core\nin vec2 uv; uniform sampler2D g_Texture0; uniform vec3 u_Scale; uniform float u_RedGain; out vec4 ls_FragColor; void main(){ vec4 p=texture(g_Texture0,uv); ls_FragColor=vec4(p.rgb*u_Scale*vec3(u_RedGain,1,1),p.a); }",
      "uniforms":[{"name":"u_Scale","type":"vec3","value":[1,0.5,1]},{"name":"u_RedGain","type":"float","value":[1]}],
      "textures":[],"inputs":[0]}],
      "shaderGraphs":[{"targets":[1],"passes":[{"program":0,"target":0,"inputs":[{"slot":0,"source":-1}]},
       {"program":0,"target":-1,"inputs":[{"slot":0,"source":0}]}]}],
      "scene":{"width":4,"height":4,"clearcolor":[0,0,0,1],"nodes":[{"parent":-1,"x":2,"y":2}],
       "layers":[{"node":0,"asset":0,"width":4,"height":4,"blend":"source-over","effects":[{"type":"shadergraph","program":0}]}],
       "scripting":{"objects":[{"node":0,"id":50,"name":"Owner","parent":-1,"origin":[2,2,0],"scale":[1,1,1],
        "angles":[0,0,0],"visible":true,"alpha":1,"color":[1,1,1],"size":[4,4],"nativeLayer":0}],
        "modules":[{"name":"scale.js","source":"let material; export function applyUserProperties(){ material=thisObject; material.scale=.5; if(thisLayer.scale.x!==1) throw Error('layer changed'); engine.setTimeout(()=>{material['Red Gain']=.5;},500); } export function update(){ if(engine.runtime>=2) material['Red Gain']=1; }"}],
        "bindings":[{"node":0,"owner":"effect","effect":0,"property":"shaderUniform","pass":0,"uniform":0,
         "valueType":"vec3","initial":[1,0.5,1],"module":"scale.js","overrides":{}}],
        "materials":[{"node":0,"effect":0,"pass":0,"properties":[
         {"name":"scale","uniform":0,"valueType":"vec3","initial":[1,0.5,1],"linked":true},
         {"name":"Red Gain","uniform":1,"valueType":"float","initial":[1]}]}],
        "users":[],"animations":[],"userProperties":{}}}})JSON";
    const auto write = [](const fs::path& path, const std::string& json) {
        std::ofstream file(path, std::ios::binary);
        assert(file);
        file.write("LSWALL01",8);
        for (unsigned shift=0; shift<32; shift+=8) file.put(char((json.size()>>shift)&255));
        file.write(json.data(),std::streamsize(json.size()));
        const char pixel[]{80,120,char(200),char(255)};
        file.write(pixel,sizeof(pixel));
        file.close();
        assert(file);
    };
    constexpr std::uint64_t id = 58;
    const auto path = directory / liveshell_scene_source::snapshot_filename(id);
    write(path,manifest);
    const liveshell_scene_source::Descriptor source{id,std::uint32_t(fs::file_size(path)),
        liveshell_scene_source::Descriptor::Scene,"MaterialProperties.lsw"};
    liveshell_content::Engine authority;
    std::string error;
    const auto invalidPath = directory / "material-invalid.lsw";
    auto oldManifest = manifest;
    oldManifest.replace(oldManifest.find("\"version\":39"),12,"\"version\":38");
    write(invalidPath,oldManifest);
    assert(!authority.loadSceneData(invalidPath.string(),error));
    assert(error.find("Material properties require source schema 39")!=std::string::npos);
    auto invalidBase = manifest;
    const std::string savedGain = R"("name":"Red Gain","uniform":1,"valueType":"float","initial":[1])";
    invalidBase.replace(invalidBase.find(savedGain),savedGain.size(),
        R"("name":"Red Gain","uniform":1,"valueType":"float","initial":[2])");
    write(invalidPath,invalidBase);
    assert(!authority.loadSceneData(invalidPath.string(),error));
    assert(error.find("immutable program metadata")!=std::string::npos);
    assert(authority.loadSceneData(path.string(),error));
    for (unsigned seconds=0; seconds<3; ++seconds) {
        liveshell_layers::PreparedScene frame;
        assert(authority.prepareScene(frame,320,180,seconds,error));
        const auto& overrides = frame.layers.at(0).effects.at(0).shaderUniforms;
        const std::array<double,4> half{.5,.5,.5,0};
        assert(overrides.size()==(seconds==1?2u:1u) && overrides[0].uniform==0 && overrides[0].pass==0 &&
            overrides[0].value==half);
        if(seconds==1)assert(overrides[1].uniform==1 && overrides[1].pass==0 && overrides[1].value[0]==.5);
        std::vector<std::uint8_t> body;
        assert(encode_scene(frame,1,body,error));
        Header request{seconds+1,id,320,180,1,0,std::uint32_t(body.size()),std::uint64_t(seconds)*1000000};
        assert(selected.render(request,body.data(),body.size(),source,directory.string(),error)==0);
        const std::array<std::uint8_t,4> expected{std::uint8_t(seconds==1?20:40),30,100,255};
        assert(selected.pixels() && selected.gpu_effect_passes()==2 && selected.cpu_effect_layers()==0);
        for (std::size_t i=0; i<320*180*4; i+=4)
            assert(std::equal(expected.begin(),expected.end(),selected.pixels()+i));
    }
}

static void shaderGraph(const fs::path& directory, SelectedSceneRenderer& selected) {
    const std::string vertex = R"(#version 330 core\nin vec3 a_Position; in vec2 a_TexCoord; out vec2 uv; void main() { uv = a_TexCoord; gl_Position = vec4(a_Position,1); })";
    const auto program = [&](const char* inputs, const char* fragment) {
        return "{\"vertex\":\"" + vertex + "\",\"inputs\":" + inputs + ",\"uniforms\":[],\"textures\":[],\"fragment\":\"" +
            fragment + "\"}";
    };
    const auto first = program("[0]", R"(#version 330 core\nin vec2 uv; uniform sampler2D g_Texture0; uniform vec4 g_Texture0Resolution; uniform float g_Time; out vec4 ls_FragColor; void main(){vec4 p=texture(g_Texture0,uv); ls_FragColor=vec4(0.,p.g+(g_Time<.5?20.:10.)/255.,float(p.b>.99||g_Texture0Resolution.xy!=vec2(5.,3.)),1.);})");
    const auto second = program("[2]", R"(#version 330 core\nin vec2 uv; uniform sampler2D g_Texture2; uniform vec4 g_Texture2Resolution; out vec4 ls_FragColor; void main(){vec4 p=texture(g_Texture2,uv); ls_FragColor=vec4(0.,p.g+5./255.,p.b+float(g_Texture2Resolution.xy!=vec2(3.,2.)),1.);})");
    const auto final = program("[1,3]", R"(#version 330 core\nin vec2 uv; uniform sampler2D g_Texture1; uniform sampler2D g_Texture3; uniform vec4 g_Texture1Resolution; out vec4 ls_FragColor; void main(){vec4 p=texture(g_Texture1,uv); vec4 entry=texture(g_Texture3,uv); ls_FragColor=vec4(entry.r,p.g,g_Texture1Resolution.xy==vec2(3.,2.)?.25+p.b:1.,1.);})");
    const auto manifest = R"({"version":33,"type":"scene","title":"Shader graph","width":320,"height":180,
         "assets":[{"name":"pixel","offset":0,"length":60,"width":5,"height":3}],"shaders":[)" + first + "," + second + "," + final +
         R"(],"shaderGraphs":[{"targets":[2,1],"passes":[
           {"program":0,"target":0,"inputs":[{"slot":0,"source":-1}]},
           {"program":1,"target":1,"inputs":[{"slot":2,"source":0}]},
           {"program":0,"target":0,"inputs":[{"slot":0,"source":1}]},
           {"program":2,"target":-1,"inputs":[{"slot":1,"source":0},{"slot":3,"source":-1}]}]}],
         "scene":{"width":5,"height":3,"clearcolor":[0,0,0,1],"nodes":[],"layers":[
           {"asset":0,"x":2.5,"y":1.5,"width":5,"height":3,"blend":"source-over","effects":[{"type":"shadergraph","program":0}]}]}})";
    const auto path = directory / liveshell_scene_source::snapshot_filename(53);
    {
        std::ofstream file(path, std::ios::binary);
        assert(file);
        file.write("LSWALL01", 8);
        for (unsigned shift = 0; shift < 32; shift += 8) file.put(char((manifest.size() >> shift) & 255));
        file.write(manifest.data(), std::streamsize(manifest.size()));
        const char pixel[]{80, 120, char(200), char(255)};
        for (unsigned i = 0; i < 15; ++i) file.write(pixel, sizeof(pixel));
        file.close();
        assert(file);
    }
    liveshell_scene_source::Descriptor source{53, std::uint32_t(fs::file_size(path)),
        liveshell_scene_source::Descriptor::Scene, "SourceGraph.lsw"};
    liveshell_content::Engine authority;
    std::string error;
    assert(authority.loadSceneData(path.string(), error));
    assert(authority.sceneShaderGraphs().size() == 1 && authority.scenePrograms().size() == 3);
    for (double seconds : {0., .75}) {
        liveshell_layers::PreparedScene frame;
        std::vector<std::uint8_t> body;
        assert(authority.prepareScene(frame, 320, 180, seconds, error));
        assert(encode_scene(frame, 1, body, error));
        Header request{1, source.id, 320, 180, 1, 0, std::uint32_t(body.size()), std::uint64_t(seconds * 1000000)};
        assert(selected.render(request, body.data(), body.size(), source, directory.string(), error) == 0);
        assert(selected.pixels() && selected.gpu_effect_passes() == 4 && selected.cpu_effect_layers() == 0);
        const std::array<std::uint8_t, 4> expected{80, std::uint8_t(seconds == 0 ? 165 : 145), 64, 255};
        for (std::size_t i = 0; i < 320 * 180 * 4; i += 4)
            assert(std::equal(expected.begin(), expected.end(), selected.pixels() + i));
        frame.layers[0].effects[0].type = "sourceshader";
        assert(encode_scene(frame, 1, body, error));
        request.bytes = std::uint32_t(body.size());
        assert(selected.render(request, body.data(), body.size(), source, directory.string(), error) == 2);
        assert(noFrame(selected) && !selected.terminal_failure());
    }
}

static void crossLayerShader(const fs::path& directory, SelectedSceneRenderer& selected, bool copyBackground = false) {
    const std::string stages = R"({"vertex":"#version 330 core\nin vec3 a_Position; in vec2 a_TexCoord; out vec2 uv; void main(){ uv=a_TexCoord; gl_Position=vec4(a_Position,1); }","uniforms":[],"textures":[],)";
    const std::string producer = R"("fragment":"#version 330 core\nin vec2 uv; out vec4 ls_FragColor; void main(){ ls_FragColor=vec4(0.,)" +
      std::string(copyBackground ? "0.75" : "uv.y<.5?1.:.25") + R"(,0.,1.); }"})";
    const std::string consumer = R"("inputs":[1,2],"fragment":"#version 330 core\nin vec2 uv; uniform sampler2D g_Texture1,g_Texture2; out vec4 ls_FragColor; void main(){ vec4 saved=texture(g_Texture1,uv),current=texture(g_Texture2,uv); ls_FragColor=vec4(saved.r,)" +
      std::string(copyBackground ? "step(.55,current.g)" : "current.g") + R"(,saved.b,1.); }"})";
    const std::string layerInput = copyBackground ? R"("asset":1,"copyBackground":true)" : R"("source":"composition")";
    const int layerSize = copyBackground ? 2 : 4;
    const std::string manifest = "{\"version\":" + std::to_string(copyBackground ? 116 : 34) + R"(,"type":"scene","title":"Shader captures","width":320,"height":180,
      "assets":[{"name":"top","offset":0,"length":4,"width":1,"height":1},
                {"name":"consumer","offset":4,"length":64,"width":4,"height":4}],"shaders":[)" +
      stages + producer + "," + stages + consumer +
      R"(],"shaderGraphs":[{"targets":[],"passes":[{"program":1,"target":-1,"inputs":[{"slot":1,"source":-4},{"slot":2,"source":-3}]}]}],
      "scene":{"width":4,"height":4,"clearcolor":[0,0,1,1],"nodes":[],"layers":[
        {"asset":0,"x":2,"y":3,"width":4,"height":2,"blend":"copy","effects":[]},
        {)" + layerInput + R"(,"shaderCapture":0,"x":2,"y":2,"width":)" + std::to_string(layerSize) +
      R"(,"height":)" + std::to_string(layerSize) + R"(,"blend":"copy","effects":[{"type":"sourceshader","program":0}]},
        {"asset":1,"x":2,"y":2,"width":4,"height":4,"blend":"copy","effects":[{"type":"shadergraph","program":0}]}]}})";
    const auto id = copyBackground ? 90u : 54u;
    const auto path = directory / liveshell_scene_source::snapshot_filename(id);
    {
        std::ofstream file(path, std::ios::binary);
        assert(file);
        file.write("LSWALL01", 8);
        for (unsigned shift = 0; shift < 32; shift += 8) file.put(char((manifest.size() >> shift) & 255));
        file.write(manifest.data(), std::streamsize(manifest.size()));
        const char top[]{char(255), 0, 0, char(255)};
        const char base[]{char(copyBackground ? 255 : 0), char(copyBackground ? 255 : 0), 0,
                          char(copyBackground ? 128 : 255)};
        file.write(top, sizeof(top));
        for (unsigned i = 0; i < 16; ++i) file.write(base, sizeof(base));
        file.close();
        assert(file);
    }
    const liveshell_scene_source::Descriptor source{id, std::uint32_t(fs::file_size(path)),
        liveshell_scene_source::Descriptor::Scene, "SourceCaptures.lsw"};
    liveshell_content::Engine authority;
    std::string error;
    assert(authority.loadSceneData(path.string(), error));
    liveshell_layers::PreparedScene frame;
    assert(authority.prepareScene(frame,320,180,0,error));
    std::vector<std::uint8_t> body;
    Header request{1, source.id, 320, 180, 2, 0, 0, 0};
    const auto render = [&](const auto& testFrame) {
        assert(encode_scene(testFrame,2,body,error));
        request.bytes = std::uint32_t(body.size());
        return selected.render(request,body.data(),body.size(),source,directory.string(),error);
    };
    assert(render(frame) == 0);
    assert(selected.pixels() && selected.gpu_effect_passes() == 2 && selected.cpu_effect_layers() == 0);
    const std::array<std::uint8_t,4> top{255,255,0,255};
    const std::array<std::uint8_t,4> bottom = copyBackground ? std::array<std::uint8_t,4>{128,255,127,255}
                                                           : std::array<std::uint8_t,4>{0,64,255,255};
    // Rows 67 and 112 land on the middle two texel centers of the 4x4 graph output.
    const int topY = copyBackground ? 67 : 20, bottomY = copyBackground ? 112 : 160;
    const auto expect = [&](int y, const std::array<std::uint8_t,4>& expected) {
        const auto* pixel = selected.pixels()+4*(y*320+160);
        if (!std::equal(expected.begin(),expected.end(),pixel))
            std::cerr << "Shader capture pixel at row " << y << " is " << int(pixel[0]) << ','
                      << int(pixel[1]) << ',' << int(pixel[2]) << ',' << int(pixel[3]) << '\n';
        assert(std::equal(expected.begin(),expected.end(),pixel));
    };
    expect(topY,top);
    expect(bottomY,bottom);
    auto hidden = frame;
    hidden.layers[1].visible = false;
    assert(render(hidden) == 2 && noFrame(selected) && !selected.terminal_failure());
    std::swap(hidden.layers[1],hidden.layers[2]); hidden.layers[2].visible = true;
    std::swap(hidden.geometry[1],hidden.geometry[2]);
    assert(render(hidden) == 2 && noFrame(selected) && !selected.terminal_failure());
    assert(render(frame) == 0 && selected.pixels());
}

static void hiddenProjectedCapture(const fs::path& directory, SelectedSceneRenderer& selected) {
    const std::string manifest = R"({"version":117,"type":"scene","title":"Hidden projected capture","width":320,"height":180,
      "assets":[{"name":"red","offset":0,"length":4,"width":1,"height":1},
                {"name":"green","offset":4,"length":4,"width":1,"height":1},
                {"name":"receiver","offset":8,"length":1024,"width":16,"height":16}],
      "shaders":[{"vertex":"#version 330 core\nin vec3 a_Position; in vec2 a_TexCoord; out vec2 uv; void main(){ uv=a_TexCoord; gl_Position=vec4(a_Position,1); }",
        "fragment":"#version 330 core\nin vec2 uv; uniform sampler2D g_Texture1; out vec4 ls_FragColor; void main(){ ls_FragColor=texture(g_Texture1,uv); }",
        "uniforms":[],"textures":[],"inputs":[1]}],
      "shaderGraphs":[{"targets":[],"passes":[{"program":0,"target":-1,"inputs":[{"slot":1,"source":-4}]}]}],
      "scene":{"width":8,"height":4,"clearcolor":[0,0,1,1],"nodes":[],"layers":[
        {"asset":0,"x":1.5,"y":3.5,"width":1,"height":1,"blend":"copy","effects":[]},
        {"asset":1,"x":2.5,"y":2.5,"width":1,"height":1,"blend":"copy","effects":[]},
        {"source":"composition","shaderCapture":0,"captureWhenHidden":true,"visible":false,
         "x":2,"y":3,"width":2,"height":2,"blend":"copy","color":[0,0,0],"effects":[]},
        {"asset":2,"x":6,"y":2,"width":4,"height":4,"blend":"copy",
         "effects":[{"type":"shadergraph","program":0}]}]}})";
    constexpr std::uint64_t id = 91;
    const auto path = directory / liveshell_scene_source::snapshot_filename(id);
    {
        std::ofstream file(path,std::ios::binary);
        assert(file);
        file.write("LSWALL01",8);
        for (unsigned shift=0;shift<32;shift+=8) file.put(char((manifest.size()>>shift)&255));
        file.write(manifest.data(),std::streamsize(manifest.size()));
        const char colors[]{char(255),0,0,char(255),0,char(255),0,char(255)};
        const std::array<char,1024> receiver{};
        file.write(colors,sizeof(colors));
        file.write(receiver.data(),receiver.size());
        assert(file);
    }
    const liveshell_scene_source::Descriptor source{id, std::uint32_t(fs::file_size(path)),
        liveshell_scene_source::Descriptor::Scene, "HiddenProjectedCapture.lsw"};
    liveshell_content::Engine authority;
    std::string error;
    assert(authority.loadSceneData(path.string(),error));
    liveshell_layers::PreparedScene frame;
    assert(authority.prepareScene(frame,320,180,0,error));
    assert(frame.layers[2].captureWhenHidden && !frame.layers[2].visible);
    std::vector<std::uint8_t> body;
    Header request{1, id, 320, 180, 3, 0, 0, 0};
    const auto render = [&](const auto& testFrame) {
        assert(encode_scene(testFrame,3,body,error));
        request.bytes = std::uint32_t(body.size());
        return selected.render(request,body.data(),body.size(),source,directory.string(),error);
    };
    const auto expect = [&](int x, int y, const std::array<std::uint8_t,4>& expected) {
        assert(selected.pixels());
        const auto* pixel = selected.pixels()+4*(y*320+x);
        if (!std::equal(expected.begin(),expected.end(),pixel))
            std::cerr << "Projected capture pixel at " << x << ',' << y << " is " << int(pixel[0]) << ','
                      << int(pixel[1]) << ',' << int(pixel[2]) << ',' << int(pixel[3]) << '\n';
        assert(std::equal(expected.begin(),expected.end(),pixel));
    };
    const std::array<std::uint8_t,4> red{255,0,0,255}, green{0,255,0,255}, blue{0,0,255,255}, black{0,0,0,255};
    assert(render(frame) == 0 && selected.gpu_effect_passes() == 1 && selected.cpu_effect_layers() == 0);
    expect(200,45,red);
    expect(280,45,blue);
    expect(200,135,blue);
    expect(280,135,green);
    expect(100,67,green);

    auto changed = frame;
    changed.layers[2].visible = true;
    assert(render(changed) == 0);
    expect(200,45,red);
    expect(100,67,black);

    changed.layers[2].visible = false;
    changed.layers[0].visible = false;
    assert(render(changed) == 0);
    expect(200,45,blue);
    expect(280,135,green);
    expect(100,67,green);

    auto invalid = frame;
    invalid.layers[2].captureWhenHidden = false;
    invalid.layers[2].visible = true;
    assert(render(invalid) == 2 && noFrame(selected) && !selected.terminal_failure());
    invalid = frame;
    std::swap(invalid.layers[2],invalid.layers[3]);
    std::swap(invalid.geometry[2],invalid.geometry[3]);
    assert(render(invalid) == 2 && noFrame(selected) && !selected.terminal_failure());
    invalid = frame;
    const auto producer = invalid.layers[2];
    invalid.layers.insert(invalid.layers.begin()+2,producer);
    invalid.geometry.insert(invalid.geometry.begin()+2,liveshell_mesh2d::Mesh{});
    assert(!encode_scene(invalid,3,body,error));
    assert(!liveshell_gpu_scene::QuadRenderer::supported_shader_captures(invalid,authority.sceneShaderGraphs(),error));
    assert(render(frame) == 0);
    expect(200,45,red);
}

static void expandedNamedCaptures(const fs::path& directory, SelectedSceneRenderer& selected) {
    constexpr int captures = 10;
    constexpr int dormantCaptures = 5;
    constexpr int graphCount = 96;
    constexpr int firstGraph = graphCount - captures;
    constexpr std::uint64_t id = 92;
    std::string manifest = R"({"version":118,"type":"scene","title":"Expanded captures","width":320,"height":180,"assets":[)";
    for (int i = 0; i < captures; ++i) {
        if (i) manifest += ',';
        manifest += "{\"name\":\"color" + std::to_string(i) + "\",\"offset\":" + std::to_string(4*i) +
            R"(,"length":4,"width":1,"height":1})";
    }
    manifest += R"(],"shaders":[{
      "vertex":"#version 330 core\nin vec3 a_Position; in vec2 a_TexCoord; out vec2 uv; void main(){ uv=a_TexCoord; gl_Position=vec4(a_Position,1); }",
      "fragment":"#version 330 core\nin vec2 uv; uniform sampler2D g_Texture1; out vec4 ls_FragColor; void main(){ ls_FragColor=texture(g_Texture1,vec2(.5)); }",
      "uniforms":[],"textures":[],"inputs":[1]}],"shaderGraphs":[)";
    for (int i = 0; i < graphCount; ++i) {
        if (i) manifest += ',';
        const int capture = 54 + std::max(0, i - firstGraph);
        manifest += R"({"targets":[],"passes":[{"program":0,"target":-1,"inputs":[{"slot":1,"source":)" +
            std::to_string(-4 - capture) + "}]}]}";
    }
    manifest += R"(],"scene":{"width":10,"height":1,"clearcolor":[0,0,0,1],"nodes":[],"layers":[)";
    for (int i = 0; i < captures; ++i) {
        manifest += "{\"asset\":" + std::to_string(i) +
            R"(,"x":5,"y":0.5,"width":10,"height":1,"blend":"copy","effects":[]},
              {"source":"composition","shaderCapture":)" + std::to_string(54 + i) +
            R"(,"captureWhenHidden":true,"visible":false,"x":5,"y":0.5,"width":10,"height":1,"blend":"copy","effects":[]},)";
    }
    // Each dormant capture would consume 16 MiB at its clamped extent.
    for (int i = 0; i < dormantCaptures; ++i) {
        manifest += R"({"source":"composition","shaderCapture":)" + std::to_string(i) +
            R"(,"captureWhenHidden":true,"visible":false,"x":5,"y":0.5,"width":80,"height":12,"blend":"copy","effects":[]},)";
    }
    for (int i = 0; i < captures; ++i) {
        if (i) manifest += ',';
        manifest += "{\"asset\":0,\"x\":" + std::to_string(i) + R"(.5,"y":0.5,"width":1,"height":1,"blend":"copy",
            "effects":[{"type":"shadergraph","program":)" + std::to_string(firstGraph + i) + "}]}";
    }
    manifest += "]}}";

    std::array<std::array<std::uint8_t,4>, captures> colors{};
    for (int i = 0; i < captures; ++i)
        colors[i] = {std::uint8_t(10+20*i), std::uint8_t(230-15*i), std::uint8_t(7*i), 255};
    const auto path = directory / liveshell_scene_source::snapshot_filename(id);
    {
        std::ofstream file(path,std::ios::binary);
        assert(file);
        file.write("LSWALL01",8);
        for (unsigned shift=0;shift<32;shift+=8) file.put(char((manifest.size()>>shift)&255));
        file.write(manifest.data(),std::streamsize(manifest.size()));
        for (const auto& color : colors)
            file.write(reinterpret_cast<const char*>(color.data()),color.size());
        assert(file);
    }
    const liveshell_scene_source::Descriptor source{id, std::uint32_t(fs::file_size(path)),
        liveshell_scene_source::Descriptor::Scene, "ExpandedCaptures.lsw"};
    liveshell_content::Engine authority;
    std::string error;
    assert(authority.loadSceneData(path.string(),error));
    assert(authority.sceneShaderGraphs().size() == graphCount);
    liveshell_layers::PreparedScene frame;
    assert(authority.prepareScene(frame,320,180,0,error));
    constexpr int firstConsumer = 2*captures + dormantCaptures;
    liveshell_gpu_scene::QuadRenderer::CaptureConsumers lastConsumer{};
    assert(liveshell_gpu_scene::QuadRenderer::supported_shader_captures(
        frame,authority.sceneShaderGraphs(),error,&lastConsumer));
    for (int i = 0; i < dormantCaptures; ++i) assert(lastConsumer[i] == 0);
    for (int i = 0; i < captures; ++i) assert(lastConsumer[54+i] == std::size_t(firstConsumer+i+1));
    std::vector<std::uint8_t> body;
    Header request{1, id, 320, 180, captures, 0, 0, 0};
    const auto render = [&](const auto& testFrame) {
        assert(encode_scene(testFrame,captures,body,error));
        request.bytes = std::uint32_t(body.size());
        return selected.render(request,body.data(),body.size(),source,directory.string(),error);
    };
    const auto expect = [&] {
        assert(selected.pixels() && selected.gpu_effect_passes() == captures && selected.cpu_effect_layers() == 0);
        for (int i = 0; i < captures; ++i) {
            const auto* pixel = selected.pixels()+4*(90*320+32*i+16);
            assert(std::equal(colors[i].begin(),colors[i].end(),pixel));
        }
    };
    assert(render(frame) == 0);
    expect();
    auto reordered = frame;
    std::swap(reordered.layers[1],reordered.layers[firstConsumer]);
    std::swap(reordered.geometry[1],reordered.geometry[firstConsumer]);
    assert(render(reordered) == 2 && noFrame(selected) && !selected.terminal_failure());
    assert(render(frame) == 0);
    expect();

    // The second frame must reclaim the first frame's oversized allocations
    // before it reaches the producers that previously used them.
    for (const int first : {3, 0}) {
        auto oversized = frame;
        for (int i = first; i < first + 3; ++i) {
            auto& producer = oversized.layers[2*i+1];
            producer.width = 80;
            producer.height = 12;
        }
        assert(render(oversized) == 0);
        expect();
    }
    auto visibleUnused = frame;
    for (int i = 2*captures; i < firstConsumer; ++i) visibleUnused.layers[i].visible = true;
    assert(render(visibleUnused) == 0);
    expect();
}

static void effectlessCopyCapture(const fs::path& directory, SelectedSceneRenderer& selected) {
    constexpr std::uint64_t id = 93;
    const std::string manifest = R"({"version":118,"type":"scene","title":"Effectless copy capture","width":320,"height":180,
      "assets":[{"name":"red","offset":0,"length":4,"width":1,"height":1}],
      "shaders":[{"vertex":"#version 330 core\nin vec3 a_Position; in vec2 a_TexCoord; out vec2 uv; void main(){ uv=a_TexCoord; gl_Position=vec4(a_Position,1); }",
        "fragment":"#version 330 core\nin vec2 uv; uniform sampler2D g_Texture1; out vec4 ls_FragColor; void main(){ ls_FragColor=texture(g_Texture1,uv); }",
        "uniforms":[],"textures":[],"inputs":[1]}],
      "shaderGraphs":[{"targets":[],"passes":[{"program":0,"target":-1,"inputs":[{"slot":1,"source":-67}]}]}],
      "scene":{"width":3,"height":1,"clearcolor":[0,0,1,1],"nodes":[],"layers":[
        {"asset":0,"copyBackground":true,"shaderCapture":63,"x":0.5,"y":0.5,"width":1,"height":1,"blend":"copy","effects":[]},
        {"asset":0,"x":2.5,"y":0.5,"width":1,"height":1,"blend":"copy","effects":[{"type":"shadergraph","program":0}]}]}})";
    const auto path = directory / liveshell_scene_source::snapshot_filename(id);
    {
        std::ofstream file(path,std::ios::binary);
        assert(file);
        file.write("LSWALL01",8);
        for (unsigned shift=0;shift<32;shift+=8) file.put(char((manifest.size()>>shift)&255));
        file.write(manifest.data(),std::streamsize(manifest.size()));
        const char red[]{char(255),0,0,char(128)};
        file.write(red,sizeof(red));
        assert(file);
    }
    const liveshell_scene_source::Descriptor source{id, std::uint32_t(fs::file_size(path)),
        liveshell_scene_source::Descriptor::Scene, "EffectlessCopyCapture.lsw"};
    liveshell_content::Engine authority;
    std::string error;
    assert(authority.loadSceneData(path.string(),error));
    liveshell_layers::PreparedScene frame;
    assert(authority.prepareScene(frame,320,180,0,error));
    std::vector<std::uint8_t> body;
    Header request{1, id, 320, 180, 1, 0, 0, 0};
    const auto expect = [&](int x, const std::array<std::uint8_t,4>& color) {
        assert(std::equal(color.begin(),color.end(),selected.pixels()+4*(90*320+x)));
    };
    for (const bool consume : {true, false}) {
        frame.layers[1].visible = consume;
        assert(encode_scene(frame,1,body,error));
        request.bytes = std::uint32_t(body.size());
        const auto status = selected.render(request,body.data(),body.size(),source,directory.string(),error);
        if (status) std::cerr << "Effectless copy capture: " << error << '\n';
        assert(status == 0);
        assert(selected.pixels() && selected.gpu_effect_passes() == unsigned(consume) && selected.cpu_effect_layers() == 0);
        expect(53,{255,0,0,128});
        expect(267,consume ? std::array<std::uint8_t,4>{128,0,127,255} : std::array<std::uint8_t,4>{0,0,255,255});
    }
}

static void projectedShader(const fs::path& directory, SelectedSceneRenderer& selected) {
    using Descriptor = liveshell_scene_source::Descriptor;
    const std::string manifest = R"JSON({"version":43,"type":"scene","title":"Projected backdrop","width":320,"height":180,
      "assets":[{"name":"pixel","offset":0,"length":4,"width":1,"height":1},
                {"name":"receiver","offset":4,"length":16384,"width":64,"height":64}],
      "shaders":[{"vertex":"#version 330 core\nin vec3 a_Position; uniform mat4 g_EffectModelViewProjectionMatrix; uniform mat4 g_ModelViewProjectionMatrix; out vec4 projected; void main(){ vec4 p=vec4(a_Position,1); gl_Position=g_ModelViewProjectionMatrix*p; projected=g_EffectModelViewProjectionMatrix*p; }",
      "fragment":"#version 330 core\nin vec4 projected; uniform sampler2D g_Texture1; out vec4 ls_FragColor; void main(){ vec4 bg=texture(g_Texture1,projected.xy/projected.w*.5+.5); ls_FragColor=vec4(bg.r,.25,bg.b,1); }",
      "uniforms":[],"textures":[],"inputs":[1],"effectProjection":true}],
      "shaderGraphs":[{"targets":[],"passes":[{"program":0,"target":-1,"inputs":[{"slot":1,"source":-3}]}]}],
      "scene":{"width":4,"height":4,"clearcolor":[0,0,1,1],"nodes":[],"layers":[
        {"asset":0,"x":2,"y":3,"width":4,"height":2,"blend":"copy","effects":[]},
        {"asset":1,"x":2,"y":2,"width":2,"height":3,"angle":158,"scaleX":-1,"scaleY":1,"blend":"copy",
         "effects":[{"type":"shadergraph","program":0}]}]}})JSON";
    const auto write = [](const fs::path& path, const std::string& json) {
        std::ofstream file(path,std::ios::binary);
        assert(file);
        file.write("LSWALL01",8);
        for (unsigned shift=0;shift<32;shift+=8) file.put(char((json.size()>>shift)&255));
        file.write(json.data(),std::streamsize(json.size()));
        const char pixel[]{char(255),0,0,char(255)};
        file.write(pixel,sizeof(pixel));
        const std::array<char,16384> receiver{};
        file.write(receiver.data(),receiver.size());
        assert(file);
    };
    constexpr std::uint64_t id = 58;
    const auto path = directory / liveshell_scene_source::snapshot_filename(id);
    const auto invalid = directory / "invalid-projected-shader.lsw";
    liveshell_content::Engine authority;
    std::string error;
    auto rejected = manifest;
    rejected.replace(rejected.find("43"),2,"42");
    write(invalid,rejected);
    assert(!authority.loadSceneData(invalid.string(),error));
    rejected = manifest;
    rejected.replace(rejected.find("\"source\":-3"),11,"\"source\":-1");
    write(invalid,rejected);
    assert(!authority.loadSceneData(invalid.string(),error));
    write(path,manifest);
    assert(authority.loadSceneData(path.string(),error));
    assert(authority.scenePrograms()[0].effectProjection);
    const Descriptor source{id,std::uint32_t(fs::file_size(path)),Descriptor::Scene,"Projected.lsw"};
    liveshell_layers::PreparedScene frame;
    assert(authority.prepareScene(frame,320,180,0,error));
    assert(frame.layers[1].angle==158 && frame.layers[1].scaleX==-1);
    std::vector<std::uint8_t> body;
    assert(encode_scene(frame,2,body,error));
    const Header request{1,id,320,180,2,0,std::uint32_t(body.size()),0};
    assert(selected.render(request,body.data(),body.size(),source,directory.string(),error)==0);
    assert(selected.pixels() && selected.gpu_effect_passes()==1 && selected.cpu_effect_layers()==0);
    const auto expect = [&](int x,int y,std::array<std::uint8_t,4> color) {
        assert(std::equal(color.begin(),color.end(),selected.pixels()+4*(y*320+x)));
    };
    expect(160,64,{255,64,0,255});
    expect(160,112,{0,64,255,255});
    expect(24,64,{255,0,0,255});
    expect(24,112,{0,0,255,255});

    rejected = manifest;
    rejected.replace(rejected.find("\"inputs\":[1]"),12,"\"inputs\":[1,2]");
    const std::string sceneSampler = R"({"slot":1,"source":-3})";
    rejected.replace(rejected.find(sceneSampler),sceneSampler.size(),
                     R"({"slot":1,"source":-1},{"slot":2,"source":-3})");
    const auto inactive = directory / liveshell_scene_source::snapshot_filename(id+1);
    write(inactive,rejected);
    assert(authority.loadSceneData(inactive.string(),error));
    const Descriptor invalidSource{id+1,std::uint32_t(fs::file_size(inactive)),Descriptor::Scene,"InactiveBackdrop.lsw"};
    auto invalidRequest = request;
    invalidRequest.source = invalidSource.id;
    assert(selected.render(invalidRequest,body.data(),body.size(),invalidSource,directory.string(),error)!=0);
    assert(error == "Source shader effect projection requires an active scene sampler");
}

int main(int argc, char** argv) {
    assert(argc == 4);
    const fs::path directory = argv[3]; assert(fs::is_directory(directory));
    struct Case { liveshell_scene_source::Descriptor source; Header request;
        std::vector<std::uint8_t> body, pixels; unsigned gpuPasses = 0; };
    std::vector<Case> recorded;
    liveshell_frame::GpuRenderer target;
    std::string error;
    liveshell_scene_source::Descriptor source;
    Header request;
    std::vector<std::uint8_t> body;
    for (unsigned id = 1; id <= 2; ++id) {
        source.id = id; source.kind = liveshell_scene_source::Descriptor::Scene;
        source.name = "Selected.lsw"; source.bytes = std::uint32_t(fs::file_size(argv[id]));
        const auto path = directory / liveshell_scene_source::snapshot_filename(id);
        assert(!fs::exists(path)); fs::copy_file(argv[id], path);
        liveshell_content::Engine authority;
        assert(authority.loadSceneData(argv[id], error));
        liveshell_gpu_scene::QuadRenderer reference;
        bool ready = false;
        for (const auto dimensions : {std::pair<int, int>{320, 180}, {1920, 1080}}) {
            for (const double time : {0.0, 1.0, 1440.0}) {
                liveshell_layers::PreparedScene frame;
                assert(authority.prepareScene(frame, dimensions.first, dimensions.second, time, error));
                assert(encode_scene(frame, authority.sceneAssets().size(), body, error));
                request = {++cases, id, std::uint16_t(dimensions.first), std::uint16_t(dimensions.second),
                    std::uint16_t(authority.sceneAssets().size()), 0, std::uint32_t(body.size()), std::uint64_t(time * 1000000)};
                const liveshell_frame::Request extent{cases, request.width, request.height, 0};
                assert(target.begin_frame(extent));
                if (!ready) { assert(reference.initialize(authority.sceneAssets(), error, authority.scenePrograms())); ready = true; }
                assert(reference.draw(frame, target.framebuffer(), error) && target.read_frame());
                const auto count = std::size_t(request.width) * request.height * 4;
                assert(reference.last_cpu_effect_layers() == 0);
                recorded.push_back({source, request, body, {target.pixels(), target.pixels() + count}, reference.last_gpu_effect_passes()});
            }
        }
        assert(target.make_current() && reference.cleanup());
    }
    // EGL termination invalidates every context on the shared display. Complete
    // and close the reference target before starting the selected renderer.
    assert(target.cleanup());
    SelectedSceneRenderer selected;
    assert(noFrame(selected));
    for (const auto& item : recorded) {
        source = item.source; request = item.request; body = item.body;
        liveshell_layers::PreparedScene values;
        assert(decode_scene(body.data(), body.size(), request.assets, values, error));
        auto wrongCount = request; ++wrongCount.assets;
        std::vector<std::uint8_t> wrongCountBody;
        assert(encode_scene(values, wrongCount.assets, wrongCountBody, error));
        wrongCount.bytes = std::uint32_t(wrongCountBody.size());
        if (selected.loaded_source() != source.id) {
            // Request metadata cannot poison this immutable ID's load cache.
            assert(selected.render(wrongCount, wrongCountBody.data(), wrongCountBody.size(), source, directory.string(), error) == 2);
            assert(noFrame(selected) && !selected.terminal_failure() && selected.loaded_source() == 0);
        }
        assert(selected.render(request, body.data(), body.size(), source, directory.string(), error) == 0);
        assert(selected.loaded_source() == source.id && !selected.terminal_failure());
        assert(selected.pixels());
        assert(selected.gpu_effect_passes() == item.gpuPasses && selected.cpu_effect_layers() == 0);
        assert(!std::memcmp(selected.pixels(), item.pixels.data(), item.pixels.size()));
        auto bad = request; ++bad.source;
        assert(selected.render(bad, body.data(), body.size(), source, directory.string(), error) == 2);
        assert(noFrame(selected));
        bad = request; bad.width = request.width == 320 ? 640 : 320;
        assert(selected.render(bad, body.data(), body.size(), source, directory.string(), error) == 2);
        assert(noFrame(selected));
        bad = request; ++bad.active_us; ++bad.active_us;
        assert(selected.render(bad, body.data(), body.size(), source, directory.string(), error) == 2);
        assert(noFrame(selected));
        auto malformed = body; malformed[0] ^= 1;
        assert(selected.render(request, malformed.data(), malformed.size(), source, directory.string(), error) == 2);
        assert(noFrame(selected));
        // Cached source: wrong count must reject even when every original
        // index remains in range. It must also reject a newly in-range index
        // that has no corresponding retained source texture, without terminal
        // GPU failure or replacing the source.
        assert(selected.render(wrongCount, wrongCountBody.data(), wrongCountBody.size(), source, directory.string(), error) == 2);
        assert(noFrame(selected) && selected.loaded_source() == source.id && !selected.terminal_failure());
        values.layers.front().asset = request.assets;
        assert(encode_scene(values, wrongCount.assets, wrongCountBody, error));
        wrongCount.bytes = std::uint32_t(wrongCountBody.size());
        assert(selected.render(wrongCount, wrongCountBody.data(), wrongCountBody.size(), source, directory.string(), error) == 2);
        assert(noFrame(selected));
        assert(selected.loaded_source() == source.id && !selected.terminal_failure());
        assert(selected.render(request, body.data(), body.size(), source, directory.string(), error) == 0);
        assert(selected.pixels() && !std::memcmp(selected.pixels(), item.pixels.data(), item.pixels.size()));
        assert(selected.gpu_effect_passes() == item.gpuPasses && selected.cpu_effect_layers() == 0);
        if (source.id == 1 && request.active_us == 1440000000 && request.width == 1920) {
            auto missing = source; missing.id = 3; bad = request; bad.source = 3;
            assert(selected.render(bad, body.data(), body.size(), missing, directory.string(), error) == 1);
            assert(noFrame(selected));
            assert(selected.loaded_source() == 0 && !selected.terminal_failure());
            // Same failed immutable ID is cached; later valid IDs still recover.
            assert(selected.render(bad, body.data(), body.size(), missing, directory.string(), error) == 1);
            assert(noFrame(selected));
        }
    }
    // Source metadata uses open(O_NONBLOCK|O_NOFOLLOW), fstat and checked close.
    // Every refusal must leave pixels unpublished, cache the failed immutable
    // identity, and permit a distinct valid identity to recover with exact RGBA.
    const auto& baseline = recorded.front();
    unsigned metadataCases = 0;
    for (unsigned invalid = 0; invalid < 5; ++invalid) {
        auto refused = baseline.source; refused.id = 10 + invalid * 2;
        auto refusedRequest = baseline.request; refusedRequest.source = refused.id;
        const auto refusedPath = directory / liveshell_scene_source::snapshot_filename(refused.id);
        assert(!fs::exists(refusedPath));
        if (invalid == 0) fs::create_symlink(fs::absolute(argv[1]), refusedPath);
        if (invalid == 1) assert(::mkfifo(refusedPath.c_str(), 0600) == 0);
        if (invalid == 2) assert(fs::create_directory(refusedPath));
        if (invalid >= 3) {
            fs::copy_file(argv[1], refusedPath);
            if (invalid == 3) ++refused.bytes;
            else --refused.bytes;
        }
        // A mistakenly blocking FIFO open would terminate this host test after
        // five seconds; the successful path must return far sooner without a writer.
        if (invalid == 1) ::alarm(5);
        const auto started = std::chrono::steady_clock::now();
        const auto status = selected.render(refusedRequest, baseline.body.data(), baseline.body.size(), refused, directory.string(), error);
        const auto elapsed = std::chrono::steady_clock::now() - started;
        if (invalid == 1) ::alarm(0);
        assert(status == 1 && noFrame(selected) && !selected.terminal_failure() && selected.loaded_source() == 0);
        assert(error.find("Selected snapshot descriptor check errno=") == 0);
        if (invalid == 1) assert(elapsed < std::chrono::seconds(2));
        // Even repairing the old filename cannot redefine a failed immutable ID.
        assert(fs::remove(refusedPath)); fs::copy_file(argv[1], refusedPath);
        refused.bytes = baseline.source.bytes;
        assert(selected.render(refusedRequest, baseline.body.data(), baseline.body.size(), refused, directory.string(), error) == 1);
        assert(noFrame(selected) && !selected.terminal_failure() && selected.loaded_source() == 0);
        assert(error == "Selected asset load previously failed");
        auto recovered = baseline.source; recovered.id = refused.id + 1;
        auto recoveredRequest = baseline.request; recoveredRequest.source = recovered.id;
        const auto recoveredPath = directory / liveshell_scene_source::snapshot_filename(recovered.id);
        assert(!fs::exists(recoveredPath)); fs::copy_file(argv[1], recoveredPath);
        assert(selected.render(recoveredRequest, baseline.body.data(), baseline.body.size(), recovered, directory.string(), error) == 0);
        assert(selected.loaded_source() == recovered.id && !selected.terminal_failure() && selected.pixels());
        assert(!std::memcmp(selected.pixels(), baseline.pixels.data(), baseline.pixels.size()));
        assert(selected.gpu_effect_passes() == baseline.gpuPasses && selected.cpu_effect_layers() == 0);
        ++metadataCases;
    }
    assert(metadataCases == 5);
    // A real version10 asset-only reload plus authoritative blur body must
    // expose two actual GPU passes, never a CPU fallback layer. Constant input
    // gives an independent exact-RGBA oracle without float-sampling tolerance.
    const std::string blurJson = R"({"version":10,"type":"scene","title":"Counter blur","width":320,"height":180,"assets":[{"name":"constant","offset":0,"length":4,"width":1,"height":1}],"scene":{"width":4,"height":4,"clearcolor":[0,0,0,1],"nodes":[],"layers":[{"asset":0,"x":2,"y":2,"width":4,"height":4,"blend":"source-over","effects":[{"type":"blurprecise3"}]}]}})";
    liveshell_scene_source::Descriptor blurSource{40, std::uint32_t(12 + blurJson.size() + 4), liveshell_scene_source::Descriptor::Scene, "CounterBlur.lsw"};
    const auto blurPath = directory / liveshell_scene_source::snapshot_filename(blurSource.id);
    assert(!fs::exists(blurPath));
    {
        std::ofstream bundle(blurPath, std::ios::binary);
        assert(bundle); bundle.write("LSWALL01", 8);
        const auto size = std::uint32_t(blurJson.size());
        for (unsigned shift = 0; shift < 32; shift += 8) bundle.put(char((size >> shift) & 255));
        bundle.write(blurJson.data(), std::streamsize(blurJson.size()));
        const char pixel[4] = {80, 120, char(200), char(255)}; bundle.write(pixel, 4);
        bundle.close(); assert(bundle);
    }
    liveshell_content::Engine blurAuthority;
    assert(blurAuthority.loadSceneData(blurPath.string(), error));
    liveshell_layers::PreparedScene blurValues;
    assert(blurAuthority.prepareScene(blurValues, 320, 180, 0, error));
    std::vector<std::uint8_t> blurBody;
    assert(encode_scene(blurValues, 1, blurBody, error));
    Header blurRequest{1, blurSource.id, 320, 180, 1, 0, std::uint32_t(blurBody.size()), 0};
    const auto checkConstant = [&] {
        assert(selected.pixels());
        for (std::size_t i = 0; i < 320 * 180 * 4; i += 4)
            assert(selected.pixels()[i] == 80 && selected.pixels()[i+1] == 120 && selected.pixels()[i+2] == 200 && selected.pixels()[i+3] == 255);
    };
    assert(selected.render(blurRequest, blurBody.data(), blurBody.size(), blurSource, directory.string(), error) == 0);
    checkConstant(); assert(selected.gpu_effect_passes() == 2 && selected.cpu_effect_layers() == 0);
    auto invalidBlur = blurRequest; ++invalidBlur.source;
    assert(selected.render(invalidBlur, blurBody.data(), blurBody.size(), blurSource, directory.string(), error) == 2);
    assert(noFrame(selected)); // counters cannot leak the preceding two passes
    assert(selected.render(blurRequest, blurBody.data(), blurBody.size(), blurSource, directory.string(), error) == 0);
    checkConstant(); assert(selected.gpu_effect_passes() == 2 && selected.cpu_effect_layers() == 0);
    blurValues.layers.front().effects.clear();
    assert(encode_scene(blurValues, 1, blurBody, error)); blurRequest.bytes = std::uint32_t(blurBody.size());
    assert(selected.render(blurRequest, blurBody.data(), blurBody.size(), blurSource, directory.string(), error) == 0);
    checkConstant(); assert(selected.gpu_effect_passes() == 0 && selected.cpu_effect_layers() == 0);
    sourceShader(directory, selected);
    liveShaderUniform(directory, selected, false);
    liveShaderUniform(directory, selected, true);
    liveShaderUniform(directory, selected, true, true);
    materialProperties(directory, selected);
    shaderGraph(directory, selected);
    crossLayerShader(directory, selected);
    crossLayerShader(directory, selected, true);
    hiddenProjectedCapture(directory, selected);
    expandedNamedCaptures(directory, selected);
    effectlessCopyCapture(directory, selected);
    projectedShader(directory, selected);
    assert(selected.cleanup() && selected.cleanup());
    assert(noFrame(selected));
    assert(selected.render(request, body.data(), body.size(), source, directory.string(), error) == 1);
    assert(noFrame(selected));
    std::cout << "selected_scene_gpu PASS cases=" << cases << " exact_RGBA=1 exclusions=0 metadata_cases=" << metadataCases << " blur_gpu_passes=2 blur_cpu_layers=0 accepted_plain_reset=1 reject_cleanup_zero=1 reload/reject/recover/cleanup\n";
}
