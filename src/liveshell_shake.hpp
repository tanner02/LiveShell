// Independent 2D shake phase/displacement math. GPL-3.0.
#pragma once
#include <array>
#include <cmath>
#include <initializer_list>

namespace liveshell_shake {
constexpr long double turn=6.283185307179586476925286766559L;
struct Params {
 double speed=1,strength=.1;
 std::array<double,2> friction{1,1},bounds{0,1};
 bool noise=false;
 int direction=0;
};
inline bool prepare(const Params& params) noexcept {
 for(double value:{params.speed,params.strength,params.friction[0],params.friction[1],
                   params.bounds[0],params.bounds[1]})
  if(!std::isfinite(value)||std::abs(value)>1e9)return false;
 for(double value:params.friction)if(value<0||value>16)return false;
 const double gap=std::abs(params.bounds[1]-params.bounds[0]);
 if(!(gap>0)||!std::isfinite(1/gap)||1/gap>1e18)return false;
 return params.direction>=0&&params.direction<=2;
}
struct Frame {
 long double phase=0;
 std::array<long double,4> noisePhases{};
};
inline long double reducedTime(double seconds,long double rate) noexcept {
 if(!std::isfinite(seconds)||rate==0)return 0;
 const long double product=static_cast<long double>(seconds)*rate;
 if(std::isfinite(product))return std::remainder(product,turn);
 // Also support implementations where long double has only double's range.
 return std::remainder(std::remainder(static_cast<long double>(seconds),
                                     turn/std::abs(rate))*rate,turn);
}
inline Frame frame(const Params& params,double seconds) noexcept {
 constexpr std::array<long double,4> frequencies{1,-.16161616L,.0083333L,-.00019841L};
 Frame result;
 result.phase=reducedTime(seconds,params.speed);
 for(unsigned i=0;i<frequencies.size();++i)
  result.noisePhases[i]=reducedTime(seconds,static_cast<long double>(params.speed)*frequencies[i]);
 return result;
}
inline double eased(const Params& params,long double phase) noexcept {
 const double mapped=std::sin(phase)*.498+.5;
 return std::cos(phase)>=0?std::pow(mapped,params.friction[1]):
                          1-std::pow(1-mapped,params.friction[0]);
}
inline double scalar(const Params& params,const Frame& clock,double phaseRed=0) noexcept {
 const long double phase=std::isfinite(phaseRed)?
  std::remainder(static_cast<long double>(phaseRed),1.L)*turn:0;
 double value=0;
 if(params.noise){
  for(long double temporal:clock.noisePhases)value+=.5*eased(params,temporal+phase);
 }else value=eased(params,clock.phase+phase);
 value=(value-params.bounds[0])/(params.bounds[1]-params.bounds[0]);
 value=value<0?0:value>1?1:value;
 return params.direction==0?value*2-1:params.direction==1?value:value-1;
}
inline std::array<double,2> displacement(const Params& params,const Frame& clock,
 double phaseRed,double flowRed,double flowGreen) noexcept {
 const double amplitude=scalar(params,clock,phaseRed)*params.strength*params.strength;
 return {amplitude*((flowRed-.498)*2),amplitude*((flowGreen-.498)*2)};
}
} // namespace liveshell_shake
