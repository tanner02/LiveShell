#pragma once
#include "liveshell_particle_pointer.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

// Authored particle simulation independent of renderer and wall clock.
namespace liveshell_particle2d {
inline constexpr std::uint32_t micros_per_second = 1000000;
inline constexpr std::uint32_t min_exact_trail_rate = 2001;
inline constexpr std::uint32_t max_exact_trail_rate = 30000;
inline constexpr std::size_t legacy_max_particles = 64;
inline constexpr std::size_t max_particles = 256;
inline constexpr std::size_t max_dense_particles = 512;
inline constexpr std::size_t max_dense_trail_particles = 1024;
inline constexpr std::size_t max_large_vortex_particles = 1024;
inline constexpr std::size_t max_analytical_particles = 1280;
inline constexpr std::size_t max_large_analytical_trail_particles = 4096;
inline constexpr double max_alpha_gain = 16;
inline constexpr std::size_t previous_scene_particles = 512;
inline constexpr std::size_t previous_aggregate_scene_particles = 768;
inline constexpr std::size_t previous_prepared_particles = 2048;
inline constexpr std::size_t previous_large_scene_particles = 4096;
inline constexpr std::size_t max_prepared_particles = 8192;
inline constexpr std::size_t max_atlas_frames = 128;
inline constexpr double legacy_max_trail_length = 64;
inline constexpr double max_trail_length = 1024;
inline constexpr double max_motion_parameter = 10000;
inline constexpr double tau = 6.2831853071795864769;
inline constexpr std::size_t max_additional_size_changes = 3;
inline constexpr std::size_t max_control_forces = 4;
inline constexpr double max_overbright = 16;
inline constexpr double max_refraction_amount = 2;
inline constexpr std::size_t max_turbulence_ticks = 32768;
inline constexpr std::size_t max_cached_motion_ticks = 131072;
inline constexpr std::size_t max_scene_replay_ticks = 49152;
inline constexpr std::size_t max_scene_motion_ticks = 147456;
inline constexpr std::size_t max_large_vortex_ticks = 1'000'000;
inline constexpr std::size_t max_rope_points = 4096;
inline constexpr std::uint64_t max_emitter_time_us = UINT64_C(1000000000000000);
inline constexpr std::uint32_t max_lifetime_us = 120'000'000;
inline constexpr double max_radial_axis = 4;

inline bool validSheetOrigin(const std::array<double,2>& uv) {
    return std::all_of(uv.begin(),uv.end(),[](double x){return x>=0&&x<=2;});
}
inline bool validSheetExtent(const std::array<double,2>& extent) {
    return std::all_of(extent.begin(),extent.end(),[](double x){return x>0&&x<=1;});
}
struct Sheet {
    std::vector<std::array<double,2>> origins;
    std::array<double,2> extent{};
    bool repeat = false;
};
struct Atlas {
    bool sequence = false;
    std::vector<int> frames;
    bool border = false;
    bool blendFrames = true;
    double sequenceMultiplier = 1;
    std::optional<Sheet> sheet=std::nullopt;
};

struct AtlasSample { std::size_t first, next; double weight; };

struct Range2 { std::array<double, 2> min, max; };
struct Range3 { std::array<double, 3> min, max; };
struct Range1 { double min, max; };

struct RadialEmission {
    Range1 speed{0, 0};
    std::array<double, 2> sign{};
};

struct CircleSequence {
    std::uint32_t count = 1;
    Range1 bounds{0, 1};
    Range2 speed{};
};

struct Oscillator {
    Range1 frequency{0, 0}, scale{0, 0}, phase{0, 0};
};

struct PositionOscillator : Oscillator {
    std::array<double, 2> mask{1, 1};
};

struct AngularMotion {
    Range1 velocity{0, 0};
    double acceleration = 0, drag = 0;
};
struct SpriteTilt {
    Range2 rotation{}, velocity{};
    std::array<double, 2> acceleration{};
    double drag = 0;
};

struct Turbulence {
    Range1 speed{0, 0}, phase{0, 0};
    double scale = 0, timeScale = 0;
    std::array<double, 2> mask{1, 1};
};

struct TurbulentVelocity {
    Range1 speed{0, 0}, phase{0, 0};
    double scale = 1, timeScale = 1, offset = 0;
    std::array<double, 2> forward{0, 1};
};

struct Refraction {
    int normalAsset = -1;
    double amount = 0;
    bool valid() const {
        return normalAsset < 0 ? normalAsset == -1 && amount == 0 : std::abs(amount) <= max_refraction_amount;
    }
};

struct Trail {
    double length = 0, minLength = 0, maxLength = 0;
};

struct Rope {
    double trailSeconds = 0, uvScale = 1;
    unsigned segments = 4, subdivision = 1;
    bool scroll = false, smooth = false, fadeAlpha = false, fadeSize = false, repeat = false;
};

enum class ControlSpace { Local, World, Pointer };
struct ControlPoint {
    ControlSpace space = ControlSpace::Local;
    std::array<double, 2> offset{};
};
struct ControlForce {
    ControlPoint target;
    std::array<double, 2> origin{};
    double strength = 0, distance = 0;
    bool afterOscillation = false;
};

struct Vortex {
    ControlPoint target{};
    std::array<double, 2> offset{}, distance{}, speed{};
    double centerForce = 0;
};
struct ControlContext {
    const liveshell_particle_pointer::Trace* trace = nullptr;
    std::array<double, 2> sceneSize{}, origin{}, inverseScale{};
    std::array<double, 2> worldCenter{};
    double cosine = 1, sine = 0;
    double cameraCosine = 1, cameraSine = 0;
    std::uint64_t sceneStartUs = 0, warmupUs = 0;
    double cameraZoom = 1;
};

template<std::size_t N>
struct LifetimeChange {
    double startTime = 0, endTime = 1;
    std::array<double, N> startValue{}, endValue{};

    double fraction(double age) const noexcept {
        if (age <= startTime) return 0;
        if (age >= endTime) return 1;
        return (age - startTime) / (endTime - startTime);
    }
    double value(std::size_t channel, double t) const noexcept {
        return startValue[channel] + (endValue[channel] - startValue[channel]) * t;
    }
    bool valid(double maximum) const noexcept {
        if (!(startTime >= 0 && startTime <= 1 && endTime >= startTime && endTime <= 4)) return false;
        for (std::size_t i = 0; i < N; ++i)
            if (!(startValue[i] >= 0 && startValue[i] <= maximum && endValue[i] >= 0 && endValue[i] <= maximum))
                return false;
        return true;
    }
};

struct Perspective {
    Range1 position{},velocity{};
    std::array<double, 3> inset{};
    double gravity=0,radialAxis=0,radialSign=0;
    double origin=0,scale=1,fov=50,near=0.01,far=10000;
    double positionWaveDepth=0;
};
struct LegacyAppearance {
    std::array<std::array<double, 3>, 2> palette{};
    double radialAxis=0;
};
struct InstanceControls {
    std::optional<double> size;
    std::optional<std::array<double,3>> colorn;
    std::optional<double> rate, lifetime;
    bool timed() const noexcept { return rate.has_value()||lifetime.has_value(); }
};

struct Emitter {
    std::uint64_t seed = 1, start_us = 0;
    std::uint64_t delay_us = 0, duration_us = 0;
    std::uint32_t period_us = 1000000;
    std::uint32_t rate_hz = 0; // If set, period_us is a conservative spacing for motion admission.
    std::uint32_t lifetime_min_us = 3000000, lifetime_max_us = 5000000;
    std::uint32_t fade_in_us = 500000, fade_out_us = 0;
    Range2 box {{0, 0}, {0, 0}};
    Range2 velocity {{0, 0}, {0, 0}};
    std::array<double, 2> gravity {};
    double drag = 0;
    Range2 size {{1, 1}, {1, 1}};
    Range3 color {{1, 1, 1}, {1, 1, 1}};
    Range1 alpha {1, 1};
    Range1 radius {0, 0};
    std::array<double, 2> radialAxes {1, 1};
    Range1 rotationDegrees {0, 0};
    std::array<double, 2> lifetimeFade {0, 0};
    bool linkedSize = false;
    bool extendedBudget = false;
    bool denseEmission = false;
    bool expandedAnalyticalSprites = false;
    bool expandedVariableAnalyticalSprites = false;
    bool frontFaceOnly = false;
    double alphaGain = 1;
    bool denseTrailEmission = false;
    bool expandedVariableTrailPool = false;
    bool expandedAnalyticalTrails = false;
    bool largeVortex = false;
    std::optional<PositionOscillator> oscillatePosition;
    std::optional<std::uint32_t> poolLimit;
    std::uint32_t burst = 0;
    std::optional<Oscillator> oscillateAlpha, oscillateSize;
    std::optional<LifetimeChange<1>> sizeChange, alphaChange;
    std::optional<LifetimeChange<3>> colorChange;
    std::vector<LifetimeChange<1>> additionalSizeChanges;
    double sizeExponent = 1, alphaExponent = 1, lifetimeExponent = 1;
    double overbright = 1;
    std::optional<AngularMotion> angularMotion;
    std::optional<SpriteTilt> spriteTilt;
    std::optional<Trail> trail;
    std::optional<Rope> rope;
    std::optional<RadialEmission> radialEmission;
    std::optional<CircleSequence> circleSequence;
    std::optional<Turbulence> turbulence;
    std::optional<TurbulentVelocity> turbulentVelocity;
    std::optional<ControlPoint> controlOrigin;
    std::vector<ControlForce> controlForces;
    std::optional<Vortex> vortex;
    std::optional<Perspective> perspective;
    std::optional<LegacyAppearance> legacyAppearance;

