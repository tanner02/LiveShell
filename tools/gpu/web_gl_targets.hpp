// WebGL2 texture uploads, renderbuffers and framebuffer objects. GPL-3.0.
#pragma once
#include "frame_renderer.hpp"
#include "web_gl_fragment_outputs.hpp"
#include "../../src/liveshell_web_canvas_backend.hpp"
#include <cmath>
#include <cstring>
#include <limits>
#include <new>
#include <optional>
#include <unordered_map>
#include <vector>

namespace liveshell_web {
// Renderer-owned texture allocation and zeroing take CPU data even if the
// authored context currently interprets upload pointers as buffer offsets.
class ScopedUnpackBuffer {
    GLint previous_=0;
public:
    ScopedUnpackBuffer() {
        glGetIntegerv(GL_PIXEL_UNPACK_BUFFER_BINDING,&previous_);
        if(previous_)glBindBuffer(GL_PIXEL_UNPACK_BUFFER,0);
    }
    ~ScopedUnpackBuffer() {
        if(previous_)glBindBuffer(GL_PIXEL_UNPACK_BUFFER,GLuint(previous_));
    }
    ScopedUnpackBuffer(const ScopedUnpackBuffer&)=delete;
    ScopedUnpackBuffer& operator=(const ScopedUnpackBuffer&)=delete;
};

// Clear newly allocated depth/stencil storage without changing authored masks.
inline void initializeDepthStencilStorage(bool depth,bool stencil) {
    GLboolean depthMask=GL_FALSE;
    GLint frontMask=0,backMask=0;
    if(depth){glGetBooleanv(GL_DEPTH_WRITEMASK,&depthMask);glDepthMask(GL_TRUE);}
    if(stencil){
        glGetIntegerv(GL_STENCIL_WRITEMASK,&frontMask);
        glGetIntegerv(GL_STENCIL_BACK_WRITEMASK,&backMask);
        glStencilMask(~GLuint(0));
    }
    constexpr GLfloat one=1.0f;
    constexpr GLint zero=0;
    if(depth&&stencil)glClearBufferfi(GL_DEPTH_STENCIL,0,one,zero);
    else if(depth)glClearBufferfv(GL_DEPTH,0,&one);
    else if(stencil)glClearBufferiv(GL_STENCIL,0,&zero);
    if(depth)glDepthMask(depthMask);
    if(stencil){
        glStencilMaskSeparate(GL_FRONT,GLuint(frontMask));
        glStencilMaskSeparate(GL_BACK,GLuint(backMask));
    }
}

class WebGLTargets {
    using Id = std::uint32_t;
    using Canvas = liveshell_canvas::Canvas;
    static constexpr std::size_t objectLimit=128, textureBudget=64u<<20;
    static constexpr std::size_t unitCount=32, attachmentLimit=16;
    static constexpr int textureAxisLimit=4096, mipLevelCount=13, sampleLimit=8;
    static constexpr GLenum incompleteDimensionsWebGL=0x8cd9;
    static constexpr GLenum unpackFlipYWebGL=0x9240,unpackPremultiplyWebGL=0x9241;
    static constexpr GLenum unpackColorspaceWebGL=0x9243,browserDefaultWebGL=0x9244;
    static constexpr const char* floatExtension="EXT_color_buffer_float";
    static constexpr const char* legacyFloatColorExtension="WEBGL_color_buffer_float";
    static constexpr const char* legacyFloatTextureExtension="OES_texture_float";
    static constexpr const char* floatLinearExtension="OES_texture_float_linear";
    static constexpr const char* halfFloatColorExtension="EXT_color_buffer_half_float";
    static constexpr const char* legacyHalfFloatTextureExtension="OES_texture_half_float";
    static constexpr const char* legacyHalfFloatLinearExtension="OES_texture_half_float_linear";
    static constexpr GLenum halfFloatOES=0x8d61;
    static constexpr const char* anisotropyExtension="EXT_texture_filter_anisotropic";
    static constexpr const char* drawBuffersExtension="WEBGL_draw_buffers";
    static constexpr const char* depthTextureExtension="WEBGL_depth_texture";
    static constexpr const char* s3tcExtension="WEBGL_compressed_texture_s3tc";
    static constexpr const char* s3tcSrgbExtension="WEBGL_compressed_texture_s3tc_srgb";
    static constexpr const char* rgtcExtension="EXT_texture_compression_rgtc";
    static constexpr const char* bptcExtension="EXT_texture_compression_bptc";
    static constexpr GLenum textureAnisotropy=0x84fe,maxTextureAnisotropy=0x84ff;

    struct Format {
        GLenum internal, external;
        unsigned channels, storageBytes;
        bool floating;
        GLenum uploadType;
        unsigned blockBytes;
    };
    inline static constexpr Format formats[]={
        {GL_R8,GL_RED,1,1,false,GL_UNSIGNED_BYTE,0}, {GL_RG8,GL_RG,2,2,false,GL_UNSIGNED_BYTE,0},
        {GL_RGB8,GL_RGB,3,4,false,GL_UNSIGNED_BYTE,0}, {GL_RGBA8,GL_RGBA,4,4,false,GL_UNSIGNED_BYTE,0},
        {GL_R8_SNORM,GL_RED,1,1,false,GL_BYTE,0}, {GL_RG8_SNORM,GL_RG,2,2,false,GL_BYTE,0},
        {GL_RGB8_SNORM,GL_RGB,3,4,false,GL_BYTE,0}, {GL_RGBA8_SNORM,GL_RGBA,4,4,false,GL_BYTE,0},
        {GL_RGB565,GL_RGB,3,2,false,GL_UNSIGNED_SHORT_5_6_5,0},
        {GL_RGBA4,GL_RGBA,4,2,false,GL_UNSIGNED_SHORT_4_4_4_4,0},
        {GL_RGB5_A1,GL_RGBA,4,2,false,GL_UNSIGNED_SHORT_5_5_5_1,0},
        {GL_RGB10_A2,GL_RGBA,4,4,false,GL_UNSIGNED_INT_2_10_10_10_REV,0},
        {GL_RGB10_A2UI,GL_RGBA_INTEGER,4,4,false,GL_UNSIGNED_INT_2_10_10_10_REV,0},
        {GL_SRGB8,GL_RGB,3,4,false,GL_UNSIGNED_BYTE,0}, {GL_SRGB8_ALPHA8,GL_RGBA,4,4,false,GL_UNSIGNED_BYTE,0},
        {GL_R16F,GL_RED,1,2,true,GL_HALF_FLOAT,0}, {GL_RG16F,GL_RG,2,4,true,GL_HALF_FLOAT,0},
        {GL_RGB16F,GL_RGB,3,8,true,GL_HALF_FLOAT,0},
        {GL_RGBA16F,GL_RGBA,4,8,true,GL_HALF_FLOAT,0},
        {GL_R32F,GL_RED,1,4,true,GL_FLOAT,0}, {GL_RG32F,GL_RG,2,8,true,GL_FLOAT,0},
        {GL_RGBA32F,GL_RGBA,4,16,true,GL_FLOAT,0},
        {GL_RGB32F,GL_RGB,3,16,true,GL_FLOAT,0},
        {GL_R11F_G11F_B10F,GL_RGB,3,4,true,GL_UNSIGNED_INT_10F_11F_11F_REV,0},
        {GL_RGB9_E5,GL_RGB,3,4,true,GL_UNSIGNED_INT_5_9_9_9_REV,0},
        {GL_R8I,GL_RED_INTEGER,1,1,false,GL_BYTE,0},
        {GL_RG8I,GL_RG_INTEGER,2,2,false,GL_BYTE,0},
        {GL_RGB8I,GL_RGB_INTEGER,3,4,false,GL_BYTE,0},
        {GL_RGBA8I,GL_RGBA_INTEGER,4,4,false,GL_BYTE,0},
        {GL_R8UI,GL_RED_INTEGER,1,1,false,GL_UNSIGNED_BYTE,0},
        {GL_RG8UI,GL_RG_INTEGER,2,2,false,GL_UNSIGNED_BYTE,0},
        {GL_RGB8UI,GL_RGB_INTEGER,3,4,false,GL_UNSIGNED_BYTE,0},
        {GL_RGBA8UI,GL_RGBA_INTEGER,4,4,false,GL_UNSIGNED_BYTE,0},
        {GL_R16I,GL_RED_INTEGER,1,2,false,GL_SHORT,0},
        {GL_RG16I,GL_RG_INTEGER,2,4,false,GL_SHORT,0},
        {GL_RGB16I,GL_RGB_INTEGER,3,8,false,GL_SHORT,0},
        {GL_RGBA16I,GL_RGBA_INTEGER,4,8,false,GL_SHORT,0},
        {GL_R16UI,GL_RED_INTEGER,1,2,false,GL_UNSIGNED_SHORT,0},
        {GL_RG16UI,GL_RG_INTEGER,2,4,false,GL_UNSIGNED_SHORT,0},
        {GL_RGB16UI,GL_RGB_INTEGER,3,8,false,GL_UNSIGNED_SHORT,0},
        {GL_RGBA16UI,GL_RGBA_INTEGER,4,8,false,GL_UNSIGNED_SHORT,0},
        {GL_R32I,GL_RED_INTEGER,1,4,false,GL_INT,0},
        {GL_RG32I,GL_RG_INTEGER,2,8,false,GL_INT,0},
        {GL_RGB32I,GL_RGB_INTEGER,3,16,false,GL_INT,0},
        {GL_RGBA32I,GL_RGBA_INTEGER,4,16,false,GL_INT,0},
        {GL_R32UI,GL_RED_INTEGER,1,4,false,GL_UNSIGNED_INT,0},
        {GL_RG32UI,GL_RG_INTEGER,2,8,false,GL_UNSIGNED_INT,0},
        {GL_RGB32UI,GL_RGB_INTEGER,3,16,false,GL_UNSIGNED_INT,0},
        {GL_RGBA32UI,GL_RGBA_INTEGER,4,16,false,GL_UNSIGNED_INT,0},
        {GL_DEPTH_COMPONENT16,GL_DEPTH_COMPONENT,1,4,false,GL_UNSIGNED_SHORT,0},
        {GL_DEPTH_COMPONENT24,GL_DEPTH_COMPONENT,1,4,false,GL_UNSIGNED_INT,0},
        {GL_DEPTH_COMPONENT32F,GL_DEPTH_COMPONENT,1,4,false,GL_FLOAT,0},
        {GL_DEPTH24_STENCIL8,GL_DEPTH_STENCIL,1,4,false,GL_UNSIGNED_INT_24_8,0},
        {GL_DEPTH32F_STENCIL8,GL_DEPTH_STENCIL,1,8,false,GL_FLOAT_32_UNSIGNED_INT_24_8_REV,0},
    };
    // Keep logical upload formats distinct per mip while storing expanded RGBA texels.
    inline static constexpr Format legacyMaskFormats[]={
        {GL_RGBA8,GL_ALPHA,1,4,false,GL_UNSIGNED_BYTE,0},
        {GL_RGBA8,GL_LUMINANCE,1,4,false,GL_UNSIGNED_BYTE,0},
        {GL_RGBA8,GL_LUMINANCE_ALPHA,2,4,false,GL_UNSIGNED_BYTE,0},
    };
    inline static constexpr Format legacyFloatFormats[]={
        {GL_RGBA32F,GL_ALPHA,1,16,true,GL_FLOAT,0},
        {GL_RGBA32F,GL_LUMINANCE,1,16,true,GL_FLOAT,0},
        {GL_RGBA32F,GL_LUMINANCE_ALPHA,2,16,true,GL_FLOAT,0},
        {GL_RGB32F,GL_RGB,3,16,true,GL_FLOAT,0},
        {GL_RGBA32F,GL_RGBA,4,16,true,GL_FLOAT,0},
    };
    inline static constexpr Format legacyHalfFloatFormats[]={
        {GL_RGBA16F,GL_ALPHA,1,8,true,GL_HALF_FLOAT,0},
        {GL_RGBA16F,GL_LUMINANCE,1,8,true,GL_HALF_FLOAT,0},
        {GL_RGBA16F,GL_LUMINANCE_ALPHA,2,8,true,GL_HALF_FLOAT,0},
        {GL_RGB16F,GL_RGB,3,6,true,GL_HALF_FLOAT,0},
        {GL_RGBA16F,GL_RGBA,4,8,true,GL_HALF_FLOAT,0},
    };
    inline static constexpr std::array<Format,4> s3tcFormats{{
        {GL_COMPRESSED_RGB_S3TC_DXT1_EXT,GL_RGB,3,0,false,GL_NONE,8},
        {GL_COMPRESSED_RGBA_S3TC_DXT1_EXT,GL_RGBA,4,0,false,GL_NONE,8},
        {GL_COMPRESSED_RGBA_S3TC_DXT3_EXT,GL_RGBA,4,0,false,GL_NONE,16},
        {GL_COMPRESSED_RGBA_S3TC_DXT5_EXT,GL_RGBA,4,0,false,GL_NONE,16},
    }};
    inline static constexpr std::array<Format,4> s3tcSrgbFormats{{
        {GL_COMPRESSED_SRGB_S3TC_DXT1_EXT,GL_RGB,3,0,false,GL_NONE,8},
        {GL_COMPRESSED_SRGB_ALPHA_S3TC_DXT1_EXT,GL_RGBA,4,0,false,GL_NONE,8},
        {GL_COMPRESSED_SRGB_ALPHA_S3TC_DXT3_EXT,GL_RGBA,4,0,false,GL_NONE,16},
        {GL_COMPRESSED_SRGB_ALPHA_S3TC_DXT5_EXT,GL_RGBA,4,0,false,GL_NONE,16},
    }};
    inline static constexpr std::array<Format,4> rgtcFormats{{
        {GL_COMPRESSED_RED_RGTC1,GL_RED,1,0,false,GL_NONE,8},
        {GL_COMPRESSED_SIGNED_RED_RGTC1,GL_RED,1,0,false,GL_NONE,8},
        {GL_COMPRESSED_RG_RGTC2,GL_RG,2,0,false,GL_NONE,16},
        {GL_COMPRESSED_SIGNED_RG_RGTC2,GL_RG,2,0,false,GL_NONE,16},
    }};
    inline static constexpr std::array<Format,4> bptcFormats{{
        {GL_COMPRESSED_RGBA_BPTC_UNORM,GL_RGBA,4,0,false,GL_NONE,16},
        {GL_COMPRESSED_SRGB_ALPHA_BPTC_UNORM,GL_RGBA,4,0,false,GL_NONE,16},
        {GL_COMPRESSED_RGB_BPTC_SIGNED_FLOAT,GL_RGB,3,0,false,GL_NONE,16},
        {GL_COMPRESSED_RGB_BPTC_UNSIGNED_FLOAT,GL_RGB,3,0,false,GL_NONE,16},
    }};
    static std::size_t compressedBytes(int width,int height,unsigned blockBytes) {
        return std::size_t((width+3)/4)*((height+3)/4)*blockBytes;
    }
    struct Image {
        int width=0,height=0;
        const Format* format=nullptr;
        std::size_t bytes() const {
            if(!format)return 0;
            return format->blockBytes?compressedBytes(width,height,format->blockBytes):
                std::size_t(width)*height*format->storageBytes;
        }
    };
    struct Texture {
        GLuint name;
        std::array<Image,mipLevelCount> levels{};
        GLint baseLevel=0,maxLevel=1000;
        int immutableLevels=0;
        std::size_t bytes=0;
        GLenum compareMode=GL_NONE;
        GLenum minFilter=GL_NEAREST_MIPMAP_LINEAR,magFilter=GL_LINEAR;
        GLenum wrapS=GL_REPEAT,wrapT=GL_REPEAT;
        int effectiveBase() const {return immutableLevels?std::min(baseLevel,immutableLevels-1):baseLevel;}
        int effectiveMax() const {
            return immutableLevels?std::clamp(maxLevel,effectiveBase(),immutableLevels-1):maxLevel;
        }
    };
    struct Attachment {
        Id texture=0;
        unsigned level=0;
        Id renderbuffer=0;
        bool present() const {return texture||renderbuffer;}
        bool operator==(const Attachment& other) const {
            return texture==other.texture&&level==other.level&&renderbuffer==other.renderbuffer;
        }
        bool operator!=(const Attachment& other) const {return !(*this==other);}
    };
    struct Renderbuffer {
        GLuint name;
        Image image{};
        std::size_t bytes=0;
        GLenum internal=GL_RGBA4;
        int samples=0;
        bool initialized=false;
    };
    struct RenderbufferFormat {
        const Format* color=nullptr;
        GLenum point=GL_COLOR_ATTACHMENT0;
        unsigned storageBytes=0;
    };
    struct ReadColor {
        Image image;
        Attachment attachment;
    };
    struct Framebuffer {
        GLuint name;
        std::array<Attachment,attachmentLimit> colors{};
        std::array<GLenum,attachmentLimit> drawBuffers{GL_COLOR_ATTACHMENT0};
        GLenum readBuffer=GL_COLOR_ATTACHMENT0;
        Attachment depth{},stencil{},legacyDepthStencil{};
        const Attachment& depthImage() const {return legacyDepthStencil.present()?legacyDepthStencil:depth;}
        const Attachment& stencilImage() const {return legacyDepthStencil.present()?legacyDepthStencil:stencil;}
    };

public:
    struct Sampler { GLint location; GLenum type; };

    void reset() { *this=WebGLTargets{}; }
    void setLegacyWebGL(bool legacy) { legacyWebGL_=legacy; }
    int legacyDrawBufferLimit() { return legacyDrawBuffers_?maxAttachments():1; }

    // An EGL share group outlives its child context. Delete the child's
    // remaining names explicitly while that child is current.
    void destroyShared(bool childCurrent) noexcept {
        if(childCurrent)
            for(const auto& pair:framebuffers_)glDeleteFramebuffers(1,&pair.second.name);
        for(const auto& pair:textures_)glDeleteTextures(1,&pair.second.name);
        for(const auto& pair:renderbuffers_)glDeleteRenderbuffers(1,&pair.second.name);
        for(const auto& pair:samplerObjects_)glDeleteSamplers(1,&pair.second);
    }

