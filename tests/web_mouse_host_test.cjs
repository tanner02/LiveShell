'use strict';
const assert=require('node:assert/strict');
const fs=require('node:fs');
const path=require('node:path');
const vm=require('node:vm');
const boot=fs.readFileSync(path.join(__dirname,'../src/liveshell_web_boot.hpp'),'utf8')
 .split('R"LSWEB(')[1].split(')LSWEB"')[0];
const context=vm.createContext({
 innerWidth:320,innerHeight:180,
 __ls_new:(width,height)=>({width,height}),
 __ls_size:(handle,width,height)=>{
  if(width!==undefined)Object.assign(handle,{width,height});
  return [handle.width,handle.height];
 }
});
const run=source=>vm.runInContext(source,context);
const events=()=>JSON.parse(run('JSON.stringify(seen)'));
run(boot);
assert.equal(context.__ls_web_pointer(.5,.5),false);
run(`
 __ls_initDom('<style>#upper{position:absolute;left:80px;top:30px;width:140px;height:110px}</style>'+
  '<body><div id="route"><canvas id="lower" width="320" height="180"></canvas>'+
  '<canvas id="upper" width="320" height="180"></canvas></div></body>');
 const seen=[];
 const route=document.getElementById('route');
 const upper=document.getElementById('upper'),lower=document.getElementById('lower');
 const record=function(event){
  if(this!==event.currentTarget)throw Error('incorrect listener receiver');
  seen.push([event.target.id,this.id||this.nodeName||'window',event.type,event.clientX,event.clientY,
   event.pageX,event.pageY,event.buttons]);
 };
 let last;
 upper.addEventListener('mousemove',event=>last=event);
 upper.addEventListener('mousemove',record);
 lower.addEventListener('mousemove',record);
 route.addEventListener('mousemove',record);
 document.addEventListener('mousemove',record);
 window.addEventListener('mousemove',record);
 __ls_ready({});
 requestAnimationFrame(()=>seen.push(['frame']));
`);
assert.equal(context.__ls_web_pointer(.1,.1),true);
assert.equal(context.__ls_web_pointer(.5,.5),true);
assert.equal(context.__ls_web_pointer(NaN,.5),false);
assert.equal(context.__ls_web_pointer(.5,1.1),false);
assert.deepEqual(events(),[]);
context.__ls_tick(10);
assert.deepEqual(events(),[
 ...['upper','route','#document','window'].map(node=>['upper',node,'mousemove',160,90,160,90,0]),
 ['frame']
]);
assert.equal(run('last.currentTarget'),null);
context.__ls_tick(20);
assert.equal(events().length,5);
run("seen.length=0; upper.style.pointerEvents='none'; document.removeEventListener('mousemove',record);");
context.__ls_web_pointer(.5,.5);
context.__ls_tick(30);
assert.deepEqual(events(),['lower','route','window'].map(node=>['lower',node,'mousemove',160,90,160,90,0]));

run(`
 seen.length=0;
 upper.style.pointerEvents='';
 upper.remove();
 const block=event=>event.stopImmediatePropagation();
 route.removeEventListener('mousemove',record);
 route.addEventListener('mousemove',block);
 route.addEventListener('mousemove',record);
`);
context.__ls_web_pointer(1,1);
context.__ls_tick(40);
assert.deepEqual(events(),[['lower','lower','mousemove',320,180,320,180,0]]);

function startupMouseHost(setup){
 const host=vm.createContext({innerWidth:320,innerHeight:180,__ls_new:context.__ls_new,__ls_size:context.__ls_size});
 vm.runInContext(boot,host);
 vm.runInContext(`
  __ls_initDom('<body><canvas id="center" style="position:absolute;left:100px;top:60px;width:120px;height:60px"></canvas>'+
   '<canvas id="corner" style="position:absolute;left:0;top:0;width:80px;height:40px"></canvas></body>');
  const center=document.getElementById('center');
  const corner=document.getElementById('corner');
  const seen=[];
  const record=event=>seen.push([event.target.id,event.clientX,event.clientY,event.isTrusted]);
  ${setup}
  __ls_ready({});
 `,host);
 return {host,events:()=>JSON.parse(vm.runInContext('JSON.stringify(seen)',host))};
}

{
 const {host,events}=startupMouseHost(`
  setTimeout(()=>{seen.push(['timer']);center.onmousemove=record;},0);
  requestAnimationFrame(()=>seen.push(['frame']));
 `);
 host.__ls_tick(10);
 host.__ls_tick(20);
 assert.deepEqual(events(),[['timer'],['center',160,90,false],['frame']]);
}

{
 const {host,events}=startupMouseHost(`
  const detached=document.createElement('canvas');
  document.body.appendChild(detached);
  detached.addEventListener('mousemove',record);
  detached.remove();
  corner.addEventListener('mousemove',record);
  requestAnimationFrame(()=>window.addEventListener('mousemove',record,{once:true}));
 `);
 host.__ls_tick(10);
 assert.deepEqual(events(),[]);
 host.__ls_tick(20);
 vm.runInContext("document.addEventListener('mousemove',record)",host);
 host.__ls_tick(30);
 assert.deepEqual(events(),[['center',160,90,false]]);
}

{
 const {host,events}=startupMouseHost("document.addEventListener('mousemove',record)");
 assert.equal(host.__ls_web_pointer(.1,.1),true);
 host.__ls_tick(10);
 host.__ls_tick(20);
 assert.deepEqual(events().map(event=>event.slice(0,3)),[['corner',32,18]]);
}

