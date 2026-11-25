// Independently authored normalized waterwaves operation. GPL-3.0.
#pragma once
#ifndef GL_GLEXT_PROTOTYPES
#define GL_GLEXT_PROTOTYPES 1
#endif
#include <GL/gl.h>
#include <GL/glext.h>
#include "../../src/liveshell_layers.hpp"
#include <array>
#include <cmath>
#include <cstdint>
#include <string>

namespace liveshell_gpu_scene {
// Approximate float shader, NOT a full-domain CPU numeric equivalence claim.
// Caller must choose a verified float-safe frame or use the exact CPU fallback.
// CPU validation below enforces normalized input validity, not float accuracy.
// One owner thread and borrowed current GL 3.3 context. Owns program/VAO/sampler/
// FBO only. Caller owns distinct, source-sized RGBA8 destination; no readback.
// Level-zero inputs: RGBA8, <=2048, base zero, identity swizzle. Input parameters
// remain unchanged. Uploaded row zero remains row zero, with no vertical flip.
// Explicit cleanup requires the live context; abandon_context after its loss.
// Destructor never calls GL. Caller resets framebuffer/read-draw buffer, viewport,
// program, VAO, active texture and texture/sampler bindings on units 0/1/2,
// polygon mode, color mask, blend/depth/stencil/cull/scissor/dither/sRGB/logic-op/
// rasterizer-discard state after every call, including failures.
class WaterwavesPass {
public:
    WaterwavesPass() = default;
    ~WaterwavesPass() = default;
    WaterwavesPass(const WaterwavesPass&) = delete;
    WaterwavesPass& operator=(const WaterwavesPass&) = delete;
    WaterwavesPass(WaterwavesPass&&) = delete;
    WaterwavesPass& operator=(WaterwavesPass&&) = delete;

