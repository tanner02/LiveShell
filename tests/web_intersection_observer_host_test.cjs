'use strict';
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const vm = require('node:vm');

const boot = fs.readFileSync(path.join(__dirname,'../src/liveshell_web_boot.hpp'),'utf8')
 .split('R"LSWEB(')[1].split(')LSWEB"')[0];
const context = vm.createContext({innerWidth:320,innerHeight:180});
const run = script => vm.runInContext(script,context);
const result = script => JSON.parse(run(`JSON.stringify(${script})`));
const drain = () => result('events.splice(0)');
const tick = at => context.__ls_tick(at);
run(boot);
context.__ls_initDom(`<body><div id="root" style="position:fixed;left:20px;top:20px;width:100px;height:80px;overflow:hidden">
 <div id="target" style="position:absolute;left:75px;top:10px;width:50px;height:20px"></div>
 </div><div id="zero" style="position:fixed;left:320px;top:20px;width:0;height:10px"></div></body>`);
run(`
 const root=document.getElementById('root'), target=document.getElementById('target'), zero=document.getElementById('zero');
 const events=[];
 const rect=r=>[r.x,r.y,r.width,r.height,r.left,r.top,r.right,r.bottom];
 const summary=e=>[e.target.id,e.time,e.isIntersecting,e.intersectionRatio,rect(e.boundingClientRect),rect(e.intersectionRect)];
 const watch=new IntersectionObserver(function(entries,owner){
  if(this!==watch||owner!==watch||!(entries[0] instanceof IntersectionObserverEntry))throw Error('incorrect observer callback');
  events.push(...entries.map(summary));
 },{threshold:[.75,0,.25]});
 watch.observe(target);
 const margin=new IntersectionObserver(()=>{}, {root,rootMargin:'0px 10%'});
 margin.observe(target);
 const documentWatch=new IntersectionObserver(()=>{}, {root:document,threshold:[]});
 documentWatch.observe(zero);
 const scroll=new IntersectionObserver(()=>{}, {scrollMargin:'0px 10px'});
 scroll.observe(target);
`);
assert.deepEqual(result('[watch.root,watch.rootMargin,watch.thresholds,margin.root===root,margin.rootMargin,documentWatch.thresholds]'),
 [null,'0px 0px 0px 0px',[0,.25,.75],true,'0px 10% 0px 10%',[0]]);
for(const code of ['new IntersectionObserver(null)','watch.observe({})','new IntersectionObserver(()=>{},{root:{}})',
 'new IntersectionObserver(()=>{},{rootMargin:"1em"})','new IntersectionObserver(()=>{},{threshold:1.01})'])
 assert.throws(()=>run(code));

tick(0);
assert.deepEqual(drain(),[],'sampling queues asynchronous delivery');
assert.deepEqual(result('margin.takeRecords().map(e=>[e.intersectionRatio,rect(e.rootBounds),rect(e.intersectionRect)])'),
 [[.7,[10,20,120,80,10,20,130,100],[95,30,35,20,95,30,130,50]]]);
assert.deepEqual(result('documentWatch.takeRecords().map(e=>[e.isIntersecting,e.intersectionRatio,rect(e.boundingClientRect)])'),
 [[true,1,[320,20,0,10,320,20,320,30]]]);
assert.deepEqual(result('scroll.takeRecords().map(e=>[e.intersectionRatio,e.rootBounds.width,e.intersectionRect.width,Object.isFrozen(e)])'),
 [[.7,320,35,true]],'scroll margins expand the scroll clip independently of rootBounds');
tick(1);
assert.deepEqual(drain(),[['target',0,true,.5,[95,30,50,20,95,30,145,50],[95,30,25,20,95,30,120,50]]]);
assert.deepEqual(result('margin.takeRecords()'),[]);
run('margin.disconnect(); documentWatch.disconnect(); scroll.disconnect();');

run('requestAnimationFrame(()=>{target.style.left="60px";});');
tick(16);
assert.deepEqual(drain(),[]);
context.__ls_webPlayback(true,30);
tick(20);
assert.deepEqual(drain(),[],'pausing defers pending callbacks');
context.__ls_webPlayback(false,30);
tick(32);
assert.deepEqual(drain().map(e=>e.slice(0,4)),[['target',16,true,.8]]);

run('target.style.left="100px";');
tick(48);tick(49);
assert.deepEqual(drain().map(e=>e.slice(0,4)),[['target',48,true,0]],'touching the clip edge counts as intersecting');
run('target.style.left="101px";');
tick(64);tick(65);
assert.deepEqual(drain().map(e=>e.slice(0,4)),[['target',64,false,0]],'the intersecting flag can change within a threshold bucket');
run('target.style.left="75px"; target.style.visibility="hidden";');
tick(80);tick(81);
assert.deepEqual(drain().map(e=>e.slice(0,4)),[['target',80,true,.5]],'intersection uses geometry regardless of visibility');
run('root.style.display="none";');
tick(96);tick(97);
assert.deepEqual(drain().map(e=>e.slice(0,4)),[['target',96,false,0]]);
run('watch.unobserve(target); root.style.display="block";');
tick(112);tick(113);
assert.deepEqual(drain(),[]);
assert.equal(context.__ls_hasRenderStartup(),false);

