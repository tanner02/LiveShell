'use strict';
const assert=require('node:assert/strict');
const fs=require('node:fs');
const path=require('node:path');
const vm=require('node:vm');
const boot=fs.readFileSync(path.join(__dirname,'../src/liveshell_web_boot.hpp'),'utf8')
 .split('R"LSWEB(')[1].split(')LSWEB"')[0];
const picture={id:'asset',width:200,height:100};
let count=0;
const context=vm.createContext({
 __ls_new:(width,height)=>({id:++count,width,height}),
 __ls_size:(handle,width,height)=>{
  if(width!==undefined)Object.assign(handle,{width,height});
  return [handle.width,handle.height];
 },
 __ls_asset:()=>picture
});
const run=source=>vm.runInContext(source,context);
const layers=()=>JSON.parse(JSON.stringify(context.__ls_layers()));
run(boot);
context.__ls_configureImages('index.html',[{name:'assets/wide.png',asset:'asset',width:400,height:200}]);
context.__ls_initDom(`<html><head><style>
 #stage{position:absolute;left:40px;top:20px;width:100px;height:60px}
 #picture,.tile{position:absolute;inset:0;width:100%;height:100%}
 #canvas{opacity:.8}
 video{position:fixed;left:0;top:100px;width:200px;height:60px;object-fit:cover}
 </style></head><body>
 <div id="stage"><div id="picture" data-scope></div><canvas id="canvas" class="tile" data-scope width="40" height="24"></canvas></div>
 <video id="media" poster="assets/wide.png"></video>
 </body></html>`);

const baseline=layers();
assert.deepEqual(baseline,[
 [{id:1,width:40,height:24},.8,'source-over'],
 ['video',1,'source-over',picture,400,200,'cover',[0,100,200,60],[0,1,1]]
]);
run(`
 const first=document.createElement('style');
 const text=document.createTextNode(
  "#picture[data-scope]{background:url('assets/wide.png') center fixed}"+
  "#canvas[data-scope]{opacity:.5;mix-blend-mode:multiply}"+
  "video#media{object-fit:contain;filter:hue-rotate(-30deg) saturate(1.4) brightness(.8)}");
 first.appendChild(text);
`);
assert.deepEqual(layers(),baseline);
run('document.head.appendChild(first)');
const live=layers();
assert.deepEqual(live,[
 ['css-image',1,'source-over',picture,[40,15,50,30,40,20,100,60]],
 [{id:1,width:40,height:24},.5,'multiply',[40,20,100,60,1]],
 ['video',1,'source-over',picture,400,200,'contain',[0,100,200,60],[-30,1.4,.8]]
]);
assert.equal(run("document.querySelector('#canvas[data-scope]').id"),'canvas');
run(`
 const clamped=document.createElement('style');
 clamped.textContent='#stage{overflow:hidden}#picture[data-scope]{left:-20px;width:80px}';
 document.head.appendChild(clamped);
`);
assert.deepEqual(layers()[0][4],[40,15,30,30,40,20,60,60]);
run('clamped.remove()');
assert.deepEqual(layers(),live);
run(`
 const hidden=document.createElement('style');
 hidden.textContent='#stage{display:none}';
 document.head.appendChild(hidden);
`);
assert.deepEqual(layers(),[live[2]]);
run('hidden.remove()');
assert.deepEqual(layers(),live);
run(`document.querySelector('#canvas').removeAttribute('data-scope')`);
assert.deepEqual(layers()[1],baseline[0]);
run(`document.querySelector('#canvas').setAttribute('data-scope','')`);
assert.deepEqual(layers(),live);

run(`
 const second=document.createElement('style');
 second.textContent='#canvas[data-scope]{opacity:.25}';
 document.head.appendChild(second);
`);
assert.equal(layers()[1][1],.25);
run('document.head.insertBefore(second,first)');
assert.equal(layers()[1][1],.5);
run("second.textContent='#canvas[data-scope]{opacity:.25 !important}'");
assert.equal(layers()[1][1],.25);
run("second.media='print'");
assert.equal(layers()[1][1],.5);
run("second.media='screen';second.type='text/plain'");
assert.equal(layers()[1][1],.5);
run("second.type='text/css';second.remove()");
assert.deepEqual(layers(),live);
run(`text.data="#picture[data-scope]{background:url('https://example.test/wide.png') center fixed}video{display:none}"`);
assert.deepEqual(layers(),[baseline[0]]);
run('first.remove()');
assert.deepEqual(layers(),baseline);
run(`
 const oversized=document.createElement('style');
 oversized.textContent='/*'+'x'.repeat(128*1024)+'*/#canvas{display:none}';
 document.head.appendChild(oversized);
 first.textContent='body{background-color:#123456}';
 document.head.appendChild(first);
`);
assert.deepEqual(layers(),baseline);
assert.equal(context.__ls_background(),'#123456');

