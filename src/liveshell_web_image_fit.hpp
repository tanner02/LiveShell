// Centered background image geometry for the Web runtime. GPL-3.0.
#pragma once
#include <algorithm>
#include <array>

namespace liveshell_web {

enum class BackgroundFit { Cover, Contain, Stretch };

// Dimensions must be positive. Returns the source rectangle in backing pixels
// followed by the destination rectangle, both in x, y, width, height order.
inline std::array<double, 8> backgroundImageDraw(int backingW, int backingH,
    int naturalW, int naturalH, double outputW, double outputH, BackgroundFit fit) {
    const double sourceWidth = backingW, sourceHeight = backingH;
    const double targetWidth = outputW, targetHeight = outputH;
    if (fit == BackgroundFit::Stretch) {
        return {0, 0, sourceWidth, sourceHeight, 0, 0, targetWidth, targetHeight};
    }

    const double targetToImageAspect = (targetWidth * naturalH) / (targetHeight * naturalW);
    if (fit == BackgroundFit::Cover) {
        const double cropWidth = sourceWidth * std::min(1.0, targetToImageAspect);
        const double cropHeight = sourceHeight * std::min(1.0, 1.0 / targetToImageAspect);
        return {(sourceWidth - cropWidth) / 2, (sourceHeight - cropHeight) / 2,
            cropWidth, cropHeight, 0, 0, targetWidth, targetHeight};
    }

    const double drawWidth = targetWidth * std::min(1.0, 1.0 / targetToImageAspect);
    const double drawHeight = targetHeight * std::min(1.0, targetToImageAspect);
    return {0, 0, sourceWidth, sourceHeight, (targetWidth - drawWidth) / 2,
        (targetHeight - drawHeight) / 2, drawWidth, drawHeight};
}

} // namespace liveshell_web
