// Actual EGL/Mesa normalized-quad rendering against the portable CPU oracle.
#include "../tools/gpu/frame_renderer.hpp"
#include "../tools/gpu/scene_quad_renderer.hpp"
#include "../src/liveshell_prepared_scene.hpp"
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>

using namespace liveshell_layers;
using liveshell_gpu_scene::QuadRenderer;
using liveshell_frame::GpuRenderer;
namespace {
unsigned long long checked=0, skipped=0, transparentRgbChannels=0;
unsigned frames=0;
void require(bool ok,const std::string& error) {
 if(!ok){std::fprintf(stderr,"scene quad failure: %s\n",error.c_str());std::abort();}
}
Canvas pattern(int width,int height,bool opaque=false) {
 Canvas c(width,height);
 for(int y=0;y<height;++y)for(int x=0;x<width;++x){
  const size_t at=(size_t(y)*width+x)*4;
  c.pixels[at]=uint8_t((x&1)?231:17);
  c.pixels[at+1]=uint8_t((y&1)?199:43);
  c.pixels[at+2]=uint8_t((x*13+y*29)%256);
  c.pixels[at+3]=uint8_t(opaque?255:((x+3*y)%4)*61+41);
 }
 return c;
}
Layer quad(double x,double y,double w,double h,int asset=0) {
 Layer l;l.x=x;l.y=y;l.width=w;l.height=h;l.asset=asset;return l;
}
Scene base(int w=64,int h=48) {
 Scene s;s.width=w;s.height=h;s.clearcolor={.13,.37,.61,.4};return s;
}
// Only pixels within 1/16 output pixel of a rotated edge are excluded. CPU
// half-open bounds and GL's triangle edge convention can disagree there.
bool edge(const PreparedScene& p,int x,int y) {
 for(const auto& l:p.layers){
  if(!l.visible||std::abs(l.scaleX)<1e-12||std::abs(l.scaleY)<1e-12)continue;
  const double a=std::remainder(l.angle,360.0)*detail::pi/180;
  const double dx=(x+.5)*p.authoredWidth/p.outputWidth-l.x;
  const double dy=p.authoredHeight-(y+.5)*p.authoredHeight/p.outputHeight-l.y;
  const double u=(dx*std::cos(a)+dy*std::sin(a))/(l.width*l.scaleX)+.5;
  const double v=.5-(-dx*std::sin(a)+dy*std::cos(a))/(l.height*l.scaleY);
  const double du=.0625*p.authoredWidth/p.outputWidth/std::abs(l.width*l.scaleX);
  const double dv=.0625*p.authoredHeight/p.outputHeight/std::abs(l.height*l.scaleY);
  if((v>=-dv&&v<=1+dv&&(std::abs(u)<du||std::abs(u-1)<du))||
     (u>=-du&&u<=1+du&&(std::abs(v)<dv||std::abs(v-1)<dv)))return true;
 }
 return false;
}
void compare(GpuRenderer& target,QuadRenderer& renderer,const Scene& scene,
             const std::vector<const Canvas*>& assets,int w,int h,double time,
             const char* label,bool rotated=false,int tolerance=2,const char* expectedPath=nullptr,bool opacityVisibleChannels=false) {
 std::string error;PreparedScene prepared;Canvas cpu(w,h);
 require(prepare(prepared,scene,assets,w,h,time,error,PrepareTarget::Gpu),error);
 require(render(cpu,scene,assets,time,error),error);
 if(!QuadRenderer::supported(prepared,assets.size(),error))
  require(false,std::string(label)+": "+error);
 assert(target.begin_frame({++frames,uint16_t(w),uint16_t(h),0}));
 require(renderer.draw(prepared,target.framebuffer(),error),error);
 if(expectedPath&&std::strcmp(renderer.last_path(),expectedPath)!=0){
  std::fprintf(stderr,"%s path mismatch expected=%s actual=%s\n",label,expectedPath,renderer.last_path());std::abort();
 }
 assert(target.read_frame());
 unsigned localSkipped=0;
 for(int y=0;y<h;++y)for(int x=0;x<w;++x){
  if(rotated&&edge(prepared,x,y)){++skipped;++localSkipped;continue;}
  const size_t at=(size_t(y)*w+x)*4;
  for(int k=0;k<4;++k){
   // CPU compositing can retain hidden RGB from tiny positive double alpha
   // that rounds to byte zero; GL may reach exact zero at a texel center.
   // Only new opacity oracles opt into visible-channel equivalence. The
   // standalone pass oracle checks exact RGB preservation before compositing.
   if(opacityVisibleChannels&&k<3&&cpu.pixels[at+3]==0&&target.pixels()[at+3]==0){++transparentRgbChannels;continue;}
   if(std::abs(int(cpu.pixels[at+k])-int(target.pixels()[at+k]))>tolerance){
   std::fprintf(stderr,"%s mismatch %dx%d time=%.3f x=%d y=%d channel=%d CPU=%u GPU=%u CPUalpha=%u GPUalpha=%u tolerance=%d\n",
     label,w,h,time,x,y,k,cpu.pixels[at+k],target.pixels()[at+k],cpu.pixels[at+3],target.pixels()[at+3],tolerance);std::abort();
   }
  }
  ++checked;
 }
 if(rotated){assert(localSkipped<unsigned((w+h)*4));
  std::printf("scene_quad rotated=%s edge_pixels_excluded=%u\n",label,localSkipped);}
}
void unchanged(GpuRenderer& target,QuadRenderer& renderer,PreparedScene bad,size_t count) {
 std::string error;
 assert(target.begin_frame({++frames,320,180,0}));
 glClearColor(17/255.f,83/255.f,149/255.f,211/255.f);glClear(GL_COLOR_BUFFER_BIT);
 assert(!QuadRenderer::supported(bad,count,error)&&!error.empty());
 assert(!renderer.draw(bad,target.framebuffer(),error)&&!error.empty());
 assert(target.read_frame());
 for(size_t i=0;i<size_t(320*180);++i){
  assert(target.pixels()[i*4]==17&&target.pixels()[i*4+1]==83);
  assert(target.pixels()[i*4+2]==149&&target.pixels()[i*4+3]==211);
 }
}

void generatedSolidQuads(GpuRenderer& target) {
 const std::vector<const Canvas*> assets;
 liveshell_source_shader::Program shader;
 shader.vertex=R"GLSL(#version 330 core
in vec3 a_Position;
in vec2 a_TexCoord;
uniform mat4 g_ModelViewProjectionMatrix;
out vec2 uv;
void main() {
    gl_Position = g_ModelViewProjectionMatrix * vec4(a_Position, 1.);
    uv = a_TexCoord;
}
)GLSL";
 shader.fragment=R"GLSL(#version 330 core
in vec2 uv;
uniform sampler2D g_Texture0;
out vec4 ls_FragColor;
void main() {
    vec4 source = texture(g_Texture0, uv);
    bool valid = textureSize(g_Texture0, 0) == ivec2(7, 5) && source.a == 0.;
    ls_FragColor = valid ? vec4(source.bgr, 1.) : vec4(1., 0., 1., 1.);
}
)GLSL";
 QuadRenderer renderer;
 std::string error;
 require(renderer.initialize(assets,error,{shader}),error);
 auto scene=base();
 auto left=quad(16,24,11,2,solidSourceAsset);
 left.color={.25,.75,.5};
 left.alpha=.6;
 left.scaleY=7;
 auto right=quad(44,24,7,5,solidSourceAsset);
 right.color={.7,.2,.35};
 right.alpha=.75;
 right.scaleX=3;
 Effect spin,opacity;
 spin.type="spin";
 opacity.type="opacity";
 opacity.alpha=.5;
 // The wide aspect forces the existing precision fallback to read the solid texture.
 left.effects={spin};
 right.effects={opacity};
 scene.layers={left,right};
 auto plain=scene;
 plain.clearcolor[3]=1;
 for(auto& layer:plain.layers){layer.effects.clear();layer.alpha=1;}
 compare(target,renderer,plain,assets,320,180,0,"generated-solid-opaque",false,0,"composite");
 compare(target,renderer,scene,assets,320,180,0,"generated-solid-effects");
 assert(renderer.last_gpu_effect_passes()==1&&renderer.last_cpu_effect_layers()==1);
 scene.layers[1].alpha=0;
 scene.layers[1].color={73./255,131./255,207./255};
 Effect sourceShader;
 sourceShader.type="sourceshader";
 sourceShader.shaderProgram=0;
 scene.layers[1].effects={sourceShader};
 PreparedScene prepared;
 require(prepare(prepared,scene,assets,320,180,0,error,PrepareTarget::Gpu),error);
 assert(target.begin_frame({++frames,320,180,0}));
 require(renderer.draw(prepared,target.framebuffer(),error),error);
 assert(target.read_frame());
 const std::array<uint8_t,4> color{207,131,73,255};
 assert(std::equal(color.begin(),color.end(),target.pixels()+4*(90*320+220)));
 assert(renderer.last_gpu_effect_passes()==1&&renderer.last_cpu_effect_layers()==1);
 prepared.layers[1].width=7.5;
 unchanged(target,renderer,prepared,assets.size());
 require(renderer.cleanup(),error);
}