    static bool handles(std::string_view op) {
        return op=="getExtension"||op=="getSupportedExtensions"||op=="pixelStorei"||
            op=="texParameteri"||op=="texParameterf"||op=="getTexParameter"||op=="texStorage2D"||
            uploadCommand(op)||op=="copyTexImage2D"||op=="copyTexSubImage2D"||op=="generateMipmap"||
            op=="drawBuffers"||op=="readBuffer"||op=="readPixels"||
            op.find("Texture")!=std::string_view::npos||op.find("Framebuffer")!=std::string_view::npos||
            renderbufferCommand(op)||
            samplerCommand(op);
    }
    static bool uploadCommand(std::string_view op) {
        return compressedUploadCommand(op)||op=="texImage2D"||op=="texSubImage2D"||
            op=="texImage2DSource"||op=="texSubImage2DSource";
    }

    JSValue compressedTextureFormats(JSContext* ctx) const {
        std::array<std::uint32_t,s3tcFormats.size()+s3tcSrgbFormats.size()+rgtcFormats.size()+bptcFormats.size()> values{};
        std::size_t count=0;
        if(s3tcEnabled_)for(const auto& format:s3tcFormats)values[count++]=format.internal;
        if(s3tcSrgbEnabled_)for(const auto& format:s3tcSrgbFormats)values[count++]=format.internal;
        if(rgtcEnabled_)for(const auto& format:rgtcFormats)values[count++]=format.internal;
        if(bptcEnabled_)for(const auto& format:bptcFormats)values[count++]=format.internal;
        auto buffer=JS_NewArrayBufferCopy(ctx,reinterpret_cast<const std::uint8_t*>(values.data()),
            count*sizeof(values[0]));
        if(JS_IsException(buffer))return buffer;
        JSValue arguments[]{buffer,JS_NewInt32(ctx,0),JS_NewUint32(ctx,std::uint32_t(count))};
        const auto result=JS_NewTypedArray(ctx,3,arguments,JS_TYPED_ARRAY_UINT32);
        JS_FreeValue(ctx,buffer);
        return result;
    }

    static int maxTextureSize() {
        GLint size=0;glGetIntegerv(GL_MAX_TEXTURE_SIZE,&size);
        return std::clamp(size,1,textureAxisLimit);
    }
    static int maxRenderbufferSize() {
        GLint size=0;glGetIntegerv(GL_MAX_RENDERBUFFER_SIZE,&size);
        return std::min(size,liveshell_canvas::Canvas::standardAxisLimit);
    }

    bool writesDefaultColor() const { return draw_==0 && defaultDraw_==GL_BACK; }
    GLenum defaultDrawBuffer() const { return screenBuffer(defaultDraw_); }
    GLenum defaultReadBuffer() const { return screenBuffer(defaultRead_); }
    void setDefaultSize(int width,int height,bool alpha) {
        screen_={width,height,textureFormat(alpha?GL_RGBA8:GL_RGB8)};
    }
    bool drawComplete() const { return !draw_||status(GL_DRAW_FRAMEBUFFER,draw_)==GL_FRAMEBUFFER_COMPLETE; }
    bool drawHasStencil(bool defaultStencil) const {return draw_?framebuffers_.at(draw_).stencilImage().present():defaultStencil;}
    bool legacyFloatColorEnabled() const {return legacyWebGL_&&floatEnabled_;}
    bool legacyFloatingColorEnabled() const {return legacyWebGL_&&(floatEnabled_||halfFloatColorEnabled_);}

    class ScopedFloatSampling {
    public:
        explicit ScopedFloatSampling(const WebGLTargets& targets):targets_(targets) {
            if(targets_.legacyWebGL_?(!targets_.legacyFloatTexture_&&!targets_.legacyHalfFloatTexture_):targets_.floatLinear_)return;
            for(std::size_t unit=0;unit<unitCount;++unit) {
                const auto id=targets_.units_[unit];
                if(!id)continue;
                const auto& texture=targets_.textures_.at(id);
                if(!targets_.incompleteFloatSampling(texture,unit))continue;
                restore_[unit]=texture.name;
                glActiveTexture(GL_TEXTURE0+GLenum(unit));
                glBindTexture(GL_TEXTURE_2D,0);
                changed_=true;
            }
            if(changed_)glActiveTexture(GL_TEXTURE0+GLenum(targets_.active_));
        }
        ~ScopedFloatSampling() {
            if(!changed_)return;
            for(std::size_t unit=0;unit<unitCount;++unit)if(restore_[unit]) {
                glActiveTexture(GL_TEXTURE0+GLenum(unit));
                glBindTexture(GL_TEXTURE_2D,restore_[unit]);
            }
            glActiveTexture(GL_TEXTURE0+GLenum(targets_.active_));
        }
        ScopedFloatSampling(const ScopedFloatSampling&)=delete;
        ScopedFloatSampling& operator=(const ScopedFloatSampling&)=delete;
    private:
        const WebGLTargets& targets_;
        std::array<GLuint,unitCount> restore_{};
        bool changed_=false;
    };

    ScopedFloatSampling scopedFloatSampling() const {return ScopedFloatSampling(*this);}
    template<class Call>
    GLenum blit(const Call& call,GLbitfield defaultDepthStencil,bool& wroteDefaultColor) const {
        std::array<GLint,8> rect{};
        for(std::size_t i=0;i<rect.size();++i) {
            const auto value=call.integer(int(i));
            if(value<INT32_MIN||value>INT32_MAX)return GL_INVALID_VALUE;
            rect[i]=GLint(value);
        }
        bool empty=false;
        for(std::size_t i:{0u,1u,4u,5u}) {
            const auto extent=std::int64_t(rect[i+2])-rect[i];
            if(extent < -INT32_MAX||extent>INT32_MAX)return GL_INVALID_VALUE;
            empty|=extent==0;
        }
        auto mask=call.en(8);
        const auto filter=call.en(9);
        constexpr GLbitfield depthStencil=GL_DEPTH_BUFFER_BIT|GL_STENCIL_BUFFER_BIT;
        if(mask&~(GL_COLOR_BUFFER_BIT|depthStencil))return GL_INVALID_VALUE;
        if(filter!=GL_NEAREST&&filter!=GL_LINEAR)return GL_INVALID_ENUM;
        if(filter==GL_LINEAR&&(mask&depthStencil))return GL_INVALID_OPERATION;
        if(!drawComplete()||status(GL_READ_FRAMEBUFFER,read_)!=GL_FRAMEBUFFER_COMPLETE)
            return GL_INVALID_FRAMEBUFFER_OPERATION;

        const auto* destination=draw_?&framebuffers_.at(draw_):nullptr;
        const auto* source=read_?&framebuffers_.at(read_):nullptr;
        if(destination?std::none_of(destination->drawBuffers.begin(),destination->drawBuffers.end(),
            [destination](GLenum buffer){return attachedBuffer(*destination,buffer)!=GL_NONE;}):defaultDraw_==GL_NONE)
            mask&=~GL_COLOR_BUFFER_BIT;
        for(const auto bit:{GL_DEPTH_BUFFER_BIT,GL_STENCIL_BUFFER_BIT}){
            if(!(mask&bit))continue;
            const auto dest=blitDepthStencilImage(destination,bit,defaultDepthStencil);
            if(!dest.format){mask&=~bit;continue;}
            const auto from=blitDepthStencilImage(source,bit,defaultDepthStencil);
            if(from.format!=dest.format||from.attachment==dest.attachment)return GL_INVALID_OPERATION;
        }
        if(!mask)return GL_NO_ERROR;
        if(framebufferSamples(draw_))return GL_INVALID_OPERATION;
        const bool resolve=framebufferSamples(read_)!=0;
        if(resolve&&!std::equal(rect.begin(),rect.begin()+4,rect.begin()+4))return GL_INVALID_OPERATION;
        if(mask&GL_COLOR_BUFFER_BIT)
            if(const auto error=validateColorBlit(source,destination,filter,resolve);error!=GL_NO_ERROR)return error;

        if(empty)return GL_NO_ERROR;
        glBlitFramebuffer(rect[0],rect[1],rect[2],rect[3],rect[4],rect[5],rect[6],rect[7],
            mask,resolve?GL_NEAREST:filter);
        const auto error=glGetError();
        wroteDefaultColor=error==GL_NO_ERROR&&!destination&&(mask&GL_COLOR_BUFFER_BIT);
        return error;
    }

    GLenum clearError(GLbitfield mask) const {
        if(!drawComplete())return GL_INVALID_FRAMEBUFFER_OPERATION;
        if(draw_&&(mask&GL_COLOR_BUFFER_BIT)) {
            const auto& framebuffer=framebuffers_.at(draw_);
            for(const auto buffer:framebuffer.drawBuffers) {
                if(attachedBuffer(framebuffer,buffer)==GL_NONE)continue;
                const auto& image=attachedImage(framebuffer,buffer);
                if(image.format&&integerFormat(*image.format))return GL_INVALID_OPERATION;
            }
        }
        return GL_NO_ERROR;
    }

    std::optional<GLfloat> anisotropyParameter(GLenum pname) const {
        return pname==maxTextureAnisotropy&&anisotropyEnabled_?maxAnisotropy_:std::nullopt;
    }

    std::optional<GLint> parameter(GLenum pname) {
        switch(pname) {
        case GL_ACTIVE_TEXTURE:return GLint(GL_TEXTURE0+active_);
        case GL_TEXTURE_BINDING_2D:return units_[active_];
        case GL_MAX_TEXTURE_IMAGE_UNITS:case GL_MAX_VERTEX_TEXTURE_IMAGE_UNITS:
        case GL_MAX_COMBINED_TEXTURE_IMAGE_UNITS:{
            GLint limit=0;
            glGetIntegerv(pname,&limit);
            return std::min(limit,GLint(unitCount));
        }
        case GL_MAX_DRAW_BUFFERS:case GL_MAX_COLOR_ATTACHMENTS:
            if(legacyWebGL_&&!legacyDrawBuffers_)return std::nullopt;
            return maxAttachments();
        case GL_MAX_SAMPLES:return maxSamples();
        case GL_SAMPLES:return framebufferSamples(draw_);
        case GL_SAMPLE_BUFFERS:return framebufferSamples(draw_)!=0;
        case GL_SAMPLER_BINDING:return samplerUnits_[active_];
        case GL_RENDERBUFFER_BINDING:return boundRenderbuffer_;
        case GL_DRAW_FRAMEBUFFER_BINDING:return draw_;
        case GL_READ_FRAMEBUFFER_BINDING:return read_;
        case GL_READ_BUFFER:return read_?framebuffers_.at(read_).readBuffer:defaultRead_;
        case GL_PACK_ALIGNMENT:return packAlignment_;
        case GL_PACK_ROW_LENGTH:return packRowLength_;
        case GL_PACK_SKIP_ROWS:return packSkipRows_;
        case GL_PACK_SKIP_PIXELS:return packSkipPixels_;
        case GL_UNPACK_ALIGNMENT:return alignment_;
        case GL_UNPACK_ROW_LENGTH:return rowLength_;
        case GL_UNPACK_SKIP_ROWS:return skipRows_;
        case GL_UNPACK_SKIP_PIXELS:return skipPixels_;
        case unpackFlipYWebGL:return flipUnpack_;
        case unpackPremultiplyWebGL:return premultiplyUnpack_;
        case unpackColorspaceWebGL:return GLint(unpackColorspace_);
        }
        if((!legacyWebGL_||legacyDrawBuffers_)&&
            pname>=GL_DRAW_BUFFER0&&pname<GL_DRAW_BUFFER0+GLenum(maxAttachments())) {
            const auto index=pname-GL_DRAW_BUFFER0;
            return draw_?framebuffers_.at(draw_).drawBuffers[index]:index==0?defaultDraw_:GL_NONE;
        }
        return std::nullopt;
    }

    GLenum drawError(GLuint program,const std::vector<Sampler>& samplers,
                    const WebGLFragmentOutputs& outputs,bool colorWrites) const {
        if(!drawComplete())return GL_INVALID_FRAMEBUFFER_OPERATION;
        const auto* framebuffer=draw_?&framebuffers_.at(draw_):nullptr;
        if(colorWrites&&!compatibleOutputs(framebuffer,outputs))return GL_INVALID_OPERATION;
        std::array<GLenum,unitCount> sampledTypes{};
        for(const auto& sampler:samplers) {
            GLint unit=-1;glGetUniformiv(program,sampler.location,&unit);
            if(unit<0||std::size_t(unit)>=units_.size())return GL_INVALID_OPERATION;
            auto& sampled=sampledTypes[unit];
            if(sampled&&sampled!=sampler.type)return GL_INVALID_OPERATION;
            sampled=sampler.type;
            const auto texture=units_[unit];
            if(!texture)continue;
            if(framebuffer&&(framebuffer->depthImage().texture==texture||framebuffer->stencilImage().texture==texture||
                std::any_of(framebuffer->colors.begin(),framebuffer->colors.end(),
                    [texture](const Attachment& item){return item.texture==texture;})))return GL_INVALID_OPERATION;
            const auto& source=textures_.at(texture);
            const auto base=source.effectiveBase();
            const auto* format=base<mipLevelCount?source.levels[base].format:nullptr;
            if(format){
                GLint compare=GLint(source.compareMode);
                const auto samplerId=samplerUnits_[unit];
                if(depthFormat(*format)&&samplerId)
                    glGetSamplerParameteriv(samplerObjects_.at(samplerId),GL_TEXTURE_COMPARE_MODE,&compare);
                if(!compatibleSampler(sampler.type,*format,compare!=GL_NONE))return GL_INVALID_OPERATION;
            }
        }
        return GL_NO_ERROR;
    }

