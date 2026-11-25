'use strict';
// Authored workshop graph: normal output stage, BLENDMODE0/28/31.
// The gradient factor and blend result are deliberately not clamped.
// Original defaults: Amount1.5, Hue Speed0, Oscillate0, Opacity1,
// Color1=(1,0,.2), Color2=(0,0,1), AXIS0, BLENDMODE31, util/white mask.
// q=pow(axisUV,amount)+sin(time*oscillate); hue is advanced after RGB mixing.
// BLENDMODE31 adds gradient*(opacity*mask.r) to mix(gradient,scene.rgb,scene.a).
// out.a=scene.a; material normal blending replaces the effect framebuffer.
const crypto=require('node:crypto');
const file='effects/workshop/2552475732/gradient_color/effect.json';
const alternateFile='effects/workshop/2499516781/gradient_color/effect.json';
const PINS=Object.freeze({
 [file]:'6f6e38c4242c816a2cad3f850a267aa6ba6f4583467a35da7b41d8bed0328b34',
 'materials/workshop/2552475732/effects/gradient_color.json':'8b0c9c7d54fd7e53835878ab0edb22fb3c7efbf80f04a52346c4a89d011f6da6',
 'shaders/workshop/2552475732/effects/gradient_color.vert':'33cdfd8c590b36c06ee65c63842b23235337186f1b0f8f6d3207cd395f63bae2',
 'shaders/workshop/2552475732/effects/gradient_color.frag':'f66baf6db744ae45e2591c4a08ffd9434c6dab9f835eeb3f2d3256f691a5001a',
 'shaders/common.h':'acf56edaeca256e6d40b4fc29ababe1f9742197300c418589137911bc8f82ed1',
 'shaders/common_blending.h':'f1cf5473991614784a7feafbd34c65b83a27851bfe9d763ca9c8c3fcbb2dcc6b',
 'materials/util/white.tex':'ac8a6c0726bf5744e816300278cf42bbe660ea885088e77bbbfb136725a26bdd'
});
const ALTERNATE_PINS=Object.freeze({
 [alternateFile]:'0ac351a9d20646387609e725e5bfac1e0ee4efbb25dff0fef03f4611ec1c1a0d',
 'materials/workshop/2499516781/effects/gradient_color.json':'62453497c05d8553b249a3f0298c7b58ff9cfbbff0552014318340eba26bdd31',
 'shaders/workshop/2499516781/effects/gradient_color.vert':PINS['shaders/workshop/2552475732/effects/gradient_color.vert'],
 'shaders/workshop/2499516781/effects/gradient_color.frag':PINS['shaders/workshop/2552475732/effects/gradient_color.frag'],
 'shaders/common.h':PINS['shaders/common.h'],
 'shaders/common_blending.h':PINS['shaders/common_blending.h'],
 'materials/util/white.tex':PINS['materials/util/white.tex']
});
const graphs=new Map([[file,PINS],[alternateFile,ALTERNATE_PINS]]);
const properties=Object.freeze({
 Amount:'amount','Hue Speed':'hueSpeed',Oscillate:'oscillate',Opacity:'opacity','Color 1':'color1','Color 2':'color2'
});
function check(ok,message){if(!ok)throw Error('Unsupported Gradient Color: '+message);}
function object(v,label){check(v!==null&&typeof v==='object'&&!Array.isArray(v),label+' must be a static object');return v;}
function keys(v,allowed,label){for(const k of Object.keys(v))check(allowed.includes(k),label+': unexpected '+k);}
function number(v,f,low,high,label){if(v===undefined)return f;check(typeof v==='number'&&Number.isFinite(v)&&v>=low&&v<=high,label+' must be a static number in ['+low+', '+high+']');return v;}
function color(v,f,label){if(v===undefined)return [...f];const a=typeof v==='string'&&v.trim()?v.trim().split(/\s+/).map(Number):v;check(Array.isArray(a)&&a.length===3,label+' must have three static RGB components');return Array.from(a,n=>number(n,NaN,0,1,label)).map(n=>{check(Number.isFinite(n),label+' missing component');return n;});}
function verifyGraph(read,effectFile=file){
 check(typeof read==='function','graph reader required');
 const pins=graphs.get(effectFile);check(pins,'effect file');
 const sources={};
 for(const [name,hash] of Object.entries(pins)){
  const raw=read(name,64*1024);
  check(typeof raw==='string'||Buffer.isBuffer(raw),'missing graph source '+name);
  check(crypto.createHash('sha256').update(raw).digest('hex')===hash,'graph source digest mismatch '+name);
  sources[name]=hash;
 }
 return {type:'gradientcolor',passes:1,sources};
}
function userName(value){return typeof value==='string'&&value.length<=128&&value.trim().length>0;}
function normalize(effect, reportSettings){
 object(effect,'effect');keys(effect,['file','id','name','passes','visible'],'effect');check(effect.file===undefined||graphs.has(effect.file),'effect file');
 if(effect.visible===false)return null;
 const bindings=[];
 function shaderValue(raw,label){
  if(raw===null||typeof raw!=='object'||Array.isArray(raw))return raw;
  check(Object.hasOwn(raw,'value')&&raw.value!==undefined,label+' wrapper must supply a saved value');
  if(Object.hasOwn(raw,'script')){
   keys(raw,['value','script','scriptproperties'],label);
   check(typeof raw.script==='string'&&raw.script.trim(),label+' script must be nonempty source');
   if(Object.hasOwn(raw,'scriptproperties'))object(raw.scriptproperties,label+' scriptproperties');
  }else{
   keys(raw,['value','user'],label);
   check(Object.hasOwn(raw,'user')&&userName(raw.user),label+' user must name a property');
  }
  bindings.push({key:label,property:properties[label],setting:raw});
  return raw.value;
 }
 const wrappedVisibility=effect.visible!==null&&typeof effect.visible==='object'&&!Array.isArray(effect.visible);
 let conditionalVisibility=false;
 let visible=effect.visible;
 if(wrappedVisibility){
  keys(visible,['value','user'],'visibility');
  check(Object.hasOwn(visible,'value')&&Object.hasOwn(visible,'user'),'visibility wrapper must supply a saved value and user property');
  if(visible.user!==null&&typeof visible.user==='object'){
   const user=object(visible.user,'visibility user');keys(user,['name','condition'],'visibility user');
   check(Object.hasOwn(user,'name')&&userName(user.name)&&Object.hasOwn(user,'condition')&&
    typeof user.condition==='string'&&/^(0|[1-9]\d{0,9})$/.test(user.condition),'visibility user must name a property and a canonical numeric combo token');
   conditionalVisibility=true;
  }else check(userName(visible.user),'visibility user must name a property');
  visible=visible.value;
  check(typeof visible==='boolean','visibility wrapper must supply a saved boolean');
 }
 check(visible===undefined||typeof visible==='boolean','visibility must be static boolean');
 const ps=effect.passes===undefined?[]:effect.passes;check(Array.isArray(ps)&&ps.length<=1,'expected at most one pass override');const p=object(ps[0]===undefined?{}:ps[0],'pass');keys(p,['id','constantshadervalues','combos','textures'],'pass');
 const v=object(p.constantshadervalues===undefined?{}:p.constantshadervalues,'values'),c=object(p.combos===undefined?{}:p.combos,'combos');keys(v,Object.keys(properties),'values');keys(c,['AXIS','MASK','BLENDMODE'],'combos');
 const axis=number(c.AXIS,0,0,1,'AXIS');check(Number.isInteger(axis),'AXIS must be 0 or 1');
 const blendMode=c.BLENDMODE===undefined?31:c.BLENDMODE;
 check([0,28,31].includes(blendMode),'BLENDMODE must be 0, 28 or 31');
 const ts=p.textures===undefined?[]:p.textures;check(Array.isArray(ts)&&ts.length<=2&&ts[0]==null,'cannot replace graph-bound framebuffer');
 let maskTexture=ts[1]??null;if(maskTexture!==null)check(typeof maskTexture==='string'&&maskTexture.length>0&&maskTexture.length<=512&&!/[\x00-\x1f\\:*?"<>|]/.test(maskTexture)&&!maskTexture.startsWith('/')&&!/^_rt_|^render(?:target)?[:/]/i.test(maskTexture)&&!maskTexture.split('/').some(x=>!x||x==='.'||x==='..')&&!/\.(tex|json)$/i.test(maskTexture),'mask must be a canonical logical texture name');
 const mask=number(c.MASK,maskTexture?1:0,0,1,'MASK');check(Number.isInteger(mask),'MASK must be 0 or 1');check(mask===1||maskTexture===null,'MASK0 conflicts with opacity mask');check(mask===0||maskTexture!==null,'MASK1 requires an explicit mask');
 // The default white texture is constant, so MASK0 needs no sampled asset.
 if(maskTexture==='util/white')maskTexture=null;
 const normalized={type:'gradientcolor',
  amount:number(shaderValue(v.Amount,'Amount'),1.5,0,100,'Amount'),
  hueSpeed:number(shaderValue(v['Hue Speed'],'Hue Speed'),0,0,1,'Hue Speed'),
  oscillate:number(shaderValue(v.Oscillate,'Oscillate'),0,0,1,'Oscillate'),
  opacity:number(shaderValue(v.Opacity,'Opacity'),1,0,1,'Opacity'),
  color1:color(shaderValue(v['Color 1'],'Color 1'),[1,0,.2],'Color 1'),
  color2:color(shaderValue(v['Color 2'],'Color 2'),[0,0,1],'Color 2'),axis,maskTexture};
 if(blendMode!==31)normalized.blendMode=blendMode;
 if(conditionalVisibility){
  normalized.visible=visible;
  bindings.push({key:'visible',property:'visible',setting:effect.visible});
 }
 const savedVisibility=wrappedVisibility&&!conditionalVisibility?visible:undefined;
 const retained=conditionalVisibility||visible!==false;
 if(bindings.length||savedVisibility!==undefined)
  reportSettings?.({bindings:retained?bindings:[],savedVisibility});
 return retained?normalized:null;
}
module.exports={file,PINS,properties,isKnown:name=>graphs.has(name),normalize,verifyGraph};