void extentTextureReuse() {
 liveshell_gpu_scene::SceneExtentTextures<1> textures(GL_LINEAR);
 std::string error;
 const auto acquire=[&](int width,int height){
  const auto* names=textures.acquire(width,height,error);
  require(names!=nullptr,error);
  return names->front();
 };
 const GLuint retained=acquire(2,4);
 GLuint attachment=0;
 glGenFramebuffers(1,&attachment);
 glBindFramebuffer(GL_FRAMEBUFFER,attachment);
 glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,retained,0);
 assert(glCheckFramebufferStatus(GL_FRAMEBUFFER)==GL_FRAMEBUFFER_COMPLETE);
 glBindFramebuffer(GL_FRAMEBUFFER,0);
 for(int width=3;width<=9;++width)acquire(width,4);
 assert(acquire(2,4)==retained);
 acquire(10,4);
 assert(acquire(2,4)==retained);
 // One largest extent uses the whole budget. A stale attachment must not
 // pin the previous image storage after the cache evicts it.
 const int maxExtent=Canvas::standardAxisLimit;
 const GLuint largest=acquire(maxExtent,maxExtent);
 assert(acquire(maxExtent,maxExtent)==largest);
 glBindFramebuffer(GL_FRAMEBUFFER,attachment);
 assert(glCheckFramebufferStatus(GL_FRAMEBUFFER)!=GL_FRAMEBUFFER_COMPLETE);
 glBindFramebuffer(GL_FRAMEBUFFER,0);
 glDeleteFramebuffers(1,&attachment);
 textures.cleanup();
 textures.cleanup();
 assert(glGetError()==GL_NO_ERROR);
}

void copyBackgroundQuad(GpuRenderer& target) {
 constexpr int width=320,height=180;
 using Pixel=std::array<unsigned,4>;
 const auto rounded=[](double value){return unsigned(std::lround(value));};
 const auto over=[&](Pixel foreground,Pixel backdrop){
  const double behind=backdrop[3]*(255-foreground[3])/255.;
  const double alpha=foreground[3]+behind;
  Pixel result{};
  if(alpha>0) for(int k=0;k<3;++k)
   result[k]=rounded((foreground[k]*foreground[3]+backdrop[k]*behind)/alpha);
  result[3]=rounded(alpha);
  return result;
 };
 const auto set=[](Canvas& canvas,int x,int y,const Pixel& pixel){
  const size_t at=(size_t(y)*canvas.width+x)*4;
  for(int k=0;k<4;++k)canvas.pixels[at+k]=uint8_t(pixel[k]);
 };
 const auto get=[](const Canvas& canvas,int x,int y){
  const auto* pixel=canvas.pixels.data()+(size_t(y)*canvas.width+x)*4;
  return Pixel{pixel[0],pixel[1],pixel[2],pixel[3]};
 };
 Canvas backdrop(width,height),source(3,2),later(1,1);
 for(int y=0;y<height;++y)for(int x=0;x<width;++x)
  set(backdrop,x,y,{33u+19*(x%9),18u+23*(y%9),190u-6*(x%9)-11*(y%9),75u+18*(x%9)+4*(y%9)});
 set(source,0,0,{212,17,99,0});
 set(source,1,0,{133,234,17,73});
 set(source,2,0,{225,41,129,255});
 set(source,0,1,{91,161,236,132});
 set(source,1,1,{65,29,164,211});
 set(source,2,1,{189,105,25,34});
 set(later,0,0,{59,145,242,96});
 const std::vector<const Canvas*> assets{&backdrop,&source,&later};
 Scene scene=base(width,height);
 scene.clearcolor={0,0,0,0};
 auto receiver=quad(4,height-3.5,3,2,1);
 receiver.angle=90;
 receiver.copyBackground=true;
 receiver.color={.5,.8,.6};
 receiver.alpha=.72;
 Effect opacity;
 opacity.type="opacity";
 opacity.alpha=.63;
 receiver.effects={opacity};
 scene.layers={quad(width*.5,height*.5,width,height),receiver,quad(4.5,height-3.5,1,1,2)};
 QuadRenderer renderer;
 std::string error;
 require(renderer.initialize(assets,error),error);
 for(const bool enabled:{true,false}){
  scene.layers[1].copyBackground=enabled;
  PreparedScene prepared,decoded;
  require(prepare(prepared,scene,assets,width,height,0,error,PrepareTarget::Gpu),error);
  std::vector<uint8_t> wire,again;
  require(liveshell_prepared::encode_scene(prepared,assets.size(),wire,error),error);
  require(liveshell_prepared::decode_scene(wire.data(),wire.size(),assets.size(),decoded,error),error);
  assert(decoded.layers[1].copyBackground==enabled);
  assert(!decoded.layers[0].copyBackground&&!decoded.layers[2].copyBackground);
  require(liveshell_prepared::encode_scene(decoded,assets.size(),again,error),error);
  assert(again==wire);
  Canvas cpu(width,height);
  require(render(cpu,scene,assets,0,error),error);
  assert(target.begin_frame({++frames,width,height,0}));
  require(renderer.draw(decoded,target.framebuffer(),error),error);
  assert(renderer.last_gpu_effect_passes()==1&&renderer.last_cpu_effect_layers()==0);
  assert(target.read_frame());
  for(int y=0;y<height;++y)for(int x=0;x<width;++x){
   Pixel expected=get(backdrop,x,y);
   if(x>=3&&x<=4&&y>=2&&y<=4){
    // This quarter turn sends local column to decreasing output row.
    // The source row becomes the output column, with no interpolation.
    const auto foreground=get(source,4-y,x-3);
    auto input=enabled?over(foreground,expected):foreground;
    const unsigned effectAlpha=rounded(input[3]*.63);
    const double sa=effectAlpha*.72;
    const double behind=expected[3]*(1-sa/255.);
    const double alpha=sa+behind;
    const double tint[]={.5,.8,.6};
    for(int k=0;k<3;++k)expected[k]=rounded((input[k]*tint[k]*sa+expected[k]*behind)/alpha);
    expected[3]=rounded(alpha);
   }
   if(x==4&&y==3)expected=over(get(later,0,0),expected);
   const auto software=get(cpu,x,y);
   const size_t at=(size_t(y)*width+x)*4;
   for(int k=0;k<4;++k){
    const auto hardware=target.pixels()[at+k];
    if(std::abs(int(software[k])-int(expected[k]))>1||std::abs(int(hardware)-int(expected[k]))>2){
     std::fprintf(stderr,"Copy Background enabled=%d x=%d y=%d channel=%d expected=%u CPU=%u GPU=%u\n",
                  enabled,x,y,k,expected[k],software[k],unsigned(hardware));
     std::abort();
    }
   }
   ++checked;
  }
 }
 std::puts("scene_quad Copy Background rotated overlap and prepared wire passed");
 require(renderer.cleanup(),error);
}

