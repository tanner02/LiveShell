// Version-6 bundle parsing, data-channel resizing, and failed-load recovery.
#include "../src/liveshell_content.hpp"
#include <array>
#include <cstdio>
#include <cstdlib>
#include <string>
using Frame=std::array<uint8_t,320*180*4>;
static void check(bool ok,const std::string& why){if(!ok){std::fprintf(stderr,"FAIL: %s\n",why.c_str());std::exit(1);}}
static std::string manifest(){return R"({"version":6,"type":"scene","title":"Opacity fixture","width":320,"height":180,"assets":[{"name":"color","offset":0,"length":4,"width":1,"height":1},{"name":"mask","offset":4,"length":921600,"width":640,"height":360,"role":"data"},{"name":"black","offset":921604,"length":4,"width":1,"height":1,"role":"data"}],"scene":{"width":4,"height":4,"clearcolor":[0,0,0,1],"nodes":[],"layers":[{"asset":0,"x":2,"y":2,"width":4,"height":4,"blend":"source-over","effects":[{"type":"opacity","alpha":1,"mask":1,"maskFrames":[{"asset":1,"duration":0.25},{"asset":2,"duration":0.75}]}]}]}})";}
static std::string changed(std::string text,const std::string& before,const std::string& after){auto at=text.find(before);check(at!=std::string::npos,"fixture replacement");text.replace(at,before.size(),after);return text;}
static std::string bundle(const std::string& json){
 const char* path="work/content-host/opacity-check.lsw";FILE* f=std::fopen(path,"wb");check(f!=nullptr,"fixture file");
 std::fwrite("LSWALL01",1,8,f);const uint32_t n=uint32_t(json.size());for(int i=0;i<4;i++)std::fputc((n>>(8*i))&255,f);std::fwrite(json.data(),1,json.size(),f);
 const uint8_t source[]={200,100,60,255},mask[]={128,255,255,0},black[]={0,255,255,255};
 std::fwrite(source,1,4,f);for(int i=0;i<640*360;i++)std::fwrite(mask,1,4,f);std::fwrite(black,1,4,f);check(std::fclose(f)==0,"fixture close");return path;
}
int main(int argc,char** argv){
 liveshell_content::Engine engine;std::string error;Frame pixels{};
 const auto sample=[&](double time,int r,int g,int b){check(engine.render(pixels.data(),time,error),error);for(size_t at=0;at<pixels.size();at+=4)check(pixels[at]==r&&pixels[at+1]==g&&pixels[at+2]==b&&pixels[at+3]==255,"expected opacity frame");};
 if(argc==2){
  check(engine.load(argv[1],error),error);sample(0,0,0,0);sample(1,50,25,15);sample(2,100,50,30);sample(3,151,75,45);sample(4,200,100,60);sample(7,50,25,15);sample(8,0,0,0);
  std::puts("Authored source TEX -> importer -> native opacity pipeline checks passed.");return 0;
 }
 check(engine.load(bundle(manifest()),error),error);sample(0,100,50,30);sample(.249,100,50,30);sample(.25,0,0,0);sample(1,100,50,30);sample(-.25,0,0,0);
 // A mask's red data survives downsampling even where its alpha is zero.
 // Ordinary color assets retain their existing premultiplied resize behavior.
 check(engine.load(bundle(changed(manifest(),"\"role\":\"data\"","\"role\":\"color\"")),error),error);sample(0,0,0,0);
 check(engine.load(bundle(manifest()),error),error);sample(0,100,50,30);
 for(const auto& invalid:{changed(manifest(),"\"version\":6","\"version\":17"),changed(manifest(),"\"version\":6","\"version\":5"),
     changed(manifest(),"\"role\":\"data\"","\"role\":\"unknown\""),changed(manifest(),"\"mask\":1","\"mask\":1.5"),
     changed(manifest(),"\"alpha\":1","\"alpha\":1e999"),changed(manifest(),"\"alpha\":1","\"alpha\":null"),changed(manifest(),"\"mask\":1","\"mask\":1e999"),changed(manifest(),"\"duration\":0.75","\"duration\":0"),
     changed(manifest(),"\"asset\":2,\"duration\":0.75","\"asset\":3,\"duration\":0.75"),
     changed(manifest(),"\"maskFrames\":[{\"asset\":1,\"duration\":0.25},{\"asset\":2,\"duration\":0.75}]","\"maskFrames\":{}"),
     changed(manifest(),"\"maskFrames\":[{\"asset\":1,\"duration\":0.25},{\"asset\":2,\"duration\":0.75}]","\"maskFrames\":[null]"),
     changed(manifest(),"\"mask\":1","\"mask\":1,\"maskAnimationRate\":-1"),changed(manifest(),"\"type\":\"opacity\"","\"type\":\"pulse\"")}){
  check(!engine.load(bundle(invalid),error),"invalid opacity candidate must reject");sample(0,100,50,30);
 }
 auto unmasked=changed(manifest(),"\"alpha\":1,\"mask\":1,\"maskFrames\":[{\"asset\":1,\"duration\":0.25},{\"asset\":2,\"duration\":0.75}]","\"alpha\":0.25");
 check(engine.load(bundle(unmasked),error),error);sample(0,50,25,15);
 // Legacy version cannot silently acquire the new operation, even with color assets.
 auto legacy=changed(unmasked,"\"version\":6","\"version\":5");
 for(int i=0;i<2;i++)legacy=changed(legacy,",\"role\":\"data\"","");
 check(!engine.load(bundle(legacy),error),"opacity version gate");sample(0,50,25,15);
 check(engine.load(bundle(manifest()),error),error);sample(0,100,50,30);
 std::puts("Opacity bundle, data resizing, animation and candidate recovery checks passed.");
}
