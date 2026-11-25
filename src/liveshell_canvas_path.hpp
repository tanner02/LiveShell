// Bounded scan conversion for device-space Canvas2D paths. GPL-3.0.
#pragma once

#include "liveshell_canvas.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <type_traits>
#include <vector>

namespace liveshell_canvas {
using PathPoint = std::array<double,2>;
struct PathSubpath { std::vector<PathPoint> points; bool closed = false; };
enum class PathFillRule { Nonzero, EvenOdd };
enum class PathLineCap { Butt, Round, Square };
enum class PathLineJoin { Miter, Round, Bevel };
struct PathStroke {
    double width = 1, miterLimit = 10;
    PathLineCap cap = PathLineCap::Butt;
    PathLineJoin join = PathLineJoin::Miter;
    std::array<double,6> transform{1,0,0,1,0,0};
    std::vector<double> dash;
    double dashOffset = 0;
};
inline constexpr std::size_t maxPathPoints = 4096, maxPathSubpaths = 512;
inline constexpr std::size_t maxPathDashEntries = 128;

namespace canvas_path_detail {
constexpr std::size_t maxEdges = 65536, maxSpans = 131072;
constexpr std::size_t maxScanWork = 2u << 20, maxPaintWork = 8u << 20;
constexpr int samples = 2;

inline PathPoint add(PathPoint a, PathPoint b) { return {a[0]+b[0],a[1]+b[1]}; }
inline PathPoint sub(PathPoint a, PathPoint b) { return {a[0]-b[0],a[1]-b[1]}; }
inline PathPoint scale(PathPoint p, double s) { return {p[0]*s,p[1]*s}; }
inline PathPoint normal(PathPoint p) { return {-p[1],p[0]}; }
inline double cross(PathPoint a, PathPoint b) { return a[0]*b[1]-a[1]*b[0]; }
inline double dot(PathPoint a, PathPoint b) { return a[0]*b[0]+a[1]*b[1]; }

template<class Points> inline double twiceArea(const Points& points) {
    double area = 0;
    for (std::size_t i=1; i+1<points.size(); ++i)
        area += cross(sub(points[i],points[0]),sub(points[i+1],points[0]));
    return area;
}

template<class Points> inline bool hitBoundary(const Points& points, PathPoint point, int& winding) {
    if (points.size() < 2) return false;
    for (std::size_t i=0,last=points.size()-1; i<points.size(); last=i++) {
        const auto a = points[last], b = points[i];
        if (a==b || point[1]<std::min(a[1],b[1]) || point[1]>std::max(a[1],b[1])) continue;
        const long double dx=static_cast<long double>(b[0])-a[0],dy=static_cast<long double>(b[1])-a[1];
        const long double px=static_cast<long double>(point[0])-a[0],py=static_cast<long double>(point[1])-a[1];
        const long double side=dx*py-dy*px;
        if (side==0 && point[0]>=std::min(a[0],b[0]) && point[0]<=std::max(a[0],b[0])) return true;
        if (a[1]<=point[1] && b[1]>point[1] && side>0) ++winding;
        else if (b[1]<=point[1] && a[1]>point[1] && side<0) --winding;
    }
    return false;
}

inline bool valid(const std::vector<PathSubpath>& path) {
    if (path.size() > maxPathSubpaths) return false;
    std::size_t remaining = maxPathPoints;
    for (const auto& subpath : path) {
        if (subpath.points.size() > remaining) return false;
        remaining -= subpath.points.size();
        for (const auto& p : subpath.points)
            if (!number(p[0]) || !number(p[1])) return false;
    }
    return true;
}

struct Edge {
    PathPoint high, low;
    int first, last, winding;
};
using Span = ClipSpan;
struct Crossing { double x; int winding; };
struct Delta { int x, coverage; };
struct RowDeltas {
    std::array<Delta,4> values{};
    std::size_t size = 0;
    const Delta* begin() const { return values.data(); }
    const Delta* end() const { return begin()+size; }
    void add(int x, int coverage) { values[size++] = {x,coverage}; }
};

inline int sampleIndex(double boundary, int limit) {
    return int(std::ceil(std::clamp(samples*boundary-.5,0.,double(samples*limit))));
}

inline std::size_t sortWork(std::size_t count) {
    std::size_t levels = 1;
    for (auto n=count; n>1; n/=2) ++levels;
    return count*levels;
}

class Scan {
    int width_, height_, padding_;
    std::vector<Edge> edges_;
    std::size_t work_ = maxScanWork;

