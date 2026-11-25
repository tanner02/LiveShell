// Normalized Gradient Color effect. GPL-3.0.
#pragma once

#include "liveshell_color_blend.hpp"
#include <algorithm>
#include <array>
#include <cmath>

namespace liveshell_gradient_color {
struct Params {
    double amount=1.5,hueSpeed=0,oscillate=0,opacity=1;
    std::array<double,3> color1{1,0,.2},color2{0,0,1};
    int axis=0;
    int blendMode=31; // Authored shader combo: normal, color or unclamped addition.
};

inline bool valid(const Params& p) {
    const auto unit=[](double x){return x>=0 && x<=1;};
    return p.amount>=0 && p.amount<=100 && p.axis>=0 && p.axis<=1 &&
        (p.blendMode==0 || p.blendMode==28 || p.blendMode==31) &&
        unit(p.hueSpeed) && unit(p.oscillate) && unit(p.opacity) &&
        std::all_of(p.color1.begin(),p.color1.end(),unit) &&
        std::all_of(p.color2.begin(),p.color2.end(),unit);
}

struct Clock {
    double oscillation,hueOffset;
};

inline Clock clock(const Params& p,double seconds) {
    constexpr double turn=6.283185307179586476925;
    return {std::sin(std::remainder(seconds*p.oscillate,turn)),std::remainder(seconds*p.hueSpeed,1.)};
}

using liveshell_color_blend::fraction;
using liveshell_color_blend::lightness;
using liveshell_color_blend::hue_saturation;
using liveshell_color_blend::hsl_color;

inline std::array<double,3> gradient(const Params& p,const Clock& time,double u,double v) {
    const double distance=std::pow(p.axis==1?v:u,p.amount)+time.oscillation;
    std::array<double,3> rgb;
    for (int c=0;c<3;++c) rgb[c]=p.color1[c]*(1-distance)+p.color2[c]*distance;
    const double r=rgb[0],g=rgb[1],b=rgb[2],maximum=std::max({r,g,b});
    const double chroma=maximum-std::min({r,g,b});
    constexpr double epsilon=1e-10;
    const double divisor=6*chroma+epsilon;
    double hue;
    if (r>=g && r>=b) hue=g>=b?(g-b)/divisor:1-(b-g)/divisor;
    else if (g>=b) hue=1./3+(b-r)/divisor;
    else hue=2./3+(r-g)/divisor;
    hue=fraction(hue+time.hueOffset);
    // The author can extrapolate RGB outside [0,1] before hue rotation.
    // The single zero denominator has no defined source output.
    const double saturation=maximum==-epsilon?0.:chroma/(maximum+epsilon);
    constexpr std::array<double,3> phase{0,2./3,1./3};
    for (int c=0;c<3;++c) {
        const double wave=std::clamp(std::abs(fraction(hue+phase[c])*6-3)-1,0.,1.);
        rgb[c]=maximum*((1-saturation)+wave*saturation);
    }
    return rgb;
}
} // namespace liveshell_gradient_color
