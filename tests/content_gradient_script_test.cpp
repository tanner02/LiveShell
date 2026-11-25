// Effect property callbacks feed both CPU and prepared GPU scenes.
#include "../src/liveshell_content.hpp"
#include "../src/liveshell_prepared_scene.hpp"
#include <array>
#include <cstdio>
#include <cstdlib>
#include <unistd.h>

using liveshell_content::Engine;
using liveshell_gradient_color::Params;
using Color = std::array<double,3>;

static void require(bool condition,const std::string& detail) {
    if (!condition) {
        std::fprintf(stderr,"Gradient Color script test: %s\n",detail.c_str());
        std::exit(1);
    }
}

struct Bundle {
    std::string path;
    explicit Bundle(const std::string& json) {
        char name[]="/tmp/liveshell-gradient-script-XXXXXX";
        const int fd=mkstemp(name);
        require(fd>=0,"temporary bundle");
        path=name;
        FILE* f=fdopen(fd,"wb");
        require(f&&std::fwrite("LSWALL01",1,8,f)==8,"bundle header");
        for (unsigned shift=0;shift<32;shift+=8)
            require(std::fputc((json.size()>>shift)&255,f)!=EOF,"manifest length");
        require(std::fwrite(json.data(),1,json.size(),f)==json.size(),"manifest bytes");
        constexpr uint8_t pixel[]={71,83,97,255};
        require(std::fwrite(pixel,1,4,f)==4&&std::fclose(f)==0,"bundle raster");
    }
    ~Bundle(){std::remove(path.c_str());}
};

static std::string source() {
    return R"JSON({"version":22,"type":"scene","title":"Live Gradient Color","width":320,"height":180,
     "assets":[{"name":"pixel","offset":0,"length":4,"width":1,"height":1}],
     "scene":{"width":320,"height":180,"clearcolor":[0,0,0,1],"nodes":[{"parent":-1,"x":160,"y":90}],
     "layers":[{"node":0,"asset":0,"width":320,"height":180,"blend":"source-over","effects":[{"type":"opacity","alpha":1},
       {"type":"gradientcolor","axis":0,"blendMode":0,"amount":1,"hueSpeed":0,"oscillate":0,"opacity":1,
        "color1":[1,0,0],"color2":[0,0,1],"mask":-1}]}],
     "scripting":{"objects":[{"node":0,"id":50,"name":"Owner","parent":-1,"origin":[160,90,0],
       "scale":[1,1,1],"angles":[0,0,0],"visible":true,"alpha":1,"color":[1,1,1],"size":[320,180],"nativeLayer":0}],
     "modules":[
       {"name":"color.js","source":"export function init(v){ if(v.x!==1||v.y!==0||v.z!==0) throw Error('wrong initial color'); return new Vec3(0,1,0); } export function update(v){ return engine.runtime===2 ? [2,0,0] : engine.runtime===3 ? [1,1,0] : v; }"},
       {"name":"amount.js","source":"export function init(v){ return v+.25; } export function update(v){ return engine.runtime===2 ? -1 : engine.runtime===3 ? 2 : v; }"}],
     "bindings":[{"node":0,"owner":"effect","effect":1,"property":"color1","module":"color.js","overrides":{}},
         {"node":0,"owner":"effect","effect":1,"property":"amount","module":"amount.js","overrides":{}}],
     "users":[{"node":0,"owner":"effect","effect":1,"property":"color2","setting":{"value":[0,0,1],"user":"accent"}}],
     "animations":[],"userProperties":{"accent":{"type":"color","value":"0.1 0.2 0.3"}}}}})JSON";
}

static std::string replace(std::string json,const std::string& from,const std::string& to) {
    const auto position=json.find(from);
    require(position!=std::string::npos,"fixture mutation anchor");
    json.replace(position,from.size(),to);
    return json;
}

