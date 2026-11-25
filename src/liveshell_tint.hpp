// Stock Tint material stage. GPL-3.0.
#pragma once
#include "liveshell_color_blend.hpp"

namespace liveshell_tint {
struct Params {
    int blendMode = 30;
    std::array<double,3> color{1,0,0};
    double opacity = 1;
    bool opaqueNormal = true;
};

inline bool valid(const Params& p) {
    const auto unit=[](double n){return n>=0 && n<=1;};
    return liveshell_color_blend::valid_mode(p.blendMode) && unit(p.opacity) &&
        std::all_of(p.color.begin(),p.color.end(),unit);
}

inline std::array<double,4> apply(const Params& p,const std::array<double,4>& source,double coverage) {
    const auto rgb=liveshell_color_blend::apply(p.blendMode,{source[0],source[1],source[2]},p.color,p.opacity*coverage);
    return {rgb[0],rgb[1],rgb[2],p.opaqueNormal&&p.blendMode==0?1.:source[3]};
}
}
