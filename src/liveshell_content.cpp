// Local imported scenes and bounded Canvas2D JavaScript. GPL-3.0.
#include "liveshell_content.hpp"
#include "liveshell_audio_pcm.hpp"
#include "liveshell_canvas.hpp"
#include "liveshell_layers.hpp"
#include "liveshell_web_boot.hpp"
#include "liveshell_web_gl_boot.hpp"
#include "liveshell_web_canvas_backend.hpp"
#include "liveshell_css_shadow_mask.hpp"
#include "liveshell_css_glow.hpp"
#include "liveshell_web_image_fit.hpp"
#include "liveshell_web_path.hpp"
#include "liveshell_web_svg_path.hpp"
#include "liveshell_web_jpeg.hpp"
#include "liveshell_raster_codec.hpp"
#include "liveshell_scenescript.hpp"
#include "liveshell_puppet_content.hpp"
#include "liveshell_particle_content.hpp"
#include "liveshell_text_content.hpp"
#include "liveshell_web_fonts.hpp"
#include "liveshell_runtime_budget.hpp"
extern "C" {
#include "quickjs.h"
}
#include <chrono>
#include <cstdio>
#include <cstring>
#include <map>
#include <memory>
#include <set>
#include <limits>
#include <new>
#include <type_traits>
namespace liveshell_content {
#ifndef LIVESHELL_RUNTIME_BUDGET_MS
#define LIVESHELL_RUNTIME_BUDGET_MS 24
#endif
constexpr double expandedWebBudgetMs=48;
using namespace liveshell_canvas;
namespace {
constexpr size_t max_file=32u<<20, max_json=4u<<20, max_pixels=32u<<20;
constexpr size_t max_classic_script=2u<<20, max_webgl_classic_script=3u<<20;
constexpr double max_webgl_startup_shader_ms=4000;
// The first draw can compile a driver pipeline even after successful linking.
// Keep a separate cumulative cap for the initial frames of this Web context.
constexpr double max_webgl_first_draw_ms=1500;
constexpr unsigned webgl_warmup_frames=3;
constexpr int webVideoVersion=44;
constexpr std::size_t maxWebStorageSnapshot=320u*1024;
constexpr int maxWebShadowRectsPerLayer=2048, maxWebShadowRectsPerFrame=8192;
struct CloseFile { void operator()(FILE* file) const noexcept { std::fclose(file); } };
using File = std::unique_ptr<FILE,CloseFile>;
struct VideoPackets {
 int width=0,height=0;
 double fps=0;
 // Absolute offsets include the terminal offset for the last frame.
 std::vector<std::uint32_t> offsets;
};
struct WebVideo : VideoPackets { int videoWidth=0,videoHeight=0; };
struct SceneVideo : VideoPackets {
 std::size_t asset=0;
 int current=-1;
 std::vector<std::uint8_t> staging;
};
bool readAt(FILE* file,size_t offset,void* output,size_t size){
 return std::fseek(file,long(offset),SEEK_SET)==0&&std::fread(output,1,size,file)==size;
}
JSClassID canvas_class=0;
std::string string(JSContext*c,JSValueConst v){const char*s=JS_ToCString(c,v);if(!s)return {};std::string out(s);JS_FreeCString(c,s);return out;}
double numeric(JSContext*c,JSValueConst v,double fallback=0){double n;return JS_ToFloat64(c,&n,v)==0&&std::isfinite(n)?n:fallback;}
double propnum(JSContext*c,JSValueConst o,const char*k,double fallback=0){if(!JS_IsObject(o))return fallback;JSValue v=JS_GetPropertyStr(c,o,k);double n=JS_IsUndefined(v)?fallback:numeric(c,v,fallback);JS_FreeValue(c,v);return n;}
std::string propstr(JSContext*c,JSValueConst o,const char*k){if(!JS_IsObject(o))return {};JSValue v=JS_GetPropertyStr(c,o,k);auto s=JS_IsUndefined(v)?std::string():string(c,v);JS_FreeValue(c,v);return s;}
double indexnum(JSContext*c,JSValueConst a,int i,double fallback=0){if(!JS_IsObject(a))return fallback;JSValue v=JS_GetPropertyUint32(c,a,i);double n=JS_IsUndefined(v)?fallback:numeric(c,v,fallback);JS_FreeValue(c,v);return n;}
int asint(double n,int fallback=-1){return std::isfinite(n)&&n>=std::numeric_limits<int>::min()&&n<=std::numeric_limits<int>::max()?static_cast<int>(n):fallback;}
int indexprop(JSContext*c,JSValueConst o,const char*k,int fallback=-1){double n=propnum(c,o,k,fallback);return std::floor(n)==n?asint(n,-2):-2;}
// New format fields distinguish omitted defaults from malformed supplied values.
double checkedpropnum(JSContext*c,JSValueConst o,const char*k,double fallback){if(!JS_IsObject(o))return std::numeric_limits<double>::quiet_NaN();JSValue v=JS_GetPropertyStr(c,o,k);double n=JS_IsUndefined(v)?fallback:JS_IsNumber(v)?numeric(c,v,std::numeric_limits<double>::quiet_NaN()):std::numeric_limits<double>::quiet_NaN();JS_FreeValue(c,v);return n;}
int checkedindexprop(JSContext*c,JSValueConst o,const char*k,int fallback=-1){double n=checkedpropnum(c,o,k,fallback);return std::floor(n)==n?asint(n,-2):-2;}
bool sourceShaderObject(JSContext* ctx,JSValueConst object,uint32_t expectedFields){
 if(!JS_IsObject(object)||JS_IsArray(ctx,object)!=0)return false;
 JSPropertyEnum* keys=nullptr;
 uint32_t count=0;
 if(JS_GetOwnPropertyNames(ctx,&keys,&count,object,JS_GPN_STRING_MASK|JS_GPN_SYMBOL_MASK)<0)return false;
 JS_FreePropertyEnum(ctx,keys,count);
 return count==expectedFields;
}
bool sourceShaderString(JSContext* ctx,JSValueConst object,const char* key,size_t maxBytes,std::string& out){
 JSValue value=JS_GetPropertyStr(ctx,object,key);
 size_t size=0;
 const char* bytes=JS_IsString(value)?JS_ToCStringLen(ctx,&size,value):nullptr;
 const bool valid=bytes&&size<=maxBytes&&std::memchr(bytes,0,size)==nullptr;
 if(valid)out.assign(bytes,size);
 if(bytes)JS_FreeCString(ctx,bytes);
 JS_FreeValue(ctx,value);
 return valid;
}
template<typename Parse>
bool sourceShaderArray(JSContext* ctx,JSValueConst array,size_t limit,const Parse& parse){
 if(JS_IsArray(ctx,array)!=1)return false;
 const double count=propnum(ctx,array,"length",-1);
 if(count<0||count>limit)return false;
 for(uint32_t i=0;i<count;++i){
  JSValue row=JS_GetPropertyUint32(ctx,array,i);
  const bool valid=parse(row);
  JS_FreeValue(ctx,row);
  if(!valid)return false;
 }
 return true;
}
template<typename Parse>
bool sourceShaderArrayProperty(JSContext* ctx,JSValueConst object,const char* key,size_t limit,const Parse& parse){
 JSValue array=JS_GetPropertyStr(ctx,object,key);
 const bool valid=sourceShaderArray(ctx,array,limit,parse);
 JS_FreeValue(ctx,array);
 return valid;
}

bool readScriptEffectSlots(JSContext* ctx,JSValueConst object,double version,liveshell_layers::Layer& layer){
 JSValue slots=JS_GetPropertyStr(ctx,object,"effectSlots");
 const bool valid=JS_IsUndefined(slots)||(version>=namedEffectManifestVersion&&
  sourceShaderArray(ctx,slots,128,[&](JSValueConst entry){
   if(JS_IsNull(entry))return true;
   const int slot=checkedindexprop(ctx,entry,"effect");
   if(slot<0||std::size_t(slot)>=layer.effects.size()||layer.effects[slot].scriptEffect)return false;
   JSValue name=JS_GetPropertyStr(ctx,entry,"name"),visible=JS_GetPropertyStr(ctx,entry,"visible");
   const bool hasName=!JS_IsUndefined(name),hasVisible=!JS_IsUndefined(visible);
   std::string value;
   const bool validName=!hasName||(sourceShaderString(ctx,entry,"name",128,value)&&!value.empty());
   const bool visibleValue=!hasVisible||(JS_IsBool(visible)&&JS_ToBool(ctx,visible)==0);
   JS_FreeValue(ctx,name);JS_FreeValue(ctx,visible);
   if(!validName||!visibleValue||!sourceShaderObject(ctx,entry,1+unsigned(hasName)+unsigned(hasVisible)))return false;
   layer.effects[slot].scriptEffect=true;
   layer.effects[slot].scriptVisible=!hasVisible;
   return true;
  }));
 JS_FreeValue(ctx,slots);
 return valid;
}
bool localVideoName(std::string_view name) {
 if(name.empty()||name.front()=='/'||name.find_first_of("\\:?#")!=name.npos)return false;
 for(const unsigned char c:name)if(c<32||c==127)return false;
 while(!name.empty()){
  const auto slash=name.find('/');
  const auto piece=name.substr(0,slash);
  if(piece.empty()||piece=="."||piece=="..")return false;
  if(slash==name.npos)return true;
  name.remove_prefix(slash+1);
 }
 return false;
}
bool readVideoPackets(JSContext* ctx,JSValueConst row,size_t payloadBase,size_t payloadSize,
                      size_t& next,size_t& totalFrames,VideoPackets& video) {
 const int offset=checkedindexprop(ctx,row,"offset"),length=checkedindexprop(ctx,row,"length");
 video.width=checkedindexprop(ctx,row,"width");
 video.height=checkedindexprop(ctx,row,"height");
 video.fps=checkedpropnum(ctx,row,"fps",0);
 if(offset<0||size_t(offset)!=next||next>payloadSize||length<=0||size_t(length)>payloadSize-next||
    video.width<1||video.width>640||video.height<1||video.height>640||
    video.width*video.height>640*360||!(video.fps>=1&&video.fps<=30))return false;
 size_t used=0;
 video.offsets.push_back(std::uint32_t(payloadBase+next));
 if(!sourceShaderArrayProperty(ctx,row,"frames",30000-totalFrames,[&](JSValueConst value){
  double count=0;
  if(!JS_IsNumber(value)||JS_ToFloat64(ctx,&count,value)!=0||!(count>=4&&count<=1024*1024)||
     std::floor(count)!=count||count>size_t(length)-used)return false;
  used+=size_t(count);
  video.offsets.push_back(std::uint32_t(payloadBase+next+used));
  return true;
 })||used!=size_t(length))return false;
 totalFrames+=video.offsets.size()-1;
 next+=used;
 return true;
}
bool readWebVideos(JSContext* ctx,JSValueConst web,int version,size_t payloadBase,size_t payloadSize,
                   size_t rasterEnd,std::map<std::string,WebVideo>& videos) {
 JSValue media=JS_GetPropertyStr(ctx,web,"media");
 // Version 44 was exclusively used for media. Later web versions can add other features.
 if(JS_IsUndefined(media))return version!=webVideoVersion;
 size_t next=rasterEnd,totalFrames=0;
 const bool valid=version>=webVideoVersion&&sourceShaderArray(ctx,media,64,[&](JSValueConst row){
  std::string name;
  if(!sourceShaderObject(ctx,row,9)||!sourceShaderString(ctx,row,"name",1024,name)||
     !localVideoName(name)||videos.count(name))return false;
  WebVideo video;
  video.videoWidth=checkedindexprop(ctx,row,"videoWidth");
  video.videoHeight=checkedindexprop(ctx,row,"videoHeight");
  if(video.videoWidth<1||video.videoWidth>16384||video.videoHeight<1||video.videoHeight>16384||
     !readVideoPackets(ctx,row,payloadBase,payloadSize,next,totalFrames,video))return false;
  videos.emplace(std::move(name),std::move(video));
  return true;
 })&&!videos.empty()&&next==payloadSize;
 JS_FreeValue(ctx,media);
 return valid;
}
bool readSceneVideos(JSContext* ctx,JSValueConst scene,int version,size_t payloadBase,size_t payloadSize,
                     size_t rasterEnd,const std::vector<liveshell_text_content::Asset>& assets,
                     std::vector<bool> remaining,std::vector<SceneVideo>& videos) {
 JSValue catalog=JS_GetPropertyStr(ctx,scene,"videos");
 const auto allMatched=[&]{return std::none_of(remaining.begin(),remaining.end(),[](bool tagged){return tagged;});};
 if(JS_IsUndefined(catalog))return allMatched();
 size_t next=rasterEnd,totalFrames=0;
 const bool valid=version>=liveshell_content::sceneVideoTextureManifestVersion&&
  sourceShaderArray(ctx,catalog,4,[&](JSValueConst row){
   const int index=checkedindexprop(ctx,row,"asset");
   if(!sourceShaderObject(ctx,row,7)||index<0||size_t(index)>=remaining.size()||!remaining[index])return false;
   SceneVideo video;
   video.asset=size_t(index);
   if(!readVideoPackets(ctx,row,payloadBase,payloadSize,next,totalFrames,video)||
      video.width!=assets[index].width||video.height!=assets[index].height)return false;
   remaining[index]=false;
   videos.push_back(std::move(video));
   return true;
  })&&!videos.empty()&&next==payloadSize&&allMatched();
 JS_FreeValue(ctx,catalog);
 return valid;
}
template<size_t N>
bool sourceShaderNumbers(JSContext* ctx,JSValueConst object,const char* key,std::array<double,N>& out,unsigned count){
 if(count>N)return false;
 unsigned index=0;
 return sourceShaderArrayProperty(ctx,object,key,count,[&](JSValueConst value){
  return JS_IsNumber(value)&&JS_ToFloat64(ctx,&out[index++],value)==0;
 })&&index==count;
}
bool sourceShaderUniform(JSContext* ctx,JSValueConst row,liveshell_source_shader::Uniform& uniform){
 using liveshell_source_shader::Type;
 std::string type;
 if(!sourceShaderObject(ctx,row,3)||!sourceShaderString(ctx,row,"name",64,uniform.name)||
    !sourceShaderString(ctx,row,"type",5,type))return false;
 if(type=="float")uniform.type=Type::Float;
 else if(type=="int")uniform.type=Type::Int;
 else if(type=="bool")uniform.type=Type::Bool;
 else if(type=="vec2")uniform.type=Type::Vec2;
 else if(type=="vec3")uniform.type=Type::Vec3;
 else if(type=="vec4")uniform.type=Type::Vec4;
 else return false;
 return sourceShaderNumbers(ctx,row,"value",uniform.value,liveshell_source_shader::components(uniform.type));
}
bool readArtworkProvider(JSContext* ctx,JSValueConst object,int version,liveshell_scene_artwork::Provider& out) {
 using namespace liveshell_scene_artwork;
 JSValue value=JS_GetPropertyStr(ctx,object,"mediaArtwork");
 const bool present=!JS_IsUndefined(value);
 std::size_t size=0;const char* bytes=JS_IsString(value)?JS_ToCStringLen(ctx,&size,value):nullptr;
 out=bytes?parse(std::string_view(bytes,size)):Provider::None;
 if(bytes)JS_FreeCString(ctx,bytes);
 JS_FreeValue(ctx,value);
 return !present||(version>=liveshell_content::sceneArtworkManifestVersion&&isProvider(out));
}
int sourceShaderMaxTextureSlot(double version) {
 using namespace liveshell_source_shader;
 return version>=liveshell_content::expandedSourceShaderSlotsManifestVersion?maxTextureSlot:legacyMaxTextureSlot;
}
bool sourceShaderTexture(JSContext* ctx,JSValueConst row,int version,liveshell_source_shader::Texture& texture){
 using liveshell_scene_artwork::Provider;
 liveshell_particle_content::detail::Value frames(ctx,JS_GetPropertyStr(ctx,row,"frames"));
 const bool animated=!JS_IsUndefined(frames.value);
 if(!readArtworkProvider(ctx,row,version,texture.mediaArtwork)||
    (animated&&version<liveshell_content::animatedShaderSamplerManifestVersion)||
    !sourceShaderObject(ctx,row,4+unsigned(texture.mediaArtwork!=Provider::None)+unsigned(animated)))return false;
 texture.slot=checkedindexprop(ctx,row,"slot");
 if(texture.slot<0||texture.slot>sourceShaderMaxTextureSlot(version))return false;
 texture.asset=checkedindexprop(ctx,row,"asset");
 JSValue repeat=JS_GetPropertyStr(ctx,row,"repeat");
 const bool boolean=JS_IsBool(repeat);
 if(boolean)texture.repeat=JS_ToBool(ctx,repeat)>0;
 JS_FreeValue(ctx,repeat);
 if(!boolean||!sourceShaderNumbers(ctx,row,"uvScale",texture.uvScale,2))return false;
 return !animated||(sourceShaderArray(ctx,frames.value,liveshell_source_shader::maxTextureFrames,[&](JSValueConst item){
  if(!sourceShaderObject(ctx,item,2))return false;
  const int asset=checkedindexprop(ctx,item,"asset");
  liveshell_particle_content::detail::Value duration(ctx,JS_GetPropertyStr(ctx,item,"duration"));
  double seconds=0;
  if(asset<0||!liveshell_particle_content::detail::number(ctx,duration.value,seconds))return false;
  texture.frames.push_back({asset,seconds});
  return true;
 })&&texture.frames.size()>=2);
}
bool sourceShaderInputs(JSContext* ctx,JSValueConst row,double version,liveshell_source_shader::Program& program){
 using namespace liveshell_source_shader;
 JSValue inputs=JS_GetPropertyStr(ctx,row,"inputs");
 JSValue projection=JS_GetPropertyStr(ctx,row,"effectProjection");
 JSValue sceneInputs=JS_GetPropertyStr(ctx,row,"sceneInputs");
 JSValue audio=JS_GetPropertyStr(ctx,row,"audioSpectrum");
 JSValue inverseMvp=JS_GetPropertyStr(ctx,row,"inverseMvp");
 JSValue layerInputA=JS_GetPropertyStr(ctx,row,"layerInputA");
 JSValue localGeometry=JS_GetPropertyStr(ctx,row,"localPixelGeometry");
 JSValue puppetLocal=JS_GetPropertyStr(ctx,row,"puppetLocal");
 const bool explicitInputs=!JS_IsUndefined(inputs);
 const bool projected=!JS_IsUndefined(projection);
 const bool sceneInputFlag=!JS_IsUndefined(sceneInputs);
 const bool audioFlag=!JS_IsUndefined(audio);
 const bool inverseMvpFlag=!JS_IsUndefined(inverseMvp);
 const bool layerInputAFlag=!JS_IsUndefined(layerInputA);
 const bool localGeometryFlag=!JS_IsUndefined(localGeometry);
 const bool puppetLocalFlag=!JS_IsUndefined(puppetLocal);
 bool validInputs=sourceShaderObject(ctx,row,4+unsigned(explicitInputs)+unsigned(projected)+unsigned(sceneInputFlag)+
     unsigned(audioFlag)+unsigned(inverseMvpFlag)+unsigned(layerInputAFlag)+unsigned(localGeometryFlag)+unsigned(puppetLocalFlag));
 if(puppetLocalFlag){
  validInputs=validInputs&&version>=liveshell_content::puppetLocalShaderManifestVersion&&
      JS_IsBool(puppetLocal)&&JS_ToBool(ctx,puppetLocal)>0;
  program.puppetLocal=validInputs;
 }
 JS_FreeValue(ctx,puppetLocal);
 if(localGeometryFlag){
  validInputs=validInputs&&version>=liveshell_content::sourceShaderLocalPixelGeometryManifestVersion&&
      !explicitInputs&&!layerInputAFlag&&JS_IsBool(localGeometry)&&JS_ToBool(ctx,localGeometry)>0;
  program.localPixelGeometry=validInputs;
 }
 JS_FreeValue(ctx,localGeometry);
 if(layerInputAFlag){
  validInputs=validInputs&&version>=liveshell_content::sourceShaderLayerInputAManifestVersion&&
      !explicitInputs&&JS_IsBool(layerInputA)&&JS_ToBool(ctx,layerInputA)>0;
  program.layerInputA=validInputs;
 }
 JS_FreeValue(ctx,layerInputA);
 if(inverseMvpFlag){
  validInputs=validInputs&&version>=liveshell_content::sourceShaderInverseMvpManifestVersion&&
      JS_IsBool(inverseMvp)&&JS_ToBool(ctx,inverseMvp)>0;
  program.inverseMvp=validInputs;
 }
 JS_FreeValue(ctx,inverseMvp);
 if(audioFlag){
  validInputs=validInputs&&version>=liveshell_content::sceneShaderAudioManifestVersion&&JS_IsBool(audio)&&JS_ToBool(ctx,audio)>0;
  program.audioSpectrum=validInputs;
 }
 JS_FreeValue(ctx,audio);
 if(sceneInputFlag){
  validInputs=validInputs&&version>=65&&JS_IsBool(sceneInputs)&&JS_ToBool(ctx,sceneInputs)>0;
  program.sceneInputs=validInputs;
 }
 JS_FreeValue(ctx,sceneInputs);
 if(projected){
  validInputs=validInputs&&version>=43&&explicitInputs&&JS_IsBool(projection)&&JS_ToBool(ctx,projection)>0;
  program.effectProjection=validInputs;
 }
 JS_FreeValue(ctx,projection);
 if(validInputs&&explicitInputs){
  auto& slots=program.inputs.emplace();
  const auto limit=sourceShaderMaxTextureSlot(version);
  validInputs=version>=33&&sourceShaderArray(ctx,inputs,limit+1,[&](JSValueConst value){
   double slot=0;
   if(!JS_IsNumber(value)||JS_ToFloat64(ctx,&slot,value)!=0||
      !(slot>=0&&slot<=limit)||slot!=std::floor(slot))return false;
   slots.push_back(int(slot));
   return true;
  });
 }
 JS_FreeValue(ctx,inputs);
 return validInputs;
}
bool readSourceShaderPrograms(JSContext* ctx,JSValueConst root,double version,bool scene,size_t assetCount,
                              std::vector<liveshell_source_shader::Program>& programs){
 using namespace liveshell_source_shader;
 JSValue table=JS_GetPropertyStr(ctx,root,"shaders");
 const int programLimit=version>=liveshell_content::largerSourceShaderTableManifestVersion?maxPrograms:
  version>=liveshell_content::expandedSourceShaderProgramsManifestVersion?schema91MaxPrograms:legacyMaxPrograms;
 const bool validTable=JS_IsUndefined(table)||(scene&&version>=32&&
  sourceShaderArray(ctx,table,programLimit,[&](JSValueConst row){
   Program program;
   if(!JS_IsObject(row)||!sourceShaderInputs(ctx,row,version,program)||
      !sourceShaderString(ctx,row,"vertex",maxStageBytes,program.vertex)||
      !sourceShaderString(ctx,row,"fragment",maxStageBytes,program.fragment)||
      !sourceShaderArrayProperty(ctx,row,"uniforms",maxUniforms,[&](JSValueConst uniform){
       return sourceShaderUniform(ctx,uniform,program.uniforms.emplace_back());
      })||!sourceShaderArrayProperty(ctx,row,"textures",sourceShaderMaxTextureSlot(version)+unsigned(program.inputs.has_value()),[&](JSValueConst texture){
       return sourceShaderTexture(ctx,texture,int(version),program.textures.emplace_back());
      })||!valid(program,assetCount))return false;
   programs.push_back(std::move(program));
   return true;
  }));
 JS_FreeValue(ctx,table);
 return validTable;
}
bool sourceShaderPass(JSContext* ctx,JSValueConst row,double version,liveshell_source_shader::Pass& pass){
 using namespace liveshell_source_shader;
 if(!JS_IsObject(row))return false;
 JSValue swap=JS_GetPropertyStr(ctx,row,"swap");
 const bool swapsTargets=!JS_IsUndefined(swap);
 JS_FreeValue(ctx,swap);
 if(swapsTargets){
  if(version<orderedGraphVersion||!sourceShaderObject(ctx,row,2))return false;
  pass.swapSource=checkedindexprop(ctx,row,"swap");
  pass.target=checkedindexprop(ctx,row,"target");
  return pass.swapSource>=0&&pass.target>=0;
 }
 JSValue copy=JS_GetPropertyStr(ctx,row,"copy");
 const bool copiesTarget=!JS_IsUndefined(copy);
 JS_FreeValue(ctx,copy);
 if(copiesTarget){
  if(version<64||!sourceShaderObject(ctx,row,2))return false;
  pass.copySource=checkedindexprop(ctx,row,"copy");
  pass.target=checkedindexprop(ctx,row,"target");
  return pass.copySource>=0&&pass.target>=0;
 }
 if(!sourceShaderObject(ctx,row,3))return false;
 pass.program=checkedindexprop(ctx,row,"program");
 pass.target=checkedindexprop(ctx,row,"target",unbound);
 const auto limit=sourceShaderMaxTextureSlot(version);
 return sourceShaderArrayProperty(ctx,row,"inputs",limit+1,[&](JSValueConst input){
  if(!sourceShaderObject(ctx,input,2))return false;
  const int slot=checkedindexprop(ctx,input,"slot"),source=checkedindexprop(ctx,input,"source",unbound);
  if(slot<0||slot>limit||source==unbound||pass.inputs[slot]!=unbound||
     (source==repeatingEntry&&version<liveshell_content::animatedShaderSamplerManifestVersion)||
     (version<liveshell_content::expandedShaderCaptureManifestVersion&&capture_index(source)>=legacyMaxCaptures))return false;
  pass.inputs[slot]=source;
  return true;
 });
}
bool sourceShaderTarget(JSContext* ctx,JSValueConst value,double version,liveshell_source_shader::Target& target){
 using namespace liveshell_source_shader;
 if(JS_IsNumber(value)){
  double scale=0;
  if(JS_ToFloat64(ctx,&scale,value)!=0||!(scale>=1&&scale<=maxGraphScale)||scale!=std::floor(scale))return false;
  target=Target(int(scale));
  return true;
 }
 if(version<62||!JS_IsObject(value))return false;
 JSValue history=JS_GetPropertyStr(ctx,value,"history");
 const bool hasHistory=!JS_IsUndefined(history);
 target.history=version>=63&&JS_IsBool(history)&&JS_ToBool(ctx,history)>0;
 JS_FreeValue(ctx,history);
 if(hasHistory&&!target.history)return false;
 const auto has=[&](const char* key){
  JSValue field=JS_GetPropertyStr(ctx,value,key);
  const bool present=!JS_IsUndefined(field);
  JS_FreeValue(ctx,field);
  return present;
 };
 const bool hasFit=has("fit"),hasScale=has("scale"),hasFormat=has("format"),hasClear=has("clear");
 const bool relative=hasFit||hasScale;
 if((hasFit&&(version<66||hasScale))||(hasScale&&version<67&&!target.history)||
    (version<67&&(hasClear||(relative&&hasFormat))))return false;
 if(!sourceShaderObject(ctx,value,(relative?1+unsigned(hasFormat):4)+unsigned(hasHistory)+unsigned(hasClear)))
  return false;
 if(hasFormat){
  std::string format;
  if(!sourceShaderString(ctx,value,"format",7,format))return false;
  if(format=="rgba8")target.format=TargetFormat::Rgba8;
  else if(format=="r8")target.format=TargetFormat::R8;
  else if(version<67)return false;
  else if(format=="r16f")target.format=TargetFormat::R16f;
  else if(format=="rg16f")target.format=TargetFormat::Rg16f;
  else if(format=="rgba16f")target.format=TargetFormat::Rgba16f;
  else return false;
 }
 if(hasClear&&!sourceShaderNumbers(ctx,value,"clear",target.clear.emplace(),4))return false;
 target.scale=hasScale?checkedindexprop(ctx,value,"scale"):0;
 if(hasScale&&target.scale<=0)return false;
 if(hasFit){
  target.fit=checkedindexprop(ctx,value,"fit");
  if(target.fit<=0)return false;
 }
 if(!relative){
  JSValue repeat=JS_GetPropertyStr(ctx,value,"repeat");
  const bool boolean=JS_IsBool(repeat);
  target.repeat=boolean&&JS_ToBool(ctx,repeat)>0;
  JS_FreeValue(ctx,repeat);
  if(!hasFormat||!boolean)return false;
  target.width=checkedindexprop(ctx,value,"width");
  target.height=checkedindexprop(ctx,value,"height");
 }
 return valid(target);
}
bool readSourceShaderGraphs(JSContext* ctx,JSValueConst root,double version,bool scene,
                            const std::vector<liveshell_source_shader::Program>& programs,
                            std::vector<liveshell_source_shader::Graph>& graphs){
 using namespace liveshell_source_shader;
 const bool ordered=version>=orderedGraphVersion;
 const auto graphLimit=version>=liveshell_content::expandedShaderCaptureManifestVersion?maxGraphs:legacyMaxGraphs;
 JSValue table=JS_GetPropertyStr(ctx,root,"shaderGraphs");
 const bool validTable=JS_IsUndefined(table)||(scene&&version>=33&&sourceShaderArray(ctx,table,graphLimit,[&](JSValueConst row){
  Graph graph;
  if(!sourceShaderObject(ctx,row,2)||!sourceShaderArrayProperty(ctx,row,"targets",ordered?maxGraphTargets:legacyMaxGraphTargets,[&](JSValueConst target){
   return sourceShaderTarget(ctx,target,version,graph.targets.emplace_back());
  })||!sourceShaderArrayProperty(ctx,row,"passes",ordered?maxGraphPasses:legacyMaxGraphPasses,[&](JSValueConst pass){
   return sourceShaderPass(ctx,pass,version,graph.passes.emplace_back());
  })||!valid(graph,programs,version>=34,ordered))return false;
  graphs.push_back(std::move(graph));
  return true;
 }));
 JS_FreeValue(ctx,table);
 return validTable;
}
bool sourceShaderEffect(JSContext* ctx,JSValueConst object,size_t programCount,liveshell_layers::Effect& effect){
 std::string type;
 if(!sourceShaderObject(ctx,object,2)||!sourceShaderString(ctx,object,"type",12,type)||type!=effect.type)return false;
 effect.shaderProgram=checkedindexprop(ctx,object,"program");
 return effect.shaderProgram>=0&&size_t(effect.shaderProgram)<programCount;
}
bool effectVector2(JSContext*,JSValueConst,const char*,std::array<double,2>&);
bool foliageParameters(JSContext* ctx,JSValueConst object,liveshell_layers::Effect& effect,bool maskAllowed) {
 JSPropertyEnum* keys=nullptr;
 uint32_t count=0;
 JSValue type=JS_GetPropertyStr(ctx,object,"type");
 const bool named=JS_IsString(type);
 JS_FreeValue(ctx,type);
 if(!named||JS_GetOwnPropertyNames(ctx,&keys,&count,object,JS_GPN_STRING_MASK|JS_GPN_SYMBOL_MASK)<0)return false;
 JS_FreePropertyEnum(ctx,keys,count);
 const bool masked=count==11&&maskAllowed;
 if(count!=9&&!masked)return false;
 const double required=std::numeric_limits<double>::quiet_NaN();
 auto& p=effect.foliage;
 p.strength=checkedpropnum(ctx,object,"strength",required);
 p.speed=checkedpropnum(ctx,object,"speed",required);
 p.phase=checkedpropnum(ctx,object,"phase",required);
 p.power=checkedpropnum(ctx,object,"power",required);
 p.ratio=checkedpropnum(ctx,object,"ratio",required);
 p.direction=checkedpropnum(ctx,object,"direction",required);
 p.noiseScale=checkedpropnum(ctx,object,"noiseScale",required);
 effect.foliageNoise=checkedindexprop(ctx,object,"noise",-2);
 if(masked){
  effect.mask=checkedindexprop(ctx,object,"mask",-2);
  effect.maskUvScale={0,0};
  if(effect.mask<0||!effectVector2(ctx,object,"maskUvScale",effect.maskUvScale))return false;
 }
 return liveshell_layers::valid_foliagesway(effect);
}
bool effectFrames(JSContext*c,JSValueConst o,const char*k,std::vector<liveshell_layers::Frame>& out){
 JSValue frames=JS_GetPropertyStr(c,o,k);
 if(JS_IsUndefined(frames)){JS_FreeValue(c,frames);return true;}
 if(!JS_IsArray(c,frames)){JS_FreeValue(c,frames);return false;}
 const int count=asint(propnum(c,frames,"length",-1));
 if(count<0||count>4096){JS_FreeValue(c,frames);return false;}
 for(int i=0;i<count;i++){JSValue frame=JS_GetPropertyUint32(c,frames,i);out.push_back({checkedindexprop(c,frame,"asset",-2),checkedpropnum(c,frame,"duration",-1)});JS_FreeValue(c,frame);}
 JS_FreeValue(c,frames);return true;
}
bool effectVector2(JSContext*c,JSValueConst o,const char*k,std::array<double,2>& out){
 JSValue values=JS_GetPropertyStr(c,o,k);
 if(JS_IsUndefined(values)){JS_FreeValue(c,values);return true;}
 if(!JS_IsArray(c,values)||propnum(c,values,"length",-1)!=2){JS_FreeValue(c,values);return false;}
 for(int i=0;i<2;i++){JSValue n=JS_GetPropertyUint32(c,values,i);out[i]=JS_IsNumber(n)?numeric(c,n,std::numeric_limits<double>::quiet_NaN()):std::numeric_limits<double>::quiet_NaN();JS_FreeValue(c,n);}
 JS_FreeValue(c,values);return true;
}
bool waterflowParameters(JSContext* ctx,JSValueConst object,liveshell_layers::Effect& effect) {
 JSPropertyEnum* keys=nullptr;
 uint32_t count=0;
 if(JS_GetOwnPropertyNames(ctx,&keys,&count,object,JS_GPN_STRING_MASK|JS_GPN_SYMBOL_MASK)<0)return false;
 JS_FreePropertyEnum(ctx,keys,count);
 if(count!=9)return false;
 const double required=std::numeric_limits<double>::quiet_NaN();
 auto& params=effect.waterflow;
 params.speed=checkedpropnum(ctx,object,"speed",required);
 params.strength=checkedpropnum(ctx,object,"strength",required);
 params.phaseScale=checkedpropnum(ctx,object,"phaseScale",required);
 params.feather=checkedpropnum(ctx,object,"feather",required);
 effect.flow=checkedindexprop(ctx,object,"flow",-2);
 effect.timeOffset=checkedindexprop(ctx,object,"timeOffset",-2);
 effect.flowUvScale={0,0};
 JSValue linear=JS_GetPropertyStr(ctx,object,"linearBlend");
 const bool boolean=JS_IsBool(linear);
 params.linearBlend=boolean&&JS_ToBool(ctx,linear)>0;
 JS_FreeValue(ctx,linear);
 return boolean&&effectVector2(ctx,object,"flowUvScale",effect.flowUvScale)&&
    liveshell_layers::valid_waterflow(effect);
}
bool waterrippleParameters(JSContext* ctx,JSValueConst object,liveshell_layers::Effect& effect) {
 JSPropertyEnum* keys=nullptr;
 uint32_t count=0;
 if(JS_GetOwnPropertyNames(ctx,&keys,&count,object,JS_GPN_STRING_MASK|JS_GPN_SYMBOL_MASK)<0)return false;
 JS_FreePropertyEnum(ctx,keys,count);
 if(count!=17)return false;
 const double missing=std::numeric_limits<double>::quiet_NaN();
 const auto number=[&](const char* key){return checkedpropnum(ctx,object,key,missing);};
 const auto boolean=[&](const char* key,bool& result){
  JSValue value=JS_GetPropertyStr(ctx,object,key);
  const bool valid=JS_IsBool(value);
  if(valid)result=JS_ToBool(ctx,value)>0;
  JS_FreeValue(ctx,value);
  return valid;
 };
 auto& p=effect.waterripple;
 p.animationSpeed=number("animationSpeed");p.scale=number("scale");p.scrollSpeed=number("scrollSpeed");
 p.direction=number("direction");p.ratio=number("ratio");p.strength=number("strength");
 p.specularPower=number("specularPower");p.specularStrength=number("specularStrength");
 if(!boolean("reverseScroll",p.reverseScroll)||!boolean("specular",p.specular)||
    !boolean("perspective",p.perspective))return false;
 auto vector=[&](JSValueConst values,auto& output){
  if(!JS_IsArray(ctx,values)||propnum(ctx,values,"length",-1)!=output.size())return false;
  for(uint32_t i=0;i<output.size();++i){
   JSValue value=JS_GetPropertyUint32(ctx,values,i);
   output[i]=JS_IsNumber(value)?numeric(ctx,value,missing):missing;
   JS_FreeValue(ctx,value);
   if(!std::isfinite(output[i]))return false;
  }
  return true;
 };
 JSValue color=JS_GetPropertyStr(ctx,object,"specularColor");
 const bool colorValid=vector(color,p.specularColor);
 JS_FreeValue(ctx,color);
 if(!colorValid)return false;
 JSValue points=JS_GetPropertyStr(ctx,object,"points");
 bool pointsValid=JS_IsArray(ctx,points)&&propnum(ctx,points,"length",-1)==p.points.size();
 for(uint32_t i=0;i<p.points.size()&&pointsValid;++i){
  JSValue point=JS_GetPropertyUint32(ctx,points,i);
  pointsValid=vector(point,p.points[i]);
  JS_FreeValue(ctx,point);
 }
 JS_FreeValue(ctx,points);
 effect.flow=checkedindexprop(ctx,object,"flow",-2);
 effect.mask=checkedindexprop(ctx,object,"mask",-2);
 effect.maskUvScale={0,0};
 return pointsValid&&effectVector2(ctx,object,"maskUvScale",effect.maskUvScale)&&
    liveshell_layers::valid_waterripple(effect);
}
bool tintParameters(JSContext* ctx,JSValueConst object,liveshell_layers::Effect& effect) {
 JSPropertyEnum* keys=nullptr;
 uint32_t count=0;
 if(JS_GetOwnPropertyNames(ctx,&keys,&count,object,JS_GPN_STRING_MASK|JS_GPN_SYMBOL_MASK)<0)return false;
 JS_FreePropertyEnum(ctx,keys,count);
 if(count!=7)return false;
 const double missing=std::numeric_limits<double>::quiet_NaN();
 auto& params=effect.tint.emplace();
 params.blendMode=checkedindexprop(ctx,object,"blendMode",-1);
 params.opacity=checkedpropnum(ctx,object,"opacity",missing);
 effect.mask=checkedindexprop(ctx,object,"mask",-2);
 effect.maskUvScale={0,0};
 JSValue opaque=JS_GetPropertyStr(ctx,object,"opaqueNormal");
 const bool boolean=JS_IsBool(opaque);
 params.opaqueNormal=boolean&&JS_ToBool(ctx,opaque)>0;
 JS_FreeValue(ctx,opaque);
 JSValue color=JS_GetPropertyStr(ctx,object,"color");
 const bool vector=JS_IsArray(ctx,color)&&propnum(ctx,color,"length",-1)==3;
 if(vector)for(uint32_t i=0;i<3;++i){
  JSValue channel=JS_GetPropertyUint32(ctx,color,i);
  params.color[i]=JS_IsNumber(channel)?numeric(ctx,channel,missing):missing;
  JS_FreeValue(ctx,channel);
 }
 JS_FreeValue(ctx,color);
 return boolean&&vector&&effectVector2(ctx,object,"maskUvScale",effect.maskUvScale)&&
    liveshell_layers::valid_filter_options(effect);
}
bool textureBlendParameters(JSContext* ctx,JSValueConst object,liveshell_layers::Effect& effect) {
 JSPropertyEnum* keys=nullptr;
 uint32_t count=0;
 if(JS_GetOwnPropertyNames(ctx,&keys,&count,object,JS_GPN_STRING_MASK|JS_GPN_SYMBOL_MASK)<0)return false;
 JS_FreePropertyEnum(ctx,keys,count);
 if(count!=(liveshell_scene_artwork::isProvider(effect.mediaArtwork)?6u:5u))return false;
 auto& params=effect.textureBlend.emplace();
 params.blendMode=checkedindexprop(ctx,object,"blendMode",-1);
 params.multiply=checkedpropnum(ctx,object,"multiply",std::numeric_limits<double>::quiet_NaN());
 effect.flow=checkedindexprop(ctx,object,"texture",-1);
 effect.flowUvScale={0,0};
 return effectVector2(ctx,object,"textureUvScale",effect.flowUvScale)&&
    liveshell_layers::valid_filter_options(effect);
}
bool quarterBlurParameters(JSContext* ctx,JSValueConst object,liveshell_layers::Effect& effect) {
 JSPropertyEnum* keys=nullptr;
 uint32_t count=0;
 if(JS_GetOwnPropertyNames(ctx,&keys,&count,object,JS_GPN_STRING_MASK|JS_GPN_SYMBOL_MASK)<0)return false;
 JS_FreePropertyEnum(ctx,keys,count);
 if(count!=10)return false;
 const double missing=std::numeric_limits<double>::quiet_NaN();
 const auto vector=[&](const char* key,auto& output){
  JSValue array=JS_GetPropertyStr(ctx,object,key);
  bool valid=JS_IsArray(ctx,array)&&propnum(ctx,array,"length",-1)==output.size();
  for(uint32_t i=0;valid&&i<output.size();++i){
   JSValue entry=JS_GetPropertyUint32(ctx,array,i);
   valid=JS_IsNumber(entry);
   if(valid)output[i]=numeric(ctx,entry,missing);
   JS_FreeValue(ctx,entry);
  }
  JS_FreeValue(ctx,array);
  return valid;
 };
 auto& p=effect.quarterBlur.emplace();
 std::array<double,2> kernels{};
 if(!vector("kernels",kernels)||!vector("scale",p.scale)||!vector("compositeColor",p.color)||
    !vector("compositeOffset",p.offset)||!vector("maskUvScale",effect.maskUvScale))return false;
 for(size_t i=0;i<kernels.size();++i){
  if(kernels[i]!=3&&kernels[i]!=7&&kernels[i]!=13)return false;
  p.kernels[i]=int(kernels[i]);
 }
 p.composite=checkedindexprop(ctx,object,"composite",-1);
 p.alpha=checkedpropnum(ctx,object,"compositeAlpha",missing);
 effect.mask=checkedindexprop(ctx,object,"mask",-2);
 JSValue blurAlpha=JS_GetPropertyStr(ctx,object,"blurAlpha");
 const bool boolean=JS_IsBool(blurAlpha);
 p.blurAlpha=boolean&&JS_ToBool(ctx,blurAlpha)>0;
 JS_FreeValue(ctx,blurAlpha);
 return boolean&&liveshell_layers::valid_filter_options(effect);
}
// Parameterized filters require explicit numeric controls and exact keys.
bool shineParameters(JSContext* ctx,JSValueConst object,liveshell_layers::Effect& effect) {
 JSPropertyEnum* keys=nullptr;uint32_t count=0;
 JSValue type=JS_GetPropertyStr(ctx,object,"type");
 const bool named=JS_IsString(type);JS_FreeValue(ctx,type);
 if(!named||JS_GetOwnPropertyNames(ctx,&keys,&count,object,JS_GPN_STRING_MASK|JS_GPN_SYMBOL_MASK)<0)return false;
 JS_FreePropertyEnum(ctx,keys,count);
 const bool godRays=effect.type=="godrays";
 if(count!=(godRays?20:17))return false;
 const double required=std::numeric_limits<double>::quiet_NaN();
 const auto scalar=[&](const char* key){return checkedpropnum(ctx,object,key,required);};
 const auto index=[&](const char* key){return checkedindexprop(ctx,object,key,-2);};
 const auto vector=[&](const char* key, auto& output){
  JSValue array=JS_GetPropertyStr(ctx,object,key);
  bool valid=JS_IsArray(ctx,array)&&propnum(ctx,array,"length",-1)==output.size();
  for(uint32_t i=0;valid&&i<output.size();++i){
   JSValue element=JS_GetPropertyUint32(ctx,array,i);
   const double value=JS_IsNumber(element)?numeric(ctx,element,required):required;
   JS_FreeValue(ctx,element);
   using Element=typename std::decay_t<decltype(output)>::value_type;
   if constexpr(std::is_integral_v<Element>){
    valid=std::isfinite(value)&&std::floor(value)==value&&value>=0&&value<=2;
    if(valid)output[i]=int(value);
   }else output[i]=value;
  }
  JS_FreeValue(ctx,array);return valid;
 };
 auto& p=effect.shine.emplace();
 p.threshold=scalar("threshold");p.noiseAmount=scalar("noiseAmount");
 p.noiseScale=scalar("noiseScale");p.noiseSpeed=scalar("noiseSpeed");
 p.length=scalar("length");p.intensity=scalar("intensity");p.direction=scalar("direction");p.speed=scalar("speed");
 p.edges=index("edges");p.samples=index("samples");
 if(!vector("blurScale",p.blurScale)||!vector("color",p.color)||!vector("kernels",p.kernels))return false;
 effect.shineNoise=index("noise");effect.shineMask=index("mask");
 JSValue copy=JS_GetPropertyStr(ctx,object,"copyBackground");
 const bool boolean=JS_IsBool(copy);
 if(boolean)effect.shineCopyBackground=JS_ToBool(ctx,copy)>0;
 JS_FreeValue(ctx,copy);
 if(godRays){
  auto& rays=p.godRays.emplace();
  if(!vector("center",rays.center))return false;
  rays.noiseSmoothness=scalar("noiseSmoothness");
  JSValue directional=JS_GetPropertyStr(ctx,object,"directional");
  const bool valid=JS_IsBool(directional);
  if(valid)rays.directional=JS_ToBool(ctx,directional)>0;
  JS_FreeValue(ctx,directional);
  if(!valid)return false;
 }
 return boolean&&liveshell_layers::valid_filter_options(effect);
}
bool gradientParameters(JSContext* ctx,JSValueConst object,liveshell_layers::Effect& effect,double version) {
 JSPropertyEnum* keys=nullptr;uint32_t count=0;
 JSValue type=JS_GetPropertyStr(ctx,object,"type");
 const bool named=JS_IsString(type);JS_FreeValue(ctx,type);
 if(!named||JS_GetOwnPropertyNames(ctx,&keys,&count,object,JS_GPN_STRING_MASK|JS_GPN_SYMBOL_MASK)<0)return false;
 JS_FreePropertyEnum(ctx,keys,count);
 JSValue blend=JS_GetPropertyStr(ctx,object,"blendMode");
 const bool hasBlend=!JS_IsUndefined(blend);JS_FreeValue(ctx,blend);
 JSValue visible=JS_GetPropertyStr(ctx,object,"visible");
 const bool hasVisibility=!JS_IsUndefined(visible);
 const bool visibilityValid=!hasVisibility||(version>=23&&JS_IsBool(visible));
 if(hasVisibility&&visibilityValid)effect.gradientVisible=JS_ToBool(ctx,visible)>0;
 JS_FreeValue(ctx,visible);
 if(count!=9+unsigned(hasBlend)+unsigned(hasVisibility)||(hasBlend&&version<21)||!visibilityValid)return false;
 const double required=std::numeric_limits<double>::quiet_NaN();
 const auto color=[&](const char* key,std::array<double,3>& output){
  JSValue array=JS_GetPropertyStr(ctx,object,key);
  const bool valid=JS_IsArray(ctx,array)&&propnum(ctx,array,"length",-1)==3;
  if(valid)for(uint32_t i=0;i<3;++i){
   JSValue element=JS_GetPropertyUint32(ctx,array,i);
   output[i]=JS_IsNumber(element)?numeric(ctx,element,required):required;
   JS_FreeValue(ctx,element);
  }
  JS_FreeValue(ctx,array);return valid;
 };
 auto& p=effect.gradientColor.emplace();
 p.amount=checkedpropnum(ctx,object,"amount",required);
 p.hueSpeed=checkedpropnum(ctx,object,"hueSpeed",required);
 p.oscillate=checkedpropnum(ctx,object,"oscillate",required);
 p.opacity=checkedpropnum(ctx,object,"opacity",required);
 p.axis=checkedindexprop(ctx,object,"axis",-2);
 if(hasBlend)p.blendMode=checkedindexprop(ctx,object,"blendMode",-2);
 effect.gradientMask=checkedindexprop(ctx,object,"mask",-2);
 return color("color1",p.color1)&&color("color2",p.color2)&&liveshell_layers::valid_filter_options(effect);
}
bool filterParameters(JSContext*c,JSValueConst o,liveshell_layers::Effect& effect,int version){
 const bool contrast=effect.type=="localcontrast";
 const bool allowPreserveAlpha=!contrast&&version>=preciseBlurPreserveAlphaManifestVersion;
 const char* parameter=contrast?"strength":"kernel";
 JSValue type=JS_GetPropertyStr(c,o,"type");
 bool valid=JS_IsObject(o)&&JS_IsString(type);JS_FreeValue(c,type);
 JSPropertyEnum* keys=nullptr;uint32_t count=0;
 if(valid){
  valid=JS_GetOwnPropertyNames(c,&keys,&count,o,JS_GPN_STRING_MASK|JS_GPN_SYMBOL_MASK)==0&&
   (count==3||(allowPreserveAlpha&&count==4));
  unsigned fields=0;
  if(valid)for(uint32_t i=0;i<count;++i){
   const char* key=JS_AtomToCString(c,keys[i].atom);
   unsigned bit=key&&strcmp(key,"type")==0?1:key&&strcmp(key,parameter)==0?2:key&&strcmp(key,"scale")==0?4:
    key&&allowPreserveAlpha&&strcmp(key,"preserveAlpha")==0?8:0;
   JS_FreeCString(c,key);if(!bit||(fields&bit)){valid=false;break;}fields|=bit;
  }
  valid=valid&&(fields&7)==7;
  if(valid&&(fields&8)){
   JSValue preserve=JS_GetPropertyStr(c,o,"preserveAlpha");
   valid=JS_IsBool(preserve)&&JS_ToBool(c,preserve)>0;
   JS_FreeValue(c,preserve);
   effect.preserveBlurAlpha=valid;
  }
 }
 if(keys)JS_FreePropertyEnum(c,keys,count);
 if(!valid)return false;
 const double number=checkedpropnum(c,o,parameter,std::numeric_limits<double>::quiet_NaN());
 if(contrast)effect.amount=number;
 else{
  if(number!=3&&number!=7&&number!=13)return false;
  effect.blurKernel=int(number);
 }
 JSValue scale=JS_GetPropertyStr(c,o,"scale");
 valid=JS_IsArray(c,scale)&&propnum(c,scale,"length",-1)==2;
 if(valid)for(uint32_t i=0;i<2;++i){
  JSValue value=JS_GetPropertyUint32(c,scale,i);double scalar=0;
  const bool numeric=JS_IsNumber(value)&&JS_ToFloat64(c,&scalar,value)==0;
  JS_FreeValue(c,value);if(!numeric){valid=false;break;}effect.blurScale[i]=scalar;
 }
 JS_FreeValue(c,scale);
 return valid&&liveshell_layers::valid_filter_options(effect);
}
bool effectBool(JSContext*c,JSValueConst o,const char*k,bool& out){
 JSValue v=JS_GetPropertyStr(c,o,k);const bool valid=JS_IsUndefined(v)||JS_IsBool(v);
 if(JS_IsBool(v))out=JS_ToBool(c,v)>0;
 JS_FreeValue(c,v);return valid;
}
bool waterParameters(JSContext*c,JSValueConst o,liveshell_waterwaves::Params& p){
 p.speed=checkedpropnum(c,o,"speed",5);p.scale=checkedpropnum(c,o,"scale",200);p.exponent=checkedpropnum(c,o,"exponent",1);p.strength=checkedpropnum(c,o,"strength",.1);p.direction=checkedpropnum(c,o,"direction",0);
 p.speed2=checkedpropnum(c,o,"speed2",3);p.scale2=checkedpropnum(c,o,"scale2",66);p.offset2=checkedpropnum(c,o,"offset2",0);p.exponent2=checkedpropnum(c,o,"exponent2",1);p.direction2=checkedpropnum(c,o,"direction2",0);
 if(!effectBool(c,o,"dualWaves",p.dualWaves)||!effectBool(c,o,"perspective",p.perspective))return false;
 JSValue points=JS_GetPropertyStr(c,o,"points");
 if(JS_IsUndefined(points)){JS_FreeValue(c,points);return true;}
 if(!JS_IsArray(c,points)||propnum(c,points,"length",-1)!=4){JS_FreeValue(c,points);return false;}
 for(int i=0;i<4;i++){
  JSValue point=JS_GetPropertyUint32(c,points,i);
  if(!JS_IsArray(c,point)||propnum(c,point,"length",-1)!=2){JS_FreeValue(c,point);JS_FreeValue(c,points);return false;}
  for(int j=0;j<2;j++){JSValue n=JS_GetPropertyUint32(c,point,j);p.points[i][j]=JS_IsNumber(n)?numeric(c,n,std::numeric_limits<double>::quiet_NaN()):std::numeric_limits<double>::quiet_NaN();JS_FreeValue(c,n);}
  JS_FreeValue(c,point);
 }
 JS_FreeValue(c,points);return true;
}
bool shakeParameters(JSContext*c,JSValueConst o,liveshell_shake::Params& p){
 p.speed=checkedpropnum(c,o,"speed",1);p.strength=checkedpropnum(c,o,"strength",.1);
 p.direction=checkedindexprop(c,o,"direction",0);
 return effectVector2(c,o,"friction",p.friction)&&effectVector2(c,o,"bounds",p.bounds)&&effectBool(c,o,"noise",p.noise);
}
template<size_t N>void vectorprop(JSContext*c,JSValueConst o,const char*k,std::array<double,N>&out){JSValue a=JS_GetPropertyStr(c,o,k);for(size_t i=0;i<N;++i)out[i]=indexnum(c,a,int(i),out[i]);JS_FreeValue(c,a);}
Blend blend(const std::string&s){if(s=="copy")return Blend::Copy;if(s=="lighter")return Blend::Lighter;if(s=="screen")return Blend::Screen;if(s=="multiply")return Blend::Multiply;if(s=="source-in")return Blend::SourceIn;if(s=="source-atop")return Blend::SourceAtop;if(s=="destination-in")return Blend::DestinationIn;if(s=="destination-out")return Blend::DestinationOut;return Blend::SourceOver;}
Color color(std::string s){
	if(s=="transparent")return {0,0,0,0};if(s=="white")return {255,255,255,255};
	if(s=="red")return {255,0,0,255};if(s=="green")return {0,128,0,255};if(s=="blue")return {0,0,255,255};
	if(s=="yellow")return {255,255,0,255};if(s=="cyan")return {0,255,255,255};if(s=="magenta")return {255,0,255,255};
	if(!s.empty()&&s[0]=='#'){unsigned n=0;if(s.size()==4&&sscanf(s.c_str()+1,"%x",&n)==1)return {uint8_t(((n>>8)&15)*17),uint8_t(((n>>4)&15)*17),uint8_t((n&15)*17),255};if(s.size()==7&&sscanf(s.c_str()+1,"%x",&n)==1)return {uint8_t(n>>16),uint8_t(n>>8),uint8_t(n),255};}
	if(s.rfind("rgb",0)==0){auto p=s.find('(');if(p!=std::string::npos)s=s.substr(p+1);for(char&x:s)if(x==','||x=='/'||x==')')x=' ';double r=0,g=0,b=0,a=1;if(sscanf(s.c_str(),"%lf %lf %lf %lf",&r,&g,&b,&a)>=3)return {byte(r),byte(g),byte(b),byte(a*255)};}
	if(s.rfind("hsl",0)==0){auto p=s.find('(');if(p!=std::string::npos)s=s.substr(p+1);for(char&x:s)if(x==','||x=='%'||x=='/'||x==')')x=' ';double h=0,sat=0,l=0,a=1;if(sscanf(s.c_str(),"%lf %lf %lf %lf",&h,&sat,&l,&a)>=3){h=std::fmod(h,360.0);if(h<0)h+=360;sat=std::clamp(sat/100,0.0,1.0);l=std::clamp(l/100,0.0,1.0);double chroma=(1-std::abs(2*l-1))*sat,x=chroma*(1-std::abs(std::fmod(h/60,2.0)-1)),m=l-chroma/2;double r=0,g=0,b=0;int sector=asint(h/60);if(sector==0){r=chroma;g=x;}else if(sector==1){r=x;g=chroma;}else if(sector==2){g=chroma;b=x;}else if(sector==3){g=x;b=chroma;}else if(sector==4){r=x;b=chroma;}else{r=chroma;b=x;}return {byte((r+m)*255),byte((g+m)*255),byte((b+m)*255),byte(a*255)};}}
	return {0,0,0,255};
}
uint32_t le32(const uint8_t*p){return uint32_t(p[0])|(uint32_t(p[1])<<8)|(uint32_t(p[2])<<16)|(uint32_t(p[3])<<24);}
// Provided text uses the same one-run mask as the isolated Canvas proof.
bool drawFontRun(Canvas& canvas,const web_font_run::Run& run,size_t length,double x,double y,const Paint& brush,
                 double alignment,double maxWidth){
 if(!length||!liveshell_canvas::number(x)||!liveshell_canvas::number(y))return true;
 const double advance=run.metrics().width,width=std::min(advance,maxWidth);
 const double scale=advance>0?width/advance:1;
 x-=alignment*width;
 if(!(scale>0)||!liveshell_canvas::number(x))return true;
 const size_t count=run.placement_count();
 if(!count)return canvas.fillCoverage(x,y,0,0,brush,[](double,double){return 0.;},1,8u<<20);
 const auto* p=run.placements();double left=p[0].left,right=p[0].right,top=p[0].top,bottom=p[0].bottom;
 for(size_t i=1;i<count;++i){left=std::min(left,p[i].left);right=std::max(right,p[i].right);top=std::min(top,p[i].top);bottom=std::max(bottom,p[i].bottom);}
 const auto paintCost=brush.kind==Paint::Kind::Pattern&&brush.tile.smoothing?4u:0u;
 return canvas.fillCoverage(x+left*scale,y+top,(right-left)*scale,bottom-top,brush,
     [&](double u,double v){return run.coverage((u-x)/scale,v-y);},std::max(size_t(1),count)+paintCost,8u<<20);
}
// Legacy bitmap operations observe at most16384 bytes and stop at NUL. Keep
// the NUL until font resolution so unsupported runs cannot select a partial face.
bool textBytes(JSContext* c,JSValueConst value,std::string& out){
 size_t size=0;const char* bytes=JS_ToCStringLen(c,&size,value);if(!bytes)return false;
 out.assign(bytes,std::min(size,size_t(16384)));JS_FreeCString(c,bytes);return true;
}
void legacyText(std::string& value){const auto zero=value.find('\0');if(zero!=std::string::npos)value.resize(zero);}

template<std::size_t N>
bool webNumberFields(JSContext* ctx,JSValueConst row,std::array<double,N>& values,std::uint32_t start=0){
 const double invalid=std::numeric_limits<double>::quiet_NaN();
 for(std::uint32_t i=0;i<values.size();++i){
  JSValue entry=JS_GetPropertyUint32(ctx,row,start+i);
  values[i]=JS_IsNumber(entry)?numeric(ctx,entry,invalid):invalid;
  JS_FreeValue(ctx,entry);
  if(!std::isfinite(values[i]))return false;
 }
 return true;
}
template<std::size_t N>
bool webNumberRow(JSContext* ctx,JSValueConst row,std::array<double,N>& values){
 return JS_IsArray(ctx,row)==1&&propnum(ctx,row,"length",-1)==N&&webNumberFields(ctx,row,values);
}
bool webColorFilterStage(JSContext* ctx,JSValueConst row,liveshell_canvas_color_filter::Filter& filter){
 using namespace liveshell_canvas_color_filter;
 if(JS_IsArray(ctx,row)==1&&indexnum(ctx,row,0,-1)==int(Kind::DropShadow)){
  std::array<double,8> fields{};
  return webNumberRow(ctx,row,fields)&&filter.appendDropShadow(fields[1],fields[2],fields[3],
      {fields[4]/255.,fields[5]/255.,fields[6]/255.,fields[7]/255.});
 }
 std::array<double,2> fields{};
 if(!webNumberRow(ctx,row,fields)||fields[0]<0||fields[0]>int(Kind::Blur)||std::floor(fields[0])!=fields[0])return false;
 return filter.append(Kind(int(fields[0])),fields[1]);
}
bool webMediaFilterList(JSContext* ctx,JSValueConst row,liveshell_canvas_color_filter::Filter& filter){
 using namespace liveshell_canvas_color_filter;
 if(JS_IsArray(ctx,row)!=1)return false;
 const double length=propnum(ctx,row,"length",-1);
 if(!(length>=0&&length<=Filter::max_stages)||std::floor(length)!=length)return false;
 for(std::uint32_t i=0;i<std::uint32_t(length);++i){
  JSValue stage=JS_GetPropertyUint32(ctx,row,i);
  const bool valid=webColorFilterStage(ctx,stage,filter);
  JS_FreeValue(ctx,stage);
  if(!valid)return false;
 }
 return true;
}
bool rgbByte(double n){return n>=0&&n<=255&&std::floor(n)==n;}

bool viewportPaint(JSContext* ctx,JSValueConst layer,int width,int height,Paint& out){
 std::array<double,7> values{};
 if(!webNumberRow(ctx,layer,values)||!std::all_of(values.begin(),values.begin()+3,rgbByte)||
    !std::all_of(values.begin()+3,values.end(),[](double n){return n>=0&&n<=1;}))return false;
 if(values[3]>=values[4])return false;
 out=Paint::viewportEllipse(width,height,{uint8_t(values[0]),uint8_t(values[1]),uint8_t(values[2]),255},
     values[3],values[4],values[5],values[6]);
 return true;
}
bool bottomGradientPaint(JSContext* ctx,JSValueConst layer,int width,int height,Paint& out){
 std::array<double,6> values{};
 if(!webNumberRow(ctx,layer,values)||!std::all_of(values.begin(),values.end(),rgbByte))return false;
 const auto [r,g,b,re,ge,be]=values;
 out=Paint::cssBottomGradient(width,height,{uint8_t(r),uint8_t(g),uint8_t(b),255},
     {uint8_t(re),uint8_t(ge),uint8_t(be),255});
 return true;
}

using WebRect=liveshell_web::CanvasBackend::Rect;
bool cssEffectPaint(JSContext* ctx,JSValueConst effect,Paint& paint){
 if(!JS_IsArray(ctx,effect))return false;
 const double length=propnum(ctx,effect,"length",-1);
 JSValue tag=JS_GetPropertyUint32(ctx,effect,0);
 const auto kind=JS_IsString(tag)?string(ctx,tag):std::string{};
 JS_FreeValue(ctx,tag);
 const auto extent=[](double n){return n>=1./1024&&n<=65536;};
 if(length==8&&kind=="radial"){
  auto& fields=paint.cssEffect;
  if(!webNumberFields(ctx,effect,fields,1)||std::abs(fields[0])>65536||std::abs(fields[1])>65536||
     !std::all_of(fields.begin()+2,fields.end(),extent))return false;
  JSValue stops=JS_GetPropertyUint32(ctx,effect,7);
  const auto count=asint(propnum(ctx,stops,"length",-1));
  bool valid=JS_IsArray(ctx,stops)&&count>=2&&count<=int(Paint::cssRadialStopLimit);
  double previous=0;
  for(int i=0;valid&&i<count;++i){
   JSValue stop=JS_GetPropertyUint32(ctx,stops,i);
   std::array<double,4> values{};
   const bool parsed=webNumberRow(ctx,stop,values);
   JS_FreeValue(ctx,stop);
   const auto [offset,r,g,b]=values;
   valid=parsed&&offset>=previous&&offset<=1&&rgbByte(r)&&rgbByte(g)&&rgbByte(b);
   if(valid){
    paint.stops.push_back({offset,{uint8_t(r),uint8_t(g),uint8_t(b),255}});
    previous=offset;
   }
  }
  JS_FreeValue(ctx,stops);
  if(!valid)return false;
  paint.kind=Paint::Kind::CssTiledRadial;
  return true;
 }
 if(length==6&&kind=="inset"){
  std::array<double,5> fields{};
  if(!webNumberFields(ctx,effect,fields,1))return false;
  const auto [x,y,rx,ry,opacity]=fields;
  if(std::abs(x)>65536||std::abs(y)>65536||!extent(rx)||!extent(ry)||opacity<0||opacity>1)return false;
  paint.kind=Paint::Kind::CssInsetEllipse;
  paint.cssEffect={x,y,rx,ry,opacity,0};
  return true;
 }
 if(length==4&&kind=="outer"){
  std::array<double,2> direction{};
  if(!webNumberFields(ctx,effect,direction,1)||
     std::abs(std::hypot(direction[0],direction[1])-1.)>1e-6)return false;
  JSValue rows=JS_GetPropertyUint32(ctx,effect,3);
  const auto count=asint(propnum(ctx,rows,"length",-1));
  bool valid=JS_IsArray(ctx,rows)&&count>=1&&count<=int(Paint::cssOuterShadowLimit);
  if(valid)paint.cssShadowEllipses.reserve(count);
  for(int i=0;valid&&i<count;++i){
   JSValue row=JS_GetPropertyUint32(ctx,rows,i);
   std::array<double,4> values{};
   valid=webNumberRow(ctx,row,values)&&std::abs(values[0])<=65536&&std::abs(values[1])<=65536&&
     extent(values[2])&&extent(values[3]);
   JS_FreeValue(ctx,row);
   if(valid)paint.cssShadowEllipses.push_back(values);
  }
  JS_FreeValue(ctx,rows);
  if(!valid)return false;
  paint.kind=Paint::Kind::CssOuterShadow;
  paint.cssEffect={direction[0],direction[1],0,0,0,0};
  return true;
 }
 return false;
}
bool cssEllipsePaint(JSContext* ctx,JSValueConst row,const Canvas& target,WebRect& area,Paint& out){
 if(!JS_IsArray(ctx,row))return false;
 const double length=propnum(ctx,row,"length",-1);
 std::array<double,9> values{};
 if((length!=9&&length!=10)||!webNumberFields(ctx,row,values))return false;
 const auto [x,y,rx,ry,stroke,r,g,b,alpha]=values;
 if(std::abs(x)>16384||std::abs(y)>16384||rx<=0||rx>4096||ry<=0||ry>4096||
    stroke<0||stroke>4096||!rgbByte(r)||!rgbByte(g)||!rgbByte(b)||alpha<0||alpha>1)return false;
 out=Paint::cssEllipse(x,y,rx,ry,stroke,{uint8_t(r),uint8_t(g),uint8_t(b),byte(alpha*255)});
 if(length==10){
  if(stroke!=0||alpha!=1)return false;
  JSValue effect=JS_GetPropertyUint32(ctx,row,9);
  const bool valid=cssEffectPaint(ctx,effect,out);
  JS_FreeValue(ctx,effect);
  if(!valid)return false;
 }
 double x0=x-rx,y0=y-ry,x1=x+rx,y1=y+ry;
 if(out.kind==Paint::Kind::CssOuterShadow){
  const double cos=out.cssEffect[0],sin=out.cssEffect[1];
  x0=y0=std::numeric_limits<double>::infinity();
  x1=y1=-x0;
  for(const auto& [sx,sy,srx,sry]:out.cssShadowEllipses){
   const double cx=x+cos*sx-sin*sy,cy=y+sin*sx+cos*sy;
   const double dx=std::hypot(cos*srx,sin*sry),dy=std::hypot(sin*srx,cos*sry);
   x0=std::min(x0,cx-dx); y0=std::min(y0,cy-dy);
   x1=std::max(x1,cx+dx); y1=std::max(y1,cy+dy);
  }
 }
 // Include all four subpixel samples along each edge.
 const double left=std::max(0.,std::floor(x0)),top=std::max(0.,std::floor(y0));
 const double right=std::min(double(target.width),std::ceil(x1));
 const double bottom=std::min(double(target.height),std::ceil(y1));
 area={left,top,right-left,bottom-top};
 return true;
}

bool cssRectanglePaint(JSContext* ctx,JSValueConst row,const Canvas& target,WebRect& area,Paint& out){
 std::array<double,8> values{};
 if(!webNumberRow(ctx,row,values))return false;
 const auto [x,y,w,h,r,g,b,alpha]=values;
 if(x<0||y<0||w<=0||h<=0||x+w>target.width||y+h>target.height||
    !std::all_of(values.begin(),values.begin()+4,[](double n){return n==std::floor(n);})||
    !rgbByte(r)||!rgbByte(g)||!rgbByte(b)||alpha<0||alpha>1)return false;
 area={x,y,w,h};
 out=Paint(Color{uint8_t(r),uint8_t(g),uint8_t(b),byte(alpha*255)});
 return true;
}

}
struct Engine::Impl {
	struct Handle{
		Canvas canvas{0,0};
		Impl*owner;
		Canvas::Extent extent;
		bool imageAsset=false,bundleAsset=false,videoFrame=false,patternSnapshot=false,decodedBitmap=false;
		bool immutableSnapshot() const {return patternSnapshot||decodedBitmap;}
		liveshell_web::CanvasPath path{};
	};
	using Backend=liveshell_web::CanvasBackend;
	struct WebBackdropCache {
		Canvas formatted{0,0};
		std::vector<uint8_t> source_pixels;
		int source_width=0,source_height=0;
		Backend::ImageDraw rect{};
		std::array<uint8_t,4> matte{};
		double opacity=1;
		bool has_rgb_at_zero_alpha=false;
	};
	struct WebMaskCache {
		Canvas texture{0,0};
		JSValue geometry=JS_UNDEFINED;
		std::array<double,2> pivot{};
		liveshell_css_shadow::Disk clip{};
		Color color{};
		uint64_t lastUse=0;
	};
	JSRuntime*rt=nullptr;JSContext*ctx=nullptr;
	std::vector<JSValue>assets;std::map<std::string,size_t>asset_names;
	bool scene_data=false,asset_only=false;std::vector<const Canvas*>scene_assets;
	std::vector<liveshell_source_shader::Program> scene_programs;
	std::vector<liveshell_source_shader::Graph> scene_shader_graphs;
	liveshell_layers::Scene scene;Canvas output{320,180};
	liveshell_layers::ParticlePlayback particle_playback;
	liveshell_parallax::Motion parallax_motion;
	std::optional<liveshell_particle_pointer::Point> pending_particle_pointer;
	std::optional<liveshell_layers::ShaderPointer> scene_shader_pointer;
	std::optional<liveshell_web_audio::Spectrum> scene_audio_spectrum;
	std::unique_ptr<liveshell_audio_pcm::Analyzer> audio_pcm;
	bool scene_shader_audio=false;
	bool scene_particle_audio=false;
	bool scene_uses_artwork=false;
	std::array<std::optional<Canvas>,2> scene_artwork;
	liveshell_scene_artwork::Indices appendSceneArtwork(std::vector<const Canvas*>& images) const {
		auto indices=liveshell_scene_artwork::no_indices;
		for(std::size_t i=0;i<scene_artwork.size();++i)if(scene_artwork[i]){
			indices[i]=int(images.size());images.push_back(&*scene_artwork[i]);
		}
		return indices;
	}
	std::unique_ptr<Canvas> web_group,web_image_group;
	WebBackdropCache web_backdrop;
	std::array<WebMaskCache,liveshell_css_shadow::cacheLimit> web_masks;
	uint64_t web_mask_use=0;
	int web_gpu_width=320;
	bool web_budget_exceeded=false,web_paused=false;
	std::optional<std::array<double,2>> web_pending_pointer;
	std::optional<liveshell_web_audio::Spectrum> web_pending_audio;
	int web_frame_rate=defaultWebFrameRate;
	std::unique_ptr<liveshell_scripts::ModuleStore> web_modules;
	std::unique_ptr<liveshell_scripts::SceneRuntime> scripts;
	std::string storage_path,storage_snapshot,storage_saved,storage_note;
	std::string web_storage_bundle;
	JSValue web_storage_snapshot=JS_UNDEFINED;
	std::string web_console_note;
	mutable std::string combined_diagnostics;
	std::chrono::steady_clock::time_point storage_next_save{};
	bool storage_active=false,storage_frame_failed=false;
	Backend* web_canvas=nullptr;
	bool allow_gpu_metadata=false, web_gl=false;
	double web_startup_shader_ms=0;
	double web_first_draw_ms=max_webgl_first_draw_ms;
	double canvas_first_draw_ms=max_webgl_first_draw_ms;
	unsigned web_active_frames=0;
	size_t path_points=0;
	std::shared_ptr<liveshell_canvas::ClipBudget> clip_budget;
	// Count premultiplied kernel pixel passes across all canvases in each Web update.
	static constexpr std::size_t spatialFrameWork=3u<<20,spatialStartupWork=24u<<20;
	std::size_t spatialWork=spatialStartupWork;
	File web_video_file;
	std::map<std::string,WebVideo> web_videos;
	std::vector<uint8_t> web_video_packet,web_video_pixels;
	File scene_video_file;
	std::vector<SceneVideo> scene_videos;
	std::vector<uint8_t> scene_video_packet;
	Canvas web_video_filter{0,0};
	web_font_registry::Registry web_fonts;
	std::string title_text,type_text;size_t native_bytes=0,extended_canvas_bytes=0,handles=0;liveshell_budget::RuntimeBudget runtime_budget;unsigned frames=0;
	~Impl(){
		if(ctx){
			if(scripts){
				runtime_budget.begin(LIVESHELL_RUNTIME_BUDGET_MS);
				if(scripts->destroy()&&!storage_frame_failed)captureSceneStorage();
				scripts.reset();
			}
			saveStorage(true);
			JS_FreeValue(ctx,web_storage_snapshot);
			for(auto v:assets)JS_FreeValue(ctx,v);
			for(auto& mask:web_masks)JS_FreeValue(ctx,mask.geometry);
			JS_FreeContext(ctx);
		}
		if(rt)JS_FreeRuntime(rt);
		forget(output);
		if(web_video_filter.valid())forget(web_video_filter);
		if(web_group)forget(*web_group);
		if(web_image_group)forget(*web_image_group);
		if(!web_backdrop.source_pixels.empty())forget(web_backdrop.formatted);
		for(const auto& mask:web_masks)if(mask.lastUse)forget(mask.texture);
	}
	static int interrupt(JSRuntime*,void*p){auto*s=static_cast<Impl*>(p);return s->runtime_budget.expired();}
	static Impl*self(JSContext*c){return static_cast<Impl*>(JS_GetContextOpaque(c));}
	static Handle*handle(JSContext*c,JSValueConst v){return static_cast<Handle*>(JS_GetOpaque2(c,v,canvas_class));}
	static void finalize(JSRuntime*,JSValue value){
		auto* handle=static_cast<Handle*>(JS_GetOpaque(value,canvas_class));
		if(!handle)return;
		auto& owner=*handle->owner;
		const auto bytes=handle->canvas.pixels.size();
		owner.forget(handle->canvas);
		if(owner.web_gl&&owner.web_canvas)owner.web_canvas->webGLRelease(handle->canvas);
		owner.pixelUsage(bytes)-=bytes;
		owner.path_points-=handle->path.size();
		--owner.handles;
		delete handle;
	}
	bool budget(){return !runtime_budget.expired();}
	struct CanvasWarmup {
		Impl& engine;
		bool active;
		explicit CanvasWarmup(Impl& owner):engine(owner),active(owner.web_canvas&&!owner.web_paused&&
			owner.web_active_frames>0&&owner.web_active_frames<=webgl_warmup_frames&&owner.canvas_first_draw_ms>0){
			if(active)engine.runtime_budget.expired();
		}
		~CanvasWarmup(){if(active)engine.runtime_budget.expired(&engine.canvas_first_draw_ms);}
	};
	bool sync(Canvas& canvas){CanvasWarmup warmup(*this);return !web_canvas||web_canvas->sync(canvas);}
	void forget(const Canvas& canvas)noexcept{if(web_canvas)web_canvas->forget(canvas);}
	bool cpuWrite(Canvas& canvas){if(!sync(canvas))return false;forget(canvas);return true;}
	bool fill(Canvas&,const Backend::Rect&,const Paint&,bool clear=false);
	bool image(Canvas&,Canvas&,const Backend::ImageDraw&,bool smoothing=false);
	size_t& pixelUsage(size_t bytes){return bytes>Canvas::standardByteLimit?extended_canvas_bytes:native_bytes;}
	bool resize(Handle* handle,int width,int height){
		if(handle->immutableSnapshot())return false;
		if(!Canvas::supportedExtent(width,height,handle->extent))return false;
		const size_t bytes=size_t(width)*height*4,before=handle->canvas.pixels.size();
		auto& newUsage=pixelUsage(bytes);
		auto& oldUsage=pixelUsage(before);
		const size_t budget=bytes>Canvas::standardByteLimit?Canvas::webByteLimit:max_pixels;
		const size_t live=newUsage-(&newUsage==&oldUsage?before:0);
		if(bytes>budget-live)return false;
		try {
			if(!handle->canvas.resize(width,height,handle->extent))return false;
		} catch(const std::bad_alloc&) {return false;}
		forget(handle->canvas);
		if(web_gl&&web_canvas)web_canvas->webGLResized(handle->canvas);
		oldUsage-=before;
		newUsage+=bytes;
		path_points-=handle->path.size();
		handle->path.clear();
		return true;
	}
	JSValue make(int width,int height,Canvas::Extent extent=Canvas::Extent::Standard){
		if(handles>=4096)return JS_ThrowInternalError(ctx,"Canvas count limit");
		auto handle=std::unique_ptr<Handle>(new (std::nothrow) Handle{Canvas{0,0},this,extent});
		if(!handle||!resize(handle.get(),width,height))return JS_ThrowInternalError(ctx,"Canvas memory/dimension limit");
		if(extent==Canvas::Extent::Web)handle->canvas.setSpatialWorkBudget(&spatialWork);
		JSValue value=JS_NewObjectClass(ctx,canvas_class);
		if(JS_IsException(value)){
			const auto bytes=handle->canvas.pixels.size();
			pixelUsage(bytes)-=bytes;
			return value;
		}
		++handles;
		JS_SetOpaque(value,handle.release());
		return value;
	}
	static JSValue create(JSContext*c,JSValueConst,int n,JSValueConst*a){return self(c)->make(n>0?asint(numeric(c,a[0])):300,n>1?asint(numeric(c,a[1])):150,Canvas::Extent::Web);}
	static JSValue patternSnapshot(JSContext*,JSValueConst,int,JSValueConst*);
	static JSValue webGL(JSContext*,JSValueConst,int,JSValueConst*);
	static JSValue webVideo(JSContext*,JSValueConst,int,JSValueConst*);
	static JSValue decodeWebBitmap(JSContext*,JSValueConst,int,JSValueConst*);
	static JSValue webConsole(JSContext* c,JSValueConst,int n,JSValueConst* args){
		if(n!=2||!JS_IsBool(args[0])||!JS_IsString(args[1]))return JS_UNDEFINED;
		auto& note=self(c)->web_console_note;
		const bool error=JS_ToBool(c,args[0])==1;
		if(!error&&note.rfind("Web console error: ",0)==0)return JS_UNDEFINED;
		size_t size=0;const char* bytes=JS_ToCStringLen(c,&size,args[1]);if(!bytes)return JS_EXCEPTION;
		size_t length=std::min(size,size_t(380));
		while(length<size&&length&&(static_cast<unsigned char>(bytes[length])&0xc0)==0x80)--length;
		note=error?"Web console error: ":"Web console warning: ";
		for(size_t i=0;i<length;++i)
			note+=static_cast<unsigned char>(bytes[i])<32||bytes[i]==127?' ':bytes[i];
		JS_FreeCString(c,bytes);
		return JS_UNDEFINED;
	}
	static JSValue size(JSContext*c,JSValueConst,int n,JSValueConst*a){if(n<1)return JS_EXCEPTION;auto*h=handle(c,a[0]);if(!h)return JS_EXCEPTION;if(n>=3&&!self(c)->resize(h,asint(numeric(c,a[1],-1)),asint(numeric(c,a[2],-1))))return JS_ThrowInternalError(c,"Canvas memory/dimension limit");JSValue r=JS_NewArray(c);JS_SetPropertyUint32(c,r,0,JS_NewInt32(c,h->canvas.width));JS_SetPropertyUint32(c,r,1,JS_NewInt32(c,h->canvas.height));return r;}
	struct PaintSource {
		JSContext* context;
		JSValue value=JS_UNDEFINED;
		~PaintSource(){JS_FreeValue(context,value);}
	};
	static Paint paint(JSContext*,JSValueConst,PaintSource&,const Canvas* pathTarget=nullptr);
	static JSValue pathCommand(JSContext*,Handle&,int,int,JSValueConst*);
	static JSValue command(JSContext*,JSValueConst,int,JSValueConst*);
	static JSValue draw(JSContext*,JSValueConst,int,JSValueConst*);
	static JSValue pixels(JSContext*,JSValueConst,int,JSValueConst*);
	static JSValue put(JSContext*,JSValueConst,int,JSValueConst*);
	static JSValue asset(JSContext*,JSValueConst,int,JSValueConst*);
	static JSValue canonical(JSContext*c,JSValueConst,int n,JSValueConst*a){Color v=n?color(string(c,a[0])):Color{};char text[80];if(v.a==255)snprintf(text,sizeof(text),"#%02x%02x%02x",v.r,v.g,v.b);else snprintf(text,sizeof(text),"rgba(%u,%u,%u,%.6f)",v.r,v.g,v.b,v.a/255.0);return JS_NewString(c,text);}
	bool exception(std::string&,const char*);
	bool webException(std::string&,const char*);
	bool drawWebBackground(Canvas&,Color,std::string&);
	bool drawWebLayers(Canvas&,JSValueConst,int&,std::string&,const Color* bodyColor);
	bool drawWebBackdrop(Canvas&,JSValueConst,std::string&,const Color* bodyColor);
	bool drawWebCssImage(Canvas&,JSValueConst,std::string&);
	bool drawWebCssGradient(Canvas&,JSValueConst,std::string&);
	bool drawWebMedia(Canvas&,JSValueConst,bool,std::string&);
	bool filterWebMedia(Canvas&,const std::array<double,3>&,const liveshell_canvas_color_filter::Filter*);
	std::optional<bool> drawSpatialWebMedia(Canvas&,Canvas&,const Backend::ImageDraw&,
		const liveshell_canvas_color_filter::Filter&,JSValueConst,std::string&);
	bool drawPlacedWebImage(Canvas&,Canvas&,const Backend::ImageDraw&,bool,JSValueConst,unsigned,std::string&);
	template<class Draw>
	bool withWebPlacement(Canvas&,JSValueConst,unsigned,std::string&,Draw&&);
	bool drawWebVideoOverlay(Canvas&,JSValueConst);
	bool drawCachedWebBackdrop(Canvas&,Canvas&,const Backend::ImageDraw&,Color);
	bool drawWebGroup(Canvas&,JSValueConst,int&,std::string&,bool imageGroup=false);
	bool drawWebCssShapes(Canvas&,JSValueConst,int&,std::string&,bool rectangles);
	bool drawWebCssMask(Canvas&,JSValueConst,std::string&);
	bool drawWebAssetMask(Canvas&,JSValueConst,std::string&);
	bool drawWebCssGlow(Canvas&,JSValueConst,std::string&);
	WebMaskCache* findCssRaster(JSValueConst);
	WebMaskCache& replaceCssRaster(JSValueConst,int,int);
	WebMaskCache* cacheCssMask(JSValueConst);
	WebMaskCache* cacheCssGlow(JSValueConst);
	bool evaluate(const std::string&,const char*,std::string&);
	bool loadWebModules(JSValueConst,int,unsigned&,std::string&);
	bool finishWebScriptJobs(unsigned&,std::string&);
	JSValue call(const char*,int n=0,JSValueConst*a=nullptr);
	bool init(std::string&);
	bool load(const std::string&,std::string&,const Impl* previous=nullptr,const SceneMediaThumbnail* initialThumbnail=nullptr);
	void captureSceneStorage();
	void saveStorage(bool immediate);
	bool configureWebStorage(const std::string& path,const Impl* previous,std::string& error);
	void captureWebStorage();
	bool render(uint8_t*,double,std::string&);
	bool prepareScene(liveshell_layers::PreparedScene&,int,int,double,std::string&);
	bool evaluateScene(double,std::string&);
	bool updateSceneTextures(double,std::vector<std::size_t>&,std::string&);
	bool prepareCurrentScene(liveshell_layers::PreparedScene&,int,int,double,std::string&);
	bool renderCurrentScene(uint8_t*,double,std::string&);
};
bool Engine::Impl::fill(Canvas& canvas,const Backend::Rect& rect,const Paint& paint,bool clear){
	if(web_canvas){
		const auto& clip=canvas.state.clip;
		Backend::Result result=Backend::Result::UseCpu;
		if(!clip||(clip->rectangle&&web_canvas->supportsRectangularClips())){
			CanvasWarmup warmup(*this);
			result=web_canvas->fill(canvas,rect,paint,clear);
		}
		if(result==Backend::Result::Drawn)return true;
		if(result==Backend::Result::Failed||!cpuWrite(canvas))return false;
	}
	if(clear)canvas.clearRect(rect[0],rect[1],rect[2],rect[3]);
	else if(paint.kind==Paint::Kind::Pattern)return canvas.fillPatternRect(rect[0],rect[1],rect[2],rect[3],paint);
	else canvas.fillRect(rect[0],rect[1],rect[2],rect[3],paint);
	return true;
}
bool Engine::Impl::image(Canvas& dst,Canvas& src,const Backend::ImageDraw& rect,bool smoothing){
	if(web_canvas){
		const auto& clip=dst.state.clip;
		Backend::Result result=Backend::Result::UseCpu;
		if(!clip||(clip->rectangle&&web_canvas->supportsRectangularClips())){
			CanvasWarmup warmup(*this);
			result=web_canvas->draw(dst,src,rect,smoothing);
		}
		if(result==Backend::Result::Drawn)return true;
		if(result==Backend::Result::Failed||!sync(src)||!cpuWrite(dst))return false;
	}
	dst.drawImage(src,rect[0],rect[1],rect[2],rect[3],rect[4],rect[5],rect[6],rect[7],smoothing);
	return true;
}
JSValue Engine::Impl::webGL(JSContext* c,JSValueConst,int n,JSValueConst* a){
	auto& engine=*self(c);
	if(!engine.web_gl||!engine.web_canvas)return JS_FALSE;
	if(n<2||!JS_IsString(a[1]))return JS_ThrowTypeError(c,"Invalid WebGL command");
	if(!engine.budget())return JS_ThrowInternalError(c,"Wallpaper frame time limit");
	auto* target=handle(c,a[0]);
	if(!target)return JS_EXCEPTION;
	if(target->extent!=Canvas::Extent::Web||target->immutableSnapshot())return JS_ThrowTypeError(c,"Invalid WebGL canvas");
	size_t size=0;
	const char* operation=JS_ToCStringLen(c,&size,a[1]);
	if(!operation)return JS_EXCEPTION;
	std::string_view command(operation,size);
	const Canvas* video=nullptr;
	if(command=="texImage2DVideo"||command=="texSubImage2DVideo"){
		// The argument keeps this decoded CPU surface alive for the synchronous upload.
		auto* source=n==13?static_cast<Handle*>(JS_GetOpaque(a[10],canvas_class)):nullptr;
		if(!source||!source->videoFrame||!source->canvas.valid()){
			JS_FreeCString(c,operation);
			return JS_ThrowTypeError(c,"Invalid WebGL video frame");
		}
		video=&source->canvas;
		command=command=="texImage2DVideo"?"texImage2DSource":"texSubImage2DSource";
	}
	const bool startupShader=engine.web_startup_shader_ms>0&&(command=="compileShader"||command=="linkProgram");
	liveshell_web::WebGLDrawWarmup warmup{engine.runtime_budget,engine.web_first_draw_ms};
	const bool firstDrawWindow=!engine.web_paused&&engine.web_active_frames>0&&engine.web_active_frames<=webgl_warmup_frames&&
		engine.web_first_draw_ms>0;
	const auto result=size<=40?engine.web_canvas->webGLCall(c,target->canvas,command,n-2,a+2,video,
		firstDrawWindow?&warmup:nullptr):
		JS_ThrowTypeError(c,"Invalid WebGL command");
	JS_FreeCString(c,operation);
	if(startupShader&&engine.runtime_budget.expired(&engine.web_startup_shader_ms)&&!JS_IsException(result)){
		JS_FreeValue(c,result);
		return JS_ThrowInternalError(c,"WebGL2 startup shader time limit");
	}
	return result;
}
JSValue Engine::Impl::decodeWebBitmap(JSContext* c,JSValueConst,int n,JSValueConst* a){
	auto& engine=*self(c);
	if(n!=1)return JS_NULL;
	if(!engine.budget())return JS_ThrowInternalError(c,"Wallpaper frame time limit");
	size_t bytes=0;
	const auto* input=JS_GetArrayBuffer(c,&bytes,a[0]);
	if(!input)return JS_HasException(c)?JS_EXCEPTION:JS_NULL;
	int width=0,height=0;
	const auto pixels=liveshell_web::decode_web_bitmap(input,bytes,width,height);
	if(!pixels)return JS_NULL;
	JSValue bitmap=engine.make(width,height,Canvas::Extent::Web);
	if(JS_IsException(bitmap))return bitmap;
	auto* frame=static_cast<Handle*>(JS_GetOpaque(bitmap,canvas_class));
	std::memcpy(frame->canvas.pixels.data(),pixels.get(),frame->canvas.pixels.size());
	frame->decodedBitmap=true;
	return bitmap;
}
JSValue Engine::Impl::webVideo(JSContext* c,JSValueConst,int n,JSValueConst* a){
	auto& engine=*self(c);
	if(n!=3||!engine.web_video_file||!JS_IsString(a[0])||!JS_IsNumber(a[1]))return JS_FALSE;
	if(!engine.budget())return JS_ThrowInternalError(c,"Wallpaper frame time limit");
	size_t nameLength=0;
	const char* name=JS_ToCStringLen(c,&nameLength,a[0]);
	if(!name)return JS_EXCEPTION;
	const auto found=nameLength<=1024?engine.web_videos.find(std::string(name,nameLength)):engine.web_videos.end();
	JS_FreeCString(c,name);
	if(found==engine.web_videos.end())return JS_FALSE;
	const auto& video=found->second;
	const double frame=numeric(c,a[1],-1);
	if(frame<0||frame>=video.offsets.size()-1||frame!=std::floor(frame))return JS_FALSE;
	auto* target=handle(c,a[2]);
	if(!target)return JS_EXCEPTION;
	if(target->bundleAsset||target->immutableSnapshot()||target->canvas.width!=video.width||target->canvas.height!=video.height)return JS_FALSE;
	const auto start=video.offsets[size_t(frame)],size=video.offsets[size_t(frame)+1]-start;
	auto& packet=engine.web_video_packet;
	auto& pixels=engine.web_video_pixels;
	try {packet.resize(size);pixels.resize(target->canvas.pixels.size());}
	catch(const std::bad_alloc&) {return JS_FALSE;}
	if(!readAt(engine.web_video_file.get(),start,packet.data(),size)||
	   !liveshell_web::decode_video_jpeg(packet.data(),size,video.width,video.height,pixels))
		return JS_FALSE;
	engine.forget(target->canvas);
	target->canvas.pixels.swap(pixels);
	target->videoFrame=true;
	return JS_TRUE;
}
JSValue Engine::Impl::patternSnapshot(JSContext*c,JSValueConst,int n,JSValueConst*a){
	if(n<1)return JS_ThrowTypeError(c,"Canvas pattern source");
	auto* source=handle(c,a[0]);
	if(!source)return JS_EXCEPTION;
	auto& engine=*self(c);
	const auto& canvas=source->canvas;
	if(!canvas.valid())return JS_NULL;
	if(canvas.pixels.size()>Canvas::standardByteLimit)return JS_ThrowRangeError(c,"Canvas pattern snapshot limit");
	if(!engine.budget()||!engine.sync(source->canvas))return JS_ThrowInternalError(c,"Canvas pattern synchronization failed");
	JSValue result=engine.make(canvas.width,canvas.height,Canvas::Extent::Web);
	if(JS_IsException(result))return result;
	auto* snapshot=static_cast<Handle*>(JS_GetOpaque(result,canvas_class));
	std::memcpy(snapshot->canvas.pixels.data(),canvas.pixels.data(),canvas.pixels.size());
	snapshot->patternSnapshot=true;
	return result;
}

Paint Engine::Impl::paint(JSContext*c,JSValueConst v,PaintSource& source,const Canvas* pathTarget){
	if(!JS_IsObject(v))return Paint(color(string(c,v)));
	const auto kind=propstr(c,v,"kind");
	if(kind=="pattern"){
		Paint p;
		p.kind=Paint::Kind::Pattern;
		const double width=checkedpropnum(c,v,"width",0),height=checkedpropnum(c,v,"height",0);
		if(!(width>=1&&width<=UINT32_MAX&&height>=1&&height<=UINT32_MAX))return p;
		std::array<double,6> matrix{};
		PaintSource matrixValue{c,JS_GetPropertyStr(c,v,"matrix")};
		PaintSource repeatValue{c,JS_GetPropertyStr(c,v,"repeat")};
		if(JS_IsArray(c,matrixValue.value)!=1||propnum(c,matrixValue.value,"length")!=6||
		   JS_IsArray(c,repeatValue.value)!=1||propnum(c,repeatValue.value,"length")!=2)return p;
		for(std::size_t i=0;i<matrix.size();++i)matrix[i]=indexnum(c,matrixValue.value,i);
		if(!std::all_of(matrix.begin(),matrix.end(),liveshell_canvas::number))return p;
		for(unsigned i=0;i<2;++i){
			PaintSource axis{c,JS_GetPropertyUint32(c,repeatValue.value,i)};
			if(!JS_IsBool(axis.value))return p;
			p.tile.repeat[i]=JS_ToBool(c,axis.value)>0;
		}
		PaintSource smoothing{c,JS_GetPropertyStr(c,v,"smoothing")};
		p.tile.smoothing=JS_IsBool(smoothing.value)&&JS_ToBool(c,smoothing.value)>0;
		if(pathTarget){
			const auto& [xx,yx,xy,yy,tx,ty]=pathTarget->state.transform;
			const auto [ma,mb,mc,md,mx,my]=matrix;
			matrix={xx*ma+xy*mb,yx*ma+yy*mb,xx*mc+xy*md,yx*mc+yy*md,xx*mx+xy*my+tx,yx*mx+yy*my+ty};
		}
		const auto& [xx,yx,xy,yy,tx,ty]=matrix;
		const double det=xx*yy-yx*xy;
		if(!std::isfinite(det)||std::abs(det)<1e-18)return p;
		const double invWidth=1/(width*det),invHeight=1/(height*det);
		p.coordinates={yy*invWidth,-yx*invHeight,-xy*invWidth,xx*invHeight,
			(xy*ty-yy*tx)*invWidth,(yx*tx-xx*ty)*invHeight};
		source.value=JS_GetPropertyStr(c,v,"source");
		const auto* snapshot=static_cast<Handle*>(JS_GetOpaque(source.value,canvas_class));
		if(snapshot&&snapshot->patternSnapshot){
			const auto& canvas=snapshot->canvas;
			p.tile.backing=&canvas;
			p.tile.pixels=canvas.pixels.data();p.tile.width=canvas.width;p.tile.height=canvas.height;
		}
		return p;
	}
	JSValue a=JS_GetPropertyStr(c,v,"args");Paint p;
	if(kind=="radial")p=Paint::radial(indexnum(c,a,0),indexnum(c,a,1),indexnum(c,a,2),indexnum(c,a,3),indexnum(c,a,4),indexnum(c,a,5));
	else if(kind=="conic"){
		const double invalid=std::numeric_limits<double>::quiet_NaN();
		p=Paint::conic(indexnum(c,a,0,invalid),indexnum(c,a,1,invalid),indexnum(c,a,2,invalid));
	}else p=Paint::linear(indexnum(c,a,0),indexnum(c,a,1),indexnum(c,a,2),indexnum(c,a,3));
	JS_FreeValue(c,a);
	if(p.kind==Paint::Kind::Conic&&pathTarget){
		// Paths are rasterized in device space. Sample the gradient in the
		// drawing transform's user space as for rectangle and text paints.
		const auto& [xx,yx,xy,yy,tx,ty]=pathTarget->state.transform;
		const double det=xx*yy-yx*xy;
		if(!std::isfinite(det)||std::abs(det)<1e-18)return p;
		p.conicDeviceToUser=std::array<double,6>{
			yy/det,-yx/det,-xy/det,xx/det,(xy*ty-yy*tx)/det,(yx*tx-xx*ty)/det
		};
	}
	JSValue stops=JS_GetPropertyStr(c,v,"stops");int count=asint(propnum(c,stops,"length"));
	for(int i=0;i<std::min(32,count);++i){JSValue s=JS_GetPropertyUint32(c,stops,i),col=JS_GetPropertyUint32(c,s,1);p.addColorStop(indexnum(c,s,0),color(string(c,col)));JS_FreeValue(c,col);JS_FreeValue(c,s);}JS_FreeValue(c,stops);return p;
}
JSValue Engine::Impl::command(JSContext*c,JSValueConst,int n,JSValueConst*a){
	if(n<2)return JS_ThrowTypeError(c,"Canvas arguments");auto*h=handle(c,a[0]);if(!h)return JS_EXCEPTION;
	if(h->immutableSnapshot())return JS_ThrowTypeError(c,"Canvas image snapshot is immutable");
	if(!self(c)->budget())return JS_ThrowInternalError(c,"Wallpaper frame time limit");auto&v=h->canvas;
	auto f=[&](int i,double d=0){return i<n?numeric(c,a[i],d):d;};int op=asint(f(1));
	if((op>=10&&op<=26)||op==29)return pathCommand(c,*h,op,n,a);
	if(op==0&&n>=9){
		v.state.globalAlpha=f(7,1);v.state.blend=blend(string(c,a[8]));
		PaintSource source{c};
		if(!self(c)->fill(v,{f(2),f(3),f(4),f(5)},paint(c,a[6],source)))
			return JS_ThrowInternalError(c,"Canvas backend fill or work limit");
	}
	else if(op==1&&n>=6){if(!self(c)->fill(v,{f(2),f(3),f(4),f(5)},Paint{},true))return JS_ThrowInternalError(c,"Canvas backend clear failed");}
	else if(op==2)v.save();else if(op==3)v.restore();else if(op==4)v.translate(f(2),f(3));else if(op==5)v.scale(f(2),f(3));else if(op==6)v.rotate(f(2));else if(op==7)v.setTransform(f(2),f(3),f(4),f(5),f(6),f(7));
	else if(op==8&&n>=9){
  const double alignment=n>=11?f(10):0;
  const double maxWidth=n>=12&&!JS_IsNull(a[11])?f(11,-1):INFINITY;
  if(!(maxWidth>0))return JS_UNDEFINED;
  if(!self(c)->cpuWrite(v))return JS_ThrowInternalError(c,"Canvas backend text synchronization failed");
  const double x=f(3),y=f(4),fontSize=f(6,10);
  std::string text,error;if(!textBytes(c,a[2],text))return JS_EXCEPTION;
  std::optional<web_font_run::Run> run;
  auto result=web_font_registry::Result::Bitmap;
  if(self(c)->web_fonts.font_count()&&n>=10){
   result=self(c)->web_fonts.resolve(c,a[9],text.data(),text.size(),fontSize,run.emplace(),error);
   if(result==web_font_registry::Result::Invalid)return JS_ThrowTypeError(c,"Canvas font request: %s",error.c_str());
  }
  PaintSource source{c};
  const auto brush=paint(c,a[5],source);const auto before=v.state;
  v.state.globalAlpha=f(7,1);v.state.blend=blend(string(c,a[8]));
  if(result==web_font_registry::Result::Provided){
   if(!drawFontRun(v,*run,text.size(),x,y,brush,alignment,maxWidth)){
    v.state=before;return JS_ThrowRangeError(c,"Canvas provided-font work limit");
   }
  }else{
   legacyText(text);
   if(!v.fillText(text,x,y,brush,fontSize,alignment,maxWidth)){
    v.state=before;return JS_ThrowRangeError(c,"Canvas pattern text work limit");
   }
  }
 }
	else if(op==9&&n>=4){Canvas::TextMetrics m;
  if(self(c)->web_fonts.font_count()&&n>=5){
   std::string text,error;if(!textBytes(c,a[2],text))return JS_EXCEPTION;web_font_run::Run run;const double fontSize=f(3,10);
   const auto result=self(c)->web_fonts.resolve(c,a[4],text.data(),text.size(),fontSize,run,error);
   if(result==web_font_registry::Result::Invalid)return JS_ThrowTypeError(c,"Canvas font request: %s",error.c_str());
   if(result==web_font_registry::Result::Provided){const auto& value=run.metrics();m={value.width,value.left,value.right,value.ascent,value.descent};}
   else{legacyText(text);m=v.textMetrics(text,fontSize);}
  }else m=v.textMetrics(string(c,a[2]),f(3,10));
  JSValue r=JS_NewObject(c);const char*keys[]={"width","actualBoundingBoxLeft","actualBoundingBoxRight","actualBoundingBoxAscent","actualBoundingBoxDescent"};const double values[]={m.width,m.left,m.right,m.ascent,m.descent};for(size_t i=0;i<5;++i)JS_SetPropertyStr(c,r,keys[i],JS_NewFloat64(c,values[i]));return r;}
	else if(op==27&&n>=8)v.transform(f(2),f(3),f(4),f(5),f(6),f(7));
	else if(op==28){
		JSValue matrix=JS_NewArray(c);
		if(JS_IsException(matrix))return matrix;
		for(size_t i=0;i<v.state.transform.size();++i){
			if(JS_SetPropertyUint32(c,matrix,i,JS_NewFloat64(c,v.state.transform[i]))<0){
				JS_FreeValue(c,matrix);
				return JS_EXCEPTION;
			}
		}
		return matrix;
	}
	else if(op==32&&n==3){
		using namespace liveshell_canvas_color_filter;
		const double length=propnum(c,a[2],"length",-1);
		if(JS_IsArray(c,a[2])!=1||!(length>=0&&length<=Filter::max_stages)||std::floor(length)!=length)
			return JS_ThrowTypeError(c,"Canvas color filter list");
		Filter filter;
		for(unsigned i=0;i<unsigned(length);++i){
			JSValue stage=JS_GetPropertyUint32(c,a[2],i);
			const bool valid=webColorFilterStage(c,stage,filter);
			JS_FreeValue(c,stage);
			if(!valid)return JS_HasException(c)?JS_EXCEPTION:JS_ThrowTypeError(c,"Canvas color filter stage");
		}
		try {
			v.state.colorFilter=filter.active()?std::make_shared<const Filter>(std::move(filter)):nullptr;
		}catch(const std::bad_alloc&){return JS_ThrowRangeError(c,"Canvas color filter allocation limit");}
	}
	else if(op==33&&n==3){
		std::array<double,7> fields{};
		if(!webNumberRow(c,a[2],fields)||fields[2]<0||
		   !std::all_of(fields.begin()+3,fields.end(),[](double n){return n>=0&&n<=255;}))
			return JS_HasException(c)?JS_EXCEPTION:JS_ThrowTypeError(c,"Canvas shadow state");
		v.state.shadow={fields[0],fields[1],fields[2],
		    {fields[3]/255.,fields[4]/255.,fields[5]/255.,fields[6]/255.}};
	}
	else return JS_ThrowTypeError(c,"Unsupported Canvas operation");return JS_UNDEFINED;
}
JSValue Engine::Impl::pathCommand(JSContext*c,Handle& h,int op,int n,JSValueConst*a){
	auto& engine=*self(c);
	auto& path=h.path;
	auto& canvas=h.canvas;
	auto number=[&](int i){return i<n?numeric(c,a[i],std::numeric_limits<double>::quiet_NaN()):
	                                std::numeric_limits<double>::quiet_NaN();};
	const auto strokeStyle=[&](PathStroke& stroke,int start,int dashIndex){
		stroke.width=number(start);stroke.miterLimit=number(start+1);
		const auto cap=string(c,a[start+2]),join=string(c,a[start+3]);
		if(cap=="round")stroke.cap=PathLineCap::Round;
		else if(cap=="square")stroke.cap=PathLineCap::Square;
		if(join=="round")stroke.join=PathLineJoin::Round;
		else if(join=="bevel")stroke.join=PathLineJoin::Bevel;
		stroke.transform=canvas.state.transform;
		if(n<=dashIndex)return true;
		if(n!=dashIndex+2||JS_IsArray(c,a[dashIndex])!=1)return false;
		const double length=propnum(c,a[dashIndex],"length",-1);
		if(length<0||length>maxPathDashEntries||!std::isfinite(length)||std::fmod(length,2)!=0)return false;
		stroke.dashOffset=number(dashIndex+1);
		if(!std::isfinite(stroke.dashOffset))return false;
		stroke.dash.reserve(std::size_t(length));
		for(unsigned k=0;k<unsigned(length);++k){
			JSValue entry=JS_GetPropertyUint32(c,a[dashIndex],k);
			const double distance=numeric(c,entry,-1);
			JS_FreeValue(c,entry);
			if(!std::isfinite(distance)||distance<0)return false;
			stroke.dash.push_back(distance);
		}
		return true;
	};
	auto* intended=&path.paths();
	liveshell_web::CanvasPath projected;
	const int intendedIndex=op==18?6:op==19?9:op==22?5:op==23?8:op==26?3:-1;
	if(intendedIndex>=0&&n>intendedIndex&&!JS_IsNull(a[intendedIndex])){
		const auto* source=handle(c,a[intendedIndex]);
		if(!source)return JS_EXCEPTION;
		constexpr std::array<double,6> identity{1,0,0,1,0,0};
		if(canvas.state.transform==identity)intended=&source->path.paths();
		else{
			try {
				if(!projected.appendPath(source->path,canvas.state.transform,maxPathPoints,false))
					return JS_ThrowRangeError(c,"Canvas path transform limit");
			}catch(const std::bad_alloc&){return JS_ThrowRangeError(c,"Canvas path allocation limit");}
			intended=&projected.paths();
		}
	}
	if(op==26){
		if(n<3)return JS_ThrowTypeError(c,"Canvas clip arguments");
		const auto rule=JS_ToBool(c,a[2])?PathFillRule::EvenOdd:PathFillRule::Nonzero;
		try {
			if(!engine.clip_budget)engine.clip_budget=std::make_shared<liveshell_canvas::ClipBudget>();
			if(!clipPath(canvas,*intended,rule,engine.clip_budget))
				return JS_ThrowRangeError(c,"Canvas clip work or memory limit");
		}catch(const std::bad_alloc&){return JS_ThrowRangeError(c,"Canvas clip allocation limit");}
		return JS_UNDEFINED;
	}
	if(op==22){
		if(n<5)return JS_ThrowTypeError(c,"Canvas path hit test arguments");
		const auto rule=JS_ToBool(c,a[4])?PathFillRule::EvenOdd:PathFillRule::Nonzero;
		return JS_NewBool(c,isPointInPath(*intended,{number(2),number(3)},rule));
	}
	if(op==23){
		if(n<8)return JS_ThrowTypeError(c,"Canvas stroke hit test arguments");
		bool inside=false;
		try {
			PathStroke stroke;
			if(!strokeStyle(stroke,4,9)||!isPointInStroke(*intended,{number(2),number(3)},stroke,inside))
				return JS_ThrowRangeError(c,"Canvas stroke hit test work limit");
		}catch(const std::bad_alloc&){return JS_ThrowRangeError(c,"Canvas path allocation limit");}
		return JS_NewBool(c,inside);
	}
	if(op==18||op==19||op==29){
		if(n<(op==18?6:op==19?9:13))return JS_ThrowTypeError(c,"Canvas path paint arguments");
		bool drawn=false;
		try {
			PathStroke stroke;
			if(op!=18&&!strokeStyle(stroke,5,op==19?10:13))
				return JS_ThrowRangeError(c,"Canvas dash pattern limit");
			if(op==29){
				const double x=number(9),y=number(10),w=number(11),h=number(12);
				const auto& m=canvas.state.transform;
				if(!std::isfinite(x)||!std::isfinite(y)||!std::isfinite(x+w)||!std::isfinite(y+h)||
				   (w==0&&h==0))return JS_UNDEFINED;
				const bool accepted=w!=0&&h!=0 ? projected.rect(m,x,y,w,h,4) :
					projected.point(m,x,y,true,2)&&projected.point(m,x+w,y+h,false,1);
				if(!accepted)return JS_ThrowRangeError(c,"Canvas stroke rectangle limit");
				if(projected.paths().empty())return JS_UNDEFINED;
				intended=&projected.paths();
			}
			canvas.state.globalAlpha=numeric(c,a[3],1);
			canvas.state.blend=blend(string(c,a[4]));
			PaintSource source{c};
			const auto brush=paint(c,a[2],source,&canvas);
			const auto rule=op==18&&JS_ToBool(c,a[5])?PathFillRule::EvenOdd:PathFillRule::Nonzero;
			const double sigma=op==18&&brush.kind==Paint::Kind::Solid ? canvas.simpleBlur() : 0.;
			if(engine.web_canvas&&sigma>0&&engine.web_canvas->canBlurSolidPath(canvas,sigma)){
				std::vector<ClipSpan> spans;
				if(scanFillPath(canvas,*intended,rule,liveshell_canvas_blur::radius(sigma),spans)){
					const auto result=engine.web_canvas->blurSolidPath(canvas,spans,brush.color,sigma);
					if(result==Backend::Result::Drawn)return JS_UNDEFINED;
					if(result==Backend::Result::Failed)return JS_ThrowInternalError(c,"Canvas backend path blur failed");
				}
			}
			if(!engine.cpuWrite(canvas))return JS_ThrowInternalError(c,"Canvas backend path synchronization failed");
			if(op==18){
				drawn=fillPath(canvas,*intended,brush,rule);
			}else drawn=strokePath(canvas,*intended,brush,stroke);
		}catch(const std::bad_alloc&){return JS_ThrowRangeError(c,"Canvas path allocation limit");}
		return drawn?JS_UNDEFINED:JS_ThrowRangeError(c,"Canvas path raster work limit");
	}
	const auto before=path.size();
	const auto allowance=std::min(maxPathPoints-before,size_t(65536)-engine.path_points);
	const auto& m=canvas.state.transform;
	bool accepted=true;
	try {
		switch(op){
		case 10:path.clear();break;
		case 11:case 12:accepted=path.point(m,number(2),number(3),op==11,allowance);break;
		case 13:path.close();break;
		case 14:accepted=path.rect(m,number(2),number(3),number(4),number(5),allowance);break;
		case 15:
			if(number(4)<0||number(5)<0)return JS_ThrowRangeError(c,"Negative Canvas ellipse radius");
			accepted=path.ellipse(m,number(2),number(3),number(4),number(5),number(6),number(7),number(8),
				n>9&&JS_ToBool(c,a[9])>0,allowance);break;
		case 16:case 17:accepted=path.curve(m,{number(2),number(3),number(4),number(5),number(6),number(7)},
			op==16,allowance);break;
		case 20:
			accepted=path.arcTo(m,number(2),number(3),number(4),number(5),number(6),allowance);
			break;
		case 21:
			accepted=path.roundRect(m,number(2),number(3),number(4),number(5),
				{{{number(6),number(7)},{number(8),number(9)},{number(10),number(11)},{number(12),number(13)}}},allowance);
			break;
		case 24:{
			if(n<10)return JS_ThrowTypeError(c,"Canvas path copy arguments");
			const auto* source=handle(c,a[2]);if(!source)return JS_EXCEPTION;
			accepted=path.appendPath(source->path,{number(4),number(5),number(6),number(7),number(8),number(9)},
				allowance,JS_ToBool(c,a[3])>0);
			break;
		}
		case 25:{
			if(n<3||!JS_IsString(a[2]))return JS_ThrowTypeError(c,"Canvas SVG path data");
			size_t length=0;
			const auto reclaim=[c](const char* value){JS_FreeCString(c,value);};
			const std::unique_ptr<const char,decltype(reclaim)> input(JS_ToCStringLen(c,&length,a[2]),reclaim);
			if(!input)return JS_EXCEPTION;
			accepted=liveshell_web::parseSvgPath({input.get(),length},path,allowance);
			break;
		}
		}
	}catch(const std::bad_alloc&){return JS_ThrowRangeError(c,"Canvas path allocation limit");}
	engine.path_points=engine.path_points-before+path.size();
	return accepted?JS_UNDEFINED:JS_ThrowRangeError(c,"Canvas path geometry limit");
}
JSValue Engine::Impl::draw(JSContext*c,JSValueConst,int n,JSValueConst*a){
	if(n<12)return JS_ThrowTypeError(c,"drawImage arguments");auto*d=handle(c,a[0]);auto*s=handle(c,a[1]);if(!d||!s)return JS_EXCEPTION;
	if(d->immutableSnapshot())return JS_ThrowTypeError(c,"Canvas image snapshot is immutable");
	if(!self(c)->budget())return JS_ThrowInternalError(c,"Wallpaper frame time limit");d->canvas.state.globalAlpha=numeric(c,a[10],1);d->canvas.state.blend=blend(string(c,a[11]));
	Backend::ImageDraw rect{};
	for(int i=0;i<8;++i)if(JS_ToFloat64(c,&rect[i],a[i+2])<0)return JS_EXCEPTION;
	if(!std::all_of(rect.begin(),rect.end(),liveshell_canvas::number))return JS_UNDEFINED;
	if(!self(c)->image(d->canvas,s->canvas,rect,n>12&&JS_ToBool(c,a[12])>0))return JS_ThrowInternalError(c,"Canvas backend draw failed");
	return JS_UNDEFINED;
}

namespace {
struct ImageDataRegion {
	int x=0,y=0,width=0,height=0;
	size_t offset=0;
};
ImageDataRegion imageDataRegion(const Canvas& canvas,int x,int y,int width,int height){
	const int64_t left=std::max(0,x), top=std::max(0,y);
	const int64_t right=std::min<int64_t>(canvas.width,int64_t(x)+width);
	const int64_t bottom=std::min<int64_t>(canvas.height,int64_t(y)+height);
	if(right<=left||bottom<=top)return {};
	return {int(left),int(top),int(right-left),int(bottom-top),
	        (size_t(top-y)*width+size_t(left-x))*4};
}
}
JSValue Engine::Impl::pixels(JSContext*c,JSValueConst,int n,JSValueConst*a){
	if(n<5)return JS_ThrowTypeError(c,"getImageData arguments");auto*h=handle(c,a[0]);if(!h)return JS_EXCEPTION;
	int x=asint(numeric(c,a[1])),y=asint(numeric(c,a[2])),w=asint(numeric(c,a[3])),height=asint(numeric(c,a[4]));
	if(!Canvas::supportedExtent(w,height,Canvas::Extent::Web)||size_t(w)*height*4>Canvas::standardByteLimit)return JS_ThrowRangeError(c,"ImageData size");
	const auto region=imageDataRegion(h->canvas,x,y,w,height);
	const auto stride=size_t(w)*4;
	// With no source, QuickJS allocates a zeroed ArrayBuffer. Write the overlap
	// straight into it so transparent padding stays zero without an extra copy.
	JSValue result=JS_NewArrayBufferCopy(c,nullptr,stride*height);
	if(JS_IsException(result))return result;
	if(region.width){
		size_t bytes;
		auto* output=JS_GetArrayBuffer(c,&bytes,result);
		if(!output){JS_FreeValue(c,result);return JS_EXCEPTION;}
		auto* destination=output+region.offset;
		if(auto* backend=self(c)->web_canvas){
			if(!backend->readPixels(h->canvas,region.x,region.y,region.width,region.height,destination,stride)){
				JS_FreeValue(c,result);
				return JS_ThrowInternalError(c,"Canvas backend readback failed");
			}
		}else Backend::copyPixels(h->canvas,region.x,region.y,region.width,region.height,destination,stride);
	}
	return result;
}
JSValue Engine::Impl::put(JSContext*c,JSValueConst,int n,JSValueConst*a){
	if(n<6)return JS_ThrowTypeError(c,"putImageData arguments");auto*h=handle(c,a[0]);if(!h)return JS_EXCEPTION;
	if(h->immutableSnapshot())return JS_ThrowTypeError(c,"Canvas image snapshot is immutable");
	size_t bytes=0;uint8_t*b=JS_GetArrayBuffer(c,&bytes,a[1]);int w=asint(numeric(c,a[2])),height=asint(numeric(c,a[3])),x=asint(numeric(c,a[4])),y=asint(numeric(c,a[5]));
	if(!b||!Canvas::supportedExtent(w,height,Canvas::Extent::Web)||
	   bytes>Canvas::standardByteLimit||size_t(w)*height*4!=bytes)return JS_ThrowRangeError(c,"ImageData size");
	const auto region=imageDataRegion(h->canvas,x,y,w,height);
	if(!region.width)return JS_UNDEFINED;
	if(!self(c)->cpuWrite(h->canvas))return JS_ThrowInternalError(c,"Canvas backend pixel synchronization failed");
	const auto destinationStride=size_t(h->canvas.width)*4,sourceStride=size_t(w)*4;
	auto* destination=h->canvas.pixels.data()+(size_t(region.y)*h->canvas.width+region.x)*4;
	const auto* source=b+region.offset;
	for(int row=0;row<region.height;++row)
		memcpy(destination+row*destinationStride,source+row*sourceStride,size_t(region.width)*4);
	return JS_UNDEFINED;
}
JSValue Engine::Impl::asset(JSContext*c,JSValueConst,int n,JSValueConst*a){if(n<1)return JS_NULL;std::string name=string(c,a[0]);while(name.rfind("./",0)==0)name.erase(0,2);auto i=self(c)->asset_names.find(name);return i==self(c)->asset_names.end()?JS_NULL:JS_DupValue(c,self(c)->assets[i->second]);}
bool Engine::Impl::exception(std::string&error,const char*where){runtime_budget.begin(LIVESHELL_RUNTIME_BUDGET_MS);JSValue e=JS_GetException(ctx);error=std::string(where)+": "+string(ctx,e);JSValue stack=JS_IsObject(e)?JS_GetPropertyStr(ctx,e,"stack"):JS_UNDEFINED;if(JS_IsString(stack))error+=" "+string(ctx,stack);JS_FreeValue(ctx,stack);JS_FreeValue(ctx,e);runtime_budget.clear();if(error.size()>400)error.resize(400);return false;}
bool Engine::Impl::webException(std::string& error,const char* where){
	const double elapsed=runtime_budget.elapsed_ms(),limit=runtime_budget.limit_ms();
	const bool thread_cpu=runtime_budget.uses_thread_cpu();
	const bool clock_failed=limit>0&&!std::isfinite(elapsed);
	web_budget_exceeded=std::isfinite(elapsed)&&limit>0&&elapsed>=limit;
	exception(error,where);
	if(clock_failed){
		error.insert(0,thread_cpu?"[budget_clock=thread_cpu sample_failed] ":"[budget_clock=wall sample_failed] ");
		if(error.size()>400)error.resize(400);
	}else if(web_budget_exceeded){
		char timing[128];
		snprintf(timing,sizeof(timing),"[budget_clock=%s elapsed_ms=%.3f limit_ms=%.3f] ",
			thread_cpu?"thread_cpu":"wall",elapsed,limit);
		error.insert(0,timing);
		if(error.size()>400)error.resize(400);
	}
	return false;
}
bool Engine::Impl::evaluate(const std::string&s,const char*name,std::string&error){JSValue r=JS_Eval(ctx,s.c_str(),s.size(),name,JS_EVAL_TYPE_GLOBAL);if(JS_IsException(r))return exception(error,name);JS_FreeValue(ctx,r);return true;}
JSValue Engine::Impl::call(const char*name,int n,JSValueConst*a){JSValue g=JS_GetGlobalObject(ctx),f=JS_GetPropertyStr(ctx,g,name);JSValue r=JS_Call(ctx,f,g,n,a);JS_FreeValue(ctx,f);JS_FreeValue(ctx,g);return r;}
bool Engine::Impl::init(std::string&error){
	rt=JS_NewRuntime();if(!rt){error="JavaScript runtime allocation";return false;}JS_SetMemoryLimit(rt,32u<<20);JS_SetMaxStackSize(rt,256u<<10);JS_SetInterruptHandler(rt,interrupt,this);ctx=JS_NewContext(rt);if(!ctx){error="JavaScript context allocation";return false;}JS_SetContextOpaque(ctx,this);
	if(canvas_class==0)JS_NewClassID(&canvas_class);JSClassDef def{};def.class_name="LiveShellCanvas";def.finalizer=finalize;JS_NewClass(rt,canvas_class,&def);
	if(scene_data)return true;
	JSValue g=JS_GetGlobalObject(ctx);
	struct Binding{const char*name;JSCFunction*fn;int argc;};for(auto b:{Binding{"__ls_new",create,2},Binding{"__ls_size",size,1},Binding{"__ls_cmd",command,2},Binding{"__ls_draw",draw,13},Binding{"__ls_pattern",patternSnapshot,1},Binding{"__ls_pixels",pixels,5},Binding{"__ls_put",put,6},Binding{"__ls_asset",asset,1},Binding{"__ls_color",canonical,1},Binding{"__ls_gl",webGL,2},Binding{"__ls_video",webVideo,3},Binding{"__ls_decode_bitmap",decodeWebBitmap,1},Binding{"__ls_web_console",webConsole,2}})JS_SetPropertyStr(ctx,g,b.name,JS_NewCFunction(ctx,b.fn,b.name,b.argc));JS_FreeValue(ctx,g);return true;
}
void Engine::Impl::captureSceneStorage(){
	if(!storage_active||scripts->captureStorage(storage_snapshot))return;
	JS_FreeValue(ctx,JS_GetException(ctx));
	storage_note="SceneScript local storage could not be captured";
}
void Engine::Impl::saveStorage(bool immediate){
	if(!storage_active||storage_snapshot.empty()||storage_snapshot==storage_saved)return;
	const auto now=std::chrono::steady_clock::now();
	if(!immediate&&now<storage_next_save)return;
	storage_next_save=now+std::chrono::seconds(1);
	const bool web=type_text=="web";
	const auto limit=web?maxWebStorageSnapshot:liveshell_scene_storage::maxBytes;
	if(liveshell_scene_storage::write(storage_path,storage_snapshot,limit)){
		storage_saved=storage_snapshot;
		storage_note.clear();
	}else storage_note=web?"Web local storage could not be saved":"SceneScript local storage could not be saved";
}
bool Engine::Impl::configureWebStorage(const std::string& path,const Impl* previous,std::string& error){
	using liveshell_particle_content::detail::Value;
	const Value global{ctx,JS_GetGlobalObject(ctx)};
	const Value restore{ctx,JS_GetPropertyStr(ctx,global.value,"__ls_restoreWebStorage")};
	web_storage_snapshot=JS_GetPropertyStr(ctx,global.value,"__ls_snapshotWebStorage");
	if(!JS_IsFunction(ctx,restore.value)||!JS_IsFunction(ctx,web_storage_snapshot)){
		error="Cannot initialize Web storage";
		return false;
	}
	for(const char* name:{"__ls_restoreWebStorage","__ls_snapshotWebStorage"}){
		const JSAtom atom=JS_NewAtom(ctx,name);
		const int removed=JS_DeleteProperty(ctx,global.value,atom,JS_PROP_THROW);
		JS_FreeAtom(ctx,atom);
		if(removed<0)return exception(error,"Web storage initialization");
	}
	web_storage_bundle=path;
	if(storage_snapshot.empty()){
		if(previous&&previous->web_storage_bundle==path&&previous->storage_path==storage_path){
			storage_snapshot=previous->storage_snapshot;
			storage_saved=previous->storage_saved;
			storage_note=previous->storage_note;
		}else if(!storage_path.empty()){
			if(liveshell_scene_storage::read(storage_path,storage_snapshot,maxWebStorageSnapshot))
				storage_saved=storage_snapshot;
			else storage_note="Web local storage could not be read";
		}
	}
	if(storage_snapshot.empty())return true;
	Value data{ctx,JS_NewStringLen(ctx,storage_snapshot.data(),storage_snapshot.size())};
	if(JS_IsException(data.value))return exception(error,"Web storage allocation");
	const Value loaded{ctx,JS_Call(ctx,restore.value,JS_UNDEFINED,1,&data.value)};
	if(JS_IsException(loaded.value))return exception(error,"Web storage restore");
	if(!JS_IsBool(loaded.value)||!JS_ToBool(ctx,loaded.value)){
		storage_snapshot.clear();
		storage_note="Invalid Web local storage was ignored";
	}
	return true;
}
void Engine::Impl::captureWebStorage(){
	if(JS_IsUndefined(web_storage_snapshot))return;
	runtime_budget.begin(LIVESHELL_RUNTIME_BUDGET_MS);
	const liveshell_particle_content::detail::Value result{ctx,JS_Call(ctx,web_storage_snapshot,JS_UNDEFINED,0,nullptr)};
	runtime_budget.clear();
	if(JS_IsUndefined(result.value))return;
	size_t size=0;
	const char* bytes=JS_IsString(result.value)?JS_ToCStringLen(ctx,&size,result.value):nullptr;
	if(bytes){
		if(size<=maxWebStorageSnapshot)storage_snapshot.assign(bytes,size);
		JS_FreeCString(ctx,bytes);
		if(size<=maxWebStorageSnapshot)return;
	}
	JS_FreeValue(ctx,JS_GetException(ctx));
	storage_note="Web local storage could not be captured";
}
bool Engine::Impl::finishWebScriptJobs(unsigned& remaining,std::string& error){
	while(JS_IsJobPending(rt)){
		if(!remaining||!budget()){
			error="Web script startup microtask limit";
			return false;
		}
		--remaining;
		JSContext* job=nullptr;
		if(JS_ExecutePendingJob(rt,&job)<0)return exception(error,"web script startup microtask");
	}
	if(budget())return true;
	error="Web script startup time limit";
	return false;
}
bool Engine::Impl::loadWebModules(JSValueConst web,int version,unsigned& startupJobs,std::string& error){
	struct Value {
		JSContext* context;
		JSValue value;
		~Value(){JS_FreeValue(context,value);}
	};
	const Value declaration{ctx,JS_GetPropertyStr(ctx,web,"modules")};
	if(JS_IsUndefined(declaration.value))return true;
	if(version<41||!JS_IsObject(declaration.value)){
		error="Web modules require version 41 and a valid catalog";return false;
	}
	const Value sources{ctx,JS_GetPropertyStr(ctx,declaration.value,"sources")};
	const Value entries{ctx,JS_GetPropertyStr(ctx,declaration.value,"entries")};
	const auto count=[&](JSValueConst value,int maximum){
		const int length=asint(propnum(ctx,value,"length",-1),-1);
		return JS_IsArray(ctx,value)&&length>0&&length<=maximum?length:0;
	};
	const int sourceCount=count(sources.value,128),entryCount=count(entries.value,32);
	if(!sourceCount||!entryCount){error="Invalid Web module source or entry count";return false;}
	const auto text=[&](JSValueConst value,std::size_t maximum,std::string& output){
		if(!JS_IsString(value))return false;
		std::size_t size;
		const char* bytes=JS_ToCStringLen(ctx,&size,value);
		if(!bytes)return false;
		const bool valid=size<=maximum;
		if(valid)output.assign(bytes,size);
		JS_FreeCString(ctx,bytes);
		return valid;
	};
	web_modules=std::make_unique<liveshell_scripts::ModuleStore>(ctx,liveshell_scripts::ModuleStore::Mode::Web);
	std::size_t total=0;
	for(int i=0;i<sourceCount;++i){
		const Value row{ctx,JS_GetPropertyUint32(ctx,sources.value,i)};
		const Value nameValue{ctx,JS_GetPropertyStr(ctx,row.value,"name")},sourceValue{ctx,JS_GetPropertyStr(ctx,row.value,"source")};
		std::string name,source;
		if(!text(nameValue.value,1024,name)||!text(sourceValue.value,256u<<10,source)||
		   (total+=source.size())>(2u<<20)){
			error="Invalid Web module source or source budget exceeded";return false;
		}
		if(!web_modules->add(name,source,error))return false;
	}
	web_modules->attach();
	const Value global{ctx,JS_GetGlobalObject(ctx)},document{ctx,JS_GetPropertyStr(ctx,global.value,"document")};
	if(JS_SetPropertyStr(ctx,document.value,"readyState",JS_NewString(ctx,"interactive"))<0)
		return exception(error,"web module document");
	for(int i=0;i<entryCount;++i){
		const Value value{ctx,JS_GetPropertyUint32(ctx,entries.value,i)};
		std::string entry;
		if(!text(value.value,1024,entry)){error="Invalid Web module entry";return false;}
		const Value loaded{ctx,web_modules->evaluate(entry)};
		if(JS_IsException(loaded.value))return exception(error,"web module");
		if(!finishWebScriptJobs(startupJobs,error))return false;
	}
	return true;
}
bool Engine::Impl::load(const std::string&path,std::string&error,const Impl* previous,const SceneMediaThumbnail* initialThumbnail){
	File file(std::fopen(path.c_str(),"rb"));
	if(!file){error="Cannot open imported wallpaper";return false;}
	if(std::fseek(file.get(),0,SEEK_END)!=0){error="Cannot size imported wallpaper";return false;}
	const long file_size=std::ftell(file.get());
	if(file_size<12||file_size>long(max_file)){error="Wallpaper size limit";return false;}
	uint8_t header[12]{};
	if(!readAt(file.get(),0,header,sizeof(header))||memcmp(header,"LSWALL01",8)!=0){error="Invalid wallpaper bundle";return false;}
	const uint32_t jsize=le32(header+8);
	if(jsize==0||jsize>max_json||jsize>size_t(file_size)-12){error="Invalid wallpaper manifest length";return false;}
	const size_t payloadBase=12+jsize,payloadSize=size_t(file_size)-payloadBase;
	if(!init(error))return false;runtime_budget.begin(1000);
	// QuickJS requires a NUL byte after input_len, including for length-delimited JSON.
	std::string manifest_text(jsize,'\0');
	if(std::fread(manifest_text.data(),1,jsize,file.get())!=jsize){error="Cannot read wallpaper manifest";return false;}
	JSValue root=JS_ParseJSON(ctx,manifest_text.c_str(),manifest_text.size(),"wallpaper.json");if(JS_IsException(root))return exception(error,"manifest");
	auto finish=[&](bool ok){JS_FreeValue(ctx,root);runtime_budget.clear();web_startup_shader_ms=0;return ok;};
	const double version=propnum(ctx,root,"version");
	if(version>=10){
		JSValue declared=JS_GetPropertyStr(ctx,root,"version");double exact=0;
		const bool valid=JS_IsNumber(declared)&&JS_ToFloat64(ctx,&exact,declared)==0&&exact==version&&exact==std::floor(exact);JS_FreeValue(ctx,declared);
		if(!valid){error="Wallpaper versions 10 and later require an exact numeric version";return finish(false);}
	}
	if(version<minManifestVersion||version>maxManifestVersion||version!=std::floor(version)||propnum(ctx,root,"width")!=320||propnum(ctx,root,"height")!=180){error="Unsupported wallpaper version/resolution";return finish(false);}
	title_text=propstr(ctx,root,"title");type_text=propstr(ctx,root,"type");
	if(web_canvas&&type_text!="web"){error="Canvas backend loading requires a web wallpaper";return finish(false);}
	if(scene_data&&type_text!="scene"){error="Scene data loading requires a scene wallpaper";return finish(false);}
	if(type_text=="web"){
		JSValue web=JS_GetPropertyStr(ctx,root,"web");
		if(!JS_IsObject(web)||JS_IsArray(ctx,web)){JS_FreeValue(ctx,web);error="Invalid web wallpaper";return finish(false);}
		JSValue context=JS_GetPropertyStr(ctx,web,"context"),resolution=JS_GetPropertyStr(ctx,web,"gpuResolution");
		const bool hasContext=!JS_IsUndefined(context),hasResolution=!JS_IsUndefined(resolution);
		std::string contextText,resolutionText;
		web_gl=version>=42&&JS_IsString(context)&&textBytes(ctx,context,contextText)&&contextText=="webgl2";
		if(JS_IsString(resolution)&&textBytes(ctx,resolution,resolutionText)){
			if(version>=16&&resolutionText=="640x360")web_gpu_width=640;
			if(version>=fullHdWebManifestVersion&&resolutionText=="1920x1080")web_gpu_width=1920;
		}
		JS_FreeValue(ctx,context);JS_FreeValue(ctx,resolution);JS_FreeValue(ctx,web);
		if(hasContext&&!web_gl){error="WebGL2 requires wallpaper version 42 and webgl2 context";return finish(false);}
		if(hasResolution&&web_gpu_width==320){
			error="GPU web resolution requires version 16 for 640x360 or version 105 for 1920x1080";
			return finish(false);
		}
		if(web_gl&&!web_canvas){
			if(allow_gpu_metadata)return finish(true);
			error="WebGL2 wallpaper requires the selected GPU helper";return finish(false);
		}
		if(web_gl&&!web_canvas->supportsWebGL2()){error="Selected Canvas backend does not support WebGL2";return finish(false);}
	}
	JSValue list=JS_GetPropertyStr(ctx,root,"assets");int count=asint(propnum(ctx,list,"length"));if(count<0||count>1024){JS_FreeValue(ctx,list);error="Asset count limit";return finish(false);}
	std::vector<liveshell_text_content::Asset> raw_assets;raw_assets.reserve(size_t(count));
	std::vector<bool> particleAtlasAssets;particleAtlasAssets.reserve(size_t(count));
	std::vector<bool> sceneVideoAssets;sceneVideoAssets.reserve(size_t(count));
	std::vector<bool> private_font_assets;private_font_assets.reserve(size_t(count));std::set<std::string> all_asset_names;
	size_t rasterEnd=0, decodedRasterBytes=0;
	std::vector<uint8_t> rawImage, storedImage;
	const bool packedScene=type_text=="scene"&&version>=qoiRasterManifestVersion;
	std::vector<std::pair<size_t,size_t>> packedRanges;
	for(int i=0;i<count;++i){
		JSValue a=JS_GetPropertyUint32(ctx,list,i);int w=asint(propnum(ctx,a,"width")),h=asint(propnum(ctx,a,"height"));double off=propnum(ctx,a,"offset",-1),len=propnum(ctx,a,"length",-1);std::string name=propstr(ctx,a,"name"),role=propstr(ctx,a,"role");
		JSValue encoding=JS_GetPropertyStr(ctx,a,"encoding");std::string encodingText;
		const bool hasEncoding=!JS_IsUndefined(encoding);
		const bool qoi=packedScene&&JS_IsString(encoding)&&textBytes(ctx,encoding,encodingText)&&encodingText=="qoi";
		JS_FreeValue(ctx,encoding);JS_FreeValue(ctx,a);
		const bool data_asset=role=="data",font_asset=role=="font",particleAtlasAsset=role=="particle-atlas";
		const bool videoAsset=role=="scene-video";
		if((!role.empty()&&role!="color"&&!data_asset&&!font_asset&&!particleAtlasAsset&&!videoAsset)||(data_asset&&version<6)||
		   (font_asset&&(version<13||type_text!="web"))||
		   (videoAsset&&(version<sceneVideoTextureManifestVersion||type_text!="scene"))||
		   (particleAtlasAsset&&(version<48||type_text!="scene"||
		       (version<fullParticleSheetManifestVersion&&(w<3||h<3))))){
			JS_FreeValue(ctx,list);error="Unsupported image asset role/version";return finish(false);
		}
		if(w<=0||h<=0||w>2048||h>2048||off<0||off!=std::floor(off)||off+len>payloadSize||all_asset_names.count(name)||name.empty()||name.size()>1024){JS_FreeValue(ctx,list);error="Invalid image asset bounds";return finish(false);}
		const size_t decodedBytes=size_t(w)*h*4;
		if((hasEncoding&&!qoi)||(qoi?(!(len>=23&&len<double(decodedBytes))||len!=std::floor(len)):len!=double(decodedBytes))||
		   (packedScene&&decodedBytes>max_pixels-decodedRasterBytes)){
			JS_FreeValue(ctx,list);error="Invalid image encoding or decoded raster budget";return finish(false);
		}
		if(packedScene){
			decodedRasterBytes+=decodedBytes;
			const auto begin=size_t(off),end=size_t(off+len);
			for(const auto& range:packedRanges)if(begin<range.second&&range.first<end){
				JS_FreeValue(ctx,list);error="Overlapping scene image payloads";return finish(false);
			}
			packedRanges.emplace_back(begin,end);
		}
		rasterEnd=std::max(rasterEnd,size_t(off+len));
		raw_assets.push_back({w,h,!data_asset});private_font_assets.push_back(font_asset);particleAtlasAssets.push_back(particleAtlasAsset);
		sceneVideoAssets.push_back(videoAsset);all_asset_names.insert(name);
		double factor=type_text=="scene"&&!scene_data&&!particleAtlasAsset&&!videoAsset?std::min({1.0,320.0/w,180.0/h}):1.0;int rw=std::max(1,asint(w*factor)),rh=std::max(1,asint(h*factor));
		JSValue v=make(rw,rh);if(JS_IsException(v)){JS_FreeValue(ctx,list);return finish(exception(error,"image allocation"));}
		auto*p=handle(ctx,v);
		p->bundleAsset=true;
		p->imageAsset=!data_asset&&!font_asset;
		const bool scaled=rw!=w||rh!=h;
		if(scaled)rawImage.resize(decodedBytes);
		auto* source=scaled?rawImage.data():p->canvas.pixels.data();
		if(qoi)storedImage.resize(size_t(len));
		if(!readAt(file.get(),payloadBase+size_t(off),qoi?storedImage.data():source,size_t(len))){
			JS_FreeValue(ctx,v);JS_FreeValue(ctx,list);error="Cannot read wallpaper image payload";return finish(false);
		}
		if(qoi&&!liveshell_raster_codec::decodeQoi(storedImage.data(),storedImage.size(),source,decodedBytes,w,h)){
			JS_FreeValue(ctx,v);JS_FreeValue(ctx,list);error="Invalid QOI image payload";return finish(false);
		}
		if(scaled)for(int y=0;y<rh;++y)for(int x=0;x<rw;++x){
			double fx=(x+.5)*w/rw-.5,fy=(y+.5)*h/rh-.5;int x0=int(std::floor(fx)),y0=int(std::floor(fy));double tx=fx-x0,ty=fy-y0,acc[4]{};
			for(int j=0;j<2;++j)for(int k=0;k<2;++k){
				auto*s=source+(size_t(std::clamp(y0+j,0,h-1))*w+std::clamp(x0+k,0,w-1))*4;double weight=(k?tx:1-tx)*(j?ty:1-ty),a=s[3]/255.0;
				for(int c=0;c<3;++c)acc[c]+=s[c]*(data_asset?1:a)*weight;acc[3]+=a*weight;
			}
			auto*d=p->canvas.pixels.data()+(y*rw+x)*4;
			for(int c=0;c<3;++c)d[c]=byte(data_asset?acc[c]:acc[3]>0?acc[c]/acc[3]:0);d[3]=byte(acc[3]*255);
		}
		if(!font_asset)asset_names[name]=assets.size();assets.push_back(v);
	}JS_FreeValue(ctx,list);
	if(!readSourceShaderPrograms(ctx,root,version,type_text=="scene",assets.size(),scene_programs)){
		error="Invalid source shader table or wallpaper version";return finish(false);
	}
	scene_shader_audio=std::any_of(scene_programs.begin(),scene_programs.end(),[](const auto& program){return program.audioSpectrum;});
	scene_uses_artwork=std::any_of(scene_programs.begin(),scene_programs.end(),[](const auto& program){
		return std::any_of(program.textures.begin(),program.textures.end(),[](const auto& texture){
			return liveshell_scene_artwork::isProvider(texture.mediaArtwork);
		});
	});
	if(scene_uses_artwork&&assets.size()>1022){error="Scene artwork needs room for two assets";return finish(false);}
	if(!readSourceShaderGraphs(ctx,root,version,type_text=="scene",scene_programs,scene_shader_graphs)){
		error="Invalid source shader graph table or wallpaper version";return finish(false);
	}
	if(type_text=="scene"){
		JSValue s=JS_GetPropertyStr(ctx,root,"scene");
		const bool valid=JS_IsObject(s)&&!JS_IsArray(ctx,s)&&
		    readSceneVideos(ctx,s,int(version),payloadBase,payloadSize,rasterEnd,raw_assets,sceneVideoAssets,scene_videos);
		JS_FreeValue(ctx,s);
		if(!valid){error="Invalid scene container or video catalog";return finish(false);}
		if(!scene_videos.empty())scene_video_file=std::move(file);
	}
	const auto videoSlot=[&](int index){return index>=0&&std::size_t(index)<sceneVideoAssets.size()&&sceneVideoAssets[index];};
	for(const auto& program:scene_programs)for(const auto& texture:program.textures){
		if(std::any_of(texture.frames.begin(),texture.frames.end(),[&](const auto& frame){return videoSlot(frame.asset);})){
			error="Animated shader samplers require raster texture frames";return finish(false);
		}
		if(videoSlot(texture.asset)&&(version<videoShaderSamplerManifestVersion||program.puppetLocal||
		   liveshell_scene_artwork::isProvider(texture.mediaArtwork)||texture.uvScale[0]!=1||texture.uvScale[1]!=1)){
			error="Scene video shader sampler requires schema 180 and an ordinary full color input";return finish(false);
		}
	}
	const auto videoFrames=[&](const std::vector<liveshell_layers::Frame>& frames){
		return std::any_of(frames.begin(),frames.end(),[&](const auto& frame){return videoSlot(frame.asset);});
	};
	if(scene_data){scene_assets.reserve(assets.size());for(auto a:assets)scene_assets.push_back(&handle(ctx,a)->canvas);}
	if(asset_only)return finish(true);
	if(type_text=="web"){
		JSValue web=JS_GetPropertyStr(ctx,root,"web");
		if(!readWebVideos(ctx,web,int(version),payloadBase,payloadSize,rasterEnd,web_videos)){
			JS_FreeValue(ctx,web);error="Invalid Web video catalog or payload bounds";return finish(false);
		}
		if(!web_videos.empty())web_video_file=std::move(file);
		JSValue global=JS_GetGlobalObject(ctx);
		if(web_gl)web_startup_shader_ms=max_webgl_startup_shader_ms;
		JS_SetPropertyStr(ctx,global,"innerWidth",JS_NewInt32(ctx,output.width));
		JS_SetPropertyStr(ctx,global,"innerHeight",JS_NewInt32(ctx,output.height));
		JS_FreeValue(ctx,global);
		if(!evaluate(web_boot,"canvas-host.js",error)){JS_FreeValue(ctx,web);return finish(false);}
		if(!configureWebStorage(path,previous,error)){JS_FreeValue(ctx,web);return finish(false);}
		if(web_gl&&!evaluate(web_gl_boot,"webgl2-host.js",error)){JS_FreeValue(ctx,web);return finish(false);}
		std::vector<web_font_registry::Source> font_sources;font_sources.reserve(assets.size());
		for(size_t i=0;i<assets.size();++i)font_sources.push_back({&handle(ctx,assets[i])->canvas,private_font_assets[i]?web_font_registry::Role::PrivateFont:raw_assets[i].color?web_font_registry::Role::Color:web_font_registry::Role::Data});
		if(!web_fonts.load(ctx,web,int(version),font_sources,error)){JS_FreeValue(ctx,web);return finish(false);}
		JSValue settings[]={JS_GetPropertyStr(ctx,web,"entry"),JS_GetPropertyStr(ctx,web,"images"),JS_NewInt32(ctx,int(version))};
		const bool image_metadata=!JS_IsUndefined(settings[0])||!JS_IsUndefined(settings[1]);
		if((image_metadata&&version<9)||(!JS_IsUndefined(settings[0])&&!JS_IsString(settings[0]))||
		   (!JS_IsUndefined(settings[1])&&(!JS_IsArray(ctx,settings[1])||propnum(ctx,settings[1],"length",-1)>1024))){
			JS_FreeValue(ctx,settings[0]);JS_FreeValue(ctx,settings[1]);JS_FreeValue(ctx,web);error="Web image metadata requires version 9 and valid resource fields";return finish(false);
		}
		JSValue r=call("__ls_configureImages",3,settings);JS_FreeValue(ctx,settings[1]);
		if(JS_IsException(r)){JS_FreeValue(ctx,settings[0]);JS_FreeValue(ctx,web);return finish(exception(error,"web image resources"));}JS_FreeValue(ctx,r);
		JSValue requests[]={settings[0],JS_GetPropertyStr(ctx,web,"resources"),
			JS_NewBool(ctx,version>=binaryWebResourcesManifestVersion),
			JS_NewBool(ctx,version>=textureWebResourcesManifestVersion)};
		if(!JS_IsUndefined(requests[1])&&(version<40||!JS_IsArray(ctx,requests[1])||propnum(ctx,requests[1],"length",-1)>64)){
			JS_FreeValue(ctx,requests[0]);JS_FreeValue(ctx,requests[1]);JS_FreeValue(ctx,web);
			error="Web request resources require version 40 and a valid catalog";return finish(false);
		}
		r=call("__ls_configureWebResources",4,requests);JS_FreeValue(ctx,requests[0]);JS_FreeValue(ctx,requests[1]);
		if(JS_IsException(r)){JS_FreeValue(ctx,web);return finish(exception(error,"web request resources"));}JS_FreeValue(ctx,r);
		if(!web_videos.empty()){
			JSValue videos=JS_NewArray(ctx);
			uint32_t index=0;
			for(const auto& [name,video]:web_videos){
				JSValue row=JS_NewObject(ctx);
				if(JS_IsException(row)||JS_SetPropertyStr(ctx,row,"name",JS_NewStringLen(ctx,name.data(),name.size()))<0||
				   JS_SetPropertyStr(ctx,row,"width",JS_NewInt32(ctx,video.width))<0||
				   JS_SetPropertyStr(ctx,row,"height",JS_NewInt32(ctx,video.height))<0||
				   JS_SetPropertyStr(ctx,row,"videoWidth",JS_NewInt32(ctx,video.videoWidth))<0||
				   JS_SetPropertyStr(ctx,row,"videoHeight",JS_NewInt32(ctx,video.videoHeight))<0||
				   JS_SetPropertyStr(ctx,row,"fps",JS_NewFloat64(ctx,video.fps))<0||
				   JS_SetPropertyStr(ctx,row,"frameCount",JS_NewInt32(ctx,int(video.offsets.size()-1)))<0){
					JS_FreeValue(ctx,row);JS_FreeValue(ctx,videos);JS_FreeValue(ctx,web);
					return finish(exception(error,"web video resources"));
				}
				if(JS_SetPropertyUint32(ctx,videos,index++,row)<0){
					JS_FreeValue(ctx,videos);JS_FreeValue(ctx,web);return finish(exception(error,"web video resources"));
				}
			}
			JSValue args[]={JS_GetPropertyStr(ctx,web,"entry"),videos};
			r=call("__ls_configureVideos",2,args);JS_FreeValue(ctx,args[0]);JS_FreeValue(ctx,videos);
			if(JS_IsException(r)){JS_FreeValue(ctx,web);return finish(exception(error,"web video resources"));}JS_FreeValue(ctx,r);
		}
		JSValue html=JS_GetPropertyStr(ctx,web,"html");r=call("__ls_initDom",1,&html);JS_FreeValue(ctx,html);
		if(JS_IsException(r)){JS_FreeValue(ctx,web);return finish(exception(error,"web DOM"));}
		const int roots=asint(numeric(ctx,r));JS_FreeValue(ctx,r);
		JSValue scripts=JS_GetPropertyStr(ctx,web,"scripts");int n=asint(propnum(ctx,scripts,"length"));if(n<0||n>32){JS_FreeValue(ctx,scripts);JS_FreeValue(ctx,web);error="Script count limit";return finish(false);}
		unsigned startupJobs=256;
		for(int i=0;i<n;++i){
			JSValue s=JS_GetPropertyUint32(ctx,scripts,i);
			const auto name=propstr(ctx,s,"name");
			std::string source;
			bool validSource=true;
			if(web_gl){
				JSValue value=JS_GetPropertyStr(ctx,s,"source");
				size_t size=0;
				const char* text=JS_IsString(value)?JS_ToCStringLen(ctx,&size,value):nullptr;
				validSource=text&&size<=max_webgl_classic_script;
				if(validSource)source.assign(text,size);
				if(text)JS_FreeCString(ctx,text);
				JS_FreeValue(ctx,value);
				if(!validSource)error=size>max_webgl_classic_script?"WebGL classic script exceeds 3 MiB: "+name:
					"Invalid WebGL classic script source: "+name;
			}else{
				source=propstr(ctx,s,"source");
				validSource=source.size()<=max_classic_script;
			}
			JS_FreeValue(ctx,s);
			// A top-level script gets a microtask checkpoint before the next
			// script or the document-ready events. Timers and animation wait.
			if(!validSource||!evaluate(source,name.c_str(),error)||!finishWebScriptJobs(startupJobs,error)){
				JS_FreeValue(ctx,scripts);JS_FreeValue(ctx,web);return finish(false);
			}
		}
		JS_FreeValue(ctx,scripts);
		if(!loadWebModules(web,int(version),startupJobs,error)){JS_FreeValue(ctx,web);return finish(false);}
		JSValue properties=JS_GetPropertyStr(ctx,web,"properties");
		JSValueConst playback[]={properties,JS_NewInt32(ctx,web_frame_rate)};
		r=call("__ls_ready",2,playback);JS_FreeValue(ctx,properties);JS_FreeValue(ctx,web);if(JS_IsException(r))return finish(exception(error,"web initialization"));JS_FreeValue(ctx,r);
		// GPU initialization and pages that build their first paint source
		// can run ready tasks within the load budget, while time stays at zero.
		if(web_gl||roots<=0){
			JSValue bootstrapDom=JS_NewBool(ctx,!web_gl);
			for(int tasks=0;tasks<256&&budget();++tasks){
				if(JS_IsJobPending(rt)){
					JSContext* job=nullptr;
					if(JS_ExecutePendingJob(rt,&job)<0)return finish(exception(error,"Web startup job"));
					continue;
				}
				r=call("__ls_webStartupTask",1,&bootstrapDom);
				if(JS_IsException(r))return finish(exception(error,"Web startup task"));
				const bool ran=JS_IsBool(r)&&JS_ToBool(ctx,r)>0;
				JS_FreeValue(ctx,r);
				if(!ran)break;
			}
			if(!budget()){error=web_gl?"WebGL2 startup time limit":"Web startup time limit";return finish(false);}
		}
		if(roots<=0&&!JS_IsJobPending(rt)){
			r=call("__ls_hasRenderStartup");
			if(JS_IsException(r))return finish(exception(error,"web render sources"));
			const bool hasStartup=JS_ToBool(ctx,r)>0;JS_FreeValue(ctx,r);
			if(!hasStartup){error="This wallpaper requires Canvas2D or supported CSS layers";return finish(false);}
		}
	}else if(type_text=="scene"){
		JSValue s=JS_GetPropertyStr(ctx,root,"scene");scene.width=propnum(ctx,s,"width");scene.height=propnum(ctx,s,"height");scene.clearcolor={0,0,0,1};vectorprop(ctx,s,"clearcolor",scene.clearcolor);
		if(version>=expandedAnalyticalTrailsManifestVersion)scene.particleCapacity=liveshell_particle2d::max_prepared_particles;
		else if(version>=expandedAnalyticalSpritesManifestVersion)scene.particleCapacity=liveshell_particle2d::previous_large_scene_particles;
		else if(version>=denseParticleTrailsManifestVersion)scene.particleCapacity=liveshell_particle2d::previous_prepared_particles;
		else if(version>=aggregateParticleSceneManifestVersion)scene.particleCapacity=liveshell_particle2d::previous_aggregate_scene_particles;
		else if(version>=expandedParticleSceneManifestVersion)scene.particleCapacity=liveshell_particle2d::previous_scene_particles;
		scene.expandedParticleSceneBudgets=version>=expandedParticleSceneBudgetsManifestVersion;
		if(scene.expandedParticleSceneBudgets)scene.particleEmitterCapacity=liveshell_particle2d::max_root_emitters;
		else if(version>=largerParticleRootCountManifestVersion)scene.particleEmitterCapacity=liveshell_particle2d::intermediate_root_emitters;
		else if(version>=expandedParticleEmittersManifestVersion)scene.particleEmitterCapacity=liveshell_particle2d::previous_root_emitters;
		scene.projectedStaticParticleChildren=version>=projectedStaticParticleChildrenManifestVersion;
		scene.expandedParticleFollow=version>=expandedParticleFollowManifestVersion;
		scene.expandedParticleMotion=version>=expandedParticleMotionManifestVersion;
		scene.composedParticleTilt=version>=composedParticleTiltManifestVersion;
		scene.independentSpawnLifetime=version>=independentSpawnLifetimeManifestVersion;
		scene.worldSpaceSpawn=version>=worldSpaceSpawnManifestVersion;
		scene.deathParticleEvents=version>=deathParticleEventManifestVersion;
		scene.spacedTurbulence=version>=spacedTurbulenceManifestVersion;
		scene.timedSpacedTurbulence=version>=timedSpacedTurbulenceManifestVersion;
		scene.wideTrailRate=version>=wideTrailRateManifestVersion;
		scene.signedParticleRopeScale=version>=signedParticleRopeManifestVersion;
		if(version>=expandedSceneLayersManifestVersion)scene.sourceLayerLimit=liveshell_layers::maxOrdinaryLayers;
		else if(version>=denseSceneManifestVersion)scene.sourceLayerLimit=liveshell_layers::denseLayerLimit;
		scene.unicodeText=version>=unicodeSceneTextManifestVersion;
		if(!liveshell_text_content::readFonts(ctx,s,int(version),raw_assets,scene.fonts,error,scene.unicodeText)){JS_FreeValue(ctx,s);return finish(false);}
		if(std::any_of(scene.fonts.begin(),scene.fonts.end(),[&](const auto& font){return videoSlot(font.asset);})){
			JS_FreeValue(ctx,s);error="Scene video texture cannot be used as a font atlas";return finish(false);
		}
		if(version>=5&&!liveshell_puppet2d::readModels(ctx,s,scene.puppets,error)){JS_FreeValue(ctx,s);return finish(false);}
		if(!liveshell_puppet2d::readCamera(ctx,s,scene.cameraX,scene.cameraY,scene.cameraAngle,error)){JS_FreeValue(ctx,s);return finish(false);}
		JSValue zoom=JS_GetPropertyStr(ctx,s,"cameraZoom");
		if(!JS_IsUndefined(zoom)){
			scene.cameraZoom=numeric(ctx,zoom,0);
			const bool valid=version>=cameraZoomManifestVersion&&JS_IsNumber(zoom)&&liveshell_layers::validCameraZoom(scene.cameraZoom);
			if(!valid){JS_FreeValue(ctx,zoom);JS_FreeValue(ctx,s);error="Invalid orthographic camera zoom";return finish(false);}
		}
		JS_FreeValue(ctx,zoom);
		JSValue shake=JS_GetPropertyStr(ctx,s,"cameraShake");
		bool cameraShakeBound=false;
		if(!JS_IsUndefined(shake)){
			JSValue enabled=JS_GetPropertyStr(ctx,shake,"enabled"),user=JS_GetPropertyStr(ctx,shake,"user");
			cameraShakeBound=!JS_IsUndefined(user);
			std::string userName;
			const bool validUser=!cameraShakeBound||(JS_IsString(user)&&textBytes(ctx,user,userName)&&
				!userName.empty()&&userName.size()<=128&&userName.find('\0')==std::string::npos);
			const double invalid=std::numeric_limits<double>::quiet_NaN();
			const liveshell_camera_shake::Settings settings{JS_IsBool(enabled)&&JS_ToBool(ctx,enabled)>0,
				checkedpropnum(ctx,shake,"amplitude",invalid),checkedpropnum(ctx,shake,"roughness",invalid),
				checkedpropnum(ctx,shake,"speed",invalid)};
			const bool valid=version>=cameraShakeManifestVersion&&JS_IsObject(shake)&&!JS_IsArray(ctx,shake)&&
				JS_IsBool(enabled)&&validUser&&liveshell_camera_shake::valid(settings);
			JS_FreeValue(ctx,enabled);JS_FreeValue(ctx,user);
			if(!valid){JS_FreeValue(ctx,shake);JS_FreeValue(ctx,s);error="Invalid orthographic camera shake";return finish(false);}
			scene.cameraShake=settings;
		}
		JS_FreeValue(ctx,shake);
		JSValue parallax=JS_GetPropertyStr(ctx,s,"parallax");
		if(!JS_IsUndefined(parallax)){
			const double invalid=std::numeric_limits<double>::quiet_NaN();
			const liveshell_parallax::Settings settings{checkedpropnum(ctx,parallax,"amount",invalid),
				checkedpropnum(ctx,parallax,"delay",invalid),checkedpropnum(ctx,parallax,"influence",invalid)};
			const bool valid=version>=24&&JS_IsObject(parallax)&&!JS_IsArray(ctx,parallax)&&liveshell_parallax::valid(settings);
			JS_FreeValue(ctx,parallax);
			if(!valid){JS_FreeValue(ctx,s);error="Camera parallax requires wallpaper version 24 and bounded settings";return finish(false);}
			scene.parallax=settings;
		}else JS_FreeValue(ctx,parallax);
		JSValue nodes=JS_GetPropertyStr(ctx,s,"nodes");
		if((version>=2&&!JS_IsArray(ctx,nodes))||(!JS_IsUndefined(nodes)&&!JS_IsArray(ctx,nodes))){JS_FreeValue(ctx,nodes);JS_FreeValue(ctx,s);error="Invalid scene nodes";return finish(false);}
		int node_count=asint(propnum(ctx,nodes,"length",0));
		if(node_count<0||node_count>512){JS_FreeValue(ctx,nodes);JS_FreeValue(ctx,s);error="Scene node limit";return finish(false);}
		for(int i=0;i<node_count;++i){
			JSValue n=JS_GetPropertyUint32(ctx,nodes,i);liveshell_layers::Node node;
			node.parent=indexprop(ctx,n,"parent");node.x=propnum(ctx,n,"x");node.y=propnum(ctx,n,"y");
			node.scaleX=propnum(ctx,n,"scaleX",1);node.scaleY=propnum(ctx,n,"scaleY",1);node.angle=propnum(ctx,n,"angle");
			JSValue visible=JS_GetPropertyStr(ctx,n,"visible");node.visible=JS_IsUndefined(visible)||JS_ToBool(ctx,visible)>0;JS_FreeValue(ctx,visible);
			JSValue depth=JS_GetPropertyStr(ctx,n,"parallaxDepth");
			if(!JS_IsUndefined(depth)){
				liveshell_parallax::Point point{};
				const bool valid=scene.parallax&&webNumberRow(ctx,depth,point)&&liveshell_parallax::validDepth(point);
				JS_FreeValue(ctx,depth);
				if(!valid){JS_FreeValue(ctx,n);JS_FreeValue(ctx,nodes);JS_FreeValue(ctx,s);error="Invalid node parallax depth";return finish(false);}
				node.parallaxDepth=point;
			}else JS_FreeValue(ctx,depth);
			scene.nodes.push_back(node);JS_FreeValue(ctx,n);
		}JS_FreeValue(ctx,nodes);
		JSValue ls=JS_GetPropertyStr(ctx,s,"layers");int n=asint(propnum(ctx,ls,"length"));if(n<0||std::size_t(n)>scene.layerLimit()){JS_FreeValue(ctx,ls);JS_FreeValue(ctx,s);error="Scene layer limit";return finish(false);}
		const int maxLayerEffects=version>=expandedLayerEffectsManifestVersion?
			liveshell_source_shader::maxLayerEffects:liveshell_source_shader::legacyLayerEffects;
		std::array<bool,liveshell_source_shader::maxCaptures> captureIds{};
		const int captureLimit=version>=expandedShaderCaptureManifestVersion?liveshell_source_shader::maxCaptures:
		    liveshell_source_shader::legacyMaxCaptures;
		for(int i=0;i<n;++i){
			JSValue l=JS_GetPropertyUint32(ctx,ls,i);liveshell_layers::Layer layer;
			JSValue kind=JS_GetPropertyStr(ctx,l,"source");
			const bool raster=JS_IsUndefined(kind);
			const bool composition=version>=19&&JS_IsString(kind)&&string(ctx,kind)=="composition";
			std::string source;
			const bool solid=JS_IsString(kind)&&textBytes(ctx,kind,source)&&source=="solid";
			JS_FreeValue(ctx,kind);
			if(!raster){
				JSValue asset=JS_GetPropertyStr(ctx,l,"asset");const bool noAsset=JS_IsUndefined(asset);JS_FreeValue(ctx,asset);
				if(!noAsset||(!composition&&(!solid||version<solidSceneSourceManifestVersion))){
					JS_FreeValue(ctx,l);JS_FreeValue(ctx,ls);JS_FreeValue(ctx,s);
					error=solid?"A solid source requires wallpaper version 120 without a raster asset":
					    "A composition source requires wallpaper version 19 without a raster asset";
					return finish(false);
				}
			}
			layer.asset=solid?liveshell_layers::solidSourceAsset:composition?-1:asint(propnum(ctx,l,"asset",-2),-2);
			if(raster&&(layer.asset==-1||liveshell_layers::solidLayer(layer)))layer.asset=-2;
			JSValue fullscreen=JS_GetPropertyStr(ctx,l,"fullscreenComposition");
			if(!JS_IsUndefined(fullscreen)){
				const bool valid=version>=fullscreenCompositionManifestVersion&&composition&&
				    JS_IsBool(fullscreen)&&JS_ToBool(ctx,fullscreen)>0;
				if(!valid){
					JS_FreeValue(ctx,fullscreen);JS_FreeValue(ctx,l);JS_FreeValue(ctx,ls);JS_FreeValue(ctx,s);
					error="Fullscreen composition requires schema 131 and a composition source";return finish(false);
				}
				layer.fullscreenComposition=true;
			}
			JS_FreeValue(ctx,fullscreen);
			JSValue viewportCapture=JS_GetPropertyStr(ctx,l,"viewportCapture");
			if(!JS_IsUndefined(viewportCapture)){
				const bool valid=version>=viewportCaptureManifestVersion&&composition&&!layer.fullscreenComposition&&
				    JS_IsBool(viewportCapture)&&JS_ToBool(ctx,viewportCapture)>0;
				JS_FreeValue(ctx,viewportCapture);
				if(!valid){
					JS_FreeValue(ctx,l);JS_FreeValue(ctx,ls);JS_FreeValue(ctx,s);
					error="Viewport capture requires schema 157 and a composition source";return finish(false);
				}
				layer.viewportCapture=true;
			}
			JSValue copyBackground=JS_GetPropertyStr(ctx,l,"copyBackground");
			if(!JS_IsUndefined(copyBackground)){
				const int sourceAsset=checkedindexprop(ctx,l,"asset",-2);
				const bool valid=version>=61&&raster&&JS_IsBool(copyBackground)&&sourceAsset==layer.asset&&
				    size_t(sourceAsset)<raw_assets.size()&&raw_assets[sourceAsset].color&&
				    !particleAtlasAssets[sourceAsset]&&!private_font_assets[sourceAsset];
				layer.copyBackground=valid&&JS_ToBool(ctx,copyBackground)>0;
				if(!valid){JS_FreeValue(ctx,copyBackground);JS_FreeValue(ctx,l);JS_FreeValue(ctx,ls);JS_FreeValue(ctx,s);
					error="Copy Background requires schema 61 and a color raster asset";return finish(false);}
			}
			JS_FreeValue(ctx,copyBackground);
			JSValue capture=JS_GetPropertyStr(ctx,l,"shaderCapture");
			if(!JS_IsUndefined(capture)){
				layer.shaderCapture=checkedindexprop(ctx,l,"shaderCapture");
				const int id=layer.shaderCapture;
				if(version<34||(!composition&&version<rasterShaderCaptureManifestVersion)||
				   (!composition&&!layer.copyBackground&&version<processedRasterCaptureManifestVersion)||
				   id<0||id>=captureLimit||captureIds[id]){
					JS_FreeValue(ctx,capture);JS_FreeValue(ctx,l);JS_FreeValue(ctx,ls);JS_FreeValue(ctx,s);
					error="Shader capture requires a supported source and a unique ID";return finish(false);
				}
				captureIds[id]=true;
			}
			JS_FreeValue(ctx,capture);
			JSValue captureEffectOutput=JS_GetPropertyStr(ctx,l,"captureEffectOutput");
			if(!JS_IsUndefined(captureEffectOutput)){
				const bool valid=version>=processedCopyCaptureManifestVersion&&layer.copyBackground&&layer.shaderCapture>=0&&
				    JS_IsBool(captureEffectOutput)&&JS_ToBool(ctx,captureEffectOutput)>0;
				if(!valid){
					JS_FreeValue(ctx,captureEffectOutput);JS_FreeValue(ctx,l);JS_FreeValue(ctx,ls);JS_FreeValue(ctx,s);
					error="Processed Copy Background capture requires schema 156 and a raster capture ID";return finish(false);
				}
				layer.captureEffectOutput=true;
			}
			JS_FreeValue(ctx,captureEffectOutput);
			JSValue captureWhenHidden=JS_GetPropertyStr(ctx,l,"captureWhenHidden");
			if(!JS_IsUndefined(captureWhenHidden)){
				const bool valid=version>=projectedShaderCaptureManifestVersion&&(composition||layer.captureEffectOutput)&&
				    layer.shaderCapture>=0&&
				    JS_IsBool(captureWhenHidden)&&JS_ToBool(ctx,captureWhenHidden)>0;
				if(!valid){
					JS_FreeValue(ctx,captureWhenHidden);JS_FreeValue(ctx,l);JS_FreeValue(ctx,ls);JS_FreeValue(ctx,s);
					error="Projected composition capture requires schema 117 and a capture ID";return finish(false);
				}
				layer.captureWhenHidden=true;
			}
			JS_FreeValue(ctx,captureWhenHidden);
			layer.x=propnum(ctx,l,"x");layer.y=propnum(ctx,l,"y");
			layer.scaleX=propnum(ctx,l,"scaleX",1);layer.scaleY=propnum(ctx,l,"scaleY",1);layer.angle=propnum(ctx,l,"angle");layer.alpha=propnum(ctx,l,"alpha",1);vectorprop(ctx,l,"color",layer.color);
			layer.node=indexprop(ctx,l,"node");
			if(solid){
				layer.width=checkedpropnum(ctx,l,"width",0);
				layer.height=checkedpropnum(ctx,l,"height",0);
				layer.animationRate=checkedpropnum(ctx,l,"animationRate",1);
				layer.puppet=checkedindexprop(ctx,l,"puppet");
				if(!sourceShaderString(ctx,l,"blend",11,layer.blend))layer.blend.clear();
			}else{
				layer.width=propnum(ctx,l,"width");layer.height=propnum(ctx,l,"height");
				layer.animationRate=propnum(ctx,l,"animationRate",1);
				layer.puppet=indexprop(ctx,l,"puppet");
				layer.blend=propstr(ctx,l,"blend");
			}
			if(!liveshell_particle_content::readLayer(ctx,l,int(version),layer.emitter,layer.particleWarmupUs,layer.particleAtlas,error)){JS_FreeValue(ctx,l);JS_FreeValue(ctx,ls);JS_FreeValue(ctx,s);return finish(false);}
			if(version<projectedParticleParentManifestVersion&&layer.emitter&&layer.emitter->perspective&&
			   layer.node>=0&&size_t(layer.node)<scene.nodes.size()&&scene.nodes[layer.node].parent>=0){
				JS_FreeValue(ctx,l);JS_FreeValue(ctx,ls);JS_FreeValue(ctx,s);
				error="Projected particles with a scene parent require schema 129";return finish(false);
			}
			if(!liveshell_particle_content::readChildren(ctx,l,int(version),layer.particleChildren)){
				JS_FreeValue(ctx,l);JS_FreeValue(ctx,ls);JS_FreeValue(ctx,s);error="Invalid particle children";return finish(false);
			}
			JSValue childrenOnly=JS_GetPropertyStr(ctx,l,"particleChildrenOnly");
			if(!JS_IsUndefined(childrenOnly)){
				if(version<particleChildrenOnlyManifestVersion||!JS_IsBool(childrenOnly)||!JS_ToBool(ctx,childrenOnly)){
					JS_FreeValue(ctx,childrenOnly);JS_FreeValue(ctx,l);JS_FreeValue(ctx,ls);JS_FreeValue(ctx,s);
					error="Child-only particle groups require schema 101 and a true flag";return finish(false);
				}
				layer.particleChildrenOnly=true;
			}
			JS_FreeValue(ctx,childrenOnly);
			{
				liveshell_particle_content::detail::Value ceiling(ctx,JS_GetPropertyStr(ctx,l,"particleRateCeiling"));
				const bool widerRate=!JS_IsUndefined(ceiling.value);
				if(widerRate&&(version<sceneParticleRateCeilingManifestVersion||
				   !liveshell_particle_content::detail::number(ctx,ceiling.value,layer.particleRateCeiling)||
				   layer.particleRateCeiling!=2)){
					JS_FreeValue(ctx,l);JS_FreeValue(ctx,ls);JS_FreeValue(ctx,s);
					error="Invalid live particle rate ceiling";return finish(false);
				}
				liveshell_particle_content::detail::Value value(ctx,JS_GetPropertyStr(ctx,l,"particleControls"));
				if(widerRate||!JS_IsUndefined(value.value)){
					liveshell_particle2d::InstanceControls controls;
					if(version<sceneParticleAppearanceManifestVersion||!layer.emitter||
					   layer.emitter->legacyAppearance||
					   !liveshell_particle_content::readControls(ctx,value.value,controls,version>=sceneParticleTimingManifestVersion,
					                                           layer.particleRateCeiling)||
					   (controls.size&&layer.particleChildrenOnly)||(controls.rate&&!layer.emitter->period_us)||
					   (widerRate&&!controls.rate)){
						JS_FreeValue(ctx,l);JS_FreeValue(ctx,ls);JS_FreeValue(ctx,s);
						error="Invalid particle appearance controls";return finish(false);
					}
					layer.particleControls=controls;
					layer.emitter->expandedVariableAnalyticalSprites|=widerRate&&!layer.emitter->trail;
				}
			}
			{
				liveshell_particle_content::detail::Value audio(ctx,JS_GetPropertyStr(ctx,l,"particleAudio"));
				if(!JS_IsUndefined(audio.value)){
					if(version<particleAudioManifestVersion||!layer.emitter||
					   !liveshell_particle_content::readAudioResponse(ctx,audio.value,layer.particleAudio.emplace())){
						JS_FreeValue(ctx,l);JS_FreeValue(ctx,ls);JS_FreeValue(ctx,s);
						error="Invalid particle audio response";return finish(false);
					}
					scene_particle_audio=true;
				}
			}
			{
				liveshell_particle_content::detail::Value projection(ctx,JS_GetPropertyStr(ctx,l,"particleProjection"));
				if(!JS_IsUndefined(projection.value)){
					std::array<double,3> values{};
					if(version<particleObjectProjectionManifestVersion||!layer.emitter||
					   !liveshell_particle_content::detail::vector(ctx,projection.value,values)){
						JS_FreeValue(ctx,l);JS_FreeValue(ctx,ls);JS_FreeValue(ctx,s);
						error="Invalid particle object projection";return finish(false);
					}
					layer.particleProjection=liveshell_layers::ParticleObjectProjection{values[0],values[1],values[2]};
				}
			}
			JSValue worldSpace=JS_GetPropertyStr(ctx,l,"particleWorldSpace");
			if(!JS_IsUndefined(worldSpace)){
				const bool valid=version>=particleWorldSpaceManifestVersion&&JS_IsBool(worldSpace)&&
				    JS_ToBool(ctx,worldSpace)&&layer.emitter.has_value();
				JS_FreeValue(ctx,worldSpace);
				if(!valid){
					JS_FreeValue(ctx,l);JS_FreeValue(ctx,ls);JS_FreeValue(ctx,s);
					error="Worldspace particles require schema 122, an emitter and a true flag";return finish(false);
				}
				layer.particleWorldSpace=true;
			}
			if(version<translucentParticleGainManifestVersion&&
			   ((layer.emitter&&layer.emitter->overbright!=1&&layer.blend=="source-over")||
			    std::any_of(layer.particleChildren.begin(),layer.particleChildren.end(),[](const auto& child){
				    return !child.additive&&child.emitter.overbright!=1;
			    }))){
				JS_FreeValue(ctx,l);JS_FreeValue(ctx,ls);JS_FreeValue(ctx,s);
				error="Translucent particle Overbright requires schema 87";return finish(false);
			}
			if(!liveshell_particle_content::readRefraction(ctx,l,int(version),layer.particleRefraction)||
			   (layer.particleRefraction&&layer.particleRefraction->normalAsset>=0&&
			    (size_t(layer.particleRefraction->normalAsset)>=raw_assets.size()||
			     raw_assets[layer.particleRefraction->normalAsset].color))){
				JS_FreeValue(ctx,l);JS_FreeValue(ctx,ls);JS_FreeValue(ctx,s);error="Invalid particle refraction normal data";return finish(false);
			}
			if(layer.particleRefraction&&version<expandedParticleRefractionManifestVersion&&
			   (layer.blend=="lighter"||!layer.particleChildren.empty())){
				JS_FreeValue(ctx,l);JS_FreeValue(ctx,ls);JS_FreeValue(ctx,s);
				error="Additive or parent particle refraction requires schema 95";return finish(false);
			}
			for(const auto& child:layer.particleChildren){
				if(version<liveshell_content::continuousParticleFollowManifestVersion&&layer.emitter&&
				   (layer.emitter->trail||layer.emitter->rope)&&child.mode==liveshell_particle2d::ChildMode::Follow){
					JS_FreeValue(ctx,l);JS_FreeValue(ctx,ls);JS_FreeValue(ctx,s);
					error="Event Follow on a particle trail or rope requires schema 75";return finish(false);
				}
				const auto validFrame=[&](int asset){
					return size_t(asset)<raw_assets.size()&&raw_assets[asset].color&&!private_font_assets[asset]&&
						particleAtlasAssets[asset]==bool(child.atlas&&(child.atlas->border||child.atlas->sheet));
				};
				if(!validFrame(child.asset)||(child.atlas&&!std::all_of(child.atlas->frames.begin(),child.atlas->frames.end(),validFrame))){
					JS_FreeValue(ctx,l);JS_FreeValue(ctx,ls);JS_FreeValue(ctx,s);error="Particle child requires matching color raster assets";return finish(false);
				}
			}
			if(layer.emitter){
				layer.asset=checkedindexprop(ctx,l,"asset",-2);
				layer.width=checkedpropnum(ctx,l,"width",0);layer.height=checkedpropnum(ctx,l,"height",0);
				layer.animationRate=checkedpropnum(ctx,l,"animationRate",1);
				layer.puppet=checkedindexprop(ctx,l,"puppet");
				if(layer.asset<0||size_t(layer.asset)>=raw_assets.size()||!raw_assets[size_t(layer.asset)].color){JS_FreeValue(ctx,l);JS_FreeValue(ctx,ls);JS_FreeValue(ctx,s);error="Sprite emitter requires a color raster asset";return finish(false);}
				if(layer.particleAtlas){
					for(int frame:layer.particleAtlas->frames)if(size_t(frame)>=raw_assets.size()||!raw_assets[frame].color||
					   ((layer.particleAtlas->border||layer.particleAtlas->sheet)&&!particleAtlasAssets[frame])){
						JS_FreeValue(ctx,l);JS_FreeValue(ctx,ls);JS_FreeValue(ctx,s);
						error="Particle atlas requires color raster assets";return finish(false);
					}
				}
			}
			if(!liveshell_text_content::readLayer(ctx,l,int(version),scene.fonts,layer,error,scene.unicodeText)){JS_FreeValue(ctx,l);JS_FreeValue(ctx,ls);JS_FreeValue(ctx,s);return finish(false);}
			if(layer.copyBackground&&layer.font>=0&&version<textCopyBackgroundManifestVersion){
				JS_FreeValue(ctx,l);JS_FreeValue(ctx,ls);JS_FreeValue(ctx,s);
				error="Text Copy Background requires schema 162";return finish(false);
			}
			JSValue colorBlend=JS_GetPropertyStr(ctx,l,"colorBlendMode");
			const bool hasColorBlend=!JS_IsUndefined(colorBlend);
			JS_FreeValue(ctx,colorBlend);
			if(hasColorBlend){
				layer.colorBlendMode=checkedindexprop(ctx,l,"colorBlendMode",-1);
				if(version<46||layer.colorBlendMode<1||!liveshell_layers::validLayerColorBlend(layer)||
				   size_t(layer.asset)>=raw_assets.size()||!raw_assets[layer.asset].color){
					JS_FreeValue(ctx,l);JS_FreeValue(ctx,ls);JS_FreeValue(ctx,s);
					error="Layer color blend mode requires schema 46 and a supported planar raster";return finish(false);
				}
			}
			if(!liveshell_puppet2d::readPlayback(ctx,l,layer.puppetAnimations,error)){JS_FreeValue(ctx,l);JS_FreeValue(ctx,ls);JS_FreeValue(ctx,s);return finish(false);}
			JSValue frames=JS_GetPropertyStr(ctx,l,"frames");int frame_count=asint(propnum(ctx,frames,"length",0));
			if((!JS_IsUndefined(frames)&&!JS_IsArray(ctx,frames))||frame_count<0||frame_count>4096){JS_FreeValue(ctx,frames);JS_FreeValue(ctx,l);JS_FreeValue(ctx,ls);JS_FreeValue(ctx,s);error="Texture sequence frame limit";return finish(false);}
			for(int j=0;j<frame_count;++j){JSValue f=JS_GetPropertyUint32(ctx,frames,j);liveshell_layers::Frame frame;frame.asset=indexprop(ctx,f,"asset",-2);frame.duration=propnum(ctx,f,"duration",-1);layer.frames.push_back(frame);JS_FreeValue(ctx,f);}JS_FreeValue(ctx,frames);
			if(composition&&!liveshell_layers::validCompositionLayer(layer)){
				JS_FreeValue(ctx,l);JS_FreeValue(ctx,ls);JS_FreeValue(ctx,s);
				error="Composition source requires a planar layer without source frames";return finish(false);
			}
			JSValue visible=JS_GetPropertyStr(ctx,l,"visible");layer.visible=JS_IsUndefined(visible)||JS_ToBool(ctx,visible)>0;JS_FreeValue(ctx,visible);
			JSValue fx=JS_GetPropertyStr(ctx,l,"effects");int m=asint(propnum(ctx,fx,"length"));
			if(m<0||m>maxLayerEffects){JS_FreeValue(ctx,fx);JS_FreeValue(ctx,l);JS_FreeValue(ctx,ls);JS_FreeValue(ctx,s);error="Scene effect limit";return finish(false);}
			if(m&&layer.font>=0&&version<textEffectsManifestVersion){
				JS_FreeValue(ctx,fx);JS_FreeValue(ctx,l);JS_FreeValue(ctx,ls);JS_FreeValue(ctx,s);
				error="Text layer effects require wallpaper version 110";return finish(false);
			}
			for(int j=0;j<m;++j){
				JSValue e=JS_GetPropertyUint32(ctx,fx,j);liveshell_layers::Effect effect;
				effect.type=propstr(ctx,e,"type");
				if(!readArtworkProvider(ctx,e,int(version),effect.mediaArtwork)||
				   (liveshell_scene_artwork::isProvider(effect.mediaArtwork)&&effect.type!="textureblend")){
					JS_FreeValue(ctx,e);JS_FreeValue(ctx,fx);JS_FreeValue(ctx,l);JS_FreeValue(ctx,ls);JS_FreeValue(ctx,s);
					error="Media artwork effect requires schema 112 and Texture Blend";return finish(false);
				}
				scene_uses_artwork|=liveshell_scene_artwork::isProvider(effect.mediaArtwork);
				JSValue perspectiveAmount=JS_GetPropertyStr(ctx,e,"perspectiveAmount");
				const bool hasPerspectiveAmount=!JS_IsUndefined(perspectiveAmount);
				const bool validPerspectiveAmount=!hasPerspectiveAmount||
					(effect.type=="waterwaves"&&version>=waterwavesPerspectiveAmountManifestVersion&&JS_IsNumber(perspectiveAmount));
				if(hasPerspectiveAmount&&validPerspectiveAmount)
					effect.water.perspectiveAmount=numeric(ctx,perspectiveAmount,std::numeric_limits<double>::quiet_NaN());
				JS_FreeValue(ctx,perspectiveAmount);
				if(!validPerspectiveAmount){
					JS_FreeValue(ctx,e);JS_FreeValue(ctx,fx);JS_FreeValue(ctx,l);JS_FreeValue(ctx,ls);JS_FreeValue(ctx,s);
					error="Waterwaves perspectiveAmount requires a numeric value and wallpaper version 109";return finish(false);
				}
				if(effect.type=="sourceshader"||effect.type=="shadergraph"){
					const bool graph=effect.type=="shadergraph";
					if(version<(graph?33:32)||layer.emitter||
					   !sourceShaderEffect(ctx,e,graph?scene_shader_graphs.size():scene_programs.size(),effect)||
					   (!graph&&scene_programs[effect.shaderProgram].inputs)||
					   (layer.puppet>=0&&(graph||!scene_programs[effect.shaderProgram].puppetLocal))){
						JS_FreeValue(ctx,e);JS_FreeValue(ctx,fx);JS_FreeValue(ctx,l);JS_FreeValue(ctx,ls);JS_FreeValue(ctx,s);
						error=graph?"Source shader graphs require wallpaper version 33, a planar layer and a valid graph index":
							"Source shaders require a valid standalone program for the layer geometry";
						return finish(false);
					}
					if(!graph&&scene_programs[effect.shaderProgram].layerInputA&&
					   (!composition||!std::all_of(layer.effects.begin(),layer.effects.end(),[](const auto& prior){
						   return prior.type=="localcontrast"||prior.type=="waterwaves";
					   }))){
						JS_FreeValue(ctx,e);JS_FreeValue(ctx,fx);JS_FreeValue(ctx,l);JS_FreeValue(ctx,ls);JS_FreeValue(ctx,s);
						error="Layer input _a requires a composition layer and can appear once after only Local Contrast or Water Waves";
						return finish(false);
					}
					if(layer.copyBackground&&graph&&version<mixedSceneCaptureManifestVersion){
						const auto& passes=scene_shader_graphs[effect.shaderProgram].passes;
						if(std::any_of(passes.begin(),passes.end(),[](const auto& pass){
						    return std::find(pass.inputs.begin(),pass.inputs.end(),liveshell_source_shader::sceneInput)!=pass.inputs.end();})){
							JS_FreeValue(ctx,e);JS_FreeValue(ctx,fx);JS_FreeValue(ctx,l);JS_FreeValue(ctx,ls);JS_FreeValue(ctx,s);
							error="Copy Background cannot share a layer with explicit scene capture";return finish(false);
						}
					}
					if(graph&&liveshell_source_shader::has_history(scene_shader_graphs[effect.shaderProgram]))
						effect.historyKey=i*maxLayerEffects+j+1;
					layer.effects.push_back(effect);JS_FreeValue(ctx,e);continue;
				}
				if(effect.type=="foliagesway"){
					if(version<17||!foliageParameters(ctx,e,effect,version>=maskedFoliageManifestVersion)||
					   size_t(effect.foliageNoise)>=raw_assets.size()||raw_assets[size_t(effect.foliageNoise)].color||
					   (effect.mask>=0&&(size_t(effect.mask)>=raw_assets.size()||raw_assets[size_t(effect.mask)].color))){
						JS_FreeValue(ctx,e);JS_FreeValue(ctx,fx);JS_FreeValue(ctx,l);JS_FreeValue(ctx,ls);JS_FreeValue(ctx,s);
						error="Foliage sway requires static UV controls and data assets (schema 17, or schema 133 with a mask)";
						return finish(false);
					}
					layer.effects.push_back(effect);JS_FreeValue(ctx,e);continue;
				}
				if(effect.type=="shine"||effect.type=="godrays"){
					const auto dataAsset=[&](int index){
						return index==-1||(index>=0&&size_t(index)<raw_assets.size()&&!raw_assets[size_t(index)].color);
					};
					const bool godRays=effect.type=="godrays";
					if(version<(godRays?30:18)||layer.puppet>=0||!shineParameters(ctx,e,effect)||
					   !dataAsset(effect.shineNoise)||!dataAsset(effect.shineMask)){
						JS_FreeValue(ctx,e);JS_FreeValue(ctx,fx);JS_FreeValue(ctx,l);JS_FreeValue(ctx,ls);JS_FreeValue(ctx,s);
						error=godRays?"God Rays requires wallpaper version 30, a planar image layer, static controls and optional noise and mask data assets":
							"Shine requires wallpaper version 18, a planar image layer, static controls and optional noise and mask data assets";
						return finish(false);
					}
					layer.effects.push_back(effect);JS_FreeValue(ctx,e);continue;
				}
				if(effect.type=="waterflow"||effect.type=="waterripple"){
					const auto dataTexture=[&](int index){
						return index>=0&&size_t(index)<raw_assets.size()&&!raw_assets[size_t(index)].color;
					};
					const bool flow=effect.type=="waterflow";
					const bool valid=flow?
						version>=26&&waterflowParameters(ctx,e,effect)&&dataTexture(effect.timeOffset):
						version>=(layer.puppet>=0?puppetWaterRippleManifestVersion:27)&&
							waterrippleParameters(ctx,e,effect)&&(effect.mask==-1||dataTexture(effect.mask));
					if(!valid||!dataTexture(effect.flow)){
						JS_FreeValue(ctx,e);JS_FreeValue(ctx,fx);JS_FreeValue(ctx,l);JS_FreeValue(ctx,ls);JS_FreeValue(ctx,s);
						error=flow?"Water Flow requires schema 26, supported controls and two data textures":
							layer.puppet>=0?"Puppet Water Ripple requires schema 161, supported controls and data textures":
								"Water Ripple requires schema 27, supported controls and data textures";
						return finish(false);
					}
					layer.effects.push_back(effect);JS_FreeValue(ctx,e);continue;
				}
				if(effect.type=="textureblend"){
					if(version<29||!textureBlendParameters(ctx,e,effect)||
					   size_t(effect.flow)>=raw_assets.size()||!raw_assets[size_t(effect.flow)].color){
						JS_FreeValue(ctx,e);JS_FreeValue(ctx,fx);JS_FreeValue(ctx,l);JS_FreeValue(ctx,ls);JS_FreeValue(ctx,s);
						error="Texture Blend requires schema 29, valid blend controls and a color texture";
						return finish(false);
					}
					layer.effects.push_back(effect);JS_FreeValue(ctx,e);continue;
				}
				if(effect.type=="tint"){
					if(version<28||!tintParameters(ctx,e,effect)||
					   (effect.mask>=0&&(size_t(effect.mask)>=raw_assets.size()||raw_assets[size_t(effect.mask)].color))){
						JS_FreeValue(ctx,e);JS_FreeValue(ctx,fx);JS_FreeValue(ctx,l);JS_FreeValue(ctx,ls);JS_FreeValue(ctx,s);
						error="Tint requires schema 28, valid blend controls and an optional data mask";
						return finish(false);
					}
					layer.effects.push_back(effect);JS_FreeValue(ctx,e);continue;
				}
				if(effect.type=="gradientcolor"){
					if(version<20||!gradientParameters(ctx,e,effect,version)||
					   (effect.gradientMask>=0&&(size_t(effect.gradientMask)>=raw_assets.size()||
					                            raw_assets[size_t(effect.gradientMask)].color))){
						JS_FreeValue(ctx,e);JS_FreeValue(ctx,fx);JS_FreeValue(ctx,l);JS_FreeValue(ctx,ls);JS_FreeValue(ctx,s);
						error="Invalid Gradient Color controls. Gradient Color requires schema 20, blendMode requires 21, and boolean visibility requires 23";
						return finish(false);
					}
					layer.effects.push_back(effect);JS_FreeValue(ctx,e);continue;
				}
				if(effect.type=="blur"){
					if(version<31||layer.puppet>=0||!quarterBlurParameters(ctx,e,effect)||
					   (effect.mask>=0&&(size_t(effect.mask)>=raw_assets.size()||raw_assets[size_t(effect.mask)].color))){
						JS_FreeValue(ctx,e);JS_FreeValue(ctx,fx);JS_FreeValue(ctx,l);JS_FreeValue(ctx,ls);JS_FreeValue(ctx,s);
						error="Blur requires schema 31, a planar layer, valid controls and an optional data mask";
						return finish(false);
					}
					layer.effects.push_back(effect);JS_FreeValue(ctx,e);continue;
				}
				if(effect.type=="blurprecise"||effect.type=="localcontrast"){
					const bool contrast=effect.type=="localcontrast";
					if(version<(contrast?16:14)||!filterParameters(ctx,e,effect,int(version))){
						JS_FreeValue(ctx,e);JS_FreeValue(ctx,fx);JS_FreeValue(ctx,l);JS_FreeValue(ctx,ls);JS_FreeValue(ctx,s);
						error=contrast?"Local contrast requires wallpaper version 16, numeric strength in [0.01,5] and two scales in [0.01,2]":
							version<14?"Parameterized precise blur requires wallpaper version 14":"Precise blur requires a 3/7/13 kernel and two scales in [0.01,2]. Alpha preservation requires schema 108 and preserveAlpha:true";
						return finish(false);
					}
					layer.effects.push_back(effect);JS_FreeValue(ctx,e);continue;
				}
				if(effect.type=="blurprecise3"){
					JSPropertyEnum* keys=nullptr;uint32_t count=0;
					JSValue type=JS_GetPropertyStr(ctx,e,"type");
					bool exact=version>=10&&JS_IsObject(e)&&JS_IsString(type);JS_FreeValue(ctx,type);
					if(exact){
						exact=JS_GetOwnPropertyNames(ctx,&keys,&count,e,JS_GPN_STRING_MASK|JS_GPN_SYMBOL_MASK)==0&&count==1;
						if(exact){const char* key=JS_AtomToCString(ctx,keys[0].atom);exact=key&&strcmp(key,"type")==0;JS_FreeCString(ctx,key);}
					}
					if(keys)JS_FreePropertyEnum(ctx,keys,count);
					if(!exact){JS_FreeValue(ctx,e);JS_FreeValue(ctx,fx);JS_FreeValue(ctx,l);JS_FreeValue(ctx,ls);JS_FreeValue(ctx,s);error=version<10?"Blurprecise3 effects require wallpaper version 10":"Blurprecise3 accepts only its type field";return finish(false);}
					layer.effects.push_back(effect);JS_FreeValue(ctx,e);continue;
				}
				effect.speed=propnum(ctx,e,"speed",1);effect.phase=propnum(ctx,e,"phase");effect.amount=propnum(ctx,e,"amount",1);effect.power=propnum(ctx,e,"power",1);effect.ratio=propnum(ctx,e,"ratio",1);effect.masksize=propnum(ctx,e,"masksize",1);effect.feather=propnum(ctx,e,"feather",.002);effect.axis=propnum(ctx,e,"axis");
				if(effect.type=="opacity"&&version<6){JS_FreeValue(ctx,e);JS_FreeValue(ctx,fx);JS_FreeValue(ctx,l);JS_FreeValue(ctx,ls);JS_FreeValue(ctx,s);error="Opacity effects require wallpaper version 6";return finish(false);}
				if(effect.type=="waterwaves"&&version<7){JS_FreeValue(ctx,e);JS_FreeValue(ctx,fx);JS_FreeValue(ctx,l);JS_FreeValue(ctx,ls);JS_FreeValue(ctx,s);error="Waterwaves effects require wallpaper version 7";return finish(false);}
				if(effect.type=="shake"&&version<8){JS_FreeValue(ctx,e);JS_FreeValue(ctx,fx);JS_FreeValue(ctx,l);JS_FreeValue(ctx,ls);JS_FreeValue(ctx,s);error="Shake effects require wallpaper version 8";return finish(false);}
				if(version>=6){
					effect.alpha=checkedpropnum(ctx,e,"alpha",1);effect.mask=checkedindexprop(ctx,e,"mask");effect.maskAnimationRate=checkedpropnum(ctx,e,"maskAnimationRate",1);
					if(!effectFrames(ctx,e,"maskFrames",effect.maskFrames)){JS_FreeValue(ctx,e);JS_FreeValue(ctx,fx);JS_FreeValue(ctx,l);JS_FreeValue(ctx,ls);JS_FreeValue(ctx,s);error="Effect mask sequence limit";return finish(false);}
				}
				if(version>=7){
					effect.timeOffset=checkedindexprop(ctx,e,"timeOffset");effect.timeOffsetAnimationRate=checkedpropnum(ctx,e,"timeOffsetAnimationRate",1);
					if(!effectFrames(ctx,e,"timeOffsetFrames",effect.timeOffsetFrames)||!effectVector2(ctx,e,"timeOffsetUvScale",effect.timeOffsetUvScale)||
					   (effect.type=="waterwaves"&&!waterParameters(ctx,e,effect.water))){JS_FreeValue(ctx,e);JS_FreeValue(ctx,fx);JS_FreeValue(ctx,l);JS_FreeValue(ctx,ls);JS_FreeValue(ctx,s);error="Invalid waterwaves properties or phase sequence";return finish(false);}
				}
				if(version>=8){
					effect.flow=checkedindexprop(ctx,e,"flow");effect.flowAnimationRate=checkedpropnum(ctx,e,"flowAnimationRate",1);
					if(!effectFrames(ctx,e,"flowFrames",effect.flowFrames)||!effectVector2(ctx,e,"flowUvScale",effect.flowUvScale)||!effectVector2(ctx,e,"maskUvScale",effect.maskUvScale)||
					   (effect.type=="shake"&&!shakeParameters(ctx,e,effect.shake))){JS_FreeValue(ctx,e);JS_FreeValue(ctx,fx);JS_FreeValue(ctx,l);JS_FreeValue(ctx,ls);JS_FreeValue(ctx,s);error="Invalid shake properties or flow sequence";return finish(false);}
				}
				vectorprop(ctx,e,"center",effect.center);
				if(effect.type!="shake")vectorprop(ctx,e,"bounds",effect.bounds);
				vectorprop(ctx,e,"tintlow",effect.tintlow);vectorprop(ctx,e,"tinthigh",effect.tinthigh);layer.effects.push_back(effect);JS_FreeValue(ctx,e);
			}JS_FreeValue(ctx,fx);
			JSValue skew=JS_GetPropertyStr(ctx,l,"vertexSkew");
			const bool hasSkew=!JS_IsUndefined(skew);
			JS_FreeValue(ctx,skew);
			if(hasSkew&&layer.copyBackground&&version<skewCopyBackgroundManifestVersion){
				JS_FreeValue(ctx,l);JS_FreeValue(ctx,ls);JS_FreeValue(ctx,s);
				error="Vertex Skew with Copy Background requires schema 158";return finish(false);
			}
			if(hasSkew&&(version<liveshell_content::vertexSkewManifestVersion||
			   !sourceShaderNumbers(ctx,l,"vertexSkew",layer.vertexSkew.emplace(),4)||
			   !liveshell_layers::validVertexSkew(layer)||std::size_t(layer.asset)>=raw_assets.size()||
			   !raw_assets[layer.asset].color)){
				JS_FreeValue(ctx,l);JS_FreeValue(ctx,ls);JS_FreeValue(ctx,s);
				error="Vertex Skew requires schema 84 and an ordinary planar image";return finish(false);
			}
			if(!readScriptEffectSlots(ctx,l,version,layer)){
				JS_FreeValue(ctx,l);JS_FreeValue(ctx,ls);JS_FreeValue(ctx,s);
				error="Invalid SceneScript effect slots";return finish(false);
			}
			if(layer.copyBackground&&!liveshell_layers::validCopyBackgroundLayer(layer)){
				JS_FreeValue(ctx,l);JS_FreeValue(ctx,ls);JS_FreeValue(ctx,s);
				error="Copy Background requires a supported raster or text effect layer";return finish(false);
			}
			if((layer.shaderCapture>=0||layer.captureWhenHidden)&&!liveshell_layers::validShaderCaptureLayer(layer)){
				JS_FreeValue(ctx,l);JS_FreeValue(ctx,ls);JS_FreeValue(ctx,s);
				error="Shader capture requires a composition or a planar Copy Background image";return finish(false);
			}
			if(layer.copyBackground&&version<mixedSceneCaptureManifestVersion&&
			   std::any_of(layer.effects.begin(),layer.effects.end(),[](const auto& effect){return effect.shineCopyBackground;})){
				JS_FreeValue(ctx,l);JS_FreeValue(ctx,ls);JS_FreeValue(ctx,s);
				error="Copy Background cannot share a layer with explicit scene capture";return finish(false);
			}
			if(!readArtworkProvider(ctx,l,int(version),layer.mediaArtwork)||
			   (liveshell_scene_artwork::isProvider(layer.mediaArtwork)&&
			    (layer.asset<0||size_t(layer.asset)>=raw_assets.size()||!raw_assets[layer.asset].color||
			     particleAtlasAssets[layer.asset]||layer.font>=0||layer.puppet>=0||layer.emitter||
			     layer.vertexSkew||!layer.frames.empty()))){
				JS_FreeValue(ctx,l);JS_FreeValue(ctx,ls);JS_FreeValue(ctx,s);
				error="Media artwork layer requires schema 112 and a saved static image";return finish(false);
			}
			scene_uses_artwork|=liveshell_scene_artwork::isProvider(layer.mediaArtwork);
			if(solid&&!liveshell_layers::validSolidLayer(layer)){
				JS_FreeValue(ctx,l);JS_FreeValue(ctx,ls);JS_FreeValue(ctx,s);
				error="Invalid solid source dimensions or layer configuration";return finish(false);
			}
			if(!scene_videos.empty()){
				const auto streamedAtlas=[&](const auto& atlas){
					return atlas&&std::any_of(atlas->frames.begin(),atlas->frames.end(),videoSlot);
				};
				const bool typedImage=videoFrames(layer.frames)||streamedAtlas(layer.particleAtlas)||
				    std::any_of(layer.particleChildren.begin(),layer.particleChildren.end(),[&](const auto& child){
					return videoSlot(child.asset)||streamedAtlas(child.atlas);
				    })||
				    std::any_of(layer.effects.begin(),layer.effects.end(),[&](const auto& e){
					return videoSlot(e.mask)||videoSlot(e.flow)||videoSlot(e.timeOffset)||videoSlot(e.foliageNoise)||
					    videoSlot(e.shineNoise)||videoSlot(e.shineMask)||videoSlot(e.gradientMask)||
					    videoFrames(e.maskFrames)||videoFrames(e.flowFrames)||videoFrames(e.timeOffsetFrames);
				    });
				if(typedImage||(videoSlot(layer.asset)&&(layer.emitter||layer.font>=0||layer.puppet>=0||
				   !layer.frames.empty()||liveshell_scene_artwork::isProvider(layer.mediaArtwork)))){
					JS_FreeValue(ctx,l);JS_FreeValue(ctx,ls);JS_FreeValue(ctx,s);
					error="Scene video texture requires an ordinary color layer";return finish(false);
				}
			}
			scene.layers.push_back(layer);JS_FreeValue(ctx,l);
		}JS_FreeValue(ctx,ls);
		if(scene_uses_artwork&&assets.size()>1022){JS_FreeValue(ctx,s);error="Scene artwork needs room for two assets";return finish(false);}
		if(version>=15){
			std::size_t expandedCapacity=0;
			bool hasEmitters=false;
			if(!liveshell_layers::particle_admission(scene,expandedCapacity,hasEmitters,error)){JS_FreeValue(ctx,s);return finish(false);}
		}
		JSValue scripting=JS_GetPropertyStr(ctx,s,"scripting");const bool scripted=JS_IsObject(scripting);JS_FreeValue(ctx,scripting);
		if(cameraShakeBound&&!scripted){JS_FreeValue(ctx,s);error="Camera shake user binding requires scene user properties";return finish(false);}
		if(version>=3&&(version<5||scripted)){
			if(!storage_path.empty()){
				if(previous&&previous->storage_active&&previous->storage_path==storage_path){
					storage_snapshot=previous->storage_snapshot;
					storage_saved=previous->storage_saved;
					storage_note=previous->storage_note;
				}else if(liveshell_scene_storage::read(storage_path,storage_snapshot)){
					storage_saved=storage_snapshot;
				}else storage_note="SceneScript local storage could not be read";
			}
			bool resetStorage=false;
			scripts=std::make_unique<liveshell_scripts::SceneRuntime>(ctx,scene,scene_programs,scene_shader_graphs);
			if(!scripts->load(s,int(version),storage_snapshot,resetStorage,initialThumbnail)){
				JS_FreeValue(ctx,s);
				return finish(exception(error,"scene scripts"));
			}
			if(resetStorage){
				storage_snapshot.clear();
				storage_note="Invalid SceneScript local storage was ignored";
			}
		}
		JS_FreeValue(ctx,s);
		if(scene_data){
			liveshell_layers::PreparedScene prepared;
			if(!liveshell_layers::prepare(prepared,scene,scene_assets,320,180,0,error,liveshell_layers::PrepareTarget::Gpu,nullptr,&particle_playback))return finish(false);
		}else{
			if(version>=videoShaderSamplerManifestVersion&&!scene_videos.empty()){
				// The CPU renderer bypasses source shaders. Keep videos used as
				// layer rasters without decoding clips that only feed a shader.
				scene_videos.erase(std::remove_if(scene_videos.begin(),scene_videos.end(),[&](const SceneVideo& clip){
					return std::none_of(scene.layers.begin(),scene.layers.end(),[&](const auto& layer){
						return layer.asset>=0&&std::size_t(layer.asset)==clip.asset;
					});
				}),scene_videos.end());
				if(scene_videos.empty())scene_video_file.reset();
			}
			std::vector<const Canvas*>images;for(auto a:assets)images.push_back(&handle(ctx,a)->canvas);
			std::vector<std::size_t> changed;
			if(!updateSceneTextures(0,changed,error)||
			   !liveshell_layers::render(output,scene,images,0,error,&particle_playback))return finish(false);
		}
	}else{error="Unsupported wallpaper type";return finish(false);}return finish(true);
}
bool Engine::Impl::drawWebBackground(Canvas& target,Color color,std::string& error){
	target.state=State{};
	target.state.blend=Blend::Copy;
	if(fill(target,{0,0,double(target.width),double(target.height)},Paint(color)))return true;
	error="Canvas backend background failed";
	return false;
}
bool Engine::Impl::drawCachedWebBackdrop(Canvas& target,Canvas& source,const Backend::ImageDraw& rect,Color bodyColor){
	if(!sync(source))return false;
	auto& cache=web_backdrop;
	auto& formatted=cache.formatted;
	const double width=target.width,height=target.height,opacity=target.state.globalAlpha;
	const std::array<uint8_t,4> matte{bodyColor.r,bodyColor.g,bodyColor.b,bodyColor.a};
	const bool resize=formatted.width!=target.width||formatted.height!=target.height;
	// Asset handles can be mutated by a script, including GPU draws through Canvas2D.
	if(resize||cache.source_width!=source.width||cache.source_height!=source.height||
	   cache.rect!=rect||cache.matte!=matte||cache.opacity!=opacity||cache.source_pixels!=source.pixels){
		if(!cache.source_pixels.empty())forget(formatted);
		if(resize&&!formatted.resize(target.width,target.height))return false;
		formatted.state=State{};
		formatted.state.blend=Blend::Copy;
		formatted.fillRect(0,0,width,height,Paint(bodyColor));
		formatted.state.blend=Blend::SourceOver;
		formatted.state.globalAlpha=opacity;
		formatted.drawImage(source,rect[0],rect[1],rect[2],rect[3],rect[4],rect[5],rect[6],rect[7],true);
		// Canvas can quantize alpha to zero while retaining RGB. GPU Copy clears it.
		cache.has_rgb_at_zero_alpha=false;
		if(bodyColor.a==0)for(size_t i=0;i<formatted.pixels.size();i+=4){
			const auto* p=formatted.pixels.data()+i;
			if(!p[3]&&(p[0]||p[1]||p[2])){cache.has_rgb_at_zero_alpha=true;break;}
		}
		cache.source_pixels=source.pixels;
		cache.source_width=source.width;
		cache.source_height=source.height;
		cache.rect=rect;
		cache.matte=matte;
		cache.opacity=opacity;
	}
	target.state=State{};
	target.state.blend=Blend::Copy;
	if(!cache.has_rgb_at_zero_alpha){
		const auto result=web_canvas->draw(target,formatted,{0,0,width,height,0,0,width,height},false);
		if(result==Backend::Result::Drawn)return true;
		if(result==Backend::Result::Failed)return false;
	}
	if(!cpuWrite(target))return false;
	target.pixels=formatted.pixels;
	return true;
}
bool Engine::Impl::drawWebBackdrop(Canvas& target,JSValueConst row,std::string& error,const Color* bodyColor){
	JSValue asset=JS_GetPropertyUint32(ctx,row,3),fitValue=JS_GetPropertyUint32(ctx,row,6);
	auto* source=handle(ctx,asset);
	const auto fitName=string(ctx,fitValue);
	JS_FreeValue(ctx,fitValue);
	const double nwidth=indexnum(ctx,row,4),nheight=indexnum(ctx,row,5);
	const bool validFit=fitName=="cover"||fitName=="contain"||fitName=="stretch";
	const bool validSize=nwidth>=1&&nheight>=1&&nwidth<=16384&&nheight<=16384&&
		nwidth==std::floor(nwidth)&&nheight==std::floor(nheight);
	if(!source){JS_FreeValue(ctx,asset);return webException(error,"web background image");}
	if(!validFit||!validSize||source->canvas.width<1||source->canvas.height<1){
		JS_FreeValue(ctx,asset);error="Invalid web background image";return false;
	}
	using liveshell_web::BackgroundFit;
	const auto fit=fitName=="cover"?BackgroundFit::Cover:fitName=="contain"?BackgroundFit::Contain:BackgroundFit::Stretch;
	const auto rect=liveshell_web::backgroundImageDraw(source->canvas.width,source->canvas.height,
		static_cast<int>(nwidth),static_cast<int>(nheight),target.width,target.height,fit);
	constexpr size_t maxSnapshotBytes=512u<<10;
	bool drawn;
	if(bodyColor&&web_canvas&&source->canvas.pixels.size()<=maxSnapshotBytes){
		drawn=drawCachedWebBackdrop(target,source->canvas,rect,*bodyColor);
	}else{
		const double opacity=target.state.globalAlpha;
		drawn=!bodyColor||drawWebBackground(target,*bodyColor,error);
		target.state.globalAlpha=opacity;
		target.state.blend=Blend::SourceOver;
		if(drawn)drawn=image(target,source->canvas,rect,true);
	}
	JS_FreeValue(ctx,asset);
	return drawn;
}
static bool webCssImageClip(JSContext* ctx,JSValueConst value,std::array<PathPoint,64>& points,size_t& count){
	if(JS_IsUndefined(value)||JS_IsNull(value))return true;
	if(JS_IsArray(ctx,value)!=1)return false;
	const double length=propnum(ctx,value,"length",-1);
	if(length<6||length>points.size()*2||std::fmod(length,2)!=0)return false;
	count=static_cast<size_t>(length)/2;
	for(size_t i=0;i<count;++i){
		if(!webNumberFields(ctx,value,points[i],static_cast<uint32_t>(i*2))||
		   std::abs(points[i][0])>65536||std::abs(points[i][1])>65536)return false;
	}
	// For a convex polygon, every edge has the same winding relative to every vertex.
	int winding=0;
	for(size_t i=0;i<count;++i){
		const auto& start=points[i];
		const auto& end=points[(i+1)%count];
		const double dx=end[0]-start[0],dy=end[1]-start[1];
		for(size_t j=0;j<count;++j){
			const double x=points[j][0]-start[0],y=points[j][1]-start[1];
			const double cross=dx*y-dy*x;
			const double tolerance=1e-9+1e-12*(std::abs(dx*y)+std::abs(dy*x));
			if(std::abs(cross)<=tolerance)continue;
			const int side=cross>0?1:-1;
			if(winding&&side!=winding)return false;
			winding=side;
		}
	}
	return winding!=0;
}
template<class Draw>
bool Engine::Impl::withWebPlacement(Canvas& target,JSValueConst row,unsigned first,std::string& error,Draw&& draw){
	JSValue matrix=JS_GetPropertyUint32(ctx,row,first),clip=JS_GetPropertyUint32(ctx,row,first+1);
	auto transform=target.state.transform;
	std::array<PathPoint,64> points{};
	size_t pointCount=0;
	const bool hasMatrix=!JS_IsUndefined(matrix)&&!JS_IsNull(matrix);
	const bool valid=(!hasMatrix||
		 (webNumberRow(ctx,matrix,transform)&&std::all_of(transform.begin(),transform.end(),
		  [](double n){return std::abs(n)<=65536;})&&
		  std::abs(transform[0]*transform[3]-transform[1]*transform[2])>=1e-18))&&
		webCssImageClip(ctx,clip,points,pointCount);
	JS_FreeValue(ctx,matrix);
	JS_FreeValue(ctx,clip);
	if(!valid){
		if(JS_HasException(ctx))return webException(error,"Web media placement");
		error="Invalid Web media placement";
		return false;
	}
	if(!hasMatrix&&!pointCount)return draw();
	const auto savedTransform=target.state.transform;
	auto savedClip=target.state.clip;
	bool drawn=true;
	try {
		if(pointCount){
			if(!clip_budget)clip_budget=std::make_shared<ClipBudget>();
			const std::vector<PathSubpath> path{{{points.begin(),points.begin()+pointCount},true}};
			drawn=clipPath(target,path,PathFillRule::Nonzero,clip_budget);
			if(!drawn)error="Web media clip work or memory limit";
		}
		target.state.transform=transform;
		if(drawn)drawn=draw();
	}catch(const std::bad_alloc&){
		drawn=false;
		error="Web media allocation limit";
	}
	target.state.transform=savedTransform;
	target.state.clip=std::move(savedClip);
	return drawn;
}
bool Engine::Impl::drawPlacedWebImage(Canvas& target,Canvas& source,const Backend::ImageDraw& rect,
		bool smoothing,JSValueConst row,unsigned first,std::string& error){
	return withWebPlacement(target,row,first,error,[&]{return image(target,source,rect,smoothing);});
}
bool Engine::Impl::drawWebCssImage(Canvas& target,JSValueConst row,std::string& error){
	JSValue asset=JS_GetPropertyUint32(ctx,row,3),geometry=JS_GetPropertyUint32(ctx,row,4);
	auto* source=static_cast<Handle*>(JS_GetOpaque(asset,canvas_class));
	Backend::ImageDraw rect{};
	const double opacity=target.state.globalAlpha;
	const bool valid=source&&(source->imageAsset||source->decodedBitmap)&&source->canvas.valid()&&
		opacity>=0&&opacity<=1&&target.state.blend==Blend::SourceOver&&webNumberRow(ctx,geometry,rect)&&
		rect[0]>=0&&rect[1]>=0&&rect[0]<source->canvas.width&&rect[1]<source->canvas.height&&
		rect[2]>0&&rect[3]>0&&rect[0]+rect[2]<=source->canvas.width+1e-6&&
		rect[1]+rect[3]<=source->canvas.height+1e-6&&std::abs(rect[4])<=65536&&std::abs(rect[5])<=65536&&
		rect[6]>0&&rect[6]<=65536&&rect[7]>0&&rect[7]<=65536;
	JS_FreeValue(ctx,geometry);
	const bool drawn=valid&&(opacity==0||drawPlacedWebImage(target,source->canvas,rect,true,row,5,error));
	JS_FreeValue(ctx,asset);
	if(!valid){
		if(JS_HasException(ctx))return webException(error,"CSS background image");
		error="Invalid CSS background image";
	}
	return drawn;
}
bool Engine::Impl::drawWebCssGradient(Canvas& target,JSValueConst row,std::string& error){
	JSValue data=JS_GetPropertyUint32(ctx,row,3),geometry=JS_GetPropertyUint32(ctx,row,4);
	JSValue line=JS_GetPropertyUint32(ctx,data,0),stops=JS_GetPropertyUint32(ctx,data,1);
	std::array<double,4> coordinates{};
	std::array<double,6> radial{};
	std::array<double,3> conic{};
	Backend::Rect rect{};
	const auto withinBounds=[](double v){return std::abs(v)<=65536;};
	const double opacity=target.state.globalAlpha;
	const bool isConic=webNumberRow(ctx,line,conic);
	const bool isRadial=!isConic&&webNumberRow(ctx,line,radial);
	const bool validLine=isConic?std::all_of(conic.begin(),conic.end(),withinBounds):
		isRadial?std::all_of(radial.begin(),radial.end(),withinBounds)&&radial[2]>=0&&radial[5]>radial[2]:
		webNumberRow(ctx,line,coordinates)&&std::all_of(coordinates.begin(),coordinates.end(),withinBounds);
	bool valid=target.state.blend==Blend::SourceOver&&opacity>=0&&opacity<=1&&
		validLine&&
		webNumberRow(ctx,geometry,rect)&&std::all_of(rect.begin(),rect.end(),withinBounds)&&rect[2]>0&&rect[3]>0;
	const auto [x0,y0,x1,y1]=coordinates;
	auto paint=isConic?Paint::conic(conic[2],conic[0],conic[1]):
		isRadial?Paint::radial(radial[0],radial[1],radial[2],radial[3],radial[4],radial[5]):Paint::linear(x0,y0,x1,y1);
	paint.conicPremultiplied=isConic;
	const int count=asint(propnum(ctx,stops,"length",-1));
	valid=valid&&JS_IsArray(ctx,stops)&&count>=2&&count<=16;
	for(int index=0;valid&&index<count;++index){
		JSValue stop=JS_GetPropertyUint32(ctx,stops,index);
		std::array<double,5> values{};
		valid=webNumberRow(ctx,stop,values)&&std::all_of(values.begin()+1,values.end(),rgbByte);
		JS_FreeValue(ctx,stop);
		if(valid){
			const auto [offset,r,g,b,a]=values;
			valid=paint.addColorStop(offset,{uint8_t(r),uint8_t(g),uint8_t(b),uint8_t(a)});
		}
	}
	JS_FreeValue(ctx,stops);
	JS_FreeValue(ctx,line);
	JS_FreeValue(ctx,geometry);
	JS_FreeValue(ctx,data);
	if(!valid){
		if(JS_HasException(ctx))return webException(error,"CSS background gradient");
		error="Invalid CSS background gradient";
		return false;
	}
	return opacity==0||withWebPlacement(target,row,5,error,[&]{return fill(target,rect,paint);});
}
bool Engine::Impl::filterWebMedia(Canvas& source,const std::array<double,3>& legacy,
		const liveshell_canvas_color_filter::Filter* ordered){
	auto& adjusted=web_video_filter;
	if(adjusted.width!=source.width||adjusted.height!=source.height){
		forget(adjusted);
		if(!adjusted.resize(source.width,source.height))return false;
	}
	// CSS hue rotation and saturation operate on straight sRGB texels.
	constexpr std::array<float,3> luma{.213f,.715f,.072f};
	liveshell_web::MediaColorFilter filter{{},float(legacy[1]),float(legacy[2]),ordered};
	if(!ordered){
		const float angle=float(legacy[0]*3.14159265358979323846/180.);
		const float cs=std::cos(angle),sn=std::sin(angle);
		constexpr float sine[3][3]={{-.213f,-.715f,.928f},{.143f,.140f,-.283f},{-.787f,.715f,.072f}};
		for(int y=0;y<3;++y)for(int x=0;x<3;++x)
			filter.hue[3*y+x]=luma[x]+cs*(float(x==y)-luma[x])+sn*sine[y][x];
	}
	if(web_canvas){
		const auto result=web_canvas->filterMediaColor(adjusted,source,filter);
		if(result==Backend::Result::Drawn)return true;
		if(result==Backend::Result::Failed||!sync(source))return false;
	}
	forget(adjusted);
	if(ordered){
		for(size_t i=0;i<source.pixels.size();i+=4){
			const auto* pixel=source.pixels.data()+i;
			const auto rgba=ordered->apply({pixel[0],pixel[1],pixel[2],pixel[3]});
			std::copy(rgba.begin(),rgba.end(),adjusted.pixels.data()+i);
		}
		return true;
	}
	for(size_t i=0;i<source.pixels.size();i+=4){
		const auto* p=source.pixels.data()+i;
		std::array<float,3> rgb{};
		for(int c=0;c<3;++c){
			const auto* matrix=filter.hue.data()+3*c;
			rgb[c]=std::clamp(matrix[0]*p[0]+matrix[1]*p[1]+matrix[2]*p[2],0.f,255.f);
		}
		const float grey=luma[0]*rgb[0]+luma[1]*rgb[1]+luma[2]*rgb[2];
		for(int c=0;c<3;++c)
			adjusted.pixels[i+c]=byte(std::clamp(grey+(rgb[c]-grey)*filter.saturation,0.f,255.f)*filter.brightness);
		adjusted.pixels[i+3]=p[3];
	}
	return true;
}

std::optional<bool> Engine::Impl::drawSpatialWebMedia(Canvas& target,Canvas& source,const Backend::ImageDraw& rect,
		const liveshell_canvas_color_filter::Filter& filter,JSValueConst row,std::string& error){
	// Rasterize object-fit in CSS pixel space. The padding keeps the halo
	// outside the image rectangle, ready for the element's transform and clip.
	const int radius=filter.spatialRadius();
	const int left=int(std::floor(rect[4]))-radius,top=int(std::floor(rect[5]))-radius;
	const int width=int(std::ceil(rect[4]+rect[6]))+radius-left;
	const int height=int(std::ceil(rect[5]+rect[7]))+radius-top;
	if(!Canvas::supportedExtent(width,height,Canvas::Extent::Web))return std::nullopt;
	const auto pixels=std::size_t(width)*height;
	if(!pixels||!Canvas::spatialScratchFits(pixels,filter.spatialScratchBuffers())||
	   filter.spatialPassWork()>spatialWork/pixels)return std::nullopt;
	auto& scratch=web_video_filter;
	const Backend::ImageDraw fitted{rect[0],rect[1],rect[2],rect[3],
	    rect[4]-left,rect[5]-top,rect[6],rect[7]};
	const Backend::ImageDraw placed{0,0,double(width),double(height),double(left),double(top),
	    double(width),double(height)};
	try{
		if(scratch.width!=width||scratch.height!=height){
			forget(scratch);
			if(!scratch.resize(width,height,Canvas::Extent::Web))return std::nullopt;
		}
		if(const double sigma=filter.singleBlur();web_canvas&&sigma>0){
			const auto result=web_canvas->filterMediaBlur(scratch,source,fitted,sigma);
			if(result==Backend::Result::Drawn){
				spatialWork-=pixels*filter.spatialPassWork();
				return drawPlacedWebImage(target,scratch,placed,true,row,9,error);
			}
			if(result==Backend::Result::Failed){error="Could not render Web media blur";return false;}
		}
		if(!sync(source)){error="Could not read Web media pixels";return false;}
		auto stages=std::make_shared<const liveshell_canvas_color_filter::Filter>(filter);
		forget(scratch);
		std::fill(scratch.pixels.begin(),scratch.pixels.end(),0);
		scratch.state=State{};
		scratch.state.colorFilter=std::move(stages);
		scratch.setSpatialWorkBudget(&spatialWork);
		scratch.drawImage(source,fitted[0],fitted[1],fitted[2],fitted[3],
		    fitted[4],fitted[5],fitted[6],fitted[7],true);
		scratch.state.colorFilter.reset();
	}catch(const std::bad_alloc&){
		scratch.state.colorFilter.reset();
		return std::nullopt;
	}
	return drawPlacedWebImage(target,scratch,placed,true,row,9,error);
}

bool Engine::Impl::drawWebMedia(Canvas& target,JSValueConst row,bool video,std::string& error){
	JSValue handleValue=JS_GetPropertyUint32(ctx,row,3),fitValue=JS_GetPropertyUint32(ctx,row,6);
	JSValue areaValue=JS_GetPropertyUint32(ctx,row,7),filterValue=JS_GetPropertyUint32(ctx,row,8);
	auto* source=handle(ctx,handleValue);
	const auto fitName=string(ctx,fitValue);
	const double naturalWidth=indexnum(ctx,row,4),naturalHeight=indexnum(ctx,row,5);
	std::array<double,4> area{};
	std::array<double,3> legacy{};
	liveshell_canvas_color_filter::Filter ordered;
	const bool hasLegacy=webNumberRow(ctx,filterValue,legacy);
	const bool validFilter=hasLegacy
		?legacy[1]>=0&&legacy[1]<=16&&legacy[2]>=0&&legacy[2]<=16
		:webMediaFilterList(ctx,filterValue,ordered);
	const bool valid=source&&(source->imageAsset||(video?source->videoFrame:source->decodedBitmap))&&source->canvas.valid()&&
		webNumberRow(ctx,areaValue,area)&&validFilter&&
		(fitName=="cover"||fitName=="contain"||fitName=="stretch")&&
		naturalWidth>=1&&naturalWidth<=16384&&naturalHeight>=1&&naturalHeight<=16384&&
		std::abs(area[0])<=65536&&std::abs(area[1])<=65536&&area[2]>=0&&area[2]<=65536&&area[3]>=0&&area[3]<=65536;
	JS_FreeValue(ctx,fitValue);JS_FreeValue(ctx,areaValue);JS_FreeValue(ctx,filterValue);
	if(!valid){JS_FreeValue(ctx,handleValue);error="Invalid Web media layer";return false;}
	if(area[2]==0||area[3]==0||target.state.globalAlpha==0){JS_FreeValue(ctx,handleValue);return true;}
	auto* frame=&source->canvas;
	using liveshell_web::BackgroundFit;
	const auto fit=fitName=="cover"?BackgroundFit::Cover:fitName=="contain"?BackgroundFit::Contain:BackgroundFit::Stretch;
	auto rect=liveshell_web::backgroundImageDraw(frame->width,frame->height,int(naturalWidth),int(naturalHeight),area[2],area[3],fit);
	rect[4]+=area[0];rect[5]+=area[1];
	if(ordered.spatialRadius()>0){
		const auto result=drawSpatialWebMedia(target,*frame,rect,ordered,row,error);
		if(result){JS_FreeValue(ctx,handleValue);return *result;}
	}
	if(hasLegacy)legacy[0]=std::remainder(legacy[0],360.);
	// Otherwise retain point stages when the spatial scratch or work limit is reached.
	if(ordered.pointActive()||(hasLegacy&&legacy!=std::array<double,3>{0,1,1})){
		if(!filterWebMedia(*frame,legacy,ordered.pointActive()?&ordered:nullptr)){
			JS_FreeValue(ctx,handleValue);error="Could not filter Web media pixels";return false;
		}
		frame=&web_video_filter;
	}
	const bool drawn=drawPlacedWebImage(target,*frame,rect,true,row,9,error);
	JS_FreeValue(ctx,handleValue);
	return drawn;
}
bool Engine::Impl::drawWebVideoOverlay(Canvas& target,JSValueConst row){
	JSValue data=JS_GetPropertyUint32(ctx,row,3);
	JSValue color=JS_GetPropertyUint32(ctx,data,4);
	WebRect area{};
	std::array<double,4> rgba{};
	const bool valid=JS_IsArray(ctx,data)&&webNumberFields(ctx,data,area)&&webNumberRow(ctx,color,rgba)&&
		std::all_of(rgba.begin(),rgba.end(),rgbByte)&&std::abs(area[0])<=65536&&std::abs(area[1])<=65536&&
		area[2]>=0&&area[2]<=65536&&area[3]>=0&&area[3]<=65536;
	JS_FreeValue(ctx,color);JS_FreeValue(ctx,data);
	return valid&&fill(target,area,Paint(Color{uint8_t(rgba[0]),uint8_t(rgba[1]),uint8_t(rgba[2]),uint8_t(rgba[3])}));
}
bool Engine::Impl::drawWebGroup(Canvas& target,JSValueConst row,int& remaining,std::string& error,bool imageGroup){
	const auto mode=target.state.blend;
	if(imageGroup?mode!=Blend::SourceOver:mode!=Blend::Screen&&mode!=Blend::Multiply){
		error="Invalid web group blend";
		return false;
	}
	auto& scratch=imageGroup?web_image_group:web_group;
	if(scratch.get()==&target){error="Nested web image group";return false;}
	if(!scratch)scratch=std::make_unique<Canvas>(target.width,target.height);
	auto& group=*scratch;
	const double width=target.width,height=target.height;
	group.state=State{};
	if(!fill(group,{0,0,width,height},Paint{},true))return false;
	JSValue children=JS_GetPropertyUint32(ctx,row,3);
	const bool drawn=drawWebLayers(group,children,remaining,error,nullptr);
	JS_FreeValue(ctx,children);
	return drawn&&image(target,group,{0,0,width,height,0,0,width,height});
}
Engine::Impl::WebMaskCache* Engine::Impl::findCssRaster(JSValueConst geometry){
	for(auto& entry:web_masks){
		if(entry.lastUse&&JS_VALUE_GET_PTR(entry.geometry)==JS_VALUE_GET_PTR(geometry)){
			entry.lastUse=++web_mask_use;
			return &entry;
		}
	}
	return nullptr;
}

Engine::Impl::WebMaskCache& Engine::Impl::replaceCssRaster(JSValueConst geometry,int width,int height){
	auto& entry=*std::min_element(web_masks.begin(),web_masks.end(),
		[](const auto& left,const auto& right){return left.lastUse<right.lastUse;});
	if(entry.lastUse)forget(entry.texture);
	entry.texture.resize(width,height);
	JS_FreeValue(ctx,entry.geometry);
	entry.geometry=JS_DupValue(ctx,geometry);
	entry.lastUse=++web_mask_use;
	return entry;
}

Engine::Impl::WebMaskCache* Engine::Impl::cacheCssMask(JSValueConst geometry){
	using namespace liveshell_css_shadow;
	if(!JS_IsArray(ctx,geometry)||propnum(ctx,geometry,"length",-1)!=4)return nullptr;
	if(auto* cached=findCssRaster(geometry))return cached;
	JSValue header=JS_GetPropertyUint32(ctx,geometry,0);
	std::array<double,7> fields{};
	const bool headerValid=webNumberRow(ctx,header,fields);
	JS_FreeValue(ctx,header);
	const auto [w,h,u,v,r,g,b]=fields;
	if(!headerValid||w<1||h<1||w>sizeLimit||h>sizeLimit||w!=std::floor(w)||h!=std::floor(h)||
	   std::abs(u)>sizeLimit*2||std::abs(v)>sizeLimit*2||!rgbByte(r)||!rgbByte(g)||!rgbByte(b))return nullptr;
	const auto readDisk=[&](uint32_t index,Disk& disk){
		JSValue row=JS_GetPropertyUint32(ctx,geometry,index);
		std::array<double,3> values{};
		const bool parsed=webNumberRow(ctx,row,values);
		JS_FreeValue(ctx,row);
		const auto [x,y,radius]=values;
		disk={x,y,radius};
		return parsed&&std::abs(x)<=sizeLimit*2&&std::abs(y)<=sizeLimit*2&&radius>0&&radius<=sizeLimit;
	};
	Disk clip{},hole{};
	if(!readDisk(1,clip)||!readDisk(2,hole))return nullptr;
	JSValue list=JS_GetPropertyUint32(ctx,geometry,3);
	const int count=asint(propnum(ctx,list,"length",-1));
	bool valid=JS_IsArray(ctx,list)&&count>0&&count<=pointLimit;
	std::vector<Dot> dots;
	if(valid)dots.reserve(count);
	for(int i=0;valid&&i<count;++i){
		JSValue row=JS_GetPropertyUint32(ctx,list,i);
		std::array<double,6> values{};
		const bool parsed=webNumberRow(ctx,row,values);
		JS_FreeValue(ctx,row);
		const auto [x,y,halfWidth,halfHeight,corner,alpha]=values;
		valid=parsed&&std::abs(x)<=8192&&std::abs(y)<=8192&&halfWidth>0&&halfHeight>0&&
			halfWidth<=8&&halfHeight<=8&&corner>=0&&corner<=std::min(halfWidth,halfHeight)&&alpha>=0&&alpha<=1;
		if(valid)dots.push_back({x,y,halfWidth,halfHeight,corner,alpha});
	}
	JS_FreeValue(ctx,list);
	if(!valid)return nullptr;
	auto& entry=replaceCssRaster(geometry,int(w),int(h));
	rasterize(entry.texture,clip,hole,dots);
	entry.pivot={u,v};
	entry.color={uint8_t(r),uint8_t(g),uint8_t(b),255};
	entry.clip=clip;
	return &entry;
}

Engine::Impl::WebMaskCache* Engine::Impl::cacheCssGlow(JSValueConst geometry){
	using namespace liveshell_css_shadow;
	if(!JS_IsArray(ctx,geometry)||propnum(ctx,geometry,"length",-1)!=3)return nullptr;
	if(auto* cached=findCssRaster(geometry))return cached;
	JSValue header=JS_GetPropertyUint32(ctx,geometry,0);
	std::array<double,2> size{};
	const bool headerValid=webNumberRow(ctx,header,size);
	JS_FreeValue(ctx,header);
	const auto [w,h]=size;
	if(!headerValid||w<1||h<1||w>sizeLimit||h>sizeLimit||w!=std::floor(w)||h!=std::floor(h))return nullptr;
	const auto fits=[&](double x,double y,double halfWidth,double halfHeight,double corner){
		return halfWidth>0&&halfHeight>0&&x>=halfWidth&&y>=halfHeight&&x+halfWidth<=w&&y+halfHeight<=h&&
			corner>=0&&corner<=std::min(halfWidth,halfHeight);
	};
	JSValue clip=JS_GetPropertyUint32(ctx,geometry,1);
	std::array<double,5> clipped{};
	const bool clipValid=webNumberRow(ctx,clip,clipped);
	JS_FreeValue(ctx,clip);
	const auto [cx,cy,cw,ch,cr]=clipped;
	if(!clipValid||!fits(cx,cy,cw,ch,cr))return nullptr;
	JSValue layers=JS_GetPropertyUint32(ctx,geometry,2);
	const auto count=asint(propnum(ctx,layers,"length",-1));
	bool valid=JS_IsArray(ctx,layers)&&count>0&&count<=glowLimit;
	std::vector<Glow> glows;
	if(valid)glows.reserve(count);
	for(int i=0;valid&&i<count;++i){
		JSValue row=JS_GetPropertyUint32(ctx,layers,i);
		std::array<double,10> values{};
		const bool parsed=webNumberRow(ctx,row,values);
		JS_FreeValue(ctx,row);
		const auto [x,y,hw,hh,corner,blur,r,g,b,alpha]=values;
		valid=parsed&&fits(x,y,hw,hh,corner)&&blur>=1./1024&&blur<=glowBlurLimit&&
			rgbByte(r)&&rgbByte(g)&&rgbByte(b)&&alpha>=0&&alpha<=1;
		if(valid)glows.push_back({{x,y,hw,hh,corner,1},blur,{uint8_t(r),uint8_t(g),uint8_t(b),byte(alpha*255)}});
	}
	JS_FreeValue(ctx,layers);
	if(!valid)return nullptr;
	auto& entry=replaceCssRaster(geometry,int(w),int(h));
	rasterizeGlow(entry.texture,{cx,cy,cw,ch,cr,1},glows);
	return &entry;
}

bool Engine::Impl::drawWebCssGlow(Canvas& target,JSValueConst row,std::string& error){
	std::array<double,2> position{};
	if(propnum(ctx,row,"length",-1)!=4||!webNumberFields(ctx,row,position,1)||
	   !std::all_of(position.begin(),position.end(),[](double n){return std::abs(n)<=16384&&n==std::floor(n);})){
		error="Invalid CSS glow placement";
		return false;
	}
	JSValue geometry=JS_GetPropertyUint32(ctx,row,3);
	auto* cache=cacheCssGlow(geometry);
	JS_FreeValue(ctx,geometry);
	if(!cache){error="Invalid CSS glow geometry";return false;}
	const auto [x,y]=position;
	const auto w=double(cache->texture.width),h=double(cache->texture.height);
	if(x+w<=0||y+h<=0||x>=target.width||y>=target.height)return true;
	return image(target,cache->texture,{0,0,w,h,x,y,w,h});
}

bool Engine::Impl::drawWebCssMask(Canvas& target,JSValueConst row,std::string& error){
	std::array<double,5> values{};
	if(propnum(ctx,row,"length",-1)!=7||!webNumberFields(ctx,row,values,1)){
		error="Invalid CSS shadow mask transform";
		return false;
	}
	const auto [opacity,x,y,cos,sin]=values;
	if(opacity<0||opacity>1||std::abs(x)>16384||std::abs(y)>16384||std::abs(std::hypot(cos,sin)-1)>1e-6){
		error="Invalid CSS shadow mask transform";
		return false;
	}
	if(opacity==0)return true;
	JSValue geometry=JS_GetPropertyUint32(ctx,row,6);
	const auto* cache=cacheCssMask(geometry);
	JS_FreeValue(ctx,geometry);
	if(!cache){error="Invalid CSS shadow mask geometry";return false;}
	const auto [u,v]=cache->pivot;
	const auto [cx,cy,radius]=cache->clip;
	const double wx=x+(cx-u)*cos-(cy-v)*sin,wy=y+(cx-u)*sin+(cy-v)*cos;
	// Include the neighboring texels used by the bilinear sample.
	const double extent=radius+3;
	const double left=std::max(0.,std::floor(wx-extent)),top=std::max(0.,std::floor(wy-extent));
	const double right=std::min(double(target.width),std::ceil(wx+extent));
	const double bottom=std::min(double(target.height),std::ceil(wy+extent));
	if(right<=left||bottom<=top)return true;
	const Backend::MaskDraw mask{{left,top,right-left,bottom-top},{x,y,u,v},{cos,sin},cache->color,opacity};
	if(web_canvas){
		const auto drawn=web_canvas->drawRotatedMask(target,cache->texture,mask);
		if(drawn==Backend::Result::Drawn)return true;
		if(drawn==Backend::Result::Failed||!cpuWrite(target))return false;
	}
	const double prior=target.state.globalAlpha;
	target.state.globalAlpha=opacity;
	const bool drawn=target.fillCoverage(left,top,right-left,bottom-top,Paint(cache->color),[&](double px,double py){
		const double dx=px-x,dy=py-y;
		return liveshell_css_shadow::sample(cache->texture,u+dx*cos+dy*sin,v-dx*sin+dy*cos);
	});
	target.state.globalAlpha=prior;
	return drawn;
}

bool Engine::Impl::drawWebAssetMask(Canvas& target,JSValueConst row,std::string& error){
	std::array<double,7> values{};
	if(propnum(ctx,row,"length",-1)!=10||!webNumberFields(ctx,row,values,1)){
		error="Invalid CSS asset mask transform";
		return false;
	}
	const auto [opacity,x,y,w,h,cos,sin]=values;
	if(opacity<0||opacity>1||std::abs(x)>65536||std::abs(y)>65536||
	   w<1./1024||h<1./1024||w>65536||h>65536||std::abs(std::hypot(cos,sin)-1)>1e-6){
		error="Invalid CSS asset mask transform";
		return false;
	}
	if(opacity==0)return true;
	JSValue sourceValue=JS_GetPropertyUint32(ctx,row,8),paintValue=JS_GetPropertyUint32(ctx,row,9);
	auto* source=static_cast<Handle*>(JS_GetOpaque(sourceValue,canvas_class));
	const bool valid=source&&source->imageAsset&&source->canvas.width>0&&source->canvas.height>0&&JS_IsString(paintValue);
	const Color tint=valid?color(string(ctx,paintValue)):Color{};
	JS_FreeValue(ctx,sourceValue);
	JS_FreeValue(ctx,paintValue);
	if(!valid){error="Invalid CSS asset mask image or paint";return false;}
	if(tint.a==0)return true;
	const Canvas& image=source->canvas;
	const double ex=(std::abs(cos)*w+std::abs(sin)*h)*.5,ey=(std::abs(sin)*w+std::abs(cos)*h)*.5;
	const double left=std::max(0.,std::floor(x-ex)),top=std::max(0.,std::floor(y-ey));
	const double right=std::min(double(target.width),std::ceil(x+ex));
	const double bottom=std::min(double(target.height),std::ceil(y+ey));
	if(right<=left||bottom<=top)return true;
	const double u=image.width*.5,v=image.height*.5,sx=image.width/w,sy=image.height/h;
	if(!number(sx)||!number(sy)){error="Invalid CSS asset mask scale";return false;}
	const Backend::MaskDraw mask{{left,top,right-left,bottom-top},{x,y,u,v},{cos,sin},tint,opacity,{sx,sy},true};
	if(web_canvas){
		const auto drawn=web_canvas->drawRotatedMask(target,image,mask);
		if(drawn==Backend::Result::Drawn)return true;
		if(drawn==Backend::Result::Failed||!cpuWrite(target))return false;
	}
	const double prior=target.state.globalAlpha;
	target.state.globalAlpha=opacity;
	const bool drawn=target.fillCoverage(left,top,right-left,bottom-top,Paint(tint),[&](double px,double py){
		const auto [x,y,u,v]=mask.pivots;
		const auto [cos,sin]=mask.rotation;
		const double dx=px-x,dy=py-y;
		return liveshell_css_shadow::sample(image,u+(dx*cos+dy*sin)*sx,v+(-dx*sin+dy*cos)*sy,true);
	});
	target.state.globalAlpha=prior;
	return drawn;
}

bool Engine::Impl::drawWebCssShapes(Canvas& target,JSValueConst shapes,int& remaining,std::string& error,bool rectangles){
	const auto count=asint(propnum(ctx,shapes,"length",-1));
	const double opacity=target.state.globalAlpha;
	if(!JS_IsArray(ctx,shapes)||count<0||count>remaining||(rectangles&&count>maxWebShadowRectsPerLayer)||
	   target.state.blend!=Blend::SourceOver||opacity<0||opacity>1){
		error="Invalid CSS shape group";
		return false;
	}
	remaining-=count;
	if(count==0||opacity==0)return true;
	const double width=target.width,height=target.height;
	Canvas* destination=&target;
	if(opacity<1){
		if(!web_group)web_group=std::make_unique<Canvas>(target.width,target.height);
		destination=web_group.get();
		destination->state=State{};
		if(!fill(*destination,{0,0,width,height},Paint{},true))return false;
	}
	for(int i=0;i<count;++i){
		JSValue row=JS_GetPropertyUint32(ctx,shapes,i);
		if(!rectangles&&JS_IsArray(ctx,row)){
			JSValue tag=JS_GetPropertyUint32(ctx,row,0);
			const auto type=JS_IsString(tag)?string(ctx,tag):std::string{};
			JS_FreeValue(ctx,tag);
			if(type=="mask"||type=="glow"||type=="asset-mask"){
				bool drawn=false;
				if(type=="mask")drawn=drawWebCssMask(*destination,row,error);
				else if(type=="glow")drawn=drawWebCssGlow(*destination,row,error);
				else drawn=drawWebAssetMask(*destination,row,error);
				JS_FreeValue(ctx,row);
				if(!drawn)return false;
				continue;
			}
		}
		WebRect area{};
		Paint paint;
		const bool valid=rectangles?cssRectanglePaint(ctx,row,target,area,paint):
			cssEllipsePaint(ctx,row,target,area,paint);
		JS_FreeValue(ctx,row);
		if(!valid){
			error=rectangles?"Invalid CSS rectangle":"Invalid CSS ellipse";
			return false;
		}
		if(area[2]>0&&area[3]>0&&!fill(*destination,area,paint))return false;
	}
	return destination==&target||image(target,*destination,{0,0,width,height,0,0,width,height});
}
bool Engine::Impl::drawWebLayers(Canvas& target,JSValueConst layers,int& remaining,std::string& error,const Color* bodyColor){
	const int count=asint(propnum(ctx,layers,"length",-1));
	if(!JS_IsArray(ctx,layers)||count<0||count>remaining){error="Visible canvas limit";return false;}
	if(count==0)return !bodyColor||drawWebBackground(target,*bodyColor,error);
	int remainingShadowRects=bodyColor?maxWebShadowRectsPerFrame:0;
	for(int i=0;i<count;++i){
		if(remaining<=0){error="Visible canvas limit";return false;}
		--remaining;
		JSValue row=JS_GetPropertyUint32(ctx,layers,i),kind=JS_GetPropertyUint32(ctx,row,0),mode=JS_GetPropertyUint32(ctx,row,2);
		const auto type=JS_IsString(kind)?string(ctx,kind):std::string{};
		const bool namedLayer=!type.empty()&&(bodyColor||type=="css-image"||type=="css-gradient-image"||type=="css-image-group"||
			type=="video"||type=="dom-image"||type=="video-overlay");
		const Color* backdropMatte=i==0&&type=="image"?bodyColor:nullptr;
		if(i==0&&bodyColor&&!backdropMatte&&type!="css-background"&&!drawWebBackground(target,*bodyColor,error)){
			JS_FreeValue(ctx,mode);JS_FreeValue(ctx,kind);JS_FreeValue(ctx,row);
			return false;
		}
		target.state=State{};
		target.state.globalAlpha=indexnum(ctx,row,1,1);
		const auto blendMode=string(ctx,mode);
		target.state.blend=blend(blendMode);
		bool drawn=false;
		if(bodyColor&&JS_IsNull(kind)){
			JSValue data=JS_GetPropertyUint32(ctx,row,3);Paint ellipse;
			const bool valid=viewportPaint(ctx,data,target.width,target.height,ellipse);
			JS_FreeValue(ctx,data);
			if(valid){
				target.state.blend=Blend::SourceOver;
				drawn=fill(target,{0,0,double(target.width),double(target.height)},ellipse);
			}
		}else if(namedLayer){
			if(type=="image")drawn=drawWebBackdrop(target,row,error,backdropMatte);
			else if(type=="css-image")drawn=drawWebCssImage(target,row,error);
			else if(type=="css-gradient-image")drawn=drawWebCssGradient(target,row,error);
			else if(type=="video"||type=="dom-image")drawn=drawWebMedia(target,row,type=="video",error);
			else if(type=="video-overlay")drawn=drawWebVideoOverlay(target,row);
			else if(type=="group")drawn=drawWebGroup(target,row,remaining,error);
			else if(type=="css-image-group")drawn=drawWebGroup(target,row,remaining,error,true);
			else if(type=="css-background"||type=="css-shapes"||type=="css-rects"){
				JSValue data=JS_GetPropertyUint32(ctx,row,3);
				if(type=="css-rects")drawn=drawWebCssShapes(target,data,remainingShadowRects,error,true);
				else if(type=="css-shapes")drawn=drawWebCssShapes(target,data,remaining,error,false);
				else{
					Paint backdrop;
					if(i==0&&target.state.globalAlpha==1&&target.state.blend==Blend::SourceOver&&
					   bottomGradientPaint(ctx,data,target.width,target.height,backdrop))
						drawn=fill(target,{0,0,double(target.width),double(target.height)},backdrop);
				}
				JS_FreeValue(ctx,data);
			}
		}else if(auto* canvas=handle(ctx,kind)){
			const double width=canvas->canvas.width,height=canvas->canvas.height;
			JSValue geometry=JS_GetPropertyUint32(ctx,row,3);
			if(JS_IsUndefined(geometry))drawn=image(target,canvas->canvas,{0,0,width,height,0,0,width,height});
			else{
				std::array<double,5> fields{};
				const bool valid=webNumberRow(ctx,geometry,fields);
				const auto [x,y,w,h,smoothing]=fields;
				if(valid&&std::abs(x)<=65536&&std::abs(y)<=65536&&w>=0&&w<=65536&&h>=0&&h<=65536&&
				   (smoothing==0||smoothing==1)){
					if(blendMode=="color")target.state.blend=Blend::CssColor;
					drawn=w==0||h==0||drawPlacedWebImage(target,canvas->canvas,{0,0,width,height,x,y,w,h},smoothing==1,row,4,error);
				}else if(JS_HasException(ctx))webException(error,"canvas placement");
			}
			JS_FreeValue(ctx,geometry);
		}else webException(error,"canvas layer");
		JS_FreeValue(ctx,mode);JS_FreeValue(ctx,kind);JS_FreeValue(ctx,row);
		if(!drawn){if(error.empty())error="Web layer composition failed";return false;}
	}
	return true;
}
bool Engine::Impl::render(uint8_t*rgba,double seconds,std::string&error){
	web_budget_exceeded=false;
	if(web_gl&&!web_canvas){error="WebGL2 wallpaper requires the selected GPU helper";return false;}
	if(scene_data){error="Scene data mode requires prepareScene";return false;}
	if(!rgba||!std::isfinite(seconds)){error="Invalid frame target/time";return false;}
	if(type_text=="scene"){
		return evaluateScene(seconds,error)&&renderCurrentScene(rgba,seconds,error);
	}else{
		if(audio_pcm&&!web_paused)if(auto spectrum=audio_pcm->take())web_pending_audio=*spectrum;
		// The native expanded viewport budget includes time in the GL driver.
		const double budget=web_canvas&&output.width>320 ?
			std::max(expandedWebBudgetMs,double(LIVESHELL_RUNTIME_BUDGET_MS)) : LIVESHELL_RUNTIME_BUDGET_MS;
		runtime_budget.begin(budget);
		spatialWork=spatialFrameWork;
		Backend::CommandBatch commands(web_canvas);
		if(!web_paused){
			if(web_canvas&&web_active_frames<=webgl_warmup_frames)++web_active_frames;
			if(web_pending_pointer){
				const auto [x,y]=*web_pending_pointer;
				web_pending_pointer.reset();
				JSValue coordinates[]={JS_NewFloat64(ctx,x),JS_NewFloat64(ctx,y)};
				JSValue staged=call("__ls_web_pointer",2,coordinates);
				JS_FreeValue(ctx,coordinates[0]);JS_FreeValue(ctx,coordinates[1]);
				if(JS_IsException(staged))return webException(error,"web pointer");
				JS_FreeValue(ctx,staged);
			}
			JSValue spectrum=JS_UNDEFINED;
			if(web_pending_audio){
				spectrum=JS_NewArray(ctx);
				if(JS_IsException(spectrum))return webException(error,"web audio spectrum");
				for(uint32_t i=0;i<web_pending_audio->size();++i){
					if(JS_SetPropertyUint32(ctx,spectrum,i,JS_NewFloat64(ctx,(*web_pending_audio)[i]))<0){
						JS_FreeValue(ctx,spectrum);
						return webException(error,"web audio spectrum");
					}
				}
				web_pending_audio.reset();
			}
			JSValue args[]={JS_NewFloat64(ctx,seconds*1000),spectrum};
			JSValue tick=call("__ls_tick",2,args);
			for(const auto argument:args)JS_FreeValue(ctx,argument);
			if(JS_IsException(tick))return webException(error,"web frame");JS_FreeValue(ctx,tick);
			for(int jobs=0;jobs<32&&JS_IsJobPending(rt);++jobs){JSContext*job_ctx=nullptr;if(JS_ExecutePendingJob(rt,&job_ctx)<0)return webException(error,"web job");}
		}
		JSValue r=call("__ls_background");if(JS_IsException(r))return webException(error,"web background");
		const auto background=color(string(ctx,r));JS_FreeValue(ctx,r);
		r=call("__ls_layers");if(JS_IsException(r))return webException(error,"web layers");
		if(!commands.finish()){
			JS_FreeValue(ctx,r);runtime_budget.clear();error="Cannot restore the Web compositor context";return false;
		}
		std::string compositionError;
		int remaining=128;
		const bool composed=drawWebLayers(output,r,remaining,compositionError,&background);
		JS_FreeValue(ctx,r);runtime_budget.clear();
		if(!composed){error=std::move(compositionError);return false;}
		if(++frames%120==0)JS_RunGC(rt);
	}
	if(!sync(output)){error="Canvas backend frame readback failed";return false;}
	if(type_text=="web"){
		captureWebStorage();
		saveStorage(false);
	}
	memcpy(rgba,output.pixels.data(),output.pixels.size());return true;
}
Engine::Engine()=default;Engine::~Engine()=default;
void Engine::clear(){impl.reset();}
bool Engine::load(const std::string& path,std::string& error,const std::string& storagePath){
	auto next=std::make_unique<Impl>();
	next->storage_path=storagePath;
	if(!next->load(path,error,impl.get()))return false;
	next->captureWebStorage();
	next->storage_active=!storagePath.empty()&&
		(next->scripts||JS_IsFunction(next->ctx,next->web_storage_snapshot));
	if(next->storage_active&&next->scripts){
		next->runtime_budget.begin(LIVESHELL_RUNTIME_BUDGET_MS);
		next->captureSceneStorage();
		next->runtime_budget.clear();
	}
	// Teardown of a retired VM cannot overwrite its replacement's state.
	if(next->storage_active&&impl&&impl->storage_path==storagePath)impl->storage_active=false;
	impl=std::move(next);
	impl->saveStorage(true);
	return true;
}
bool Engine::loadSelected(const std::string& path,std::string& error){
	auto next=std::make_unique<Impl>();
	next->allow_gpu_metadata=true;
	if(!next->load(path,error,impl.get()))return false;
	next->captureWebStorage();
	impl=std::move(next);
	return true;
}
bool Engine::loadWeb(const std::string& path,liveshell_web::CanvasBackend& backend,std::string& error,
                     int width,int height,int fps,const std::string& initialStorage){
	if(!((width==320&&height==180)||(width==640&&height==360)||(width==1920&&height==1080))){
		error="Unsupported GPU web extent";return false;
	}
	if(fps<1||fps>60){error="Web frame rate must be between 1 and 60";return false;}
	if(initialStorage.size()>maxWebStorageSnapshot){error="Web local storage snapshot exceeds its byte limit";return false;}
	auto next=std::make_unique<Impl>();
	next->web_canvas=&backend;
	next->web_frame_rate=fps;
	next->storage_snapshot=initialStorage;
	if((width!=next->output.width||height!=next->output.height)&&!next->output.resize(width,height)){
		error="GPU web output allocation failed";return false;
	}
	liveshell_web::CanvasBackend::CommandBatch commands(&backend);
	if(!next->load(path,error,impl.get()))return false;
	if(!commands.finish()){error="Cannot restore the Web compositor context";return false;}
	next->captureWebStorage();
	impl=std::move(next);
	return true;
}
const std::string& Engine::webStorageSnapshot()const{
	static const std::string empty;
	return impl&&impl->type_text=="web"?impl->storage_snapshot:empty;
}
bool Engine::setWebPlayback(bool paused,int fps,std::string& error){
	if(!impl||impl->type_text!="web"){error="No web wallpaper loaded";return false;}
	if(fps<1||fps>60){error="Web frame rate must be between 1 and 60";return false;}
	error.clear();
	if(impl->web_gl&&!impl->web_canvas)return true;
	impl->web_budget_exceeded=false;
	impl->runtime_budget.begin(LIVESHELL_RUNTIME_BUDGET_MS);
	liveshell_web::CanvasBackend::CommandBatch commands(impl->web_canvas);
	JSValueConst parameters[]={JS_NewBool(impl->ctx,paused),JS_NewInt32(impl->ctx,fps)};
	JSValue result=impl->call("__ls_webPlayback",2,parameters);
	if(JS_IsException(result))return impl->webException(error,"web playback transition");
	JS_FreeValue(impl->ctx,result);
	if(!commands.finish()){
		impl->runtime_budget.clear();error="Cannot restore the Web compositor context";return false;
	}
	impl->web_paused=paused;
	impl->runtime_budget.clear();
	impl->captureWebStorage();
	impl->saveStorage(false);
	return true;
}
bool Engine::setWebPointer(double x,double y){
	if(!impl||impl->type_text!="web"||(impl->web_gl&&!impl->web_canvas)||
	   !std::isfinite(x)||!std::isfinite(y)||x<0||x>1||y<0||y>1)return false;
	impl->web_pending_pointer=std::array<double,2>{x,y};
	return true;
}
bool Engine::setWebAudioSpectrum(const liveshell_web_audio::Spectrum& spectrum){
	if(!impl||impl->type_text!="web"||(impl->web_gl&&!impl->web_canvas)||!liveshell_web_audio::valid(spectrum))return false;
	impl->web_pending_audio=spectrum;
	impl->audio_pcm.reset();
	return true;
}
bool Engine::pushAudioPcm(const float* samples,std::size_t frames,unsigned sampleRate,unsigned channels){
	if(!impl||impl->asset_only)return false;
	if(impl->type_text=="scene"){
		if(!impl->scripts&&!impl->scene_shader_audio&&!impl->scene_particle_audio)return false;
	}else if(impl->type_text!="web"||(impl->web_gl&&!impl->web_canvas))return false;
	if(impl->audio_pcm)return impl->audio_pcm->push(samples,frames,sampleRate,channels);
	auto source=std::unique_ptr<liveshell_audio_pcm::Analyzer>(new(std::nothrow) liveshell_audio_pcm::Analyzer);
	if(!source||!source->push(samples,frames,sampleRate,channels))return false;
	impl->audio_pcm=std::move(source);
	return true;
}
void Engine::stopAudioPcm() noexcept {
	if(impl&&impl->audio_pcm)impl->audio_pcm->reset();
}
bool Engine::setWebUserProperties(const liveshell_web_properties::Batch& updates,std::string& error){
	error.clear();
	if(!impl||impl->type_text!="web"||(impl->web_gl&&!impl->web_canvas)){
		error="Live settings require a running Web wallpaper";return false;
	}
	if(!liveshell_web_properties::valid(updates)){error="Invalid Web property batch";return false;}
	if(updates.empty())return true;
	auto* ctx=impl->ctx;
	impl->runtime_budget.begin(LIVESHELL_RUNTIME_BUDGET_MS);
	JSValue payload=JS_NewObjectProto(ctx,JS_NULL);
	if(JS_IsException(payload))return impl->exception(error,"web user properties");
	for(const auto& [name,value]:updates){
		JSValue property;
		if(const auto* text=std::get_if<std::string>(&value))property=JS_NewStringLen(ctx,text->data(),text->size());
		else if(const auto* number=std::get_if<double>(&value))property=JS_NewFloat64(ctx,*number);
		else property=JS_NewBool(ctx,std::get<bool>(value));
		if(JS_IsException(property)||JS_SetPropertyStr(ctx,payload,name.c_str(),property)<0){
			JS_FreeValue(ctx,payload);return impl->exception(error,"web user properties");
		}
	}
	JSValue result=impl->call("__ls_web_queue_settings",1,&payload);
	JS_FreeValue(ctx,payload);
	if(JS_IsException(result))return impl->exception(error,"web user properties");
	const bool accepted=JS_IsBool(result)&&JS_ToBool(ctx,result)>0;
	JS_FreeValue(ctx,result);
	impl->runtime_budget.clear();
	if(!accepted)error="Web settings queue rejected the batch";
	return accepted;
}
bool Engine::renderWeb(uint8_t* rgba,std::size_t capacity,double seconds,std::string& error){
	if(!impl||!impl->web_canvas){error="No GPU web wallpaper loaded";return false;}
	impl->web_budget_exceeded=false;
	if(capacity!=impl->output.pixels.size()){error="GPU web frame size mismatch";return false;}
	return impl->render(rgba,seconds,error);
}
bool Engine::webFrameBudgetExceeded() const {return impl&&impl->web_budget_exceeded;}
bool Engine::webHighResolution() const {return webGpuWidth()>320;}
int Engine::webGpuWidth() const {return impl?impl->web_gpu_width:320;}
bool Engine::webRequiresGPU() const {return impl&&impl->web_gl;}
bool Engine::loadSceneData(const std::string& path,std::string& error,const SceneMediaThumbnail* initialThumbnail){
	auto next=std::make_unique<Impl>();
	next->scene_data=true;
	if(!next->load(path,error,nullptr,initialThumbnail))return false;
	impl=std::move(next);
	return true;
}
bool Engine::loadSceneAssets(const std::string&p,std::string&e){e.clear();auto next=std::make_unique<Impl>();next->scene_data=true;next->asset_only=true;if(!next->load(p,e))return false;impl=std::move(next);return true;}
bool Engine::Impl::updateSceneTextures(double seconds,std::vector<std::size_t>& changed,std::string& error){
	changed.clear();
	error.clear();
	if(type_text!="scene"||!std::isfinite(seconds)){error="Invalid scene texture time or source";return false;}
	if(scene_videos.empty())return true;
	std::array<int,4> pending{-1,-1,-1,-1};
	try {
		changed.reserve(scene_videos.size());
		for(std::size_t i=0;i<scene_videos.size();++i){
			auto& clip=scene_videos[i];
			const auto count=clip.offsets.size()-1;
			const auto frame=static_cast<int>(std::fmod(std::floor(std::clamp(seconds,0.,1e9)*clip.fps),double(count)));
			if(frame==clip.current)continue;
			const auto start=clip.offsets[frame],size=clip.offsets[frame+1]-start;
			scene_video_packet.resize(size);
			clip.staging.resize(std::size_t(clip.width)*clip.height*4);
			if(!readAt(scene_video_file.get(),start,scene_video_packet.data(),size)||
			   !liveshell_web::decode_video_jpeg(scene_video_packet.data(),size,clip.width,clip.height,clip.staging)){
				error="Cannot decode scene video texture frame";
				return false;
			}
			pending[i]=frame;
		}
	}catch(const std::bad_alloc&){error="Cannot allocate scene video texture frame";return false;}
	// Commit only after all slots decode. A failed frame leaves both the
	// canvases and their upload generations available to a subsequent retry.
	for(std::size_t i=0;i<scene_videos.size();++i){
		if(pending[i]<0)continue;
		auto& clip=scene_videos[i];
		handle(ctx,assets[clip.asset])->canvas.pixels.swap(clip.staging);
		clip.current=pending[i];
		changed.push_back(clip.asset);
	}
	return true;
}
bool Engine::updateSceneTextures(double seconds,std::vector<std::size_t>& changed,std::string& error){
	if(impl)return impl->updateSceneTextures(seconds,changed,error);
	changed.clear();error="No imported wallpaper loaded";return false;
}
bool Engine::Impl::evaluateScene(double seconds,std::string&error){
	error.clear();
	if(asset_only||type_text!="scene"){error="Scene evaluation requires an evaluatable scene";return false;}
	if(!std::isfinite(seconds)){error="Invalid scene evaluation time";return false;}
	if(audio_pcm)if(auto spectrum=audio_pcm->take())scene_audio_spectrum=*spectrum;
	if(scripts){
		runtime_budget.begin(LIVESHELL_RUNTIME_BUDGET_MS);
		storage_frame_failed=!scripts->tick(seconds,scene_audio_spectrum);
		if(storage_frame_failed)return exception(error,"scene script frame");
		captureSceneStorage();
		runtime_budget.clear();
		saveStorage(false);
	}
	if(scene.parallax)scene.parallaxPointer=parallax_motion.evaluate(seconds,scene.parallax->delay);
	if(seconds>=0&&seconds<=1e9&&scene.usesParticlePointer()){
		const auto us=static_cast<std::uint64_t>(seconds*1000000.0);
		if(pending_particle_pointer){
			if(scene.particlePointer.record(us,*pending_particle_pointer))pending_particle_pointer.reset();
		}else scene.particlePointer.advance(us);
	}
	if(scene_particle_audio)scene.particleAudioSpectrum=scene_audio_spectrum;
	return liveshell_layers::advanceTimedParticles(scene,seconds,particle_playback,error);
}
bool Engine::Impl::prepareCurrentScene(liveshell_layers::PreparedScene&result,int w,int h,double seconds,std::string&error){
	if(asset_only||type_text!="scene"){error="Scene preparation requires an evaluatable scene";return false;}
	if(w<1||w>2048||h<1||h>2048||!std::isfinite(seconds)){error="Invalid scene preparation dimensions/time";return false;}
	std::vector<const Canvas*> images;
	if(scene_data&&(scene_artwork[0]||scene_artwork[1]))images=scene_assets;
	if(!scene_data)for(auto a:assets)images.push_back(&handle(ctx,a)->canvas);
	const auto artworkIndices=appendSceneArtwork(images);
	const auto& effectiveImages=scene_data&&images.empty()?scene_assets:images;
	if(!liveshell_layers::prepare(result,scene,effectiveImages,w,h,seconds,error,liveshell_layers::PrepareTarget::Gpu,nullptr,&particle_playback,artworkIndices))return false;
	for(std::size_t i=0;i<scene_artwork.size();++i)if(scene_artwork[i]){
		const auto& image=*scene_artwork[i];
		result.artwork[i]=liveshell_scene_artwork::Image{image.width,image.height,image.pixels};
	}
	result.shaderPointer=scene_shader_pointer;
	if(scene_shader_audio)result.audioSpectrum=scene_audio_spectrum;
	return true;
}
bool Engine::Impl::renderCurrentScene(uint8_t*rgba,double seconds,std::string&error){
	if(scene_data||asset_only||type_text!="scene"){error="Current CPU rendering requires a normal scene";return false;}
	if(!rgba||!std::isfinite(seconds)){error="Invalid frame target/time";return false;}
	std::vector<const Canvas*>images;for(auto a:assets)images.push_back(&handle(ctx,a)->canvas);
	const auto artworkIndices=appendSceneArtwork(images);
	std::vector<std::size_t> changed;
	if(!updateSceneTextures(seconds,changed,error)||
	   !liveshell_layers::render(output,scene,images,seconds,error,&particle_playback,artworkIndices))return false;
	memcpy(rgba,output.pixels.data(),320*180*4);return true;
}
bool Engine::Impl::prepareScene(liveshell_layers::PreparedScene&result,int w,int h,double seconds,std::string&error){
	if(!scene_data){error="prepareScene requires scene data mode";return false;}
	if(asset_only){error="Asset-only mode cannot prepare scenes";return false;}
	if(w<1||w>2048||h<1||h>2048||!std::isfinite(seconds)){error="Invalid scene preparation dimensions/time";return false;}
	return evaluateScene(seconds,error)&&prepareCurrentScene(result,w,h,seconds,error);
}
bool Engine::prepareScene(liveshell_layers::PreparedScene&r,int w,int h,double t,std::string&e){if(!impl){e="No imported wallpaper loaded";return false;}return impl->prepareScene(r,w,h,t,e);}
bool Engine::evaluateScene(double t,std::string&e){if(!impl){e="No imported wallpaper loaded";return false;}return impl->evaluateScene(t,e);}
bool Engine::setScenePointer(double x,double y){
	const liveshell_particle_pointer::Point point{x,y};
	if(!impl||impl->asset_only||impl->type_text!="scene"||!liveshell_particle_pointer::valid(point))return false;
	const bool particles=impl->scene.usesParticlePointer();
	if(particles)impl->pending_particle_pointer=point;
	if(impl->scene.parallax)impl->parallax_motion.setPointer(x,y);
	return particles||bool(impl->scene.parallax);
}
bool Engine::setSceneShaderPointer(double x,double y,bool pressed){
	const liveshell_layers::ShaderPointer pointer{{x,y},pressed};
	if(!impl||impl->asset_only||impl->type_text!="scene"||!liveshell_layers::validShaderPointer(pointer))return false;
	impl->scene_shader_pointer=pointer;
	return true;
}
bool Engine::setSceneAudioSpectrum(const liveshell_web_audio::Spectrum& spectrum){
	if(!impl||impl->asset_only||impl->type_text!="scene"||!liveshell_web_audio::valid(spectrum))return false;
	if(!impl->scripts&&!impl->scene_shader_audio&&!impl->scene_particle_audio)return false;
	impl->scene_audio_spectrum=spectrum;
	impl->audio_pcm.reset();
	return true;
}
bool Engine::setSceneMedia(const SceneMediaUpdate& update,std::string& error){
	if(!impl||!impl->scripts){error="No SceneScript wallpaper loaded";return false;}
	error.clear();
	impl->runtime_budget.begin(LIVESHELL_RUNTIME_BUDGET_MS);
	impl->storage_frame_failed=!impl->scripts->media(update);
	if(impl->storage_frame_failed)return impl->exception(error,"scene media update");
	impl->captureSceneStorage();
	impl->runtime_budget.clear();
	impl->saveStorage(false);
	return true;
}
bool Engine::setSceneArtwork(std::optional<liveshell_scene_artwork::Image> image,std::string& error){
	error.clear();
	if(!impl||impl->asset_only||impl->type_text!="scene"||!impl->scene_uses_artwork){
		error="No scene with artwork inputs loaded";return false;
	}
	auto& artwork=impl->scene_artwork;
	if(!image){artwork={};return true;}
	if(!liveshell_scene_artwork::valid(*image)){error="Invalid scene artwork extent or RGBA byte count";return false;}
	if(artwork[0]&&artwork[0]->width==image->width&&artwork[0]->height==image->height&&artwork[0]->pixels==image->pixels)return true;
	Canvas next(0,0);
	next.width=image->width;next.height=image->height;next.pixels=std::move(image->pixels);
	artwork[1]=std::move(artwork[0]);
	artwork[0]=std::move(next);
	return true;
}
bool Engine::setSceneUserProperties(const std::vector<std::pair<std::string,SceneUserPropertyValue>>& updates,std::string& error){
	if(!impl||!impl->scripts){error="No SceneScript wallpaper loaded";return false;}
	error.clear();
	if(updates.empty())return true;
	impl->runtime_budget.begin(LIVESHELL_RUNTIME_BUDGET_MS);
	impl->storage_frame_failed=!impl->scripts->applyUserProperties(updates);
	if(impl->storage_frame_failed)return impl->exception(error,"scene user property update");
	impl->captureSceneStorage();
	impl->runtime_budget.clear();
	impl->saveStorage(false);
	return true;
}
bool Engine::prepareCurrentScene(liveshell_layers::PreparedScene&r,int w,int h,double t,std::string&e){if(!impl){e="No imported wallpaper loaded";return false;}return impl->prepareCurrentScene(r,w,h,t,e);}
bool Engine::renderCurrentScene(uint8_t*p,double t,std::string&e){if(!impl){e="No imported wallpaper loaded";return false;}return impl->renderCurrentScene(p,t,e);}
const std::vector<const Canvas*>&Engine::sceneAssets()const{static const std::vector<const Canvas*>empty;return impl&&impl->scene_data?impl->scene_assets:empty;}
const std::vector<liveshell_source_shader::Program>& Engine::scenePrograms()const{
	static const std::vector<liveshell_source_shader::Program> empty;
	return impl?impl->scene_programs:empty;
}
const std::vector<liveshell_source_shader::Graph>& Engine::sceneShaderGraphs()const{
	static const std::vector<liveshell_source_shader::Graph> empty;
	return impl?impl->scene_shader_graphs:empty;
}
std::size_t Engine::sceneAssetCount()const{return impl&&impl->type_text=="scene"?impl->assets.size():0;}
bool Engine::render(uint8_t*p,double t,std::string&e){
	if(!impl){e="No imported wallpaper loaded";return false;}
	if(impl->output.width!=320||impl->output.height!=180){e="Expanded web frames require a sized render target";return false;}
	return impl->render(p,t,e);
}
const std::string&Engine::title()const{static const std::string empty;return impl?impl->title_text:empty;}
const std::string&Engine::type()const{static const std::string empty;return impl?impl->type_text:empty;}
const std::string&Engine::diagnostics()const{
	static const std::string empty;
	if(impl&&impl->type_text=="web"){
		if(impl->storage_note.empty())return impl->web_console_note;
		impl->combined_diagnostics=impl->web_console_note.empty()?impl->storage_note:
			impl->web_console_note+"; "+impl->storage_note;
		return impl->combined_diagnostics;
	}
	if(!impl||!impl->scripts)return empty;
	const auto& scriptNote=impl->scripts->diagnostics();
	if(impl->storage_note.empty())return scriptNote;
	impl->combined_diagnostics=scriptNote.empty()?impl->storage_note:scriptNote+"; "+impl->storage_note;
	return impl->combined_diagnostics;
}
} // namespace liveshell_content