    bool usesPointer() const noexcept {
        if(controlOrigin&&controlOrigin->space==ControlSpace::Pointer)return true;
        if(vortex&&vortex->target.space==ControlSpace::Pointer)return true;
        return std::any_of(controlForces.begin(),controlForces.end(),[](const auto& force){
            return force.strength!=0&&force.target.space==ControlSpace::Pointer;
        });
    }
};

struct Particle {
    std::uint64_t birth_index = 0, birth_us = 0, age_us = 0;
    std::uint32_t lifetime_us = 0;
    std::array<double, 2> position {}, size {}, velocity {};
    std::array<double, 3> color {};
    double alpha = 0;
    double rotationDegrees = 0;
    std::array<double, 2> tiltDegrees{};
    double depth = 0, depthVelocity = 0, softness = 0;
};

inline double smoothstep(double low,double high,double value) noexcept {
    const double t=std::clamp((value-low)/(high-low),0.,1.);
    return t*t*(3-2*t);
}

inline constexpr std::size_t max_child_emitters = 4;
inline constexpr std::size_t legacy_root_emitters = 8;
inline constexpr std::size_t previous_root_emitters = 16;
inline constexpr std::size_t intermediate_root_emitters = 24;
inline constexpr std::size_t max_root_emitters = 32;
inline constexpr std::size_t max_independent_replay_pools = legacy_root_emitters * (1 + max_child_emitters);
inline constexpr std::size_t max_follow_replay_work = 32768;
enum class ChildMode { Spawn, Follow, Static, Death };
struct SpawnChild {
    int asset = -1;
    bool additive = false;
    std::array<double, 2> scale{1, 1};
    Emitter emitter;
    ChildMode mode = ChildMode::Spawn;
    std::array<double, 2> offset{};
    double angle = 0;
    std::uint32_t warmupUs = 0;
    std::optional<Atlas> atlas;
    bool worldSpace = false;
};

namespace detail {
inline bool fail(const char*& error, const char* reason) noexcept {
    error = reason;
    return false;
}

inline bool bounded(double low, double high, double minimum, double maximum) noexcept {
    return std::isfinite(low) && std::isfinite(high) && low >= minimum &&
        high <= maximum && low <= high;
}

template<std::size_t N>
inline bool bounded(const std::array<double, N>& low, const std::array<double, N>& high,
                    double minimum, double maximum) noexcept {
    for (std::size_t i = 0; i < N; ++i)
        if (!bounded(low[i], high[i], minimum, maximum)) return false;
    return true;
}

inline std::uint64_t emission_cycle(const Emitter& emitter) noexcept {
    return (std::uint64_t(emitter.lifetime_max_us) + emitter.period_us - 1) / emitter.period_us;
}

// A finite window excludes its end boundary. Zero duration keeps the emitter open.
inline std::uint64_t emission_slots(const Emitter& emitter, std::uint64_t window_us) noexcept {
    if (emitter.duration_us) window_us = std::min(window_us, emitter.duration_us);
    return window_us ? 1 + (window_us - 1) / emitter.period_us : 0;
}

inline std::uint64_t emission_end_slot(const Emitter& emitter, std::uint64_t elapsed) noexcept {
    const auto through = elapsed / emitter.period_us + 1;
    return emitter.duration_us ? std::min(through, emission_slots(emitter, emitter.duration_us)) : through;
}

inline std::uint64_t candidate_bound(const Emitter& emitter) noexcept {
    if (!emitter.period_us) return emitter.burst;
    if (emitter.rate_hz && emitter.lifetime_max_us) {
        const auto attemptsThrough=[&](std::uint64_t time){
            return (time/micros_per_second)*emitter.rate_hz+
                (time%micros_per_second)*emitter.rate_hz/micros_per_second;
        };
        const auto life=std::uint64_t(emitter.lifetime_max_us);
        // A sliding lifetime window can begin at a different phase from
        // startup, so round its count up before comparing against the burst.
        auto periodic=(life*emitter.rate_hz+micros_per_second-1)/micros_per_second;
        const auto firstWindow=emitter.duration_us?std::min(life,emitter.duration_us):life;
        if (emitter.duration_us) periodic=std::min(periodic,attemptsThrough(emitter.duration_us-1));
        return std::max(periodic,std::max(1u,emitter.burst)+attemptsThrough(firstWindow-1));
    }
    const auto cycle = emission_slots(emitter, emitter.lifetime_max_us);
    if (!cycle) return emitter.burst;
    return emitter.burst ? emitter.burst + cycle - 1 : cycle;
}

// The burst occupies the zero-time event slots. With no burst, the existing
// periodic schedule starts immediately. Otherwise its first slot is at +period.
inline std::uint64_t emission_slot(const Emitter& emitter, std::uint64_t index) noexcept {
    if (!emitter.burst) return index;
    return index < emitter.burst ? 0 : index - emitter.burst + 1;
}

inline std::uint64_t event_at_slot(const Emitter& emitter, std::uint64_t slot) noexcept {
    return emitter.burst && slot ? slot + emitter.burst - 1 : slot;
}

inline std::uint64_t mix(std::uint64_t x) noexcept {
    x = (x ^ (x >> 30)) * UINT64_C(0xbf58476d1ce4e5b9);
    x = (x ^ (x >> 27)) * UINT64_C(0x94d049bb133111eb);
    return x ^ (x >> 31);
}

inline std::uint32_t r32(std::uint64_t seed, std::uint64_t birth_index,
                         std::uint64_t stream) noexcept {
    const std::uint64_t input = seed +
        UINT64_C(0x9e3779b97f4a7c15) * (birth_index + std::uint64_t{1}) +
        UINT64_C(0xd1b54a32d192ed03) * (stream + std::uint64_t{1});
    return static_cast<std::uint32_t>(mix(input) >> 32);
}

inline double sample(double low, double high, std::uint64_t seed,
                     std::uint64_t birth_index, std::uint64_t stream, double exponent = 1) noexcept {
    const double u = double(r32(seed, birth_index, stream)) / 4294967296.0;
    return low + (high - low) * (exponent == 1 ? u : std::pow(u, exponent));
}

inline std::uint32_t lifetime(const Emitter& emitter, std::uint64_t birth_index) noexcept {
    const std::uint64_t span = std::uint64_t(emitter.lifetime_max_us) -
        emitter.lifetime_min_us + 1;
    if (span > 1 && emitter.lifetimeExponent != 1) {
        const double biased = sample(0, 1, emitter.seed, birth_index, 0, emitter.lifetimeExponent);
        const auto offset = std::uint64_t(std::min(biased * span, double(span - 1)));
        return std::uint32_t(emitter.lifetime_min_us + offset);
    }
    const std::uint64_t offset =
        (std::uint64_t(r32(emitter.seed, birth_index, 0)) * span) >> 32;
    return static_cast<std::uint32_t>(std::uint64_t(emitter.lifetime_min_us) + offset);
}

inline double fade(std::uint64_t elapsed, std::uint32_t duration) noexcept {
    if (duration == 0) return 1;
    const double fraction = double(elapsed) / duration;
    return fraction < 1 ? fraction : 1;
}

inline double oscillatingScale(const Oscillator& oscillator, std::uint64_t seed, std::uint64_t index,
                               std::uint64_t stream, double lifetimeFraction) noexcept {
    const auto& frequency = oscillator.frequency;
    const auto& phase = oscillator.phase;
    const double cycles = sample(frequency.min, frequency.max, seed, index, stream);
    const double offset = sample(phase.min, phase.max, seed, index, stream + 1);
    const double unit = (.5 + .5 * std::cos(tau * cycles * lifetimeFraction + offset));
    return oscillator.scale.min + (oscillator.scale.max - oscillator.scale.min) * unit;
}

struct MovementWeights { double velocity, gravity; };

// Fixed 60 Hz position-first integration, evaluated from birth in constant
// time. The fractional tail uses the velocity at the last whole tick.
inline MovementWeights movementWeights(std::uint64_t age_us, double drag) noexcept {
    constexpr double step = 1./60.;
    const auto ticks = age_us * 60;
    const double n = double(ticks / 1000000);
    const double tail = double(ticks % 1000000) / 60000000.;
    if (n == 0) return {tail,0};
    const double loss = drag * step;
    if (loss >= 1) return {step,0};
    const double pairs = n * (n - 1) * .5;
    if (loss == 0) return {double(age_us) / 1000000., step * (step * pairs + tail * n)};
    const double power = std::expm1(n * std::log1p(-loss));
    double sum, prefixes;
    if (std::abs(loss) * n < 1e-4) {
        // The first terms of the geometric sums avoid cancellation as drag
        // approaches zero. Whole-tick counts make the binomial factors exact.
        const double triples = pairs * (n - 2) / 3;
        sum = n + loss * (loss * triples - pairs);
        prefixes = pairs + loss * (loss * triples * (n - 3) / 4 - triples);
    } else {
        sum = -power / loss;
        prefixes = (n - sum) / loss;
    }
    return {step * sum + tail * (1 + power), (1 - loss) * step * (step * prefixes + tail * sum)};
}

inline MovementWeights velocityWeights(std::uint64_t age_us, double drag) noexcept {
    constexpr double step = 1. / 60.;
    const auto ticks = age_us * 60 / 1000000;
    if (ticks == 0) return {1, 0};
    const double loss = drag * step;
    if (loss >= 1) return {0, 0};
    if (loss == 0) return {1, ticks * step};
    const double exponent = ticks * std::log1p(-loss);
    return {std::exp(exponent), (1 - loss) * step * (-std::expm1(exponent) / loss)};
}

inline std::array<double, 2> curlDirection(double x, double y, double phase) noexcept {
    // Differentiate smoothed lattice gradient noise to get the curl of a
    // planar scalar field without sampling neighboring positions.
    x += phase;
    y -= .73 * phase;
    const double floorX = std::floor(x), floorY = std::floor(y);
    const auto ix = std::uint64_t(std::int64_t(floorX)), iy = std::uint64_t(std::int64_t(floorY));
    const double fx = x - floorX, fy = y - floorY;
    const auto fade = [](double t) {return t * t * t * (t * (t * 6 - 15) + 10);};
    const auto derivative = [](double t) {return 30 * t * t * (t - 1) * (t - 1);};
    const double u = fade(fx), v = fade(fy), du = derivative(fx), dv = derivative(fy);
    const auto blend = [](double a, double b, double t) {return a + (b - a) * t;};
    constexpr double diag = .7071067811865475244;
    constexpr std::array<std::array<double, 2>, 8> gradients{{{1,0},{-1,0},{0,1},{0,-1},
        {diag,diag},{-diag,diag},{diag,-diag},{-diag,-diag}}};
    const auto gradient = [&](std::uint64_t dx, std::uint64_t dy) -> const auto& {
        return gradients[mix((ix + dx) * UINT64_C(0x9e3779b97f4a7c15) ^
                             (iy + dy) * UINT64_C(0xd1b54a32d192ed03)) & 7];
    };
    const auto& g00 = gradient(0, 0);
    const auto& g10 = gradient(1, 0);
    const auto& g01 = gradient(0, 1);
    const auto& g11 = gradient(1, 1);
    const double n00 = g00[0] * fx + g00[1] * fy, n10 = g10[0] * (fx - 1) + g10[1] * fy;
    const double n01 = g01[0] * fx + g01[1] * (fy - 1), n11 = g11[0] * (fx - 1) + g11[1] * (fy - 1);
    const double gx0 = blend(g00[0], g10[0], u) + du * (n10 - n00);
    const double gx1 = blend(g01[0], g11[0], u) + du * (n11 - n01);
    const double gx = blend(gx0, gx1, v);
    const double gy = blend(blend(g00[1], g10[1], u), blend(g01[1], g11[1], u), v) +
        dv * (blend(n01, n11, u) - blend(n00, n10, u));
    const std::array<double, 2> direction{gy, -gx};
    const double length = std::hypot(direction[0], direction[1]);
    return length > 1e-9 ? std::array<double, 2>{direction[0] / length, direction[1] / length}
                         : std::array<double, 2>{0, 0};
}

inline std::array<double, 2> turbulentLaunch(const Emitter& emitter, std::uint64_t index,
                                               double birthSeconds, const std::array<double, 2>& origin) noexcept {
    const auto& init = *emitter.turbulentVelocity;
    const double phase = sample(init.phase.min, init.phase.max, emitter.seed, index, 24);
    const auto direction = curlDirection(origin[0] * .1, origin[1] * .1, phase + birthSeconds * init.timeScale);
    const double forward = std::atan2(init.forward[1], init.forward[0]);
    const double angle = (direction[0] || direction[1]) ? std::atan2(direction[1], direction[0]) : forward;
    const double heading = forward + std::remainder(angle - forward, tau) * init.scale + init.offset;
    const double speed = sample(init.speed.min, init.speed.max, emitter.seed, index, 25);
    return {std::cos(heading) * speed, std::sin(heading) * speed};
}

inline bool activeTurbulence(const Emitter& emitter) noexcept {
    return emitter.turbulence && emitter.turbulence->speed.max > 0 &&
        (emitter.turbulence->mask[0] || emitter.turbulence->mask[1]);
}

inline std::uint64_t controlSampleTime(const ControlContext& context, std::uint64_t simulationUs) noexcept {
    return context.sceneStartUs + (simulationUs > context.warmupUs ? simulationUs - context.warmupUs : 0);
}

inline std::array<double,2> controlPosition(const ControlPoint& point,const ControlContext* context,
                                            std::uint64_t simulationUs) noexcept {
    if(point.space==ControlSpace::Local||!context)return point.offset;
    const auto& transform=*context;
    const auto sampleUs=controlSampleTime(transform,simulationUs);
    auto target=transform.worldCenter;
    if(point.space==ControlSpace::World){
        target[0]+=(point.offset[0]*transform.cameraCosine+point.offset[1]*transform.cameraSine)*transform.cameraZoom;
        target[1]+=(point.offset[1]*transform.cameraCosine-point.offset[0]*transform.cameraSine)*transform.cameraZoom;
    }else{
        const auto sample=transform.trace?transform.trace->at(sampleUs):std::array<double,2>{.5,.5};
        target={sample[0]*transform.sceneSize[0]+point.offset[0]*transform.cameraZoom,
                (1-sample[1])*transform.sceneSize[1]+point.offset[1]*transform.cameraZoom};
    }
    const double x=target[0]-transform.origin[0],y=target[1]-transform.origin[1];
    return {std::clamp((x*transform.cosine+y*transform.sine)*transform.inverseScale[0],-1e6,1e6),
            std::clamp((y*transform.cosine-x*transform.sine)*transform.inverseScale[1],-1e6,1e6)};
}

struct PositionWave {
    double angularFrequency, amplitude, phase, base;
    std::array<double,2> mask;

    double displacement(double fraction) const noexcept {
        return amplitude*(std::cos(phase+angularFrequency*fraction)-base);
    }
    std::array<double,2> offset(double fraction) const noexcept {
        const double shift=displacement(fraction);
        return {shift*mask[0],shift*mask[1]};
    }
};

struct MotionStep {
    std::array<double,2> position, velocity;
};

template<std::size_t N>
inline bool same_motion_values(const std::array<double,N>& a,const std::array<double,N>& b) noexcept {
    return std::memcmp(a.data(),b.data(),N*sizeof(double))==0;
}

struct MotionCheckpoint {
    std::uint64_t birthIndex=0, birthUs=0, steps=0;
    std::uint32_t lifetimeUs=0;
    MotionStep initial{}, current{};
    std::optional<PositionWave> wave;

