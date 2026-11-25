// GPU/CPU parity for the optional persistent Canvas backend. GPL-3.0.
#include "../tools/gpu/web_canvas_renderer.hpp"
#include "../tools/gpu/selected_scene_renderer.hpp"
#include "../src/liveshell_canvas_path.hpp"
#include "../src/liveshell_content.hpp"
#include "../src/liveshell_css_shadow_mask.hpp"

#include <array>
#include <cassert>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <set>
#include <sys/time.h>
#include <vector>

namespace {
using liveshell_canvas::Blend;
using liveshell_canvas::Canvas;
using liveshell_canvas::Paint;
using liveshell_canvas::Color;
using liveshell_web::CanvasRenderer;
using liveshell_web::CanvasBackend;

void check_shared_sprite_atlas(CanvasRenderer& gpu) {
    using Result = CanvasBackend::Result;
    constexpr int spriteCount = 123, size = 24, pitch = 26, width = 320, height = 320;
    Canvas actual(width,height), expected(width,height);
    const Paint background(Color{19,43,97,255});
    assert(gpu.fill(actual,{0,0,width,height},background,false)==Result::Drawn);
    expected.fillRect(0,0,width,height,background);
    assert(gpu.sync(actual));

    std::vector<Canvas> sprites;
    sprites.reserve(spriteCount);
    for (int i=0;i<spriteCount;++i) sprites.emplace_back(size,size);
    const auto draw = [&](const Canvas& sprite,const CanvasBackend::ImageDraw& rect,bool smoothing=true) {
        expected.drawImage(sprite,rect[0],rect[1],rect[2],rect[3],rect[4],rect[5],rect[6],rect[7],smoothing);
        assert(gpu.draw(actual,sprite,rect,smoothing)==Result::Drawn);
    };
    const auto drawBurst = [&](int generation) {
        for (int i=0;i<spriteCount;++i) {
            auto& sprite = sprites[i];
            sprite.fillRect(0,0,size,size,Paint(Color{std::uint8_t(30+i),std::uint8_t(40+generation),203,255}));
            sprite.clearRect(1,1,3,3);
            sprite.fillRect(5,16,3,7,Paint(Color{220,std::uint8_t(i),30,255}));
            const int x = i%12*pitch-2, y = i/12*pitch-1;
            draw(sprite,{0,0,size,size,double(x),double(y),size,size});
        }
    };

    const auto cold = gpu.counts();
    drawBurst(0);
    assert(gpu.counts().textures==cold.textures+1);
    assert(gpu.counts().uploads==cold.uploads+spriteCount);
    assert(gpu.counts().spriteUploads==cold.spriteUploads+spriteCount);

    // The last sprite is still queued when its CPU snapshot is forgotten.
    auto& changed = sprites.back();
    gpu.forget(changed);
    changed.fillRect(0,0,size,size,Paint(Color{4,210,84,255}));
    draw(changed,{0,0,size,size,0,294,size,size});
    assert(gpu.counts().textures==cold.textures+1);
    assert(gpu.counts().spriteUploads==cold.spriteUploads+spriteCount+1);
    assert(gpu.sync(actual)&&actual.pixels==expected.pixels);

    for (const auto& sprite:sprites) gpu.forget(sprite);
    const auto warm = gpu.counts();
    drawBurst(1);
    assert(gpu.sync(actual)&&actual.pixels==expected.pixels);
    assert(gpu.counts().textures==warm.textures);
    assert(gpu.counts().uploads==warm.uploads+spriteCount);
    assert(gpu.counts().spriteUploads==warm.spriteUploads+spriteCount);
    draw(sprites.front(),{2,2,5,5,48,295,5,5},false);
    assert(gpu.counts().uploads==warm.uploads+spriteCount);

    Canvas scaled(size,size);
    scaled.fillRect(0,0,size,size,Paint(Color{37,207,85,255}));
    draw(scaled,{0,0,size,size,78,290,30,30},false);
    draw(scaled,{0,0,size,size,111,294,size,size});
    assert(gpu.counts().textures==warm.textures+1);
    assert(gpu.counts().uploads==warm.uploads+spriteCount+1);
    assert(gpu.counts().spriteUploads==warm.spriteUploads+spriteCount);
    assert(gpu.sync(actual)&&actual.pixels==expected.pixels);
    gpu.forget(scaled);
    for (const auto& sprite:sprites) gpu.forget(sprite);
    gpu.forget(actual);
    std::puts("Shared Canvas sprite atlas clipping, snapshots and slot reuse passed");
}

void check_shared_full_hd_scratch(CanvasRenderer& gpu) {
    using Result=CanvasBackend::Result;
    constexpr int width=1920,height=1080;
    Canvas first(width,height),second(width,height),output(width,height);
    const CanvasBackend::Rect extent{0,0,width,height},patch{12,34,2,3};
    const Color red{230,12,24,255},green{20,215,32,255},blue{27,41,215,255},black{1,1,1,255};
    const auto before=gpu.counts();
    assert(gpu.fill(first,extent,Paint(red),false)==Result::Drawn);
    assert(gpu.fill(second,extent,Paint(green),false)==Result::Drawn);
    assert(gpu.fill(output,extent,Paint(black),false)==Result::Drawn);
    assert(gpu.draw(output,first,{0,0,2,3,12,34,2,3},false)==Result::Drawn);
    assert(gpu.fill(first,patch,Paint(blue),false)==Result::Drawn);
    assert(gpu.draw(output,second,{0,0,2,3,99,88,2,3},false)==Result::Drawn);
    assert(gpu.sync(first)&&gpu.sync(second)&&gpu.sync(output));
    const auto check=[](const Canvas& canvas,int x,int y,Color expected) {
        const std::array<std::uint8_t,4> rgba{expected.r,expected.g,expected.b,expected.a};
        const auto at=(std::size_t(y)*canvas.width+x)*4;
        assert(std::equal(rgba.begin(),rgba.end(),canvas.pixels.begin()+at));
    };
    check(first,12,34,blue);check(first,width-1,height-1,red);
    check(second,12,34,green);check(second,width-1,height-1,green);
    check(output,12,34,red);check(output,99,88,green);check(output,width-1,height-1,black);
    assert(gpu.counts().textures-before.textures==4);
    assert(first.resize(320,180));
    gpu.forget(first);
    gpu.forget(second);
    gpu.forget(output);
    const auto cleared=gpu.counts().textures;
    assert(gpu.fill(output,extent,Paint(blue),false)==Result::Drawn&&gpu.sync(output));
    check(output,12,34,blue);
    assert(gpu.counts().textures-cleared==2);
    gpu.forget(output);
    std::puts("Three Full HD fronts and shared scratch passed");
}

void check_wide_bitmap(CanvasRenderer& gpu) {
    using Result = CanvasBackend::Result;
    Canvas source(0,0), target(80,64), reference(80,64);
    assert(!source.resize(4000,160));
    assert(source.resize(4000,160,Canvas::Extent::Web));
    const Paint color(Color{30,100,230,255});
    assert(gpu.fill(source,{3960,120,40,40},color,false)==Result::Drawn);
    assert(gpu.draw(target,source,{3960,120,40,40,3,5,40,40},false)==Result::Drawn);
    reference.fillRect(3,5,40,40,color);
    assert(gpu.sync(target)&&target.pixels==reference.pixels);
    gpu.forget(target);
    gpu.forget(source);
}

void check_sparse_compositor_patches(CanvasRenderer& gpu) {
    using Result = CanvasBackend::Result;
    constexpr int width = 1920, height = 1080;
    Canvas actual(width,height), expected(width,height);
    const Paint background(Color{64,128,192,255}), mask(Color{255,0,255,255});
    const auto before = gpu.counts();
    expected.fillRect(0,0,width,height,background);
    assert(gpu.fill(actual,{0,0,width,height},background,false) == Result::Drawn);
    assert(gpu.sync(actual));
    assert(gpu.counts().compositorBlitPixels == before.compositorBlitPixels);
    assert(gpu.counts().patchBatches == before.patchBatches);

    actual.state.blend = expected.state.blend = Blend::Multiply;
    expected.fillRect(12,34,2,3,mask);
    expected.fillRect(width-4,height-2,4,2,mask);
    assert(gpu.fill(actual,{12,34,2,3},mask,false) == Result::Drawn);
    assert(gpu.fill(actual,{width-4,height-2,4,2},mask,false) == Result::Drawn);

    // The source spans the prior patch and the background, and overlaps the destination.
    actual.state.blend = expected.state.blend = Blend::SourceOver;
    expected.drawImage(expected,12,34,3,3,13,34,3,3,false);
    assert(gpu.draw(actual,actual,{12,34,3,3,13,34,3,3},false) == Result::Drawn);
    assert(gpu.counts().patchBatches == before.patchBatches+1);
    assert(gpu.counts().compositorBlitPixels == before.compositorBlitPixels+2*3+4*2);
    assert(gpu.sync(actual) && actual.pixels == expected.pixels);
    assert(gpu.counts().patchBatches == before.patchBatches+2);
    assert(gpu.counts().compositorBlitPixels == before.compositorBlitPixels+2*3+4*2+3*3);
    gpu.forget(actual);
    std::puts("Full HD sparse blend patches and overlapping self-sampling passed");
}

void check_region_readback(CanvasRenderer& gpu) {
    using Result = CanvasBackend::Result;
    Canvas source(96,64), target(96,64), reference(96,64);
    const Paint red(Color{255,0,0,255}), green(Color{0,255,0,255});
    assert(gpu.fill(source,{7,11,3,1},red,false)==Result::Drawn);
    assert(gpu.fill(source,{7,12,3,1},green,false)==Result::Drawn);
    reference.fillRect(7,11,3,1,red);
    reference.fillRect(7,12,3,1,green);

    std::array<std::uint8_t,40> region;
    region.fill(231);
    const auto before = gpu.counts();
    assert(gpu.readPixels(source,7,11,3,2,region.data()+4,20));
    const std::array<std::uint8_t,40> expected{
        231,231,231,231, 255,0,0,255, 255,0,0,255, 255,0,0,255, 231,231,231,231,
        231,231,231,231, 0,255,0,255, 0,255,0,255, 0,255,0,255, 231,231,231,231};
    assert(region == expected);
    assert(source.pixels[(11*source.width+7)*4] == 0);
    assert(gpu.counts().reads == before.reads+1 && gpu.counts().readBytes == before.readBytes+24);

    assert(gpu.fill(source,{40,30,4,4},green,false)==Result::Drawn);
    reference.fillRect(40,30,4,4,green);
    assert(gpu.draw(target,source,{0,0,96,64,0,0,96,64},false)==Result::Drawn);
    assert(gpu.sync(target) && target.pixels == reference.pixels);
    std::vector<std::uint8_t> full(source.pixels.size());
    assert(gpu.readPixels(source,0,0,96,64,full.data(),96*4));
    assert(full == reference.pixels && source.pixels == reference.pixels);
    assert(gpu.counts().reads == before.reads+3);
    assert(gpu.counts().readBytes == before.readBytes+24+2*full.size());
    assert(gpu.readPixels(source,7,11,3,2,region.data()+4,20) && region == expected);
    assert(gpu.counts().reads == before.reads+3);

    gpu.forget(target);
    gpu.forget(source);
}

void check_full_canvas_clear(CanvasRenderer& gpu) {
    using Result = CanvasBackend::Result;
    constexpr int width = 80, height = 64;
    const CanvasBackend::Rect extent{0,0,width,height};
    const CanvasBackend::ImageDraw image{0,0,width,height,0,0,width,height};
    const Paint red(Color{211,23,49,255});
    const std::vector<std::uint8_t> transparent(std::size_t(width)*height*4);
    Canvas source(width,height), beforeClear(width,height), afterClear(width,height), reference(width,height);

    source.fillRect(0,0,width,height,red);
    const auto cold = gpu.counts();
    assert(gpu.fill(source,{width+2,height+3,-width-4,-height-6},Paint{},true) == Result::Drawn);
    assert(gpu.sync(source) && source.pixels == transparent);
    assert(gpu.pending_operations() == 0 && gpu.counts().batches == cold.batches &&
           gpu.counts().reads == cold.reads && gpu.counts().uploads == cold.uploads &&
           gpu.counts().textures == cold.textures);

    source.fillRect(0,0,width,height,Paint(Color{22,99,175,255}));
    reference.fillRect(0,0,width,height,red);
    assert(gpu.fill(source,extent,red,false) == Result::Drawn);
    assert(gpu.draw(beforeClear,source,image,false) == Result::Drawn);
    assert(gpu.fill(source,extent,Paint{},true) == Result::Drawn);
    assert(gpu.pending_operations() == 1);
    const auto queued = gpu.counts();
    assert(gpu.sync(source) && source.pixels == transparent);
    assert(gpu.pending_operations() == 0 && gpu.counts().batches == queued.batches &&
           gpu.counts().reads == queued.reads && gpu.counts().readBytes == queued.readBytes);
    assert(gpu.sync(beforeClear) && beforeClear.pixels == reference.pixels);
    assert(gpu.draw(afterClear,source,image,false) == Result::Drawn);
    assert(gpu.sync(afterClear) && afterClear.pixels == transparent);

    gpu.forget(afterClear);
    gpu.forget(beforeClear);
    gpu.forget(source);
}

void check_rectangles(CanvasRenderer& gpu) {
    Canvas expected(80,64), actual(80,64), tile(12,12);
    for (std::size_t i=0;i<tile.pixels.size();i+=4) {
        tile.pixels[i] = std::uint8_t(i*11+57);
        tile.pixels[i+1] = std::uint8_t(i*7+81);
        tile.pixels[i+2] = std::uint8_t(i*3+17);
        tile.pixels[i+3] = std::uint8_t(i*19+200);
    }
    using Result = CanvasBackend::Result;
    const Paint opaque(Color{0,4,15,255}), fade(Color{0,0,0,26}), tint(Color{48,201,95,255});
    for (unsigned frame=0;frame<19;++frame) {
        const auto base = frame == 0 ? opaque : fade;
        expected.state.blend = actual.state.blend = Blend::SourceOver;
        expected.fillRect(0,0,80,64,base);
        assert(gpu.fill(actual,{0,0,80,64},base,false) == Result::Drawn);
        for (double x : {0.,12.,24.,77.,-5.,12.}) {
            const double y = (frame % 5)*11;
            expected.state.blend = actual.state.blend = Blend::SourceOver;
            expected.drawImage(tile,0,0,12,12,x,y,12,12,true);
            assert(gpu.draw(actual,tile,{0,0,12,12,x,y,12,12},true) == Result::Drawn);
            expected.state.blend = actual.state.blend = Blend::Multiply;
            expected.fillRect(x,y,12,12,tint);
            assert(gpu.fill(actual,{x,y,12,12},tint,false) == Result::Drawn);
        }
        assert(gpu.sync(actual));
        assert(actual.pixels == expected.pixels);
    }
    expected.state.blend = actual.state.blend = Blend::SourceOver;
    for (const CanvasBackend::ImageDraw rect : {
            CanvasBackend::ImageDraw{0,0,12,12,-6,3,37,29},
            CanvasBackend::ImageDraw{2,1,8,9,64,50,31,19},
            CanvasBackend::ImageDraw{0,0,12,12,5,20,6,5}}) {
        expected.drawImage(tile,rect[0],rect[1],rect[2],rect[3],rect[4],rect[5],rect[6],rect[7]);
        assert(gpu.draw(actual,tile,rect,false) == Result::Drawn);
    }
    expected.drawImage(expected,2,3,17,12,22,14,39,41);
    assert(gpu.draw(actual,actual,{2,3,17,12,22,14,39,41},false) == Result::Drawn);
    assert(gpu.sync(actual) && expected.pixels == actual.pixels);
    expected.drawImage(tile,0,0,10,11,3,4,20,22);
    assert(gpu.draw(actual,tile,{10,11,-12,-12,23,26,-24,-24},false) == Result::Drawn);
    // Source mutations and self-copy see the earlier state once.
    expected.drawImage(tile,0,0,12,12,2,2,12,12);
    assert(gpu.draw(actual,tile,{0,0,12,12,2,2,12,12},false) == Result::Drawn);
    gpu.forget(tile);
    tile.pixels.assign(tile.pixels.size(),255);
    expected.drawImage(tile,0,0,12,12,14,2,12,12);
    assert(gpu.draw(actual,tile,{0,0,12,12,14,2,12,12},false) == Result::Drawn);
    expected.drawImage(expected,0,0,26,22,10,10,26,22,true);
    assert(gpu.draw(actual,actual,{0,0,26,22,10,10,26,22},true) == Result::Drawn);
    assert(gpu.sync(actual) && expected.pixels == actual.pixels);
    expected.clearRect(3.5,5.5,18,9);
    assert(gpu.fill(actual,{3.5,5.5,18,9},Paint{},true) == Result::Drawn);
    assert(gpu.sync(actual) && expected.pixels == actual.pixels);
    expected.drawImage(tile,0,0,12,12,0.25,0,7,9,true);
    assert(gpu.draw(actual,tile,{0,0,12,12,7.25,9,-7,-9},true) == Result::Drawn);
    expected.state.blend = actual.state.blend = Blend::SourceOver;
    expected.fillRect(0,0,80,64,fade);
    assert(gpu.fill(actual,{0,0,80,64},fade,false) == Result::Drawn);
    const auto before = gpu.counts();
    const auto queued = gpu.pending_operations();
    // A Matrix drop can remain below the viewport long enough to exceed
    // the GPU coordinate bound. It must not flush or replace the target.
    for (double y : {8193.,-9000.,1e9}) {
        expected.drawImage(tile,0,0,12,12,0,y,12,12,true);
        assert(gpu.draw(actual,tile,{0,0,12,12,0,y,12,12},true) == Result::Drawn);
    }
    assert(gpu.pending_operations() == queued && gpu.counts().batches == before.batches &&
           gpu.counts().reads == before.reads && gpu.counts().uploads == before.uploads);
    assert(gpu.sync(actual) && expected.pixels == actual.pixels);
    for (const auto blend : {Blend::Copy,Blend::SourceIn,Blend::DestinationIn}) {
        actual.state.blend = blend;
        assert(gpu.draw(actual,tile,{0,0,12,12,0,8193,12,12},false) == Result::UseCpu);
    }
    gpu.forget(actual);
    gpu.forget(tile);
}

void check_smoothed_images(CanvasRenderer& gpu) {
    using Result = CanvasBackend::Result;
    Canvas source(8,6), expected(80,64), actual(80,64);
    for (int y=0;y<source.height;++y) {
        for (int x=0;x<source.width;++x) {
            const auto at = (y*source.width+x)*4;
            source.pixels[at] = 220-x*23;
            source.pixels[at+1] = 24+y*37;
            source.pixels[at+2] = 15+x*17+y*13;
            source.pixels[at+3] = (x+2*y)%4 == 2 ? 0 : 93+x*16+y*9;
        }
    }
    const Paint backdrop(Color{22,63,105,157});
    expected.fillRect(20,0,20,32,backdrop);
    assert(gpu.fill(actual,{20,0,20,32},backdrop,false) == Result::Drawn);
    const auto before = gpu.counts();
    for (const CanvasBackend::ImageDraw rect : {
            CanvasBackend::ImageDraw{0,0,8,6,2,3,16,12},
            CanvasBackend::ImageDraw{0.5,1.5,7,4,22,4,14,16},
            CanvasBackend::ImageDraw{0.5,0.5,6,4,28,23,3,2},
            CanvasBackend::ImageDraw{0.5,0.5,6,4,44,23,6,4}}) {
        expected.drawImage(source,rect[0],rect[1],rect[2],rect[3],rect[4],rect[5],rect[6],rect[7],true);
        assert(gpu.draw(actual,source,rect,true) == Result::Drawn);
    }
    expected.drawImage(source,0,1,8,5,57,4,16,10,true);
    assert(gpu.draw(actual,source,{-1,1,10,6,55,4,20,12},true) == Result::Drawn);
    assert(gpu.counts().reads == before.reads);
    assert(gpu.sync(actual) && gpu.counts().reads == before.reads+1);
    for (std::size_t pos=0;pos<actual.pixels.size();++pos) {
        assert(std::abs(int(actual.pixels[pos])-int(expected.pixels[pos])) <= 1);
    }
    // At the enlarged source corners, all four taps clamp to the border texels.
    for (const auto& corner : {std::array<int,4>{2,3,0,0},{17,14,7,5}}) {
        const auto output = actual.pixels.begin()+(corner[1]*actual.width+corner[0])*4;
        const auto input = source.pixels.begin()+(corner[3]*source.width+corner[2])*4;
        assert(std::equal(input,input+4,output));
    }
    gpu.forget(actual);
    gpu.forget(source);
}

void check_media_color_filter(CanvasRenderer& gpu) {
    using Result = CanvasBackend::Result;
    Canvas source(4,2), filtered(4,2), expectedSource(4,2), expected(64,64), actual(64,64);
    source.pixels = {255,0,127,255, 0,255,16,127, 200,103,17,0, 12,44,221,16,
                     251,17,10,192, 0,12,249,255, 15,220,72,240, 255,255,255,255};
    const liveshell_web::MediaColorFilter filter{{-1,1,0, 0,0,1, 1,0,0},2.f,1.3f};
    for (std::size_t i=0;i<source.pixels.size();i+=4) {
        const auto* p=source.pixels.data()+i;
        const std::array<float,3> rotated{std::max(0.f,float(p[1])-p[0]),float(p[2]),float(p[0])};
        const float grey=.213f*rotated[0]+.715f*rotated[1]+.072f*rotated[2];
        for (std::size_t channel=0;channel<3;++channel)
            expectedSource.pixels[i+channel]=liveshell_canvas::byte(
                std::clamp(grey+(rotated[channel]-grey)*filter.saturation,0.f,255.f)*filter.brightness);
        expectedSource.pixels[i+3]=p[3];
    }

    const auto before=gpu.counts();
    assert(gpu.filterMediaColor(filtered,source,filter)==Result::Drawn);
    expected.drawImage(expectedSource,0,0,4,2,0,0,11,7,true);
    assert(gpu.draw(actual,filtered,{0,0,4,2,0,0,11,7},true)==Result::Drawn);
    assert(gpu.sync(actual));
    for (std::size_t i=0;i<actual.pixels.size();++i)
        assert(std::abs(int(actual.pixels[i])-int(expected.pixels[i]))<=1);
    const auto first=gpu.counts();
    assert(first.mediaColorPasses==before.mediaColorPasses+1&&first.reads==before.reads+1);
    assert(gpu.filterMediaColor(filtered,source,filter)==Result::Drawn);
    const auto repeated=gpu.counts();
    assert(repeated.mediaColorPasses==first.mediaColorPasses+1);
    assert(repeated.textures==first.textures&&repeated.uploads==first.uploads&&repeated.reads==first.reads);
    assert(gpu.sync(filtered));
    for (std::size_t i=0;i<filtered.pixels.size();++i)
        assert(std::abs(int(filtered.pixels[i])-int(expectedSource.pixels[i]))<=1);

    using liveshell_canvas_color_filter::Filter;
    using liveshell_canvas_color_filter::Kind;
    Filter forward, reverse, expensive;
    assert(forward.append(Kind::Brightness,2)&&forward.append(Kind::Brightness,.5)&&forward.append(Kind::Opacity,.5));
    assert(reverse.append(Kind::Brightness,.5)&&reverse.append(Kind::Brightness,2)&&reverse.append(Kind::Opacity,.5));
    assert(expensive.append(Kind::Contrast,1000000));
    Canvas forwardOutput(64,64), reverseOutput(64,64);
    const CanvasBackend::ImageDraw geometry{0,0,4,2,0,0,11,7};
    assert(gpu.filterMediaColor(filtered,source,{{},1,1,&forward})==Result::Drawn);
    assert(gpu.draw(forwardOutput,filtered,geometry,true)==Result::Drawn);
    // The second pass must not overwrite the source of the queued first draw.
    assert(gpu.filterMediaColor(filtered,source,{{},1,1,&reverse})==Result::Drawn);
    const auto preFallback=gpu.counts();
    assert(gpu.filterMediaColor(filtered,source,{{},1,1,&expensive})==Result::UseCpu);
    assert(gpu.counts().mediaColorPasses==preFallback.mediaColorPasses);
    assert(gpu.draw(reverseOutput,filtered,geometry,true)==Result::Drawn);
    assert(gpu.sync(forwardOutput)&&gpu.sync(reverseOutput));
    const auto verifyOrder=[&](const Filter& chain,const Canvas& result) {
        Canvas expectedPixels(64,64);
        for (std::size_t i=0;i<source.pixels.size();i+=4) {
            const auto* p=source.pixels.data()+i;
            const auto rgba=chain.apply({p[0],p[1],p[2],p[3]});
            std::copy(rgba.begin(),rgba.end(),expectedSource.pixels.data()+i);
        }
        expectedPixels.drawImage(expectedSource,0,0,4,2,0,0,11,7,true);
        for (std::size_t i=0;i<result.pixels.size();++i)
            assert(std::abs(int(result.pixels[i])-int(expectedPixels.pixels[i]))<=1);
    };
    verifyOrder(forward,forwardOutput);
    verifyOrder(reverse,reverseOutput);
    assert(forwardOutput.pixels[0]==128&&reverseOutput.pixels[0]==255);
    assert(forwardOutput.pixels[3]==128&&reverseOutput.pixels[3]==128);
    gpu.forget(forwardOutput);gpu.forget(reverseOutput);
    gpu.forget(actual);gpu.forget(filtered);gpu.forget(source);
}

void check_media_blur(CanvasRenderer& gpu) {
    using Result = CanvasBackend::Result;
    using liveshell_canvas_color_filter::Filter;
    using liveshell_canvas_color_filter::Kind;
    constexpr int width=80,height=64;
    const CanvasBackend::ImageDraw fit{0,0,4,2,19.25,17.75,35.5,23.25};
    Canvas source(64,64),referenceSource(64,64),actual(width,height);
    const std::array<std::uint8_t,16> top{255,0,127,255, 0,255,16,127, 200,103,17,0, 12,44,221,16};
    const std::array<std::uint8_t,16> bottom{251,17,10,192, 0,12,249,255, 15,220,72,240, 255,255,255,255};
    std::copy(top.begin(),top.end(),source.pixels.begin());
    std::copy(bottom.begin(),bottom.end(),source.pixels.begin()+source.width*4);
    referenceSource.pixels = source.pixels;

    for (const double sigma : {1.25,3.25}) {
        if (sigma>=2.) {
            const Paint patch(Color{14,99,213,255});
            referenceSource.fillRect(0,0,1,1,patch);
            assert(gpu.fill(source,{0,0,1,1},patch,false)==Result::Drawn);
        }
        Canvas expected(width,height);
        auto filter=std::make_shared<Filter>();
        assert(filter->append(Kind::Blur,sigma));
        expected.state.colorFilter=filter;
        expected.drawImage(referenceSource,fit[0],fit[1],fit[2],fit[3],fit[4],fit[5],fit[6],fit[7],true);

        const auto before=gpu.counts();
        assert(gpu.filterMediaBlur(actual,source,fit,sigma)==Result::Drawn);
        assert(gpu.counts().mediaBlurPasses==before.mediaBlurPasses+1);
        assert(gpu.counts().reads==before.reads);
        const auto filtered=gpu.counts();
        assert(gpu.filterMediaBlur(actual,source,fit,128.)==Result::UseCpu);
        assert(gpu.counts().mediaBlurPasses==filtered.mediaBlurPasses && gpu.counts().reads==filtered.reads);
        assert(gpu.sync(actual));
        assert(actual.pixels[3]==0 && actual.pixels.back()==0);
        assert(actual.pixels[(20*width+18)*4+3]>0);
        for (std::size_t at=0;at<actual.pixels.size();at+=4) {
            const int alpha=actual.pixels[at+3],expectedAlpha=expected.pixels[at+3];
            if (std::abs(alpha-expectedAlpha)>1)
                std::fprintf(stderr,"Media blur sigma=%g at (%zu,%zu): alpha %d, expected %d\n",
                             sigma,at/4%width,at/4/width,alpha,expectedAlpha);
            assert(std::abs(alpha-expectedAlpha)<=1);
            for (int channel=0;channel<3;++channel) {
                const int premultiplied=actual.pixels[at+channel]*alpha;
                const int expectedPremultiplied=expected.pixels[at+channel]*expectedAlpha;
                if (std::abs(premultiplied-expectedPremultiplied)>2*255)
                    std::fprintf(stderr,"Media blur sigma=%g at (%zu,%zu): premultiplied channel %d is %d, expected %d (scaled by 255)\n",
                                 sigma,at/4%width,at/4/width,channel,premultiplied,expectedPremultiplied);
                assert(std::abs(premultiplied-expectedPremultiplied)<=2*255);
            }
        }
    }
    gpu.forget(actual);
    gpu.forget(source);
    std::puts("Fitted Canvas media blur parity passed");
}

void check_color_filters(CanvasRenderer& gpu) {
    using Result = CanvasBackend::Result;
    using liveshell_canvas_color_filter::Filter;
    using liveshell_canvas_color_filter::Kind;
    Canvas expected(80,64), actual(80,64), source(8,6);
    for (int y=0;y<source.height;++y) {
        for (int x=0;x<source.width;++x) {
            const auto at = (y*source.width+x)*4;
            source.pixels[at] = 220-x*23;
            source.pixels[at+1] = 24+y*37;
            source.pixels[at+2] = 15+x*17+y*13;
            source.pixels[at+3] = (x+2*y)%4 == 2 ? 0 : 93+x*16+y*9;
        }
    }
    const CanvasBackend::Rect backdropBounds{25,0,52,43};
    const Paint backdrop(Color{72,136,213,201});
    expected.fillRect(backdropBounds[0],backdropBounds[1],backdropBounds[2],backdropBounds[3],backdrop);
    assert(gpu.fill(actual,backdropBounds,backdrop,false) == Result::Drawn);
    auto gradient = Paint::linear(5.25,0,70.5,0);
    assert(gradient.addColorStop(0,{223,25,102,240}));
    assert(gradient.addColorStop(.56,{25,214,80,121}));
    assert(gradient.addColorStop(1,{21,75,230,71}));

    const auto draw = [&](const CanvasBackend::ImageDraw& rect, bool smoothing) {
        expected.drawImage(source,rect[0],rect[1],rect[2],rect[3],rect[4],rect[5],rect[6],rect[7],smoothing);
        assert(gpu.draw(actual,source,rect,smoothing) == Result::Drawn);
    };
    const auto fill = [&](const CanvasBackend::Rect& rect) {
        expected.fillRect(rect[0],rect[1],rect[2],rect[3],gradient);
        assert(gpu.fill(actual,rect,gradient,false) == Result::Drawn);
    };
    auto filter = std::make_shared<Filter>();
    assert(filter->append(Kind::Brightness,.72));
    assert(filter->append(Kind::Invert,.79));
    assert(filter->append(Kind::Opacity,.66));
    assert(filter->append(Kind::Grayscale,.38));
    actual.state.colorFilter = expected.state.colorFilter = filter;
    actual.state.globalAlpha = expected.state.globalAlpha = .83;
    const auto before = gpu.counts();
    draw({0,0,8,6,2,3,16,12},false);

    // Exercise filtering after interpolation and before multiplication with the backdrop.
    actual.state.blend = expected.state.blend = Blend::Multiply;
    draw({0,0,8,6,28,4,16,12},true);
    actual.state.blend = expected.state.blend = Blend::SourceOver;
    fill({4,20,68,16});
    Paint pattern;
    pattern.kind = Paint::Kind::Pattern;
    pattern.tile.backing = &source;
    pattern.tile.pixels = source.pixels.data();
    pattern.tile.width = source.width;
    pattern.tile.height = source.height;
    pattern.tile.repeat = {true,true};
    pattern.coordinates = {1./source.width,0,0,1./source.height,0,0};
    assert(expected.fillPatternRect(20,3,6,14,pattern));
    assert(gpu.fill(actual,{20,3,6,14},pattern,false) == Result::Drawn);

    // Subsequent draws of both kinds share the shader but have no filter.
    actual.state.colorFilter = expected.state.colorFilter = nullptr;
    actual.state.globalAlpha = expected.state.globalAlpha = 1;
    draw({0,0,8,6,2,43,16,12},false);
    fill({25,43,47,16});
    assert(gpu.counts().operations == before.operations+6);
    assert(gpu.counts().reads == before.reads);
    assert(gpu.sync(actual) && gpu.counts().reads == before.reads+1);
    for (std::size_t i=0;i<actual.pixels.size();++i) {
        assert(std::abs(int(actual.pixels[i])-int(expected.pixels[i])) <= 1);
    }

    const auto after = gpu.counts();
    auto amplified = std::make_shared<Filter>();
    assert(amplified->append(Kind::Saturate,4));
    actual.state.colorFilter = amplified;
    assert(gpu.fill(actual,{4,20,68,16},gradient,false) == Result::UseCpu);
    assert(gpu.counts().operations == after.operations && gpu.counts().reads == after.reads);
    gpu.forget(actual);
    gpu.forget(source);
}

void check_oversized_source_crops(CanvasRenderer& gpu) {
    using namespace liveshell_canvas;
    using Result = CanvasBackend::Result;
    Canvas source(0,0), expected(80,64), actual(80,64);
    assert(source.resize(4096,2049,Canvas::Extent::Web));
    const auto paintCrop = [&](int left,int top,int seed) {
        for (int y=0;y<12;++y) {
            for (int x=0;x<14;++x) {
                const auto at = (std::size_t(top+y)*source.width+left+x)*4;
                source.pixels[at] = 15+x*16;
                source.pixels[at+1] = 18+y*19;
                source.pixels[at+2] = seed+x*3+y*5;
                source.pixels[at+3] = (x+2*y)%5 == 2 ? 0 : 100+x*6+y*4;
            }
        }
    };
    paintCrop(3970,2010,20);
    paintCrop(90,160,90);

    const std::vector<PathSubpath> clip{{{{9,10},{72,10},{72,55},{9,55}},true}};
    for (Canvas* canvas : {&expected,&actual}) {
        assert(clipPath(*canvas,clip,PathFillRule::Nonzero,{}));
        canvas->translate(9.37,7.23);
        canvas->rotate(.18);
        canvas->scale(1.13,.91);
    }
    const auto image = [&](const CanvasBackend::ImageDraw& rect) {
        expected.drawImage(source,rect[0],rect[1],rect[2],rect[3],rect[4],rect[5],rect[6],rect[7],true);
        assert(gpu.draw(actual,source,rect,true) == Result::Drawn);
    };
    const auto initial = gpu.counts();
    const CanvasBackend::ImageDraw first{3971.25,2011.25,11,9,-3,0,24,18};
    image(first);
    const auto cold = gpu.counts();
    constexpr std::size_t cropBytes = 16*14*4;
    assert(cold.croppedUploadBytes == initial.croppedUploadBytes+cropBytes);
    image(first);
    assert(gpu.counts().uploads == cold.uploads);
    const CanvasBackend::ImageDraw second{91.25,161.25,11,9,26,0,24,18};
    image(second);
    assert(gpu.counts().uploads == cold.uploads+1);

    // The already queued draw must keep the old crop through CPU mutation.
    gpu.forget(source);
    paintCrop(90,160,150);
    image({91.25,161.25,11,9,26,28,24,18});
    assert(gpu.counts().uploads == cold.uploads+2);
    assert(gpu.counts().croppedUploadBytes == cold.croppedUploadBytes+2*cropBytes);
    assert(gpu.sync(actual));
    for (std::size_t pos=0;pos<actual.pixels.size();++pos) {
        assert(std::abs(int(actual.pixels[pos])-int(expected.pixels[pos])) <= 1);
    }
    gpu.forget(actual);
    gpu.forget(source);

    Canvas fastExpected(80,64), fastActual(80,64);
    paintCrop(4082,2037,115);
    const auto fastImage = [&](const CanvasBackend::ImageDraw& rect,bool smoothing) {
        fastExpected.drawImage(source,rect[0],rect[1],rect[2],rect[3],rect[4],rect[5],rect[6],rect[7],smoothing);
        assert(gpu.draw(fastActual,source,rect,smoothing) == Result::Drawn);
    };
    fastImage({4082,2037,14,12,0,0,14,12},false);
    const auto fastCold = gpu.counts();
    fastImage({4082,2037,14,12,16,0,28,24},false);
    fastImage({4082,2037,14,12,46,0,28,24},true);
    assert(gpu.counts().uploads == fastCold.uploads);
    assert(gpu.sync(fastActual));
    for (std::size_t pos=0;pos<fastActual.pixels.size();++pos) {
        const auto x = (pos/4)%fastActual.width;
        assert(std::abs(int(fastActual.pixels[pos])-int(fastExpected.pixels[pos])) <= (x < 46 ? 0 : 1));
    }
    gpu.forget(fastActual);
    gpu.forget(source);
}

void check_oversized_source_sampling(CanvasRenderer& gpu) {
    using Result = CanvasBackend::Result;
    Canvas source(0,0), expected(80,64), actual(80,64);
    assert(source.resize(4096,2049,Canvas::Extent::Web));
    for (int y=0;y<source.height;++y) {
        for (int x=0;x<source.width;++x) {
            const auto at = (std::size_t(y)*source.width+x)*4;
            source.pixels[at] = std::uint8_t(x*13+y*7);
            source.pixels[at+1] = std::uint8_t(x*5+y*19);
            source.pixels[at+2] = std::uint8_t(x*23+y*11);
            source.pixels[at+3] = (x+y)%7 == 0 ? 0 : 160;
        }
    }
    const std::array<std::uint8_t,4> hidden{13,47,127,0};
    for (std::size_t at=0;at<actual.pixels.size();at+=4) {
        std::copy(hidden.begin(),hidden.end(),actual.pixels.begin()+at);
    }
    expected.pixels = actual.pixels;
    const auto before = gpu.counts();
    const auto image = [&](double x,double y,double w,double h,bool smoothing) {
        expected.drawImage(source,0,0,4096,2049,x,y,w,h,smoothing);
        assert(gpu.draw(actual,source,{0,0,4096,2049,x,y,w,h},smoothing) == Result::Drawn);
    };
    image(1,37,16,12,false);
    for (auto* canvas : {&expected,&actual}) {
        canvas->translate(21.25,10.125);
        canvas->rotate(.37);
        canvas->state.globalAlpha = .73;
    }
    image(0,0,24,17,true);

    // Both queued patches must preserve the source pixels sampled before mutation.
    gpu.forget(source);
    std::fill(source.pixels.begin(),source.pixels.end(),255);
    image(30,0,16,12,true);
    const auto after = gpu.counts();
    assert(after.reads == before.reads && after.croppedUploadBytes == before.croppedUploadBytes);
    assert(after.sampledUploadBytes > before.sampledUploadBytes);
    assert(after.sampledUploadBytes-before.sampledUploadBytes <= 3*32*32*4);
    assert(gpu.sync(actual) && gpu.counts().reads == before.reads+1);
    for (std::size_t at=0;at<actual.pixels.size();++at) {
        assert(std::abs(int(actual.pixels[at])-int(expected.pixels[at])) <= 1);
    }
    // This pixel lies inside the first affine patch's bounds but outside its quad.
    assert(std::equal(hidden.begin(),hidden.end(),actual.pixels.begin()+(11*80+17)*4));
    gpu.forget(actual);

    Canvas wholeExpected(320,320), wholeActual(320,320);
    const Paint opaque(Color{30,70,130,255});
    wholeExpected.fillRect(0,0,320,320,opaque);
    assert(gpu.fill(wholeActual,{0,0,320,320},opaque,false) == Result::Drawn);
    const auto beforeFallback = gpu.counts();
    assert(gpu.draw(wholeActual,source,{0,0,4096,2049,0,0,320,320},true) == Result::UseCpu);
    assert(gpu.counts().reads == beforeFallback.reads && gpu.counts().uploads == beforeFallback.uploads &&
           gpu.counts().sampledUploadBytes == beforeFallback.sampledUploadBytes);
    for (auto* canvas : {&wholeExpected,&wholeActual}) {
        canvas->translate(21.25,10.125);
        canvas->rotate(.37);
        canvas->state.blend = Blend::Copy;
    }
    wholeExpected.drawImage(source,0,0,4096,2049,0,0,24,17,true);
    assert(gpu.draw(wholeActual,source,{0,0,4096,2049,0,0,24,17},true) == Result::Drawn);
    assert(gpu.counts().reads == beforeFallback.reads);
    assert(gpu.counts().sampledUploadBytes > beforeFallback.sampledUploadBytes);
    assert(gpu.counts().sampledUploadBytes-beforeFallback.sampledUploadBytes <= 32*32*4);
    assert(gpu.sync(wholeActual) && wholeActual.pixels == wholeExpected.pixels);
    gpu.forget(wholeActual);
    gpu.forget(source);
}

void check_blurred_paths(CanvasRenderer& gpu) {
    using Result = CanvasBackend::Result;
    using liveshell_canvas_color_filter::Filter;
    using liveshell_canvas_color_filter::Kind;
    constexpr int width=80,height=64;
    const Color tint{231,49,108,191},background{31,121,207,127};
    for(double sigma:{.25,.6,1.25,1.99,2.,3.,10.,16.,16.5}){
        Canvas expected(width,height),actual(width,height);
        expected.fillRect(2,9,18,12,Paint(background));
        assert(gpu.fill(actual,{2,9,18,12},Paint(background),false)==Result::Drawn);
        actual.state.globalAlpha=expected.state.globalAlpha=.67;
        auto filter=std::make_shared<Filter>();
        assert(filter->append(Kind::Blur,sigma));
        expected.state.colorFilter=filter;
        std::vector<liveshell_canvas::ClipSpan> coverage;
        for(int y=2;y<7;++y)coverage.push_back({y,-3,0,4});
        for(int y=11;y<17;++y){
            coverage.push_back({y,4,5,2});
            coverage.push_back({y,5,11,4});
        }
        assert(expected.paintSpatial(-3,2,11,17,[&](int x,int y){
            for(const auto& span:coverage){
                if(y==span.y&&x>=span.left&&x<span.right){
                    auto source=tint;
                    source.a=std::uint8_t((unsigned(tint.a)*span.coverage+2)/4);
                    return source;
                }
            }
            return Color{0,0,0,0};
        }));
        const auto before=gpu.counts();
        assert(gpu.blurSolidPath(actual,coverage,tint,sigma)==Result::Drawn);
        assert(gpu.counts().blurredPaths==before.blurredPaths+1);
        assert(gpu.sync(actual));
        if(sigma==1.25)assert(actual.pixels[(4*width)*4+3]>0);
        assert(actual.pixels.back()==0);
        for(std::size_t at=0;at<actual.pixels.size();at+=4){
            const auto delta=std::abs(int(actual.pixels[at+3])-expected.pixels[at+3]);
            if(delta>1)std::fprintf(stderr,"GPU blur sigma=%g at (%zu,%zu): alpha %u, expected %u\n",
                sigma,at/4%width,at/4/width,unsigned(actual.pixels[at+3]),unsigned(expected.pixels[at+3]));
            assert(delta<=1);
            for(int channel=0;channel<3;++channel){
                const int have=actual.pixels[at+channel]*actual.pixels[at+3];
                const int want=expected.pixels[at+channel]*expected.pixels[at+3];
                assert(std::abs(have-want)<=2*255);
            }
        }
        gpu.forget(actual);
    }
    std::puts("Canvas GPU path blur parity passed");
}

void check_web_blurred_paths(CanvasRenderer& gpu,const char* scratch) {
    const auto path=std::filesystem::path(scratch)/"gpu-path-blur.lsw";
    constexpr std::string_view manifest=R"JSON({"version":45,"type":"web","title":"Canvas path blur","width":320,"height":180,"assets":[],"web":{"images":[],"html":"<canvas id='c' width='320' height='180'></canvas>","scripts":[{"name":"test.js","source":"const ctx=document.getElementById('c').getContext('2d');const alpha=(x,y)=>ctx.getImageData(x,y,1,1).data[3];ctx.filter='blur(1px)';ctx.fillStyle='red';ctx.beginPath();ctx.rect(-1,12,1,1);ctx.fill();if(alpha(0,12)!==25)throw Error('offscreen halo');ctx.beginPath();ctx.rect(12,0,15,50);ctx.clip();ctx.beginPath();ctx.rect(11,16,1,1);ctx.fill();if(alpha(11,16)!==0||alpha(12,16)!==25)throw Error('post-blur clip');"}]}})JSON";
    {
        const auto size=std::uint32_t(manifest.size());
        const std::uint8_t length[4]{std::uint8_t(size),std::uint8_t(size>>8),std::uint8_t(size>>16),std::uint8_t(size>>24)};
        std::ofstream file(path,std::ios::binary);
        file.write("LSWALL01",8);
        file.write(reinterpret_cast<const char*>(length),sizeof(length));
        file.write(manifest.data(),manifest.size());
        assert(file.good());
    }
    const auto before=gpu.counts().blurredPaths;
    liveshell_content::Engine engine;
    std::string error;
    if(!engine.loadWeb(path.string(),gpu,error)){
        std::fprintf(stderr,"Web path blur fixture: %s\n",error.c_str());
        assert(false);
    }
    assert(gpu.counts().blurredPaths==before+2);
    std::puts("Web Canvas GPU path routing and post-filter clipping passed");
}

void check_extended_blur_source(CanvasRenderer& gpu) {
    using Result=CanvasBackend::Result;
    Canvas source(0,0),target(80,64);
    assert(source.resize(4000,4000,Canvas::Extent::Web));
    source.fillRect(3900,3900,1,1,Paint(Color{67,29,141,255}));
    const std::vector<liveshell_canvas::ClipSpan> spans{{2030,2024,2027,4},
        {2031,2024,2027,4},{2032,2024,2027,4}};
    const auto before=gpu.counts();
    assert(gpu.blurSolidPath(source,spans,Color{255,0,0,255},1.)==Result::Drawn);
    assert(gpu.draw(target,source,{0,0,4000,4000,0,0,80,64},false)==Result::Drawn);
    assert(gpu.blurSolidPath(source,spans,Color{0,0,255,255},1.)==Result::Drawn);
    const auto staged=gpu.counts();
    assert(staged.readBytes==before.readBytes&&staged.croppedUploadBytes==before.croppedUploadBytes&&
        staged.sampledUploadBytes==before.sampledUploadBytes);
    assert(gpu.sync(target));
    const auto pixel=(32*80+40)*4;
    assert(target.pixels[pixel]==255&&target.pixels[pixel+2]==0&&target.pixels[pixel+3]>128);
    std::array<std::uint8_t,4> updated{};
    assert(gpu.readPixels(source,2025,2031,1,1,updated.data(),4));
    assert(updated[2]>updated[0]&&updated[3]>target.pixels[pixel+3]);
    assert(gpu.counts().readBytes==staged.readBytes+target.pixels.size()+4);

    auto filter=std::make_shared<liveshell_canvas_color_filter::Filter>();
    assert(filter->append(liveshell_canvas_color_filter::Kind::Blur,16.5));
    Canvas reference(1000,1000);
    source.state.colorFilter=reference.state.colorFilter=filter;
    std::size_t remaining=8u<<20;
    source.setSpatialWorkBudget(&remaining);
    std::vector<liveshell_canvas::ClipSpan> sparse;
    for(int y=50;y<74;++y)sparse.push_back({y,50,74,4});
    sparse.push_back({890,880,881,2});
    const Color tint{199,23,241,101};
    assert(reference.paintSpatial(50,50,881,891,[&](int x,int y){
        if(x>=50&&x<74&&y>=50&&y<74)return tint;
        if(x==880&&y==890)return Color{tint.r,tint.g,tint.b,51};
        return Color{0,0,0,0};
    }));
    const auto fallbackStart=gpu.counts();
    assert(gpu.blurSolidPath(source,sparse,tint,16.5)==Result::Drawn);
    assert(gpu.counts().cpuBlurMasks==fallbackStart.cpuBlurMasks+1&&remaining<(8u<<20));
    assert(gpu.readPixels(source,61,61,1,1,updated.data(),4));
    assert(std::abs(int(updated[3])-reference.pixels[(61*1000+61)*4+3])<=1);

    remaining=0;
    assert(gpu.blurSolidPath(source,sparse,tint,16.5)==Result::UseCpu);
    const auto beforeSync=gpu.counts().readBytes;
    assert(gpu.sync(source));
    const auto syncBytes=std::size_t(2025*2031)*4;
    assert(gpu.counts().readBytes==beforeSync+syncBytes);
    assert(source.pixels[(61*4000+61)*4+3]==updated[3]);
    assert(source.pixels[(3900*4000+3900)*4]==67);
    assert(gpu.sync(source)&&gpu.counts().readBytes==beforeSync+syncBytes);
    gpu.forget(source);
    gpu.forget(target);
    std::puts("Extended Canvas GPU blur, ordered sampling and partial read passed");
}

void check_affine_images(CanvasRenderer& gpu) {
    using namespace liveshell_canvas;
    using Result = CanvasBackend::Result;
    Canvas source(11,9);
    for (int y=0;y<source.height;++y) {
        for (int x=0;x<source.width;++x) {
            const auto at = (y*source.width+x)*4;
            source.pixels[at] = 220-x*19;
            source.pixels[at+1] = 25+y*26;
            source.pixels[at+2] = 17+x*8+y*13;
            source.pixels[at+3] = (x+2*y)%5 == 2 ? 0 : 71+x*10+y*7;
        }
    }
    for (const bool smoothing : {true,false}) {
        Canvas expected(80,64), actual(80,64);
        const auto image = [&](const CanvasBackend::ImageDraw& rect,bool smooth) {
            expected.drawImage(source,rect[0],rect[1],rect[2],rect[3],rect[4],rect[5],rect[6],rect[7],smooth);
            assert(gpu.draw(actual,source,rect,smooth) == Result::Drawn);
        };
        const Paint backdrop(Color{24,66,114,157});
        expected.fillRect(0,0,43,64,backdrop);
        assert(gpu.fill(actual,{0,0,43,64},backdrop,false) == Result::Drawn);
        // Establish both textures before measuring transfers during the draws.
        image({0,0,11,9,60,52,11,9},false);
        assert(gpu.sync(actual) && actual.pixels == expected.pixels);
        const auto before = gpu.counts();
        const auto initial = expected.pixels;
        const std::vector<PathSubpath> clip{{{{9,10},{49,10},{49,46},{9,46}},true}};
        assert(clipPath(expected,clip,PathFillRule::Nonzero,{}));
        assert(clipPath(actual,clip,PathFillRule::Nonzero,{}));
        assert(actual.state.clip->rectangle);
        expected.state.blend = actual.state.blend = smoothing ? Blend::SourceAtop : Blend::SourceOver;
        expected.state.globalAlpha = actual.state.globalAlpha = .67;
        if (smoothing) {
            image({2,1,6,5,12,12,14,11},true);
            image({2.25,1.75,6,5,11.2,30.25,18.8,13.4},true);
            image({1,1,5,4,19.50000001,32.50000001,12.5,8.5},true);
        }
        const auto beforeAffine = expected.pixels;
        for (Canvas* canvas : {&expected,&actual}) {
            canvas->translate(26.37,14.23);
            canvas->rotate(.41);
            canvas->scale(1.19,.91);
        }
        expected.drawImage(source,0,1,6,5,-6,-3,24,23,smoothing);
        assert(gpu.draw(actual,source,{6,1,-8,5,18,-3,-32,23},smoothing) == Result::Drawn);
        assert(expected.pixels != beforeAffine);
        assert(gpu.counts().reads == before.reads && gpu.counts().uploads == before.uploads);
        assert(gpu.sync(actual));
        assert(gpu.counts().reads == before.reads+1 && gpu.counts().uploads == before.uploads);
        for (std::size_t pos=0;pos<actual.pixels.size();++pos) {
            const auto x = (pos/4)%actual.width, y = (pos/4)/actual.width;
            if (x<9 || x>=49 || y<10 || y>=46) assert(actual.pixels[pos] == initial[pos]);
            assert(std::abs(int(actual.pixels[pos])-int(expected.pixels[pos])) <= (smoothing ? 1 : 0));
        }
        if (!smoothing) {
            expected.state.blend = actual.state.blend = Blend::Copy;
            expected.state.globalAlpha = actual.state.globalAlpha = 1;
            const auto unchanged = expected.pixels;
            const auto beforeNoOp = gpu.counts();
            const auto pending = gpu.pending_operations();
            image({11,0,2,3,-6,-3,28,23},false);
            image({0,0,11,9,-6,-3,0,23},true);
            assert(expected.pixels == unchanged);
            assert(gpu.pending_operations() == pending);
            assert(gpu.counts().operations == beforeNoOp.operations &&
                   gpu.counts().reads == beforeNoOp.reads &&
                   gpu.counts().uploads == beforeNoOp.uploads);
            assert(gpu.sync(actual) && actual.pixels == unchanged);
            image({2,1,6,5,-6,-3,28,23},false);
            assert(gpu.sync(actual) && actual.pixels == expected.pixels);
            const auto alpha = [&](int x,int y) { return actual.pixels[(y*actual.width+x)*4+3]; };
            assert(alpha(8,10) == 157 && alpha(9,10) == 0);
        }
        gpu.forget(actual);
    }
    gpu.forget(source);
}

void check_pattern_tiles(CanvasRenderer& gpu) {
    using Result = CanvasBackend::Result;
    Canvas source(4,8);
    for (std::size_t i=0; i<source.pixels.size(); i+=4) {
        source.pixels[i] = std::uint8_t(57+i*11);
        source.pixels[i+1] = std::uint8_t(81+i*7);
        source.pixels[i+2] = std::uint8_t(17+i*3);
        source.pixels[i+3] = i%16 ? std::uint8_t(200+i*19) : 0;
    }
    Paint paint;
    paint.kind = Paint::Kind::Pattern;
    paint.tile.backing = &source;
    paint.tile.pixels = source.pixels.data();
    paint.tile.width = source.width;
    paint.tile.height = source.height;
    const Paint backdrop(Color{31,64,127,170});
    const CanvasBackend::Rect clippedFill{21.5,29.5,-22,-29};
    const CanvasBackend::Rect fullFill{0,0,80,64};
    const std::vector<liveshell_canvas::PathSubpath> clip{{{{2,1},{27,1},{27,25},{2,25}},true}};
    const auto fill = [&](Canvas& expected, Canvas& actual, const CanvasBackend::Rect& rect) {
        assert(expected.fillPatternRect(rect[0],rect[1],rect[2],rect[3],paint));
        const auto before = gpu.counts();
        assert(gpu.fill(actual,rect,paint,false)==Result::Drawn);
        assert(gpu.counts().operations==before.operations+1 && gpu.counts().reads==before.reads);
        assert(gpu.sync(actual));
        for (std::size_t i=0; i<actual.pixels.size(); ++i) {
            const auto error = std::abs(int(actual.pixels[i])-int(expected.pixels[i]));
            if (error>1) std::fprintf(stderr,
                "Canvas pattern mismatch smoothing=%d repeat=(%d,%d) blend=%d CTM=(%g,%g,%g,%g) pixel=(%zu,%zu) channel=%zu expected=%u actual=%u\n",
                int(paint.tile.smoothing),int(paint.tile.repeat[0]),int(paint.tile.repeat[1]),
                int(actual.state.blend),actual.state.transform[0],actual.state.transform[3],
                actual.state.transform[4],actual.state.transform[5],i/4%80,i/4/80,i%4,
                unsigned(expected.pixels[i]),unsigned(actual.pixels[i]));
            assert(error<=1);
        }
    };
    for (const bool smoothing : {false,true}) for (unsigned repeat=0; repeat<4; ++repeat) {
        paint.tile.repeat = {bool(repeat&1),bool(repeat&2)};
        paint.tile.smoothing = smoothing;
        // Negative U slope exercises mirrored samples and wrapping across zero.
        paint.coordinates = {-.5/4,0,0,.5/8,6./4,-.25/8};
        Canvas expected(80,64), actual(80,64);
        expected.fillRect(0,0,80,64,backdrop);
        actual.pixels = expected.pixels;
        for (Canvas* target : {&expected,&actual}) {
            assert(liveshell_canvas::clipPath(*target,clip,liveshell_canvas::PathFillRule::Nonzero,{}));
            target->state.globalAlpha = .75;
        }
        fill(expected,actual,clippedFill);
        expected.state.blend = actual.state.blend = Blend::Copy;
        // Copy covers the clip, including transparent samples outside non-repeating axes.
        fill(expected,actual,fullFill);
        gpu.forget(actual);
    }

    using Matrix = std::array<double,6>;
    const Matrix transforms[] = {{1,0,0,1,6.5,3.5}, {2,0,0,2,6.5,3.5},
                                 {-2,0,0,2,24.5,3.5}, {2,0,0,-2,6.5,25.5}};
    paint.coordinates = {1./4,0,0,1./8,-.5/4,.5/8};
    paint.tile.repeat = {true,false};
    for (const bool smoothing : {false,true}) {
        paint.tile.smoothing = smoothing;
        for (const auto& matrix : transforms) {
            for (const auto blend : {Blend::SourceOver,Blend::Copy,Blend::SourceIn,Blend::DestinationIn}) {
                Canvas expected(80,64), actual(80,64);
                expected.fillRect(0,0,80,64,backdrop);
                actual.pixels = expected.pixels;
                for (Canvas* target : {&expected,&actual}) {
                    assert(liveshell_canvas::clipPath(*target,clip,liveshell_canvas::PathFillRule::Nonzero,{}));
                    target->setTransform(matrix[0],matrix[1],matrix[2],matrix[3],matrix[4],matrix[5]);
                    target->state.globalAlpha = .75;
                    target->state.blend = blend;
                }
                // Each transformed edge crosses pixel centers. Mirroring reverses which edge is included.
                fill(expected,actual,{1,2,8,7});
                gpu.forget(actual);
            }
        }
    }
    {
        Canvas expected(80,64), actual(80,64);
        expected.fillRect(0,0,80,64,backdrop);
        actual.pixels = expected.pixels;
        for (Canvas* target : {&expected,&actual}) {
            assert(liveshell_canvas::clipPath(*target,clip,liveshell_canvas::PathFillRule::Nonzero,{}));
            target->setTransform(-2,0,0,2,24.5,3.5);
            target->state.blend = Blend::Copy;
        }
        gpu.forget(source);
        const auto before = gpu.counts();
        fill(expected,actual,{20,2,8,7});
        assert(gpu.counts().uploads==before.uploads+1); // Only the destination is uploaded.
        assert(actual.pixels[(80+2)*4+3]==0 && actual.pixels[3]==170);
        gpu.forget(actual);
    }
    Canvas target(80,64);
    paint.coordinates[1] = .125;
    assert(gpu.fill(target,fullFill,paint,false)==Result::UseCpu);
    paint.coordinates[1] = 0;
    target.transform(1,.125,0,1,1,0);
    assert(gpu.fill(target,fullFill,paint,false)==Result::UseCpu);

    target.setTransform(3,0,0,1,0,0);
    assert(gpu.fill(target,fullFill,paint,false)==Result::UseCpu);

    target.setTransform(1,0,0,1,0,0);
    paint.coordinates = {1./12,0,0,.5/8,0,0};
    assert(gpu.fill(target,fullFill,paint,false)==Result::UseCpu); // Unrepresentable smooth coordinate grid.
    paint.coordinates = {1./4,0,0,1./8,0,0};
    paint.tile.repeat = {true,true};
    paint.tile.smoothing = false;
    auto before = gpu.counts();
    assert(gpu.fill(target,fullFill,paint,false)==Result::Drawn);
    gpu.forget(source);
    assert(gpu.counts().batches==before.batches+1 && gpu.counts().reads==before.reads);
    assert(gpu.sync(target));
    assert(std::equal(source.pixels.begin()+4,source.pixels.begin()+8,target.pixels.begin()+4));
    gpu.forget(target);

    Canvas largeTile(2048,2048), largeTarget(2048,2048);
    paint.tile = {largeTile.pixels.data(),&largeTile,largeTile.width,largeTile.height,{true,true},false};
    paint.coordinates = {1./2048,0,0,1./2048,0,0};
    before = gpu.counts();
    assert(gpu.fill(largeTarget,{0,0,2048,2048},paint,false)==Result::UseCpu);
    assert(gpu.counts().uploads==before.uploads && gpu.counts().reads==before.reads);
    std::puts("Canvas pattern CPU/Mesa parity, queued source lifetime and cache fallback PASS");
}

void check_rectangular_clips(CanvasRenderer& gpu) {
    using namespace liveshell_canvas;
    using Result = CanvasBackend::Result;
    Canvas expected(80,64), actual(80,64), tile(12,12);
    for (std::size_t i=0; i<actual.pixels.size(); i+=4) {
        actual.pixels[i] = 73;
        actual.pixels[i+1] = 129;
        actual.pixels[i+3] = i%8 ? 255 : 0;
    }
    expected.pixels = actual.pixels;
    for (std::size_t i=0; i<tile.pixels.size(); i+=4) {
        tile.pixels[i+2] = 203;
        tile.pixels[i+3] = i%8 ? 255 : 0;
    }
    const auto clip = [&](double l,double t,double r,double b) {
        const std::vector<PathSubpath> path{{{{l,t},{r,t},{r,b},{l,b}},true}};
        assert(clipPath(expected,path,PathFillRule::Nonzero,{}));
        assert(clipPath(actual,path,PathFillRule::Nonzero,{}));
    };
    const auto fill = [&](double x,double y,double w,double h,const Paint& paint) {
        expected.fillRect(x,y,w,h,paint);
        assert(gpu.fill(actual,{x,y,w,h},paint,false)==Result::Drawn);
    };
    const auto image = [&](const CanvasBackend::ImageDraw& rect) {
        expected.drawImage(tile,rect[0],rect[1],rect[2],rect[3],rect[4],rect[5],rect[6],rect[7]);
        assert(gpu.draw(actual,tile,rect,false)==Result::Drawn);
    };
    const Paint opaque(Color{19,43,97,255}), transparent(Color{94,34,9,0});
    expected.save();
    actual.save();
    clip(7,13,27,40);
    expected.save();
    actual.save();
    clip(10,12,25,30);
    assert((actual.state.clip->rectangle==std::array<int,4>{10,13,15,17}));
    const auto fused = gpu.counts().fused;
    image({0,0,12,12,8,11,12,12});
    fill(8,11,12,12,transparent);
    assert(gpu.counts().fused == fused+1);
    assert(gpu.sync(actual) && actual.pixels==expected.pixels);
    image({1,2,9,9,4,9,28,19});
    expected.clearRect(0,0,80,64);
    assert(gpu.fill(actual,{0,0,80,64},Paint{},true)==Result::Drawn);
    expected.state.blend = actual.state.blend = Blend::Copy;
    assert(gpu.fill(actual,{3,22,14,9},opaque,false)==Result::UseCpu);
    assert(gpu.sync(actual) && actual.pixels==expected.pixels);
    fill(8,12,19,20,opaque);
    expected.restore();
    actual.restore();
    assert((actual.state.clip->rectangle==std::array<int,4>{7,13,20,27}));
    fill(24,10,7,24,opaque);
    expected.save();
    actual.save();
    clip(36,1,44,8);
    assert((actual.state.clip->rectangle==std::array<int,4>{}));
    const auto operations = gpu.counts().operations;
    fill(0,0,80,64,opaque);
    image({0,0,12,12,7,10,12,12});
    assert(gpu.counts().operations==operations);
    expected.restore();
    actual.restore();
    expected.restore();
    actual.restore();
    fill(38,9,7,21,opaque);
    assert(gpu.sync(actual) && actual.pixels==expected.pixels);
    clip(7.5,13,27,40);
    assert(!actual.state.clip->rectangle);
    assert(gpu.fill(actual,{0,0,80,64},opaque,false)==Result::UseCpu);
    assert(gpu.draw(actual,tile,{0,0,12,12,7,10,12,12},false)==Result::UseCpu);
    gpu.forget(actual);
    gpu.forget(tile);
}

void check_css_color(CanvasRenderer& gpu) {
    using Result = CanvasBackend::Result;
    Canvas expected(80,64),actual(80,64),source(80,64);
    uint32_t state=0x21e507b;
    const auto nextByte=[&]{
        state=state*1664525u+1013904223u;
        return static_cast<uint8_t>(state>>24);
    };
    const auto render=[&](const CanvasBackend::ImageDraw& rect,double opacity){
        for(size_t pos=0;pos<expected.pixels.size();pos+=4){
            for(size_t k=0;k<4;++k){
                expected.pixels[pos+k]=nextByte();
                source.pixels[pos+k]=nextByte();
            }
            if(pos%16==0)expected.pixels[pos+3]=0;
            if(pos%16==4)source.pixels[pos+3]=0;
            if(pos%16==8)expected.pixels[pos+3]=255;
            if(pos%16==12)source.pixels[pos+3]=255;
        }
        actual.pixels=expected.pixels;
        expected.state.blend=actual.state.blend=Blend::CssColor;
        expected.state.globalAlpha=actual.state.globalAlpha=opacity;
        expected.drawImage(source,rect[0],rect[1],rect[2],rect[3],rect[4],rect[5],rect[6],rect[7]);
        assert(gpu.draw(actual,source,rect,false)==Result::Drawn);
        assert(gpu.sync(actual));
        std::array<size_t,4> changed{};
        int maxDelta=0;
        for(size_t pos=0;pos<expected.pixels.size();++pos){
            const int delta=std::abs(int(actual.pixels[pos])-int(expected.pixels[pos]));
            changed[pos%4]+=delta!=0;
            maxDelta=std::max(maxDelta,delta);
        }
        std::printf("CSS color opacity=%.2f changed RGBA=%zu,%zu,%zu,%zu max=%d\n",opacity,
            changed[0],changed[1],changed[2],changed[3],maxDelta);
        assert(maxDelta<=(opacity==0?0:1));
        gpu.forget(actual);
        gpu.forget(source);
    };
    render({0,0,80,64,0,0,80,64},1);
    render({3,5,20,22,-2,7,68,37},.43);
    render({0,0,80,64,0,0,80,64},.5);
    render({0,0,80,64,0,0,80,64},0);
}

void check_source_atop(CanvasRenderer& gpu) {
    using Result = CanvasBackend::Result;
    Canvas expected(80,64), actual(80,64), tile(16,16);
    const Paint backdrop(Color{0,0,255,128}), color(Color{255,0,0,128});
    expected.fillRect(0,0,40,64,backdrop);
    assert(gpu.fill(actual,{0,0,40,64},backdrop,false)==Result::Drawn);
    expected.state.blend=actual.state.blend=Blend::SourceAtop;
    expected.state.globalAlpha=actual.state.globalAlpha=.5;
    expected.fillRect(20,5,50,35,color);
    assert(gpu.fill(actual,{20,5,50,35},color,false)==Result::Drawn);
    assert(gpu.sync(actual)&&actual.pixels==expected.pixels);

    tile.fillRect(0,0,8,16,Paint(Color{0,255,0,192}));
    expected.drawImage(tile,0,0,16,16,1,1,16,16);
    assert(gpu.draw(actual,tile,{0,0,16,16,1,1,16,16},false)==Result::Drawn);
    assert(gpu.sync(actual)&&actual.pixels==expected.pixels);

    expected.state.blend=actual.state.blend=Blend::SourceOver;
    expected.state.globalAlpha=actual.state.globalAlpha=1;
    expected.drawImage(tile,0,0,16,16,43,1,16,16);
    assert(gpu.draw(actual,tile,{0,0,16,16,43,1,16,16},false)==Result::Drawn);
    expected.state.blend=actual.state.blend=Blend::SourceAtop;
    expected.fillRect(43,1,16,16,color);
    const auto fused=gpu.counts().fused;
    assert(gpu.fill(actual,{43,1,16,16},color,false)==Result::Drawn);
    assert(gpu.counts().fused==fused+1);
    assert(gpu.sync(actual)&&actual.pixels==expected.pixels);
    gpu.forget(actual);
    gpu.forget(tile);
}

void check_css_paints(CanvasRenderer& gpu) {
    using Rect = CanvasBackend::Rect;
    using Result = CanvasBackend::Result;
    Canvas expected(80,64), actual(80,64), tile(16,16);
    const Rect viewport{0,0,80,64}, discBounds{18,8,16,16}, ringBounds{57,45,26,22};
    const auto fill = [&](const Rect& rect,const Paint& paint) {
        expected.fillRect(rect[0],rect[1],rect[2],rect[3],paint);
        assert(gpu.fill(actual,rect,paint,false) == Result::Drawn);
    };
    fill(viewport,Paint::cssBottomGradient(80,64,{41,55,204,255},{2,13,27,255}));
    tile.fillRect(0,0,16,16,Paint({234,116,58,255}));
    expected.drawImage(tile,0,0,16,16,18,8,16,16,true);
    assert(gpu.draw(actual,tile,{0,0,16,16,18,8,16,16},true) == Result::Drawn);
    const auto before = gpu.counts();
    fill(discBounds,Paint::cssEllipse(25.75,15.5,7.5,5.25,0,{22,211,88,199}));
    fill(ringBounds,Paint::cssEllipse(71,56,12.75,9.5,1.75,{254,229,43,255}));
    assert(gpu.pending_operations() == 2 && gpu.counts().fused == before.fused);
    assert(gpu.counts().reads == before.reads && gpu.counts().uploads == before.uploads);
    assert(gpu.sync(actual) && actual.pixels == expected.pixels);
    assert(gpu.counts().reads == before.reads + 1);
    gpu.forget(actual);
    gpu.forget(tile);
}

void check_radial_gradients(CanvasRenderer& gpu) {
    using Rect = CanvasBackend::Rect;
    using Result = CanvasBackend::Result;
    using namespace liveshell_canvas;
    const Rect viewport{0,0,80,64}, bounds{7.5,8,53,39.5};
    const Paint backdrop(Color{26,87,161,173});
    // These inner/outer radii exposed cancellation at the exact center in the
    // generic CPU quadratic. The concentric CPU and GPU paths sample it alike.
    auto expanding = Paint::radial(28.5,23.5,4./137,28.5,23.5,56.31+4./79);
    assert(expanding.addColorStop(.5,{170,30,90,68}));
    assert(expanding.addColorStop(.1,{40,200,98,196}));
    assert(expanding.addColorStop(.9,{241,120,37,34}));
    auto hardStop = expanding;
    assert(hardStop.addColorStop(.5,{56,40,211,223}));
    auto contracting = Paint::radial(28.5,23.5,22,28.5,23.5,0);
    for (unsigned i=0;i<32;++i) {
        const auto alpha = static_cast<std::uint8_t>(255-7*i);
        assert(contracting.addColorStop(i/31.,{230,61,147,alpha}));
    }
    for (const auto blend : {Blend::SourceOver,Blend::SourceAtop}) {
        Canvas expected(80,64), actual(80,64);
        const auto fill = [&](const Rect& rect,const Paint& paint) {
            expected.fillRect(rect[0],rect[1],rect[2],rect[3],paint);
            assert(gpu.fill(actual,rect,paint,false) == Result::Drawn);
        };
        const auto before = gpu.counts();
        fill(viewport,backdrop);
        const std::vector<PathSubpath> clip{{{{10,6},{61,6},{61,47},{10,47}},true}};
        assert(clipPath(expected,clip,PathFillRule::Nonzero,{}));
        assert(clipPath(actual,clip,PathFillRule::Nonzero,{}));
        assert(actual.state.clip->rectangle);
        expected.state.blend = actual.state.blend = blend;
        expected.state.globalAlpha = actual.state.globalAlpha = .73;
        fill(bounds,blend == Blend::SourceOver ? expanding : contracting);
        for (auto unsupported : {Paint::radial(28.5,23.5,3,28.5,23.5,3),
                                 Paint::radial(28.5,23.5,3,55.5,23.5,23)}) {
            unsupported.stops = expanding.stops;
            assert(gpu.fill(actual,bounds,unsupported,false) == Result::UseCpu);
        }
        assert(gpu.fill(actual,bounds,hardStop,false) == Result::UseCpu);
        assert(gpu.counts().operations == before.operations+2);
        assert(gpu.counts().reads == before.reads && gpu.counts().readBytes == before.readBytes);
        assert(gpu.sync(actual));
        assert(gpu.counts().reads == before.reads+1);
        for (std::size_t pos=0;pos<actual.pixels.size();++pos) {
            assert(std::abs(int(actual.pixels[pos])-int(expected.pixels[pos])) <= 1);
        }
        gpu.forget(actual);
    }
}

void check_transformed_radial_gradients(CanvasRenderer& gpu) {
    using Result = CanvasBackend::Result;
    using namespace liveshell_canvas;
    const CanvasBackend::Rect bounds{34,31,-33,-29}, outside{105,90,15,10};
    const std::vector<PathSubpath> clip{{{{11,9},{64,9},{64,48},{11,48}},true}};
    for (const auto& transform : {
            std::array<double,6>{1.25,0,0,1.5,2,3},
            std::array<double,6>{-1.25,0,0,1.5,55,3},
            std::array<double,6>{1.25,0,0,-1.5,2,54},
            std::array<double,6>{1,-5.55e-17,5.55e-17,1,2.25,3.25},
            std::array<double,6>{-1.25,1e-12,-1e-12,1.5,55.25,3.25}}) {
        for (const bool expanding : {true,false}) {
            const double inner = expanding ? 4./137 : 22.31;
            const double outer = expanding ? 34.26 : 0;
            auto paint = Paint::radial(18,17,inner,18,17,outer);
            assert(paint.addColorStop(.1,{37,193,84,211}));
            assert(paint.addColorStop(.58,{213,50,83,170}));
            assert(paint.addColorStop(.91,{48,99,237,45}));
            for (const auto blend : {Blend::SourceOver,Blend::SourceAtop,Blend::Copy,
                                     Blend::SourceIn,Blend::DestinationIn}) {
                Canvas expected(80,64), actual(80,64);
                expected.fillRect(0,0,80,64,Paint(Color{58,36,77,213}));
                actual.pixels = expected.pixels;
                assert(clipPath(expected,clip,PathFillRule::Nonzero,{}));
                assert(clipPath(actual,clip,PathFillRule::Nonzero,{}));
                expected.state.transform = actual.state.transform = transform;
                expected.state.blend = actual.state.blend = blend;
                expected.state.globalAlpha = actual.state.globalAlpha = .72;
                auto compareFill = [&](const CanvasBackend::Rect& rect) {
                    expected.fillRect(rect[0],rect[1],rect[2],rect[3],paint);
                    const auto before = gpu.counts();
                    assert(gpu.fill(actual,rect,paint,false) == Result::Drawn);
                    assert(gpu.counts().reads == before.reads);
                    assert(gpu.sync(actual));
                    for (std::size_t i=0;i<actual.pixels.size();++i)
                        assert(std::abs(int(actual.pixels[i])-int(expected.pixels[i]))<=1);
                };
                compareFill(bounds);
                if (blend == Blend::Copy || blend == Blend::SourceIn || blend == Blend::DestinationIn)
                    compareFill(outside);
                gpu.forget(actual);
            }
        }
    }
    auto paint = Paint::radial(18,17,0,18,17,34);
    assert(paint.addColorStop(0,{201,22,13,255}));
    assert(paint.addColorStop(1,{12,20,214,65}));
    Canvas actual(80,64);
    // An original half-pixel edge can cross a sample under tiny shear.
    actual.state.transform = {1,0,1e-12,1,0,0};
    assert(gpu.fill(actual,{10.5,7,40,41},paint,false) == Result::UseCpu);
    actual.state.transform = {1,.1,-.1,1,0,0};
    assert(gpu.fill(actual,bounds,paint,false) == Result::UseCpu);
    gpu.forget(actual);
}

void check_focal_radial_gradients(CanvasRenderer& gpu) {
    using Result = CanvasBackend::Result;
    using namespace liveshell_canvas;
    const CanvasBackend::Rect bounds{33,32,-32,-30};
    const std::vector<PathSubpath> clip{{{{11,9},{64,9},{64,48},{11,48}},true}};
    for (auto paint : {Paint::radial(18.5,17.5,0,24.75,12.75,27),
                       Paint::radial(15.75,17.125,3,21.75,11.875,32),
                       Paint::radial(21.75,11.875,32,15.75,17.125,3)}) {
        assert(paint.addColorStop(0,{230,65,41,254}));
        assert(paint.addColorStop(.28,{40,220,90,135}));
        assert(paint.addColorStop(.95,{21,104,238,55}));
        for (const auto& transform : {
            std::array<double,6>{1,0,0,1,0,0},
            std::array<double,6>{-1.25,0,0,1.5,57,3},
            std::array<double,6>{1.25,0,0,-1.5,2,54}}) {
            for (const auto blend : {Blend::SourceOver,Blend::Copy,Blend::SourceIn,Blend::DestinationIn}) {
                Canvas expected(80,64), actual(80,64);
                expected.fillRect(0,0,80,64,Paint(Color{59,33,71,205}));
                actual.pixels = expected.pixels;
                assert(clipPath(expected,clip,PathFillRule::Nonzero,{}));
                assert(clipPath(actual,clip,PathFillRule::Nonzero,{}));
                expected.state.transform = actual.state.transform = transform;
                expected.state.blend = actual.state.blend = blend;
                expected.state.globalAlpha = actual.state.globalAlpha = .73;
                expected.fillRect(bounds[0],bounds[1],bounds[2],bounds[3],paint);
                const auto before = gpu.counts();
                assert(gpu.fill(actual,bounds,paint,false) == Result::Drawn);
                assert(gpu.counts().operations == before.operations+1);
                assert(gpu.counts().reads == before.reads);
                assert(gpu.sync(actual));
                for (std::size_t i=0;i<actual.pixels.size();++i)
                    assert(std::abs(int(actual.pixels[i])-int(expected.pixels[i]))<=1);
                gpu.forget(actual);
            }
        }
    }
    // The original CPU quadratic can cancel at the cone apex at (28.5,23.5).
    auto nearApex = Paint::radial(28.521897810218977,23.51094890510949,.08759124087591241,
                                30.61439781021898,24.55719890510949,8.457591240875912);
    assert(nearApex.addColorStop(0,{250,20,50,255}));
    assert(nearApex.addColorStop(1,{30,40,220,255}));
    Canvas actual(80,64);
    assert(gpu.fill(actual,bounds,nearApex,false) == Result::UseCpu);
    gpu.forget(actual);
}

void check_conic_gradients(CanvasRenderer& gpu) {
    using Result = CanvasBackend::Result;
    using namespace liveshell_canvas;
    const CanvasBackend::Rect bounds{0,0,80,64};
    auto paint = Paint::conic(std::acos(-1.)/2,20.5,16.5);
    assert(paint.addColorStop(0,{225,18,90,255}));
    assert(paint.addColorStop(.25,{60,120,230,128}));
    assert(paint.addColorStop(1,{12,212,90,230}));
    Canvas actual(80,64), expected(80,64);
    expected.fillRect(0,0,80,64,paint);
    assert(gpu.fill(actual,bounds,paint,false) == Result::Drawn);
    assert(gpu.sync(actual));
    for (std::size_t i=0;i<actual.pixels.size();++i)
        assert(std::abs(int(actual.pixels[i])-int(expected.pixels[i]))<=1);
    const CanvasBackend::Rect transformedBounds{28.5,22.5,-19.5,-14.5};
    for(const auto& transform : {
            std::array<double,6>{1.25,0,0,1.5,4,2},
            std::array<double,6>{-1.5,0,0,1.25,58,2},
            std::array<double,6>{1,0,0,-2,9,52}}) {
        Canvas reference(80,64), transformed(80,64);
        const std::vector<PathSubpath> clip{{{{12,8},{62,8},{62,48},{12,48}},true}};
        assert(clipPath(reference,clip,PathFillRule::Nonzero,{}));
        assert(clipPath(transformed,clip,PathFillRule::Nonzero,{}));
        reference.state.transform=transformed.state.transform=transform;
        reference.fillRect(transformedBounds[0],transformedBounds[1],transformedBounds[2],transformedBounds[3],paint);
        assert(gpu.fill(transformed,transformedBounds,paint,false)==Result::Drawn);
        assert(gpu.sync(transformed));
        for(std::size_t i=0;i<reference.pixels.size();++i)
            assert(std::abs(int(transformed.pixels[i])-int(reference.pixels[i]))<=1);
        gpu.forget(transformed);
    }
    for(const auto blend : {Blend::Copy,Blend::SourceIn,Blend::DestinationIn}) {
        Canvas reference(80,64), transformed(80,64);
        reference.fillRect(0,0,80,64,Paint(Color{31,74,120,225}));
        transformed.pixels=reference.pixels;
        const std::vector<PathSubpath> clip{{{{12,8},{62,8},{62,48},{12,48}},true}};
        assert(clipPath(reference,clip,PathFillRule::Nonzero,{}));
        assert(clipPath(transformed,clip,PathFillRule::Nonzero,{}));
        reference.state.blend=transformed.state.blend=blend;
        reference.state.transform=transformed.state.transform={-1.5,0,0,1.25,58,2};
        reference.fillRect(transformedBounds[0],transformedBounds[1],transformedBounds[2],transformedBounds[3],paint);
        assert(gpu.fill(transformed,transformedBounds,paint,false)==Result::Drawn);
        assert(gpu.sync(transformed));
        for(std::size_t i=0;i<reference.pixels.size();++i)
            assert(std::abs(int(transformed.pixels[i])-int(reference.pixels[i]))<=1);
        gpu.forget(transformed);
    }
    assert(paint.addColorStop(.25,{224,127,0,225}));
    assert(gpu.fill(actual,bounds,paint,false) == Result::UseCpu);
    gpu.forget(actual);
}

void check_linear_gradients(CanvasRenderer& gpu) {
    using Result = CanvasBackend::Result;
    using namespace liveshell_canvas;
    const CanvasBackend::Rect bounds{43.5,39.5,-36,-31};
    auto paint = Paint::linear(12.25,13.5,41.25,32.5);
    assert(paint.addColorStop(.13,{223,25,102,240}));
    assert(paint.addColorStop(.56,{25,214,80,121}));
    assert(paint.addColorStop(.91,{21,75,230,11}));
    for (const auto& transform : {
            std::array<double,6>{1,0,0,1,0,0},
            std::array<double,6>{1.25,0,0,1.5,4,2},
            std::array<double,6>{-1.5,0,0,1.25,70,2},
            std::array<double,6>{1,0,0,-1.25,9,55}}) {
        for (const auto blend : {Blend::SourceOver,Blend::SourceAtop,Blend::Copy,
                                 Blend::SourceIn,Blend::DestinationIn}) {
            Canvas expected(80,64), actual(80,64);
            expected.fillRect(0,0,80,64,Paint(Color{31,74,120,225}));
            actual.pixels = expected.pixels;
            const std::vector<PathSubpath> clip{{{{12,8},{62,8},{62,48},{12,48}},true}};
            assert(clipPath(expected,clip,PathFillRule::Nonzero,{}));
            assert(clipPath(actual,clip,PathFillRule::Nonzero,{}));
            expected.state.transform = actual.state.transform = transform;
            expected.state.blend = actual.state.blend = blend;
            expected.state.globalAlpha = actual.state.globalAlpha = .73;
            expected.fillRect(bounds[0],bounds[1],bounds[2],bounds[3],paint);
            const auto before = gpu.counts();
            assert(gpu.fill(actual,bounds,paint,false) == Result::Drawn);
            assert(gpu.counts().operations == before.operations+1);
            assert(gpu.counts().reads == before.reads);
            assert(gpu.sync(actual));
            for (std::size_t i=0;i<actual.pixels.size();++i)
                assert(std::abs(int(actual.pixels[i])-int(expected.pixels[i]))<=1);
            gpu.forget(actual);
        }
    }
    auto hardStop = paint;
    assert(hardStop.addColorStop(.56,{249,165,60,255}));
    auto narrowRamp = paint;
    assert(narrowRamp.addColorStop(.56001,{249,165,60,255}));
    auto degenerate = Paint::linear(12.25,13.5,12.25,13.5);
    degenerate.stops = paint.stops;
    Canvas actual(80,64);
    assert(gpu.fill(actual,bounds,hardStop,false) == Result::UseCpu);
    assert(gpu.fill(actual,bounds,narrowRamp,false) == Result::UseCpu);
    assert(gpu.fill(actual,bounds,degenerate,false) == Result::UseCpu);
    actual.state.transform = {0,1,-1,0,64,0};
    assert(gpu.fill(actual,bounds,paint,false) == Result::UseCpu);
    gpu.forget(actual);
}

void check_css_asset_mask(CanvasRenderer& gpu) {
    Canvas expected(80,64), actual(80,64), source(2,1);
    source.pixels = {240,100,10,0, 31,217,255,128};
    const Color tint{200,32,48,128};
    const Color background{20,40,60,255};
    expected.fillRect(0,0,80,64,Paint(background));
    actual.pixels = expected.pixels;
    expected.state.globalAlpha = .5;
    assert(expected.fillCoverage(0,0,16,16,Paint(tint),[&](double x,double y) {
        return liveshell_css_shadow::sample(source,1+(y-8)*.25,.5-(x-8)*.25,true);
    }));
    const CanvasBackend::MaskDraw mask{{0,0,16,16},{8,8,1,.5},{0,1},tint,.5,{.25,.25},true};
    assert(gpu.drawRotatedMask(actual,source,mask) == CanvasBackend::Result::Drawn);
    assert(gpu.sync(actual) && actual.pixels == expected.pixels);
    const auto red = [&](int x,int y) { return actual.pixels[(y*actual.width+x)*4]; };
    assert(red(5,10)==20 && red(6,5)==20 && red(6,10)>20 && red(10,10)==20 && red(6,12)==20);
    gpu.forget(actual);
    gpu.forget(source);
}

std::int64_t clockUs = 1794918896000000;
using Pixels = std::array<std::uint8_t,320*180*4>;

struct WebChurn {
    unsigned frames = 0;
    std::size_t textures = 0, uploads = 0, reads = 0;
} churn;

void sample_web_churn(const liveshell_prepared::Header&,
                      const liveshell_prepared::SelectedSceneRenderer::WebProfile& profile) {
    assert(!profile.failed && profile.frame >= 320 && profile.frame <= 370);
    ++churn.frames;
    churn.textures = std::max(churn.textures,profile.counts.textures);
    churn.uploads = std::max(churn.uploads,profile.counts.uploads);
    churn.reads = std::max(churn.reads,profile.counts.reads);
}

void check_selected_web_playback(const char* scratch) {
    using namespace liveshell_prepared;
    using liveshell_scene_source::Descriptor;
    const std::string manifest = R"JSON({"version":9,"type":"web","title":"Playback lifecycle",
      "width":320,"height":180,"assets":[],"web":{
      "html":"<canvas id='c' width='320' height='180'></canvas>","properties":{},
      "scripts":[{"name":"playback.js","source":"const ctx=document.getElementById('c').getContext('2d'); let fps=0, trace=0, frames=0, audioCalls=0, low=0, high=0, moves=0, x=0, y=0;\n wallpaperRegisterAudioListener(samples=>{audioCalls++;low=samples.length===128?samples[0]*128:255;high=samples[127]*128;});\n document.addEventListener('mousemove', event=>{moves++;x=event.clientX;y=event.clientY;});\n function record(code){trace=(trace*4+code)%256;} window.wallpaperPropertyListener={applyGeneralProperties(data){fps=data.fps;record(1);},setPaused(paused){record(paused?2:3);}};\n function paint(){ctx.fillStyle='rgb('+fps+','+trace+','+(++frames)+')';ctx.fillRect(0,0,320,180);ctx.fillStyle='rgb('+audioCalls+','+low+','+high+')';ctx.fillRect(1,0,1,1);ctx.fillStyle='rgb('+moves+','+x+','+y+')';ctx.fillRect(2,0,1,1);requestAnimationFrame(paint);} requestAnimationFrame(paint);"}]}})JSON";
    const std::uint64_t id = 31;
    const auto path = std::filesystem::path(scratch) / liveshell_scene_source::snapshot_filename(id);
    {
        std::ofstream file(path,std::ios::binary);
        file.write("LSWALL01",8);
        for (unsigned shift = 0; shift < 32; shift += 8) file.put(char((manifest.size() >> shift) & 255));
        file.write(manifest.data(),std::streamsize(manifest.size()));
        file.close();
        assert(file);
    }
    const Descriptor source{id,std::uint32_t(std::filesystem::file_size(path)),Descriptor::Web,"Playback.lsw"};
    Header header{1,id,320,180,0,0,web_body_bytes,0};
    std::vector<std::uint8_t> body;
    SelectedSceneRenderer selected;
    std::string error;
    const auto render = [&](std::uint64_t epoch, WebPlayback playback, std::uint64_t stamp,
                            const std::optional<liveshell_web_audio::Spectrum>& spectrum = std::nullopt,
                            const std::optional<WebPointer>& pointer = std::nullopt) {
        assert(encode_web_body(body,epoch,playback,spectrum,pointer));
        header.active_us = stamp;
        header.bytes = std::uint32_t(body.size());
        const auto status = selected.render(header,body.data(),body.size(),source,scratch,error);
        ++header.sequence;
        return status;
    };
    const auto checkPixel = [&](const std::array<std::uint8_t,4>& expected) {
        assert(selected.pixels() && std::equal(expected.begin(),expected.end(),selected.pixels()));
    };
    const auto checkAudioPixel = [&](const std::array<std::uint8_t,4>& expected) {
        const auto* pixels = selected.pixels();
        assert(pixels);
        if (!std::equal(expected.begin(),expected.end(),pixels+4))
            std::fprintf(stderr,"Selected Web audio frame %u: expected %u,%u,%u,%u, got %u,%u,%u,%u\n",
                header.sequence-1,expected[0],expected[1],expected[2],expected[3],pixels[4],pixels[5],pixels[6],pixels[7]);
        assert(std::equal(expected.begin(),expected.end(),pixels+4));
    };
    const auto checkPointerPixel = [&](const std::array<std::uint8_t,4>& expected) {
        assert(selected.pixels() && std::equal(expected.begin(),expected.end(),selected.pixels()+8));
    };
    assert(render(1,{3,20},0) == 0);
    checkPixel({20,1,1,255}); // Initial FPS only. A fresh VM baselines the serial.
    checkPointerPixel({1,160,90,255});
    assert(render(1,{3,20},0) == 0 && selected.web_operations() == 0);
    checkPixel({20,1,1,255});
    assert(render(1,{3,24},0) == 0);
    checkPixel({24,5,2,255}); // General FPS callback, without pause callbacks.
    assert(render(1,{5,48},0) == 0);
    checkPixel({48,103,3,255}); // Pause, FPS, resume, all before the next frame.
    assert(render(1,{5,48},0) == 0 && selected.web_operations() == 0);
    checkPixel({48,103,3,255});
    assert(render(1,{4,59},1000) == 2 && !selected.pixels());
    assert(error == "Selected web resume serial moved backwards");
    assert(render(1,{5,48},1000) == 0);
    checkPixel({48,103,4,255});
    assert(render(1,{6,48},2000) == 0);
    checkPixel({48,123,5,255}); // An unchanged FPS skips general settings.
    assert(render(2,{0,30},0) == 0);
    checkPixel({30,1,1,255});
    checkAudioPixel({1,0,0,255}); // The listener receives its initial silent sample.
    liveshell_web_audio::Spectrum bins{};
    bins.front() = 0.25f;
    bins.back() = 1.f;
    assert(render(2,{0,30},1000,bins) == 0);
    checkPixel({30,1,2,255});
    checkAudioPixel({2,32,128,255});
    bins.front() = 1.f;
    bins.back() = 0.25f;
    assert(render(2,{0,30},1000,bins) == 0 && selected.web_operations() == 0);
    checkAudioPixel({2,32,128,255});
    bins.front() = 0.5f;
    bins.back() = 0.75f;
    assert(render(2,{0,30},2000,bins) == 0);
    checkPixel({30,1,3,255});
    checkAudioPixel({3,64,96,255});
    assert(render(2,{0,30},3000) == 0); // Legacy v1 timing still advances RAF.
    checkPixel({30,1,4,255});
    checkAudioPixel({3,64,96,255});
    assert(render(2,{0,24},4000) == 0); // Legacy v2 still applies FPS before RAF.
    checkPixel({24,5,5,255});
    checkAudioPixel({3,64,96,255});
    checkPointerPixel({1,160,90,255});
    assert(render(2,{0,24},5000,std::nullopt,WebPointer{.25,.5}) == 0);
    checkPixel({24,5,6,255});
    checkPointerPixel({2,80,90,255});
    assert(render(2,{0,24},5000,std::nullopt,WebPointer{.5,.75}) == 0 && selected.web_operations() == 0);
    assert(render(2,{0,24},5000,std::nullopt,WebPointer{.75,.25}) == 0 && selected.web_operations() == 0);
    checkPixel({24,5,6,255});
    checkPointerPixel({2,80,90,255});
    assert(render(2,{0,24},6000) == 0);
    checkPixel({24,5,7,255});
    checkPointerPixel({3,240,45,255});
    assert(render(2,{0,24},7000,std::nullopt,WebPointer{.75,.25}) == 0);
    checkPixel({24,5,8,255});
    checkPointerPixel({3,240,45,255});
    assert(render(2,{0,24},7000,std::nullopt,WebPointer{.5,.75}) == 0 && selected.web_operations() == 0);
    assert(render(3,{0,24},0) == 0);
    checkPixel({24,1,1,255});
    checkPointerPixel({1,160,90,255});
    assert(render(4,{0,24},0,std::nullopt,WebPointer{.75,.25}) == 0);
    checkPixel({24,1,1,255});
    checkPointerPixel({1,240,45,255});
    assert(selected.cleanup());
    std::puts("Selected Web playback lifecycle, audio spectrum, pointer, FPS and duplicate-frame checks PASS");
}

