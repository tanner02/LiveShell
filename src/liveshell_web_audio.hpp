// Stereo Web wallpaper spectrum in listener order. GPL-3.0.
#pragma once
#include <algorithm>
#include <array>

namespace liveshell_web_audio {
using Spectrum = std::array<float,128>;

inline bool valid(const Spectrum& spectrum) noexcept {
    return std::all_of(spectrum.begin(),spectrum.end(),[](float sample){return sample>=0&&sample<=1;});
}
} // namespace liveshell_web_audio
