// Persistent Canvas2D rectangles in a borrowed OpenGL context. GPL-3.0.
#pragma once
#include "frame_renderer.hpp"
#include "web_gl_renderer.hpp"
#include "../../src/liveshell_web_canvas_backend.hpp"
#include "web_canvas_blur.hpp"
#include "web_canvas_media_blur.hpp"

#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <time.h>
#include <unordered_map>

namespace liveshell_web {

class CanvasRenderer final : public CanvasBackend {
public:
    CanvasRenderer() = default;
    CanvasRenderer(const CanvasRenderer&) = delete;
    CanvasRenderer& operator=(const CanvasRenderer&) = delete;

    struct Counts {
        std::size_t operations = 0, batches = 0, fused = 0, textures = 0, uploads = 0, reads = 0, ellipses = 0;
        std::size_t webGLTransfers = 0, webGLReadbacks = 0;
        std::size_t readBytes = 0, croppedUploadBytes = 0, sampledUploadBytes = 0;
        std::size_t instancedDraws = 0, instancedRects = 0;
        std::size_t compositorBlitPixels = 0, patchBatches = 0;
        std::size_t spriteUploads = 0;
        std::size_t blurredPaths = 0;
        std::size_t cpuBlurMasks = 0;
        std::size_t mediaColorPasses = 0;
        std::size_t mediaBlurPasses = 0;
    };
    const Counts& counts() const { return counts_; }

    enum class ProfileClock { NotSampled, ThreadCpu, Wall, Unavailable };
    struct Timings {
        ProfileClock clock = ProfileClock::NotSampled;
        std::int64_t frameUs = -1, flushUs = -1, textureUs = -1, readUs = -1;
    };
    void begin_profile(bool details = true) {
        profileDetails_ = details;
        profileClock_ = ProfileClock::ThreadCpu;
        if (!read_clock(profileStart_)) {
            profileClock_ = ProfileClock::Wall;
            if (!read_clock(profileStart_)) profileClock_ = ProfileClock::Unavailable;
        }
        profileBefore_ = profileTotals_;
    }
    Timings end_profile() {
        Timings result;
        std::uint64_t end = 0;
        if (read_clock(end) && end >= profileStart_) {
            result.frameUs = std::int64_t((end - profileStart_) / 1000);
            if (profileDetails_) {
                result.flushUs = std::int64_t((profileTotals_.flush - profileBefore_.flush) / 1000);
                result.textureUs = std::int64_t((profileTotals_.texture - profileBefore_.texture) / 1000);
                result.readUs = std::int64_t((profileTotals_.read - profileBefore_.read) / 1000);
            }
        } else {
            profileClock_ = ProfileClock::Unavailable;
        }
        result.clock = profileClock_;
        profileClock_ = ProfileClock::NotSampled;
        profileDetails_ = false;
        return result;
    }
    std::size_t pending_operations() const { return pending_.size(); }

    bool supportsRectangularClips() const override { return true; }
    bool supportsWebGL2() const override { return true; }
    void beginWebCommands() noexcept override {
        if(!commandDepth_++){
            blurWork_=blurWorkLimit;
            extendedBlurReleased_=false;
        }
        webgl_.beginBatch();
    }
    bool endWebCommands() noexcept override {
        if(commandDepth_)--commandDepth_;
        return webgl_.endBatch();
    }
    std::size_t webGLContextSwitches() const noexcept { return webgl_.commandContextSwitches(); }
    JSValue webGLCall(JSContext* ctx,Canvas& canvas,std::string_view operation,int count,JSValueConst* args,
        const Canvas* video,WebGLDrawWarmup* warmup) override {
        try { return webgl_.dispatch(ctx,canvas,operation,count,args,video,warmup); }
        catch(const std::bad_alloc&) { return JS_ThrowOutOfMemory(ctx); }
    }
    bool prepareSource(Canvas& canvas) {
        if(!webgl_.needsSync(canvas))return true;
        const auto snapshot = surfaces_.find(&canvas);
        if(snapshot != surfaces_.end() && snapshot->second.webGLVersion != webgl_.colorVersion(canvas))
            forget(canvas);
        if(failed_||!restoreCompositor())return false;
        const ProfileScope profile(*this,profileTotals_.read);
        if(!webgl_.readback(canvas))return false;
        if(canvas.valid())++counts_.webGLReadbacks;
        return true;
    }
    void webGLResized(const Canvas& canvas) noexcept override { webgl_.resized(canvas); }
    void webGLRelease(const Canvas& canvas) noexcept override {
        if(webgl_.matches(canvas))webgl_.reset();
    }

    Result fill(Canvas& target,const Rect& rect,const Paint& paint,bool clear) override {
        if (failed_) return Result::Failed;
        if (!clear && target.spatialFilter()) return Result::UseCpu;
        const bool pattern=!clear && paint.kind==Paint::Kind::Pattern;
        const bool conic=!clear && paint.kind==Paint::Kind::Conic;
        const bool linear=!clear && paint.kind==Paint::Kind::Linear;
        const bool radial=!clear && paint.kind==Paint::Kind::Radial;
        if (!eligible(target,pattern||conic||linear||radial)) return Result::UseCpu;
        Operation operation;
        if (!clear && paint.kind!=Paint::Kind::Solid && !configure_color_filter(operation,target,true))
            return Result::UseCpu;
        if (pattern) {
            if (!configure_pattern(operation,target,rect,paint)) return Result::UseCpu;
        } else if (conic) {
            if (!configure_conic(operation,target,rect,paint)) return Result::UseCpu;
        } else if (linear) {
            if (!configure_linear(operation,target,rect,paint)) return Result::UseCpu;
        } else if (radial) {
            if (!configure_radial(operation,target,rect,paint)) return Result::UseCpu;
        } else {
            if (!bounds(target,rect,clear,operation.area)) return Result::UseCpu;
            if (!clear && !configure_shape(operation,target,rect,paint)) return Result::UseCpu;
        }
        if (operation.area.empty()) return Result::Drawn;
        if (clear && operation.area==Area{0,0,target.width,target.height} &&
                pendingTarget_!=&target && surfaces_.find(&target)==surfaces_.end() && !webgl_.matches(target)) {
            // A fresh or CPU-backed canvas already has a writable mirror.
            // Preserve any queued readers before invalidating a sprite copy.
            if (hasPendingSource(target) && !flush()) return Result::Failed;
            forget(target);
            std::fill(target.pixels.begin(),target.pixels.end(),0);
            return Result::Drawn;
        }
        operation.paint = {!clear && paint.kind==Paint::Kind::Solid ? target.filteredColor(paint.color) : paint.color,
            clear ? clearMode : mode(target.state.blend),target.state.globalAlpha,
            !clear && preservesTransparentPixels(target)};
        if (pendingTarget_ == &target && !pending_.empty() && !clear && operation.shape == Shape::None) {
            auto& previous = pending_.back();
            if (previous.source && !previous.post.mode && previous.area == operation.area) {
                previous.post = operation.paint;
                ++counts_.fused;
                ++counts_.operations;
                return Result::Drawn;
            }
        }
        return enqueue(target,operation);
    }

    Result draw(Canvas& target,const Canvas& source,const ImageDraw& raw,bool smoothing) override {
        if (failed_) return Result::Failed;
        if (target.spatialFilter()) return Result::UseCpu;
        if (!valid(source)) return Result::UseCpu;
        const auto normalized=liveshell_canvas::normalizeImageRect(source.width,source.height,raw);
        if (!normalized) return Result::Drawn;
        if (!eligible(target,true)) return Result::UseCpu;
        const auto& rect=*normalized;
        const bool transformed = !identityTransform(target);
        const bool scaled = rect[2] != rect[6] || rect[3] != rect[7];
        const bool filtered = smoothing && (scaled || rect[0] != std::trunc(rect[0]) ||
            rect[1] != std::trunc(rect[1]));
        Operation operation;
        const bool rectangular = !transformed && bounds(target,{rect[4],rect[5],rect[6],rect[7]},false,operation.area);
        // Hidden sprites need no texel mapping. Classify them before the
        // coordinate limit so they do not force a readback and re-upload.
        if (rectangular && operation.area.empty()) return Result::Drawn;
        const auto integer = [](double n) { return std::abs(n) <= 8192 && n == std::trunc(n); };
        const auto sourceCoordinate = [=](double n) {
            return filtered ? std::abs(n) <= 8192 && 2*n == std::trunc(2*n) : integer(n);
        };
        const bool affine = !rectangular || !std::all_of(rect.begin(),rect.begin()+4,sourceCoordinate) ||
            !std::all_of(rect.begin()+4,rect.end(),integer);
        if (!configure_color_filter(operation,target,filtered||(affine&&smoothing))) return Result::UseCpu;
        if (affine) {
            const auto covered=operation.area;
            if (!configure_affine_image(operation,target,rect,smoothing)) return Result::UseCpu;
            if (rectangular) {
                // Keep exact pixel-center coverage from double-precision bounds.
                operation.area=covered;
                operation.shapeExtra[0]=1;
            }
            operation.shapeExtra[1]=float(source.width);
            operation.shapeExtra[2]=float(source.height);
        }
        if (operation.area.empty()) return Result::Drawn;
        if (&target != &source && pendingTarget_ == &source && !flush()) return Result::Failed;
        operation.source = &source;
        if (!affine && filtered) {
            operation.shape = Shape::BilinearImage;
            operation.shapeGeometry = {float(rect[4]),float(rect[5]),float(rect[6]),float(rect[7])};
            operation.effectGeometry = {float(rect[0]),float(rect[1]),float(rect[2]),float(rect[3])};
        } else if (!affine && scaled) {
            operation.shape = Shape::NearestImage;
            operation.shapeGeometry = {float(rect[4]),float(rect[5]),float(rect[6]),float(rect[7])};
            operation.shapeExtra = {float(rect[2]),float(rect[3]),0};
            operation.offsetX = int(rect[0]);
            operation.offsetY = int(rect[1]);
        } else if (!affine) {
            // A 1:1 integer copy samples texel centers for either smoothing mode.
            operation.offsetX = int(rect[0]-rect[4]);
            operation.offsetY = int(rect[1]-rect[5]);
        }
        operation.paint = {{},mode(target.state.blend),target.state.globalAlpha,preservesTransparentPixels(target)};
        return enqueue(target,operation,&rect,smoothing);
    }

    Result drawRotatedMask(Canvas& target,const Canvas& source,const MaskDraw& mask) override {
        if (failed_) return Result::Failed;
        if (!eligible(target) || target.state.clip || !valid(source) || &target == &source ||
                target.state.blend != liveshell_canvas::Blend::SourceOver ||
                !std::all_of(mask.pivots.begin(),mask.pivots.end(),liveshell_canvas::number) ||
                !std::all_of(mask.sampleScale.begin(),mask.sampleScale.end(),
                    [](double value){ return value>0 && liveshell_canvas::number(value); }) ||
                !(std::abs(std::hypot(mask.rotation[0],mask.rotation[1])-1.) <= 1e-6) ||
                !(mask.opacity >= 0 && mask.opacity <= 1)) return Result::UseCpu;
        Operation operation;
        if (!bounds(target,mask.area,false,operation.area)) return Result::UseCpu;
        if (operation.area.empty() || mask.opacity == 0) return Result::Drawn;
        if (pendingTarget_ == &source && !flush()) return Result::Failed;
        const auto [x,y,u,v] = mask.pivots;
        operation.shape = Shape::RotatedMask;
        operation.shapeGeometry = {float(x),float(y),float(u),float(v)};
        operation.shapeExtra = {float(mask.sampleScale[0]),float(mask.sampleScale[1]),float(mask.clipToSource)};
        operation.effectExtra = {float(mask.rotation[0]),float(mask.rotation[1])};
        operation.source = &source;
        operation.paint = {mask.color,mode(target.state.blend),mask.opacity};
        return enqueue(target,operation);
    }