    bool spend(std::size_t amount) {
        if (amount > work_) return false;
        work_ -= amount;
        return true;
    }

    RowDeltas interval(double left, double right,int sampleRow,bool masks) const {
        RowDeltas result;
        const int first = sampleIndex(left+padding_,width_), end = sampleIndex(right+padding_,width_);
        if (first >= end) return result;
        const int low=masks?1<<(samples*sampleRow):1,high=masks?low*2:1,full=low+high;
        const int firstPixel = first/samples, lastPixel = (end-1)/samples;
        if (firstPixel == lastPixel) {
            const int coverage=end-first==samples?full:first%samples?high:low;
            result.add(firstPixel,coverage);
            result.add(firstPixel+1,-coverage);
        } else {
            result.add(firstPixel,first%samples?high:full);
            if (first%samples) result.add(firstPixel+1,low);
            result.add(end/samples,end%samples?-high:-full);
            if (end%samples) result.add(end/samples+1,-low);
        }
        return result;
    }

    static double intersection(const Edge& edge, double sampleY) {
        const double t = (sampleY-edge.high[1])/(edge.low[1]-edge.high[1]);
        return edge.high[0]+(edge.low[0]-edge.high[0])*t;
    }

    template<class Iterator> bool emit(int y, Iterator change, Iterator end,
                                       std::vector<Span>& output) const {
        int previous = 0, coverage = 0;
        while (change!=end) {
            const int x = change->x;
            int delta = 0;
            do { delta+=change++->coverage; } while (change!=end && change->x==x);
            if (!delta) continue;
            if (coverage>0 && previous<x) {
                if (output.size() == maxSpans) return false;
                output.push_back({y-padding_,previous-padding_,x-padding_,coverage});
            }
            coverage += delta;
            previous = x;
        }
        return true;
    }

public:
    Scan(int width, int height, int padding = 0)
        : width_(width+2*padding), height_(height+2*padding), padding_(padding) {}

    template<class Points> bool polygon(const Points& points, bool uniformWinding = false) {
        if (points.size() < 3) return true;
        int direction = 1;
        if (uniformWinding) {
            // Stroke primitives have a common winding so overlaps form a union.
            const double area = twiceArea(points);
            if (area == 0) return true;
            if (area < 0) direction = -1;
        }
        for (std::size_t i=0, last=points.size()-1; i<points.size(); last=i++) {
            const auto a = points[last], b = points[i];
            const bool down = a[1] < b[1];
            const auto high = down ? a : b, low = down ? b : a;
            const int first = sampleIndex(high[1]+padding_,height_), end = sampleIndex(low[1]+padding_,height_);
            if (first >= end) continue;
            if (edges_.size() == maxEdges) return false;
            edges_.push_back({high,low,first,end,down ? direction : -direction});
        }
        return true;
    }

