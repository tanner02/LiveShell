// Constructed SceneScript API fixtures only: no wallpaper scripts. GPL-3.0.
'use strict';
const assert=require('node:assert/strict');
const fs=require('node:fs');
const path=require('node:path');
const vm=require('node:vm');
const header=fs.readFileSync(path.join(__dirname,'../src/liveshell_scenescript_math.hpp'),'utf8');
const match=header.match(/R"LSMATH\(([\s\S]*?)\)LSMATH"/);
assert(match,'math boot raw string');
const sandbox={};vm.runInNewContext(match[1],sandbox,{timeout:1000});
const {Vec2,Vec3,Vec4}=sandbox;
const {WEMath,WEVector,WEColor}=sandbox.__ls_scene_math;
const components=v=>['x','y','z','w'].filter(k=>k in v).map(k=>v[k]);
const near=(a,b)=>assert(Math.abs(a-b)<=1e-9,`${a} != ${b}`);
const vector=(v,expected)=>{const actual=components(v);assert.equal(actual.length,expected.length);actual.forEach((x,i)=>near(x,expected[i]));};
for(const [Type,n] of [[Vec2,2],[Vec3,3],[Vec4,4]]){
 vector(new Type(),Array(n).fill(0));vector(new Type(3),Array(n).fill(3));
 const text=Array.from({length:n},(_,i)=>i+1).join(' ');
 vector(new Type(text),Array.from({length:n},(_,i)=>i+1));assert.equal(new Type(text).toString(),text);
 const a=new Type(...Array.from({length:n},(_,i)=>i+1)),before=components(a);
 vector(a.add(2),before.map(x=>x+2));vector(a.subtract(2),before.map(x=>x-2));
 vector(a.multiply(3),before.map(x=>x*3));vector(a.divide(2),before.map(x=>x/2));
 vector(a.add(new Type(2)),before.map(x=>x+2));vector(a.multiply(new Type(2)),before.map(x=>x*2));
 vector(a.negate(),before.map(x=>-x));vector(a.mix(new Type(10),.25),before.map(x=>x+(10-x)*.25));
 vector(a.mix(new Type(10),new Type(.5)),before.map(x=>(x+10)/2));
 vector(a.min(new Type(2)),before.map(x=>Math.min(x,2)));vector(a.max(new Type(2)),before.map(x=>Math.max(x,2)));
 vector(a.clamp(1.5,2.5),before.map(x=>Math.min(Math.max(x,1.5),2.5)));
 vector(a.clamp(new Type(1.5),new Type(2.5)),before.map(x=>Math.min(Math.max(x,1.5),2.5)));
 near(a.lengthSqr(),before.reduce((sum,x)=>sum+x*x,0));near(a.length(),Math.hypot(...before));
 near(a.dot(new Type(2)),before.reduce((sum,x)=>sum+2*x,0));near(a.distance(a.add(1)),Math.sqrt(n));near(a.distanceSqr(a.add(1)),n);
 near(a.normalize().length(),1);vector(new Type().normalize(),Array(n).fill(0));
 vector(a.project(new Type()),Array(n).fill(0));vector(a.project(a),before);
 const copy=a.copy();assert.notEqual(copy,a);copy.x=100;assert.equal(a.x,1);
 assert(a.equals(a.add(1e-7)));assert(!a.equals(a.add(1e-4)));assert(a.isFinite());assert(!new Type(Infinity).isFinite());
 assert.deepEqual(components(a),before,'math operations leave original untouched');
 vector(new Type(-1.25).fract(),Array(n).fill(.75));vector(new Type(-1.25).mod(1),Array(n).fill(.75));
 vector(new Type(1.25).mod(-1),Array(n).fill(-.75));vector(new Type(-1.25).floor(),Array(n).fill(-2));
 vector(new Type(-1.25).ceil(),Array(n).fill(-1));vector(new Type(-1.25).round(),Array(n).fill(-1));
 vector(new Type(-1.25).abs(),Array(n).fill(1.25));vector(new Type(-1.25).sign(),Array(n).fill(-1));
 vector(new Type(.5).step(.5),Array(n).fill(1));vector(new Type(.5).step(.6),Array(n).fill(0));
 vector(new Type(.5).smoothStep(0,1),Array(n).fill(.5));vector(new Type(-1).smoothStep(0,1),Array(n).fill(0));
 vector(new Type(2).smoothStep(new Type(0),new Type(1)),Array(n).fill(1));
 vector(new Type(.5).smoothStep(.5,.5),Array(n).fill(1));
 assert.equal(typeof a.cross,Type===Vec3?'function':'undefined');
 assert.equal(typeof a.rotate,Type===Vec2?'function':'undefined');
 assert.equal(typeof a.refract,Type===Vec3?'function':'undefined');
 assert.equal(a.lerp,undefined);assert.equal(a.set,undefined);
}
vector(new Vec3(1,2),[1,2,0]);vector(new Vec2(new Vec3(1,2,3)),[1,2]);
vector(new Vec3(new Vec2(1,2)),[1,2,0]);vector(new Vec4(new Vec2(1,2)),[1,2,0,0]);
vector(new Vec4(new Vec3(1,2,3)),[1,2,3,0]);vector(new Vec4(1,2),[1,2,0,0]);
vector(new Vec3(1,2,3).add(new Vec2(10,20)),[11,22,3]);
// Positive Cartesian rotation is counterclockwise; all angle helpers use degrees.
const right=new Vec2(1,0),up=new Vec2(0,1);
vector(right.rotate(90),[0,1]);vector(right.rotate(-90),[0,-1]);vector(right.perpendicular(),[0,1]);
near(up.angle(),90);near(right.angleBetween(up),90);near(up.angleBetween(right),-90);
vector(right,[1,0]);vector(new Vec2(1,-1).reflect(up),[1,1]);
vector(new Vec3(1,0,0).cross(new Vec3(0,1,0)),[0,0,1]);
near(new Vec3(1,0,0).angleBetween(new Vec3(0,-1,0)),90);
vector(new Vec3(0,-1,0).refract(new Vec3(0,1,0),1),[0,-1,0]);
vector(new Vec3(1,0,0).refract(new Vec3(0,1,0),2),[0,0,0]);
vector(Vec3.fromSpherical(2,0,50),[0,2,0]);vector(Vec3.fromSpherical(2,90,0),[2,0,0]);
vector(Vec3.fromSpherical(2,90,90),[0,0,2]);
for(const source of [new Vec3(1,2,3),new Vec3(-2,3,-4)]){
 const spherical=source.toSpherical();vector(Vec3.fromSpherical(spherical.x,spherical.y,spherical.z),components(source));
}
vector(new Vec3().toSpherical(),[0,0,0]);near(new Vec3().angleBetween(up),0);
near(WEMath.deg2rad*180,Math.PI);near(WEMath.rad2deg*Math.PI,180);
near(WEMath.mix(10,20,.25),12.5);near(WEMath.smoothStep(0,1,.5),.5);near(WEMath.smoothStep(0,1,2),1);
vector(WEVector.angleVector2(90),[0,1]);near(WEVector.vectorAngle2(new Vec2(0,-1)),-90);
// Color helpers accept normalized channels and do not silently rescale colors.
for(const rgb of [new Vec3(),new Vec3(1),new Vec3(1,0,0),new Vec3(0,1,0),new Vec3(0,0,1),new Vec3(.2,.7,.4)]){
 vector(WEColor.hsv2rgb(WEColor.rgb2hsv(rgb)),components(rgb));
 vector(WEColor.normalizeColor(WEColor.expandColor(rgb)),components(rgb));
}
vector(WEColor.rgb2hsv(new Vec3(0,1,0)),[1/3,1,1]);
vector(WEColor.hsv2rgb(new Vec3(-1/3,1,1)),[0,0,1]);
vector(WEColor.hsv2rgb(new Vec3(1,1,1)),[1,0,0]);
vector(WEColor.normalizeColor({x:255,y:128,z:0}),[1,128/255,0]);
// Each source must parse as ESM-shaped declarations and expose only official API.
const exportsByModule={WEMath:['deg2rad','rad2deg','mix','smoothStep'],WEVector:['angleVector2','vectorAngle2'],WEColor:['rgb2hsv','hsv2rgb','normalizeColor','expandColor']};
assert.deepEqual(Object.keys(sandbox.__ls_scene_math_modules).sort(),Object.keys(exportsByModule).sort());
for(const [name,exports] of Object.entries(exportsByModule)){
 const source=sandbox.__ls_scene_math_modules[name];
 assert.equal(typeof source,'string');assert(!/\beval\s*\(|\bFunction\s*\(/.test(source));
 const exposed=[...source.matchAll(/export\s+(?:const|function)\s+(\w+)/g)].map(m=>m[1]);
 assert.deepEqual(exposed.sort(),exports.slice().sort());
 // Remove only the ESM export keyword; vm still parses/runs the actual bodies.
 const context={__ls_scene_math:sandbox.__ls_scene_math};
 vm.runInNewContext(source.replace(/\bexport\s+/g,'')+'\nglobalThis.exports={'+exports.join(',')+'};',context,{timeout:1000});
 assert.deepEqual(Object.keys(context.exports).sort(),exports.slice().sort());
 if(name==='WEMath')near(context.exports.mix(2,4,.5),3);
 if(name==='WEVector')vector(context.exports.angleVector2(180),[-1,0]);
 if(name==='WEColor')vector(context.exports.hsv2rgb(new Vec3(.5,1,1)),[0,1,1]);
}
assert.equal(sandbox.require,undefined);assert.equal(sandbox.process,undefined);
console.log('SceneScript vector, math, color and module-source checks passed.');
