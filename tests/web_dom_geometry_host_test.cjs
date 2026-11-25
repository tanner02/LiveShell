'use strict';
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const vm = require('node:vm');

const boot = fs.readFileSync(path.join(__dirname,'../src/liveshell_web_boot.hpp'),'utf8')
 .split('R"LSWEB(')[1].split(')LSWEB"')[0];
const context = vm.createContext({
 innerWidth:320,innerHeight:180,
 __ls_new:(width,height)=>({width,height}),
 __ls_size:(handle,width,height)=>{
  if(width!==undefined)Object.assign(handle,{width,height});
  return [handle.width,handle.height];
 },
});
const run = source => vm.runInContext(source,context);
const result = source => JSON.parse(run(`JSON.stringify(${source})`));
run(boot);
context.__ls_initDom(`<body>
 <div id="stage" style="position:absolute;left:30px;top:20px;width:160px;height:100px">
  <canvas id="target" height="60" width="120"
   style="position:absolute;left:10.25px;top:12.5px;width:50%;height:20px;padding:3px;border:2px solid red"></canvas>
 </div><div id="fixed" style="position:fixed;right:20px;bottom:5px;width:50px;height:10px"></div>
 <div id="padded" style="position:fixed;left:15px;top:30px;width:100px;height:80px;padding:10px;border:4px solid black">
  <div id="inside" style="position:absolute;left:5px;top:6px;width:50%;height:20px"></div>
 </div>
 <div id="transformed" style="position:absolute;left:100px;top:20px;width:100px;height:80px;transform-origin:right top;transform:scale(2,3) translate(5px,2px)">
  <div id="rotated" style="position:absolute;left:10px;top:10px;width:20px;height:10px;transform-origin:50% 50%;transform:rotate(90deg)"></div>
  <div id="fixedWithinTransform" style="position:fixed;left:30px;top:20px;width:10px;height:4px"></div>
 </div>
 <canvas id="intrinsic" width="44" height="26"></canvas></body>`);
run(`
 const stage=document.querySelector('#stage'),target=document.querySelector('#target');
 const fixed=document.querySelector('#fixed'),intrinsic=document.querySelector('#intrinsic');
 const inside=document.querySelector('#inside'),padded=document.querySelector('#padded');
 const rotated=document.querySelector('#rotated');
 const fixedWithinTransform=document.querySelector('#fixedWithinTransform');
 const transformed=document.querySelector('#transformed');
 const rectValues=r=>[r.x,r.y,r.width,r.height,r.left,r.top,r.right,r.bottom];
 const bounds=e=>rectValues(e.getBoundingClientRect());
`);
assert.deepEqual(result('bounds(target)'),[40.25,32.5,90,30,40.25,32.5,130.25,62.5]);
assert.deepEqual(result('[target.clientWidth,target.clientHeight,target.clientLeft,target.clientTop,target.offsetWidth,target.offsetHeight,target.offsetLeft,target.offsetTop,target.offsetParent===stage]'),
 [86,26,2,2,90,30,10,13,true]);
assert.deepEqual(result('bounds(fixed)'),[250,165,50,10,250,165,300,175]);
assert.deepEqual(result('bounds(inside)'),[24,40,60,20,24,40,84,60]);
assert.deepEqual(result('[inside.offsetLeft,inside.offsetTop,inside.offsetParent===padded]'),[5,6,true]);
assert.equal(run('fixed.offsetParent'),null);
assert.deepEqual(result('[intrinsic.clientWidth,intrinsic.clientHeight,intrinsic.offsetWidth,intrinsic.offsetHeight]'),[44,26,44,26]);
assert.deepEqual(result('[document.documentElement.clientWidth,document.documentElement.clientHeight]'),[320,180]);
assert.equal(run(`target.getClientRects().length===1&&target.getClientRects().item(0) instanceof DOMRect&&
  target.getClientRects().item(1)===null`),true);

run('const held=target.getBoundingClientRect(); held.x=80; stage.style.width="200px";');
assert.equal(run('held.left'),80);
assert.deepEqual(result('bounds(target)'),[40.25,32.5,110,30,40.25,32.5,150.25,62.5]);
run('stage.style.display="none";');
assert.deepEqual(result('[...bounds(target),target.clientWidth,target.offsetWidth,target.getClientRects().length,target.offsetParent]'),
 [0,0,0,0,0,0,0,0,0,0,0,null]);
