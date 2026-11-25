// Authored normalized pulse in a borrowed OpenGL 3.3 context. GPL-3.0.
#pragma once
#ifndef GL_GLEXT_PROTOTYPES
#define GL_GLEXT_PROTOTYPES 1
#endif
#include <GL/gl.h>
#include <GL/glext.h>
#include "../../src/liveshell_layers.hpp"
#include <string>

namespace liveshell_gpu_scene {
// One owner thread, same borrowed current context for each operation. Owns only
// program, VAO, nearest sampler and FBO. Caller supplies a distinct source-sized
// level-zero RGBA8 destination. Inputs <=2048, base zero, identity RGBA swizzle.
// No readback or texture parameter mutation; no vertical flip; alpha retained.
// cleanup requires the live context; abandon_context follows context loss.
// Destructor performs no GL calls. Caller resets framebuffer/read-draw buffer,
// viewport, program, VAO, unit-0 texture/sampler, polygon/color-mask and enable
// states after each call (including failed calls), like other scene passes.
// Positive gains >255 require exact CPU texel centers on both axes; otherwise
// render_to rejects before drawing and the caller can select CPU fallback.
class PulsePass {
public:
    PulsePass() = default;
    ~PulsePass() = default;
    PulsePass(const PulsePass&) = delete;
    PulsePass& operator=(const PulsePass&) = delete;
    PulsePass(PulsePass&&) = delete;
    PulsePass& operator=(PulsePass&&) = delete;

    // No GL calls. Integration can select whole-chain CPU fallback before any
    // draw when huge gains amplify CPU bilinear texel-center rounding noise.
    static bool float_candidate(const liveshell_layers::Effect& effect,double time,int width,int height){
        std::array<double,3> gains{};
        return width>0&&height>0&&width<=2048&&height<=2048&&derive(effect,time,gains)&&
               precise_grid(gains,width,height);
    }

