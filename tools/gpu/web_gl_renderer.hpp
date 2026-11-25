// Standalone WebGL2 raster context for the selected GPU helper. GPL-3.0.
#pragma once
#include "frame_renderer.hpp"
#include "web_gl_shader_source.hpp"
#include "web_gl_targets.hpp"
#include "../../src/liveshell_web_canvas_backend.hpp"
#include <limits>
#include <optional>
#include <unordered_map>

namespace liveshell_web {

class WebGLRenderer {
    using Canvas = liveshell_canvas::Canvas;
    using Id = std::uint32_t;
    static constexpr std::size_t bufferLimit = 16u << 20;
    static constexpr std::size_t sourceLimit = 2 * max_webgl2_shader_bytes;
    static constexpr std::size_t objectLimit = 128;
    static constexpr int vertexLimit = 1 << 20;
    static constexpr int attributeLimit = 16;
    static constexpr int uniformNameLimit = 1024;
    static constexpr int uniformCountLimit = 512;
    static constexpr int samplerCountLimit = 128;
    static constexpr int uniformBindingLimit = 32;
    static constexpr int feedbackVaryingLimit = 64;
    static constexpr int feedbackBindingLimit = 16;
    static constexpr GLenum maxClientWaitTimeoutWebGL = 0x9247;

    struct ScopedCurrent {
        EGLDisplay display;
        EGLSurface draw = eglGetCurrentSurface(EGL_DRAW), read = eglGetCurrentSurface(EGL_READ);
        EGLContext previous = eglGetCurrentContext();
        bool active;
        ScopedCurrent(EGLDisplay d,EGLSurface s,EGLContext c): display(d),
            active(previous != EGL_NO_CONTEXT && eglGetCurrentDisplay() == display &&
                eglMakeCurrent(display,s,s,c) == EGL_TRUE) {}
        bool restore() {
            if(!active)return false;
            active=false;
            return eglMakeCurrent(display,draw,read,previous)==EGL_TRUE;
        }
        ~ScopedCurrent() { if(active)restore(); }
        ScopedCurrent(const ScopedCurrent&) = delete;
        ScopedCurrent& operator=(const ScopedCurrent&) = delete;
    };

    struct CommandGuard {
        WebGLRenderer& owner;
        explicit CommandGuard(WebGLRenderer& renderer):owner(renderer){owner.commandActive_=true;}
        ~CommandGuard(){
            owner.commandActive_=false;
            if(!owner.batchDepth_)owner.restoreCompositor();
        }
    };

    struct Shader { GLuint name; GLenum type; std::string source, error; bool submitted = false; };
    struct UniformBlock { GLuint binding; std::size_t bytes; };
    struct Program {
        GLuint name;
        bool linked=false, invalidReflection=false;
        bool hasDrawn=false;
        GLuint vertex=0, fragment=0;
        std::vector<WebGLTargets::Sampler> samplers{};
        WebGLFragmentOutputs outputs{};
        std::vector<UniformBlock> blocks{};
        std::array<std::size_t,feedbackBindingLimit> feedbackStrides{};
        GLuint feedbackStreams=0;
    };
    struct ActiveVariable {
        std::array<GLchar,uniformNameLimit+1> name{};
        GLsizei length=0, size=0;
        GLenum type=0;
    };
    struct Uniform { Id program; GLint location; };
    struct Fence { GLsync handle; std::uint64_t observedEpoch; bool signaled=false; };
    struct Buffer { GLuint name; GLenum target=0; std::size_t size=0; std::vector<std::uint8_t> indices; };
    struct BufferRange { Id id=0; std::size_t offset=0, length=0; };
    struct Feedback {
        GLuint name=0;
        std::array<BufferRange,feedbackBindingLimit> ranges{};
        Id program=0;
        GLenum mode=GL_POINTS;
        std::size_t vertices=0;
        bool paused=false;
    };
    struct Attribute {
        Id buffer=0;
        std::size_t offset=0, stride=0, bytes=0;
        bool enabled=false;
        GLint components=0;
        GLenum type=0;
        GLboolean normalized=GL_FALSE;
        GLsizei glStride=0;
        GLuint divisor=0;
    };
    struct VertexArray { GLuint name; Id elements=0; std::array<Attribute,attributeLimit> attributes{}; };

    struct Call {
        JSContext* ctx;
        int count;
        JSValueConst* args;
        JSValueConst value(int i) const { return i < count ? args[i] : JS_UNDEFINED; }
        bool null(int i) const { return JS_IsNull(value(i)); }
        std::int64_t integer(int i) const {
            double x=0;
            if(!JS_IsNumber(value(i)) || JS_ToFloat64(ctx,&x,value(i)) || !std::isfinite(x) ||
                x < INT32_MIN || x > UINT32_MAX || std::trunc(x)!=x) return INT64_MIN;
            return static_cast<std::int64_t>(x);
        }
        float scalar(int i) const {
            double x=0;
            if(!JS_IsNumber(value(i)) || JS_ToFloat64(ctx,&x,value(i)) || !std::isfinite(x)) return 0;
            return static_cast<float>(std::clamp(x,-1.e30,1.e30));
        }
        GLuint en(int i) const {
            const auto number=integer(i);
            return number<0?UINT32_MAX:static_cast<GLuint>(number);
        }
        bool boolean(int i) const { return JS_IsBool(value(i)) && JS_ToBool(ctx,value(i))>0; }
        bool range(int at,std::size_t available,std::size_t& offset,std::size_t& length) const {
            const auto begin=JS_IsUndefined(value(at))?0:integer(at);
            const auto count=JS_IsUndefined(value(at+1))?0:integer(at+1);
            if(begin<0||count<0||std::uint64_t(begin)>available||std::uint64_t(count)>available-std::size_t(begin))return false;
            offset=std::size_t(begin);
            length=count?std::size_t(count):available-offset;
            return true;
        }
        bool text(int i,std::size_t limit,std::string& result) const {
            if(!JS_IsString(value(i)))return false;
            std::size_t length=0;
            const char* data=JS_ToCStringLen(ctx,&length,value(i));
            if(!data)return false;
            const bool valid=length<=limit && !std::memchr(data,0,length);
            if(valid)result.assign(data,length);
            JS_FreeCString(ctx,data);
            return valid;
        }
    };

    struct Bytes {
        JSContext* ctx;
        JSValue owner=JS_UNDEFINED;
        std::uint8_t* data=nullptr;
        std::size_t size=0, elementSize=1;
        ~Bytes() { JS_FreeValue(ctx,owner); }
        bool read(JSValueConst input) {
            std::size_t offset=0,total=0;
            if(JS_GetTypedArrayType(input)>=0) {
                owner=JS_GetTypedArrayBuffer(ctx,input,&offset,&size,&elementSize);
                if(JS_IsException(owner))return false;
                data=JS_GetArrayBuffer(ctx,&total,owner);
                if(offset>total || size>total-offset)return false;
                if(data)data+=offset;
            } else {
                data=JS_GetArrayBuffer(ctx,&total,input);
                size=total;
            }
            return data!=nullptr || (size==0 && !JS_HasException(ctx));
        }
    };

public:
    struct SharedCanvas {
        GLuint texture=0;
        GLsync ready=nullptr;
    };

    WebGLRenderer()=default;
    ~WebGLRenderer(){ reset(); }
    WebGLRenderer(const WebGLRenderer&)=delete;
    WebGLRenderer& operator=(const WebGLRenderer&)=delete;

    bool matches(const Canvas& canvas) const { return canvas_==&canvas; }
    bool needsSync(const Canvas& canvas) const { return matches(canvas)&&(dirty_||resize_); }
    void resized(const Canvas& canvas) { if(matches(canvas))resize_=true; }
    std::uint64_t colorVersion(const Canvas& canvas) const noexcept {
        return !matches(canvas)?0:resize_?nextColorVersion():colorVersion_;
    }

    void beginBatch() noexcept {
        if(!batchDepth_++)++batchEpoch_;
    }
    bool endBatch() noexcept {
        if(!batchDepth_)return false;
        return --batchDepth_!=0||restoreCompositor();
    }
    std::size_t commandContextSwitches() const noexcept { return commandSwitches_; }
    bool restoreCompositor() noexcept {
        if(!commandContext_)return true;
        if(eglGetCurrentContext()==context_) {
            publishPendingShareWhileCurrent();
            if(fencesPendingFlush_)flushCommands();
        }
        const bool restored=commandContext_->restore();
        commandContext_.reset();
        if(restored)++commandSwitches_;
        else contextLost_=true;
        return restored;
    }

    JSValue dispatch(JSContext* ctx,Canvas& canvas,std::string_view op,int count,JSValueConst* args,
        const Canvas* video=nullptr,WebGLDrawWarmup* warmup=nullptr) {
        if(commandActive_)return JS_ThrowTypeError(ctx,"Reentrant WebGL2 command");
        const CommandGuard guard(*this);
        const Call call{ctx,count,args};
        if(op=="create") {
            const bool created=matches(canvas)||(!canvas_&&create(canvas,call));
            return JS_HasException(ctx)?JS_EXCEPTION:JS_NewBool(ctx,created);
        }
        if(!matches(canvas))return JS_ThrowTypeError(ctx,"Unknown WebGL2 canvas");
        if(op=="getError") { const auto error=error_;error_=GL_NO_ERROR;return JS_NewUint32(ctx,error); }
        if(op=="isContextLost")return JS_NewBool(ctx,contextLost_);
        if(!activateCommands())return JS_ThrowInternalError(ctx,"WebGL2 context unavailable");
        if(!resize(canvas))return JS_ThrowInternalError(ctx,"WebGL2 drawing buffer unavailable");
        JSValue result=JS_UNDEFINED;
        if(op=="getExtension"&&legacyWebGL_) {
            std::string name;
            if(call.text(0,48,name)){
                if(name=="OES_standard_derivatives"){legacyDerivatives_=true;result=JS_TRUE;}
                else if(name=="OES_element_index_uint"){legacyUintIndices_=true;result=JS_TRUE;}
                else if(name=="EXT_shader_texture_lod"){legacyTextureLod_=true;result=JS_TRUE;}
                else if(name=="EXT_frag_depth"){legacyFragDepth_=true;result=JS_TRUE;}
                else if(name=="EXT_blend_minmax"){legacyBlendMinMax_=true;result=JS_TRUE;}
                else if(name=="EXT_texture_filter_anisotropic"||name=="WEBGL_draw_buffers"||
                    name=="WEBGL_depth_texture"||name=="OES_texture_float"||name=="OES_texture_float_linear"||
                    name=="WEBGL_color_buffer_float"||name=="OES_texture_half_float"||
                    name=="OES_texture_half_float_linear"||name=="EXT_color_buffer_half_float"||
                    name=="WEBGL_compressed_texture_s3tc"||name=="WEBGL_compressed_texture_s3tc_srgb"||
                    name=="EXT_texture_compression_rgtc"||name=="EXT_texture_compression_bptc")
                    result=targets_.command<Call,Bytes>(op,call,error_,framebuffer_);
                else result=JS_NewBool(ctx,name=="OES_vertex_array_object"||name=="ANGLE_instanced_arrays");
            }else result=JS_HasException(ctx)?JS_EXCEPTION:JS_FALSE;
        } else if(op=="blitFramebuffer") {
            const GLbitfield defaultDepthStencil=(depth_?GL_DEPTH_BUFFER_BIT:0)|(stencil_?GL_STENCIL_BUFFER_BIT:0);
            bool wroteDefaultColor=false;
            const auto error=targets_.blit(call,defaultDepthStencil,wroteDefaultColor);
            if(error!=GL_NO_ERROR)result=fail(error);
            else if(wroteDefaultColor)markDefaultDirty();
        } else if(op=="readPixels"||WebGLTargets::uploadCommand(op)) {
            const auto id=op=="readPixels"?pixelPackBuffer_:pixelUnpackBuffer_;
            const auto* buffer=find(buffers_,id);
            if(feedbackBound(id))result=fail();
            else result=targets_.command<Call,Bytes>(op,call,error_,framebuffer_,
                buffer?std::optional<std::size_t>(buffer->size):std::nullopt,video);
        } else if(WebGLTargets::handles(op))result=targets_.command<Call,Bytes>(op,call,error_,framebuffer_);
        else if(op=="flush"||op.find("Sync")!=std::string_view::npos)result=fence(op,call);
        else if(op=="attachShader"||op.find("Program")!=std::string_view::npos||
            op=="bindAttribLocation"||op=="getAttribLocation"||
            op=="getUniformLocation"||op=="getActiveUniform"||op=="getActiveAttrib"||op=="getUniformBlockIndex"||
            op=="getActiveUniformBlockName"||op=="getActiveUniformBlockParameter"||
            op=="uniformBlockBinding"||op=="transformFeedbackVaryings"||
            op=="getTransformFeedbackVarying")result=program(op,call);
        else if(op.find("TransformFeedback")!=std::string_view::npos)result=feedback(op,call);
        else if(op.find("Shader")!=std::string_view::npos||op=="shaderSource")result=shader(op,call);
        else if(op.find("Buffer")!=std::string_view::npos||op.find("Vertex")!=std::string_view::npos||
                op=="vertexAttribPointer"||op=="vertexAttribDivisor"||op=="bufferData"||
                op=="bufferSubData")result=buffer(op,call);
        else if(op.compare(0,7,"uniform")==0)result=uniform(op,call);
        else result=raster(op,call,warmup);
        // Allocating a JS result can collect a Canvas and temporarily restore
        // the compositor. Read driver errors in the child context.
        if(activateCommands()) {
            if(const GLenum error=glGetError();error!=GL_NO_ERROR)fail(error);
        }
        if(contextLost_||(!batchDepth_&&!restoreCompositor())) {
            JS_FreeValue(ctx,result);
            return JS_ThrowInternalError(ctx,"WebGL2 could not restore the compositor context");
        }
        return result;
    }

