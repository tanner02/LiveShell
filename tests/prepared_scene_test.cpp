#include "../src/liveshell_prepared_scene.hpp"
#include "../src/liveshell_prepared_protocol.hpp"
#include "../src/liveshell_frame_protocol.hpp"
#include "fixtures/prepared_scene_v1_baseline.hpp"
#include <array>
#include <cassert>
#include <cmath>
#include <iostream>
#include <limits>
#include <random>
#include <functional>

using namespace liveshell_prepared;
using namespace liveshell_layers;
static unsigned checks = 0;
static void check(bool okay) { ++checks; assert(okay); }
static void web_settings_codec() {
    using liveshell_web_properties::Batch;
    const Batch settings{{"b", true}, {"n", -12.5}, {"s", std::string("hello")}};
    const Batch previous{{"previous", false}};
    const WebPointer expectedPointer{0.25,0.75};
    liveshell_web_audio::Spectrum expectedSpectrum{};
    expectedSpectrum.back() = .75f;
    std::vector<std::uint8_t> body;
    std::uint64_t epoch = 0;
    WebPlayback playback;
    std::optional<liveshell_web_audio::Spectrum> spectrum;
    std::optional<WebPointer> pointer;
    Batch decoded;
    Header header{1,2,320,180,0,0,web_body_bytes,0};
    const auto decode = [&] {
        header.bytes = std::uint32_t(body.size());
        return decode_web_body(header,body.data(),body.size(),epoch,playback,spectrum,&pointer,&decoded);
    };
    for (unsigned flags = 0; flags < 4; ++flags) {
        const auto inputSpectrum = flags & 1 ? std::optional{expectedSpectrum} : std::nullopt;
        const auto inputPointer = flags & 2 ? std::optional{expectedPointer} : std::nullopt;
        check(encode_web_body(body,61,{31,45},inputSpectrum,inputPointer,settings));
        check(body[4] == 5 && body[5] == flags);
        check(decode() && epoch == 61 && playback.resume == 31 && playback.fps == 45 &&
              spectrum == inputSpectrum && pointer == inputPointer && decoded == settings);
        check(!decode_web_body(header,body.data(),body.size(),epoch,playback,spectrum,&pointer));
        if (inputPointer)
            check(!decode_web_body(header,body.data(),body.size(),epoch,playback,spectrum,nullptr,&decoded));
        std::vector<std::uint8_t> legacy;
        check(encode_web_body(legacy,61,{31,45},inputSpectrum,inputPointer));
        check(encode_web_body(body,61,{31,45},inputSpectrum,inputPointer,{}) && body == legacy);
        check(decode() && decoded.empty());
    }

    check(encode_web_body(body,61,{31,45},expectedSpectrum,expectedPointer,settings));
    const auto valid = body;
    const auto tail = web_spectrum_body_bytes;
    const auto reject = [&] {
        epoch = 5;
        playback = {6,7};
        spectrum.reset();
        pointer.reset();
        decoded = previous;
        check(!decode());
        check(epoch == 5 && playback.resume == 6 && playback.fps == 7 &&
              !spectrum && !pointer && decoded == previous);
        body = valid;
    };
    for (std::size_t length = tail; length < valid.size(); ++length) {
        body.resize(length);
        reject();
    }
    body[5] |= 4; reject();
    body[6] = 1; reject();
    body[25] = 1; reject();
    body[tail] = 0; reject();
    body[tail] = 65; reject();
    body[tail + 2] = 129; reject();
    body[tail + 4] = 3; reject();
    body[tail + 6] = 2; reject();
    body[tail + 10] = 'b'; reject();
    body[tail + 10] = 0; reject();
    protocol_detail::write(body.data()+tail+11,UINT64_C(0x7ff8000000000000),8); reject();
    protocol_detail::write(body.data()+tail+23,1025,2); reject();
    body[tail + 25] = 0xff; reject();
    body.push_back(0); reject();
    body.resize(tail + protocol_detail::max_web_settings_wire_bytes + 1); reject();

    for (const Batch& invalid : {Batch{{"b", false}, {"b", true}},
                                Batch{{"n", std::numeric_limits<double>::infinity()}},
                                Batch{{std::string(129,'x'), true}},
                                Batch{{"s", std::string(1025,'x')}}})
        check(!encode_web_body(body,61,{31,45},expectedSpectrum,expectedPointer,invalid) && body == valid);

    Batch overBudget;
    for (unsigned i = 0; i < 16; ++i) overBudget.emplace_back(std::to_string(i),std::string(1024,'x'));
    check(!encode_web_body(body,61,{31,45},{},{},overBudget) && body == valid);
    auto settingsOnly = valid;
    check(encode_web_body(settingsOnly,61,{31,45},{},{},settings));
    body.assign(settingsOnly.begin(),settingsOnly.begin()+web_body_bytes);
    protocol_detail::append_web_settings(body,overBudget);
    reject();
}
static void web_body_codec() {
    const Header header{1,2,320,180,0,0,web_body_bytes,0};
    constexpr auto epoch = UINT64_C(0x102030405060708);
    constexpr auto resume = UINT64_C(0xfedcba9876543210);
    std::array<std::uint8_t,web_body_bytes> legacy{}, state{};
    encode_web_body(legacy.data(),epoch);
    check(encode_web_body(state.data(),epoch,{}) && state == legacy && state[4] == 1);
    check(legacy[8] == 8 && legacy[15] == 1 && legacy[16] == 0);
    std::uint64_t decoded = 0;
    WebPlayback playback{22,47};
    check(decode_web_body(header,state.data(),state.size(),decoded,playback));
    check(decoded == epoch && playback.resume == 0 && playback.fps == 30);
    check(encode_web_body(state.data(),epoch,{resume,60}) && state[4] == 2);
    check(state[16] == 0x10 && state[23] == 0xfe && state[24] == 60);
    check(decode_web_body(header,state.data(),state.size(),decoded));
    check(decode_web_body(header,state.data(),state.size(),decoded,playback));
    check(decoded == epoch && playback.resume == resume && playback.fps == 60);
    const auto valid = state;
    for (const int fps : {-1,0,61,300})
        check(!encode_web_body(state.data(),epoch,{resume,fps}) && state == valid);
    check(!encode_web_body(state.data(),0,{resume,60}) && state == valid);
    check(!encode_web_body(nullptr,epoch,{resume,60}));
    for (const auto index : {5,6,7,25,79}) {
        state = valid;
        state[std::size_t(index)] = 1;
        decoded = 23;
        playback = {24,25};
        check(!decode_web_body(header,state.data(),state.size(),decoded,playback));
        check(decoded == 23 && playback.resume == 24 && playback.fps == 25);
    }
    for (const auto fps : {0,61,255}) {
        state = valid;
        state[24] = std::uint8_t(fps);
        check(!decode_web_body(header,state.data(),state.size(),decoded,playback));
    }
    state = legacy;
    state[16] = 1;
    check(!decode_web_body(header,state.data(),state.size(),decoded,playback));
    state = valid;
    state[4] = 3;
    check(!decode_web_body(header,state.data(),state.size(),decoded,playback));
    check(!decode_web_body(header,valid.data(),valid.size()-1,decoded,playback));
    auto fullHd = header;
    fullHd.width = 1920; fullHd.height = 1080;
    check(decode_web_body(fullHd,valid.data(),valid.size(),decoded,playback));
    check(decoded == epoch && playback.resume == resume && playback.fps == 60);
    auto response = fullHd;
    response.bytes = max_frame_bytes;
    check(response_matches(response,fullHd));
    --response.bytes;
    check(!response_matches(response,fullHd));
    auto nonWebExtent = header;
    nonWebExtent.width = 1280; nonWebExtent.height = 720;
    check(!decode_web_body(nonWebExtent,valid.data(),valid.size(),decoded,playback));
    check(encode_web_body(state.data(),epoch,{0,1}) && state[4] == 2);
    check(decode_web_body(header,state.data(),state.size(),decoded,playback));
    check(decoded == epoch && playback.resume == 0 && playback.fps == 1);

    std::vector<std::uint8_t> audioBody;
    std::optional<liveshell_web_audio::Spectrum> spectrum{liveshell_web_audio::Spectrum{}};
    (*spectrum)[0] = 0.5f;
    spectrum->back() = 1.f;
    const auto expectedSpectrum = spectrum;
    check(encode_web_body(audioBody,epoch,{resume,60},spectrum));
    check(audioBody.size() == 592 && audioBody[4] == 3 && audioBody[24] == 60);
    const auto offset = web_body_bytes;
    check(audioBody[offset] == 0 && audioBody[offset+1] == 0 &&
          audioBody[offset+2] == 0 && audioBody[offset+3] == 0x3f);
    auto audioHeader = header;
    audioHeader.bytes = std::uint32_t(audioBody.size());
    spectrum.reset();
    check(decode_web_body(audioHeader,audioBody.data(),audioBody.size(),decoded,playback,spectrum));
    check(decoded == epoch && playback.resume == resume && playback.fps == 60 && spectrum == expectedSpectrum);
    check(!decode_web_body(header,audioBody.data(),audioBody.size(),decoded,playback,spectrum));
    check(!decode_web_body(audioHeader,audioBody.data(),audioBody.size()-1,decoded,playback,spectrum));
    const auto validAudioBody = audioBody;
    for (const auto replacement : {std::pair{4,2}, std::pair{24,0}, std::pair{79,1}}) {
        audioBody = validAudioBody;
        audioBody[replacement.first] = std::uint8_t(replacement.second);
        check(!decode_web_body(audioHeader,audioBody.data(),audioBody.size(),decoded,playback,spectrum));
    }
    for (const auto bits : {0x7f800000u,0x7fc00000u,0xbf000000u,0x3f800001u}) {
        audioBody = validAudioBody;
        protocol_detail::write(audioBody.data()+offset,bits,4);
        check(!decode_web_body(audioHeader,audioBody.data(),audioBody.size(),decoded,playback,spectrum));
        check(decoded == epoch && playback.resume == resume && playback.fps == 60 && spectrum == expectedSpectrum);
    }
    audioBody = validAudioBody;
    spectrum->back() = std::numeric_limits<float>::quiet_NaN();
    check(!encode_web_body(audioBody,epoch,{resume,60},spectrum) && audioBody == validAudioBody);
    check(encode_web_body(audioBody,epoch,{},expectedSpectrum));
    check(decode_web_body(audioHeader,audioBody.data(),audioBody.size(),decoded,playback,spectrum));
    check(decoded == epoch && playback.resume == 0 && playback.fps == 30 && spectrum == expectedSpectrum);
    check(decode_web_body(header,legacy.data(),legacy.size(),decoded,playback,spectrum) && !spectrum);
    check(encode_web_body(audioBody,epoch,{},spectrum));
    check(audioBody == std::vector<std::uint8_t>(legacy.begin(),legacy.end()));
    check(encode_web_body(audioBody,epoch,{resume,60},spectrum));
    check(audioBody == std::vector<std::uint8_t>(valid.begin(),valid.end()));

    const WebPointer expectedPointer{0.25,0.75};
    std::optional<WebPointer> pointer;
    std::vector<std::uint8_t> pointerBody;
    check(encode_web_body(pointerBody,epoch,{resume,60},{},expectedPointer));
    check(pointerBody.size() == 80 && pointerBody[4] == 4);
    check(protocol_detail::read(pointerBody.data()+32,8) == UINT64_C(0x3fd0000000000000));
    check(protocol_detail::read(pointerBody.data()+40,8) == UINT64_C(0x3fe8000000000000));
    check(decode_web_body(header,pointerBody.data(),pointerBody.size(),decoded,playback,spectrum,&pointer));
    check(decoded == epoch && playback.resume == resume && playback.fps == 60 &&
          !spectrum && pointer == expectedPointer);
    check(!decode_web_body(header,pointerBody.data(),pointerBody.size(),decoded,playback,spectrum));

    check(encode_web_body(pointerBody,epoch,{resume,60},expectedSpectrum,expectedPointer));
    check(pointerBody.size() == 592 && pointerBody[4] == 4);
    check(decode_web_body(audioHeader,pointerBody.data(),pointerBody.size(),decoded,playback,spectrum,&pointer));
    check(decoded == epoch && playback.resume == resume && playback.fps == 60 &&
          spectrum == expectedSpectrum && pointer == expectedPointer);
    const auto validPointerBody = pointerBody;
    const WebPointer previousPointer{0,1};
    const auto checkInvalidPointerBody = [&] {
        decoded = 23;
        playback = {24,25};
        spectrum.reset();
        pointer = previousPointer;
        check(!decode_web_body(audioHeader,pointerBody.data(),pointerBody.size(),decoded,playback,spectrum,&pointer));
        check(decoded == 23 && playback.resume == 24 && playback.fps == 25 &&
              !spectrum && pointer == previousPointer);
    };
    for (const auto index : {5,6,7,25,31,48,79}) {
        pointerBody = validPointerBody;
        pointerBody[std::size_t(index)] = 1;
        checkInvalidPointerBody();
    }
    for (const auto coordinate : {32,40}) {
        for (const auto bits : {UINT64_C(0xbfe0000000000000), UINT64_C(0x3ff0000000000001),
                                UINT64_C(0x7ff0000000000000), UINT64_C(0x7ff8000000000000)}) {
            pointerBody = validPointerBody;
            protocol_detail::write(pointerBody.data()+coordinate,bits,8);
            checkInvalidPointerBody();
        }
    }
    pointerBody = validPointerBody;
    for (const WebPointer invalidPointer : {WebPointer{-0.5,0.5}, WebPointer{0.5,1.01},
                                            WebPointer{std::numeric_limits<double>::quiet_NaN(),0.5}})
        check(!encode_web_body(pointerBody,epoch,{resume,60},expectedSpectrum,invalidPointer) &&
              pointerBody == validPointerBody);
    check(encode_web_body(pointerBody,epoch,{resume,60},expectedSpectrum,previousPointer));
    check(decode_web_body(audioHeader,pointerBody.data(),pointerBody.size(),decoded,playback,spectrum,&pointer));
    check(pointer == previousPointer);
    check(decode_web_body(audioHeader,validAudioBody.data(),validAudioBody.size(),decoded,playback,spectrum,&pointer));
    check(decoded == epoch && playback.resume == resume && playback.fps == 60 &&
          spectrum == expectedSpectrum && !pointer);
    pointer = previousPointer;
    check(decode_web_body(header,legacy.data(),legacy.size(),decoded,playback,spectrum,&pointer));
    check(decoded == epoch && playback.resume == 0 && playback.fps == 30 && !spectrum && !pointer);
}
static PreparedScene example() {
    PreparedScene frame;
    frame.outputWidth = 1920; frame.outputHeight = 1080;
    frame.authoredWidth = 400; frame.authoredHeight = 300;
    frame.effectTime = 3.14159; frame.clearcolor = {.1, .2, .3, 1};
    Layer quad; quad.asset = 1; quad.x = -8; quad.y = 200; quad.width = 240; quad.height = 111;
    quad.scaleX = -.5; quad.scaleY = 2; quad.angle = 33; quad.alpha = .8; quad.color = {.4, 1, .2};
    // These source animation lists are resolved; they must never execute remotely.
    quad.frames = {{0, .5}, {1, .5}}; quad.node = 9;
    for (const auto* name : {"opacity", "waterwaves", "pulse", "spin", "shake"}) {
        Effect e; e.type = name; e.speed = 2; e.phase = .3; e.power = 1.25; e.amount = .7;
        e.center = {.2, .7}; e.ratio = 1.8; e.masksize = .4; e.axis = .6;
        e.tintlow = {.2, .3, .4}; e.tinthigh = {.6, .7, .8}; e.alpha = .45;
        if (e.type == "opacity" || e.type == "waterwaves" || e.type == "shake") {
            e.mask = 2; e.maskFrames = {{3, 1}};
        }
        if (e.type == "waterwaves" || e.type == "shake") e.timeOffset = 3;
        if (e.type == "waterwaves") {
            e.timeOffsetUvScale = {2, 3}; e.water.dualWaves = true; e.water.perspective = true;
            e.water.points = {{{.1, .2}, {.9, .1}, {1, 1}, {0, .8}}};
            e.water.direction = .7; e.water.speed2 = 6; e.water.offset2 = .4;
        }
        if (e.type == "shake") {
            e.flow = 0; e.flowUvScale = {.5, .8}; e.maskUvScale = {1.2, 2};
            e.shake.noise = true; e.shake.direction = 2; e.shake.friction = {3, 4};
        }
        quad.effects.push_back(e);
    }
    frame.layers.push_back(quad); frame.geometry.emplace_back();
    Layer puppet = quad; puppet.puppet = 7; puppet.asset = 3; puppet.blend = "lighter";
    puppet.effects.clear(); puppet.frames.clear(); frame.layers.push_back(puppet);
    frame.geometry.push_back({{{0, 0, 0, 0}, {100, 0, 1, 0}, {0, 100, 0, 1}}, {0, 1, 2, 0, 1, 2}});
    return frame;
}
// Independently enumerate every authored numeric Effect field. Derived wave
// matrices/vectors are compared separately; resolved animation lists stay empty.
static std::vector<double*> effect_numbers(Effect& e) {
    std::vector<double*> p{&e.speed,&e.phase,&e.amount,&e.power,&e.ratio,&e.masksize,&e.feather,&e.axis,&e.alpha,
        &e.maskAnimationRate,&e.timeOffsetAnimationRate,&e.flowAnimationRate};
    for (auto* a : {&e.center,&e.bounds,&e.timeOffsetUvScale,&e.flowUvScale,&e.maskUvScale})
        for (auto& x : *a) p.push_back(&x);
    for (auto* a : {&e.tintlow,&e.tinthigh}) for (auto& x : *a) p.push_back(&x);
    auto& w=e.water;
    for (auto* x : {&w.speed,&w.scale,&w.exponent,&w.strength,&w.direction,&w.speed2,&w.scale2,&w.offset2,&w.exponent2,&w.direction2}) p.push_back(x);
    for (auto& point : w.points) for (auto& x : point) p.push_back(&x);
    auto& s=e.shake;
    p.push_back(&s.speed);p.push_back(&s.strength);
    for (auto* a : {&s.friction,&s.bounds}) for (auto& x : *a) p.push_back(&x);
    return p;
}
static void fixed_blur_codec() {
    PreparedScene frame;frame.outputWidth=320;frame.outputHeight=180;
    frame.authoredWidth=320;frame.authoredHeight=180;frame.effectTime=.033;
    Layer layer;layer.width=16;layer.height=8;
    Effect blur;blur.type="blurprecise3";layer.effects.push_back(blur);
    frame.layers.push_back(layer);frame.geometry.emplace_back();
    std::string error;std::vector<std::uint8_t> wire;
    check(encode_scene(frame,1,wire,error));
    check(wire.size()==80+104+400 && wire[184]==5 && wire[4]==1 && wire[5]==0);
    PreparedScene decoded;
    check(decode_scene(wire.data(),wire.size(),1,decoded,error));
    auto actual=decoded.layers[0].effects[0];
    check(actual.type=="blurprecise3" && actual.mask==-1 && actual.timeOffset==-1 && actual.flow==-1);
    check(actual.maskFrames.empty() && actual.timeOffsetFrames.empty() && actual.flowFrames.empty());
    auto expected=blur;const auto a=effect_numbers(actual),b=effect_numbers(expected);
    check(a.size()==52 && a.size()==b.size());
    for(std::size_t i=0;i<a.size();++i)check(*a[i]==*b[i]);
    check(actual.water.dualWaves==blur.water.dualWaves && actual.water.perspective==blur.water.perspective);
    check(actual.shake.noise==blur.shake.noise && actual.shake.direction==blur.shake.direction);
    check(actual.water.directionVector==blur.water.directionVector && actual.water.directionVector2==blur.water.directionVector2 && actual.water.inverse.values==blur.water.inverse.values);
    std::vector<std::uint8_t> again;check(encode_scene(decoded,1,again,error));check(again==wire);
    auto reject_value=[&](const Effect& changed){
        auto bad=frame;bad.layers[0].effects[0]=changed;
        auto out=wire;check(!encode_scene(bad,1,out,error));check(out==wire && !error.empty());
    };
    for(std::size_t i=0;i<b.size();++i){auto changed=blur;*effect_numbers(changed)[i]+=.125;reject_value(changed);}
    const std::vector<std::function<void(Effect&)>> mutations{
        [](Effect& e){e.mask=0;},[](Effect& e){e.timeOffset=0;},[](Effect& e){e.flow=0;},
        [](Effect& e){e.maskFrames={{0,1}};},[](Effect& e){e.timeOffsetFrames={{0,1}};},[](Effect& e){e.flowFrames={{0,1}};},
        [](Effect& e){e.water.dualWaves=true;},[](Effect& e){e.water.perspective=true;},
        [](Effect& e){e.shake.noise=true;},[](Effect& e){e.shake.direction=1;}
    };
    for(const auto& mutate:mutations){auto changed=blur;mutate(changed);reject_value(changed);}
    auto reject_wire=[&](const std::vector<std::uint8_t>& bad){
        check(!decode_scene(bad.data(),bad.size(),1,decoded,error));check(!error.empty());
        std::vector<std::uint8_t> preserved;check(encode_scene(decoded,1,preserved,error));check(preserved==wire);
    };
    for(unsigned tag:{6u,255u}){auto bad=wire;bad[184]=std::uint8_t(tag);reject_wire(bad);}
    // Every transmitted double must remain constructor-default for this tag.
    for(std::size_t i=0;i<49;++i){
        auto bad=wire;double x=0;const auto bits=protocol_detail::read(bad.data()+192+i*8,8);
        std::memcpy(&x,&bits,8);x+=.125;std::uint64_t changed=0;std::memcpy(&changed,&x,8);
        protocol_detail::write(bad.data()+192+i*8,changed,8);reject_wire(bad);
    }
    for(unsigned flag:{1u,2u,4u,8u}){auto bad=wire;bad[185]=std::uint8_t(flag);reject_wire(bad);}
    for(std::size_t at:{186u,188u,190u}){auto bad=wire;protocol_detail::write(bad.data()+at,0,2);reject_wire(bad);}
}
static void foliage_codec() {
    auto frame = example();
    Effect foliage;
    foliage.type = "foliagesway";
    foliage.foliageNoise = 3;
    foliage.foliage.strength = .125;
    foliage.foliage.speed = 1.5;
    foliage.foliage.phase = .375;
    foliage.foliage.power = 2;
    foliage.foliage.ratio = 1.25;
    foliage.foliage.direction = .625;
    foliage.foliage.noiseScale = 2.5;
    auto& chain = frame.layers[0].effects;
    chain.insert(chain.begin() + 1, foliage);

    constexpr std::size_t effectStart = 80 + 104 + 400;
    constexpr std::size_t payloadStart = effectStart + 400;
    constexpr std::size_t payloadEnd = payloadStart + 58;
    std::string error;
    std::vector<std::uint8_t> wire;
    check(encode_scene(frame, 4, wire, error));
    check(wire.size() == 80 + 2 * 104 + 6 * 400 + 58 + 3 * 32 + 6 * 4);
    check(wire[4] == 1 && wire[5] == 0 && wire[effectStart] == 8);
    check(wire[payloadStart] == 3 && wire[payloadStart + 1] == 0 && wire[payloadEnd] == 1);
    const auto& p = foliage.foliage;
    const double params[] = {p.strength, p.speed, p.phase, p.power, p.ratio, p.direction, p.noiseScale};
    for (std::size_t i = 0; i < 7; ++i) {
        std::uint64_t bits = 0;
        std::memcpy(&bits, &params[i], 8);
        check(protocol_detail::read(wire.data() + payloadStart + 2 + 8 * i, 8) == bits);
    }

    auto legacy = frame;
    legacy.layers[0].effects.erase(legacy.layers[0].effects.begin() + 1);
    std::vector<std::uint8_t> legacyWire, baselineWire;
    check(encode_scene(legacy, 4, legacyWire, error));
    check(liveshell_prepared_baseline::encode_scene(legacy, 4, baselineWire, error));
    check(legacyWire == baselineWire);
    PreparedScene decoded;
    check(!liveshell_prepared_baseline::decode_scene(wire.data(), wire.size(), 4, decoded, error));
    check(decode_scene(wire.data(), wire.size(), 4, decoded, error));
    check(decoded.geometry[1].indices == frame.geometry[1].indices);
    check(decoded.layers[0].effects[1].foliage == p && decoded.layers[0].effects[1].foliageNoise == 3);
    std::vector<std::uint8_t> again;
    check(encode_scene(decoded, 4, again, error) && again == wire);

    auto reject_encode = [&](const PreparedScene& candidate) {
        check(!encode_scene(candidate, 4, again, error) && !error.empty() && again == wire);
    };
    auto badFrame = frame;
    auto& badEffect = badFrame.layers[0].effects[1];
    for (int index : {-2, -1, 4, 65536}) {
        badEffect.foliageNoise = index;
        reject_encode(badFrame);
    }
    badEffect = foliage;
    badEffect.foliage.ratio = 0;
    reject_encode(badFrame);
    badEffect = foliage;
    badEffect.foliage.phase = std::numeric_limits<double>::quiet_NaN();
    reject_encode(badFrame);
    auto& legacyEffect = legacy.layers[0].effects[0];
    legacyEffect.foliageNoise = 0;
    reject_encode(legacy);
    legacyEffect.foliageNoise = -1;
    legacyEffect.foliage = p;
    reject_encode(legacy);

    auto reject_wire = [&](const std::vector<std::uint8_t>& bytes) {
        check(!decode_scene(bytes.data(), bytes.size(), 4, decoded, error) && !error.empty());
        check(encode_scene(decoded, 4, again, error) && again == wire);
    };
    for (unsigned index : {4u, 65535u}) {
        auto bad = wire;
        protocol_detail::write(bad.data() + payloadStart, index, 2);
        reject_wire(bad);
    }
    for (std::size_t i = 0; i < 7; ++i) {
        auto bad = wire;
        protocol_detail::write(bad.data() + payloadStart + 2 + 8 * i, UINT64_C(0x7ff0000000000000), 8);
        reject_wire(bad);
    }
    const double outside[] = {4.125, -65, 17, -1, .001, 65, 17};
    for (std::size_t i = 0; i < 7; ++i) {
        auto bad = wire;
        std::uint64_t bits = 0;
        std::memcpy(&bits, &outside[i], 8);
        protocol_detail::write(bad.data() + payloadStart + 2 + 8 * i, bits, 8);
        reject_wire(bad);
    }
    auto bad = wire;
    bad[effectStart] = 9;
    reject_wire(bad);

    auto single = frame;
    single.layers.resize(1);
    single.geometry.resize(1);
    single.layers[0].effects = {foliage};
    std::vector<std::uint8_t> singleWire;
    check(encode_scene(single, 4, singleWire, error));
    check(singleWire.size() == 80 + 104 + 400 + 58);
    for (std::size_t size = singleWire.size() - 58; size < singleWire.size(); ++size) {
        reject_wire({singleWire.begin(), singleWire.begin() + size});
    }
    singleWire[80 + 104] = 0;
    reject_wire(singleWire);

    auto masked = frame;
    auto& maskedEffect = masked.layers[0].effects[1];
    maskedEffect.mask = 2;
    maskedEffect.maskUvScale = {.75, .5};
    std::vector<std::uint8_t> maskedWire;
    check(encode_scene(masked,4,maskedWire,error) && maskedWire.size() == wire.size());
    check(decode_scene(maskedWire.data(),maskedWire.size(),4,decoded,error));
    check(decoded.layers[0].effects[1].mask == 2 && decoded.layers[0].effects[1].maskUvScale == maskedEffect.maskUvScale);
    check(encode_scene(decoded,4,maskedWire,error));
    maskedEffect.maskUvScale[0] = 1.001;
    reject_encode(masked);
}
static void waterwaves_perspective_amount_codec() {
    auto frame = example();
    auto& amount = frame.layers[0].effects[1].water.perspectiveAmount;
    constexpr std::size_t flagsOffset = 80 + 104 + 400 + 1;
    constexpr std::size_t amountOffset = 80 + 104 + 2 * 400;
    constexpr std::uint8_t amountFlag = 1u << 5;
    std::string error;
    std::vector<std::uint8_t> legacy, baseline, wire, roundtrip;
    PreparedScene decoded;
    check(encode_scene(frame, 4, legacy, error));
    check(liveshell_prepared_baseline::encode_scene(frame, 4, baseline, error) && baseline == legacy);
    check(decode_scene(baseline.data(), baseline.size(), 4, decoded, error));
    check(decoded.layers[0].effects[1].water.perspectiveAmount == 0);
    amount = -0.0;
    check(encode_scene(frame, 4, wire, error) && wire == legacy);
    for (double value : {-1e9, -.25, .75, 1e9}) {
        amount = value;
        check(encode_scene(frame, 4, wire, error));
        check(wire.size() == legacy.size() + 8 && wire[flagsOffset] == (legacy[flagsOffset] | amountFlag));
        check(!liveshell_prepared_baseline::decode_scene(wire.data(), wire.size(), 4, decoded, error));
        check(decode_scene(wire.data(), wire.size(), 4, decoded, error));
        check(decoded.layers[0].effects[1].water.perspectiveAmount == value);
        check(encode_scene(decoded, 4, roundtrip, error) && roundtrip == wire);
    }
    const auto reject = [&](const std::vector<std::uint8_t>& bad) {
        check(!decode_scene(bad.data(), bad.size(), 4, decoded, error) && !error.empty());
        check(encode_scene(decoded, 4, roundtrip, error) && roundtrip == wire);
    };
    auto bad = wire;
    bad[flagsOffset - 400] |= amountFlag; // Misplaced on the preceding opacity effect.
    reject(bad);
    bad = wire;
    bad.erase(bad.begin() + amountOffset, bad.begin() + amountOffset + 8);
    reject(bad);
    for (double value : {0., 1e9 + 1, std::numeric_limits<double>::infinity(),
                         std::numeric_limits<double>::quiet_NaN()}) {
        std::uint64_t bits;
        std::memcpy(&bits, &value, sizeof(bits));
        bad = wire;
        protocol_detail::write(bad.data() + amountOffset, bits, 8);
        reject(bad);
        if (value != 0) {
            amount = value;
            check(!encode_scene(frame, 4, roundtrip, error) && roundtrip == wire);
        }
    }
    amount = 0;
    frame.layers[0].effects[0].water.perspectiveAmount = .25;
    check(!encode_scene(frame, 4, roundtrip, error) && roundtrip == wire);
}
static void waterflow_codec() {
    auto frame = example();
    frame.layers.resize(1);
    frame.geometry.resize(1);
    auto& layer = frame.layers[0];
    Effect waterflow;
    waterflow.type = "waterflow";
    waterflow.flow = 2;
    waterflow.timeOffset = 3;
    waterflow.flowUvScale = {.625, .75};
    waterflow.waterflow = {-1.5, .625, 3.25, .35, true};
    layer.effects = {waterflow, Effect{}};
    layer.effects[1].type = "opacity";

    constexpr std::size_t effectStart = 80 + 104;
    constexpr std::size_t payloadStart = effectStart + 400;
    constexpr std::size_t payloadEnd = payloadStart + 33;
    const auto bits = [](double value) {
        std::uint64_t encoded = 0;
        std::memcpy(&encoded, &value, 8);
        return encoded;
    };
    std::string error;
    std::vector<std::uint8_t> wire, again;
    PreparedScene decoded;
    check(encode_scene(frame, 4, wire, error));
    check(wire.size() == payloadEnd + 400 && wire[4] == 1 && wire[5] == 0);
    check(wire[effectStart] == 12 && wire[payloadEnd] == 0 && wire[payloadEnd - 1] == 1);
    check(protocol_detail::read(wire.data() + effectStart + 4, 2) == 3);
    check(protocol_detail::read(wire.data() + effectStart + 6, 2) == 2);
    const auto& p = waterflow.waterflow;
    const double params[] = {p.speed, p.strength, p.phaseScale, p.feather};
    for (std::size_t i = 0; i < 4; ++i)
        check(protocol_detail::read(wire.data() + payloadStart + 8 * i, 8) == bits(params[i]));
    check(!liveshell_prepared_baseline::decode_scene(wire.data(), wire.size(), 4, decoded, error));
    check(decode_scene(wire.data(), wire.size(), 4, decoded, error));
    const auto& actual = decoded.layers[0].effects[0];
    check(actual.type == "waterflow" && actual.flow == 2 && actual.timeOffset == 3);
    check(actual.flowUvScale == waterflow.flowUvScale && actual.flowFrames.empty() && actual.timeOffsetFrames.empty());
    check(decoded.layers[0].effects[1].type == "opacity");
    check(encode_scene(decoded, 4, again, error) && again == wire);

    auto reject_wire = [&](const std::vector<std::uint8_t>& bad) {
        check(!decode_scene(bad.data(), bad.size(), 4, decoded, error) && !error.empty());
        check(encode_scene(decoded, 4, again, error) && again == wire);
    };
    auto bad = wire;
    bad[82] = 1;
    reject_wire(bad);
    bad = wire;
    bad[payloadEnd - 1] = 2;
    reject_wire(bad);
    for (const auto offset : {4u, 6u}) {
        for (const auto index : {4u, 65535u}) {
            bad = wire;
            protocol_detail::write(bad.data() + effectStart + offset, index, 2);
            reject_wire(bad);
        }
    }
    const double outside[] = {64.125, -16.125, -.125, .525};
    for (std::size_t i = 0; i < 4; ++i) {
        for (const auto value : {bits(outside[i]), bits(std::numeric_limits<double>::quiet_NaN())}) {
            bad = wire;
            protocol_detail::write(bad.data() + payloadStart + 8 * i, value, 8);
            reject_wire(bad);
        }
    }
    bad = wire;
    protocol_detail::write(bad.data() + effectStart + 8, bits(2), 8);
    reject_wire(bad);

    auto single = frame;
    single.layers[0].effects.resize(1);
    std::vector<std::uint8_t> singleWire;
    check(encode_scene(single, 4, singleWire, error) && singleWire.size() == payloadEnd);
    for (std::size_t size = payloadStart; size < payloadEnd; ++size)
        reject_wire({singleWire.begin(), singleWire.begin() + size});

    const std::vector<std::function<void(Effect&)>> mutations{
        [](Effect& e) { e.flowFrames = {{2, 1}}; },
        [](Effect& e) { e.timeOffsetFrames = {{3, 1}}; },
        [](Effect& e) { e.flowAnimationRate = 2; },
        [](Effect& e) { e.timeOffsetUvScale = {2, 1}; },
        [](Effect& e) { e.flowUvScale = {0, 1}; },
        [](Effect& e) { e.flowUvScale = {1.25, 1}; },
        [](Effect& e) { e.mask = 2; },
        [](Effect& e) { e.waterflow.feather = .75; }
    };
    for (const auto& mutate : mutations) {
        layer.effects[0] = waterflow;
        mutate(layer.effects[0]);
        check(!encode_scene(frame, 4, again, error) && !error.empty() && again == wire);
    }
    layer.effects[0] = waterflow;
    layer.effects[1].waterflow = p;
    check(!encode_scene(frame, 4, again, error) && !error.empty() && again == wire);
    layer.effects[1].waterflow = {};
    layer.effects[0].waterflow.linearBlend = false;
    layer.asset = -1;
    layer.frames.clear();
    check(encode_scene(frame, 4, again, error) && again[payloadEnd - 1] == 0);
    check(decode_scene(again.data(), again.size(), 4, decoded, error));
    check(decoded.layers[0].asset == -1 && !decoded.layers[0].effects[0].waterflow.linearBlend);
}
static void waterripple_codec() {
    auto frame = example();
    frame.layers.resize(1);
    frame.geometry.resize(1);
    Effect effect;
    effect.type = "waterripple";
    effect.flow = 2;
    effect.mask = 3;
    effect.maskUvScale = {.9375, .52734375};
    auto& p = effect.waterripple;
    p.animationSpeed = .24;
    p.strength = -.41;
    p.reverseScroll = p.perspective = p.specular = true;
    p.specularColor = {.3, .6, .8};
    p.points = {{{.1,.15}, {.9,.17}, {.8,.93}, {.14,.85}}};
    frame.layers[0].effects = {effect};
    std::vector<std::uint8_t> encoded, roundtrip;
    PreparedScene decoded;
    std::string error;
    check(encode_scene(frame, 4, encoded, error));
    check(encoded.size() == 80 + 104 + 400 + 153 && encoded[184] == 13 && encoded.back() == 7);
    check(decode_scene(encoded.data(), encoded.size(), 4, decoded, error));
    const auto& result = decoded.layers[0].effects[0];
    check(result.type == effect.type && result.waterripple == p);
    check(result.flow == effect.flow && result.mask == effect.mask && result.maskUvScale == effect.maskUvScale);
    check(encode_scene(decoded, 4, roundtrip, error) && roundtrip == encoded);
    encoded.back() = 8;
    check(!decode_scene(encoded.data(), encoded.size(), 4, decoded, error));
    frame.layers[0].effects[0].flow = -1;
    check(!encode_scene(frame, 4, roundtrip, error));
    frame.layers[0].effects[0] = effect;
    frame.layers[0].effects[0].waterripple.points.fill({0,0});
    check(!encode_scene(frame, 4, roundtrip, error));
}

