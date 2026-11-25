'use strict';
const assert=require('node:assert/strict');
const fs=require('node:fs');
const path=require('node:path');
const {loadKnownPreciseBlur:load,normalizePreciseBlur:normalize}=require('../tools/we_precise_blur.cjs');
const root=path.resolve(process.argv[2]||path.join(__dirname,'../../precise-blur-import-draft-v2/fixtures'));
const calls=[];
const read=(name,max)=>{calls.push([name,max]);return fs.readFileSync(path.join(root,name));};
const safeName=n=>n;
const definition=load({read,safeName});
let cases=0;
function test(name,fn){fn();cases++;console.log(`ok ${cases} - ${name}`);}
const effect=()=>({file:'effects/blurprecise/effect.json'});
const n=(e,d=definition)=>normalize(e,d,{objectID:257,sourceIndex:2});
function bad(e,pattern){const r=n(e);assert.equal(r.kind,'unsupported');assert.match(r.reason,/Object 257 effect 2:/);if(pattern)assert.match(r.reason,pattern);}
function accepted(e,kernel=13,scale=[1,1]) {const before=JSON.stringify(e);const r=n(e);assert.equal(r.kind,'accepted',r.reason);assert.deepEqual(r.effect,{type:'blurprecise',kernel,scale});assert.equal(r.minimumVersion,14);assert.equal(JSON.stringify(e),before);assert.match(r.warnings[0],/assumptions.*source-sized straight RGBA8.*linear\/clamp.*unknown.*not a WE parity claim/);return r;}
test('loader fixed six paths, read bounds, immutable private descriptor',()=>{assert.equal(calls.length,6);assert(calls.every(c=>c[1]===65536));assert.equal(calls[5][0],'shaders/common_blur.h');assert(Object.isFrozen(definition));assert(Object.isFrozen(definition.sources[0]));assert(Object.isFrozen(definition.defaults.scale));assert.equal(n(effect(),JSON.parse(JSON.stringify(definition))).kind,'unsupported');assert.equal(n(effect(),Object.freeze({...definition})).kind,'unsupported');});
test('missing member fails',()=>assert.throws(()=>load({read(){throw Error('missing');},safeName}),/missing/));
test('non-byte callback result fails',()=>assert.throws(()=>load({read:()=>'',safeName}),/non-byte/));
test('unsafe fixed lookup fails before read',()=>assert.throws(()=>load({read:()=>assert.fail(),safeName:()=>false}),/unsafe/));
test('oversize callback rejected independently',()=>assert.throws(()=>load({read:()=>Buffer.alloc(65537),safeName}),/budget/));
test('oversize callback rejected before byte copy',()=>{const oversized=Buffer.alloc(65537);const original=Buffer.from;let copies=0;Buffer.from=function(...args){copies++;return original.apply(this,args);};try{assert.throws(()=>load({read:()=>oversized,safeName}),/budget/);assert.equal(copies,0);}finally{Buffer.from=original;}});
test('changed JSON raw bytes rejected',()=>assert.throws(()=>load({read:(name)=>Buffer.concat([read(name),Buffer.from(' ')]),safeName}),/SHA256 mismatch/));
test('changed shared include rejected without pin replacement',()=>assert.throws(()=>load({read:name=>name==='shaders/common_blur.h'?Buffer.from('changed'):read(name),safeName}),/SHA256 mismatch: shaders\/common_blur.h/));
test('default and absent/empty/one pass fill',()=>{accepted(effect());accepted({...effect(),passes:[]});accepted({...effect(),passes:[{}]});accepted({...effect(),passes:[{constantshadervalues:{scale:[1.4,1.8]}}]},13,[1.4,1]);});
test('all kernels and canonical digit strings',()=>{for(const [combo,kernel] of [[0,13],[1,7],[2,3],['0',13],['1',7],['2',3]])accepted({...effect(),passes:[{combos:{KERNEL:combo}},{combos:{KERNEL:combo}}]},kernel);});
test('per-axis resolution allows differing inactive scale components',()=>accepted({...effect(),passes:[{constantshadervalues:{scale:[1.41,0.3]}},{constantshadervalues:{ui_editor_properties_scale:{value:'0.8 1.55'}}}]},13,[1.41,1.55]));
test('scale aliases may agree and endpoints accepted',()=>accepted({...effect(),passes:[{constantshadervalues:{scale:[0.01,2],ui_editor_properties_scale:'0.01 2'}},{constantshadervalues:{scale:[2,2]}}]},13,[0.01,2]));
test('five saved Cat overrides default to kernel 13',()=>{const cat=JSON.parse(fs.readFileSync(path.join(root,'cat-blur-overrides.json')));const scales=[1.41,1.55,1.55,1.27,1];assert.equal(cat.length,5);assert.deepEqual(cat.map((row,i)=>{const r=accepted(row.effect,13,[scales[i],scales[i]]);return [row.ownerId,r.effect.scale[0]];}),[[197,1.41],[254,1.55],[257,1.55],[273,1.27],[117,1]]);});
test('inert Chinese/empty names and id zero',()=>accepted({...effect(),id:0,name:'中文',passes:[{id:0,name:''},{id:9,name:'中文'}]}));
test('null prototype plain records accepted',()=>accepted(Object.assign(Object.create(null),effect())));
test('empty texture slots accepted',()=>accepted({...effect(),passes:[{textures:[null,'',{name:''}]},{textures:null}]}));
test('literal hidden validated then disabled',()=>assert.deepEqual(n({...effect(),visible:false}),{kind:'disabled'}));
test('hidden does not conceal unknown/dynamic controls',()=>{bad({...effect(),visible:false,source:'x'});bad({...effect(),visible:false,passes:[{combos:{KERNEL:{value:0}}}]});bad({...effect(),visible:false,passes:[{constantshadervalues:{scale:'bad'}}]});});
test('dynamic or coercible visibility rejected',()=>{for(const visible of [{value:false},{value:true,script:'x'},null,0,'false',[]])bad({...effect(),visible});});
test('semantic override fields rejected at all levels',()=>{for(const k of ['preciseBlurGraph','source','bind','material','shader','constructor','toString']){bad({...effect(),[k]:{}});bad({...effect(),passes:[{[k]:{}}]});}});
test('unknown constants/combos rejected',()=>{bad({...effect(),passes:[{constantshadervalues:{foo:1}}]});for(const k of ['OTHER','constructor','toString'])bad({...effect(),passes:[{combos:{[k]:0}}]});});
test('prototype property names and inherited records rejected',()=>{bad(JSON.parse('{"file":"effects/blurprecise/effect.json","__proto__":{}}'));bad(Object.create(effect()));bad({...effect(),passes:[Object.create({combos:{KERNEL:0}})]});});
test('getters rejected without execution',()=>{const e=effect();Object.defineProperty(e,'visible',{get(){assert.fail('getter executed');},enumerable:true});bad(e,/accessor/);});
test('inherited false on Object.prototype is not a control',()=>{Object.prototype.visible=false;try{accepted(effect());}finally{delete Object.prototype.visible;}});
test('wrong stage flags/mask/alpha/version reject',()=>{for(const [key,value] of [['VERTICAL',1],['ENABLEMASK',1],['MASK',1],['BLURALPHA',2],['VERSION',1]])bad({...effect(),passes:[{combos:{[key]:value}}]});for(const key of ['VERTICAL','ENABLEMASK'])bad({...effect(),passes:[{},{combos:{[key]:0}}]});bad({...effect(),passes:[{combos:{BLURALPHA:0}}]},/horizontal-only BLURALPHA=0/);});
test('vertical alpha replacement selects the version 108 effect',()=>{
  for(const BLURALPHA of [0,1]) {
    const r=n({...effect(),passes:[{combos:{BLURALPHA}},{combos:{BLURALPHA:'0'}}]});
    assert.equal(r.kind,'accepted',r.reason);
    assert.deepEqual(r.effect,{type:'blurprecise',kernel:13,scale:[1,1],preserveAlpha:true});
    assert.equal(r.minimumVersion,108);
  }
});
test('Dream scale binding falls back and accepts effective saved settings',()=>{
  const scale={user:'media_bg_size',value:'1.5 1.5'};
  const e={...effect(),visible:true,passes:[
    {combos:{BLURALPHA:0},constantshadervalues:{scale}},
    {combos:{BLURALPHA:0,ENABLEMASK:1,VERTICAL:1},constantshadervalues:{scale}},
  ]};
  const normalizeWith=properties=>normalize(e,definition,{objectID:98,sourceIndex:1,properties});
  const fallback=normalizeWith({});
  assert.equal(fallback.kind,'accepted',fallback.reason);
  assert.deepEqual(fallback.effect,{type:'blurprecise',kernel:13,scale:[1.5,1.5],preserveAlpha:true});
  assert.equal(fallback.warnings.length,2);
  assert.match(fallback.warnings[1],/authored value for undeclared user setting "media_bg_size"/);
  for(const [type,value,expected] of [['slider',1.25,[1.25,1.25]],['textinput','0.8 1.1',[0.8,1.1]],['textinput',[1,0.75],[1,0.75]]]) {
    const r=normalizeWith({media_bg_size:{type,value}});
    assert.equal(r.kind,'accepted',r.reason);
    assert.deepEqual(r.effect.scale,expected);
    assert.match(r.warnings[1],/import-time value of user setting "media_bg_size"/);
  }
  for(const value of [true,0,3,null,'1','x y',{value:'1 1'},[1,0]]) {
    const r=normalizeWith({media_bg_size:{type:'slider',value}});
    assert.equal(r.kind,'unsupported');
  }
  const definitionWithGetter={type:'slider',get value(){assert.fail('getter executed');}};
  assert.match(normalizeWith({media_bg_size:definitionWithGetter}).reason,/missing user property value/);
});
test('stage mismatch and bad-first/good-later never merge',()=>{bad({...effect(),passes:[{combos:{KERNEL:1}},{combos:{KERNEL:2}}]});bad({...effect(),passes:[{constantshadervalues:{scale:'bad'}},{constantshadervalues:{scale:'1 1'}}]});});
test('invalid enum coercions rejected',()=>{for(const KERNEL of [true,false,null,NaN,Infinity,-1,3,0.5,'01',' 1','1.0',{value:1},[],{},'toString'])bad({...effect(),passes:[{combos:{KERNEL}}]});});
test('invalid scales including unused axes rejected',()=>{for(const scale of [null,true,1,[],[1],[1,1,1],[true,1],['1',1],[NaN,1],[Infinity,1],[0,1],[1,2.001],'1e0 1','0x1 1','1,1',{value:[1,1],script:''},{value:[1,1],user:{}},{value:[1,1],user:' '},{value:[1,1],user:'x',animation:{}},{value:{value:[1,1]}},{}])bad({...effect(),passes:[{constantshadervalues:{scale}}]});bad({...effect(),passes:[{constantshadervalues:{scale:[1,0]}}]});});
test('conflicting aliases rejected',()=>bad({...effect(),passes:[{constantshadervalues:{scale:[1,1],ui_editor_properties_scale:[1,2]}}]}));
test('actual assigned textures rejected',()=>{for(const textures of [['x'],[{name:'x'}],[{}],[{name:'',bind:0}],['','','',''],{},false])bad({...effect(),passes:[{textures}]});});
test('bad metadata and pass shapes rejected',()=>{for(const id of [false,null,1.5,-1,Number.MAX_SAFE_INTEGER+1,'0'])bad({...effect(),id});for(const name of [false,null,{},'a'.repeat(1025)])bad({...effect(),name});for(const passes of [null,{},[null],[{},{},{}],Array(1)])bad({...effect(),passes});});
test('array semantic properties/accessors and symbols rejected',()=>{const passes=[{}];passes.bind='x';bad({...effect(),passes});const e=effect();e[Symbol('x')]=1;bad(e);});
test('exact own builtin required',()=>{for(const file of ['effects/other/effect.json','./effects/blurprecise/effect.json',new String(effect().file)])bad({...effect(),file});bad({});});
test('frozen input accepted and remains byte-for-byte unchanged',()=>{const e={...effect(),passes:[{constantshadervalues:{scale:{value:[1.2,1.3]}}},{combos:{VERTICAL:1,ENABLEMASK:1}}]};function freeze(x){if(x&&typeof x==='object'){Object.values(x).forEach(freeze);Object.freeze(x);}}freeze(e);accepted(e,13,[1.2,1]);});
console.log(JSON.stringify({passed:true,cases,fixedAssetCount:6,sourceEngineParityClaim:false}));
