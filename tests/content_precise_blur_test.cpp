#include "../src/liveshell_content.hpp"
#include "../src/liveshell_layers.hpp"
#include <array>
#include <cstdio>
#include <cstdlib>
#include <iomanip>
#include <sstream>
#include <unistd.h>
namespace {
using Byte=std::uint8_t;
enum class K { Three=3, Seven=7, Thirteen=13 };
std::size_t checks=0,comparisons=0,cases=0,rejections=0;
void check(bool good,const std::string& why){++checks;if(!good){std::fprintf(stderr,"scaled_content FAIL case=%zu: %s\n",cases,why.c_str());std::exit(1);}}
struct Bundle {
 std::string path;
 Bundle(const std::string& json,const std::vector<Byte>& pixels){
  char name[]="/tmp/liveshell-scaled-content-XXXXXXXX";const int fd=mkstemp(name);check(fd>=0,"mkstemp");path=name;
  FILE* f=fdopen(fd,"wb");check(f!=nullptr,"fdopen");check(std::fwrite("LSWALL01",1,8,f)==8,"magic");
  const auto n=static_cast<std::uint32_t>(json.size());for(unsigned shift=0;shift<32;shift+=8)check(std::fputc((n>>shift)&255,f)!=EOF,"length");
  check(std::fwrite(json.data(),1,json.size(),f)==json.size(),"manifest");check(std::fwrite(pixels.data(),1,pixels.size(),f)==pixels.size(),"raster");check(std::fclose(f)==0,"close");
 }
 ~Bundle(){std::remove(path.c_str());}
 Bundle(const Bundle&)=delete;Bundle& operator=(const Bundle&)=delete;
};
std::string scalar(double x){std::ostringstream s;s<<std::setprecision(17)<<x;return s.str();}
std::string effect(int k,double x,double y){return "{\"type\":\"blurprecise\",\"kernel\":"+std::to_string(k)+",\"scale\":["+scalar(x)+","+scalar(y)+"]}";}
std::string manifest(const std::string& version,const std::string& fx,bool script=false,bool badModel=false){
 const std::string scripting=script?R"(,"scripting":{"objects":[{"node":0,"id":77,"name":"Owner","parent":-1,"origin":[0,0,0],"scale":[1,1,1],"angles":[0,0,0],"visible":true,"alpha":1,"color":[1,1,1],"size":[7,5],"nativeLayer":0}],"modules":[{"name":"canary.js","source":"throw Error('BAD_SCRIPT_RAN'); export default 1;"}],"bindings":[{"owner":"layer","node":0,"property":"alpha","module":"canary.js","overrides":{}}],"users":[],"animations":[],"userProperties":{}})":"";
 return "{\"version\":"+version+R"(,"type":"scene","title":"Scaled baseline","width":320,"height":180,"assets":[{"name":"original","offset":0,"length":140,"width":7,"height":5}],"scene":{"width":7,"height":5,"clearcolor":[0.13,0.21,0.37,0.43],"nodes":)"+(badModel?"\"bad model\"":"[{\"parent\":-1}]")+",\"layers\":"+(badModel?"\"bad model\"":std::string(R"([{"node":0,"asset":0,"x":3.5,"y":2.5,"width":7,"height":5,"blend":"source-over","effects":[)")+fx+"]}]")+scripting+"}}";
}
using Frame=std::array<Byte,320*180*4>;
Frame frame(liveshell_content::Engine& e){Frame out{};std::string error;check(e.render(out.data(),.7,error),error);return out;}
void compare(const Frame& a,const Frame& b){for(std::size_t i=0;i<a.size();++i){++comparisons;if(a[i]!=b[i]){std::fprintf(stderr,"byte=%zu actual=%u expected=%u\n",i,a[i],b[i]);check(false,"full320x180 exact RGBA");}}}
void fields(liveshell_content::Engine& e,int kernel,double x,double y,bool old=false){std::string error;liveshell_layers::PreparedScene p;check(e.evaluateScene(.7,error),error);check(e.prepareCurrentScene(p,320,180,.7,error),error);check(p.layers.size()==1&&p.layers[0].effects.size()==1,"one retained effect");const auto& fx=p.layers[0].effects[0];check(fx.type==(old?"blurprecise3":"blurprecise"),"retained distinct type");check(fx.blurKernel==kernel&&fx.blurScale==std::array<double,2>{x,y},"exact retained fields");check(liveshell_layers::plain_blur_controls(fx),"plain generic controls");}
std::vector<double> oracle(const std::vector<double>& src,int w,int h,K k,bool horizontal,double scale,int mutant=0,bool quant=true) {
    std::vector<double> offsets,weights;
    if(k==K::Three) { offsets={1,0,-1}; weights={.25,.5,.25}; }
    else if(k==K::Seven) { offsets={2.3515644035337887,.469433779698372,-1.4091998770852121,-3}; weights={.2028175528299753,.4044856614512112,.3213933537319605,.0713034319868530}; }
    else { offsets={0,1.4091998770852122,-1.4091998770852122,3.2979348079914822,-3.2979348079914822,5.2062900776825969,-5.2062900776825969}; weights={.1976406528809576,.2959855056006557,.2959855056006557,.0935333619980593,.0935333619980593,.0116608059608062,.0116608059608062}; }
    std::vector<double> out(src.size());
    const int length=horizontal?w:h;
    for(int y=0;y<h;++y) for(int x=0;x<w;++x) for(int c=0;c<4;++c) {
        double sum=0;
        for(std::size_t t=0;t<offsets.size();++t) {
            double q=(horizontal?x:y)+offsets[t]*scale;
            if(mutant!=2) q=std::max(0.,std::min(static_cast<double>(length-1),q));
            int base=static_cast<int>(std::floor(q)); double f=q-base;
            if(mutant==1) { base=static_cast<int>(std::floor(q+.5)); f=0; }
            double sample=0;
            for(int neighbor=0;neighbor<2;++neighbor) {
                int index=base+neighbor;
                if(mutant==2) index=(index%length+length)%length;
                else index=std::max(0,std::min(length-1,index));
                sample+=src[static_cast<std::size_t>(((horizontal?y:index)*w+(horizontal?index:x))*4+c)]*(neighbor?f:1-f);
            }
            sum+=sample*weights[t];
        }
        out[static_cast<std::size_t>((y*w+x)*4+c)]=quant?std::max(0.,std::min(255.,std::floor(sum+.5))):sum;
    }
    return out;
}

} // namespace
int main(){
 std::string error;std::uint32_t rng=0x391abc;std::vector<Byte> baseline(140);
 const std::array<double,8> scales={.01,.25,.5,1.,1.27,1.41,1.55,2.};
 for(int kernel:{3,7,13})for(std::size_t scale=0;scale<scales.size();++scale)for(int pattern=0;pattern<3;++pattern){
  ++cases;std::vector<Byte> pixels(140);for(std::size_t i=0;i<pixels.size();++i){rng=rng*1664525u+1013904223u;pixels[i]=static_cast<Byte>(rng>>24);if(pattern==1&&i%4==3)pixels[i]=0;if(pattern==2)pixels[i]=i/4==17?255:0;}
  baseline=pixels;const double x=scales[scale],y=scales[(scale+3)%scales.size()];
  Bundle actualBundle(manifest("14",effect(kernel,x,y)),pixels);liveshell_content::Engine actual,data,expected;
  check(actual.load(actualBundle.path,error),error);fields(actual,kernel,x,y);
  const auto original=std::vector<double>(pixels.begin(),pixels.end());const auto values=oracle(oracle(original,7,5,static_cast<K>(kernel),true,x),7,5,static_cast<K>(kernel),false,y);
  std::vector<Byte> filtered(140);for(std::size_t i=0;i<filtered.size();++i)filtered[i]=static_cast<Byte>(values[i]);
  Bundle expectedBundle(manifest("9",""),filtered);check(expected.load(expectedBundle.path,error),error);compare(frame(actual),frame(expected));
  check(data.loadSceneData(actualBundle.path,error),error);check(data.sceneAssets().size()==1&&data.sceneAssets()[0]->pixels==pixels,"SceneData owns original raster, unfiltered");
  liveshell_layers::PreparedScene prepared;check(data.prepareScene(prepared,320,180,.7,error),error);check(prepared.layers[0].effects[0].blurKernel==kernel&&prepared.layers[0].effects[0].blurScale==std::array<double,2>{x,y},"SceneData parameters");
  check(data.sceneAssets()[0]->pixels==pixels,"preparation preserves original SceneData pixels");
 }
 const std::string validEffect=effect(13,1.41,.5);Bundle valid(manifest("14",validEffect),baseline);liveshell_content::Engine engine,data;
 check(engine.load(valid.path,error),error);const Frame heldFrame=frame(engine);check(data.loadSceneData(valid.path,error),error);
 const auto* owners=data.sceneAssets().data();const auto* first=data.sceneAssets()[0];const auto heldPixels=first->pixels;
 const auto refuse=[&](const std::string& json){
  std::string candidate=json;const auto title=candidate.find("Scaled baseline");check(title!=std::string::npos,"candidate title fixture");candidate.replace(title,15,"Rejected candidate");
  Bundle bad(candidate,baseline);check(!engine.load(bad.path,error),"invalid candidate rejected");check(!error.empty()&&error.find("BAD_SCRIPT_RAN")==std::string::npos,"schema/header rejects before candidate module canary");
  check(engine.title()=="Scaled baseline","normal Engine title retained");compare(frame(engine),heldFrame);fields(engine,13,1.41,.5);
  check(!data.loadSceneData(bad.path,error),"SceneData invalid rejected");check(!error.empty()&&error.find("BAD_SCRIPT_RAN")==std::string::npos,"SceneData schema/header before module");
  check(data.sceneAssets().data()==owners&&data.sceneAssets()[0]==first&&first->pixels==heldPixels,"exact original asset ownership retained");
  liveshell_layers::PreparedScene p;check(data.prepareScene(p,320,180,.7,error),error);check(p.layers[0].effects[0].blurKernel==13&&p.layers[0].effects[0].blurScale==std::array<double,2>{1.41,.5},"SceneData baseline parameters retained");++rejections;
 };
 for(const char* version:{"13","\"14\"","14.5","[14]"})refuse(manifest(version,validEffect,true));
 const auto nextVersion=std::to_string(liveshell_content::maxManifestVersion+1);
 refuse(manifest(nextVersion,validEffect,true));
 for(const char* bad:{R"({"type":["blurprecise"],"kernel":13,"scale":[1,1]})",R"({"type":"blurprecise","scale":[1,1]})",R"({"type":"blurprecise","kernel":13})",R"({"type":"blurprecise","kernel":"13","scale":[1,1]})",R"({"type":"blurprecise","kernel":7.5,"scale":[1,1]})",R"({"type":"blurprecise","kernel":2,"scale":[1,1]})",R"({"type":"blurprecise","kernel":true,"scale":[1,1]})"})refuse(manifest("14",bad,true));
 for(const char* key:{"alpha","mask","default","__proto__","unknown"})refuse(manifest("14",std::string("{\"type\":\"blurprecise\",\"kernel\":13,\"scale\":[1,1],\"")+key+"\":"+(std::string(key)=="mask"?"-1":"1")+"}",true));
 const std::string preserves=R"({"type":"blurprecise","kernel":13,"scale":[1.41,0.5],"preserveAlpha":true})";
 refuse(manifest("107",preserves,true));
 for(const char* invalid:{"false","1","null","\"true\""})
  refuse(manifest("108",std::string(R"({"type":"blurprecise","kernel":13,"scale":[1,1],"preserveAlpha":)")+invalid+"}",true));
 {
  Bundle source(manifest("108",preserves),baseline);
  liveshell_content::Engine actual,authority;
  check(actual.load(source.path,error),error);
  check(authority.loadSceneData(source.path,error),error);
  liveshell_layers::PreparedScene prepared;
  check(authority.prepareScene(prepared,320,180,.7,error),error);
  check(prepared.layers[0].effects[0].preserveBlurAlpha,"prepared alpha preservation");
  const std::vector<double> original(baseline.begin(),baseline.end());
  const auto values=oracle(oracle(original,7,5,K::Thirteen,true,1.41),7,5,K::Thirteen,false,.5);
  auto filtered=baseline;
  for(std::size_t i=0;i<filtered.size();++i)if(i%4!=3)filtered[i]=static_cast<Byte>(values[i]);
  Bundle expectedBundle(manifest("9",""),filtered);
  liveshell_content::Engine expected;
  check(expected.load(expectedBundle.path,error),error);
  compare(frame(actual),frame(expected));
 }
 for(const char* scale:{"\"1,1\"","[]","[1]","[1,1,1]","[\"1\",1]","[1,\"1\"]","[true,1]","[1,false]","[0.009,1]","[1,2.001]","[0,1]","[1,1e400]","[null,1]"})refuse(manifest("14",std::string("{\"type\":\"blurprecise\",\"kernel\":13,\"scale\":")+scale+"}",true));
 Bundle canary(manifest("14",validEffect,true),baseline);liveshell_content::Engine canaryEngine;check(!canaryEngine.load(canary.path,error)&&error.find("BAD_SCRIPT_RAN")!=std::string::npos,"valid schema reaches module canary");
 Bundle escaped(manifest("14",R"({"ty\u0070e":"blurprecise","\u006bernel":7,"sc\u0061le":[0.25,2]})"),baseline);check(engine.load(escaped.path,error),error);fields(engine,7,.25,2);
 const auto original=std::vector<double>(baseline.begin(),baseline.end());const auto oldValues=oracle(oracle(original,7,5,K::Three,true,1),7,5,K::Three,false,1);std::vector<Byte> oldFiltered(140);for(std::size_t i=0;i<140;++i)oldFiltered[i]=static_cast<Byte>(oldValues[i]);
 Bundle oldBundle(manifest("10",R"({"type":"blurprecise3"})"),baseline),oldGold(manifest("9",""),oldFiltered);liveshell_content::Engine old,gold;check(old.load(oldBundle.path,error),error);check(gold.load(oldGold.path,error),error);fields(old,13,1,1,true);compare(frame(old),frame(gold));
 Bundle assetOnly(manifest("14",validEffect,true,true),baseline);liveshell_content::Engine assets;check(assets.loadSceneAssets(assetOnly.path,error),error);check(assets.sceneAssets().size()==1&&assets.sceneAssets()[0]->pixels==baseline,"asset-only original raster");
 const auto* assetOwners=assets.sceneAssets().data();const auto* raster=assets.sceneAssets()[0];liveshell_layers::PreparedScene unused;check(!assets.evaluateScene(0,error)&&!assets.prepareScene(unused,320,180,0,error),"asset-only no scene VM/model");
 Bundle future(manifest(nextVersion,validEffect,true,true),baseline);check(!assets.loadSceneAssets(future.path,error),"asset-only future rejected");check(assets.sceneAssets().data()==assetOwners&&assets.sceneAssets()[0]==raster&&raster->pixels==baseline,"asset-only rejected candidate preserves exact ownership");
 std::printf("scaled_content PASS cases=%zu checks=%zu rejected_candidates=%zu exact_RGBA_comparisons=%zu\n",cases,checks,rejections,comparisons);
}
