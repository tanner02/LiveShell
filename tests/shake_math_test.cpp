#include "../src/liveshell_shake.hpp"
#include <cassert>
#include <limits>

namespace shake=liveshell_shake;
static bool near(double a,double b,double tolerance=1e-12){return std::abs(a-b)<tolerance;}
int main(){
 shake::Params p;
 assert(shake::prepare(p));
 const double quarter=static_cast<double>(shake::turn/4);
 assert(near(shake::scalar(p,shake::frame(p,0)),0));
 assert(near(shake::scalar(p,shake::frame(p,quarter)),.996));
 assert(near(shake::scalar(p,shake::frame(p,-quarter)),-.996));
 assert(near(shake::scalar(p,shake::frame(p,quarter*2)),0));
 assert(near(shake::scalar(p,shake::frame(p,0),.25),.996));
 assert(near(shake::scalar(p,shake::frame(p,quarter),-.25),0));
 assert(near(shake::scalar(p,shake::frame(p,0),1.25),.996));
 p.direction=1;p.friction={2,3};
 assert(near(shake::scalar(p,shake::frame(p,0)),.125));
 assert(near(shake::scalar(p,shake::frame(p,quarter*2)),.75));
 p.friction={0,0};
 assert(near(shake::scalar(p,shake::frame(p,0)),1));
 assert(near(shake::scalar(p,shake::frame(p,quarter*2)),0));
 p.friction={1,1};p.bounds={.25,.75};
 assert(near(shake::scalar(p,shake::frame(p,0)),.5));
 assert(near(shake::scalar(p,shake::frame(p,quarter)),1));
 assert(near(shake::scalar(p,shake::frame(p,-quarter)),0));
 p.bounds={.75,.25};assert(shake::prepare(p));
 assert(near(shake::scalar(p,shake::frame(p,0)),.5));
 assert(near(shake::scalar(p,shake::frame(p,quarter)),0));
 assert(near(shake::scalar(p,shake::frame(p,-quarter)),1));
 p.bounds={0,1};p.direction=2;
 assert(near(shake::scalar(p,shake::frame(p,0)),-.5));
 p.direction=1;p.noise=true;
 // Four half-weighted waves sum to 1 at zero and 1.996 at quarter phase.
 // Bounds extending to 2 expose the sum instead of concealing it by clamping.
 p.bounds={0,2};
 assert(near(shake::scalar(p,shake::frame(p,0)),.5));
 assert(near(shake::scalar(p,shake::frame(p,0),.25),.998));
 double expected=0;
 constexpr double rates[]{1,-.16161616,.0083333,-.00019841};
 for(double rate:rates)expected+=.5*(std::sin(7*rate+.13*static_cast<double>(shake::turn))*.498+.5);
 assert(near(shake::scalar(p,shake::frame(p,7),.13),expected/2));
 p.noise=false;p.bounds={0,1};p.strength=-2;
 const auto d=shake::displacement(p,shake::frame(p,0),0,.498,.5);
 assert(near(d[0],0));assert(near(d[1],.008));
 p.speed=-3;
 assert(near(shake::scalar(p,shake::frame(p,2)),shake::scalar(shake::Params{},shake::frame(shake::Params{},-6))/2+.5));
 p.speed=1e9;
 for(double seconds:{1e9,-1e9,std::numeric_limits<double>::max(),-std::numeric_limits<double>::max()}){
  const auto clock=shake::frame(p,seconds);
  assert(std::isfinite(clock.phase));
  for(auto phase:clock.noisePhases)assert(std::isfinite(phase)&&std::abs(phase)<=shake::turn/2);
  for(bool noise:{false,true}){p.noise=noise;const double value=shake::scalar(p,clock,.3);assert(std::isfinite(value)&&value>=0&&value<=1);}
 }
 p=shake::Params{};p.friction={0,16};assert(shake::prepare(p));
 p.friction[0]=-1;assert(!shake::prepare(p));p.friction[0]=0;
 p.friction[1]=16.1;assert(!shake::prepare(p));p.friction[1]=1;
 p.bounds={1,1};assert(!shake::prepare(p));
 p.bounds={1,0};assert(shake::prepare(p));
 p.bounds={0,1e-19};assert(!shake::prepare(p));
 p.bounds={1e-19,0};assert(!shake::prepare(p));
 p.bounds={0,1e-18};assert(shake::prepare(p));
 p.bounds={0,1};p.direction=3;assert(!shake::prepare(p));
 p.direction=-1;assert(!shake::prepare(p));p.direction=0;
 p.speed=std::numeric_limits<double>::infinity();assert(!shake::prepare(p));
 p.speed=1e9+1;assert(!shake::prepare(p));p.speed=1;
 p.strength=std::numeric_limits<double>::quiet_NaN();assert(!shake::prepare(p));p.strength=.1;
 p.bounds[0]=std::numeric_limits<double>::quiet_NaN();assert(!shake::prepare(p));p.bounds={0,1};
 p.friction[1]=std::numeric_limits<double>::infinity();assert(!shake::prepare(p));
}
