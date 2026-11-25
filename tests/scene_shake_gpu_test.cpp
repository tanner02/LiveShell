// Actual Mesa Shake pixels against the authored CPU effect; no device code.
#include "../tools/gpu/frame_renderer.hpp"
#include "../tools/gpu/scene_shake_pass.hpp"
#include "../src/liveshell_layers.hpp"
#include <limits>
#include <vector>

using liveshell_canvas::Canvas;
using liveshell_gpu_scene::ShakePass;
namespace {
unsigned frames = 0;
std::size_t checked=0,differing=0,overOne=0;
int maxError=0;
GLuint hostileSampler=0;
void require(bool value, const std::string& message) {
    if (!value) { std::fprintf(stderr, "shake oracle: %s\n", message.c_str()); std::abort(); }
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
    glStencilFunc(GL_NEVER,0,~0u);
    for(unsigned unit=0;unit<4;++unit){glActiveTexture(GL_TEXTURE0+unit);glBindTexture(GL_TEXTURE_2D,0);glBindSampler(unit,hostileSampler);}
}

std::vector<GLint> parameters(GLuint texture){
 glActiveTexture(GL_TEXTURE0);glBindTexture(GL_TEXTURE_2D,texture);std::vector<GLint> result;
 for(GLenum name:{GL_TEXTURE_MIN_FILTER,GL_TEXTURE_MAG_FILTER,GL_TEXTURE_WRAP_S,GL_TEXTURE_WRAP_T,
                 GL_TEXTURE_BASE_LEVEL,GL_TEXTURE_MAX_LEVEL,GL_TEXTURE_SWIZZLE_R,GL_TEXTURE_SWIZZLE_G,GL_TEXTURE_SWIZZLE_B,GL_TEXTURE_SWIZZLE_A}){
  GLint value=0;glGetTexParameteriv(GL_TEXTURE_2D,name,&value);result.push_back(value);
 }
 require(glGetError()==GL_NO_ERROR,"parameter snapshot");return result;
}
std::vector<uint8_t> compare(ShakePass& pass,const Canvas& source,const Canvas* flow,const Canvas* phase,const Canvas* mask,
                           const liveshell_layers::Effect& effect,double time,const char* label){
 const GLuint input=upload(source),f=flow?upload(*flow):0,p=phase?upload(*phase):0,m=mask?upload(*mask):0,destination=upload(source);
 const std::vector<GLuint> textures{input,f,p,m,destination};std::vector<std::vector<GLint>> before;
 for(GLuint t:textures)before.push_back(t?parameters(t):std::vector<GLint>{});
 std::vector<uint8_t> expected(source.pixels.size());
 liveshell_layers::detail::effect(effect,source.pixels.data(),expected.data(),source.width,source.height,1,time,mask,phase,flow);
 hostile_state();std::string error;
 require(pass.render_to(input,source.width,source.height,effect,time,f,p,m,destination,error),error);
 const auto actual=read(destination,source.width,source.height);int localMax=0;size_t localDiffering=0;
 for(size_t i=0;i<actual.size();++i){
  const int delta=std::abs(int(actual[i])-int(expected[i]));
  ++checked;differing+=delta!=0;localDiffering+=delta!=0;overOne+=delta>1;localMax=std::max(localMax,delta);maxError=std::max(maxError,delta);
  if(delta>2){std::fprintf(stderr,"shake raw mismatch case=%s time=%.17g channel=%zu CPU=%u GPU=%u delta=%d\n",label,time,i,expected[i],actual[i],delta);std::abort();}
 }
 require(read(input,source.width,source.height)==source.pixels,"source pixels unchanged");
 if(flow)require(read(f,flow->width,flow->height)==flow->pixels,"flow RG pixels unchanged");
 if(phase)require(read(p,phase->width,phase->height)==phase->pixels,"phase pixels unchanged");
 if(mask)require(read(m,mask->width,mask->height)==mask->pixels,"mask pixels unchanged");
 for(size_t i=0;i<textures.size();++i)if(textures[i])require(parameters(textures[i])==before[i],"borrowed texture parameters unchanged");
 for(GLuint texture:textures)if(texture)glDeleteTextures(1,&texture);
 ++frames;std::printf("shake_shader case=%s time=%.5g max_channel_error=%d differing_channels=%zu\n",label,time,localMax,localDiffering);
 return actual;
}
Canvas solid(int w,int h,uint8_t red,uint8_t green=127,uint8_t alpha=0){
 Canvas image(w,h);for(size_t i=0;i<image.pixels.size();i+=4){image.pixels[i]=red;image.pixels[i+1]=green;image.pixels[i+2]=211;image.pixels[i+3]=alpha;}return image;
}

void compare_cached_phase(ShakePass& pass, const Canvas& source, const Canvas& flow,
                          const Canvas& phase, const Canvas& mask,
                          const liveshell_layers::Effect& effect, double time, const char* label) {
    const int w = source.width, h = source.height;
    const auto clock = liveshell_shake::frame(effect.shake,time);
    // Each source texel has a distinct table entry. A narrower table forces
    // row transitions at different points from the coefficient image.
    constexpr int tableWidth = 513;
    const int tableHeight = (w*h + tableWidth - 1)/tableWidth;
    std::vector<float> field(std::size_t(w)*h*4), table(std::size_t(tableWidth)*tableHeight);
    for (int y=0; y<h; ++y) for (int x=0; x<w; ++x) {
        const std::size_t index = std::size_t(y)*w+x;
        const double u = ((x+.5)/w)*effect.flowUvScale[0];
        const double v = ((y+.5)/h)*effect.flowUvScale[1];
        const auto direction = liveshell_layers::detail::sample(flow.pixels.data(),flow.width,flow.height,u,v);
        const double red = liveshell_layers::detail::sample(phase.pixels.data(),phase.width,phase.height,u,v)[0];
        table[index] = float(liveshell_shake::scalar(effect.shake,clock,red));
        field[4*index] = float((direction[0]-.498)*2);
        field[4*index+1] = float((direction[1]-.498)*2);
        field[4*index+2] = float(index);
    }
    const GLuint input=upload(source), coverage=upload(mask), destination=upload(source);
    const auto uploadFloats = [](int width, int height, GLint internalFormat, GLenum format, const float* data) {
        GLuint texture=0;
        glGenTextures(1,&texture);
        glBindTexture(GL_TEXTURE_2D,texture);
        glTexImage2D(GL_TEXTURE_2D,0,internalFormat,width,height,0,format,GL_FLOAT,data);
        require(glGetError()==GL_NO_ERROR,"upload cached Shake data");
        return texture;
    };
    const GLuint coefficients=uploadFloats(w,h,GL_RGBA32F,GL_RGBA,field.data());
    const GLuint scalars=uploadFloats(tableWidth,tableHeight,GL_R32F,GL_RED,table.data());
    const auto scalarParams=parameters(scalars);
    std::vector<uint8_t> expected(source.pixels.size());
    liveshell_layers::detail::effect(effect,source.pixels.data(),expected.data(),w,h,1,time,&mask,&phase,&flow);
    hostile_state();
    std::string error;
    require(pass.render_cached_phase_to(input,w,h,effect,time,coefficients,scalars,destination,error,coverage),error);
    const auto actual=read(destination,w,h);
    int localMax=0;
    std::size_t changed=0;
    for (std::size_t i=0; i<actual.size(); ++i) {
        const int delta=std::abs(int(actual[i])-int(expected[i]));
        ++checked;
        differing+=delta!=0;
        overOne+=delta>1;
        localMax=std::max(localMax,delta);
        maxError=std::max(maxError,delta);
        changed+=actual[i]!=source.pixels[i];
        if(delta>1){
            std::fprintf(stderr,"cached Shake mismatch case=%s channel=%zu CPU=%u GPU=%u delta=%d\n",
                         label,i,expected[i],actual[i],delta);
            std::abort();
        }
    }
    require(changed>0,"phase table and displaced mask affect output");
    require(parameters(scalars)==scalarParams,"phase table parameters unchanged");
    require(!pass.render_cached_phase_to(input,w,h,effect,time,coefficients,0,destination,error,coverage)&&
            !error.empty(),"missing scalar table rejected");
    require(!pass.render_cached_phase_to(input,w,h,effect,time,coefficients,coverage,destination,error,coverage)&&
            !error.empty(),"RGBA8 rejected as scalar table");
    require(!pass.render_cached_phase_to(input,w,h,effect,time,coefficients,destination,destination,error,coverage)&&
            error.find("feedback")!=std::string::npos,"phase table feedback rejected");
    require(!pass.render_cached_phase_to(input,w,h,effect,time,coefficients,scalars,destination,error)&&
            !error.empty(),"required prepared mask missing");
    require(read(destination,w,h)==actual,"cached Shake preflight retains destination");
    for(GLuint texture:{input,coverage,destination,coefficients,scalars})glDeleteTextures(1,&texture);
    ++frames;
    std::printf("shake_shader case=%s time=%.5g max_channel_error=%d\n",label,time,localMax);
}
}
int main(){
 liveshell_frame::GpuRenderer context;require(context.begin_frame({1,320,180,0}),"create EGL context");
 glGenSamplers(1,&hostileSampler);glSamplerParameteri(hostileSampler,GL_TEXTURE_MIN_FILTER,GL_LINEAR_MIPMAP_LINEAR);
 ShakePass pass;std::string error;
 Canvas source=pattern(19,13),flow=pattern(7,4,true),phase=pattern(8,2,true),mask=pattern(3,5,true);
 for(size_t i=0;i<source.pixels.size();i+=12)source.pixels[i+3]=0;
 liveshell_layers::Effect wave;wave.type="shake";wave.shake.speed=-1.37;wave.shake.strength=-.23;
 wave.shake.friction={1.3,2.1};wave.shake.bounds={.13,1.73};wave.flowUvScale={.71,1.31};wave.maskUvScale={1.17,.63};
 unsigned branches=0;
 for(bool noise:{false,true})for(int direction:{0,1,2})for(unsigned flags=0;flags<8;++flags){
  auto e=wave;e.shake.noise=noise;e.shake.direction=direction;
  const std::string label="all48-noise-"+std::to_string(noise)+"-direction-"+std::to_string(direction)+"-flags-"+std::to_string(flags);
  for(double time:{-.81,0.,1.23})compare(pass,source,(flags&1)?&flow:nullptr,(flags&2)?&phase:nullptr,(flags&4)?&mask:nullptr,e,time,label.c_str());
  ++branches;
 }
 require(branches==48,"all48 shader branch combinations executed directly");
 for(double friction:{0.,.37,1.,16.})for(bool noise:{false,true}){
  auto e=wave;e.shake.friction={friction,16-friction};e.shake.noise=noise;
  const std::string label="friction-"+std::to_string(friction)+"-noise-"+std::to_string(noise);
  compare(pass,source,&flow,&phase,&mask,e,-.371,label.c_str());
 }
 for(double strength:{-.43,0.,.23}){
  auto e=wave;e.shake.strength=strength;compare(pass,source,&flow,&phase,&mask,e,.37,"signed-strength");
 }
 for(const auto& bounds:{std::array<double,2>{-.5,.5},{.25,.75},{1.,2.},{.499,.501},{1.,0.},{.75,.25}}){
  auto e=wave;e.shake.bounds=bounds;compare(pass,source,&flow,&phase,&mask,e,.43,"bounds");
 }
 for(double speed:{0.,1.37}){
  auto e=wave;e.shake.speed=speed;
  compare(pass,source,&flow,&phase,&mask,e,-.73,"zero-positive-speed");
 }
 Canvas fullPhase=solid(2,3,255),blackMask=solid(5,2,0),whiteMask=solid(2,7,255);
 compare(pass,source,&flow,&fullPhase,&blackMask,wave,.43,"phase-one-black-mask-zero-alpha");
 compare(pass,source,&flow,&fullPhase,&whiteMask,wave,-.43,"phase-one-white-mask-zero-alpha");
 // Exact analytical shifted-mask fixture separates displaced UV mixing from
 // original UV masking and displacement attenuation, across all RGBA channels.
 Canvas line(4,1);line.pixels={10,20,30,40,200,50,80,90,30,220,110,140,240,90,180,190};
 Canvas right=solid(1,1,255),half=solid(1,1,128),column=solid(4,1,0);column.pixels[4]=255;
 liveshell_layers::Effect exact;exact.type="shake";exact.shake.strength=std::sqrt(.5/(.996*1.004));
 const auto mixed=compare(pass,line,&right,nullptr,&half,exact,double(liveshell_shake::turn/4),"displaced-mask-mixes-rgba-not-offset");
 for(int k=0;k<4;++k)require(std::abs(int(mixed[k])-int(std::lround(line.pixels[k]*127./255+line.pixels[8+k]*128./255)))<=1,"half coverage mixes displaced endpoint");
 exact.shake.strength=std::sqrt(.25/(.996*1.004));
 const auto displaced=compare(pass,line,&right,nullptr,&column,exact,double(liveshell_shake::turn/4),"mask-reads-displaced-column");
 for(int k=0;k<4;++k)require(std::abs(int(displaced[k])-int(line.pixels[4+k]))<=1,"displaced column selected");
 auto reversed=exact;reversed.shake.bounds={1,0};
 const auto reversedResult=compare(pass,line,&right,nullptr,nullptr,reversed,double(liveshell_shake::turn/4),"descending-bounds-reverse-flow");
 for(int k=0;k<4;++k)require(std::abs(int(reversedResult[4+k])-int(line.pixels[k]))<=1,"descending bounds displace left");
 Canvas down=solid(1,1,127,255),grid=pattern(4,4);
 compare(pass,grid,&down,nullptr,nullptr,exact,double(liveshell_shake::turn/4),"flow-green-vertical");
 compare(pass,grid,&right,nullptr,nullptr,exact,double(liveshell_shake::turn/4),"flow-red-horizontal");
 // Noise at t0, unit friction and bounds[0,1] sums to1, while averaging gives.5.
 auto noise=exact;noise.shake.noise=true;noise.shake.strength=std::sqrt(.25/1.004);
 const auto noiseResult=compare(pass,line,&right,nullptr,nullptr,noise,0,"noise-four-half-weighted-responses");
 for(int k=0;k<4;++k)require(std::abs(int(noiseResult[k])-int(line.pixels[4+k]))<=1,"noise sum is not average");
 auto neutral=wave;neutral.shake.strength=1e9;
 require(compare(pass,source,nullptr,&phase,&mask,neutral,-1e9,"missing-flow-exact-neutral-huge-strength")==source.pixels,"absent flow identity");
 const Canvas cachedSource=pattern(1024,513),alignedMask=pattern(1024,513,true),scaledMask=pattern(1021,377,true);
 auto cached=wave;
 cached.mask=0;
 cached.shake.strength=.75;
 cached.shake.noise=true;
 cached.maskUvScale={1,1};
 compare_cached_phase(pass,cachedSource,flow,phase,alignedMask,cached,-1.23,"cached-table-aligned-mask");
 cached.maskUvScale={1.17,.63};
 cached.shake.bounds={1.73,.13};
 compare_cached_phase(pass,cachedSource,flow,phase,scaledMask,cached,1.23,"cached-table-descending-bounds-and-scaled-mask");
 // Every preflight failure must leave caller-owned storage and input parameters
 // intact. Each texture role is independently tested with invalid layout.
 const GLuint input=upload(source),f=upload(flow),p=upload(phase),m=upload(mask),dst=upload(source);
 const std::vector<GLuint> keep{input,f,p,m,dst};const std::vector<const Canvas*> images{&source,&flow,&phase,&mask,&source};
 auto reject=[&](GLuint src,int w,int h,const liveshell_layers::Effect& e,double time,GLuint fl,GLuint ph,GLuint ma,GLuint destination){
  std::vector<std::vector<uint8_t>> before;std::vector<std::vector<GLint>> params;
  for(size_t i=0;i<keep.size();++i){before.push_back(read(keep[i],images[i]->width,images[i]->height));params.push_back(parameters(keep[i]));}
  require(!pass.render_to(src,w,h,e,time,fl,ph,ma,destination,error)&&!error.empty(),"invalid input rejected with error");
  for(size_t i=0;i<keep.size();++i)require(read(keep[i],images[i]->width,images[i]->height)==before[i]&&parameters(keep[i])==params[i],"preflight preserves caller pixels/layout/parameters");
 };
 reject(input,19,13,wave,.3,f,p,m,input);reject(input,19,13,wave,.3,dst,p,m,dst);
 reject(input,19,13,wave,.3,f,dst,m,dst);reject(input,19,13,wave,.3,f,p,dst,dst);
 reject(input,18,13,wave,.3,f,p,m,dst);reject(0,19,13,wave,.3,f,p,m,dst);reject(input,19,13,wave,.3,f,p,m,0);
 GLuint invalid=0;glGenTextures(1,&invalid);
 reject(invalid,19,13,wave,.3,f,p,m,dst);reject(input,19,13,wave,.3,invalid,p,m,dst);
 reject(input,19,13,wave,.3,f,invalid,m,dst);reject(input,19,13,wave,.3,f,p,invalid,dst);
 glBindTexture(GL_TEXTURE_2D,invalid); // Object without storage.
 reject(input,19,13,wave,.3,f,p,m,invalid);
 const GLuint wrong=upload(pattern(12,9));const auto wrongBefore=read(wrong,12,9);
 reject(input,19,13,wave,.3,f,p,m,wrong);require(read(wrong,12,9)==wrongBefore,"wrong destination extent unchanged");
 // Every sampled texture must have RGBA8 storage, even when used as data.
 glBindTexture(GL_TEXTURE_2D,invalid);glTexImage2D(GL_TEXTURE_2D,0,GL_RGB8,19,13,0,GL_RGB,GL_UNSIGNED_BYTE,nullptr);
 const auto invalidBefore=read(invalid,19,13);
 reject(invalid,19,13,wave,.3,f,p,m,dst);reject(input,19,13,wave,.3,invalid,p,m,dst);
 reject(input,19,13,wave,.3,f,invalid,m,dst);reject(input,19,13,wave,.3,f,p,invalid,dst);
 reject(input,19,13,wave,.3,f,p,m,invalid);require(read(invalid,19,13)==invalidBefore,"wrong-format storage retained");
 GLuint oversized=0;glGenTextures(1,&oversized);glBindTexture(GL_TEXTURE_2D,oversized);
 glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,2049,1,0,GL_RGBA,GL_UNSIGNED_BYTE,nullptr);
 const auto oversizedBefore=read(oversized,2049,1);
 reject(input,19,13,wave,.3,oversized,p,m,dst);reject(input,19,13,wave,.3,f,oversized,m,dst);
 reject(input,19,13,wave,.3,f,p,oversized,dst);require(read(oversized,2049,1)==oversizedBefore,"oversized map retained");
 for(GLuint texture:keep){
  glBindTexture(GL_TEXTURE_2D,texture);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_SWIZZLE_R,GL_BLUE);
  reject(input,19,13,wave,.3,f,p,m,dst);
  glBindTexture(GL_TEXTURE_2D,texture);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_SWIZZLE_R,GL_RED);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_BASE_LEVEL,1);
  reject(input,19,13,wave,.3,f,p,m,dst);
  glBindTexture(GL_TEXTURE_2D,texture);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_BASE_LEVEL,0);
 }
 const double nan=std::numeric_limits<double>::quiet_NaN(),inf=std::numeric_limits<double>::infinity();
 for(double value:{nan,inf,1e10}){
  auto e=wave;e.shake.speed=value;reject(input,19,13,e,.3,f,p,m,dst);
  e=wave;e.shake.strength=value;reject(input,19,13,e,.3,f,p,m,dst);
  reject(input,19,13,wave,value,f,p,m,dst);
 }
 for(double value:{-1.,16.1,nan,inf})for(int axis:{0,1}){
  auto e=wave;e.shake.friction[axis]=value;reject(input,19,13,e,.3,f,p,m,dst);
 }
 for(const auto& bounds:{std::array<double,2>{1,1},{0,1e-19},{1e-19,0},{1,1+1e-9},{1+1e-9,1}}){
  auto e=wave;e.shake.bounds=bounds;reject(input,19,13,e,.3,f,p,m,dst);
 }
 for(int value:{-1,3}){auto e=wave;e.shake.direction=value;reject(input,19,13,e,.3,f,p,m,dst);}
 for(double value:{0.,-1.,nan,inf,1e10})for(int axis:{0,1}){
  auto e=wave;e.flowUvScale[axis]=value;reject(input,19,13,e,.3,f,p,m,dst);
  e=wave;e.maskUvScale[axis]=value;reject(input,19,13,e,.3,f,p,m,dst);
 }
 auto e=wave;e.timeOffsetUvScale={.5,1};reject(input,19,13,e,.3,f,p,m,dst);
 e=wave;e.type="waterwaves";reject(input,19,13,e,.3,f,p,m,dst);
 // Cleanup destroys only pass resources. Capture live names via current state.
 require(pass.render_to(input,19,13,wave,.3,f,p,m,dst,error),error);
 GLint program=0,vao=0,sampler=0,framebuffer=0;glGetIntegerv(GL_CURRENT_PROGRAM,&program);glGetIntegerv(GL_VERTEX_ARRAY_BINDING,&vao);
 glActiveTexture(GL_TEXTURE3);glGetIntegerv(GL_SAMPLER_BINDING,&sampler);glGetIntegerv(GL_FRAMEBUFFER_BINDING,&framebuffer);
 require(program&&vao&&sampler&&framebuffer,"resources allocated lazily");
 require(pass.cleanup(error)&&pass.cleanup(error),"idempotent cleanup");
 // A deleted current program remains until unbound; release that final binding.
 glUseProgram(0);
 require(!glIsProgram(GLuint(program))&&!glIsVertexArray(GLuint(vao))&&!glIsSampler(GLuint(sampler))&&!glIsFramebuffer(GLuint(framebuffer)),"all owned resources released");
 for(GLuint texture:keep)require(glIsTexture(texture),"cleanup retains caller textures");
 ShakePass replacement;compare(replacement,source,&flow,&phase,&mask,wave,-.31,"replacement-after-cleanup");require(replacement.cleanup(error),error);
 for(GLuint texture:keep){glDeleteTextures(1,&texture);}
 glDeleteTextures(1,&invalid);glDeleteTextures(1,&wrong);glDeleteTextures(1,&oversized);glDeleteSamplers(1,&hostileSampler);
 require(glGetError()==GL_NO_ERROR,"final GL error");require(context.cleanup(),"context cleanup");pass.abandon_context();pass.abandon_context();replacement.abandon_context();
 std::printf("scene_shake_gpu result=PASS frames=%u checked_channels=%zu max_channel_error=%d differing_channels=%zu error_gt_one_channels=%zu error_gt_two_channels=0 branches=%u\n",frames,checked,maxError,differing,overOne,branches);
}