    bool readback(Canvas& canvas) {
        if(!matches(canvas))return true;
        if(!restoreCompositor())return false;
        if(!needsSync(canvas))return true;
        ScopedCurrent scope(display_,surface_,context_);
        if(!scope.active||!resize(canvas))return false;
        if(canvas.valid()) {
            GLint read=0;
            glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING,&read);
            glBindFramebuffer(GL_READ_FRAMEBUFFER,framebuffer_);
            glReadBuffer(GL_COLOR_ATTACHMENT0);
            constexpr std::array<GLenum,4> packNames{
                GL_PACK_ALIGNMENT,GL_PACK_ROW_LENGTH,GL_PACK_SKIP_ROWS,GL_PACK_SKIP_PIXELS};
            std::array<GLint,packNames.size()> pack{};
            for(std::size_t i=0;i<pack.size();++i) {
                glGetIntegerv(packNames[i],&pack[i]);
                glPixelStorei(packNames[i],i==0?1:0);
            }
            const auto* packBuffer=find(buffers_,pixelPackBuffer_);
            if(packBuffer)glBindBuffer(GL_PIXEL_PACK_BUFFER,0);
            glReadPixels(0,0,canvas.width,canvas.height,GL_RGBA,GL_UNSIGNED_BYTE,canvas.pixels.data());
            if(packBuffer)glBindBuffer(GL_PIXEL_PACK_BUFFER,packBuffer->name);
            for(std::size_t i=0;i<pack.size();++i)glPixelStorei(packNames[i],pack[i]);
            glReadBuffer(targets_.defaultReadBuffer());
            glBindFramebuffer(GL_READ_FRAMEBUFFER,GLuint(read));
            std::array<std::uint8_t,Canvas::standardAxisLimit*4> row{};
            const auto length=std::size_t(canvas.width)*4;
            for(int y=0;y<canvas.height/2;++y) {
                auto* top=canvas.pixels.data()+y*length;
                auto* bottom=canvas.pixels.data()+(canvas.height-y-1)*length;
                std::memcpy(row.data(),top,length);
                std::memcpy(top,bottom,length);
                std::memcpy(bottom,row.data(),length);
            }
        }
        if(glGetError()!=GL_NO_ERROR||!scope.restore())return false;
        dirty_=false;
        return true;
    }

    // The parent borrows the bottom-up texture and owns the returned ready
    // fence. It must wait on and delete the fence before submitting reads.
    bool shareTexture(const Canvas& canvas,SharedCanvas& result) {
        if(!matches(canvas)||shareParent_==EGL_NO_CONTEXT||!canvas.valid()||!restoreCompositor()||
            eglGetCurrentContext()!=shareParent_)return false;
        if(!resize_&&!shareChanged_&&producerFence_) {
            result={color_,producerFence_};producerFence_=nullptr;
            return true;
        }
        ScopedCurrent scope(display_,surface_,context_);
        if(!scope.active||!resize(canvas))return false;
        if(producerFence_){glDeleteSync(producerFence_);producerFence_=nullptr;}
        GLsync ready=glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE,0);
        const auto fenceError=glGetError();
        if(!ready||fenceError!=GL_NO_ERROR){if(ready)glDeleteSync(ready);return false;}
        glFlush();
        const bool okay=glGetError()==GL_NO_ERROR;
        if(!scope.restore()) {
            if(eglGetCurrentContext()==context_||eglGetCurrentContext()==shareParent_)glDeleteSync(ready);
            return false;
        }
        if(!okay){glDeleteSync(ready);return false;}
        shareChanged_=false;
        result={color_,ready};
        return true;
    }

    // Called on the retained child before restoring the parent. Leaving its
    // latest writes fenced avoids a second child activation for composition.
    void publishPendingShareWhileCurrent() noexcept {
        if(shareParent_==EGL_NO_CONTEXT||!shareChanged_||resize_)return;
        GLsync ready=glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE,0);
        if(const auto error=glGetError();!ready||error!=GL_NO_ERROR){if(ready)glDeleteSync(ready);return;}
        flushCommands();
        if(glGetError()!=GL_NO_ERROR){glDeleteSync(ready);return;}
        if(producerFence_)glDeleteSync(producerFence_);
        producerFence_=ready;shareChanged_=false;
    }

    // After submitting the read, the parent may hand back a flushed fence
    // instead of waiting synchronously. Only success transfers ownership.
    bool releaseSharedTexture(GLsync consumed) noexcept {
        if(!consumed||shareParent_==EGL_NO_CONTEXT||eglGetCurrentContext()!=shareParent_)return false;
        if(consumerFence_&&consumerFence_!=consumed)glDeleteSync(consumerFence_);
        consumerFence_=consumed;
        return true;
    }

    void reset() noexcept {
        const bool restored=restoreCompositor();
        if(restored&&shareParent_!=EGL_NO_CONTEXT&&context_!=EGL_NO_CONTEXT) {
            ScopedCurrent scope(display_,surface_,context_);
            if(scope.active) {
                waitForConsumer();
                destroySharedObjects(true);
                scope.restore();
            } else if(eglGetCurrentContext()==shareParent_) {
                if(consumerFence_)glDeleteSync(consumerFence_);
                destroySharedObjects(false);
            }
        }
        if(context_!=EGL_NO_CONTEXT)eglDestroyContext(display_,context_);
        if(surface_!=EGL_NO_SURFACE)eglDestroySurface(display_,surface_);
        context_=shareParent_=EGL_NO_CONTEXT;surface_=EGL_NO_SURFACE;display_=EGL_NO_DISPLAY;
        producerFence_=consumerFence_=nullptr;shareChanged_=false;
        canvas_=nullptr;framebuffer_=color_=depthStencil_=0;
        shaders_.clear();programs_.clear();uniforms_.clear();buffers_.clear();arrays_.clear();targets_.reset();
        next_=1;array_=arrayBuffer_=program_=0;bufferBytes_=sourceBytes_=0;error_=GL_NO_ERROR;
        copyReadBuffer_=copyWriteBuffer_=pixelPackBuffer_=pixelUnpackBuffer_=feedbackBuffer_=feedbackId_=0;
        fences_.clear();fencesPendingFlush_=false;
        feedbacks_.clear();feedbackBindingCount_=0;discard_=feedbackRestartOnResume_=false;
        uniformBuffer_=0;uniformBindingCount_=0;uniformBindings_={};
        resize_=true;dirty_=false;contextLost_=false;nativeHalfPacking_=false;colorWrites_=true;
        stencilTest_=false;frontStencil_={};backStencil_={};
        legacyWebGL_=false;
        legacyDerivatives_=legacyUintIndices_=legacyTextureLod_=false;
        legacyFragDepth_=legacyBlendMinMax_=false;
    }