    Result filterMediaColor(Canvas& target,const Canvas& source,const MediaColorFilter& filter) override {
        if (&target == &source || !valid(target) || !valid(source) ||
                target.width != source.width || target.height != source.height ||
                &target == extendedBlurTarget_ || webgl_.matches(target)) return Result::UseCpu;
        ColorFilterRows rows;
        std::size_t stages = 0;
        if (filter.ordered && !filter.ordered->packGpu(rows,stages,false)) return Result::UseCpu;
        if (!initialize()) return Result::Failed;
        if (exceedsTextureCache(target)) return Result::UseCpu;
        // A queued draw must consume the previous filtered frame before we overwrite it.
        if ((pendingTarget_ == &target || pendingTarget_ == &source || hasPendingSource(target)) && !flush())
            return Result::Failed;
        if (!textureSpace(surfaceBytesNeeded(target,false) + surfaceBytesNeeded(source,false)))
            return failed_ ? Result::Failed : Result::UseCpu;
        if (!restoreCompositor() || !initializeMediaColor()) return Result::Failed;
        const auto input = surface(source,false);
        if (input != Result::Drawn) return input;
        // The pass replaces every texel, so a new destination needs no CPU pixels.
        const auto output = ensureSurface(target,false,nullptr);
        if (output != Result::Drawn) return output;
        forgetSprite(target);

        const ProfileScope profile(*this,profileTotals_.flush);
        auto& destination = surfaces_.at(&target);
        setCompositorRasterState();
        attach(GL_DRAW_FRAMEBUFFER,draw_,destination.front);
        glDrawBuffer(GL_COLOR_ATTACHMENT0);
        if (glCheckFramebufferStatus(GL_DRAW_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
            failed_ = true;
            return Result::Failed;
        }
        glViewport(0,0,target.width,target.height);
        glUseProgram(mediaColorProgram_);
        glBindVertexArray(vao_);
        glActiveTexture(GL_TEXTURE0);
        glBindSampler(0,0);
        glBindTexture(GL_TEXTURE_2D,surfaces_.at(&source).front);
        glUniform1i(mediaColorSource_,0);
        // A negative count selects the legacy adjustment, while zero stages copy the source.
        glUniform1i(mediaColorStageCount_,filter.ordered ? GLint(stages) : -1);
        if (filter.ordered) {
            if (stages) glUniform4fv(mediaColorRows_,GLsizei(stages*4),rows.data());
        } else {
            glUniform3fv(mediaColorHue_,3,filter.hue.data());
            glUniform2f(mediaColorFactors_,filter.saturation,filter.brightness);
        }
        glDrawArrays(GL_TRIANGLES,0,3);
        if (!okay()) return Result::Failed;
        destination.dirty = true;
        ++counts_.mediaColorPasses;
        return Result::Drawn;
    }

    Result filterMediaBlur(Canvas& target,const Canvas& source,const ImageDraw& fitted,double sigma) override {
        if (failed_) return Result::Failed;
        if (&target == &source || !valid(target) || !valid(source) ||
                &target == extendedBlurTarget_ || webgl_.matches(target) ||
                !CanvasMediaBlur::supports(target.width,target.height,sigma)) return Result::UseCpu;
        const auto work=CanvasMediaBlur::sampleWork(target.width,target.height,sigma);
        if (work>blurWork_) return Result::UseCpu;
        if (!initialize() || !restoreCompositor()) return Result::Failed;
        if (exceedsTextureCache(target)) return Result::UseCpu;
        if (!mediaBlur_.initialize()) return okay() ? Result::UseCpu : Result::Failed;

        auto& local=mediaBlurFitted_;
        if (local.width!=target.width || local.height!=target.height) {
            forget(local);
            if (!local.resize(target.width,target.height,Canvas::Extent::Web)) return Result::UseCpu;
        }
        if (!textureSpace(surfaceBytesNeeded(local,true)+surfaceBytesNeeded(target,false))) {
            forget(local);
            return failed_ ? Result::Failed : Result::UseCpu;
        }
        const auto cleared=fill(local,{0,0,double(local.width),double(local.height)},Paint{},true);
        if (cleared!=Result::Drawn) return cleared;
        const auto drawn=draw(local,source,fitted,true);
        if (drawn!=Result::Drawn) {
            forget(local);
            return drawn;
        }
        if (!flush()) return Result::Failed;
        const bool hasSprite=spriteSlots_.count(&target)!=0;
        const bool newDestination=!hasSprite&&!surfaces_.count(&target);
        const auto output=hasSprite?surface(target,false):ensureSurface(target,false,nullptr);
        if (output!=Result::Drawn) {
            forget(local);
            return output;
        }
        const ProfileScope profile(*this,profileTotals_.flush);
        auto& destination=surfaces_.at(&target);
        const bool rendered=mediaBlur_.render(vao_,draw_,surfaces_.at(&local).front,destination.front,
            target.width,target.height,sigma);
        if (!okay()) return Result::Failed;
        if (!rendered) {
            // A newly allocated surface has no backing pixels until the pass succeeds.
            if (newDestination) forget(target);
            return Result::UseCpu;
        }
        forgetSprite(target);
        destination.dirty=true;
        blurWork_-=work;
        ++counts_.mediaBlurPasses;
        return Result::Drawn;
    }

    bool sync(Canvas& canvas) override {
        if(webgl_.matches(canvas))return prepareSource(canvas);
        if (failed_) return false;
        if (pendingTarget_ == &canvas) {
            if (pending_.size()==1 && pending_.front().paint.mode==clearMode &&
                    pending_.front().area==Area{0,0,canvas.width,canvas.height}) {
                // Nothing from the old texture can survive this overwrite.
                forget(canvas);
                std::fill(canvas.pixels.begin(),canvas.pixels.end(),0);
                return !failed_;
            }
            if (!flush()) return false;
        }
        auto found = surfaces_.find(&canvas);
        if (found == surfaces_.end() || !found->second.dirty) return true;
        const Area area=extendedBlurTarget_==&canvas?found->second.dirtyArea:Area{0,0,canvas.width,canvas.height};
        auto* pixels=canvas.pixels.data()+(std::size_t(area.y)*canvas.width+area.x)*4;
        if (!readSurface(found->second.front,area.x,area.y,area.w,area.h,
                pixels,std::size_t(canvas.width)*4)) return false;
        found->second.dirty = false;
        found->second.dirtyArea={};
        return true;
    }

    bool canBlurSolidPath(const Canvas& target,double sigma) const override {
        using liveshell_canvas::Blend;
        const int radius=liveshell_canvas_blur::radius(sigma);
        Area clip;
        const bool surfaceFits=target.pixels.size()<=byteLimit || (!extendedBlurReleased_&&
            (!extendedBlurTarget_||extendedBlurTarget_==&target)&&!webgl_.matches(target));
        return valid(target)&&surfaceFits&&target.state.blend==Blend::SourceOver&&
            radius>0&&radius<=CanvasBlur::maxRadius&&(blurWork_>0||extendedBlurTarget_==&target)&&
            std::isfinite(target.state.globalAlpha)&&
            clipBounds(target,clip);
    }

    Result blurSolidPath(Canvas& target,const std::vector<liveshell_canvas::ClipSpan>& spans,
                         liveshell_canvas::Color color,double sigma) override {
        if(failed_)return Result::Failed;
        if(!canBlurSolidPath(target,sigma))return Result::UseCpu;
        const int radius=liveshell_canvas_blur::radius(sigma);
        Area clip;
        clipBounds(target,clip);
        if(spans.empty()||clip.empty()||!color.a||target.state.globalAlpha<=0.)return Result::Drawn;
        int left=target.width+radius,right=-radius;
        for(const auto& span:spans){
            left=std::min(left,span.left);
            right=std::max(right,span.right);
        }
        const int top=spans.front().y,bottom=spans.back().y+1;
        const std::array<int,4> bounds{std::max(-radius,left-radius),std::max(-radius,top-radius),
            std::min(target.width+radius,right+radius),std::min(target.height+radius,bottom+radius)};
        const int x=std::max(bounds[0],clip.x),y=std::max(bounds[1],clip.y);
        const int w=std::min(bounds[2],clip.x+clip.w)-x,h=std::min(bounds[3],clip.y+clip.h)-y;
        if(w<=0||h<=0)return Result::Drawn;
        const int width=bounds[2]-bounds[0],height=bounds[3]-bounds[1];
        const auto pixels=std::size_t(width)*height;
        const auto work=(pixels+std::size_t(w)*h)*CanvasBlur::taps(radius);
        const bool gpuBlur=pixels<=CanvasBlur::maxPixels&&work<=blurWork_;
        if(!gpuBlur){
            if(extendedBlurTarget_!=&target||target.simpleBlur()!=sigma)return Result::UseCpu;
            if(!flush())return Result::Failed;
            if(target.spatialRegionFits(left,top,right,bottom)){
                std::vector<std::uint8_t> coverage;
                packPathMask(spans,bounds,color.a,coverage);
                using liveshell_canvas_blur::Pixel;
                std::vector<Pixel> filtered(pixels),scratch(pixels);
                const float alpha=float(std::min(1.,target.state.globalAlpha));
                for(std::size_t i=0;i<pixels;++i)filtered[i][3]=coverage[i]/255.f*alpha;
                if(!target.takeSpatialWork(left,top,right,bottom))return Result::UseCpu;
                liveshell_canvas_blur::apply(filtered,scratch,width,height,sigma);
                for(std::size_t i=0;i<pixels;++i)coverage[i]=liveshell_canvas::byte(filtered[i][3]*255.);
                if(!composePathMask(target,bounds,{x,y,w,h},coverage,color,1.,0.))return Result::Failed;
                ++counts_.operations;
                ++counts_.cpuBlurMasks;
                return Result::Drawn;
            }
            return Result::UseCpu;
        }
        if(!initialize())return Result::Failed;
        if(target.width>maxTextureSize_||target.height>maxTextureSize_||
                width>maxTextureSize_||height>maxTextureSize_)return Result::UseCpu;
        if(!flush())return Result::Failed;
        const auto ready=target.pixels.size()<=byteLimit?surface(target,false):extendedBlurSurface(target);
        if(ready!=Result::Drawn)return ready;
        std::vector<std::uint8_t> coverage;
        packPathMask(spans,bounds,color.a,coverage);
        if(!composePathMask(target,bounds,{x,y,w,h},coverage,color,std::min(1.,target.state.globalAlpha),sigma))
            return Result::Failed;
        blurWork_-=work;
        ++counts_.operations;
        ++counts_.blurredPaths;
        return Result::Drawn;
    }

    bool readPixels(Canvas& canvas,int x,int y,int width,int height,
                    std::uint8_t* destination,std::size_t stride) override {
        if (webgl_.matches(canvas) || (width == canvas.width && height == canvas.height)) {
            if (!sync(canvas)) return false;
        } else {
            if (failed_ || (pendingTarget_ == &canvas && !flush())) return false;
            const auto found = surfaces_.find(&canvas);
            // A region read bypasses the CPU mirror and leaves its dirty flag set.
            if (found != surfaces_.end() && found->second.dirty)
                return readSurface(found->second.front,x,y,width,height,destination,stride);
        }
        copyPixels(canvas,x,y,width,height,destination,stride);
        return true;
    }

    void forget(const Canvas& canvas) noexcept override {
        if (pendingTarget_ == &canvas) {
            pending_.clear();
            pendingTarget_ = nullptr;
            if (sampledImage_ && restoreCompositor()) releaseSampledImage();
        } else if (hasPendingSource(canvas) && !flush()) {
            pending_.clear();
            pendingTarget_ = nullptr;
        }
        forgetSprite(canvas);
        auto found = surfaces_.find(&canvas);
        if (found == surfaces_.end()) return;
        if (!restoreCompositor()) return;
        const auto& surface = found->second;
        glDeleteTextures(1,&surface.front);
        if (surface.back) glDeleteTextures(1,&surface.back);
        if(extendedBlurTarget_==&canvas){
            extendedBlurTarget_=nullptr;
            extendedBlurReleased_=commandDepth_!=0;
        }else usedBytes_ -= surface.bytes * (surface.back ? 2 : 1);
        if (surface.sharedBack && --fullHdTargets_ == 0) {
            glDeleteTextures(1,&fullHdScratch_);
            fullHdScratch_ = 0;
            usedBytes_ -= fullHdBytes;
        }
        surfaces_.erase(found);
    }

    // Destroy the Engine before cleanup so no handle still refers here.
    bool cleanup() {
        if (!restoreCompositor()) {
            abandon_context();
            return false;
        }
        pending_.clear();
        pendingTarget_ = nullptr;
        releaseSampledImage();
        for (const auto& item : surfaces_) {
            glDeleteTextures(1,&item.second.front);
            if (item.second.back) glDeleteTextures(1,&item.second.back);
        }
        if (fullHdScratch_) glDeleteTextures(1,&fullHdScratch_);
        if (spriteTexture_) glDeleteTextures(1,&spriteTexture_);
        blur_.release();
        mediaBlur_.release();
        surfaces_.clear();
        usedBytes_ = 0;
        if (program_) glDeleteProgram(program_);
        if (mediaColorProgram_) glDeleteProgram(mediaColorProgram_);
        if (vao_) glDeleteVertexArrays(1,&vao_);
        if (rectVao_) glDeleteVertexArrays(1,&rectVao_);
        if (rectBuffer_) glDeleteBuffers(1,&rectBuffer_);
        if (draw_) glDeleteFramebuffers(1,&draw_);
        if (read_) glDeleteFramebuffers(1,&read_);
        const bool result = okay();
        abandon_context();
        return result;
    }

    void abandon_context() noexcept {
        webgl_.reset();
        pending_.clear();
        pendingTarget_ = nullptr;
        surfaces_.clear();
        usedBytes_ = 0;
        maxTextureSize_ = 0;
        sampledImage_ = 0;
        sampledBytes_ = 0;
        fullHdScratch_ = 0;
        fullHdTargets_ = 0;
        spriteTexture_ = 0;
        spriteCells_.fill(0);
        spriteSlots_.clear();
        blur_.abandon();
        mediaBlur_.abandon();
        mediaBlurFitted_=Canvas{0,0};
        extendedBlurTarget_=nullptr;
        extendedBlurReleased_=false;
        commandDepth_=0;
        blurWork_=blurWorkLimit;
        program_ = vao_ = draw_ = read_ = 0;
        mediaColorProgram_ = 0;
        rectVao_ = rectBuffer_ = 0;
    }

private:
    struct ProfileTotals { std::uint64_t flush = 0, texture = 0, read = 0; };

    bool read_clock(std::uint64_t& ns) const {
        clockid_t clock = CLOCK_MONOTONIC;
        if (profileClock_ == ProfileClock::ThreadCpu) {
#ifdef CLOCK_THREAD_CPUTIME_ID
            clock = CLOCK_THREAD_CPUTIME_ID;
#else
            return false;
#endif
        } else if (profileClock_ != ProfileClock::Wall) {
            return false;
        }
        timespec now{};
        const int savedErrno = errno;
        const int result = clock_gettime(clock,&now);
        errno = savedErrno;
        if (result || now.tv_sec < 0 || now.tv_nsec < 0 || now.tv_nsec >= 1000000000L) return false;
        ns = std::uint64_t(now.tv_sec) * 1000000000 + std::uint64_t(now.tv_nsec);
        return true;
    }

    class ProfileScope {
    public:
        ProfileScope(CanvasRenderer& renderer,std::uint64_t& total) : renderer_(renderer), total_(total) {
            if (!renderer_.profileDetails_ || renderer_.profileClock_ == ProfileClock::NotSampled ||
                renderer_.profileClock_ == ProfileClock::Unavailable) return;
            measuring_ = renderer_.read_clock(start_);
            if (!measuring_) renderer_.profileClock_ = ProfileClock::Unavailable;
        }
        ~ProfileScope() {
            if (!measuring_) return;
            std::uint64_t end = 0;
            if (!renderer_.read_clock(end) || end < start_) {
                renderer_.profileClock_ = ProfileClock::Unavailable;
                return;
            }
            total_ += end - start_;
        }
        ProfileScope(const ProfileScope&) = delete;
        ProfileScope& operator=(const ProfileScope&) = delete;
    private:
        CanvasRenderer& renderer_;
        std::uint64_t& total_;
        std::uint64_t start_ = 0;
        bool measuring_ = false;
    };

    static constexpr std::size_t byteLimit = 32u << 20;
    static constexpr int fullHdWidth = 1920, fullHdHeight = 1080;
    static constexpr std::size_t fullHdBytes = std::size_t(fullHdWidth)*fullHdHeight*4;
    static constexpr std::size_t cropByteLimit = 1u << 20;
    static constexpr std::size_t sampledPixelLimit = 65536;
    static constexpr std::size_t batchLimit = 128;
    static constexpr std::size_t patchBatchLimit = 16;
    static constexpr int spriteCell=8, spriteColumns=40, spriteRows=30, spriteMaxExtent=32;
    static constexpr int spriteWidth=spriteCell*spriteColumns, spriteHeight=spriteCell*spriteRows;
    static constexpr std::size_t spriteBytes=std::size_t(spriteWidth)*spriteHeight*4;
    static constexpr unsigned clearMode = 9;
    struct Area {
        int x = 0, y = 0, w = 0, h = 0;
        bool empty() const { return w <= 0 || h <= 0; }
        std::size_t pixels() const { return std::size_t(w)*h; }
        bool operator==(const Area& r) const { return x==r.x && y==r.y && w==r.w && h==r.h; }
        bool intersects(const Area& r) const {
            return x < r.x+r.w && r.x < x+w && y < r.y+r.h && r.y < y+h;
        }
        Area intersection(const Area& r) const {
            const int left = std::max(x,r.x), top = std::max(y,r.y);
            return {left,top,std::min(x+w,r.x+r.w)-left,std::min(y+h,r.y+r.h)-top};
        }
        Area covering(const Area& r) const {
            if(empty())return r;
            if(r.empty())return *this;
            const int left=std::min(x,r.x),top=std::min(y,r.y);
            return {left,top,std::max(x+w,r.x+r.w)-left,std::max(y+h,r.y+r.h)-top};
        }
    };

    static void packPathMask(const std::vector<liveshell_canvas::ClipSpan>& spans,
            const std::array<int,4>& bounds,std::uint8_t alpha,std::vector<std::uint8_t>& coverage) {
        const auto [left,top,right,bottom]=bounds;
        const int width=right-left;
        coverage.assign(std::size_t(width)*(bottom-top),0);
        const auto first=std::lower_bound(spans.begin(),spans.end(),top,
            [](const auto& span,int row){return span.y<row;});
        for(auto it=first;it!=spans.end()&&it->y<bottom;++it){
            const int start=std::max(it->left,left),end=std::min(it->right,right);
            if(start>=end)continue;
            const auto begin=coverage.begin()+std::size_t(it->y-top)*width+(start-left);
            std::fill_n(begin,end-start,(unsigned(alpha)*it->coverage+2)/4);
        }
    }

    bool composePathMask(Canvas& target,const std::array<int,4>& bounds,const std::array<int,4>& output,
            const std::vector<std::uint8_t>& coverage,liveshell_canvas::Color color,double alpha,double sigma) {
        auto& destination=surfaces_.at(&target);
        if(!blur_.initialize()||!blur_.render(vao_,draw_,read_,destination.front,bounds,output,coverage,color,
                alpha,sigma)){
            failed_=true;
            return false;
        }
        if(!okay())return false;
        destination.dirty=true;
        if(extendedBlurTarget_==&target){
            const auto [x,y,w,h]=output;
            destination.dirtyArea=destination.dirtyArea.covering({x,y,w,h});
        }
        return true;
    }
    struct Brush {
        liveshell_canvas::Color color;
        unsigned mode = 0;
        double alpha = 1;
        bool preserveTransparent = false;
    };
    enum class Shape { None = 0, ViewportEllipse = 1, CssEllipse = 2, CssBottomGradient = 3,
        CssTiledRadial = 4, CssInsetEllipse = 5, CssOuterShadow = 6, RotatedMask = 7, NearestImage = 8,
        BilinearImage = 9, CanvasRadial = 10, AffineNearestImage = 11, AffineBilinearImage = 12, SampledImage = 13,
        CanvasPattern = 14, CanvasConic = 15, CanvasLinear = 16, CanvasNestedRadial = 17 };
    struct Operation {
        Area area;
        Brush paint, post;
        Shape shape = Shape::None;
        std::array<float,4> shapeGeometry{};
        std::array<float,3> shapeExtra{};
        std::array<float,4> effectGeometry{};
        std::array<float,2> effectExtra{};
        std::array<float,2> radialSlope{};
        std::array<float,4*Paint::gradientStopLimit> effectRows{};
        std::array<float,Paint::gradientStopLimit> gradientOffsets{};
        std::shared_ptr<const liveshell_canvas_color_filter::Filter> colorFilter;
        GLsizei effectRowCount = 0;
        const Canvas* source = nullptr;
        bool sprite = false;
        bool conicPremultiplied = false;
        int offsetX = 0, offsetY = 0;
    };
    struct RectInstance {
        std::array<GLfloat,4> area;
        std::array<GLfloat,4> color;
    };
    struct Surface {
        GLuint front = 0, back = 0;
        std::size_t bytes = 0;
        std::uint64_t webGLVersion = 0;
        bool dirty = false;
        bool sharedBack = false;
        Area sourceArea;
        Area dirtyArea;
    };

    // Modes 9 and 10 are already used by clearing and CSS color.
    static unsigned mode(liveshell_canvas::Blend blend) {
        switch (blend) {
        case liveshell_canvas::Blend::CssColor: return 10;
        case liveshell_canvas::Blend::SourceAtop: return 11;
        default: return unsigned(blend) + 1;
        }
    }
    static bool instancedRect(const Operation& operation) {
        return !operation.source && !operation.post.mode && !operation.colorFilter && operation.shape == Shape::None &&
            operation.paint.mode == mode(liveshell_canvas::Blend::SourceOver);
    }
    static bool valid(const Canvas& canvas) {
        return canvas.valid();
    }
    static bool identityTransform(const Canvas& canvas) {
        return canvas.state.transform == std::array<double,6>{1,0,0,1,0,0};
    }
    bool eligible(const Canvas& canvas,bool allowTransform=false) const {
        return valid(canvas) && (&canvas==&mediaBlurFitted_ || canvas.pixels.size()>=4096*4) &&
            (allowTransform || identityTransform(canvas));
    }
    static bool compositesOutsideGeometry(liveshell_canvas::Blend blend) {
        using Blend = liveshell_canvas::Blend;
        return blend == Blend::Copy || blend == Blend::SourceIn || blend == Blend::DestinationIn;
    }
    static bool preservesTransparentPixels(const Canvas& canvas) {
        return canvas.state.clip && !compositesOutsideGeometry(canvas.state.blend);
    }
    static bool clipBounds(const Canvas& canvas,Area& clip) {
        clip={0,0,canvas.width,canvas.height};
        if (canvas.state.clip) {
            const auto& rectangle=canvas.state.clip->rectangle;
            if (!rectangle) return false;
            const auto [x,y,w,h]=*rectangle;
            clip={x,y,w,h};
        }
        return true;
    }
    static bool bounds(const Canvas& canvas,const Rect& rect,bool clear,Area& result) {
        if (!std::all_of(rect.begin(),rect.end(),[](double n) { return liveshell_canvas::number(n); }) ||
                rect[2] == 0 || rect[3] == 0 || (!clear && !std::isfinite(canvas.state.globalAlpha))) return false;
        const double x = std::min(rect[0],rect[0]+rect[2]), y = std::min(rect[1],rect[1]+rect[3]);
        const double right = x+std::abs(rect[2]), bottom = y+std::abs(rect[3]);
        auto edge = [](double n,int extent) { return int(std::clamp(std::ceil(n-.5),0.,double(extent))); };
        const int left = edge(x,canvas.width), top = edge(y,canvas.height);
        result = {left,top,edge(right,canvas.width)-left,edge(bottom,canvas.height)-top};
        Area clip;
        if (!clipBounds(canvas,clip)) return false;
        result = clip.empty() ? clip : result.intersection(clip);
        // Whole-surface operators also blend transparent source beyond its geometry.
        return clear || clip.empty() || !compositesOutsideGeometry(canvas.state.blend) || result == clip;
    }

    static bool affineImageBounds(const Canvas& target,const ImageDraw& rect,Area& geometry) {
        const auto bounded=[](double n){return std::abs(n)<=8192;};
        const auto [a,b,c,d,tx,ty]=target.state.transform;
        const auto [sx,sy,sw,sh,x,y,w,h]=rect;
        double left=target.width,top=target.height,right=0,bottom=0;
        for (int corner=0;corner<4;++corner) {
            const double u=x+(corner&1?w:0),v=y+(corner&2?h:0);
            const double px=a*u+c*v+tx,py=b*u+d*v+ty;
            if (!bounded(px) || !bounded(py)) return false;
            left=std::min(left,px);right=std::max(right,px);
            top=std::min(top,py);bottom=std::max(bottom,py);
        }
        const int l=int(std::floor(left)),t=int(std::floor(top));
        geometry={l,t,int(std::ceil(right))-l,int(std::ceil(bottom))-t};
        return true;
    }

    static bool configure_affine_image(Operation& operation,const Canvas& target,const ImageDraw& rect,bool filtered) {
        const auto bounded=[](double n){return std::abs(n)<=8192;};
        const auto& matrix=target.state.transform;
        Area clip,geometry;
        if (!std::isfinite(target.state.globalAlpha) || !clipBounds(target,clip) ||
                !std::all_of(rect.begin(),rect.end(),bounded) || !std::all_of(matrix.begin(),matrix.end(),bounded)) return false;
        const auto [a,b,c,d,tx,ty]=matrix;
        const double det=a*d-b*c;
        if (std::abs(det)<1e-8) return false;
        const std::array<double,4> inverse{d/det,-c/det,-b/det,a/det};
        if (!std::all_of(inverse.begin(),inverse.end(),[](double n){return std::abs(n)<=128;})) return false;
        const auto [sx,sy,sw,sh,x,y,w,h]=rect;
        if (float(x)+float(w)<=float(x) || float(y)+float(h)<=float(y) || !affineImageBounds(target,rect,geometry)) return false;
        operation.area=clip.empty()||compositesOutsideGeometry(target.state.blend) ? clip : geometry.intersection(clip);
        operation.shape=filtered ? Shape::AffineBilinearImage : Shape::AffineNearestImage;
        operation.shapeGeometry={float(x),float(y),float(w),float(h)};
        operation.effectGeometry={float(sx),float(sy),float(sw),float(sh)};
        operation.effectExtra={float(tx),float(ty)};
        std::copy(inverse.begin(),inverse.end(),operation.effectRows.begin());
        operation.effectRowCount=1;
        return true;
    }

    struct PatternAxis {
        double scale, shift, inverseNumerator, determinant;

        double userCoordinate(int pixel) const {
            return inverseNumerator * (pixel+.5-shift) / determinant;
        }
        std::array<int,2> covered(double low,double high,int clipStart,int clipSize) const {
            const double a=scale*low+shift,b=scale*high+shift;
            const double end=clipStart+clipSize;
            int first=int(std::clamp(std::floor(std::min(a,b)),double(clipStart),end));
            int last=int(std::clamp(std::ceil(std::max(a,b)),double(clipStart),end));
            const auto inside=[&](int pixel) {
                const double user=userCoordinate(pixel);
                return user>=low && user<high;
            };
            while (first<last && !inside(first)) ++first;
            while (first<last && !inside(last-1)) --last;
            return {first,last};
        }
    };

    static bool pattern_axis(const PatternAxis& drawing,int first,int count,int extent,
                             double scale,double offset,bool repeat,bool smooth,
                             float& stageScale,float& stageOffset) {
        constexpr int unit = 512;
        // Integer shader coordinates make tile wraps and nearest decisions
        // independent of GPU floating-point division or contraction.
        const double step = std::round(scale/drawing.scale*extent*(unit/2));
        const double origin = std::round((offset-scale*drawing.shift/drawing.scale)*extent*unit);
        constexpr double exactFloatInteger = 1 << 23;
        if (!(std::abs(step)<=exactFloatInteger && std::abs(origin)<=exactFloatInteger) ||
                std::abs(step)*(2.*(first+count)+1)+std::abs(origin)>=std::numeric_limits<int>::max()) return false;
        stageScale=float(step);
        stageOffset=float(origin);
        const int period = extent*unit;
        for (int p=first;p<first+count;++p) {
            const int fixed = int(step)*(2*p+1)+int(origin);
            double cpu = scale*drawing.userCoordinate(p)+offset;
            const bool cpuInside = Paint::patternCoordinate(cpu,repeat);
            const bool fixedInside = repeat || (fixed>=0 && fixed<period);
            if (cpuInside!=fixedInside) return false;
            if (!cpuInside) continue;
            const int remainder = fixed%period;
            const int wrapped = remainder<0?remainder+period:remainder;
            cpu *= extent;
            if (!(cpu>=0 && cpu<extent)) return false;
            if (smooth ? std::abs(cpu-double(wrapped)/unit)>1e-8 : int(cpu)!=wrapped/unit) return false;
        }
        return true;
    }

    static bool configure_pattern(Operation& operation,const Canvas& target,const Rect& rect,const Paint& paint) {
        const auto& tile=paint.tile;
        const auto* source=tile.backing;
        const auto& [a,b,c,d,tx,ty]=paint.coordinates;
        if (!source || source==&target || !valid(*source) || tile.pixels!=source->pixels.data() ||
                tile.width!=source->width || tile.height!=source->height || b!=0 || c!=0) return false;
        const auto& drawing=target.state.transform;
        const auto& [sx,shearY,shearX,sy,shiftX,shiftY]=drawing;
        const double det=sx*sy;
        Area clip;
        if (shearX!=0 || shearY!=0 || !(std::abs(det)>=1e-18) ||
                !std::all_of(drawing.begin(),drawing.end(),liveshell_canvas::number) ||
                !std::all_of(rect.begin(),rect.end(),liveshell_canvas::number) || !rect[2] || !rect[3] ||
                !std::isfinite(target.state.globalAlpha) || !clipBounds(target,clip)) return false;
        if (clip.empty()) {
            operation.area=clip;
            return true;
        }
        const PatternAxis xs{sx,shiftX,sy,det}, ys{sy,shiftY,sx,det};
        const double x=rect[2]<0 ? rect[0]+rect[2] : rect[0];
        const double y=rect[3]<0 ? rect[1]+rect[3] : rect[1];
        const auto [left,right]=xs.covered(x,x+std::abs(rect[2]),clip.x,clip.w);
        const auto [top,bottom]=ys.covered(y,y+std::abs(rect[3]),clip.y,clip.h);
        const Area area{left,top,right-left,bottom-top};
        operation.area=compositesOutsideGeometry(target.state.blend)?clip:area;
        operation.shape=Shape::CanvasPattern;
        operation.effectGeometry={float(left),float(top),float(right),float(bottom)};
        if (area.empty()) return true;
        auto& geometry=operation.shapeGeometry;
        if (!pattern_axis(xs,left,area.w,tile.width,a,tx,tile.repeat[0],tile.smoothing,geometry[0],geometry[2]) ||
                !pattern_axis(ys,top,area.h,tile.height,d,ty,tile.repeat[1],tile.smoothing,geometry[1],geometry[3])) return false;
        operation.shapeExtra={float(tile.repeat[0]),float(tile.repeat[1]),float(tile.smoothing)};
        operation.source=source;
        return true;
    }

    using ColorFilter = liveshell_canvas_color_filter::Filter;
    using ColorFilterRows = std::array<float,16*ColorFilter::max_stages>;
    static_assert(ColorFilter::max_stages==8,"Keep the GLSL color filter row count in sync");
    static bool configure_color_filter(Operation& operation,const Canvas& target,bool tolerantInput) {
        const auto& filter=target.state.colorFilter;
        if (!filter) return true;
        ColorFilterRows rows;
        std::size_t stages=0;
        if (!filter->packGpu(rows,stages,tolerantInput)) return false;
        if(stages)operation.colorFilter=filter;
        return true;
    }

    static bool configure_gradient(Operation& operation,const Paint& paint,double span,double precision) {
        if (paint.stops.empty() || paint.stops.size() > Paint::gradientStopLimit) return false;
        operation.effectRowCount=GLsizei(paint.stops.size());
        double previous=0;
        for (std::size_t i=0;i<paint.stops.size();++i) {
            const auto& [offset,c]=paint.stops[i];
            // Leave hard stops and ramps too narrow for shader precision to CPU sampling.
            if (!(offset >= 0 && offset <= 1) || (i && (offset-previous)*span <= precision)) return false;
            previous=offset;
            operation.gradientOffsets[i]=float(offset);
            const auto row=i*4;
            operation.effectRows[row]=c.r;
            operation.effectRows[row+1]=c.g;
            operation.effectRows[row+2]=c.b;
            operation.effectRows[row+3]=c.a;
        }
        return true;
    }

    static bool conic_precision(const Area& area,double x,double y,double dx,double dy,
                                double centerError,double floatError) {
        if (area.empty()) return true;
        const double left=area.x+.5,top=area.y+.5,right=left+area.w-1,bottom=top+area.h-1;
        const auto nearestCenter=[](double value,double low,double high) {
            return std::clamp(std::floor(value)+.5,low,high);
        };
        const double nearest=std::hypot(nearestCenter(x,left,right)-x,nearestCenter(y,top,bottom)-y);
        if (centerError > nearest*floatError) return false;
        // An exact center coordinate across an axis-aligned ray preserves samples on its seam.
        if ((dy == 0 && y == float(y)) || (dx == 0 && x == float(x))) return true;
        const auto nearSeam=[&](double px,double py) {
            const double u=px-x,v=py-y;
            if (u == 0 && v == 0) return false; // The shader handles the exact center separately.
            const double tolerance=centerError+floatError*(std::abs(u)+std::abs(v));
            return u*dx+v*dy >= -tolerance && std::abs(v*dx-u*dy) <= tolerance;
        };
        // A seam sign error can select the opposite endpoint. Check the closest sample on
        // each column or row, stepping along the dominant axis of the ray.
        if (std::abs(dx) >= std::abs(dy)) {
            for (double px=left;px<=right;++px)
                if (nearSeam(px,nearestCenter(y+(px-x)*(dy/dx),top,bottom))) return false;
        } else {
            for (double py=top;py<=bottom;++py)
                if (nearSeam(nearestCenter(x+(py-y)*(dx/dy),left,right),py)) return false;
        }
        return true;
    }

    static bool gradient_axis_precision(const PatternAxis& axis,int first,int last,double center,
                                       float deviceCenter,float centerResidual,float inverseScale,
                                       double* nearest=nullptr) {
        // Compare the rebased shader formulation to the CPU's actual inverse at each sample.
        // Exact zeros must agree because they can lie on the seam or at the gradient center.
        constexpr double tolerance=4*std::numeric_limits<float>::epsilon();
        for (int pixel=first;pixel<last;++pixel) {
            const double cpu=axis.userCoordinate(pixel)-center;
            const float gpu=(pixel+.5f-deviceCenter+centerResidual)*inverseScale;
            if (!(std::abs(cpu-gpu)<=std::abs(cpu)*tolerance)) return false;
            if (nearest) *nearest=std::min(*nearest,std::abs(cpu));
        }
        return true;
    }

    static bool gradient_coverage(Operation& operation,const Canvas& target,const Rect& rect,
                                  const PatternAxis& xs,const PatternAxis& ys,Area& area) {
        Area clip;
        if (!std::all_of(rect.begin(),rect.end(),liveshell_canvas::number) || !rect[2] || !rect[3] ||
                !std::isfinite(target.state.globalAlpha) || !clipBounds(target,clip)) return false;
        if (clip.empty()) {
            operation.area=area=clip;
            return true;
        }
        const double x=rect[2]<0 ? rect[0]+rect[2] : rect[0];
        const double y=rect[3]<0 ? rect[1]+rect[3] : rect[1];
        const auto [left,right]=xs.covered(x,x+std::abs(rect[2]),clip.x,clip.w);
        const auto [top,bottom]=ys.covered(y,y+std::abs(rect[3]),clip.y,clip.h);
        area={left,top,right-left,bottom-top};
        operation.area=compositesOutsideGeometry(target.state.blend)?clip:area;
        operation.effectGeometry={float(left),float(top),float(right),float(bottom)};
        operation.shapeExtra[2]=float(!(operation.area==area));
        return true;
    }

    static bool configure_linear(Operation& operation,const Canvas& target,const Rect& rect,const Paint& paint) {
        const auto& drawing=target.state.transform;
        const auto& [sx,shearY,shearX,sy,shiftX,shiftY]=drawing;
        const double det=sx*sy;
        const auto& coords=paint.coordinates;
        const double x0=coords[0],y0=coords[1],x1=coords[2],y1=coords[3];
        const double dx=x1-x0,dy=y1-y0,lengthSquared=dx*dx+dy*dy;
        if (shearX!=0 || shearY!=0 || !(std::abs(det)>=1e-18) || !(lengthSquared>0) ||
                !std::all_of(drawing.begin(),drawing.end(),liveshell_canvas::number) ||
                !std::all_of(coords.begin(),coords.end(),liveshell_canvas::number)) return false;

        const PatternAxis xs{sx,shiftX,sy,det},ys{sy,shiftY,sx,det};
        Area area;
        if (!gradient_coverage(operation,target,rect,xs,ys,area)) return false;
        operation.shape=Shape::CanvasLinear;
        constexpr double minimumRamp=1./1024;
        if (area.empty()) return configure_gradient(operation,paint,1.,minimumRamp);

        // Rebase the projection on the first covered pixel to keep translations out of
        // the shader's multiply-adds. Compare each separable term to the CPU inverse.
        const double xStart=(xs.userCoordinate(area.x)-x0)*dx/lengthSquared;
        const double yStart=(ys.userCoordinate(area.y)-y0)*dy/lengthSquared;
        const double start=xStart+yStart;
        const double xStep=(dx/lengthSquared)*(sy/det),yStep=(dy/lengthSquared)*(sx/det);
        constexpr double maxFloat=std::numeric_limits<float>::max();
        if (!(std::abs(start)<=maxFloat && std::abs(xStep)<=maxFloat && std::abs(yStep)<=maxFloat)) return false;
        const float gpuStart=float(start),gpuXStep=float(xStep),gpuYStep=float(yStep);
        const auto axisError=[&](const PatternAxis& axis,int first,int count,double origin,
                                 double direction,double base,float step) {
            if (direction==0) return 0.;
            double error=0;
            for (int i=0;i<count;++i) {
                const double cpu=(axis.userCoordinate(first+i)-origin)*direction/lengthSquared;
                error=std::max(error,std::abs(cpu-(base+double(step)*i)));
            }
            return error;
        };
        const double xError=axisError(xs,area.x,area.w,x0,dx,xStart,gpuXStep);
        const double yError=axisError(ys,area.y,area.h,y0,dy,yStart,gpuYStep);
        const double variation=std::abs(double(gpuXStep))*(area.w-1)+
            std::abs(double(gpuYStep))*(area.h-1);
        const double magnitude=std::abs(gpuStart)+variation;
        // Allow for float projection and stop quantization and for the CPU
        // dividing the combined numerator instead of each term.
        const double error=std::abs(start-gpuStart)+xError+yError+
            std::numeric_limits<float>::epsilon()*(2+4*magnitude)+
            4*std::numeric_limits<double>::epsilon()*(std::abs(xStart)+std::abs(yStart)+variation);
        if (!(error<=1./4096)) return false;
        if (!configure_gradient(operation,paint,1.,std::max(minimumRamp,4096*error))) return false;
        // Unpremultiplying a ramp between different nonzero alphas amplifies
        // projection error in its straight RGB. A zero alpha adds no RGB.
        for (std::size_t i=1;i<paint.stops.size();++i) {
            const auto& left=paint.stops[i-1];
            const auto& right=paint.stops[i];
            const double low=std::min(left.color.a,right.color.a);
            const double high=std::max(left.color.a,right.color.a);
            if (low && (right.offset-left.offset)*low<=1024*error*high) return false;
        }
        operation.shapeGeometry={area.x+.5f,area.y+.5f,gpuXStep,gpuYStep};
        operation.shapeExtra[0]=gpuStart;
        return true;
    }

    static bool configure_conic(Operation& operation,const Canvas& target,const Rect& rect,const Paint& paint) {
        const auto& coords=paint.coordinates;
        const double x=coords[0],y=coords[1],angle=coords[2];
        constexpr double halfPi=Paint::fullTurn*.25;
        // Narrow ramps amplify the error in the shader's angular coordinate.
        constexpr double minimumRamp=1./1024;
        const double absAngle=std::abs(angle);
        if (paint.conicDeviceToUser || absAngle > 2*halfPi ||
                !std::all_of(coords.begin(),coords.end(),liveshell_canvas::number) ||
                !configure_gradient(operation,paint,1.,minimumRamp)) return false;
        const double dx=absAngle == halfPi ? 0 : std::cos(angle);
        const double dy=absAngle == 2*halfPi ? 0 : std::sin(angle);
        operation.shape=Shape::CanvasConic;
        operation.conicPremultiplied=paint.conicPremultiplied;
        constexpr double epsilon=std::numeric_limits<float>::epsilon();
        if (identityTransform(target)) {
            if (!bounds(target,rect,false,operation.area) ||
                    !conic_precision(operation.area,x,y,dx,dy,std::hypot(x-float(x),y-float(y)),8*epsilon)) return false;
            operation.shapeGeometry={float(x),float(y),float(dx),float(dy)};
            operation.shapeExtra={1,1,0};
            return true;
        }

        const auto& drawing=target.state.transform;
        const auto& [sx,shearY,shearX,sy,shiftX,shiftY]=drawing;
        const double det=sx*sy;
        if (shearX!=0 || shearY!=0 || !(std::abs(det)>=1e-18) ||
                !std::all_of(drawing.begin(),drawing.end(),liveshell_canvas::number)) return false;
        const PatternAxis xs{sx,shiftX,sy,det},ys{sy,shiftY,sx,det};
        Area area;
        if (!gradient_coverage(operation,target,rect,xs,ys,area)) return false;
        if (area.empty()) return true;

        const double centerX=sx*x+shiftX,centerY=sy*y+shiftY;
        const double inverseX=sy/det,inverseY=sx/det;
        if (!liveshell_canvas::number(centerX) || !liveshell_canvas::number(centerY) ||
                !liveshell_canvas::number(inverseX) || !liveshell_canvas::number(inverseY)) return false;
        // Keep the part of each center coordinate lost in the float uniform.
        const double residualX=float(centerX)-centerX,residualY=float(centerY)-centerY;
        if (!gradient_axis_precision(xs,area.x,area.x+area.w,x,float(centerX),float(residualX),float(inverseX)) ||
                !gradient_axis_precision(ys,area.y,area.y+area.h,y,float(centerY),float(residualY),float(inverseY))) return false;
        const double rayX=sx*dx,rayY=sy*dy;
        const double length=std::hypot(rayX,rayY);
        const double centerError=std::hypot(residualX-float(residualX),residualY-float(residualY));
        if (!conic_precision(area,centerX,centerY,rayX/length,rayY/length,centerError,16*epsilon)) return false;
        operation.shapeGeometry={float(centerX),float(centerY),float(dx),float(dy)};
        operation.effectExtra={float(residualX),float(residualY)};
        operation.shapeExtra[0]=float(inverseX);
        operation.shapeExtra[1]=float(inverseY);
        return true;
    }

    static bool radial_projection_safe(const Canvas& target,const Rect& rect,const Area& area,
                                       const PatternAxis& xs,const PatternAxis& ys,double precision) {
        Area clip;
        if (!clipBounds(target,clip)) return false;
        if (clip.empty()) return true;
        const auto& [a,b,c,d,tx,ty]=target.state.transform;
        const double w=std::abs(rect[2]),h=std::abs(rect[3]);
        const double x=rect[2]<0 ? rect[0]+rect[2] : rect[0];
        const double y=rect[3]<0 ? rect[1]+rect[3] : rect[1];

        // Bound the difference from the CPU inverse across the entire clip. The
        // caller checked that both inverses use the same rounded determinant.
        const auto maxDistance=[](int first,int count,double shift) {
            return std::max(std::abs(first+.5-shift),std::abs(first+count-.5-shift));
        };
        const double maxX=maxDistance(clip.x,clip.w,tx),maxY=maxDistance(clip.y,clip.h,ty);
        const auto inverseError=[&](double diagonal,double cross) {
            constexpr double epsilon=std::numeric_limits<double>::epsilon();
            constexpr double minimum=std::numeric_limits<double>::min();
            return (cross*(1+8*epsilon)+8*epsilon*diagonal+minimum)/std::abs(xs.determinant)+minimum;
        };
        const double errorX=inverseError(std::abs(d)*maxX,std::abs(c)*maxY);
        const double errorY=inverseError(std::abs(a)*maxY,std::abs(b)*maxX);
        // Euclidean distance is 1-Lipschitz. Keep the extra radial error below
        // 1/4096 of the narrowest allowed ramp, as for linear gradients.
        if (!(std::hypot(errorX,errorY)<=precision/4096)) return false;

        const auto coverageMatches=[](const PatternAxis& axis,int first,int count,double low,double high,
                                      double error,int coveredFirst,int coveredCount) {
            const int coveredEnd=coveredFirst+coveredCount;
            // The projection is monotone, even for reflected axes. Test the
            // closest covered and uncovered sample on each side of the interval.
            const auto below=[&](int pixel) { return low-axis.userCoordinate(pixel)>error; };
            const auto above=[&](int pixel) { return axis.userCoordinate(pixel)-high>error; };
            if (coveredCount) {
                const double atFirst=axis.userCoordinate(coveredFirst),atLast=axis.userCoordinate(coveredEnd-1);
                if (!(std::min(atFirst,atLast)-low>error && high-std::max(atFirst,atLast)>error)) return false;
            }
            return (coveredFirst==first || (axis.scale>0 ? below(coveredFirst-1) : above(coveredFirst-1))) &&
                (coveredEnd==first+count || (axis.scale>0 ? above(coveredEnd) : below(coveredEnd)));
        };
        if (!coverageMatches(xs,clip.x,clip.w,x,x+w,errorX,area.x,area.w) ||
                !coverageMatches(ys,clip.y,clip.h,y,y+h,errorY,area.y,area.h)) return false;
        if (area.empty() || compositesOutsideGeometry(target.state.blend)) return true;

        // Ordinary blends visit only the CPU's transformed rectangle bounds.
        // Reproduce those corner expressions before accepting the proven area.
        double left=target.width,top=target.height,right=0,bottom=0;
        for (int corner=0;corner<4;++corner) {
            const double u=x+(corner&1?w:0),v=y+(corner&2?h:0);
            const double px=a*u+c*v+tx,py=b*u+d*v+ty;
            left=std::min(left,px);right=std::max(right,px);
            top=std::min(top,py);bottom=std::max(bottom,py);
        }
        return std::floor(left)<=area.x && std::ceil(right)>=area.x+area.w &&
            std::floor(top)<=area.y && std::ceil(bottom)>=area.y+area.h;
    }

    static bool configure_radial(Operation& operation,const Canvas& target,const Rect& rect,const Paint& paint) {
        const auto& coords=paint.coordinates;
        const auto [x0,y0,r0,x1,y1,r1]=coords;
        if (!std::all_of(coords.begin(),coords.end(),liveshell_canvas::number) ||
                r0 < 0 || r1 < 0 || r0 == r1) return false;
        const double dr=r1-r0,dx=x1-x0,dy=y1-y0;
        const double radiusSpan=std::abs(dr);
        const bool nested=dx!=0 || dy!=0;
        if (nested && (std::hypot(dx,dy)>.5*radiusSpan || dr*dr-(dx*dx+dy*dy)<1e-12)) return false;
        const double kx=dx/dr,ky=dy/dr;
        const double originX=x0-r0*kx,originY=y0-r0*ky;
        double precision=16*std::numeric_limits<float>::epsilon()*
            std::max({1.,std::abs(x0),std::abs(y0),r0,r1});
        // Subtracting r0 from the solved radius costs precision before dividing by dr.
        if (nested) precision=std::max(precision,std::max(r0,r1)/256.);
        if (radiusSpan <= precision || !configure_gradient(operation,paint,radiusSpan,precision)) return false;
        operation.shape=nested ? Shape::CanvasNestedRadial : Shape::CanvasRadial;
        operation.radialSlope={float(kx),float(ky)};
        operation.shapeGeometry={float(originX),float(originY),float(r0),float(dr)};
        operation.shapeExtra={1,1,0};
        const bool identity=identityTransform(target);
        if (!nested && identity && bounds(target,rect,false,operation.area)) return true;

        const auto& drawing=target.state.transform;
        const auto& [sx,shearY,shearX,sy,shiftX,shiftY]=drawing;
        const double det=sx*sy;
        const bool projected=shearX!=0 || shearY!=0;
        if ((projected && (nested || sx*sy-shearY*shearX!=det)) || !(std::abs(det)>=1e-18) ||
                !std::all_of(drawing.begin(),drawing.end(),liveshell_canvas::number)) return false;
        const PatternAxis xs{sx,shiftX,sy,det},ys{sy,shiftY,sx,det};
        Area area;
        if (!gradient_coverage(operation,target,rect,xs,ys,area)) return false;
        if (projected && !radial_projection_safe(target,rect,area,xs,ys,precision)) return false;
        if (area.empty() || (!nested && identity)) return true;

        const double centerX=sx*originX+shiftX,centerY=sy*originY+shiftY;
        const double inverseX=sy/det,inverseY=sx/det;
        if (!liveshell_canvas::number(centerX) || !liveshell_canvas::number(centerY) ||
                !liveshell_canvas::number(inverseX) || !liveshell_canvas::number(inverseY)) return false;
        // Subtract the device center before inverse scaling, retaining the bits lost
        // in the float center uniform so samples near the center stay accurate.
        const float deviceX=float(centerX),deviceY=float(centerY);
        const float residualX=float(deviceX-centerX),residualY=float(deviceY-centerY);
        double nearestX=std::numeric_limits<double>::infinity(),nearestY=nearestX;
        if (!gradient_axis_precision(xs,area.x,area.x+area.w,originX,deviceX,residualX,float(inverseX),
                nested ? &nearestX : nullptr) ||
                !gradient_axis_precision(ys,area.y,area.y+area.h,originY,deviceY,residualY,float(inverseY),
                nested ? &nearestY : nullptr)) return false;
        // The CPU's original discriminant subtracts terms of order r0² near the apex.
        // Keep samples within the resulting cancellation window on the CPU.
        if (nested && r0>0) {
            constexpr double epsilon=std::numeric_limits<double>::epsilon();
            const double tolerance=64*std::sqrt(epsilon)*r0+4*epsilon*std::hypot(x0,y0);
            if (std::hypot(nearestX,nearestY)<=tolerance) return false;
        }
        operation.shapeGeometry[0]=deviceX;
        operation.shapeGeometry[1]=deviceY;
        operation.effectExtra={residualX,residualY};
        operation.shapeExtra[0]=float(inverseX);
        operation.shapeExtra[1]=float(inverseY);
        return true;
    }

    static bool configure_shape(Operation& operation,const Canvas& target,const Rect& rect,const Paint& paint) {
        using Kind = Paint::Kind;
        const auto& coords = paint.coordinates;
        switch (paint.kind) {
        case Kind::Solid:
            return true;
        case Kind::ViewportEllipse: {
            const auto [w,h,start,end,alphaStart,alphaEnd] = coords;
            if (rect != Rect{0,0,double(target.width),double(target.height)} ||
                    w != target.width || h != target.height || start < 0 || end > 1 || !(end-start >= 1./1024) ||
                    !(alphaStart >= 0 && alphaStart <= 1 && alphaEnd >= 0 && alphaEnd <= 1)) return false;
            operation.shape = Shape::ViewportEllipse;
            operation.shapeGeometry = {float(start),float(end),float(alphaStart),float(alphaEnd)};
            return true;
        }
        case Kind::CssEllipse:
        case Kind::CssTiledRadial:
        case Kind::CssInsetEllipse: {
            const auto [x,y,rx,ry,stroke,unused] = coords;
            (void)unused;
            if (!std::all_of(coords.begin(),coords.end(),liveshell_canvas::number) ||
                    float(rx) <= 0 || float(ry) <= 0 || stroke < 0) return false;
            operation.shape = Shape::CssEllipse;
            operation.shapeGeometry = {float(x),float(y),float(rx),float(ry)};
            operation.shapeExtra = {float(rx-stroke),float(ry-stroke),float(stroke > 0)};
            if (paint.kind != Kind::CssEllipse) {
                const auto& effect = paint.cssEffect;
                if (stroke != 0 || paint.color.a != 255 ||
                        !std::all_of(effect.begin(),effect.end(),liveshell_canvas::number) ||
                        !(float(effect[2]) > 0 && float(effect[3]) > 0)) return false;
                operation.effectGeometry = {float(effect[0]),float(effect[1]),float(effect[2]),float(effect[3])};
                operation.effectExtra = {float(effect[4]),float(effect[5])};
                if (paint.kind == Kind::CssInsetEllipse) {
                    if (effect[4] < 0 || effect[4] > 1) return false;
                    operation.shape = Shape::CssInsetEllipse;
                } else {
                    if (!(float(effect[4]) > 0 && float(effect[5]) > 0) ||
                            paint.stops.size() < 2 || paint.stops.size() > Paint::cssRadialStopLimit) return false;
                    operation.shape = Shape::CssTiledRadial;
                    operation.effectRowCount = GLsizei(paint.stops.size());
                    double previous = 0;
                    for (std::size_t i=0;i<paint.stops.size();++i) {
                        const auto& [offset,c] = paint.stops[i];
                        if (!(offset >= previous && offset <= 1) || c.a != 255) return false;
                        previous = offset;
                        operation.effectRows[i*4] = float(offset);
                        operation.effectRows[i*4+1] = c.r;
                        operation.effectRows[i*4+2] = c.g;
                        operation.effectRows[i*4+3] = c.b;
                    }
                }
            }
            return true;
        }
        case Kind::CssBottomGradient: {
            const auto w = coords[0], h = coords[1];
            if (!liveshell_canvas::number(w) || !liveshell_canvas::number(h) ||
                    float(w) <= 0 || float(h) <= 0) return false;
            const auto end = paint.endColor;
            operation.shape = Shape::CssBottomGradient;
            operation.shapeGeometry = {float(w),float(h),0,0};
            operation.shapeExtra = {float(end.r),float(end.g),float(end.b)};
            return true;
        }
        case Kind::CssOuterShadow: {
            const auto& shadows = paint.cssShadowEllipses;
            const auto cos = paint.cssEffect[0], sin = paint.cssEffect[1];
            if (!std::all_of(coords.begin(),coords.end(),liveshell_canvas::number) ||
                    !(float(coords[2]) > 0 && float(coords[3]) > 0) || coords[4] != 0 || paint.color.a != 255 ||
                    !(std::abs(std::hypot(cos,sin)-1.) <= 1e-6) ||
                    shadows.empty() || shadows.size() > Paint::cssOuterShadowLimit) return false;
            operation.shape = Shape::CssOuterShadow;
            operation.shapeGeometry = {float(coords[0]),float(coords[1]),float(coords[2]),float(coords[3])};
            operation.effectExtra = {float(cos),float(sin)};
            operation.effectRowCount = GLsizei(shadows.size());
            for (std::size_t i=0;i<shadows.size();++i) {
                const auto& shadow = shadows[i];
                if (!std::all_of(shadow.begin(),shadow.end(),liveshell_canvas::number) ||
                        !(float(shadow[2]) > 0 && float(shadow[3]) > 0)) return false;
                std::copy(shadow.begin(),shadow.end(),operation.effectRows.begin()+4*i);
            }
            return true;
        }
        default:
            return false;
        }
    }

    Result enqueue(Canvas& canvas,Operation& operation,const ImageDraw* image = nullptr,bool smoothing = false) {
        if (!initialize()) return Result::Failed;
        if (operation.shape==Shape::CanvasPattern && operation.source) {
            const auto& source=*operation.source;
            if ((exceedsTextureCache(source) && extendedBlurTarget_!=&source) || exceedsTextureCache(canvas))
                return Result::UseCpu;
            const auto targetBytes=surfaceBytesNeeded(canvas,true);
            const auto sourceBytes=surfaceBytesNeeded(source,false);
            if (!textureSpace(sourceBytes+targetBytes)) return failed_?Result::Failed:Result::UseCpu;
        }
        const bool crop = image && operation.source != &canvas && operation.source!=extendedBlurTarget_ &&
            exceedsTextureCache(*operation.source) &&
            !webgl_.matches(*operation.source);
        Area sourceRegion, sampledArea;
        if (crop) {
            sourceRegion = cropRegion(*operation.source,*image);
            if (sourceRegion.empty() && !sampledImageArea(canvas,operation,*image,sampledArea)) return Result::UseCpu;
        }
        if ((pendingTarget_ && pendingTarget_ != &canvas) || pending_.size() == batchLimit ||
                operation.source == &canvas ||
                std::any_of(pending_.begin(),pending_.end(),[&](const auto& prior) {
                    return prior.area.intersects(operation.area);
                })) {
            if (!flush()) return Result::Failed;
        }
        if (!crop && operation.source) {
            auto source = image?stageSprite(canvas,operation):Result::UseCpu;
            if (source==Result::UseCpu) source=surface(*operation.source,false);
            if (source != Result::Drawn) return source;
        }
        const auto target = surface(canvas,true);
        if (target != Result::Drawn) return target;
        if (crop) {
            auto staged = sourceRegion.empty() ? Result::UseCpu : stageCrop(operation,sourceRegion);
            if (staged == Result::UseCpu) {
                if (!sourceRegion.empty() && !sampledImageArea(canvas,operation,*image,sampledArea)) return Result::UseCpu;
                staged = stageSampledImage(canvas,operation,*image,sampledArea,smoothing);
            }
            if (staged != Result::Drawn) return staged;
        }
        pendingTarget_ = &canvas;
        pending_.push_back(operation);
        ++counts_.operations;
        if (operation.shape == Shape::ViewportEllipse || operation.shape == Shape::CssEllipse ||
                operation.shape == Shape::CssTiledRadial || operation.shape == Shape::CssInsetEllipse ||
                operation.shape == Shape::CssOuterShadow) ++counts_.ellipses;
        return Result::Drawn;
    }

    bool exceedsTextureCache(const Canvas& canvas) const {
        return canvas.width > maxTextureSize_ || canvas.height > maxTextureSize_ || canvas.pixels.size() > byteLimit;
    }

    static std::uint64_t spriteMask(const Area& slot) {
        return ((UINT64_C(1)<<slot.w)-1)<<slot.x;
    }

    void forgetSprite(const Canvas& canvas) {
        const auto found=spriteSlots_.find(&canvas);
        if(found==spriteSlots_.end())return;
        const auto& slot=found->second;
        const auto mask=spriteMask(slot);
        for(int row=slot.y;row<slot.y+slot.h;++row)spriteCells_[row]&=~mask;
        spriteSlots_.erase(found);
    }

    Area findSpriteSlot(int width,int height) const {
        const int cellsWide=(width+spriteCell-1)/spriteCell, cellsHigh=(height+spriteCell-1)/spriteCell;
        for(int y=0;y+cellsHigh<=spriteRows;++y){
            std::uint64_t blocked=0;
            for(int row=y;row<y+cellsHigh;++row)blocked|=spriteCells_[row];
            for(int x=0;x+cellsWide<=spriteColumns;++x){
                const Area slot{x,y,cellsWide,cellsHigh};
                if(!(blocked&spriteMask(slot)))return slot;
            }
        }
        return {};
    }

    Result stageSprite(const Canvas& target,Operation& operation) {
        const auto& source=*operation.source;
        const auto& area=operation.area;
        const int x=area.x+operation.offsetX,y=area.y+operation.offsetY;
        // Only texelFetch draws entirely within one sprite can use the page.
        if(operation.shape!=Shape::None||&source==&target||source.width>spriteMaxExtent||
           source.height>spriteMaxExtent||surfaces_.count(&source)||webgl_.matches(source)||
           compositesOutsideGeometry(target.state.blend)||x<0||y<0||
           x+area.w>source.width||y+area.h>source.height)return Result::UseCpu;
        auto found=spriteSlots_.find(&source);
        if(found==spriteSlots_.end()){
            const auto required=surfaceBytesNeeded(target,true)+(spriteTexture_?0:spriteBytes);
            if(required>byteLimit-usedBytes_||spriteWidth>maxTextureSize_||spriteHeight>maxTextureSize_)
                return Result::UseCpu;
            const auto slot=findSpriteSlot(source.width,source.height);
            if(slot.empty())return Result::UseCpu;
            if(!restoreCompositor())return Result::Failed;
            if(!spriteTexture_){
                spriteTexture_=makeTexture(spriteWidth,spriteHeight,nullptr);
                usedBytes_+=spriteBytes;
            }
            {
                const ProfileScope profile(*this,profileTotals_.texture);
                glActiveTexture(GL_TEXTURE0);
                glBindTexture(GL_TEXTURE_2D,spriteTexture_);
                glBindBuffer(GL_PIXEL_UNPACK_BUFFER,0);
                glPixelStorei(GL_UNPACK_ALIGNMENT,1);
                glPixelStorei(GL_UNPACK_ROW_LENGTH,0);
                glPixelStorei(GL_UNPACK_SKIP_PIXELS,0);
                glPixelStorei(GL_UNPACK_SKIP_ROWS,0);
                glTexSubImage2D(GL_TEXTURE_2D,0,slot.x*spriteCell,slot.y*spriteCell,
                                source.width,source.height,GL_RGBA,GL_UNSIGNED_BYTE,source.pixels.data());
            }
            if(!okay())return Result::Failed;
            const auto mask=spriteMask(slot);
            for(int row=slot.y;row<slot.y+slot.h;++row)spriteCells_[row]|=mask;
            found=spriteSlots_.emplace(&source,slot).first;
            ++counts_.spriteUploads;
            ++counts_.uploads;
        }
        operation.sprite=true;
        operation.offsetX+=found->second.x*spriteCell;
        operation.offsetY+=found->second.y*spriteCell;
        return Result::Drawn;
    }

    bool textureSpace(std::size_t bytes,std::size_t replaced=0) {
        const auto available=byteLimit-usedBytes_+replaced;
        if(bytes<=available)return true;
        if(!spriteTexture_||!spriteSlots_.empty()||bytes>available+spriteBytes||!restoreCompositor())return false;
        glDeleteTextures(1,&spriteTexture_);
        spriteTexture_=0;
        usedBytes_-=spriteBytes;
        return okay();
    }

    Result surface(const Canvas& canvas,bool target) {
        if(extendedBlurTarget_==&canvas)return target?Result::UseCpu:Result::Drawn;
        if (exceedsTextureCache(canvas)) return Result::UseCpu;
        if (!target && webgl_.matches(canvas)) return webGLSurface(canvas);
        const auto sprite=spriteSlots_.find(&canvas);
        if(sprite!=spriteSlots_.end()&&!surfaces_.count(&canvas)){
            const auto result=ensureSurface(canvas,target,nullptr);
            if(result!=Result::Drawn)return result;
            // A scaled or transformed draw needs source-local texture bounds.
            // Keep the shared slot for any queued draws that still reference it.
            const auto& slot=sprite->second;
            const int x=slot.x*spriteCell,y=slot.y*spriteCell;
            attach(GL_READ_FRAMEBUFFER,read_,spriteTexture_);
            attach(GL_DRAW_FRAMEBUFFER,draw_,surfaces_.at(&canvas).front);
            glReadBuffer(GL_COLOR_ATTACHMENT0);
            glDrawBuffer(GL_COLOR_ATTACHMENT0);
            glDisable(GL_SCISSOR_TEST);
            glBlitFramebuffer(x,y,x+canvas.width,y+canvas.height,0,0,canvas.width,canvas.height,
                              GL_COLOR_BUFFER_BIT,GL_NEAREST);
            return okay()?Result::Drawn:Result::Failed;
        }
        return ensureSurface(canvas,target,canvas.pixels.data());
    }

    Result extendedBlurSurface(const Canvas& canvas) {
        if(extendedBlurTarget_==&canvas)return Result::Drawn;
        if(extendedBlurTarget_||extendedBlurReleased_)return Result::UseCpu;
        // Replacing a previously sampled CPU crop leaves only the dedicated front.
        forget(canvas);
        if(failed_||!restoreCompositor())return Result::Failed;
        auto& surface=surfaces_.try_emplace(&canvas).first->second;
        surface.bytes=canvas.pixels.size();
        surface.front=makeTexture(canvas.width,canvas.height,canvas.pixels.data());
        extendedBlurTarget_=&canvas;
        ++counts_.uploads;
        return okay()?Result::Drawn:Result::Failed;
    }

    Area cropRegion(const Canvas& canvas,const ImageDraw& rect) const {
        const auto [sx,sy,sw,sh,x,y,w,h] = rect;
        // Affine shader coordinates use floats. Restrict magnification of
        // coordinate error so the two-texel border covers it and the filter.
        if (w < 1 || h < 1 || sw > w*128 || sh > h*128) return {};
        const int left = std::max(0,int(std::floor(sx))-2);
        const int top = std::max(0,int(std::floor(sy))-2);
        const Area region{left,top,std::min(canvas.width,int(std::ceil(sx+sw))+2)-left,
            std::min(canvas.height,int(std::ceil(sy+sh))+2)-top};
        const std::size_t bytes = std::size_t(region.w)*region.h*4;
        if (bytes > cropByteLimit || region.w > maxTextureSize_ || region.h > maxTextureSize_) return {};
        return region;
    }

    Result stageCrop(Operation& operation,const Area& region) {
        const auto& canvas = *operation.source;
        const std::size_t bytes = std::size_t(region.w)*region.h*4;
        auto found = surfaces_.find(&canvas);
        if (found == surfaces_.end() || !(found->second.sourceArea.intersection(region) == region)) {
            const auto reclaimed = found == surfaces_.end() ? 0 : found->second.bytes;
            if (!textureSpace(bytes,reclaimed)) return failed_?Result::Failed:Result::UseCpu;
            forget(canvas);
            if (failed_ || !restoreCompositor()) return Result::Failed;
            const auto* pixels = canvas.pixels.data()+(std::size_t(region.y)*canvas.width+region.x)*4;
            Surface staged;
            staged.front = makeTexture(region.w,region.h,pixels,canvas.width);
            staged.bytes = bytes;
            staged.sourceArea = region;
            usedBytes_ += bytes;
            found = surfaces_.emplace(&canvas,staged).first;
            ++counts_.uploads;
            counts_.croppedUploadBytes += bytes;
            if (!okay()) return Result::Failed;
        }
        operation.offsetX -= found->second.sourceArea.x;
        operation.offsetY -= found->second.sourceArea.y;
        return Result::Drawn;
    }

    static bool sampledImageArea(const Canvas& target,const Operation& operation,const ImageDraw& rect,Area& area) {
        area = operation.area;
        if (compositesOutsideGeometry(target.state.blend)) {
            Area geometry;
            if (!affineImageBounds(target,rect,geometry)) return false;
            area = area.intersection(geometry);
        }
        return area.empty() || std::size_t(area.w)*area.h <= sampledPixelLimit;
    }

    Result stageSampledImage(const Canvas& target,Operation& operation,const ImageDraw& rect,
            const Area& area,bool smoothing) {
        operation.effectRowCount = 0;
        if (area.empty()) {
            operation.source = nullptr;
            operation.shape = Shape::None;
            operation.paint.color = {0,0,0,0};
            return Result::Drawn;
        }
        const auto pixelCount = std::size_t(area.w)*area.h;
        if (sampledImage_ && !flush()) return Result::Failed;
        if (!textureSpace(pixelCount*4)) return failed_?Result::Failed:Result::UseCpu;
        if (!restoreCompositor()) return Result::Failed;

        // An oversized Canvas cannot be a GPU draw target. Sample its CPU
        // pixels now, then queue an independent snapshot of the visible patch.
        const auto& source = *operation.source;
        const auto* pixels = source.pixels.data();
        const auto [a,b,c,d,tx,ty]=target.state.transform;
        const auto [sx,sy,sw,sh,x,y,w,h]=rect;
        const double det=a*d-b*c;
        std::vector<std::uint8_t> sampled(pixelCount*4);
        for (int row=0;row<area.h;++row) for (int column=0;column<area.w;++column) {
            const double dx=area.x+column+.5-tx,dy=area.y+row+.5-ty;
            const double u=(d*dx-c*dy)/det,v=(-b*dx+a*dy)/det;
            auto* dest=sampled.data()+(std::size_t(row)*area.w+column)*4;
            if (u>=x&&u<x+w&&v>=y&&v<y+h) {
                const auto color=liveshell_canvas::sampleImagePixel(pixels,source.width,source.height,
                    sx+(u-x)*sw/w,sy+(v-y)*sh/h,smoothing);
                if (color.a) { dest[0]=color.r;dest[1]=color.g;dest[2]=color.b;dest[3]=color.a; }
            } else {
                // Zero-alpha RGB does not contribute to any blend. Mark an
                // uncovered pixel separately so it preserves the backdrop.
                dest[0]=1;
            }
        }
        sampledImage_ = makeTexture(area.w,area.h,sampled.data());
        sampledBytes_ = sampled.size();
        usedBytes_ += sampledBytes_;
        ++counts_.uploads;
        counts_.sampledUploadBytes += sampledBytes_;
        operation.source = nullptr;
        operation.shape = Shape::SampledImage;
        operation.offsetX = -area.x;
        operation.offsetY = -area.y;
        return okay() ? Result::Drawn : Result::Failed;
    }

    void releaseSampledImage() noexcept {
        if (!sampledImage_) return;
        glDeleteTextures(1,&sampledImage_);
        usedBytes_ -= sampledBytes_;
        sampledImage_ = 0;
        sampledBytes_ = 0;
    }

    bool hasPendingSource(const Canvas& canvas) const {
        return std::any_of(pending_.begin(),pending_.end(),[&](const auto& operation) {
            return operation.source == &canvas;
        });
    }

    Result webGLSurface(const Canvas& canvas) {
        const auto version = webgl_.colorVersion(canvas);
        auto existing = surfaces_.find(&canvas);
        if (version && existing != surfaces_.end() && existing->second.webGLVersion == version)
            return Result::Drawn;
        // The cached compositor texture records pixels at drawImage time.
        // Finish earlier operations that read it before replacing its contents.
        if ((hasPendingSource(canvas) && !flush()) || !restoreCompositor()) return Result::Failed;
        const EGLContext compositor = eglGetCurrentContext();
        WebGLRenderer::SharedCanvas shared;
        const bool sharedTexture = webgl_.shareTexture(canvas,shared);
        if (eglGetCurrentContext() != compositor) {
            failed_ = true;
            return Result::Failed;
        }
        if (sharedTexture) {
            const auto destination = ensureSurface(canvas,false,nullptr);
            if (destination != Result::Drawn) {
                glDeleteSync(shared.ready);
                return destination;
            }
            auto& surface = surfaces_.at(&canvas);
            if (transferWebGL(canvas,shared,surface.front)) {
                surface.webGLVersion = version;
                return Result::Drawn;
            }
        }
        // Only a Canvas registered through WebGL's mutable dispatch can match.
        if (!prepareSource(const_cast<Canvas&>(canvas))) return Result::Failed;
        // When CPU pixels are already current, prepareSource leaves the old
        // compositor texture alone. Drop any stale or failed shared copy.
        forget(canvas);
        if (failed_) return Result::Failed;
        const auto destination = ensureSurface(canvas,false,canvas.pixels.data());
        if (destination == Result::Drawn) surfaces_.at(&canvas).webGLVersion = version;
        return destination;
    }

    bool transferWebGL(const Canvas& canvas,const WebGLRenderer::SharedCanvas& shared,GLuint destination) {
        const ProfileScope profile(*this,profileTotals_.texture);
        glWaitSync(shared.ready,0,GL_TIMEOUT_IGNORED);
        glDeleteSync(shared.ready);
        attach(GL_READ_FRAMEBUFFER,read_,shared.texture);
        attach(GL_DRAW_FRAMEBUFFER,draw_,destination);
        glReadBuffer(GL_COLOR_ATTACHMENT0);
        glDrawBuffer(GL_COLOR_ATTACHMENT0);
        const bool complete = glCheckFramebufferStatus(GL_READ_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE &&
            glCheckFramebufferStatus(GL_DRAW_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
        if (complete) {
            glDisable(GL_SCISSOR_TEST);
            glDisable(GL_FRAMEBUFFER_SRGB);
            // Canvas textures store row zero at the top; WebGL's default
            // target stores it at the bottom.
            glBlitFramebuffer(0,0,canvas.width,canvas.height,0,canvas.height,canvas.width,0,
                GL_COLOR_BUFFER_BIT,GL_NEAREST);
        }
        attach(GL_READ_FRAMEBUFFER,read_,0);
        const bool transferred = clearErrors() && complete;
        if (complete) {
            // A later child write must wait until this context reads the
            // shared texture. If fencing fails, finish synchronously instead.
            auto consumed = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE,0);
            if (consumed) {
                glFlush();
                if (!webgl_.releaseSharedTexture(consumed)) {
                    glDeleteSync(consumed);
                    glFinish();
                }
            } else glFinish();
        }
        if (!clearErrors() || !transferred) return false;
        ++counts_.webGLTransfers;
        return true;
    }

    static bool usesFullHdScratch(const Canvas& canvas) {
        return canvas.width == fullHdWidth && canvas.height == fullHdHeight;
    }

    std::size_t surfaceBytesNeeded(const Canvas& canvas,bool target) const {
        const auto found = surfaces_.find(&canvas);
        const auto bytes = canvas.pixels.size();
        const auto front = found == surfaces_.end() ? bytes : 0;
        if (!target) return front;
        if (usesFullHdScratch(canvas)) return front + (fullHdScratch_ ? 0 : fullHdBytes);
        return front + (found == surfaces_.end() || !found->second.back ? bytes : 0);
    }

    Result ensureSurface(const Canvas& canvas,bool target,const void* pixels) {
        auto found = surfaces_.find(&canvas);
        if (found != surfaces_.end() && (!target || found->second.back || found->second.sharedBack))
            return Result::Drawn;
        const auto needed = surfaceBytesNeeded(canvas,target);
        if (!textureSpace(needed)) return failed_?Result::Failed:Result::UseCpu;
        if (!restoreCompositor()) return Result::Failed;
        const auto bytes = canvas.pixels.size();
        if (found == surfaces_.end()) {
            Surface s;
            s.bytes = bytes;
            s.front = makeTexture(canvas.width,canvas.height,pixels);
            usedBytes_ += bytes;
            found = surfaces_.emplace(&canvas,s).first;
            if (pixels) ++counts_.uploads;
        }
        if (target && usesFullHdScratch(canvas)) {
            if (!fullHdScratch_) {
                fullHdScratch_ = makeTexture(fullHdWidth,fullHdHeight,nullptr);
                usedBytes_ += fullHdBytes;
            }
            found->second.sharedBack = true;
            ++fullHdTargets_;
        } else if (target) {
            found->second.back = makeTexture(canvas.width,canvas.height,nullptr);
            usedBytes_ += bytes;
        }
        return okay() ? Result::Drawn : Result::Failed;
    }

    GLuint makeTexture(int width,int height,const void* pixels,int rowLength = 0) {
        const ProfileScope profile(*this,profileTotals_.texture);
        ++counts_.textures;
        GLuint texture = 0;
        glGenTextures(1,&texture);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D,texture);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
        glBindBuffer(GL_PIXEL_UNPACK_BUFFER,0);
        glPixelStorei(GL_UNPACK_ALIGNMENT,1);
        glPixelStorei(GL_UNPACK_ROW_LENGTH,rowLength);
        glPixelStorei(GL_UNPACK_SKIP_PIXELS,0);
        glPixelStorei(GL_UNPACK_SKIP_ROWS,0);
        glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,width,height,0,GL_RGBA,GL_UNSIGNED_BYTE,pixels);
        if (rowLength) glPixelStorei(GL_UNPACK_ROW_LENGTH,0);
        return texture;
    }

