// Version-8 shake bundle parsing, data texture branches, candidate recovery.
#include "../src/liveshell_content.hpp"
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
using Frame=std::array<uint8_t,320*180*4>;
static void check(bool ok,const std::string& why){if(!ok){std::fprintf(stderr,"FAIL: %s\n",why.c_str());std::exit(1);}}
static std::string changed(std::string text,const std::string& from,const std::string& to){auto at=text.find(from);check(at!=std::string::npos,"fixture replacement");text.replace(at,from.size(),to);return text;}
static std::string manifest(){return R"({"version":8,"type":"scene","title":"Shake fixture","width":320,"height":180,"assets":[{"name":"color","offset":0,"length":16,"width":4,"height":1},{"name":"flow","offset":16,"length":4,"width":1,"height":1,"role":"data"},{"name":"mask","offset":20,"length":4,"width":1,"height":1,"role":"data"},{"name":"phase","offset":24,"length":8,"width":2,"height":1,"role":"data"}],"scene":{"width":4,"height":1,"clearcolor":[0,0,0,1],"nodes":[],"layers":[{"asset":0,"x":2,"y":0.5,"width":4,"height":1,"blend":"copy","effects":[{"type":"shake","speed":1,"strength":0.5,"flow":1}]}]}})";}
static std::string bundle(const std::string& json){const char* path="work/content-host/shake-check.lsw";FILE* f=std::fopen(path,"wb");check(f!=nullptr,"fixture file");std::fwrite("LSWALL01",1,8,f);const uint32_t n=uint32_t(json.size());for(int i=0;i<4;i++)std::fputc((n>>(8*i))&255,f);std::fwrite(json.data(),1,json.size(),f);const uint8_t pixels[]={10,20,240,255,60,20,190,255,110,20,140,255,160,20,90,255,255,127,0,0,255,0,0,0,64,0,0,0,255,0,0,255};std::fwrite(pixels,1,sizeof(pixels),f);check(std::fclose(f)==0,"fixture close");return path;}
int main(int argc,char** argv){
 liveshell_content::Engine engine;std::string error;Frame pixels{};constexpr double pi=3.14159265358979323846;
 const auto render=[&](double time){check(engine.render(pixels.data(),time,error),error);};
 const auto first=[&](double time,int red){render(time);check(std::abs(int(pixels[0])-red)<=1&&pixels[1]==20&&pixels[3]==255,"expected shake edge pixel");};
 if(argc==2){check(engine.load(argv[1],error),error);first(0,10);first(pi/2,60);std::puts("Authored source TEX -> importer -> native shake pixel checks passed.");return 0;}
 check(engine.load(bundle(manifest()),error),error);first(0,10);first(pi/2,60);first(-pi/2,10);
 const auto reverse=changed(manifest(),"\"flow\":1","\"flow\":1,\"bounds\":[1,0]");
 check(engine.load(bundle(reverse),error),error);first(pi/2,10);first(-pi/2,60);
 const auto masked=changed(manifest(),"\"flow\":1","\"flow\":1,\"mask\":2,\"maskUvScale\":[1,1]");check(engine.load(bundle(masked),error),error);first(pi/2,60);
 const auto phase=changed(manifest(),"\"flow\":1","\"flow\":1,\"timeOffset\":3,\"flowUvScale\":[0.5,1]");check(engine.load(bundle(phase),error),error);first(pi/2-64.0/255*2*pi,60);
 const auto animated=changed(manifest(),"\"flow\":1","\"flow\":1,\"flowFrames\":[{\"asset\":1,\"duration\":0.25},{\"asset\":1,\"duration\":0.75}],\"flowAnimationRate\":2,\"maskFrames\":[{\"asset\":2,\"duration\":1}],\"timeOffsetFrames\":[{\"asset\":3,\"duration\":1}]");check(engine.load(bundle(animated),error),error);render(0);
 check(engine.load(bundle(manifest()),error),error);first(pi/2,60);
 const auto reject=[&](const std::string& invalid){check(!engine.load(bundle(invalid),error),"invalid shake candidate must reject: "+invalid);check(!error.empty(),"candidate error");first(pi/2,60);};
 reject(changed(manifest(),"\"version\":8","\"version\":7"));
 reject(changed(manifest(),"\"version\":8","\"version\":"+std::to_string(liveshell_content::maxManifestVersion+1)));
 for(const std::string& property:{"\"speed\":null","\"speed\":\"1\"","\"speed\":1e999","\"strength\":false","\"strength\":1e999","\"friction\":[1]","\"friction\":[1,\"1\"]","\"friction\":[-1,1]","\"friction\":[1,17]","\"bounds\":[1,1]","\"bounds\":[1e-19,0]","\"bounds\":[0,1e-19]","\"noise\":1","\"noise\":\"false\"","\"direction\":-1","\"direction\":3","\"direction\":0.5","\"direction\":\"0\""})reject(changed(manifest(),"\"speed\":1,\"strength\":0.5",property));
 for(const char* field:{"flow","mask","timeOffset"})for(const char* value:{"-2","4","1.5","null","\"1\""})reject(changed(manifest(),"\"flow\":1",std::string("\"")+field+"\":"+value));
 for(const char* field:{"flowUvScale","maskUvScale"})for(const char* value:{"[0,1]","[-1,1]","[1]","[\"1\",1]","[1e999,1]"})reject(changed(manifest(),"\"flow\":1",std::string("\"")+field+"\":"+value));
 reject(changed(manifest(),"\"flow\":1","\"flow\":1,\"timeOffsetUvScale\":[0.5,1]"));
 for(const char* stem:{"flow","mask","timeOffset"}){
  for(const char* value:{"-1","null","\"1\"","1e999"})reject(changed(manifest(),"\"flow\":1",std::string("\"flow\":1,\"")+stem+"AnimationRate\":"+value));
  for(const char* value:{"[null]","[{\"asset\":1,\"duration\":0}]","[{\"asset\":1,\"duration\":1},{\"asset\":4,\"duration\":1}]","[{\"asset\":1,\"duration\":1},{\"asset\":1,\"duration\":\"1\"}]"})reject(changed(manifest(),"\"flow\":1",std::string("\"flow\":1,\"")+stem+"Frames\":"+value));
 }
 for(const char* type:{"opacity","waterwaves","pulse","spin"}){reject(changed(manifest(),"\"type\":\"shake\"",std::string("\"type\":\"")+type+"\""));reject(changed(changed(manifest(),"\"flow\":1","\"maskUvScale\":[0.5,1]"),"\"type\":\"shake\"",std::string("\"type\":\"")+type+"\""));}
 check(engine.load(bundle(changed(manifest(),"\"flow\":1","\"flow\":-1")),error),error);first(pi/2,10);
 check(engine.load(bundle(changed(manifest(),"\"strength\":0.5","\"strength\":0")),error),error);first(pi/2,10);
 std::puts("Shake bundle fields, data coordinates and candidate recovery checks passed.");
}
