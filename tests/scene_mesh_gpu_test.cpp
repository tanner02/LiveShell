// Actual EGL planar puppet triangles against the public CPU scene oracle.
#include "../tools/gpu/frame_renderer.hpp"
#include "../src/liveshell_prepared_scene.hpp"
namespace {
unsigned floatTargetAllocations=0,coverageTargetAllocations=0;
void trackedTexImage2D(GLenum target,GLint level,GLint internalFormat,GLsizei width,GLsizei height,
                      GLint border,GLenum format,GLenum type,const void* pixels) {
 if(width>0&&height>0){
  if(internalFormat==GL_RGBA16F||internalFormat==GL_RGBA32F)++floatTargetAllocations;
  if(internalFormat==GL_R8)++coverageTargetAllocations;
 }
 glTexImage2D(target,level,internalFormat,width,height,border,format,type,pixels);
}
}
// Observe allocation requests without adding a production inspection API or
// changing the GL calls. FrameRenderer itself only allocates RGBA8 storage.
#define glTexImage2D trackedTexImage2D
#include "../tools/gpu/scene_quad_renderer.hpp"
#undef glTexImage2D
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <sstream>

using namespace liveshell_layers;
using liveshell_gpu_scene::QuadRenderer;
using liveshell_frame::GpuRenderer;
namespace {
unsigned frames=0;
size_t checked=0,excluded=0,overlapChecked=0;
void require(bool condition,const std::string& why) {
 if(!condition){std::fprintf(stderr,"scene_mesh: %s\n",why.c_str());std::abort();}
}
Canvas image(int w,int h,int seed) {
 Canvas c(w,h);
 for(int y=0;y<h;++y)for(int x=0;x<w;++x){const size_t i=(size_t(y)*w+x)*4;
  c.pixels[i]=uint8_t(31+(x*17+seed*13)%157);
  c.pixels[i+1]=uint8_t(19+(y*23+seed*31)%179);
  c.pixels[i+2]=uint8_t(37+(x*7+y*11+seed*19)%139);
  c.pixels[i+3]=uint8_t(73+(x*3+y*5+seed*7)%137);
 }return c;
}
Layer layer(double x,double y,int asset=0) {
 Layer l;l.x=x;l.y=y;l.width=38;l.height=28;l.asset=asset;
 l.alpha=.57;l.color={.43,.81,.67};return l;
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
Scene fixture(bool overlap=true) {
 Scene s;s.width=96;s.height=72;s.clearcolor={.09,.17,.29,1};s.puppets={model(overlap)};
 s.layers={layer(35,32,1),layer(48,36),layer(59,39,2)};s.layers[1].puppet=0;
 s.layers[0].width=51;s.layers[0].height=35;s.layers[2].width=19;s.layers[2].height=31;
 s.layers[2].alpha=.43;return s;
}
// Segment distance is measured in OUTPUT pixels. Never exclude a pixel
// strictly inside two triangles: overlap interiors are essential assertions.
double distance(double x,double y,const liveshell_mesh2d::Vertex& a,const liveshell_mesh2d::Vertex& b) {
 const double dx=b.x-a.x,dy=b.y-a.y,n=dx*dx+dy*dy;
 const double t=n==0?0:std::clamp(((x-a.x)*dx+(y-a.y)*dy)/n,0.,1.);
 return std::hypot(x-a.x-t*dx,y-a.y-t*dy);
}
double cross(const liveshell_mesh2d::Vertex& a,const liveshell_mesh2d::Vertex& b,double x,double y) {
 return (b.x-a.x)*(y-a.y)-(b.y-a.y)*(x-a.x);
}
std::vector<liveshell_mesh2d::Mesh> coverage(const PreparedScene& p) {
 auto meshes=p.geometry;
 for(size_t i=0;i<p.layers.size();++i){const auto& l=p.layers[i];
  if(!l.visible||l.alpha<=0||std::abs(l.scaleX)<1e-12||std::abs(l.scaleY)<1e-12){meshes[i]={};continue;}
  if(l.puppet>=0)continue;
  const double a=l.angle*detail::pi/180,c=std::cos(a),s=std::sin(a);
  for(const auto& uv:std::vector<std::array<double,2>>{{0,0},{1,0},{1,1},{0,1}}){
   const double x=(uv[0]-.5)*l.width*l.scaleX,y=(.5-uv[1])*l.height*l.scaleY;
   meshes[i].vertices.push_back({(l.x+x*c-y*s)*p.outputWidth/p.authoredWidth,
      (p.authoredHeight-l.y-x*s-y*c)*p.outputHeight/p.authoredHeight,uv[0],uv[1]});
  }meshes[i].indices={0,1,2,0,2,3};
 }return meshes;
}
bool edgePixel(const std::vector<liveshell_mesh2d::Mesh>& meshes,const std::vector<Layer>& layers,int x,int y,bool& overlap) {
 bool near=false;overlap=false;
 for(size_t at=0;at<meshes.size();++at){const auto& m=meshes[at];
  if(layers[at].puppet<0){
   // A quad's internal triangulation diagonal is not a coverage boundary.
   if(m.vertices.size()==4)for(size_t i=0;i<4;++i)near|=distance(x+.5,y+.5,m.vertices[i],m.vertices[(i+1)%4])<=.125;
   continue;
  }
  unsigned interiors=0;for(size_t i=0;i<m.indices.size();i+=3){
  const auto& a=m.vertices[m.indices[i]];const auto& b=m.vertices[m.indices[i+1]];const auto& c=m.vertices[m.indices[i+2]];
  if(std::abs(cross(a,b,c.x,c.y))<=1e-12)continue;
  const double d=std::min({distance(x+.5,y+.5,a,b),distance(x+.5,y+.5,b,c),distance(x+.5,y+.5,c,a)});
  const double ab=cross(a,b,x+.5,y+.5),bc=cross(b,c,x+.5,y+.5),ca=cross(c,a,x+.5,y+.5);
  if(d>.125&&((ab>0&&bc>0&&ca>0)||(ab<0&&bc<0&&ca<0)))++interiors;
  if(d<=.125)near=true;
 }overlap|=interiors>=2;}return near&&!overlap;
}
std::string snapshot(const PreparedScene& p) {
 std::ostringstream o;o.precision(17);
 o<<p.outputWidth<<','<<p.outputHeight<<','<<p.authoredWidth<<','<<p.authoredHeight<<','<<p.effectTime<<','<<p.scratchBytes<<','<<p.meshMaskNeeded;
 for(auto n:p.clearcolor)o<<','<<n;
 for(const auto& l:p.layers){o<<';'<<l.asset<<','<<l.node<<','<<l.puppet<<','<<l.x<<','<<l.y<<','<<l.width<<','<<l.height<<','<<l.scaleX<<','<<l.scaleY<<','<<l.angle<<','<<l.alpha<<','<<l.visible<<','<<l.blend;
  for(auto n:l.color)o<<','<<n;
  for(const auto& e:l.effects)o<<'/'<<e.type<<','<<e.alpha<<','<<e.mask<<','<<e.speed<<','<<e.phase<<','<<e.amount<<','<<e.power;
 }
 for(const auto& m:p.geometry){o<<'|'<<m.vertices.size()<<','<<m.indices.size();for(const auto& v:m.vertices)o<<'/'<<v.x<<','<<v.y<<','<<v.u<<','<<v.v;for(auto i:m.indices)o<<','<<i;}
 return o.str();
}
std::string inputSnapshot(const Scene& s) {
 PreparedScene p;p.layers=s.layers;p.authoredWidth=s.width;p.authoredHeight=s.height;p.clearcolor=s.clearcolor;
 std::ostringstream o;o.precision(17);o<<snapshot(p)<<','<<s.cameraX<<','<<s.cameraY<<','<<s.cameraAngle;
 for(const auto& n:s.nodes)o<<'/'<<n.parent<<','<<n.x<<','<<n.y<<','<<n.angle<<','<<n.scaleX<<','<<n.scaleY<<','<<n.visible;
 for(const auto& m:s.puppets){
  for(const auto& v:m.vertices){o<<'/'<<v.x<<','<<v.y<<','<<v.u<<','<<v.v;for(auto b:v.bones)o<<','<<b;for(auto w:v.weights)o<<','<<w;}
  for(auto i:m.indices)o<<','<<i;
  for(const auto& b:m.bones)o<<'/'<<b.parent<<','<<b.bind.a<<','<<b.bind.b<<','<<b.bind.c<<','<<b.bind.d<<','<<b.bind.tx<<','<<b.bind.ty;
  for(const auto& c:m.clips){o<<'/'<<c.id<<','<<c.name<<','<<c.mode<<','<<c.fps<<','<<c.frameCount;
   for(const auto& sample:c.samples)o<<'/'<<sample.x<<','<<sample.y<<','<<sample.angle<<','<<sample.scaleX<<','<<sample.scaleY;
  }
 }return o.str();
}
void poison() {
 glEnable(GL_CULL_FACE);glCullFace(GL_FRONT_AND_BACK);glEnable(GL_SCISSOR_TEST);glScissor(0,0,1,1);
 glEnable(GL_DEPTH_TEST);glEnable(GL_STENCIL_TEST);glEnable(GL_RASTERIZER_DISCARD);
 glEnable(GL_COLOR_LOGIC_OP);glLogicOp(GL_XOR);glEnable(GL_FRAMEBUFFER_SRGB);glEnable(GL_DITHER);
 glEnable(GL_BLEND);glBlendEquation(GL_FUNC_REVERSE_SUBTRACT);glBlendFunc(GL_ZERO,GL_ZERO);
 glColorMask(GL_FALSE,GL_TRUE,GL_FALSE,GL_FALSE);glPolygonMode(GL_FRONT_AND_BACK,GL_LINE);
 glViewport(3,5,7,9);glBindVertexArray(0);glBindBuffer(GL_ARRAY_BUFFER,0);
 glUseProgram(0);glActiveTexture(GL_TEXTURE7);
}
void compare(GpuRenderer& target,QuadRenderer& renderer,const Scene& s,const std::vector<const Canvas*>& assets,
             int w,int h,double time,const char* label,bool allowEdges=true,bool poisoned=false,
             bool throughWire=false) {
 PreparedScene p;Canvas cpu(w,h);std::string error;
 const auto originalInput=inputSnapshot(s);
 require(prepare(p,s,assets,w,h,time,error,PrepareTarget::Gpu),error);
 require(render(cpu,s,assets,time,error),error);
 if(throughWire){
  std::vector<uint8_t> bytes,roundtrip;
  require(liveshell_prepared::encode_scene(p,assets.size(),bytes,error),error);
  require(liveshell_prepared::decode_scene(bytes.data(),bytes.size(),assets.size(),p,error),error);
  require(liveshell_prepared::encode_scene(p,assets.size(),roundtrip,error),error);
  require(bytes==roundtrip,"prepared mesh and effect did not round-trip");
 }
 const auto before=snapshot(p);const auto edges=coverage(p);
 require(QuadRenderer::supported(p,assets.size(),error),std::string(label)+": "+error);
 require(target.begin_frame({++frames,uint16_t(w),uint16_t(h),0}),"begin frame");
 if(poisoned)poison();
 require(renderer.draw(p,target.framebuffer(),error),std::string(label)+": "+error);
 require(snapshot(p)==before,"draw mutated prepared geometry/layers");
 require(inputSnapshot(s)==originalInput,"prepare/render changed authored mesh, clip, or layer inputs");
 require(target.read_frame(),"read frame");size_t localExcluded=0,localOverlap=0;
 for(int y=0;y<h;++y)for(int x=0;x<w;++x){bool overlap=false;const bool edge=edgePixel(edges,p.layers,x,y,overlap);
  if(allowEdges&&edge){++localExcluded;continue;}
  if(overlap)++localOverlap;
  const size_t at=(size_t(y)*w+x)*4;
  for(int channel=0;channel<4;++channel)if(std::abs(int(cpu.pixels[at+channel])-int(target.pixels()[at+channel]))>2){
   std::fprintf(stderr,"%s %dx%d t=%.9g (%d,%d) c=%d CPU=%u GPU=%u overlap=%d\n",label,w,h,time,x,y,channel,cpu.pixels[at+channel],target.pixels()[at+channel],overlap);std::abort();
  }++checked;
 }
 require(localExcluded*20<=size_t(w)*h,"edge exclusions exceed 5% of frame");
 excluded+=localExcluded;overlapChecked+=localOverlap;
 std::printf("mesh_case=%s size=%dx%d time=%.6g edge_pixels_excluded=%zu overlap_pixels_checked=%zu\n",label,w,h,time,localExcluded,localOverlap);
}
void rejected(GpuRenderer& target,QuadRenderer& renderer,const PreparedScene& p,size_t count) {
 std::string error;require(target.begin_frame({++frames,320,180,0}),"negative frame");
 glDisable(GL_BLEND);glDisable(GL_SCISSOR_TEST);glColorMask(GL_TRUE,GL_TRUE,GL_TRUE,GL_TRUE);
 glClearColor(17/255.f,83/255.f,149/255.f,211/255.f);glClear(GL_COLOR_BUFFER_BIT);
 require(!QuadRenderer::supported(p,count,error)&&!error.empty(),"preflight accepted invalid mesh scene");
 require(!renderer.draw(p,target.framebuffer(),error)&&!error.empty(),"draw accepted invalid mesh scene");
 require(target.read_frame(),"negative read");
 for(size_t i=0;i<320*180;++i)require(target.pixels()[4*i]==17&&target.pixels()[4*i+1]==83&&target.pixels()[4*i+2]==149&&target.pixels()[4*i+3]==211,"rejection modified target before full preflight");
}
void discriminates(const Scene& a,const Scene& b,const std::vector<const Canvas*>& assets,const char* label) {
 Canvas x(320,180),y(320,180);std::string error;require(render(x,a,assets,.37,error),error);require(render(y,b,assets,.37,error),error);
 size_t different=0;for(size_t i=0;i<x.pixels.size();i+=4){bool delta=false;for(size_t k=0;k<4;++k)delta|=std::abs(int(x.pixels[i+k])-int(y.pixels[i+k]))>4;different+=delta;}
 require(different>100,std::string(label)+" CPU fixtures do not discriminate");std::printf("mesh_discriminator=%s different_pixels=%zu\n",label,different);
}
void sampledLayerFormat(const QuadRenderer& renderer,GLint expected) {
 const bool mesh=expected==GL_RGBA8;
 require(std::string(renderer.last_path())==(mesh?"mesh-composite":"composite"),"unexpected composition path");
 // Mesh samples previous RGBA8 on unit 1; ordinary composition samples its
 // RGBA32F source layer there. Inspect storage instead of inferring from pixels.
 GLint active=0,format=0;glGetIntegerv(GL_ACTIVE_TEXTURE,&active);
 glActiveTexture(GL_TEXTURE1);glGetTexLevelParameteriv(GL_TEXTURE_2D,0,GL_TEXTURE_INTERNAL_FORMAT,&format);
 glActiveTexture(GLenum(active));require(format==expected,"unexpected composition sampler storage format");
 if(mesh){GLint program=0;glGetIntegerv(GL_CURRENT_PROGRAM,&program);
  require(program!=0&&glGetFragDataLocation(GLuint(program),"pixel")==0&&
          glGetFragDataLocation(GLuint(program),"coverage")==-1,"mesh shader must have only its color output");
 }
 require(glGetError()==GL_NO_ERROR,"inspect sampled-layer storage format");
}
void waterRippleOnPuppet(GpuRenderer& target,QuadRenderer& renderer,const std::vector<const Canvas*>& assets) {
 auto scene=fixture();
 scene.layers[1].puppetAnimations={{0}};
 Effect ripple;
 ripple.type="waterripple";
 ripple.flow=1;
 ripple.mask=2;
 ripple.maskUvScale={.8,.75};
 ripple.waterripple.animationSpeed=.71;
 ripple.waterripple.scrollSpeed=.44;
 ripple.waterripple.direction=.27;
 ripple.waterripple.strength=.75;
 scene.layers[1].effects={ripple};
 auto withoutRipple=scene;
 withoutRipple.layers[1].effects.clear();
 discriminates(scene,withoutRipple,assets,"mesh-water-ripple-changes-image");
 std::string error;
 for(double time:{.19,.63}){
  const auto& source=*assets[0];
  Canvas baked(source.width,source.height);
  const auto& layer=scene.layers[1];
  detail::effect(ripple,source.pixels.data(),baked.pixels.data(),source.width,source.height,
                 layer.width/layer.height,time,assets[ripple.mask],nullptr,assets[ripple.flow]);
  auto bakedAssets=assets;
  bakedAssets[0]=&baked;
  Canvas actual(320,180),expected(320,180);
  require(render(actual,scene,assets,time,error),error);
  require(render(expected,withoutRipple,bakedAssets,time,error),error);
  require(actual.pixels==expected.pixels,"CPU ripple must finish in local texture space before the posed mesh draws");
  compare(target,renderer,scene,assets,320,180,time,"mesh-water-ripple-local-source",true,true,true);
  require(renderer.last_gpu_effect_passes()==1&&renderer.last_cpu_effect_layers()==0,
          "mesh ripple must run one GPU effect pass");
  sampledLayerFormat(renderer,GL_RGBA8);
 }
}
}
static void particleRibbons(GpuRenderer& target) {
 Canvas texture(1,2);
 texture.pixels={240,64,0,255,0,96,224,255};
 QuadRenderer renderer;
 std::string error;
 require(renderer.initialize({&texture},error),error);
 PreparedScene frame;
 frame.outputWidth=320;frame.outputHeight=180;frame.authoredWidth=320;frame.authoredHeight=180;
 frame.clearcolor={0,0,0,0};
 frame.layers={layer(245,80),layer(100,80),layer(295,80)};
 auto& layer=frame.layers[1];
 layer.alpha=1;layer.color={1,1,1};layer.particleRibbon=true;
 frame.geometry.resize(frame.layers.size());
 auto& mesh=frame.geometry[1];
 mesh.vertices={{40,40,0,1.25},{160,40,1,1.25},{160,120,1,1.25},{40,120,0,1.25}};
 mesh.indices={0,1,2,0,2,3,0,1,2,0,2,3};
 mesh.colors={{{.5,.5,.5,.125}},{{.75,.5,.5,.875}},{{.75,.5,.5,.875}},{{.5,.5,.5,.125}}};
 auto render=[&](unsigned x=79) {
  require(target.begin_frame({++frames,320,180,0}),"begin particle ribbon frame");
  poison();
  require(renderer.draw(frame,target.framebuffer(),error),error);
  require(target.read_frame(),"read particle ribbon frame");
  return target.pixels()+(size_t(65)*320+x)*4;
 };
 const double t=(79.5-40)/120;
 const double alpha=.125+.75*t, redTint=.5+.25*t;
 const double firstAlpha=std::round(alpha*255)/255;
 const int twiceAlpha=int(std::round((alpha+firstAlpha*(1-alpha))*255));
 const auto* clamped=render();
 require(clamped[0]==0&&clamped[1]==48&&clamped[2]==112&&clamped[3]==twiceAlpha,
         "ribbon clamp, color/alpha interpolation, and ordered overlap");
 layer.particleRibbonRepeat=true;
 const auto* repeated=render();
 require(repeated[0]==int(std::round(240*redTint))&&repeated[1]==32&&repeated[2]==0&&repeated[3]==twiceAlpha,
         "ribbon repeat wraps tape length");
 for(auto& vertex:mesh.vertices)vertex.v=1;
 const auto* seam=render();
 require(seam[0]==int(std::round(120*redTint))&&seam[1]==40&&seam[2]==56&&seam[3]==twiceAlpha,
         "ribbon repeat filters across the longitudinal seam");
 for(auto& vertex:mesh.vertices)vertex.v=.25+vertex.u;
 const auto* before=render();
 const std::array<std::uint8_t,4> original{before[0],before[1],before[2],before[3]};
 for(auto& vertex:mesh.vertices)vertex.x=200-vertex.x;
 const auto* reflected=render(120);
 require(original[3]>0&&std::equal(original.begin(),original.end(),reflected),
         "reflected ribbon keeps its coverage, repeat texture, and interpolated color despite reversed winding");
 for(auto& vertex:mesh.vertices)vertex.x=200-vertex.x;
 for(auto& vertex:mesh.vertices)vertex.v=1.25;
 layer.blend="lighter";layer.particleOverbright=1.5;
 const auto* additive=render();
 require(std::abs(int(additive[0])-int(std::round(360*redTint)))<=1&&std::abs(int(additive[1])-48)<=1&&additive[2]==0&&
         additive[3]==int(std::round((alpha+firstAlpha)*255)),
         "ribbon additive overbright and overlap");
 const auto* pixels=target.pixels();
 require(pixels[(size_t(100)*320+245)*4+3]==145&&pixels[(size_t(100)*320+295)*4+3]==145,
         "ordinary quads on both sides of a ribbon preserve their source alpha");
 auto invalid=frame;
 invalid.geometry[1].colors.pop_back();rejected(target,renderer,invalid,1);
 invalid=frame;invalid.geometry[1].colors[0][0]=-1;rejected(target,renderer,invalid,1);
 invalid=frame;invalid.layers[1].particleRibbon=false;rejected(target,renderer,invalid,1);
 frame.layers.clear();frame.geometry.clear();
 require(render()[3]==0,"empty frame after ribbon clears color");
 require(renderer.cleanup(),"particle ribbon cleanup");
}

int main() {
 std::setvbuf(stdout,nullptr,_IONBF,0);
 Canvas a=image(13,9,1),b=image(7,11,2),c=image(5,3,3),opaque(2,2);
 opaque.pixels.assign(16,255);const std::vector<const Canvas*> assets{&a,&b,&c,&opaque};
 const auto aBytes=a.pixels,bBytes=b.pixels,cBytes=c.pixels,opaqueBytes=opaque.pixels;
 GpuRenderer target;QuadRenderer renderer;std::string error;
 require(target.begin_frame({++frames,320,180,0}),"initialize target");require(renderer.initialize(assets,error),error);
 Scene s=fixture(),single=s;single.puppets[0].indices.erase(single.puppets[0].indices.begin()+9,single.puppets[0].indices.begin()+12);
 require(liveshell_puppet2d::prepare(single.puppets[0],error),error);discriminates(s,single,assets,"repeated-overlap-triangle");
 Scene reordered=s;std::swap(reordered.layers[1],reordered.layers[2]);discriminates(s,reordered,assets,"quad-puppet-later-quad-order");
 for(const char* blend:{"source-over","lighter"}){
  s=fixture();s.layers[1].blend=blend;
  compare(target,renderer,s,assets,320,180,0,blend,true,true);
  sampledLayerFormat(renderer,GL_RGBA8);
  require(floatTargetAllocations==0&&coverageTargetAllocations==0,"mesh-first renderer allocated float or coverage targets");
  s.layers[0].blend=blend;s.layers[2].blend=blend;
  compare(target,renderer,s,assets,640,360,0,"all-layers-same-blend");
 }
 // Exact shared diagonal samples must be checked: no edge exclusions here.
 s=fixture(false);s.layers={s.layers[1]};s.layers[0].alpha=.51;
 // Outer horizontal edges map to integer output coordinates, rather than
 // pixel centers, so this case isolates shared-edge ownership.
 for(auto& v:s.puppets[0].vertices){if(v.y==-13)v.y=-12;if(v.y==13)v.y=12;}
 require(liveshell_puppet2d::prepare(s.puppets[0],error),error);
 compare(target,renderer,s,assets,320,180,0,"shared-edge-no-double-blend",false);
 std::reverse(s.puppets[0].indices.begin(),s.puppets[0].indices.end());require(liveshell_puppet2d::prepare(s.puppets[0],error),error);
 compare(target,renderer,s,assets,320,180,0,"reversed-windings",false);
 s=fixture();s.layers[1].puppetAnimations={{0,1,.73,true,false}};
 PreparedScene initial,moved;require(prepare(initial,s,assets,320,180,0,error,PrepareTarget::Gpu),error);require(prepare(moved,s,assets,320,180,.5,error,PrepareTarget::Gpu),error);
 require(std::abs(initial.geometry[1].vertices[0].x-moved.geometry[1].vertices[0].x)>.1,"clip failed to move posed vertices");
 for(double time:{0.,.37,1.,1.5,2.,-.25})compare(target,renderer,s,assets,320,180,time,"weighted-mirror-pose-clip");
 s.layers[1].x=4.2;s.layers[1].y=69.3;s.layers[1].angle=23;s.layers[1].scaleX=-1.1;s.layers[2].angle=-17;
 compare(target,renderer,s,assets,320,180,.37,"negative-xy-clipped-outside-uv-flipped");
 s=fixture();Effect opacity;opacity.type="opacity";opacity.alpha=.61;opacity.mask=1;
 Effect pulse;pulse.type="pulse";pulse.speed=2*detail::pi;pulse.amount=.37;pulse.power=1.3;pulse.tintlow={.7,.9,.8};pulse.tinthigh={1.1,.6,.9};
 s.layers[1].effects={opacity,pulse};s.layers[1].puppetAnimations={{0}};
 for(double time:{0.,.19,.63})compare(target,renderer,s,assets,320,180,time,"mesh-opacity-pulse-source-effects",true,true);
 waterRippleOnPuppet(target,renderer,assets);
 // Valid empty or all-degenerate geometry still permits later layers.
 s=fixture();s.puppets[0].indices={0,0,1,2,2,2};require(liveshell_puppet2d::prepare(s.puppets[0],error),error);
 compare(target,renderer,s,assets,320,180,0,"degenerate-repeated-indices",false);
 s.puppets[0].vertices.clear();s.puppets[0].indices.clear();require(liveshell_puppet2d::prepare(s.puppets[0],error),error);
 compare(target,renderer,s,assets,320,180,0,"empty-valid-mesh",false);
 s=fixture();PreparedScene valid;require(prepare(valid,s,assets,320,180,0,error,PrepareTarget::Gpu),error);
 for(double alpha:{0.,.4,.999}){auto bad=valid;bad.clearcolor[3]=alpha;rejected(target,renderer,bad,assets.size());}
 for(const char* blend:{"copy","multiply","screen","source-in","destination-in","destination-out","unknown"})for(size_t at:{size_t(0),size_t(1),size_t(2)}){
  auto bad=valid;bad.layers[at].blend=blend;
  if(std::string(blend)=="copy"){bad.layers[at].asset=3;bad.layers[at].alpha=1;bad.layers[at].color={1,1,1};}
  rejected(target,renderer,bad,assets.size());
 }
 auto bad=valid;bad.geometry[1].indices.push_back(0);rejected(target,renderer,bad,assets.size());
 bad=valid;bad.geometry[1].indices[0]=99999;rejected(target,renderer,bad,assets.size());
 bad=valid;bad.geometry[1].vertices.resize(16385);rejected(target,renderer,bad,assets.size());
 bad=valid;bad.geometry[1].indices.assign(32769*3,0);rejected(target,renderer,bad,assets.size());
 for(double invalid:{std::numeric_limits<double>::quiet_NaN(),std::numeric_limits<double>::infinity(),1e10}){
  bad=valid;bad.geometry[1].vertices[0].x=invalid;rejected(target,renderer,bad,assets.size());
  bad=valid;bad.geometry[1].vertices[0].v=invalid;rejected(target,renderer,bad,assets.size());
 }
 bad=valid;bad.layers[1].puppet=-2;rejected(target,renderer,bad,assets.size());
 bad=valid;bad.layers[1].puppet=128;rejected(target,renderer,bad,assets.size());
 bad=valid;bad.layers[1].puppet=-1;rejected(target,renderer,bad,assets.size());
 bad=valid;bad.geometry.pop_back();rejected(target,renderer,bad,assets.size());
 bad=valid;bad.layers[1].asset=99;rejected(target,renderer,bad,assets.size());
 compare(target,renderer,s,assets,320,180,.37,"recovery-after-preflight-rejections",true,true);
 Scene ordinary=s;ordinary.puppets.clear();ordinary.clearcolor[3]=.4;
 ordinary.layers={layer(48,36)};ordinary.layers[0].width=48;ordinary.layers[0].height=32;
 // Both frames use shader composition, and output dimensions stay identical.
 // Lighter's repeated primitives also expose accidental float sampling reuse.
 Scene transition=s;transition.layers[1].blend="lighter";
 for(int i=0;i<2;++i){
  compare(target,renderer,ordinary,assets,320,180,0,"same-extent-ordinary-32F",false,true);
  sampledLayerFormat(renderer,GL_RGBA32F);
  const unsigned floatBefore=floatTargetAllocations,coverageBefore=coverageTargetAllocations;
  compare(target,renderer,transition,assets,320,180,0,"same-extent-mesh-direct-source",true,true);
  sampledLayerFormat(renderer,GL_RGBA8);
  require(floatTargetAllocations==floatBefore&&coverageTargetAllocations==coverageBefore,"mesh transition allocated sampled-layer targets");
 }
 require(a.pixels==aBytes&&b.pixels==bBytes&&c.pixels==cBytes&&opaque.pixels==opaqueBytes,"immutable source assets changed");
 require(renderer.cleanup()&&renderer.cleanup(),"idempotent cleanup");
 QuadRenderer replacement;require(replacement.initialize(assets,error),error);
 compare(target,replacement,s,assets,640,360,.37,"replacement-after-cleanup",true,true);
 sampledLayerFormat(replacement,GL_RGBA8);
 compare(target,replacement,ordinary,assets,640,360,0,"replacement-ordinary-32F",false,true);
 sampledLayerFormat(replacement,GL_RGBA32F);
 require(replacement.cleanup()&&replacement.cleanup(),"replacement cleanup");require(glGetError()==GL_NO_ERROR,"GL error after cleanup");
 particleRibbons(target);
 require(target.cleanup(),"target cleanup");renderer.abandon_context();renderer.abandon_context();replacement.abandon_context();
 require(overlapChecked>1000,"overlap interiors not exercised");
 std::printf("scene_mesh_gpu result=PASS frames=%u checked_pixels=%zu edge_pixels_excluded=%zu overlap_pixels_checked=%zu max_rgba_error=2 edge_radius_px=.125 max_excluded_fraction=.05\n",frames,checked,excluded,overlapChecked);
}
