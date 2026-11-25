#include "../src/liveshell_prepared_scene.hpp"
#include "fixtures/prepared_scene_v1_baseline.hpp"
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <cstring>
using namespace liveshell_layers;
static unsigned checks=0;
static void need(bool b,const char* why){++checks;if(!b){std::fprintf(stderr,"FAIL %s\n",why);std::abort();}}
static PreparedScene frame(bool mixed=false){
 PreparedScene f;f.outputWidth=1920;f.outputHeight=1080;f.authoredWidth=320;f.authoredHeight=180;f.effectTime=1440;f.clearcolor={.1,.2,.3,1};
 Layer l;l.asset=0;l.width=16;l.height=8;l.x=-1.25;l.scaleX=-.5;l.alpha=.75;l.color={.2,.8,1};
 Effect e;e.type="blurprecise";l.effects.push_back(e);f.layers.push_back(l);f.geometry.emplace_back();
 if(mixed){
  f.layers[0].effects.clear();for(const char* s:{"opacity","waterwaves","pulse","spin","shake","blurprecise3","blurprecise"}){Effect q;q.type=s;f.layers[0].effects.push_back(q);}
  l.puppet=0;l.blend="lighter";l.effects[0].blurKernel=7;l.effects[0].blurScale={.01,2};f.layers.push_back(l);
  f.geometry.push_back({{{-4,-3,0,0},{20,0,1,0},{0,20,0,1}}, {0,1,2,2,1,0}});
 }
 return f;
}
static std::vector<uint8_t> encode(const PreparedScene& f){std::vector<uint8_t>b;std::string e;need(liveshell_prepared::encode_scene(f,1,b,e),e.c_str());need(e.empty(),"success clears error");return b;}
static void number(std::vector<uint8_t>&b,size_t at,double x){uint64_t bits;std::memcpy(&bits,&x,8);for(unsigned i=0;i<8;i++)b[at+i]=uint8_t(bits>>(8*i));}
static void reject(const std::vector<uint8_t>&b){
 auto old=frame();old.effectTime=71;auto sentinel=encode(old);std::string e="old";
 need(!liveshell_prepared::decode_scene(b.data(),b.size(),1,old,e),"invalid decode rejected");need(!e.empty(),"decode reason");need(encode(old)==sentinel,"decode strong output preservation");
}
static void rejectEncode(const PreparedScene& f){std::vector<uint8_t> out{7,8,9};std::string e;need(!liveshell_prepared::encode_scene(f,1,out,e),"invalid encode rejected");need(out==std::vector<uint8_t>({7,8,9})&&!e.empty(),"encode strong output/reason");}
int main(){
 std::string error;
 for(int kernel:{3,7,13})for(double x:{.01,.125,.5,1.,1.375,2.})for(double y:{.01,.25,1.,2.}){
  auto f=frame();f.layers[0].effects[0].blurKernel=kernel;f.layers[0].effects[0].blurScale={x,y};auto b=encode(f);
  need(b.size()==604&&b[4]==1&&b[5]==0&&b[184]==6,"schema1 append tag6 length");need(b[584]==kernel&&b[585]==0&&b[586]==0&&b[587]==0,"kernel uint32LE after400byte legacy portion");
  uint64_t xb=0;std::memcpy(&xb,&x,8);for(unsigned i=0;i<8;i++)need(b[588+i]==uint8_t(xb>>(8*i)),"binary64 LE scale0");
  PreparedScene d;need(liveshell_prepared::decode_scene(b.data(),b.size(),1,d,error),"scaled roundtrip");need(d.layers[0].effects[0].blurKernel==kernel&&d.layers[0].effects[0].blurScale==std::array<double,2>{x,y}&&!d.layers[0].effects[0].preserveBlurAlpha,"options exact");need(encode(d)==b,"scaled byte roundtrip");
  f.layers[0].effects[0].preserveBlurAlpha=true;
  const auto preserved=encode(f);b[184]=liveshell_prepared::scene_detail::precise_blur_preserve_alpha_tag;
  need(preserved==b,"alpha preservation changes only the effect tag");
  need(liveshell_prepared::decode_scene(b.data(),b.size(),1,d,error)&&d.layers[0].effects[0].preserveBlurAlpha,"preserved alpha roundtrip");
  need(encode(d)==preserved,"preserved alpha byte roundtrip");
 }
 auto mixed=frame(true);auto mixedBytes=encode(mixed);PreparedScene decoded;need(liveshell_prepared::decode_scene(mixedBytes.data(),mixedBytes.size(),1,decoded,error),"mixed old/new mesh decode");need(encode(decoded)==mixedBytes&&decoded.geometry[1].indices==mixed.geometry[1].indices,"mixed order and mesh preserved");
 // Old vocabulary across all8 blends, resolved mesh and nontrivial numeric fields:
 // compare against separately namespaced, otherwise byte-exact production codec.
 for(const char* blend:{"source-over","copy","lighter","multiply","screen","source-in","destination-in","destination-out"}){
  auto old=frame(true);old.layers[0].blend=blend;old.layers[0].effects.pop_back();old.layers[1].effects.clear();old.layers[0].effects[0].alpha=.33;old.layers[0].effects[2].speed=2.25;
  auto actual=encode(old);std::vector<uint8_t> gold;need(liveshell_prepared_baseline::encode_scene(old,1,gold,error),"baseline old encode");need(actual==gold,"all old tags bytes EXACT production baseline");
  PreparedScene fromOld,fromNew;need(liveshell_prepared_baseline::decode_scene(gold.data(),gold.size(),1,fromOld,error),"baseline decode");need(liveshell_prepared::decode_scene(gold.data(),gold.size(),1,fromNew,error),"new accepts old bytes");need(encode(fromOld)==encode(fromNew),"old acceptance identical");
 }
 {auto out=frame();out.effectTime=55;const auto old=encode(out);const auto b=encode(frame());need(!liveshell_prepared_baseline::decode_scene(b.data(),b.size(),1,out,error),"olddecoder rejectstag6");need(encode(out)==old&&!error.empty(),"olddecoder rejection preserves caller");}
 const auto good=encode(frame());for(size_t n=0;n<good.size();n++){auto b=good;b.resize(n);reject(b);}auto b=good;b.push_back(0);reject(b);
 for(unsigned tag:{8u,255u}){b=good;b[184]=uint8_t(tag);reject(b);}
 for(uint32_t k:{0u,2u,4u,12u,14u,UINT32_MAX}){b=good;for(unsigned i=0;i<4;i++)b[584+i]=uint8_t(k>>(8*i));reject(b);}
 for(double v:{0.,-.01,.009999,2.00001,1e9,std::numeric_limits<double>::quiet_NaN(),std::numeric_limits<double>::infinity()})for(size_t at:{588u,596u}){b=good;number(b,at,v);reject(b);}
 b=good;number(b,192,2);reject(b); // newtype refuses legacy speed control
 b=good;b[185]|=1;reject(b); // and nondefault waterflags
 b=good;b[186]=0;b[187]=0;reject(b); // and masks, even existing asset0
 // Mesh extension bytes must be checked before allocating advertised mesh arrays.
 for(size_t n=mixedBytes.size()-24;n<mixedBytes.size();n++){b=mixedBytes;b.resize(n);reject(b);}
 for(const char* type:{"opacity","waterwaves","pulse","spin","shake","blurprecise3"})for(int option=0;option<3;option++){
  auto f=frame();auto&e=f.layers[0].effects[0];e.type=type;if(option==0)e.blurKernel=3;if(option==1)e.blurScale[0]=.5;if(option==2)e.blurScale[1]=std::numeric_limits<double>::quiet_NaN();rejectEncode(f);
 }
 for(int k:{-1,0,2,4,14,std::numeric_limits<int>::max()}){auto f=frame();f.layers[0].effects[0].blurKernel=k;rejectEncode(f);}
 for(double v:{0.,-.1,2.01,std::numeric_limits<double>::quiet_NaN(),std::numeric_limits<double>::infinity()})for(int axis:{0,1}){auto f=frame();f.layers[0].effects[0].blurScale[axis]=v;rejectEncode(f);}
 auto f=frame();f.layers[0].effects[0].alpha=.5;rejectEncode(f);f=frame();f.layers[0].effects[0].maskFrames.push_back({0,.1});rejectEncode(f);
 f=frame();f.layers[0].effects[0].type="blurprecise3";f.layers[0].effects[0].preserveBlurAlpha=true;rejectEncode(f);
 b=good;b.resize(liveshell_prepared::max_body_bytes+1);reject(b);
 std::printf("PASS scaled_blur_codec checks=%u option_roundtrips=72 old_byte_cases=8 conditional_extra=20 old_schema=1 strong_failure=1\n",checks);
}