run('stage.style.display="contents";');
assert.equal(run('stage.getClientRects().length'),0);
run('target.remove();');
assert.deepEqual(result('[target.clientWidth,target.offsetHeight,target.getClientRects().length,target.offsetParent]'),[0,0,0,null]);

const roundedRect = source => result(source).map(value=>Math.round(value*1e9)/1e9);
const rotatedBounds = [40,41,20,60,40,41,60,101];
assert.deepEqual(roundedRect('bounds(rotated)'),rotatedBounds);
assert.equal(run('rotated.getClientRects().length'),1);
assert.deepEqual(roundedRect('rectValues(rotated.getClientRects().item(0))'),rotatedBounds);
assert.deepEqual(result('[rotated.clientWidth,rotated.clientHeight,rotated.offsetWidth,rotated.offsetHeight,rotated.offsetLeft,rotated.offsetTop]'),
 [20,10,20,10,10,10]);
assert.deepEqual(result('bounds(fixedWithinTransform)'),[70,86,20,12,70,86,90,98]);
assert.deepEqual(result('[fixedWithinTransform.offsetLeft,fixedWithinTransform.offsetTop,fixedWithinTransform.offsetParent===transformed]'),
 [30,20,true]);
run('rotated.style.transform="none";');
assert.deepEqual(result('bounds(rotated)'),[30,56,40,30,30,56,70,86]);
run('rotated.style.transform="scaleX(0)";');
const collapsedBounds = [50,56,0,30,50,56,50,86];
assert.deepEqual(result('bounds(rotated)'),collapsedBounds);
assert.deepEqual(result('rectValues(rotated.getClientRects().item(0))'),collapsedBounds);

run(`
 const resizeWidths=[];
 new ResizeObserver(entries=>resizeWidths.push(entries[0].contentRect.width)).observe(fixedWithinTransform);
 fixedWithinTransform.style.width='50%';
`);
context.__ls_tick(1);
assert.deepEqual(result('resizeWidths'),[50]);
run("transformed.style.transform='scale(3)';");
context.__ls_tick(2);
assert.deepEqual(result('resizeWidths'),[50],'visual scaling does not resize the CSS box');
run("transformed.style.transform='none';");
context.__ls_tick(3);
assert.deepEqual(result('resizeWidths'),[50,160],'removing the fixed containing block changes the CSS size');

assert.deepEqual(result('rectValues(DOMRectReadOnly.fromRect({x:10,y:20,width:-4,height:-8}))'),
 [10,20,-4,-8,6,12,10,20]);
assert.equal(run('DOMRect.fromRect() instanceof DOMRectReadOnly'),true);
assert.deepEqual(result('JSON.parse(JSON.stringify(new DOMRect(1,2,3,4)))'),
 {x:1,y:2,width:3,height:4,top:2,right:4,bottom:6,left:1});
assert.throws(()=>run('"use strict";new DOMRectReadOnly(1).x=2;'),{name:'TypeError'});

for(const [innerWidth,innerHeight,expected] of [
 [320,180,[164,16,36,100]],
 [640,360,[324,24,68,280]],
]){
 const host=vm.createContext({innerWidth,innerHeight,
  __ls_new:(width,height)=>({width,height}),
  __ls_size:handle=>[handle.width,handle.height],
 });
 vm.runInContext(boot,host);
 host.__ls_initDom(`<style>
  :root { --gap: 4px; }
  #panel {
   position: fixed;
   left: calc(50% + var(--gap));
   top: calc((5vh + 7px) + (5px - 5vh) + 2.5vw - 4px);
   width: calc(10vw + 4px);
   height: 400px;
   max-height: calc(100vh - 80px);
  }
  #painted { position: fixed; left: calc(50% + 4px); top: 12px;
   width: calc(10vw + 4px); height: 400px; max-height: calc(100vh - 80px); }
 </style><body><div id="panel"></div><canvas id="painted"></canvas></body>`);
 host.__ls_ready({});
 const geometry=()=>Array.from(vm.runInContext(`(() => {
  const rect=document.querySelector('#panel').getBoundingClientRect();
  return [rect.x,rect.y,rect.width,rect.height];
 })()`,host));
 assert.deepEqual(geometry(),expected);
 const paintBox=()=>Array.from(host.__ls_layers()[0][3]);
 assert.deepEqual(paintBox(),[expected[0],12,...expected.slice(2),1]);
 vm.runInContext("document.querySelector('#painted').style.left='calc(50% - 4px)'",host);
 assert.deepEqual(paintBox(),[expected[0]-8,12,...expected.slice(2),1]);
 vm.runInContext("document.documentElement.style.setProperty('--gap','12px')",host);
 assert.deepEqual(geometry(),[expected[0]+8,...expected.slice(1)]);
 vm.runInContext("const panel=document.querySelector('#panel'); panel.style.left='calc((50% + 8px) / 2 * 2)'",host);
 assert.deepEqual(geometry(),[innerWidth/2+8,...expected.slice(1)]);
 for(const invalid of ['calc(50%+4px)','calc(50% + )','calc(50% + 4)','calc(10px / 0)','calc(10px * 2px)']){
  vm.runInContext(`panel.style.left=${JSON.stringify(invalid)}`,host);
  assert.deepEqual(geometry(),[0,...expected.slice(1)],invalid);
 }
}

