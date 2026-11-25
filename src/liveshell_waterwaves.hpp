// Independent 2D wave phase/displacement math. GPL-3.0.
#pragma once
#include "liveshell_homography2d.hpp"
#include <array>
#include <cmath>
#include <initializer_list>
#include <limits>

namespace liveshell_waterwaves {
constexpr long double turn=6.283185307179586476925286766559L;
struct Params {
 double speed=5,scale=200,exponent=1,strength=.1,direction=0;
 bool dualWaves=false;
 double speed2=3,scale2=66,offset2=0,exponent2=1,direction2=0;
 bool perspective=false;
 double perspectiveAmount=0;
 std::array<liveshell_homography2d::Point,4> points{{{0,0},{1,0},{1,1},{0,1}}};
 // Derived from authored values by prepare(), before any output mutation.
 std::array<double,2> directionVector{0,1},directionVector2{0,1};
 liveshell_homography2d::Matrix inverse;
};
inline bool prepare(Params& params) noexcept {
 for(double value:{params.speed,params.scale,params.exponent,params.strength,params.direction,
     params.speed2,params.scale2,params.offset2,params.exponent2,params.direction2,params.perspectiveAmount})
  if(!std::isfinite(value)||std::abs(value)>1e9)return false;
 if(params.exponent<0||params.exponent>16||params.exponent2<0||params.exponent2>16)return false;
 for(const auto& point:params.points)for(double value:point)
  if(!std::isfinite(value)||std::abs(value)>1e9)return false;
 liveshell_homography2d::Matrix inverse;
 if(params.perspective&&!liveshell_homography2d::inverseQuad(params.points,inverse))return false;
 const double angle=std::remainder(params.direction,static_cast<double>(turn));
 const double angle2=std::remainder(params.direction2,static_cast<double>(turn));
 params.inverse=inverse;
 params.directionVector={-std::sin(angle),std::cos(angle)};
 params.directionVector2={-std::sin(angle2),std::cos(angle2)};
 return true;
}
struct Frame { long double clock=0,clock2=0; };
inline Frame frame(const Params& params,double seconds) noexcept {
 return {static_cast<long double>(seconds)*params.speed,
         (static_cast<long double>(seconds)+params.offset2)*params.speed2};
}
inline double signedSine(long double phase,double exponent) noexcept {
 // Near-horizon ratios stay outside integer conversions. Undefined/infinite
 // horizon inputs have a deterministic zero phase.
 if(!std::isfinite(phase))phase=0;
 const double sine=std::sin(static_cast<double>(std::remainder(phase,turn)));
 if(exponent==1)return sine;
 return (sine>0?1:sine<0?-1:0)*std::pow(std::abs(sine),exponent);
}
inline std::array<double,2> displacement(const Params& params,const Frame& clock,
 double u,double v,double mask=1,double phaseRed=0) noexcept {
 if(mask==0||(params.strength==0&&params.perspectiveAmount==0))return {0,0};
 long double x=u,y=v;
 bool forward=true;
 if(params.perspective){
  const auto projected=liveshell_homography2d::transform(params.inverse,u,v);
  // At the exact projective horizon the source shader divides by zero; use
  // zero base phase. Negative homogeneous depth also suppresses base phase.
  forward=projected[2]>0;
  // Behind the plane, base phase is gated but phase-map displacement can
  // still use the projected coordinates for its scalar strength modulation.
  if(forward||(params.perspectiveAmount!=0&&projected[2]<0)){
   x=static_cast<long double>(projected[0])/projected[2];y=static_cast<long double>(projected[1])/projected[2];
  }
 }
 const auto& direction=params.directionVector;
 const auto along=x*direction[0]+y*direction[1];
 long double phase=forward?clock.clock+along*params.scale:0;
 double strengthSquared=params.strength*params.strength;
 if(params.perspectiveAmount!=0){
  const auto centered=(x-.5L)*direction[0]+(y-.5L)*direction[1];
  const auto modulation=std::abs(centered)*params.perspectiveAmount;
  if(!std::isfinite(modulation)||std::abs(modulation)>std::numeric_limits<double>::max()/2)return {0,0};
  if(forward)phase+=along*modulation;
  strengthSquared+=static_cast<double>(modulation);
 }
 // Phase-map input follows depth gating for both waves.
 phase+=static_cast<long double>(phaseRed)*turn;
 double wave=signedSine(phase,params.exponent);
 if(params.dualWaves){
  const auto& second=params.directionVector2;
  long double phase2=forward?clock.clock2+(x*second[0]+y*second[1])*params.scale2:0;
  phase2+=static_cast<long double>(phaseRed)*turn;
  wave*=signedSine(phase2,params.exponent2);
 }
 const double amplitude=params.perspectiveAmount==0 ? wave*params.strength*params.strength*mask :
  wave*strengthSquared*mask;
 // Dual mode multiplies waveforms and retains the FIRST perpendicular vector.
 return {direction[1]*amplitude,-direction[0]*amplitude};
}
} // namespace liveshell_waterwaves
