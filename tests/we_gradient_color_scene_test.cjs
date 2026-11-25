'use strict';
const assert=require('node:assert/strict'),fs=require('node:fs'),path=require('node:path'),test=require('node:test');
const gradient=require('../tools/we_gradient_color.cjs'),shine=require('../tools/we_shine.cjs');
const {buildScene}=require('../tools/we_scene.cjs');
const {collectSceneScripts}=require('../tools/we_scenescript.cjs');
const {openPackage}=require('../tools/we_package.cjs');
function run(effects,options={}){
 const manifest={assets:[],scene:{width:32,height:16,layers:[]}},payload=[],warnings=[],caps=[];
 const scene={objects:[{id:185,image:'model',effects}]};
 const vg=gradient.verifyGraph,vs=shine.verifyGraph;
 gradient.verifyGraph=options.readGraph?vg:(_read,file)=>{if(options.badGraph===true||options.badGraph===file)throw Error('graph digest mismatch');};
 shine.verifyGraph=()=>{};
 const io={
  json:n=>n==='model'?{material:'material'}:{passes:[{shader:'genericimage2',textures:['color'],blending:'translucent'}]},
  read:(n,limit)=>{if(options.readGraph&&limit===64*1024)return options.readGraph(n,limit);if(n.endsWith('.js'))return options.scriptFile?.(n,limit);return Buffer.from(n);},
  parseTexture:b=>({name:b.toString(),width:6,height:3,frames:options.badMask&&b.toString().includes('mask')?[{}]:[],surfaces:[{width:8,height:4}]}),
  convertTextureFrames:(t,s,c)=>{caps.push({name:t.name,c});return {width:t.width,height:t.height,frames:[],images:[{width:t.width,height:t.height,data:Buffer.alloc(t.width*t.height*4,73)}]};},
  value:(v,f)=>v===undefined?f:v,number:(v,f)=>v===undefined?f:v,vector:(v,f)=>v===undefined?f:typeof v==='string'?v.split(/\s+/).map(Number):v,
  payload,scratch:'unused',warn:w=>warnings.push(w),safeName:n=>n,partial:true};
 try{
  buildScene(scene,manifest,io);
  collectSceneScripts(scene,manifest,{},io);
 }finally{gradient.verifyGraph=vg;shine.verifyGraph=vs;}
 return {manifest,payload,warnings,caps};
}
const gradientEffect={file:gradient.file,passes:[{textures:[null,'masks/custom']}]};
const result=run([{file:'effects/pulse/effect.json',passes:[{constantshadervalues:{tintlow:'0.5 0.5 0.5'}}]},{file:shine.file,passes:[{combos:{NOISE:0}}]},gradientEffect]);
assert.equal(result.manifest.version,20);
assert.deepEqual(result.manifest.scene.layers[0].effects.map(e=>e.type),['pulse','shine','gradientcolor']);
assert.deepEqual(result.manifest.scene.layers[0].effects[2],{type:'gradientcolor',amount:1.5,hueSpeed:0,oscillate:0,opacity:1,color1:[1,0,.2],color2:[0,0,1],axis:0,mask:1});
assert.equal(result.manifest.assets[1].role,'data');assert.deepEqual([result.manifest.assets[1].width,result.manifest.assets[1].height],[6,3]);
assert.equal(result.caps[1].c.preserveResolution,true);assert.equal(result.payload[1][0],73);
const plain=run([{file:gradient.file}]);assert.equal(plain.manifest.assets.length,1);assert.equal(plain.manifest.scene.layers[0].effects[0].mask,-1);
for(const options of [{badGraph:true},{badMask:true}]){
 const failed=run([gradientEffect,{file:'effects/spin/effect.json'}],options);
 assert.equal(failed.manifest.assets.length,1);assert.equal(failed.payload.length,1);
 assert.deepEqual(failed.manifest.scene.layers[0].effects.map(e=>e.type),['spin']);
 assert(failed.warnings.some(w=>w.includes('Unsupported effect omitted: '+gradient.file)));
}
const wrapped=(mode,visible)=>({file:gradient.file,visible:{value:visible,user:{name:'colormode',condition:'4'}},
 passes:[{combos:{BLENDMODE:mode},constantshadervalues:{Opacity:{value:.5,user:'alpha'}}}]});