    bool matches(std::uint64_t index,std::uint64_t birth,std::uint32_t life,std::uint64_t ticks,
                 const MotionStep& origin,const PositionWave* oscillator) const noexcept {
        if(birthIndex!=index||birthUs!=birth||lifetimeUs!=life||steps>ticks||
           !same_motion_values(initial.position,origin.position)||!same_motion_values(initial.velocity,origin.velocity)||
           bool(wave)!=bool(oscillator))return false;
        if(!wave)return true;
        const auto values=[](const PositionWave& v){
            return std::array{v.angularFrequency,v.amplitude,v.phase,v.base,v.mask[0],v.mask[1]};
        };
        return same_motion_values(values(*wave),values(*oscillator));
    }
};

struct MotionHistory {
    std::vector<MotionStep> steps;
    std::optional<PositionWave> wave;

    std::array<double,2> positionAt(std::uint64_t ageUs,std::uint32_t lifetimeUs) const noexcept {
        const auto ticks=ageUs*60;
        const auto& step=steps[ticks/1000000];
        const double tail=double(ticks%1000000)*(1./60.)/1000000;
        auto position=step.position;
        for(std::size_t axis=0;axis<2;++axis)position[axis]+=step.velocity[axis]*tail;
        if(wave&&ageUs){
            const auto offset=wave->offset(double(ageUs)/lifetimeUs);
            for(std::size_t axis=0;axis<2;++axis)position[axis]+=offset[axis];
        }
        return position;
    }
};

inline bool hasPostOscillationForce(const Emitter& emitter) noexcept {
    return std::any_of(emitter.controlForces.begin(),emitter.controlForces.end(),
        [](const auto& force){return force.afterOscillation;});
}

inline void applyVortex(const Vortex& vortex, const ControlContext* control, std::uint64_t time,
                        const std::array<double,2>& position, std::array<double,2>& velocity,
                        double step) noexcept {
    const auto center = controlPosition(vortex.target,control,time);
    const double dx = position[0]-center[0]-vortex.offset[0];
    const double dy = position[1]-center[1]-vortex.offset[1];
    const double distance = std::hypot(dx,dy);
    if (distance <= .001) return;
    double speed;
    if (distance <= vortex.distance[0]) speed = vortex.speed[0];
    else if (distance >= vortex.distance[1]) speed = vortex.speed[1];
    else {
        const double fraction = (distance-vortex.distance[0])/(vortex.distance[1]-vortex.distance[0]);
        speed = vortex.speed[0]+(vortex.speed[1]-vortex.speed[0])*fraction;
    }
    const double factor = step/distance;
    velocity[0] += (-dy*speed-dx*vortex.centerForce)*factor;
    velocity[1] += ( dx*speed-dy*vortex.centerForce)*factor;
}

inline void integrateForces(const Emitter& emitter,const ControlContext* control,
                            std::uint64_t birthUs,std::uint64_t ageUs,std::uint32_t lifetimeUs,
                            const PositionWave* wave,
                            std::array<double,2>& position,std::array<double,2>& velocity,
                            MotionStep* history, std::uint64_t firstTick=0,
                            MotionCheckpoint* checkpoint=nullptr) noexcept {
    const auto* op=activeTurbulence(emitter)?&*emitter.turbulence:nullptr;
    constexpr double step = 1. / 60.;
    const auto ageTicks = ageUs * 60;
    const auto ticks = ageTicks / 1000000;
    const double tail = double(ageTicks % 1000000) * step / 1000000;
    const double keep = std::max(0., 1 - emitter.drag * step);
    const double birthSeconds=double(birthUs-emitter.start_us)/1000000.;
    const double phase=op?sample(op->phase.min,op->phase.max,emitter.seed,0,26):0;
    const double speed=op?sample(op->speed.min,op->speed.max,emitter.seed,0,27):0;
    const bool samplePreviousOscillation=wave&&(op||emitter.vortex||
        std::any_of(emitter.controlForces.begin(),emitter.controlForces.end(),
            [](const auto& force){return !force.afterOscillation;}));
    const bool sampleAfterOscillation=wave&&hasPostOscillationForce(emitter);
    if(history)history[0]={position,velocity};
    for (std::uint64_t tick = firstTick; tick < ticks; ++tick) {
        for (std::size_t axis = 0; axis < 2; ++axis) {
            position[axis] += velocity[axis] * step;
            velocity[axis] = (velocity[axis] + emitter.gravity[axis] * step) * keep;
        }
        // Oscillation replaces the previous step's offset when it runs.
        // Forces and turbulence before that point see the previous offset.
        auto current=position;
        if(samplePreviousOscillation&&tick){
            const auto offset=wave->offset(double(tick)*step*1000000/lifetimeUs);
            for(std::size_t axis=0;axis<2;++axis)current[axis]+=offset[axis];
        }
        if(op){
            const double scale=op->scale*2;
            const auto direction=curlDirection(current[0]*scale,current[1]*scale,
                phase+op->timeScale*(birthSeconds+double(tick+1)*step));
            for(std::size_t axis=0;axis<2;++axis)velocity[axis]+=direction[axis]*op->mask[axis]*speed*step;
        }
        auto afterOscillation=position;
        if(sampleAfterOscillation){
            const auto offset=wave->offset(double(tick+1)*step*1000000/lifetimeUs);
            for(std::size_t axis=0;axis<2;++axis)afterOscillation[axis]+=offset[axis];
        }
        // The sample at the end of the step governs the impulse, never the
        // already-traversed displacement. The existing fractional tail uses
        // the last complete step's velocity just like ordinary movement.
        for(const auto& force:emitter.controlForces){
            const auto center=controlPosition(force.target,control,birthUs-emitter.start_us+(tick+1)*1000000/60);
            const auto& samplePosition=force.afterOscillation?afterOscillation:current;
            const double dx=center[0]+force.origin[0]-samplePosition[0],dy=center[1]+force.origin[1]-samplePosition[1];
            if (std::abs(dx)>=force.distance || std::abs(dy)>=force.distance) continue;
            const double distance=std::hypot(dx,dy);
            if(distance>.001&&distance<force.distance){
                const double impulse=force.strength*step/distance;
                velocity[0]+=dx*impulse;velocity[1]+=dy*impulse;
            }
        }
        if (emitter.vortex)
            applyVortex(*emitter.vortex,control,birthUs-emitter.start_us+(tick+1)*1000000/60,current,velocity,step);
        if(history)history[tick+1]={position,velocity};
    }
    if(checkpoint){
        checkpoint->steps=ticks;
        checkpoint->current={position,velocity};
    }
    for (std::size_t axis = 0; axis < 2; ++axis) position[axis] += velocity[axis] * tail;
}

inline void particleAppearance(const Emitter& emitter, Particle& result) noexcept {
    const auto birth_index = result.birth_index, age_us = result.age_us;
    const auto lifetime_us = result.lifetime_us;
    for (std::size_t axis = 0; axis < 2; ++axis)
        result.size[axis] = sample(emitter.size.min[axis], emitter.size.max[axis],
                                   emitter.seed, birth_index, emitter.linkedSize ? 5 : 5 + axis, emitter.sizeExponent);
    result.rotationDegrees = sample(emitter.rotationDegrees.min, emitter.rotationDegrees.max,
                                    emitter.seed, birth_index, 13);
    if (emitter.angularMotion) {
        const auto& angular = *emitter.angularMotion;
        const auto weights = movementWeights(age_us, angular.drag);
        const double rate = sample(angular.velocity.min, angular.velocity.max, emitter.seed, birth_index, 22);
        result.rotationDegrees += rate * weights.velocity + angular.acceleration * weights.gravity;
    }
    if (emitter.spriteTilt) {
        const auto& tilt = *emitter.spriteTilt;
        const auto weights = movementWeights(age_us, tilt.drag);
        for (std::size_t axis = 0; axis < 2; ++axis) {
            const double initial = sample(tilt.rotation.min[axis], tilt.rotation.max[axis], emitter.seed, birth_index, 44 + axis);
            const double rate = sample(tilt.velocity.min[axis], tilt.velocity.max[axis], emitter.seed, birth_index, 46 + axis);
            result.tiltDegrees[axis] = initial + rate * weights.velocity + tilt.acceleration[axis] * weights.gravity;
        }
    }
    for (std::size_t channel = 0; channel < 3; ++channel)
        result.color[channel] = sample(emitter.color.min[channel], emitter.color.max[channel],
                                        emitter.seed, birth_index, 7 + channel);
    result.alpha = sample(emitter.alpha.min, emitter.alpha.max, emitter.seed, birth_index, 10, emitter.alphaExponent);
    result.alpha *= fade(age_us, emitter.fade_in_us);
    result.alpha *= fade(std::uint64_t(lifetime_us) - age_us, emitter.fade_out_us);
    if (emitter.lifetimeFade[0] > 0) {
        const double fraction = double(age_us) / (lifetime_us * emitter.lifetimeFade[0]);
        result.alpha *= fraction < 1 ? fraction : 1;
    }
    if (emitter.lifetimeFade[1] > 0) {
        const double fraction = double(lifetime_us - age_us) / (lifetime_us * emitter.lifetimeFade[1]);
        result.alpha *= fraction < 1 ? fraction : 1;
    }
    const double lifetimeFraction = double(age_us) / lifetime_us;
    if (emitter.alphaChange)
        result.alpha *= emitter.alphaChange->value(0, emitter.alphaChange->fraction(lifetimeFraction));
    if (emitter.sizeChange) {
        double scale = emitter.sizeChange->value(0, emitter.sizeChange->fraction(lifetimeFraction));
        for (const auto& change : emitter.additionalSizeChanges)
            scale *= change.value(0, change.fraction(lifetimeFraction));
        for (double& axis : result.size) axis *= scale;
    }
    if (emitter.colorChange) {
        const double t = emitter.colorChange->fraction(lifetimeFraction);
        for (std::size_t i = 0; i < result.color.size(); ++i) result.color[i] *= emitter.colorChange->value(i, t);
    }
    if (emitter.oscillateAlpha)
        result.alpha *= oscillatingScale(*emitter.oscillateAlpha, emitter.seed, birth_index, 18, lifetimeFraction);
    if (emitter.oscillateSize) {
        const double scale = oscillatingScale(*emitter.oscillateSize, emitter.seed, birth_index, 20, lifetimeFraction);
        for (double& axis : result.size) axis *= scale;
    }
}

inline Particle particle(const Emitter& emitter, std::uint64_t birth_index,
                         std::uint64_t birth_us, std::uint64_t age_us,
                         std::uint32_t lifetime_us,const ControlContext* control=nullptr,
                         MotionHistory* history=nullptr, const MotionCheckpoint* prior=nullptr,
                         MotionCheckpoint* next=nullptr) noexcept {
    Particle result;
    result.birth_index = birth_index;
    result.birth_us = birth_us;
    result.age_us = age_us;
    result.lifetime_us = lifetime_us;
    std::optional<PositionWave> wave;
    if (emitter.oscillatePosition && age_us) {
        const auto& oscillator = *emitter.oscillatePosition;
        const auto draw = [&](Range1 range, std::uint64_t stream) {
            return sample(range.min, range.max, emitter.seed, birth_index, stream);
        };
        const double phase = draw(oscillator.phase, 17);
        wave = PositionWave{tau * draw(oscillator.frequency, 15), draw(oscillator.scale, 16),
                            phase, std::cos(phase), oscillator.mask};
    }
    if(history)history->wave=wave;
    const double seconds = double(age_us) / 1000000.0;
    const auto* perspective=emitter.perspective?&*emitter.perspective:nullptr;
    const auto* legacy=emitter.legacyAppearance?&*emitter.legacyAppearance:nullptr;
    const bool integrated = activeTurbulence(emitter) || !emitter.controlForces.empty() || emitter.vortex;
    const bool adjustedSpawn = emitter.controlOrigin || emitter.turbulentVelocity;
    // Integrated XY motion replaces the analytical result. Projected depth
    // still advances analytically even when XY uses fixed force ticks.
    const bool analytical = !integrated || perspective;
    const bool weighted = emitter.drag != 0 || emitter.gravity[0] != 0 || emitter.gravity[1] != 0 ||
        (perspective && perspective->gravity != 0);
    const auto movement = analytical && weighted ? movementWeights(age_us, emitter.drag) : MovementWeights{seconds,0};
    const auto currentVelocity = analytical && emitter.trail ? velocityWeights(age_us, emitter.drag) : MovementWeights{};
    std::array<double, 2> radialDirection{}, launchVelocity{};
    double radius = 0, radialZ = 0, launchZ = 0;
    if (emitter.radius.max > 0 || emitter.radialEmission || emitter.circleSequence) {
        double phase;
        if (emitter.circleSequence) {
            const auto& sequence = *emitter.circleSequence;
            const double step = double(birth_index % sequence.count) / sequence.count;
            phase = tau * (sequence.bounds.min + (sequence.bounds.max - sequence.bounds.min) * step);
        } else phase = sample(0, tau, emitter.seed, birth_index, 11);
        radialDirection = {std::cos(phase), std::sin(phase)};
        radius = std::sqrt(sample(emitter.radius.min * emitter.radius.min,
                                  emitter.radius.max * emitter.radius.max,
                                  emitter.seed, birth_index, 12));
        if(perspective||legacy){
            radialZ=sample(-1,1,emitter.seed,birth_index,41);
            const double alongPlane=std::sqrt(std::max(0.,1-radialZ*radialZ));
            for(auto& component:radialDirection)component*=alongPlane;
            if(perspective&&perspective->radialSign!=0)radialZ=std::copysign(radialZ,perspective->radialSign);
            radialZ*=perspective?perspective->radialAxis:legacy->radialAxis;
            const auto cube=[](double value){return value*value*value;};
            radius=std::cbrt(sample(cube(emitter.radius.min),cube(emitter.radius.max),emitter.seed,birth_index,12));
        }
        if (emitter.radialEmission) {
            // Launch along the same folded, axis-scaled ray as the spawn offset.
            // The sampled angle still supplies a direction at radius zero.
            const auto& radial = *emitter.radialEmission;
            for (std::size_t axis = 0; axis < 2; ++axis) {
                if (radial.sign[axis] != 0)
                    radialDirection[axis] = std::copysign(radialDirection[axis], radial.sign[axis]);
                launchVelocity[axis] = radialDirection[axis] * emitter.radialAxes[axis];
            }
            const double speed = sample(radial.speed.min, radial.speed.max, emitter.seed, birth_index, 23);
            const double norm = perspective ? std::hypot(launchVelocity[0],launchVelocity[1],radialZ)
                                            : std::hypot(launchVelocity[0],launchVelocity[1]);
            for (auto& component : launchVelocity) component = norm > 0 ? (component / norm) * speed : 0;
            if(perspective&&norm>0)launchZ=radialZ/norm*speed;
        }
        if (emitter.circleSequence) {
            const auto& speed = emitter.circleSequence->speed;
            const double x = sample(speed.min[0], speed.max[0], emitter.seed, birth_index, 28);
            const double y = sample(speed.min[1], speed.max[1], emitter.seed, birth_index, 29);
            launchVelocity[0] += x * radialDirection[0] - y * radialDirection[1];
            launchVelocity[1] += x * radialDirection[1] + y * radialDirection[0];
        }
    }
    const auto spawnCoordinate=[&](double low,double high,double inset,std::uint64_t stream){
        if(inset==0)return sample(low,high,emitter.seed,birth_index,stream);
        const double centered=sample(-1,1,emitter.seed,birth_index,stream);
        return (low+high)*.5+std::copysign(inset+((high-low)*.5-inset)*std::abs(centered),centered);
    };
    std::array<double, 2> birthPosition{}, initialVelocity{};
    for (std::size_t axis = 0; axis < 2; ++axis) {
        const double origin = spawnCoordinate(emitter.box.min[axis],emitter.box.max[axis],
            perspective?perspective->inset[axis]:0,1+axis);
        const double velocity = sample(emitter.velocity.min[axis], emitter.velocity.max[axis],
                                       emitter.seed, birth_index, 3 + axis) + launchVelocity[axis];
        birthPosition[axis] = origin + radius * radialDirection[axis] * emitter.radialAxes[axis];
        initialVelocity[axis] = velocity;
        if (!integrated && !adjustedSpawn) {
            result.position[axis] = origin + velocity * movement.velocity + emitter.gravity[axis] * movement.gravity;
            if (radius > 0) result.position[axis] += radius * radialDirection[axis] * emitter.radialAxes[axis];
            if (emitter.trail)
                result.velocity[axis] = velocity * currentVelocity.velocity + emitter.gravity[axis] * currentVelocity.gravity;
        }
    }
    if(perspective){
        const auto& p=*perspective;
        const double z=spawnCoordinate(p.position.min,p.position.max,p.inset[2],42);
        const double vz=sample(p.velocity.min,p.velocity.max,emitter.seed,birth_index,43)+launchZ;
        result.depth=p.origin+p.scale*(z+radius*radialZ+vz*movement.velocity+p.gravity*movement.gravity);
        if(emitter.trail)result.depthVelocity=p.scale*(vz*currentVelocity.velocity+p.gravity*currentVelocity.gravity);
    }
    if (adjustedSpawn || integrated) {
        const double birthSeconds = double(birth_us - emitter.start_us) / 1000000.;
        if(emitter.controlOrigin){
            const auto origin=controlPosition(*emitter.controlOrigin,control,birth_us-emitter.start_us);
            for(std::size_t axis=0;axis<2;++axis)birthPosition[axis]+=origin[axis];
        }
        if (emitter.turbulentVelocity) {
            const auto velocity = turbulentLaunch(emitter, birth_index, birthSeconds, birthPosition);
            for (std::size_t axis = 0; axis < 2; ++axis) initialVelocity[axis] += velocity[axis];
        }
        if (integrated) {
            result.position = birthPosition;
            result.velocity = initialVelocity;
            const MotionStep initial{birthPosition,initialVelocity};
            const auto* oscillator=wave ? &*wave : nullptr;
            std::uint64_t firstTick=0;
            if(prior&&prior->matches(birth_index,birth_us,lifetime_us,age_us*60/1000000,initial,oscillator)){
                firstTick=prior->steps;
                result.position=prior->current.position;
                result.velocity=prior->current.velocity;
            }
            if(next)*next={birth_index,birth_us,0,lifetime_us,initial,{},wave};
            integrateForces(emitter,control,birth_us,age_us,lifetime_us,oscillator,
                            result.position,result.velocity,history ? history->steps.data() : nullptr,firstTick,next);
        } else for (std::size_t axis = 0; axis < 2; ++axis) {
            result.position[axis] = birthPosition[axis] + initialVelocity[axis] * movement.velocity + emitter.gravity[axis] * movement.gravity;
            if (emitter.trail)
                result.velocity[axis] = initialVelocity[axis] * currentVelocity.velocity + emitter.gravity[axis] * currentVelocity.gravity;
        }
    }
    if (wave) {
        // Frequency counts cycles over the lifetime. The analytical offset
        // includes any fractional tail and is zero at birth.
        const double shift=wave->displacement(double(age_us)/lifetime_us);
        for (std::size_t axis = 0; axis < 2; ++axis)
            result.position[axis] += shift*wave->mask[axis];
        if(perspective&&perspective->positionWaveDepth)
            result.depth+=shift*perspective->positionWaveDepth*perspective->scale;
    }
    particleAppearance(emitter,result);
    if(legacy){
        result.softness=smoothstep(-1,1,radius*radialZ);
        result.rotationDegrees*=1-result.softness;
        result.alpha*=.5;
        const double mix=result.color[0];
        for(std::size_t channel=0;channel<result.color.size();++channel)
            result.color[channel]=legacy->palette[0][channel]*(1-mix)+legacy->palette[1][channel]*mix;
    }
    return result;
}

// Trail samples need the historical position and appearance at their age.
inline Particle trailSample(const Emitter& emitter, const Particle& head, std::uint64_t ageUs,
                            const MotionHistory& motion) noexcept {
    Particle sample;
    sample.birth_index = head.birth_index;
    sample.birth_us = head.birth_us;
    sample.age_us = ageUs;
    sample.lifetime_us = head.lifetime_us;
    sample.position = motion.positionAt(ageUs,head.lifetime_us);
    particleAppearance(emitter,sample);
    return sample;
}
} // namespace detail

inline bool uses_integrated_motion(const Emitter& emitter) noexcept {
    return detail::activeTurbulence(emitter)||!emitter.controlForces.empty()||emitter.vortex.has_value();
}

inline std::size_t concurrent_bound(const Emitter& emitter) noexcept {
    const auto scheduled = detail::candidate_bound(emitter);
    return std::size_t(emitter.poolLimit ? std::min(scheduled, std::uint64_t(*emitter.poolLimit)) : scheduled);
}

inline std::uint64_t spawn_parent_window(const SpawnChild& child) noexcept {
    return child.emitter.delay_us+child.emitter.lifetime_max_us;
}

inline std::uint64_t death_parent_window(const Emitter& parent,const SpawnChild& child) noexcept {
    return spawn_parent_window(child)+parent.lifetime_max_us-parent.lifetime_min_us;
}

inline bool uses_independent_spawn_lifetime(const Emitter& parent,const SpawnChild& child) noexcept {
    return child.mode==ChildMode::Spawn&&spawn_parent_window(child)>parent.lifetime_min_us;
}

inline std::uint64_t spawn_parent_bound(const Emitter& emitter,std::uint64_t window) noexcept {
    if(!concurrent_bound(emitter))return 0;
    if(!emitter.period_us)return emitter.burst;
    return detail::emission_slots(emitter,window)+(emitter.burst?emitter.burst-1:0);
}

enum class MotionBudget { Legacy, Expanded, SpacedTurbulence };

inline bool needs_motion_history(const Emitter& emitter,bool historicalAnchors) noexcept {
    return historicalAnchors||(emitter.rope&&emitter.rope->trailSeconds>0);
}

inline MotionBudget motion_budget(const Emitter& emitter,bool expanded,bool needsHistory,
                                  bool spacedTurbulence=false) noexcept {
    if(spacedTurbulence&&!needsHistory&&detail::activeTurbulence(emitter)&&
       (!emitter.controlOrigin||emitter.controlOrigin->space==ControlSpace::Local)&&
       (!emitter.vortex||emitter.vortex->target.space==ControlSpace::Local)&&
       std::all_of(emitter.controlForces.begin(),emitter.controlForces.end(),
           [](const auto& force){return force.target.space==ControlSpace::Local;}))
        return MotionBudget::SpacedTurbulence;
    return expanded&&!needsHistory&&!detail::activeTurbulence(emitter) ? MotionBudget::Expanded : MotionBudget::Legacy;
}

inline std::size_t motion_tick_bound(const Emitter& emitter,bool historicalAnchors=false,
                                     MotionBudget budget=MotionBudget::Legacy,
                                     std::optional<std::size_t> totalReservation=std::nullopt) noexcept {
    const auto operators=std::size_t(detail::activeTurbulence(emitter))+emitter.controlForces.size()+bool(emitter.vortex);
    if(!operators)return 0;
    const auto reserve=totalReservation ? *totalReservation : concurrent_bound(emitter);
    const auto oldestSlot=std::max(1u,emitter.burst);
    if(budget!=MotionBudget::Legacy){
        // Live ages are strictly below maximum lifetime. At most one burst shares
        // a slot. All other births are separated by at least one whole period.
        const auto oldestAge=std::uint64_t(emitter.lifetime_max_us)-1;
        std::uint64_t ticks=0;
        for(std::size_t rank=0;rank<reserve;++rank){
            const std::uint64_t spacing=rank<oldestSlot?0:std::uint64_t(rank-oldestSlot+1)*emitter.period_us;
            if(spacing>oldestAge)break;
            ticks+=(oldestAge-spacing)*60/1000000;
        }
        return ticks*operators;
    }
    std::uint64_t ticks=reserve*(std::uint64_t(emitter.lifetime_max_us)*60/1000000);
    if((historicalAnchors||detail::hasPostOscillationForce(emitter))&&reserve>oldestSlot){
        // At most one burst shares a slot. The other birth ages are separated
        // by at least one period, even when a saturated pool skips births.
        const std::uint64_t spaced=reserve-oldestSlot;
        ticks-=spaced*(spaced+1)/2*(std::uint64_t(emitter.period_us)*60/1000000);
    }
    return ticks*operators;
}

inline std::size_t rope_point_bound(const Emitter& emitter) noexcept {
    if (!emitter.rope) return 0;
    const auto& rope = *emitter.rope;
    const auto reserve = concurrent_bound(emitter);
    if (rope.trailSeconds > 0) return reserve * (rope.segments * rope.subdivision + 1);
    return reserve < 2 ? 0 : (reserve - 1) * rope.subdivision + 1;
}

inline bool needs_pool_playback(const Emitter& emitter) noexcept {
    return emitter.period_us && emitter.poolLimit && *emitter.poolLimit != 0 &&
        *emitter.poolLimit < detail::candidate_bound(emitter) && emitter.lifetime_min_us != emitter.lifetime_max_us;
}

inline std::size_t follow_attempt_bound(const Emitter& parent,const Emitter& child,std::uint32_t warmup=0) noexcept {
    const auto horizon=std::uint64_t(parent.lifetime_max_us)+warmup;
    if (child.delay_us >= horizon) return 0;
    if(!child.period_us)return child.burst;
    return detail::emission_slots(child, horizon - child.delay_us) +
        (child.burst ? child.burst - 1 : 0);
}

inline std::size_t follow_particle_bound(const Emitter& parent,const Emitter& child,std::uint32_t warmup=0) noexcept {
    return std::min(concurrent_bound(child),follow_attempt_bound(parent,child,warmup));
}

inline AtlasSample atlasSample(const Atlas& atlas, const Emitter& emitter, const Particle& particle) {
    const auto count = atlas.frames.size();
    if (!atlas.sequence) {
        const auto index = std::size_t((std::uint64_t(detail::r32(emitter.seed, particle.birth_index, 14)) * count) >> 32);
        return {index,index,0};
    }
    if (atlas.sequenceMultiplier != 1) {
        const double cycles = double(particle.age_us) * atlas.sequenceMultiplier / particle.lifetime_us;
        const double frame = (cycles - std::floor(cycles)) * count;
        const auto current = std::min(std::size_t(frame),count-1);
        const auto next = atlas.blendFrames && current+1<count ? current+1 : current;
        return {current,next,next == current ? 0 : frame-current};
    }
    const std::uint64_t numerator = particle.age_us * count;
    const auto index = std::size_t(numerator / particle.lifetime_us);
    if (!atlas.blendFrames) return {index,index,0};
    const auto next = index + 1 < count ? index + 1 : index;
    const double weight = next == index ? 0 : double(numerator % particle.lifetime_us) / particle.lifetime_us;
    return {index,next,weight};
}

inline bool uses_dense_trail_emission(const Emitter& emitter) noexcept {
    return emitter.trail &&
        ((emitter.period_us &&
          (emitter.period_us < 1000 || (emitter.period_us < 10000 && detail::candidate_bound(emitter) > max_particles))) ||
         concurrent_bound(emitter) > max_particles || emitter.poolLimit.value_or(0) > max_particles);
}

inline bool uses_dense_emission(const Emitter& emitter) noexcept {
    if(emitter.trail)return uses_dense_trail_emission(emitter);
    return (emitter.period_us && emitter.period_us < 10000) ||
        concurrent_bound(emitter) > max_particles || emitter.poolLimit.value_or(0) > max_particles;
}

inline bool supports_expanded_analytical_sprites(const Emitter& emitter) noexcept {
    const bool unsaturated= !emitter.poolLimit || *emitter.poolLimit>=detail::candidate_bound(emitter);
    return emitter.expandedAnalyticalSprites && emitter.denseEmission && !emitter.trail && !emitter.rope &&
        (emitter.lifetime_min_us==emitter.lifetime_max_us||(emitter.expandedVariableAnalyticalSprites&&unsaturated)) &&
        !uses_integrated_motion(emitter) &&
        (!emitter.controlOrigin || emitter.controlOrigin->space == ControlSpace::Local);
}

inline bool valid_exact_trail_rate(const Emitter& emitter) noexcept {
    return !emitter.rate_hz || (emitter.trail && emitter.denseTrailEmission &&
        emitter.rate_hz>=min_exact_trail_rate && emitter.rate_hz<=max_exact_trail_rate &&
        emitter.period_us==micros_per_second/emitter.rate_hz);
}

inline bool supports_expanded_analytical_trails(const Emitter& emitter) noexcept {
    return emitter.expandedAnalyticalTrails && emitter.rate_hz && emitter.trail && !emitter.rope &&
        emitter.denseTrailEmission && !emitter.perspective && !emitter.legacyAppearance &&
        !uses_integrated_motion(emitter) &&
        (!emitter.controlOrigin || emitter.controlOrigin->space == ControlSpace::Local) &&
        concurrent_bound(emitter) > max_dense_trail_particles;
}

inline bool valid(const Emitter& emitter,const char*& error,bool historicalAnchors=false,
                  MotionBudget budget=MotionBudget::Legacy) noexcept {
    if (!valid_exact_trail_rate(emitter))
        return detail::fail(error, "Invalid exact particle trail rate");
    if (!(emitter.alphaGain >= 1 && emitter.alphaGain <= max_alpha_gain) ||
        ((emitter.frontFaceOnly || emitter.alphaGain != 1) &&
            (!emitter.extendedBudget || emitter.trail || emitter.rope || emitter.legacyAppearance)))
        return detail::fail(error, "Invalid stock particle raster controls");
    if (emitter.delay_us > max_emitter_time_us || emitter.duration_us > max_emitter_time_us)
        return detail::fail(error, "Invalid particle emission window");
    const bool dense = emitter.denseEmission && !emitter.trail && !emitter.rope;
    const bool denseTrail = emitter.denseTrailEmission && uses_dense_trail_emission(emitter);
    if (emitter.largeVortex && (!dense || historicalAnchors || budget != MotionBudget::Expanded ||
        !emitter.vortex || emitter.vortex->target.space != ControlSpace::Local || emitter.legacyAppearance ||
        emitter.turbulence || emitter.oscillatePosition || !emitter.controlForces.empty() ||
        (emitter.controlOrigin && emitter.controlOrigin->space != ControlSpace::Local) ||
        concurrent_bound(emitter) <= max_dense_particles))
        return detail::fail(error, "Large particle vortex requires an independent emitter with local motion");
    const auto minimumPeriod = emitter.rate_hz ? micros_per_second/max_exact_trail_rate :
        denseTrail ? 500u : emitter.trail || dense ? 1000u : 10000u;
    const auto maxPool = supports_expanded_analytical_trails(emitter) && !historicalAnchors ?
        max_large_analytical_trail_particles : supports_expanded_analytical_sprites(emitter) ? max_analytical_particles :
        emitter.largeVortex ? max_large_vortex_particles :
        denseTrail ? max_dense_trail_particles : dense ? max_dense_particles : max_particles;
    if (emitter.period_us != 0 &&
        (emitter.period_us < minimumPeriod || emitter.period_us > 60000000))
        return detail::fail(error, "Particle period outside supported range");
    if (emitter.trail && !denseTrail && emitter.period_us && emitter.period_us < 10000 &&
        detail::candidate_bound(emitter) > max_particles)
        return detail::fail(error, "Fast particle trail exceeds scheduled candidate limit");
    // Older schemas reserve the lower capacity for variable-lifetime replay.
    if (denseTrail && !emitter.expandedVariableTrailPool &&
        concurrent_bound(emitter)>max_dense_particles && needs_pool_playback(emitter))
        return detail::fail(error, "Large sprite trail pools with variable lifetime exceed replay limits");
    if (emitter.lifetime_min_us < 1 || emitter.lifetime_max_us > max_lifetime_us ||
        emitter.lifetime_min_us > emitter.lifetime_max_us)
        return detail::fail(error, "Invalid particle lifetime range");
    if (!(emitter.lifetimeExponent > 0 && emitter.lifetimeExponent <= 64))
        return detail::fail(error, "Invalid particle lifetime exponent");
    if (emitter.fade_in_us > emitter.lifetime_min_us ||
        emitter.fade_out_us > emitter.lifetime_min_us ||
        std::uint64_t(emitter.fade_in_us) + emitter.fade_out_us > emitter.lifetime_min_us)
        return detail::fail(error, "Particle fades exceed minimum lifetime");
    if (!detail::bounded(emitter.box.min, emitter.box.max, -1000000, 1000000))
        return detail::fail(error, "Invalid particle box range");
    const double velocityLimit = emitter.trail ? 20000 : 10000;
    if (!detail::bounded(emitter.velocity.min, emitter.velocity.max, -velocityLimit, velocityLimit))
        return detail::fail(error, "Invalid particle velocity range");
    double radialSpeedBound = 0;
    if (emitter.radialEmission) {
        const auto& radial = *emitter.radialEmission;
        const auto validSign = [](double sign) { return sign == -1 || sign == 0 || sign == 1; };
        if (!emitter.extendedBudget || !detail::bounded(radial.speed.min, radial.speed.max, -velocityLimit, velocityLimit) ||
            !std::all_of(radial.sign.begin(), radial.sign.end(), validSign))
            return detail::fail(error, "Invalid particle radial emission");
        radialSpeedBound = std::max(std::abs(radial.speed.min), std::abs(radial.speed.max));
        constexpr std::array<double, 2> zero{};
        if (radialSpeedBound > 0 && (emitter.perspective?
            (emitter.radialAxes==zero&&emitter.perspective->radialAxis==0):
            (emitter.radialAxes==zero||emitter.velocity.min!=zero||emitter.velocity.max!=zero)))
            return detail::fail(error, "Particle radial speed requires directions and zero rectangular velocity");
    }
    if (!detail::bounded(emitter.drag, emitter.drag, -max_motion_parameter, max_motion_parameter) ||
        !detail::bounded(emitter.gravity, emitter.gravity, -max_motion_parameter, max_motion_parameter))
        return detail::fail(error, "Invalid particle movement controls");
    if(emitter.perspective){
        const auto& p=*emitter.perspective;
        const auto maximum=detail::movementWeights(emitter.lifetime_max_us,emitter.drag);
        const double speed=std::max(std::abs(p.velocity.min),std::abs(p.velocity.max))+radialSpeedBound;
        const double maxDepthOscillation=2*max_motion_parameter*std::abs(p.positionWaveDepth);
        if(!emitter.extendedBudget||emitter.rope||emitter.circleSequence||
           (emitter.controlOrigin&&emitter.controlOrigin->space!=ControlSpace::Local)||
           !detail::bounded(p.position.min,p.position.max,-1e6,1e6)||
           !detail::bounded(p.velocity.min,p.velocity.max,-velocityLimit,velocityLimit)||
           !detail::bounded(p.gravity,p.gravity,-max_motion_parameter,max_motion_parameter)||
           !detail::bounded(p.origin,p.origin,-1e6,1e6)||!(p.scale>0&&p.scale<=1e6)||
           !(p.radialAxis>=0&&p.radialAxis<=4)||!(p.radialSign==-1||p.radialSign==0||p.radialSign==1)||
           !(p.positionWaveDepth>=-1&&p.positionWaveDepth<=1)||
           (p.positionWaveDepth&&(!emitter.oscillatePosition||emitter.trail))||
           !(p.fov>=1&&p.fov<=179&&p.near>=0.0001&&p.far>p.near&&p.far<=1e6)||
           !(p.inset[0]>=0&&p.inset[0]<=(emitter.box.max[0]-emitter.box.min[0])*.5&&
             p.inset[1]>=0&&p.inset[1]<=(emitter.box.max[1]-emitter.box.min[1])*.5&&
             p.inset[2]>=0&&p.inset[2]<=(p.position.max-p.position.min)*.5)||
           !(speed*maximum.velocity+std::abs(p.gravity)*maximum.gravity+maxDepthOscillation<=998000000))
            return detail::fail(error,"Invalid perspective particle depth controls");
    }
    const double oscillationLimit = emitter.oscillatePosition ? 2 * max_motion_parameter : 0;
    const auto validNoise = [](Range1 speed, Range1 phase, double timeScale) {
        return detail::bounded(speed.min, speed.max, 0, max_motion_parameter) &&
            detail::bounded(phase.min, phase.max, -max_motion_parameter, max_motion_parameter) &&
            detail::bounded(timeScale, timeScale, -max_motion_parameter, max_motion_parameter);
    };
    if (emitter.turbulence) {
        const auto& op = *emitter.turbulence;
        if (!emitter.extendedBudget || !validNoise(op.speed, op.phase, op.timeScale) ||
            !detail::bounded(op.scale, op.scale, 0, 16) || !detail::bounded(op.mask, op.mask, -1, 1))
            return detail::fail(error, "Invalid particle turbulence controls or work budget");
    }
    const auto validPoint=[](const ControlPoint& point){
        return (point.space==ControlSpace::Local||point.space==ControlSpace::World||point.space==ControlSpace::Pointer)&&
            detail::bounded(point.offset,point.offset,-1e6,1e6);
    };
    if(emitter.controlOrigin&&(!emitter.extendedBudget||!validPoint(*emitter.controlOrigin)))
        return detail::fail(error,"Invalid particle emission control point");
    if (emitter.circleSequence) {
        constexpr std::array<double, 2> center{}, axes{1, 1};
        const auto& sequence = *emitter.circleSequence;
        if (!emitter.extendedBudget || !sequence.count || sequence.count > 4096 ||
            !detail::bounded(sequence.bounds.min, sequence.bounds.max, 0, 1) ||
            !detail::bounded(sequence.speed.min, sequence.speed.max, -7000, 7000) ||
            emitter.box.min != center || emitter.box.max != center || emitter.radialAxes != axes ||
            emitter.velocity.min != center || emitter.velocity.max != center || emitter.turbulentVelocity ||
            emitter.drag < 0 || concurrent_bound(emitter) < detail::candidate_bound(emitter) ||
            (emitter.radialEmission && (emitter.radialEmission->sign != center ||
                (radialSpeedBound > 0 && (sequence.speed.min != center || sequence.speed.max != center)))))
            return detail::fail(error, "Invalid planar particle circle sequence");
    }
    if(emitter.controlForces.size()>max_control_forces||(!emitter.controlForces.empty()&&!emitter.extendedBudget))
        return detail::fail(error,"Invalid particle control point forces");
    double forceLimit=0;
    for(const auto& force:emitter.controlForces){
        if(!validPoint(force.target)||!detail::bounded(force.origin,force.origin,-1e6,1e6)||
           !(std::abs(force.strength)<=max_motion_parameter)||!(force.distance>0&&force.distance<=1e6)||
           (force.afterOscillation&&(!emitter.oscillatePosition||force.strength==0)))
            return detail::fail(error,"Invalid particle control point force");
        forceLimit+=std::abs(force.strength);
    }
    if (emitter.vortex) {
        const auto& vortex = *emitter.vortex;
        if (!emitter.extendedBudget || !validPoint(vortex.target) || emitter.drag < 0 ||
            emitter.oscillatePosition ||
            !detail::bounded(vortex.offset,vortex.offset,-1e6,1e6) ||
            !detail::bounded(vortex.distance[0],vortex.distance[1],0,1e6) ||
            !detail::bounded(vortex.speed,vortex.speed,-max_motion_parameter,max_motion_parameter) ||
            !detail::bounded(vortex.centerForce,vortex.centerForce,0,max_motion_parameter) ||
            !(vortex.speed[0] || vortex.speed[1] || vortex.centerForce))
            return detail::fail(error,"Invalid planar particle vortex");
    }
    if (emitter.turbulentVelocity) {
        const auto& init = *emitter.turbulentVelocity;
        if (!emitter.extendedBudget || !validNoise(init.speed, init.phase, init.timeScale) ||
            !detail::bounded(init.scale, init.scale, 0, 2) || !detail::bounded(init.offset, init.offset, -tau, tau) ||
            !detail::bounded(init.forward, init.forward, -1, 1) || !(init.forward[0] || init.forward[1]))
            return detail::fail(error, "Invalid particle turbulent velocity controls");
    }
    if (emitter.oscillatePosition) {
        const auto& osc = *emitter.oscillatePosition;
        if (!emitter.extendedBudget || !detail::bounded(osc.frequency.min, osc.frequency.max, 0, 100) ||
            !detail::bounded(osc.scale.min, osc.scale.max, -max_motion_parameter, max_motion_parameter) ||
            !detail::bounded(osc.phase.min, osc.phase.max, -tau, tau) ||
            !detail::bounded(osc.mask, osc.mask, -1, 1))
            return detail::fail(error, "Invalid particle position oscillator");
    }
    if (emitter.drag < 0) {
        const auto maximum = detail::movementWeights(emitter.lifetime_max_us, emitter.drag);
        for (std::size_t i = 0; i < 2; ++i) {
            const double velocity = std::fmax(std::abs(emitter.velocity.min[i]),std::abs(emitter.velocity.max[i])) +
                                    (emitter.radialAxes[i] != 0 ? radialSpeedBound : 0) +
                                    (emitter.turbulentVelocity ? emitter.turbulentVelocity->speed.max : 0);
            const double acceleration = std::abs(emitter.gravity[i])+forceLimit + (emitter.turbulence ?
                emitter.turbulence->speed.max * std::abs(emitter.turbulence->mask[i]) : 0);
            const double extent = velocity * maximum.velocity + acceleration * maximum.gravity;
            const double extraSpread = emitter.perspective ? 0 :
                std::max(0., emitter.radius.max * emitter.radialAxes[i] - 1000000);
            // Reserve the existing 1M limits for both the birth position and
            // radial spread within the scene transform's 1B coordinate bound.
            if (!(extent <= 998000000-(emitter.controlOrigin?1000000:0)-oscillationLimit-extraSpread))
                return detail::fail(error,"Particle acceleration exceeds scene coordinates");
        }
    }
    if (!detail::bounded(emitter.size.min, emitter.size.max, 0.000001, 4096))
        return detail::fail(error, "Invalid particle size range");
    if (!detail::bounded(emitter.color.min, emitter.color.max, 0, 1))
        return detail::fail(error, "Invalid particle color range");
    if (!detail::bounded(emitter.alpha.min, emitter.alpha.max, 0, 1))
        return detail::fail(error, "Invalid particle alpha range");
    if (!(emitter.sizeExponent > 0 && emitter.sizeExponent <= 64 &&
          emitter.alphaExponent > 0 && emitter.alphaExponent <= 64))
        return detail::fail(error, "Invalid particle initializer exponent");
    if (!(emitter.overbright >= 0 && emitter.overbright <= max_overbright))
        return detail::fail(error, "Invalid particle overbright");
    if (emitter.legacyAppearance) {
        const auto& legacy=*emitter.legacyAppearance;
        if (!emitter.extendedBudget||emitter.perspective||emitter.trail||emitter.rope||
            emitter.radialEmission||emitter.circleSequence||emitter.overbright!=1||
            !(legacy.radialAxis>=0&&legacy.radialAxis<=max_radial_axis)||
            !std::all_of(legacy.palette.begin(),legacy.palette.end(),[](const auto& color){
                return detail::bounded(color,color,0,1);
            })) return detail::fail(error,"Invalid legacy particle material");
    }
    if (!detail::bounded(emitter.radius.min, emitter.radius.max, 0, 1000000) ||
        !detail::bounded(0, emitter.radialAxes[0], 0, max_radial_axis) ||
        !detail::bounded(0, emitter.radialAxes[1], 0, max_radial_axis))
        return detail::fail(error, "Invalid particle radial spread");
    if (!detail::bounded(emitter.rotationDegrees.min, emitter.rotationDegrees.max, -360, 360))
        return detail::fail(error, "Invalid particle rotation range");
    if (emitter.angularMotion) {
        const auto& angular = *emitter.angularMotion;
        if (!detail::bounded(angular.velocity.min, angular.velocity.max, -max_motion_parameter, max_motion_parameter) ||
            !detail::bounded(angular.acceleration, angular.acceleration, -max_motion_parameter, max_motion_parameter) ||
            !detail::bounded(angular.drag, angular.drag, -max_motion_parameter, max_motion_parameter))
            return detail::fail(error, "Invalid particle angular motion");
        if (angular.drag < 0) {
            const auto weights = detail::movementWeights(emitter.lifetime_max_us, angular.drag);
            const double rate = std::max(std::abs(angular.velocity.min), std::abs(angular.velocity.max));
            const double bound = rate * weights.velocity + std::abs(angular.acceleration) * weights.gravity;
            if (!(bound <= 1e8)) return detail::fail(error, "Particle angular acceleration exceeds rotation bound");
        }
    }
    const auto& fades = emitter.lifetimeFade;
    if (emitter.spriteTilt) {
        const auto& tilt = *emitter.spriteTilt;
        if (!emitter.extendedBudget || emitter.perspective || emitter.trail || emitter.rope || emitter.legacyAppearance ||
            !detail::bounded(tilt.rotation.min, tilt.rotation.max, -360, 360) ||
            !detail::bounded(tilt.velocity.min, tilt.velocity.max, -max_motion_parameter, max_motion_parameter) ||
            !detail::bounded(tilt.acceleration, tilt.acceleration, -max_motion_parameter, max_motion_parameter) ||
            !detail::bounded(tilt.drag, tilt.drag, -max_motion_parameter, max_motion_parameter))
            return detail::fail(error, "Invalid orthographic particle tilt");
        if (tilt.drag < 0) {
            const auto weights = detail::movementWeights(emitter.lifetime_max_us, tilt.drag);
            for (std::size_t axis = 0; axis < 2; ++axis) {
                const double rate = std::max(std::abs(tilt.velocity.min[axis]), std::abs(tilt.velocity.max[axis]));
                const double bound = rate * weights.velocity + std::abs(tilt.acceleration[axis]) * weights.gravity;
                if (!(bound <= 1e8)) return detail::fail(error, "Particle tilt acceleration exceeds rotation bound");
            }
        }
    }
    if (emitter.trail) {
        const auto& trail = *emitter.trail;
        if (!emitter.extendedBudget || emitter.oscillatePosition ||
            !detail::bounded(0, trail.length, 0, 16) ||
            !detail::bounded(trail.minLength, trail.maxLength, 0, max_trail_length))
            return detail::fail(error, "Invalid particle trail controls");
    }
    if (emitter.rope) {
        const auto& rope = *emitter.rope;
        if (!emitter.extendedBudget || emitter.trail ||
            !detail::bounded(rope.trailSeconds, rope.trailSeconds, 0, 16) ||
            !(rope.uvScale > 0 && rope.uvScale <= 64) || rope.segments < 1 || rope.segments > 32 ||
            rope.subdivision < 1 || rope.subdivision > 8 || rope_point_bound(emitter) > max_rope_points ||
            (rope.trailSeconds == 0 && (rope.fadeAlpha || rope.fadeSize)))
            return detail::fail(error, "Invalid particle rope controls or geometry budget");
    }
    if (!detail::bounded(0, fades[0], 0, 1) || !detail::bounded(0, fades[1], 0, 1) ||
        fades[0] + fades[1] > 1 || ((fades[0] > 0 || fades[1] > 0) && (emitter.fade_in_us || emitter.fade_out_us)))
        return detail::fail(error, "Invalid particle lifetime fade fractions");
    if ((emitter.poolLimit && (*emitter.poolLimit > maxPool || !emitter.period_us || emitter.burst > *emitter.poolLimit)) ||
        emitter.burst > max_particles ||
        (!emitter.extendedBudget && (emitter.burst || emitter.poolLimit || emitter.oscillateAlpha || emitter.oscillateSize)))
        return detail::fail(error, "Invalid particle pool or burst controls");
    const auto validOscillator = [](const Oscillator& oscillator, double maximum) {
        return detail::bounded(oscillator.frequency.min, oscillator.frequency.max, 0, 100) &&
            detail::bounded(oscillator.phase.min, oscillator.phase.max, -tau, tau) &&
            detail::bounded(oscillator.scale.min, oscillator.scale.max, 0, maximum);
    };
    if (emitter.oscillateAlpha && !validOscillator(*emitter.oscillateAlpha, 1))
        return detail::fail(error, "Invalid particle alpha oscillator");
    if (emitter.oscillateSize && !validOscillator(*emitter.oscillateSize, 4096))
        return detail::fail(error, "Invalid particle size oscillator");
    if (emitter.additionalSizeChanges.size() > max_additional_size_changes ||
        (!emitter.sizeChange && !emitter.additionalSizeChanges.empty()))
        return detail::fail(error, "Invalid particle size transition count");
    if (emitter.sizeChange && !emitter.sizeChange->valid(4096))
        return detail::fail(error, "Invalid particle size transition");
    double maximumChange = emitter.sizeChange ? std::max(emitter.sizeChange->startValue[0], emitter.sizeChange->endValue[0]) : 1;
    for (const auto& change : emitter.additionalSizeChanges) {
        if (!change.valid(4096)) return detail::fail(error, "Invalid particle size transition");
        maximumChange = std::max({maximumChange, change.startValue[0], change.endValue[0]});
    }
    if (!emitter.additionalSizeChanges.empty()) {
        std::array<const LifetimeChange<1>*, 1 + max_additional_size_changes> ordered{};
        ordered[0] = &*emitter.sizeChange;
        for (std::size_t i = 0; i < emitter.additionalSizeChanges.size(); ++i)
            ordered[i + 1] = &emitter.additionalSizeChanges[i];
        const auto end = ordered.begin() + 1 + emitter.additionalSizeChanges.size();
        std::sort(ordered.begin(), end, [](const auto* a, const auto* b) {
            return a->startTime != b->startTime ? a->startTime < b->startTime : a->endTime < b->endTime;
        });
        for (auto at = ordered.begin() + 1; at != end; ++at) {
            const auto& earlier = **(at - 1);
            const auto& later = **at;
            if (earlier.endTime > later.startTime || earlier.endValue[0] != 1 || later.startValue[0] != 1)
                return detail::fail(error, "Particle size transitions require separate intervals and neutral joins");
        }
    }
    const double maximumOscillation = emitter.oscillateSize ? emitter.oscillateSize->scale.max : 1;
    if (std::max(emitter.size.max[0], emitter.size.max[1]) * (maximumChange * maximumOscillation) > 4096)
        return detail::fail(error, "Invalid particle size transition or scale");
    if (emitter.alphaChange && (!emitter.alphaChange->valid(1) || emitter.fade_in_us || emitter.fade_out_us))
        return detail::fail(error, "Invalid particle opacity transition or fade conflict");
    if (emitter.colorChange && !emitter.colorChange->valid(1))
        return detail::fail(error, "Invalid particle color transition");
    if (concurrent_bound(emitter) > (emitter.extendedBudget ? maxPool : legacy_max_particles))
        return detail::fail(error, "Particle candidate limit exceeded");
    budget=motion_budget(emitter,budget==MotionBudget::Expanded,needs_motion_history(emitter,historicalAnchors),
        budget==MotionBudget::SpacedTurbulence);
    const auto tickLimit=emitter.largeVortex?max_large_vortex_ticks:
        budget==MotionBudget::Expanded?max_cached_motion_ticks:max_turbulence_ticks;
    if(motion_tick_bound(emitter,historicalAnchors,budget)>tickLimit)
        return detail::fail(error,"Particle motion step budget exceeded");
    error = nullptr;
    return true;
}

namespace detail {
struct Birth { std::uint64_t index; std::uint32_t lifetime; };
using Births = std::array<Birth, max_analytical_particles>;

// With a fixed saturated lifetime, the accepted pattern repeats every
// ceil(lifetime/period) slots. Event Spawn can request a wider birth window
// without changing the parent's admission, lifetime, or event indices.
inline std::size_t recent_births(const Emitter& emitter, std::uint64_t elapsed, Births& births,
                                 std::uint64_t eventWindow=0) noexcept {
    const auto reserve = concurrent_bound(emitter);
    if (!reserve) return 0;
    std::size_t live = 0;
    const auto window=eventWindow?eventWindow:emitter.lifetime_max_us;
    if (elapsed < window) {
        for (std::uint64_t index = 0; index < emitter.burst; ++index) {
            const auto life = lifetime(emitter, index);
            if (eventWindow||elapsed < life) births[live++] = {index, life};
        }
    }
    if (!emitter.period_us) return live;

    const auto cycle = emission_cycle(emitter);
    const auto windowSlots=eventWindow?(window-1)/emitter.period_us+1:cycle;
    const bool saturated = reserve < candidate_bound(emitter);
    const std::uint64_t through = elapsed / emitter.period_us + 1;
    const std::uint64_t end = emission_end_slot(emitter, elapsed);
    std::uint64_t slot = std::max<std::uint64_t>(emitter.burst != 0, through > windowSlots ? through - windowSlots : 0);
    if (saturated && emitter.burst && slot < cycle) {
        // A fixed-lifetime burst occupies its slots through the first cycle.
        // Once it expires, the regular acceptance phase starts at that boundary.
        const auto initialEnd = std::min<std::uint64_t>(end, reserve - emitter.burst + 1);
        for (; slot < initialEnd; ++slot)
            if (elapsed - slot * emitter.period_us < window)
                births[live++] = {event_at_slot(emitter, slot), emitter.lifetime_max_us};
        slot = cycle;
    }
    while (slot < end) {
        if (saturated && slot % cycle >= reserve) {
            slot += cycle - slot % cycle;
            continue;
        }
        const auto index = event_at_slot(emitter, slot);
        const auto life = lifetime(emitter, index);
        if (elapsed - slot * emitter.period_us < (eventWindow?eventWindow:life)) births[live++] = {index, life};
        ++slot;
    }
    return live;
}
} // namespace detail

struct TimedBirth {
    std::uint64_t index, time;
    std::uint32_t lifetime;
};

// SceneScript supplies one control sample per scene tick. A sample changes
// future emission; the preceding sample governs the interval just completed.
class TimingPlayback {
public:
    const std::vector<TimedBirth>& births() const noexcept { return births_; }

