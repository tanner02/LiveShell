#include "../src/liveshell_layers.hpp"
#include <cassert>
#include <iostream>
#include <limits>
using namespace liveshell_layers;
constexpr double pi=3.14159265358979323846;
static Canvas solid(int w,uint8_t r,uint8_t g=127,uint8_t a=0){Canvas c(w,1);for(int x=0;x<w;x++){c.pixels[x*4]=r;c.pixels[x*4+1]=g;c.pixels[x*4+3]=a;}return c;}
static Canvas source(){Canvas c(4,1);c.pixels={10,20,30,40,200,50,80,90,30,220,110,140,240,90,180,190};return c;}
static Effect shake(double pixels=1){Effect e;e.type="shake";e.flow=1;e.shake.strength=std::sqrt((pixels/4)/(.996*1.004));return e;}
static Scene sceneFor(const std::vector<Effect>& effects){Scene s;s.width=4;s.height=1;s.clearcolor={0,0,0,0};Layer l;l.x=2;l.y=.5;l.width=4;l.height=1;l.blend="copy";l.effects=effects;s.layers={l};return s;}
static Canvas draw(const std::vector<const Canvas*>& assets,const std::vector<Effect>& effects,double time=pi/2){Canvas out(4,1);std::string error;assert(render(out,sceneFor(effects),assets,time,error));assert(error.empty());return out;}
static void near(int actual,int expected){assert(std::abs(actual-expected)<=1);}
static void shifted(const Canvas& out,const Canvas& src,int offset){for(int x=0;x<4;x++)for(int k=0;k<4;k++)near(out.pixels[x*4+k],src.pixels[std::clamp(x+offset,0,3)*4+k]);}
static void imageChecks(){
 Canvas src=source(),flow=solid(4,255),black=solid(4,0),white=solid(4,255),half=solid(4,128);
 Effect e=shake();shifted(draw({&src,&flow},{e}),src,1);
 Canvas opaque=flow;for(int x=0;x<4;x++){opaque.pixels[x*4+2]=255;opaque.pixels[x*4+3]=255;}
 assert(draw({&src,&flow},{e}).pixels==draw({&src,&opaque},{e}).pixels);
 e.flow=-1;e.shake.strength=1e9;assert(draw({&src},{e}).pixels==src.pixels);
 e=shake();e.shake.strength=-e.shake.strength;shifted(draw({&src,&flow},{e}),src,1);
 e=shake();e.shake.strength=0;assert(draw({&src,&flow},{e}).pixels==src.pixels);
 e=shake();shifted(draw({&src,&flow},{e},-pi/2),src,-1);
 e.shake.bounds={1,0};shifted(draw({&src,&flow},{e}),src,-1);
 shifted(draw({&src,&flow},{e},-pi/2),src,1);
 e=shake();
 e.shake.direction=1;shifted(draw({&src,&flow},{e}),src,1);
 e.shake.direction=2;shifted(draw({&src,&flow},{e},-pi/2),src,-1);
 e=shake();e.shake.bounds={.25,.75};e.shake.strength=std::sqrt(.25/1.004);shifted(draw({&src,&flow},{e}),src,1);
 e=shake();e.shake.friction={1,2};e.shake.strength=std::sqrt(.25/(.5*1.004));shifted(draw({&src,&flow},{e},0),src,-1);
 e=shake();e.shake.noise=true;e.shake.strength=std::sqrt(.25/1.004);shifted(draw({&src,&flow},{e},0),src,1);
 e=shake();e.mask=2;assert(draw({&src,&flow,&black},{e}).pixels==src.pixels);shifted(draw({&src,&flow,&white},{e}),src,1);
 // First displaced UV reads the white second mask texel, not original black.
 Canvas column=black;column.pixels[4]=255;const Canvas masked=draw({&src,&flow,&column},{e});
 for(int k=0;k<4;k++)near(masked.pixels[k],src.pixels[4+k]);
 // Half coverage mixes RGBA endpoints; displacement attenuation would select
 // the deliberately different middle source texel instead.
 e=shake(2);e.mask=2;const Canvas mixed=draw({&src,&flow,&half},{e});
 for(int k=0;k<4;k++)near(mixed.pixels[k],int(std::lround(src.pixels[k]*127.0/255+src.pixels[8+k]*128.0/255)));
 assert(mixed.pixels[0]<30);
 Canvas padded=solid(8,0);for(int x=0;x<4;x++)padded.pixels[x*4]=255;
 e=shake();e.mask=2;e.maskUvScale={.5,1};shifted(draw({&src,&flow,&padded},{e}),src,1);
 e.maskUvScale={1,1};assert(draw({&src,&flow,&padded},{e}).pixels!=draw({&src,&flow,&white},{e}).pixels);
 // Phase padding shares flow UV scale; timeOffsetUvScale remains unity.
 Canvas phase=solid(8,255);for(int x=0;x<4;x++)phase.pixels[x*4]=64;
 e=shake();e.timeOffset=2;e.flowUvScale={.5,1};const double correction=pi/2-64.0/255*2*pi;
 shifted(draw({&src,&flow,&phase},{e},correction),src,1);
 e.flowUvScale={1,1};assert(draw({&src,&flow,&phase},{e},correction).pixels!=draw({&src,&flow},{shake()}).pixels);
 Effect opacity;opacity.type="opacity";opacity.mask=2;
 const auto before=draw({&src,&flow,&column},{opacity,shake()});const auto after=draw({&src,&flow,&column},{shake(),opacity});
 assert(before.pixels[3]==90&&after.pixels[3]==0);assert(before.pixels[7]==0&&after.pixels[7]==140);
}
static void greenChannelChecks(){
 Canvas src(4,4),flow(1,1),out(4,4);flow.pixels={127,255,0,0};
 for(int y=0;y<4;y++)for(int x=0;x<4;x++){const int at=(y*4+x)*4;src.pixels[at]=10+y*50;src.pixels[at+1]=20;src.pixels[at+2]=30;src.pixels[at+3]=255;}
 Scene s=sceneFor({shake()});s.height=4;s.layers[0].y=2;s.layers[0].height=4;std::string error;
 assert(render(out,s,{&src,&flow},pi/2,error));assert(error.empty());
 for(int y=0;y<4;y++)for(int x=0;x<4;x++)assert(out.pixels[(y*4+x)*4]==10+std::min(y+1,3)*50);
}
static void animationChecks(){
 Canvas src=source(),flow=solid(1,255),neutral=solid(1,127),zero=solid(1,0),quarter=solid(1,64),white=solid(1,255);
 Effect e=shake();e.flowFrames={{2,.25},{1,.5},{2,.25}};
 const auto check=[&](double time,bool move){const Canvas out=draw({&src,&flow,&neutral},{e},time);if(move)assert(out.pixels==draw({&src,&flow},{shake()},time).pixels);else assert(out.pixels==src.pixels);};
 check(0,false);check(.249,false);check(.25,true);check(.749,true);check(.75,false);check(1,false);check(-.5,true);check(-.25,false);
 e.flowAnimationRate=2;check(.125,true);check(.375,false);e.flowAnimationRate=0;check(100,false);check(-100,false);
 e=shake();e.shake.speed=0;e.timeOffsetFrames={{2,.25},{3,.75}};shifted(draw({&src,&flow,&zero,&quarter},{e},.25),src,1);assert(draw({&src,&flow,&zero,&quarter},{e},0).pixels==src.pixels);
 e=shake();e.maskFrames={{2,.25},{3,.75}};assert(draw({&src,&flow,&zero,&white},{e},0).pixels==src.pixels);shifted(draw({&src,&flow,&zero,&white},{e},pi/2),src,1);
 for(auto member:{&Effect::flowAnimationRate,&Effect::maskAnimationRate,&Effect::timeOffsetAnimationRate}){e=shake();e.*member=std::numeric_limits<double>::max();assert(draw({&src,&flow},{e},std::numeric_limits<double>::max()).pixels.size()==16);}
}
static void validationChecks(){
 Canvas src=source(),map=solid(1,255),bad(1,1),out(4,1);bad.pixels.clear();const std::vector<const Canvas*> assets{&src,&map,nullptr,&bad,&out};const std::vector<uint8_t> sentinel(16,173);const Effect baseline=shake();
 const auto reject=[&](Effect e){out.pixels=sentinel;std::string error;assert(!render(out,sceneFor({e}),assets,0,error));assert(!error.empty()&&out.pixels==sentinel);assert(render(out,sceneFor({baseline}),assets,pi/2,error));assert(error.empty());shifted(out,src,1);};
 const double nan=std::numeric_limits<double>::quiet_NaN(),inf=std::numeric_limits<double>::infinity();
 for(auto member:{&liveshell_shake::Params::speed,&liveshell_shake::Params::strength})for(double value:{nan,inf,1e10}){Effect e=baseline;e.shake.*member=value;reject(e);}
 for(int axis:{0,1})for(double value:{-1.0,16.1,nan,inf}){Effect e=baseline;e.shake.friction[axis]=value;reject(e);}
 for(const std::array<double,2>& bounds:{std::array<double,2>{1,1},{1e-19,0},{0,1e-19},{nan,1},{0,inf}}){Effect e=baseline;e.shake.bounds=bounds;reject(e);}
 for(int direction:{-1,3}){Effect e=baseline;e.shake.direction=direction;reject(e);}
 for(auto member:{&Effect::flow,&Effect::mask,&Effect::timeOffset})for(int index:{-2,2,3,4,99}){Effect e=baseline;e.*member=index;reject(e);}
 for(auto member:{&Effect::flowUvScale,&Effect::maskUvScale})for(int axis:{0,1})for(double value:{0.0,-1.0,nan,inf,1e10}){Effect e=baseline;(e.*member)[axis]=value;reject(e);}
 for(int axis:{0,1}){Effect e=baseline;e.timeOffsetUvScale[axis]=.5;reject(e);}
 for(auto rate:{&Effect::flowAnimationRate,&Effect::maskAnimationRate,&Effect::timeOffsetAnimationRate})for(double value:{-1.0,nan,inf}){Effect e=baseline;e.*rate=value;reject(e);}
 for(auto frames:{&Effect::flowFrames,&Effect::maskFrames,&Effect::timeOffsetFrames}){
  for(double duration:{0.0,-1.0,nan,inf,1e10}){Effect e=baseline;e.*frames={{1,.5},{1,duration}};reject(e);}
  for(int index:{-1,2,3,4,99}){Effect e=baseline;e.*frames={{1,.5},{index,.5}};reject(e);}
  Effect e=baseline;(e.*frames).assign(4097,{1,.1});reject(e);e=baseline;e.*frames={{1,1e9},{1,1}};reject(e);
 }
 for(const char* type:{"opacity","waterwaves","pulse","spin"}){Effect e;e.type=type;e.flow=1;reject(e);e.flow=-1;e.flowFrames={{1,.5}};reject(e);e.flowFrames.clear();e.flowAnimationRate=0;reject(e);e.flowAnimationRate=1;e.flowUvScale={.5,1};reject(e);e.flowUvScale={1,1};e.maskUvScale={.5,1};reject(e);}
}
int main(){imageChecks();greenChannelChecks();animationChecks();validationChecks();std::cout<<"shake pipeline checks passed\n";}