void colorBlendQuads(GpuRenderer& target) {
 Canvas foreground(1,1),transparent(1,1),backdrop=pattern(3,4,true);
 foreground.pixels={204,102,26,255};
 transparent.pixels={204,102,26,0};
 const std::vector<const Canvas*> assets{&foreground,&transparent,&backdrop};
 QuadRenderer renderer;std::string error;
 require(renderer.initialize(assets,error),error);
 Scene scene=base();scene.clearcolor={.2,.6,.8,.4};
 scene.layers={quad(20,19.2,14,10)};scene.layers[0].alpha=.5;
 const int expected[][4]{{1,51,128,115},{2,46,107,112},{11,66,143,184},
                        {12,70,147,188},{32,71,184,214}};
 for(const auto& rgb:expected) {
  scene.layers[0].colorBlendMode=rgb[0];
  compare(target,renderer,scene,assets,320,180,0,"layer color mode slate",false,1,"composite");
  const auto* pixel=target.pixels()+(108*320+100)*4;
  for(int c=0;c<3;++c) assert(std::abs(int(pixel[c])-rgb[c+1])<=1);
  assert(pixel[3]==102);
  const auto* outside=target.pixels();
  assert(outside[0]==51&&outside[1]==153&&outside[2]==204&&outside[3]==102);
 }
 scene.layers[0].asset=1;scene.layers[0].colorBlendMode=10;
 compare(target,renderer,scene,assets,320,180,0,"layer maximum includes transparent texels",false,1);
 const auto* pixel=target.pixels()+(108*320+100)*4;
 assert(pixel[0]==204&&pixel[1]==153&&pixel[2]==204&&pixel[3]==102);
 scene.layers[0].alpha=0;scene.layers[0].colorBlendMode=5;
 compare(target,renderer,scene,assets,320,180,0,"layer minimum ignores zero layer opacity",false,1);
 pixel=target.pixels()+(108*320+100)*4;
 assert(pixel[0]==51&&pixel[1]==102&&pixel[2]==26&&pixel[3]==102);
 scene.clearcolor[3]=1;
 scene.layers={quad(32,24,64,48,2),quad(25,20,41,18)};
 scene.layers[1].angle=21;scene.layers[1].alpha=.58;
 for(int mode=1;mode<=32;++mode){
  scene.layers[1].colorBlendMode=mode;
  const auto label="projected layer color blend "+std::to_string(mode);
  compare(target,renderer,scene,assets,320,180,0,label.c_str(),true,2,"composite");
 }
 require(renderer.cleanup(),"color blend cleanup");
}

void particleAtlasQuads(GpuRenderer& target) {
 Canvas first(1,1),second(1,1),paddedFirst(4,3),paddedSecond(4,3),sheet(5,1);
 first.pixels={200,40,40,0};second.pixels={0,160,220,255};
 const uint8_t row1[]{200,40,80,240},row2[]{80,120,140,220};
 for(int y=0;y<3;++y)for(int x=0;x<4;++x){
  const int i=(y*4+x)*4;
  paddedFirst.pixels[i]=row1[x];paddedSecond.pixels[i]=row2[x];
  paddedFirst.pixels[i+3]=paddedSecond.pixels[i+3]=255;
 }
 sheet.pixels={16,0,0,255,64,0,0,255,112,0,0,255,144,0,0,255,208,0,0,255};
 const std::vector<const Canvas*> assets{&first,&second,&paddedFirst,&paddedSecond,&sheet};
 QuadRenderer renderer;std::string error;
 require(renderer.initialize(assets,error),error);
 Scene scene=base(320,180);scene.clearcolor={0,0,0,1};
 auto layer=quad(160,90,1,1);
 layer.emitter.emplace();
 layer.emitter->lifetime_min_us=layer.emitter->lifetime_max_us=1000000;
 layer.emitter->fade_in_us=0;
 layer.emitter->size={{48,32},{48,32}};
 layer.particleAtlas=liveshell_particle2d::Atlas{true,{0,1}};
 scene.layers={layer};
 for(const char* blend:{"source-over","lighter"}){
  scene.layers[0].blend=blend;
  compare(target,renderer,scene,assets,320,180,.25,"particle atlas RGBA midpoint",false,1);
  const auto* pixel=target.pixels()+(90*320+160)*4;
  assert(pixel[0]==50&&pixel[1]==50&&pixel[2]==65&&pixel[3]==255);
  compare(target,renderer,scene,assets,320,180,.5,"particle atlas switch to final frame",false,1);
  pixel=target.pixels()+(90*320+160)*4;
  assert(pixel[0]==0&&pixel[1]==160&&pixel[2]==220&&pixel[3]==255);
 }
 scene.layers[0].asset=2;
 scene.layers[0].emitter->size={{4,2},{4,2}};
 scene.layers[0].particleAtlas=liveshell_particle2d::Atlas{true,{2,3},true};
 for(const auto& [time,red]:std::array<std::pair<double,int>,2>{{{0,80},{.25,95}}}){
  compare(target,renderer,scene,assets,320,180,time,"padded particle atlas subpixel sample",false,1);
  const auto* pixel=target.pixels()+(90*320+158)*4;
  assert(pixel[0]==red&&pixel[3]==255);
 }
 auto& source=scene.layers[0];
 source.asset=4;
 source.blend="source-over";
 source.particleAtlas=liveshell_particle2d::Atlas{true,{4,4}};
 auto& windows=source.particleAtlas->sheet.emplace();
 // Each frame covers 2.5 texels. At the outer edges the bilinear
 // footprint reads across the atlas seam in repeat mode.
 windows.origins={{0,0},{.5,0}};
 windows.extent={.5,1};
 for(bool repeat:{false,true}){
  windows.repeat=repeat;
  const auto checkSheetPixel=[&](int x,int expected){
   const auto* pixel=target.pixels()+(90*320+x)*4;
   assert(pixel[0]==expected&&pixel[1]==0&&pixel[2]==0&&pixel[3]==255);
  };
  compare(target,renderer,scene,assets,320,180,0,"full particle atlas first frame seam",false,1);
  checkSheetPixel(158,repeat?52:16);
  PreparedScene mixed;
  require(prepare(mixed,scene,assets,320,180,.25,error,PrepareTarget::Gpu),error);
  require(mixed.layers.size()==1&&mixed.layers[0].asset==4&&mixed.layers[0].nextFrameAsset==4&&
          mixed.layers[0].nextFrameWeight==.5,"full particle atlas blends two windows of one asset");
  compare(target,renderer,scene,assets,320,180,.25,"full particle atlas same asset midpoint",false,1);
  checkSheetPixel(158,repeat?87:69);
  std::vector<uint8_t> wire;
  PreparedScene decoded;
  require(liveshell_prepared::encode_scene(mixed,assets.size(),wire,error),error);
  require(liveshell_prepared::decode_scene(wire.data(),wire.size(),assets.size(),decoded,error),error);
  assert(target.begin_frame({++frames,320,180,0}));
  require(renderer.draw(decoded,target.framebuffer(),error),error);
  assert(target.read_frame());
  checkSheetPixel(158,repeat?87:69);
  compare(target,renderer,scene,assets,320,180,.5,"full particle atlas fractional frame and last seam",false,1);
  checkSheetPixel(158,122);
  checkSheetPixel(161,repeat?172:208);
 }
 require(renderer.cleanup(),"particle atlas cleanup");
}

