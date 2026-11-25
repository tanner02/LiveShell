/* Portable bounded Canvas2D raster primitives. GPL-3.0.
 * Font data below: Daniel Hepper / Marcel Sondaar / IBM, Public Domain.
 * https://github.com/dhepper/font8x8/blob/master/font8x8_basic.h
 * Straight RGBA storage, nearest-neighbour images/text, pixel-centre coverage.
 */
#pragma once
#include "liveshell_canvas_color_filter.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstddef>
#include <cstring>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace liveshell_canvas {
struct Color { uint8_t r = 0, g = 0, b = 0, a = 255; };
struct Stop { double offset; Color color; };
enum class Blend { SourceOver, Copy, Lighter, DestinationIn, DestinationOut, Multiply, Screen, SourceIn, CssColor, SourceAtop };
inline bool number(double n) { return std::isfinite(n) && std::abs(n) <= 1e12; }
using ImageRect = std::array<double,8>;
inline std::optional<ImageRect> normalizeImageRect(int width,int height,ImageRect rect) {
 if(width<=0||height<=0||!std::all_of(rect.begin(),rect.end(),number))return std::nullopt;
 auto& [sx,sy,sw,sh,dx,dy,dw,dh]=rect;
 if(!sw||!sh||!dw||!dh)return std::nullopt;
 if(sw<0){sx+=sw;sw=-sw;}
 if(sh<0){sy+=sh;sh=-sh;}
 if(dw<0){dx+=dw;dw=-dw;}
 if(dh<0){dy+=dh;dh=-dh;}
 // Clip the source and destination in the same proportion. A disjoint
 // source never reaches compositing, even in Copy mode.
 const double left=std::max(0.,sx),top=std::max(0.,sy);
 const double right=std::min(double(width),sx+sw),bottom=std::min(double(height),sy+sh);
 if(right<=left||bottom<=top)return std::nullopt;
 dx+=(left-sx)/sw*dw;
 dy+=(top-sy)/sh*dh;
 dw*=(right-left)/sw;
 dh*=(bottom-top)/sh;
 return ImageRect{left,top,right-left,bottom-top,dx,dy,dw,dh};
}
inline uint8_t byte(double n) { return static_cast<uint8_t>(std::lround(std::clamp(n, 0.0, 255.0))); }
inline Color sampleImagePixel(const uint8_t* data,int width,int height,double u,double v,bool smoothing,bool wrapTaps=false) {
 if(!(u>=0&&v>=0&&u<width&&v<height))return Color{0,0,0,0};
 if(smoothing){
  const double fx=u-.5,fy=v-.5;const int ix=int(std::floor(fx)),iy=int(std::floor(fy));
  const auto tap=[wrapTaps](int i,int extent){
   if(!wrapTaps)return std::clamp(i,0,extent-1);
   if(i<0)return extent-1;
   return i==extent?0:i;
  };
  const size_t columns[]{size_t(tap(ix,width))*4,size_t(tap(ix+1,width))*4};
  const size_t rows[]{size_t(tap(iy,height))*width*4,size_t(tap(iy+1,height))*width*4};
  const auto rgba=[data](size_t at){
   uint32_t value;
   std::memcpy(&value,data+at,sizeof(value));
   return value;
  };
  const size_t first=rows[0]+columns[0];
  const uint32_t color=rgba(first);
  // Uniform taps round back to their original bytes after unpremultiplication.
  if(color==rgba(rows[0]+columns[1])&&color==rgba(rows[1]+columns[0])&&color==rgba(rows[1]+columns[1])){
   if(!data[first+3])return Color{0,0,0,0};
   return Color{data[first],data[first+1],data[first+2],data[first+3]};
  }
  const double tx=fx-ix,ty=fy-iy;double channels[3]{},alpha=0;
  for(int j=0;j<2;j++)for(int k=0;k<2;k++){
   const size_t at=rows[j]+columns[k];
   const double weight=(k?tx:1-tx)*(j?ty:1-ty),a=data[at+3]/255.0;
   alpha+=a*weight;for(int c=0;c<3;c++)channels[c]+=data[at+c]*a*weight;
  }
  return Color{byte(alpha>0?channels[0]/alpha:0),byte(alpha>0?channels[1]/alpha:0),byte(alpha>0?channels[2]/alpha:0),byte(alpha*255)};
 }
 const auto at=(size_t(v)*width+size_t(u))*4;
 return Color{data[at],data[at+1],data[at+2],data[at+3]};
}
inline std::array<double,4> sample_straight_rgba(const uint8_t* data,int w,int h,double u,double v,bool repeatX,bool repeatY) {
 // Coordinates are normalized pixel centers; repeat applies before integer casts.
 u=repeatX?u-std::floor(u):std::clamp(u,0.0,1.0);
 v=repeatY?v-std::floor(v):std::clamp(v,0.0,1.0);
 const double fx=u*w-.5,fy=v*h-.5;const int ix=int(std::floor(fx)),iy=int(std::floor(fy));
 const double tx=fx-ix,ty=fy-iy;
 std::array<double,4> result{};
 for(int j=0;j<2;j++){for(int i=0;i<2;i++){
  const int px=repeatX?((ix+i)%w+w)%w:std::clamp(ix+i,0,w-1),py=repeatY?((iy+j)%h+h)%h:std::clamp(iy+j,0,h-1);
  const double weight=(i?tx:1-tx)*(j?ty:1-ty);const size_t at=(size_t(py)*w+px)*4;
  for(int k=0;k<4;k++)result[k]+=data[at+k]/255.0*weight;
 }}
 return result;
}
inline std::array<double,4> sample_straight_rgba(const uint8_t* data,int w,int h,double u,double v,bool repeat=false) {
 return sample_straight_rgba(data,w,h,u,v,repeat,repeat);
}
class Canvas;
struct Paint {
	enum class Kind { Solid, Linear, Radial, ViewportEllipse, CssEllipse, CssBottomGradient,
		CssTiledRadial, CssInsetEllipse, CssOuterShadow, Pattern, Conic };
	struct PatternTile {
		const uint8_t* pixels=nullptr;
		const Canvas* backing=nullptr;
		int width=0,height=0;
		std::array<bool,2> repeat{};
		bool smoothing=false;
	};
	static constexpr size_t cssRadialStopLimit = 8;
	static constexpr size_t cssOuterShadowLimit = 4;
	static constexpr size_t gradientStopLimit = 32;
	static constexpr double fullTurn = 6.2831853071795864769;
	Kind kind = Kind::Solid;
	Color color {};
	Color endColor {};
	std::array<double, 6> coordinates {};
	std::array<double, 6> cssEffect {};
	std::vector<Stop> stops;
	std::vector<std::array<double, 4>> cssShadowEllipses;
	PatternTile tile;
	std::optional<std::array<double, 6>> conicDeviceToUser;
	bool conicPremultiplied = false;
	Paint() = default;
	Paint(Color c) : color(c) {}
	static Paint linear(double x0, double y0, double x1, double y1) {
		Paint p; p.kind = Kind::Linear; p.coordinates = {x0,y0,x1,y1,0,0}; return p;
	}
	static Paint radial(double x0, double y0, double r0, double x1, double y1, double r1) {
		Paint p; p.kind = Kind::Radial; p.coordinates = {x0,y0,r0,x1,y1,r1}; return p;
	}
	static Paint conic(double startAngle, double x, double y) {
		Paint p;
		p.kind = Kind::Conic;
		p.coordinates = {x,y,std::isfinite(startAngle) ? std::remainder(startAngle,fullTurn) : startAngle,0,0,0};
		return p;
	}
	// For a centered CSS farthest-corner ellipse the two radii are the
	// corresponding viewport half-extents multiplied by sqrt(2).
	static Paint viewportEllipse(int width,int height,Color rgb,double start,double end,double alphaStart,double alphaEnd) {
		Paint p(rgb);
		p.kind=Kind::ViewportEllipse;
		p.coordinates={double(width),double(height),start,end,alphaStart,alphaEnd};
		return p;
	}
	static Paint cssEllipse(double x,double y,double rx,double ry,double stroke,Color fill) {
		Paint p(fill);
		p.kind=Kind::CssEllipse;
		p.coordinates={x,y,rx,ry,stroke,0};
		return p;
	}
	static Paint cssBottomGradient(int width,int height,Color from,Color to) {
		Paint p(from);
		p.kind=Kind::CssBottomGradient;
		p.endColor=to;
		p.coordinates={double(width),double(height),0,0,0,0};
		return p;
	}
	bool addColorStop(double offset, Color c) {
		if (!number(offset) || offset < 0 || offset > 1 || stops.size() >= gradientStopLimit) return false;
		stops.push_back({offset,c});
		std::stable_sort(stops.begin(), stops.end(), [](const Stop& a, const Stop& b) { return a.offset < b.offset; });
		return true;
	}
	static bool patternCoordinate(double& value,bool repeat) {
		if (!std::isfinite(value)) return false;
		if (!repeat) return value>=0 && value<1;
		if (value<0 || value>=1) value-=std::floor(value);
		if (value>=1) value=0; // Rounding at the wrapped edge.
		return true;
	}
	Color sample(double x, double y) const {
		if (kind == Kind::Solid) return color;
		if (kind == Kind::Pattern) {
			if (!tile.pixels) return {0,0,0,0};
			const auto& [a,b,c,d,tx,ty]=coordinates;
			std::array<double,2> uv{a*x+c*y+tx,b*x+d*y+ty};
			if (!patternCoordinate(uv[0],tile.repeat[0]) || !patternCoordinate(uv[1],tile.repeat[1]))
				return {0,0,0,0};
			return sampleImagePixel(tile.pixels,tile.width,tile.height,uv[0]*tile.width,uv[1]*tile.height,tile.smoothing,true);
		}
		if (kind == Kind::ViewportEllipse) {
			const auto [w,h,start,end,alphaStart,alphaEnd]=coordinates;
			const double distance=std::hypot(x/w-.5,y/h-.5)*1.4142135623730950488;
			const double ramp=std::clamp((distance-start)/(end-start),0.,1.);
			return {color.r,color.g,color.b,byte(255*(alphaStart+(alphaEnd-alphaStart)*ramp))};
		}
		if (kind == Kind::CssBottomGradient) {
			const double w=coordinates[0],h=coordinates[1];
			if (!(w>0 && h>0)) return {0,0,0,0};
			const double dx=2*x/w-1,dy=y/h-1;
			const double t=std::min(std::sqrt((dx*dx+dy*dy)*.5),1.);
			const auto mix=[t](int from,int to){return byte(from+(to-from)*t);};
			return {mix(color.r,endColor.r),mix(color.g,endColor.g),mix(color.b,endColor.b),255};
		}
		if (kind == Kind::CssOuterShadow) return sampleCssOuterShadow(x,y);
		if (kind == Kind::CssEllipse || kind == Kind::CssTiledRadial || kind == Kind::CssInsetEllipse) {
			const double rx=coordinates[2],ry=coordinates[3],stroke=coordinates[4];
			if (!(rx>0 && ry>0 && stroke>=0)) return {0,0,0,0};
			const double innerX=rx-stroke,innerY=ry-stroke;
			const bool ring=stroke>0 && innerX>0 && innerY>0;
			const double hx=cssEffect[0],hy=cssEffect[1],hrx=cssEffect[2],hry=cssEffect[3];
			int inside=0, shaded=0;
			for (double offsetY:{-.25,.25}) for (double offsetX:{-.25,.25}) {
				const double dx=x-coordinates[0]+offsetX,dy=y-coordinates[1]+offsetY;
				if (ellipseDistance(dx,dy,rx,ry)>1 || (ring && ellipseDistance(dx,dy,innerX,innerY)<1)) continue;
				++inside;
				if (kind==Kind::CssInsetEllipse)
					shaded+=ellipseDistance(x-hx+offsetX,y-hy+offsetY,hrx,hry)>=1;
			}
			if (!inside) return {color.r,color.g,color.b,0};
			Color fill=color;
			if (kind==Kind::CssTiledRadial) {
				const auto [left,top,w,h,gradientRx,gradientRy]=cssEffect;
				const auto tile=[](double point,double origin,double size) {
					const double u=(point-origin)/size;
					return (u-std::floor(u)-.5)*size;
				};
				const double t=std::hypot(tile(x,left,w)/gradientRx,tile(y,top,h)/gradientRy);
				fill=sampleStops(std::min(t,1.),std::min(stops.size(),cssRadialStopLimit));
			} else if (shaded) {
				const double light=1-cssEffect[4]*shaded/inside;
				fill={byte(fill.r*light),byte(fill.g*light),byte(fill.b*light),fill.a};
			}
			fill.a=byte(fill.a*inside*.25);
			return fill;
		}
		for (double c : coordinates) if (!number(c)) return {0,0,0,0};
		const size_t n = std::min(stops.size(), gradientStopLimit);
		if (n == 0) return {0,0,0,0};
		double t = 0;
		if (kind == Kind::Linear) {
			const double dx = coordinates[2]-coordinates[0], dy = coordinates[3]-coordinates[1];
			const double d = dx*dx+dy*dy;
			if (d == 0) return {0,0,0,0};
			t = ((x-coordinates[0])*dx+(y-coordinates[1])*dy)/d;
		} else if (kind == Kind::Conic) {
			if (conicDeviceToUser) {
				const auto& [a,b,c,d,tx,ty]=*conicDeviceToUser;
				const double u=a*x+c*y+tx,v=b*x+d*y+ty;
				x=u;
				y=v;
			}
			const double dx=x-coordinates[0],dy=y-coordinates[1];
			if (!std::isfinite(dx) || !std::isfinite(dy)) return {0,0,0,0};
			if (dx==0 && dy==0) return sampleStops(0,n,!conicPremultiplied);
			const double turns=(std::atan2(dy,dx)-coordinates[2])/fullTurn;
			return sampleStops(turns-std::floor(turns),n,!conicPremultiplied);
		} else {
			const double dx=coordinates[3]-coordinates[0], dy=coordinates[4]-coordinates[1];
			const double dr=coordinates[5]-coordinates[2], px=x-coordinates[0], py=y-coordinates[1];
			if (coordinates[2] < 0 || coordinates[5] < 0) return {0,0,0,0};
			// Concentric circles have a single nonnegative interpolated radius.
			// Avoid cancellation in the quadratic discriminant at their center.
			if (dx==0 && dy==0) {
				if (dr==0) return {0,0,0,0};
				t=(std::hypot(px,py)-coordinates[2])/dr;
				if (!std::isfinite(t)) return {0,0,0,0};
				return sampleStops(std::clamp(t,0.,1.),n);
			}
			const double a=dx*dx+dy*dy-dr*dr, b=-2*(px*dx+py*dy+coordinates[2]*dr);
			const double c=px*px+py*py-coordinates[2]*coordinates[2];
			if (std::abs(a) < 1e-12) {
				if (std::abs(b) < 1e-12) return {0,0,0,0};
				t=-c/b;
			} else {
				const double disc=b*b-4*a*c;
				if (disc < 0) return {0,0,0,0};
				const double q=std::sqrt(disc), t0=(-b-q)/(2*a), t1=(-b+q)/(2*a);
				const bool valid0=coordinates[2]+t0*dr >= 0, valid1=coordinates[2]+t1*dr >= 0;
				if (!valid0 && !valid1) return {0,0,0,0};
				t = valid0 && valid1 ? std::max(t0,t1) : valid0 ? t0 : t1;
			}
		}
		if (!std::isfinite(t)) return {0,0,0,0};
		return sampleStops(std::clamp(t,0.0,1.0),n);
	}
private:
	static double ellipseDistance(double x,double y,double rx,double ry) {
		const double u=x/rx,v=y/ry;
		return u*u+v*v;
	}
	Color sampleCssOuterShadow(double x,double y) const {
		const double cos=cssEffect[0],sin=cssEffect[1],rx=coordinates[2],ry=coordinates[3];
		int inside=0;
		for (double offsetY:{-.25,.25}) for (double offsetX:{-.25,.25}) {
			const double dx=x-coordinates[0]+offsetX,dy=y-coordinates[1]+offsetY;
			const double localX=cos*dx+sin*dy,localY=cos*dy-sin*dx;
			if (ellipseDistance(localX,localY,rx,ry)<=1) continue;
			// Opaque shadows of the same color form one mask before edge coverage.
			for (const auto& [sx,sy,srx,sry]:cssShadowEllipses) {
				if (ellipseDistance(localX-sx,localY-sy,srx,sry)>1) continue;
				++inside;
				break;
			}
		}
		return {color.r,color.g,color.b,byte(color.a*inside*.25)};
	}
	Color sampleStops(double t,size_t n,bool straight=false) const {
		if (!n) return {0,0,0,0};
		if (t < stops[0].offset) return stops[0].color;
		for (size_t i=1;i<n;++i) {
			if (t < stops[i].offset) {
				const Stop& l=stops[i-1]; const Stop& r=stops[i];
				const double f=(t-l.offset)/(r.offset-l.offset);
				const double alpha=l.color.a*(1-f)+r.color.a*f;
				if (straight) {
					const auto mix=[f](uint8_t u,uint8_t v) { return byte(u+(v-u)*f); };
					return {mix(l.color.r,r.color.r),mix(l.color.g,r.color.g),mix(l.color.b,r.color.b),byte(alpha)};
				}
				if (alpha <= 0) return {0,0,0,0};
				auto mix=[&](uint8_t u,uint8_t v) { return byte((u*l.color.a*(1-f)+v*r.color.a*f)/alpha); };
				return {mix(l.color.r,r.color.r),mix(l.color.g,r.color.g),mix(l.color.b,r.color.b),byte(alpha)};
			}
		}
		return stops[n-1].color;
	}
};
// Clip spans are sorted by row and x. Bits correspond to the same 2x2
// subpixel samples used by the path scanner.
struct ClipSpan { int y, left, right, coverage; };
struct ClipBudget {
	static constexpr size_t limit = 8u << 20;
	size_t bytes = 0;
};
struct ClipRegion {
	std::vector<ClipSpan> spans;
	// Pixel bounds of a fully covered rectangle. An empty rectangle masks every pixel.
	std::optional<std::array<int,4>> rectangle;
	std::shared_ptr<ClipBudget> budget;
	size_t bytes = 0;
	~ClipRegion() { if (budget) budget->bytes -= bytes; }
	ClipRegion() = default;
	ClipRegion(const ClipRegion&) = delete;
	ClipRegion& operator=(const ClipRegion&) = delete;
	int maskAt(int x,int y) const {
		const auto at=std::lower_bound(spans.begin(),spans.end(),std::array<int,2>{y,x},
			[](const ClipSpan& span,const auto& point) {
				return span.y<point[0]||(span.y==point[0]&&span.right<=point[1]);
			});
		return at!=spans.end()&&at->y==y&&at->left<=x ? at->coverage : 0;
	}
};
inline int sampleCount(int mask) {
	return (mask&1)+((mask>>1)&1)+((mask>>2)&1)+((mask>>3)&1);
}
struct ShadowStyle {
	double x=0,y=0,blur=0;
	std::array<double,4> rgba{};
	double sigma() const { return std::min(128.,blur*.5); }
	int radius() const {
		return liveshell_canvas_blur::radius(sigma())+int(std::ceil(std::max(std::abs(x),std::abs(y))));
	}
	std::size_t work() const {
		const double s=sigma();
		return 5+(s==0?0:s<2?2*(2*liveshell_canvas_blur::radius(s)+1):6);
	}
	bool visible() const {
		const auto limit=liveshell_canvas_color_filter::Filter::max_shadow_offset;
		return rgba[3]>0&&(x!=0||y!=0||blur>0)&&std::abs(x)<=limit&&std::abs(y)<=limit;
	}
};
struct State {
	std::array<double,6> transform {1,0,0,1,0,0};
	double globalAlpha = 1.0;
	Blend blend = Blend::SourceOver;
	std::shared_ptr<const ClipRegion> clip;
	std::shared_ptr<const liveshell_canvas_color_filter::Filter> colorFilter;
	ShadowStyle shadow;
};
namespace detail {
inline constexpr uint8_t font[128][8] = {
    { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00},   // U+0000 (nul)
    { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00},   // U+0001
    { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00},   // U+0002
    { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00},   // U+0003
    { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00},   // U+0004
    { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00},   // U+0005
    { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00},   // U+0006
    { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00},   // U+0007
    { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00},   // U+0008
    { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00},   // U+0009
    { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00},   // U+000A
    { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00},   // U+000B
    { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00},   // U+000C
    { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00},   // U+000D
    { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00},   // U+000E
    { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00},   // U+000F
    { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00},   // U+0010
    { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00},   // U+0011
    { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00},   // U+0012
    { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00},   // U+0013
    { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00},   // U+0014
    { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00},   // U+0015
    { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00},   // U+0016
    { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00},   // U+0017
    { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00},   // U+0018
    { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00},   // U+0019
    { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00},   // U+001A
    { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00},   // U+001B
    { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00},   // U+001C
    { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00},   // U+001D
    { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00},   // U+001E
    { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00},   // U+001F
    { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00},   // U+0020 (space)
    { 0x18, 0x3C, 0x3C, 0x18, 0x18, 0x00, 0x18, 0x00},   // U+0021 (!)
    { 0x36, 0x36, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00},   // U+0022 (")
    { 0x36, 0x36, 0x7F, 0x36, 0x7F, 0x36, 0x36, 0x00},   // U+0023 (#)
    { 0x0C, 0x3E, 0x03, 0x1E, 0x30, 0x1F, 0x0C, 0x00},   // U+0024 ($)
    { 0x00, 0x63, 0x33, 0x18, 0x0C, 0x66, 0x63, 0x00},   // U+0025 (%)
    { 0x1C, 0x36, 0x1C, 0x6E, 0x3B, 0x33, 0x6E, 0x00},   // U+0026 (&)
    { 0x06, 0x06, 0x03, 0x00, 0x00, 0x00, 0x00, 0x00},   // U+0027 (')
    { 0x18, 0x0C, 0x06, 0x06, 0x06, 0x0C, 0x18, 0x00},   // U+0028 (()
    { 0x06, 0x0C, 0x18, 0x18, 0x18, 0x0C, 0x06, 0x00},   // U+0029 ())
    { 0x00, 0x66, 0x3C, 0xFF, 0x3C, 0x66, 0x00, 0x00},   // U+002A (*)
    { 0x00, 0x0C, 0x0C, 0x3F, 0x0C, 0x0C, 0x00, 0x00},   // U+002B (+)
    { 0x00, 0x00, 0x00, 0x00, 0x00, 0x0C, 0x0C, 0x06},   // U+002C (,)
    { 0x00, 0x00, 0x00, 0x3F, 0x00, 0x00, 0x00, 0x00},   // U+002D (-)
    { 0x00, 0x00, 0x00, 0x00, 0x00, 0x0C, 0x0C, 0x00},   // U+002E (.)
    { 0x60, 0x30, 0x18, 0x0C, 0x06, 0x03, 0x01, 0x00},   // U+002F (/)
    { 0x3E, 0x63, 0x73, 0x7B, 0x6F, 0x67, 0x3E, 0x00},   // U+0030 (0)
    { 0x0C, 0x0E, 0x0C, 0x0C, 0x0C, 0x0C, 0x3F, 0x00},   // U+0031 (1)
    { 0x1E, 0x33, 0x30, 0x1C, 0x06, 0x33, 0x3F, 0x00},   // U+0032 (2)
    { 0x1E, 0x33, 0x30, 0x1C, 0x30, 0x33, 0x1E, 0x00},   // U+0033 (3)
    { 0x38, 0x3C, 0x36, 0x33, 0x7F, 0x30, 0x78, 0x00},   // U+0034 (4)
    { 0x3F, 0x03, 0x1F, 0x30, 0x30, 0x33, 0x1E, 0x00},   // U+0035 (5)
    { 0x1C, 0x06, 0x03, 0x1F, 0x33, 0x33, 0x1E, 0x00},   // U+0036 (6)
    { 0x3F, 0x33, 0x30, 0x18, 0x0C, 0x0C, 0x0C, 0x00},   // U+0037 (7)
    { 0x1E, 0x33, 0x33, 0x1E, 0x33, 0x33, 0x1E, 0x00},   // U+0038 (8)
    { 0x1E, 0x33, 0x33, 0x3E, 0x30, 0x18, 0x0E, 0x00},   // U+0039 (9)
    { 0x00, 0x0C, 0x0C, 0x00, 0x00, 0x0C, 0x0C, 0x00},   // U+003A (:)
    { 0x00, 0x0C, 0x0C, 0x00, 0x00, 0x0C, 0x0C, 0x06},   // U+003B (;)
    { 0x18, 0x0C, 0x06, 0x03, 0x06, 0x0C, 0x18, 0x00},   // U+003C (<)
    { 0x00, 0x00, 0x3F, 0x00, 0x00, 0x3F, 0x00, 0x00},   // U+003D (=)
    { 0x06, 0x0C, 0x18, 0x30, 0x18, 0x0C, 0x06, 0x00},   // U+003E (>)
    { 0x1E, 0x33, 0x30, 0x18, 0x0C, 0x00, 0x0C, 0x00},   // U+003F (?)
    { 0x3E, 0x63, 0x7B, 0x7B, 0x7B, 0x03, 0x1E, 0x00},   // U+0040 (@)
    { 0x0C, 0x1E, 0x33, 0x33, 0x3F, 0x33, 0x33, 0x00},   // U+0041 (A)
    { 0x3F, 0x66, 0x66, 0x3E, 0x66, 0x66, 0x3F, 0x00},   // U+0042 (B)
    { 0x3C, 0x66, 0x03, 0x03, 0x03, 0x66, 0x3C, 0x00},   // U+0043 (C)
    { 0x1F, 0x36, 0x66, 0x66, 0x66, 0x36, 0x1F, 0x00},   // U+0044 (D)
    { 0x7F, 0x46, 0x16, 0x1E, 0x16, 0x46, 0x7F, 0x00},   // U+0045 (E)
    { 0x7F, 0x46, 0x16, 0x1E, 0x16, 0x06, 0x0F, 0x00},   // U+0046 (F)
    { 0x3C, 0x66, 0x03, 0x03, 0x73, 0x66, 0x7C, 0x00},   // U+0047 (G)
    { 0x33, 0x33, 0x33, 0x3F, 0x33, 0x33, 0x33, 0x00},   // U+0048 (H)
    { 0x1E, 0x0C, 0x0C, 0x0C, 0x0C, 0x0C, 0x1E, 0x00},   // U+0049 (I)
    { 0x78, 0x30, 0x30, 0x30, 0x33, 0x33, 0x1E, 0x00},   // U+004A (J)
    { 0x67, 0x66, 0x36, 0x1E, 0x36, 0x66, 0x67, 0x00},   // U+004B (K)
    { 0x0F, 0x06, 0x06, 0x06, 0x46, 0x66, 0x7F, 0x00},   // U+004C (L)
    { 0x63, 0x77, 0x7F, 0x7F, 0x6B, 0x63, 0x63, 0x00},   // U+004D (M)
    { 0x63, 0x67, 0x6F, 0x7B, 0x73, 0x63, 0x63, 0x00},   // U+004E (N)
    { 0x1C, 0x36, 0x63, 0x63, 0x63, 0x36, 0x1C, 0x00},   // U+004F (O)
    { 0x3F, 0x66, 0x66, 0x3E, 0x06, 0x06, 0x0F, 0x00},   // U+0050 (P)
    { 0x1E, 0x33, 0x33, 0x33, 0x3B, 0x1E, 0x38, 0x00},   // U+0051 (Q)
    { 0x3F, 0x66, 0x66, 0x3E, 0x36, 0x66, 0x67, 0x00},   // U+0052 (R)
    { 0x1E, 0x33, 0x07, 0x0E, 0x38, 0x33, 0x1E, 0x00},   // U+0053 (S)
    { 0x3F, 0x2D, 0x0C, 0x0C, 0x0C, 0x0C, 0x1E, 0x00},   // U+0054 (T)
    { 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x3F, 0x00},   // U+0055 (U)
    { 0x33, 0x33, 0x33, 0x33, 0x33, 0x1E, 0x0C, 0x00},   // U+0056 (V)
    { 0x63, 0x63, 0x63, 0x6B, 0x7F, 0x77, 0x63, 0x00},   // U+0057 (W)
    { 0x63, 0x63, 0x36, 0x1C, 0x1C, 0x36, 0x63, 0x00},   // U+0058 (X)
    { 0x33, 0x33, 0x33, 0x1E, 0x0C, 0x0C, 0x1E, 0x00},   // U+0059 (Y)
    { 0x7F, 0x63, 0x31, 0x18, 0x4C, 0x66, 0x7F, 0x00},   // U+005A (Z)
    { 0x1E, 0x06, 0x06, 0x06, 0x06, 0x06, 0x1E, 0x00},   // U+005B ([)
    { 0x03, 0x06, 0x0C, 0x18, 0x30, 0x60, 0x40, 0x00},   // U+005C (\)
    { 0x1E, 0x18, 0x18, 0x18, 0x18, 0x18, 0x1E, 0x00},   // U+005D (])
    { 0x08, 0x1C, 0x36, 0x63, 0x00, 0x00, 0x00, 0x00},   // U+005E (^)
    { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xFF},   // U+005F (_)
    { 0x0C, 0x0C, 0x18, 0x00, 0x00, 0x00, 0x00, 0x00},   // U+0060 (`)
    { 0x00, 0x00, 0x1E, 0x30, 0x3E, 0x33, 0x6E, 0x00},   // U+0061 (a)
    { 0x07, 0x06, 0x06, 0x3E, 0x66, 0x66, 0x3B, 0x00},   // U+0062 (b)
    { 0x00, 0x00, 0x1E, 0x33, 0x03, 0x33, 0x1E, 0x00},   // U+0063 (c)
    { 0x38, 0x30, 0x30, 0x3e, 0x33, 0x33, 0x6E, 0x00},   // U+0064 (d)
    { 0x00, 0x00, 0x1E, 0x33, 0x3f, 0x03, 0x1E, 0x00},   // U+0065 (e)
    { 0x1C, 0x36, 0x06, 0x0f, 0x06, 0x06, 0x0F, 0x00},   // U+0066 (f)
    { 0x00, 0x00, 0x6E, 0x33, 0x33, 0x3E, 0x30, 0x1F},   // U+0067 (g)
    { 0x07, 0x06, 0x36, 0x6E, 0x66, 0x66, 0x67, 0x00},   // U+0068 (h)
    { 0x0C, 0x00, 0x0E, 0x0C, 0x0C, 0x0C, 0x1E, 0x00},   // U+0069 (i)
    { 0x30, 0x00, 0x30, 0x30, 0x30, 0x33, 0x33, 0x1E},   // U+006A (j)
    { 0x07, 0x06, 0x66, 0x36, 0x1E, 0x36, 0x67, 0x00},   // U+006B (k)
    { 0x0E, 0x0C, 0x0C, 0x0C, 0x0C, 0x0C, 0x1E, 0x00},   // U+006C (l)
    { 0x00, 0x00, 0x33, 0x7F, 0x7F, 0x6B, 0x63, 0x00},   // U+006D (m)
    { 0x00, 0x00, 0x1F, 0x33, 0x33, 0x33, 0x33, 0x00},   // U+006E (n)
    { 0x00, 0x00, 0x1E, 0x33, 0x33, 0x33, 0x1E, 0x00},   // U+006F (o)
    { 0x00, 0x00, 0x3B, 0x66, 0x66, 0x3E, 0x06, 0x0F},   // U+0070 (p)
    { 0x00, 0x00, 0x6E, 0x33, 0x33, 0x3E, 0x30, 0x78},   // U+0071 (q)
    { 0x00, 0x00, 0x3B, 0x6E, 0x66, 0x06, 0x0F, 0x00},   // U+0072 (r)
    { 0x00, 0x00, 0x3E, 0x03, 0x1E, 0x30, 0x1F, 0x00},   // U+0073 (s)
    { 0x08, 0x0C, 0x3E, 0x0C, 0x0C, 0x2C, 0x18, 0x00},   // U+0074 (t)
    { 0x00, 0x00, 0x33, 0x33, 0x33, 0x33, 0x6E, 0x00},   // U+0075 (u)
    { 0x00, 0x00, 0x33, 0x33, 0x33, 0x1E, 0x0C, 0x00},   // U+0076 (v)
    { 0x00, 0x00, 0x63, 0x6B, 0x7F, 0x7F, 0x36, 0x00},   // U+0077 (w)
    { 0x00, 0x00, 0x63, 0x36, 0x1C, 0x36, 0x63, 0x00},   // U+0078 (x)
    { 0x00, 0x00, 0x33, 0x33, 0x33, 0x3E, 0x30, 0x1F},   // U+0079 (y)
    { 0x00, 0x00, 0x3F, 0x19, 0x0C, 0x26, 0x3F, 0x00},   // U+007A (z)
    { 0x38, 0x0C, 0x0C, 0x07, 0x0C, 0x0C, 0x38, 0x00},   // U+007B ({)
    { 0x18, 0x18, 0x18, 0x00, 0x18, 0x18, 0x18, 0x00},   // U+007C (|)
    { 0x07, 0x0C, 0x0C, 0x38, 0x0C, 0x0C, 0x07, 0x00},   // U+007D (})
    { 0x6E, 0x3B, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00},   // U+007E (~)
    { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00}    // U+007F
};
}
class Canvas {
	std::vector<State> stack;
	static std::array<double,3> cssColor(std::array<double,3> source,const std::array<double,3>& backdrop) {
		const auto luminosity=[](const auto& rgb){return .3*rgb[0]+.59*rgb[1]+.11*rgb[2];};
		const double lum=luminosity(backdrop),offset=lum-luminosity(source);
		for(double& channel:source)channel+=offset;
		const auto [low,high]=std::minmax_element(source.begin(),source.end());
		const double minimum=*low,maximum=*high;
		if(minimum<0)for(double& channel:source)channel=lum+(channel-lum)*lum/(lum-minimum);
		if(maximum>1)for(double& channel:source)channel=lum+(channel-lum)*(1-lum)/(maximum-lum);
		return source;
	}
	void composite(size_t i, Color c,double globalAlpha) {
		double sa=c.a/255.0*std::clamp(globalAlpha,0.0,1.0), da=pixels[i+3]/255.0;
		if (state.blend==Blend::SourceOver) {
			if (sa==0) {
				if (da==0) std::memset(pixels.data()+i,0,4);
				return;
			}
			if (sa==1||da==0) {
				const uint8_t source[]{c.r,c.g,c.b,byte(sa*255)};
				std::memcpy(pixels.data()+i,source,4);
				return;
			}
		}
		if (state.blend==Blend::CssColor && sa>0 && da>0) {
			const std::array<double,3> source{c.r/255.0,c.g/255.0,c.b/255.0};
			const std::array<double,3> backdrop{pixels[i]/255.0,pixels[i+1]/255.0,pixels[i+2]/255.0};
			const auto mixed=cssColor(source,backdrop);
			const double alpha=sa+da*(1-sa);
			for(size_t k=0;k<3;++k){
				const double premul=sa*(1-da)*source[k]+da*(1-sa)*backdrop[k]+sa*da*mixed[k];
				pixels[i+k]=byte(255*premul/alpha);
			}
			pixels[i+3]=byte(alpha*255);
			return;
		}
		if (state.blend==Blend::Multiply || state.blend==Blend::Screen) {
			// Blend overlapping straight colours, then composite in premultiplied space.
			// Transparent source/backdrop contributes only its non-overlapping colour.
			const double alpha=sa+da*(1-sa);
			const uint8_t rgb[3]={c.r,c.g,c.b};
			for (int k=0;k<3;++k) {
				const double source=rgb[k]/255.0,backdrop=pixels[i+k]/255.0;
				const double blend=state.blend==Blend::Multiply ? source*backdrop : source+backdrop-source*backdrop;
				const double premul=sa*(1-da)*source+da*(1-sa)*backdrop+sa*da*blend;
				pixels[i+k]=alpha>0 ? byte(255*premul/alpha) : 0;
			}
			pixels[i+3]=byte(alpha*255);
			return;
		}
		double fs=1, fd=1-sa;
		switch(state.blend) {
		case Blend::Copy: fd=0; break;
		case Blend::Lighter: fd=1; break;
		case Blend::DestinationIn: fs=0; fd=sa; break;
		case Blend::DestinationOut: fs=0; fd=1-sa; break;
		case Blend::SourceIn: fs=da; fd=0; break;
		case Blend::SourceAtop: fs=da; break;
		default: break;
		}
		const double alpha=std::min(1.0,sa*fs+da*fd);
		const uint8_t rgb[3]={c.r,c.g,c.b};
		for(int k=0;k<3;++k) pixels[i+k]=alpha>0 ? byte((rgb[k]*sa*fs+pixels[i+k]*da*fd)/alpha) : 0;
		pixels[i+3]=byte(alpha*255);
	}
	void applyClipCoverage(size_t at,const std::array<uint8_t,4>& before,int count) {
		// Interpolate the result of the complete draw and the original
		// destination in premultiplied space. Copy and clear need this too.
		const unsigned under=unsigned(before[3])*(4-count),drawn=unsigned(pixels[at+3])*count;
		const unsigned alpha=under+drawn;
		for(unsigned k=0;k<3;++k)
			pixels[at+k]=alpha ? uint8_t((before[k]*under+pixels[at+k]*drawn+alpha/2)/alpha) : 0;
		pixels[at+3]=uint8_t((alpha+2)/4);
	}
public:
	void setSpatialWorkBudget(std::size_t* remaining) { spatialWork_=remaining; }
	double simpleBlur() const {
		return !contextShadow() && state.colorFilter ? state.colorFilter->singleBlur() : 0.;
	}
	int spatialRadius() const {
		if(spatialWork_&&!*spatialWork_)return 0;
		const int radius=state.colorFilter?state.colorFilter->spatialRadius():0;
		return radius+(contextShadow()?state.shadow.radius():0);
	}
	bool spatialFilter() const { return spatialRadius()>0; }
	std::array<int,4> spatialBounds(int left,int top,int right,int bottom) const {
		const int radius=spatialRadius();
		if(left>=right||top>=bottom||right+radius<=0||bottom+radius<=0||
		   left-radius>=width||top-radius>=height)return {};
		return {std::max(-radius,left-radius),std::max(-radius,top-radius),
		        std::min(width+radius,right+radius),std::min(height+radius,bottom+radius)};
	}
	bool spatialRegionFits(int left,int top,int right,int bottom) const {
		if(!spatialFilter())return false;
		const auto [x,y,x1,y1]=spatialBounds(left,top,right,bottom);
		const auto pixels=std::size_t(x1-x)*(y1-y);
		const auto buffers=contextShadow()?3:state.colorFilter->spatialScratchBuffers();
		return spatialScratchFits(pixels,buffers)&&
		    (!spatialWork_||!pixels||spatialPassWork()<=*spatialWork_/pixels);
	}
	static bool spatialScratchFits(std::size_t pixels,std::size_t buffers) {
		// Premultiplied float buffers share this transient scratch budget.
		constexpr std::size_t scratchPixels=(32u<<20)/sizeof(liveshell_canvas_blur::Pixel);
		return buffers&&pixels<=scratchPixels/buffers;
	}
	bool takeSpatialWork(int left,int top,int right,int bottom) {
		if(!spatialRegionFits(left,top,right,bottom))return false;
		const auto [x,y,x1,y1]=spatialBounds(left,top,right,bottom);
		if(spatialWork_)*spatialWork_-=std::size_t(x1-x)*(y1-y)*spatialPassWork();
		return true;
	}
	template<class Source> bool paintSpatial(int left,int top,int right,int bottom,Source sample) {
		if(!spatialRegionFits(left,top,right,bottom))return false;
		using liveshell_canvas_blur::Pixel;
		const auto [x,y,x1,y1]=spatialBounds(left,top,right,bottom);
		const int span=x1-x,rows=y1-y;
		const bool shadow=contextShadow();
		const auto inputAlpha=float(std::clamp(state.globalAlpha,0.,1.));
		const bool whole=state.blend==Blend::Copy||state.blend==Blend::SourceIn||state.blend==Blend::DestinationIn;
		if((!span||!rows)&&!whole)return true;
		if(state.clip&&state.clip->spans.empty())return true;
		try {
			std::vector<Pixel> filtered(std::size_t(span)*rows),scratch(filtered.size());
			for(int j=std::max(y,top);j<std::min(y1,bottom);++j)
				for(int i=std::max(x,left);i<std::min(x1,right);++i){
					const Color c=sample(i,j);
					const float alpha=c.a/255.f*inputAlpha;
					filtered[std::size_t(j-y)*span+i-x]={c.r*(alpha/255.f),c.g*(alpha/255.f),c.b*(alpha/255.f),alpha};
				}
			if(!filtered.empty()){
				if(!takeSpatialWork(left,top,right,bottom))return false;
				if(state.colorFilter)state.colorFilter->applySpatial(filtered,scratch,span,rows);
			}
			const int x0=whole?0:std::max(0,x),outX=whole?width:std::min(width,x1);
			const int y0=whole?0:std::max(0,y),outY=whole?height:std::min(height,y1);
			const auto draw=[&](const std::vector<Pixel>& layer,int i,int j,int coverage){
				Color source{0,0,0,0};
				if(i>=x&&i<x1&&j>=y&&j<y1){
					const auto& p=layer[std::size_t(j-y)*span+i-x];
					const auto alpha=byte(p[3]*255.);
					if(alpha)source={byte(p[0]*255./p[3]),byte(p[1]*255./p[3]),byte(p[2]*255./p[3]),alpha};
				}
				if(!source.a&&!whole)return;
				const auto at=(std::size_t(j)*width+i)*4;
				std::array<uint8_t,4> previous;
				if(coverage!=4)std::memcpy(previous.data(),pixels.data()+at,4);
				composite(at,source,1);
				if(coverage!=4)applyClipCoverage(at,previous,coverage);
			};
			const auto compositeLayer=[&](const std::vector<Pixel>& layer){
				if(state.clip){
					const auto& spans=state.clip->spans;
					const auto first=std::lower_bound(spans.begin(),spans.end(),y0,
					    [](const ClipSpan& span,int row){return span.y<row;});
					for(auto it=first;it!=spans.end()&&it->y<outY;++it)
						for(int i=std::max(x0,it->left);i<std::min(outX,it->right);++i)
							draw(layer,i,it->y,sampleCount(it->coverage));
				}else{
					for(int j=y0;j<outY;++j)for(int i=x0;i<outX;++i)draw(layer,i,j,4);
				}
			};
			if(shadow){
				const auto& style=state.shadow;
				std::vector<Pixel> shadowPlane(filtered.size());
				liveshell_canvas_blur::shadowImage(filtered,shadowPlane,scratch,span,rows,
				    style.sigma(),style.x,style.y,style.rgba);
				compositeLayer(shadowPlane);
			}
			compositeLayer(filtered);
		}catch(const std::bad_alloc&){return false;}
		return true;
	}
private:
	std::size_t* spatialWork_ = nullptr;
	bool contextShadow() const {
		return state.blend!=Blend::Copy&&state.shadow.visible();
	}
	std::size_t spatialPassWork() const {
		return (state.colorFilter?state.colorFilter->spatialPassWork():0)+
		    (contextShadow()?state.shadow.work():0);
	}
	template<class Sample> bool raster(double x,double y,double w,double h,Sample sample,bool clear=false,size_t sampleCost=1,size_t maxWork=SIZE_MAX,bool allowSpatial=true) {
		if(!sampleCost)return false;
		if (!valid() || !number(x)||!number(y)||!number(w)||!number(h)||w==0||h==0) return true;
		if (w<0) { x+=w; w=-w; } if(h<0) { y+=h; h=-h; }
		const auto& m=state.transform;
		for(double q:m) if(!number(q)) return true;
		if (!std::isfinite(state.globalAlpha) && !clear) return true;
		const double det=m[0]*m[3]-m[1]*m[2];
		if(!std::isfinite(det)||std::abs(det)<1e-18) return true;
		const int spatial=clear||!allowSpatial?0:spatialRadius();
		double left=width+spatial,top=height+spatial,right=-spatial,bottom=-spatial;
		for(int k=0;k<4;++k) {
			const double ux=x+(k&1?w:0), uy=y+(k&2?h:0);
			const double dx=m[0]*ux+m[2]*uy+m[4],dy=m[1]*ux+m[3]*uy+m[5];
			left=std::min(left,dx);right=std::max(right,dx);top=std::min(top,dy);bottom=std::max(bottom,dy);
		}
		if(spatial){
			const auto low=[spatial](double v,int extent){return int(std::clamp(v,-double(spatial),double(extent+spatial)));};
			const int sl=low(std::floor(left),width),st=low(std::floor(top),height);
			const int sr=low(std::ceil(right),width),sb=low(std::ceil(bottom),height);
			if(spatialRegionFits(sl,st,sr,sb)&&
			   paintSpatial(sl,st,sr,sb,[&](int i,int j){
					const double dx=i+.5-m[4],dy=j+.5-m[5];
					const double ux=(m[3]*dx-m[2]*dy)/det,uy=(-m[1]*dx+m[0]*dy)/det;
					return ux>=x&&ux<x+w&&uy>=y&&uy<y+h?sample(ux,uy):Color{0,0,0,0};
				}))return true;
		}
		// These operators also composite transparent source outside its geometry.
		const bool whole=!clear&&(state.blend==Blend::Copy||state.blend==Blend::DestinationIn||state.blend==Blend::SourceIn);
		const int gx0=static_cast<int>(std::clamp(std::floor(left),0.0,double(width)));
		const int gx1=static_cast<int>(std::clamp(std::ceil(right),0.0,double(width)));
		const int gy0=static_cast<int>(std::clamp(std::floor(top),0.0,double(height)));
		const int gy1=static_cast<int>(std::clamp(std::ceil(bottom),0.0,double(height)));
		const int x0=whole?0:gx0,x1=whole?width:gx1,y0=whole?0:gy0,y1=whole?height:gy1;
		const auto drawPixel=[&](int i,int j,int coverage,bool clipped) {
			const double dx=i+0.5-m[4],dy=j+0.5-m[5];
			const double ux=(m[3]*dx-m[2]*dy)/det,uy=(-m[1]*dx+m[0]*dy)/det;
			const bool inside=ux>=x&&ux<x+w&&uy>=y&&uy<y+h;
			if(!inside&&!whole) return;
			const size_t at=(static_cast<size_t>(j)*width+i)*4;
			const Color source=!clear&&inside?filteredColor(sample(ux,uy)):Color{0,0,0,0};
			if(clipped&&!clear&&!whole&&source.a==0)return;
			std::array<uint8_t,4> previous;
			if(coverage!=4)std::memcpy(previous.data(),pixels.data()+at,4);
			if(clear) { for(int k=0;k<4;++k) pixels[at+k]=0; }
			else composite(at,source,state.globalAlpha);
			if(coverage!=4)applyClipCoverage(at,previous,coverage);
		};
		if(state.clip){
			const auto& spans=state.clip->spans;
			const auto first=std::lower_bound(spans.begin(),spans.end(),y0,
				[](const ClipSpan& span,int row){return span.y<row;});
			const auto end=std::lower_bound(first,spans.end(),y1,
				[](const ClipSpan& span,int row){return span.y<row;});
			size_t remaining=maxWork;
			for(auto at=first;at!=end;++at){
				const int left=std::max(x0,at->left),right=std::min(x1,at->right);
				if(left>=right)continue;
				const size_t count=size_t(right-left);
				const size_t geometry=at->y>=gy0&&at->y<gy1?
					size_t(std::max(0,std::min(right,gx1)-std::max(left,gx0))):0;
				if(count>remaining)return false;
				remaining-=count;
				if(geometry&&(sampleCost-1)>remaining/geometry)return false;
				remaining-=geometry*(sampleCost-1);
			}
			for(auto at=first;at!=end;++at){
				const int coverage=sampleCount(at->coverage);
				for(int i=std::max(x0,at->left),right=std::min(x1,at->right);i<right;++i)
					drawPixel(i,at->y,coverage,true);
			}
		}else{
			const size_t geometryCount=size_t(std::max(0,gx1-gx0))*size_t(std::max(0,gy1-gy0));
			const size_t iterationCount=whole?size_t(width)*size_t(height):geometryCount;
			if(iterationCount>maxWork||(geometryCount&&(sampleCost-1)>(maxWork-iterationCount)/geometryCount))
				return false;
			for(int j=y0;j<y1;++j)for(int i=x0;i<x1;++i)drawPixel(i,j,4,false);
		}
		return true;
	}
public:
	static constexpr int standardAxisLimit=2048, webAxisLimit=4096;
	static constexpr size_t standardByteLimit=16u<<20, webByteLimit=64u<<20;
	enum class Extent { Standard, Web };
	int width=0,height=0;
	std::vector<uint8_t> pixels;
	State state;
	explicit Canvas(int w=320,int h=180) { resize(w,h); }
	static bool supportedExtent(int w,int h,Extent extent) {
		const int maxAxis=extent==Extent::Web?webAxisLimit:standardAxisLimit;
		return w>=0&&h>=0&&w<=maxAxis&&h<=maxAxis;
	}
	bool valid() const {
		return width>0&&height>0&&supportedExtent(width,height,Extent::Web)&&
		       pixels.size()==size_t(width)*height*4;
	}
	bool resize(int w,int h,Extent extent=Extent::Standard) {
		if(!supportedExtent(w,h,extent)) return false;
		const size_t bytes=static_cast<size_t>(w)*h*4;
		// Return discarded storage so the host's live pixel budget stays accurate.
		if(bytes<pixels.capacity()) std::vector<uint8_t>(bytes,0).swap(pixels);
		else pixels.assign(bytes,0);
		width=w;height=h;state=State{};stack.clear();return true;
	}
	bool save() { if(stack.size()>=64)return false;stack.push_back(state);return true; }
	bool restore() { if(stack.empty())return false;state=stack.back();stack.pop_back();return true; }
	void setTransform(double a,double b,double c,double d,double e,double f) {
		std::array<double,6> n={a,b,c,d,e,f};for(double v:n)if(!number(v))return;state.transform=n;
	}
	void transform(double a,double b,double c,double d,double e,double f) {
		if(!number(a)||!number(b)||!number(c)||!number(d)||!number(e)||!number(f))return;
		const auto& m=state.transform;
		setTransform(m[0]*a+m[2]*b,m[1]*a+m[3]*b,m[0]*c+m[2]*d,m[1]*c+m[3]*d,
		             m[0]*e+m[2]*f+m[4],m[1]*e+m[3]*f+m[5]);
	}
	void translate(double x,double y) { if(!number(x)||!number(y))return;const auto m=state.transform;setTransform(m[0],m[1],m[2],m[3],m[4]+m[0]*x+m[2]*y,m[5]+m[1]*x+m[3]*y); }
	void scale(double x,double y) { if(!number(x)||!number(y))return;const auto m=state.transform;setTransform(m[0]*x,m[1]*x,m[2]*y,m[3]*y,m[4],m[5]); }
	void rotate(double angle) { if(!number(angle))return;const auto m=state.transform;const double c=std::cos(angle),s=std::sin(angle);setTransform(m[0]*c+m[2]*s,m[1]*c+m[3]*s,m[2]*c-m[0]*s,m[3]*c-m[1]*s,m[4],m[5]); }
	// One coverage mask, one existing composite per destination pixel.
	template<class Coverage> bool fillCoverage(double x,double y,double w,double h,const Paint& paint,Coverage coverage,size_t sampleCost=1,size_t maxWork=SIZE_MAX,bool allowSpatial=true) {
		if(!sampleCost)return false;
		if(!valid()||!number(x)||!number(y)||!number(w)||!number(h))return true;
		if(w==0||h==0){
			for(double q:state.transform)if(!number(q))return true;
			if(!std::isfinite(state.globalAlpha))return true;
			const auto& m=state.transform;const double det=m[0]*m[3]-m[1]*m[2];
			if(!std::isfinite(det)||std::abs(det)<1e-18)return true;
			// Only this new API maps zero geometry to one transparent source
			// for whole-surface operators. No coverage or paint calls occur.
			if(state.blend!=Blend::Copy&&state.blend!=Blend::SourceIn&&state.blend!=Blend::DestinationIn)return true;
			return raster(x,y,1,1,[](double,double){return Color{0,0,0,0};},false,1,maxWork,allowSpatial);
		}
		return raster(x,y,w,h,[&](double u,double v){
			double alpha=coverage(u,v);alpha=std::isfinite(alpha)?std::clamp(alpha,0.0,1.0):0;
			if(alpha==0)return Color{0,0,0,0};
			Color color=paint.sample(u,v);color.a=byte(color.a*alpha);return color;
		},false,sampleCost,maxWork,allowSpatial);
	}
	void fillRect(double x,double y,double w,double h,const Paint& paint) {
		const Color solid=paint.kind==Paint::Kind::Solid?filteredColor(paint.color):Color{};
		const bool replaces=!spatialFilter()&&state.blend==Blend::SourceOver&&state.globalAlpha==1&&
		    paint.kind==Paint::Kind::Solid&&solid.a==255;
		if(replaces&&fullRectangle(x,y,w,h)){
			const uint8_t color[]={solid.r,solid.g,solid.b,solid.a};
			const size_t row=size_t(width)*4;
			for(size_t i=0;i<row;i+=4)std::memcpy(pixels.data()+i,color,4);
			for(int line=1;line<height;++line)std::memcpy(pixels.data()+line*row,pixels.data(),row);
			return;
		}
		raster(x,y,w,h,[&](double u,double v){return paint.sample(u,v);});
	}
	Color filteredColor(Color color) const {
		if (!state.colorFilter || !state.colorFilter->pointActive() || !color.a) return color;
		const auto [r,g,b,a]=state.colorFilter->apply({color.r,color.g,color.b,color.a});
		return {r,g,b,a};
	}
	bool fillPatternRect(double x,double y,double w,double h,const Paint& paint) {
		const std::size_t sampleCost=paint.tile.smoothing?4:1;
		return raster(x,y,w,h,[&](double u,double v){return paint.sample(u,v);},false,sampleCost,8u<<20);
	}
	void clearRect(double x,double y,double w,double h) {
		if(fullRectangle(x,y,w,h)){std::fill(pixels.begin(),pixels.end(),0);return;}
		raster(x,y,w,h,[](double,double){return Color{};},true);
	}
	void drawImage(const Canvas& src,double x,double y,double w,double h,double destX,double destY,double destW,double destH,bool smoothing=false) {
		if(!src.valid())return;
		const auto rect=normalizeImageRect(src.width,src.height,{x,y,w,h,destX,destY,destW,destH});
		if(!rect)return;
		const auto [sx,sy,sw,sh,dx,dy,dw,dh]=*rect;
		std::vector<uint8_t> snapshot;if(&src==this)snapshot=src.pixels;
		const auto& data=&src==this?snapshot:src.pixels;
		raster(dx,dy,dw,dh,[&](double x,double y){
			const double u=sx+(x-dx)*sw/dw,v=sy+(y-dy)*sh/dh;
			return sampleImagePixel(data.data(),src.width,src.height,u,v,smoothing);
		});
	}
	// Monospace font; y is an alphabetic-style baseline (bitmap top is y-fontSize).
	struct TextMetrics { double width=0,left=0,right=0,ascent=0,descent=0; };
	double measureText(const std::string& text,double fontSize=10) const {
		if(!number(fontSize)||fontSize<=0||fontSize>2048)return 0;
		return std::min(text.size(),size_t(16384))*fontSize;
	}
	TextMetrics textMetrics(const std::string& text,double fontSize=10) const {
		TextMetrics result;result.width=measureText(text,fontSize);if(result.width==0)return result;
		size_t left=0,right=0;int top=0,bottom=0;bool ink=false;
		for(size_t i=0;i<std::min(text.size(),size_t(16384));++i){
			const unsigned c=static_cast<unsigned char>(text[i]);if(c>=128)continue;
			for(int row=0;row<8;++row)for(int col=0;col<8;++col)if(detail::font[c][row]&(1u<<col)){
				const size_t x=i*8+size_t(col);
				if(!ink){left=x;right=x+1;top=row;bottom=row+1;ink=true;}
				else{left=std::min(left,x);right=std::max(right,x+1);top=std::min(top,row);bottom=std::max(bottom,row+1);}
			}
		}
		// Bounds describe the same untransformed bitmap cells as fillText, with
		// left/up positive relative to its default left/alphabetic anchor.
		if(ink){const double cell=fontSize/8;result.left=-double(left)*cell;result.right=double(right)*cell;result.ascent=fontSize-top*cell;result.descent=bottom*cell-fontSize;}
		return result;
	}
	bool fillText(const std::string& text,double x,double y,const Paint& paint,double fontSize=10,
	              double alignment=0,double maxWidth=INFINITY) {
		const double advance=measureText(text,fontSize),w=std::min(advance,maxWidth);
		if(!(w>0))return true;
		const double cellWidth=fontSize*(w/advance);
		x-=alignment*w;
		if(!(cellWidth>0)||!number(x)||!number(y))return true;
		const bool patterned=paint.kind==Paint::Kind::Pattern;
		return raster(x,y-fontSize,w,fontSize,[&](double u,double v){
			const double pos=(u-x)/cellWidth;const size_t ch=static_cast<size_t>(pos);
			if(ch>=text.size())return Color{0,0,0,0};
			const unsigned c=static_cast<unsigned char>(text[ch]);
			const int col=std::clamp(static_cast<int>((pos-ch)*8),0,7), row=std::clamp(static_cast<int>((v-y+fontSize)*8/fontSize),0,7);
			return c<128&&(detail::font[c][row]&(1u<<col))?paint.sample(u,v):Color{0,0,0,0};
		},false,patterned&&paint.tile.smoothing?4:1,patterned?8u<<20:SIZE_MAX);
	}
private:
	bool fullRectangle(double x,double y,double w,double h) const {
		return x==0&&y==0&&w==width&&h==height&&valid()&&!state.clip&&
		       state.transform==std::array<double,6>{1,0,0,1,0,0};
	}
};
} // namespace liveshell_canvas