void check_selected_web_canvas_pattern(const char* scratch) {
    using namespace liveshell_prepared;
    using liveshell_scene_source::Descriptor;
    const std::string manifest = R"JSON({"version":9,"type":"web","title":"Canvas pattern snapshot",
      "width":320,"height":180,"assets":[],"web":{
      "html":"<canvas id='c' width='320' height='180'></canvas>","properties":{},
      "scripts":[{"name":"pattern.js","source":)JSON"
        R"JSON("function drawPattern(){\n)JSON"
        R"JSON(const ctx=document.getElementById('c').getContext('2d');\n)JSON"
        R"JSON(const source=document.createElement('canvas'); source.width=64; source.height=64;\n)JSON"
        R"JSON(const tile=source.getContext('2d');\n)JSON"
        R"JSON(ctx.fillStyle='#ffff00'; ctx.fillRect(0,0,320,180);\n)JSON"
        R"JSON(tile.fillStyle='#ff0000'; tile.fillRect(0,0,32,64);\n)JSON"
        R"JSON(tile.fillStyle='#00ff00'; tile.fillRect(32,0,32,64);\n)JSON"
        R"JSON(const pattern=ctx.createPattern(source,'repeat');\n)JSON"
        R"JSON(tile.fillStyle='#ffffff'; tile.fillRect(0,0,64,64);\n)JSON"
        R"JSON(ctx.save(); ctx.scale(2,2); pattern.setTransform({a:.5,d:.5});\n)JSON"
        R"JSON(ctx.fillStyle=pattern; ctx.fillRect(0,0,64,32); ctx.restore();\n)JSON"
        R"JSON(ctx.fillStyle='#0000ff'; ctx.fillRect(24,16,16,32);\n)JSON"
        R"JSON(}\n drawPattern(); requestAnimationFrame(drawPattern);"}]}})JSON";
    const std::uint64_t id = 32;
    const auto path = std::filesystem::path(scratch) / liveshell_scene_source::snapshot_filename(id);
    {
        std::ofstream file(path,std::ios::binary);
        file.write("LSWALL01",8);
        for (unsigned shift = 0; shift < 32; shift += 8) file.put(char((manifest.size() >> shift) & 255));
        file.write(manifest.data(),std::streamsize(manifest.size()));
        file.close();
        assert(file);
    }
    const Descriptor source{id,std::uint32_t(std::filesystem::file_size(path)),Descriptor::Web,"CanvasPattern.lsw"};
    const Header header{1,id,320,180,0,0,web_body_bytes,0};
    std::array<std::uint8_t,web_body_bytes> body{};
    encode_web_body(body.data(),1);
    SelectedSceneRenderer selected;
    std::string error;
    const auto status = selected.render(header,body.data(),body.size(),source,scratch,error);
    if (status) std::fprintf(stderr,"Selected Web Canvas pattern: %s\n",error.c_str());
    assert(status == 0 && selected.pixels());
    assert(selected.web_operations() >= 6); // Five solid fills and the pattern rectangle.
    const auto checkPixel = [&](unsigned x,unsigned y,const std::array<std::uint8_t,4>& expected) {
        assert(std::equal(expected.begin(),expected.end(),selected.pixels()+(y*320+x)*4));
    };
    checkPixel(8,24,{255,0,0,255});
    checkPixel(48,24,{0,255,0,255});
    checkPixel(72,24,{255,0,0,255});
    checkPixel(112,24,{0,255,0,255});
    checkPixel(28,24,{0,0,255,255});
    checkPixel(36,24,{0,0,255,255});
    checkPixel(128,24,{255,255,0,255});
    checkPixel(8,64,{255,255,0,255});
    assert(selected.cleanup());
    std::puts("Selected Web Canvas pattern GPU snapshot checks PASS");
}