void particleTrailQuads(GpuRenderer& target) {
 constexpr int width=320,height=180;
 Canvas texture(1,2);
 texture.pixels={240,20,30,255,10,50,220,255};
 const std::vector<const Canvas*> assets{&texture};
 QuadRenderer renderer;
 std::string error;
 require(renderer.initialize(assets,error),error);
 Scene scene=base(width,height);
 scene.clearcolor={0,0,0,1};
 auto source=quad(110,90,1,1);
 auto& emitter=source.emitter.emplace();
 emitter.extendedBudget=true;
 emitter.period_us=0;
 emitter.burst=1;
 emitter.fade_in_us=0;
 emitter.velocity={{30,0},{30,0}};
 emitter.gravity={120,0};
 emitter.size={{16,12},{16,12}};
 emitter.trail=liveshell_particle2d::Trail{.025,1,2};
 scene.layers={source};
 struct Sample { double time, centerX, trailHeight; };
 // Position-first 60 Hz motion adds 2 units/s to velocity each tick.
 // Speeds 90, 30 and 60 exercise the upper clamp, lower clamp and stretch.
 const Sample samples[]{{.5,139.5,24},{0,110,12},{.25,121,18},{.5,139.5,24}};
 for(const auto& sample:samples){
  PreparedScene prepared;
  require(prepare(prepared,scene,assets,width,height,sample.time,error,PrepareTarget::Gpu),error);
  require(prepared.layers.size()==1,"one prepared trail quad");
  const auto& trail=prepared.layers.front();
  require(std::abs(trail.x-sample.centerX)<1e-9&&std::abs(trail.y-90)<1e-9,
          "trail remains centered on particle position");
  require(std::abs(trail.width-16)<1e-9&&std::abs(trail.height-sample.trailHeight)<1e-9,
          "trail stretch uses current speed along the texture's height only");
  compare(target,renderer,scene,assets,width,height,sample.time,"velocity-aligned particle trail",true,1);
  const auto pixel=[&](int x,int y){return target.pixels()+(y*width+x)*4;};
  const auto* leading=pixel(int(sample.centerX+sample.trailHeight*.375),90);
  const auto* trailing=pixel(int(sample.centerX-sample.trailHeight*.375),90);
  require(leading[0]==240&&leading[2]==30&&trailing[0]==10&&trailing[2]==220,
          "positive X motion directs the texture's upper edge forward");
  const auto* beyondWidth=pixel(int(sample.centerX),81);
  const auto* beyondLength=pixel(int(sample.centerX+sample.trailHeight*.5)+1,90);
  require(beyondWidth[0]==0&&beyondWidth[2]==0&&beyondLength[0]==0&&beyondLength[2]==0,
          "trail pixels stay within the centered stretch bounds");
 }
 auto& stationary=*scene.layers.front().emitter;
 stationary.velocity={{0,0},{0,0}};
 stationary.gravity={0,0};
 stationary.trail=liveshell_particle2d::Trail{.025,.5,2};
 compare(target,renderer,scene,assets,width,height,0,"stationary particle trail uses local up",false,1);
 const auto* top=target.pixels()+(87*width+110)*4;
 const auto* bottom=target.pixels()+(92*width+110)*4;
 const auto* outside=target.pixels()+(86*width+110)*4;
 require(top[0]==240&&top[2]==30&&bottom[0]==10&&bottom[2]==220&&outside[0]==0,
         "stationary trail has upright UVs and its minimum stretch");
 auto& diagonal=scene.layers.front();
 diagonal.scaleX=2; diagonal.scaleY=3; diagonal.blend="lighter";
 stationary.velocity={{3,4},{3,4}};
 stationary.size={{20,10},{20,10}};
 stationary.trail=liveshell_particle2d::Trail{.2,0,10};
 compare(target,renderer,scene,assets,width,height,0,"nonuniform diagonal particle trail",false,1);
 const auto* corner=target.pixels()+(62*width+100)*4;
 require(corner[0]==240&&corner[2]==30,
         "nonuniform scaling stretches the diagonal trail corner before scene rotation");
 require(renderer.cleanup(),"particle trail cleanup");
}

void particleSnapshots(GpuRenderer& target) {
 constexpr int width=320,height=180;
 Canvas first=pattern(4,3),second=pattern(4,3),other=pattern(5,7);
 second.pixels[1]=251;
 const std::vector<const Canvas*> assets{&first,&second,&other};
 QuadRenderer renderer;
 std::string error;
 require(renderer.initialize(assets,error),error);

 Scene scene=base(width,height);
 scene.layers={quad(115,80,110,80,2),quad(-2,165,34,30),quad(42,145,24,25,1),
               quad(54,148,28,21),quad(-500,-500,22,22),quad(52,146,22,34,2),
               quad(312,3,33,32),quad(267,26,22,18,1),quad(273,27,18,22),
               quad(272,30,45,28,2)};
 scene.layers[1].angle=27;
 scene.layers[3].angle=-14;
 scene.layers[3].scaleX=-1.1;
 scene.layers[6].angle=39;
 for (auto& layer:scene.layers) layer.alpha=.54;
 for (const auto i:{1,3,6,8}) scene.layers[i].blend="lighter";

 for (const double clearAlpha:{0.,1.}) {
  scene.clearcolor={.13,.37,.61,clearAlpha};
  PreparedScene reference;
  require(prepare(reference,scene,assets,width,height,0,error,PrepareTarget::Gpu),error);
  // Use the same precise compositor for reference and region copies. The
  // interpolation here also exercises distinct textures and padded UVs.
  reference.layers[3].nextFrameAsset=1;
  reference.layers[3].nextFrameWeight=.375;
  reference.layers[3].atlasBorder=true;
  auto regional=reference;
  for (const auto i:{1,2,3,4,6,7,8}) regional.layers[i].particleSprite=true;
  const auto draw=[&](const PreparedScene& frame) {
   require(target.begin_frame({++frames,width,height,0}),"particle snapshot target");
   require(renderer.draw(frame,target.framebuffer(),error),error);
   require(renderer.last_gpu_effect_passes()==0&&renderer.last_cpu_effect_layers()==0,"particle snapshot terminal draws");
   require(target.read_frame(),"particle snapshot readback");
   return std::vector<uint8_t>(target.pixels(),target.pixels()+width*height*4);
  };
  const auto valid=draw(reference);
  const auto fullSnapshots=renderer.last_composition_batches();
  require(fullSnapshots==scene.layers.size()&&renderer.last_particle_snapshot_pixels()==0,"reference uses ordered full snapshots");
  const auto actual=draw(regional);
  const auto regionalSnapshots=renderer.last_composition_batches();
  const auto copied=renderer.last_particle_snapshot_pixels();
  constexpr auto fullArea=7u*width*height;
  require(regionalSnapshots==7&&copied>0&&copied<fullArea/20,"disjoint sprites share snapshots and clipped regions reduce copies");
  require(valid==actual,"regional particle draws must match every reference RGBA byte");
  checked+=width*height;
  std::printf("scene_quad particle snapshots clear_alpha=%.0f batches=%zu/%zu particle_pixels=%zu/%u exact_RGBA=1\n",
              clearAlpha,regionalSnapshots,fullSnapshots,copied,fullArea);
 }
 require(renderer.cleanup(),"particle snapshot cleanup");
}

