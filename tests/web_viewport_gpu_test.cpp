// Authored CSS viewport, DOM ordering, and real Matrix Canvas checks. GPL-3.0.
#include "../src/liveshell_content.hpp"
#include "../tools/gpu/web_canvas_renderer.hpp"

#include <array>
#include <cassert>
#include <cstdio>
#include <sys/time.h>

namespace {
constexpr int width=320,height=180;
using Frame=std::array<std::uint8_t,width*height*4>;
using RGB=std::array<int,3>;

RGB blend(RGB underneath,RGB color,double opacity,double radius,double from,double to,double a,double b) {
    const double progress=std::clamp((radius-from)/(to-from),0.,1.);
    const double alpha=std::round((a+(b-a)*progress)*255)/255.*opacity;
    for (std::size_t channel=0;channel<3;++channel)
        underneath[channel]=int(std::round(underneath[channel]+(color[channel]-underneath[channel])*alpha));
    return underneath;
}

RGB expected(int x,int y,int sample,bool onlyCss) {
    const double u=(x+.5)*2/width-1,v=(y+.5)*2/height-1;
    const double radius=std::sqrt((u*u+v*v)/2);
    RGB color=onlyCss?RGB{0,0,0}:RGB{18,94,155};
    if (sample==1 && !onlyCss)
        color=blend(color,{32,24,16},1,radius,.3,.95,.2,.8);
    if (!onlyCss && x<27 && y<19)
        color={21,172,92};
    if (sample!=2)
        color=blend(color,{232,226,195},.63,radius,.4,1,0,.8);
    return color;
}

void verifyFixture(liveshell_web::CanvasRenderer& backend,const char* path,bool onlyCss) {
    liveshell_content::Engine cpu,gpu;
    std::string error;
    assert(cpu.load(path,error));
    assert(gpu.loadWeb(path,backend,error));
    Frame c{},g{};
    for (int sample=0;sample<3;++sample) {
        const auto before=backend.counts().ellipses;
        assert(cpu.render(c.data(),sample*.1,error));
        const bool drawn=gpu.render(g.data(),sample*.1,error);
        if (!drawn) std::fprintf(stderr,"GPU fixture frame %d: %s\n",sample,error.c_str());
        assert(drawn);
        const std::size_t ellipses=sample==2?0:sample==1&&!onlyCss?2:1;
        assert(backend.counts().ellipses-before==ellipses);
        unsigned maxCpu=0,maxGpu=0;
        for (int y=0;y<height;++y) for (int x=0;x<width;++x) {
            const auto colors=expected(x,y,sample,onlyCss);
            const auto at=(std::size_t(y)*width+x)*4;
            for (std::size_t k=0;k<3;++k) {
                maxCpu=std::max(maxCpu,unsigned(std::abs(int(c[at+k])-colors[k])));
                maxGpu=std::max(maxGpu,unsigned(std::abs(int(g[at+k])-colors[k])));
            }
            assert(c[at+3]==255&&g[at+3]==255);
        }
        std::fprintf(stderr,"CSS fixture only_css=%d sample=%d cpu_max=%u gpu_max=%u gpu_ellipses=%zu\n",
            onlyCss,sample,maxCpu,maxGpu,ellipses);
        assert(maxCpu<=1&&maxGpu<=1);
    }
}

void verifyMatrix(liveshell_web::CanvasRenderer& backend,const char* defaultBundle,const char* enabledBundle) {
    liveshell_content::Engine cpuDefault,cpuEnabled,gpuEnabled;
    std::string error;
    assert(cpuDefault.load(defaultBundle,error)&&cpuEnabled.load(enabledBundle,error));
    assert(gpuEnabled.loadWeb(enabledBundle,backend,error));
    Frame c{},g{},old{};
    std::size_t changed=0,checkedBright=0;
    unsigned delta=0;
    for (int sample=0;sample<30;++sample) {
        const double t=sample/30.;
        const auto before=backend.counts().ellipses;
        assert(cpuDefault.render(old.data(),t,error)&&cpuEnabled.render(c.data(),t,error)&&gpuEnabled.render(g.data(),t,error));
        assert(backend.counts().ellipses==before+1);
        for (int y=0;y<height;++y) for(int x=0;x<width;++x) {
            const double u=(x+.5)*2/width-1,v=(y+.5)*2/height-1;
            const double radius=std::sqrt((u*u+v*v)/2);
            const auto at=(std::size_t(y)*width+x)*4;
            const RGB previous{old[at],old[at+1],old[at+2]};
            const auto wanted=blend(previous,{0,0,0},1,radius,.4,1,0,.72);
            for (std::size_t k=0;k<3;++k) {
                assert(std::abs(int(c[at+k])-wanted[k])<=1);
                delta=std::max(delta,unsigned(std::abs(int(g[at+k])-int(c[at+k]))));
                if(radius<=.4)assert(c[at+k]==old[at+k]);
                changed+=c[at+k]!=old[at+k];
                checkedBright+=radius>.4&&old[at+k]>40;
            }
            assert(c[at+3]==old[at+3]&&g[at+3]==old[at+3]);
        }
    }
    std::fprintf(stderr,"Real Matrix CPU/GPU delta=%u channels_changed_by_vignette=%zu lit_outer_channels=%zu\n",
        delta,changed,checkedBright);
    assert(delta<=1&&changed>5000&&checkedBright>500);
}
}

extern "C" int __wrap_gettimeofday(timeval* value,void*) {
    value->tv_sec=1794918896;
    value->tv_usec=0;
    return 0;
}

int main(int argc,char** argv) {
    assert(argc==5);
    liveshell_frame::GpuRenderer target;
    assert(target.begin_frame({1,width,height,0}));
    liveshell_web::CanvasRenderer backend;
    verifyFixture(backend,argv[1],false);
    verifyFixture(backend,argv[2],true);
    verifyMatrix(backend,argv[3],argv[4]);
    assert(backend.cleanup()&&target.cleanup());
    std::puts("Viewport CSS host integration PASS");
}
