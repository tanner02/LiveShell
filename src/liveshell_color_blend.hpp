// Shared straight-RGB blend modes for normalized scene materials. GPL-3.0.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>

namespace liveshell_color_blend {
using Rgb = std::array<double,3>;

inline constexpr int max_mode = 32;
inline bool valid_mode(int mode) { return mode >= 0 && mode <= max_mode; }
inline double fraction(double x) { return x - std::floor(x); }

inline double lightness(const Rgb& rgb) {
    const auto [low, high] = std::minmax_element(rgb.begin(), rgb.end());
    return (*low + *high) * .5;
}

inline std::array<double,2> hue_saturation(const Rgb& rgb) {
    const auto [low, high] = std::minmax_element(rgb.begin(), rgb.end());
    const double chroma = *high - *low;
    const double sum = *high + *low;
    const double divisor = sum < 1 ? sum : 2 - *high - *low;
    if (chroma == 0 || divisor == 0) return {0,0};
    const auto [r,g,b] = rgb;
    double hue;
    if (r == *high) hue = (g - b) / (6 * chroma);
    else if (g == *high) hue = 1./3 + (b - r) / (6 * chroma);
    else hue = 2./3 + (r - g) / (6 * chroma);
    return {fraction(hue), chroma / divisor};
}

inline Rgb hsl_color(const std::array<double,2>& hs, double light) {
    const double hue = hs[0], saturation = hs[1];
    const double top = light < .5 ? light * (1 + saturation) : light + saturation - light * saturation;
    const double bottom = 2 * light - top;
    const auto channel = [=](double phase) {
        const double wave = std::clamp(2 - std::abs(fraction(hue + phase) * 6 - 2), 0., 1.);
        return bottom + (top - bottom) * wave;
    };
    return {channel(1./3), channel(0), channel(-1./3)};
}

inline double burn(double a, double b) {
    return b == 0 ? 0 : std::max(0., 1 - (1 - a) / b);
}
inline double dodge(double a, double b) {
    return b == 1 ? 1 : std::min(1., a / (1 - b));
}
inline double overlay(double a, double b) {
    return a < .5 ? 2 * a * b : 1 - 2 * (1 - a) * (1 - b);
}
inline double vivid(double a, double b) {
    return b < .5 ? burn(a, 2 * b) : dodge(a, 2 * b - 1);
}
inline double reflect(double a, double b) {
    return b == 1 ? 1 : std::min(1., a * a / (1 - b));
}
inline double channel(int mode, double a, double b) {
    switch (mode) {
    case 1: case 5: return std::min(a,b);
    case 2: return a*b;
    case 3: return burn(a,b);
    case 4: case 20: return std::max(0.,a+b-1);
    case 6: case 10: return std::max(a,b);
    case 7: return 1-(1-a)*(1-b);
    case 8: return dodge(a,b);
    case 9: return std::min(1.,a+b);
    case 11: return overlay(a,b);
    case 12: return b < .5 ? 2*a*b+a*a*(1-2*b) : std::sqrt(a)*(2*b-1)+2*a*(1-b);
    case 13: return overlay(b,a);
    case 14: return vivid(a,b);
    case 15: return b < .5 ? std::max(0.,a+2*b-1) : a+2*b-1;
    case 16: return b < .5 ? std::min(a,2*b) : std::max(a,2*b-1);
    // Vivid Light crosses .5 at a + b = 1. Evaluate that boundary directly
    // so divisions and subtraction cannot flip an exact normalized tie.
    case 17: return b > 0 && a+b >= std::nextafter(1.,0.) ? 1 : 0;
    case 18: return std::abs(a-b);
    case 19: return a+b-2*a*b;
    case 21: return reflect(a,b);
    case 22: return reflect(b,a);
    case 23: return 1-std::abs(a-b);
    case 24: return (a+b)*.5;
    case 25: return 1-std::abs(1-a-b);
    case 32: return a+a*b;
    default: return b;
    }
}

// Mix in straight color space. Clipping belongs to the destination, including
// when Linear Light or additive output feeds a later material pass.
inline Rgb apply(int mode, const Rgb& a, const Rgb& b, double opacity) {
    Rgb result{};
    if (mode == 31) {
        for (std::size_t i=0; i<3; ++i) result[i]=a[i]+b[i]*opacity;
        return result;
    }
    if (mode >= 26 && mode <= 29) {
        auto hs = hue_saturation(a);
        const auto overlayHs = hue_saturation(b);
        if (mode == 26 || mode == 28) hs[0]=overlayHs[0];
        if (mode == 27 || mode == 28) hs[1]=overlayHs[1];
        result=hsl_color(hs,lightness(mode == 29 ? b : a));
    } else if (mode == 30) {
        const double value=*std::max_element(a.begin(),a.end());
        for (std::size_t i=0; i<3; ++i) result[i]=b[i]*value;
    } else {
        for (std::size_t i=0; i<3; ++i) result[i]=channel(mode,a[i],b[i]);
    }
    if (mode == 5 || mode == 10) return result;
    for (std::size_t i=0; i<3; ++i) result[i]=a[i]*(1-opacity)+result[i]*opacity;
    return result;
}
}