    static void attach(GLenum target,GLuint fbo,GLuint texture) {
        glBindFramebuffer(target,fbo);
        glFramebufferTexture2D(target,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,texture,0);
    }
    bool readSurface(GLuint texture,int x,int y,int width,int height,
                     std::uint8_t* destination,std::size_t stride) {
        if (!restoreCompositor()) return false;
        const ProfileScope profile(*this,profileTotals_.read);
        attach(GL_READ_FRAMEBUFFER,read_,texture);
        glReadBuffer(GL_COLOR_ATTACHMENT0);
        glBindBuffer(GL_PIXEL_PACK_BUFFER,0);
        glPixelStorei(GL_PACK_ALIGNMENT,1);
        glPixelStorei(GL_PACK_ROW_LENGTH,GLint(stride/4));
        glPixelStorei(GL_PACK_SKIP_PIXELS,0);
        glPixelStorei(GL_PACK_SKIP_ROWS,0);
        glReadPixels(x,y,width,height,GL_RGBA,GL_UNSIGNED_BYTE,destination);
        glPixelStorei(GL_PACK_ROW_LENGTH,0);
        if (!okay()) return false;
        ++counts_.reads;
        counts_.readBytes += std::size_t(width)*height*4;
        return true;
    }
    static void setCompositorRasterState() {
        for (GLenum state : {GL_SCISSOR_TEST,GL_BLEND,GL_DEPTH_TEST,GL_STENCIL_TEST,GL_CULL_FACE,
                 GL_DITHER,GL_FRAMEBUFFER_SRGB,GL_COLOR_LOGIC_OP,GL_RASTERIZER_DISCARD}) glDisable(state);
        glPolygonMode(GL_FRONT_AND_BACK,GL_FILL);
        glColorMask(GL_TRUE,GL_TRUE,GL_TRUE,GL_TRUE);
    }
    static GLuint linkProgram(const char* vertex,const char* fragment);
    bool initializeMediaColor();
    bool flush();
    void blitCompositorArea(const Area& area) {
        const int x2=area.x+area.w,y2=area.y+area.h;
        glBlitFramebuffer(area.x,area.y,x2,y2,area.x,area.y,x2,y2,
                          GL_COLOR_BUFFER_BIT,GL_NEAREST);
        counts_.compositorBlitPixels+=area.pixels();
    }
    void drawRectInstances(std::size_t first,std::size_t count,int width,int height);
    bool initialize();
    bool restoreCompositor() {
        if (webgl_.restoreCompositor()) return true;
        failed_ = true;
        return false;
    }
    static bool clearErrors() {
        bool good = true;
        while (glGetError() != GL_NO_ERROR) good = false;
        return good;
    }
    bool okay() {
        if (!clearErrors()) failed_ = true;
        return !failed_;
    }