private:
    bool activateCommands() {
        if(commandContext_)return true;
        if(contextLost_)return false;
        commandContext_.emplace(display_,surface_,context_);
        if(commandContext_->active){++commandSwitches_;return true;}
        commandContext_.reset();contextLost_=true;return false;
    }

    std::optional<ScopedCurrent> commandContext_;
    std::size_t batchDepth_=0,commandSwitches_=0;
    std::uint64_t batchEpoch_=1;
    bool commandActive_=false,fencesPendingFlush_=false;
    Canvas* canvas_=nullptr;
    EGLDisplay display_=EGL_NO_DISPLAY;
    EGLContext context_=EGL_NO_CONTEXT;
    EGLContext shareParent_=EGL_NO_CONTEXT;
    EGLSurface surface_=EGL_NO_SURFACE;
    GLsync producerFence_=nullptr,consumerFence_=nullptr;
    bool shareChanged_=false;
    std::uint64_t colorVersion_=0;
    GLuint framebuffer_=0,color_=0,depthStencil_=0;
    WebGLTargets targets_;
    bool nativeHalfPacking_=false,legacyWebGL_=false,legacyDerivatives_=false,legacyUintIndices_=false;
    bool legacyTextureLod_=false;
    bool legacyFragDepth_=false,legacyBlendMinMax_=false;
    bool colorWrites_=true,discard_=false,feedbackRestartOnResume_=false;
    struct StencilFace {GLint reference=0;GLuint valueMask=~GLuint(0),writeMask=~GLuint(0);};
    StencilFace frontStencil_,backStencil_;
    bool stencilTest_=false;
    bool resize_=true,dirty_=false,alpha_=true,depth_=true,stencil_=false,contextLost_=false;
    GLenum error_=GL_NO_ERROR;
    Id next_=1,array_=0,arrayBuffer_=0,program_=0;
    Id uniformBuffer_=0,copyReadBuffer_=0,copyWriteBuffer_=0;
    Id pixelPackBuffer_=0,pixelUnpackBuffer_=0;
    Id feedbackId_=0,feedbackBuffer_=0;
    GLuint uniformBindingCount_=0,feedbackBindingCount_=0;
    std::array<BufferRange,uniformBindingLimit> uniformBindings_{};
    std::size_t bufferBytes_=0,sourceBytes_=0;
    std::unordered_map<Id,Shader> shaders_;
    std::unordered_map<Id,Program> programs_;
    std::unordered_map<Id,Uniform> uniforms_;
    std::unordered_map<Id,Buffer> buffers_;
    std::unordered_map<Id,VertexArray> arrays_;
    std::unordered_map<Id,Feedback> feedbacks_;
    std::unordered_map<Id,Fence> fences_;

    static bool option(const Call& call,const char* key,bool fallback) {
        if(!JS_IsObject(call.value(0)))return fallback;
        auto value=JS_GetPropertyStr(call.ctx,call.value(0),key);
        const bool result=JS_IsUndefined(value)?fallback:JS_ToBool(call.ctx,value)>0;
        JS_FreeValue(call.ctx,value);
        return result;
    }

    static bool desktopExtension(const char* extension) {
        const auto stringi=reinterpret_cast<PFNGLGETSTRINGIPROC>(eglGetProcAddress("glGetStringi"));
        if(!stringi)return false;
        GLint count=0;glGetIntegerv(GL_NUM_EXTENSIONS,&count);
        for(GLint i=0;i<std::min(count,2048);++i) {
            const auto* name=stringi(GL_EXTENSIONS,GLuint(i));
            if(name&&std::strcmp(reinterpret_cast<const char*>(name),extension)==0)return true;
        }
        return false;
    }

    // In a shared context group the parent keeps GL names alive after the
    // child is destroyed. Child-local VAOs and FBOs may only be deleted
    // while that child is current.
    void destroySharedObjects(bool childCurrent) noexcept {
        if(producerFence_)glDeleteSync(producerFence_);
        for(const auto& entry:fences_)glDeleteSync(entry.second.handle);
        if(childCurrent) {
            if(feedbackBindingCount_)destroyFeedback();
            glUseProgram(0);
            for(const auto& pair:arrays_)glDeleteVertexArrays(1,&pair.second.name);
            if(framebuffer_)glDeleteFramebuffers(1,&framebuffer_);
        }
        for(const auto& pair:programs_)glDeleteProgram(pair.second.name);
        for(const auto& pair:shaders_)glDeleteShader(pair.second.name);
        for(const auto& pair:buffers_)glDeleteBuffers(1,&pair.second.name);
        targets_.destroyShared(childCurrent);
        if(color_)glDeleteTextures(1,&color_);
        if(depthStencil_)glDeleteRenderbuffers(1,&depthStencil_);
    }

    bool waitForConsumer() {
        if(!consumerFence_)return true;
        glWaitSync(consumerFence_,0,GL_TIMEOUT_IGNORED);
        glDeleteSync(consumerFence_);
        consumerFence_=nullptr;
        return glGetError()==GL_NO_ERROR;
    }

    std::uint64_t nextColorVersion() const noexcept {
        return colorVersion_==UINT64_MAX?1:colorVersion_+1;
    }
    void markDefaultDirty() noexcept {
        dirty_=shareChanged_=true;
        colorVersion_=nextColorVersion();
    }

    bool initializeDrawing(const Canvas& canvas) {
        ScopedCurrent scope(display_,surface_,context_);
        if(!scope.active)return false;
        nativeHalfPacking_=desktopExtension("GL_ARB_shading_language_packing");
        GLint major=0;
        glGetIntegerv(GL_MAJOR_VERSION,&major);
        if(major>=4||desktopExtension("GL_ARB_transform_feedback2")) {
            GLint streams=0;
            glGetIntegerv(GL_MAX_TRANSFORM_FEEDBACK_SEPARATE_ATTRIBS,&streams);
            feedbackBindingCount_=GLuint(std::clamp(streams,0,feedbackBindingLimit));
        }
        feedbacks_.emplace(0,Feedback{});
        if(feedbackBindingCount_) {
            const auto* driver=reinterpret_cast<const char*>(glGetString(GL_RENDERER));
            feedbackRestartOnResume_=driver&&std::string_view(driver).find("D3D12")==0;
        }
        glGenFramebuffers(1,&framebuffer_);
        glBindFramebuffer(GL_FRAMEBUFFER,framebuffer_);
        if(shareParent_!=EGL_NO_CONTEXT)glGenTextures(1,&color_);else glGenRenderbuffers(1,&color_);
        if(depth_||stencil_)glGenRenderbuffers(1,&depthStencil_);
        GLuint vao=0;glGenVertexArrays(1,&vao);glBindVertexArray(vao);
        arrays_.emplace(0,VertexArray{vao});
        glViewport(0,0,canvas.width,canvas.height);
        const bool ready=resize(canvas);
        return scope.restore()&&ready;
    }

    bool create(Canvas& canvas,const Call& call) {
        alpha_=option(call,"alpha",true);depth_=option(call,"depth",true);stencil_=option(call,"stencil",false);
        if(JS_HasException(call.ctx)||!allowedSize(canvas))return false;
        const EGLDisplay display=eglGetCurrentDisplay();
        const EGLContext parent=eglGetCurrentContext();
        EGLint configId=0,count=0;
        if(display==EGL_NO_DISPLAY||parent==EGL_NO_CONTEXT||
            !eglQueryContext(display,parent,EGL_CONFIG_ID,&configId))return false;
        const EGLint choice[]={EGL_CONFIG_ID,configId,EGL_NONE};
        EGLConfig config{};
        if(!eglChooseConfig(display,choice,&config,1,&count)||count!=1)return false;
        const EGLint extent[]={EGL_WIDTH,1,EGL_HEIGHT,1,EGL_NONE};
        const EGLint attrs[]={EGL_CONTEXT_MAJOR_VERSION_KHR,3,EGL_CONTEXT_MINOR_VERSION_KHR,3,
                              EGL_CONTEXT_OPENGL_PROFILE_MASK_KHR,EGL_CONTEXT_OPENGL_CORE_PROFILE_BIT_KHR,EGL_NONE};
        for(const EGLContext share:{parent,EGL_NO_CONTEXT}) {
            display_=display;
            surface_=eglCreatePbufferSurface(display,config,extent);
            if(surface_==EGL_NO_SURFACE){reset();return false;}
            context_=eglCreateContext(display,config,share,attrs);
            if(context_==EGL_NO_CONTEXT)eglGetError();
            else {
                shareParent_=share;
                if(initializeDrawing(canvas)){
                    canvas_=&canvas;
                    legacyWebGL_=call.integer(1)==1;
                    targets_.setLegacyWebGL(legacyWebGL_);
                    return true;
                }
            }
            reset();
            if(eglGetCurrentContext()!=parent)return false;
        }
        return false;
    }

    static bool allowedSize(const Canvas& canvas) {
        return Canvas::supportedExtent(canvas.width,canvas.height,Canvas::Extent::Standard);
    }
    bool resize(const Canvas& canvas) {
        if(!waitForConsumer())return false;
        if(!resize_)return true;
        if(!allowedSize(canvas))return false;
        const auto width=std::max(1,canvas.width),height=std::max(1,canvas.height);
        GLint draw=0,renderbuffer=0;
        glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING,&draw);
        glGetIntegerv(GL_RENDERBUFFER_BINDING,&renderbuffer);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER,framebuffer_);
        const auto format=alpha_?GL_RGBA8:GL_RGB8;
        if(shareParent_!=EGL_NO_CONTEXT) {
            GLint previous=0;glGetIntegerv(GL_TEXTURE_BINDING_2D,&previous);
            glBindTexture(GL_TEXTURE_2D,color_);
            {
                ScopedUnpackBuffer unpack;
                glTexImage2D(GL_TEXTURE_2D,0,format,width,height,0,GL_RGBA,GL_UNSIGNED_BYTE,nullptr);
            }
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST);
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
            glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,color_,0);
            glBindTexture(GL_TEXTURE_2D,GLuint(previous));
        } else {
            glBindRenderbuffer(GL_RENDERBUFFER,color_);
            glRenderbufferStorage(GL_RENDERBUFFER,format,width,height);
            glFramebufferRenderbuffer(GL_DRAW_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_RENDERBUFFER,color_);
        }
        if(depthStencil_) {
            glBindRenderbuffer(GL_RENDERBUFFER,depthStencil_);
            const auto format=stencil_?GL_DEPTH24_STENCIL8:GL_DEPTH_COMPONENT24;
            glRenderbufferStorage(GL_RENDERBUFFER,format,width,height);
            if(depth_)glFramebufferRenderbuffer(GL_DRAW_FRAMEBUFFER,GL_DEPTH_ATTACHMENT,GL_RENDERBUFFER,depthStencil_);
            if(stencil_)glFramebufferRenderbuffer(GL_DRAW_FRAMEBUFFER,GL_STENCIL_ATTACHMENT,GL_RENDERBUFFER,depthStencil_);
        }
        glBindRenderbuffer(GL_RENDERBUFFER,GLuint(renderbuffer));
        if(glCheckFramebufferStatus(GL_DRAW_FRAMEBUFFER)!=GL_FRAMEBUFFER_COMPLETE){glBindFramebuffer(GL_DRAW_FRAMEBUFFER,GLuint(draw));return false;}
        const GLboolean scissor=glIsEnabled(GL_SCISSOR_TEST);
        if(scissor)glDisable(GL_SCISSOR_TEST);
        GLfloat saved[4]{};glGetFloatv(GL_COLOR_CLEAR_VALUE,saved);
        GLboolean channels[4]{};glGetBooleanv(GL_COLOR_WRITEMASK,channels);
        glColorMask(GL_TRUE,GL_TRUE,GL_TRUE,GL_TRUE);
        glDrawBuffer(GL_COLOR_ATTACHMENT0);
        glClearColor(0,0,0,0);glClear(GL_COLOR_BUFFER_BIT);
        initializeDepthStencilStorage(depth_,stencil_);
        glDrawBuffer(targets_.defaultDrawBuffer());
        glClearColor(saved[0],saved[1],saved[2],saved[3]);
        glColorMask(channels[0],channels[1],channels[2],channels[3]);
        if(scissor)glEnable(GL_SCISSOR_TEST);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER,GLuint(draw));
        if(glGetError()!=GL_NO_ERROR)return false;
        targets_.setDefaultSize(width,height,alpha_);
        markDefaultDirty();resize_=false;
        return true;
    }

    JSValue fail(GLenum error=GL_INVALID_OPERATION) {
        if(error_==GL_NO_ERROR)error_=error;
        return JS_UNDEFINED;
    }
    bool canCreate() const {
        return shaders_.size()+programs_.size()+buffers_.size()+arrays_.size()+feedbacks_.size()+fences_.size()<objectLimit+1 &&
            next_<INT32_MAX;
    }
    template<class T> static T* find(std::unordered_map<Id,T>& items,Id id) {
        const auto it=items.find(id);
        return it==items.end()?nullptr:&it->second;
    }

    JSValue shader(std::string_view op,const Call& call) {
        if(op=="createShader") {
            if(!canCreate()){fail(GL_OUT_OF_MEMORY);return JS_NULL;}
            const auto kind=call.en(0);
            if(kind!=GL_VERTEX_SHADER&&kind!=GL_FRAGMENT_SHADER){fail(GL_INVALID_ENUM);return JS_NULL;}
            const GLuint name=glCreateShader(kind);
            if(!name)return JS_NULL;
            const auto id=next_++;
            shaders_.emplace(id,Shader{name,kind,{},{},false});
            return JS_NewUint32(call.ctx,id);
        }
        if(op=="deleteShader"&&call.null(0))return JS_UNDEFINED;
        const auto id=call.en(0);
        auto* object=find(shaders_,id);
        if(!object)return fail();
        if(op=="deleteShader"){
            glDeleteShader(object->name);sourceBytes_-=object->source.size();shaders_.erase(id);
        } else if(op=="shaderSource") {
            std::string text;
            if(!call.text(1,max_webgl2_shader_bytes,text))return JS_HasException(call.ctx)?JS_EXCEPTION:fail(GL_INVALID_VALUE);
            const auto live=sourceBytes_-object->source.size();
            if(text.size()>sourceLimit-live)return fail(GL_OUT_OF_MEMORY);
            sourceBytes_=live+text.size();object->source=std::move(text);
            object->submitted=false;object->error.clear();
        } else if(op=="compileShader") {
            std::string desktop;
            object->submitted=legacyWebGL_?
                normalize_webgl1_shader(object->source,desktop,object->error,
                    object->type==GL_FRAGMENT_SHADER,legacyDerivatives_,legacyTextureLod_,
                    targets_.legacyDrawBufferLimit(),legacyFragDepth_):
                normalize_webgl2_shader(object->source,desktop,object->error,nativeHalfPacking_);
            const auto* text=object->submitted?desktop.c_str():"#version 330 core\n#error Invalid WebGL shader\n";
            glShaderSource(object->name,1,&text,nullptr);glCompileShader(object->name);
        } else if(op=="getShaderSource") {
            return JS_NewStringLen(call.ctx,object->source.data(),object->source.size());
        } else if(op=="getShaderInfoLog") {
            if(!object->error.empty())return JS_NewString(call.ctx,object->error.c_str());
            char log[4096]{};glGetShaderInfoLog(object->name,sizeof(log),nullptr,log);
            return JS_NewString(call.ctx,log);
        } else if(op=="getShaderParameter") {
            const auto parameter=call.en(1);
            if(parameter==GL_COMPILE_STATUS&&!object->submitted)return JS_FALSE;
            if(parameter!=GL_COMPILE_STATUS&&parameter!=GL_SHADER_TYPE&&parameter!=GL_DELETE_STATUS)return fail(GL_INVALID_ENUM);
            GLint result=0;glGetShaderiv(object->name,parameter,&result);return JS_NewInt32(call.ctx,result);
        } else return fail();
        return JS_UNDEFINED;
    }

    static bool describeActiveVariable(GLuint program,GLuint index,ActiveVariable& info,bool attribute=false) {
        if(attribute) {
            GLint maxLength=0;
            glGetProgramiv(program,GL_ACTIVE_ATTRIBUTE_MAX_LENGTH,&maxLength);
            if(maxLength>GLint(info.name.size()))return false;
            glGetActiveAttrib(program,index,GLsizei(info.name.size()),&info.length,&info.size,&info.type,info.name.data());
        } else {
            glGetActiveUniform(program,index,GLsizei(info.name.size()),&info.length,&info.size,&info.type,info.name.data());
        }
        return info.length>0&&info.length<=uniformNameLimit&&info.size>0;
    }
    static bool reflectSamplers(Program& program) {
        GLint count=0,nameLength=0;
        glGetProgramiv(program.name,GL_ACTIVE_UNIFORMS,&count);
        glGetProgramiv(program.name,GL_ACTIVE_UNIFORM_MAX_LENGTH,&nameLength);
        if(count<0||count>uniformCountLimit||nameLength<0||nameLength>uniformNameLimit+1)return false;
        for(GLint index=0;index<count;++index) {
            ActiveVariable info;
            if(!describeActiveVariable(program.name,GLuint(index),info))return false;
            if(info.type!=GL_SAMPLER_2D&&info.type!=GL_SAMPLER_2D_SHADOW&&
                info.type!=GL_INT_SAMPLER_2D&&info.type!=GL_UNSIGNED_INT_SAMPLER_2D)continue;
            if(std::size_t(info.size)>samplerCountLimit-program.samplers.size())return false;
            const std::string name(info.name.data(),std::size_t(info.length));
            const auto first=name.find("[0]");
            for(GLsizei item=0;item<info.size;++item) {
                std::string element=name;
                if(info.size>1) {
                    const auto subscript="["+std::to_string(item)+"]";
                    if(first==std::string::npos)element+=subscript;else element.replace(first,3,subscript);
                }
                if(element.size()>uniformNameLimit)return false;
                const GLint location=glGetUniformLocation(program.name,element.c_str());
                if(location<0)return false;
                program.samplers.push_back({location,info.type});
            }
        }
        return true;
    }

    static bool reflectUniformBlocks(Program& program) {
        GLint count=0;
        glGetProgramiv(program.name,GL_ACTIVE_UNIFORM_BLOCKS,&count);
        if(count<0||count>uniformCountLimit)return false;
        program.blocks.reserve(std::size_t(count));
        for(GLint index=0;index<count;++index) {
            GLint binding=0,bytes=0;
            glGetActiveUniformBlockiv(program.name,GLuint(index),GL_UNIFORM_BLOCK_BINDING,&binding);
            glGetActiveUniformBlockiv(program.name,GLuint(index),GL_UNIFORM_BLOCK_DATA_SIZE,&bytes);
            if(binding<0||bytes<1||std::size_t(bytes)>bufferLimit)return false;
            program.blocks.push_back({GLuint(binding),std::size_t(bytes)});
        }
        return true;
    }

    GLuint uniformBindingCount() {
        if(!uniformBindingCount_) {
            GLint count=0;
            glGetIntegerv(GL_MAX_UNIFORM_BUFFER_BINDINGS,&count);
            uniformBindingCount_=GLuint(std::clamp(count,0,uniformBindingLimit));
        }
        return uniformBindingCount_;
    }

    JSValue uniformBlock(std::string_view op,const Call& call,Program& program) {
        if(!program.linked)return fail();
        if(op=="getUniformBlockIndex") {
            std::string name;
            if(!call.text(1,uniformNameLimit,name))return JS_HasException(call.ctx)?JS_EXCEPTION:fail(GL_INVALID_VALUE);
            return JS_NewUint32(call.ctx,glGetUniformBlockIndex(program.name,name.c_str()));
        }
        const auto index=call.en(1);
        if(index>=program.blocks.size())return fail(GL_INVALID_VALUE);
        auto& block=program.blocks[index];
        if(op=="uniformBlockBinding") {
            const auto binding=call.en(2);
            if(binding>=uniformBindingCount())return fail(GL_INVALID_VALUE);
            glUniformBlockBinding(program.name,index,binding);
            if(const auto error=glGetError();error!=GL_NO_ERROR)return fail(error);
            block.binding=binding;
        } else if(op=="getActiveUniformBlockName") {
            std::array<GLchar,uniformNameLimit+1> name{};
            GLsizei length=0;
            glGetActiveUniformBlockName(program.name,index,GLsizei(name.size()),&length,name.data());
            if(length<0||length>=GLsizei(name.size()))return fail(GL_INVALID_VALUE);
            return JS_NewStringLen(call.ctx,name.data(),std::size_t(length));
        } else if(op=="getActiveUniformBlockParameter") {
            switch(call.en(2)) {
            case GL_UNIFORM_BLOCK_BINDING:return JS_NewUint32(call.ctx,block.binding);
            case GL_UNIFORM_BLOCK_DATA_SIZE:return JS_NewUint32(call.ctx,std::uint32_t(block.bytes));
            default:return fail(GL_INVALID_ENUM);
            }
        }
        return JS_UNDEFINED;
    }

    JSValue transformFeedbackVaryings(const Call& call,GLuint program) {
        const auto mode=call.en(1);
        if(mode!=GL_INTERLEAVED_ATTRIBS&&mode!=GL_SEPARATE_ATTRIBS)return fail(GL_INVALID_ENUM);
        const int count=call.count-2;
        if(count<0||count>feedbackVaryingLimit)return fail(GL_INVALID_VALUE);
        std::array<std::string,feedbackVaryingLimit> names;
        std::array<const GLchar*,feedbackVaryingLimit> pointers{};
        for(int index=0;index<count;++index) {
            if(!call.text(index+2,uniformNameLimit,names[index]))return JS_HasException(call.ctx)?JS_EXCEPTION:fail(GL_INVALID_VALUE);
            pointers[index]=names[index].c_str();
        }
        glTransformFeedbackVaryings(program,GLsizei(count),pointers.data(),mode);
        return JS_UNDEFINED;
    }

    JSValue program(std::string_view op,const Call& call) {
        if(op=="createProgram") {
            if(!canCreate()){fail(GL_OUT_OF_MEMORY);return JS_NULL;}
            const GLuint name=glCreateProgram();
            if(!name)return JS_NULL;
            const auto id=next_++;
            programs_.emplace(id,Program{name});
            return JS_NewUint32(call.ctx,id);
        }
        const auto& capture=feedbacks_.at(feedbackId_);
        if(op=="useProgram"&&capture.program&&!capture.paused)return fail();
        if(call.null(0)) {
            if(op=="useProgram"){glUseProgram(0);program_=0;return JS_UNDEFINED;}
            if(op=="deleteProgram")return JS_UNDEFINED;
        }
        const Id id=call.en(0);
        auto* object=find(programs_,id);
        if(!object)return fail();
        const auto name=object->name;
        if(op=="transformFeedbackVaryings")return transformFeedbackVaryings(call,name);
        if(op=="getTransformFeedbackVarying")return describeFeedback(call,*object);
        if(op=="getUniformBlockIndex"||op=="getActiveUniformBlockName"||
            op=="getActiveUniformBlockParameter"||op=="uniformBlockBinding")return uniformBlock(op,call,*object);
        if(op=="attachShader") {
            const auto* attached=find(shaders_,call.en(1));
            if(!attached)return fail();
            auto& stage=attached->type==GL_VERTEX_SHADER?object->vertex:object->fragment;
            if(stage)return fail();
            glAttachShader(name,attached->name);
            stage=attached->name;
        } else if(op=="linkProgram"||op=="deleteProgram") {
            if(feedbackActive(id))return fail();
            for(auto it=uniforms_.begin();it!=uniforms_.end();) {
                if(it->second.program==id)it=uniforms_.erase(it);else ++it;
            }
            if(op=="linkProgram") {
                glLinkProgram(name);
                GLint linked=0;glGetProgramiv(name,GL_LINK_STATUS,&linked);
                object->samplers.clear();
                object->blocks.clear();
                object->invalidReflection=linked&&(!reflectSamplers(*object)||!reflectUniformBlocks(*object)||!reflectFeedback(*object));
                object->linked=linked&&!object->invalidReflection;
                if(object->linked)object->outputs=legacyWebGL_?reflect_webgl1_fragment_outputs(name):
                    reflect_webgl_fragment_outputs(name,object->fragment);
            } else {
                if(program_==id){glUseProgram(0);program_=0;}
                glDeleteProgram(name);programs_.erase(id);
            }
        } else if(op=="useProgram") {
            if(!object->linked)return fail();
            glUseProgram(name);
            if(const auto error=glGetError();error!=GL_NO_ERROR)return fail(error);
            program_=id;
        } else if(op=="getProgramInfoLog") {
            if(object->invalidReflection)return JS_NewString(call.ctx,"WebGL2 program reflection limit exceeded");
            char log[4096]{};glGetProgramInfoLog(name,sizeof(log),nullptr,log);
            return JS_NewString(call.ctx,log);
        } else if(op=="getProgramParameter") {
            const auto parameter=call.en(1);
            if(parameter==GL_LINK_STATUS)return JS_NewBool(call.ctx,object->linked);
            if(parameter!=GL_LINK_STATUS&&parameter!=GL_DELETE_STATUS&&parameter!=GL_VALIDATE_STATUS&&
                parameter!=GL_ATTACHED_SHADERS&&parameter!=GL_ACTIVE_UNIFORMS&&parameter!=GL_ACTIVE_ATTRIBUTES&&
                parameter!=GL_ACTIVE_UNIFORM_BLOCKS&&parameter!=GL_TRANSFORM_FEEDBACK_VARYINGS&&
                parameter!=GL_TRANSFORM_FEEDBACK_BUFFER_MODE)return fail(GL_INVALID_ENUM);
            GLint result=0;glGetProgramiv(name,parameter,&result);return JS_NewInt32(call.ctx,result);
        } else if(op=="getActiveUniform"||op=="getActiveAttrib") {
            const bool attribute=op=="getActiveAttrib";
            const auto index=call.integer(1);
            GLint count=0;glGetProgramiv(name,attribute?GL_ACTIVE_ATTRIBUTES:GL_ACTIVE_UNIFORMS,&count);
            ActiveVariable info;
            if(!object->linked||index<0||index>=count||!describeActiveVariable(name,GLuint(index),info,attribute)) {
                fail(GL_INVALID_VALUE);return JS_NULL;
            }
            JSValue result=JS_NewObject(call.ctx);
            if(JS_IsException(result))return result;
            JSValue variableName=JS_NewStringLen(call.ctx,info.name.data(),std::size_t(info.length));
            if(JS_IsException(variableName)||JS_SetPropertyStr(call.ctx,result,"name",variableName)<0||
                JS_SetPropertyStr(call.ctx,result,"size",JS_NewInt32(call.ctx,info.size))<0||
                JS_SetPropertyStr(call.ctx,result,"type",JS_NewUint32(call.ctx,info.type))<0) {
                JS_FreeValue(call.ctx,result);return JS_EXCEPTION;
            }
            return result;
        } else if(op=="bindAttribLocation") {
            const auto index=call.en(1);
            std::string field;
            if(index>=attributeLimit)return fail(GL_INVALID_VALUE);
            if(!call.text(2,uniformNameLimit,field))return JS_HasException(call.ctx)?JS_EXCEPTION:fail(GL_INVALID_VALUE);
            if(field.rfind("webgl_",0)==0||field.rfind("_webgl_",0)==0)return fail(GL_INVALID_OPERATION);
            glBindAttribLocation(name,index,field.c_str());
        } else if(op=="getAttribLocation"||op=="getUniformLocation") {
            std::string field;
            if(!object->linked||!call.text(1,uniformNameLimit,field))return JS_HasException(call.ctx)?JS_EXCEPTION:fail();
            if(op=="getAttribLocation")return JS_NewInt32(call.ctx,glGetAttribLocation(name,field.c_str()));
            const GLint location=glGetUniformLocation(name,field.c_str());
            if(location<0)return JS_NULL;
            for(const auto& pair:uniforms_)if(pair.second.program==id&&pair.second.location==location)return JS_NewUint32(call.ctx,pair.first);
            if(uniforms_.size()>=uniformCountLimit||next_>=INT32_MAX){fail(GL_OUT_OF_MEMORY);return JS_NULL;}
            const auto handle=next_++;uniforms_.emplace(handle,Uniform{id,location});
            return JS_NewUint32(call.ctx,handle);
        } else return fail();
        return JS_UNDEFINED;
    }

    // Resource validation and draw commands are defined below.
    Id* bufferBinding(GLenum target) {
        switch(target) {
        case GL_ARRAY_BUFFER:return &arrayBuffer_;
        case GL_ELEMENT_ARRAY_BUFFER:return &arrays_.at(array_).elements;
        case GL_UNIFORM_BUFFER:return &uniformBuffer_;
        case GL_COPY_READ_BUFFER:return &copyReadBuffer_;
        case GL_COPY_WRITE_BUFFER:return &copyWriteBuffer_;
        case GL_PIXEL_PACK_BUFFER:return &pixelPackBuffer_;
        case GL_PIXEL_UNPACK_BUFFER:return &pixelUnpackBuffer_;
        case GL_TRANSFORM_FEEDBACK_BUFFER:return feedbackBindingCount_?&feedbackBuffer_:nullptr;
        default:return nullptr;
        }
    }
    void flushCommands() noexcept {
        glFlush();
        fencesPendingFlush_=false;
    }
    JSValue fence(std::string_view op,const Call&);
    void destroyFeedback() noexcept;
    void setFeedbackOffsets(const Feedback&,bool append);
    bool feedbackActive(Id program=0) const;
    bool feedbackBound(Id buffer) const;
    bool detachFeedbackBuffer(Id buffer);
    bool canCapture(const Program&,GLenum mode,bool indexed,std::size_t vertices) const;
    bool reflectFeedback(Program&);
    JSValue describeFeedback(const Call&,const Program&);
    JSValue feedback(std::string_view,const Call&);
    JSValue copyBuffer(const Call&,GLenum,Buffer&);
    JSValue readBuffer(const Call&,GLenum,const Buffer&);
    JSValue buffer(std::string_view,const Call&);
    JSValue uniform(std::string_view,const Call&);
    JSValue raster(std::string_view,const Call&,WebGLDrawWarmup*);
    JSValue stencilState(std::string_view,const Call&);
    bool validVertices(std::uint32_t last,std::uint32_t instances) const;
    bool validateDrawTarget(const Program&,bool writesColor);
};

