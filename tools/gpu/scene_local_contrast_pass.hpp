// Four-pass layer-local contrast and quarter-size Blur in a borrowed GL context. GPL-3.0.
#pragma once
#include "frame_renderer.hpp"
#include "../../src/liveshell_local_contrast.hpp"
#include "../../src/liveshell_quarter_blur.hpp"

#include <array>

namespace liveshell_gpu_scene {

// Source and destination are distinct, matching, source-sized RGBA8 textures
// owned by EffectChain. This pass retains only two quarter-size RGBA8 textures.
class LocalContrastPass {
public:
    bool render_to(GLuint source, GLuint destination, int width, int height,
                   const liveshell_local_contrast::Parameters& parameters, std::string& error) {
        if (!liveshell_local_contrast::valid(parameters)) {
            error = "Invalid local contrast layout or parameters";
            return false;
        }
        return render(source,destination,width,height,parameters.scale,parameters.strength,nullptr,0,{1,1},error);
    }

    bool render_to(GLuint source, GLuint destination, int width, int height,
                   const liveshell_quarter_blur::Params& parameters, GLuint mask,
                   const std::array<double,2>& maskUvScale, std::string& error) {
        if (!liveshell_quarter_blur::valid(parameters) ||
            !liveshell_quarter_blur::valid_mask_coordinates(mask != 0,maskUvScale)) {
            error = "Invalid quarter-size Blur parameters or mask coordinates";
            return false;
        }
        return render(source,destination,width,height,parameters.scale,0,&parameters,mask,maskUvScale,error);
    }

    bool cleanup(std::string& error) {
        if (program_) glDeleteProgram(program_);
        if (vao_) glDeleteVertexArrays(1,&vao_);
        if (fbo_) glDeleteFramebuffers(1,&fbo_);
        if (sampler_) glDeleteSamplers(1,&sampler_);
        glDeleteTextures(2,scratch_);
        abandon_context();
        return okay(error);
    }

