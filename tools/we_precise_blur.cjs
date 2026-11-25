'use strict';
const {createHash} = require('node:crypto');
const FILE = 'effects/blurprecise/effect.json';
const PINS = Object.freeze([
  [FILE, '016c3261f98cc56848bb198b06e4432d3a53c6d553b7c4e0a38e758d0af5e193'],
  ['effects/blurprecise/materials/effects/blur_precise_gaussian_x.json', '4af3b4bbf926f07428afcbe954c2d67ac1e9f4c464847ba3cf4577e6729143c2'],
  ['effects/blurprecise/materials/effects/blur_precise_gaussian_y.json', '25b4cda43d18fb98c78d48da845cb097edbfcc728124c6ecce434ff6800b8436'],
  ['effects/blurprecise/shaders/effects/blur_precise_gaussian.vert', '4900e7a84bc5c1dc6e9d3b95a1c1862638a3ced4408a9bd17962be55149a10ec'],
  ['effects/blurprecise/shaders/effects/blur_precise_gaussian.frag', '7d613ded8d61b1ca68b109d84a8f7f68d2901c65268af7e0ea7628adeb07b16f'],
  ['shaders/common_blur.h', 'b594e72584c3f9d2dff8ecb74cf71ac8e5b3e0ab7e57f9fd0dd1d964269cbc2e']
].map(Object.freeze));
const verified = new WeakSet();
const own = (o,k) => Object.prototype.hasOwnProperty.call(o,k);
const fail = message => { throw new Error(message); };
function record(o, allowed, label) {
  if (!o || typeof o !== 'object' || ![Object.prototype,null].includes(Object.getPrototypeOf(o))) fail(`${label}: expected plain record`);
  for (const k of Reflect.ownKeys(o)) {
    if (typeof k !== 'string' || !allowed.includes(k)) fail(`${label}: unsupported field ${String(k)}`);
    if (!own(Object.getOwnPropertyDescriptor(o,k),'value')) fail(`${label}: accessor unsupported`);
  }
}
function array(a, max, label) {
  if (!Array.isArray(a) || Object.getPrototypeOf(a) !== Array.prototype || a.length > max) fail(`${label}: invalid array`);
  for (const k of Reflect.ownKeys(a)) {
    if (k === 'length') continue;
    if (typeof k !== 'string' || !/^(0|[1-9][0-9]*)$/.test(k) || Number(k) >= a.length || !own(Object.getOwnPropertyDescriptor(a,k),'value')) fail(`${label}: invalid array property`);
  }
  for(let i=0;i<a.length;i++) if(!own(a,i)) fail(`${label}: sparse array`);
}
function freeze(o) { if(o && typeof o==='object') { for(const v of Object.values(o)) freeze(v); Object.freeze(o); } return o; }
function exact(actual,expected,label) { if(JSON.stringify(actual)!==JSON.stringify(expected)) fail(`known precise blur ${label}: unexpected graph structure`); }