static Params projected(Engine& engine,double time,bool normal) {
    std::string error;
    liveshell_layers::PreparedScene scene,decoded;
    if(normal) {
        require(engine.evaluateScene(time,error),error);
        require(engine.prepareCurrentScene(scene,1920,1080,time,error),error);
    } else {
        require(engine.prepareScene(scene,1920,1080,time,error),error);
    }
    require(scene.layers.size()==1&&scene.layers[0].effects.size()==2,"effect order");
    std::vector<uint8_t> bytes;
    require(liveshell_prepared::encode_scene(scene,1,bytes,error),error);
    require(liveshell_prepared::decode_scene(bytes.data(),bytes.size(),1,decoded,error),error);
    require(decoded.layers[0].effects[0].type=="opacity"&&decoded.layers[0].effects[0].alpha==1,
            "adjacent opacity unchanged");
    const auto& gradient=decoded.layers[0].effects[1];
    require(gradient.gradientColor&&gradient.gradientColor->blendMode==0&&
            gradient.gradientColor->axis==0&&gradient.gradientMask==-1,"static Gradient Color routing");
    return *gradient.gradientColor;
}

static std::string visibility_source(const char* selected) {
    auto value=replace(source(),"\"version\":22","\"version\":23");
    value=replace(value,"\"blendMode\":0","\"blendMode\":0,\"visible\":false");
    value=replace(value,"\"users\":[",R"JSON("users":[{"node":0,"owner":"effect","effect":1,"property":"visible",
        "setting":{"value":false,"user":{"name":"mode","condition":"3"}}},)JSON");
    return replace(value,"\"userProperties\":{",
        std::string(R"JSON("userProperties":{"mode":{"type":"combo","options":[{"value":"0"},{"value":"3"}],"value":")JSON")
        +selected+"\"},");
}

static void visibility_cases() {
    std::string error;
    for(const char* selected:{"0","3","0"}) {
        Bundle fixture(visibility_source(selected));
        Engine cpu,authority;
        require(cpu.load(fixture.path,error),error);
        require(authority.loadSceneData(fixture.path,error),error);
        liveshell_layers::PreparedScene frame;
        require(authority.prepareScene(frame,1920,1080,1,error),error);
        const bool visible=std::string(selected)=="3";
        require(frame.layers.size()==1&&frame.layers[0].effects.size()==(visible?2u:1u),
                "visibility controls the prepared chain");
        require(frame.layers[0].effects[0].type=="opacity","adjacent opacity keeps its order");
        if(visible)
            require(frame.layers[0].effects[1].gradientColor->color1==Color{0,1,0},
                    "visibility does not move effect script bindings");
        std::vector<uint8_t> bytes,pixels(320*180*4);
        require(liveshell_prepared::encode_scene(frame,1,bytes,error),error);
        require(cpu.render(pixels.data(),1,error),error);
        const std::array<uint8_t,4> base{71,83,97,255};
        require(std::equal(base.begin(),base.end(),pixels.begin()+(90*320+160)*4)==!visible,
                "CPU uses the same enabled effects");
        if(visible){
            frame.layers[0].effects[1].gradientVisible=false;
            require(!liveshell_prepared::encode_scene(frame,1,bytes,error),
                    "unfiltered disabled effect cannot enter the prepared wire");
        }
    }
    for(const auto& invalid:{
        replace(visibility_source("3"),"\"version\":23","\"version\":22"),
        replace(visibility_source("3"),"\"blendMode\":0,\"visible\":false","\"blendMode\":0,\"visible\":0"),
        replace(visibility_source("0"),"\"axis\":0,\"blendMode\":0","\"axis\":3,\"blendMode\":0"),
    }){
        Bundle fixture(invalid);
        Engine data;
        require(!data.loadSceneData(fixture.path,error)&&!error.empty(),
                "reject malformed or older visibility fields even when disabled");
    }
}

static std::string texture_blend_source() {
    return R"JSON({"version":30,"type":"scene","title":"Live Texture Blend","width":320,"height":180,
     "assets":[{"name":"pixel","offset":0,"length":4,"width":1,"height":1}],
     "scene":{"width":320,"height":180,"clearcolor":[0,0,0,1],"nodes":[{"parent":-1,"x":160,"y":90}],
     "layers":[{"node":0,"asset":0,"width":320,"height":180,"blend":"source-over","effects":[{"type":"opacity","alpha":1},
       {"type":"textureblend","texture":0,"textureUvScale":[1,1],"blendMode":31,"multiply":0.25}]}],
     "scripting":{"objects":[{"node":0,"id":50,"name":"Owner","parent":-1,"origin":[160,90,0],
       "scale":[1,1,1],"angles":[0,0,0],"visible":true,"alpha":1,"color":[1,1,1],"size":[320,180],"nativeLayer":0}],
     "modules":[{"name":"multiply.js","source":"export function init(v){ if(v!==0.25) throw Error('wrong initial multiply'); return 0; } export function update(v){ return engine.runtime===2 ? -1 : engine.runtime===3 ? 1 : v; }"}],
     "bindings":[{"node":0,"owner":"effect","effect":1,"property":"multiply","module":"multiply.js","overrides":{}}],
     "users":[],"animations":[],"userProperties":{}}}})JSON";
}

