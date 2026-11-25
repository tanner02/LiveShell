#include "../src/liveshell_layers.hpp"
#include <cassert>
#include <iostream>
#include <limits>
using namespace liveshell_layers;
static bool near(double a,double b){return std::abs(a-b)<1e-9;}
static Layer layer(){Layer l;l.x=2;l.y=2;l.width=4;l.height=4;return l;}
static liveshell_puppet2d::Model model(){
 liveshell_puppet2d::Model m;m.vertices.resize(4);
 m.vertices[0].x=-2;m.vertices[0].y=-2;
 m.vertices[1].x=2;m.vertices[1].y=-2;m.vertices[1].u=1;
 m.vertices[2].x=2;m.vertices[2].y=2;m.vertices[2].u=1;m.vertices[2].v=1;
 m.vertices[3].x=-2;m.vertices[3].y=2;m.vertices[3].v=1;
 m.indices={0,1,2,0,2,3};std::string error;assert(liveshell_puppet2d::prepare(m,error));return m;
}
static void evaluation(){
 Canvas a(1,1),b(3,2),c(2,2);a.pixels={20,40,60,255};
 b.pixels.assign(b.pixels.size(),77);c.pixels.assign(c.pixels.size(),99);
 const auto aBytes=a.pixels,bBytes=b.pixels,cBytes=c.pixels;
 const std::vector<const Canvas*> assets{&a,&b,&c};
 Scene s;s.width=20;s.height=10;s.clearcolor={.1,.2,.3,.4};
 s.cameraX=2;s.cameraY=1;s.cameraAngle=90;
 Node child;child.parent=1;child.x=1;child.y=2;
 Node parent;parent.x=4;parent.y=3;parent.scaleX=2;parent.angle=90;
 s.nodes={child,parent};
 Layer l=layer();l.node=0;l.x=1;l.y=0;l.puppet=0;l.asset=99;l.frames={{0,.25},{1,.75}};
 Effect e;e.type="shake";e.maskFrames={{0,.25},{2,.75}};e.timeOffsetFrames={{1,.25},{0,.75}};e.flowFrames={{2,.25},{1,.75}};
 l.effects={e};s.layers={l};s.puppets={model()};
 auto& puppet=s.puppets[0];puppet.bones.resize(1);
 for(auto& vertex:puppet.vertices){vertex.bones[0]=0;vertex.weights[0]=1;}
 liveshell_puppet2d::Clip clip;clip.frameCount=1;clip.fps=1;clip.mode="single";clip.samples.resize(2);clip.samples[1].x=4;
 puppet.clips={clip};std::string modelError;assert(liveshell_puppet2d::prepare(puppet,modelError));
 s.layers[0].puppetAnimations={{0,1,1,true,false}};
 PreparedScene p;std::string error;
 assert(prepare(p,s,assets,100,50,0,error));assert(p.layers[0].asset==0&&p.layers[0].effects[0].mask==0);
 assert(prepare(p,s,assets,100,50,.25,error));assert(error.empty());
 assert(p.layers.size()==1&&p.geometry.size()==1&&p.layers[0].asset==1);
 assert(p.layers[0].effects[0].mask==2&&p.layers[0].effects[0].timeOffset==0&&p.layers[0].effects[0].flow==1);
 // Parent -> child -> layer gives (2,7), then camera gives (6,0).
 assert(near(p.layers[0].x,6)&&near(p.layers[0].y,0));
 assert(near(p.layers[0].scaleX,2)&&near(p.layers[0].scaleY,1)&&near(p.layers[0].angle,0));
 assert(p.scratchBytes==b.pixels.size()&&!p.meshMaskNeeded);
 assert(p.outputWidth==100&&p.outputHeight==50&&p.authoredWidth==20&&p.authoredHeight==10&&p.clearcolor==s.clearcolor&&p.effectTime==.25);
 assert(p.geometry[0].indices==s.puppets[0].indices);
 assert(near(p.geometry[0].vertices[0].x,20)&&near(p.geometry[0].vertices[0].y,60));
 assert(p.geometry[0].vertices[2].u==1&&p.geometry[0].vertices[2].v==1);
 assert(a.pixels==aBytes&&b.pixels==bBytes&&c.pixels==cBytes);
 // Result owns copied layer state and metadata, with no raster or input writes.
 s.layers[0].x=99;s.clearcolor={1,1,1,1};assert(near(p.layers[0].x,6)&&p.clearcolor[0]==.1);
 s.layers.push_back(layer());s.layers.back().puppet=1; // Late failure, after first pose/effects.
 assert(!prepare(p,s,assets,100,50,.75,error));
 assert(p.effectTime==.25&&p.layers.size()==1&&near(p.layers[0].x,6)&&p.layers[0].asset==1&&near(p.geometry[0].vertices[0].x,20));
 assert(a.pixels==aBytes&&b.pixels==bBytes&&c.pixels==cBytes);
}
static void validation(){
 Canvas a(1,1),out(4,4);Scene s;s.width=4;s.height=4;s.layers={layer()};
 PreparedScene p;std::string error;assert(prepare(p,s,{&a},4,4,0,error));
 for(int dimension:{-1,0,2049}){
  assert(!prepare(p,s,{&a},dimension,4,0,error));assert(!prepare(p,s,{&a},4,dimension,0,error));
 }
 assert(!prepare(p,s,{&a},4,4,0,error,static_cast<PrepareTarget>(99)));
 assert(!prepare(p,s,{&a},4,4,std::numeric_limits<double>::infinity(),error));
 assert(!prepare(p,s,{&a},4,4,0,error,PrepareTarget::Gpu,&a));
 // Unselected primary and each auxiliary sequence frame must reject aliases.
 s.layers[0].frames={{0,1},{1,1}};
 assert(!prepare(p,s,{&a,&out},4,4,0,error,PrepareTarget::Gpu,&out));s.layers[0].frames.clear();
 Effect e;e.type="shake";
 for(int map=0;map<3;map++){
  Effect test=e;
  (map==0?test.maskFrames:map==1?test.timeOffsetFrames:test.flowFrames)={{0,1},{1,1}};
  s.layers[0].effects={test};
  assert(!prepare(p,s,{&a,&out},4,4,0,error,PrepareTarget::Software,&out));
  assert(!prepare(p,s,{&a,&out},4,4,0,error,PrepareTarget::Gpu,&out));
  const auto before=out.pixels;assert(!render(out,s,{&a,&out},0,error));assert(out.pixels==before);
 }
 s.layers[0].effects.clear();out.pixels.pop_back();const auto before=out.pixels;
 assert(!render(out,s,{&a},0,error));assert(out.pixels==before);
 assert(p.outputWidth==4&&p.layers.size()==1&&p.effectTime==0);
}
static void policies(){
 Canvas a(1,1);Scene s;s.width=4;s.height=4;s.layers={layer()};s.layers[0].puppet=0;
 s.layers[0].blend="destination-in";s.puppets={model()};PreparedScene p;std::string error;
 assert(prepare(p,s,{&a},1920,1080,0,error,PrepareTarget::Gpu));assert(p.meshMaskNeeded);
 assert(p.geometry[0].vertices[2].x==1920&&p.geometry[0].vertices[0].y==1080);
 assert(!prepare(p,s,{&a},1920,1080,0,error));assert(error=="mesh pixel work budget exceeded");
 assert(p.outputWidth==1920&&p.meshMaskNeeded);
 // GPU still rejects model preparation, geometry, effect and aggregate limits.
 s.puppets[0].indices[0]=99;assert(!prepare(p,s,{&a},1920,1080,0,error,PrepareTarget::Gpu));
 s.puppets={model()};s.puppets[0].vertices[0].u=std::numeric_limits<double>::quiet_NaN();
 assert(!prepare(p,s,{&a},1920,1080,0,error,PrepareTarget::Gpu));
 s.puppets={liveshell_puppet2d::Model{}};assert(!prepare(p,s,{&a},1920,1080,0,error,PrepareTarget::Gpu));
 s.puppets={model()};s.layers[0].effects.resize(1);s.layers[0].effects[0].type="invalid";
 assert(!prepare(p,s,{&a},1920,1080,0,error,PrepareTarget::Gpu));
 s.layers[0].effects.clear();auto large=model();large.vertices.resize(16384);
 assert(liveshell_puppet2d::prepare(large,error));s.puppets={large};s.layers.assign(5,s.layers[0]);
 assert(!prepare(p,s,{&a},1920,1080,0,error,PrepareTarget::Gpu));assert(error=="posed geometry budget exceeded");
}
static void parallax(){
 liveshell_parallax::Motion motion;
 assert(motion.setPointer(1,0));
 assert(!motion.setPointer(std::numeric_limits<double>::quiet_NaN(),0));
 auto offset=motion.evaluate(0,.2);assert(offset[0]==0&&offset[1]==0);
 offset=motion.evaluate(.2,.2);assert(near(offset[0],.5*(1-std::exp(-1.)))&&offset[0]==offset[1]);
 assert(motion.evaluate(.2,.2)==offset);
 offset=motion.evaluate(0,.2);assert(offset[0]==0&&offset[1]==0);
 offset=motion.evaluate(0,0);assert(offset[0]==.5&&offset[1]==.5);

 Canvas a(1,1);Scene s;s.width=100;s.height=50;
 s.parallax=liveshell_parallax::Settings{.5,0,.8};
 s.nodes.resize(3);s.nodes[0].parent=2;s.nodes[1].parent=2;
 s.nodes[1].parallaxDepth=liveshell_parallax::Point{0,3};
 s.nodes[2].parallaxDepth=liveshell_parallax::Point{.25,-2};
 s.layers={layer(),layer()};s.layers[0].node=0;s.layers[1].node=1;
 PreparedScene p;std::string error;
 assert(prepare(p,s,{&a},100,50,0,error));
 assert(near(p.layers[0].x,2)&&near(p.layers[0].y,2));
 s.parallaxPointer=offset;
 assert(prepare(p,s,{&a},100,50,0,error));
 assert(near(p.layers[0].x,7)&&near(p.layers[0].y,-18));
 assert(near(p.layers[1].x,2)&&near(p.layers[1].y,32));
 s.parallax->influence=0;
 assert(prepare(p,s,{&a},100,50,0,error));
 assert(near(p.layers[1].x,2)&&near(p.layers[1].y,2));
 s.nodes[1].parallaxDepth=liveshell_parallax::Point{0,1001};
 assert(!prepare(p,s,{&a},100,50,0,error)&&error=="invalid parallax depth");
}
static void cameraShake(){
 Canvas image(1,1); Scene scene; scene.width=100; scene.height=60;
 scene.cameraAngle=90; scene.cameraZoom=1.25;
 scene.parallax=liveshell_parallax::Settings{.5,0,.8};
 scene.parallaxPointer={.25,-.25};
 auto& node=scene.nodes.emplace_back(); node.parallaxDepth={.5,.5};
 auto foreground=layer(); foreground.node=0;
 Layer fullscreen; fullscreen.asset=-1; fullscreen.width=100; fullscreen.height=60;
 fullscreen.fullscreenComposition=true;
 scene.layers={foreground, fullscreen};
 PreparedScene before, after;
 std::string error;
 constexpr double instant=.73;
 assert(prepare(before,scene,{&image},320,180,instant,error));
 scene.cameraShake=liveshell_camera_shake::Settings{true,12,1.2,2};
 const auto shake=liveshell_camera_shake::offset(*scene.cameraShake,instant);
 assert(prepare(after,scene,{&image},320,180,instant,error));
 assert(near(after.layers[0].x-before.layers[0].x,-shake[1]*scene.cameraZoom));
 assert(near(after.layers[0].y-before.layers[0].y,shake[0]*scene.cameraZoom));
 assert(near(after.layers[1].x,50)&&near(after.layers[1].y,30)&&near(after.layers[1].angle,0));
 assert(near(after.layers[0].scaleX,before.layers[0].scaleX));
 scene.cameraShake->enabled=false;
 assert(prepare(after,scene,{&image},320,180,instant,error));
 assert(after.layers[0].x==before.layers[0].x&&after.layers[0].y==before.layers[0].y);
 scene.cameraShake->speed=-1;
 assert(!prepare(after,scene,{&image},320,180,instant,error)&&error=="invalid camera shake");
}
int main(){evaluation();validation();policies();parallax();cameraShake();std::cout<<"scene preparation checks passed\n";}
