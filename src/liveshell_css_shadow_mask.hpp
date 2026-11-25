// Local raster for same-color CSS circular shadows. GPL-3.0.
#pragma once
#include "liveshell_canvas.hpp"

namespace liveshell_css_shadow {

inline constexpr int sizeLimit=1024, pointLimit=512, cacheLimit=4;
struct Disk { double x,y,radius; };
struct Dot { double x,y,halfWidth,halfHeight,cornerRadius,alpha; };

// Chromium's local rounded shadow mask ramps across one pixel of distance.
inline double pixelCoverage(const Disk& disk,int x,int y) {
    return std::clamp(disk.radius+.5-std::hypot(x+.5-disk.x,y+.5-disk.y),0.,1.);
}

inline double dotCoverage(const Dot& dot,int x,int y) {
    const auto [cx,cy,w,h,r,alpha]=dot;
    (void)alpha;
    if(w==r&&h==r)return pixelCoverage({cx,cy,r},x,y);
    const double dx=std::abs(x+.5-cx)-w+r,dy=std::abs(y+.5-cy)-h+r;
    const double distance=std::hypot(std::max(0.,dx),std::max(0.,dy))+std::min(0.,std::max(dx,dy))-r;
    return std::clamp(.5-distance,0.,1.);
}

inline void rasterize(liveshell_canvas::Canvas& mask,const Disk& clip,const Disk& hole,
    const std::vector<Dot>& dots) {
    // The first CSS shadow is painted on top of later shadows.
    for(auto it=dots.rbegin();it!=dots.rend();++it) {
        const auto& dot=*it;
        const auto [cx,cy,w,h,corner,opacity]=dot;
        const double extent=std::hypot(w-corner,h-corner)+corner;
        if(opacity==0||std::hypot(cx-clip.x,cy-clip.y)>=clip.radius+extent+1||
                std::hypot(cx-hole.x,cy-hole.y)+extent+1<=hole.radius)continue;
        const int x0=std::max(0,int(std::floor(cx-w)));
        const int x1=std::min(mask.width,int(std::ceil(cx+w)));
        const int y0=std::max(0,int(std::floor(cy-h)));
        const int y1=std::min(mask.height,int(std::ceil(cy+h)));
        for(int y=y0;y<y1;++y)for(int x=x0;x<x1;++x) {
            const double alpha=opacity*dotCoverage(dot,x,y)*(1-pixelCoverage(hole,x,y));
            auto& current=mask.pixels[(size_t(y)*mask.width+x)*4+3];
            current=liveshell_canvas::byte(255*alpha+current*(1-alpha));
        }
    }
    for(int y=0;y<mask.height;++y)for(int x=0;x<mask.width;++x) {
        auto& alpha=mask.pixels[(size_t(y)*mask.width+x)*4+3];
        if(alpha)alpha=liveshell_canvas::byte(alpha*pixelCoverage(clip,x,y));
    }
}

inline double sample(const liveshell_canvas::Canvas& mask,double x,double y,bool clipToSource=false) {
    if(clipToSource){
        if(x<0||y<0||x>=mask.width||y>=mask.height)return 0;
        x=std::clamp(x,.5,mask.width-.5);
        y=std::clamp(y,.5,mask.height-.5);
    }
    if(x<=-.5||y<=-.5||x>=mask.width+.5||y>=mask.height+.5)return 0;
    const double u=x-.5,v=y-.5;
    const int ix=int(std::floor(u)),iy=int(std::floor(v));
    const double tx=u-ix,ty=v-iy;
    const auto at=[&mask](int px,int py) -> double {
        if(px<0||py<0||px>=mask.width||py>=mask.height)return 0;
        return mask.pixels[(size_t(py)*mask.width+px)*4+3];
    };
    const double top=at(ix,iy)*(1-tx)+at(ix+1,iy)*tx;
    const double bottom=at(ix,iy+1)*(1-tx)+at(ix+1,iy+1)*tx;
    return (top*(1-ty)+bottom*ty)/255;
}

} // namespace liveshell_css_shadow
