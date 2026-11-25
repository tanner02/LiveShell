'use strict';
// Authored source TEX fixture; never modifies installed wallpapers.
const fs=require('node:fs'),path=require('node:path'),assert=require('node:assert/strict');
const {importProject}=require('./import_we.cjs');
const destination=path.resolve(process.argv[2]||path.join(__dirname,'../work/waterwaves-demo'));
const root=path.join(destination,'source');fs.mkdirSync(path.join(root,'materials'),{recursive:true});
function u32(n){const b=Buffer.alloc(4);b.writeUInt32LE(n);return b;}
function texture(width,height,storageWidth,storageHeight,pixels){
 assert.equal(pixels.length,storageWidth*storageHeight*4);
 return Buffer.concat([Buffer.from('TEXV0005\0TEXI0001\0'),...[0,0,storageWidth,storageHeight,width,height,0].map(u32),
  Buffer.from('TEXB0001\0'),u32(1),u32(1),u32(storageWidth),u32(storageHeight),u32(pixels.length),pixels]);
}
function json(name,value){fs.writeFileSync(path.join(root,name),JSON.stringify(value,null,2));}
fs.writeFileSync(path.join(root,'materials/source.tex'),texture(4,1,4,1,Buffer.from([10,20,240,255,60,20,190,255,110,20,140,255,160,20,90,255])));
fs.writeFileSync(path.join(root,'materials/mask.tex'),texture(1,1,1,1,Buffer.from([255,0,0,0])));
// Logical phase content is the FIRST texel. Its padding deliberately has data.
fs.writeFileSync(path.join(root,'materials/phase.tex'),texture(1,1,2,1,Buffer.from([0,255,255,255,64,0,0,0])));
json('project.json',{title:'Authored waterwaves mask and phase-padding test',type:'scene',file:'scene.json',general:{properties:{}}});
json('model.json',{material:'materials/base.json',autosize:true,cropoffset:'0 0',width:4,height:1});
json('materials/base.json',{passes:[{shader:'genericimage4',blending:'translucent',cullmode:'nocull',depthtest:'disabled',depthwrite:'disabled',textures:['source']}]});
json('scene.json',{general:{orthogonalprojection:{width:320,height:180,auto:false},clearcolor:'0 0 0'},objects:[{
 id:1,image:'model.json',origin:'160 90 0',size:'4 1',scale:'80 180 1',angles:'0 0 0',alpha:1,color:'1 1 1',visible:true,
 effects:[{file:'effects/waterwaves/effect.json',visible:true,passes:[{constantshadervalues:{speed:1,scale:0,strength:.5},
  combos:{MASK:1,TIMEOFFSET:1},textures:[null,'mask','phase']}]}]
}]});
const imported=importProject(root,{scratchRoot:destination});
assert.equal(imported.manifest.version,7);assert.equal(imported.manifest.assets.length,3);
const effect=imported.manifest.scene.layers[0].effects[0];assert.equal(effect.type,'waterwaves');
assert.deepEqual(effect.timeOffsetUvScale,[1,1]);
const phase=imported.manifest.assets[effect.timeOffset];assert.equal(phase.width,2);assert.equal(phase.height,1);assert.equal(phase.role,'data');
const start=12+imported.bundle.readUInt32LE(8);
assert.deepEqual(imported.bundle.subarray(start+phase.offset,start+phase.offset+phase.length),Buffer.from([0,255,255,255,64,0,0,0]));
const out=path.join(destination,'WaterwavesTest.lsw');fs.writeFileSync(out,imported.bundle);
fs.writeFileSync(out+'.report.json',JSON.stringify(imported.report,null,2));
console.log(JSON.stringify({out,source:root,version:7,bytes:imported.bundle.length,assets:3,warnings:imported.report.warnings}));
