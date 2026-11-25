#include "../tools/gpu/scene_quad_renderer.hpp"

#include <array>
#include <iostream>
#include <stdexcept>

namespace {
using namespace liveshell_layers;
using Pixel = std::array<uint8_t,4>;
constexpr int width=320,height=180;
const Pixel upper{230,20,30,255},lower{22,76,220,255},foreground{104,116,128,128};

void check(bool ok,const std::string& detail) {
    if (!ok) throw std::runtime_error(detail);
}

Layer layer(int asset) {
    Layer image;
    image.asset=asset;image.x=width*.5;image.y=height*.5;
    image.width=width;image.height=height;
    return image;
}

void expect(const uint8_t* image,int x,int y,const Pixel& expected) {
    const auto* pixel=image+4*(std::size_t(y)*width+x);
    for (int c=0;c<4;++c)
        check(std::abs(int(pixel[c])-int(expected[c]))<=1,
              "Wrong composition pixel at "+std::to_string(x)+","+std::to_string(y)+
              " channel "+std::to_string(c)+": "+std::to_string(pixel[c])+" expected "+std::to_string(expected[c]));
}

Pixel shine_pixel(const Pixel& prior) {
    const double a=foreground[3]/255.;
    Pixel result{};
    for (int c=0;c<3;++c) {
        const auto mixed=liveshell_canvas::byte(prior[c]*(1-a)+foreground[c]*a);
        result[c]=liveshell_canvas::byte(prior[c]*(1-a)+mixed*a);
    }
    result[3]=255;
    return result;
}
}

