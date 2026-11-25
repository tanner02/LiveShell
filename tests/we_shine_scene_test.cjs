'use strict';
const assert=require('node:assert/strict');
const shine=require('../tools/we_shine.cjs');
const {buildScene}=require('../tools/we_scene.cjs');
const originalVerify=shine.verifyGraph;
function run(objects,options={}) {
 const manifest={assets:[],scene:{width:2560,height:1440,layers:[]}},payload=[],warnings=[],caps=[],reads=[];
 const value=(v,f)=>v===undefined?f:v;
 const vector=(v,f)=>v===undefined?f:typeof v==='string'?v.split(/\s+/).map(Number):v;
 const files={model:{material:'material'},material:{passes:[{shader:'genericimage2',textures:['color'],blending:'translucent'}]},...options.files};
 shine.verifyGraph=options.badGraph?()=>{throw Error('graph digest mismatch');}:()=>{};
 try{
 buildScene({objects},manifest,{json:n=>files[n],read:n=>{reads.push(n);return Buffer.from(n);},parseTexture:b=>({name:b.toString(),width:6,height:3,frames:options.badMask&&b.toString().includes('mask')?[{}]:[],surfaces:[{width:8,height:4}]}),
  convertTextureFrames:(t,s,c)=>{caps.push({name:t.name,options:c});return {width:t.width,height:t.height,frames:[],images:[{width:t.width,height:t.height,data:Buffer.alloc(t.width*t.height*4,73)}]};},
  value,vector,number:(v,f)=>v===undefined?f:v,payload,scratch:'unused',warn:w=>warnings.push(w),safeName:n=>n,partial:true});
 }finally{shine.verifyGraph=originalVerify;}
 return {manifest,payload,warnings,caps,reads};
}
const custom={file:shine.file,passes:[{textures:[null,'masks/red','noise/custom']} ]};
const image=(id,extra={})=>({id,image:'model',...extra});
const result=run([image(1,{copybackground:true,effects:[{file:'effects/opacity/effect.json',passes:[{constantshadervalues:{alpha:.5}}]},custom,{file:'effects/spin/effect.json'}]})]);
assert.equal(result.manifest.version,18);
const effects=result.manifest.scene.layers[0].effects;
assert.deepEqual(effects.map(e=>e.type),['opacity','shine','spin']);
assert.deepEqual(effects[1],{type:'shine',threshold:.5,noiseAmount:.4,noiseScale:3,noiseSpeed:.15,length:.1,intensity:1,direction:0,speed:0,color:[1,1,1],blurScale:[1,1],kernels:[0,0],edges:4,samples:1,copyBackground:true,noise:1,mask:2});
assert.deepEqual(result.manifest.assets.map(a=>a.role),[undefined,'data','data']);
assert.deepEqual(result.manifest.assets.slice(1).map(a=>[a.width,a.height]),[[6,3],[6,3]]);
assert(result.caps.slice(1).every(c=>c.options.preserveResolution===true));
assert.equal(result.payload[2][0],73); // Mask is preserved as source data; renderer samples red.
const disabled=run([image(1,{effects:[{file:shine.file,passes:[{combos:{NOISE:0}}]}]})]);
assert.equal(disabled.manifest.scene.layers[0].effects[0].noise,-1);
assert.equal(disabled.manifest.scene.layers[0].effects[0].mask,-1);
const rollback=run([image(1,{effects:[custom]}),image(2,{effects:[{file:shine.file,passes:[{textures:[null,null,'noise/custom']}]}]})],{badMask:true});
assert.deepEqual(rollback.manifest.scene.layers.map(l=>l.effects.map(e=>e.type)),[[],['shine']]);
assert.equal(rollback.manifest.assets.length,2);
assert.equal(rollback.manifest.scene.layers[1].effects[0].noise,1);
assert.equal(rollback.reads.filter(n=>n==='materials/noise/custom.tex').length,2);
for(const extra of [{perspective:true},{angles:'1 0 0'}]) {
 const x=run([image(1,{...extra,effects:[custom]})]);
 assert.equal(x.manifest.version,2);assert.equal(x.manifest.scene.layers[0].effects.length,0);
 assert(x.warnings.some(w=>w.includes('planar image quad')));
}
const untrusted=run([image(1,{effects:[custom]})],{badGraph:true});
assert.equal(untrusted.manifest.assets.length,1);assert(untrusted.warnings.some(w=>w.includes('graph digest mismatch')));
const comp=run([{id:2,image:'models/util/projectlayer.json',effects:[custom]}],{files:{'models/util/projectlayer.json':{passthrough:true}}});
assert(comp.warnings.some(w=>w.includes('Unsupported composition layer: graph source digest mismatch')));
console.log('Shine schema18 image integration, effect ordering, data maps, unsupported layers and rollback passed.');
