// Bounded stereo analysis of a provider's interleaved PCM stream. GPL-3.0.
#pragma once
#include "liveshell_web_audio.hpp"
#include <cmath>
#include <complex>
#include <cstddef>
#include <optional>

namespace liveshell_audio_pcm {

class Analyzer {
public:
    static constexpr std::size_t windowSize=2048;

    bool push(const float* pcm,std::size_t frames,unsigned rate,unsigned channels) noexcept {
        if(!pcm||frames==0||frames>1048576||rate<8000||rate>192000||(channels!=1&&channels!=2))return false;
        const auto first=frames>windowSize?frames-windowSize:0;
        for(auto i=first*channels;i<frames*channels;++i)if(!std::isfinite(pcm[i]))return false;
        if(rate_!=rate||channels_!=channels){
            reset();
            rate_=rate;
            channels_=channels;
        }
        for(auto i=first;i<frames;++i){
            const float left=std::clamp(pcm[i*channels],-1.f,1.f);
            const float right=channels==2?std::clamp(pcm[i*channels+1],-1.f,1.f):left;
            samples_[next_]={left,right};
            next_=(next_+1)%windowSize;
        }
        filled_=std::min(windowSize,filled_+frames-first);
        pending_=true;
        return true;
    }

    void reset() noexcept {
        next_=filled_=0;
        rate_=channels_=0;
        pending_=false;
        silence_=true;
    }

    std::optional<liveshell_web_audio::Spectrum> take() noexcept {
        if(filled_==windowSize&&pending_){
            pending_=silence_=false;
            return analyze();
        }
        if(!silence_)return std::nullopt;
        silence_=false;
        return liveshell_web_audio::Spectrum{};
    }

private:
    using Complex=std::complex<float>;
    static constexpr float pi=3.14159265358979323846f;

    static const auto& window() noexcept {
        static const auto weights=[] {
            std::array<float,windowSize> result{};
            for(std::size_t i=0;i<result.size();++i)result[i]=.5f-.5f*std::cos(2*pi*float(i)/windowSize);
            return result;
        }();
        return weights;
    }

    static void transform(std::array<Complex,windowSize>& data) noexcept {
        static const auto roots=[] {
            std::array<Complex,windowSize/2> result{};
            for(std::size_t i=0;i<result.size();++i)result[i]=std::polar(1.f,-2*pi*float(i)/windowSize);
            return result;
        }();
        for(std::size_t i=1,reverse=0;i<windowSize;++i){
            auto bit=windowSize/2;
            while(reverse&bit){reverse^=bit;bit/=2;}
            reverse^=bit;
            if(i<reverse)std::swap(data[i],data[reverse]);
        }
        for(std::size_t span=2;span<=windowSize;span*=2){
            const auto half=span/2;
            for(std::size_t i=0;i<windowSize;i+=span)for(std::size_t j=0;j<half;++j){
                const auto even=data[i+j],odd=data[i+j+half]*roots[j*(windowSize/span)];
                data[i+j]=even+odd;
                data[i+j+half]=even-odd;
            }
        }
    }

    liveshell_web_audio::Spectrum analyze() const noexcept {
        Complex mean{};
        for(const auto sample:samples_)mean+=sample;
        mean/=float(windowSize);
        std::array<Complex,windowSize> bins;
        for(std::size_t i=0;i<bins.size();++i)bins[i]=(samples_[(next_+i)%windowSize]-mean)*window()[i];
        transform(bins);

        liveshell_web_audio::Spectrum result{};
        constexpr int bands=64,lastBin=int(windowSize/2)-1;
        constexpr double low=40.;
        const double high=std::min(20000.,rate_/2.);
        const double ratio=std::pow(high/low,1./bands);
        const double binsPerHz=double(windowSize)/rate_;
        double edge=low*binsPerHz;
        for(int band=0;band<bands;++band){
            const double next=edge*ratio;
            int begin=std::max(1,int(std::ceil(edge))),end=std::min(lastBin,int(std::ceil(next))-1);
            if(begin>end)begin=end=std::clamp(int(std::round(std::sqrt(edge*next))),1,lastBin);
            for(int bin=begin;bin<=end;++bin){
                // One complex transform holds two real channels. Recover their
                // positive-frequency magnitudes with the opposite bin.
                const auto upper=bins[bin],lower=std::conj(bins[windowSize-bin]);
                const float left=std::abs(upper+lower)*(2.f/windowSize);
                const float right=std::abs(upper-lower)*(2.f/windowSize);
                if(left>1e-6f)result[band]=std::max(result[band],std::min(left,1.f));
                if(right>1e-6f)result[band+bands]=std::max(result[band+bands],std::min(right,1.f));
            }
            edge=next;
        }
        return result;
    }

    std::array<Complex,windowSize> samples_{};
    std::size_t next_=0,filled_=0;
    unsigned rate_=0,channels_=0;
    bool pending_=false,silence_=false;
};

} // namespace liveshell_audio_pcm
