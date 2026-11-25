'use strict';
const baseAssert = require('node:assert/strict');
let checks=0, cases=0;
const assert = new Proxy(baseAssert,{apply(t,s,a){checks++;return Reflect.apply(t,s,a);},get(t,k){const v=t[k];return typeof v==='function'?(...a)=>{checks++;return Reflect.apply(v,t,a);}:v;}});
const fs=require('node:fs'),path=require('node:path'),crypto=require('node:crypto');
const {buildScene}=require('../tools/we_scene.cjs');
const {collectSceneScripts}=require('../tools/we_scenescript.cjs');
const bindings=require('../tools/we_effect_bindings.cjs');
const fixtureRoot=path.resolve(process.argv[2]||path.join(__dirname,'../../precise-blur-import-draft-v2/fixtures'));
const builtin='effects/blurprecise/effect.json';
const paths=[builtin,'effects/blurprecise/materials/effects/blur_precise_gaussian_x.json','effects/blurprecise/materials/effects/blur_precise_gaussian_y.json','effects/blurprecise/shaders/effects/blur_precise_gaussian.vert','effects/blurprecise/shaders/effects/blur_precise_gaussian.frag','shaders/common_blur.h'];
const expectedPins=['016c3261f98cc56848bb198b06e4432d3a53c6d553b7c4e0a38e758d0af5e193','4af3b4bbf926f07428afcbe954c2d67ac1e9f4c464847ba3cf4577e6729143c2','25b4cda43d18fb98c78d48da845cb097edbfcc728124c6ecce434ff6800b8436','4900e7a84bc5c1dc6e9d3b95a1c1862638a3ced4408a9bd17962be55149a10ec','7d613ded8d61b1ca68b109d84a8f7f68d2901c65268af7e0ea7628adeb07b16f','b594e72584c3f9d2dff8ecb74cf71ac8e5b3e0ab7e57f9fd0dd1d964269cbc2e'];
const sources=Object.fromEntries(paths.map((p,i)=>{const bytes=fs.readFileSync(path.join(fixtureRoot,p));assert.equal(crypto.createHash('sha256').update(bytes).digest('hex'),expectedPins[i]);return [p,bytes];}));
const cats=JSON.parse(fs.readFileSync(path.join(fixtureRoot,'cat-blur-overrides.json'),'utf8'));
assert(Object.values(sources).every(b=>b.length<=64*1024));assert(Object.values(sources).reduce((n,b)=>n+b.length,0)<=256*1024);
const copy=x=>JSON.parse(JSON.stringify(x));
function freezeSource(x){if(x&&typeof x==='object'){for(const v of Object.values(x))freezeSource(v);Object.freeze(x);}return x;}
function value(v,f){return v===undefined?f:v&&typeof v==='object'&&'value'in v?v.value:v;}
function number(v,f){const n=Number(value(v,f));assert(Number.isFinite(n));return n;}
function vector(v,f){v=value(v,f);const a=Array.isArray(v)?v:typeof v==='string'?v.trim().split(/\s+/).map(Number):f;assert(a.every(Number.isFinite));return a;}
function image(id,effects=[],extra={}){return {id,image:'model',effects,...extra};}
function blur(kernel=0,x=1,y=1){return {file:builtin,passes:[{combos:{KERNEL:kernel},constantshadervalues:{scale:[x,2]}},{combos:{KERNEL:kernel,VERTICAL:1,ENABLEMASK:1},constantshadervalues:{scale:[.01,y]}}]};}
function opacity(setting=.4){return {file:'effects/opacity/effect.json',passes:[{constantshadervalues:{alpha:setting}}]};}
const identity={file:'effects/pulse/effect.json'};
const unknown={file:'effects/unrelated/effect.json'};
function run(objects,options={}){
 cases++;freezeSource(objects);const original=JSON.stringify(objects),warnings=[],payload=[],reads=[],conversions=[];
 const manifest={assets:[],scene:{width:320,height:180,clearcolor:[0,0,0,1],layers:[]}};
 const files={model:{material:'material'},material:{passes:[{shader:'genericimage4',textures:['test'],blending:'translucent'}]}};
 const io={value,number,vector,payload,scratch:'unused',partial:!!options.partial,properties:options.properties,
  safeName(name){assert.equal(typeof name,'string');assert(!name.includes('..')&&!path.isAbsolute(name));return name;},
  warn(message){warnings.push(message);},json(name){assert(files[name]);return files[name];},
  read(name,maxBytes){reads.push({name,maxBytes});
   if(paths.includes(name)){
    assert.equal(maxBytes,64*1024);
    if(options.missing===name)throw Error('Missing fixture '+name);
    const b=Buffer.from(sources[name]);return options.changed===name?Buffer.concat([b,Buffer.from('\n')]):b;
   }
   if(name==='scripts/opacity.js'){assert.equal(maxBytes,256*1024);return Buffer.from('export function update(value){return value;}');}
   assert.equal(maxBytes,256*1024*1024);assert.equal(name,'materials/test.tex');return Buffer.from(name);
  },
  parseTexture(bytes,o){assert.deepEqual(o,{lazy:true});return {name:bytes.toString(),frames:[],frameWidth:7,frameHeight:5};},
  convertTextureFrames(tex){conversions.push(tex.name);return {width:7,height:5,images:[{width:7,height:5,data:Buffer.alloc(140,71)}],frames:[]};}
 };
 buildScene({objects},manifest,io);
 if(options.scripts)collectSceneScripts({objects},manifest,{general:{properties:{fade:{type:'slider',value:.4}}}},io);
 assert.equal(JSON.stringify(objects),original,'source objects and dynamic wrappers unchanged');
 assert.equal(manifest.assets.length,payload.length);assert(payload.every(b=>b.length===140));
 for(const effect of manifest.scene.layers.flatMap(l=>l.effects)){
  assert.equal(Object.hasOwn(effect,'sourceIndex'),false);assert.equal(Object.hasOwn(effect,'graph'),false);assert.equal(Object.hasOwn(effect,'provenance'),false);
  if(effect.type==='blurprecise')assert.deepEqual(Object.keys(effect).sort(),effect.preserveAlpha?
    ['kernel','preserveAlpha','scale','type']:['kernel','scale','type']);
 }
 return {manifest,warnings,payload,reads,conversions,io};
}
function checkOneRaster(r){assert.equal(r.manifest.assets.length,1);assert.equal(r.payload.length,1);assert.equal(r.conversions.length,1);assert.deepEqual(r.reads.filter(x=>!paths.includes(x.name)),[{name:'materials/test.tex',maxBytes:256*1024*1024}]);}
function builtinReads(r){return r.reads.filter(x=>paths.includes(x.name));}

