'use strict';
const test=require('node:test'),assert=require('node:assert/strict'),fs=require('node:fs'),path=require('node:path');
const gradient=require('../tools/we_gradient_color.cjs');
const effect=(p={})=>({file:gradient.file,passes:[p]});
test('authored defaults and axis/static mask combinations',()=>{
 assert.deepEqual(gradient.normalize(effect()),{type:'gradientcolor',amount:1.5,hueSpeed:0,oscillate:0,opacity:1,color1:[1,0,.2],color2:[0,0,1],axis:0,maskTexture:null});
 for(const axis of [0,1])for(const texture of [null,'masks/custom','util/white']){
  const n=gradient.normalize(effect({combos:{AXIS:axis,BLENDMODE:31,MASK:texture?1:0},textures:[null,texture],constantshadervalues:{Amount:100,'Hue Speed':1,Oscillate:1,Opacity:0,'Color 1':[0,1,0],'Color 2':'1 0 1'}}));
  assert.equal(n.axis,axis);assert.equal(n.amount,100);assert.equal(n.maskTexture,texture==='util/white'?null:texture);
 }
 assert.equal(gradient.normalize({...effect(),visible:false}),null);
});
test('saved user controls and conditional visibility become bindings',()=>{
 const saved=(value,user)=>({value,user});
 const visibility=(value)=>saved(value,{name:'colormode',condition:'4'});
 const constants={Amount:saved(0,'amount'),'Hue Speed':saved(.2,'huespeed'),Oscillate:saved(.4,'oscillate'),
  Opacity:saved(0,'alpha'),'Color 1':saved('0.1 0.2 0.3','color1'),'Color 2':saved([.4,.5,.6],'color2')};
 const raw=effect({combos:{BLENDMODE:28},constantshadervalues:constants});
 const reports=[];
 const report=(...args)=>reports.push(args);
 assert.deepEqual(gradient.normalize({...raw,visible:visibility(true)},report),{type:'gradientcolor',amount:0,hueSpeed:.2,
  oscillate:.4,opacity:0,color1:[.1,.2,.3],color2:[.4,.5,.6],axis:0,maskTexture:null,blendMode:28,visible:true});
 assert.equal(gradient.normalize({...raw,visible:visibility(false)},report).visible,false);
 const controls=Object.entries(constants).map(([key,setting])=>({key,property:gradient.properties[key],setting}));
 assert.deepEqual(reports,[true,false].map(visible=>[{bindings:[...controls,{key:'visible',property:'visible',setting:visibility(visible)}],savedVisibility:undefined}]));
 assert.equal(gradient.normalize(effect({combos:{BLENDMODE:0}})).blendMode,0);
 assert(!Object.hasOwn(gradient.normalize(effect({combos:{BLENDMODE:31}})),'blendMode'));
});
test('unsupported bindings, branches, samplers and ranges fail explicitly',()=>{
 const bad=[{combos:null},{constantshadervalues:null},{textures:null},{combos:{BLENDMODE:9}},{combos:{BLENDMODE:'28'}},{combos:{BLENDMODE:28.5}},{combos:{AXIS:2}},{combos:{AXIS:.5}},{combos:{MASK:1}},{combos:{MASK:0},textures:[null,'mask']},{textures:['replacement']},{textures:[null,'../escape']},{textures:[null,'_rt_Buffer']},{textures:[null,{name:'mask'}]},{usertextures:[]},
  ...['Amount','Hue Speed','Opacity','Oscillate','Color 1','Color 2'].map(k=>({constantshadervalues:{[k]:{value:k.startsWith('Color')?[0,0,1]:.5,script:' '}}})),
  {constantshadervalues:{Amount:{script:'export function update(){}'}}},
  {constantshadervalues:{Amount:{value:0,script:'update.js',user:'control'}}},
  {constantshadervalues:{Amount:{value:0,script:'update.js',scriptproperties:null}}},
  {constantshadervalues:{Amount:{value:0,script:'update.js',scriptproperties:[]}}},
  {constantshadervalues:{Amount:{value:0,script:'update.js',animation:{}}}},
  {constantshadervalues:{Amount:{value:'0.5',script:'update.js'}}},
  {constantshadervalues:{'Color 1':{value:[0,0,2],script:'update.js'}}},
  {constantshadervalues:{Amount:{user:'control'}}},{constantshadervalues:{Amount:{value:undefined,user:'control'}}},
  {constantshadervalues:{Amount:{value:0,user:''}}},{constantshadervalues:{Amount:{value:0,user:{name:'control'}}}},
  {constantshadervalues:{Amount:{value:0,user:'control',unexpected:true}}},{constantshadervalues:{Amount:{value:101,user:'control'}}},
  {constantshadervalues:{'Color 1':{value:[1,2,0],user:'control'}}},
  {constantshadervalues:{Amount:101}},{constantshadervalues:{Amount:-1}},{constantshadervalues:{Opacity:NaN}},{constantshadervalues:{Oscillate:1.01}},{constantshadervalues:{'Color 1':[1,,0]}},{constantshadervalues:{'Color 2':'1 2 0'}},{constantshadervalues:{Unknown:1}}];
 for(const p of bad)assert.throws(()=>gradient.normalize(effect(p)),/Unsupported Gradient Color/);
 for(const visible of [{value:true},{value:true,script:'export function update(){}'},{value:1,user:'control'},
  {value:true,user:{name:'control',condition:'value===1'}},{value:true,user:{name:'control',condition:1}},
  {value:true,user:{name:'control',condition:'04'}},{value:true,user:{name:'control',condition:' 4'}},
  {value:true,user:{name:'control',condition:'1',unexpected:true}}]){
  assert.throws(()=>gradient.normalize({...effect(),visible}),/Unsupported Gradient Color/);
 }
 assert.throws(()=>gradient.normalize({...effect(),passes:[{},{}]}),/at most one/);
 assert.throws(()=>gradient.verifyGraph(()=>null),/missing graph source/);
});
const windowsPkgPath='C:/Program Files (x86)/Steam/steamapps/workshop/content/431960/2531810451/scene.pkg';
test('owned Windows 11 Customizable graph has 20 saved-hidden mode-28 effects',{skip:!fs.existsSync(windowsPkgPath)},()=>{
 const pkg=require('../tools/we_package.cjs').openPackage(windowsPkgPath,n=>n),assets='C:/Program Files (x86)/Steam/steamapps/common/wallpaper_engine/assets';
 try{
  const read=n=>pkg.read(n,5e6)??(fs.existsSync(path.join(assets,n))?fs.readFileSync(path.join(assets,n)):null);
  assert.deepEqual(gradient.verifyGraph(read).sources,gradient.PINS);
  const effects=JSON.parse(read('scene.json')).objects.flatMap(o=>o.effects||[]).filter(e=>e.file===gradient.file);
  assert.equal(effects.length,20);
  for(const effect of effects){
   assert.equal(effect.passes[0].combos.BLENDMODE,28);
   let bindings;
   assert.equal(gradient.normalize(effect,settings=>{bindings=settings.bindings;}).visible,false);
   assert.deepEqual(bindings.at(-1),{key:'visible',property:'visible',setting:effect.visible});
  }
 }finally{pkg.close();}
});
const pkgPath='C:/Program Files (x86)/Steam/steamapps/workshop/content/431960/2963605825/scene.pkg';
test('owned Lucy source graph, effective profile, tampering and ordering',{skip:!fs.existsSync(pkgPath)},()=>{
 const pkg=require('../tools/we_package.cjs').openPackage(pkgPath,n=>n),assets='C:/Program Files (x86)/Steam/steamapps/common/wallpaper_engine/assets';
 try{
  const read=n=>pkg.read(n,5e6)??(fs.existsSync(path.join(assets,n))?fs.readFileSync(path.join(assets,n)):null);
  assert.deepEqual(gradient.verifyGraph(read).sources,gradient.PINS);
  for(const n of Object.keys(gradient.PINS))assert.throws(()=>gradient.verifyGraph(k=>k===n?Buffer.from('tampered'):read(k)),/digest mismatch/);
  const obj=JSON.parse(read('scene.json')).objects.find(o=>o.id===185);
  assert.deepEqual(obj.effects.map(e=>e.id),[383,539,611]);
  assert.deepEqual(gradient.normalize(obj.effects[2]),{type:'gradientcolor',amount:28.65,hueSpeed:.039999999,oscillate:.16,opacity:.49000001,color1:[1,0,.2],color2:[0,0,1],axis:0,maskTexture:'masks/gradient_color_mask_0dd5a97f'});
 }finally{pkg.close();}
});
