// Orthographic camera shake in authored scene pixels. GPL-3.0.
#pragma once
#include "liveshell_shake.hpp"
#include <array>
#include <cmath>

namespace liveshell_camera_shake {
struct Settings {
    bool enabled=false;
    double amplitude=.5,roughness=1,speed=3;
};

inline bool valid(const Settings& settings) noexcept {
    return settings.amplitude>=0&&settings.amplitude<=1e6&&
        settings.roughness>=0&&settings.roughness<=16&&
        settings.speed>=0&&settings.speed<=1000;
}

inline std::array<double,2> offset(const Settings& settings,double seconds) noexcept {
    if(!settings.enabled||!valid(settings)||settings.amplitude==0||settings.speed==0||
       !std::isfinite(seconds))return {};

    const auto phase=[&](long double frequency) {
        return liveshell_shake::reducedTime(seconds,settings.speed*frequency);
    };
    const long double slow=phase(1),drift=phase(-.731L)+.9L;
    const long double fast=phase(2.713L)+1.4L,flutter=phase(-4.193L)+2.2L;
    const long double roughMix=settings.roughness/(1.L+settings.roughness);
    // Mixing unit vectors keeps the translation within the authored amplitude.
    const long double x=(1-roughMix)*(.65L*std::cos(slow)+.35L*std::cos(drift))+
        roughMix*(.7L*std::cos(fast)+.3L*std::cos(flutter));
    const long double y=(1-roughMix)*(.65L*std::sin(slow)+.35L*std::sin(drift))+
        roughMix*(.7L*std::sin(fast)+.3L*std::sin(flutter));
    return {static_cast<double>(settings.amplitude*x),static_cast<double>(settings.amplitude*y)};
}
} // namespace liveshell_camera_shake