    bool hasNominalCadence(const Emitter& emitter,std::uint64_t sceneUs) const noexcept {
        return nominalCadence_&&through_==sceneUs&&key_&&*key_==scheduleKey(emitter);
    }

    bool advance(const Emitter& emitter,std::uint64_t sceneUs,double rate,double life,const char*& error) {
        constexpr std::uint64_t unit=65536;
        constexpr std::uint64_t maxReplayEvents=65536;
        const auto maximum=timingCapacity(emitter);
        const auto cap=emitter.poolLimit.value_or(maximum);
        if (!(rate>=0&&rate<=2&&life>=0&&life<=2) ||
            life*emitter.lifetime_max_us>max_lifetime_us ||
            emitter.lifetime_min_us==0 || emitter.lifetime_min_us>emitter.lifetime_max_us ||
            emitter.lifetime_max_us>max_lifetime_us ||
            !(emitter.lifetimeExponent>0&&emitter.lifetimeExponent<=64) ||
            !valid_exact_trail_rate(emitter) || emitter.period_us>60000000 ||
            emitter.burst>cap || cap>maximum ||
            emitter.start_us>max_emitter_time_us || emitter.delay_us>max_emitter_time_us ||
            emitter.duration_us>max_emitter_time_us || sceneUs>max_emitter_time_us+UINT32_MAX)
            return detail::fail(error,"Invalid timed particle emission controls");

        const Key key=scheduleKey(emitter);
        const auto ticks=std::uint64_t(std::llround(rate*unit));
        const bool forwards=key_&&*key_==key&&sceneUs>=through_;
        if (forwards&&sceneUs==through_) {
            rate_=ticks;
            life_=life;
            error=nullptr;
            return true;
        }

        const auto begin=emitter.start_us+emitter.delay_us;
        auto next=forwards?next_:0;
        auto credit=forwards?credit_:0;
        const auto elapsedTicks=forwards?rate_:ticks;
        const auto frequency=emitter.rate_hz;
        const auto elapsedRate=elapsedTicks*(frequency?frequency:1);
        const auto birthLife=forwards?life_:life;
        const bool first=sceneUs>=begin&&(!forwards||through_<begin);
        const auto initial=first?(emitter.burst?emitter.burst:unsigned(emitter.period_us&&elapsedRate)):0;
        const auto from=first?begin:through_;
        const auto until=emitter.duration_us?std::min(sceneUs,begin+emitter.duration_us-1):sceneUs;
        const auto threshold=std::uint64_t(frequency?micros_per_second:emitter.period_us)*unit;
        // Split the interval before multiplying. Only the remainder needs
        // sub-second credit when the authored schedule uses an exact frequency.
        const auto eventsThrough=[&](std::uint64_t duration){
            if (frequency) {
                const auto whole=(duration/micros_per_second)*elapsedRate;
                const auto partial=(whole%unit)*micros_per_second+
                    (duration%micros_per_second)*elapsedRate+credit;
                return std::pair{whole/unit+partial/threshold,partial%threshold};
            }
            const auto partial=(duration%threshold)*elapsedRate+credit;
            return std::pair{(duration/threshold)*elapsedRate+partial/threshold,partial%threshold};
        };
        std::uint64_t events=0, skipped=0, nextCredit=credit;
        if (sceneUs>=begin&&threshold&&elapsedRate&&until>from) {
            const auto scheduled=eventsThrough(until-from);
            events=scheduled.first;
            nextCredit=scheduled.second;
            if (!birthLife||!cap) skipped=events;
            else if (events>cap) {
                const auto maximumLife=std::uint64_t(std::llround(emitter.lifetime_max_us*birthLife));
                const auto expiredThrough=sceneUs>=maximumLife?std::min(until,sceneUs-maximumLife):0;
                if (expiredThrough>from) {
                    // In any lifetime-sized window the count is at most the
                    // ceiling of its emission credit. Conservatively include
                    // every previously live birth, or the startup burst.
                    const auto periodic=(maximumLife*elapsedRate+threshold-1)/threshold;
                    const auto startup=first&&maximumLife?initial+(maximumLife-1)*elapsedRate/threshold:0;
                    const auto prior=forwards?births_.size():0;
                    // A wholly nominal history also bounds prior and new
                    // births together, even when the pool is exactly full.
                    const bool fitsNominal=forwards&&nominalCadence_&&elapsedTicks<=unit&&birthLife<=1&&
                        detail::candidate_bound(emitter)<=cap;
                    if (fitsNominal||std::max(periodic+prior,startup)<=cap)
                        skipped=eventsThrough(expiredThrough-from).first;
                }
            }
        }
        const bool mayExceedReplay=events-skipped>maxReplayEvents;
        if (mayExceedReplay&&!emitter.poolLimit)
            return detail::fail(error,"Timed particle seek exceeds replay budget");

        // Keep the previous heap when a frame can fail on replay work or
        // because an emitter without an explicit pool runs out of capacity.
        const bool updateHeap=forwards&&emitter.poolLimit&&!mayExceedReplay;
        std::vector<std::uint64_t> candidateHeap;
        if (forwards&&!updateHeap) candidateHeap=expiryHeap_;
        auto& heap=updateHeap?expiryHeap_:candidateHeap;
        std::vector<TimedBirth> candidateBirths;
        auto& ordered=forwards?births_:candidateBirths;
        const auto oldSize=ordered.size();
        const auto later=[](std::uint64_t a,std::uint64_t b){return a>b;};
        bool expired=false;
        const auto expire=[&](std::uint64_t at){
            while(!heap.empty()&&heap.front()<=at){
                std::pop_heap(heap.begin(),heap.end(),later);
                heap.pop_back();
                expired=true;
            }
        };
        const auto emit=[&](std::uint64_t at){
            const auto index=next++;
            if (!birthLife) return true;
            const auto lifetime=std::uint32_t(std::llround(detail::lifetime(emitter,index)*birthLife));
            if (!lifetime) return true;
            expire(at);
            if (heap.size()==cap) return emitter.poolLimit.has_value();
            const auto expiry=at+lifetime;
            // Skipped here only for presentation. These births still occupy
            // pool slots until expiry while replaying the interval.
            if (expiry>sceneUs) ordered.push_back({index,at,lifetime});
            heap.push_back(expiry);
            std::push_heap(heap.begin(),heap.end(),later);
            return true;
        };
        if (skipped) {
            // All skipped attempts are expired and none could block a later
            // birth. Advance their IDs without allocating or sampling them.
            next+=initial+skipped;
        } else {
            for (std::uint32_t i=0;i<initial;++i) {
                if (!emit(begin)) {
                    ordered.resize(oldSize);
                    return detail::fail(error,"Timed particle capacity exceeded");
                }
            }
        }
        std::uint64_t work=0;
        for (std::uint64_t i=skipped+1;i<=events;) {
            if (++work>maxReplayEvents) {
                ordered.resize(oldSize);
                return detail::fail(error,"Timed particle seek exceeds replay budget");
            }
            std::uint64_t offset;
            if (events>maxReplayEvents) {
                // Split the product before rounding up. If the credit exceeds
                // the remainder, rounding up a negative fraction rounds toward zero.
                const auto scale=frequency?std::uint64_t(micros_per_second):threshold;
                const auto units=frequency?i*unit:i;
                const auto whole=(units/elapsedRate)*scale;
                const auto partial=(units%elapsedRate)*scale;
                offset=partial>=credit?whole+(partial-credit+elapsedRate-1)/elapsedRate:
                    whole-(credit-partial)/elapsedRate;
            } else {
                offset=(i*threshold-credit+elapsedRate-1)/elapsedRate;
            }
            const auto at=from+offset;
            if (emitter.poolLimit&&heap.size()==cap&&heap.front()>at) {
                // At capacity every attempt before the first expiry is
                // rejected, even when the lifetime sampler would return zero.
                const auto last=eventsThrough(std::min(until,heap.front()-1)-from).first;
                next+=last-i+1;
                i=last+1;
                continue;
            }
            if (!emit(at)) {
                ordered.resize(oldSize);
                return detail::fail(error,"Timed particle capacity exceeded");
            }
            ++i;
        }
        expire(sceneUs);
        if (expired) ordered.erase(std::remove_if(ordered.begin(),ordered.end(),[sceneUs](const TimedBirth& birth){
            return birth.time+birth.lifetime<=sceneUs;
        }),ordered.end());
        if (!forwards) births_=std::move(candidateBirths);
        if (!updateHeap) expiryHeap_=std::move(candidateHeap);
        key_=key;
        through_=sceneUs;
        next_=next;
        credit_=nextCredit;
        // The previous controls govern the interval just evaluated. A rate
        // at most one preserves a full period between attempts, even across
        // changes in rate. Lifetime scaling must also preserve the age bound.
        nominalCadence_=(!forwards||nominalCadence_)&&elapsedTicks<=unit&&birthLife<=1;
        rate_=ticks;
        life_=life;
        error=nullptr;
        return true;
    }
private:
    static std::uint32_t timingCapacity(const Emitter& emitter) noexcept {
        return supports_expanded_analytical_trails(emitter) ?
            max_large_analytical_trail_particles : max_analytical_particles;
    }
    struct Key {
        std::uint64_t seed,start,delay,duration;
        std::uint32_t period,frequency,minLife,maxLife,burst,pool,capacity;
        double exponent;
        bool operator==(const Key& other) const noexcept {
            return seed==other.seed&&start==other.start&&delay==other.delay&&duration==other.duration&&
                period==other.period&&frequency==other.frequency&&minLife==other.minLife&&
                maxLife==other.maxLife&&burst==other.burst&&
                pool==other.pool&&capacity==other.capacity&&exponent==other.exponent;
        }
    };
    static Key scheduleKey(const Emitter& emitter) noexcept {
        return {emitter.seed,emitter.start_us,emitter.delay_us,emitter.duration_us,
                emitter.period_us,emitter.rate_hz,emitter.lifetime_min_us,emitter.lifetime_max_us,emitter.burst,
                emitter.poolLimit.value_or(UINT32_MAX),timingCapacity(emitter),emitter.lifetimeExponent};
    }
    std::optional<Key> key_;
    std::vector<TimedBirth> births_;
    std::vector<std::uint64_t> expiryHeap_;
    std::uint64_t through_=0,next_=0,credit_=0,rate_=0;
    double life_=1;
    bool nominalCadence_=false;
};

// History for a variable-lifetime saturated emitter. The cursor counts scheduled
// attempts even when full. A frame may sample twice or move backwards without
// changing birth decisions. Capacity and replay work are bounded independently.
class MotionPlayback;
class PoolPlayback {
    friend bool evaluate(const Emitter&, std::uint64_t, Particle*, std::size_t,
                         std::size_t&, const char*&, PoolPlayback*, const ControlContext*,
                         std::vector<detail::MotionHistory>*, bool, MotionPlayback*, MotionBudget,const TimingPlayback*);
    struct Key {
        std::uint64_t seed, duration;
        std::uint32_t period, minLife, maxLife, cap, burst;
        double lifetimeExponent;
        bool operator==(const Key& other) const noexcept {
            return seed == other.seed && duration == other.duration && period == other.period && minLife == other.minLife &&
                maxLife == other.maxLife && cap == other.cap && burst == other.burst &&
                lifetimeExponent == other.lifetimeExponent;
        }
    };
    std::optional<Key> key_;
    std::uint64_t next_ = 0;
    std::vector<detail::Birth> current_;
    struct ActiveBirth { detail::Birth birth; std::uint64_t expiry; };
    std::vector<ActiveBirth> heap_;

