'use strict';
const assert = require('node:assert/strict');
const { buildScene } = require('../tools/we_scene.cjs');
const {collectSceneScripts}=require('../tools/we_scenescript.cjs');
const {lookup}=require('../tools/we_effect_bindings.cjs');
function value(v, fallback) { return v === undefined ? fallback : v && typeof v === 'object' && 'value' in v ? v.value : v; }
function number(v, fallback) { const n = Number(value(v, fallback)); assert(Number.isFinite(n)); return n; }
function vector(v, fallback) {
  v = value(v, fallback);
  const result = Array.isArray(v) ? v : typeof v === 'string' ? v.split(/\s+/).map(Number) : fallback;
  assert(result.every(Number.isFinite)); return result;
}
function image(id, extra = {}) { return { id, image: 'model', ...extra }; }
function run(objects, options = {}) {
  const warnings = [], payload = [], reads = [], conversions = [], caps = [], requests = [];
  const manifest = { assets: [], scene: { width: 3840, height: 2160, clearcolor: [0, 0, 0, 1], layers: [] } };
  const material = { passes: [{ shader: 'genericimage4', textures: ['test'], blending: 'translucent' }] };
  const files = { model: { material: 'material' }, material, ...options.files };
  const io = { value, number, vector, payload, scratch: 'unused', partial: !!options.partial, textureResolution: options.textureResolution,
    safeName(name) { assert(!name.includes('..')); return name; },
    warn(message) { warnings.push(message); },
    json(name) { assert(files[name], 'Missing fake JSON ' + name); return files[name]; },
    read(name, maxBytes) { assert.equal(maxBytes, 256 * 1024 * 1024); reads.push(name); assert(!options.missing?.includes(name), 'Missing texture ' + name); return Buffer.from(name); },
    parseTexture(bytes, opts) { assert.deepEqual(opts, { lazy: true }); const converted = options.textures?.[bytes.toString()] || options.converted; return { name: bytes.toString(), frames: converted?.frames || [], frameWidth: converted?.width || 200, frameHeight: converted?.height || 100, ...options.parsed?.[bytes.toString()] }; },
    convertTextureFrames(tex, scratch, limits) {
      conversions.push(tex.name); caps.push(limits); requests.push(tex);
      if (options.convert) return options.convert(tex);
      return options.textures?.[tex.name] || options.converted || { width: 200, height: 100,
        images: [{ width: 1, height: 1, data: Buffer.alloc(4) }], frames: [] };
    }
  };
  if (options.initialPayload) payload.push(options.initialPayload);
  if (options.capture) options.capture({ manifest, payload });
  buildScene({ objects, general: options.general || {} }, manifest, io);
  return { manifest, warnings, payload, reads, conversions, caps, requests };
}


