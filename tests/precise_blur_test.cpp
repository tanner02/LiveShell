#include "../src/liveshell_precise_blur.hpp"
#include "../src/liveshell_blur3.hpp"
#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <vector>
using Byte=std::uint8_t;
using K=liveshell_precise_blur::Kernel;
using A=liveshell_precise_blur::Axis;
std::size_t checks=0,comparisons=0,cases=0;
void check(bool b) { ++checks; if(!b) { std::fprintf(stderr,"check failed %zu case %zu\n",checks,cases); std::abort(); } }
// Independent coordinate oracle enumerates integer source neighbors for each tap.
// No calls to implementation detail or shared tables. Keep per-tap operation
// order explicit: regrouping double sums changes exact half-byte boundaries.
std::vector<double> oracle(const std::vector<double>& src,int w,int h,K k,bool horizontal,double scale,int mutant=0,bool quant=true) {
    std::vector<double> offsets,weights;
    if(k==K::Three) { offsets={1,0,-1}; weights={.25,.5,.25}; }
    else if(k==K::Seven) { offsets={2.3515644035337887,.469433779698372,-1.4091998770852121,-3}; weights={.2028175528299753,.4044856614512112,.3213933537319605,.0713034319868530}; }
    else { offsets={0,1.4091998770852122,-1.4091998770852122,3.2979348079914822,-3.2979348079914822,5.2062900776825969,-5.2062900776825969}; weights={.1976406528809576,.2959855056006557,.2959855056006557,.0935333619980593,.0935333619980593,.0116608059608062,.0116608059608062}; }
    std::vector<double> out(src.size());
    const int length=horizontal?w:h;
    for(int y=0;y<h;++y) for(int x=0;x<w;++x) for(int c=0;c<4;++c) {
        double sum=0;
        for(std::size_t t=0;t<offsets.size();++t) {
            double q=(horizontal?x:y)+offsets[t]*scale;
            if(mutant!=2) q=std::max(0.,std::min(static_cast<double>(length-1),q));
            int base=static_cast<int>(std::floor(q)); double f=q-base;
            if(mutant==1) { base=static_cast<int>(std::floor(q+.5)); f=0; }
            double sample=0;
            for(int neighbor=0;neighbor<2;++neighbor) {
                int index=base+neighbor;
                if(mutant==2) index=(index%length+length)%length;
                else index=std::max(0,std::min(length-1,index));
                sample+=src[static_cast<std::size_t>(((horizontal?y:index)*w+(horizontal?index:x))*4+c)]*(neighbor?f:1-f);
            }
            sum+=sample*weights[t];
        }
        out[static_cast<std::size_t>((y*w+x)*4+c)]=quant?std::max(0.,std::min(255.,std::floor(sum+.5))):sum;
    }
    return out;
}
bool same(const std::vector<double>& a,const std::vector<double>& b) { return a==b; }
void equal(const Byte* a,const std::vector<double>& b) { for(std::size_t i=0;i<b.size();++i) { ++comparisons; if(a[i]!=b[i]) { std::fprintf(stderr,"pixel mismatch %zu got %u expected %.17g case %zu\n",i,a[i],b[i],cases); check(false); } } ++checks; }
std::vector<double> with_source_alpha(std::vector<double> blurred,const std::vector<double>& source) {
    for(std::size_t i=3;i<source.size();i+=4) blurred[i]=source[i];
    return blurred;
}
int main() {
    const std::array<double,8> scales={.01,.25,.5,1.,1.27,1.41,1.55,2.};
    const std::array<K,3> kernels={K::Three,K::Seven,K::Thirteen};
    std::array<bool,7> killed{};
    std::uint32_t rng=0x64eabc01;
    for(auto shape: {std::array<int,2>{1,1},{1,9},{11,1},{3,5},{8,3},{17,9},{31,23}})
    for(K k:kernels) for(double sx:scales) for(int pattern=0;pattern<7;++pattern) {
        ++cases; const int w=shape[0],h=shape[1]; const std::size_t n=static_cast<std::size_t>(w*h*4);
        std::vector<Byte> guarded(n+32,173),temp(n+32,173),out(n+32,173);
        for(std::size_t i=0;i<n;++i) {
            rng=rng*1664525u+1013904223u;
            Byte value=static_cast<Byte>(rng>>24);
            if(pattern==0) value=91;
            if(pattern==1) value=static_cast<Byte>((i*29+i/4*3)%256);
            if(pattern==2) value=i/4==n/8?255:0;
            if(pattern==3) value=i<4?255:0;
            if(pattern==4) value=static_cast<Byte>(i%4==3?0:rng>>24);
            if(pattern==5) value=static_cast<Byte>(i%5);
            guarded[i+16]=value;
        }
        const auto input=guarded; const Byte* src=guarded.data()+16;
        const std::vector<double> source(src,src+n);
        if(cases==385) {
            double regrouped=0; std::array<double,11> expanded{};
            for(double offset:{1.,0.,-1.}) {
                const double q=5+offset*sx, fraction=q-std::floor(q),weight=offset==0?.5:.25;
                const auto lower=static_cast<std::size_t>(std::floor(q));
                expanded[lower]+=weight*(1-fraction); expanded[lower+1]+=weight*fraction;
            }
            for(std::size_t i=0;i<11;++i) regrouped+=expanded[i]*source[i*4+3];
            const auto ordered=oracle(source,w,h,k,true,sx);
            check(ordered[23]==140 && std::floor(regrouped+.5)==139);
            std::printf("rounding_witness case=385 pixel=5 channel=3 scale=%.17g ordered=140 regrouped=139 regrouped_sum=%.17g channel_source=",sx,regrouped);
            for(std::size_t i=0;i<11;++i) std::printf("%s%.0f",i?",":"",source[i*4+3]);
            std::printf("\n");
        }
        const double sy=scales[(static_cast<std::size_t>(pattern)+3)%scales.size()];
        const char* error="pending";
        for(A axis:{A::Horizontal,A::Vertical}) {
            check(liveshell_precise_blur::pass(src,n,out.data()+16,n,w,h,axis,k,sx,error)); check(error==nullptr);
            const auto expected=oracle(source,w,h,k,axis==A::Horizontal,sx);
            equal(out.data()+16,expected);
            check(liveshell_precise_blur::pass(src,n,out.data()+16,n,w,h,axis,k,sx,error,true)); check(error==nullptr);
            equal(out.data()+16,with_source_alpha(expected,source));
        }
        const auto horizontal=oracle(source,w,h,k,true,sx);
        const auto final=oracle(horizontal,w,h,k,false,sy);
        check(liveshell_precise_blur::two_pass(src,n,temp.data()+16,n,out.data()+16,n,w,h,k,sx,sy,error));
        equal(temp.data()+16,horizontal); equal(out.data()+16,final);
        check(liveshell_precise_blur::two_pass(src,n,temp.data()+16,n,out.data()+16,n,w,h,k,sx,sy,error,true)); check(error==nullptr);
        equal(temp.data()+16,with_source_alpha(horizontal,source)); equal(out.data()+16,with_source_alpha(final,source));
        check(guarded==input);
        for(std::size_t i=0;i<16;++i) check(temp[i]==173 && temp[n+16+i]==173 && out[i]==173 && out[n+16+i]==173);
        check(liveshell_precise_blur::two_pass(guarded.data()+16,n,temp.data()+16,n,guarded.data()+16,n,w,h,k,sx,sy,error)); equal(guarded.data()+16,final);
        for(std::size_t i=0;i<16;++i) check(guarded[i]==173 && guarded[n+16+i]==173);
        if(k==K::Three && sx==1.) {
            // src now holds final after alias test; compare identical inputs.
            for(A axis:{A::Horizontal,A::Vertical}) {
                check(liveshell_blur3::pass(src,n,out.data()+16,n,w,h,axis==A::Horizontal?liveshell_blur3::Axis::Horizontal:liveshell_blur3::Axis::Vertical,error));
                check(liveshell_precise_blur::pass(src,n,temp.data()+16,n,w,h,axis,k,1.,error));
                check(std::equal(out.begin()+16,out.begin()+16+static_cast<std::ptrdiff_t>(n),temp.begin()+16));
            }
            std::vector<Byte> oldtemp(n),oldout(n);
            check(liveshell_blur3::two_pass(src,n,oldtemp.data(),n,oldout.data(),n,w,h,error));
            check(liveshell_precise_blur::two_pass(src,n,temp.data()+16,n,out.data()+16,n,w,h,k,1.,1.,error));
            check(std::equal(oldtemp.begin(),oldtemp.end(),temp.begin()+16));
            check(std::equal(oldout.begin(),oldout.end(),out.begin()+16));
        }
        const K wrong=k==K::Three?K::Seven:K::Three;
        killed[0]=killed[0] || !same(final,oracle(oracle(source,w,h,wrong,true,sx),w,h,wrong,false,sy));
        killed[1]=killed[1] || !same(final,oracle(oracle(source,w,h,k,true,sx,1),w,h,k,false,sy,1));
        killed[2]=killed[2] || !same(final,oracle(oracle(source,w,h,k,true,sx,2),w,h,k,false,sy,2));
        killed[3]=killed[3] || !same(final,oracle(source,w,h,k,false,sy));
        killed[4]=killed[4] || !same(final,oracle(oracle(source,w,h,k,false,sy),w,h,k,true,sx));
        killed[5]=killed[5] || !same(final,oracle(oracle(source,w,h,k,true,sx,0,false),w,h,k,false,sy));
        killed[6]=killed[6] || !same(final,oracle(oracle(source,w,h,k,true,1.),w,h,k,false,1.));
    }
    for(bool b:killed) check(b);
    // Validation operates on actual guarded storage except deliberately overflowing
    // integer-address ranges, which must never be dereferenced.
    std::vector<Byte> storage(128,71); const auto before=storage; const char* error=nullptr;
    auto reject=[&](const Byte* s,std::size_t sn,Byte* t,std::size_t tn,Byte* o,std::size_t on,int w,int h,K k,double x,double y) {
        check(!liveshell_precise_blur::two_pass(s,sn,t,tn,o,on,w,h,k,x,y,error)); check(error!=nullptr); check(storage==before);
    };
    Byte* p=storage.data();
    for(int dim:{-1,0,2049,std::numeric_limits<int>::max()}) { reject(p,16,p+32,16,p+64,16,dim,2,K::Three,1,1); reject(p,16,p+32,16,p+64,16,2,dim,K::Three,1,1); }
    for(double s:{0.,.009,2.001,-1.,std::numeric_limits<double>::infinity(),-std::numeric_limits<double>::infinity(),std::numeric_limits<double>::quiet_NaN()}) { reject(p,16,p+32,16,p+64,16,2,2,K::Three,s,1); reject(p,16,p+32,16,p+64,16,2,2,K::Three,1,s); }
    reject(p,16,p+32,16,p+64,16,2,2,static_cast<K>(4),1,1);
    reject(nullptr,16,p+32,16,p+64,16,2,2,K::Three,1,1);
    reject(p,16,nullptr,16,p+64,16,2,2,K::Three,1,1);
    reject(p,16,p+32,16,nullptr,16,2,2,K::Three,1,1);
    for(std::size_t n:{std::size_t(0),std::size_t(15),std::size_t(17),std::numeric_limits<std::size_t>::max()}) { reject(p,n,p+32,16,p+64,16,2,2,K::Three,1,1); reject(p,16,p+32,n,p+64,16,2,2,K::Three,1,1); reject(p,16,p+32,16,p+64,n,2,2,K::Three,1,1); }
    for(int offset:{0,1,15}) { reject(p,16,p+offset,16,p+64,16,2,2,K::Three,1,1); reject(p,16,p+32,16,p+32+offset,16,2,2,K::Three,1,1); }
    reject(p,16,p+32,16,p+1,16,2,2,K::Three,1,1);
    const auto bad=reinterpret_cast<Byte*>(std::numeric_limits<std::uintptr_t>::max()-7);
    reject(bad,16,p+32,16,p+64,16,2,2,K::Three,1,1); reject(p,16,bad,16,p+64,16,2,2,K::Three,1,1); reject(p,16,p+32,16,bad,16,2,2,K::Three,1,1);
    for(A a:{A::Horizontal,A::Vertical,static_cast<A>(99)}) for(int offset:{0,1,15}) { check(!liveshell_precise_blur::pass(p,16,p+offset,16,2,2,a,K::Three,1,error)); check(storage==before); }
    check(!liveshell_precise_blur::pass(p,16,p+32,16,2,2,static_cast<A>(99),K::Three,1,error)); check(storage==before);
    for(double s:{.009,2.001,std::numeric_limits<double>::quiet_NaN()}) { check(!liveshell_precise_blur::pass(p,16,p+32,16,2,2,A::Horizontal,K::Three,s,error)); check(storage==before); }
    for(int offset:{1,15}) { reject(p+offset,16,p+32,16,p,16,2,2,K::Three,1,1); check(!liveshell_precise_blur::pass(p+offset,16,p,16,2,2,A::Horizontal,K::Three,1,error)); check(storage==before); }
    check(!liveshell_precise_blur::pass(bad,16,p+32,16,2,2,A::Horizontal,K::Three,1,error)); check(storage==before);
    check(!liveshell_precise_blur::pass(p,16,bad,16,2,2,A::Horizontal,K::Three,1,error)); check(storage==before);
    // Known half-up and hidden-RGB value: [0,0,2] -> center rounds .5 to 1.
    Byte rounding[12]={0,0,0,0,0,0,0,0,2,2,2,0},rounded[12]{};
    check(liveshell_precise_blur::pass(rounding,12,rounded,12,3,1,A::Horizontal,K::Three,1,error)); check(rounded[4]==1 && rounded[7]==0);
    // Hand-computed 3x3 impulse: H center row [64,128,64], then
    // V produces [16,32,16;32,64,32;16,32,16] in every channel.
    std::vector<Byte> impulse(36,0),it(36),io(36); for(int c=0;c<4;++c) impulse[16+static_cast<std::size_t>(c)]=255;
    check(liveshell_precise_blur::two_pass(impulse.data(),36,it.data(),36,io.data(),36,3,3,K::Three,1,1,error));
    const std::array<int,9> expected={16,32,16,32,64,32,16,32,16};
    for(int pixel=0;pixel<9;++pixel) for(int c=0;c<4;++c) check(io[static_cast<std::size_t>(pixel*4+c)]==expected[static_cast<std::size_t>(pixel)]);
    // Accepted maximum extent, checked including first/last byte and sentinels.
    const std::size_t maximum=2048u*2048u*4u;
    std::vector<Byte> large(maximum+2,79),largeOut(maximum+2,173);
    check(liveshell_precise_blur::pass(large.data()+1,maximum,largeOut.data()+1,maximum,2048,2048,A::Vertical,K::Thirteen,2.,error));
    for(std::size_t i=1;i<=maximum;++i) { ++comparisons; check(largeOut[i]==79 && large[i]==79); }
    check(largeOut.front()==173 && largeOut.back()==173 && large.front()==79 && large.back()==79);
    std::printf("PASS cases=%zu checks=%zu channel_comparisons=%zu mutant_kills=7/7\n",cases,checks,comparisons);
}