    template<class Call,class Bytes>
    JSValue command(std::string_view op,const Call& call,GLenum& error,GLuint screen,
        std::optional<std::size_t> pixelBufferSize=std::nullopt,const Canvas* video=nullptr) {
        auto fail=[&](GLenum code){if(error==GL_NO_ERROR)error=code;return JS_UNDEFINED;};
        if(samplerCommand(op))return samplerObject(op,call,fail);
        if(op=="getExtension"||op=="getSupportedExtensions") {
            if(op=="getExtension") {
                std::string name;
                if(!call.text(0,128,name))
                    return JS_HasException(call.ctx)?JS_EXCEPTION:JS_NewBool(call.ctx,false);
                if(name==floatExtension) {
                    if(legacyWebGL_)return JS_FALSE;
                    floatEnabled_=supportsFloat();
                    return JS_NewBool(call.ctx,floatEnabled_);
                }
                if(name==legacyFloatTextureExtension) {
                    if(!legacyWebGL_)return JS_FALSE;
                    legacyFloatTexture_=true;
                    floatEnabled_=supportsFloat();
                    return JS_TRUE;
                }
                if(name==floatLinearExtension) {
                    floatLinear_=true;
                    return JS_TRUE;
                }
                if(name==legacyFloatColorExtension) {
                    if(!legacyWebGL_)return JS_FALSE;
                    floatEnabled_=supportsFloat();
                    return JS_NewBool(call.ctx,floatEnabled_);
                }
                if(name==legacyHalfFloatTextureExtension) {
                    if(!legacyWebGL_)return JS_FALSE;
                    legacyHalfFloatTexture_=true;
                    halfFloatColorEnabled_=supportsHalfFloatColor();
                    return JS_TRUE;
                }
                if(name==legacyHalfFloatLinearExtension) {
                    legacyHalfFloatLinear_=legacyWebGL_;
                    return JS_NewBool(call.ctx,legacyHalfFloatLinear_);
                }
                if(name==halfFloatColorExtension) {
                    halfFloatColorEnabled_=supportsHalfFloatColor();
                    return JS_NewBool(call.ctx,halfFloatColorEnabled_);
                }
                if(name==anisotropyExtension) {
                    anisotropyEnabled_=supportsAnisotropy();
                    return JS_NewBool(call.ctx,anisotropyEnabled_);
                }
                if(name==drawBuffersExtension) {
                    legacyDrawBuffers_=legacyWebGL_&&maxAttachments()>=4;
                    return JS_NewBool(call.ctx,legacyDrawBuffers_);
                }
                if(name==depthTextureExtension) {
                    legacyDepthTexture_=legacyWebGL_&&supportsLegacyDepthTexture();
                    return JS_NewBool(call.ctx,legacyDepthTexture_);
                }
                if(name==s3tcExtension) {
                    s3tcEnabled_=supportsCompressedFormats(s3tcFormats,s3tcAvailable_);
                    return JS_NewBool(call.ctx,s3tcEnabled_);
                }
                if(name==s3tcSrgbExtension) {
                    s3tcSrgbEnabled_=supportsCompressedFormats(s3tcSrgbFormats,s3tcSrgbAvailable_);
                    return JS_NewBool(call.ctx,s3tcSrgbEnabled_);
                }
                if(name==rgtcExtension) {
                    rgtcEnabled_=supportsCompressedFormats(rgtcFormats,rgtcAvailable_);
                    return JS_NewBool(call.ctx,rgtcEnabled_);
                }
                if(name==bptcExtension) {
                    bptcEnabled_=supportsCompressedFormats(bptcFormats,bptcAvailable_);
                    return JS_NewBool(call.ctx,bptcEnabled_);
                }
                return JS_NewBool(call.ctx,false);
            }
            JSValue result=JS_NewArray(call.ctx);
            if(JS_IsException(result))return result;
            const std::pair<const char*,bool> extensions[]{
                {floatExtension,!legacyWebGL_&&supportsFloat()},
                {legacyFloatTextureExtension,legacyWebGL_},
                {floatLinearExtension,true},
                {legacyFloatColorExtension,legacyWebGL_&&supportsFloat()},
                {legacyHalfFloatTextureExtension,legacyWebGL_},
                {legacyHalfFloatLinearExtension,legacyWebGL_},
                {halfFloatColorExtension,supportsHalfFloatColor()},
                {anisotropyExtension,supportsAnisotropy()},
                {drawBuffersExtension,legacyWebGL_&&maxAttachments()>=4},
                {s3tcExtension,supportsCompressedFormats(s3tcFormats,s3tcAvailable_)},
                {s3tcSrgbExtension,supportsCompressedFormats(s3tcSrgbFormats,s3tcSrgbAvailable_)},
                {rgtcExtension,supportsCompressedFormats(rgtcFormats,rgtcAvailable_)},
                {bptcExtension,supportsCompressedFormats(bptcFormats,bptcAvailable_)},
                {depthTextureExtension,legacyWebGL_&&supportsLegacyDepthTexture()},
            };
            std::uint32_t index=0;
            for(const auto& [name,supported]:extensions) {
                if(supported&&JS_SetPropertyUint32(call.ctx,result,index++,JS_NewString(call.ctx,name))<0) {
                    JS_FreeValue(call.ctx,result);return JS_EXCEPTION;
                }
            }
            return result;
        }
        if(op=="drawBuffers")return setDrawBuffers(call,fail);
        if(op=="readBuffer")return setReadBuffer(call,fail);
        if(op=="readPixels")return readPixels<Call,Bytes>(call,fail,pixelBufferSize);
        if(op=="pixelStorei") {
            const auto pname=call.en(0);
            const auto value=call.integer(1);
            switch(pname) {
            case unpackFlipYWebGL:case unpackPremultiplyWebGL:
                if(value<INT32_MIN||value>INT32_MAX)return fail(GL_INVALID_VALUE);
                if(pname==unpackFlipYWebGL)flipUnpack_=value!=0;
                else premultiplyUnpack_=value!=0;
                return JS_UNDEFINED;
            case unpackColorspaceWebGL:
                if(value!=GL_NONE&&value!=browserDefaultWebGL)return fail(GL_INVALID_VALUE);
                unpackColorspace_=GLenum(value);
                return JS_UNDEFINED;
            case GL_UNPACK_ALIGNMENT:case GL_PACK_ALIGNMENT:
                if(value!=1&&value!=2&&value!=4&&value!=8)return fail(GL_INVALID_VALUE);
                if(pname==GL_UNPACK_ALIGNMENT)alignment_=int(value);
                else packAlignment_=int(value);
                break;
            case GL_UNPACK_ROW_LENGTH:case GL_UNPACK_SKIP_ROWS:case GL_UNPACK_SKIP_PIXELS:
            case GL_PACK_ROW_LENGTH:case GL_PACK_SKIP_ROWS:case GL_PACK_SKIP_PIXELS:
                if(value<0||value>4096)return fail(GL_INVALID_VALUE);
                if(pname==GL_UNPACK_ROW_LENGTH)rowLength_=int(value);
                else if(pname==GL_UNPACK_SKIP_ROWS)skipRows_=int(value);
                else if(pname==GL_UNPACK_SKIP_PIXELS)skipPixels_=int(value);
                else if(pname==GL_PACK_ROW_LENGTH)packRowLength_=int(value);
                else if(pname==GL_PACK_SKIP_ROWS)packSkipRows_=int(value);
                else packSkipPixels_=int(value);
                break;
            default:return fail(GL_INVALID_ENUM);
            }
            glPixelStorei(pname,GLint(value));return JS_UNDEFINED;
        }
        if(op=="activeTexture") {
            const auto unit=call.en(0);
            if(unit<GL_TEXTURE0||unit>=GL_TEXTURE0+unitCount)return fail(GL_INVALID_ENUM);
            glActiveTexture(unit);active_=unit-GL_TEXTURE0;return JS_UNDEFINED;
        }
        if(op=="createTexture"||op=="createFramebuffer"||op=="createRenderbuffer") {
            if(textures_.size()+framebuffers_.size()+renderbuffers_.size()>=objectLimit||next_>=INT32_MAX){
                fail(GL_OUT_OF_MEMORY);return JS_NULL;
            }
            GLuint name=0;
            if(op=="createTexture") {
                glGenTextures(1,&name);
                if(name)textures_.emplace(next_,Texture{name});
            } else if(op=="createFramebuffer") {
                glGenFramebuffers(1,&name);
                if(name)framebuffers_.emplace(next_,Framebuffer{name});
            } else {
                glGenRenderbuffers(1,&name);
                if(name)renderbuffers_.emplace(next_,Renderbuffer{name});
            }
            return name?JS_NewUint32(call.ctx,next_++):JS_NULL;
        }
        if(op=="bindFramebuffer"||op=="deleteFramebuffer"||op=="framebufferTexture2D"||
            op=="framebufferRenderbuffer"||op=="checkFramebufferStatus"||op=="getFramebufferAttachmentParameter")
            return framebuffer(op,call,fail,screen);
        if(renderbufferCommand(op))
            return renderbuffer(op,call,fail,screen);
        if(op=="deleteTexture") {
            if(call.null(0))return JS_UNDEFINED;
            const auto id=call.en(0);
            auto it=textures_.find(id);
            if(it==textures_.end())return fail(GL_INVALID_OPERATION);
            detachTexture(id,screen);
            glDeleteTextures(1,&it->second.name);
            textureBytes_-=it->second.bytes;textures_.erase(it);
            for(auto& unit:units_)if(unit==id)unit=0;
            return JS_TRUE;
        }
        if(call.en(0)!=GL_TEXTURE_2D) {
            if(legacyDepthTexture_&&(op=="texImage2D"||op=="texImage2DSource")&&
                unsizedDepthFormat(call.en(6)))return fail(GL_INVALID_OPERATION);
            return fail(GL_INVALID_ENUM);
        }
        if(op=="bindTexture") {
            const auto id=call.null(1)?0:call.en(1);
            const auto it=textures_.find(id);
            if(id&&it==textures_.end())return fail(GL_INVALID_OPERATION);
            glBindTexture(GL_TEXTURE_2D,id?it->second.name:0);units_[active_]=id;
            return JS_UNDEFINED;
        }
        if(compressedUploadCommand(op)) {
            const bool sub=op=="compressedTexSubImage2D";
            const auto internal=call.en(sub?6:2);
            const auto* format=enabledCompressedFormat(internal);
            if(!format)return fail(GL_INVALID_ENUM);
            const auto it=textures_.find(units_[active_]);
            if(it==textures_.end())return fail(GL_INVALID_OPERATION);
            return compressedImage<Call,Bytes>(sub,it->second,*format,call,fail,pixelBufferSize);
        }
        const auto it=textures_.find(units_[active_]);
        if(it==textures_.end())return fail(GL_INVALID_OPERATION);
        if(op=="getTexParameter")return textureParameter(it->second,call,fail);
        if(op=="texStorage2D")return storage(it->first,it->second,call,fail,screen);
        if(op=="texParameteri"||op=="texParameterf") {
            const auto pname=call.en(1);
            if(pname==textureAnisotropy) {
                if(!anisotropyEnabled_)return fail(GL_INVALID_ENUM);
                const auto value=anisotropyValue(call,op=="texParameterf");
                if(!value)return fail(GL_INVALID_VALUE);
                glTexParameterf(GL_TEXTURE_2D,pname,*value);
                const auto error=glGetError();
                return error==GL_NO_ERROR?JS_UNDEFINED:fail(error);
            }
            const auto value=call.integer(2);
            switch(pname) {
            case GL_TEXTURE_MIN_FILTER:
                if(value==GL_NEAREST_MIPMAP_NEAREST||value==GL_LINEAR_MIPMAP_NEAREST||
                    value==GL_NEAREST_MIPMAP_LINEAR||value==GL_LINEAR_MIPMAP_LINEAR)break;
                [[fallthrough]];
            case GL_TEXTURE_MAG_FILTER:
                if(value!=GL_NEAREST&&value!=GL_LINEAR)return fail(GL_INVALID_ENUM);
                break;
            case GL_TEXTURE_WRAP_S:case GL_TEXTURE_WRAP_T:
                if(value!=GL_CLAMP_TO_EDGE&&value!=GL_REPEAT&&value!=GL_MIRRORED_REPEAT)return fail(GL_INVALID_ENUM);
                break;
            case GL_TEXTURE_COMPARE_MODE:
                if(value!=GL_NONE&&value!=GL_COMPARE_REF_TO_TEXTURE)return fail(GL_INVALID_ENUM);
                break;
            case GL_TEXTURE_COMPARE_FUNC:
                if(value<GL_NEVER||value>GL_ALWAYS)return fail(GL_INVALID_ENUM);
                break;
            case GL_TEXTURE_BASE_LEVEL:case GL_TEXTURE_MAX_LEVEL:
                if(value<0||value>INT32_MAX)return fail(GL_INVALID_VALUE);
                break;
            default:return fail(GL_INVALID_ENUM);
            }
            if((pname==GL_TEXTURE_BASE_LEVEL||pname==GL_TEXTURE_MAX_LEVEL)&&it->second.immutableLevels) {
                auto& texture=it->second;
                auto& parameter=pname==GL_TEXTURE_BASE_LEVEL?texture.baseLevel:texture.maxLevel;
                const auto previous=parameter;
                parameter=GLint(value);
                applyMipRange(texture);
                if(const auto error=glGetError();error!=GL_NO_ERROR) {
                    parameter=previous;
                    applyMipRange(texture);
                    return fail(error);
                }
                return JS_UNDEFINED;
            }
            glTexParameteri(GL_TEXTURE_2D,pname,GLint(value));
            if(const auto error=glGetError();error!=GL_NO_ERROR)return fail(error);
            if(pname==GL_TEXTURE_COMPARE_MODE)it->second.compareMode=GLenum(value);
            if(pname==GL_TEXTURE_MIN_FILTER)it->second.minFilter=GLenum(value);
            if(pname==GL_TEXTURE_MAG_FILTER)it->second.magFilter=GLenum(value);
            if(pname==GL_TEXTURE_WRAP_S)it->second.wrapS=GLenum(value);
            if(pname==GL_TEXTURE_WRAP_T)it->second.wrapT=GLenum(value);
            if(pname==GL_TEXTURE_BASE_LEVEL)it->second.baseLevel=GLint(value);
            if(pname==GL_TEXTURE_MAX_LEVEL)it->second.maxLevel=GLint(value);
            return JS_UNDEFINED;
        }
        if(op=="generateMipmap")return generateMipmap(it->second,fail);
        if(op=="copyTexImage2D"||op=="copyTexSubImage2D")
            return copyImage(op=="copyTexSubImage2D",it->first,it->second,call,fail);
        if(uploadCommand(op))
            return image<Call,Bytes>(op=="texSubImage2D"||op=="texSubImage2DSource",
                op=="texImage2DSource"||op=="texSubImage2DSource",it->second,call,fail,pixelBufferSize,video);
        return fail(GL_INVALID_OPERATION);
    }

private:
    static bool compressedUploadCommand(std::string_view op) {
        return op=="compressedTexImage2D"||op=="compressedTexSubImage2D";
    }

    static bool samplerCommand(std::string_view op) {
        return op=="createSampler"||op=="deleteSampler"||op=="isSampler"||op=="bindSampler"||
            op=="samplerParameteri"||op=="samplerParameterf"||op=="getSamplerParameter";
    }
    template<class Call,class Fail>
    JSValue samplerObject(std::string_view op,const Call& call,const Fail& fail) {
        if(op=="createSampler") {
            if(samplerObjects_.size()>=objectLimit||next_>=INT32_MAX) {
                fail(GL_OUT_OF_MEMORY);
                return JS_NULL;
            }
            GLuint name=0;
            glGenSamplers(1,&name);
            if(!name)return JS_NULL;
            samplerObjects_.emplace(next_,name);
            return JS_NewUint32(call.ctx,next_++);
        }
        const int index=op=="bindSampler"?1:0;
        const Id id=call.null(index)?0:call.en(index);
        const auto sampler=samplerObjects_.find(id);
        if(op=="isSampler")return JS_NewBool(call.ctx,sampler!=samplerObjects_.end());
        if(op=="deleteSampler") {
            if(sampler!=samplerObjects_.end()) {
                glDeleteSamplers(1,&sampler->second);
                for(auto& binding:samplerUnits_)if(binding==id)binding=0;
                samplerObjects_.erase(sampler);
            }
            return JS_TRUE;
        }
        if(op=="bindSampler") {
            const auto unit=call.en(0);
            if(unit>=GLuint(*parameter(GL_MAX_COMBINED_TEXTURE_IMAGE_UNITS)))return fail(GL_INVALID_VALUE);
            if(id&&sampler==samplerObjects_.end())return fail(GL_INVALID_OPERATION);
            glBindSampler(unit,id?sampler->second:0);
            if(const auto error=glGetError();error!=GL_NO_ERROR)return fail(error);
            samplerUnits_[unit]=id;
            return JS_UNDEFINED;
        }
        if(sampler==samplerObjects_.end())return fail(GL_INVALID_OPERATION);
        const auto pname=call.en(1);
        const bool lod=pname==GL_TEXTURE_MIN_LOD||pname==GL_TEXTURE_MAX_LOD;
        switch(pname) {
        case textureAnisotropy:
            if(!anisotropyEnabled_)return fail(GL_INVALID_ENUM);
            break;
        case GL_TEXTURE_MIN_LOD:case GL_TEXTURE_MAX_LOD:
        case GL_TEXTURE_MIN_FILTER:case GL_TEXTURE_MAG_FILTER:
        case GL_TEXTURE_WRAP_S:case GL_TEXTURE_WRAP_T:case GL_TEXTURE_WRAP_R:
        case GL_TEXTURE_COMPARE_MODE:case GL_TEXTURE_COMPARE_FUNC:break;
        default:return fail(GL_INVALID_ENUM);
        }
        if(op=="getSamplerParameter") {
            if(lod||pname==textureAnisotropy) {
                GLfloat value=0;
                glGetSamplerParameterfv(sampler->second,pname,&value);
                if(const auto error=glGetError();error!=GL_NO_ERROR)return fail(error);
                return JS_NewFloat64(call.ctx,value);
            }
            GLint value=0;
            glGetSamplerParameteriv(sampler->second,pname,&value);
            if(const auto error=glGetError();error!=GL_NO_ERROR)return fail(error);
            return JS_NewInt32(call.ctx,value);
        }
        if(pname==textureAnisotropy) {
            const auto value=anisotropyValue(call,op=="samplerParameterf");
            if(!value)return fail(GL_INVALID_VALUE);
            glSamplerParameterf(sampler->second,pname,*value);
        } else if(op=="samplerParameterf"&&lod) {
            double value=0;
            if(!JS_IsNumber(call.value(2))||JS_ToFloat64(call.ctx,&value,call.value(2))||
               !(std::abs(value)<=std::numeric_limits<GLfloat>::max()))return fail(GL_INVALID_VALUE);
            glSamplerParameterf(sampler->second,pname,GLfloat(value));
        } else {
            const auto value=call.integer(2);
            if(value<INT32_MIN||value>INT32_MAX)return fail(lod?GL_INVALID_VALUE:GL_INVALID_ENUM);
            switch(pname) {
            case GL_TEXTURE_MIN_FILTER:
                if(value>=GL_NEAREST_MIPMAP_NEAREST&&value<=GL_LINEAR_MIPMAP_LINEAR)break;
                [[fallthrough]];
            case GL_TEXTURE_MAG_FILTER:
                if(value!=GL_NEAREST&&value!=GL_LINEAR)return fail(GL_INVALID_ENUM);
                break;
            case GL_TEXTURE_WRAP_S:case GL_TEXTURE_WRAP_T:case GL_TEXTURE_WRAP_R:
                if(value!=GL_REPEAT&&value!=GL_MIRRORED_REPEAT&&value!=GL_CLAMP_TO_EDGE)return fail(GL_INVALID_ENUM);
                break;
            case GL_TEXTURE_COMPARE_MODE:
                if(value!=GL_NONE&&value!=GL_COMPARE_REF_TO_TEXTURE)return fail(GL_INVALID_ENUM);
                break;
            case GL_TEXTURE_COMPARE_FUNC:
                if(value<GL_NEVER||value>GL_ALWAYS)return fail(GL_INVALID_ENUM);
                break;
            }
            glSamplerParameteri(sampler->second,pname,GLint(value));
        }
        return JS_UNDEFINED;
    }

    std::unordered_map<Id,Texture> textures_;
    std::unordered_map<Id,Framebuffer> framebuffers_;
    std::unordered_map<Id,Renderbuffer> renderbuffers_;
    std::unordered_map<GLenum,std::vector<GLint>> renderbufferSampleCounts_;
    std::unordered_map<Id,GLuint> samplerObjects_;
    std::array<Id,unitCount> units_{};
    std::array<Id,unitCount> samplerUnits_{};
    std::size_t active_=0,textureBytes_=0;
    Id next_=1,draw_=0,read_=0,boundRenderbuffer_=0;
    int alignment_=4,rowLength_=0,skipRows_=0,skipPixels_=0;
    bool flipUnpack_=false,premultiplyUnpack_=false;
    GLenum unpackColorspace_=browserDefaultWebGL;
    int packAlignment_=4,packRowLength_=0,packSkipRows_=0,packSkipPixels_=0;
    Image screen_{};
    GLenum defaultDraw_=GL_BACK,defaultRead_=GL_BACK;
    int attachmentCount_=0,maxSampleCount_=-1;
    std::optional<bool> floatAvailable_;
    bool floatEnabled_=false;
    bool legacyFloatTexture_=false,floatLinear_=false;
    std::optional<bool> halfFloatColorAvailable_;
    bool halfFloatColorEnabled_=false;
    bool legacyHalfFloatTexture_=false,legacyHalfFloatLinear_=false;
    std::optional<GLfloat> maxAnisotropy_;
    bool anisotropyChecked_=false,anisotropyEnabled_=false;
    bool legacyWebGL_=false,legacyDrawBuffers_=false,legacyDepthTexture_=false;
    std::optional<bool> legacyDepthTextureAvailable_;
    std::optional<bool> s3tcAvailable_,s3tcSrgbAvailable_,rgtcAvailable_,bptcAvailable_;
    bool s3tcEnabled_=false,s3tcSrgbEnabled_=false,rgtcEnabled_=false,bptcEnabled_=false;
    bool storageSupportChecked_=false;
    PFNGLTEXSTORAGE2DPROC nativeStorage_=nullptr;