void particleDrawBatches(GpuRenderer& target) {
 constexpr int width=320,height=180;
 Canvas first=pattern(4,3),second=pattern(4,3);
 second.pixels[1]=251;
 const std::vector<const Canvas*> assets{&first,&second};
 QuadRenderer renderer;
 std::string error;
 require(renderer.initialize(assets,error),error);

 Scene scene=base(width,height);
 scene.layers={quad(24,40,24,20),quad(64,40,24,20),
               quad(104,40,24,20,1),quad(144,40,24,20,1),
               quad(152,40,24,20,1),quad(192,40,24,20,1),
               quad(232,40,24,20,1),quad(272,40,24,20,1)};
 for (std::size_t i=0;i<scene.layers.size();++i) {
  auto& layer=scene.layers[i];
  layer.alpha=i%2 ? .72 : .34;
  layer.color=i%2 ? std::array<double,3>{.91,.42,.67} : std::array<double,3>{.37,.86,.18};
 }
 scene.layers[6].blend=scene.layers[7].blend="lighter";

 const auto prepareReference=[&] {
  PreparedScene frame;
  require(prepare(frame,scene,assets,width,height,0,error,PrepareTarget::Gpu),error);
  // Select the precise compositor for the reference's individual snapshots.
  for (auto& layer:frame.layers) {
   layer.nextFrameAsset=0;
   layer.nextFrameWeight=.375;
  }
  return frame;
 };
 const auto draw=[&](const PreparedScene& frame) {
  require(target.begin_frame({++frames,width,height,0}),"particle draw batch target");
  require(renderer.draw(frame,target.framebuffer(),error),error);
  require(target.read_frame(),"particle draw batch readback");
  return std::vector<uint8_t>(target.pixels(),target.pixels()+width*height*4);
 };
 for (const double clearAlpha:{0.,1.}) {
  scene.clearcolor[3]=clearAlpha;
  const auto reference=prepareReference();
  auto batched=reference;
  for (auto& layer:batched.layers) layer.particleSprite=true;

  const auto expected=draw(reference);
  require(renderer.last_composition_batches()==8&&renderer.last_particle_draw_calls()==0,
          "reference draws each sprite against a separate snapshot");
  const auto actual=draw(batched);
  require(renderer.last_composition_batches()==2,"overlapping sprites need separate particle snapshots");
  require(renderer.last_particle_draw_calls()==4,
          "particle batches split at texture, overlap and blend boundaries");
  require(actual==expected,"batched particle tint, alpha and overlap match every reference RGBA byte");
  checked+=width*height;
 }

 scene.layers.clear();
 // Each pair overlaps, while different pairs have disjoint bounds. The
 // source order keeps each pair together and the two waves split every pair.
 for (int x:{44,120,196,272}) {
  auto firstSprite=quad(x,88,28,24);
  firstSprite.alpha=.47;
  firstSprite.color={.86,.29,.64};
  scene.layers.push_back(firstSprite);
  auto secondSprite=quad(x+9,93,28,24);
  secondSprite.alpha=.68;
  secondSprite.color={.24,.91,.43};
  scene.layers.push_back(secondSprite);
 }
 for (const double clearAlpha:{0.,1.}) {
  scene.clearcolor[3]=clearAlpha;
  const auto reference=prepareReference();
  auto batched=reference;
  for (auto& layer:batched.layers) layer.particleSprite=true;
  const auto expected=draw(reference);
  require(renderer.last_composition_batches()==scene.layers.size()&&renderer.last_particle_draw_calls()==0,
          "the overlap reference snapshots each sprite in source order");
  const auto actual=draw(batched);
  require(renderer.last_composition_batches()==2&&renderer.last_particle_draw_calls()==8,
          "independent overlap pairs share two snapshots across noncontiguous draws");
  require(actual==expected,"the overlap pairs match every reference RGBA byte");
  checked+=width*height;
 }

 scene.layers.clear();
 scene.sourceLayerLimit=maxOrdinaryLayers;
 // A dense grid of disjoint sprites fits in one snapshot and one draw.
 for (int y=0;y<10;++y) for (int x=0;x<13;++x)
  scene.layers.push_back(quad(12+24*x,8+17*y,8,8));
 const auto reference=prepareReference();
 auto batched=reference;
 for (auto& layer:batched.layers) layer.particleSprite=true;
 const auto expected=draw(reference);
 const auto actual=draw(batched);
 require(renderer.last_composition_batches()==1&&renderer.last_particle_draw_calls()==1,
         "130 compatible disjoint particles share one snapshot and one draw");
 require(actual==expected,"the dense particle batch matches every reference RGBA byte");
 checked+=width*height;
 require(renderer.cleanup(),"particle draw batch cleanup");
}

void particleOverbright(GpuRenderer& target) {
 Canvas texel(1,1);
 texel.pixels={255,128,0,64};
 const std::vector<const Canvas*> assets{&texel};
 QuadRenderer renderer;
 std::string error;
 require(renderer.initialize(assets,error),error);
 Scene scene;
 scene.width=320;scene.height=180;
 scene.clearcolor={0,0,32/255.,1};
 auto layer=quad(160,90,320,180,0);
 layer.width=layer.height=1;
 layer.blend="lighter";
 auto& emitter=layer.emitter.emplace();
 emitter.extendedBudget=true;
 emitter.period_us=0;
 emitter.burst=1;
 emitter.fade_in_us=0;
 emitter.size={{320,180},{320,180}};
 for(const std::string_view blend : {"lighter","source-over"})
 for(const auto [gain,red,green]:{std::array<int,3>{0,0,0},std::array<int,3>{1,64,32},
                                std::array<int,3>{2,128,64},std::array<int,3>{5,255,161}}){
  layer.blend=blend;
  emitter.overbright=gain;
  scene.layers={layer};
  const std::array<uint8_t,4> expected{uint8_t(red),uint8_t(green),uint8_t(blend=="lighter"?32:24),255};
  Canvas cpu(320,180);
  require(render(cpu,scene,assets,0,error),error);
  PreparedScene prepared;
  require(prepare(prepared,scene,assets,320,180,0,error,PrepareTarget::Gpu),error);
  require(target.begin_frame({++frames,320,180,0}),"particle overbright target");
  require(renderer.draw(prepared,target.framebuffer(),error)&&target.read_frame(),error);
  for(std::size_t at=0;at<cpu.pixels.size();at+=4){
   require(std::equal(expected.begin(),expected.end(),cpu.pixels.data()+at),"particle overbright CPU color and coverage");
   require(std::equal(expected.begin(),expected.end(),target.pixels()+at),"particle overbright GPU color and coverage");
  }
  checked+=320*180;
 }
 require(renderer.cleanup(),"particle overbright cleanup");
 std::puts("scene_quad particle overbright exact CPU/GPU RGBA passed");
}