void check_expanded_web(const char* fixture,const char* invalid,const char* matrix,const char* scratch) {
    using namespace liveshell_prepared;
    using liveshell_scene_source::Descriptor;
    const auto wideBytes = 640u * 360 * 4;
    std::vector<std::uint8_t> expanded(wideBytes,0xa5);
    liveshell_frame::GpuRenderer context;
    CanvasRenderer drawer;
    assert(context.begin_frame({1,640,360,0}));
    std::string error;
    {
        liveshell_content::Engine compact, large;
        assert(compact.load(fixture,error) && compact.webHighResolution());
        assert(!compact.load(invalid,error) && compact.webHighResolution());
        Pixels pixels{};
        assert(compact.render(pixels.data(),0,error));
        const auto center = (90*320+160)*4;
        assert(pixels[center]==24 && pixels[center+1]==91 && pixels[center+2]==22);
        assert(!large.loadWeb(fixture,drawer,error,1280,720));
        assert(large.loadWeb(fixture,drawer,error,640,360));
        assert(!large.render(pixels.data(),0,error));
        assert(!large.renderWeb(expanded.data(),wideBytes-4,0,error));
        assert(std::all_of(expanded.begin(),expanded.end(),[](auto byte){return byte == 0xa5;}));
        assert(large.renderWeb(expanded.data(),wideBytes,0,error));
        const auto last = wideBytes-4;
        constexpr auto wideCenter = (180*640+320)*4;
        assert(expanded[wideCenter]==20 && expanded[wideCenter+1]==83 && expanded[wideCenter+2]==152);
        assert(expanded[0]>expanded[wideCenter] && expanded[last]>expanded[0] && expanded[last+3]==255);
        assert(drawer.counts().ellipses==1);
    }
    assert(drawer.cleanup() && context.cleanup());

    SelectedSceneRenderer selected;
    std::array<std::uint8_t,web_body_bytes> body{};
    auto add_source=[&](std::uint64_t id,const char* file){
        const auto bytes=std::filesystem::file_size(file);
        assert(bytes>=12&&bytes<=(32u<<20));
        const auto snapshot=std::filesystem::path(scratch)/liveshell_scene_source::snapshot_filename(id);
        assert(std::filesystem::copy_file(file,snapshot));
        return Descriptor{id,static_cast<std::uint32_t>(bytes),Descriptor::Web,"Wide.lsw"};
    };
    const auto source=add_source(28,fixture);
    Header header{1,source.id,320,180,0,0,web_body_bytes,0};
    encode_web_body(body.data(),1);
    auto render=[&]{return selected.render(header,body.data(),body.size(),source,scratch,error);};
    assert(render()==0&&selected.pixels()&&selected.web_ellipses()==1);
    header.width=640;header.height=360;
    assert(render()==2&&!selected.pixels());
    header.width=320;header.height=180;
    assert(render()==0&&selected.web_operations()==0);
    header.width=640;header.height=360;
    encode_web_body(body.data(),2);
    assert(render()==0&&selected.web_ellipses()==1);
    assert(std::equal(expanded.begin(),expanded.end(),selected.pixels()));
    assert(render()==0&&selected.web_operations()==0&&std::equal(expanded.begin(),expanded.end(),selected.pixels()));
    header.width=1280;header.height=720;
    assert(render()==2&&!selected.pixels());

    const auto real=add_source(29,matrix);
    header.source=real.id;header.width=640;header.height=360;
    std::size_t fused = 0;
    using Clock=std::chrono::steady_clock;
    std::vector<double> timings;
    std::set<std::vector<std::uint8_t>> unique;
    const bool checkChurn = std::getenv("LIVESHELL_TEST_CLEAN_WEB_CANVAS");
    const unsigned frameCount = checkChurn || std::getenv("LIVESHELL_TEST_WEB_SOAK") ? 720 : 30;
    for (unsigned frame=0;frame<frameCount;++frame) {
        header.sequence=frame+1;header.active_us=frame*1000000u/30u;
        const auto start=Clock::now();
        const auto status=selected.render(header,body.data(),body.size(),real,scratch,error,nullptr,
                                          checkChurn ? sample_web_churn : nullptr);
        const auto elapsed=std::chrono::duration<double,std::milli>(Clock::now()-start).count();
        if(frame) timings.push_back(elapsed);
        if(status) std::fprintf(stderr,"Expanded Matrix frame %u: %s\n",frame,error.c_str());
        assert(status==0&&selected.web_ellipses()==1);
        fused+=selected.web_fused();
        if (frame<30) unique.emplace(selected.pixels(),selected.pixels()+wideBytes);
    }
    assert(unique.size()>12&&fused>100);
    std::sort(timings.begin(),timings.end());
    std::fprintf(stderr,"Expanded Matrix 640x360: %u frames, %zu unique of first 30, %zu fused pairs, warm p95 %.3f ms\n",
                 frameCount,unique.size(),fused,timings[timings.size()*95/100]);
    if (checkChurn) {
        std::printf("Late Matrix frames sampled=%u max_textures=%zu max_uploads=%zu max_reads=%zu\n",
                    churn.frames,churn.textures,churn.uploads,churn.reads);
        assert(churn.frames == 11 && churn.textures == 0 && churn.uploads == 0 && churn.reads == 1);
    }
    header.source=source.id;header.width=320;header.height=180;header.active_us=0;
    assert(render()==0&&selected.web_ellipses()==1&&selected.cleanup());
}