    bool collect(const Emitter& emitter, std::uint64_t elapsed, detail::Births& births,
                 std::size_t& count, const char*& error) {
        const auto period = emitter.period_us;
        const Key key{emitter.seed, emitter.duration_us, period, emitter.lifetime_min_us, emitter.lifetime_max_us,
            *emitter.poolLimit, emitter.burst, emitter.lifetimeExponent};
        const std::uint64_t end = detail::event_at_slot(emitter, detail::emission_end_slot(emitter, elapsed));
        const bool same = key_ && *key_ == key;
        const bool forwards = same && next_ <= end;
        const auto active = [&](const detail::Birth& birth) -> ActiveBirth {
            const auto deathSlot = detail::emission_slot(emitter, birth.index) +
                (std::uint64_t(birth.lifetime) + period - 1) / period;
            return {birth, detail::event_at_slot(emitter, deathSlot)};
        };
        const auto later = [](const ActiveBirth& a, const ActiveBirth& b) { return a.expiry > b.expiry; };
        heap_.resize(key.cap);
        auto& current = heap_;
        std::size_t live = 0;
        std::uint64_t next = 0;
        if (forwards) {
            next = next_;
            live = current_.size();
            std::transform(current_.begin(), current_.end(), current.begin(), active);
            std::make_heap(current.begin(), current.begin() + live, later);
        }
        constexpr std::size_t maxReplayEvents = 65536;
        std::size_t work = 0;
        while (next < end) {
            if (++work > maxReplayEvents) return detail::fail(error, "Particle pool seek exceeds replay budget");
            while (live && current.front().expiry <= next) {
                std::pop_heap(current.begin(), current.begin() + live, later);
                --live;
            }
            if (live == key.cap) next = std::min(end, current.front().expiry);
            else {
                current[live++] = active({next, detail::lifetime(emitter, next)});
                std::push_heap(current.begin(), current.begin() + live, later);
                ++next;
            }
        }
        // The simulation heap is ordered by expiry. Draw surviving sprites in
        // birth order, so translucent layering and emitted IDs stay stable.
        std::sort(current.begin(), current.begin() + live,
            [](const ActiveBirth& a, const ActiveBirth& b) { return a.birth.index < b.birth.index; });
        // Retain the state at the last processed slot. Sampling later within
        // that slot may expire a sprite, but must leave the cached births intact.
        if (!same || forwards) {
            current_.resize(live);
            std::transform(current.begin(), current.begin() + live, current_.begin(),
                [](const ActiveBirth& entry) { return entry.birth; });
            key_ = key;
            next_ = next;
        }
        count = 0;
        for (std::size_t i = 0; i < live; ++i) {
            const auto& birth = current[i].birth;
            if (elapsed - detail::emission_slot(emitter, birth.index) * period < birth.lifetime)
                births[count++] = birth;
        }
        return true;
    }
};

class MotionPlayback {
    friend bool evaluate(const Emitter&, std::uint64_t, Particle*, std::size_t,
                         std::size_t&, const char*&, PoolPlayback*, const ControlContext*,
                         std::vector<detail::MotionHistory>*, bool, MotionPlayback*, MotionBudget,const TimingPlayback*);

