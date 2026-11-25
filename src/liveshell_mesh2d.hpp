/* Portable indexed flat 2D triangle coverage and UV interpolation. GPL-3.0. */
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string>
#include <type_traits>
#include <vector>

namespace liveshell_mesh2d {
struct Vertex { double x=0,y=0,u=0,v=0; };
struct Mesh {
 std::vector<Vertex> vertices;
 std::vector<uint32_t> indices;
 std::vector<std::array<double,4>> colors{};
};

namespace detail {
struct Edge {
 long double a,b,c;
 bool inclusive;
 Edge(const Vertex& p,const Vertex& q)
  : a(static_cast<long double>(p.y)-q.y),
    b(static_cast<long double>(q.x)-p.x),
    c(static_cast<long double>(p.x)*q.y-static_cast<long double>(p.y)*q.x),
    inclusive(q.y<p.y || (q.y==p.y && q.x>p.x)) {}
 long double at(long double x,long double y) const { return (a*x+b*y)+c; }
 bool contains(long double value) const { return value>0 || (value==0 && inclusive); }
};
inline bool valid(double value) { return std::isfinite(value) && std::abs(value)<=1e9; }
}

// Coordinates are output pixels (positive y down); samples lie at (x+.5,y+.5).
// Adjacent triangles use the top-left fill convention. Overlapping interiors
// still invoke the callback separately. UVs are interpolated without clamping.
// Validation completes before the first callback; callback exceptions propagate.
template<class PixelCallback>
bool rasterize(int width,int height,const Mesh& mesh,PixelCallback pixel,std::string& error) {
 error.clear();
 if(width<1 || width>2048 || height<1 || height>2048) {
  error="mesh2d dimensions must be between 1 and 2048";return false;
 }
 if(mesh.vertices.size()>16384) {error="mesh2d vertex budget exceeded";return false;}
 if(mesh.indices.size()%3!=0) {error="mesh2d indices must contain complete triangles";return false;}
 if(mesh.indices.size()/3>32768) {error="mesh2d triangle budget exceeded";return false;}
 for(const auto& vertex:mesh.vertices) {
  if(!detail::valid(vertex.x) || !detail::valid(vertex.y) ||
     !detail::valid(vertex.u) || !detail::valid(vertex.v)) {
   error="mesh2d coordinates and UVs must be finite with magnitude at most 1e9";return false;
  }
 }
 for(const auto index:mesh.indices) {
  if(index>=mesh.vertices.size()) {error="mesh2d vertex index out of range";return false;}
 }
 if(!mesh.colors.empty()&&(mesh.colors.size()!=mesh.vertices.size()||std::any_of(mesh.colors.begin(),mesh.colors.end(),[](const auto& color){
     return std::any_of(color.begin(),color.end(),[](double component){return !(component>=0&&component<=1);});
    }))) {error="mesh2d invalid vertex colors";return false;}
 for(std::size_t i=0;i<mesh.indices.size();i+=3) {
  const Vertex* a=&mesh.vertices[mesh.indices[i]];
  const Vertex* b=&mesh.vertices[mesh.indices[i+1]];
  const Vertex* c=&mesh.vertices[mesh.indices[i+2]];
  long double area=(static_cast<long double>(b->x)-a->x)*(static_cast<long double>(c->y)-a->y)
                  -(static_cast<long double>(b->y)-a->y)*(static_cast<long double>(c->x)-a->x);
  // Sub-pixel collapsed triangles cannot provide useful interpolation.
  if(std::abs(area)<=1e-12L) continue;
  if(area<0) {std::swap(b,c);area=-area;}
  const double left=std::min({a->x,b->x,c->x}),right=std::max({a->x,b->x,c->x});
  const double top=std::min({a->y,b->y,c->y}),bottom=std::max({a->y,b->y,c->y});
  if(right<.5 || bottom<.5 || left>width-.5 || top>height-.5) continue;
  // Clamp before conversion, including geometry far beyond the output bounds.
  const int x0=static_cast<int>(std::ceil(std::max(0.0,left-.5)));
  const int x1=static_cast<int>(std::floor(std::min(width-1.0,right-.5)));
  const int y0=static_cast<int>(std::ceil(std::max(0.0,top-.5)));
  const int y1=static_cast<int>(std::floor(std::min(height-1.0,bottom-.5)));
  const detail::Edge ea(*b,*c),eb(*c,*a),ec(*a,*b);
  for(int y=y0;y<=y1;++y) for(int x=x0;x<=x1;++x) {
   const long double wa=ea.at(x+.5L,y+.5L),wb=eb.at(x+.5L,y+.5L),wc=ec.at(x+.5L,y+.5L);
   if(!ea.contains(wa) || !eb.contains(wb) || !ec.contains(wc)) continue;
   const double u=static_cast<double>((wa*a->u+wb*b->u+wc*c->u)/area);
   const double v=static_cast<double>((wa*a->v+wb*b->v+wc*c->v)/area);
   if constexpr(std::is_invocable_v<PixelCallback&,int,int,double,double,const std::array<double,4>&>){
    std::array<double,4> color{1,1,1,1};
    if(!mesh.colors.empty()){
     const auto& ca=mesh.colors[a-mesh.vertices.data()];const auto& cb=mesh.colors[b-mesh.vertices.data()];
     const auto& cc=mesh.colors[c-mesh.vertices.data()];
     for(size_t channel=0;channel<4;++channel)
      color[channel]=static_cast<double>((wa*ca[channel]+wb*cb[channel]+wc*cc[channel])/area);
    }
    pixel(x,y,u,v,color);
   }else pixel(x,y,u,v);
  }
 }
 return true;
}
} // namespace liveshell_mesh2d
