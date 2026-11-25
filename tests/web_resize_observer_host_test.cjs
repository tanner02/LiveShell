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
const drain=()=>JSON.parse(run('JSON.stringify(events.splice(0))'));
run(boot);
context.__ls_initDom(`<style>
 #stage{position:absolute;left:12px;top:8px;width:160px;height:90px}
 #canvas{position:absolute;width:50%;height:50%}
 </style><body><div id="stage"><canvas id="canvas" width="320" height="180"></canvas></div></body>`);

run(`
 const events=[];
 const stage=document.getElementById('stage'),canvas=document.getElementById('canvas');
 const observer=new ResizeObserver((entries,receiver)=>{
  if(receiver!==observer)throw Error('incorrect observer argument');
  events.push(entries.map(entry=>{
   if(entry.target!==stage&&entry.target!==canvas)throw Error('incorrect entry target');
   const {width,height}=entry.contentRect;
   const {inlineSize,blockSize}=entry.contentBoxSize[0];
   return [entry.target.id,width,height,inlineSize,blockSize];
  }));
 });
 observer.observe(stage);
 observer.observe(canvas);
 observer.observe(canvas);
`);
assert.equal(run('window.ResizeObserver===ResizeObserver && document.defaultView.ResizeObserver===ResizeObserver'),true);
assert.deepEqual(drain(),[],'observe schedules delivery on a tick');
context.__ls_tick(10);
assert.deepEqual(drain(),[[['stage',160,90,160,90],['canvas',80,45,80,45]]],
 'initial delivery batches both targets using CSS layout dimensions');

run("stage.style.left='20px';canvas.width=640");
context.__ls_tick(20);
assert.deepEqual(drain(),[],'position and canvas backing store changes do not change CSS size');

run(`requestAnimationFrame(()=>{
 events.push('frame');
 stage.style.width='200px';
 requestAnimationFrame(()=>events.push('next frame'));
});`);
context.__ls_webPlayback(true,30);
context.__ls_tick(30);
assert.deepEqual(drain(),[],'paused ticks defer animation callbacks');
run("stage.style.height='100px'");
context.__ls_tick(40);
assert.deepEqual(drain(),[],'paused ticks also defer observations');
context.__ls_webPlayback(false,30);
context.__ls_tick(50);
assert.deepEqual(drain(),['frame',[['stage',200,100,200,100],['canvas',100,50,100,50]]],
 'resumed delivery includes layout from the animation callback');
context.__ls_tick(60);
assert.deepEqual(drain(),['next frame'],'unchanged targets produce no further delivery');

run("canvas.style.width='70px'");
context.__ls_tick(70);
assert.deepEqual(drain(),[[['canvas',70,50,70,50]]],'only changed targets are included');
run("observer.unobserve(canvas);stage.style.height='110px'");
context.__ls_tick(80);
assert.deepEqual(drain(),[[['stage',200,110,200,110]]],'unobserve leaves the other target active');

run("observer.disconnect();stage.style.height='120px'");
context.__ls_tick(90);
assert.deepEqual(drain(),[],'disconnect removes all observations');
run('observer.observe(canvas)');
context.__ls_tick(100);
assert.deepEqual(drain(),[[['canvas',70,60,70,60]]],'observation can resume after disconnect');

run(`
 observer.disconnect();
 canvas.style.setProperty('padding','3px 5px');
 canvas.style.setProperty('border','2px solid black');
 const size=box=>[box[0].inlineSize,box[0].blockSize];
 const boxObserver=label=>new ResizeObserver(([entry])=>events.push([
  label,size(entry.contentBoxSize),size(entry.borderBoxSize),size(entry.devicePixelContentBoxSize)
 ]));
 const contentObserver=boxObserver('content'),borderObserver=boxObserver('border');
 contentObserver.observe(canvas);
 borderObserver.observe(canvas,{box:'border-box'});
`);
context.__ls_tick(110);
assert.deepEqual(drain(),[
 ['content',[70,60],[84,70],[70,60]],
 ['border',[70,60],[84,70],[70,60]]
]);
run("canvas.style.setProperty('border-width','4px')");
context.__ls_tick(120);
assert.deepEqual(drain(),[['border',[70,60],[88,74],[70,60]]],
 'the observed box option controls which size changes trigger delivery');

run(`
 contentObserver.disconnect();
 borderObserver.disconnect();
 observer.observe(canvas);
 stage.style.display='contents';
 canvas.style.visibility='hidden';
 canvas.style.opacity='0';
`);
context.__ls_tick(130);
assert.deepEqual(drain(),[[['canvas',70,90,70,90]]],
 'a display-contents ancestor and invisible paint do not remove the canvas CSS box');
run("stage.style.display='none'");
context.__ls_tick(140);
assert.deepEqual(drain(),[[['canvas',0,0,0,0]]],'display none removes the observed box');
context.__ls_tick(150);
assert.deepEqual(drain(),[],'a collapsed size is reported once');
console.log('Web ResizeObserver host tests passed.');