    int maxAttachments() {
        if(!attachmentCount_) {
            GLint colors=0,buffers=0;
            glGetIntegerv(GL_MAX_COLOR_ATTACHMENTS,&colors);
            glGetIntegerv(GL_MAX_DRAW_BUFFERS,&buffers);
            attachmentCount_=std::clamp(std::min(colors,buffers),1,int(attachmentLimit));
        }
        return attachmentCount_;
    }
    bool colorAttachment(GLenum buffer) {
        const auto count=legacyWebGL_?legacyDrawBufferLimit():maxAttachments();
        return buffer>=GL_COLOR_ATTACHMENT0&&buffer<GL_COLOR_ATTACHMENT0+GLenum(count);
    }
    static GLenum screenBuffer(GLenum logical) { return logical==GL_BACK?GL_COLOR_ATTACHMENT0:GL_NONE; }
    static bool renderbufferCommand(std::string_view op) {
        return op.find("Renderbuffer")!=std::string_view::npos||
            op=="renderbufferStorage"||op=="renderbufferStorageMultisample"||op=="getInternalformatParameter";
    }
    int maxSamples() {
        if(maxSampleCount_<0){
            GLint count=0;
            glGetIntegerv(GL_MAX_SAMPLES,&count);
            maxSampleCount_=std::clamp(count,0,sampleLimit);
        }
        return maxSampleCount_;
    }
    int attachmentSamples(Id renderbuffer) const {
        return renderbuffer?renderbuffers_.at(renderbuffer).samples:0;
    }
    int framebufferSamples(Id id) const {
        if(!id)return 0;
        const auto& framebuffer=framebuffers_.at(id);
        for(const auto& color:framebuffer.colors)if(color.present())return attachmentSamples(color.renderbuffer);
        return attachmentSamples((framebuffer.depthImage().present()?framebuffer.depthImage():framebuffer.stencilImage()).renderbuffer);
    }
    struct DepthStencilImage { Attachment attachment; GLenum format; };
    DepthStencilImage blitDepthStencilImage(const Framebuffer* framebuffer,GLbitfield bit,
        GLbitfield defaultDepthStencil) const {
        if(!framebuffer){
            if(!(defaultDepthStencil&bit))return {{},0};
            return {{},GLenum((defaultDepthStencil&GL_STENCIL_BUFFER_BIT)?GL_DEPTH24_STENCIL8:GL_DEPTH_COMPONENT24)};
        }
        const auto& attachment=bit==GL_DEPTH_BUFFER_BIT?framebuffer->depthImage():framebuffer->stencilImage();
        if(!attachment.present())return {{},0};
        const auto internal=attachment.renderbuffer?renderbuffers_.at(attachment.renderbuffer).internal:
            attachedImage(attachment).format->internal;
        return {attachment,internal==GL_DEPTH_STENCIL?GL_DEPTH24_STENCIL8:internal};
    }
    GLenum validateColorBlit(const Framebuffer* source,const Framebuffer* destination,GLenum filter,bool resolve) const {
        const auto readBuffer=source?attachedBuffer(*source,source->readBuffer):defaultRead_;
        if(readBuffer==GL_NONE||(!source&&!destination))return GL_INVALID_OPERATION;
        const auto& sourceFormat=*(source?attachedImage(*source,readBuffer).format:screen_.format);
        const auto sourceType=blitColorType(sourceFormat);
        if(filter==GL_LINEAR&&sourceType!=GL_FLOAT)return GL_INVALID_OPERATION;
        if(!destination)
            return sourceType!=GL_FLOAT||(resolve&&sourceFormat.internal!=screen_.format->internal)?
                GL_INVALID_OPERATION:GL_NO_ERROR;
        for(const auto buffer:destination->drawBuffers) {
            if(attachedBuffer(*destination,buffer)==GL_NONE)continue;
            const auto& destFormat=*attachedImage(*destination,buffer).format;
            if(blitColorType(destFormat)!=sourceType||(resolve&&destFormat.internal!=sourceFormat.internal)||
                (source&&source->colors[readBuffer-GL_COLOR_ATTACHMENT0]==
                   destination->colors[buffer-GL_COLOR_ATTACHMENT0]))return GL_INVALID_OPERATION;
        }
        return GL_NO_ERROR;
    }
    static GLenum attachedBuffer(const Framebuffer& framebuffer,GLenum buffer) {
        return buffer!=GL_NONE&&framebuffer.colors[buffer-GL_COLOR_ATTACHMENT0].present()?buffer:GL_NONE;
    }
    const Image& attachedImage(const Framebuffer& framebuffer,GLenum buffer) const {
        return attachedImage(framebuffer.colors[buffer-GL_COLOR_ATTACHMENT0]);
    }
    const Image& attachedImage(const Attachment& attachment) const {
        if(attachment.renderbuffer)return renderbuffers_.at(attachment.renderbuffer).image;
        return textures_.at(attachment.texture).levels[attachment.level];
    }
    std::optional<ReadColor> readColor() const {
        if(!read_) {
            if(defaultRead_==GL_NONE)return std::nullopt;
            return ReadColor{screen_,{}};
        }
        const auto& framebuffer=framebuffers_.at(read_);
        const auto buffer=attachedBuffer(framebuffer,framebuffer.readBuffer);
        if(buffer==GL_NONE)return std::nullopt;
        return ReadColor{attachedImage(framebuffer,buffer),framebuffer.colors[buffer-GL_COLOR_ATTACHMENT0]};
    }
    void updateDrawBuffers(const Framebuffer& framebuffer) {
        // WebGL keeps the route for an absent attachment and discards its writes.
        // Use GL_NONE for those slots until an image is attached.
        std::array<GLenum,attachmentLimit> effective{};
        const int count=maxAttachments();
        for(int index=0;index<count;++index)
            effective[index]=attachedBuffer(framebuffer,framebuffer.drawBuffers[index]);
        glDrawBuffers(count,effective.data());
    }
    void refreshAttachments(Id id,const Framebuffer& framebuffer,GLuint screen) {
        if(draw_!=id)glBindFramebuffer(GL_DRAW_FRAMEBUFFER,framebuffer.name);
        if(read_!=id)glBindFramebuffer(GL_READ_FRAMEBUFFER,framebuffer.name);
        if(legacyWebGL_) {
            // WebGL 1 keeps a separate combined attachment. GL represents it
            // using both native attachment points.
            const auto apply=[&](GLenum point,const Attachment& attachment){
                if(attachment.texture)
                    glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER,point,GL_TEXTURE_2D,
                        textures_.at(attachment.texture).name,GLint(attachment.level));
                else
                    glFramebufferRenderbuffer(GL_DRAW_FRAMEBUFFER,point,GL_RENDERBUFFER,
                        attachment.renderbuffer?renderbuffers_.at(attachment.renderbuffer).name:0);
            };
            if(framebuffer.legacyDepthStencil.present())
                apply(GL_DEPTH_STENCIL_ATTACHMENT,framebuffer.legacyDepthStencil);
            else {
                apply(GL_DEPTH_ATTACHMENT,framebuffer.depth);
                apply(GL_STENCIL_ATTACHMENT,framebuffer.stencil);
            }
        }
        updateDrawBuffers(framebuffer);
        glReadBuffer(attachedBuffer(framebuffer,framebuffer.readBuffer));
        if(draw_!=id)glBindFramebuffer(GL_DRAW_FRAMEBUFFER,framebufferName(draw_,screen));
        if(read_!=id)glBindFramebuffer(GL_READ_FRAMEBUFFER,framebufferName(read_,screen));
    }
    template<class Frame,class Visit>
    static void eachAttachment(Frame& framebuffer,const Visit& visit){
        for(std::size_t slot=0;slot<framebuffer.colors.size();++slot)
            visit(GL_COLOR_ATTACHMENT0+GLenum(slot),framebuffer.colors[slot]);
        visit(GL_DEPTH_ATTACHMENT,framebuffer.depth);
        visit(GL_STENCIL_ATTACHMENT,framebuffer.stencil);
        if(framebuffer.legacyDepthStencil.present())
            visit(GL_DEPTH_STENCIL_ATTACHMENT,framebuffer.legacyDepthStencil);
    }
    void detachTexture(Id texture,GLuint screen) {
        for(auto& [id,framebuffer]:framebuffers_) {
            bool bound=false;
            eachAttachment(framebuffer,[&](GLenum point,Attachment& attachment){
                if(attachment.texture!=texture)return;
                if(!bound)glBindFramebuffer(GL_DRAW_FRAMEBUFFER,framebuffer.name);
                bound=true;
                glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER,point,GL_TEXTURE_2D,0,0);
                attachment={};
            });
            if(bound)refreshAttachments(id,framebuffer,screen);
        }
    }
    void detachRenderbuffer(Id buffer,GLuint screen) {
        for(auto& [id,framebuffer]:framebuffers_) {
            bool bound=false;
            eachAttachment(framebuffer,[&](GLenum point,Attachment& attachment){
                if(attachment.renderbuffer!=buffer)return;
                if(!bound)glBindFramebuffer(GL_DRAW_FRAMEBUFFER,framebuffer.name);
                bound=true;
                glFramebufferRenderbuffer(GL_DRAW_FRAMEBUFFER,point,GL_RENDERBUFFER,0);
                attachment={};
            });
            if(bound)refreshAttachments(id,framebuffer,screen);
        }
    }

    static const Format* renderbufferColorFormat(GLenum internal) {
        static constexpr Format packed[]{
            {GL_RGB565,GL_RGB,3,4,false,GL_UNSIGNED_BYTE,0},
            {GL_RGBA4,GL_RGBA,4,4,false,GL_UNSIGNED_BYTE,0},
            {GL_RGB5_A1,GL_RGBA,4,4,false,GL_UNSIGNED_BYTE,0},
            {GL_RGB10_A2,GL_RGBA,4,4,false,GL_UNSIGNED_BYTE,0},
            {GL_SRGB8_ALPHA8,GL_RGBA,4,4,false,GL_UNSIGNED_BYTE,0},
        };
        for(const auto& format:packed)if(format.internal==internal)return &format;
        const auto* format=textureFormat(internal);
        return format&&format->internal==internal&&internal!=GL_SRGB8&&!depthFormat(*format)&&
            !samplingOnlyColorFormat(*format)?format:nullptr;
    }

    RenderbufferFormat renderbufferFormat(GLenum internal) const {
        if(legacyWebGL_&&internal==GL_RGB16F&&halfFloatColorEnabled_) {
            const auto* color=legacyFloatFormat(GL_RGB,GL_HALF_FLOAT);
            return {color,GL_COLOR_ATTACHMENT0,color->storageBytes};
        }
        if(const auto* color=renderbufferColorFormat(internal)){
            if(color->floating&&!floatingColorRenderable(internal))return {};
            return {color,GL_COLOR_ATTACHMENT0,color->storageBytes};
        }
        switch(internal){
        case GL_DEPTH_COMPONENT16:case GL_DEPTH_COMPONENT24:case GL_DEPTH_COMPONENT32F:
            return {nullptr,GL_DEPTH_ATTACHMENT,4};
        case GL_STENCIL_INDEX8:return {nullptr,GL_STENCIL_ATTACHMENT,4};
        case GL_DEPTH24_STENCIL8:return {nullptr,GL_DEPTH_STENCIL_ATTACHMENT,4};
        case GL_DEPTH32F_STENCIL8:return {nullptr,GL_DEPTH_STENCIL_ATTACHMENT,8};
        default:return {};
        }
    }

    const std::vector<GLint>& sampleCounts(GLenum internal,const Format* color) {
        auto [found,inserted]=renderbufferSampleCounts_.try_emplace(internal);
        auto& counts=found->second;
        if(!inserted||(color&&integerFormat(*color)))return counts;
        const int limit=maxSamples();
        if(!limit)return counts;
        GLuint scratch=0;
        GLint previous=0;
        glGetIntegerv(GL_RENDERBUFFER_BINDING,&previous);
        glGenRenderbuffers(1,&scratch);
        if(!scratch)return counts;
        glBindRenderbuffer(GL_RENDERBUFFER,scratch);
        // Desktop GL 3.3 does not guarantee glGetInternalformativ. A cached,
        // one-pixel allocation reports the actual count, including driver rounding.
        for(GLsizei request=limit;request>0;--request){
            glRenderbufferStorageMultisample(GL_RENDERBUFFER,request,internal,1,1);
            if(glGetError()!=GL_NO_ERROR)continue;
            GLint actual=0;
            glGetRenderbufferParameteriv(GL_RENDERBUFFER,GL_RENDERBUFFER_SAMPLES,&actual);
            if(glGetError()==GL_NO_ERROR&&actual>=request&&actual<=limit&&
                std::find(counts.begin(),counts.end(),actual)==counts.end())
                counts.push_back(actual);
        }
        glBindRenderbuffer(GL_RENDERBUFFER,GLuint(previous));
        glDeleteRenderbuffers(1,&scratch);
        std::sort(counts.rbegin(),counts.rend());
        return counts;
    }

    GLenum initializeRenderbuffer(GLuint name,GLenum point,const Format* color,GLuint screen) const {
        GLuint scratch=0;
        glGenFramebuffers(1,&scratch);
        if(!scratch)return GL_OUT_OF_MEMORY;
        glBindFramebuffer(GL_FRAMEBUFFER,scratch);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER,point,GL_RENDERBUFFER,name);
        if(!color){glDrawBuffer(GL_NONE);glReadBuffer(GL_NONE);}
        GLenum error=glGetError();
        if(error==GL_NO_ERROR&&glCheckFramebufferStatus(GL_FRAMEBUFFER)!=GL_FRAMEBUFFER_COMPLETE)
            error=GL_INVALID_FRAMEBUFFER_OPERATION;
        if(error==GL_NO_ERROR) {
            const auto scissor=glIsEnabled(GL_SCISSOR_TEST);
            glDisable(GL_SCISSOR_TEST);
            if(color) {
                GLboolean mask[4]{};
                glGetBooleani_v(GL_COLOR_WRITEMASK,0,mask);
                glColorMaski(0,GL_TRUE,GL_TRUE,GL_TRUE,GL_TRUE);
                const GLfloat normalized[4]{};
                const GLint signedColor[4]{};
                const GLuint unsignedColor[4]{};
                const auto type=blitColorType(*color);
                if(type==GL_FLOAT)glClearBufferfv(GL_COLOR,0,normalized);
                else if(type==GL_INT)glClearBufferiv(GL_COLOR,0,signedColor);
                else glClearBufferuiv(GL_COLOR,0,unsignedColor);
                glColorMaski(0,mask[0],mask[1],mask[2],mask[3]);
            } else {
                initializeDepthStencilStorage(point!=GL_STENCIL_ATTACHMENT,point!=GL_DEPTH_ATTACHMENT);
            }
            if(scissor)glEnable(GL_SCISSOR_TEST);
            error=glGetError();
        }
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER,framebufferName(draw_,screen));
        glBindFramebuffer(GL_READ_FRAMEBUFFER,framebufferName(read_,screen));
        glDeleteFramebuffers(1,&scratch);
        return error;
    }

    template<class Call,class Fail>
    JSValue renderbuffer(std::string_view op,const Call& call,const Fail& fail,GLuint screen) {
        if(op=="isRenderbuffer"){
            const auto it=renderbuffers_.find(call.en(0));
            return JS_NewBool(call.ctx,it!=renderbuffers_.end()&&glIsRenderbuffer(it->second.name));
        }
        if(op=="deleteRenderbuffer"){
            if(call.null(0))return JS_UNDEFINED;
            const auto id=call.en(0);
            const auto it=renderbuffers_.find(id);
            if(it==renderbuffers_.end())return JS_UNDEFINED;
            detachRenderbuffer(id,screen);
            glDeleteRenderbuffers(1,&it->second.name);
            if(boundRenderbuffer_==id)boundRenderbuffer_=0;
            textureBytes_-=it->second.bytes;
            renderbuffers_.erase(it);
            return JS_TRUE;
        }
        const auto target=call.en(0);
        if(target!=GL_RENDERBUFFER)return fail(GL_INVALID_ENUM);
        if(op=="getInternalformatParameter"){
            const auto internal=call.en(1);
            const auto format=renderbufferFormat(internal);
            if(call.en(2)!=GL_SAMPLES||!format.storageBytes)return fail(GL_INVALID_ENUM);
            const auto& counts=sampleCounts(internal,format.color);
            const auto result=JS_NewArray(call.ctx);
            if(JS_IsException(result))return result;
            for(std::uint32_t index=0;index<counts.size();++index){
                if(JS_SetPropertyUint32(call.ctx,result,index,JS_NewInt32(call.ctx,counts[index]))<0){
                    JS_FreeValue(call.ctx,result);return JS_EXCEPTION;
                }
            }
            return result;
        }
        if(op=="bindRenderbuffer"){
            const auto id=call.null(1)?0:call.en(1);
            const auto it=renderbuffers_.find(id);
            if(id&&it==renderbuffers_.end())return fail(GL_INVALID_OPERATION);
            glBindRenderbuffer(target,id?it->second.name:0);
            boundRenderbuffer_=id;
            return JS_UNDEFINED;
        }
        if(!boundRenderbuffer_)return fail(GL_INVALID_OPERATION);
        auto& buffer=renderbuffers_.at(boundRenderbuffer_);
        if(op=="getRenderbufferParameter"){
            const auto pname=call.en(1);
            switch(pname){
            case GL_RENDERBUFFER_INTERNAL_FORMAT:return JS_NewUint32(call.ctx,buffer.internal);
            case GL_RENDERBUFFER_SAMPLES:return JS_NewInt32(call.ctx,buffer.samples);
            case GL_RENDERBUFFER_WIDTH:case GL_RENDERBUFFER_HEIGHT:
            case GL_RENDERBUFFER_RED_SIZE:case GL_RENDERBUFFER_GREEN_SIZE:case GL_RENDERBUFFER_BLUE_SIZE:
            case GL_RENDERBUFFER_ALPHA_SIZE:case GL_RENDERBUFFER_DEPTH_SIZE:case GL_RENDERBUFFER_STENCIL_SIZE:{
                GLint value=0;
                glGetRenderbufferParameteriv(target,pname,&value);
                if(const auto error=glGetError();error!=GL_NO_ERROR)return fail(error);
                return JS_NewInt32(call.ctx,value);
            }
            default:return fail(GL_INVALID_ENUM);
            }
        }
        const bool multisample=op=="renderbufferStorageMultisample";
        const int first=multisample?2:1;
        const auto internal=call.en(first);
        if(legacyWebGL_&&internal==GL_RGB10_A2UI)return fail(GL_INVALID_ENUM);
        const auto native=internal==GL_DEPTH_STENCIL?GL_DEPTH24_STENCIL8:internal;
        const auto format=renderbufferFormat(native);
        if(!format.storageBytes)return fail(GL_INVALID_ENUM);
        const auto width=call.integer(first+1),height=call.integer(first+2);
        const auto limit=maxRenderbufferSize();
        if(width<0||height<0||width>limit||height>limit)return fail(GL_INVALID_VALUE);
        const auto requested=multisample?call.integer(1):0;
        if(requested<0||(requested>0&&requested>maxSamples()))return fail(GL_INVALID_VALUE);
        int samples=0;
        if(requested){
            if(internal==GL_DEPTH_STENCIL||(format.color&&integerFormat(*format.color)))return fail(GL_INVALID_OPERATION);
            const auto& counts=sampleCounts(native,format.color);
            const auto supported=std::find_if(counts.rbegin(),counts.rend(),[requested](int value){return value>=requested;});
            if(supported==counts.rend())return fail(GL_INVALID_OPERATION);
            samples=*supported;
        }
        const auto live=textureBytes_-buffer.bytes;
        const auto bytes=std::size_t(width)*height*format.storageBytes*std::max(samples,1);
        if(bytes>textureBudget-live)return fail(GL_OUT_OF_MEMORY);
        if(samples)glRenderbufferStorageMultisample(target,samples,native,GLsizei(width),GLsizei(height));
        else glRenderbufferStorage(target,native,GLsizei(width),GLsizei(height));
        if(const auto error=glGetError();error!=GL_NO_ERROR)return fail(error);
        buffer.image={int(width),int(height),format.color};
        buffer.internal=internal;
        buffer.bytes=bytes;
        buffer.samples=samples;
        textureBytes_=live+bytes;
        const auto error=width&&height?initializeRenderbuffer(buffer.name,format.point,format.color,screen):GL_NO_ERROR;
        buffer.initialized=error==GL_NO_ERROR;
        return error==GL_NO_ERROR?JS_UNDEFINED:fail(error);
    }

    template<class Call,class Fail>
    JSValue setDrawBuffers(const Call& call,const Fail& fail) {
        if(legacyWebGL_&&!legacyDrawBuffers_)return fail(GL_INVALID_OPERATION);
        const auto limit=maxAttachments();
        if(call.count>limit)return fail(GL_INVALID_VALUE);
        std::array<GLenum,attachmentLimit> buffers{};
        for(int index=0;index<call.count;++index) {
            const auto buffer=call.en(index);
            if(buffer!=GL_NONE&&buffer!=GL_BACK&&!colorAttachment(buffer)) {
                const bool unavailableSlot=legacyWebGL_&&buffer>=GL_COLOR_ATTACHMENT0&&
                    buffer<GL_COLOR_ATTACHMENT0+attachmentLimit;
                return fail(unavailableSlot?GL_INVALID_OPERATION:GL_INVALID_ENUM);
            }
            buffers[index]=buffer;
        }
        if(!draw_) {
            if(call.count!=1||(buffers[0]!=GL_BACK&&buffers[0]!=GL_NONE))return fail(GL_INVALID_OPERATION);
            glDrawBuffer(screenBuffer(buffers[0]));
            defaultDraw_=buffers[0];
        } else {
            for(int index=0;index<call.count;++index)
                if(buffers[index]!=GL_NONE&&buffers[index]!=GL_COLOR_ATTACHMENT0+GLenum(index))
                    return fail(GL_INVALID_OPERATION);
            auto& framebuffer=framebuffers_.at(draw_);
            framebuffer.drawBuffers=buffers;
            updateDrawBuffers(framebuffer);
        }
        return JS_UNDEFINED;
    }

    template<class Call,class Fail>
    JSValue setReadBuffer(const Call& call,const Fail& fail) {
        const auto buffer=call.en(0);
        if(buffer!=GL_NONE&&buffer!=GL_BACK&&!colorAttachment(buffer))return fail(GL_INVALID_ENUM);
        if(!read_) {
            if(buffer!=GL_NONE&&buffer!=GL_BACK)return fail(GL_INVALID_OPERATION);
            glReadBuffer(screenBuffer(buffer));
            defaultRead_=buffer;
        } else {
            if(buffer==GL_BACK)return fail(GL_INVALID_OPERATION);
            auto& framebuffer=framebuffers_.at(read_);
            glReadBuffer(attachedBuffer(framebuffer,buffer));
            framebuffer.readBuffer=buffer;
        }
        return JS_UNDEFINED;
    }

    GLuint framebufferName(Id id,GLuint screen) const { return id?framebuffers_.at(id).name:screen; }
    GLenum status(GLenum target,Id id) const {
        if(id) {
            const auto& framebuffer=framebuffers_.at(id);
            if(legacyWebGL_&&!legacyDepthStencilCompatible(framebuffer))return GL_FRAMEBUFFER_UNSUPPORTED;
            const auto& colors=framebuffer.colors;
            int width=0,height=0,samples=-1;
            bool sampleMismatch=false,sizeMismatch=false;
            const auto inspect=[&](const Image& image,int count){
                if(samples<0){width=image.width;height=image.height;samples=count;}
                sampleMismatch|=samples!=count;
                sizeMismatch|=width!=image.width||height!=image.height;
            };
            for(const auto* attachment:{&framebuffer.depthImage(),&framebuffer.stencilImage()}){
                if(!attachment->present())continue;
                const auto& image=attachedImage(*attachment);
                if(!image.width||!image.height)return GL_FRAMEBUFFER_INCOMPLETE_ATTACHMENT;
                if(attachment->renderbuffer&&!renderbuffers_.at(attachment->renderbuffer).initialized)
                    return GL_FRAMEBUFFER_INCOMPLETE_ATTACHMENT;
                if(attachment->texture&&(!image.format||!depthFormat(*image.format)||
                    (attachment==&framebuffer.stencilImage()&&image.format->external!=GL_DEPTH_STENCIL)))
                    return GL_FRAMEBUFFER_INCOMPLETE_ATTACHMENT;
                inspect(image,attachmentSamples(attachment->renderbuffer));
            }
            for(auto slot=colors.begin();slot!=colors.end();++slot) {
                if(!slot->present())continue;
                const auto& image=attachedImage(framebuffer,GL_COLOR_ATTACHMENT0+GLenum(slot-colors.begin()));
                if(!image.format||image.format->blockBytes||depthFormat(*image.format)||legacyMaskFormat(image.format->external)||
                    image.format->internal==GL_SRGB8||samplingOnlyColorFormat(*image.format)||!image.width||!image.height||
                    (slot->renderbuffer&&!renderbuffers_.at(slot->renderbuffer).initialized))
                    return GL_FRAMEBUFFER_INCOMPLETE_ATTACHMENT;
                if((image.format->floating&&!floatingColorRenderable(image.format->internal))||
                    std::find(colors.begin(),slot,*slot)!=slot)
                    return GL_FRAMEBUFFER_UNSUPPORTED;
                inspect(image,attachmentSamples(slot->renderbuffer));
            }
            if(framebuffer.depth.present()&&framebuffer.stencil.present()&&framebuffer.depth!=framebuffer.stencil)
                return GL_FRAMEBUFFER_UNSUPPORTED;
            if(sampleMismatch)return GL_FRAMEBUFFER_INCOMPLETE_MULTISAMPLE;
            if(sizeMismatch)return incompleteDimensionsWebGL;
        }
        return glCheckFramebufferStatus(target);
    }

    bool legacyDepthStencilCompatible(const Framebuffer& framebuffer) const {
        const auto& depth=framebuffer.depth;
        const auto& stencil=framebuffer.stencil;
        const auto& combined=framebuffer.legacyDepthStencil;
        if((depth.present()&&stencil.present())||(combined.present()&&(depth.present()||stencil.present())))
            return false;
        const auto compatible=[&](const Attachment& attachment,GLenum textureFormat,GLenum renderbufferFormat){
            if(attachment.texture) {
                const auto* format=attachedImage(attachment).format;
                return !format||format->external==textureFormat;
            }
            if(!attachment.renderbuffer)return true;
            const auto& buffer=renderbuffers_.at(attachment.renderbuffer);
            return !buffer.initialized||buffer.internal==renderbufferFormat;
        };
        return compatible(depth,GL_DEPTH_COMPONENT,GL_DEPTH_COMPONENT16)&&
            compatible(stencil,GL_NONE,GL_STENCIL_INDEX8)&&
            compatible(combined,GL_DEPTH_STENCIL,GL_DEPTH_STENCIL);
    }

    bool supportsAnisotropy() {
        if(anisotropyChecked_)return maxAnisotropy_.has_value();
        anisotropyChecked_=true;
        GLint major=0,minor=0;
        glGetIntegerv(GL_MAJOR_VERSION,&major);
        glGetIntegerv(GL_MINOR_VERSION,&minor);
        bool supported=major>4||(major==4&&minor>=6);
        if(!supported) {
            const auto extension=reinterpret_cast<PFNGLGETSTRINGIPROC>(eglGetProcAddress("glGetStringi"));
            GLint count=0;
            glGetIntegerv(GL_NUM_EXTENSIONS,&count);
            for(GLint i=0;extension&&i<count&&!supported;++i) {
                const auto* name=reinterpret_cast<const char*>(extension(GL_EXTENSIONS,GLuint(i)));
                if(!name)continue;
                const std::string_view value(name);
                supported=value=="GL_ARB_texture_filter_anisotropic"||value=="GL_EXT_texture_filter_anisotropic";
            }
        }
        if(supported) {
            GLfloat maximum=0;
            glGetFloatv(maxTextureAnisotropy,&maximum);
            if(glGetError()==GL_NO_ERROR&&std::isfinite(maximum)&&maximum>=2)
                maxAnisotropy_=maximum;
        }
        return maxAnisotropy_.has_value();
    }

    bool supportsCompressedFormats(const std::array<Format,4>& formats,std::optional<bool>& available) {
        if(available)return *available;
        GLint previous=0;
        glGetIntegerv(GL_TEXTURE_BINDING_2D,&previous);
        GLuint texture=0;
        glGenTextures(1,&texture);
        if(!texture) {
            glGetError();
            available=false;
            return false;
        }
        glBindTexture(GL_TEXTURE_2D,texture);
        const ScopedUnpackBuffer unpack;
        const std::uint8_t block[64]{};
        bool supported=true;
        for(const auto& format:formats) {
            glCompressedTexImage2D(GL_TEXTURE_2D,0,format.internal,4,4,0,format.blockBytes,block);
            if(glGetError()!=GL_NO_ERROR) {
                supported=false;
                break;
            }
            GLint compressed=GL_FALSE;
            glGetTexLevelParameteriv(GL_TEXTURE_2D,0,GL_TEXTURE_COMPRESSED,&compressed);
            glCompressedTexSubImage2D(GL_TEXTURE_2D,0,0,0,4,4,format.internal,format.blockBytes,block);
            if(glGetError()!=GL_NO_ERROR||compressed!=GL_TRUE) {
                supported=false;
                break;
            }
            if(&formats==&rgtcFormats||&formats==&bptcFormats) {
                // RGTC and BPTC allow partial blocks at a mip's edge.
                glCompressedTexImage2D(GL_TEXTURE_2D,1,format.internal,6,6,0,4*format.blockBytes,block);
                glCompressedTexSubImage2D(GL_TEXTURE_2D,1,4,4,2,2,format.internal,format.blockBytes,block);
                if(glGetError()!=GL_NO_ERROR) {
                    supported=false;
                    break;
                }
            }
        }
        glBindTexture(GL_TEXTURE_2D,GLuint(previous));
        glDeleteTextures(1,&texture);
        available=supported;
        return supported;
    }

    const Format* enabledCompressedFormat(GLenum internal) const {
        if(s3tcEnabled_)for(const auto& format:s3tcFormats)if(format.internal==internal)return &format;
        if(s3tcSrgbEnabled_)for(const auto& format:s3tcSrgbFormats)if(format.internal==internal)return &format;
        if(rgtcEnabled_)for(const auto& format:rgtcFormats)if(format.internal==internal)return &format;
        if(bptcEnabled_)for(const auto& format:bptcFormats)if(format.internal==internal)return &format;
        return nullptr;
    }

    bool supportsLegacyDepthTexture() {
        if(legacyDepthTextureAvailable_)return *legacyDepthTextureAvailable_;
        GLint previous=0;
        glGetIntegerv(GL_TEXTURE_BINDING_2D,&previous);
        GLuint texture=0;
        glGenTextures(1,&texture);
        bool supported=false;
        if(texture) {
            glBindTexture(GL_TEXTURE_2D,texture);
            // Some core contexts reject the packed upload even though they
            // support depth-only textures and packed renderbuffers.
            const ScopedUnpackBuffer unpack;
            constexpr std::uint32_t initial=0xffffff00u;
            glTexImage2D(GL_TEXTURE_2D,0,GL_DEPTH24_STENCIL8,1,1,0,GL_DEPTH_STENCIL,GL_UNSIGNED_INT_24_8,&initial);
            supported=glGetError()==GL_NO_ERROR;
            glBindTexture(GL_TEXTURE_2D,GLuint(previous));
            glDeleteTextures(1,&texture);
        } else glGetError();
        legacyDepthTextureAvailable_=supported;
        return supported;
    }

    template<class Call>
    static std::optional<GLfloat> anisotropyValue(const Call& call,bool floating) {
        if(floating) {
            double value=0;
            if(!JS_IsNumber(call.value(2))||JS_ToFloat64(call.ctx,&value,call.value(2))||
                !(value>=1&&value<=std::numeric_limits<GLfloat>::max()))return std::nullopt;
            return GLfloat(value);
        }
        const auto value=call.integer(2);
        if(value<1||value>INT32_MAX)return std::nullopt;
        return GLfloat(value);
    }

    bool halfFloatColorFormat(GLenum internal) const {
        return internal==GL_RGBA16F||(legacyWebGL_?internal==GL_RGB16F:internal==GL_R16F||internal==GL_RG16F);
    }

    bool fullFloatColorFormat(GLenum internal) const {
        if(legacyWebGL_)return internal==GL_RGBA32F;
        return halfFloatColorFormat(internal)||internal==GL_R32F||internal==GL_RG32F||
            internal==GL_RGBA32F||internal==GL_R11F_G11F_B10F;
    }

    bool floatingColorRenderable(GLenum internal) const {
        return (floatEnabled_&&fullFloatColorFormat(internal))||
            (halfFloatColorEnabled_&&halfFloatColorFormat(internal));
    }

    bool supportsFloat() {
        if(!floatAvailable_)floatAvailable_=probeFloatColor(false);
        return *floatAvailable_;
    }

    bool supportsHalfFloatColor() {
        if(!halfFloatColorAvailable_)halfFloatColorAvailable_=probeFloatColor(true);
        return *halfFloatColorAvailable_;
    }

    bool probeFloatColor(bool half) const {
        GLint previous=0,previousText=0;
        glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING,&previous);
        glGetIntegerv(GL_TEXTURE_BINDING_2D,&previousText);
        GLint previousBuffer=0;
        glGetIntegerv(GL_RENDERBUFFER_BINDING,&previousBuffer);
        GLuint frame=0,texture=0,buffer=0;
        glGenFramebuffers(1,&frame);glGenTextures(1,&texture);
        if(half||legacyWebGL_)glGenRenderbuffers(1,&buffer);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER,frame);
        glBindTexture(GL_TEXTURE_2D,texture);
        const ScopedUnpackBuffer unpack;
        if(buffer)glBindRenderbuffer(GL_RENDERBUFFER,buffer);
        bool supported=frame&&texture&&(!(half||legacyWebGL_)||buffer);
        for(const auto& format:formats)if(supported&&format.floating&&
            (half?(halfFloatColorFormat(format.internal)&&format.internal!=GL_RGB16F):fullFloatColorFormat(format.internal))) {
            glTexImage2D(GL_TEXTURE_2D,0,GLint(format.internal),2,2,0,format.external,
                half?GL_HALF_FLOAT:GL_FLOAT,nullptr);
            glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,texture,0);
            supported=glCheckFramebufferStatus(GL_DRAW_FRAMEBUFFER)==GL_FRAMEBUFFER_COMPLETE&&glGetError()==GL_NO_ERROR;
            if(supported&&buffer) {
                glRenderbufferStorage(GL_RENDERBUFFER,format.internal,2,2);
                glFramebufferRenderbuffer(GL_DRAW_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_RENDERBUFFER,buffer);
                supported=glCheckFramebufferStatus(GL_DRAW_FRAMEBUFFER)==GL_FRAMEBUFFER_COMPLETE&&glGetError()==GL_NO_ERROR;
            }
        }
        glBindRenderbuffer(GL_RENDERBUFFER,GLuint(previousBuffer));glDeleteRenderbuffers(1,&buffer);
        glBindTexture(GL_TEXTURE_2D,GLuint(previousText));glDeleteTextures(1,&texture);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER,GLuint(previous));glDeleteFramebuffers(1,&frame);
        for(int i=0;i<8&&glGetError()!=GL_NO_ERROR;++i)supported=false;
        return supported;
    }

    template<class Call,class Fail>
    JSValue framebuffer(std::string_view op,const Call& call,const Fail& fail,GLuint screen) {
        if(op=="deleteFramebuffer") {
            if(call.null(0))return JS_UNDEFINED;
            const auto id=call.en(0);
            const auto it=framebuffers_.find(id);
            if(it==framebuffers_.end())return fail(GL_INVALID_OPERATION);
            glDeleteFramebuffers(1,&it->second.name);framebuffers_.erase(it);
            if(draw_==id){draw_=0;glBindFramebuffer(GL_DRAW_FRAMEBUFFER,screen);}
            if(read_==id){read_=0;glBindFramebuffer(GL_READ_FRAMEBUFFER,screen);}
            return JS_TRUE;
        }
        const auto target=call.en(0);
        if(target!=GL_FRAMEBUFFER&&target!=GL_READ_FRAMEBUFFER&&target!=GL_DRAW_FRAMEBUFFER)return fail(GL_INVALID_ENUM);
        if(op=="bindFramebuffer") {
            const auto id=call.null(1)?0:call.en(1);
            if(id&&!framebuffers_.count(id))return fail(GL_INVALID_OPERATION);
            glBindFramebuffer(target,framebufferName(id,screen));
            if(target!=GL_READ_FRAMEBUFFER)draw_=id;
            if(target!=GL_DRAW_FRAMEBUFFER)read_=id;
            return JS_UNDEFINED;
        }
        const auto bound=target==GL_READ_FRAMEBUFFER?read_:draw_;
        if(op=="checkFramebufferStatus")return JS_NewUint32(call.ctx,status(target,bound));
        if(!bound) {
            const auto result=fail(GL_INVALID_OPERATION);
            return op=="getFramebufferAttachmentParameter"?JS_NULL:result;
        }
        const auto attachment=call.en(1);
        const bool color=colorAttachment(attachment);
        const bool depth=attachment==GL_DEPTH_ATTACHMENT||attachment==GL_DEPTH_STENCIL_ATTACHMENT;
        const bool stencil=attachment==GL_STENCIL_ATTACHMENT||attachment==GL_DEPTH_STENCIL_ATTACHMENT;
        if(!color&&!depth&&!stencil) {
            const auto result=fail(GL_INVALID_ENUM);
            return op=="getFramebufferAttachmentParameter"?JS_NULL:result;
        }
        auto& framebuffer=framebuffers_.at(bound);
        if(op=="getFramebufferAttachmentParameter") {
            const auto pname=call.en(2);
            if(pname!=GL_FRAMEBUFFER_ATTACHMENT_COMPONENT_TYPE||(legacyWebGL_&&!legacyFloatingColorEnabled())) {
                fail(GL_INVALID_ENUM);return JS_NULL;
            }
            const auto& image=color?framebuffer.colors[attachment-GL_COLOR_ATTACHMENT0]:
                depth?framebuffer.depthImage():framebuffer.stencilImage();
            if(attachment==GL_DEPTH_STENCIL_ATTACHMENT||!image.present()) {
                fail(GL_INVALID_OPERATION);return JS_NULL;
            }
            GLint value=0;
            glGetFramebufferAttachmentParameteriv(target,attachment,pname,&value);
            if(const auto error=glGetError();error!=GL_NO_ERROR) {
                fail(error);return JS_NULL;
            }
            return JS_NewInt32(call.ctx,value);
        }
        const auto update=[&](const Attachment& image){
            if(color)framebuffer.colors[attachment-GL_COLOR_ATTACHMENT0]=image;
            if(legacyWebGL_&&attachment==GL_DEPTH_STENCIL_ATTACHMENT)framebuffer.legacyDepthStencil=image;
            else {
                if(depth)framebuffer.depth=image;
                if(stencil)framebuffer.stencil=image;
            }
            refreshAttachments(bound,framebuffer,screen);
        };
        if(op=="framebufferRenderbuffer"){
            if(call.en(2)!=GL_RENDERBUFFER)return fail(GL_INVALID_ENUM);
            const auto id=call.null(3)?0:call.en(3);
            const auto it=renderbuffers_.find(id);
            if(id&&it==renderbuffers_.end())return fail(GL_INVALID_OPERATION);
            glFramebufferRenderbuffer(target,attachment,GL_RENDERBUFFER,id?it->second.name:0);
            if(const auto error=glGetError();error!=GL_NO_ERROR)return fail(error);
            update({0,0,id});
            return JS_UNDEFINED;
        }
        if(legacyWebGL_&&(attachment==GL_STENCIL_ATTACHMENT||((depth||stencil)&&!legacyDepthTexture_)))
            return fail(GL_INVALID_ENUM);
        if(call.en(2)!=GL_TEXTURE_2D)return fail(GL_INVALID_ENUM);
        const auto level=call.integer(4);
        if((legacyWebGL_&&level!=0)||!validMipLevel(level))return fail(GL_INVALID_VALUE);
        const auto id=call.null(3)?0:call.en(3);
        const auto it=textures_.find(id);
        if(id&&it==textures_.end())return fail(GL_INVALID_OPERATION);
        glFramebufferTexture2D(target,attachment,GL_TEXTURE_2D,id?it->second.name:0,GLint(level));
        if(const auto error=glGetError();error!=GL_NO_ERROR)return fail(error);
        update(id?Attachment{id,unsigned(level)}:Attachment{});
        return JS_UNDEFINED;
    }

    static const Format* textureFormat(GLenum internal) {
        if(internal==GL_RGB)internal=GL_RGB8;
        if(internal==GL_RGBA)internal=GL_RGBA8;
        for(const auto& format:formats)if(format.internal==internal)return &format;
        return nullptr;
    }

    static const Format* legacyMaskFormat(GLenum external) {
        for(const auto& format:legacyMaskFormats)if(format.external==external)return &format;
        return nullptr;
    }

    static const Format* legacyFloatFormat(GLenum external,GLenum type=GL_FLOAT) {
        const auto& formats=type==GL_HALF_FLOAT?legacyHalfFloatFormats:legacyFloatFormats;
        for(const auto& format:formats)if(format.external==external)return &format;
        return nullptr;
    }

    bool legacyFloatComplete(const Texture& texture) const {
        const auto& base=texture.levels[0];
        if(!base.width||!base.height)return false;
        const bool mipmaps=texture.minFilter!=GL_NEAREST&&texture.minFilter!=GL_LINEAR;
        const bool linear=base.format->uploadType==GL_HALF_FLOAT?legacyHalfFloatLinear_:floatLinear_;
        if(!linear&&(texture.magFilter!=GL_NEAREST||
            (texture.minFilter!=GL_NEAREST&&texture.minFilter!=GL_NEAREST_MIPMAP_NEAREST)))return false;
        if((base.width&(base.width-1))||(base.height&(base.height-1)))
            return !mipmaps&&texture.wrapS==GL_CLAMP_TO_EDGE&&texture.wrapT==GL_CLAMP_TO_EDGE;
        if(mipmaps) {
            auto width=base.width,height=base.height;
            for(std::size_t level=1;width>1||height>1;++level) {
                width=std::max(1,width/2);height=std::max(1,height/2);
                const auto& image=texture.levels[level];
                if(image.format!=base.format||image.width!=width||image.height!=height)return false;
            }
        }
        return true;
    }

    bool incompleteFloatSampling(const Texture& texture,std::size_t unit) const {
        const auto base=texture.effectiveBase();
        if(base>=mipLevelCount)return false;
        const auto* format=texture.levels[base].format;
        if(!format||!format->floating)return false;
        if(legacyWebGL_)return !legacyFloatComplete(texture);
        if(format->uploadType!=GL_FLOAT)return false;
        GLint min=GLint(texture.minFilter),mag=GLint(texture.magFilter);
        if(const auto id=samplerUnits_[unit]) {
            const auto sampler=samplerObjects_.at(id);
            glGetSamplerParameteriv(sampler,GL_TEXTURE_MIN_FILTER,&min);
            glGetSamplerParameteriv(sampler,GL_TEXTURE_MAG_FILTER,&mag);
        }
        return mag!=GL_NEAREST||(min!=GL_NEAREST&&min!=GL_NEAREST_MIPMAP_NEAREST);
    }

    static void expandLegacyMask(std::uint8_t* output,GLenum format,std::uint8_t luminance,std::uint8_t alpha) {
        output[0]=output[1]=output[2]=format==GL_ALPHA?0:luminance;
        output[3]=format==GL_LUMINANCE?255:alpha;
    }

    template<class Component>
    static void writeLegacyFloatPixel(std::uint8_t* output,const Format& format,
        const std::array<Component,4>& components,Component one,bool premultiply=false) {
        auto pixel=components;
        switch(format.external) {
        case GL_ALPHA:pixel={0,0,0,components[0]};break;
        case GL_LUMINANCE:pixel={components[0],components[0],components[0],one};break;
        case GL_LUMINANCE_ALPHA:pixel={components[0],components[0],components[0],components[1]};break;
        case GL_RGB:pixel[3]=one;break;
        default:break;
        }
        if(premultiply&&(format.external==GL_RGBA||format.external==GL_LUMINANCE_ALPHA))
            for(unsigned channel=0;channel<3;++channel)pixel[channel]*=pixel[3];
        const auto channels=legacyMaskFormat(format.external)?4u:format.channels;
        std::memcpy(output,pixel.data(),channels*sizeof(Component));
    }

    static GLfloat floatFromHalf(std::uint16_t half) {
        const auto exponent=(half>>10)&31;
        const auto fraction=half&1023;
        const GLfloat magnitude=exponent==31?
            (fraction?std::numeric_limits<GLfloat>::quiet_NaN():std::numeric_limits<GLfloat>::infinity()):
            exponent?std::ldexp(GLfloat(1024+fraction),exponent-25):std::ldexp(GLfloat(fraction),-24);
        return half&0x8000?-magnitude:magnitude;
    }

    static void applyMipRange(const Texture& texture) {
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_BASE_LEVEL,texture.effectiveBase());
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAX_LEVEL,texture.effectiveMax());
    }

    template<class Call,class Fail>
    JSValue textureParameter(const Texture& texture,const Call& call,const Fail& fail) {
        const auto pname=call.en(1);
        switch(pname) {
        case textureAnisotropy: {
            if(!anisotropyEnabled_)return fail(GL_INVALID_ENUM);
            GLfloat value=0;
            glGetTexParameterfv(GL_TEXTURE_2D,pname,&value);
            if(const auto error=glGetError();error!=GL_NO_ERROR)return fail(error);
            return JS_NewFloat64(call.ctx,value);
        }
        case GL_TEXTURE_IMMUTABLE_FORMAT:return JS_NewBool(call.ctx,texture.immutableLevels!=0);
        case GL_TEXTURE_IMMUTABLE_LEVELS:return JS_NewInt32(call.ctx,texture.immutableLevels);
        case GL_TEXTURE_BASE_LEVEL:return JS_NewInt32(call.ctx,texture.baseLevel);
        case GL_TEXTURE_MAX_LEVEL:return JS_NewInt32(call.ctx,texture.maxLevel);
        case GL_TEXTURE_MIN_FILTER:case GL_TEXTURE_MAG_FILTER:
        case GL_TEXTURE_WRAP_S:case GL_TEXTURE_WRAP_T:
        case GL_TEXTURE_COMPARE_MODE:case GL_TEXTURE_COMPARE_FUNC: {
            GLint value=0;
            glGetTexParameteriv(GL_TEXTURE_2D,pname,&value);
            if(const auto error=glGetError();error!=GL_NO_ERROR)return fail(error);
            return JS_NewInt32(call.ctx,value);
        }
        default:return fail(GL_INVALID_ENUM);
        }
    }

    PFNGLTEXSTORAGE2DPROC nativeTextureStorage() {
        if(storageSupportChecked_)return nativeStorage_;
        storageSupportChecked_=true;
        GLint major=0,minor=0;
        glGetIntegerv(GL_MAJOR_VERSION,&major);
        glGetIntegerv(GL_MINOR_VERSION,&minor);
        bool supported=major>4||(major==4&&minor>=2);
        if(!supported) {
            GLint count=0;
            glGetIntegerv(GL_NUM_EXTENSIONS,&count);
            const auto extension=reinterpret_cast<PFNGLGETSTRINGIPROC>(eglGetProcAddress("glGetStringi"));
            for(GLint i=0;extension&&i<count&&!supported;++i) {
                const auto* name=reinterpret_cast<const char*>(extension(GL_EXTENSIONS,GLuint(i)));
                supported=name&&std::string_view(name)=="GL_ARB_texture_storage";
            }
        }
        if(supported)nativeStorage_=reinterpret_cast<PFNGLTEXSTORAGE2DPROC>(eglGetProcAddress("glTexStorage2D"));
        return nativeStorage_;
    }

    void setUnpack(GLint alignment,GLint rowLength,GLint skipRows,GLint skipPixels) const {
        glPixelStorei(GL_UNPACK_ALIGNMENT,alignment);
        glPixelStorei(GL_UNPACK_ROW_LENGTH,rowLength);
        glPixelStorei(GL_UNPACK_SKIP_ROWS,skipRows);
        glPixelStorei(GL_UNPACK_SKIP_PIXELS,skipPixels);
    }

    void rebindTexture(Id id,GLuint name,GLuint screen) {
        for(std::size_t unit=0;unit<units_.size();++unit) {
            if(units_[unit]!=id)continue;
            glActiveTexture(GL_TEXTURE0+GLenum(unit));
            glBindTexture(GL_TEXTURE_2D,name);
        }
        glActiveTexture(GL_TEXTURE0+GLenum(active_));
        for(const auto& entry:framebuffers_) {
            const auto& framebuffer=entry.second;
            bool bound=false;
            eachAttachment(framebuffer,[&](GLenum point,const Attachment& attachment){
                if(attachment.texture!=id)return;
                if(!bound)glBindFramebuffer(GL_DRAW_FRAMEBUFFER,framebuffer.name);
                bound=true;
                glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER,point,GL_TEXTURE_2D,name,GLint(attachment.level));
            });
        }
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER,framebufferName(draw_,screen));
    }

    template<class Call,class Fail>
    JSValue storage(Id id,Texture& texture,const Call& call,const Fail& fail,GLuint screen) {
        if(texture.immutableLevels)return fail(GL_INVALID_OPERATION);
        const auto count=call.integer(1),width=call.integer(3),height=call.integer(4);
        const auto maximum=maxTextureSize();
        if(count<1||width<1||height<1||width>maximum||height>maximum)return fail(GL_INVALID_VALUE);
        if(count>mipLevelCount||(std::max(width,height)>>(count-1))==0)return fail(GL_INVALID_OPERATION);
        const auto internal=call.en(2);
        const auto* format=textureFormat(internal);
        if(!format&&!legacyWebGL_)format=enabledCompressedFormat(internal);
        if(!format||format->internal!=internal)return fail(GL_INVALID_ENUM);
        if(format->blockBytes&&(width%4||height%4))return fail(GL_INVALID_OPERATION);

        Texture next=texture;
        next.name=0;
        next.levels={};
        next.bytes=0;
        next.immutableLevels=int(count);
        for(int level=0;level<count;++level) {
            auto& image=next.levels[level];
            image={std::max(1,int(width)>>level),std::max(1,int(height)>>level),format};
            next.bytes+=image.bytes();
        }
        const auto live=textureBytes_-texture.bytes;
        if(next.bytes>textureBudget-live)return fail(GL_OUT_OF_MEMORY);
        std::vector<std::uint8_t> zero;
        try { zero.resize(next.levels[0].bytes());initializeUpload(zero,*format,format->uploadType); }
        catch(const std::bad_alloc&) {return fail(GL_OUT_OF_MEMORY);}

        // A replacement name keeps the original images intact if allocation fails.
        constexpr GLenum parameters[]{GL_TEXTURE_MIN_FILTER,GL_TEXTURE_MAG_FILTER,GL_TEXTURE_WRAP_S,GL_TEXTURE_WRAP_T,
            GL_TEXTURE_COMPARE_MODE,GL_TEXTURE_COMPARE_FUNC};
        GLint values[std::size(parameters)]{};
        for(std::size_t i=0;i<std::size(parameters);++i)glGetTexParameteriv(GL_TEXTURE_2D,parameters[i],&values[i]);
        GLfloat anisotropy=1;
        if(anisotropyEnabled_)glGetTexParameterfv(GL_TEXTURE_2D,textureAnisotropy,&anisotropy);
        const auto allocate=nativeTextureStorage();
        glGenTextures(1,&next.name);
        if(!next.name)return fail(GL_OUT_OF_MEMORY);
        const auto discard=[&](GLenum error){
            glBindTexture(GL_TEXTURE_2D,texture.name);
            glDeleteTextures(1,&next.name);
            return fail(error);
        };
        glBindTexture(GL_TEXTURE_2D,next.name);
        if(allocate)allocate(GL_TEXTURE_2D,GLsizei(count),internal,GLsizei(width),GLsizei(height));
        if(const auto error=glGetError();error!=GL_NO_ERROR)return discard(error);
        const ScopedUnpackBuffer unpack;
        setUnpack(1,0,0,0);
        GLenum error=GL_NO_ERROR;
        for(int level=0;level<count&&error==GL_NO_ERROR;++level) {
            const auto& image=next.levels[level];
            if(format->blockBytes) {
                const auto bytes=GLsizei(image.bytes());
                if(allocate)glCompressedTexSubImage2D(GL_TEXTURE_2D,level,0,0,image.width,image.height,internal,bytes,zero.data());
                else glCompressedTexImage2D(GL_TEXTURE_2D,level,internal,image.width,image.height,0,bytes,zero.data());
            } else if(allocate)glTexSubImage2D(GL_TEXTURE_2D,level,0,0,image.width,image.height,format->external,format->uploadType,zero.data());
            else glTexImage2D(GL_TEXTURE_2D,level,GLint(internal),image.width,image.height,0,format->external,format->uploadType,zero.data());
            error=glGetError();
        }
        setUnpack(alignment_,rowLength_,skipRows_,skipPixels_);
        if(error!=GL_NO_ERROR)return discard(error);
        for(std::size_t i=0;i<std::size(parameters);++i)glTexParameteri(GL_TEXTURE_2D,parameters[i],values[i]);
        if(anisotropyEnabled_)glTexParameterf(GL_TEXTURE_2D,textureAnisotropy,anisotropy);
        applyMipRange(next);
        if((error=glGetError())!=GL_NO_ERROR)return discard(error);
        rebindTexture(id,next.name,screen);
        if((error=glGetError())!=GL_NO_ERROR) {
            rebindTexture(id,texture.name,screen);
            return discard(error);
        }
        glDeleteTextures(1,&texture.name);
        texture=next;
        textureBytes_=live+next.bytes;
        return JS_UNDEFINED;
    }

    static bool integerFormat(const Format& format) {
        return format.external==GL_RED_INTEGER||format.external==GL_RG_INTEGER||
            format.external==GL_RGB_INTEGER||format.external==GL_RGBA_INTEGER;
    }
    static bool signedNormalizedFormat(GLenum internal) {
        return internal>=GL_R8_SNORM&&internal<=GL_RGBA8_SNORM;
    }
    static bool samplingOnlyColorFormat(const Format& format) {
        return format.external==GL_RGB_INTEGER||signedNormalizedFormat(format.internal);
    }
    static GLenum blitColorType(const Format& format) {
        if(!integerFormat(format))return GL_FLOAT;
        return signedInteger(format)?GL_INT:GL_UNSIGNED_INT;
    }
    static bool signedInteger(const Format& format) {
        return format.uploadType==GL_BYTE||format.uploadType==GL_SHORT||format.uploadType==GL_INT;
    }
    static bool depthFormat(const Format& format) {
        return unsizedDepthFormat(format.external);
    }
    static bool color10Format(GLenum internal) {
        return internal==GL_RGB10_A2||internal==GL_RGB10_A2UI;
    }
    static bool unsizedDepthFormat(GLenum format) {
        return format==GL_DEPTH_COMPONENT||format==GL_DEPTH_STENCIL;
    }
    static bool compatibleSampler(GLenum sampler,const Format& format,bool compare) {
        if(sampler==GL_SAMPLER_2D_SHADOW)return depthFormat(format)&&compare;
        if(depthFormat(format))return sampler==GL_SAMPLER_2D&&!compare;
        if(sampler==GL_INT_SAMPLER_2D)return integerFormat(format)&&signedInteger(format);
        if(sampler==GL_UNSIGNED_INT_SAMPLER_2D)return integerFormat(format)&&!signedInteger(format);
        return sampler==GL_SAMPLER_2D&&!integerFormat(format);
    }
    static GLenum packedColorFormat(GLenum type) {
        switch(type) {
        case GL_UNSIGNED_SHORT_5_6_5:return GL_RGB565;
        case GL_UNSIGNED_SHORT_4_4_4_4:return GL_RGBA4;
        case GL_UNSIGNED_SHORT_5_5_5_1:return GL_RGB5_A1;
        default:return 0;
        }
    }
    static std::uint16_t packColor16(GLenum type,const std::uint8_t* rgba,bool premultiply) {
        const auto color=[&](unsigned channel) -> unsigned {
            return premultiply?(unsigned(rgba[channel])*rgba[3]+127)/255:rgba[channel];
        };
        const auto r=color(0),g=color(1),b=color(2);
        if(type==GL_UNSIGNED_SHORT_5_6_5)
            return std::uint16_t(((r>>3)<<11)|((g>>2)<<5)|(b>>3));
        if(type==GL_UNSIGNED_SHORT_4_4_4_4)
            return std::uint16_t(((r>>4)<<12)|((g>>4)<<8)|((b>>4)<<4)|(rgba[3]>>4));
        return std::uint16_t(((r>>3)<<11)|((g>>3)<<6)|((b>>3)<<1)|(rgba[3]>>7));
    }
    static std::uint32_t packColor10(const std::uint8_t* rgba,bool premultiply) {
        const auto channel=[&](unsigned i) -> std::uint32_t {
            // Quantize after premultiplication so all 10 channel bits are usable.
            if(premultiply)return (std::uint32_t(rgba[i])*rgba[3]*1023+32512)/65025;
            return (std::uint32_t(rgba[i])*1023+127)/255;
        };
        return channel(0)|(channel(1)<<10)|(channel(2)<<20)|(((std::uint32_t(rgba[3])*3+127)/255)<<30);
    }
    bool compatibleOutputs(const Framebuffer* framebuffer,const WebGLFragmentOutputs& outputs) const {
        using Output=WebGLFragmentOutput;
        if(!framebuffer)return defaultDraw_==GL_NONE||outputs[0]==Output::floating;
        for(std::size_t index=0;index<framebuffer->drawBuffers.size();++index) {
            const auto buffer=attachedBuffer(*framebuffer,framebuffer->drawBuffers[index]);
            if(buffer==GL_NONE)continue;
            const auto* format=attachedImage(*framebuffer,buffer).format;
            if(!format)return false;
            const auto expected=!integerFormat(*format)?Output::floating:
                signedInteger(*format)?Output::signedInteger:Output::unsignedInteger;
            if(outputs[index]!=expected)return false;
        }
        return true;
    }
    static std::size_t elementBytes(GLenum type) {
        switch(type) {
        case GL_BYTE:case GL_UNSIGNED_BYTE:return 1;
        case GL_SHORT:case GL_UNSIGNED_SHORT:case GL_HALF_FLOAT:
        case GL_UNSIGNED_SHORT_5_6_5:case GL_UNSIGNED_SHORT_4_4_4_4:case GL_UNSIGNED_SHORT_5_5_5_1:return 2;
        case GL_FLOAT_32_UNSIGNED_INT_24_8_REV:return 8;
        default:return 4;
        }
    }
    static bool compatibleView(GLenum type,int viewType) {
        switch(type) {
        case GL_BYTE:return viewType==JS_TYPED_ARRAY_INT8;
        case GL_UNSIGNED_BYTE:return viewType==JS_TYPED_ARRAY_UINT8||viewType==JS_TYPED_ARRAY_UINT8C;
        case GL_SHORT:return viewType==JS_TYPED_ARRAY_INT16;
        case GL_UNSIGNED_SHORT:case GL_HALF_FLOAT:return viewType==JS_TYPED_ARRAY_UINT16;
        case GL_INT:return viewType==JS_TYPED_ARRAY_INT32;
        case GL_UNSIGNED_SHORT_5_6_5:case GL_UNSIGNED_SHORT_4_4_4_4:case GL_UNSIGNED_SHORT_5_5_5_1:
            return viewType==JS_TYPED_ARRAY_UINT16;
        case GL_UNSIGNED_INT:case GL_UNSIGNED_INT_2_10_10_10_REV:case GL_UNSIGNED_INT_10F_11F_11F_REV:
        case GL_UNSIGNED_INT_5_9_9_9_REV:case GL_UNSIGNED_INT_24_8:
            return viewType==JS_TYPED_ARRAY_UINT32;
        case GL_FLOAT:return viewType==JS_TYPED_ARRAY_FLOAT32;
        default:return false;
        }
    }
    static void initializeUpload(std::vector<std::uint8_t>& data,const Format& format,GLenum type) {
        if(format.internal==GL_COMPRESSED_RGBA_BPTC_UNORM||format.internal==GL_COMPRESSED_SRGB_ALPHA_BPTC_UNORM) {
            // BC7 mode 6 encodes transparent black with both endpoints and all indices zero.
            for(std::size_t i=0;i<data.size();i+=format.blockBytes)data[i]=0x40;
        }
        if(!depthFormat(format))return;
        if(type==GL_UNSIGNED_SHORT||type==GL_UNSIGNED_INT){
            std::fill(data.begin(),data.end(),0xff);
            return;
        }
        const auto bytes=elementBytes(type);
        constexpr std::uint32_t depth24=0xffffff00u;
        constexpr float depth32=1.0f;
        const void* depth=type==GL_UNSIGNED_INT_24_8?static_cast<const void*>(&depth24):&depth32;
        for(std::size_t i=0;i<data.size();i+=bytes)std::memcpy(data.data()+i,depth,4);
    }

    template<class Call,class Bytes,class Fail>
    JSValue readPixels(const Call& call,const Fail& fail,std::optional<std::size_t> packSize) {
        if(call.count!=7)return fail(GL_INVALID_VALUE);
        const auto x=call.integer(0),y=call.integer(1),width=call.integer(2),height=call.integer(3);
        if(x<INT32_MIN||x>INT32_MAX||y<INT32_MIN||y>INT32_MAX||
            width<0||height<0||width>4096||height>4096)return fail(GL_INVALID_VALUE);
        if(status(GL_READ_FRAMEBUFFER,read_)!=GL_FRAMEBUFFER_COMPLETE)return fail(GL_INVALID_FRAMEBUFFER_OPERATION);
        if(framebufferSamples(read_))return fail(GL_INVALID_OPERATION);
        const auto color=readColor();
        if(!color)return fail(GL_INVALID_OPERATION);
        const auto& [sourceWidth,sourceHeight,texture]=color->image;
        const auto format=call.en(4),type=call.en(5);
        const bool integer=texture&&integerFormat(*texture);
        const GLenum expectedFormat=integer?GL_RGBA_INTEGER:GL_RGBA;
        const GLenum expectedType=integer?(signedInteger(*texture)?GL_INT:GL_UNSIGNED_INT):
            texture&&texture->floating?GL_FLOAT:GL_UNSIGNED_BYTE;
        if(format!=expectedFormat||type!=expectedType)return fail(GL_INVALID_OPERATION);
        const auto componentBytes=elementBytes(type);
        const bool numeric=JS_IsNumber(call.value(6));
        if(numeric!=packSize.has_value())return fail(GL_INVALID_OPERATION);
        Bytes destination{call.ctx};
        std::size_t available=0;
        void* output=nullptr;
        if(numeric) {
            const auto offset=call.integer(6);
            if(offset<0)return fail(GL_INVALID_VALUE);
            if(std::uint64_t(offset)>*packSize||offset%componentBytes)return fail(GL_INVALID_OPERATION);
            available=*packSize-std::size_t(offset);
            output=reinterpret_cast<void*>(std::uintptr_t(offset));
        } else {
            if(!compatibleView(type,JS_GetTypedArrayType(call.value(6))))return fail(GL_INVALID_OPERATION);
            if(!destination.read(call.value(6)))return JS_HasException(call.ctx)?JS_EXCEPTION:fail(GL_INVALID_OPERATION);
            output=destination.data;
            available=destination.size;
        }
        const auto pixelSize=4*componentBytes;
        const auto columns=packRowLength_?packRowLength_:width;
        if(packSkipPixels_+width>columns)return fail(GL_INVALID_OPERATION);
        const auto stride=(std::size_t(columns)*pixelSize+packAlignment_-1)&~std::size_t(packAlignment_-1);
        const auto needed=width&&height?(std::size_t(packSkipRows_)+height-1)*stride+
            (std::size_t(packSkipPixels_)+width)*pixelSize:0;
        if(needed>available)return fail(GL_INVALID_OPERATION);
        if(needed>textureBudget)return fail(GL_OUT_OF_MEMORY);
        const auto left=std::max<std::int64_t>(x,0),bottom=std::max<std::int64_t>(y,0);
        const auto right=std::min<std::int64_t>(x+width,sourceWidth),top=std::min<std::int64_t>(y+height,sourceHeight);
        if(left>=right||bottom>=top)return JS_UNDEFINED;
        // Clip the GL read so bytes outside the framebuffer are left intact.
        glPixelStorei(GL_PACK_ROW_LENGTH,GLint(columns));
        glPixelStorei(GL_PACK_SKIP_ROWS,GLint(packSkipRows_+bottom-y));
        glPixelStorei(GL_PACK_SKIP_PIXELS,GLint(packSkipPixels_+left-x));
        glReadPixels(GLint(left),GLint(bottom),GLsizei(right-left),GLsizei(top-bottom),format,type,output);
        glPixelStorei(GL_PACK_ROW_LENGTH,packRowLength_);
        glPixelStorei(GL_PACK_SKIP_ROWS,packSkipRows_);
        glPixelStorei(GL_PACK_SKIP_PIXELS,packSkipPixels_);
        return JS_UNDEFINED;
    }

    static bool copyFormatsCompatible(const Format& source,const Format& destination) {
        if(depthFormat(source)||depthFormat(destination))return false;
        if(signedNormalizedFormat(source.internal)||signedNormalizedFormat(destination.internal))return false;
        if(legacyMaskFormat(source.external)||legacyMaskFormat(destination.external))return false;
        if(source.internal==destination.internal)return true;
        if(color10Format(source.internal)||color10Format(destination.internal))return false;
        if(source.internal==GL_R11F_G11F_B10F||destination.internal==GL_R11F_G11F_B10F||
            source.internal==GL_RGB9_E5||destination.internal==GL_RGB9_E5)return false;
        return source.floating==destination.floating&&blitColorType(source)==blitColorType(destination)&&
            source.channels>=destination.channels&&elementBytes(source.uploadType)==elementBytes(destination.uploadType);
    }

    template<class Call,class Fail>
    JSValue copyImage(bool sub,Id id,Texture& texture,const Call& call,const Fail& fail) {
        if(!sub&&texture.immutableLevels)return fail(GL_INVALID_OPERATION);
        const auto level=call.integer(1);
        if(call.count!=8||!validMipLevel(level))return fail(GL_INVALID_VALUE);
        auto& current=texture.levels[level];
        if(legacyWebGL_&&!sub&&unsizedDepthFormat(call.en(2)))
            return fail(legacyDepthTexture_?GL_INVALID_OPERATION:GL_INVALID_ENUM);
        if(legacyWebGL_&&sub&&current.format&&(depthFormat(*current.format)||current.format->floating))
            return fail(GL_INVALID_OPERATION);
        const auto x=call.integer(sub?4:3),y=call.integer(sub?5:4);
        const auto width=call.integer(sub?6:5),height=call.integer(sub?7:6);
        const auto dstX=sub?call.integer(2):0,dstY=sub?call.integer(3):0;
        const auto max=maxTextureSize()>>level;
        if(x<INT32_MIN||x>INT32_MAX||y<INT32_MIN||y>INT32_MAX||
            width<0||height<0||width>max||height>max||dstX<0||dstY<0||
            (!sub&&call.integer(7)!=0))return fail(GL_INVALID_VALUE);
        if(sub&&(!current.format||current.format->blockBytes))return fail(GL_INVALID_OPERATION);
        if(sub&&(dstX+width>current.width||dstY+height>current.height))return fail(GL_INVALID_VALUE);
        const auto* format=sub?current.format:textureFormat(call.en(2));
        if(!format||(legacyWebGL_&&(color10Format(format->internal)||samplingOnlyColorFormat(*format))))
            return fail(GL_INVALID_ENUM);
        if(status(GL_READ_FRAMEBUFFER,read_)!=GL_FRAMEBUFFER_COMPLETE)return fail(GL_INVALID_FRAMEBUFFER_OPERATION);
        if(framebufferSamples(read_))return fail(GL_INVALID_OPERATION);
        const auto source=readColor();
        if(!source||source->attachment==Attachment{id,unsigned(level)}||
            !copyFormatsCompatible(*source->image.format,*format))return fail(GL_INVALID_OPERATION);
        const Image replacement{int(width),int(height),format};
        const auto live=textureBytes_-current.bytes();
        if(!sub&&replacement.bytes()>textureBudget-live)return fail(GL_OUT_OF_MEMORY);

        const auto left=std::max<std::int64_t>(x,0),bottom=std::max<std::int64_t>(y,0);
        const auto right=std::min<std::int64_t>(x+width,source->image.width);
        const auto top=std::min<std::int64_t>(y+height,source->image.height);
        const bool whollyInside=width&&height&&left==x&&bottom==y&&right==x+width&&top==y+height;
        if(!sub) {
            if(whollyInside) {
                glCopyTexImage2D(GL_TEXTURE_2D,GLint(level),format->internal,
                    GLint(x),GLint(y),GLsizei(width),GLsizei(height),0);
            } else {
                // Out-of-bounds texels in a new image must start at zero.
                std::vector<std::uint8_t> zero(replacement.bytes());
                const ScopedUnpackBuffer unpack;
                setUnpack(1,0,0,0);
                glTexImage2D(GL_TEXTURE_2D,GLint(level),GLint(format->internal),
                    GLsizei(width),GLsizei(height),0,format->external,format->uploadType,zero.data());
                setUnpack(alignment_,rowLength_,skipRows_,skipPixels_);
            }
            if(const auto error=glGetError();error!=GL_NO_ERROR)return fail(error);
            texture.bytes=texture.bytes-current.bytes()+replacement.bytes();
            current=replacement;
            textureBytes_=live+replacement.bytes();
        }
        if((sub||!whollyInside)&&left<right&&bottom<top) {
            glCopyTexSubImage2D(GL_TEXTURE_2D,GLint(level),GLint(dstX+left-x),GLint(dstY+bottom-y),
                GLint(left),GLint(bottom),GLsizei(right-left),GLsizei(top-bottom));
        }
        return JS_UNDEFINED;
    }

    static bool validCompressedDimension(int dimension,int level,bool srgb) {
        if(srgb)return dimension%4==0||(level>0&&dimension<=2);
        return ((dimension<<level)%4)==0;
    }

    template<class Call,class Bytes,class Fail>
    JSValue compressedImage(bool sub,Texture& texture,const Format& format,const Call& call,const Fail& fail,
        std::optional<std::size_t> unpackSize) {
        if(!sub&&texture.immutableLevels)return fail(GL_INVALID_OPERATION);
        const int dataIndex=sub?7:6;
        const auto data=call.value(dataIndex);
        const bool fromBuffer=!legacyWebGL_&&JS_IsNumber(data);
        if(fromBuffer!=unpackSize.has_value())return fail(GL_INVALID_OPERATION);
        const auto level=call.integer(1);
        if(call.count!=dataIndex+1+int(fromBuffer)||!validMipLevel(level))return fail(GL_INVALID_VALUE);
        const auto width=call.integer(sub?4:3),height=call.integer(sub?5:4);
        const auto x=sub?call.integer(2):0,y=sub?call.integer(3):0;
        const auto max=maxTextureSize()>>level;
        if(width<0||height<0||width>max||height>max||x<0||y<0||
            (!sub&&call.integer(5)!=0))return fail(GL_INVALID_VALUE);

        auto& current=texture.levels[level];
        const bool allowsPartialEdges=
            (format.internal>=rgtcFormats.front().internal&&format.internal<=rgtcFormats.back().internal)||
            (format.internal>=bptcFormats.front().internal&&format.internal<=bptcFormats.back().internal);
        if(sub) {
            if(current.format!=&format)return fail(GL_INVALID_OPERATION);
            if(x>current.width-width||y>current.height-height)return fail(GL_INVALID_VALUE);
            const bool fullWidth=allowsPartialEdges?x+width==current.width:width==current.width;
            const bool fullHeight=allowsPartialEdges?y+height==current.height:height==current.height;
            if(x%4||y%4||(width%4&&!fullWidth)||(height%4&&!fullHeight)||
                (allowsPartialEdges&&(!validCompressedDimension(int(width),int(level),false)||
                    !validCompressedDimension(int(height),int(level),false))))
                return fail(GL_INVALID_OPERATION);
        } else {
            const bool srgb=format.internal>=s3tcSrgbFormats.front().internal&&
                format.internal<=s3tcSrgbFormats.back().internal;
            if(!validCompressedDimension(int(width),int(level),srgb)||
                !validCompressedDimension(int(height),int(level),srgb))return fail(GL_INVALID_OPERATION);
        }

        Bytes source{call.ctx};
        const auto bytes=compressedBytes(int(width),int(height),format.blockBytes);
        const void* input=nullptr;
        if(fromBuffer) {
            const auto imageSize=call.integer(dataIndex),offset=call.integer(dataIndex+1);
            if(imageSize<0||imageSize>INT32_MAX||offset<0||std::uint64_t(imageSize)!=bytes)
                return fail(GL_INVALID_VALUE);
            if(std::uint64_t(offset)>*unpackSize||bytes>*unpackSize-std::size_t(offset))
                return fail(GL_INVALID_OPERATION);
            input=reinterpret_cast<const void*>(std::uintptr_t(offset));
        } else {
            if(JS_GetTypedArrayType(data)<0)return fail(GL_INVALID_VALUE);
            if(!source.read(data))return JS_HasException(call.ctx)?JS_EXCEPTION:fail(GL_INVALID_VALUE);
            if(source.size!=bytes)return fail(GL_INVALID_VALUE);
            input=source.data;
        }

        const auto live=textureBytes_-current.bytes();
        if(!sub&&bytes>textureBudget-live)return fail(GL_OUT_OF_MEMORY);
        if(sub) {
            if(!width||!height)return JS_UNDEFINED;
            glCompressedTexSubImage2D(GL_TEXTURE_2D,GLint(level),GLint(x),GLint(y),
                GLsizei(width),GLsizei(height),format.internal,GLsizei(bytes),input);
        } else {
            glCompressedTexImage2D(GL_TEXTURE_2D,GLint(level),format.internal,GLsizei(width),
                GLsizei(height),0,GLsizei(bytes),input);
        }
        if(const auto error=glGetError();error!=GL_NO_ERROR)return fail(error);
        if(!sub) {
            texture.bytes=texture.bytes-current.bytes()+bytes;
            current={int(width),int(height),&format};
            textureBytes_=live+bytes;
        }
        return JS_UNDEFINED;
    }

    template<class Call,class Bytes,class Fail>
    JSValue image(bool sub,bool dom,Texture& texture,const Call& call,const Fail& fail,
        std::optional<std::size_t> unpackSize,const Canvas* video) {
        if(!sub&&texture.immutableLevels)return fail(GL_INVALID_OPERATION);
        const auto level=call.integer(1);
        const bool bitmap=dom&&call.count==12&&JS_IsBool(call.value(11))&&!video;
        if(!bitmap&&call.count!=(dom?11:9))return fail(GL_INVALID_VALUE);
        const auto internal=sub?0:call.en(2);
        const auto external=call.en(6),requestedType=call.en(7);
        const bool legacyHalf=legacyWebGL_&&requestedType==halfFloatOES;
        if((requestedType==halfFloatOES&&(!legacyHalf||!legacyHalfFloatTexture_))||
            (legacyWebGL_&&requestedType==GL_HALF_FLOAT))return fail(GL_INVALID_ENUM);
        const auto type=legacyHalf?GL_HALF_FLOAT:requestedType;
        const bool packedHdr=type==GL_UNSIGNED_INT_10F_11F_11F_REV||type==GL_UNSIGNED_INT_5_9_9_9_REV;
        if(legacyWebGL_&&(packedHdr||type==GL_UNSIGNED_INT_2_10_10_10_REV))return fail(GL_INVALID_ENUM);
        const bool legacyFloat=legacyWebGL_&&(type==GL_FLOAT||legacyHalf);
        if(legacyFloat&&!legacyHalf&&!legacyFloatTexture_)return fail(GL_INVALID_ENUM);
        const auto packedColor=packedColorFormat(type);
        GLenum nativeInternal=internal;
        if(packedColor&&internal==external&&(internal==GL_RGB||internal==GL_RGBA))
            nativeInternal=packedColor;
        if(legacyWebGL_) {
            const bool unsizedDepth=unsizedDepthFormat(internal)||unsizedDepthFormat(external);
            const bool depthType=type==GL_UNSIGNED_SHORT||type==GL_UNSIGNED_INT||type==GL_UNSIGNED_INT_24_8;
            if(!legacyDepthTexture_&&(unsizedDepth||depthType))return fail(GL_INVALID_ENUM);
            if(unsizedDepth||depthType) {
                if(sub||dom||internal!=external||!call.null(8)||level!=0)return fail(GL_INVALID_OPERATION);
                if(internal==GL_DEPTH_COMPONENT&&(type==GL_UNSIGNED_SHORT||type==GL_UNSIGNED_INT))
                    nativeInternal=type==GL_UNSIGNED_SHORT?GL_DEPTH_COMPONENT16:GL_DEPTH_COMPONENT24;
                else if(internal==GL_DEPTH_STENCIL&&type==GL_UNSIGNED_INT_24_8)
                    nativeInternal=GL_DEPTH24_STENCIL8;
                else return fail(GL_INVALID_OPERATION);
            }
        }
        if(!validMipLevel(level))return fail(GL_INVALID_VALUE);
        auto& current=texture.levels[level];
        const auto width=call.integer(sub?4:3),height=call.integer(sub?5:4);
        const auto x=sub?call.integer(2):0,y=sub?call.integer(3):0;
        const auto max=maxTextureSize()>>level;
        if(width<0||height<0||width>max||height>max||x<0||y<0||(!sub&&call.integer(5)!=0))return fail(GL_INVALID_VALUE);
        if(sub&&(!current.format||current.format->blockBytes))return fail(GL_INVALID_OPERATION);
        if(sub&&(x+width>current.width||y+height>current.height))return fail(GL_INVALID_VALUE);
        const auto* mask=legacyWebGL_?legacyMaskFormat(external):nullptr;
        const auto* format=sub?current.format:
            legacyFloat?(internal==external?legacyFloatFormat(external,type):nullptr):
            mask&&internal==external?mask:textureFormat(nativeInternal);
        if(!format||format->external!=external)return fail(GL_INVALID_OPERATION);
        if(legacyWebGL_&&samplingOnlyColorFormat(*format))return fail(GL_INVALID_ENUM);
        if(legacyWebGL_&&format->floating!=legacyFloat)return fail(GL_INVALID_OPERATION);
        if(legacyFloat&&format->uploadType!=type)return fail(GL_INVALID_OPERATION);
        const bool packedFloat=packedHdr&&format->uploadType==type;
        const bool packedColor32=type==GL_UNSIGNED_INT_2_10_10_10_REV&&
            (format->uploadType==type||format->internal==GL_RGB5_A1);
        const bool byteToPacked=!legacyWebGL_&&type==GL_UNSIGNED_BYTE&&packedColorFormat(format->uploadType);
        const bool packed=packedColor||packedFloat||packedColor32;
        const bool depth16Int=format->internal==GL_DEPTH_COMPONENT16&&type==GL_UNSIGNED_INT;
        const bool floatType=type==GL_FLOAT||(type==GL_HALF_FLOAT&&format->uploadType!=GL_FLOAT)||packedFloat;
        if((!format->floating&&type!=format->uploadType&&!depth16Int&&!byteToPacked&&!packedColor32)||
            (format->floating&&!floatType))return fail(GL_INVALID_OPERATION);
        const auto componentBytes=elementBytes(type);
        const auto pixelSize=componentBytes*(packed?1u:format->channels);
        const bool numeric=JS_IsNumber(call.value(8));
        if(numeric!=unpackSize.has_value())return fail(GL_INVALID_OPERATION);
        if(numeric&&(mask||flipUnpack_||premultiplyUnpack_))return fail(GL_INVALID_OPERATION);
        const Image replacement{int(width),int(height),format};
        const auto live=textureBytes_-current.bytes();
        if(!sub&&replacement.bytes()>textureBudget-live)return fail(GL_OUT_OF_MEMORY);
        Bytes source{call.ctx};
        std::vector<std::uint8_t> staging;
        GLint stagingRowLength=0;
        const void* input=nullptr;
        const bool allocate=call.null(8);
        const bool convertHalf=legacyHalf&&(dom||(!allocate&&premultiplyUnpack_&&
            (external==GL_RGBA||external==GL_LUMINANCE_ALPHA)));
        const bool floatSource=dom&&!legacyFloat&&format->floating;
        const GLenum uploadType=convertHalf||floatSource?GL_FLOAT:type;
        const auto stagingPixelSize=(mask?4u:packed&&!floatSource?1u:format->channels)*elementBytes(uploadType);
        const auto stagingBytes=std::size_t(width)*height*stagingPixelSize;
        if(dom) {
            const bool color10=packedColor32&&format->internal==GL_RGB10_A2;
            if((type!=GL_UNSIGNED_BYTE&&!packedColor&&!color10&&!legacyFloat&&!floatSource)||
                (floatSource&&type==GL_UNSIGNED_INT_5_9_9_9_REV)||
                (integerFormat(*format)&&(legacyWebGL_||type!=GL_UNSIGNED_BYTE))||depthFormat(*format))
                return fail(GL_INVALID_OPERATION);
            if(floatSource&&stagingBytes>textureBudget)return fail(GL_OUT_OF_MEMORY);
            const auto sourceWidth=call.integer(9),sourceHeight=call.integer(10);
            if(sourceWidth<=0||sourceHeight<=0||sourceWidth>textureAxisLimit||sourceHeight>textureAxisLimit||
                std::size_t(sourceWidth)*sourceHeight*4>liveshell_canvas::Canvas::standardByteLimit)
                return fail(GL_INVALID_VALUE);
            if(skipPixels_+width>sourceWidth||skipRows_+height>sourceHeight)return fail(GL_INVALID_OPERATION);
            const std::uint8_t* pixels=nullptr;
            const auto expectedBytes=std::size_t(sourceWidth)*sourceHeight*4;
            if(video){
                if(video->width!=sourceWidth||video->height!=sourceHeight||video->pixels.size()!=expectedBytes)
                    return fail(GL_INVALID_OPERATION);
                pixels=video->pixels.data();
            } else {
                if(!compatibleView(GL_UNSIGNED_BYTE,JS_GetTypedArrayType(call.value(8)))||
                    !source.read(call.value(8)))return JS_HasException(call.ctx)?JS_EXCEPTION:fail(GL_INVALID_OPERATION);
                if(source.size!=expectedBytes)return fail(GL_INVALID_OPERATION);
                pixels=source.data;
            }
            if(width&&height){
                const auto stride=std::size_t(sourceWidth)*4;
                const bool flip=!bitmap&&flipUnpack_,premultiply=bitmap?call.boolean(11):premultiplyUnpack_;
                if(!legacyFloat&&!floatSource&&format->channels==4&&!packed&&!flip&&!premultiply){
                    stagingRowLength=GLint(sourceWidth);
                    input=pixels+std::size_t(skipRows_)*stride+std::size_t(skipPixels_)*4;
                } else {
                    try {staging.resize(stagingBytes);}
                    catch(const std::bad_alloc&){return fail(GL_OUT_OF_MEMORY);}
                    for(std::size_t row=0;row<std::size_t(height);++row){
                        const auto rowIndex=std::size_t(skipRows_)+row;
                        const auto sourceRow=flip?std::size_t(sourceHeight)-1-rowIndex:rowIndex;
                        const auto* from=pixels+sourceRow*stride+std::size_t(skipPixels_)*4;
                        auto* to=staging.data()+row*std::size_t(width)*stagingPixelSize;
                        if(!legacyFloat&&!floatSource&&format->channels==4&&!packed&&!premultiply){
                            std::memcpy(to,from,std::size_t(width)*4);continue;
                        }
                        for(std::size_t column=0;column<std::size_t(width);++column,from+=4,to+=stagingPixelSize){
                            if(legacyFloat||floatSource){
                                constexpr GLfloat scale=1.0f/255;
                                std::array<GLfloat,4> pixel{from[0]*scale,from[1]*scale,from[2]*scale,from[3]*scale};
                                if(premultiply)
                                    for(unsigned channel=0;channel<3;++channel)pixel[channel]*=pixel[3];
                                if(floatSource){
                                    std::memcpy(to,pixel.data(),stagingPixelSize);
                                    continue;
                                }
                                if(external==GL_ALPHA)pixel[0]=pixel[3];
                                if(external==GL_LUMINANCE_ALPHA)pixel[1]=pixel[3];
                                writeLegacyFloatPixel(to,*format,pixel,1.0f);
                                continue;
                            }
                            if(packedColor){
                                const auto value=packColor16(type,from,premultiply);
                                std::memcpy(to,&value,sizeof(value));
                                continue;
                            }
                            if(color10){
                                const auto value=packColor10(from,premultiply);
                                std::memcpy(to,&value,sizeof(value));
                                continue;
                            }
                            if(mask){
                                const auto luminance=premultiply?
                                    std::uint8_t((unsigned(from[0])*from[3]+127)/255):from[0];
                                expandLegacyMask(to,external,luminance,from[3]);
                                continue;
                            }
                            for(unsigned channel=0;channel<format->channels;++channel)
                                to[channel]=premultiply&&channel<3?
                                    std::uint8_t((unsigned(from[channel])*from[3]+127)/255):from[channel];
                        }
                    }
                    input=staging.data();
                }
            }
        } else if(allocate) {
            if(sub)return fail(GL_INVALID_VALUE);
            // Initialize every texel. Null WebGL input never exposes driver memory.
            const auto count=stagingBytes;
            if(count>textureBudget)return fail(GL_OUT_OF_MEMORY);
            try { staging.resize(count);initializeUpload(staging,*format,type); }
            catch(const std::bad_alloc&) {return fail(GL_OUT_OF_MEMORY);}
            if(mask&&external==GL_LUMINANCE) {
                if(legacyHalf) {
                    constexpr std::uint16_t one=0x3c00;
                    for(std::size_t alpha=3*sizeof(one);alpha<count;alpha+=stagingPixelSize)
                        std::memcpy(staging.data()+alpha,&one,sizeof(one));
                } else if(legacyFloat) {
                    constexpr GLfloat one=1;
                    for(std::size_t alpha=3*sizeof(one);alpha<count;alpha+=stagingPixelSize)
                        std::memcpy(staging.data()+alpha,&one,sizeof(one));
                } else {
                    for(std::size_t alpha=3;alpha<count;alpha+=4)staging[alpha]=255;
                }
            }
            input=staging.data();
        } else {
            std::size_t available=0;
            if(numeric) {
                const auto offset=call.integer(8);
                if(offset<0)return fail(GL_INVALID_VALUE);
                if(std::uint64_t(offset)>*unpackSize||offset%componentBytes)return fail(GL_INVALID_OPERATION);
                available=*unpackSize-std::size_t(offset);
                input=reinterpret_cast<const void*>(std::uintptr_t(offset));
            } else {
                if(!compatibleView(type,JS_GetTypedArrayType(call.value(8))))return fail(GL_INVALID_OPERATION);
                if(!source.read(call.value(8)))return JS_HasException(call.ctx)?JS_EXCEPTION:fail(GL_INVALID_OPERATION);
                available=source.size;
                input=source.data;
            }
            const auto columns=rowLength_?std::size_t(rowLength_):std::size_t(width);
            if(std::size_t(width)+skipPixels_>columns)return fail(GL_INVALID_OPERATION);
            const auto row=(columns*pixelSize+alignment_-1)&~std::size_t(alignment_-1);
            const auto needed=width&&height ? (skipRows_+std::size_t(height)-1)*row+
                (skipPixels_+std::size_t(width))*pixelSize : 0;
            if(needed>available)return fail(GL_INVALID_OPERATION);
            if((mask||(legacyFloat&&(flipUnpack_||premultiplyUnpack_)))&&width&&height) {
                try {staging.resize(stagingBytes);}
                catch(const std::bad_alloc&) {return fail(GL_OUT_OF_MEMORY);}
                for(std::size_t index=0;index<std::size_t(height);++index) {
                    const auto rowIndex=legacyFloat&&flipUnpack_?std::size_t(height)-1-index:index;
                    const auto* from=source.data+(skipRows_+rowIndex)*row+skipPixels_*pixelSize;
                    auto* to=staging.data()+index*std::size_t(width)*stagingPixelSize;
                    for(std::size_t column=0;column<std::size_t(width);++column,from+=pixelSize,to+=stagingPixelSize) {
                        if(legacyHalf) {
                            std::array<std::uint16_t,4> pixel{};
                            std::memcpy(pixel.data(),from,pixelSize);
                            if(convertHalf) {
                                std::array<GLfloat,4> converted{};
                                for(unsigned channel=0;channel<format->channels;++channel)
                                    converted[channel]=floatFromHalf(pixel[channel]);
                                writeLegacyFloatPixel(to,*format,converted,1.0f,true);
                            } else {
                                writeLegacyFloatPixel(to,*format,pixel,std::uint16_t{0x3c00});
                            }
                        } else if(legacyFloat) {
                            std::array<GLfloat,4> pixel{};
                            std::memcpy(pixel.data(),from,pixelSize);
                            writeLegacyFloatPixel(to,*format,pixel,1.0f,premultiplyUnpack_);
                        } else {
                            expandLegacyMask(to,external,from[0],from[pixelSize-1]);
                        }
                    }
                }
                input=staging.data();
            }
        }
        const GLenum uploadFormat=mask?GL_RGBA:external;
        const bool tightlyPacked=allocate||dom||mask||!staging.empty();
        if(tightlyPacked)setUnpack(1,stagingRowLength,0,0);
        if(sub)glTexSubImage2D(GL_TEXTURE_2D,GLint(level),GLint(x),GLint(y),GLsizei(width),GLsizei(height),uploadFormat,uploadType,input);
        else glTexImage2D(GL_TEXTURE_2D,GLint(level),GLint(format->internal),GLsizei(width),GLsizei(height),0,uploadFormat,uploadType,input);
        if(tightlyPacked)setUnpack(alignment_,rowLength_,skipRows_,skipPixels_);
        if(const auto error=glGetError();error!=GL_NO_ERROR)return fail(error);
        if(!sub) {
            texture.bytes=texture.bytes-current.bytes()+replacement.bytes();
            current=replacement;
            textureBytes_=live+replacement.bytes();
        }
        return JS_UNDEFINED;
    }

    static bool validMipLevel(std::int64_t level) {
        return level>=0&&level<mipLevelCount&&(maxTextureSize()>>level)>0;
    }

    template<class Fail>
    JSValue generateMipmap(Texture& texture,const Fail& fail) {
        const int base=texture.effectiveBase(),max=texture.effectiveMax();
        if(!validMipLevel(base))return fail(GL_INVALID_OPERATION);
        auto levels=texture.levels;
        Image next=levels[base];
        const bool legacyFloatMipmap=(legacyFloatColorEnabled()&&floatLinear_&&
            next.format==legacyFloatFormat(GL_RGBA))||(legacyWebGL_&&halfFloatColorEnabled_&&
            legacyHalfFloatLinear_&&next.format==legacyFloatFormat(GL_RGBA,GL_HALF_FLOAT));
        const bool webgl2FloatMipmap=!legacyWebGL_&&next.format&&next.format->floating&&
            floatingColorRenderable(next.format->internal)&&(next.format->uploadType!=GL_FLOAT||floatLinear_);
        if(!next.format||next.format->blockBytes||!next.width||!next.height||
            (next.format->floating&&!legacyFloatMipmap&&!webgl2FloatMipmap)||
            integerFormat(*next.format)||signedNormalizedFormat(next.format->internal)||depthFormat(*next.format))
            return fail(GL_INVALID_OPERATION);
        if((legacyMaskFormat(next.format->external)||legacyFloatMipmap||
            (legacyWebGL_&&packedColorFormat(next.format->uploadType)))&&
            ((next.width&(next.width-1))||(next.height&(next.height-1))))return fail(GL_INVALID_OPERATION);
        auto bytes=texture.bytes;
        for(int level=base+1;level<mipLevelCount&&level<=max&&(next.width>1||next.height>1);++level) {
            next.width=std::max(1,next.width/2);
            next.height=std::max(1,next.height/2);
            bytes=bytes-levels[level].bytes()+next.bytes();
            levels[level]=next;
        }
        const auto live=textureBytes_-texture.bytes;
        if(bytes>textureBudget-live)return fail(GL_OUT_OF_MEMORY);
        glGenerateMipmap(GL_TEXTURE_2D);
        if(const auto error=glGetError();error!=GL_NO_ERROR)return fail(error);
        texture.levels=levels;
        texture.bytes=bytes;
        textureBytes_=live+bytes;
        return JS_UNDEFINED;
    }
};
} // namespace liveshell_web
