// 2D scene-to-effect texture projection. GPL-3.0.
#pragma once

#include "../../src/liveshell_shine.hpp"
#include <array>
#include <cmath>

namespace liveshell_gpu_scene {

// Invert the top-down UV transform and express it in Y-up clip coordinates.
// The GL matrix is column-major, with depth passed through and w kept at 1.
inline bool makeEffectTextureProjectionInverse(const liveshell_shine::BackdropTransform& transform,
                                                std::array<float, 16>& output) {
    if (!liveshell_shine::valid(transform)) return false;

    const auto& [sceneUx, sceneUy, sceneU0] = transform.u;
    const auto& [sceneVx, sceneVy, sceneV0] = transform.v;
    const double determinant = sceneUx * sceneVy - sceneUy * sceneVx;
    if (determinant == 0) return false;

    const double localUx = sceneVy / determinant;
    const double localUy = -sceneUy / determinant;
    const double localVx = -sceneVx / determinant;
    const double localVy = sceneUx / determinant;
    const double centerU = 0.5 - sceneU0;
    const double centerV = 0.5 - sceneV0;
    const double clipOffsetX = 2 * (localUx * centerU + localUy * centerV) - 1;
    const double clipOffsetY = 1 - 2 * (localVx * centerU + localVy * centerV);

    constexpr double maxCoefficient = 1e6;
    for (const double coefficient : {localUx, localUy, localVx, localVy, clipOffsetX, clipOffsetY}) {
        if (!std::isfinite(coefficient) || std::abs(coefficient) > maxCoefficient) return false;
    }

    output = {
        float(localUx), float(-localVx), 0, 0,
        float(-localUy), float(localVy), 0, 0,
        0, 0, 1, 0,
        float(clipOffsetX), float(clipOffsetY), 0, 1,
    };
    return true;
}

} // namespace liveshell_gpu_scene
