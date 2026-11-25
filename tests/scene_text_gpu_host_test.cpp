// Actual production text prepare -> LSPS -> EGL. Independent metric/quad pixel oracle.
#include "../tools/gpu/frame_renderer.hpp"
#include "../tools/gpu/scene_quad_renderer.hpp"
#include "../src/liveshell_prepared_scene.hpp"
#include <fstream>
#include <iostream>
#include <cstdlib>
using namespace liveshell_layers;
namespace {
unsigned frames=0;size_t checked=0,excluded=0,protectedPixels=0;int maximum=0;
void need(bool ok,const std::string& why){if(!ok){std::cerr<<"text_gpu FAIL "<<why<<'\n';std::exit(1);}}
struct Point{double x,y;};
struct Quad{std::array<Point,4> p;double u0,v0,u1,v1;size_t layer;};
Point turn(Point p,double degrees){const double r=degrees*std::acos(-1.)/180,c=std::cos(r),s=std::sin(r);return {p.x*c-p.y*s,p.x*s+p.y*c};}
// Tests use at most one uniform-scale parent. This directly transforms points,
// independently of production Node compose/world decomposition.
Point screen(Point p,const Layer& l,const Scene& s,int w,int h){
 p={p.x*l.scaleX,p.y*l.scaleY};p=turn(p,l.angle);p.x+=l.x;p.y+=l.y;
 if(l.node>=0){const auto& n=s.nodes.at(size_t(l.node));need(n.parent==-1&&n.scaleX==n.scaleY,"reference parent contract");p={p.x*n.scaleX,p.y*n.scaleY};p=turn(p,n.angle);p.x+=n.x;p.y+=n.y;}
 p.x-=s.cameraX;p.y-=s.cameraY;p=turn(p,-s.cameraAngle);
 return {p.x*w/s.width,(s.height-p.y)*h/s.height};
}
// Derive origins from total advance, line metrics, and authored alignment;
// never call text::layout, prepare, or consume prepared geometry here.
std::vector<Quad> quads(const Scene& s,int w,int h){
 std::vector<Quad> out;
 for(size_t at=0;at<s.layers.size();++at){const auto& l=s.layers[at];if(!l.visible||l.alpha<=0)continue;const auto& f=s.fonts.at(size_t(l.font));
  double total=0;for(unsigned char c:l.text){auto i=std::find_if(f.glyphs.begin(),f.glyphs.end(),[&](const auto& g){return g.code==c;});need(i!=f.glyphs.end(),"reference missing glyph");total+=i->advance;}
  const double scale=l.fontSizePx/f.em,ax=l.textHorizontal==liveshell_text::Horizontal::Left?0:l.textHorizontal==liveshell_text::Horizontal::Center?.5:1;
  const double ay=l.textVertical==liveshell_text::Vertical::Top?0:l.textVertical==liveshell_text::Vertical::Center?.5:1;
  double pen=-l.width/2+l.textPadding+ax*(l.width-2*l.textPadding-total*scale);
  const double baseline=l.height/2-l.textPadding-ay*(l.height-2*l.textPadding-(f.ascent+f.descent)*scale)-f.ascent*scale;
  for(unsigned char c:l.text){const auto& g=*std::find_if(f.glyphs.begin(),f.glyphs.end(),[&](const auto& glyph){return glyph.code==c;});
   if(g.width&&g.height){const double left=pen+g.bearingX*scale,top=baseline+g.bearingY*scale,right=left+g.width*scale,bottom=top-g.height*scale;
    Quad q{{screen({left,bottom},l,s,w,h),screen({right,bottom},l,s,w,h),screen({right,top},l,s,w,h),screen({left,top},l,s,w,h)},double(g.x)/f.atlasWidth,double(g.y)/f.atlasHeight,double(g.x+g.width)/f.atlasWidth,double(g.y+g.height)/f.atlasHeight,at};out.push_back(q);}
   pen+=g.advance*scale;
  }
 }return out;
}
double distance(Point p,Point a,Point b){const double dx=b.x-a.x,dy=b.y-a.y,n=dx*dx+dy*dy,t=n?std::clamp(((p.x-a.x)*dx+(p.y-a.y)*dy)/n,0.,1.):0;return std::hypot(p.x-a.x-t*dx,p.y-a.y-t*dy);}
bool coordinates(const Quad& q,Point p,double& a,double& b){const double xx=q.p[1].x-q.p[0].x,xy=q.p[1].y-q.p[0].y,yx=q.p[3].x-q.p[0].x,yy=q.p[3].y-q.p[0].y,d=xx*yy-xy*yx;need(std::abs(d)>1e-12,"reference nondegenerate quad");const double dx=p.x-q.p[0].x,dy=p.y-q.p[0].y;a=(dx*yy-dy*yx)/d;b=(xx*dy-xy*dx)/d;return a>=0&&a<1&&b>=0&&b<1;}
uint8_t quantize(double x){return uint8_t(std::floor(std::clamp(x,0.,1.)*255+.5));}
std::array<double,4> sample(const Canvas& c,double u,double v){
 const double x=std::clamp(u,0.,1.)*c.width-.5,y=std::clamp(v,0.,1.)*c.height-.5;const int ix=int(std::floor(x)),iy=int(std::floor(y));const double fx=x-ix,fy=y-iy;std::array<double,4> out{};
 for(int j=0;j<2;j++)for(int i=0;i<2;i++){const double weight=(i?fx:1-fx)*(j?fy:1-fy);const size_t at=(size_t(std::clamp(iy+j,0,c.height-1))*c.width+std::clamp(ix+i,0,c.width-1))*4;for(int k=0;k<4;k++)out[k]+=weight*c.pixels[at+k]/255.;}return out;
}
Canvas reference(const Scene& s,const std::vector<const Canvas*>& assets,int w,int h,const std::vector<Quad>& qs,bool reverse=false,bool dropShadow=false){
 Canvas out(w,h);for(size_t i=0;i<out.pixels.size();i++)out.pixels[i]=quantize(s.clearcolor[i%4]);
 for(size_t index=0;index<qs.size();index++){const auto& q=qs[reverse?qs.size()-1-index:index];if(dropShadow&&q.layer==0)continue;const auto& l=s.layers[q.layer];const auto& atlas=*assets[size_t(l.asset)];
  double minx=q.p[0].x,maxx=minx,miny=q.p[0].y,maxy=miny;for(auto p:q.p){minx=std::min(minx,p.x);maxx=std::max(maxx,p.x);miny=std::min(miny,p.y);maxy=std::max(maxy,p.y);}
  for(int y=std::max(0,int(std::floor(miny)));y<std::min(h,int(std::ceil(maxy)));y++)for(int x=std::max(0,int(std::floor(minx)));x<std::min(w,int(std::ceil(maxx)));x++){
   double a=0,b=0;if(!coordinates(q,{x+.5,y+.5},a,b))continue;auto src=sample(atlas,q.u0+a*(q.u1-q.u0),q.v1+b*(q.v0-q.v1));const double alpha=std::clamp(src[3]*l.alpha,0.,1.),fade=l.blend=="lighter"?1:1-alpha;const size_t at=(size_t(y)*w+x)*4;
   // All authored clears opaque; both tested blend operations preserve A=1.
   for(int k=0;k<3;k++)out.pixels[at+k]=quantize(std::clamp(src[k]*l.color[k],0.,1.)*alpha+out.pixels[at+k]/255.*fade);out.pixels[at+3]=255;
  }
 }return out;
}
void load(const std::string& prefix,int asset,Font& f,Canvas& c){
 std::ifstream m(prefix+".metrics");size_t count=0;m>>f.atlasWidth>>f.atlasHeight>>f.em>>f.ascent>>f.descent>>count;need(bool(m)&&count==95,"metric header");f.asset=asset;
 for(size_t i=0;i<count;i++){liveshell_text::Glyph g;m>>g.code>>g.x>>g.y>>g.width>>g.height>>g.bearingX>>g.bearingY>>g.advance;need(bool(m),"glyph metrics");f.glyphs.push_back(g);}std::string extra;need(!(m>>extra),"metric trailing data");
 c=Canvas(f.atlasWidth,f.atlasHeight);std::ifstream raw(prefix+".rgba",std::ios::binary);raw.read(reinterpret_cast<char*>(c.pixels.data()),std::streamsize(c.pixels.size()));need(size_t(raw.gcount())==c.pixels.size()&&raw.peek()==EOF,"atlas exact bytes");
}
void geometryCheck(const PreparedScene& p,const std::vector<Quad>& qs){
 for(size_t at=0;at<p.layers.size();at++){const auto& l=p.layers[at];need(l.font==-1&&l.text.empty()&&l.puppet==0,"prepared source fields erased");const auto& m=p.geometry[at];size_t n=0;for(const auto& q:qs)if(q.layer==at){for(int k=0;k<4;k++){need(n*4+size_t(k)<m.vertices.size(),"geometry count");const auto& v=m.vertices[n*4+size_t(k)];const double u=k==0||k==3?q.u0:q.u1,vv=k<2?q.v1:q.v0;need(std::abs(v.x-q.p[k].x)<1e-8&&std::abs(v.y-q.p[k].y)<1e-8&&std::abs(v.u-u)<1e-12&&std::abs(v.v-vv)<1e-12,"independent XYUV geometry");}const size_t base=n*4;for(size_t k=0;k<6;k++)need(m.indices.at(n*6+k)==base+std::array<unsigned,6>{0,1,2,0,2,3}[k],"independent indices");n++;}need(m.vertices.size()==n*4&&m.indices.size()==n*6,"exact geometry size");}
}
void poison(){glEnable(GL_CULL_FACE);glCullFace(GL_FRONT_AND_BACK);glEnable(GL_SCISSOR_TEST);glScissor(0,0,1,1);glEnable(GL_DEPTH_TEST);glEnable(GL_STENCIL_TEST);glEnable(GL_RASTERIZER_DISCARD);glEnable(GL_DITHER);glEnable(GL_BLEND);glBlendFunc(GL_ZERO,GL_ZERO);glColorMask(GL_FALSE,GL_FALSE,GL_FALSE,GL_FALSE);}
void run(liveshell_frame::GpuRenderer& target,liveshell_gpu_scene::QuadRenderer& gpu,const Scene& s,const std::vector<const Canvas*>& assets,int w,int h,const char* label,bool discriminate=false){
 std::string error;PreparedScene p,decoded;auto qs=quads(s,w,h);auto gold=reference(s,assets,w,h,qs);need(prepare(p,s,assets,w,h,0,error,PrepareTarget::Gpu),error);geometryCheck(p,qs);
 std::vector<uint8_t> wire,again;need(liveshell_prepared::encode_scene(p,2,wire,error),error);need(liveshell_prepared::decode_scene(wire.data(),wire.size(),2,decoded,error),error);geometryCheck(decoded,qs);need(liveshell_prepared::encode_scene(decoded,2,again,error)&&again==wire,"canonical codec roundtrip");
 need(target.begin_frame({++frames,uint16_t(w),uint16_t(h),0}),"actual EGL begin");poison();need(gpu.draw(decoded,target.framebuffer(),error),error);need(std::string(gpu.last_path())=="mesh-composite","actual mesh composite path");need(target.read_frame(),"actual EGL read");need(glGetError()==GL_NO_ERROR,"GL errors");
 size_t mask=0,overlaps=0;int localMax=0;for(int y=0;y<h;y++)for(int x=0;x<w;x++){bool edge=false;unsigned interior=0;for(const auto& q:qs){const Point pt{x+.5,y+.5};double a=0,b=0;const bool in=coordinates(q,pt,a,b);double d=1e30;for(int k=0;k<4;k++)d=std::min(d,distance(pt,q.p[k],q.p[(k+1)%4]));edge|=d<=.125;if(in&&a>0&&a<1&&b>0&&b<1)interior++;}if(edge&&interior<2){mask++;continue;}if(interior>=2)overlaps++;const size_t at=(size_t(y)*w+x)*4;for(int k=0;k<4;k++){const int delta=std::abs(int(gold.pixels[at+k])-int(target.pixels()[at+k]));localMax=std::max(localMax,delta);if(delta>2){std::cerr<<label<<" pixel="<<x<<','<<y<<" channel="<<k<<" expected="<<unsigned(gold.pixels[at+k])<<" actual="<<unsigned(target.pixels()[at+k])<<" overlap="<<interior<<'\n';need(false,"strict full RGBA tolerance2");}}checked++;}
 need(mask*10<=size_t(w)*h,"edge exclusions exceed10percent");maximum=std::max(maximum,localMax);excluded+=mask;protectedPixels+=overlaps;
 if(discriminate){const auto rev=reference(s,assets,w,h,qs,true),noShadow=reference(s,assets,w,h,qs,false,true);size_t orderDiff=0,shadowDiff=0;for(size_t i=0;i<gold.pixels.size();i+=4){bool a=false,b=false;for(int k=0;k<4;k++){a|=std::abs(int(gold.pixels[i+k])-int(rev.pixels[i+k]))>4;b|=std::abs(int(gold.pixels[i+k])-int(noShadow.pixels[i+k]))>4;}orderDiff+=a;shadowDiff+=b;}need(orderDiff>100&&shadowDiff>100,"fixture must discriminate draw order and dropped shadow");std::cout<<"discriminator order_pixels="<<orderDiff<<" shadow_pixels="<<shadowDiff<<'\n';}
 need(liveshell_prepared::encode_scene(decoded,2,again,error)&&again==wire,"GPU input immutable");std::cout<<"case="<<label<<" size="<<w<<'x'<<h<<" quads="<<qs.size()<<" edge_excluded="<<mask<<" protected_overlap="<<overlaps<<" max="<<localMax<<'\n';
}

void copyBackgroundText(liveshell_frame::GpuRenderer& target){
 constexpr int w=320,h=180,centerX=w/2,centerY=h/2,boxW=24,boxH=16;
 using Pixel=std::array<uint8_t,4>;
 constexpr Pixel glyphA{240,35,70,255},glyphB{18,215,160,144},poisonAtlas{255,0,255,255};
 const auto set=[](Canvas& canvas,int x,int y,const Pixel& pixel){
  const size_t at=(size_t(y)*canvas.width+x)*4;
  std::copy(pixel.begin(),pixel.end(),canvas.pixels.begin()+at);
 };
 Canvas backdrop(w,h),atlas(boxW,8);
 for(int y=0;y<h;++y)for(int x=0;x<w;++x)
  set(backdrop,x,y,{uint8_t(30+11*(x%13)),uint8_t(45+8*(y%17)),uint8_t(195-5*((x+y)%19)),255});
 for(int y=0;y<atlas.height;++y)for(int x=0;x<atlas.width;++x){
  const bool inkRow=y>=2&&y<6;
  set(atlas,x,y,inkRow&&x>=2&&x<6?glyphA:inkRow&&x>=14&&x<18?glyphB:poisonAtlas);
 }
 Font font;
 font.asset=1; font.atlasWidth=atlas.width; font.atlasHeight=atlas.height;
 font.em=8; font.ascent=4; font.descent=4;
 font.glyphs={{'A',2,2,4,4,0,2,8},{'B',14,2,4,4,0,2,8}};
 Scene scene;
 scene.width=w; scene.height=h; scene.fonts={font};
 Layer base;
 base.asset=0; base.x=centerX; base.y=centerY; base.width=w; base.height=h;
 Layer label=base;
 label.asset=1; label.font=0; label.fontSizePx=8; label.width=boxW; label.height=boxH;
 label.angle=90; label.alpha=.72; label.color={.58,.77,.64};
 Effect opacity;
 opacity.type="opacity"; opacity.alpha=.61;
 label.effects={opacity};
 scene.layers={base,label};
 const std::vector<const Canvas*> assets{&backdrop,&atlas};
 const auto atlasBefore=atlas.pixels,backdropBefore=backdrop.pixels;
 std::string error;
 liveshell_gpu_scene::QuadRenderer gpu;
 need(gpu.initialize(assets,error),error);
 Canvas cpu(w,h);
 std::vector<uint8_t> withoutCopy,firstCopy;
 for(int variant=0;variant<3;++variant){
  const bool copy=variant!=0,changed=variant==2;
  auto& text=scene.layers[1];
  text.text=changed?"BA":"A";
  text.copyBackground=copy;
  need(render(cpu,scene,assets,0,error),error);
  PreparedScene prepared,decoded;
  std::vector<uint8_t> wire,again;
  need(prepare(prepared,scene,assets,w,h,0,error,PrepareTarget::Gpu),error);
  need(liveshell_prepared::encode_scene(prepared,assets.size(),wire,error),error);
  need(liveshell_prepared::decode_scene(wire.data(),wire.size(),assets.size(),decoded,error),error);
  const auto& raster=decoded.layers.at(1);
  need(raster.rasterText&&raster.copyBackground==copy&&raster.text.empty()&&raster.font==-1&&
       decoded.geometry.at(1).indices.size()==(changed?12u:6u),"Copy Background prepared text flags and glyph geometry");
  need(target.begin_frame({++frames,w,h,0}),"Copy Background EGL begin");
  poison();
  need(gpu.draw(decoded,target.framebuffer(),error),error);
  need(gpu.last_gpu_effect_passes()==1&&gpu.last_cpu_effect_layers()==0,"Copy Background GPU opacity pass");
  need(target.read_frame()&&glGetError()==GL_NO_ERROR,"Copy Background EGL read");
  need(liveshell_prepared::encode_scene(decoded,assets.size(),again,error)&&again==wire,"Copy Background canonical immutable wire");

  size_t effectPixels=0,changedPixels=0;
  int localMax=0;
  for(int y=0;y<h;++y)for(int x=0;x<w;++x){
   const size_t at=(size_t(y)*w+x)*4;
   // The quarter turn maps output pixel centers to label texel centers.
   const int u=boxW/2-1-(y-centerY),v=boxH/2+(x-centerX);
   const bool inBox=u>=0&&u<boxW&&v>=0&&v<boxH;
   Pixel glyph{};
   if(v>=6&&v<10){
    if(changed&&u>=4&&u<8)glyph=glyphB;
    const int aStart=changed?12:8;
    if(u>=aStart&&u<aStart+4)glyph=glyphA;
   }
   bool effectDifference=false,stringDifference=false;
   const double glyphAlpha=glyph[3]/255.;
   const double inputAlpha=copy?1:glyphAlpha;
   const double outputAlpha=std::lround(inputAlpha*255*opacity.alpha)*label.alpha/255;
   for(int k=0;k<4;++k){
    const uint8_t behind=backdrop.pixels[at+k];
    uint8_t expected=behind;
    if(inBox&&k<3){
     const double source=copy?std::lround(glyph[k]*glyphAlpha+behind*(1-glyphAlpha)):glyph[k];
     expected=uint8_t(std::lround(source*label.color[k]*outputAlpha+behind*(1-outputAlpha)));
    }
    const int cpuDelta=std::abs(int(cpu.pixels[at+k])-expected);
    const int gpuDelta=std::abs(int(target.pixels()[at+k])-expected);
    localMax=std::max({localMax,cpuDelta,gpuDelta});
    if(cpuDelta>2||gpuDelta>2){
     std::cerr<<"Copy Background variant="<<variant<<" pixel="<<x<<','<<y<<" channel="<<k<<
        " expected="<<unsigned(expected)<<" CPU="<<unsigned(cpu.pixels[at+k])<<
        " GPU="<<unsigned(target.pixels()[at+k])<<'\n';
     need(false,"rotated glyph source and backdrop RGBA oracle");
    }
    if(copy)effectDifference|=std::abs(int(cpu.pixels[at+k])-withoutCopy[at+k])>5;
    if(changed)stringDifference|=std::abs(int(cpu.pixels[at+k])-firstCopy[at+k])>5;
   }
   effectPixels+=effectDifference;
   changedPixels+=stringDifference;
  }
  if(!copy)withoutCopy=cpu.pixels;
  if(copy&&!changed)firstCopy=cpu.pixels;
  if(copy)need(effectPixels>200,"Copy Background changes clear areas inside the glyph box");
  if(changed)need(changedPixels>=32,"changing text changes the copied result");
  checked+=w*h;
  maximum=std::max(maximum,localMax);
  std::cout<<"case=rotated-raster-text copy="<<copy<<" text="<<text.text<<" effect_pixels="<<effectPixels<<
      " changed_pixels="<<changedPixels<<" max="<<localMax<<'\n';
 }
 need(atlas.pixels==atlasBefore&&backdrop.pixels==backdropBefore,"Copy Background assets immutable");
 need(gpu.cleanup(),"Copy Background renderer cleanup");
}
}
int main(int argc,char** argv){
 need(argc==3,"usage: test Cambria-prefix Monofur-prefix");Font a,b;Canvas ca,cb;load(argv[1],0,a,ca);load(argv[2],1,b,cb);const auto originalA=ca.pixels,originalB=cb.pixels;const std::vector<const Canvas*> assets{&ca,&cb};
 Scene s;s.width=640;s.height=360;s.clearcolor={.047,.09,.133,1};s.fonts={a,b};Layer l;l.font=0;l.asset=0;l.text="Atlas09 Wj";l.width=500;l.height=110;l.fontSizePx=56;l.x=320;l.y=180;l.alpha=.73;l.color={.86,.51,.22};s.layers={l};
 liveshell_frame::GpuRenderer target;liveshell_gpu_scene::QuadRenderer gpu;std::string error;need(target.begin_frame({1,640,360,0}),"context init");need(gpu.initialize(assets,error),error);
 run(target,gpu,s,assets,640,360,"baseline");s.layers[0].text="";run(target,gpu,s,assets,640,360,"empty");s.layers[0].text="A09";run(target,gpu,s,assets,640,360,"empty-to-nonempty");
 s.layers[0].text.assign(128,'A');s.layers[0].fontSizePx=5;s.layers[0].width=620;run(target,gpu,s,assets,640,360,"128-char-bound");
 s.layers[0]=l;Layer front=l;front.font=1;front.asset=1;front.text="Atlas09 Wj";front.x+=7;front.y+=3;front.color={.31,.78,.92};front.alpha=.61;s.layers={l,front};run(target,gpu,s,assets,640,360,"multifont-shadow-overlap",true);
 s.layers[1].blend="lighter";run(target,gpu,s,assets,640,360,"mixed-lighter-overlap",true);s.layers[0].blend="lighter";run(target,gpu,s,assets,640,360,"all-lighter");
 s.layers={l};s.layers[0].x=35;s.layers[0].y=345;s.layers[0].angle=27;s.layers[0].scaleX=-1.13;s.layers[0].scaleY=.87;run(target,gpu,s,assets,640,360,"mirror-rotate-clipped");
 s.layers={l,front};s.nodes.resize(1);s.nodes[0].x=100;s.nodes[0].y=70;s.nodes[0].angle=17;s.nodes[0].scaleX=s.nodes[0].scaleY=1.1;for(auto& layer:s.layers){layer.node=0;layer.x=190;layer.y=80;layer.angle=-9;}s.layers[1].x+=6;s.layers[1].y+=4;s.cameraX=12;s.cameraY=-8;s.cameraAngle=-13;run(target,gpu,s,assets,640,360,"parent-camera-color-alpha",true);
 run(target,gpu,s,assets,1920,1080,"FHD-parent-camera");
 // Inclusive bounds and invalid prepare output preservation; no GPU draw on failure.
 PreparedScene p;need(prepare(p,s,assets,640,360,0,error,PrepareTarget::Gpu),error);std::vector<uint8_t> before,after;need(liveshell_prepared::encode_scene(p,2,before,error),error);s.layers[0].text.assign(129,'A');need(!prepare(p,s,assets,640,360,0,error,PrepareTarget::Gpu),"129 chars rejected");need(liveshell_prepared::encode_scene(p,2,after,error)&&before==after,"invalid prepare preserves output");
 copyBackgroundText(target);
 need(ca.pixels==originalA&&cb.pixels==originalB,"atlas immutable");need(protectedPixels>1000,"meaningful protected overlap coverage");need(gpu.cleanup()&&gpu.cleanup(),"renderer cleanup idempotent");need(target.cleanup()&&target.cleanup(),"context cleanup idempotent");std::cout<<"text_gpu PASS frames="<<frames<<" checked_pixels="<<checked<<" edge_excluded="<<excluded<<" protected_overlap="<<protectedPixels<<" max_delta="<<maximum<<" fullRGBA_tolerance=2 edge_radius=.125 cap_percent=10 host_only=1\n";
}
