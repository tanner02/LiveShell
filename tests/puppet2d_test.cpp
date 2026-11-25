#include "../src/liveshell_puppet2d.hpp"
#include <cstdlib>
#include <iostream>
#include <limits>

namespace {
using namespace liveshell_puppet2d;
constexpr double pi=3.14159265358979323846;
void require(bool condition,const char* message) {
 if(!condition) {std::cerr<<message<<'\n';std::exit(1);}
}
bool near(double a,double b) {return std::abs(a-b)<1e-8;}
WeightedVertex vertex(double x,double y,int bone=0) {
 WeightedVertex v;v.x=x;v.y=y;v.u=.25;v.v=.75;
 v.bones[0]=bone;v.weights[0]=1;return v;
}
Clip clip(const std::vector<Pose>& samples,int frames=1,const std::string& mode="single") {
 Clip c;c.samples=samples;c.frameCount=frames;c.mode=mode;c.fps=1;return c;
}
void prepared(Model& m) {std::string error;require(prepare(m,error),error.c_str());}
liveshell_mesh2d::Mesh posed(const Model& m,const std::vector<Playback>& p={},double seconds=0) {
 liveshell_mesh2d::Mesh out;std::string error;require(pose(m,p,seconds,out,error),error.c_str());return out;
}
void xy(const liveshell_mesh2d::Mesh& m,double x,double y) {
 if(!near(m.vertices[0].x,x)||!near(m.vertices[0].y,y))
  std::cerr<<"expected ("<<x<<","<<y<<"), got ("<<m.vertices[0].x<<","<<m.vertices[0].y<<")\n";
 require(near(m.vertices[0].x,x)&&near(m.vertices[0].y,y),"unexpected posed position");
}
void restAndHierarchy() {
 // Saved float32 TRS columns need a relative tolerance after quantization.
 Model rounded;const double ca=std::cos(.3),sa=std::sin(.3);
 rounded.bones={Bone{-1,{double(float(ca*2.13)),double(float(sa*2.13)),double(float(-sa*1.27)),double(float(ca*1.27)),0,0}}};
 rounded.vertices={vertex(12,7)};prepared(rounded);
 const auto recovered=posed(rounded);require(std::abs(recovered.vertices[0].x-12)<1e-5 && std::abs(recovered.vertices[0].y-7)<1e-5,"float32 bind roundoff rejected");
 Model m;m.bones={Bone{-1,{0,2,-3,0,5,7}},Bone{0,{1,0,0,1,4,2}}};
 m.vertices={vertex(12,-8,1)};prepared(m);const auto out=posed(m);xy(out,12,-8);
 require(out.vertices[0].u==.25 && out.vertices[0].v==.75,"UVs changed");
 // Parent is authored after child; child local translation is a pivot at (2,0).
 Model child;child.bones={Bone{1,{1,0,0,1,2,0}},Bone{}};
 child.vertices={vertex(3,0,0)};
 child.clips={clip({Pose{2,0,0,1,1},Pose{},Pose{2,0,0,1,1},Pose{0,0,pi/2,1,1}})};
 prepared(child);xy(posed(child,{{0}},1),0,3);
 // Child rotates around its own bind pivot with an unchanged parent.
 child.clips[0].samples[2].angle=pi/2;child.clips[0].samples[3].angle=0;
 prepared(child);xy(posed(child,{{0}},1),2,1);
 Model weighted;weighted.bones={Bone{},Bone{}};auto v=vertex(1,2);v.bones[1]=1;
 v.weights[0]=.25;v.weights[1]=.75;weighted.vertices={v};
 weighted.clips={clip({Pose{},Pose{},Pose{4,0,0,1,1},Pose{0,8,0,1,1}})};
 prepared(weighted);xy(posed(weighted,{{0}},1),2,8);
 weighted.vertices[0].weights={{0,0,0,0}};prepared(weighted);xy(posed(weighted,{{0}},1),1,2);
}
void sampling() {
 Model m;m.bones={Bone{}};m.vertices={vertex(0,0)};
 m.clips={clip({Pose{},Pose{10,0,0,1,1},Pose{20,0,0,1,1}},2,"loop")};prepared(m);
 xy(posed(m,{{0}},.25),2.5,0);xy(posed(m,{{0}},2),0,0);
 xy(posed(m,{{0}},-.5),15,0);xy(posed(m,{{0,-1}},.5),15,0);
 xy(posed(m,{{0,0}},100),0,0);xy(posed(m,{{0,2}},.25),5,0);
 m.clips[0].mode="mirror";prepared(m);
 xy(posed(m,{{0}},2),20,0);xy(posed(m,{{0}},2.5),15,0);
 xy(posed(m,{{0}},-.5),5,0);xy(posed(m,{{0}},4),0,0);
 m.clips[0].mode="single";prepared(m);
 xy(posed(m,{{0}},-100),0,0);xy(posed(m,{{0}},100),20,0);
 xy(posed(m,{{0}},std::numeric_limits<double>::max()),20,0);
 m.vertices[0]=vertex(1,0);m.clips={clip({Pose{0,0,170*pi/180,1,1},Pose{0,0,-170*pi/180,1,1}})};
 prepared(m);xy(posed(m,{{0}},.5),-1,0);
 m.bones[0].bind={-2,0,0,3,4,5};m.clips.clear();prepared(m);
 xy(posed(m),1,0);
 // Zero-frame clips carry exactly one static sample, including for cyclic modes.
 m.bones[0].bind={};m.vertices[0]=vertex(2,3);
 for(const std::string mode:{"loop","mirror","single"}) {
  m.clips={clip({Pose{5,7,0,2,-1}},0,mode)};prepared(m);
  xy(posed(m,{{0}},0),9,4);
  xy(posed(m,{{0,-3}},-1e100),9,4);
  xy(posed(m,{{0,0}},1e100),9,4);
 }
}
void layersAndScale() {
 Model m;m.bones={Bone{-1,{2,0,0,3,2,4}}};m.vertices={vertex(4,7)};
 m.clips={clip({Pose{6,8,0,4,6},Pose{6,8,0,4,6}}),
          clip({Pose{10,12,0,6,9},Pose{10,12,0,6,9}})};m.clips[1].id=1;prepared(m);
 xy(posed(m,{{0,1,.5}}),7,10.5);
 xy(posed(m,{{0,1,.5,true,true}}),7,10.5);
 xy(posed(m,{{0,1,1},{1,1,.5}}),13,17.5);
 xy(posed(m,{{0,1,1},{1,1,.5,true,true}}),18,24);
 xy(posed(m,{{0,1,1,false,false}}),4,7);
 m.bones[0].bind={};m.vertices[0]=vertex(2,3);
 m.clips={clip({Pose{0,0,0,0,0},Pose{0,0,0,-1,-2}})};prepared(m);
 xy(posed(m,{{0}},0),0,0);xy(posed(m,{{0}},1),-2,-6);
 xy(posed(m,{{0}},0),0,0);xy(posed(m),2,3);
 m.vertices[0]=vertex(1,0);
 m.clips={clip({Pose{0,0,pi/2,1,1},Pose{0,0,pi/2,1,1}}),
          clip({Pose{0,0,pi,1,1},Pose{0,0,pi,1,1}})};m.clips[1].id=1;prepared(m);
 xy(posed(m,{{0},{1,1,.5,true,true}}),-1,0);
 xy(posed(m,{{0},{1,1,.5}}),-std::sqrt(.5),std::sqrt(.5));
}
void validation() {
 Model base;base.bones={Bone{}};base.vertices={vertex(1,2)};
 const auto rejected=[&](Model m) {std::string error;require(!prepare(m,error)&&!error.empty(),"invalid model accepted");};
 auto m=base;m.bones[0].parent=0;rejected(m);
 m=base;m.bones.push_back(Bone{0,{}});m.bones[0].parent=1;rejected(m);
 m=base;m.bones[0].parent=2;rejected(m);
 m=base;m.bones[0].bind={1,0,.1,1,0,0};rejected(m);
 m=base;m.bones[0].bind.a=0;rejected(m);
 m=base;m.vertices[0].weights[0]=.5;rejected(m);
 m=base;m.vertices[0].weights[0]=-1;rejected(m);
 m=base;m.vertices[0].bones[0]=1;rejected(m);
 m=base;m.vertices[0].x=std::numeric_limits<double>::infinity();rejected(m);
 m=base;m.indices={0};rejected(m);
 m=base;m.indices={0,0,1};rejected(m);
 m=base;m.clips={clip({Pose{}})};rejected(m);
 m=base;m.clips={clip({Pose{},Pose{}})};m.clips[0].mode="bad";rejected(m);
 m=base;m.clips={clip({Pose{},Pose{}})};m.clips[0].fps=0;rejected(m);
 m=base;m.clips={clip({Pose{}},0)};m.clips[0].fps=1000;prepared(m);
 m.clips[0].fps=1000.001;rejected(m);
 m=base;m.clips={clip({Pose{}},0)};m.clips[0].id=-1;rejected(m);
 m.clips[0].id=1000000001;rejected(m);
 m.clips[0].id=1000000000;prepared(m);
 m.clips.push_back(m.clips[0]);rejected(m);
 m=base;m.clips={clip({Pose{},Pose{}})};m.clips[0].samples[0].angle=1e10;rejected(m);
 m=base;m.vertices.resize(16385);rejected(m);
 m=base;m.indices.resize(32769*3);rejected(m);
 m=base;m.bones.resize(129);rejected(m);
 m=base;m.clips.resize(33);rejected(m);
 m=base;m.clips={clip({},4097)};rejected(m);
 m=base;m.bones.resize(17);m.clips={clip(std::vector<Pose>(4097*17),4096)};rejected(m);
 liveshell_mesh2d::Mesh out;out.vertices={{42,43,.4,.5}};out.indices={7};
 const auto unchanged=[&]() {require(out.vertices.size()==1 && out.vertices[0].x==42 &&
     out.vertices[0].y==43 && out.indices==std::vector<uint32_t>{7},"failure mutated output");};
 std::string error;require(!pose(base,{},0,out,error),"unprepared accepted");unchanged();
 prepared(base);
 require(!pose(base,{},std::numeric_limits<double>::quiet_NaN(),out,error),"NaN time accepted");unchanged();
 require(!pose(base,{{0}},0,out,error),"invalid clip accepted");unchanged();
 require(!pose(base,{{-1,1,2}},0,out,error),"invalid blend accepted");unchanged();
 require(!pose(base,{{-1,std::numeric_limits<double>::infinity()}},0,out,error),"invalid rate accepted");unchanged();
 base.clips={clip({Pose{1e9,0,0,1e9,1},Pose{1e9,0,0,1e9,1}})};prepared(base);
 require(!pose(base,{{0}},0,out,error),"oversized output accepted");unchanged();
 // Failed re-preparation invalidates the previous cache.
 base.bones[0].parent=0;require(!prepare(base,error),"cycle accepted");
 require(!pose(base,{},0,out,error),"stale preparation accepted");unchanged();
}
}
int main() {
 restAndHierarchy();sampling();layersAndScale();validation();
 std::cout<<"puppet2d tests passed\n";
}
