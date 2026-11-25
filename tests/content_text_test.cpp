// Real Engine schema11 font/text validation, raw atlas extents and strong loads.
#include "../src/liveshell_content.hpp"
#include "../src/liveshell_layers.hpp"
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>
static unsigned checks=0;
static void check(bool v,const std::string& s){++checks;if(!v){std::fprintf(stderr,"FAIL %s\n",s.c_str());std::exit(1);}}
static std::string change(std::string s,const std::string& a,const std::string& b){auto p=s.find(a);check(p!=std::string::npos,"mutation found: "+a);s.replace(p,a.size(),b);return s;}
static const std::string glyph=R"({"code":65,"x":0,"y":0,"width":64,"height":16,"bearingX":0,"bearingY":16,"advance":64})";
static const std::string font=R"({"asset":0,"atlasWidth":640,"atlasHeight":16,"em":16,"ascent":16,"descent":0,"glyphs":[)"+glyph+R"(,{"code":32,"x":0,"y":0,"width":0,"height":0,"bearingX":0,"bearingY":0,"advance":32}]})";
static const std::string fields=R"("font":0,"text":"AA A","fontSizePx":16,"textPadding":2,"textHorizontal":"left","textVertical":"top")";
static std::string manifest(){return R"({"version":11,"type":"scene","title":"Text schema","width":320,"height":180,"assets":[{"name":"atlas","width":640,"height":16,"offset":0,"length":40960}],"scene":{"width":320,"height":180,"clearcolor":[0,0,0,1],"nodes":[],"fonts":[)"+font+R"(],"layers":[{"asset":0,"x":160,"y":90,"width":256,"height":64,"blend":"source-over",)"+fields+"}]}}";}
struct Bundle{std::string path;Bundle(const std::string& folder,const std::string& json,const std::vector<uint8_t>& pixels){static unsigned id=0;path=folder+"/text-"+std::to_string(++id)+".lsw";FILE*f=std::fopen(path.c_str(),"wb");check(f,"open");check(std::fwrite("LSWALL01",1,8,f)==8,"magic");uint32_t n=uint32_t(json.size());for(int i=0;i<4;++i)std::fputc((n>>(8*i))&255,f);check(std::fwrite(json.data(),1,json.size(),f)==json.size(),"json write");check(std::fwrite(pixels.data(),1,pixels.size(),f)==pixels.size(),"pixel write");check(std::fclose(f)==0,"close");}~Bundle(){std::remove(path.c_str());}};
static void unicodeText(const std::string& folder,std::vector<uint8_t> pixels){
 const auto first=change(glyph,"\"code\":65","\"code\":233");
 const auto second=change(change(glyph,"\"code\":65","\"code\":128640"),"\"x\":0","\"x\":64");
 for(int y=0;y<16;++y)for(int x=64;x<128;++x)pixels[(y*640+x)*4+3]=255;
 const auto version=change(manifest(),"\"version\":11","\"version\":111");
 const auto table=change(version,glyph,first+","+second);
 const auto unicode=change(table,"AA A",R"(\u00e9\ud83d\ude80)");
 std::string error;
 liveshell_content::Engine engine;
 liveshell_layers::PreparedScene prepared;
 Bundle good(folder,unicode,pixels);
 check(engine.loadSceneData(good.path,error),error);
 check(engine.prepareScene(prepared,320,180,0,error),error);
 check(prepared.geometry[0].vertices.size()==8&&prepared.geometry[0].vertices[4].u==0.1,
       "two Unicode scalars select two glyphs including a supplementary-plane glyph");
 const auto reject=[&](const std::string& candidate){
  Bundle b(folder,candidate,pixels);
  check(!engine.loadSceneData(b.path,error)&&!error.empty(),"reject invalid Unicode scene text");
  check(engine.prepareScene(prepared,320,180,0,error)&&prepared.geometry[0].vertices.size()==8,
        "invalid Unicode load preserves the prior scene");
 };
 reject(change(unicode,"\"version\":111","\"version\":110"));
 for(const char* invalid:{R"(\ud800)",R"(\u2028)",R"(\u0085)",R"(\u03a9)"})
  reject(change(unicode,R"(\u00e9\ud83d\ude80)",invalid));
 reject(change(unicode,"\"code\":128640","\"code\":233"));
 reject(change(unicode,"\"code\":128640","\"code\":55296"));
 std::string tooLong;
 for(int i=0;i<129;++i)tooLong+=R"(\ud83d\ude80)";
 reject(change(unicode,R"(\u00e9\ud83d\ude80)",tooLong));

 auto scripted=change(table,"AA A",R"(\u00e9)");
 scripted=change(scripted,"\"nodes\":[]",R"("nodes":[{"parent":-1,"x":160,"y":90}])");
 scripted=change(scripted,"\"asset\":0,\"x\":160,\"y\":90",R"("asset":0,"node":0,"x":0,"y":0)");
 scripted=change(scripted,"]}}",R"(],"scripting":{"objects":[{"node":0,"id":51,"name":"Text","parent":-1,"origin":[160,90,0],"scale":[1,1,1],"angles":[0,0,0],"visible":true,"alpha":1,"color":[1,1,1],"size":[256,64],"nativeLayer":0}],"modules":[{"name":"text.js","source":"let frame=0;export function update(){return ['\u00e9','\ud83d\ude80','\u03a9','\u00e9\ud83d\ude80'][Math.min(frame++,3)];}"}],"bindings":[{"owner":"layer","node":0,"property":"text","module":"text.js","overrides":{}}],"users":[],"userProperties":{}}}})");
 Bundle script(folder,scripted,pixels);
 check(engine.loadSceneData(script.path,error),error);
 const std::array<std::pair<std::size_t,double>,4> states{{{4,0},{4,.1},{4,.1},{8,0}}};
 for(std::size_t frame=0;frame<states.size();++frame){
  check(engine.prepareScene(prepared,320,180,double(frame+1),error),error);
  check(prepared.geometry[0].vertices.size()==states[frame].first&&prepared.geometry[0].vertices.front().u==states[frame].second,
        "SceneScript projects supported Unicode and retains the prior text for absent glyphs");
  const auto& diagnostics=engine.diagnostics();
  check((diagnostics.find("outside its atlas")!=std::string::npos)==(frame==2),"missing Unicode glyph diagnostic");
 }
}
static void anchoredText(const std::string& folder,const std::vector<uint8_t>& pixels){
 auto scene=change(manifest(),R"("version":11)",R"("version":130)");
 scene=change(scene,R"("nodes":[])",
       R"("camera":{"eye":[12,5,1],"center":[12,5,0],"up":[-1,0,0]},)"
       R"("parallax":{"amount":0.5,"delay":0,"influence":1},)"
       R"("nodes":[{"parent":-1,"x":100,"y":40,"angle":90,"scaleX":2,"scaleY":0.5,"parallaxDepth":[0.5,1]},{"parent":0,"x":10,"y":-40,"angle":-90}])");
 scene=change(scene,R"("asset":0,"x":160,"y":90)",R"("asset":0,"node":1,"x":0,"y":0)");
 const auto near=[](double a,double b){return std::abs(a-b)<1e-8;};
 const auto anchorField=[](const char* quoted){return std::string(R"(,"textAnchor":)")+quoted;};
 const auto anchored=[&](const char* quoted){return change(scene,fields,fields+anchorField(quoted));};
 liveshell_content::Engine engine;
 liveshell_layers::PreparedScene prepared;
 std::string error;
 const auto load=[&](const std::string& json){
  Bundle bundle(folder,json,pixels);
  check(engine.loadSceneData(bundle.path,error),error);
  check(engine.setScenePointer(.75,.25),"set non-neutral camera pointer");
 };
 const auto prepare=[&](int width,int height){
  check(engine.prepareScene(prepared,width,height,0,error),error);
  check(prepared.layers.size()==1&&prepared.geometry.size()==1,"one prepared text layer");
 };
 struct AnchorCase {const char* quoted;double tallX,wideY;};
 const std::array<AnchorCase,9> anchors{{
  {R"("topleft")",180,0},{R"("top")",100,0},{R"("topright")",20,0},
  {R"("left")",180,45},{R"("center")",100,45},{R"("right")",20,45},
  {R"("bottomleft")",180,90},{R"("bottom")",100,90},{R"("bottomright")",20,90}
 }};
 for(const auto& anchor:anchors){
  load(anchored(anchor.quoted));
  prepare(320,180);
  const auto& layer=prepared.layers[0];
  check(layer.visible&&near(layer.x,120)&&near(layer.y,60)&&near(layer.angle,0)&&
        near(layer.scaleX,2)&&near(layer.scaleY,.5),"anchor preserves inherited pose and bypasses the camera");
  prepare(640,540);
  check(near(prepared.layers[0].x,anchor.tallX)&&near(prepared.layers[0].y,60),
        std::string("horizontal anchor offset at tall output extent: ")+anchor.quoted);
  const auto& glyphs=prepared.geometry[0].vertices;
  check(glyphs.size()==12&&near(glyphs[1].x-glyphs[0].x,256)&&near(std::abs(glyphs[2].y-glyphs[1].y),24),
        "glyphs retain existing nonuniform output scaling");
  prepare(960,360);
  check(near(prepared.layers[0].x,120)&&near(prepared.layers[0].y,anchor.wideY),
        std::string("vertical anchor offset at wide output extent: ")+anchor.quoted);
 }
 for(const auto& unanchored:{scene,anchored(R"("none")")}){
  load(unanchored);
  prepare(640,540);
  const auto& layer=prepared.layers[0];
  check(near(layer.x,75)&&near(layer.y,-85.5)&&near(layer.angle,-90),
        "unanchored text keeps camera translation, roll, and inherited parallax");
 }
 const auto topLeft=anchored(R"("topleft")");
 load(change(topLeft,R"("parent":-1,"x":100)",R"("parent":-1,"visible":false,"x":100)"));
 prepare(640,540);
 check(!prepared.layers[0].visible,"hidden ancestor hides anchored text");
 const auto reject=[&](const std::string& json){
  Bundle bundle(folder,json,pixels);
  check(!engine.loadSceneData(bundle.path,error)&&!error.empty(),"reject invalid text anchor manifest");
 };
 reject(change(topLeft,R"("version":130)",R"("version":129)"));
 for(const char* invalid:{R"("top-left")",R"("TopLeft")","null","2","true","{}","[]"})
  reject(anchored(invalid));
 reject(change(topLeft,fields+",",""));
}
static void scriptedTextAnchor(const std::string& folder,const std::vector<uint8_t>& pixels){
 auto source=change(manifest(),R"("version":11)",R"("version":130)");
 source=change(source,R"("nodes":[])",R"("camera":{"eye":[12,5,1],"center":[12,5,0],"up":[0,1,0]},"nodes":[{"parent":-1,"x":40,"y":30}])");
 source=change(source,R"("asset":0,"x":160,"y":90)",R"("asset":0,"node":0,"x":0,"y":0)");
 source=change(source,fields,fields+R"(,"textAnchor":"topright")");
 source=change(source,"]}}",R"(],"scripting":{"objects":[{"node":0,"id":51,"name":"Text","parent":-1,"origin":[40,30,0],"scale":[1,1,1],"angles":[0,0,0],"visible":true,"alpha":1,"color":[1,1,1],"size":[256,64],"nativeLayer":0}],"modules":[{"name":"align.js","source":"export function init(){return thisLayer.anchor==='topright' ? .5 : 1;} export function update(){if(engine.runtime>=2)thisLayer.anchor='none';else if(engine.runtime>=1)thisLayer.anchor='top-left';else if(engine.runtime>=.5)thisLayer.anchor='left';}"}],"bindings":[{"owner":"layer","node":0,"property":"alpha","module":"align.js","overrides":{}}],"users":[],"userProperties":{}}}})");
 Bundle bundle(folder,source,pixels);
 liveshell_content::Engine engine;
 std::string error;
 check(engine.loadSceneData(bundle.path,error),error);
 liveshell_layers::PreparedScene frame;
 const std::array<std::array<double,3>,4> expected{{{0,40,-45},{.5,40,0},{1,40,0},{2,28,25}}};
 for(const auto& [time,x,y]:expected){
  check(engine.prepareScene(frame,960,360,time,error),error);
  const auto& layer=frame.layers.front();
  check(std::abs(layer.x-x)<1e-8&&std::abs(layer.y-y)<1e-8,
        "live SceneScript anchor controls placement and restores ordinary projection");
  check(layer.alpha==.5,"the text anchor getter exposes its authored value at initialization");
  check((engine.diagnostics().find("Invalid SceneScript text anchor")!=std::string::npos)==(time>=1),
        "invalid assignments retain the previous anchor and produce a diagnostic");
 }
}
int main(int argc,char**argv){check(argc==2,"own scratch path required");std::vector<uint8_t> pixels(40960,255);for(int y=0;y<16;++y)for(int x=64;x<640;++x)pixels[(y*640+x)*4+3]=0;const auto good=manifest();Bundle valid(argv[1],good,pixels);std::string error;liveshell_content::Engine proxy,data,assets;check(proxy.load(valid.path,error),error);check(data.loadSceneData(valid.path,error),error);check(assets.loadSceneAssets(valid.path,error),error);check(assets.sceneAssets()[0]->pixels==pixels,"asset-only original pixels");check(data.sceneAssets()[0]->width==640,"full original extent");liveshell_layers::PreparedScene prepared;check(data.prepareScene(prepared,1920,1080,0,error),error);check(prepared.geometry.size()==1&&prepared.geometry[0].vertices.size()==12&&prepared.geometry[0].indices.size()==18,"three mapped glyph quads; space no quad");check(prepared.geometry[0].vertices[1].u==0.1,"UVs use original atlas extent");std::array<uint8_t,320*180*4> original{},frame{};check(proxy.render(original.data(),0,error),error);size_t lit=0;for(size_t i=0;i<original.size();i+=4)lit+=original[i]>0;check(lit>100,"glyph pixels render through actual proxy");check(proxy.prepareCurrentScene(prepared,1920,1080,0,error),error);
 auto reject=[&](const std::string& json){Bundle b(argv[1],json,pixels);error.clear();check(!proxy.load(b.path,error),"must reject malformed font/text candidate");check(!error.empty(),"explicit error");check(proxy.render(frame.data(),0,error)&&frame==original,"failed candidate preserves complete rendered state");check(!data.loadSceneData(b.path,error),"legacy data must also reject");};
 for(const auto& pair:std::vector<std::pair<std::string,std::string>>{
 {"\"atlasWidth\":640","\"atlasWidth\":320"},{"\"atlasHeight\":16","\"atlasHeight\":16.5"},{"\"em\":16","\"em\":0"},{"\"em\":16","\"em\":\"16\""},{"\"ascent\":16","\"ascent\":4097"},{"\"descent\":0","\"descent\":-1"},{"\"code\":65","\"code\":31"},{"\"code\":65","\"code\":65.5"},{"\"code\":32","\"code\":65"},{"\"width\":64","\"width\":641"},{"\"height\":16,\"bearingX\"","\"height\":17,\"bearingX\""},{"\"bearingX\":0","\"bearingX\":4097"},{"\"bearingY\":16","\"bearingY\":1e309"},{"\"advance\":64","\"advance\":-1"},{"\"glyphs\":[","\"unknown\":0,\"glyphs\":["},{"\"code\":65","\"extra\":0,\"code\":65"},{"\"font\":0","\"font\":1"},{"\"font\":0","\"font\":0.5"},{"\"font\":0","\"font\":\"0\""},{"\"font\":0","\"font\":-1"},{"\"text\":\"AA A\"","\"text\":null"},{"\"text\":\"AA A\"","\"text\":[\"A\"]"},{"\"text\":\"AA A\"","\"text\":\"B\""},{"\"text\":\"AA A\"","\"text\":\"A\\u0000A\""},{"\"text\":\"AA A\"","\"text\":\"A\\nA\""},{"\"text\":\"AA A\"","\"text\":\"\\u00e9\""},{"\"fontSizePx\":16","\"fontSizePx\":0"},{"\"fontSizePx\":16","\"fontSizePx\":2049"},{"\"textPadding\":2","\"textPadding\":-1"},{"\"textPadding\":2","\"textPadding\":33"},{"\"textHorizontal\":\"left\"","\"textHorizontal\":\"LEFT\""},{"\"textVertical\":\"top\"","\"textVertical\":false"},{"\"name\":\"atlas\"","\"name\":\"atlas\",\"role\":\"data\""}})reject(change(good,pair.first,pair.second));
 for(const char* key:{"text","fontSizePx","textPadding","textHorizontal","textVertical"}){const auto begin=fields.find(std::string("\"")+key+"\":");auto end=fields.find(',',begin);std::string f=fields;if(end==std::string::npos)f.erase(begin-1);else f.erase(begin,end-begin+1);reject(change(good,fields,f));}
 reject(change(good,"\"text\":\"AA A\"","\"text\":\""+std::string(129,'A')+"\""));
 std::string many;for(int i=0;i<96;++i){if(i)many+=',';many+=glyph;}reject(change(good,glyph+R"(,{"code":32,"x":0,"y":0,"width":0,"height":0,"bearingX":0,"bearingY":0,"advance":32})",many));many.clear();for(int i=0;i<17;++i){if(i)many+=',';many+=font;}reject(change(good,"\"fonts\":["+font+"]","\"fonts\":["+many+"]"));
 const auto plain=change(change(good,"\"fonts\":["+font+"],",""),fields,"\"font\":-1");Bundle plainFixture(argv[1],plain,pixels);liveshell_content::Engine legacy;check(legacy.load(plainFixture.path,error),error);
 for(int v=1;v<=10;++v){reject(change(good,"\"version\":11","\"version\":"+std::to_string(v)));auto old=change(plain,"\"version\":11","\"version\":"+std::to_string(v));reject(old);old=change(old,",\"font\":-1","");if(v==3||v==4)old=change(old,"\"nodes\":[]","\"nodes\":[],\"scripting\":{\"objects\":[],\"modules\":[],\"bindings\":[],\"users\":[],\"userProperties\":{}}");Bundle b(argv[1],old,pixels);check(legacy.load(b.path,error),"old schema without text remains accepted: "+error);}
 for(const char* v:{"\"11\"","11.5","2147483647","\"10\""})reject(change(good,"\"version\":11",std::string("\"version\":")+v));
 reject(change(change(good,"\"version\":11","\"version\":96"),"\"code\":65","\"code\":65398"));
 const auto oldEffects=change(good,fields,fields+R"(,"effects":[{"type":"opacity","alpha":0.5}])");
 const auto lineFields=fields+R"(,"textMaxWidth":64,"textMaxRows":2)";
 const auto limits=change(change(good,fields,lineFields),"\"version\":11","\"version\":125");
 Bundle limited(argv[1],limits,pixels);
 liveshell_content::Engine bounded;
 check(bounded.load(limited.path,error)&&bounded.prepareCurrentScene(prepared,320,180,0,error),error);
 check(prepared.geometry[0].vertices.size()==8&&
       prepared.geometry[0].vertices[4].y-prepared.geometry[0].vertices[0].y==16,"line width wraps and row cap truncates prepared geometry");
 reject(change(limits,"\"version\":125","\"version\":124"));
 reject(change(limits,"\"textMaxWidth\":64","\"textMaxWidth\":0"));
 reject(change(limits,"\"textMaxRows\":2","\"textMaxRows\":129"));
 reject(change(limits,"\"textMaxRows\":2","\"textMaxRows\":2,\"textEllipsis\":\"true\""));
 reject(oldEffects);
 const auto textEffects=change(oldEffects,"\"version\":11","\"version\":110");
 Bundle effected(argv[1],textEffects,pixels);
 liveshell_content::Engine withEffects;
 check(withEffects.load(effected.path,error),error);
 check(withEffects.render(frame.data(),0,error),error);
 size_t halfLit=0;uint8_t peak=0;
 for(size_t at=0;at<frame.size();at+=4){peak=std::max(peak,frame[at]);halfLit+=frame[at]==128;}
 check(peak==128&&halfLit>100,"opacity preserves the rendered glyph interior at half coverage");
 check(withEffects.prepareCurrentScene(prepared,320,180,0,error),error);
 check(prepared.layers[0].rasterText&&prepared.layers[0].puppet==-1&&prepared.layers[0].effects.size()==1,
       "prepared text effects use a box source and retain the effect");
 const auto copyText=change(change(textEffects,R"("version":110)",R"("version":162)"),fields,
     fields+R"(,"copyBackground":true)");
 Bundle copied(argv[1],copyText,pixels);
 check(withEffects.load(copied.path,error)&&withEffects.prepareCurrentScene(prepared,320,180,0,error),error);
 check(prepared.layers[0].rasterText&&prepared.layers[0].copyBackground,
       "schema 162 prepares the live text raster with Copy Background");
 const auto oldCopy=change(copyText,R"("version":162)",R"("version":161)");
 Bundle unsupportedCopy(argv[1],oldCopy,pixels);
 check(!withEffects.load(unsupportedCopy.path,error)&&error.find("schema 162")!=std::string::npos,
       "older manifests reject text Copy Background");
 const auto copyWithoutEffect=change(copyText,R"([{"type":"opacity","alpha":0.5}])","[]");
 Bundle missingCopyEffect(argv[1],copyWithoutEffect,pixels);
 check(!withEffects.load(missingCopyEffect.path,error),"text Copy Background requires an effect");
 check(liveshell_layers::validRasterText(prepared.layers[0],prepared.geometry[0]),"bounded local glyph geometry");
 check(prepared.geometry[0].vertices.size()==12&&prepared.geometry[0].vertices.front().x==2./256.,
       "glyph positions are local to the padded box");
 Bundle emptyEffected(argv[1],change(textEffects,"AA A"," "),pixels);
 check(withEffects.load(emptyEffected.path,error),error);
 check(withEffects.render(frame.data(),0,error),error);
 bool emptyFrame=true;
 for(size_t at=0;at<frame.size();at+=4)emptyFrame&=frame[at]==0&&frame[at+1]==0&&frame[at+2]==0&&frame[at+3]==255;
 check(emptyFrame,"blank text has a transparent effect source");
 auto unused=change(good,"\"fonts\":["+font+"]","\"fonts\":false");unused=change(unused,"\"nodes\":[]","\"nodes\":null,\"scripting\":{\"modules\":[{\"name\":\"bad.js\",\"source\":\"throw Error('never execute');\"}],\"bindings\":false}");Bundle skip(argv[1],unused,pixels);check(assets.loadSceneAssets(skip.path,error),error);check(assets.sceneAssets()[0]->pixels==pixels,"assets-only skips invalid unused text/models/scripts");check(!assets.evaluateScene(0,error),"assets-only no evaluation");assets.clear();
 unicodeText(argv[1],pixels);
 anchoredText(argv[1],pixels);
 scriptedTextAnchor(argv[1],pixels);
 std::printf("PASS Engine font/text: %u checks; atlas extents, text effects, Unicode and SceneScript, text anchors, schema gates, asset-only isolation\n",checks);
}