inline JSValue WebGLRenderer::buffer(std::string_view op,const Call& call) {
    if(op=="createBuffer"||op=="createVertexArray") {
        if(!canCreate()){fail(GL_OUT_OF_MEMORY);return JS_NULL;}
        GLuint name=0;
        const auto id=next_++;
        if(op=="createBuffer") {
            glGenBuffers(1,&name);
            if(name)buffers_.emplace(id,Buffer{name,0,0,{}});
        } else {
            glGenVertexArrays(1,&name);
            if(name)arrays_.emplace(id,VertexArray{name});
        }
        return name?JS_NewUint32(call.ctx,id):JS_NULL;
    }
    if(op=="isVertexArray"){
        const auto id=call.en(0);
        const auto* object=id?find(arrays_,id):nullptr;
        return JS_NewBool(call.ctx,object&&glIsVertexArray(object->name));
    }
    if(op=="bindVertexArray"||op=="deleteVertexArray") {
        const auto id=call.null(0)?0:call.en(0);
        auto* object=find(arrays_,id);
        if(!object)return op=="deleteVertexArray"?JS_UNDEFINED:fail();
        if(op=="bindVertexArray") {
            glBindVertexArray(object->name);array_=id;
        } else if(id) {
            if(array_==id){array_=0;glBindVertexArray(arrays_.at(0).name);}
            glDeleteVertexArrays(1,&object->name);arrays_.erase(id);
            return JS_TRUE;
        }
        return JS_UNDEFINED;
    }
    if(op=="getVertexAttrib"){
        const auto index=call.en(0);
        if(index>=attributeLimit){fail(GL_INVALID_VALUE);return JS_NULL;}
        if(call.en(1)!=GL_VERTEX_ATTRIB_ARRAY_DIVISOR){fail(GL_INVALID_ENUM);return JS_NULL;}
        return JS_NewUint32(call.ctx,arrays_.at(array_).attributes[index].divisor);
    }
    if(op=="deleteBuffer") {
        if(call.null(0))return JS_UNDEFINED;
        const auto id=call.en(0);
        auto* object=find(buffers_,id);
        if(!object)return fail();
        if(!detachFeedbackBuffer(id))return fail();
        glDeleteBuffers(1,&object->name);bufferBytes_-=object->size;buffers_.erase(id);
        if(arrayBuffer_==id)arrayBuffer_=0;
        if(uniformBuffer_==id)uniformBuffer_=0;
        if(copyReadBuffer_==id)copyReadBuffer_=0;
        if(copyWriteBuffer_==id)copyWriteBuffer_=0;
        if(pixelPackBuffer_==id)pixelPackBuffer_=0;
        if(pixelUnpackBuffer_==id)pixelUnpackBuffer_=0;
        if(feedbackBuffer_==id)feedbackBuffer_=0;
        for(auto& range:uniformBindings_)if(range.id==id)range={};
        // GL holds deleted objects while other VAOs reference them. Drop
        // those references explicitly so they cannot outlive the budget.
        for(auto& entry:arrays_) {
            auto& array=entry.second;
            const bool used=array.elements==id||std::any_of(array.attributes.begin(),array.attributes.end(),
                [id](const auto& attr){return attr.buffer==id;});
            if(!used)continue;
            // Removing such a VAO and recreating its remaining state releases
            // the deleted buffer's GL reference, including disabled slots.
            glDeleteVertexArrays(1,&array.name);
            glGenVertexArrays(1,&array.name);glBindVertexArray(array.name);
            if(array.elements==id)array.elements=0;
            if(const auto* elements=find(buffers_,array.elements))glBindBuffer(GL_ELEMENT_ARRAY_BUFFER,elements->name);
            for(GLuint i=0;i<attributeLimit;++i) {
                auto& attr=array.attributes[i];
                if(attr.buffer==id)attr.buffer=0;
                if(const auto* vertex=find(buffers_,attr.buffer)) {
                    glBindBuffer(GL_ARRAY_BUFFER,vertex->name);
                    glVertexAttribPointer(i,attr.components,attr.type,attr.normalized,attr.glStride,
                        reinterpret_cast<const void*>(attr.offset));
                }
                if(attr.enabled)glEnableVertexAttribArray(i);
                if(attr.divisor)glVertexAttribDivisor(i,attr.divisor);
            }
        }
        glBindVertexArray(arrays_.at(array_).name);
        const auto* arrayBuffer=find(buffers_,arrayBuffer_);
        glBindBuffer(GL_ARRAY_BUFFER,arrayBuffer?arrayBuffer->name:0);
        return JS_NewBool(call.ctx,true);
    }
    auto& array=arrays_.at(array_);
    if(op=="enableVertexAttribArray"||op=="disableVertexAttribArray"||op=="vertexAttribPointer"||op=="vertexAttribDivisor") {
        const auto index=call.en(0);
        if(index>=attributeLimit)return fail(GL_INVALID_VALUE);
        auto& attr=array.attributes[index];
        if(op=="enableVertexAttribArray") {
            glEnableVertexAttribArray(index);attr.enabled=true;
        } else if(op=="disableVertexAttribArray") {
            glDisableVertexAttribArray(index);attr.enabled=false;
        } else if(op=="vertexAttribDivisor") {
            const auto divisor=call.integer(1);
            if(divisor<0)return fail(GL_INVALID_VALUE);
            glVertexAttribDivisor(index,GLuint(divisor));attr.divisor=GLuint(divisor);
        } else {
            const auto elements=call.integer(1),stride=call.integer(4),offset=call.integer(5);
            const auto type=call.en(2);
            std::size_t componentBytes=0;
            switch(type) {
            case GL_BYTE:case GL_UNSIGNED_BYTE:componentBytes=1;break;
            case GL_SHORT:case GL_UNSIGNED_SHORT:case GL_HALF_FLOAT:componentBytes=2;break;
            case GL_INT:case GL_UNSIGNED_INT:case GL_FLOAT:componentBytes=4;break;
            default:return fail(GL_INVALID_ENUM);
            }
            if(elements<1||elements>4||stride<0||stride>255||offset<0||offset>std::int64_t(bufferLimit))return fail(GL_INVALID_VALUE);
            if(!arrayBuffer_||offset%componentBytes||stride%componentBytes)return fail();
            const bool normal=call.boolean(3);
            glVertexAttribPointer(index,GLint(elements),type,normal,GLsizei(stride),reinterpret_cast<const void*>(std::size_t(offset)));
            const auto bytes=std::size_t(elements)*componentBytes;
            attr={arrayBuffer_,std::size_t(offset),stride?std::size_t(stride):bytes,bytes,attr.enabled,
                GLint(elements),type,normal,GLsizei(stride),attr.divisor};
        }
        return JS_UNDEFINED;
    }
    const auto target=call.en(0);
    if(op=="bindBufferBase"||op=="bindBufferRange") {
        const bool capture=target==GL_TRANSFORM_FEEDBACK_BUFFER&&feedbackBindingCount_;
        if(!capture&&target!=GL_UNIFORM_BUFFER)return fail(GL_INVALID_ENUM);
        auto& feedback=feedbacks_.at(feedbackId_);
        if(capture&&feedback.program)return fail();
        const auto index=call.en(1);
        if(index>=(capture?feedbackBindingCount_:uniformBindingCount()))return fail(GL_INVALID_VALUE);
        const auto id=call.null(2)?0:call.en(2);
        auto* object=find(buffers_,id);
        if(id&&(!object||object->target==GL_ELEMENT_ARRAY_BUFFER))return fail();
        BufferRange range{id};
        if(op=="bindBufferRange"&&object) {
            const auto offset=call.integer(3),size=call.integer(4);
            GLint alignment=4;
            if(!capture)glGetIntegerv(GL_UNIFORM_BUFFER_OFFSET_ALIGNMENT,&alignment);
            if(offset<0||size<=0||std::uint64_t(offset)>object->size||
                std::uint64_t(size)>object->size-std::size_t(offset)||alignment<1||offset%alignment||(capture&&size%4))
                return fail(GL_INVALID_VALUE);
            glBindBufferRange(target,index,object->name,GLintptr(offset),GLsizeiptr(size));
            range.offset=std::size_t(offset);range.length=std::size_t(size);
        } else glBindBufferBase(target,index,object?object->name:0);
        if(const auto error=glGetError();error!=GL_NO_ERROR)return fail(error);
        if(capture) {
            feedbackBuffer_=id;
            feedback.ranges[index]=range;
        } else {
            uniformBuffer_=id;
            uniformBindings_[index]=range;
        }
        if(object&&!object->target)object->target=target;
        return JS_UNDEFINED;
    }
    auto* binding=bufferBinding(target);
    if(!binding) {
        fail(GL_INVALID_ENUM);
        return op=="getBufferParameter"?JS_NULL:JS_UNDEFINED;
    }
    if(op=="bindBuffer") {
        const auto id=call.null(1)?0:call.en(1);
        auto* object=find(buffers_,id);
        const bool copy=target==GL_COPY_READ_BUFFER||target==GL_COPY_WRITE_BUFFER;
        if(id&&(!object||(!copy&&object->target&&
            ((object->target==GL_ELEMENT_ARRAY_BUFFER)!=(target==GL_ELEMENT_ARRAY_BUFFER)))))return fail();
        glBindBuffer(target,object?object->name:0);
        if(const auto error=glGetError();error!=GL_NO_ERROR)return fail(error);
        if(object&&!object->target)object->target=target;
        *binding=id;
        return JS_UNDEFINED;
    }

    auto* object=find(buffers_,*binding);
    if(op=="getBufferParameter") {
        const auto pname=call.en(1);
        if(pname!=GL_BUFFER_SIZE&&pname!=GL_BUFFER_USAGE)fail(GL_INVALID_ENUM);
        else if(!object)fail();
        else {
            GLint value=0;
            glGetBufferParameteriv(target,pname,&value);
            return JS_NewInt32(call.ctx,value);
        }
        return JS_NULL;
    }
    if(!object)return fail();
    if(op=="copyBufferSubData")return copyBuffer(call,target,*object);
    if(op=="getBufferSubData") {
        if((target==GL_TRANSFORM_FEEDBACK_BUFFER&&feedbackActive())||
            (target!=GL_TRANSFORM_FEEDBACK_BUFFER&&feedbackBound(*binding)))return fail();
        return readBuffer(call,target,*object);
    }
    if(op!="bufferData"&&op!="bufferSubData")return fail();
    if((target!=GL_TRANSFORM_FEEDBACK_BUFFER&&feedbackBound(*binding))||
        (target==GL_TRANSFORM_FEEDBACK_BUFFER&&feedbackActive()))return fail();
    const bool indices=object->target==GL_ELEMENT_ARRAY_BUFFER;
    if(op=="bufferSubData") {
        const auto destination=call.integer(1);
        if(destination<0||std::uint64_t(destination)>object->size)return fail(GL_INVALID_VALUE);
        Bytes source{call.ctx};
        if(!source.read(call.value(2)))return JS_HasException(call.ctx)?JS_EXCEPTION:fail(GL_INVALID_VALUE);
        std::size_t offset=0,length=0;
        if((call.count>3&&JS_GetTypedArrayType(call.value(2))<0)||!source.elementSize||
            !call.range(3,source.size/source.elementSize,offset,length))return fail(GL_INVALID_VALUE);
        offset*=source.elementSize;length*=source.elementSize;
        if(length>object->size-std::size_t(destination))return fail(GL_INVALID_VALUE);
        if(!length)return JS_UNDEFINED;
        const auto* data=source.data+offset;
        glBufferSubData(target,GLintptr(destination),GLsizeiptr(length),data);
        if(const auto error=glGetError();error!=GL_NO_ERROR)return fail(error);
        if(indices)std::memcpy(object->indices.data()+destination,data,length);
        return JS_UNDEFINED;
    }
    const auto usage=call.en(2);
    if(usage!=GL_STREAM_DRAW&&usage!=GL_STATIC_DRAW&&usage!=GL_DYNAMIC_DRAW&&
        usage!=GL_STREAM_READ&&usage!=GL_STATIC_READ&&usage!=GL_DYNAMIC_READ&&
        usage!=GL_STREAM_COPY&&usage!=GL_STATIC_COPY&&usage!=GL_DYNAMIC_COPY)return fail(GL_INVALID_ENUM);
    Bytes source{call.ctx};
    const bool allocate=JS_IsNumber(call.value(1));
    if(allocate) {
        const auto size=call.integer(1);
        if(size<0||size>std::int64_t(bufferLimit))return fail(GL_INVALID_VALUE);
        source.size=std::size_t(size);
    } else if(!source.read(call.value(1)))return JS_HasException(call.ctx)?JS_EXCEPTION:fail(GL_INVALID_VALUE);
    const auto live=bufferBytes_-object->size;
    if(source.size>bufferLimit-live)return fail(GL_OUT_OF_MEMORY);
    std::vector<std::uint8_t> copy;
    if(allocate||indices) {
        copy.resize(source.size);
        if(source.data&&source.size)std::memcpy(copy.data(),source.data,source.size);
        source.data=copy.data();
    }
    glBufferData(target,GLsizeiptr(source.size),source.data,usage);
    if(const auto error=glGetError();error!=GL_NO_ERROR)return fail(error);
    if(indices)object->indices=std::move(copy);
    object->size=source.size;bufferBytes_=live+source.size;
    return JS_UNDEFINED;
}