void particleRefraction(GpuRenderer& target) {
 constexpr int width=320,height=180;
 Canvas background(width,height),white(1,1),normal(1,1);
 white.pixels={255,255,255,255};normal.pixels={153,64,0,230};
 for(int y=0;y<height;++y)for(int x=0;x<width;++x){
  const auto at=4*(y*width+x);
  background.pixels[at]=std::clamp(128+(x-width/2)*4,0,255);
  background.pixels[at+1]=std::clamp(120+(y-height/2)*5,0,255);
  background.pixels[at+2]=19;
  background.pixels[at+3]=255;
 }
 const std::vector<const Canvas*> assets{&background,&white,&normal};
 QuadRenderer renderer;
 std::string error;
 require(renderer.initialize(assets,error),error);
 Scene scene;
 scene.width=64;scene.height=48;
 auto sprite=quad(32,24,1,1,1);
 auto& emitter=sprite.emitter.emplace();
 emitter.extendedBudget=true;
 emitter.period_us=0;emitter.fade_in_us=0;
 emitter.size={{24,24},{24,24}};
 emitter.alpha={.5,.5};
 sprite.particleRefraction=liveshell_particle2d::Refraction{2,.2};
 for(const auto& [angle,separate,gain,additive]:{std::tuple{0,false,1.0,false},{90,false,1.0,false},
         {-90,false,1.0,false},{0,true,1.0,false},{0,false,.5,false},{0,false,1.0,true}}){
  sprite.angle=angle;
  sprite.blend=additive?"lighter":"source-over";
  sprite.particleRefraction->amount=additive?2:.2;
  emitter.burst=separate?1:2;
  emitter.overbright=gain;
  scene.layers={quad(32,24,64,48),sprite};
  if(separate)scene.layers.push_back(sprite);
  Canvas cpu(width,height);
  require(render(cpu,scene,assets,0,error),error);
  PreparedScene prepared;
  require(prepare(prepared,scene,assets,width,height,0,error,PrepareTarget::Gpu),error);
  require(prepared.layers.size()==3&&prepared.layers[1].particleCaptureStart&&prepared.layers[2].particleCaptureStart==separate,
          "overlapping particles share a capture within an emitter and refresh it for the next emitter");
  require(target.begin_frame({++frames,width,height,0}),"particle refraction target");
  require(renderer.draw(prepared,target.framebuffer(),error)&&target.read_frame(),error);
  for(std::size_t at=0;at<cpu.pixels.size();++at)
   require(std::abs(int(cpu.pixels[at])-int(target.pixels()[at]))<=1,"particle refraction CPU/GPU RGBA");
  // The colored ramp exposes axis reversal. The two half-opacity sprites
  // give the shared sample three quarters weight. A second capture moves the
  // linear ramp by another half displacement, for one full displacement.
  const auto* center=target.pixels()+((height/2)*width+width/2)*4;
  const int dx=separate?62:angle==0?46:angle==90?-29:29;
  const int dy=separate?-27:angle==0?-20:angle==90?-33:33;
  if(additive)
   require(center[0]==255&&std::abs(int(center[1])-120)<=1&&
           std::abs(int(center[2])-38)<=1&&center[3]==255,"strong additive refraction keeps destination channels");
  else if(gain==1)
   require(std::abs(int(center[0])-(128+dx))<=1&&std::abs(int(center[1])-(120+dy))<=1&&
           center[2]==19&&center[3]==255,"asymmetric normal displacement and immutable capture");
  else
   require(std::abs(int(center[0])-103)<=1&&std::abs(int(center[1])-65)<=1&&center[2]==12&&center[3]==255,
           "refractive gain affects RGB after displacement and before alpha blending");
  checked+=width*height;
 }
 liveshell_particle2d::SpawnChild child;
 child.mode=liveshell_particle2d::ChildMode::Static;
 child.asset=1;
 child.emitter=emitter;
 child.emitter.burst=1;
 child.scale={.25,.25};
 sprite.particleChildren={child};
 emitter.burst=1;
 scene.layers={quad(32,24,64,48),sprite};
 PreparedScene linked;
 require(prepare(linked,scene,assets,width,height,0,error,PrepareTarget::Gpu),error);
 require(linked.layers.size()==3&&linked.layers[1].particleCaptureStart&&linked.layers[1].particleRefraction&&
         !linked.layers[2].particleCaptureStart&&!linked.layers[2].particleRefraction,
         "a refractive parent's child has ordinary sprite sampling");
 Canvas cpu(width,height);
 require(render(cpu,scene,assets,0,error),error);
 require(target.begin_frame({++frames,width,height,0}),"refractive parent target");
 require(renderer.draw(linked,target.framebuffer(),error)&&target.read_frame(),error);
 for(std::size_t at=0;at<cpu.pixels.size();++at)
  require(std::abs(int(cpu.pixels[at])-int(target.pixels()[at]))<=1,"refractive parent and child CPU/GPU RGBA");
 checked+=width*height;
 require(renderer.cleanup(),"particle refraction cleanup");
 std::puts("scene_quad particle refraction asymmetric normal passed");
}