static void texture_blend_cases() {
    Bundle fixture(texture_blend_source());
    Engine cpu,authority;
    std::string error;
    require(cpu.load(fixture.path,error),error);
    require(authority.loadSceneData(fixture.path,error),error);
    std::vector<uint8_t> pixels(320*180*4);
    auto check_frame = [&](double time,double multiply,const std::array<uint8_t,4>& expected) {
        liveshell_layers::PreparedScene normal,data,decoded;
        require(cpu.evaluateScene(time,error),error);
        require(cpu.prepareCurrentScene(normal,320,180,time,error),error);
        require(authority.prepareScene(data,320,180,time,error),error);
        std::vector<uint8_t> bytes,normalBytes;
        require(liveshell_prepared::encode_scene(data,1,bytes,error),error);
        require(liveshell_prepared::encode_scene(normal,1,normalBytes,error),error);
        require(normalBytes==bytes,"Texture Blend CPU and data authority agree");
        require(liveshell_prepared::decode_scene(bytes.data(),bytes.size(),1,decoded,error),error);
        require(decoded.layers.size()==1&&decoded.layers[0].effects.size()==2,"Texture Blend effect order");
        const auto& effects=decoded.layers[0].effects;
        require(effects[0].type=="opacity"&&effects[0].alpha==1,"adjacent opacity unchanged");
        const auto& blend=effects[1];
        require(blend.type=="textureblend"&&blend.flow==0&&blend.flowUvScale==std::array<double,2>{1,1}&&
                blend.textureBlend&&blend.textureBlend->blendMode==31&&blend.textureBlend->multiply==multiply,
                "decoded Texture Blend uses the valid script multiplier");
        require(cpu.renderCurrentScene(pixels.data(),time,error),error);
        require(std::equal(expected.begin(),expected.end(),pixels.begin()+(90*320+160)*4),
                "CPU pixel matches the script multiplier");
    };
    check_frame(1,0,{71,83,97,255});
    check_frame(2,0,{71,83,97,255});
    check_frame(3,1,{142,166,194,255});
    for(const auto& invalid:{
        replace(texture_blend_source(),"\"version\":30","\"version\":29"),
        replace(texture_blend_source(),"\"effect\":1","\"effect\":0"),
    }) {
        Bundle bad(replace(invalid,"Live Texture Blend","Rejected Texture Blend"));
        require(!cpu.load(bad.path,error)&&!error.empty(),"invalid Texture Blend script rejected in CPU mode");
        require(!authority.loadSceneData(bad.path,error)&&!error.empty(),"invalid Texture Blend script rejected in data mode");
        require(cpu.title()=="Live Texture Blend"&&authority.title()=="Live Texture Blend",
                "rejected load preserves both Texture Blend scenes");
        check_frame(3,1,{142,166,194,255});
    }
}

