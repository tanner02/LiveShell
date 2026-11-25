// Current default Canvas2D path in backing-pixel coordinates. GPL-3.0.
#pragma once
#include "liveshell_canvas_path.hpp"
#include <iterator>
#include <optional>

namespace liveshell_web {
class CanvasPath {
    using Point=liveshell_canvas::PathPoint;
    using Subpath=liveshell_canvas::PathSubpath;
    using Transform=std::array<double,6>;
    static constexpr double tau=6.283185307179586476925286766559;

public:
    const std::vector<Subpath>& paths() const { return paths_; }
    std::size_t size() const { return size_; }
    bool appendPath(const CanvasPath& source,const Transform& transform,std::size_t allowance,
                    bool addContinuation) {
        if(source.paths_.empty())return true;
        if(!std::all_of(transform.begin(),transform.end(),liveshell_canvas::number))return false;
        const auto added=source.size_+std::size_t(addContinuation);
        if(added>allowance||source.paths_.size()+std::size_t(addContinuation)>
                liveshell_canvas::maxPathSubpaths-paths_.size())return false;
        // Copy first to handle adding a path to itself without invalidating it.
        auto copy=source.paths_;
        for(auto& subpath:copy)for(auto& p:subpath.points){
            p=map(transform,p[0],p[1]);
            if(!finite(p))return false;
        }
        std::optional<Point> continuation;
        if(addContinuation||source.closedContinuation_){
            const auto p=source.current();
            continuation=map(transform,p[0],p[1]);
            if(!finite(*continuation))return false;
        }
        if(addContinuation){
            copy.push_back({{*continuation},false});
            continuation.reset();
        }
        paths_.reserve(paths_.size()+copy.size());
        paths_.insert(paths_.end(),std::make_move_iterator(copy.begin()),std::make_move_iterator(copy.end()));
        size_+=added;
        closedContinuation_=continuation;
        return true;
    }
    void clear() {
        if(paths_.capacity()>32)std::vector<Subpath>().swap(paths_);
        else paths_.clear();
        size_=0;
        closedContinuation_.reset();
    }
    void close() {
        if(!paths_.empty())paths_.back().closed=true;
    }
    bool point(const Transform& transform,double x,double y,bool move,std::size_t allowance) {
        const auto p=map(transform,x,y);
        return !finite(p)||append(&p,1,move,false,allowance);
    }
    bool rect(const Transform& transform,double x,double y,double w,double h,std::size_t allowance) {
        const Point points[]={map(transform,x,y),map(transform,x+w,y),
            map(transform,x+w,y+h),map(transform,x,y+h)};
        return !std::all_of(std::begin(points),std::end(points),finite)||
            append(points,4,true,true,allowance);
    }
    bool ellipse(const Transform& transform,double x,double y,double rx,double ry,double rotation,
                 double start,double end,bool counterclockwise,std::size_t allowance,
                 const std::array<Point,2>* endpoints=nullptr) {
        if(!std::isfinite(x)||!std::isfinite(y)||!std::isfinite(rx)||!std::isfinite(ry)||
           !std::isfinite(rotation)||!std::isfinite(start)||!std::isfinite(end))return true;
        const double difference=end-start;
        double sweep=difference;
        if((!counterclockwise&&difference>=tau)||(counterclockwise&&difference<=-tau))
            sweep=counterclockwise?-tau:tau;
        else {
            sweep=std::fmod(std::isfinite(difference)?difference:
                            std::remainder(end,tau)-std::remainder(start,tau),tau);
            if(counterclockwise&&sweep>0)sweep-=tau;
            if(!counterclockwise&&sweep<0)sweep+=tau;
        }
        start=std::remainder(start,tau);
        const auto center=map(transform,x,y);
        const double cs=std::cos(rotation),sn=std::sin(rotation);
        const Point u{rx*(transform[0]*cs+transform[2]*sn),rx*(transform[1]*cs+transform[3]*sn)};
        const Point v{ry*(transform[2]*cs-transform[0]*sn),ry*(transform[3]*cs-transform[1]*sn)};
        if(!finite(center)||!finite(u)||!finite(v))return true;
        std::vector<Point> points;
        if(!arcPoints(center,u,v,start,sweep,points,allowance))return false;
        if(endpoints){
            points.front()=(*endpoints)[0];
            if(points.size()>1)points.back()=(*endpoints)[1];
        }
        return !std::all_of(points.begin(),points.end(),finite)||
            append(points.data(),points.size(),false,false,allowance);
    }
    bool arcTo(const Transform& transform,double x1,double y1,double x2,double y2,double radius,
               std::size_t allowance) {
        using namespace liveshell_canvas::canvas_path_detail;
        if(!std::isfinite(x1)||!std::isfinite(y1)||!std::isfinite(x2)||!std::isfinite(y2)||
           !std::isfinite(radius))return true;
        const Point corner{x1,y1};
        const auto mappedCorner=map(transform,x1,y1);
        if(!finite(mappedCorner))return true;
        if(paths_.empty())return append(&mappedCorner,1,true,false,allowance);
        if(radius<0)return true;
        const auto line=[&]{return append(&mappedCorner,1,false,false,allowance);};
        const double det=transform[0]*transform[3]-transform[1]*transform[2];
        if(radius==0||current()==mappedCorner||(x1==x2&&y1==y2)||det==0)return line();
        // The last point has already been transformed, possibly under a
        // different CTM. Construct the circle in the current user space.
        const auto delta=sub(current(),mappedCorner);
        const Point incoming{(transform[3]*delta[0]-transform[2]*delta[1])/det,
                             (transform[0]*delta[1]-transform[1]*delta[0])/det};
        const auto outgoing=sub(Point{x2,y2},corner);
        const double before=std::hypot(incoming[0],incoming[1]),after=std::hypot(outgoing[0],outgoing[1]);
        if(!(before>0)||!(after>0)||!std::isfinite(before)||!std::isfinite(after))return line();
        if(cross(incoming,outgoing)==0)return line();
        const Point a{incoming[0]/before,incoming[1]/before},b{outgoing[0]/after,outgoing[1]/after};
        const double turn=cross(a,b),cosine=dot(a,b);
        if(turn==0)return line();
        const double tangent=radius*(cosine>0?(1+cosine)/std::abs(turn):std::abs(turn)/(1-cosine));
        const auto startPoint=add(corner,scale(a,tangent)),endPoint=add(corner,scale(b,tangent));
        const double side=std::copysign(1.,turn);
        const auto startRadius=scale(normal(a),-side),endRadius=scale(normal(b),side);
        const auto center=sub(startPoint,scale(startRadius,radius));
        const auto centerDevice=map(transform,center[0],center[1]);
        const auto startDevice=map(transform,startPoint[0],startPoint[1]);
        const auto endDevice=map(transform,endPoint[0],endPoint[1]);
        const Point u{transform[0]*radius,transform[1]*radius},v{transform[2]*radius,transform[3]*radius};
        if(!finite(centerDevice)||!finite(startDevice)||!finite(endDevice)||!finite(u)||!finite(v))return true;
        const double angle=std::atan2(startRadius[1],startRadius[0]);
        const double sweep=std::atan2(cross(startRadius,endRadius),dot(startRadius,endRadius));
        std::vector<Point> points;
        if(!arcPoints(centerDevice,u,v,angle,sweep,points,allowance))return false;
        points.front()=startDevice;
        if(points.size()>1)points.back()=endDevice;
        return !std::all_of(points.begin(),points.end(),finite)||
            append(points.data(),points.size(),false,false,allowance);
    }
    bool roundRect(const Transform& transform,double x,double y,double w,double h,
                   std::array<Point,4> radii,std::size_t allowance) {
        if(!std::isfinite(w)||!std::isfinite(h))return true;
        const auto origin=map(transform,x,y);
        if(!finite(origin))return true;
        for(const auto& r:radii)
            if(!std::isfinite(r[0])||!std::isfinite(r[1])||r[0]<0||r[1]<0)return true;
        // Radii are specified before reflecting a negative width or height.
        const double sx=std::signbit(w)?-1.:1.,sy=std::signbit(h)?-1.:1.;
        w=std::abs(w);h=std::abs(h);
        const auto fit=[](double length,double a,double b) {
            const double largest=std::max(a,b);
            return largest==0?1.:(length/largest)/(a/largest+b/largest);
        };
        const double scale=std::min({1.,fit(w,radii[0][0],radii[1][0]),
            fit(h,radii[1][1],radii[2][1]),fit(w,radii[2][0],radii[3][0]),
            fit(h,radii[3][1],radii[0][1])});
        for(auto& r:radii){r[0]*=scale;r[1]*=scale;}
        if(std::all_of(radii.begin(),radii.end(),[](const Point& r){return r[0]==0&&r[1]==0;}))
            return rect(transform,x,y,sx*w,sy*h,allowance);
        const Transform local{transform[0]*sx,transform[1]*sx,transform[2]*sy,transform[3]*sy,origin[0],origin[1]};
        const auto& [ul,ur,lr,ll]=radii;
        const std::array<Point,4> centers{{{w-ur[0],ur[1]},{w-lr[0],h-lr[1]},
                                           {ll[0],h-ll[1]},{ul[0],ul[1]}}};
        const std::array<Point,4> starts{{{w-ur[0],0},{w,h-lr[1]},{ll[0],h},{0,ul[1]}}};
        const std::array<Point,4> ends{{{w,ur[1]},{w-lr[0],h},{0,h-ll[1]},{ul[0],0}}};
        const auto first=map(local,ul[0],0);
        std::vector<Point> points{first};
        for(std::size_t i=0;i<4;++i){
            const auto r=radii[(i+1)%4];
            const auto center=map(local,centers[i][0],centers[i][1]);
            const Point u{local[0]*r[0],local[1]*r[0]},v{local[2]*r[1],local[3]*r[1]};
            const auto start=map(local,starts[i][0],starts[i][1]);
            const auto end=map(local,ends[i][0],ends[i][1]);
            if(!finite(center)||!finite(u)||!finite(v)||!finite(start)||!finite(end))return true;
            if(r[0]==0||r[1]==0) {
                if(points.size()>=allowance)return false;
                if(points.back()!=start)points.push_back(start);
                if(points.back()!=end){
                    if(points.size()>=allowance)return false;
                    points.push_back(end);
                }
            } else {
                const auto index=points.size();
                if(!arcPoints(center,u,v,(double(i)-1)*tau/4,tau/4,points,allowance))return false;
                points[index]=start;
                points.back()=end;
            }
        }
        if(!std::all_of(points.begin(),points.end(),finite))return true;
        if(points.size()>1&&points.front()==points.back())points.pop_back();
        if(!append(points.data(),points.size(),true,true,allowance))return false;
        closedContinuation_=origin;
        return true;
    }
    bool curve(const Transform& transform,const std::array<double,6>& values,bool quadratic,std::size_t allowance) {
        const Point control1=map(transform,values[0],values[1]);
        const Point control2=map(transform,values[2],values[3]);
        const Point end=quadratic?control2:map(transform,values[4],values[5]);
        if(!finite(control1)||!finite(control2)||!finite(end))return true;
        const bool empty=paths_.empty();
        const Point start=empty?control1:current();
        const std::array<Point,4> cubic{start,quadratic?mix(start,control1,2./3):control1,
            quadratic?mix(end,control1,2./3):control2,end};
        std::vector<Point> points;
        if(empty)points.push_back(start);
        if(!flatten(cubic,points,allowance,0))return false;
        return append(points.data(),points.size(),false,false,allowance);
    }

private:
    static Point map(const Transform& m,double x,double y) {
        return {m[0]*x+m[2]*y+m[4],m[1]*x+m[3]*y+m[5]};
    }
    static bool finite(const Point& p) {
        return liveshell_canvas::number(p[0])&&liveshell_canvas::number(p[1]);
    }
    static bool arcPoints(Point center,Point u,Point v,double start,double sweep,
                          std::vector<Point>& points,std::size_t allowance) {
        const double radius=std::hypot(u[0],u[1])+std::hypot(v[0],v[1]);
        // Subdivide by backing-pixel curvature for subpixel arc accuracy.
        const double step=radius>0.2?std::min(tau/8,2*std::acos(std::clamp(1-.2/radius,-1.,1.))):tau/8;
        const double segments=sweep==0?0:std::ceil(std::abs(sweep)/step);
        if(segments>=double(liveshell_canvas::maxPathPoints)||points.size()+segments+1>allowance)return false;
        points.reserve(points.size()+std::size_t(segments)+1);
        for(std::size_t i=0;i<=segments;++i){
            const double angle=start+(segments?sweep*double(i)/segments:0);
            const double c=std::cos(angle),s=std::sin(angle);
            points.push_back({center[0]+c*u[0]+s*v[0],center[1]+c*u[1]+s*v[1]});
        }
        return true;
    }
    static Point mix(const Point& a,const Point& b,double t=.5) {
        return {a[0]+(b[0]-a[0])*t,a[1]+(b[1]-a[1])*t};
    }
    static double distanceSq(const Point& point,const Point& start,const Point& end) {
        const double dx=end[0]-start[0],dy=end[1]-start[1],den=dx*dx+dy*dy;
        const double t=den?std::clamp(((point[0]-start[0])*dx+(point[1]-start[1])*dy)/den,0.,1.):0;
        const auto match=mix(start,end,t);
        const double x=point[0]-match[0],y=point[1]-match[1];
        return x*x+y*y;
    }
    static bool flatten(const std::array<Point,4>& p,std::vector<Point>& points,std::size_t limit,int depth) {
        if(points.size()>=limit)return false;
        if(depth==12||(distanceSq(p[1],p[0],p[3])<=.04&&distanceSq(p[2],p[0],p[3])<=.04)){
            points.push_back(p[3]);
            return true;
        }
        const auto a=mix(p[0],p[1]),b=mix(p[1],p[2]),c=mix(p[2],p[3]);
        const auto d=mix(a,b),e=mix(b,c),middle=mix(d,e);
        return flatten({p[0],a,d,middle},points,limit,depth+1)&&
               flatten({middle,e,c,p[3]},points,limit,depth+1);
    }
    Point current() const {
        if(closedContinuation_)return *closedContinuation_;
        const auto& path=paths_.back();
        return path.closed?path.points.front():path.points.back();
    }
    bool append(const Point* points,std::size_t count,bool newPath,bool closed,std::size_t allowance) {
        const bool continueClosed=!newPath&&!paths_.empty()&&paths_.back().closed;
        const bool newSubpath=paths_.empty()||newPath||continueClosed;
        if(!count)return true;
        if(count+continueClosed>allowance||(newSubpath&&paths_.size()>=liveshell_canvas::maxPathSubpaths))return false;
        if(newSubpath){
            Subpath subpath;
            subpath.closed=closed;
            subpath.points.reserve(count+continueClosed);
            if(continueClosed)subpath.points.push_back(current());
            subpath.points.insert(subpath.points.end(),points,points+count);
            paths_.push_back(std::move(subpath));
        } else {
            auto& row=paths_.back().points;
            row.insert(row.end(),points,points+count);
        }
        size_+=count+continueClosed;
        closedContinuation_.reset();
        return true;
    }
    std::vector<Subpath> paths_;
    std::optional<Point> closedContinuation_;
    std::size_t size_=0;
};
} // namespace liveshell_web
