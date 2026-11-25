'use strict';
// Reviewed five-pass Shine graph and stage-specific static controls.
const crypto = require('node:crypto');
const PINS = Object.freeze({
  "effects/shine/effect.json": "edfc688d984f578847baf73c585cf597613f95c9f880685bfa78908b0f360e95",
  "shaders/effects/shine_downsample2.vert": "4b2a12f89ffbddad5f6bd6e3d3d805194f353005b0d45a6fe6f65eb9666e0e76",
  "shaders/effects/shine_gaussian.frag": "04cada859c40c84f2952d1deb6ac5535ac8dde6ec56861dd8af33b02a145f116",
  "shaders/effects/shine_combine.vert": "cd0636f15ff19225b5cbf10af006f9fe43d99c9b782baeb1dbfe62c507816fad",
  "shaders/effects/shine_gaussian.vert": "eb4429d6729cac9ecaca72bcf29b83241ce99e9863331aac2723c3042508b044",
  "materials/effects/shine_downsample2.json": "ed244ce840aef8008dd34a7bc747cac16592be630a62077a738338a52abb95e8",
  "shaders/effects/shine_downsample2.frag": "c3e97ff70b0691eec217dc9b5c98f5121fe1f1268fbe8f9c5e396ac6ae423cea",
  "materials/effects/shine_gaussian_x.json": "ec0f14450f3dda36f96e92c409092c5a7626815600983eac07cf794efc72c647",
  "materials/effects/shine_cast.json": "b739660f1079f61dc0fd939bb0c88226cce186e1946d535484c27c7204e9c59d",
  "shaders/effects/shine_cast.vert": "22138f12ebbc365847b31e92ac9c0b8a2b86997792139a0e0d3a30f6930ab910",
  "shaders/effects/shine_cast.frag": "65b2c756f936ca17d085433cdb463fb557f94cfcf26baa1bcaa3a00db3ee6e1b",
  "materials/effects/shine_gaussian_y.json": "f1e234edb1fec55a489bca6a60beb09c835959f93e62ef771c33daaa485824ca",
  "materials/effects/shine_combine.json": "ee38edb642651f3c6dab5592e7eaf615138a921f8aca80c233f9083aaff6f102",
  "shaders/effects/shine_combine.frag": "c4bf993a2176152b0482b04818b2f6d02f2f52018e1c160463b540ede9c0cd1b",
  "shaders/common.h": "acf56edaeca256e6d40b4fc29ababe1f9742197300c418589137911bc8f82ed1",
  "shaders/common_blending.h": "f1cf5473991614784a7feafbd34c65b83a27851bfe9d763ca9c8c3fcbb2dcc6b"
});
function check(ok, message) { if (!ok) throw Error('Unsupported Shine: ' + message); }
function object(value, label) { check(value !== null && typeof value === 'object' && !Array.isArray(value), label + ' must be a static object'); return value; }
function keys(value, allowed, label) { for (const key of Object.keys(value)) check(allowed.includes(key), label + ': unexpected ' + key); }
function number(value, fallback, low, high, label) {
  if (value === undefined) return fallback;
  check(typeof value === 'number' && Number.isFinite(value) && value >= low && value <= high, label + ' outside [' + low + ', ' + high + ']'); return value;
}
function integer(value, fallback, low, high, label) { const n=number(value,fallback,low,high,label); check(Number.isInteger(n),label+' must be an integer');return n; }
function vector(value, fallback, length, low, high, label) {
  if (value === undefined) return [...fallback];
  check(typeof value!=='string'||value.trim().length>0,label+' cannot be empty');
  const parts=typeof value==='string' ? value.trim().split(/\s+/).map(x=>Number(x)) : value;
  check(Array.isArray(parts)&&parts.length===length,label+' must have '+length+' components');
  return Array.from(parts,x=>{check(typeof x==='number',label+' components must be numbers');return number(x,undefined,low,high,label);});
}
function logical(value, label) {
  check(typeof value==='string' && value.length>0 && value.length<=512 && !/[\x00-\x1f\\:*?"<>|]/.test(value) && !value.startsWith('/') && !value.split('/').some(x=>!x||x==='.'||x==='..') && !/\.(tex|json)$/i.test(value),label+' must be a canonical logical texture name');return value;
}
function verifyGraph(read) {
  check(typeof read==='function','graph reader required');const sources={};
  for (const [name,expected] of Object.entries(PINS)) {
    let raw;
    try {raw=read(name,64*1024);} catch(error) {
      if(error.code!=='ENOENT'||!name.startsWith('materials/effects/')&&!name.startsWith('shaders/effects/'))throw error;
      raw=read('effects/shine/'+name,64*1024);
    }
    check(typeof raw==='string'||Buffer.isBuffer(raw),'missing graph source '+name);
    const digest=crypto.createHash('sha256').update(raw).digest('hex');
    check(digest===expected,'graph source digest mismatch '+name);sources[name]=digest;
  }
  return {type:'shine',passes:5,sources};
}
// layer.copybackground is the effective source object flag. A stage COPYBG may
// supply the branch only when the layer flag is absent; conflicting flags fail.
function normalize(effect, layer={}) {
  object(effect,'effect');object(layer,'layer');
  keys(effect,['file','id','name','passes','visible'],'effect');
  check(effect.file===undefined||effect.file==='effects/shine/effect.json','effect file');
  check(effect.visible===undefined||typeof effect.visible==='boolean','effect visibility must be static boolean');
  if(effect.visible===false)return null;
  const passes=effect.passes===undefined?[]:effect.passes;
  check(Array.isArray(passes)&&passes.length<=5,'expected at most five authored pass overrides');
  const stages=[];
  const controls=[['raythreshold','noiseamount','noisescale','noisespeed'],['raylength','rayintensity','direction','speed','color'],['scale'],['scale'],[]];
  const combos=[['NOISE','MASK'],['EDGES','SAMPLES'],['KERNEL','VERTICAL'],['KERNEL','VERTICAL'],['BLENDMODE','COPYBG']];
  for(let i=0;i<5;i++) {
    const p=passes[i]===undefined?{}:object(passes[i],'pass'+i);
    keys(p,['id','constantshadervalues','combos','textures'],'pass'+i);
    const values=p.constantshadervalues===undefined?{}:object(p.constantshadervalues,'pass'+i+' values');
    const c=p.combos===undefined?{}:object(p.combos,'pass'+i+' combos');
    keys(values,controls[i],'pass'+i+' values');keys(c,combos[i],'pass'+i+' combos');
    const textures=p.textures===undefined?[]:p.textures;
    check(Array.isArray(textures)&&textures.length<=(i===0?3: i===4?3:1),'pass'+i+' texture layout');
    for(let slot=0;slot<textures.length;slot++) if(textures[slot]!=null) {
      // The sole Shine effect on the stock compose quad reads the entry
      // capture from the pinned combine pass's previous slot.
      if (i === 4 && slot === 1 && layer.image === 'models/util/composelayer.json' &&
          layer.copybackground === true && Number.isSafeInteger(layer.id) && layer.id >= 0 &&
          Array.isArray(layer.effects) && layer.effects.filter(stage => stage.visible !== false).length === 1 &&
          textures[slot] === '_rt_imageLayerComposite_' + layer.id + '_a') continue;
      check(i===0&&(slot===1||slot===2),'pass'+i+' cannot replace graph-bound sampler'+slot);
      logical(textures[slot],'pass'+i+' sampler'+slot);
    }
    stages.push({values,c,textures});
  }
  const [a,b,x,y,z]=stages;
  const noise=integer(a.c.NOISE,1,0,1,'NOISE');
  const maskTexture=a.textures[1]??null;
  const mask=integer(a.c.MASK,maskTexture?1:0,0,1,'MASK');
  check(Boolean(mask)===Boolean(maskTexture),'MASK and opacity mask texture disagree');
  check(noise||a.textures[2]==null,'NOISE0 cannot retain a noise texture');
  integer(x.c.VERTICAL,0,0,0,'horizontal VERTICAL');integer(y.c.VERTICAL,1,1,1,'vertical VERTICAL');
  integer(z.c.BLENDMODE,9,9,9,'BLENDMODE');
  check(layer.copybackground===undefined||typeof layer.copybackground==='boolean','copybackground must be static boolean');
  const copy=z.c.COPYBG===undefined?undefined:integer(z.c.COPYBG,0,0,1,'COPYBG');
  check(copy===undefined||layer.copybackground===undefined||Boolean(copy)===layer.copybackground,'COPYBG conflicts with layer.copybackground');
  const xs=vector(x.values.scale,[1,1],2,.01,2,'horizontal scale'),ys=vector(y.values.scale,[1,1],2,.01,2,'vertical scale');
  return {type:'shine',
    threshold:number(a.values.raythreshold,.5,0,1,'threshold'),
    noiseAmount:number(a.values.noiseamount,.4,0,1,'noiseAmount'),
    noiseScale:number(a.values.noisescale,3,0,10,'noiseScale'),
    noiseSpeed:number(a.values.noisespeed,.15,-1,1,'noiseSpeed'),
    length:number(b.values.raylength,.1,0,1,'length'),
    intensity:number(b.values.rayintensity,1,0,2,'intensity'),
    direction:number(b.values.direction,0,-64,64,'direction'),
    speed:number(b.values.speed,0,-1,1,'speed'),
    color:vector(b.values.color,[1,1,1],3,0,1,'color'),
    blurScale:[xs[0],ys[1]],
    kernels:[integer(x.c.KERNEL,0,0,2,'horizontal KERNEL'),integer(y.c.KERNEL,0,0,2,'vertical KERNEL')],
    edges:integer(b.c.EDGES,4,2,5,'EDGES'),samples:integer(b.c.SAMPLES,1,0,4,'SAMPLES'),
    noiseTexture:noise?(a.textures[2]??'util/clouds_256'):null,maskTexture,
    copyBackground:layer.copybackground??Boolean(copy)};
}
const file='effects/shine/effect.json';
const noiseSourceLimit=512*1024;
function decodeNoise(raw,parseTexture) {
  check(Buffer.isBuffer(raw)&&raw.length<=noiseSourceLimit&&crypto.createHash('sha256').update(raw).digest('hex')==='a309b47f98183083ef0648e69d53d03d3b65a1d72c3b868357907d0bffc8b38f','unrecognized default clouds256 source');
  const t=parseTexture(raw),s=t.surfaces?.[0];
  check(t.format===0&&t.flags===0&&t.fif===0xffffffff&&t.width===256&&t.height===256&&!t.frames.length&&t.surfaces.length===1&&s.width===256&&s.height===256&&Buffer.isBuffer(s.data)&&s.data.length===256*256*4,'clouds256 requires one static RGBA8 surface');
  return {width:256,height:256,images:[{width:256,height:256,data:s.data}],frames:[]};
}
module.exports={file,normalize,verifyGraph,PINS,decodeNoise,noiseSourceLimit};
