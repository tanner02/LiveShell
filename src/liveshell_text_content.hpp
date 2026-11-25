// Strict version11 source-font/text manifest fields. No rasterizer or script eval.
#pragma once
#include "liveshell_content.hpp"
#include "liveshell_layers.hpp"
extern "C" {
#include "quickjs.h"
}
#include <initializer_list>
#include <cstring>
#include <limits>

namespace liveshell_text_content {
struct Asset { int width=0,height=0; bool color=true; }; // ORIGINAL stored extent.
namespace detail {
struct Value {
 JSContext* context;JSValue value;
 Value(JSContext* c,JSValue v):context(c),value(v){}
 ~Value(){JS_FreeValue(context,value);}
 Value(const Value&)=delete;Value& operator=(const Value&)=delete;
};
class Reader {
 JSContext* c_;std::string& error_;
public:
 Reader(JSContext* c,std::string& error):c_(c),error_(error){}
 bool fail(const char* why){error_=std::string("text manifest: ")+why;return false;}
 bool present(JSValueConst object,const char* key){Value v(c_,JS_GetPropertyStr(c_,object,key));return !JS_IsUndefined(v.value);}
 bool keys(JSValueConst object,std::initializer_list<const char*> allowed){
  if(!JS_IsObject(object)||JS_IsArray(c_,object))return fail("expected strict object");
  JSPropertyEnum* names=nullptr;uint32_t count=0;
  if(JS_GetOwnPropertyNames(c_,&names,&count,object,JS_GPN_STRING_MASK|JS_GPN_SYMBOL_MASK)!=0)return fail("object keys");
  bool valid=count==allowed.size();
  for(uint32_t i=0;i<count&&valid;++i){
   Value key(c_,JS_AtomToString(c_,names[i].atom));size_t size=0;const char* bytes=JS_ToCStringLen(c_,&size,key.value);bool found=false;
   if(bytes){for(const char* candidate:allowed)if(size==std::strlen(candidate)&&std::memcmp(bytes,candidate,size)==0){found=true;break;}}
   JS_FreeCString(c_,bytes);valid=found;
  }
  if(names)JS_FreePropertyEnum(c_,names,count);
  return valid||fail("unknown or missing object key");
 }
 bool array(JSValueConst object,uint32_t limit,uint32_t& length){
  if(!JS_IsArray(c_,object))return fail("expected array");
  Value value(c_,JS_GetPropertyStr(c_,object,"length"));double n=0;
  if(!JS_IsNumber(value.value)||JS_ToFloat64(c_,&n,value.value)!=0||!std::isfinite(n)||n<0||n>limit||n!=std::floor(n))return fail("array limit");
  length=static_cast<uint32_t>(n);return true;
 }
 bool number(JSValueConst object,const char* key,double low,double high,double& out){
  Value value(c_,JS_GetPropertyStr(c_,object,key));double n=0;
  if(!JS_IsNumber(value.value)||JS_ToFloat64(c_,&n,value.value)!=0||!std::isfinite(n)||n<low||n>high)return fail("expected finite numeric metric");
  out=n;return true;
 }
 bool integer(JSValueConst object,const char* key,int low,int high,int& out){
  double n=0;if(!number(object,key,low,high,n)||n!=std::floor(n))return fail("expected exact integer");out=static_cast<int>(n);return true;
 }
 bool string(JSValueConst object,const char* key,size_t limit,std::string& out,bool ascii){
  Value value(c_,JS_GetPropertyStr(c_,object,key));if(!JS_IsString(value.value))return fail("expected primitive string");
  size_t size=0;const char* bytes=JS_ToCStringLen(c_,&size,value.value);if(!bytes)return fail("string allocation");
  bool valid=size<=limit;
  if(ascii)for(size_t i=0;i<size&&valid;++i){const auto byte=static_cast<unsigned char>(bytes[i]);valid=byte>=32&&byte<=126;}
  if(valid)out.assign(bytes,size);JS_FreeCString(c_,bytes);return valid||fail("text length or printable ASCII");
 }
 bool fonts(JSValueConst scene,int version,const std::vector<Asset>& assets,std::vector<liveshell_layers::Font>& out,bool unicode){
  Value raw(c_,JS_GetPropertyStr(c_,scene,"fonts"));
  if(JS_IsUndefined(raw.value)){out.clear();return true;}
  if(version<11)return fail("fonts require wallpaper version11");
  uint32_t count=0;if(!array(raw.value,16,count))return false;std::vector<liveshell_layers::Font> candidate;candidate.reserve(count);
  for(uint32_t i=0;i<count;++i){
   Value item(c_,JS_GetPropertyUint32(c_,raw.value,i));liveshell_layers::Font f;
   if(!keys(item.value,{"asset","atlasWidth","atlasHeight","em","ascent","descent","glyphs"})||
      !integer(item.value,"asset",0,1023,f.asset)||size_t(f.asset)>=assets.size()||!assets[size_t(f.asset)].color)return fail("invalid color font atlas asset");
   if(!integer(item.value,"atlasWidth",1,2048,f.atlasWidth)||!integer(item.value,"atlasHeight",1,2048,f.atlasHeight)||
      f.atlasWidth!=assets[size_t(f.asset)].width||f.atlasHeight!=assets[size_t(f.asset)].height)return fail("font atlas dimensions must match original asset");
   if(!number(item.value,"em",0,2048,f.em)||f.em<=0||!number(item.value,"ascent",0,4096,f.ascent)||!number(item.value,"descent",0,4096,f.descent))return fail("font metrics");
   Value glyphs(c_,JS_GetPropertyStr(c_,item.value,"glyphs"));uint32_t length=0;
   if(!array(glyphs.value,unicode?liveshell_text::maxUnicodeGlyphs:liveshell_text::maxAsciiGlyphs,length))return false;
   f.glyphs.reserve(length);
   for(uint32_t j=0;j<length;++j){
    Value itemGlyph(c_,JS_GetPropertyUint32(c_,glyphs.value,j));liveshell_text::Glyph g;int code=0;
    if(!keys(itemGlyph.value,{"code","x","y","width","height","bearingX","bearingY","advance"})||
       !integer(itemGlyph.value,"code",32,unicode?0x10ffff:126,code)||!integer(itemGlyph.value,"x",0,2048,g.x)||!integer(itemGlyph.value,"y",0,2048,g.y)||
       !integer(itemGlyph.value,"width",0,2048,g.width)||!integer(itemGlyph.value,"height",0,2048,g.height)||
       !number(itemGlyph.value,"bearingX",-4096,4096,g.bearingX)||!number(itemGlyph.value,"bearingY",-4096,4096,g.bearingY)||!number(itemGlyph.value,"advance",0,4096,g.advance))return false;
    g.code=static_cast<unsigned>(code);f.glyphs.push_back(g);
   }
   if(!unicode){
    liveshell_text::Options options;options.boxWidth=options.boxHeight=1;options.fontSizePx=1;
    liveshell_mesh2d::Mesh unused;const char* reason=nullptr;
    if(!liveshell_text::layout(f.view(),options,nullptr,0,unused,reason)){error_=reason?reason:"invalid font layout metadata";return false;}
   }
   candidate.push_back(std::move(f));
  }
  out.swap(candidate);return true;
 }
 bool layer(JSValueConst source,int version,const std::vector<liveshell_layers::Font>& fonts,liveshell_layers::Layer& out,bool unicode){
  bool textFields=false;for(const char* key:{"text","fontSizePx","textPadding","textHorizontal","textVertical"})textFields|=present(source,key);
  const bool widthLimit=present(source,"textMaxWidth"),rowLimit=present(source,"textMaxRows"),ellipsisField=present(source,"textEllipsis");
  const bool hasAnchor=present(source,"textAnchor");
  if(hasAnchor&&version<liveshell_content::textAnchorManifestVersion)return fail("text anchors require wallpaper version 130");
  const bool lineLimits=widthLimit||rowLimit||ellipsisField;
  if(lineLimits&&version<liveshell_content::textLineLimitsManifestVersion)return fail("text line limits require wallpaper version125");
  textFields|=lineLimits||hasAnchor;
  const bool hasFont=present(source,"font");
  if(version<11&&(hasFont||textFields))return fail("font/text fields require wallpaper version11");
  int font=-1;if(hasFont&&!integer(source,"font",-1,15,font))return false;
  if(font<0){if(textFields)return fail("text fields require a font");out.font=-1;out.text.clear();return true;}
  if(size_t(font)>=fonts.size())return fail("layer font index");
  std::string text,horizontal,vertical;double size=0,padding=0;
  if(!string(source,"text",liveshell_text::maxTextScalars*(unicode?4:1),text,!unicode)||!number(source,"fontSizePx",0,2048,size)||size<=0||
     !number(source,"textPadding",0,std::numeric_limits<double>::max(),padding)||
     !string(source,"textHorizontal",6,horizontal,false)||!string(source,"textVertical",6,vertical,false))return fail("invalid required text fields");
  if(unicode&&!liveshell_text::hasGlyphs(fonts[font].view(),text.data(),text.size(),true))
   return fail("initial text requires up to 128 single-line Unicode scalars with mapped glyphs");
  liveshell_text::Horizontal h;liveshell_text::Vertical v;
  if(horizontal=="left")h=liveshell_text::Horizontal::Left;else if(horizontal=="center")h=liveshell_text::Horizontal::Center;else if(horizontal=="right")h=liveshell_text::Horizontal::Right;else return fail("text horizontal alignment");
  if(vertical=="top")v=liveshell_text::Vertical::Top;else if(vertical=="center")v=liveshell_text::Vertical::Center;else if(vertical=="bottom")v=liveshell_text::Vertical::Bottom;else return fail("text vertical alignment");
  if(hasAnchor){
   std::string anchor;
   if(!string(source,"textAnchor",11,anchor,true)||!liveshell_text::parseAnchor(anchor,out.textAnchor))
    return fail("invalid text anchor");
  }
  double maxWidth=0;int maxRows=0;
  Value ellipsis(c_,JS_GetPropertyStr(c_,source,"textEllipsis"));
  if((widthLimit&&(!number(source,"textMaxWidth",0,1e6,maxWidth)||maxWidth<=0))||
     (rowLimit&&!integer(source,"textMaxRows",1,int(liveshell_text::maxTextScalars),maxRows))||
     (ellipsisField&&!JS_IsBool(ellipsis.value)))return fail("invalid text line limits");
  out.font=font;out.text=std::move(text);out.fontSizePx=size;out.textPadding=padding;out.textHorizontal=h;out.textVertical=v;
  out.textMaxWidth=maxWidth;out.textMaxRows=size_t(maxRows);out.textEllipsis=ellipsisField&&JS_ToBool(c_,ellipsis.value);
  return true;
 }
};
} // namespace detail
inline bool readFonts(JSContext* context,JSValueConst scene,int version,const std::vector<Asset>& assets,std::vector<liveshell_layers::Font>& result,std::string& error,bool unicode=false){return detail::Reader(context,error).fonts(scene,version,assets,result,unicode);}
inline bool readLayer(JSContext* context,JSValueConst source,int version,const std::vector<liveshell_layers::Font>& fonts,liveshell_layers::Layer& result,std::string& error,bool unicode=false){return detail::Reader(context,error).layer(source,version,fonts,result,unicode);}
} // namespace liveshell_text_content
