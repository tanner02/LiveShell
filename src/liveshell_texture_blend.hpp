// Normalized stock single-texture Blend material. GPL-3.0.
#pragma once
#include "liveshell_color_blend.hpp"

namespace liveshell_texture_blend {
struct Params {
    int blendMode = 2;
    double multiply = 1;
};

inline bool valid(const Params& p) {
    return liveshell_color_blend::valid_mode(p.blendMode) && p.multiply >= 0 && p.multiply <= 2;
}

inline std::array<double,4> apply(const Params& p,const std::array<double,4>& source,
                                  const std::array<double,4>& texture) {
    const auto rgb=liveshell_color_blend::apply(p.blendMode,{source[0],source[1],source[2]},
        {texture[0],texture[1],texture[2]},texture[3]*p.multiply);
    return {rgb[0],rgb[1],rgb[2],source[3]};
}
}
