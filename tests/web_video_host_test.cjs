'use strict';
const assert=require('node:assert/strict');
const fs=require('node:fs');
const path=require('node:path');
const vm=require('node:vm');
const boot=fs.readFileSync(path.join(__dirname,'../src/liveshell_web_boot.hpp'),'utf8')
 .split('R"LSWEB(')[1].split(')LSWEB"')[0];

function harness(){
 const allocated=[],reads=[];
 const context=vm.createContext({
  __ls_new:(width,height)=>{
   const handle={id:allocated.length+1,width,height};
   allocated.push(handle);
   return handle;
  },
  __ls_size:(handle)=>[handle.width,handle.height],
  __ls_asset:name=>({name}),
  __ls_video:(name,index,handle)=>{reads.push([name,index,handle.id]);return true;}
 });
 const run=(source)=>vm.runInContext(source,context);
 run(boot);
 const layers=()=>JSON.parse(JSON.stringify(context.__ls_layers()));
 const startup=async()=>{
  for(let i=0;i<16;i++){
   await Promise.resolve();
   if(!context.__ls_webStartupTask())return;
  }
  throw new Error('Video startup tasks did not settle');
 };
 return {context,run,layers,startup,reads,allocated};
}

(async()=>{
 const {context,run,layers,startup,reads,allocated}=harness();
 const a={name:'media/A.mp4',width:4,height:2,videoWidth:1920,videoHeight:1080,fps:4,frameCount:8};
 const b={name:'media/b.mp4',width:2,height:2,videoWidth:600,videoHeight:600,fps:4,frameCount:4};
 context.__ls_configureVideos('index.html',[a,b]);
 assert.throws(()=>context.__ls_configureVideos('index.html',[a,{...a,name:'MEDIA/a.mp4'}]),/Duplicate wallpaper video/);
 context.__ls_configureImages('index.html',[{name:'media/poster.jpg',asset:'poster',width:4,height:2}]);
 context.__ls_initDom(`<html><head><style>
 #stage{position:fixed;inset:0;isolation:isolate}
 video{width:100%;height:100%;display:block;object-fit:cover}
 #tint{position:absolute;inset:0;mix-blend-mode:multiply;opacity:0}
 </style></head><body data-preview="false"><div id="stage">
 <video id="video" poster="media/poster.jpg" muted loop playsinline preload="auto"></video>
 <div id="tint"></div></div></body></html>`);
 run(`
  const video=document.getElementById('video'),tint=document.getElementById('tint'),notices=[];
  for(const name of ['loadedmetadata','loadeddata','canplay','canplaythrough','playing','pause','error'])
   video.addEventListener(name,()=>notices.push([name,video.currentSrc,video.readyState]));
  video.src='media/b.mp4'; const obsolete=video.play().catch(error=>error.name);
  video.src='media/a.mp4'; video.load(); const active=video.play();
 `);
 assert.equal(run('video instanceof HTMLVideoElement'),true);
 assert.equal(run('video.muted&&video.loop&&video.playsInline&&video.preload==="auto"'),true);
 assert.equal(run('document.body.dataset.preview'),'false');
 assert.equal(run('video.readyState'),0);
 assert.equal(allocated.length,0);
 assert.equal(layers()[0][3].name,'poster');
 assert.equal(await run('obsolete'),'AbortError');
 context.__ls_ready({});
 await startup();
 await run('active');
 assert.deepEqual(JSON.parse(run('JSON.stringify(notices)')),[
  ['loadedmetadata','file:///wallpaper/media/a.mp4',1],['loadeddata','file:///wallpaper/media/a.mp4',4],
  ['canplay','file:///wallpaper/media/a.mp4',4],['canplaythrough','file:///wallpaper/media/a.mp4',4],
  ['playing','file:///wallpaper/media/a.mp4',4]
 ]);
 assert.equal(run('video.duration'),2);
 assert.equal(run('video.videoWidth'),1920);
 assert.equal(run('video.videoHeight'),1080);
 assert.deepEqual(layers()[0],['video',1,'source-over',{id:1,width:4,height:2},1920,1080,'cover',[0,0,320,180],[0,1,1]]);
 assert.deepEqual(reads,[['media/A.mp4',0,1]]);
 layers();
 assert.equal(reads.length,1);
 context.__ls_tick(500);
 layers();
 assert.deepEqual(reads.at(-1),['media/A.mp4',2,1]);
 run("video.pause(); video.style.objectFit='contain'; video.style.filter='hue-rotate(60deg) saturate(140%) brightness(.8)'; tint.style.backgroundColor='rgb(128, 64, 255)'; tint.style.opacity=.5;");
 context.__ls_tick(1000);
 const paused=layers();
 assert.equal(reads.length,2);
 assert.equal(run('video.currentTime'),.5);
 assert.deepEqual(paused[0].slice(6),['contain',[0,0,320,180],[60,1.4,.8]]);
 assert.deepEqual(paused[1],['video-overlay',.5,'multiply',[0,0,320,180,[128,64,255,255]]]);
 const videoFilter=filter=>{
  run(`video.style.filter=${JSON.stringify(filter)}`);
  return layers()[0][8];
 };
 assert.deepEqual(videoFilter('brightness(.8) hue-rotate(60deg) saturate(140%)'),
  [[0,.8],[3,Math.PI/3],[6,1.4]]);
 assert.deepEqual(videoFilter('hue-rotate(.5turn) hue-rotate(200grad) hue-rotate(1rad)'),
  [[3,Math.PI],[3,200*(Math.PI/200)],[3,1]]);
 assert.deepEqual(videoFilter('contrast(50%) grayscale(2) invert() opacity(.25) sepia() brightness() saturate() hue-rotate()'),
  [[1,.5],[2,1],[4,1],[5,.25],[7,1],[0,1],[6,1],[3,0]]);
 assert.deepEqual(videoFilter('saturate(400%) brightness(5)'),[[6,4],[0,5]]);
 run("video.style.fontSize='20px';video.style.color='rgb(12, 34, 56)'");
 assert.deepEqual(videoFilter('contrast(.5) blur(0) blur(.5em) drop-shadow(-1ex 5vw 2px) blur(1pt) brightness(.5)'),
  [[1,.5],[8,0],[8,10],[9,2,-10,16,12,34,56,255],[8,96/72],[0,.5]]);
 assert.deepEqual(videoFilter('drop-shadow(currentColor 1px -2px) drop-shadow(2px 3px rgba(80, 90, 100, .5))'),
  [[9,0,1,-2,12,34,56,255],[9,0,2,3,80,90,100,127.5]]);
 assert.deepEqual(videoFilter('blur(200px) drop-shadow(512px -512px 200px red)'),
  [[8,128],[9,128,512,-512,255,0,0,255]]);
 const longFilter=spaces=>'sepia('+' '.repeat(spaces)+')';
 assert.deepEqual(videoFilter(longFilter(505)),[[7,1]]);
 for(const filter of ['none','contrast(.5) blur(-1px)','blur(1%)','blur(3)',
  'drop-shadow(1em 2em -1px) brightness(.5)','drop-shadow(513px 0)','drop-shadow(1px)',
  'drop-shadow(red 1px 2px blue)','blur(1px) url(#filter) drop-shadow(0 0)',
  'brightness(.5) url(#filter)','hue-rotate(45)','opacity(-1%)','contrast(1e999)',
  'invert() '.repeat(9).trim(),longFilter(506)]){
  assert.deepEqual(videoFilter(filter),[0,1,1],filter);
 }
 run("video.style.filter='hue-rotate(60deg) saturate(140%) brightness(.8)';video.style.objectFit='fill';video.playbackRate=2;const resumed=video.play();");
 await startup();
 await run('resumed');
 context.__ls_tick(1250);
 assert.equal(run('video.currentTime'),1);
 assert.equal(layers()[0][6],'stretch');
 assert.deepEqual(reads.at(-1),['media/A.mp4',4,1]);
 context.__ls_tick(1750);
 layers();
 assert.equal(run('video.currentTime'),0);
 assert.deepEqual(reads.at(-1),['media/A.mp4',0,1]);
 run("video.src='media/b.mp4'; const switched=video.play();");
 await startup();
 await run('switched');
 assert.equal(run('video.currentTime'),0);
 assert.equal(run('video.duration'),1);
 assert.equal(layers()[0][4],600);
 assert.deepEqual(reads.at(-1),['media/b.mp4',0,2]);
 assert.equal(allocated.length,2);
 run("video.src='https://example.test/outside.mp4'; const missing=video.play().catch(error=>error.name);");
 await startup();
 assert.equal(await run('missing'),'NotSupportedError');
 assert.equal(run('video.error.code'),4);
 assert.equal(layers()[0][3].name,'poster');
 assert.equal(reads.length,5);

 const upload=harness();
 upload.context.__ls_configureVideos('index.html',[a,{...b,width:a.width,height:a.height}]);
 upload.context.__ls_configureImages('index.html',[{name:'media/poster.jpg',asset:'poster',width:4,height:2}]);
 upload.context.__ls_initDom('<video id="upload" poster="media/poster.jpg"></video>');
 upload.run(`
  const video=document.getElementById('upload');
  const imageSource=()=>__ls_web_image_source(video);
  video.src='media/a.mp4';
 `);
 const imageSource=()=>upload.run('imageSource()');
 assert.equal(imageSource(),null);
 assert.equal(upload.layers()[0][3].name,'poster');
 assert.equal(upload.reads.length,0);
 upload.context.__ls_ready({});
 await upload.startup();
 const first=Array.from(imageSource());
 assert.deepEqual(first,[4,2,upload.allocated[0],true]);
 assert.strictEqual(first[2],upload.allocated[0]);
 assert.deepEqual(upload.reads,[['media/A.mp4',0,first[2].id]]);
 assert.strictEqual(imageSource()[2],first[2]);
 assert.equal(upload.reads.length,1);
 upload.run('video.currentTime=.75');
 assert.strictEqual(imageSource()[2],first[2]);
 assert.deepEqual(upload.reads.at(-1),['media/A.mp4',3,first[2].id]);
 upload.run('video.currentTime=0');
 assert.strictEqual(imageSource()[2],first[2]);
 assert.deepEqual(upload.reads.at(-1),['media/A.mp4',0,first[2].id]);
 upload.run("video.src='media/b.mp4'");
 assert.equal(imageSource(),null);
 await upload.startup();
 const replacement=Array.from(imageSource());
 assert.deepEqual([replacement[0],replacement[1],replacement[3]],[4,2,true]);
 assert.ok(upload.allocated.includes(replacement[2]));
 assert.deepEqual(upload.reads.at(-1),['media/b.mp4',0,replacement[2].id]);
 assert.equal(upload.reads.length,4);
 upload.context.__ls_video=()=>false;
 upload.run('video.currentTime=.25');
 assert.equal(imageSource(),null);
 assert.equal(upload.run('video.error.code'),3);
 assert.equal(upload.layers()[0][3].name,'poster');

 const image=harness();
 image.context.__ls_configureImages('index.html',[{name:'media/poster.jpg',asset:'poster',width:4,height:2}]);
 image.context.__ls_initDom(`<style>
 #picture{transform:translateX(5px);font-size:12px;color:blue;filter:drop-shadow(1em -1px) blur(2px)}
 </style><body><img id="picture" src="media/poster.jpg"></body>`);
 image.context.__ls_ready({});
 image.context.__ls_tick(0);
 const picture=image.layers().find(row=>row[0]==='dom-image');
 assert.deepEqual(picture[8],[[9,0,12,-1,0,0,255,255],[8,2]]);

 const original=process.env.LIVESHELL_WELCOME_HUB_SOURCE;
 if(original){
  const authored=harness(),html=fs.readFileSync(path.join(original,'index.html'),'utf8');
  const app=fs.readFileSync(path.join(original,'app.js'),'utf8');
  const asset=id=>'assets/welcome-hub-animated-background-'+id;
  authored.context.__ls_configureVideos('index.html',[
   {...a,name:asset('0')+'.mp4',fps:30,frameCount:151},
   {...a,name:asset('games-0')+'.mp4',fps:60,frameCount:750}
  ]);
  authored.context.__ls_configureImages('index.html',['0','games-0'].map(id=>({
   name:asset(id)+'-thumbnail.jpg',asset:id,width:1920,height:1080
  })));
  authored.context.__ls_initDom(html);
  for(const [,inline] of html.matchAll(/<script>([\s\S]*?)<\/script>/gi))authored.run(inline);
  authored.run(app);
  assert.equal(authored.run('ps5HubDiagnostics.background'),'0');
  assert.equal(authored.layers()[0][3].name,'0');
  authored.context.__ls_ready({background:{value:'games-0'},speed:{value:.5},fit:{value:'contain'}});
  await authored.startup();
  assert.deepEqual(JSON.parse(authored.run('JSON.stringify(ps5HubDiagnostics)')),
   {loaded:true,error:null,background:'games-0',width:1920,height:1080,duration:12.5});
  authored.layers();
  authored.context.__ls_tick(1000);
  authored.layers();
  assert.deepEqual(authored.reads.map(row=>row.slice(0,2)),[[asset('games-0')+'.mp4',0],[asset('games-0')+'.mp4',30]]);
  authored.context.__ls_webPlayback(true,30);
  authored.context.__ls_tick(2000);
  assert.equal(authored.run('document.querySelector("video").currentTime'),.5);
  authored.layers();
  assert.equal(authored.reads.length,2);
  authored.context.__ls_webPlayback(false,30);
  await authored.startup();
  authored.context.__ls_tick(1500);
  authored.layers();
  assert.deepEqual(authored.reads.at(-1).slice(0,2),[asset('games-0')+'.mp4',45]);
  authored.run(`wallpaperPropertyListener.applyUserProperties({
   speed:{value:0}, fit:{value:'fill'},hue:{value:-40},saturation:{value:1.4},brightness:{value:.8},
   customtint:{value:true}, tintcolor:{value:'0.5 0.25 1'},tintstrength:{value:.5}
  })`);
  const styled=authored.layers();
  assert.deepEqual(styled[0].slice(6),['stretch',[0,0,320,180],[-40,1.4,.8]]);
  assert.deepEqual(styled[1],['video-overlay',.5,'multiply',[0,0,320,180,[128,64,255,255]]]);
  authored.context.__ls_tick(2000);
  authored.layers();
  assert.equal(authored.reads.length,3);
  console.log('Unchanged Welcome Hub source passed video metadata, superseded source, pause/resume and CSS settings.');
 }
 console.log('Web local video host tests passed.');
})().catch(error=>{console.error(error);process.exitCode=1;});
