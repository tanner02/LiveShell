'use strict';
// One pinned data-only preset. No imported shader or script execution.
const {createHash}=require('node:crypto');
const FILE='particles/presets/light_shafts_1.json', MATERIAL='materials/presets/light_shafts_1.json';
const TEX='materials/particle/light/light_shafts_6.tex';
const PINS=Object.freeze([[FILE,'af8d34f1c609f4fc6199947b0900bd4b3085c79a59a87fb4b7419ef8589e1a6a',65536],[MATERIAL,'e5959776be6dd8a2827855c9abe7da291a6848d0e6ef16bceef89c817fe86747',65536],[TEX,'a96676b9443b58475930f50bebb5a6f17e7e744e36a7a5af9c5cc54633bfb268',131072]].map(Object.freeze));
const branded=new WeakSet(),own=(o,k)=>Object.prototype.hasOwnProperty.call(o,k);
function need(ok,m){if(!ok)throw Error('sprite2d: '+m);}
function record(o,keys,label){need(o&&typeof o==='object'&&[Object.prototype,null].includes(Object.getPrototypeOf(o)),label+' must be plain record');for(const k of Reflect.ownKeys(o)){need(typeof k==='string'&&keys.includes(k),label+' unknown field '+String(k));need(own(Object.getOwnPropertyDescriptor(o,k),'value'),label+' accessor unsupported');}}
function numeric(x,min,max,label){need(typeof x==='number'&&Number.isFinite(x)&&x>=min&&x<=max,label+' outside static bounds');return x;}
function vector(x,n,defaults,label){if(x===undefined)return [...defaults];if(typeof x==='string'){need(x.length<=256&&/^\s*[+\-\d.\s]+$/.test(x),label+' invalid numeric vector');x=x.trim().split(/\s+/).map(Number);}need(Array.isArray(x)&&Object.getPrototypeOf(x)===Array.prototype&&x.length===n,label+' requires '+n+' numbers');for(let i=0;i<n;i++){need(own(x,i)&&own(Object.getOwnPropertyDescriptor(x,String(i)),'value'),label+' sparse/accessor');numeric(x[i],-1e6,1e6,label);}need(Reflect.ownKeys(x).length===n+1,label+' extra array fields');return [...x];}
function freeze(x){if(x&&typeof x==='object'){Object.values(x).forEach(freeze);Object.freeze(x);}return x;}
function verify(raw,pin){need(Buffer.isBuffer(raw)||raw instanceof Uint8Array,'missing/nonbyte '+pin[0]);need(raw.byteLength<=pin[2],'read cap '+pin[0]);need(createHash('sha256').update(raw).digest('hex')===pin[1],'SHA256 mismatch '+pin[0]);}
function loadKnownLightShaft({read,safeName}){const values=PINS.map(pin=>{need(safeName(pin[0])===pin[0],'unsafe fixed path');const raw=read(pin[0],pin[2]);verify(raw,pin);return raw;});const graph=JSON.parse(values[0]),material=JSON.parse(values[1]);need(graph.material===MATERIAL&&graph.children===null&&graph.renderer.length===1&&graph.renderer[0].name==='sprite','graph structure');need(material.passes.length===1&&material.passes[0].shader==='genericparticle'&&material.passes[0].textures[0]==='particle/light/light_shafts_6','material structure');const d=freeze({file:FILE,material:MATERIAL,texture:TEX,sources:PINS.map(([path,sha256])=>({path,sha256}))});branded.add(d);return d;}
function validateParticleTexture(raw,parsed){verify(raw,PINS[2]);need(parsed.format===8&&parsed.flags===524290&&parsed.width===128&&parsed.height===512&&parsed.textureWidth===128&&parsed.textureHeight===512&&parsed.frames.length===0&&parsed.surfaces.length===1&&parsed.surfaces[0].width===128&&parsed.surfaces[0].height===512,'expected one static128x512 RG88 alpha-priority texture');}
function validatePlanarTransform(obj,allowUniformScale=false,ignoreDepthScale=false){
 need(obj&&typeof obj==='object'&&[Object.prototype,null].includes(Object.getPrototypeOf(obj)),'plain transform owner');
 for(const key of ['origin','angles','scale','perspective','visible'])if(own(obj,key))need(own(Object.getOwnPropertyDescriptor(obj,key),'value'),'transform accessor unsupported');
 const origin=vector(own(obj,'origin')?obj.origin:undefined,3,[0,0,0],'origin'),angles=vector(own(obj,'angles')?obj.angles:undefined,3,[0,0,0],'angles'),scale=vector(own(obj,'scale')?obj.scale:undefined,3,[1,1,1],'scale');
 const planarScale=ignoreDepthScale||scale[2]===1||(allowUniformScale&&scale[0]===scale[1]&&scale[1]===scale[2]);
 need(origin[2]===0&&angles[0]===0&&angles[1]===0&&planarScale,'out-of-plane transform');
 need(!own(obj,'perspective')||obj.perspective===false,'perspective unsupported');
 need(!own(obj,'visible')||typeof obj.visible==='boolean','dynamic visibility unsupported');
 return {origin,angles,scale};
}
function normalizeParticle(obj,definition){
 need(branded.has(definition),'unverified definition');
 record(obj,['id','name','particle','instanceoverride','origin','angles','scale','visible','parent','dependencies','parallaxDepth','locktransforms','perspective'],'object');
 need(own(obj,'particle')&&obj.particle===FILE,'unknown preset');need(own(obj,'id'),'own object id required');numeric(obj.id,0,0xffffffff,'object id');need(Number.isInteger(obj.id),'integer object id');
 if(own(obj,'name'))need(typeof obj.name==='string'&&obj.name.length<=1024,'invalid name');
 if(own(obj,'locktransforms'))need(typeof obj.locktransforms==='boolean','dynamic locktransforms');
 validatePlanarTransform(obj);const parallax=vector(own(obj,'parallaxDepth')?obj.parallaxDepth:undefined,2,[0,0],'parallaxDepth');
 const over=own(obj,'instanceoverride')?obj.instanceoverride:{};record(over,['id','alpha','count','colorn','rate'],'instanceoverride');
 if(own(over,'id'))need(over.id===null||(Number.isSafeInteger(over.id)&&over.id>=0),'invalid inert override id');
 const alpha=own(over,'alpha')?numeric(over.alpha,0,1,'alpha'):1,count=own(over,'count')?numeric(over.count,0,4,'count'):1,rate=own(over,'rate')?numeric(over.rate,0,1000,'rate'):1;
 const color=vector(own(over,'colorn')?over.colorn:undefined,3,[1,1,1],'colorn');color.forEach(c=>numeric(c,0,1,'colorn'));
 const periodUs=rate===0?0:Math.round(1e6/(.3*rate));need(periodUs===0||(periodUs>=10000&&periodUs<=60000000),'period outside core limits');
 const reserve=periodUs===0?0:Math.ceil(20000000/periodUs),pool=Math.ceil(16*count);need(reserve<=pool&&reserve<=64,'candidate count exceeds rounded source pool/core bound');
 const emitter={type:'sprite2d',seed:obj.id,startUs:0,periodUs,lifetimeUs:[8000000,20000000],fadeInUs:0,fadeOutUs:0,box:[[0,0],[0,0]],velocity:[[-20,0],[-5,10]],size:[[350,1400],[750,3000]],color:[[110/255,92/255,20/255],[170/255,110/255,40/255]],alpha:[1,1],style:{radius:[10,320],radialAxes:[1,.03],rotationDegrees:[-.4*180/Math.PI,-.3*180/Math.PI],linkedSize:true,lifetimeFade:[.1,.5],warmupUs:15000000}};
 const warning='Object '+obj.id+': sprite2d reconstructed ONLY from pinned light_shafts_1; deterministic uniform-area planar annulus, width=size/height=4*size, linked size, source RG88 R→RGB/G→A; rate nearest microsecond period and ceil(16*count) admission, 15s simulation prewarm, lifetime fade fractions .1/.5 (fadeout .5 inferred from independent renderer). WE timing/defaults/sampling and parallax remain unverified; no WE parity claim.';
 return {kind:own(obj,'visible')&&!obj.visible?'disabled':'accepted',emitter,reserve,alpha,color,texture:'particle/light/light_shafts_6',warnings:[warning,...(parallax.some(x=>x!==0)?['Object '+obj.id+': particle parallaxDepth omitted.']:[])]};
}
module.exports={FILE,loadKnownLightShaft,normalizeParticle,validateParticleTexture,validatePlanarTransform};
