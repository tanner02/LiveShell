// Actual EGL/Mesa normalized-quad rendering against the portable CPU oracle.
#include "../tools/gpu/frame_renderer.hpp"
#include "../tools/gpu/scene_quad_renderer.hpp"
#include "../src/liveshell_prepared_scene.hpp"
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
void require(bool ok,const std::string& error) {
 if(!ok){std::fprintf(stderr,"scene effect chain failure: %s\n",error.c_str());std::abort();}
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
  std::printf("scene_effect_chain rotated=%s edge_pixels_excluded=%u\n",label,localSkipped);}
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
void textRasterChain() {
 Canvas atlas(8,8),mask(32,32);
 for(int y=0;y<8;++y)for(int x=0;x<8;++x){
  auto* pixel=atlas.pixels.data()+(y*8+x)*4;
  pixel[0]=pixel[1]=pixel[2]=255;
  pixel[3]=x<4&&y<4?255:0;
 }
 for(int y=0;y<32;++y)for(int x=0;x<16;++x)mask.pixels[(y*32+x)*4]=255;
 const auto original=atlas.pixels;
 const std::vector<const Canvas*> assets{&atlas,&mask};
 Scene scene=base(320,180);scene.clearcolor={0,0,0,1};
 Font font;font.asset=0;font.atlasWidth=font.atlasHeight=8;font.em=font.ascent=4;
 font.glyphs={{65,0,0,4,4,0,4,4}};scene.fonts={font};
 Layer layer=quad(16,164,32,32);layer.font=0;layer.text="A";layer.fontSizePx=16;
 Effect opacity;opacity.type="opacity";opacity.alpha=.55;opacity.mask=1;
 Effect blur;blur.type="blurprecise3";layer.effects={opacity,blur};scene.layers={layer};
 GpuRenderer target;QuadRenderer renderer;std::string error;
 assert(target.begin_frame({++frames,320,180,0}));require(renderer.initialize(assets,error),error);
 const auto draw=[&] {
  PreparedScene prepared,decoded;std::vector<uint8_t> wire;
  require(prepare(prepared,scene,assets,320,180,0,error,PrepareTarget::Gpu),error);
  assert(prepared.layers[0].rasterText);
  require(liveshell_prepared::encode_scene(prepared,assets.size(),wire,error),error);
  require(liveshell_prepared::decode_scene(wire.data(),wire.size(),assets.size(),decoded,error),error);
  require(renderer.draw(decoded,target.framebuffer(),error),error);
  assert(renderer.last_gpu_effect_passes()==3&&renderer.last_cpu_effect_layers()==0);
  assert(target.read_frame());
  Canvas software(320,180);require(render(software,scene,assets,0,error),error);
  for(size_t i=0;i<software.pixels.size();++i)
   assert(std::abs(int(software.pixels[i])-int(target.pixels()[i]))<=1);
  return target.pixels()[(16*320+16)*4];
 };
 const auto opacityFirst=draw();
 std::reverse(scene.layers[0].effects.begin(),scene.layers[0].effects.end());
 const auto blurFirst=draw();
 assert(opacityFirst>0&&blurFirst==0);
 scene.layers[0].text.clear();assert(draw()==0);
 scene.layers[0]=layer;assert(draw()==opacityFirst);
 assert(atlas.pixels==original);
 assert(renderer.cleanup()&&target.cleanup());
}
}
int main() {
 textRasterChain();
 {
  Canvas source=pattern(512,433,true),mask=pattern(512,433);
  const std::vector<const Canvas*> assets{&source,&mask};
  GpuRenderer target;QuadRenderer renderer;std::string error;
  assert(target.begin_frame({++frames,320,180,0}));require(renderer.initialize(assets,error),error);
  Scene s=base(512,433);s.layers={quad(256,216.5,512,433)};
  Effect wave;wave.type="waterwaves";wave.mask=1;
  wave.water.strength=.23;wave.water.scale=10.88;wave.water.exponent=1.46;
  s.layers[0].effects={wave};
  for(double time:{0.,.37,2.125}){
   compare(target,renderer,s,assets,320,180,time,"waterwaves-medium-source-precision");
   assert(renderer.last_gpu_effect_passes()==1&&renderer.last_cpu_effect_layers()==0);
  }
  assert(renderer.cleanup()&&target.cleanup());
 }
 Canvas source=pattern(19,13),second=pattern(11,7),mask=pattern(3,5),phase=pattern(8,2),otherMask=pattern(7,4),otherPhase=pattern(2,9);
 Canvas largeMask=pattern(997,307),largePhase=pattern(613,181);
 Canvas whitePhase(1,1);whitePhase.pixels={255,255,255,255};
 // Keep asymmetric hidden RGB and unrelated map channels/alpha. Only red maps
 // coverage and phase, including texels with zero alpha.
 for(size_t i=0;i<source.pixels.size();i+=12)source.pixels[i+3]=0;
 for(size_t i=0;i<second.pixels.size();i+=4){second.pixels[i]=uint8_t(255-second.pixels[i]);second.pixels[i+3]=uint8_t((i*23)%256);}
 for(Canvas* map:{&mask,&phase,&otherMask,&otherPhase,&largeMask,&largePhase})for(size_t i=0;i<map->pixels.size();i+=4){
  map->pixels[i]=uint8_t((i*37+map->width*19+map->height*7)%256);
  map->pixels[i+1]=uint8_t(255-map->pixels[i]);map->pixels[i+2]=211;map->pixels[i+3]=0;
 }
 const std::vector<const Canvas*> assets{&source,&second,&mask,&phase,&otherMask,&otherPhase,&largeMask,&largePhase,&whitePhase};
 std::vector<std::vector<uint8_t>> original;for(const Canvas* asset:assets)original.push_back(asset->pixels);
 GpuRenderer target;QuadRenderer renderer;std::string error;
 assert(target.begin_frame({++frames,320,180,0}));require(renderer.initialize(assets,error),error);
 Effect opacity;opacity.type="opacity";opacity.alpha=.73;opacity.mask=2;
 Effect wave;wave.type="waterwaves";wave.water.speed=-1.37;wave.water.scale=-8.3;
 wave.water.strength=-.31;wave.water.direction=.47;wave.water.exponent=.65;
 wave.water.speed2=-2.13;wave.water.scale2=5.7;wave.water.offset2=.79;
 wave.water.direction2=-.91;wave.water.exponent2=1.3;
 wave.timeOffsetUvScale={.71,1.31};
 Scene s=base();s.layers={quad(30,23,49,35)};
 // All 16 independent mask, phase-map, dual-wave and perspective branches.
 for(unsigned bits=0;bits<16;++bits){
  Effect e=wave;e.water.exponent=1.1;e.water.exponent2=1.3;e.water.strength=.09;
  e.water.scale=-2.3;e.water.scale2=3.7;
  e.mask=(bits&1)?2:-1;e.timeOffset=(bits&2)?3:-1;
  e.water.dualWaves=bool(bits&4);e.water.perspective=bool(bits&8);
  e.water.points={{{-.11,.03},{1.17,-.07},{.87,1.13},{.08,.91}}};
  s.layers[0].effects={e};
  for(double time:{-.81,0.,1.23}){
   const std::string label="all-water-branches-"+std::to_string(bits);
   compare(target,renderer,s,assets,320,180,time,label.c_str());
   assert(renderer.last_gpu_effect_passes()==1&&renderer.last_cpu_effect_layers()==0);
  }
 }
 wave.mask=2;wave.timeOffset=3;wave.water.dualWaves=true;
 for(double exponent:{0.,.37,1.,16.})for(double strength:{-.43,0.,.23}){
  Effect e=wave;e.water.exponent=exponent;e.water.exponent2=16-exponent;e.water.strength=strength;
  s.layers[0].effects={e};const std::string label="exponent-"+std::to_string(exponent)+"-strength-"+std::to_string(strength);
  compare(target,renderer,s,assets,320,180,-.371,label.c_str());
 }
 // Every pass writes source-sized RGBA8 before the next pass reads it. Order,
 // repeated passes and varying masks must survive both ping-pong reuse and resize.
 Effect mildWave=wave;mildWave.water.exponent=1.1;mildWave.water.strength=.09;
 mildWave.water.scale=-2.3;mildWave.water.scale2=3.7;
 s.layers[0].effects={opacity,mildWave,opacity,mildWave};
 compare(target,renderer,s,assets,320,180,.27,"forced-gpu-mixed-chain");
 assert(renderer.last_gpu_effect_passes()==4&&renderer.last_cpu_effect_layers()==0);

 Effect largeMaps=mildWave;largeMaps.water.strength=.33;largeMaps.water.scale=13;
 largeMaps.mask=6;largeMaps.timeOffset=7;largeMaps.timeOffsetUvScale={.7381,1.319};
 s.layers[0].effects={opacity,largeMaps};
 for(double time:{-.37,0.,17.125}){
  compare(target,renderer,s,assets,320,180,time,"waterwaves-large-mismatched-mask-phase");
  assert(renderer.last_gpu_effect_passes()==2&&renderer.last_cpu_effect_layers()==0);
 }

 Effect waterflow;waterflow.type="waterflow";waterflow.flow=4;waterflow.timeOffset=5;
 waterflow.flowUvScale={.71,.83};waterflow.waterflow.speed=-.71;
 waterflow.waterflow.strength=1.9;waterflow.waterflow.phaseScale=2.3;
 s.layers[0].effects={waterflow,opacity,waterflow};
 compare(target,renderer,s,assets,320,180,-.63,"waterflow-gpu-ping-pong");
 assert(renderer.last_gpu_effect_passes()==3&&renderer.last_cpu_effect_layers()==0);
 s.layers[0].effects={waterflow,wave,opacity};
 compare(target,renderer,s,assets,320,180,.29,"waterflow-whole-chain-fallback");
 assert(renderer.last_gpu_effect_passes()==0&&renderer.last_cpu_effect_layers()==1);

 Effect reversedShake;reversedShake.type="shake";reversedShake.flow=4;reversedShake.timeOffset=3;
 reversedShake.shake.bounds={1,0};reversedShake.shake.strength=.025;
 s.layers[0].effects={reversedShake};
 compare(target,renderer,s,assets,320,180,.29,"shake-descending-bounds");
 assert(renderer.last_gpu_effect_passes()==1&&renderer.last_cpu_effect_layers()==0);

 reversedShake.timeOffset=8;reversedShake.shake.bounds={.5+1e-9,.5};
 s.layers[0].effects={reversedShake};
 compare(target,renderer,s,assets,320,180,.29,"shake-descending-bounds-float-collapse");
 assert(renderer.last_gpu_effect_passes()==0&&renderer.last_cpu_effect_layers()==1);

 Effect indexedShake;indexedShake.type="shake";indexedShake.flow=4;indexedShake.timeOffset=3;
 indexedShake.mask=2;indexedShake.shake.friction={.79,.79};indexedShake.shake.bounds={.53,.56};
 indexedShake.shake.strength=.75;
 Effect secondShake=indexedShake;secondShake.shake.noise=true;
 secondShake.shake.friction={1.2,.43};secondShake.shake.bounds={.88,.91};
 secondShake.shake.speed=-.7;
 Effect uniformShake=indexedShake;uniformShake.timeOffset=-1;
 uniformShake.shake.friction={1,3};uniformShake.shake.bounds={.998,.98};
 uniformShake.shake.speed=.8;
 s.layers[0].effects={indexedShake,opacity,secondShake,uniformShake};
 for(double time:{.511,1.915,1.9635,2.04,9.8125}){
  compare(target,renderer,s,assets,320,180,time,"shake-indexed-reuse-and-strong-uniform-mask");
  assert(renderer.last_gpu_effect_passes()==4&&renderer.last_cpu_effect_layers()==0);
 }

 s=base();s.layers={quad(32,24,64,48),quad(32,24,64,48,-1)};
 s.layers.back().effects={waterflow};
 compare(target,renderer,s,assets,320,180,.29,"waterflow-composition-capture");
 assert(renderer.last_gpu_effect_passes()==1&&renderer.last_cpu_effect_layers()==0);

 Effect tint;tint.type="tint";tint.mask=2;tint.maskUvScale={.74,.825};
 tint.tint=liveshell_tint::Params{0,{.8,.1,.33},.63,true};
 Effect tintColor=tint;tintColor.tint->blendMode=28;
 s.layers.back().effects={tint,opacity,tintColor};
 compare(target,renderer,s,assets,320,180,.29,"tint-composition-ordered-alpha-and-color");
 assert(renderer.last_gpu_effect_passes()==3&&renderer.last_cpu_effect_layers()==0);

 Effect textureBlend;textureBlend.type="textureblend";textureBlend.flow=1;textureBlend.flowUvScale={.83,.72};
 textureBlend.textureBlend=liveshell_texture_blend::Params{2,1.31};
 s.layers.back().effects={opacity,textureBlend,tintColor};
 compare(target,renderer,s,assets,320,180,.29,"texture-blend-composition-alpha-and-order");
 assert(renderer.last_gpu_effect_passes()==3&&renderer.last_cpu_effect_layers()==0);

 const std::vector<std::vector<Effect>> chains{
  {opacity,wave},{wave,opacity},{wave,wave},{opacity,opacity},
  {opacity,wave,opacity,wave},{wave,opacity,wave,opacity}
 };
 for(const auto& chain:chains){
  s.layers={quad(28,21,41,29),quad(38,29,25,21,1)};
  s.layers[0].effects=chain;s.layers[1].effects=chain;
  s.layers[1].effects.front().mask=4;s.layers[1].alpha=.61;s.layers[0].color={.37,1.17,.81};
  for(int width:{320,640,320})compare(target,renderer,s,assets,width,width*9/16,-.43,"mixed-repeated-chain-resize");
 }
 s=base();s.layers={quad(32,24,57,41)};
 for(unsigned count:{1u,2u,7u,16u}){
  s.layers[0].effects.clear();
  for(unsigned i=0;i<count;++i){Effect e=(i%2)?wave:opacity;if(e.type=="opacity")e.alpha=1.19;e.mask=(i%3)?2:4;s.layers[0].effects.push_back(e);}
  compare(target,renderer,s,assets,320,180,.27,"chain-through-sixteen-rgba8-passes");
 }
 const char* blends[]={"source-over","copy","lighter","multiply","screen","source-in","destination-in","destination-out"};
 for(const char* blend:blends)for(double backdropAlpha:{0.,.4,1.}){
  s=base();s.clearcolor[3]=backdropAlpha;s.layers={quad(27,20,39,29,1),quad(35,27,43,33)};
  s.layers.back().blend=blend;s.layers.back().effects={opacity,wave,opacity};
  s.layers.back().alpha=.57;s.layers.back().color={1.19,.37,.83};
  compare(target,renderer,s,assets,320,180,-.19,blend);
 }
 // Source, mask and phase choose independently prepared animated frames.
 s=base();s.layers={quad(29,21,37,25)};s.layers[0].angle=31;s.layers[0].scaleX=-.8;s.layers[0].scaleY=1.2;
 s.layers[0].frames={{0,.25},{1,.75}};s.layers[0].effects={opacity,wave};
 for(auto& e:s.layers[0].effects)e.maskFrames={{2,.25},{4,.75}};
 s.layers[0].effects.back().timeOffsetFrames={{3,.25},{5,.75}};
 for(double time:{0.,.249999,.25,.250001,.999999,1.,-.000001}){
  PreparedScene selected;require(prepare(selected,s,assets,640,360,time,error,PrepareTarget::Gpu),error);
  const bool first=(time>=0&&time<.25)||time==1;
  assert(selected.layers[0].asset==(first?0:1));
  for(const auto& e:selected.layers[0].effects)assert(e.mask==(first?2:4));
  assert(selected.layers[0].effects.back().timeOffset==(first?3:5));
  compare(target,renderer,s,assets,640,360,time,"animated-source-mask-phase-boundaries",true);
 }
 // These legal doubles are unsafe in float phase/projection math and must
 // preserve CPU effect semantics through the renderer's exact effect fallback.
 s=base();s.layers={quad(32,24,53,39)};
 for(unsigned variant=0;variant<5;++variant){
  Effect e=wave;
  if(variant==0){e.water.speed=1e9;e.water.scale=1e9;e.water.offset2=1e9;}
  if(variant==1){e.water.direction=1e9;e.water.direction2=-1e9;e.water.strength=1e9;}
  if(variant==2){e.water.perspective=true;e.water.points={{{0,0},{1,0},{-1,-1},{0,-1}}};}
  // Inverse depth 1-2*v crosses the exact source-row center at v=.5.
  if(variant==3){e.water.perspective=true;e.water.points={{{0,0},{1,0},{1.0/3,1.0/3},{0,1.0/3}}};}
  if(variant==4){e.water.scale=-1e9;e.water.speed2=1e9;e.timeOffsetUvScale={1e9,.000001};}
  s.layers[0].effects={opacity,e,opacity};
  for(double time:{-1e9,-.31,1e9}){
   compare(target,renderer,s,assets,320,180,time,"float-unsafe-exact-effect-fallback");
   assert(renderer.last_cpu_effect_layers()==1&&renderer.last_gpu_effect_passes()==0);
  }
 }
 s=base();s.layers={quad(32,24,53,39)};s.layers[0].effects={opacity,wave,opacity};
 compare(target,renderer,s,assets,320,180,-.31,"poisoned-state-exact-fallback");
 assert(renderer.last_cpu_effect_layers()==1&&renderer.last_gpu_effect_passes()==0);
 // Manual prepared mutations must fail before any output clear or draw.
 s=base();s.layers={quad(23,20,31,25),quad(37,28,31,27,1)};
 s.layers[0].effects={wave};s.layers[1].effects={opacity,wave};PreparedScene valid;
 require(prepare(valid,s,assets,320,180,0,error,PrepareTarget::Gpu),error);
 auto bad=valid;bad.layers.back().effects=std::vector<Effect>(liveshell_source_shader::maxLayerEffects+1,opacity);unchanged(target,renderer,bad,assets.size());
 bad=valid;bad.layers.back().effects.back().type="arbitrary-material";unchanged(target,renderer,bad,assets.size());
 for(int invalid:{-2,99})for(bool phaseMap:{false,true}){
  bad=valid;if(phaseMap)bad.layers.back().effects.back().timeOffset=invalid;else bad.layers.back().effects.back().mask=invalid;
  unchanged(target,renderer,bad,assets.size());
 }
 for(double value:{std::numeric_limits<double>::quiet_NaN(),std::numeric_limits<double>::infinity(),1e10}){
  bad=valid;bad.layers.back().effects.back().water.speed=value;unchanged(target,renderer,bad,assets.size());
  bad=valid;bad.layers.back().effects.front().alpha=value;unchanged(target,renderer,bad,assets.size());
 }
 for(double exponent:{-1.,16.01}){
  bad=valid;bad.layers.back().effects.back().water.exponent=exponent;unchanged(target,renderer,bad,assets.size());
 }
 bad=valid;bad.layers.back().effects.back().timeOffsetUvScale={0,1};unchanged(target,renderer,bad,assets.size());
 bad=valid;auto& invalidWater=bad.layers.back().effects.back().water;invalidWater.perspective=true;
 invalidWater.points={{{0,0},{0,0},{0,0},{0,0}}};unchanged(target,renderer,bad,assets.size());
 bad=valid;waterflow.flow=-1;bad.layers.back().effects.back()=waterflow;
 unchanged(target,renderer,bad,assets.size());
 for(size_t i=0;i<assets.size();++i)assert(assets[i]->pixels==original[i]);
 assert(target.make_current());assert(renderer.cleanup()&&renderer.cleanup());
 QuadRenderer replacement;require(replacement.initialize(assets,error),error);
 s=base();s.layers={quad(32,24,51,37)};s.layers[0].effects={opacity,wave,opacity,wave};
 compare(target,replacement,s,assets,640,360,-.71,"fresh-renderer-after-cleanup-effect-chain");
 assert(replacement.cleanup()&&replacement.cleanup());assert(glGetError()==GL_NO_ERROR);
 assert(target.cleanup());renderer.abandon_context();renderer.abandon_context();
 std::printf("scene_effect_chain_gpu result=PASS frames=%u checked_pixels=%llu edge_pixels_excluded=%llu fully_transparent_rgb_channels_excluded=%llu compared_channels=%llu max_channel_error=%d differing_channels=%llu error_gt_one_channels=%llu\n",frames,checked,skipped,transparentRgbChannels,comparedChannels,maxChannelError,differingChannels,overOneChannels);
}
