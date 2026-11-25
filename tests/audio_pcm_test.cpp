#include "../src/liveshell_audio_pcm.hpp"
#include <cassert>
#include <limits>
#include <cstdio>

int main() {
    using liveshell_audio_pcm::Analyzer;
    using liveshell_web_audio::Spectrum;
    constexpr auto size=Analyzer::windowSize;
    constexpr unsigned rate=48000;
    constexpr double tau=6.283185307179586;
    std::array<float,size*2> input{};
    for(std::size_t i=0;i<size;++i){
        input[i*2]=.15f+.75f*std::sin(tau*8*i/size);
        input[i*2+1]=-.05f+.6f*std::sin(tau*250*i/size);
    }
    Analyzer split,whole;
    assert(!split.take());
    assert(split.push(input.data(),400,rate,2));
    assert(split.take()==Spectrum{}&&!split.take());
    assert(split.push(input.data()+800,size-400,rate,2));
    assert(whole.push(input.data(),size,rate,2));
    const auto spectrum=split.take();
    assert(spectrum&&spectrum==whole.take()&&!split.take());
    assert(liveshell_web_audio::valid(*spectrum));
    const auto left=std::max_element(spectrum->begin(),spectrum->begin()+64);
    const auto right=std::max_element(spectrum->begin()+64,spectrum->end());
    assert(std::abs(*left-.75f)<1e-5f&&std::abs(*right-.6f)<1e-5f);
    assert(left-spectrum->begin()<20&&right-spectrum->begin()>110);

    // A rejected chunk cannot replace an already queued, valid spectrum.
    assert(split.push(input.data(),size,rate,2));
    std::array<float,2> bad{std::numeric_limits<float>::quiet_NaN(),0.f};
    assert(!split.push(bad.data(),1,rate,2));
    assert(!split.push(input.data(),size,rate,3));
    assert(!split.push(input.data(),size,0,2));
    assert(split.take()==spectrum);

    std::array<float,size> mono{};
    for(std::size_t i=0;i<size;++i)mono[i]=input[i*2];
    assert(split.push(mono.data(),size/2,44100,1));
    assert(split.take()==Spectrum{});
    assert(split.push(mono.data()+size/2,size/2,44100,1));
    const auto mirrored=split.take();
    assert(mirrored);
    for(std::size_t i=0;i<64;++i)assert(std::abs((*mirrored)[i]-(*mirrored)[i+64])<1e-6f);
    split.reset();
    assert(split.take()==Spectrum{}&&!split.take());

    // An oversized valid block retains only its newest window. DC is removed.
    std::array<float,size*2> dc;
    dc.fill(.5f);
    assert(split.push(dc.data(),dc.size(),rate,1));
    assert(split.take()==Spectrum{});
    std::puts("PCM spectrum: stereo separation, fragmented input, format changes, stop and DC passed");
}
