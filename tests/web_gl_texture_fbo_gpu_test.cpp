// Standard Web bundle through the standalone selected GPU path. GPL-3.0.
#include "../tools/gpu/selected_scene_renderer.hpp"
#include <algorithm>
#include <array>
#include <cassert>
#include <cstdio>
#include <filesystem>
#include <time.h>

// Link with -Wl,--wrap=clock_gettime and define LIVESHELL_WEBGL_TEST_CLOCK
// to measure GPU correctness independently of Mesa's cold shader JIT time.
#ifdef LIVESHELL_WEBGL_TEST_CLOCK
namespace {
thread_local bool mrt_budget_clock = false;
thread_local long mrt_budget_nanoseconds = 0;
}
extern "C" int __real_clock_gettime(clockid_t, timespec*);
extern "C" int __wrap_clock_gettime(clockid_t clock, timespec* result) {
    if (mrt_budget_clock && clock == CLOCK_THREAD_CPUTIME_ID) {
        result->tv_sec = 0;
        mrt_budget_nanoseconds += 1000;
        result->tv_nsec = mrt_budget_nanoseconds;
        return 0;
    }
    return __real_clock_gettime(clock, result);
}
#endif

int main(int argc, char** argv) {
    assert(argc == 3);
    namespace fs = std::filesystem;
    using namespace liveshell_prepared;
    using liveshell_scene_source::Descriptor;
    using Pixel = std::array<std::uint8_t, 4>;
    constexpr std::uint16_t width = 320, height = 180;
    const auto bytes = fs::file_size(argv[1]);
    assert(bytes > 12 && bytes <= (32u << 20));
    const Descriptor source{911, static_cast<std::uint32_t>(bytes), Descriptor::Web, "webgl2-texture-fbo.lsw"};
    const auto snapshot = fs::path(argv[2]) / liveshell_scene_source::snapshot_filename(source.id);
    assert(fs::copy_file(argv[1], snapshot));

    liveshell_content::Engine authority;
    std::string error;
    assert(authority.loadSelected(snapshot.string(), error));
    assert(authority.type() == "web" && authority.webRequiresGPU());

    SelectedSceneRenderer renderer;
    std::array<std::uint8_t, web_body_bytes> body{};
    encode_web_body(body.data(), 1);
    Header request{0, source.id, width, height, 0, 0, web_body_bytes, 0};
    const auto present = [&](std::uint64_t active_us, const Pixel& marker, bool mrt = false) {
        ++request.sequence;
        request.active_us = active_us;
#ifdef LIVESHELL_WEBGL_TEST_CLOCK
        mrt_budget_nanoseconds = 0;
        mrt_budget_clock = active_us >= 300000;
#endif
        const auto result = renderer.render(request, body.data(), body.size(), source, argv[2], error);
#ifdef LIVESHELL_WEBGL_TEST_CLOCK
        mrt_budget_clock = false;
#endif
        if (result) std::fprintf(stderr, "WebGL2 framebuffer sample %llu failed: %s\n",
            static_cast<unsigned long long>(active_us), error.c_str());
        assert(result == 0 && renderer.pixels());
        const auto* rgba = renderer.pixels();
        constexpr Pixel topLeft{0, 0, 255, 255}, topRight{0, 255, 255, 255};
        constexpr Pixel bottomLeft{255, 0, 0, 255}, bottomRight{0, 255, 0, 255};
        for (unsigned y = 0; y < height; ++y) for (unsigned x = 0; x < width; ++x) {
            const Pixel& expected = mrt || (x == 0 && y == 0) ? marker :
                y < height / 2 ? (x < width / 2 ? topLeft : topRight) :
                (x < width / 2 ? bottomLeft : bottomRight);
            const auto* pixel = rgba + (y * width + x) * 4;
            if (!std::equal(expected.begin(), expected.end(), pixel)) {
                std::fprintf(stderr, "Pixel (%u, %u) at %llu: got %u,%u,%u,%u expected %u,%u,%u,%u\n",
                    x, y, static_cast<unsigned long long>(active_us), pixel[0], pixel[1], pixel[2], pixel[3],
                    expected[0], expected[1], expected[2], expected[3]);
                assert(false);
            }
        }
    };
    present(0, {255, 255, 255, 255});
    present(100000, {255, 255, 0, 255});
    present(200000, {255, 0, 255, 255});
    for (std::uint64_t active_us = 300000; active_us < 1000000; active_us += 100000)
        present(active_us, {255, 0, 255, 255});
    present(1000000, {255, 255, 255, 255}, true);
    assert(renderer.cleanup());
    std::puts("WebGL2 texture upload, framebuffer routing, float and integer multiple render targets passed.");
}