    bool spans(PathFillRule rule, std::vector<Span>& output,bool masks=false) {
        if (edges_.empty()) return true;
        if (!spend(sortWork(edges_.size()))) return false;
        const auto final = std::max_element(edges_.begin(),edges_.end(),
            [](const Edge& a, const Edge& b) { return a.last<b.last; })->last;
        std::sort(edges_.begin(),edges_.end(),[](const Edge& a, const Edge& b) { return a.first<b.first; });
        std::vector<const Edge*> active;
        std::vector<Crossing> crossings;
        std::vector<Delta> changes;
        auto next = edges_.begin();
        const auto earlier=[](const Delta& a, const Delta& b) { return a.x<b.x; };
        for (int y=edges_.front().first/samples; y<=(final-1)/samples; ++y) {
            if (active.empty() && next!=edges_.end()) y = std::max(y,next->first/samples);
            changes.clear();
            std::array<RowDeltas,samples> single;
            for (int iy=0; iy<samples; ++iy) {
                const int row = y*samples+iy;
                active.erase(std::remove_if(active.begin(),active.end(),
                    [row](const Edge* e) { return e->last<=row; }),active.end());
                while (next != edges_.end() && next->first<=row) active.push_back(&*next++);
                if (!spend(sortWork(active.size()))) return false;
                const double sampleY = (row+.5)/samples-padding_;
                if (active.size()==2) {
                    const double a = intersection(*active[0],sampleY), b = intersection(*active[1],sampleY);
                    single[iy] = interval(std::min(a,b),std::max(a,b),iy,masks);
                    continue;
                }
                if (active.empty()) continue;
                crossings.clear();
                for (const auto* e : active) crossings.push_back({intersection(*e,sampleY),e->winding});
                std::sort(crossings.begin(),crossings.end(),
                    [](const Crossing& a, const Crossing& b) { return a.x<b.x; });
                int winding = 0;
                double previous = 0;
                for (const auto& crossing : crossings) {
                    const bool inside = rule==PathFillRule::EvenOdd ? winding%2!=0 : winding!=0;
                    if (inside) {
                        const auto rowDeltas = interval(previous,crossing.x,iy,masks);
                        changes.insert(changes.end(),rowDeltas.begin(),rowDeltas.end());
                    }
                    winding += crossing.winding;
                    previous = crossing.x;
                }
            }
            // At most one interval on each subsample row is common for
            // triangles, convex fills and simple strokes.
            if (changes.empty()) {
                std::array<Delta,8> merged;
                const auto end = std::merge(single[0].begin(),single[0].end(),single[1].begin(),
                                            single[1].end(),merged.begin(),earlier);
                if (!spend(single[0].size+single[1].size) || !emit(y,merged.begin(),end,output)) return false;
                continue;
            }
            for (const auto& rowDeltas : single)
                changes.insert(changes.end(),rowDeltas.begin(),rowDeltas.end());
            if (!spend(sortWork(changes.size()))) return false;
            std::sort(changes.begin(),changes.end(),earlier);
            if (!emit(y,changes.begin(),changes.end(),output)) return false;
        }
        return true;
    }
};

// Source-over for an antialiased edge of an otherwise opaque solid paint.
inline void drawOpaqueEdge(std::uint8_t* pixel, Color color, unsigned coverage) {
    const std::array<std::uint8_t,3> rgb{color.r,color.g,color.b};
    if (pixel[3]==0) {
        pixel[0]=color.r; pixel[1]=color.g; pixel[2]=color.b; pixel[3]=std::uint8_t(coverage);
        return;
    }
    if (pixel[3]==255) {
        for (unsigned c=0;c<3;++c)
            pixel[c]=std::uint8_t((rgb[c]*coverage+pixel[c]*(255-coverage)+127)/255);
        return;
    }
    const double sourceAlpha=coverage/255., destinationAlpha=pixel[3]/255.;
    const double factor=1-sourceAlpha;
    const double alpha=std::min(1.,sourceAlpha+destinationAlpha*factor);
    for (unsigned c=0;c<3;++c)
        pixel[c]=byte((rgb[c]*sourceAlpha+pixel[c]*destinationAlpha*factor)/alpha);
    pixel[3]=byte(alpha*255.);
}

inline bool draw(Canvas& canvas, const Paint& paint, const std::vector<Span>& spans) {
    const bool whole = canvas.state.blend==Blend::Copy || canvas.state.blend==Blend::SourceIn ||
                       canvas.state.blend==Blend::DestinationIn;
    const bool opaque = canvas.state.blend==Blend::SourceOver && canvas.state.globalAlpha==1 &&
                        paint.kind==Paint::Kind::Solid && paint.color.a==255 &&
                        (!canvas.state.colorFilter || !canvas.state.colorFilter->pointActive());
    const std::size_t paintCost = paint.kind==Paint::Kind::Solid ? 1 : std::max<std::size_t>(4,paint.stops.size()+1);
    if(canvas.state.clip){
        int left=canvas.width,right=0;
        for(const auto& span:spans){left=std::min(left,span.left);right=std::max(right,span.right);}
        const int top=spans.empty()?0:spans.front().y,bottom=spans.empty()?0:spans.back().y+1;
        // Clip and path share subpixel samples. The rasterizer applies the
        // outer clip coverage after blending, so return the fraction inside it.
        auto current=spans.begin();
        const auto coverage=[&](double x,double y){
            while(current!=spans.end()&&(current->y<int(y)||(current->y==int(y)&&current->right<=x)))
                ++current;
            if(current==spans.end()||current->y!=int(y)||current->left>x)return 0.;
            const int mask=canvas.state.clip->maskAt(int(x),int(y));
            return mask?double(sampleCount(mask&current->coverage))/sampleCount(mask):0.;
        };
        const auto transform=canvas.state.transform;
        canvas.state.transform={1,0,0,1,0,0};
        const bool drawn=canvas.fillCoverage(left,top,std::max(0,right-left),bottom-top,paint,
                                             coverage,paintCost,maxPaintWork,false);
        canvas.state.transform=transform;
        return drawn;
    }
    std::size_t remaining = maxPaintWork;
    if (whole) {
        const auto pixels = std::size_t(canvas.width)*canvas.height;
        if (pixels > remaining) return false;
        remaining -= pixels;
    }
    const auto coveredCost = paintCost - (whole ? 1u : 0u);
    std::size_t longestOpaque = 0;
    for (const auto& span : spans) {
        const auto pixels = std::size_t(span.right-span.left);
        if (coveredCost && pixels>remaining/coveredCost) return false;
        remaining -= pixels*coveredCost;
        if(opaque&&span.coverage==samples*samples)longestOpaque=std::max(longestOpaque,pixels);
    }

    if (opaque) {
        std::array<std::uint32_t,Canvas::webAxisLimit> row;
        const std::uint8_t rgba[]{paint.color.r,paint.color.g,paint.color.b,255};
        std::uint32_t packed;
        std::memcpy(&packed,rgba,sizeof(packed));
        std::fill_n(row.data(),longestOpaque,packed);
        for (const auto& span : spans) {
            const auto offset=(std::size_t(span.y)*canvas.width+span.left)*4;
            auto* pixel=canvas.pixels.data()+offset;
            const auto pixels=std::size_t(span.right-span.left);
            if (span.coverage==samples*samples) {
                std::memcpy(pixel,row.data(),pixels*4);
            } else {
                const auto coverage=unsigned((255*span.coverage+samples*samples/2)/(samples*samples));
                for (std::size_t i=0;i<pixels;++i,pixel+=4) drawOpaqueEdge(pixel,paint.color,coverage);
            }
        }
        return true;
    }

    // Paths and their paint coordinates are already in device space.
    const auto transform = canvas.state.transform;
    canvas.state.transform = {1,0,0,1,0,0};
    bool drawn = true;
    if (whole && spans.empty()) {
        drawn = canvas.fillCoverage(0,0,0,0,paint,[](double,double) { return 0.; },1,SIZE_MAX,false);
    } else if (whole) {
        int left = canvas.width, right = 0;
        for (const auto& span : spans) {
            left = std::min(left,span.left);
            right = std::max(right,span.right);
        }
        const int top = spans.front().y, bottom = spans.back().y+1;
        auto current = spans.begin();
        drawn = canvas.fillCoverage(left,top,right-left,bottom-top,paint,[&](double x,double y) {
            while (current!=spans.end() && (current->y<int(y) || (current->y==int(y) && current->right<=x)))
                ++current;
            return current!=spans.end() && current->y==int(y) && current->left<=x
                ? double(current->coverage)/(samples*samples) : 0.;
        },1,SIZE_MAX,false);
    } else {
        for (const auto& span : spans) {
            const double coverage = double(span.coverage)/(samples*samples);
            drawn &= canvas.fillCoverage(span.left,span.y,span.right-span.left,1,paint,
                [coverage](double,double) { return coverage; },1,SIZE_MAX,false);
        }
    }
    canvas.state.transform = transform;
    return drawn;
}

inline bool drawSpatial(Canvas& canvas, const Paint& paint, const std::vector<Span>& spans) {
    int left = 0, top = 0, right = 0, bottom = 0;
    if (!spans.empty()) {
        left = spans.front().left;
        right = spans.front().right;
        top = spans.front().y;
        bottom = spans.back().y+1;
    }
    const std::size_t paintCost = paint.kind==Paint::Kind::Solid ? 1 : std::max<std::size_t>(4,paint.stops.size()+1);
    std::size_t remaining = maxPaintWork/paintCost;
    for (const auto& span : spans) {
        const auto pixels = std::size_t(span.right-span.left);
        if (pixels>remaining) return false;
        remaining -= pixels;
        left = std::min(left,span.left);
        right = std::max(right,span.right);
    }
    if (!canvas.spatialRegionFits(left,top,right,bottom)) return false;
    auto current = spans.begin();
    return canvas.paintSpatial(left,top,right,bottom,[&](int x,int y) {
        while (current!=spans.end() && (current->y<y || (current->y==y && current->right<=x)))
            ++current;
        if (current==spans.end() || current->y!=y || current->left>x) return Color{0,0,0,0};
        Color color = paint.sample(x+.5,y+.5);
        color.a = byte(double(color.a)*current->coverage/(samples*samples));
        return color;
    });
}

template<class Outline> bool rasterPath(Canvas& canvas, const Paint& paint, PathFillRule rule, Outline outline) {
    std::vector<Span> spans;
    if (canvas.spatialFilter()) {
        Scan scan(canvas.width,canvas.height,canvas.spatialRadius());
        if (outline(scan) && scan.spans(rule,spans) && drawSpatial(canvas,paint,spans)) return true;
        spans.clear();
    }
    Scan scan(canvas.width,canvas.height);
    return outline(scan) && scan.spans(rule,spans,bool(canvas.state.clip)) && draw(canvas,paint,spans);
}

struct StrokeSpace {
    const std::array<double,6>& matrix;
    double determinant;
    PathPoint outward(PathPoint p) const {
        return {matrix[0]*p[0]+matrix[2]*p[1],matrix[1]*p[0]+matrix[3]*p[1]};
    }
    PathPoint inward(PathPoint p) const {
        return {(matrix[3]*p[0]-matrix[2]*p[1])/determinant,
                (matrix[0]*p[1]-matrix[1]*p[0])/determinant};
    }
};

struct StrokeDot { PathPoint point, direction; };

inline bool dashPath(const std::vector<PathSubpath>& path, const PathStroke& style,
                     const StrokeSpace& space, double period,
                     std::vector<PathSubpath>& runs, std::vector<StrokeDot>& dots) {
    double phase = std::fmod(style.dashOffset,period);
    if (phase < 0) phase += period;
    if (phase == period) phase = 0;
    const auto next = [&](std::size_t index) { return (index+1)%style.dash.size(); };
    std::size_t initial = 0, steps = 0;
    while (phase > 0 && phase >= style.dash[initial]) {
        phase -= style.dash[initial];
        initial = next(initial);
        if (++steps > style.dash.size()) return false;
    }
    std::vector<PathPoint> points;
    for (const auto& subpath : path) {
        points = subpath.points;
        points.erase(std::unique(points.begin(),points.end()),points.end());
        if (subpath.closed && points.size()>1 && points.front()==points.back()) points.pop_back();
        if (points.size()<2) continue;
        const auto firstRun = runs.size();
        bool continuing = false, startsAtSeam = false;
        std::size_t index = initial;
        double remaining = style.dash[index]-phase;
        const auto advance = [&] { index = next(index); remaining = style.dash[index]; };
        const auto skipZeroes = [&](PathPoint p, PathPoint direction) {
            while (remaining == 0) {
                if (++steps > maxEdges) return false;
                if (index%2==0 && style.cap!=PathLineCap::Butt) dots.push_back({p,direction});
                advance();
            }
            return true;
        };
        const auto edges = subpath.closed ? points.size() : points.size()-1;
        PathPoint lastDirection{};
        for (std::size_t i=0; i<edges; ++i) {
            const auto a = points[i], b = points[(i+1)%points.size()];
            const auto difference = space.inward(sub(b,a));
            const double length = std::hypot(difference[0],difference[1]);
            if (!(length>0) || !std::isfinite(length)) return false;
            lastDirection = {difference[0]/length,difference[1]/length};
            const auto pointAt = [&](double distance) {
                return distance==length ? b : add(a,scale(sub(b,a),distance/length));
            };
            for (double consumed=0; consumed<length;) {
                if (++steps > maxEdges || !skipZeroes(pointAt(consumed),lastDirection)) return false;
                const bool cut = remaining <= length-consumed;
                const double end = cut ? std::min(length,consumed+remaining) : length;
                if (!(end>consumed)) return false;
                if (index%2==0) {
                    if (!continuing) {
                        startsAtSeam |= i==0 && consumed==0;
                        runs.push_back({{pointAt(consumed)},false});
                    }
                    runs.back().points.push_back(pointAt(end));
                    continuing = !cut;
                }
                if (cut) advance();
                else remaining -= length-consumed;
                consumed = end;
            }
        }
        if (!skipZeroes(subpath.closed ? points.front() : points.back(),lastDirection)) return false;
        if (subpath.closed && startsAtSeam && continuing) {
            if (runs.size()==firstRun+1) runs.back().closed=true;
            else {
                auto& tail = runs.back().points;
                const auto& head = runs[firstRun].points;
                tail.insert(tail.end(),head.begin()+1,head.end());
                runs[firstRun] = std::move(runs.back());
                runs.pop_back();
            }
        }
    }
    return true;
}

class StrokeHit {
    PathPoint point_;
    std::size_t edgesLeft_ = maxEdges;

