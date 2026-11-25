// Source-texture-space Gradient Color. GPL-3.0.
#pragma once
#include "frame_renderer.hpp"
#include "../../src/liveshell_gradient_color.hpp"
#include <array>
#include <string>

namespace liveshell_gpu_scene {
class GradientColorPass {
public:
    GradientColorPass() = default;
    GradientColorPass(const GradientColorPass&) = delete;
    GradientColorPass& operator=(const GradientColorPass&) = delete;

    bool render_to(GLuint source,GLuint destination,GLuint mask,int width,int height,
                   const liveshell_gradient_color::Params& p,double seconds,std::string& error) {
        error.clear();
        if (!source || !destination || source==destination || mask==destination ||
            width<1 || width>2048 || height<1 || height>2048 ||
            !liveshell_gradient_color::valid(p) || !std::isfinite(seconds) || std::abs(seconds)>1e9) {
            error="Invalid GPU Gradient Color layout or parameters";return false;
        }
        if (!initialize(error)) return false;
        glBindFramebuffer(GL_FRAMEBUFFER,fbo_);
        glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,destination,0);
        glDrawBuffer(GL_COLOR_ATTACHMENT0);
        if (glCheckFramebufferStatus(GL_FRAMEBUFFER)!=GL_FRAMEBUFFER_COMPLETE) {
            error="Incomplete Gradient Color framebuffer";return false;
        }
        for (const GLenum capability : {GL_BLEND,GL_DEPTH_TEST,GL_STENCIL_TEST,GL_CULL_FACE,
                GL_SCISSOR_TEST,GL_DITHER,GL_FRAMEBUFFER_SRGB,GL_COLOR_LOGIC_OP,
                GL_RASTERIZER_DISCARD,GL_SAMPLE_ALPHA_TO_COVERAGE,GL_SAMPLE_COVERAGE})
            glDisable(capability);
        glPolygonMode(GL_FRONT_AND_BACK,GL_FILL);glColorMask(GL_TRUE,GL_TRUE,GL_TRUE,GL_TRUE);
        glViewport(0,0,width,height);glUseProgram(program_);glBindVertexArray(vao_);
        glActiveTexture(GL_TEXTURE0);glBindTexture(GL_TEXTURE_2D,source);glBindSampler(0,sampler_);
        glActiveTexture(GL_TEXTURE1);glBindTexture(GL_TEXTURE_2D,mask);glBindSampler(1,sampler_);
        const auto t=liveshell_gradient_color::clock(p,seconds);
        glUniform1i(uniforms_[0],0);glUniform1i(uniforms_[1],1);
        glUniform1i(uniforms_[2],mask!=0);glUniform1i(uniforms_[3],p.axis);
        glUniform4f(uniforms_[4],GLfloat(p.amount),GLfloat(p.opacity),GLfloat(t.oscillation),GLfloat(t.hueOffset));
        glUniform3f(uniforms_[5],GLfloat(p.color1[0]),GLfloat(p.color1[1]),GLfloat(p.color1[2]));
        glUniform3f(uniforms_[6],GLfloat(p.color2[0]),GLfloat(p.color2[1]),GLfloat(p.color2[2]));
        glUniform1i(uniforms_[7],p.blendMode);
        glDrawArrays(GL_TRIANGLES,0,3);
        return okay(error);
    }

