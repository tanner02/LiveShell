#include "../src/liveshell_layers.hpp"
#include "../src/liveshell_prepared_scene.hpp"
#include <cassert>
#include <iostream>
#include <limits>
using namespace liveshell_layers;
static Layer full(int asset=0) {Layer l;l.asset=asset;l.x=2;l.y=2;l.width=4;l.height=4;return l;}
static Canvas solid(int width,int height,uint8_t r,uint8_t g,uint8_t b,uint8_t a=255) {
 Canvas result(width,height);
 for(size_t i=0;i<result.pixels.size();i+=4){result.pixels[i]=r;result.pixels[i+1]=g;result.pixels[i+2]=b;result.pixels[i+3]=a;}
 return result;
}
static void generatedSolidChecks() {
 Canvas out(4,4);
 Scene scene;scene.width=4;scene.height=4;scene.clearcolor={0,0,0,0};
 Layer layer=full(solidSourceAsset);
 layer.color={0,.5,.25};layer.alpha=.25;
 Effect tint;tint.type="tint";tint.tint=liveshell_tint::Params{30,{1,0,0},1,true};
 layer.effects={tint};scene.layers={layer};
 std::string error;
 assert(render(out,scene,{},0,error));
 assert((std::array{out.pixels[0],out.pixels[1],out.pixels[2],out.pixels[3]}==std::array<uint8_t,4>{128,0,0,64}));
 // Stock Normal Tint can produce opacity even when the base has zero alpha.
 scene.layers[0].alpha=0;
 scene.layers[0].effects[0].tint->blendMode=0;
 assert(render(out,scene,{},0,error));
 assert((std::array{out.pixels[0],out.pixels[1],out.pixels[2],out.pixels[3]}==std::array<uint8_t,4>{255,0,0,255}));
 scene.layers[0].effects.clear();
 assert(render(out,scene,{},0,error)&&out.pixels[3]==0);
 scene.layers[0].width=4.5;
 assert(!render(out,scene,{},0,error));
}
static void hierarchyChecks() {
 Canvas source(2,2),out(8,8),expected(8,8);
 source.pixels={255,0,0,255,0,255,0,255,0,0,255,255,255,255,255,255};
 Scene scene;scene.width=8;scene.height=8;
 // Child precedes parent; anisotropic and reflected scale, plus rotation.
 Node child;child.parent=2;child.x=1;child.y=-1;child.scaleX=-.5;child.scaleY=2;child.angle=30;
 Node root;root.x=4;root.y=3;root.scaleX=2;root.scaleY=.5;root.angle=90;
 Node middle;middle.parent=1;middle.x=1;middle.y=2;middle.scaleX=.5;middle.scaleY=2;middle.angle=-30;
 scene.nodes={child,root,middle};
 Layer l;l.node=0;l.x=.5;l.y=.5;l.width=2;l.height=2;l.angle=15;scene.layers={l};
 std::string error;assert(render(out,scene,{&source},0,error));
 Scene flat=scene;flat.nodes.clear();flat.layers[0].node=-1;
 // middle=(3,5), scale=(1,1), angle=60; child=(4.366,5.366), scale=(-.5,2), angle=90.
 flat.layers[0].x=3+std::sqrt(3.0)/2+.5-1;
 flat.layers[0].y=5+std::sqrt(3.0)/2-.5-.25;
 flat.layers[0].scaleX=-.5;flat.layers[0].scaleY=2;flat.layers[0].angle=105;
 assert(render(expected,flat,{&source},0,error));assert(out.pixels==expected.pixels);
 scene.nodes[1].visible=false;assert(render(out,scene,{&source},0,error));
 for(size_t i=0;i<out.pixels.size();i+=4)assert(out.pixels[i]==0&&out.pixels[i+3]==255);
 const auto before=out.pixels;
 scene.nodes[1].parent=0;assert(!render(out,scene,{&source},0,error));assert(out.pixels==before);
 scene.nodes[1].parent=-1;scene.nodes[0].parent=3;assert(!render(out,scene,{&source},0,error));assert(out.pixels==before);
 scene.nodes[0].parent=2;scene.nodes[1].scaleX=1e9;scene.nodes[2].scaleX=2;assert(!render(out,scene,{&source},0,error));assert(out.pixels==before);
 scene.nodes.resize(513);assert(!render(out,scene,{&source},0,error));assert(out.pixels==before);
 scene.nodes.assign(1,Node{});scene.layers[0].node=1;assert(!render(out,scene,{&source},0,error));assert(out.pixels==before);
 scene.layers[0].node=0;scene.nodes[0].angle=std::numeric_limits<double>::quiet_NaN();assert(!render(out,scene,{&source},0,error));assert(out.pixels==before);
 // The maximum valid chain is bounded and does not depend on recursion.
 scene.nodes.assign(512,Node{});for(int i=0;i<511;i++)scene.nodes[i].parent=i+1;
 assert(render(out,scene,{&source},0,error));
}
static void animationChecks() {
 Canvas red=solid(1,1,255,0,0),green=solid(4,4,0,255,0),blue=solid(2,2,0,0,255),out(4,4);
 Scene scene;scene.width=4;scene.height=4;scene.layers={full()};
 scene.layers[0].frames={{0,.25},{1,.5},{2,.25}};scene.layers[0].asset=99; // Frames override the legacy fallback asset.
 std::string error;
 const auto check=[&](double time,int channel){assert(render(out,scene,{&red,&green,&blue},time,error));assert(out.pixels[channel]==255);};
 check(0,0);check(.249,0);check(.25,1);check(.749,1);check(.75,2);check(1,0);check(1.25,1);check(-.25,2);
 scene.layers[0].animationRate=2;check(.125,1);check(.5,0);
 scene.layers[0].animationRate=0;check(100,0);
 scene.layers[0].animationRate=std::numeric_limits<double>::max();check(std::numeric_limits<double>::max(),0);
 scene.layers[0].animationRate=1;
 Effect spin;spin.type="spin";spin.speed=0;scene.layers[0].effects={spin};check(.25,1);
 Layer shared=scene.layers[0];shared.width=2;shared.x=3;scene.layers[0].width=2;scene.layers[0].x=1;scene.layers.push_back(shared);
 check(.75,2);assert(out.pixels[2]==255&&out.pixels[14]==255);
 const auto before=out.pixels;
 const auto invalid=[&](){assert(!render(out,scene,{&red,&green,&blue},0,error));assert(out.pixels==before);};
 scene.layers[0].frames[1].asset=3;invalid();scene.layers[0].frames[1].asset=1;
 for(double duration:{0.0,-1.0,std::numeric_limits<double>::infinity(),std::numeric_limits<double>::quiet_NaN()}){scene.layers[0].frames[1].duration=duration;invalid();}
 scene.layers[0].frames[1].duration=.5;scene.layers[0].frames.resize(4097);invalid();
 scene.layers[0].frames={{0,.25}};scene.layers[0].animationRate=-1;invalid();
}
static void blendChecks() {
 using liveshell_canvas::Blend;
 const std::vector<std::pair<std::string,Blend>> blends={{"multiply",Blend::Multiply},{"screen",Blend::Screen},{"source-in",Blend::SourceIn},{"destination-in",Blend::DestinationIn},{"destination-out",Blend::DestinationOut}};
 Canvas source=solid(1,1,200,80,150,128),out(4,4);
 for(const auto& mode:blends)for(double alpha:{0.0,.5,1.0})for(double backdropAlpha:{0.0,.5,1.0}) {
  Scene scene;scene.width=4;scene.height=4;scene.clearcolor={40/255.0,160/255.0,220/255.0,backdropAlpha};scene.layers={full()};
  scene.layers[0].blend=mode.first;scene.layers[0].alpha=alpha;scene.layers[0].width=2;scene.layers[0].height=2;
  std::string error;assert(render(out,scene,{&source},0,error));
  Canvas expected=solid(4,4,40,160,220,liveshell_canvas::byte(backdropAlpha*255));
  expected.state.blend=mode.second;expected.state.globalAlpha=alpha;
  expected.fillRect(1,1,2,2,liveshell_canvas::Paint(liveshell_canvas::Color{200,80,150,128}));
  assert(out.pixels==expected.pixels);
 }
}
static void scaleCrossingChecks() {
 Canvas red=solid(2,2,255,0,0),green=solid(2,2,0,255,0),out(4,4);
 Scene scene;scene.width=4;scene.height=4;
 Layer animated=full();animated.x=1;animated.width=2;
 scene.layers={full(1),animated};std::string error;
 assert(render(out,scene,{&red,&green},0,error));const auto expanded=out.pixels;
 for(int y=0;y<4;y++){
  assert(expanded[(y*4)*4]==255);
  assert(expanded[(y*4+3)*4+1]==255);
 }
 // Check each local axis and each node axis through a collapse, reflection,
 // and recovery. Exact expected RGBA bytes also check the pixel range/content.
 for(bool hierarchy:{false,true})for(bool xAxis:{false,true}) {
  scene.nodes.clear();scene.layers[1]=animated;
  if(hierarchy){Node n;n.x=animated.x;n.y=animated.y;scene.nodes={n};scene.layers[1].node=0;scene.layers[1].x=0;scene.layers[1].y=0;}
  for(double scale:{1.0,1e-300,0.0,-1.0,1.0}) {
   if(hierarchy){if(xAxis)scene.nodes[0].scaleX=scale;else scene.nodes[0].scaleY=scale;}
   else {if(xAxis)scene.layers[1].scaleX=scale;else scene.layers[1].scaleY=scale;}
   assert(render(out,scene,{&red,&green},scale,error));assert(error.empty());
   if(std::abs(scale)<1e-12) {
    for(size_t i=0;i<out.pixels.size();i+=4)assert(out.pixels[i]==0&&out.pixels[i+1]==255&&out.pixels[i+2]==0&&out.pixels[i+3]==255);
   }else assert(out.pixels==expanded);
  }
 }
 // Parent scale products can underflow to a valid collapsed world transform.
 scene.nodes.assign(2,Node{});scene.nodes[0].parent=1;
 scene.nodes[0].scaleX=1e-200;scene.nodes[1].scaleX=1e-200;
 scene.layers[1]=animated;scene.layers[1].node=0;
 assert(render(out,scene,{&red,&green},0,error));
 for(size_t i=0;i<out.pixels.size();i+=4)assert(out.pixels[i]==0&&out.pixels[i+1]==255&&out.pixels[i+3]==255);
 const auto before=out.pixels;
 scene.nodes[1].scaleX=std::numeric_limits<double>::infinity();
 assert(!render(out,scene,{&red,&green},0,error));assert(out.pixels==before);
 scene.nodes[0].scaleX=1e9;scene.nodes[1].scaleX=1e9;
 assert(!render(out,scene,{&red,&green},0,error));assert(out.pixels==before);
}
static void meshWorkChecks() {
 Canvas source=solid(1,1,255,0,0),out(64,64);const auto before=out.pixels;
 Scene scene;scene.width=4;scene.height=4;scene.layers={full()};scene.layers[0].puppet=0;
 liveshell_puppet2d::Model model;model.vertices.resize(3);
 model.vertices[0].x=-2;model.vertices[0].y=-2;
 model.vertices[1].x=2;model.vertices[1].y=-2;
 model.vertices[2].x=-2;model.vertices[2].y=2;
 for(int i=0;i<32768;i++)model.indices.insert(model.indices.end(),{0,1,2});
 std::string error;assert(liveshell_puppet2d::prepare(model,error));scene.puppets.push_back(model);
 assert(!render(out,scene,{&source},0,error));assert(error=="mesh pixel work budget exceeded");assert(out.pixels==before);
 // Collapsed and off-screen geometry has no candidate pixel work.
 scene.layers[0].scaleX=0;assert(render(out,scene,{&source},0,error));
 scene.layers[0].scaleX=1;scene.layers[0].x=100;assert(render(out,scene,{&source},0,error));
}
static void vertexSkewChecks() {
 Canvas source=solid(1,1,255,0,0),out(8,8);
 Scene scene;scene.width=8;scene.height=8;
 Layer layer=full();layer.x=4;layer.y=4;scene.layers={layer};
 const std::size_t beyondOriginalQuad=(2*8+6)*4;
 std::string error;
 assert(render(out,scene,{&source},0,error));
 assert(out.pixels[beyondOriginalQuad]==0);

 scene.layers[0].vertexSkew=std::array<double,4>{.5,-.25,.25,-.25};
 PreparedScene frame;
 assert(prepare(frame,scene,{&source},8,8,0,error));
 const std::array<liveshell_mesh2d::Vertex,4> corners{{
  {4,1,0,0},{8,3,1,0},{1,5,0,1},{5,7,1,1}
 }};
 const auto checkGeometry=[&](const PreparedScene& prepared){
  assert(prepared.layers.size()==1&&prepared.geometry.size()==1);
  assert(prepared.layers[0].planarMesh);
  const auto& mesh=prepared.geometry[0];
  assert(mesh.vertices.size()==corners.size());
  assert((mesh.indices==decltype(mesh.indices){0,1,2,2,1,3}));
  for(std::size_t i=0;i<corners.size();++i){
   const auto& actual=mesh.vertices[i];const auto& expected=corners[i];
   assert(actual.x==expected.x&&actual.y==expected.y&&actual.u==expected.u&&actual.v==expected.v);
  }
 };
 checkGeometry(frame);
 std::vector<std::uint8_t> wire;
 assert(liveshell_prepared::encode_scene(frame,1,wire,error));
 PreparedScene decoded;
 assert(liveshell_prepared::decode_scene(wire.data(),wire.size(),1,decoded,error));
 checkGeometry(decoded);
 assert(render(out,scene,{&source},0,error));
 assert(out.pixels[beyondOriginalQuad]==255);
}
int main(){
 generatedSolidChecks();
 meshWorkChecks();
 vertexSkewChecks();
 hierarchyChecks();animationChecks();blendChecks();scaleCrossingChecks();
 Canvas red(2,2),out(4,4);for(size_t i=0;i<red.pixels.size();i+=4){red.pixels[i]=255;red.pixels[i+3]=255;}
 Scene scene;scene.width=4;scene.height=4;scene.layers.push_back(full());std::string error;
 assert(render(out,scene,{&red},0,error));assert(out.pixels[0]==255&&out.pixels[3]==255);
 out.state.globalAlpha=.25;scene.layers[0].alpha=.5;assert(render(out,scene,{&red},0,error));assert(out.pixels[0]==128&&out.pixels[3]==255);assert(out.state.globalAlpha==.25);
 // Cartesian placement and positive angle: a centered 2x2 quad moves upward.
 scene.layers[0]=full();scene.layers[0].width=2;scene.layers[0].height=2;scene.layers[0].x=1;scene.layers[0].y=3;
 assert(render(out,scene,{&red},0,error));assert(out.pixels[0]==255&&out.pixels[4*12]==0);
 Canvas split(2,2);split.pixels={255,0,0,255,0,255,0,255,0,0,255,255,255,255,255,255};
 scene.layers[0]=full();assert(render(out,scene,{&split},0,error));const auto baseline=out.pixels;
 scene.layers[0].angle=180;assert(render(out,scene,{&split},0,error));assert(out.pixels!=baseline&&out.pixels[0]>200&&out.pixels[1]>200);
 scene.layers[0].angle=0;Effect spin;spin.type="spin";spin.speed=1;spin.masksize=2;scene.layers[0].effects={spin};assert(render(out,scene,{&split},0,error));const auto zero=out.pixels;assert(render(out,scene,{&split},1,error));assert(out.pixels!=zero);
 // A zero radial mask leaves corners fixed while a large mask warps them.
 spin.masksize=0;spin.feather=0;scene.layers[0].effects={spin};assert(render(out,scene,{&split},1,error));assert(out.pixels[0]==baseline[0]);
 Effect pulse;pulse.type="pulse";pulse.speed=1;pulse.tintlow={0,0,0};pulse.tinthigh={1,1,1};scene.layers[0].effects={pulse};assert(render(out,scene,{&red},0,error));const auto dark=out.pixels;assert(render(out,scene,{&red},3.141592653589793,error));assert(out.pixels!=dark&&out.pixels[0]>250);
 pulse.amount=2;pulse.phase=.5;pulse.speed=0;spin.masksize=2;scene.layers[0].effects={pulse,spin};assert(render(out,scene,{&split},1,error));const auto ordered=out.pixels;scene.layers[0].effects={spin,pulse};assert(render(out,scene,{&split},1,error));assert(out.pixels!=ordered);
 scene.layers[0].effects.clear();scene.layers[0].color={.5,1,1};assert(render(out,scene,{&red},0,error));assert(out.pixels[0]==128);
 Layer top=full();top.alpha=.5;top.color={0,1,1};scene.layers.push_back(top);assert(render(out,scene,{&red},0,error));assert(out.pixels[0]==64);scene.layers.back().blend="lighter";scene.layers.back().color={1,1,1};assert(render(out,scene,{&red},0,error));assert(out.pixels[0]>240);
 scene.layers.back().blend="copy";scene.layers.back().alpha=1;scene.layers.back().width=1;scene.layers.back().height=1;scene.layers.back().x=.5;scene.layers.back().y=3.5;assert(render(out,scene,{&red},0,error));assert(out.pixels[0]==255&&out.pixels[4*15]==128);
 const auto before=out.pixels;scene.layers.back().asset=3;assert(!render(out,scene,{&red},0,error));assert(out.pixels==before&&!error.empty());scene.layers.pop_back();
 assert(!render(out,scene,{&red},std::numeric_limits<double>::quiet_NaN(),error));assert(render(out,scene,{&red},std::numeric_limits<double>::max(),error));
 scene.layers[0].effects.resize(17);assert(!render(out,scene,{&red},0,error));scene.layers[0].effects.clear();scene.layers[0].width=std::numeric_limits<double>::infinity();assert(!render(out,scene,{&red},0,error));
 scene.layers[0]=full();scene.layers[0].scaleX=1e-300;assert(render(out,scene,{&red},0,error));for(size_t i=0;i<out.pixels.size();i+=4)assert(out.pixels[i]==0&&out.pixels[i+1]==0&&out.pixels[i+2]==0&&out.pixels[i+3]==255);scene.layers[0]=full();red.pixels.pop_back();assert(!render(out,scene,{&red},0,error));
 std::cout<<"layers compositor checks passed\n";
}
