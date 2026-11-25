#include "../src/liveshell_layers.hpp"
#include <cstdio>
#include <cstdlib>
#include <functional>
using namespace liveshell_layers;
using K=liveshell_precise_blur::Kernel;
using Byte=std::uint8_t;
std::size_t checks=0,comparisons=0,cases=0;
void check(bool value) { ++checks; if(!value){std::fprintf(stderr,"FAIL check=%zu case=%zu\n",checks,cases);std::abort();} }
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

Effect blur(int k=13,double x=1,double y=1) { Effect e;e.type="blurprecise";e.blurKernel=k;e.blurScale={x,y};return e; }
Scene sceneFor(int w,int h) { Scene s;s.width=w;s.height=h;s.clearcolor={.13,.21,.37,.43};Layer l;l.width=w;l.height=h;l.x=w*.5;l.y=h*.5;s.layers.push_back(l);return s; }
Canvas reference(const Canvas& source,const std::vector<Effect>& effects) {
 Canvas out=source;std::vector<double> bytes(source.pixels.begin(),source.pixels.end());
 for(const Effect& e:effects) {
  if(e.type=="blurprecise"||e.type=="blurprecise3") {
   const K k=e.type=="blurprecise3"?K::Three:static_cast<K>(e.blurKernel);
   bytes=oracle(oracle(bytes,source.width,source.height,k,true,e.type=="blurprecise3"?1:e.blurScale[0]),source.width,source.height,k,false,e.type=="blurprecise3"?1:e.blurScale[1]);
  } else if(e.type=="opacity"||e.type=="pulse") {
   // Preserve existing generic-effect sampling/rounding; only the new blur
   // expected bytes come from the independent coordinate oracle above.
   Canvas before=source,after=source;
   for(std::size_t i=0;i<bytes.size();++i)before.pixels[i]=static_cast<Byte>(bytes[i]);
   detail::effect(e,before.pixels.data(),after.pixels.data(),source.width,source.height,static_cast<double>(source.width)/source.height,.7);
   bytes.assign(after.pixels.begin(),after.pixels.end());
  } else check(false);
 }
 for(std::size_t i=0;i<bytes.size();++i)out.pixels[i]=static_cast<Byte>(bytes[i]);
 return out;
}
void compare(const Canvas& a,const Canvas& b) { check(a.width==b.width&&a.height==b.height);for(std::size_t i=0;i<a.pixels.size();++i){++comparisons;if(a.pixels[i]!=b.pixels[i]){std::fprintf(stderr,"pixel=%zu actual=%u reference=%u\n",i,a.pixels[i],b.pixels[i]);check(false);}} }
int main() {
 std::string error;std::uint32_t random=37;
 Effect fixed;fixed.type="blurprecise3";Effect opacity;opacity.type="opacity";opacity.alpha=.37;
 Effect pulse;pulse.type="pulse";pulse.tintlow=pulse.tinthigh={.5,1,.25};
 for(auto shape:{std::array<int,2>{1,1},{1,9},{11,1},{3,5},{17,9}})for(int kernel:{3,7,13})for(double scale:{.01,.25,.5,1.,1.27,1.41,1.55,2.})for(int pattern=0;pattern<4;++pattern) {
  Canvas asset(shape[0],shape[1]);for(std::size_t i=0;i<asset.pixels.size();++i){random=random*1664525u+1013904223u;asset.pixels[i]=static_cast<Byte>(random>>24);if(pattern==0)asset.pixels[i]=static_cast<Byte>(i%4==3?0:random>>24);if(pattern==1)asset.pixels[i]=static_cast<Byte>(i%5);if(pattern==2)asset.pixels[i]=i<4?255:0;}
  const auto immutable=asset.pixels;
  const Effect b=blur(kernel,scale,scale==2?.01:1.55);
  const std::vector<std::vector<Effect>> chains={{b},{b,b},{opacity,b},{b,opacity},{pulse,b,fixed,b,opacity},{b,pulse,b,b,fixed,b}};
  for(const auto& chain:chains) {
   ++cases;Scene scene=sceneFor(asset.width,asset.height);scene.layers[0].effects=chain;
   if(pattern==3){scene.layers[0].angle=17;scene.layers[0].scaleX=-.9;scene.layers[0].scaleY=.8;scene.layers[0].color={.8,.9,.7};scene.layers[0].alpha=.71;scene.layers[0].blend="screen";}
   Canvas actual(asset.width,asset.height),expected(asset.width,asset.height);
   PreparedScene prepared;check(prepare(prepared,scene,{&asset},actual.width,actual.height,.7,error));check(prepared.scratchBytes==asset.pixels.size());
   check(render(actual,scene,{&asset},.7,error));
   Canvas filtered=reference(asset,chain);Scene plain=scene;plain.layers[0].effects.clear();check(render(expected,plain,{&filtered},.7,error));compare(actual,expected);check(asset.pixels==immutable);
  }
 }
 // Filter before animated planar skinning and mesh composition, including
 // whole-output blend paths. Geometry is identical for independently filtered input.
 for(const char* blend:{"source-over","source-in","destination-in"}) {
  ++cases;Canvas asset(17,9);for(auto& byte:asset.pixels){random=random*1664525u+1013904223u;byte=static_cast<Byte>(random>>24);}
  const auto immutable=asset.pixels;Scene scene=sceneFor(17,9);scene.layers[0].effects={blur(13,.25,1.55),pulse,blur(7,1.41,.5),fixed};
  liveshell_puppet2d::Model model;model.bones.resize(1);
  for(auto vertex:{std::array<double,4>{-7,-3,0,1},{7,-3,1,1},{7,3,1,0},{-7,3,0,0}}){liveshell_puppet2d::WeightedVertex v;v.x=vertex[0];v.y=vertex[1];v.u=vertex[2];v.v=vertex[3];v.bones[0]=0;v.weights[0]=1;model.vertices.push_back(v);}
  model.indices={0,1,2,0,2,3};liveshell_puppet2d::Clip clip;clip.id=0;clip.frameCount=0;clip.samples={{.2,.1,.17,1,1}};model.clips={clip};check(liveshell_puppet2d::prepare(model,error));scene.puppets={model};scene.layers[0].puppet=0;scene.layers[0].puppetAnimations={{0}};scene.layers[0].angle=-9;scene.layers[0].blend=blend;
  Canvas actual(17,9),expected(17,9);check(render(actual,scene,{&asset},.7,error));Canvas filtered=reference(asset,scene.layers[0].effects);scene.layers[0].effects.clear();check(render(expected,scene,{&filtered},.7,error));compare(actual,expected);check(asset.pixels==immutable);
 }
 // New fields are forbidden on every older operation, even on hidden layers.
 Canvas small(3,5),output(3,5);for(auto& p:output.pixels)p=93;
 auto rejected=[&](Scene scene,const std::vector<const Canvas*>& assets) {
  PreparedScene retained;retained.outputWidth=765;retained.effectTime=123;retained.scratchBytes=19;retained.layers.resize(1);retained.layers[0].x=321;
  const auto unchanged=output.pixels;
  check(!prepare(retained,scene,assets,3,5,0,error));check(!error.empty());check(retained.outputWidth==765&&retained.effectTime==123&&retained.scratchBytes==19&&retained.layers.size()==1&&retained.layers[0].x==321);
  check(!render(output,scene,assets,0,error));check(output.pixels==unchanged);
 };
 for(const char* type:{"spin","pulse","opacity","waterwaves","shake","blurprecise3"})for(int option=0;option<2;++option){Scene s=sceneFor(3,5);Effect e;e.type=type;if(option==0)e.blurKernel=3;else e.blurScale={1,.5};s.layers[0].effects={e};s.layers[0].visible=false;rejected(s,{&small});}
 const std::vector<std::function<void(Effect&)>> changes={
  [](Effect&e){e.blurKernel=0;},[](Effect&e){e.blurKernel=4;},[](Effect&e){e.blurScale[0]=.009;},[](Effect&e){e.blurScale[1]=2.01;},[](Effect&e){e.blurScale[0]=std::numeric_limits<double>::infinity();},[](Effect&e){e.blurScale[1]=std::numeric_limits<double>::quiet_NaN();},
  [](Effect&e){e.speed=2;},[](Effect&e){e.phase=.1;},[](Effect&e){e.amount=.5;},[](Effect&e){e.power=2;},[](Effect&e){e.center={0,0};},[](Effect&e){e.ratio=2;},[](Effect&e){e.masksize=.2;},[](Effect&e){e.feather=.01;},[](Effect&e){e.axis=1;},[](Effect&e){e.bounds={0,.5};},[](Effect&e){e.tintlow={0,0,0};},[](Effect&e){e.tinthigh={0,0,0};},[](Effect&e){e.alpha=.9;},
  [](Effect&e){e.mask=0;},[](Effect&e){e.maskFrames={{0,.1}};},[](Effect&e){e.maskAnimationRate=2;},[](Effect&e){e.timeOffset=0;},[](Effect&e){e.timeOffsetFrames={{0,.1}};},[](Effect&e){e.timeOffsetAnimationRate=2;},[](Effect&e){e.timeOffsetUvScale={2,1};},[](Effect&e){e.flow=0;},[](Effect&e){e.flowFrames={{0,.1}};},[](Effect&e){e.flowAnimationRate=2;},[](Effect&e){e.flowUvScale={2,1};},[](Effect&e){e.maskUvScale={1,2};},[](Effect&e){e.water.speed+=1;},[](Effect&e){e.shake.strength+=1;}
 };
 for(const auto& mutate:changes){Scene s=sceneFor(3,5);Effect e=blur();mutate(e);s.layers[0].effects={e};rejected(s,{&small});}
 // Old type remains exact and is outside the new work cap.
 Scene old=sceneFor(3,5);old.layers[0].effects={fixed,fixed,fixed};Canvas oldout(3,5),oldexpected(3,5);check(render(oldout,old,{&small},0,error));Canvas oldfiltered=reference(small,old.layers[0].effects);old.layers[0].effects.clear();check(render(oldexpected,old,{&oldfiltered},0,error));compare(oldout,oldexpected);
 Canvas large(2048,2048);const auto largeInput=large.pixels;std::vector<const Canvas*> assets={&large,&small};
 Scene bound=sceneFor(3,5);bound.layers[0].effects.assign(4,blur(7));PreparedScene p;
 check(scaled_blur_work(bound.layers,assets,error));check(prepare(p,bound,assets,3,5,0,error));
 bound.layers[0].effects.push_back(blur(3));check(!scaled_blur_work(bound.layers,assets,error));rejected(bound,assets);
 for(const char* blend:{"source-over","copy","lighter","multiply","screen","source-in","destination-in","destination-out"}) {
  Scene s=bound;s.layers[0].blend=blend;s.layers[0].alpha=0;
  const bool skipped=std::string(blend)=="source-over"||std::string(blend)=="copy"||std::string(blend)=="lighter";
  check(scaled_blur_work(s.layers,assets,error)==skipped);check(prepare(p,s,assets,3,5,0,error)==skipped);
 }
 for(int mode=0;mode<3;++mode){Scene s=bound;if(mode==0)s.layers[0].visible=false;if(mode==1)s.layers[0].scaleX=1e-13;if(mode==2)s.layers[0].scaleY=0;check(scaled_blur_work(s.layers,assets,error));check(prepare(p,s,assets,3,5,0,error));}
 for(int mode=0;mode<2;++mode){Scene s=bound;Node n;if(mode==0)n.visible=false;else n.scaleX=0;s.nodes={n};s.layers[0].node=0;check(prepare(p,s,assets,3,5,0,error));}
 Scene animated=bound;animated.layers[0].frames={{0,.1},{1,.1}};check(prepare(p,animated,assets,3,5,.15,error));check(p.layers[0].asset==1);check(!prepare(p,animated,assets,3,5,.05,error));
 Scene oldbound=bound;oldbound.layers[0].effects.assign(16,fixed);check(scaled_blur_work(oldbound.layers,assets,error));check(prepare(p,oldbound,assets,3,5,0,error));
 Canvas malformed(2,2);malformed.pixels.pop_back();Scene hidden=bound;hidden.layers[0].visible=false;check(!scaled_blur_work(hidden.layers,{&malformed},error));rejected(hidden,{&malformed});check(!scaled_blur_work(hidden.layers,{nullptr},error));hidden.layers[0].asset=-1;check(!scaled_blur_work(hidden.layers,assets,error));
 check(large.pixels==largeInput);
 std::printf("PASS cases=%zu checks=%zu exact_output_channels=%zu\n",cases,checks,comparisons);
}