void check_full_hd_shadow_web(const char* scratch) {
    using namespace liveshell_prepared;
    using liveshell_scene_source::Descriptor;
    constexpr std::uint16_t width=1920, height=1080;
    constexpr std::size_t bytes=std::size_t(width)*height*4;
    constexpr std::uint64_t sourceId=105;
    const auto path=std::filesystem::path(scratch)/liveshell_scene_source::snapshot_filename(sourceId);
    const auto current=liveshell_content::fullHdWebManifestVersion;
    const auto makeBundle=[&](const std::filesystem::path& filePath,int version,std::uint64_t id,
                              const char* scripts="[]") {
        std::string markup="<style>.points{width:1px;height:1px;opacity:.5;box-shadow:";
        for (int i=0;i<300;++i) {
            if (i) markup+=',';
            markup+=std::to_string(1540+i%30*4)+"px "+std::to_string(1000+i/30*5)+"px white";
        }
        markup+=";animation:scroll 2s linear infinite}"
            "@keyframes scroll{from{transform:translateY(0)}to{transform:translateY(-4px)}}"
            "</style><body style='margin:0;background-color:#091f3d'><div class='points'></div></body>";
        const std::string manifest="{\"version\":"+std::to_string(version)+
            ",\"type\":\"web\",\"title\":\"Full HD shadows\",\"width\":320,\"height\":180,"
            "\"assets\":[],\"web\":{\"gpuResolution\":\"1920x1080\",\"html\":\""+markup+"\",\"scripts\":"+scripts+"}}";
        const auto size=std::uint32_t(manifest.size());
        std::ofstream file(filePath,std::ios::binary);
        file.write("LSWALL01",8);
        const std::uint8_t length[4]{std::uint8_t(size),std::uint8_t(size>>8),std::uint8_t(size>>16),std::uint8_t(size>>24)};
        file.write(reinterpret_cast<const char*>(length),sizeof(length));
        file.write(manifest.data(),manifest.size());
        assert(file.good());
        return Descriptor{id,12+size,Descriptor::Web,"FullHd.lsw"};
    };
    const auto source=makeBundle(path,current,sourceId);
    const auto outdated=path.string()+".old";
    makeBundle(outdated,current-1,sourceId);
    class CpuCanvas final : public CanvasBackend {
        Result fill(Canvas&,const Rect&,const Paint&,bool) override { return Result::UseCpu; }
        Result draw(Canvas&,const Canvas&,const ImageDraw&,bool) override { return Result::UseCpu; }
        bool sync(Canvas&) override { return true; }
        void forget(const Canvas&) noexcept override {}
    } cpuBackend;
    liveshell_content::Engine reference;
    std::string error;
    assert(reference.load(path.string(),error)&&reference.webGpuWidth()==1920);
    assert(!reference.load(outdated,error)&&reference.webGpuWidth()==1920);
    assert(reference.loadWeb(path.string(),cpuBackend,error,width,height));
    SelectedSceneRenderer selected;
    Header header{1,source.id,width,height,0,0,web_body_bytes,0};
    std::array<std::uint8_t,web_body_bytes> body{};
    encode_web_body(body.data(),1);
    std::vector<std::uint8_t> expected(bytes),first;
    for (const auto time:{0u,250000u}) {
        header.active_us=time;
        ++header.sequence;
        assert(reference.renderWeb(expected.data(),bytes,time/1000000.,error));
        const auto before=selected.web_canvas_counts();
        const auto result=selected.render(header,body.data(),body.size(),source,scratch,error);
        if (result) std::fprintf(stderr,"Full HD CSS shadows: %s\n",error.c_str());
        assert(result==0&&selected.pixels()&&selected.web_operations()>=300);
        const auto after=selected.web_canvas_counts();
        assert(after.instancedRects-before.instancedRects==300);
        assert(after.instancedDraws-before.instancedDraws==3);
        assert(std::equal(expected.begin(),expected.end(),selected.pixels(),[](auto a,auto b) {
            return std::abs(int(a)-int(b))<=1;
        }));
        const auto point=(std::size_t(1000)*width+1540)*4;
        assert(expected[point]>expected[0]);
        if(!time)first=expected;
        else assert(first!=expected);
    }
    header.width=320;header.height=180;
    assert(selected.render(header,body.data(),body.size(),source,scratch,error)==2);
    ++header.sequence;
    encode_web_body(body.data(),2);
    assert(selected.render(header,body.data(),body.size(),source,scratch,error)==0&&selected.pixels());
    const auto incompatibleId=sourceId+1;
    const auto incompatible=makeBundle(path.parent_path()/liveshell_scene_source::snapshot_filename(incompatibleId),
        current,incompatibleId,R"JSON([{"name":"main.js","source":"if(innerWidth>640)throw Error('Viewport unsupported');"}])JSON");
    header.source=incompatibleId;header.width=width;header.height=height;
    ++header.sequence;
    encode_web_body(body.data(),3);
    assert(selected.render(header,body.data(),body.size(),incompatible,scratch,error)==1&&!selected.terminal_failure());
    ++header.sequence;
    assert(selected.render(header,body.data(),body.size(),incompatible,scratch,error)==1&&!selected.pixels());
    header.width=320;header.height=180;
    ++header.sequence;
    encode_web_body(body.data(),4);
    assert(selected.render(header,body.data(),body.size(),incompatible,scratch,error)==0&&selected.pixels());
    assert(selected.cleanup());
    std::puts("Full HD CSS shadow union, fractional coverage and compact epoch PASS");
}

