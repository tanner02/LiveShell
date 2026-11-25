#include "../tools/gpu/scene_shake_field.hpp"

#include <cassert>

int main() {
    namespace field = liveshell_shake_field;
    liveshell_canvas::Canvas flow(3, 2);
    for (std::size_t at = 0; at < flow.pixels.size(); at += 4) {
        flow.pixels[at] = std::uint8_t(at * 7);
        flow.pixels[at + 1] = std::uint8_t(255 - at * 9);
    }
    liveshell_canvas::Canvas phase(2, 2);
    phase.pixels[0] = 31;
    phase.pixels[4] = 210;
    phase.pixels[8] = 210;
    phase.pixels[12] = 31;
    std::unique_ptr<field::Coefficient[]> coefficients;
    std::vector<double> values;

    const std::array<double, 2> scale{1.25, 1.5};
    constexpr int width = 5, height = 4;
    assert(field::build_indexed(width, height, flow, phase, scale, coefficients, values));
    assert(values.size() > 2 && values.size() < width * height);
    std::size_t nextIndex = 0;
    for (int y = 0; y < height; ++y) for (int x = 0; x < width; ++x) {
        const double u = ((x + .5) / width) * scale[0];
        const double v = ((y + .5) / height) * scale[1];
        const auto flowSample = liveshell_layers::detail::sample(flow.pixels.data(), flow.width, flow.height, u, v);
        const auto phaseSample = liveshell_layers::detail::sample(phase.pixels.data(), phase.width, phase.height, u, v);
        const auto& coefficient = coefficients[std::size_t(y) * width + x];
        const auto index = static_cast<std::size_t>(coefficient[2]);
        assert(coefficient[0] == static_cast<float>((flowSample[0] - .498) * 2));
        assert(coefficient[1] == static_cast<float>((flowSample[1] - .498) * 2));
        assert(static_cast<float>(index) == coefficient[2] && coefficient[3] == 0.f);
        assert(index <= nextIndex && values.at(index) == phaseSample[0]);
        if (index == nextIndex) ++nextIndex;
    }
    assert(nextIndex == values.size());

    const auto* originalCoefficients = coefficients.get();
    const auto originalValues = values;
    assert(!field::build_indexed(field::max_dimension + 1, 1, flow, phase, scale, coefficients, values));
    assert(!field::build_indexed(width, height, flow, phase, {0, 1}, coefficients, values));
    const liveshell_canvas::Canvas empty(0, 0);
    assert(!field::build_indexed(width, height, flow, empty, scale, coefficients, values));

    // Bilinear sampling creates many exact reds from four input bytes.
    phase.pixels[0] = 3;
    phase.pixels[4] = 251;
    phase.pixels[8] = 127;
    phase.pixels[12] = 191;
    assert(!field::build_indexed(640, 640, flow, phase, {.79, .83}, coefficients, values));
    assert(coefficients.get() == originalCoefficients && values == originalValues);
}
