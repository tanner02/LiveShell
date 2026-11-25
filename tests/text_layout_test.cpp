#include "../src/liveshell_text.hpp"
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <string>
#include <vector>
using namespace liveshell_text;
using liveshell_mesh2d::Mesh;
static unsigned checks=0;
static void check(bool ok,const char* why){++checks;if(!ok){std::fprintf(stderr,"FAIL %s\n",why);std::abort();}}
static bool same(const Mesh&a,const Mesh&b){
 if(a.indices!=b.indices||a.vertices.size()!=b.vertices.size())return false;
 for(std::size_t i=0;i<a.vertices.size();++i){const auto& x=a.vertices[i];const auto& y=b.vertices[i];if(x.x!=y.x||x.y!=y.y||x.u!=y.u||x.v!=y.v)return false;}return true;
}
static void vertex(const Mesh&m,std::size_t i,double x,double y,double u,double v){
 check(i<m.vertices.size(),"golden vertex exists");const auto& a=m.vertices[i];
 check(a.x==x&&a.y==y&&a.u==u&&a.v==v,"hand-authored position/UV golden");
}
static std::vector<Glyph> glyphs(){return {{65,2,1,4,6,1,5,6},{66,10,2,3,4,-1,3,5},{32,0,0,0,0,0,0,3}};}
static Font font(const std::vector<Glyph>&g){return {32,16,8,6,2,g.data(),g.size()};}
static Options options(){return {40,24,2,8,Horizontal::Left,Vertical::Top};}
static Mesh sentinel(){return {{{123,456,.25,.5}}, {0,0,0}};}
int main(){
 auto g=glyphs();auto f=font(g);auto o=options();const char* error="old";Mesh out;
 check(layout(f,o,"A B",3,out,error)&&!error,"base layout");
 check(out.vertices.size()==8&&out.indices==std::vector<uint32_t>({0,1,2,0,2,3,4,5,6,4,6,7}),"text-order CCW indices/space has no quad");
 vertex(out,0,-17,3,.0625,.4375);vertex(out,1,-13,3,.1875,.4375);
 vertex(out,2,-13,9,.1875,.0625);vertex(out,3,-17,9,.0625,.0625);
 vertex(out,4,-10,3,.3125,.375);vertex(out,5,-7,3,.40625,.375);
 vertex(out,6,-7,7,.40625,.125);vertex(out,7,-10,7,.3125,.125);
 const auto glyphBytes=g; // Layout must never edit atlas/metric descriptors.
 o.horizontal=Horizontal::Center;o.vertical=Vertical::Center;
 check(layout(f,o,"A B",3,out,error),"center alignment");
 vertex(out,0,-6,-3,.0625,.4375);vertex(out,6,4,1,.40625,.125);
 o.horizontal=Horizontal::Right;o.vertical=Vertical::Bottom;
 check(layout(f,o,"A B",3,out,error),"right bottom alignment");
 vertex(out,0,5,-9,.0625,.4375);vertex(out,6,15,-5,.40625,.125);
 o=options();o.fontSizePx=16;
 check(layout(f,o,"A B",3,out,error),"2x size/em scale");
 vertex(out,0,-16,-4,.0625,.4375);vertex(out,6,4,4,.40625,.125);
 o.horizontal=Horizontal::Center;o.vertical=Vertical::Center;
 check(layout(f,o,"A B",3,out,error),"scaled center");
 vertex(out,0,-12,-6,.0625,.4375);vertex(out,6,8,2,.40625,.125);
 o=options();check(layout(f,o,"AB",2,out,error),"unspaced");vertex(out,4,-13,3,.3125,.375);
 check(layout(f,o," A",2,out,error),"leading space advance");vertex(out,0,-14,3,.0625,.4375);
 check(layout(f,o,"   ",3,out,error)&&out.vertices.empty()&&out.indices.empty(),"space-only no geometry");
 out=sentinel();check(layout(f,o,nullptr,0,out,error)&&out.vertices.empty()&&out.indices.empty(),"empty text replaces old geometry");
 auto zero=g;zero[0].width=0;auto zf=font(zero);
 check(layout(zf,o,"AB",2,out,error)&&out.vertices.size()==4,"zero-width glyph still advances");vertex(out,0,-13,3,.3125,.375);
 zero=g;zero[0].height=0;zf=font(zero);
 check(layout(zf,o,"AB",2,out,error)&&out.vertices.size()==4,"zero-height glyph still advances");
 auto edge=g;edge[0].x=28;edge[0].y=10;auto ef=font(edge);
 check(layout(ef,o,"A",1,out,error),"atlas boundary rectangle");vertex(out,2,-13,9,1,.625);
 for(const std::size_t n:{0u,1u,2u,17u,128u}){
  const std::string text(n,'A');o=options();o.boxWidth=2048;
  check(layout(f,o,text.data(),text.size(),out,error),"bounded lengths");
  check(out.vertices.size()==4*n&&out.indices.size()==6*n,"bounded exact mesh sizes");
  if(n){check(out.indices.back()==4*n-1,"last index in bounds");
   check(out.vertices[(n-1)*4].x==-1021+double(n-1)*6,"constant advance spacing");}
 }
 check(g[0].x==glyphBytes[0].x&&g[0].bearingX==glyphBytes[0].bearingX&&g[1].advance==glyphBytes[1].advance,"input metrics unchanged");
 std::vector<Glyph> complete;std::string allCharacters;
 for(unsigned code=32;code<=126;++code){complete.push_back({code,0,0,1,1,0,1,1});allCharacters.push_back(static_cast<char>(code));}
 o=options();o.boxWidth=2048;
 check(layout(font(complete),o,allCharacters.data(),allCharacters.size(),out,error)&&out.vertices.size()==380&&out.indices.size()==570,"all95 unique printable glyphs accepted");
 // Every invalid case starts with and must preserve distinguishable prior mesh.
 auto reject=[&](const Font& bad,const Options& opts,const char* text,std::size_t length,bool unicode=false){
  auto mesh=sentinel();const auto previous=mesh;const char* why=nullptr;
  check(!layout(bad,opts,text,length,mesh,why,unicode)&&why,"invalid input rejected with reason");check(same(mesh,previous),"invalid input preserves prior mesh");
 };
 o=options();const double nan=std::numeric_limits<double>::quiet_NaN(),inf=std::numeric_limits<double>::infinity();
 for(int v:{0,-1,2049}){auto bad=f;bad.atlasWidth=v;reject(bad,o,"A",1);bad=f;bad.atlasHeight=v;reject(bad,o,"A",1);}
 for(double v:{0.,-1.,2049.,nan,inf}){auto bad=f;bad.em=v;reject(bad,o,"A",1);}
 for(double v:{-1.,4097.,nan,inf}){auto bad=f;bad.ascent=v;reject(bad,o,"A",1);bad=f;bad.descent=v;reject(bad,o,"A",1);}
 {auto bad=f;bad.glyphs=nullptr;reject(bad,o,"A",1);bad=f;bad.glyphCount=96;reject(bad,o,"A",1);}
 for(int field=0;field<4;field++)for(int value:{-1,4096,std::numeric_limits<int>::max()}){
  auto badg=g;int* p=field==0?&badg[0].x:field==1?&badg[0].y:field==2?&badg[0].width:&badg[0].height;*p=value;
  reject(font(badg),o,"A",1);
 }
 for(unsigned code:{0u,31u,127u,999u}){auto badg=g;badg[0].code=code;reject(font(badg),o,"A",1);}
 {auto badg=g;badg[1].code=65;reject(font(badg),o,"A",1);}
 for(int field=0;field<3;field++)for(double v:{-4097.,4097.,nan,inf}){
  auto badg=g;double* p=field==0?&badg[0].bearingX:field==1?&badg[0].bearingY:&badg[0].advance;*p=v;reject(font(badg),o,"A",1);
 }
 {auto badg=g;badg[0].advance=-1;reject(font(badg),o,"A",1);}
 // An invalid unused glyph must not evade complete-font validation.
 {auto badg=g;badg[1].width=999;reject(font(badg),o,"A",1);}
 reject(f,o,nullptr,1);const char nul[]{'A',0,'B'},lf[]{'A','\n','B'},hi[]{char(128)};
 reject(f,o,nul,3);reject(f,o,lf,3);reject(f,o,hi,1);reject(f,o,"C",1);
 const std::string longText(129,'A');reject(f,o,longText.data(),longText.size());
 for(int field=0;field<4;field++)for(double v:{-1.,nan,inf}){
  auto bad=o;double* p=field==0?&bad.boxWidth:field==1?&bad.boxHeight:field==2?&bad.padding:&bad.fontSizePx;*p=v;reject(f,bad,"A",1);
 }
 {auto bad=o;bad.boxWidth=0;reject(f,bad,"A",1);bad=o;bad.boxHeight=1000001;reject(f,bad,"A",1);
  bad=o;bad.fontSizePx=0;reject(f,bad,"A",1);bad=o;bad.fontSizePx=2049;reject(f,bad,"A",1);
  bad=o;bad.padding=13;reject(f,bad,"A",1);bad=o;bad.horizontal=static_cast<Horizontal>(99);reject(f,bad,"A",1);
  bad=o;bad.vertical=static_cast<Vertical>(99);reject(f,bad,"A",1);}
 {auto bad=f;bad.em=std::numeric_limits<double>::denorm_min();reject(bad,o,"A",1);
  bad=f;bad.ascent=1e300;reject(bad,o,"A",1);}
 Font empty{1,1,1,0,0,nullptr,0};check(layout(empty,o,nullptr,0,out,error)&&out.vertices.empty(),"zero-glyph font supports empty text");
 {auto bad=empty;bad.em=1e-300;reject(bad,o,nullptr,0);}
 // Root-approved overflow policy: negative free space aligns without clipping.
 o=options();o.boxWidth=8;o.boxHeight=8;o.padding=0;o.horizontal=Horizontal::Center;o.vertical=Vertical::Center;
 check(layout(f,o,"A B",3,out,error),"advance wider than box remains valid");vertex(out,0,-6,-3,.0625,.4375);
 o=options();o.boxHeight=4;o.padding=0;o.vertical=Vertical::Bottom;
 check(layout(f,o,"A",1,out,error),"line box taller than inner box remains valid");vertex(out,0,-19,-1,.0625,.4375);

 o=options();
 const std::string accented="\xc3\xa9",han="\xe4\xb8\xad",supplementary="\xf4\x8f\xbf\xbf";
 const auto mixed=accented+"A"+han+supplementary;
 auto unicodeGlyphs=g;
 unicodeGlyphs.push_back({0x10ffff,20,4,1,2,0,2,3});
 unicodeGlyphs.push_back({0x4e2d,18,2,2,3,0,2,4});
 unicodeGlyphs.push_back({0xe9,16,0,2,2,0,2,2});
 const auto unicodeFont=font(unicodeGlyphs);
 check(validString(mixed.data(),mixed.size(),true)&&!validString(mixed.data(),mixed.size(),false),
       "Unicode validation is opt-in");
 check(hasGlyphs(unicodeFont,mixed.data(),mixed.size(),true)&&!hasGlyphs(f,mixed.data(),mixed.size(),true),
       "full run requires every codepoint");
 check(layout(unicodeFont,o,mixed.data(),mixed.size(),out,error,true)&&out.vertices.size()==16,
       "mixed-width UTF-8 resolves unsorted glyph definitions in text order");
 vertex(out,0,-18,4,.5,.125);
 vertex(out,4,-15,3,.0625,.4375);
 vertex(out,8,-10,3,.5625,.3125);
 vertex(out,12,-6,4,.625,.375);

 auto bounded=options();bounded.maxWidth=20;
 bounded.horizontal=Horizontal::Center;bounded.vertical=Vertical::Center;
 check(layout(f,bounded,"A B  BA",7,out,error)&&out.vertices.size()==16&&out.indices.size()==24,
       "wrap uses the last space and excludes wrap whitespace from alignment");
 vertex(out,0,-6,1,.0625,.4375);
 vertex(out,4,1,1,.3125,.375);
 vertex(out,8,-6.5,-7,.3125,.375);
 vertex(out,12,.5,-7,.0625,.4375);

 bounded=options();bounded.maxWidth=12;bounded.fontSizePx=16;
 check(layout(f,bounded,"AB",2,out,error)&&out.vertices.size()==8,
       "long words wrap at glyph boundaries using scaled advances");
 vertex(out,0,-16,-4,.0625,.4375);
 vertex(out,4,-20,-20,.3125,.375);

 bounded=options();bounded.maxWidth=8;
 check(layout(unicodeFont,bounded,mixed.data(),mixed.size(),out,error,true)&&out.vertices.size()==16,
       "wrapping preserves complete UTF-8 scalars");
 vertex(out,4,-15,3,.0625,.4375);
 vertex(out,8,-18,-5,.5625,.3125);

 bounded=options();bounded.maxWidth=12;bounded.maxRows=2;
 check(layout(f,bounded,"AABBAA",6,out,error)&&out.vertices.size()==16,
       "row limit truncates without a marker when ellipsis is disabled");
 vertex(out,8,-19,-5,.3125,.375);
 vertex(out,12,-14,-5,.3125,.375);

 auto periodGlyphs=g;
 periodGlyphs.push_back({'.',14,0,1,1,0,1,2});
 bounded.ellipsis=true;
 check(layout(font(periodGlyphs),bounded,"AABBAA",6,out,error)&&out.vertices.size()==24,
       "period fallback removes glyphs from the final allowed row to fit");
 vertex(out,4,-11,3,.0625,.4375);
 vertex(out,8,-19,-5,.3125,.375);
 vertex(out,12,-13,-4,.4375,.0625);
 vertex(out,16,-11,-4,.4375,.0625);
 vertex(out,20,-9,-4,.4375,.0625);

 auto ellipsisGlyphs=periodGlyphs;
 ellipsisGlyphs.push_back({0x2026,22,4,3,2,0,2,4});
 bounded.maxRows=1;
 check(layout(font(ellipsisGlyphs),bounded,"AABB",4,out,error,true)&&out.vertices.size()==8,
       "Unicode ellipsis takes precedence over the period fallback");
 vertex(out,0,-17,3,.0625,.4375);
 vertex(out,4,-12,4,.6875,.375);
 check(layout(font(ellipsisGlyphs),bounded,"AA",2,out,error,true)&&out.vertices.size()==8,
       "a complete row that fits exactly does not acquire an ellipsis");
 vertex(out,4,-11,3,.0625,.4375);
 bounded.boxWidth=14;bounded.maxWidth=64;
 check(layout(font(ellipsisGlyphs),bounded,"AA",2,out,error,true)&&out.vertices.size()==8,
       "wrapping and ellipsis fit within the padded box when the width limit is larger");
 vertex(out,4,1,4,.6875,.375);

 reject(unicodeFont,o,mixed.data(),mixed.size());
 reject(f,o,mixed.data(),mixed.size(),true);
 for(const std::string& malformed : {std::string("\0",1),std::string("\n"),std::string("\x7f"),
     std::string("\xc2\x85"),std::string("\xe2\x80\xa8"),std::string("\xe2\x80\xa9"),
     std::string("\x80"),std::string("\xc0\xaf"),std::string("\xe0\x80\xaf"),
     std::string("\xf0\x80\x80\xaf"),std::string("\xed\xa0\x80"),
     std::string("\xf4\x90\x80\x80"),std::string("\xf5\x80\x80\x80"),
     std::string("\xe4\xb8"),std::string("\xe4\x41\xad")}) {
  check(!validString(malformed.data(),malformed.size(),true),"invalid UTF-8 or line-breaking codepoint");
  reject(unicodeFont,o,malformed.data(),malformed.size(),true);
 }
 std::string maxText;
 for(std::size_t i=0;i<maxTextScalars;++i)maxText+=supplementary;
 check(layout(unicodeFont,o,maxText.data(),maxText.size(),out,error,true)&&out.vertices.size()==512,
       "128 four-byte scalars fit the layout");
 maxText+=supplementary;
 reject(unicodeFont,o,maxText.data(),maxText.size(),true);
 check(!validString(longText.data(),longText.size(),true),"scalar limit applies below byte limit");

 auto maxFont=unicodeGlyphs;
 for(unsigned code=0x100;maxFont.size()<maxUnicodeGlyphs;++code)
  maxFont.push_back({code,0,0,0,0,0,0,1});
 check(layout(font(maxFont),o,mixed.data(),mixed.size(),out,error,true),"512 glyphs accepted");
 maxFont.push_back({0x2000,0,0,0,0,0,0,1});
 reject(font(maxFont),o,"A",1,true);
 for(unsigned code:{0xe9u,0x9fu,0x2028u,0xdfffu,0x110000u}) {
  auto bad=unicodeGlyphs;
  bad.push_back({code,0,0,0,0,0,0,1});
  reject(font(bad),o,"A",1,true);
 }

 std::printf("PASS text layout authored goldens checks=%u max_vertices=512 max_indices=768 no_font_or_renderer_integration=1\n",checks);
}