inline JSValue WebGLRenderer::fence(std::string_view op,const Call& call) {
    if(op=="flush") {
        flushCommands();
        return JS_UNDEFINED;
    }
    if(op=="fenceSync") {
        if(call.en(0)!=GL_SYNC_GPU_COMMANDS_COMPLETE)fail(GL_INVALID_ENUM);
        else if(call.en(1)!=0)fail(GL_INVALID_VALUE);
        else if(!canCreate())fail(GL_OUT_OF_MEMORY);
        else if(const auto handle=glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE,0)) {
            const auto id=next_++;
            fences_.emplace(id,Fence{handle,batchEpoch_});
            fencesPendingFlush_=true;
            return JS_NewUint32(call.ctx,id);
        }
        return JS_NULL;
    }
    const auto id=call.en(0);
    auto* object=find(fences_,id);
    if(op=="isSync")return JS_NewBool(call.ctx,object!=nullptr);
    if(op=="deleteSync") {
        if(object) {
            glDeleteSync(object->handle);
            fences_.erase(id);
        }
        return JS_UNDEFINED;
    }
    const bool wait=op=="clientWaitSync";
    if(!object) {
        fail(GL_INVALID_VALUE);
        return wait?JS_NewUint32(call.ctx,GL_WAIT_FAILED):JS_NULL;
    }
    if(op=="waitSync") {
        if(call.en(1)!=0||call.integer(2)!=-1)return fail(GL_INVALID_VALUE);
        // This script has one context and its commands already execute in order.
        return JS_UNDEFINED;
    }
    if(wait) {
        const auto flags=call.en(1);
        if((flags&~GL_SYNC_FLUSH_COMMANDS_BIT)||call.integer(2)!=0) {
            fail(GL_INVALID_OPERATION);
            return JS_NewUint32(call.ctx,GL_WAIT_FAILED);
        }
        if(!object->signaled&&flags)flushCommands();
    } else if(op=="getSyncParameter") {
        switch(call.en(1)) {
        case GL_OBJECT_TYPE:return JS_NewUint32(call.ctx,GL_SYNC_FENCE);
        case GL_SYNC_CONDITION:return JS_NewUint32(call.ctx,GL_SYNC_GPU_COMMANDS_COMPLETE);
        case GL_SYNC_FLAGS:return JS_NewUint32(call.ctx,0);
        case GL_SYNC_STATUS:break;
        default:fail(GL_INVALID_ENUM);return JS_NULL;
        }
    } else return fail();
    // The outer command batch is a turn of the wallpaper event loop.
    // Hold a fence's observed state stable until control returns to the host.
    if(!object->signaled&&object->observedEpoch!=batchEpoch_) {
        const auto state=glClientWaitSync(object->handle,0,0);
        if(state==GL_WAIT_FAILED) {
            const auto error=glGetError();
            fail(error==GL_NO_ERROR?GL_INVALID_OPERATION:error);
            return wait?JS_NewUint32(call.ctx,GL_WAIT_FAILED):JS_NULL;
        }
        object->observedEpoch=batchEpoch_;
        object->signaled=state==GL_ALREADY_SIGNALED||state==GL_CONDITION_SATISFIED;
    }
    const auto state=wait?(object->signaled?GL_ALREADY_SIGNALED:GL_TIMEOUT_EXPIRED):
        object->signaled?GL_SIGNALED:GL_UNSIGNALED;
    return JS_NewUint32(call.ctx,state);
}

