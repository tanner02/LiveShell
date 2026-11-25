#include "../src/liveshell_layers.hpp"
#include "../src/liveshell_prepared_scene.hpp"
#include <cstdlib>
#include <iostream>
using namespace liveshell_layers;
static unsigned checks=0;
static void check(bool okay,const char* why){++checks;if(!okay){std::cerr<<"text_scene FAIL "<<why<<'\n';std::exit(1);}}
static bool near(double a,double b){return std::abs(a-b)<1e-9;}
static Scene source(){
 Scene s;s.width=20;s.height=10;
 Font f;f.asset=0;f.atlasWidth=8;f.atlasHeight=4;f.em=2;f.ascent=2;
 f.glyphs={{32,0,0,0,0,0,0,3},{65,0,0,2,2,0,2,3},{66,4,0,2,2,0,2,3}};s.fonts={f};
 Layer l;l.font=0;l.asset=0;l.text="AB";l.fontSizePx=2;l.width=8;l.height=6;l.x=10;l.y=5;s.layers={l};return s;
}
static void geometry(const PreparedScene& p){
 check(p.layers.size()==1&&p.geometry.size()==1,"one resolved layer");
 const auto& l=p.layers[0];const auto& m=p.geometry[0];
 check(l.puppet==0&&l.font==-1&&l.text.empty(),"no source font or text in prepared layer");
 check(m.vertices.size()==8&&m.indices==std::vector<uint32_t>({0,1,2,0,2,3,4,5,6,4,6,7}),"two indexed quads");
 const double x[]={7,9,9,7,10,12,12,10},y[]={6,6,4,4,6,6,4,4};
 const double u[]={0,.25,.25,0,.5,.75,.75,.5},v[]={.5,.5,0,0,.5,.5,0,0};
 for(unsigned i=0;i<8;i++)check(near(m.vertices[i].x,x[i])&&near(m.vertices[i].y,y[i])&&near(m.vertices[i].u,u[i])&&near(m.vertices[i].v,v[i]),"hand-computed XYUV");
}
int main(){
 Canvas atlas(8,4);for(size_t i=0;i<atlas.pixels.size();i+=4){atlas.pixels[i]=255;atlas.pixels[i+1]=255;atlas.pixels[i+2]=255;}
 // Deliberately asymmetric ink and hidden RGB test actual UV/cell order.
 for(int y=0;y<2;y++)for(int x=0;x<2;x++){const size_t a=(y*8+x)*4,b=(y*8+x+4)*4;atlas.pixels[a]=30+40*x;atlas.pixels[a+1]=80+50*y;atlas.pixels[a+3]=100+40*x+20*y;atlas.pixels[b]=200-30*x;atlas.pixels[b+1]=50+60*y;atlas.pixels[b+3]=255;}
 const auto original=atlas.pixels;const std::vector<const Canvas*> assets{&atlas};std::string error;Scene s=source();PreparedScene p;
 check(prepare(p,s,assets,20,10,0,error),error.c_str());geometry(p);
 check(s.layers[0].font==0&&s.layers[0].text=="AB"&&atlas.pixels==original,"source untouched");
 Canvas out(20,10);check(render(out,s,assets,0,error),error.c_str());
 // At integer placement, each destination pixel is the exact atlas pixel center.
 for(int y=0;y<10;y++)for(int x=0;x<20;x++){
  int ax=-1;if(y>=4&&y<6){if(x>=7&&x<9)ax=x-7;else if(x>=10&&x<12)ax=x-10+4;}
  const size_t dst=(y*20+x)*4;check(out.pixels[dst+3]==255,"opaque clear");
  for(int k=0;k<3;k++){const size_t src=ax<0?0:((y-4)*8+ax)*4;const uint8_t want=ax<0?0:liveshell_canvas::byte(atlas.pixels[src+k]*atlas.pixels[src+3]/255.0);check(out.pixels[dst+k]==want,"independent integer pixel oracle");}
 }
 std::vector<uint8_t> wire,wire2;check(liveshell_prepared::encode_scene(p,1,wire,error),error.c_str());PreparedScene decoded;
 check(liveshell_prepared::decode_scene(wire.data(),wire.size(),1,decoded,error),error.c_str());geometry(decoded);
 check(liveshell_prepared::encode_scene(decoded,1,wire2,error)&&wire==wire2,"resolved wire canonical round trip");
 auto dirty=p;dirty.layers[0].font=0;wire2={9};check(!liveshell_prepared::encode_scene(dirty,1,wire2,error)&&wire2==std::vector<uint8_t>{9},"source font cannot silently serialize");
 dirty=p;dirty.layers[0].text="AB";check(!liveshell_prepared::encode_scene(dirty,1,wire2,error),"source text cannot silently serialize");
 // Mirror, hierarchy, camera: manually transform old hand-computed local points.
 s.nodes.resize(2);s.nodes[0].parent=1;s.nodes[0].x=1;s.nodes[0].y=2;s.nodes[0].angle=90;s.nodes[0].scaleX=-1;
 s.nodes[1].x=4;s.nodes[1].y=3;s.nodes[1].scaleX=2;s.layers[0].node=0;s.layers[0].x=0;s.layers[0].y=0;
 s.cameraX=2;s.cameraY=1;s.cameraAngle=90;
 check(prepare(p,s,assets,100,50,0,error,PrepareTarget::Gpu),error.c_str());
 const double lx[]={-3,-1,-1,-3,0,2,2,0},ly[]={-1,-1,1,1,-1,-1,1,1};
 // Parent+child world=(6,5), scale=(-2,1),angle90; camera =>(4,-4),angle0.
 for(unsigned i=0;i<8;i++)check(near(p.geometry[0].vertices[i].x,(4-2*lx[i])*5)&&near(p.geometry[0].vertices[i].y,(14-ly[i])*5),"hand-computed world/camera transform");
 s=source();
 for(const std::string text:{"","   ","A","B","AB"}){s.layers[0].text=text;check(prepare(p,s,assets,20,10,0,error),error.c_str());check(p.layers[0].visible&&p.layers[0].puppet==0,"empty does not hide source permanently");check(p.geometry[0].vertices.size()==(text==""||text=="   "?0:text.size()*4),"live replacement geometry");}
 s.layers[0].text.assign(128,'A');check(prepare(p,s,assets,20,10,0,error,PrepareTarget::Gpu),error.c_str());check(p.geometry[0].vertices.size()==512&&p.geometry[0].indices.size()==768,"128-character limit inclusive");
 s.layers.assign(128,s.layers[0]);check(prepare(p,s,assets,20,10,0,error,PrepareTarget::Gpu),error.c_str());size_t count=0;for(const auto& m:p.geometry)count+=m.vertices.size();check(count==65536,"shared global vertex limit inclusive");
 s=source();check(prepare(p,s,assets,20,10,0,error),error.c_str());const auto stable=p.geometry[0].vertices[0].x;
 auto reject=[&](Scene bad){const auto before=out.pixels;check(!prepare(p,bad,assets,20,10,0,error),"invalid candidate rejected");check(!error.empty()&&p.geometry[0].vertices[0].x==stable,"prepared output unchanged");check(!render(out,bad,assets,0,error)&&out.pixels==before,"CPU output unchanged");};
 auto bad=s;bad.fonts.resize(17);reject(bad);
 bad=s;bad.fonts[0].asset=1;reject(bad);bad=s;bad.fonts[0].glyphs.push_back(bad.fonts[0].glyphs[1]);reject(bad);
 bad=s;bad.fonts[0].glyphs[1].width=9;reject(bad);bad=s;bad.layers[0].font=1;reject(bad);
 bad=s;bad.layers[0].asset=1;reject(bad);bad=s;bad.layers[0].font=-1;reject(bad);
 bad=s;bad.layers[0].text="C";reject(bad);bad=s;bad.layers[0].text.assign(129,'A');reject(bad);
 bad=s;bad.layers[0].text="A\nB";reject(bad);bad=s;bad.layers[0].text=std::string("A\0B",3);reject(bad);
 bad=s;bad.layers[0].fontSizePx=0;reject(bad);bad=s;bad.layers[0].textPadding=4;reject(bad);
 bad=s;bad.layers[0].textHorizontal=static_cast<liveshell_text::Horizontal>(8);reject(bad);
 bad=s;bad.layers[0].frames={{0,1}};reject(bad);bad=s;bad.layers[0].effects.resize(1);reject(bad);
 bad=s;bad.layers[0].puppetAnimations.resize(1);reject(bad);bad=s;bad.layers[0].puppet=0;reject(bad);
 // Same normalized UVs apply to proportionally scaled proxy rasters.
 Canvas proxy(4,2);check(prepare(p,s,{&proxy},20,10,0,error),error.c_str());geometry(p);
 check(atlas.pixels==original,"atlas stays immutable");std::cout<<"text_scene PASS checks="<<checks<<'\n';
}