for(const [mode,version] of [[0,21],[28,21],[31,20]]){
 const bound=run([wrapped(mode,true),{file:gradient.file}]);
 assert.equal(run([{file:gradient.file,passes:[{combos:{BLENDMODE:mode}}]}]).manifest.version,version);
 assert.equal(bound.manifest.version,23);
 const [converted,plain]=bound.manifest.scene.layers[0].effects;
 assert.equal(converted.opacity,.5);
 assert.equal(converted.blendMode,mode===31?undefined:mode);
 assert(!Object.hasOwn(plain,'blendMode'));
 assert.equal(converted.visible,true);
 assert.equal(bound.warnings.length,0);
 assert.deepEqual(bound.manifest.scene.scripting.users,[
  {node:0,owner:'effect',effect:0,property:'opacity',setting:{value:.5,user:'alpha'}},
  {node:0,owner:'effect',effect:0,property:'visible',setting:{value:true,user:{name:'colormode',condition:'4'}}}
 ]);
}
const hidden=run([wrapped(28,false),{file:gradient.file}]);
assert.equal(hidden.manifest.version,23);
assert.equal(hidden.manifest.scene.layers[0].effects.length,2);
assert.equal(hidden.manifest.scene.layers[0].effects[0].visible,false);
assert.equal(hidden.warnings.length,0);
const onlyHidden=run([wrapped(28,false)]);
assert.equal(onlyHidden.manifest.version,23);
assert.equal(onlyHidden.manifest.scene.layers[0].effects.length,1);
assert.equal(onlyHidden.manifest.assets.length,1);
const directHidden=run([{file:gradient.file,visible:{value:false,user:'toggle'}}]);
assert.equal(directHidden.manifest.version,2);
assert.match(directHidden.warnings[0],/The saved value hides the effect/);
const inline='globalThis.__gradientImportExecuted = true;\nexport function update(value) { return value; }';
const overrides={factor:{value:.3}};
const scripted={file:gradient.file,passes:[{
 textures:[null,'masks/custom'],combos:{BLENDMODE:28},
 constantshadervalues:{Amount:{value:1.5,script:inline,scriptproperties:overrides},
  'Hue Speed':{value:.2,script:inline},Oscillate:{value:.3,script:'./oscillate.js'},
  Opacity:{value:.4,script:inline},'Color 1':{value:[0,1,0],script:inline},'Color 2':{value:'1 0 0',script:inline}}
}]};
const readModules=[];
const bound=run([{file:'effects/unsupported/effect.json'},{file:'effects/pulse/effect.json'},scripted],{
 scriptFile:(name,limit)=>{readModules.push([name,limit]);return inline;}
});
const scripting=bound.manifest.scene.scripting;
assert.equal(bound.manifest.version,70);
assert.deepEqual(bound.manifest.scene.layers[0].effectSlots,[null,null,{effect:0}]);
assert.deepEqual(bound.manifest.scene.layers[0].effects.map(e=>e.type),['gradientcolor']);
assert.equal(bound.manifest.scene.layers[0].effects[0].mask,1);
assert.deepEqual(scripting.bindings.map(b=>[b.node,b.owner,b.effect,b.property]),Object.values(gradient.properties).map(p=>[0,'effect',0,p]));
assert.deepEqual(scripting.bindings[0].overrides,overrides);
assert.deepEqual(scripting.modules.map(m=>m.source),[inline]);
assert.deepEqual(readModules,[['oscillate.js',256*1024]]);
assert.equal(globalThis.__gradientImportExecuted,undefined);
assert(!bound.warnings.some(w=>w.includes('constantshadervalues.')));
assert(!JSON.stringify(bound.manifest.scene.layers).includes('sourceIndex'));
const hiddenScript=run([{...scripted,visible:{value:false,user:{name:'colormode',condition:'4'}}}],{scriptFile:()=>inline});
assert.equal(hiddenScript.manifest.version,70);
assert.deepEqual(hiddenScript.manifest.scene.layers[0].effectSlots,[{effect:0}]);
assert.equal(hiddenScript.manifest.scene.layers[0].effects[0].visible,false);
assert.equal(hiddenScript.manifest.scene.layers[0].effects[0].mask,1);
assert.deepEqual(hiddenScript.manifest.scene.scripting.bindings,scripting.bindings);
assert.equal(hiddenScript.warnings.length,0);
for(const options of [{badMask:true},{badGraph:true}]){
 const invalidHidden=run([{...scripted,visible:{value:false,user:{name:'colormode',condition:'4'}}}],options);
 assert.equal(invalidHidden.manifest.version,2);
 assert.equal(invalidHidden.manifest.scene.scripting,undefined);
 assert.equal(invalidHidden.manifest.scene.layers[0].effects.length,0);
}
const rejected=run([scripted],{badMask:true});
assert.equal(rejected.manifest.version,2);
assert.equal(rejected.manifest.scene.scripting,undefined);
assert.equal(rejected.manifest.scene.layers[0].effects.length,0);
const legacyAlpha={file:'effects/opacity/effect.json',passes:[{constantshadervalues:{alpha:{value:.6,script:inline}}}]};
const colorUser={file:gradient.file,passes:[{constantshadervalues:{'Color 2':{value:[.7,.8,.9],user:'accent'}}}]};
const mixed=run([legacyAlpha,colorUser]);
assert.equal(mixed.manifest.version,70);
assert.deepEqual(mixed.manifest.scene.layers[0].effectSlots,[{effect:0},{effect:1}]);
assert.deepEqual(mixed.manifest.scene.scripting.bindings.map(b=>[b.owner,b.effect,b.property]),[['effect',0,'alpha']]);
assert.deepEqual(mixed.manifest.scene.scripting.users,[{node:0,owner:'effect',effect:1,property:'color2',setting:{value:[.7,.8,.9],user:'accent'}}]);

