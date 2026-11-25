// Host-only schema20 compatibility and schema21 normalized Gradient Color modes.
#include "../src/liveshell_content.hpp"
#include "../src/liveshell_prepared_scene.hpp"
#include <cstdio>
#include <cstdlib>
#include <unistd.h>

static unsigned checks=0;
static void need(bool good,const std::string& why){
 ++checks;if(!good){std::fprintf(stderr,"FAIL %s\n",why.c_str());std::exit(1);}
}
struct Bundle {
 std::string path;
 explicit Bundle(const std::string& json){
  char name[]="/tmp/liveshell-gradient-blend-XXXXXX";const int fd=mkstemp(name);
  need(fd>=0,"temporary bundle");path=name;FILE* f=fdopen(fd,"wb");need(f!=nullptr,"bundle stream");
  need(std::fwrite("LSWALL01",1,8,f)==8,"magic");
  const auto n=std::uint32_t(json.size());for(int i=0;i<4;++i)need(std::fputc((n>>(8*i))&255,f)!=EOF,"length");
  need(std::fwrite(json.data(),1,json.size(),f)==json.size(),"JSON");
  const std::uint8_t pixel[]={61,113,197,173};need(std::fwrite(pixel,1,4,f)==4,"raster");
  need(std::fclose(f)==0,"close");
 }
 ~Bundle(){std::remove(path.c_str());}
};
static std::string manifest(const std::string& version,const std::string& field){
 return "{\"version\":"+version+R"(,"type":"scene","title":"Gradient blend","width":320,"height":180,"assets":[{"name":"pixel","offset":0,"length":4,"width":1,"height":1}],"scene":{"width":1,"height":1,"nodes":[],"layers":[{"asset":0,"x":0.5,"y":0.5,"width":1,"height":1,"blend":"source-over","effects":[{"type":"gradientcolor","amount":1.5,"hueSpeed":0,"oscillate":0,"opacity":1,"color1":[1,0,0.2],"color2":[0,0,1],"axis":0,"mask":-1)"+field+"}]}]}}";
}
static std::vector<std::uint8_t> prepared(liveshell_content::Engine& engine,int mode,bool normal=false){
 liveshell_layers::PreparedScene scene;std::string error;
 if(normal){need(engine.evaluateScene(0,error),error);need(engine.prepareCurrentScene(scene,320,180,0,error),error);}
 else need(engine.prepareScene(scene,320,180,0,error),error);
 need(scene.layers.size()==1&&scene.layers[0].effects.size()==1,"one normalized effect");
 const auto& effect=scene.layers[0].effects[0];
 need(effect.type=="gradientcolor"&&effect.gradientColor&&effect.gradientColor->blendMode==mode,"retained blend mode");
 std::vector<std::uint8_t> bytes;need(liveshell_prepared::encode_scene(scene,1,bytes,error),error);
 need(bytes[184]==(mode==31?10:11),"canonical prepared tag");return bytes;
}
int main(){
 std::string error;
 for(const char* version:{"20","21","22","23","24","25","26","27","28"}){
  Bundle legacy(manifest(version,""));liveshell_content::Engine data,normal,assets;
  need(data.loadSceneData(legacy.path,error),error);const auto baseline=prepared(data,31);
  need(normal.load(legacy.path,error),error);need(prepared(normal,31,true)==baseline,"normal and data defaults agree");
  need(assets.loadSceneAssets(legacy.path,error),error);need(assets.sceneAssetCount()==1,"asset-only accepts supported version");
 }
 for(int mode:{0,28,31}){
  Bundle candidate(manifest("21",",\"blendMode\":"+std::to_string(mode)));
  liveshell_content::Engine data,normal;
  need(data.loadSceneData(candidate.path,error),error);const auto expected=prepared(data,mode);
  need(normal.load(candidate.path,error),error);need(prepared(normal,mode,true)==expected,"normal and data explicit modes agree");
 }
 Bundle initial(manifest("20",""));liveshell_content::Engine held;
 need(held.loadSceneData(initial.path,error),error);const auto saved=prepared(held,31);
 const auto* owner=held.sceneAssets()[0];
 const auto reject=[&](const std::string& version,const std::string& field){
  Bundle candidate(manifest(version,field));need(!held.loadSceneData(candidate.path,error),"malformed schema rejected");
  need(!error.empty(),"rejection explains failure");
  need(held.sceneAssets()[0]==owner&&prepared(held,31)==saved,"failure preserves original owned scene");
  liveshell_content::Engine normal;need(!normal.load(candidate.path,error),"normal engine rejects same schema");
 };
 for(const char* value:{"0","28","31"})reject("20",std::string(",\"blendMode\":")+value);
 for(const char* value:{"-1","1","27","29","30","32","256","0.5","28.5","\"28\"","true","null","[]","{}","1e400"})
  reject("21",std::string(",\"blendMode\":")+value);
 reject("21",",\"blendMode\":28,\"unknown\":1");
 reject("21",",\"unknown\":1");
 reject("19","");reject("65535","");
 Bundle future(manifest("65535",""));liveshell_content::Engine assets;
 need(!assets.loadSceneAssets(future.path,error),"asset-only future schema rejected");
 std::printf("PASS Gradient Color blend schema checks=%u\n",checks);
}
