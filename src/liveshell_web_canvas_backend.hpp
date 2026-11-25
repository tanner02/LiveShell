// Optional raster backend for the standalone Canvas host. GPL-3.0.
#pragma once
#include "liveshell_canvas.hpp"
#include "liveshell_runtime_budget.hpp"
#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-parameter"
#pragma GCC diagnostic ignored "-Wpedantic"
#endif
#if defined(__clang__)
#pragma clang diagnostic ignored "-Wc++20-designator"
#elif defined(__GNUC__)
#pragma GCC diagnostic ignored "-Wc++20-extensions"
#endif
extern "C" {
#include "quickjs.h"
}
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif
#include <cstring>
#include <string_view>

namespace liveshell_web {

struct WebGLDrawWarmup {
    liveshell_budget::RuntimeBudget& budget;
    double& remainingMs;
};

struct MediaColorFilter {
    std::array<float,9> hue;
    float saturation;
    float brightness;
    const liveshell_canvas_color_filter::Filter* ordered = nullptr; // Borrowed for the filter call.
};

class CanvasBackend {
public:
    using Canvas = liveshell_canvas::Canvas;
    using Paint = liveshell_canvas::Paint;
    using Rect = std::array<double,4>;
    using ImageDraw = liveshell_canvas::ImageRect;
    struct MaskDraw {
        Rect area;
        std::array<double,4> pivots; // Destination x/y and source x/y.
        std::array<double,2> rotation; // Cosine and sine.
        liveshell_canvas::Color color;
        double opacity;
        std::array<double,2> sampleScale{1,1};
        bool clipToSource = false;
    };
    enum class Result { Drawn, UseCpu, Failed };

    virtual ~CanvasBackend() = default;

    // Calls are ordered on the Engine's owning thread. Drawn means the
    // backend now owns the latest pixels. UseCpu leaves the surface intact.
    virtual Result fill(Canvas& target,const Rect& rect,const Paint& paint,bool clear) = 0;
    virtual Result draw(Canvas& target,const Canvas& source,const ImageDraw& rects,bool smoothing) = 0;
    // Filter source texels at their native size before placement samples them.
    virtual Result filterMediaColor(Canvas&,const Canvas&,const MediaColorFilter&) { return Result::UseCpu; }
    // Fit in local pixels and blur the entire padded destination.
    virtual Result filterMediaBlur(Canvas&,const Canvas&,const ImageDraw&,double) { return Result::UseCpu; }
    virtual Result drawRotatedMask(Canvas&,const Canvas&,const MaskDraw&) { return Result::UseCpu; }
    virtual bool canBlurSolidPath(const Canvas&,double) const { return false; }
    virtual Result blurSolidPath(Canvas&,const std::vector<liveshell_canvas::ClipSpan>&,
        liveshell_canvas::Color,double) { return Result::UseCpu; }
    virtual bool supportsRectangularClips() const { return false; }
    virtual bool supportsWebGL2() const { return false; }
    virtual void beginWebCommands() noexcept {}
    virtual bool endWebCommands() noexcept { return true; }
    virtual JSValue webGLCall(JSContext*,Canvas&,std::string_view,int,JSValueConst*,
        const Canvas* = nullptr,WebGLDrawWarmup* = nullptr) { return JS_FALSE; }
    virtual void webGLResized(const Canvas&) noexcept {}
    virtual void webGLRelease(const Canvas&) noexcept {}

    // Update the CPU mirror before a pixel read or unaccelerated operation.
    // No-op for surfaces whose CPU pixels are already current.
    virtual bool sync(Canvas& canvas) = 0;
    // The caller clips to the canvas and supplies enough RGBA rows at stride.
    virtual bool readPixels(Canvas& canvas,int x,int y,int width,int height,
                            std::uint8_t* destination,std::size_t stride) {
        if (!sync(canvas)) return false;
        copyPixels(canvas,x,y,width,height,destination,stride);
        return true;
    }
    static void copyPixels(const Canvas& canvas,int x,int y,int width,int height,
                           std::uint8_t* destination,std::size_t stride) {
        const auto* source=canvas.pixels.data()+(std::size_t(y)*canvas.width+x)*4;
        const auto sourceStride=std::size_t(canvas.width)*4;
        const auto rowBytes=std::size_t(width)*4;
        for (int row=0;row<height;++row)
            std::memcpy(destination+row*stride,source+row*sourceStride,rowBytes);
    }
    // Discard a surface when its pixels are replaced or its handle is freed.
    virtual void forget(const Canvas& canvas) noexcept = 0;

    class CommandBatch {
    public:
        explicit CommandBatch(CanvasBackend* backend) noexcept: backend_(backend) {
            if(backend_)backend_->beginWebCommands();
        }
        ~CommandBatch(){finish();}
        CommandBatch(const CommandBatch&)=delete;
        CommandBatch& operator=(const CommandBatch&)=delete;
        bool finish() noexcept {
            auto* backend=backend_;
            backend_=nullptr;
            return !backend||backend->endWebCommands();
        }
    private:
        CanvasBackend* backend_;
    };
};

} // namespace liveshell_web