std::optional<liveshell_prepared::SelectedSceneRenderer::WebProfile> firstBudgetProfile;

void capture_budget_profile(const liveshell_prepared::Header&,
                            const liveshell_prepared::SelectedSceneRenderer::WebProfile& profile) {
    assert(!firstBudgetProfile && profile.failed && profile.budgetExceeded);
    firstBudgetProfile = profile;
}

void check_expanded_web_budget_retry(const char* fixture, const char* scratch) {
    using namespace liveshell_prepared;
    using liveshell_scene_source::Descriptor;
    const auto bytes = std::filesystem::file_size(fixture);
    assert(bytes >= 12 && bytes <= (32u << 20));
    const Descriptor source{30,static_cast<std::uint32_t>(bytes),Descriptor::Web,"BudgetRetryViewport.lsw"};
    const auto snapshot = std::filesystem::path(scratch) / liveshell_scene_source::snapshot_filename(source.id);
    assert(std::filesystem::copy_file(fixture,snapshot));

    std::string error;
    liveshell_content::Engine cpu;
    Pixels fallback{};
    assert(cpu.load(fixture,error) && cpu.webHighResolution());
    const auto color_matches = [](const std::uint8_t* pixels, const std::array<std::uint8_t,4>& color) {
        return std::equal(color.begin(),color.end(),pixels);
    };
    for (const auto stamp : {34000,136000}) {
        assert(cpu.render(fallback.data(),stamp/1000000.,error));
        assert(color_matches(fallback.data()+4*4,{40,113,70,255}));
    }

    SelectedSceneRenderer selected;
    Header header{1,source.id,640,360,0,0,web_body_bytes,0};
    std::array<std::uint8_t,web_body_bytes> body{};
    assert(encode_web_body(body.data(),1,{3,30}));
    const auto request = [&](std::uint64_t stamp, unsigned expected) {
        header.active_us = stamp;
        const auto status = selected.render(header,body.data(),body.size(),source,scratch,error,
                                            nullptr,capture_budget_profile);
        ++header.sequence;
        if (status != expected) {
            std::fprintf(stderr,"Expanded Web budget fixture at %llu us returned %u, expected %u: %s\n",
                         static_cast<unsigned long long>(stamp),status,expected,error.c_str());
        }
        assert(status == expected && bool(selected.pixels()) == (status == 0));
        assert(!selected.terminal_failure());
    };
    const auto first_frame_color = std::array<std::uint8_t,4>{237,150,55,255};
    const auto later_frame_color = std::array<std::uint8_t,4>{155,66,113,255};
    constexpr auto last_pixel = (640u*360-1)*4;

    request(0,0);
    assert(color_matches(selected.pixels(),first_frame_color));
    assert(encode_web_body(body.data(),1,{4,24}));
    request(34000,1);
    assert(firstBudgetProfile && firstBudgetProfile->frame == 2);
    assert(firstBudgetProfile->timing.clock == liveshell_web::CanvasRenderer::ProfileClock::ThreadCpu ||
           firstBudgetProfile->timing.clock == liveshell_web::CanvasRenderer::ProfileClock::Wall);
    assert(firstBudgetProfile->timing.frameUs > 0 && firstBudgetProfile->timing.flushUs == -1 &&
           firstBudgetProfile->timing.textureUs == -1 && firstBudgetProfile->timing.readUs == -1);
    request(17000,2);
    request(34000,2);
    assert(encode_web_body(body.data(),1,{3,30}));
    request(68000,2);
    assert(error == "Selected web resume serial moved backwards");
    assert(encode_web_body(body.data(),1,{4,24}));
    header.width = 320;
    header.height = 180;
    request(68000,2);
    header.width = 640;
    header.height = 360;
    request(68000,0);
    assert(color_matches(selected.pixels(),first_frame_color));
    assert(color_matches(selected.pixels()+last_pixel,{33,83,133,255}));
    request(68000,0);
    assert(selected.web_operations() == 0 && color_matches(selected.pixels(),first_frame_color));
    request(102000,0);
    assert(color_matches(selected.pixels(),later_frame_color));
    request(136000,1);
    request(170000,1);

    encode_web_body(body.data(),2);
    header.width = 320;
    header.height = 180;
    request(170000,0);
    assert(color_matches(selected.pixels(),first_frame_color));
    assert(color_matches(selected.pixels()+(320u*180-1)*4,{40,113,70,255}));
    request(204000,0);
    assert(color_matches(selected.pixels(),later_frame_color));
    encode_web_body(body.data(),3);
    header.width = 640;
    header.height = 360;
    request(238000,0);
    assert(color_matches(selected.pixels(),first_frame_color));
    assert(selected.cleanup());
    std::puts("Expanded Web budget timeout, bounded retry and epoch reset checks PASS");
}
}