run(`const delayed=new IntersectionObserver(entries=>events.push(...entries.map(summary)),{delay:60});
 delayed.observe(target);`);
tick(120);tick(121);
assert.deepEqual(drain().map(e=>e.slice(0,4)),[['target',120,true,.5]]);
run('target.style.left="101px"');
tick(145);tick(146);
assert.deepEqual(drain(),[],'delay postpones geometry sampling');
tick(180);tick(181);
assert.deepEqual(drain().map(e=>e.slice(0,4)),[['target',180,false,0]]);
run('delayed.disconnect()');

run(`
 const turnedClip=document.createElement('div');
 turnedClip.setAttribute('style','position:fixed;left:330px;top:100px;width:40px;height:60px;overflow:hidden;transform-origin:left top;transform:matrix(0,-1,-1,0,0,0)');
 const movedTarget=document.createElement('div');
 movedTarget.id='movedTarget';
 movedTarget.setAttribute('style','position:absolute;left:30px;top:0;width:20px;height:30px;transform:translateY(-5px)');
 turnedClip.appendChild(movedTarget);
 document.body.appendChild(turnedClip);
 const transformedWatch=new IntersectionObserver(()=>{}, {threshold:[0,.25]});
 transformedWatch.observe(movedTarget);
 const transformedRecords=()=>transformedWatch.takeRecords().map(summary);
 const transformedRoot=new IntersectionObserver(()=>{}, {root:turnedClip,rootMargin:'0px 10%'});
 transformedRoot.observe(movedTarget);
`);
tick(200);
const transformedBounds=[305,50,30,20,305,50,335,70];
assert.deepEqual(result('rect(movedTarget.getBoundingClientRect())'),transformedBounds);
assert.deepEqual(result('transformedRecords()'),[
 ['movedTarget',200,true,.25,transformedBounds,[305,60,15,10,305,60,320,70]],
],'the viewport and transformed ancestor both clip the transformed target');
assert.deepEqual(result('transformedRoot.takeRecords().map(e=>[e.intersectionRatio,rect(e.rootBounds),rect(e.intersectionRect)])'),[
 [7/12,[270,56,60,48,270,56,330,104],[305,56,25,14,305,56,330,70]],
],'percentage root margins expand the local box before it is transformed');
run('transformedRoot.disconnect()');

run('movedTarget.style.left="40px"');
tick(216);
assert.deepEqual(result('transformedRecords()'),[
 ['movedTarget',216,true,0,[305,40,30,20,305,40,335,60],[305,60,15,0,305,60,320,60]],
],'touching the transformed clip edge counts as intersecting');
run('movedTarget.style.left="41px"');
tick(232);
assert.deepEqual(result('transformedRecords()').map(e=>e.slice(0,4)),[['movedTarget',232,false,0]]);

run(`
 transformedWatch.disconnect();
 const animationStyle=document.head.appendChild(document.createElement('style'));
 animationStyle.textContent='@keyframes enter { from { transform:translateX(0px); } to { transform:translateX(-80px); } }';
 const animated=document.body.appendChild(document.createElement('div'));
 animated.id='animated';
 animated.setAttribute('style','position:fixed;left:350px;top:20px;width:20px;height:10px;animation:enter 200ms linear forwards');
 const animatedWatch=new IntersectionObserver(()=>{}, {threshold:[.5,1]});
 animatedWatch.observe(animated);
`);
tick(240);
assert.deepEqual(result('animatedWatch.takeRecords().map(summary)')[0].slice(0,4),['animated',240,false,0]);
tick(340);
assert.deepEqual(result('animatedWatch.takeRecords().map(summary)'),[
 ['animated',340,true,.5,[310,20,20,10,310,20,330,30],[310,20,10,10,310,20,320,30]],
],'a sampled transform keyframe crosses the visibility threshold');
tick(440);
assert.deepEqual(result('animatedWatch.takeRecords().map(summary)')[0].slice(0,4),['animated',440,true,1]);

run(`
 const skewed=document.body.appendChild(document.createElement('div'));
 skewed.setAttribute('style','position:fixed;left:40px;top:40px;width:20px;height:20px;overflow:hidden;transform-origin:0 0;transform:matrix(1,0,1,1,0,0)');
 const skewedTarget=skewed.appendChild(document.createElement('div'));
 skewedTarget.id='skewedTarget';
 skewedTarget.setAttribute('style','position:absolute;left:16px;top:4px;width:20px;height:10px');
 const skewWatch=new IntersectionObserver(()=>{});
 skewWatch.observe(skewedTarget);
`);
tick(450);
assert.deepEqual(result('skewWatch.takeRecords().map(summary)'),[
 ['skewedTarget',450,true,14/30,[60,44,30,10,60,44,90,54],[60,44,14,10,60,44,74,54]],
],'overflow clips against the actual slanted edge before viewport projection');

console.log('Web IntersectionObserver geometry, asynchronous delivery and pause checks passed.');