int main() try {
    Canvas plate(1,height), transparent(1,height), cpu(width,height);
    for (int y=0;y<height;++y) {
        const auto& color=y<height/2?upper:lower;
        std::copy(color.begin(),color.end(),plate.pixels.begin()+4*y);
        std::copy(foreground.begin(),foreground.end(),transparent.pixels.begin()+4*y);
    }
    const std::vector<const Canvas*> assets{&plate,&transparent};
    Scene scene;scene.width=width;scene.height=height;scene.layers={layer(0),layer(-1)};
    liveshell_frame::GpuRenderer target;
    liveshell_gpu_scene::QuadRenderer drawer;
    std::string error;
    check(target.begin_frame({1,width,height,0}),"Host GPU context");
    check(drawer.initialize(assets,error),error);
    auto draw=[&] {
        PreparedScene prepared;
        check(prepare(prepared,scene,assets,width,height,0,error,PrepareTarget::Gpu),error);
        check(drawer.draw(prepared,target.framebuffer(),error),error);
        check(target.read_frame(),"GPU scene readback");
        check(render(cpu,scene,assets,0,error),error);
    };
    auto both=[&](int x,int y,const Pixel& expected) {
        expect(cpu.pixels.data(),x,y,expected);
        expect(target.pixels(),x,y,expected);
    };

    draw();
    both(160,24,upper);both(160,156,lower);
    check(drawer.last_gpu_effect_passes()==0 && drawer.last_cpu_effect_layers()==0,"Identity composition is a capture and blend");

    Effect precise;precise.type="blurprecise";precise.blurKernel=3;precise.preserveBlurAlpha=true;
    scene.layers.back().effects={precise};
    draw();
    both(160,89,{178,34,78,255});both(160,90,{74,62,173,255});
    check(drawer.last_gpu_effect_passes()==2 && drawer.last_cpu_effect_layers()==0,"Precise blur filters captured pixels on GPU");

    Effect shine;shine.type="shine";shine.shine.emplace();shine.shine->intensity=0;shine.shineCopyBackground=true;
    scene.layers.back()=layer(1);
    scene.layers.back().effects={shine};
    draw();
    both(160,24,shine_pixel(upper));both(160,156,shine_pixel(lower));
    check(drawer.last_gpu_effect_passes()==5 && drawer.last_cpu_effect_layers()==0,"Image Copy Background uses GPU");

    auto transformed=layer(-1);transformed.x=110;transformed.y=134;
    transformed.width=82;transformed.height=48;transformed.angle=26;transformed.scaleX=-1;
    Effect pulse;pulse.type="pulse";pulse.tintlow=pulse.tinthigh={.5,1,1};
    transformed.effects={pulse};
    scene.layers.back()=transformed;
    const Pixel tinted{115,20,30,255};
    draw();
    both(110,46,tinted);both(290,24,upper);both(160,156,lower);
    check(drawer.last_gpu_effect_passes()==1 && drawer.last_cpu_effect_layers()==0,"Projected composition pulse uses GPU");

    scene.nodes.resize(2);
    scene.nodes[1].parent=0;
    scene.layers.back().node=1;
    scene.nodes[0].planarProjection=false;
    draw();
    both(110,46,upper);
    check(scene.layers.back().visible&&drawer.last_gpu_effect_passes()==0,"Out-of-plane ancestor suppresses only the prepared composition");
    scene.nodes[0].planarProjection=true;
    draw();
    both(110,46,tinted);
    check(drawer.last_gpu_effect_passes()==1,"Composition resumes when its ancestor returns to the plane");

    Effect waves;waves.type="waterwaves";waves.water.strength=0;waves.water.exponent=.5;
    scene.layers.back().effects={waves,pulse,shine};
    draw();
    both(110,46,tinted);both(290,24,upper);both(160,156,lower);
    check(drawer.last_gpu_effect_passes()==0 && drawer.last_cpu_effect_layers()==1,"Mixed composition fallback retains source and backdrop");

    scene.clearcolor={upper[0]/255.,upper[1]/255.,upper[2]/255.,1};
    scene.cameraX=120;scene.cameraY=45;scene.cameraAngle=23;
    scene.parallax.emplace();scene.parallaxPointer={.5,-.5};
    scene.nodes={{}};
    scene.nodes[0].x=25;scene.nodes[0].y=40;scene.nodes[0].parallaxDepth={1,1};
    auto fullscreen=layer(-1);
    fullscreen.node=0;fullscreen.fullscreenComposition=true;fullscreen.effects={pulse};
    scene.layers={fullscreen};
    draw();
    both(3,3,tinted);both(316,176,tinted);
    check(drawer.last_gpu_effect_passes()==1 && drawer.last_cpu_effect_layers()==0,
          "Fullscreen composition filters all viewport edges as the scene camera moves");
    scene.nodes[0].visible=false;
    draw();
    both(3,3,upper);both(316,176,upper);
    check(drawer.last_gpu_effect_passes()==0,"Hidden fullscreen composition leaves the previous scene intact");

    scene.cameraX=scene.cameraY=scene.cameraAngle=0;
    scene.cameraZoom=2;
    scene.parallax.reset();
    scene.nodes.clear();
    scene.clearcolor={lower[0]/255.,lower[1]/255.,lower[2]/255.,1};
    auto foregroundImage=layer(0);
    foregroundImage.x=130;
    foregroundImage.width=40;
    fullscreen.node=-1;
    scene.layers={foregroundImage,fullscreen};
    draw();
    // The plate spans [60,140) after zooming around x=160. The fullscreen
    // effect filters both the enlarged plate and the edges of the viewport.
    const Pixel tintedClear{11,76,220,255};
    both(59,70,tintedClear);both(60,70,tinted);both(139,70,tinted);both(140,70,tintedClear);
    both(3,3,tintedClear);both(316,176,tintedClear);
    check(drawer.last_gpu_effect_passes()==1 && drawer.last_cpu_effect_layers()==0,
          "Centered camera zoom keeps the capture at viewport size");
    scene.cameraShake=liveshell_camera_shake::Settings{true,12,1,2};
    const auto shake=liveshell_camera_shake::offset(*scene.cameraShake,0);
    const int leftInside=int(std::ceil(60-2*shake[0]-.5));
    draw();
    both(leftInside-1,70,tintedClear);both(leftInside,70,tinted);
    both(3,3,tintedClear);both(316,176,tintedClear);
    check(drawer.last_gpu_effect_passes()==1 && drawer.last_cpu_effect_layers()==0,
          "Camera shake displaces the plate and leaves the fullscreen capture pinned");

    const auto* driver=glGetString(GL_RENDERER);
    check(driver!=nullptr,"OpenGL renderer name");
    std::cout<<"Composition projection, Copy Background row orientation, GPU effects and bounded CPU fallback PASS ("
             <<driver<<")\n";
    check(drawer.cleanup()&&target.cleanup(),"GPU cleanup");
} catch(const std::exception& error) {
    std::cerr<<error.what()<<'\n';return 1;
}