    void abandon_context() noexcept {
        program_ = vao_ = fbo_ = sampler_ = scratch_[0] = scratch_[1] = 0;
        width_ = height_ = 0;
        input_ = source_ = outputSize_ = stage_ = scale_ = strength_ = -1;
        mask_ = maskUvScale_ = hasMask_ = kernels_ = composite_ = blurColor_ = compositeAlpha_ = offset_ = preserveAlpha_ = -1;
    }

private:
    bool render(GLuint source, GLuint destination, int width, int height,
                const std::array<double,2>& scale, double strength, const liveshell_quarter_blur::Params* blur,
                GLuint mask, const std::array<double,2>& maskUvScale, std::string& error) {
        if (!source || !destination || destination == source || destination == mask ||
            width < 1 || height < 1 || width > 2048 || height > 2048) {
            error = "Invalid quarter-size filter layout";
            return false;
        }
        if (!initialize(error)) return false;
        const int qw = liveshell_quarter_blur::quarter(width), qh = liveshell_quarter_blur::quarter(height);
        if (!resize(qw,qh,error)) return false;

        for (GLenum state : {GL_BLEND,GL_DEPTH_TEST,GL_STENCIL_TEST,GL_CULL_FACE,GL_SCISSOR_TEST,
                GL_DITHER,GL_FRAMEBUFFER_SRGB,GL_COLOR_LOGIC_OP,GL_RASTERIZER_DISCARD,
                GL_SAMPLE_ALPHA_TO_COVERAGE,GL_SAMPLE_COVERAGE}) glDisable(state);
        glPolygonMode(GL_FRONT_AND_BACK,GL_FILL);
        glColorMask(GL_TRUE,GL_TRUE,GL_TRUE,GL_TRUE);
        glUseProgram(program_);
        glBindVertexArray(vao_);
        glBindFramebuffer(GL_FRAMEBUFFER,fbo_);
        glDrawBuffer(GL_COLOR_ATTACHMENT0);
        glReadBuffer(GL_COLOR_ATTACHMENT0);
        glUniform1i(input_,0);
        glUniform1i(source_,1);
        glUniform1i(mask_,2);
        glUniform2f(scale_,float(scale[0]),float(scale[1]));
        glUniform1f(strength_,float(strength));
        const auto kernels = blur ? blur->kernels : std::array<int,2>{13,13};
        glUniform2i(kernels_,kernels[0],kernels[1]);
        glUniform1i(composite_,blur ? blur->composite : -1);
        if (blur) {
            glUniform3f(blurColor_,float(blur->color[0]),float(blur->color[1]),float(blur->color[2]));
            glUniform1f(compositeAlpha_,float(blur->alpha));
            glUniform2f(offset_,float(blur->offset[0]),float(blur->offset[1]));
            glUniform1i(preserveAlpha_,!blur->blurAlpha);
            glUniform1i(hasMask_,mask != 0);
            glUniform2f(maskUvScale_,float(maskUvScale[0]),float(maskUvScale[1]));
        }
        glActiveTexture(GL_TEXTURE2);
        glBindTexture(GL_TEXTURE_2D,mask ? mask : source);
        glBindSampler(2,sampler_);
        glActiveTexture(GL_TEXTURE1);
        glBindTexture(GL_TEXTURE_2D,source);
        glBindSampler(1,sampler_);
        glActiveTexture(GL_TEXTURE0);
        glBindSampler(0,sampler_);
        const GLuint inputs[]{source,scratch_[0],scratch_[1],scratch_[0]};
        const GLuint outputs[]{scratch_[0],scratch_[1],scratch_[0],destination};
        for (int stage = 0; stage < 4; ++stage) {
            const int outW = stage == 3 ? width : qw, outH = stage == 3 ? height : qh;
            glBindTexture(GL_TEXTURE_2D,inputs[stage]);
            glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,outputs[stage],0);
            if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
                error = "Incomplete quarter-size filter framebuffer";
                return false;
            }
            glViewport(0,0,outW,outH);
            glUniform2i(outputSize_,outW,outH);
            glUniform1i(stage_,stage);
            glDrawArrays(GL_TRIANGLES,0,3);
        }
        return okay(error);
    }

    static constexpr const char* fragment() {
        return R"GLSL(#version 330 core

uniform sampler2D inputImage;
uniform sampler2D sourceImage;
uniform sampler2D maskImage;
uniform ivec2 outputSize;
uniform int stage;
uniform vec2 scale;
uniform float strength;
uniform ivec2 kernels;
uniform int composite;
uniform vec3 blurColor;
uniform float compositeAlpha;
uniform vec2 compositeOffset;
uniform bool preserveAlpha;
uniform bool hasMask;
uniform vec2 maskUvScale;
out vec4 color;

const float weights13[7] = float[7](.171834,.156756,.119007,.075189,.039533,.017298,.006299);
const float weights7[4] = float[4](.214607,.189879,.131514,.071303);
const float weights3[2] = float[2](.5,.25);

vec4 sampleLinear(sampler2D image, vec2 uv) {
    ivec2 size = textureSize(image,0);
    vec2 texel = clamp(uv,0.,1.) * vec2(size) - .5;
    ivec2 base = ivec2(floor(texel));
    vec2 fraction = fract(texel);
    ivec2 lower = clamp(base,ivec2(0),size-1);
    ivec2 upper = clamp(base+1,ivec2(0),size-1);
    vec4 top = mix(texelFetch(image,lower,0),texelFetch(image,ivec2(upper.x,lower.y),0),fraction.x);
    vec4 bottom = mix(texelFetch(image,ivec2(lower.x,upper.y),0),texelFetch(image,upper,0),fraction.x);
    return mix(top,bottom,fraction.y);
}

vec4 downsample(vec2 uv) {
    vec2 offset = 1. / vec2(textureSize(inputImage,0));
    vec4 weighted = vec4(0);
    float totalAlpha = 0.;
    for (int y=-1; y<=1; y+=2) {
        for (int x=-1; x<=1; x+=2) {
            vec4 pixel = sampleLinear(inputImage,uv + offset * vec2(x,y));
            weighted += pixel * pixel.a;
            totalAlpha += pixel.a;
        }
    }
    return vec4(weighted.rgb / max(.001,totalAlpha),weighted.a / 4.);
}

vec4 gaussian(vec2 uv, vec2 offset, int kernel) {
    int radius = kernel / 2;
    vec4 sum = vec4(0);
    for (int tap=-radius; tap<=radius; ++tap) {
        int index = abs(tap);
        float weight = kernel == 13 ? weights13[index] : kernel == 7 ? weights7[index] : weights3[index];
        sum += sampleLinear(inputImage,uv + float(tap) * offset) * weight;
    }
    return sum;
}

vec4 combineBlur(vec2 uv, vec4 original) {
    vec2 blurredUv = uv;
    if (composite != 0) blurredUv += compositeOffset / vec2(textureSize(inputImage,0));
    vec4 effect = sampleLinear(inputImage,blurredUv);
    float divisor = effect.a == 0. ? 1. : effect.a;
    effect.rgb = effect.rgb / divisor * blurColor;
    float opacity = clamp(compositeAlpha,0.,1.);
    if (composite == 1) {
        effect.rgb = mix(original.rgb,effect.rgb,effect.a * compositeAlpha);
        effect.a = max(effect.a * opacity,original.a);
    } else if (composite == 2) {
        effect.a *= opacity;
        effect = mix(effect,original,original.a);
    } else if (composite == 3) {
        effect.a *= opacity * (1. - original.a);
    }
    if (hasMask) effect = mix(original,effect,sampleLinear(maskImage,uv * maskUvScale).r);
    if (preserveAlpha) effect.a = original.a;
    return effect;
}

void main() {
    vec2 uv = gl_FragCoord.xy / vec2(outputSize);
    vec4 result;
    if (stage == 0) {
        result = downsample(uv);
    } else if (stage == 1 || stage == 2) {
        vec2 offset = stage == 1 ? vec2(scale.x,0) : vec2(0,scale.y);
        result = gaussian(uv,offset / vec2(outputSize),stage == 1 ? kernels.x : kernels.y);
    } else if (composite < 0) {
        vec4 source = texelFetch(sourceImage,ivec2(gl_FragCoord.xy),0);
        vec3 blurred = sampleLinear(inputImage,uv).rgb;
        result = vec4(source.rgb + (source.rgb - blurred) * strength,source.a);
    } else {
        result = combineBlur(uv,texelFetch(sourceImage,ivec2(gl_FragCoord.xy),0));
    }
    color = floor(clamp(result,0.,1.) * 255. + .5) / 255.;
})GLSL";
    }

    static bool okay(std::string& error) {
        bool good = true;
        while (glGetError() != GL_NO_ERROR) good = false;
        if (!good) error = "Quarter-size filter OpenGL error";
        return good;
    }

    static GLuint compile(GLenum kind, const char* code, std::string& error) {
        const GLuint shader = glCreateShader(kind);
        if (!shader) { error = "Could not create quarter-size filter shader"; return 0; }
        glShaderSource(shader,1,&code,nullptr);
        glCompileShader(shader);
        GLint compiled = 0;
        glGetShaderiv(shader,GL_COMPILE_STATUS,&compiled);
        if (compiled) return shader;
        char log[1024]{};
        glGetShaderInfoLog(shader,sizeof(log),nullptr,log);
        error = std::string("Quarter-size filter shader compile failed: ") + log;
        glDeleteShader(shader);
        return 0;
    }

    bool initialize(std::string& error) {
        if (program_) return true;
        constexpr const char* vertex = "#version 330 core\n"
            "void main(){vec2 p=vec2((gl_VertexID<<1)&2,gl_VertexID&2);"
            "gl_Position=vec4(p*2.0-1.0,0,1);}";
        const GLuint vs = compile(GL_VERTEX_SHADER,vertex,error);
        if (!vs) return false;
        const GLuint fs = compile(GL_FRAGMENT_SHADER,fragment(),error);
        if (fs) {
            program_ = glCreateProgram();
            if (program_) {
                glAttachShader(program_,vs);
                glAttachShader(program_,fs);
                glLinkProgram(program_);
            }
            glDeleteShader(fs);
        }
        glDeleteShader(vs);
        if (!fs) return false;
        GLint linked = 0;
        if (program_) glGetProgramiv(program_,GL_LINK_STATUS,&linked);
        if (linked) {
            input_ = glGetUniformLocation(program_,"inputImage");
            source_ = glGetUniformLocation(program_,"sourceImage");
            outputSize_ = glGetUniformLocation(program_,"outputSize");
            stage_ = glGetUniformLocation(program_,"stage");
            scale_ = glGetUniformLocation(program_,"scale");
            strength_ = glGetUniformLocation(program_,"strength");
            mask_ = glGetUniformLocation(program_,"maskImage");
            maskUvScale_ = glGetUniformLocation(program_,"maskUvScale");
            hasMask_ = glGetUniformLocation(program_,"hasMask");
            kernels_ = glGetUniformLocation(program_,"kernels");
            composite_ = glGetUniformLocation(program_,"composite");
            blurColor_ = glGetUniformLocation(program_,"blurColor");
            compositeAlpha_ = glGetUniformLocation(program_,"compositeAlpha");
            offset_ = glGetUniformLocation(program_,"compositeOffset");
            preserveAlpha_ = glGetUniformLocation(program_,"preserveAlpha");
            glGenVertexArrays(1,&vao_);
            glGenFramebuffers(1,&fbo_);
            glGenTextures(2,scratch_);
            glGenSamplers(1,&sampler_);
            if (sampler_) {
                glSamplerParameteri(sampler_,GL_TEXTURE_MIN_FILTER,GL_NEAREST);
                glSamplerParameteri(sampler_,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
            }
        }
        if (okay(error) && linked && vao_ && fbo_ && sampler_ && scratch_[0] && scratch_[1] &&
                input_ >= 0 && source_ >= 0 && outputSize_ >= 0 && stage_ >= 0 && scale_ >= 0 && strength_ >= 0 &&
                mask_ >= 0 && maskUvScale_ >= 0 && hasMask_ >= 0 && kernels_ >= 0 && composite_ >= 0 &&
                blurColor_ >= 0 && compositeAlpha_ >= 0 && offset_ >= 0 && preserveAlpha_ >= 0)
            return true;
        if (error.empty()) error = "Could not initialize quarter-size filter pass";
        std::string ignored;
        cleanup(ignored);
        return false;
    }

    bool resize(int width, int height, std::string& error) {
        if (width == width_ && height == height_) return true;
        width_ = height_ = 0;
        glActiveTexture(GL_TEXTURE0);
        glBindBuffer(GL_PIXEL_UNPACK_BUFFER,0);
        for (GLuint texture : scratch_) {
            glBindTexture(GL_TEXTURE_2D,texture);
            glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,width,height,0,GL_RGBA,GL_UNSIGNED_BYTE,nullptr);
        }
        if (!okay(error)) return false;
        width_ = width;
        height_ = height;
        return true;
    }

    GLuint program_ = 0, vao_ = 0, fbo_ = 0, sampler_ = 0, scratch_[2]{};
    GLint input_ = -1, source_ = -1, outputSize_ = -1, stage_ = -1, scale_ = -1, strength_ = -1;
    GLint mask_ = -1, maskUvScale_ = -1, hasMask_ = -1, kernels_ = -1, composite_ = -1;
    GLint blurColor_ = -1, compositeAlpha_ = -1, offset_ = -1, preserveAlpha_ = -1;
    int width_ = 0, height_ = 0;
};

} // namespace liveshell_gpu_scene
