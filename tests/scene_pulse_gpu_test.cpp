// Host-only actual GL pulse pixels against the canonical double CPU operation.
#include "../tools/gpu/frame_renderer.hpp"
#include "../tools/gpu/scene_pulse_pass.hpp"
#include <limits>
#include <vector>

using liveshell_canvas::Canvas;
using liveshell_layers::Effect;
using liveshell_gpu_scene::PulsePass;
namespace {
unsigned frames=0;
size_t checked=0,differing=0,overOne=0;
int maximum=0;
void require(bool value,const std::string& why){
    if(!value){std::fprintf(stderr,"pulse oracle: %s\n",why.c_str());std::abort();}
}
Canvas pattern(int width,int height){
    Canvas image(width,height);
    for(int y=0;y<height;++y)for(int x=0;x<width;++x){
        const size_t at=(size_t(y)*width+x)*4;
        image.pixels[at]=uint8_t(x%256);
        image.pixels[at+1]=uint8_t(255-x%256);
        image.pixels[at+2]=uint8_t((x*73+y*47)%256);
        image.pixels[at+3]=y==0?0:uint8_t((x*29+y*61)%256);
    }
    return image;
}
GLuint upload(const Canvas& image){
    GLuint texture=0;glGenTextures(1,&texture);
    glActiveTexture(GL_TEXTURE0);glBindTexture(GL_TEXTURE_2D,texture);
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER,0);
    glPixelStorei(GL_UNPACK_ALIGNMENT,1);glPixelStorei(GL_UNPACK_ROW_LENGTH,0);
    glPixelStorei(GL_UNPACK_SKIP_ROWS,0);glPixelStorei(GL_UNPACK_SKIP_PIXELS,0);
    glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,image.width,image.height,0,GL_RGBA,GL_UNSIGNED_BYTE,image.pixels.data());
    require(glGetError()==GL_NO_ERROR,"upload");return texture;
}
std::vector<uint8_t> read(GLuint texture,int width,int height){
    std::vector<uint8_t> pixels(size_t(width)*height*4);
    glActiveTexture(GL_TEXTURE0);glBindTexture(GL_TEXTURE_2D,texture);
    glBindBuffer(GL_PIXEL_PACK_BUFFER,0);
    glPixelStorei(GL_PACK_ALIGNMENT,1);glPixelStorei(GL_PACK_ROW_LENGTH,0);
    glPixelStorei(GL_PACK_SKIP_ROWS,0);glPixelStorei(GL_PACK_SKIP_PIXELS,0);
    glGetTexImage(GL_TEXTURE_2D,0,GL_RGBA,GL_UNSIGNED_BYTE,pixels.data());
    require(glGetError()==GL_NO_ERROR,"test-only readback");return pixels;
}
std::array<GLint,6> parameters(GLuint texture){
    glActiveTexture(GL_TEXTURE0);glBindTexture(GL_TEXTURE_2D,texture);
    std::array<GLint,6> values{};int i=0;
    for(GLenum parameter:{GL_TEXTURE_MIN_FILTER,GL_TEXTURE_MAG_FILTER,GL_TEXTURE_WRAP_S,
                          GL_TEXTURE_WRAP_T,GL_TEXTURE_BASE_LEVEL,GL_TEXTURE_MAX_LEVEL})
        glGetTexParameteriv(GL_TEXTURE_2D,parameter,&values[size_t(i++)]);
    require(glGetError()==GL_NO_ERROR,"texture parameters");return values;
}
void hostile(){
    glEnable(GL_BLEND);glBlendFunc(GL_ZERO,GL_ZERO);
    glEnable(GL_SCISSOR_TEST);glScissor(0,0,0,0);
    for(GLenum state:{GL_DEPTH_TEST,GL_STENCIL_TEST,GL_CULL_FACE,GL_FRAMEBUFFER_SRGB,
                     GL_DITHER,GL_RASTERIZER_DISCARD,GL_COLOR_LOGIC_OP})glEnable(state);
    glLogicOp(GL_CLEAR);glColorMask(GL_FALSE,GL_FALSE,GL_FALSE,GL_FALSE);
    glPolygonMode(GL_FRONT_AND_BACK,GL_LINE);glViewport(0,0,1,1);
}
void compare(PulsePass& pass,const Canvas& image,const Effect& effect,double time,const char* label){
    const GLuint source=upload(image),destination=upload(image);
    const auto sourceParameters=parameters(source),destinationParameters=parameters(destination);
    Canvas expected(image.width,image.height);
    liveshell_layers::detail::effect(effect,image.pixels.data(),expected.pixels.data(),image.width,image.height,1,time);
    hostile();std::string error;
    require(pass.render_to(source,image.width,image.height,effect,time,destination,error),error);
    const auto actual=read(destination,image.width,image.height);
    int localMaximum=0;size_t localDiffering=0;
    for(size_t i=0;i<actual.size();++i){
        const int delta=std::abs(int(actual[i])-int(expected.pixels[i]));
        maximum=std::max(maximum,delta);localMaximum=std::max(localMaximum,delta);
        differing+=delta!=0;localDiffering+=delta!=0;overOne+=delta>1;++checked;
        if(delta>2){std::fprintf(stderr,"pulse mismatch case=%s time=%.17g channel=%zu CPU=%u GPU=%u delta=%d\n",
            label,time,i,expected.pixels[i],actual[i],delta);std::abort();}
        if(i%4==3)require(actual[i]==image.pixels[i],"source alpha retained exactly, including zero");
    }
    require(read(source,image.width,image.height)==image.pixels,"borrowed source pixels preserved");
    require(parameters(source)==sourceParameters&&parameters(destination)==destinationParameters,"borrowed parameters preserved");
    std::printf("pulse_shader case=%s time=%.6g max_channel_error=%d differing_channels=%zu\n",label,time,localMaximum,localDiffering);
    glDeleteTextures(1,&source);glDeleteTextures(1,&destination);++frames;
}
}
int main(){
    liveshell_frame::GpuRenderer context;require(context.begin_frame({1,320,180,0}),"create EGL context");
    PulsePass pass;std::string error;
    const Canvas bytes=pattern(256,4),ordinary=pattern(19,13);
    Effect pulse;pulse.type="pulse";pulse.speed=2*liveshell_layers::detail::pi;
    pulse.amount=1.7;pulse.power=1.3;pulse.bounds={.13,.87};
    pulse.tintlow={.1,1.3,-.3};pulse.tinthigh={1.7,-.1,.9};
    for(double time:{-1.,-.75,-.5,-.25,0.,.25,.5,.75,1.}){
        compare(pass,bytes,pulse,time,"quarter-cycles");
        compare(pass,ordinary,pulse,time,"non-power-of-two-source");
    }
    for(double power:{0.,.37,1.,16.})for(double amount:{0.,.23,1.,1e9}){
        auto e=pulse;e.power=power;e.amount=amount;
        for(double time:{0.,.173,.5})compare(pass,bytes,e,time,"amount-power-order");
    }
    for(const std::array<double,2>& bounds:std::vector<std::array<double,2>>{
        {-1e9,1e9},{-1e9,-1e9+1},{1e9-1,1e9},{.5,std::nextafter(.5,1.)}}){
        auto e=pulse;e.bounds=bounds;
        for(double time:{-.25,0.,.25,.5,.75})compare(pass,bytes,e,time,"extreme-bounds");
    }
    for(double clock:{-1e9,0.,1e9})for(double phase:{-1e9,-.25,.25,1e9}){
        auto e=pulse;e.speed=-1e9;e.phase=phase;
        compare(pass,bytes,e,clock,"large-and-negative-clock");
    }
    for(double tint:{-1e9,-255.,0.,.5,1.,255.,1e9}){
        auto e=pulse;e.tintlow=e.tinthigh={tint,tint,tint};
        compare(pass,bytes,e,0,"all-byte-values-gain-caps");
    }
    // Independently check 0^0=1, zero and smallest nonzero input channels,
    // huge positive/negative gains, and hidden RGB under alpha zero.
    auto e=pulse;e.amount=0;e.power=0;e.tintlow={0,0,0};e.tinthigh={1e9,-1e9,1};
    compare(pass,bytes,e,0,"zero-to-zero-power-is-one");
    const GLuint source=upload(bytes),destination=upload(bytes),wrong=upload(ordinary);
    require(pass.render_to(source,256,4,e,0,destination,error),error);
    auto actual=read(destination,256,4);
    for(int x=0;x<256;++x){
        require(actual[size_t(x)*4]==(x?255:0),"huge gain retains zero and saturates byte one");
        require(actual[size_t(x)*4+1]==0,"negative gain clamps every green byte");
        require(actual[size_t(x)*4+2]==bytes.pixels[size_t(x)*4+2]&&actual[size_t(x)*4+3]==0,"hidden blue and zero alpha retained");
    }
    auto rejected=[&](const Effect& bad,double time,GLuint src,GLuint dst,int w=256,int h=4){
        const auto before=read(destination,256,4),original=read(source,256,4),other=read(wrong,19,13);
        require(!pass.render_to(src,w,h,bad,time,dst,error)&&!error.empty(),"malformed preflight rejected");
        require(read(destination,256,4)==before&&read(source,256,4)==original&&read(wrong,19,13)==other,"rejection leaves every caller pixel unchanged");
    };
    rejected(pulse,0,source,source);rejected(pulse,0,0,destination);
    rejected(pulse,0,source,0);rejected(pulse,0,source,wrong);
    rejected(pulse,0,source,destination,255,4);rejected(pulse,0,source,destination,2049,4);
    for(double value:{std::numeric_limits<double>::quiet_NaN(),std::numeric_limits<double>::infinity(),1e10}){
        rejected(pulse,value,source,destination);
        for(int field=0;field<12;++field){
            auto bad=pulse;
            double* fields[]={&bad.speed,&bad.phase,&bad.amount,&bad.power,&bad.bounds[0],&bad.bounds[1],
                &bad.tintlow[0],&bad.tintlow[1],&bad.tintlow[2],&bad.tinthigh[0],&bad.tinthigh[1],&bad.tinthigh[2]};
            *fields[field]=value;rejected(bad,0,source,destination);
        }
    }
    for(int field=0;field<5;++field){
        auto bad=pulse;
        if(field==0)bad.amount=-1;else if(field==1)bad.power=-1;else if(field==2)bad.power=17;
        else if(field==3)bad.bounds={1,1};else bad.bounds={1,0};
        rejected(bad,0,source,destination);
    }
    auto wrongType=pulse;wrongType.type="opacity";rejected(wrongType,0,source,destination);
    const GLuint wrongFormat=upload(bytes);
    glBindTexture(GL_TEXTURE_2D,wrongFormat);
    glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA16F,256,4,0,GL_RGBA,GL_UNSIGNED_BYTE,bytes.pixels.data());
    const auto wrongFormatBefore=read(wrongFormat,256,4);
    rejected(pulse,0,wrongFormat,destination);rejected(pulse,0,source,wrongFormat);
    require(read(wrongFormat,256,4)==wrongFormatBefore,"rejected non-RGBA8 format preserves pixels");
    glDeleteTextures(1,&wrongFormat);
    for(GLuint texture:{source,destination}){
        glActiveTexture(GL_TEXTURE0);glBindTexture(GL_TEXTURE_2D,texture);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_SWIZZLE_R,GL_BLUE);
        rejected(pulse,0,source,destination);
        glBindTexture(GL_TEXTURE_2D,texture);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_SWIZZLE_R,GL_RED);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_BASE_LEVEL,1);rejected(pulse,0,source,destination);
        glBindTexture(GL_TEXTURE_2D,texture);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_BASE_LEVEL,0);
    }
    compare(pass,bytes,pulse,.37,"recovery-after-rejections");
    // A nominal zero texel can acquire a positive double bilinear weight on
    // the CPU's inexact center grid. Huge gains amplify it to white. Preserve
    // that CPU contract by classifying this effect before any GL/output work.
    Canvas precisionSource(19,13);
    for(int y=0;y<13;++y)for(int x=0;x<19;++x){
        const size_t at=(size_t(y)*19+x)*4;
        precisionSource.pixels[at]=x==10?0:255;
        precisionSource.pixels[at+1]=precisionSource.pixels[at+2]=0;
        precisionSource.pixels[at+3]=0;
    }
    auto huge=pulse;huge.amount=1e9;huge.power=16;huge.bounds={0,1};
    huge.tintlow={0,0,0};huge.tinthigh={1e9,1e9,1e9};
    require(!PulsePass::float_candidate(huge,.5,19,13),"inexact center grid classified for CPU fallback");
    require(!PulsePass::float_candidate(huge,.5,256,13),"both axes checked for exact centers");
    require(PulsePass::float_candidate(huge,.5,256,4),"power-of-two huge gain accepted");
    require(PulsePass::float_candidate(huge,.5,257,4),"exact non-power-of-two grid accepted");
    auto negativeHuge=huge;negativeHuge.tinthigh={-1e9,-1e9,-1e9};
    require(PulsePass::float_candidate(negativeHuge,.5,19,13),"huge negative gains always safe to cap");
    Canvas canonical(19,13);
    liveshell_layers::detail::effect(huge,precisionSource.pixels.data(),canonical.pixels.data(),19,13,1,.5);
    require(precisionSource.pixels[10*4]==0&&canonical.pixels[10*4]==255,"canonical zero-neighbor rounding artifact observed");
    const GLuint precisionInput=upload(precisionSource),precisionOutput=upload(precisionSource);
    const auto unchanged=read(precisionOutput,19,13);
    require(!pass.render_to(precisionInput,19,13,huge,.5,precisionOutput,error)&&
        error.find("precision requires CPU fallback")!=std::string::npos,"specific precision rejection");
    require(read(precisionOutput,19,13)==unchanged&&read(precisionInput,19,13)==precisionSource.pixels,"precision rejection retains source/destination");
    glDeleteTextures(1,&precisionInput);glDeleteTextures(1,&precisionOutput);
    compare(pass,precisionSource,negativeHuge,.5,"huge-negative-gain-inexact-grid");
    compare(pass,pattern(257,4),huge,.5,"huge-positive-gain-exact-non-power-two");
    std::printf("pulse_precision candidate_rejections=2 unchanged_output=1 canonical_zero_neighbor=255 exact_non_power_two_accepted=1\n");
    require(pass.cleanup(error)&&pass.cleanup(error),"idempotent cleanup");
    compare(pass,ordinary,pulse,-.37,"reinitialize-after-cleanup");
    require(pass.cleanup(error),error);
    for(GLuint texture:{source,destination,wrong})glDeleteTextures(1,&texture);
    require(glGetError()==GL_NO_ERROR,"final GL error");
    require(context.cleanup(),"destroy first context");pass.abandon_context();pass.abandon_context();
    require(!PulsePass::float_candidate(huge,.5,19,13),"precision classifier needs no live GL context");
    liveshell_frame::GpuRenderer replacement;
    require(replacement.begin_frame({1,320,180,0}),"replacement context");
    compare(pass,ordinary,pulse,.91,"replacement-context");
    // Real context-loss ownership path: context destruction reclaims GL names;
    // abandon must discard them without calls into the destroyed context.
    require(replacement.cleanup(),"replacement context loss");
    pass.abandon_context();pass.abandon_context();
    liveshell_frame::GpuRenderer afterLoss;
    require(afterLoss.begin_frame({1,320,180,0}),"context after abandonment");
    compare(pass,ordinary,pulse,-.91,"reinitialize-after-context-loss");
    require(pass.cleanup(error),error);require(afterLoss.cleanup(),"after-loss cleanup");
    pass.abandon_context();
    std::printf("scene_pulse_gpu result=PASS frames=%u checked_channels=%zu max_channel_error=%d differing_channels=%zu error_gt_one_channels=%zu error_gt_two_channels=0\n",
        frames,checked,maximum,differing,overOne);
}