    struct Settings {
        std::uint64_t startUs, seed;
        std::array<double,13> movement;
        std::array<std::array<double,8>,max_control_forces> forces{};
        std::array<double,11> vortex;

        explicit Settings(const Emitter& emitter)
            : startUs(emitter.start_us), seed(emitter.seed) {
            const auto turbulence=emitter.turbulence.value_or(Turbulence{});
            movement={emitter.drag,emitter.gravity[0],emitter.gravity[1],double(detail::activeTurbulence(emitter)),
                turbulence.phase.min,turbulence.phase.max,turbulence.speed.min,turbulence.speed.max,
                turbulence.scale,turbulence.timeScale,turbulence.mask[0],turbulence.mask[1],
                double(emitter.controlForces.size())};
            for(std::size_t index=0;index<emitter.controlForces.size();++index){
                const auto& force=emitter.controlForces[index];
                forces[index]={double(force.target.space),force.target.offset[0],force.target.offset[1],
                    force.origin[0],force.origin[1],force.strength,force.distance,double(force.afterOscillation)};
            }
            const auto field=emitter.vortex.value_or(Vortex{});
            vortex={double(emitter.vortex.has_value()),double(field.target.space),field.target.offset[0],
                field.target.offset[1],field.offset[0],field.offset[1],field.distance[0],field.distance[1],
                field.speed[0],field.speed[1],field.centerForce};
        }

