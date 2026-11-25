#include "../tools/gpu/scene_shader_projection.hpp"
#include <cassert>
#include <limits>

using liveshell_gpu_scene::makeEffectTextureProjectionInverse;
using liveshell_shine::BackdropTransform;

static void checkUv(const BackdropTransform& transform, double localU, double localV) {
    const double sceneU = transform.u[0] * localU + transform.u[1] * localV + transform.u[2];
    const double sceneV = transform.v[0] * localU + transform.v[1] * localV + transform.v[2];
    std::array<float, 16> inverse{};
    assert(makeEffectTextureProjectionInverse(transform, inverse));

    const double clipX = 2 * sceneU - 1;
    const double clipY = 1 - 2 * sceneV;
    for (double clipZ : {0.0, 0.75}) {
        const double x = inverse[0] * clipX + inverse[4] * clipY + inverse[8] * clipZ + inverse[12];
        const double y = inverse[1] * clipX + inverse[5] * clipY + inverse[9] * clipZ + inverse[13];
        const double w = inverse[3] * clipX + inverse[7] * clipY + inverse[11] * clipZ + inverse[15];
        assert(w == 1);
        assert(std::abs((1 + x / w) / 2 - localU) < 1e-6);
        assert(std::abs((1 - y / w) / 2 - localV) < 1e-6);
    }
}

int main() {
    const BackdropTransform transforms[]{
        {},
        {{1, 0, .21}, {0, 1, -.14}},
        {{-.65, 0, .72}, {0, .31, .18}},
        {{0, -.38, .72}, {.66, 0, .11}},
        {{.63, -.11, .16}, {.44, .18, .22}},
    };
    for (const auto& transform : transforms) {
        checkUv(transform, .5, .5);
        checkUv(transform, .18, .72);
        checkUv(transform, -.12, 1.42);
    }

    const double infinity = std::numeric_limits<double>::infinity();
    const BackdropTransform rejected[]{
        {{1, 2, 0}, {2, 4, 0}},
        {{1e-7, 0, .5}, {0, 1, 0}},
        {{.5, 0, 1e6}, {0, 1, 0}},
        {{1, 0, 1e7}, {0, 1, 0}},
        {{infinity, 0, 0}, {0, 1, 0}},
    };
    std::array<float, 16> unchanged{};
    unchanged.fill(42);
    auto output = unchanged;
    for (const auto& transform : rejected) {
        assert(!makeEffectTextureProjectionInverse(transform, output));
        assert(output == unchanged);
    }
}