static void named_effect_visibility_cases() {
    auto json=replace(texture_blend_source(),"\"version\":30","\"version\":80");
    json=replace(json,"\"effects\":[",R"JSON("effectSlots":[null,{"effect":1,"name":"Blend","visible":false}],"effects":[)JSON");
    json=replace(json,"\"multiply\":0.25","\"multiply\":1");
    json=replace(json,"\"property\":\"multiply\"","\"property\":\"effectVisible\"");
    json=replace(json,R"JSON(if(v!==0.25) throw Error('wrong initial multiply'); return 0; } export function update(v){ return engine.runtime===2 ? -1 : engine.runtime===3 ? 1 : v; })JSON",
        R"JSON(if(v!==false || thisLayer.getEffect('Blend').visible!==v) throw Error('wrong saved visibility'); } export function update(v){ return engine.runtime===1 ? true : engine.runtime===2 ? 1 : false; })JSON");
    Bundle fixture(json);
    Engine cpu,authority;
    std::string error;
    require(cpu.load(fixture.path,error),error);
    require(authority.loadSceneData(fixture.path,error),error);
    std::vector<uint8_t> pixels(320*180*4);
    for(double time:{1.,2.,3.}){
        const bool enabled=time!=3;
        liveshell_layers::PreparedScene normal,data;
        require(cpu.evaluateScene(time,error),error);
        require(cpu.prepareCurrentScene(normal,320,180,time,error),error);
        require(authority.prepareScene(data,320,180,time,error),error);
        std::vector<uint8_t> bytes,normalBytes;
        require(liveshell_prepared::encode_scene(data,1,bytes,error),error);
        require(liveshell_prepared::encode_scene(normal,1,normalBytes,error),error);
        require(normalBytes==bytes,"Named-effect visibility agrees with prepared authority");
        require(data.layers.size()==1&&data.layers[0].effects.size()==(enabled?2u:1u)&&
                data.layers[0].effects[0].type=="opacity","Visibility only toggles the bound effect");
        if(enabled)require(data.layers[0].effects[1].type=="textureblend","Enabled Blend preserves its order");
        require(cpu.renderCurrentScene(pixels.data(),time,error),error);
        const std::array<uint8_t,4> expected=enabled?std::array<uint8_t,4>{142,166,194,255}:
            std::array<uint8_t,4>{71,83,97,255};
        require(std::equal(expected.begin(),expected.end(),pixels.begin()+(90*320+160)*4),
                "CPU pixel follows boolean visibility and preserves the last valid value");
    }
    for(const auto& invalid:{
        replace(json,"\"version\":80","\"version\":79"),
        replace(json,R"JSON({"effect":1,"name":"Blend","visible":false})JSON","null"),
        replace(json,R"JSON("owner":"effect","effect":1)JSON",R"JSON("owner":"effect","effect":0)JSON"),
    }){
        Bundle bad(invalid);
        require(!cpu.load(bad.path,error)&&!error.empty(),"Invalid visibility target rejected in CPU mode");
        require(!authority.loadSceneData(bad.path,error)&&!error.empty(),"Invalid visibility target rejected in data mode");
    }
}

