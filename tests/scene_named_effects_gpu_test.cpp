// Actual EGL/Mesa normalized-quad rendering against the portable CPU oracle.
#include "../tools/gpu/frame_renderer.hpp"
#include "../tools/gpu/scene_quad_renderer.hpp"
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>

using namespace liveshell_layers;
using liveshell_gpu_scene::QuadRenderer;
using liveshell_frame::GpuRenderer;
namespace {
unsigned long long checked=0, skipped=0, transparentRgbChannels=0;
unsigned frames=0;
unsigned long long comparedChannels=0,differingChannels=0,overOneChannels=0;
int maxChannelError=0;
int expectedGpu=-1,expectedCpu=-1;
unsigned long long gpuPasses=0,cpuLayers=0;
void require(bool ok,const std::string& error) {
 if(!ok){std::fprintf(stderr,"scene named effects failure: %s\n",error.c_str());std::abort();}
}
Canvas pattern(int width,int height,bool opaque=false) {
 Canvas c(width,height);
 for(int y=0;y<height;++y)for(int x=0;x<width;++x){
  const size_t at=(size_t(y)*width+x)*4;
  c.pixels[at]=uint8_t((x&1)?231:17);
  c.pixels[at+1]=uint8_t((y&1)?199:43);
  c.pixels[at+2]=uint8_t((x*13+y*29)%256);
  c.pixels[at+3]=uint8_t(opaque?255:((x+3*y)%4)*61+41);
 }
 return c;
}
Layer quad(double x,double y,double w,double h,int asset=0) {
 Layer l;l.x=x;l.y=y;l.width=w;l.height=h;l.asset=asset;return l;
}
Scene base(int w=64,int h=48) {
 Scene s;s.width=w;s.height=h;s.clearcolor={.13,.37,.61,.4};return s;
}
// Only pixels within 1/16 output pixel of a rotated edge are excluded. CPU
// half-open bounds and GL's triangle edge convention can disagree there.
bool edge(const PreparedScene& p,int x,int y) {
 for(const auto& l:p.layers){
  if(!l.visible||std::abs(l.scaleX)<1e-12||std::abs(l.scaleY)<1e-12)continue;
  const double a=std::remainder(l.angle,360.0)*detail::pi/180;
  const double dx=(x+.5)*p.authoredWidth/p.outputWidth-l.x;
  const double dy=p.authoredHeight-(y+.5)*p.authoredHeight/p.outputHeight-l.y;
  const double u=(dx*std::cos(a)+dy*std::sin(a))/(l.width*l.scaleX)+.5;
  const double v=.5-(-dx*std::sin(a)+dy*std::cos(a))/(l.height*l.scaleY);
  const double du=.0625*p.authoredWidth/p.outputWidth/std::abs(l.width*l.scaleX);
  const double dv=.0625*p.authoredHeight/p.outputHeight/std::abs(l.height*l.scaleY);
  if((v>=-dv&&v<=1+dv&&(std::abs(u)<du||std::abs(u-1)<du))||
     (u>=-du&&u<=1+du&&(std::abs(v)<dv||std::abs(v-1)<dv)))return true;
 }
 return false;
}
void compare(GpuRenderer& target,QuadRenderer& renderer,const Scene& scene,
             const std::vector<const Canvas*>& assets,int w,int h,double time,
             const char* label,bool rotated=false,int tolerance=2,const char* expectedPath=nullptr,bool opacityVisibleChannels=true) {
 std::string error;PreparedScene prepared;Canvas cpu(w,h);
 require(prepare(prepared,scene,assets,w,h,time,error,PrepareTarget::Gpu),error);
 require(render(cpu,scene,assets,time,error),error);
 assert(QuadRenderer::supported(prepared,assets.size(),error));
 assert(target.begin_frame({++frames,uint16_t(w),uint16_t(h),0}));
 if(std::strcmp(label,"poisoned-state-exact-fallback")==0){
  glEnable(GL_RASTERIZER_DISCARD);glEnable(GL_STENCIL_TEST);glStencilFunc(GL_NEVER,0,~0u);
  glEnable(GL_COLOR_LOGIC_OP);glLogicOp(GL_CLEAR);glPolygonMode(GL_FRONT_AND_BACK,GL_LINE);
  glColorMask(GL_FALSE,GL_FALSE,GL_FALSE,GL_FALSE);
 }
 require(renderer.draw(prepared,target.framebuffer(),error),error);
 if(expectedPath&&std::strcmp(renderer.last_path(),expectedPath)!=0){
  std::fprintf(stderr,"%s path mismatch expected=%s actual=%s\n",label,expectedPath,renderer.last_path());std::abort();
 }
 if(expectedGpu>=0&&(renderer.last_gpu_effect_passes()!=unsigned(expectedGpu)||renderer.last_cpu_effect_layers()!=unsigned(expectedCpu))){
  std::fprintf(stderr,"%s execution mismatch expected_gpu=%d expected_cpu=%d actual_gpu=%u actual_cpu=%u\n",label,expectedGpu,expectedCpu,renderer.last_gpu_effect_passes(),renderer.last_cpu_effect_layers());std::abort();
 }
 gpuPasses+=renderer.last_gpu_effect_passes();cpuLayers+=renderer.last_cpu_effect_layers();
 assert(target.read_frame());
 unsigned localSkipped=0;
 for(int y=0;y<h;++y)for(int x=0;x<w;++x){
  if(rotated&&edge(prepared,x,y)){++skipped;++localSkipped;continue;}
  const size_t at=(size_t(y)*w+x)*4;
  for(int k=0;k<4;++k){
   // CPU compositing can retain hidden RGB from tiny positive double alpha
   // that rounds to byte zero; GL may reach exact zero at a texel center.
   // Scene comparisons use visible-channel equivalence only when BOTH
   // alpha bytes are zero. Standalone pass tests compare every channel.
   if(opacityVisibleChannels&&k<3&&cpu.pixels[at+3]==0&&target.pixels()[at+3]==0){++transparentRgbChannels;continue;}
   const int delta=std::abs(int(cpu.pixels[at+k])-int(target.pixels()[at+k]));
   ++comparedChannels;differingChannels+=delta!=0;overOneChannels+=delta>1;maxChannelError=std::max(maxChannelError,delta);
   if(delta>tolerance){
   std::fprintf(stderr,"gpu_passes=%u cpu_layers=%u\n",renderer.last_gpu_effect_passes(),renderer.last_cpu_effect_layers());
   std::fprintf(stderr,"%s mismatch %dx%d time=%.3f x=%d y=%d channel=%d CPU=%u GPU=%u CPUalpha=%u GPUalpha=%u tolerance=%d\n",
     label,w,h,time,x,y,k,cpu.pixels[at+k],target.pixels()[at+k],cpu.pixels[at+3],target.pixels()[at+3],tolerance);std::abort();
   }
  }
  ++checked;
 }
 if(rotated){assert(localSkipped<unsigned((w+h)*4));
  std::printf("scene_named_effects rotated=%s edge_pixels_excluded=%u\n",label,localSkipped);}
}
void unchanged(GpuRenderer& target,QuadRenderer& renderer,PreparedScene bad,size_t count) {
 std::string error;
 assert(target.begin_frame({++frames,320,180,0}));
 glClearColor(17/255.f,83/255.f,149/255.f,211/255.f);glClear(GL_COLOR_BUFFER_BIT);
 assert(!QuadRenderer::supported(bad,count,error)&&!error.empty());
 assert(!renderer.draw(bad,target.framebuffer(),error)&&!error.empty());
 assert(target.read_frame());
 for(size_t i=0;i<size_t(320*180);++i){
  assert(target.pixels()[i*4]==17&&target.pixels()[i*4+1]==83);
  assert(target.pixels()[i*4+2]==149&&target.pixels()[i*4+3]==211);
 }
}
}
int main(){
 Canvas source=pattern(19,13),second=pattern(11,7),flow=pattern(7,4),phase=pattern(8,2),mask=pattern(3,5),otherFlow=pattern(2,9),otherPhase=pattern(5,3),otherMask=pattern(7,2);
 for(size_t i=0;i<source.pixels.size();i+=12)source.pixels[i+3]=0;
 for(size_t i=0;i<second.pixels.size();i+=4){second.pixels[i]=uint8_t(255-second.pixels[i]);second.pixels[i+3]=uint8_t((i*23)%256);}
 for(Canvas* map:{&flow,&phase,&mask,&otherFlow,&otherPhase,&otherMask})for(size_t i=0;i<map->pixels.size();i+=4){
  map->pixels[i]=uint8_t((i*37+map->width*19+map->height*7)%256);map->pixels[i+1]=uint8_t((i*13+map->height*51)%256);
  map->pixels[i+2]=uint8_t(255-map->pixels[i]);map->pixels[i+3]=0;
 }
 Canvas zeroSource(19,13);for(size_t i=3;i<zeroSource.pixels.size();i+=4)zeroSource.pixels[i]=255;
 // One bright endpoint beside zero-valued texels distinguishes double CPU
 // center interpolation from an unconditional texelFetch under enormous gains.
 zeroSource.pixels[0]=255;
 Canvas line(4,1);line.pixels={10,20,30,40,200,50,80,90,30,220,110,140,240,90,180,190};
 Canvas right(1,1);right.pixels={255,127,211,0};Canvas phaseZero(2,1);
 Canvas column(4,1);column.pixels[4]=255;Canvas half(1,1);half.pixels={128,0,255,0};
 const std::vector<const Canvas*> assets{&source,&second,&flow,&phase,&mask,&otherFlow,&otherPhase,&otherMask,&zeroSource,&line,&right,&phaseZero,&column,&half};
 std::vector<std::vector<uint8_t>> originals;for(const auto* asset:assets)originals.push_back(asset->pixels);
 GpuRenderer target;QuadRenderer renderer;std::string error;
 assert(target.begin_frame({++frames,320,180,0}));require(renderer.initialize(assets,error),error);
 Effect opacity;opacity.type="opacity";opacity.alpha=.83;opacity.mask=4;
 Effect wave;wave.type="waterwaves";wave.mask=4;wave.timeOffset=3;wave.water.speed=-1.37;wave.water.scale=2.3;
 wave.water.strength=-.05;wave.water.direction=.47;wave.water.exponent=1;wave.timeOffsetUvScale={.71,1.31};
 Effect spin;spin.type="spin";spin.speed=-.83;spin.phase=.17;spin.center={.43,.57};spin.ratio=1.13;spin.axis=.39;spin.masksize=.73;spin.feather=.17;
 Effect pulse;pulse.type="pulse";pulse.speed=-1.13;pulse.phase=.31;pulse.amount=.87;pulse.power=1.3;pulse.bounds={.13,.87};
 pulse.tintlow={.37,1.13,.71};pulse.tinthigh={1.27,.43,1.11};
 Effect shake;shake.type="shake";shake.flow=2;shake.timeOffset=3;shake.mask=4;
 shake.shake.speed=-1.37;shake.shake.strength=-.06;shake.shake.friction={1,1};shake.shake.bounds={.1,1.7};
 shake.flowUvScale={.71,1.31};shake.maskUvScale={1.17,.63};
 const std::vector<Effect> all{opacity,wave,spin,pulse,shake};
 Scene scene=base();scene.layers={quad(31,23,49,35)};
 // Each operation must really execute its GPU pass on ordinary inputs.
 expectedGpu=1;expectedCpu=0;
 for(const auto& effect:all){
  scene.layers[0].effects={effect};
  for(double time:{-.81,0.,1.23})compare(target,renderer,scene,assets,320,180,time,effect.type.c_str());
 }
 // Full shake boolean/noise/direction matrix with unit friction avoids phase-
 // dependent discontinuities while varying red/green, alpha-zero maps and UVs.
 for(bool noise:{false,true})for(int direction:{0,1,2})for(unsigned flags=0;flags<8;++flags){
  auto effect=shake;effect.shake.noise=noise;effect.shake.direction=direction;
  effect.flow=(flags&1)?2:-1;effect.timeOffset=(flags&2)?3:-1;effect.mask=(flags&4)?4:-1;
  scene.layers[0].effects={effect};
  const std::string label="shake48-noise-"+std::to_string(noise)+"-direction-"+std::to_string(direction)+"-flags-"+std::to_string(flags);
  compare(target,renderer,scene,assets,320,180,-.43,label.c_str());
 }
 // Authored aspect differs from both texture dimensions and output dimensions.
 // Camera-independent nonuniform scale must not become the effect's aspect.
 for(const auto& extent:{std::array<double,2>{49,35},{29,43}}){
  scene.layers={quad(31,23,extent[0],extent[1])};scene.layers[0].effects={spin};
  scene.layers[0].scaleX=-.81;scene.layers[0].scaleY=1.17;scene.layers[0].angle=23;
  compare(target,renderer,scene,assets,640,360,-.71,"spin-authored-aspect-not-source-or-world-scale",true);
 }
 scene=base();scene.layers={quad(31,23,49,35)};
 for(double power:{0.,.37,1.,16.})for(double speed:{-1.13,0.,1.37}){
  auto effect=pulse;effect.power=power;effect.speed=speed;scene.layers[0].effects={effect};
  const std::string label="pulse-power-"+std::to_string(power)+"-speed-"+std::to_string(speed);
  compare(target,renderer,scene,assets,320,180,-.371,label.c_str());
 }
 // Noncommuting and repeated operations preserve source-sized RGBA8 at every
 // pass; the draw counters distinguish this from an all-CPU success.
 const std::vector<std::vector<Effect>> chains{
  {opacity,wave,spin,pulse,shake},{shake,pulse,spin,wave,opacity},
  {spin,spin,pulse,pulse,shake,shake},{opacity,shake,opacity,wave,spin,pulse,shake}
 };
 for(const auto& chain:chains){
  scene=base();scene.layers={quad(28,21,41,29),quad(38,29,25,21,1)};
  scene.layers[0].effects=chain;scene.layers[1].effects=chain;
  for(auto& effect:scene.layers[1].effects){if(effect.mask>=0)effect.mask=7;if(effect.timeOffset>=0)effect.timeOffset=6;if(effect.flow>=0)effect.flow=5;}
  scene.layers[1].alpha=.61;scene.layers[0].color={.37,1.17,.81};
  expectedGpu=int(chain.size()*2);
  for(int width:{320,640,320})compare(target,renderer,scene,assets,width,width*9/16,-.43,"mixed-all-five-two-source-extents-resize");
 }
 scene=base();scene.layers={quad(31,23,49,35)};
 scene.layers[0].effects.clear();for(unsigned i=0;i<16;++i)scene.layers[0].effects.push_back(all[i%all.size()]);
 expectedGpu=16;compare(target,renderer,scene,assets,320,180,.27,"sixteen-mixed-rgba8-passes");
 const char* blends[]={"source-over","copy","lighter","multiply","screen","source-in","destination-in","destination-out"};
 expectedGpu=5;
 for(const char* blend:blends)for(double clearAlpha:{0.,.4,1.}){
  scene=base();scene.clearcolor[3]=clearAlpha;scene.layers={quad(27,20,39,29,1),quad(35,27,43,33)};
  scene.layers.back().blend=blend;scene.layers.back().effects=all;scene.layers.back().alpha=.57;scene.layers.back().color={1.19,.37,.83};
  compare(target,renderer,scene,assets,320,180,-.19,blend);
 }
 // All maps and source select independently prepared animation frames, before
 // shader dispatch. Negative times and duration boundaries must not reuse frame0.
 scene=base();scene.layers={quad(29,21,37,25)};scene.layers[0].angle=31;scene.layers[0].scaleX=-.8;scene.layers[0].scaleY=1.2;
 scene.layers[0].frames={{0,.25},{1,.75}};scene.layers[0].effects=all;
 for(auto& effect:scene.layers[0].effects){
  if(effect.mask>=0)effect.maskFrames={{4,.25},{7,.75}};
  if(effect.timeOffset>=0)effect.timeOffsetFrames={{3,.25},{6,.75}};
  if(effect.flow>=0)effect.flowFrames={{2,.25},{5,.75}};
 }
 for(double time:{0.,.249999,.25,.250001,.999999,1.,-.000001}){
  PreparedScene selected;require(prepare(selected,scene,assets,640,360,time,error,PrepareTarget::Gpu),error);
  const bool first=(time>=0&&time<.25)||time==1;assert(selected.layers[0].asset==(first?0:1));
  for(const auto& effect:selected.layers[0].effects){
   if(effect.mask>=0)assert(effect.mask==(first?4:7));
   if(effect.timeOffset>=0)assert(effect.timeOffset==(first?3:6));
   if(effect.flow>=0)assert(effect.flow==(first?2:5));
  }
  compare(target,renderer,scene,assets,640,360,time,"animated-all-five-source-flow-phase-mask-boundaries",true);
 }
 // Ordinary opacity before an unsafe operation must not execute first: fallback
 // evaluates the WHOLE chain from the immutable source with every map argument.
 expectedGpu=0;expectedCpu=1;
 for(unsigned variant=0;variant<5;++variant){
  scene=base();scene.layers={quad(31,23,49,35)};Effect effect=spin;
  if(variant==0)effect.ratio=1e8;
  if(variant==1){scene.layers[0].width=.001;scene.layers[0].height=1e5;}
  if(variant==2){effect=shake;effect.shake.friction={.37,2.13};}
  if(variant==3){effect=shake;effect.shake.bounds={1,1+1e-9};}
  if(variant==4){effect=pulse;effect.speed=0;effect.phase=.5;effect.amount=1e9;effect.power=16;effect.tintlow={0,0,0};effect.tinthigh={1e9,1e9,1e9};scene.layers[0].asset=8;}
  scene.layers[0].effects={opacity,effect,shake};
  const std::string label="whole-chain-cpu-fallback-variant-"+std::to_string(variant);
  compare(target,renderer,scene,assets,320,180,-.31,label.c_str());
 }
 // Analytical full-sized copy scene: routing remains the precision selector's
 // choice, while displaced-mask sampling must remain exact.
 expectedGpu=-1;expectedCpu=-1;
 // Original-UV masking would preserve texel0; correct displaced mask picks1.
 scene=base(4,1);scene.clearcolor={0,0,0,0};scene.layers={quad(2,.5,4,1,9)};scene.layers[0].blend="copy";
 Effect exact;exact.type="shake";exact.flow=10;exact.timeOffset=11;exact.mask=12;exact.shake.friction={1,2};
 const double scalar=2*std::pow(.998,2)-1;
 exact.shake.strength=std::sqrt(.25/(scalar*1.004));scene.layers[0].effects={exact};
 compare(target,renderer,scene,assets,320,180,double(liveshell_shake::turn/4),"analytical-displaced-mask-column-not-original-uv");
 for(int k=0;k<4;++k)assert(std::abs(int(target.pixels()[k])-int(line.pixels[4+k]))<=1);
 // A two-texel displacement with half coverage mixes endpoints0 and2, while
 // attenuation of the offset would incorrectly select the bright texel1.
 exact.mask=13;exact.shake.strength=std::sqrt(.5/(scalar*1.004));scene.layers[0].effects={exact};
 compare(target,renderer,scene,assets,320,180,double(liveshell_shake::turn/4),"analytical-half-mask-mixes-all-rgba-not-displacement");
 for(int k=0;k<4;++k)assert(std::abs(int(target.pixels()[k])-int(std::lround(line.pixels[k]*127./255+line.pixels[8+k]*128./255)))<=1);
 // Manual prepared corruption must reject even on invisible layers and before
 // touching a target that already contains the sentinel clear bytes.
 scene=base();scene.layers={quad(23,20,31,25),quad(37,28,31,27,1)};
 scene.layers[0].effects=all;scene.layers[1].effects=all;PreparedScene valid;
 require(prepare(valid,scene,assets,320,180,0,error,PrepareTarget::Gpu),error);
 auto bad=valid;bad.layers.back().effects=std::vector<Effect>(17,pulse);unchanged(target,renderer,bad,assets.size());
 for(bool hidden:{false,true}){
  bad=valid;bad.layers.back().visible=!hidden;bad.layers.back().effects[2].type="unknown";unchanged(target,renderer,bad,assets.size());
  for(double value:{std::numeric_limits<double>::quiet_NaN(),std::numeric_limits<double>::infinity(),1e10}){
   bad=valid;bad.layers.back().visible=!hidden;bad.layers.back().effects[2].center[0]=value;unchanged(target,renderer,bad,assets.size());
   bad=valid;bad.layers.back().visible=!hidden;bad.layers.back().effects[3].amount=value;unchanged(target,renderer,bad,assets.size());
   bad=valid;bad.layers.back().visible=!hidden;bad.layers.back().effects[4].shake.speed=value;unchanged(target,renderer,bad,assets.size());
  }
 }
 for(int invalid:{-2,99})for(unsigned role=0;role<3;++role){
  bad=valid;auto& effect=bad.layers.back().effects[4];if(role==0)effect.flow=invalid;else if(role==1)effect.timeOffset=invalid;else effect.mask=invalid;unchanged(target,renderer,bad,assets.size());
 }
 bad=valid;bad.layers.back().effects[2].mask=4;unchanged(target,renderer,bad,assets.size());
 bad=valid;bad.layers.back().effects[3].timeOffset=3;unchanged(target,renderer,bad,assets.size());
 bad=valid;bad.layers.back().effects[0].flow=2;unchanged(target,renderer,bad,assets.size());
 bad=valid;bad.layers.back().effects[2].ratio=0;unchanged(target,renderer,bad,assets.size());
 bad=valid;bad.layers.back().effects[3].power=16.1;unchanged(target,renderer,bad,assets.size());
 bad=valid;bad.layers.back().effects[4].shake.friction[0]=-1;unchanged(target,renderer,bad,assets.size());
 bad=valid;bad.layers.back().effects[4].flowUvScale={0,1};unchanged(target,renderer,bad,assets.size());
 bad=valid;bad.layers.back().effects[4].maskUvScale={1,0};unchanged(target,renderer,bad,assets.size());
 bad=valid;bad.layers.back().effects[4].timeOffsetUvScale={.5,1};unchanged(target,renderer,bad,assets.size());
 for(size_t i=0;i<assets.size();++i)assert(assets[i]->pixels==originals[i]);
 assert(target.make_current());assert(renderer.cleanup()&&renderer.cleanup());
 QuadRenderer replacement;require(replacement.initialize(assets,error),error);
 scene=base();scene.layers={quad(31,23,49,35)};scene.layers[0].effects=all;expectedGpu=5;expectedCpu=0;
 compare(target,replacement,scene,assets,640,360,-.71,"replacement-after-all-named-cleanup");
 assert(replacement.cleanup()&&replacement.cleanup());assert(glGetError()==GL_NO_ERROR);assert(target.cleanup());renderer.abandon_context();renderer.abandon_context();
 std::printf("scene_named_effects_gpu result=PASS frames=%u checked_pixels=%llu compared_channels=%llu max_channel_error=%d differing_channels=%llu error_gt_one_channels=%llu edge_pixels_excluded=%llu fully_transparent_rgb_channels_excluded=%llu gpu_effect_passes=%llu cpu_effect_layers=%llu\n",frames,checked,comparedChannels,maxChannelError,differingChannels,overOneChannels,skipped,transparentRgbChannels,gpuPasses,cpuLayers);
}
