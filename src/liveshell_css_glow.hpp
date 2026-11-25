// Bounded raster for static CSS outer box shadows. GPL-3.0.
#pragma once
#include "liveshell_css_shadow_mask.hpp"

namespace liveshell_css_shadow {

inline constexpr int glowLimit=4;
inline constexpr double glowBlurLimit=128;

struct Glow { Dot caster; double blur; liveshell_canvas::Color color; };

inline void boxPass(const std::vector<float>& source,std::vector<float>& result,int w,int h,
    int left,int right,bool horizontal) {
    const int length=horizontal?w:h,lines=horizontal?h:w;
    const int stride=horizontal?1:w,lineStride=horizontal?w:1;
    const double scale=1./(left+right+1);
    for(int line=0;line<lines;++line) {
        const size_t base=size_t(line)*lineStride;
        double sum=0;
        for(int i=0;i<=right&&i<length;++i)sum+=source[base+i*stride];
        for(int i=0;i<length;++i) {
            result[base+i*stride]=float(sum*scale);
            if(i-left>=0)sum-=source[base+(i-left)*stride];
            if(i+right+1<length)sum+=source[base+(i+right+1)*stride];
        }
    }
}

inline void smallBlur(std::vector<float>& pixels,std::vector<float>& work,int width,int height,double sigma) {
    const int radius=int(std::ceil(3*sigma));
    const double exponent=-.5/(sigma*sigma);
    std::array<double,7> weight{};
    weight[0]=1;
    double total=1;
    for(int i=1;i<=radius;++i){weight[i]=std::exp(i*i*exponent);total+=2*weight[i];}
    for(double& value:weight)value/=total;
    for(int y=0;y<height;++y)for(int x=0;x<width;++x) {
        double value=0;
        for(int offset=std::max(-radius,-x);offset<=std::min(radius,width-1-x);++offset)
            value+=pixels[size_t(y)*width+x+offset]*weight[std::abs(offset)];
        work[size_t(y)*width+x]=float(value);
    }
    for(int y=0;y<height;++y)for(int x=0;x<width;++x) {
        double value=0;
        for(int offset=std::max(-radius,-y);offset<=std::min(radius,height-1-y);++offset)
            value+=work[size_t(y+offset)*width+x]*weight[std::abs(offset)];
        pixels[size_t(y)*width+x]=float(value);
    }
}

inline void blurMask(std::vector<float>& pixels,std::vector<float>& work,int width,int height,double sigma) {
    if(sigma<2){smallBlur(pixels,work,width,height,sigma);return;}
    // Three centered boxes approximate the requested standard deviation.
    // For even windows, opposite half-pixel shifts balance the first two passes.
    const int window=int(std::floor(sigma*1.8799712059732504+.5));
    const int near=(window-1)/2,far=window/2;
    for(bool horizontal:{true,false}) {
        boxPass(pixels,work,width,height,near,far,horizontal);
        boxPass(work,pixels,width,height,far,near,horizontal);
        boxPass(pixels,work,width,height,far,far,horizontal);
        pixels.swap(work);
        // The intermediate mask stores byte coverage between its two axes.
        for(float& alpha:pixels)alpha=liveshell_canvas::byte(alpha*255.)/255.f;
    }
}

inline void rasterizeGlow(liveshell_canvas::Canvas& image,const Dot& cutout,const std::vector<Glow>& glows) {
    const int width=image.width,height=image.height;
    std::vector<float> pixels(size_t(width)*height),work(pixels.size());
    for(auto it=glows.rbegin();it!=glows.rend();++it) {
        const auto& [caster,blur,color]=*it;
        for(int y=0;y<height;++y)for(int x=0;x<width;++x)
            pixels[size_t(y)*width+x]=liveshell_canvas::byte(dotCoverage(caster,x,y)*255)/255.f;
        blurMask(pixels,work,width,height,blur*.5);
        image.fillCoverage(0,0,width,height,liveshell_canvas::Paint(color),[&](double x,double y){
            const int ix=int(x),iy=int(y);
            return pixels[size_t(iy)*width+ix]*(1-dotCoverage(cutout,ix,iy));
        });
    }
}

} // namespace liveshell_css_shadow