    bool spend(std::size_t edges) {
        if (edges > edgesLeft_) return false;
        edgesLeft_ -= edges;
        return true;
    }
public:
    bool hit = false;
    explicit StrokeHit(PathPoint point) : point_(point) {}
    template<class Points> bool polygon(const Points& points, bool) {
        if (!spend(points.size())) return false;
        if (!hit && twiceArea(points)!=0) {
            int winding = 0;
            hit = hitBoundary(points,point_,winding) || winding!=0;
        }
        return true;
    }
    bool round(PathPoint center, const StrokeSpace& space, double radius, unsigned samples) {
        if (!spend(samples)) return false;
        if (!hit) {
            const auto p = space.inward(sub(point_,center));
            hit = std::hypot(p[0],p[1])<=radius;
        }
        return true;
    }
};

template<class Sink> inline bool outline(Sink& scan, const std::vector<PathSubpath>& path,
                                         const PathStroke& style, const StrokeSpace& space,
                                         const std::vector<StrokeDot>& dots) {
    const double radius = style.width*.5;
    constexpr bool hitTest = std::is_same_v<Sink,StrokeHit>;
    std::vector<PathPoint> disk;
    unsigned roundSamples = 0;
    if (style.cap==PathLineCap::Round || style.join==PathLineJoin::Round) {
        constexpr double tau = 6.2831853071795864769;
        const double extent = radius*(std::hypot(space.matrix[0],space.matrix[1])+
                                      std::hypot(space.matrix[2],space.matrix[3]));
        roundSamples = unsigned(std::clamp(std::ceil(tau*std::sqrt(extent)),12.,64.));
        if constexpr (!hitTest) {
            for (unsigned i=0; i<roundSamples; ++i) {
                const double theta = tau*i/roundSamples;
                disk.push_back(space.outward({radius*std::cos(theta),radius*std::sin(theta)}));
            }
        }
    }
    std::vector<PathPoint> translatedDisk, points, directions;
    const auto circle = [&](PathPoint center) {
        if constexpr (hitTest) {
            // Include the true round boundary between tessellated vertices.
            return scan.round(center,space,radius,roundSamples);
        } else {
            translatedDisk.clear();
            for (const auto& offset : disk) translatedDisk.push_back(add(center,offset));
            return scan.polygon(translatedDisk,true);
        }
    };
    for (const auto& [point,direction] : dots) {
        if (style.cap==PathLineCap::Round) {
            if (!circle(point)) return false;
        } else {
            const auto along = space.outward(scale(direction,radius));
            const auto across = space.outward(scale(normal(direction),radius));
            const std::array<PathPoint,4> square{add(add(point,along),across),add(sub(point,along),across),
                sub(sub(point,along),across),sub(add(point,along),across)};
            if (!scan.polygon(square,true)) return false;
        }
    }
    for (const auto& subpath : path) {
        points = subpath.points;
        points.erase(std::unique(points.begin(),points.end()),points.end());
        if (subpath.closed && points.size()>1 && points.front()==points.back()) points.pop_back();
        if (points.size()<2) continue;
        const auto count = subpath.closed ? points.size() : points.size()-1;
        directions.clear();
        for (std::size_t i=0; i<count; ++i) {
            const auto a = points[i], b = points[(i+1)%points.size()];
            const auto difference = space.inward(sub(b,a));
            const double length = std::hypot(difference[0],difference[1]);
            if (!(length>0) || !std::isfinite(length)) return false;
            const PathPoint direction{difference[0]/length,difference[1]/length};
            directions.push_back(direction);
            const auto flank = space.outward(scale(normal(direction),radius));
            const auto cap = style.cap==PathLineCap::Square && !subpath.closed
                ? space.outward(scale(direction,radius)) : PathPoint{};
            const auto start = i==0 ? sub(a,cap) : a, end = i+1==count ? add(b,cap) : b;
            const std::array<PathPoint,4> quad{add(start,flank),add(end,flank),sub(end,flank),sub(start,flank)};
            if (!scan.polygon(quad,true)) return false;
        }
        if (!subpath.closed && style.cap==PathLineCap::Round &&
            (!circle(points.front()) || !circle(points.back()))) return false;
        for (std::size_t i=subpath.closed ? 0u : 1u; i<count; ++i) {
            const auto p = points[i], before = directions[(i+count-1)%count], after = directions[i];
            const double turn = cross(before,after);
            if (style.join==PathLineJoin::Round) {
                if (turn!=0 || dot(before,after)<0)
                    if (!circle(p)) return false;
                continue;
            }
            if (std::abs(turn)<1e-12) continue;
            const double side = turn>0 ? -radius : radius;
            const auto a = scale(normal(before),side), b = scale(normal(after),side);
            const double denominator = 1+dot(before,after);
            const auto outerA = add(p,space.outward(a)), outerB = add(p,space.outward(b));
            if (style.join==PathLineJoin::Miter && denominator>0 &&
                std::sqrt(2/denominator)<=style.miterLimit) {
                const auto tip = add(p,space.outward(scale(add(a,b),1/denominator)));
                if (!scan.polygon(std::array<PathPoint,4>{p,outerA,tip,outerB},true)) return false;
            } else if (!scan.polygon(std::array<PathPoint,3>{p,outerA,outerB},true)) return false;
        }
    }
    return true;
}

inline bool validStroke(const PathStroke& style) {
    if (!number(style.width) || !(style.width>0) || !number(style.miterLimit) || !(style.miterLimit>0))
        return false;
    return std::all_of(style.transform.begin(),style.transform.end(),number) &&
        std::isfinite(style.dashOffset) && style.dash.size()%2==0 && style.dash.size()<=maxPathDashEntries &&
        std::all_of(style.dash.begin(),style.dash.end(),[](double value) { return std::isfinite(value) && value>=0; });
}

template<class Sink> inline bool strokeOutline(Sink& sink, const std::vector<PathSubpath>& path,
                                               const PathStroke& style, const StrokeSpace& space) {
    double period = 0;
    for (double length : style.dash) period += length;
    if (period==0) return outline(sink,path,style,space,{});
    if (!std::isfinite(period)) return false;
    std::vector<PathSubpath> runs;
    std::vector<StrokeDot> dots;
    return dashPath(path,style,space,period,runs,dots) && outline(sink,runs,style,space,dots);
}

} // namespace canvas_path_detail

inline bool scanFillPath(const Canvas& canvas, const std::vector<PathSubpath>& path,
                         PathFillRule rule, int padding, std::vector<ClipSpan>& spans) {
    using namespace canvas_path_detail;
    if (!valid(path) || (rule!=PathFillRule::Nonzero && rule!=PathFillRule::EvenOdd)) return false;
    Scan scan(canvas.width,canvas.height,padding);
    for (const auto& subpath : path)
        if (!scan.polygon(subpath.points)) return false;
    return scan.spans(rule,spans);
}

// Subpaths and paint coordinates are in device pixels. Stroke width, caps and
// joins are expanded under PathStroke's current affine transform.
inline bool fillPath(Canvas& canvas, const std::vector<PathSubpath>& path, const Paint& paint,
                     PathFillRule rule = PathFillRule::Nonzero) {
    using namespace canvas_path_detail;
    if (!valid(path) || (rule!=PathFillRule::Nonzero && rule!=PathFillRule::EvenOdd)) return false;
    if (!canvas.valid() || !std::isfinite(canvas.state.globalAlpha)) return true;
    return rasterPath(canvas,paint,rule,[&](Scan& scan) {
        for (const auto& subpath : path)
            if (!scan.polygon(subpath.points)) return false;
        return true;
    });
}

inline bool strokePath(Canvas& canvas, const std::vector<PathSubpath>& path, const Paint& paint,
                       const PathStroke& style) {
    using namespace canvas_path_detail;
    if (!valid(path) || !validStroke(style)) return false;
    const auto& m = style.transform;
    const StrokeSpace space{m,m[0]*m[3]-m[1]*m[2]};
    if (!canvas.valid() || !std::isfinite(canvas.state.globalAlpha) || std::abs(space.determinant)<1e-18)
        return true;
    return rasterPath(canvas,paint,PathFillRule::Nonzero,[&](Scan& scan) {
        return strokeOutline(scan,path,style,space);
    });
}

inline std::optional<std::array<int,4>> rectangularClip(const std::vector<ClipSpan>& spans) {
    if(spans.empty())return std::array<int,4>{};
    const int left=spans.front().left,top=spans.front().y,right=spans.back().right;
    int row=top,next=left;
    for(const auto& span:spans){
        if(span.y!=row||span.left!=next||span.right>right||span.coverage!=15)return std::nullopt;
        next=span.right;
        if(next==right){++row;next=left;}
    }
    if(next!=left)return std::nullopt;
    return std::array<int,4>{left,top,right-left,row-top};
}

inline bool clipPath(Canvas& canvas,const std::vector<PathSubpath>& path,PathFillRule rule,
                     const std::shared_ptr<ClipBudget>& budget) {
    using namespace canvas_path_detail;
    if(!valid(path))return false;
    auto region=std::make_shared<ClipRegion>();
    Scan scan(canvas.width,canvas.height);
    for(const auto& subpath:path)
        if(!scan.polygon(subpath.points))return false;
    if(!scan.spans(rule,region->spans,true))return false;
    if(canvas.state.clip){
        const auto& a=canvas.state.clip->spans;
        const auto& b=region->spans;
        std::vector<Span> intersection;
        std::size_t i=0,j=0;
        while(i<a.size()&&j<b.size()){
            const auto& one=a[i];
            const auto& two=b[j];
            if(one.y<two.y||(one.y==two.y&&one.right<=two.left)){++i;continue;}
            if(two.y<one.y||(one.y==two.y&&two.right<=one.left)){++j;continue;}
            const auto mask=one.coverage&two.coverage;
            const auto right=std::min(one.right,two.right);
            if(mask){
                if(intersection.size()==maxSpans)return false;
                intersection.push_back({one.y,std::max(one.left,two.left),right,mask});
            }
            if(one.right==right)++i;
            if(two.right==right)++j;
        }
        region->spans.swap(intersection);
    }
    region->rectangle=rectangularClip(region->spans);
    if(budget){
        const auto& before=canvas.state.clip;
        const auto reclaim=before&&before.use_count()==1&&before->budget==budget?before->bytes:0;
        region->bytes=sizeof(ClipRegion)+region->spans.capacity()*sizeof(Span);
        if(region->bytes>ClipBudget::limit-(budget->bytes-reclaim))return false;
        region->budget=budget;
        budget->bytes+=region->bytes;
    }
    canvas.state.clip=std::move(region);
    return true;
}

// The query coordinates and the current path points are already in device
// space. A fill closes open subpaths for the query without changing them.
inline bool isPointInPath(const std::vector<PathSubpath>& path, PathPoint point, PathFillRule rule) {
    using namespace canvas_path_detail;
    if (!number(point[0]) || !number(point[1]) || !valid(path)) return false;
    int winding = 0;
    for (const auto& subpath : path)
        if (hitBoundary(subpath.points,point,winding)) return true;
    return rule==PathFillRule::EvenOdd ? winding%2!=0 : winding!=0;
}

inline bool isPointInStroke(const std::vector<PathSubpath>& path, PathPoint point,
                            const PathStroke& style, bool& inside) {
    using namespace canvas_path_detail;
    inside = false;
    if (!number(point[0]) || !number(point[1])) return true;
    if (!valid(path) || !validStroke(style)) return false;
    const auto& m = style.transform;
    const StrokeSpace space{m,m[0]*m[3]-m[1]*m[2]};
    if (std::abs(space.determinant)<1e-18) return true;
    StrokeHit test(point);
    if (!strokeOutline(test,path,style,space)) return false;
    inside = test.hit;
    return true;
}
} // namespace liveshell_canvas
