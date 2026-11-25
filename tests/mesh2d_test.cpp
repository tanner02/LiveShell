#include "../src/liveshell_mesh2d.hpp"
#include <array>
#include <cassert>
#include <iostream>
#include <limits>
using namespace liveshell_mesh2d;

static Mesh quad() {
 return {{{0,0,-1,2},{4,0,7,2},{4,4,7,14},{0,4,-1,14}}, {0,1,2,0,2,3}};
}
static std::array<int,16> coverage(const Mesh& mesh) {
 std::array<int,16> count{};std::string error="stale";
 assert(rasterize(4,4,mesh,[&](int x,int y,double u,double v) {
  assert(x>=0 && x<4 && y>=0 && y<4);++count[y*4+x];
  assert(std::abs(u-(-1+2*(x+.5)))<1e-10);
  assert(std::abs(v-(2+3*(y+.5)))<1e-10);
 },error));assert(error.empty());return count;
}
static void coverageChecks() {
 auto mesh=quad();const auto expected=coverage(mesh);
 for(int n:expected) assert(n==1); // All four diagonal pixel centers belong to exactly one triangle.
 std::swap(mesh.indices[1],mesh.indices[2]);std::swap(mesh.indices[4],mesh.indices[5]);
 assert(coverage(mesh)==expected);
 // A horizontal and vertical shared boundary also passes through sample centers.
 mesh.vertices={{.5,.5,0,0},{3.5,.5,0,0},{3.5,3.5,0,0},{.5,3.5,0,0},{1.5,.5,0,0},{1.5,3.5,0,0}};
 mesh.indices={0,4,5,0,5,3,4,1,2,4,2,5};
 std::array<int,16> counts{};std::string error;
 assert(rasterize(4,4,mesh,[&](int x,int y,double,double){++counts.at(y*4+x);},error));
 for(int y=0;y<4;++y)for(int x=0;x<4;++x)assert(counts[y*4+x]==(x<3 && y<3 ? 1:0));
 for(auto& vertex:mesh.vertices)std::swap(vertex.x,vertex.y);
 counts.fill(0);
 assert(rasterize(4,4,mesh,[&](int x,int y,double,double){++counts.at(y*4+x);},error));
 for(int y=0;y<4;++y)for(int x=0;x<4;++x)assert(counts[y*4+x]==(x<3 && y<3 ? 1:0));
 auto clipped=quad();
 for(auto& v:clipped.vertices) {v.x-=2;v.y-=1;v.u=-1+2*v.x;v.v=2+3*v.y;}
 const auto actual=coverage(clipped);
 for(int y=0;y<4;++y)for(int x=0;x<4;++x)assert(actual[y*4+x]==(x<2 && y<3 ? 1:0));
}
static void emptyAndCollapsedChecks() {
 std::string error;int calls=0;
 const auto callback=[&](int,int,double,double){++calls;};
 assert(rasterize(1,1,Mesh{},callback,error));
 Mesh mesh{{{.5,.5,0,0},{.5,.5,0,0},{.5,.5,0,0}}, {0,1,2}};
 assert(rasterize(1,1,mesh,callback,error));
 mesh.vertices[1].x+=1e-8;mesh.vertices[2].y+=1e-8;
 assert(rasterize(1,1,mesh,callback,error));
 mesh.vertices={{0,0,0,0},{1,1,0,0},{2,2,0,0}};
 assert(rasterize(1,1,mesh,callback,error));
 mesh.vertices={{1e9,1e9,0,0},{1e9-10,1e9,0,0},{1e9,1e9-10,0,0}};
 assert(rasterize(2048,2048,mesh,callback,error));assert(calls==0);
 // Huge clipped triangle covers the whole output; float-to-int bounds stay safe.
 mesh.vertices={{-1e9,-1e9,0,0},{1e9,-1e9,0,0},{0,1e9,0,0}};
 assert(rasterize(4,4,mesh,[&](int x,int y,double u,double v){
  assert(x>=0 && x<4 && y>=0 && y<4);assert(u==0 && v==0);++calls;
 },error));assert(calls==16);
}
static void validationChecks() {
 auto reject=[](const Mesh& mesh,int width=4,int height=4) {
  int calls=0;std::string error;
  assert(!rasterize(width,height,mesh,[&](int,int,double,double){++calls;},error));
  assert(calls==0 && !error.empty());
 };
 for(int dimension:{-1,0,2049,std::numeric_limits<int>::max()}) {
  reject(quad(),dimension,4);reject(quad(),4,dimension);
 }
 auto mesh=quad();mesh.indices.push_back(0);reject(mesh);
 mesh=quad();mesh.indices.insert(mesh.indices.end(),{0,1,99});reject(mesh);
 mesh=quad();mesh.vertices.resize(16385);reject(mesh);
 mesh=quad();mesh.indices.resize(32769*3,0);reject(mesh);
 for(double value:{std::numeric_limits<double>::quiet_NaN(),std::numeric_limits<double>::infinity(),
                   -std::numeric_limits<double>::infinity(),1e9+1,-1e9-1}) {
  for(int component=0;component<4;++component) {
   mesh=quad();Vertex invalid{};
   if(component==0)invalid.x=value;
   if(component==1)invalid.y=value;
   if(component==2)invalid.u=value;
   if(component==3)invalid.v=value;
   mesh.vertices.push_back(invalid);reject(mesh); // Even an unused final vertex is validated first.
  }
 }
 // Inclusive budgets are accepted without expensive visible overdraw.
 mesh.vertices.assign(16384,Vertex{});mesh.indices.assign(32768*3,0);
 std::string error;int calls=0;
 assert(rasterize(2048,2048,mesh,[&](int,int,double,double){++calls;},error));
 assert(calls==0 && error.empty());
}
int main() {
 coverageChecks();emptyAndCollapsedChecks();validationChecks();
 std::cout<<"mesh2d tests passed\n";
}