    bool initialize(std::string& error) {
        error.clear();
        if (program_) return true;
        GLint major=0, minor=0;
        glGetIntegerv(GL_MAJOR_VERSION,&major); glGetIntegerv(GL_MINOR_VERSION,&minor);
        if (!ok(error) || major<3 || (major==3 && minor<3))
            return reject(error,"Waterwaves requires a current OpenGL 3.3 context");
        const char* vertex = "#version 330 core\n"
            "void main(){vec2 p=vec2((gl_VertexID<<1)&2,gl_VertexID&2);"
            "gl_Position=vec4(p*2.0-1.0,0,1);}";
        const char* fragment = R"GLSL(#version 330 core
uniform sampler2D sourceImage,maskImage,phaseImage;
uniform bool masked,phaseMapped,dualWaves,perspective;
uniform vec2 direction1,direction2,phaseUvScale;
uniform ivec2 phaseExtentWhole;
uniform vec2 phaseExtentFraction;
uniform float scale1,scale2,exponent1,exponent2,strengthSquared,clock1,clock2;
uniform float perspectiveAmount;
uniform uvec3 planarPhase1,planarPhase2;
// Explicit ROWS of CPU-prepared inverse; never a column-major matrix upload.
uniform vec3 inverseRow0,inverseRow1,inverseRow2;
out vec4 color;
const float turn=6.2831853071795864769;
vec4 bilinearTexels(sampler2D image,ivec2 n,ivec2 a,vec2 f){
    vec4 r00=texelFetch(image,clamp(a,ivec2(0),n-1),0);
    vec4 r10=texelFetch(image,clamp(a+ivec2(1,0),ivec2(0),n-1),0);
    vec4 r01=texelFetch(image,clamp(a+ivec2(0,1),ivec2(0),n-1),0);
    vec4 r11=texelFetch(image,clamp(a+ivec2(1),ivec2(0),n-1),0);
    // Four independently weighted texels in straight RGBA.
    return r00*((1.0-f.x)*(1.0-f.y))+r10*(f.x*(1.0-f.y))+
           r01*((1.0-f.x)*f.y)+r11*(f.x*f.y);
}
vec4 bilinearAt(sampler2D image,ivec2 n,vec2 p){
    ivec2 a=ivec2(floor(p));vec2 f=p-vec2(a);
    return bilinearTexels(image,n,a,f);
}
vec4 bilinear(sampler2D image,vec2 uv){
    ivec2 n=textureSize(image,0);
    // Clamp before multiplying arbitrary UVs or converting to integers.
    vec2 p=clamp(uv,vec2(0),vec2(1))*vec2(n)-0.5;
    return bilinearAt(image,n,p);
}
float centeredRed(sampler2D image,ivec2 size,ivec2 pixel,ivec2 sourceSize,
                  ivec2 extentWhole,vec2 extentFraction){
    if(all(equal(extentWhole,sourceSize))&&all(equal(extentFraction,vec2(0))))
        return texelFetch(image,min(pixel,size-1),0).r;
    // Texel coordinate is (2*pixel+1)*extent/(2*sourceSize)-0.5.
    // Add one texel to keep integer division and remainder nonnegative.
    // Each numerator fits in a signed int (pixel <=2047, extent <=32768).
    ivec2 center=2*pixel+1;
    ivec2 divisor=2*sourceSize;
    ivec2 numerator=center*extentWhole+sourceSize;
    ivec2 quotient=numerator/divisor;
    ivec2 remainder=numerator-quotient*divisor;
    vec2 f=(vec2(remainder)+vec2(center)*extentFraction)/vec2(divisor);
    ivec2 carry=ivec2(floor(f));
    return bilinearTexels(image,size,quotient-1+carry,f-vec2(carry)).r;
}
float signedSine(float phase,float exponent){
    if(isnan(phase)||isinf(phase))phase=0.0;
    float reduced=phase-turn*round(phase/turn);
    float s=sin(reduced);
    if(exponent==1.0)return s;
    if(s==0.0)return 0.0; // Includes exponent zero: avoid pow(0,0).
    if(exponent==0.0)return sign(s);
    return sign(s)*pow(abs(s),exponent);
}
float planarPhase(uvec3 phase,ivec2 pixel){
    // Unsigned arithmetic wraps at a full turn before conversion to float.
    uint turns=phase.x+phase.y*uint(pixel.x)+phase.z*uint(pixel.y);
    return float(turns)*(turn/4294967296.0);
}
void main(){
    ivec2 pixel=ivec2(gl_FragCoord.xy);
    ivec2 sourceSize=textureSize(sourceImage,0);
    vec2 uv=gl_FragCoord.xy/vec2(sourceSize);
    float coverage=1.0;
    if(masked){
        ivec2 size=textureSize(maskImage,0);
        coverage=centeredRed(maskImage,size,pixel,sourceSize,size,vec2(0));
    }
    if(coverage==0.0||(strengthSquared==0.0&&perspectiveAmount==0.0)){
        color=texelFetch(sourceImage,pixel,0);return;
    }
    float phaseRed=0.0;
    if(phaseMapped){
        // A negative extent selects the general clamped-UV fallback.
        phaseRed=phaseExtentWhole.x<0?bilinear(phaseImage,uv*phaseUvScale).r:
            centeredRed(phaseImage,textureSize(phaseImage,0),pixel,sourceSize,
                        phaseExtentWhole,phaseExtentFraction);
    }
    vec2 xy=uv;bool forward=true;
    if(perspective){
        vec3 p=vec3(uv,1.0);
        vec3 q=vec3(dot(inverseRow0,p),dot(inverseRow1,p),dot(inverseRow2,p));
        forward=q.z>0.0;
        if(forward||(perspectiveAmount!=0.0&&q.z<0.0))xy=q.xy/q.z;
    }
    // Phase-map red survives zero/negative homogeneous depth for BOTH waves.
    float along=dot(xy,direction1);
    float p1=perspective?(forward?clock1+along*scale1:0.0):planarPhase(planarPhase1,pixel);
    float strength=strengthSquared;
    if(perspectiveAmount!=0.0){
        float modulation=perspectiveAmount*abs(dot(xy-vec2(0.5),direction1));
        if(forward)p1+=along*modulation;
        strength+=modulation;
    }
    p1+=phaseRed*turn;
    float wave=signedSine(p1,exponent1);
    if(dualWaves){
        float base2=perspective?(forward?clock2+dot(xy,direction2)*scale2:0.0):planarPhase(planarPhase2,pixel);
        float p2=base2+phaseRed*turn;
        wave*=signedSine(p2,exponent2);
    }
    float amplitude=wave*strength*coverage;
    vec2 offset=vec2(direction1.y,-direction1.x)*amplitude;
    // Zero displacement preserves every source byte without interpolation noise.
    if(all(equal(offset,vec2(0))))color=texelFetch(sourceImage,pixel,0);
    else{
        // The destination shares the source grid, so its center is exact in texels.
        vec2 p=clamp(vec2(pixel)+offset*vec2(sourceSize),vec2(-0.5),vec2(sourceSize)-0.5);
        color=clamp(bilinearAt(sourceImage,sourceSize,p),vec4(0),vec4(1));
    }
}
)GLSL";
        GLuint vs=shader(GL_VERTEX_SHADER,vertex,error);
        GLuint fs=vs?shader(GL_FRAGMENT_SHADER,fragment,error):0;
        if(vs&&fs){
            program_=glCreateProgram(); glAttachShader(program_,vs);
            glAttachShader(program_,fs); glLinkProgram(program_);
        }
        if(vs)glDeleteShader(vs);
        if(fs)glDeleteShader(fs);
        GLint linked=0;
        if(program_)glGetProgramiv(program_,GL_LINK_STATUS,&linked);
        if(!linked||!ok(error)){
            if(error.empty()){
                char log[1024]{};
                if(program_)glGetProgramInfoLog(program_,sizeof(log),nullptr,log);
                error=std::string("Waterwaves shader link failed: ")+log;
            }
            std::string ignored;cleanup(ignored);return false;
        }
        const char* names[]={"sourceImage","maskImage","phaseImage","masked","phaseMapped",
            "dualWaves","perspective","direction1","direction2","phaseUvScale","scale1",
            "scale2","exponent1","exponent2","strengthSquared","clock1","clock2",
            "inverseRow0","inverseRow1","inverseRow2","phaseExtentWhole","phaseExtentFraction",
            "perspectiveAmount","planarPhase1","planarPhase2"};
        bool locationsValid=true;
        for(std::size_t i=0;i<uniforms_.size();++i){uniforms_[i]=glGetUniformLocation(program_,names[i]);locationsValid&=uniforms_[i]>=0;}
        glGenVertexArrays(1,&vao_);glGenSamplers(1,&sampler_);glGenFramebuffers(1,&fbo_);
        glSamplerParameteri(sampler_,GL_TEXTURE_MIN_FILTER,GL_NEAREST);
        glSamplerParameteri(sampler_,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
        glSamplerParameteri(sampler_,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
        glSamplerParameteri(sampler_,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
        if(!ok(error)||!vao_||!sampler_||!fbo_||!locationsValid){
            if(error.empty())error="Waterwaves resource initialization failed";
            std::string ignored;cleanup(ignored);return false;
        }
        return true;
    }

    bool render_to(GLuint source,int width,int height,const liveshell_layers::Effect& effect,
                   double effectTime,GLuint mask,GLuint phase,GLuint destination,std::string& error){
        error.clear();
        if(!source||!destination||width<1||height<1||width>2048||height>2048)
            return reject(error,"Invalid waterwaves layout");
        if(source==destination||(mask&&mask==destination)||(phase&&phase==destination))
            return reject(error,"Waterwaves framebuffer feedback rejected");
        auto water=effect.water; // Recompute every derived field from authored data.
        if(effect.type!="waterwaves"||!liveshell_waterwaves::prepare(water)||
           !std::isfinite(effectTime)||std::abs(effectTime)>1e9)
            return reject(error,"Invalid waterwaves parameters or time");
        for(int i=0;i<2;++i){
            const double scale=effect.timeOffsetUvScale[i];
            const double extent=i?height:width;
            const double maxUv=((extent-.5)/extent)*scale;
            if(!std::isfinite(scale)||scale<=0||scale>1e9||!std::isfinite(maxUv)||std::abs(maxUv)>1e9)
                return reject(error,"Invalid waterwaves phase-map coordinates");
        }
        std::array<int,2> phaseSize{};
        if(!input(source,width,height,error)||!input(destination,width,height,error)||
           (mask&&!input(mask,0,0,error))||(phase&&!input(phase,0,0,error,&phaseSize)))return false;
        std::array<int,2> phaseExtentWhole{-1,-1};
        std::array<float,2> phaseExtentFraction{};
        if(phase&&effect.timeOffsetUvScale[0]<=16&&effect.timeOffsetUvScale[1]<=16){
            for(int i=0;i<2;++i){
                const double extent=phaseSize[i]*effect.timeOffsetUvScale[i];
                phaseExtentWhole[i]=int(extent);
                phaseExtentFraction[i]=float(extent-phaseExtentWhole[i]);
            }
        }
        if(!initialize(error))return false;
        glBindFramebuffer(GL_FRAMEBUFFER,fbo_);
        glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,destination,0);
        glDrawBuffer(GL_COLOR_ATTACHMENT0);glReadBuffer(GL_COLOR_ATTACHMENT0);
        if(!ok(error)||glCheckFramebufferStatus(GL_FRAMEBUFFER)!=GL_FRAMEBUFFER_COMPLETE)
            return reject(error,"Waterwaves destination framebuffer incomplete");
        glViewport(0,0,width,height);
        for(GLenum state:{GL_BLEND,GL_DEPTH_TEST,GL_STENCIL_TEST,GL_CULL_FACE,GL_SCISSOR_TEST,
                         GL_DITHER,GL_FRAMEBUFFER_SRGB,GL_COLOR_LOGIC_OP,GL_RASTERIZER_DISCARD})glDisable(state);
        glPolygonMode(GL_FRONT_AND_BACK,GL_FILL);glColorMask(GL_TRUE,GL_TRUE,GL_TRUE,GL_TRUE);
        glUseProgram(program_);glBindVertexArray(vao_);
        glActiveTexture(GL_TEXTURE0);glBindTexture(GL_TEXTURE_2D,source);glBindSampler(0,sampler_);
        glActiveTexture(GL_TEXTURE1);glBindTexture(GL_TEXTURE_2D,mask);glBindSampler(1,sampler_);
        glActiveTexture(GL_TEXTURE2);glBindTexture(GL_TEXTURE_2D,phase);glBindSampler(2,sampler_);
        glUniform1i(uniforms_[0],0);glUniform1i(uniforms_[1],1);glUniform1i(uniforms_[2],2);
        glUniform1i(uniforms_[3],mask!=0);glUniform1i(uniforms_[4],phase!=0);
        glUniform1i(uniforms_[5],water.dualWaves);glUniform1i(uniforms_[6],water.perspective);
        glUniform2f(uniforms_[7],float(water.directionVector[0]),float(water.directionVector[1]));
        glUniform2f(uniforms_[8],float(water.directionVector2[0]),float(water.directionVector2[1]));
        glUniform2f(uniforms_[9],float(effect.timeOffsetUvScale[0]),float(effect.timeOffsetUvScale[1]));
        glUniform1f(uniforms_[10],float(water.scale));glUniform1f(uniforms_[11],float(water.scale2));
        glUniform1f(uniforms_[12],float(water.exponent));glUniform1f(uniforms_[13],float(water.exponent2));
        glUniform1f(uniforms_[14],float(water.strength*water.strength));
        const auto clock=liveshell_waterwaves::frame(water,effectTime);
        // Reducing the CPU long-double clocks improves ordinary frames. It does
        // not establish equivalence to rounding a full large CPU spatial phase.
        glUniform1f(uniforms_[15],float(std::remainder(clock.clock,liveshell_waterwaves::turn)));
        glUniform1f(uniforms_[16],float(std::remainder(clock.clock2,liveshell_waterwaves::turn)));
        const auto& m=water.inverse.values;
        for(int row=0;row<3;++row)glUniform3f(uniforms_[17+row],float(m[row*3]),float(m[row*3+1]),float(m[row*3+2]));
        glUniform2i(uniforms_[20],phaseExtentWhole[0],phaseExtentWhole[1]);
        glUniform2f(uniforms_[21],phaseExtentFraction[0],phaseExtentFraction[1]);
        glUniform1f(uniforms_[22],float(water.perspectiveAmount));
        if(!water.perspective) {
            const auto first=planar_phase(clock.clock,water.directionVector,water.scale,width,height);
            glUniform3ui(uniforms_[23],first[0],first[1],first[2]);
            if(water.dualWaves) {
                const auto second=planar_phase(clock.clock2,water.directionVector2,water.scale2,width,height);
                glUniform3ui(uniforms_[24],second[0],second[1],second[2]);
            }
        }
        if(!ok(error))return false;
        glDrawArrays(GL_TRIANGLES,0,3);return ok(error);
    }

    bool cleanup(std::string& error){
        error.clear();
        if(!program_&&!vao_&&!sampler_&&!fbo_)return true;
        if(fbo_)glDeleteFramebuffers(1,&fbo_);
        if(sampler_)glDeleteSamplers(1,&sampler_);
        if(vao_)glDeleteVertexArrays(1,&vao_);
        if(program_)glDeleteProgram(program_);
        abandon_context();return ok(error);
    }
    void abandon_context() noexcept{
        program_=vao_=sampler_=fbo_=0;
        for(auto& location:uniforms_)location=-1;
    }
private:
    static std::array<std::uint32_t,3> planar_phase(long double clock,const std::array<double,2>& direction,
                                                     double scale,int width,int height) {
        const auto encode=[](long double radians) {
            const auto turns=std::remainder(radians,liveshell_waterwaves::turn)/liveshell_waterwaves::turn;
            return static_cast<std::uint32_t>(std::llround(turns*0x1p32L));
        };
        const long double x=static_cast<long double>(direction[0])*scale/width;
        const long double y=static_cast<long double>(direction[1])*scale/height;
        return {encode(std::remainder(clock,liveshell_waterwaves::turn)+(x+y)*.5L),encode(x),encode(y)};
    }
    static bool reject(std::string& error,const char* why){error=why;return false;}
    static bool ok(std::string& error){
        bool success=true;
        while(glGetError()!=GL_NO_ERROR)success=false;
        if(!success)error="Waterwaves OpenGL error";
        return success;
    }
    static GLuint shader(GLenum type,const char* source,std::string& error){
        GLuint value=glCreateShader(type);
        if(!value){reject(error,"Waterwaves shader creation failed");return 0;}
        glShaderSource(value,1,&source,nullptr);glCompileShader(value);
        GLint compiled=0;glGetShaderiv(value,GL_COMPILE_STATUS,&compiled);
        if(!compiled||!ok(error)){
            char log[1024]{};glGetShaderInfoLog(value,sizeof(log),nullptr,log);
            error=std::string("Waterwaves shader compile failed: ")+log;
            glDeleteShader(value);return 0;
        }
        return value;
    }
    static bool input(GLuint texture,int width,int height,std::string& error,std::array<int,2>* size=nullptr){
        if(!glIsTexture(texture))return reject(error,"Invalid waterwaves texture");
        glActiveTexture(GL_TEXTURE0);glBindTexture(GL_TEXTURE_2D,texture);
        GLint w=0,h=0,format=0,base=0,swizzle[4]{};
        glGetTexLevelParameteriv(GL_TEXTURE_2D,0,GL_TEXTURE_WIDTH,&w);
        glGetTexLevelParameteriv(GL_TEXTURE_2D,0,GL_TEXTURE_HEIGHT,&h);
        glGetTexLevelParameteriv(GL_TEXTURE_2D,0,GL_TEXTURE_INTERNAL_FORMAT,&format);
        glGetTexParameteriv(GL_TEXTURE_2D,GL_TEXTURE_BASE_LEVEL,&base);
        glGetTexParameteriv(GL_TEXTURE_2D,GL_TEXTURE_SWIZZLE_RGBA,swizzle);
        if(!ok(error))return false;
        if(w<1||h<1||w>2048||h>2048||format!=GL_RGBA8||base!=0||
           swizzle[0]!=GL_RED||swizzle[1]!=GL_GREEN||swizzle[2]!=GL_BLUE||swizzle[3]!=GL_ALPHA||
           (width&&(w!=width||h!=height)))return reject(error,"Invalid waterwaves texture layout");
        if(size)*size={w,h};
        return true;
    }
    GLuint program_=0,vao_=0,sampler_=0,fbo_=0;
    std::array<GLint,25> uniforms_{};
};
} // namespace liveshell_gpu_scene
