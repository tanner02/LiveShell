/* Portable planar skeleton skinning. GPL-3.0. */
#pragma once
#include "liveshell_mesh2d.hpp"
#include <array>
#include <utility>

namespace liveshell_puppet2d {
struct Affine { double a=1,b=0,c=0,d=1,tx=0,ty=0; };
struct WeightedVertex {
 double x=0,y=0,u=0,v=0;
 std::array<int,4> bones{{-1,-1,-1,-1}};
 std::array<double,4> weights{{0,0,0,0}};
};
struct Bone { int parent=-1; Affine bind; };
struct Pose { double x=0,y=0,angle=0,scaleX=1,scaleY=1; };
struct Clip {
 int id=0;
 std::string name,mode="loop";
 double fps=30;
 int frameCount=0;
 // Frame-major, bone-inner, with frameCount + 1 frames (including the end).
 std::vector<Pose> samples;
};
struct Playback { int clip=-1; double rate=1,blend=1; bool visible=true,additive=false; };
struct Model {
 std::vector<WeightedVertex> vertices;
 std::vector<uint32_t> indices;
 std::vector<Bone> bones;
 std::vector<Clip> clips;
private:
 bool prepared_=false;
 std::vector<std::size_t> order_;
 std::vector<Affine> inverse_;
 std::vector<Pose> bind_;
 friend bool prepare(Model&,std::string&);
 friend bool pose(const Model&,const std::vector<Playback>&,double,liveshell_mesh2d::Mesh&,std::string&);
};
namespace detail {
inline bool valid(double x) { return std::isfinite(x) && std::abs(x)<=1e9; }
inline bool valid(const Pose& p) {
 return valid(p.x)&&valid(p.y)&&valid(p.angle)&&valid(p.scaleX)&&valid(p.scaleY);
}
inline bool finite(const Pose& p) {
 return std::isfinite(p.x)&&std::isfinite(p.y)&&std::isfinite(p.angle)&&
        std::isfinite(p.scaleX)&&std::isfinite(p.scaleY);
}
inline bool finite(const Affine& m) {
 return std::isfinite(m.a)&&std::isfinite(m.b)&&std::isfinite(m.c)&&
        std::isfinite(m.d)&&std::isfinite(m.tx)&&std::isfinite(m.ty);
}
inline Affine multiply(const Affine& p,const Affine& q) {
 return {p.a*q.a+p.c*q.b,p.b*q.a+p.d*q.b,
         p.a*q.c+p.c*q.d,p.b*q.c+p.d*q.d,
         p.a*q.tx+p.c*q.ty+p.tx,p.b*q.tx+p.d*q.ty+p.ty};
}
inline Affine matrix(const Pose& p) {
 const double c=std::cos(p.angle),s=std::sin(p.angle);
 return {c*p.scaleX,s*p.scaleX,-s*p.scaleY,c*p.scaleY,p.x,p.y};
}
inline double angleDelta(double a,double b) {
 constexpr double tau=6.283185307179586476925286766559;
 return std::remainder(b-a,tau);
}
inline Pose interpolate(const Pose& a,const Pose& b,double t) {
 return {a.x+(b.x-a.x)*t,a.y+(b.y-a.y)*t,a.angle+angleDelta(a.angle,b.angle)*t,
         a.scaleX+(b.scaleX-a.scaleX)*t,a.scaleY+(b.scaleY-a.scaleY)*t};
}
inline Pose sample(const Clip& clip,std::size_t bone,std::size_t count,double seconds,double rate) {
 if(clip.frameCount==0) return clip.samples[bone];
 // Clamp finite timestamps to keep extreme callers deterministic and avoid overflow.
 const long double time=std::max(-1e9,std::min(1e9,seconds));
 const long double frame=time*clip.fps*rate,span=clip.frameCount;
 long double at=0;
 if(clip.mode=="single") at=std::max(0.0L,std::min(span,frame));
 else {
  const long double period=clip.mode=="mirror" ? 2*span : span;
  at=std::fmod(frame,period);
  if(at<0) at+=period;
  if(at>span) at=period-at;
 }
 const auto lo=static_cast<std::size_t>(std::floor(at));
 const auto hi=std::min(lo+1,static_cast<std::size_t>(clip.frameCount));
 return interpolate(clip.samples[lo*count+bone],clip.samples[hi*count+bone],
                    static_cast<double>(at-static_cast<long double>(lo)));
}
}

// Public data must remain immutable after preparation; call prepare again after edits.
inline bool prepare(Model& model,std::string& error) {
 error.clear();model.prepared_=false;
 const auto fail=[&](const char* message) {error=message;return false;};
 const auto count=model.bones.size();
 if(model.vertices.size()>16384 || model.indices.size()/3>32768 ||
    count>128 || model.clips.size()>32) return fail("puppet2d budget exceeded");
 if(model.indices.size()%3!=0) return fail("puppet2d incomplete triangle");
 for(const auto index:model.indices)
  if(index>=model.vertices.size()) return fail("puppet2d vertex index out of range");
 for(const auto& v:model.vertices) {
  if(!detail::valid(v.x)||!detail::valid(v.y)||!detail::valid(v.u)||!detail::valid(v.v))
   return fail("puppet2d invalid vertex");
  double sum=0;
  for(std::size_t i=0;i<4;++i) {
   if(!detail::valid(v.weights[i]) || v.weights[i]<0) return fail("puppet2d invalid weight");
   if(v.bones[i]<-1 || (v.bones[i]>=0 && static_cast<std::size_t>(v.bones[i])>=count) ||
      (v.weights[i]>0 && v.bones[i]<0)) return fail("puppet2d bone index out of range");
   sum+=v.weights[i];
  }
  if(sum!=0 && std::abs(sum-1)>1e-3) return fail("puppet2d weights must sum to one or zero");
 }
 std::vector<Pose> bind(count);
 for(std::size_t i=0;i<count;++i) {
  const auto& bone=model.bones[i];const auto& m=bone.bind;
  if(bone.parent<-1 || (bone.parent>=0 && static_cast<std::size_t>(bone.parent)>=count))
   return fail("puppet2d parent out of range");
  if(!detail::valid(m.a)||!detail::valid(m.b)||!detail::valid(m.c)||
     !detail::valid(m.d)||!detail::valid(m.tx)||!detail::valid(m.ty)) return fail("puppet2d invalid bind");
  const double sx=std::hypot(m.a,m.b),other=std::hypot(m.c,m.d);
  const double determinant=m.a*m.d-m.b*m.c;
  // Relative orthogonality tolerance only absorbs floating-point TRS roundoff.
  if(sx==0 || other==0 || determinant==0 ||
     std::abs((m.a/sx)*(m.c/other)+(m.b/sx)*(m.d/other))>1e-5)
   return fail("puppet2d bind is singular or sheared");
  bind[i]={m.tx,m.ty,std::atan2(m.b,m.a),sx,determinant/sx};
 }
 std::vector<std::size_t> order;std::vector<bool> done(count,false);
 while(order.size()<count) {
  const auto before=order.size();
  for(std::size_t i=0;i<count;++i) {
   const int parent=model.bones[i].parent;
   if(!done[i] && (parent<0 || done[static_cast<std::size_t>(parent)])) {
    order.push_back(i);done[i]=true;
   }
  }
  if(order.size()==before) return fail("puppet2d cyclic bone graph");
 }
 std::vector<Affine> world(count),inverse(count);
 for(const auto i:order) {
  const auto& bone=model.bones[i];
  world[i]=bone.parent<0 ? bone.bind : detail::multiply(world[static_cast<std::size_t>(bone.parent)],bone.bind);
  const auto& m=world[i];const double det=m.a*m.d-m.b*m.c;
  if(!detail::finite(m)||!std::isfinite(det)||det==0) return fail("puppet2d invalid world bind");
  inverse[i]={m.d/det,-m.b/det,-m.c/det,m.a/det,
              (m.c*m.ty-m.d*m.tx)/det,(m.b*m.tx-m.a*m.ty)/det};
  if(!detail::finite(inverse[i])) return fail("puppet2d invalid inverse bind");
 }
 std::size_t total=0;
 std::vector<int> clipIds;
 for(const auto& clip:model.clips) {
  if(clip.id<0 || clip.id>1000000000 ||
     std::find(clipIds.begin(),clipIds.end(),clip.id)!=clipIds.end()) return fail("puppet2d invalid or duplicate clip ID");
  clipIds.push_back(clip.id);
  if(clip.frameCount<0 || clip.frameCount>4096 || !detail::valid(clip.fps) || clip.fps<=0 || clip.fps>1000 ||
     (clip.mode!="loop" && clip.mode!="mirror" && clip.mode!="single")) return fail("puppet2d invalid clip");
  if(clip.samples.size()!=(static_cast<std::size_t>(clip.frameCount)+1)*count)
   return fail("puppet2d clip sample count mismatch");
  total+=clip.samples.size();
  if(total>65536) return fail("puppet2d pose budget exceeded");
  for(const auto& p:clip.samples) if(!detail::valid(p)) return fail("puppet2d invalid pose sample");
 }
 model.order_=std::move(order);model.inverse_=std::move(inverse);model.bind_=std::move(bind);
 model.prepared_=true;return true;
}

inline bool pose(const Model& model,const std::vector<Playback>& playback,double seconds,
                 liveshell_mesh2d::Mesh& out,std::string& error) {
 error.clear();
 const auto fail=[&](const char* message) {error=message;return false;};
 if(!model.prepared_) return fail("puppet2d model must be prepared");
 if(!std::isfinite(seconds)) return fail("puppet2d invalid timestamp");
 for(const auto& layer:playback) {
  if(layer.clip<-1 || (layer.clip>=0 && static_cast<std::size_t>(layer.clip)>=model.clips.size()) ||
     !detail::valid(layer.rate)||!detail::valid(layer.blend)||layer.blend<0||layer.blend>1)
   return fail("puppet2d invalid playback");
 }
 const auto count=model.bones.size();
 auto local=model.bind_;
 for(const auto& layer:playback) {
  if(layer.clip<0 || !layer.visible || layer.blend==0) continue;
  const auto& clip=model.clips[static_cast<std::size_t>(layer.clip)];
  for(std::size_t i=0;i<count;++i) {
   const auto sample=detail::sample(clip,i,count,seconds,layer.rate);
   auto& p=local[i];const auto& bind=model.bind_[i];const double t=layer.blend;
   if(!layer.additive) p=detail::interpolate(p,sample,t);
   else {
    p.x+=(sample.x-bind.x)*t;p.y+=(sample.y-bind.y)*t;
    p.angle+=(sample.angle-bind.angle)*t;
    p.scaleX*=1+(sample.scaleX/bind.scaleX-1)*t;
    p.scaleY*=1+(sample.scaleY/bind.scaleY-1)*t;
   }
  }
 }
 std::vector<Affine> world(count),palette(count);
 for(const auto i:model.order_) {
  if(!detail::finite(local[i])) return fail("puppet2d invalid posed transform");
  const auto m=detail::matrix(local[i]);const int parent=model.bones[i].parent;
  world[i]=parent<0 ? m : detail::multiply(world[static_cast<std::size_t>(parent)],m);
  palette[i]=detail::multiply(world[i],model.inverse_[i]);
  if(!detail::finite(world[i])||!detail::finite(palette[i])) return fail("puppet2d invalid posed matrix");
 }
 liveshell_mesh2d::Mesh candidate;candidate.indices=model.indices;candidate.vertices.reserve(model.vertices.size());
 for(const auto& vertex:model.vertices) {
  double x=0,y=0,sum=0;
  for(std::size_t i=0;i<4;++i) if(vertex.weights[i]>0) {
   const auto& m=palette[static_cast<std::size_t>(vertex.bones[i])];const double w=vertex.weights[i];
   x+=(m.a*vertex.x+m.c*vertex.y+m.tx)*w;y+=(m.b*vertex.x+m.d*vertex.y+m.ty)*w;sum+=w;
  }
  if(sum==0) {x=vertex.x;y=vertex.y;} else {x/=sum;y/=sum;}
  if(!detail::valid(x)||!detail::valid(y)) return fail("puppet2d invalid posed vertex");
  candidate.vertices.push_back({x,y,vertex.u,vertex.v});
 }
 std::swap(out,candidate);return true;
}
} // namespace liveshell_puppet2d
