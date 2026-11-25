// Isolated draft. Caller owns original immutable Canvas pixel spans and lifetime.
// PrivateFont handles MUST NOT be published through __ls_asset or image globals.
#pragma once
#include "liveshell_content.hpp"
#include "liveshell_text_content.hpp"
#include "liveshell_web_font_run.hpp"
#include <map>
#include <vector>
#include <string>
#include <array>
#include <limits>

namespace web_font_registry {
enum class Role { Color, Data, PrivateFont };
struct Source { const liveshell_canvas::Canvas* canvas=nullptr; Role role=Role::Color; };
enum class Result { Provided, Bitmap, Invalid };
namespace detail {
struct Value {
 JSContext* c;JSValue v;
 Value(JSContext* ctx,JSValue value):c(ctx),v(value){}
 ~Value(){JS_FreeValue(c,v);}
 Value(const Value&)=delete;Value& operator=(const Value&)=delete;
};
inline bool reject(std::string& error,const char* reason){error=reason;return false;}
inline void discard_exception(JSContext* c){JSValue v=JS_GetException(c);JS_FreeValue(c,v);}
inline bool own(JSContext* c,JSValueConst object,const char* key,bool& present){
 JSAtom atom=JS_NewAtom(c,key);if(atom==JS_ATOM_NULL)return false;
 JSPropertyDescriptor desc{};const int found=JS_GetOwnProperty(c,&desc,object,atom);JS_FreeAtom(c,atom);
 if(found<0){discard_exception(c);return false;}
 present=found!=0;
 if(found){JS_FreeValue(c,desc.value);JS_FreeValue(c,desc.getter);JS_FreeValue(c,desc.setter);}
 return true;
}
struct Names {
 JSContext* c;JSPropertyEnum* data=nullptr;uint32_t size=0;
 explicit Names(JSContext* ctx):c(ctx){}
 ~Names(){if(data)JS_FreePropertyEnum(c,data,size);}
 bool get(JSValueConst object){
  if(JS_GetOwnPropertyNames(c,&data,&size,object,JS_GPN_STRING_MASK|JS_GPN_SYMBOL_MASK)!=0){discard_exception(c);return false;}
  return true;
 }
};
inline bool string(JSContext* c,JSValueConst value,size_t cap,std::string& result){
 if(!JS_IsString(value))return false;
 size_t size=0;const char* bytes=JS_ToCStringLen(c,&size,value);if(!bytes){discard_exception(c);return false;}
 bool okay=size<=cap;
 for(size_t i=0;i<size&&okay;++i){const unsigned char byte=static_cast<unsigned char>(bytes[i]);okay=byte>=32&&byte<=126;}
 if(okay)result.assign(bytes,size);
 JS_FreeCString(c,bytes);return okay;
}
inline std::string canonical(const std::string& text){
 std::string out;out.reserve(text.size());bool space=false;
 for(unsigned char c:text){
  if(c==' '){if(!out.empty())space=true;continue;}
  if(space){out.push_back(' ');space=false;}
  out.push_back(char(c>='A'&&c<='Z'?c+('a'-'A'):c));
 }
 return out;
}
inline bool length(JSContext* c,JSValueConst value,size_t cap,size_t& result){
 if(!JS_IsArray(c,value))return false;
 Value raw(c,JS_GetPropertyStr(c,value,"length"));double n=0;
 if(!JS_IsNumber(raw.v)||JS_ToFloat64(c,&n,raw.v)!=0||!std::isfinite(n)||n<0||n>double(cap)||n!=std::floor(n))return false;
 result=size_t(n);return true;
}
inline bool strict_request(JSContext* c,JSValueConst request){
 if(!JS_IsObject(request)||JS_IsArray(c,request))return false;
 Names names(c);if(!names.get(request)||names.size!=2)return false;
 bool families=false,regular=false;
 for(uint32_t i=0;i<names.size;++i){
  Value key(c,JS_AtomToValue(c,names.data[i].atom));std::string text;
  if(!string(c,key.v,8,text))return false;
  if(text=="families")families=true;else if(text=="regular")regular=true;else return false;
 }
 return families&&regular;
}
} // namespace detail
class Registry {
 std::vector<web_font_run::Font> fonts_;
 std::map<std::string,size_t> aliases_;
public:
 size_t font_count()const{return fonts_.size();}
 size_t alias_count()const{return aliases_.size();}
 // No pixel copies. Caller preserves all Source/Canvas pixels immutable until
 // every Registry/Run borrowing them is destroyed. Metadata is privately owned.
 bool load(JSContext* c,JSValueConst web,int version,const std::vector<Source>& sources,std::string& error){
  using namespace detail;
  if(!JS_IsObject(web)||JS_IsArray(c,web)||sources.size()>1024)return reject(error,"Invalid web/source container");
  // Preserve the pre-font ordinary web source budget. Inspect presence only;
  // this must not invoke font getters on a legacy no-font manifest.
  bool hasFonts=false,hasAliases=false;
  if(!own(c,web,"fonts",hasFonts)||!own(c,web,"fontFamilies",hasAliases))return reject(error,"Web font own-property inspection failed");
  const bool fontFields=hasFonts||hasAliases;
  const size_t byteLimit=fontFields?(24u<<20):(32u<<20);
  std::vector<liveshell_text_content::Asset> dims;dims.reserve(sources.size());size_t total=0;bool hasPrivate=false;
  for(const auto& source:sources){
   const auto* canvas=source.canvas;
   if(!canvas||(source.role!=Role::Color&&source.role!=Role::Data&&source.role!=Role::PrivateFont)||canvas->width<1||canvas->height<1||canvas->width>2048||canvas->height>2048)return reject(error,"Invalid original source extent or role");
   const size_t bytes=size_t(canvas->width)*size_t(canvas->height)*4;
   if(canvas->pixels.size()!=bytes||bytes>byteLimit-total)return reject(error,"Immutable source byte budget exceeds font24MiB/legacy32MiB or span mismatch");
   total+=bytes;hasPrivate|=source.role==Role::PrivateFont;
   dims.push_back({canvas->width,canvas->height,source.role==Role::PrivateFont});
  }
  if(!fontFields){
   if(hasPrivate)return reject(error,"Private font asset without font metadata");
   Registry empty;*this=std::move(empty);error.clear();return true;
  }
  if(!hasFonts||!hasAliases||version<13)return reject(error,"Web fonts require paired source13 fields");
  // Snapshot the two original fields once. Reuse the ACTUAL source font parser
  // against the bounded snapshot rather than invoking authored getters twice.
  Value rawFonts(c,JS_GetPropertyStr(c,web,"fonts"));Value rawAliases(c,JS_GetPropertyStr(c,web,"fontFamilies"));
  if(JS_IsException(rawFonts.v)||JS_IsException(rawAliases.v)){discard_exception(c);return reject(error,"Web font field getter failed");}
  if(!JS_IsArray(c,rawFonts.v)||!JS_IsObject(rawAliases.v)||JS_IsArray(c,rawAliases.v))return reject(error,"Invalid font arrays/alias map");
  Value snapshot(c,JS_NewObject(c));
  if(JS_IsException(snapshot.v)||JS_DefinePropertyValueStr(c,snapshot.v,"fonts",JS_DupValue(c,rawFonts.v),JS_PROP_C_W_E)<0){discard_exception(c);return reject(error,"Font metadata snapshot failed");}
  std::vector<liveshell_layers::Font> parsed;
  const bool unicode=version>=liveshell_content::webUnicodeFontManifestVersion;
  if(!liveshell_text_content::readFonts(c,snapshot.v,version,dims,parsed,error,unicode)){discard_exception(c);return false;}
  Registry candidate;candidate.fonts_.reserve(parsed.size());std::vector<bool> sourceUsed(sources.size(),false),fontUsed(parsed.size(),false);
  for(const auto& font:parsed){
   if(font.em<1)return reject(error,"Private font em must be1..2048");
   const auto* canvas=sources[size_t(font.asset)].canvas;
   std::vector<web_font_run::Glyph> glyphs(font.glyphs.size());
   for(size_t i=0;i<font.glyphs.size();++i){const auto& g=font.glyphs[i];glyphs[i]={g.code,{g.x,g.y,g.width,g.height},g.bearingX,g.bearingY,g.advance};}
   web_font_run::Font checked;const char* reason=nullptr;
   if(!web_font_run::make_font({{canvas->pixels.data(),canvas->pixels.size(),canvas->width,canvas->height},font.em,glyphs.data(),font.glyphs.size()},checked,reason))return reject(error,reason?reason:"Private font validation failed");
   for(const auto& g:font.glyphs){
    if(!g.width)continue;
    if(g.width<32||g.height<32)return reject(error,"Private glyph requires16px transparent gutter");
    const auto& ink=checked.glyph(g.code)->ink;
    if(ink.width&&(ink.x-g.x<16||ink.y-g.y<16||g.x+g.width-(ink.x+ink.width)<16||g.y+g.height-(ink.y+ink.height)<16))return reject(error,"Private glyph ink touches16px gutter");
   }
   sourceUsed[size_t(font.asset)]=true;candidate.fonts_.push_back(std::move(checked));
  }
  Names names(c);if(!names.get(rawAliases.v)||names.size>16)return reject(error,"Font alias limit or key inspection");
  for(uint32_t i=0;i<names.size;++i){
   Value key(c,JS_AtomToValue(c,names.data[i].atom));std::string text;
   if(!string(c,key.v,128,text)||text.empty()||canonical(text)!=text)return reject(error,"Font alias must be canonical printable ASCII");
   Value index(c,JS_GetProperty(c,rawAliases.v,names.data[i].atom));double n=0;
   if(!JS_IsNumber(index.v)||JS_ToFloat64(c,&n,index.v)!=0||!std::isfinite(n)||n<0||n>=double(parsed.size())||n!=std::floor(n))return reject(error,"Font alias index must be exact and in range");
   if(!candidate.aliases_.emplace(text,size_t(n)).second)return reject(error,"Duplicate font alias");
   fontUsed[size_t(n)]=true;
  }
  for(size_t i=0;i<sources.size();++i)if(sources[i].role==Role::PrivateFont&&!sourceUsed[i])return reject(error,"Unreferenced private font asset");
  for(bool used:fontUsed)if(!used)return reject(error,"Unreferenced private font metadata");
  *this=std::move(candidate);error.clear();return true;
 }
 Result resolve(JSContext* c,JSValueConst request,const char* text,size_t size,double fontSize,web_font_run::Run& out,std::string& error)const {
  using namespace detail;
  if(!strict_request(c,request)){error="Invalid font request own keys";return Result::Invalid;}
  Value families(c,JS_GetPropertyStr(c,request,"families"));Value regular(c,JS_GetPropertyStr(c,request,"regular"));
  if(JS_IsException(families.v)||JS_IsException(regular.v)){discard_exception(c);error="Font request getter failed";return Result::Invalid;}
  size_t count=0;if(!length(c,families.v,8,count)||!JS_IsBool(regular.v)){error="Font request families/regular types";return Result::Invalid;}
  std::array<std::string,8> names;
  for(size_t i=0;i<count;++i){Value raw(c,JS_GetPropertyUint32(c,families.v,uint32_t(i)));std::string value;if(!string(c,raw.v,256,value)){error="Invalid primitive ASCII query family";return Result::Invalid;}names[i]=canonical(value);}
  if(!std::isfinite(fontSize)||fontSize<=0||fontSize>256||(!text&&size)){error="Invalid raster size or text span";return Result::Invalid;}
  if(!JS_ToBool(c,regular.v)){error.clear();return Result::Bitmap;}
  web_font_run::Codepoints decoded;
  if(!web_font_run::decode(text,size,decoded)){error.clear();return Result::Bitmap;}
  for(size_t i=0;i<count;++i){
   if(names[i].empty())continue;
   const auto found=aliases_.find(names[i]);if(found==aliases_.end())continue;
   const auto& font=fonts_[found->second];
   web_font_run::Run candidate;const char* reason=nullptr;const auto status=web_font_run::layout(font,decoded,fontSize,candidate,reason);
   if(status==web_font_run::Status::Unsupported)continue;
   if(status!=web_font_run::Status::Ready){error=reason?reason:"Invalid provided-font run";return Result::Invalid;}
   out=candidate;error.clear();return Result::Provided;
  }
  error.clear();return Result::Bitmap;
 }
};
} // namespace web_font_registry
