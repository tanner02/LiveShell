// Bundle -> JSON -> native scene integration, including failed-load recovery.
#include "../src/liveshell_content.hpp"
#include "../src/liveshell_layers.hpp"
#include <array>
#include <cstdio>
#include <cstdlib>
#include <string>
using Frame=std::array<uint8_t,320*180*4>;
static void check(bool ok,const std::string& message){if(!ok){std::fprintf(stderr,"FAIL: %s\n",message.c_str());std::exit(1);}}
static std::string manifest(){return R"({"version":2,"type":"scene","title":"Scene graph test","width":320,"height":180,"assets":[{"name":"red","offset":0,"length":16,"width":2,"height":2},{"name":"blue","offset":16,"length":16,"width":2,"height":2}],"scene":{"width":4,"height":4,"clearcolor":[0,0,0,1],"nodes":[{"parent":-1,"x":2,"y":2},{"parent":0,"x":-1,"y":1}],"layers":[{"asset":0,"node":1,"width":2,"height":2,"blend":"source-over","frames":[{"asset":0,"duration":0.1},{"asset":1,"duration":0.3}]}]}})";}
static std::string changed(std::string source,const std::string& before,const std::string& after){auto p=source.find(before);check(p!=std::string::npos,"fixture replacement");source.replace(p,before.size(),after);return source;}
static std::string denseManifest(int version,int layerCount){
 std::string json=R"({"version":)"+std::to_string(version)+R"(,"type":"scene","title":"Dense scene","width":320,"height":180,"assets":[{"name":"red","offset":0,"length":16,"width":2,"height":2},{"name":"blue","offset":16,"length":16,"width":2,"height":2}],"scene":{"width":4,"height":4,"clearcolor":[0,0,0,1],"nodes":[{"parent":-1,"x":1,"y":3}],"layers":[{"asset":0,"node":0,"width":2,"height":2,"blend":"source-over"})";
 for(int i=1;i<layerCount-1;++i)
  json+=R"(,{"asset":0,"node":0,"width":2,"height":2,"blend":"source-over","visible":false})";
 return json+R"(,{"asset":1,"node":0,"width":2,"height":2,"blend":"source-over"}]}})";
}
static std::string bundle(const std::string& json){
 const char* path="work/content-host/scene-graph-check.lsw";FILE*f=std::fopen(path,"wb");check(f!=nullptr,"fixture file");
 std::fwrite("LSWALL01",1,8,f);uint32_t n=uint32_t(json.size());for(int i=0;i<4;i++)std::fputc((n>>(i*8))&255,f);std::fwrite(json.data(),1,json.size(),f);
 for(int color=0;color<2;color++)for(int i=0;i<4;i++){uint8_t pixel[4]={uint8_t(color?0:255),0,uint8_t(color?255:0),255};std::fwrite(pixel,1,4,f);}std::fclose(f);return path;
}
int main(){
 liveshell_content::Engine engine;std::string error;Frame pixels{};
 check(engine.load(bundle(manifest()),error),error);check(engine.render(pixels.data(),0,error),error);
 const size_t corner=(10*320+10)*4,outside=(120*320+200)*4;
 check(pixels[corner]==255&&pixels[corner+2]==0,"parented first frame lands in top-left quadrant");
 check(pixels[outside]==0&&pixels[outside+2]==0&&pixels[outside+3]==255,"outside geometry retains opaque scene clear");
 check(engine.render(pixels.data(),.15,error),error);check(pixels[corner]==0&&pixels[corner+2]==255,"variable-duration second frame");
 check(engine.render(pixels.data(),.45,error),error);check(pixels[corner]==255,"sequence loops");
 for(const auto& invalid:{changed(manifest(),"\"parent\":-1","\"parent\":1"),changed(manifest(),"\"parent\":0","\"parent\":0.5"),changed(manifest(),"\"asset\":1,\"duration\":0.3","\"asset\":2,\"duration\":0.3"),changed(manifest(),"\"duration\":0.1","\"duration\":0"),changed(manifest(),"\"version\":2","\"version\":0")}){
  check(!engine.load(bundle(invalid),error),"invalid scene candidate must reject");check(engine.render(pixels.data(),.15,error),"failed candidate preserves old scene");check(pixels[corner+2]==255,"old scene remains intact");
 }
 check(engine.load(bundle(denseManifest(85,128)),error),error);
 check(!engine.load(bundle(denseManifest(85,129)),error)&&error=="Scene layer limit",
  "schema 85 rejects a 129-layer scene at the manifest limit");
 check(engine.load(bundle(denseManifest(86,129)),error),error);
 check(engine.render(pixels.data(),0,error),error);
 check(pixels[corner]==0&&pixels[corner+2]==255,"schema 86 draws the opaque layer at index 128 on top");
 check(engine.loadSceneData(bundle(denseManifest(86,256)),error),error);
 liveshell_layers::PreparedScene prepared;
 check(engine.prepareScene(prepared,320,180,0,error),error);
 check(prepared.layers.size()==256&&prepared.layers.front().asset==0&&prepared.layers.back().asset==1,
  "the prepared scene retains all 256 layers in source order");
 check(!engine.load(bundle(denseManifest(86,257)),error)&&error=="Scene layer limit",
  "schema 86 rejects a 257-layer scene at the manifest limit");
 std::puts("Scene bundle hierarchy, animation, candidate recovery and layer limit checks passed.");
}
