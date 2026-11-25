'use strict';
const fs=require('node:fs'),path=require('node:path'),vm=require('node:vm'),assert=require('node:assert/strict');
function boot(name,tag){const text=fs.readFileSync(path.join(__dirname,'../src/'+name),'utf8');return text.split('R"'+tag+'(')[1].split(')'+tag+'"')[0];}
const math=boot('liveshell_scenescript_math.hpp','LSMATH'),host=boot('liveshell_scenescript_boot.hpp','LSSCENE');
const timeline=boot('liveshell_timeline_boot.hpp','LSTIME');
const scene={width:100,height:50,clearcolor:[0,0,0,1]};
function object(node,parent=-1){return {node,id:100+node,name:'layer'+node,parent,origin:[20+node,10,0],scale:[1,1,1],angles:[0,0,0],visible:true,alpha:1,color:[1,.5,.25],size:[10,10],nativeLayer:node};}
function binding(node,property,overrides={}){return {node,owner:'layer',property,module:'test'+node+'.js',overrides};}
function create(objects,bindings,extra={},source=scene,permissions=[]){
 const context=vm.createContext({});vm.runInContext(math,context);vm.runInContext(timeline,context);vm.runInContext(host,context);
 vm.runInContext('__ls_scene_configure('+[source,{objects,bindings,users:[],userProperties:{},...extra},...permissions].map(value=>JSON.stringify(value)).join(',')+')',context);
 return {run:source=>vm.runInContext(source,context),snapshot:()=>JSON.parse(vm.runInContext('JSON.stringify(__ls_scene_values())',context))};
}
{
 const source={...scene,parallax:{amount:.5,delay:0,influence:.5},nodes:[{parallaxDepth:[1,2]},{}]};
 const permissions=Array(16).fill(false);
 permissions[3]=[];
 permissions[4]=true;
 permissions[15]=true;
 const objects=[object(0),object(1,0)];
 const bindings=[binding(0,'parallaxDepth',{offset:{user:'offset',value:0}})];
 assert.throws(()=>create(objects,bindings,{},source,permissions.slice(0,15)),/Invalid SceneScript target/);
 const x=create(objects,bindings,{userProperties:{offset:{type:'slider',value:-2}}},source,permissions);
 x.run(`
  const scriptProperties=createScriptProperties().addSlider({name:'offset',value:0,min:-10,max:10}).finish();
  let original;
  __ls_scene_add(0,{
   scriptProperties,
   init(value){original=thisLayer.parallaxDepth.copy();return value;},
   applyUserProperties(changed){thisLayer.parallaxDepth=original.add(changed.offset??scriptProperties.offset);},
   update(){return 1001;}
  });
  __ls_scene_init();
 `);
 assert.deepEqual(x.snapshot().objects.map(o=>o.parallaxDepth),[[-1,0],undefined]);
 x.run('__ls_scene_apply({offset:-3});__ls_scene_tick(.5);');
 assert.deepEqual(x.snapshot().objects.map(o=>o.parallaxDepth),[[-2,-1],undefined]);
 x.run("thisScene.getLayer('layer1').parallaxDepth.x=4;");
 assert.deepEqual(x.snapshot().objects.map(o=>o.parallaxDepth),[[-2,-1],[4,0]]);
}
{
 const gameAudio={...object(1),nativeLayer:-1,name:'ambient',soundVolume:.3};
 const ordinary={...object(2),nativeLayer:-1,name:'fake.mp3'};
 const x=create([object(0),gameAudio,ordinary],[binding(0,'alpha')]);
 x.run(`
  __ls_scene_add(0,{
   init(){
    shared.sound=thisScene.getLayer('ambient');
    if(shared.sound.volume!==.3||shared.sound.isPlaying())throw Error('Invalid initial sound state');
    if(typeof thisScene.getLayer('fake.mp3').isPlaying!=='undefined')throw Error('Ordinary layer treated as sound');
    shared.sound.volume=.8;
    shared.sound.play();
    shared.sound.pause();
    shared.sound.stop();
   },
   update(){return shared.sound.isPlaying()?1:shared.sound.volume;}
  });
  __ls_scene_init();__ls_scene_tick(.5);
 `);
 assert.throws(()=>x.run('shared.sound.volume=NaN'),/Invalid sound volume/);
 assert.equal(x.snapshot().objects[0].alpha,.8);
 assert.deepEqual(x.snapshot().warnings,['SceneScript sound playback is unavailable']);
}
{
 const objects=[{...object(0,2),nativeLayer:2},{...object(1),nativeLayer:-1},
  {...object(2),nativeLayer:0},object(3)];
 const x=create(objects,[binding(0,'origin'),binding(2,'alpha')],{},
  {...scene,layers:[{node:2},{node:-1},{node:0},{node:3}]});
 const names=()=>x.run('thisScene.enumerateLayers().map(layer=>layer.name).join(",")');
 assert.equal(names(),'layer2,layer1,layer0,layer3');
 assert.equal(x.run('thisScene.getLayerCount()'),4);
 assert.equal(x.run('thisScene.getLayer(0).id'),102);
 assert.equal(x.run('thisScene.getLayer(100).id'),100);
 assert.equal(x.run('thisScene.getLayerIndex("layer0")'),2);
 assert.equal(x.run('thisScene.getLayerIndex(thisScene.getLayerByID(102))'),0);
 assert.equal(x.run('thisScene.getLayerIndex("missing")'),-1);
 assert.equal(x.run('thisScene.getLayerIndex(0)'),-1);
 for(const expression of ['"missing",0','{},0','0,-1','0,1.5','0,NaN','0,Infinity','0,"2"']){
  assert.equal(x.run(`thisScene.sortLayer(${expression})`),false);
 }
 assert.equal(x.run('thisScene.sortLayer("layer2",0)'),true);
 x.run('thisScene.enumerateLayers().reverse()');
 assert.equal(names(),'layer2,layer1,layer0,layer3');
 assert.equal(x.snapshot().drawOrder,undefined);

 x.run(`
  __ls_scene_add(0,{init:()=>{shared.child=thisLayer;shared.sorted=thisScene.sortLayer(thisLayer,3);},
   update:value=>value.add(new Vec3(1,0,0))});
  __ls_scene_add(1,{update:value=>{shared.parent=thisLayer;return value-.25;}});
  __ls_scene_init();__ls_scene_tick(.5);
 `);
 assert.equal(x.run('shared.sorted'),true);
 assert.equal(names(),'layer2,layer1,layer3,layer0');
 assert.deepEqual(x.snapshot().drawOrder,[0,1,3,2]);
 assert.equal(x.run('shared.child===thisScene.getLayer(3)'),true);
 assert.equal(x.run('shared.child.getParent()===shared.parent'),true);
 assert.equal(x.run('shared.parent.getChildren()[0]===shared.child'),true);
 assert.equal(x.snapshot().objects[0].x,21);
 assert.equal(x.snapshot().objects[2].alpha,.75);
 assert.deepEqual(x.snapshot().objects.map(o=>[o.node,o.nativeLayer]),[[0,2],[1,-1],[2,0],[3,3]]);

 assert.equal(x.run('thisScene.sortLayer(0,1000)'),true);
 assert.equal(names(),'layer1,layer3,layer0,layer2');
 assert.deepEqual(x.snapshot().drawOrder,[3,1,2,0]);
 x.run('__ls_scene_values().drawOrder.reverse()');
 assert.deepEqual(x.snapshot().drawOrder,[3,1,2,0]);
 x.run('thisScene.sortLayer("layer2",0);thisScene.sortLayer("layer0",2)');
 assert.equal(names(),'layer2,layer1,layer0,layer3');
 assert.equal(x.snapshot().drawOrder,undefined);
 assert.equal(x.run('thisScene.sortLayer("layer1",0)'),true);
 assert.equal(x.run('thisScene.getLayerIndex("layer1")'),0);
 assert.equal(x.snapshot().drawOrder,undefined);
}
{
 const objects=[{...object(0),id:1,name:'shared'},{...object(1),id:1,name:'shared'},
  {...object(2),id:2,name:'1'}];
 const x=create(objects,[],{}, {...scene,layers:[{node:0},{node:1},{node:2}]});
 x.run('const [first,second,named]=thisScene.enumerateLayers()');
 assert.equal(x.run('thisScene.getLayer(1)===second'),true);
 assert.equal(x.run('thisScene.getLayer("1")===named'),true);
 assert.equal(x.run('thisScene.getLayerByID(1)===first'),true);
 assert.equal(x.run('thisScene.getLayerByID("1")===first'),true);
 assert.equal(x.run('thisScene.sortLayer(first,2);thisScene.getLayer("shared")===first'),true);
 assert.equal(x.run('first.name="renamed";thisScene.getLayer("shared")===second'),true);
 assert.equal(x.run('thisScene.getLayer("renamed")===first'),true);
 assert.equal(x.run('second.name=1;thisScene.getLayer("shared")===undefined'),true);
 assert.equal(x.run('named.name="elsewhere";thisScene.getLayer("1")===first'),true);
 assert.equal(x.run('first.name="shared";second.name="shared";thisScene.getLayer("shared")===first'),true);
 assert.equal(x.run('thisScene.getLayer(3)===undefined'),true);
 assert.equal(x.run('Object.keys(first).includes("name")'),true);
 assert.deepEqual(x.snapshot().drawOrder,[1,2,0]);
}
{
 const extra={userProperties:{enabled:{type:'bool',value:true}}};
 for(const [initFirst,expected] of [[false,'user0,user1,init0,init1'],[true,'init0,init1,user0,user1']]){
  const x=create([object(0),object(1)],[binding(0,'alpha'),binding(1,'alpha')],extra,scene,
   [false,false,false,[],initFirst]);
  x.run(`
   shared.calls=[];
   for(let i=0;i<2;i++)__ls_scene_add(i,{
    init:()=>{if(!engine.userProperties.enabled)throw Error('Missing initial user property');shared.calls.push('init'+i);},
    applyUserProperties:properties=>{shared.calls.push('user'+i);shared.enabled=properties.enabled;}
   });
   __ls_scene_init();
  `);
  assert.equal(x.run('shared.calls.join(",")'),expected);
  assert.equal(x.run('shared.enabled'),true);
  x.run('__ls_scene_apply({enabled:false})');
  assert.equal(x.run('shared.enabled'),false);
 }
}
{
 const x=create([{...object(0),alpha:.75},object(1),object(2)],
  [binding(0,'alpha'),binding(0,'origin'),binding(1,'alpha'),binding(2,'alpha')],
  {isolateCallbackErrors:true});
 x.run(`
  shared.calls={init:0,apply:0,update:0,sibling:0,other:0};
  __ls_scene_add(0,{
   init(){++shared.calls.init;return missingInitValue;},
   update(value){
    if(++shared.calls.update===1)return value-.25;
    throw new TypeError('bad update input');
   }
  });
  __ls_scene_add(1,{update:value=>{++shared.calls.sibling;return value.add(new Vec3(1,0,0));}});
  __ls_scene_add(2,{
   applyUserProperties(properties){
    ++shared.calls.apply;
    if(properties.invalid)throw new RangeError('bad user property');
   },
   update:value=>{++shared.calls.other;return value-.125;}
  });
  __ls_scene_add(3,{update(){throw new TypeError('bad update input');}});
  __ls_scene_init();
 `);
 assert.equal(x.snapshot().objects[0].alpha,.75);
 x.run('__ls_scene_apply({invalid:true});__ls_scene_tick(1)');
 assert.deepEqual(x.snapshot().objects.map(layer=>layer.alpha),[.5,.875,1]);
 x.run('__ls_scene_tick(2);__ls_scene_apply({invalid:false});__ls_scene_tick(3);__ls_scene_init()');
 assert.deepEqual(x.snapshot().objects.map(layer=>layer.alpha),[.5,.625,1]);
 assert.equal(x.snapshot().objects[0].x,23);
 assert.deepEqual(JSON.parse(x.run('JSON.stringify(shared.calls)')),
  {init:1,apply:2,update:2,sibling:3,other:3});
 const {warnings}=x.snapshot();
 assert.equal(warnings.length,1);
 assert.match(warnings[0],/\b4\b.*100\.alpha.*init.*ReferenceError/);
}
{
 for(const extra of [{},{isolateCallbackErrors:false}]){
  const x=create([object(0)],[binding(0,'alpha')],extra);
  x.run('__ls_scene_add(0,{update(){throw new TypeError("strict failure");}});__ls_scene_init()');
  assert.throws(()=>x.run('__ls_scene_tick(1)'),/Layer 100\.alpha update: TypeError: strict failure/);
  assert.deepEqual(x.snapshot().warnings,[]);
 }
 for(const [body,error] of [
  ['throw Error("ordinary failure")',/Layer 100\.alpha update: Error: ordinary failure/],
  ['return Promise.resolve(1)',/Asynchronous SceneScript callbacks/],
  ['return {get then(){throw TypeError("return validation failure");}}',/return validation failure/]
 ]){
  const x=create([object(0)],[binding(0,'alpha')],{isolateCallbackErrors:true});
  x.run(`__ls_scene_add(0,{update(){${body}}});__ls_scene_init()`);
  assert.throws(()=>x.run('__ls_scene_tick(1)'),error);
  assert.deepEqual(x.snapshot().warnings,[]);
 }
}
{
 const text={...object(0),nativeLayer:-1,scriptText:'Initial 文'};
 const ordinary={...object(1),nativeLayer:-1};
 const descriptors=[binding(0,'text')];
 const extra={userProperties:{label:{type:'text',value:'Bonjour é'}},users:[{
  node:0,owner:'layer',property:'text',setting:{value:'Fallback',user:'label'}
 }]};
 const schema25=[false,false,false,[],true];
 const x=create([text,ordinary],descriptors,extra,scene,schema25);
 const value=()=>x.run('thisScene.getLayer(0).text');
 assert.equal(value(),'Bonjour é');
 x.run(`
  __ls_scene_add(0,{init:value=>value+' 🙂',applyUserProperties:()=>{shared.last=thisLayer.text;},update:()=>42});
  __ls_scene_init();
 `);
 assert.equal(value(),'Bonjour é 🙂');
 assert.equal(x.run('shared.last'),'Bonjour é 🙂');
 x.run('__ls_scene_apply({label:"Salut é"})');
 assert.equal(x.run('shared.last'),'Salut é');
 x.run('__ls_scene_tick(1)');
 assert.equal(value(),'42');
 assert.equal(x.snapshot().objects[0].text,undefined);
 assert.throws(()=>x.run('thisScene.getLayer(0).text="🙂".repeat(257)'),/512 UTF-16/);
 assert.throws(()=>x.run('thisScene.getLayer(0).text=Infinity'),/Invalid text number/);
 assert.equal(x.run('thisScene.getLayer(1).text'),undefined);
 assert.throws(()=>x.run('thisScene.getLayer(1).text="Unrelated"'),/font-backed/);
 assert.throws(()=>create([text],descriptors),/font-backed/);
 assert.throws(()=>create([{...text,nativeLayer:0}],descriptors,{},
  {...scene,layers:[{node:0}]},schema25),/font-backed/);
}
{
 const records=[{...object(0),fontAsset:'fonts/base.ttf'},
  {...object(1),nativeLayer:-1,scriptText:'Script text',fontAsset:'fonts/logical.ttc'},
  {...object(2),nativeLayer:1}];
 const source={...scene,fonts:[{},{}],layers:[{node:0,font:0,text:'Rendered text'},{node:2}]};
 const fontAssets=[{name:'Fonts/Base.TTF',font:0},{name:'fonts/other/Switch Font.otf',font:1},
  {name:'fonts/logical.ttc',font:-1}];
 const schema29=[false,false,false,[],true,true];
 const x=create(records,[binding(0,'text')],{fontAssets},source,schema29);
 const fonts=()=>x.snapshot().objects.map(object=>object.font);
 assert.deepEqual(fonts(),[0,undefined,undefined]);
 assert.equal(x.run('thisScene.getLayer("layer0").font===engine.registerAsset("FONTS/BASE.TTF")'),true);
 assert.equal(x.run('thisScene.getLayer("layer1").font===engine.registerAsset("fonts/logical.ttc")'),true);
 assert.equal(x.run('Object.isFrozen(engine.registerAsset("fonts/base.ttf"))'),true);
 x.run(`
  __ls_scene_prepare(0);
  shared.switchFont=engine.registerAsset('fonts/other/Switch Font.otf');
  __ls_scene_add(0,{init:()=>{thisLayer.font=shared.switchFont;},update:()=>{
   thisScene.getLayer('layer1').font=shared.switchFont;
   return 'Updated text';
  }});
  __ls_scene_init();__ls_scene_tick(1);
 `);
 assert.deepEqual(fonts(),[1,undefined,undefined]);
 assert.equal(x.snapshot().objects[0].text,'Updated text');
 assert.equal(x.run('thisScene.getLayer("layer1").font===shared.switchFont'),true);
 assert.throws(()=>x.run('thisScene.getLayer("layer0").font={font:0}'),/registered SceneScript font asset/);
 assert.throws(()=>x.run('thisScene.getLayer("layer0").font=0'),/registered SceneScript font asset/);
 assert.throws(()=>x.run('thisScene.getLayer("layer2").font=shared.switchFont'),/requires a text layer/);
 x.run(`
  thisScene.getLayer('layer0').font=engine.registerAsset('fonts/logical.ttc');
  const missing=engine.registerAsset('fonts/Missing.ttf');
  thisScene.getLayer('layer0').font=missing;
  engine.registerAsset('fonts/Another Missing.ttf');
 `);
 assert.equal(x.run('missing'),undefined);
 assert.equal(x.run('thisScene.getLayer("layer0").font===shared.switchFont'),true);
 assert.deepEqual(fonts(),[1,undefined,undefined]);
 assert.deepEqual(x.snapshot().warnings,[
  'SceneScript font asset has no native atlas; retaining the current font',
  'SceneScript font asset is unavailable',
  'SceneScript font selection is unavailable; retaining the current font'
 ]);
 for(const name of ['../base.ttf','/fonts/base.ttf','fonts/../base.ttf','fonts/./base.ttf',
  'fonts\\base.ttf','fonts//base.ttf','fonts/ base.ttf','fonts/dir./base.ttf','fonts/aux.ttf',
  'fonts/base.png','fonts/base.ttf\n','fonts/%2e%2e/base.ttf',`fonts/${'A'.repeat(513)}.otf`,42]){
  assert.throws(()=>x.run(`engine.registerAsset(${JSON.stringify(name)})`),/Invalid SceneScript font asset name/);
 }
 assert.throws(()=>create(records,[],{fontAssets:[...fontAssets,{name:'fonts/base.ttf',font:1}]},source,schema29),/Duplicate/);
 for(const font of [-2,2,.5,'0']){
  assert.throws(()=>create([],[],{fontAssets:[{name:'fonts/invalid.ttf',font}]},source,schema29),/Invalid SceneScript font asset atlas/);
 }
 assert.throws(()=>create([],[],{fontAssets:fontAssets[0]},source,schema29),/catalogue/);
 assert.throws(()=>create([],[],{fontAssets:Array.from({length:257},(_,index)=>({name:`fonts/${index}.ttf`,font:-1}))},source,schema29),/catalogue/);
 assert.throws(()=>create([{...records[0],fontAsset:fontAssets[1].name}],[],{fontAssets},source,schema29),/does not match/);
 assert.throws(()=>create([{...records[0],fontAsset:'fonts/Missing.ttf'}],[],{fontAssets},source,schema29),/Unknown/);

 const noCatalogue=create([object(0)],[],{},source,schema29);
 assert.equal(noCatalogue.snapshot().objects[0].font,0);
 assert.equal(noCatalogue.run('thisScene.getLayer(0).font'),undefined);
 const unavailable=create([object(0)],[binding(0,'alpha')],{},source,schema29);
 unavailable.run(`
  __ls_scene_prepare(0);
  shared.unavailableAssets=[
   engine.registerAsset('models/coin_0.json'),
   engine.registerAsset('particles/coinget.json'),
   engine.registerAsset('MODELS/nested/Model.MDL'),
   engine.registerAsset('sounds/Coin Get.mp3'),
   engine.registerAsset('sounds/coin.wav')
  ];
  __ls_scene_add(0,{init:()=>{shared.initialized=true;},update:()=>.5});
  __ls_scene_init();__ls_scene_tick(1);
 `);
 assert.equal(unavailable.run('shared.unavailableAssets.every(asset=>asset===undefined)'),true);
 assert.equal(unavailable.run('shared.initialized'),true);
 assert.equal(unavailable.snapshot().objects[0].alpha,.5);
 assert.deepEqual(unavailable.snapshot().warnings,['SceneScript asset is unavailable']);
 for(const name of ['models/../coin.json','models//coin.json','models/coin.wav',
  'particles/./coinget.json','particles/aux.json','sounds/ coin.mp3','sounds/coin.json',
  'sounds/%2e%2e/coin.wav','sounds/coin.wav\n']){
  assert.throws(()=>unavailable.run(`engine.registerAsset(${JSON.stringify(name)})`),/Invalid SceneScript asset name/);
 }
 const legacy=create(records,[],{fontAssets},source,schema29.slice(0,-1));
 assert.equal(legacy.run('typeof engine.registerAsset'),'undefined');
 assert.equal(legacy.run('thisScene.getLayer("layer0").font=2;thisScene.getLayer("layer0").font'),2);
 assert.equal(legacy.snapshot().objects[0].font,undefined);
}
{
 const track={frames:[0,.125,.625,1],rate:2};
 const x=create([object(0),object(1),{...object(2),textureAnimation:track}], [binding(0,'alpha')], {}, scene,
  [false,false,false,[track,track]]);
 const frames=()=>x.snapshot().objects.map(o=>o.textureFrame);
 assert.deepEqual(frames(),[undefined,undefined,undefined]);
 x.run(`
  __ls_scene_add(0,{init:()=>{
   shared.texture=thisLayer.getTextureAnimation();
   shared.stable=shared.texture===thisScene.getLayer(0).getTextureAnimation();
  }});
  __ls_scene_init();
 `);
 assert.equal(x.run('shared.stable'),true);
 assert.equal(x.run('shared.texture.frameCount'),3);
 assert.equal(x.run('shared.texture.duration'),1);
 assert.equal(x.run('shared.texture.rate'),2);
 assert.equal(x.run('thisScene.getLayer(2).getTextureAnimation()'),undefined);
 assert.throws(()=>x.run('"use strict";shared.texture.duration=20'),/read only/);
 x.run('__ls_scene_tick(-.125)');
 assert.deepEqual(frames(),[2,undefined,undefined]);
 x.run('shared.other=thisScene.getLayer(1).getTextureAnimation();__ls_scene_tick(.25)');
 assert.equal(x.run('shared.other===shared.texture'),false);
 assert.deepEqual(frames(),[1,1,undefined]);
 x.run('shared.texture.rate=.25;__ls_scene_tick(.5)');
 assert.deepEqual(frames(),[1,0,undefined]);
 x.run('__ls_scene_tick(.75)');
 assert.deepEqual(frames(),[2,1,undefined]);
 x.run('shared.texture.pause();__ls_scene_tick(1)');
 assert.deepEqual(frames(),[2,0,undefined]);
 assert.equal(x.run('shared.texture.isPlaying()'),false);
 x.run('shared.texture.setFrame(1);__ls_scene_tick(2)');
 assert.deepEqual(frames(),[1,0,undefined]);
 x.run('shared.texture.play();__ls_scene_tick(4)');
 assert.deepEqual(frames(),[2,0,undefined]);
 assert.equal(x.run('shared.texture.isPlaying()'),true);
 x.run('shared.texture.stop();__ls_scene_tick(4.125)');
 assert.deepEqual(frames(),[0,1,undefined]);
 assert.equal(x.run('shared.texture.isPlaying()'),false);
 x.run('shared.texture.join()');
 assert.deepEqual(frames(),[1,1,undefined]);
 assert.equal(x.run('shared.texture.rate'),2);
 assert.equal(x.run('shared.texture.isPlaying()'),true);
 x.run('shared.texture.setFrame(999)');
 assert.equal(x.run('shared.texture.getFrame()'),2);
 x.run('shared.texture.setFrame(-5)');
 assert.equal(x.run('shared.texture.getFrame()'),0);
 assert.throws(()=>x.run('shared.texture.setFrame(Infinity)'),/Invalid texture animation frame/);
 assert.throws(()=>x.run('shared.texture.rate=NaN'),/Invalid texture animation rate/);
}
{
 const x=create([object(0),object(1)], [binding(0,'alpha')], {}, scene,
  [false,false,false,[{frames:[0,.25,.75,1],rate:1},{frames:[0,2],rate:0}]]);
 x.run(`
  __ls_scene_add(0,{
   init:()=>{shared.animation=thisLayer.getTextureAnimation();shared.animation.stop();},
   update:()=>{
    const animation=shared.animation;
    if(engine.runtime===.25)animation.play();
    if(animation.getFrame()===animation.frameCount-1)animation.pause();
   }
  });
  __ls_scene_init();
  shared.single=thisScene.getLayer(1).getTextureAnimation();
 `);
 assert.equal(x.snapshot().objects[0].textureFrame,0);
 assert.equal(x.run('shared.single.frameCount'),1);
 assert.equal(x.run('shared.single.getFrame()'),0);
 x.run('__ls_scene_tick(.25);__ls_scene_tick(.5)');
 assert.equal(x.snapshot().objects[0].textureFrame,1);
 x.run('__ls_scene_tick(1);__ls_scene_tick(7)');
 assert.equal(x.snapshot().objects[0].textureFrame,2);
 assert.equal(x.run('shared.animation.isPlaying()'),false);
}
{
 const x=create([object(0)],[binding(0,'alpha')]);
 x.run(`
  const {PLAYBACK_STOPPED,PLAYBACK_PLAYING,PLAYBACK_PAUSED}=MediaPlaybackEvent;
  let received=0;
  __ls_scene_add(0,{
   init:()=>.5,
   mediaPlaybackChanged:event=>{received++;thisLayer.alpha=event.state===PLAYBACK_PLAYING?1:0;}
  });
  __ls_scene_init();
  __ls_scene_tick(1);
 `);
 assert.equal(x.run('PLAYBACK_STOPPED'),0);
 assert.equal(x.run('PLAYBACK_PLAYING'),1);
 assert.equal(x.run('PLAYBACK_PAUSED'),2);
 assert.throws(()=>x.run('"use strict";MediaPlaybackEvent.PLAYBACK_STOPPED=10'),/read only/);
 assert.throws(()=>x.run('"use strict";globalThis.MediaPlaybackEvent={}'),/read only/);
 assert.equal(x.run('received'),0);
 assert.equal(x.snapshot().objects[0].alpha,.5);
}
{
 const x=create([object(0)],[binding(0,'origin')]);
 x.run('__ls_scene_prepare(0);__ls_scene_add(0,{init:v=>v.add(new Vec3(5,0,0)),update:v=>{v.x+=engine.frametime*10;return v;}});__ls_scene_init();__ls_scene_tick(0.5)');
 assert.equal(x.snapshot().objects[0].x,30);x.run('__ls_scene_tick(1)');assert.equal(x.snapshot().objects[0].x,35);
 assert.equal(x.run('engine.runtime'),1);assert.equal(x.run('engine.frametime'),.5);assert.equal(x.run('engine.canvasSize.x'),100);
 assert.equal(x.run('engine.isRunningInEditor()'),false);
}
{
 const x=create([object(0)],[binding(0,'origin')]);
 x.run('__ls_scene_prepare(0);__ls_scene_add(0,{update:v=>{v.x=99;thisLayer.alpha=.25;}});__ls_scene_init();__ls_scene_tick(1)');
 assert.equal(x.snapshot().objects[0].x,20);assert.equal(x.snapshot().objects[0].alpha,.25);
}
{
 const x=create([object(0)],[binding(0,'scale')]);
 x.run('__ls_scene_prepare(0);__ls_scene_add(0,{init:()=>2});__ls_scene_init()');
 assert.equal(x.snapshot().objects[0].scaleX,2);assert.equal(x.snapshot().objects[0].scaleY,2);
}
{
 const x=create([object(0)],[binding(0,'alpha',{speed:{value:2,user:'speed'}})],{userProperties:{speed:{type:'slider',value:4},toggle:{type:'bool',value:false}},users:[{node:0,owner:'layer',property:'visible',setting:{value:true,user:'toggle'}}]});
 x.run('__ls_scene_prepare(0);var props=createScriptProperties().addSlider({name:"speed",value:1}).addColor({name:"tint",value:".1 .2 .3"}).finish();__ls_scene_add(0,{scriptProperties:props,applyUserProperties:p=>{if(p.hasOwnProperty("toggle"))shared.toggled=p.toggle;},update:()=>props.speed});__ls_scene_init();__ls_scene_tick(0)');
 assert.equal(x.snapshot().objects[0].alpha,4);assert.equal(x.snapshot().objects[0].visible,false);assert.equal(x.run('shared.toggled'),false);assert.equal(x.run('props.tint.z'),.3);
 x.run('__ls_scene_apply({toggle:true})');assert.equal(x.snapshot().objects[0].visible,true);assert.equal(x.run('shared.toggled'),true);
}
{
 const a=object(0);a.angles=[0,0,90];
 const x=create([a],[],{users:[{node:0,owner:'layer',property:'angles',setting:{value:'0 0 1.570796',user:'absent'}}]});
 assert.equal(x.snapshot().objects[0].angle,90);
 const y=create([object(0)],[],{userProperties:{mode:{type:'combo',value:'2'}},users:[{node:0,owner:'layer',property:'visible',setting:{value:false,user:{name:'mode',condition:'value == 2'}}}]});
 assert.equal(y.snapshot().objects[0].visible,true);y.run('__ls_scene_apply({mode:"0"})');assert.equal(y.snapshot().objects[0].visible,false);
}
{
 const x=create([object(0),object(1,0)],[binding(0,'alpha'),binding(1,'alpha')]);
 x.run('__ls_scene_prepare(0);__ls_scene_add(0,{init:()=>{engine.setInterval(()=>{thisLayer.alpha+=1},100)}});__ls_scene_prepare(1);__ls_scene_add(1,{update:v=>v+.25});__ls_scene_init();__ls_scene_tick(.1)');
 assert.equal(x.snapshot().objects[0].alpha,2);assert.equal(x.snapshot().objects[1].alpha,1.25);
 x.run('__ls_scene_tick(10)');assert.equal(x.snapshot().objects[0].alpha,3);assert.equal(x.snapshot().objects[1].alpha,1.5);
 assert.equal(x.run('thisScene.getLayer("layer1").getParent().id'),100);
 assert.equal(x.run('thisScene.getLayerByID(101).id'),101);assert.equal(x.run('thisScene.getLayerCount()'),2);
 x.run('thisScene.getLayer(1).setParent(undefined,true)');assert.equal(x.snapshot().objects[1].parent,-1);assert.equal(x.snapshot().objects[1].x,41);
 x.run('thisScene.getLayer(1).setParent(thisScene.getLayer(0),true)');assert.equal(x.snapshot().objects[1].x,21);
 assert.throws(()=>x.run('thisScene.getLayer(0).setParent(thisScene.getLayer(1))'),/Cyclic/);
}
{
 const x=create([object(0)],[binding(0,'origin')]);x.run('__ls_scene_prepare(0);__ls_scene_add(0,{update:()=>new Vec3(Infinity,0,0)});__ls_scene_init()');
 x.run('__ls_scene_tick(1)');assert.equal(x.snapshot().objects[0].x,20);
 assert(x.snapshot().warnings.includes('Invalid SceneScript update results retain the previous property value'));
 x.run('__ls_scene_prepare(0);__ls_scene_add(0,{update:()=>new Vec3(23,24,0)});__ls_scene_tick(2)');assert.equal(x.snapshot().objects[0].x,23);
 const y=create([object(0)],[binding(0,'alpha')]);y.run('__ls_scene_prepare(0);__ls_scene_add(0,{update:()=>Promise.resolve(1)});__ls_scene_init()');
 assert.throws(()=>y.run('__ls_scene_tick(1)'),/Asynchronous/);
 const z=create([object(0)],[binding(0,'alpha')]);z.run('__ls_scene_prepare(0);__ls_scene_add(0,{init:()=>{engine.registerAudioBuffers(16);return 1},cursorClick:()=>{}});__ls_scene_init()');
 assert(z.snapshot().warnings.includes('Audio buffers currently contain silence'));assert(z.snapshot().warnings.includes('Pointer and key events are not connected'));
}
{
 const x=create([object(0)],[binding(0,'alpha')]);
 x.run(`
  shared.buffers={};
  shared.observed=[];
  __ls_scene_add(0,{
   init(){
    for(const resolution of [engine.AUDIO_RESOLUTION_16,engine.AUDIO_RESOLUTION_32])
     shared.buffers[resolution]=engine.registerAudioBuffers(resolution);
    engine.setInterval(()=>shared.observed.push(['timer',shared.buffers[16].left[0]]),100);
   },
   update(){shared.observed.push(['update',shared.buffers[16].left[0]]);}
  });
  __ls_scene_init();
  shared.original=[shared.buffers[16].left,shared.buffers[16].right,shared.buffers[16].average];
 `);
 const array=(resolution,channel)=>Array.from(x.run(`shared.buffers[${resolution}].${channel}`));
 const setSpectrum=samples=>x.run(`__ls_sceneAudioSpectrum(${JSON.stringify(samples)})`);
 for(const resolution of [16,32])
  for(const channel of ['left','right','average'])
   assert.deepEqual(array(resolution,channel),Array(resolution).fill(0));
 for(const resolution of ['undefined','0','17','"16"','NaN'])
  assert.throws(()=>x.run(`engine.registerAudioBuffers(${resolution})`),/Audio resolution/);

 const left=Array.from({length:64},(_,i)=>i/128);
 const right=Array.from({length:64},(_,i)=>1-i/256);
 const assertSpectrum=(resolution,flipped=false)=>{
  const width=64/resolution;
  const midpoint=i=>i*width+(width-1)/2;
  const expectedLeft=Array.from({length:resolution},(_,i)=>flipped?1-midpoint(i)/128:midpoint(i)/128);
  const expectedRight=Array.from({length:resolution},(_,i)=>flipped?midpoint(i)/256:1-midpoint(i)/256);
  assert.deepEqual(array(resolution,'left'),expectedLeft);
  assert.deepEqual(array(resolution,'right'),expectedRight);
  assert.deepEqual(array(resolution,'average'),expectedLeft.map((value,i)=>(value+expectedRight[i])/2));
 };
 setSpectrum([...left,...right]);
 x.run('__ls_scene_tick(.125)');
 x.run('shared.buffers[64]=engine.registerAudioBuffers(engine.AUDIO_RESOLUTION_64)');
 for(const resolution of [16,32,64])assertSpectrum(resolution);
 assert(!x.snapshot().warnings.includes('Audio buffers currently contain silence'));

 setSpectrum([...left,...right].map(value=>1-value));
 x.run('__ls_scene_tick(.25)');
 for(const resolution of [16,32,64])assertSpectrum(resolution,true);
 assert.equal(x.run(`engine.registerAudioBuffers(16)===shared.buffers[16] &&
  ['left','right','average'].every((channel,i)=>shared.buffers[16][channel]===shared.original[i])`),true);
 assert.deepEqual(JSON.parse(x.run('JSON.stringify(shared.observed)')),
  [['timer',3/256],['update',3/256],['timer',253/256],['update',253/256]]);
 for(const samples of [null,Array(127).fill(0),Array(129).fill(0)])
  assert.throws(()=>setSpectrum(samples),/Audio spectrum/);
 for(const invalid of ['"0.5"','null','-0.01','1.01','NaN','Infinity','undefined'])
  assert.throws(()=>x.run(`__ls_sceneAudioSpectrum([...Array(127).fill(0),${invalid}])`),/Audio spectrum/);
 x.run('__ls_scene_tick(.375)');
 for(const resolution of [16,32,64])assertSpectrum(resolution,true);
}
{
 const x=create([object(0)],[binding(0,'alpha')]);
 x.run('__ls_scene_prepare(0);__ls_scene_add(0,{init:()=>{shared.count=0;var stop;engine.setTimeout(()=>{stop();shared.count+=1;engine.setTimeout(()=>{shared.count+=100},0)},0);stop=engine.setTimeout(()=>{shared.count+=10},0)}});__ls_scene_init();__ls_scene_tick(0)');
 assert.equal(x.run('shared.count'),1);x.run('__ls_scene_tick(.1)');assert.equal(x.run('shared.count'),101);
 const fair=create([object(0)],[binding(0,'alpha')]);
 fair.run('__ls_scene_prepare(0);__ls_scene_add(0,{init:()=>{shared.calls=Array(65).fill(0);for(let i=0;i<65;i++)engine.setInterval(()=>{shared.calls[i]++},1)}});__ls_scene_init();__ls_scene_tick(.01);__ls_scene_tick(.02)');
 assert.equal(fair.run('shared.calls.reduce((a,b)=>a+b,0)'),128);assert.equal(fair.run('shared.calls.every(x=>x>=1)'),true);
 const async=create([object(0)],[binding(0,'alpha')]);
 async.run('__ls_scene_prepare(0);__ls_scene_add(0,{init:()=>{engine.setTimeout(()=>Promise.resolve(1),0)}});__ls_scene_init()');
 assert.throws(()=>async.run('__ls_scene_tick(0)'),/Asynchronous SceneScript timers/);
}
{
 const x=create([object(0)],[binding(0,'visible')]);
 x.run('__ls_scene_prepare(0);__ls_scene_add(0,{update:()=>{const camera=thisScene.getCameraTransforms();camera.eye=new Vec3(10,20,0);camera.center=new Vec3(10,20,-1);camera.up=new Vec3(-1,0,0);thisScene.setCameraTransforms(camera)}});__ls_scene_init();__ls_scene_tick(1)');
 assert.equal(x.snapshot().camera.x,10);assert.equal(x.snapshot().camera.y,20);assert.equal(x.snapshot().camera.angle,90);
 x.run('var cameraCopy=thisScene.getCameraTransforms();cameraCopy.eye.x=99');assert.equal(x.snapshot().camera.x,10);
 assert.throws(()=>x.run('thisScene.setCameraTransforms({eye:new Vec3(),center:new Vec3(1,0,-1),up:new Vec3(0,1,0)})'),/planar/);
 assert.equal(x.snapshot().camera.x,10);
}
const gradient={type:'gradientcolor',amount:1.5,hueSpeed:.1,oscillate:.2,opacity:.8,color1:[1,0,.2],color2:[0,0,1],axis:1,mask:4,blendMode:28};
const gradientScene={...scene,layers:[{effects:[{type:'opacity',alpha:.6},{type:'shine'},gradient]}]};
function effectBinding(property,effect=2){return {...binding(0,property),owner:'effect',effect};}
function gradientVisibility(setting,effect=2){return {node:0,owner:'effect',property:'visible',effect,setting};}
const visibilityPermission=[true,true,true];
{
 const source={...scene,layers:[
  {node:1,effects:[{type:'tint',color:[1,0,0],opacity:1}],effectSlots:[{effect:0,name:'Glow'}]},
  {node:0,effects:[{type:'shine'},{type:'opacity',alpha:.6},{type:'shine'}],
   effectSlots:[null,{effect:2,name:'Glow',visible:false},{effect:0,name:'Glow'},{effect:1}]},
 ]};
 const permissions=Array(13).fill(false);
 permissions[12]=true;
 const x=create([{...object(0),nativeLayer:1},{...object(1),nativeLayer:0}],[],{},source,permissions);
 x.run(`
  var owner=thisScene.getLayer('layer0'),other=thisScene.getLayer('layer1');
  var glow=owner.getEffect('Glow'),duplicate=owner.getEffect(2);
 `);
 assert.equal(x.run('owner.getEffectCount()'),4);
 assert.equal(x.run('other.getEffectCount()'),1);
 assert.equal(x.run('glow===owner.getEffect(1)&&glow===owner.getEffect("Glow")'),true);
 assert.equal(x.run('glow!==duplicate&&glow!==other.getEffect("Glow")'),true);
 for(const lookup of ['"missing"','"glow"','"1"','0','-1','1.5','4','NaN','null']){
  assert.equal(x.run(`owner.getEffect(${lookup})`),null);
 }
 assert.equal(x.run('glow.visible'),false);
 assert.equal(x.run('duplicate.visible&&owner.getEffect(3).visible&&other.getEffect("Glow").visible'),true);
 x.run('glow.visible=true;duplicate.visible=false;other.getEffect("Glow").visible=false');
 assert.equal(x.run('owner.getEffect("Glow").visible'),true);
 assert.equal(x.run('owner.getEffect(2).visible'),false);
 assert.deepEqual(x.snapshot().objects.map(o=>o.effectVisibility.filter(e=>!e.visible)),[
  [{effect:0,visible:false}],[{effect:0,visible:false,tint:{color:[1,0,0],alpha:1}}],
 ]);
 assert.equal(x.snapshot().objects[0].effectVisibility.find(e=>e.effect===2)?.visible,true);
 x.run(`
  var tint=other.getEffect('Glow').getMaterial(0);
  tint.color=new Vec3(0,.5,1);
  tint.alpha=.25;
 `);
 assert.equal(x.run('tint===other.getEffect(0).getMaterial(0)'),true);
 assert.equal(x.run('other.getEffect(0).getMaterial(1)'),null);
 assert.throws(()=>x.run('tint.alpha=1.5'),/Invalid Tint material value/);
 x.run('tint.alpha=NaN');
 assert.match(x.snapshot().warnings.join('; '),/Non-finite Tint alpha/);
 assert.deepEqual(x.snapshot().objects[1].effectVisibility,[
  {effect:0,visible:false,tint:{color:[0,.5,1],alpha:.25}},
 ]);
 const legacy=create([object(0)],[],{},source);
 assert.equal(legacy.snapshot().objects[0].effectVisibility,undefined);
}
{
 const source={...scene,layers:[
  {node:0,effects:[{type:'shine'},{type:'opacity',alpha:.5},{type:'shine'}],
   effectSlots:[null,{effect:2,name:'Glow',visible:false},{effect:0,name:'Other'}]},
 ]};
 const descriptor={node:0,owner:'effect',property:'effectVisible',effect:2};
 const permissions=Array(14).fill(false);
 permissions[12]=true;
 permissions[13]=true;
 const x=create([object(0)],[descriptor],{},source,permissions);
 x.run(`
  __ls_scene_add(0,{
   init(value){shared.initial=value;shared.effectHandle=thisObject===thisLayer.getEffect('Glow');
    thisObject.visible=true;},
   update(value){shared.current=value;return engine.runtime===1?0:!value;}
  });
  __ls_scene_init();
 `);
 assert.equal(x.run('shared.initial'),false);
 assert.equal(x.run('shared.effectHandle'),true);
 assert.equal(x.run('thisScene.getLayer(0).getEffect("Glow").visible'),true);
 x.run('__ls_scene_tick(1)');
 assert.equal(x.run('shared.current'),true);
 assert.match(x.snapshot().warnings.join('; '),/Invalid SceneScript update results/);
 assert.deepEqual(x.snapshot().objects[0].effectVisibility,[{effect:2,visible:true},{effect:0,visible:true}]);
 x.run('thisScene.getLayer(0).getEffect(1).visible=false;__ls_scene_tick(2)');
 assert.equal(x.run('shared.current'),false);
 assert.equal(x.snapshot().objects[0].effectVisibility[0].visible,true);
 x.run('__ls_scene_tick(3)');
 assert.equal(x.snapshot().objects[0].effectVisibility[0].visible,false);

 assert.throws(()=>create([object(0)],[descriptor],{},source,permissions.slice(0,-1)),/schema permission/);
 const unnamedPermissions=permissions.slice();
 unnamedPermissions[12]=false;
 assert.throws(()=>create([object(0)],[descriptor],{},source,unnamedPermissions),/schema permission/);
 assert.throws(()=>create([object(0)],[],{users:[descriptor]},source,permissions),/schema permission/);
 assert.throws(()=>create([object(0)],[{...descriptor,owner:'layer'}],{},source,permissions),/Invalid SceneScript target/);
 for(const effect of [1,-1,16,'2']){
  assert.throws(()=>create([object(0)],[{...descriptor,effect}],{},source,permissions),/live effect slot/);
 }
 const invalidInit=create([object(0)],[descriptor],{},source,permissions);
 assert.throws(()=>invalidInit.run('__ls_scene_add(0,{init:()=>1});__ls_scene_init()'),/Invalid effect visibility value/);
}
{
 const source={...scene,layers:[{node:0,effects:[
  {type:'shine'},{type:'tint',color:[1,0,0],opacity:1},{type:'waterripple'},
 ],effectSlots:[{effect:2,name:'Water'},{effect:0,name:'Shine'},null,{effect:1,visible:false}]}]};
 const tint={node:0,owner:'effect',effect:1,property:'effectVisible',setting:{value:false,user:'enabled'}};
 const ripple={...tint,effect:2,setting:{value:true,user:{name:'style',condition:'2'}}};
 const users=[tint,ripple];
 const userProperties={enabled:{type:'bool',value:true},style:{type:'combo',value:'0',options:[{value:0},{value:2},{value:'02'}]}};
 const permissions=Array(15).fill(false);
 for(const index of [12,13,14])permissions[index]=true;
 const x=create([object(0)],[binding(0,'alpha')],{users,userProperties},source,permissions);
 const visible=()=>x.snapshot().objects[0].effectVisibility.map(effect=>effect.visible);
 assert.deepEqual(visible(),[false,true,true]);
 x.run(`
  __ls_scene_add(0,{applyUserProperties(){
   shared.visibility=[thisLayer.getEffect('Water').visible,thisLayer.getEffect(3).visible].join(',');
  }});
  __ls_scene_init();
 `);
 assert.equal(x.run('shared.visibility'),'false,true');
 x.run('__ls_scene_apply({style:"unknown",enabled:1});__ls_scene_apply({unrelated:true})');
 assert.equal(x.run('shared.visibility'),'false,true');
 assert.deepEqual(visible(),[false,true,true]);
 x.run('__ls_scene_apply({style:2,enabled:false})');
 assert.equal(x.run('shared.visibility'),'true,false');
 assert.deepEqual(visible(),[true,true,false]);
 x.run('__ls_scene_apply({style:"02"})');
 assert.deepEqual(visible(),[true,true,false]);
 x.run('__ls_scene_apply({style:"0",enabled:true})');
 assert.deepEqual(visible(),[false,true,true]);

 for(const index of [12,13,14]){
  const disabled=permissions.slice();disabled[index]=false;
  assert.throws(()=>create([object(0)],[],{users,userProperties},source,disabled),/schema permission/);
 }
 const reject=(descriptor,declarations,reason)=>
  assert.throws(()=>create([object(0)],[],{users:[descriptor],userProperties:declarations},source,permissions),reason);
 reject({...tint,effect:0},userProperties,/Effect visibility user target requires/);
 reject({...tint,effect:3},userProperties,/live effect slot/);
 reject({...tint,setting:{...tint.setting,value:true}},userProperties,/saved slot visibility/);
 reject(tint,{enabled:{type:'bool',value:1}},/declared bool or canonical combo/);
 reject(tint,{},/declared bool or canonical combo/);
 for(const condition of ['02','3','value === 2']){
  reject({...ripple,setting:{value:true,user:{name:'style',condition}}},userProperties,/canonical combo/);
 }
 reject(ripple,{style:{...userProperties.style,value:'3'}},/canonical combo/);
 reject(ripple,{style:{...userProperties.style,value:'02'}},/canonical combo/);
}
{
 const source={...scene,layers:[{node:0,effects:[{type:'blur'}],
  effectSlots:[{effect:0,name:'Blur',visible:true}]}]};
 const users=[{node:0,owner:'effect',effect:0,property:'effectVisible',
  setting:{value:true,user:'blurEnabled'}}];
 const userProperties={blurEnabled:{type:'bool',value:false}};
 const permissions=Array(19).fill(false);
 for(const index of [12,13,14,18])permissions[index]=true;
 const objects=[object(0)],bindings=[binding(0,'alpha')],options={users,userProperties};
 assert.throws(()=>create(objects,bindings,options,source,permissions.slice(0,18)),
  /Blur visibility settings require source schema permission/);
 const x=create(objects,bindings,options,source,permissions);
 const visible=()=>x.snapshot().objects[0].effectVisibility[0].visible;
 assert.equal(visible(),false);
 x.run(`
  __ls_scene_add(0,{applyUserProperties(){shared.blurVisible=thisLayer.getEffect('Blur').visible;}});
  __ls_scene_init();
 `);
 assert.equal(x.run('shared.blurVisible'),false);
 x.run('__ls_scene_apply({blurEnabled:true})');
 assert.equal(visible(),true);
 assert.equal(x.run('shared.blurVisible'),true);
 x.run('__ls_scene_apply({blurEnabled:false})');
 assert.equal(visible(),false);
 assert.equal(x.run('shared.blurVisible'),false);
}
{
 const types=['foliagesway','waterflow','godrays'];
 const source={...scene,layers:[{node:0,
  effects:[...types.map(type=>({type})),{type:'waterflow'}],
  effectSlots:[{effect:2,name:'Rays'},{effect:3,name:'Uncontrolled Water'},null,
   {effect:0,name:'Foliage'},{effect:1,name:'Water',visible:false}],
 }]};
 const users=types.map((type,effect)=>({node:0,owner:'effect',effect,property:'effectVisible',
  setting:{value:effect!==1,user:type}}));
 const userProperties=Object.fromEntries(types.map((type,effect)=>[type,{type:'bool',value:effect!==1}]));
 const permissions=Array(20).fill(false);
 for(const index of [12,13,14,18,19])permissions[index]=true;
 const objects=[object(0)],bindings=[binding(0,'alpha')];
 for(const user of users){
  assert.throws(()=>create(objects,bindings,{users:[user],userProperties},source,permissions.slice(0,-1)),
   /visibility settings require source schema permission/);
 }
 const x=create(objects,bindings,{users,userProperties},source,permissions);
 x.run('__ls_scene_add(0,{});__ls_scene_init()');
 const visibility=()=>x.snapshot().objects[0].effectVisibility.map(({effect,visible})=>[effect,visible]);
 assert.deepEqual(visibility(),[[2,true],[3,true],[0,true],[1,false]]);
 x.run('__ls_scene_apply({waterflow:true})');
 assert.deepEqual(visibility(),[[2,true],[3,true],[0,true],[1,true]]);
 x.run('__ls_scene_apply({godrays:false})');
 assert.deepEqual(visibility(),[[2,false],[3,true],[0,true],[1,true]]);
 x.run('__ls_scene_apply({foliagesway:false,waterflow:false})');
 assert.deepEqual(visibility(),[[2,false],[3,true],[0,false],[1,false]]);
}
{
 const types=['sourceshader','shadergraph'];
 const source={...scene,layers:[{node:0,
  effects:types.map(type=>({type,program:0})),
  effectSlots:[{effect:1,name:'Graph',visible:false},{effect:0,name:'Source'}],
 }]};
 const users=types.map((type,effect)=>({node:0,owner:'effect',effect,property:'effectVisible',
  setting:{value:effect===0,user:type}}));
 const userProperties={sourceshader:{type:'bool',value:false},shadergraph:{type:'bool',value:true}};
 const permissions=Array(21).fill(false);
 for(const index of [12,13,14,20])permissions[index]=true;
 const objects=[object(0)],bindings=[binding(0,'alpha')];
 const legacyPermissions=permissions.slice(0,-1);
 legacyPermissions[19]=true;
 for(const user of users){
  assert.throws(()=>create(objects,bindings,{users:[user],userProperties},source,legacyPermissions),
   /visibility settings require source schema permission/);
 }
 const x=create(objects,bindings,{users,userProperties},source,permissions);
 x.run(`
  __ls_scene_add(0,{applyUserProperties(){
   shared.shaderVisibility=[thisLayer.getEffect('Graph').visible,thisLayer.getEffect('Source').visible].join(',');
  }});
  __ls_scene_init();
 `);
 const visibility=()=>x.snapshot().objects[0].effectVisibility;
 assert.deepEqual(visibility(),[{effect:1,visible:true},{effect:0,visible:false}]);
 assert.equal(x.run('shared.shaderVisibility'),'true,false');
 x.run('__ls_scene_apply({shadergraph:false})');
 assert.deepEqual(visibility(),[{effect:1,visible:false},{effect:0,visible:false}]);
 assert.equal(x.run('shared.shaderVisibility'),'false,false');
 x.run('__ls_scene_apply({sourceshader:true})');
 assert.deepEqual(visibility(),[{effect:1,visible:false},{effect:0,visible:true}]);
 assert.equal(x.run('shared.shaderVisibility'),'false,true');
}
for(const effect of [0,23]){
 const effects=Array.from({length:effect+1},()=>({type:'sourceshader',program:0}));
 const source={...scene,layers:[{node:0,effects,
  effectSlots:[{effect,name:'Highlights'}]}]};
 const permissions=Array(13).fill(true);permissions[3]=[];
 const materials=[{node:0,effect,pass:0,properties:[{name:'Gain',uniform:0,valueType:'float',initial:[.5]}]}];
 const x=create([object(0)],[],{materials},source,permissions);
 assert.deepEqual(x.snapshot().objects[0].shaderUniforms,[]);
 assert.equal(x.run('const m=thisScene.getLayer(0).getEffect("Highlights").getMaterial(0);m.Gain'),.5);
 x.run('m.Gain=.75');
 assert.deepEqual(x.snapshot().objects[0].shaderUniforms,[{effect,pass:0,uniform:0,value:[.75]}]);
 x.run('m.Gain=.5');
 assert.deepEqual(x.snapshot().objects[0].shaderUniforms,[]);
}
{
 const descriptors=['amount','hueSpeed','oscillate','opacity','color1','color2'].map(property=>effectBinding(property));
 const x=create([object(0),{...object(1),nativeLayer:-1}],[...descriptors,effectBinding('alpha',0)],{},gradientScene,[true,true]);
 const initial={effect:2,amount:1.5,hueSpeed:.1,oscillate:.2,opacity:.8,color1:[1,0,.2],color2:[0,0,1]};
 assert.deepEqual(x.snapshot().objects[0].effectGradients,[initial]);
 assert.deepEqual(x.snapshot().objects[1].effectGradients,[]);
 x.run(`
  __ls_scene_add(0,{init:v=>{shared.amount=v;return 100;},update:()=>['2',-1,101,Infinity,NaN][Math.round(engine.runtime)-1]});
  __ls_scene_add(1,{update:()=>1});
  __ls_scene_add(2,{update:()=>0});
  __ls_scene_add(3,{update:()=>engine.runtime===1?.4:1.001});
  __ls_scene_add(4,{init:v=>{shared.vector=v instanceof Vec3&&v.z===.2;return v.multiply(.5);},update:v=>{v.x=4;return v;}});
  __ls_scene_add(5,{update:()=>[[.25,.5,.75],[1,0],['1',0,0],[0,1,0,0],[1,NaN,0],Symbol()][Math.round(engine.runtime)-1]});
  __ls_scene_add(6,{update:()=>.25});
  __ls_scene_init();
 `);
 assert.equal(x.run('shared.amount'),1.5);
 assert.equal(x.run('shared.vector'),true);
 for(let frame=1;frame<=6;frame++)x.run(`__ls_scene_tick(${frame})`);
 const projected={...initial,amount:100,hueSpeed:1,oscillate:0,opacity:.4,color1:[.5,0,.1],color2:[.25,.5,.75]};
 assert.deepEqual(x.snapshot().objects[0].effectGradients,[projected]);
 assert.deepEqual(x.snapshot().objects[0].effectAlphas,[{effect:0,alpha:.25}]);
 assert(x.snapshot().warnings.includes('Invalid SceneScript update results retain the previous property value'));
 x.run('__ls_scene_values().objects[0].effectGradients[0].color1[0]=1');
 assert.deepEqual(x.snapshot().objects[0].effectGradients,[projected]);
}
{
 const users=[
  {...effectBinding('opacity'),setting:{value:.9,user:'strength'}},
  {...effectBinding('color1'),setting:{value:[1,1,1],user:'tint'}},
  {...effectBinding('hueSpeed'),setting:{value:.9,user:'absent'}}
 ];
 const x=create([object(0)],[effectBinding('opacity')],{users,userProperties:{strength:{type:'slider',value:.3},tint:{type:'color',value:[.2,.3,.4]}}},gradientScene,[true,true]);
 x.run('__ls_scene_add(0,{init:v=>{shared.first=v;}});__ls_scene_init()');
 assert.equal(x.run('shared.first'),.3);
 const controls=x.snapshot().objects[0].effectGradients[0];
 assert.equal(controls.opacity,.3);
 assert.deepEqual(controls.color1,[.2,.3,.4]);
 assert.equal(controls.hueSpeed,.1);
}
{
 const users=[gradientVisibility({value:false,user:{name:'mode',condition:'3'}})];
 const mode={type:'combo',value:'0',options:[{value:'0'},{value:3},{value:'4'}]};
 const x=create([object(0)],[effectBinding('amount')],{users,userProperties:{mode}},gradientScene,visibilityPermission);
 x.run('__ls_scene_add(0,{init:()=>2,update:v=>v+1});__ls_scene_init()');
 assert.equal(x.snapshot().objects[0].effectGradients[0].visible,false);
 for(const [token,visible,amount] of [['3',true,3],['4',false,4],['0',false,5]]){
  x.run(`__ls_scene_apply({mode:${JSON.stringify(token)}});__ls_scene_tick(${amount})`);
  assert.deepEqual(x.snapshot().objects[0].effectGradients,[{effect:2,amount,hueSpeed:.1,oscillate:.2,opacity:.8,color1:[1,0,.2],color2:[0,0,1],visible}]);
  assert.deepEqual(x.snapshot().objects[0].effectAlphas,[{effect:0,alpha:.6}]);
  assert.equal(x.snapshot().objects[0].visible,true);
 }
 const fallback=create([object(0)],[],{users:[gradientVisibility({value:true,user:{name:'mode',condition:'3'}})],userProperties:{mode}},gradientScene,visibilityPermission);
 assert.equal(fallback.snapshot().objects[0].effectGradients[0].visible,false);
 for(const token of ['03','3 ','5',{},null]){
  fallback.run(`__ls_scene_apply({mode:'4'});__ls_scene_apply({mode:${JSON.stringify(token)}})`);
  assert.equal(fallback.snapshot().objects[0].effectGradients[0].visible,true);
 }
 fallback.run('__ls_scene_apply({mode:3})');
 assert.equal(fallback.snapshot().objects[0].effectGradients[0].visible,true);
 const unrecognized='(globalThis.conditionRan=true, true)';
 for(const [userProperties,condition] of [
  [{},'3'],[{mode:{...mode,type:'text'}},'3'],[{mode:{...mode,options:undefined}},'3'],
  [{mode},'7'],[{mode:{...mode,options:[...mode.options,{value:unrecognized}]}},unrecognized],
 ]){
  const extra={users:[gradientVisibility({value:false,user:{name:'mode',condition}})],userProperties};
  const saved=create([object(0)],[],extra,gradientScene,visibilityPermission);
  assert.equal(saved.snapshot().objects[0].effectGradients[0].visible,false);
  assert.equal(saved.run('globalThis.conditionRan'),undefined);
 }
 const direct=create([object(0)],[],{
  users:[gradientVisibility({value:false,user:'toggle'})],userProperties:{toggle:{type:'bool',value:true}}
 },gradientScene,visibilityPermission);
 assert.equal(direct.snapshot().objects[0].effectGradients[0].visible,true);
 direct.run('__ls_scene_apply({toggle:"true"})');
 assert.equal(direct.snapshot().objects[0].effectGradients[0].visible,false);
}
{
 const savedFalse={...gradientScene,layers:[{effects:[{...gradient,visible:false}]}]};
 const malformed={...gradientScene,layers:[{effects:[{...gradient,visible:1}]}]};
 assert.equal(create([object(0)],[],{},gradientScene,visibilityPermission).snapshot().objects[0].effectGradients[0].visible,true);
 assert.equal(create([object(0)],[],{},savedFalse,visibilityPermission).snapshot().objects[0].effectGradients[0].visible,false);
 assert.equal(create([object(0)],[],{users:[gradientVisibility({value:'true'},0)]},savedFalse,visibilityPermission).snapshot().objects[0].effectGradients[0].visible,false);
 assert.throws(()=>create([object(0)],[],{},malformed,visibilityPermission),/Invalid Gradient Color visible/);
 assert.equal(Object.hasOwn(create([object(0)],[],{},savedFalse,[true,true]).snapshot().objects[0].effectGradients[0],'visible'),false);
 assert.throws(()=>create([object(0)],[],{users:[gradientVisibility({value:false})]},gradientScene,[true,true]),/schema permission/);
 assert.throws(()=>create([object(0)],[effectBinding('visible')],{},gradientScene,visibilityPermission),/Gradient Color control/);
 for(const effect of [0,1])assert.throws(()=>create([object(0)],[],{users:[gradientVisibility({value:false},effect)]},gradientScene,visibilityPermission),/Gradient Color control/);
}
{
 const legacy=create([object(0)],[effectBinding('alpha',0)],{},gradientScene,[true]);
 assert.equal(Object.hasOwn(legacy.snapshot().objects[0],'effectGradients'),false);
 assert.deepEqual(legacy.snapshot().objects[0].effectAlphas,[{effect:0,alpha:.6}]);
 assert.throws(()=>create([object(0)],[effectBinding('amount')],{},gradientScene,[true]),/schema permission/);
 assert.throws(()=>create([object(0)],[effectBinding('amount',1)],{},gradientScene,[true,true]),/Gradient Color control/);
 for(const property of ['visible','axis','mask','blendMode','Color1'])assert.throws(()=>create([object(0)],[effectBinding(property)],{},gradientScene,[true,true]),/Gradient Color control/);
 for(const effect of [-1,2.5,'2',24])assert.throws(()=>create([object(0)],[effectBinding('opacity',effect)],{},gradientScene,[true,true]),/Gradient Color control/);
 assert.throws(()=>create([object(0)],[effectBinding('alpha')],{},gradientScene,[true,true]),/unmasked opacity alpha/);
 const malformed={...gradientScene,layers:[{effects:[{...gradient,color1:[1,0]}]}]};
 assert.throws(()=>create([object(0)],[],{},malformed,[true,true]),/Invalid Gradient Color color1/);
 const many={...gradientScene,layers:[{effects:Array(25).fill(gradient)}]};
 assert.equal(create([object(0)],[],{},many,[true,true]).snapshot().objects[0].effectGradients.length,24);
}
{
 const source={...scene,layers:[{node:0,effects:[
  {type:'textureblend',multiply:1.5},{type:'opacity',alpha:.7},{type:'textureblend',multiply:.8},
 ]},{node:1,effects:[{type:'textureblend',multiply:.6}]}]};
 const permissions=[true,true,true,[],true,true,true];
 const multiply=effectBinding('multiply',2);
 const users=[{...multiply,setting:{value:.8,user:'level'}}];
 const userProperties={level:{type:'slider',value:.5}};
 const objects=[object(0),object(1)];
 const x=create(objects,[multiply],{users,userProperties},source,permissions);
 const amounts=()=>x.snapshot().objects.map(object=>object.blendMultipliers);
 assert.deepEqual(amounts(),[[{effect:2,multiply:.5}],[]]);
 x.run(`
  __ls_scene_add(0,{init:value=>value+.25,update:value=>shared.returnValue===undefined?value+.25:shared.returnValue});
  __ls_scene_init();
 `);
 assert.deepEqual(amounts(),[[{effect:2,multiply:.75}],[]]);
 x.run('__ls_scene_apply({ unrelated: 0 });__ls_scene_tick(.1);');
 assert.deepEqual(amounts(),[[{effect:2,multiply:1}],[]]);
 x.run('__ls_scene_apply({ level: 1.5 });');
 assert.deepEqual(amounts(),[[{effect:2,multiply:1.5}],[]]);
 for(const invalid of ['2.001','-1','NaN','Infinity','"1"','null','true','{}']){
  x.run(`shared.returnValue=${invalid};__ls_scene_tick(.2);__ls_scene_apply({level:${invalid}});`);
  assert.deepEqual(amounts(),[[{effect:2,multiply:1.5}],[]]);
 }
 assert(x.snapshot().warnings.includes('Invalid SceneScript update results retain the previous property value'));
 assert(x.snapshot().warnings.includes('Invalid Blend multiply user values retain the previous value'));
 x.run('shared.returnValue=2;__ls_scene_tick(.3);');
 assert.deepEqual(amounts(),[[{effect:2,multiply:2}],[]]);
 assert.deepEqual(x.snapshot().objects[0].effectAlphas,[{effect:1,alpha:.7}]);
 assert.throws(()=>create(objects,[multiply],{},source,permissions.slice(0,-1)),/schema permission/);
 assert.throws(()=>create(objects,[effectBinding('multiply',1)],{},source,permissions),/requires a texture Blend/);
 assert.throws(()=>create(objects,[],{users,userProperties:{level:{type:'bool',value:true}}},source,permissions),/declared slider/);
 assert.equal(create(objects,[],{},source,permissions.slice(0,-1)).snapshot().objects[0].blendMultipliers,undefined);
}
{
 const source={...scene,layers:[{node:0,effects:[{type:'opacity',alpha:.7},
  {type:'sourceshader',program:0},{type:'shadergraph',program:0}]},{node:1}]};
 const objects=[object(0),object(1)];
 const permissions=[true,true,true,[],true,true,true,true];
 const target=(valueType,initial,uniform=0,pass=0,effect=1)=>({...effectBinding('shaderUniform',effect),pass,uniform,valueType,initial});
 const descriptors=[target('float',[.25]),target('int',[-2],1),target('bool',[1],2),
  target('vec2',[1,2],3),target('vec3',[3,4,5],0,1,2),target('vec4',[6,7,8,9],47,7,2)];
 const x=create(objects,descriptors,{},source,permissions);
 const values=()=>x.snapshot().objects[0].shaderUniforms;
 assert.deepEqual(values(),descriptors.map(({effect,pass,uniform,initial})=>({effect,pass,uniform,value:initial})));
 assert.deepEqual(x.snapshot().objects[1].shaderUniforms,[]);
 assert.deepEqual(x.snapshot().objects[0].effectAlphas,[{effect:0,alpha:.7}]);
 x.run(`
  const types=['number','number','boolean',Vec2,Vec3,Vec4];
  const updates=[value=>-value,value=>value*2,value=>!value,value=>value.add(2),
   value=>[value.x,value.y,value.z+1],value=>{value.w-=1;return value;}];
  for(let index=0;index<types.length;index++){
   __ls_scene_add(index,{
    init:value=>{
     const type=types[index];
     if(typeof type==='string'?typeof value!==type:!(value instanceof type))throw Error('Wrong shader uniform type');
     if(index===0)return value+0.25;
     if(index===5)value.w=100;
    },
    update:value=>shared.invalid&&shared.invalid.has(index)?shared.invalid.get(index):updates[index](value)
   });
  }
  __ls_scene_init();__ls_scene_tick(.1);
 `);
 assert.deepEqual(values().map(entry=>entry.value),[[-.5],[-4],[0],[3,4],[3,4,6],[6,7,8,8]]);
 const updated=values();
 x.run(`
  __ls_scene_values().objects[0].shaderUniforms[5].value[3]=-500;
  shared.invalid=new Map([[0,1e9+1],[1,4.5],[2,1],[3,new Vec3(1,2,3)],[4,[0,0,NaN]],[5,[1,2,3]]]);
  __ls_scene_tick(.2);
 `);
 assert.deepEqual(values(),updated);
 assert(x.snapshot().warnings.includes('Invalid SceneScript update results retain the previous property value'));
 x.run(`
  const wrongComponents=new Vec4(1,2,3,4);wrongComponents.w='4';
  shared.invalid=new Map([[0,'0.5'],[1,Infinity],[2,null],[3,[1,,]],[4,[1,2,3,4]],[5,wrongComponents]]);
  __ls_scene_tick(.3);
 `);
 assert.deepEqual(values(),updated);
 x.run('shared.invalid=new Map([[0,1e9],[1,-1e9],[2,true]]);__ls_scene_tick(.4);');
 assert.deepEqual(values().map(entry=>entry.value),[[1e9],[-1e9],[1],[5,6],[3,4,7],[6,7,8,7]]);
 assert.equal(create(objects,[],{},source,permissions.slice(0,-1)).snapshot().objects[0].shaderUniforms,undefined);
 assert.throws(()=>create(objects,descriptors,{},source,permissions.slice(0,-1)),/schema permission/);
 assert.throws(()=>create(objects,[],{users:descriptors},source,permissions),/require a SceneScript binding/);
 assert.throws(()=>create(objects,[descriptors[0],descriptors[0]],{},source,permissions),/Duplicate SceneScript shader uniform/);
 for(const fields of [{effect:0},{effect:16},{pass:1},{effect:2,pass:8},{uniform:48},{uniform:'1'},{node:1},{valueType:'sampler2D'}]){
  assert.throws(()=>create(objects,[{...descriptors[0],...fields}],{},source,permissions),/Invalid SceneScript shader uniform target/);
 }
 for(const descriptor of [target('float',0),target('int',[.5]),target('bool',[false]),target('bool',[2]),
  target('vec2',[1]),target('vec3',[1,2,3,4]),target('vec4',[0,0,0,-1e9-1])]){
  assert.throws(()=>create(objects,[descriptor],{},source,permissions),/Invalid SceneScript shader uniform value/);
 }
}
{
 const handle={x:0,y:0,enabled:false};
 const key=(frame,value)=>({frame,value,step:false,front:handle,back:handle});
 const source={...scene,layers:[{node:0,effects:[{type:'sourceshader',program:0}]},{node:1}]};
 const shader={...effectBinding('shaderUniform',0),node:0,pass:0,uniform:0,valueType:'float',initial:[1]};
 const descriptors=[binding(0,'origin'),shader,binding(1,'alpha')];
 const track=(node,property,events,startpaused,channels)=>({node,property,channels,relative:false,parent:null,
  options:{fps:2,length:2,mode:'single',wraploop:false,startpaused,name:'track'+node,events}});
 const animations=[
  track(0,'scale',[{frame:0,name:'begin'},{frame:1,name:'first'},{frame:1,name:'second'},{frame:2,name:'end'}],
   false,[[key(0,1),key(2,3)],[],[]]),
  track(1,'alpha',[{frame:0,name:'child'}],true,[[key(0,1),key(2,0)]])
 ];
 const permissions=[true,true,true,[],true,true,true,true,true,true,true];
 assert.throws(()=>create([object(0),object(1)],descriptors,{animations},source,permissions.slice(0,-1)),/schema permission/);
 const x=create([object(0),object(1)],descriptors,{animations},source,permissions);
 x.run(`
  shared.log=[];
  __ls_scene_add(0,{init(){engine.setTimeout(()=>shared.log.push('timer'),500);},
   animationEvent(event,value){
    shared.log.push(event.name+':'+event.frame+':'+thisLayer.scale.x);
    if(event.name==='end')thisScene.getAnimation('track1').play();
    event.name='local mutation';
    return new Vec3(value.x+1,value.y,value.z);
   }});
  __ls_scene_add(1,{animationEvent(event,value){
   shared.log.push('shader:'+event.name+':'+value);
   return value+1;
  },update(){shared.log.push('update');}});
  __ls_scene_add(2,{animationEvent(event){shared.log.push('other:'+event.name);}});
  __ls_scene_init();
 `);
 assert.equal(x.run('shared.log.length'),0);
 const log=()=>x.run('shared.log.splice(0).join(",")');
 x.run('__ls_scene_tick(0);');
 assert.equal(log(),'update');
 x.run('__ls_scene_tick(.5);');
 assert.equal(log(),'begin:0:2,shader:begin:1,first:1:2,shader:first:2,second:1:2,shader:second:3,timer,update');
 assert.equal(x.snapshot().objects[0].x,23);
 assert.deepEqual(x.snapshot().objects[0].shaderUniforms[0].value,[4]);
 x.run('__ls_scene_tick(1);');
 assert.equal(log(),'end:2:3,shader:end:4,update');
 x.run('__ls_scene_tick(1.25);');
 assert.equal(log(),'other:child,update');
}
{
 const tint={type:'tint',color:[.2,.4,.6],opacity:.8};
 const source={...scene,layers:[{node:0,effects:[tint],effectSlots:[{effect:0,name:'Palette'}]}]};
 const bindings=[{node:0,owner:'effect',effect:0,property:'tintAlpha',module:'tint.js'}];
 const options={userProperties:{accent:{type:'color',value:'0.2 0.4 0.6'}},users:[
  {node:0,owner:'effect',effect:0,property:'tintColor',setting:{value:'0.2 0.4 0.6',user:'accent'}},
 ]};
 const permissions=Array(18).fill(false);
 permissions[0]=permissions[4]=permissions[12]=permissions[17]=true;
 permissions[3]=[];
 assert.throws(()=>create([object(0)],bindings,options,source,permissions.slice(0,17)),/Tint binding requires/);
 const x=create([object(0)],bindings,options,source,permissions);
 x.run(`
  __ls_scene_add(0,{update(value){
   if(thisObject!==thisLayer.getEffect('Palette').getMaterial(0))throw Error('Wrong Tint thisObject');
   return engine.frametime>=0?thisObject.color.x:2;
  }});
  __ls_scene_init();__ls_scene_tick(.25);
 `);
 const values=()=>x.snapshot().objects[0].effectVisibility[0].tint;
 assert.deepEqual(values(),{color:[.2,.4,.6],alpha:.2});
 x.run('__ls_scene_apply({accent:[.7,.1,.3]});__ls_scene_tick(.5)');
 assert.deepEqual(values(),{color:[.7,.1,.3],alpha:.7});
}
{
 const source={...scene,layers:[
  {node:0,particleControls:{size:3,colorn:[.2,.4,.6]}},
  {node:1,particleControls:{size:4,colorn:[.6,.4,.2]}},
  {node:2,particleControls:{size:5}},
  {node:3},
 ]};
 const permissions=Array(23).fill(false);
 permissions[3]=[];
 permissions[22]=true;
 const objects=source.layers.map(({node})=>object(node));
 const particle=(node,property)=>({...binding(node,property),owner:'particle'});
 const direct=(node,property,user,value)=>({node,owner:'particle',property,setting:{user,value}});
 const users=[direct(1,'size','directSize',4),direct(1,'colorn','directColor','.6 .4 .2')];
 const userProperties={
  directSize:{type:'slider',value:7},
  directColor:{type:'color',value:'.1 .3 .5'},
  scriptedSize:{type:'slider',value:12},
 };
 const bindings=[particle(0,'size'),particle(0,'colorn')];
 const x=create(objects,bindings,{users,userProperties},source,permissions);
 const values=()=>x.snapshot().objects.map(item=>item.particleControls);
 assert.deepEqual(values(),[
  {size:3,colorn:[.2,.4,.6]},{size:7,colorn:[.1,.3,.5]},{size:5},undefined,
 ]);
 x.run(`
  __ls_scene_add(0,{applyUserProperties(changed){
   if(typeof thisObject.size!=='number')throw Error('Particle size must be a scalar');
   if(changed.scriptedSize!==undefined)thisObject.size=changed.scriptedSize;
  }});
  __ls_scene_add(1,{init(value){
   if(!(value instanceof Vec3)||!(thisObject.colorn instanceof Vec3))throw Error('Particle colorn must be a Vec3');
   if(thisLayer.color.x!==1||thisObject.colorn.x!==.2)throw Error('Particle colorn must be separate from layer color');
  },update(value){return shared.invalidColor?[1.1,0,0]:new Vec3(value.y,value.z,value.x);}});
  __ls_scene_init();
 `);
 assert.equal(values()[0].size,12);
 x.run('__ls_scene_apply({scriptedSize:24,directSize:9,directColor:[.8,.2,.1]});__ls_scene_tick(.1);');
 const updated=[{size:24,colorn:[.4,.6,.2]},{size:9,colorn:[.8,.2,.1]},{size:5},undefined];
 assert.deepEqual(values(),updated);
 assert.deepEqual(x.snapshot().objects[0].color,[1,.5,.25]);
 x.run('shared.invalidColor=true;__ls_scene_apply({directSize:"42",directColor:[0,0,-.1]});__ls_scene_tick(.2);');
 assert.deepEqual(values(),updated);

 const targetError=/particle|SceneScript target/i;
 assert.equal(create(objects,[],{},source,permissions.slice(0,-1)).snapshot().objects[0].particleControls,undefined);
 assert.throws(()=>create(objects,bindings,{},source,permissions.slice(0,-1)),targetError);
 assert.throws(()=>create(objects,[],{users,userProperties},source,permissions.slice(0,-1)),targetError);
 assert.throws(()=>create(objects,[particle(2,'colorn')],{},source,permissions),targetError);
 assert.throws(()=>create(objects,[particle(3,'size')],{},source,permissions),targetError);
 assert.throws(()=>create(objects,[],{users},source,permissions),targetError);
 assert.throws(()=>create(objects,[],{users,userProperties:{...userProperties,directColor:{type:'bool',value:true}}},
  source,permissions),targetError);
}
console.log('SceneScript callback, property, timeline event, user-setting, hierarchy, timer, audio buffer, camera, effect, shader uniform, font asset, texture animation, media, particle appearance and validation checks passed.');