static void tint_codec() {
    auto frame = example();
    frame.layers.resize(1);
    frame.geometry.resize(1);
    Effect effect;
    effect.type = "tint";
    effect.mask = 2;
    effect.maskUvScale = {.875,.6};
    effect.tint = liveshell_tint::Params{31,{.1,.5,.9},.42,true};
    frame.layers[0].effects = {effect};
    std::vector<std::uint8_t> encoded, roundtrip;
    PreparedScene decoded;
    std::string error;
    check(encode_scene(frame, 4, encoded, error));
    check(encoded.size() == 80 + 104 + 400 + 34 && encoded[184] == 14 && encoded.back() == 1);
    check(decode_scene(encoded.data(), encoded.size(), 4, decoded, error));
    const auto& result=decoded.layers[0].effects[0];
    check(result.type=="tint" && result.mask==2 && result.maskUvScale==effect.maskUvScale);
    check(result.tint && result.tint->blendMode==31 && result.tint->color==effect.tint->color &&
        result.tint->opacity==.42 && result.tint->opaqueNormal);
    check(encode_scene(decoded, 4, roundtrip, error) && roundtrip == encoded);
    encoded.back() = 2;
    check(!decode_scene(encoded.data(), encoded.size(), 4, decoded, error));
    frame.layers[0].effects[0].tint->blendMode=33;
    check(!encode_scene(frame, 4, roundtrip, error));
    frame.layers[0].effects[0]=effect;
    frame.layers[0].effects[0].mask=4;
    check(!encode_scene(frame, 4, roundtrip, error));

    Effect blend;
    blend.type="textureblend";
    blend.flow=2;
    blend.flowUvScale={.96, .72};
    blend.textureBlend=liveshell_texture_blend::Params{2, 1.35};
    frame.layers[0].effects={blend};
    check(encode_scene(frame,4,encoded,error));
    check(encoded.size()==80+104+400+9&&encoded[184]==15&&encoded.back()==2);
    check(decode_scene(encoded.data(),encoded.size(),4,decoded,error));
    const auto& decodedBlend=decoded.layers[0].effects[0];
    check(decodedBlend.type=="textureblend"&&decodedBlend.flow==2&&decodedBlend.flowUvScale==blend.flowUvScale&&
          decodedBlend.textureBlend&&decodedBlend.textureBlend->blendMode==2&&decodedBlend.textureBlend->multiply==1.35);
    check(encode_scene(decoded,4,roundtrip,error)&&roundtrip==encoded);
    encoded.back()=33;
    check(!decode_scene(encoded.data(),encoded.size(),4,decoded,error));
}

