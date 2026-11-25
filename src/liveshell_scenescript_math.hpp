// Portable SceneScript math boot. GPL-3.0.
// API evidence: docs.wallpaperengine.io/en/scene/scenescript/reference.html and
// its linked lib.sceneScript.d.ts version 2.8. No native or OS bindings.
#pragma once
inline const char scenescript_math_boot[]=R"LSMATH(
(function () {
 'use strict';
 const radians=Math.PI/180, degrees=180/Math.PI, epsilon=1e-6;
 const names=['x','y','z','w'];
 const size=v=>('w' in v?4:'z' in v?3:2);
 const component=(v,k)=>typeof v==='number'?v:Number(v[names[k]]===undefined?0:v[names[k]]);
 const values=v=>names.slice(0,size(v)).map(k=>v[k]);
 const make=(v,a)=>new v.constructor(...a);
 const unary=(v,fn)=>make(v,values(v).map(fn));
 const binary=(v,other,fn)=>make(v,values(v).map((x,i)=>fn(x,component(other,i))));
 const clamp=(x,a,b)=>Math.min(Math.max(x,a),b);
 // Edge policies absent from public docs: empty/missing vector components are
 // zero; one scalar broadcasts; strings contain whitespace-separated numbers.
 // Mixed Vec2/Vec3 arithmetic treats the absent z component as zero. A Vec4
 // constructed from Vec2/Vec3 likewise pads with zero (including w).
 function initialize(v,n,args) {
  let input;
  if(!args.length)input=[];
  else if(typeof args[0]==='string')input=args[0].trim().split(/\s+/).filter(Boolean).map(Number);
  else if(typeof args[0]==='object'&&args[0]!==null)input=names.slice(0,n).map(k=>args[0][k]);
  else if(args.length===1)input=Array(n).fill(args[0]);
  else input=args;
  for(let i=0;i<n;i++)v[names[i]]=input[i]===undefined?0:Number(input[i]);
 }
 // Equal smoothStep edges select a deterministic step; reversed edges follow
 // the same formula. These cases are not specified by the official API.
 function smoothStep(a,b,x) {
  const t=a===b?(x<a?0:1):clamp((x-a)/(b-a),0,1);
  return t*t*(3-2*t);
 }
 class Vector {
  length(){return Math.hypot(...values(this));}
  lengthSqr(){return values(this).reduce((sum,x)=>sum+x*x,0);}
  distance(v){return this.subtract(v).length();}
  distanceSqr(v){return this.subtract(v).lengthSqr();}
  normalize(){const length=this.length();return length===0?unary(this,()=>0):this.divide(length);}
  copy(){return make(this,values(this));}
  equals(v){return values(this).every((x,i)=>Math.abs(x-component(v,i))<=epsilon);}
  isFinite(){return values(this).every(Number.isFinite);}
  negate(){return unary(this,x=>-x);}
  add(v){return binary(this,v,(a,b)=>a+b);}
  subtract(v){return binary(this,v,(a,b)=>a-b);}
  multiply(v){return binary(this,v,(a,b)=>a*b);}
  divide(v){return binary(this,v,(a,b)=>a/b);}
  dot(v){return values(this).reduce((sum,x,i)=>sum+x*component(v,i),0);}
  reflect(normal){return this.subtract(normal.multiply(2*this.dot(normal)));}
  project(v){const length=v.lengthSqr();return length===0?unary(this,()=>0):v.multiply(this.dot(v)/length);}
  mix(v,amount){return make(this,values(this).map((x,i)=>x+(component(v,i)-x)*component(amount,i)));}
  min(v){return binary(this,v,Math.min);}
  max(v){return binary(this,v,Math.max);}
  clamp(min,max){return make(this,values(this).map((x,i)=>clamp(x,component(min,i),component(max,i))));}
  abs(){return unary(this,Math.abs);}
  sign(){return unary(this,Math.sign);}
  round(){return unary(this,Math.round);}
  floor(){return unary(this,Math.floor);}
  ceil(){return unary(this,Math.ceil);}
  fract(){return unary(this,x=>x-Math.floor(x));}
  mod(v){return binary(this,v,(x,y)=>x-y*Math.floor(x/y));}
  step(edge){return binary(this,edge,(x,e)=>x<e?0:1);}
  smoothStep(min,max){return make(this,values(this).map((x,i)=>smoothStep(component(min,i),component(max,i),x)));}
  toString(){return values(this).join(' ');}
 }
 class Vec2 extends Vector {
  constructor(...args){super();initialize(this,2,args);}
  perpendicular(){return new Vec2(-this.y,this.x);}
  angle(){return Math.atan2(this.y,this.x)*degrees;}
  angleBetween(v){return Math.atan2(this.x*v.y-this.y*v.x,this.dot(v))*degrees;}
  rotate(angle){const c=Math.cos(angle*radians),s=Math.sin(angle*radians);return new Vec2(this.x*c-this.y*s,this.x*s+this.y*c);}
 }
 class Vec3 extends Vector {
  constructor(...args){super();initialize(this,3,args);}
  cross(v){return new Vec3(this.y*v.z-this.z*v.y,this.z*v.x-this.x*v.z,this.x*v.y-this.y*v.x);}
  refract(normal,eta){const dot=this.dot(normal),k=1-eta*eta*(1-dot*dot);return k<0?new Vec3():this.multiply(eta).subtract(normal.multiply(eta*dot+Math.sqrt(k)));}
  angleBetween(v){const length=this.length()*v.length();return length===0?0:Math.acos(clamp(this.dot(v)/length,-1,1))*degrees;}
  // Public docs specify polar theta from +Y and azimuth around Y, in degrees.
  // They do not fix the azimuth reference: this boot chooses +X at phi=0,
  // increasing toward +Z. Zero-vector spherical coordinates are all zero.
  static fromSpherical(r,theta,phi){const radial=r*Math.sin(theta*radians);return new Vec3(radial*Math.cos(phi*radians),r*Math.cos(theta*radians),radial*Math.sin(phi*radians));}
  toSpherical(){const r=this.length();return r===0?new Vec3():new Vec3(r,Math.acos(clamp(this.y/r,-1,1))*degrees,Math.atan2(this.z,this.x)*degrees);}
 }
 class Vec4 extends Vector {
  constructor(...args){super();initialize(this,4,args);}
 }
 const WEMath={deg2rad:radians,rad2deg:degrees,smoothStep,mix:(a,b,t)=>a+(b-a)*t};
 const WEVector={angleVector2:angle=>new Vec2(Math.cos(angle*radians),Math.sin(angle*radians)),vectorAngle2:v=>Math.atan2(v.y,v.x)*degrees};
 const WEColor={
  rgb2hsv(rgb){
   const r=rgb.x,g=rgb.y,b=rgb.z,max=Math.max(r,g,b),min=Math.min(r,g,b),delta=max-min;
   let hue=0;
   if(delta!==0){if(max===r)hue=(g-b)/delta;else if(max===g)hue=(b-r)/delta+2;else hue=(r-g)/delta+4;hue=((hue/6)%1+1)%1;}
   return new Vec3(hue,max===0?0:delta/max,max);
  },
  hsv2rgb(hsv){
   const hue=((hsv.x%1)+1)%1*6,sector=Math.floor(hue),f=hue-sector,v=hsv.z,p=v*(1-hsv.y),q=v*(1-f*hsv.y),t=v*(1-(1-f)*hsv.y);
   const channels=[[v,t,p],[q,v,p],[p,v,t],[p,q,v],[t,p,v],[v,p,q]][sector];
   return new Vec3(...channels);
  },
  normalizeColor:rgb=>new Vec3(rgb.x/255,rgb.y/255,rgb.z/255),
  expandColor:rgb=>new Vec3(rgb.x*255,rgb.y*255,rgb.z*255)
 };
 globalThis.Vec2=Vec2;globalThis.Vec3=Vec3;globalThis.Vec4=Vec4;
 globalThis.__ls_scene_math={WEMath,WEVector,WEColor};
 globalThis.__ls_scene_math_modules={
  WEMath:'export const deg2rad=globalThis.__ls_scene_math.WEMath.deg2rad;\nexport const rad2deg=globalThis.__ls_scene_math.WEMath.rad2deg;\nexport function mix(a,b,t){return globalThis.__ls_scene_math.WEMath.mix(a,b,t);}\nexport function smoothStep(a,b,x){return globalThis.__ls_scene_math.WEMath.smoothStep(a,b,x);}',
  WEVector:'export function angleVector2(a){return globalThis.__ls_scene_math.WEVector.angleVector2(a);}\nexport function vectorAngle2(v){return globalThis.__ls_scene_math.WEVector.vectorAngle2(v);}',
  WEColor:'export function rgb2hsv(v){return globalThis.__ls_scene_math.WEColor.rgb2hsv(v);}\nexport function hsv2rgb(v){return globalThis.__ls_scene_math.WEColor.hsv2rgb(v);}\nexport function normalizeColor(v){return globalThis.__ls_scene_math.WEColor.normalizeColor(v);}\nexport function expandColor(v){return globalThis.__ls_scene_math.WEColor.expandColor(v);}'
 };
})();
)LSMATH";