extern "C" int __wrap_gettimeofday(timeval* target,void*) {
    target->tv_sec = clockUs/1000000;
    target->tv_usec = clockUs%1000000;
    return 0;
}

int main(int argc,char** argv) {
    assert(argc == 3 || argc == 6 || argc == 7);
    liveshell_frame::GpuRenderer context;
    assert(context.begin_frame({1,320,180,0}));
    {
        CanvasRenderer spriteBackend;
        check_shared_sprite_atlas(spriteBackend);
        assert(spriteBackend.cleanup());
    }
    CanvasRenderer backend;
    check_shared_full_hd_scratch(backend);
    check_wide_bitmap(backend);
    check_sparse_compositor_patches(backend);
    check_region_readback(backend);
    check_full_canvas_clear(backend);
    check_rectangles(backend);
    check_smoothed_images(backend);
    check_color_filters(backend);
    check_media_color_filter(backend);
    check_media_blur(backend);
    check_blurred_paths(backend);
    check_web_blurred_paths(backend,argv[2]);
    check_extended_blur_source(backend);
    check_affine_images(backend);
    check_oversized_source_crops(backend);
    check_oversized_source_sampling(backend);
    check_pattern_tiles(backend);
    check_rectangular_clips(backend);
    check_source_atop(backend);
    check_css_color(backend);
    check_css_paints(backend);
    check_radial_gradients(backend);
    check_transformed_radial_gradients(backend);
    check_focal_radial_gradients(backend);
    check_conic_gradients(backend);
    check_linear_gradients(backend);
    check_css_asset_mask(backend);
    const auto baseline = backend.counts();
    {
        std::string error;
        liveshell_content::Engine cpu, gpu;
        assert(cpu.load(argv[1],error));
        assert(gpu.loadWeb(argv[1],backend,error));
        Pixels reference{}, actual{};
        unsigned maxError = 0;
        std::uint64_t changed = 0, compared = 0;
        std::set<Pixels> unique;
        using Clock = std::chrono::steady_clock;
        std::vector<double> cpuMs,gpuMs;
        for (unsigned i=0;i<90;++i) {
            const double seconds = i/30.;
            auto start=Clock::now();
            const bool cpuOkay = cpu.render(reference.data(),seconds,error);
            cpuMs.push_back(std::chrono::duration<double,std::milli>(Clock::now()-start).count());
            if (!cpuOkay) std::fprintf(stderr,"CPU frame %u: %s\n",i,error.c_str());
            assert(cpuOkay);
            start=Clock::now();
            const bool gpuOkay = gpu.render(actual.data(),seconds,error);
            gpuMs.push_back(std::chrono::duration<double,std::milli>(Clock::now()-start).count());
            if (!gpuOkay) std::fprintf(stderr,"GPU frame %u: %s\n",i,error.c_str());
            assert(gpuOkay);
            unique.insert(actual);
            for (std::size_t pos=0;pos<actual.size();++pos) {
                const auto diff = unsigned(std::abs(int(reference[pos])-actual[pos]));
                maxError = std::max(maxError,diff);
                changed += diff != 0;
                ++compared;
            }
        }
        const auto metrics = backend.counts();
        auto p95=[](auto values){std::sort(values.begin(),values.end());return values[values.size()*95/100];};
        std::fprintf(stderr,"Matrix frames=90 unique=%zu bytes=%llu changed=%llu max=%u gpu_operations=%zu "
            "fused=%zu batches=%zu uploads=%zu reads=%zu cpu_p95_ms=%.3f gpu_p95_ms=%.3f\n",
            unique.size(),static_cast<unsigned long long>(compared),static_cast<unsigned long long>(changed),maxError,
            metrics.operations-baseline.operations,metrics.fused-baseline.fused,metrics.batches-baseline.batches,
            metrics.uploads-baseline.uploads,metrics.reads-baseline.reads,p95(cpuMs),p95(gpuMs));
        assert(unique.size()>12 && maxError<=1 && metrics.fused-baseline.fused>100);
    }
    assert(backend.cleanup() && context.cleanup());
    using namespace liveshell_prepared;
    using liveshell_scene_source::Descriptor;
    SelectedSceneRenderer selected;
    const auto bytes = std::filesystem::file_size(argv[1]);
    assert(bytes >= 12 && bytes <= (32u << 20));
    Descriptor descriptor{27,static_cast<std::uint32_t>(bytes),Descriptor::Web,"Matrix.lsw"};
    const auto path = std::filesystem::path(argv[2]) / liveshell_scene_source::snapshot_filename(descriptor.id);
    assert(std::filesystem::copy_file(argv[1],path));
    std::array<std::uint8_t,web_body_bytes> body{};
    encode_web_body(body.data(),1);
    Header header{1,descriptor.id,320,180,0,0,web_body_bytes,0};
    std::string error;
    liveshell_content::Engine reference;
    assert(reference.load(argv[1],error));
    Pixels expected{};
    assert(reference.render(expected.data(),0,error));
    for (std::uint32_t i=0;i<12;++i) {
        header.sequence = i+1;
        header.active_us = i*1000000u/30u;
        const auto status = selected.render(header,body.data(),body.size(),descriptor,argv[2],error);
        if (status) std::fprintf(stderr,"Native web request %u: %s\n",i,error.c_str());
        assert(status == 0 && selected.web_operations() > 0);
        if (i) assert(reference.render(expected.data(),header.active_us/1000000.,error));
        assert(std::equal(expected.begin(),expected.end(),selected.pixels()));
        auto duplicate = header;
        ++duplicate.sequence;
        assert(selected.render(duplicate,body.data(),body.size(),descriptor,argv[2],error) == 0);
        assert(selected.web_operations() == 0 && std::equal(expected.begin(),expected.end(),selected.pixels()));
    }
    ++header.sequence;
    header.active_us = 0;
    assert(selected.render(header,body.data(),body.size(),descriptor,argv[2],error) == 2);
    body[79] = 1;
    assert(selected.render(header,body.data(),body.size(),descriptor,argv[2],error) == 2);
    encode_web_body(body.data(),2);
    assert(selected.render(header,body.data(),body.size(),descriptor,argv[2],error) == 0);
    assert(reference.load(argv[1],error) && reference.render(expected.data(),0,error));
    assert(std::equal(expected.begin(),expected.end(),selected.pixels()));
    assert(selected.cleanup());
    std::puts("Selected web request parity, duplicate-time and reset checks PASS");
    check_selected_web_playback(argv[2]);
    check_selected_web_canvas_pattern(argv[2]);
    check_full_hd_shadow_web(argv[2]);
    if (argc>=6) check_expanded_web(argv[3],argv[4],argv[5],argv[2]);
    if (argc==7) check_expanded_web_budget_retry(argv[6],argv[2]);
    return 0;
}