let checks=0;function check(ok,msg){checks++;assert(ok,msg);}
const code="export function update(value){ return shared.enabled ? 1 : 0; }", other="export function update(value){return value;}";
function opacity(alpha,extra={}){return {file:'effects/opacity/effect.json',passes:[{constantshadervalues:{alpha}}],...extra};}
function convert(effects,extra={}){
 const obj=image(11,{effects,...extra});const built=run([obj]);
 collectSceneScripts({objects:[obj]},built.manifest,{general:{properties:{opacity:{type:'slider',value:.42}}}},{warn:x=>built.warnings.push(x),value,number,vector,read(){throw Error('unexpected module file read');},safeName:x=>x});
 return {...built,obj,scripting:built.manifest.scene.scripting};
}
const wrap={value:.01,script:code,scriptproperties:{flag:{value:1}}};
const unknown={file:'effects/unknown/effect.json'},identity={file:'effects/pulse/effect.json'};
const user={value:.2,user:'opacity'};
const a=convert([unknown,identity,opacity(wrap),opacity(user)]);assert.equal(a.manifest.version,70,'script callback source schema');checks++;
check(a.manifest.scene.layers[0].effects.length===2,'omitted and identity effects removed');
check(a.scripting.bindings.length===1&&a.scripting.bindings[0].owner==='effect'&&a.scripting.bindings[0].effect===0,'script addresses final index zero');
check(a.scripting.users.length===1&&a.scripting.users[0].owner==='effect'&&a.scripting.users[0].effect===1,'user addresses final index one');
check(a.scripting.modules.length===1&&a.scripting.modules[0].source===code,'exact source preserved');
check(a.scripting.bindings[0].overrides===wrap.scriptproperties,'same inert overrides');
check(!a.warnings.some(s=>/objects.11.effects.2.passes.0.constantshadervalues.alpha/.test(s)),'only mapped path warning suppressed');
check(!a.warnings.some(s=>/Opacity effect property scripts/.test(s)),'mapped scalar no static retention warning');
check(a.warnings.some(s=>/Unsupported effect omitted/.test(s))&&a.warnings.some(s=>/Identity white/.test(s)),'unrelated omissions retained');
const serialized=JSON.parse(JSON.stringify(a.manifest));check(!JSON.stringify(serialized).includes('sourceIndex')&&!JSON.stringify(serialized).includes('sourceEffect'),'no temporary mapping metadata serialized');
check(lookup(a.manifest.scene.layers[0].effects[0]).sourceIndex===2,'association preserves original position');
const b=convert([opacity({value:.1,script:code}),opacity({value:.7,script:code})]);check(b.scripting.bindings.length===2&&b.scripting.bindings[1].effect===1&&b.scripting.modules.length===1,'two independent targets share exact deduped source');
const c=convert([opacity({value:.1,script:code})],{alpha:{value:.5,script:other}});check(c.scripting.bindings[0].owner==='layer'&&c.scripting.bindings[1].owner==='effect','layer-before-effect deterministic policy');
for(const raw of [
 opacity(wrap,{visible:{value:true,user:'show'}}),opacity({value:.1,script:code,animation:{keys:[]}}),
 opacity(wrap,{passes:[{combos:{MASK:1},textures:['','mask'],constantshadervalues:{alpha:wrap}}]})]){
 const x=convert([raw]);check(!x.scripting?.bindings.some(b=>b.owner==='effect'),'unsupported branch remains unmapped');check(x.warnings.some(s=>s.includes('constantshadervalues.alpha')&&s.includes('Unsupported SceneScript')),'nested unmapped script still diagnosed');check(x.warnings.some(s=>/Opacity effect property scripts/.test(s)),'static-default warning preserved');
}
const d=convert([opacity({value:.8})]);check(d.manifest.version<12&&!d.scripting,'static alpha does not require new schema/script host');
const pref={value:.1,script:code};const e=convert([{file:'effects/opacity/effect.json',passes:[{constantshadervalues:{ui_editor_properties_alpha:pref}}]}]);check(e.scripting.bindings[0].owner==='effect'&&!e.warnings.some(s=>s.includes('Unsupported SceneScript')),'prefixed alpha path maps exactly');
const f=convert([opacity({value:1,script:code},{visible:false}),opacity(wrap)]);check(f.scripting.bindings.length===1&&f.scripting.bindings[0].effect===0,'hidden omission does not shift binding');check(f.warnings.some(s=>s.includes('effects.0.passes.0.constantshadervalues.alpha')),'hidden source script diagnosed without native target');

