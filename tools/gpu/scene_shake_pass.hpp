// Independently authored normalized shake operation. GPL-3.0.
#pragma once
#ifndef GL_GLEXT_PROTOTYPES
#define GL_GLEXT_PROTOTYPES 1
#endif
#include <GL/gl.h>
#include <GL/glext.h>
#include "../../src/liveshell_layers.hpp"
#include <cmath>
#include <string>

namespace liveshell_gpu_scene {
// Approximate float shader, NOT a full-domain CPU numeric equivalence claim.
// Caller must choose a verified float-safe frame or use the exact CPU fallback.
// CPU validation below enforces used normalized fields and rejects float-
// collapsed bounds; it is NOT a sufficient shader-path precision selector.
// Tiny bounds gaps, fractional-friction branch boundaries, large strengths/map
// scales and cancellation may amplify float error. Caller selects a measured
// ordinary frame or exact whole-chain CPU fallback before invoking this pass.
// One owner thread and borrowed current GL 3.3 context. Owns program/VAO/sampler/
// FBO only. Caller owns distinct, source-sized RGBA8 destination; no readback.
// Level-zero inputs: RGBA8, RGBA32F cached coefficients, R32F phase scalars.
// All are <=2048, base zero, with identity swizzle. Input parameters remain
// unchanged. Uploaded row zero remains row zero, with no vertical flip.
// Explicit cleanup requires the live context; abandon_context after its loss.
// Destructor never calls GL. Caller resets framebuffer/read-draw buffer, viewport,
// program, VAO, active texture and texture/sampler bindings on units 0/1/2/3,
// polygon mode, color mask, blend/depth/stencil/cull/scissor/dither/sRGB/logic-op/
// rasterizer-discard state after every call, including failures.
class ShakePass {
public:
    ShakePass() = default;
    ~ShakePass() = default;
    ShakePass(const ShakePass&) = delete;
    ShakePass& operator=(const ShakePass&) = delete;
    ShakePass(ShakePass&&) = delete;
    ShakePass& operator=(ShakePass&&) = delete;

