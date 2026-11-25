// Authored spin effect in a borrowed OpenGL 3.3 context. GPL-3.0.
#pragma once
#ifndef GL_GLEXT_PROTOTYPES
#define GL_GLEXT_PROTOTYPES 1
#endif
#include <GL/gl.h>
#include <GL/glext.h>
#include <algorithm>
#include <cmath>
#include <iterator>
#include <limits>
#include <list>
#include <memory>
#include <new>
#include <string>
#include "../../src/liveshell_layers.hpp"

namespace liveshell_gpu_scene {
// Borrowed OpenGL 3.3 context, one owner thread. Owns its draw resources and
// a bounded cache of coverage textures. Source/destination storage is borrowed.
// Caller owns distinct matching RGBA8 level-zero 2D textures (<=2048 each axis),
// base level zero and identity swizzle. Texture parameters remain unchanged.
// Approximate FLOAT pixel arithmetic; CPU-reduced temporal and axis trig.
// Successful execution is NOT a full double-domain accuracy guarantee. Callers
// must route precision extremes to CPU fallback. For a precise radial edge with
// ordinary sampling coordinates, the caller can prepare a coverage texture.
// Unrepresentable float arithmetic is rejected before drawing; ordinary-domain
// fidelity is measured by the standalone oracle, not universally guaranteed.
// Reset framebuffer/read-draw buffer, viewport, program, VAO, active texture,
// unit-0 and unit-1 texture/sampler, pixel unpack buffer and settings,
// polygon mode, color mask, blend/depth/stencil/cull/
// scissor/dither/sRGB/logic-op/rasterizer-discard state after use.
// Explicit cleanup needs the live context; after context loss abandon_context.
// Destructor performs no GL calls. No context ownership or readback.
class SpinPass {
public:
    SpinPass() = default;
    ~SpinPass() = default;
    SpinPass(const SpinPass&) = delete;
    SpinPass& operator=(const SpinPass&) = delete;
    SpinPass(SpinPass&&) = delete;
    SpinPass& operator=(SpinPass&&) = delete;

