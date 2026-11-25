// Authored sprite emitters in a parsed wallpaper manifest. GPL-3.0.
#pragma once

#include "liveshell_content.hpp"
#include "liveshell_layers.hpp"
#include "liveshell_particle2d.hpp"
extern "C" {
#include "quickjs.h"
}
#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <optional>
#include <string>
#include <string_view>

namespace liveshell_particle_content {
namespace detail {
struct Value {
    JSContext* ctx;
    JSValue value;
    Value(JSContext* context, JSValue v) : ctx(context), value(v) {}
    ~Value() { JS_FreeValue(ctx, value); }
    Value(const Value&) = delete;
    Value& operator=(const Value&) = delete;
};

inline bool number(JSContext* ctx, JSValueConst value, double& out) {
    return JS_IsNumber(value) && JS_ToFloat64(ctx, &out, value) == 0 && std::isfinite(out);
}

template<class UInt>
bool integer(JSContext* ctx, JSValueConst value, UInt maximum, UInt& out) {
    double n = 0;
    if (!number(ctx, value, n) || n < 0 || n > static_cast<double>(maximum) || std::floor(n) != n)
        return false;
    out = static_cast<UInt>(n);
    return true;
}

template<class UInt>
bool integerField(JSContext* ctx, JSValueConst object, const char* field, UInt maximum, UInt& out) {
    Value value(ctx, JS_GetPropertyStr(ctx, object, field));
    return integer(ctx, value.value, maximum, out);
}

inline bool arrayLength(JSContext* ctx, JSValueConst array, std::uint32_t size) {
    if (!JS_IsArray(ctx, array)) return false;
    std::uint32_t length = 0;
    return integerField(ctx, array, "length", size, length) && length == size;
}

template<std::size_t N>
bool vector(JSContext* ctx, JSValueConst array, std::array<double, N>& out) {
    if (!arrayLength(ctx, array, N)) return false;
    for (std::uint32_t i = 0; i < N; ++i) {
        Value value(ctx, JS_GetPropertyUint32(ctx, array, i));
        if (!number(ctx, value.value, out[i])) return false;
    }
    return true;
}

template<std::size_t N>
bool vectorRange(JSContext* ctx, JSValueConst object, const char* field,
                 std::array<double, N>& min, std::array<double, N>& max) {
    Value range(ctx, JS_GetPropertyStr(ctx, object, field));
    if (!arrayLength(ctx, range.value, 2)) return false;
    Value low(ctx, JS_GetPropertyUint32(ctx, range.value, 0));
    Value high(ctx, JS_GetPropertyUint32(ctx, range.value, 1));
    return vector(ctx, low.value, min) && vector(ctx, high.value, max);
}

inline bool exactShape(JSContext* ctx, JSValueConst object, std::uint32_t expected) {
    if (!JS_IsObject(object) || JS_IsArray(ctx, object)) return false;
    // Each field is required by the readers below. Reject extras too.
    JSPropertyEnum* keys = nullptr;
    std::uint32_t count = 0;
    const bool valid = JS_GetOwnPropertyNames(ctx, &keys, &count, object, JS_GPN_STRING_MASK) == 0 && count == expected;
    if (keys) JS_FreePropertyEnum(ctx, keys, count);
    return valid;
}

inline bool spriteType(JSContext* ctx, JSValueConst object) {
    Value type(ctx, JS_GetPropertyStr(ctx, object, "type"));
    if (!JS_IsString(type.value)) return false;
    std::size_t size = 0;
    const char* text = JS_ToCStringLen(ctx, &size, type.value);
    const bool valid = text && size == 8 && std::memcmp(text, "sprite2d", 8) == 0;
    if (text) JS_FreeCString(ctx, text);
    return valid;
}

inline bool readStyle(JSContext* ctx, JSValueConst style, liveshell_particle2d::Emitter& emitter,
                      std::uint32_t& warmupUs) {
    if (!exactShape(ctx, style, 6)) return false;
    Value radius(ctx, JS_GetPropertyStr(ctx, style, "radius"));
    Value axes(ctx, JS_GetPropertyStr(ctx, style, "radialAxes"));
    Value rotation(ctx, JS_GetPropertyStr(ctx, style, "rotationDegrees"));
    Value fades(ctx, JS_GetPropertyStr(ctx, style, "lifetimeFade"));
    Value linked(ctx, JS_GetPropertyStr(ctx, style, "linkedSize"));
    std::array<double, 2> radialRange{}, rotationRange{};
    if (!vector(ctx, radius.value, radialRange) || !vector(ctx, axes.value, emitter.radialAxes) ||
        !vector(ctx, rotation.value, rotationRange) || !vector(ctx, fades.value, emitter.lifetimeFade) ||
        !JS_IsBool(linked.value) || !integerField(ctx, style, "warmupUs", 60000000u, warmupUs)) return false;
    emitter.radius = {radialRange[0], radialRange[1]};
    emitter.rotationDegrees = {rotationRange[0], rotationRange[1]};
    emitter.linkedSize = JS_ToBool(ctx, linked.value) == 1;
    return true;
}

inline bool readAtlas(JSContext* ctx, JSValueConst value, int version, liveshell_particle2d::Atlas& atlas) {
    Value border(ctx, JS_GetPropertyStr(ctx, value, "border"));
    Value blendFrames(ctx, JS_GetPropertyStr(ctx, value, "blendFrames"));
    Value multiplier(ctx, JS_GetPropertyStr(ctx, value, "sequenceMultiplier"));
    Value sheet(ctx, JS_GetPropertyStr(ctx, value, "sheet"));
    const bool padded = !JS_IsUndefined(border.value);
    const bool stepped = !JS_IsUndefined(blendFrames.value);
    const bool scaled = !JS_IsUndefined(multiplier.value);
    const bool fullSheet = !JS_IsUndefined(sheet.value);
    if (!exactShape(ctx, value, 2u + padded + stepped + scaled + fullSheet)) return false;
    std::uint32_t borderSize = 0;
    if (padded && (version < 48 || !integer(ctx, border.value, 1u, borderSize) || borderSize != 1)) return false;
    Value mode(ctx, JS_GetPropertyStr(ctx, value, "mode"));
    Value assets(ctx, JS_GetPropertyStr(ctx, value, "assets"));
    std::uint32_t count = 0;
    if (!JS_IsString(mode.value) || !JS_IsArray(ctx, assets.value) ||
        !integerField(ctx, assets.value, "length", std::uint32_t(liveshell_particle2d::max_atlas_frames), count) || count < 2) return false;
    std::size_t length = 0;
    const char* text = JS_ToCStringLen(ctx, &length, mode.value);
    const bool sequence = text && length == 8 && std::memcmp(text, "sequence", length) == 0;
    const bool random = text && length == 11 && std::memcmp(text, "randomframe", length) == 0;
    if (text) JS_FreeCString(ctx, text);
    if (!sequence && !random) return false;
    if (stepped && (version < liveshell_content::steppedParticleAtlasManifestVersion || !sequence ||
        !JS_IsBool(blendFrames.value) || JS_ToBool(ctx, blendFrames.value))) return false;
    if (scaled && (version < liveshell_content::particleSequenceSpeedManifestVersion || !sequence ||
        !number(ctx, multiplier.value, atlas.sequenceMultiplier) ||
        !(atlas.sequenceMultiplier > 0 && atlas.sequenceMultiplier <= 64))) return false;
    atlas.sequence = sequence;
    atlas.border = padded;
    atlas.blendFrames = !stepped;
    atlas.frames.reserve(count);
    for (std::uint32_t i = 0; i < count; ++i) {
        Value asset(ctx, JS_GetPropertyUint32(ctx, assets.value, i));
        std::uint32_t index = 0;
        if (!integer(ctx, asset.value, 1023u, index)) return false;
        atlas.frames.push_back(int(index));
    }
    if(fullSheet){
        if(version<liveshell_content::fullParticleSheetManifestVersion||padded||
           !exactShape(ctx,sheet.value,3)||
           !std::all_of(atlas.frames.begin(),atlas.frames.end(),[&](int frame){return frame==atlas.frames.front();}))
            return false;
        Value origins(ctx,JS_GetPropertyStr(ctx,sheet.value,"origins"));
        Value extent(ctx,JS_GetPropertyStr(ctx,sheet.value,"extent"));
        Value repeat(ctx,JS_GetPropertyStr(ctx,sheet.value,"repeat"));
        std::uint32_t originCount=0;
        auto& windows=atlas.sheet.emplace();
        if(!JS_IsArray(ctx,origins.value)||!integerField(ctx,origins.value,"length",count,originCount)||originCount!=count||
           !vector(ctx,extent.value,windows.extent)||!liveshell_particle2d::validSheetExtent(windows.extent)||
           !JS_IsBool(repeat.value))return false;
        windows.repeat=JS_ToBool(ctx,repeat.value)==1;
        windows.origins.resize(count);
        for(std::uint32_t i=0;i<count;++i){
            Value origin(ctx,JS_GetPropertyUint32(ctx,origins.value,i));
            if(!vector(ctx,origin.value,windows.origins[i])||
               !liveshell_particle2d::validSheetOrigin(windows.origins[i]))return false;
        }
    }
    return true;
}

inline bool readRange(JSContext* ctx, JSValueConst object, const char* field, liveshell_particle2d::Range1& out) {
    Value value(ctx, JS_GetPropertyStr(ctx, object, field));
    std::array<double, 2> endpoints{};
    if (!vector(ctx, value.value, endpoints)) return false;
    out = {endpoints[0], endpoints[1]};
    return true;
}

inline bool readPerspective(JSContext* ctx,JSValueConst object,int version,liveshell_particle2d::Perspective& out) {
    Value depthWave(ctx,JS_GetPropertyStr(ctx,object,"positionWaveDepth"));
    const bool hasDepthWave=!JS_IsUndefined(depthWave.value);
    if(!exactShape(ctx,object,11+hasDepthWave)||
       (hasDepthWave&&(version<liveshell_content::particleDepthOscillationManifestVersion||
           !number(ctx,depthWave.value,out.positionWaveDepth)||!out.positionWaveDepth)))return false;
    Value inset(ctx,JS_GetPropertyStr(ctx,object,"inset"));
    if(!vector(ctx,inset.value,out.inset)||!readRange(ctx,object,"position",out.position)||
       !readRange(ctx,object,"velocity",out.velocity))return false;
    const auto read=[&](const char* key,double& destination){
        Value value(ctx,JS_GetPropertyStr(ctx,object,key));
        return number(ctx,value.value,destination);
    };
    return read("gravity",out.gravity)&&read("radialAxis",out.radialAxis)&&read("radialSign",out.radialSign)&&
        read("origin",out.origin)&&read("scale",out.scale)&&read("fov",out.fov)&&
        read("near",out.near)&&read("far",out.far);
}

inline bool readOscillator(JSContext* ctx, JSValueConst object, liveshell_particle2d::Oscillator& oscillator) {
    return readRange(ctx, object, "frequency", oscillator.frequency) &&
        readRange(ctx, object, "scale", oscillator.scale) && readRange(ctx, object, "phase", oscillator.phase);
}

template<class Motion>
bool readTurbulenceFields(JSContext* ctx, JSValueConst object, Motion& motion) {
    Value scale(ctx, JS_GetPropertyStr(ctx, object, "scale"));
    Value timeScale(ctx, JS_GetPropertyStr(ctx, object, "timeScale"));
    return readRange(ctx, object, "speed", motion.speed) && readRange(ctx, object, "phase", motion.phase) &&
        number(ctx, scale.value, motion.scale) && number(ctx, timeScale.value, motion.timeScale);
}

inline bool readTurbulence(JSContext* ctx, JSValueConst object, liveshell_particle2d::Turbulence& motion) {
    if (!exactShape(ctx, object, 5)) return false;
    Value mask(ctx, JS_GetPropertyStr(ctx, object, "mask"));
    return readTurbulenceFields(ctx, object, motion) && vector(ctx, mask.value, motion.mask);
}

inline bool readTurbulentVelocity(JSContext* ctx, JSValueConst object, liveshell_particle2d::TurbulentVelocity& motion) {
    if (!exactShape(ctx, object, 6)) return false;
    Value forward(ctx, JS_GetPropertyStr(ctx, object, "forward"));
    Value offset(ctx, JS_GetPropertyStr(ctx, object, "offset"));
    return readTurbulenceFields(ctx, object, motion) && vector(ctx, forward.value, motion.forward) &&
        number(ctx, offset.value, motion.offset);
}

inline bool readTrail(JSContext* ctx, JSValueConst object, liveshell_particle2d::Trail& trail) {
    if (!exactShape(ctx, object, 3)) return false;
    Value length(ctx, JS_GetPropertyStr(ctx, object, "length"));
    Value minLength(ctx, JS_GetPropertyStr(ctx, object, "minLength"));
    Value maxLength(ctx, JS_GetPropertyStr(ctx, object, "maxLength"));
    return number(ctx, length.value, trail.length) &&
        number(ctx, minLength.value, trail.minLength) &&
        number(ctx, maxLength.value, trail.maxLength);
}

inline bool readRope(JSContext* ctx, JSValueConst object, liveshell_particle2d::Rope& rope) {
    if (!exactShape(ctx, object, 9)) return false;
    Value seconds(ctx, JS_GetPropertyStr(ctx, object, "trailSeconds"));
    Value uvScale(ctx, JS_GetPropertyStr(ctx, object, "uvScale"));
    const auto boolean = [&](const char* key, bool& result) {
        Value value(ctx, JS_GetPropertyStr(ctx, object, key));
        if (!JS_IsBool(value.value)) return false;
        result = JS_ToBool(ctx, value.value) != 0;
        return true;
    };
    return number(ctx, seconds.value, rope.trailSeconds) && number(ctx, uvScale.value, rope.uvScale) &&
        integerField(ctx, object, "segments", 32u, rope.segments) &&
        integerField(ctx, object, "subdivision", 8u, rope.subdivision) &&
        boolean("scroll", rope.scroll) && boolean("smooth", rope.smooth) && boolean("fadeAlpha", rope.fadeAlpha) &&
        boolean("fadeSize", rope.fadeSize) && boolean("repeat", rope.repeat);
}

inline bool readControlPoint(JSContext* ctx, JSValueConst object, liveshell_particle2d::ControlPoint& point) {
    using liveshell_particle2d::ControlSpace;
    if (!exactShape(ctx, object, 2)) return false;
    Value space(ctx, JS_GetPropertyStr(ctx, object, "space"));
    Value offset(ctx, JS_GetPropertyStr(ctx, object, "offset"));
    if (!JS_IsString(space.value) || !vector(ctx, offset.value, point.offset)) return false;
    std::size_t length = 0;
    const char* name = JS_ToCStringLen(ctx, &length, space.value);
    if (!name) return false;
    const std::string_view value(name, length);
    const bool valid = value == "local" || value == "world" || value == "pointer";
    if (valid) point.space = value == "local" ? ControlSpace::Local :
        value == "world" ? ControlSpace::World : ControlSpace::Pointer;
    JS_FreeCString(ctx, name);
    return valid;
}

inline bool readControlForces(JSContext* ctx, JSValueConst array, int version,
                              std::vector<liveshell_particle2d::ControlForce>& forces) {
    std::uint32_t length = 0;
    if (!JS_IsArray(ctx, array) || !integerField(ctx, array, "length", 4u, length) || !length)
        return false;
    forces.reserve(length);
    for (std::uint32_t i = 0; i < length; ++i) {
        Value item(ctx, JS_GetPropertyUint32(ctx, array, i));
        Value order(ctx, JS_GetPropertyStr(ctx, item.value, "afterOscillation"));
        const bool afterOscillation = !JS_IsUndefined(order.value);
        if (!exactShape(ctx, item.value, afterOscillation ? 5 : 4) ||
            (afterOscillation && (version < liveshell_content::orderedParticleForceManifestVersion ||
                !JS_IsBool(order.value) || JS_ToBool(ctx, order.value) != 1))) return false;
        Value target(ctx, JS_GetPropertyStr(ctx, item.value, "target"));
        Value origin(ctx, JS_GetPropertyStr(ctx, item.value, "origin"));
        Value strength(ctx, JS_GetPropertyStr(ctx, item.value, "strength"));
        Value distance(ctx, JS_GetPropertyStr(ctx, item.value, "distance"));
        auto& force = forces.emplace_back();
        force.afterOscillation = afterOscillation;
        if (!readControlPoint(ctx, target.value, force.target) || !vector(ctx, origin.value, force.origin) ||
            !number(ctx, strength.value, force.strength) || !number(ctx, distance.value, force.distance))
            return false;
    }
    return true;
}

template<std::size_t N>
bool decodeChange(JSContext* ctx, JSValueConst value, liveshell_particle2d::LifetimeChange<N>& result) {
    if (!exactShape(ctx, value, 3)) return false;
    Value times(ctx, JS_GetPropertyStr(ctx, value, "time"));
    Value start(ctx, JS_GetPropertyStr(ctx, value, "start"));
    Value end(ctx, JS_GetPropertyStr(ctx, value, "end"));
    std::array<double, 2> interval{};
    if (!vector(ctx, times.value, interval) || !vector(ctx, start.value, result.startValue) ||
        !vector(ctx, end.value, result.endValue)) return false;
    result.startTime = interval[0];
    result.endTime = interval[1];
    return true;
}

template<std::size_t N>
bool readChange(JSContext* ctx, JSValueConst object, const char* name, int version,
                std::optional<liveshell_particle2d::LifetimeChange<N>>& change) {
    Value value(ctx, JS_GetPropertyStr(ctx, object, name));
    if (JS_IsUndefined(value.value)) return true;
    return version >= 51 && decodeChange(ctx, value.value, change.emplace());
}

inline bool parameters(JSContext* ctx, JSValueConst object, int version, liveshell_particle2d::Emitter& emitter,
                       std::uint32_t& warmupUs, std::optional<liveshell_particle2d::Atlas>& atlas,
                       bool isRoot) {
    std::uint32_t seed = 0;
    constexpr std::uint32_t maxDuration = 60000000;
    const bool expandedRange = version >= liveshell_content::expandedParticleRangeManifestVersion;
    const auto maxLifetime = expandedRange ? liveshell_particle2d::max_lifetime_us : maxDuration;
    if (!JS_IsObject(object) || JS_IsArray(ctx, object)) return false;
    Value perspective(ctx,JS_GetPropertyStr(ctx,object,"perspective"));
    if(!JS_IsUndefined(perspective.value)&&
       (version<liveshell_content::particlePerspectiveManifestVersion||
        !readPerspective(ctx,perspective.value,version,emitter.perspective.emplace())))return false;
    Value appearance(ctx,JS_GetPropertyStr(ctx,object,"legacyAppearance"));
    const bool hasLegacyAppearance=!JS_IsUndefined(appearance.value);
    if(hasLegacyAppearance){
        if(version<liveshell_content::legacyParticleMaterialManifestVersion||
           !exactShape(ctx,appearance.value,2))return false;
        auto& legacy=emitter.legacyAppearance.emplace();
        Value palette(ctx,JS_GetPropertyStr(ctx,appearance.value,"palette"));
        Value radialAxis(ctx,JS_GetPropertyStr(ctx,appearance.value,"radialAxis"));
        if(!arrayLength(ctx,palette.value,2)||!number(ctx,radialAxis.value,legacy.radialAxis))return false;
        for(std::size_t index=0;index<legacy.palette.size();++index){
            Value entry(ctx,JS_GetPropertyUint32(ctx,palette.value,index));
            if(!vector(ctx,entry.value,legacy.palette[index]))return false;
        }
    }
    Value style(ctx, JS_GetPropertyStr(ctx, object, "style"));
    const bool styled = !JS_IsUndefined(style.value);
    Value frames(ctx, JS_GetPropertyStr(ctx, object, "spriteFrames"));
    const bool animated = !JS_IsUndefined(frames.value);
    Value motion(ctx, JS_GetPropertyStr(ctx, object, "motion"));
    const bool hasMotion = !JS_IsUndefined(motion.value);
    emitter.extendedBudget = version >= 49;
    constexpr auto maxCount = std::uint32_t(liveshell_particle2d::max_particles);
    emitter.denseEmission = version >= liveshell_content::denseSpriteEmissionManifestVersion;
    emitter.expandedAnalyticalSprites = version >= liveshell_content::expandedAnalyticalSpritesManifestVersion;
    emitter.expandedVariableAnalyticalSprites =
        version >= liveshell_content::independentVariableAnalyticalSpritesManifestVersion;
    emitter.denseTrailEmission = version >= liveshell_content::denseParticleTrailsManifestVersion;
    emitter.expandedVariableTrailPool = version >= liveshell_content::expandedVariableTrailPoolManifestVersion;
    emitter.expandedAnalyticalTrails = isRoot && version >= liveshell_content::expandedAnalyticalTrailsManifestVersion;
    Value largeVortex(ctx, JS_GetPropertyStr(ctx, object, "largeVortex"));
    emitter.largeVortex = !JS_IsUndefined(largeVortex.value);
    if (emitter.largeVortex && (version < liveshell_content::largeParticleVortexManifestVersion ||
        !JS_IsBool(largeVortex.value) || JS_ToBool(ctx, largeVortex.value) != 1)) return false;
    const auto maxPool = emitter.expandedAnalyticalTrails ? std::uint32_t(liveshell_particle2d::max_large_analytical_trail_particles) :
        emitter.expandedAnalyticalSprites ? std::uint32_t(liveshell_particle2d::max_analytical_particles) :
        emitter.denseTrailEmission ? std::uint32_t(liveshell_particle2d::max_dense_trail_particles) :
        emitter.denseEmission ? std::uint32_t(liveshell_particle2d::max_dense_particles) : maxCount;
    Value pool(ctx, JS_GetPropertyStr(ctx, object, "poolLimit"));
    Value burst(ctx, JS_GetPropertyStr(ctx, object, "burst"));
    Value delay(ctx, JS_GetPropertyStr(ctx, object, "delayUs"));
    Value duration(ctx, JS_GetPropertyStr(ctx, object, "durationUs"));
    Value rate(ctx, JS_GetPropertyStr(ctx, object, "rateHz"));
    const bool hasRate = !JS_IsUndefined(rate.value);
    if (hasRate && (version < liveshell_content::exactTrailRateManifestVersion ||
        !integer(ctx, rate.value, liveshell_particle2d::max_exact_trail_rate, emitter.rate_hz) ||
        emitter.rate_hz < liveshell_particle2d::min_exact_trail_rate)) return false;
    const bool hasDelay = !JS_IsUndefined(delay.value), hasDuration = !JS_IsUndefined(duration.value);
    if (hasDelay || hasDuration) {
        constexpr auto maxTime = liveshell_particle2d::max_emitter_time_us;
        if (version < liveshell_content::particleEmissionWindowManifestVersion ||
            (hasDelay && !integer(ctx, delay.value, maxTime, emitter.delay_us)) ||
            (hasDuration && !integer(ctx, duration.value, maxTime, emitter.duration_us))) return false;
    }
    const bool hasPool = !JS_IsUndefined(pool.value), hasBurst = !JS_IsUndefined(burst.value);
    if ((hasPool && (version < 50 || !integer(ctx, pool.value, maxPool, emitter.poolLimit.emplace()))) ||
        (hasBurst && (version < 50 || !integer(ctx, burst.value, maxCount, emitter.burst) || !emitter.burst))) return false;
    Value alphaOsc(ctx, JS_GetPropertyStr(ctx, object, "oscillateAlpha"));
    Value sizeOsc(ctx, JS_GetPropertyStr(ctx, object, "oscillateSize"));
    const bool hasAlphaOsc = !JS_IsUndefined(alphaOsc.value), hasSizeOsc = !JS_IsUndefined(sizeOsc.value);
    if ((hasAlphaOsc && (version < 50 || !exactShape(ctx, alphaOsc.value, 3) ||
                        !readOscillator(ctx, alphaOsc.value, emitter.oscillateAlpha.emplace()))) ||
        (hasSizeOsc && (version < 50 || !exactShape(ctx, sizeOsc.value, 3) ||
                        !readOscillator(ctx, sizeOsc.value, emitter.oscillateSize.emplace())))) return false;
    Value position(ctx, JS_GetPropertyStr(ctx, object, "oscillatePosition"));
    const bool hasOscillator = !JS_IsUndefined(position.value);
    if (hasOscillator) {
        if (!emitter.extendedBudget || !exactShape(ctx, position.value, 4)) return false;
        auto& oscillator = emitter.oscillatePosition.emplace();
        Value mask(ctx, JS_GetPropertyStr(ctx, position.value, "mask"));
        if (!readOscillator(ctx, position.value, oscillator) || !vector(ctx, mask.value, oscillator.mask)) return false;
    }
    if (hasMotion) {
        if (version < 48 || !exactShape(ctx,motion.value,2)) return false;
        Value gravity(ctx,JS_GetPropertyStr(ctx,motion.value,"gravity"));
        Value drag(ctx,JS_GetPropertyStr(ctx,motion.value,"drag"));
        if (!vector(ctx,gravity.value,emitter.gravity) || !number(ctx,drag.value,emitter.drag)) return false;
    }
    if (!readChange(ctx, object, "sizeChange", version, emitter.sizeChange) ||
        !readChange(ctx, object, "alphaChange", version, emitter.alphaChange) ||
        !readChange(ctx, object, "colorChange", version, emitter.colorChange)) return false;
    Value sizeExponent(ctx, JS_GetPropertyStr(ctx, object, "sizeExponent"));
    Value alphaExponent(ctx, JS_GetPropertyStr(ctx, object, "alphaExponent"));
    Value lifetimeExponent(ctx, JS_GetPropertyStr(ctx, object, "lifetimeExponent"));
    Value moreSizes(ctx, JS_GetPropertyStr(ctx, object, "additionalSizeChanges"));
    Value overbright(ctx, JS_GetPropertyStr(ctx, object, "overbright"));
    Value angular(ctx, JS_GetPropertyStr(ctx, object, "angularMotion"));
    Value trail(ctx, JS_GetPropertyStr(ctx, object, "trail"));
    Value rope(ctx, JS_GetPropertyStr(ctx, object, "rope"));
    Value radial(ctx, JS_GetPropertyStr(ctx, object, "radialEmission"));
    Value circle(ctx, JS_GetPropertyStr(ctx, object, "circleSequence"));
    Value turbulence(ctx, JS_GetPropertyStr(ctx, object, "turbulence"));
    Value turbulentVelocity(ctx, JS_GetPropertyStr(ctx, object, "turbulentVelocity"));
    Value controlOrigin(ctx, JS_GetPropertyStr(ctx, object, "controlOrigin"));
    Value controlForces(ctx, JS_GetPropertyStr(ctx, object, "controlForces"));
    Value vortex(ctx, JS_GetPropertyStr(ctx, object, "vortex"));
    const bool hasSizeExponent = !JS_IsUndefined(sizeExponent.value);
    const bool hasAlphaExponent = !JS_IsUndefined(alphaExponent.value);
    const bool hasLifetimeExponent = !JS_IsUndefined(lifetimeExponent.value);
    const bool hasMoreSizes = !JS_IsUndefined(moreSizes.value);
    const bool hasOverbright = !JS_IsUndefined(overbright.value);
    const bool hasAngular = !JS_IsUndefined(angular.value);
    const bool hasTrail = !JS_IsUndefined(trail.value);
    const bool hasRope = !JS_IsUndefined(rope.value);
    const bool hasRadial = !JS_IsUndefined(radial.value);
    const bool hasCircle = !JS_IsUndefined(circle.value);
    const bool hasTurbulence = !JS_IsUndefined(turbulence.value);
    const bool hasTurbulentVelocity = !JS_IsUndefined(turbulentVelocity.value);
    const bool hasControlOrigin = !JS_IsUndefined(controlOrigin.value);
    const bool hasControlForces = !JS_IsUndefined(controlForces.value);
    const bool hasVortex = !JS_IsUndefined(vortex.value);
    if (emitter.perspective && (hasTurbulence || hasTurbulentVelocity || hasControlForces || hasVortex) &&
        version < liveshell_content::projectedParticleForcesManifestVersion)
        return false;
    if ((hasControlOrigin || hasControlForces) && version < liveshell_content::controlPointManifestVersion)
        return false;
    if ((hasControlOrigin && !readControlPoint(ctx, controlOrigin.value, emitter.controlOrigin.emplace())) ||
        (hasControlForces && !readControlForces(ctx, controlForces.value, version, emitter.controlForces)))
        return false;
    if (hasVortex) {
        if (version < liveshell_content::particleVortexManifestVersion || !exactShape(ctx, vortex.value, 5)) return false;
        auto& op = emitter.vortex.emplace();
        Value target(ctx, JS_GetPropertyStr(ctx, vortex.value, "target"));
        Value offset(ctx, JS_GetPropertyStr(ctx, vortex.value, "offset"));
        Value distance(ctx, JS_GetPropertyStr(ctx, vortex.value, "distance"));
        Value speed(ctx, JS_GetPropertyStr(ctx, vortex.value, "speed"));
        Value centerForce(ctx, JS_GetPropertyStr(ctx, vortex.value, "centerForce"));
        if (!readControlPoint(ctx, target.value, op.target) || !vector(ctx, offset.value, op.offset) ||
            !vector(ctx, distance.value, op.distance) || !vector(ctx, speed.value, op.speed) ||
            !number(ctx, centerForce.value, op.centerForce)) return false;
    }
    if ((hasTurbulence || hasTurbulentVelocity) && version < liveshell_content::turbulenceManifestVersion) return false;
    if ((hasTurbulence && !readTurbulence(ctx, turbulence.value, emitter.turbulence.emplace())) ||
        (hasTurbulentVelocity && !readTurbulentVelocity(ctx, turbulentVelocity.value, emitter.turbulentVelocity.emplace())))
        return false;
    if (hasOscillator && (hasControlForces || liveshell_particle2d::detail::activeTurbulence(emitter)) &&
        version < liveshell_content::particleLifetimeBiasManifestVersion) return false;
    if (hasTrail && (version < 59 || !readTrail(ctx, trail.value, emitter.trail.emplace()) ||
        (version < liveshell_content::longParticleTrailManifestVersion &&
         emitter.trail->maxLength > liveshell_particle2d::legacy_max_trail_length))) return false;
    if (hasRope && (version < liveshell_content::ropeManifestVersion || !readRope(ctx, rope.value, emitter.rope.emplace()))) return false;
    if (hasRadial) {
        if (version < 60 || !exactShape(ctx, radial.value, 2)) return false;
        auto& target = emitter.radialEmission.emplace();
        Value speed(ctx, JS_GetPropertyStr(ctx, radial.value, "speed"));
        Value sign(ctx, JS_GetPropertyStr(ctx, radial.value, "sign"));
        std::array<double, 2> range{};
        if (!vector(ctx, speed.value, range) || !vector(ctx, sign.value, target.sign)) return false;
        target.speed = {range[0], range[1]};
    }
    if (hasCircle) {
        if (version < liveshell_content::particleCircleSequenceManifestVersion || !exactShape(ctx, circle.value, 4))
            return false;
        if (emitter.controlOrigin && emitter.controlOrigin->space != liveshell_particle2d::ControlSpace::Local &&
            version < liveshell_content::particleCircleControlPointManifestVersion) return false;
        auto& target = emitter.circleSequence.emplace();
        Value bounds(ctx, JS_GetPropertyStr(ctx, circle.value, "bounds"));
        Value speedMin(ctx, JS_GetPropertyStr(ctx, circle.value, "speedMin"));
        Value speedMax(ctx, JS_GetPropertyStr(ctx, circle.value, "speedMax"));
        std::array<double, 2> arc{};
        if (!integerField(ctx, circle.value, "count", 4096u, target.count) || !target.count ||
            !vector(ctx, bounds.value, arc) || !vector(ctx, speedMin.value, target.speed.min) ||
            !vector(ctx, speedMax.value, target.speed.max)) return false;
        target.bounds = {arc[0], arc[1]};
    }
    if (hasAngular) {
        if (version < 57 || !exactShape(ctx, angular.value, 3)) return false;
        auto& target = emitter.angularMotion.emplace();
        Value velocity(ctx, JS_GetPropertyStr(ctx, angular.value, "velocity"));
        Value acceleration(ctx, JS_GetPropertyStr(ctx, angular.value, "acceleration"));
        Value drag(ctx, JS_GetPropertyStr(ctx, angular.value, "drag"));
        std::array<double, 2> range{};
        if (!vector(ctx, velocity.value, range) || !number(ctx, acceleration.value, target.acceleration) ||
            !number(ctx, drag.value, target.drag)) return false;
        target.velocity = {range[0], range[1]};
    }
    Value spriteTilt(ctx, JS_GetPropertyStr(ctx, object, "spriteTilt"));
    if (!JS_IsUndefined(spriteTilt.value)) {
        if (version < liveshell_content::particleTiltManifestVersion || !exactShape(ctx, spriteTilt.value, 4)) return false;
        auto& tilt = emitter.spriteTilt.emplace();
        Value acceleration(ctx, JS_GetPropertyStr(ctx, spriteTilt.value, "acceleration"));
        Value drag(ctx, JS_GetPropertyStr(ctx, spriteTilt.value, "drag"));
        if (!vectorRange(ctx, spriteTilt.value, "rotation", tilt.rotation.min, tilt.rotation.max) ||
            !vectorRange(ctx, spriteTilt.value, "velocity", tilt.velocity.min, tilt.velocity.max) ||
            !vector(ctx, acceleration.value, tilt.acceleration) || !number(ctx, drag.value, tilt.drag)) return false;
    }
    if (hasOverbright && (version < 56 || !number(ctx, overbright.value, emitter.overbright))) return false;
    if ((hasSizeExponent || hasAlphaExponent || hasMoreSizes) && version < 54) return false;
    if ((hasSizeExponent && !number(ctx, sizeExponent.value, emitter.sizeExponent)) ||
        (hasAlphaExponent && !number(ctx, alphaExponent.value, emitter.alphaExponent))) return false;
    if (hasLifetimeExponent && (version < liveshell_content::particleLifetimeBiasManifestVersion ||
        !number(ctx, lifetimeExponent.value, emitter.lifetimeExponent))) return false;
    if (hasMoreSizes) {
        std::uint32_t length = 0;
        if (!JS_IsArray(ctx, moreSizes.value) || !integerField(ctx, moreSizes.value, "length",
                std::uint32_t(liveshell_particle2d::max_additional_size_changes), length) || !length) return false;
        emitter.additionalSizeChanges.reserve(length);
        for (std::uint32_t i = 0; i < length; ++i) {
            Value item(ctx, JS_GetPropertyUint32(ctx, moreSizes.value, i));
            if (!decodeChange(ctx, item.value, emitter.additionalSizeChanges.emplace_back())) return false;
        }
    }
    Value frontFace(ctx, JS_GetPropertyStr(ctx, object, "frontFaceOnly"));
    Value alphaGain(ctx, JS_GetPropertyStr(ctx, object, "alphaGain"));
    const bool hasFrontFace = !JS_IsUndefined(frontFace.value), hasAlphaGain = !JS_IsUndefined(alphaGain.value);
    if ((hasFrontFace || hasAlphaGain) && version < liveshell_content::stockParticleRasterControlsManifestVersion)
        return false;
    if (hasFrontFace) {
        if (!JS_IsBool(frontFace.value) || !JS_ToBool(ctx, frontFace.value)) return false;
        emitter.frontFaceOnly = true;
    }
    if (hasAlphaGain && (!number(ctx, alphaGain.value, emitter.alphaGain) || emitter.alphaGain <= 1))
        return false;
    const auto optionalFields = unsigned(styled) + animated + hasMotion + hasOscillator + hasPool + hasBurst +
        hasAlphaOsc + hasSizeOsc + bool(emitter.sizeChange) + bool(emitter.alphaChange) + bool(emitter.colorChange) +
        hasSizeExponent + hasAlphaExponent + hasLifetimeExponent + hasMoreSizes + hasOverbright + hasAngular + hasTrail + hasRope + hasRadial +
        hasTurbulence + hasTurbulentVelocity + hasControlOrigin + hasControlForces + hasCircle + hasVortex +
        hasDelay + hasDuration + bool(emitter.perspective) + hasLegacyAppearance + hasFrontFace + hasAlphaGain +
        emitter.largeVortex + bool(emitter.spriteTilt) + hasRate;
    if ((animated && (version < 47 || !readAtlas(ctx, frames.value, version, atlas.emplace()))) ||
        !exactShape(ctx, object, 12u + optionalFields) ||
        !spriteType(ctx, object) ||
        !integerField(ctx, object, "seed", std::numeric_limits<std::uint32_t>::max(), seed) ||
        !integerField(ctx, object, "startUs", UINT64_C(1000000000000000), emitter.start_us) ||
        !integerField(ctx, object, "periodUs", maxDuration, emitter.period_us) ||
        !liveshell_particle2d::valid_exact_trail_rate(emitter) ||
        !integerField(ctx, object, "fadeInUs", maxDuration, emitter.fade_in_us) ||
        !integerField(ctx, object, "fadeOutUs", maxDuration, emitter.fade_out_us)) return false;
    if (hasBurst && emitter.period_us && version < liveshell_content::mixedParticleEmissionManifestVersion)
        return false;
    emitter.seed = seed;

    Value life(ctx, JS_GetPropertyStr(ctx, object, "lifetimeUs"));
    if (!arrayLength(ctx, life.value, 2)) return false;
    Value min(ctx, JS_GetPropertyUint32(ctx, life.value, 0));
    Value max(ctx, JS_GetPropertyUint32(ctx, life.value, 1));
    Value alpha(ctx, JS_GetPropertyStr(ctx, object, "alpha"));
    std::array<double, 2> opacity{};
    if (!integer(ctx, min.value, maxLifetime, emitter.lifetime_min_us) ||
        !integer(ctx, max.value, maxLifetime, emitter.lifetime_max_us) ||
        !vector(ctx, alpha.value, opacity) ||
        !vectorRange(ctx, object, "box", emitter.box.min, emitter.box.max) ||
        !vectorRange(ctx, object, "velocity", emitter.velocity.min, emitter.velocity.max) ||
        !vectorRange(ctx, object, "size", emitter.size.min, emitter.size.max) ||
        !vectorRange(ctx, object, "color", emitter.color.min, emitter.color.max)) return false;
    emitter.alpha = {opacity[0], opacity[1]};
    if (styled && !readStyle(ctx, style.value, emitter, warmupUs)) return false;
    if (!expandedRange && !emitter.perspective && (emitter.radialAxes[0] > 1 || emitter.radialAxes[1] > 1))
        return false;
    return version >= liveshell_content::particleCombinedAlphaManifestVersion ||
        !emitter.alphaChange || (!emitter.lifetimeFade[0] && !emitter.lifetimeFade[1]);
}
} // namespace detail

inline bool readRefraction(JSContext* ctx, JSValueConst layer, int version,
                           std::optional<liveshell_particle2d::Refraction>& out) {
    using namespace detail;
    Value value(ctx, JS_GetPropertyStr(ctx, layer, "particleRefraction"));
    if (JS_IsUndefined(value.value)) return true;
    if (version < 58 || !exactShape(ctx, value.value, 2)) return false;
    std::uint32_t asset = 0;
    Value amount(ctx, JS_GetPropertyStr(ctx, value.value, "amount"));
    auto& profile = out.emplace();
    const auto maxAmount = version >= liveshell_content::expandedParticleRefractionManifestVersion ?
        liveshell_particle2d::max_refraction_amount : 1.;
    if (!number(ctx, amount.value, profile.amount) || std::abs(profile.amount) > maxAmount) return false;
    Value normal(ctx, JS_GetPropertyStr(ctx, value.value, "normalAsset"));
    double normalIndex;
    if (number(ctx, normal.value, normalIndex) && normalIndex == -1)
        return version >= liveshell_content::captureOnlyParticleRefractionManifestVersion && profile.amount == 0;
    if (!integerField(ctx, value.value, "normalAsset", 1023u, asset)) return false;
    profile.normalAsset = int(asset);
    return true;
}

inline bool readChildren(JSContext* ctx, JSValueConst layer, int version,
                         std::vector<liveshell_particle2d::SpawnChild>& children) {
    using namespace detail;
    Value array(ctx, JS_GetPropertyStr(ctx, layer, "particleChildren"));
    if (JS_IsUndefined(array.value)) return true;
    std::uint32_t length = 0;
    if (version < 52 || !JS_IsArray(ctx, array.value) ||
        !integerField(ctx, array.value, "length", std::uint32_t(liveshell_particle2d::max_child_emitters), length) ||
        !length) return false;
    children.reserve(length);
    for (std::uint32_t i = 0; i < length; ++i) {
        Value item(ctx, JS_GetPropertyUint32(ctx, array.value, i));
        Value mode(ctx, JS_GetPropertyStr(ctx, item.value, "mode"));
        Value offset(ctx, JS_GetPropertyStr(ctx, item.value, "offset"));
        Value angle(ctx, JS_GetPropertyStr(ctx, item.value, "angle"));
        Value worldSpace(ctx, JS_GetPropertyStr(ctx, item.value, "worldSpace"));
        const bool hasMode = !JS_IsUndefined(mode.value), hasOffset = !JS_IsUndefined(offset.value),
            hasAngle = !JS_IsUndefined(angle.value), hasWorldSpace = !JS_IsUndefined(worldSpace.value);
        const unsigned extra = unsigned(hasMode) + hasOffset + hasAngle + hasWorldSpace;
        if ((extra && version < 53) || !exactShape(ctx, item.value, 4 + extra)) return false;
        Value blend(ctx, JS_GetPropertyStr(ctx, item.value, "blend"));
        Value scale(ctx, JS_GetPropertyStr(ctx, item.value, "scale"));
        Value source(ctx, JS_GetPropertyStr(ctx, item.value, "emitter"));
        auto& child = children.emplace_back();
        using liveshell_particle2d::ChildMode;
        std::uint32_t asset = 0, warmup = 0;
        if (!integerField(ctx, item.value, "asset", 1023u, asset) || !vector(ctx, scale.value, child.scale) ||
            !parameters(ctx, source.value, version, child.emitter, warmup, child.atlas, false) ||
            (child.emitter.trail && version < liveshell_content::childParticleTrailManifestVersion) ||
            child.emitter.circleSequence || (child.atlas && (version < 55 || child.atlas->frames.front() != int(asset))) ||
            !JS_IsString(blend.value)) return false;
        if (hasMode) {
            if (!JS_IsString(mode.value)) return false;
            std::size_t length = 0;
            const char* name = JS_ToCStringLen(ctx, &length, mode.value);
            const bool follow = name && length == 11 && std::memcmp(name, "eventfollow", 11) == 0;
            const bool stationary = name && length == 6 && std::memcmp(name, "static", 6) == 0;
            const bool death = name && length == 10 && std::memcmp(name, "eventdeath", 10) == 0;
            if (name) JS_FreeCString(ctx, name);
            if (!follow && !stationary && !death) return false;
            if (death && version < liveshell_content::deathParticleEventManifestVersion) return false;
            if (follow && child.emitter.period_us && version < liveshell_content::continuousParticleFollowManifestVersion)
                return false;
            child.mode = follow ? ChildMode::Follow : death ? ChildMode::Death : ChildMode::Static;
        }
        const bool allowsWorldSpace = (child.mode == ChildMode::Follow &&
                version >= liveshell_content::continuousParticleFollowManifestVersion) ||
            (child.mode == ChildMode::Spawn && version >= liveshell_content::worldSpaceSpawnManifestVersion) ||
            child.mode == ChildMode::Death;
        if ((child.emitter.vortex && child.mode != liveshell_particle2d::ChildMode::Static) ||
            child.emitter.largeVortex ||
            (child.emitter.spriteTilt && version < liveshell_content::composedParticleTiltManifestVersion) ||
            (hasWorldSpace && (!allowsWorldSpace ||
                !JS_IsBool(worldSpace.value) || !JS_ToBool(ctx, worldSpace.value))) ||
            (warmup && !((version >= 53 && child.mode == liveshell_particle2d::ChildMode::Static) ||
                (version >= liveshell_content::expandedParticleFollowManifestVersion &&
                    child.mode == liveshell_particle2d::ChildMode::Follow))) ||
            (hasOffset && !vector(ctx, offset.value, child.offset)) ||
            (hasAngle && !number(ctx, angle.value, child.angle))) return false;
        child.warmupUs = warmup;
        child.worldSpace = hasWorldSpace;
        std::size_t size = 0;
        const char* name = JS_ToCStringLen(ctx, &size, blend.value);
        const bool lighter = name && size == 7 && std::memcmp(name, "lighter", 7) == 0;
        const bool sourceOver = name && size == 11 && std::memcmp(name, "source-over", 11) == 0;
        if (name) JS_FreeCString(ctx, name);
        if (!lighter && !sourceOver) return false;
        for (std::size_t prior = 0; prior < i; ++prior)
            if (children[prior].emitter.seed == child.emitter.seed) return false;
        child.asset = int(asset);
        child.additive = lighter;
    }
    return true;
}

inline bool readAudioResponse(JSContext* ctx,JSValueConst value,liveshell_layers::ParticleAudioResponse& response) {
    using namespace detail;
    if (!exactShape(ctx,value,5)) return false;
    const Value bounds(ctx,JS_GetPropertyStr(ctx,value,"bounds"));
    const Value exponent(ctx,JS_GetPropertyStr(ctx,value,"exponent"));
    return integerField(ctx,value,"mode",3u,response.mode)&&
        integerField(ctx,value,"frequencyMin",15u,response.frequencyMin)&&
        integerField(ctx,value,"frequencyMax",15u,response.frequencyMax)&&
        vector(ctx,bounds.value,response.bounds)&&number(ctx,exponent.value,response.exponent)&&response.valid();
}

inline bool readControls(JSContext* ctx,JSValueConst value,liveshell_particle2d::InstanceControls& result,
                         bool allowTiming,double rateCeiling) {
    using namespace detail;
    if (!JS_IsObject(value)||JS_IsArray(ctx,value)) return false;
    Value size(ctx,JS_GetPropertyStr(ctx,value,"size"));
    Value color(ctx,JS_GetPropertyStr(ctx,value,"colorn"));
    Value rate(ctx,JS_GetPropertyStr(ctx,value,"rate"));
    Value life(ctx,JS_GetPropertyStr(ctx,value,"lifetime"));
    const bool hasSize=!JS_IsUndefined(size.value),hasColor=!JS_IsUndefined(color.value);
    const bool hasRate=!JS_IsUndefined(rate.value),hasLife=!JS_IsUndefined(life.value);
    const unsigned fields=unsigned(hasSize)+unsigned(hasColor)+unsigned(hasRate)+unsigned(hasLife);
    if (!fields||(!allowTiming&&(hasRate||hasLife))||!exactShape(ctx,value,fields)) return false;
    if (hasSize) {
        double scale;
        if (!number(ctx,size.value,scale)||scale<0||scale>1000) return false;
        result.size=scale;
    }
    if (hasColor) {
        std::array<double,3> rgb{};
        if (!vector(ctx,color.value,rgb)||
            !std::all_of(rgb.begin(),rgb.end(),[](double component){return component>=0&&component<=1;})) return false;
        result.colorn=rgb;
    }
    const auto timing=[&](const Value& input,std::optional<double>& output,double maximum){
        if (JS_IsUndefined(input.value)) return true;
        double multiplier;
        if (!number(ctx,input.value,multiplier)||multiplier<0||multiplier>maximum) return false;
        output=multiplier;
        return true;
    };
    if (!timing(rate,result.rate,rateCeiling)||!timing(life,result.lifetime,1.)) return false;
    return true;
}

inline bool readLayer(JSContext* ctx, JSValueConst layer, int version,
                      std::optional<liveshell_particle2d::Emitter>& out, std::uint32_t& warmupUs,
                      std::optional<liveshell_particle2d::Atlas>& outAtlas,
                      std::string& error) {
    detail::Value value(ctx, JS_GetPropertyStr(ctx, layer, "emitter"));
    if (JS_IsUndefined(value.value)) return true;
    if (version < 15) {
        error = "Sprite emitters require wallpaper version 15";
        return false;
    }
    liveshell_particle2d::Emitter candidate;
    std::uint32_t warmup = 0;
    std::optional<liveshell_particle2d::Atlas> atlas;
    if (!detail::parameters(ctx, value.value, version, candidate, warmup, atlas, true)) {
        error = "Invalid sprite2d emitter manifest fields";
        return false;
    }
    // Shared layer admission validates the core contract and all emitters'
    // combined capacity after the source templates have been parsed.
    out = candidate;
    warmupUs = warmup;
    outAtlas = std::move(atlas);
    return true;
}
} // namespace liveshell_particle_content
