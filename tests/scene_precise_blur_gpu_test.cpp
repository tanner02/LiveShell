// Actual integrated Blur3 GPU chain, independent filter gold, same prepared state.
#include "../tools/gpu/frame_renderer.hpp"
#include <cstdio>
#include <cstdlib>
#include <vector>
#include <algorithm>
namespace {
unsigned draws=0,uploads=0;
void trackedDraw(GLenum mode,GLint first,GLsizei count){++draws;glDrawArrays(mode,first,count);}
void trackedUpload(GLenum target,GLint level,GLint x,GLint y,GLsizei w,GLsizei h,GLenum format,GLenum type,const void* pixels){++uploads;glTexSubImage2D(target,level,x,y,w,h,format,type,pixels);}
void trackedImage(GLenum target,GLint level,GLint internal,GLsizei w,GLsizei h,GLint border,GLenum format,GLenum type,const void* pixels){++uploads;glTexImage2D(target,level,internal,w,h,border,format,type,pixels);}
void trackedBufferUpload(GLenum target,GLintptr offset,GLsizeiptr size,const void* data){++uploads;glBufferSubData(target,offset,size,data);}
}
#define glDrawArrays trackedDraw
#define glTexSubImage2D trackedUpload
#define glTexImage2D trackedImage
#define glBufferSubData trackedBufferUpload
#include "../tools/gpu/scene_quad_renderer.hpp"
#undef glDrawArrays
#undef glTexSubImage2D
#undef glTexImage2D
#undef glBufferSubData
#include <limits>
using namespace liveshell_layers;
using liveshell_gpu_scene::QuadRenderer;
using liveshell_gpu_scene::EffectChain;
using liveshell_frame::GpuRenderer;
void require(bool okay,const std::string& why){if(!okay){std::fprintf(stderr,"blur integration FAIL %s\n",why.c_str());std::abort();}}
unsigned frames=0,cases=0;std::size_t checked=0,excluded=0;int maximum=0;
bool canonical(Canvas& out,const PreparedScene& prepared,const std::vector<const Canvas*>&assets,std::string&error){
 const auto& layers=prepared.layers;const auto& geometry=prepared.geometry;
 const auto scratchBytes=prepared.scratchBytes;const auto meshMaskNeeded=prepared.meshMaskNeeded;
 const double time=prepared.effectTime;
 std::vector<uint8_t> scratch0(scratchBytes),scratch1(scratchBytes);
 std::vector<uint8_t> meshMask(meshMaskNeeded?out.pixels.size():0);
 for(size_t at=0;at<out.pixels.size();at+=4)for(int k=0;k<4;k++)out.pixels[at+k]=liveshell_canvas::byte(detail::clamp(prepared.clearcolor[k])*255);
 for(const Layer& l:layers){
  const bool whole=l.blend=="source-in"||l.blend=="destination-in";
  const bool legacy=l.blend=="source-over"||l.blend=="copy"||l.blend=="lighter";
  // Scripted scales may pass through zero. Collapse only this draw and allow
  // other layers to render; avoid unstable inverse transforms near zero.
  if(!l.visible||(legacy&&l.alpha<=0)||std::abs(l.scaleX)<1e-12||std::abs(l.scaleY)<1e-12)continue;
  const Canvas& asset=*assets[l.asset];const uint8_t* data=asset.pixels.data();
  for(size_t i=0;i<l.effects.size();i++){const Effect& e=l.effects[i];uint8_t* dst=(i%2?scratch1:scratch0).data();detail::effect(e,data,dst,asset.width,asset.height,l.width/l.height,time,e.mask>=0?assets[e.mask]:nullptr,e.timeOffset>=0?assets[e.timeOffset]:nullptr,e.flow>=0?assets[e.flow]:nullptr);data=dst;}
  const double angle=std::remainder(l.angle,360.0)*detail::pi/180.0,c=std::cos(angle),s=std::sin(angle);
  if(l.puppet>=0){
   const auto& mesh=geometry[static_cast<size_t>(&l-layers.data())];
   if(whole)std::fill(meshMask.begin(),meshMask.end(),0);
   if(!liveshell_mesh2d::rasterize(out.width,out.height,mesh,[&](int x,int y,double u,double v){
    const auto source=detail::sample(data,asset.width,asset.height,u,v);const size_t at=(size_t(y)*out.width+x)*4;
    if(whole){for(size_t k=0;k<4;k++)meshMask[at+k]=liveshell_canvas::byte(detail::clamp(source[k])*255);}
    else detail::composite(out.pixels.data()+at,source,l);
   },error))return false;
   if(whole)for(size_t at=0;at<out.pixels.size();at+=4)detail::composite(out.pixels.data()+at,{meshMask[at]/255.0,meshMask[at+1]/255.0,meshMask[at+2]/255.0,meshMask[at+3]/255.0},l);
   continue;
  }
  // Clip ordinary layers to their rotated quad's pixel bounds. Small image
  // parts should not cost a full-screen traversal on the software backend.
  const double halfW=std::abs(l.width*l.scaleX)*.5,halfH=std::abs(l.height*l.scaleY)*.5;
  const double ex=std::abs(c)*halfW+std::abs(s)*halfH,ey=std::abs(s)*halfW+std::abs(c)*halfH;
  const int left=whole?0:int(std::clamp(std::floor((l.x-ex)*out.width/prepared.authoredWidth),0.0,double(out.width)));
  const int right=whole?out.width:int(std::clamp(std::ceil((l.x+ex)*out.width/prepared.authoredWidth),0.0,double(out.width)));
  const int top=whole?0:int(std::clamp(std::floor((prepared.authoredHeight-l.y-ey)*out.height/prepared.authoredHeight),0.0,double(out.height)));
  const int bottom=whole?out.height:int(std::clamp(std::ceil((prepared.authoredHeight-l.y+ey)*out.height/prepared.authoredHeight),0.0,double(out.height)));
  for(int y=top;y<bottom;y++)for(int x=left;x<right;x++){
   // Authored coordinates are Cartesian (bottom-left); Canvas pixels are top-left.
   const double dx=(x+.5)*prepared.authoredWidth/out.width-l.x,dy=prepared.authoredHeight-(y+.5)*prepared.authoredHeight/out.height-l.y;
   const double u=(dx*c+dy*s)/(l.width*l.scaleX)+.5,v=.5-(-dx*s+dy*c)/(l.height*l.scaleY);
   const bool inside=u>=0&&u<1&&v>=0&&v<1;
   if(!inside&&!whole)continue;
   detail::composite(out.pixels.data()+(size_t(y)*out.width+x)*4,inside?detail::sample(data,asset.width,asset.height,u,v):std::array<double,4>{},l);
  }
 }
 return true;
}
liveshell_puppet2d::WeightedVertex vertex(double x,double y,double u,double v) {
 liveshell_puppet2d::WeightedVertex p;p.x=x;p.y=y;p.u=u;p.v=v;
 p.bones={{0,1,-1,-1}};p.weights={{.35,.65,0,0}};return p;
}
liveshell_puppet2d::Model model(bool overlap=true) {
 using namespace liveshell_puppet2d;
 Model m;m.bones={Bone{},Bone{0,{1,0,0,1,0,0}}};
 m.vertices={vertex(-17,-13,-.25,1.2),vertex(17,-13,1.2,1.2),
             vertex(17,13,1.2,-.2),vertex(-17,13,-.25,-.2),
             vertex(-11,-7,.1,.8),vertex(13,-5,.9,.7),vertex(1,11,.5,.1)};
 // Adjacent triangles share an edge and have opposite winding; the extra
 // triangle overlaps their interiors. An identical repeated triangle must
 // blend again, whereas a repeated-index triangle is degenerate.
 m.indices={0,1,2,0,3,2};
 if(overlap)m.indices.insert(m.indices.end(),{4,5,6,4,5,6});
 m.indices.insert(m.indices.end(),{0,0,1});
 Clip clip;clip.id=7;clip.fps=1;clip.frameCount=2;clip.mode="mirror";
 clip.samples={Pose{},Pose{},Pose{2,-1,.11,1,1},Pose{-2,3,-.17,1.1,.9},Pose{},Pose{}};
 m.clips={clip};std::string error;require(liveshell_puppet2d::prepare(m,error),error);return m;
}
using Bytes=std::vector<uint8_t>;
// Independent scalar double oracle: direct scalar sample coordinates and interpolation.
Bytes oracle(const Bytes& input,int w,int h,bool vertical,int kernel,double scale){
    std::vector<double> offsets, weights;
    if(kernel==3) { offsets={1,0,-1};weights={.25,.5,.25}; }
    else if(kernel==7) {
        offsets={2.3515644035337887,.469433779698372,-1.4091998770852121,-3};
        weights={.2028175528299753,.4044856614512112,.3213933537319605,.0713034319868530};
    } else {
        offsets={0,1.4091998770852122,-1.4091998770852122,3.2979348079914822,-3.2979348079914822,5.2062900776825969,-5.2062900776825969};
        weights={.1976406528809576,.2959855056006557,.2959855056006557,.0935333619980593,.0935333619980593,.0116608059608062,.0116608059608062};
    }
    Bytes out(input.size());
    for(int y=0;y<h;++y)for(int x=0;x<w;++x)for(int c=0;c<4;++c){
        double sum=0;
        for(std::size_t t=0;t<offsets.size();++t){
            const double q=(vertical?y:x)+offsets[t]*scale;
            const int lo=static_cast<int>(std::floor(q)),hi=lo+1;
            const double f=q-lo;
            const auto at=[&](int pos){const int sx=vertical?x:std::clamp(pos,0,w-1),sy=vertical?std::clamp(pos,0,h-1):y;return double(input[(std::size_t(sy)*w+sx)*4+c]);};
            sum+=((1-f)*at(lo)+f*at(hi))*weights[t];
        }
        out[(std::size_t(y)*w+x)*4+c]=static_cast<unsigned char>(std::clamp(std::floor(sum+.5),0.,255.));
    }
    return out;
}
Canvas goldFilter(const Canvas& image,const Layer& l,double time,const std::vector<const Canvas*>& assets){
 Canvas result=image;
 for(const auto&e:l.effects){
  if(e.type=="blurprecise3"||e.type=="blurprecise"){
   const int k=e.type=="blurprecise3"?3:e.blurKernel;
   const auto scale=e.type=="blurprecise3"?std::array<double,2>{1,1}:e.blurScale;
   auto blurred=oracle(oracle(result.pixels,image.width,image.height,false,k,scale[0]),image.width,image.height,true,k,scale[1]);
   if(e.preserveBlurAlpha)for(size_t i=3;i<blurred.size();i+=4)blurred[i]=result.pixels[i];
   result.pixels=std::move(blurred);
  }
  else {Canvas next(image.width,image.height);detail::effect(e,result.pixels.data(),next.pixels.data(),image.width,image.height,l.width/l.height,time,e.mask<0?nullptr:assets[size_t(e.mask)],e.timeOffset<0?nullptr:assets[size_t(e.timeOffset)],e.flow<0?nullptr:assets[size_t(e.flow)]);result=std::move(next);}
 }return result;
}
Canvas pattern(int w,int h,int seed){Canvas c(w,h);for(int y=0;y<h;++y)for(int x=0;x<w;++x){size_t at=(size_t(y)*w+x)*4;c.pixels[at]=uint8_t((x*73+y*31+seed)%256);c.pixels[at+1]=uint8_t((x*17+y*97+seed*7)%256);c.pixels[at+2]=uint8_t((x*y*13+19+seed)%256);c.pixels[at+3]=(x+y)%5==0?0:uint8_t(61+(x*19+y*29)%185);}return c;}
GLuint upload(const Canvas& c){GLuint id=0;glGenTextures(1,&id);glActiveTexture(GL_TEXTURE0);glBindTexture(GL_TEXTURE_2D,id);glBindBuffer(GL_PIXEL_UNPACK_BUFFER,0);glPixelStorei(GL_UNPACK_ALIGNMENT,1);glPixelStorei(GL_UNPACK_ROW_LENGTH,0);glPixelStorei(GL_UNPACK_SKIP_ROWS,0);glPixelStorei(GL_UNPACK_SKIP_PIXELS,0);glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,c.width,c.height,0,GL_RGBA,GL_UNSIGNED_BYTE,c.pixels.data());glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_NEAREST);require(glGetError()==GL_NO_ERROR,"upload");return id;}
std::vector<uint8_t> readTexture(GLuint texture,int w,int h){std::vector<uint8_t> out(size_t(w)*h*4);glActiveTexture(GL_TEXTURE0);glBindTexture(GL_TEXTURE_2D,texture);GLint width=0,height=0;glGetTexLevelParameteriv(GL_TEXTURE_2D,0,GL_TEXTURE_WIDTH,&width);glGetTexLevelParameteriv(GL_TEXTURE_2D,0,GL_TEXTURE_HEIGHT,&height);require(width==w&&height==h,"effect chain retains original asset extent");glBindBuffer(GL_PIXEL_PACK_BUFFER,0);glPixelStorei(GL_PACK_ALIGNMENT,1);glPixelStorei(GL_PACK_ROW_LENGTH,0);glPixelStorei(GL_PACK_SKIP_ROWS,0);glPixelStorei(GL_PACK_SKIP_PIXELS,0);glGetTexImage(GL_TEXTURE_2D,0,GL_RGBA,GL_UNSIGNED_BYTE,out.data());require(glGetError()==GL_NO_ERROR,"test readback");return out;}
std::array<GLint,10> textureParams(GLuint texture){
 glActiveTexture(GL_TEXTURE0);glBindTexture(GL_TEXTURE_2D,texture);std::array<GLint,10> p{};size_t at=0;
 for(GLenum key:{GL_TEXTURE_MIN_FILTER,GL_TEXTURE_MAG_FILTER,GL_TEXTURE_WRAP_S,GL_TEXTURE_WRAP_T,GL_TEXTURE_BASE_LEVEL,GL_TEXTURE_MAX_LEVEL})glGetTexParameteriv(GL_TEXTURE_2D,key,&p[at++]);
 glGetTexParameteriv(GL_TEXTURE_2D,GL_TEXTURE_SWIZZLE_RGBA,p.data()+6);require(glGetError()==GL_NO_ERROR,"borrowed params read");return p;
}
void compareBytes(const std::vector<uint8_t>& a,const std::vector<uint8_t>& b,int tolerance,const char* label){require(a.size()==b.size(),"bytes size");for(size_t i=0;i<a.size();++i){int d=std::abs(int(a[i])-int(b[i]));maximum=std::max(maximum,d);++checked;if(d>tolerance){std::fprintf(stderr,"label=%s byte=%zu CPU=%u GPU=%u error=%d tolerance=%d\n",label,i,unsigned(b[i]),unsigned(a[i]),d,tolerance);require(false,"pixel mismatch");}}}
Layer quad(int asset,double x,double y,double width,double height){Layer l;l.asset=asset;l.x=x;l.y=y;l.width=width;l.height=height;l.alpha=.71;l.color={.81,.67,.93};return l;}
Scene sceneFor(bool mesh,const std::vector<Effect>& effects){Scene s;s.width=96;s.height=72;s.clearcolor={.09,.17,.29,1};
 s.layers={quad(1,24.13,27.27,31.71,29.19),quad(0,51.19,35.73,38.17,28.23),quad(1,69.13,41.37,17.23,21.17)};
 s.layers[0].scaleX=-1.13;s.layers[0].scaleY=.87;s.layers[2].scaleX=.93;s.layers[2].scaleY=1.17;
 if(mesh){s.puppets={model(false)};s.layers[1].puppet=0;s.layers[0].angle=17;s.layers[2].angle=-13;}
 else{s.layers[1].scaleX=-.91;s.layers[1].scaleY=1.23;}
 s.layers[1].effects=effects;return s;
}
void caseRun(GpuRenderer& target,QuadRenderer& renderer,EffectChain& chain,const std::vector<GLuint>& textures,const std::vector<const Canvas*>& assets,const std::vector<Effect>& effects,bool mesh,bool fallback,double time,const char* label,int assetIndex=0){
 std::string error;auto scene=sceneFor(mesh,effects);scene.layers[1].asset=assetIndex;PreparedScene p;require(prepare(p,scene,assets,320,180,time,error,PrepareTarget::Gpu),error);
 unsigned passes=0;for(const auto&e:effects)passes+=(e.type=="blurprecise3"||e.type=="blurprecise")?2:1;
 const unsigned expectedGPU=fallback?0:passes,expectedCPU=fallback?1:0;
 // Direct chain asserts source-sized output and all-channel texture gold first.
 chain.begin_frame();GLuint result=0;const auto beforeChainDraws=draws;require(chain.render(p.layers[1],time,textures,assets,result,error),error);
 require(chain.gpu_passes()==expectedGPU&&chain.cpu_layers()==expectedCPU&&draws==beforeChainDraws+expectedGPU,"direct chain path counters and actual draws");
 const auto& focus=*assets[size_t(assetIndex)];const auto gold=goldFilter(focus,p.layers[1],time,assets);bool onlyBlur=std::all_of(effects.begin(),effects.end(),[](const Effect&e){return e.type=="blurprecise3";});
 compareBytes(readTexture(result,focus.width,focus.height),gold.pixels,onlyBlur?0:2,"direct chain");
 // Same prepared geometry/state: independently filtered assets, effects cleared
 // only in gold. Canonical draw body above is copied from reviewed fixture v2.
 std::vector<Canvas> filtered;for(const auto&l:p.layers)filtered.push_back(goldFilter(*assets[size_t(l.asset)],l,time,assets));
 std::vector<const Canvas*> goldAssets;for(const auto& c:filtered)goldAssets.push_back(&c);
 auto goldPrepared=p;for(size_t i=0;i<goldPrepared.layers.size();++i){goldPrepared.layers[i].asset=int(i);goldPrepared.layers[i].effects.clear();}
 Canvas expected(320,180);require(canonical(expected,goldPrepared,goldAssets,error),error);
 Canvas normalized(320,180);require(render(normalized,scene,assets,time,error),error);
 compareBytes(normalized.pixels,expected.pixels,2,"normalized CPU vs independent filtered same-state gold");
 require(target.begin_frame({++frames,320,180,0}),"begin scene");glEnable(GL_RASTERIZER_DISCARD);glEnable(GL_STENCIL_TEST);glStencilFunc(GL_NEVER,0,~0u);glEnable(GL_COLOR_LOGIC_OP);glLogicOp(GL_CLEAR);glPolygonMode(GL_FRONT_AND_BACK,GL_LINE);glColorMask(GL_FALSE,GL_FALSE,GL_FALSE,GL_FALSE);
 require(renderer.draw(p,target.framebuffer(),error),error);
 require(renderer.last_gpu_effect_passes()==expectedGPU&&renderer.last_cpu_effect_layers()==expectedCPU,"renderer exact effect counters");
 if(mesh)require(std::string(renderer.last_path())=="mesh-composite"&&renderer.last_composition_batches()>=1,"ordered overlapping mesh batches");
 require(target.read_frame(),"read scene");std::vector<uint8_t> first(target.pixels(),target.pixels()+320*180*4);
 std::vector<uint8_t> mask(320*180);size_t skipped=std::count(mask.begin(),mask.end(),uint8_t(1));require(skipped<=mask.size()/10,"fixed10percent edge cap");excluded+=skipped;
 int localMax=0;for(size_t i=0;i<first.size();++i){if(mask[i/4])continue;int d=std::abs(int(first[i])-int(expected.pixels[i]));localMax=std::max(localMax,d);maximum=std::max(maximum,d);++checked;if(d>2){std::fprintf(stderr,"case=%s mesh=%d byte=%zu CPU=%u GPU=%u error=%d\n",label,int(mesh),i,unsigned(expected.pixels[i]),unsigned(first[i]),d);require(false,"full RGBA scene tolerance2");}}
 // Repeating the same immutable prepared frame preserves exact GPU bytes.
 require(target.begin_frame({++frames,320,180,0})&&renderer.draw(p,target.framebuffer(),error),error);require(renderer.last_gpu_effect_passes()==expectedGPU&&renderer.last_cpu_effect_layers()==expectedCPU,"repeat counters");require(target.read_frame(),"read repeated");compareBytes(std::vector<uint8_t>(target.pixels(),target.pixels()+first.size()),first,0,"repeat GPU exact");
 std::printf("scaled_integrated case=%s mesh=%d fallback=%d gpu_passes=%u cpu_layers=%u excluded=%zu max_scene=%d repeat_gpu_exact=1\n",label,int(mesh),int(fallback),expectedGPU,expectedCPU,skipped,localMax);++cases;
}
int main(){
 Canvas a=pattern(19,13,11),b=pattern(11,7,23);const std::vector<const Canvas*> assets{&a,&b};const auto aa=a.pixels,bb=b.pixels;
 GpuRenderer target;QuadRenderer renderer;EffectChain chain;std::string error;require(target.begin_frame({++frames,320,180,0}),"context");require(renderer.initialize(assets,error),error);
 const std::vector<GLuint> textures{upload(a),upload(b)};
 const auto aParams=textureParams(textures[0]),bParams=textureParams(textures[1]);
 Effect blur;blur.type="blurprecise3";Effect opacity;opacity.type="opacity";opacity.alpha=.63;
 Effect wave;wave.type="waterwaves";wave.water.speed=-.47;wave.water.scale=1.3;wave.water.strength=.006;wave.water.exponent=1;wave.water.direction=.27;
 Effect scaled;scaled.type="blurprecise";
 for(int kernel:{3,7,13})for(double scale:{.01,.25,.5,1.,1.27,1.41,1.55,2.}){
  scaled.blurKernel=kernel;scaled.blurScale={scale,scale>.5?.25:1.55};
  for(bool mesh:{false,true})caseRun(target,renderer,chain,textures,assets,{scaled},mesh,false,.375,"scaled-anisotropic");
 }
 auto preserved=scaled;preserved.preserveBlurAlpha=true;preserved.blurScale={1.41,1.27};
 for(int kernel:{3,7,13}){
  preserved.blurKernel=kernel;
  Layer layer=quad(0,1,1,1,1);layer.effects={preserved};
  unsigned before=draws;GLuint result=0;
  chain.begin_frame();require(chain.render(layer,.375,textures,assets,result,error),error);
  require(chain.gpu_passes()==2&&chain.cpu_layers()==0&&draws==before+2,"preserved alpha exact two draws");
  const auto preservedPixels=readTexture(result,a.width,a.height);
  layer.effects[0].preserveBlurAlpha=false;
  chain.begin_frame();require(chain.render(layer,.375,textures,assets,result,error),error);
  auto expectedPixels=readTexture(result,a.width,a.height);
  bool defaultBlurChangedAlpha=false;
  for(size_t i=3;i<expectedPixels.size();i+=4){
   defaultBlurChangedAlpha|=expectedPixels[i]!=aa[i];
   expectedPixels[i]=aa[i];
  }
  require(defaultBlurChangedAlpha,"default blur changes fixture alpha");
  compareBytes(preservedPixels,expectedPixels,0,"preserved alpha and byte-identical blurred RGB");
  caseRun(target,renderer,chain,textures,assets,{opacity,preserved},false,false,.375,"preserved-alpha-after-opacity");
 }
 scaled.blurKernel=13;scaled.blurScale={1.41,1.27};
 const std::vector<std::vector<Effect>> chains{{blur},{blur,blur},{scaled,scaled},{opacity,scaled},{scaled,opacity},{wave,scaled},{scaled,wave},{opacity,scaled,wave,blur},{scaled,wave,blur,opacity,scaled}};
 unsigned index=0;for(const auto& e:chains){for(bool mesh:{false,true})caseRun(target,renderer,chain,textures,assets,e,mesh,false,.375,("mixed"+std::to_string(index)).c_str(),int(index%2));++index;}
 auto extreme=wave;extreme.water.exponent=.37;require(!EffectChain::float_candidate(extreme,.375,19,13,assets),"water fallback is forced");
 for(const auto&e:std::vector<std::vector<Effect>>{{extreme,scaled},{scaled,extreme},{scaled,extreme,blur,opacity,scaled}})caseRun(target,renderer,chain,textures,assets,e,true,true,.375,"whole-chain-water-fallback");
 Effect huge;huge.type="pulse";huge.tintlow={1e8,1e8,1e8};huge.tinthigh=huge.tintlow;require(!liveshell_gpu_scene::PulsePass::float_candidate(huge,.375,19,13),"pulse fallback forced");
 caseRun(target,renderer,chain,textures,assets,{scaled,huge,scaled},false,true,.375,"whole-chain-pulse-fallback");
 caseRun(target,renderer,chain,textures,assets,{opacity,preserved,huge},false,true,.375,"preserved-alpha-pulse-fallback");
 // Degenerate axes and odd non-square sources route precisely two raw draws.
 for(const auto extent:{std::array<int,2>{1,1},{1,17},{19,1},{7,5}}){
  Canvas narrow=pattern(extent[0],extent[1],71);const std::vector<const Canvas*> narrowAssets{&narrow};const std::vector<GLuint> narrowTextures{upload(narrow)};
  for(int kernel:{3,7,13})for(double scale:{.01,.25,.5,1.,1.27,1.41,1.55,2.}){
   Effect effect;effect.type="blurprecise";effect.blurKernel=kernel;effect.blurScale={scale,2.};Layer layer=quad(0,1,1,1,1);layer.effects={effect};
   EffectChain isolated;isolated.begin_frame();GLuint result=0;const auto before=draws;
   require(isolated.render(layer,.375,narrowTextures,narrowAssets,result,error),error);
   require(isolated.gpu_passes()==2&&isolated.cpu_layers()==0&&draws==before+2,"scaled exact two actual draws");
   compareBytes(readTexture(result,narrow.width,narrow.height),goldFilter(narrow,layer,.375,narrowAssets).pixels,2,"narrow source direct chain");
   require(isolated.cleanup(error)&&isolated.cleanup(error),"narrow cleanup");compareBytes(readTexture(narrowTextures[0],narrow.width,narrow.height),narrow.pixels,0,"borrowed survives chain cleanup");++cases;
  }
  glDeleteTextures(1,narrowTextures.data());
 }
 // Unsupported new options and generic controls reject before any actual draw.
 PreparedScene good;require(prepare(good,sceneFor(false,{scaled}),assets,320,180,0,error,PrepareTarget::Gpu),error);
 for(unsigned kind=0;kind<16;++kind){auto bad=good;auto&e=bad.layers[1].effects[0];
  if(kind==0)e.alpha=.5;if(kind==1)e.ratio=2;if(kind==2)e.mask=0;if(kind==3)e.water.scale=2;if(kind==4)e.speed=2;
  if(kind==5)e.blurKernel=0;if(kind==6)e.blurKernel=9;if(kind==7)e.blurScale[0]=0;if(kind==8)e.blurScale[1]=2.001;
  if(kind==9)e.blurScale[0]=std::numeric_limits<double>::quiet_NaN();if(kind==10)e.blurScale[1]=std::numeric_limits<double>::infinity();
  if(kind==11)e.type="blurprecise3";if(kind==12)e.type="opacity";if(kind==13)e.flowUvScale={2,1};if(kind==14)e.maskFrames={{0,.1}};if(kind==15)e.shake.strength=2;
  require(target.begin_frame({++frames,320,180,0}),"invalid frame");glClearColor(17/255.f,83/255.f,149/255.f,211/255.f);glClear(GL_COLOR_BUFFER_BIT);const auto before=draws;
  require(!QuadRenderer::supported(bad,assets.size(),error)&&!error.empty(),"bad scaled blur supported rejected");require(!renderer.draw(bad,target.framebuffer(),error)&&draws==before,"bad scaled blur before GL draw");require(target.read_frame(),"invalid output");for(size_t i=0;i<320*180*4;i+=4)require(target.pixels()[i]==17&&target.pixels()[i+1]==83&&target.pixels()[i+2]==149&&target.pixels()[i+3]==211,"invalid untouched framebuffer");
  chain.begin_frame();GLuint result=99;require(!chain.render(bad.layers[1],0,textures,assets,result,error)&&draws==before&&chain.gpu_passes()==0&&chain.cpu_layers()==0,"invalid direct chain before draw");
 }
 for(const char* type:{"opacity","waterwaves","pulse","spin","shake","blurprecise3"})for(unsigned field=0;field<4;++field){
  Effect option;option.type=type;if(field==0)option.blurKernel=3;if(field==1)option.blurScale[0]=.5;if(field==2)option.blurScale[1]=2.;if(field==3)option.preserveBlurAlpha=true;
  const auto before=draws;require(!EffectChain::supported(option,assets.size(),error)&&!error.empty()&&draws==before,"every old GPU effect rejects new nondefault blur options");
 }
 // Work budget must reject before vertex upload, pass draw, or target mutation.
 {
  Canvas large(2048,2048);const std::vector<const Canvas*> largeAssets{&large};QuadRenderer budgetRenderer;require(budgetRenderer.initialize(largeAssets,error),error);
  Scene scene;scene.width=96;scene.height=72;scene.clearcolor={.1,.2,.3,1};scene.layers={quad(0,48,36,12,12)};
  PreparedScene budget;require(prepare(budget,scene,largeAssets,320,180,0,error,PrepareTarget::Gpu),error);
  Effect costly;costly.type="blurprecise";costly.blurKernel=13;budget.layers[0].effects={costly,costly,costly};
  require(QuadRenderer::supported(budget,largeAssets.size(),error),error);
  require(target.begin_frame({++frames,320,180,0}),"budget frame");glClearColor(17/255.f,83/255.f,149/255.f,211/255.f);glClear(GL_COLOR_BUFFER_BIT);
  const auto beforeDraws=draws,beforeUploads=uploads;
  require(!budgetRenderer.draw(budget,target.framebuffer(),error)&&error.find("budget")!=std::string::npos,"GPU sampled tap work budget rejected");
  require(draws==beforeDraws&&uploads==beforeUploads,"work budget before draw and upload");
  require(target.read_frame(),"budget framebuffer read");for(size_t i=0;i<320*180*4;i+=4)require(target.pixels()[i]==17&&target.pixels()[i+1]==83&&target.pixels()[i+2]==149&&target.pixels()[i+3]==211,"budget leaves framebuffer untouched");
  budget.layers[0].visible=false;require(budgetRenderer.draw(budget,target.framebuffer(),error),"inactive expensive new blur skips work budget");require(budgetRenderer.last_gpu_effect_passes()==0&&budgetRenderer.last_cpu_effect_layers()==0,"inactive blur issues no effect passes");
  require(budgetRenderer.cleanup()&&budgetRenderer.cleanup(),"budget renderer cleanup");
 }
 require(a.pixels==aa&&b.pixels==bb,"immutable borrowed CPU assets");compareBytes(readTexture(textures[0],19,13),aa,0,"immutable GPU source");compareBytes(readTexture(textures[1],11,7),bb,0,"immutable second GPU source");
 require(chain.cleanup(error)&&chain.cleanup(error),"chain cleanup idempotent");
 require(glIsTexture(textures[0])&&glIsTexture(textures[1])&&textureParams(textures[0])==aParams&&textureParams(textures[1])==bParams,"chain cleanup preserves borrowed texture names/parameters");
 compareBytes(readTexture(textures[0],19,13),aa,0,"chain cleanup preserves GPU source bytes");
 caseRun(target,renderer,chain,textures,assets,{scaled},false,false,.375,"chain-recreate-after-cleanup");
 require(chain.cleanup(error),error);
 require(renderer.cleanup()&&renderer.cleanup(),"renderer cleanup idempotent");
 // Live resource abandonment occurs only after the owner has destroyed its context.
 Layer live=quad(0,1,1,1,1);live.effects={scaled};GLuint result=0;
 require(chain.render(live,.375,textures,assets,result,error),error);
 require(target.cleanup(),"destroy old context with live effect chain");chain.abandon_context();
 GpuRenderer replacement;require(replacement.begin_frame({++frames,320,180,0}),"replacement context");const std::vector<GLuint> replacementTextures{upload(a),upload(b)};
 chain.begin_frame();require(chain.render(live,.375,replacementTextures,assets,result,error),error);
 require(chain.gpu_passes()==2&&chain.cpu_layers()==0,"replacement exact pass counters");compareBytes(readTexture(result,19,13),goldFilter(a,live,.375,assets).pixels,2,"replacement chain pixels");
 require(chain.cleanup(error)&&chain.cleanup(error),"replacement chain cleanup");glDeleteTextures(GLsizei(replacementTextures.size()),replacementTextures.data());require(replacement.cleanup(),"replacement context cleanup");
 std::printf("PASS scaled_integrated_cases=%u checked_channels=%zu edge_pixels_excluded=%zu max_channel_error=%d actual_draws=%u hidden_rgb_exclusions=0\n",cases,checked,excluded,maximum,draws);
}
