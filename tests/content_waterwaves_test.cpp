// Waterwaves parsing, texture branches, and failed-candidate recovery. GPL-3.0.
#include "../src/liveshell_content.hpp"
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
using Frame=std::array<uint8_t,320*180*4>;
static void check(bool ok,const std::string& why){if(!ok){std::fprintf(stderr,"FAIL: %s\n",why.c_str());std::exit(1);}}
static std::string changed(std::string text,const std::string& from,const std::string& to){auto at=text.find(from);check(at!=std::string::npos,"fixture replacement");text.replace(at,from.size(),to);return text;}
static std::string manifest(){return R"({"version":7,"type":"scene","title":"Waterwaves fixture","width":320,"height":180,"assets":[{"name":"color","offset":0,"length":16,"width":4,"height":1},{"name":"mask","offset":16,"length":4,"width":1,"height":1,"role":"data"},{"name":"phase","offset":20,"length":8,"width":2,"height":1,"role":"data"}],"scene":{"width":4,"height":1,"clearcolor":[0,0,0,1],"nodes":[],"layers":[{"asset":0,"x":2,"y":0.5,"width":4,"height":1,"blend":"copy","effects":[{"type":"waterwaves","speed":1,"scale":0,"strength":0.5}]}]}})";}
static std::string bundle(const std::string& json){
 const char* path="work/content-host/waterwaves-check.lsw";FILE* f=std::fopen(path,"wb");check(f!=nullptr,"fixture file");
 std::fwrite("LSWALL01",1,8,f);const uint32_t n=uint32_t(json.size());for(int i=0;i<4;i++)std::fputc((n>>(8*i))&255,f);std::fwrite(json.data(),1,json.size(),f);
 const uint8_t pixels[]={10,20,240,255,60,20,190,255,110,20,140,255,160,20,90,255,255,0,0,0,0,255,255,255,64,0,0,0};
 std::fwrite(pixels,1,sizeof(pixels),f);check(std::fclose(f)==0,"fixture close");return path;
}
int main(int argc,char** argv){
 liveshell_content::Engine engine;std::string error;Frame pixels{};
 const auto render=[&](double time){check(engine.render(pixels.data(),time,error),error);};
 const auto first=[&](double time,int red){render(time);check(std::abs(int(pixels[0])-red)<=1&&pixels[1]==20&&pixels[3]==255,"expected wave edge pixel");};
 constexpr double pi=3.14159265358979323846;
 if(argc==2){
  check(engine.load(argv[1],error),error);first(pi/2,60);render(0);
  check(pixels[119*4]>=75&&pixels[119*4]<=82,"source pipeline retains phase-map padding and shared mask coordinates");
  std::puts("Authored source TEX -> importer -> native waterwaves pipeline checks passed.");return 0;
 }
 check(engine.load(bundle(manifest()),error),error);first(0,10);first(pi/2,60);
 const auto masked=changed(manifest(),"\"strength\":0.5","\"strength\":0.5,\"mask\":1");
 check(engine.load(bundle(masked),error),error);first(pi/2,60); // Red255, alpha0 mask.
 const auto phase=changed(manifest(),"\"strength\":0.5","\"strength\":0.5,\"timeOffset\":2,\"timeOffsetUvScale\":[0.5,1]");
 check(engine.load(bundle(phase),error),error);render(0);check(std::abs(int(pixels[119*4])-60)<=1,"phase UV scale retains logical zero region");
 check(engine.load(bundle(changed(phase,"[0.5,1]","[1,1]")),error),error);render(0);check(pixels[119*4]>=75,"phase padding red affects wave independently of alpha");
 const auto dual=changed(manifest(),"\"strength\":0.5","\"strength\":0.5,\"dualWaves\":true,\"speed2\":1,\"scale2\":0");
 check(engine.load(bundle(dual),error),error);first(pi/6,23);
 const auto perspective=changed(manifest(),"\"strength\":0.5","\"strength\":0.5,\"perspective\":true");
 check(engine.load(bundle(perspective),error),error);first(pi/2,60);
 const auto scalar=changed(manifest(),"\"strength\":0.5",
     "\"strength\":0,\"direction\":0.7853981633974483,\"perspectiveAmount\":0.5");
 check(!engine.load(bundle(scalar),error),"scalar perspective requires the newer manifest");
 const auto scalar109=changed(scalar,"\"version\":7","\"version\":109");
 check(engine.load(bundle(scalar109),error),error);first(pi/2,29);
 check(!engine.load(bundle(changed(scalar109,"\"perspectiveAmount\":0.5","\"perspectiveAmount\":null")),error),
     "scalar perspective must be numeric");
 check(!engine.load(bundle(changed(scalar109,"\"perspectiveAmount\":0.5","\"perspectiveAmount\":1e10")),error),
     "oversized scalar perspective must be rejected");
 first(pi/2,29);
 check(engine.load(bundle(perspective),error),error);
 for(const auto& invalid:{changed(manifest(),"\"version\":7","\"version\":"+
     std::to_string(liveshell_content::maxManifestVersion+1)),changed(manifest(),"\"version\":7","\"version\":6"),
     changed(manifest(),"\"speed\":1","\"speed\":1e999"),changed(manifest(),"\"scale\":0","\"scale\":null"),
     changed(manifest(),"\"strength\":0.5","\"strength\":0.5,\"exponent\":-1"),
     changed(dual,"\"dualWaves\":true","\"dualWaves\":1"),changed(perspective,"\"perspective\":true","\"perspective\":\"true\""),
     changed(perspective,"\"perspective\":true","\"perspective\":true,\"points\":[[0,0],[0,0],[0,0],[0,0]]"),
     changed(perspective,"\"perspective\":true","\"perspective\":true,\"points\":[[0,0]]"),
     changed(perspective,"\"perspective\":true","\"perspective\":true,\"points\":[[0,0],[1,0],[1,1],[0,1e999]]"),
     changed(phase,"[0.5,1]","[0,1]"),changed(phase,"[0.5,1]","[\"0.5\",1]"),
     changed(phase,"\"timeOffset\":2","\"timeOffset\":3"),changed(phase,"\"timeOffset\":2","\"timeOffset\":2.5"),
     changed(phase,"\"timeOffset\":2","\"timeOffset\":2,\"timeOffsetAnimationRate\":1e999"),
     changed(phase,"\"timeOffset\":2","\"timeOffset\":2,\"timeOffsetFrames\":[null]"),
     changed(phase,"\"timeOffset\":2","\"timeOffset\":2,\"timeOffsetFrames\":[{\"asset\":2,\"duration\":1},{\"asset\":3,\"duration\":1}]"),
     changed(phase,"\"type\":\"waterwaves\"","\"type\":\"opacity\"")}){
  check(!engine.load(bundle(invalid),error),"invalid waterwaves candidate must reject");first(pi/2,60);
 }
 check(engine.load(bundle(manifest()),error),error);first(0,10);
 std::puts("Waterwaves bundle fields, phase coordinates and candidate recovery checks passed.");
}