static void god_rays_codec() {
    auto frame = example();
    frame.layers.resize(1);
    frame.geometry.resize(1);
    auto& effects = frame.layers[0].effects;
    effects = {Effect{}};
    auto& effect = effects[0];
    effect.type = "godrays";
    effect.shineNoise = 2;
    effect.shineMask = 3;
    effect.shineCopyBackground = true;
    auto& params = effect.shine.emplace();
    params.edges = 2;
    params.samples = 4;
    params.godRays = liveshell_shine::GodRays{{.25, .75}, true, .125};

    constexpr std::size_t effectStart = 80 + 104;
    constexpr std::size_t raysStart = effectStart + 400 + 113;
    constexpr std::size_t casterOffset = raysStart + 24;
    std::vector<std::uint8_t> wire, again;
    std::string error;
    PreparedScene decoded;
    check(encode_scene(frame, 4, wire, error));
    check(wire.size() == casterOffset + 1 && wire[4] == 1 && wire[effectStart] == 16);
    check(wire[casterOffset] == 1 && decode_scene(wire.data(), wire.size(), 4, decoded, error));
    const auto& result = decoded.layers[0].effects[0];
    check(result.type == effect.type && result.shineNoise == 2 && result.shineMask == 3 && result.shineCopyBackground);
    check(result.shine && result.shine->edges == 2 && result.shine->samples == 4 && result.shine->godRays);
    const auto& rays = *result.shine->godRays;
    check(rays.center == params.godRays->center && rays.directional && rays.noiseSmoothness == .125);
    check(encode_scene(decoded, 4, again, error) && again == wire);

    auto reject = [&](const std::vector<std::uint8_t>& bad, std::size_t size) {
        check(!decode_scene(bad.data(), size, 4, decoded, error) && !error.empty());
        check(encode_scene(decoded, 4, again, error) && again == wire);
    };
    for (std::size_t size = raysStart; size < wire.size(); ++size)
        reject(wire, size);
    auto bad = wire;
    bad[casterOffset] = 2;
    reject(bad, bad.size());
    for (const auto offset : {raysStart, raysStart + 8, raysStart + 16}) {
        bad = wire;
        protocol_detail::write(bad.data() + offset, UINT64_C(0x7ff8000000000000), 8);
        reject(bad, bad.size());
    }

    params.godRays->directional = false;
    check(encode_scene(frame, 4, again, error) && again[casterOffset] == 0);
    check(decode_scene(again.data(), again.size(), 4, decoded, error));
    check(!decoded.layers[0].effects[0].shine->godRays->directional);
}

