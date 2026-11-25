// Host-only scene-data ownership, script isolation and preparation integration.
#include "../src/liveshell_content.hpp"
#include "../src/liveshell_layers.hpp"
#include "fixtures/quadrants_jpeg.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <iterator>
#include <limits>
#include <string>
#include <vector>
#include <unistd.h>
static void check(bool ok,const std::string&message){if(!ok){std::fprintf(stderr,"FAIL: %s\n",message.c_str());std::exit(1);}}
static std::string quote(const std::string&text){std::string out="\"";for(char c:text){if(c=='\\'||c=='"')out+='\\';out+=c;}return out+'"';}
static std::string changed(std::string text,const std::string&before,const std::string&after){auto at=text.find(before);check(at!=std::string::npos,"fixture replacement");text.replace(at,before.size(),after);return text;}
struct Bundle {
 std::string path;
 Bundle(const std::string&json,const std::vector<uint8_t>&pixels){
  char name[]="/tmp/liveshell-scene-data-XXXXXX";int fd=mkstemp(name);check(fd>=0,"temporary bundle");path=name;
  FILE*f=fdopen(fd,"wb");check(f!=nullptr,"bundle stream");
  std::fwrite("LSWALL01",1,8,f);uint32_t n=uint32_t(json.size());for(int i=0;i<4;i++)std::fputc((n>>(8*i))&255,f);
  check(std::fwrite(json.data(),1,json.size(),f)==json.size(),"bundle JSON write");
  if(!pixels.empty())check(std::fwrite(pixels.data(),1,pixels.size(),f)==pixels.size(),"bundle pixel write");check(std::fclose(f)==0,"bundle close");
 }
 ~Bundle(){std::remove(path.c_str());}
};
static std::string manifest(const std::string&source){
 return std::string(R"({"version":8,"type":"scene","title":"Scene data","width":320,"height":180,"assets":[{"name":"color","offset":0,"length":1280000,"width":800,"height":400},{"name":"data","role":"data","offset":1280000,"length":1280000,"width":800,"height":400}],"scene":{"width":4,"height":4,"clearcolor":[0,0,0,1],"nodes":[{"id":100,"parent":-1,"x":1,"y":2}],"layers":[{"asset":0,"node":0,"width":1,"height":1,"blend":"source-over","frames":[{"asset":0,"duration":0.1},{"asset":1,"duration":0.3}],"effects":[{"type":"opacity","mask":1}]}],"scripting":{"objects":[{"node":0,"id":100,"name":"image","parent":-1,"origin":[1,2,0],"scale":[1,1,1],"angles":[0,0,0],"visible":true,"alpha":1,"color":[1,1,1],"size":[1,1],"nativeLayer":0}],"modules":[{"name":"check.js","source":)")+quote(source)+R"(}],"bindings":[{"node":0,"owner":"layer","property":"origin","module":"check.js","overrides":{}}],"users":[],"userProperties":{}}}})";
}
static std::string script(bool data){
 std::string code="let ticks=0;export function init(v){";
 for(const char*name:{"__ls_new","__ls_size","__ls_cmd","__ls_draw","__ls_pixels","__ls_put","__ls_asset","__ls_color"})
  code+="if(typeof "+std::string(name)+(data?"!=='undefined'":"!=='function'")+")throw Error('Canvas globals');";
 if(!data)code+="for(const n of ['color','data']){const s=__ls_size(__ls_asset(n));if(s[0]!==320||s[1]!==160)throw Error('CPU proxy dimensions');}";
 return code+"return v;}export function update(v){return new Vec3(++ticks,engine.runtime,0);}";
}
static void sceneVideo(){
 const std::vector<uint8_t> jpeg(std::begin(test_jpeg::quadrants_jpeg),std::end(test_jpeg::quadrants_jpeg));
 auto alternate=jpeg;
 // Change the luminance DC quantizer to make a second decodable image with different colors.
 const std::array<uint8_t,6> quantizer{0xff,0xdb,0x00,0x43,0x00,0x08};
 const auto table=std::search(alternate.begin(),alternate.end(),quantizer.begin(),quantizer.end());
 check(table!=alternate.end(),"video fixture has a luminance quantizer");
 table[5]=1;

 const std::size_t rasterBytes=test_jpeg::width*test_jpeg::height*4;
 const auto rasterLength=std::to_string(rasterBytes);
 const auto packetLength=std::to_string(jpeg.size());
 const auto videoOffset="\"offset\":"+rasterLength;
 const auto frames="\"frames\":["+packetLength+","+packetLength+"]";
 const auto json=std::string(R"({"version":153,"type":"scene","width":320,"height":180,
  "assets":[{"name":"movie","role":"scene-video","offset":0,"length":)")+rasterLength+R"(,"width":64,"height":48}],
  "scene":{"width":4,"height":4,"nodes":[],"layers":[{"asset":0,"x":2,"y":2,"width":4,"height":4,"blend":"source-over"}],
  "videos":[{"asset":0,"width":64,"height":48,"fps":2,)"+videoOffset+R"(,"length":)"+
  std::to_string(jpeg.size()+alternate.size())+","+frames+"}]}}";
 std::vector<uint8_t> payload(rasterBytes);
 for (std::size_t i=3;i<rasterBytes;i+=4) payload[i]=255;
 payload.insert(payload.end(),jpeg.begin(),jpeg.end());
 payload.insert(payload.end(),alternate.begin(),alternate.end());
 const Bundle good(json,payload);

 liveshell_content::Engine engine;
 std::string error;
 std::vector<std::size_t> updated;
 const auto expectUpdate=[&](double time,bool changedFrame){
  check(engine.updateSceneTextures(time,updated,error),"scene video updates: "+error);
  check(updated==(changedFrame?std::vector<std::size_t>{0}:std::vector<std::size_t>{}),"scene video reports changed asset IDs");
 };
 check(engine.loadSceneAssets(good.path,error),"loads scene video assets: "+error);
 const auto* canvas=engine.sceneAssets().at(0);
 check(canvas->pixels.size()==rasterBytes,"placeholder is a full sized RGBA canvas");
 expectUpdate(0,true);
 const auto first=canvas->pixels;
 check(!std::equal(first.begin(),first.end(),payload.begin()),"frame zero replaces the opaque placeholder");
 expectUpdate(.25,false);
 expectUpdate(.5,true);
 const auto second=canvas->pixels;
 check(second!=first,"advancing video changes scene pixels");
 expectUpdate(.75,false);
 expectUpdate(1,true);
 check(canvas->pixels==first&&engine.sceneAssets()[0]==canvas,"video loops in the original asset");
 expectUpdate(.5,true);
 check(canvas->pixels==second,"a backward seek selects the expected frame");
 expectUpdate(-1,true);
 check(canvas->pixels==first,"negative time selects frame zero");

 for(const auto& invalid:{
  changed(json,"\"version\":153","\"version\":152"),
  changed(json,"\"role\":\"scene-video\"","\"role\":\"data\""),
  changed(json,"\"asset\":0,\"width\":64","\"asset\":0,\"width\":32"),
  changed(json,videoOffset,"\"offset\":0"),
  changed(json,videoOffset,"\"offset\":"+std::to_string(payload.size())),
  changed(json,frames,"\"frames\":["+packetLength+",4]"),
  changed(json,"\"fps\":2","\"fps\":0")
 }){
  const Bundle bad(invalid,payload);
  check(!engine.loadSceneAssets(bad.path,error),"invalid scene video metadata is rejected");
  check(engine.sceneAssets()[0]==canvas&&canvas->pixels==first,"failed candidate preserves loaded video");
 }

 auto corrupt=payload;
 corrupt[rasterBytes+jpeg.size()]=0;
 const Bundle badFrame(json,corrupt);
 check(engine.loadSceneAssets(badFrame.path,error),"loads scene video with an unselected corrupt packet: "+error);
 expectUpdate(0,true);
 const auto* recovered=engine.sceneAssets().at(0);
 check(!engine.updateSceneTextures(.5,updated,error)&&updated.empty()&&recovered->pixels==first,
       "corrupt packet preserves the previous video frame");
 expectUpdate(1,false);

 check(engine.loadSceneData(good.path,error),"loads scene data with a video: "+error);
 check(engine.updateSceneTextures(.5,updated,error)&&updated==std::vector<std::size_t>{0}&&
       engine.sceneAssets()[0]->pixels==second,"scene data exposes decoded video pixels");

 check(engine.load(good.path,error),"loads CPU scene video: "+error);
 std::vector<uint8_t> frame(320*180*4);
 check(engine.render(frame.data(),0,error),"renders first video frame: "+error);
 const auto cpuFirst=frame;
 check(engine.render(frame.data(),.5,error)&&frame!=cpuFirst,"CPU scene renders the advanced video frame");
 check(engine.render(frame.data(),1,error)&&frame==cpuFirst,"CPU scene loops back to the first video frame");
}
static void sceneArtwork(){
 using namespace liveshell_scene_artwork;
 const std::string json=R"({"version":112,"type":"scene","width":320,"height":180,
  "assets":[{"name":"saved","offset":0,"length":4,"width":1,"height":1}],
  "scene":{"width":2,"height":2,"nodes":[],"layers":[
   {"asset":0,"x":0.5,"y":1,"width":1,"height":2,"blend":"source-over","mediaArtwork":"current"},
   {"asset":0,"x":1.5,"y":1,"width":1,"height":2,"blend":"source-over","effects":[
     {"type":"textureblend","texture":0,"textureUvScale":[1,1],"blendMode":0,"multiply":1,"mediaArtwork":"previous"}
   ]}
  ]}})";
 const Bundle bundle(json,{32,64,128,255});
 liveshell_content::Engine engine;
 liveshell_layers::PreparedScene frame;
 std::string error;
 check(engine.loadSceneData(bundle.path,error),error);
 const auto verify=[&](int current,int previous,std::size_t available){
  check(engine.prepareScene(frame,320,180,0,error),error);
  check(frame.layers[0].asset==current&&frame.layers[1].effects[0].flow==previous,"prepared artwork asset indices");
  check(count(frame.artwork)==available&&engine.sceneAssetCount()==1&&engine.sceneAssets().size()==1,
        "artwork attachments stay separate from the immutable asset table");
 };
 const Image first{1,1,{200,32,32,255}},second{2,1,{32,200,32,255,32,200,32,255}};
 verify(0,0,0);
 check(engine.setSceneArtwork(first,error),error);
 check(engine.setSceneArtwork(first,error),error);
 verify(1,0,1);
 check(!engine.setSceneArtwork(Image{1,1,{1,2,3}},error),"reject truncated artwork");
 verify(1,0,1);
 check(engine.setSceneArtwork(second,error),error);
 verify(1,2,2);
 check(frame.artwork[1]->pixels==first.pixels,"prior artwork is retained");
 check(engine.setSceneArtwork(std::nullopt,error),error);
 verify(0,0,0);
}
static void sceneLayerCapacity(){
 const auto makeManifest=[](int version,int layerCount){
  const int nodeCount=std::min(layerCount,512);
  std::string nodes,layers,objects;
  for(int i=0;i<layerCount;++i){
   if(i)layers+=',';
   const auto index=std::to_string(i%nodeCount);
   layers+=R"({"asset":0,"node":)"+index+R"(,"width":4,"height":4,"blend":"source-over"})";
   if(i>=nodeCount)continue;
   if(i){nodes+=',';objects+=',';}
   const auto id=std::to_string(1000+i);
   nodes+=R"({"id":)"+id+R"(,"parent":-1,"x":2,"y":2})";
   objects+=R"({"node":)"+index+R"(,"nativeLayer":)"+index+R"(,"id":)"+id+
    R"(,"name":"layer)"+index+R"(","parent":-1,"origin":[2,2,0],"scale":[1,1,1],"angles":[0,0,0],"visible":true,"alpha":1,"color":[1,1,1],"size":[4,4]})";
  }
  const auto script="export function init(v){if(!thisScene.sortLayer(thisScene.getLayer('layer"+
   std::to_string(nodeCount-1)+"'),0))throw Error('sort last layer');return v;}";
  return R"({"version":)"+std::to_string(version)+R"(,"type":"scene","width":320,"height":180,
   "assets":[{"name":"raster","offset":0,"length":4,"width":1,"height":1}],
   "scene":{"width":4,"height":4,"clearcolor":[0,0,0,1],"nodes":[)"+nodes+
   R"(],"layers":[)"+layers+R"(],"scripting":{"objects":[)"+objects+
   R"(],"modules":[{"name":"sort.js","source":)"+quote(script)+R"(}],
   "bindings":[{"node":0,"owner":"layer","property":"origin","module":"sort.js","overrides":{}}],
   "users":[],"userProperties":{}}}})";
 };
 liveshell_content::Engine engine;
 liveshell_layers::PreparedScene prepared;
 const std::vector<uint8_t> rgba{204,102,26,255};
 std::string error;
 for(const auto& limit:std::array<std::array<int,2>,4>{{{85,128},{86,256},{91,256},{92,512}}}){
  const int version=limit[0],layerCount=limit[1];
  const auto schema="schema "+std::to_string(version);
  const Bundle good(makeManifest(version,layerCount),rgba);
  check(engine.loadSceneData(good.path,error),schema+" accepts its layer limit: "+error);
  check(engine.sceneAssets().size()==1,schema+" retains the shared raster");
  const auto* asset=engine.sceneAssets()[0];
  const auto checkOrder=[&]{
   check(engine.prepareCurrentScene(prepared,320,180,0,error),schema+" prepares ordered layers: "+error);
   check(prepared.layers.size()==std::size_t(layerCount)&&prepared.layers[0].node==layerCount-1,
         schema+" preserves the last layer index at the front of the draw order");
   for(int i=1;i<layerCount;++i)
    check(prepared.layers[i].node==i-1,schema+" keeps remaining layers in order");
  };
  checkOrder();
  const Bundle oversized(makeManifest(version,layerCount+1),rgba);
  check(!engine.loadSceneData(oversized.path,error)&&error.find("Scene layer limit")!=std::string::npos,
        schema+" rejects a bundle above its layer limit");
  check(engine.sceneAssets().size()==1&&engine.sceneAssets()[0]==asset,schema+" preserves the previous asset");
  checkOrder();
 }
}
static void fullscreenComposition(){
 const std::string json=R"({"version":131,"type":"scene","width":320,"height":180,
  "assets":[{"name":"raster","offset":0,"length":4,"width":1,"height":1}],
  "scene":{"width":8,"height":4,"clearcolor":[0.25,0,0,1],
   "camera":{"eye":[3,1,1],"center":[3,1,0],"up":[1,0,0]},
   "parallax":{"amount":0.25,"delay":0,"influence":1},
   "nodes":[{"parent":-1},{"parent":-1,"x":4,"y":2,"scaleX":2,"parallaxDepth":[1,1]}],
   "layers":[{"source":"composition","fullscreenComposition":true,"node":1,"width":8,"height":4,"blend":"lighter"}]}})";
 const std::vector<uint8_t> rgba{255,255,255,255};
 const Bundle fullscreen(json,rgba);
 const Bundle ordinary(changed(json,"\"fullscreenComposition\":true,",""),rgba);
 const Bundle hidden(changed(json,"\"x\":4","\"visible\":false,\"x\":4"),rgba);
 liveshell_content::Engine engine;
 liveshell_layers::PreparedScene prepared;
 std::string error;
 const auto prepare=[&](const Bundle& bundle){
  check(engine.loadSceneData(bundle.path,error),error);
  check(engine.setScenePointer(1,0),"fullscreen composition pointer input");
  check(engine.prepareScene(prepared,320,180,1,error),error);
  check(prepared.layers.size()==1,"one prepared composition layer");
 };
 prepare(fullscreen);
 const auto& pinned=prepared.layers[0];
 check(liveshell_layers::compositionLayer(pinned)&&pinned.visible&&!pinned.fullscreenComposition&&
       pinned.x==4&&pinned.y==2&&pinned.width==8&&pinned.height==4&&
       pinned.scaleX==1&&pinned.scaleY==1&&pinned.angle==0,
       "fullscreen capture covers the viewport despite node scale, camera roll and parallax");
 prepare(ordinary);
 const auto& projected=prepared.layers[0];
 check(projected.visible&&std::abs(projected.x)<1e-9&&std::abs(projected.y-1.5)<1e-9&&
       projected.scaleX==2&&projected.angle==90,
       "ordinary composition retains node scale and camera projection");
 prepare(hidden);
 check(!prepared.layers[0].visible,"fullscreen capture preserves node visibility");

 std::vector<uint8_t> pixels(320*180*4);
 const auto render=[&](const Bundle& bundle){
  check(engine.load(bundle.path,error),error);
  check(engine.setScenePointer(1,0),"software composition pointer input");
  check(engine.render(pixels.data(),1,error),error);
  return pixels[(90*320+319)*4];
 };
 check(render(fullscreen)==128&&render(ordinary)==64&&render(hidden)==64,
       "fullscreen capture composites at the viewport edge while projected and hidden captures leave it untouched");

 const auto reject=[&](const std::string& invalid,const std::string& expected){
  const Bundle bad(invalid,rgba);
  const bool loaded=engine.loadSceneData(bad.path,error);
  check(!loaded&&error.find(expected)!=std::string::npos,"expected "+expected+", received: "+error);
 };
 reject(changed(json,"\"version\":131","\"version\":130"),"Fullscreen composition requires schema 131");
 reject(changed(json,"\"source\":\"composition\"","\"asset\":0"),"Fullscreen composition requires schema 131");
 reject(changed(json,"\"fullscreenComposition\":true","\"fullscreenComposition\":false"),
        "Fullscreen composition requires schema 131");
 reject(changed(json,"\"node\":1,\"width\":8","\"node\":1,\"width\":7"),"scene-sized root capture");
 reject(changed(json,"\"parent\":-1,\"x\":4","\"parent\":0,\"x\":4"),"scene-sized root capture");
}
static void layerColorBlend(){
 const std::string json=R"({"version":46,"type":"scene","width":320,"height":180,
  "assets":[{"name":"raster","offset":0,"length":4,"width":1,"height":1}],
  "scene":{"width":4,"height":4,"clearcolor":[0.2,0.6,0.8,1],"nodes":[],"layers":[
  {"asset":0,"x":2,"y":2,"width":4,"height":4,"alpha":0.5,"blend":"source-over","colorBlendMode":11}]}})";
 const std::vector<uint8_t> rgba{204,102,26,255};
 const Bundle good(json,rgba);
 liveshell_content::Engine engine;
 std::string error;
 check(engine.load(good.path,error),error);
 liveshell_layers::PreparedScene prepared;
 check(engine.prepareCurrentScene(prepared,320,180,0,error)&&prepared.layers[0].colorBlendMode==11,
       "manifest color blend reaches prepared layer");
 std::vector<uint8_t> pixels(320*180*4);
 check(engine.render(pixels.data(),0,error),error);
 check(pixels[0]==66&&pixels[1]==143&&pixels[2]==184&&pixels[3]==255,"terminal Overlay pixel");
 for(const auto& invalid:{changed(json,"\"version\":46","\"version\":45"),
                         changed(json,"\"colorBlendMode\":11","\"colorBlendMode\":11.5"),
                         changed(json,"\"colorBlendMode\":11","\"colorBlendMode\":33"),
                         changed(json,"\"blend\":\"source-over\"","\"blend\":\"lighter\""),
                         changed(json,"\"name\":\"raster\"","\"name\":\"raster\",\"role\":\"data\"")}){
  const Bundle bad(invalid,rgba);
  check(!engine.load(bad.path,error)&&error.find("Layer color blend mode")!=std::string::npos,
        "malformed layer color blend rejected: "+error);
 }
}
static std::vector<uint8_t> solidQoi(unsigned width,unsigned height,const std::array<uint8_t,4>&color){
 std::vector<uint8_t> bytes{'q','o','i','f'};
 for(unsigned dimension:{width,height})for(int shift:{24,16,8,0})bytes.push_back(uint8_t(dimension>>shift));
 bytes.insert(bytes.end(),{4,0,0xff});
 bytes.insert(bytes.end(),color.begin(),color.end());
 unsigned count=width*height-1;
 while(count){const unsigned run=std::min(count,62u);bytes.push_back(uint8_t(0xc0+run-1));count-=run;}
 bytes.insert(bytes.end(),{0,0,0,0,0,0,0,1});
 return bytes;
}
static void packedRasters(){
 constexpr unsigned width=400,height=200;
 const std::array<uint8_t,4> color{27,120,222,255},mask{255,12,90,0};
 const auto packedVersion=std::to_string(liveshell_content::qoiRasterManifestVersion);
 const auto previousVersion=std::to_string(liveshell_content::qoiRasterManifestVersion-1);
 const auto asset=[](const std::string&name,size_t offset,size_t length,unsigned w,unsigned h,const char*fields){
  return "{\"name\":"+quote(name)+",\"offset\":"+std::to_string(offset)+",\"length\":"+std::to_string(length)+
   ",\"width\":"+std::to_string(w)+",\"height\":"+std::to_string(h)+fields+"}";
 };
 const auto manifest=[](const std::string&version,const std::string&assets){
  return "{\"version\":"+version+R"(,"type":"scene","title":"Packed rasters","warnings":[],"width":320,"height":180,"assets":[)"+
   assets+R"(],"scene":{"width":4,"height":4,"clearcolor":[0,0,0,1],"nodes":[],"layers":[
   {"asset":0,"x":2,"y":2,"width":4,"height":4,"blend":"source-over","effects":[{"type":"opacity","mask":1}]}]}})";
 };
 std::vector<uint8_t> raw;
 raw.reserve(width*height*4+4);
 for(unsigned i=0;i<width*height;++i)raw.insert(raw.end(),color.begin(),color.end());
 raw.insert(raw.end(),mask.begin(),mask.end());
 auto qoi=solidQoi(width,height,color);
 const size_t packedLength=qoi.size();
 qoi.insert(qoi.end(),mask.begin(),mask.end());
 const auto packedAssets=[&](size_t length,size_t maskOffset,const char*encoding){
  return asset("image",0,length,width,height,encoding)+","+asset("mask",maskOffset,4,1,1,",\"role\":\"data\"");
 };
 const char* qoiField=",\"encoding\":\"qoi\"";
 const Bundle rawBundle(manifest(previousVersion,packedAssets(width*height*4,width*height*4,"")),raw);
 const Bundle packedBundle(manifest(packedVersion,packedAssets(packedLength,packedLength,qoiField)),qoi);
 liveshell_content::Engine engine;
 std::string error;
 check(engine.loadSceneAssets(rawBundle.path,error),error);
 check(engine.sceneAssets().size()==2&&engine.sceneAssets()[0]->pixels.size()==width*height*4,"raw assets retain original raster extent");
 const auto rawPixels=engine.sceneAssets()[0]->pixels;
 check(engine.loadSceneAssets(packedBundle.path,error),error);
 const auto* loaded=engine.sceneAssets()[0];
 check(loaded->width==int(width)&&loaded->height==int(height)&&loaded->pixels==rawPixels,"packed asset retains exact RGBA8");
 check(engine.sceneAssets()[1]->pixels==std::vector<uint8_t>(mask.begin(),mask.end()),"mixed bundle retains unencoded data asset");
 const auto reject=[&](const std::string&json,const std::vector<uint8_t>&bytes,const std::string&message){
  const Bundle invalid(json,bytes);
  check(!engine.loadSceneAssets(invalid.path,error)&&error.find(message)!=std::string::npos,"reject packed asset: "+error);
  check(engine.sceneAssets()[0]==loaded,"invalid packed bundle preserves loaded assets");
 };
 reject(manifest(previousVersion,packedAssets(packedLength,packedLength,qoiField)),qoi,"encoding");
 reject(manifest(packedVersion,packedAssets(packedLength,packedLength,",\"encoding\":\"png\"")),qoi,"encoding");
 reject(manifest(packedVersion,packedAssets(width*height*4,packedLength,qoiField)),qoi,"bounds");
 reject(manifest(packedVersion,packedAssets(packedLength-1,packedLength,qoiField)),qoi,"Invalid QOI");
 reject(manifest(packedVersion,packedAssets(packedLength,packedLength-1,qoiField)),qoi,"Overlapping");
 auto malformed=qoi;
 malformed[0]='x';
 reject(manifest(packedVersion,packedAssets(packedLength,packedLength,qoiField)),malformed,"Invalid QOI");
 std::vector<uint8_t> rawFrame(320*180*4),packedFrame(rawFrame.size());
 check(engine.load(rawBundle.path,error)&&engine.render(rawFrame.data(),0,error),error);
 check(engine.load(packedBundle.path,error)&&engine.render(packedFrame.data(),0,error),error);
 check(rawFrame==packedFrame&&std::equal(color.begin(),color.end(),packedFrame.begin()),"packed and raw frames match expected pixels");

 auto overBudget=solidQoi(2048,2048,color);
 const auto chunk=overBudget;
 overBudget.insert(overBudget.end(),chunk.begin(),chunk.end());
 overBudget.insert(overBudget.end(),mask.begin(),mask.end());
 const Bundle tooManyPixels(manifest(packedVersion,asset("image",0,chunk.size(),2048,2048,qoiField)+","+
  asset("mask",chunk.size(),chunk.size(),2048,2048,qoiField)+","+asset("extra",2*chunk.size(),4,1,1,"")),overBudget);
 check(!engine.load(tooManyPixels.path,error)&&error.find("decoded raster budget")!=std::string::npos,
  "decoded budget applies even to CPU proxies: "+error);
}
static void sourceShaderProgramCapacity(){
 static_assert(liveshell_source_shader::maxPrograms==64);
 const auto manifest=[](int version,int count){
  const std::string program=R"({"vertex":"#version 330 core\nvoid main(){}","fragment":"#version 330 core\nvoid main(){}","uniforms":[],"textures":[]})";
  std::string programs;
  for(int i=0;i<count;++i){
   if(i>0)programs+=',';
   programs+=program;
  }
  return "{\"version\":"+std::to_string(version)+R"(,"type":"scene","width":320,"height":180,
   "assets":[{"name":"color","offset":0,"length":4,"width":1,"height":1}],
   "shaders":[)"+programs+R"(],"scene":{"width":4,"height":4,"clearcolor":[0,0,0,1],"nodes":[],
   "layers":[{"asset":0,"x":2,"y":2,"width":4,"height":4,"blend":"source-over",
   "effects":[{"type":"sourceshader","program":)"+std::to_string(count-1)+R"(}]}]}})";
 };
 const std::vector<uint8_t> pixels{255,0,0,255};
 liveshell_content::Engine engine;
 liveshell_layers::PreparedScene prepared;
 std::string error;
 for(const auto& [version,limit]:std::array<std::pair<int,int>,5>{{{32,24},{90,24},{91,32},{125,32},{126,64}}}){
  const Bundle atLimit(manifest(version,limit),pixels);
  check(engine.loadSceneAssets(atLimit.path,error),error);
  check(engine.scenePrograms().size()==size_t(limit),"asset loader retains the full shader program table");
  check(engine.loadSceneData(atLimit.path,error),error);
  check(engine.prepareScene(prepared,320,180,0,error),error);
  check(prepared.layers.size()==1&&prepared.layers[0].effects.size()==1&&
   prepared.layers[0].effects[0].shaderProgram==limit-1,"prepared scene selects the highest allowed shader program");
  const Bundle overLimit(manifest(version,limit+1),pixels);
  check(!engine.loadSceneAssets(overLimit.path,error)&&!error.empty(),"asset loader rejects shader program table over schema limit");
  check(!engine.loadSceneData(overLimit.path,error)&&!error.empty(),"scene loader rejects shader program table over schema limit");
  check(engine.scenePrograms().size()==size_t(limit),"oversized shader program table preserves installed programs");
 }
}
static void sourceShaderPrograms(){
 using liveshell_source_shader::Type;
 using liveshell_layers::PreparedScene;
 const std::string uniform=R"({"name":"gain","type":"vec2","value":[0.25,0.75]})";
 const std::string texture=R"({"slot":1,"asset":1,"repeat":true,"uvScale":[0.5,1]})";
 const std::string effect=R"({"type":"sourceshader","program":0})";
 const std::string program=R"({"vertex":"#version 330 core\nvoid main(){}","fragment":"#version 330 core\nvoid main(){}","uniforms":[)"+
  uniform+R"(],"textures":[)"+texture+"]}";
 const std::string table="\"shaders\":["+program+"]";
 const std::string json=R"({"version":32,"type":"scene","width":320,"height":180,
  "assets":[{"name":"color","offset":0,"length":4,"width":1,"height":1},
  {"name":"map","role":"data","offset":4,"length":4,"width":1,"height":1}],)"+table+R"(,
  "scene":{"width":4,"height":4,"clearcolor":[0,0,0,1],"nodes":[],
  "layers":[{"asset":0,"x":2,"y":2,"width":4,"height":4,"blend":"source-over","effects":[)"+effect+R"(]}]}})";
 const std::vector<uint8_t> pixels{255,0,0,255,9,3,8,0};
 const Bundle bundle(json,pixels);
 liveshell_content::Engine engine;
 std::string error;
 check(engine.scenePrograms().empty(),"empty engine shader table");
 check(engine.loadSceneAssets(bundle.path,error),error);
 const auto& programs=engine.scenePrograms();
 check(programs.size()==1&&!programs[0].sceneInputs&&programs[0].vertex=="#version 330 core\nvoid main(){}"&&
  programs[0].fragment==programs[0].vertex,"stored shader stage bytes");
 const auto& storedUniform=programs[0].uniforms[0];
 const auto& storedTexture=programs[0].textures[0];
 check(storedUniform.name=="gain"&&storedUniform.type==Type::Vec2&&storedUniform.value[0]==.25&&
  storedUniform.value[1]==.75,"stored static typed uniform");
 check(storedTexture.slot==1&&storedTexture.asset==1&&storedTexture.repeat&&
  storedTexture.uvScale==std::array<double,2>{.5,1},"stored auxiliary texture binding");
 const auto* storedPrograms=programs.data();
 for(const auto& invalid:{
  changed(json,"\"version\":32","\"version\":31"),
  changed(json,table,"\"shaders\":{}"),
  changed(json,"#version 330 core\\nvoid main(){}","#version 330 core\\n\\u0000void main(){}"),
  changed(json,"#version 330 core\\n","#version 100\\n"),
  changed(json,"0.25,0.75","\"0.25\",0.75"),
  changed(json,"0.25,0.75","0.25"),
  changed(json,"\"name\":\"gain\"","\"name\":\"g_Time\""),
  changed(json,uniform,uniform+","+uniform),
  changed(json,texture,texture+","+texture),
  changed(json,"\"asset\":1","\"asset\":2"),
  changed(json,"\"repeat\":true","\"repeat\":1"),
  changed(json,"\"uvScale\":[0.5,1]","\"uvScale\":[0,1]"),
  changed(json,"\"textures\":[","\"extra\":0,\"textures\":[")}){
  const Bundle bad(invalid,pixels);
  check(!engine.loadSceneAssets(bad.path,error)&&!error.empty(),"asset-only shader table validation");
  check(engine.scenePrograms().data()==storedPrograms,"rejected shader table preserves installed programs");
 }
 check(engine.loadSceneData(bundle.path,error),error);
 PreparedScene prepared;
 check(engine.prepareScene(prepared,320,180,0,error)&&prepared.layers[0].effects[0].shaderProgram==0,
  "data mode retains shader effect in prepared scene");
 for(const auto& invalid:{
  changed(json,table,"\"shaders\":[]"),
  changed(json,"\"program\":0","\"program\":\"0\""),
  changed(json,"\"program\":0","\"program\":0.25"),
  changed(json,"\"program\":0","\"program\":1"),
  changed(json,"\"program\":0","\"program\":0,\"amount\":1"),
  changed(json,"\"type\":\"sourceshader\"","\"type\":[\"sourceshader\"]")}){
  const Bundle bad(invalid,pixels);
  check(!engine.loadSceneData(bad.path,error)&&!error.empty(),"shader effect schema and program index validation");
 }
 check(engine.load(bundle.path,error)&&engine.scenePrograms().size()==1,error);
 check(engine.prepareCurrentScene(prepared,320,180,0,error)&&prepared.layers[0].effects[0].shaderProgram==0,
  "normal scene retains shader effect for GPU playback");
 std::vector<uint8_t> frame(320*180*4),baseFrame(frame.size());
 check(engine.render(frame.data(),0,error),error);
 const Bundle base(changed(json,effect,""),pixels);
 check(engine.load(base.path,error)&&engine.render(baseFrame.data(),0,error)&&frame==baseFrame,
  "normal render preserves the base raster when source shaders are skipped");
 engine.clear();
 check(engine.scenePrograms().empty(),"clear drops borrowed shader table");

 const auto flagged=changed(changed(json,"\"version\":32","\"version\":65"),
                            "\"textures\":[","\"sceneInputs\":true,\"textures\":[");
 const auto inverseMvp=changed(changed(json,"\"version\":32","\"version\":143"),
                               "\"textures\":[","\"inverseMvp\":true,\"textures\":[");
 const Bundle inverseMvpBundle(inverseMvp,pixels);
 check(engine.loadSceneData(inverseMvpBundle.path,error)&&engine.scenePrograms()[0].inverseMvp,
       "schema 143 retains the inverse MVP engine input: "+error);
 for(const auto& invalid:{changed(inverseMvp,"\"version\":143","\"version\":142"),
                          changed(inverseMvp,"\"inverseMvp\":true","\"inverseMvp\":1"),
                          changed(inverseMvp,"\"gain\"","\"g_ModelViewProjectionMatrixInverse\"")}){
  const Bundle bad(invalid,pixels);
  check(!engine.loadSceneAssets(bad.path,error)&&!error.empty(),"inverse MVP schema and engine input validation");
 }
 engine.clear();
 const Bundle shaderInputBundle(flagged,pixels);
 check(!engine.setSceneShaderPointer(.5,.5,false),"unloaded engine rejects shader pointer");
 check(engine.loadSceneAssets(shaderInputBundle.path,error)&&engine.scenePrograms()[0].sceneInputs,error);
 check(!engine.setSceneShaderPointer(.5,.5,false),"asset-only engine rejects shader pointer");
 for(const auto& invalid:{changed(flagged,"\"version\":65","\"version\":64"),
                          changed(flagged,"\"sceneInputs\":true","\"sceneInputs\":false"),
                          changed(flagged,"\"sceneInputs\":true","\"sceneInputs\":1"),
                          changed(flagged,"\"sceneInputs\":true","\"sceneInputs\":null")}){
  const Bundle bad(invalid,pixels);
  check(!engine.loadSceneAssets(bad.path,error)&&!error.empty(),"shader input flag schema/type validation");
 }
 for(const char* name:{"g_Frametime","g_PointerPosition","g_PointerPositionLast","g_PointerState",
                       "g_EffectTextureProjectionMatrixInverse"}){
  const Bundle bad(changed(flagged,"\"gain\"",quote(name)),pixels);
  check(!engine.loadSceneAssets(bad.path,error)&&!error.empty(),"engine shader input cannot be custom uniform");
 }
 const Bundle legacyNamedInput(changed(json,"\"gain\"","\"g_Frametime\""),pixels);
 check(engine.loadSceneAssets(legacyNamedInput.path,error)&&!engine.scenePrograms()[0].sceneInputs,
       "legacy shader metadata can retain an authored custom uniform");
 check(engine.loadSceneData(shaderInputBundle.path,error),error);
 check(engine.prepareScene(prepared,320,180,0,error)&&!prepared.shaderPointer,"scene starts without an input sample");
 check(engine.setSceneShaderPointer(.4,.3,true)&&engine.setSceneShaderPointer(.2,.7,false),
       "ordinary scene accepts latest pointer position and release");
 check(!engine.setSceneShaderPointer(std::numeric_limits<double>::quiet_NaN(),0,true)&&
       !engine.setSceneShaderPointer(0,1.1,true)&&!engine.setScenePointer(0,0),
       "shader pointer rejects invalid coordinates and ordinary scene retains parallax API behavior");
 check(engine.prepareScene(prepared,320,180,1,error)&&prepared.shaderPointer&&
       prepared.shaderPointer->position==std::array<double,2>{.2,.7}&&!prepared.shaderPointer->pressed,
       "prepared frame publishes the last valid pointer sample");
 check(engine.prepareScene(prepared,320,180,2,error)&&prepared.shaderPointer&&
       prepared.shaderPointer->position==std::array<double,2>{.2,.7}&&!prepared.shaderPointer->pressed,
       "prepared frames retain pointer state until updated");
 const Bundle withParallax(changed(flagged,"\"nodes\":[],",
  "\"parallax\":{\"amount\":1,\"delay\":0,\"influence\":1},\"nodes\":[],"),pixels);
 check(engine.load(withParallax.path,error),error);
 check(engine.prepareCurrentScene(prepared,320,180,0,error)&&!prepared.shaderPointer,"successful reload resets pointer");
 check(engine.setSceneShaderPointer(0,1,true)&&engine.setScenePointer(1,0)&&engine.evaluateScene(1,error)&&
       engine.prepareCurrentScene(prepared,320,180,1,error)&&prepared.shaderPointer&&
       prepared.shaderPointer->position==std::array<double,2>{0,1}&&prepared.shaderPointer->pressed,
       "shader pointer remains independent of parallax in normal scene mode");
}
static void sourceShaderCaptureCapacity(){
 using namespace liveshell_source_shader;
 const auto manifest=[](int version,int graphCount,int producer,int input){
  const std::string graph=R"({"targets":[],"passes":[{"program":0,"target":-1,"inputs":[{"slot":0,"source":)"+
      std::to_string(firstCapture-input)+R"(}]}]})";
  std::string graphs;
  for(int i=0;i<graphCount;++i){
   if(i>0)graphs+=',';
   graphs+=graph;
  }
  return "{\"version\":"+std::to_string(version)+R"(,"type":"scene","width":320,"height":180,
   "assets":[{"name":"layer","offset":0,"length":4,"width":1,"height":1}],
   "shaders":[{"vertex":"#version 330 core\nvoid main(){}","fragment":"#version 330 core\nvoid main(){}",
      "uniforms":[],"textures":[],"inputs":[0]}],
   "shaderGraphs":[)"+graphs+R"(],"scene":{"width":4,"height":4,"clearcolor":[0,0,0,1],"nodes":[],"layers":[
   {"source":"composition","x":2,"y":2,"width":4,"height":4,"blend":"source-over","shaderCapture":)"+
   std::to_string(producer)+R"(,"captureWhenHidden":true},
   {"asset":0,"x":2,"y":2,"width":4,"height":4,"blend":"source-over","effects":[{"type":"shadergraph","program":)"+
   std::to_string(graphCount-1)+R"(}]}]}})";
 };
 const std::vector<uint8_t> pixels{31,127,239,255};
 liveshell_content::Engine engine;
 liveshell_layers::PreparedScene prepared;
 std::string error;
 for(const int version : {117,118}){
  const int graphLimit=version==117?legacyMaxGraphs:maxGraphs;
  const int captureLimit=version==117?legacyMaxCaptures:maxCaptures;
  const Bundle maximum(manifest(version,graphLimit,captureLimit-1,captureLimit-1),pixels);
  check(engine.loadSceneAssets(maximum.path,error)&&engine.sceneShaderGraphs().size()==std::size_t(graphLimit),error);
  check(engine.loadSceneData(maximum.path,error)&&engine.prepareScene(prepared,320,180,0,error),error);
  check(prepared.layers[0].shaderCapture==captureLimit-1&&prepared.layers[0].captureWhenHidden&&
        prepared.layers[1].effects[0].shaderProgram==graphLimit-1,"highest capture and graph reach preparation");
  const Bundle graphOverflow(manifest(version,graphLimit+1,0,0),pixels);
  const Bundle inputOverflow(manifest(version,1,0,captureLimit),pixels);
  const Bundle producerOverflow(manifest(version,1,captureLimit,0),pixels);
  check(!engine.loadSceneAssets(graphOverflow.path,error),"graph table capacity follows schema");
  check(!engine.loadSceneAssets(inputOverflow.path,error),"graph capture input capacity follows schema");
  check(!engine.loadSceneData(producerOverflow.path,error),"capture producer capacity follows schema");
  check(engine.sceneShaderGraphs().size()==std::size_t(graphLimit),"failed loads preserve graph table");
 }
 const std::string capture=R"(,"copyBackground":true,"shaderCapture":63)";
 const std::string raster=R"({"version":118,"type":"scene","width":320,"height":180,
  "assets":[{"name":"layer","offset":0,"length":4,"width":1,"height":1}],
  "scene":{"width":4,"height":4,"clearcolor":[0,0,0,0],"nodes":[],"layers":[
  {"asset":0,"x":2,"y":2,"width":4,"height":4,"blend":"source-over"},
  {"asset":0,"x":2,"y":2,"width":4,"height":4,"blend":"source-over")"+capture+"}]}}";
 const std::vector<uint8_t> translucent{31,127,239,128};
 const Bundle named(raster,translucent), ordinary(changed(raster,capture,""),translucent);
 std::vector<uint8_t> namedFrame(320*180*4), ordinaryFrame(namedFrame.size());
 check(engine.load(named.path,error)&&engine.render(namedFrame.data(),0,error),error);
 check(engine.load(ordinary.path,error)&&engine.render(ordinaryFrame.data(),0,error),error);
 check(namedFrame==ordinaryFrame,"a named capture without effects retains ordinary CPU blending");
}
static void sourceShaderGraphs(){
 using namespace liveshell_source_shader;
 const std::string texture=R"({"slot":0,"asset":0,"repeat":false,"uvScale":[1,1]})";
 const std::string stages=R"({"vertex":"#version 330 core\nvoid main(){}","fragment":"#version 330 core\nvoid main(){}","uniforms":[],)";
 const std::string programs="["+stages+R"("inputs":[1],"textures":[)"+texture+"]},"+
  stages+R"("inputs":[0,2],"textures":[]})"+"]";
 const std::string first=R"({"program":0,"target":0,"inputs":[{"slot":1,"source":-1}]})";
 const std::string final=R"({"program":1,"target":-1,"inputs":[{"slot":0,"source":-1},{"slot":2,"source":0}]})";
 const std::string graph=R"({"targets":[2],"passes":[)"+first+","+final+"]}";
 const std::string effect=R"({"type":"shadergraph","program":0})";
 const std::string json=R"({"version":33,"type":"scene","width":320,"height":180,
  "assets":[{"name":"layer","offset":0,"length":4,"width":1,"height":1}],
  "shaders":)"+programs+R"(,"shaderGraphs":[)"+graph+R"(],
  "scene":{"width":4,"height":4,"clearcolor":[0,0,0,1],"nodes":[],
  "layers":[{"asset":0,"x":2,"y":2,"width":4,"height":4,"blend":"source-over","effects":[)"+effect+R"(]}]}})";
 const std::vector<uint8_t> pixels{31,127,239,255};
 const Bundle bundle(json,pixels);
 liveshell_content::Engine engine;
 std::string error;
 check(engine.sceneShaderGraphs().empty(),"empty engine shader graphs");
 for(const int version:{141,142}){
  const auto versioned=changed(json,"\"version\":33","\"version\":"+std::to_string(version));
  for(const int slot:{3,4,7,8}){
   const auto slotNumber=std::to_string(slot);
   const bool accepted=slot<4||(version==142&&slot<8);
   const Bundle staticBinding(changed(versioned,texture,changed(texture,"\"slot\":0","\"slot\":"+slotNumber)),pixels);
   const std::string context=" in schema "+std::to_string(version)+" at slot "+slotNumber;
   check(engine.loadSceneAssets(staticBinding.path,error)==accepted,"static shader texture slot bounds"+context);
   if(accepted)
    check(engine.scenePrograms()[0].textures[0].slot==slot,"retained static shader texture slot"+context);

   const auto dynamic=changed(versioned,"\"inputs\":[0,2]","\"inputs\":[0,"+slotNumber+"]");
   const Bundle graphBinding(changed(dynamic,final,changed(final,"\"slot\":2","\"slot\":"+slotNumber)),pixels);
   check(engine.loadSceneData(graphBinding.path,error)==accepted,"dynamic shader texture slot bounds"+context);
   if(accepted){
    check(engine.scenePrograms()[1].inputs==std::vector<int>{0,slot},"retained dynamic shader input slot"+context);
    check(engine.sceneShaderGraphs()[0].passes[1].inputs[slot]==0,"retained dynamic shader pass route"+context);
   }
  }
 }
 check(engine.loadSceneAssets(bundle.path,error),error);
 const auto* graphs=engine.sceneShaderGraphs().data();
 const auto& stored=engine.sceneShaderGraphs();
 check(stored.size()==1&&stored[0].targets.size()==1&&stored[0].targets[0].scale==2&&
  stored[0].targets[0].format==TargetFormat::Rgba8&&!stored[0].targets[0].repeat&&
  stored[0].passes.size()==2,"retained legacy scaled shader graph");
 decltype(Pass::inputs) noInputs;
 noInputs.fill(unbound);
 auto firstInputs=noInputs;
 firstInputs[1]=entry;
 auto finalInputs=noInputs;
 finalInputs[0]=entry;
 finalInputs[2]=0;
 check(stored[0].passes[0].program==0&&stored[0].passes[0].target==0&&
  stored[0].passes[0].inputs==firstInputs,"retained first graph pass routes");
 check(stored[0].passes[1].program==1&&stored[0].passes[1].target==-1&&
  stored[0].passes[1].inputs==finalInputs,"retained final graph pass routes");
 check(engine.scenePrograms()[0].inputs==std::vector<int>{1}&&engine.scenePrograms()[0].textures[0].slot==0,
  "explicit shader inputs permit static texture zero");
 for(const auto& invalid:{
  changed(json,"\"version\":33","\"version\":32"),
  changed(json,"\"inputs\":[1]","\"inputs\":[1,1]"),
  changed(json,"\"inputs\":[1]","\"inputs\":[0,1]"),
  changed(json,"\"inputs\":[1]","\"inputs\":[\"1\"]"),
  changed(json,"\"targets\":[2]","\"targets\":[9]"),
  changed(json,"\"targets\":[2]","\"targets\":[1.5]"),
  changed(json,"\"targets\":[2]","\"targets\":[{\"scale\":2}]"),
  changed(json,first+","+final,final+","+first),
  changed(json,first,changed(first,"\"source\":-1","\"source\":0")),
  changed(json,first,changed(first,"\"source\":-1","\"asset\":0")),
  changed(json,first,changed(first,"\"target\":0","\"target\":-1")),
  changed(json,final,changed(final,"\"target\":-1","\"target\":0")),
  changed(json,final,changed(final,"\"slot\":2","\"slot\":0")),
  changed(json,final,changed(final,"\"slot\":2","\"slot\":3")),
  changed(json,final,changed(final,"\"program\":1","\"program\":2")),
  changed(json,graph,R"({"targets":[],"passes":[]})")}){
  const Bundle bad(invalid,pixels);
  check(!engine.loadSceneAssets(bad.path,error)&&!error.empty(),"asset-only shader graph table validation");
  check(engine.sceneShaderGraphs().data()==graphs,"failed bundle preserves installed graphs");
 }
 const Bundle legacyGraphTable(changed(changed(json,"\"version\":33","\"version\":32"),
  "\"shaders\":"+programs+",",""),pixels);
 check(!engine.loadSceneAssets(legacyGraphTable.path,error),"version 32 rejects a graph table");
 check(engine.loadSceneData(bundle.path,error),error);
 liveshell_layers::PreparedScene prepared;
 check(engine.prepareScene(prepared,320,180,0,error),error);
 check(prepared.layers[0].effects.size()==1&&prepared.layers[0].effects[0].type=="shadergraph"&&
  prepared.layers[0].effects[0].shaderProgram==0,"prepared scene retains graph index");
 for(const auto& invalid:{
  changed(json,effect,R"({"type":"shadergraph","program":1})"),
  changed(json,effect,R"({"type":"shadergraph","program":"0"})"),
  changed(json,effect,R"({"type":"shadergraph","program":0,"amount":1})"),
  changed(json,effect,R"({"type":"sourceshader","program":0})")}){
  const Bundle bad(invalid,pixels);
  check(!engine.loadSceneData(bad.path,error)&&!error.empty(),"reject invalid graph effect or direct use of graph program");
 }
 std::vector<uint8_t> frame(320*180*4),baseline(frame.size());
 check(engine.load(bundle.path,error)&&engine.render(frame.data(),0,error),error);
 const Bundle base(changed(json,effect,""),pixels);
 check(engine.load(base.path,error)&&engine.render(baseline.data(),0,error)&&frame==baseline,
  "CPU rendering preserves the layer without a shader graph");
 const std::string fixed=R"({"width":137,"height":59,"format":"r8","repeat":true})";
 const auto withFixed=changed(json,"\"targets\":[2]","\"targets\":["+fixed+"]");
 const Bundle oldFixed(withFixed,pixels);
 check(!engine.loadSceneAssets(oldFixed.path,error),"version 33 rejects fixed targets");
 const auto fixedSchema=changed(withFixed,"\"version\":33","\"version\":62");
 const Bundle fixedBundle(fixedSchema,pixels);
 check(engine.loadSceneAssets(fixedBundle.path,error),error);
 const auto& target=engine.sceneShaderGraphs()[0].targets[0];
 check(!target.scale&&target.width==137&&target.height==59&&target.format==TargetFormat::R8&&target.repeat,
  "retained independent R8 target shape and sampler");
 const auto* fixedGraphs=engine.sceneShaderGraphs().data();
 for(const auto& invalid:{
  changed(fixed,"137","\"137\""),changed(fixed,"137","1.5"),changed(fixed,"59","2049"),
  changed(fixed,"59","0"),changed(fixed,"\"r8\"","\"rgba16f\""),changed(fixed,"true","1"),
  changed(fixed,"\"repeat\":true","\"scale\":1"),changed(fixed,"\"repeat\":true","\"repeat\":true,\"scale\":1")}){
  const Bundle bad(changed(fixedSchema,fixed,invalid),pixels);
  check(!engine.loadSceneAssets(bad.path,error)&&engine.sceneShaderGraphs().data()==fixedGraphs,
   "invalid fixed target preserves loaded graph");
 }
 check(engine.loadSceneData(fixedBundle.path,error)&&engine.prepareScene(prepared,320,180,0,error)&&
  prepared.layers[0].effects[0].shaderProgram==0&&prepared.layers[0].effects[0].historyKey==0,
  "fixed target reaches ordinary prepared graph index");
 const std::string scaledHistory=R"({"scale":2,"history":true})";
 const std::string fixedHistory=changed(fixed,"}",R"(,"history":true})");
 const std::string historyRead=changed(first,"\"source\":-1","\"source\":1");
 const std::string historyWrite=changed(first,"\"target\":0","\"target\":1");
 const std::string historyGraph="{\"targets\":[2,"+scaledHistory+"],\"passes\":["+
  historyRead+","+historyWrite+","+changed(final,"\"source\":0","\"source\":1")+"]}";
 const auto historySchema=changed(changed(json,"\"version\":33","\"version\":63"),graph,historyGraph);
 const Bundle feedback(historySchema,pixels);
 check(engine.loadSceneData(feedback.path,error)&&engine.prepareScene(prepared,320,180,0,error),error);
 const auto& storedHistory=engine.sceneShaderGraphs()[0];
 check(!storedHistory.targets[0].history&&storedHistory.targets[1].history&&
  storedHistory.targets[1].scale==2&&has_history(storedHistory),"history graph retains scaled target");
 check(prepared.layers[0].effects[0].historyKey==1,"prepared history effect retains its key");
 const auto twoEffects=changed(historySchema,effect,effect+","+effect);
 const std::string historyLayer=R"({"asset":0,"x":2,"y":2,"width":4,"height":4,"blend":"source-over","effects":[)"+
  effect+","+effect+"]}";
 const Bundle repeated(changed(twoEffects,historyLayer,historyLayer+","+historyLayer),pixels);
 check(engine.loadSceneData(repeated.path,error)&&engine.prepareScene(prepared,320,180,0,error),error);
 check(prepared.layers.size()==2&&prepared.layers[0].effects[0].historyKey==1&&
  prepared.layers[0].effects[1].historyKey==2&&prepared.layers[1].effects[0].historyKey==17&&
  prepared.layers[1].effects[1].historyKey==18,"history keys are unique per layer and effect instance");
 const Bundle fixedFeedback(changed(historySchema,scaledHistory,fixedHistory),pixels);
 check(engine.loadSceneAssets(fixedFeedback.path,error),error);
 const auto& fixedFeedbackTarget=engine.sceneShaderGraphs()[0].targets[1];
 check(fixedFeedbackTarget.history&&!fixedFeedbackTarget.scale&&fixedFeedbackTarget.width==137&&
  fixedFeedbackTarget.height==59&&fixedFeedbackTarget.format==TargetFormat::R8&&fixedFeedbackTarget.repeat,
  "fixed history retains independent target shape and sampler");
 const Bundle samePassFeedback(changed(historySchema,historyWrite,
  changed(historyWrite,"\"source\":-1","\"source\":1")),pixels);
 check(engine.loadSceneAssets(samePassFeedback.path,error),error);
 for(const auto& invalid:{
  changed(historySchema,"\"version\":63","\"version\":62"),
  changed(changed(historySchema,scaledHistory,fixedHistory),"\"version\":63","\"version\":62"),
  changed(historySchema,scaledHistory,"2"),
  changed(historySchema,scaledHistory,changed(scaledHistory,"true","false")),
  changed(historySchema,scaledHistory,changed(scaledHistory,"true","1")),
  changed(historySchema,scaledHistory,changed(scaledHistory,"2","0")),
  changed(historySchema,historyWrite+",",""),
  changed(historySchema,historyWrite,historyWrite+","+historyWrite),
  changed(historySchema,historyRead,changed(historyRead,"\"source\":1","\"source\":0"))}){
  const Bundle bad(invalid,pixels);
  check(!engine.loadSceneAssets(bad.path,error)&&!error.empty(),"reject invalid history graph");
 }
 const std::string copy=R"({"copy":0,"target":1})";
 const std::string currentRead=changed(final,"\"source\":0","\"source\":1");
 const std::string copySchema=changed(changed(historySchema,"\"version\":63","\"version\":64"),
  historyRead+","+historyWrite,first+","+copy);
 const std::string withUniform=changed(copySchema,"\"uniforms\":[]",
  R"("uniforms":[{"name":"amount","type":"float","value":[1]}])");
 const Bundle copyFeedback(withUniform,pixels);
 check(engine.loadSceneData(copyFeedback.path,error)&&engine.prepareScene(prepared,320,180,0,error),error);
 const auto& copyGraphs=engine.sceneShaderGraphs();
 const auto& copyPass=copyGraphs[0].passes[1];
 check(copyPass.copySource==0&&copyPass.target==1&&copyPass.program==-1&&
  copyPass.inputs==noInputs&&
  prepared.layers[0].effects[0].historyKey==1,"copy is the sole writer of the scaled history target");
 check(find_uniform(engine.scenePrograms(),copyGraphs,true,0,0,0)&&
  !find_uniform(engine.scenePrograms(),copyGraphs,true,0,1,0),"copy pass has no shader overrides");
 const auto fixedSource=changed(fixed,"\"repeat\":true","\"repeat\":false");
 const auto fixedCopy=changed(copySchema,"[2,"+scaledHistory,"["+fixedSource+","+fixedHistory);
 const Bundle fixedCopyFeedback(fixedCopy,pixels);
 check(engine.loadSceneAssets(fixedCopyFeedback.path,error),error);
 const std::string previous=R"({"copy":1,"target":0})";
 const Bundle copyPrevious(changed(copySchema,first+","+copy,previous+","+historyWrite),pixels);
 check(engine.loadSceneAssets(copyPrevious.path,error),error);
 const Bundle copyTransient(changed(copySchema,scaledHistory,"2"),pixels);
 check(engine.loadSceneAssets(copyTransient.path,error),error);
 for(const auto& invalid:{
  changed(copySchema,"\"version\":64","\"version\":63"),
  changed(copySchema,first+","+copy,copy+","+first),
  changed(copySchema,copy,copy+","+historyWrite),
  changed(copySchema,copy,changed(copy,"\"copy\":0","\"copy\":1")),
  changed(copySchema,copy,changed(copy,"\"copy\":0","\"copy\":2")),
  changed(copySchema,copy,changed(copy,"\"copy\":0","\"copy\":-1")),
  changed(copySchema,copy,changed(copy,"\"copy\":0","\"copy\":\"0\"")),
  changed(copySchema,copy,changed(copy,"\"target\":1","\"target\":2")),
  changed(copySchema,copy,changed(copy,"\"target\":1","\"target\":-1")),
  changed(copySchema,copy,changed(copy,"}",R"(,"program":0})")),
  changed(copySchema,copy,changed(copy,"}",R"(,"inputs":[]})")),
  changed(copySchema,currentRead,copy),
  changed(copySchema,scaledHistory,changed(scaledHistory,"2","1")),
  changed(copySchema,scaledHistory,fixedHistory),
  changed(fixedCopy,fixedSource,changed(fixedSource,"\"r8\"","\"rgba8\"")),
  changed(fixedCopy,fixedSource,changed(fixedSource,"137","136"))}){
  const Bundle bad(invalid,pixels);
  check(!engine.loadSceneAssets(bad.path,error)&&!error.empty(),"reject invalid target copy graph");
 }
 const std::string fit=R"({"fit":512})";
 const std::string fitHistory=R"({"fit":512,"history":true})";
 const auto fitSchema=changed(changed(copySchema,"\"version\":64","\"version\":66"),
  "[2,"+scaledHistory,"["+fit+","+fitHistory);
 const Bundle fitFeedback(fitSchema,pixels);
 check(engine.loadSceneData(fitFeedback.path,error)&&engine.prepareScene(prepared,320,180,0,error),error);
 const auto& fitGraph=engine.sceneShaderGraphs()[0];
 const auto& fitTarget=fitGraph.targets[0];
 check(fitTarget.fit==512&&!fitTarget.scale&&!fitTarget.width&&!fitTarget.height&&!fitTarget.repeat&&
  fitTarget.format==TargetFormat::Rgba8&&!fitTarget.history&&fitGraph.targets[1].history&&
  same_copy_layout(fitTarget,fitGraph.targets[1])&&prepared.layers[0].effects[0].historyKey==1,
  "fit targets retain their sizing mode and support history copies");
 check(target_extent(fitTarget,1920,1080)==std::array<int,2>{512,288}&&
  target_extent(fitTarget,1080,1920)==std::array<int,2>{288,512}&&
  target_extent(fitTarget,1024,301)==std::array<int,2>{512,151}&&
  target_extent(fitTarget,1920,1)==std::array<int,2>{512,1}&&
  target_extent(fitTarget,320,180)==std::array<int,2>{320,180},
  "fit preserves aspect, rounds to the nearest pixel, and never upscales");
 check(target_extent(Target(2),137,59)==std::array<int,2>{69,30},
  "scaled targets retain ceil division");
 for(const auto* extent:{"1","2048"}){
  const Bundle edge(changed(changed(fitSchema,fit,changed(fit,"512",extent)),
   fitHistory,changed(fitHistory,"512",extent)),pixels);
  check(engine.loadSceneAssets(edge.path,error),error);
 }
 const auto* fitGraphs=engine.sceneShaderGraphs().data();
 for(const auto& invalid:{
  changed(fitSchema,"\"version\":66","\"version\":65"),
  changed(fitSchema,fit,R"({"fit":"512"})"),
  changed(fitSchema,fit,R"({"fit":512.5})"),
  changed(fitSchema,fit,R"({"fit":2049})"),
  changed(fitSchema,fit,R"({"fit":0})"),
  changed(fitSchema,fit,R"({"fit":-1})"),
  changed(fitSchema,fit,R"({"fit":512,"scale":1})"),
  changed(fitSchema,fit,R"({"fit":512,"format":"rgba8"})"),
  changed(fitSchema,fit,R"({"fit":512,"repeat":false})"),
  changed(fitSchema,fitHistory,R"({"fit":512,"history":false})"),
  changed(fitSchema,fitHistory,R"({"fit":256,"history":true})"),
  changed(fitSchema,fitHistory,scaledHistory),
  changed(fitSchema,fitHistory,fixedHistory)}){
  const Bundle bad(invalid,pixels);
  check(!engine.loadSceneAssets(bad.path,error)&&engine.sceneShaderGraphs().data()==fitGraphs,
   "reject invalid fit target or copy layout and preserve the loaded graph");
 }
 const auto schema67=changed(fitSchema,"\"version\":66","\"version\":67");
 const std::string floatFit=R"({"fit":512,"format":"rg16f","clear":[-65504,65504,0,1]})";
 const std::string floatHistory=R"({"fit":512,"format":"rg16f","clear":[2,-3,0,0.5],"history":true})";
 const auto floatSchema=changed(changed(schema67,fit,floatFit),fitHistory,floatHistory);
 const Bundle floatFeedback(floatSchema,pixels);
 check(engine.loadSceneData(floatFeedback.path,error)&&engine.prepareScene(prepared,320,180,0,error),error);
 const auto& floatTargets=engine.sceneShaderGraphs()[0].targets;
 check(floatTargets[0].fit==512&&floatTargets[0].format==TargetFormat::Rg16f&&!floatTargets[0].history&&
  floatTargets[0].clear==std::array<double,4>{-65504,65504,0,1}&&floatTargets[1].history&&
  floatTargets[1].clear==std::array<double,4>{2,-3,0,.5}&&same_copy_layout(floatTargets[0],floatTargets[1])&&
  prepared.layers[0].effects[0].historyKey==1,"half-float fit targets retain distinct clear values for copy");
 check(target_bytes_per_pixel(TargetFormat::Rgba8)==4&&target_bytes_per_pixel(TargetFormat::R8)==1&&
  target_bytes_per_pixel(TargetFormat::R16f)==2&&target_bytes_per_pixel(TargetFormat::Rg16f)==4&&
  target_bytes_per_pixel(TargetFormat::Rgba16f)==8,"shader target storage sizes");
 for(const auto* sizing:{R"("scale":2)",R"("width":16,"height":8,"repeat":true)"}) {
  const auto sameSize=changed(changed(floatSchema,floatFit,changed(floatFit,"\"fit\":512",sizing)),
   floatHistory,changed(floatHistory,"\"fit\":512",sizing));
  const Bundle other(changed(changed(sameSize,"rg16f","rgba16f"),"rg16f","rgba16f"),pixels);
  check(engine.loadSceneAssets(other.path,error)&&
   engine.sceneShaderGraphs()[0].targets[0].format==TargetFormat::Rgba16f,error);
 }
 for(const auto& format:{std::string("r8"),std::string("rgba8"),std::string("r16f")}) {
  const std::string target=R"({"fit":512,"format":")"+format+R"(","clear":[0,0.25,0.5,1]})";
  const std::string history=R"({"fit":512,"format":")"+format+R"(","history":true})";
  const Bundle other(changed(changed(schema67,fit,target),fitHistory,history),pixels);
  check(engine.loadSceneAssets(other.path,error)&&!engine.sceneShaderGraphs()[0].targets[1].clear,error);
 }
 const Bundle defaultClear(changed(schema67,fit,R"({"fit":512,"clear":[0,0.25,0.5,1]})"),pixels);
 check(engine.loadSceneAssets(defaultClear.path,error)&&
  engine.sceneShaderGraphs()[0].targets[0].format==TargetFormat::Rgba8,error);
 const auto* graphs67=engine.sceneShaderGraphs().data();
 const auto schema66Fixed=changed(fixedCopy,"\"version\":64","\"version\":66");
 for(const auto& invalid:{
  changed(changed(schema66Fixed,"\"r8\"","\"r16f\""),"\"r8\"","\"r16f\""),
  changed(fitSchema,fit,R"({"fit":512,"clear":[0,0,0,1]})"),
  changed(changed(fitSchema,fit,R"({"scale":2})"),fitHistory,scaledHistory),
  changed(floatSchema,"\"version\":67","\"version\":"+std::to_string(liveshell_content::maxManifestVersion+1)),
  changed(schema67,fit,R"({"fit":512,"clear":[-1,0,0,1]})"),
  changed(changed(schema67,fit,R"({"fit":512,"format":"r8","clear":[0,0,0,1.001]})"),
   fitHistory,R"({"fit":512,"format":"r8","history":true})"),
  changed(floatSchema,"-65504","-65505"),
  changed(floatSchema,"65504,0","65505,0"),
  changed(floatSchema,"65504,0","1e309,0"),
  changed(floatSchema,"65504,0","\"1\",0"),
  changed(floatSchema,"-65504,65504,0,1","0,0,0"),
  changed(floatSchema,"-65504,65504,0,1","0,0,0,0,0"),
  changed(floatSchema,"[-65504,65504,0,1]","null"),
  changed(floatSchema,"rg16f","rg32f"),
  changed(floatSchema,"rg16f","rgba16f"),
  changed(floatSchema,"\"fit\":512",R"("fit":512,"scale":2)"),
  changed(floatSchema,"\"fit\":512",R"("fit":512,"repeat":false)"),
  changed(floatSchema,"\"fit\":512",R"("width":16,"height":8)")}) {
  const Bundle bad(invalid,pixels);
  check(!engine.loadSceneAssets(bad.path,error)&&!error.empty()&&engine.sceneShaderGraphs().data()==graphs67,
   "reject malformed or unsupported target and preserve installed graph");
 }
 const std::string history0=R"({"width":16,"height":8,"format":"r8","repeat":true,"history":true,"clear":[0,0,0,0]})";
 const auto history1=changed(history0,"[0,0,0,0]","[1,0,0,0]");
 const auto write1=changed(first,"\"target\":0","\"target\":1");
 const auto write2=changed(first,"\"target\":0","\"target\":2");
 const auto writeSelf=changed(first,"\"source\":-1","\"source\":0");
 const std::string swap01=R"({"swap":0,"target":1})";
 const std::string swap12=R"({"swap":1,"target":2})";
 const auto orderedShell=changed(json,"\"version\":33","\"version\":68");
 const auto makeOrdered=[&](const std::string& targets,const std::string& passes) {
  return changed(orderedShell,graph,R"({"targets":[)"+targets+R"(],"passes":[)"+passes+"]}");
 };
 const auto histories=history0+","+history1+","+history1;
 const auto writes=writeSelf+","+first+","+write1+","+write2;
 const auto ordered=makeOrdered(histories,writes+","+final+","+swap01+","+swap12);
 const Bundle readOnlyLane(makeOrdered(histories,write1+","+write2+","+final+","+swap01+","+swap12),pixels);
 check(engine.loadSceneAssets(readOnlyLane.path,error)&&engine.sceneShaderGraphs()[0].passes[3].swapSource==0,
  "allow a read-only history lane participating in a trailing swap");
 const Bundle initOnly(makeOrdered(history0+","+history1,final+","+swap01),pixels);
 check(engine.loadSceneAssets(initOnly.path,error),"allow swaps of clear-initialized history lanes");
 const Bundle orderedBundle(ordered,pixels);
 check(engine.loadSceneData(orderedBundle.path,error)&&engine.prepareScene(prepared,320,180,0,error),error);
 const auto* graphs68=engine.sceneShaderGraphs().data();
 check(graphs68[0].passes.size()==7&&graphs68[0].passes[4].target==-1&&
  graphs68[0].passes[5].swapSource==0&&graphs68[0].passes[5].target==1&&
  graphs68[0].passes[6].swapSource==1&&graphs68[0].passes[6].target==2&&
  graphs68[0].passes[5].copySource==-1&&graphs68[0].passes[5].program==-1&&
  prepared.layers[0].effects[0].historyKey==1,"preserve ordered overlapping history swaps after final material");
 for(const auto& invalid:{
  changed(ordered,"\"version\":68","\"version\":67"),
  changed(makeOrdered(histories,writes+","+final),"\"version\":68","\"version\":67"),
  makeOrdered(histories,first+","+writes+","+final+","+swap01),
  makeOrdered(histories,writes+","+swap01+","+final),
  makeOrdered(histories,writes+","+final+","+swap01+","+final),
  makeOrdered(histories,writeSelf+","+write1+","+final+","+swap01),
  makeOrdered(history0+","+changed(history1,",\"history\":true","")+","+history1,writes+","+final+","+swap01),
  makeOrdered(history0+","+changed(history1,"\"repeat\":true","\"repeat\":false")+","+history1,writes+","+final+","+swap01),
  makeOrdered(history0+","+changed(history1,"\"width\":16","\"width\":8")+","+history1,writes+","+final+","+swap01),
  makeOrdered(history0+","+changed(history1,"\"format\":\"r8\"","\"format\":\"rgba8\"")+","+history1,writes+","+final+","+swap01),
  changed(ordered,swap01,R"({"swap":0,"target":0})"),
  changed(ordered,swap01,R"({"swap":0,"target":3})"),
  changed(ordered,swap01,R"({"swap":-1,"target":1})"),
  changed(ordered,swap01,R"({"swap":"0","target":1})"),
  changed(ordered,swap01,R"({"swap":0.5,"target":1})"),
  changed(ordered,swap01,R"({"swap":0,"target":1,"inputs":[]})"),
  changed(ordered,swap01,R"({"swap":0,"target":1,"copy":0})")}){
  const Bundle bad(invalid,pixels);
  check(!engine.loadSceneAssets(bad.path,error)&&!error.empty()&&engine.sceneShaderGraphs().data()==graphs68,
   "reject invalid ordered shader graph and preserve installed graph");
 }
 std::string maxTargets="1", maxPasses=final;
 for(int i=1;i<maxGraphTargets;++i)maxTargets+=",1";
 for(int i=1;i<maxGraphPasses;++i)maxPasses=first+","+maxPasses;
 const Bundle limit(makeOrdered(maxTargets,maxPasses),pixels);
 check(engine.loadSceneAssets(limit.path,error)&&engine.sceneShaderGraphs()[0].targets.size()==maxGraphTargets&&
  engine.sceneShaderGraphs()[0].passes.size()==maxGraphPasses,"accept schema 68 graph limits");
 for(const auto& invalid:{
  makeOrdered(maxTargets+",1",first+","+final),
  makeOrdered("1",first+","+maxPasses),
  changed(makeOrdered(maxTargets,first+","+final),"\"version\":68","\"version\":67"),
  changed(makeOrdered("1",maxPasses),"\"version\":68","\"version\":67")}){
  const Bundle bad(invalid,pixels);
  check(!engine.loadSceneAssets(bad.path,error)&&!error.empty(),"reject graph above versioned limits");
 }
 engine.clear();
 check(engine.sceneShaderGraphs().empty(),"clear drops borrowed shader graphs");
}
int main(){
 packedRasters();
 fullscreenComposition();
 layerColorBlend();
 sceneLayerCapacity();
 sceneArtwork();
 sceneVideo();
 sourceShaderPrograms();
 sourceShaderProgramCapacity();
 sourceShaderCaptureCapacity();
 sourceShaderGraphs();
 using liveshell_layers::PreparedScene;
 liveshell_content::Engine engine;std::string error;PreparedScene prepared;prepared.outputWidth=77;
 check(engine.sceneAssets().empty(),"empty engine assets");check(!engine.prepareScene(prepared,320,180,0,error),"empty prepare rejects");
 std::vector<uint8_t>pixels(2560000);for(size_t i=0;i<pixels.size();i++)pixels[i]=uint8_t((i*17+i/19)%256);
 const auto json=manifest(script(true));Bundle good(json,pixels);
 check(engine.loadSceneData(good.path,error),error);
 const auto&assets=engine.sceneAssets();check(assets.size()==2,"two retained assets");
 const auto*list=assets.data();const auto*color=assets[0];const auto*data=assets[1];const auto*bytes=color->pixels.data();
 for(size_t i=0;i<2;i++){check(assets[i]->width==800&&assets[i]->height==400,"stored dimensions retained");
  check(assets[i]->pixels==std::vector<uint8_t>(pixels.begin()+i*1280000,pixels.begin()+(i+1)*1280000),"exact stored RGBA including data/transparent RGB");}
 std::array<uint8_t,320*180*4>frame;frame.fill(123);const auto original=frame;
 check(!engine.render(frame.data(),.1,error),"scene data refuses raster rendering");check(frame==original,"refused render writes no pixels");
 for(const auto&dims:std::vector<std::array<int,2>>{{0,180},{320,0},{-1,180},{2049,180},{320,2049}}){
  check(!engine.prepareScene(prepared,dims[0],dims[1],0,error),"invalid dimensions reject");check(prepared.outputWidth==77,"invalid args preserve result");}
 for(double t:{std::numeric_limits<double>::infinity(),std::numeric_limits<double>::quiet_NaN()})
  check(!engine.prepareScene(prepared,320,180,t,error),"nonfinite time rejects");
 check(engine.prepareScene(prepared,640,360,.15,error),error);
 check(prepared.outputWidth==640&&prepared.outputHeight==360,"requested output size");
 check(prepared.layers[0].asset==1&&prepared.layers[0].effects[0].mask==1,"image/effect asset references");
 check(prepared.layers[0].x==1&&prepared.layers[0].y==.15,"invalid calls/render never ticked; one script tick");
 check(prepared.effectTime==.15&&prepared.scratchBytes==1280000,"prepared effect time and retained frame size");
 check(engine.sceneAssets().data()==list&&engine.sceneAssets()[0]==color&&color->pixels.data()==bytes,"asset/list/byte pointers stable across tick");
 check(engine.prepareScene(prepared,320,180,.45,error),error);
 check(prepared.layers[0].asset==0&&prepared.layers[0].x==2&&prepared.layers[0].y==.45,"sequence loops and scripts tick once per prepare");
 for(const auto&invalid:{
  changed(changed(json,"\"parent\":-1","\"parent\":0"),"\"name\":\"image\",\"parent\":-1","\"name\":\"image\",\"parent\":0"),
  changed(json,"\"asset\":1,\"duration\":0.3","\"asset\":9,\"duration\":0.3"),
  changed(json,"\"type\":\"opacity\"","\"type\":\"unsupported\""),
  changed(json,"\"mask\":1","\"mask\":9"),
  changed(json,"\"asset\":0,\"node\":0","\"asset\":0,\"puppet\":0,\"node\":0"),
  changed(json,"\"type\":\"scene\"","\"type\":\"web\"")}){
  Bundle bad(invalid,pixels);check(!engine.loadSceneData(bad.path,error),"invalid candidate rejects");
  check(engine.sceneAssets().data()==list&&engine.sceneAssets()[0]==color&&engine.sceneAssets()[1]==data,"candidate failure preserves pointers");
 }
 // Repeated bounded payload ranges fit the bundle but exceed retained handle bytes.
 const std::string budget=R"({"version":8,"type":"scene","width":320,"height":180,"assets":[{"name":"a","offset":0,"length":16777216,"width":2048,"height":2048},{"name":"b","offset":0,"length":16777216,"width":2048,"height":2048},{"name":"c","offset":0,"length":16777216,"width":2048,"height":2048}],"scene":{"width":4,"height":4,"clearcolor":[0,0,0,1],"nodes":[],"layers":[]}})";
 {Bundle bad(budget,std::vector<uint8_t>(16777216));check(!engine.loadSceneData(bad.path,error),"aggregate canvas budget rejects");check(error.find("Canvas memory/dimension limit")!=std::string::npos,"budget diagnostic");}
 check(engine.sceneAssets().data()==list&&engine.sceneAssets()[0]==color,"budget failure preserves engine");
 check(engine.prepareScene(prepared,320,180,.5,error),error);check(prepared.layers[0].x==3,"failed candidates preserve script state");
 // Non-scene rejection must precede even invalid asset allocation/bounds checks.
 {Bundle web(R"({"version":8,"type":"web","width":320,"height":180,"assets":[{"name":"bad","width":9999}]})",{});check(!engine.loadSceneData(web.path,error),"web scene-data rejects");check(error.find("requires a scene")!=std::string::npos,"scene-only early diagnostic");}
 {Bundle normal(manifest(script(false)),pixels);check(engine.load(normal.path,error),error);check(engine.sceneAssets().empty(),"CPU engine exposes no borrowed scene-data assets");
  check(!engine.prepareScene(prepared,320,180,0,error),"CPU engine prepare rejects");check(engine.render(frame.data(),0,error),error);}
 check(engine.loadSceneData(good.path,error),error);engine.clear();check(engine.sceneAssets().empty(),"clear drops borrowed list");check(!engine.prepareScene(prepared,320,180,0,error),"clear prepare rejects");
 const char* animationScript="let animation; export function init(v){animation=thisLayer.getTextureAnimation();"
  "if(animation.frameCount!==2||animation.duration!==.4)throw Error('animation duration');"
  "animation.setFrame(1);animation.pause();return v;} export function update(v){"
  "if(engine.runtime>=1)animation.join();else if(engine.runtime>=.75)animation.stop();return v;}";
 const Bundle animated(manifest(animationScript),pixels);
 check(engine.loadSceneData(animated.path,error),error);
 check(engine.prepareCurrentScene(prepared,320,180,0,error)&&prepared.layers[0].asset==1,"SceneScript seeks at load");
 check(engine.prepareScene(prepared,640,360,.75,error)&&prepared.layers[0].asset==0,"stop overrides automatic selection");
 check(engine.prepareScene(prepared,640,360,1,error)&&prepared.layers[0].asset==1,"join returns to shared time");
 check(engine.load(animated.path,error),error);
 check(engine.evaluateScene(.75,error)&&engine.prepareCurrentScene(prepared,320,180,.75,error)&&
  prepared.layers[0].asset==0,"CPU scene shares the same resolved texture frame");

 const char* sortedScript="export function init(v){const text=thisScene.getLayer('caption');"
  "if(text.text!=='Seed'||engine.userProperties.mode!==3)throw Error('initial values');"
  "text.text='ready';if(!thisScene.sortLayer(thisLayer,1000))throw Error('sort');return v;}"
  "export function applyUserProperties(){if(thisScene.getLayer('caption').text!=='ready')throw Error('initial callback order');}";
 const auto sortedJson=std::string(R"({"version":25,"type":"scene","width":320,"height":180,
 "assets":[{"name":"red","offset":0,"length":4,"width":1,"height":1},{"name":"green","offset":4,"length":4,"width":1,"height":1}],
 "scene":{"width":4,"height":4,"clearcolor":[0,0,0,1],"nodes":[{"parent":-1,"x":2,"y":2},{"parent":-1,"x":2,"y":2},{"parent":-1}],
 "layers":[{"asset":0,"node":0,"width":4,"height":4,"blend":"source-over"},{"asset":1,"node":1,"width":4,"height":4,"blend":"source-over"}],"scripting":{
 "objects":[{"node":0,"nativeLayer":0,"id":1,"name":"red","parent":-1,"origin":[2,2,0],"scale":[1,1,1],"angles":[0,0,0],"visible":true,"alpha":1,"color":[1,1,1],"size":[4,4]},
 {"node":1,"nativeLayer":1,"id":2,"name":"green","parent":-1,"origin":[2,2,0],"scale":[1,1,1],"angles":[0,0,0],"visible":true,"alpha":1,"color":[1,1,1],"size":[4,4]},
 {"node":2,"nativeLayer":-1,"id":3,"name":"caption","parent":-1,"origin":[0,0,0],"scale":[1,1,1],"angles":[0,0,0],"visible":true,"alpha":1,"color":[1,1,1],"size":[4,4],"scriptText":"Seed"}],
 "modules":[{"name":"sort.js","source":)")+quote(sortedScript)+R"(}],
 "bindings":[{"node":0,"owner":"layer","property":"origin","module":"sort.js","overrides":{}}],
 "users":[],"userProperties":{"mode":{"type":"slider","value":3}}}}})";
 const Bundle sorted(sortedJson,{255,0,0,255,0,255,0,255});
 check(engine.loadSceneData(sorted.path,error),error);
 check(engine.prepareScene(prepared,640,360,0,error)&&prepared.layers.size()==2&&
  prepared.layers[0].node==1&&prepared.layers[1].node==0,"prepared draw order changes without changing node identity");
 check(engine.load(sorted.path,error)&&engine.render(frame.data(),0,error),error);
 check(frame[0]==255&&frame[1]==0&&frame[2]==0&&frame[3]==255,"draw order changes the visible top layer");

 const char* fontScript="const initial=engine.registerAsset('fonts/First.ttf');"
  "const alternate=engine.registerAsset('fonts/Other.otf');"
  "export function init(v){if(thisLayer.font!==initial)throw Error('initial font identity');return v;}"
  "export function update(v){thisLayer.font=engine.runtime<.5?initial:alternate;return v;}";
 const auto fontJson=std::string(R"({"version":29,"type":"scene","width":320,"height":180,
 "assets":[{"name":"a","offset":0,"length":4,"width":1,"height":1},
 {"name":"b","offset":4,"length":8,"width":2,"height":1}],
 "scene":{"width":4,"height":4,"clearcolor":[0,0,0,1],"nodes":[{"id":10,"parent":-1,"x":2,"y":2}],
 "fonts":[{"asset":0,"atlasWidth":1,"atlasHeight":1,"em":1,"ascent":1,"descent":0,
 "glyphs":[{"code":65,"x":0,"y":0,"width":1,"height":1,"bearingX":0,"bearingY":1,"advance":1}]},
 {"asset":1,"atlasWidth":2,"atlasHeight":1,"em":1,"ascent":1,"descent":0,
 "glyphs":[{"code":65,"x":0,"y":0,"width":2,"height":1,"bearingX":0,"bearingY":1,"advance":2}]}],
 "layers":[{"asset":0,"font":0,"text":"A","fontSizePx":1,"textPadding":0,"textHorizontal":"center",
 "textVertical":"center","node":0,"width":4,"height":4,"blend":"source-over"}],
 "scripting":{"fontAssets":[{"name":"fonts/First.ttf","font":0},{"name":"fonts/Other.otf","font":1}],
 "objects":[{"node":0,"nativeLayer":0,"id":10,"parent":-1,"origin":[2,2,0],"scale":[1,1,1],"angles":[0,0,0],
 "visible":true,"alpha":1,"color":[1,1,1],"size":[4,4],"text":"A","fontAsset":"fonts/First.ttf"}],
 "modules":[{"name":"font.js","source":)")+quote(fontScript)+R"(}],
 "bindings":[{"node":0,"owner":"layer","property":"text","module":"font.js","overrides":{}}],
 "users":[],"userProperties":{}}}})";
 const Bundle fonts(fontJson,{255,255,255,255,255,255,255,96,255,255,255,96});
 check(engine.loadSceneData(fonts.path,error),error);
 check(engine.prepareScene(prepared,320,180,0,error)&&prepared.layers[0].asset==0,"initial atlas is selected");
 const double firstGlyphX=prepared.geometry[0].vertices[0].x;
 check(engine.prepareScene(prepared,320,180,.75,error)&&prepared.layers[0].asset==1&&
  prepared.geometry[0].vertices[0].x!=firstGlyphX,"registered font switches atlas and glyph layout for GPU");
 check(engine.load(fonts.path,error)&&engine.render(frame.data(),0,error),error);
 const auto firstTextFrame=frame;
 check(engine.render(frame.data(),.75,error),error);
 check(frame!=firstTextFrame,"registered font changes CPU glyph pixels");
 std::puts("Scene data RGBA ownership, GPU preparation, video playback, script isolation, default CPU proxies and candidate recovery checks passed.");
}
