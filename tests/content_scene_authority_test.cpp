// One authoritative SceneScript tick, multiple consumers, immutable asset-only role.
#include "../src/liveshell_content.hpp"
#include "../src/liveshell_layers.hpp"
#include <array>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <string>
#include <vector>
static void check(bool ok,const std::string& why){if(!ok){std::fprintf(stderr,"FAIL %s\n",why.c_str());std::exit(1);}}
static std::string quote(const std::string& input){std::string out="\"";for(char c:input){if(c=='\\'||c=='\"')out+='\\';out+=c;}return out+'\"';}
static std::string change(std::string text,const std::string& from,const std::string& to){const auto at=text.find(from);check(at!=std::string::npos,"replacement");text.replace(at,from.size(),to);return text;}
struct Bundle {
 std::string path;
 Bundle(const std::string& folder,const std::string& json,const std::vector<uint8_t>& pixels){
  static unsigned next=0;path=folder+"/authority-case-"+std::to_string(++next)+".lsw";
  auto* f=std::fopen(path.c_str(),"wb");check(f,"open fixture");check(std::fwrite("LSWALL01",1,8,f)==8,"magic");
  const auto n=uint32_t(json.size());for(int i=0;i<4;++i)std::fputc((n>>(i*8))&255,f);
  check(std::fwrite(json.data(),1,json.size(),f)==json.size(),"JSON");check(std::fwrite(pixels.data(),1,pixels.size(),f)==pixels.size(),"pixels");check(std::fclose(f)==0,"close fixture");
 }
 ~Bundle(){std::remove(path.c_str());}
};
static std::string counter(bool data){
 std::string s="let ticks=0;export function init(v){";
 s+=data?"if(typeof __ls_new!=='undefined')throw Error('Canvas exposure');":"const a=__ls_size(__ls_asset('color'));if(a[0]!==320||a[1]!==160)throw Error('proxy changed');";
 return s+"return v;}export function update(v){return new Vec3(++ticks,engine.runtime,0);}";
}
static std::string manifest(const std::string& source){return std::string(R"({"version":8,"type":"scene","title":"Authority","width":320,"height":180,"assets":[{"name":"color","offset":0,"length":1280000,"width":800,"height":400},{"name":"map","role":"data","offset":1280000,"length":1280000,"width":800,"height":400}],"scene":{"width":4,"height":4,"clearcolor":[0,0,0,1],"nodes":[{"id":100,"parent":-1,"x":0,"y":2}],"puppets":[{"vertices":[[-0.4,-0.4,0,1,0,1,-1,-1,0.25,0.75,0,0],[0.4,-0.4,1,1,0,1,-1,-1,0.25,0.75,0,0],[0,0.4,0.5,0,0,1,-1,-1,0.25,0.75,0,0]],"indices":[0,1,2],"bones":[{"parent":-1,"bind":[1,0,0,1,0,0]},{"parent":0,"bind":[1,0,0,1,0,0]}],"clips":[{"id":7,"name":"move","mode":"single","fps":1,"frameCount":1,"samples":[[0,0,0,1,1],[0,0,0,1,1],[0.1,0,0,1,1],[0,0.2,0,1,1]]}]}],"layers":[{"asset":0,"node":0,"puppet":0,"puppetAnimations":[{"clip":0,"rate":1,"blend":1,"visible":true,"additive":false}],"width":1,"height":1,"blend":"source-over","effects":[{"type":"opacity","alpha":0.8,"mask":1}]}],"scripting":{"objects":[{"node":0,"id":100,"name":"counter","parent":-1,"origin":[0,2,0],"scale":[1,1,1],"angles":[0,0,0],"visible":true,"alpha":1,"color":[1,1,1],"size":[1,1],"nativeLayer":0}],"modules":[{"name":"counter.js","source":)")+quote(source)+R"(}],"bindings":[{"node":0,"owner":"layer","property":"origin","module":"counter.js","overrides":{}}],"users":[],"userProperties":{}}}})";}
static void sameDrawState(const liveshell_layers::PreparedScene& a,const liveshell_layers::PreparedScene& b){
 check(a.outputWidth==b.outputWidth&&a.outputHeight==b.outputHeight&&a.authoredWidth==b.authoredWidth&&a.authoredHeight==b.authoredHeight&&a.effectTime==b.effectTime&&a.clearcolor==b.clearcolor,"prepared dimensions/time");
 check(a.layers.size()==1&&b.layers.size()==1,"one layer");const auto& x=a.layers[0];const auto& y=b.layers[0];
 check(x.x==y.x&&x.y==y.y&&x.scaleX==y.scaleX&&x.scaleY==y.scaleY&&x.angle==y.angle&&x.alpha==y.alpha&&x.color==y.color&&x.asset==y.asset&&x.blend==y.blend&&x.puppet==y.puppet&&x.visible==y.visible,"draw layer state");
 check(x.effects.size()==1&&y.effects.size()==1&&x.effects[0].mask==y.effects[0].mask&&x.effects[0].alpha==y.effects[0].alpha,"resolved effects");
 check(a.geometry[0].indices==b.geometry[0].indices&&a.geometry[0].vertices.size()==b.geometry[0].vertices.size(),"mesh spans");
 for(size_t i=0;i<a.geometry[0].vertices.size();++i){const auto& v=a.geometry[0].vertices[i];const auto& w=b.geometry[0].vertices[i];check(v.x==w.x&&v.y==w.y&&v.u==w.u&&v.v==w.v,"proxy/full prepared XYUV byte-value equality");}
}
int main(int argc,char**argv){
 check(argc==2,"own scratch path");const std::string folder=argv[1];using liveshell_layers::PreparedScene;
 std::vector<uint8_t> pixels(2560000);for(size_t i=0;i<pixels.size();++i)pixels[i]=uint8_t((i*17+i/19)%256);
 Bundle proxyFixture(folder,manifest(counter(false)),pixels),dataFixture(folder,manifest(counter(true)),pixels);
 liveshell_content::Engine proxy,data;std::string error;std::array<uint8_t,320*180*4> frame{};
 check(proxy.load(proxyFixture.path,error),error);check(data.loadSceneData(dataFixture.path,error),error);
 check(proxy.sceneAssetCount()==2&&data.sceneAssetCount()==2,"proxy and data retain identical indexed counts");
 PreparedScene p,q;check(proxy.prepareCurrentScene(p,1920,1080,0,error),error);check(p.layers[0].x==0,"current prepare does not tick init state");
 check(proxy.evaluateScene(.5,error),error);check(data.evaluateScene(.5,error),error);
 check(proxy.prepareCurrentScene(p,1920,1080,.5,error),error);check(data.prepareCurrentScene(q,1920,1080,.5,error),error);
 sameDrawState(p,q);check(p.layers[0].x==1&&p.layers[0].y==.5,"one authoritative tick");
 check(p.scratchBytes==320*160*4&&q.scratchBytes==800*400*4,"CPU proxies/full scratch preserved");
 check(proxy.sceneAssets().empty(),"normal API keeps proxy assets private");
 for(int i=0;i<3;++i){check(proxy.renderCurrentScene(frame.data(),.5,error),error);check(proxy.prepareCurrentScene(p,1920,1080,.5,error),error);check(p.layers[0].x==1,"prepare/render current never retick");}
 check(proxy.render(frame.data(),.75,error),error);check(proxy.prepareCurrentScene(p,1920,1080,.75,error),error);check(p.layers[0].x==2&&p.layers[0].y==.75,"legacy render ticks exactly once");
 check(!proxy.prepareScene(p,320,180,.75,error),"legacy prepare remains data-only");
 check(!proxy.evaluateScene(std::numeric_limits<double>::quiet_NaN(),error),"bad evaluate time");
 const auto output=frame;check(!proxy.renderCurrentScene(nullptr,.75,error),"null target");check(!data.renderCurrentScene(frame.data(),.75,error)&&frame==output,"data current render rejected unchanged");
 p.outputWidth=77;check(!proxy.prepareCurrentScene(p,0,180,.75,error)&&p.outputWidth==77,"bad current dimensions preserve output");
 check(proxy.prepareCurrentScene(p,1920,1080,.75,error),error);check(p.layers[0].x==2,"invalid/current calls did not tick");
 check(data.prepareScene(q,640,360,.75,error),error);check(q.layers[0].x==2,"legacy data prepare ticks once");
 check(data.prepareCurrentScene(q,640,360,.75,error),error);check(q.layers[0].x==2,"data current prepare no tick");
 const std::string throwing="throw Error('AUTHORED_MODULE');export function init(){throw Error('INIT');}export function update(){throw Error('UPDATE');}export function destroy(){throw Error('DESTROY');}";
 Bundle throwingFixture(folder,manifest(throwing),pixels);liveshell_content::Engine assets;
 check(assets.loadSceneAssets(throwingFixture.path,error)&&error.empty(),"asset-only never evaluates authored module/init");
 const auto& list=assets.sceneAssets();check(list.size()==2&&assets.sceneAssetCount()==2,"full asset count");const auto* pointers=list.data();const auto* first=list[0];
 for(size_t i=0;i<2;++i){check(list[i]->width==800&&list[i]->height==400,"asset-only full dimensions");check(list[i]->pixels==std::vector<uint8_t>(pixels.begin()+i*1280000,pixels.begin()+(i+1)*1280000),"immutable original RGBA including transparent RGB/data");}
 p.outputWidth=77;frame.fill(93);const auto unchanged=frame;
 check(!assets.evaluateScene(1,error),"asset-only update forbidden");
 check(!assets.prepareScene(p,320,180,1,error)&&p.outputWidth==77,"asset-only legacy prepare forbidden");
 check(!assets.prepareCurrentScene(p,320,180,1,error)&&p.outputWidth==77,"asset-only current prepare forbidden");
 check(!assets.render(frame.data(),1,error)&&frame==unchanged,"asset-only legacy render forbidden");
 check(!assets.renderCurrentScene(frame.data(),1,error)&&frame==unchanged,"asset-only current render forbidden");
 check(assets.sceneAssets().data()==pointers&&assets.sceneAssets()[0]==first,"forbidden operations preserve assets");
 for(const auto& bad:{change(manifest(throwing),"\"width\":800","\"width\":9999"),change(manifest(throwing),"\"type\":\"scene\"","\"type\":\"web\""),change(manifest(throwing),"\"scene\":{","\"unused\":{")}){
  Bundle candidate(folder,bad,pixels);check(!assets.loadSceneAssets(candidate.path,error),"invalid asset-only candidate rejects");check(assets.sceneAssets().data()==pointers&&assets.sceneAssets()[0]==first,"asset-only failure preserves old pointers");
  check(!proxy.loadSceneAssets(candidate.path,error),"failed role change preserves normal evaluator");
 }
 check(proxy.evaluateScene(1,error)&&error.empty(),error);check(proxy.prepareCurrentScene(p,320,180,1,error),error);check(p.layers[0].x==3,"failed candidates preserve original stateful evaluator");
 check(!data.loadSceneData(throwingFixture.path,error),"control: legacy data evaluates throwing module");
 check(data.prepareScene(q,320,180,1,error),error);check(q.layers[0].x==3,"failed legacy load preserves prior counter");
 // Asset-only validates the scene container, not unused models/scene content.
 Bundle unused(folder,R"({"version":8,"type":"scene","width":320,"height":180,"assets":[{"name":"color","offset":0,"length":1280000,"width":800,"height":400}],"scene":{"puppets":"not models","nodes":null,"scripting":{"modules":"unused"}}})",pixels);
 check(assets.loadSceneAssets(unused.path,error),error);check(assets.sceneAssets().size()==1,"unused scene content not parsed");
 assets.clear();check(assets.sceneAssets().empty()&&assets.sceneAssetCount()==0,"asset-only clear invokes no authored destroy");
 liveshell_content::Engine empty;check(!empty.evaluateScene(0,error)&&!empty.prepareCurrentScene(p,320,180,0,error)&&!empty.renderCurrentScene(frame.data(),0,error),"empty API errors");
 std::puts("Scene authoritative evaluation/current consumers, asset-only isolation, full RGBA, proxy geometry and legacy APIs passed.");
}
