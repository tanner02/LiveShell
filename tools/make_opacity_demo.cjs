'use strict';
// Entirely authored source fixture; no Workshop or installed asset is modified.
const fs=require('node:fs'),path=require('node:path'),assert=require('node:assert/strict');
const {importProject}=require('./import_we.cjs');
const destination=path.resolve(process.argv[2] || path.join(__dirname,'../work/opacity-demo'));
const root=path.join(destination,'source');
fs.mkdirSync(path.join(root,'materials'),{recursive:true});
function u32(n){const b=Buffer.alloc(4);b.writeUInt32LE(n);return b;}
function f32(n){const b=Buffer.alloc(4);b.writeFloatLE(n);return b;}
function texture(w,h,colors,animated=false){
 const body=[Buffer.from('TEXV0005\0TEXI0001\0'),...[0,animated?4:0,w,h,w,h,0].map(u32),Buffer.from('TEXB0001\0'),u32(colors.length)];
 for(const color of colors){const pixels=Buffer.alloc(w*h*4);for(let i=0;i<pixels.length;i+=4)pixels.set(color,i);body.push(u32(1),u32(w),u32(h),u32(pixels.length),pixels);}
 if(animated){body.push(Buffer.from('TEXS0003\0'),u32(colors.length),u32(w),u32(h));colors.forEach((_,i)=>body.push(u32(i),f32(1),...[0,0,w,0,0,h].map(f32)));}
 return Buffer.concat(body);
}
function json(name,data){fs.writeFileSync(path.join(root,name),JSON.stringify(data,null,2));}
const levels=[0,64,128,192,255,192,128,64];
fs.writeFileSync(path.join(root,'materials/source.tex'),texture(8,8,[[200,100,60,255]]));
fs.writeFileSync(path.join(root,'materials/mask.tex'),texture(640,360,levels.map(red=>[red,255,255,0]),true));
json('project.json',{title:'Authored animated red-mask opacity test',type:'scene',file:'scene.json',general:{properties:{}}});
json('model.json',{material:'materials/base.json',width:320,height:180});
json('materials/base.json',{passes:[{shader:'genericimage4',blending:'translucent',textures:['source']}]});
json('scene.json',{general:{orthogonalprojection:{width:320,height:180,auto:false},clearcolor:'0 0 0'},objects:[{
 id:1,name:'Masked color',image:'model.json',origin:'160 90 0',size:'320 180',scale:'1 1 1',angles:'0 0 0',alpha:1,color:'1 1 1',visible:true,
 effects:[{file:'effects/opacity/effect.json',visible:true,passes:[{constantshadervalues:{alpha:1},combos:{MASK:1},textures:[null,'mask']}]}]
}]});
const imported=importProject(root,{scratchRoot:destination});
assert.equal(imported.manifest.version,6);assert.equal(imported.manifest.assets.length,9);
const effect=imported.manifest.scene.layers[0].effects[0];assert.equal(effect.maskFrames.length,8);
const start=12+imported.bundle.readUInt32LE(8);
for(let i=0;i<8;i++){
 const asset=imported.manifest.assets[effect.maskFrames[i].asset];
 assert.equal(asset.role,'data');assert.equal(asset.width,320);assert.equal(asset.height,180);
 const pixels=imported.bundle.subarray(start+asset.offset,start+asset.offset+asset.length);
 for(let at=0;at<pixels.length;at+=4)assert.deepEqual([...pixels.subarray(at,at+4)],[levels[i],255,255,0]);
}
const out=path.join(destination,'OpacityMaskTest.lsw');
fs.writeFileSync(out,imported.bundle);fs.writeFileSync(out+'.report.json',JSON.stringify(imported.report,null,2));
console.log(JSON.stringify({out,source:root,version:imported.manifest.version,assets:imported.manifest.assets.length,maskFrames:effect.maskFrames.length,bytes:imported.bundle.length,warnings:imported.report.warnings}));