        bool matches(const Settings& other) const noexcept {
            if(startUs!=other.startUs||seed!=other.seed||
               !detail::same_motion_values(movement,other.movement)||
               !detail::same_motion_values(vortex,other.vortex))return false;
            for(std::size_t index=0;index<forces.size();++index)
                if(!detail::same_motion_values(forces[index],other.forces[index]))return false;
            return true;
        }
    };

    struct State {
        std::optional<Settings> settings;
        std::optional<ControlContext> controls;
        std::vector<detail::MotionCheckpoint> previous, next;
        std::uint64_t revision=0, throughUs=0;
    };
    std::unique_ptr<State> state_;

    static bool usesControlSpace(const Emitter& emitter, ControlSpace space) noexcept {
        return (emitter.controlOrigin&&emitter.controlOrigin->space==space)||
            (emitter.vortex&&emitter.vortex->target.space==space)||
            std::any_of(emitter.controlForces.begin(),emitter.controlForces.end(),
                [space](const auto& force){return force.target.space==space;});
    }

    static bool sameControls(const std::optional<ControlContext>& a,
                             const std::optional<ControlContext>& b) noexcept {
        if(bool(a)!=bool(b))return false;
        if(!a)return true;
        const auto transform=[](const ControlContext& c){
            return std::array{c.sceneSize[0],c.sceneSize[1],c.origin[0],c.origin[1],
                c.inverseScale[0],c.inverseScale[1],c.worldCenter[0],c.worldCenter[1],
                c.cosine,c.sine,c.cameraCosine,c.cameraSine,c.cameraZoom};
        };
        return a->trace==b->trace&&a->sceneStartUs==b->sceneStartUs&&a->warmupUs==b->warmupUs&&
            detail::same_motion_values(transform(*a),transform(*b));
    }