inline JSValue WebGLRenderer::copyBuffer(const Call& call,GLenum readTarget,Buffer& source) {
    const auto writeTarget=call.en(1);
    const auto* binding=bufferBinding(writeTarget);
    if(!binding)return fail(GL_INVALID_ENUM);
    auto* destination=find(buffers_,*binding);
    if(!destination)return fail();
    const auto* readBinding=bufferBinding(readTarget);
    if((readTarget!=GL_TRANSFORM_FEEDBACK_BUFFER&&feedbackBound(*readBinding))||
        (writeTarget!=GL_TRANSFORM_FEEDBACK_BUFFER&&feedbackBound(*binding))||
        ((readTarget==GL_TRANSFORM_FEEDBACK_BUFFER||writeTarget==GL_TRANSFORM_FEEDBACK_BUFFER)&&feedbackActive()))
        return fail();
    const bool indices=source.target==GL_ELEMENT_ARRAY_BUFFER;
    if(indices!=(destination->target==GL_ELEMENT_ARRAY_BUFFER))return fail();
    const auto from=call.integer(2),to=call.integer(3),length=call.integer(4);
    if(from<0||to<0||length<0||std::uint64_t(from+length)>source.size||
        std::uint64_t(to+length)>destination->size)return fail(GL_INVALID_VALUE);
    if(!length)return JS_UNDEFINED;
    if(&source==destination&&from<to+length&&to<from+length)return fail(GL_INVALID_VALUE);
    glCopyBufferSubData(readTarget,writeTarget,GLintptr(from),GLintptr(to),GLsizeiptr(length));
    if(const auto error=glGetError();error!=GL_NO_ERROR)return fail(error);
    if(indices)std::memcpy(destination->indices.data()+to,source.indices.data()+from,std::size_t(length));
    return JS_UNDEFINED;
}

inline JSValue WebGLRenderer::readBuffer(const Call& call,GLenum target,const Buffer& source) {
    const auto from=call.integer(1);
    if(from<0||JS_GetTypedArrayType(call.value(2))<0)return fail(GL_INVALID_VALUE);
    Bytes destination{call.ctx};
    if(!destination.read(call.value(2)))return JS_HasException(call.ctx)?JS_EXCEPTION:fail(GL_INVALID_VALUE);
    std::size_t offset=0,length=0;
    if(!destination.elementSize||!call.range(3,destination.size/destination.elementSize,offset,length))
        return fail(GL_INVALID_VALUE);
    offset*=destination.elementSize;length*=destination.elementSize;
    if(std::uint64_t(from)>source.size||length>source.size-std::size_t(from))return fail();
    if(length)glGetBufferSubData(target,GLintptr(from),GLsizeiptr(length),destination.data+offset);
    return JS_UNDEFINED;
}

inline JSValue WebGLRenderer::uniform(std::string_view op,const Call& call) {
    if(call.null(0))return JS_UNDEFINED;
    const auto handle=call.en(0);
    const auto* location=find(uniforms_,handle);
    if(!location||location->program!=program_)return fail();
    const auto at=location->location;
    const auto putFloats=[at](GLsizei components,GLsizei count,const GLfloat* values) {
        switch(components){
        case 1:glUniform1fv(at,count,values);break;
        case 2:glUniform2fv(at,count,values);break;
        case 3:glUniform3fv(at,count,values);break;
        case 4:glUniform4fv(at,count,values);break;
        }
    };
    const auto putUnsigned=[at](GLsizei components,GLsizei count,const GLuint* values) {
        switch(components){
        case 1:glUniform1uiv(at,count,values);break;
        case 2:glUniform2uiv(at,count,values);break;
        case 3:glUniform3uiv(at,count,values);break;
        case 4:glUniform4uiv(at,count,values);break;
        }
    };
    if(op=="uniformMatrix4fv") {
        if(call.boolean(1))return fail(GL_INVALID_VALUE);
        Bytes data{call.ctx};
        if(JS_GetTypedArrayType(call.value(2))!=JS_TYPED_ARRAY_FLOAT32||!data.read(call.value(2))||
            !data.size||data.size%(sizeof(float)*16)||data.size>sizeof(float)*16*128)
            return JS_HasException(call.ctx)?JS_EXCEPTION:fail(GL_INVALID_VALUE);
        glUniformMatrix4fv(at,GLsizei(data.size/(sizeof(float)*16)),GL_FALSE,reinterpret_cast<const GLfloat*>(data.data));
    } else if(op.size()==10&&op[7]>='1'&&op[7]<='4'&&op.substr(8)=="fv") {
        const GLsizei components=op[7]-'0';
        Bytes data{call.ctx};
        if(JS_GetTypedArrayType(call.value(1))!=JS_TYPED_ARRAY_FLOAT32||!data.read(call.value(1)))
            return JS_HasException(call.ctx)?JS_EXCEPTION:fail(GL_INVALID_VALUE);
        const auto available=data.size/sizeof(GLfloat);
        std::size_t offset=0,length=0;
        if(!call.range(2,available,offset,length)||length%std::size_t(components)||
            length<std::size_t(components)||length>128*std::size_t(components))return fail(GL_INVALID_VALUE);
        putFloats(components,GLsizei(length/std::size_t(components)),reinterpret_cast<const GLfloat*>(data.data)+offset);
    } else if(op.size()==11&&op[7]>='1'&&op[7]<='4'&&op.substr(8)=="uiv") {
        const auto components=std::size_t(op[7]-'0');
        Bytes data{call.ctx};
        if(JS_GetTypedArrayType(call.value(1))!=JS_TYPED_ARRAY_UINT32||!data.read(call.value(1)))
            return JS_HasException(call.ctx)?JS_EXCEPTION:fail(GL_INVALID_VALUE);
        const auto available=data.size/sizeof(GLuint);
        std::size_t offset=0,length=0;
        if(!call.range(2,available,offset,length)||length%components||
            length<components||length>128*components)return fail(GL_INVALID_VALUE);
        putUnsigned(GLsizei(components),GLsizei(length/components),
            reinterpret_cast<const GLuint*>(data.data)+offset);
    } else if(op.size()==10&&op[7]>='1'&&op[7]<='4'&&op.substr(8)=="ui") {
        const GLsizei components=op[7]-'0';
        GLuint values[4]{};
        for(int i=0;i<components;++i) {
            const auto value=call.integer(i+1);
            if(value<0||std::uint64_t(value)>UINT32_MAX)return fail(GL_INVALID_VALUE);
            values[i]=GLuint(value);
        }
        putUnsigned(components,1,values);
    } else if(op.size()==9&&op[7]>='1'&&op[7]<='4') {
        const GLsizei components=op[7]-'0';
        if(op[8]=='f') {
            const GLfloat values[]={call.scalar(1),call.scalar(2),call.scalar(3),call.scalar(4)};
            putFloats(components,1,values);
        } else if(op[8]=='i') {
            GLint values[4]{};
            for(int i=0;i<components;++i) {
                const auto value=call.integer(i+1);
                if(value<INT32_MIN||value>INT32_MAX)return fail(GL_INVALID_VALUE);
                values[i]=GLint(value);
            }
            switch(components){
            case 1:glUniform1iv(at,1,values);break;
            case 2:glUniform2iv(at,1,values);break;
            case 3:glUniform3iv(at,1,values);break;
            case 4:glUniform4iv(at,1,values);break;
            }
        } else return fail();
    } else return fail();
    return JS_UNDEFINED;
}

