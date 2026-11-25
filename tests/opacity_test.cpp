#include "../src/liveshell_layers.hpp"
#include <cassert>
#include <iostream>
#include <limits>
using namespace liveshell_layers;

static Canvas solid(int w,int h,uint8_t r,uint8_t g,uint8_t b,uint8_t a=255) {
 Canvas c(w,h);for(size_t i=0;i<c.pixels.size();i+=4){c.pixels[i]=r;c.pixels[i+1]=g;c.pixels[i+2]=b;c.pixels[i+3]=a;}return c;
}
static Effect opacity(double alpha=1,int mask=-1) {Effect e;e.type="opacity";e.alpha=alpha;e.mask=mask;return e;}
static Scene sceneFor(int w,int h) {
 Scene s;s.width=w;s.height=h;s.clearcolor={0,0,0,0};Layer l;l.x=w*.5;l.y=h*.5;l.width=w;l.height=h;l.blend="copy";s.layers={l};return s;
}
static Canvas apply(const Canvas& source,const Effect& e,const Canvas* mask=nullptr) {
 Canvas out(source.width,source.height);detail::effect(e,source.pixels.data(),out.pixels.data(),source.width,source.height,1,0,mask);return out;
}
static void directChecks() {
 Canvas source(2,1);source.pixels={13,127,249,0,221,35,84,129};
 for(double alpha:{0.0,-2.0,1.0,3.0}) {
  const Canvas out=apply(source,opacity(alpha));
  for(size_t i=0;i<source.pixels.size();i+=4)for(int k=0;k<3;k++)assert(out.pixels[i+k]==source.pixels[i+k]);
  assert(out.pixels[3]==0);assert(out.pixels[7]==(alpha<=0?0:alpha==1?129:255));
 }
 Canvas mask(2,1);mask.pixels={255,0,0,0,0,255,255,255};
 Canvas opaque=solid(2,1,17,93,208);const auto redOnly=apply(opaque,opacity(),&mask);
 assert(redOnly.pixels[3]==255&&redOnly.pixels[7]==0);
 for(size_t i=0;i<opaque.pixels.size();i+=4)for(int k=0;k<3;k++)assert(redOnly.pixels[i+k]==opaque.pixels[i+k]);
 Canvas halfMask=solid(1,1,128,0,0,0);
 assert(apply(solid(1,1,17,93,208,129),opacity(3),&halfMask).pixels[3]==194);
 // Two mask texels stretched over five input pixels: clamp at the ends,
 // then 10%, 50%, and 90% red at the interior normalized pixel centers.
 Canvas ramp(2,1);ramp.pixels={0,255,255,255,250,0,0,0};
 const auto stretched=apply(solid(5,3,41,82,123),opacity(),&ramp);
 const int expected[]={0,25,125,225,250};
 for(int y=0;y<3;y++)for(int x=0;x<5;x++)assert(stretched.pixels[(y*5+x)*4+3]==expected[x]);
 // Interpolation also spans both dimensions and ignores all four mask alphas.
 Canvas corners(2,2);corners.pixels={0,0,0,255,255,0,0,0,255,0,0,0,0,0,0,255};
 const auto center=apply(solid(3,3,77,66,55),opacity(),&corners);
 assert(center.pixels[3]==0&&center.pixels[(1*3+1)*4+3]==128&&center.pixels[2*4+3]==255);
 // RGBA8 passes quantize separately: 1 -> 1 -> 1 differs from 1 -> 0.
 Canvas faint=solid(1,1,91,72,53,1);const auto once=apply(faint,opacity(.5));
 assert(apply(once,opacity(.5)).pixels[3]==1);assert(apply(faint,opacity(.25)).pixels[3]==0);
}
static void animationChecks() {
 Canvas source=solid(1,1,201,99,27),black=solid(1,1,0,255,255),white=solid(2,2,255,0,0,0),out(1,1);
 Scene s=sceneFor(1,1);Effect e=opacity();e.maskFrames={{1,.25},{2,.75}};s.layers[0].effects={e};std::string error;
 const auto check=[&](double t,int alpha){assert(render(out,s,{&source,&black,&white},t,error));assert(error.empty());assert(out.pixels[3]==alpha);if(alpha)assert(out.pixels[0]==201);};
 check(0,0);check(.249,0);check(.25,255);check(.999,255);check(1,0);check(1.25,255);check(-.25,255);check(-1,0);
 s.layers[0].effects[0].maskAnimationRate=2;check(.125,255);check(.5,0);
 s.layers[0].effects[0].maskAnimationRate=0;check(100,0);check(-100,0);
 s.layers[0].effects[0].maskAnimationRate=std::numeric_limits<double>::max();check(std::numeric_limits<double>::max(),0);
 // Opacity executes before layer tint, layer alpha, and compositing.
 s.layers[0].effects={opacity(.5,2)};s.layers[0].color={.5,1,1};s.layers[0].alpha=.5;
 assert(render(out,s,{&source,&black,&white},0,error));assert(out.pixels[0]==101&&out.pixels[1]==99&&out.pixels[3]==64);
}
static void orderChecks() {
 Canvas source=solid(3,3,255,255,255),mask=solid(3,3,0,0,0,0),out(3,3);
 for(int y=0;y<3;y++)mask.pixels[(y*3)*4]=255;
 Scene s=sceneFor(3,3);Effect spin;spin.type="spin";spin.speed=0;spin.phase=.25;spin.masksize=2;spin.feather=0;
 std::string error;s.layers[0].effects={opacity(1,1),spin};
 assert(render(out,s,{&source,&mask},0,error));
 // A positive quarter-turn samples (2-y,x): the masked source left column
 // therefore appears on the bottom row, independently of the spin code.
 for(int y=0;y<3;y++)for(int x=0;x<3;x++)assert(out.pixels[(y*3+x)*4+3]==(y==2?255:0));
 s.layers[0].effects={spin,opacity(1,1)};assert(render(out,s,{&source,&mask},0,error));
 for(int y=0;y<3;y++)for(int x=0;x<3;x++)assert(out.pixels[(y*3+x)*4+3]==(x==0?255:0));
 // Three passes exercise both scratch buffers and returning to the first.
 s.layers[0].effects={opacity(.5),spin,opacity(.5)};source=solid(3,3,31,72,113,1);
 assert(render(out,s,{&source,&mask},0,error));for(size_t i=0;i<out.pixels.size();i+=4)assert(out.pixels[i]==31&&out.pixels[i+3]==1);
}
static void validationChecks() {
 Canvas source=solid(2,2,90,120,150),mask=solid(1,1,255,0,0),bad=mask,out=solid(2,2,7,8,9,10);bad.pixels.pop_back();
 Scene s=sceneFor(2,2);s.layers[0].effects={opacity(.5,1)};std::string error;
 assert(render(out,s,{&source,&mask},0,error));const auto before=out.pixels;
 const auto invalid=[&](const Effect& e,const std::vector<const Canvas*>& assets){s.layers[0].effects={e};assert(!render(out,s,assets,0,error));assert(!error.empty()&&out.pixels==before);};
 for(int index:{-2,2})invalid(opacity(1,index),{&source,&mask});
 invalid(opacity(1,1),{&source,nullptr});invalid(opacity(1,1),{&source,&bad});invalid(opacity(1,1),{&source,&out});
 for(double alpha:{std::numeric_limits<double>::infinity(),-std::numeric_limits<double>::infinity(),std::numeric_limits<double>::quiet_NaN()})invalid(opacity(alpha),{&source,&mask});
 Effect animated=opacity();animated.maskFrames={{1,.25},{1,.75}};
 for(double rate:{-1.0,std::numeric_limits<double>::infinity(),std::numeric_limits<double>::quiet_NaN()}){Effect e=animated;e.maskAnimationRate=rate;invalid(e,{&source,&mask});}
 for(double duration:{0.0,-1.0,1e10,std::numeric_limits<double>::infinity(),std::numeric_limits<double>::quiet_NaN()}){Effect e=animated;e.maskFrames[1].duration=duration;invalid(e,{&source,&mask});}
 // These bad resources are in a frame that is not selected at time zero.
 Effect e=animated;e.maskFrames[1].asset=2;invalid(e,{&source,&mask});
 e=animated;invalid(e,{&source,&out});invalid(e,{&source,&bad});
 e=animated;e.maskFrames.resize(4097,Frame{1,.1});invalid(e,{&source,&mask});
 e=animated;e.maskFrames={{1,1e9},{1,1e9}};invalid(e,{&source,&mask});
 for(const char* type:{"spin","pulse"}) {
  e=opacity(1,1);e.type=type;invalid(e,{&source,&mask});
  e=animated;e.type=type;invalid(e,{&source,&mask});
  e=opacity();e.type=type;e.maskAnimationRate=2;invalid(e,{&source,&mask});
 }
 s.layers[0].effects={opacity(.5,1)};assert(render(out,s,{&source,&mask},0,error));assert(error.empty()&&out.pixels==before);
}
int main(){directChecks();animationChecks();orderChecks();validationChecks();std::cout<<"opacity checks passed\n";}