    bool initialize(std::string& error) {
        error.clear();
        if (program_) return true;
        GLint major=0, minor=0;
        glGetIntegerv(GL_MAJOR_VERSION,&major); glGetIntegerv(GL_MINOR_VERSION,&minor);
        if (!ok(error) || major<3 || (major==3 && minor<3))
            return reject(error,"Shake requires a current OpenGL 3.3 context");
        const char* vertex = "#version 330 core\n"
            "void main(){vec2 p=vec2((gl_VertexID<<1)&2,gl_VertexID&2);"
            "gl_Position=vec4(p*2.0-1.0,0,1);}";
        const char* fragment = R"GLSL(#version 330 core
uniform sampler2D sourceImage,flowImage,phaseImage,maskImage;
uniform bool flowed,phaseMapped,masked,noisy;
uniform int directionMode,cacheMode; // 0: maps, 1: field phase, 2: constant scalar, 3: phase table
uniform vec2 friction,bounds,flowUvScale,maskUvScale,maskTexelsPerSourcePixel;
uniform float strengthSquared,clock;
uniform vec4 noiseClocks,cacheCoefficients;
out vec4 color;
const float turn=6.2831853071795864769;
vec4 bilinearAt(sampler2D image,ivec2 n,vec2 p){
    ivec2 a=ivec2(floor(p));vec2 f=p-vec2(a);
    vec4 r00=texelFetch(image,clamp(a,ivec2(0),n-1),0);
    vec4 r10=texelFetch(image,clamp(a+ivec2(1,0),ivec2(0),n-1),0);
    vec4 r01=texelFetch(image,clamp(a+ivec2(0,1),ivec2(0),n-1),0);
    vec4 r11=texelFetch(image,clamp(a+ivec2(1),ivec2(0),n-1),0);
    // Four independently weighted texels in straight RGBA.
    return r00*((1.0-f.x)*(1.0-f.y))+r10*(f.x*(1.0-f.y))+
           r01*((1.0-f.x)*f.y)+r11*(f.x*f.y);
}
vec4 bilinear(sampler2D image,vec2 uv){
    ivec2 n=textureSize(image,0);
    // Clamp before multiplying arbitrary UVs or converting to integers.
    return bilinearAt(image,n,clamp(uv,vec2(0),vec2(1))*vec2(n)-0.5);
}
float eased(float phase){
    float mapped=sin(phase)*.498+.5;
    return cos(phase)>=0.0?pow(mapped,friction.y):1.0-pow(1.0-mapped,friction.x);
}
void main(){
    ivec2 pixel=ivec2(gl_FragCoord.xy);
    ivec2 sourceSize=textureSize(sourceImage,0);
    vec2 uv=gl_FragCoord.xy/vec2(sourceSize);
    vec4 original=texelFetch(sourceImage,pixel,0);
    // Missing normalized flow is EXACTLY neutral, unlike a byte127 map.
    if(!flowed||strengthSquared==0.0){color=original;return;}
    vec2 offset;
    if(cacheMode!=0){
        vec4 spatial=texelFetch(flowImage,pixel,0);
        float scalar=cacheCoefficients.w;
        if(cacheMode==1){
            // sin(local + clock) = sin(local)*cos(clock) + cos(local)*sin(clock).
            float value=cacheCoefficients.z+dot(cacheCoefficients.xy,spatial.ba);
            value=clamp((value-bounds.x)/(bounds.y-bounds.x),0.0,1.0);
            scalar=directionMode==0?value*2.0-1.0:directionMode==1?value:value-1.0;
        }else if(cacheMode==3){
            int tableWidth=textureSize(phaseImage,0).x;
            int index=int(spatial.b);
            scalar=texelFetch(phaseImage,ivec2(index%tableWidth,index/tableWidth),0).r;
        }
        offset=scalar*strengthSquared*spatial.rg;
    }else{
        vec2 mapUv=uv*flowUvScale;
        vec2 flow=bilinear(flowImage,mapUv).rg;
        float red=phaseMapped?bilinear(phaseImage,mapUv).r:0.0;
        float phase=(red-round(red))*turn;
        float value;
        if(noisy){
            // Four HALF-weighted responses: do not average the four samples.
            value=.5*eased(noiseClocks.x+phase)+.5*eased(noiseClocks.y+phase)+
                  .5*eased(noiseClocks.z+phase)+.5*eased(noiseClocks.w+phase);
        }else value=eased(clock+phase);
        value=clamp((value-bounds.x)/(bounds.y-bounds.x),0.0,1.0);
        float scalar=directionMode==0?value*2.0-1.0:directionMode==1?value:value-1.0;
        offset=scalar*strengthSquared*((flow-vec2(.498))*2.0);
    }
    if(all(equal(offset,vec2(0)))){color=original;return;}
    vec4 displaced;
    float coverage=1.0;
    if(cacheMode!=0){
        // Destination and source share a grid, so the center is exact in texels.
        vec2 p=vec2(pixel)+offset*vec2(sourceSize);
        displaced=bilinearAt(sourceImage,sourceSize,clamp(p,vec2(-0.5),vec2(sourceSize)-0.5));
        if(masked){
            ivec2 maskSize=textureSize(maskImage,0);
            // The mask derivative with respect to source texels is mask extent
            // times UV scale divided by source extent. Use the unclamped source
            // coordinate because the mask and source clamp at different points.
            bool sameGrid=all(equal(maskSize,sourceSize))&&all(equal(maskUvScale,vec2(1)));
            vec2 q=sameGrid?p:(p+0.5)*maskTexelsPerSourcePixel-0.5;
            coverage=bilinearAt(maskImage,maskSize,clamp(q,vec2(-0.5),vec2(maskSize)-0.5)).r;
        }
    }else{
        displaced=bilinear(sourceImage,uv+offset);
        if(masked)coverage=bilinear(maskImage,(uv+offset)*maskUvScale).r;
    }
    // For this mix, errors in displaced color are weighted by coverage, and
    // errors in coverage are weighted by the displaced-to-original difference.
    color=masked?original+(displaced-original)*coverage:displaced;
    color=clamp(color,vec4(0),vec4(1));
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
                error=std::string("Shake shader link failed: ")+log;
            }
            std::string ignored;cleanup(ignored);return false;
        }
        const char* names[]={"sourceImage","flowImage","phaseImage","maskImage","flowed","phaseMapped",
            "masked","noisy","directionMode","friction","bounds","strengthSquared","clock","noiseClocks",
            "flowUvScale","maskUvScale","cacheMode","cacheCoefficients","maskTexelsPerSourcePixel"};
        bool locationsValid=true;
        for(unsigned i=0;i<sizeof(names)/sizeof(names[0]);++i){
            uniforms_[i]=glGetUniformLocation(program_,names[i]);locationsValid&=uniforms_[i]>=0;
        }
        glGenVertexArrays(1,&vao_);glGenSamplers(1,&sampler_);glGenFramebuffers(1,&fbo_);
        glSamplerParameteri(sampler_,GL_TEXTURE_MIN_FILTER,GL_NEAREST);
        glSamplerParameteri(sampler_,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
        glSamplerParameteri(sampler_,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
        glSamplerParameteri(sampler_,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
        if(!ok(error)||!vao_||!sampler_||!fbo_||!locationsValid){
            if(error.empty())error="Shake resource initialization failed";
            std::string ignored;cleanup(ignored);return false;
        }
        return true;
    }

    bool render_to(GLuint source,int width,int height,const liveshell_layers::Effect& effect,
                   double effectTime,GLuint flow,GLuint phase,GLuint mask,GLuint destination,std::string& error){
        return render(source,width,height,effect,effectTime,flow,phase,mask,destination,error,0,nullptr);
    }

    // Borrow a source-sized RGBA32F field sampled at the source pixel centers.
    // RG store 2*(flow-.498); BA store sin/cos of the wrapped local phase in radians.
    // The caller supplies coefficients matching the selected maps and coordinates.
    // If local phase is uniform, constantScalar may supply the canonical signed
    // frame scalar in [-1,1] after bounds and direction, before strength squared.
    bool render_cached_to(GLuint source,int width,int height,const liveshell_layers::Effect& effect,
                          double effectTime,GLuint coefficients,GLuint destination,std::string& error,
                          const double* constantScalar=nullptr,GLuint mask=0){
        if(!coefficients)return reject(error,"Missing shake coefficient texture");
        if((effect.mask!=-1||!effect.maskFrames.empty())&&!constantScalar)
            return reject(error,"Cached masked shake requires a constant scalar");
        if((effect.mask>=0)!=(mask!=0))
            return reject(error,"Cached shake mask does not match prepared effect");
        if(constantScalar){
            if(!std::isfinite(*constantScalar)||std::abs(*constantScalar)>1)
                return reject(error,"Invalid cached shake scalar");
        }else if(effect.shake.friction!=std::array<double,2>{1,1}){
            return reject(error,"Cached shake requires unit friction or a constant scalar");
        }
        return render(source,width,height,effect,effectTime,coefficients,0,mask,destination,error,
                      constantScalar?2:1,constantScalar);
    }

    // RG hold the centered flow and B holds the exact nonnegative integer index
    // into the caller's row-major R32F table. A is unused. Table entries hold
    // canonical signed scalars after bounds and direction, before strength
    // squared. Every field index must refer to an initialized table entry.
    bool render_cached_phase_to(GLuint source,int width,int height,const liveshell_layers::Effect& effect,
                                double effectTime,GLuint coefficients,GLuint phaseScalars,
                                GLuint destination,std::string& error,GLuint mask=0){
        if(!coefficients||!phaseScalars)return reject(error,"Missing shake coefficient or phase scalar texture");
        if((effect.mask>=0)!=(mask!=0))
            return reject(error,"Cached shake mask does not match prepared effect");
        return render(source,width,height,effect,effectTime,coefficients,phaseScalars,mask,destination,error,3,nullptr);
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
    bool render(GLuint source,int width,int height,const liveshell_layers::Effect& effect,
                double effectTime,GLuint flow,GLuint phase,GLuint mask,GLuint destination,std::string& error,
                int cacheMode,const double* constantScalar){
        error.clear();
        if(!source||!destination||width<1||height<1||width>2048||height>2048)
            return reject(error,"Invalid shake layout");
        if(source==destination||(flow&&flow==destination)||(phase&&phase==destination)||(mask&&mask==destination))
            return reject(error,"Shake framebuffer feedback rejected");
        const auto& p=effect.shake;
        if(effect.type!="shake"||!liveshell_shake::prepare(p)||!std::isfinite(effectTime)||std::abs(effectTime)>1e9)
            return reject(error,"Invalid shake parameters or time");
        for(const auto& scale:{effect.flowUvScale,effect.maskUvScale})for(double value:scale)
            if(!std::isfinite(value)||value<=0||value>1e9)return reject(error,"Invalid shake map coordinates");
        if(effect.timeOffsetUvScale!=std::array<double,2>{1,1})
            return reject(error,"Shake phase shares flow coordinates");
        // Legal double bounds may collapse to the same float. Only shader modes
        // that normalize the scalar here need distinct float bounds.
        const float lower=float(p.bounds[0]),upper=float(p.bounds[1]);
        if(cacheMode<2&&upper==lower)return reject(error,"Shake bounds collapse at float precision");
        std::array<int,2> maskSize{};
        if(!input(source,width,height,error)||!input(destination,width,height,error)||
           (flow&&!input(flow,cacheMode?width:0,cacheMode?height:0,error,cacheMode?GL_RGBA32F:GL_RGBA8))||
           (phase&&!input(phase,0,0,error,cacheMode==3?GL_R32F:GL_RGBA8))||
           (mask&&!input(mask,0,0,error,GL_RGBA8,&maskSize)))return false;
        if(!initialize(error))return false;
        glBindFramebuffer(GL_FRAMEBUFFER,fbo_);
        glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,destination,0);
        glDrawBuffer(GL_COLOR_ATTACHMENT0);glReadBuffer(GL_COLOR_ATTACHMENT0);
        if(!ok(error)||glCheckFramebufferStatus(GL_FRAMEBUFFER)!=GL_FRAMEBUFFER_COMPLETE)
            return reject(error,"Shake destination framebuffer incomplete");
        glViewport(0,0,width,height);
        for(GLenum state:{GL_BLEND,GL_DEPTH_TEST,GL_STENCIL_TEST,GL_CULL_FACE,GL_SCISSOR_TEST,
                         GL_DITHER,GL_FRAMEBUFFER_SRGB,GL_COLOR_LOGIC_OP,GL_RASTERIZER_DISCARD})glDisable(state);
        glPolygonMode(GL_FRONT_AND_BACK,GL_FILL);glColorMask(GL_TRUE,GL_TRUE,GL_TRUE,GL_TRUE);
        glUseProgram(program_);glBindVertexArray(vao_);
        const GLuint textures[]={source,flow,phase,mask};
        for(unsigned unit=0;unit<4;++unit){glActiveTexture(GL_TEXTURE0+unit);glBindTexture(GL_TEXTURE_2D,textures[unit]);glBindSampler(unit,sampler_);}
        for(int i=0;i<4;++i)glUniform1i(uniforms_[i],i);
        glUniform1i(uniforms_[4],flow!=0);glUniform1i(uniforms_[5],phase!=0);glUniform1i(uniforms_[6],mask!=0);
        glUniform1i(uniforms_[8],p.direction);
        glUniform2f(uniforms_[10],lower,upper);glUniform1f(uniforms_[11],float(p.strength*p.strength));
        glUniform1i(uniforms_[16],cacheMode);
        glUniform2f(uniforms_[15],float(effect.maskUvScale[0]),float(effect.maskUvScale[1]));
        if(cacheMode&&mask){
            glUniform2f(uniforms_[18],float(maskSize[0]*effect.maskUvScale[0]/width),
                        float(maskSize[1]*effect.maskUvScale[1]/height));
        }
        if(cacheMode==2){
            glUniform4f(uniforms_[17],0,0,0,float(*constantScalar));
        }else if(cacheMode==1){
            const auto clock=liveshell_shake::frame(p,effectTime);
            long double cosCoefficient=0,sinCoefficient=0;
            if(p.noise){
                for(long double phaseClock:clock.noisePhases){
                    cosCoefficient+=.249L*std::cos(phaseClock);
                    sinCoefficient+=.249L*std::sin(phaseClock);
                }
            }else{
                cosCoefficient=.498L*std::cos(clock.phase);
                sinCoefficient=.498L*std::sin(clock.phase);
            }
            glUniform4f(uniforms_[17],float(cosCoefficient),float(sinCoefficient),p.noise?1.f:.5f,0);
        }else if(cacheMode==0){
            glUniform1i(uniforms_[7],p.noise);
            glUniform2f(uniforms_[9],float(p.friction[0]),float(p.friction[1]));
            const auto clock=liveshell_shake::frame(p,effectTime);
            glUniform1f(uniforms_[12],float(clock.phase));
            glUniform4f(uniforms_[13],float(clock.noisePhases[0]),float(clock.noisePhases[1]),float(clock.noisePhases[2]),float(clock.noisePhases[3]));
            glUniform2f(uniforms_[14],float(effect.flowUvScale[0]),float(effect.flowUvScale[1]));
        }
        if(!ok(error))return false;
        glDrawArrays(GL_TRIANGLES,0,3);return ok(error);
    }

    static bool reject(std::string& error,const char* why){error=why;return false;}
    static bool ok(std::string& error){
        bool success=true;
        while(glGetError()!=GL_NO_ERROR)success=false;
        if(!success)error="Shake OpenGL error";
        return success;
    }
    static GLuint shader(GLenum type,const char* source,std::string& error){
        GLuint value=glCreateShader(type);
        if(!value){reject(error,"Shake shader creation failed");return 0;}
        glShaderSource(value,1,&source,nullptr);glCompileShader(value);
        GLint compiled=0;glGetShaderiv(value,GL_COMPILE_STATUS,&compiled);
        if(!compiled||!ok(error)){
            char log[1024]{};glGetShaderInfoLog(value,sizeof(log),nullptr,log);
            error=std::string("Shake shader compile failed: ")+log;
            glDeleteShader(value);return 0;
        }
        return value;
    }
    static bool input(GLuint texture,int width,int height,std::string& error,GLint expectedFormat=GL_RGBA8,
                      std::array<int,2>* size=nullptr){
        if(!glIsTexture(texture))return reject(error,"Invalid shake texture");
        glActiveTexture(GL_TEXTURE0);glBindTexture(GL_TEXTURE_2D,texture);
        GLint w=0,h=0,format=0,base=0,swizzle[4]{};
        glGetTexLevelParameteriv(GL_TEXTURE_2D,0,GL_TEXTURE_WIDTH,&w);
        glGetTexLevelParameteriv(GL_TEXTURE_2D,0,GL_TEXTURE_HEIGHT,&h);
        glGetTexLevelParameteriv(GL_TEXTURE_2D,0,GL_TEXTURE_INTERNAL_FORMAT,&format);
        glGetTexParameteriv(GL_TEXTURE_2D,GL_TEXTURE_BASE_LEVEL,&base);
        glGetTexParameteriv(GL_TEXTURE_2D,GL_TEXTURE_SWIZZLE_RGBA,swizzle);
        if(!ok(error))return false;
        if(w<1||h<1||w>2048||h>2048||format!=expectedFormat||base!=0||
           swizzle[0]!=GL_RED||swizzle[1]!=GL_GREEN||swizzle[2]!=GL_BLUE||swizzle[3]!=GL_ALPHA||
           (width&&(w!=width||h!=height)))return reject(error,"Invalid shake texture layout");
        if(size)*size={w,h};
        return true;
    }
    GLuint program_=0,vao_=0,sampler_=0,fbo_=0;
    GLint uniforms_[19]{};
};
} // namespace liveshell_gpu_scene
