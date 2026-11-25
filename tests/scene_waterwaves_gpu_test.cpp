// Actual Mesa waterwaves pixels against the authored CPU effect; no device code.
#include "../tools/gpu/frame_renderer.hpp"
#include "../tools/gpu/scene_effect_chain.hpp"
#include "../tools/gpu/scene_waterwaves_pass.hpp"
#include "../src/liveshell_layers.hpp"
#include <limits>
#include <vector>

using liveshell_canvas::Canvas;
using liveshell_gpu_scene::WaterwavesPass;
namespace {
unsigned frames = 0;
std::size_t checked = 0, differing = 0, overOne = 0;
int maxError = 0;
void require(bool value, const std::string& message) {
    if (!value) { std::fprintf(stderr, "waterwaves oracle: %s\n", message.c_str()); std::abort(); }
}
Canvas pattern(int w, int h, bool mask = false) {
    Canvas image(w, h);
    require(image.width == w && image.height == h, "valid pattern dimensions");
    for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) {
        const std::size_t at = (std::size_t(y) * w + x) * 4;
        image.pixels[at] = uint8_t((x * 73 + y * 47) % 256);
        image.pixels[at + 1] = uint8_t((x * 11 + y * 113 + 31) % 256);
        image.pixels[at + 2] = uint8_t((x * 173 + y * 17 + 99) % 256);
        image.pixels[at + 3] = mask ? 0 : uint8_t((x * 29 + y * 61) % 256);
    }
    return image;
}
GLuint upload(const Canvas& image) {
    GLuint texture = 0; glGenTextures(1, &texture);
    glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, texture);
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1); glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
    glPixelStorei(GL_UNPACK_SKIP_ROWS, 0); glPixelStorei(GL_UNPACK_SKIP_PIXELS, 0);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, image.width, image.height, 0,
                 GL_RGBA, GL_UNSIGNED_BYTE, image.pixels.data());
    // Leave default mipmap filtering and repeat wrap. The pass must establish
    // its own sampling rules without modifying borrowed texture parameters.
    require(glGetError() == GL_NO_ERROR, "upload source/mask"); return texture;
}
std::vector<uint8_t> read(GLuint texture, int w, int h) {
    std::vector<uint8_t> bytes(std::size_t(w) * h * 4);
    glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, texture);
    GLint actualW = 0, actualH = 0;
    glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_WIDTH, &actualW);
    glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_HEIGHT, &actualH);
    require(actualW == w && actualH == h, "output layout matches readback extent");
    glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
    glPixelStorei(GL_PACK_ALIGNMENT, 1); glPixelStorei(GL_PACK_ROW_LENGTH, 0);
    glPixelStorei(GL_PACK_SKIP_ROWS, 0); glPixelStorei(GL_PACK_SKIP_PIXELS, 0);
    glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, bytes.data());
    require(glGetError() == GL_NO_ERROR, "test-only output readback"); return bytes;
}
void hostile_state() {
    glEnable(GL_BLEND); glBlendFunc(GL_ZERO, GL_ZERO);
    glEnable(GL_SCISSOR_TEST); glScissor(0, 0, 0, 0);
    glEnable(GL_DEPTH_TEST); glEnable(GL_STENCIL_TEST); glEnable(GL_CULL_FACE);
    glEnable(GL_FRAMEBUFFER_SRGB); glEnable(GL_DITHER);
    glEnable(GL_RASTERIZER_DISCARD); glEnable(GL_COLOR_LOGIC_OP);
    glLogicOp(GL_CLEAR); glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
    glPolygonMode(GL_FRONT_AND_BACK, GL_LINE); glViewport(0, 0, 1, 1);
}