    GLuint program_ = 0, vao_ = 0, draw_ = 0, read_ = 0;
    GLuint mediaColorProgram_ = 0;
    GLint mediaColorSource_ = -1, mediaColorHue_ = -1, mediaColorFactors_ = -1;
    GLint mediaColorRows_ = -1, mediaColorStageCount_ = -1;
    GLuint rectVao_ = 0, rectBuffer_ = 0;
    GLint rectViewport_ = -1, usingRectInstances_ = -1;
    GLint backdrop_ = -1, image_ = -1, sourced_ = -1, offset_ = -1, preserveTransparent_ = -1;
    GLint paint_ = -1, post_ = -1, modes_ = -1, alphas_ = -1, shapeGeometry_ = -1, shapeExtra_ = -1;
    GLint effectGeometry_ = -1, effectExtra_ = -1, effectRows_ = -1, effectRowCount_ = -1, gradientOffsets_ = -1;
    GLint radialSlope_ = -1;
    GLint colorFilterRows_ = -1, colorFilterCount_ = -1;
    bool failed_ = false;
    WebGLRenderer webgl_;
    static constexpr std::size_t blurWorkLimit=64u<<20;
    CanvasBlur blur_;
    CanvasMediaBlur mediaBlur_;
    Canvas mediaBlurFitted_{0,0};
    const Canvas* extendedBlurTarget_=nullptr;
    bool extendedBlurReleased_=false;
    unsigned commandDepth_=0;
    std::size_t blurWork_=blurWorkLimit;
    GLint maxTextureSize_ = 0;
    std::size_t usedBytes_ = 0;
    GLuint fullHdScratch_ = 0;
    std::size_t fullHdTargets_ = 0;
    GLuint sampledImage_ = 0;
    std::size_t sampledBytes_ = 0;
    std::unordered_map<const Canvas*,Surface> surfaces_;
    GLuint spriteTexture_ = 0;
    std::array<std::uint64_t,spriteRows> spriteCells_{};
    std::unordered_map<const Canvas*,Area> spriteSlots_;
    const Canvas* pendingTarget_ = nullptr;
    std::vector<Operation> pending_;
    Counts counts_;
    ProfileClock profileClock_ = ProfileClock::NotSampled;
    bool profileDetails_ = false;
    std::uint64_t profileStart_ = 0;
    ProfileTotals profileBefore_, profileTotals_;
};

inline void CanvasRenderer::drawRectInstances(std::size_t first,std::size_t count,int width,int height) {
    std::array<RectInstance,batchLimit> instances;
    for (std::size_t i = 0; i < count; ++i) {
        const auto& operation = pending_[first+i];
        const auto [x,y,w,h] = operation.area;
        const auto color = operation.paint.color;
        instances[i] = {{float(x),float(y),float(w),float(h)},
            {float(color.r),float(color.g),float(color.b),float(color.a)}};
    }
    const auto& brush = pending_[first].paint;
    glDisable(GL_SCISSOR_TEST);
    glBindVertexArray(rectVao_);
    glBindBuffer(GL_ARRAY_BUFFER,rectBuffer_);
    glBufferData(GL_ARRAY_BUFFER,GLsizeiptr(count*sizeof(RectInstance)),instances.data(),GL_STREAM_DRAW);
    glBindBuffer(GL_ARRAY_BUFFER,0);
    glUniform1i(usingRectInstances_,1);
    glUniform2f(rectViewport_,float(width),float(height));
    glUniform1i(sourced_,0);
    glUniform2i(preserveTransparent_,brush.preserveTransparent,0);
    glUniform4i(modes_,int(brush.mode),0,0,0);
    glUniform2f(alphas_,float(std::clamp(brush.alpha,0.,1.)),1.f);
    glDrawArraysInstanced(GL_TRIANGLE_STRIP,0,4,GLsizei(count));
    glUniform1i(usingRectInstances_,0);
    glBindVertexArray(vao_);
    glEnable(GL_SCISSOR_TEST);
    ++counts_.instancedDraws;
    counts_.instancedRects += count;
}

inline bool CanvasRenderer::flush() {
    if (!pendingTarget_ || pending_.empty()) return !failed_;
    if (failed_ || !restoreCompositor()) return false;
    const ProfileScope profile(*this,profileTotals_.flush);
    auto target = surfaces_.find(pendingTarget_);
    if (target == surfaces_.end()) { failed_ = true; return false; }
    auto& destination = target->second;
    // Only one target has pending work. Its former front becomes the scratch
    // for the next batch while every other canvas keeps its own pixels.
    auto& back = destination.sharedBack ? fullHdScratch_ : destination.back;
    const int width = pendingTarget_->width, height = pendingTarget_->height;
    setCompositorRasterState();
    attach(GL_READ_FRAMEBUFFER,read_,destination.front);
    attach(GL_DRAW_FRAMEBUFFER,draw_,back);
    glReadBuffer(GL_COLOR_ATTACHMENT0);
    glDrawBuffer(GL_COLOR_ATTACHMENT0);
    if (glCheckFramebufferStatus(GL_READ_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE ||
            glCheckFramebufferStatus(GL_DRAW_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
        failed_ = true; return false;
    }
    const Area extent{0,0,width,height};
    const bool replacesExtent=pending_.size()==1&&pending_[0].area==extent;
    std::size_t changedPixels=0;
    if (pending_.size()<=patchBatchLimit)
        for (const auto& operation:pending_) changedPixels+=operation.area.pixels();
    const bool copyPatches=changedPixels>0&&changedPixels<=extent.pixels()/4;
    if (!replacesExtent&&!copyPatches) blitCompositorArea(extent);
    glViewport(0,0,width,height);
    glUseProgram(program_);
    glBindVertexArray(vao_);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D,destination.front);
    glBindSampler(0,0);
    glActiveTexture(GL_TEXTURE1);
    glBindSampler(1,0);
    glUniform1i(backdrop_,0);
    glUniform1i(image_,1);
    glUniform1i(colorFilterCount_,0);
    glEnable(GL_SCISSOR_TEST);
    const ColorFilter* activeFilter=nullptr;
    for (std::size_t i = 0; i < pending_.size(); ++i) {
        const auto& operation = pending_[i];
        if (instancedRect(operation)) {
            // The queue has already ruled out overlapping destination pixels.
            std::size_t end = i+1;
            for (; end < pending_.size(); ++end) {
                const auto& next = pending_[end];
                if (!instancedRect(next) || next.paint.alpha != operation.paint.alpha ||
                        next.paint.preserveTransparent != operation.paint.preserveTransparent) break;
            }
            if (end-i >= 2) {
                drawRectInstances(i,end-i,width,height);
                i = end-1;
                continue;
            }
        }
        if (operation.colorFilter.get()!=activeFilter) {
            activeFilter=operation.colorFilter.get();
            ColorFilterRows rows;
            std::size_t stages=0;
            if (activeFilter && !activeFilter->packGpu(rows,stages,false)) { failed_=true; break; }
            if (stages) glUniform4fv(colorFilterRows_,GLsizei(stages*4),rows.data());
            glUniform1i(colorFilterCount_,GLint(stages));
        }
        GLuint image = operation.shape == Shape::SampledImage ? sampledImage_ : 0;
        if (operation.sprite) image=spriteTexture_;
        else if (operation.source) {
            const auto source = surfaces_.find(operation.source);
            if (source == surfaces_.end()) { failed_ = true; break; }
            image = source->second.front;
        }
        glBindTexture(GL_TEXTURE_2D,image);
        glScissor(operation.area.x,operation.area.y,operation.area.w,operation.area.h);
        const auto primary = operation.paint.color, post = operation.post.color;
        glUniform4f(paint_,primary.r,primary.g,primary.b,primary.a);
        glUniform4f(post_,post.r,post.g,post.b,post.a);
        if (operation.shape != Shape::None) {
            glUniform4fv(shapeGeometry_,1,operation.shapeGeometry.data());
            if (operation.shape != Shape::ViewportEllipse && operation.shape != Shape::CssOuterShadow)
                glUniform3fv(shapeExtra_,1,operation.shapeExtra.data());
        }
        const bool affineImage=operation.shape==Shape::AffineNearestImage||operation.shape==Shape::AffineBilinearImage;
        const bool radial=operation.shape==Shape::CanvasRadial||operation.shape==Shape::CanvasNestedRadial;
        if (affineImage || operation.shape == Shape::CanvasPattern ||
                ((operation.shape == Shape::CanvasConic || operation.shape == Shape::CanvasLinear ||
                    radial) &&
                    operation.shapeExtra[2] != 0) ||
                operation.shape == Shape::CssTiledRadial || operation.shape == Shape::CssInsetEllipse ||
                operation.shape == Shape::BilinearImage)
            glUniform4fv(effectGeometry_,1,operation.effectGeometry.data());
        if (affineImage || operation.shape == Shape::CanvasConic || radial ||
                operation.shape == Shape::CssTiledRadial || operation.shape == Shape::CssInsetEllipse ||
                operation.shape == Shape::CssOuterShadow || operation.shape == Shape::RotatedMask)
            glUniform2fv(effectExtra_,1,operation.effectExtra.data());
        if (operation.shape == Shape::CanvasNestedRadial)
            glUniform2fv(radialSlope_,1,operation.radialSlope.data());
        if (operation.effectRowCount) {
            glUniform1i(effectRowCount_,operation.effectRowCount);
            glUniform4fv(effectRows_,operation.effectRowCount,operation.effectRows.data());
        }
        if (radial || operation.shape == Shape::CanvasConic ||
                operation.shape == Shape::CanvasLinear)
            glUniform1fv(gradientOffsets_,operation.effectRowCount,operation.gradientOffsets.data());
        glUniform4i(modes_,int(operation.paint.mode),int(operation.post.mode),int(operation.shape),operation.conicPremultiplied);
        glUniform2f(alphas_,float(std::clamp(operation.paint.alpha,0.,1.)),
            float(std::clamp(operation.post.alpha,0.,1.)));
        glUniform2i(offset_,operation.offsetX,operation.offsetY);
        glUniform1i(sourced_,image != 0);
        glUniform2i(preserveTransparent_,operation.paint.preserveTransparent,operation.post.preserveTransparent);
        glDrawArrays(GL_TRIANGLES,0,3);
    }
    glDisable(GL_SCISSOR_TEST);
    // The shader samples the original front for the whole batch, including
    // self-draws. Sparse operations overwrite their entire disjoint areas
    // in scratch, so only those areas need to be copied back to the front.
    if (copyPatches&&!failed_) {
        attach(GL_READ_FRAMEBUFFER,read_,back);
        attach(GL_DRAW_FRAMEBUFFER,draw_,destination.front);
        for (const auto& operation:pending_) blitCompositorArea(operation.area);
        ++counts_.patchBatches;
    }
    if (!okay()) return false;
    if (!copyPatches) std::swap(destination.front,back);
    destination.dirty = true;
    releaseSampledImage();
    pending_.clear();
    pendingTarget_ = nullptr;
    ++counts_.batches;
    return true;
}

inline GLuint CanvasRenderer::linkProgram(const char* vertex,const char* fragment) {
    auto compile = [](GLenum type,const char* source) {
        const GLuint shader = glCreateShader(type);
        if (!shader) return GLuint(0);
        glShaderSource(shader,1,&source,nullptr);
        glCompileShader(shader);
        GLint compiled = 0;
        glGetShaderiv(shader,GL_COMPILE_STATUS,&compiled);
        if (compiled) return shader;
        glDeleteShader(shader);
        return GLuint(0);
    };
    const GLuint vs = compile(GL_VERTEX_SHADER,vertex), fs = compile(GL_FRAGMENT_SHADER,fragment);
    GLuint program = 0;
    GLint linked = 0;
    if (vs && fs) {
        program = glCreateProgram();
        if (program) {
            glAttachShader(program,vs);
            glAttachShader(program,fs);
            glLinkProgram(program);
            glGetProgramiv(program,GL_LINK_STATUS,&linked);
        }
    }
    if (vs) glDeleteShader(vs);
    if (fs) glDeleteShader(fs);
    if (program && !linked) glDeleteProgram(program);
    return linked ? program : 0;
}

inline bool CanvasRenderer::initializeMediaColor() {
    if (mediaColorProgram_) return !failed_;
    constexpr const char* vertex = R"GLSL(#version 330 core
void main(){
    vec2 p=vec2((gl_VertexID<<1)&2,gl_VertexID&2);
    gl_Position=vec4(p*2.-1.,0,1);
}
)GLSL";
    constexpr const char* fragment = R"GLSL(#version 330 core
uniform sampler2D sourceImage;
uniform vec3 hue[3];
uniform vec2 factors;
uniform vec4 colorFilterRows[32];
uniform int stageCount;
out vec4 pixel;
void main(){
    vec4 source=texelFetch(sourceImage,ivec2(gl_FragCoord.xy),0);
    if(stageCount>=0){
        for(int stage=0;stage<stageCount;++stage){
            int row=4*stage;
            vec4 inputColor=vec4(source.rgb,1.);
            source.rgb=clamp(vec3(dot(colorFilterRows[row],inputColor),
                                  dot(colorFilterRows[row+1],inputColor),
                                  dot(colorFilterRows[row+2],inputColor)),0.,1.);
            source.a*=colorFilterRows[row+3].x;
        }
        vec4 scaled=source*255.;
        vec4 whole=floor(scaled);
        pixel=(whole+step(vec4(.5),scaled-whole))/255.;
        return;
    }
    vec3 rgb=floor(source.rgb*255.+.5);
    vec3 rotated=clamp(vec3(dot(hue[0],rgb),dot(hue[1],rgb),dot(hue[2],rgb)),0.,255.);
    vec3 grey=vec3(dot(vec3(.213,.715,.072),rotated));
    vec3 adjusted=clamp(clamp(grey+(rotated-grey)*factors.x,0.,255.)*factors.y,0.,255.);
    vec3 whole=floor(adjusted);
    pixel=vec4((whole+step(vec3(.5),adjusted-whole))/255.,source.a);
}
)GLSL";
    mediaColorProgram_ = linkProgram(vertex,fragment);
    if (!mediaColorProgram_) { failed_ = true; return false; }
    mediaColorSource_ = glGetUniformLocation(mediaColorProgram_,"sourceImage");
    mediaColorHue_ = glGetUniformLocation(mediaColorProgram_,"hue[0]");
    mediaColorFactors_ = glGetUniformLocation(mediaColorProgram_,"factors");
    mediaColorRows_ = glGetUniformLocation(mediaColorProgram_,"colorFilterRows[0]");
    mediaColorStageCount_ = glGetUniformLocation(mediaColorProgram_,"stageCount");
    return okay();
}

