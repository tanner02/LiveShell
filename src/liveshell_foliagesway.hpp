// Normalized unmasked UV foliage sway. GPL-3.0.
#pragma once
#include <array>
#include <cmath>

namespace liveshell_foliagesway {
struct Params {
    double strength = 1, speed = 1, phase = 1, power = 1;
    double ratio = 1, direction = 0, noiseScale = 0;

    bool operator==(const Params& other) const {
        return strength == other.strength && speed == other.speed && phase == other.phase &&
               power == other.power && ratio == other.ratio && direction == other.direction &&
               noiseScale == other.noiseScale;
    }
};

inline bool valid(const Params& p) {
    return p.strength >= 0 && p.strength <= 4 && p.speed >= -64 && p.speed <= 64 &&
           p.phase >= -16 && p.phase <= 16 && p.power >= 0 && p.power <= 16 &&
           p.ratio >= .01 && p.ratio <= 64 && p.direction >= -64 && p.direction <= 64 &&
           p.noiseScale >= 0 && p.noiseScale <= 16;
}

struct Frame {
    double cosine, sine, axisX, axisY, amplitude;
    std::array<double,4> waves, crossWaves;
};

inline constexpr double turn = 6.2831853071795864769;

inline Frame frame(const Params& p,int sourceWidth,int sourceHeight,double seconds) {
    const double aspect = double(sourceWidth)/sourceHeight*p.ratio;
    const double cosine = std::cos(p.direction), sine = std::sin(p.direction);
    Frame result{cosine,sine,cosine/aspect-sine*aspect,sine/aspect+cosine*aspect,
                 p.strength*p.strength*.005,{},{}};
    const double clock = p.speed*seconds;
    constexpr std::array<double,4> first{1.,-.16161616,.0083333,-.00019841};
    constexpr std::array<double,4> second{-.5,.041666666,-.0013888889,.000024801587};
    for (std::size_t i=0;i<first.size();++i) {
        result.waves[i] = std::remainder(clock*first[i],turn);
        result.crossWaves[i] = std::remainder(.4+clock*second[i],turn);
    }
    return result;
}

inline std::array<double,2> displacement(const Params& p,const Frame& f,double u,double v,double green) {
    const double phase = (green*turn+(u*f.cosine-v*f.sine)*10+(u*f.sine+v*f.cosine)*5)*p.phase;
    const auto signed_power = [&](double angle) {
        const double value = std::sin(angle);
        return value == 0 ? 0. : std::copysign(std::pow(std::abs(value),p.power),value);
    };
    double sumX=0,sumY=0;
    for (std::size_t i=0;i<f.waves.size();++i) {
        sumX+=signed_power(phase+f.waves[i]);
        sumY+=signed_power(phase+f.crossWaves[i]);
    }
    return {sumX*f.axisX*f.amplitude,sumY*f.axisY*f.amplitude};
}
} // namespace liveshell_foliagesway