static void user_effect_visibility_cases() {
    const std::string json=R"JSON({"version":81,"type":"scene","title":"Live Tint Visibility","width":320,"height":180,
      "assets":[{"name":"pixel","offset":0,"length":4,"width":1,"height":1}],
      "scene":{"width":320,"height":180,"clearcolor":[0,0,0,1],"nodes":[{"parent":-1,"x":160,"y":90}],
      "layers":[{"node":0,"asset":0,"width":320,"height":180,"blend":"source-over",
        "effects":[{"type":"opacity","alpha":1},{"type":"tint","blendMode":0,"color":[1,0,0],"opacity":1,
          "mask":-1,"maskUvScale":[1,1],"opaqueNormal":false}],"effectSlots":[null,{"effect":1,"visible":false}]}],
      "scripting":{"objects":[{"node":0,"id":50,"name":"Owner","parent":-1,"origin":[160,90,0],
        "scale":[1,1,1],"angles":[0,0,0],"visible":true,"alpha":1,"color":[1,1,1],"size":[320,180],"nativeLayer":0}],
      "modules":[],"bindings":[],"users":[{"node":0,"owner":"effect","effect":1,"property":"effectVisible",
        "setting":{"value":false,"user":"accent"}}],"animations":[],
      "userProperties":{"accent":{"type":"bool","value":true}}}}})JSON";
    Bundle fixture(json);
    Engine cpu,authority;
    std::string error;
    require(cpu.load(fixture.path,error),error);
    require(authority.loadSceneData(fixture.path,error),error);
    require(cpu.evaluateScene(1,error),error);
    require(authority.evaluateScene(1,error),error);
    std::vector<uint8_t> pixels(320*180*4);
    auto check_frame=[&](bool enabled){
        liveshell_layers::PreparedScene normal,data;
        require(cpu.prepareCurrentScene(normal,320,180,1,error),error);
        require(authority.prepareCurrentScene(data,320,180,1,error),error);
        std::vector<uint8_t> bytes,normalBytes;
        require(liveshell_prepared::encode_scene(data,1,bytes,error),error);
        require(liveshell_prepared::encode_scene(normal,1,normalBytes,error),error);
        require(normalBytes==bytes,"User effect visibility gives the same prepared chain");
        require(data.layers.size()==1&&data.layers[0].effects.size()==(enabled?2u:1u)&&
                data.layers[0].effects[0].type=="opacity","Only Tint follows the user setting");
        if(enabled)require(data.layers[0].effects[1].type=="tint","Tint remains in authored order");
        require(cpu.renderCurrentScene(pixels.data(),1,error),error);
        constexpr std::array<uint8_t,4> base{71,83,97,255};
        require(std::equal(base.begin(),base.end(),pixels.begin()+(90*320+160)*4)==!enabled,
                "CPU pixel changes with Tint visibility");
    };
    const auto update=[&](const liveshell_content::SceneUserPropertyValue& value){
        require(cpu.setSceneUserProperties({{"accent",value}},error),error);
        require(authority.setSceneUserProperties({{"accent",value}},error),error);
    };
    check_frame(true);
    update(false);
    check_frame(false);
    update(std::string("1"));
    check_frame(false);
    update(true);
    check_frame(true);
    for(const auto& invalid:{
        replace(json,"\"version\":81","\"version\":80"),
        replace(json,"\"setting\":{\"value\":false","\"setting\":{\"value\":true"),
        replace(json,"\"type\":\"bool\"","\"type\":\"slider\""),
    }){
        Bundle bad(invalid);
        require(!cpu.load(bad.path,error)&&!error.empty(),"Invalid visibility setting rejected in CPU mode");
        require(!authority.loadSceneData(bad.path,error)&&!error.empty(),"Invalid visibility setting rejected in data mode");
    }
}

int main() {
    Bundle fixture(source());
    Engine cpu,data,assets;
    std::string error;
    require(cpu.load(fixture.path,error),error);
    require(data.loadSceneData(fixture.path,error),error);
    require(assets.loadSceneAssets(fixture.path,error),error);
    require(!assets.evaluateScene(1,error),"native asset-only mode does not evaluate scripts");
    std::vector<uint8_t> initial(320*180*4),frame(initial.size());
    for(double time:{1.,2.,3.}){
        const auto cpuParams=projected(cpu,time,true);
        const auto gpuParams=projected(data,time,false);
        const auto color=time==3 ? Color{1,1,0} : Color{0,1,0};
        const auto amount=time==3 ? 2. : 1.25;
        require(cpuParams.color1==color&&gpuParams.color1==color&&
                cpuParams.amount==amount&&gpuParams.amount==amount,"live callback and invalid-update fallback");
        require(cpuParams.color2==Color{.1,.2,.3}&&gpuParams.color2==cpuParams.color2,"authored user color");
        require(cpu.renderCurrentScene(frame.data(),time,error),error);
        if(time==1) initial=frame;
        else require((frame==initial)==(time==2),"CPU pixels use live, bounded controls");
    }
    for(const auto& invalid:{
        replace(source(),"\"version\":22","\"version\":21"),
        replace(source(),"\"property\":\"color1\"","\"property\":\"axis\""),
        replace(source(),"\"effect\":1","\"effect\":0"),
        replace(source(),"\"effect\":1","\"effect\":\"1\""),
        replace(source(),"return new Vec3(0,1,0)","return [0,1,0,1]"),
    }) {
        Bundle bad(invalid);
        require(!cpu.load(bad.path,error)&&!error.empty(),"invalid native scene rejected");
        require(!data.loadSceneData(bad.path,error)&&!error.empty(),"invalid prepared authority rejected");
        require(cpu.title()=="Live Gradient Color"&&projected(cpu,3,true).amount==2,
                "rejected load preserves current scene");
    }
    visibility_cases();
    texture_blend_cases();
    named_effect_visibility_cases();
    user_effect_visibility_cases();
    std::puts("Effect scripts and user visibility CPU, data authority, codec, and schema guards PASS");
}