const noBlur=run([image(9,[opacity(.5)])]);assert.equal(builtinReads(noBlur).length,0,'definition loader remains lazy for unrelated effects');assert.equal(noBlur.manifest.version,6);checkOneRaster(noBlur);
for(const [authored,kernel]of [[0,13],[1,7],[2,3]]){
 const r=run([image(10,[blur(authored,.25,1.55)])]);
 assert.deepEqual(r.manifest.scene.layers[0].effects,[{type:'blurprecise',kernel,scale:[.25,1.55]}]);assert.equal(r.manifest.version,14);checkOneRaster(r);
 assert.deepEqual(builtinReads(r),paths.map(name=>({name,maxBytes:64*1024})));
 assert.equal(r.warnings.length,1);assert.match(r.warnings[0],/Object 10 effect 0: precise blur reconstructed with assumptions/);assert.match(r.warnings[0],/not a WE parity claim/);
}
const catResult=run(cats.map(c=>image(c.ownerId,[c.effect])));
assert.equal(cats.length,5);assert.deepEqual(catResult.manifest.scene.layers.map(l=>l.effects),[1.41,1.55,1.55,1.27,1].map(x=>[{type:'blurprecise',kernel:13,scale:[x,x]}]));
assert.equal(catResult.manifest.version,14);assert.equal(builtinReads(catResult).length,6);checkOneRaster(catResult);
assert(catResult.warnings.every(w=>!w.startsWith('Unsupported effect omitted:')));