inline bool CanvasRenderer::initialize() {
    if (program_) return !failed_;
    if (!restoreCompositor()) return false;
    glGetIntegerv(GL_MAX_TEXTURE_SIZE,&maxTextureSize_);
    constexpr const char* vertex = R"GLSL(#version 330 core
layout(location=0) in vec4 rectArea;
layout(location=1) in vec4 rectColor;
uniform bool usingRectInstances;
uniform vec2 rectViewport;
flat out vec4 instancePaint;
void main(){
    if(usingRectInstances){
        vec2 corner=vec2(gl_VertexID&1,gl_VertexID>>1);
        vec2 p=(rectArea.xy+corner*rectArea.zw)/rectViewport;
        gl_Position=vec4(p*2.-1.,0,1);
    }else{
        vec2 p=vec2((gl_VertexID<<1)&2,gl_VertexID&2);
        gl_Position=vec4(p*2.-1.,0,1);
    }
    instancePaint=rectColor;
}
)GLSL";
    constexpr const char* fragment = R"GLSL(#version 330 core
uniform bool usingRectInstances;
flat in vec4 instancePaint;
uniform sampler2D backdropImage,sourceImage;
uniform bool sourced;
uniform bvec2 preserveTransparent;
uniform ivec2 sourceOffset;
uniform ivec4 modes;
uniform vec4 paint,postPaint,shapeGeometry;
uniform vec3 shapeExtra;
uniform vec2 globalAlpha;
uniform vec4 effectGeometry,effectRows[32];
uniform float gradientOffsets[32];
uniform vec2 effectExtra,radialSlope;
uniform int effectRowCount;
uniform vec4 colorFilterRows[32];
uniform int colorFilterCount;
out vec4 pixel;

