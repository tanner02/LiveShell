#include "../src/liveshell_waterflow.hpp"

#include <cassert>
#include <limits>

namespace waterflow = liveshell_waterflow;

template<std::size_t N>
static void expectNear(const std::array<double, N>& actual, const std::array<double, N>& expected) {
    for (std::size_t i = 0; i < N; ++i) assert(std::abs(actual[i] - expected[i]) < 1e-12);
}

static void frameChecks() {
    waterflow::Params params;
    assert(params.speed == 1 && params.strength == 1 && params.phaseScale == 2 && params.feather == .4);
    expectNear(waterflow::frame(params, 0).cycles, {-.5, 0, -.25, .25});
    expectNear(waterflow::frame(params, 0).blend, {1, .5});

    params.speed = 2;
    params.feather = .5;
    const auto first = waterflow::frame(params, .0625);
    expectNear(first.cycles, {-.375, .125, -.125, .375});
    expectNear(first.blend, {27.0 / 32, 5.0 / 32});
    params.linearBlend = true;
    expectNear(waterflow::frame(params, .0625).blend, {.75, .25});
    params.linearBlend = false;
    expectNear(waterflow::frame(params, .5625).cycles, first.cycles);
    expectNear(waterflow::frame(params, -.4375).cycles, first.cycles);
    expectNear(waterflow::frame(params, -.0625).cycles, {.375, -.125, -.375, .125});
    expectNear(waterflow::frame(params, -.0625).blend, {27.0 / 32, 27.0 / 32});
    params.speed = -2;
    expectNear(waterflow::frame(params, -.0625).cycles, first.cycles);

    params.feather = .25;
    expectNear(waterflow::frame(params, -.0625).blend, {1, 0});
    params.speed = 1e9;
    const double lastTime = std::numeric_limits<double>::max();
    for (double seconds : {lastTime, -lastTime}) {
        const auto extreme = waterflow::frame(params, seconds);
        for (double cycle : extreme.cycles) assert(cycle >= -.5 && cycle <= .5);
        for (double blend : extreme.blend) assert(blend >= 0 && blend <= 1);
        assert(std::abs(extreme.cycles[0] - extreme.cycles[2]) >= .25 - 1e-12);
    }
    params.speed = 0;
    expectNear(waterflow::frame(params, lastTime).cycles, {-.5, 0, -.25, .25});
}

static void sampleChecks() {
    const auto source = [](double u, double v) -> std::array<double, 4> {
        return {u * u, v * v, u * v, .2 + u * u + v * v};
    };
    waterflow::Params params;
    params.feather = .5;
    params.strength = 2;
    const auto clock = waterflow::frame(params, .125);

    // RG decodes to (.6, -.8) with a length of one, so the center carries zero weight.
    // The four UVs are (.355,.61), (.415,.53), (.385,.57), (.445,.49).
    // Feather gives 27/32 and 5/32; phase .35 selects 5/32 of the second pair.
    // The independent result uses those four UVs with weights (135,729,135,25)/1024.
    expectNear(waterflow::sample(params, clock, .4, .55, .798, .098, .35, source),
               {.1636, .297728125, .219389453125, .661328125});
    // The packaged graph uses weights (27,81,15,5)/128 across the same UVs.
    params.linearBlend = true;
    expectNear(waterflow::sample(params, waterflow::frame(params, .125), .4, .55, .798, .098, .35, source),
               {.160675, .3037, .2191, .664375});
    params.linearBlend = false;
    // Signed strength reverses each offset and preserves the time/phase weights.
    params.strength = -2;
    expectNear(waterflow::sample(params, clock, .4, .55, .798, .098, .35, source),
               {.1574125, .309071875, .219260546875, .666484375});

    params = {};
    const auto start = waterflow::frame(params, 0);
    expectNear(waterflow::sample(params, start, .4, .55, .498, .498, 1, source), source(.4, .55));
    expectNear(waterflow::sample(params, start, .4, .55, .998, .998, 0, source), source(.4, .55));
    // With phase one, the second pair averages opposite .025 offsets in both axes.
    // The shader extrapolates around the center by sqrt(2) for this RG value.
    const auto extrapolated = waterflow::sample(params, start, .4, .55, .998, .998, 1, source);
    const double delta = .000625 * std::sqrt(2.0);
    expectNear(extrapolated, {.16 + delta, .3025 + delta, .22 + delta, .6625 + 2 * delta});

    params.strength = 0;
    expectNear(waterflow::sample(params, start, .4, .55, .998, .998, 1, source), source(.4, .55));
}

static void validationChecks() {
    waterflow::Params params;
    assert(waterflow::prepare(params));
    params.speed = -1;
    params.strength = 9;
    params.phaseScale = .1;
    assert(waterflow::prepare(params));
    params.strength = -.05;
    assert(waterflow::prepare(params));

    const double nan = std::numeric_limits<double>::quiet_NaN();
    const double infinity = std::numeric_limits<double>::infinity();
    for (auto field : {&waterflow::Params::speed, &waterflow::Params::strength,
                       &waterflow::Params::phaseScale, &waterflow::Params::feather}) {
        for (double value : {nan, infinity, -infinity, 1e10}) {
            auto invalid = params;
            invalid.*field = value;
            assert(!waterflow::prepare(invalid));
        }
    }
    params.phaseScale = -1;
    assert(!waterflow::prepare(params));
    params.phaseScale = 0;
    assert(waterflow::prepare(params));
    for (double feather : {0.0, .09, .51}) {
        params.feather = feather;
        assert(!waterflow::prepare(params));
    }
}

int main() {
    frameChecks();
    sampleChecks();
    validationChecks();
}