    bool initialize(std::string& error) {
        error.clear();
        if (program_) return true;
        GLint major = 0, minor = 0;
        glGetIntegerv(GL_MAJOR_VERSION, &major); glGetIntegerv(GL_MINOR_VERSION, &minor);
        if (!ok(error) || major < 3 || (major == 3 && minor < 3))
            return reject(error, "Spin requires a current OpenGL 3.3 context");
        const char* vertex = "#version 330 core\n"
            "void main(){vec2 p=vec2((gl_VertexID<<1)&2,gl_VertexID&2);"
            "gl_Position=vec4(p*2.0-1.0,0,1);}";
        const char* fragment = R"GLSL(#version 330 core
uniform sampler2D sourceImage;
uniform vec4 rotation; // temporal cos/sin, axis cos/sin
uniform vec4 shape; // center.xy, ratio, authored layer aspect
uniform vec2 radial; // masksize, feather
uniform bool useCoverage;
uniform sampler2D coverage;
out vec4 color;
ivec2 wrapTexel(ivec2 p,ivec2 n){
    return ivec2(p.x<0?p.x+n.x:(p.x>=n.x?p.x-n.x:p.x),
                 p.y<0?p.y+n.y:(p.y>=n.y?p.y-n.y:p.y));
}
vec4 repeatSample(vec2 uv){
    ivec2 n=textureSize(sourceImage,0);
    // Fractional reduction happens BEFORE integer casts. Wrap every neighbor.
    vec2 p=fract(uv)*vec2(n)-0.5,base=floor(p),f=p-base;ivec2 a=ivec2(base);
    vec4 result=texelFetch(sourceImage,wrapTexel(a,n),0)*((1.0-f.x)*(1.0-f.y));
    result+=texelFetch(sourceImage,wrapTexel(a+ivec2(1,0),n),0)*(f.x*(1.0-f.y));
    result+=texelFetch(sourceImage,wrapTexel(a+ivec2(0,1),n),0)*((1.0-f.x)*f.y);
    result+=texelFetch(sourceImage,wrapTexel(a+ivec2(1),n),0)*(f.x*f.y);
    return result;
}
void main(){
    vec2 uv=gl_FragCoord.xy/vec2(textureSize(sourceImage,0));
    float c=rotation.x,s=rotation.y,ca=rotation.z,sa=rotation.w;
    float dx=(uv.x-shape.x)*shape.w,dy=uv.y-shape.y;
    float ax=(dx*ca-dy*sa)*shape.z,ay=dx*sa+dy*ca;
    float rx=(ax*c-ay*s)/shape.z,ry=ax*s+ay*c;
    vec2 rotated=vec2((rx*ca+ry*sa)/shape.w+shape.x,-rx*sa+ry*ca+shape.y);
    float mask;
    if(useCoverage){
        mask=texelFetch(coverage,ivec2(gl_FragCoord.xy),0).r;
    }else{
        float maskX=ax*ca+ay*sa,maskY=-ax*sa+ay*ca;
        float low=radial.x-radial.y,high=radial.x+radial.y+0.00001;
        float t=clamp((length(vec2(maskX,maskY))-low)/(high-low),0.0,1.0);
        mask=1.0-t*t*(3.0-2.0*t);
    }
    vec4 original=texelFetch(sourceImage,ivec2(gl_FragCoord.xy),0);
    color=clamp(original+(repeatSample(rotated)-original)*mask,0.0,1.0);
}
)GLSL";
        GLuint vs = shader(GL_VERTEX_SHADER, vertex, error);
        GLuint fs = vs ? shader(GL_FRAGMENT_SHADER, fragment, error) : 0;
        if (vs && fs) {
            program_ = glCreateProgram();
            glAttachShader(program_, vs); glAttachShader(program_, fs); glLinkProgram(program_);
        }
        if (vs) glDeleteShader(vs);
        if (fs) glDeleteShader(fs);
        GLint linked = 0;
        if (program_) glGetProgramiv(program_, GL_LINK_STATUS, &linked);
        if (!linked || !ok(error)) {
            if (error.empty()) {
                char log[1024]{};
                if (program_) glGetProgramInfoLog(program_, sizeof(log), nullptr, log);
                error = std::string("Spin shader link failed: ") + log;
            }
            std::string ignored; cleanup(ignored); return false;
        }
        source_ = glGetUniformLocation(program_, "sourceImage");
        rotation_ = glGetUniformLocation(program_, "rotation");
        shape_ = glGetUniformLocation(program_, "shape");
        radial_ = glGetUniformLocation(program_, "radial");
        useCoverage_ = glGetUniformLocation(program_, "useCoverage");
        coverage_ = glGetUniformLocation(program_, "coverage");
        glGenVertexArrays(1, &vao_); glGenSamplers(1, &sampler_);
        glSamplerParameteri(sampler_, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glSamplerParameteri(sampler_, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glSamplerParameteri(sampler_, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glSamplerParameteri(sampler_, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glGenFramebuffers(1, &fbo_);
        if (!ok(error) || !vao_ || !sampler_ || !fbo_ || source_ < 0 || rotation_ < 0 ||
            shape_ < 0 || radial_ < 0 || useCoverage_ < 0 || coverage_ < 0) {
            if (error.empty()) error = "Spin resource initialization failed";
            std::string ignored; cleanup(ignored); return false;
        }
        return true;
    }

    // A layer can prepare multiple effects before drawing. Retain all of its
    // handles until the next layer so eviction cannot invalidate a queued draw.
    void begin_layer() {
        for (auto& entry : masks_) entry.pinned = false;
    }

    GLuint prepare_mask(int width,int height,const liveshell_layers::Effect& e,double aspect) {
        std::string error;
        if (width<1 || height<1 || width>2048 || height>2048 ||
            !parameters(e,aspect,0,error)) return 0;
        const MaskKey key{width,height,{aspect,e.center[0],e.center[1],e.ratio,e.axis,e.masksize,e.feather}};
        for (auto it=masks_.begin(); it!=masks_.end(); ++it) {
            if (!(it->key==key)) continue;
            it->pinned = true;
            masks_.splice(masks_.begin(),masks_,it);
            return masks_.front().texture;
        }
        while (key.bytes()>maskBudget-maskBytes_ || masks_.size()>=32) {
            auto it=std::find_if(masks_.rbegin(),masks_.rend(),[](const Mask& mask) { return !mask.pinned; });
            if (it==masks_.rend()) return 0;
            glDeleteTextures(1,&it->texture);
            maskBytes_-=it->key.bytes();
            masks_.erase(std::prev(it.base()));
        }

        const std::unique_ptr<float[]> pixels(new(std::nothrow) float[std::size_t(width)*height]);
        if (!pixels) return 0;
        const double ca=std::cos(e.axis),sa=std::sin(e.axis);
        for (int y=0; y<height; ++y) {
            const double dy=(y+.5)/height-e.center[1];
            for (int x=0; x<width; ++x) {
                const double dx=((x+.5)/width-e.center[0])*aspect;
                const double ax=(dx*ca-dy*sa)*e.ratio,ay=dx*sa+dy*ca;
                pixels[std::size_t(y)*width+x]=static_cast<float>(liveshell_layers::detail::spin_coverage(e,ax,ay,ca,sa));
            }
        }
        masks_.push_front({key,0,true});
        auto& entry=masks_.front();
        glGenTextures(1,&entry.texture);
        glActiveTexture(GL_TEXTURE1);
        glBindTexture(GL_TEXTURE_2D,entry.texture);
        glBindBuffer(GL_PIXEL_UNPACK_BUFFER,0);
        glPixelStorei(GL_UNPACK_ALIGNMENT,4);
        glPixelStorei(GL_UNPACK_ROW_LENGTH,0);
        glPixelStorei(GL_UNPACK_SKIP_PIXELS,0);
        glPixelStorei(GL_UNPACK_SKIP_ROWS,0);
        glPixelStorei(GL_UNPACK_SWAP_BYTES,GL_FALSE);
        glTexImage2D(GL_TEXTURE_2D,0,GL_R32F,width,height,0,GL_RED,GL_FLOAT,pixels.get());
        if (!ok(error) || !entry.texture) {
            glDeleteTextures(1,&entry.texture);
            masks_.pop_front();
            return 0;
        }
        maskBytes_+=key.bytes();
        return entry.texture;
    }

    bool render_to(GLuint source, int width, int height, const liveshell_layers::Effect& effect,
                   double aspect, double time, GLuint destination, std::string& error, GLuint coverage=0) {
        error.clear();
        if (!source || !destination || width<1 || height<1 || width>2048 || height>2048)
            return reject(error, "Invalid spin texture extent");
        if (source==destination) return reject(error, "Spin framebuffer feedback rejected");
        if (!parameters(effect,aspect,time,error) || !input(source,width,height,error) ||
            !input(destination,width,height,error)) return false;
        if (!initialize(error)) return false;
        glBindFramebuffer(GL_FRAMEBUFFER, fbo_);
        glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,destination,0);
        if (!ok(error) || glCheckFramebufferStatus(GL_FRAMEBUFFER)!=GL_FRAMEBUFFER_COMPLETE)
            return reject(error,"Spin destination framebuffer incomplete");
        return draw(source,width,height,effect,aspect,time,error,coverage);
    }

    bool cleanup(std::string& error) {
        error.clear();
        if (!program_ && !vao_ && !sampler_ && !fbo_ && masks_.empty()) return true;
        for (const auto& entry : masks_) glDeleteTextures(1,&entry.texture);
        if (fbo_) glDeleteFramebuffers(1, &fbo_);
        if (sampler_) glDeleteSamplers(1, &sampler_);
        if (vao_) glDeleteVertexArrays(1, &vao_);
        if (program_) glDeleteProgram(program_);
        abandon_context(); return ok(error);
    }
    void abandon_context() noexcept {
        program_ = vao_ = sampler_ = fbo_ = 0;
        source_ = rotation_ = shape_ = radial_ = useCoverage_ = coverage_ = -1;
        masks_.clear();
        maskBytes_ = 0;
    }
private:
    struct MaskKey {
        int width,height;
        std::array<double,7> shape;
        bool operator==(const MaskKey& rhs) const {
            return width==rhs.width && height==rhs.height && shape==rhs.shape;
        }
        std::size_t bytes() const { return std::size_t(width)*height*sizeof(float); }
    };
    struct Mask {
        MaskKey key;
        GLuint texture;
        bool pinned;
    };
    static constexpr std::size_t maskBudget=16*1024*1024;

    bool draw(GLuint source, int width, int height, const liveshell_layers::Effect& e, double aspect, double time,
              std::string& error, GLuint coverage) {
        glDrawBuffer(GL_COLOR_ATTACHMENT0); glReadBuffer(GL_COLOR_ATTACHMENT0);
        glViewport(0, 0, width, height);
        for (GLenum state : {GL_BLEND, GL_DEPTH_TEST, GL_STENCIL_TEST, GL_CULL_FACE,
                            GL_SCISSOR_TEST, GL_DITHER, GL_FRAMEBUFFER_SRGB,
                            GL_COLOR_LOGIC_OP, GL_RASTERIZER_DISCARD}) glDisable(state);
        glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
        glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
        glUseProgram(program_); glBindVertexArray(vao_);
        glActiveTexture(GL_TEXTURE1); glBindTexture(GL_TEXTURE_2D, coverage); glBindSampler(1, sampler_);
        glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, source); glBindSampler(0, sampler_);
        const double angle=liveshell_layers::detail::phase(e.speed,time,e.phase);
        glUniform1i(source_,0);
        glUniform1i(coverage_,1);
        glUniform1i(useCoverage_,coverage!=0);
        glUniform4f(rotation_,static_cast<float>(std::cos(angle)),static_cast<float>(std::sin(angle)),
                    static_cast<float>(std::cos(e.axis)),static_cast<float>(std::sin(e.axis)));
        glUniform4f(shape_,static_cast<float>(e.center[0]),static_cast<float>(e.center[1]),
                    static_cast<float>(e.ratio),static_cast<float>(aspect));
        glUniform2f(radial_,static_cast<float>(e.masksize),static_cast<float>(e.feather));
        if (!ok(error)) return false;
        glDrawArrays(GL_TRIANGLES, 0, 3);
        if (!ok(error)) return false;
        return true;
    }

    static bool reject(std::string& error, const char* text) { error = text; return false; }
    static bool ok(std::string& error) {
        bool success = true;
        while (glGetError() != GL_NO_ERROR) success = false;
        if (!success) error = "Spin OpenGL error";
        return success;
    }
    static GLuint shader(GLenum type, const char* source, std::string& error) {
        GLuint value = glCreateShader(type);
        if (!value) { reject(error, "Spin shader creation failed"); return 0; }
        glShaderSource(value, 1, &source, nullptr); glCompileShader(value);
        GLint compiled = 0; glGetShaderiv(value, GL_COMPILE_STATUS, &compiled);
        if (!compiled || !ok(error)) {
            char log[1024]{}; glGetShaderInfoLog(value, sizeof(log), nullptr, log);
            error = std::string("Spin shader compile failed: ") + log;
            glDeleteShader(value); return 0;
        }
        return value;
    }
    static bool parameters(const liveshell_layers::Effect& e,double aspect,double time,std::string& error) {
        using liveshell_layers::detail::finite;
        if (e.type!="spin" || !finite(e.speed) || !finite(e.phase) || !finite(e.center) ||
            !finite(e.ratio) || e.ratio<=1e-9 || !finite(e.masksize) || e.masksize<0 ||
            !finite(e.feather) || e.feather<0 || !finite(e.axis) || !finite(aspect) || aspect<=0 || !finite(time))
            return reject(error,"Invalid spin parameters, aspect or time");
        if (e.mask!=-1 || e.timeOffset!=-1 || e.flow!=-1 || !e.maskFrames.empty() ||
            !e.timeOffsetFrames.empty() || !e.flowFrames.empty() || e.maskAnimationRate!=1 ||
            e.timeOffsetAnimationRate!=1 || e.flowAnimationRate!=1 ||
            e.timeOffsetUvScale!=std::array<double,2>{1,1} || e.flowUvScale!=std::array<double,2>{1,1} ||
            e.maskUvScale!=std::array<double,2>{1,1}) return reject(error,"Spin texture maps are unsupported");
        // Finite-intermediate guard, separate from a caller's precision policy.
        const long double dx=(1+std::abs(e.center[0]))*static_cast<long double>(aspect),dy=1+std::abs(e.center[1]);
        const long double ax=(dx+dy)*e.ratio,ay=dx+dy,rx=(ax+ay)/e.ratio,ry=ax+ay;
        const long double bound=std::max((rx+ry)/aspect+std::abs(e.center[0]),rx+ry+std::abs(e.center[1]));
        const float low=static_cast<float>(e.masksize)-static_cast<float>(e.feather);
        const float high=static_cast<float>(e.masksize)+static_cast<float>(e.feather)+.00001f;
        if (static_cast<float>(aspect)<=0 || bound>std::sqrt(std::numeric_limits<float>::max())/8 || !(high>low))
            return reject(error,"Spin arithmetic is outside the representable float path");
        return true;
    }
    static bool input(GLuint texture, int width, int height, std::string& error) {
        if (!glIsTexture(texture)) return reject(error, "Invalid spin texture");
        glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, texture);
        GLint w = 0, h = 0, format = 0, base = 0, swizzle[4]{};
        glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_WIDTH, &w);
        glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_HEIGHT, &h);
        glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_INTERNAL_FORMAT, &format);
        glGetTexParameteriv(GL_TEXTURE_2D, GL_TEXTURE_BASE_LEVEL, &base);
        glGetTexParameteriv(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_RGBA, swizzle);
        if (!ok(error)) return false;
        if (w < 1 || h < 1 || w > 2048 || h > 2048 || format != GL_RGBA8 || base != 0 ||
            swizzle[0] != GL_RED || swizzle[1] != GL_GREEN ||
            swizzle[2] != GL_BLUE || swizzle[3] != GL_ALPHA ||
            (width && (w != width || h != height))) return reject(error, "Invalid spin texture layout");
        return true;
    }
    GLuint program_ = 0, vao_ = 0, sampler_ = 0, fbo_ = 0;
    GLint source_ = -1, rotation_ = -1, shape_ = -1, radial_ = -1, useCoverage_ = -1, coverage_ = -1;
    std::list<Mask> masks_;
    std::size_t maskBytes_ = 0;
};
} // namespace liveshell_gpu_scene