run(`
 const computedCanvas=document.querySelector('#canvas');
 const canvasStyle=document.defaultView.getComputedStyle(computedCanvas);
 const computedSheet=document.createElement('style');
 computedSheet.textContent='#canvas[data-scope]{display:none;opacity:.35;mix-blend-mode:multiply}'+
  '.tile{opacity:.15}#canvas::before{content:"";width:7px}#canvas::after{content:"";width:9px}';
`);
assert.equal(run('document.defaultView===window && window.getComputedStyle===getComputedStyle'),true);
assert.equal(run('computedCanvas.ownerDocument === document && computedCanvas.isConnected'),true);
assert.equal(run("Number(canvasStyle.getPropertyValue('opacity'))"),.8);
assert.match(run("getComputedStyle(document.body).getPropertyValue('background-color')"),
 /^(?:#123456|rgb\(18,\s*52,\s*86\))$/);
run('document.head.appendChild(computedSheet)');
assert.equal(run('Number(canvasStyle.opacity)'),.35);
assert.equal(run('canvasStyle.display'),'none');
assert.equal(run('canvasStyle.mixBlendMode'),'multiply');
assert.equal(run("canvasStyle.getPropertyValue('mix-blend-mode')"),'multiply');
assert.equal(run(`Array.from({length:canvasStyle.length},(_,i)=>canvasStyle.item(i))
 .some((name,i)=>name==='opacity'&&canvasStyle[i]===name)`),true);
assert.equal(run("getComputedStyle(computedCanvas,'::before').width"),'7px');
assert.equal(run("getComputedStyle(computedCanvas,':after').width"),'9px');
assert.equal(run(`try{canvasStyle.setProperty('opacity','.05')}catch{}
 try{canvasStyle.opacity='.05'}catch{}
 try{canvasStyle.removeProperty('opacity')}catch{}
 Number(canvasStyle.opacity)`),.35);
assert.equal(run('computedCanvas.style.opacity || ""'),'');
run("computedCanvas.style.opacity='.6'");
assert.equal(run('Number(canvasStyle.opacity)'),.6);
run("computedSheet.textContent='.tile{opacity:.2 !important}'");
assert.equal(run('Number(canvasStyle.opacity)'),.2);
assert.notEqual(run('canvasStyle.display'),'none');
run("computedCanvas.style.setProperty('opacity','.7','important')");
assert.equal(run('Number(canvasStyle.opacity)'),.7);
run("computedCanvas.style.removeProperty('opacity');computedSheet.remove()");
assert.equal(run('Number(canvasStyle.opacity)'),.8);
run(`
 const detached=document.createElement('span'),detachedStyle=getComputedStyle(detached);
 document.body.style.color='rebeccapurple';
`);
assert.equal(run("!detached.isConnected && detachedStyle.length === 0 && detachedStyle.color === ''"),true);
run('document.body.appendChild(detached)');
assert.equal(run('detachedStyle.color'),'rgb(102, 51, 153)');
run("detached.setAttribute('style','color: #fff');detached.style.color='#000'");
assert.equal(run('detachedStyle.color'),'rgb(0, 0, 0)');
run("detached.setAttribute('style','color: #fff')");
assert.equal(run('detachedStyle.color'),'rgb(255, 255, 255)');
run('detached.remove()');
assert.equal(run('detachedStyle.length'),0);

const variables=vm.createContext({
 __ls_new:context.__ls_new,__ls_size:context.__ls_size,__ls_asset:context.__ls_asset
});
const variableRun=source=>vm.runInContext(source,variables);
variableRun(boot);
variables.__ls_initDom(`<html><head><style>
 :root{--Alpha:.4;--alpha:.8;--inherited:var(--Alpha);--a:var(--b);--b:var(--a);
  --color:rgb(12, 34, 56);--unused:var(--color, var(--unused));--literal:"var(--a)"}
 body{background-color:var(--unused, var(--color))}
 #variable-canvas{--Alpha:.6;opacity:var(--inherited);
  width:var(--missing, 20px);height:var(--a, var(--also-missing, 10px))}
 #shorthand-probe{--space:1px 2px 3px 4px;--border:2px solid #123456;--clip:hidden visible;
  margin-top:99px;margin:var(--space);margin-right:9px;margin-left:7px !important;
  padding:var(--space) !important;padding-bottom:99px;
  border:var(--border);inset:var(--missing, 5px);overflow:var(--clip)}
 </style></head><body><canvas id="variable-canvas" width="40" height="24"></canvas>
 <div id="shorthand-probe"></div></body></html>`);
variableRun(`
 const root=document.documentElement;
 const style=getComputedStyle(document.querySelector('#variable-canvas'));
`);
assert.equal(variableRun('Number(style.opacity)'),.4,'inherited variable resolves on the defining element');
assert.equal(variableRun("style.getPropertyValue('--Alpha').trim()"),'.6');
assert.equal(variableRun("style.getPropertyValue('--alpha').trim()"),'.8');
assert.equal(variableRun("style.getPropertyValue('--inherited').trim()"),'.4');
assert.equal(variableRun("style.getPropertyValue('--a')"),'');
assert.equal(variableRun("style.getPropertyValue('--unused')"),'','unused fallbacks still count toward cycles');
assert.equal(variableRun("style.getPropertyValue('--literal')"),'"var(--a)"');
assert.equal(variables.__ls_background(),'#0c2238');
assert.equal(variableRun('style.width'),'20px','missing variable uses its fallback');
assert.equal(variableRun('style.height'),'10px','cyclic variable uses its nested fallback');
assert.equal(variables.__ls_layers()[0][1],.4);
variableRun("root.style.setProperty('--Alpha','.25')");
assert.equal(variableRun("root.style.getPropertyValue('--Alpha')"),'.25');
assert.equal(variableRun('Number(style.opacity)'),.25,'root inline override updates existing computed style');
assert.equal(variableRun("style.getPropertyValue('--alpha').trim()"),'.8');
assert.equal(variables.__ls_layers()[0][1],.25);
variableRun("root.style.removeProperty('--Alpha')");
assert.equal(variableRun('Number(style.opacity)'),.4);
assert.equal(variables.__ls_layers()[0][1],.4);

variableRun(`
 const shorthandProbe=document.querySelector('#shorthand-probe');
 const shorthandStyle=getComputedStyle(shorthandProbe);
`);
const shorthandValues=(...names)=>Array.from(variableRun(
 `${JSON.stringify(names)}.map(name=>shorthandStyle.getPropertyValue(name))`));
assert.deepEqual(shorthandValues('margin-top','margin-right','margin-bottom','margin-left'),
 ['1px','9px','3px','7px'],'shorthand and longhands share the source order and priority of their declarations');
assert.deepEqual(shorthandValues('padding-top','padding-right','padding-bottom','padding-left'),
 ['1px','2px','3px','4px'],'important shorthand wins over a later normal longhand');
assert.deepEqual(shorthandValues('border-width','border-style'),['2px','solid']);
assert.match(shorthandValues('border-color')[0],/^(?:#123456|rgb\(18,\s*52,\s*86\))$/);
assert.deepEqual(shorthandValues('top','right','bottom','left'),['5px','5px','5px','5px']);
assert.deepEqual(shorthandValues('overflow-x','overflow-y'),['hidden','visible']);
variableRun(`
 shorthandProbe.style.setProperty('padding','var(--inline-space, 6px 7px 8px 9px)','important');
 shorthandProbe.style.setProperty('padding-left','10px','important');
`);
assert.deepEqual(shorthandValues('padding-top','padding-right','padding-bottom','padding-left'),
 ['6px','7px','8px','10px'],'inline setProperty resolves the shorthand alongside its longhand');
variableRun("shorthandProbe.style.setProperty('--inline-space','11px 12px 13px 14px')");
assert.deepEqual(shorthandValues('padding-top','padding-right','padding-bottom','padding-left'),
 ['11px','12px','13px','10px'],'inline custom property updates the existing computed style');

const grouped=vm.createContext({
 __ls_new:context.__ls_new,__ls_size:context.__ls_size,__ls_asset:context.__ls_asset
});
const groupRun=source=>vm.runInContext(source,grouped);
const groupLayers=()=>JSON.parse(JSON.stringify(grouped.__ls_layers()));
groupRun(boot);
grouped.__ls_configureImages('index.html',[{name:'assets/wide.png',asset:'asset',width:400,height:200}]);
grouped.__ls_initDom(`<html><head><style>
 #base{position:fixed;inset:0;background-image:url(assets/wide.png);background-position:center;
  background-repeat:no-repeat;background-size:cover}
 #group{position:fixed;inset:0;isolation:isolate;mix-blend-mode:multiply}
 #tile{position:absolute;left:20px;top:10px;width:70px;height:50px}
 </style></head><body><div id="base"></div><div id="group">
 <div id="tile"></div><canvas width="40" height="24"></canvas>
 </div></body></html>`);
const oldGroup=groupLayers();
assert.deepEqual(oldGroup.map(row=>row[0]),['image','group']);
assert.equal(oldGroup[1][3].length,1);
groupRun(`
 const live=document.createElement('style');
 live.textContent='#base{background:url(assets/wide.png) center/cover no-repeat}'+
  '#group,#tile{background:url(assets/wide.png) center/contain no-repeat}';
 document.head.appendChild(live);
`);
const currentGroup=groupLayers();
assert.deepEqual(currentGroup.map(row=>row[0]),['css-image','group']);
assert.equal(currentGroup[1][2],'multiply');
assert.deepEqual(currentGroup[1][3].map(row=>row[0]),['css-image','css-image',oldGroup[1][3][0][0]]);
groupRun(`live.textContent='#base{--paint:url(assets/wide.png) center/cover no-repeat;background:var(--paint)}'+
 '#group,#tile{background:url(assets/wide.png) center/contain no-repeat}';`);
assert.deepEqual(groupLayers(),currentGroup,'background shorthand resolves to the same cover image layer');
groupRun('live.remove()');
assert.deepEqual(groupLayers(),oldGroup);

const raster=vm.createContext({
 __ls_new:context.__ls_new,__ls_size:context.__ls_size,__ls_asset:context.__ls_asset
});
const rasterRun=source=>vm.runInContext(source,raster);
const rasterLayers=()=>raster.__ls_layers().filter(row=>row[0]==='css-image');
const rasterGeometry=()=>Array.from(rasterLayers(),row=>Array.from(row[4]));
rasterRun(boot);
raster.__ls_configureImages('index.html',[{name:'assets/wide.png',asset:'asset',width:400,height:200}]);
raster.__ls_initDom(`<html><head><style>
 #clip{position:absolute;left:100px;top:80px;width:80px;height:60px;overflow:hidden;
  transform-origin:top left}
 #raster{position:absolute;left:-10px;top:20px;width:100px;height:50px;
  transform-origin:right bottom}
 </style></head><body><div id="clip"><div id="raster"></div></div></body></html>`);
rasterRun(`
 const paint=document.createElement('style');
 paint.textContent='#raster{background:url(assets/wide.png) left top/100px 50px no-repeat}';
 document.head.appendChild(paint);
 const rasterStyle=document.getElementById('raster').style;
 const clipStyle=document.getElementById('clip').style;
`);
const untransformedRaster=[[20,0,160,80,100,100,80,40]];
assert.deepEqual(rasterGeometry(),untransformedRaster);
rasterRun("rasterStyle.transform='translate(20px,10px) scale(2,1)'");
assert.deepEqual(rasterGeometry(),[[90,0,80,60,100,110,80,30]],
 'translation after scaling around the bottom right keeps the source crop aligned');
rasterRun("rasterStyle.transform='scale(2,1) translate(20px,10px)'");
assert.deepEqual(rasterGeometry(),[[70,0,80,60,100,110,80,30]],
 'reversing the transform list scales the translation before clipping');
rasterRun("clipStyle.transform='translate(10px,5px) scale(2)'");
assert.deepEqual(rasterGeometry(),[[70,0,80,35,110,145,160,35]],
 'the ancestor transforms both the image and its overflow clip before viewport clipping');
rasterRun("clipStyle.removeProperty('transform');rasterStyle.transform='perspective(300px) rotateY(15deg)'");
assert.deepEqual(rasterGeometry(),untransformedRaster,
 'unsupported perspective preserves the untransformed raster crop');
assert.equal(rasterLayers()[0].length,5);

const rounded=values=>Array.from(values,value=>Math.round(value*1e6)/1e6+0);
const assertAffineRaster=(geometry,matrix,message)=>{
 const rows=rasterLayers();
 assert.equal(rows.length,1,message);
 assert.deepEqual(rounded(rows[0][4]),geometry,message);
 assert.deepEqual(rounded(rows[0][5]),matrix,message);
};
rasterRun("rasterStyle.transformOrigin='10px 0px';rasterStyle.transform='rotate(-90deg)'");
assertAffineRaster([0,0,61,100,90,100,30.5,50],[0,-1,1,0,0,200],
 'rotation uses the local origin and preserves the texture crop');
rasterRun("rasterStyle.transformOrigin='center';rasterStyle.transform='scaleX(-1)'");
assertAffineRaster([19,0,162,81,99.5,100,81,40.5],[-1,0,0,1,280,0],
 'reflection keeps the source coordinates in local order');
rasterRun("rasterStyle.removeProperty('transform-origin');rasterStyle.transform='skewX(45deg)'");
assertAffineRaster([38,0,162,81,109,100,81,40.5],[1,0,1,1,-150,0],
 'skew about the bottom right preserves local coordinates');
rasterRun("rasterStyle.transform='none';clipStyle.transform='rotate(45deg)'");
assertAffineRaster([18.585786,0,162.828427,81.414214,99.292893,100,81.414214,40.707107],
 [.707107,.707107,-.707107,.707107,85.857864,-47.279221],
 'a rotated ancestor moves the child image and crops it in the ancestor’s local space');
const rotatedClip=rounded(rasterLayers()[0][6]);
const rotatedClipCorners=[];
for(let i=0;i<rotatedClip.length;i+=2)rotatedClipCorners.push(rotatedClip.slice(i,i+2));
assert.deepEqual(rotatedClipCorners.sort((a,b)=>a[0]-b[0]),[
 [57.573593,122.426407],[100,80],[114.142136,178.994949],[156.568542,136.568542]
],'the rotated overflow clip uses the four transformed corners');

rasterRun("rasterStyle.transform='none';rasterStyle.position='fixed';clipStyle.transform='translate(0)'");
assert.deepEqual(rasterGeometry(),untransformedRaster,
 'an explicit identity transform establishes a containing block for the fixed child');
rasterRun("clipStyle.transform='scaleX(0)'");
assert.deepEqual(rasterGeometry(),[], 'a singular ancestor transform does not paint its background descendants');

const selectors=vm.createContext({__ls_new:context.__ls_new,__ls_size:context.__ls_size});
const selectorRun=source=>vm.runInContext(source,selectors);
selectorRun(boot);
selectors.__ls_initDom(`<html data-mode="glow, dim"><head><style>
 #selector-canvas{opacity:.8}
 :root[data-mode="GLOW, DIM" i] > body > #lead + canvas[data-key^="paint"],
 #selector-canvas[data-extra="test, case"]{opacity:.25}
 #selector-canvas[data-key$="-strong"]{opacity:.9!important}
 </style></head><body><div id="lead"></div><canvas id="selector-canvas" data-key="paint-main"></canvas></body></html>`);
selectorRun(`const target=document.querySelector('#selector-canvas'); const view=getComputedStyle(target);`);
assert.equal(selectors.__ls_layers()[0][1],.25);
assert.equal(selectorRun('view.opacity'),'0.25');
selectorRun("document.documentElement.setAttribute('data-mode','bright')");
assert.equal(selectors.__ls_layers()[0][1],.8);
selectorRun("target.setAttribute('data-extra','test, case')");
assert.equal(selectors.__ls_layers()[0][1],.25);
selectorRun("target.setAttribute('data-key','paint-strong')");
assert.equal(selectors.__ls_layers()[0][1],.9);

const structural=vm.createContext({__ls_new:context.__ls_new,__ls_size:context.__ls_size});
const structuralRun=source=>vm.runInContext(source,structural);
const structuralLayers=()=>Array.from(structural.__ls_layers(),row=>[row[1],row[2]]);
structuralRun(boot);
structural.__ls_initDom(`<html><head><style>
 #structural-row > canvas{width:32px;height:16px}
 canvas:first-child{opacity:.2}
 canvas:nth-child(2n){opacity:.4}
 canvas:last-child{opacity:.3}
 canvas:nth-child(2 of .eligible, #unused){mix-blend-mode:multiply}
 #structural-b{mix-blend-mode:screen}
 </style></head><body><section id="structural-row">
 <canvas class="eligible"></canvas>text<canvas id="structural-b" class="eligible"></canvas>
 <canvas></canvas>
 </section></body></html>`);
assert.deepEqual(structuralLayers(),[[.2,'source-over'],[.4,'multiply'],[.3,'source-over']],
 'authored structural rules match element siblings and use the most specific filter in the cascade');
structuralRun(`
 const row=document.getElementById('structural-row');
 const inserted=document.createElement('span');
 inserted.className='eligible';
 row.insertBefore(inserted,row.firstChild);
`);
assert.deepEqual(structuralLayers(),[[.4,'multiply'],[1,'screen'],[.3,'source-over']],
 'inserting an eligible element shifts both unfiltered and filtered positions');
structuralRun("inserted.className=''");
assert.deepEqual(structuralLayers(),[[.4,'source-over'],[1,'multiply'],[.3,'source-over']],
 'changing filter membership shifts the filtered positions');
structuralRun('row.appendChild(inserted)');
assert.deepEqual(structuralLayers(),[[.2,'source-over'],[.4,'multiply'],[1,'source-over']],
 'moving an element to the end changes the last child');
structuralRun('inserted.remove()');
assert.deepEqual(structuralLayers(),[[.2,'source-over'],[.4,'multiply'],[.3,'source-over']],
 'removing the last child restores the authored styles');

const mediaMarkup=`<html><head><style>
 #probe{opacity:.8;position:absolute;left:1px;top:2px;width:20px;height:10px}
 @media (max-width:320px) and (height:180px) {
  #probe{opacity:.4}
  @media (orientation:landscape) { #probe{left:12px} }
  @media (min-width:321px) { #probe{display:none} }
 }
 @media only screen and (min-width:1920px) and (max-height:1080px) {
  #probe{opacity:.6}
 }
 @media print, all and (width:320px) and (min-height:180px) { #probe{top:8px} }
 @media not print and (orientation:landscape) { #probe{width:30px} }
 @media print { #probe{display:none} }
 @media (orientation:portrait) { #probe{display:none} }
 @media (min-width:1%), not screen and (min-width:1px) { #probe{display:none} }
 @media not screen and (unknown-feature:1px) { #probe{display:none} }
 @media (max-width:320px) { #probe{opacity:.5} }
 @media (180px <= height < 1080px) and (resolution >= 96dpi) { #probe{height:14px} }
 </style>
 <style media="screen and (min-height:1080px)">#probe{height:20px}</style>
 <style media="print">#probe{display:none}</style>
 </head><body><canvas id="probe" width="40" height="24"></canvas></body></html>`;

for(const [width,height,expected] of [
 [320,180,[.5,'12px','8px','30px','14px']],
 [1920,1080,[.6,'1px','2px','30px','20px']]
]){
 const host=vm.createContext({
  innerWidth:width,innerHeight:height,
  __ls_new:context.__ls_new,__ls_size:context.__ls_size,__ls_asset:context.__ls_asset
 });
 const evaluate=source=>vm.runInContext(source,host);
 evaluate(boot);
 host.__ls_initDom(mediaMarkup);
 evaluate(`
  const probeStyle=getComputedStyle(document.querySelector('#probe'));
  const responsive=document.createElement('style');
  responsive.media='print, screen and (max-width:320px)';
  responsive.textContent='#probe{opacity:.25}';
 `);
 const actual=Array.from(evaluate(
  '[Number(probeStyle.opacity),probeStyle.left,probeStyle.top,probeStyle.width,probeStyle.height]'));
 assert.deepEqual(actual,expected,`computed @media cascade at ${width}x${height}`);
 const opacity=()=>host.__ls_layers()[0][1];
 assert.equal(opacity(),expected[0]);
 evaluate('document.head.appendChild(responsive)');
 assert.equal(opacity(),width===320?.25:expected[0]);
 evaluate("responsive.setAttribute('media','screen and (min-width:1920px)')");
 assert.equal(opacity(),width===1920?.25:expected[0]);
 evaluate("responsive.media='print'");
 assert.equal(opacity(),expected[0]);
 evaluate("responsive.removeAttribute('media')");
 assert.equal(opacity(),.25);
 evaluate('responsive.remove()');
 assert.equal(opacity(),expected[0]);

 const queries=[
  ['  SCREEN and ( MAX-WIDTH : 320PX )  ','screen and (max-width: 320px)',width===320],
  ['only screen and (min-width:1920px) and (max-height:1080px)',
   'only screen and (min-width: 1920px) and (max-height: 1080px)',width===1920],
  ['print, all and (width:320px) and (min-height:180px)',
   'print, all and (width: 320px) and (min-height: 180px)',width===320],
  ['not print and (orientation:landscape)','not print and (orientation: landscape)',true],
  ['(orientation:portrait)','(orientation: portrait)',false],
  ['( WIDTH>=320PX )','(width >= 320px)',true],
  ['(width > 320px)','(width > 320px)',width===1920],
  ['(20em <= width)','(20em <= width)',true],
  ['(width > 20rem)','(width > 20rem)',width===1920],
  ['(width < 100vw)','(width < 100vw)',false],
  ['(180px<=height<1080px)','(180px <= height < 1080px)',height===180],
  ['(1080px>=height>=180px)','(1080px >= height >= 180px)',true],
  ['(180px<height<=1080px)','(180px < height <= 1080px)',height===1080],
  ['(min-aspect-ratio:16/9)','(min-aspect-ratio: 16 / 9)',true],
  ['(aspect-ratio: 16 /\n 9)','(aspect-ratio: 16 / 9)',true],
  ['(aspect-ratio=16/9)','(aspect-ratio = 16 / 9)',true],
  ['(aspect-ratio = 2)','(aspect-ratio = 2 / 1)',false],
  ['(aspect-ratio < 2)','(aspect-ratio < 2 / 1)',true],
  ['(resolution>=96DPI)','(resolution >= 96dpi)',true],
  ['(resolution > 96dpi)','(resolution > 96dpi)',false],
  ['(resolution:1x)','(resolution: 1dppx)',true],
  ['(min-resolution:36dpcm)','(min-resolution: 36dpcm)',true],
  ['(180px <= height > 1080px)','not all',false],
  ['(min-width >= 320px)','not all',false],
  ['screen and (','not all',false]
 ];
 assert.equal(evaluate('window.matchMedia===matchMedia && document.defaultView.matchMedia===matchMedia'),true);
 for(const [query,media,matches] of queries){
  const result=evaluate(`matchMedia(${JSON.stringify(query)})`);
  assert.equal(result.media,media,query);
  assert.equal(result.matches,matches,`${query} at ${width}x${height}`);
 }
 evaluate(`
  const landscapeQuery='(orientation: landscape)';
  const landscape=matchMedia(landscapeQuery);
  const anotherLandscape=matchMedia(landscapeQuery);
  const changes=[];
  const listener=event=>changes.push(['listener',event.target===landscape]);
  landscape.addListener(listener);
  landscape.addEventListener('change',listener);
  landscape.onchange=event=>changes.push(['onchange',event.target===landscape]);
 `);
 assert.equal(evaluate('landscape instanceof MediaQueryList && landscape instanceof EventTarget'),true);
 assert.equal(evaluate('landscape!==anotherLandscape && anotherLandscape.onchange===null'),true);
 assert.equal(evaluate(`try{landscape.matches=false}catch{}
  try{landscape.media='print'}catch{}
  landscape.matches && landscape.media===landscapeQuery`),true);
 evaluate('document.head.appendChild(responsive); responsive.remove()');
 assert.equal(evaluate('changes.length'),0);
 evaluate(`anotherLandscape.dispatchEvent(new Event('change'));
  landscape.dispatchEvent(new Event('change'));
  landscape.removeListener(listener);
  landscape.dispatchEvent(new Event('change'));
  landscape.onchange=null;
  landscape.dispatchEvent(new Event('change'))`);
 assert.deepEqual(JSON.parse(evaluate('JSON.stringify(changes)')),[
  ['listener',true],['onchange',true],['onchange',true]
 ]);
 assert.deepEqual(JSON.parse(evaluate(`JSON.stringify((()=>{
  const event=new MediaQueryListEvent('change',{media:'screen',matches:true});
  try{event.matches=false}catch{}
  try{event.media='print'}catch{}
  return [event instanceof Event,event.type,event.media,event.matches];
 })())`)),[true,'change','screen',true]);
 assert.throws(()=>evaluate('new MediaQueryList()'),/Illegal constructor/);
 assert.throws(()=>evaluate('matchMedia()'),/Media query is required/);
 assert.equal(evaluate("matchMedia('screen and (invalid: yes), (orientation: landscape)').media"),
  'not all, (orientation: landscape)');
 assert.equal(evaluate(`devicePixelRatio=2;
  matchMedia('(1dppx < resolution <= 192dpi)').matches && !matchMedia('(resolution:1dppx)').matches`), true);
}
run(`
 const typography=document.createElement('style');
 typography.textContent="body{--type:italic 600 18px / 125% 'Family/A, B; C', monospace}"+
  "#canvas{font:var(--type);font-weight:700 !important;font:invalid}";
 document.head.appendChild(typography);
 const fontCanvas=document.getElementById('canvas');
 const typographyFields=()=>['fontStyle','fontWeight','fontSize','lineHeight','fontFamily']
  .map(key=>getComputedStyle(fontCanvas)[key]);
`);
const typography=()=>JSON.parse(run('JSON.stringify(typographyFields())'));
assert.deepEqual(typography(),['italic','700','18px','22.5px',"'Family/A, B; C', monospace"]);
run("fontCanvas.style.font='11px serif'");
assert.deepEqual(typography(),['normal','700','11px','normal','serif']);
run("fontCanvas.style.removeProperty('font')");
assert.deepEqual(typography(),['italic','700','18px','22.5px',"'Family/A, B; C', monospace"]);
run("fontCanvas.style.setProperty('font','var(--unknown, oblique 13px/1.1 sans-serif)','important')");
assert.deepEqual(typography(),['oblique','400','13px','1.1','sans-serif']);
run("fontCanvas.style.setProperty('font','initial','important')");
assert.deepEqual(typography(),['normal','400','16px','normal','serif']);
run(`
 document.documentElement.style.fontSize='1.25rem';
 const relativeParent=document.createElement('div');
 const relativeChild=document.createElement('div');
 const relativeGrandchild=document.createElement('div');
 relativeParent.style.fontSize='1.5rem';
 relativeChild.style.fontSize='80%';
 relativeGrandchild.style.fontSize='0.5em';
 document.body.appendChild(relativeParent);
 relativeParent.appendChild(relativeChild);
 relativeChild.appendChild(relativeGrandchild);
 const relativeTypographyFields=()=>[
  document.documentElement,relativeParent,relativeChild,relativeGrandchild
 ].map(element=>{
  const style=getComputedStyle(element);
  return [style.fontSize,style.lineHeight];
 });
`);
const relativeTypography=()=>JSON.parse(run('JSON.stringify(relativeTypographyFields())'));
run("relativeParent.style.lineHeight='125%'; relativeChild.style.font='80%/1.5em serif'");
assert.deepEqual(relativeTypography(),[
 ['20px','normal'],['30px','37.5px'],['24px','36px'],['12px','36px']
]);
run("relativeChild.style.removeProperty('line-height')");
assert.deepEqual(relativeTypography(),[
 ['20px','normal'],['30px','37.5px'],['24px','37.5px'],['12px','37.5px']
]);
run("relativeParent.style.lineHeight='1.25'");
assert.deepEqual(relativeTypography(),[
 ['20px','normal'],['30px','1.25'],['24px','1.25'],['12px','1.25']
]);
run("document.documentElement.style.fontSize='24px'; relativeParent.style.lineHeight='2rem'");
assert.deepEqual(relativeTypography(),[
 ['24px','normal'],['36px','48px'],['28.8px','48px'],['14.4px','48px']
]);
run(`
 const selectorSheet=document.createElement('style');
 selectorSheet.textContent=
  ':is(#absent, .selector-target){width:10px}'+
  '.selector-target:where(#selector-cascade, .missing){height:30px;margin-left:15px}'+
  '.selector-target:not(#absent, .missing){left:50px}'+
  '.selector-target:is(.selector-target, .active){right:70px}'+
  '.selector-target{height:40px}'+
  '.selector-target.active{width:20px;left:60px;right:80px;top:90px}'+
  '.selector-target:not(.missing, :unsupported){top:100px !important}'+
  '.selector-target:is(:unsupported, .selector-stage[data-active] > .selector-target){bottom:110px}';
 document.head.appendChild(selectorSheet);
 const selectorStage=document.createElement('section');
 selectorStage.className='selector-stage';
 const selectorCascade=document.createElement('div');
 selectorCascade.id='selector-cascade';
 selectorCascade.className='selector-target active';
 selectorStage.appendChild(selectorCascade);
 document.body.appendChild(selectorStage);
 const selectorStyle=getComputedStyle(selectorCascade);
`);
assert.deepEqual(JSON.parse(run(`JSON.stringify(['width','height','left','right','top','marginLeft']
 .map(property=>selectorStyle[property]))`)),['10px','40px','50px','80px','90px','15px']);
run("selectorStage.setAttribute('data-active','')");
assert.equal(run('selectorStyle.bottom'),'110px');
run("selectorStage.removeAttribute('data-active')");
assert.equal(run('selectorStyle.bottom'),'auto');
run(`
 const relationalSheet=document.createElement('style');
 relationalSheet.textContent=
  '.selector-target:has(> .trigger, > #unused){padding-left:10px}'+
  '.selector-target.active{padding-left:20px}'+
  '.selector-target:has(> .trigger, :unsupported){padding-left:30px!important}';
 document.head.appendChild(relationalSheet);
 const trigger=document.createElement('span');
 trigger.className='trigger';
`);
assert.equal(run('selectorStyle.paddingLeft'),'20px');
run('selectorCascade.appendChild(trigger)');
assert.equal(run('selectorStyle.paddingLeft'),'10px');
run("trigger.className=''");
assert.equal(run('selectorStyle.paddingLeft'),'20px');
run("trigger.className='trigger'");
assert.equal(run('selectorStyle.paddingLeft'),'10px');
run('trigger.remove()');
assert.equal(run('selectorStyle.paddingLeft'),'20px');
const supportsHost=vm.createContext({
 __ls_new:context.__ls_new,__ls_size:context.__ls_size,__ls_asset:context.__ls_asset
});
const supportsRun=source=>vm.runInContext(source,supportsHost);
supportsRun(boot);
assert.equal(supportsRun('window.CSS===CSS && document.defaultView.CSS===CSS'),true);
for(const [args,expected] of [
 [['display','block'],true],
 [['display','grid'],false],
 [['display','unknown'],false],
 [['unknown-property','block'],false],
 [['width','25%'],true],
 [['width','wide'],false],
 [['background-color','#123456'],true],
 [['display: block'],true],
 [['(display: block)'],true],
 [['selector(:scope > section:has(> canvas))'],true],
 [['selector(:unsupported)'],false],
 [['selector(section:has(> :unsupported))'],false],
 [['not (display: grid)'],true],
 [['(display: block) and (width: 25%)'],true],
 [['(display: grid) or selector(:scope > canvas)'],true],
 [['(display: grid) and (width: 25%)'],false],
 [['(display: grid) or selector(:unsupported)'],false],
 [['((display: grid) or (display: block)) and (width: 25%)'],true],
 [['(display: block) or (display: grid) and (width: 25%)'],false],
 [['not ((display: block) or (display: grid) and (width: 25%))'],false]
]){
 assert.equal(supportsRun(`CSS.supports(...${JSON.stringify(args)})`),expected,JSON.stringify(args));
}
supportsHost.__ls_initDom(`<html><head><style>
 #supported-canvas{opacity:.8}
 @supports (display: block) {
  #supported-canvas{opacity:.6}
  @supports selector(:scope > section:has(> canvas)) {
   #supported-canvas{opacity:.4}
  }
  @supports (display: grid) { #supported-canvas{display:none} }
 }
 @supports (display: grid) { #supported-canvas{display:none} }
 @supports (display: block) or (display: grid) and (width: 25%) {
  #supported-canvas{display:none}
 }
 </style></head><body><section><canvas id="supported-canvas"></canvas></section></body></html>`);
const supportedOpacity=()=>supportsHost.__ls_layers()[0]?.[1];
assert.equal(supportedOpacity(),.4);
supportsRun(`
 const conditional=document.createElement('style');
 conditional.textContent='@supports not (display: grid) { #supported-canvas{opacity:.25} }';
 document.head.appendChild(conditional);
`);
assert.equal(supportedOpacity(),.25);
supportsRun(`conditional.textContent='@supports selector(:unsupported) { #supported-canvas{display:none} }'`);
assert.equal(supportedOpacity(),.4);
supportsRun(`conditional.textContent='@supports (display: block) { #supported-canvas{opacity:.5} }'`);
assert.equal(supportedOpacity(),.5);
supportsRun('conditional.remove()');
assert.equal(supportedOpacity(),.4);
console.log('Web dynamic stylesheet host tests passed.');
