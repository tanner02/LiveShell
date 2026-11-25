'use strict';
const test=require('node:test'),assert=require('node:assert/strict'),fs=require('node:fs'),path=require('node:path');
const {normalize,verifyGraph,PINS}=require('../tools/we_shine.cjs');
const effect=(stages=[])=>({file:'effects/shine/effect.json',passes:stages});
const pass=(constantshadervalues={},combos={},textures=[])=>({constantshadervalues,combos,textures});
test('stage defaults and optional branch flags',()=>{
 assert.deepEqual(normalize(effect()),{type:'shine',threshold:.5,noiseAmount:.4,noiseScale:3,noiseSpeed:.15,length:.1,intensity:1,direction:0,speed:0,color:[1,1,1],blurScale:[1,1],kernels:[0,0],edges:4,samples:1,noiseTexture:'util/clouds_256',maskTexture:null,copyBackground:false});
 const e=effect([pass({},{NOISE:0,MASK:1},[null,'masks/a'])]);
 assert.equal(normalize(e,{copybackground:true}).noiseTexture,null);
 assert.equal(normalize({file:'effects/shine/effect.json',visible:false}),null);
 assert.equal(normalize(e).maskTexture,'masks/a');
 assert.equal(normalize(e,{copybackground:true}).copyBackground,true);
 assert.equal(normalize(effect([{}, {}, {}, {}, pass({},{COPYBG:1})])).copyBackground,true);
});
test('all supported edge, sample and kernel branches; active blur axes',()=>{
 for(let edges=2;edges<=5;edges++)for(let samples=0;samples<=4;samples++)for(let kernel=0;kernel<=2;kernel++) {
  const p=normalize(effect([{},pass({},{EDGES:edges,SAMPLES:samples}),pass({scale:'0.3 0.4'},{KERNEL:kernel}),pass({scale:[.7,.8]},{KERNEL:2,VERTICAL:1})]));
  assert.deepEqual([p.edges,p.samples,p.kernels,p.blurScale],[edges,samples,[kernel,2],[.3,.8]]);
 }
});
test('stage control scope, dynamic values, graph sampler replacements and invalid ranges fail',()=>{
 const bad=[
  effect([pass({raylength:.1})]),effect([pass({noiseamount:{value:.5}})]),
  effect([pass({raythreshold:NaN})]),effect([pass({noisescale:11})]),
  effect([{},pass({},{EDGES:1})]),effect([{},pass({},{SAMPLES:5})]),effect([{},pass({},{SAMPLES:1.5})]),
  effect([{}, {}, pass({},{KERNEL:3})]),effect([{}, {}, pass({},{VERTICAL:1})]),
  effect([{}, {}, {}, pass({},{VERTICAL:0})]),effect([{}, {}, {}, {},pass({},{BLENDMODE:0})]),
  effect([pass({},{NOISE:2})]),effect([pass({},{MASK:1})]),
  effect([pass({},{MASK:0},[null,'masks/a'])]),effect([pass({},{NOISE:0},[null,null,'noise/a'])]),
  effect([pass({}, {}, ['replacement'])]),effect([{},pass({}, {}, ['replacement'])]),
  effect([pass({}, {}, [null,'../mask'])]),effect([{}, {}, {}, {},pass({}, {}, [null,null,'_rt_FullFrameBuffer'])]),
  effect([{},pass({color:'1 1'})]),effect([{},pass({color:''})]),effect([{},pass({color:[1,,1]})]),effect([{},pass({direction:65})]),effect([{}, {},pass({scale:'0 1'})]),
  effect([{}, {}, {}, {}, {}, {}]),{file:'effects/other/effect.json'}
 ];
 for(const e of bad)assert.throws(()=>normalize(e),/Unsupported Shine/);
 assert.throws(()=>normalize(effect(),{copybackground:{value:true}}),/static boolean/);
 assert.throws(()=>normalize(effect([{}, {}, {}, {},pass({},{COPYBG:0})]),{copybackground:true}),/conflicts/);
 assert.throws(()=>verifyGraph(()=>null),/missing graph source/);
 assert.throws(()=>verifyGraph(()=>Buffer.from('changed')),/digest mismatch/);
});
const pkgFile='C:/Program Files (x86)/Steam/steamapps/workshop/content/431960/2963605825/scene.pkg';
test('pinned Lucy graph, four authored profiles and source tampering',{skip:!fs.existsSync(pkgFile)},()=>{
 const {openPackage}=require('../tools/we_package.cjs');
 const pkg=openPackage(pkgFile,n=>{assert(!n.split('/').includes('..'));return n;});
 try {
  const assets='C:/Program Files (x86)/Steam/steamapps/common/wallpaper_engine/assets';
  const read=n=>pkg.read(n,512*1024)??(fs.existsSync(path.join(assets,n))?fs.readFileSync(path.join(assets,n)):null);
  const proof=verifyGraph(read);assert.equal(Object.keys(proof.sources).length,16);
  assert.deepEqual(proof.sources,PINS);
  const scene=JSON.parse(read('scene.json')),profiles=[];
  for(const layer of scene.objects)for(const e of layer.effects??[])if(e.file==='effects/shine/effect.json')profiles.push({id:layer.id,effectID:e.id,profile:normalize(e,layer)});
  assert.deepEqual(profiles.map(p=>p.id),[185,311,571,463]);
  assert(profiles.every(p=>p.profile.copyBackground));
  assert.equal(profiles[0].profile.maskTexture,'masks/shine_downsample2_mask_433eeecc');
  assert(profiles.slice(1).every(p=>p.profile.maskTexture===null));
  assert.deepEqual(profiles.map(p=>p.profile.blurScale),[[.39,.39],[1,1],[1,1],[1,1]]);
  assert.deepEqual(profiles[3].profile,{...normalize(effect()),noiseAmount:1,noiseScale:7.0300002,noiseSpeed:.28,intensity:.12,edges:2,samples:3,copyBackground:true});
  assert.throws(()=>verifyGraph(n=>n==='shaders/effects/shine_cast.frag'?Buffer.from('different'):read(n)),/digest mismatch.*shine_cast/);
  console.log('Lucy normalized profiles: '+JSON.stringify(profiles));
 }finally{pkg.close();}
});

const assetRoot='C:/Program Files (x86)/Steam/steamapps/common/wallpaper_engine/assets';
test('installed scoped layout and exact default clouds data',{skip:!fs.existsSync(assetRoot+'/materials/util/clouds_256.tex')},()=>{
 const shine=require('../tools/we_shine.cjs'),crypto=require('node:crypto');
 assert.equal(shine.verifyGraph(n=>fs.readFileSync(path.join(assetRoot,n))).passes,5);
 const raw=fs.readFileSync(assetRoot+'/materials/util/clouds_256.tex');
 const converted=shine.decodeNoise(raw,require('../tools/import_we.cjs').parseTexture);
 assert.deepEqual([converted.width,converted.height,converted.images.length],[256,256,1]);
 assert.equal(crypto.createHash('sha256').update(converted.images[0].data).digest('hex'),'234719f8dc9dddba531500d607509eb508d217a40df63a63ba39eae3694cbac1');
 assert.throws(()=>shine.decodeNoise(Buffer.from('changed'),()=>assert.fail('must verify source before parse')),/unrecognized default clouds256/);
});