static void quarter_blur_codec() {
    auto frame = example();
    frame.layers.resize(1);
    frame.geometry.resize(1);
    Effect effect;
    effect.type = "blur";
    effect.mask = 2;
    effect.maskUvScale = {.75, .5};
    auto& params = effect.quarterBlur.emplace();
    params.kernels = {7, 3};
    params.scale = {.5, 1.5};
    params.color = {.3, .4, .7};
    params.offset = {2, -4};
    params.alpha = .75;
    params.composite = 2;
    params.blurAlpha = false;
    frame.layers[0].effects = {effect};

    constexpr std::size_t effectStart = 80 + 104;
    constexpr std::size_t paramsStart = effectStart + 400;
    std::vector<std::uint8_t> wire, again;
    std::string error;
    PreparedScene decoded;
    check(encode_scene(frame, 4, wire, error) && wire[effectStart] == 17);
    check(wire.size() == paramsStart + 68 && decode_scene(wire.data(), wire.size(), 4, decoded, error));
    const auto& result = decoded.layers[0].effects[0];
    check(result.type == "blur" && result.mask == effect.mask && result.maskUvScale == effect.maskUvScale &&
          result.quarterBlur && result.quarterBlur->kernels == params.kernels && result.quarterBlur->scale == params.scale &&
          result.quarterBlur->color == params.color && result.quarterBlur->offset == params.offset &&
          result.quarterBlur->alpha == params.alpha && result.quarterBlur->composite == params.composite &&
          !result.quarterBlur->blurAlpha);
    check(encode_scene(decoded, 4, again, error) && again == wire);
    for (const auto& [offset, value] : {std::pair{paramsStart, 5}, {paramsStart + 2, 4}, {paramsStart + 3, 2}}) {
        auto bad = wire;
        bad[offset] = std::uint8_t(value);
        check(!decode_scene(bad.data(), bad.size(), 4, decoded, error));
        check(encode_scene(decoded, 4, again, error) && again == wire);
    }
    check(!decode_scene(wire.data(), wire.size() - 1, 4, decoded, error));
}

