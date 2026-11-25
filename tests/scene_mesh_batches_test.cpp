#include "../tools/gpu/scene_mesh_batches.hpp"
#include <cassert>
#include <iostream>
using liveshell_gpu_scene::MeshBatches;
using liveshell_gpu_scene::VertexStream;
using liveshell_layers::PreparedScene;
static PreparedScene frame(std::size_t n=1){
 PreparedScene f;f.outputWidth=f.outputHeight=1024;f.authoredWidth=f.authoredHeight=1024;
 f.layers.resize(n);f.geometry.resize(n);
 for(auto& l:f.layers){l.puppet=0;l.width=l.height=100;l.x=l.y=50;}return f;
}
static void triangle(liveshell_mesh2d::Mesh& m,double x,double y,double size=20){
 const auto i=std::uint32_t(m.vertices.size());
 m.vertices.insert(m.vertices.end(),{{x,y,0,0},{x+size,y,1,0},{x,y+size,0,1}});
 m.indices.insert(m.indices.end(),{i,i+1,i+2});
}
static void basic(){
 auto f=frame(4);f.layers[0].puppet=-1;
 f.geometry[1]={{{0,0,0,0},{100,0,1,0},{100,100,1,1},{0,100,0,1}}, {0,1,2,0,2,3,0,1,2}};
 f.layers[2].visible=false;triangle(f.geometry[2],0,0);
 triangle(f.geometry[3],3000,3000);triangle(f.geometry[3],0,0,0);
 VertexStream stream;MeshBatches batches;std::string error;
 assert(stream.prepare(f,error)&&batches.prepare(f,stream,error));
 assert(batches.size()==4&&batches.first(0)==0&&batches.count(0)==1);
 assert(batches.first(1)==1&&batches.count(1)==2);
 assert(batches.batch(0).first==0&&batches.batch(0).count==6);
 assert(batches.batch(1).first==6&&batches.batch(1).count==6);
 assert(batches.batch(2).first==12&&batches.batch(2).count==3);
 assert(batches.count(2)==0&&batches.count(3)==1);
 assert(batches.batch(3).first==18&&batches.batch(3).count==3);
 assert(batches.storage_capacity_bytes()==655360);
 const auto source=f.geometry[1].indices;
 std::swap(f.geometry[1].indices[1],f.geometry[1].indices[2]);
 std::swap(f.geometry[1].indices[4],f.geometry[1].indices[5]);
 assert(stream.prepare(f,error)&&batches.prepare(f,stream,error));
 assert(batches.count(1)==2&&batches.batch(1).count==6);
 assert(f.geometry[1].indices[0]==source[0]);
 for(int i=0;i<30;++i)assert(batches.prepare(f,stream,error)&&batches.size()==4);
 batches.reset();assert(batches.size()==0&&batches.count(1)==0&&batches.storage_capacity_bytes()==0);
 assert(batches.node_visits()==0&&batches.triangle_pair_checks()==0);
 f=frame();f.layers[0].puppet=-1;assert(stream.prepare(f,error)&&batches.prepare(f,stream,error));
 assert(batches.storage_capacity_bytes()==0&&batches.size()==1);
 f=frame();assert(stream.prepare(f,error)&&batches.prepare(f,stream,error));assert(batches.size()==0);
}
static void orderAndRejections(){
 auto f=frame();triangle(f.geometry[0],0,0);triangle(f.geometry[0],100,100);triangle(f.geometry[0],0,0);
 VertexStream s;MeshBatches b;std::string error;
 assert(s.prepare(f,error)&&b.prepare(f,s,error));
 assert(b.size()==2&&b.batch(0).first==0&&b.batch(0).count==6&&b.batch(1).first==6);
 f.geometry[0].indices.resize(6);assert(!b.prepare(f,s,error)&&b.size()==0&&b.count(0)==0);
 f=frame();for(int i=0;i<513;++i)triangle(f.geometry[0],0,0);
 assert(s.prepare(f,error)&&!b.prepare(f,s,error));
 assert(error=="Mesh batch draw limit"&&b.size()==0&&b.count(0)==0);
 f=frame();f.geometry[0].vertices.push_back({0,0,0,0});f.geometry[0].indices={9,9,9};
 assert(!b.prepare(f,s,error)&&b.size()==0);
}
static void filteredSpans(){
 auto f=frame(2);f.layers[1].puppet=-1;
 triangle(f.geometry[0],0,0);triangle(f.geometry[0],0,0,0);
 VertexStream s;MeshBatches b;std::string error;
 assert(s.prepare(f,error)&&b.prepare(f,s,error));
 assert(s.count(0)==3&&s.first(1)==3&&b.batch(1).first==3);
 f.geometry[0].indices={0,0,0};
 assert(s.prepare(f,error)&&b.prepare(f,s,error));
 assert(s.count(0)==0&&b.count(0)==0&&b.batch(0).first==0);
 f.geometry[0]={{{1e8,1e8,0,0},{1e8+1,1e8,0,0},{1e8,1e8+1,0,0}},{0,1,2}};
 assert(!b.prepare(f,s,error)&&b.size()==0&&error=="Scene mesh triangle collapses at float precision");
}
static void pairWork(){
 auto f=frame();for(int i=0;i<635;++i)triangle(f.geometry[0],i*.04,0,.01);
 VertexStream s;MeshBatches b;std::string error;
 assert(s.prepare(f,error)&&b.prepare(f,s,error));
 assert(b.count(0)==1&&b.triangle_pair_checks()==0);

 f=frame();
 for(int i=0;i<635;++i){
  auto& m=f.geometry[0];const auto n=std::uint32_t(m.vertices.size());const double d=i*.01;
  m.vertices.insert(m.vertices.end(),{{0,d,0,0},{20,20+d,1,0},{20,20+d+.001,1,1}});
  m.indices.insert(m.indices.end(),{n,n+1,n+2});
 }
 assert(s.prepare(f,error)&&!b.prepare(f,s,error));
 assert(error=="Mesh batch triangle work limit"&&b.triangle_pair_checks()==200001&&b.size()==0);
}
static void nodeWork(){
 // Filling 65,536 nodes implies at least 1,024*(64*63/2)=2,064,384
 // cell-node visits. The prescribed work cap rejects before capacity flush.
 auto f=frame();
 for(int i=0;i<70;++i){
  auto& m=f.geometry[0];const auto n=std::uint32_t(m.vertices.size());const double d=i*.01;
  m.vertices.insert(m.vertices.end(),{{0,d,0,0},{1024,1024+d,1,0},{1024,1024+d+.001,1,1}});
  m.indices.insert(m.indices.end(),{n,n+1,n+2});
 }
 VertexStream s;MeshBatches b;std::string error;
 assert(s.prepare(f,error)&&!b.prepare(f,s,error));
 assert(error=="Mesh batch node work limit"&&b.node_visits()==2000001&&b.size()==0);
}
int main(){basic();orderAndRejections();filteredSpans();pairWork();nodeWork();std::cout<<"scene mesh batches tests passed\n";}