const preserve=blur(2);
preserve.passes[1].combos.BLURALPHA=0;
preserve.passes[0].constantshadervalues.scale={user:'softness',value:'.5 1.25'};
const adapted=run([image(11,[preserve])],{properties:{softness:{type:'slider',value:1.75}}});
assert.equal(adapted.manifest.version,108);
assert.deepEqual(adapted.manifest.scene.layers[0].effects,[{type:'blurprecise',kernel:3,scale:[1.75,1],preserveAlpha:true}]);
assert(adapted.warnings.some(w=>w.includes('softness')));

const repeated=run([image(20,[blur(1),opacity(.25),identity,blur(2),unknown,blur(0)]),image(21,[blur(0)])]);
assert.deepEqual(repeated.manifest.scene.layers[0].effects.map(e=>e.type),['blurprecise','opacity','blurprecise','blurprecise']);
assert.deepEqual(repeated.manifest.scene.layers[0].effects.filter(e=>e.type==='blurprecise').map(e=>e.kernel),[7,3,13]);
assert.equal(builtinReads(repeated).length,6);checkOneRaster(repeated);assert(repeated.warnings.some(w=>w==='Unsupported effect omitted: effects/unrelated/effect.json'));assert(repeated.warnings.some(w=>/Identity white/.test(w)));

const disabled=blur();disabled.visible=false;
const d=run([image(30,[disabled])]);assert.deepEqual(d.manifest.scene.layers[0].effects,[]);assert.equal(d.manifest.version,2);assert.equal(d.warnings.length,0);assert.equal(builtinReads(d).length,6);
const badDisabled=copy(disabled);badDisabled.passes[0].constantshadervalues.scale=[0,1];
const bd=run([image(31,[badDisabled])]);assert.deepEqual(bd.manifest.scene.layers[0].effects,[]);assert.equal(bd.manifest.version,2);assert(bd.warnings.some(w=>/Unsupported effect omitted:.*Object 31 effect 0:/.test(w)));

const rejected=[];
{const b=blur();b.visible={value:true,script:'export default true;'};rejected.push(b);}
{const b=blur();b.passes[0].constantshadervalues.scale={value:[1,1],script:'export default 1;'};rejected.push(b);}
{const b=blur();b.passes[0].combos.UNKNOWN=0;rejected.push(b);}
{const b=blur();b.passes[1].textures=[null,{name:'mask'}];rejected.push(b);}
{const b=blur();b.passes[1].combos.MASK=1;rejected.push(b);}
{const b=blur();b.passes[0].combos.BLURALPHA=0;rejected.push(b);}
{const b=blur();b.passes[0].constantshadervalues.scale=[0,1];b.passes[1].constantshadervalues.scale=[1,1];rejected.push(b);}
for(const bad of rejected){const r=run([image(40,[opacity(.25),bad,identity,opacity(.75)])]);assert.deepEqual(r.manifest.scene.layers[0].effects,[{type:'opacity',alpha:.25},{type:'opacity',alpha:.75}]);assert.equal(r.manifest.version,6);checkOneRaster(r);assert(r.warnings.some(w=>/^Unsupported effect omitted: effects\/blurprecise\/effect.json; Object 40 effect 1:/.test(w)));}

for(const name of paths)for(const failure of ['missing','changed']){
 const r=run([image(50,[blur(),opacity(.2),blur(1)]),image(51,[blur(2),opacity(.7)])],{[failure]:name});
 assert.deepEqual(r.manifest.scene.layers.map(l=>l.effects),[[{type:'opacity',alpha:.2}],[{type:'opacity',alpha:.7}]]);assert.equal(r.manifest.version,6);checkOneRaster(r);
 assert.deepEqual(builtinReads(r).map(x=>x.name),paths.slice(0,paths.indexOf(name)+1),'failed definition load cached once/build');
 assert.equal(r.warnings.length,3);assert(r.warnings.every(w=>w.startsWith('Unsupported effect omitted: effects/blurprecise/effect.json; object ')));
}