    bool cleanup(std::string& error) {
        if (fbo_) glDeleteFramebuffers(1,&fbo_);
        if (program_) glDeleteProgram(program_);
        if (vao_) glDeleteVertexArrays(1,&vao_);
        if (sampler_) glDeleteSamplers(1,&sampler_);
        abandon_context();return okay(error);
    }
    void abandon_context() noexcept { fbo_=program_=vao_=sampler_=0;uniforms_.fill(-1); }

private:
    static bool okay(std::string& error) {
        bool good=true;
        while(glGetError()!=GL_NO_ERROR) good=false;
        if(!good&&error.empty())error="Gradient Color OpenGL error";
        return good;
    }
    static GLuint compile(GLenum kind,const char* text,std::string& error) {
        const GLuint shader=glCreateShader(kind);
        if (!shader) {error="Could not create Gradient Color shader";return 0;}
        glShaderSource(shader,1,&text,nullptr);glCompileShader(shader);
        GLint compiled=0;glGetShaderiv(shader,GL_COMPILE_STATUS,&compiled);
        if (compiled) return shader;
        GLchar log[1024]{};glGetShaderInfoLog(shader,sizeof log,nullptr,log);
        error=std::string("Gradient Color shader: ")+log;
        glDeleteShader(shader);return 0;
    }
    bool initialize(std::string& error) {
        if (program_) return true;
        constexpr const char* vertex="#version 330 core\n"
            "void main(){vec2 p=vec2((gl_VertexID<<1)&2,gl_VertexID&2);gl_Position=vec4(p*2.-1.,0.,1.);}";
        constexpr const char* fragment=R"GLSL(#version 330 core
uniform sampler2D sourceImage,maskImage;
uniform bool masked;
uniform int axis,blendMode;
uniform vec4 controls;
uniform vec3 color1,color2;
out vec4 color;
vec3 rotateHue(vec3 rgb,float offset) {
    float r=rgb.r,g=rgb.g,b=rgb.b;
    float maximum=max(max(r,g),b);
    float chroma=maximum-min(min(r,g),b);
    float divisor=6.*chroma+1e-10;
    float hue;
    if(r>=g&&r>=b)hue=g>=b?(g-b)/divisor:1.-(b-g)/divisor;
    else if(g>=b)hue=1./3.+(b-r)/divisor;
    else hue=2./3.+(r-g)/divisor;
    float saturation=maximum==-1e-10?0.:chroma/(maximum+1e-10);
    vec3 wave=clamp(abs(fract(fract(hue+offset)+vec3(0,2./3.,1./3.))*6.-3.)-1.,0.,1.);
    return maximum*mix(vec3(1),wave,saturation);
}
vec3 blendColor(vec3 base,vec3 gradient) {
    float high=max(max(gradient.r,gradient.g),gradient.b);
    float low=min(min(gradient.r,gradient.g),gradient.b);
    float chroma=high-low;
    float sum=high+low;
    float divisor=sum<1.?sum:2.-high-low;
    float light=(max(max(base.r,base.g),base.b)+min(min(base.r,base.g),base.b))*.5;
    if(chroma==0.||divisor==0.)return vec3(light);
    float hue;
    if(gradient.r==high)hue=(gradient.g-gradient.b)/(6.*chroma);
    else if(gradient.g==high)hue=1./3.+(gradient.b-gradient.r)/(6.*chroma);
    else hue=2./3.+(gradient.r-gradient.g)/(6.*chroma);
    float saturation=chroma/divisor;
    float top=light<.5?light*(1.+saturation):light+saturation-light*saturation;
    float bottom=2.*light-top;
    vec3 wave=clamp(2.-abs(fract(hue+vec3(1./3.,0.,-1./3.))*6.-2.),0.,1.);
    return bottom+(top-bottom)*wave;
}
void main() {
    vec4 source=texelFetch(sourceImage,ivec2(gl_FragCoord.xy),0);
    vec2 uv=gl_FragCoord.xy/vec2(textureSize(sourceImage,0));
    float v=axis==1?uv.y:uv.x;
    vec3 gradient=rotateHue(mix(color1,color2,pow(v,controls.x)+controls.z),controls.w);
    float coverage=masked?texture(maskImage,uv).r:1.;
    vec3 base=mix(gradient,source.rgb,source.a);
    float weight=controls.y*coverage;
    vec3 result=blendMode==31?base+gradient*weight:
        mix(base,blendMode==28?blendColor(base,gradient):gradient,weight);
    color=vec4(result,source.a);
}
)GLSL";
        const GLuint vs=compile(GL_VERTEX_SHADER,vertex,error);
        const GLuint fs=vs?compile(GL_FRAGMENT_SHADER,fragment,error):0;
        if (fs) {
            program_=glCreateProgram();
            if (program_) {glAttachShader(program_,vs);glAttachShader(program_,fs);glLinkProgram(program_);}
        }
        if (vs) glDeleteShader(vs);
        if (fs) glDeleteShader(fs);
        GLint linked=0;
        if (program_) glGetProgramiv(program_,GL_LINK_STATUS,&linked);
        if (linked) {
            constexpr std::array<const char*,8> names{"sourceImage","maskImage","masked","axis","controls","color1","color2","blendMode"};
            for (std::size_t i=0;i<names.size();++i) uniforms_[i]=glGetUniformLocation(program_,names[i]);
            glGenFramebuffers(1,&fbo_);glGenVertexArrays(1,&vao_);glGenSamplers(1,&sampler_);
            if (sampler_) {
                glSamplerParameteri(sampler_,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
                glSamplerParameteri(sampler_,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
                glSamplerParameteri(sampler_,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
                glSamplerParameteri(sampler_,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
            }
            if (fbo_&&vao_&&sampler_&&std::all_of(uniforms_.begin(),uniforms_.end(),[](GLint value){return value>=0;})&&okay(error))
                return true;
        }
        if (error.empty()) error="Could not initialize GPU Gradient Color pass";
        std::string ignored;cleanup(ignored);return false;
    }
    GLuint fbo_=0,program_=0,vao_=0,sampler_=0;
    std::array<GLint,8> uniforms_{};
};
} // namespace liveshell_gpu_scene