    State& begin(const Emitter& emitter,const ControlContext* control,std::uint64_t time,std::size_t live) {
        if(!state_)state_=std::make_unique<State>();
        auto& state=*state_;
        const Settings settings(emitter);
        std::optional<ControlContext> controls;
        const bool pointer=control&&usesControlSpace(emitter,ControlSpace::Pointer);
        if(pointer||(control&&usesControlSpace(emitter,ControlSpace::World)))controls=*control;
        if(controls&&!pointer)controls->trace=nullptr;
        const auto* trace=pointer?control->trace:nullptr;
        // The previous births are ordered. Their oldest birth and the evaluated
        // time bound all pointer reads that contributed to these checkpoints.
        if(!state.settings||!settings.matches(*state.settings)||!sameControls(controls,state.controls)||
           (trace&&!state.previous.empty()&&!trace->unchangedBetween(state.revision,
                detail::controlSampleTime(*control,state.previous.front().birthUs-emitter.start_us),
                state.throughUs)))state.previous.clear();
        state.settings=settings;
        state.controls=controls;
        state.revision=trace?trace->revision():0;
        state.throughUs=trace?detail::controlSampleTime(*control,time-emitter.start_us):0;
        state.next.resize(live);
        return state;
    }
};

inline bool evaluate(const Emitter& emitter, std::uint64_t scene_us,
                     Particle* output, std::size_t capacity, std::size_t& count,
                     const char*& error, PoolPlayback* playback = nullptr,const ControlContext* control=nullptr,
                     std::vector<detail::MotionHistory>* histories=nullptr,bool historicalAnchors=true,
                     MotionPlayback* motionPlayback=nullptr,MotionBudget budget=MotionBudget::Legacy,
                     const TimingPlayback* timing=nullptr) {
    if (emitter.rate_hz && !timing)
        return detail::fail(error, "Exact particle trails require timing state");
    if (histories||(timing&&budget!=MotionBudget::Legacy&&!timing->hasNominalCadence(emitter,scene_us)))
        budget=MotionBudget::Legacy;
    if (!valid(emitter,error,histories && historicalAnchors,budget)) return false;
    const bool started = scene_us >= emitter.start_us && scene_us - emitter.start_us >= emitter.delay_us;
    const auto elapsed = started ? scene_us - emitter.start_us - emitter.delay_us : 0;
    const bool expired = emitter.duration_us && elapsed >= emitter.duration_us + emitter.lifetime_max_us;
    if (!started || expired || !concurrent_bound(emitter)) {
        if(histories)histories->clear();
        if(motionPlayback&&motionPlayback->state_)motionPlayback->state_->previous.clear();
        count = 0;
        return true;
    }

    detail::Births births;
    std::size_t live = 0;
    if (timing) live=timing->births().size();
    else if (needs_pool_playback(emitter)) {
        PoolPlayback temporary;
        if (!(playback ? playback : &temporary)->collect(emitter, elapsed, births, live, error)) return false;
    } else live = detail::recent_births(emitter, elapsed, births);

    // Failure preserves the caller's count and output storage.
    if (live > capacity) return detail::fail(error, "Insufficient particle output capacity");
    if (live != 0 && output == nullptr) return detail::fail(error, "Null particle output");
    if(histories)histories->resize(motion_tick_bound(emitter)>0 ? live : 0);
    auto* motion=motionPlayback&&!histories&&uses_integrated_motion(emitter)
        ? &motionPlayback->begin(emitter,control,scene_us,live) : nullptr;
    std::size_t previous=0;
    for (std::size_t i = 0; i < live; ++i) {
        const auto birth = timing ? detail::Birth{timing->births()[i].index,timing->births()[i].lifetime} : births[i];
        const auto birth_us = timing ? timing->births()[i].time :
            emitter.start_us + emitter.delay_us + detail::emission_slot(emitter, birth.index) * emitter.period_us;
        const auto age=scene_us-birth_us;
        auto* history=histories&&!histories->empty()?&(*histories)[i]:nullptr;
        if(history)history->steps.resize(age*60/1000000+1);
        const detail::MotionCheckpoint* prior=nullptr;
        if(motion){
            while(previous<motion->previous.size()&&motion->previous[previous].birthIndex<birth.index)++previous;
            if(previous<motion->previous.size()&&motion->previous[previous].birthIndex==birth.index)
                prior=&motion->previous[previous];
        }
        output[i] = detail::particle(emitter,birth.index,birth_us,age,birth.lifetime,control,history,prior,
                                    motion?&motion->next[i]:nullptr);
    }
    if(motion)motion->previous.swap(motion->next);
    count = live;
    error = nullptr;
    return true;
}
} // namespace liveshell_particle2d
