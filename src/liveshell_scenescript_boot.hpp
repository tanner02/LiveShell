// SceneScript host for normalized 2D properties. GPL-3.0.
#pragma once
inline const char scenescript_host_boot[]=R"LSSCENE(
(function () {
 'use strict';
 const V2=globalThis.Vec2,V3=globalThis.Vec3,V4=globalThis.Vec4;
 const own=(o,k)=>Object.prototype.hasOwnProperty.call(o,k);
 const maxLayerEffects=24;
 const vectorProperties=new Set(['origin','scale','angles','color']);
 const numberIsFinite=Number.isFinite;
 let unicodeText=false;
 function textValue(value,native=true){
  if(typeof value==='number'){if(!numberIsFinite(value))throw new TypeError('Invalid text number');value=`${value}`;}
  if(!native){
   if(typeof value!=='string'||value.length>512)throw new TypeError('Text must be a string within 512 UTF-16 code units');
   return value;
  }
  if(unicodeText){
   const message='Text must contain at most 128 single-line Unicode scalars';
   if(typeof value!=='string'||value.length>256)throw new TypeError(message);
   let count=0;
   for(let i=0;i<value.length;i++){
    const c=value.codePointAt(i);
    if(++count>128||c<32||c>=0x7f&&c<=0x9f||c>=0xd800&&c<=0xdfff||c===0x2028||c===0x2029)
     throw new TypeError(message);
    if(c>0xffff)i++;
   }
   return value;
  }
  if(typeof value!=='string'||value.length>128)throw new TypeError('Text must be printable ASCII within128 bytes');
  for(let i=0;i<value.length;i++){const c=value.charCodeAt(i);if(c<32||c>126)throw new TypeError('Text must be printable ASCII within128 bytes');}
  return value;
 }
 let data,scene,timelines=null,layers=[],bindings=[],current=-1,currentNode=-1,time=0,delta=0,lastTime=0;
 let layerOrder=[],nativeLayerSlots=[],drawOrder,drawOrderDirty=false;
 const layersByID=new Map(),layersByName=new Map();
 let layerNamesDirty=true;
 let initBeforeUserProperties=false;
 let isolateCallbackErrors=false,isolatedCallbackCount=0,firstIsolatedCallback;
 const TypeErrorBuiltin=TypeError,ReferenceErrorBuiltin=ReferenceError,RangeErrorBuiltin=RangeError;
 let userProperties={},userDeclarations={},canvas=new V2(),display=new V2(1920,1080),clear=new V3();
 let camera={eye:new V3(),center:new V3(0,0,-1),up:new V3(0,1,0)};
 let cameraShake, cameraShakeUser;
 let timerID=0;const timers=new Map(),timerQueue=[],audio=new Map(),warnings=new Set();
 const animationListeners=new Map();let timelineEventsEnabled=false;
 const mediaCallbacks=['mediaStatusChanged','mediaPropertiesChanged','mediaPlaybackChanged','mediaTimelineChanged','mediaThumbnailChanged'];
 const mediaListeners=mediaCallbacks.map(()=>[]);
 const mediaState=[];
 const thumbnailKind=mediaCallbacks.indexOf('mediaThumbnailChanged');
 const thumbnailColors=['primaryColor','secondaryColor','tertiaryColor','textColor','highContrastColor'];
 const shared={};
 // Effect controls stay in this closure.
 const effectValues=new WeakMap();let effectTargetsEnabled=false;
 const effectSlots=new WeakMap();let namedEffectsEnabled=false,effectVisibilityEnabled=false,effectVisibilityUsersEnabled=false,blurVisibilityEnabled=false,stockVisibilityEnabled=false,sourceVisibilityEnabled=false;
 const shakeStrengths=new WeakMap();
 const particleObjects=new WeakMap();let particleAppearanceEnabled=false,particleTimingEnabled=false,particleRateCeilingEnabled=false;
 let tintBindingsEnabled=false;
 const gradientValues=new WeakMap();let gradientTargetsEnabled=false,gradientVisibilityEnabled=false;
 const blendMultipliers=new WeakMap();let blendTargetsEnabled=false;
 const shaderUniforms=new WeakMap();let shaderUniformTargetsEnabled=false,shaderUniformTimelinesEnabled=false;
 let sharedShaderUniformTargetsEnabled=false;
 const parallaxProjections=new WeakMap();
 const nonPlanarProjectionNodes=new WeakSet();
 let layerParallaxEnabled=false;
 const shaderMaterials=new WeakMap(),shaderUniformCounts=new WeakMap();
 let shaderMaterialPropertiesEnabled=false;
 const textureAnimations=new WeakMap();
 const layerFonts=new WeakMap(),fontAssets=new Map();
 let fontHandles=new WeakMap();
 let fontAssetsEnabled=false;
 function assetKey(name,pattern,message){
  if(typeof name!=='string'||name.length>512||/[^A-Za-z0-9 _./-]/.test(name))throw new TypeError(message);
  const key=name.toLowerCase();
  if(!pattern.test(key)||key.split('/').some(part=>
   !part||part.startsWith(' ')||part.endsWith(' ')||part.endsWith('.')||/^(con|prn|aux|nul|com[1-9]|lpt[1-9])(\.|$)/.test(part)))
   throw new TypeError(message);
  return key;
 }
 function fontAssetKey(name){
  return assetKey(name,/^fonts\/.*\.(ttf|otf|ttc)$/,'Invalid SceneScript font asset name');
 }
 function configureFontAssets(records){
  fontAssets.clear();
  fontHandles=new WeakMap();
  if(records===undefined)return;
  if(!Array.isArray(records)||records.length>256)throw new TypeError('Invalid SceneScript font asset catalogue');
  const fontCount=Array.isArray(scene.fonts)?scene.fonts.length:0;
  for(const record of records){
   if(!record||!own(record,'name')||!own(record,'font')||!Number.isInteger(record.font)||record.font< -1||record.font>=fontCount)
    throw new TypeError('Invalid SceneScript font asset atlas');
   const key=fontAssetKey(record.name);
   if(fontAssets.has(key))throw new TypeError('Duplicate SceneScript font asset');
   const handle=Object.freeze(Object.create(null));
   const asset={handle,font:record.font};
   fontAssets.set(key,asset);
   fontHandles.set(handle,asset);
  }
 }
 function fontAsset(name){
  return fontAssets.get(fontAssetKey(name));
 }
 function registerAsset(name){
  if(typeof name==='string'&&/^(models|particles|sounds)\//i.test(name)){
   assetKey(name,/^(models\/.*\.(json|mdl)|particles\/.*\.json|sounds\/.*\.(mp3|wav))$/,
    'Invalid SceneScript asset name');
   warnings.add('SceneScript asset is unavailable');
   return undefined;
  }
  const asset=fontAsset(name);
  if(!asset)warnings.add('SceneScript font asset is unavailable');
  return asset&&asset.handle;
 }
 function configureLayerFont(layer,record,sourceLayer){
  const font=layer._nativeText?sourceLayer.font:undefined;
  let asset;
  if(own(record,'fontAsset')){
   asset=fontAsset(record.fontAsset);
   if(!asset)throw new TypeError('Unknown SceneScript font asset');
   if((!layer._nativeText&&!layer._scriptText)||(layer._nativeText&&asset.font!==font))
    throw new TypeError('SceneScript font asset does not match the text layer');
  }
  layerFonts.set(layer,{font,handle:asset&&asset.handle});
  Object.defineProperty(layer,'font',{
   enumerable:true,
   get(){return layerFonts.get(this).handle;},
   set(handle){
    if(!this._nativeText&&!this._scriptText)throw new TypeError('Font selection requires a text layer');
    if(handle===undefined){warnings.add('SceneScript font selection is unavailable; retaining the current font');return;}
    const selected=fontHandles.get(handle);
    if(!selected)throw new TypeError('Font selection requires a registered SceneScript font asset');
    if(this._nativeText&&selected.font<0){warnings.add('SceneScript font asset has no native atlas; retaining the current font');return;}
    layerFonts.set(this,{font:selected.font,handle});
   }
  });
 }
 const gradientProperties=['amount','hueSpeed','oscillate','opacity','color1','color2'];
 const isGradientColorProperty=property=>property==='color1'||property==='color2';
 function initialEffects(sourceLayer){
  if(!effectTargetsEnabled)return [];
  const source=sourceLayer&&sourceLayer.effects;if(!Array.isArray(source))return [];
  return source.slice(0,maxLayerEffects).map(effect=>{
   if(!effect||effect.type!=='opacity'||(effect.mask!==undefined&&effect.mask!==-1)||(effect.maskFrames!==undefined&&(!Array.isArray(effect.maskFrames)||effect.maskFrames.length)))return undefined;
   const alpha=effect.alpha===undefined?1:effect.alpha;
   return typeof alpha==='number'&&Number.isFinite(alpha)&&Math.abs(alpha)<=1e9?alpha:undefined;
  });
 }
 function finite(n,label){n=Number(n);if(!Number.isFinite(n)||Math.abs(n)>1e9)throw new RangeError('Invalid '+label);return n;}
 function textureElapsed(seconds,rate,duration){
  // Match native modular playback even if multiplying time by rate would overflow.
  let product=seconds*rate,doublings=0;
  while(!numberIsFinite(product)){rate*=.5;product=seconds*rate;doublings++;}
  let elapsed=product%duration;
  while(doublings-->0)elapsed=(elapsed*2)%duration;
  return elapsed;
 }
 function textureController(frames,defaultRate){
  const frameCount=frames.length-1,duration=frames[frameCount];
  let sharedClock=true,playing=true,rate=defaultRate,anchor=0,position=0;
  function currentPosition(){
   if(!sharedClock&&(!playing||time===anchor))return position;
   const interval=sharedClock?time:time-anchor;
   const elapsed=numberIsFinite(interval)?textureElapsed(interval,rate,duration)
    :textureElapsed(time,rate,duration)-textureElapsed(anchor,rate,duration);
   const wrapped=((sharedClock?0:position)+elapsed)%duration;
   return wrapped<0?wrapped+duration:wrapped;
  }
  function detach(){
   position=currentPosition();
   anchor=time;
   sharedClock=false;
  }
  function getFrame(){
   const elapsed=currentPosition();
   let first=0,last=frameCount-1;
   while(first<last){
    const middle=Math.floor((first+last+1)/2);
    if(frames[middle]<=elapsed)first=middle;
    else last=middle-1;
   }
   return first;
  }
  return Object.freeze({
   frameCount,duration,
   get rate(){return rate;},
   set rate(value){
    if(typeof value!=='number'||!numberIsFinite(value))throw new RangeError('Invalid texture animation rate');
    if(rate===value)return;
    detach();
    rate=value;
   },
   isPlaying(){return playing;},
   getFrame,
   setFrame(frame){
    if(typeof frame!=='number'||!numberIsFinite(frame))throw new RangeError('Invalid texture animation frame');
    detach();
    position=frames[Math.max(0,Math.min(frameCount-1,Math.trunc(frame)))];
   },
   play(){
    if(playing)return;
    detach();
    playing=true;
   },
   pause(){
    if(!playing)return;
    detach();
    playing=false;
   },
   stop(){
    sharedClock=false;
    playing=false;
    position=0;
   },
   join(){
    sharedClock=true;
    playing=true;
    rate=defaultRate;
   }
  });
 }
 function vec(v,label){const n=Array.isArray(v)?new V3(...v):new V3(v);for(const k of ['x','y','z'])finite(n[k],label);return n;}
 function copy(v){return v instanceof V3||v instanceof V2?v.copy():v;}
 function gradientNumber(value,max,property){
  if(typeof value!=='number'||!numberIsFinite(value)||value<0||value>max)throw new RangeError('Invalid Gradient Color '+property);
  return value;
 }
 function gradientValue(property,value){
  if(!isGradientColorProperty(property))return gradientNumber(value,property==='amount'?100:1,property);
  if(!Array.isArray(value)){
   let vector;
   try{vector=vec(value,property);}
   catch(error){if(!(error instanceof TypeError))throw error;throw new RangeError('Invalid Gradient Color '+property);}
   value=[vector.x,vector.y,vector.z];
  }
  if(value.length!==3)throw new RangeError('Invalid Gradient Color '+property);
  return [gradientNumber(value[0],1,property),gradientNumber(value[1],1,property),gradientNumber(value[2],1,property)];
 }
 function blendMultiply(value){
  if(typeof value!=='number'||!numberIsFinite(value)||value<0||value>2)throw new RangeError('Invalid Blend multiply');
  return value;
 }
 function initialGradientVisibility(effect){
  const value=own(effect,'visible')?effect.visible:true;
  if(typeof value!=='boolean')throw new TypeError('Invalid Gradient Color visible');
  return value;
 }
 function initialGradients(sourceLayer){
  if(!gradientTargetsEnabled)return [];
  const source=sourceLayer&&sourceLayer.effects;if(!Array.isArray(source))return [];
  return source.slice(0,maxLayerEffects).map(effect=>{
   if(!effect||effect.type!=='gradientcolor')return undefined;
   const values={};
   for(const property of gradientProperties){
    if(isGradientColorProperty(property)&&!Array.isArray(effect[property]))throw new RangeError('Invalid Gradient Color '+property);
    values[property]=gradientValue(property,effect[property]);
   }
   if(gradientVisibilityEnabled)values.visible=initialGradientVisibility(effect);
   return values;
  });
 }
 function typed(name,value){
  if(name==='text')return textValue(value);
  if(name==='parallaxDepth'){
   const depth=Array.isArray(value)?new V2(...value):new V2(value);
   if(!numberIsFinite(depth.x)||!numberIsFinite(depth.y)||Math.abs(depth.x)>1000||Math.abs(depth.y)>1000)
    throw new RangeError('Invalid layer parallax depth');
   return depth;
  }
  if(vectorProperties.has(name))return vec(value,name);
  if(name==='visible')return !!value;
  return finite(value,name);
 }
 function layer(){if(currentNode<0||!layers[currentNode])throw Error('No active SceneScript layer');return layers[currentNode];}
 function selectByName(name){
  if(layerNamesDirty){
   // Keep the first authored match regardless of the current draw order.
   layersByName.clear();
   for(const item of layers){
    const key=item.name;
    if(typeof key==='string'&&!layersByName.has(key))layersByName.set(key,item);
   }
   layerNamesDirty=false;
  }
  return layersByName.get(name);
 }
 function select(value){
  if(value instanceof Layer)return value;
  if(typeof value==='number')return layerOrder[value]||layersByID.get(String(value));
  const key=String(value);
  return selectByName(key)||layersByID.get(key);
 }
 function isNativeLayer(item){return nativeLayerSlots[item._nativeLayer]===item;}
 function sortLayer(value,index){
  if(!Number.isSafeInteger(index)||index<0)return false;
  if(typeof value!=='string'&&typeof value!=='number'&&!(value instanceof Layer))return false;
  const from=layerOrder.indexOf(select(value));
  if(from<0)return false;
  index=Math.min(index,layerOrder.length-1);
  if(from===index)return true;
  const [item]=layerOrder.splice(from,1);
  layerOrder.splice(index,0,item);
  drawOrderDirty=true;
  return true;
 }
 function nativeDrawOrder(){
  if(drawOrderDirty){
   // Layers without a script object retain their native slots.
   const rendered=layerOrder.filter(isNativeLayer);
   let next=0;
   const order=nativeLayerSlots.map((item,i)=>item?rendered[next++]._nativeLayer:i);
   drawOrder=order.some((layer,i)=>layer!==i)?order:undefined;
   drawOrderDirty=false;
  }
  return drawOrder?.slice();
 }
 function world(object){
  const chain=[],seen=new Set();for(let at=object;at;at=at.getParent()){if(seen.has(at)||chain.length>=512)throw Error('Cyclic SceneScript parent graph');seen.add(at);chain.push(at);}
  let p;for(let i=chain.length-1;i>=0;i--){const current=chain[i];if(!p){p={origin:current.origin.copy(),scale:current.scale.copy(),angle:current.angles.z};continue;}
   const offset=current.origin.multiply(p.scale),r=p.angle*Math.PI/180,c=Math.cos(r),s=Math.sin(r);
   p={origin:new V3(p.origin.x+offset.x*c-offset.y*s,p.origin.y+offset.x*s+offset.y*c,p.origin.z+offset.z),scale:p.scale.multiply(current.scale),angle:p.angle+current.angles.z};
  }return p;
 }
 function tintControl(source){
  const values={color:vec(source.color,'Tint color'),alpha:source.opacity};
  const unit=value=>{if(typeof value!=='number'||!(value>=0&&value<=1))throw new RangeError('Invalid Tint material value');return value;};
  const material=Object.freeze(Object.defineProperties(Object.create(null),{
   color:{get:()=>new V3(values.color),set:value=>{const color=vec(value,'Tint color');for(const channel of ['x','y','z'])unit(color[channel]);values.color=color;}},
   alpha:{get:()=>values.alpha,set:value=>{
    if(typeof value==='number'&&!Number.isFinite(value)){
     warnings.add('Non-finite Tint alpha retains its previous value');
     return;
    }
    values.alpha=unit(value);
   }}
  }));
  return {values,material};
 }
 function layerEffectSlots(layer,sourceLayer){
  if(!namedEffectsEnabled||!Array.isArray(sourceLayer?.effectSlots))return [];
  return sourceLayer.effectSlots.map(record=>{
   if(record===null)return null;
   const slot=record.effect, source=sourceLayer.effects[slot];
   const gradient=gradientValues.get(layer)[slot];
   const tint=source.type==='tint'?tintControl(source):undefined;
   let visible=record.visible!==false;
   if(gradient&&gradientVisibilityEnabled&&!visible)gradient.visible=false;
   const material=pass=>tint&&pass===0?tint.material:shaderMaterials.get(layer)?.get(shaderMaterialKey({effect:slot,pass}))??null;
   const handle=Object.freeze({
    name:record.name??'',
    get visible(){return gradient&&gradientVisibilityEnabled?gradient.visible:visible;},
    set visible(value){
     visible=typed('visible',value);
     if(gradient&&gradientVisibilityEnabled)gradient.visible=visible;
    },
    getMaterial(pass){return Number.isInteger(pass)&&pass>=0?material(pass):null;},
    getMaterialCount(){
     if(tint)return 1;
     const handles=shaderMaterials.get(layer);
     if(!handles)return 0;
     let count=0;
     for(const key of handles.keys())if(key.startsWith(`${slot}:`))++count;
     return count;
    }
   });
   return {slot,handle,tint};
  });
 }
 function particleValue(property,value,rateCeiling){
  if(property!=='colorn'){
   const maximum=property==='size'?1000:property==='rate'?rateCeiling:1;
   if(typeof value!=='number'||!numberIsFinite(value)||value<0||value>maximum)
    throw new RangeError('Invalid particle '+property);
   return value;
  }
  const rgb=Array.isArray(value)&&value.length===3?[value[0],value[1],value[2]]:
   value instanceof V3?[value.x,value.y,value.z]:[];
  if(rgb.length!==3||!rgb.every(channel=>typeof channel==='number'&&numberIsFinite(channel)&&channel>=0&&channel<=1))
   throw new RangeError('Invalid particle colorn');
  return new V3(...rgb);
 }
 function particleObject(initial,rateCeiling){
  const handle=Object.create(null);
  for(const key of particleTimingEnabled?['size','colorn','rate','lifetime']:['size','colorn']){
   if(!own(initial,key))continue;
   let value=particleValue(key,initial[key],rateCeiling);
   Object.defineProperty(handle,key,{enumerable:true,get:()=>copy(value),set(next){value=particleValue(key,next,rateCeiling);}});
  }
  return Object.preventExtensions(handle);
 }
 class Layer {
  constructor(record,textureAnimation){
   Object.defineProperties(this,{_node:{value:record.node},_nativeLayer:{value:record.nativeLayer},id:{value:record.id,enumerable:true},size:{value:new V2(...record.size),enumerable:true}});
   const sourceLayer=scene.layers&&scene.layers[record.nativeLayer];
   if(particleAppearanceEnabled&&sourceLayer?.particleControls){
    const rateCeiling=particleRateCeilingEnabled&&sourceLayer.particleRateCeiling===2?2:1;
    particleObjects.set(this,particleObject(sourceLayer.particleControls,rateCeiling));
   }
   if(record.nonPlanarProjection===true)nonPlanarProjectionNodes.add(this);
   effectValues.set(this,initialEffects(sourceLayer));
   gradientValues.set(this,initialGradients(sourceLayer));
   effectSlots.set(this,layerEffectSlots(this,sourceLayer));
   if(textureAnimation)textureAnimations.set(this,{frames:textureAnimation.frames,rate:textureAnimation.rate});
   Object.defineProperties(this,{
    _nativeText:{value:!!sourceLayer&&Number.isInteger(sourceLayer.font)&&sourceLayer.font>=0},
    _scriptText:{value:initBeforeUserProperties&&record.nativeLayer===-1&&typeof record.scriptText==='string'}
   });
   this._parent=record.parent;this._values=Object.create(null);
   let name=String(record.name||'');
   Object.defineProperty(this,'name',{
    get(){return name;},set(value){if(value!==name){name=value;layerNamesDirty=true;}},enumerable:true
   });
   for(const key of ['origin','scale','angles','visible','alpha','color'])this[key]=record[key];
   if(layerParallaxEnabled){
    const initial=scene.nodes?.[record.node]?.parallaxDepth;
    let depth=initial===undefined?new V2():typed('parallaxDepth',initial);
    let assigned=initial!==undefined;
    Object.defineProperty(this,'parallaxDepth',{
     get(){return depth;},
     set(value){depth=typed('parallaxDepth',value);assigned=true;},
     enumerable:true
    });
    parallaxProjections.set(this,()=>assigned||depth.x!==0||depth.y!==0?[depth.x,depth.y]:undefined);
   }
   if(this._nativeText){
    this.text=own(record,'text')?record.text:sourceLayer.text===undefined?'':sourceLayer.text;
    let anchor=sourceLayer.textAnchor??'none';
    Object.defineProperty(this,'anchor',{
     get(){return anchor;},
     set(value){
      if(typeof value!=='string'||!['none','center','top','topright','right','bottomright','bottom',
         'bottomleft','left','topleft'].includes(value)){
       warnings.add('Invalid SceneScript text anchor; retaining the current anchor');
       return;
      }
      anchor=value;
     },enumerable:true
    });
   }
   if(this._scriptText)this.text=record.scriptText;
   if(fontAssetsEnabled)configureLayerFont(this,record,sourceLayer);
  }
  getParent(){return this._parent<0?undefined:layers[this._parent];}
  getChildren(){return layers.filter(x=>x._parent===this._node);}
  getEffect(name){
   const slots=effectSlots.get(this);
   if(Number.isInteger(name)&&name>=0)return slots[name]?.handle??null;
   if(typeof name==='string'&&name.length)return slots.find(entry=>entry?.handle.name===name)?.handle??null;
   return null;
  }
  getEffectCount(){return effectSlots.get(this).length;}
  getAnimation(name){
   const binding=current>=0&&currentNode===this._node?bindings[current].descriptor:undefined;
   const target=shaderAnimationTarget(binding)??(binding?.owner==='layer'?binding.property:undefined);
   return timelines?.get(name,this._node,target);
  }
  getTextureAnimation(){
   const texture=textureAnimations.get(this);
   if(!texture)return undefined;
   if(!texture.controller)texture.controller=textureController(texture.frames,texture.rate);
   return texture.controller;
  }
  setParent(value,adjust=false){
   if(typeof adjust!=='boolean')throw Error('Puppet attachments are not implemented');
   const parent=value===undefined||value===null?undefined:select(value);if(value!==undefined&&value!==null&&!parent)throw Error('Unknown parent layer');
   for(let p=parent,depth=0;p;p=p.getParent()){if(p===this||++depth>512)throw Error('Cyclic SceneScript parent graph');}
   const before=adjust?world(this):null,p=adjust&&parent?world(parent):null;
   if(p&&(p.scale.x===0||p.scale.y===0||p.scale.z===0))throw Error('Cannot adjust through zero parent scale');
   this._parent=parent?parent._node:-1;
   if(before){
    if(p){if(p.scale.x===0||p.scale.y===0||p.scale.z===0)throw Error('Cannot adjust through zero parent scale');const offset=before.origin.subtract(p.origin),r=-p.angle*Math.PI/180,c=Math.cos(r),s=Math.sin(r);this.origin=new V3((offset.x*c-offset.y*s)/p.scale.x,(offset.x*s+offset.y*c)/p.scale.y,offset.z/p.scale.z);this.scale=before.scale.divide(p.scale);this.angles=new V3(0,0,before.angle-p.angle);}
    else{this.origin=before.origin;this.scale=before.scale;this.angles=new V3(0,0,before.angle);}
   }
  }
  rotateObjectSpace(angles){const a=vec(angles,'angles');if(a.x||a.y)throw Error('Out-of-plane rotation is not implemented');this.angles=this.angles.add(a);}
 }
 class SoundLayer extends Layer {
  #volume;
  constructor(record){
   super(record);
   this.volume=record.soundVolume;
  }
  get volume(){return this.#volume;}
  set volume(value){
   if(typeof value!=='number'||!numberIsFinite(value))throw new TypeError('Invalid sound volume');
   this.#volume=Math.max(0,Math.min(1,value));
  }
  isPlaying(){return false;}
  play(){warnings.add('SceneScript sound playback is unavailable');}
  pause(){}
  stop(){}
 }
 for(const name of ['origin','scale','angles','visible','alpha','color'])Object.defineProperty(Layer.prototype,name,{get(){return this._values[name];},set(value){this._values[name]=typed(name,value);},enumerable:true});
 Object.defineProperty(Layer.prototype,'text',{
  get(){return this._nativeText||this._scriptText?this._values.text:undefined;},
  set(value){
   if(!this._nativeText&&!this._scriptText)throw new TypeError('Text requires a font-backed native layer');
   this._values.text=textValue(value,this._nativeText);
  },enumerable:true
 });
 function decodeUserProperties(raw){
  userDeclarations=raw||{};
  const out={};for(const [name,property] of Object.entries(raw||{})){
   if(!property||typeof property!=='object'||!own(property,'value'))continue;
   const value=property.value;
   const selected=property.type==='color'?vec(value,'user color'):property.type==='bool'?!!value:property.type==='slider'?finite(value,'user slider'):value;
   Object.defineProperty(out,name,{value:selected,writable:true,enumerable:true,configurable:true});
  }return out;
 }
 // Observed declared-combo-token subset only; never coerce arbitrary objects.
 const primitiveString=String;
 function comboToken(value){
  if(typeof value==='string')return value.length<=128?value:undefined;
  if(typeof value==='number'&&Number.isFinite(value))return primitiveString(value);
  return undefined;
 }
 function comboCondition(source,condition,selected,requireDeclaredSelection=false){
  if(!own(userDeclarations,source))return undefined;
  const declaration=userDeclarations[source];
  if(!declaration||typeof declaration!=='object'||!own(declaration,'type')||declaration.type!=='combo'||!own(declaration,'options')||!Array.isArray(declaration.options)||declaration.options.length>128)return undefined;
  const token=comboToken(condition);if(token===undefined)return undefined;
  const selectedToken=comboToken(selected);
  const hasOption=token=>token!==undefined&&declaration.options.some(option=>
   option&&typeof option==='object'&&own(option,'value')&&comboToken(option.value)===token);
  if(!hasOption(token)||(requireDeclaredSelection&&!hasOption(selectedToken)))return undefined;
  return selectedToken===token;
 }
 function gradientVisibilitySetting(setting,saved){
  if(!setting||typeof setting!=='object'||!own(setting,'value')||typeof setting.value!=='boolean')return saved;
  const user=setting.user;
  const name=typeof user==='string'?user:user&&user.name;
  if(typeof name!=='string'||!own(userDeclarations,name)||!own(userProperties,name))return setting.value;
  const declaration=userDeclarations[name];
  const selected=userProperties[name];
  if(typeof user==='string'){
   return declaration&&declaration.type==='bool'&&typeof declaration.value==='boolean'&&typeof selected==='boolean'?selected:setting.value;
  }
  if(typeof user.condition!=='string'||!/^\d{1,10}$/.test(user.condition))return setting.value;
  return comboCondition(name,user.condition,selected,true)??setting.value;
 }
 function setting(value,fallback){
  if(!value||typeof value!=='object'||Array.isArray(value)||value instanceof V3||value instanceof V2)return value;
  if(!own(value,'value'))return value;
  if(value.user){const source=typeof value.user==='string'?value.user:value.user.name;if(own(userProperties,source)){
   const selected=userProperties[source];
   if(typeof value.user==='object'&&typeof value.user.condition==='string'){
    const matched=comboCondition(source,value.user.condition,selected);
    if(matched!==undefined)return matched;
    return Function('value','"use strict";return ('+value.user.condition+');')(selected);
   }
   return copy(selected);
  }if(arguments.length>1)return copy(fallback);}return value.value;
 }
 function overrides(){return current>=0?bindings[current].descriptor.overrides||{}:{};}
 function createScriptProperties(){
  const values={},seed=overrides();
  const add=(options,kind)=>{
   if(!options||typeof options.name!=='string'||!options.name.length||options.name.length>128)throw Error('Invalid script property name');
   if(Object.keys(values).length>=128&&!own(values,options.name))throw Error('Script property count limit');
   let value=own(seed,options.name)?setting(seed[options.name]):options.value;
   if(kind==='color')value=vec(value,'script color');else if(kind==='slider')value=finite(value,'script slider');else if(kind==='checkbox')value=!!value;
   Object.defineProperty(values,options.name,{value,writable:true,enumerable:true,configurable:true});return builder;
  };
  const builder={addSlider:o=>add(o,'slider'),addCheckbox:o=>add(o,'checkbox'),addCombo:o=>add(o,'combo'),addColor:o=>add(o,'color'),addText:o=>add(o,'text'),finish:()=>values};
  return builder;
 }
 function activate(index){if(!Number.isInteger(index)||index<0||index>=bindings.length)throw Error('Invalid script binding');current=index;currentNode=bindings[index].descriptor.node;}
 function isBlendTarget(binding){return binding.owner==='effect'&&binding.property==='multiply';}
 function isShaderUniformTarget(binding){return binding.owner==='effect'&&binding.property==='shaderUniform';}
 function isEffectVisibilityTarget(binding){return binding.owner==='effect'&&binding.property==='effectVisible';}
 function isTintTarget(binding){return binding.owner==='effect'&&(binding.property==='tintColor'||binding.property==='tintAlpha');}
 function tintMaterial(object,effect){return effectSlots.get(object).find(entry=>entry?.slot===effect)?.tint?.material;}
 function tintParameter(binding){return binding.property==='tintColor'?'color':'alpha';}
 function effectVisibilityHandle(object,effect){
  return effectSlots.get(object).find(entry=>entry?.slot===effect)?.handle;
 }
 function effectVisibilityUserName(setting){return typeof setting.user==='string'?setting.user:setting.user?.name;}
 function canonicalEffectCombo(value){return /^(0|[1-9]\d{0,9})$/.test(comboToken(value)??'');}
 function validateEffectVisibilityUser(binding,sourceLayer){
  const effect=sourceLayer.effects[binding.effect];
  if(effect.type==='blur'){
   if(!blurVisibilityEnabled)throw new TypeError('Blur visibility settings require source schema permission');
  }else if(['foliagesway','waterflow','godrays'].includes(effect.type)){
   if(!stockVisibilityEnabled)throw new TypeError('Stock effect visibility settings require source schema permission');
  }else if(effect.type==='sourceshader'||effect.type==='shadergraph'){
   if(!sourceVisibilityEnabled)throw new TypeError('Source shader visibility settings require source schema permission');
  }else if(effect.type!=='tint'&&effect.type!=='waterripple')
   throw new TypeError('Effect visibility user target requires a supported named effect');
  const slot=sourceLayer.effectSlots.find(entry=>entry?.effect===binding.effect);
  const setting=binding.setting;
  if(!setting||typeof setting!=='object'||Array.isArray(setting)||Object.keys(setting).length!==2||
     !own(setting,'value')||typeof setting.value!=='boolean'||setting.value!==(slot.visible!==false)||!own(setting,'user'))
   throw new TypeError('Effect visibility user setting must match the saved slot visibility');
  const user=setting.user,name=effectVisibilityUserName(setting);
  const declaration=typeof name==='string'&&name.length<=128&&name.trim()&&!name.includes('\0')&&own(userDeclarations,name)?userDeclarations[name]:undefined;
  const valid=typeof user==='string'
   ?declaration?.type==='bool'&&typeof declaration.value==='boolean'
   :declaration&&user&&typeof user==='object'&&!Array.isArray(user)&&Object.keys(user).length===2&&
    own(user,'name')&&own(user,'condition')&&typeof user.condition==='string'&&canonicalEffectCombo(user.condition)&&
    canonicalEffectCombo(declaration.value)&&
    comboCondition(name,user.condition,declaration.value,true)!==undefined;
  if(!valid)throw new TypeError('Effect visibility user target requires a declared bool or canonical combo condition');
 }
 function shaderAnimationTarget(binding){return sharedShaderUniformTargetsEnabled&&binding&&isShaderUniformTarget(binding)?binding:undefined;}
 function isGradientTarget(binding){return binding.owner==='effect'&&binding.property!=='alpha'&&!isBlendTarget(binding)&&!isShaderUniformTarget(binding)&&!isEffectVisibilityTarget(binding);}
 function isGradientVisibilityTarget(binding){return binding.owner==='effect'&&binding.property==='visible';}
 function validateBlendTarget(binding,userMapping){
  if(!blendTargetsEnabled)throw new TypeError('Blend targets require source schema permission');
  const object=layers[binding.node];
  const source=scene.layers?.[object._nativeLayer]?.effects?.[binding.effect];
  if(!Number.isInteger(binding.effect)||binding.effect<0||binding.effect>=maxLayerEffects||source?.type!=='textureblend')
   throw new TypeError('Blend multiply target requires a texture Blend effect');
  if(userMapping){
   const setting=binding.setting,name=setting?.user;
   if(typeof name!=='string'||!own(userDeclarations,name)||userDeclarations[name]?.type!=='slider')
    throw new TypeError('Blend multiply user target requires a declared slider');
   blendMultiply(setting.value);
   blendMultiply(userDeclarations[name].value);
  }
  let values=blendMultipliers.get(object);
  if(!values){values=[];blendMultipliers.set(object,values);}
  if(values[binding.effect]===undefined)values[binding.effect]=blendMultiply(source.multiply);
 }
 const shaderUniformTypes=new Map([['float',1],['int',1],['bool',1],['vec2',2],['vec3',3],['vec4',4]]);
 const shaderUniformVectors=[undefined,undefined,V2,V3,V4];
 const shaderUniformComponents=['x','y','z','w'];
 const reservedMaterialNames=new Set(['getAnimation','constructor','prototype','__proto__']);
 function shaderMaterialKey({effect,pass}){return `${effect}:${pass}`;}
 function shaderUniformKey(binding){return `${binding.effect}:${binding.pass}:${binding.uniform}`;}
 function shaderUniformValue(type,value,initial=false){
  const size=shaderUniformTypes.get(type);
  if(!initial){
   if(type==='bool')value=[typeof value==='boolean'?Number(value):NaN];
   else if(size===1)value=[value];
   else if(value instanceof shaderUniformVectors[size])value=shaderUniformComponents.slice(0,size).map(key=>value[key]);
  }
  if(!Array.isArray(value)||value.length!==size)throw new RangeError('Invalid SceneScript shader uniform value');
  const components=[];
  for(let index=0;index<size;index++){
   const component=value[index];
   if(typeof component!=='number'||!numberIsFinite(component)||Math.abs(component)>1e9||
      (type==='int'&&!Number.isInteger(component))||(type==='bool'&&component!==0&&component!==1))
    throw new RangeError('Invalid SceneScript shader uniform value');
   components.push(component);
  }
  return components;
 }
 function shaderPassObject({node,effect,pass}){
  const object=layers[node];
  const sourceType=scene.layers?.[object?._nativeLayer]?.effects?.[effect]?.type;
  if(!Number.isInteger(node)||!object||!isNativeLayer(object)||!Number.isInteger(effect)||effect<0||effect>=maxLayerEffects||
     (sourceType!=='sourceshader'&&sourceType!=='shadergraph')||
     !Number.isInteger(pass)||pass<0||pass>=(sourceType==='shadergraph'?8:1))
   throw new TypeError('Invalid SceneScript shader uniform target');
  return object;
 }
 function sameShaderValue(left,right){return left.every((component,index)=>component===right[index]);}
 function shaderUniformIsProjected(target,value){
  return target.binding||target.timeline||!sameShaderValue(target.initial,value);
 }
 function changeShaderUniformCount(object,effect,change){
  const counts=shaderUniformCounts.get(object),next=(counts[effect]??0)+change;
  if(next>16)throw new RangeError('SceneScript shader uniform projection limit');
  counts[effect]=next;
 }
 function readShaderUniform({valueType,value}){
  if(valueType==='bool')return value[0]===1;
  if(value.length===1)return value[0];
  return new shaderUniformVectors[value.length](...value);
 }
 function setMaterialProperty(object,target,value,linked){
  const size=target.initial.length,splat=linked&&size>1&&typeof value==='number';
  if(size>1&&!splat&&!(value instanceof shaderUniformVectors[size]))
   throw new RangeError('Invalid SceneScript shader uniform value');
  const next=shaderUniformValue(target.valueType,splat?Array(size).fill(value):value,splat);
  const existing=shaderUniformIsProjected(target,target.value),projected=shaderUniformIsProjected(target,next);
  if(existing!==projected)changeShaderUniformCount(object,target.effect,projected?1:-1);
  target.value=next;
 }
 function createShaderMaterial(object,descriptor,properties){
  const {node,effect,pass}=descriptor,handle=Object.create(null);
  Object.defineProperty(handle,'getAnimation',{value(name){
   const binding=current>=0&&currentNode===node?bindings[current].descriptor:undefined;
   const target=binding&&isShaderUniformTarget(binding)&&binding.effect===effect&&binding.pass===pass?binding:undefined;
   return timelines?.get(name,node,target);
  }});
  for(const property of properties){
   const name=property?.name;
   if(typeof name!=='string'||!name.length||name.length>128||!name.isWellFormed()||reservedMaterialNames.has(name)||
      (own(property,'linked')&&typeof property.linked!=='boolean')||
      (property.linked===true&&!['vec2','vec3','vec4'].includes(property.valueType)))
    throw new TypeError('Invalid SceneScript shader material property');
   if(own(handle,name))throw new TypeError('Duplicate SceneScript shader material property');
   const target=registerShaderUniformTarget({...property,node,effect,pass},'material'),linked=property.linked===true;
   Object.defineProperty(handle,name,{enumerable:true,
    get:()=>readShaderUniform(target),
    set:value=>setMaterialProperty(object,target,value,linked)
   });
  }
  let handles=shaderMaterials.get(object);
  if(!handles){handles=new Map();shaderMaterials.set(object,handles);}
  handles.set(shaderMaterialKey(descriptor),Object.freeze(handle));
 }
 function configureShaderMaterials(records){
  if(records===undefined)return;
  if(!shaderMaterialPropertiesEnabled)throw new TypeError('Shader material properties require source schema permission');
  if(!Array.isArray(records)||records.length>1024)throw new TypeError('Invalid SceneScript shader material catalog');
  for(const record of records){
   if(!record||!Array.isArray(record.properties)||!record.properties.length||record.properties.length>48)
    throw new TypeError('Invalid SceneScript shader material property count');
   const object=shaderPassObject(record);
   if(shaderMaterials.get(object)?.has(shaderMaterialKey(record)))throw new TypeError('Duplicate SceneScript shader material pass');
   createShaderMaterial(object,record,record.properties);
  }
 }
 function validateShaderUniformTarget(binding,userMapping){
  if(!shaderUniformTargetsEnabled)throw new TypeError('Shader uniform targets require source schema permission');
  if(userMapping)throw new TypeError('Shader uniform targets require a SceneScript binding');
  registerShaderUniformTarget(binding);
  const object=layers[binding.node];
  if(shaderMaterialPropertiesEnabled&&!shaderMaterials.get(object)?.has(shaderMaterialKey(binding)))
   createShaderMaterial(object,binding,[]);
 }
 function registerShaderUniformTarget(binding,kind='binding'){
  const object=shaderPassObject(binding);
  const {effect,pass,uniform,valueType,initial}=binding;
  if(!Number.isInteger(uniform)||uniform<0||uniform>=48||
     !shaderUniformTypes.has(valueType))throw new TypeError('Invalid SceneScript shader uniform target');
  const value=shaderUniformValue(valueType,initial,true),key=shaderUniformKey(binding);
  let values=shaderUniforms.get(object);
  if(!values){values=new Map();shaderUniforms.set(object,values);shaderUniformCounts.set(object,[]);}
  const existing=values.get(key);
  if(existing){
   const required=existing.binding||existing.timeline;
   if(kind!=='material'&&(existing[kind]||(required&&!sharedShaderUniformTargetsEnabled)))
    throw new TypeError('Duplicate SceneScript shader uniform target');
   if(existing.valueType!==valueType||!sameShaderValue(value,existing.initial))
    throw new TypeError('Mismatched shared SceneScript shader uniform target');
   if(kind!=='material'&&!required)changeShaderUniformCount(object,effect,1);
   existing[kind]=true;
   return existing;
  }
  if(kind!=='material')changeShaderUniformCount(object,effect,1);
  const target={effect,pass,uniform,valueType,value,initial:value,[kind]:true};
  values.set(key,target);
  return target;
 }
 function registerShaderUniformTimeline(descriptor){
  const {valueType}=descriptor;
  if(valueType!=='float'&&!['vec2','vec3','vec4'].includes(valueType))throw new TypeError('Invalid shader uniform timeline type');
  const target=registerShaderUniformTarget(descriptor,'timeline');
  return {values:target.value,write(value){target.value=shaderUniformValue(valueType,value,true);}};
 }
 function registerShakeStrengthTimeline({node,effect}){
  const object=layers[node],source=scene.layers?.[object?._nativeLayer]?.effects?.[effect];
  if(source?.type!=='shake')throw new TypeError('Shake strength timeline requires a retained Shake effect');
  let strengths=shakeStrengths.get(object);
  if(!strengths){strengths=new Map();shakeStrengths.set(object,strengths);}
  strengths.set(effect,finite(source.strength??.1,'Shake strength'));
  return {values:[strengths.get(effect)],write:([value])=>strengths.set(effect,finite(value,'Shake strength'))};
 }
 function validateTarget(binding,userMapping=false){
  if(!Number.isInteger(binding.node)||!layers[binding.node])throw Error('Invalid SceneScript node');
  if(binding.owner==='particle'){
   const handle=particleObjects.get(layers[binding.node]);
   if(!handle||!own(handle,binding.property))throw new TypeError('Undeclared particle appearance target');
   if(userMapping){
    const {setting}=binding,name=setting?.user;
    const declaration=typeof name==='string'&&own(data.userProperties??{},name)&&data.userProperties[name];
    if(!declaration||declaration.type!==(binding.property==='colorn'?'color':'slider')||!own(setting,'value'))
     throw new TypeError('Invalid direct particle user binding');
   }
   return;
  }
  if(isTintTarget(binding)){
   if(!tintBindingsEnabled||!Number.isInteger(binding.effect)||!tintMaterial(layers[binding.node],binding.effect))
    throw new TypeError('Tint binding requires a retained Tint material');
   if(userMapping){
    const {setting}=binding,name=setting?.user;
    const declaration=typeof name==='string'&&own(data.userProperties??{},name)&&data.userProperties[name];
    if(!declaration||declaration.type!==(binding.property==='tintColor'?'color':'slider')||!own(setting,'value'))
     throw new TypeError('Invalid direct Tint user binding');
   }
   return;
  }
  if(isBlendTarget(binding))return validateBlendTarget(binding,userMapping);
  if(isShaderUniformTarget(binding))return validateShaderUniformTarget(binding,userMapping);
  if(isEffectVisibilityTarget(binding)){
   if(!effectVisibilityEnabled||(userMapping&&!effectVisibilityUsersEnabled))throw new TypeError('Effect visibility requires source schema permission for this binding');
   const object=layers[binding.node];
   if(!isNativeLayer(object)||!Number.isInteger(binding.effect)||binding.effect<0||binding.effect>=maxLayerEffects||
      !effectVisibilityHandle(object,binding.effect))throw new TypeError('Effect visibility target requires a live effect slot');
   if(userMapping)validateEffectVisibilityUser(binding,scene.layers[object._nativeLayer]);
   return;
  }
  if(binding.owner==='effect'){
   const gradient=isGradientTarget(binding);
   if(!(gradient?gradientTargetsEnabled:effectTargetsEnabled))throw new TypeError('Effect targets require source schema permission');
   const visibility=userMapping&&isGradientVisibilityTarget(binding);
   if(visibility&&!gradientVisibilityEnabled)throw new TypeError('Effect visibility requires source schema permission');
   const values=(gradient?gradientValues:effectValues).get(layers[binding.node]);
   if(!Number.isInteger(binding.effect)||binding.effect<0||binding.effect>=maxLayerEffects||values[binding.effect]===undefined||
      (gradient&&!visibility&&!gradientProperties.includes(binding.property)))throw new TypeError(gradient?'Effect target requires a Gradient Color control':'Effect target requires unmasked opacity alpha');
  }else if(binding.owner!=='layer'||(!['origin','scale','angles','visible','alpha','color','text'].includes(binding.property)&&
   !(layerParallaxEnabled&&!userMapping&&binding.property==='parallaxDepth')))throw Error('Invalid SceneScript target');
 }
 function targetValue(binding){
  const object=layers[binding.node];
  if(binding.owner==='particle')return particleObjects.get(object)[binding.property];
  if(binding.owner!=='effect')return object[binding.property];
  if(isBlendTarget(binding))return blendMultipliers.get(object)[binding.effect];
  if(isShaderUniformTarget(binding))return readShaderUniform(shaderUniforms.get(object).get(shaderUniformKey(binding)));
  if(isEffectVisibilityTarget(binding))return effectVisibilityHandle(object,binding.effect).visible;
  if(isTintTarget(binding))return tintMaterial(object,binding.effect)[tintParameter(binding)];
  if(!isGradientTarget(binding))return effectValues.get(object)[binding.effect];
  const value=gradientValues.get(object)[binding.effect][binding.property];
  return isGradientColorProperty(binding.property)?new V3(...value):value;
 }
 function replaceValue(binding,value){
  const object=layers[binding.node];
  if(binding.owner==='particle')particleObjects.get(object)[binding.property]=value;
  else if(isBlendTarget(binding))blendMultipliers.get(object)[binding.effect]=blendMultiply(value);
  else if(isShaderUniformTarget(binding))shaderUniforms.get(object).get(shaderUniformKey(binding)).value=shaderUniformValue(binding.valueType,value);
  else if(isTintTarget(binding))tintMaterial(object,binding.effect)[tintParameter(binding)]=value;
  else if(isEffectVisibilityTarget(binding)){
   if(typeof value!=='boolean')throw new RangeError('Invalid effect visibility value');
   effectVisibilityHandle(object,binding.effect).visible=value;
  }
  else if(isGradientTarget(binding))gradientValues.get(object)[binding.effect][binding.property]=gradientValue(binding.property,value);
  else if(binding.owner==='effect')effectValues.get(object)[binding.effect]=typed('alpha',value);
  else object[binding.property]=value;
 }
 function applyUsers(changed){
  for(const binding of data.users||[]){
   validateTarget(binding,true);currentNode=binding.node;
   if(binding.owner==='particle'){
    const {user}=binding.setting;
    if(changed&&!own(changed,user))continue;
    try{replaceValue(binding,userProperties[user]);}
    catch(error){if(!(error instanceof RangeError))throw error;warnings.add('Invalid particle user values retain the previous value');}
   }else if(isBlendTarget(binding)){
    const {user}=binding.setting;
    if(changed&&!own(changed,user))continue;
    try{replaceValue(binding,userProperties[user]);}
    catch(error){if(!(error instanceof RangeError))throw error;warnings.add('Invalid Blend multiply user values retain the previous value');}
   }else if(isTintTarget(binding)){
    const {user}=binding.setting;
    if(changed&&!own(changed,user))continue;
    try{replaceValue(binding,userProperties[user]);}
    catch(error){if(!(error instanceof RangeError)&&!(error instanceof TypeError))throw error;
     warnings.add('Invalid Tint user values retain the previous value');}
   }else if(isEffectVisibilityTarget(binding)){
    const {setting}=binding,name=effectVisibilityUserName(setting);
    if(changed&&!own(changed,name))continue;
    const selected=userProperties[name];
    const visible=typeof setting.user==='string'?selected:
     canonicalEffectCombo(selected)?comboCondition(name,setting.user.condition,selected,true):undefined;
    if(typeof visible==='boolean')replaceValue(binding,visible);
   }else if(isGradientVisibilityTarget(binding)){
    const object=layers[binding.node];
    const sourceEffect=scene.layers[object._nativeLayer].effects[binding.effect];
    const controls=gradientValues.get(object)[binding.effect];
    controls.visible=gradientVisibilitySetting(binding.setting,initialGradientVisibility(sourceEffect));
   }else replaceValue(binding,setting(binding.setting,targetValue(binding)));
  }
 }
 function callback(index,name,args,replace){
  activate(index);const entry=bindings[index],fn=entry.module&&entry.module[name];if(typeof fn!=='function')return;
  if(entry.isolatedCallbacks?.has(name))return;
  const target=layer();
  try{
   let result;
   try{result=fn(...args);}
   catch(error){
    if(!isolateCallbackErrors||(name!=='init'&&name!=='applyUserProperties'&&name!=='update'))throw error;
    const kind=error instanceof TypeErrorBuiltin?'TypeError':error instanceof ReferenceErrorBuiltin?'ReferenceError':
     error instanceof RangeErrorBuiltin?'RangeError':null;
    if(!kind)throw error;
    (entry.isolatedCallbacks??=new Set()).add(name);
    if(isolatedCallbackCount++===0)firstIsolatedCallback='Layer '+target.id+'.'+entry.descriptor.property+' '+name+' ('+kind+')';
    return;
   }
   if(result&&typeof result.then==='function')throw Error('Asynchronous SceneScript callbacks are not implemented');
   if(replace&&result!==undefined){
    try{
     const descriptor=entry.descriptor;
     replaceValue(descriptor,descriptor.owner==='particle'||isGradientTarget(descriptor)||isBlendTarget(descriptor)||isShaderUniformTarget(descriptor)||isEffectVisibilityTarget(descriptor)||isTintTarget(descriptor)||descriptor.property==='text'?result:typed(descriptor.property,result));
    }
    catch(error){if(entry.descriptor.property==='text'||name!=='update'||!(error instanceof RangeError))throw error;warnings.add('Invalid SceneScript update results retain the previous property value');return;}
   }
  }catch(error){throw Error('Layer '+target.id+'.'+entry.descriptor.property+' '+name+': '+String(error));}
 }
 function currentValue(index){const descriptor=bindings[index].descriptor,value=targetValue(descriptor);return isShaderUniformTarget(descriptor)?value:copy(value);}
 function dispatchTimelineEvents(markers){
  let callbacks=0;
  for(const {node,name,frame} of markers){
   const listeners=animationListeners.get(node);
   if(!listeners)continue;
   for(const index of listeners){
    if(++callbacks>1024){warnings.add('Timeline event callback limit reached');return;}
    callback(index,'animationEvent',[{name,frame},currentValue(index)],true);
   }
  }
 }
 function schedule(fn,delay,repeating){
  if(current<0)throw Error('Timers must be registered from a script binding');
  if(typeof fn!=='function')throw TypeError('Timer callback must be a function');if(timers.size>=128)throw Error('SceneScript timer count limit');
  delay=delay===undefined?0:finite(delay,'timer delay');delay=Math.max(repeating?1:0,delay)/1000;
  do{timerID=(timerID+1)&0x7fffffff;}while(timers.has(timerID));const id=timerID;
  timers.set(id,{fn,delay,repeating,due:time+delay,binding:current});timerQueue.push(id);
  return ()=>{const removed=timers.delete(id),index=timerQueue.indexOf(id);if(index>=0)timerQueue.splice(index,1);return removed;};
 }
 function tickTimers(){
  const eligible=new Set(timerQueue),available=timerQueue.length;let inspected=0,count=0;
  while(inspected++<available&&timerQueue.length&&count<64){
   const id=timerQueue.shift(),timer=timers.get(id);if(!timer)continue;
   if(!eligible.has(id)||timer.due>time){timerQueue.push(id);continue;}
   if(timer.repeating){timer.due=time+timer.delay;timerQueue.push(id);}else timers.delete(id);
   count++;activate(timer.binding);const result=timer.fn();
   if(result&&typeof result.then==='function')throw Error('Asynchronous SceneScript timers are not implemented');
  }
 }
 let audioSpectrum=new Float32Array(128),pendingAudioSpectrum=new Float32Array(128);
 let hasAudioSpectrum=false;
 function updateAudioBuffers(resolution,{left,right,average}){
  const binsPerValue=64/resolution;
  for(let i=0;i<resolution;i++){
   let leftSum=0,rightSum=0;
   const offset=i*binsPerValue;
   for(let bin=offset;bin<offset+binsPerValue;bin++){
    leftSum+=audioSpectrum[bin];
    rightSum+=audioSpectrum[64+bin];
   }
   left[i]=leftSum/binsPerValue;
   right[i]=rightSum/binsPerValue;
   average[i]=(leftSum+rightSum)/(2*binsPerValue);
  }
 }
 const engine={
  AUDIO_RESOLUTION_16:16,AUDIO_RESOLUTION_32:32,AUDIO_RESOLUTION_64:64,
  isWallpaper:()=>true,isScreensaver:()=>false,isRunningInEditor:()=>false,
  setTimeout:(fn,delay)=>schedule(fn,delay,false),setInterval:(fn,delay)=>schedule(fn,delay,true),
  registerAudioBuffers(resolution){
   if(resolution!==16&&resolution!==32&&resolution!==64)throw RangeError('Audio resolution must be 16, 32 or 64');
   if(!hasAudioSpectrum)warnings.add('Audio buffers currently contain silence');
   let buffers=audio.get(resolution);
   if(!buffers){
    buffers=Object.freeze({left:new Float32Array(resolution),right:new Float32Array(resolution),average:new Float32Array(resolution)});
    if(hasAudioSpectrum)updateAudioBuffers(resolution,buffers);
    audio.set(resolution,buffers);
   }
   return buffers;
  }
 };
 Object.defineProperties(engine,{runtime:{get:()=>time},frametime:{get:()=>delta},canvasSize:{get:()=>canvas.copy()},screenResolution:{get:()=>display.copy()},userProperties:{get:()=>userProperties},timeOfDay:{get:()=>{const now=new Date();return (now.getHours()*3600+now.getMinutes()*60+now.getSeconds()+now.getMilliseconds()/1000)/86400;}}});
 const input={};Object.defineProperties(input,{cursorWorldPosition:{get(){warnings.add('Pointer input is held at scene center');return new V3(canvas.x/2,canvas.y/2,0);}},cursorScreenPosition:{get(){warnings.add('Pointer input is held at scene center');return display.divide(2);}},cursorLeftDown:{get:()=>false}});
 const thisScene={getLayer:select,getLayerByID:id=>layersByID.get(String(id)),getLayerCount:()=>layerOrder.length,enumerateLayers:()=>layerOrder.slice(),sortLayer,
  getLayerIndex:value=>typeof value==='string'||value instanceof Layer?layerOrder.indexOf(select(value)):-1};
 thisScene.getCameraTransforms=()=>({eye:camera.eye.copy(),center:camera.center.copy(),up:camera.up.copy()});
 thisScene.setCameraTransforms=function(value){
  if(!value||typeof value!=='object')throw Error('Invalid camera transforms');
  const next={eye:vec(value.eye,'camera eye'),center:vec(value.center,'camera center'),up:vec(value.up,'camera up')};
  if(Math.abs(next.center.x-next.eye.x)>1e-5||Math.abs(next.center.y-next.eye.y)>1e-5||next.center.z>=next.eye.z||Math.abs(next.up.z)>1e-5||Math.hypot(next.up.x,next.up.y)<1e-9)throw Error('Only planar orthographic camera transforms are implemented');
  camera=next;
 };
 thisScene.getAnimation=name=>{
  const binding=current>=0?bindings[current].descriptor:undefined;
  return timelines?.get(name,name===undefined||name===''?currentNode:undefined,shaderAnimationTarget(binding)??binding?.property);
 };
 Object.defineProperty(thisScene,'clearcolor',{get:()=>clear,set:value=>{clear=vec(value,'clearcolor');}});
 Object.assign(globalThis,{engine,input,thisScene,shared,createScriptProperties});
 Object.defineProperties(globalThis,{
  thisLayer:{get:layer},
  thisObject:{get(){
   const object=layer(),binding=current>=0&&bindings[current].descriptor;
   if(binding?.node===currentNode){
    if(binding.owner==='particle')return particleObjects.get(object);
    if(isEffectVisibilityTarget(binding))return effectVisibilityHandle(object,binding.effect);
    if(isTintTarget(binding))return tintMaterial(object,binding.effect);
    if(shaderMaterialPropertiesEnabled&&isShaderUniformTarget(binding))
     return shaderMaterials.get(object).get(shaderMaterialKey(binding));
   }
   return object;
  }},
  MediaPlaybackEvent:{value:Object.freeze({PLAYBACK_STOPPED:0,PLAYBACK_PLAYING:1,PLAYBACK_PAUSED:2})}
 });
 if(!globalThis.console){const noop=()=>{};globalThis.console={log:noop,info:noop,warn:noop,error:noop,debug:noop,trace:noop,table:noop,exception:noop};}
 globalThis.__ls_scene_configure=function(sceneData,scriptData,allowEffectTargets,allowGradientTargets,allowGradientVisibility,animationTracks=[],initFirst=false,allowFontAssets=false,allowBlendTargets=false,allowShaderUniformTargets=false,allowShaderUniformTimelines=false,allowSharedShaderUniformTargets=false,allowTimelineEvents=false,allowShaderMaterialProperties=false,allowNamedEffects=false,allowEffectVisibility=false,allowEffectVisibilityUsers=false,allowLayerParallax=false,allowUnicodeText=false,allowTintBindings=false,allowBlurVisibility=false,allowStockVisibility=false,allowSourceVisibility=false,allowShakeTimelines=false,allowParticleAppearance=false,allowParticleTiming=false,allowParticleRateCeiling=false){
  isolateCallbackErrors=scriptData.isolateCallbackErrors===true;
  effectTargetsEnabled=allowEffectTargets===true;
  gradientTargetsEnabled=allowGradientTargets===true;
  gradientVisibilityEnabled=gradientTargetsEnabled&&allowGradientVisibility===true;
  initBeforeUserProperties=initFirst===true;
  unicodeText=allowUnicodeText===true;
  fontAssetsEnabled=allowFontAssets===true;
  blendTargetsEnabled=allowBlendTargets===true;
  shaderUniformTargetsEnabled=allowShaderUniformTargets===true;
  shaderUniformTimelinesEnabled=allowShaderUniformTimelines===true;
  sharedShaderUniformTargetsEnabled=allowSharedShaderUniformTargets===true;
  timelineEventsEnabled=allowTimelineEvents===true;
  shaderMaterialPropertiesEnabled=allowShaderMaterialProperties===true;
  namedEffectsEnabled=allowNamedEffects===true;
  effectVisibilityEnabled=namedEffectsEnabled&&allowEffectVisibility===true;
  effectVisibilityUsersEnabled=effectVisibilityEnabled&&allowEffectVisibilityUsers===true;
  blurVisibilityEnabled=effectVisibilityUsersEnabled&&allowBlurVisibility===true;
  stockVisibilityEnabled=effectVisibilityUsersEnabled&&allowStockVisibility===true;
  sourceVisibilityEnabled=effectVisibilityUsersEnabled&&allowSourceVisibility===true;
  tintBindingsEnabled=namedEffectsEnabled&&allowTintBindings===true;
  particleAppearanceEnabled=allowParticleAppearance===true;
  particleTimingEnabled=particleAppearanceEnabled&&allowParticleTiming===true;
  particleRateCeilingEnabled=particleTimingEnabled&&allowParticleRateCeiling===true;
  layerParallaxEnabled=allowLayerParallax===true&&!!sceneData.parallax;
  animationListeners.clear();
  for(const listeners of mediaListeners)listeners.length=0;
  mediaState.length=0;
  if(!scriptData||!Array.isArray(scriptData.objects)||scriptData.objects.length>512||!Array.isArray(scriptData.bindings)||scriptData.bindings.length>512||!Array.isArray(scriptData.users)||scriptData.users.length>3072)throw Error('Invalid SceneScript configuration');
  scene=sceneData;data=scriptData;canvas=new V2(scene.width,scene.height);clear=new V3(...scene.clearcolor.slice(0,3));
  configureFontAssets(fontAssetsEnabled?data.fontAssets:undefined);
  if(fontAssetsEnabled)engine.registerAsset=registerAsset;
  else delete engine.registerAsset;
  if(scene.camera)thisScene.setCameraTransforms(scene.camera);
  layers=data.objects.map((record,index)=>{
   if(record.node!==index)throw Error('SceneScript node order mismatch');
   if(record.nativeLayer===-1&&own(record,'soundVolume'))return new SoundLayer(record);
   return new Layer(record,animationTracks[record.nativeLayer]);
  });
  layersByID.clear();
  layerNamesDirty=true;
  for(const item of layers){
   if(!Number.isInteger(item._parent)||item._parent< -1||item._parent>=layers.length)throw Error('Invalid parent');
   const key=String(item.id);
   if(!layersByID.has(key))layersByID.set(key,item);
  }
  nativeLayerSlots=(scene.layers||[]).map((source,index)=>{
   const item=layers[source.node];return item&&item._nativeLayer===index?item:undefined;
  });
  // Seed rendered objects in source draw order and keep the positions of other scene nodes.
  const rendered=nativeLayerSlots.filter(Boolean);
  let next=0;
  layerOrder=layers.map(item=>isNativeLayer(item)?rendered[next++]:item);
  drawOrder=undefined;
  drawOrderDirty=false;
  configureShaderMaterials(data.materials);
  userProperties=decodeUserProperties(data.userProperties);
  if(scene.cameraShake){
   const {enabled,amplitude,roughness,speed,user}=scene.cameraShake;
   cameraShake={enabled,amplitude,roughness,speed};
   cameraShakeUser=user;
   if(user!==undefined){
    if(!own(data.userProperties??{},user)||data.userProperties[user].type!=='bool'||typeof userProperties[user]!=='boolean')
     throw Error('Camera shake requires a declared checkbox');
    cameraShake.enabled=userProperties[user];
   }
   Object.defineProperty(thisScene,'camerashake',{
    get:()=>cameraShake.enabled,
    set:value=>{if(typeof value!=='boolean')throw Error('Camera shake enable must be boolean');cameraShake.enabled=value;}
   });
   for(const [key,max] of [['amplitude',1e6],['roughness',16],['speed',1000]]){
    Object.defineProperty(thisScene,'camerashake'+key,{
     get:()=>cameraShake[key],
     set:value=>{
      if(!Number.isFinite(value)||value<0||value>max)throw Error('Invalid camera shake '+key);
      cameraShake[key]=value;
     }
    });
   }
  }
  bindings=data.bindings.map(descriptor=>{
   validateTarget(descriptor);
   const item=layers[descriptor.node];
   if(descriptor.property==='text'&&!item._nativeText&&!item._scriptText)throw new TypeError('Text binding requires a font-backed native layer');
   return {descriptor,module:null};
  });
  applyUsers();if(data.animations!==undefined){
   timelines=__ls_create_timelines(data.animations,layers,text=>warnings.add(text),
    shaderUniformTimelinesEnabled?registerShaderUniformTimeline:undefined,timelineEventsEnabled,
    allowShakeTimelines===true?registerShakeStrengthTimeline:undefined);
   timelines.apply();
  }current=currentNode=-1;return bindings.length;
 };
 globalThis.__ls_scene_prepare=index=>{activate(index);};
 globalThis.__ls_scene_add=function(index,module){activate(index);bindings[index].module=module;
  mediaCallbacks.forEach((name,kind)=>{
   if(typeof module[name]==='function')mediaListeners[kind].push(index);
  });
  if(['cursorClick','cursorEnter','cursorLeave','cursorDown','cursorUp','keyDown','keyUp'].some(name=>typeof module[name]==='function'))warnings.add('Pointer and key events are not connected');
  if(timelineEventsEnabled&&typeof module.animationEvent==='function'){
   if(!animationListeners.has(currentNode))animationListeners.set(currentNode,[]);
   animationListeners.get(currentNode).push(index);
  }
  const properties=module.scriptProperties,seed=overrides();if(properties&&typeof properties==='object')for(const key of Object.keys(seed))if(own(properties,key)){const value=setting(seed[key]);properties[key]=properties[key] instanceof V3?vec(value,'script property'):value;}
 };
 globalThis.__ls_scene_init=function(thumbnail){
  if(initBeforeUserProperties)for(let i=0;i<bindings.length;i++)callback(i,'init',[currentValue(i)],true);
  if(thumbnail!==undefined)dispatchMedia(thumbnailKind,thumbnail);
  for(let i=0;i<bindings.length;i++)callback(i,'applyUserProperties',[userProperties],false);
  if(!initBeforeUserProperties)for(let i=0;i<bindings.length;i++)callback(i,'init',[currentValue(i)],true);
  current=currentNode=-1;
 };
 globalThis.__ls_sceneAudioSpectrum=function(samples){
  if(samples?.length!==audioSpectrum.length)throw RangeError('Audio spectrum must contain 128 samples');
  for(let bin=0;bin<audioSpectrum.length;bin++){
   const value=samples[bin];
   if(typeof value!=='number'||!(value>=0&&value<=1))throw RangeError('Audio spectrum samples must be numbers between 0 and 1');
   pendingAudioSpectrum[bin]=value;
  }
  const previous=audioSpectrum;
  audioSpectrum=pendingAudioSpectrum;
  pendingAudioSpectrum=previous;
  if(!hasAudioSpectrum){
   hasAudioSpectrum=true;
   warnings.delete('Audio buffers currently contain silence');
  }
 };
 globalThis.__ls_scene_tick=function(seconds){
  time=finite(seconds,'scene time');delta=Math.max(0,time-lastTime);lastTime=time;
  for(const [resolution,buffers] of audio)updateAudioBuffers(resolution,buffers);
  if(timelines){
   const markers=timelines.advance(delta);
   timelines.apply();
   if(timelineEventsEnabled)dispatchTimelineEvents(markers);
  }
  tickTimers();for(let i=0;i<bindings.length;i++)callback(i,'update',[currentValue(i)],true);current=currentNode=-1;
 };
 globalThis.__ls_scene_apply=function(changed){
  if(!changed||typeof changed!=='object'||Array.isArray(changed))throw Error('Invalid user changes');
  if(cameraShakeUser!==undefined&&own(changed,cameraShakeUser)){
   const value=changed[cameraShakeUser];
   if(typeof value!=='boolean')throw Error('Camera shake checkbox must be boolean');
   cameraShake.enabled=value;
  }
  for(const key of Object.keys(changed)){
   const value=changed[key];
   userProperties[key]=Array.isArray(value)&&own(data.userProperties??{},key)&&data.userProperties[key].type==='color'?
    vec(value,'user color'):copy(value);
  }
  applyUsers(changed);
  for(let i=0;i<bindings.length;i++)callback(i,'applyUserProperties',[changed],false);
  current=currentNode=-1;
 };
 function dispatchMedia(kind,event){
  if(event===undefined)return;
  const previous=mediaState[kind], thumbnail=kind===thumbnailKind;
  const same=previous&&(thumbnail?
   event.hasThumbnail===previous.hasThumbnail&&event.artworkRevision===previous.artworkRevision&&
    thumbnailColors.every(key=>event[key].every((value,i)=>value===previous[key][i])):
   Object.keys(event).every(key=>event[key]===previous[key]));
  if(same)return;
  for(const index of mediaListeners[kind]){
   const data={...event};
   if(thumbnail){
    delete data.artworkRevision;
    for(const key of thumbnailColors)data[key]=new V3(...event[key]);
   }
   callback(index,mediaCallbacks[kind],[data],false);
  }
  mediaState[kind]=event;
 }
 globalThis.__ls_scene_media=function(...events){
  events.forEach((event,kind)=>dispatchMedia(kind,event));
  current=currentNode=-1;
 };
 globalThis.__ls_scene_destroy=function(){for(let i=bindings.length-1;i>=0;i--)callback(i,'destroy',[],false);timers.clear();timerQueue.length=0;current=currentNode=-1;};
 globalThis.__ls_scene_values=function(){
  const values=layers.map(object=>{
   for(const name of ['origin','scale','angles','color'])for(const key of ['x','y','z'])object[name][key]=finite(object[name][key],name);
   if(object.angles.x||object.angles.y)warnings.add('Out-of-plane layer angles are flattened to 2D');
   const projected={node:object._node,parent:object._parent,x:object.origin.x,y:object.origin.y,scaleX:object.scale.x,scaleY:object.scale.y,angle:object.angles.z,visible:!!object.visible,nativeLayer:object._nativeLayer,alpha:finite(object.alpha,'alpha'),color:[object.color.x,object.color.y,object.color.z]};
   projected.planarProjection=!nonPlanarProjectionNodes.has(object)&&object.origin.z===0&&
    object.angles.x===0&&object.angles.y===0&&object.scale.z>0;
   const parallaxDepth=parallaxProjections.get(object)?.();
   if(parallaxDepth!==undefined)projected.parallaxDepth=parallaxDepth;
   const particle=particleObjects.get(object);
   if(particle){
    projected.particleControls={};
    if(own(particle,'size'))projected.particleControls.size=particle.size;
    if(own(particle,'rate'))projected.particleControls.rate=particle.rate;
    if(own(particle,'lifetime'))projected.particleControls.lifetime=particle.lifetime;
    if(own(particle,'colorn')){
     const color=particle.colorn;
     projected.particleControls.colorn=[color.x,color.y,color.z];
    }
   }
   projected.effectAlphas=[];const values=effectValues.get(object);for(let effect=0;effect<values.length;effect++)if(values[effect]!==undefined)projected.effectAlphas.push({effect,alpha:finite(values[effect],'effect alpha')});
   if(effectSlots.get(object).length){
    projected.effectVisibility=[];
    for(const entry of effectSlots.get(object)){
     if(!entry)continue;
     const record={effect:entry.slot,visible:entry.handle.visible};
     if(entry.tint){
      const {color,alpha}=entry.tint.values;
      record.tint={color:[color.x,color.y,color.z],alpha};
     }
     projected.effectVisibility.push(record);
    }
   }
   if(gradientTargetsEnabled){
    projected.effectGradients=[];
    const gradients=gradientValues.get(object);
    for(let effect=0;effect<gradients.length;effect++){
     const controls=gradients[effect];if(!controls)continue;
     projected.effectGradients.push({effect,...controls,color1:[...controls.color1],color2:[...controls.color2]});
    }
   }
   if(blendTargetsEnabled){
    projected.blendMultipliers=[];
    blendMultipliers.get(object)?.forEach((multiply,effect)=>projected.blendMultipliers.push({effect,multiply}));
   }
   if(shakeStrengths.has(object)){
    projected.effectShakeStrengths=[];
    shakeStrengths.get(object).forEach((strength,effect)=>projected.effectShakeStrengths.push({effect,strength}));
   }
   if(shaderUniformTargetsEnabled||shaderUniformTimelinesEnabled||shaderMaterialPropertiesEnabled){
    projected.shaderUniforms=[];
    shaderUniforms.get(object)?.forEach(target=>{
     const {effect,pass,uniform,value}=target;
     if(shaderUniformIsProjected(target,value))projected.shaderUniforms.push({effect,pass,uniform,value:[...value]});
    });
   }
   const texture=textureAnimations.get(object);
   if(texture&&texture.controller)projected.textureFrame=texture.controller.getFrame();
   if(object._nativeText){
    projected.text=typed('text',object.text);
    projected.textAnchor=object.anchor;
    if(fontAssetsEnabled)projected.font=layerFonts.get(object).font;
   }
   return projected;
  });
  const notes=Array.from(warnings);
  if(isolatedCallbackCount){
   notes.length=Math.min(notes.length,15);
   notes.unshift('Disabled '+isolatedCallbackCount+' failing SceneScript callback(s). First: '+firstIsolatedCallback);
  }
  const result={objects:values,clearcolor:[clear.x,clear.y,clear.z],camera:{x:camera.eye.x,y:camera.eye.y,angle:Math.atan2(camera.up.y,camera.up.x)*180/Math.PI-90},warnings:notes};
  if(cameraShake)result.cameraShake={...cameraShake};
  const order=nativeDrawOrder();
  if(order)result.drawOrder=order;
  return result;
 };
})();
)LSSCENE";