{
 const host=vm.createContext({innerWidth:320,innerHeight:180});
 const evaluate=source=>vm.runInContext(source,host);
 evaluate(boot);
 host.__ls_initDom(`<style>
  :root { --gap: 4px; }
  #comparison {
   position: fixed;
   left: MiN(50% + var(--gap), MAX(60px, 30vw), 200px);
   top: max(4px, min(12px, 5vh));
   width: calc(2 * clamp(20px, 10vw, 40px) + 4px);
   height: clamp(24px, 20vh, 50px);
  }
 </style><body><div id="comparison"></div></body>`);
 evaluate(`const comparison = document.querySelector('#comparison')`);
 const geometry=()=>Array.from(evaluate(`(() => {
  const { x,y,width,height }=comparison.getBoundingClientRect();
  return [x,y,width,height];
 })()`));
 assert.deepEqual(geometry(),[96,9,68,36]);
 evaluate(`innerWidth=640;innerHeight=360;`);
 assert.deepEqual(geometry(),[192,12,84,50]);
 evaluate(`document.documentElement.style.setProperty('--gap','-160px')`);
 assert.deepEqual(geometry(),[160,12,84,50]);

 for(const [expression,x] of [
  ['min(13px)',13],
  ['max(14px)',14],
  ['clamp(70px, 60px, 50px)',70],
  ['clamp(70px, 100px, 50px)',70],
  ['clamp(NoNe, 80px, 30px)',30],
  ['clamp(70px, 60px, none)',70],
  ['clamp(none, 60px, none)',60],
  ['calc(8px * min(2, 3))',16],
 ]){
  evaluate(`comparison.style.left=${JSON.stringify(expression)}`);
  assert.equal(geometry()[0],x,expression);
 }
 for(const invalid of [
  'min()', 'max(10px,)', 'min(, 10px)', 'max(10px,, 20px)',
  'clamp(1px, 2px)', 'clamp(1px, 2px, 3px, 4px)', 'clamp(1px, none, 3px)',
  'min(none, 10px)', 'max(1px, 2)', 'min(4px, 2s)', 'clamp(1, 2px, 3px)',
  'min(1, 2)', 'max(4px, calc(2px / 0))', 'min(4px, 5px) 6px',
 ]){
  evaluate(`comparison.style.left=${JSON.stringify(invalid)}`);
  assert.equal(geometry()[0],0,invalid);
 }
}

