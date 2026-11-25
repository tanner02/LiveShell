// Device-space Canvas2D path coverage and compositing checks. GPL-3.0.
#include "../src/liveshell_web_svg_path.hpp"

#include <cassert>
#include <iostream>
#include <limits>

namespace {
using namespace liveshell_canvas;
const Paint white(Color{255,255,255,255});

uint8_t alpha(const Canvas& canvas, int x, int y) {
    return canvas.pixels[(std::size_t(y)*canvas.width+x)*4+3];
}

PathSubpath rect(double left, double top, double right, double bottom) {
    return {{{left,top},{right,top},{right,bottom},{left,bottom}},false};
}

void check_fills() {
    Canvas canvas(24,24);
    assert(fillPath(canvas,{rect(1.5,2,5.5,6)},white));
    assert(alpha(canvas,1,2)==128 && alpha(canvas,2,2)==255 && alpha(canvas,5,2)==128);
    assert(alpha(canvas,0,2)==0 && alpha(canvas,1,6)==0);

    canvas.resize(24,24);
    assert(fillPath(canvas,{{{{2,2},{8,2},{2,8}},false}},white));
    assert(alpha(canvas,4,4)==255 && alpha(canvas,5,4)==64 && alpha(canvas,6,4)==0);

    const auto outer = rect(2,2,20,20);
    auto inner = rect(7,7,15,15);
    canvas.resize(24,24);
    assert(fillPath(canvas,{outer,inner},white,PathFillRule::EvenOdd));
    assert(alpha(canvas,3,3)==255 && alpha(canvas,9,9)==0);
    assert(fillPath(canvas,{outer,inner},white));
    assert(alpha(canvas,9,9)==255);
    canvas.resize(24,24);
    std::reverse(inner.points.begin(),inner.points.end());
    assert(fillPath(canvas,{outer,inner},white));
    assert(alpha(canvas,3,3)==255 && alpha(canvas,9,9)==0);

    canvas.resize(24,24);
    assert(fillPath(canvas,{rect(1,1,8,8),rect(1.5,2.5,3.5,3.5)},white,PathFillRule::EvenOdd));
    assert(alpha(canvas,1,2)==191 && alpha(canvas,2,2)==128 && alpha(canvas,4,2)==255);

    canvas.resize(24,24);
    auto paint = Paint::linear(0,0,24,0);
    assert(paint.addColorStop(0,{0,0,0,255}) && paint.addColorStop(1,white.color));
    canvas.setTransform(2,0,0,3,4,5);
    const auto transform = canvas.state.transform;
    assert(fillPath(canvas,{rect(2,2,22,20)},paint));
    assert(canvas.state.transform==transform);
    assert(canvas.pixels[(2*24+5)*4]==58 && alpha(canvas,5,2)==255);
}

void check_strokes() {
    Canvas canvas(24,24);
    const PathSubpath line{{{4,8},{12,8}},false};
    PathStroke style;
    style.width = 4;
    assert(strokePath(canvas,{line},white,style));
    assert(alpha(canvas,3,8)==0 && alpha(canvas,4,6)==255 && alpha(canvas,11,9)==255);
    assert(alpha(canvas,12,8)==0 && alpha(canvas,4,10)==0);
    canvas.resize(24,24);
    style.cap = PathLineCap::Square;
    assert(strokePath(canvas,{line},white,style));
    assert(alpha(canvas,2,6)==255 && alpha(canvas,13,9)==255 && alpha(canvas,14,9)==0);
    canvas.resize(24,24);
    style.cap = PathLineCap::Round;
    assert(strokePath(canvas,{line},white,style));
    assert(alpha(canvas,2,6)==64 && alpha(canvas,1,8)==0);

    const PathSubpath corner{{{5,8},{12,8},{12,15}},false};
    style.cap = PathLineCap::Butt;
    canvas.resize(24,24);
    assert(strokePath(canvas,{corner},white,style));
    assert(alpha(canvas,13,6)==255);
    canvas.resize(24,24);
    style.miterLimit = 1;
    assert(strokePath(canvas,{corner},white,style));
    assert(alpha(canvas,13,6)==0);
    style.join = PathLineJoin::Round;
    assert(strokePath(canvas,{corner},white,style));
    assert(alpha(canvas,13,6)==64);

    const PathSubpath open{{{3,3},{14,3},{14,14}},false};
    auto closed = open;
    closed.closed = true;
    style.width = 2;
    canvas.resize(24,24);
    assert(strokePath(canvas,{open},white,style));
    assert(alpha(canvas,8,8)==0);
    assert(strokePath(canvas,{closed},white,style));
    assert(alpha(canvas,8,8)==255);

    canvas.resize(24,24);
    style.transform = {-2,0,0,3,122,-50};
    style.cap = PathLineCap::Square;
    canvas.state.globalAlpha = .5;
    const Paint translucent(Color{255,10,20,128});
    assert(strokePath(canvas,{line,line},translucent,style));
    assert(alpha(canvas,2,5)==64 && alpha(canvas,2,10)==64);
    assert(alpha(canvas,1,8)==0 && alpha(canvas,2,11)==0);
    assert(canvas.pixels[(8*24+4)*4]==255);
}

void check_dashed_strokes() {
    Canvas canvas(24,24);
    const std::vector<PathSubpath> line{{{{4,8},{22,8}},false}};
    PathStroke style;
    style.width=2;
    style.dash={4,4};
    const auto check=[&](const std::vector<PathSubpath>& paths,int x,int y,bool expected) {
        assert(alpha(canvas,x,y)==(expected ? 255 : 0));
        bool inside=!expected;
        assert(isPointInStroke(paths,{x+.5,y+.5},style,inside) && inside==expected);
    };
    assert(strokePath(canvas,line,white,style));
    check(line,5,8,true);
    check(line,9,8,false);
    check(line,13,8,true);

    canvas.resize(24,24);
    style.dashOffset=2;
    assert(strokePath(canvas,line,white,style));
    check(line,5,8,true);
    check(line,7,8,false);
    check(line,11,8,true);

    canvas.resize(24,24);
    style.dashOffset=-2;
    assert(strokePath(canvas,line,white,style));
    check(line,5,8,false);
    check(line,7,8,true);
    check(line,11,8,false);

    canvas.resize(24,24);
    style.dashOffset=0;
    style.transform={2,0,0,3,12,-4};
    assert(strokePath(canvas,line,white,style));
    check(line,9,10,true);
    check(line,13,10,false);
    check(line,21,10,true);

    canvas.resize(24,24);
    style=PathStroke{};
    style.width=4;
    style.dash={10,6};
    const std::vector<PathSubpath> corner{{{{5,8},{12,8},{12,15}},false}};
    assert(strokePath(canvas,corner,white,style));
    check(corner,13,6,true); // The painted interval continues through the miter.
    check(corner,12,13,false);

    canvas.resize(24,24);
    style.dash={6,4};
    style.dashOffset=1;
    auto closed=rect(6,6,14,14);
    closed.closed=true;
    const std::vector<PathSubpath> loop{closed};
    assert(strokePath(canvas,loop,white,style));
    check(loop,4,4,true); // The first and last painted intervals share the closing miter.
    check(loop,12,6,false);

    canvas.resize(24,24);
    style.dash={0,8};
    style.dashOffset=0;
    style.cap=PathLineCap::Round;
    assert(strokePath(canvas,line,white,style));
    check(line,4,8,true); // Two round caps meet at the zero-length dash.
    check(line,8,8,false);
    check(line,12,8,true);

    const auto pixels=canvas.pixels;
    style.dash={.00001,.00001};
    style.dashOffset=0;
    assert(!strokePath(canvas,line,white,style));
    assert(canvas.pixels==pixels);
    bool inside=true;
    assert(!isPointInStroke(line,{5,8},style,inside) && !inside);
}

void check_composition() {
    Canvas canvas(24,24);
    canvas.fillRect(0,0,24,24,white);
    canvas.state.blend = Blend::Copy;
    const Paint red(Color{255,0,0,127});
    assert(fillPath(canvas,{rect(2,2,5,5),rect(8,2,10,5),rect(13,10,17,14)},red));
    assert(alpha(canvas,3,3)==127 && alpha(canvas,9,3)==127 && alpha(canvas,13,11)==127);
    assert(alpha(canvas,0,3)==0 && alpha(canvas,6,3)==0 && alpha(canvas,12,11)==0);
    assert(fillPath(canvas,{},white));
    assert(std::all_of(canvas.pixels.begin(),canvas.pixels.end(),[](uint8_t value) { return value==0; }));

    canvas.state.blend = Blend::SourceOver;
    canvas.fillRect(0,0,24,24,white);
    canvas.state.blend = Blend::DestinationIn;
    assert(fillPath(canvas,{rect(2,2,5,5)},red));
    assert(alpha(canvas,3,3)==127 && alpha(canvas,6,3)==0);
}

void check_opaque_edge_parity() {
    const std::vector<canvas_path_detail::Span> spans{{0,0,256,1},{1,0,256,2},{2,0,256,3}};
    for (const auto color : {Color{0,0,0,255}, Color{255,255,255,255}, Color{4,125,236,255}}) {
        Canvas baseline(256,3);
        for (unsigned y=0;y<3;++y) for (unsigned x=0;x<256;++x) {
            auto* pixel = baseline.pixels.data()+(256*y+x)*4;
            pixel[0]=uint8_t(x*3+y*59);
            pixel[1]=uint8_t(x*47+y*11);
            pixel[2]=uint8_t(x*19+y*31);
            pixel[3]=uint8_t(x);
        }
        auto optimized = baseline;
        const Paint paint(color);
        assert(baseline.fillCoverage(0,0,256,3,paint,[](double,double y) { return .25*(int(y)+1); }));
        assert(canvas_path_detail::draw(optimized,paint,spans));
        assert(optimized.pixels==baseline.pixels);
    }
}

void check_tangent_arcs() {
    liveshell_web::CanvasPath path;
    const std::array<double,6> identity{1,0,0,1,0,0}, stretch{2,0,0,3,0,0};
    assert(path.arcTo(identity,16,4,16,20,5,maxPathPoints));
    assert(path.size()==1 && path.paths().back().points.front()==PathPoint({16,4}));
    path.clear();
    assert(path.point(identity,2,4,true,maxPathPoints));
    assert(!path.arcTo(identity,16,4,16,20,5,1));
    assert(path.size()==1);
    assert(path.arcTo(identity,16,4,16,20,5,maxPathPoints));
    const auto& points=path.paths().back().points;
    assert(points.size()>3 && points[1]==PathPoint({11,4}) && points.back()==PathPoint({16,9}));
    assert(path.point(identity,16,20,false,maxPathPoints));
    Canvas canvas(24,24);
    PathStroke style;
    style.width=2;
    assert(strokePath(canvas,path.paths(),white,style));
    assert(alpha(canvas,7,4)>0 && alpha(canvas,15,13)>0 && alpha(canvas,16,4)==0);

    path.clear();
    assert(path.point(identity,2,12,true,maxPathPoints));
    assert(path.arcTo(stretch,8,4,8,10,2,maxPathPoints));
    assert(path.paths().back().points[1]==PathPoint({12,12}) &&
           path.paths().back().points.back()==PathPoint({16,18}));
    assert(path.arcTo(identity,18,18,20,18,2,maxPathPoints)); // collinear
    assert(path.paths().back().points.back()==PathPoint({18,18}));
    assert(path.arcTo(identity,19,19,21,20,0,maxPathPoints)); // zero radius
    assert(path.paths().back().points.back()==PathPoint({19,19}));
    assert(path.arcTo(identity,20,20,20,20,10,maxPathPoints)); // coincident corners
    assert(path.paths().back().points.back()==PathPoint({20,20}));
    assert(path.arcTo(identity,20,20,21,20,10,maxPathPoints)); // current equals corner
    assert(path.paths().back().points.back()==PathPoint({20,20}));
    const auto count=path.size();
    assert(path.arcTo(identity,1,2,3,4,std::numeric_limits<double>::infinity(),maxPathPoints));
    assert(path.size()==count);
    path.clear();
    assert(path.arcTo(identity,5,6,10,9,-1,maxPathPoints));
    assert(path.size()==1 && path.paths().back().points.front()==PathPoint({5,6}));
}

void check_rounded_rectangles() {
    liveshell_web::CanvasPath path;
    const std::array<double,6> identity{1,0,0,1,0,0}, translate{2,0,0,1,1,6};
    const std::array<PathPoint,4> corner{{{8,7},{0,0},{0,0},{0,0}}};
    assert(!path.roundRect(identity,4,4,16,12,corner,2) && path.size()==0);
    assert(path.roundRect(identity,4,4,16,12,corner,maxPathPoints));
    const auto& subpath=path.paths().back();
    assert(subpath.closed && subpath.points.front()==PathPoint({12,4}));
    Canvas canvas(24,24);
    assert(fillPath(canvas,path.paths(),white));
    assert(alpha(canvas,4,4)==0 && alpha(canvas,19,4)==255 && alpha(canvas,12,9)==255);
    assert(path.point(identity,1,1,false,maxPathPoints));
    assert(path.paths().size()==2 && path.paths().back().points.front()==PathPoint({4,4}));

    path.clear();
    canvas.resize(24,24);
    assert(path.roundRect(identity,20,4,-16,12,corner,maxPathPoints));
    assert(fillPath(canvas,path.paths(),white));
    assert(alpha(canvas,19,4)==0 && alpha(canvas,4,4)==255 && alpha(canvas,12,9)==255);

    path.clear();
    const std::array<PathPoint,4> oversized{{{100,50},{100,50},{100,50},{100,50}}};
    assert(path.roundRect(translate,4,4,20,10,oversized,maxPathPoints));
    assert(path.paths().front().points.front()==PathPoint({29,10}));
    assert(path.arcTo(identity,40,20,40,25,0,maxPathPoints));
    assert(path.paths().back().points.front()==PathPoint({9,10}));

    path.clear();
    canvas.resize(24,24);
    const std::array<PathPoint,4> degenerate{{{0,8},{0,0},{0,0},{0,0}}};
    assert(path.roundRect(identity,4,4,16,12,degenerate,maxPathPoints));
    assert(fillPath(canvas,path.paths(),white));
    assert(alpha(canvas,4,4)==255 && alpha(canvas,19,4)==255 && alpha(canvas,3,4)==0);
}

void check_hit_tests() {
    using Rule = PathFillRule;
    const std::vector<PathSubpath> rings{rect(2,2,20,20),rect(7,7,15,15)};
    assert(isPointInPath(rings,{9,9},Rule::Nonzero));
    assert(!isPointInPath(rings,{9,9},Rule::EvenOdd));
    assert(isPointInPath(rings,{7,9},Rule::EvenOdd));
    assert(isPointInPath(rings,{20,20},Rule::Nonzero));
    assert(!isPointInPath(rings,{20.001,20},Rule::Nonzero));
    assert(!isPointInPath(rings,{2,std::numeric_limits<double>::infinity()},Rule::Nonzero));
    const std::vector<PathSubpath> open{{{{2,2},{8,2},{2,8}},false}};
    assert(isPointInPath(open,{3,3},Rule::Nonzero));
    assert(!open.front().closed && open.front().points.size()==3);

    const std::vector<PathSubpath> line{{{{8,20},{30,20}},false}};
    PathStroke style;
    style.width=2;
    const auto stroke=[&](double x,double y) {
        bool inside=false;
        assert(isPointInStroke(line,{x,y},style,inside));
        return inside;
    };
    assert(stroke(8,19) && !stroke(7.9,20) && !stroke(10,18));
    style.transform={2,0,0,3,120,-80};
    assert(stroke(8,17) && !stroke(7.9,20) && !stroke(10,16.9));
    style.cap=PathLineCap::Square;
    assert(stroke(6,17) && !stroke(5.9,18));
    style.cap=PathLineCap::Round;
    assert(stroke(6,20) && !stroke(6,17));
    style.transform={1,0,0,0,0,0};
    assert(!stroke(10,20));

    const std::vector<PathSubpath> corner{{{{5,8},{12,8},{12,15}},false}};
    style=PathStroke{};
    style.width=4;
    bool inside=false;
    assert(isPointInStroke(corner,{14,6},style,inside) && inside);
    style.miterLimit=1;
    assert(isPointInStroke(corner,{14,6},style,inside) && !inside);
    assert(isPointInStroke(open,{2,5},style,inside) && !inside);

    PathSubpath complex;
    for (int i=0; i<1200; ++i) complex.points.push_back({double(i),double(i%2)});
    style.width=130;
    style.join=PathLineJoin::Round;
    assert(!isPointInStroke({complex},{0,0},style,inside) && !inside);
}

void check_copied_paths() {
    liveshell_web::CanvasPath source,copy;
    const std::array<double,6> identity{1,0,0,1,0,0}, matrix{2,0,0,3,10,12};
    assert(source.rect(identity,2,2,8,8,maxPathPoints));
    assert(!copy.appendPath(source,matrix,3,false) && copy.size()==0);
    assert(copy.appendPath(source,matrix,maxPathPoints,false));
    assert(copy.paths().front().closed && copy.size()==4);
    assert(copy.paths().front().points.front()==PathPoint({14,18}));
    assert(source.paths().front().points.front()==PathPoint({2,2}));
    assert(source.point(identity,30,30,false,maxPathPoints));
    assert(copy.paths().size()==1);
    assert(copy.appendPath(copy,identity,maxPathPoints,true));
    assert(copy.size()==9 && copy.paths().size()==3);
    assert(copy.point(identity,50,50,false,maxPathPoints));
    assert(copy.paths().back().points.front()==PathPoint({14,18}));
    assert(copy.paths().back().points.back()==PathPoint({50,50}));
}

void check_svg_paths() {
    using liveshell_web::parseSvgPath;
    using liveshell_web::CanvasPath;
    CanvasPath parsed,expanded;
    assert(parseSvgPath("M1e1-2E1 20,-10 h5v+8L12 9 z m3 4 5 6",parsed,maxPathPoints));
    const auto& paths=parsed.paths();
    const std::vector<PathPoint> first{{10,-20},{20,-10},{25,-10},{25,-2},{12,9}};
    const std::vector<PathPoint> second{{13,-16},{18,-10}};
    assert(paths.size()==3 && paths[0].points==first && paths[0].closed);
    assert(paths[1].points==second && !paths[1].closed && paths[2].points.front()==second.back());
    assert(parseSvgPath("m.6.5 2-1",parsed,maxPathPoints));
    assert(parsed.paths()[0].points[0]==PathPoint({.6,.5}));
    assert(parsed.paths()[0].points[1]==PathPoint({2.6,-.5}));
    assert(parseSvgPath("M0 0 Q5 10 10 0 t10 0 10 0 L31 0 T40 0",parsed,maxPathPoints));
    assert(parseSvgPath("M0 0 Q5 10 10 0 Q15 -10 20 0 Q25 10 30 0 L31 0 Q31 0 40 0",expanded,maxPathPoints));
    assert(parsed.paths()[0].points==expanded.paths()[0].points);
    assert(parseSvgPath("M0 0 C2 6 8 6 10 0 s8 -6 10 0 8 6 10 0",parsed,maxPathPoints));
    assert(parseSvgPath("M0 0 C2 6 8 6 10 0 C12 -6 18 -6 20 0 C22 6 28 6 30 0",expanded,maxPathPoints));
    assert(parsed.paths()[0].points==expanded.paths()[0].points);

    assert(parseSvgPath("M0 0 A5 5 0 0110 0",parsed,maxPathPoints));
    assert(std::any_of(parsed.paths()[0].points.begin(),parsed.paths()[0].points.end(),
                       [](PathPoint p){return p[1]<-4.8;}));
    assert(parseSvgPath("M0 0 A-2 2 0 0,1 10 0",expanded,maxPathPoints));
    assert(parsed.paths()[0].points==expanded.paths()[0].points);
    assert(parseSvgPath("M0 0 a5 5 0 0010 0",parsed,maxPathPoints));
    assert(std::any_of(parsed.paths()[0].points.begin(),parsed.paths()[0].points.end(),
                       [](PathPoint p){return p[1]>4.8;}));
    assert(parseSvgPath("M0 0 A0 7 45 0 1 10 0 A10 10 0 1 1 10 0",parsed,maxPathPoints));
    assert(parsed.paths()[0].points==std::vector<PathPoint>({{0,0},{10,0}}));
    assert(parseSvgPath("M2 2 L20 2 20 20 2 20 99 Q10 10 12 12",parsed,maxPathPoints));
    assert(parsed.paths()[0].points.size()==4 && isPointInPath(parsed.paths(),{10,10},PathFillRule::Nonzero));
    assert(parseSvgPath("M0 0 L10 0 10 1e+ M3 3",parsed,maxPathPoints));
    assert(parsed.paths()[0].points==std::vector<PathPoint>({{0,0},{10,0}}));
    assert(parseSvgPath("M0 0 A5 5 0 20 10 10 L10 10",parsed,maxPathPoints));
    assert(parsed.paths()[0].points.size()==1);
    assert(!parseSvgPath("M2 2 L5 5",parsed,2) && parsed.paths()[0].points.front()==PathPoint({0,0}));
    assert(!parseSvgPath(std::string(liveshell_web::maxSvgPathBytes+1,' '),parsed,maxPathPoints));
    assert(parseSvgPath("L2 0 M0 0",parsed,maxPathPoints) && parsed.size()==0);
}

void check_clips() {
    const auto budget=std::make_shared<ClipBudget>();
    using Rule=PathFillRule;
    Canvas canvas(24,24);
    assert(canvas.save());
    assert(clipPath(canvas,{rect(2.5,2,12,12)},Rule::Nonzero,budget));
    const auto first=budget->bytes;
    assert(first && canvas.save());
    assert(clipPath(canvas,{rect(2.5,2,12,12)},Rule::Nonzero,budget));
    assert(canvas.state.clip->maskAt(2,4)==10 && budget->bytes==first*2);
    {
        const auto before=canvas.state.clip;
        const auto exhausted=std::make_shared<ClipBudget>();
        exhausted->bytes=ClipBudget::limit;
        assert(!clipPath(canvas,{rect(3,3,7,7)},Rule::Nonzero,exhausted));
        assert(canvas.state.clip==before && exhausted->bytes==ClipBudget::limit);
    }
    assert(fillPath(canvas,{rect(2.5,2,12,12)},white));
    assert(alpha(canvas,2,4)==128 && alpha(canvas,3,4)==255 && alpha(canvas,12,4)==0);
    assert(canvas.restore() && budget->bytes==first);
    assert(canvas.restore() && !canvas.state.clip && budget->bytes==0);

    canvas.resize(24,24);
    assert(clipPath(canvas,{rect(0,0,11.5,14)},Rule::Nonzero,budget));
    assert(fillPath(canvas,{rect(11.5,0,20,14)},white)); // Disjoint samples in the same pixel.
    assert(alpha(canvas,11,5)==0);
    assert(clipPath(canvas,{rect(11.5,0,20,14)},Rule::Nonzero,budget));
    canvas.fillRect(0,0,24,24,white);
    assert(std::all_of(canvas.pixels.begin(),canvas.pixels.end(),[](uint8_t value){return value==0;}));

    canvas.resize(24,24);
    canvas.fillRect(0,0,24,24,white);
    assert(clipPath(canvas,{rect(2.5,2,20,20),rect(7,7,15,15)},Rule::EvenOdd,budget));
    canvas.clearRect(0,0,24,24);
    assert(alpha(canvas,1,4)==255 && alpha(canvas,2,4)==128 && alpha(canvas,3,4)==0 && alpha(canvas,9,9)==255);
    canvas.state.blend=Blend::Copy;
    const Paint red(Color{255,0,0,255});
    canvas.fillRect(4,4,8,5,red);
    assert(alpha(canvas,1,4)==255 && alpha(canvas,4,4)==255 && alpha(canvas,9,9)==255);
    assert(canvas.pixels[(4*24+4)*4+1]==0);
    assert(clipPath(canvas,{},Rule::Nonzero,budget));
    canvas.fillRect(0,0,24,24,red);
    assert(alpha(canvas,1,4)==255 && alpha(canvas,4,4)==255);
    assert(canvas.save());
    canvas.resize(24,24);
    assert(budget->bytes==0 && !canvas.state.clip && !canvas.restore());

    assert(clipPath(canvas,{rect(4,0,8,20)},Rule::Nonzero,budget));
    canvas.fillText("M",0,16,white,16);
    bool ink=false;
    for(int y=0;y<24;++y)for(int x=0;x<24;++x){
        if(x<4||x>=8||y>=20)assert(alpha(canvas,x,y)==0);
        else ink=ink||alpha(canvas,x,y)>0;
    }
    assert(ink);
}

void check_bounds() {
    Canvas canvas(0,0);
    assert(canvas.resize(4000,4000,Canvas::Extent::Web));
    const PathSubpath diagonal{{{-4,3},{4004,3996}},false};
    PathStroke style;
    style.width = 2;
    assert(strokePath(canvas,{diagonal},white,style));
    assert(alpha(canvas,1000,1003)>0 && alpha(canvas,1000,1010)==0);
    assert(fillPath(canvas,{rect(-1e12,-1e12,1e12,1)},white));
    assert(alpha(canvas,3999,0)==255 && alpha(canvas,3999,2)==0);

    std::vector<PathSubpath> complex;
    for (std::size_t i=0; i<maxPathSubpaths; ++i)
        complex.push_back(rect(2000.+i,0,2000.5+i,4000));
    assert(!fillPath(canvas,complex,white));
    assert(alpha(canvas,2001,1)==0);
    const PathSubpath tooMany{std::vector<PathPoint>(maxPathPoints+1,PathPoint{4,4}),false};
    assert(!fillPath(canvas,{tooMany},white));
    const PathSubpath invalid{{{2,2},{3,3},{std::numeric_limits<double>::infinity(),4}},false};
    assert(!strokePath(canvas,{invalid},white,style));
    assert(alpha(canvas,4,4)==0);
}

void check_blur() {
    Canvas canvas(24,24);
    auto filter=std::make_shared<liveshell_canvas_color_filter::Filter>();
    assert(filter->append(liveshell_canvas_color_filter::Kind::Blur,1));
    canvas.state.colorFilter=filter;
    std::size_t budget=4096;
    canvas.setSpatialWorkBudget(&budget);
    assert(fillPath(canvas,{rect(-1,8,0,9)},white));
    assert(alpha(canvas,0,8)==25 && alpha(canvas,1,8)==5 && budget<4096);
    assert(clipPath(canvas,{rect(10,2,16,20)},PathFillRule::Nonzero,{}));
    assert(fillPath(canvas,{rect(9,10,10,11)},white));
    assert(alpha(canvas,9,10)==0 && alpha(canvas,10,10)==25);
    budget=0;
    assert(fillPath(canvas,{rect(12,10,13,11)},white));
    assert(alpha(canvas,12,10)==255 && alpha(canvas,13,10)==0);
}

void check_drop_shadow() {
    using liveshell_canvas_color_filter::Filter;
    const Paint red(Color{255,0,0,128});

    Canvas overlap(12,12);
    auto hard=std::make_shared<Filter>();
    assert(hard->appendDropShadow(0,2,0,{0,0,1,0.5}));
    overlap.state.colorFilter=hard;
    assert(fillPath(overlap,{rect(2,3,5,4)},red));
    assert(alpha(overlap,2,3)==128);
    assert(alpha(overlap,4,3)==160);
    const auto* mixed=overlap.pixels.data()+(3*overlap.width+4)*4;
    assert(mixed[0]==204 && mixed[1]==0 && mixed[2]==51);
    const auto* shadow=overlap.pixels.data()+(3*overlap.width+5)*4;
    assert(shadow[0]==0 && shadow[1]==0 && shadow[2]==255 && shadow[3]==64);
    assert(alpha(overlap,7,3)==0);

    Canvas fractional(12,12);
    auto shifted=std::make_shared<Filter>();
    assert(shifted->appendDropShadow(0,-2.5,1.5,{0,1,0,1}));
    fractional.state.colorFilter=shifted;
    assert(fillPath(fractional,{rect(6,4,7,5)},white));
    assert(alpha(fractional,6,4)==255);
    for(int y=5;y<=6;++y)for(int x=3;x<=4;++x) {
        const auto* pixel=fractional.pixels.data()+(y*fractional.width+x)*4;
        assert(pixel[0]==0 && pixel[1]==255 && pixel[2]==0 && pixel[3]==64);
    }
    assert(alpha(fractional,2,5)==0 && alpha(fractional,5,6)==0);

    Canvas soft(24,24);
    auto blurred=std::make_shared<Filter>();
    assert(blurred->appendDropShadow(2,8,0,{0,0,0,1}));
    soft.state.colorFilter=blurred;
    assert(fillPath(soft,{rect(3,12,4,13)},white));
    assert(alpha(soft,3,12)==255);
    assert(alpha(soft,11,12)>alpha(soft,13,12));
    assert(alpha(soft,13,12)>alpha(soft,18,12));
    assert(alpha(soft,9,12)==alpha(soft,13,12));

    Canvas clipped(12,12);
    clipped.fillRect(0,0,12,12,white);
    assert(clipPath(clipped,{rect(5,2,9,8)},PathFillRule::Nonzero,{}));
    clipped.state.colorFilter=hard;
    clipped.state.blend=Blend::Copy;
    assert(fillPath(clipped,{rect(3,3,4,4)},red));
    assert(alpha(clipped,3,3)==255);
    assert(alpha(clipped,5,3)==64);
    assert(alpha(clipped,7,3)==0);
    assert(alpha(clipped,9,3)==255);
}

void check_context_shadow() {
    using liveshell_canvas_color_filter::Filter;
    using liveshell_canvas_color_filter::Kind;

    Canvas overlap(16,16);
    overlap.state.shadow={2,1,0,{0,0,1,1}};
    assert(fillPath(overlap,{rect(2,2,6,6)},white));
    const auto* source=overlap.pixels.data()+(3*overlap.width+4)*4;
    const auto* shadow=overlap.pixels.data()+(3*overlap.width+6)*4;
    assert(source[0]==255 && source[1]==255 && source[2]==255 && source[3]==255);
    assert(shadow[0]==0 && shadow[1]==0 && shadow[2]==255 && shadow[3]==255);
    assert(alpha(overlap,6,2)==0 && alpha(overlap,8,3)==0);

    Canvas filtered(24,24);
    const Paint red(Color{255,0,0,255});
    auto filter=std::make_shared<Filter>();
    assert(filter->append(Kind::Invert,1) && filter->append(Kind::Opacity,.5));
    filtered.state.colorFilter=filter;
    filtered.state.shadow={7,-2,0,{0,0,1,.5}};
    filtered.state.globalAlpha=.5;
    filtered.setTransform(2,0,0,3,1,2);
    filtered.fillRect(1,2,2,1,red);
    source=filtered.pixels.data()+(8*filtered.width+3)*4;
    shadow=filtered.pixels.data()+(6*filtered.width+10)*4;
    assert(source[0]==0 && source[1]==255 && source[2]==255 && source[3]==64);
    assert(shadow[0]==0 && shadow[1]==0 && shadow[2]==255 && shadow[3]==32);
    assert(alpha(filtered,9,6)==0 && alpha(filtered,14,8)==0);

    Canvas clipped(16,16);
    assert(clipPath(clipped,{rect(6,2,9,8)},PathFillRule::Nonzero,{}));
    clipped.state.shadow={4,0,0,{0,0,1,1}};
    const std::vector<PathSubpath> outsideClip{rect(2,3,5,4)};
    assert(fillPath(clipped,outsideClip,white));
    assert(alpha(clipped,2,3)==0 && alpha(clipped,6,3)==255 && alpha(clipped,8,3)==255);
    assert(alpha(clipped,9,3)==0);
    clipped.state.blend=Blend::Copy;
    assert(fillPath(clipped,outsideClip,white));
    assert(alpha(clipped,6,3)==0 && alpha(clipped,8,3)==0);

    Canvas blurred(24,24), reference(24,24);
    auto dropShadow=std::make_shared<Filter>();
    assert(dropShadow->appendDropShadow(2,10,0,{0,0,1,1}));
    reference.state.colorFilter=dropShadow;
    blurred.state.shadow={10,0,4,{0,0,1,1}};
    const std::vector<PathSubpath> point{rect(3,12,4,13)};
    assert(fillPath(blurred,point,white) && fillPath(reference,point,white));
    assert(alpha(blurred,13,12)>alpha(blurred,15,12) && alpha(blurred,15,12)>0);
    assert(blurred.pixels==reference.pixels);
}
} // namespace

int main() {
    check_fills();
    check_strokes();
    check_dashed_strokes();
    check_composition();
    check_opaque_edge_parity();
    check_tangent_arcs();
    check_rounded_rectangles();
    check_hit_tests();
    check_copied_paths();
    check_svg_paths();
    check_clips();
    check_bounds();
    check_blur();
    check_drop_shadow();
    check_context_shadow();
    std::cout << "Canvas path fills, strokes, compositing, clipping and work bounds passed\n";
}
