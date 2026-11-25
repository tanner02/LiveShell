// Borrowed immutable font atlas pixels and single-line glyph layout.
#pragma once
#include "liveshell_text_utf8.hpp"
#include <array>
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>
namespace web_font_run {
inline constexpr size_t max_glyphs=512;
using liveshell_text_utf8::max_run_length;
struct Rect {int x=0,y=0,width=0,height=0;};
struct Glyph {unsigned code=0;Rect rect;double bearingX=0,bearingY=0,advance=0;};
struct Atlas {const uint8_t* rgba=nullptr;size_t bytes=0;int width=0,height=0;};
struct FontInput {Atlas atlas;double em=0;const Glyph* glyphs=nullptr;size_t count=0;};
struct CheckedGlyph {Glyph glyph;Rect ink;};
struct Metrics {double width=0,left=0,right=0,ascent=0,descent=0;bool hasInk=false;};
struct Placement {Rect rect;double left=0,top=0,right=0,bottom=0;};
enum class Status {Ready,Unsupported,Invalid};
using liveshell_text_utf8::Codepoints;
using liveshell_text_utf8::decode;
using liveshell_text_utf8::single_line_scalar;
class Font;class Run;
bool make_font(const FontInput&,Font&,const char*&);
Status layout(const Font&,const Codepoints&,double,Run&,const char*&);
class Font {
 Atlas atlas_;double em_=0;bool valid_=false;
 std::vector<CheckedGlyph> glyphs_;std::array<int,95> lookup_{};
 friend bool make_font(const FontInput&,Font&,const char*&);
 friend Status layout(const Font&,const Codepoints&,double,Run&,const char*&);
public:
 const CheckedGlyph* glyph(unsigned c)const {
  if(!valid_||!single_line_scalar(c))return nullptr;
  if(c<=126)return lookup_[c-32]<0?nullptr:&glyphs_[size_t(lookup_[c-32])];
  const auto it=std::lower_bound(glyphs_.begin(),glyphs_.end(),c,
      [](const CheckedGlyph& glyph,unsigned code){return glyph.glyph.code<code;});
  return it!=glyphs_.end()&&it->glyph.code==c?&*it:nullptr;
 }
 double em()const{return em_;}size_t glyph_count()const{return glyphs_.size();}
};
class Run {
 Atlas atlas_;double scale_=0;size_t count_=0;bool valid_=false;Metrics metrics_;
 std::array<Placement,max_run_length> placements_{};
 friend Status layout(const Font&,const Codepoints&,double,Run&,const char*&);
public:
 const Metrics& metrics()const{return metrics_;}size_t placement_count()const{return count_;}
 const Placement* placements()const{return placements_.data();}
 // Scalar coverage only: no paint, global alpha, transform or composite.
 double coverage(double x,double y)const {
  if(!valid_||!std::isfinite(x)||!std::isfinite(y))return 0;
  double maximum=0;
  for(size_t i=0;i<count_;i++){
   const auto& p=placements_[i];if(x<p.left||x>=p.right||y<p.top||y>=p.bottom)continue;
   const double u=std::clamp((x-p.left)/scale_,0.,double(p.rect.width))-.5,v=std::clamp((y-p.top)/scale_,0.,double(p.rect.height))-.5;
   const int ix=int(std::floor(u)),iy=int(std::floor(v));const double fx=u-ix,fy=v-iy;
   const auto pixel=[&](int xx,int yy){xx=std::clamp(xx,0,p.rect.width-1);yy=std::clamp(yy,0,p.rect.height-1);return atlas_.rgba[(size_t(p.rect.y+yy)*size_t(atlas_.width)+size_t(p.rect.x+xx))*4+3]/255.;};
   const double a=pixel(ix,iy)*(1-fx)*(1-fy)+pixel(ix+1,iy)*fx*(1-fy)+pixel(ix,iy+1)*(1-fx)*fy+pixel(ix+1,iy+1)*fx*fy;
   maximum=std::max(maximum,std::clamp(a,0.,1.));
  }
  return maximum;
 }
};
namespace detail {
inline bool coordinate(double x){return std::isfinite(x)&&std::abs(x)<=1e9;}
inline bool reject(const char*& error,const char* reason){error=reason;return false;}
}
// Caller guarantees all non-null input spans readable and atlas pixels immutable
// for the lifetime of Font/Run. No pointer probing or large pixel copy occurs.
inline bool make_font(const FontInput& input,Font& out,const char*& error){
 const auto& a=input.atlas;
 if(a.width<1||a.height<1||a.width>2048||a.height>2048||!a.rgba||a.bytes!=size_t(a.width)*size_t(a.height)*4||a.bytes>(16u<<20)||!std::isfinite(input.em)||input.em<=0||input.em>2048||input.count>max_glyphs||(!input.glyphs&&input.count))return detail::reject(error,"Invalid atlas/font span or extent");
 Font candidate;candidate.atlas_=a;candidate.em_=input.em;candidate.glyphs_.resize(input.count);candidate.lookup_.fill(-1);
 for(size_t i=0;i<input.count;i++){
  const auto& g=input.glyphs[i];const auto& r=g.rect;
  if(!single_line_scalar(g.code)||r.x<0||r.y<0||r.width<0||r.height<0||r.x>a.width||r.y>a.height||r.width>a.width-r.x||r.height>a.height-r.y||(r.width==0)!=(r.height==0)||!std::isfinite(g.bearingX)||std::abs(g.bearingX)>4096||!std::isfinite(g.bearingY)||std::abs(g.bearingY)>4096||!std::isfinite(g.advance)||g.advance<0||g.advance>4096)return detail::reject(error,"Invalid glyph metadata");
  for(size_t j=0;j<i;j++){const auto& b=input.glyphs[j].rect;if(r.width&&b.width&&r.x<b.x+b.width&&b.x<r.x+r.width&&r.y<b.y+b.height&&b.y<r.y+r.height)return detail::reject(error,"Overlapping atlas glyph rectangles");}
  candidate.glyphs_[i].glyph=g;
 }
 for(size_t i=0;i<a.bytes;i+=4)if(a.rgba[i]!=255||a.rgba[i+1]!=255||a.rgba[i+2]!=255)return detail::reject(error,"Atlas RGB must be white");
 for(size_t i=0;i<input.count;i++){
  const auto& r=input.glyphs[i].rect;int left=r.width,top=r.height,right=0,bottom=0;bool ink=false;
  for(int y=0;y<r.height;y++)for(int x=0;x<r.width;x++)if(a.rgba[(size_t(r.y+y)*size_t(a.width)+size_t(r.x+x))*4+3]){ink=true;left=std::min(left,x);top=std::min(top,y);right=std::max(right,x+1);bottom=std::max(bottom,y+1);}
  if(ink)candidate.glyphs_[i].ink={r.x+left,r.y+top,right-left,bottom-top};
 }
 auto& glyphs=candidate.glyphs_;
 std::sort(glyphs.begin(),glyphs.end(),[](const CheckedGlyph& a,const CheckedGlyph& b){return a.glyph.code<b.glyph.code;});
 for(size_t i=0;i<glyphs.size();++i){
  const unsigned code=glyphs[i].glyph.code;
  if(i&&glyphs[i-1].glyph.code==code)return detail::reject(error,"Duplicate glyph metadata");
  if(code<=126)candidate.lookup_[code-32]=int(i);
 }
 candidate.valid_=true;out=std::move(candidate);error=nullptr;return true;
}
inline Status layout(const Font& font,const Codepoints& text,double fontSize,Run& out,const char*& error){
 if(!font.valid_||!std::isfinite(fontSize)||fontSize<=0||fontSize>256){error="Invalid font or raster size";return Status::Invalid;}
 if(text.count>max_run_length){error="Run exceeds 128 glyphs";return Status::Unsupported;}
 std::array<const CheckedGlyph*,max_run_length> glyphs;
 for(size_t i=0;i<text.count;++i){
  glyphs[i]=font.glyph(text.values[i]);
  if(!glyphs[i]){error="Whole run requires mapped glyphs";return Status::Unsupported;}
 }
 Run candidate;candidate.atlas_=font.atlas_;candidate.scale_=fontSize/font.em_;
 if(!std::isfinite(candidate.scale_)||candidate.scale_<=0){error="Unrepresentable font scale";return Status::Invalid;}
 const double scale=candidate.scale_;double pen=0,inkLeft=0,inkRight=0,inkTop=0,inkBottom=0;
 for(size_t i=0;i<text.count;i++){
  const auto* checked=glyphs[i];
  const auto& g=checked->glyph;const auto& r=g.rect;
  const double advance=g.advance*scale;
  if(!detail::coordinate(advance)||!detail::coordinate(pen+advance)){error="Run advance limit";return Status::Invalid;}
  if(r.width){
   const double bx=g.bearingX*scale,by=g.bearingY*scale,width=r.width*scale,height=r.height*scale;
   for(double c:{bx,by,width,height})if(!detail::coordinate(c)){error="Scaled glyph metric limit";return Status::Invalid;}
   Placement p;p.rect=r;p.left=pen+bx;p.top=-by;p.right=p.left+width;p.bottom=p.top+height;
   for(double c:{p.left,p.top,p.right,p.bottom})if(!detail::coordinate(c)){error="Glyph geometry limit";return Status::Invalid;}
   candidate.placements_[candidate.count_++]=p;
   const auto& ink=checked->ink;if(ink.width){
    const double left=p.left+(ink.x-r.x)*scale,top=p.top+(ink.y-r.y)*scale,right=left+ink.width*scale,bottom=top+ink.height*scale;
    for(double c:{left,top,right,bottom})if(!detail::coordinate(c)){error="Ink geometry limit";return Status::Invalid;}
    if(!candidate.metrics_.hasInk){inkLeft=left;inkRight=right;inkTop=top;inkBottom=bottom;candidate.metrics_.hasInk=true;}
    else{inkLeft=std::min(inkLeft,left);inkRight=std::max(inkRight,right);inkTop=std::min(inkTop,top);inkBottom=std::max(inkBottom,bottom);}
   }
  }
  pen+=advance;
 }
 candidate.metrics_.width=pen;if(candidate.metrics_.hasInk){candidate.metrics_.left=-inkLeft;candidate.metrics_.right=inkRight;candidate.metrics_.ascent=-inkTop;candidate.metrics_.descent=inkBottom;}
 candidate.valid_=true;out=candidate;error=nullptr;return Status::Ready;
}
inline Status layout(const Font& font,const char* text,size_t size,double fontSize,Run& out,const char*& error){
 if(!text&&size){error="Null text span";return Status::Invalid;}
 Codepoints decoded;
 if(!decode(text,size,decoded)){error="Unsupported text encoding or run length";return Status::Unsupported;}
 return layout(font,decoded,fontSize,out,error);
}
} // namespace web_font_run