static void shader_codec(const char* name, unsigned tag, int limit) {
    auto frame = example();
    Effect shader;
    shader.type = name;
    shader.shaderProgram = limit - 1;
    auto& chain = frame.layers[0].effects;
    chain.insert(chain.begin() + 1, shader);

    constexpr std::size_t effectStart = 80 + 104 + 400;
    constexpr std::size_t programOffset = effectStart + 400;
    std::string error;
    std::vector<std::uint8_t> wire, again;
    PreparedScene decoded;
    check(encode_scene(frame, 4, wire, error));
    check(wire.size() == 80 + 2 * 104 + 6 * 400 + 1 + 3 * 32 + 6 * 4);
    check(wire[4] == 1 && wire[5] == 0 && wire[effectStart] == tag);
    check(wire[programOffset] == shader.shaderProgram && wire[programOffset + 1] == 1);
    check(!liveshell_prepared_baseline::decode_scene(wire.data(), wire.size(), 4, decoded, error));
    check(decode_scene(wire.data(), wire.size(), 4, decoded, error));
    const auto& resolved = decoded.layers[0].effects;
    check(resolved[0].type == "opacity" && resolved[0].shaderProgram == -1);
    check(resolved[1].type == shader.type && resolved[1].shaderProgram == shader.shaderProgram);
    check(resolved[2].type == "waterwaves" && resolved[2].shaderProgram == -1);
    check(decoded.geometry[1].indices == frame.geometry[1].indices);
    check(encode_scene(decoded, 4, again, error) && again == wire);

    for (int index : {-2, -1, limit, std::numeric_limits<int>::max()}) {
        chain[1].shaderProgram = index;
        check(!encode_scene(frame, 4, again, error) && !error.empty() && again == wire);
    }
    chain[1] = shader;
    chain[0].shaderProgram = 0;
    check(!encode_scene(frame, 4, again, error) && !error.empty() && again == wire);
    chain[0].shaderProgram = -1;
    frame.layers[1].effects = {shader};
    if (shader.type == "sourceshader") {
        std::vector<std::uint8_t> puppetWire;
        PreparedScene puppet;
        check(encode_scene(frame, 4, puppetWire, error));
        check(decode_scene(puppetWire.data(), puppetWire.size(), 4, puppet, error));
        check(puppet.layers[1].effects.size() == 1);
        check(puppet.layers[1].effects[0].type == shader.type);
        check(puppet.layers[1].effects[0].shaderProgram == shader.shaderProgram);
    } else {
        check(!encode_scene(frame, 4, again, error) && !error.empty() && again == wire);
    }

    const auto reject_wire = [&](const std::vector<std::uint8_t>& bad) {
        check(!decode_scene(bad.data(), bad.size(), 4, decoded, error) && !error.empty());
        check(encode_scene(decoded, 4, again, error) && again == wire);
    };
    for (int index : {limit, 255}) {
        auto bad = wire;
        bad[programOffset] = static_cast<std::uint8_t>(index);
        reject_wire(bad);
    }
    auto bad = wire;
    bad[effectStart + 1] = 4; // Shake noise is not part of the source shader record.
    reject_wire(bad);

    auto single = frame;
    single.layers.resize(1);
    single.geometry.resize(1);
    shader.shaderProgram = 0;
    single.layers[0].effects = {shader};
    check(encode_scene(single, 4, bad, error) && bad.size() == 80 + 104 + 400 + 1);
    PreparedScene firstProgram;
    check(decode_scene(bad.data(), bad.size(), 4, firstProgram, error));
    check(firstProgram.layers[0].effects[0].shaderProgram == 0);
    bad.pop_back();
    reject_wire(bad);
}

static void history_shader_codec() {
    using liveshell_source_shader::Type;
    auto frame = example();
    Effect shader;
    shader.type = "shadergraph";
    shader.shaderProgram = 0;
    frame.layers[0].effects = {shader};
    std::string error;
    std::vector<std::uint8_t> legacy, wire, again;
    PreparedScene decoded;
    constexpr std::size_t tagOffset = 80 + 104;
    constexpr std::size_t keyOffset = tagOffset + 400 + 1;
    constexpr unsigned key = 513;

    for (bool live : {false, true}) {
        shader.shaderUniforms.clear();
        if (live) shader.shaderUniforms.push_back({liveshell_source_shader::maxGraphPasses - 1, 2, Type::Float, {0.25}});
        shader.historyKey = 0;
        frame.layers[0].effects[0] = shader;
        check(encode_scene(frame, 4, legacy, error));
        shader.historyKey = key;
        frame.layers[0].effects[0] = shader;
        check(encode_scene(frame, 4, wire, error));
        check(wire.size() == legacy.size() + (live ? 2 : 3));
        check(wire[tagOffset] == 22 && wire[keyOffset] == 1 && wire[keyOffset + 1] == 2);
        check(wire[keyOffset + 2] == unsigned(live));
        check(decode_scene(wire.data(), wire.size(), 4, decoded, error));
        const auto& resolved = decoded.layers[0].effects[0];
        check(resolved.historyKey == key && resolved.shaderUniforms.size() == unsigned(live));
        if (live) check(resolved.shaderUniforms[0].pass == liveshell_source_shader::maxGraphPasses - 1 &&
                        resolved.shaderUniforms[0].value[0] == 0.25);
        check(encode_scene(decoded, 4, again, error) && again == wire);
    }
    for (unsigned invalid : {0u, maxShaderHistoryKey + 1}) {
        auto bad = wire;
        bad[keyOffset] = std::uint8_t(invalid);
        bad[keyOffset + 1] = std::uint8_t(invalid >> 8);
        check(!decode_scene(bad.data(), bad.size(), 4, decoded, error) && !error.empty());
    }
    frame.layers[0].effects.push_back(shader);
    check(!encode_scene(frame, 4, again, error) && !error.empty());
    frame.layers[0].effects.pop_back();
    frame.layers[0].effects[0].type = "sourceshader";
    frame.layers[0].effects[0].shaderUniforms.clear();
    check(!encode_scene(frame, 4, again, error) && !error.empty());
}

static void shader_pointer_codec() {
    auto frame = example();
    std::string error;
    std::vector<std::uint8_t> oldWire, wire, again;
    PreparedScene decoded;
    check(encode_scene(frame, 4, oldWire, error));
    frame.shaderPointer = ShaderPointer{{.125, .75}, true};
    check(encode_scene(frame, 4, wire, error));
    check(wire.size() == oldWire.size() + 17 && wire[6] == 1 && wire[96] == 1);
    check(!liveshell_prepared_baseline::decode_scene(wire.data(), wire.size(), 4, decoded, error));
    check(decode_scene(wire.data(), wire.size(), 4, decoded, error));
    check(decoded.shaderPointer && decoded.shaderPointer->position == frame.shaderPointer->position && decoded.shaderPointer->pressed);
    check(encode_scene(decoded, 4, again, error) && again == wire);
    auto bad = wire;
    bad[96] = 2;
    check(!decode_scene(bad.data(), bad.size(), 4, decoded, error));
    bad = wire;
    bad[6] = 4;
    check(!decode_scene(bad.data(), bad.size(), 4, decoded, error));
    check(!decode_scene(wire.data(), 96, 4, decoded, error));
    check(encode_scene(decoded, 4, again, error) && again == wire);
    for (double invalid : {-0.1, 1.001, std::numeric_limits<double>::quiet_NaN()}) {
        frame.shaderPointer->position[0] = invalid;
        check(!encode_scene(frame, 4, again, error));
    }
    check(decode_scene(oldWire.data(), oldWire.size(), 4, decoded, error) && !decoded.shaderPointer);
}

static void audio_spectrum_codec() {
    auto frame = example();
    std::string error;
    std::vector<std::uint8_t> legacy, wire, again;
    check(liveshell_prepared_baseline::encode_scene(frame, 4, legacy, error));
    check(encode_scene(frame, 4, wire, error) && wire == legacy);

    auto& spectrum = frame.audioSpectrum.emplace();
    spectrum[0] = .5f;
    spectrum[63] = .25f;
    spectrum[64] = 1.f;
    spectrum[127] = .75f;
    check(encode_scene(frame, 4, wire, error));
    constexpr std::size_t offset = 80, spectrumBytes = 512;
    check(wire.size() == legacy.size() + spectrumBytes && wire[6] == 2 && wire[7] == 0);
    check(protocol_detail::read(wire.data() + offset, 4) == 0x3f000000u);
    check(protocol_detail::read(wire.data() + offset + 64 * 4, 4) == 0x3f800000u);
    check(std::equal(wire.begin() + offset + spectrumBytes, wire.end(), legacy.begin() + offset));
    PreparedScene decoded;
    check(!liveshell_prepared_baseline::decode_scene(wire.data(), wire.size(), 4, decoded, error));
    check(decode_scene(wire.data(), wire.size(), 4, decoded, error));
    check(decoded.audioSpectrum == frame.audioSpectrum && !decoded.shaderPointer);
    check(encode_scene(decoded, 4, again, error) && again == wire);

    const auto rejectWire = [&](const std::vector<std::uint8_t>& bad, std::size_t size) {
        check(!decode_scene(bad.data(), size, 4, decoded, error) && !error.empty());
        check(encode_scene(decoded, 4, again, error) && again == wire);
    };
    rejectWire(wire, offset + spectrumBytes - 1);
    for (const auto bits : {0x7f800000u, 0x7fc00000u, 0xbf000000u, 0x3f800001u}) {
        auto bad = wire;
        protocol_detail::write(bad.data() + offset + 127 * 4, bits, 4);
        rejectWire(bad, bad.size());
    }
    for (const auto invalid : {-0.5f, 1.5f, std::numeric_limits<float>::infinity(),
                               std::numeric_limits<float>::quiet_NaN()}) {
        spectrum.back() = invalid;
        check(!encode_scene(frame, 4, again, error) && !error.empty() && again == wire);
    }
    spectrum.back() = .75f;
    frame.shaderPointer = ShaderPointer{{.125, .75}, true};
    check(encode_scene(frame, 4, wire, error));
    check(wire.size() == legacy.size() + 17 + spectrumBytes && wire[6] == 3 && wire[96] == 1);
    check(decode_scene(wire.data(), wire.size(), 4, decoded, error));
    check(decoded.audioSpectrum == frame.audioSpectrum && decoded.shaderPointer &&
          decoded.shaderPointer->position == frame.shaderPointer->position && decoded.shaderPointer->pressed);
    check(encode_scene(decoded, 4, again, error) && again == wire);
    check(decode_scene(legacy.data(), legacy.size(), 4, decoded, error));
    check(!decoded.audioSpectrum && !decoded.shaderPointer);
    check(encode_scene(decoded, 4, again, error) && again == legacy);
}