{
 const host=vm.createContext({innerWidth:320,innerHeight:160});
 const evaluate=source=>vm.runInContext(source,host);
 evaluate(boot);
 host.__ls_initDom(`<body>
  <div style="position:absolute;left:0;top:0;width:100px;height:80px">
   <div id="viewport" style="position:absolute;width:20px;height:10px"></div>
  </div>
 </body>`);
 evaluate(`const viewport = document.querySelector('#viewport')`);
 const geometry=()=>Array.from(evaluate(`(() => {
  const { x,y,width,height }=viewport.getBoundingClientRect();
  return [x,y,width,height];
 })()`));

 evaluate(`
  viewport.style.left='calc(50% + min(25svmin, max(5px, 12.5dvi)))';
  viewport.style.top='-12.5LVb';
  viewport.style.width='clamp(20px, calc(25dvmax + 12.5svw), 110px)';
  viewport.style.height='max(10px, min(25lvh, 80px))';
 `);
 assert.deepEqual(geometry(),[90,-20,110,40]);
 evaluate('innerWidth=160;innerHeight=480');
 assert.deepEqual(geometry(),[70,-60,110,80]);
 evaluate('innerWidth=240;innerHeight=240');
 assert.deepEqual(geometry(),[80,-30,90,60]);

 for(const [width,height,expected] of [
  [320,160,[40,20,20,40,40,20]],
  [160,480,[20,60,20,60,20,60]],
  [240,240,[30,30,30,30,30,30]],
 ]){
  evaluate(`innerWidth=${width};innerHeight=${height}`);
  for(const prefix of ['', 's', 'l', 'd']){
   for(const [index,unit] of ['vw','vh','vmin','vmax','vi','vb'].entries()){
    const expression=`12.5${prefix}${unit}`;
    evaluate(`viewport.style.left=${JSON.stringify(expression)}`);
    assert.equal(geometry()[0],expected[index],`${expression} at ${width}×${height}`);
   }
  }
 }

 for(const invalid of [
  '12.5dvw-extra', '12.5 svh', '12.5dsvw', '12.5lvmins',
  'calc(4px + 12.5dvw-extra)', 'min(4px, 12.5 svh)', 'clamp(1px, 12.5dsvw, 50px)',
 ]){
  evaluate(`viewport.style.left=${JSON.stringify(invalid)}`);
  assert.equal(geometry()[0],0,invalid);
 }
 evaluate("viewport.style.font='italic 5dvmin/8lvmax serif'");
 const typography=()=>Array.from(evaluate('[getComputedStyle(viewport).fontSize,getComputedStyle(viewport).lineHeight]'));
 assert.deepEqual(typography(),['12px','19.2px']);
 evaluate('innerWidth=400;innerHeight=200');
 assert.deepEqual(typography(),['10px','32px']);
}

{
 const host=vm.createContext({innerWidth:320,innerHeight:180});
 const evaluate=source=>vm.runInContext(source,host);
 evaluate(boot);
 host.__ls_initDom(`<body style="margin:0;width:100%;height:100%">
  <div id="front" style="position:absolute;left:10.5px;top:20.5px;width:40px;height:30px;z-index:2"></div>
  <div id="back" style="position:absolute;left:10.5px;top:20.5px;width:40px;height:30px;z-index:1"></div>
  <div id="passThrough" style="position:absolute;left:10.5px;top:20.5px;width:40px;height:30px;z-index:3;pointer-events:none"></div>
  <div id="clip" style="position:absolute;left:100px;top:20px;width:20px;height:20px;overflow:hidden">
   <div id="clipped" style="position:absolute;left:12px;top:0;width:30px;height:20px"></div>
  </div>
 </body>`);
 evaluate(`
  devicePixelRatio=2;
  const hitNames=(x,y)=>document.elementsFromPoint(x,y).map(node=>node.id||node.tagName);
 `);
 const hitNames=(x,y)=>Array.from(evaluate(`hitNames(${x},${y})`));
 assert.equal(evaluate('document.elementFromPoint(11,21)===document.querySelector("#front")'),true);
 assert.deepEqual(hitNames(11,21),['front','back','BODY','HTML']);
 assert.deepEqual(hitNames(10.25,21),['BODY','HTML']);
 evaluate('document.querySelector("#back").style.zIndex="4";');
 assert.deepEqual(hitNames(11,21),['back','front','BODY','HTML']);
 assert.equal(evaluate('document.elementFromPoint(11,21)===document.querySelector("#back")'),true);
 assert.deepEqual(hitNames(115,25),['clipped','clip','BODY','HTML']);
 assert.deepEqual(hitNames(123,25),['BODY','HTML']);
 assert.equal(evaluate('document.elementFromPoint(319,179)===document.body'),true);
 assert.deepEqual(hitNames(319,179),['BODY','HTML']);
 for(const [x,y] of [[-1,25],[25,-1],[320,25],[25,180]]){
  assert.equal(evaluate(`document.elementFromPoint(${x},${y})`),null);
  assert.deepEqual(hitNames(x,y),[]);
 }
 for(const method of ['elementFromPoint','elementsFromPoint']){
  assert.equal(evaluate(`document.${method}('11','21')${method==='elementFromPoint'?'':'[0]'}.id`),'back');
  for(const args of ['11','NaN,21','11,Infinity']){
   assert.throws(()=>evaluate(`document.${method}(${args})`),{name:'TypeError'});
  }
 }
}

console.log('DOM box dimensions, transformed rectangles, DOMRect types, dynamic styles, CSS calculations, hidden elements and point queries passed.');
