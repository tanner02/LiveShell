// Shared SDR color blend equations for sampled scene inputs. GPL-3.0.
#pragma once

namespace liveshell_gpu_scene {
inline constexpr const char* colorBlendFunctions = R"GLSL(
float colorBurn(float base, float tintChannel) {
    return tintChannel == 0. ? 0. : max(1. - (1. - base) / tintChannel, 0.);
}

float colorDodge(float base, float complement) {
    return complement == 0. ? 1. : min(base / complement, 1.);
}

float overlay(float base, float tintChannel) {
    return base < .5 ? 2. * base * tintChannel : 1. - 2. * (1. - base) * (1. - tintChannel);
}

float vividLight(float base, float tintChannel, float complement) {
    return tintChannel < .5 ? colorBurn(base, 2. * tintChannel) : colorDodge(base, 2. * complement);
}

float reflectBlend(float base, float complement) {
    return complement == 0. ? 1. : min(base * base / complement, 1.);
}

float channelBlend(int mode, float base, float tintChannel, float complement) {
    switch (mode) {
    case 1: return min(base, tintChannel);
    case 2: return base * tintChannel;
    case 3: return colorBurn(base, tintChannel);
    case 4:
    case 20: return max(base + tintChannel - 1., 0.);
    case 6: return max(base, tintChannel);
    case 7: return 1. - (1. - base) * (1. - tintChannel);
    case 8: return colorDodge(base, complement);
    case 9: return min(base + tintChannel, 1.);
    case 11: return overlay(base, tintChannel);
    case 12: return tintChannel < .5 ?
        2. * base * tintChannel + base * base * (1. - 2. * tintChannel) :
        sqrt(base) * (2. * tintChannel - 1.) + 2. * base * (1. - tintChannel);
    case 13: return overlay(tintChannel, base);
    case 14: return vividLight(base, tintChannel, complement);
    case 15: return tintChannel < .5 ?
        max(base + 2. * tintChannel - 1., 0.) : base + 2. * tintChannel - 1.;
    case 16: return tintChannel < .5 ? min(base, 2. * tintChannel) : max(base, 2. * tintChannel - 1.);
    case 18: return abs(base - tintChannel);
    case 19: return base + tintChannel - 2. * base * tintChannel;
    case 21: return reflectBlend(base, complement);
    case 22: return reflectBlend(tintChannel, 1. - base);
    case 23: return min(base, tintChannel) - max(base, tintChannel) + 1.;
    case 24: return (base + tintChannel) * .5;
    case 25: return 1. - abs(1. - base - tintChannel);
    default: return tintChannel;
    }
}

vec3 toHsl(vec3 rgb) {
    float low = min(min(rgb.r, rgb.g), rgb.b);
    float high = max(max(rgb.r, rgb.g), rgb.b);
    float chroma = high - low;
    float lightness = (high + low) * .5;
    float divisor = lightness < .5 ? high + low : 2. - high - low;
    if (chroma == 0. || divisor == 0.) return vec3(0., 0., lightness);
    float saturation = chroma / divisor;
    float hue;
    if (rgb.r == high) hue = (rgb.g - rgb.b) / (6. * chroma);
    else if (rgb.g == high) hue = 1. / 3. + (rgb.b - rgb.r) / (6. * chroma);
    else hue = 2. / 3. + (rgb.r - rgb.g) / (6. * chroma);
    return vec3(fract(hue), saturation, lightness);
}

vec3 fromHsl(vec3 hsl) {
    float high = hsl.z < .5 ? hsl.z * (1. + hsl.y) : hsl.z + hsl.y - hsl.z * hsl.y;
    float low = 2. * hsl.z - high;
    vec3 hue = fract(hsl.x + vec3(1. / 3., 0., -1. / 3.));
    vec3 ramps = clamp(2. - abs(6. * hue - 2.), 0., 1.);
    return mix(vec3(low), vec3(high), ramps);
}

vec3 applyTexturedColorBlend(int mode, vec3 base, vec3 source, float weight) {
    if (mode == 5) return min(base, source);
    if (mode == 10) return max(base, source);
    if (mode == 31) return base + source * weight;
    if (mode == 32) return base + base * source * weight;
    vec3 blended;
    if (mode == 17) {
        blended = step(vec3(1.), base + source) * sign(source);
    } else if (mode == 30) {
        blended = max(max(base.r, base.g), base.b) * source;
    } else if (mode >= 26 && mode <= 29) {
        vec3 baseHsl = toHsl(base), sourceHsl = toHsl(source);
        if (mode == 26 || mode == 28) baseHsl.x = sourceHsl.x;
        if (mode == 27 || mode == 28) baseHsl.y = sourceHsl.y;
        if (mode == 29) baseHsl.z = sourceHsl.z;
        blended = fromHsl(baseHsl);
    } else {
        vec3 complement = 1. - source;
        blended = vec3(channelBlend(mode, base.r, source.r, complement.r),
                       channelBlend(mode, base.g, source.g, complement.g),
                       channelBlend(mode, base.b, source.b, complement.b));
    }
    return mix(base, blended, weight);
}
)GLSL";
}
