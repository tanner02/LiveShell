#include "../src/liveshell_layers.hpp"
#include <cassert>
#include <iostream>
#include <limits>

namespace water = liveshell_waterwaves;
using namespace liveshell_layers;
constexpr double pi = 3.14159265358979323846;
static void near(double actual, double expected) { assert(std::abs(actual-expected)<1e-11); }
static void vectorNear(const std::array<double,2>& actual,double x,double y) {
 near(actual[0],x);near(actual[1],y);
}
static void mathChecks() {
 water::Params p;p.speed=1;p.scale=0;p.strength=.5;
 assert(water::prepare(p));
 vectorNear(water::displacement(p,water::frame(p,pi/2),.3,.7),.25,0);
 p.strength=-.5;assert(water::prepare(p));
 vectorNear(water::displacement(p,water::frame(p,pi/2),.3,.7,.4),.1,0);
 vectorNear(water::displacement(p,water::frame(p,pi/2),.3,.7,0),0,0);
 p.direction=pi/2;assert(water::prepare(p));
 near(p.directionVector[0],-1);near(p.directionVector[1],0);
 vectorNear(water::displacement(p,water::frame(p,pi/2),.3,.7),0,.25);
 p.scale=2*pi;
 vectorNear(water::displacement(p,water::frame(p,0),.25,.7),0,-.25);
 p.direction=0;assert(water::prepare(p));
 vectorNear(water::displacement(p,water::frame(p,0),.7,.25),.25,0);
 p.scale=0;p.exponent=2;assert(water::prepare(p));
 vectorNear(water::displacement(p,water::frame(p,-pi/6),0,0),-.0625,0);
 p.exponent=0;assert(water::prepare(p));
 vectorNear(water::displacement(p,water::frame(p,0),0,0),0,0);
 vectorNear(water::displacement(p,water::frame(p,-pi/6),0,0),-.25,0);
 p.exponent=1;assert(water::prepare(p));
 vectorNear(water::displacement(p,water::frame(p,0),0,0,1,.25),.25,0);
 p.dualWaves=true;p.speed2=2;p.scale2=0;p.offset2=pi/12;p.direction2=pi/2;
 assert(water::prepare(p));
 // At t=pi/6: first sine=.5; second sine=sin((t+pi/12)*2)=1.
 vectorNear(water::displacement(p,water::frame(p,pi/6),0,0),.125,0);
 p.offset2=0;p.speed2=-1;assert(water::prepare(p));
 vectorNear(water::displacement(p,water::frame(p,pi/6),0,0),-.0625,0);
 p.speed=p.speed2=0;
 vectorNear(water::displacement(p,water::frame(p,4),0,0,1,.25),.25,0);
 p.scale=p.scale2=2*pi;
 // Orthogonal spatial phases have opposite signs at this point.
 vectorNear(water::displacement(p,water::frame(p,0),.25,.25),-.25,0);
 p.scale=0;p.scale2=0;p.speed=1;p.speed2=-1;p.exponent2=2;
 vectorNear(water::displacement(p,water::frame(p,pi/6),0,0),-.03125,0);
 p.exponent2=1;p.speed2=0;
 p.dualWaves=false;p.perspective=true;p.scale=2*pi;
 p.speed=0;
 assert(water::prepare(p));
 vectorNear(water::displacement(p,water::frame(p,0),.2,.25),.25,0);
 p.points={{{2,3},{3,3},{3,4},{2,4}}};assert(water::prepare(p));
 vectorNear(water::displacement(p,water::frame(p,0),2.2,3.25),.25,0);
 // Forward H(x,y)=(x,y)/(1-2*y), so inverse depth is exactly 1+2*v.
 p.points={{{0,0},{1,0},{-1,-1},{0,-1}}};p.speed=1;
 assert(water::prepare(p));
 vectorNear(water::displacement(p,water::frame(p,0),.2,.5),.25,0);
 for(double v:{-.5,-1.0}) {
  vectorNear(water::displacement(p,water::frame(p,pi/2),.2,v),0,0);
  vectorNear(water::displacement(p,water::frame(p,pi/2),.2,v,1,.25),.25,0);
  p.dualWaves=true;
  vectorNear(water::displacement(p,water::frame(p,pi/2),.2,v,1,.25),.25,0);
  p.dualWaves=false;
 }

 water::Params scalar;
 scalar.speed=0;scalar.scale=0;scalar.strength=0;scalar.perspectiveAmount=.2;
 assert(water::prepare(scalar));
 const double modulation=.25*.2;
 const double phase=.75*modulation;
 vectorNear(water::displacement(scalar,water::frame(scalar,0),.25,.75),std::sin(phase)*modulation,0);
 vectorNear(water::displacement(scalar,water::frame(scalar,0),.25,.75,.4,.25),
     std::sin(phase+pi/2)*modulation*.4,0);
 scalar.perspective=true;scalar.points={{{.2,.1},{.7,.1},{.7,.6},{.2,.6}}};
 assert(water::prepare(scalar));
 vectorNear(water::displacement(scalar,water::frame(scalar,0),.4,.475),std::sin(phase)*modulation,0);
 scalar.perspectiveAmount=-.2;
 assert(water::prepare(scalar));
 vectorNear(water::displacement(scalar,water::frame(scalar,0),.4,.475),std::sin(-phase)*-modulation,0);
 scalar.points={{{0,0},{1,0},{-1,-1},{0,-1}}};scalar.perspectiveAmount=.2;
 assert(water::prepare(scalar));
 vectorNear(water::displacement(scalar,water::frame(scalar,0),.2,-1,1,.25),.1,0);
 vectorNear(water::displacement(scalar,water::frame(scalar,0),.2,-.5,1,.25),.2,0);
 scalar.perspectiveAmount=1e10;
 assert(!water::prepare(scalar));
}
static Canvas solid(int width,uint8_t red,uint8_t alpha=255) {
 Canvas c(width,1);
 for(int x=0;x<width;x++){c.pixels[x*4]=red;c.pixels[x*4+3]=alpha;}
 return c;
}
static Canvas gradient() {
 Canvas c(4,1);c.pixels={10,20,30,40, 60,70,80,90, 110,120,130,140, 160,170,180,190};return c;
}
static Effect wave() {
 Effect e;e.type="waterwaves";e.water.speed=1;e.water.scale=0;e.water.strength=.5;return e;
}
static Scene sceneFor(const std::vector<Effect>& effects) {
 Scene s;s.width=4;s.height=1;s.clearcolor={0,0,0,0};
 Layer l;l.x=2;l.y=.5;l.width=4;l.height=1;l.effects=effects;s.layers={l};return s;
}
static Canvas draw(const std::vector<const Canvas*>& assets,const std::vector<Effect>& effects,double time) {
 Canvas out(4,1);std::string error;
 assert(render(out,sceneFor(effects),assets,time,error));assert(error.empty());return out;
}
static void shifted(const Canvas& out,const Canvas& source) {
 for(int x=0;x<4;x++)for(int k=0;k<4;k++)assert(out.pixels[x*4+k]==source.pixels[std::min(x+1,3)*4+k]);
}
static void imageChecks() {
 Canvas source=gradient(),white=solid(4,255,0),black=solid(4,0,255);
 Effect e=wave();shifted(draw({&source},{e},pi/2),source);
 e.mask=1;shifted(draw({&source,&white},{e},pi/2),source);
 assert(draw({&source,&black},{e},pi/2).pixels==source.pixels);
 e.mask=-1;e.timeOffset=1;
 Canvas phase=solid(4,64,0);
 const double correction=pi/2-64.0/255*static_cast<double>(water::turn);
 shifted(draw({&source,&phase},{e},correction),source);
 phase=solid(8,0,255);for(int x=0;x<4;x++)phase.pixels[x*4]=64;
 e.timeOffsetUvScale={.5,1};
 shifted(draw({&source,&phase},{e},correction),source);
 e.timeOffsetUvScale={1,1};
 assert(draw({&source,&phase},{e},correction).pixels!=draw({&source,&phase},{wave()},pi/2).pixels);
 // Red masking happens in the current intermediate's coordinates.
 Canvas opaque=source;for(int x=0;x<4;x++)opaque.pixels[x*4+3]=255;
 Canvas column=solid(4,0,0);column.pixels[4]=255;
 Effect opacity;opacity.type="opacity";opacity.mask=1;
 const Canvas before=draw({&opaque,&column},{opacity,wave()},pi/2);
 const Canvas after=draw({&opaque,&column},{wave(),opacity},pi/2);
 for(int x=0;x<4;x++){assert(before.pixels[x*4+3]==(x==0?255:0));assert(after.pixels[x*4+3]==(x==1?255:0));}
}
static void animationChecks() {
 Canvas source=gradient(),zero=solid(1,0,0),quarter=solid(1,64,0);
 Effect e=wave();e.water.speed=0;e.water.exponent=0;
 e.timeOffsetFrames={{1,.25},{2,.5},{1,.25}};
 const auto check=[&](double time,bool shift) {
  const Canvas out=draw({&source,&zero,&quarter},{e},time);
  if(shift)shifted(out,source);else assert(out.pixels==source.pixels);
 };
 check(0,false);check(.249,false);check(.25,true);check(.749,true);check(.75,false);check(1,false);check(-.5,true);check(-.25,false);
 e.timeOffsetAnimationRate=2;check(.125,true);check(.375,false);
 e.timeOffsetAnimationRate=0;check(-100,false);check(100,false);
 e.timeOffsetAnimationRate=std::numeric_limits<double>::max();
 check(std::numeric_limits<double>::max(),false);
 check(-std::numeric_limits<double>::max(),false);
}
static void validationChecks() {
 Canvas source=gradient(),phase=solid(1,64),bad(1,1),out(4,1);bad.pixels.clear();
 const std::vector<const Canvas*> assets{&source,&phase,nullptr,&bad,&out};
 const Effect baseline=wave();const auto sentinel=std::vector<uint8_t>(16,173);
 const auto reject=[&](Effect e) {
  out.pixels=sentinel;std::string error;
  assert(!render(out,sceneFor({e}),assets,0,error));assert(!error.empty());assert(out.pixels==sentinel);
  assert(render(out,sceneFor({baseline}),assets,pi/2,error));assert(error.empty());shifted(out,source);
 };
 const double nan=std::numeric_limits<double>::quiet_NaN(),inf=std::numeric_limits<double>::infinity();
 for(auto member:{&water::Params::speed,&water::Params::scale,&water::Params::strength,&water::Params::direction,
                  &water::Params::speed2,&water::Params::scale2,&water::Params::offset2,&water::Params::direction2,
                  &water::Params::exponent,&water::Params::exponent2}) {
  for(double value:{nan,inf,1e10}){Effect e=baseline;e.water.*member=value;reject(e);}
 }
 for(double value:{-1.0,16.01})for(auto member:{&water::Params::exponent,&water::Params::exponent2}) {
  Effect e=baseline;e.water.*member=value;reject(e);
 }
 Effect singular=baseline;singular.water.perspective=true;singular.water.points={{{0,0},{0,0},{0,0},{0,0}}};reject(singular);
 Effect point=baseline;point.water.points[0][0]=nan;reject(point);
 for(int asset:{-2,2,3,4,99}){Effect e=baseline;e.timeOffset=asset;reject(e);}
 for(int asset:{-2,2,3,4,99}){Effect e=baseline;e.mask=asset;reject(e);}
 for(double value:{0.0,-1.0,nan,inf,1e10})for(int axis:{0,1}) {
  Effect e=baseline;e.timeOffsetUvScale[axis]=value;reject(e);
 }
 for(double value:{-1.0,nan,inf}){Effect e=baseline;e.timeOffsetAnimationRate=value;reject(e);}
 for(double value:{0.0,-1.0,nan,inf,1e10}){Effect e=baseline;e.timeOffsetFrames={{1,value}};reject(e);}
 // Every frame is validated even when the clock selects the first one.
 for(int asset:{-1,2,3,4,99}){Effect e=baseline;e.timeOffsetFrames={{1,.5},{asset,.5}};reject(e);}
 for(int asset:{-1,2,3,4,99}){Effect e=baseline;e.maskFrames={{1,.5},{asset,.5}};reject(e);}
 Effect many=baseline;many.timeOffsetFrames.assign(4097,{1,.1});reject(many);
 Effect total=baseline;total.timeOffsetFrames={{1,1e9},{1,1}};reject(total);
 for(const std::string& type:{std::string("opacity"),std::string("pulse"),std::string("spin")}) {
  Effect e=baseline;e.type=type;e.timeOffset=1;reject(e);
  e.timeOffset=-1;e.timeOffsetFrames={{1,.5}};reject(e);
  e.timeOffsetFrames.clear();e.timeOffsetAnimationRate=0;reject(e);
  e.timeOffsetAnimationRate=1;e.timeOffsetUvScale={.5,1};reject(e);
 }
}
int main() {
 mathChecks();imageChecks();animationChecks();validationChecks();
 std::cout<<"waterwaves tests passed\n";
}