static void artwork_codec() {
    constexpr std::size_t extension = 80;
    std::string error;
    std::vector<std::uint8_t> wire, again;
    auto frame = example();
    auto& layer = frame.layers[0];
    frame.artwork[0] = liveshell_scene_artwork::Image{2, 1, {1, 2, 3, 4, 5, 6, 7, 8}};
    frame.artwork[1] = liveshell_scene_artwork::Image{1, 1, {11, 12, 13, 14}};
    layer.asset = 4;
    auto& blend = layer.effects.emplace_back();
    blend.type = "textureblend";
    blend.flow = 5;
    blend.textureBlend.emplace();
    check(encode_scene(frame, 4, wire, error));
    check(wire[6] == 4 && wire[12] == 4 && wire[extension] == 3);
    check(wire[extension + 1] == 2 && wire[extension + 5] == 1);
    check(wire[extension + 13] == 1 && wire[extension + 17] == 11);
    PreparedScene decoded;
    check(!liveshell_prepared_baseline::decode_scene(wire.data(), wire.size(), 4, decoded, error));
    check(decode_scene(wire.data(), wire.size(), 4, decoded, error));
    check(decoded.layers[0].asset == 4 && decoded.layers[0].effects.back().flow == 5);
    check(decoded.artwork[0] && decoded.artwork[1] &&
          decoded.artwork[0]->width == 2 && decoded.artwork[1]->height == 1 &&
          decoded.artwork[0]->pixels == frame.artwork[0]->pixels &&
          decoded.artwork[1]->pixels == frame.artwork[1]->pixels);
    check(encode_scene(decoded, 4, again, error) && again == wire);
    const auto rejectWire = [&](const auto& bad, std::size_t size, std::size_t assets = 4) {
        check(!decode_scene(bad.data(), size, assets, decoded, error) && !error.empty());
        check(encode_scene(decoded, 4, again, error) && again == wire);
    };
    rejectWire(wire, wire.size(), 6);
    for (std::size_t n = extension; n < extension + 21; ++n) rejectWire(wire, n);
    for (const std::uint8_t mask : {0, 4, 255}) {
        auto bad = wire;
        bad[extension] = mask;
        rejectWire(bad, bad.size());
    }
    for (std::uint64_t width : {0u, 257u, 65535u}) {
        auto bad = wire;
        protocol_detail::write(bad.data() + extension + 1, width, 2);
        rejectWire(bad, bad.size());
    }
    auto bad = wire;
    constexpr auto firstLayer = extension + 21;
    constexpr auto firstEffect = firstLayer + 104;
    protocol_detail::write(bad.data() + firstEffect + 2, 4, 2);
    rejectWire(bad, bad.size());
    bad = wire;
    protocol_detail::write(bad.data() + firstEffect + 6, 5, 2);
    rejectWire(bad, bad.size());
    const auto rejectFrame = [&](const auto& invalid) {
        check(!encode_scene(invalid, 4, again, error) && !error.empty() && again == wire);
    };
    auto invalid = frame;
    invalid.artwork[0]->pixels.pop_back();
    rejectFrame(invalid);
    invalid = frame;
    invalid.layers[0].effects[0].mask = 4;
    rejectFrame(invalid);
    invalid = frame;
    invalid.layers[0].effects.back().flow = 6;
    rejectFrame(invalid);
    invalid = frame;
    invalid.layers[1].asset = 5;
    rejectFrame(invalid);
    invalid = frame;
    invalid.layers[0].mediaArtwork = liveshell_scene_artwork::Provider::Current;
    rejectFrame(invalid);
    invalid = frame;
    invalid.layers[0].effects.back().mediaArtwork = liveshell_scene_artwork::Provider::Previous;
    rejectFrame(invalid);
    frame.artwork[0].reset();
    blend.flow = 4;
    frame.shaderPointer = ShaderPointer{{.25, .5}, true};
    frame.audioSpectrum.emplace().fill(.5f);
    check(encode_scene(frame, 4, wire, error));
    check(wire[6] == 7 && wire[extension + 17 + scene_detail::audio_spectrum_bytes] == 2);
    check(decode_scene(wire.data(), wire.size(), 4, decoded, error));
    check(!decoded.artwork[0] && decoded.artwork[1] && decoded.shaderPointer &&
          decoded.audioSpectrum == frame.audioSpectrum);
    check(encode_scene(decoded, 4, again, error) && again == wire);
    frame.artwork = {};
    layer.asset = 0;
    blend.flow = 1;
    check(encode_scene(frame, 4, wire, error) && wire[6] == 3);
    check(decode_scene(wire.data(), wire.size(), 4, decoded, error));
    check(!decoded.artwork[0] && !decoded.artwork[1]);

    constexpr auto axis = liveshell_scene_artwork::max_axis;
    frame.artwork[0] = liveshell_scene_artwork::Image{axis, axis,
        std::vector<std::uint8_t>(4 * axis * axis, 251)};
    frame.artwork[1] = frame.artwork[0];
    layer.asset = 1024;
    blend.flow = 1025;
    check(encode_scene(frame, 1024, wire, error));
    check(decode_scene(wire.data(), wire.size(), 1024, decoded, error));
    check(decoded.layers[0].asset == 1024 && decoded.layers[0].effects.back().flow == 1025);
    check(encode_scene(decoded, 1024, again, error) && again == wire);
}

static void raster_text_codec() {
    PreparedScene frame;
    frame.outputWidth = 320; frame.outputHeight = 180;
    frame.authoredWidth = 320; frame.authoredHeight = 180;
    auto& layer = frame.layers.emplace_back();
    layer.asset = 0; layer.width = 160; layer.height = 60;
    layer.rasterText = true;
    layer.effects.emplace_back().type = "opacity";
    auto& mesh = frame.geometry.emplace_back();
    mesh.vertices = {{.25, .75, .125, .875}, {.75, .75, .375, .875},
                     {.75, .25, .375, .625}, {.25, .25, .125, .625}};
    mesh.indices = {0, 1, 2, 0, 2, 3};
    std::string error;
    std::vector<std::uint8_t> wire, again;
    PreparedScene decoded;
    check(encode_scene(frame, 1, wire, error));
    check(wire[4] == 1 && wire[82] == 0 && wire[83] == 5);
    check(!liveshell_prepared_baseline::decode_scene(wire.data(), wire.size(), 1, decoded, error));
    check(decode_scene(wire.data(), wire.size(), 1, decoded, error));
    check(decoded.layers[0].rasterText && decoded.layers[0].asset == 0 && decoded.layers[0].puppet == -1);
    check(decoded.geometry[0].vertices.size() == 4 && decoded.geometry[0].indices == mesh.indices);
    check(encode_scene(decoded, 1, again, error) && again == wire);
    auto reject_encode = [&](const PreparedScene& bad) {
        again = wire;
        check(!encode_scene(bad, 1, again, error) && !error.empty() && again == wire);
    };
    auto bad = frame; bad.layers[0].asset = -1; reject_encode(bad);
    bad = frame; bad.layers[0].rasterText = false; reject_encode(bad);
    bad = frame; bad.layers[0].effects.clear(); reject_encode(bad);
    bad = frame; bad.layers[0].puppet = 0; reject_encode(bad);
    bad = frame; bad.layers[0].copyBackground = true; bad.layers[0].blend = "copy"; reject_encode(bad);
    bad = frame; bad.layers[0].copyBackground = true; bad.layers[0].shaderCapture = 0; reject_encode(bad);
    bad = frame; bad.geometry[0].vertices[0].x = -.125; reject_encode(bad);
    bad = frame; bad.geometry[0].vertices[0].v = 1.125; reject_encode(bad);
    bad = frame; bad.geometry[0].indices[0] = 1; reject_encode(bad);
    bad = frame; bad.geometry[0].colors.resize(4); reject_encode(bad);
    auto reject_wire = [&](const std::vector<std::uint8_t>& bytes) {
        check(!decode_scene(bytes.data(), bytes.size(), 1, decoded, error) && !error.empty());
        check(encode_scene(decoded, 1, again, error) && again == wire);
    };
    auto bytes = wire; bytes[82] = 1; reject_wire(bytes);
    bytes = wire; bytes[82] = 129; reject_wire(bytes);
    bytes = wire; bytes[83] |= 2; reject_wire(bytes);
    bytes = wire; bytes[83] &= ~4; reject_wire(bytes);
    bytes = wire; bytes[85] = 0; reject_wire(bytes);
    bytes = wire; bytes.back() = 1; reject_wire(bytes);

    auto copy = frame;
    copy.layers[0].copyBackground = true;
    auto copiedWire = wire;
    copiedWire[82] = 128;
    check(encode_scene(copy, 1, again, error) && again == copiedWire);
    check(decode_scene(copiedWire.data(), copiedWire.size(), 1, decoded, error));
    check(decoded.layers[0].copyBackground && decoded.layers[0].rasterText &&
          decoded.geometry[0].indices == mesh.indices);
    check(encode_scene(decoded, 1, again, error) && again == copiedWire);

    frame.geometry[0] = {};
    check(encode_scene(frame, 1, wire, error));
    check(decode_scene(wire.data(), wire.size(), 1, decoded, error));
    check(decoded.layers[0].rasterText && decoded.geometry[0].vertices.empty());
    check(encode_scene(decoded, 1, again, error) && again == wire);

    frame.artwork[0] = liveshell_scene_artwork::Image{1, 1, {30, 60, 90, 255}};
    auto& blend = layer.effects.emplace_back();
    blend.type = "textureblend";
    blend.flow = 1;
    blend.textureBlend.emplace();
    check(encode_scene(frame, 1, wire, error));
    check(decode_scene(wire.data(), wire.size(), 1, decoded, error));
    check(decoded.layers[0].rasterText && decoded.layers[0].asset == 0 &&
          decoded.layers[0].effects.back().flow == 1);
    layer.asset = 1;
    reject_encode(frame);
}

