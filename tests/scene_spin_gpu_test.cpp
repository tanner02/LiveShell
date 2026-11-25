// Actual Mesa spin pixels against the canonical CPU effect; no CPU fallback.
#include "../tools/gpu/frame_renderer.hpp"
#include "../tools/gpu/scene_spin_pass.hpp"
#include <limits>
#include <vector>

using liveshell_canvas::Canvas;
using liveshell_gpu_scene::SpinPass;
using liveshell_layers::Effect;
namespace {
unsigned frames=0;
std::size_t checked=0,differing=0,overOne=0;
int maxError=0;
void require(bool value,const std::string& message) {
 if(!value){std::fprintf(stderr,"spin oracle: %s\n",message.c_str());std::abort();}
}
Canvas pattern(int w,int h) {
 Canvas image(w,h);
 for(int y=0;y<h;++y)for(int x=0;x<w;++x){
  const std::size_t at=(std::size_t(y)*w+x)*4;
  image.pixels[at]=uint8_t((x*73+y*47+19)%256);
  image.pixels[at+1]=uint8_t((x*11+y*113+31)%256);
  image.pixels[at+2]=uint8_t((x*173+y*17+99)%256);
  image.pixels[at+3]=(x+y)%5?uint8_t((x*29+y*61)%256):0;
 }
 return image;
}
GLuint upload(const Canvas& image) {
 GLuint texture=0;glGenTextures(1,&texture);
 glActiveTexture(GL_TEXTURE0);glBindTexture(GL_TEXTURE_2D,texture);
 glBindBuffer(GL_PIXEL_UNPACK_BUFFER,0);
 glPixelStorei(GL_UNPACK_ALIGNMENT,1);glPixelStorei(GL_UNPACK_ROW_LENGTH,0);
 glPixelStorei(GL_UNPACK_SKIP_ROWS,0);glPixelStorei(GL_UNPACK_SKIP_PIXELS,0);
 glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,image.width,image.height,0,GL_RGBA,GL_UNSIGNED_BYTE,image.pixels.data());
 require(glGetError()==GL_NO_ERROR,"upload");return texture;
}
std::vector<uint8_t> read(GLuint texture,int w,int h) {
 std::vector<uint8_t> pixels(std::size_t(w)*h*4);
 glActiveTexture(GL_TEXTURE0);glBindTexture(GL_TEXTURE_2D,texture);
 GLint actualW=0,actualH=0;glGetTexLevelParameteriv(GL_TEXTURE_2D,0,GL_TEXTURE_WIDTH,&actualW);
 glGetTexLevelParameteriv(GL_TEXTURE_2D,0,GL_TEXTURE_HEIGHT,&actualH);
 require(actualW==w&&actualH==h,"readback extent");
 glBindBuffer(GL_PIXEL_PACK_BUFFER,0);glPixelStorei(GL_PACK_ALIGNMENT,1);
 glPixelStorei(GL_PACK_ROW_LENGTH,0);glPixelStorei(GL_PACK_SKIP_ROWS,0);glPixelStorei(GL_PACK_SKIP_PIXELS,0);
 glGetTexImage(GL_TEXTURE_2D,0,GL_RGBA,GL_UNSIGNED_BYTE,pixels.data());
 require(glGetError()==GL_NO_ERROR,"test-only readback");return pixels;
}
std::vector<GLint> parameters(GLuint texture) {
 glActiveTexture(GL_TEXTURE0);glBindTexture(GL_TEXTURE_2D,texture);std::vector<GLint> result;
 for(GLenum name:{GL_TEXTURE_MIN_FILTER,GL_TEXTURE_MAG_FILTER,GL_TEXTURE_WRAP_S,GL_TEXTURE_WRAP_T,
  GL_TEXTURE_BASE_LEVEL,GL_TEXTURE_MAX_LEVEL,GL_TEXTURE_SWIZZLE_R,GL_TEXTURE_SWIZZLE_G,
  GL_TEXTURE_SWIZZLE_B,GL_TEXTURE_SWIZZLE_A}){
  GLint value=0;glGetTexParameteriv(GL_TEXTURE_2D,name,&value);result.push_back(value);
 }
 require(glGetError()==GL_NO_ERROR,"parameter snapshot");return result;
}
void hostileState() {
 glEnable(GL_BLEND);glBlendFunc(GL_ZERO,GL_ZERO);
 glEnable(GL_SCISSOR_TEST);glScissor(0,0,0,0);
 glEnable(GL_DEPTH_TEST);glEnable(GL_STENCIL_TEST);glEnable(GL_CULL_FACE);
 glEnable(GL_FRAMEBUFFER_SRGB);glEnable(GL_DITHER);glEnable(GL_RASTERIZER_DISCARD);
 glEnable(GL_COLOR_LOGIC_OP);glLogicOp(GL_CLEAR);
 glColorMask(GL_FALSE,GL_FALSE,GL_FALSE,GL_FALSE);glPolygonMode(GL_FRONT_AND_BACK,GL_LINE);
 glViewport(0,0,1,1);glUseProgram(0);glBindVertexArray(0);
 glBindFramebuffer(GL_FRAMEBUFFER,0);glDrawBuffer(GL_NONE);glReadBuffer(GL_NONE);
 glActiveTexture(GL_TEXTURE3);glBindTexture(GL_TEXTURE_2D,0);
}
void compare(SpinPass& pass,const Canvas& source,const Effect& effect,double aspect,double time,const char* label,GLuint coverage=0) {
 const GLuint input=upload(source),destination=upload(pattern(source.width,source.height));
 const auto inputParams=parameters(input),destParams=parameters(destination);
 Canvas expected(source.width,source.height);
 liveshell_layers::detail::effect(effect,source.pixels.data(),expected.pixels.data(),source.width,source.height,aspect,time);
 GLuint sampler=0;glGenSamplers(1,&sampler);glSamplerParameteri(sampler,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
 glSamplerParameteri(sampler,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);glSamplerParameteri(sampler,GL_TEXTURE_MIN_FILTER,GL_NEAREST);
 glBindSampler(0,sampler);hostileState();std::string error;
 require(pass.render_to(input,source.width,source.height,effect,aspect,time,destination,error,coverage),error);
 const auto actual=read(destination,source.width,source.height);
 int localMax=0;std::size_t localDiffering=0;
 for(std::size_t i=0;i<actual.size();++i){
  const int delta=std::abs(int(actual[i])-int(expected.pixels[i]));
  localMax=std::max(localMax,delta);maxError=std::max(maxError,delta);
  differing+=delta!=0;localDiffering+=delta!=0;overOne+=delta>1;++checked;
  if(delta>2){std::fprintf(stderr,"spin mismatch case=%s aspect=%.17g time=%.17g channel=%zu CPU=%u GPU=%u delta=%d\n",
   label,aspect,time,i,expected.pixels[i],actual[i],delta);std::abort();}
 }
 require(read(input,source.width,source.height)==source.pixels,"source including hidden RGB preserved");
 require(parameters(input)==inputParams&&parameters(destination)==destParams,"borrowed texture parameters preserved");
 std::printf("spin_shader case=%s max_channel_error=%d differing_channels=%zu\n",label,localMax,localDiffering);
 glDeleteSamplers(1,&sampler);glDeleteTextures(1,&input);glDeleteTextures(1,&destination);++frames;
}
void rejections(SpinPass& pass,const Canvas& source,const Effect& valid) {
 const GLuint input=upload(source),destination=upload(source),wrong=upload(pattern(12,9));
 GLuint invalid=0;glGenTextures(1,&invalid);
 auto reject=[&](GLuint src,int w,int h,const Effect& effect,double aspect,double time,GLuint dst){
  const auto before=read(destination,source.width,source.height),inputBefore=read(input,source.width,source.height);
  const auto srcParams=parameters(input),destParams=parameters(destination);
  const auto wrongBefore=read(wrong,12,9);
  std::string error;
  require(!pass.render_to(src,w,h,effect,aspect,time,dst,error)&&!error.empty(),"invalid render rejects with error");
  require(read(destination,source.width,source.height)==before&&read(input,source.width,source.height)==inputBefore&&
   read(wrong,12,9)==wrongBefore,"rejection preserves input and destination storage");
  require(parameters(input)==srcParams&&parameters(destination)==destParams,"rejection preserves parameters");
 };
 auto badEffect=[&](const Effect& e){reject(input,source.width,source.height,e,1.7,-.3,destination);};
 for(int w:{0,-1,2049,source.width-1})reject(input,w,source.height,valid,1.7,0,destination);
 for(int h:{0,-1,2049,source.height-1})reject(input,source.width,h,valid,1.7,0,destination);
 reject(0,source.width,source.height,valid,1.7,0,destination);
 reject(input,source.width,source.height,valid,1.7,0,0);
 reject(input,source.width,source.height,valid,1.7,0,input);
 reject(input,source.width,source.height,valid,1.7,0,wrong);
 reject(invalid,source.width,source.height,valid,1.7,0,destination);
 reject(input,source.width,source.height,valid,1.7,0,invalid);
 glBindTexture(GL_TEXTURE_2D,invalid);
 reject(invalid,source.width,source.height,valid,1.7,0,destination);
 glBindTexture(GL_TEXTURE_2D,invalid);glTexImage2D(GL_TEXTURE_2D,0,GL_RGB8,source.width,source.height,0,GL_RGB,GL_UNSIGNED_BYTE,nullptr);
 const auto invalidBefore=read(invalid,source.width,source.height);
 reject(invalid,source.width,source.height,valid,1.7,0,destination);
 reject(input,source.width,source.height,valid,1.7,0,invalid);
 require(read(invalid,source.width,source.height)==invalidBefore,"wrong format storage retained");
 for(GLuint texture:{input,destination}){
  glBindTexture(GL_TEXTURE_2D,texture);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_BASE_LEVEL,1);
  reject(input,source.width,source.height,valid,1.7,0,destination);
  glBindTexture(GL_TEXTURE_2D,texture);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_BASE_LEVEL,0);
  for(GLenum channel:{GL_TEXTURE_SWIZZLE_R,GL_TEXTURE_SWIZZLE_G,GL_TEXTURE_SWIZZLE_B,GL_TEXTURE_SWIZZLE_A}){
   glTexParameteri(GL_TEXTURE_2D,channel,GL_ONE);reject(input,source.width,source.height,valid,1.7,0,destination);
   glBindTexture(GL_TEXTURE_2D,texture);
   glTexParameteri(GL_TEXTURE_2D,channel,channel==GL_TEXTURE_SWIZZLE_R?GL_RED:channel==GL_TEXTURE_SWIZZLE_G?GL_GREEN:channel==GL_TEXTURE_SWIZZLE_B?GL_BLUE:GL_ALPHA);
  }
 }
 for(double bad:{std::numeric_limits<double>::quiet_NaN(),std::numeric_limits<double>::infinity(),-std::numeric_limits<double>::infinity(),1.1e9,-1.1e9}){
  reject(input,source.width,source.height,valid,bad,0,destination);
  reject(input,source.width,source.height,valid,1.7,bad,destination);
  for(unsigned field=0;field<8;++field){auto e=valid;
   double* fields[]={&e.speed,&e.phase,&e.center[0],&e.center[1],&e.ratio,&e.masksize,&e.feather,&e.axis};
   *fields[field]=bad;badEffect(e);
  }
 }
 for(double bad:{0.,-1.,1e-9}){auto e=valid;e.ratio=bad;badEffect(e);}
 for(double bad:{0.,-1.})reject(input,source.width,source.height,valid,bad,0,destination);
 // Canonically valid values can exceed the approximate shader's arithmetic
 // domain. They must fail before drawing so the caller can choose fallback.
 reject(input,source.width,source.height,valid,1e-300,0,destination);
 {auto e=valid;e.masksize=1e9;e.feather=0;badEffect(e);}
 {auto e=valid;e.center={1e9,1e9};e.ratio=1e9;
  reject(input,source.width,source.height,e,1e9,0,destination);}
 {auto e=valid;e.masksize=-.1;badEffect(e);e=valid;e.feather=-.1;badEffect(e);e=valid;e.type="opacity";badEffect(e);}
 for(int index:{-2,0}){auto e=valid;e.mask=index;badEffect(e);e=valid;e.flow=index;badEffect(e);e=valid;e.timeOffset=index;badEffect(e);}
 for(unsigned field=0;field<3;++field){auto e=valid;
  if(field==0)e.maskFrames.push_back({0,.1});else if(field==1)e.flowFrames.push_back({0,.1});else e.timeOffsetFrames.push_back({0,.1});badEffect(e);
  e=valid;if(field==0)e.maskAnimationRate=2;else if(field==1)e.flowAnimationRate=2;else e.timeOffsetAnimationRate=2;badEffect(e);
  for(unsigned component=0;component<2;++component){e=valid;
   if(field==0)e.maskUvScale[component]=.5;else if(field==1)e.flowUvScale[component]=.5;else e.timeOffsetUvScale[component]=.5;badEffect(e);
  }
 }
 std::string error;require(pass.cleanup(error)&&pass.cleanup(error),"idempotent cleanup");
 require(glIsTexture(input)&&glIsTexture(destination)&&read(input,source.width,source.height)==source.pixels&&
  read(destination,source.width,source.height)==source.pixels,"cleanup preserves caller texture lifetime and bytes");
 require(pass.initialize(error)&&pass.initialize(error),"initialize reusable and idempotent");
 hostileState();require(pass.render_to(input,source.width,source.height,valid,1.7,-.3,destination,error),error);
 require(pass.cleanup(error),error);
 for(GLuint texture:{input,destination,wrong,invalid})glDeleteTextures(1,&texture);
}
}
int main() {
 liveshell_frame::GpuRenderer context;require(context.begin_frame({1,320,180,0}),"create EGL context");
 SpinPass pass;const Canvas source=pattern(37,23);Effect e;e.type="spin";
 e.speed=-.73;e.phase=.137;e.center={.27,.63};e.ratio=1.83;e.axis=.47;e.masksize=.61;e.feather=.093;
 // Authored aspect intentionally differs from 37/23. Straight RGBA includes
 // nonzero hidden RGB at alpha zero; every output byte participates in oracle.
 for(double aspect:{.63,1.7,2.41})for(double time:{-.81,0.,1.23})compare(pass,source,e,aspect,time,"offcenter-axis-ellipse");
 for(double ratio:{.43,1.,2.7}){auto f=e;f.ratio=ratio;f.masksize=4;f.feather=0;
  for(double time:{-.31,.71})compare(pass,source,f,.71,time,"repeat-both-axis-seams");}
 for(double size:{0.,.27,.5})for(double feather:{0.,.000001,.002}){
  auto f=e;f.masksize=size;f.feather=feather;compare(pass,source,f,1.7,-.371,"zero-and-narrow-mask");}
 // Put an actual pixel inside the ten-micro-unit transition even at feather
 // zero, so this case exercises the authored +.00001 upper edge directly.
 for(double feather:{0.,.000001}){auto f=e;f.center={.5,.5};f.ratio=1;f.axis=0;
  f.masksize=std::hypot((10.5/37-.5)*1.7,8.5/23-.5)-.000005;
  f.feather=feather;compare(pass,source,f,1.7,-.371,"pixel-in-narrow-transition");}
 pass.begin_layer();
 auto sharp=e;sharp.center={.5,.5};sharp.ratio=1;sharp.axis=0;sharp.feather=0;
 sharp.masksize=std::hypot((10.5/37-.5)*1.7,8.5/23-.5)-.000005;
 glPixelStorei(GL_UNPACK_SWAP_BYTES,GL_TRUE);
 glPixelStorei(GL_UNPACK_ROW_LENGTH,37+5);
 glPixelStorei(GL_UNPACK_SKIP_ROWS,1);
 glPixelStorei(GL_UNPACK_SKIP_PIXELS,2);
 const GLuint sharpMask=pass.prepare_mask(37,23,sharp,1.7);
 auto shifted=sharp;shifted.center[1]+=.067;
 shifted.masksize=std::hypot((10.5/37-.5)*1.7,8.5/23-shifted.center[1])-.000005;
 const GLuint shiftedMask=pass.prepare_mask(37,23,shifted,1.7);
 require(sharpMask&&shiftedMask&&sharpMask!=shiftedMask,"distinct coverage keys");
 for (double time : {-.371,.231}) {
  compare(pass,source,sharp,1.7,time,"cached-narrow-transition",sharpMask);
  compare(pass,source,shifted,1.7,time,"cached-shifted-narrow-transition",shiftedMask);
 }
 pass.begin_layer();
 sharp.phase+=.1;
 require(pass.prepare_mask(37,23,sharp,1.7)==sharpMask,"rotation-only changes reuse coverage");
 {auto f=e;f.speed=0;f.phase=0;compare(pass,source,f,2.3,-1.,"zero-angle");}
 compare(pass,pattern(1,1),e,1.7,-.31,"single-texel");
 compare(pass,pattern(83,31),e,.9,-.47,"larger-nonsquare");
 rejections(pass,source,e);
 require(!glIsTexture(sharpMask)&&!glIsTexture(shiftedMask),"cleanup deleted cached coverage textures");
 std::string error;compare(pass,source,e,1.7,-.3,"reuse-after-cleanup");
 require(pass.cleanup(error),error);
 SpinPass abandoned;const GLuint borrowed=upload(source),target=upload(source);
 require(abandoned.render_to(borrowed,37,23,e,1.7,-.3,target,error),error);
 require(context.cleanup(),"context teardown");
 abandoned.abandon_context();abandoned.abandon_context();require(abandoned.cleanup(error),"abandoned cleanup without context");
 std::printf("scene_spin_gpu result=PASS frames=%u checked_channels=%zu max_channel_error=%d differing_channels=%zu error_gt_one_channels=%zu error_gt_two_channels=0 all_rgba_tolerance=2\n",frames,checked,maxError,differing,overOne);
}