    bool initialize(std::string& error) {
        error.clear();
        if (program_) return true;
        GLint major=0,minor=0;
        glGetIntegerv(GL_MAJOR_VERSION,&major);glGetIntegerv(GL_MINOR_VERSION,&minor);
        if (!ok(error)||major<3||(major==3&&minor<3))
            return reject(error,"Pulse requires a current OpenGL 3.3 context");
        const char* vertex="#version 330 core\n"
            "void main(){vec2 p=vec2((gl_VertexID<<1)&2,gl_VertexID&2);"
            "gl_Position=vec4(p*2.0-1.0,0,1);}";
        const char* fragment="#version 330 core\n"
            "uniform sampler2D sourceImage;uniform vec3 gains;out vec4 color;"
            "void main(){vec4 s=texelFetch(sourceImage,ivec2(gl_FragCoord.xy),0);"
            "color=vec4(clamp(s.rgb*gains,0.0,1.0),s.a);}";
        GLuint vs=shader(GL_VERTEX_SHADER,vertex,error);
        GLuint fs=vs?shader(GL_FRAGMENT_SHADER,fragment,error):0;
        if(vs&&fs){program_=glCreateProgram();glAttachShader(program_,vs);
            glAttachShader(program_,fs);glLinkProgram(program_);}
        if(vs)glDeleteShader(vs);
        if(fs)glDeleteShader(fs);
        GLint linked=0;
        if(program_)glGetProgramiv(program_,GL_LINK_STATUS,&linked);
        if(!linked||!ok(error)){
            if(error.empty()){
                char log[1024]{};
                if(program_)glGetProgramInfoLog(program_,sizeof(log),nullptr,log);
                error=std::string("Pulse shader link failed: ")+log;
            }
            std::string ignored;cleanup(ignored);return false;
        }
        source_=glGetUniformLocation(program_,"sourceImage");
        gains_=glGetUniformLocation(program_,"gains");
        glGenVertexArrays(1,&vao_);glGenSamplers(1,&sampler_);glGenFramebuffers(1,&fbo_);
        glSamplerParameteri(sampler_,GL_TEXTURE_MIN_FILTER,GL_NEAREST);
        glSamplerParameteri(sampler_,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
        glSamplerParameteri(sampler_,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
        glSamplerParameteri(sampler_,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
        if(!ok(error)||!vao_||!sampler_||!fbo_||source_<0||gains_<0){
            if(error.empty())error="Pulse resource initialization failed";
            std::string ignored;cleanup(ignored);return false;
        }
        return true;
    }

    bool render_to(GLuint source,int width,int height,const liveshell_layers::Effect& effect,
                   double time,GLuint destination,std::string& error){
        error.clear();
        if(!source||!destination||width<1||height<1||width>2048||height>2048)
            return reject(error,"Invalid pulse layout");
        if(source==destination)return reject(error,"Pulse framebuffer feedback rejected");
        std::array<double,3> derived{};
        if(!derive(effect,time,derived))
            return reject(error,"Invalid pulse parameters or time");
        if(!precise_grid(derived,width,height))
            return reject(error,"Pulse precision requires CPU fallback: huge positive gain on inexact texel-center grid");
        float gains[3]{};
        for(int i=0;i<3;++i){
            // RGBA8 nonzero channels are >=1/255. Larger positive gains already
            // saturate every such channel; zero stays zero, negative clamps zero.
            gains[i]=static_cast<float>(std::clamp(derived[i],-255.0,255.0));
        }
        if(!input(source,width,height,error)||!input(destination,width,height,error))return false;
        if(!initialize(error))return false;
        glBindFramebuffer(GL_FRAMEBUFFER,fbo_);
        glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,destination,0);
        glDrawBuffer(GL_COLOR_ATTACHMENT0);glReadBuffer(GL_COLOR_ATTACHMENT0);
        if(!ok(error)||glCheckFramebufferStatus(GL_FRAMEBUFFER)!=GL_FRAMEBUFFER_COMPLETE)
            return reject(error,"Pulse destination framebuffer incomplete");
        glViewport(0,0,width,height);
        for(GLenum state:{GL_BLEND,GL_DEPTH_TEST,GL_STENCIL_TEST,GL_CULL_FACE,GL_SCISSOR_TEST,
                         GL_DITHER,GL_FRAMEBUFFER_SRGB,GL_COLOR_LOGIC_OP,GL_RASTERIZER_DISCARD})glDisable(state);
        glPolygonMode(GL_FRONT_AND_BACK,GL_FILL);glColorMask(GL_TRUE,GL_TRUE,GL_TRUE,GL_TRUE);
        glUseProgram(program_);glBindVertexArray(vao_);
        glActiveTexture(GL_TEXTURE0);glBindTexture(GL_TEXTURE_2D,source);glBindSampler(0,sampler_);
        glUniform1i(source_,0);glUniform3f(gains_,gains[0],gains[1],gains[2]);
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
        program_=vao_=sampler_=fbo_=0;source_=gains_=-1;
    }
private:
    static bool derive(const liveshell_layers::Effect& effect,double time,std::array<double,3>& gains){
        namespace cpu=liveshell_layers::detail;
        if(effect.type!="pulse"||!cpu::finite(time)||!cpu::finite(effect.speed)||
           !cpu::finite(effect.phase)||!cpu::finite(effect.amount)||!cpu::finite(effect.power)||
           !cpu::finite(effect.bounds)||!cpu::finite(effect.tintlow)||!cpu::finite(effect.tinthigh)||
           effect.amount<0||effect.power<0||effect.power>16||effect.bounds[1]<=effect.bounds[0])return false;
        // Same double phase/smooth/pow order as the canonical CPU operation.
        // In particular amount follows smooth, and pow(0,0) retains value one.
        const double pulse=std::pow(std::max(0.0,cpu::smooth(effect.bounds[0],effect.bounds[1],
            std::sin(cpu::phase(effect.speed,time,effect.phase-.25))*.5+.5)*effect.amount),effect.power);
        for(int i=0;i<3;++i)gains[i]=effect.tintlow[i]+(effect.tinthigh[i]-effect.tintlow[i])*pulse;
        return true;
    }
    static bool exact_centers(int extent){
        for(int x=0;x<extent;++x)if(((x+.5)/extent)*extent-.5!=x)return false;
        return true;
    }
    static bool precise_grid(const std::array<double,3>& gains,int width,int height){
        bool huge=false;for(double gain:gains)huge|=gain>255;
        return !huge||(exact_centers(width)&&exact_centers(height));
    }
    static bool reject(std::string& error,const char* why){error=why;return false;}
    static bool ok(std::string& error){
        bool success=true;while(glGetError()!=GL_NO_ERROR)success=false;
        if(!success)error="Pulse OpenGL error";
        return success;
    }
    static GLuint shader(GLenum type,const char* source,std::string& error){
        GLuint value=glCreateShader(type);
        if(!value){reject(error,"Pulse shader creation failed");return 0;}
        glShaderSource(value,1,&source,nullptr);glCompileShader(value);
        GLint compiled=0;glGetShaderiv(value,GL_COMPILE_STATUS,&compiled);
        if(!compiled||!ok(error)){
            char log[1024]{};glGetShaderInfoLog(value,sizeof(log),nullptr,log);
            error=std::string("Pulse shader compile failed: ")+log;
            glDeleteShader(value);return 0;
        }
        return value;
    }
    static bool input(GLuint texture,int width,int height,std::string& error){
        if(!glIsTexture(texture))return reject(error,"Invalid pulse texture");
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
           w!=width||h!=height)return reject(error,"Invalid pulse texture layout");
        return true;
    }
    GLuint program_=0,vao_=0,sampler_=0,fbo_=0;
    GLint source_=-1,gains_=-1;
};
} // namespace liveshell_gpu_scene