const droppedObject=image(11,{effects:[opacity(wrap)]}), retainedObject=image(22);
const dropped=run([droppedObject,retainedObject]);dropped.manifest.scene.layers.splice(0,1);
collectSceneScripts({objects:[droppedObject,retainedObject]},dropped.manifest,{}, {warn:x=>dropped.warnings.push(x),value,number,vector,read(){throw Error('unexpected read');},safeName:x=>x});
check(!dropped.manifest.scene.scripting?.bindings.some(x=>x.owner==='effect'),'dropped native layer cannot inherit association from discarded normalized object');
check(dropped.warnings.some(x=>x.includes('objects.11.effects.0.passes.0.constantshadervalues.alpha')),'dropped layer script warning remains');
function manyBindings(count){
 const objects=Array.from({length:count},(_,i)=>image(100+i,{effects:Array.from({length:16},()=>opacity({value:.1,script:code}))}));const b=run(objects);
 collectSceneScripts({objects},b.manifest,{}, {warn:x=>b.warnings.push(x),value,number,vector,read(){throw Error('unexpected read');},safeName:x=>x});return b;
}
const max=manyBindings(32);check(max.manifest.scene.scripting.bindings.length===512&&max.manifest.scene.scripting.modules.length===1,'inclusive512 effect bindings and exact source dedup');
check(max.manifest.scene.scripting.bindings[511].node===31&&max.manifest.scene.scripting.bindings[511].effect===15,'last source maps exact final normalized slot');
assert.throws(()=>manyBindings(33),/Too many SceneScript bindings/);checks++;
const excessiveSource='x'.repeat(256*1024+1);assert.throws(()=>convert([opacity({value:.5,script:excessiveSource})]),/source exceeds 256KiB/);checks++;
function manyUsers(effectUser){
 const wrapper=v=>({value:v,user:'p'});
 const objects=Array.from({length:512},(_,i)=>({id:1000+i,...(i<128?{image:'model'}:{}),origin:wrapper('0 0 0'),scale:wrapper('1 1 1'),angles:wrapper('0 0 0'),visible:wrapper(true),alpha:wrapper(1),color:wrapper('1 1 1'),...(i===0&&effectUser?{effects:[opacity({value:.5,user:'p'})]}:{})}));const b=run(objects);
 collectSceneScripts({objects},b.manifest,{}, {warn:x=>b.warnings.push(x),value,number,vector,read(){throw Error('unexpected read');},safeName:x=>x});return b;
}
check(manyUsers(false).manifest.scene.scripting.users.length===3072,'inclusive legacy3072 users');assert.throws(()=>manyUsers(true),/Too many SceneScript user bindings/);checks++;
// A JSON own __proto__ key must remain inert unknown metadata, not become a
// prototype from which the normalization/association code reads an alpha script.
const unexpected='export function update(){return .77;}';
for(const alias of ['alpha','ui_editor_properties_alpha']){
 const constants=JSON.parse('{"__proto__":{'+JSON.stringify(alias)+':{"value":0.1,"script":'+JSON.stringify(unexpected)+'}}}');
 const result=convert([{file:'effects/opacity/effect.json',passes:[{constantshadervalues:constants}]}]);
 check(result.manifest.scene.layers[0].effects[0].alpha===1,'prototype payload cannot supply initial '+alias);
 check(!result.scripting?.bindings.some(b=>b.owner==='effect')&&!result.scripting?.modules.length,'prototype payload cannot become binding/module '+alias);
 check(result.warnings.some(w=>w.includes('constantshadervalues.__proto__.'+alias)&&w.includes('Unsupported SceneScript')),'prototype nested script warning remains '+alias);
}
for(const alias of ['alpha','ui_editor_properties_alpha']){
 const constants=JSON.parse('{"__proto__":{"alpha":{"value":0.1,"script":'+JSON.stringify(unexpected)+'}}}');
 constants[alias]={value:.23,script:code};
 const result=convert([{file:'effects/opacity/effect.json',passes:[{constantshadervalues:constants}]}]);
 check(result.manifest.scene.layers[0].effects[0].alpha===.23,'legitimate own '+alias+' remains authoritative');
 check(result.scripting.bindings.length===1&&result.scripting.bindings[0].owner==='effect'&&result.scripting.modules.length===1&&result.scripting.modules[0].source===code,'only legitimate own '+alias+' maps');
 check(result.warnings.some(w=>w.includes('constantshadervalues.__proto__.alpha'))&&!result.warnings.some(w=>w.includes('constantshadervalues.'+alias+':')),'suppress only exact mapped own path '+alias);
}
console.log('effect_alpha_import PASS checks='+checks);