static void composition_codec() {
    PreparedScene frame;
    frame.outputWidth = 320; frame.outputHeight = 180;
    frame.authoredWidth = 320; frame.authoredHeight = 180;
    Layer layer; layer.asset = -1; layer.width = 320; layer.height = 180;
    frame.layers.push_back(layer); frame.geometry.emplace_back();
    std::string error;
    std::vector<std::uint8_t> wire, again;
    PreparedScene decoded;
    check(encode_scene(frame, 0, wire, error));
    check(wire.size() == 184 && wire[80] == 255 && wire[81] == 255 && wire[4] == 1);
    check(!liveshell_prepared_baseline::decode_scene(wire.data(), wire.size(), 0, decoded, error));
    check(decode_scene(wire.data(), wire.size(), 0, decoded, error));
    check(decoded.layers[0].asset == -1 && decoded.layers[0].puppet == -1);
    check(encode_scene(decoded, 0, again, error) && again == wire);
    auto reject_encode = [&](const PreparedScene& bad) {
        again = wire;
        check(!encode_scene(bad, 0, again, error) && !error.empty() && again == wire);
    };
    auto bad = frame; bad.layers[0].asset = -2; reject_encode(bad);
    bad = frame; bad.layers[0].asset = 0; reject_encode(bad);
    bad = frame; bad.layers[0].frames = {{0, 1}}; reject_encode(bad);
    bad = frame; bad.layers[0].puppetAnimations.resize(1); reject_encode(bad);
    bad = frame; bad.layers[0].puppet = 0; reject_encode(bad);
    bad = frame; bad.layers[0].font = 0; reject_encode(bad);
    bad = frame; bad.layers[0].text = "source text"; reject_encode(bad);
    bad = frame; bad.layers[0].emitter.emplace(); reject_encode(bad);
    bad = frame; bad.layers[0].particleWarmupUs = 1; reject_encode(bad);
    bad = frame; bad.geometry[0].vertices.push_back({0, 0, 0, 0}); reject_encode(bad);
    auto reject_wire = [&](std::vector<std::uint8_t> bytes) {
        check(!decode_scene(bytes.data(), bytes.size(), 0, decoded, error) && !error.empty());
        check(encode_scene(decoded, 0, again, error) && again == wire);
    };
    auto bytes = wire; bytes[82] = 1; reject_wire(bytes);
    bytes = wire; protocol_detail::write(bytes.data() + 80, 65533, 2); reject_wire(bytes);
    // Every existing named effect remains available on the captured composition.
    for (const auto* name : scene_detail::effects) {
        Effect effect; effect.type = name;
        if (effect.type == "foliagesway") effect.foliageNoise = 0;
        if (effect.type == "shine") { effect.shine.emplace(); effect.shineCopyBackground = true; }
        if (effect.type == "gradientcolor") effect.gradientColor.emplace();
        auto withEffect = frame; withEffect.layers[0].effects = {effect};
        check(encode_scene(withEffect, 1, bytes, error));
        check(decode_scene(bytes.data(), bytes.size(), 1, decoded, error));
        check(decoded.layers[0].asset == -1 && decoded.layers[0].effects[0].type == name);
        check(encode_scene(decoded, 1, again, error) && again == bytes);
    }
    // Ordinary layer bytes retain compatibility with the frozen v1 codec.
    auto legacy = example();
    check(encode_scene(legacy, 4, wire, error));
    check(liveshell_prepared_baseline::encode_scene(legacy, 4, again, error) && again == wire);
}
static void viewport_capture_codec() {
    PreparedScene frame;
    frame.outputWidth = 640; frame.outputHeight = 360;
    frame.authoredWidth = 320; frame.authoredHeight = 180;
    auto& layer = frame.layers.emplace_back();
    frame.geometry.emplace_back();
    layer.asset = -1;
    layer.x = 160; layer.y = 90;
    layer.width = 320; layer.height = 180;
    layer.scaleX = 0.5; layer.scaleY = 1.25;
    Effect opacity;
    opacity.type = "opacity";
    layer.effects.push_back(opacity);

    constexpr std::size_t captureHighByte = 87;
    constexpr std::uint8_t viewportBit = 0x20;
    std::string error;
    std::vector<std::uint8_t> legacy, wire, again;
    PreparedScene decoded;
    check(encode_scene(frame, 1, legacy, error));
    check(legacy[4] == 1 && legacy[captureHighByte - 1] == 0 && legacy[captureHighByte] == 0);
    check(decode_scene(legacy.data(), legacy.size(), 1, decoded, error));
    check(!decoded.layers[0].viewportCapture);
    check(encode_scene(decoded, 1, again, error) && again == legacy);

    layer.viewportCapture = true;
    check(encode_scene(frame, 1, wire, error));
    auto expected = legacy;
    expected[captureHighByte] = viewportBit;
    check(wire == expected);
    check(decode_scene(wire.data(), wire.size(), 1, decoded, error));
    check(decoded.layers[0].viewportCapture && decoded.layers[0].shaderCapture == -1 &&
          decoded.layers[0].scaleX == layer.scaleX && decoded.layers[0].scaleY == layer.scaleY &&
          decoded.layers[0].effects[0].type == "opacity");
    check(encode_scene(decoded, 1, again, error) && again == wire);

    const auto reject_capture = [&](PreparedScene bad) {
        again = wire;
        check(!encode_scene(bad, 1, again, error) && !error.empty() && again == wire);
        bad.layers[0].viewportCapture = false;
        std::vector<std::uint8_t> bytes;
        check(encode_scene(bad, 1, bytes, error));
        bytes[captureHighByte] |= viewportBit;
        check(!decode_scene(bytes.data(), bytes.size(), 1, decoded, error) && !error.empty());
        check(encode_scene(decoded, 1, again, error) && again == wire);
    };
    auto bad = frame; bad.layers[0].asset = 0; reject_capture(bad);
    bad = frame; bad.layers[0].x += 1; reject_capture(bad);
    bad = frame; bad.layers[0].width -= 1; reject_capture(bad);
    bad = frame; bad.layers[0].angle = 1; reject_capture(bad);
    bad = frame; bad.layers[0].scaleX = -1; reject_capture(bad);
    bad = frame;
    bad.layers[0].visible = false;
    bad.layers[0].captureWhenHidden = true;
    bad.layers[0].shaderCapture = 0;
    bad.layers[0].effects.clear();
    reject_capture(bad);
}

static void processed_background_capture_codec() {
    PreparedScene frame;
    frame.outputWidth = 320; frame.outputHeight = 180;
    frame.authoredWidth = 320; frame.authoredHeight = 180;
    auto& layer = frame.layers.emplace_back();
    frame.geometry.emplace_back();
    layer.asset = 0; layer.width = 160; layer.height = 90;
    layer.shaderCapture = 2;
    layer.copyBackground = true;
    layer.captureEffectOutput = true;
    Effect opacity;
    opacity.type = "opacity";

    constexpr std::size_t captureByte = 86;
    std::string error;
    std::vector<std::uint8_t> wire, again;
    PreparedScene decoded;
    const auto round_trip = [&](unsigned flags) {
        check(encode_scene(frame, 1, wire, error));
        check(wire[4] == 1 && wire[captureByte] == 3 && wire[captureByte + 1] == flags);
        check(decode_scene(wire.data(), wire.size(), 1, decoded, error));
        const auto& copy = decoded.layers[0];
        check(copy.shaderCapture == layer.shaderCapture && copy.asset == layer.asset &&
              copy.copyBackground == layer.copyBackground && copy.visible == layer.visible &&
              copy.captureWhenHidden == layer.captureWhenHidden &&
              copy.captureEffectOutput == layer.captureEffectOutput &&
              copy.effects.size() == layer.effects.size());
        check(encode_scene(decoded, 1, again, error) && again == wire);
    };
    layer.effects.assign(3, opacity);
    round_trip(0x40);
    const auto reject_encode = [&](const PreparedScene& bad) {
        again = wire;
        check(!encode_scene(bad, 1, again, error) && !error.empty() && again == wire);
    };
    auto bad = frame; bad.layers[0].shaderCapture = -1; reject_encode(bad);
    bad = frame; bad.layers[0].copyBackground = false; reject_encode(bad);
    bad = frame; bad.layers[0].asset = -1; reject_encode(bad);
    bad = frame; bad.layers[0].effects.pop_back(); reject_encode(bad);

    const auto reject_wire = [&](const std::vector<std::uint8_t>& bytes) {
        check(!decode_scene(bytes.data(), bytes.size(), 1, decoded, error) && !error.empty());
        check(encode_scene(decoded, 1, again, error) && again == wire);
    };
    auto bytes = wire; bytes[captureByte] = 0; reject_wire(bytes);
    bytes = wire; bytes[82] &= ~128; reject_wire(bytes);

    layer.visible = false;
    layer.captureWhenHidden = true;
    layer.effects.pop_back();
    round_trip(0xc0);
    bad = frame; bad.layers[0].effects.pop_back(); reject_encode(bad);

    layer.captureEffectOutput = false;
    layer.effects.clear();
    layer.copyBackground = false;
    layer.asset = -1;
    round_trip(0x80);
    layer.visible = true;
    layer.asset = 0;
    layer.copyBackground = true;
    layer.captureWhenHidden = false;
    round_trip(0);
}

static void solid_codec() {
    PreparedScene frame;
    frame.outputWidth = 320; frame.outputHeight = 180;
    frame.authoredWidth = 320; frame.authoredHeight = 180;
    Layer layer; layer.asset = solidSourceAsset; layer.width = 64; layer.height = 32;
    layer.color = {0.25, 0.5, 0.75};
    frame.layers.push_back(layer); frame.geometry.emplace_back();
    std::string error;
    std::vector<std::uint8_t> wire, again;
    PreparedScene decoded;
    check(encode_scene(frame, 0, wire, error));
    check(wire.size() == 184 && wire[80] == 254 && wire[81] == 255 && wire[4] == 1);
    check(!liveshell_prepared_baseline::decode_scene(wire.data(), wire.size(), 0, decoded, error));
    check(decode_scene(wire.data(), wire.size(), 0, decoded, error));
    check(validSolidLayer(decoded.layers[0]) && decoded.layers[0].color == layer.color);
    check(encode_scene(decoded, 0, again, error) && again == wire);

    auto bad = frame;
    bad.layers[0].width = 64.5;
    check(!encode_scene(bad, 0, again, error) && again == wire);
    bad = frame;
    bad.layers[0].copyBackground = true;
    check(!encode_scene(bad, 0, again, error) && again == wire);
    auto bytes = wire;
    bytes[82] = 128;
    check(!decode_scene(bytes.data(), bytes.size(), 0, decoded, error));
    check(encode_scene(decoded, 0, again, error) && again == wire);

    Effect opacity;
    opacity.type = "opacity";
    frame.layers[0].effects.push_back(opacity);
    check(encode_scene(frame, 0, wire, error));
    check(decode_scene(wire.data(), wire.size(), 0, decoded, error));
    protocol_detail::write(wire.data() + 186, 65534, 2);
    check(!decode_scene(wire.data(), wire.size(), 0, decoded, error));
}

