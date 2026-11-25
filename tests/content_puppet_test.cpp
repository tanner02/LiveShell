// Native mesh, weighted clip, texture-clock and manifest recovery checks. GPL-3.0.
#include "../src/liveshell_content.hpp"
#include "../src/liveshell_layers.hpp"
#include <array>
#include <cstdio>
#include <cstdlib>
#include <string>
using Frame=std::array<uint8_t,320*180*4>;
static void check(bool ok,const std::string& message){if(!ok){std::fprintf(stderr,"FAIL: %s\n",message.c_str());std::exit(1);}}
static std::string manifest(int imageCount=247){
 std::string assets;
 for(int i=0;i<imageCount;i++){if(i)assets+=',';assets+="{\"name\":\"image"+std::to_string(i)+"\",\"offset\":"+(i==imageCount-1?"16":"0")+",\"length\":16,\"width\":2,\"height\":2}";}
 return std::string(R"({"version":5,"type":"scene","title":"Native puppet fixture","width":320,"height":180,"assets":[)")+assets+R"(],"scene":{"width":8,"height":4,"clearcolor":[0,0,0,1],"nodes":[{"parent":-1,"x":2,"y":2}],"puppets":[{"vertices":[[-1,-1,0,1,0,0,0,0,1,0,0,0],[1,-1,1,1,0,0,0,0,1,0,0,0],[-1,1,0,0,0,0,0,0,1,0,0,0]],"indices":[0,1,2],"bones":[{"parent":-1,"bind":[1,0,0,1,1,2]}],"clips":[{"id":7,"name":"move","mode":"single","fps":1,"frameCount":1,"samples":[[1,2,0,1,1],[5,2,0,1,1]]}]}],"layers":[{"node":0,"asset":0,"width":2,"height":2,"puppet":0,"puppetAnimations":[{"clip":0,"rate":1,"blend":1,"visible":true,"additive":false}],"blend":"source-over","frames":[{"asset":)"+std::to_string(imageCount-1)+R"(,"duration":1},{"asset":0,"duration":1}]}]}})";
}
static std::string changed(std::string text,const std::string& from,const std::string& to){const auto at=text.find(from);check(at!=std::string::npos,"fixture substitution");text.replace(at,from.size(),to);return text;}
static std::string bundle(const std::string& json,bool includeNormal=false){
 const char* path="work/content-host/puppet-check.lsw";FILE* f=std::fopen(path,"wb");check(f!=nullptr,"fixture file");
 std::fwrite("LSWALL01",1,8,f);uint32_t size=static_cast<uint32_t>(json.size());for(int i=0;i<4;i++)std::fputc((size>>(8*i))&255,f);std::fwrite(json.data(),1,json.size(),f);
 for(int image=0;image<2;image++)for(int i=0;i<4;i++){uint8_t pixel[4]={uint8_t(image?0:255),0,uint8_t(image?255:0),255};std::fwrite(pixel,1,4,f);}
 if(includeNormal){
  constexpr std::array<uint8_t,4> normal{160,140,255,255};
  for(int i=0;i<4;i++)std::fwrite(normal.data(),1,normal.size(),f);
 }
 std::fclose(f);return path;
}
static size_t at(int x,int y){return (size_t(y)*320+x)*4;}
static void cameraShake(){
 const auto version=changed(manifest(2),R"("version":5)",R"("version":163)");
 const auto shake=changed(version,R"("clearcolor":)",
     R"("cameraShake":{"enabled":false,"amplitude":1,"roughness":1,"speed":2,"user":"shake"},"clearcolor":)");
 const auto scripted=changed(shake,R"(],"layers":[)",
     R"(],"scripting":{"objects":[{"node":0,"id":1,"name":"Puppet","parent":-1,"origin":[2,2,0],"scale":[1,1,1],)"
     R"("angles":[0,0,0],"visible":true,"alpha":1,"color":[1,1,1],"size":[2,2],"nativeLayer":0}],)"
     R"("modules":[],"bindings":[],"users":[],"animations":[],"userProperties":{"shake":{"type":"bool","value":false}}},"layers":[)");
 liveshell_content::Engine engine;
 liveshell_layers::PreparedScene prepared;
 std::string error;
 check(engine.loadSceneData(bundle(scripted),error),error);
 check(engine.prepareScene(prepared,320,180,.5,error),error);
 check(prepared.layers[0].x==2&&prepared.layers[0].y==2,"checkbox defaults to a stable camera");
 check(engine.setSceneUserProperties({{"shake",true}},error),error);
 check(engine.prepareScene(prepared,320,180,.5,error),error);
 const auto expected=liveshell_camera_shake::offset({true,1,1,2},.5);
 check(std::abs(prepared.layers[0].x-(2-expected[0]))<1e-9&&
       std::abs(prepared.layers[0].y-(2-expected[1]))<1e-9,"checkbox enables timed camera shake");
 check(!engine.setSceneUserProperties({{"shake",std::string("true")}},error),"non-boolean checkbox rejected");
 check(engine.setSceneUserProperties({{"shake",false}},error),error);
 check(engine.prepareScene(prepared,320,180,.5,error)&&prepared.layers[0].x==2,"checkbox restores the stable camera");
 check(!engine.loadSceneData(bundle(changed(scripted,R"("version":163)",R"("version":162)")),error),
       "older schema rejects camera shake");
 check(!engine.loadSceneData(bundle(changed(scripted,R"("type":"bool")",R"("type":"slider")")),error),
       "bound camera shake requires a checkbox");
 const auto callback=changed(scripted,R"("modules":[],"bindings":[])",
     R"("modules":[{"name":"shake.js","source":"export function update(value){thisScene.camerashake=true;)"
     R"(thisScene.camerashakeamplitude=2;thisScene.camerashakeroughness=0;thisScene.camerashakespeed=3;return value;}"}],)"
     R"("bindings":[{"owner":"layer","node":0,"property":"visible","module":"shake.js","overrides":{}}])");
 check(engine.loadSceneData(bundle(callback),error),error);
 check(engine.prepareScene(prepared,320,180,.5,error),error);
 const auto scriptedOffset=liveshell_camera_shake::offset({true,2,0,3},.5);
 check(std::abs(prepared.layers[0].x-(2-scriptedOffset[0]))<1e-9&&
       std::abs(prepared.layers[0].y-(2-scriptedOffset[1]))<1e-9,"SceneScript can adjust camera shake controls");
}
int main(){
 liveshell_content::Engine engine;std::string error;Frame frame{};
 check(engine.load(bundle(manifest()),error),error);check(engine.render(frame.data(),0,error),error);
 check(frame[at(60,90)+2]==255&&frame[at(110,60)]==0,"indexed triangle silhouette and asset246");
 check(engine.render(frame.data(),.5,error),error);check(frame[at(140,90)+2]==255&&frame[at(60,90)+2]==0,"bone deformation moves the triangle");
 check(engine.render(frame.data(),1,error),error);check(frame[at(220,90)]==255&&frame[at(220,90)+2]==0,"texture clock advances independently of single clip");
 for(const auto& invalid:{changed(manifest(),"\"indices\":[0,1,2]","\"indices\":[0,1,9]"),changed(manifest(),"\"parent\":-1,\"bind\"","\"parent\":0,\"bind\""),changed(manifest(),"\"samples\":[[1,2,0,1,1],[5,2,0,1,1]]","\"samples\":[[1,2,0,1,1]]"),changed(manifest(),"\"clip\":0","\"clip\":1"),changed(manifest(),"\"version\":5","\"version\":4")}){
  check(!engine.load(bundle(invalid),error),"invalid puppet candidate rejects");check(engine.render(frame.data(),1,error),error);check(frame[at(220,90)]==255,"failed candidate preserves old rig");
 }
 auto mask=changed(manifest(),"\"blend\":\"source-over\"","\"blend\":\"source-in\"");
 check(engine.load(bundle(mask),error),error);check(engine.render(frame.data(),0,error),error);
 check(frame[at(60,90)+2]==255&&frame[at(110,60)+3]==0,"mesh whole-layer alpha mask clears outside coverage");
 const auto camera=changed(manifest(),"\"scene\":{","\"scene\":{\"camera\":{\"eye\":[1,0,0],\"center\":[1,0,-1],\"up\":[0,1,0]},");
 check(engine.load(bundle(camera),error),error);check(engine.render(frame.data(),0,error),error);
 check(frame[at(20,90)+2]==255&&frame[at(60,90)+2]==0,"orthographic camera shifts indexed geometry");

 const auto withDataAsset=changed(manifest(2), R"(],"scene":{)",
     R"(,{"name":"ripple-normal","offset":32,"length":16,"width":2,"height":2,"role":"data"}],"scene":{)");
 const auto withRipple=changed(withDataAsset, R"("puppet":0,)",
     R"("puppet":0,"effects":[{"type":"waterripple","reverseScroll":false,"specular":false,"perspective":false,)"
     R"("animationSpeed":0.11,"scale":1,"scrollSpeed":0,"direction":0,"ratio":1,"strength":0.07,)"
     R"("specularPower":1,"specularStrength":1,"specularColor":[1,1,1],"points":[[0,0],[1,0],[1,1],[0,1]],)"
     R"("flow":2,"mask":-1,"maskUvScale":[1,1]}],)");
 const auto rippleScene=changed(withRipple, R"("version":5)", R"("version":161)");
 check(engine.load(bundle(rippleScene,true),error),error);
 check(engine.render(frame.data(),.5,error),error);
 check(frame[at(140,90)+2]==255&&frame[at(60,90)+2]==0,"puppet with ripple still draws the moving triangle");
 const auto olderRipple=changed(rippleScene, R"("version":161)", R"("version":160)");
 check(!engine.load(bundle(olderRipple,true),error)&&error.find("schema 161")!=std::string::npos,
     "the puppet and Water Ripple combination requires schema 161");
 const auto wrongMap=changed(rippleScene, R"("flow":2)", R"("flow":1)");
 check(!engine.load(bundle(wrongMap,true),error),"puppet Water Ripple still requires a data map");
 cameraShake();
 std::puts("Native puppet geometry, clips, 247-image pool, masks and recovery checks passed.");
}