void compare(WaterwavesPass& pass,const Canvas& source,const Canvas& mask,const Canvas& phase,
             liveshell_layers::Effect effect,double time,const char* label,int tolerance=2) {
 const GLuint input=upload(source),map=upload(mask),offset=upload(phase),destination=upload(source);
 std::string error;require(liveshell_waterwaves::prepare(effect.water),"prepare CPU water params");
 Canvas expected(source.width,source.height);
 liveshell_layers::detail::effect(effect,source.pixels.data(),expected.pixels.data(),source.width,source.height,1,time,
   effect.mask<0?nullptr:&mask,effect.timeOffset<0?nullptr:&phase);
 hostile_state();
 require(pass.render_to(input,source.width,source.height,effect,time,effect.mask<0?0:map,
   effect.timeOffset<0?0:offset,destination,error),error);
 const auto actual=read(destination,source.width,source.height);
 int localMax=0;std::size_t localDiffering=0;
 for(size_t i=0;i<actual.size();++i){
  const int delta=std::abs(int(actual[i])-int(expected.pixels[i]));
  localMax=std::max(localMax,delta);maxError=std::max(maxError,delta);differing+=delta!=0;localDiffering+=delta!=0;overOne+=delta>1;++checked;
  if(delta>tolerance){std::fprintf(stderr,"waterwaves raw mismatch label=%s time=%.17g channel=%zu CPU=%u GPU=%u delta=%d\n",label,time,i,expected.pixels[i],actual[i],delta);std::abort();}
 }
 std::printf("waterwaves_shader case=%s time=%.5g max_channel_error=%d differing_channels=%zu\n",label,time,localMax,localDiffering);
 require(read(input,source.width,source.height)==source.pixels&&read(map,mask.width,mask.height)==mask.pixels&&
  read(offset,phase.width,phase.height)==phase.pixels,"borrowed pixels preserved");
 for(GLuint texture:{input,map,offset,destination})glDeleteTextures(1,&texture);
 ++frames;
}
}
int main(){
 liveshell_frame::GpuRenderer context;require(context.begin_frame({1,320,180,0}),"create EGL context");
 WaterwavesPass pass;std::string error;
 const Canvas source=pattern(19,13),mask=pattern(3,5,true),phase=pattern(8,2,true);
 liveshell_layers::Effect wave;wave.type="waterwaves";wave.water.speed=-1.37;wave.water.scale=-8.3;
 wave.water.strength=-.31;wave.water.direction=.47;wave.water.exponent=1.3;
 wave.water.speed2=-2.13;wave.water.scale2=5.7;wave.water.offset2=.79;
 wave.water.direction2=-.91;wave.water.exponent2=1.7;wave.timeOffsetUvScale={.71,1.31};
 unsigned branchMask=0;
 for(unsigned bits=0;bits<16;++bits){
  auto e=wave;e.mask=(bits&1)?0:-1;e.timeOffset=(bits&2)?0:-1;
  e.water.dualWaves=bool(bits&4);e.water.perspective=bool(bits&8);
  e.water.points={{{-.11,.03},{1.17,-.07},{.87,1.13},{.08,.91}}};
  const std::string label="all16-"+std::to_string(bits);
  for(double time:{-.81,0.,1.23})compare(pass,source,mask,phase,e,time,label.c_str());
  e.water.strength=0;
  e.water.perspectiveAmount=bits&1 ? -.14 : .18;
  const std::string scalarLabel="scalar16-"+std::to_string(bits);
  compare(pass,source,mask,phase,e,.63,scalarLabel.c_str());
  branchMask|=1u<<bits;
 }
 require(branchMask==65535,"all16 shader branches executed directly");
 // Long, unequal axes amplify loss of texel precision in the auxiliary maps.
 // Each direct pass uses the source-sized CPU effect as its pixel oracle.
 const Canvas wide=pattern(2047,13),tall=pattern(13,2047);
 const Canvas wideMap=pattern(2048,7,true),tallMap=pattern(7,2048,true);
 const Canvas sameWidth=pattern(2047,7,true),single=pattern(1,1,true);
 auto centered=wave;
 centered.water.direction=.1;
 centered.water.exponent=1;
 centered.mask=0;
 auto maskAxis=centered;
 maskAxis.water.direction=0;
 maskAxis.water.scale=0;
 maskAxis.water.speed=1.5707963267948966;
 maskAxis.water.strength=.6;
 compare(pass,wide,wideMap,phase,maskAxis,1,"mask-wide-mismatched",1);
 compare(pass,wide,sameWidth,phase,centered,.63,"mask-width-matched",1);
 compare(pass,wide,wide,phase,centered,.63,"mask-equal-size",1);
 compare(pass,wide,single,phase,centered,.63,"mask-single-texel",1);
 centered.water.direction=1.47;
 compare(pass,tall,tallMap,phase,centered,.63,"mask-tall-mismatched",1);
 centered.mask=-1;
 centered.timeOffset=0;
 centered.water.direction=.1;
 centered.timeOffsetUvScale={1,1};
 compare(pass,wide,mask,wide,centered,.63,"phase-equal-size",1);
 compare(pass,wide,mask,wideMap,centered,.63,"phase-wide-mismatched",1);
 centered.timeOffsetUvScale={.8472561,1.36412};
 compare(pass,wide,mask,wideMap,centered,.63,"phase-fractional-extent",1);
 centered.timeOffsetUvScale={16,.57216};
 compare(pass,wide,mask,wideMap,centered,.63,"phase-largest-split-scale",1);
 centered.timeOffsetUvScale={16.01,.57216};
 compare(pass,wide,mask,phase,centered,.63,"phase-general-scale-fallback",1);
 const Canvas highPhaseSource=pattern(512,288),highPhaseMask=pattern(512,288,true);
 const std::vector<const Canvas*> highPhaseAssets{&highPhaseMask,&phase};
 liveshell_layers::Effect highPhase;
 highPhase.type="waterwaves";
 highPhase.mask=0;
 highPhase.water.speed=5.5;
 highPhase.water.scale=177;
 highPhase.water.strength=.04;
 highPhase.water.direction=1.5707963267948966;
 highPhase.water.perspectiveAmount=.008;
 for(bool dual:{false,true}){
  auto e=highPhase;
  if(dual){
   e.water.direction=1.4835298641951802;
   e.water.scale=85;
   e.water.strength=.06;
   e.water.perspectiveAmount=.01;
   e.water.dualWaves=true;
   e.water.direction2=-.91;
   e.water.scale2=-66;
   e.water.offset2=.79;
   e.timeOffset=1;
   e.timeOffsetUvScale={.71,1.31};
  }
  require(liveshell_waterwaves::prepare(e.water),"prepare high-phase planar waterwaves");
  for(double time:{-17.125,0.,17.125}){
   require(liveshell_gpu_scene::EffectChain::float_candidate(e,time,highPhaseSource.width,
           highPhaseSource.height,highPhaseAssets),"high-phase planar waterwaves stay on GPU");
   compare(pass,highPhaseSource,highPhaseMask,phase,e,time,
           dual?"high-phase-planar-dual":"high-phase-planar-single",1);
  }
 }
 for(double exponent:{0.,.37,1.,16.}){
  auto e=wave;e.mask=e.timeOffset=0;e.water.exponent=exponent;e.water.exponent2=16-exponent;e.water.dualWaves=true;
  const std::string label="exponent-"+std::to_string(exponent);
  compare(pass,source,mask,phase,e,-.371,label.c_str());
 }
 for(double strength:{0.,-.43,.23}){
  auto e=wave;e.mask=e.timeOffset=0;e.water.strength=strength;
  compare(pass,source,mask,phase,e,.37,"strength");
 }
 // qz=1-2*v is exactly zero on source row 6 (v=.5), negative
 // on rows below. These call the shader directly, bypassing CPU fallback.
 for(bool dual:{false,true})for(bool phaseMapped:{false,true}){
  auto e=wave;e.mask=0;e.timeOffset=phaseMapped?0:-1;e.water.dualWaves=dual;
  e.water.perspective=true;e.water.points={{{0,0},{1,0},{1.0/3,1.0/3},{0,1.0/3}}};
  const std::string label=std::string("exact-horizon-negative-depth-dual-")+(dual?"1":"0")+"-phase-"+(phaseMapped?"1":"0");
  compare(pass,source,mask,phase,e,-.31,label.c_str());
 }
 // All sample coordinates are below the horizon: phase-map red still drives
 // both waves after base-phase suppression at negative homogeneous depth.
 for(bool dual:{false,true}){
  auto e=wave;e.timeOffset=0;e.water.dualWaves=dual;e.water.perspective=true;
  e.water.points={{{0,-2},{1,-2},{1.0/3,-5.0/3},{0,-5.0/3}}};
  require(liveshell_waterwaves::prepare(e.water),"negative-depth prepare");
  for(double u:{0.,1.})for(double v:{0.,1.})
   require(liveshell_homography2d::transform(e.water.inverse,u,v)[2]<0,"all source samples have negative homogeneous depth");
  compare(pass,source,mask,phase,e,.43,dual?"negative-depth-phase-dual":"negative-depth-phase-single");
  e.water.perspectiveAmount=.12;
  compare(pass,source,mask,phase,e,.43,dual?"negative-depth-scalar-dual":"negative-depth-scalar-single");
 }
 // signedSine(0,0) must be zero, so the entire RGBA8 image is identity.
 // CPU expected bytes are separately asserted to avoid trusting two pow(0,0)s.
 for(bool dual:{false,true}){
  auto e=wave;e.water.speed=e.water.speed2=0;e.water.scale=e.water.scale2=0;
  e.water.offset2=0;e.water.exponent=e.water.exponent2=0;e.water.dualWaves=dual;
  require(liveshell_waterwaves::prepare(e.water),"zero-phase CPU prepare");
  Canvas expected(source.width,source.height);
  liveshell_layers::detail::effect(e,source.pixels.data(),expected.pixels.data(),source.width,source.height,1,0);
  require(expected.pixels==source.pixels,"exponent-zero exact-zero-phase is identity");
  compare(pass,source,mask,phase,e,0,dual?"zero-phase-exponent-zero-dual":"zero-phase-exponent-zero-single");
 }
 // Direct pass preflight must preserve all owned-by-caller storage, including
 // rejected feedback destinations and textures with changed swizzles/layout.
 const GLuint input=upload(source),map=upload(mask),offset=upload(phase),destination=upload(source);
 auto reject=[&](GLuint src,int w,int h,GLuint m,GLuint p,GLuint dst){
  const auto before=read(destination,19,13),srcBefore=read(input,19,13),mapBefore=read(map,3,5),phaseBefore=read(offset,8,2);
  require(!pass.render_to(src,w,h,wave,.3,m,p,dst,error)&&!error.empty(),"preflight rejects malformed input");
  require(read(destination,19,13)==before&&read(input,19,13)==srcBefore&&read(map,3,5)==mapBefore&&read(offset,8,2)==phaseBefore,"preflight preserves all caller pixels and layout");
 };
 reject(input,19,13,map,offset,input);reject(input,19,13,destination,offset,destination);
 reject(input,19,13,map,destination,destination);reject(input,18,13,map,offset,destination);
 reject(input,19,13,map,offset,0);reject(0,19,13,map,offset,destination);
 const GLuint wrong=upload(pattern(12,9));const auto wrongBefore=read(wrong,12,9);
 reject(input,19,13,map,offset,wrong);require(read(wrong,12,9)==wrongBefore,"wrong layout retained");
 for(GLuint texture:{input,map,offset,destination}){
  glBindTexture(GL_TEXTURE_2D,texture);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_SWIZZLE_R,GL_BLUE);
  reject(input,19,13,map,offset,destination);
  glBindTexture(GL_TEXTURE_2D,texture);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_SWIZZLE_R,GL_RED);
  glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_BASE_LEVEL,1);reject(input,19,13,map,offset,destination);
  glBindTexture(GL_TEXTURE_2D,texture);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_BASE_LEVEL,0);
 }
 require(pass.cleanup(error)&&pass.cleanup(error),"idempotent cleanup");
 WaterwavesPass replacement;compare(replacement,source,mask,phase,wave,-.31,"replacement-after-cleanup");
 require(replacement.cleanup(error),error);
 for(GLuint texture:{input,map,offset,destination,wrong})glDeleteTextures(1,&texture);
 require(glGetError()==GL_NO_ERROR,"final GL error");require(context.cleanup(),"context cleanup");
 pass.abandon_context();pass.abandon_context();replacement.abandon_context();
 std::printf("scene_waterwaves_gpu result=PASS frames=%u checked_channels=%zu max_channel_error=%d differing_channels=%zu error_gt_one_channels=%zu error_gt_two_channels=0 branches=16\n",frames,checked,maxError,differing,overOne);
}
