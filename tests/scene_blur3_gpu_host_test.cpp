// Actual integrated Blur3 GPU chain, independent filter gold, same prepared state.
#include "../tools/gpu/frame_renderer.hpp"
#include <cstdio>
#include <cstdlib>
#include <vector>
#include <algorithm>
namespace { unsigned draws=0; void trackedDraw(GLenum mode,GLint first,GLsizei count){++draws;glDrawArrays(mode,first,count);} }
#define glDrawArrays trackedDraw
#include "../tools/gpu/scene_quad_renderer.hpp"
#undef glDrawArrays
#include "../src/liveshell_prepared_scene.hpp"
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
struct Point{double x,y;};
double segmentDistance(Point p,Point a,Point b){double dx=b.x-a.x,dy=b.y-a.y,d=dx*dx+dy*dy;double t=d?std::clamp(((p.x-a.x)*dx+(p.y-a.y)*dy)/d,0.,1.):0.;return std::hypot(p.x-a.x-t*dx,p.y-a.y-t*dy);}
// Narrow edge-only mask. Per-mesh strict interiors override edge candidates,
// so actual triangle-overlap interiors are NEVER hidden by the mask.
std::vector<uint8_t> edgeMask(const PreparedScene&p){
 int w=p.outputWidth,h=p.outputHeight;std::vector<uint8_t> result(size_t(w)*h),local(result.size()),interiors(result.size()),protectedPixels(result.size());
 constexpr double band=.125;
 for(size_t li=0;li<p.layers.size();++li){const auto&l=p.layers[li];if(!l.visible||l.alpha<=0||std::abs(l.scaleX)<1e-12||std::abs(l.scaleY)<1e-12)continue;
 if(l.puppet<0){
  double a=std::remainder(l.angle,360.)*detail::pi/180,c=cos(a),s=sin(a);
  for(int y=0;y<h;++y)for(int x=0;x<w;++x){double dx=(x+.5)*p.authoredWidth/w-l.x,dy=p.authoredHeight-(y+.5)*p.authoredHeight/h-l.y;double u=(dx*c+dy*s)/(l.width*l.scaleX)+.5,v=.5-(-dx*s+dy*c)/(l.height*l.scaleY);double du=band*p.authoredWidth/w/std::abs(l.width*l.scaleX),dv=band*p.authoredHeight/h/std::abs(l.height*l.scaleY);if((v>=-dv&&v<=1+dv&&(std::abs(u)<du||std::abs(u-1)<du))||(u>=-du&&u<=1+du&&(std::abs(v)<dv||std::abs(v-1)<dv)))result[size_t(y)*w+x]=1;}
  continue;
 }
 std::fill(local.begin(),local.end(),0);std::fill(interiors.begin(),interiors.end(),0);const auto&m=p.geometry[li];
 for(size_t j=0;j<m.indices.size();j+=3){const auto&aa=m.vertices[m.indices[j]],&bb=m.vertices[m.indices[j+1]],&cc=m.vertices[m.indices[j+2]];Point a{aa.x,aa.y},b{bb.x,bb.y},c{cc.x,cc.y};double area=(b.x-a.x)*(c.y-a.y)-(b.y-a.y)*(c.x-a.x);if(std::abs(area)<=1e-12)continue;
  int x0=int(std::clamp(std::ceil(std::min({a.x,b.x,c.x})-band-.5),0.,double(w))),x1=int(std::clamp(std::floor(std::max({a.x,b.x,c.x})+band-.5),-1.,double(w-1)));
  int y0=int(std::clamp(std::ceil(std::min({a.y,b.y,c.y})-band-.5),0.,double(h))),y1=int(std::clamp(std::floor(std::max({a.y,b.y,c.y})+band-.5),-1.,double(h-1)));
  for(int y=y0;y<=y1;++y)for(int x=x0;x<=x1;++x){Point q{x+.5,y+.5};double ab=(b.x-a.x)*(q.y-a.y)-(b.y-a.y)*(q.x-a.x),bc=(c.x-b.x)*(q.y-b.y)-(c.y-b.y)*(q.x-b.x),ca=(a.x-c.x)*(q.y-c.y)-(a.y-c.y)*(q.x-c.x);bool inside=area>0?(ab>0&&bc>0&&ca>0):(ab<0&&bc<0&&ca<0);double d=std::min({segmentDistance(q,a,b),segmentDistance(q,b,c),segmentDistance(q,c,a)});size_t at=size_t(y)*w+x;if(d<=band)local[at]|=1;if(inside){local[at]|=2;if(interiors[at]<2)++interiors[at];}}
 }
 for(size_t at=0;at<result.size();++at){if(local[at]&1)result[at]=1;if(interiors[at]>=2)protectedPixels[at]=1;}
 }
 size_t protectedCount=0,protectedEdgeCandidates=0;
 for(size_t at=0;at<result.size();++at)if(protectedPixels[at]){++protectedCount;protectedEdgeCandidates+=result[at]!=0;result[at]=0;}
 size_t incorrectlyExcluded=0;for(size_t at=0;at<result.size();++at)incorrectlyExcluded+=protectedPixels[at]&&result[at];
 require(incorrectlyExcluded==0,"true >=2-interior overlap pixel was excluded");
 printf("overlap_mask_assert width=%d height=%d protected_pixels=%zu protected_edge_candidates=%zu protected_pixels_excluded=%zu strict_inside_independent_of_edge_distance=1\n",w,h,protectedCount,protectedEdgeCandidates,incorrectlyExcluded);
 return result;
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
// Independent fixed integer filter; no liveshell_blur3 helpers or scratch routing.
std::vector<uint8_t> blurAxis(const std::vector<uint8_t>& src,int w,int h,bool vertical){
 std::vector<uint8_t> dst(src.size());
 for(int y=0;y<h;++y)for(int x=0;x<w;++x)for(int c=0;c<4;++c){unsigned n=0;
  for(int t=-1;t<=1;++t){int a=std::clamp(x+(vertical?0:t),0,w-1),b=std::clamp(y+(vertical?t:0),0,h-1);n+=src[(size_t(b)*w+a)*4+c]*(t==0?2u:1u);}
  dst[(size_t(y)*w+x)*4+c]=uint8_t((n+2)/4);
 }
 return dst;
}
Canvas goldFilter(const Canvas& image,const Layer& l,double time,const std::vector<const Canvas*>& assets){
 Canvas result=image;
 for(const auto&e:l.effects){
  if(e.type=="blurprecise3")result.pixels=blurAxis(blurAxis(result.pixels,image.width,image.height,false),image.width,image.height,true);
  else {Canvas next(image.width,image.height);detail::effect(e,result.pixels.data(),next.pixels.data(),image.width,image.height,l.width/l.height,time,e.mask<0?nullptr:assets[size_t(e.mask)],e.timeOffset<0?nullptr:assets[size_t(e.timeOffset)],e.flow<0?nullptr:assets[size_t(e.flow)]);result=std::move(next);}
 }return result;
}
Canvas pattern(int w,int h,int seed){Canvas c(w,h);for(int y=0;y<h;++y)for(int x=0;x<w;++x){size_t at=(size_t(y)*w+x)*4;c.pixels[at]=uint8_t((x*73+y*31+seed)%256);c.pixels[at+1]=uint8_t((x*17+y*97+seed*7)%256);c.pixels[at+2]=uint8_t((x*y*13+19+seed)%256);c.pixels[at+3]=(x+y)%5==0?0:uint8_t(61+(x*19+y*29)%185);}return c;}
GLuint upload(const Canvas& c){GLuint id=0;glGenTextures(1,&id);glActiveTexture(GL_TEXTURE0);glBindTexture(GL_TEXTURE_2D,id);glBindBuffer(GL_PIXEL_UNPACK_BUFFER,0);glPixelStorei(GL_UNPACK_ALIGNMENT,1);glPixelStorei(GL_UNPACK_ROW_LENGTH,0);glPixelStorei(GL_UNPACK_SKIP_ROWS,0);glPixelStorei(GL_UNPACK_SKIP_PIXELS,0);glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,c.width,c.height,0,GL_RGBA,GL_UNSIGNED_BYTE,c.pixels.data());glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_NEAREST);require(glGetError()==GL_NO_ERROR,"upload");return id;}
std::vector<uint8_t> readTexture(GLuint texture,int w,int h){std::vector<uint8_t> out(size_t(w)*h*4);glActiveTexture(GL_TEXTURE0);glBindTexture(GL_TEXTURE_2D,texture);GLint width=0,height=0;glGetTexLevelParameteriv(GL_TEXTURE_2D,0,GL_TEXTURE_WIDTH,&width);glGetTexLevelParameteriv(GL_TEXTURE_2D,0,GL_TEXTURE_HEIGHT,&height);require(width==w&&height==h,"effect chain retains original asset extent");glBindBuffer(GL_PIXEL_PACK_BUFFER,0);glPixelStorei(GL_PACK_ALIGNMENT,1);glPixelStorei(GL_PACK_ROW_LENGTH,0);glPixelStorei(GL_PACK_SKIP_ROWS,0);glPixelStorei(GL_PACK_SKIP_PIXELS,0);glGetTexImage(GL_TEXTURE_2D,0,GL_RGBA,GL_UNSIGNED_BYTE,out.data());require(glGetError()==GL_NO_ERROR,"test readback");return out;}
void compareBytes(const std::vector<uint8_t>& a,const std::vector<uint8_t>& b,int tolerance,const char* label){require(a.size()==b.size(),"bytes size");for(size_t i=0;i<a.size();++i){int d=std::abs(int(a[i])-int(b[i]));maximum=std::max(maximum,d);++checked;if(d>tolerance){std::fprintf(stderr,"label=%s byte=%zu CPU=%u GPU=%u error=%d tolerance=%d\n",label,i,unsigned(b[i]),unsigned(a[i]),d,tolerance);require(false,"pixel mismatch");}}}
Layer quad(int asset,double x,double y,double width,double height){Layer l;l.asset=asset;l.x=x;l.y=y;l.width=width;l.height=height;l.alpha=.71;l.color={.81,.67,.93};return l;}
Scene sceneFor(bool mesh,const std::vector<Effect>& effects){Scene s;s.width=96;s.height=72;s.clearcolor={.09,.17,.29,1};
 s.layers={quad(1,24.13,27.27,31.71,29.19),quad(0,51.19,35.73,38.17,28.23),quad(1,69.13,41.37,17.23,21.17)};
 s.layers[0].scaleX=-1.13;s.layers[0].scaleY=.87;s.layers[2].scaleX=.93;s.layers[2].scaleY=1.17;
 if(mesh){s.puppets={model()};s.layers[1].puppet=0;s.layers[0].angle=17;s.layers[2].angle=-13;}
 else{s.layers[1].scaleX=-.91;s.layers[1].scaleY=1.23;}
 s.layers[1].effects=effects;return s;
}
void caseRun(GpuRenderer& target,QuadRenderer& renderer,EffectChain& chain,const std::vector<GLuint>& textures,const std::vector<const Canvas*>& assets,const std::vector<Effect>& effects,bool mesh,bool fallback,double time,const char* label,int assetIndex=0){
 std::string error;auto scene=sceneFor(mesh,effects);scene.layers[1].asset=assetIndex;PreparedScene p;require(prepare(p,scene,assets,320,180,time,error,PrepareTarget::Gpu),error);
 unsigned passes=0;for(const auto&e:effects)passes+=e.type=="blurprecise3"?2:1;
 const unsigned expectedGPU=fallback?0:passes,expectedCPU=fallback?1:0;
 // Direct chain asserts source-sized output and all-channel texture gold first.
 chain.begin_frame();GLuint result=0;require(chain.render(p.layers[1],time,textures,assets,result,error),error);
 require(chain.gpu_passes()==expectedGPU&&chain.cpu_layers()==expectedCPU,"direct chain path counters");
 const auto& focus=*assets[size_t(assetIndex)];const auto gold=goldFilter(focus,p.layers[1],time,assets);bool onlyBlur=std::all_of(effects.begin(),effects.end(),[](const Effect&e){return e.type=="blurprecise3";});
 compareBytes(readTexture(result,focus.width,focus.height),gold.pixels,(fallback||onlyBlur)?0:2,"direct chain");
 // Same prepared geometry/state: independently filtered assets, effects cleared
 // only in gold. Canonical draw body above is copied from reviewed fixture v2.
 std::vector<Canvas> filtered;for(const auto&l:p.layers)filtered.push_back(goldFilter(*assets[size_t(l.asset)],l,time,assets));
 std::vector<const Canvas*> goldAssets;for(const auto& c:filtered)goldAssets.push_back(&c);
 auto goldPrepared=p;for(size_t i=0;i<goldPrepared.layers.size();++i){goldPrepared.layers[i].asset=int(i);goldPrepared.layers[i].effects.clear();}
 Canvas expected(320,180);require(canonical(expected,goldPrepared,goldAssets,error),error);
 Canvas normalized(320,180);require(render(normalized,scene,assets,time,error),error);
 compareBytes(normalized.pixels,expected.pixels,0,"normalized CPU vs independent filtered same-state gold");
 require(target.begin_frame({++frames,320,180,0}),"begin scene");glEnable(GL_RASTERIZER_DISCARD);glEnable(GL_STENCIL_TEST);glStencilFunc(GL_NEVER,0,~0u);glEnable(GL_COLOR_LOGIC_OP);glLogicOp(GL_CLEAR);glPolygonMode(GL_FRONT_AND_BACK,GL_LINE);glColorMask(GL_FALSE,GL_FALSE,GL_FALSE,GL_FALSE);
 require(renderer.draw(p,target.framebuffer(),error),error);
 require(renderer.last_gpu_effect_passes()==expectedGPU&&renderer.last_cpu_effect_layers()==expectedCPU,"renderer exact effect counters");
 if(mesh)require(std::string(renderer.last_path())=="mesh-composite"&&renderer.last_composition_batches()>=3,"ordered overlapping mesh batches");
 require(target.read_frame(),"read scene");std::vector<uint8_t> first(target.pixels(),target.pixels()+320*180*4);
 std::vector<uint8_t> mask(mesh?edgeMask(p):std::vector<uint8_t>(320*180));size_t skipped=std::count(mask.begin(),mask.end(),uint8_t(1));require(skipped<=mask.size()/10,"fixed10percent edge cap");excluded+=skipped;
 int localMax=0;for(size_t i=0;i<first.size();++i){if(mask[i/4])continue;int d=std::abs(int(first[i])-int(expected.pixels[i]));localMax=std::max(localMax,d);maximum=std::max(maximum,d);++checked;if(d>2){std::fprintf(stderr,"case=%s mesh=%d byte=%zu CPU=%u GPU=%u error=%d\n",label,int(mesh),i,unsigned(expected.pixels[i]),unsigned(first[i]),d);require(false,"full RGBA scene tolerance2");}}
 // Actual prepared wire round-trip must preserve GPU bytes exactly, no masks.
 std::vector<uint8_t> wire;require(liveshell_prepared::encode_scene(p,assets.size(),wire,error),error);PreparedScene decoded;require(liveshell_prepared::decode_scene(wire.data(),wire.size(),assets.size(),decoded,error),error);
 require(target.begin_frame({++frames,320,180,0})&&renderer.draw(decoded,target.framebuffer(),error),error);require(renderer.last_gpu_effect_passes()==expectedGPU&&renderer.last_cpu_effect_layers()==expectedCPU,"decoded counters");require(target.read_frame(),"read decoded");compareBytes(std::vector<uint8_t>(target.pixels(),target.pixels()+first.size()),first,0,"prepared roundtrip GPU exact");
 std::printf("integrated_blur case=%s mesh=%d fallback=%d gpu_passes=%u cpu_layers=%u excluded=%zu percent=%.8f max_scene=%d wire_gpu_exact=1\n",label,int(mesh),int(fallback),expectedGPU,expectedCPU,skipped,100.*double(skipped)/mask.size(),localMax);++cases;
}
int main(){
 Canvas a=pattern(19,13,11),b=pattern(11,7,23);const std::vector<const Canvas*> assets{&a,&b};const auto aa=a.pixels,bb=b.pixels;
 GpuRenderer target;QuadRenderer renderer;EffectChain chain;std::string error;require(target.begin_frame({++frames,320,180,0}),"context");require(renderer.initialize(assets,error),error);
 const std::vector<GLuint> textures{upload(a),upload(b)};
 Effect blur;blur.type="blurprecise3";Effect opacity;opacity.type="opacity";opacity.alpha=.63;
 Effect wave;wave.type="waterwaves";wave.water.speed=-.47;wave.water.scale=1.3;wave.water.strength=.006;wave.water.exponent=1;wave.water.direction=.27;
 const std::vector<std::vector<Effect>> chains{{blur},{blur,blur},{opacity,blur},{blur,opacity},{wave,blur},{blur,wave},{opacity,blur,wave,blur},{blur,wave,blur,opacity,blur}};
 unsigned index=0;for(const auto& e:chains){for(bool mesh:{false,true})caseRun(target,renderer,chain,textures,assets,e,mesh,false,.375,("ordinary"+std::to_string(index)).c_str(),int(index%2));++index;}
 auto extreme=wave;extreme.water.exponent=.37;require(!EffectChain::float_candidate(extreme,.375,19,13,assets),"water fallback is forced");
 for(const auto&e:std::vector<std::vector<Effect>>{{extreme,blur},{blur,extreme},{blur,extreme,blur,opacity,blur}})caseRun(target,renderer,chain,textures,assets,e,true,true,.375,"whole-chain-water-fallback");
 Effect huge;huge.type="pulse";huge.tintlow={1e8,1e8,1e8};huge.tinthigh=huge.tintlow;require(!liveshell_gpu_scene::PulsePass::float_candidate(huge,.375,19,13),"pulse fallback forced");
 caseRun(target,renderer,chain,textures,assets,{blur,huge,blur},false,true,.375,"whole-chain-pulse-fallback");
 // Unsupported new controls reject before any actual draw and leave output.
 PreparedScene good;require(prepare(good,sceneFor(false,{blur}),assets,320,180,0,error,PrepareTarget::Gpu),error);
 for(unsigned kind=0;kind<5;++kind){auto bad=good;auto&e=bad.layers[1].effects[0];if(kind==0)e.alpha=.5;if(kind==1)e.ratio=2;if(kind==2)e.mask=0;if(kind==3)e.water.scale=2;if(kind==4)e.speed=2;
  require(target.begin_frame({++frames,320,180,0}),"invalid frame");glClearColor(17/255.f,83/255.f,149/255.f,211/255.f);glClear(GL_COLOR_BUFFER_BIT);const auto before=draws;
  require(!QuadRenderer::supported(bad,assets.size(),error)&&!error.empty(),"bad fixed blur supported rejected");require(!renderer.draw(bad,target.framebuffer(),error)&&draws==before,"bad fixed blur before GL draw");require(target.read_frame(),"invalid output");for(size_t i=0;i<320*180*4;i+=4)require(target.pixels()[i]==17&&target.pixels()[i+1]==83&&target.pixels()[i+2]==149&&target.pixels()[i+3]==211,"invalid untouched framebuffer");
  std::vector<uint8_t> wire;require(!liveshell_prepared::encode_scene(bad,assets.size(),wire,error),"invalid prepared blur rejected");chain.begin_frame();GLuint result=99;require(!chain.render(bad.layers[1],0,textures,assets,result,error)&&draws==before&&chain.gpu_passes()==0&&chain.cpu_layers()==0,"invalid direct chain before draw");
 }
 require(a.pixels==aa&&b.pixels==bb,"immutable borrowed CPU assets");compareBytes(readTexture(textures[0],19,13),aa,0,"immutable GPU source");compareBytes(readTexture(textures[1],11,7),bb,0,"immutable second GPU source");
 require(chain.cleanup(error)&&chain.cleanup(error),"chain cleanup idempotent");require(renderer.cleanup()&&renderer.cleanup(),"renderer cleanup idempotent");glDeleteTextures(GLsizei(textures.size()),textures.data());require(target.cleanup(),"context cleanup");
 std::printf("PASS integrated_cases=%u checked_channels=%zu edge_pixels_excluded=%zu max_channel_error=%d actual_draws=%u hidden_rgb_exclusions=0\n",cases,checked,excluded,maximum,draws);
}