inline bool WebGLRenderer::validVertices(std::uint32_t last,std::uint32_t instances) const {
    for(const auto& attr:arrays_.at(array_).attributes) {
        if(!attr.enabled)continue;
        if(feedbackBound(attr.buffer))return false;
        const auto it=buffers_.find(attr.buffer);
        if(it==buffers_.end())return false;
        const auto element=attr.divisor?(instances-1)/attr.divisor:last;
        const auto end=std::uint64_t(attr.offset)+std::uint64_t(element)*attr.stride+attr.bytes;
        if(end>it->second.size)return false;
    }
    return true;
}

inline bool WebGLRenderer::validateDrawTarget(const Program& program,bool writesColor) {
    for(const auto& block:program.blocks) {
        if(block.binding>=uniformBindings_.size()){fail();return false;}
        const auto& range=uniformBindings_[block.binding];
        const auto* buffer=find(buffers_,range.id);
        if(!buffer||feedbackBound(range.id)||range.offset>buffer->size){fail();return false;}
        const auto available=buffer->size-range.offset;
        if((range.length&&range.length>available)||(range.length?range.length:available)<block.bytes) {
            fail();return false;
        }
    }
    const auto error=targets_.drawError(program.name,program.samplers,program.outputs,writesColor);
    if(error!=GL_NO_ERROR){fail(error);return false;}
    if(stencilTest_&&targets_.drawHasStencil(stencil_)){
        constexpr GLint limit=255;
        if(((frontStencil_.writeMask^backStencil_.writeMask)&limit)||
            ((frontStencil_.valueMask^backStencil_.valueMask)&limit)||
            std::clamp(frontStencil_.reference,0,limit)!=std::clamp(backStencil_.reference,0,limit)){
            fail(GL_INVALID_OPERATION);return false;
        }
    }
    return true;
}

inline JSValue WebGLRenderer::stencilState(std::string_view op,const Call& call){
    const bool separate=op.size()>=8&&op.substr(op.size()-8)=="Separate";
    const auto face=separate?call.en(0):GL_FRONT_AND_BACK;
    if(face!=GL_FRONT&&face!=GL_BACK&&face!=GL_FRONT_AND_BACK)return fail(GL_INVALID_ENUM);
    const int first=separate?1:0;
    if(op=="stencilMask"||op=="stencilMaskSeparate"){
        const auto mask=call.en(first);
        if(face!=GL_BACK)frontStencil_.writeMask=mask;
        if(face!=GL_FRONT)backStencil_.writeMask=mask;
        glStencilMaskSeparate(face,mask);
    } else if(op=="stencilFunc"||op=="stencilFuncSeparate"){
        const auto func=call.en(first);
        if(func<GL_NEVER||func>GL_ALWAYS)return fail(GL_INVALID_ENUM);
        const auto value=call.integer(first+1);
        if(value<INT32_MIN||value>INT32_MAX)return fail(GL_INVALID_VALUE);
        const auto ref=GLint(value);
        const auto mask=call.en(first+2);
        if(face!=GL_BACK){frontStencil_.reference=ref;frontStencil_.valueMask=mask;}
        if(face!=GL_FRONT){backStencil_.reference=ref;backStencil_.valueMask=mask;}
        glStencilFuncSeparate(face,func,ref,mask);
    } else {
        const GLenum operations[]{call.en(first),call.en(first+1),call.en(first+2)};
        for(const auto operation:operations){
            switch(operation){
            case GL_ZERO:case GL_KEEP:case GL_REPLACE:case GL_INCR:case GL_DECR:
            case GL_INVERT:case GL_INCR_WRAP:case GL_DECR_WRAP:break;
            default:return fail(GL_INVALID_ENUM);
            }
        }
        glStencilOpSeparate(face,operations[0],operations[1],operations[2]);
    }
    return JS_UNDEFINED;
}

