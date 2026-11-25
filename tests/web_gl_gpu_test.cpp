// Standard Web bundle through the standalone selected GPU frame path. GPL-3.0.
#include "../tools/gpu/selected_scene_renderer.hpp"
#include <algorithm>
#include <cassert>
#include <filesystem>

namespace {
constexpr unsigned width = 320, height = 180;

void check_pixels(const uint8_t* pixels, bool green, bool snapshots) {
    const std::array<uint8_t,4> draw = green ? std::array<uint8_t,4>{0,255,0,255}
                                            : std::array<uint8_t,4>{255,0,0,255};
    for (unsigned y=0; y<height; ++y) for (unsigned x=0; x<width; ++x) {
        std::array<uint8_t,4> expected = y<height/2 ? draw : std::array<uint8_t,4>{0,0,255,255};
        if (x==0 && y==0) expected = {255,255,0,255};
        if (x==0 && y==height-1) expected = {255,0,255,255};
        if (snapshots && y==height-1 && (x==2 || x==4)) expected = {0,255,0,255};
        if (snapshots && y==height-1 && x==3) expected = {255,0,0,255};
        assert(std::equal(expected.begin(),expected.end(),pixels+4*(y*width+x)));
    }
}

} // namespace

int main(int argc,char** argv) {
    assert(argc==3);
    namespace fs=std::filesystem;
    using namespace liveshell_prepared;
    using liveshell_scene_source::Descriptor;
    const auto size=fs::file_size(argv[1]);
    assert(size>12&&size<(32u<<20));
    const Descriptor source{910,static_cast<uint32_t>(size),Descriptor::Web,"webgl2.lsw"};
    const auto snapshot=fs::path(argv[2])/liveshell_scene_source::snapshot_filename(source.id);
    assert(fs::copy_file(argv[1],snapshot));
    liveshell_content::Engine authority;
    std::string error;
    assert(authority.loadSelected(snapshot.string(),error));
    assert(authority.type()=="web"&&authority.webRequiresGPU());
    assert(authority.setWebPlayback(true,30,error)&&authority.setWebPlayback(false,30,error));
    assert(!authority.load(snapshot.string(),error));
    assert(error.find("requires the selected GPU helper")!=std::string::npos);
    assert(authority.webRequiresGPU());

    SelectedSceneRenderer renderer;
    std::array<uint8_t,web_body_bytes> body{};
    encode_web_body(body.data(),1);
    Header request{1,source.id,width,height,0,0,web_body_bytes,0};
    auto present=[&](bool green, std::size_t transfers, std::size_t readbacks, bool snapshots=false) {
        const auto before=renderer.web_canvas_counts();
        const auto result=renderer.render(request,body.data(),body.size(),source,argv[2],error);
        if(result)std::fprintf(stderr,"WebGL2 frame failed: %s\n",error.c_str());
        assert(result==0);
        check_pixels(renderer.pixels(),green,snapshots);
        const auto after=renderer.web_canvas_counts();
        assert(after.webGLTransfers==before.webGLTransfers+transfers);
        assert(after.webGLReadbacks==before.webGLReadbacks+readbacks);
    };
    present(false,1,0);
    ++request.sequence;
    present(false,0,0);
    ++request.sequence;
    request.active_us=100000;
    present(true,1,0);
    ++request.sequence;
    encode_web_body(body.data(),1,{1,30});
    request.active_us=200000;
    present(true,1,0);
    ++request.sequence;
    request.active_us=300000;
    present(true,3,0,true);
    ++request.sequence;
    request.active_us=400000;
    present(true,3,0,true);
    ++request.sequence;
    encode_web_body(body.data(),2);
    request.active_us=0;
    assert(renderer.render(request,body.data(),body.size(),source,argv[2],error)==0);
    check_pixels(renderer.pixels(),false,false);
    const auto reloaded=renderer.web_canvas_counts();
    assert(reloaded.webGLTransfers==1 && reloaded.webGLReadbacks==0);
    assert(renderer.cleanup());
    std::puts("Selected WebGL2 and Canvas2D stacking, shared transfers, indexed draws, reload, pause and metadata checks passed.");
}
