const assert = require('node:assert/strict');
const fs = require('node:fs');
const vm = require('node:vm');
const source = fs.readFileSync(require('node:path').join(__dirname,'../src/liveshell_web_boot.hpp'),'utf8').split('R"LSWEB(')[1].split(')LSWEB"')[0];
function host(decodeBitmap){
 const sizes=new Map([[1,[100,50]],[2,[20,10]]]), assets={'big':1,'small':2,'images/old.png':2},draws=[];let next=10;
 const c=vm.createContext({__ls_new:(w,h)=>{let id=next++;sizes.set(id,[w,h]);return id;},__ls_asset:n=>assets[n]||0,__ls_size:(h,w,ht)=>{if(w!==undefined)sizes.set(h,[w,ht]);return sizes.get(h);},__ls_color:x=>x,__ls_cmd:()=>({width:10}),__ls_draw:(...a)=>draws.push(a),__ls_pixels:()=>[],__ls_put:()=>{},__ls_decode_bitmap:decodeBitmap});
 vm.runInContext(source,c);return {c,draws,sizes,run:s=>vm.runInContext(s,c),tick:()=>c.__ls_tick(0)};
}
(async()=>{
 let h=host();h.c.__ls_configureImages('pages/main.html',[{name:'images/Large.PNG',asset:'big',width:1000,height:500}]);
 h.run(`var im=new Image(7,9),second=new Image(); im.src='../images/large.png?q=1#hi';second.src='../images/Large.PNG';var cv=document.createElement('canvas'),ctx=cv.getContext('2d');ctx.drawImage(im,0,0);`);
 assert.equal(h.draws.length,0);assert.equal(h.c.im.complete,false);assert.equal(h.c.im.src,'file:///wallpaper/images/large.png?q=1#hi');
 const decoded=h.c.im.decode();h.tick();await decoded;
 assert.equal(h.c.im.naturalWidth,1000);assert.equal(h.c.im.width,7);assert.equal(h.c.im.height,9);assert.equal(h.c.im.currentSrc,h.c.im.src);
 h.run(`im.width=99;im.height=77;ctx.drawImage(im,2,3);ctx.drawImage(im,100,50,200,100,4,5,6,7);`);
 assert.deepEqual(h.draws[0].slice(2,10),[0,0,100,50,2,3,1000,500]);
 assert.deepEqual(h.draws[1].slice(2,10),[10,5,20,10,4,5,6,7]);
 assert.deepEqual(h.sizes.get(1),[100,50]);assert.equal(h.c.second.width,1000);assert.equal(h.c.__ls_layers().length,0);
 h.run(`var order=[];addEventListener('load',()=>order.push('window'));document.addEventListener('DOMContentLoaded',()=>order.push('dom'));im.addEventListener('error',e=>order.push('error'));im.onload=()=>order.push('image');im.src='../images/Large.PNG';im.src='../missing.png';var failed=im.decode().then(()=>false,()=>true);__ls_ready({});__ls_ready({});`);
 assert.equal(h.c.im.naturalWidth,0);assert.equal(h.c.im.currentSrc,'');assert.equal(h.c.im.complete,false);assert.deepEqual(Array.from(h.c.order),['dom']);h.tick();assert.equal(await h.c.failed,true);
 assert.deepEqual(Array.from(h.c.order),['dom','error','window']);assert.equal(h.c.im.complete,true);assert.equal(h.c.im.naturalWidth,0);assert.throws(()=>h.run('ctx.drawImage(im,0,0)'),/broken image/);
 for(const src of ['../../private.png','https://example.com/a.png','file:///etc/passwd','%2e%2e/%2e%2e/secret.png','..%5csecret.png']){h.c.im.src=src;h.tick();assert.equal(h.c.im.naturalWidth,0);assert.equal(await h.c.im.decode().then(()=>false,()=>true),true);}
 h.c.im.src='../images/%4carge.PNG';h.tick();assert.equal(h.c.im.naturalWidth,1000);
 h.c.im.src='file:///wallpaper/images/Large.PNG';h.tick();assert.equal(h.c.im.naturalWidth,1000);
 assert.throws(()=>h.c.__ls_configureImages('../bad.html'),/entry/);
 const valid={name:'a.png',asset:'big',width:1000,height:500};
 for(const resources of [[{...valid,width:0}],[{...valid,height:16385}],[{...valid,name:'../a.png'}],[{...valid,name:'/a.png'}],[{...valid,asset:'absent'}],[valid,{...valid,name:'A.PNG'}],new Array(1025).fill(valid)])assert.throws(()=>h.c.__ls_configureImages('index.html',resources));
 h=host();h.c.__ls_configureImages('index.html',[]);h.run(`var log=[];__ls_initDom('<canvas id="matrix" width="640" height="360"></canvas><img id="sprite" src="images/old.png" width="4" height="5">');var sprite=document.getElementById('sprite');sprite.onload=()=>log.push('image');addEventListener('load',()=>log.push('window'));document.addEventListener('DOMContentLoaded',()=>log.push('dom'));__ls_ready({});`);
 assert.equal(h.c.document.images.length,1);assert.equal(h.c.document.querySelector('img'),h.c.sprite);assert.equal(h.c.document.querySelector('#sprite'),h.c.sprite);assert.equal(h.c.document.querySelectorAll('canvas').length,1);assert.equal(h.c.document.getElementById('matrix').width,640);assert.equal(h.c.document.getElementById('matrix').height,360);assert.equal(h.c.__ls_layers().length,1);
 h.tick();assert.deepEqual(Array.from(h.c.log),['dom','image','window']);assert.equal(h.c.sprite.width,4);assert.equal(h.c.sprite.naturalWidth,20);assert.equal(h.c.sprite instanceof h.c.HTMLImageElement,true);
 h.run(`var matrix=document.getElementById('matrix'),context=matrix.getContext('2d');context.fillStyle='green';context.fillText('hello',0,12);requestAnimationFrame(()=>context.drawImage(sprite,0,0));`);h.tick();assert.deepEqual(h.draws.at(-1).slice(2,10),[0,0,20,10,0,0,20,10]);
 h.run(`var standalone=document.createElement('img');standalone.src='images/old.png';var stale=standalone.decode().then(()=>false,()=>true);standalone.src='missing.png';`);h.tick();assert.equal(await h.c.stale,true);
 h.run(`var dynamic=document.createElement('img'),imageLoads=0;dynamic.onload=()=>imageLoads++;dynamic.setAttribute('SRC','images/old.png');`);
 assert.equal(h.c.dynamic.getAttribute('src'),'images/old.png');
 assert.equal(h.c.dynamic.complete,false);
 assert.equal(h.c.dynamic.src,'file:///wallpaper/images/old.png');
 h.tick();
 assert.equal(h.c.dynamic.naturalWidth,20);
 assert.equal(h.c.imageLoads,1);
 h.run(`dynamic.setAttribute('src','images/old.png');dynamic.removeAttribute('src');`);
 h.tick();
 assert.equal(h.c.dynamic.src,'');
 assert.equal(h.c.dynamic.naturalWidth,0);
 assert.equal(h.c.dynamic.complete,true);
 assert.equal(h.c.imageLoads,1);
 // Canvas source coordinates and destination defaults retain their prior behavior.
 h.run(`context.drawImage(matrix,1,2);`);assert.deepEqual(h.draws.at(-1).slice(2,10),[0,0,640,360,1,2,640,360]);
 assert.equal(h.draws.at(-1)[12],true);
 h.run(`context.imageSmoothingEnabled=false;context.save();context.imageSmoothingEnabled=true;context.restore();context.drawImage(matrix,0,0);`);
 assert.equal(h.draws.at(-1)[12],false);
 const decodedData=[];
 h=host(buffer=>{
  const bytes=Array.from(new Uint8Array(buffer));
  decodedData.push(bytes);
  if(bytes.join(',')==='251,255')return 1;
  if(bytes.join(',')==='0,255,43,35')return 2;
  return null;
 });
 h.c.__ls_configureImages('index.html',[]);
 h.run(`
  var inlineEvents=[];
  __ls_initDom('<img id="inline" src="data:image/png;base64,+%2F8%3D#ignored">');
  var inlineImage=document.getElementById('inline'),scriptImage=new Image();
  inlineImage.onload=()=>inlineEvents.push('html');
  scriptImage.onload=()=>inlineEvents.push('script');
  scriptImage.src='data:image/png,%00%FF+%23';
 `);
 const inlineImages=[h.c.inlineImage,h.c.scriptImage];
 const inlineReady=Promise.all(inlineImages.map(image=>image.decode()));
 assert.deepEqual(inlineImages.map(image=>[image.complete,image.naturalWidth,image.currentSrc]),[[false,0,''],[false,0,'']]);
 assert.deepEqual(decodedData,[]);
 h.tick();
 await inlineReady;
 assert.deepEqual(decodedData,[[251,255],[0,255,43,35]]);
 assert.deepEqual(Array.from(h.c.inlineEvents),['html','script']);
 assert.deepEqual(inlineImages.map(image=>[image.complete,image.naturalWidth,image.naturalHeight,image.currentSrc]),[
  [true,100,50,'data:image/png;base64,+%2F8%3D#ignored'],
  [true,20,10,'data:image/png,%00%FF+%23']
 ]);
 h.run(`
  scriptImage.src='data:image/png;base64,AA==';
  var staleData=scriptImage.decode();
  scriptImage.src='images/old.png';
 `);
 const staleDataRejected=assert.rejects(h.c.staleData,/source changed/);
 const replacementReady=h.c.scriptImage.decode();
 h.tick();
 await Promise.all([staleDataRejected,replacementReady]);
 assert.deepEqual(Array.from(h.c.inlineEvents),['html','script','script']);
 assert.equal(h.c.scriptImage.currentSrc,'file:///wallpaper/images/old.png');
 assert.equal(decodedData.length,2);
 h.run(`var inlineErrors=0;scriptImage.onerror=()=>inlineErrors++;`);
 for(const src of ['data:image/png;base64,@@@@','data:image/png;base64,%ZZ','data:text/plain;base64,+/8=','data:image/svg+xml,%00']){
  h.c.scriptImage.src=src;
  const rejected=assert.rejects(h.c.scriptImage.decode());
  h.tick();
  await rejected;
  assert.equal(h.c.scriptImage.complete,true);
  assert.equal(h.c.scriptImage.naturalWidth,0);
 }
 assert.equal(h.c.inlineErrors,4);
 assert.equal(decodedData.length,2);
 h.c.scriptImage.src='data:image/png;base64,AA==';
 const invalidBitmap=assert.rejects(h.c.scriptImage.decode());
 h.tick();
 await invalidBitmap;
 assert.deepEqual(decodedData.at(-1),[0]);
 assert.equal(h.c.inlineErrors,5);
 const beforeOversized=decodedData.length;
 h.c.scriptImage.src='data:image/png;base64,'+'A'.repeat(2*1024*1024);
 const tooLarge=assert.rejects(h.c.scriptImage.decode(),/exceeds image limit/);
 h.tick();
 await tooLarge;
 assert.equal(decodedData.length,beforeOversized);
 h=host();h.c.__ls_configureImages('pages/main.html',[{name:'images/pic%23#name.png',asset:'big',width:100,height:50},{name:'images/a&b.png',asset:'small',width:20,height:10}]);
 h.run(`__ls_initDom('<style>test{content:"<img id=ignored>"}</style><!--<canvas id=ignored>--><canvas id="c" width="100%" height="bad" data-label="a > b"></canvas><img id="a" src="../images/a&amp;b.png"><img id="p" src="../images/pic%2523%23name.png">');`);
 assert.equal(h.c.document.images.length,2);assert.equal(h.c.document.querySelectorAll('CANVAS').length,1);
 assert.equal(h.c.document.getElementById('c').width,300);assert.equal(h.c.document.getElementById('c').height,150);
 h.tick();assert.equal(h.c.document.getElementById('a').naturalWidth,20);assert.equal(h.c.document.getElementById('p').naturalWidth,100);
 h.run(`var empty=document.createElement('canvas');empty.width=0;`);assert.throws(()=>h.run(`document.getElementById('c').getContext('2d').drawImage(empty,0,0)`),e=>e.name==='InvalidStateError');
 h=host();
 h.c.__ls_configureImages('pages/main.html',[{name:'images/old.png',asset:'small',width:20,height:10}]);
 h.run(`__ls_initDom('<head><base href="../images/"></head><body><img id="base-relative" src="old.png"></body>')`);
 h.tick();
 assert.equal(h.c.document.baseURI,'file:///wallpaper/images/');
 assert.equal(h.c.document.getElementById('base-relative').naturalWidth,20);
 h=host();
 const pixels=new Map();
 h.c.__ls_pixels=(handle,x,y,width,height)=>{
  const [sourceWidth,sourceHeight]=h.sizes.get(handle);
  const source=pixels.get(handle);
  const result=new Uint8Array(width*height*4);
  if(!source)return result.buffer;
  for(let row=0;row<height;row++)for(let column=0;column<width;column++){
   const sx=x+column,sy=y+row;
   if(sx<0||sx>=sourceWidth||sy<0||sy>=sourceHeight)continue;
   const index=(sy*sourceWidth+sx)*4;
   result.set(source.subarray(index,index+4),(row*width+column)*4);
  }
  return result.buffer;
 };
 h.c.__ls_put=(handle,buffer)=>pixels.set(handle,new Uint8Array(buffer).slice());
 h.c.__ls_configureImages('index.html',[{name:'image.png',asset:'small',width:20,height:10}]);
 h.run(`
  var bitmapCanvas=document.createElement('canvas'),bitmapContext=bitmapCanvas.getContext('2d');
  bitmapCanvas.width=2;bitmapCanvas.height=2;
  var bitmapData=new ImageData(new Uint8ClampedArray([
   255,0,0,255, 0,255,0,255,
   0,0,255,255, 255,255,255,255
  ]),2,2);
  bitmapContext.putImageData(bitmapData,0,0);
  var bitmapImage=new Image();bitmapImage.src='image.png';
 `);
 const bitmapSize=bitmap=>[bitmap.width,bitmap.height];
 const bitmapPixels=bitmap=>Array.from(h.c.__ls_web_image_source(bitmap)[2]);
 await assert.rejects(h.run('createImageBitmap(bitmapImage)'),{name:'InvalidStateError'});
 await assert.rejects(h.run('createImageBitmap({})'),{name:'TypeError'});
 await assert.rejects(h.run(`createImageBitmap(bitmapCanvas,{imageOrientation:'invalid'})`),{name:'TypeError'});
 await assert.rejects(h.run('createImageBitmap(bitmapCanvas,0,0,0,1)'),{name:'RangeError'});
 await assert.rejects(h.run('createImageBitmap(bitmapCanvas,{resizeWidth:0})'),{name:'InvalidStateError'});
 h.tick();
 assert.deepEqual(bitmapSize(await h.run('createImageBitmap(bitmapImage)')),[20,10]);
 const pendingCanvasBitmap=h.run('createImageBitmap(bitmapCanvas)');
 h.run('bitmapData.data.fill(0);bitmapContext.putImageData(bitmapData,0,0)');
 const canvasBitmap=await pendingCanvasBitmap;
 assert.ok(canvasBitmap instanceof h.c.ImageBitmap);
 assert.deepEqual(bitmapSize(canvasBitmap),[2,2]);
 assert.deepEqual(bitmapPixels(canvasBitmap),[
  255,0,0,255, 0,255,0,255,
  0,0,255,255, 255,255,255,255
 ]);
 const flipped=await h.run(`createImageBitmap(new ImageData(new Uint8ClampedArray([
  255,0,0,255, 0,0,255,255
 ]),1,2),{imageOrientation:'flipY'})`);
 assert.deepEqual(bitmapPixels(flipped),[0,0,255,255,255,0,0,255]);
 const cropped=await h.c.createImageBitmap(canvasBitmap,2,2,-1,-1);
 assert.deepEqual(bitmapSize(cropped),[1,1]);
 assert.deepEqual(bitmapPixels(cropped),[255,255,255,255]);
 const padded=await h.c.createImageBitmap(canvasBitmap,-1,0,2,1);
 assert.deepEqual(bitmapPixels(padded),[0,0,0,0,255,0,0,255]);
 assert.deepEqual(bitmapSize(await h.c.createImageBitmap(canvasBitmap,0,0,2,1,{resizeWidth:6})),[6,3]);
 assert.deepEqual(bitmapSize(await h.c.createImageBitmap(canvasBitmap,0,0,2,1,{resizeHeight:2})),[4,2]);
 h.c.bitmapContext.drawImage(canvasBitmap,3,4);
 assert.deepEqual(h.draws.at(-1).slice(2,10),[0,0,2,2,3,4,2,2]);
 canvasBitmap.close();
 canvasBitmap.close();
 assert.deepEqual(bitmapSize(canvasBitmap),[0,0]);
 assert.equal(h.c.__ls_web_image_source(canvasBitmap),null);
 await assert.rejects(h.c.createImageBitmap(canvasBitmap),{name:'InvalidStateError'});
 assert.deepEqual(bitmapPixels(cropped),[255,255,255,255]);
 h.c.__ls_configureVideos('index.html',[{
  name:'video.mp4',width:2,height:1,videoWidth:2,videoHeight:1,fps:2,frameCount:2
 }]);
 h.c.__ls_video=(name,index,handle)=>{
  assert.equal(name,'video.mp4');
  pixels.set(handle,new Uint8Array([index,0,0,255,255,255,255,255]));
  return true;
 };
 h.run(`var bitmapVideo=document.createElement('video');bitmapVideo.src='video.mp4';`);
 await assert.rejects(h.run('createImageBitmap(bitmapVideo)'),{name:'InvalidStateError'});
 h.c.__ls_ready({});
 for(let i=0;i<16;i++){
  await Promise.resolve();
  if(!h.c.__ls_webStartupTask())break;
 }
 const videoBitmap=await h.run('createImageBitmap(bitmapVideo)');
 assert.deepEqual(bitmapSize(videoBitmap),[2,1]);
 h.run('bitmapVideo.currentTime=.5');
 const nextVideoBitmap=await h.run('createImageBitmap(bitmapVideo)');
 assert.deepEqual(bitmapPixels(nextVideoBitmap),[1,0,0,255,255,255,255,255]);
 assert.deepEqual(bitmapPixels(videoBitmap),[0,0,0,255,255,255,255,255]);
 h=host();
 h.run(`
  let updates=[];
  window.wallpaperPropertyListener={
   applyUserProperties(properties){updates.push(['user',this===wallpaperPropertyListener,Object.keys(properties),properties]);},
   applyGeneralProperties(properties){updates.push(['general',this===wallpaperPropertyListener,properties.fps,Object.keys(properties)]);},
   setPaused(paused){updates.push(['paused',this===wallpaperPropertyListener,paused,performance.now()]);}
  };
  document.addEventListener('DOMContentLoaded',()=>updates.push(['dom']));
  window.onload=()=>updates.push(['load']);
  setInterval(()=>updates.push(['interval',performance.now()]),10);
 `);
 const updates=()=>JSON.parse(h.run('JSON.stringify(updates)'));
 assert.throws(()=>h.c.__ls_ready({},0),/FPS/);
 h.c.__ls_ready({scene:{type:'combo',value:3},enabled:{type:'bool',value:'true',text:'Enabled'},effect:{type:'combo',value:2}},30);
 h.c.__ls_ready({enabled:{type:'bool',value:'false'}},60);
 h.c.__ls_webPlayback(false,30);
 assert.deepEqual(updates(),[
  ['user',true,['effect','enabled','scene'],{
   effect:{type:'combo',value:2},enabled:{type:'bool',value:true,text:'Enabled'},scene:{type:'combo',value:3}
  }],
  ['general',true,30,['fps']],['dom'],['load']
 ]);
 h.c.__ls_tick(10);
 h.run("setTimeout(()=>updates.push(['timeout',performance.now()]),10);requestAnimationFrame(ms=>updates.push(['frame',ms]))");
 h.c.__ls_webPlayback(true,45);
 h.c.__ls_webPlayback(true,45);
 h.c.__ls_tick(10_000);
 assert.equal(h.c.performance.now(),10);
 assert.deepEqual(updates().slice(4),[['interval',10],['general',true,45,['fps']],['paused',true,true,10]]);
 h.c.__ls_webPlayback(true,60);
 h.c.__ls_webPlayback(false,60);
 h.c.__ls_webPlayback(false,60);
 h.c.__ls_tick(20);
 assert.deepEqual(updates().slice(7),[['general',true,60,['fps']],['paused',true,false,10],['interval',20],['timeout',20],['frame',20]]);
 for(const fps of [NaN,Infinity,'30',30.5,0,61])assert.throws(()=>h.c.__ls_webPlayback(true,fps),/FPS/);
 assert.throws(()=>h.c.__ls_webPlayback(1,60),/boolean/);
 assert.equal(updates().length,12);
 h=host();
 h.run(`
  let startup=[];
  document.addEventListener('DOMContentLoaded',()=>{
   startup.push(['dom']);
   Promise.resolve().then(()=>{
    window.wallpaperPropertyListener={
     applyUserProperties(p){startup.push(['user',p.enabled.value]);},
     applyGeneralProperties({fps}){startup.push(['general',fps]);}
    };
   });
  });
 `);
 h.c.__ls_ready({enabled:{type:'bool',value:'true'}},30);
 h.c.__ls_webPlayback(true,48);
 await Promise.resolve();
 h.c.__ls_tick(100);
 assert.equal(h.run('JSON.stringify(startup)'),'[["dom"]]');
 h.c.__ls_webPlayback(false,48);
 h.c.__ls_tick(16);
 h.c.__ls_tick(32);
 assert.equal(h.run('JSON.stringify(startup)'),'[["dom"],["user",true],["general",48]]');
 h.c.__ls_webPlayback(false,40);
 h.c.__ls_tick(48);
 assert.equal(h.run('JSON.stringify(startup)'),'[["dom"],["user",true],["general",48],["general",40]]');
 h=host();
 h.run(`
  let general=[],pauses=0;
  window.wallpaperPropertyListener={
   applyGeneralProperties({fps}){general.push(fps);},
   setPaused(){if(++pauses===1)throw Error('pause failed');}
  };
 `);
 h.c.__ls_ready({});
 assert.throws(()=>h.c.__ls_webPlayback(true,1),/pause failed/);
 h.c.__ls_tick(10);
 assert.equal(h.c.performance.now(),10);
 h.c.__ls_webPlayback(true,1);
 h.c.__ls_tick(20);
 assert.equal(h.c.performance.now(),10);
 assert.equal(h.run('JSON.stringify([general,pauses])'),'[[30,1],2]');
 h=host();
 h.run(`
  let timeoutCalls=0,runs=0;
  const raw=setTimeout;
  window.setTimeout=(...args)=>{timeoutCalls++;return raw(...args);};
  const interval=setInterval(()=>runs++,5);
 `);
 h.c.__ls_tick(5);
 h.c.__ls_tick(10);
 assert.equal(h.run('JSON.stringify([timeoutCalls,runs])'),'[0,2]');
 h.run('clearInterval(interval)');
 h.c.__ls_tick(15);
 assert.equal(h.run('runs'),2);
 h=host();
 h.c.__ls_configureImages('index.html',[{name:'images/old.png',asset:'small',width:20,height:10}]);
 h.c.__ls_initDom(`<style>
  #viewport {position:absolute;left:30px;top:20px;width:50px;height:30px;overflow:hidden;
   transform-origin:top left;transform:translateX(12px)}
  #portal {position:absolute;left:10px;top:5px;width:20px;height:10px}
  #picture {position:absolute;left:5px;top:7px;width:10px;height:5px;object-fit:contain}
 </style><body><div id="viewport"><canvas id="portal" width="20" height="10"></canvas>
  <img id="picture" src="images/old.png"></div></body>`);
 h.c.__ls_ready({});
 h.tick();
 const placed=()=>JSON.parse(JSON.stringify(h.c.__ls_layers()));
 const [[,alpha,blend,box,matrix,clip],picture]=placed();
 assert.deepEqual([alpha,blend,box,matrix,clip],
  [1,'source-over',[40,25,20,10,1],[1,0,0,1,12,0],[42,20,92,20,92,50,42,50]]);
 assert.deepEqual(picture.slice(0,8),['dom-image',1,'source-over',2,20,10,'contain',[35,27,10,5]]);
 assert.deepEqual(picture.slice(9),[matrix,clip]);
 h.run("document.getElementById('viewport').style.transform='rotate(90deg)'");
 const rotated=placed();
 assert.deepEqual(rotated[0][4].map(value=>Math.round(value)||0),[0,1,-1,0,50,-10]);
 assert.deepEqual(rotated[0][5],rotated[1][10]);
 console.log('web image and playback host tests passed');
})().catch(error=>{console.error(error);process.exitCode=1;});