const alternate='effects/workshop/2499516781/gradient_color/effect.json';
for(const badGraph of [gradient.file,alternate]){
 const converted=run([{file:gradient.file,passes:[{constantshadervalues:{Amount:2}}]},
  {file:alternate,passes:[{constantshadervalues:{Amount:3}}]}],{badGraph});
 assert.deepEqual(converted.manifest.scene.layers[0].effects.map(e=>e.amount),[badGraph===alternate?2:3]);
}
const steam='C:/Program Files (x86)/Steam/steamapps';
const authorPkg=path.join(steam,'workshop/content/431960/3047405322/scene.pkg');
test('SandBlack author graph pins and actual gradient color scripts on a supported image',{skip:!fs.existsSync(authorPkg)},()=>{
 const pkg=openPackage(authorPkg,n=>n);
 try{
  const read=(n,limit)=>pkg.read(n,limit)??fs.readFileSync(path.join(steam,'common/wallpaper_engine/assets',n));
  const pins=gradient.verifyGraph(read,alternate).sources;
  assert.equal(Object.keys(pins).length,7);
  for(const name of Object.keys(pins))
   assert.throws(()=>gradient.verifyGraph((n,limit)=>n===name?Buffer.from('different bytes'):read(n,limit),alternate),/digest mismatch/);
  const obj=JSON.parse(read('scene.json',4*1024*1024)).objects.find(o=>o.id===84055);
  assert.equal(obj.visible,false);
  assert.equal(obj.image,'models/util/solidlayer.json');
  // The original layer requires flat materials, so use a supported image carrier.
  const imported=run(obj.effects,{readGraph:read});
  assert.equal(imported.manifest.version,70);
  assert.equal(imported.manifest.scene.layers[0].effectSlots[1].effect,0);
  const {bindings,modules}=imported.manifest.scene.scripting;
  assert.deepEqual(bindings.map(b=>[b.owner,b.effect,b.property]),[['effect',0,'color1'],['effect',0,'color2']]);
  const values=obj.effects[1].passes[0].constantshadervalues;
  assert.deepEqual(modules.map(m=>m.source),[values['Color 1'].script,values['Color 2'].script]);
  assert.deepEqual(imported.manifest.scene.layers[0].effects[0].color1,[0,1,.87451]);
  assert(imported.warnings.some(w=>w.includes('opacity/effect.json')));
  assert(!imported.warnings.some(w=>w.includes('constantshadervalues.Color')));
 }finally{pkg.close();}
});
