#pragma once
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>

namespace liveshell_precise_blur {
enum class Kernel : unsigned { Three=3, Seven=7, Thirteen=13 };
enum class Axis : unsigned { Horizontal, Vertical };
namespace detail {
inline bool fail(const char*& error, const char* message) noexcept { error=message; return false; }
struct Range { std::uintptr_t begin, end; };
inline bool range(const void* p, std::size_t n, Range& r, const char*& error) noexcept {
    if (!p) return fail(error,"Null blur buffer");
    const auto a=reinterpret_cast<std::uintptr_t>(p);
    if (n>std::numeric_limits<std::uintptr_t>::max()-a) return fail(error,"Blur address overflow");
    r={a,a+n}; return true;
}
inline bool overlap(Range a, Range b) noexcept { return a.begin<b.end && b.begin<a.end; }
inline bool parameters(int w,int h,Kernel k,double s,std::size_t& bytes,const char*& error) noexcept {
    if(w<1 || h<1 || w>2048 || h>2048) return fail(error,"Invalid blur extent");
    if(k!=Kernel::Three && k!=Kernel::Seven && k!=Kernel::Thirteen) return fail(error,"Invalid blur kernel");
    if(!std::isfinite(s) || s<.01 || s>2.) return fail(error,"Invalid blur scale");
    const auto width=static_cast<std::size_t>(w),height=static_cast<std::size_t>(h);
    if(width>std::numeric_limits<std::size_t>::max()/height/4) return fail(error,"Blur byte count overflow");
    bytes=width*height*4; return true;
}
struct Tap { double offset,weight; };
inline constexpr Tap three[]={{1,.25},{0,.5},{-1,.25}};
inline constexpr Tap seven[]={{2.3515644035337887,.2028175528299753},{.469433779698372,.4044856614512112},{-1.4091998770852121,.3213933537319605},{-3,.0713034319868530}};
inline constexpr Tap thirteen[]={{0,.1976406528809576},{1.4091998770852122,.2959855056006557},{-1.4091998770852122,.2959855056006557},{3.2979348079914822,.0935333619980593},{-3.2979348079914822,.0935333619980593},{5.2062900776825969,.0116608059608062},{-5.2062900776825969,.0116608059608062}};
inline void apply(const std::uint8_t* src,std::uint8_t* dst,int w,int h,Axis axis,Kernel kernel,double scale,bool preserveAlpha) noexcept {
    const Tap* taps=kernel==Kernel::Three?three:kernel==Kernel::Seven?seven:thirteen;
    const int count=kernel==Kernel::Three?3:kernel==Kernel::Seven?4:7;
    const bool horizontal=axis==Axis::Horizontal;
    const int extent=horizontal?w:h;
    const int channels=preserveAlpha?3:4;
    for(int y=0;y<h;++y) for(int x=0;x<w;++x) {
        const auto at=(static_cast<std::size_t>(y)*w+x)*4;
        if(preserveAlpha)dst[at+3]=src[at+3];
        for(int c=0;c<channels;++c) {
            double sum=0;
            for(int t=0;t<count;++t) {
                double coordinate=(horizontal?x:y)+taps[t].offset*scale;
                if(coordinate<0) coordinate=0;
                if(coordinate>extent-1) coordinate=extent-1;
                const int lo=static_cast<int>(std::floor(coordinate)),hi=lo+1<extent?lo+1:lo;
                const double fraction=coordinate-lo;
                const auto a=(static_cast<std::size_t>(horizontal?y:lo)*static_cast<std::size_t>(w)+static_cast<std::size_t>(horizontal?lo:x))*4+static_cast<std::size_t>(c);
                const auto b=(static_cast<std::size_t>(horizontal?y:hi)*static_cast<std::size_t>(w)+static_cast<std::size_t>(horizontal?hi:x))*4+static_cast<std::size_t>(c);
                sum+=(src[a]*(1-fraction)+src[b]*fraction)*taps[t].weight;
            }
            double rounded=std::floor(sum+.5);
            if(rounded<0) rounded=0;
            if(rounded>255) rounded=255;
            dst[at+c]=static_cast<std::uint8_t>(rounded);
        }
    }
}
}
// Caller owns exact readable/writable byte ranges in a flat uintptr_t process.
// Error storage is independent of buffers; static borrowed literal or nullptr.
// Straight RGBA bytes, including hidden RGB. No allocations or engine parity claim.
inline bool pass(const std::uint8_t* src,std::size_t srcBytes,std::uint8_t* dst,std::size_t dstBytes,int w,int h,Axis axis,Kernel kernel,double scale,const char*& error,bool preserveAlpha=false) noexcept {
    std::size_t bytes=0; detail::Range a{},b{};
    if(!detail::parameters(w,h,kernel,scale,bytes,error)) return false;
    if(axis!=Axis::Horizontal && axis!=Axis::Vertical) return detail::fail(error,"Invalid blur axis");
    if(srcBytes!=bytes || dstBytes!=bytes) return detail::fail(error,"Incorrect blur byte count");
    if(!detail::range(src,bytes,a,error) || !detail::range(dst,bytes,b,error)) return false;
    if(detail::overlap(a,b)) return detail::fail(error,"Blur pass buffers overlap");
    detail::apply(src,dst,w,h,axis,kernel,scale,preserveAlpha); error=nullptr; return true;
}
inline bool two_pass(const std::uint8_t* src,std::size_t srcBytes,std::uint8_t* temp,std::size_t tempBytes,std::uint8_t* out,std::size_t outBytes,int w,int h,Kernel kernel,double scaleX,double scaleY,const char*& error,bool preserveAlpha=false) noexcept {
    std::size_t bytes=0; detail::Range a{},b{},c{};
    if(!detail::parameters(w,h,kernel,scaleX,bytes,error) || !detail::parameters(w,h,kernel,scaleY,bytes,error)) return false;
    if(srcBytes!=bytes || tempBytes!=bytes || outBytes!=bytes) return detail::fail(error,"Incorrect blur byte count");
    if(!detail::range(src,bytes,a,error) || !detail::range(temp,bytes,b,error) || !detail::range(out,bytes,c,error)) return false;
    if(detail::overlap(a,b) || detail::overlap(b,c) || (a.begin!=c.begin && detail::overlap(a,c))) return detail::fail(error,"Blur chain buffers overlap");
    detail::apply(src,temp,w,h,Axis::Horizontal,kernel,scaleX,preserveAlpha);
    detail::apply(temp,out,w,h,Axis::Vertical,kernel,scaleY,preserveAlpha); error=nullptr; return true;
}
}