static void sprite_run_codec() {
    PreparedScene frame;
    frame.outputWidth = 640; frame.outputHeight = 360;
    frame.authoredWidth = 320; frame.authoredHeight = 180;
    Layer sprite;
    sprite.asset = 0;
    sprite.particleSprite = true;
    sprite.blend = "lighter";
    sprite.width = 18.25; sprite.height = 12.5;
    sprite.scaleX = -.75; sprite.scaleY = 1.25;
    sprite.angle = -0.0;
    const auto append = [&](const Layer& layer) {
        frame.layers.push_back(layer);
        frame.geometry.emplace_back();
    };
    sprite.atlasBorder = true;
    sprite.nextFrameAsset = 1;
    sprite.nextFrameWeight = .375;
    sprite.particleOverbright = 1.25;
    for (unsigned i = 0; i < 3; ++i) {
        sprite.x = i ? i + .25 : -0.0;
        sprite.y = 12.0 - i;
        sprite.alpha = .25 + i * .125;
        sprite.color = {.125 + i * .0625, .5, .75 - i * .125};
        append(sprite);
    }
    auto separator = sprite;
    separator.particleSprite = false;
    separator.asset = 1;
    separator.atlasBorder = false;
    separator.nextFrameAsset = -1;
    separator.nextFrameWeight = 0;
    separator.particleOverbright = 1;
    append(separator);
    sprite.atlasBorder = false;
    sprite.nextFrameAsset = sprite.asset;
    sprite.particleSheet = ParticleSheetSample{{.125, -0.0}, {.25, .5}, {.25, .25}, true};
    for (unsigned i = 0; i < 3; ++i) {
        sprite.x = 30.0 - i;
        sprite.angle = 15.25 + i;
        sprite.color = {.875 - i * .125, .25, .125};
        sprite.particleQuadBasis = ParticleQuadBasis{{12.5 + i, -0.0}, {.25, 7.5 - i}};
        append(sprite);
    }

    constexpr std::size_t headerBytes = 80;
    constexpr std::size_t legacyLayerBytes = 104;
    constexpr std::size_t legacyAffineBytes = 32;
    constexpr std::size_t legacyMixBytes = 10;
    constexpr std::size_t legacyOverbrightBytes = 8;
    constexpr std::size_t legacySheetBytes = 49;
    constexpr std::size_t versionOffset = 4;
    constexpr std::size_t flagOffset = 6;
    constexpr std::uint8_t spriteRunFlag = 8;
    constexpr std::uint16_t spriteRunTag = 0xfffd;
    constexpr std::size_t assets = 2;
    std::string error;
    std::vector<std::uint8_t> legacy, compact, again;
    check(encode_scene(frame, assets, legacy, error));
    check(encode_scene(frame, assets, again, error, false) && again == legacy);
    check(legacy.size() == headerBytes + 7 * legacyLayerBytes + 3 * legacyAffineBytes +
          6 * (legacyMixBytes + legacyOverbrightBytes) + 3 * legacySheetBytes);
    check(protocol_detail::read(legacy.data() + versionOffset, 2) == 1 &&
          protocol_detail::read(legacy.data() + flagOffset, 2) == 0 &&
          protocol_detail::read(legacy.data() + headerBytes, 2) == 0);
    check(encode_scene(frame, assets, compact, error, true));
    check(compact.size() < legacy.size() && protocol_detail::read(compact.data() + flagOffset, 2) == spriteRunFlag);
    check(protocol_detail::read(compact.data() + headerBytes, 2) == spriteRunTag);
    check(protocol_detail::read(compact.data() + headerBytes + 2, 2) == 3);
    PreparedScene decoded;
    check(decode_scene(compact.data(), compact.size(), assets, decoded, error));
    check(decoded.layers.size() == frame.layers.size() && decoded.geometry.size() == frame.geometry.size());
    check(decoded.layers[0].x == 0 && std::signbit(decoded.layers[0].x));
    check(decoded.layers[0].angle == 0 && std::signbit(decoded.layers[0].angle));
    const auto& basis = decoded.layers[4].particleQuadBasis;
    check(basis && basis->right[1] == 0 && std::signbit(basis->right[1]));
    // The legacy encoding compares every draw field in order, including signed zero.
    check(encode_scene(decoded, assets, again, error) && again == legacy);
    check(encode_scene(decoded, assets, again, error, true) && again == compact);

    const auto reject = [&](const std::uint8_t* data, std::size_t size) {
        check(!decode_scene(data, size, assets, decoded, error) && !error.empty());
        check(encode_scene(decoded, assets, again, error) && again == legacy);
    };
    auto malformed = compact;
    malformed[flagOffset] &= ~spriteRunFlag;
    reject(malformed.data(), malformed.size());
    malformed = legacy;
    malformed[flagOffset] |= spriteRunFlag;
    reject(malformed.data(), malformed.size());
    malformed = compact;
    malformed[headerBytes + 7] |= 0x80;
    reject(malformed.data(), malformed.size());
    for (const unsigned count : {0u, 1u, 8u, 65535u}) {
        malformed = compact;
        protocol_detail::write(malformed.data() + headerBytes + 2, count, 2);
        reject(malformed.data(), malformed.size());
    }
    for (std::size_t size = headerBytes; size < compact.size(); ++size)
        reject(compact.data(), size);

    auto refractive = frame;
    auto& affineSprite = refractive.layers[4];
    affineSprite.particleSheet.reset();
    affineSprite.nextFrameAsset = -1;
    affineSprite.nextFrameWeight = 0;
    affineSprite.particleRefraction = liveshell_particle2d::Refraction{1, .25};
    affineSprite.particleCaptureStart = true;
    check(encode_scene(refractive, assets, compact, error, true));
    check(decode_scene(compact.data(), compact.size(), assets, decoded, error));
    const auto& roundTrip = decoded.layers[4];
    check(roundTrip.particleQuadBasis && roundTrip.particleQuadBasis->up == affineSprite.particleQuadBasis->up &&
          roundTrip.particleRefraction && roundTrip.particleRefraction->normalAsset == 1 &&
          roundTrip.particleRefraction->amount == .25 && roundTrip.particleCaptureStart);
}

int main() {
    std::string error;
    auto frame = example(); std::vector<std::uint8_t> wire;
    check(encode_scene(frame, 4, wire, error)); check(error.empty());
    check(wire.size() == 80 + 2 * 104 + 5 * 400 + 3 * 32 + 6 * 4);
    PreparedScene decoded;
    check(decode_scene(wire.data(), wire.size(), 4, decoded, error));
    check(decoded.layers.size() == 2 && decoded.geometry[1].indices == frame.geometry[1].indices);
    check(decoded.layers[1].puppet == 0 && decoded.layers[0].node == -1 && decoded.layers[0].frames.empty());
    check(decoded.layers[0].effects[0].mask == 2 && decoded.layers[0].effects[0].maskFrames.empty());
    check(decoded.layers[0].effects[1].water.directionVector[0] != 0);
    check(decoded.layers[0].effects[4].shake.direction == 2 && decoded.layers[0].effects[4].shake.noise);
    std::vector<std::uint8_t> again;
    check(encode_scene(decoded, 4, again, error)); check(again == wire);
    auto rejected = [&](const std::uint8_t* p, std::size_t n, std::size_t assets = 4) {
        auto previous = decoded;
        check(!decode_scene(p, n, assets, decoded, error)); check(!error.empty());
        std::vector<std::uint8_t> current, old;
        check(encode_scene(decoded, 4, current, error)); check(encode_scene(previous, 4, old, error));
        check(current == old);
    };
    for (std::size_t n = 0; n < wire.size(); ++n) rejected(wire.data(), n);
    rejected(nullptr, wire.size()); rejected(wire.data(), max_body_bytes + 1); rejected(wire.data(), wire.size(), 3);
    auto bad = wire; bad.push_back(0); rejected(bad.data(), bad.size());
    // Corrupt schema, count, reserved, booleans, tags, vertices and IEEE values.
    for (const std::size_t at : {0u, 4u, 6u, 12u, 14u, 72u, 76u, 82u, 83u, 84u, 85u, 86u, 88u, 92u, 184u, 185u}) {
        bad = wire; bad[at] = 255; rejected(bad.data(), bad.size());
    }
    bad = wire; protocol_detail::write(bad.data() + 96, UINT64_C(0x7ff8000000000000), 8); rejected(bad.data(), bad.size());
    bad = wire; protocol_detail::write(bad.data() + bad.size() - 4, 3, 4); rejected(bad.data(), bad.size());
    auto colorBlends = frame;
    for(int mode=1;mode<=liveshell_color_blend::max_mode;++mode){
        colorBlends.layers[0].colorBlendMode = mode;
        check(encode_scene(colorBlends,4,again,error));
        check(decode_scene(again.data(),again.size(),4,decoded,error));
        check(decoded.layers[0].colorBlendMode==mode&&decoded.layers[0].blend=="source-over");
    }
    auto encode_rejected = [&](const PreparedScene& input, std::size_t assets = 4) {
        auto saved = wire; check(!encode_scene(input, assets, wire, error)); check(wire == saved && !error.empty());
    };
    auto invalid = frame; invalid.layers[0].effects[0].alpha = std::numeric_limits<double>::infinity(); encode_rejected(invalid);
    invalid = frame; invalid.layers[0].colorBlendMode = 33; encode_rejected(invalid);
    invalid = frame; invalid.layers[1].colorBlendMode = 1; encode_rejected(invalid);
    invalid = frame; invalid.geometry[1].indices.back() = 3; encode_rejected(invalid);
    invalid = frame; invalid.layers[0].effects.resize(17); encode_rejected(invalid);
    invalid = frame; invalid.layers[0].effects[0].mask = 4; encode_rejected(invalid);
    invalid = frame; invalid.layers[0].effects[4].shake.direction = 3; encode_rejected(invalid);
    invalid = frame; invalid.layers[0].effects[2].flow = 1; encode_rejected(invalid);
    invalid = frame; invalid.geometry.pop_back(); encode_rejected(invalid);
    invalid = frame; invalid.layers[1].puppet = -1; encode_rejected(invalid);
    invalid = frame; invalid.layers.resize(maxOrdinaryLayers + 1); invalid.geometry.resize(maxOrdinaryLayers + 1); encode_rejected(invalid);
    encode_rejected(frame, 1025);
    // Bounded arbitrary input must either reject or produce a canonical, valid value.
    std::mt19937 random(37);
    for (unsigned i = 0; i < 5000; ++i) {
        bad = wire;
        for (unsigned j = 0, count = 1 + random() % 8; j < count; ++j) bad[random() % bad.size()] = std::uint8_t(random());
        PreparedScene candidate;
        if (decode_scene(bad.data(), bad.size(), 4, candidate, error)) {
            check(encode_scene(candidate, 4, again, error)); check(again == bad);
        } else check(!error.empty());
    }
    Header q{UINT32_MAX, UINT64_MAX, 1920, 1080, 1024, 0, std::uint32_t(wire.size()), UINT64_C(1000000000000000)};
    std::uint8_t header[header_bytes]{}; Header parsed;
    check(encode_request(q, header, sizeof(header))); check(decode_request(header, sizeof(header), parsed));
    check(parsed.source == UINT64_MAX && parsed.active_us == q.active_us);
    Header response = q; response.assets = 0; response.bytes = max_frame_bytes;
    check(encode_response(response, header, sizeof(header))); check(decode_response(header, sizeof(header), parsed));
    check(response_matches(response, q));
    for (std::size_t i = 44; i < sizeof(header); ++i) {
        header[i] = 1; check(!decode_response(header, sizeof(header), parsed)); header[i] = 0;
    }
    response.source--; check(!response_matches(response, q)); response = q; response.assets = 0; response.bytes = max_frame_bytes;
    response.active_us--; check(!response_matches(response, q));
    response = q; response.assets = 0; response.status = 2; response.bytes = 0;
    check(response_matches(response, q)); response.bytes = 4; check(!valid_response(response));
    check(!decode_request(header, sizeof(header), parsed));
    for (std::size_t n = 0; n < header_bytes; ++n) check(!decode_response(header, n, parsed));
    liveshell_frame::Request legacy{1, 1920, 1080, 0}; std::uint8_t old[32]{};
    check(liveshell_frame::encode_request(legacy, old, 32)); check(!decode_request(old, 32, parsed));
    liveshell_frame::Request oldParsed{}; check(!liveshell_frame::decode_request(header, sizeof(header), oldParsed));
    web_body_codec();
    web_settings_codec();
    fixed_blur_codec();
    foliage_codec();
    waterwaves_perspective_amount_codec();
    waterflow_codec();
    waterripple_codec();
    tint_codec();
    god_rays_codec();
    quarter_blur_codec();
    shader_codec("sourceshader", 18, liveshell_source_shader::maxPrograms);
    shader_codec("shadergraph", 19, liveshell_source_shader::maxGraphs);
    history_shader_codec();
    shader_pointer_codec();
    audio_spectrum_codec();
    artwork_codec();
    composition_codec();
    viewport_capture_codec();
    processed_background_capture_codec();
    solid_codec();
    raster_text_codec();
    sprite_run_codec();
    std::cout << "prepared_scene_checks=" << checks << " PASS\n";
}