vec4 filteredCanvasColor(vec4 color){
    vec4 s=color/255.;
    for(int stage=0;stage<colorFilterCount;++stage){
        int row=4*stage;
        vec4 inputColor=vec4(s.rgb,1.);
        s.rgb=clamp(vec3(dot(colorFilterRows[row],inputColor),
                         dot(colorFilterRows[row+1],inputColor),
                         dot(colorFilterRows[row+2],inputColor)),0.,1.);
        s.a*=colorFilterRows[row+3].x;
    }
    return floor(s*255.+.5);
}

vec3 cssColor(vec3 s,vec3 d){
    const vec3 weights=vec3(.3,.59,.11);
    float lum=dot(d,weights);
    vec3 shifted=s+(lum-dot(s,weights));
    float low=min(shifted.r,min(shifted.g,shifted.b));
    float high=max(shifted.r,max(shifted.g,shifted.b));
    if(low<0.)shifted=lum+(shifted-lum)*lum/(lum-low);
    if(high>255.)shifted=lum+(shifted-lum)*(255.-lum)/(high-lum);
    return shifted;
}
vec4 composite(vec4 d,vec4 s,int mode,float opacity){
    if(mode==9)return vec4(0.);
    float sa=s.a/255.*opacity,da=d.a/255.;
    vec4 result;
    if(da==1.&&opacity==1.&&mode==1){
        // Opaque source-over reduces to interpolation of integer byte values.
        // A denominator of 255 cannot land exactly on a half-byte.
        return floor((s*s.a+d*(255.-s.a)+127.)/255.)*vec4(1.,1.,1.,0.)+vec4(0.,0.,0.,255.);
    }
    if(mode==6||mode==7||(mode==10&&sa>0.&&da>0.)){
        if(mode!=10&&sa==1.&&da==1.){
            vec3 product=mode==6?s.rgb*d.rgb:s.rgb*255.+d.rgb*255.-s.rgb*d.rgb;
            return vec4(floor((product+127.)/255.),255.);
        }
        float a=sa+da*(1.-sa);
        vec3 b=mode==10?cssColor(s.rgb,d.rgb):mode==6?s.rgb*d.rgb/255.:s.rgb+d.rgb-s.rgb*d.rgb/255.;
        vec3 p=s.rgb*sa*(1.-da)+d.rgb*da*(1.-sa)+b*sa*da;
        result=vec4(a>0.?p/a:vec3(0.),a*255.);
    }else{
        float fs=1.,fd=1.-sa;
        if(mode==2)fd=0.;
        if(mode==3)fd=1.;
        if(mode==4){fs=0.;fd=sa;}
        if(mode==5)fs=0.;
        if(mode==8){fs=da;fd=0.;}
        if(mode==11)fs=da;
        float a=min(1.,sa*fs+da*fd);
        result=vec4(a>0.?(s.rgb*sa*fs+d.rgb*da*fd)/a:vec3(0.),a*255.);
    }
    return floor(clamp(result,0.,255.)+.5);
}
vec3 tiledRadial(vec2 point){
    vec2 tile=effectGeometry.zw;
    vec2 distance=(fract((point-effectGeometry.xy)/tile)-.5)*tile/effectExtra;
    float t=min(length(distance),1.);
    vec4 left=effectRows[0];
    if(t<left.x)return left.yzw;
    for(int i=1;i<effectRowCount;++i){
        vec4 right=effectRows[i];
        if(t<right.x)return floor(left.yzw+(right.yzw-left.yzw)*((t-left.x)/(right.x-left.x))+.5);
        left=right;
    }
    return left.yzw;
}
vec4 canvasGradient(float t,bool straight){
    vec4 left=effectRows[0];
    if(t<gradientOffsets[0])return left;
    for(int i=1;i<effectRowCount;++i){
        vec4 right=effectRows[i];
        if(t<gradientOffsets[i]){
            float f=(t-gradientOffsets[i-1])/(gradientOffsets[i]-gradientOffsets[i-1]);
            if(straight)return floor(mix(left,right,f)+.5);
            float alpha=left.a*(1.-f)+right.a*f;
            if(alpha<=0.)return vec4(0.);
            vec3 rgb=(left.rgb*left.a*(1.-f)+right.rgb*right.a*f)/alpha;
            return floor(vec4(rgb,alpha)+.5);
        }
        left=right;
    }
    return left;
}
float canvasConic(vec2 point){
    vec2 delta=(point-shapeGeometry.xy+effectExtra)*shapeExtra.xy,direction=shapeGeometry.zw;
    if(all(equal(delta,vec2(0.))))return 0.;
    float along=dot(delta,direction);
    float across=dot(delta,vec2(-direction.y,direction.x));
    if(across==0.)return along<0.?.5:0.;
    float t=along==0.?sign(across)*.25:atan(across,along)/6.2831853071795864769;
    // Adding one preserves the endpoint for a negative angle rounded up to zero.
    return across<0.?t+1.:t;
}
bool inOuterShadow(vec2 point){
    vec2 direction=effectExtra;
    vec2 local=vec2(dot(point,direction),dot(point,vec2(-direction.y,direction.x)));
    vec2 clip=local/shapeGeometry.zw;
    if(dot(clip,clip)<=1.)return false;
    for(int i=0;i<effectRowCount;++i){
        vec4 shadow=effectRows[i];
        vec2 uv=(local-shadow.xy)/shadow.zw;
        if(dot(uv,uv)<=1.)return true;
    }
    return false;
}
float maskTexel(ivec2 at,ivec2 size){
    if(any(lessThan(at,ivec2(0)))||any(greaterThanEqual(at,size)))return 0.;
    return texelFetch(sourceImage,at,0).a*255.;
}
float rotatedMaskAlpha(vec2 point){
    vec2 delta=point-shapeGeometry.xy,direction=effectExtra;
    vec2 sampleAt=shapeGeometry.zw+shapeExtra.xy*vec2(dot(delta,direction),dot(delta,vec2(-direction.y,direction.x)));
    ivec2 size=textureSize(sourceImage,0);
    if(shapeExtra.z>0.){
        if(any(lessThan(sampleAt,vec2(0.)))||any(greaterThanEqual(sampleAt,vec2(size))))return 0.;
        sampleAt=clamp(sampleAt,vec2(.5),vec2(size)-.5);
    }
    sampleAt-=.5;
    ivec2 at=ivec2(floor(sampleAt));
    vec2 weight=fract(sampleAt);
    return mix(mix(maskTexel(at,size),maskTexel(at+ivec2(1,0),size),weight.x),
        mix(maskTexel(at+ivec2(0,1),size),maskTexel(at+ivec2(1,1),size),weight.x),weight.y);
}
vec4 sourcePremultiplied(ivec2 at,ivec2 last){
    vec4 texel=floor(texelFetch(sourceImage,clamp(at,ivec2(0),last),0)*255.+.5);
    texel.rgb*=texel.a/255.;
    return vec4(texel.rgb,texel.a/255.);
}
vec4 bilinearAt(vec2 at){
    ivec2 base=ivec2(floor(at))+sourceOffset,last=textureSize(sourceImage,0)-1;
    vec2 weight=fract(at);
    vec4 upper=mix(sourcePremultiplied(base,last),sourcePremultiplied(base+ivec2(1,0),last),weight.x);
    vec4 lower=mix(sourcePremultiplied(base+ivec2(0,1),last),sourcePremultiplied(base+ivec2(1,1),last),weight.x);
    vec4 value=mix(upper,lower,weight.y);
    return floor(vec4(value.a>0.?value.rgb/value.a:vec3(0.),value.a*255.)+.5);
}
vec4 sourceBilinear(vec2 point){
    return bilinearAt((effectGeometry.xy-.5)+(point-shapeGeometry.xy)*effectGeometry.zw/shapeGeometry.zw);
}
int patternWrap(int value,int period){
    int residue=abs(value)%period;
    return value<0&&residue!=0?period-residue:residue;
}
vec4 canvasPattern(ivec2 p){
    // Each unit is 1/512 of a backing texel. p is the integer pixel index.
    ivec2 size=textureSize(sourceImage,0),period=size*512;
    ivec4 map=ivec4(shapeGeometry);
    ivec2 q=(2*p+1)*map.xy+map.zw;
    if(q.x<0||q.x>=period.x){
        if(shapeExtra.x==0.)return vec4(0.);
        q.x=patternWrap(q.x,period.x);
    }
    if(q.y<0||q.y>=period.y){
        if(shapeExtra.y==0.)return vec4(0.);
        q.y=patternWrap(q.y,period.y);
    }
    if(shapeExtra.z==0.)return floor(texelFetch(sourceImage,q/512,0)*255.+.5);
    vec2 at=vec2(q)/512.-.5;
    ivec2 base=ivec2(floor(at));
    vec2 weight=fract(at);
    ivec2 first=ivec2(base.x<0?size.x-1:base.x,base.y<0?size.y-1:base.y);
    ivec2 next=ivec2(base.x+1==size.x?0:base.x+1,base.y+1==size.y?0:base.y+1);
    vec4 top=mix(sourcePremultiplied(first,size-1),sourcePremultiplied(ivec2(next.x,first.y),size-1),weight.x);
    vec4 bottom=mix(sourcePremultiplied(ivec2(first.x,next.y),size-1),sourcePremultiplied(next,size-1),weight.x);
    vec4 value=mix(top,bottom,weight.y);
    return floor(vec4(value.a>0.?value.rgb/value.a:vec3(0.),value.a*255.)+.5);
}
void main(){
    ivec2 p=ivec2(gl_FragCoord.xy);
    vec4 d=floor(texelFetch(backdropImage,p,0)*255.+.5);
    vec4 s=usingRectInstances?instancePaint:paint;
    if(modes.z==14){
        ivec4 area=ivec4(effectGeometry);
        s=vec4(0.);
        if(all(greaterThanEqual(p,area.xy))&&all(lessThan(p,area.zw)))s=canvasPattern(p);
    }else if(modes.z==13){
        ivec2 at=p+sourceOffset;
        bool outside=any(lessThan(at,ivec2(0)))||any(greaterThanEqual(at,textureSize(sourceImage,0)));
        s=outside?vec4(0.):floor(texelFetch(sourceImage,at,0)*255.+.5);
        if((outside||(s.a==0.&&s.r==1.))&&modes.x!=2&&modes.x!=4&&modes.x!=8){
            pixel=d/255.;
            return;
        }
    }else if(modes.z==11||modes.z==12){
        vec2 delta=gl_FragCoord.xy-effectExtra;
        vec2 local=vec2(dot(effectRows[0].xy,delta),dot(effectRows[0].zw,delta));
        bool inside=shapeExtra.x>0.||(all(greaterThanEqual(local,shapeGeometry.xy))&&
                    all(lessThan(local,shapeGeometry.xy+shapeGeometry.zw)));
        s=vec4(0.);
        if(inside){
            vec2 uv=effectGeometry.xy+(local-shapeGeometry.xy)*effectGeometry.zw/shapeGeometry.zw;
            if(all(greaterThanEqual(uv,vec2(0.)))&&all(lessThan(uv,shapeExtra.yz)))
                s=modes.z==12?bilinearAt(uv-.5):floor(texelFetch(sourceImage,ivec2(uv)+sourceOffset,0)*255.+.5);
        }else if(modes.x!=2&&modes.x!=4&&modes.x!=8){
            // Outside the rectangle, ordinary operators keep all destination bytes.
            pixel=d/255.;
            return;
        }
    }else if(sourced&&modes.z!=7){
        ivec2 texel=p+sourceOffset;
        if(modes.z==8){
            // Sample the destination pixel center without floating-point ties.
            ivec4 dst=ivec4(shapeGeometry);
            texel=sourceOffset+(2*(p-dst.xy)+1)*ivec2(shapeExtra.xy)/(2*dst.zw);
        }
        s=modes.z==9?sourceBilinear(gl_FragCoord.xy):floor(texelFetch(sourceImage,texel,0)*255.+.5);
    }
    if(modes.z==1){
        vec2 uv=gl_FragCoord.xy/vec2(textureSize(backdropImage,0));
        float radius=length(uv-.5)*1.4142135623730950488;
        float ramp=clamp((radius-shapeGeometry.x)/(shapeGeometry.y-shapeGeometry.x),0.,1.);
        s.a=floor((shapeGeometry.z+(shapeGeometry.w-shapeGeometry.z)*ramp)*255.+.5);
    }else if(modes.z==2||modes.z==4||modes.z==5){
        bool ring=shapeExtra.z>0. && all(greaterThan(shapeExtra.xy,vec2(0.)));
        int covered=0,shaded=0;
        for(int i=0;i<4;++i){
            vec2 offset=vec2(i&1,i>>1)*.5-.25;
            vec2 point=(gl_FragCoord.xy-shapeGeometry.xy)+offset;
            vec2 outer=point/shapeGeometry.zw;
            if(dot(outer,outer)>1.)continue;
            if(ring){
                vec2 inner=point/shapeExtra.xy;
                if(dot(inner,inner)<1.)continue;
            }
            ++covered;
            if(modes.z==5){
                vec2 hole=((gl_FragCoord.xy-effectGeometry.xy)+offset)/effectGeometry.zw;
                if(dot(hole,hole)>=1.)++shaded;
            }
        }
        if(covered>0&&modes.z==4)s.rgb=tiledRadial(gl_FragCoord.xy);
        if(shaded>0)s.rgb=floor(s.rgb*(1.-effectExtra.x*float(shaded)/float(covered))+.5);
        s.a=floor(s.a*float(covered)*.25+.5);
    }else if(modes.z==6){
        int covered=0;
        for(int i=0;i<4;++i){
            vec2 offset=vec2(i&1,i>>1)*.5-.25;
            if(inOuterShadow(gl_FragCoord.xy-shapeGeometry.xy+offset))++covered;
        }
        s.a=floor(s.a*float(covered)*.25+.5);
    }else if(modes.z==7){
        s.a=floor(rotatedMaskAlpha(gl_FragCoord.xy)*s.a/255.+.5);
    }else if(modes.z==3){
        vec2 size=shapeGeometry.xy;
        vec2 point=gl_FragCoord.xy*vec2(2.,1.)/size-vec2(1.);
        float radius=min(sqrt(dot(point,point)*.5),1.);
        s=vec4(floor(s.rgb+(shapeExtra-s.rgb)*radius+.5),255.);
    }else if(modes.z==10||modes.z==15||modes.z==16||modes.z==17){
        bool inside=true;
        if(shapeExtra.z!=0.){
            ivec4 area=ivec4(effectGeometry);
            inside=all(greaterThanEqual(p,area.xy))&&all(lessThan(p,area.zw));
        }
        s=vec4(0.);
        if(inside){
            bool conic=modes.z==15;
            float t;
            if(modes.z==10||modes.z==17){
                vec2 delta=(gl_FragCoord.xy-shapeGeometry.xy+effectExtra)*shapeExtra.xy;
                // Limit the length calculation to avoid overflow under small scales.
                float outer=max(shapeGeometry.z,shapeGeometry.z+shapeGeometry.w);
                float distance;
                if(modes.z==17){
                    // The apex is the center at radius zero. Solve for the nonnegative radius.
                    delta=clamp(delta,vec2(-2.*outer),vec2(2.*outer));
                    float along=dot(delta,radialSlope);
                    float a=1.-dot(radialSlope,radialSlope);
                    distance=(sqrt(along*along+a*dot(delta,delta))-along)/a;
                }else{
                    distance=length(min(abs(delta),vec2(2.*outer)));
                }
                t=clamp((distance-shapeGeometry.z)/shapeGeometry.w,0.,1.);
            }else{
                t=conic?canvasConic(gl_FragCoord.xy):
                    clamp(shapeExtra.x+dot(gl_FragCoord.xy-shapeGeometry.xy,shapeGeometry.zw),0.,1.);
            }
            s=canvasGradient(t,conic&&modes.w==0);
        }
    }
    if(!usingRectInstances&&s.a!=0.&&colorFilterCount>0)s=filteredCanvasColor(s);
    vec4 result=preserveTransparent.x&&s.a==0.?d:composite(d,s,modes.x,globalAlpha.x);
    if(modes.y!=0&&!(preserveTransparent.y&&postPaint.a==0.))
        result=composite(result,postPaint,modes.y,globalAlpha.y);
    pixel=result/255.;
}
)GLSL";
    program_ = linkProgram(vertex,fragment);
    if (!program_) { failed_ = true; return false; }
    glGenVertexArrays(1,&vao_);
    glGenVertexArrays(1,&rectVao_);
    glGenBuffers(1,&rectBuffer_);
    glBindVertexArray(rectVao_);
    glBindBuffer(GL_ARRAY_BUFFER,rectBuffer_);
    glVertexAttribPointer(0,4,GL_FLOAT,GL_FALSE,sizeof(RectInstance),nullptr);
    glVertexAttribPointer(1,4,GL_FLOAT,GL_FALSE,sizeof(RectInstance),
        reinterpret_cast<const void*>(offsetof(RectInstance,color)));
    glEnableVertexAttribArray(0);
    glEnableVertexAttribArray(1);
    glVertexAttribDivisor(0,1);
    glVertexAttribDivisor(1,1);
    glBindBuffer(GL_ARRAY_BUFFER,0);
    glGenFramebuffers(1,&draw_);
    glGenFramebuffers(1,&read_);
    backdrop_ = glGetUniformLocation(program_,"backdropImage");
    image_ = glGetUniformLocation(program_,"sourceImage");
    preserveTransparent_ = glGetUniformLocation(program_,"preserveTransparent");
    sourced_ = glGetUniformLocation(program_,"sourced");
    offset_ = glGetUniformLocation(program_,"sourceOffset");
    paint_ = glGetUniformLocation(program_,"paint");
    post_ = glGetUniformLocation(program_,"postPaint");
    modes_ = glGetUniformLocation(program_,"modes");
    alphas_ = glGetUniformLocation(program_,"globalAlpha");
    shapeGeometry_ = glGetUniformLocation(program_,"shapeGeometry");
    shapeExtra_ = glGetUniformLocation(program_,"shapeExtra");
    effectGeometry_ = glGetUniformLocation(program_,"effectGeometry");
    effectExtra_ = glGetUniformLocation(program_,"effectExtra");
    radialSlope_ = glGetUniformLocation(program_,"radialSlope");
    effectRows_ = glGetUniformLocation(program_,"effectRows[0]");
    effectRowCount_ = glGetUniformLocation(program_,"effectRowCount");
    gradientOffsets_ = glGetUniformLocation(program_,"gradientOffsets[0]");
    colorFilterRows_ = glGetUniformLocation(program_,"colorFilterRows[0]");
    colorFilterCount_ = glGetUniformLocation(program_,"colorFilterCount");
    rectViewport_ = glGetUniformLocation(program_,"rectViewport");
    usingRectInstances_ = glGetUniformLocation(program_,"usingRectInstances");
    if (!vao_ || !rectVao_ || !rectBuffer_ || !draw_ || !read_ || rectViewport_<0 || usingRectInstances_<0 ||
            backdrop_<0 || image_<0 || sourced_<0 || offset_<0 || preserveTransparent_<0 ||
            paint_<0 || post_<0 || modes_<0 || alphas_<0 || shapeGeometry_<0 || shapeExtra_<0 ||
            effectGeometry_<0 || effectExtra_<0 || effectRows_<0 || effectRowCount_<0 ||
            gradientOffsets_<0 || radialSlope_<0 || colorFilterRows_<0 || colorFilterCount_<0) failed_ = true;
    return okay();
}

} // namespace liveshell_web