// Accepted/disabled/unsupported blur and identity elision shift final opacity
// indices, while inert WeakMap associations retain ORIGINAL source indices.
const scripted={value:.6,script:'scripts/opacity.js',scriptproperties:{gain:2}};
const user={value:.3,user:{name:'fade'}};
const dynamicBlur=blur();dynamicBlur.passes[0].constantshadervalues.scale={value:[1,1],script:'export default 1;'};
const mixedObjects=[image(77,[blur(2),identity,opacity(scripted),disabled,dynamicBlur,blur(1),opacity(user)],{size:{value:[7,5],script:'export default [7,5];'}})];
const mixed=run(mixedObjects,{scripts:true});
assert.deepEqual(mixed.manifest.scene.layers[0].effects.map(e=>e.type),['blurprecise','opacity','blurprecise','opacity']);
const layer=mixed.manifest.scene.layers[0];assert.equal(bindings.lookup(layer.effects[0]),undefined);assert.equal(bindings.lookup(layer.effects[2]),undefined);
assert.equal(bindings.lookup(layer.effects[1]).sourceIndex,2);assert.equal(bindings.lookup(layer.effects[1]).setting,scripted);assert.equal(bindings.lookup(layer.effects[3]).sourceIndex,6);assert.equal(bindings.lookup(layer.effects[3]).setting,user);
const scripting=mixed.manifest.scene.scripting;assert.deepEqual(scripting.bindings.map(b=>[b.owner,b.effect,b.property]),[['effect',1,'alpha']]);assert.equal(scripting.bindings[0].overrides,scripted.scriptproperties);
assert.deepEqual(scripting.users.map(u=>[u.owner,u.effect,u.property]),[['effect',3,'alpha']]);assert.equal(scripting.users[0].setting,user);assert.equal(mixed.manifest.version,70);
assert.deepEqual(layer.effectSlots,[{effect:0},null,{effect:1},null,null,{effect:2},{effect:3}]);
assert(mixed.warnings.some(w=>w.includes('objects.77.effects.4.passes.0.constantshadervalues.scale')));assert(mixed.warnings.some(w=>w.includes('objects.77.size')));
assert(!mixed.warnings.some(w=>w.includes('objects.77.effects.2.passes.0.constantshadervalues.alpha')||w.includes('objects.77.effects.6.passes.0.constantshadervalues.alpha')));
assert.deepEqual(mixed.reads.filter(r=>r.name==='scripts/opacity.js'),[{name:'scripts/opacity.js',maxBytes:256*1024}]);assert.equal(builtinReads(mixed).length,6);
const serialized=JSON.stringify(mixed.manifest);assert(!serialized.includes('sourceIndex')&&!serialized.includes('provenance')&&!serialized.includes('sourceEngineDefaults'));

const sixteen=run([image(80,Array.from({length:16},()=>blur(2)))]);assert.equal(sixteen.manifest.scene.layers[0].effects.length,16);assert.equal(sixteen.manifest.version,14);checkOneRaster(sixteen);
assert.throws(()=>run([image(81,Array.from({length:25},()=>blur(2)))]),/More than 24 active/);
const rolled=run([image(82,Array.from({length:25},()=>blur(2))),image(83,[opacity(.4)])],{partial:true});
assert.equal(rolled.manifest.scene.layers.length,1);assert.equal(rolled.manifest.scene.layers[0].node,1);assert.equal(rolled.manifest.version,6,'failed recovered-blur layer must not bump version');
assert.equal(rolled.payload.length,1);assert.equal(rolled.manifest.assets.length,1);assert.equal(rolled.conversions.length,2,'same old texture rollback evicts failed layer cache');assert.equal(builtinReads(rolled).length,6);assert(rolled.warnings.some(w=>/^Omitted layer 82 model: More than 24 active/.test(w)));
const allRolled=run([image(84,Array.from({length:25},()=>blur()))],{partial:true});assert.equal(allRolled.manifest.scene.layers.length,0);assert.equal(allRolled.manifest.version,2);assert.equal(allRolled.payload.length,0);assert.equal(allRolled.manifest.assets.length,0);
const preserveRolled=run([image(85,Array.from({length:25},()=>copy(preserve))),image(86,[opacity(.4)])],{partial:true});
assert.equal(preserveRolled.manifest.scene.layers.length,1);assert.equal(preserveRolled.manifest.version,6);
console.log(JSON.stringify({status:'PASS',cases,checks,cat_records:cats.length,known_source_members:paths.length,fixtureRoot},null,2));
