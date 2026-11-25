#include "../src/liveshell_waterripple.hpp"
#include <cassert>
#include <limits>

namespace ripple = liveshell_waterripple;
using liveshell_homography2d::Matrix;

static bool near(double actual, double expected) {
    return std::abs(actual - expected) < 1e-12;
}

int main() {
    ripple::Params params;
    params.scale = 2;
    params.ratio = .5;
    params.animationSpeed = .5;
    params.scrollSpeed = .5;
    params.strength = .5;
    Matrix inverse;
    assert(ripple::prepare(params, inverse));
    auto frame = ripple::frame(params, 12, 8, .25);
    assert(near(frame.scale[0], 3) && near(frame.scale[1], 1));
    assert(near(frame.first[0], .1875) && near(frame.first[1], .125));
    assert(near(frame.second[0], -.1875) && near(frame.second[1], 0));
    params.reverseScroll = true;
    frame = ripple::frame(params, 12, 8, .25);
    assert(near(frame.first[1], 0) && near(frame.second[1], -.125));
    int samples = 0;
    const auto normals = [&](double x, double y) {
        ++samples;
        if (samples == 1) {
            assert(near(x, 1.6875) && near(y, .25));
            return ripple::Color{.9, .5, .6, 0};
        }
        assert(near(x, 1.5 * 1.333 - .1875) && near(y, .25 * 1.333 - .125));
        return ripple::Color{.5, .1, .1, 1};
    };
    const auto source = [](double u, double v) { return ripple::Color{u, v, .3, .4}; };
    const double unit = .8 / std::sqrt(1.32);
    const auto displaced = ripple::sample(params, frame, inverse, .5, .25, .5, normals, source);
    assert(near(displaced[0], .5 + .125 * unit) && near(displaced[1], .25 - .125 * unit));
    assert(displaced[2] == .3 && displaced[3] == .4 && samples == 2);
    const auto masked = ripple::sample(params, frame, inverse, .5, .25, 0, normals, source);
    assert(masked == source(.5, .25) && samples == 2);
    params.specular = true;
    params.specularPower = 2;
    params.specularStrength = .75;
    params.specularColor = {1, .5, 0};
    samples = 0;
    const auto lit = ripple::sample(params, frame, inverse, .5, .25, 0, normals, source);
    const double highlight = unit * unit * .75 * .4;
    assert(near(lit[0], .5 + highlight) && near(lit[1], .25 + .5 * highlight));
    assert(lit[2] == .3 && lit[3] == .4);
    const auto large = ripple::frame(params, 12, 8, std::numeric_limits<double>::max());
    assert(std::abs(large.first[0]) <= .5 && std::abs(large.second[1]) <= .5);
    params.perspective = true;
    assert(ripple::prepare(params, inverse));
    params.points.fill({0, 0});
    assert(!ripple::prepare(params, inverse));
    params.perspective = false;
    params.ratio = std::numeric_limits<double>::infinity();
    assert(!ripple::prepare(params, inverse));
}
