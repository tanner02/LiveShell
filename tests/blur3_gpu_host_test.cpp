// Host-only byte oracle and ownership tests for isolated raw Blur3Pass draft.
#include "../tools/gpu/frame_renderer.hpp"
#include "../tools/gpu/scene_blur3_pass.hpp"
#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <vector>
using liveshell_gpu_scene::Blur3Pass;
namespace {
using Bytes = std::vector<unsigned char>;
unsigned cases = 0, checks = 0;
std::size_t channels = 0;
std::array<unsigned,6> witnesses{};
void require(bool yes,const std::string& reason){++checks;if(!yes){std::fprintf(stderr,"FAIL %s\n",reason.c_str());std::abort();}}
// Independent integer image operation: no shader/GL or pass internals involved.
Bytes oracle(const Bytes& input,int w,int h,bool vertical,bool wrap=false,bool wrong=false){
    Bytes out(input.size());
    for(int y=0;y<h;++y)for(int x=0;x<w;++x)for(int c=0;c<4;++c){
        unsigned sum=0;
        for(int tap=-1;tap<=1;++tap){
            int sx=x+(vertical?0:tap),sy=y+(vertical?tap:0);
            if(wrap){sx=(sx+w)%w;sy=(sy+h)%h;}
            else {sx=std::clamp(sx,0,w-1);sy=std::clamp(sy,0,h-1);}
            sum+=unsigned(input[(std::size_t(sy)*w+sx)*4+c])*(wrong?1u:(tap==0?2u:1u));
        }
        out[(std::size_t(y)*w+x)*4+c]=static_cast<unsigned char>(wrong?(sum+1u)/3u:(sum+2u)/4u);
    }
    return out;
}
Bytes unquantized(const Bytes& in,int w,int h){
    Bytes out(in.size());
    for(int y=0;y<h;++y)for(int x=0;x<w;++x)for(int c=0;c<4;++c){
        unsigned sum=0;
        for(int dy=-1;dy<=1;++dy)for(int dx=-1;dx<=1;++dx){
            const int sx=std::clamp(x+dx,0,w-1),sy=std::clamp(y+dy,0,h-1);
            sum+=unsigned(in[(std::size_t(sy)*w+sx)*4+c])*(dx==0?2u:1u)*(dy==0?2u:1u);
        }
        out[(std::size_t(y)*w+x)*4+c]=static_cast<unsigned char>((sum+8u)/16u);
    }
    return out;
}
GLuint texture(int w,int h,const Bytes& input,GLint format=GL_RGBA8){
    GLuint id=0;glGenTextures(1,&id);glActiveTexture(GL_TEXTURE0);glBindTexture(GL_TEXTURE_2D,id);
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER,0);glPixelStorei(GL_UNPACK_ALIGNMENT,1);
    glPixelStorei(GL_UNPACK_ROW_LENGTH,0);glPixelStorei(GL_UNPACK_SKIP_ROWS,0);glPixelStorei(GL_UNPACK_SKIP_PIXELS,0);
    glTexImage2D(GL_TEXTURE_2D,0,format,w,h,0,GL_RGBA,GL_UNSIGNED_BYTE,input.data());
    // Hostile borrowed parameters: pass must not mutate these, nor depend on wrap/filter.
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_REPEAT);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_MIRRORED_REPEAT);
    require(glGetError()==GL_NO_ERROR,"texture setup");return id;
}
Bytes read(GLuint id,int w,int h){
    Bytes out(std::size_t(w)*h*4);glActiveTexture(GL_TEXTURE0);glBindTexture(GL_TEXTURE_2D,id);
    glBindBuffer(GL_PIXEL_PACK_BUFFER,0);glPixelStorei(GL_PACK_ALIGNMENT,1);glPixelStorei(GL_PACK_ROW_LENGTH,0);
    glPixelStorei(GL_PACK_SKIP_ROWS,0);glPixelStorei(GL_PACK_SKIP_PIXELS,0);
    glGetTexImage(GL_TEXTURE_2D,0,GL_RGBA,GL_UNSIGNED_BYTE,out.data());require(glGetError()==GL_NO_ERROR,"test-only readback");return out;
}
std::array<GLint,10> params(GLuint id){
    glBindTexture(GL_TEXTURE_2D,id);std::array<GLint,10> p{};int i=0;
    for(GLenum key:{GL_TEXTURE_MIN_FILTER,GL_TEXTURE_MAG_FILTER,GL_TEXTURE_WRAP_S,GL_TEXTURE_WRAP_T,GL_TEXTURE_BASE_LEVEL,GL_TEXTURE_MAX_LEVEL})glGetTexParameteriv(GL_TEXTURE_2D,key,&p[std::size_t(i++)]);
    glGetTexParameteriv(GL_TEXTURE_2D,GL_TEXTURE_SWIZZLE_RGBA,p.data()+6);require(glGetError()==GL_NO_ERROR,"test parameters");return p;
}
void hostile(){
    for(GLenum state:{GL_BLEND,GL_DEPTH_TEST,GL_STENCIL_TEST,GL_CULL_FACE,GL_SCISSOR_TEST,GL_DITHER,GL_FRAMEBUFFER_SRGB,GL_COLOR_LOGIC_OP,GL_RASTERIZER_DISCARD,GL_SAMPLE_ALPHA_TO_COVERAGE,GL_SAMPLE_COVERAGE})glEnable(state);
    glBlendFunc(GL_ZERO,GL_ZERO);glLogicOp(GL_CLEAR);glScissor(0,0,0,0);glSampleCoverage(0,GL_FALSE);
    glColorMask(GL_FALSE,GL_FALSE,GL_FALSE,GL_FALSE);glPolygonMode(GL_FRONT_AND_BACK,GL_LINE);glViewport(0,0,1,1);
}
void equal(const Bytes& actual,const Bytes& expected,const char* label){
    require(actual.size()==expected.size(),"oracle size");
    for(std::size_t i=0;i<actual.size();++i){++channels;if(actual[i]!=expected[i]){std::fprintf(stderr,"case=%u %s byte=%zu CPU=%u GPU=%u\n",cases,label,i,unsigned(expected[i]),unsigned(actual[i]));require(false,"exact byte mismatch");}}
}
void test(Blur3Pass& pass,const Bytes& input,int w,int h){
    const auto horizontal=oracle(input,w,h,false),final=oracle(horizontal,w,h,true),vertical=oracle(input,w,h,true);
    witnesses[0]+=final!=vertical;witnesses[1]+=final!=horizontal;
    witnesses[2]+=final!=oracle(vertical,w,h,false);witnesses[3]+=final!=unquantized(input,w,h);
    witnesses[4]+=final!=oracle(oracle(input,w,h,false,true),w,h,true,true);
    witnesses[5]+=final!=oracle(oracle(input,w,h,false,false,true),w,h,true,false,true);
    Bytes zeros(input.size(),117);const GLuint a=texture(w,h,input),b=texture(w,h,zeros),c=texture(w,h,zeros);
    const auto ap=params(a),bp=params(b),cp=params(c);const auto before=pass.draw_count();std::string error;
    hostile();require(pass.render_to(a,w,h,false,b,error),error);equal(read(b,w,h),horizontal,"horizontal intermediate");
    hostile();require(pass.render_to(b,w,h,true,c,error),error);equal(read(c,w,h),final,"separable final");
    hostile();require(pass.render_to(a,w,h,true,c,error),error);equal(read(c,w,h),vertical,"vertical direct");
    require(pass.draw_count()==before+3&&pass.resource_count()==4,"draw/resource counts");
    equal(read(a,w,h),input,"source immutable");require(params(a)==ap&&params(b)==bp&&params(c)==cp,"borrowed texture parameters unchanged");
    glDeleteTextures(1,&a);glDeleteTextures(1,&b);glDeleteTextures(1,&c);++cases;
}
Bytes pattern(int w,int h,int seed){
    Bytes out(std::size_t(w)*h*4);
    for(int y=0;y<h;++y)for(int x=0;x<w;++x)for(int c=0;c<4;++c)
        out[(std::size_t(y)*w+x)*4+c]=static_cast<unsigned char>((x*73+y*47+c*61+seed+x*y*13)%256);
    return out;
}
}
int main(){
    liveshell_frame::GpuRenderer context;require(context.begin_frame({1,320,180,0}),"surfaceless EGL context");
    std::printf("GL=%s renderer=%s\n",glGetString(GL_VERSION),glGetString(GL_RENDERER));
    Blur3Pass pass;std::string error;
    for(const auto extent:{std::array<int,2>{1,1},{1,17},{19,1},{7,5},{13,9},{257,3},{320,180},{2048,1},{1,2048}}){
        const int w=extent[0],h=extent[1];test(pass,pattern(w,h,11),w,h);
        Bytes hidden=pattern(w,h,29);for(std::size_t i=3;i<hidden.size();i+=4)hidden[i]=0;test(pass,hidden,w,h);
    }
    // Edge/corner impulse, ramps, and half-byte ties across all four channels.
    for(int position:{0,3,17,34}){Bytes impulse(7*5*4,0);for(int c=0;c<4;++c)impulse[std::size_t(position)*4+c]=static_cast<unsigned char>(255-c*37);test(pass,impulse,7,5);}
    for(int value=0;value<256;++value){Bytes tie(3*3*4,0);for(int c=0;c<4;++c){tie[4*4+c]=static_cast<unsigned char>(value);tie[3*4+c]=static_cast<unsigned char>((value+1)%256);}test(pass,tie,3,3);}
    require(std::all_of(witnesses.begin(),witnesses.end(),[](unsigned x){return x>0;}),"each skipped/swapped/noquantize/wrap/wrong-kernel mutant discriminated");
    // Every malformed layout must reject before initialization or draw.
    Blur3Pass fresh;const auto image=pattern(3,2,5);GLuint a=texture(3,2,image),b=texture(3,2,image),bad=texture(3,2,image,GL_RGBA16F);
    const auto saved=read(b,3,2);const auto reject=[&](GLuint source,int w,int h,GLuint destination){const auto n=fresh.draw_count();require(!fresh.render_to(source,w,h,false,destination,error)&&!error.empty(),"invalid input rejected");require(fresh.draw_count()==n&&fresh.resource_count()==0,"invalid before draw/allocation");equal(read(b,3,2),saved,"invalid leaves destination untouched");};
    reject(a,0,2,b);reject(a,3,-1,b);reject(a,2049,2,b);reject(a,3,2049,b);reject(0,3,2,b);reject(a,3,2,0);reject(a,3,2,a);reject(a,2,2,b);reject(bad,3,2,b);reject(a,3,2,bad);
    glBindTexture(GL_TEXTURE_2D,a);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_BASE_LEVEL,1);reject(a,3,2,b);glBindTexture(GL_TEXTURE_2D,a);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_BASE_LEVEL,0);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_SWIZZLE_R,GL_BLUE);reject(a,3,2,b);glBindTexture(GL_TEXTURE_2D,a);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_SWIZZLE_R,GL_RED);
    glBindTexture(GL_TEXTURE_2D,b);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_SWIZZLE_A,GL_ONE);reject(a,3,2,b);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_SWIZZLE_A,GL_ALPHA);
    const GLuint wide=texture(4,2,pattern(4,2,7));reject(a,3,2,wide);
    glDeleteTextures(1,&a);glDeleteTextures(1,&b);glDeleteTextures(1,&bad);glDeleteTextures(1,&wide);
    const auto draws=pass.draw_count();require(pass.cleanup(error)&&pass.resource_count()==0,"cleanup");require(pass.cleanup(error)&&pass.draw_count()==draws,"idempotent cleanup");
    test(pass,pattern(3,5,9),3,5);require(pass.cleanup(error),error);
    // Context loss: live resource names are abandoned only AFTER context destruction.
    require(fresh.initialize(error)&&fresh.resource_count()==4,error);require(context.cleanup(),"destroy first context");fresh.abandon_context();require(fresh.resource_count()==0&&fresh.cleanup(error),"abandon then empty cleanup without GL context");
    liveshell_frame::GpuRenderer replacement;require(replacement.begin_frame({1,320,180,0}),"replacement EGL context");test(fresh,pattern(5,3,2),5,3);require(fresh.cleanup(error)&&replacement.cleanup(),"replacement cleanup");
    std::printf("PASS cases=%u checks=%u channels=%zu max_error=0 witnesses skipH=%u skipV=%u swapped=%u noquantize=%u wrap=%u wrongkernel=%u\n",cases,checks,channels,witnesses[0],witnesses[1],witnesses[2],witnesses[3],witnesses[4],witnesses[5]);
}
