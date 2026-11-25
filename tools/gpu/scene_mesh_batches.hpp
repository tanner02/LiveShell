// Bounded ordered batches of triangles with disjoint interiors. GPL-3.0.
#pragma once
#include "scene_vertex_stream.hpp"
#include <algorithm>
#include <array>
#include <cstdint>
#include <memory>
#include <new>
namespace liveshell_gpu_scene {
class MeshBatches {
public:
 struct Batch { std::size_t first=0,count=0; };
 static constexpr std::size_t MaxBatches=512;
 bool prepare(const liveshell_layers::PreparedScene& frame,const VertexStream& stream,std::string& error) {
  clearResult();pairChecks_=nodeVisits_=0;
  if(!VertexStream::validate(frame,error))return false;
  std::size_t expected=0;
  for(std::size_t i=0;i<frame.layers.size();++i){
   const auto n=VertexStream::usesMesh(frame.layers[i])?VertexStream::drawable_vertex_count(frame.geometry[i]):6;
   if(stream.first(i)!=expected||stream.count(i)!=n)return fail(error,"Mesh batch vertex span mismatch");
   expected+=n;
  }
  if(stream.float_count()!=expected*4||(expected&&!stream.data()))return fail(error,"Mesh batch vertex stream missing");
  const auto layerCount=frame.layers.size();
  if(layerCount>layerCapacity_){
   layers_.reset();layerCapacity_=0;
   layers_.reset(new(std::nothrow) Batch[layerCount]);
   if(!layers_)return fail(error,"Mesh batch span allocation failed");
   layerCapacity_=layerCount;
  }
  bool needsGrid=false;
  for(std::size_t i=0;i<frame.layers.size();++i)
   if(active(frame.layers[i])&&VertexStream::usesMesh(frame.layers[i])&&stream.count(i))needsGrid=true;
  if(needsGrid&&!nodes_){nodes_.reset(new(std::nothrow) Node[65536]);if(!nodes_)return fail(error,"Mesh batch node allocation failed");}
  if(needsGrid&&!seen_){seen_.reset(new(std::nothrow) std::uint32_t[32768]);if(!seen_)return fail(error,"Mesh batch stamp allocation failed");}
  for(std::size_t layer=0;layer<frame.layers.size();++layer){
   auto& span=layers_[layer];
   span={used_,0};
   if(frame.layers[layer].particleSprite||!active(frame.layers[layer])||!stream.count(layer))continue;
   const auto begin=stream.first(layer),end=begin+stream.count(layer);
   if(!VertexStream::usesMesh(frame.layers[layer])){if(!append(begin,end-begin,error))return false;}
   else {
    heads_.fill(-1);nodeCount_=0;std::fill_n(seen_.get(),32768,0u);
    std::uint32_t stamp=0;std::size_t batchBegin=begin;
    for(std::size_t vertex=begin;vertex<end;vertex+=3){
     const auto* triangle=stream.data()+vertex*4;Cells cells;
     const auto bounds=triangleBounds(triangle);
     if(!visibleCells(triangle,bounds,frame.outputWidth,frame.outputHeight,cells))continue;
     ++stamp;bool overlap=false;
     for(int y=cells.y0;y<=cells.y1&&!overlap;++y)
      for(int x=cells.x0;x<=cells.x1&&!overlap;++x)
       for(int node=heads_[y*32+x];node!=-1;node=nodes_[node].next){
        if(++nodeVisits_>2000000)return fail(error,"Mesh batch node work limit");
        const auto candidate=nodes_[node].triangle;
        if(seen_[candidate]==stamp)continue;
        seen_[candidate]=stamp;
        const auto* other=stream.data()+(begin+candidate*3)*4;
        // Sharing a grid cell is only a coarse filter. Small adjacent
        // triangles often share cells without overlapping in screen space.
        const auto otherBounds=triangleBounds(other);
        if(bounds.right<=otherBounds.left||otherBounds.right<=bounds.left||
           bounds.bottom<=otherBounds.top||otherBounds.bottom<=bounds.top)continue;
        if(++pairChecks_>200000)return fail(error,"Mesh batch triangle work limit");
        if(intersects(triangle,other)){overlap=true;break;}
       }
     const auto required=std::size_t(cells.x1-cells.x0+1)*std::size_t(cells.y1-cells.y0+1);
     if(overlap||nodeCount_+required>65536){
      if(!append(batchBegin,vertex-batchBegin,error))return false;
      batchBegin=vertex;heads_.fill(-1);nodeCount_=0;
     }
     const auto index=static_cast<std::uint32_t>((vertex-begin)/3);
     for(int y=cells.y0;y<=cells.y1;++y)for(int x=cells.x0;x<=cells.x1;++x){
      nodes_[nodeCount_]={index,heads_[y*32+x]};heads_[y*32+x]=static_cast<std::int32_t>(nodeCount_++);
     }
    }
    if(!append(batchBegin,end-batchBegin,error))return false;
   }
   span.count=used_-span.first;
  }
  layerCount_=layerCount;
  return true;
 }
 std::size_t first(std::size_t layer)const{return layer<layerCount_?layers_[layer].first:0;}
 std::size_t count(std::size_t layer)const{return layer<layerCount_?layers_[layer].count:0;}
 const Batch& batch(std::size_t index)const{return index<used_?batches_[index]:empty_;}
 std::size_t size()const{return used_;}
 std::size_t storage_capacity_bytes()const{return (nodes_?65536*sizeof(Node):0)+(seen_?32768*sizeof(std::uint32_t):0);}
 std::size_t triangle_pair_checks()const{return pairChecks_;}
 std::size_t node_visits()const{return nodeVisits_;}
 void reset(){clearResult();layers_.reset();layerCapacity_=0;nodes_.reset();seen_.reset();pairChecks_=nodeVisits_=nodeCount_=0;heads_.fill(-1);}
private:
 struct Node{std::uint32_t triangle;std::int32_t next;};
 static_assert(sizeof(Node)==8,"Grid node byte budget");
 struct Cells{int x0,y0,x1,y1;};
 struct Bounds{float left,right,top,bottom;};
 static Bounds triangleBounds(const float* t){
  return {std::min({t[0],t[4],t[8]}),std::max({t[0],t[4],t[8]}),
   std::min({t[1],t[5],t[9]}),std::max({t[1],t[5],t[9]})};
 }
 static bool active(const liveshell_layers::Layer& l){
  return l.visible&&!(l.alpha<=0&&liveshell_layers::skipZeroLayerAlpha(l))&&
   std::abs(l.scaleX)>=1e-12&&std::abs(l.scaleY)>=1e-12;
 }
 static bool visibleCells(const float* t,const Bounds& bounds,int width,int height,Cells& result){
  const long double area=(static_cast<long double>(t[4])-t[0])*(static_cast<long double>(t[9])-t[1])-
   (static_cast<long double>(t[5])-t[1])*(static_cast<long double>(t[8])-t[0]);
  if(area==0)return false;
  const double left=std::max(0.,double(bounds.left)),right=std::min(double(width),double(bounds.right));
  const double top=std::max(0.,double(bounds.top)),bottom=std::min(double(height),double(bounds.bottom));
  if(left>=right||top>=bottom)return false;
  // Floating point clipping precedes all integer conversion. Including the
  // maximum-edge cell conservatively covers triangles on cell boundaries.
  result={std::min(31,int(left*32/width)),std::min(31,int(top*32/height)),
   std::min(31,int(right*32/width)),std::min(31,int(bottom*32/height))};return true;
 }
 static bool intersects(const float* a,const float* b){
  // SAT on all six edge normals using the uploaded float XY. Touching
  // projections have disjoint interiors; preserve duplicates as overlaps.
  for(int shape=0;shape<2;++shape){const auto* t=shape?b:a;
   for(int edge=0;edge<3;++edge){const int next=(edge+1)%3;
    const long double nx=static_cast<long double>(t[next*4+1])-t[edge*4+1],ny=static_cast<long double>(t[edge*4])-t[next*4];
    if(nx==0&&ny==0)continue;
    long double minA=nx*a[0]+ny*a[1],maxA=minA,minB=nx*b[0]+ny*b[1],maxB=minB;
    for(int v=1;v<3;++v){const auto pa=nx*a[v*4]+ny*a[v*4+1],pb=nx*b[v*4]+ny*b[v*4+1];
     minA=std::min(minA,pa);maxA=std::max(maxA,pa);minB=std::min(minB,pb);maxB=std::max(maxB,pb);
    }
    if(maxA<=minB||maxB<=minA)return false;
   }
  }return true;
 }
 void clearResult(){used_=layerCount_=0;}
 bool fail(std::string& error,const char* text){clearResult();error=text;return false;}
 bool append(std::size_t first,std::size_t count,std::string& error){
  if(!count)return true;
  if(used_==MaxBatches)return fail(error,"Mesh batch draw limit");
  batches_[used_++]={first,count};return true;
 }
 std::unique_ptr<Batch[]> layers_;
 std::size_t layerCapacity_=0,layerCount_=0;
 std::array<Batch,MaxBatches> batches_{};Batch empty_{};
 std::array<std::int32_t,1024> heads_{};
 std::unique_ptr<Node[]> nodes_;std::unique_ptr<std::uint32_t[]> seen_;
 std::size_t used_=0,nodeCount_=0,pairChecks_=0,nodeVisits_=0;
};
}