{
 const {host,events}=startupMouseHost("center.addEventListener('mousemove',record)");
 host.__ls_webPlayback(true,30);
 for(let tick=1;tick<=61;++tick)host.__ls_tick(tick);
 assert.deepEqual(events(),[]);
 host.__ls_webPlayback(false,30);
 host.__ls_tick(62);
 assert.deepEqual(events(),[['center',160,90,false]]);
}

for(const ticksBeforeListening of [59,60]){
 const {host,events}=startupMouseHost('');
 for(let tick=1;tick<=ticksBeforeListening;++tick)host.__ls_tick(tick);
 vm.runInContext("center.addEventListener('mousemove',record)",host);
 host.__ls_tick(ticksBeforeListening+1);
 assert.deepEqual(events(),ticksBeforeListening===59?[['center',160,90,false]]:[]);
}

{
 const host=vm.createContext({innerWidth:320,innerHeight:180,__ls_new:context.__ls_new,__ls_size:context.__ls_size});
 vm.runInContext(boot,host);
 vm.runInContext(`
  __ls_initDom('<style>'+
   '#rotated{position:absolute;left:100px;top:60px;width:80px;height:40px;transform:rotate(45deg)}'+
   '#clip{position:absolute;left:250px;top:40px;width:50px;height:40px;overflow:hidden;'+
   'transform:rotate(90deg);transform-origin:0 0}'+
   '#child{position:absolute;left:0;top:0;width:80px;height:40px}'+
   '</style><body><canvas id="base" width="320" height="180"></canvas>'+
   '<canvas id="rotated"></canvas><div id="clip"><div id="child"></div></div></body>');
  const seen=[];
  const clip=document.getElementById('clip'),child=document.getElementById('child');
  child.addEventListener('mousemove',()=>{});
  document.addEventListener('mousemove',event=>seen.push([event.target.id,event.clientX,event.clientY]));
  __ls_ready({});
 `,host);
 let tick=0;
 function move(x,y,target){
  vm.runInContext('seen.length=0',host);
  const normalizedX=x/320,normalizedY=y/180;
  assert.equal(host.__ls_web_pointer(normalizedX,normalizedY),true);
  host.__ls_tick(++tick);
  assert.deepEqual(JSON.parse(vm.runInContext('JSON.stringify(seen)',host)),
   [[target,normalizedX*320,normalizedY*180]]);
 }
 move(160,110,'rotated');
 // Inside both the original rectangle and the rotated bounds, but outside the rotated shape.
 move(175,65,'base');
 move(225,65,'child');
 move(225,105,'base');
 vm.runInContext("clip.style.pointerEvents='none'",host);
 move(225,65,'base');
 vm.runInContext("child.style.pointerEvents='auto'",host);
 move(225,65,'child');
}
{
 const {host,events}=startupMouseHost(`
  const styles=document.head.appendChild(document.createElement('style'));
  styles.textContent='@keyframes travel { from { transform:translateX(0px); } to { transform:translateX(100px); } }';
  center.style.animation='travel 100ms linear forwards';
  document.addEventListener('mousemove',record);
 `);
 for(const time of [10,60,110]){
  assert.equal(host.__ls_web_pointer(.5,.5),true);
  host.__ls_tick(time);
 }
 assert.deepEqual(events().map(event=>event[0]),['center','center',''],
  'mouse targeting samples current animation geometry');
}
{
 const host=vm.createContext({innerWidth:320,innerHeight:180,__ls_new:context.__ls_new,__ls_size:context.__ls_size});
 const evaluate=source=>vm.runInContext(source,host);
 evaluate(boot);
 evaluate(`
  __ls_initDom('<style>'+
   'canvas,#stack{position:absolute;left:0;top:0;width:320px;height:180px}'+
   '#front,#tie{z-index:10}#behind{z-index:-4}#stack{z-index:1}#nested{z-index:99}'+
   '</style><body><canvas id="front"></canvas><canvas id="behind"></canvas>'+
   '<canvas id="auto"></canvas><div id="stack"><canvas id="nested"></canvas></div>'+
   '<canvas id="tie"></canvas></body>');
  const canvasIds=['front','behind','auto','nested','tie'];
  const canvasByHandle=new Map(canvasIds.map(id=>[document.getElementById(id).__h,id]));
  const seen=[];
  document.addEventListener('mousemove',event=>seen.push(event.target.id));
  __ls_ready({});
 `);
 const canvasByHandle=evaluate('canvasByHandle'),seen=evaluate('seen');
 let tick=0;
 function checkStack(order){
  seen.length=0;
  assert.equal(host.__ls_web_pointer(.5,.5),true);
  host.__ls_tick(++tick);
  const layers=Array.from(host.__ls_layers(),row=>canvasByHandle.get(row[0]));
  assert.deepEqual(layers,order,'canvas paint order');
  assert.deepEqual(Array.from(seen),[order.at(-1)],'mouse targets the topmost canvas');
 }
 checkStack(['behind','auto','nested','front','tie']);
 evaluate("document.getElementById('front').style.zIndex='11'");
 checkStack(['behind','auto','nested','tie','front']);
 evaluate("document.getElementById('stack').style.zIndex='12'");
 checkStack(['behind','auto','tie','front','nested']);
}
console.log('Web mouse movement host tests passed.');
