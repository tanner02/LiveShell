// Native QuickJS/scene bridge integration. Synthetic fixtures only. GPL-3.0.
#include "../src/liveshell_content.hpp"
#include <array>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <string>
using Frame=std::array<uint8_t,320*180*4>;
static void check(bool ok,const std::string&message){if(!ok){std::fprintf(stderr,"FAIL: %s\n",message.c_str());std::exit(1);}}
static std::string quote(const std::string&input){std::string out="\"";for(char c:input){if(c=='\\'||c=='\"'){out+='\\';out+=c;}else if(c=='\n')out+="\\n";else if(c=='\r')out+="\\r";else if(c=='\t')out+="\\t";else out+=c;}return out+'\"';}
static const char* counter=R"(import * as M from 'WEMath';let count=0;export function init(v){if(typeof std!=='undefined'||typeof os!=='undefined'||typeof require!=='undefined')throw Error('OS bridge');return v;}export function update(v){count=count%3+1;return new Vec3(M.mix(0,count,1),v.y,v.z);})";
static const char* opacity=R"(export var scriptProperties=createScriptProperties().addSlider({name:'opacity',value:1}).finish();export function applyUserProperties(p){if(p.hasOwnProperty('enabled'))shared.enabled=p.enabled;}export function init(v){return shared.enabled?scriptProperties.opacity:0;})";
static std::string manifest(const std::string&source=counter){
 return std::string(R"({"version":3,"type":"scene","title":"SceneScript fixture","width":320,"height":180,"assets":[{"name":"red","offset":0,"length":16,"width":2,"height":2},{"name":"blue","offset":16,"length":16,"width":2,"height":2}],"scene":{"width":4,"height":4,"clearcolor":[0,0,0,1],"nodes":[{"id":100,"parent":-1,"x":0,"y":3},{"id":101,"parent":-1,"x":0,"y":1}],"layers":[{"asset":0,"node":0,"width":1,"height":1,"blend":"source-over"},{"asset":1,"node":1,"width":1,"height":1,"blend":"source-over"}],"scripting":{"objects":[{"node":0,"id":100,"name":"red","parent":-1,"origin":[0,3,0],"scale":[1,1,1],"angles":[0,0,0],"visible":true,"alpha":1,"color":[1,1,1],"size":[1,1],"nativeLayer":0},{"node":1,"id":101,"name":"blue","parent":-1,"origin":[0,1,0],"scale":[1,1,1],"angles":[0,0,0],"visible":true,"alpha":1,"color":[1,1,1],"size":[1,1],"nativeLayer":1}],"modules":[{"name":"counter.js","source":)")+quote(source)+R"(},{"name":"opacity.js","source":)"+quote(opacity)+R"(}],"bindings":[{"node":0,"owner":"layer","property":"origin","module":"counter.js","overrides":{}},{"node":1,"owner":"layer","property":"origin","module":"counter.js","overrides":{}},{"node":0,"owner":"layer","property":"alpha","module":"opacity.js","overrides":{"opacity":{"value":0.5}}}],"users":[{"node":1,"owner":"layer","property":"visible","setting":{"value":false,"user":"enabled"}}],"userProperties":{"enabled":{"type":"bool","value":true}}}}})";
}
static std::string bundle(const std::string&json){
 const char* path="work/content-host/scenescript-check.lsw";FILE*f=std::fopen(path,"wb");check(f!=nullptr,"fixture file");
 std::fwrite("LSWALL01",1,8,f);uint32_t n=uint32_t(json.size());for(int i=0;i<4;i++)std::fputc((n>>(8*i))&255,f);std::fwrite(json.data(),1,json.size(),f);
 for(int color=0;color<2;color++)for(int i=0;i<4;i++){uint8_t pixel[4]={uint8_t(color?0:255),0,uint8_t(color?255:0),255};std::fwrite(pixel,1,4,f);}std::fclose(f);return path;
}
static size_t pixel(int x,int y){return (size_t(y)*320+x)*4;}
static std::string timelineManifest(bool events=false){
 const char* script=events?
  R"(let received=[];export function animationEvent(event,value){
    if(thisLayer.id!==100||value.x!==2)throw Error('incorrect event owner or sampled value');
    received.push(event.name+event.frame);
    if(event.name==='show'){
      if(received.join()!=='begin0,half5,show5')throw Error('incorrect marker order');
      return new Vec3(3,value.y,0);
    }
  })":
  "export function init(v){if(thisLayer.id===100&&thisObject.getAnimation()!==thisScene.getAnimation('move'))throw Error('property animation lookup');return v;}export function update(v){if(engine.runtime>=.5)thisScene.getAnimation('move').pause();return v;}";
 auto json=manifest(script);
 json.replace(json.find("\"version\":3"),11,events?"\"version\":38":"\"version\":4");
 const char* curves=R"("animations":[{"node":0,"property":"origin","relative":false,"channels":[[{"frame":0,"value":1,"step":false,"front":{"x":0,"y":0,"enabled":false},"back":{"x":0,"y":0,"enabled":false}},{"frame":10,"value":3,"step":false,"front":{"x":0,"y":0,"enabled":false},"back":{"x":0,"y":0,"enabled":false}}],[],[]],"options":{"fps":10,"length":10,"mode":"loop","wraploop":false,"startpaused":false,"name":"move"},"parent":null},{"node":0,"property":"alpha","relative":false,"channels":[[{"frame":0,"value":0.25,"step":false,"front":{"x":0,"y":0,"enabled":false},"back":{"x":0,"y":0,"enabled":false}},{"frame":10,"value":0.75,"step":false,"front":{"x":0,"y":0,"enabled":false},"back":{"x":0,"y":0,"enabled":false}}]],"options":{"fps":10,"length":10,"mode":"loop","wraploop":false,"startpaused":false,"name":""},"parent":{"node":0,"property":"origin"}}],)";
 json.insert(json.find("\"objects\":"),curves);
 if(events)json.insert(json.find("\"name\":\"move\""),
  R"("events":[{"frame":0,"name":"begin"},{"frame":5,"name":"half"},{"frame":5,"name":"show"}],)");
 return json;
}
static std::string namedEffectsManifest(){
 auto json=manifest(R"JS(
 let fade,tint;
 export function init(v){
  if(thisLayer.name==='red'){
   fade=thisLayer.getEffect('Fade');
   if(!fade||fade!==thisLayer.getEffect(1)||fade.visible||
      thisLayer.getEffectCount()!==2||thisLayer.getEffect(0)!==null||
      thisLayer.getEffect('fade')!==null)throw Error('incorrect named effect or initial visibility');
  }else{
   const effect=thisLayer.getEffect('Tint');
   tint=effect.getMaterial(0);
   if(!tint||tint!==effect.getMaterial(0)||effect.getMaterial(1)!==null||
      effect.getMaterialCount()!==1||tint.color.x!==1||tint.alpha!==1)throw Error('incorrect Tint material');
  }
  return v;
 }
 export function update(v){
  if(fade)fade.visible=engine.runtime>=.5&&engine.runtime<1;
  if(tint&&engine.runtime>=.5){
   tint.color=new Vec3(0,1,0);
   tint.alpha=engine.runtime<1?1:0;
  }
  return new Vec3(1,v.y,0);
 }
)JS");
 json.replace(json.find("\"version\":3"),11,"\"version\":70");
 const std::string alphaBinding=R"(,{"node":0,"owner":"layer","property":"alpha","module":"opacity.js","overrides":{"opacity":{"value":0.5}}})";
 json.erase(json.find(alphaBinding),alphaBinding.size());
 const std::string redLayer=R"("asset":0,"node":0,"width":1,"height":1,"blend":"source-over")";
 json.insert(json.find(redLayer)+redLayer.size(),
  R"(,"effects":[{"type":"opacity","alpha":0}],"effectSlots":[null,{"effect":0,"name":"Fade","visible":false}])");
 const std::string blueLayer=R"("asset":1,"node":1,"width":1,"height":1,"blend":"source-over")";
 json.insert(json.find(blueLayer)+blueLayer.size(),
  R"(,"effects":[{"type":"tint","blendMode":0,"color":[1,0,0],"opacity":1,"mask":-1,"maskUvScale":[1,1],"opaqueNormal":false}],"effectSlots":[{"effect":0,"name":"Tint"}])");
 return json;
}
static void checkMediaThumbnail(){
 const auto fixture=manifest(R"JS(
 let thumbnailCalls=0;
 export function applyUserProperties(properties){
  if(properties.enabled!==true||thumbnailCalls!==1)
   throw Error('initial thumbnail must precede user properties');
 }
 export function mediaThumbnailChanged(event){
  const call=thumbnailCalls++;
  const expected=[
   [event.primaryColor,.25,.5,.75],
   [event.secondaryColor,0,1,call===0?0:.5],
   [event.tertiaryColor,1,.5,0],
   [event.textColor,1,1,1],
   [event.highContrastColor,0,0,0],
  ];
  if(event.hasThumbnail!==(call<4)||call>=5||Object.hasOwn(event,'artworkRevision'))
   throw Error('incorrect or duplicate thumbnail event');
  for(const [color,x,y,z] of expected){
   if(!(color instanceof Vec3)||color.x!==x||color.y!==y||color.z!==z)
    throw Error('incorrect thumbnail color or duplicate thumbnail event');
  }
  event.secondaryColor.z=1;
 }
 export function update(value){
  if(thumbnailCalls!==5)throw Error('thumbnail color, artwork identity, or availability change was not delivered');
  return value;
 }
)JS");
 liveshell_content::SceneMediaThumbnail initial;
 initial.hasThumbnail=true;
 initial.primaryColor={.25,.5,.75};
 initial.secondaryColor={0,1,0};
 initial.tertiaryColor={1,.5,0};
 initial.highContrastColor={0,0,0};
 liveshell_content::Engine engine;
 std::string error;
 check(engine.loadSceneData(bundle(fixture),error,&initial),error);
 liveshell_content::SceneMediaUpdate update;
 update.thumbnail=initial;
 check(engine.setSceneMedia(update,error),"initial thumbnail is retained for duplicate suppression");
 update.thumbnail->textColor[0]=-0.25;
 check(!engine.setSceneMedia(update,error),"thumbnail colors below zero are rejected");
 update.thumbnail->textColor[0]=1.25;
 check(!engine.setSceneMedia(update,error),"thumbnail colors above one are rejected");
 update.thumbnail=initial;
 update.thumbnail->secondaryColor[2]=.5;
 check(engine.setSceneMedia(update,error),error);
 check(engine.setSceneMedia(update,error),"identical thumbnail events are suppressed");
 update.thumbnail->artworkRevision=UINT64_MAX-1;
 check(engine.setSceneMedia(update,error),"same palette with a new image revision is delivered");
 check(engine.setSceneMedia(update,error),"same revision and palette are suppressed");
 update.thumbnail->artworkRevision=UINT64_MAX;
 check(engine.setSceneMedia(update,error),"adjacent image revisions retain full precision");
 update.thumbnail->hasThumbnail=false;
 check(engine.setSceneMedia(update,error),error);
 update.thumbnail->artworkRevision=0;
 check(engine.setSceneMedia(update,error),"no artwork revision is needed when the image is absent");
 check(engine.evaluateScene(0,error),error);
}
int main(){
 liveshell_content::Engine engine;std::string error;Frame frame{};
 check(engine.load(bundle(manifest()),error),error);check(engine.render(frame.data(),0,error),error);
 check(frame[pixel(80,45)]==128,"script property override produces half-opacity red");
 check(frame[pixel(80,135)+2]==255,"shared module bytes retain independent binding counters");
 check(engine.render(frame.data(),.5,error),error);check(frame[pixel(160,45)]==128&&frame[pixel(160,135)+2]==255,"current module state advances both layers");
 check(!engine.load(bundle(manifest("import * as forbidden from 'std'; export function update(v){return v;}")),error),"unregistered OS import rejects");
 check(engine.render(frame.data(),1,error),error);check(frame[pixel(240,45)]==128,"failed candidate preserves prior module state");
 check(!engine.load(bundle(manifest("export function init(){throw Error('candidate init failed');}")),error),"init exception rejects candidate");
 check(engine.render(frame.data(),1.5,error),error);check(frame[pixel(80,45)]==128,"old script survives init failure");
 check(!engine.load(bundle(manifest("export function init(){return new Vec3(Infinity,0,0);}")),error),"nonfinite native property rejects");
 check(engine.render(frame.data(),2,error),error);
 check(engine.load(bundle(manifest("let count=0;export function update(v){return ++count===1?new Vec3(NaN,0,0):new Vec3(1,v.y,0);}")),error),error);
 check(engine.render(frame.data(),0,error),"invalid returned update holds prior value");
 check(engine.diagnostics().find("Invalid SceneScript update")!=std::string::npos,"invalid returned update diagnostic");
 check(engine.render(frame.data(),.1,error),error);check(frame[pixel(80,45)]==128,"invalid returned update recovers next frame");
 check(engine.load(bundle(timelineManifest()),error),error);check(engine.render(frame.data(),0,error),error);
 check(frame[pixel(80,45)]==64,"linked timeline starts at first frame");
 check(engine.render(frame.data(),.5,error),error);check(frame[pixel(160,45)]==128,"linked origin and alpha advance together");
 check(engine.render(frame.data(),1,error),error);check(frame[pixel(160,45)]==128,"SceneScript pause controls the shared timeline");
 auto eventManifest=timelineManifest(true);
 check(engine.load(bundle(eventManifest),error),error);check(engine.render(frame.data(),0,error),error);
 check(frame[pixel(80,45)]==64,"animation markers wait for playback");
 check(engine.render(frame.data(),.5,error),error);
 check(frame[pixel(240,45)]==128&&frame[pixel(160,45)]==0,"timeline handler replaces the sampled position");
 eventManifest.replace(eventManifest.find("\"version\":38"),12,"\"version\":37");
 check(!engine.load(bundle(eventManifest),error),"older wallpaper versions reject timeline markers");
 check(error.find("schema permission")!=std::string::npos,"timeline event schema gate diagnostic");
 auto namedEffects=namedEffectsManifest();
 check(engine.load(bundle(namedEffects),error),error);
 check(engine.render(frame.data(),0,error),error);
 check(frame[pixel(80,45)]==255,"a hidden opacity effect leaves the layer visible");
 check(frame[pixel(80,135)]==255&&frame[pixel(80,135)+2]==0,"Tint material starts with the authored red color");
 check(engine.render(frame.data(),.5,error),error);
 check(frame[pixel(80,45)]==0,"enabling the named opacity effect reaches the compositor");
 check(frame[pixel(80,135)]==0&&frame[pixel(80,135)+1]==255,"script-written Tint material color reaches the compositor");
 check(engine.render(frame.data(),1,error),error);
 check(frame[pixel(80,45)]==255,"disabling the named opacity effect restores the layer");
 check(frame[pixel(80,135)+1]==0&&frame[pixel(80,135)+2]==255,"script-written Tint material alpha restores the blue layer");
 namedEffects.replace(namedEffects.find("\"version\":70"),12,"\"version\":69");
 check(!engine.load(bundle(namedEffects),error),"older wallpaper versions reject authored effect slots");
 check(engine.load(bundle(manifest(R"JS(
 let lastPosition=-1;
 export function mediaStatusChanged(event){if(!event.enabled)throw Error('wrong media status');}
 export function mediaPropertiesChanged(event){
  if(event.title!=='Cover'||event.artist!=='Artist'||event.albumTitle!=='')throw Error('wrong media properties');
  event.title='mutation local to this listener';
 }
 export function mediaPlaybackChanged(event){
  thisLayer.visible=event.state===MediaPlaybackEvent.PLAYBACK_PLAYING;
 }
 export function mediaTimelineChanged(event){
  if(event.position===lastPosition||event.duration!==10)throw Error('invalid duplicate or incorrect timeline');
  lastPosition=event.position;
  thisLayer.origin.x=event.position;
 }
)JS")),error),error);
 liveshell_content::SceneMediaUpdate media;
 media.enabled=true;
 media.properties=liveshell_content::SceneMediaProperties{"Cover","Artist","music","","","",""};
 media.playback=liveshell_content::SceneMediaPlayback::Playing;
 media.timeline=liveshell_content::SceneMediaTimeline{2,10};
 check(engine.setSceneMedia(media,error),error);
 check(engine.setSceneMedia(media,error),"duplicate media update is suppressed");
 check(engine.renderCurrentScene(frame.data(),0,error),error);
 check(frame[pixel(160,45)]==128&&frame[pixel(160,135)+2]==255,"scene media handlers reach native layers");
 media.playback=liveshell_content::SceneMediaPlayback::Stopped;
 media.timeline->duration=-1;
 check(!engine.setSceneMedia(media,error),"invalid timeline is rejected before dispatch");
 check(engine.renderCurrentScene(frame.data(),0,error),error);
 check(frame[pixel(160,45)]==128,"invalid media update preserves layer visibility");
 media.timeline.reset();
 check(engine.setSceneMedia(media,error),error);
 check(engine.renderCurrentScene(frame.data(),0,error),error);
 check(frame[pixel(160,45)]==0&&frame[pixel(160,135)+2]==0,"stopped media event hides layers");
 checkMediaThumbnail();
 check(engine.load(bundle(manifest("export function init(v){const c=thisScene.getCameraTransforms();c.eye.x=1;c.center.x=1;thisScene.setCameraTransforms(c);return v;}export function update(v){return new Vec3(2,v.y,0);}")),error),error);
 check(engine.render(frame.data(),0,error),error);check(frame[pixel(80,45)]==128&&frame[pixel(160,45)]==0,"SceneScript orthographic camera reaches compositor");
 const auto audioManifest=manifest(R"JS(
 if(typeof __ls_sceneAudioSpectrum!=='undefined')throw Error('native audio bridge exposed');
 const audio=engine.registerAudioBuffers(engine.AUDIO_RESOLUTION_16);
 export function update(v){return new Vec3(1+2*(thisLayer.id===100?audio.left[0]:audio.right[0]),v.y,0);}
)JS");
 check(engine.load(bundle(audioManifest),error)&&engine.render(frame.data(),0,error),error);
 check(frame[pixel(80,45)]==128&&frame[pixel(80,135)+2]==255,"SceneScript starts silent");
 liveshell_web_audio::Spectrum spectrum{};
 for(std::size_t bin=0;bin<4;++bin){spectrum[bin]=1;spectrum[64+bin]=.5f;}
 check(engine.setSceneAudioSpectrum(spectrum),"accepted stereo spectrum on script-only scene");
 spectrum[127]=2;
 check(!engine.setSceneAudioSpectrum(spectrum),"rejected out-of-range spectrum");
 check(engine.render(frame.data(),.25,error),error);
 check(frame[pixel(240,45)]==128&&frame[pixel(160,135)+2]==255,"SceneScript sees both channels before update");
 check(engine.diagnostics().find("Audio buffers currently contain silence")==std::string::npos,"cleared missing-provider diagnostic");
 check(engine.load(bundle(audioManifest),error)&&engine.render(frame.data(),.25,error),error);
 check(frame[pixel(80,45)]==128&&frame[pixel(80,135)+2]==255,"selection resets the spectrum");
 check(engine.load(bundle(manifest("export function init(){engine.setTimeout(async()=>{throw Error('timer rejection');},0);}")),error),error);
 check(!engine.render(frame.data(),0,error),"rejected async timer is reported");
 check(error.find("Asynchronous SceneScript timers")!=std::string::npos,"async timer diagnostic");
 const auto partialManifest=[](const std::string& source){
  auto json=manifest(source);
  json.insert(json.find("\"objects\":"),"\"isolateCallbackErrors\":true,");
  return json;
 };
 check(engine.load(bundle(partialManifest(R"JS(
  let attempts=0;
  export function update(v){
   if(thisLayer.id===100){if(++attempts>1)throw Error('quarantined callback was retried');return undefined.x;}
   return new Vec3(engine.runtime>=.5?3:1,v.y,0);
  }
 )JS")),error),error);
 check(engine.render(frame.data(),0,error),error);
 check(frame[pixel(80,135)+2]==255,"the other binding updates even after a sibling callback throws");
 check(engine.diagnostics().find("Layer 100.origin update (TypeError)")!=std::string::npos,"isolated callback is identified");
 check(engine.render(frame.data(),.5,error),error);
 check(frame[pixel(240,135)+2]==255,"healthy binding keeps animating after quarantine");
 check(engine.load(bundle(partialManifest("export function update(){while(true){}}")),error),error);
 auto start=std::chrono::steady_clock::now();check(!engine.render(frame.data(),0,error),"script frame watchdog");
 check(std::chrono::duration<double>(std::chrono::steady_clock::now()-start).count()<3,"script timeout remains bounded");
 engine.clear();check(!engine.render(frame.data(),0,error),"cleared script engine rejects frames");
 std::puts("Native SceneScript modules, callbacks, overrides, instance state, recovery and watchdog checks passed.");
}