// This is the only I/O boundary. Fixed names, raw-byte pins, no include resolution.
function loadKnownPreciseBlur({read,safeName}) {
  if(typeof read!=='function' || typeof safeName!=='function') fail('known precise blur requires read/safeName callbacks');
  const bytes=[]; let total=0;
  for(const [name,sha256] of PINS) {
    if(safeName(name)!==name) fail(`known precise blur unsafe fixed name: ${name}`);
    const raw=read(name,64*1024);
    if(!Buffer.isBuffer(raw) && !(raw instanceof Uint8Array)) fail(`known precise blur missing/non-byte member: ${name}`);
    const length=raw.byteLength;
    if(length>64*1024 || total+length>256*1024) fail(`known precise blur read budget exceeded: ${name}`);
    const b=Buffer.from(raw); total+=b.length;
    if(createHash('sha256').update(b).digest('hex')!==sha256) fail(`known precise blur SHA256 mismatch: ${name}`);
    bytes.push(b);
  }
  const [graph,h,v]=bytes.slice(0,3).map(b=>JSON.parse(b.toString('utf8')));
  exact(graph.passes,[{material:'materials/effects/blur_precise_gaussian_x.json',target:'_rt_FullCompoBuffer1'},{material:'materials/effects/blur_precise_gaussian_y.json',bind:[{name:'_rt_FullCompoBuffer1',index:0},{name:'previous',index:1}]}],'passes');
  exact(graph.fbos,[{name:'_rt_FullCompoBuffer1',format:'rgba_backbuffer'}],'framebuffer');
  exact(graph.dependencies,['materials/effects/blur_precise_gaussian_x.json','materials/effects/blur_precise_gaussian_y.json','shaders/effects/blur_precise_gaussian.frag','shaders/effects/blur_precise_gaussian.vert'],'source paths');
  const base={shader:'effects/blur_precise_gaussian',blending:'normal',depthtest:'disabled',depthwrite:'disabled',cullmode:'nocull'};
  exact(h,{passes:[base]},'horizontal material');
  exact(v,{passes:[{...base,combos:{VERTICAL:1,ENABLEMASK:1}}]},'vertical material');
  const descriptor=freeze({file:FILE,sourceFormat:'rgba_backbuffer',sources:PINS.map(([path,sha256])=>({path,sha256})),defaults:{kernel:0,blurAlpha:1,mask:0,scale:[1,1]},sourceEngineDefaults:'unknown'});
  verified.add(descriptor); return descriptor;
}
function metadata(o,label) {
  if(own(o,'id') && (!Number.isSafeInteger(o.id) || o.id<0)) fail(`${label}: invalid metadata id`);
  if(own(o,'name') && (typeof o.name!=='string' || o.name.length>1024)) fail(`${label}: invalid metadata name`);
}
function combo(x,label) {
  if(typeof x==='string' && /^[012]$/.test(x)) return Number(x);
  if(typeof x==='number' && Number.isInteger(x) && x>=0 && x<=2) return x;
  fail(`${label}: unsupported static combo value`);
}
function scalePair(x,label) {
  if(typeof x==='string') {
    if(x.length>128 || !/^\s*[+-]?(?:\d+(?:\.\d*)?|\.\d+)\s+[+-]?(?:\d+(?:\.\d*)?|\.\d+)\s*$/.test(x)) fail(`${label}: invalid decimal pair`);
    x=x.trim().split(/\s+/).map(Number);
  }
  array(x,2,label);
  if(x.length!==2 || x.some(n=>typeof n!=='number' || !Number.isFinite(n) || n<0.01 || n>2)) fail(`${label}: scale must be two finite numbers in [.01,2]`);
  return [x[0],x[1]];
}
function scale(x,label,properties,bindings) {
  if(!x || typeof x!=='object' || Array.isArray(x)) return scalePair(x,label);
  record(x,['value','user'],label);
  if(!own(x,'value')) fail(`${label}: missing saved value`);
  const saved=scalePair(x.value,label);
  if(!own(x,'user')) return saved;
  const name=x.user;
  if(typeof name!=='string' || !name.trim() || name.length>128 || !name.isWellFormed() || name.includes('\0'))
    fail(`${label}: invalid direct user binding`);
  const declared=properties && Object.getOwnPropertyDescriptor(properties,name);
  if(!declared) {
    bindings.add(`scale uses the authored value for undeclared user setting ${JSON.stringify(name)}.`);
    return saved;
  }
  const definition=declared.value;
  if(!definition || typeof definition!=='object' || ![Object.prototype,null].includes(Object.getPrototypeOf(definition)))
    fail(`${label}: invalid user property definition`);
  const setting=Object.getOwnPropertyDescriptor(definition,'value');
  if(!setting || !own(setting,'value')) fail(`${label}: missing user property value`);
  const value=setting.value;
  const slider=Object.getOwnPropertyDescriptor(definition,'type')?.value==='slider';
  const effective=scalePair(slider && typeof value==='number' ? [value,value] : value,label);
  bindings.add(`scale uses the import-time value of user setting ${JSON.stringify(name)}.`);
  return effective;
}
function stage(pass,index,properties,bindings) {
  record(pass,['id','name','combos','constantshadervalues','textures'],`pass ${index}`); metadata(pass,`pass ${index}`);
  const c={KERNEL:0,BLURALPHA:1,MASK:0,VERTICAL:index,ENABLEMASK:index,VERSION:0};
  if(own(pass,'combos')) {
    record(pass.combos,Object.keys(c),`pass ${index} combos`);
    for(const k of Object.keys(pass.combos)) c[k]=combo(pass.combos[k],`pass ${index} ${k}`);
  }
  if(c.BLURALPHA>1) fail(`pass ${index}: unsupported BLURALPHA=${c.BLURALPHA}`);
  for(const [k,want] of [['MASK',0],['VERTICAL',index],['ENABLEMASK',index],['VERSION',0]]) if(c[k]!==want) fail(`pass ${index}: unsupported ${k}=${c[k]}`);
  let s=[1,1];
  if(own(pass,'constantshadervalues')) {
    const values=pass.constantshadervalues;
    record(values,['scale','ui_editor_properties_scale'],`pass ${index} constants`);
    const pairs=Object.keys(values).map(k=>scale(values[k],`pass ${index} ${k}`,properties,bindings));
    if(pairs.length===2 && (pairs[0][0]!==pairs[1][0] || pairs[0][1]!==pairs[1][1])) fail(`pass ${index}: conflicting scale aliases`);
    if(pairs.length) s=pairs[0];
  }
  if(own(pass,'textures') && pass.textures!==null) {
    array(pass.textures,3,`pass ${index} textures`);
    for(const t of pass.textures) {
      if(t===null || t==='') continue;
      record(t,['name'],`pass ${index} texture`);
      if(!own(t,'name') || t.name!=='') fail(`pass ${index}: assigned texture unsupported`);
    }
  }
  return {kernel:c.KERNEL,blurAlpha:c.BLURALPHA,scale:s};
}
function normalizePreciseBlur(effect,definition,{objectID,sourceIndex,properties}={}) {
  const owner=typeof objectID==='number' && Number.isSafeInteger(objectID)?String(objectID):'?';
  const index=typeof sourceIndex==='number' && Number.isSafeInteger(sourceIndex)?String(sourceIndex):'?';
  const prefix=`Object ${owner} effect ${index}: `;
  try {
    if(!definition || !verified.has(definition)) fail('known precise blur definition is not verified');
    record(effect,['file','id','name','visible','passes'],'effect'); metadata(effect,'effect');
    if(!own(effect,'file') || effect.file!==FILE) fail('effect: expected exact builtin file');
    if(own(effect,'visible') && typeof effect.visible!=='boolean') fail('effect: dynamic/nonboolean visibility unsupported');
    const passes=own(effect,'passes')?effect.passes:[]; array(passes,2,'effect passes');
    const bindings=new Set();
    const h=stage(passes.length>0?passes[0]:{},0,properties,bindings);
    const v=stage(passes.length>1?passes[1]:{},1,properties,bindings);
    if(h.kernel!==v.kernel) fail('stage kernels disagree');
    // The pinned vertical pass binds the original input at texture slot 1.
    // Its alpha replacement makes the horizontal alpha immaterial to the result.
    const preserveAlpha=v.blurAlpha===0;
    if(h.blurAlpha===0 && !preserveAlpha) fail('horizontal-only BLURALPHA=0 uses an implicit texture binding');
    if(own(effect,'visible') && effect.visible===false) return {kind:'disabled'};
    const normalized={type:'blurprecise',kernel:[13,7,3][h.kernel],scale:[h.scale[0],v.scale[1]]};
    if(preserveAlpha) normalized.preserveAlpha=true;
    return {kind:'accepted',effect:normalized,minimumVersion:preserveAlpha?108:14,
      warnings:[prefix+'precise blur reconstructed with assumptions: source-sized straight RGBA8, per-axis quantized linear/clamp filtering; builtin framebuffer, sampler/implicit routing and geometry defaults remain unknown; this is not a WE parity claim.',
        ...Array.from(bindings,message=>prefix+'precise blur '+message+' Runtime property changes are unsupported.')],
      provenance:{file:FILE,objectID,sourceIndex,sourceFormat:definition.sourceFormat,sourceEngineDefaults:'unknown',sources:definition.sources}};
  } catch(e) { return {kind:'unsupported',reason:prefix+(e instanceof Error?e.message:'invalid precise blur controls')}; }
}
module.exports={loadKnownPreciseBlur,normalizePreciseBlur};