// Independent integer recurrence, with no CPU effects/composite/raster calls.
// Fullscreen edges lie between pixel centers: every RGBA channel is checked,
// including dense overlaps, with no edge or transparent-RGB exemptions.
void denseFaintOverlap(GpuRenderer& target){
 Canvas opaque(1,1),faint(1,1);opaque.pixels={255,128,200,255};faint.pixels={255,128,200,2};
 const auto opaqueBefore=opaque.pixels,faintBefore=faint.pixels;
 const std::vector<const Canvas*> assets{&opaque,&faint};QuadRenderer renderer;std::string error;
 require(renderer.initialize(assets,error),error);
 auto run=[&](const char* label,size_t count,int asset,double alpha,const char* blend,bool effects,unsigned numerator,unsigned denominator,const char* path){
  Scene s;s.width=320;s.height=180;s.clearcolor={0,20/255.,40/255.,1};Layer l=quad(160,90,320,180,asset);l.alpha=alpha;l.blend=blend;
  if(effects){Effect first,second;first.type=second.type="opacity";first.alpha=.01;second.alpha=.51;l.effects={first,second};}
  s.layers.assign(count,l);PreparedScene p;require(prepare(p,s,assets,320,180,0,error,PrepareTarget::Gpu),error);
  unsigned expected[4]={0,20,40,255};const unsigned source[3]={255,128,200};
  for(size_t i=0;i<count;i++)for(int c=0;c<3;c++){
   const unsigned back=std::strcmp(blend,"lighter")==0?denominator:denominator-numerator;
   expected[c]=std::min(255u,(source[c]*numerator+expected[c]*back+denominator/2)/denominator);
  }
  require(target.begin_frame({++frames,320,180,0}),"dense begin");require(renderer.draw(p,target.framebuffer(),error),error);
  require(std::strcmp(renderer.last_path(),path)==0,std::string(label)+" unexpected guard path");
  require(renderer.last_gpu_effect_passes()==(effects?count*2:0)&&renderer.last_cpu_effect_layers()==0,"dense actual effect counts");require(target.read_frame(),"dense read");int maximum=0;
  for(size_t pixel=0;pixel<320u*180u;pixel++){for(int c=0;c<4;c++){
   const int delta=std::abs(int(target.pixels()[pixel*4+c])-int(expected[c]));maximum=std::max(maximum,delta);
   if(delta>2){std::fprintf(stderr,"dense %s count=%zu pixel=%zu c=%d expected=%u actual=%u\n",label,count,pixel,c,expected[c],target.pixels()[pixel*4+c]);std::abort();}
  }++checked;}
  std::printf("scene_quad dense=%s count=%zu path=%s max=%d all_RGBA=1 exclusions=0\n",label,count,path,maximum);
 };
 for(size_t n:{1,2,4,8,16,32,64}){
  run("two-quantized-opacity-passes",n,0,1,"source-over",true,2,255,"composite");
  run("transparent-source",n,1,1,"source-over",false,2,255,"composite");
  run("fractional-layer-alpha",n,0,2/255.,"source-over",false,2,255,"composite");
  run("decimal-layer-alpha",n,0,.01,"source-over",false,1,100,"composite");
  run("transparent-lighter",n,1,1,"lighter",false,2,255,"composite");
 }
 run("opaque-lighter-conservative",2,0,1,"lighter",false,1,1,"composite");
 run("opaque-source-over-keeps-direct",64,0,1,"source-over",false,1,1,"direct-opaque");
 run("opaque-copy-keeps-direct",64,0,1,"copy",false,1,1,"direct-opaque");
 run("clamped-opaque-alpha-keeps-direct",2,0,2,"source-over",false,1,1,"direct-opaque");
 require(opaque.pixels==opaqueBefore&&faint.pixels==faintBefore,"dense source assets immutable");require(renderer.cleanup()&&renderer.cleanup(),"dense cleanup");
}
}
int main() {
 if(std::getenv("LIVESHELL_TEST_COPY_BACKGROUND_ONLY")){
  GpuRenderer target;
  assert(target.begin_frame({++frames,320,180,0}));
  copyBackgroundQuad(target);
  assert(target.cleanup());
  return 0;
 }
 Canvas source=pattern(16,12),second=pattern(7,9),detailImage=pattern(1920,1080,true),transparent(1,1);
 Canvas mask=pattern(3,5),otherMask=pattern(11,2),opacitySource=source;
 // Nonzero RGB under zero alpha must survive the source-sized effect pass.
 for(size_t i=0;i<opacitySource.pixels.size();i+=20)opacitySource.pixels[i+3]=0;
 // Only red determines opacity coverage; green/blue/alpha deliberately disagree.
 for(size_t i=0;i<mask.pixels.size();i+=4){mask.pixels[i]=uint8_t((i*37)%256);mask.pixels[i+1]=255;mask.pixels[i+2]=0;mask.pixels[i+3]=0;}
 for(size_t i=0;i<otherMask.pixels.size();i+=4){otherMask.pixels[i]=uint8_t(255-(i*19)%256);otherMask.pixels[i+1]=0;otherMask.pixels[i+2]=255;otherMask.pixels[i+3]=255;}
 transparent.pixels={127,213,71,0};
 // A distinctly different selected animation frame catches accidental primary
 // asset upload or frame-zero reuse.
 for(size_t i=0;i<second.pixels.size();i+=4){second.pixels[i]=29;second.pixels[i+1]=181;second.pixels[i+2]=97;second.pixels[i+3]=193;}
 const std::vector<const Canvas*> assets{&source,&second,&detailImage,&transparent,&mask,&otherMask,&opacitySource};
 const auto sourceBytes=source.pixels,secondBytes=second.pixels,maskBytes=mask.pixels,otherMaskBytes=otherMask.pixels,opacityBytes=opacitySource.pixels;
 GpuRenderer target;QuadRenderer renderer;std::string error;
 assert(target.begin_frame({++frames,320,180,0}));
 require(renderer.initialize(assets,error),error);
 // Direct must be the first draw, before any intermediate has storage. Switching
 // to fallback at the same extent catches stale shared width/height caches.
 Scene fast=base();fast.clearcolor[3]=1;fast.layers={quad(32,24,40,32,2)};
 fast.layers[0].alpha=1;fast.layers[0].color={.7,1,.4};
 compare(target,renderer,fast,assets,320,180,0,"first-direct-no-intermediate",false,2,"direct-opaque");
 Scene fallback=fast;fallback.clearcolor[3]=.4;
 compare(target,renderer,fallback,assets,320,180,0,"same-extent-first-fallback",false,2,"composite");
 compare(target,renderer,fast,assets,320,180,0,"same-extent-direct-again",false,2,"direct-opaque");
 fast.layers[0].asset=0;fast.layers[0].alpha=.63;
 for(const char* blend:{"source-over","lighter","multiply","screen"}){
  fast.layers[0].blend=blend;
  // Both layers sample translucent assets over an opaque destination. Overlap
  // exercises destination-dependent blends, tint and alpha together.
  fast.layers.push_back(quad(28,20,16,16,1));fast.layers.back().blend=blend;
  fast.layers.back().alpha=.43;fast.layers.back().color={.5,.8,1};
  compare(target,renderer,fast,assets,320,180,0,blend,false,2,"composite");
  fast.layers.pop_back();
 }
 fast.layers[0].blend="copy";fast.layers[0].asset=2;fast.layers[0].alpha=1;
 compare(target,renderer,fast,assets,640,360,0,"opaque-copy-resized-direct",false,2,"direct-opaque");
 fallback=fast;fallback.layers[0].asset=0;
 compare(target,renderer,fallback,assets,640,360,0,"nonopaque-copy-resized-fallback",false,2,"composite");
 fallback=fast;fallback.layers[0].alpha=.6;
 compare(target,renderer,fallback,assets,640,360,0,"opaque-copy-partial-opacity-fallback",false,2,"composite");
 for(const char* blend:{"source-in","destination-in","destination-out"}){
  fallback=fast;fallback.layers[0].blend=blend;
  compare(target,renderer,fallback,assets,640,360,0,blend,false,2,"composite");
 }
 fast.layers[0].blend="source-over";fast.layers[0].asset=2;fast.layers[0].alpha=1;
 Layer invisibleMask=quad(18,16,20,16);invisibleMask.blend="source-in";invisibleMask.visible=false;
 Layer collapsedMask=invisibleMask;collapsedMask.visible=true;collapsedMask.blend="destination-in";collapsedMask.scaleX=0;
 Layer zeroCopy=invisibleMask;zeroCopy.visible=true;zeroCopy.blend="copy";zeroCopy.alpha=0;
 fast.layers.push_back(invisibleMask);fast.layers.push_back(collapsedMask);fast.layers.push_back(zeroCopy);
 compare(target,renderer,fast,assets,1280,720,0,"skipped-mask-and-copy-preserve-direct",false,2,"direct-opaque");
 fallback=fast;fallback.clearcolor[3]=0;
 compare(target,renderer,fallback,assets,1280,720,0,"translucent-clear-after-direct-resize",false,2,"composite");
 compare(target,renderer,fast,assets,320,180,0,"direct-resize-after-fallback",false,2,"direct-opaque");
 Scene s=base();s.layers={quad(32,24,64,48)};
 compare(target,renderer,s,assets,320,180,0,"UV-upsample-alpha");
 s.layers[0].asset=2;
 compare(target,renderer,s,assets,320,180,0,"UV-downsample-alpha");s.layers[0].asset=0;
 s.layers[0].color={.31,.73,1.2};s.layers[0].alpha=.57;
 compare(target,renderer,s,assets,320,180,0,"tint-and-opacity");
 const char* blends[]={"source-over","copy","lighter","multiply","screen","source-in","destination-in","destination-out"};
 for(const char* blend:blends)for(double backdropAlpha:{0.,.4,1.}){
  s=base();s.clearcolor[3]=backdropAlpha;
  s.layers={quad(32,24,40,32)};s.layers[0].blend=blend;
  s.layers[0].alpha=.63;s.layers[0].color={.7,1,.4};
  compare(target,renderer,s,assets,320,180,0,blend);
  // Whole-frame source/destination-in must clear pixels outside the quad;
  // legacy zero-opacity layers instead retain their existing skip policy.
  s.layers[0].alpha=0;
  compare(target,renderer,s,assets,320,180,0,blend);
 }
 // Effects run at the selected source asset's dimensions, before resampling,
 // tint, layer alpha, and blending. A varying mask at unrelated dimensions
 // distinguishes that ordering from applying opacity in the quad fragment.
 Effect opacity;opacity.type="opacity";opacity.alpha=1.7;
 for(const char* blend:blends)for(double backdropAlpha:{.4,1.})for(int maskAsset:{-1,4}){
  s=base();s.clearcolor[3]=backdropAlpha;
  s.layers={quad(24,19,29,23,1),quad(35,26,39,31,6)};
  s.layers.back().blend=blend;s.layers.back().alpha=.43;s.layers.back().color={1.4,.37,.81};
  opacity.mask=maskAsset;s.layers.back().effects={opacity};
  const std::string label=std::string("opacity-")+blend+"-clear-"+std::to_string(backdropAlpha)+"-mask-"+std::to_string(maskAsset);
  compare(target,renderer,s,assets,320,180,0,label.c_str(),false,2,"composite",true);
 }
 s=base();s.layers={quad(32,24,51,37,6)};s.layers[0].effects={opacity};
 for(double alpha:{-1.,0.,.37,1.,2.7}){
  s.layers[0].effects[0].alpha=alpha;
  compare(target,renderer,s,assets,320,180,0,"opacity-alpha-clamp",false,2,nullptr,true);
 }
 // Even an opaque source and opaque clear use the conservative copy fallback
 // while an effect is present; the following no-effect draw may go direct.
 s=base();s.clearcolor[3]=1;s.layers={quad(32,24,64,48,2)};
 s.layers[0].blend="copy";s.layers[0].effects={opacity};s.layers[0].effects[0].mask=-1;
 compare(target,renderer,s,assets,320,180,0,"opacity-opaque-copy-fallback",false,2,"composite",true);
 s.layers[0].effects.clear();
 compare(target,renderer,s,assets,320,180,0,"no-effect-copy-after-opacity",false,2,"direct-opaque");
 s=base();s.layers={quad(29,21,37,25,6)};s.layers[0].angle=31;s.layers[0].scaleX=-.8;s.layers[0].scaleY=1.2;
 s.layers[0].alpha=.61;s.layers[0].color={.31,1.3,.71};s.layers[0].effects={opacity};
 s.layers[0].frames={{6,.25},{1,.75}};
 s.layers[0].effects[0].mask=4;s.layers[0].effects[0].maskFrames={{4,.25},{5,.75}};
 for(double time:{0.,.249999,.25,.250001,.999999,1.,-.000001}){
  PreparedScene selected;require(prepare(selected,s,assets,640,360,time,error,PrepareTarget::Gpu),error);
  const bool first=(time>=0&&time<.25)||time==1;
  assert(selected.layers[0].asset==(first?6:1));assert(selected.layers[0].effects[0].mask==(first?4:5));
  compare(target,renderer,s,assets,640,360,time,"opacity-transformed-source-and-mask-frame-boundaries",true,2,nullptr,true);
 }
 s=base();s.layers={quad(23,20,29,23,6),quad(37,28,31,27,1)};
 s.layers[0].effects={opacity};s.layers[1].effects={opacity};
 s.layers[0].effects[0].mask=4;s.layers[1].effects[0].mask=5;
 s.layers[1].effects[0].alpha=.27;s.layers[1].color={.9,.4,1.1};
 for(int width:{320,640,320})
  compare(target,renderer,s,assets,width,width*9/16,0,"opacity-consecutive-different-source-sizes-resize",false,2,nullptr,true);
 s=base();s.layers={quad(32,24,64,48,1),quad(32,24,20,16)};
 s.layers.back().blend="copy";
 compare(target,renderer,s,assets,320,180,0,"copy-preserves-outside-coverage");
 s.layers.back().asset=3;
 compare(target,renderer,s,assets,320,180,0,"transparent-copy-clears-only-coverage");
 for(double scale:{-1.,-.5,0.,1e-14,.5,1.}){
  s=base();s.layers={quad(32,24,40,32)};s.layers[0].scaleX=scale;s.layers[0].scaleY=-1;
  compare(target,renderer,s,assets,320,180,0,"negative-and-collapsed-scale");
 }
 s=base();s.layers={quad(29,21,37,25)};s.layers[0].angle=31;
 compare(target,renderer,s,assets,640,360,0,"rotated-UV",true);
 s=base();Node child,parent;child.parent=1;child.x=3;child.y=-2;
 parent.x=29;parent.y=25;parent.angle=12;parent.scaleX=-1;parent.scaleY=.8;
 s.nodes={child,parent};s.cameraX=2;s.cameraY=-1;s.cameraAngle=7;
 s.layers={quad(0,0,31,23)};s.layers[0].node=0;
 s.layers[0].frames={{0,.25},{1,.75}};s.layers[0].animationRate=1;
 for(double time:{0.,.25,.99,1.,-.1})compare(target,renderer,s,assets,640,360,time,"hierarchy-camera-sequence",true);
 s=base(1920,1080);s.layers={quad(960,540,1920,1080,2)};
 compare(target,renderer,s,assets,1920,1080,0,"native-1080p-single-pixel-detail",false,1);
 // The high-resolution source alternates individual columns and rows. Check
 // several adjacent pixels explicitly, beyond merely matching a blurred CPU.
 assert(target.pixels()[0]==17&&target.pixels()[4]==231);
 assert(target.pixels()[1]==43&&target.pixels()[size_t(1920)*4+1]==199);
 for(int i=0;i<3;++i)compare(target,renderer,base(),assets,320<<i,180<<i,0,"resize-cache");
 s=base();s.layers={quad(32,24,32,24),quad(20,20,10,10,1)};PreparedScene valid;
 require(prepare(valid,s,assets,320,180,0,error,PrepareTarget::Gpu),error);
 auto bad=valid;Effect effect;effect.type="opacity";
 bad.layers.back().effects.assign(liveshell_source_shader::maxLayerEffects+1,effect);
 unchanged(target,renderer,bad,assets.size());
 Effect unsupported=effect;unsupported.type="arbitrary-material";
 bad=valid;bad.layers.back().effects={effect,unsupported};unchanged(target,renderer,bad,assets.size());
 for(double alpha:{std::numeric_limits<double>::quiet_NaN(),std::numeric_limits<double>::infinity(),1e10}){
  bad=valid;effect.alpha=alpha;bad.layers.back().effects={effect};unchanged(target,renderer,bad,assets.size());
 }
 effect.alpha=.5;
 for(int maskAsset:{-2,99}){
  bad=valid;effect.mask=maskAsset;bad.layers.back().effects={effect};unchanged(target,renderer,bad,assets.size());
 }
 effect.mask=-1;
 for(const char* name:{"arbitrary-material","unknown-effect"}){
  bad=valid;effect.type=name;bad.layers.back().effects={effect};unchanged(target,renderer,bad,assets.size());
 }
 bad=valid;bad.layers.back().puppet=0;unchanged(target,renderer,bad,assets.size());
 bad=valid;bad.geometry.back().vertices.resize(3);unchanged(target,renderer,bad,assets.size());
 bad=valid;bad.layers.back().asset=99;unchanged(target,renderer,bad,assets.size());
 bad=valid;bad.layers.back().asset=-2;unchanged(target,renderer,bad,assets.size());
 bad=valid;bad.layers.back().colorBlendMode=33;unchanged(target,renderer,bad,assets.size());
 bad=valid;bad.layers.back().asset=-1;bad.layers.back().colorBlendMode=11;unchanged(target,renderer,bad,assets.size());
 bad=valid;bad.geometry.pop_back();unchanged(target,renderer,bad,assets.size());
 bad=valid;bad.layers.back().blend="unknown";unchanged(target,renderer,bad,assets.size());
 bad=valid;bad.layers.back().x=std::numeric_limits<double>::quiet_NaN();unchanged(target,renderer,bad,assets.size());
 bad=valid;bad.outputWidth=2049;unchanged(target,renderer,bad,assets.size());
 bad=valid;bad.layers.resize(maxOrdinaryLayers+1);bad.geometry.resize(maxOrdinaryLayers+1);
 unchanged(target,renderer,bad,assets.size());
 assert(source.pixels==sourceBytes&&second.pixels==secondBytes&&mask.pixels==maskBytes&&otherMask.pixels==otherMaskBytes&&opacitySource.pixels==opacityBytes);
 assert(target.make_current());assert(renderer.cleanup()&&renderer.cleanup());
 Canvas invalid(1,1);invalid.pixels.pop_back();QuadRenderer rejected;
 assert(!rejected.initialize({&invalid},error)&&!error.empty());assert(rejected.cleanup());
 QuadRenderer nullAsset;assert(!nullAsset.initialize({nullptr},error)&&!error.empty());assert(nullAsset.cleanup());
 QuadRenderer overBudget;assert(!overBudget.initialize(std::vector<const Canvas*>(1025,&source),error)&&!error.empty());assert(overBudget.cleanup());
 QuadRenderer overBytes;assert(!overBytes.initialize(std::vector<const Canvas*>(5,&detailImage),error)&&!error.empty());assert(overBytes.cleanup());
 Canvas oversized(2049,1);QuadRenderer overDimensions;
 assert(!overDimensions.initialize({&oversized},error)&&!error.empty());assert(overDimensions.cleanup());
 // A fresh consumer re-uploads and draws after the previous consumer teardown;
 // abandon_context must also be idempotent without a current GL context.
 QuadRenderer replacement;require(replacement.initialize(assets,error),error);
 s=base();s.layers={quad(32,24,64,48)};
 compare(target,replacement,s,assets,320,180,0,"replacement-after-cleanup");
 s.layers[0].effects={opacity};s.layers[0].effects[0].mask=5;
 compare(target,replacement,s,assets,320,180,0,"opacity-replacement-after-cleanup",false,2,nullptr,true);
 assert(replacement.cleanup()&&replacement.cleanup());assert(glGetError()==GL_NO_ERROR);
 denseFaintOverlap(target);
 generatedSolidQuads(target);
 extentTextureReuse();
 copyBackgroundQuad(target);
 colorBlendQuads(target);
 particleAtlasQuads(target);
 particleTrailQuads(target);
 particleSnapshots(target);
 particleDrawBatches(target);
 particleOverbright(target);
 particleRefraction(target);
 assert(target.cleanup());renderer.abandon_context();renderer.abandon_context();
 std::printf("scene_quad_gpu result=PASS frames=%u checked_pixels=%llu edge_pixels_excluded=%llu opacity_fully_transparent_rgb_channels_excluded=%llu\n",frames,checked,skipped,transparentRgbChannels);
}