inline JSValue WebGLRenderer::raster(std::string_view op,const Call& call,WebGLDrawWarmup* warmup) {
    if(op=="getParameter") {
        const auto pname=call.en(0);
        if(const auto value=targets_.anisotropyParameter(pname))return JS_NewFloat64(call.ctx,*value);
        if(const auto value=targets_.parameter(pname))return JS_NewInt32(call.ctx,*value);
        switch(pname) {
        case GL_COMPRESSED_TEXTURE_FORMATS:return targets_.compressedTextureFormats(call.ctx);
        case maxClientWaitTimeoutWebGL:return JS_NewInt32(call.ctx,0);
        case GL_PIXEL_PACK_BUFFER_BINDING:return JS_NewUint32(call.ctx,pixelPackBuffer_);
        case GL_PIXEL_UNPACK_BUFFER_BINDING:return JS_NewUint32(call.ctx,pixelUnpackBuffer_);
        case GL_TRANSFORM_FEEDBACK_BINDING:return JS_NewUint32(call.ctx,feedbackId_);
        case GL_TRANSFORM_FEEDBACK_ACTIVE:return JS_NewBool(call.ctx,feedbacks_.at(feedbackId_).program!=0);
        case GL_TRANSFORM_FEEDBACK_PAUSED:return JS_NewBool(call.ctx,feedbacks_.at(feedbackId_).paused);
        case GL_VERTEX_ARRAY_BINDING:return JS_NewUint32(call.ctx,array_);
        case GL_FRAGMENT_SHADER_DERIVATIVE_HINT:{
            if(legacyWebGL_&&!legacyDerivatives_){fail(GL_INVALID_ENUM);return JS_NULL;}
            GLint value=0;glGetIntegerv(pname,&value);return JS_NewInt32(call.ctx,value);
        }
        case GL_MAX_TRANSFORM_FEEDBACK_SEPARATE_ATTRIBS:return JS_NewUint32(call.ctx,feedbackBindingCount_);
        case GL_MAX_VERTEX_ATTRIBS:return JS_NewInt32(call.ctx,attributeLimit);
        case GL_MAX_TEXTURE_SIZE:return JS_NewInt32(call.ctx,targets_.maxTextureSize());
        case GL_MAX_RENDERBUFFER_SIZE:return JS_NewInt32(call.ctx,targets_.maxRenderbufferSize());
        case GL_MAX_UNIFORM_BUFFER_BINDINGS:return JS_NewUint32(call.ctx,uniformBindingCount());
        case GL_BLEND:case GL_CULL_FACE:case GL_DEPTH_TEST:case GL_DITHER:case GL_POLYGON_OFFSET_FILL:
        case GL_SCISSOR_TEST:case GL_STENCIL_TEST:case GL_SAMPLE_ALPHA_TO_COVERAGE:case GL_SAMPLE_COVERAGE:
        case GL_RASTERIZER_DISCARD:return JS_NewBool(call.ctx,glIsEnabled(pname));
        case GL_DEPTH_BITS:case GL_STENCIL_BITS:{
            const bool depth=pname==GL_DEPTH_BITS;
            const GLenum point=depth?GL_DEPTH_ATTACHMENT:GL_STENCIL_ATTACHMENT;
            GLint type=GL_NONE,value=0;
            glGetFramebufferAttachmentParameteriv(GL_DRAW_FRAMEBUFFER,point,GL_FRAMEBUFFER_ATTACHMENT_OBJECT_TYPE,&type);
            if(type!=GL_NONE)glGetFramebufferAttachmentParameteriv(GL_DRAW_FRAMEBUFFER,point,
                depth?GL_FRAMEBUFFER_ATTACHMENT_DEPTH_SIZE:GL_FRAMEBUFFER_ATTACHMENT_STENCIL_SIZE,&value);
            return JS_NewInt32(call.ctx,value);
        }
        case GL_DEPTH_WRITEMASK:{
            GLboolean value=GL_FALSE;glGetBooleanv(pname,&value);
            return JS_NewBool(call.ctx,value);
        }
        case GL_DEPTH_CLEAR_VALUE:case GL_POLYGON_OFFSET_FACTOR:case GL_POLYGON_OFFSET_UNITS:{
            GLfloat value=0;glGetFloatv(pname,&value);
            return JS_NewFloat64(call.ctx,value);
        }
        case GL_STENCIL_REF:return JS_NewInt32(call.ctx,frontStencil_.reference);
        case GL_STENCIL_BACK_REF:return JS_NewInt32(call.ctx,backStencil_.reference);
        case GL_STENCIL_VALUE_MASK:return JS_NewUint32(call.ctx,frontStencil_.valueMask);
        case GL_STENCIL_BACK_VALUE_MASK:return JS_NewUint32(call.ctx,backStencil_.valueMask);
        case GL_STENCIL_WRITEMASK:return JS_NewUint32(call.ctx,frontStencil_.writeMask);
        case GL_STENCIL_BACK_WRITEMASK:return JS_NewUint32(call.ctx,backStencil_.writeMask);
        case GL_CULL_FACE_MODE:case GL_FRONT_FACE:case GL_BLEND_EQUATION_RGB:case GL_BLEND_EQUATION_ALPHA:
        case GL_BLEND_SRC_RGB:case GL_BLEND_DST_RGB:case GL_BLEND_SRC_ALPHA:case GL_BLEND_DST_ALPHA:
        case GL_MAX_UNIFORM_BLOCK_SIZE:case GL_UNIFORM_BUFFER_OFFSET_ALIGNMENT:case GL_DEPTH_FUNC:
        case GL_STENCIL_CLEAR_VALUE:case GL_STENCIL_FUNC:case GL_STENCIL_BACK_FUNC:
        case GL_STENCIL_FAIL:case GL_STENCIL_BACK_FAIL:case GL_STENCIL_PASS_DEPTH_FAIL:
        case GL_STENCIL_BACK_PASS_DEPTH_FAIL:case GL_STENCIL_PASS_DEPTH_PASS:case GL_STENCIL_BACK_PASS_DEPTH_PASS:{
            GLint value=0;
            glGetIntegerv(pname,&value);
            return JS_NewInt32(call.ctx,value);
        }
        case GL_BLEND_COLOR:case GL_COLOR_CLEAR_VALUE:case GL_DEPTH_RANGE:{
            GLfloat values[4]{};
            glGetFloatv(pname,values);
            const int count=pname==GL_DEPTH_RANGE?2:4;
            JSValue buffer=JS_NewArrayBufferCopy(call.ctx,reinterpret_cast<const std::uint8_t*>(values),count*sizeof(GLfloat));
            if(JS_IsException(buffer))return buffer;
            JSValue arguments[]{buffer,JS_NewInt32(call.ctx,0),JS_NewInt32(call.ctx,count)};
            JSValue result=JS_NewTypedArray(call.ctx,3,arguments,JS_TYPED_ARRAY_FLOAT32);
            JS_FreeValue(call.ctx,buffer);
            return result;
        }
        case GL_MAX_VIEWPORT_DIMS:case GL_VIEWPORT:case GL_SCISSOR_BOX:{
            GLint values[4]{};
            glGetIntegerv(pname,values);
            const bool limits=pname==GL_MAX_VIEWPORT_DIMS;
            if(limits){
                values[0]=std::min(values[0],4096);
                values[1]=std::min(values[1],4096);
            }
            const int count=limits?2:4;
            JSValue buffer=JS_NewArrayBufferCopy(call.ctx,reinterpret_cast<const std::uint8_t*>(values),count*sizeof(GLint));
            if(JS_IsException(buffer))return buffer;
            JSValue arguments[]{buffer,JS_NewInt32(call.ctx,0),JS_NewInt32(call.ctx,count)};
            JSValue result=JS_NewTypedArray(call.ctx,3,arguments,JS_TYPED_ARRAY_INT32);
            JS_FreeValue(call.ctx,buffer);return result;
        }
        case GL_VENDOR:return JS_NewString(call.ctx,"LiveShell");
        case GL_RENDERER:return JS_NewString(call.ctx,legacyWebGL_?"LiveShell WebGL":"LiveShell WebGL2");
        case GL_VERSION:return JS_NewString(call.ctx,legacyWebGL_?"WebGL 1.0 (LiveShell subset)":"WebGL 2.0 (LiveShell subset)");
        case GL_SHADING_LANGUAGE_VERSION:return JS_NewString(call.ctx,legacyWebGL_?
            "WebGL GLSL ES 1.00 (LiveShell subset)":"WebGL GLSL ES 3.00 (LiveShell subset)");
        default:fail(GL_INVALID_ENUM);return JS_NULL;
        }
    }
    if(op=="viewport"||op=="scissor") {
        const auto x=call.integer(0),y=call.integer(1),w=call.integer(2),h=call.integer(3);
        if(x<-65536||x>65536||y<-65536||y>65536||w<0||w>65536||h<0||h>65536)return fail(GL_INVALID_VALUE);
        if(op=="viewport")glViewport(GLint(x),GLint(y),GLsizei(w),GLsizei(h));
        else glScissor(GLint(x),GLint(y),GLsizei(w),GLsizei(h));
    } else if(op=="hint") {
        const auto target=call.en(0),mode=call.en(1);
        if(target!=GL_FRAGMENT_SHADER_DERIVATIVE_HINT||(legacyWebGL_&&!legacyDerivatives_)||
            (mode!=GL_FASTEST&&mode!=GL_NICEST&&mode!=GL_DONT_CARE))return fail(GL_INVALID_ENUM);
        glHint(target,mode);
    } else if(op=="enable"||op=="disable"||op=="isEnabled") {
        const auto capability=call.en(0);
        switch(capability) {
        case GL_BLEND:case GL_CULL_FACE:case GL_DEPTH_TEST:case GL_DITHER:case GL_POLYGON_OFFSET_FILL:
        case GL_SCISSOR_TEST:case GL_STENCIL_TEST:case GL_SAMPLE_ALPHA_TO_COVERAGE:case GL_SAMPLE_COVERAGE:
        case GL_RASTERIZER_DISCARD:break;
        default:return fail(GL_INVALID_ENUM);
        }
        if(op=="isEnabled")return JS_NewBool(call.ctx,glIsEnabled(capability));
        const bool enabled=op=="enable";
        if(enabled)glEnable(capability);else glDisable(capability);
        if(capability==GL_RASTERIZER_DISCARD)discard_=enabled;
        if(capability==GL_STENCIL_TEST)stencilTest_=enabled;
    } else if(op=="cullFace") {
        const auto mode=call.en(0);
        if(mode!=GL_FRONT&&mode!=GL_BACK&&mode!=GL_FRONT_AND_BACK)return fail(GL_INVALID_ENUM);
        glCullFace(mode);
    } else if(op=="frontFace") {
        const auto mode=call.en(0);
        if(mode!=GL_CW&&mode!=GL_CCW)return fail(GL_INVALID_ENUM);
        glFrontFace(mode);
    } else if(op=="polygonOffset") {
        glPolygonOffset(call.scalar(0),call.scalar(1));
    } else if(op=="depthRange") {
        const auto nearDepth=call.scalar(0),farDepth=call.scalar(1);
        if(nearDepth>farDepth)return fail(GL_INVALID_OPERATION);
        glDepthRange(nearDepth,farDepth);
    } else if(op=="blendFunc")glBlendFunc(call.en(0),call.en(1));
    else if(op=="blendFuncSeparate") {
        const GLenum factors[]{call.en(0),call.en(1),call.en(2),call.en(3)};
        for(const auto factor:factors) {
            switch(factor) {
            case GL_ZERO:case GL_ONE:case GL_SRC_COLOR:case GL_ONE_MINUS_SRC_COLOR:case GL_DST_COLOR:case GL_ONE_MINUS_DST_COLOR:
            case GL_SRC_ALPHA:case GL_ONE_MINUS_SRC_ALPHA:case GL_DST_ALPHA:case GL_ONE_MINUS_DST_ALPHA:
            case GL_CONSTANT_COLOR:case GL_ONE_MINUS_CONSTANT_COLOR:case GL_CONSTANT_ALPHA:
            case GL_ONE_MINUS_CONSTANT_ALPHA:case GL_SRC_ALPHA_SATURATE:break;
            default:return fail(GL_INVALID_ENUM);
            }
        }
        glBlendFuncSeparate(factors[0],factors[1],factors[2],factors[3]);
    } else if(op=="blendColor") {
        glBlendColor(call.scalar(0),call.scalar(1),call.scalar(2),call.scalar(3));
    } else if(op=="blendEquation"||op=="blendEquationSeparate") {
        const auto rgb=call.en(0);
        const auto alpha=op=="blendEquationSeparate"?call.en(1):rgb;
        const auto valid=[&](GLenum mode) {
            return mode==GL_FUNC_ADD||mode==GL_FUNC_SUBTRACT||mode==GL_FUNC_REVERSE_SUBTRACT||
                ((!legacyWebGL_||legacyBlendMinMax_)&&(mode==GL_MIN||mode==GL_MAX));
        };
        if(!valid(rgb)||!valid(alpha))return fail(GL_INVALID_ENUM);
        glBlendEquationSeparate(rgb,alpha);
    } else if(op=="colorMask") {
        const bool red=JS_ToBool(call.ctx,call.value(0))>0,green=JS_ToBool(call.ctx,call.value(1))>0;
        const bool blue=JS_ToBool(call.ctx,call.value(2))>0,alpha=JS_ToBool(call.ctx,call.value(3))>0;
        glColorMask(red,green,blue,alpha);
        colorWrites_=red||green||blue||alpha;
    }
    else if(op=="depthFunc")glDepthFunc(call.en(0));
    else if(op=="depthMask")glDepthMask(call.boolean(0));
    else if(op=="clearDepth")glClearDepth(call.scalar(0));
    else if(op=="clearStencil"){
        const auto value=call.integer(0);
        if(value<INT32_MIN||value>INT32_MAX)return fail(GL_INVALID_VALUE);
        glClearStencil(GLint(value));
    }
    else if(op=="stencilMask"||op=="stencilMaskSeparate"||op=="stencilFunc"||op=="stencilFuncSeparate"||
        op=="stencilOp"||op=="stencilOpSeparate")return stencilState(op,call);
    else if(op=="clearColor"){
        const bool clamp=legacyWebGL_&&!targets_.legacyFloatingColorEnabled();
        const auto channel=[&](int index) {
            const auto value=call.scalar(index);
            return clamp?std::clamp(value,0.0f,1.0f):value;
        };
        glClearColor(channel(0),channel(1),channel(2),channel(3));
    }
    else if(op=="clear") {
        const auto mask=call.en(0);
        if(mask&~(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT|GL_STENCIL_BUFFER_BIT))return fail(GL_INVALID_VALUE);
        if(const auto error=targets_.clearError(mask);error!=GL_NO_ERROR)return fail(error);
        glClear(mask);
        if((mask&GL_COLOR_BUFFER_BIT)&&colorWrites_&&targets_.writesDefaultColor())markDefaultDirty();
    } else if(op=="drawArrays"||op=="drawElements"||op=="drawArraysInstanced"||op=="drawElementsInstanced") {
        const auto mode=call.en(0);
        const bool indexed=op=="drawElements"||op=="drawElementsInstanced";
        const bool instanced=op=="drawArraysInstanced"||op=="drawElementsInstanced";
        const auto count=call.integer(indexed?1:2);
        const auto instances=instanced?call.integer(indexed?4:3):1;
        if(mode>GL_TRIANGLE_FAN)return fail(GL_INVALID_ENUM);
        if(count<0||count>vertexLimit||instances<0||instances>vertexLimit||
            count*instances>vertexLimit)return fail(GL_INVALID_VALUE);
        auto* active=find(programs_,program_);
        if(!active||!active->linked)return fail();
        auto& capture=feedbacks_.at(feedbackId_);
        const bool capturing=capture.program&&!capture.paused;
        std::size_t captured=0;
        if(capturing) {
            const auto primitiveSize=mode==GL_POINTS?1:mode==GL_LINES?2:3;
            captured=std::size_t((count/primitiveSize)*primitiveSize*instances);
            if(!canCapture(*active,mode,indexed,captured))return fail();
        }
        if(!count||!instances)return JS_UNDEFINED;
        GLenum type=GL_NONE;
        GLint first=0;
        std::size_t offset=0;
        if(indexed) {
            type=call.en(2);
            if(type==GL_UNSIGNED_INT&&legacyWebGL_&&!legacyUintIndices_)return fail(GL_INVALID_ENUM);
            const unsigned indexSize=type==GL_UNSIGNED_BYTE?1:type==GL_UNSIGNED_SHORT?2:type==GL_UNSIGNED_INT?4:0;
            if(!indexSize)return fail(GL_INVALID_ENUM);
            const auto byteOffset=call.integer(3);
            if(byteOffset<0)return fail(GL_INVALID_VALUE);
            const auto* elements=find(buffers_,arrays_.at(array_).elements);
            if(!elements||byteOffset%indexSize||
                std::uint64_t(byteOffset)+std::uint64_t(count)*indexSize>elements->indices.size())return fail();
            offset=std::size_t(byteOffset);
            std::uint32_t last=0;
            for(std::size_t i=0;i<std::size_t(count);++i) {
                std::uint32_t value=0;
                std::memcpy(&value,elements->indices.data()+offset+i*indexSize,indexSize);
                last=std::max(last,value);
            }
            if(!validVertices(last,std::uint32_t(instances)))return fail();
        } else {
            const auto start=call.integer(1);
            if(start<0||start+count>vertexLimit)return fail(GL_INVALID_VALUE);
            if(!validVertices(std::uint32_t(start+count-1),std::uint32_t(instances)))return fail();
            first=GLint(start);
        }
        // Desktop GL leaves unwritten color outputs undefined. WebGL 1 keeps
        // the attachments untouched when the fragment shader has no output.
        const bool suppressColor=legacyWebGL_&&colorWrites_&&!discard_&&std::all_of(
            active->outputs.begin(),active->outputs.end(),[](WebGLFragmentOutput output) {
                return output==WebGLFragmentOutput::missing;
            });
        const bool writesColor=colorWrites_&&!discard_&&!suppressColor;
        if(!validateDrawTarget(*active,writesColor))return JS_UNDEFINED;
        // Drivers can defer pipeline compilation until the first real draw.
        // Account for that draw only after argument and state validation.
        const bool cold=warmup&&!active->hasDrawn;
        GLboolean previousMask[4]{};
        if(suppressColor) {
            glGetBooleanv(GL_COLOR_WRITEMASK,previousMask);
            glColorMask(GL_FALSE,GL_FALSE,GL_FALSE,GL_FALSE);
        }
        {
            const auto floatSampling=targets_.scopedFloatSampling();
            if(cold&&warmup->budget.expired()){
                if(suppressColor)glColorMask(previousMask[0],previousMask[1],previousMask[2],previousMask[3]);
                return JS_ThrowInternalError(call.ctx,"Wallpaper frame time limit");
            }
            if(indexed) {
                const auto* indices=reinterpret_cast<const void*>(offset);
                if(instanced)glDrawElementsInstanced(mode,GLsizei(count),type,indices,GLsizei(instances));
                else glDrawElements(mode,GLsizei(count),type,indices);
            } else if(instanced) {
                glDrawArraysInstanced(mode,first,GLsizei(count),GLsizei(instances));
            } else {
                glDrawArrays(mode,first,GLsizei(count));
            }
            active->hasDrawn=true;
        }
        const bool expired=cold&&warmup->budget.expired(&warmup->remainingMs);
        if(suppressColor)glColorMask(previousMask[0],previousMask[1],previousMask[2],previousMask[3]);
        if(const auto error=glGetError();error!=GL_NO_ERROR){
            fail(error);
        }else{
            if(capturing)capture.vertices+=captured;
            if(writesColor&&targets_.writesDefaultColor())markDefaultDirty();
        }
        if(expired)return JS_ThrowInternalError(call.ctx,"WebGL first draw time limit");
    } else return fail();
    return JS_UNDEFINED;
}

} // namespace liveshell_web

#include "web_gl_feedback.hpp"
