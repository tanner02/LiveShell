// Minimal local Canvas2D and restricted CSS host. GPL-3.0.
#pragma once
namespace liveshell_content {
constexpr const char* web_boot = R"LSWEB(
(()=>{
'use strict';
globalThis.window=globalThis;
globalThis.innerWidth=globalThis.innerWidth??320;
globalThis.innerHeight=globalThis.innerHeight??180;
globalThis.devicePixelRatio=1;
globalThis.navigator={userAgent:'LiveShell Canvas2D',language:'en'};
const nativeConsole=globalThis.__ls_web_console;
delete globalThis.__ls_web_console;
const nativeErrorStack=Object.getOwnPropertyDescriptor(Error.prototype,'stack')?.get;
function reportConsole(error,args){
 if(typeof nativeConsole!=='function')return;
 const parts=[];
 for(let i=0;i<Math.min(args.length,4);i++){
  const value=args[i];
  try{
   if(typeof value==='string')parts.push(value.slice(0,384));
   else if(value instanceof Error){
    const stack=Object.getOwnPropertyDescriptor(value,'stack')?.value??nativeErrorStack?.call(value);
    const message=Object.getOwnPropertyDescriptor(value,'message')?.value;
    const label=typeof message==='string'?message.slice(0,160):'Error';
    parts.push((typeof stack==='string'?label+' '+stack.slice(0,384):label).slice(0,384));
   }else if(value==null||['number','boolean','undefined'].includes(typeof value))parts.push(String(value));
   else parts.push('[object]');
  }catch{parts.push('[object]');}
 }
 if(parts.length)nativeConsole(error,parts.join(' ').slice(0,384));
}
globalThis.console={log(){},warn(...args){reportConsole(false,args);},error(...args){reportConsole(true,args);}};
const WebDOMException=globalThis.DOMException??class DOMException extends Error{
 constructor(message='',name='Error'){super(String(message));Object.defineProperty(this,'name',{value:String(name),configurable:true});}
 get code(){return this.name==='InvalidCharacterError'?5:this.name==='QuotaExceededError'?22:0;}
};
globalThis.DOMException=WebDOMException;
(()=>{
 const byteLimit=100*1024,entryLimit=1024;
 const toString=String, WebTypeError=TypeError;
 const parse=JSON.parse,stringify=JSON.stringify,isArray=Array.isArray;
 const create=Object.create,define=Object.defineProperty,hasOwn=Object.hasOwn;
 const getDescriptor=Object.getOwnPropertyDescriptor;
 const reflectGet=Reflect.get,reflectHas=Reflect.has,reflectOwnKeys=Reflect.ownKeys;
 const reflectSet=Reflect.set,reflectDelete=Reflect.deleteProperty,reflectDefine=Reflect.defineProperty;
 const bindCall=Function.prototype.bind.bind(Function.prototype.call);
 const join=bindCall(Array.prototype.join);
 const MapConstructor=Map;
 const mapGet=bindCall(Map.prototype.get),mapHas=bindCall(Map.prototype.has);
 const mapSet=bindCall(Map.prototype.set),mapDelete=bindCall(Map.prototype.delete);
 const mapClear=bindCall(Map.prototype.clear),mapKeys=bindCall(Map.prototype.keys);
 const mapForEach=bindCall(Map.prototype.forEach);
 const mapSize=bindCall(Object.getOwnPropertyDescriptor(Map.prototype,'size').get);
 const nextKey=bindCall(Object.getPrototypeOf(mapKeys(new MapConstructor())).next);
 const areas=new WeakMap();
 const getArea=bindCall(WeakMap.prototype.get),setArea=bindCall(WeakMap.prototype.set);
 const storageToken={};
 function areaOf(receiver){
  const area=getArea(areas,receiver);
  if(!area)throw new WebTypeError('Illegal invocation');
  return area;
 }
 function storageString(value){
  if(typeof value==='symbol')throw new WebTypeError('Cannot convert a Symbol value to a string');
  return toString(value);
 }
 function requireArgs(actual,minimum){
  if(actual<minimum)throw new WebTypeError('Missing required Storage argument');
 }
 function setEntry(area,key,value){
  const old=mapGet(area.entries,key);
  if(old===value)return;
  const added=old===undefined;
  const bytes=area.bytes+2*(value.length+(added?key.length:-old.length));
  if(bytes>byteLimit||(added&&mapSize(area.entries)>=entryLimit))
   throw new WebDOMException('Storage quota exceeded','QuotaExceededError');
  mapSet(area.entries,key,value);
  area.bytes=bytes;
  area.dirty=true;
 }
 function removeEntry(area,key){
  const value=mapGet(area.entries,key);
  if(value===undefined)return;
  mapDelete(area.entries,key);
  area.bytes-=2*(key.length+value.length);
  area.dirty=true;
 }
 class Storage {
  constructor(token=undefined){
   if(token!==storageToken)throw new WebTypeError('Illegal constructor');
  }
  get length(){return mapSize(areaOf(this).entries);}
  key(index){
   const area=areaOf(this);
   requireArgs(arguments.length,1);
   const at=index>>>0;
   if(at>=mapSize(area.entries))return null;
   const keys=mapKeys(area.entries);
   for(let i=0;i<at;i++)nextKey(keys);
   return nextKey(keys).value;
  }
  getItem(key){
   const area=areaOf(this);
   requireArgs(arguments.length,1);
   return mapGet(area.entries,storageString(key))??null;
  }
  setItem(key,value){
   const area=areaOf(this);
   requireArgs(arguments.length,2);
   setEntry(area,storageString(key),storageString(value));
  }
  removeItem(key){
   const area=areaOf(this);
   requireArgs(arguments.length,1);
   removeEntry(area,storageString(key));
  }
  clear(){
   const area=areaOf(this);
   if(!mapSize(area.entries))return;
   mapClear(area.entries);
   area.bytes=0;
   area.dirty=true;
  }
 }
 define(Storage.prototype,Symbol.toStringTag,{value:'Storage',configurable:true});
 for(const key of ['length','key','getItem','setItem','removeItem','clear']){
  const descriptor=Object.getOwnPropertyDescriptor(Storage.prototype,key);
  descriptor.enumerable=true;
  define(Storage.prototype,key,descriptor);
 }
 function createStorage(area){
  const named=(target,key)=>typeof key==='string'&&!reflectHas(target,key)&&mapHas(area.entries,key);
  const store=new Proxy(new Storage(storageToken),{
   __proto__:null,
   get(target,key,receiver){
    return named(target,key)?mapGet(area.entries,key):reflectGet(target,key,receiver);
   },
   has(target,key){return reflectHas(target,key)||named(target,key);},
   set(target,key,value,receiver){
    if(typeof key!=='string'||receiver!==store)return reflectSet(target,key,value,receiver);
    setEntry(area,key,storageString(value));
    return true;
   },
   deleteProperty(target,key){
    if(!named(target,key))return reflectDelete(target,key);
    removeEntry(area,key);
    return true;
   },
   defineProperty(target,key,descriptor){
    if(typeof key!=='string')return reflectDefine(target,key,descriptor);
    if(!hasOwn(descriptor,'value')||descriptor.configurable===false)return false;
    setEntry(area,key,storageString(descriptor.value));
    return true;
   },
   getOwnPropertyDescriptor(target,key){
    if(!named(target,key))return getDescriptor(target,key);
    const descriptor=create(null);
    descriptor.value=mapGet(area.entries,key);
    descriptor.configurable=descriptor.enumerable=descriptor.writable=true;
    return descriptor;
   },
   ownKeys(target){
    const keys=reflectOwnKeys(target);
    mapForEach(area.entries,(_value,key)=>{
     if(named(target,key))define(keys,keys.length,{__proto__:null,value:key});
    });
    return keys;
   },
   preventExtensions(){return false;}
  });
  setArea(areas,store,area);
  return store;
 }
 const local={entries:new MapConstructor(),bytes:0,dirty:false};
 const session={entries:new MapConstructor(),bytes:0,dirty:false};
 const localStorage=createStorage(local),sessionStorage=createStorage(session);
 globalThis.Storage=Storage;
 define(globalThis,'localStorage',{get:()=>localStorage,enumerable:true,configurable:true});
 define(globalThis,'sessionStorage',{get:()=>sessionStorage,enumerable:true,configurable:true});
 globalThis.__ls_restoreWebStorage=serialized=>{
  if(typeof serialized!=='string'||serialized.length>320*1024)return false;
  const restored={entries:new MapConstructor(),bytes:0,dirty:false};
  try{
   const pairs=parse(serialized);
   if(!isArray(pairs)||pairs.length>entryLimit)return false;
   for(let i=0;i<pairs.length;i++){
    const pair=pairs[i];
    if(!isArray(pair)||pair.length!==2||typeof pair[0]!=='string'||typeof pair[1]!=='string'||
       mapHas(restored.entries,pair[0]))return false;
    setEntry(restored,pair[0],pair[1]);
   }
  }catch{return false;}
  local.entries=restored.entries;
  local.bytes=restored.bytes;
  local.dirty=false;
  return true;
 };
 globalThis.__ls_snapshotWebStorage=()=>{
  if(!local.dirty)return;
  // Stringify each string directly so user code cannot influence persistence with toJSON.
  const pairs=[];
  mapForEach(local.entries,(value,key)=>{
   define(pairs,pairs.length,{__proto__:null,value:'['+stringify(key)+','+stringify(value)+']'});
  });
  const serialized='['+join(pairs,',')+']';
  local.dirty=false;
  return serialized;
 };
})();
const base64Alphabet='ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/';
const base64Limit=8*1024*1024, base64Digits=new Int8Array(128);
const nativeBase64Decode=Uint8Array.fromBase64;
base64Digits.fill(-1);
for(let i=0;i<base64Alphabet.length;i++)base64Digits[base64Alphabet.charCodeAt(i)]=i;
const fromByteCodes=String.fromCharCode;
function base64Input(value,count){
 if(!count||typeof value==='symbol')throw TypeError('A string argument is required');
 const text=String(value);
 if(text.length>base64Limit)throw RangeError('Base64 text exceeds runtime limit');
 return text;
}
function byteString(bytes,length){
 const chunks=[];
 for(let start=0;start<length;start+=4096)
  chunks.push(fromByteCodes(...bytes.subarray(start,Math.min(start+4096,length))));
 return chunks.join('');
}
function invalidBase64(){
 return new WebDOMException('Invalid Base64 input','InvalidCharacterError');
}
globalThis.atob=function atob(value){
 const text=base64Input(value,arguments.length);
 if(nativeBase64Decode){
  // Reject non-ASCII code units before the decoder obtains its UTF-8 view.
  if(/[^\t\n\f\r A-Za-z0-9+/=]/.test(text))throw invalidBase64();
  let bytes;
  try{bytes=nativeBase64Decode(text);}
  catch(error){if(error instanceof SyntaxError)throw invalidBase64();throw error;}
  return byteString(bytes,bytes.length);
 }
 const bytes=new Uint8Array(Math.floor(text.length*3/4));
 let digits=0,padding=0,bits=0,accumulator=0,length=0;
 for(let i=0;i<text.length;i++){
  const code=text.charCodeAt(i);
  if(code===32||(code>=9&&code<=13&&code!==11))continue;
  if(code===61){if(++padding>2)throw invalidBase64();continue;}
  const digit=base64Digits[code];
  if(padding||digit===undefined||digit<0)throw invalidBase64();
  digits++;accumulator=(accumulator<<6)|digit;bits+=6;
  if(bits>=8){bits-=8;bytes[length++]=(accumulator>>bits)&255;}
 }
 if(digits%4===1||(padding&&(digits+padding)%4))throw invalidBase64();
 return byteString(bytes,length);
};
globalThis.btoa=function btoa(value){
 const text=base64Input(value,arguments.length), length=Math.ceil(text.length/3)*4;
 if(length>base64Limit)throw RangeError('Base64 text exceeds runtime limit');
 const bytes=new Uint8Array(length);
 for(let i=0,at=0;i<text.length;i+=3){
  const a=text.charCodeAt(i), b=text.charCodeAt(i+1)||0, c=text.charCodeAt(i+2)||0;
  if(a>255||b>255||c>255)throw new WebDOMException('Base64 input is not Latin-1','InvalidCharacterError');
  bytes[at++]=base64Alphabet.charCodeAt(a>>2);
  bytes[at++]=base64Alphabet.charCodeAt(((a&3)<<4)|(b>>4));
  bytes[at++]=i+1<text.length?base64Alphabet.charCodeAt(((b&15)<<2)|(c>>6)):61;
  bytes[at++]=i+2<text.length?base64Alphabet.charCodeAt(c&63):61;
 }
 return byteString(bytes,length);
};
let clock=0,nextTimer=1,timers=[],fallbackElements=Object.create(null);
const authoredPaintRoots=new WeakSet();
const templateHosts=new WeakMap(),templateMedia=new WeakSet(),connectedTemplateMedia=new Set();
let hasTemplateMedia=false;
let paintRootsCache;
let textPaintCandidates;
let hasFixedOverlay=false;
let nextFrame=0,queuedFrames=new Map(),activeFrames;
let bodyCss=Object.create(null),bodyColor;
let imageEntry='index.html',imageResources=null,inlineCssImages=null,imageQueue=[],imageTimer=false,ready=false,loaded=false;
let webResourceEntry,webResources=new Map();
let videoEntry='index.html',videoResources=new Map(),authoredStyleRules=[],authoredRasterKeyframes=new Map();
let mountedStyleCache,layerStyleCache;
let shapePaintRevision=0;
let playbackPaused=false,playbackFps;
let initialWebProperties,initialUserDelivered=false,initialFpsDelivered=false;
let savedMusicProperty,hasAudioSpectrum=false;
const webSettingDeclarations=new Map(),webSettingValues=new Map();
let pendingWebSettings=new Map();
const webAudioListeners=new Set();
globalThis.performance={now:()=>clock};
function addTimer(fn,ms,args,repeating){
 if(timers.length>=128)throw Error('Timer limit');
 const id=nextTimer++,delay=+ms||0;
 timers.push({id,fn,args,next:clock+Math.max(0,delay),period:repeating?Math.max(1,delay):0});
 return id;
}
globalThis.setTimeout=(fn,ms=0,...args)=>addTimer(fn,ms,args,false);
globalThis.setInterval=(fn,ms=0,...args)=>addTimer(fn,ms,args,true);
globalThis.clearTimeout=globalThis.clearInterval=id=>{timers=timers.filter(t=>t.id!==id);};
const queueWebTask=globalThis.setTimeout,cancelWebTask=globalThis.clearTimeout;
globalThis.requestAnimationFrame=callback=>{
 if(typeof callback!=='function')throw TypeError('Animation callback must be a function');
 if(queuedFrames.size>=128)throw Error('Animation callback limit');
 nextFrame=(nextFrame+1)>>>0;
 queuedFrames.set(nextFrame,callback);
 return nextFrame;
};
globalThis.cancelAnimationFrame=id=>{
 const handle=(+id)>>>0;
 queuedFrames.delete(handle);
 activeFrames?.delete(handle);
};
const eventState=new WeakMap(),eventListeners=new WeakMap(),eventListenerLimit=128;
let webPointerSubscriptions=false;
class WebEvent {
 constructor(type,options={}){
  if(arguments.length===0)throw new TypeError('Event type is required');
  eventState.set(this,{type:String(type),bubbles:!!options?.bubbles,cancelable:!!options?.cancelable,
   composed:!!options?.composed,timeStamp:clock,target:null,currentTarget:null,path:[],phase:0,
   trusted:false,dispatching:false,stopped:false,immediate:false,passive:false,canceled:false});
 }
 get type(){return eventState.get(this).type;}
 get target(){return eventState.get(this).target;}
 get srcElement(){return this.target;}
 get currentTarget(){return eventState.get(this).currentTarget;}
 get eventPhase(){return eventState.get(this).phase;}
 get bubbles(){return eventState.get(this).bubbles;}
 get cancelable(){return eventState.get(this).cancelable;}
 get composed(){return eventState.get(this).composed;}
 get timeStamp(){return eventState.get(this).timeStamp;}
 get isTrusted(){return eventState.get(this).trusted;}
 get defaultPrevented(){return eventState.get(this).canceled;}
 get cancelBubble(){return eventState.get(this).stopped;}
 set cancelBubble(value){if(value)this.stopPropagation();}
 get returnValue(){return !this.defaultPrevented;}
 set returnValue(value){if(!value)this.preventDefault();}
 stopPropagation(){eventState.get(this).stopped=true;}
 stopImmediatePropagation(){const state=eventState.get(this);state.immediate=state.stopped=true;}
 preventDefault(){
  const state=eventState.get(this);
  if(state.cancelable&&!state.passive)state.canceled=true;
 }
 composedPath(){return eventState.get(this).path.slice();}
}
for(const [name,value] of Object.entries({NONE:0,CAPTURING_PHASE:1,AT_TARGET:2,BUBBLING_PHASE:3})){
 Object.defineProperty(WebEvent,name,{value});
 Object.defineProperty(WebEvent.prototype,name,{value});
}
class WebCustomEvent extends WebEvent{
 #detail;
 constructor(type,options={}){
  if(arguments.length===0)throw new TypeError('Event type is required');
  super(type,options);
  this.#detail=options?.detail===undefined?null:options.detail;
 }
 get detail(){return this.#detail;}
}
function eventCapture(options){return typeof options==='boolean'?options:!!options?.capture;}
class WebEventTarget {
 addEventListener(type,callback,options){
  type=String(type);
  if(!callback||(typeof callback!=='function'&&typeof callback!=='object'))return;
  const capture=eventCapture(options),once=!!options?.once,passive=!!options?.passive;
  const list=eventListeners.get(this)??[];
  if(list.some(entry=>entry.type===type&&entry.callback===callback&&entry.capture===capture))return;
  if(list.length>=eventListenerLimit)throw new RangeError('DOM event listener limit');
  list.push({type,callback,capture,once,passive,removed:false});
  eventListeners.set(this,list);
  if(type==='mousemove'&&(this===globalThis||this instanceof DomNode))webPointerSubscriptions=true;
 }
 removeEventListener(type,callback,options){
  type=String(type);
  const capture=eventCapture(options),list=eventListeners.get(this);
  const index=list?.findIndex(entry=>entry.type===type&&entry.callback===callback&&entry.capture===capture)??-1;
  if(index>=0){list[index].removed=true;list.splice(index,1);}
 }
 dispatchEvent(event){return dispatchWebEvent(this,event);}
}
function webEventParent(node){
 return node instanceof DomNode?(node===documentRoot?globalThis:node.__parent):null;
}
function dispatchWebEvent(target,event,trusted=false,targetOverride=target,handlerFirst=false){
 const state=eventState.get(event);
 if(!state)throw new TypeError('Expected an Event');
 if(state.dispatching)throw new WebDOMException('Event is already being dispatched','InvalidStateError');
 const path=[target],seen=new Set(path);
 for(let node=webEventParent(target);node;node=webEventParent(node)){
  if(path.length>=domNodeLimit+2||seen.has(node))throw new RangeError('Invalid DOM event path');
  path.push(node);seen.add(node);
 }
 state.dispatching=true;state.trusted=trusted;state.target=targetOverride;state.path=path;
 let failed=false,error;
 function invoke(node,phase,capture,handleProperty){
  if(state.stopped)return;
  state.currentTarget=node;state.phase=phase;
  const list=eventListeners.get(node);
  const pending=list?.slice()??[];
  function invokeProperty(){
   if(!handleProperty||state.immediate)return;
   try{
    const handler=node['on'+state.type];
    if(typeof handler==='function'&&handler.call(node,event)===false)event.preventDefault();
   }catch(thrown){if(!failed){failed=true;error=thrown;}}
  }
  if(handlerFirst)invokeProperty();
  for(const entry of pending){
   if(state.immediate)break;
   if(entry.type!==state.type||entry.capture!==capture||entry.removed)continue;
   if(entry.once){entry.removed=true;list.splice(list.indexOf(entry),1);}
   state.passive=entry.passive;
   try{
    if(typeof entry.callback==='function')entry.callback.call(node,event);
    else{
     const handle=entry.callback.handleEvent;
     if(typeof handle==='function')handle.call(entry.callback,event);
    }
   }catch(thrown){if(!failed){failed=true;error=thrown;}}
   finally{state.passive=false;}
  }
  if(!handlerFirst)invokeProperty();
 }
 try{
  for(let i=path.length-1;i>0&&!state.stopped;i--)invoke(path[i],1,true,false);
  invoke(target,2,true,false);
  invoke(target,2,false,true);
  if(state.bubbles)
   for(let i=1;i<path.length&&!state.stopped;i++)invoke(path[i],3,false,true);
 }finally{
  state.currentTarget=null;state.phase=0;state.path=[];
  state.dispatching=state.stopped=state.immediate=false;
 }
 if(failed){
  if(trusted)throw error;
  reportConsole(true,[error]);
 }
 return !state.canceled;
}
Object.assign(globalThis,{Event:WebEvent,CustomEvent:WebCustomEvent,EventTarget:WebEventTarget});
for(const name of ['addEventListener','removeEventListener','dispatchEvent'])
 globalThis[name]=(...args)=>WebEventTarget.prototype[name].apply(globalThis,args);
class Gradient{
 constructor(kind,args){this.kind=kind;this.args=args;this.stops=[];}
 addColorStop(at,color){
  if(this.stops.length>=32)throw Error('Gradient stop limit');
  this.stops.push([at,nativePaintColor(color)]);
 }
}
const MAX_FONT_LENGTH = 256;
// Restricted px shorthand syntax only. Font faces/styles still use the same
// bitmap fallback unless explicit private atlas resources resolve the request.
function parseFontSubset(input) {
  if (typeof input !== 'string' || input.length === 0 || input.length > MAX_FONT_LENGTH) return null;
  // Printable ASCII only, including ordinary spaces; tabs/newlines/escapes unsupported.
  for (let k=0;k<input.length;k++) {
    const c=input.charCodeAt(k); if(c<32 || c>126 || c===92) return null;
  }
  let i=0, prefixes=0, style=false, weight=false, atlasStyleSupported=true;
  function spaces(){while(i<input.length && input[i]===' ')i++;}
  function digit(c){return c>='0' && c<='9';}
  function letter(c){return c>='a'&&c<='z'||c>='A'&&c<='Z'||c==='_';}
  function sizePx(token){
    let at=0,whole=0,fraction=0;
    while(at<token.length && digit(token[at])){at++;whole++;}
    if(token[at]==='.'){
      at++;while(at<token.length && digit(token[at])){at++;fraction++;}
      if(!fraction)return 0;
    }
    if(!whole&&!fraction)return 0;
    if(token.slice(at).toLowerCase()!=='px')return 0;
    const n=Number(token.slice(0,at));return Number.isFinite(n)&&n>0?n:0;
  }
  spaces();let size=0;
  while(i<input.length){
    const start=i;while(i<input.length && input[i]!==' ')i++;
    const raw=input.slice(start,i),token=raw.toLowerCase();
    size=sizePx(raw);if(size)break;
    if(++prefixes>2)return null;
    if(token==='italic'||token==='oblique') {if(style)return null;style=true;atlasStyleSupported=false;}
    else if(token==='bold'||token==='bolder'||token==='lighter'||
            token.length===3&&token[0]>='1'&&token[0]<='9'&&token.slice(1)==='00') {
      if(weight)return null;weight=true;if(token!=='400')atlasStyleSupported=false;
    } else if(token!=='normal')return null;
    spaces();
  }
  // Explicit size must be followed by at least one space and a nonempty family.
  if(!size || i===input.length || input[i]!==' ')return null;
  spaces();let families=0;const orderedCanonicalFamilies=[];
  function canonicalFamily(text){return text.trim().replace(/ +/g,' ').toLowerCase();}
  const globals=['inherit','initial','unset','revert','revert-layer','default'];
  const generics=['serif','sans-serif','cursive','fantasy','monospace','system-ui','ui-serif','ui-sans-serif','ui-monospace','ui-rounded','math','fangsong'];
  while(i<input.length){
    if(++families>8)return null;
    const familyStart=i;
    if(input[i]==='"'||input[i]==="'"){
      const quote=input[i++],start=i;
      while(i<input.length && input[i]!==quote)i++;
      if(i===input.length || i===start)return null;
      orderedCanonicalFamilies.push(canonicalFamily(input.slice(start,i)));
      i++;spaces();if(i<input.length && input[i]!==',')return null;
    }else{
      let words=0,generic=false;
      for(;;){
        const start=i;
        if(input[i]==='-')i++;
        if(!letter(input[i]))return null;
        i++;
        while(i<input.length && (letter(input[i])||digit(input[i])||input[i]==='-'))i++;
        const word=input.slice(start,i).toLowerCase();
        if(globals.includes(word))return null;
        if(++words>8)return null;
        if(generics.includes(word))generic=true;
        if(generic&&words>1)return null;
        if(i===input.length || input[i]===',')break;
        if(input[i]!==' ')return null;
        spaces();if(i===input.length || input[i]===',')break;
      }
      orderedCanonicalFamilies.push(canonicalFamily(input.slice(familyStart,i)));
    }
    if(i===input.length)break;
    if(input[i++]!==',')return null;
    spaces();if(i===input.length)return null;
  }
  if(!families)return null;
  return {value:input.trim(),size:Math.min(256,size),declaredSize:size,orderedCanonicalFamilies,atlasStyleSupported};
}
function fontSize(font){const p=parseFontSubset(font);return p?p.size:10;}
class CanvasPathCommands{
 #handle;
 constructor(handle){this.#handle=handle;}
 moveTo(x,y){__ls_cmd(this.#handle,11,+x,+y);}
 lineTo(x,y){__ls_cmd(this.#handle,12,+x,+y);}
 closePath(){__ls_cmd(this.#handle,13);}
 rect(x,y,w,h){__ls_cmd(this.#handle,14,+x,+y,+w,+h);}
 arc(x,y,radius,start,end,counterclockwise=false){this.ellipse(x,y,radius,radius,0,start,end,counterclockwise);}
 arcTo(x1,y1,x2,y2,radius){
  if(arguments.length<5)throw new TypeError('arcTo requires five arguments');
  const args=[+x1,+y1,+x2,+y2,+radius];
  if(args.some(value=>!Number.isFinite(value)))return;
  __ls_cmd(this.#handle,20,...args);
  if(args[4]<0)throw new WebDOMException('Negative arc radius','IndexSizeError');
 }
 roundRect(x,y,w,h,radii=0){
  if(arguments.length<4)throw new TypeError('roundRect requires four coordinates');
  const args=[+x,+y,+w,+h];
  if(args.some(value=>!Number.isFinite(value)))return;
  const corners=[];
  const iterator=radii!==null&&(typeof radii==='object'||typeof radii==='function')?radii[Symbol.iterator]:null;
  if(iterator!=null){
   for(const corner of {[Symbol.iterator]:()=>Reflect.apply(iterator,radii,[])}){
    if(corners.length===4)throw new RangeError('roundRect accepts one to four radii');
    corners.push(corner);
   }
   if(!corners.length)throw new RangeError('roundRect accepts one to four radii');
  }else corners.push(radii);
  const normalized=[];
  for(const corner of corners){
   let rx,ry;
   if(corner==null)rx=ry=0;
   else if(typeof corner==='object'||typeof corner==='function'){
    const x=corner.x,y=corner.y;
    rx=x===undefined?0:+x;
    ry=y===undefined?0:+y;
   }else rx=ry=+corner;
   if(!Number.isFinite(rx)||!Number.isFinite(ry))return;
   if(rx<0||ry<0)throw new RangeError('Negative roundRect radius');
   normalized.push([rx,ry]);
  }
  const [ul,ur=ul,lr=ul,ll=ur]=normalized;
  __ls_cmd(this.#handle,21,...args,...ul,...ur,...lr,...ll);
 }
 ellipse(x,y,rx,ry,rotation,start,end,counterclockwise=false){
  const args=[+x,+y,+rx,+ry,+rotation,+start,+end];
  if(args.some(value=>!Number.isFinite(value)))return;
  if(args[2]<0||args[3]<0)throw new WebDOMException('Negative ellipse radius','IndexSizeError');
  __ls_cmd(this.#handle,15,...args,!!counterclockwise);
 }
 quadraticCurveTo(cx,cy,x,y){__ls_cmd(this.#handle,16,+cx,+cy,+x,+y);}
 bezierCurveTo(x1,y1,x2,y2,x,y){__ls_cmd(this.#handle,17,+x1,+y1,+x2,+y2,+x,+y);}
}
const canvasPathHandles=new WeakMap();
const matrix2DFields=['m11','m12','m21','m22','m41','m42'];
const matrixAliases=[...'abcdef'];
function matrixDictionary(value){
 if(value==null)return {};
 if(typeof value!=='object'&&typeof value!=='function')throw new TypeError('Invalid geometry dictionary');
 return value;
}
function numberMember(value,key){
 const entry=value[key];
 return entry===undefined?undefined:+entry;
}
function resolveMatrixAliases(aliases,components){
 return components.map((b,index)=>{
  const a=aliases[index];
  if(a!==undefined&&b!==undefined&&a!==b&&!(Number.isNaN(a)&&Number.isNaN(b)))
   throw new TypeError('Conflicting matrix values');
  return b??a??(index===0||index===3?1:0);
 });
}
function canvasMatrix2D(value){
 value=matrixDictionary(value);
 return resolveMatrixAliases(matrixAliases.map(key=>numberMember(value,key)),
                             matrix2DFields.map(key=>numberMember(value,key)));
}
const matrixFields=Array.from({length:16},(_,i)=>`m${(i>>2)+1}${(i%4)+1}`);
const matrixIdentity=matrixFields.map((_,i)=>i%5===0?1:0);
const matrixValues=new WeakMap();
const matrix2DIndices=matrix2DFields.map(key=>matrixFields.indexOf(key));
const matrixTypedArrayPrototype=Object.getPrototypeOf(Float32Array.prototype);
const typedArrayName=Object.getOwnPropertyDescriptor(matrixTypedArrayPrototype,Symbol.toStringTag).get;
const matrixTypedArrayLength=Object.getOwnPropertyDescriptor(matrixTypedArrayPrototype,'length').get;
const matrixTypedArrayBuffer=Object.getOwnPropertyDescriptor(matrixTypedArrayPrototype,'buffer').get;
const matrixBufferResizable=Object.getOwnPropertyDescriptor(ArrayBuffer.prototype,'resizable')?.get;
const matrixBufferByteLength=Object.getOwnPropertyDescriptor(ArrayBuffer.prototype,'byteLength').get;
function matrixFromTypedArray(array,name){
 if(typedArrayName.call(array)!==name)throw new TypeError(`DOMMatrix requires a ${name}`);
 const length=matrixTypedArrayLength.call(array);
 if(length!==6&&length!==16)throw new TypeError('DOMMatrix requires six or sixteen numbers');
 const buffer=matrixTypedArrayBuffer.call(array);
 // The ArrayBuffer getters reject SharedArrayBuffer receivers.
 if(matrixBufferResizable){
  if(matrixBufferResizable.call(buffer))throw new TypeError('DOMMatrix requires a fixed-length buffer');
 }else{
  matrixBufferByteLength.call(buffer);
 }
 const is2D=length===6;
 const entries=matrixIdentity.slice();
 for(let i=0;i<length;i++)entries[is2D?matrix2DIndices[i]:i]=array[i];
 const matrix=new DOMMatrix();
 matrixValues.set(matrix,{entries,is2D});
 return matrix;
}
function matrixInit(value){
 value=matrixDictionary(value);
 // Convert inherited DOMMatrix2DInit members before DOMMatrixInit members.
 const aliases=matrixAliases.map(key=>numberMember(value,key));
 const components=matrix2DFields.map(key=>numberMember(value,key));
 const is2D=value.is2D;
 const entries=matrixFields.map((key,i)=>matrix2DIndices.includes(i)?matrixIdentity[i]:numberMember(value,key)??matrixIdentity[i]);
 const planarEntries=entries.every((entry,i)=>entry===matrixIdentity[i]);
 resolveMatrixAliases(aliases,components).forEach((entry,index)=>{entries[matrix2DIndices[index]]=entry;});
 if(is2D!==undefined&&Boolean(is2D)&&!planarEntries)throw new TypeError('Invalid 2D matrix');
 return {entries,is2D:is2D===undefined?planarEntries:Boolean(is2D)};
}
function multiplyMatrices(left,right){
 const a=left.entries,b=right.entries,is2D=left.is2D&&right.is2D;
 if(is2D){
  return {is2D,entries:[
   a[0]*b[0]+a[4]*b[1],a[1]*b[0]+a[5]*b[1],0,0,
   a[0]*b[4]+a[4]*b[5],a[1]*b[4]+a[5]*b[5],0,0,
   0,0,1,0,
   a[0]*b[12]+a[4]*b[13]+a[12],a[1]*b[12]+a[5]*b[13]+a[13],0,1
  ]};
 }
 const entries=matrixFields.map((_,i)=>{
  const row=i%4,col=i-row;
  return a[row]*b[col]+a[row+4]*b[col+1]+a[row+8]*b[col+2]+a[row+12]*b[col+3];
 });
 return {entries,is2D};
}
const radiansPerDegree=Math.PI/180;
function translateMatrix(matrix,x,y,z){
 const m=matrix.entries;
 if(z!==0)matrix.is2D=false;
 if(x===0&&y===0&&z===0)return;
 // A 2D translation does not mix components when the basis is identity.
 if(matrix.is2D&&m[0]===1&&m[1]===0&&m[4]===0&&m[5]===1){
  m[12]+=x;
  m[13]+=y;
  return;
 }
 for(let row=0;row<4;++row){
  m[12+row]+=m[row]*x+m[4+row]*y+m[8+row]*z;
 }
}
function rotateMatrixColumns(m,i,j,degrees){
 const angle=degrees%360;
 if(angle===0)return;
 const quarter=angle/90;
 const cos=Number.isInteger(quarter)?[1,0,-1,0][(quarter+4)%4]:Math.cos(angle*radiansPerDegree);
 const sin=Number.isInteger(quarter)?[0,1,0,-1][(quarter+4)%4]:Math.sin(angle*radiansPerDegree);
 for(let row=0;row<4;++row){
  const a=m[i+row],b=m[j+row];
  m[i+row]=a*cos+b*sin;
  m[j+row]=b*cos-a*sin;
 }
}
function rotateMatrixAroundAxis(m,x,y,z,degrees){
 const magnitude=Math.max(Math.abs(x),Math.abs(y),Math.abs(z));
 const angle=degrees%360;
 if(magnitude===0||!Number.isFinite(magnitude)||angle===0)return;
 if(x===0&&y===0)return rotateMatrixColumns(m,0,4,Math.sign(z)*angle);
 if(x===0&&z===0)return rotateMatrixColumns(m,8,0,Math.sign(y)*angle);
 if(y===0&&z===0)return rotateMatrixColumns(m,4,8,Math.sign(x)*angle);
 // Scale first so that normalization also works for extreme finite axes.
 x/=magnitude;y/=magnitude;z/=magnitude;
 const length=Math.hypot(x,y,z);
 x/=length;y/=length;z/=length;
 const radians=angle*radiansPerDegree;
 const cos=Math.cos(radians),sin=Math.sin(radians),oneMinusCos=1-cos;
 const xx=x*x*oneMinusCos,yy=y*y*oneMinusCos,zz=z*z*oneMinusCos;
 const xy=x*y*oneMinusCos,xz=x*z*oneMinusCos,yz=y*z*oneMinusCos;
 for(let row=0;row<4;++row){
  const a=m[row],b=m[4+row],c=m[8+row];
  m[row]=a*(cos+xx)+b*(xy+z*sin)+c*(xz-y*sin);
  m[4+row]=a*(xy-z*sin)+b*(cos+yy)+c*(yz+x*sin);
  m[8+row]=a*(xz+y*sin)+b*(yz-x*sin)+c*(cos+zz);
 }
}
function inverseMatrix({entries:m,is2D}){
 if(is2D){
  const [a,b,c,d,e,f]=matrix2DIndices.map(i=>m[i]),det=a*d-b*c;
  if(!Number.isFinite(det)||det===0)return null;
  return [d/det,-b/det,0,0,-c/det,a/det,0,0,0,0,1,0,(c*f-d*e)/det,(b*e-a*f)/det,0,1];
 }
 // Reduce the augmented [matrix | identity] by rows, pivoting on the
 // largest available coefficient before dividing each row.
 const rows=Array.from({length:4},(_,row)=>[
  m[row],m[row+4],m[row+8],m[row+12],...matrixIdentity.slice(row*4,row*4+4)
 ]);
 for(let col=0;col<4;++col){
  let pivot=col;
  for(let row=col+1;row<4;++row)if(Math.abs(rows[row][col])>Math.abs(rows[pivot][col]))pivot=row;
  const divisor=rows[pivot][col];
  if(!Number.isFinite(divisor)||divisor===0)return null;
  [rows[col],rows[pivot]]=[rows[pivot],rows[col]];
  rows[col]=rows[col].map(value=>value/divisor);
  for(let row=0;row<4;++row){
   if(row===col)continue;
   const factor=rows[row][col];
   if(factor!==0)rows[row]=rows[row].map((value,i)=>value-factor*rows[col][i]);
  }
 }
 return matrixFields.map((_,i)=>rows[i%4][4+(i>>2)]);
}
function transformGeometryPoint({entries:m,is2D},x,y,z,w){
 if(is2D&&z===0&&w===1)return new DOMPoint(m[0]*x+m[4]*y+m[12],m[1]*x+m[5]*y+m[13]);
 return new DOMPoint(...m.slice(0,4).map((_,i)=>m[i]*x+m[i+4]*y+m[i+8]*z+m[i+12]*w));
}
const pointValues=new WeakMap();
class DOMPoint{
 constructor(x=0,y=0,z=0,w=1){pointValues.set(this,[+x,+y,+z,+w]);}
 matrixTransform(matrix=undefined){
  const point=pointValues.get(this);
  if(!point)throw new TypeError('Invalid DOMPoint receiver');
  return transformGeometryPoint(matrixInit(matrix),...point);
 }
}
['x','y','z','w'].forEach((key,i)=>Object.defineProperty(DOMPoint.prototype,key,{
 get(){return pointValues.get(this)[i];},
 set(value){pointValues.get(this)[i]=+value;},
 configurable:true,enumerable:true
}));
globalThis.DOMPoint=DOMPoint;
// Canvas snapshots expose numeric matrix operations and components.
class DOMMatrix{
 constructor(values){
  const entries=[];
  if(values!==undefined){
   if(typeof values==='string')throw new TypeError('DOMMatrix string input is unsupported');
   for(const value of values){
    if(entries.length===16)throw new TypeError('DOMMatrix requires six or sixteen numbers');
    entries.push(+value);
   }
   if(entries.length!==6&&entries.length!==16)throw new TypeError('DOMMatrix requires six or sixteen numbers');
  }
  matrixValues.set(this,{entries:matrixIdentity.slice(),is2D:entries.length!==16});
  (entries.length===6?matrix2DFields:matrixFields).slice(0,entries.length).forEach((key,i)=>{this[key]=entries[i];});
 }
 static fromMatrix(other=undefined){
  const values=matrixInit(other),matrix=new DOMMatrix();
  matrixValues.set(matrix,values);
  return matrix;
 }
 static fromFloat32Array(array){return matrixFromTypedArray(array,'Float32Array');}
 static fromFloat64Array(array){return matrixFromTypedArray(array,'Float64Array');}
 get is2D(){return matrixValues.get(this).is2D;}
 get isIdentity(){return matrixValues.get(this).entries.every((value,i)=>value===matrixIdentity[i]);}
 #copy(){
  const {entries,is2D}=matrixValues.get(this),copy=new DOMMatrix();
  matrixValues.set(copy,{entries:entries.slice(),is2D});
  return copy;
 }
 multiply(other){return this.#copy().multiplySelf(other);}
 multiplySelf(other){
  const operand=matrixInit(other);
  matrixValues.set(this,multiplyMatrices(matrixValues.get(this),operand));
  return this;
 }
 preMultiplySelf(other){
  const operand=matrixInit(other);
  matrixValues.set(this,multiplyMatrices(operand,matrixValues.get(this)));
  return this;
 }
 translate(...args){return this.#copy().translateSelf(...args);}
 translateSelf(x=0,y=0,z=0){
  translateMatrix(matrixValues.get(this),+x,+y,+z);
  return this;
 }
 scale(...args){return this.#copy().scaleSelf(...args);}
 scaleSelf(x=1,y,z=1,ox=0,oy=0,oz=0){
  x=+x;
  // Trailing undefined arguments are omitted. An undefined scaleY followed
  // by another argument is converted to a number.
  y=y===undefined&&arguments[2]===undefined&&arguments[3]===undefined&&
    arguments[4]===undefined&&arguments[5]===undefined?x:+y;
  z=+z;ox=+ox;oy=+oy;oz=+oz;
  const matrix=matrixValues.get(this),m=matrix.entries;
  translateMatrix(matrix,ox,oy,oz);
  if(z!==1)matrix.is2D=false;
  if(matrix.is2D&&m[1]===0&&m[4]===0&&m[0]===1&&m[5]===1){
   m[0]=x;
   m[5]=y;
  }else{
   for(let row=0;row<4;++row){
    m[row]*=x;
    m[4+row]*=y;
    m[8+row]*=z;
   }
  }
  translateMatrix(matrix,-ox,-oy,-oz);
  return this;
 }
 scaleNonUniform(x=1,y=1){return this.#copy().scaleSelf(x,y);}
 scale3d(...args){return this.#copy().scale3dSelf(...args);}
 scale3dSelf(scale=1,ox=0,oy=0,oz=0){
  scale=+scale;
  return this.scaleSelf(scale,scale,scale,ox,oy,oz);
 }
 rotate(...args){return this.#copy().rotateSelf(...args);}
 rotateSelf(x=0,y,z){
  x=+x;
  if(y===undefined&&z===undefined){z=x;x=0;y=0;}
  else{y=+y;z=z===undefined?0:+z;}
  const matrix=matrixValues.get(this),m=matrix.entries;
  if(x!==0||y!==0)matrix.is2D=false;
  rotateMatrixColumns(m,0,4,z);
  rotateMatrixColumns(m,8,0,y);
  rotateMatrixColumns(m,4,8,x);
  return this;
 }
 rotateFromVector(...args){return this.#copy().rotateFromVectorSelf(...args);}
 rotateFromVectorSelf(x=0,y=0){
  x=+x;y=+y;
  const m=matrixValues.get(this).entries;
  const angle=x===0&&y===0?0:Math.atan2(y,x)/radiansPerDegree;
  rotateMatrixColumns(m,0,4,angle);
  return this;
 }
 rotateAxisAngle(...args){return this.#copy().rotateAxisAngleSelf(...args);}
 rotateAxisAngleSelf(x=0,y=0,z=0,angle=0){
  x=+x;y=+y;z=+z;angle=+angle;
  const matrix=matrixValues.get(this);
  if(x!==0||y!==0)matrix.is2D=false;
  rotateMatrixAroundAxis(matrix.entries,x,y,z,angle);
  return this;
 }
 skewX(...args){return this.#copy().skewXSelf(...args);}
 skewXSelf(angle=0){return this.#skew(angle,0,4);}
 skewY(...args){return this.#copy().skewYSelf(...args);}
 skewYSelf(angle=0){return this.#skew(angle,4,0);}
 #skew(angle,source,target){
  const tangent=Math.tan(+angle*radiansPerDegree),m=matrixValues.get(this).entries;
  if(tangent!==0){
   for(let row=0;row<4;++row)m[target+row]+=m[source+row]*tangent;
  }
  return this;
 }
 flipX(){return this.#copy().scaleSelf(-1,1);}
 flipY(){return this.#copy().scaleSelf(1,-1);}
 inverse(){return this.#copy().invertSelf();}
 invertSelf(){
  const matrix=matrixValues.get(this),entries=inverseMatrix(matrix);
  matrixValues.set(this,entries?{entries,is2D:matrix.is2D}:{entries:Array(16).fill(NaN),is2D:false});
  return this;
 }
 transformPoint(point){
  point=matrixDictionary(point);
  const pw=numberMember(point,'w')??1,px=numberMember(point,'x')??0;
  const py=numberMember(point,'y')??0,pz=numberMember(point,'z')??0;
  return transformGeometryPoint(matrixValues.get(this),px,py,pz,pw);
 }
 toFloat32Array(){return new Float32Array(matrixValues.get(this).entries);}
 toFloat64Array(){return new Float64Array(matrixValues.get(this).entries);}
}
matrixFields.forEach((key,i)=>Object.defineProperty(DOMMatrix.prototype,key,{
 get(){return matrixValues.get(this).entries[i];},
 set(value){
  const matrix=matrixValues.get(this);
  matrix.entries[i]=+value;
  if(matrix.entries[i]!==matrixIdentity[i]&&!matrix2DFields.includes(key))matrix.is2D=false;
 },
 configurable:true,enumerable:true
}));
matrix2DFields.forEach((key,i)=>Object.defineProperty(
 DOMMatrix.prototype,'abcdef'[i],Object.getOwnPropertyDescriptor(DOMMatrix.prototype,key)));
globalThis.DOMMatrix=DOMMatrix;
class Path2D extends CanvasPathCommands{
 constructor(path){
  const source=canvasPathHandles.get(path);
  const data=path===undefined||source!==undefined?undefined:`${path}`;
  if(data!==undefined&&data.length>128*1024)throw new RangeError('SVG path data size limit');
  const handle=__ls_new(0,0);
  super(handle);
  canvasPathHandles.set(this,handle);
  if(source!==undefined)__ls_cmd(handle,24,source,false,1,0,0,1,0,0);
  else if(data!==undefined)__ls_cmd(handle,25,data);
 }
 addPath(path,transform){
  const handle=canvasPathHandles.get(this),source=canvasPathHandles.get(path);
  if(handle===undefined||source===undefined)throw new TypeError('addPath requires a Path2D');
  const matrix=canvasMatrix2D(transform);
  if(matrix.every(Number.isFinite))__ls_cmd(handle,24,source,true,...matrix);
 }
}
globalThis.Path2D=Path2D;
function imageDataSize(width,height){
 if(!width||!height)throw new WebDOMException('Empty ImageData','IndexSizeError');
 // Match the native Canvas axis and ImageData byte limits.
 if(width>4096||height>4096||width*height>4*1024*1024)throw new RangeError('ImageData size');
}
function imageDataSettings(settings){
 const colorSpace=settings?.colorSpace,pixelFormat=settings?.pixelFormat;
 if((colorSpace!==undefined&&String(colorSpace)!=='srgb')||
    (pixelFormat!==undefined&&String(pixelFormat)!=='rgba-unorm8'))
  throw new WebDOMException('Unsupported ImageData settings','NotSupportedError');
}
class ImageData{
 #width;
 #height;
 #data;
 constructor(dataOrWidth,widthOrHeight,heightOrSettings,settings){
  if(arguments.length<2)throw new TypeError('ImageData requires at least two arguments');
  let width,height,data;
  if(dataOrWidth instanceof Uint8ClampedArray){
   data=dataOrWidth;
   width=(+widthOrHeight)>>>0;
   height=heightOrSettings===undefined?undefined:(+heightOrSettings)>>>0;
   imageDataSettings(settings);
   if(!data.length||data.length%4)throw new WebDOMException('Invalid ImageData byte length','InvalidStateError');
   const rows=data.length/(4*width);
   if(!Number.isInteger(rows)||(height!==undefined&&height!==rows))
    throw new WebDOMException('Inconsistent ImageData dimensions','IndexSizeError');
   height=rows;
  }else{
   if(ArrayBuffer.isView(dataOrWidth))throw new TypeError('ImageData requires a Uint8ClampedArray');
   width=(+dataOrWidth)>>>0;
   height=(+widthOrHeight)>>>0;
   imageDataSettings(heightOrSettings);
  }
  imageDataSize(width,height);
  this.#width=width;
  this.#height=height;
  this.#data=data??new Uint8ClampedArray(width*height*4);
 }
 get width(){return this.#width;}
 get height(){return this.#height;}
 get data(){return this.#data;}
 get colorSpace(){return 'srgb';}
 get pixelFormat(){return 'rgba-unorm8';}
 get [Symbol.toStringTag](){return 'ImageData';}
}
globalThis.ImageData=ImageData;
const bitmapToken={},bitmapState=new WeakMap();
class ImageBitmap{
 constructor(token,record){
  if(token!==bitmapToken)throw new TypeError('Illegal constructor');
  bitmapState.set(this,record);
 }
 get width(){return bitmapState.get(this)?.width??0;}
 get height(){return bitmapState.get(this)?.height??0;}
 close(){bitmapState.delete(this);}
}
globalThis.ImageBitmap=ImageBitmap;
const canvasPatterns=new WeakMap();
const canvasPatternToken=Symbol();
class CanvasPattern{
 constructor(token,data){
  if(token!==canvasPatternToken)throw new TypeError('Illegal constructor');
  canvasPatterns.set(this,data);
 }
 setTransform(transform){
  const pattern=canvasPatterns.get(this);
  if(!pattern)throw new TypeError('Illegal invocation');
  const matrix=canvasMatrix2D(transform);
  if(matrix.every(Number.isFinite))pattern.matrix=matrix;
 }
 get [Symbol.toStringTag](){return 'CanvasPattern';}
}
globalThis.CanvasPattern=CanvasPattern;
function canvasPaint(context,style){
 const pattern=canvasPatterns.get(style);
 if(pattern)return {...pattern,smoothing:!!context.imageSmoothingEnabled};
 return style;
}
const canvasFilterValues=new WeakMap();
const canvasShadowValues=new WeakMap();
const defaultCanvasShadow=[0,0,0,0,0,0,0];
const canvasFilterKinds=['brightness','contrast','grayscale','hue-rotate','invert','opacity','saturate','sepia','blur'];
const canvasFilterAngles=new Map([['deg',Math.PI/180],['grad',Math.PI/200],['rad',1],['turn',2*Math.PI]]);
const canvasFilterLengths=new Map([['px',1],['in',96],['cm',96/2.54],['mm',96/25.4],['q',96/101.6],['pt',96/72],['pc',16]]);
function canvasFilterLength(value,unit,canvas){
 if(unit===undefined)return value===0?0:NaN;
 const scale=canvasFilterLengths.get(unit);
 if(scale!==undefined)return value*scale;
 switch(unit){
 case 'em':case 'ex':{
  const size=cssLength(getComputedStyle(canvas).fontSize,NaN,10);
  return value*(unit==='em'?size:size/2);
 }
 default:return value*viewportUnitScale(unit);
 }
}
function canvasColor(value,canvas){
 if(value==='currentcolor')value=getComputedStyle(canvas).color.trim().toLowerCase()||'black';
 return shapeColor(value);
}
function canvasPaintColor(value,canvas){
 const text=value.trim().toLowerCase();
 const color=canvasColor(text,canvas);
 return color?serializePaintColor(color,text):null;
}
function canvasDropShadow(text,canvas){
 const whitespace='[\\t\\n\\f\\r ]';
 const length=cssNumber+'(?:[a-z]+)?';
 const color='(?:#[a-f0-9]+|[a-z]+(?:\\([^()]*\\))?)';
 const shadow=new RegExp('^'+whitespace+'*(?:('+color+')'+whitespace+'+)?'+
  '('+length+')'+whitespace+'+('+length+')(?:'+whitespace+'+('+length+'))?'+
  '(?:'+whitespace+'+('+color+'))?'+whitespace+'*$').exec(text);
 if(!shadow)return;
 const [,first,x,y,blur,last]=shadow;
 if(first&&last)return;
 const parseLength=new RegExp('^('+cssNumber+')([a-z]+)?$');
 const [offsetX,offsetY,sigma]=[x,y,blur??'0'].map(token=>{
  const [,quantity,unit]=parseLength.exec(token);
  return Number.isFinite(+quantity)?canvasFilterLength(+quantity,unit,canvas):NaN;
 });
 if(![offsetX,offsetY,sigma].every(Number.isFinite)||
    Math.abs(offsetX)>512||Math.abs(offsetY)>512||sigma<0)return;
 const rgba=canvasColor(first??last??'currentcolor',canvas);
 if(!rgba)return;
 const [r,g,b,a]=rgba;
 return [9,Math.min(sigma,128),offsetX,offsetY,r,g,b,a*255];
}
function parseCanvasFilters(value,element){
 const text=value.replace(/\/\*[\s\S]*?\*\//g,' ').replace(/^[\t\n\f\r ]+|[\t\n\f\r ]+$/g,'').toLowerCase();
 if(text==='none')return [];
 const filters=[];
 const filter=/[\t\n\f\r ]*([a-z-]+)\(((?:[^()]|\([^()]*\))*)\)/y;
 const parameter=new RegExp('^[\\t\\n\\f\\r ]*(?:('+cssNumber+')(%|[a-z]+)?)?[\\t\\n\\f\\r ]*$');
 while(filter.lastIndex<text.length){
  if(filters.length===8)return;
  const match=filter.exec(text);
  if(!match)return;
  const [,name,args]=match;
  if(name==='drop-shadow'){
   const stage=canvasDropShadow(args,element);
   if(!stage)return;
   filters.push(stage);
   continue;
  }
  const kind=canvasFilterKinds.indexOf(name),parsed=parameter.exec(args);
  if(kind<0||!parsed)return;
  const [,quantity,unit]=parsed;
  let amount=quantity===undefined?(kind===3||kind===8?0:1):Number(quantity);
  if(!Number.isFinite(amount))return;
  if(kind===3){
   if(unit===undefined){if(amount!==0)return;}
   else{
    const scale=canvasFilterAngles.get(unit);
    if(scale===undefined)return;
    amount*=scale;
    if(!Number.isFinite(amount))return;
   }
  }else if(kind===8){
   if(amount<0)return;
   amount=Math.max(0,Math.min(128,canvasFilterLength(amount,unit,element)));
   if(!Number.isFinite(amount))return;
  }else{
   if(amount<0||(unit!==undefined&&unit!=='%'))return;
   if(unit==='%')amount/=100;
   amount=Math.min(amount,kind===0||kind===1||kind===6?Number.MAX_VALUE/8:1);
  }
  filters.push([kind,amount]);
 }
 if(filters.length)return filters;
}
class Context2D extends CanvasPathCommands{
 #font;
 #fontSize;
 #fontRequest;
 get filter(){return canvasFilterValues.get(this);}
 set filter(value){
  const text=`${value}`;
  const filters=parseCanvasFilters(text,this.canvas);
  if(!filters)return;
  __ls_cmd(this.canvas.__h,32,filters);
  canvasFilterValues.set(this,text);
 }
 get shadowColor(){
  const [,,,r,g,b,a]=canvasShadowValues.get(this);
  if(a!==255)return `rgba(${r}, ${g}, ${b}, ${Number((a/255).toFixed(3))})`;
  return '#'+[r,g,b].map(channel=>channel.toString(16).padStart(2,'0')).join('');
 }
 set shadowColor(value){
  const rgba=canvasColor(`${value}`.trim().toLowerCase(),this.canvas);
  if(!rgba)return;
  const [x,y,blur]=canvasShadowValues.get(this),[r,g,b,a]=rgba;
  this.#setShadow([x,y,blur,r,g,b,a*255]);
 }
 get shadowOffsetX(){return canvasShadowValues.get(this)[0];}
 set shadowOffsetX(value){this.#setShadowNumber(0,+value);}
 get shadowOffsetY(){return canvasShadowValues.get(this)[1];}
 set shadowOffsetY(value){this.#setShadowNumber(1,+value);}
 get shadowBlur(){return canvasShadowValues.get(this)[2];}
 set shadowBlur(value){this.#setShadowNumber(2,+value);}
 #setShadowNumber(index,value){
  if(!Number.isFinite(value)||index===2&&value<0)return;
  const shadow=canvasShadowValues.get(this).slice();
  shadow[index]=value;
  this.#setShadow(shadow);
 }
 #setShadow(shadow){
  __ls_cmd(this.canvas.__h,33,shadow);
  canvasShadowValues.set(this,shadow);
 }
 get font(){return this.#font;}
 set font(value){
  const text=String(value);
  if(text===this.#font)return;
  const parsed=parseFontSubset(text);
  if(!parsed)return;
  this.#font=parsed.value;
  this.#fontSize=parsed.size;
  this.#fontRequest=Object.freeze({families:Object.freeze(parsed.orderedCanonicalFamilies),regular:parsed.atlasStyleSupported});
 }
 get fillStyle(){return this.__fillStyle;}
 set fillStyle(value){
  if(typeof value!=='string'){this.__fillStyle=value;return;}
  const paint=canvasPaintColor(value,this.canvas);
  if(paint!==null)this.__fillStyle=__ls_color(paint);
 }
 get strokeStyle(){return this.__strokeStyle;}
 set strokeStyle(value){
  if(typeof value!=='string'){this.__strokeStyle=value;return;}
  const paint=canvasPaintColor(value,this.canvas);
  if(paint!==null)this.__strokeStyle=__ls_color(paint);
 }
 get lineWidth(){return this.__lineWidth;}set lineWidth(value){value=+value;if(Number.isFinite(value)&&value>0)this.__lineWidth=value;}
 get miterLimit(){return this.__miterLimit;}set miterLimit(value){value=+value;if(Number.isFinite(value)&&value>0)this.__miterLimit=value;}
 get lineCap(){return this.__lineCap;}set lineCap(value){value=String(value);if(['butt','round','square'].includes(value))this.__lineCap=value;}
 get lineJoin(){return this.__lineJoin;}set lineJoin(value){value=String(value);if(['miter','round','bevel'].includes(value))this.__lineJoin=value;}
 get lineDashOffset(){return this.__lineDashOffset;}
 set lineDashOffset(value){value=+value;if(Number.isFinite(value))this.__lineDashOffset=value;}
 setLineDash(segments){
  if(segments===null||(typeof segments!=='object'&&typeof segments!=='function'))
   throw new TypeError('setLineDash requires an iterable object');
  const dash=[];
  for(const segment of segments){
   if(dash.length>=128)throw new RangeError('Canvas line dash limit');
   dash.push(+segment);
  }
  if(dash.some(segment=>!Number.isFinite(segment)||segment<0))return;
  if(dash.length%2){
   if(dash.length>64)throw new RangeError('Canvas line dash limit');
   dash.push(...dash);
  }
  this.__lineDash=dash;
 }
 getLineDash(){return this.__lineDash.slice();}
 __strokePathOptions(handle){
  if(this.__lineDash.length)return [handle??null,this.__lineDash,this.lineDashOffset];
  return handle===undefined?[]:[handle];
 }
 constructor(canvas){super(canvas.__h);this.canvas=canvas;resetCanvasContext(this);}
 fillRect(x,y,w,h){__ls_cmd(this.canvas.__h,0,x,y,w,h,canvasPaint(this,this.fillStyle),this.globalAlpha,this.globalCompositeOperation);}
 clearRect(x,y,w,h){__ls_cmd(this.canvas.__h,1,x,y,w,h);}
 strokeRect(x,y,w,h){
  if(arguments.length<4)throw new TypeError('strokeRect requires four arguments');
  const rect=[+x,+y,+w,+h];
  if(!rect.every(Number.isFinite)||(rect[2]===0&&rect[3]===0))return;
  __ls_cmd(this.canvas.__h,29,canvasPaint(this,this.strokeStyle),this.globalAlpha,this.globalCompositeOperation,
   this.lineWidth,this.miterLimit,this.lineCap,this.lineJoin,...rect,
   ...(this.__lineDash.length?[this.__lineDash,this.lineDashOffset]:[]));
 }
 save(){
  if(this.stack.length>=64)throw Error('Canvas state limit');
  this.stack.push([this.fillStyle,this.globalAlpha,this.globalCompositeOperation,this.font,this.textAlign,this.textBaseline,
   this.imageSmoothingEnabled,this.strokeStyle,this.lineWidth,this.miterLimit,this.lineCap,this.lineJoin,this.__lineDash,this.lineDashOffset,
   canvasFilterValues.get(this),canvasShadowValues.get(this)]);
  __ls_cmd(this.canvas.__h,2);
 }
 restore(){
  const state=this.stack.pop();
  if(state){
   let filter,shadow;
   [this.fillStyle,this.globalAlpha,this.globalCompositeOperation,this.font,this.textAlign,this.textBaseline,
    this.imageSmoothingEnabled,this.strokeStyle,this.lineWidth,this.miterLimit,this.lineCap,this.lineJoin,this.__lineDash,this.lineDashOffset,filter,shadow]=state;
   canvasFilterValues.set(this,filter);
   canvasShadowValues.set(this,shadow);
  }
  __ls_cmd(this.canvas.__h,3);
 }
 translate(x,y){__ls_cmd(this.canvas.__h,4,x,y);}
 scale(x,y){__ls_cmd(this.canvas.__h,5,x,y);}
 rotate(a){__ls_cmd(this.canvas.__h,6,a);}
 transform(a,b,c,d,e,f){
  if(arguments.length<6)throw new TypeError('transform requires six arguments');
  const matrix=[+a,+b,+c,+d,+e,+f];
  if(matrix.every(Number.isFinite))__ls_cmd(this.canvas.__h,27,...matrix);
 }
 setTransform(a,b,c,d,e,f){
  if(arguments.length>1&&arguments.length<6)throw new TypeError('setTransform requires a matrix or six arguments');
  const matrix=arguments.length<=1?canvasMatrix2D(a):[+a,+b,+c,+d,+e,+f];
  if(matrix.every(Number.isFinite))__ls_cmd(this.canvas.__h,7,...matrix);
 }
 resetTransform(){__ls_cmd(this.canvas.__h,7,1,0,0,1,0,0);}
 getTransform(){return new DOMMatrix(__ls_cmd(this.canvas.__h,28));}
 reset(){
  const [width,height]=__ls_size(this.canvas.__h);
  __ls_size(this.canvas.__h,width,height);
  resetCanvasContext(this);
 }
 beginPath(){__ls_cmd(this.canvas.__h,10);}
 fill(pathOrRule='nonzero',rule='nonzero'){
  const handle=canvasPathHandles.get(pathOrRule);
  if(handle===undefined)rule=pathOrRule;
  else rule=String(rule);
  if(rule!=='nonzero'&&rule!=='evenodd')throw new TypeError('Invalid Canvas fill rule');
  __ls_cmd(this.canvas.__h,18,canvasPaint(this,this.fillStyle),this.globalAlpha,this.globalCompositeOperation,rule==='evenodd',
   ...(handle===undefined?[]:[handle]));
 }
 stroke(path){
  const handle=canvasPathHandles.get(path);
  if(arguments.length&&handle===undefined)throw new TypeError('stroke requires a Path2D or no argument');
  __ls_cmd(this.canvas.__h,19,canvasPaint(this,this.strokeStyle),this.globalAlpha,this.globalCompositeOperation,
   this.lineWidth,this.miterLimit,this.lineCap,this.lineJoin,...this.__strokePathOptions(handle));
 }
 clip(pathOrRule='nonzero',rule='nonzero'){
  const handle=canvasPathHandles.get(pathOrRule);
  rule=String(handle===undefined?pathOrRule:rule);
  if(rule!=='nonzero'&&rule!=='evenodd')throw new TypeError('Invalid Canvas fill rule');
  __ls_cmd(this.canvas.__h,26,rule==='evenodd',...(handle===undefined?[]:[handle]));
 }
 isPointInPath(pathOrX,xOrY,yOrRule,rule='nonzero'){
  const handle=canvasPathHandles.get(pathOrX);
  if(arguments.length<(handle===undefined?2:3))throw new TypeError('isPointInPath requires two coordinates');
  const x=+(handle===undefined?pathOrX:xOrY),y=+(handle===undefined?xOrY:yOrRule);
  rule=String(handle===undefined?(yOrRule===undefined?'nonzero':yOrRule):rule);
  if(rule!=='nonzero'&&rule!=='evenodd')throw new TypeError('Invalid Canvas fill rule');
  return Number.isFinite(x)&&Number.isFinite(y)&&__ls_cmd(this.canvas.__h,22,x,y,rule==='evenodd',
   ...(handle===undefined?[]:[handle]));
 }
 isPointInStroke(pathOrX,xOrY,yIfPath){
  const handle=canvasPathHandles.get(pathOrX);
  if(arguments.length<(handle===undefined?2:3))throw new TypeError('isPointInStroke requires two coordinates');
  const x=+(handle===undefined?pathOrX:xOrY),y=+(handle===undefined?xOrY:yIfPath);
  return Number.isFinite(x)&&Number.isFinite(y)&&__ls_cmd(this.canvas.__h,23,x,y,
   this.lineWidth,this.miterLimit,this.lineCap,this.lineJoin,...this.__strokePathOptions(handle));
 }
 createLinearGradient(...a){return new Gradient('linear',a);}
 createRadialGradient(...a){return new Gradient('radial',a);}
 createConicGradient(startAngle,x,y){
  if(arguments.length<3)throw new TypeError('createConicGradient requires three arguments');
  const args=[startAngle,x,y].map(value=>{
   const number=+value;
   if(!Number.isFinite(number))throw new TypeError('createConicGradient requires finite arguments');
   return number;
  });
  return new Gradient('conic',args);
 }
 createPattern(image,repetition=null){
  const canvas=image instanceof Canvas,localImage=image instanceof LocalImage,bitmap=image instanceof ImageBitmap;
  if(!canvas&&!localImage&&!bitmap)throw new TypeError('Unsupported pattern source');
  repetition=repetition===null?'':`${repetition}`;
  if(localImage&&!image.__h){
   if(image.__error)throw new WebDOMException('Broken image pattern source','InvalidStateError');
   return null;
  }
  const handle=bitmap?bitmapState.get(image)?.handle:image.__h;
  if(bitmap&&!handle)throw new WebDOMException('Closed ImageBitmap','InvalidStateError');
  const [width,height]=localImage?[image.naturalWidth,image.naturalHeight]:__ls_size(handle);
  if(!width||!height){
   if(canvas)throw new WebDOMException('Empty canvas pattern source','InvalidStateError');
   return null;
  }
  if(repetition==='')repetition='repeat';
  if(!['repeat','repeat-x','repeat-y','no-repeat'].includes(repetition))
   throw new WebDOMException('Invalid pattern repetition','SyntaxError');
  const source=__ls_pattern(handle);
  if(!source)return null;
  return new CanvasPattern(canvasPatternToken,{kind:'pattern',source,width,height,matrix:[1,0,0,1,0,0],
   repeat:[repetition==='repeat'||repetition==='repeat-x',repetition==='repeat'||repetition==='repeat-y']});
 }
 #textAlignment(){return this.textAlign==='center'?.5:this.textAlign==='right'||this.textAlign==='end'?1:0;}
 measureText(text){let f=this.#fontSize,m=__ls_cmd(this.canvas.__h,9,String(text),f,this.#fontRequest);
  if(m.actualBoundingBoxLeft||m.actualBoundingBoxRight||m.actualBoundingBoxAscent||m.actualBoundingBoxDescent){
   let x=m.width*this.#textAlignment();
   let y=this.textBaseline==='top'?f:this.textBaseline==='middle'?f/2:0;
   m.actualBoundingBoxLeft+=x;m.actualBoundingBoxRight-=x;m.actualBoundingBoxAscent-=y;m.actualBoundingBoxDescent+=y;
  }return m;}
 fillText(text,x,y,maxWidth){
  text=String(text);x=+x;y=+y;
  const limit=maxWidth===undefined?Infinity:+maxWidth;
  if(!Number.isFinite(x)||!Number.isFinite(y)||!(limit>0))return;
  const f=this.#fontSize;
  if(this.textBaseline==='top')y+=f;
  else if(this.textBaseline==='middle')y+=f/2;
  __ls_cmd(this.canvas.__h,8,text,x,y,canvasPaint(this,this.fillStyle),f,this.globalAlpha,
   this.globalCompositeOperation,this.#fontRequest,this.#textAlignment(),limit===Infinity?null:limit);
 }
 drawImage(image,...a){
  const local=image instanceof LocalImage,video=image instanceof LocalVideo,bitmap=image instanceof ImageBitmap;
  if(!(image instanceof Canvas)&&!local&&!video&&!bitmap)throw Error('Unsupported image');
  if(image instanceof LocalImage&&!image.__h){if(image.__error){let error=Error('Cannot draw broken image: '+image.__error);error.name='InvalidStateError';throw error;}return;}
  const handle=video?image.__videoFrame():bitmap?bitmapState.get(image)?.handle:image.__h;
  if(video&&!handle)return;
  if(bitmap&&!handle)throw new WebDOMException('Closed ImageBitmap','InvalidStateError');
  const iw=video?image.videoWidth:local?image.naturalWidth:image.width;
  const ih=video?image.videoHeight:local?image.naturalHeight:image.height;
  let sx=0,sy=0,sw=iw,sh=ih,dx,dy,dw=iw,dh=ih;
  if(a.length===2)[dx,dy]=a;else if(a.length===4)[dx,dy,dw,dh]=a;else if(a.length===8)[sx,sy,sw,sh,dx,dy,dw,dh]=a;else throw Error('drawImage argument count');
  if(!iw||!ih){let error=Error('Cannot draw an empty canvas');error.name='InvalidStateError';throw error;}
  if(local||video){const backing=__ls_size(handle);sx*=backing[0]/iw;sw*=backing[0]/iw;sy*=backing[1]/ih;sh*=backing[1]/ih;}
  __ls_draw(this.canvas.__h,handle,sx,sy,sw,sh,dx,dy,dw,dh,this.globalAlpha,this.globalCompositeOperation,!!this.imageSmoothingEnabled);
 }
 createImageData(widthOrImage,height,settings){
  if(arguments.length===1&&widthOrImage instanceof ImageData)
   return new ImageData(widthOrImage.width,widthOrImage.height);
  if(arguments.length<2)throw new TypeError('createImageData requires ImageData or two dimensions');
  return new ImageData(Math.abs((+widthOrImage)|0),Math.abs((+height)|0),settings);
 }
 getImageData(x,y,w,h,settings){
  if(arguments.length<4)throw new TypeError('getImageData requires four arguments');
  x=(+x)|0;y=(+y)|0;w=(+w)|0;h=(+h)|0;
  imageDataSettings(settings);
  if(w<0){x+=w;w=-w;}
  if(h<0){y+=h;h=-h;}
  imageDataSize(w,h);
  // Clamp an out-of-range origin to keep native integer conversion from wrapping it into view.
  x=Math.max(-2147483648,x);y=Math.max(-2147483648,y);
  return new ImageData(new Uint8ClampedArray(__ls_pixels(this.canvas.__h,x,y,w,h)),w,h);
 }
 putImageData(image,x,y){
  const data=image.data;
  const buffer=data.byteOffset===0&&data.byteLength===data.buffer.byteLength
   ?data.buffer:data.buffer.slice(data.byteOffset,data.byteOffset+data.byteLength);
  __ls_put(this.canvas.__h,buffer,image.width,image.height,x,y);
 }
}
function resetCanvasContext(context){
 canvasFilterValues.set(context,'none');
 canvasShadowValues.set(context,defaultCanvasShadow);
 context.fillStyle='black';context.globalAlpha=1;context.globalCompositeOperation='source-over';
 context.strokeStyle='black';context.lineWidth=1;context.miterLimit=10;context.lineCap='butt';context.lineJoin='miter';
 context.__lineDash=[];context.lineDashOffset=0;
 context.font='10px monospace';context.textAlign='start';context.textBaseline='alphabetic';
 context.imageSmoothingEnabled=true;context.stack=[];
}
const classWhitespace=/[\t\n\f\r ]+/;
function classNames(element){return String(element.className??'').split(classWhitespace).filter(Boolean);}
function classToken(token){
 token=String(token);
 if(!token)throw SyntaxError('Class token must not be empty');
 if(classWhitespace.test(token))throw Object.assign(Error('Class token must not contain ASCII whitespace'),{name:'InvalidCharacterError'});
 return token;
}
class ClassList{
 constructor(element){this.element=element;}
 __tokens(){return [...new Set(classNames(this.element))];}
 get value(){return this.element.className;}
 set value(value){this.element.className=value;}
 get length(){return this.__tokens().length;}
 item(index){return this.__tokens()[(+index)>>>0]??null;}
 contains(token){return this.__tokens().includes(String(token));}
 add(...tokens){
  if(tokens.length||this.element.hasAttribute('class'))
   this.value=[...new Set([...this.__tokens(),...tokens.map(classToken)])].join(' ');
 }
 remove(...tokens){
  const names=tokens.map(classToken);
  if(this.element.hasAttribute('class'))this.value=this.__tokens().filter(name=>!names.includes(name)).join(' ');
 }
 toggle(token,force){
  const name=classToken(token),present=this.contains(name);
  const enabled=force===undefined?!present:!!force;
  if(enabled!==present){if(enabled)this.add(name);else this.remove(name);}
  return enabled;
 }
 replace(token,replacement){
  const name=classToken(token),next=classToken(replacement),names=this.__tokens();
  const index=names.indexOf(name);
  if(index<0)return false;
  names[index]=next;
  this.value=[...new Set(names)].join(' ');
  return true;
 }
 [Symbol.iterator](){return this.__tokens()[Symbol.iterator]();}
 toString(){return this.value;}
}
function customStyleName(name){return /^--[a-z0-9_-]+$/i.test(name);}
function stylePropertyKey(name){
 name=String(name);
 if(customStyleName(name))return name;
 if(!/^-?[a-z][a-z0-9-]*$/i.test(name))return '';
 if(name.includes('-')||name===name.toUpperCase()){
  name=name.toLowerCase().replace(/-([a-z])/g,(_,letter)=>letter.toUpperCase());
 }
 return name in CSSStyleDeclaration.prototype?'':name;
}
const inlineStyleState=new WeakMap();
const cssEmbeddedText=/(?:blob:|data:image\/(?:png|jpeg)(?=[;,\s]))/i;
const cssEmbeddedImage=/^\s*url\(\s*["']?\s*(?:blob:|data:image\/(?:png|jpeg)(?=[;,\s]))/i;
const cssBackgroundProperty=/^background(?:-image)?$/;
let hasInlineCssEmbedded=false;
function reflectedInlineStyle(element){
 const raw=element.__attributes?.style??null,state=inlineStyleState.get(element.style);
 if(!state?.reflected)return raw;
 const overridden=new Set(),updates=[];
 for(const key of state.modified){
  const name=styleCssName(key),value=element.style[key];
  overridden.add(name);
  if(value!=null&&value!=='')updates.push(name+': '+value+(state.important.has(key)?' !important':'')+';');
 }
 const declarations=[];
 if(raw)eachCssDeclaration(raw,part=>{
  const colon=part.indexOf(':');
  if(colon<0)return;
  const name=part.slice(0,colon).trim(),key=customStyleName(name)?name:name.toLowerCase();
  if(!overridden.has(key))declarations.push(part.trim()+';');
 });
 return declarations.concat(updates).join(' ');
}
function changeInlineStyle(state,key,write){
 if(state.loading||state.writing)return write();
 const element=state.owner.deref();
 if(!element)return write();
 const observed=mutationRegistrations.size>0;
 const oldValue=observed?reflectedInlineStyle(element):null;
 state.writing=true;
 let result;
 try{result=write();}finally{state.writing=false;}
 if(result){
  shapePaintRevision++;
  const current=element.style[key];
  if(!hasInlineCssEmbedded&&typeof current==='string'&&cssEmbeddedText.test(current)){
   const name=styleCssName(key);
   if(cssBackgroundProperty.test(name)||customStyleName(name))hasInlineCssEmbedded=true;
  }
  if(!observed){
   state.reflected ||= element.__attributes?.style!=null||(current!=null&&current!=='');
   return result;
  }
  state.reflected=true;
  const value=reflectedInlineStyle(element);
  if(!value&&oldValue===null)state.reflected=false;
  else if(value!==oldValue)queueMutation(element,'attributes',{attributeName:'style',oldValue});
 }
 return result;
}
class CSSStyleDeclaration{
 constructor(element){
  const modified=new Set(),important=new Set();
  // A detached canvas can release its native surface without waiting for GC.
  const state={owner:new WeakRef(element),modified,important,reflected:false,writing:false,loading:false};
  function update(key,write){
   if(typeof key!=='string'||(!customStyleName(key)&&!shapeProperties.test(styleCssName(key))))return write();
   return changeInlineStyle(state,key,()=>{
    if(!write())return false;
    modified.delete(key);modified.add(key);important.delete(key);
    return true;
   });
  }
  const proxy=new Proxy(this,{
   set(target,key,value,receiver){
    return update(key,()=>Reflect.set(target,key,value,receiver));
   },
   deleteProperty(target,key){
    return update(key,()=>Reflect.deleteProperty(target,key));
   }
  });
  inlineStyleState.set(proxy,state);
  return proxy;
 }
 getPropertyValue(name){
  const key=stylePropertyKey(name);
  // The body getter also exposes the renderer's default color.
  const value=this===body.style&&key==='backgroundColor'?bodyColor:
   key&&Object.hasOwn(this,key)?this[key]:undefined;
  return value==null?'':String(value);
 }
 setProperty(name,value,priority=''){
  const key=stylePropertyKey(name);
  if(!key)return;
  const text=String(value??'');
  if(!text){this.removeProperty(name);return;}
  const flag=String(priority??'').toLowerCase();
  if(!flag||flag==='important'){
   const state=inlineStyleState.get(this);
   if(!customStyleName(key)&&!shapeProperties.test(styleCssName(key))){this[key]=text;return;}
   changeInlineStyle(state,key,()=>{
    this[key]=text;
    if(flag)state.important.add(key);
    return true;
   });
  }
 }
 removeProperty(name){
  const key=stylePropertyKey(name);
  const old=this.getPropertyValue(name);
  const property=key&&Object.getOwnPropertyDescriptor(this,key);
  if(property?.set)this[key]=undefined;
  else if(!property||property.configurable)delete this[key];
  return old;
 }
}
const domNodeLimit=4096;
const webMouseProperties=new WeakMap();
const mutationState=new WeakMap(),mutationTargets=new WeakMap(),mutationDetached=new WeakMap();
const pendingMutations=new Set(),mutationRegistrations=new Set();
const mutationJob=Promise.resolve(),enqueueMutationJob=mutationJob.then.bind(mutationJob);
const mutationObservationLimit=256,mutationRecordLimit=1024,mutationQueueLimit=4096,mutationDetachedLimit=1024;
let queuedMutationCount=0,detachedCount=0,observerOrder=0,mutationJobPending=false;
const emptyMutationNodes=mutationNodeList();
function takeMutationRecords(state){
 const records=state.records;
 queuedMutationCount-=records.length;
 state.records=[];
 return records;
}
function clearMutationDetached(registration){
 for(const node of registration.detached){
  mutationDetached.get(node).delete(registration);
  --detachedCount;
 }
 registration.detached.clear();
}
function scheduleMutationDelivery(state){
 pendingMutations.add(state);
 if(mutationJobPending)return;
 mutationJobPending=true;
 enqueueMutationJob(()=>{
  mutationJobPending=false;
  const batch=[...pendingMutations].sort((a,b)=>a.order-b.order);
  pendingMutations.clear();
  for(const state of batch){
   const records=takeMutationRecords(state);
   for(const registration of state.targets.values())clearMutationDetached(registration);
   if(records.length)try{state.callback.call(state.observer,records,state.observer);}catch(error){reportConsole(true,[error]);}
  }
 });
}
function* mutationAncestors(target){
 for(let node=target,remaining=domNodeLimit;node&&remaining--;node=node.__parent){
  const registrations=mutationTargets.get(node);
  if(registrations)yield* registrations.values();
  const detached=mutationDetached.get(node);
  if(detached)yield* detached;
 }
}
function preserveDetachedMutations(parent,child){
 if(!mutationRegistrations.size)return;
 for(const registration of mutationAncestors(parent)){
  if(detachedCount>=mutationDetachedLimit)break;
  if(!registration.options.subtree||registration.detached.has(child))continue;
  let registrations=mutationDetached.get(child);
  if(!registrations)mutationDetached.set(child,registrations=new Set());
  registrations.add(registration);
  registration.detached.add(child);
  ++detachedCount;
  scheduleMutationDelivery(registration.state);
 }
}
function queueMutation(target,type,details){
 if(!mutationRegistrations.size||queuedMutationCount>=mutationQueueLimit)return;
 const interested=new Map();
 for(const {state,node,options} of mutationAncestors(target)){
  if((node!==target&&!options.subtree)||!options[type])continue;
  if(type==='attributes'&&options.filter&&!options.filter.has(details.attributeName))continue;
  const wantsOldValue=options[type+'OldValue'];
  if(!interested.has(state)||wantsOldValue)interested.set(state,wantsOldValue?details.oldValue:null);
 }
 let addedNodes,removedNodes;
 for(const [state,oldValue] of interested){
  if(queuedMutationCount>=mutationQueueLimit)break;
  if(state.records.length>=mutationRecordLimit)continue;
  state.records.push(Object.freeze({type,target,attributeName:details.attributeName??null,attributeNamespace:null,oldValue,
   addedNodes:addedNodes??=(details.addedNodes?mutationNodeList(details.addedNodes):emptyMutationNodes),
   removedNodes:removedNodes??=(details.removedNodes?mutationNodeList(details.removedNodes):emptyMutationNodes),
   previousSibling:details.previousSibling??null,nextSibling:details.nextSibling??null}));
  ++queuedMutationCount;
  scheduleMutationDelivery(state);
 }
}
function mutationNodeList(nodes){
 const list=nodes?.slice()??[];
 Object.defineProperty(list,'item',{value:index=>list[(+index)>>>0]??null});
 return Object.freeze(list);
}
globalThis.MutationObserver=class MutationObserver{
 constructor(callback){
  if(typeof callback!=='function')throw TypeError('MutationObserver callback must be a function');
  mutationState.set(this,{callback,observer:this,order:observerOrder++,targets:new Map(),records:[]});
 }
 observe(target,options){
  const state=mutationState.get(this);
  if(!(target instanceof DomNode))throw TypeError('Expected a DOM node');
  if(options!=null&&typeof options!=='object'&&typeof options!=='function')
   throw TypeError('Expected MutationObserver options');
  const {attributeFilter,attributeOldValue,attributes,characterData,characterDataOldValue,childList,subtree}=options??{};
  let filter;
  if(attributeFilter!==undefined){
   if((typeof attributeFilter!=='object'&&typeof attributeFilter!=='function')||
      typeof attributeFilter?.[Symbol.iterator]!=='function')
    throw TypeError('Expected an attribute filter sequence');
   filter=new Set();
   let count=0;
   for(const name of attributeFilter){
    if(++count>mutationObservationLimit)throw RangeError('MutationObserver attribute filter limit');
    filter.add(`${name}`);
   }
  }
  const settings={filter,attributes:attributes===undefined?(attributeOldValue!==undefined||!!filter):!!attributes,
   attributesOldValue:!!attributeOldValue,characterData:characterData===undefined?characterDataOldValue!==undefined:!!characterData,
   characterDataOldValue:!!characterDataOldValue,childList:!!childList,subtree:!!subtree};
  if((!settings.childList&&!settings.attributes&&!settings.characterData)||
     (!settings.attributes&&(settings.attributesOldValue||filter))||(!settings.characterData&&settings.characterDataOldValue))
   throw TypeError('Invalid MutationObserver options');
  const existing=state.targets.get(target);
  if(existing){
   clearMutationDetached(existing);
   existing.options=settings;
   return;
  }
  if(mutationRegistrations.size>=mutationObservationLimit){
   for(const entry of mutationRegistrations)if(!entry.deref())mutationRegistrations.delete(entry);
   if(mutationRegistrations.size>=mutationObservationLimit)throw RangeError('MutationObserver observation limit');
  }
  const registration={state,node:target,options:settings,detached:new Set()};
  registration.reference=new WeakRef(registration);
  mutationRegistrations.add(registration.reference);
  let registrations=mutationTargets.get(target);
  if(!registrations)mutationTargets.set(target,registrations=new Map());
  registrations.set(this,registration);
  state.targets.set(target,registration);
 }
 disconnect(){
  const state=mutationState.get(this);
  for(const [target,registration] of state.targets){
   clearMutationDetached(registration);
   mutationTargets.get(target).delete(this);
   mutationRegistrations.delete(registration.reference);
  }
  state.targets.clear();
  takeMutationRecords(state);
  pendingMutations.delete(state);
 }
 takeRecords(){
  return takeMutationRecords(mutationState.get(this));
 }
};
class DomNode extends WebEventTarget{
 get onmousemove(){return webMouseProperties.get(this)??null;}
 set onmousemove(handler){
  if(typeof handler==='function'){
   webMouseProperties.set(this,handler);
   webPointerSubscriptions=true;
  }else webMouseProperties.delete(this);
 }
 get parentNode(){return this.__parent??null;}
 get parentElement(){return this.__parent instanceof Element?this.__parent:null;}
 get ownerDocument(){return this===documentRoot?null:documentRoot;}
 get isConnected(){return computedConnected(this);}
 get childNodes(){return this.__childNodes?.slice()??[];}
 get firstChild(){return this.__childNodes?.[0]??null;}
 get lastChild(){return this.__childNodes?.at(-1)??null;}
 get previousSibling(){return this.#sibling(-1);}
 get nextSibling(){return this.#sibling(1);}
 #sibling(offset){
  const siblings=this.__parent?.__childNodes;
  const index=siblings?.indexOf(this)??-1;
  return index<0?null:siblings[index+offset]??null;
 }
 remove(){if(this.__parent instanceof ParentNode)this.__parent.removeChild(this);}
 cloneNode(deep=false){return cloneDomNode(this,!!deep);}
}
function elementSibling(node,direction){
 const siblings=node.__parent?.__childNodes,index=siblings?.indexOf(node)??-1;
 if(index>=0)for(let i=index+direction;i>=0&&i<siblings.length;i+=direction)
  if(siblings[i] instanceof Element)return siblings[i];
 return null;
}
class CharacterNode extends DomNode{
 constructor(type,name,data){super();this.nodeType=type;this.nodeName=name;this.data=data;}
 get data(){return this.__data;}
 set data(value){
  const text=String(value),oldValue=this.__data;
  this.__data=text;
  if(this.__parent instanceof LocalStyleElement)mountedStyleCache=undefined;
  if(mutationRegistrations.size&&oldValue!==undefined)queueMutation(this,'characterData',{oldValue});
 }
 get nodeValue(){return this.data;}
 set nodeValue(value){this.data=value??'';}
 get textContent(){return this.data;}
 set textContent(value){this.nodeValue=value;}
 get previousElementSibling(){return elementSibling(this,-1);}
 get nextElementSibling(){return elementSibling(this,1);}
}
class ParentNode extends DomNode{
 get children(){return this.__childNodes.filter(child=>child instanceof Element);}
 get firstElementChild(){return this.__childNodes.find(child=>child instanceof Element)??null;}
 get lastElementChild(){return this.__childNodes.findLast(child=>child instanceof Element)??null;}
 get childElementCount(){let count=0;for(const child of this.__childNodes)if(child instanceof Element)count++;return count;}
 get textContent(){
  const text=[],pending=this.__childNodes.slice().reverse();
  while(pending.length){
   const child=pending.pop();
   if(child.nodeType===3)text.push(child.data);
   else if(child instanceof Element)for(let i=child.__childNodes.length-1;i>=0;i--)pending.push(child.__childNodes[i]);
  }
  return text.join('');
 }
 set textContent(value){
  const text=value==null?'':String(value),removedNodes=this.childNodes;
  const addedNodes=text?[new CharacterNode(3,'#text',text)]:[];
  for(const child of removedNodes)detachNode(this,child,false);
  for(const child of addedNodes)attachNode(this,child,0,false);
  if(mutationRegistrations.size&&(removedNodes.length||addedNodes.length))queueMutation(this,'childList',{addedNodes,removedNodes});
 }
 appendChild(child){return this.insertBefore(child,null);}
 append(...nodes){
  for(const node of nodes)this.appendChild(node instanceof DomNode?node:new CharacterNode(3,'#text',String(node)));
 }
 insertBefore(child,reference=null){
  if(!(child instanceof ParentNode)&&!(child instanceof CharacterNode))throw TypeError('Expected a DOM child node');
  const nodes=this.__childNodes,previous=child.__parent;
  if(reference!==null&&!nodes.includes(reference))throw new WebDOMException('Reference is not a child','NotFoundError');
  if(previous&&!(previous instanceof ParentNode))throw new WebDOMException('Cannot move the document root','HierarchyRequestError');
  let depth=0;
  for(let ancestor=this;ancestor;ancestor=ancestor.parentNode??
      (ancestor instanceof DocumentFragment?templateHosts.get(ancestor):null)){
   if(ancestor===child)throw new WebDOMException('Cannot insert an ancestor','HierarchyRequestError');
   if(++depth>=domNodeLimit)throw new RangeError('DOM tree depth limit');
  }
  if(child===reference)return child;
  if(child instanceof DocumentFragment){
   const length=child.__childNodes.length;
   if(nodes.length+length>domNodeLimit)throw new RangeError('DOM child node limit');
   if(length){
    if(depth>1)checkFragmentDepth(child,domNodeLimit-depth);
    insertFragment(this,child,reference===null?nodes.length:nodes.indexOf(reference));
   }
   return child;
  }
  if(previous!==this&&nodes.length>=domNodeLimit)throw new RangeError('DOM child node limit');
  if(previous)detachNode(previous,child);
  return attachNode(this,child,reference===null?nodes.length:nodes.indexOf(reference));
 }
 removeChild(child){
  if(!this.__childNodes.includes(child))throw new WebDOMException('Node is not a child','NotFoundError');
  detachNode(this,child);
  return child;
 }
 querySelector(selector){return query(this,selector,true);}
 querySelectorAll(selector){return query(this,selector,false);}
}
class DocumentFragment extends ParentNode{
 constructor(){super();this.__childNodes=[];}
 get nodeType(){return 11;}
 get nodeName(){return '#document-fragment';}
 get nodeValue(){return null;}
 set nodeValue(value){}
 getElementById(id){
  id=String(id);
  if(id)for(const element of descendants(this))if(element.id===id)return element;
  return null;
 }
}
globalThis.DocumentFragment=DocumentFragment;
class DOMStringMap{
 constructor(){throw TypeError('Illegal constructor');}
}
Object.defineProperty(DOMStringMap.prototype,Symbol.toStringTag,{value:'DOMStringMap',configurable:true});
globalThis.DOMStringMap=DOMStringMap;
function dataAttribute(key){
 if(typeof key!=='string'||/-[a-z]/.test(key))return null;
 return 'data-'+key.replace(/[A-Z]/g,letter=>'-'+letter.toLowerCase());
}
function elementDataset(element){
 const read=key=>{
  const attribute=dataAttribute(key);
  return attribute===null?undefined:element.__attributes?.[attribute];
 };
 const write=(key,value)=>{
  const attribute=dataAttribute(key);
  if(attribute===null)throw new WebDOMException('Invalid dataset property name','SyntaxError');
  if(/[\0\t\n\f\r />=]/.test(attribute))throw new WebDOMException('Invalid data attribute name','InvalidCharacterError');
  element.setAttribute(attribute,`${value}`);
  return true;
 };
 const dataset=new Proxy(Object.create(DOMStringMap.prototype),{
  get(target,key,receiver){return read(key)??Reflect.get(target,key,receiver);},
  has(target,key){return read(key)!==undefined||Reflect.has(target,key);},
  set(target,key,value,receiver){
   return typeof key==='string'&&receiver===dataset?write(key,value):Reflect.set(target,key,value,receiver);
  },
  deleteProperty(target,key){
   if(read(key)!==undefined){element.removeAttribute(dataAttribute(key));return true;}
   return Reflect.deleteProperty(target,key);
  },
  defineProperty(target,key,descriptor){
   if(typeof key!=='string')return Reflect.defineProperty(target,key,descriptor);
   if(descriptor.configurable===false||!Object.hasOwn(descriptor,'value')&&!Object.hasOwn(descriptor,'writable'))return false;
   return write(key,descriptor.value);
  },
  ownKeys(target){
   const keys=Object.keys(element.__attributes??{}).filter(name=>name.startsWith('data-')&&!/[A-Z]/.test(name));
   return keys.map(name=>name.slice(5).replace(/-([a-z])/g,(_,letter)=>letter.toUpperCase())).concat(Reflect.ownKeys(target));
  },
  getOwnPropertyDescriptor(target,key){
   const value=read(key);
   return value===undefined?Reflect.getOwnPropertyDescriptor(target,key):{value,writable:true,enumerable:true,configurable:true};
  },
  preventExtensions(){return false;},
 });
 return dataset;
}
class Element extends ParentNode{
 #clicking=false;
 #dataset;
 constructor(id='',tagName=''){
  super();
  if(id)this.__attributes=Object.assign(Object.create(null),{id});
  this.tagName=tagName;this.style=new CSSStyleDeclaration(this);this.__childNodes=[];
 }
 get nodeType(){return 1;}
 get nodeName(){return this.tagName;}
 get previousElementSibling(){return elementSibling(this,-1);}
 get nextElementSibling(){return elementSibling(this,1);}
 get id(){return this.getAttribute('id')??'';}
 set id(value){this.setAttribute('id',value);}
 get className(){return this.getAttribute('class')??'';}
 set className(value){this.setAttribute('class',value);}
 get classList(){return this.__classList||(this.__classList=new ClassList(this));}
 getAttribute(name){
  const key=asciiLowercase(String(name));
  return key==='style'?reflectedInlineStyle(this):this.__attributes?.[key]??null;
 }
 hasAttribute(name){return this.getAttribute(name)!==null;}
 get hidden(){return this.hasAttribute('hidden');}
 set hidden(value){if(value)this.setAttribute('hidden','');else this.removeAttribute('hidden');}
 get dataset(){return this.#dataset??=elementDataset(this);}
 setAttribute(name,value){
  const key=asciiLowercase(String(name)),text=String(value);
  const oldValue=mutationRegistrations.size?this.getAttribute(key):null;
  if(key==='style'||this.__attributes?.[key]!==text)shapePaintRevision++;
  (this.__attributes??=Object.create(null))[key]=text;
  if(key==='style'){
   if(cssEmbeddedText.test(text))hasInlineCssEmbedded=true;
   resetComputedInline(this.style);
  }
  if(mutationRegistrations.size)queueMutation(this,'attributes',{attributeName:key,oldValue});
 }
 removeAttribute(name){
  const key=asciiLowercase(String(name)),oldValue=this.getAttribute(key);
  if(key==='style')resetComputedInline(this.style);
  if(oldValue===null)return;
  shapePaintRevision++;
  if(this.__attributes)delete this.__attributes[key];
  if(mutationRegistrations.size)queueMutation(this,'attributes',{attributeName:key,oldValue});
 }
 matches(selector){return querySelectors(selector).some(parsed=>matchesShapeSelector(this,parsed,this));}
 closest(selector){
  const parsed=querySelectors(selector);
  if(!parsed.length)return null;
  for(let candidate=this;candidate;candidate=candidate.parentElement)
   if(parsed.some(part=>matchesShapeSelector(candidate,part,this)))return candidate;
  return null;
 }
 click(){
  if(this.#clicking||this instanceof LocalControl&&this.disabled)return;
  this.#clicking=true;
  try{
   const finish=this instanceof LocalInput?this.__checkActivation():null;
   const accepted=dispatchWebEvent(this,new WebEvent('click',{bubbles:true,cancelable:true,composed:true}));
   if(finish)finish(accepted);
   if(accepted&&this instanceof LocalLabel)this.control?.click();
  }finally{this.#clicking=false;}
 }
 getBoundingClientRect(){return new WebDOMRect(...(elementClientRect(this)??[]));}
 getClientRects(){
  const box=elementClientRect(this);
  return new WebDOMRectList(domRectListToken,box?new WebDOMRect(...box):null);
 }
 get clientWidth(){return elementClientSize(this,2,innerWidth);}
 get clientHeight(){return elementClientSize(this,3,innerHeight);}
 get clientLeft(){return elementClientBorder(this,0);}
 get clientTop(){return elementClientBorder(this,1);}
 get offsetWidth(){return Math.round(elementLayout(this)?.borderWidth??0);}
 get offsetHeight(){return Math.round(elementLayout(this)?.borderHeight??0);}
 get offsetLeft(){return elementOffset(this,0);}
 get offsetTop(){return elementOffset(this,1);}
 get offsetParent(){return elementLayout(this)?.offsetParentLayout?.node??null;}
}
class LocalControl extends Element{
 get disabled(){return this.hasAttribute('disabled');}
 set disabled(value){if(value)this.setAttribute('disabled','');else this.removeAttribute('disabled');}
}
const inputTypes=new Set('button checkbox color date datetime-local email file hidden image month number password radio range reset search submit tel text time url week'.split(' '));
function inputNumber(text){
 return /^-?(?:\d+(?:\.\d+)?|\.\d+)(?:e[+-]?\d+)?$/i.test(text??'')&&Number.isFinite(+text)?+text:NaN;
}
class LocalInput extends LocalControl{
 #value;
 #checked;
 #indeterminate=false;
 constructor(){super('','INPUT');}
 get type(){const value=this.getAttribute('type')?.toLowerCase();return inputTypes.has(value)?value:'text';}
 set type(value){this.setAttribute('type',value);}
 get checked(){return this.#checked??this.defaultChecked;}
 set checked(value){this.#checked=!!value;}
 get defaultChecked(){return this.hasAttribute('checked');}
 set defaultChecked(value){if(value)this.setAttribute('checked','');else this.removeAttribute('checked');}
 get indeterminate(){return this.#indeterminate;}
 set indeterminate(value){this.#indeterminate=!!value;}
 get defaultValue(){return this.getAttribute('value')??'';}
 set defaultValue(value){this.setAttribute('value',value);}
 get min(){return this.getAttribute('min')??'';}
 set min(value){this.setAttribute('min',value);}
 get max(){return this.getAttribute('max')??'';}
 set max(value){this.setAttribute('max',value);}
 get step(){return this.getAttribute('step')??'';}
 set step(value){this.setAttribute('step',value);}
 setAttribute(name,value){super.setAttribute(name,value);this.#attributeChanged(name);}
 removeAttribute(name){super.removeAttribute(name);this.#attributeChanged(name);}
 #attributeChanged(name){
  if(this.#value!==undefined&&/^(?:type|min|max|step)$/i.test(String(name)))this.#value=this.#sanitize(this.#value);
 }
 get #valueMode(){
  const type=this.type;
  return type==='checkbox'||type==='radio'?'on':/^(?:button|hidden|image|reset|submit)$/.test(type)?'attribute':'state';
 }
 get value(){
  const mode=this.#valueMode;
  if(mode==='on')return this.getAttribute('value')??'on';
  if(mode==='attribute')return this.defaultValue;
  return this.#sanitize(this.#value??this.defaultValue);
 }
 set value(value){
  const text=String(value);
  if(this.#valueMode==='state')this.#value=this.#sanitize(text);
  else this.defaultValue=text;
 }
 get valueAsNumber(){return this.type==='range'||this.type==='number'?inputNumber(this.value):NaN;}
 set valueAsNumber(value){
  const number=Number(value);
  if(!Number.isNaN(number)&&!Number.isFinite(number))throw new TypeError('Expected a finite number');
  if(this.type!=='range'&&this.type!=='number')throw new WebDOMException('This input has no numeric value','InvalidStateError');
  this.value=Number.isNaN(number)?'':String(number);
 }
 #sanitize(text){
  const type=this.type;
  if(type==='color')return /^#[a-f\d]{6}$/i.test(text)?text.toLowerCase():'#000000';
  if(type==='number')return Number.isFinite(inputNumber(text))?text:'';
  if(type!=='range')return text.replace(/[\r\n]/g,'');
  const lower=inputNumber(this.min),upper=inputNumber(this.max);
  const min=Number.isFinite(lower)?lower:0,max=Math.max(min,Number.isFinite(upper)?upper:100);
  const number=inputNumber(text);
  let value=Math.max(min,Math.min(max,Number.isFinite(number)?number:min/2+max/2));
  if(this.step.toLowerCase()!=='any'){
   const candidate=inputNumber(this.step),step=candidate>0?candidate:1;
   const initial=inputNumber(this.defaultValue),base=Number.isFinite(lower)?lower:Number.isFinite(initial)?initial:0;
   const quotient=(value-base)/step;
   if(Number.isFinite(quotient)){
    let index=Math.round(quotient);
    if(base+index*step>max)index--;
    if(base+index*step<min)index++;
    const nearest=Number((base+index*step).toPrecision(15));
    if(nearest>=min&&nearest<=max)value=nearest;
   }
  }
  return String(value);
 }
 __checkActivation(){
  if(this.type!=='checkbox')return null;
  const checked=this.checked,indeterminate=this.indeterminate;
  this.checked=!checked;
  this.indeterminate=false;
  return accepted=>{
   if(!accepted){this.checked=checked;this.indeterminate=indeterminate;return;}
   if(!this.isConnected)return;
   dispatchWebEvent(this,new WebEvent('input',{bubbles:true,composed:true}),true);
   dispatchWebEvent(this,new WebEvent('change',{bubbles:true}),true);
  };
 }
}
class LocalOption extends LocalControl{
 #selected;
 #dirty=false;
 constructor(){super('','OPTION');}
 get text(){return this.textContent.replace(/[\t\n\f\r ]+/g,' ').replace(/^ | $/g,'');}
 set text(value){this.textContent=value;}
 get value(){return this.getAttribute('value')??this.text;}
 set value(value){this.setAttribute('value',value);}
 get defaultSelected(){return this.hasAttribute('selected');}
 set defaultSelected(value){if(value)this.setAttribute('selected','');else this.removeAttribute('selected');}
 get selected(){return this.#selected??this.defaultSelected;}
 set selected(value){
  this.#dirty=true;this.#selected=!!value;
  optionSelect(this.parentElement)?.__normalizeSelection(this.#selected?this:null);
 }
 __select(value){this.#selected=value;}
 setAttribute(name,value){super.setAttribute(name,value);this.#attributeChanged(name);}
 removeAttribute(name){super.removeAttribute(name);this.#attributeChanged(name);}
 #attributeChanged(name){
  if(String(name).toLowerCase()!=='selected'||this.#dirty)return;
  this.#selected=undefined;
  optionSelect(this.parentElement)?.__normalizeSelection(this.selected?this:null);
 }
}
function Option(text='',value,defaultSelected=false,selected=false){
 if(!new.target)throw new TypeError('Option constructor requires new');
 const element=new LocalOption();
 element.text=String(text);
 if(arguments.length>1)element.value=String(value);
 if(defaultSelected)element.defaultSelected=true;
 element.__select(!!selected);
 return element;
}
Option.prototype=LocalOption.prototype;
class LocalSelect extends LocalControl{
 constructor(){super('','SELECT');}
 get options(){return this.children.flatMap(child=>child instanceof LocalOption?[child]:
  child.tagName==='OPTGROUP'?child.children.filter(option=>option instanceof LocalOption):[]);}
 get length(){return this.options.length;}
 get multiple(){return this.hasAttribute('multiple');}
 set multiple(value){
  if(value)this.setAttribute('multiple','');else this.removeAttribute('multiple');
 }
 setAttribute(name,value){super.setAttribute(name,value);if(/^(?:multiple|size)$/i.test(String(name)))this.__normalizeSelection();}
 removeAttribute(name){super.removeAttribute(name);if(/^(?:multiple|size)$/i.test(String(name)))this.__normalizeSelection();}
 get type(){return this.multiple?'select-multiple':'select-one';}
 get selectedOptions(){return this.options.filter(option=>option.selected);}
 get selectedIndex(){return this.options.findIndex(option=>option.selected);}
 set selectedIndex(value){
  const index=Number(value)|0;
  this.options.forEach((option,i)=>option.__select(i===index));
 }
 get value(){return this.selectedOptions[0]?.value??'';}
 set value(value){const text=String(value);this.selectedIndex=this.options.findIndex(option=>option.value===text);}
 add(element,before=null){
  if(!(element instanceof LocalOption)&&element?.tagName!=='OPTGROUP')throw TypeError('Expected an option or optgroup');
  const anchor=before instanceof Element?before:before===null?null:this.options[Number(before)|0]??null;
  if(anchor&&optionSelect(anchor.parentElement)!==this)throw new WebDOMException('Option is outside the select','NotFoundError');
  (anchor?.parentElement??this).insertBefore(element,anchor);
 }
 __normalizeSelection(preferred=null){
  if(this.multiple)return;
  const options=this.options,selected=options.filter(option=>option.selected);
  const winner=preferred??selected.at(-1)??(+this.getAttribute('size')>1?null:options.find(option=>
   !option.disabled&&!(option.parentElement?.tagName==='OPTGROUP'&&option.parentElement.hasAttribute('disabled'))));
  for(const option of options)option.__select(option===winner);
 }
}
class LocalButton extends LocalControl{constructor(){super('','BUTTON');}}
class LocalLabel extends Element{
 constructor(){super('','LABEL');}
 get htmlFor(){return this.getAttribute('for')??'';}
 set htmlFor(value){this.setAttribute('for',value);}
 get control(){
  if(this.hasAttribute('for')){
   const id=this.htmlFor;
   if(!id)return null;
   let root=this;
   while(root.parentNode)root=root.parentNode;
   for(const control of descendants(root))if(control.id===id)
    return control instanceof LocalControl&&!(control instanceof LocalOption)&&control.type!=='hidden'?control:null;
   return null;
  }
  for(const control of descendants(this))
   if(control instanceof LocalControl&&!(control instanceof LocalOption)&&control.type!=='hidden')return control;
  return null;
 }
}
function optionSelect(parent){
 if(parent?.tagName==='OPTGROUP')parent=parent.parentElement;
 return parent instanceof LocalSelect?parent:null;
}
const formElements={input:LocalInput,select:LocalSelect,option:LocalOption,button:LocalButton,label:LocalLabel};
function formElement(tag){const type=Object.hasOwn(formElements,tag)?formElements[tag]:null;return type?new type():null;}
Object.assign(globalThis,{HTMLInputElement:LocalInput,HTMLOptionElement:LocalOption,HTMLSelectElement:LocalSelect,
 HTMLButtonElement:LocalButton,HTMLLabelElement:LocalLabel,Option});
const domRectListToken={};
class WebDOMRectList{
 constructor(token,rect){
  if(token!==domRectListToken)throw new TypeError('Illegal constructor');
  if(rect)Object.defineProperty(this,0,{value:rect,enumerable:true});
 }
 get length(){return Object.hasOwn(this,0)?1:0;}
 item(index){return (+index>>>0)===0&&this.length?this[0]:null;}
 *[Symbol.iterator](){if(this.length)yield this[0];}
 get [Symbol.toStringTag](){return 'DOMRectList';}
}
globalThis.DOMRectList=WebDOMRectList;
class LocalStyleElement extends Element{
 constructor(){super('','STYLE');}
 get media(){return this.getAttribute('media')??'';}
 set media(value){this.setAttribute('media',value);}
 get type(){return this.getAttribute('type')??'';}
 set type(value){this.setAttribute('type',value);}
 get textContent(){
  return this.__childNodes.filter(node=>node.nodeType===3).map(node=>node.data).join('');
 }
 set textContent(value){super.textContent=value;}
 setAttribute(name,value){super.setAttribute(name,value);mountedStyleCache=undefined;}
 removeAttribute(name){super.removeAttribute(name);mountedStyleCache=undefined;}
}
function styleTree(node){
 const pending=[node];
 while(pending.length){
  const current=pending.pop();
  if(current instanceof LocalStyleElement)return true;
  if(current.__childNodes?.length)for(const child of current.__childNodes)pending.push(child);
 }
 return false;
}
function attachNode(parent,child,index=parent.__childNodes.length,notify=true){
 const nodes=parent.__childNodes;
 if(nodes.length>=domNodeLimit)throw new RangeError('DOM child node limit');
 nodes.splice(index,0,child);
 child.__parent=parent;
 if(child instanceof Element)shapePaintRevision++;
 if(child instanceof LocalOption||child.tagName==='OPTGROUP')optionSelect(parent)?.__normalizeSelection();
 if(parent instanceof LocalStyleElement||styleTree(child))mountedStyleCache=undefined;
 paintRootsCache=undefined;
 if(hasTemplateMedia&&child instanceof Element&&computedConnected(parent))attachTemplateMedia(child);
 if(notify&&mutationRegistrations.size)
  queueMutation(parent,'childList',{addedNodes:[child],previousSibling:nodes[index-1],nextSibling:nodes[index+1]});
 return child;
}
function detachNode(parent,child,notify=true){
 const nodes=parent.__childNodes,index=nodes.indexOf(child),previousSibling=nodes[index-1],nextSibling=nodes[index+1];
 preserveDetachedMutations(parent,child);
 nodes.splice(index,1);
 child.__parent=undefined;
 if(child instanceof Element)shapePaintRevision++;
 if(child instanceof LocalOption||child.tagName==='OPTGROUP')optionSelect(parent)?.__normalizeSelection();
 if(parent instanceof LocalStyleElement||styleTree(child))mountedStyleCache=undefined;
 paintRootsCache=undefined;
 if(notify&&mutationRegistrations.size)queueMutation(parent,'childList',{removedNodes:[child],previousSibling,nextSibling});
}
function insertFragment(parent,fragment,index){
 const addedNodes=fragment.childNodes,nodes=parent.__childNodes;
 const previousSibling=nodes[index-1],nextSibling=nodes[index];
 for(const child of addedNodes)detachNode(fragment,child,false);
 if(mutationRegistrations.size)queueMutation(fragment,'childList',{removedNodes:addedNodes});
 for(const child of addedNodes)attachNode(parent,child,index++,false);
 if(mutationRegistrations.size)queueMutation(parent,'childList',{addedNodes,previousSibling,nextSibling});
}
function checkFragmentDepth(fragment,depthLimit){
 const pending=[[fragment,0]];
 while(pending.length){
  const [node,depth]=pending.pop();
  if(depth>depthLimit)throw new RangeError('DOM tree depth limit');
  for(const child of node.__childNodes??[])pending.push([child,depth+1]);
 }
}
function cloneDomNode(node,deep){
 function copy(source){
  if(source instanceof DocumentFragment)return new DocumentFragment();
  if(source instanceof CharacterNode)return new CharacterNode(source.nodeType,source.nodeName,source.data);
  if(!(source instanceof Element))throw new WebDOMException('Cannot clone this node','NotSupportedError');
  const target=source instanceof Canvas?new Canvas('',null,[source.width,source.height]):
   documentRoot.createElement(source.tagName);
  const style=source.getAttribute('style');
  if(source.__attributes||style!==null){
   target.__attributes=Object.assign(Object.create(null),source.__attributes);
   if(style!==null)target.__attributes.style=style;
  }
  deferTemplateMedia(target);
  return target;
 }
 const clone=copy(node);
 if(deep){
  const pending=[[node,clone]];
  while(pending.length){
   const [source,target]=pending.pop();
   for(const child of source.__childNodes??[]){
    const copied=copy(child);
    attachNode(target,copied,target.__childNodes.length,false);
    pending.push([child,copied]);
   }
   if(source instanceof LocalTemplateElement)pending.push([source.content,target.content]);
  }
 }
 return clone;
}
Object.defineProperties(DomNode,{
 ELEMENT_NODE:{value:1},TEXT_NODE:{value:3},COMMENT_NODE:{value:8},DOCUMENT_NODE:{value:9},DOCUMENT_FRAGMENT_NODE:{value:11}
});
Object.defineProperty(DomNode.prototype,'DOCUMENT_FRAGMENT_NODE',{value:11});
globalThis.Node=DomNode;
class Canvas extends Element{
 #handle;
 #size;
 constructor(id='',handle=null,deferredSize=null){
  super(id);this.tagName='CANVAS';this.__ctx=null;
  this.#size=deferredSize;
  this.#handle=handle||(deferredSize?null:__ls_new(300,150));
 }
 get __h(){
  if(this.#size){this.#handle=__ls_new(...this.#size);this.#size=null;}
  return this.#handle;
 }
 get width(){return this.#size?.[0]??__ls_size(this.__h)[0];}
 set width(n){__ls_size(this.__h,+n,this.height);if(this.__ctx)resetCanvasContext(this.__ctx);}
 get height(){return this.#size?.[1]??__ls_size(this.__h)[1];}
 set height(n){__ls_size(this.__h,this.width,+n);if(this.__ctx)resetCanvasContext(this.__ctx);}
 getContext(kind,options){
  if(kind==='2d')return this.__gl?null:(this.__ctx||(this.__ctx=new Context2D(this)));
  if((kind==='webgl2'||kind==='webgl'||kind==='experimental-webgl')&&!this.__ctx&&
     typeof globalThis.__ls_getWebGL2==='function'){
   const context=globalThis.__ls_getWebGL2(this,options,kind==='webgl2'?2:1);
   if(context)this.__gl=context;
   return context;
  }
  return null;
 }
}
// All assets resolve within the bundled wallpaper namespace.
function canonicalName(name){return typeof name==='string'&&name.length>0&&name.length<=4096&&!/[\\:?\x00-\x1f]/.test(name)&&name.split('/').every(p=>p&&p!=='.'&&p!=='..');}
function virtualURL(name){return 'file:///wallpaper/'+name.split('/').map(encodeURIComponent).join('/');}
function resolveWallpaperURL(value,entry,keepDirectory=false){
 let raw=String(value),cut=raw.search(/[?#]/),suffix=cut<0?'':raw.slice(cut),path=cut<0?raw:raw.slice(0,cut);
 let parts;
 if(/^file:\/\/\/wallpaper\//i.test(path)){parts=[];path=path.slice(18);}
 else {if(/^[a-z][a-z0-9+.-]*:/i.test(path)||path.startsWith('/')||path.includes('\\'))throw Error('Only local wallpaper URLs are supported');parts=entry.split('/').slice(0,-1);}
 path=decodeURIComponent(path);
 if(/[\\:\x00-\x1f]/.test(path)||path.startsWith('/'))throw Error('Invalid local wallpaper path');
 const directory=keepDirectory&&/(?:^|\/)(?:\.{1,2})?$/.test(path);
 for(let p of path.split('/')){if(!p||p==='.')continue;if(p==='..'){if(!parts.length)throw Error('URL escapes wallpaper root');parts.pop();}else parts.push(p);}
 const name=parts.join('/');
 if(!canonicalName(name)&&!(directory&&!name))throw Error('Invalid local wallpaper path');
 return {name,directory,url:virtualURL(name)+(directory&&name?'/':'')+suffix};
}
function resolveWallpaperReference(value,base,keepDirectory=false){
 if(typeof value!=='string'||value.length>65536||/[\x00-\x1f\x7f]/.test(value))throw new TypeError('Invalid wallpaper resource URL');
 const raw=value.replace(/^ +| +$/g,'');
 if(/^file:\/\/\/wallpaper\//i.test(raw))return resolveWallpaperURL(raw,'',keepDirectory);
 if(base.blocked)throw new TypeError('Nonlocal wallpaper base URL');
 if(!raw||raw.startsWith('?')||raw.startsWith('#')){
  const url=base.url.split('#',1)[0];
  return {...base,url:(raw.startsWith('?')?url.split('?',1)[0]:url)+raw};
 }
 const entry=base.directory?(base.name?base.name+'/':''):base.name;
 return resolveWallpaperURL(raw,entry,keepDirectory);
}
function wallpaperURLComponent(value,encode){
 return value.replace(encode,char=>encodeURIComponent(char).replace("'",'%27'));
}
function wallpaperURLSuffix(suffix){
 const hashAt=suffix.indexOf('#');
 const query=hashAt<0?suffix:suffix.slice(0,hashAt);
 const hash=hashAt<0?'':suffix.slice(hashAt);
 return {query:wallpaperURLComponent(query,/[ "'<>\u007f-\u{10ffff}]/gu),
  hash:wallpaperURLComponent(hash,/[ "<>`\u007f-\u{10ffff}]/gu)};
}
// URL objects use the same canonical paths as the bundled resource resolver.
function localURLParts(input,base){
 if(input.length>65536||/[\x00-\x1f\x7f]/.test(input))throw new TypeError('Invalid wallpaper URL');
 let raw=input.replace(/^ +| +$/g,'');
 if(/^blob:/i.test(raw)){
  const opaque=/^blob:(null\/[a-z\d-]+)(?=[?#]|$)/i.exec(raw);
  if(!opaque)throw new TypeError('Invalid wallpaper object URL');
  return {blob:true,pathname:opaque[1],...wallpaperURLSuffix(raw.slice(opaque[0].length))};
 }
 if(base?.blob){
  if(raw.startsWith('#'))return {...base,...wallpaperURLSuffix(base.query+raw)};
  if(!/^file:\/\/\/wallpaper(?:\/|[?#]|$)/i.test(raw))throw new TypeError('An object URL has no directory');
  base=undefined;
 }
 if(base&&/^\/wallpaper(?=\/|[?#]|$)/i.test(raw))raw='file://'+raw;
 raw=raw.replace(/^file:\/\/\/wallpaper(?=[?#]|$)/i,'file:///wallpaper/');
 if(!base&&!/^file:\/\/\/wallpaper\//i.test(raw))throw new TypeError('An absolute wallpaper URL is required');
 const resolved=resolveWallpaperReference(raw,base??{},true);
 const pathEnd=resolved.url.search(/[?#]|$/);
 const pathname=resolved.url.slice('file://'.length,pathEnd);
 return {...resolved,pathname,...wallpaperURLSuffix(resolved.url.slice(pathEnd))};
}
class URL{
 #location;#params;
 constructor(input,base){
  if(!arguments.length)throw new TypeError('A URL is required');
  input=webUSVString(input);
  if(base!==undefined)base=webUSVString(base);
  try{this.#location=localURLParts(input,base===undefined?undefined:localURLParts(base));}
  catch(_){throw new TypeError('Invalid wallpaper URL');}
 }
 #replace(location){
  this.#location=location;
  if(this.#params)replaceLinkedSearchParams(this.#params,location.query.slice(1));
 }
 get href(){return (this.#location.blob?'blob:':'file://')+this.#location.pathname+this.#location.query+this.#location.hash;}
 set href(input){this.#replace(new URL(input).#location);}
 get origin(){return 'null';}
 get protocol(){return this.#location.blob?'blob:':'file:';}
 get username(){return '';}
 get password(){return '';}
 get host(){return '';}
 get hostname(){return '';}
 get port(){return '';}
 get pathname(){return this.#location.pathname;}
 set pathname(input){
  const path=webUSVString(input).replace(/ /g,'%20').replace(/\?/g,'%3F').replace(/#/g,'%23');
  if(this.#location.blob)return;
  try{
   const location=localURLParts('file://'+(path.startsWith('/')?path:'/'+path));
   this.#location={...location,query:this.#location.query,hash:this.#location.hash};
  }catch(_){throw new TypeError('Invalid wallpaper pathname');}
 }
 get search(){return this.#location.query.length>1?this.#location.query:'';}
 set search(input){
  const query=webUSVString(input);
  this.#replace({...this.#location,query:query?wallpaperURLComponent(query.startsWith('?')?query:'?'+query,
   /[ "'#<>\x00-\x1f\u007f-\u{10ffff}]/gu):''});
 }
 get hash(){return this.#location.hash.length>1?this.#location.hash:'';}
 set hash(input){
  const hash=webUSVString(input);
  this.#location.hash=hash?wallpaperURLComponent(hash.startsWith('#')?hash:'#'+hash,
   /[ "<>`\x00-\x1f\u007f-\u{10ffff}]/gu):'';
 }
 get searchParams(){
  return this.#params??=createLinkedSearchParams(this.#location.query.slice(1),query=>{
   this.#location.query=query?'?'+query:'';
  });
 }
 toString(){return this.href;}
 toJSON(){return this.href;}
 static canParse(input,base){
  if(!arguments.length)throw new TypeError('A URL is required');
  return URL.parse(input,base)!==null;
 }
 static parse(input,base){
  if(!arguments.length)throw new TypeError('A URL is required');
  input=webUSVString(input);
  if(base!==undefined)base=webUSVString(base);
  try{return new URL(input,base);}catch(_){return null;}
 }
}
globalThis.URL=URL;
function wallpaperEntryURL(entry){return {name:entry,url:virtualURL(entry),directory:false};}
function wallpaperDocumentBase(entry,fallback=wallpaperEntryURL(entry)){
 const base=head.children.find(child=>child.tagName==='BASE'&&child.getAttribute('href')!==null);
 if(!base)return fallback;
 try{return resolveWallpaperReference(base.getAttribute('href'),wallpaperEntryURL(entry),true);}
 catch(_){return {...fallback,blocked:true};}
}
function resolveDocumentResource(value,entry){
 return resolveWallpaperReference(value,wallpaperDocumentBase(entry));
}
// The wallpaper owns a bounded, same-document history. Virtual URL changes
// never replace the document or request a different filesystem/network file.
const maxHistoryEntries=64,maxHistoryStateBytes=16*1024;
let historyEntries=[],historyIndex=0;
function resetWebLocation(entry){
 historyEntries=[{location:wallpaperEntryURL(entry),state:'null'}];historyIndex=0;
}
resetWebLocation('index.html');
function activeHistoryEntry(){return historyEntries[historyIndex];}
function stateValue(entry){return entry.state===undefined?undefined:JSON.parse(entry.state);}
function historyState(value){
 if(value===undefined)return undefined;
 let state;
 try{
  state=JSON.stringify(value,(_,property)=>{
   if(typeof property==='function'||typeof property==='undefined'||typeof property==='symbol'||
      typeof property==='number'&&!Number.isFinite(property))throw new TypeError();
   return property;
  });
 }catch(_){throw Object.assign(Error('Wallpaper history state must be JSON-compatible'),{name:'DataCloneError'});}
 if(state===undefined||state.length>maxHistoryStateBytes||webTextBytes(state)>maxHistoryStateBytes)
  throw Object.assign(Error('Wallpaper history state size limit'),{name:'DataCloneError'});
 return state;
}
function pathnameFor(url){return url.slice('file://'.length).split(/[?#]/,1)[0];}
function queryFor(url){return url.split('#',1)[0].match(/\?.+$/)?.[0]??'';}
function fragmentFor(url){
 const index=url.indexOf('#');
 return index<0?null:url.slice(index+1);
}
function resolveNavigationURL(value){
 const current=activeHistoryEntry().location;
 let raw=String(value);
 try{
  if(raw.length>8192||/[\x00-\x1f\x7f]/.test(raw))throw Error('Invalid navigation URL');
  raw=raw.replace(/^ +| +$/g,'');
  if(raw.startsWith('//'))throw Error('Nonlocal navigation URL');
  if(raw.startsWith('/')){
   const [match,first,rest]=/^\/([^/?#]*)(.*)$/.exec(raw);
   const path=decodeURIComponent(first).toLowerCase()==='wallpaper'?rest.replace(/^\//,''):match.slice(1);
   return resolveWallpaperReference('file:///wallpaper/'+path,current,true);
  }
  const entry=webResourceEntry??imageEntry;
  const base=!raw||/^[?#]/.test(raw)?current:wallpaperDocumentBase(entry,current);
  return resolveWallpaperReference(raw,base,true);
 }catch(_){throw Object.assign(Error('Only same-project wallpaper navigation URLs are supported'),{name:'SecurityError'});}
}
function storeNavigation(location,state,replace){
 const entry={location,state};
 if(replace){historyEntries[historyIndex]=entry;return;}
 historyEntries.length=historyIndex+1;
 historyEntries.push(entry);
 if(historyEntries.length>maxHistoryEntries)historyEntries.shift();
 historyIndex=historyEntries.length-1;
}
function notifyNavigation(type,fields){
 const event=Object.assign(new WebEvent(type),fields);
 dispatchWebEvent(globalThis,event,true,globalThis,true);
}
function notifyHashChange(oldURL,newURL){
 if(fragmentFor(oldURL)!==fragmentFor(newURL))notifyNavigation('hashchange',{oldURL,newURL});
}
function traverseHistory(delta=0){
 delta=Math.trunc(Number(delta));
 if(!delta||Math.abs(delta)>=maxHistoryEntries)return;
 queueWebTask(()=>{
  const next=historyIndex+delta;
  if(next<0||next>=historyEntries.length)return;
  const oldURL=activeHistoryEntry().location.url;
  historyIndex=next;
  const entry=activeHistoryEntry();
  notifyNavigation('popstate',{state:stateValue(entry)});
  notifyHashChange(oldURL,entry.location.url);
 },0);
}
function navigateLocation(value,replace=false){
 const oldURL=activeHistoryEntry().location.url,location=resolveNavigationURL(value);
 if(oldURL===location.url)return;
 if(fragmentFor(oldURL)!==fragmentFor(location.url))
  queueWebTask(()=>{
   if(oldURL.split('#',1)[0]===location.url.split('#',1)[0])notifyNavigation('popstate',{state:null});
   notifyHashChange(oldURL,location.url);
  },0);
 storeNavigation(location,'null',replace);
}
const webLocation={
 get href(){return activeHistoryEntry().location.url;},
 set href(value){navigateLocation(value);},
 get pathname(){return pathnameFor(this.href);},
 set pathname(value){
  const path=String(value).replace(/[?#]/g,part=>encodeURIComponent(part));
  navigateLocation((path.startsWith('/')?path:'/'+path)+this.search+this.hash);
 },
 get search(){return queryFor(this.href);},
 set search(value){
  const query=String(value).replace(/^\?/,'').replace(/#/g,'%23');
  navigateLocation(this.href.split(/[?#]/,1)[0]+(query?'?'+query:'')+this.hash);
 },
 get hash(){const fragment=fragmentFor(this.href);return fragment?'#'+fragment:'';},
 set hash(value){
  const fragment=String(value).replace(/^#/,'');
  navigateLocation(this.href.split('#',1)[0]+(fragment?'#'+fragment:''));
 },
 assign(value){navigateLocation(value);},
 replace(value){navigateLocation(value,true);},
 toString(){return this.href;}
};
Object.defineProperty(globalThis,'location',{get:()=>webLocation,set:value=>webLocation.assign(value)});
globalThis.history={
 get state(){return stateValue(activeHistoryEntry());},
 get length(){return historyEntries.length;},
 pushState(state,unused,url){
  const location=url==null||url===''?activeHistoryEntry().location:resolveNavigationURL(url);
  storeNavigation(location,historyState(state),false);
 },
 replaceState(state,unused,url){
  const location=url==null||url===''?activeHistoryEntry().location:resolveNavigationURL(url);
  storeNavigation(location,historyState(state),true);
 },
 go:traverseHistory,
 back(){traverseHistory(-1);},
 forward(){traverseHistory(1);}
};
class LocalLinkElement extends Element{
 #resolve(href){
  const entry=webResourceEntry??imageEntry;
  const base=this.tagName==='BASE'?wallpaperEntryURL(entry):wallpaperDocumentBase(entry);
  try{return resolveWallpaperReference(href,base,true).url;}catch(_){return null;}
 }
 get href(){
  const href=this.getAttribute('href');
  return href===null?'':this.#resolve(href)??href;
 }
 set href(href){this.setAttribute('href',href);}
 get pathname(){
  const href=this.getAttribute('href'),url=href===null?null:this.#resolve(href);
  return url?pathnameFor(url):'';
 }
}
const svgDataPrefix=/^data:image\/svg\+xml(?:;charset=utf-8)?(?:;base64)?,/i;
globalThis.__ls_configureImages=(entry='index.html',resources=[],version=9)=>{
 if(!canonicalName(entry))throw Error('Invalid HTML entry path');
 if(!Array.isArray(resources)||resources.length>1024)throw Error('Invalid image resource count');
 const map=Object.create(null),names=new Set(),data=new Map();
 let inlineBytes=0;
 for(let r of resources){
  if(!r||!canonicalName(r.name)||typeof r.asset!=='string'||!r.asset||!Number.isInteger(r.width)||!Number.isInteger(r.height)||r.width<1||r.height<1||r.width>16384||r.height>16384)throw Error('Invalid image resource');
  let key=r.name.toLowerCase();if(names.has(key))throw Error('Duplicate image resource');
  names.add(key);
  let h=__ls_asset(r.asset);if(!h)throw Error('Image resource asset missing: '+r.name);
  let size=__ls_size(h);if(!size||size[0]<1||size[1]<1)throw Error('Invalid image backing');
  const image={h,width:r.width,height:r.height,svg:key.endsWith('.svg')};
  if(r.dataUrl===undefined)map[key]=image;
  else{
   const url=r.dataUrl;
   if(version<45||!image.svg||typeof url!=='string'||url.length>8192||!svgDataPrefix.test(url)||
      data.has(url)||data.size>=16)throw Error('Invalid inline CSS SVG resource');
   const bytes=webTextBytes(url);
   inlineBytes+=bytes;
   if(bytes>8192||inlineBytes>65536)throw Error('Inline CSS SVG resource budget exceeded');
   data.set(url,image);
  }
 }
 imageEntry=entry;imageResources=resources.length?map:null;inlineCssImages=data.size?data:null;resetWebLocation(entry);
};
function webTextBytes(text){
 if(!/[^\x00-\x7f]/.test(text))return text.length;
 let length=0;
 for(let i=0;i<text.length;i++){
  const code=text.charCodeAt(i);
  if(code<0x80)length++;
  else if(code<0x800)length+=2;
  else if(code>=0xd800&&code<=0xdbff){length+=4;i++;}
  else length+=3;
 }
 return length;
}
function webTextBuffer(text,length){
 const bytes=new Uint8Array(length);
 writeWebUTF8(text,bytes,length);
 return bytes.buffer;
}
function writeWebUTF8(text,bytes,length){
 let read=0,at=0;
 while(read<text.length){
  const code=text.codePointAt(read);
  const size=code<0x80?1:code<0x800?2:code<=0xffff?3:4;
  if(size>length-at)break;
  read+=size===4?2:1;
  if(size===1)bytes[at++]=code;
  else if(size===2){bytes[at++]=0xc0|(code>>6);bytes[at++]=0x80|(code&63);}
  else{
   if(size===4){bytes[at++]=0xf0|(code>>18);bytes[at++]=0x80|((code>>12)&63);}
   else bytes[at++]=0xe0|(code>>12);
   bytes[at++]=0x80|((code>>6)&63);bytes[at++]=0x80|(code&63);
  }
 }
 return {read,written:at};
}
function decodeWebText(text){return text.charCodeAt(0)===0xfeff?text.slice(1):text;}
globalThis.__ls_configureWebResources=(entry='index.html',resources=[],binary=false,textures=false)=>{
 if(!canonicalName(entry)||!entry.isWellFormed())throw Error('Invalid Web resource entry path');
 if(!Array.isArray(resources)||resources.length>64)throw Error('Invalid Web resource count');
 const map=new Map();let total=0;
 for(const record of resources){
  if(!record||!canonicalName(record.name)||!record.name.isWellFormed()||
     typeof record.type!=='string'||record.type.length>128||!/^[a-z0-9!#$&^_.+-]+\/[a-z0-9!#$&^_.+-]+$/i.test(record.type))
   throw Error('Invalid Web resource');
  const key=record.name.toLowerCase(),type=record.type.toLowerCase();
  if(map.has(key))throw Error('Duplicate Web resource');
  let resource;
  if(record.base64!==undefined){
   const text=record.base64;
   const image=binary&&/^image\/(?:png|jpeg)$/.test(type);
   const texture=textures&&type==='application/octet-stream'&&/\.(?:dds|ktx2?|basis)$/.test(key);
   if((!image&&!texture)||record.text!==undefined||typeof text!=='string'||text.length>349528||text.length%4||
      (text.length?!/^[A-Za-z0-9+/]+={0,2}$/.test(text):!texture))
    throw Error('Invalid Web binary resource');
   const bytes=text.length/4*3-(text.endsWith('==')?2:text.endsWith('=')?1:0);
   resource={type,base64:text,bytes};
  }else{
   if(typeof record.text!=='string'||record.text.length>256*1024||!record.text.isWellFormed())
    throw Error('Invalid Web resource');
   resource={type,text:record.text,bytes:webTextBytes(record.text)};
  }
  if(resource.bytes>256*1024||(total+=resource.bytes)>1024*1024)throw Error('Web resource byte limit');
  map.set(key,resource);
 }
 webResourceEntry=entry;webResources=map;resetWebLocation(entry);
};
function webRequestMethod(method){
 const normalized=typeof method==='string'&&method.length<=4?method.toUpperCase():'';
 if(normalized!=='GET'&&normalized!=='HEAD')throw new TypeError('Only GET and HEAD wallpaper requests are supported');
 return normalized;
}
function resolveWebRequest(url){
 if(url instanceof URL)url=url.href;
 if(isObjectURL(url))return {url:objectURLKey(url),objectURL:true};
 try{return resolveDocumentResource(url,webResourceEntry??imageEntry);}
 catch(_){throw new TypeError('Only bundled wallpaper resource URLs are supported');}
}
function prepareWebRequest(resolved,method){
 if(!resolved.objectURL)return resolved;
 if(method!=='GET')throw new TypeError('Only GET is supported for wallpaper Blob URLs');
 const blob=lookupObjectURL(resolved.url);
 if(!blob)throw new TypeError('Wallpaper Blob URL is unavailable');
 return {url:resolved.url,objectURL:true,blob};
}
function readWebResource(resolved,method){
 if(resolved.objectURL){
  const {buffer,type}=resolved.blob,bytes=buffer.byteLength;
  const headers=new Map([['content-length',String(bytes)],['content-type',type]]);
  return {url:resolved.url,status:200,statusText:'OK',headers,includeBody:true,buffer:buffer.slice(0),text:'',bytes};
 }
 const resource=webResources.get(resolved.name.toLowerCase()),headers=new Map();
 if(resource){
  headers.set('content-length',String(resource.bytes));
  headers.set('content-type',resource.type);
 }
 const includeBody=!!resource&&method==='GET';
 let buffer;
 if(includeBody&&resource.base64!==undefined){
  const decoded=atob(resource.base64),view=new Uint8Array(decoded.length);
  for(let i=0;i<decoded.length;i++)view[i]=decoded.charCodeAt(i);
  buffer=view.buffer;
 }
 return {url:resolved.url.split('#',1)[0],status:resource?200:404,statusText:resource?'OK':'Not Found',headers,
  includeBody,buffer,text:includeBody?resource.text??'':'',bytes:includeBody?resource.bytes:0};
}
function decodeWebUTF8(bytes,state={},stream=false,fatal=false){
 const chunks=[],points=[];
 let {remaining=0,value=0,low=0x80,high=0xbf}=state;
 for(let at=0;at<bytes.length||(!stream&&remaining);){
  const byte=bytes[at];
  let code;
  if(remaining){
   if(byte===undefined||byte<low||byte>high){
    // Retry an invalid continuation byte as the start of another sequence.
    remaining=0;
   }else{
    at++;
    value=(value<<6)|(byte&63);
    low=0x80;high=0xbf;
    if(--remaining)continue;
    code=value;
   }
  }else{
   at++;
   if(byte<0x80)code=byte;
   else{
    remaining=byte>=0xc2&&byte<=0xdf?1:byte>=0xe0&&byte<=0xef?2:byte>=0xf0&&byte<=0xf4?3:0;
    if(remaining){
     value=byte&(0x7f>>(remaining+1));
     low=byte===0xe0?0xa0:byte===0xf0?0x90:0x80;
     high=byte===0xed?0x9f:byte===0xf4?0x8f:0xbf;
     continue;
    }
   }
  }
  if(code===undefined){
   if(fatal)throw new TypeError('Invalid UTF-8 input');
   code=0xfffd;
  }
  points.push(code);
  if(points.length===4096){chunks.push(String.fromCodePoint(...points));points.length=0;}
 }
 if(points.length)chunks.push(String.fromCodePoint(...points));
 if(stream)Object.assign(state,{remaining,value,low,high});
 return chunks.join('');
}
function webUSVString(value){return `${value}`.toWellFormed();}
function formHex(byte){
 if(byte>=48&&byte<=57)return byte-48;
 const lower=byte|32;
 return lower>=97&&lower<=102?lower-87:-1;
}
function decodeFormComponent(text){
 text=text.replace(/\+/g,' ');
 if(!text.includes('%'))return text;
 const bytes=new Uint8Array(webTextBuffer(text,webTextBytes(text)));
 let length=0;
 for(let at=0;at<bytes.length;at++){
  const byte=bytes[at];
  if(byte===37&&at+2<bytes.length){
   const high=formHex(bytes[at+1]),low=formHex(bytes[at+2]);
   if(high>=0&&low>=0){bytes[length++]=16*high+low;at+=2;continue;}
  }
  bytes[length++]=byte;
 }
 return decodeWebUTF8(bytes.subarray(0,length));
}
function encodeFormComponent(text){
 return encodeURIComponent(text).replace(/%20/g,'+')
  .replace(/[!'()~]/g,char=>'%'+char.charCodeAt(0).toString(16).toUpperCase());
}
function parseFormQuery(query){
 const pairs=[];
 for(const part of query.split('&')){
  if(!part)continue;
  const equals=part.indexOf('=');
  pairs.push([decodeFormComponent(equals<0?part:part.slice(0,equals)),
   equals<0?'':decodeFormComponent(part.slice(equals+1))]);
 }
 return pairs;
}
let createLinkedSearchParams,replaceLinkedSearchParams;
class URLSearchParams{
 #pairs=[];
 #onUpdate;
 static{
  createLinkedSearchParams=(query,onUpdate)=>{
   const params=new URLSearchParams();
   params.#pairs=parseFormQuery(query);
   params.#onUpdate=onUpdate;
   return params;
  };
  replaceLinkedSearchParams=(params,query)=>{params.#pairs=parseFormQuery(query);};
 }
 constructor(init=''){
  if(init!==null&&(typeof init==='object'||typeof init==='function')){
   const iterator=init[Symbol.iterator];
   if(iterator!=null){
    if(typeof iterator!=='function')throw new TypeError('Query parameters must be iterable');
    for(const entry of {[Symbol.iterator]:()=>iterator.call(init)}){
     if(entry===null||(typeof entry!=='object'&&typeof entry!=='function'))
      throw new TypeError('Expected a query parameter pair');
     const pair=[];
     for(const value of entry){
      if(pair.length===2)throw new TypeError('Expected a query parameter pair');
      pair.push(webUSVString(value));
     }
     if(pair.length!==2)throw new TypeError('Expected a query parameter pair');
     this.#pairs.push(pair);
    }
   }else{
    for(const name of Reflect.ownKeys(init))if(Object.prototype.propertyIsEnumerable.call(init,name))
     this.#pairs.push([webUSVString(name),webUSVString(init[name])]);
   }
   return;
  }
  let query=webUSVString(init);
  if(query.startsWith('?'))query=query.slice(1);
  this.#pairs=parseFormQuery(query);
 }
 get size(){return this.#pairs.length;}
 #update(){if(this.#onUpdate)this.#onUpdate(this.#serialize());}
 append(name,value){
  if(arguments.length<2)throw new TypeError('Query parameter name and value are required');
  const pair=[webUSVString(name),webUSVString(value)];
  this.#pairs.push(pair);
  this.#update();
 }
 delete(name,value){
  if(!arguments.length)throw new TypeError('Query parameter name is required');
  name=webUSVString(name);
  if(value!==undefined)value=webUSVString(value);
  this.#pairs=this.#pairs.filter(pair=>pair[0]!==name||(value!==undefined&&pair[1]!==value));
  this.#update();
 }
 get(name){
  if(!arguments.length)throw new TypeError('Query parameter name is required');
  name=webUSVString(name);
  return this.#pairs.find(pair=>pair[0]===name)?.[1]??null;
 }
 getAll(name){
  if(!arguments.length)throw new TypeError('Query parameter name is required');
  name=webUSVString(name);
  return this.#pairs.filter(pair=>pair[0]===name).map(pair=>pair[1]);
 }
 has(name,value){
  if(!arguments.length)throw new TypeError('Query parameter name is required');
  name=webUSVString(name);
  if(value!==undefined)value=webUSVString(value);
  return this.#pairs.some(pair=>pair[0]===name&&(value===undefined||pair[1]===value));
 }
 set(name,value){
  if(arguments.length<2)throw new TypeError('Query parameter name and value are required');
  name=webUSVString(name);
  value=webUSVString(value);
  const first=this.#pairs.findIndex(pair=>pair[0]===name);
  if(first<0)this.#pairs.push([name,value]);
  else{
   this.#pairs[first][1]=value;
   this.#pairs=this.#pairs.filter((pair,index)=>index<=first||pair[0]!==name);
  }
  this.#update();
 }
 sort(){
  this.#pairs.sort(([left],[right])=>left<right?-1:left>right?1:0);
  this.#update();
 }
 #iterate(index){
  let at=0;
  return {
   [Symbol.iterator](){return this;},
   next:()=>{
    if(at>=this.#pairs.length)return {value:undefined,done:true};
    const pair=this.#pairs[at++];
    return {value:index===2?[...pair]:pair[index],done:false};
   }
  };
 }
 entries(){return this.#iterate(2);}
 keys(){return this.#iterate(0);}
 values(){return this.#iterate(1);}
 [Symbol.iterator](){return this.entries();}
 forEach(callback,thisArg){
  if(typeof callback!=='function')throw new TypeError('Query parameter callback must be callable');
  for(let at=0;at<this.#pairs.length;at++){
   const [name,value]=this.#pairs[at];
   callback.call(thisArg,value,name,this);
  }
 }
 #serialize(){return this.#pairs.map(([name,value])=>encodeFormComponent(name)+'='+encodeFormComponent(value)).join('&');}
 toString(){return this.#serialize();}
}
globalThis.URLSearchParams=URLSearchParams;
function responseHeaders(init){
 const headers=new Map();
 if(init===undefined)return headers;
 if(init===null||(typeof init!=='object'&&typeof init!=='function'))throw new TypeError('Invalid wallpaper response headers');
 const append=(rawName,rawValue)=>{
  const token=`${rawName}`;
  const value=`${rawValue}`.replace(/^[\t\r\n ]+|[\t\r\n ]+$/g,'');
  if(!/^[!#$%&'*+\-.^_`|~0-9A-Za-z]+$/.test(token)||/[\r\n\0\u0100-\uffff]/.test(value))
   throw new TypeError('Invalid wallpaper response header');
  const name=token.toLowerCase();
  if(name==='set-cookie'||name==='set-cookie2')return;
  headers.set(name,headers.has(name)?headers.get(name)+', '+value:value);
 };
 if(typeof init[Symbol.iterator]==='function'){
  for(const entry of init){
   if(entry===null||typeof entry!=='object'||typeof entry[Symbol.iterator]!=='function')
    throw new TypeError('Expected a wallpaper response header pair');
   const pair=Array.from(entry);
   if(pair.length!==2)throw new TypeError('Expected a wallpaper response header pair');
   append(pair[0],pair[1]);
  }
 }else for(const name of Object.keys(init))append(name,init[name]);
 return headers;
}
const bufferLength=Object.getOwnPropertyDescriptor(ArrayBuffer.prototype,'byteLength').get;
const bufferResizable=Object.getOwnPropertyDescriptor(ArrayBuffer.prototype,'resizable')?.get;
const bufferDetached=Object.getOwnPropertyDescriptor(ArrayBuffer.prototype,'detached')?.get;
function viewGetters(prototype){
 return ['buffer','byteOffset','byteLength'].map(name=>Object.getOwnPropertyDescriptor(prototype,name).get);
}
const typedViewGetters=viewGetters(Object.getPrototypeOf(Uint8Array.prototype));
const dataViewGetters=viewGetters(DataView.prototype);
const sharedBufferPrototype=globalThis.SharedArrayBuffer?.prototype;
const sharedBufferLength=sharedBufferPrototype&&Object.getOwnPropertyDescriptor(sharedBufferPrototype,'byteLength').get;
const sharedBufferGrowable=sharedBufferPrototype&&Object.getOwnPropertyDescriptor(sharedBufferPrototype,'growable')?.get;
const maxWebEncodingBytes=8*1024*1024;
function webEncodingView(input){
 let buffer=input,getters,bufferBytes,resizeGetter=bufferResizable,detachedGetter=bufferDetached;
 if(ArrayBuffer.isView(input)){
  getters=typedViewGetters;
  try{buffer=getters[0].call(input);}
  catch(_){getters=dataViewGetters;buffer=getters[0].call(input);}
 }
 try{bufferBytes=bufferLength.call(buffer);}
 catch(_){
  if(!sharedBufferLength)throw new TypeError('Expected an ArrayBuffer or an ArrayBufferView');
  bufferBytes=sharedBufferLength.call(buffer);
  resizeGetter=sharedBufferGrowable;
  detachedGetter=undefined;
 }
 if(resizeGetter?.call(buffer))throw new TypeError('Expected a fixed-length buffer');
 if(detachedGetter?.call(buffer))return new Uint8Array(0);
 const offset=getters?getters[1].call(input):0;
 const length=getters?getters[2].call(input):bufferBytes;
 return new Uint8Array(buffer,offset,length);
}
function webEncodingOptions(options){
 if(options!=null&&typeof options!=='object'&&typeof options!=='function')
  throw new TypeError('Invalid text encoding options');
 return options;
}
function webEncodingSource(value){
 const text=`${value}`;
 if(text.length>maxWebEncodingBytes)throw new RangeError('Web text encoding byte limit');
 return text.toWellFormed();
}
function webEncodingLength(text){
 const length=webTextBytes(text);
 if(length>maxWebEncodingBytes)throw new RangeError('Web text encoding byte limit');
 return length;
}
class TextEncoder{
 #brand;
 static #check(value){
  if(!(#brand in value))throw new TypeError('Invalid TextEncoder receiver');
 }
 get encoding(){TextEncoder.#check(this);return 'utf-8';}
 get [Symbol.toStringTag](){return 'TextEncoder';}
 encode(input=''){
  TextEncoder.#check(this);
  const text=webEncodingSource(input);
  return new Uint8Array(webTextBuffer(text,webEncodingLength(text)));
 }
 encodeInto(source,destination){
  TextEncoder.#check(this);
  if(arguments.length<2)throw new TypeError('TextEncoder.encodeInto requires a source and a destination');
  const text=webEncodingSource(source);
  if(typedArrayName.call(destination)!=='Uint8Array')
   throw new TypeError('TextEncoder.encodeInto requires a Uint8Array destination');
  const view=webEncodingView(destination);
  // A UTF-16 code unit encodes to at most three bytes, so small inputs need no preflight.
  if(text.length>maxWebEncodingBytes/3)webEncodingLength(text);
  return writeWebUTF8(text,view,view.length);
 }
}
class TextDecoder{
 #fatal;
 #ignoreBOM;
 #seenBOM=false;
 #state={};
 constructor(label='utf-8',options=undefined){
  const name=`${label}`.replace(/^[\t\n\f\r ]+|[\t\n\f\r ]+$/g,'').toLowerCase();
  const settings=webEncodingOptions(options);
  const fatal=!!settings?.fatal,ignoreBOM=!!settings?.ignoreBOM;
  if(!/^(?:unicode-1-1-utf-8|unicode11utf8|unicode20utf8|utf-?8|x-unicode20utf8)$/.test(name))
   throw new RangeError('Unsupported text encoding');
  this.#fatal=fatal;
  this.#ignoreBOM=ignoreBOM;
 }
 get encoding(){
  if(!(#fatal in this))throw new TypeError('Invalid TextDecoder receiver');
  return 'utf-8';
 }
 get fatal(){return this.#fatal;}
 get ignoreBOM(){return this.#ignoreBOM;}
 get [Symbol.toStringTag](){return 'TextDecoder';}
 decode(input=undefined,options=undefined){
  const fatal=this.#fatal;
  const view=input===undefined?new Uint8Array(0):webEncodingView(input);
  const stream=!!webEncodingOptions(options)?.stream;
  if(view.length>maxWebEncodingBytes)throw new RangeError('Web text decoding byte limit');
  let text;
  try{
   text=decodeWebUTF8(view,this.#state,stream,fatal);
  }catch(error){
   this.#reset();
   throw error;
  }
  if(text.length&&!this.#ignoreBOM&&!this.#seenBOM){
   text=decodeWebText(text);
   this.#seenBOM=true;
  }
  if(!stream)this.#reset();
  return text;
 }
 #reset(){this.#state={};this.#seenBOM=false;}
}
Object.assign(globalThis,{TextEncoder,TextDecoder});
function copyResponseBuffer(body,maxBytes=Infinity){
 if(typeof body!=='object')return null;
 let buffer=body,offset=0,length;
 if(ArrayBuffer.isView(body)){
  let getters=typedViewGetters;
  try{buffer=getters[0].call(body);}
  catch(_){getters=dataViewGetters;buffer=getters[0].call(body);}
  bufferLength.call(buffer);
  offset=getters[1].call(body);
  length=getters[2].call(body);
 }else{
  try{length=bufferLength.call(buffer);}catch(_){return null;}
 }
 if(bufferResizable?.call(buffer))throw new TypeError('Resizable wallpaper response buffer');
 if(length>maxBytes)throw new RangeError('Wallpaper Blob byte limit');
 return new Uint8Array(new Uint8Array(buffer,offset,length)).buffer;
}
const blobToken={},blobState=new WeakMap(),maxBlobBytes=8*1024*1024;
function blobType(value){
 const type=value===undefined?'':String(value);
 return /[^\x20-\x7e]/.test(type)?'':type.toLowerCase();
}
class Blob{
 constructor(parts=[],options){
  if(parts===blobToken){blobState.set(this,options);return;}
  if(parts==null||typeof parts!=='object'||typeof parts[Symbol.iterator]!=='function')
   throw new TypeError('Blob parts must be iterable');
  const entries=[];let size=0;
  const endings=options?.endings===undefined?'transparent':String(options.endings);
  if(endings!=='transparent'&&endings!=='native')throw new TypeError('Invalid Blob endings');
  for(const part of parts){
   if(entries.length>=4096)throw new RangeError('Wallpaper Blob part limit');
   let buffer=blobState.get(part)?.buffer??copyResponseBuffer(part,maxBlobBytes-size);
   if(!buffer){
    let text=webUSVString(part);
    if(endings==='native')text=text.replace(/\r\n?/g,'\n');
    const bytes=webTextBytes(text);
    if(bytes>maxBlobBytes-size)throw new RangeError('Wallpaper Blob byte limit');
    buffer=webTextBuffer(text,bytes);
   }
   size+=buffer.byteLength;
   if(size>maxBlobBytes)throw new RangeError('Wallpaper Blob byte limit');
   entries.push(buffer);
  }
  const bytes=new Uint8Array(size);
  for(let offset=0,index=0;index<entries.length;index++){
   const part=new Uint8Array(entries[index]);bytes.set(part,offset);offset+=part.length;
  }
  blobState.set(this,{buffer:bytes.buffer,type:blobType(options?.type)});
 }
 get size(){return blobState.get(this).buffer.byteLength;}
 get type(){return blobState.get(this).type;}
 slice(start=0,end=this.size,type=''){
  const {buffer}=blobState.get(this);
  return new Blob(blobToken,{buffer:buffer.slice(start,end),type:blobType(type)});
 }
 async arrayBuffer(){return blobState.get(this).buffer.slice(0);}
 async bytes(){return new Uint8Array(blobState.get(this).buffer.slice(0));}
 async text(){return decodeWebText(decodeWebUTF8(new Uint8Array(blobState.get(this).buffer)));}
}
globalThis.Blob=Blob;
const objectURLs=new Map(),maxObjectURLs=64,maxObjectURLBytes=16*1024*1024;
const objectURLPrefix='blob:null/'+Array.from({length:4},()=>
 Math.floor(Math.random()*0x100000000).toString(16).padStart(8,'0')).join('')+'-';
let objectURLSequence=0n,objectURLBytes=0;
function isObjectURL(value){return typeof value==='string'&&/^ *blob:/i.test(value);}
function objectURLKey(value){
 if(value.length>65536||/[\x00-\x1f\x7f]/.test(value))return '';
 return value.replace(/^ +| +$/g,'').replace(/^blob:/i,'blob:').split('#',1)[0];
}
function lookupObjectURL(value){return objectURLs.get(objectURLKey(value));}
URL.createObjectURL=function createObjectURL(blob){
 const state=blobState.get(blob);
 if(!state)throw new TypeError('A Blob is required to create a wallpaper object URL');
 const bytes=state.buffer.byteLength;
 if(objectURLs.size>=maxObjectURLs||bytes>maxObjectURLBytes-objectURLBytes)
  throw new RangeError('Wallpaper Blob URL registry limit');
 const url=objectURLPrefix+(++objectURLSequence).toString(16);
 objectURLs.set(url,state);
 objectURLBytes+=bytes;
 return url;
};
URL.revokeObjectURL=function revokeObjectURL(value){
 if(!arguments.length)throw new TypeError('A URL is required');
 const key=objectURLKey(webUSVString(value)),state=objectURLs.get(key);
 if(!state)return;
 objectURLs.delete(key);
 objectURLBytes-=state.buffer.byteLength;
};
function constructedResponse(body,init){
 if(init!=null&&typeof init!=='object'&&typeof init!=='function')throw new TypeError('Invalid wallpaper response options');
 const rawStatus=init?.status,rawStatusText=init?.statusText;
 const status=rawStatus===undefined?200:(+rawStatus&0xffff);
 const statusText=rawStatusText===undefined?'':`${rawStatusText}`;
 if(status<200||status>599)throw new RangeError('Wallpaper response status must be in 200–599');
 if(/[^\t\x20-\x7e\x80-\xff]/.test(statusText))throw new TypeError('Invalid wallpaper response status text');
 const headers=responseHeaders(init?.headers),includeBody=body!==null;
 if(includeBody&&(status===204||status===205||status===304))throw new TypeError('Wallpaper response status does not allow a body');
 const result={url:'',status,statusText,headers,includeBody,text:'',bytes:0};
 if(!includeBody)return result;
 const blob=blobState.get(body);
 const buffer=blob?blob.buffer.slice(0):copyResponseBuffer(body);
 if(buffer){
  result.buffer=buffer;
  if(blob?.type&&!headers.has('content-type'))headers.set('content-type',blob.type);
  return result;
 }
 result.text=webUSVString(body);
 result.bytes=webTextBytes(result.text);
 if(!headers.has('content-type'))headers.set('content-type',body instanceof URLSearchParams?
  'application/x-www-form-urlencoded;charset=UTF-8':'text/plain;charset=UTF-8');
 return result;
}
const bundledResponse=Symbol();
class Response{
 #result;#headers;#used=false;
 constructor(body=null,init){
  const result=body===bundledResponse?init:constructedResponse(body,init);
  this.#result=result;
  this.#headers=Object.freeze({
   get:name=>result.headers.get(String(name).toLowerCase())??null,
   has:name=>result.headers.has(String(name).toLowerCase())
  });
 }
 get headers(){return this.#headers;}
 get url(){return this.#result.url;}
 get type(){return this.#result.url?'basic':'default';}
 get redirected(){return false;}
 get ok(){return this.status>=200&&this.status<300;}
 get status(){return this.#result.status;}
 get statusText(){return this.#result.statusText;}
 get bodyUsed(){return this.#used;}
 #consume(){
  if(this.#used)throw new TypeError('Wallpaper response body already used');
  this.#used=this.#result.includeBody;return this.#result;
 }
 #readText(){
  const {text,buffer}=this.#consume();
  return decodeWebText(buffer?decodeWebUTF8(new Uint8Array(buffer)):text);
 }
 async text(){return this.#readText();}
 async json(){return JSON.parse(this.#readText());}
 async arrayBuffer(){const {text,bytes,buffer}=this.#consume();return buffer??webTextBuffer(text,bytes);}
 async blob(){
  const {text,bytes,buffer,headers}=this.#consume();
  const data=buffer??webTextBuffer(text,bytes);
  if(data.byteLength>maxBlobBytes)throw new RangeError('Wallpaper Blob byte limit');
  return new Blob(blobToken,{buffer:data,type:blobType(headers.get('content-type'))});
 }
}
globalThis.Response=Response;
globalThis.fetch=async(url,options)=>{
 const requested=options?.method,method=webRequestMethod(requested===undefined?'GET':requested);
 if(options?.body!=null)throw new TypeError('Wallpaper GET and HEAD requests have no body');
 const resolved=prepareWebRequest(resolveWebRequest(url),method);
 return new Promise((resolve,reject)=>queueWebTask(()=>{
  try{resolve(new Response(bundledResponse,readWebResource(resolved,method)));}catch(error){reject(error);}
 },0));
};
const xhrEvents=['readystatechange','loadstart','progress','load','loadend','error','abort'];
class LocalXMLHttpRequest{
 #state=0;#version=0;#method;#resolved;#requestError;#async=true;#sending=false;#timer;
 #result;#type='';#body;#listeners=new Map();
 get readyState(){return this.#state;}
 get status(){return this.#state>=2?this.#result?.status??0:0;}
 get statusText(){return this.#state>=2?this.#result?.statusText??'':'';}
 get responseURL(){return this.#state>=2?this.#result?.url??'':'';}
 get responseType(){return this.#type;}
 set responseType(type){
  if(this.#state>=3)throw Error('Cannot change wallpaper response type after loading');
  if(!['','text','json','arraybuffer','blob'].includes(type))throw new TypeError('Unsupported wallpaper response type');
  this.#type=type;
 }
 get responseText(){
  if(this.#type!==''&&this.#type!=='text')throw Error('Wallpaper response type is not text');
  if(this.#state<3)return '';
  const result=this.#result;
  return decodeWebText(result?.buffer?decodeWebUTF8(new Uint8Array(result.buffer)):result?.text??'');
 }
 get response(){
  if(this.#type===''||this.#type==='text')return this.responseText;
  if(this.#state!==4||!this.#result)return null;
  if(this.#body===undefined){
   const {buffer,text,bytes,headers}=this.#result;
   if(this.#type==='arraybuffer')this.#body=buffer??webTextBuffer(text,bytes);
   else if(this.#type==='blob')this.#body=new Blob(blobToken,{buffer:buffer??webTextBuffer(text,bytes),
    type:blobType(headers.get('content-type'))});
   else try{this.#body=JSON.parse(decodeWebText(buffer?decodeWebUTF8(new Uint8Array(buffer)):text));}catch(_){this.#body=null;}
  }
  return this.#body;
 }
 addEventListener(type,callback,options){
  if(!xhrEvents.includes(type)||typeof callback!=='function')return;
  const listeners=this.#listeners.get(type)??new Map();
  if(listeners.has(callback))return;
  if(listeners.size>=32)throw Error('Wallpaper request listener limit');
  listeners.set(callback,options?.once===true);
  this.#listeners.set(type,listeners);
 }
 removeEventListener(type,callback){this.#listeners.get(type)?.delete(callback);}
 #emit(type,version,error){
  const event={type,target:this,currentTarget:this,lengthComputable:!!this.#result,
   loaded:this.#result?.bytes??0,total:this.#result?.bytes??0};
  if(error)event.error=error;
  const listeners=this.#listeners.get(type),pending=listeners?[...listeners]:[];
  const handler=this['on'+type];
  if(typeof handler==='function')handler.call(this,event);
  for(const [callback,once] of pending){
   if(version!==this.#version)break;
   if(!listeners.has(callback))continue;
   if(once)listeners.delete(callback);
   callback.call(this,event);
  }
  return version===this.#version;
 }
 #setState(state,version){
  this.#state=state;
  return this.#emit('readystatechange',version);
 }
 #reset(){
  if(this.#timer!==undefined)cancelWebTask(this.#timer);
  this.#timer=undefined;this.#result=undefined;this.#body=undefined;this.#sending=false;
  return ++this.#version;
 }
 open(method,url,async=true,username=null,password=null){
  method=webRequestMethod(method);
  if(username!=null||password!=null)throw new TypeError('Wallpaper requests do not accept credentials');
  if(typeof url!=='string'&&!(url instanceof URL))throw new TypeError('Invalid wallpaper resource URL');
  const version=this.#reset();
  this.#method=method;this.#async=Boolean(async);this.#requestError=undefined;
  try{this.#resolved=resolveWebRequest(url);}catch(error){this.#requestError=error;}
  if(this.#state!==1)this.#setState(1,version);
 }
 setRequestHeader(name,value){
  if(this.#state!==1||this.#sending)throw Error('Wallpaper request is not open for headers');
  if(!/^[!#$%&'*+\-.^_\x60|~0-9A-Za-z]+$/.test(String(name))||/[\r\n\0]/.test(String(value)))
   throw new TypeError('Invalid wallpaper request header');
 }
 getResponseHeader(name){
  return this.#state>=2?this.#result?.headers.get(String(name).toLowerCase())??null:null;
 }
 getAllResponseHeaders(){
  if(this.#state<2||!this.#result)return '';
  return Array.from(this.#result.headers,([name,value])=>name+': '+value+'\r\n').join('');
 }
 send(body=null){
  if(this.#state!==1||this.#sending)throw Error('Wallpaper request is not open for sending');
  if(body!=null)throw new TypeError('Wallpaper GET and HEAD requests have no body');
  const version=this.#version;
  let resolved,error=this.#requestError;
  if(!error){
   try{resolved=prepareWebRequest(this.#resolved,this.#method);}catch(failure){error=failure;}
  }
  if(this.#async){
   this.#timer=queueWebTask(()=>this.#complete(version,resolved,error),0);
   this.#sending=true;
   this.#emit('loadstart',version);
  }else{
   this.#sending=true;
   this.#complete(version,resolved,error);
  }
 }
 #complete(version,resolved,error){
  if(version!==this.#version)return;
  this.#timer=undefined;
  if(!error){
   try{this.#result=readWebResource(resolved,this.#method);}catch(failure){error=failure;}
  }
  if(!error&&this.#async){
   if(!this.#setState(2,version))return;
   if(this.#result.bytes&&(!this.#setState(3,version)||!this.#emit('progress',version)))return;
  }
  this.#sending=false;
  if(!this.#setState(4,version))return;
  if(error&&!this.#async)throw error;
  if(this.#emit(error?'error':'load',version,error))this.#emit('loadend',version);
 }
 abort(){
  const pending=this.#sending,version=this.#reset();
  if(pending&&(!this.#setState(4,version)||!this.#emit('abort',version)||!this.#emit('loadend',version)))return;
  this.#state=0;
 }
}
for(const name of xhrEvents)Object.defineProperty(LocalXMLHttpRequest.prototype,'on'+name,
 {value:null,writable:true,configurable:true,enumerable:true});
for(const [state,name] of ['UNSENT','OPENED','HEADERS_RECEIVED','LOADING','DONE'].entries())
 for(const target of [LocalXMLHttpRequest,LocalXMLHttpRequest.prototype])Object.defineProperty(target,name,{value:state,enumerable:true});
globalThis.XMLHttpRequest=LocalXMLHttpRequest;
function fire(target,name,error){
 const event=new WebEvent(name);
 if(error)event.error=error;
 dispatchWebEvent(target,event,true,target,true);
}
function changeDocumentReadiness(state){
 documentRoot.readyState=state;
 fire(documentRoot,'readystatechange');
}
function maybeLoaded(){
 if(!ready||loaded||imageQueue.length||imageTimer)return;
 loaded=true;
 changeDocumentReadiness('complete');
 dispatchWebEvent(globalThis,new WebEvent('load'),true,documentRoot,true);
}
function scheduleImages(){if(imageTimer)return;imageTimer=true;setTimeout(()=>{let queue=imageQueue;imageQueue=[];try{for(let job of queue)job();}finally{imageTimer=false;if(imageQueue.length)scheduleImages();else maybeLoaded();}},0);}
const nativeDecodeBitmap=globalThis.__ls_decode_bitmap;
const decodeImageBase64=globalThis.atob;
const rasterDataURL=/^data:image\/(?:png|jpeg)(?=[;,\s])/i;
function decodeBitmapBytes(buffer){
 const handle=nativeDecodeBitmap(buffer);
 return handle?[handle,...__ls_size(handle)]:null;
}
function blobBitmapSource(record){return record?decodeBitmapBytes(record.buffer):null;}
function rasterDataSource(url){
 if(url.length>2*1024*1024)throw RangeError('Raster data URL exceeds image limit');
 const input=url.replace(/[\t\r\n]/g,'').split('#',1)[0];
 const comma=input.indexOf(',');
 if(comma<0)throw Error('Raster data URL is missing its body');
 const header=input.slice(5,comma).trim();
 if(!/^image\/(?:png|jpeg)(?:\s*;|$)/i.test(header))throw Error('Unsupported raster data URL type');
 const base64=/; *base64$/i.test(header);
 let body=input.slice(comma+1);
 if(!base64)body=body.replace(/[^\x00-\x7f]+/g,encodeURI);
 body=body.replace(/%([0-9a-f]{2})/gi,(_,hex)=>fromByteCodes(parseInt(hex,16)));
 if(base64)body=decodeImageBase64(body);
 const bytes=new Uint8Array(body.length);
 for(let i=0;i<body.length;i++)bytes[i]=body.charCodeAt(i);
 return decodeBitmapBytes(bytes.buffer);
}
class LocalImage extends Element{
 #pendingBlob;
 constructor(width,height){super();this.tagName='IMG';this.__h=null;this.__naturalWidth=0;this.__naturalHeight=0;this.__width=width===undefined?null:this.__dimension(width);this.__height=height===undefined?null:this.__dimension(height);this.__src='';this.__currentSrc='';this.__version=0;this.__error='';this.__complete=true;this.__decoders=[];}
 __dimension(n){n=Number(n);return Number.isFinite(n)?Math.max(0,Math.min(4294967295,Math.floor(n))):0;}
 get width(){return this.__width===null?this.naturalWidth:this.__width;}set width(n){this.__width=this.__dimension(n);}
 get height(){return this.__height===null?this.naturalHeight:this.__height;}set height(n){this.__height=this.__dimension(n);}
 get naturalWidth(){return this.__naturalWidth;}get naturalHeight(){return this.__naturalHeight;}
 get complete(){return this.__complete;}get src(){return this.__src;}get currentSrc(){return this.__currentSrc;}
 __activateTemplateSource(){if(!this.__version&&this.hasAttribute('src'))this.#selectSource(this.getAttribute('src'));}
 set src(value){this.setAttribute('src',value);}
 setAttribute(name,value){
  super.setAttribute(name,value);
  if(String(name).toLowerCase()==='src')this.#selectSource(this.getAttribute('src'));
 }
 removeAttribute(name){
  const source=String(name).toLowerCase()==='src'&&this.hasAttribute(name);
  super.removeAttribute(name);
  if(source)this.#selectSource(null);
 }
 #selectSource(value){
  const version=++this.__version;for(let d of this.__decoders)d.reject(Error('Image source changed'));this.__decoders=[];
  this.#pendingBlob=undefined;
  this.__h=null;this.__naturalWidth=this.__naturalHeight=0;this.__currentSrc='';this.__error='';this.__complete=false;
  if(value===null){this.__src='';this.__complete=true;return;}
  let resource=null,blob,dataURL,error='';this.__src=value;
  try{
   if(!value)throw Error('Empty image source');
   const trimmed=value.trim();
   if(isObjectURL(value)){
    this.__src=new URL(value).href;
    blob=lookupObjectURL(this.__src);
    if(!blob)throw Error('Image object URL is unavailable');
   }else if(rasterDataURL.test(trimmed)){
    this.__src=dataURL=trimmed;
   }
   else{
    const resolved=resolveDocumentResource(value,imageEntry);
    this.__src=resolved.url;
    resource=imageResources?.[resolved.name.toLowerCase()];
    if(!imageResources){
     const h=__ls_asset(resolved.name);
     if(h){const [width,height]=__ls_size(h);resource={h,width,height};}
    }
    if(!resource)throw Error('Image not imported: '+resolved.name);
   }
  }catch(e){error=String(e.message||e);}
  if(imageQueue.length>=1024)throw Error('Image load queue limit');
  this.#pendingBlob=blob;
  imageQueue.push(()=>{if(version!==this.__version)return;
   const pendingBlob=this.#pendingBlob;
   this.#pendingBlob=undefined;
   if(pendingBlob||dataURL){
    try{
     const raster=dataURL?rasterDataSource(dataURL):blobBitmapSource(pendingBlob);
     if(!raster)throw Error(dataURL?'Raster data URL could not be decoded':'Image object URL could not be decoded');
     const [h,width,height]=raster;
     resource={h,width,height};
    }catch(e){error=String(e.message||e);}
   }
   this.__complete=true;
   if(resource){this.__h=resource.h;this.__naturalWidth=resource.width;this.__naturalHeight=resource.height;this.__currentSrc=this.__src;}else this.__error=error;
   let decoders=this.__decoders;this.__decoders=[];for(let d of decoders)resource?d.resolve():d.reject(Error(error));
   fire(this,resource?'load':'error',resource?null:Error(error));
  });scheduleImages();
 }
 decode(){if(this.complete)return this.__h?Promise.resolve():Promise.reject(Error(this.__error||'Image has no source'));return new Promise((resolve,reject)=>this.__decoders.push({resolve,reject}));}
}
globalThis.Image=globalThis.HTMLImageElement=LocalImage;
function bitmapSource(source){
 if(source instanceof Blob)return blobBitmapSource(blobState.get(source));
 if(source instanceof ImageData){
  if(source.data.byteLength!==source.width*source.height*4)return null;
  const snapshot=new Canvas('',__ls_new(source.width,source.height));
  snapshot.getContext('2d').putImageData(source,0,0);
  return [snapshot.__h,source.width,source.height];
 }
 let handle;
 if(source instanceof ImageBitmap)handle=bitmapState.get(source)?.handle;
 else if(source instanceof LocalVideo)handle=source.__videoFrame();
 else if(source instanceof Canvas||source instanceof LocalImage)handle=source.__h;
 else throw new TypeError('Unsupported ImageBitmap source');
 if(!handle)return null;
 const [width,height]=__ls_size(handle);
 return width&&height?[handle,width,height]:null;
}
function bitmapOption(options,key,values){
 const value=options?.[key];
 if(value===undefined)return values[0];
 const text=String(value);
 if(!values.includes(text))throw new TypeError('Invalid ImageBitmap '+key);
 return text;
}
globalThis.createImageBitmap=async (source,...args)=>{
 if(args.length>1&&args.length<4)throw new TypeError('Invalid ImageBitmap crop');
 const options=args.length>=4?args[4]:args[0];
 const orientation=bitmapOption(options,'imageOrientation',['from-image','flipY','none']);
 const alpha=bitmapOption(options,'premultiplyAlpha',['default','none','premultiply']);
 const quality=bitmapOption(options,'resizeQuality',['low','pixelated','medium','high']);
 bitmapOption(options,'colorSpaceConversion',['default','none']);
 const raster=bitmapSource(source);
 if(!raster)throw new WebDOMException('ImageBitmap source is unavailable','InvalidStateError');
 const [handle,sourceWidth,sourceHeight]=raster;
 let [sx,sy,sw,sh]=args.length>=4?args.slice(0,4).map(value=>value|0):[0,0,sourceWidth,sourceHeight];
 if(!sw||!sh)throw new RangeError('Empty ImageBitmap crop');
 if(sw<0){sx+=sw;sw=-sw;}
 if(sh<0){sy+=sh;sh=-sh;}
 let width=options?.resizeWidth,height=options?.resizeHeight;
 if(width!==undefined)width=(+width)>>>0;
 if(height!==undefined)height=(+height)>>>0;
 if(width===0||height===0)throw new WebDOMException('Empty ImageBitmap resize','InvalidStateError');
 width??=height===undefined?sw:Math.ceil(sw*height/sh);
 height??=Math.ceil(sh*width/sw);
 imageDataSize(width,height);
 if(source instanceof Blob&&sx===0&&sy===0&&width===sw&&height===sh&&
    width===sourceWidth&&height===sourceHeight&&orientation!=='flipY')
  return new ImageBitmap(bitmapToken,{handle,width,height,premultiply:alpha==='premultiply'});
 const output=__ls_new(width,height);
 if(width===sw&&height===sh){
  const pixels=__ls_pixels(handle,sx,sy,width,height);
  if(orientation==='flipY'){
   const bytes=new Uint8Array(pixels),stride=width*4;
   const firstRow=new Uint8Array(stride);
   for(let row=0;row<Math.floor(height/2);row++){
    const top=row*stride,bottom=(height-1-row)*stride;
    firstRow.set(bytes.subarray(top,top+stride));
    bytes.copyWithin(top,bottom,bottom+stride);
    bytes.set(firstRow,bottom);
   }
  }
  __ls_put(output,pixels,width,height,0,0);
 }else{
  if(orientation==='flipY'){
   __ls_cmd(output,4,0,height);
   __ls_cmd(output,5,1,-1);
  }
  __ls_draw(output,handle,sx,sy,sw,sh,0,0,width,height,1,'copy',quality!=='pixelated');
 }
 return new ImageBitmap(bitmapToken,{handle:output,width,height,premultiply:alpha==='premultiply'});
};
globalThis.__ls_web_image_source=source=>{
 if(source instanceof ImageBitmap){
  const record=bitmapState.get(source);
  if(!record)return null;
  const {handle,width,height,premultiply}=record;
  return [width,height,new Uint8Array(__ls_pixels(handle,0,0,width,height)),false,premultiply];
 }
 if(source instanceof LocalVideo){
  const handle=source.__videoFrame();
  return handle?[...__ls_size(handle),handle,true]:null;
 }
 if(source instanceof ImageData){
  const {width,height,data}=source;
  return data instanceof Uint8ClampedArray&&data.byteLength===width*height*4?[width,height,data]:null;
 }
 if(!(source instanceof Canvas)&&!(source instanceof LocalImage))return undefined;
 const handle=source.__h;
 if(!handle||source instanceof LocalImage&&!source.complete)return null;
 const [width,height]=__ls_size(handle);
 // Match the native ImageData snapshot limit.
 if(!width||!height||width*height*4>16*1024*1024)return null;
 return [width,height,new Uint8Array(__ls_pixels(handle,0,0,width,height))];
};
globalThis.__ls_configureVideos=(entry='index.html',records=[])=>{
 if(!canonicalName(entry)||!entry.isWellFormed()||!Array.isArray(records)||records.length>64)
  throw new TypeError('Invalid wallpaper video resources');
 const resources=new Map();
 for(const record of records){
  if(!record||!canonicalName(record.name)||!record.name.isWellFormed()||
     !Number.isInteger(record.width)||!Number.isInteger(record.height)||
     record.width<1||record.height<1||record.width>2048||record.height>2048||
     !Number.isInteger(record.videoWidth)||!Number.isInteger(record.videoHeight)||
     record.videoWidth<1||record.videoHeight<1||record.videoWidth>16384||record.videoHeight>16384||
     !Number.isFinite(record.fps)||record.fps<=0||record.fps>120||
     !Number.isSafeInteger(record.frameCount)||record.frameCount<1||record.frameCount>0xffffffff)
   throw new TypeError('Invalid wallpaper video resource');
  const key=record.name.toLowerCase();
  if(resources.has(key))throw new TypeError('Duplicate wallpaper video resource');
  resources.set(key,record);
 }
 videoEntry=entry;videoResources=resources;
};
class LocalVideo extends Element{
 #source=null;#canvas=null;#frame=-1;
 #version=0;#loadTask;#playTask;#waiters=[];
 #time=0;#anchor=0;#rate=1;#playing=false;#paused=true;#ready=0;#error=null;#currentSrc='';
 constructor(){super('','VIDEO');}
 #url(attribute){
  const value=this.getAttribute(attribute);
  try{return value===null?'':resolveDocumentResource(value,videoEntry).url;}
  catch(_){return value??'';}
 }
 get src(){return this.#url('src');}
 set src(value){this.setAttribute('src',value);}
 get poster(){return this.#url('poster');}
 set poster(value){this.setAttribute('poster',value);}
 setAttribute(name,value){
  super.setAttribute(name,value);
  if(String(name).toLowerCase()==='src')this.load();
 }
 removeAttribute(name){
  const had=this.hasAttribute(name);
  super.removeAttribute(name);
  if(had&&String(name).toLowerCase()==='src')this.load();
 }
 get currentSrc(){return this.#currentSrc;}
 get videoWidth(){return this.#source?.videoWidth??0;}
 get videoHeight(){return this.#source?.videoHeight??0;}
 get duration(){return this.#source?this.#source.frameCount/this.#source.fps:NaN;}
 __activateTemplateSource(){if(!this.#version&&this.hasAttribute('src'))this.load();}
 get readyState(){return this.#ready;}
 get error(){return this.#error;}
 get paused(){return this.#paused;}
 get ended(){return !!this.#source&&!this.loop&&this.currentTime>=this.duration;}
 get loop(){return this.hasAttribute('loop');}
 set loop(value){if(value)this.setAttribute('loop','');else this.removeAttribute('loop');}
 get muted(){return this.hasAttribute('muted');}
 set muted(value){if(value)this.setAttribute('muted','');else this.removeAttribute('muted');}
 get playsInline(){return this.hasAttribute('playsinline');}
 set playsInline(value){if(value)this.setAttribute('playsinline','');else this.removeAttribute('playsinline');}
 get preload(){return this.getAttribute('preload')??'';}
 set preload(value){this.setAttribute('preload',value);}
 get playbackRate(){return this.#rate;}
 set playbackRate(value){
  const rate=Number(value);
  if(!Number.isFinite(rate)||rate<0)throw new WebDOMException('Unsupported video playback rate','NotSupportedError');
  this.#time=this.currentTime;this.#anchor=clock;this.#rate=rate;
 }
 get currentTime(){
  const position=this.#time+(this.#playing?Math.max(0,clock-this.#anchor)*this.#rate/1000:0);
  if(!this.#source)return position;
  return this.loop&&position>=this.duration?position%this.duration:Math.min(position,this.duration);
 }
 set currentTime(value){
  const time=Number(value);
  if(!Number.isFinite(time))throw new TypeError('Invalid video time');
  this.#time=Math.max(0,this.#source?Math.min(time,this.duration):time);
  this.#anchor=clock;
 }
 #settle(error){
  const waiters=this.#waiters;this.#waiters=[];
  for(const {resolve,reject} of waiters)error?reject(error):resolve();
 }
 #stopPlaying(){
  this.#time=this.currentTime;this.#playing=false;
  if(this.#playTask!==undefined)cancelWebTask(this.#playTask);
  this.#playTask=undefined;
 }
 #notify(name){
  const version=this.#version;
  queueWebTask(()=>{if(version===this.#version)fire(this,name);},0);
 }
 #fail(code,message){
  this.#stopPlaying();this.#paused=true;
  this.#error=Object.freeze({code,message});
  this.#ready=0;this.#source=null;
  this.#settle(new WebDOMException(message,code===4?'NotSupportedError':'AbortError'));
  this.#notify('error');
 }
 load(){
  const version=++this.#version;
  if(this.#loadTask!==undefined)cancelWebTask(this.#loadTask);
  this.#stopPlaying();
  this.#settle(new WebDOMException('Video source changed','AbortError'));
  this.#loadTask=undefined;this.#time=0;this.#paused=true;this.#ready=0;this.#error=null;
  this.#source=null;this.#currentSrc='';this.#frame=-1;
  const src=this.getAttribute('src');
  if(!src)return;
  this.#loadTask=queueWebTask(()=>{
   if(version!==this.#version)return;
   this.#loadTask=undefined;
   let resolved,resource;
   try{
    resolved=resolveDocumentResource(src,videoEntry);
    resource=videoResources.get(resolved.name.toLowerCase());
   }catch(_){}
   if(!resource){this.#fail(4,'Video source is not imported');return;}
   this.#source=resource;this.#currentSrc=resolved.url;this.#ready=1;
   fire(this,'loadedmetadata');
   if(version!==this.#version)return;
   this.#ready=4;
   for(const event of ['loadeddata','canplay','canplaythrough']){
    fire(this,event);
    if(version!==this.#version)return;
   }
   this.#startPlaying();
  },0);
 }
 #startPlaying(){
  if(this.#ready<4||this.#paused||this.#playing||this.#playTask!==undefined)return;
  const version=this.#version;
  this.#playTask=queueWebTask(()=>{
   if(version!==this.#version)return;
   this.#playTask=undefined;
   if(this.#paused||this.#ready<4)return;
   this.#anchor=clock;this.#playing=true;
   const waiters=this.#waiters;this.#waiters=[];
   try{fire(this,'playing');}
   finally{for(const {resolve} of waiters)resolve();}
  },0);
 }
 play(){
  if(this.#error||!this.getAttribute('src'))
   return Promise.reject(new WebDOMException(this.#error?.message??'Video source is missing','NotSupportedError'));
  if(this.#playing&&!this.ended)return Promise.resolve();
  if(this.ended){this.#stopPlaying();this.currentTime=0;}
  this.#paused=false;
  const promise=new Promise((resolve,reject)=>this.#waiters.push({resolve,reject}));
  this.#startPlaying();
  return promise;
 }
 pause(){
  if(this.#paused)return;
  this.#stopPlaying();this.#paused=true;
  this.#settle(new WebDOMException('Playback was paused','AbortError'));
  this.#notify('pause');
 }
 __videoFrame(){
  if(this.#ready>=4){
   if(this.ended&&this.#playing){
    this.#stopPlaying();this.#paused=true;this.#notify('ended');
   }
   const source=this.#source;
   const frame=Math.min(source.frameCount-1,Math.floor(this.currentTime*source.fps+1e-7));
   if(!this.#canvas||this.#canvas.width!==source.width||this.#canvas.height!==source.height)
    this.#canvas=new Canvas('',__ls_new(source.width,source.height));
   if(frame!==this.#frame){
    if(globalThis.__ls_video(source.name,frame,this.#canvas.__h))this.#frame=frame;
    else this.#fail(3,'Unable to read bundled video frame');
   }
   if(this.#ready>=4)return this.#canvas.__h;
  }
  return null;
 }
 __image(){
  const handle=this.__videoFrame();
  if(handle)return {h:handle,width:this.videoWidth,height:this.videoHeight};
  try{
   const poster=this.getAttribute('poster');
   if(poster)return imageResources?.[resolveDocumentResource(poster,imageEntry).name.toLowerCase()]??null;
  }catch(_){}
  return null;
 }
}
for(const [value,name] of ['HAVE_NOTHING','HAVE_METADATA','HAVE_CURRENT_DATA','HAVE_FUTURE_DATA','HAVE_ENOUGH_DATA'].entries())
 for(const target of [LocalVideo,LocalVideo.prototype])Object.defineProperty(target,name,{value});
globalThis.HTMLVideoElement=LocalVideo;
const documentElement=new Element('','HTML'),head=documentElement.appendChild(new Element('','HEAD')),
 body=documentElement.appendChild(new Element('','BODY'));
Object.defineProperty(body.style,'backgroundColor',{
 get(){return bodyColor??'black';},set(value){bodyColor=value;},enumerable:true,configurable:true,
});
function* descendants(root){
 const pending=root.__childNodes.slice().reverse();
 while(pending.length){
  const element=pending.pop();
  if(!(element instanceof Element))continue;
  yield element;
  for(let i=element.__childNodes.length-1;i>=0;i--)pending.push(element.__childNodes[i]);
 }
}
function deferTemplateMedia(element){
 if(element instanceof LocalImage){
  for(const dimension of ['width','height']){
   const value=element.getAttribute(dimension);
   if(value!==null&&/^\s*[0-9]+\s*$/.test(value))element[dimension]=value;
  }
 }
 if((element instanceof LocalImage||element instanceof LocalVideo)&&element.hasAttribute('src')){
  templateMedia.add(element);
  hasTemplateMedia=true;
 }
}
function attachTemplateMedia(root){
 const scheduled=connectedTemplateMedia.size>0;
 if(templateMedia.has(root))connectedTemplateMedia.add(root);
 for(const descendant of descendants(root))
  if(templateMedia.has(descendant))connectedTemplateMedia.add(descendant);
 if(scheduled||!connectedTemplateMedia.size)return;
 Promise.resolve().then(()=>{
  const pending=[...connectedTemplateMedia];
  connectedTemplateMedia.clear();
  for(const element of pending)if(computedConnected(element)&&templateMedia.delete(element))
   try{element.__activateTemplateSource();}catch(error){reportConsole(false,[error]);}
 });
}
function paintRoots(){
 if(!paintRootsCache){
  paintRootsCache=[];
  textPaintCandidates=[];
  const videoParents=new Set();
  for(const element of descendants(body)){
   if(element instanceof LocalScriptElement)continue;
   if(!element.__childNodes.some(child=>child instanceof Element)&&
      element.__childNodes.some(child=>child.nodeType===3))textPaintCandidates.push(element);
   if(element instanceof LocalVideo){
    videoParents.add(element.__parent);paintRootsCache.push(element);
   }else if(element instanceof Canvas||element instanceof LocalImage||authoredPaintRoots.has(element)||videoParents.has(element.__parent))
    paintRootsCache.push(element);
  }
 }
 return paintRootsCache;
}
function querySelectors(selector){
 const text=String(selector);
 if(text.length>512)return [];
 const parsed=shapeSelectorList(text).map(entry=>shapeSelector(entry));
 return parsed.every(Boolean)?parsed.filter(part=>!part.pseudo):[];
}
function query(root,selector,first){
 const parsed=querySelectors(selector),found=[];
 if(parsed.length){
  const scope=root===documentRoot?documentElement:root;
  for(const element of descendants(root)){
   if(!parsed.some(part=>matchesShapeSelector(element,part,scope)))continue;
   if(first)return element;
   found.push(element);
  }
 }
 return first?null:found;
}
class LocalScriptElement extends Element{
 constructor(){super('','SCRIPT');}
 get type(){return this.getAttribute('type')??'';}
 set type(value){this.setAttribute('type',value);}
 get src(){
  const value=this.getAttribute('src');
  if(value===null)return '';
  try{return new URL(value,this.ownerDocument.baseURI).href;}catch{return value;}
 }
 set src(value){this.setAttribute('src',value);}
 get text(){return this.__childNodes.filter(node=>node.nodeType===3).map(node=>node.data).join('');}
 set text(value){this.textContent=String(value);}
}
class LocalTemplateElement extends Element{
 #content=new DocumentFragment();
 constructor(){
  super('','TEMPLATE');
  templateHosts.set(this.#content,this);
 }
 get content(){return this.#content;}
}
Object.assign(globalThis,{HTMLScriptElement:LocalScriptElement,HTMLTemplateElement:LocalTemplateElement});
const documentRoot=Object.setPrototypeOf({head,body,documentElement,readyState:'loading',
 __childNodes:[documentElement],nodeType:9,nodeName:'#document',
 get firstElementChild(){return documentElement;},
 get lastElementChild(){return documentElement;},
 get childElementCount(){return 1;},
 get defaultView(){return globalThis;},
 get baseURI(){return wallpaperDocumentBase(webResourceEntry??imageEntry).url;},
 get images(){return [...descendants(documentRoot)].filter(element=>element instanceof LocalImage);},
 getElementById(id){
  id=String(id);
  if(id)for(const element of descendants(documentRoot))if(element.id===id)return element;
  return fallbackElements[id]||(fallbackElements[id]=new Element(id));
 },
 createElement(tag){
  tag=String(tag).toLowerCase();
  if(tag==='canvas')return new Canvas();
  if(tag==='img')return new LocalImage();
  if(tag==='style')return new LocalStyleElement();
  if(tag==='script')return new LocalScriptElement();
  if(tag==='video')return new LocalVideo();
  if(tag==='template')return new LocalTemplateElement();
  if(tag==='a'||tag==='base')return new LocalLinkElement('',tag.toUpperCase());
  return formElement(tag)??new Element('',tag.toUpperCase());
 },
 createTextNode(data){return new CharacterNode(3,'#text',data);},
 createComment(data){return new CharacterNode(8,'#comment',data);},
 createDocumentFragment(){return new DocumentFragment();},
 importNode(node,deep=false){
  if(!(node instanceof DomNode))throw TypeError('Expected a DOM node');
  return cloneDomNode(node,!!deep);
 },
 querySelector(selector){return query(documentRoot,selector,true);},
 querySelectorAll(selector){return query(documentRoot,selector,false);},
 elementFromPoint(x,y){return documentPointQuery(x,y,false);},
 elementsFromPoint(x,y){return documentPointQuery(x,y,true);},
},DomNode.prototype);
documentElement.__parent=documentRoot;
globalThis.document=documentRoot;

const domRectState=new WeakMap();
function domRectFields(rect,mutable=false){
 const fields=domRectState.get(rect);
 if(!fields)throw TypeError('Expected a DOMRectReadOnly');
 if(mutable&&!fields.mutable)throw TypeError('Expected a DOMRect');
 return fields;
}
function domRectFromInit(Rect,other){
 if(other!=null&&typeof other!=='object'&&typeof other!=='function')throw TypeError('Expected a DOMRectInit object');
 const height=+(other?.height??0),width=+(other?.width??0),x=+(other?.x??0),y=+(other?.y??0);
 return new Rect(x,y,width,height);
}
const WebDOMRectReadOnly=class DOMRectReadOnly{
 constructor(x=0,y=0,width=0,height=0){domRectState.set(this,{x:+x,y:+y,width:+width,height:+height});}
 static fromRect(other=undefined){return domRectFromInit(WebDOMRectReadOnly,other);}
 get x(){return domRectFields(this).x;}
 get y(){return domRectFields(this).y;}
 get width(){return domRectFields(this).width;}
 get height(){return domRectFields(this).height;}
 get top(){const {y,height}=domRectFields(this);return Math.min(y,y+height);}
 get right(){const {x,width}=domRectFields(this);return Math.max(x,x+width);}
 get bottom(){const {y,height}=domRectFields(this);return Math.max(y,y+height);}
 get left(){const {x,width}=domRectFields(this);return Math.min(x,x+width);}
 toJSON(){
  const {x,y,width,height}=domRectFields(this);
  return {x,y,width,height,top:this.top,right:this.right,bottom:this.bottom,left:this.left};
 }
 get [Symbol.toStringTag](){return 'DOMRectReadOnly';}
};
const WebDOMRect=class DOMRect extends WebDOMRectReadOnly{
 constructor(...coordinates){super(...coordinates);domRectFields(this).mutable=true;}
 static fromRect(other=undefined){return domRectFromInit(WebDOMRect,other);}
 get x(){return domRectFields(this,true).x;}
 set x(value){domRectFields(this,true).x=+value;}
 get y(){return domRectFields(this,true).y;}
 set y(value){domRectFields(this,true).y=+value;}
 get width(){return domRectFields(this,true).width;}
 set width(value){domRectFields(this,true).width=+value;}
 get height(){return domRectFields(this,true).height;}
 set height(value){domRectFields(this,true).height=+value;}
 get [Symbol.toStringTag](){return 'DOMRect';}
};
Object.assign(globalThis,{DOMRectReadOnly:WebDOMRectReadOnly,DOMRect:WebDOMRect});

const resizeObserverState=new WeakMap(),activeResizeObservers=new Set();
const resizeObservationLimit=256;
let resizeObservationCount=0;
globalThis.ResizeObserver=class ResizeObserver{
 constructor(callback){
  if(typeof callback!=='function')throw TypeError('ResizeObserver callback must be a function');
  resizeObserverState.set(this,{callback,targets:new Map()});
 }
 observe(target,options){
  const {targets}=resizeObserverState.get(this);
  if(!(target instanceof Element))throw TypeError('Expected an Element');
  const requestedBox=options?.box;
  const box=requestedBox===undefined?'content-box':String(requestedBox);
  if(box!=='content-box'&&box!=='border-box'&&box!=='device-pixel-content-box')
   throw TypeError('Invalid ResizeObserver box');
  if(targets.get(target)?.box===box)return;
  if(!targets.has(target)){
   if(resizeObservationCount>=resizeObservationLimit)throw RangeError('ResizeObserver observation limit');
   ++resizeObservationCount;
  }
  targets.set(target,{box,width:0,height:0});
  activeResizeObservers.add(this);
 }
 unobserve(target){
  const {targets}=resizeObserverState.get(this);
  if(!(target instanceof Element))throw TypeError('Expected an Element');
  if(targets.delete(target))--resizeObservationCount;
  if(!targets.size)activeResizeObservers.delete(this);
 }
 disconnect(){
  const {targets}=resizeObserverState.get(this);
  resizeObservationCount-=targets.size;
  targets.clear();
  activeResizeObservers.delete(this);
 }
};

const intersectionObservers=new Map(),pendingIntersectionObservers=new Set();
const intersectionObservationLimit=256,intersectionRecordLimit=512;
let intersectionObservationCount=0,intersectionRecordCount=0,intersectionTaskQueued=false;
function parseIntersectionMargin(value){
 const tokens=withoutCssComments(value===undefined?'0px':String(value)).trim().split(/[\t\n\f\r ]+/);
 if(tokens[0]==='')tokens[0]='0px';
 const absoluteUnits={px:1,in:96,cm:96/2.54,mm:96/25.4,q:96/101.6,pt:96/72,pc:16};
 const marginToken=new RegExp('^('+cssNumber+')(px|in|cm|mm|q|pt|pc|%)$','i');
 if(tokens.length>4)throw new WebDOMException('Invalid IntersectionObserver margin','SyntaxError');
 const sides=tokens.map(token=>{
  const match=marginToken.exec(token),unit=match?.[2].toLowerCase();
  const number=Number(match?.[1])*(unit==='%'?1:absoluteUnits[unit]);
  if(!Number.isFinite(number))throw new WebDOMException('Invalid IntersectionObserver margin','SyntaxError');
  return [number,unit==='%'?'%':'px'];
 });
 const [top,right=top,bottom=top,left=right]=sides;
 return [top,right,bottom,left];
}
function formatIntersectionMargin(sides){return sides.map(([number,unit])=>number+unit).join(' ');}
function parseIntersectionThresholds(value){
 const thresholds=[];
 const sequence=value!=null&&(typeof value==='object'||typeof value==='function')&&value[Symbol.iterator]!=null;
 for(const item of sequence?value:[value===undefined?0:value]){
  if(thresholds.length>=1024)throw RangeError('IntersectionObserver threshold limit');
  const threshold=+item;
  if(!Number.isFinite(threshold))throw TypeError('IntersectionObserver threshold must be finite');
  if(threshold<0||threshold>1)throw RangeError('IntersectionObserver threshold must be between 0 and 1');
  thresholds.push(threshold);
 }
 if(!thresholds.length)thresholds.push(0);
 return Object.freeze(thresholds.sort((left,right)=>left-right));
}
function intersectionRectSnapshot(rect){
 return Object.freeze(domRectFromInit(WebDOMRectReadOnly,rect));
}
const WebIntersectionObserverEntry=class IntersectionObserverEntry{
 constructor(init){
  const {time,rootBounds,boundingClientRect,intersectionRect,isIntersecting,intersectionRatio,target}=init;
  if(!(target instanceof Element)||time===undefined||rootBounds===undefined||boundingClientRect===undefined||
     intersectionRect===undefined||isIntersecting===undefined||intersectionRatio===undefined)
   throw TypeError('Expected IntersectionObserverEntry fields');
  const timestamp=+time,ratio=+intersectionRatio;
  if(!Number.isFinite(timestamp)||!Number.isFinite(ratio))throw TypeError('Expected finite IntersectionObserverEntry numbers');
  Object.assign(this,{time:timestamp,rootBounds:rootBounds===null?null:intersectionRectSnapshot(rootBounds),
   boundingClientRect:intersectionRectSnapshot(boundingClientRect),intersectionRect:intersectionRectSnapshot(intersectionRect),
   isIntersecting:!!isIntersecting,intersectionRatio:ratio,target});
  Object.freeze(this);
 }
};
globalThis.IntersectionObserverEntry=WebIntersectionObserverEntry;
function drainIntersectionRecords(observer,state){
 const records=state.records;
 state.records=[];
 intersectionRecordCount-=records.length;
 pendingIntersectionObservers.delete(observer);
 return records;
}
function deliverIntersectionObservers(){
 intersectionTaskQueued=false;
 for(const observer of [...pendingIntersectionObservers]){
  const state=intersectionObserverState.get(observer);
  const records=drainIntersectionRecords(observer,state);
  if(records.length)try{state.callback.call(observer,records,observer);}catch(error){reportConsole(true,[error]);}
 }
}
const intersectionObserverState=new WeakMap();
globalThis.IntersectionObserver=class IntersectionObserver{
 constructor(callback,options){
  if(typeof callback!=='function')throw TypeError('IntersectionObserver callback must be a function');
  if(options!=null&&typeof options!=='object'&&typeof options!=='function')throw TypeError('Expected IntersectionObserver options');
  const root=options?.root??null;
  if(root!==null&&root!==documentRoot&&!(root instanceof Element))throw TypeError('Expected an Element or Document root');
  const rootMargin=parseIntersectionMargin(options?.rootMargin),scrollMargin=parseIntersectionMargin(options?.scrollMargin);
  const thresholds=parseIntersectionThresholds(options?.threshold);
  const delay=(+options?.delay)|0;
  intersectionObserverState.set(this,{callback,root,rootMargin,scrollMargin,thresholds,delay,
   targets:new Map(),records:[]});
 }
 get root(){return intersectionObserverState.get(this).root;}
 get rootMargin(){return formatIntersectionMargin(intersectionObserverState.get(this).rootMargin);}
 get scrollMargin(){return formatIntersectionMargin(intersectionObserverState.get(this).scrollMargin);}
 get thresholds(){return intersectionObserverState.get(this).thresholds;}
 get delay(){return intersectionObserverState.get(this).delay;}
 observe(target){
  if(!(target instanceof Element))throw TypeError('Expected an Element');
  const state=intersectionObserverState.get(this);
  if(state.targets.has(target))return;
  if(intersectionObservationCount>=intersectionObservationLimit)throw RangeError('IntersectionObserver observation limit');
  state.targets.set(target,{thresholdIndex:-1,isIntersecting:false,lastSample:-Infinity});
  ++intersectionObservationCount;
  intersectionObservers.set(this,state);
 }
 unobserve(target){
  if(!(target instanceof Element))throw TypeError('Expected an Element');
  const {targets}=intersectionObserverState.get(this);
  if(targets.delete(target))--intersectionObservationCount;
  if(!targets.size)intersectionObservers.delete(this);
 }
 disconnect(){
  const {targets}=intersectionObserverState.get(this);
  intersectionObservationCount-=targets.size;
  targets.clear();
  intersectionObservers.delete(this);
 }
 takeRecords(){return drainIntersectionRecords(this,intersectionObserverState.get(this));}
};
function hasIntersectionObservations(){return intersectionObservers.size>0||pendingIntersectionObservers.size>0;}
function sampleIntersectionObservers(ms){
 if(!hasIntersectionObservations())return;
 if(intersectionObservers.size){
  const reader=rasterLayoutReader();
  for(const [observer,state] of intersectionObservers){
   const {root,rootMargin,scrollMargin,thresholds,targets,records,delay}=state;
   for(const [target,previous] of targets){
    if(ms-previous.lastSample<delay||intersectionRecordCount>=intersectionRecordLimit)continue;
    const geometry=measureIntersection(target,root,rootMargin,scrollMargin,reader);
    const {intersectionRatio,isIntersecting}=geometry;
    let thresholdIndex=thresholds.findIndex(threshold=>threshold>intersectionRatio);
    if(thresholdIndex<0)thresholdIndex=thresholds.length;
    previous.lastSample=ms;
    if(previous.thresholdIndex===thresholdIndex&&previous.isIntersecting===isIntersecting)continue;
    previous.thresholdIndex=thresholdIndex;
    previous.isIntersecting=isIntersecting;
    records.push(new WebIntersectionObserverEntry({...geometry,time:ms,target}));
    ++intersectionRecordCount;
    pendingIntersectionObservers.add(observer);
   }
  }
 }
 if(pendingIntersectionObservers.size&&!intersectionTaskQueued){
  // The shared timer budget may be full. Keep pending records for the next pass.
  try{queueWebTask(deliverIntersectionObservers,0);intersectionTaskQueued=true;}catch{}
 }
}

globalThis.wallpaperRegisterAudioListener=fn=>{
 if(typeof fn!=='function')throw TypeError('Audio listener must be a function');
 fn(new Array(128).fill(0));
 if(webAudioListeners.size<16)webAudioListeners.add(fn);
};
// Bounded authored markup and styles.
function attributeText(text){return text.replace(/&(#(?:x[0-9a-f]+|[0-9]+)|amp|quot|apos|lt|gt|nbsp);/gi,(whole,key)=>{
 if(key[0]!=='#')return {amp:'&',quot:'"',apos:"'",lt:'<',gt:'>',nbsp:'\u00a0'}[key.toLowerCase()];
 let number=key[1].toLowerCase()==='x'?parseInt(key.slice(2),16):parseInt(key.slice(1),10);
 return String.fromCodePoint(number>0&&number<=0x10ffff&&(number<0xd800||number>0xdfff)?number:0xfffd);
});}
function attributes(text){
 const attrs=Object.create(null),tokens=/([^\s=/>]+)(?:\s*=\s*(?:"([^"]*)"|'([^']*)'|([^\s>]+)))?/g;
 for(const match of text.matchAll(tokens)){
  const name=asciiLowercase(match[1]);
  if(!Object.hasOwn(attrs,name))attrs[name]=attributeText(match[2]??match[3]??match[4]??'');
 }
 return attrs;
}
// Stylesheet discovery skips inert content. DOM construction receives template
// tokens, while raw text stays a single token and never becomes markup.
function* documentTags(html,includeText=false){
 const tags=/<!--[\s\S]*?(?:-->|$)|<[!?](?:[^"'<>]|"[^"]*"|'[^']*')*>|<(\/?)([a-z][a-z0-9:-]*)(?=[\s/>])((?:[^"'<>]|"[^"]*"|'[^']*')*)>/gi;
 const rawTags=/^(?:script|style|title|textarea|xmp|iframe|noembed|noframes)$/;
 let match,templates=0,cursor=0;
 while((match=tags.exec(html))){
  if(includeText&&match.index>cursor)yield {text:html.slice(cursor,match.index)};
  cursor=tags.lastIndex;
  if(!match[2]){
   if(includeText&&templates&&match[0].startsWith('<!--'))
    yield {comment:match[0].slice(4,match[0].endsWith('-->')?-3:undefined)};
   continue;
  }
  const tag=match[2].toLowerCase(),closing=match[1];
  if(tag==='template'){
   templates=Math.max(0,templates+(closing?-1:1));
   if(includeText)yield {tag,attrs:match[3],closing};
   continue;
  }
  if(closing){if((includeText||!templates)&&!rawTags.test(tag))yield {tag,closing};continue;}
  if(tag==='plaintext')return;
  if(rawTags.test(tag)){
   const endTag=new RegExp('</'+tag+'\\s*>','gi');
   endTag.lastIndex=tags.lastIndex;
   const end=endTag.exec(html);
   if(!end)return;
   if(includeText&&(templates||tag==='script'))yield {tag,attrs:match[3],rawText:html.slice(tags.lastIndex,end.index)};
   else if(tag==='style'&&!templates)yield {tag,attrs:match[3],css:html.slice(tags.lastIndex,end.index)};
   tags.lastIndex=endTag.lastIndex;
   cursor=tags.lastIndex;
  }else if(includeText||!templates)yield {tag,attrs:match[3],end:tags.lastIndex};
 }
 if(includeText&&cursor<html.length)yield {text:html.slice(cursor)};
}
const cssTokens=/\/\*[\s\S]*?(?:\*\/|$)|"(?:\\[\s\S]|[^"\\])*"|'(?:\\[\s\S]|[^'\\])*'|\\[\s\S]|[{}();]/g;
function withoutCssComments(text){return text.replace(cssTokens,token=>token.startsWith('/*')?' ':token);}
const cssSides=['top','right','bottom','left'];
const cssNames={
 'background':'backgroundImage','background-image':'backgroundImage',
 'background-position':'backgroundPosition','background-position-x':'backgroundPositionX','background-position-y':'backgroundPositionY',
 'background-repeat':'backgroundRepeat','background-size':'backgroundSize',
 'mix-blend-mode':'mixBlendMode','image-rendering':'imageRendering','z-index':'zIndex',
};
function eachCssDeclaration(text,declaration){
 let start=0,parens=0;
 for(const match of text.matchAll(cssTokens)){
  if(match[0]==='(')parens++;
  if(match[0]===')')parens=Math.max(0,parens-1);
  if(match[0]===';'&&!parens){declaration(text.slice(start,match.index));start=match.index+1;}
 }
 declaration(text.slice(start));
}
function cssDeclarations(text,style){
 eachCssDeclaration(text,part=>{
  const match=/^\s*(position|inset|top|right|bottom|left|width|height|display|opacity|background(?:-image|-position|-repeat|-size)?|isolation|mix-blend-mode|image-rendering|z-index|(?:-webkit-)?transform|(?:-webkit-)?animation)\s*:\s*([\s\S]+?)\s*$/i.exec(part);
  if(!match)return;
  const name=match[1].toLowerCase().replace(/^-webkit-/,''),value=match[2];
  if(name==='inset')for(const side of cssSides)style[side]=value;
  else style[cssNames[name]||name]=value;
 });
}
function cssBlocks(text,block){
 let depth=0,parens=0,start=0,bodyStart=0,selector='';
 for(const match of text.matchAll(cssTokens)){
  const token=match[0];
  if(token==='('){parens++;continue;}
  if(token===')'){parens=Math.max(0,parens-1);continue;}
  if(parens)continue;
  if(token==='{'){
   if(!depth){selector=trimCssSelector(text.slice(start,match.index));bodyStart=match.index+1;}
   depth++;
  }else if(token==='}'&&depth){
   if(--depth===0){
    block(selector,text.slice(bodyStart,match.index));
    start=match.index+1;
   }
  }else if(token===';'&&!depth)start=match.index+1;
 }
}
const viewportMediaFeatures=new Set(['width','height','aspect-ratio','resolution']);
const mediaLengthScales={px:1,em:16,rem:16,in:96,cm:96/2.54,mm:96/25.4,q:96/101.6,pt:96/72,pc:16};
const mediaResolutionScales={dppx:1,x:1,dpi:1/96,dpcm:2.54/96};
function viewportMediaOperand(feature,text){
 if(feature==='aspect-ratio'){
  const terms=text.split('/').map(term=>term.trim());
  if(terms.length>2||terms.some(term=>!mediaNumberToken.test(term)))return null;
  const width=Number(terms[0]),height=terms.length===2?Number(terms[1]):1;
  if(!Number.isFinite(width)||!Number.isFinite(height)||width<0||height<0)return null;
  return {value:width/height,media:width+' / '+height};
 }
 const dimension=mediaDimensionToken.exec(text);
 if(!dimension)return null;
 const value=Number(dimension[1]);
 let unit=dimension[2],scale;
 if(feature==='resolution'){
  if(!Object.hasOwn(mediaResolutionScales,unit))return null;
  scale=mediaResolutionScales[unit];
  if(unit==='x')unit='dppx';
 }else{
  if(!unit&&value===0)unit='px';
  scale=Object.hasOwn(mediaLengthScales,unit)?mediaLengthScales[unit]:viewportUnitScale(unit??'');
 }
 const pixels=value*scale;
 return Number.isFinite(pixels)?{value:pixels,media:value+unit}:null;
}
function viewportMediaExtent(feature){
 if(feature==='width')return innerWidth;
 if(feature==='height')return innerHeight;
 if(feature==='aspect-ratio')return innerWidth/innerHeight;
 return devicePixelRatio;
}
function compareViewportMedia(left,comparison,right){
 if(comparison==='<=')return left<=right;
 if(comparison==='>=')return left>=right;
 if(comparison==='<')return left<right;
 if(comparison==='>')return left>right;
 return left===right;
}
function parseViewportMediaFeature(term){
 if(!term.startsWith('(')||!term.endsWith(')'))return null;
 const body=term.slice(1,-1).trim();
 const plain=/^(min-|max-)?([a-z-]+)\s*:\s*([\s\S]+)$/.exec(body);
 if(plain){
  const [,prefix,feature,value]=plain;
  if(!prefix&&feature==='orientation'&&(value==='portrait'||value==='landscape'))
   return {media:'(orientation: '+value+')',matches:value==='portrait'?innerHeight>=innerWidth:innerWidth>innerHeight};
  if(!viewportMediaFeatures.has(feature))return null;
  const operand=viewportMediaOperand(feature,value);
  if(!operand)return null;
  const comparison=prefix==='min-'?'>=':prefix==='max-'?'<=':'=';
  return {media:'('+(prefix??'')+feature+': '+operand.media+')',
   matches:compareViewportMedia(viewportMediaExtent(feature),comparison,operand.value)};
 }
 if(viewportMediaFeatures.has(body))return {media:'('+body+')',matches:viewportMediaExtent(body)>0};
 const tokens=body.split(/\s*(<=|>=|=|<|>)\s*/);
 if(tokens.length!==3&&tokens.length!==5)return null;
 const [left,first,middle,second,right]=tokens;
 if(tokens.length===5&&(!viewportMediaFeatures.has(middle)||first==='='||first[0]!==second[0]))return null;
 const feature=viewportMediaFeatures.has(middle)?middle:left;
 if(!viewportMediaFeatures.has(feature))return null;
 const extent={value:viewportMediaExtent(feature),media:feature};
 const begin=left===feature?extent:viewportMediaOperand(feature,left);
 const end=middle===feature?extent:viewportMediaOperand(feature,middle);
 if(!begin||!end||begin===end)return null;
 const initialMatch=compareViewportMedia(begin.value,first,end.value);
 const initialMedia=begin.media+' '+first+' '+end.media;
 if(tokens.length===3)return {media:'('+initialMedia+')',matches:initialMatch};
 const limit=viewportMediaOperand(feature,right);
 if(!limit)return null;
 return {media:'('+initialMedia+' '+second+' '+limit.media+')',
  matches:initialMatch&&compareViewportMedia(end.value,second,limit.value)};
}
function parseViewportMedia(value){
 const invalid={media:'not all',matches:false};
 if(value.length>2048)return invalid;
 const query=value.trim().toLowerCase();
 if(!query)return {media:'',matches:true};
 const alternatives=query.split(',');
 if(alternatives.length>16)return invalid;
 const parsed=alternatives.map(alternative=>{
  const terms=alternative.trim().split(/\s+and\s+/);
  if(terms.length>8)return invalid;
  const type=/^(?:(only|not)\s+)?(all|screen|print)$/.exec(terms[0]);
  const serialized=type?[type[1] ? type[1]+' '+type[2] : type[2]]:[];
  let active=!type||type[2]!=='print';
  for(const term of terms.slice(type?1:0)){
   const feature=parseViewportMediaFeature(term);
   if(!feature)return invalid;
   serialized.push(feature.media);
   active=active&&feature.matches;
  }
  return {media:serialized.join(' and '),matches:type?.[1]==='not'?!active:active};
 });
 return {media:parsed.map(query=>query.media).join(', '),matches:parsed.some(query=>query.matches)};
}
function matchesViewportMedia(value){return parseViewportMedia(value).matches;}
const mediaQueryListToken=Symbol();
class WebMediaQueryList extends WebEventTarget{
 #query;
 constructor(token,query){
  super();
  if(token!==mediaQueryListToken)throw new TypeError('Illegal constructor');
  this.#query=query;
  this.onchange=null;
 }
 get matches(){return this.#query.matches;}
 get media(){return this.#query.media;}
 addListener(callback){this.addEventListener('change',callback);}
 removeListener(callback){this.removeEventListener('change',callback);}
}
class WebMediaQueryListEvent extends WebEvent{
 #media;
 #matches;
 constructor(type,options={}){
  if(arguments.length===0)throw new TypeError('Event type is required');
  super(type,options);
  const media=options?.media;
  this.#media=media===undefined?'':String(media);
  this.#matches=!!options?.matches;
 }
 get media(){return this.#media;}
 get matches(){return this.#matches;}
}
globalThis.MediaQueryList=WebMediaQueryList;
globalThis.MediaQueryListEvent=WebMediaQueryListEvent;
globalThis.matchMedia=function matchMedia(query){
 if(arguments.length===0)throw new TypeError('Media query is required');
 const source=String(query);
 return new WebMediaQueryList(mediaQueryListToken,parseViewportMedia(source.length<=2048?withoutCssComments(source):source));
};
function viewportStylesheet(media,type){
 return (!type||/^text\/css$/i.test(type.trim()))&&matchesViewportMedia(withoutCssComments(media||''));
}
const supportedCssKeywords={
 display:/^(?:none|block|inline|inline-block)$/i,
 position:/^(?:static|relative|absolute|fixed)$/i,
 visibility:/^(?:visible|hidden)$/i,
 'object-fit':/^(?:fill|contain|cover)$/i,
 'box-sizing':/^(?:content-box|border-box)$/i,
 'image-rendering':/^(?:auto|pixelated|crisp-edges)$/i,
 'overflow-x':/^(?:visible|hidden|clip)$/i,
 'overflow-y':/^(?:visible|hidden|clip)$/i,
};
function cssSupportValueSyntax(value){
 const blocks=[];
 let quote='';
 for(let i=0;i<value.length;i++){
  const char=value[i];
  if(char==='\\'){if(++i===value.length)return false;continue;}
  if(quote){if(char===quote)quote='';continue;}
  if(char==='"'||char==="'"){quote=char;continue;}
  if(char==='('||char==='['||char==='{')blocks.push(char);
  else if(char===')'||char===']'||char==='}'){
   if(blocks.pop()!==({')':'(',']':'[','}':'{'})[char])return false;
  }else if(!blocks.length&&(char===';'||char==='!'))return false;
 }
 return !quote&&!blocks.length;
}
function cssSupportValue(property,value){
 const name=asciiLowercase(property.trim());
 value=value.trim();
 if(!value||!cssSupportValueSyntax(value))return false;
 if(customStyleName(name))return customStyleName(property.trim());
 if(Object.hasOwn(supportedCssKeywords,name))return supportedCssKeywords[name].test(value);
 if(/^(?:color|background-color|border-color)$/.test(name))return !!shapeColor(value);
 if(name==='opacity')return numericCss.test(value.replace(/%$/,''));
 if(/^(?:top|left|right|bottom)$/.test(name))return /^auto$/i.test(value)||Number.isFinite(cssLength(value,100,NaN,true));
 if(/^(?:(?:min-|max-)?(?:width|height)|border-width|border-radius)$/.test(name))
  return cssLength(value,100,NaN,true)>=0||/^auto$/i.test(value)&&/^(?:width|height)$/.test(name);
 if(name==='transform')return !!rasterTransformParts(value,100,100);
 const image=()=>{
  if(/^none$/i.test(value)||backgroundGradientDefinition(value))return true;
  const url=shapeImageBackground.exec(value);
  return !!url&&!url[2].trim();
 };
 if(name==='background-image')return image();
 if(name==='background')return !!shapeColor(value)||image()||!!imageBackgroundShorthand(value);
 return false;
}
function cssSupportDeclaration(source){
 const pair=/^(--[-\w]+|-?[a-z][\w-]*)\s*:\s*([\s\S]*)$/i.exec(source.trim());
 return pair?cssSupportValue(pair[1],pair[2].replace(/\s*!\s*important\s*$/i,'')):null;
}
function cssSupportCondition(source,depth=0){
 if(depth>=8)return null;
 let rest=source.trim();
 function operand(){
  const opening=/^([a-z][\w-]*)?\(/i.exec(rest);
  if(!opening)return null;
  const end=selectorFunctionEnd(rest,opening[0].length);
  if(end<0)return null;
  const content=trimCssSelector(rest.slice(opening[0].length,end));
  rest=rest.slice(end+1);
  if(opening[1]?.toLowerCase()==='selector'){
   const selector=shapeSelector(content);
   return !!selector?.complete;
  }
  if(opening[1])return false;
  const result=cssSupportDeclaration(content)??cssSupportCondition(content,depth+1);
  // General-enclosed syntax is a valid, unsupported condition.
  return result??(/^(?!(?:not|and|or)\b)[_a-z][\w-]*(?:\s|$)/i.test(content)?false:null);
 }
 const not=/^not[\t\n\f\r ]+/i.exec(rest);
 if(not)rest=rest.slice(not[0].length);
 let result=operand(),operator=null;
 if(result===null)return null;
 if(not)return rest.trim()?null:!result;
 while(rest.trim()){
  const match=/^[\t\n\f\r ]+(and|or)[\t\n\f\r ]+/i.exec(rest);
  if(!match)return null;
  const next=match[1].toLowerCase();
  if(operator&&operator!==next)return null;
  operator=next;
  rest=rest.slice(match[0].length);
  const value=operand();
  if(value===null)return null;
  result=operator==='and'?result&&value:result||value;
 }
 return result;
}
function escapeCssIdentifier(value){
 let escaped='';
 for(let i=0;i<value.length;i++){
  const char=value[i],code=value.charCodeAt(i);
  if(!code)escaped+='\ufffd';
  else if(code<=31||code===127||code>=48&&code<=57&&(i===0||i===1&&value[0]==='-'))
   escaped+='\\'+code.toString(16)+' ';
  else if(code>=128||/[a-z0-9_-]/i.test(char)&&value!=='-')escaped+=char;
  else escaped+='\\'+char;
 }
 return escaped;
}
globalThis.CSS={escape(value){
 if(!arguments.length)throw TypeError('CSS.escape requires an identifier');
 return escapeCssIdentifier(`${value}`);
},supports(property,value){
 if(!arguments.length)throw TypeError('CSS.supports requires a condition or property');
 const text=`${property}`;
 if(text.length>2048)return false;
 if(arguments.length>1){
  const input=`${value}`;
  return input.length<=2048&&cssSupportValue(text,withoutCssComments(input));
 }
 const source=withoutCssComments(text);
 return cssSupportDeclaration(source)??cssSupportCondition(source)??false;
}};
function viewportCssBlocks(text,block,depth=0){
 cssBlocks(text,(selector,body)=>{
  const condition=/^@(media|supports)(?=\s|\(|$)([\s\S]*)$/i.exec(selector);
  if(!condition){block(selector,body);return;}
  const [,kind,value]=condition;
  if(depth<8&&(kind.toLowerCase()==='media'?matchesViewportMedia(value):
   value.length<=2048&&cssSupportCondition(value)))viewportCssBlocks(body,block,depth+1);
 });
}
function cssIdRule(selector,text,rules){
 const match=/^(?:body\.([a-z_][a-z0-9_-]*|-[a-z_-][a-z0-9_-]*)\s+)?#([a-z_][a-z0-9_-]*|-[a-z_-][a-z0-9_-]*)$/i.exec(selector);
 if(!match)return;
 const [,className,id]=match,rule=rules[id]||(rules[id]={base:Object.create(null),themes:[]});
 const style=className?Object.create(null):rule.base;
 cssDeclarations(text,style);
 if(className)rule.themes.push({className,style});
}
const cssNumber='[+-]?(?:[0-9]+|[0-9]*\\.[0-9]+)(?:e[+-]?[0-9]+)?';
const mediaNumberToken=new RegExp('^'+cssNumber+'$');
const mediaDimensionToken=new RegExp('^('+cssNumber+')([a-z]+)?$');
const cssViewportUnit='(?:[lsd])?v(?:min|max|w|h|i|b)';
function viewportUnitScale(unit){
 // The wallpaper viewport has no browser chrome and uses horizontal layout.
 switch(unit.replace(/^[lsd](?=v)/,'')){
 case 'vw':case 'vi':return innerWidth/100;
 case 'vh':case 'vb':return innerHeight/100;
 case 'vmin':return Math.min(innerWidth,innerHeight)/100;
 case 'vmax':return Math.max(innerWidth,innerHeight)/100;
 default:return NaN;
 }
}
const cssZero=/^[+-]?(?:0+|0*\.0+)(?:e[+-]?[0-9]+)?(?:px)?$/i;
function fixedViewport(style){
 return typeof style.position==='string'&&style.position.toLowerCase()==='fixed'&&cssSides.every(side=>cssZero.test(style[side]));
}
const cssNumberCapture='('+cssNumber+')';
const gradientStop='rgba\\(\\s*'+Array(4).fill(cssNumberCapture).join('\\s*,\\s*')+'\\s*\\)\\s*'+cssNumberCapture+'%';
const viewportGradient=new RegExp('^radial-gradient\\(\\s*ellipse\\s+at\\s+center\\s*,\\s*'+gradientStop+'\\s*,\\s*'+gradientStop+'\\s*\\)$','i');
function parseViewportGradient(text){
 if(typeof text!=='string'||text.length>512)return null;
 const match=viewportGradient.exec(text.trim());
 if(!match)return null;
 const [r,g,b,alpha0,start,r1,g1,b1,alpha1,end]=match.slice(1).map(Number);
 if(![r,g,b].every(v=>v>=0&&v<=255)||r!==r1||g!==g1||b!==b1||
    ![alpha0,alpha1].every(v=>v>=0&&v<=1)||start<0||end>100||start>=end)return null;
 return [Math.round(r),Math.round(g),Math.round(b),start/100,end/100,alpha0,alpha1];
}
function cssValue(element,name,classes){
 const live=lateLayerStyle(element);
 if(live){
  const key=styleCssName(name);
  if(live[key]!==undefined)return live[key];
 }
 const value=element.style[name];
 if(value!=null&&value!=='')return resolveStyleValue(element,value);
 const rule=element.__cssRule;
 if(!rule)return undefined;
 if(classes)for(let i=rule.themes.length-1;i>=0;i--){
  const theme=rule.themes[i];
  if(theme.style[name]!==undefined&&classes.includes(theme.className))return resolveStyleValue(element,theme.style[name]);
 }
 return resolveStyleValue(element,rule.base[name]);
}
const voidTags=/^(?:area|base|br|col|embed|hr|img|input|link|meta|param|source|track|wbr)$/;
const skippedTags=/^(?:style|svg|math)$/;
function mayMatchCss(rule,style,name,pattern){
 return pattern.test(style[name])||!!rule&&(pattern.test(rule.base[name])||rule.themes.some(theme=>pattern.test(theme.style[name])));
}
// Queries and paint rules share the bounded selector parser.
const shapeName='(?:[a-z_]|-[a-z_-])[a-z0-9_-]*';
// Bind each hex escape to its longest token and separator, even when the
// enclosing selector later fails. A failed suffix must not repartition it.
const selectorEscape=String.raw`\\(?:(?:[0-9a-f]{6}|[0-9a-f]{1,5}(?![0-9a-f]))(?:\r\n|\r(?!\n)|[ \t\n\f]|(?![ \t\n\f\r]))|[^0-9a-f\n\f\r])`;
const selectorNameStart='(?:[a-z_\\u0080-\\uffff]|'+selectorEscape+')';
const selectorName='(?:--|-?'+selectorNameStart+')(?:[0-9-]|'+selectorNameStart+')*';
const selectorType=new RegExp(selectorName+'|\\*','iy');
const selectorTag=new RegExp('[.#]'+selectorName,'iy');
const selectorPseudo=/::?(before|after)$/iy;
const selectorReference=/:(root|scope)/iy;
const selectorListFunction=/:(is|where|not|has)\(/iy;
const selectorStructure=/:(?:(first|last|only)-(child|of-type)|(nth(?:-last)?)-(child|of-type)\()/iy;
const selectorString=quote=>quote+'((?:'+selectorEscape+String.raw`|\\(?:\r\n|[\n\f\r])|[^`+quote+String.raw`\\\n\f\r])*)`+quote;
const selectorAttribute=new RegExp('\\[[ \\t\\n\\f\\r]*('+selectorName+')[ \\t\\n\\f\\r]*(?:([~|^$*]?=)[ \\t\\n\\f\\r]*'+
 '(?:'+selectorString('"')+'|'+selectorString("'")+'|('+selectorName+'))(?:[ \\t\\n\\f\\r]+([is]))?[ \\t\\n\\f\\r]*)?\\]','iy');
const selectorWhitespace=/[\t\n\f\r ]+/y;
// A selector is at most 512 characters, so its specificity components
// fit in separate base-512 positions without carrying into each other.
const classSpecificity=2**9,idSpecificity=2**18,inlineSpecificity=2**27,importantSpecificity=2**29;
function trimCssSelector(text){
 const start=/^[\t\n\f\r ]*/.exec(text)[0].length;
 let end=text.length;
 while(end>start&&/[\t\n\f\r ]/.test(text[end-1])){
  let slash=end-2;
  while(slash>=start&&text[slash]==='\\')slash--;
  if((end-2-slash)%2)break;
  end--;
 }
 return text.slice(start,end);
}
function decodeSelectorText(text){
 return text.replace(/\\(?:([0-9a-f]{1,6})(?:\r\n|[\t\n\f\r ])?|(\r\n|[\n\f\r])|([^\n\f\r]))/ig,
  (_,hex,continuation,character)=>{
   if(!hex)return continuation?'':character;
   const code=parseInt(hex,16);
   return !code||code>0x10ffff||code>=0xd800&&code<=0xdfff?'\ufffd':String.fromCodePoint(code);
  });
}
function shapeSelectorList(text){
 const entries=[];
 let start=0,brackets=0,parens=0;
 for(const match of text.matchAll(/"(?:\\[\s\S]|[^"\\])*"|'(?:\\[\s\S]|[^'\\])*'|\\[\s\S]|[\[\](),]/g)){
  switch(match[0]){
   case '[': brackets++;break;
   case ']': brackets--;break;
   case '(': if(!brackets)parens++;break;
   case ')': if(!brackets)parens--;break;
   case ',':
    if(!brackets&&!parens){entries.push(trimCssSelector(text.slice(start,match.index)));start=match.index+1;}
    break;
  }
 }
 entries.push(trimCssSelector(text.slice(start)));
 return entries;
}
function selectorFunctionEnd(text,index){
 let quote='',depth=1;
 for(;index<text.length;index++){
  const char=text[index];
  if(char==='\\'){index++;continue;}
  if(quote){if(quote===char)quote='';continue;}
  if(char==='"'||char==="'"){quote=char;continue;}
  if(char==='(')depth++;
  if(char===')'&&!--depth)return index;
 }
 return -1;
}
function nthCoefficients(text){
 const formula=text.trim().toLowerCase();
 if(formula==='odd')return [2,1];
 if(formula==='even')return [2,0];
 const parts=/^([+-]?\d*)n(?:[\t\n\f\r ]*([+-])[\t\n\f\r ]*(\d+))?$/.exec(formula);
 let a=0,b;
 if(parts){
  a=parts[1]==='-'?-1:parts[1]===''||parts[1]==='+'?1:Number(parts[1]);
  b=parts[2]?Number(parts[2]+parts[3]):0;
 }else if(/^[+-]?\d+$/.test(formula))b=Number(formula);
 if(Math.abs(a)<=2**52&&Math.abs(b)<=2**52)return [a,b];
 return null;
}
function selectorArguments(text,depth,kind,insideHas){
 if(depth>=3)return null;
 const entries=shapeSelectorList(text);
 if(entries.length>8)return null;
 const filters=[];
 let complete=true;
 const relative=kind==='has',forgiving=kind==='is'||kind==='where';
 for(const entry of entries){
  const parsed=shapeSelector(entry,depth+1,insideHas||relative,relative);
  if(parsed&&!parsed.pseudo){filters.push(parsed);complete&&=parsed.complete;}
  else if(!forgiving)return null;
  else complete=false;
 }
 return {filters,complete};
}
function shapeSelector(text,depth=0,insideHas=false,relative=false){
 if(!text||text.length>512)return null;
 text=text.replace(/\0/g,'\ufffd');
 const parts=[];
 let pseudo=null,specificity=0,index=0,relation='',live=false,structural=false,complete=true;
 function read(pattern){
  pattern.lastIndex=index;
  const match=pattern.exec(text);
  if(match)index=pattern.lastIndex;
  return match;
 }
 if(relative){
  relation=/^[>+~]/.test(text)?text[index++]:' ';
  read(selectorWhitespace);
 }
 for(;;){
  if(parts.length===8)return null;
  const type=read(selectorType)?.[0]??'';
  const tags=[],attributes=[],groups=[],structures=[];
  let root=false,scoped=false;
  for(;;){
   const tag=read(selectorTag);
   if(tag){
    tags.push(decodeSelectorText(tag[0]));specificity+=tag[0][0]==='#'?idSpecificity:classSpecificity;
    continue;
   }
   const attr=read(selectorAttribute);
   if(attr){
    const [,name,operator,doubleQuoted,singleQuoted,bare,flag]=attr;
    const rawValue=doubleQuoted??singleQuoted??bare;
    const value=rawValue===undefined?undefined:decodeSelectorText(rawValue);
    const insensitive=flag?.toLowerCase()==='i';
    attributes.push({name:asciiLowercase(decodeSelectorText(name)),operator,value:insensitive?asciiLowercase(value):value,insensitive});
    if(operator)live=true;
    specificity+=classSpecificity;
    continue;
   }
   const reference=read(selectorReference);
   if(reference){
    if(reference[1].toLowerCase()==='scope')scoped=true;
    else root=true;
    specificity+=classSpecificity;
    continue;
   }
   const group=read(selectorListFunction);
   if(group){
    const end=selectorFunctionEnd(text,index);
    if(end<0)return null;
    const kind=group[1].toLowerCase();
    if(kind==='has'&&insideHas)return null;
    const parsedArguments=selectorArguments(text.slice(index,end),depth,kind,insideHas);
    if(!parsedArguments)return null;
    const {filters}=parsedArguments;
    complete&&=parsedArguments.complete;
    groups.push({filters,kind});
    if(kind!=='where'&&filters.length)specificity+=Math.max(...filters.map(filter=>filter.specificity));
    structural||=kind==='has'||filters.some(filter=>filter.structural);
    live=true;
    index=end+1;
    continue;
   }
   const decoration=read(selectorPseudo);
   if(decoration){pseudo=decoration[1].toLowerCase();specificity++;break;}
   const structure=read(selectorStructure);
   if(!structure)break;
   const simple=structure[1]?.toLowerCase(),counted=structure[3]?.toLowerCase();
   const typed=(structure[2]??structure[4]).toLowerCase()==='of-type';
   let a=0,b=1,filters=null;
   if(counted){
    const end=selectorFunctionEnd(text,index);
    if(end<0)return null;
    const argument=text.slice(index,end);
    index=end+1;
    const separator=/[\t\n\f\r ]+of[\t\n\f\r ]+/i.exec(argument);
    const coefficients=nthCoefficients(separator?argument.slice(0,separator.index):argument);
    if(!coefficients)return null;
    [a,b]=coefficients;
    if(separator){
     if(typed)return null;
     const parsedArguments=selectorArguments(argument.slice(separator.index+separator[0].length),depth,counted,insideHas);
     if(!parsedArguments)return null;
     filters=parsedArguments.filters;
     complete&&=parsedArguments.complete;
     specificity+=Math.max(...filters.map(filter=>filter.specificity));
    }
   }
   structures.push({a,b,typed,filters,reverse:simple==='last'||counted==='nth-last',only:simple==='only'});
   live=true;
   structural=true;
   specificity+=classSpecificity;
  }
  if(!type&&!root&&!scoped&&!tags.length&&!attributes.length&&!groups.length&&!structures.length&&!(pseudo&&index===text.length))return null;
  const tagName=type==='*'?'':decodeSelectorText(type).toUpperCase();
  specificity+=Number(!!tagName);
  parts.push({type:tagName,tags,attributes,groups,root,scoped,structures,relation});
  if(index===text.length)break;
  const whitespace=read(selectorWhitespace);
  if(text[index]==='>'||text[index]==='+'||text[index]==='~'){
   relation=text[index++];live=true;read(selectorWhitespace);
  }else if(whitespace)relation=' ';
  else return null;
  if(index===text.length)return null;
 }
 return {parts,pseudo,specificity,live,structural,complete};
}
function asciiLowercase(text){return text.replace(/[A-Z]/g,letter=>letter.toLowerCase());}
function matchesSelectorAttribute(element,{name,operator,value,insensitive}){
 let actual=name==='style'&&element instanceof Element?element.getAttribute(name)??undefined:element.__attributes?.[name];
 if(name==='class'&&(actual!==undefined||element.className))actual=element.className;
 if(name==='id'&&(actual!==undefined||element.id))actual=element.id;
 if(actual===undefined)return false;
 if(!operator)return true;
 if(insensitive)actual=asciiLowercase(actual);
 switch(operator){
  case '=': return actual===value;
  case '|=': return actual===value||actual.startsWith(value+'-');
  case '~=': return !!value&&actual.split(classWhitespace).includes(value);
  case '^=': return !!value&&actual.startsWith(value);
  case '$=': return !!value&&actual.endsWith(value);
  case '*=': return !!value&&actual.includes(value);
 }
 return false;
}
function matchesShapeSelector(element,{parts},scope=documentElement){
 let remaining=2*domNodeLimit;
 function matchesStructure(e,{a,b,typed,filters,reverse,only}){
  if(!(e instanceof Element))return false;
  const siblings=e.__parent?.__childNodes??[e],step=reverse?-1:1;
  let position=0,found=false;
  for(let i=reverse?siblings.length-1:0;i>=0&&i<siblings.length;i+=step){
   if(remaining--<=0)return false;
   const node=siblings[i];
   const candidate=node instanceof Element&&(!typed||node.tagName===e.tagName)&&
    (!filters||filters.some(filter=>search(node,filter.parts,filter.parts.length-1)));
   if(!candidate){if(node===e)return false;continue;}
   if(++position>1&&only)return false;
   if(node!==e)continue;
   if(only){found=true;continue;}
   if(!a)return position===b;
   const n=(position-b)/a;
   return n>=0&&Number.isInteger(n);
  }
  return found&&remaining>=0;
 }
 function matches(e,{type,tags,attributes,groups,root,scoped,structures}){
  if(root&&e!==documentElement||scoped&&e!==scope)return false;
  if(type&&e.tagName!==type||!attributes.every(attribute=>matchesSelectorAttribute(e,attribute)))return false;
  const classes=tags.some(tag=>tag[0]==='.')?classNames(e):[];
  return tags.every(tag=>tag[0]==='#'?e.id===tag.slice(1):classes.includes(tag.slice(1)))&&
   structures.every(test=>matchesStructure(e,test))&&groups.every(({filters,kind})=>{
    const matched=kind==='has'?filters.some(filter=>searchRelative(e,filter.parts,0)):
     filters.some(filter=>search(e,filter.parts,filter.parts.length-1));
    return remaining>=0&&matched!==(kind==='not');
   });
 }
 // A relative selector starts at its anchor and follows each combinator
 // forward. Testing a rightmost match alone could accept a different anchor.
 function* relativeCandidates(anchor,relation){
  if(relation===' '){yield* descendants(anchor);return;}
  if(relation==='>'){yield* anchor.__childNodes;return;}
  const siblings=anchor.__parent?.__childNodes;
  if(!siblings)return;
  const position=siblings.indexOf(anchor);
  if(position>=0)for(let index=position+1;index<siblings.length;index++)yield siblings[index];
 }
 function searchRelative(anchor,parts,index){
  if(remaining<0)return false;
  const part=parts[index];
  for(const candidate of relativeCandidates(anchor,part.relation)){
   if(remaining--<=0)return false;
   if(!(candidate instanceof Element))continue;
   if(matches(candidate,part)&&(index+1===parts.length||searchRelative(candidate,parts,index+1)))return true;
   if(part.relation==='+'||remaining<0)break;
  }
  return false;
 }
 function search(node,parts,index){
  if(remaining--<=0||!matches(node,parts[index]))return false;
  if(!index)return true;
  const relation=parts[index].relation,parent=node.__parent;
  if(relation==='>')return parent instanceof Element&&search(parent,parts,index-1);
  if(relation===' '){
   for(let ancestor=parent;remaining>=0&&ancestor instanceof Element;ancestor=ancestor.__parent)
    if(search(ancestor,parts,index-1))return true;
   return false;
  }
  const siblings=parent?.__childNodes;
  if(!siblings)return false;
  // Startup geometry also matches the authored element just before attaching it.
  let sibling=(node instanceof Element?siblings.indexOf(node):siblings.length)-1;
  for(;remaining>=0&&sibling>=0;sibling--){
   if(!(siblings[sibling] instanceof Element))continue;
   if(search(siblings[sibling],parts,index-1))return true;
   if(relation==='+')break;
  }
  return false;
 }
 return search(element,parts,parts.length-1);
}
const shapeProperties=/^(?:position|inset|top|right|bottom|left|display|visibility|pointer-events|isolation|object-fit|filter|opacity|overflow|overflow-x|overflow-y|zoom|min-width|min-height|max-width|max-height|width|height|(?:margin|padding)(?:-top|-right|-bottom|-left)?|box-sizing|box-shadow|border(?:-radius|-width|-style|-color)?|background(?:-image|-color|-size|-position(?:-[xy])?|-repeat|-origin|-clip|-attachment)?|mask(?:-image|-mode|-size|-position|-repeat|-origin|-clip|-composite)?|justify-content|align-items|align-self|place-content|image-rendering|z-index|mix-blend-mode|animation(?:-delay|-direction|-duration|-fill-mode|-iteration-count|-name|-play-state|-timing-function)?|transform(?:-origin)?|content|color|font(?:-(?:family|size|style|weight))?|line-height|text-align|white-space)$/;
const shapeRadialBackground=/^radial-gradient\(([\s\S]+)\)(?:\s+([^(),]+))?$/i;
const shapeImageBackground=/^(url\(\s*(?:"[^"\\]+"|'[^'\\]+'|[^\s()"'\\]+)\s*\))([\s\S]*)$/i;
const cssVariableReference=/var\(/i;
const backgroundPositionAxes=['background-position-x','background-position-y'];
const shapeShorthands=new Map([
 ['overflow',['overflow-x','overflow-y']],
 ['inset',cssSides],
 ['margin',cssSides.map(side=>'margin-'+side)],
 ['padding',cssSides.map(side=>'padding-'+side)],
 ['border',['border-width','border-style','border-color']],
 ['font',['font-style','font-weight','font-size','line-height','font-family']],
 ['background',['image','color','position','size','repeat','attachment','origin','clip'].map(part=>'background-'+part).concat(backgroundPositionAxes)],
 ['background-position',['background-position',...backgroundPositionAxes]],
 ['animation',['name','duration','delay','timing-function','iteration-count','direction','fill-mode','play-state'].map(part=>'animation-'+part)]
]);
function imageBackgroundLayer(value,allowRadial=false){
 const match=shapeImageBackground.exec(value.trim())||gradientBackgroundLayer(value,allowRadial)||/^\s*(none)\s*()$/i.exec(value);
 if(!match)return null;
 let attachment='scroll',afterSlash=false;
 const position=[],size=[],repeat=[];
 for(const token of match[2].replace(/\//g,' / ').trim().toLowerCase().split(/\s+/)){
  if(!token)continue;
  if(token==='/'){if(afterSlash)return null;afterSlash=true;continue;}
  if(token==='fixed'||token==='scroll'){attachment=token;continue;}
  if(/^(?:no-repeat|repeat|repeat-x|repeat-y|space|round)$/.test(token)){repeat.push(token);continue;}
  (afterSlash?size:position).push(token);
 }
 const repeatValue=repeat.join(' ')||'repeat';
 if(!backgroundRepeatModes(repeatValue))return null;
 return {'background-image':match[1],'background-color':'transparent',
  'background-position':position.join(' ')||'0% 0%','background-size':size.join(' ')||'auto',
  'background-repeat':repeatValue,'background-attachment':attachment};
}
function gradientBackgroundLayer(value,allowRadial){
 const text=value.trim();
 if(!backgroundGradientImage(text,allowRadial))return null;
 let depth=0;
 for(const token of text.matchAll(cssTokens)){
  if(token[0]==='(')depth++;
  if(token[0]===')'&&--depth===0){
   const end=token.index+1;
   const image=text.slice(0,end);
   return backgroundGradientDefinition(image)?[text,image,text.slice(end)]:null;
  }
 }
 return null;
}
function imageBackgroundShorthand(value){
 const list=cssBackgroundList(value);
 if(!list)return null;
 if(list.length===1)return imageBackgroundLayer(list[0]);
 const layers=list.map(value=>imageBackgroundLayer(value,true));
 if(layers.some(layer=>!layer))return null;
 return Object.fromEntries(Object.keys(layers[0]).map(name=>[name,name==='background-color'?'transparent':
  layers.map(layer=>layer[name]).join(', ')]));
}
const fontShorthandSize='(?:px|rem|em|%|'+cssViewportUnit+')';
const fontShorthandFields=new RegExp('^((?:[^\\s/]+\\s+){0,2}?)(\\d*\\.?\\d+'+fontShorthandSize+
 '|0)(?:\\s*/\\s*(normal|\\d*\\.?\\d+'+fontShorthandSize+'?))?\\s+([\\s\\S]+)$','i');
function cssFontShorthand(value){
 if(value.length>MAX_FONT_LENGTH)return null;
 value=withoutCssComments(value).trim();
 const keyword=value.toLowerCase();
 if(['inherit','initial','unset'].includes(keyword))return Array(5).fill(keyword);
 // Keep the family list intact. Only the slash after the size introduces line height.
 const fields=fontShorthandFields.exec(value);
 if(!fields||!Number.isFinite(Number.parseFloat(fields[2]))||
    (fields[3]&&fields[3].toLowerCase()!=='normal'&&!Number.isFinite(Number.parseFloat(fields[3]))))return null;
 const prefix=fields[1].trim().toLowerCase().split(/\s+/).filter(Boolean);
 if(!parseFontSubset([...prefix,'1px',fields[4]].join(' ')))return null;
 const style=prefix.find(part=>part==='italic'||part==='oblique')||'normal';
 const weight=prefix.find(part=>/^(?:bold|bolder|lighter|[1-9]00)$/.test(part))||'400';
 return [style,weight,fields[2].toLowerCase(),fields[3]?.toLowerCase()||'normal',fields[4]];
}
function addShapeDeclaration(declarations,name,value,important){
  const longhands=shapeShorthands.get(name);
  if(longhands&&cssVariableReference.test(value)){
   // Cascade each constituent before expanding a shorthand that depends on custom properties.
   if(name==='animation')declarations.push([name,value,important]);
   const pending={name,value};
   for(const property of longhands)declarations.push([property,pending,important]);
  }else expandShapeDeclaration(declarations,name,value,important);
}
function expandShapeDeclaration(declarations,name,value,important){
  if(name==='overflow'){
   const [x,y=x,...extra]=value.trim().toLowerCase().split(/\s+/);
   if(!extra.length)declarations.push(['overflow-x',x,important],['overflow-y',y,important]);
  }else if(name==='inset'||name==='margin'||name==='padding'){
   const sides=value.split(/\s+/);
   if(sides.length>4)return;
   const longhands=shapeShorthands.get(name);
   for(let i=0;i<longhands.length;i++)declarations.push([longhands[i],sides[i]??sides[i%2]??sides[0],important]);
  }else if(name==='border'){
   const border=/^(\S+)(?:\s+(solid|none)\s+([\s\S]+))?$/i.exec(value);
   if(border){
    declarations.push(['border-width',border[1],important],['border-style',border[2]||'none',important],
      ['border-color',border[3]||'transparent',important]);
   }
  }else if(name==='font'){
   const expanded=cssFontShorthand(value);
   if(expanded)shapeShorthands.get(name).forEach((property,index)=>declarations.push([property,expanded[index],important]));
  }else if(name==='background'){
   const image=value.length<=8192&&imageBackgroundShorthand(value);
   if(image){
    for(const [key,entry] of Object.entries(image))expandShapeDeclaration(declarations,key,entry,important);
   }else{
    const solid=value.length<=256&&shapeColor(value);
    declarations.push(['background-image',solid?'none':value,important],['background-color',value,important]);
    const position=value.length<=1024?shapeRadialBackground.exec(value)?.[2]:undefined;
    expandShapeDeclaration(declarations,'background-position',position||'',important);
    for(const part of ['size','repeat','attachment'])declarations.push(['background-'+part,'',important]);
   }
   for(const part of ['origin','clip'])declarations.push(['background-'+part,'',important]);
  }else if(name==='background-position'){
   declarations.push([name,value,important]);
   const parts=cssBackgroundList(value)?.map(backgroundPositionParts);
   if(parts?.every(Boolean))for(const [axis,property] of backgroundPositionAxes.entries())
    declarations.push([property,parts.map(pair=>pair[axis]).join(', '),important]);
  }else if(name==='animation'){
   declarations.push([name,value,important]);
   const expanded=rasterAnimationShorthand(value);
   if(expanded)for(const [part,entry] of Object.entries(expanded))declarations.push(['animation-'+part,entry,important]);
  }else if(backgroundPositionAxes.includes(name)){
   const axis=backgroundPositionAxes.indexOf(name);
   // Explicit longhands can opt static CSS images into the raster compositor.
   if(cssVariableReference.test(value)||cssBackgroundList(value)?.every(part=>Number.isFinite(backgroundAxisOffset(part,0,axis))))
    declarations.push([name,value,important,true]);
  }else if(name==='background-repeat'){
   const list=cssBackgroundList(value),modes=list?.map(backgroundRepeatModes);
   if(modes?.every(Boolean)||cssVariableReference.test(value))
    declarations.push([name,value,important,!!modes&&(modes.length>1||usesExtendedBackgroundRepeat(value,modes[0]))]);
  }else declarations.push([name,value,important]);
}
function shapeDeclarations(text){
 const declarations=[];
 eachCssDeclaration(text,part=>{
  const match=/^\s*(--[a-z0-9_-]+|(?:-webkit-)?[a-z-]+)\s*:\s*([\s\S]*)$/i.exec(part);
  if(!match)return;
  const custom=customStyleName(match[1]);
  const name=custom?match[1]:match[1].toLowerCase().replace(/^-webkit-/,'');
  if(!custom&&!shapeProperties.test(name))return;
  const text=match[2].trim(),important=/\s*!important$/i.test(text);
  const value=text.replace(/\s*!important$/i,'');
  if(custom||value)addShapeDeclaration(declarations,name,value,important);
 });
 return declarations;
}
function cascadedShapes(element,rules,inline,pseudo=null,importantProperties=null){
 const used=Object.create(null),weights=Object.create(null);
 function apply(declarations,weight){
  for(const [name,value,important] of declarations){
   const rank=weight+(important?importantSpecificity:0);
   if(weights[name]===undefined||rank>=weights[name]){used[name]=value;weights[name]=rank;}
  }
 }
 for(const rule of rules)if(rule.pseudo===pseudo&&matchesShapeSelector(element,rule))apply(rule.declarations,rule.specificity);
 if(inline&&!pseudo)apply(inline,inlineSpecificity);
 if(importantProperties)for(const name of rasterAnimatedProperties)
  if(weights[name]>=importantSpecificity)importantProperties.add(name);
 return used;
}
const cssVariableTokens=/\/\*[\s\S]*?(?:\*\/|$)|"(?:\\[\s\S]|[^"\\])*"|'(?:\\[\s\S]|[^'\\])*'|\\[\s\S]|[-\w]+|[(),]/g;
function substituteStyleVariables(value,lookup,dependencies=false,depth=0){
 if(!cssVariableReference.test(value))return value;
 if(depth>=24||value.length>8192)return undefined;
 const tokens=[...value.matchAll(cssVariableTokens)];
 let result='',start=0,invalid=false;
 for(let i=0;i<tokens.length;i++){
  const token=tokens[i],open=tokens[i+1];
  if(token[0].toLowerCase()!=='var'||open?.[0]!=='('||open.index!==token.index+3)continue;
  let nesting=1,comma=-1,end=i+2;
  for(;end<tokens.length;end++){
   const next=tokens[end];
   if(next[0]==='(')nesting++;
   else if(next[0]===')'&&!--nesting)break;
   else if(next[0]===','&&nesting===1&&comma<0)comma=next.index;
  }
  if(end===tokens.length)return undefined;
  const close=tokens[end].index;
  const name=withoutCssComments(value.slice(open.index+1,comma<0?close:comma)).trim();
  if(!customStyleName(name))return undefined;
  let replacement=lookup(name);
  if(comma>=0&&(replacement===undefined||dependencies)){
   const fallback=substituteStyleVariables(value.slice(comma+1,close).trim(),lookup,dependencies,depth+1);
   replacement??=fallback;
  }
  if(replacement===undefined){
   if(!dependencies)return undefined;
   invalid=true;
  }
  result+=value.slice(start,token.index)+(replacement??'');
  if(result.length>8192)return undefined;
  start=close+1;i=end;
 }
 return !invalid&&result.length+value.length-start<=8192?result+value.slice(start):undefined;
}
function applyStyleVariables(inherited,style){
 const names=Object.keys(style).filter(customStyleName);
 if(!names.length)return;
 const resolved=Object.create(null),active=[],cyclic=new Set();
 function lookup(name){
  if(Object.hasOwn(resolved,name))return resolved[name];
  if(!Object.hasOwn(style,name))return inherited[name];
  const index=active.indexOf(name);
  if(index>=0){
   for(const member of active.slice(index))cyclic.add(member);
   return undefined;
  }
  if(active.length>=48)return undefined;
  active.push(name);
  const raw=style[name],keyword=raw.toLowerCase();
  const value=keyword==='inherit'||keyword==='unset'?inherited[name]:
   keyword==='initial'?undefined:substituteStyleVariables(raw,lookup,true);
  active.pop();
  return resolved[name]=cyclic.has(name)?undefined:value;
 }
 for(const name of names)lookup(name);
 Object.assign(inherited,resolved);
}
function styleVariables(element,rules,style,pseudo){
 const inherited=Object.create(null),ancestors=[];
 const customRules=rules.filter(rule=>rule.declarations.some(([name])=>customStyleName(name)));
 for(let node=element.__parent;node instanceof Element;node=node.__parent)ancestors.push(node);
 for(let i=ancestors.length-1;i>=0;i--){
  const node=ancestors[i];
  applyStyleVariables(inherited,cascadedShapes(node,customRules,computedInlineStyle(node)));
 }
 if(pseudo)applyStyleVariables(inherited,cascadedShapes(element,customRules,computedInlineStyle(element)));
 applyStyleVariables(inherited,style);
 return inherited;
}
function computedShapes(element,rules,inline,pseudo=null,includeVariables=false,importantProperties=null){
 const style=cascadedShapes(element,rules,inline,pseudo,importantProperties);
 const referenced=Object.keys(style).filter(name=>!customStyleName(name)&&usesStyleVariable(style[name]));
 if(!includeVariables&&!referenced.length)return style;
 const variables=styleVariables(element,rules,style,pseudo);
 const lookup=key=>variables[key],expanded=new Map();
 for(const name of referenced){
  const source=style[name];
  let value;
  if(typeof source==='string')value=substituteStyleVariables(source,lookup)?.trim();
  else{
   if(!expanded.has(source)){
    const replacement=substituteStyleVariables(source.value,lookup)?.trim();
    const declarations=[];
    if(replacement)expandShapeDeclaration(declarations,source.name,replacement,false);
    expanded.set(source,Object.fromEntries(declarations));
   }
   value=expanded.get(source)[name];
  }
  if(value===undefined)delete style[name];
  else style[name]=value;
 }
 return includeVariables?Object.assign(style,variables):style;
}
function usesStyleVariable(value){
 return typeof value==='string'?cssVariableReference.test(value):value!=null;
}
function resolveStyleValue(element,value){
 if(typeof value!=='string'||!cssVariableReference.test(value))return value;
 const rules=mountedStyles().all;
 const variables=styleVariables(element,rules,cascadedShapes(element,rules,computedInlineStyle(element)),null);
 return substituteStyleVariables(value,key=>variables[key])?.trim();
}
function styleCssName(name){
 return customStyleName(name)?name:name.replace(/[A-Z]/g,letter=>'-'+letter.toLowerCase()).replace(/^-?webkit-/,'');
}
const layoutStyleNames=new Set(['display','visibility','opacity','position','left','top','right','bottom',
 'width','height','min-width','min-height','max-width','max-height','overflow-x','overflow-y']);
const containsCssCalculation=value=>typeof value==='string'&&/\b(?:calc|min|max|clamp)\(/i.test(value);
const cssViewportDimension=new RegExp('[0-9]'+cssViewportUnit+'(?![a-z0-9_-])','i');
const usesRelativeBoxValue=value=>typeof value==='string'&&(containsCssCalculation(value)||cssViewportDimension.test(value));
const relativeBoxProperty=(name,value)=>layoutStyleNames.has(name)&&usesRelativeBoxValue(value);
function mountedStyles(){
 if(mountedStyleCache)return mountedStyleCache;
 const rules=[];
 const rasterAnimations=new Map(authoredRasterKeyframes);
 const usesEmbeddedRaster=([name,value])=>
  (name==='background-image'||customStyleName(name))&&cssEmbeddedText.test(typeof value==='string'?value:value.value);
 let remaining=128*1024,sheets=0,hasCssEmbedded=authoredStyleRules.some(rule=>rule.declarations.some(usesEmbeddedRaster));
 for(const element of descendants(documentRoot)){
  if(!(element instanceof LocalStyleElement))continue;
  const media=element.getAttribute('media'),type=element.getAttribute('type');
  if(!viewportStylesheet(media,type))continue;
  if(++sheets>32||!remaining||rules.length>=512)break;
  const parts=[];
  let length=0;
  for(const child of element.__childNodes)if(child.nodeType===3){
   length+=child.data.length;
   if(length>remaining)break;
   parts.push(child.data);
  }
  if(length>remaining)continue;
  remaining-=length;
  viewportCssBlocks(withoutCssComments(parts.join('')),(selector,text)=>{
   if(rasterKeyframes(selector,text,rasterAnimations)||rules.length>=512||selector.startsWith('@'))return;
   const declarations=shapeDeclarations(text);
   if(!declarations.length)return;
   hasCssEmbedded ||= declarations.some(usesEmbeddedRaster);
   for(const entry of shapeSelectorList(selector)){
    const parsed=shapeSelector(entry);
    if(parsed)rules.push({...parsed,declarations});
    if(rules.length>=512)break;
   }
  });
 }
 const liveRules=authoredStyleRules.filter(rule=>rule.live||rule.declarations.some(([name,value])=>
  relativeBoxProperty(name,value)||!customStyleName(name)&&usesStyleVariable(value)));
 const late=liveRules.length?rules.concat(liveRules):rules;
 const all=rules.length?authoredStyleRules.concat(rules):authoredStyleRules;
 const imageRule=rule=>!rule.pseudo&&rule.declarations.some(([name,value])=>
  name==='background-image'&&(/(?:^|,)\s*(?:url|linear-gradient|conic-gradient)\(/i.test(value)||
   usesStyleVariable(value)||value.includes(',')&&cssBackgroundList(value)?.length>1));
 const rasterImages=all.filter(imageRule);
 return mountedStyleCache={
  late,
  hasCssEmbedded,
  all,
  layout:late.filter(rule=>rule.declarations.some(([name])=>layoutStyleNames.has(name))),
  images:late.filter(imageRule),
  embeddedImages:rasterImages,
  rasterAnimations,
  rasterImages,
  stacking:all.some(rule=>!rule.pseudo&&rule.declarations.some(([name])=>name==='z-index')),
  rasterBackgroundRules:all.filter(rule=>!rule.pseudo&&rule.declarations.some(([name,value,,requiresRaster])=>
   requiresRaster||name==='background-repeat'&&usesStyleVariable(value)||
   name==='background-image'&&(usesStyleVariable(value)||/^\s*(?:linear|conic)-gradient\(/i.test(value)||
    value.includes(',')&&cssBackgroundList(value)?.length>1))),
  mediaEffects:all.filter(rule=>!rule.pseudo&&rule.declarations.some(([name])=>name==='transform'||name==='animation-name')),
 };
}
function resetComputedInline(style){
 const state=inlineStyleState.get(style);
 state?.modified.clear();
 state?.important.clear();
 if(state)state.reflected=state.loading=false;
}
function computedInlineStyle(element){
 const text=element.__attributes?.style;
 const inline=text?shapeDeclarations(withoutCssComments(text)):[];
 const state=inlineStyleState.get(element.style);
 if(!state?.modified.size)return inline;
 const overridden=new Set(),updates=new Map();
 for(const key of state.modified){
  const name=styleCssName(key);
  const affected=[];
  addShapeDeclaration(affected,name,'initial',false);
  for(const [property] of affected){
   overridden.add(property);
   updates.delete(property);
  }
  const value=element.style[key];
  if(value==null||value==='')continue;
  const declarations=[];
  addShapeDeclaration(declarations,name,String(value).trim(),state.important.has(key));
  for(const declaration of declarations)updates.set(declaration[0],declaration);
 }
 return inline.filter(([name])=>!overridden.has(name)).concat([...updates.values()]);
}
const computedStyleDefaults=Object.freeze({
 'align-items':'normal','align-self':'auto','background-attachment':'scroll','background-clip':'border-box',
 'background-color':'transparent','background-image':'none','background-origin':'padding-box',
 'background-position':'0% 0%','background-position-x':'0%','background-position-y':'0%',
 'background-repeat':'repeat','background-size':'auto','border-radius':'0px',
 'box-shadow':'none','box-sizing':'content-box',bottom:'auto',color:'black',content:'normal',
 display:'inline',filter:'none','font-family':'serif','font-size':'16px','font-style':'normal','font-weight':'400',
 height:'auto','image-rendering':'auto',isolation:'auto','justify-content':'normal',left:'auto','line-height':'normal',
 'margin-top':'0px','margin-right':'0px','margin-bottom':'0px','margin-left':'0px','mask-image':'none',
 'max-height':'none','max-width':'none','min-height':'0px','min-width':'0px','mix-blend-mode':'normal',
 'object-fit':'fill',opacity:'1','overflow-x':'visible','overflow-y':'visible','padding-top':'0px',
 'padding-right':'0px','padding-bottom':'0px','padding-left':'0px','pointer-events':'auto',position:'static',
 right:'auto',top:'auto',transform:'none',visibility:'visible',width:'auto','z-index':'auto',zoom:'1'
});
const computedInherited=new Set(['color','font-family','font-size','font-style','font-weight','line-height','text-align','white-space',
 'visibility','pointer-events','image-rendering']);
// CSS Color 4 named sRGB colors and their spelling aliases.
const cssNamedColors={
 aliceblue:'#f0f8ff',
 antiquewhite:'#faebd7',
 aqua:'#00ffff',
 aquamarine:'#7fffd4',
 azure:'#f0ffff',
 beige:'#f5f5dc',
 bisque:'#ffe4c4',
 black:'#000000',
 blanchedalmond:'#ffebcd',
 blue:'#0000ff',
 blueviolet:'#8a2be2',
 brown:'#a52a2a',
 burlywood:'#deb887',
 cadetblue:'#5f9ea0',
 chartreuse:'#7fff00',
 chocolate:'#d2691e',
 coral:'#ff7f50',
 cornflowerblue:'#6495ed',
 cornsilk:'#fff8dc',
 crimson:'#dc143c',
 cyan:'#00ffff',
 darkblue:'#00008b',
 darkcyan:'#008b8b',
 darkgoldenrod:'#b8860b',
 darkgray:'#a9a9a9',
 darkgreen:'#006400',
 darkgrey:'#a9a9a9',
 darkkhaki:'#bdb76b',
 darkmagenta:'#8b008b',
 darkolivegreen:'#556b2f',
 darkorange:'#ff8c00',
 darkorchid:'#9932cc',
 darkred:'#8b0000',
 darksalmon:'#e9967a',
 darkseagreen:'#8fbc8f',
 darkslateblue:'#483d8b',
 darkslategray:'#2f4f4f',
 darkslategrey:'#2f4f4f',
 darkturquoise:'#00ced1',
 darkviolet:'#9400d3',
 deeppink:'#ff1493',
 deepskyblue:'#00bfff',
 dimgray:'#696969',
 dimgrey:'#696969',
 dodgerblue:'#1e90ff',
 firebrick:'#b22222',
 floralwhite:'#fffaf0',
 forestgreen:'#228b22',
 fuchsia:'#ff00ff',
 gainsboro:'#dcdcdc',
 ghostwhite:'#f8f8ff',
 gold:'#ffd700',
 goldenrod:'#daa520',
 gray:'#808080',
 green:'#008000',
 greenyellow:'#adff2f',
 grey:'#808080',
 honeydew:'#f0fff0',
 hotpink:'#ff69b4',
 indianred:'#cd5c5c',
 indigo:'#4b0082',
 ivory:'#fffff0',
 khaki:'#f0e68c',
 lavender:'#e6e6fa',
 lavenderblush:'#fff0f5',
 lawngreen:'#7cfc00',
 lemonchiffon:'#fffacd',
 lightblue:'#add8e6',
 lightcoral:'#f08080',
 lightcyan:'#e0ffff',
 lightgoldenrodyellow:'#fafad2',
 lightgray:'#d3d3d3',
 lightgreen:'#90ee90',
 lightgrey:'#d3d3d3',
 lightpink:'#ffb6c1',
 lightsalmon:'#ffa07a',
 lightseagreen:'#20b2aa',
 lightskyblue:'#87cefa',
 lightslategray:'#778899',
 lightslategrey:'#778899',
 lightsteelblue:'#b0c4de',
 lightyellow:'#ffffe0',
 lime:'#00ff00',
 limegreen:'#32cd32',
 linen:'#faf0e6',
 magenta:'#ff00ff',
 maroon:'#800000',
 mediumaquamarine:'#66cdaa',
 mediumblue:'#0000cd',
 mediumorchid:'#ba55d3',
 mediumpurple:'#9370db',
 mediumseagreen:'#3cb371',
 mediumslateblue:'#7b68ee',
 mediumspringgreen:'#00fa9a',
 mediumturquoise:'#48d1cc',
 mediumvioletred:'#c71585',
 midnightblue:'#191970',
 mintcream:'#f5fffa',
 mistyrose:'#ffe4e1',
 moccasin:'#ffe4b5',
 navajowhite:'#ffdead',
 navy:'#000080',
 oldlace:'#fdf5e6',
 olive:'#808000',
 olivedrab:'#6b8e23',
 orange:'#ffa500',
 orangered:'#ff4500',
 orchid:'#da70d6',
 palegoldenrod:'#eee8aa',
 palegreen:'#98fb98',
 paleturquoise:'#afeeee',
 palevioletred:'#db7093',
 papayawhip:'#ffefd5',
 peachpuff:'#ffdab9',
 peru:'#cd853f',
 pink:'#ffc0cb',
 plum:'#dda0dd',
 powderblue:'#b0e0e6',
 purple:'#800080',
 rebeccapurple:'#663399',
 red:'#ff0000',
 rosybrown:'#bc8f8f',
 royalblue:'#4169e1',
 saddlebrown:'#8b4513',
 salmon:'#fa8072',
 sandybrown:'#f4a460',
 seagreen:'#2e8b57',
 seashell:'#fff5ee',
 sienna:'#a0522d',
 silver:'#c0c0c0',
 skyblue:'#87ceeb',
 slateblue:'#6a5acd',
 slategray:'#708090',
 slategrey:'#708090',
 snow:'#fffafa',
 springgreen:'#00ff7f',
 steelblue:'#4682b4',
 tan:'#d2b48c',
 teal:'#008080',
 thistle:'#d8bfd8',
 tomato:'#ff6347',
 turquoise:'#40e0d0',
 violet:'#ee82ee',
 wheat:'#f5deb3',
 white:'#ffffff',
 whitesmoke:'#f5f5f5',
 yellow:'#ffff00',
 yellowgreen:'#9acd32',
};
function namedCssColor(value){
 if(typeof value!=='string')return;
 const name=value.trim().toLowerCase();
 return name==='transparent'?'#00000000':Object.hasOwn(cssNamedColors,name)?cssNamedColors[name]:undefined;
}
function nativePaintColor(value){
 const color=shapeColor(value);
 return color?serializePaintColor(color,value.trim().toLowerCase()):value;
}
function serializePaintColor([red,green,blue,alpha],source){
 if(source==='transparent')return source;
 if(alpha===1)return '#'+[red,green,blue].map(channel=>channel.toString(16).padStart(2,'0')).join('');
 return `rgba(${red},${green},${blue},${alpha})`;
}
function computedConnected(element){
 for(let node=element,remaining=domNodeLimit;node&&remaining--;node=node.parentNode)
  if(node===documentRoot)return true;
 return false;
}
function defaultDisplay(element){
 if(element.hidden||/^(?:HEAD|STYLE|SCRIPT|LINK|META|TITLE|TEMPLATE)$/.test(element.tagName))return 'none';
 if(/^(?:HTML|BODY|DIV|P|SECTION|MAIN|ASIDE|NAV|ARTICLE|HEADER|FOOTER|FORM|UL|OL|H[1-6])$/.test(element.tagName))return 'block';
 return element.tagName==='LI'?'list-item':'inline';
}
const fontLengthToken=new RegExp('^('+cssNumber+')(px|em|rem|%|'+cssViewportUnit+')$','i');
const initialFontSize=16;
function relativeFontLength(value,local,root){
 const text=value?.trim().toLowerCase();
 if(text==='0')return 0;
 const match=fontLengthToken.exec(text??'');
 if(!match)return NaN;
 const amount=Number(match[1]);
 if(!(amount>=0&&Number.isFinite(amount)))return NaN;
 const unit=match[2];
 const pixels=unit==='em'?amount*local:unit==='rem'?amount*root:
  unit==='%'?amount*local/100:unit==='px'?amount:amount*viewportUnitScale(unit);
 return Math.min(pixels,32768);
}
function computedFontSize(element,pseudo,style,rules){
 const own=style['font-size'];
 const absolute=relativeFontLength(own,NaN,NaN);
 if(Number.isFinite(absolute))return absolute;
 // Resolve from the root without recursing through a long chain of relative
 // values. A rem on the root itself starts from the initial font size.
 const sizes=[own];
 for(let node=pseudo?element:element.parentElement;node&&sizes.length<domNodeLimit;node=node.parentElement)
  sizes.push(computedShapes(node,rules,computedInlineStyle(node))['font-size']);
 let size=initialFontSize,root=initialFontSize;
 for(let index=sizes.length-1;index>=0;index--){
  const value=sizes[index];
  const length=relativeFontLength(value,size,root);
  if(Number.isFinite(length))size=length;
  else if(value?.trim().toLowerCase()==='initial')size=initialFontSize;
  if(index===sizes.length-1)root=size;
 }
 return size;
}
function cssFontPixels(size){return Number(size.toFixed(6))+'px';}
function computedValue(element,pseudo,name,style,rules){
 const value=style[name];
 const keyword=value?.trim().toLowerCase();
 if(keyword==='inherit'||(computedInherited.has(name)&&
    (!keyword||keyword==='unset'||(name==='color'&&keyword==='currentcolor')))){
  let node=pseudo?element:element.parentElement;
  for(let remaining=domNodeLimit;node&&remaining--;node=node.parentElement){
   const parent=computedShapes(node,rules,computedInlineStyle(node));
   const current=parent[name]?.trim().toLowerCase();
   if(current==='inherit'||computedInherited.has(name)&&
      (!current||current==='unset'||(name==='color'&&current==='currentcolor')))continue;
   return serializeComputedValue(node,null,name,parent[name],current,rules,parent);
  }
  return serializeComputedValue(element,pseudo,name,undefined,undefined,rules,style);
 }
 return serializeComputedValue(element,pseudo,name,value,keyword,rules,style);
}
function serializeComputedValue(element,pseudo,name,value,keyword,rules,style){
 if(!keyword||keyword==='initial'||keyword==='unset'){
  value=name==='display'&&!pseudo&&!keyword?defaultDisplay(element):computedStyleDefaults[name];
  keyword=value?.toLowerCase();
 }
 if(name==='font-size')return cssFontPixels(computedFontSize(element,pseudo,style,rules));
 if(name==='line-height'){
  let length=relativeFontLength(value,NaN,NaN);
  const unit=fontLengthToken.exec(value??'')?.[2].toLowerCase();
  if(unit==='rem'||unit==='em'||unit==='%'){
   const local=computedFontSize(element,pseudo,style,rules);
   const root=unit==='rem'?computedFontSize(documentElement,null,
    computedShapes(documentElement,rules,computedInlineStyle(documentElement)),rules):local;
   length=relativeFontLength(value,local,root);
  }
  if(Number.isFinite(length)&&value.trim()!=='0')return cssFontPixels(length);
 }
 if(name==='opacity'){
  const matched=/^([+-]?(?:[\d.]+)(?:e[+-]?\d+)?)(%)?$/i.exec(value??'');
  const number=matched?Number(matched[1])/(matched[2]?100:1):NaN;
  return String(Number.isFinite(number)?Math.min(1,Math.max(0,number)):1);
 }
 if(name==='color'||name==='background-color'||name==='border-color'){
  if(keyword==='currentcolor'&&name!=='color')return computedValue(element,pseudo,'color',style,rules);
  const rgba=shapeColor(value);
  if(rgba){
   const [r,g,b,a]=rgba;
   return a===1?`rgb(${r}, ${g}, ${b})`:`rgba(${r}, ${g}, ${b}, ${Number(a.toFixed(3))})`;
  }
  if(name==='background-color'&&(!value||value.includes('(')))return 'rgba(0, 0, 0, 0)';
 }
 if(name==='background-image'&&keyword!=='none'&&!value?.includes('('))return 'none';
 return value??'';
}
globalThis.getComputedStyle=function(element,pseudoElement=null){
 if(!(element instanceof Element))throw new TypeError('Expected an Element');
 const selector=String(pseudoElement??'').toLowerCase();
 const pseudo=/^::?(before|after)$/.exec(selector)?.[1]??null;
 const supported=!selector.startsWith(':')||pseudo!==null;
 const empty=Object.freeze(Object.create(null));
 const snapshot=()=>{
  if(!supported||!computedConnected(element))return {values:empty,rules:[]};
  const rules=mountedStyles().all;
  return {values:computedShapes(element,rules,pseudo?null:computedInlineStyle(element),pseudo,true),rules};
 };
 const names=values=>values===empty?[]:[...new Set([...Object.keys(computedStyleDefaults),...Object.keys(values)])].sort();
 const read=name=>{
  const {values,rules}=snapshot();
  if(values===empty)return '';
  return customStyleName(name)?values[name]??'':computedValue(element,pseudo,name,values,rules);
 };
 const propertyName=name=>styleCssName(stylePropertyKey(name));
 const readonly=()=>{throw Object.assign(new Error('Computed style is read-only'),{name:'NoModificationAllowedError'});};
 const view={
  get cssText(){return '';},
  get parentRule(){return null;},
  get length(){return names(snapshot().values).length;},
  item(index){return names(snapshot().values)[Number(index)]??'';},
  getPropertyValue(name){return read(propertyName(name));},
  getPropertyPriority(){return '';},setProperty:readonly,removeProperty:readonly,
 };
 return new Proxy(view,{
  get(target,key,receiver){
   if(typeof key!=='string'||Reflect.has(target,key))return Reflect.get(target,key,receiver);
   if(/^(?:0|[1-9][0-9]*)$/.test(key))return target.item(key)||undefined;
   const name=propertyName(key);
   if(customStyleName(name)||shapeProperties.test(name))return read(name);
   return undefined;
  },
  set:readonly,defineProperty:readonly,deleteProperty:readonly,
 });
};
function lateLayerStyle(element){
 const sheets=mountedStyles();
 if(layerStyleCache?.has(element))return layerStyleCache.get(element);
 const modified=inlineStyleState.get(element.style)?.modified;
 const relativeInline=usesRelativeBoxValue(element.__attributes?.style)||
  modified&&[...modified].some(name=>relativeBoxProperty(styleCssName(name),element.style[name]));
 if(!sheets.late.length&&!relativeInline)return null;
 const matched=relativeInline||sheets.late.some(rule=>!rule.pseudo&&matchesShapeSelector(element,rule));
 const style=matched?computedShapes(element,sheets.all,computedInlineStyle(element)):null;
 layerStyleCache?.set(element,style);
 return style;
}
function hasLateAncestor(element){
 const rules=mountedStyles().layout;
 if(!rules.length)return false;
 for(let parent=element.parentElement;parent;parent=parent.parentElement)
  if(rules.some(rule=>!rule.pseudo&&matchesShapeSelector(parent,rule)))return true;
 return false;
}
const shapeLength=new RegExp('^('+cssNumber+')(px|%|'+cssViewportUnit+')?$','i');
const calcLengthToken=new RegExp('([+-]?(?:[0-9]*\\.[0-9]+|[0-9]+)(?:e[+-]?[0-9]+)?)(px|%|'+cssViewportUnit+')?','iy');
const cssMathFunction=/(calc|min|max|clamp)\(/iy;
const calcWhitespace=/[\t\n\f\r ]/;
function calculatedLength(text,relative,viewportUnits){
 if(text.length>512)return NaN;
 text=text.trim().toLowerCase();
 let cursor=0,terms=0;
 if(!/^(?:calc|min|max|clamp)\(/.test(text))return NaN;
 function skipSpace(){while(calcWhitespace.test(text[cursor]))cursor++;}
 function comparison(name,depth){
  const args=[];
  while(true){
   skipSpace();
   let value;
   if(name==='clamp'&&(args.length===0||args.length===2)&&text.startsWith('none',cursor)){
    cursor+=4;
    if(++terms>32)return null;
    skipSpace();
    value=null;
   }else{
    value=sum(depth);
    if(!value)return null;
   }
   args.push(value);
   if(text[cursor]!==',')break;
   if(name==='clamp'&&args.length===3)return null;
   cursor++;
  }
  if(text[cursor]!==')'||(name==='clamp'&&args.length!==3))return null;
  cursor++;
  const numbers=args.filter(value=>value!==null),length=numbers[0].length;
  if(numbers.some(value=>value.length!==length))return null;
  if(name==='clamp'){
   return {value:Math.max(args[0]?.value??-Infinity,Math.min(args[1].value,args[2]?.value??Infinity)),length};
  }
  return {value:Math[name](...numbers.map(value=>value.value)),length};
 }
 function atom(depth){
  if(depth>16)return null;
  skipSpace();
  cssMathFunction.lastIndex=cursor;
  const fn=cssMathFunction.exec(text);
  if(fn||text[cursor]==='('){
   cursor=fn?cssMathFunction.lastIndex:cursor+1;
   if(fn&&fn[1]!=='calc')return comparison(fn[1],depth+1);
   const value=sum(depth+1);
   if(text[cursor]!==')')return null;
   cursor++;
   return value;
  }
  calcLengthToken.lastIndex=cursor;
  const token=calcLengthToken.exec(text);
  if(!token||++terms>32)return null;
  cursor=calcLengthToken.lastIndex;
  const unit=token[2];
  const scale=cssLengthScale(unit,relative,viewportUnits);
  const value=Number(token[1])*scale;
  return Number.isFinite(value)?{value,length:!!unit}:null;
 }
 function product(depth){
  let left=atom(depth);
  while(left){
   skipSpace();
   const op=text[cursor];
   if(op!=='*'&&op!=='/')break;
   cursor++;
   const right=atom(depth);
   if(!right||(op==='*'?left.length&&right.length:right.length||right.value===0))return null;
   const value=op==='*'?left.value*right.value:left.value/right.value;
   left=Number.isFinite(value)?{value,length:left.length||right.length}:null;
  }
  return left;
 }
 function sum(depth){
  let left=product(depth);
  while(left){
   const op=text[cursor];
   if(op!=='+'&&op!=='-')break;
   if(!calcWhitespace.test(text[cursor-1])||!calcWhitespace.test(text[cursor+1]))return null;
   cursor++;
   const right=product(depth);
   if(!right||left.length!==right.length)return null;
   const value=op==='+'?left.value+right.value:left.value-right.value;
   left=Number.isFinite(value)?{value,length:left.length}:null;
  }
  return left;
 }
 const result=atom(0);
 return result?.length&&cursor===text.length?result.value:NaN;
}
function cssLengthScale(unit,relative,viewportUnits){
 if(unit===undefined||unit==='px')return 1;
 if(unit==='%')return relative/100;
 return viewportUnits?viewportUnitScale(unit):NaN;
}
function cssLength(text,relative,fallback=NaN,viewportUnits=false){
 text=String(text);
 const m=shapeLength.exec(text);
 if(!m){
  const value=calculatedLength(text,relative,viewportUnits);
  return Number.isFinite(value)&&Math.abs(value)<=32768?value:fallback;
 }
 if(!m[2]&&+m[1]!==0)return fallback;
 const value=+m[1]*cssLengthScale(m[2]?.toLowerCase(),relative,viewportUnits);
 return Number.isFinite(value)&&Math.abs(value)<=32768?value:fallback;
}
function colorComponent(text,scale,allowNone){
 if(allowNone&&text==='none')return 0;
 const percentage=text.endsWith('%');
 const number=percentage?text.slice(0,-1):text;
 if(!numericCss.test(number))return NaN;
 const value=Number(number);
 return percentage?value/100*scale:value;
}
function functionalColor(text){
 const match=/^(rgba?|hsla?)\(([^()]+)\)$/.exec(text);
 if(!match)return null;
 const body=match[2],legacy=body.includes(',');
 const parts=body.split(legacy?',':'/').map(part=>part.trim());
 if(legacy?(parts.length!==3&&parts.length!==4):parts.length>2)return null;
 const channels=legacy?parts.slice(0,3):parts[0].split(/\s+/);
 if(channels.length!==3)return null;
 const alphaText=parts[legacy?3:1];
 const alpha=alphaText===undefined?1:colorComponent(alphaText,1,!legacy);
 if(!Number.isFinite(alpha))return null;
 const clamp=value=>Math.max(0,Math.min(1,value));
 if(match[1].startsWith('rgb')){
  if(legacy&&channels.some(channel=>channel.endsWith('%')!==channels[0].endsWith('%')))return null;
  const rgb=channels.map(channel=>colorComponent(channel,255,!legacy));
  if(rgb.some(channel=>!Number.isFinite(channel)))return null;
  return [...rgb.map(channel=>Math.round(Math.min(255,Math.max(0,channel)))),clamp(alpha)];
 }
 const [h,s,l]=channels;
 if(legacy&&(!s.endsWith('%')||!l.endsWith('%')))return null;
 const hue=!legacy&&h==='none'?0:numericCss.test(h)?Number(h)/360:gradientTurns(h);
 const saturation=colorComponent(s,100,!legacy)/100, lightness=colorComponent(l,100,!legacy)/100;
 if(![hue,saturation,lightness].every(Number.isFinite))return null;
 const turns=(hue%1+1)%1;
 const light=clamp(lightness), amplitude=clamp(saturation)*Math.min(light,1-light);
 const rgb=[0,8,4].map(offset=>{
  const phase=(offset+turns*12)%12;
  return Math.round(255*(light-amplitude*Math.max(-1,Math.min(phase-3,9-phase,1))));
 });
 return [...rgb,clamp(alpha)];
}
function shapeColor(text){
 if(typeof text!=='string')return null;
 text=text.trim();
 text=namedCssColor(text)??text;
 const hex=/^#([a-f0-9]{3}|[a-f0-9]{4}|[a-f0-9]{6}|[a-f0-9]{8})$/i.exec(text);
 if(hex){
  const pairs=hex[1].length<=4?Array.from(hex[1],x=>x+x):hex[1].match(/../g);
  const [r,g,b,a=255]=pairs.map(x=>parseInt(x,16));
  return [r,g,b,a/255];
 }
 return functionalColor(text.toLowerCase());
}
// Commas inside CSS functions are not gradient stop separators.
function cssCommaList(text){
 const parts=[];let depth=0,start=0,quote='';
 for(let i=0;i<text.length;i++){
  const token=text[i];
  if(token==='\\'){i++;continue;}
  if(quote){if(token===quote)quote='';continue;}
  if(token==='"'||token==="'"){quote=token;continue;}
  if(token==='(')depth++;
  if(token===')')depth--;
  if(token===','&&!depth){parts.push(text.slice(start,i).trim());start=i+1;}
 }
 parts.push(text.slice(start).trim());
 return parts;
}
function cssBackgroundList(value){
 if(typeof value!=='string'||value.length>65536)return null;
 const parts=value.includes(',')?cssCommaList(value):[value.trim()];
 return parts.length<=8&&(parts.length===1||parts.every(Boolean))?parts:null;
}
function backgroundValueAt(value,index){
 const list=cssBackgroundList(value);
 return list?.[index%list.length];
}
const numericCss=new RegExp('^'+cssNumber+'$','i');
function colorStop(text,at){
 const m=/^([\s\S]+?)\s+([^\s]+)$/.exec(text||'');
 if(!m||at&&!(at==='0%'&&m[2]==='0'||m[2]===at))return null;
 return shapeColor(m[1]);
}
function bodyGradient(text){
 if(typeof text!=='string'||text.length>512)return null;
 const match=/^radial-gradient\(([\s\S]+)\)$/i.exec(text);
 if(!match)return null;
 const [geometry,a,b,...more]=cssCommaList(match[1]);
 if(more.length||!/^ellipse(?:\s+farthest-corner)?\s+at\s+(?:bottom|center\s+bottom)$/i.test(geometry))return null;
 const first=colorStop(a,'0%'),last=colorStop(b,'100%');
 return first&&last&&first[3]===1&&last[3]===1?[...first.slice(0,3),...last.slice(0,3)]:null;
}
function backgroundGradientDefinition(text){
 if(text.length>4096)return null;
 const match=/^(linear|radial|conic)-gradient\(([\s\S]+)\)$/i.exec(text);
 if(!match)return null;
 const entries=cssCommaList(match[2]);
 const opening=entries[0].toLowerCase();
 const type=match[1].toLowerCase();
 const geometry=type==='linear'?linearBackgroundGeometry(opening):
  type==='radial'?radialBackgroundGeometry(opening):conicBackgroundGeometry(opening);
 if(!geometry)return null;
 if(geometry.explicit)entries.shift();
 const stops=backgroundGradientStops(entries,type==='conic');
 return stops?{type,...geometry,stops}:null;
}
function gradientTurns(text){
 const match=/^(.+?)(deg|grad|rad|turn)$/i.exec(text);
 if(match&&numericCss.test(match[1])){
  return +match[1]/({deg:360,grad:400,rad:2*Math.PI,turn:1})[match[2].toLowerCase()];
 }
 return numericCss.test(text)&&+text===0?0:NaN;
}
function linearBackgroundGeometry(opening){
 let direction=[0,1,false];
 let explicit=false;
 const radians=gradientTurns(opening)*2*Math.PI;
 if(Number.isFinite(radians)){
  direction=[Math.sin(radians),-Math.cos(radians),false];
  explicit=true;
 }else if(opening.startsWith('to ')){
  const sides=opening.slice(3).trim().split(/\s+/);
  const x=sides.includes('right')?1:sides.includes('left')?-1:0;
  const y=sides.includes('bottom')?1:sides.includes('top')?-1:0;
  if(sides.length!==Math.abs(x)+Math.abs(y))return null;
  direction=[x,y,!!(x&&y)];
  explicit=true;
 }
 return {direction,explicit};
}
function radialBackgroundGeometry(opening){
 const [shapeText,position,...extra]=(opening.startsWith('at ')?' '+opening:opening).split(/\s+at\s+/);
 if(extra.length)return null;
 const tokens=shapeText.trim().split(/\s+/).filter(Boolean);
 const index=tokens.findIndex(token=>token==='circle'||token==='ellipse');
 const shape=index<0?undefined:tokens.splice(index,1)[0];
 const extent=/^(?:closest|farthest)-(?:side|corner)$/.test(tokens[0]??'')?tokens.shift():undefined;
 const lengths=tokens.length>=1&&tokens.length<=2&&tokens.every(token=>cssLength(token,100)>0);
 const explicit=shape!==undefined||extent!==undefined||position!==undefined||lengths;
 const center=backgroundPositionParts(position??'center');
 if(!center)return null;
 if(!explicit)return {shape:'ellipse',center,extent:'farthest-corner',explicit:false};
 if(lengths&&!extent){
  const circle=tokens.length===1;
  if(shape==='circle'&&!circle||shape==='ellipse'&&circle||circle&&tokens[0].endsWith('%'))return null;
  return {shape:circle?'circle':'ellipse',center,radii:tokens,explicit:true};
 }
 if(tokens.length)return null;
 return {shape:shape??'ellipse',center,extent:extent??'farthest-corner',explicit:true};
}
function conicBackgroundGeometry(opening){
 const explicit=/^(?:from|at)\s+/.test(opening);
 let radians=0,position='center';
 if(explicit){
  const match=/^(?:from\s+(\S+)(?:\s+|$))?(?:at\s+(.+))?$/.exec(opening);
  if(!match)return null;
  if(match[1]!==undefined)radians=gradientTurns(match[1])*2*Math.PI;
  if(match[2]!==undefined)position=match[2];
 }
 const center=backgroundPositionParts(position);
 return Number.isFinite(radians)&&center?{radians,center,explicit}:null;
}
function angularGradientStop(value){
 if(value.endsWith('%')&&numericCss.test(value.slice(0,-1)))return +value.slice(0,-1)/100;
 return gradientTurns(value);
}
function backgroundGradientStops(entries,angular=false){
 if(entries.length<2||entries.length>8)return null;
 const stops=[];
 for(const entry of entries){
  const match=/^(#[0-9a-f]+|[a-z]+(?:\([^()]*\))?)(?:\s+([\s\S]+))?$/i.exec(entry);
  if(!match)return null;
  const color=shapeColor(match[1]);
  if(!color)return null;
  let positions=match[2]?.trim().toLowerCase().split(/\s+/)??[null];
  if(positions.length>2)return null;
  if(angular)positions=positions.map(position=>position===null?position:angularGradientStop(position));
  if(positions.some(position=>position!==null&&!Number.isFinite(angular?position:cssLength(position,100))))return null;
  for(const position of positions)stops.push([position,...color.slice(0,3),Math.round(color[3]*255)]);
 }
 return stops;
}
function positionedGradientStops(entries,length){
 const stops=entries.map(([position,...color],index)=>[
  position!==null?(typeof position==='number'?position:cssLength(position,length)/length):
   index===0?0:index===entries.length-1?1:null,...color]);
 let previous=-Infinity;
 for(const stop of stops){
  if(stop[0]===null)continue;
  if(!Number.isFinite(stop[0]))return null;
  previous=stop[0]=Math.max(previous,stop[0]);
 }
 for(let index=1;index<stops.length-1;index++){
  if(stops[index][0]!==null)continue;
  let end=index+1;
  while(stops[end][0]===null)end++;
  const start=index-1,low=stops[start][0],high=stops[end][0];
  for(;index<end;index++)stops[index][0]=low+(high-low)*(index-start)/(end-start);
 }
 return stops;
}
function gradientColorBetween(left,right,position){
 const t=(position-left[0])/(right[0]-left[0]);
 const a=left[4]*(1-t),b=right[4]*t,alpha=a+b;
 const color=left.slice(1,4).map((value,axis)=>alpha?Math.round((value*a+right[axis+1]*b)/alpha):0);
 return [position,...color,Math.round(alpha)];
}
function gradientColorAt(stops,position){
 const index=stops.findIndex(stop=>stop[0]>position);
 if(index<=0)return [position,...(index===0?stops[0]:stops.at(-1)).slice(1)];
 return gradientColorBetween(stops[index-1],stops[index],position);
}
function linearBackgroundPaint(gradient,x,y,width,height){
 const [directionX,directionY,corner]=gradient.direction;
 let dx=corner?directionX*height:directionX,dy=corner?directionY*width:directionY;
 const norm=Math.hypot(dx,dy);
 dx/=norm;dy/=norm;
 const length=Math.abs(dx)*width+Math.abs(dy)*height;
 const stops=positionedGradientStops(gradient.stops,length);
 if(!stops)return null;
 const low=Math.min(0,stops[0][0]),high=Math.max(1,stops.at(-1)[0]);
 for(const stop of stops)stop[0]=(stop[0]-low)/(high-low);
 const centerX=x+width/2,centerY=y+height/2;
 const start=length*(low-.5),end=length*(high-.5);
 return [[centerX+dx*start,centerY+dy*start,centerX+dx*end,centerY+dy*end],stops];
}
function radialBackgroundPaint(gradient,x,y,width,height){
 const [cx,cy]=gradient.center.map((value,axis)=>backgroundAxisOffset(value,axis===0?width:height,axis));
 let rx,ry;
 if(gradient.radii){
  rx=cssLength(gradient.radii[0],width);
  ry=gradient.shape==='circle'?rx:cssLength(gradient.radii[1],height);
 }else{
  const choose=gradient.extent.startsWith('closest')?Math.min:Math.max;
  rx=choose(Math.abs(cx),Math.abs(width-cx));
  ry=choose(Math.abs(cy),Math.abs(height-cy));
  const corner=gradient.extent.endsWith('corner');
  if(gradient.shape==='circle')rx=ry=corner?Math.hypot(rx,ry):choose(rx,ry);
  else if(corner){rx*=Math.SQRT2;ry*=Math.SQRT2;}
 }
 if(![cx,cy,rx,ry].every(Number.isFinite)||rx<1/1024||ry<1/1024)return null;
 const stops=positionedGradientStops(gradient.stops,rx);
 if(!stops)return null;
 const positive=stops.findIndex(stop=>stop[0]>=0);
 if(positive<0){
  const color=stops.at(-1).slice(1);
  stops.splice(0,stops.length,[0,...color],[1,...color]);
 }else if(positive>0){
  stops.splice(0,positive,gradientColorBetween(stops[positive-1],stops[positive],0));
 }
 const radius=Math.max(1,stops.at(-1)[0]);
 for(const stop of stops)stop[0]/=radius;
 return {paint:[[0,0,0,0,0,radius],stops],center:[x+cx,y+cy],radii:[rx,ry]};
}
function conicBackgroundPaint(gradient,x,y,width,height){
 const [cx,cy]=gradient.center.map((value,axis)=>backgroundAxisOffset(value,axis===0?width:height,axis));
 if(!Number.isFinite(cx)||!Number.isFinite(cy))return null;
 const ordered=positionedGradientStops(gradient.stops,1);
 if(!ordered)return null;
 const stops=ordered.filter(stop=>stop[0]>=0&&stop[0]<=1);
 if(stops[0]?.[0]!==0&&ordered[0][0]<0)stops.unshift(gradientColorAt(ordered,0));
 if(stops.at(-1)?.[0]!==1&&ordered.at(-1)[0]>1)stops.push(gradientColorAt(ordered,1));
 if(stops.length===1){
  const offset=stops[0][0];
  if(offset===0)stops.push([1,...stops[0].slice(1)]);
  else stops.unshift([0,...stops[0].slice(1)]);
 }
 const angle=(gradient.radians%(2*Math.PI))-Math.PI/2;
 return [[x+cx,y+cy,angle],stops];
}
const radialStop=new RegExp('^([\\s\\S]+?)\\s+('+cssNumber+')%$','i');
function shapeRadial(style){
 const image=style['background-image'];
 if(typeof image!=='string'||image.length>1024)return null;
 const match=shapeRadialBackground.exec(image);
 if(!match)return null;
 const [geometry,...entries]=cssCommaList(match[1]);
 if(!/^ellipse(?:\s+farthest-corner)?\s+at\s+center$/i.test(geometry)||entries.length<2||entries.length>8||
    !/^(?:repeat(?:\s+repeat)?)?$/i.test(style['background-repeat']||'')||
    !['origin','clip'].every(part=>/^(?:(?:border|padding|content)-box)?$/i.test(style['background-'+part]||''))||
    !cssSides.every(side=>style['padding-'+side]===undefined||cssLength(style['padding-'+side],100)===0)||
    style.transform&&style.transform!=='none'||style.animation&&style.animation!=='none')return null;
 const stops=[];
 let last=0;
 for(const entry of entries){
  const stop=radialStop.exec(entry);
  const color=stop&&shapeColor(stop[1]),offset=stop&&+stop[2]/100;
  if(!color||color[3]!==1||!(offset>=last&&offset<=1))return null;
  stops.push([offset,...color.slice(0,3)]);
  last=offset;
 }
 const size=(style['background-size']||'auto').toLowerCase().split(/\s+/);
 const position=(style['background-position']||'0 0').trim().split(/\s+/);
 return size.length<=2&&position.length===2?{size,position,stops}:null;
}
function radialTile(radial,box,zoom){
 const {x,y,rw,rh,stroke}=box;
 if(stroke)return null;
 const {size:[width,height='auto'],position,stops}=radial;
 const tileW=width==='auto'?rw:cssLength(width,rw),tileH=height==='auto'?rh:cssLength(height,rh);
 const tileX=(x+cssLength(position[0],rw-tileW))*zoom,tileY=(y+cssLength(position[1],rh-tileH))*zoom;
 const w=tileW*zoom,h=tileH*zoom;
 // Keep the tile's aspect ratio and extend the ellipse to the corners.
 const rx=w*Math.SQRT1_2,ry=h*Math.SQRT1_2;
 if(!(Math.abs(tileX)<=65536&&Math.abs(tileY)<=65536&&rx>=1/1024&&ry>=1/1024&&w<=65536&&h<=65536))return null;
 return ['radial',tileX,tileY,w,h,rx,ry,stops];
}
function shapeFill(style,radial){
 if(radial)return [...radial.stops[0].slice(1),1];
 const image=style['background-image'];
 if(typeof image==='string'&&image.length<512){
  const color=shapeColor(image);
  if(color)return color;
  if(/^radial-gradient\(\s*ellipse\s+at\s+center\s*,/i.test(image)){
   const match=shapeRadialBackground.exec(image);
   if(match)return colorStop(cssCommaList(match[1])[1]);
  }
 }
 return shapeColor(style['background-color']);
}
const rotateCss=new RegExp('^rotate(?:z)?\\(\\s*('+cssNumber+')deg\\s*\\)$','i');
const animationCss=new RegExp('^('+shapeName+')\\s+('+cssNumber+')(ms|s)\\s+linear\\s+infinite$','i');
const timeCss=new RegExp('^('+cssNumber+')(ms|s)$','i');
const rasterAnimationName=/^[-_a-z][\w-]*$/i;
const rasterAnimationDefaults={name:'none',duration:'0s',delay:'0s','timing-function':'ease',
 'iteration-count':'1',direction:'normal','fill-mode':'none','play-state':'running'};
const rasterAnimationParts=Object.keys(rasterAnimationDefaults);
function rasterAnimationList(value){
 if(value.length>4096)return null;
 const list=value.includes(',')?cssCommaList(value):[value.trim()];
 return list.length<=8&&list.every(Boolean)?list:null;
}
const rasterDirections=new Set(['normal','reverse','alternate','alternate-reverse']);
const rasterFillModes=new Set(['none','forwards','backwards','both']);
const rasterEasingPresets={linear:[0,0,1,1],ease:[.25,.1,.25,1],
 'ease-in':[.42,0,1,1],'ease-out':[0,0,.58,1],'ease-in-out':[.42,0,.58,1]};
function rasterEasing(value){
 const text=value.toLowerCase();
 if(Object.hasOwn(rasterEasingPresets,text))return rasterEasingPresets[text];
 if(text==='step-start'||text==='step-end')return {steps:1,jumps:1,starts:text==='step-start'};
 const step=/^steps\(\s*(\+?\d+)\s*(?:,\s*(jump-start|jump-end|jump-none|jump-both|start|end)\s*)?\)$/.exec(text);
 if(step){
  const steps=Number(step[1]),position=step[2];
  const jumps=steps+(position==='jump-both'?1:position==='jump-none'?-1:0);
  return steps>=1&&steps<=0x7fffffff&&jumps>0?
   {steps,jumps,starts:position==='jump-start'||position==='start'||position==='jump-both'}:null;
 }
 const parts=/^cubic-bezier\(([^()]*)\)$/.exec(text)?.[1].split(',').map(x=>x.trim());
 if(parts?.length!==4||parts.some(x=>!numericCss.test(x)))return null;
 const points=parts.map(Number);
 return points.every(Number.isFinite)&&points[0]>=0&&points[0]<=1&&points[2]>=0&&points[2]<=1?points:null;
}
function rasterAnimationItem(value){
 const tokens=value.match(/[\w-]+\([^()]*\)|[^\s]+/g)??[];
 const rules={...rasterAnimationDefaults},used=new Set();
 let times=0;
 for(const token of tokens){
  const lower=token.toLowerCase();
  const part=timeCss.test(lower)?(times++?'delay':'duration'):
   rasterEasing(lower)?'timing-function':rasterDirections.has(lower)?'direction':
   lower==='infinite'||numericCss.test(lower)?'iteration-count':
   rasterFillModes.has(lower)?'fill-mode':/^(?:running|paused)$/.test(lower)?'play-state':'name';
  if(used.has(part)||part==='name'&&!rasterAnimationName.test(token))return null;
  used.add(part);
  rules[part]=part==='name'?token:lower;
 }
 return tokens.length?rules:null;
}
function rasterAnimationShorthand(value){
 const list=rasterAnimationList(value)?.map(rasterAnimationItem);
 if(!list||list.some(item=>!item))return null;
 if(list.length===1)return list[0];
 return Object.fromEntries(rasterAnimationParts.map(part=>[part,list.map(item=>item[part]).join(', ')]));
}
const rasterBackgroundProperties=['background-size','background-repeat',...backgroundPositionAxes];
const rasterAnimatedProperties=['transform','opacity',...rasterBackgroundProperties];
function rasterKeyframes(selector,text,animations){
 const name=/^@(?:-webkit-)?keyframes\s+([-_a-z][\w-]*)$/i.exec(selector)?.[1];
 if(!name)return false;
 if(animations.size>=128&&!animations.has(name))return true;
 const frames=new Map();
 cssBlocks(text,(selectors,body)=>{
  const declarations=shapeDeclarations(body).filter(([property,value,important])=>{
   if(important||typeof value!=='string')return false;
   if(property==='background-size')return backgroundSizeList(value)!==null;
   if(property==='background-repeat')return cssBackgroundList(value)?.every(part=>backgroundRepeatModes(part));
   const axis=backgroundPositionAxes.indexOf(property);
   return axis>=0?cssBackgroundList(value)?.every(part=>Number.isFinite(backgroundAxisOffset(part,0,axis))):
    property==='animation-timing-function'||rasterAnimatedProperties.includes(property);
  });
  if(!declarations.length)return;
  const offsets=selectors.split(',').map(entry=>{
   const token=entry.trim().toLowerCase();
   return token==='from'?0:token==='to'?1:token.endsWith('%')&&numericCss.test(token.slice(0,-1))?+token.slice(0,-1)/100:NaN;
  });
  if(offsets.some(offset=>!(offset>=0&&offset<=1)))return;
  for(const offset of offsets){
   if(frames.size>=64&&!frames.has(offset))continue;
   const frame=frames.get(offset)??Object.create(null);
   for(const [property,value] of declarations)frame[property]=value;
   frames.set(offset,frame);
  }
 });
 const sorted=[...frames].sort(([a],[b])=>a-b),tracks=Object.create(null);
 for(const property of rasterAnimatedProperties){
  const entries=sorted.filter(([,frame])=>typeof frame[property]==='string').map(([offset,frame])=>
   [offset,frame[property],typeof frame['animation-timing-function']==='string'?rasterEasing(frame['animation-timing-function']):null]);
  if(entries.length)tracks[property]=entries;
 }
 animations.set(name,tracks);
 return true;
}
function hasRasterTrack({tracks,important},property){
 return !!tracks[property]&&!important.has(property);
}
function hasRasterMediaAnimation(animations){
 return animations?.some(animation=>hasRasterTrack(animation,'transform')||hasRasterTrack(animation,'opacity'));
}
function rasterAnimationSpecs(style,animations,important){
 const name=style['animation-name'];
 if(!name||name.toLowerCase()==='none')return null;
 const lists=Object.fromEntries(rasterAnimationParts.map(part=>[part,
  rasterAnimationList(style['animation-'+part]??rasterAnimationDefaults[part])]));
 if(rasterAnimationParts.some(part=>!lists[part]))return null;
 const time=value=>{
  const match=timeCss.exec(value);
  return match?+match[1]*(match[2].toLowerCase()==='s'?1000:1):NaN;
 };
 const list=[];
 for(const [index,name] of lists.name.entries()){
  const tracks=animations.get(name);
  if(name.toLowerCase()==='none'||!tracks||
     !rasterAnimatedProperties.some(property=>tracks[property]&&
      (!important.has(property)||rasterBackgroundProperties.includes(property))))continue;
  const at=part=>lists[part][index%lists[part].length];
  const duration=time(at('duration')),delay=time(at('delay')),count=at('iteration-count').toLowerCase();
  const iterations=count==='infinite'?Infinity:numericCss.test(count)?+count:NaN;
  const easing=rasterEasing(at('timing-function'));
  const direction=at('direction').toLowerCase(),fill=at('fill-mode').toLowerCase(),play=at('play-state').toLowerCase();
  if(!Number.isFinite(duration)||duration<=0||!Number.isFinite(delay)||!(iterations>=0)||!easing||
     !rasterDirections.has(direction)||!rasterFillModes.has(fill)||!/^(?:running|paused)$/.test(play))continue;
  list.push({name,tracks,important,duration,delay,iterations,easing,direction,fill,paused:play==='paused'});
 }
 return list.length?list:null;
}
let rasterAnimationFrame=0;
const rasterAnimationStates=new WeakMap();
function rasterAnimationPhase(state,animation){
 const {duration,delay,iterations,direction,fill,paused}=animation;
 if(paused)state.pausedAt??=clock;
 else if(state.pausedAt!==null){state.start+=clock-state.pausedAt;state.pausedAt=null;}
 const elapsed=(state.pausedAt??clock)-state.start-delay;
 let index=0,phase=0;
 if(elapsed<0){
  if(fill!=='backwards'&&fill!=='both')return null;
 }else if(elapsed>=duration*iterations){
  if(fill!=='forwards'&&fill!=='both')return null;
  index=Math.max(0,Math.ceil(iterations)-1);
  phase=iterations-index;
 }else{
  const cycles=elapsed/duration;
  index=Math.floor(cycles);
  phase=cycles-index;
 }
 const reverse=direction==='reverse'||direction==='alternate'&&index%2===1||direction==='alternate-reverse'&&index%2===0;
 return {progress:reverse?1-phase:phase,delayFill:elapsed<0,before:reverse&&elapsed>=duration*iterations};
}
function rasterAnimationPhases(element,animations){
 const prior=rasterAnimationStates.get(element);
 if(prior?.animations===animations&&prior.frame===rasterAnimationFrame&&prior.clock===clock)return prior.phases;
 const unmatched=prior&&prior.frame>=rasterAnimationFrame-1&&prior.clock<=clock?prior.states.slice():[];
 const states=new Array(animations.length),phases=new Array(animations.length);
 // Match from the end so the newest duplicate keeps the previous playback time.
 for(let i=animations.length-1;i>=0;i--){
  const animation=animations[i];
  let match=unmatched.length-1;
  while(match>=0&&unmatched[match].name!==animation.name)match--;
  const state=match<0?{name:animation.name,start:clock,pausedAt:null}:unmatched.splice(match,1)[0];
  states[i]=state;
  phases[i]=rasterAnimationPhase(state,animation);
 }
 rasterAnimationStates.set(element,{animations,states,phases,frame:rasterAnimationFrame,clock});
 return phases;
}
function easedRasterFraction(progress,easing,phase){
 if(phase.delayFill)return progress;
 if(easing.steps){
  const scaled=progress*easing.steps;
  let step=Math.floor(scaled)+(easing.starts?1:0);
  if(phase.before&&Number.isInteger(scaled))step--;
  return Math.max(0,Math.min(easing.jumps,step))/easing.jumps;
 }
 const [x1,y1,x2,y2]=easing;
 if(progress<=0||progress>=1||x1===y1&&x2===y2)return progress;
 const cubic=(t,a,b)=>3*(1-t)*(1-t)*t*a+3*(1-t)*t*t*b+t*t*t;
 let low=0,high=1;
 for(let i=0;i<20;i++){
  const t=(low+high)/2;
  if(cubic(t,x1,x2)<progress)low=t;else high=t;
 }
 return cubic((low+high)/2,y1,y2);
}
function rasterKeyframeSpan(track,phase,base,easing){
 const {progress}=phase;
 let previous=[0,base,null];
 for(const current of track){
  if(current[0]>progress||current[0]===1)
   return [previous[1],current[1],easedRasterFraction((progress-previous[0])/(current[0]-previous[0]),previous[2]??easing,phase)];
  previous=current;
 }
 return [previous[1],base,easedRasterFraction((progress-previous[0])/(1-previous[0]),previous[2]??easing,phase)];
}
function rasterTransformParts(text,width,height){
 text=text.trim().toLowerCase();
 if(text==='none')return [];
 const functions=/\s*([a-z][a-z0-9]*)\(([^()]*)\)/gy,parts=[];
 const angle=value=>{
  const unit=/(deg|rad|turn|grad)$/.exec(value);
  const number=unit?value.slice(0,unit.index):value;
  if(!numericCss.test(number))return NaN;
  return unit?+number*({deg:Math.PI/180,rad:1,turn:2*Math.PI,grad:Math.PI/200})[unit[1]]:+number===0?0:NaN;
 };
 const scale=value=>{
  const percent=value.endsWith('%'),number=percent?value.slice(0,-1):value;
  return numericCss.test(number)?+number/(percent?100:1):NaN;
 };
 while(functions.lastIndex<text.length){
  const match=functions.exec(text);
  if(!match||parts.length>=16)return null;
  const values=match[2].split(',').map(value=>value.trim());
  const [a,b,c]=values,name=match[1],count=values.length;
  let part;
  if(name==='translate'&&count<=2||name==='translate3d'&&count===3&&cssLength(c,0)===0&&!c.endsWith('%'))
   part=['translate',cssLength(a,width),b===undefined?0:cssLength(b,height)];
  else if(name==='translatex'&&count===1)part=['translate',cssLength(a,width),0];
  else if(name==='translatey'&&count===1)part=['translate',0,cssLength(a,height)];
  else if(name==='scale'&&count<=2||name==='scale3d'&&count===3&&scale(c)===1)
   part=['scale',scale(a),scale(b??a)];
  else if(name==='scalex'&&count===1)part=['scale',scale(a),1];
  else if(name==='scaley'&&count===1)part=['scale',1,scale(a)];
  else if((name==='rotate'||name==='rotatez')&&count===1)part=['rotate',angle(a)];
  else if(name==='skew'&&count<=2)part=['skew',angle(a),b===undefined?0:angle(b)];
  else if(name==='skewx'&&count===1)part=['skew',angle(a),0];
  else if(name==='skewy'&&count===1)part=['skew',0,angle(a)];
  if(!part||!part.slice(1).every(Number.isFinite))return null;
  parts.push(part);
 }
 return parts;
}
function interpolatedRasterTransform(from,to,fraction,width,height){
 if(from===to||fraction===0)return from;
 if(fraction===1)return to;
 const start=rasterTransformParts(from,width,height),end=rasterTransformParts(to,width,height);
 if(!start||!end)return null;
 const output=[];
 for(let i=0;i<Math.max(start.length,end.length);i++){
  const a=start[i],b=end[i],name=(a??b)[0];
  if(a&&b&&a[0]!==b[0])return null;
  const identity=name==='scale'?1:0;
  const unit=name==='translate'?'px':name==='scale'?'':'rad';
  output.push(name+'('+(a??b).slice(1).map((_,axis)=>{
   const from=a?.[axis+1]??identity,to=b?.[axis+1]??identity;
   return (from+(to-from)*fraction)+unit;
  }).join(',')+')');
 }
 return output.join(' ')||'none';
}
function rasterOpacity(text){
 const value=typeof text==='number'?text:text?.endsWith('%')&&numericCss.test(text.slice(0,-1))?+text.slice(0,-1)/100:
  numericCss.test(text??'')?+text:1;
 return Math.max(0,Math.min(1,value));
}
function sampleRasterStyle(element,style,box,animations){
 if(!animations)return style;
 const phases=rasterAnimationPhases(element,animations);
 let result=style;
 for(let i=0;i<animations.length;i++){
  const phase=phases[i];
  if(phase===null)continue;
  const {tracks,important,easing}=animations[i];
  if(result===style)result={...style};
  if(tracks.opacity&&!important.has('opacity')){
   const [from,to,t]=rasterKeyframeSpan(tracks.opacity,phase,result.opacity??'1',easing);
   const a=rasterOpacity(from),b=rasterOpacity(to);
   result.opacity=a+(b-a)*t;
  }
  if(tracks.transform&&!important.has('transform')){
   const [from,to,t]=rasterKeyframeSpan(tracks.transform,phase,result.transform??'none',easing);
   const transform=interpolatedRasterTransform(from,to,t,box[2],box[3]);
   if(transform!==null)result.transform=transform;
  }
 }
 return result;
}
function transformSequence(text,parse,onlyEndpoints=false){
 const values=[];
 cssBlocks(text,(selector,body)=>{
  const end=/^(?:to|100%)$/i.test(selector);
  if(!end&&!/^(?:from|0%)$/i.test(selector)){
   if(onlyEndpoints)values[2]=NaN;
   return;
  }
  for(const [name,value] of shapeDeclarations(body))if(name==='transform'){
   values[Number(end)]=parse(value);
  }
 });
 return values.length===2&&Number.isFinite(values[0])&&Number.isFinite(values[1])?values:null;
}
function orbitRotation(style,sequences){
 const match=animationCss.exec(style.animation||'');
 const rotation=match&&sequences[match[1]];
 if(!rotation||+match[2]<=0)return null;
 const duration=+match[2]*(match[3].toLowerCase()==='s'?1000:1);
 const delayMatch=timeCss.exec(style['animation-delay']||'');
 const delay=delayMatch?+delayMatch[1]*(delayMatch[2].toLowerCase()==='s'?1000:1):0;
 return Number.isFinite(duration)&&Number.isFinite(delay)?{rotation,duration,delay,reverse:style['animation-direction']==='reverse'}:null;
}
function assetMaskGroupRoot(style){
 return style.position==='fixed'&&style.display==='flex'&&style['justify-content']==='center'&&style['align-items']==='center';
}
function assetMaskChild(style){
 return style.position==='absolute'&&/^url\(/i.test(style['mask-image']);
}
function rotationAt(animation,fallback=0){
 if(!animation||clock<animation.delay)return fallback;
 const {rotation:[start,end],duration,delay,reverse}=animation;
 const phase=((clock-delay)%duration)/duration;
 return (start+(end-start)*(reverse?1-phase:phase))*Math.PI/180;
}
function ellipseBox(style,width,height,zoom=1){
 const border=style['border-style']==='solid'?cssLength(style['border-width'],0,0):0;
 // Chromium truncates a zoomed border to whole device pixels with a 1px minimum.
 const stroke=border>0?Math.max(1,Math.floor(border*zoom))/zoom:0;
 const w=cssLength(style.width,width),h=cssLength(style.height,height);
 const inside=style['box-sizing']==='border-box'?stroke*2:0;
 const rw=w-inside+stroke*2,rh=h-inside+stroke*2;
 const radius=cssLength(style['border-radius'],Math.min(rw,rh));
 if(style.position!=='absolute'||!(rw>0&&rh>0&&w>=inside&&h>=inside&&stroke>=0)||
    !(style['border-radius']==='50%'||rw===rh&&radius>=rw/2))return null;
 const x=cssLength(style.left,width,0)+cssLength(style['margin-left'],width,0);
 const y=cssLength(style.top,height,0)+cssLength(style['margin-top'],width,0);
 return {x,y,rw,rh,stroke};
}
function shapeBodyBackground(){
 const sheets=mountedStyles();
 const live=lateLayerStyle(body);
 if(cssEmbeddedBackgroundsEnabled(sheets)){
  const style=live||mediaStyleForEmbeddedBackground(body);
  if(cssEmbeddedImage.test(style['background-image']??'')){
   const color=style['background-color'];
   return color&&!bodyGradient(color)?color:bodyColor;
  }
 }
 const inline=body.__attributes?.style??'';
 if(/(?:linear|radial|conic)-gradient\(/i.test(inline)||live||
    sheets.rasterBackgroundRules.some(rule=>matchesShapeSelector(body,rule))||
    inlineStyleState.get(body.style)?.modified.size){
  const style=live||computedShapes(body,sheets.all,computedInlineStyle(body));
  const images=cssBackgroundList(style['background-image']);
  if(images?.some(image=>backgroundGradientImage(image,images.length>1)&&backgroundGradientDefinition(image)))
   return style['background-color']??bodyColor??'black';
 }
 if(live){
  const value=live['background-image'];
  if(value&&value!=='none'&&!/^url\(/i.test(value))return value;
  if(live['background-color']!==undefined)return live['background-color'];
 }
 if(body.style.background!=null&&body.style.background!=='')return resolveStyleValue(body,body.style.background);
 if(body.style.backgroundImage!=null&&body.style.backgroundImage!=='')return resolveStyleValue(body,body.style.backgroundImage);
 if(bodyColor!=null&&bodyColor!=='')return resolveStyleValue(body,bodyColor);
 const authoredImage=bodyCss['background-image'];
 return resolveStyleValue(body,authoredImage&&authoredImage!=='none'?authoredImage:bodyCss['background-color']);
}
function shapeGroupRoot(style){
 return style.position==='fixed'&&cssZero.test(style.right)&&cssZero.test(style.bottom)&&
  (style['min-width']==='100%'&&style['min-height']==='100%'||fixedViewport(style));
}
function shapeTransform(style,animation){
 if(!animation&&style.animation&&style.animation!=='none')return null;
 if(style['animation-direction']&&!/^(?:normal|reverse)$/.test(style['animation-direction']))return null;
 const degrees=style.transform&&style.transform!=='none'?+rotateCss.exec(style.transform)?.[1]:0;
 if(!Number.isFinite(degrees))return null;
 const origin=(style['transform-origin']||'50% 50%').trim().split(/\s+/);
 if(origin.length>2)return null;
 return {animation,angle:degrees*Math.PI/180,origin};
}
function shapePivot(transform,width,height){
 const [left,top='50%']=transform.origin;
 const x=cssLength(left==='center'?'50%':left,width),y=cssLength(top==='center'?'50%':top,height);
 return Number.isFinite(x)&&Number.isFinite(y)?[x,y]:null;
}
function rasterTransform(style,[x,y,width,height]){
 const transform=(style.transform||'none').trim().toLowerCase();
 if(!transform||transform==='none')return null;
 const depth=value=>value.endsWith('%')?NaN:cssLength(value,0);
 const origin=(style['transform-origin']||'50% 50%').trim().toLowerCase().split(/\s+/);
 if(origin.length>3||origin.length===3&&!Number.isFinite(depth(origin[2])))return null;
 const horizontal=/^(?:left|right)$/;
 const vertical=/^(?:top|bottom)$/;
 const keyword=/^(?:left|right|top|bottom|center)$/;
 let [left,top]=origin;
 if(top===undefined){
  if(vertical.test(left))[left,top]=['center',left];
  else top='center';
 }else if(vertical.test(left)||horizontal.test(top)){
  if(!keyword.test(left)||!keyword.test(top))return null;
  [left,top]=[top,left];
 }
 const ox=x+cssLength(({left:'0%',center:'50%',right:'100%'})[left]??left,width);
 const oy=y+cssLength(({top:'0%',center:'50%',bottom:'100%'})[top]??top,height);
 if(!Number.isFinite(ox)||!Number.isFinite(oy))return null;
 const functions=/\s*([a-z][a-z0-9]*)\(([^()]*)\)/gy;
 const number=value=>numericCss.test(value)?Number(value):NaN;
 const factor=value=>value.endsWith('%')?number(value.slice(0,-1))/100:number(value);
 const fullTurns={deg:360,grad:400,rad:2*Math.PI,turn:1};
 const angle=value=>{
  const unit=/(deg|grad|rad|turn)$/.exec(value);
  if(!unit)return number(value)===0?0:NaN;
  const turn=fullTurns[unit[1]];
  return (number(value.slice(0,unit.index))%turn)/turn*(2*Math.PI);
 };
 let m00=1,m10=0,m01=0,m11=1,tx=0,ty=0;
 while(functions.lastIndex<transform.length){
  const match=functions.exec(transform);
  if(!match)return null;
  const values=match[2].split(',').map(value=>value.trim());
  const [a,b,c]=values;
  let dx=0,dy=0,kx=1,ky=1,xy=0,yx=0;
  switch(match[1]){
   case 'translate':
    if(values.length>2)return null;
    dx=cssLength(a,width);
    if(b!==undefined)dy=cssLength(b,height);
    break;
   case 'translatex':
   case 'translatey':
    if(values.length!==1)return null;
    if(match[1]==='translatex')dx=cssLength(a,width);
    else dy=cssLength(a,height);
    break;
   case 'translatez':
    if(values.length!==1||depth(a)!==0)return null;
    break;
   case 'translate3d':
    if(values.length!==3||depth(c)!==0)return null;
    dx=cssLength(a,width);
    dy=cssLength(b,height);
    break;
   case 'scale':
    if(values.length>2)return null;
    kx=factor(a);
    ky=b===undefined?kx:factor(b);
    break;
   case 'scalex':
   case 'scaley':
    if(values.length!==1)return null;
    if(match[1]==='scalex')kx=factor(a);
    else ky=factor(a);
    break;
   case 'scale3d':
    if(values.length!==3||factor(c)!==1)return null;
    kx=factor(a);
    ky=factor(b);
    break;
   case 'rotate':
   case 'rotatez': {
    if(values.length!==1)return null;
    const radians=angle(a);
    kx=ky=Math.cos(radians);
    yx=Math.sin(radians);
    xy=-yx;
    break;
   }
   case 'skew':
    if(values.length>2)return null;
    xy=Math.tan(angle(a));
    if(b!==undefined)yx=Math.tan(angle(b));
    break;
   case 'skewx':
   case 'skewy':
    if(values.length!==1)return null;
    if(match[1]==='skewx')xy=Math.tan(angle(a));
    else yx=Math.tan(angle(a));
    break;
   case 'matrix':
    if(values.length!==6)return null;
    kx=number(a);
    yx=number(b);
    xy=number(c);
    ky=number(values[3]);
    dx=number(values[4]);
    dy=number(values[5]);
    break;
   default:
    return null;
  }
  if(![kx,yx,xy,ky,dx,dy].every(Number.isFinite))return null;
  // CSS multiplies the matrices in list order, so earlier matrices act on later translations.
  tx+=m00*dx+m01*dy;
  ty+=m10*dx+m11*dy;
  [m00,m10,m01,m11]=[m00*kx+m01*yx,m10*kx+m11*yx,m00*xy+m01*ky,m10*xy+m11*ky];
 }
 tx+=(1-m00)*ox-m01*oy;
 ty+=(1-m11)*oy-m10*ox;
 const matrix=[m00,m10,m01,m11,tx,ty];
 if(!matrix.every(value=>Number.isFinite(value)&&Math.abs(value)<=32768))return null;
 return matrix;
}
function afterShape(after,box,zoom,alpha){
 const {style,shadow,parent,child}=after;
 const {x,y,rw,rh,stroke}=box;
 const ellipse=ellipseBox(style,rw-2*stroke,rh-2*stroke,zoom);
 if(!ellipse||ellipse.stroke)return null;
 const {rw:w,rh:h}=ellipse;
 const origin=shapePivot(parent,rw,rh),pivot=shapePivot(child,w,h);
 if(!origin||!pivot)return null;
 const [ox,oy]=origin,[px,py]=pivot;
 const parentAngle=rotationAt(parent.animation,parent.angle);
 const angle=parentAngle+rotationAt(child.animation,child.angle);
 const cos=Math.cos(angle),sin=Math.sin(angle),parentCos=Math.cos(parentAngle),parentSin=Math.sin(parentAngle);
 // Transform the child around its own pivot, then rotate that pivot around the parent's border-box origin.
 const dx=ellipse.x+stroke+px-ox,dy=ellipse.y+stroke+py-oy;
 const localX=w/2-px,localY=h/2-py;
 const centerX=(x+ox+dx*parentCos-dy*parentSin+localX*cos-localY*sin)*zoom;
 const centerY=(y+oy+dx*parentSin+dy*parentCos+localX*sin+localY*cos)*zoom;
 const rx=w/2,ry=h/2;
 const parts=[];
 for(const [left,top,spread] of shadow.parts){
  const sx=rx+spread,sy=ry+spread;
  if(sx<=0||sy<=0)continue;
  // A spread larger than either corner radius can leave straight sides.
  if(spread>Math.min(rx,ry)||Math.min(sx,sy)*zoom<1/1024)return null;
  if(Math.max(Math.abs(left),Math.abs(top),sx,sy)*zoom>65536)return null;
  parts.push([left,top,sx,sy]);
 }
 if(!parts.length)return null;
 const [left,top,sx,sy]=parts[0];
 // A circular shadow clear of the source needs no source clipping.
 if(parts.length===1&&rx===ry&&Math.hypot(left,top)>=rx+sx){
  return [centerX+(left*cos-top*sin)*zoom,centerY+(left*sin+top*cos)*zoom,sx,sy,0,shadow.color];
 }
 if(alpha!==1)return null;
 return [centerX,centerY,rx,ry,0,shadow.color,['outer',cos,sin,parts.map(part=>part.map(value=>value*zoom))]];
}
function shapeMaskGeometry(mask,box,zoom){
 const {x,y,rw,rh,stroke}=box;
 const clipWidth=rw-2*stroke,clipHeight=rh-2*stroke;
 const source=ellipseBox(mask.style,clipWidth,clipHeight,zoom);
 const pivot=shapePivot(mask.transform,rw,rh);
 if(clipWidth!==clipHeight||!source||source.rw!==source.rh||source.stroke||!pivot)return null;
 // Snap the transformed parent's paint offset before laying out the mask pixels.
 const strokePx=Math.round(stroke*zoom);
 const localX=pivot[0]*zoom-strokePx,localY=pivot[1]*zoom-strokePx;
 const worldX=Math.round(x*zoom)+pivot[0]*zoom,worldY=Math.round(y*zoom)+pivot[1]*zoom;
 const size=Math.round(clipWidth*zoom),clipRadius=size/2;
 if(size<=0||size>maxMaskDimension||Math.max(Math.abs(localX),Math.abs(localY))>2048||
    Math.max(Math.abs(worldX),Math.abs(worldY))>16384)return null;
 const sourceX=source.x*zoom,sourceY=source.y*zoom,diameter=source.rw*zoom;
 const left=Math.round(sourceX),right=Math.round(sourceX+diameter);
 const top=Math.round(sourceY),bottom=Math.round(sourceY+diameter);
 const halfWidth=(right-left)/2,halfHeight=(bottom-top)/2;
 const holeRadius=Math.min(halfWidth,halfHeight);
 const holeX=left+halfWidth,holeY=top+halfHeight;
 if(holeRadius<=0||holeRadius>maxMaskDimension||Math.max(Math.abs(holeX),Math.abs(holeY))>2048)return null;
 const dots=[];
 for(const [offsetX,offsetY,spread,alpha] of mask.shadows){
  const spreadPx=spread*zoom,halfX=halfWidth+spreadPx,halfY=halfHeight+spreadPx;
  if(halfX<=0||halfY<=0||!alpha||!offsetX&&!offsetY&&!spread)continue;
  if(halfX>8||halfY>8||spread>source.rw/2)return null;
  // Normalize the circular source's corners against its snapped paint box.
  const corner=Math.min(halfX,halfY);
  const radius=Math.hypot(halfX-corner,halfY-corner)+corner;
  const centerX=holeX+offsetX*zoom,centerY=holeY+offsetY*zoom;
  if(Math.hypot(centerX-clipRadius,centerY-clipRadius)>=clipRadius+radius+1||
     Math.hypot(centerX-holeX,centerY-holeY)+radius<=holeRadius-1)continue;
  dots.push(Object.freeze([centerX,centerY,halfX,halfY,corner,alpha]));
 }
 if(!dots.length)return null;
 const config=Object.freeze([
  Object.freeze([size,size,localX,localY,...mask.color]),
  Object.freeze([clipRadius,clipRadius,clipRadius]),
  Object.freeze([holeX,holeY,holeRadius]),
  Object.freeze(dots)
 ]);
 return {worldX,worldY,config};
}
function shapeMaskRow(mask,box,zoom,alpha){
 const {x,y,rw,rh,stroke}=box;
 if(!mask.geometry||mask.geometry.zoom!==zoom||mask.geometry.x!==x||mask.geometry.y!==y||
    mask.geometry.rw!==rw||mask.geometry.rh!==rh||mask.geometry.stroke!==stroke){
  mask.geometry={zoom,x,y,rw,rh,stroke,value:shapeMaskGeometry(mask,box,zoom)};
 }
 if(!mask.geometry.value)return null;
 const {worldX,worldY,config}=mask.geometry.value;
 const angle=rotationAt(mask.transform.animation,mask.transform.angle);
 return ['mask',alpha,worldX,worldY,Math.cos(angle),Math.sin(angle),config];
}
function shapeGlowGeometry(glow,box,zoom,radiusSpec){
 const {x,y,rw,rh,stroke}=box;
 if(stroke||rw!==rh)return null;
 const borderLeft=Math.round(x*zoom),borderRight=Math.round((x+rw)*zoom);
 const borderTop=Math.round(y*zoom),borderBottom=Math.round((y+rh)*zoom);
 const borderW=borderRight-borderLeft,borderH=borderBottom-borderTop;
 if(borderW<=0||borderH<=0||borderW>maxGlowDimension||borderH>maxGlowDimension)return null;
 const radius=Math.min(borderW/2,borderH/2,cssLength(radiusSpec,rw)*zoom);
 if(!(radius>0))return null;
 let left=borderLeft,right=borderRight,top=borderTop,bottom=borderBottom;
 const casters=[];
 for(const [offsetX,offsetY,blur,spread,color] of glow.shadows){
  const blurPx=blur*zoom,spreadPx=spread*zoom;
  if(!(blurPx>0&&blurPx<=maxGlowBlur))return null;
  const halfWidth=borderW/2+spreadPx,halfHeight=borderH/2+spreadPx;
  if(halfWidth<=0||halfHeight<=0||!color[3])continue;
  const corner=Math.max(0,Math.min(halfWidth,halfHeight,radius+spreadPx));
  // Fractional shadow offsets and spread are applied to the snapped border box.
  const cx=borderLeft+borderW/2+offsetX*zoom,cy=borderTop+borderH/2+offsetY*zoom;
  const pad=Math.ceil(1.5*blurPx)+2;
  left=Math.min(left,Math.floor(cx-halfWidth)-pad);right=Math.max(right,Math.ceil(cx+halfWidth)+pad);
  top=Math.min(top,Math.floor(cy-halfHeight)-pad);bottom=Math.max(bottom,Math.ceil(cy+halfHeight)+pad);
  casters.push([cx,cy,halfWidth,halfHeight,corner,blurPx,...color]);
 }
 if(!casters.length||right-left>maxGlowDimension||bottom-top>maxGlowDimension||
    Math.max(Math.abs(left),Math.abs(top))>16384)return null;
 const config=Object.freeze([
  Object.freeze([right-left,bottom-top]),
  Object.freeze([borderLeft-left+borderW/2,borderTop-top+borderH/2,borderW/2,borderH/2,radius]),
  Object.freeze(casters.map(([cx,cy,...rest])=>Object.freeze([cx-left,cy-top,...rest])))
 ]);
 return {left,top,config};
}
function shapeGlowRow(glow,box,zoom,radiusSpec){
 const {x,y,rw,rh,stroke}=box;
 if(!glow.geometry||glow.geometry.zoom!==zoom||glow.geometry.x!==x||glow.geometry.y!==y||
    glow.geometry.rw!==rw||glow.geometry.rh!==rh||glow.geometry.stroke!==stroke||glow.geometry.radiusSpec!==radiusSpec){
  glow.geometry={zoom,x,y,rw,rh,stroke,radiusSpec,value:shapeGlowGeometry(glow,box,zoom,radiusSpec)};
 }
 if(!glow.geometry.value)return null;
 const {left,top,config}=glow.geometry.value;
 return ['glow',left,top,config];
}
const shapePaintCache=new WeakMap();
const authoredEllipseStyles=new WeakMap();
const maxGroupEllipses=64;
function liveShapePaint(element,rules){
 const previous=shapePaintCache.get(element);
 if(previous?.revision===shapePaintRevision&&previous.rules===rules)return previous;
 const style=computedShapes(element,rules,computedInlineStyle(element));
 const result={revision:shapePaintRevision,rules,style};
 shapePaintCache.set(element,result);
 return result;
}
function shapeGroupEllipses(group,groupPaint,rules,zoom){
 const width=innerWidth,height=innerHeight,previous=groupPaint.ellipses;
 if(previous?.zoom===zoom&&previous.width===width&&previous.height===height)return previous.entries;
 const entries=[];
 let authoredCount=0,additionalCount=0;
 for(const element of group.__childNodes){
  if(element.tagName!=='DIV')continue;
  const saved=authoredEllipseStyles.get(element);
  const authored=saved?.group.deref()===group?saved:null;
  if(authoredCount===maxGroupEllipses||!authored&&additionalCount===maxGroupEllipses)continue;
  const {style}=liveShapePaint(element,rules);
  const alpha=opacityValue(style.opacity);
  if(!alpha||style.display==='none'||group.__assetMaskGroup&&assetMaskChild(style))continue;
  const box=ellipseBox(style,width/zoom,height/zoom,zoom);
  if(!box)continue;
  const radial=shapeRadial(style),fill=shapeFill(style,radial),border=shapeColor(style['border-color']);
  if(!fill?.[3]&&!(box.stroke&&border?.[3])&&!(authored?.before||authored?.after||authored?.mask||authored?.glow))continue;
  entries.push({element,style,alpha,box,radial,fill,border,authored});
  if(authored)authoredCount++;
  else additionalCount++;
 }
 // Keep authored ellipses under the existing group limit, then use spare
 // slots for live additions, preserving the DOM order of the selected set.
 let spare=maxGroupEllipses-authoredCount;
 const selected=entries.filter(({authored})=>authored||spare-- > 0);
 groupPaint.ellipses={zoom,width,height,entries:selected};
 return selected;
}
function shapeGroupLayer(group){
 const rules=mountedStyles().all;
 const groupPaint=liveShapePaint(group,rules),liveGroup=groupPaint.style;
 const opacity=opacityValue(liveGroup.opacity);
 const zoomText=String(liveGroup.zoom||'1').trim();
 const zoom=+zoomText.replace(/%$/,'')/(zoomText.endsWith('%')?100:1)||1;
 if(!opacity||!Number.isFinite(zoom)||zoom<=0||zoom>32||liveGroup.display==='none')return null;
 const shapes=[];
 for(const {element,style,alpha,box,radial,fill,border,authored} of shapeGroupEllipses(group,groupPaint,rules,zoom)){
  const {before,after,mask,glow,animation}=authored??{};
  const {x,y,rw,rh,stroke}=box;
  const centerX=(x+rw/2)*zoom,centerY=(y+rh/2)*zoom;
  function append(px,py,rx,ry,line,color,decoration){
   if(!color||!color[3]||Math.abs(px)>16384||Math.abs(py)>16384||rx*zoom>4096||ry*zoom>4096)return;
   if(shapes.length>=96)throw Error('CSS shape limit');
   const row=[px,py,rx*zoom,ry*zoom,line*zoom,...color.slice(0,3),color[3]*alpha];
   if(decoration&&row[8]===1)row.push(decoration);
   shapes.push(row);
  }
  const glowRow=glow&&alpha===1&&staticGlowStyle(element.style)&&staticGlowStyle(group.style)&&
   shapeGlowRow(glow,box,zoom,style['border-radius']);
  if(glowRow){
   if(shapes.length>=96)throw Error('CSS shape limit');
   shapes.push(glowRow);
  }
  append(centerX,centerY,rw/2,rh/2,0,fill,radial&&radialTile(radial,box,zoom));
  if(stroke)append(centerX,centerY,rw/2,rh/2,stroke,border);
  const dot=before&&ellipseBox(before.style,rw-stroke*2,rh-stroke*2,zoom);
  if(dot){
   const dx=(dot.x+dot.rw/2+stroke-rw/2)*zoom;
   const dy=(dot.y+dot.rh/2+stroke-rh/2)*zoom;
   const angle=rotationAt(animation),cos=Math.cos(angle),sin=Math.sin(angle);
   const px=centerX+dx*cos-dy*sin,py=centerY+dx*sin+dy*cos;
   let decoration=null;
   if(before.inset&&!dot.stroke&&dot.rw===dot.rh){
    const [left,top,spread,shadowAlpha]=before.inset;
    const hx=px+(left*cos-top*sin)*zoom,hy=py+(left*sin+top*cos)*zoom;
    const radius=(dot.rw/2-spread)*zoom;
    if(Math.abs(hx)<=65536&&Math.abs(hy)<=65536&&radius>=1/1024&&radius<=65536)decoration=['inset',hx,hy,radius,radius,shadowAlpha];
   }
   append(px,py,dot.rw/2,dot.rh/2,0,before.fill,decoration);
  }
  const maskRow=mask&&shapeMaskRow(mask,box,zoom,alpha);
  if(maskRow){
   if(shapes.length>=96)throw Error('CSS shape limit');
   shapes.push(maskRow);
  }
  const outer=after&&afterShape(after,box,zoom,alpha);
  if(outer)append(...outer);
 }
 return shapes.length?['css-shapes',opacity,'source-over',shapes]:null;
}
const shadowPixel=/^(?:[+-]?\d+px|[+-]?0)$/i;
const shadowColorToken='(#[0-9a-f]+|(?:rgba?|hsla?)\\([^()]+\\)|[a-z]+)';
const shadowLengthToken='([+-]?(?:[0-9]+px|0))';
const shadowLengths=shadowLengthToken+'\\s+'+shadowLengthToken+
 '(?:\\s+'+shadowLengthToken+'(?:\\s+'+shadowLengthToken+')?)?';
const shadowColorLast=new RegExp('^'+shadowLengths+'\\s+'+shadowColorToken+'$','i');
const shadowColorFirst=new RegExp('^'+shadowColorToken+'\\s+'+shadowLengths+'$','i');
const translateYCss=/^translateY\(\s*([^()\s]+)\s*\)$/i;
const maxShadowPoints=4096,maxShadowLayers=8,maxShadowSamples=32768,maxShadowRows=2048;
const maxCachedShapeDraws=4,maxMaskShadows=512,maxMaskDimension=1024;
const maxGlowShadows=4,maxGlowDimension=1024,maxGlowBlur=128;
function integerPixel(value,fallback=NaN){
 if(value===undefined)return fallback;
 if(!shadowPixel.test(value))return NaN;
 const number=Number(value.replace(/px$/i,''));
 return Math.abs(number)<=32768?number:NaN;
}
function shapeInset(text){
 if(typeof text!=='string'||text.length>256||!/^inset\s+/i.test(text))return null;
 const match=shadowColorLast.exec(text.replace(/^inset\s+/i,''));
 if(!match)return null;
 const [,x,y,blur,spread,rawColor]=match;
 const offsetX=integerPixel(x),offsetY=integerPixel(y),amount=integerPixel(spread);
 if(!Number.isFinite(offsetX)||!Number.isFinite(offsetY)||integerPixel(blur)!==0||!(amount<0))return null;
 const color=shapeColor(rawColor);
 return color&&color[0]===0&&color[1]===0&&color[2]===0&&color[3]>0?[offsetX,offsetY,amount,color[3]]:null;
}
function shadowComponents(entry){
 const last=shadowColorLast.exec(entry),first=!last&&shadowColorFirst.exec(entry);
 return last?last.slice(1):first?[...first.slice(2),first[1]]:null;
}
function staticGlowStyle(style){
 return (!style.transform||/^none$/i.test(style.transform))&&(!style.animation||/^none$/i.test(style.animation));
}
function shapeGlow(style,parentStyle,box){
 const text=style['box-shadow'];
 if(!text||text.length>1024||box.stroke||box.rw!==box.rh||
    !staticGlowStyle(style)||!staticGlowStyle(parentStyle)||
    style.zoom&&style.zoom!=='1'&&style.zoom!=='100%'||
    !cssSides.every(side=>cssLength(style['padding-'+side]??'0',100)===0)||
    !['right','bottom'].every(side=>!style[side]||style[side]==='auto')||
    style['border-style']&&!/^none$/i.test(style['border-style'])&&
      !(/^solid$/i.test(style['border-style'])&&cssLength(style['border-width'],0)===0))return null;
 const entries=cssCommaList(text);
 if(entries.length>maxGlowShadows)return null;
 const shadows=[];
 for(const entry of entries){
  const components=shadowComponents(entry);
  if(!components)return null;
  const [x,y,blur,spread,rawColor]=components;
  const left=integerPixel(x),top=integerPixel(y),radius=integerPixel(blur),amount=integerPixel(spread,0);
  const color=shapeColor(rawColor);
  if(!color||![left,top,amount].every(Number.isFinite)||!(radius>0))return null;
  shadows.push([left,top,radius,amount,color]);
 }
 return {shadows,geometry:null};
}
function transparentShape(style){
 return [style['background-color'],style['background-image']].every(value=>
  !value||/^(?:transparent|none|0(?:px)?\s+0(?:px)?)$/i.test(value)||shapeColor(value)?.[3]===0);
}
function maskBoxStyle(style){
 return (!style.zoom||style.zoom==='1'||style.zoom==='100%')&&
  cssSides.every(side=>cssLength(style['padding-'+side]??'0',100)===0)&&
  ['right','bottom'].every(side=>!style[side]||style[side]==='auto')&&transparentShape(style);
}
function shapeMask(style,before,after,animation){
 const text=before['box-shadow'];
 if(style['overflow-x']!=='hidden'||style['overflow-y']!=='hidden'||!maskBoxStyle(style)||
    style['box-shadow']&&style['box-shadow']!=='none'||
    style['border-style']==='solid'&&cssLength(style['border-width'],0,0)>0&&
    style['border-color']?.toLowerCase()!=='transparent'&&shapeColor(style['border-color'])?.[3]!==0||
    !text||text.length>65536||!maskBoxStyle(before)||before.position!=='absolute'||
    !/^(?:""|'')$/.test(before.content)||before.display==='none'||opacityValue(before.opacity)!==1||
    before.transform&&before.transform!=='none'||before.animation&&before.animation!=='none'||
    after.content&&after.content!=='none'&&after.content!=='normal'&&after.display!=='none')return null;
 const transform=shapeTransform(style,animation);
 if(!transform)return null;
 const entries=cssCommaList(text);
 if(entries.length>maxMaskShadows)return null;
 const shadows=[];
 let color;
 for(const entry of entries){
  const components=shadowComponents(entry);
  if(!components)return null;
  const [x,y,blur,spread,rawColor]=components;
  const left=integerPixel(x),top=integerPixel(y),amount=integerPixel(spread,0);
  if(![left,top,amount].every(Number.isFinite)||integerPixel(blur,0)!==0)return null;
  const rgba=shapeColor(rawColor);
  if(!rgba||color&&color.some((value,i)=>value!==rgba[i]))return null;
  color=rgba.slice(0,3);
  shadows.push([left,top,amount,rgba[3]]);
 }
 return {style:before,transform,shadows,color,geometry:null};
}
function shapeOuter(style,parentStyle,sequences,parentAnimation){
 const text=style['box-shadow'];
 if(!text||text.length>1024||!/^(?:"\s*"|'\s*')$/.test(style.content)||style.display==='none'||
    opacityValue(style.opacity)!==1||style.position!=='absolute'||
    ![style['background-color'],style['background-image']].every(value=>!value||/^(?:transparent|none)$/i.test(value))||
    !cssSides.every(side=>cssLength(style['padding-'+side]??'0',100)===0&&
      cssLength(parentStyle['padding-'+side]??'0',100)===0)||
    !['right','bottom'].every(side=>style[side]===undefined||style[side]==='auto'))return null;
 const entries=cssCommaList(text);
 if(entries.length>4)return null;
 const parts=[];
 let color;
 for(const entry of entries){
  const components=shadowComponents(entry);
  if(!components)return null;
  const [x,y,blur,spread,rawColor]=components;
  const left=integerPixel(x),top=integerPixel(y),amount=integerPixel(spread,0);
  if(![left,top,amount].every(Number.isFinite)||integerPixel(blur,0)!==0)return null;
  const rgba=shapeColor(rawColor);
  if(!rgba||rgba[3]!==1||color&&rgba.some((value,i)=>value!==color[i]))return null;
  color=rgba;
  parts.push([left,top,amount]);
 }
 const parent=shapeTransform(parentStyle,parentAnimation),child=shapeTransform(style,orbitRotation(style,sequences));
 return parent&&child?{style,parent,child,shadow:{parts,color}}:null;
}
function shadowBox(style){
 const width=integerPixel(style.width),height=integerPixel(style.height);
 if(!(width>0&&width<=16&&height>0&&height<=16)||
    !cssSides.every(side=>integerPixel(style['padding-'+side],0)===0)||
    style['border-width']!==undefined&&integerPixel(style['border-width'])!==0||
    style['border-radius']!==undefined&&integerPixel(style['border-radius'])!==0)return null;
 const background=(style['background-image']||'none').toLowerCase();
 const fill=(style['background-color']||'transparent').toLowerCase();
 if(!['none','transparent'].includes(background)||fill!=='transparent')return null;
 return {width,height};
}
function shadowPoints(text){
 if(!text||text.length>262144)return null;
 const entries=cssCommaList(text);
 if(entries.length>maxShadowPoints)return null;
 const points=[];
 let color;
 for(const entry of entries){
  const components=shadowComponents(entry);
  if(!components)return null;
  const [x,y,blur,spread,rawColor]=components;
  const left=integerPixel(x),top=integerPixel(y);
  if(!Number.isFinite(left)||!Number.isFinite(top)||integerPixel(blur,0)!==0||integerPixel(spread,0)!==0)return null;
  const rgba=shapeColor(rawColor);
  if(!rgba||rgba[3]!==1||color&&rgba.some((value,i)=>value!==color[i]))return null;
  color=rgba;
  points.push([left,top]);
 }
 return {points,color};
}
function shadowFlow(style,parent,isBody=false){
 if(!parent||!Number.isFinite(parent.nextY)||style.display&&style.display!=='block'||style.position&&style.position!=='static'&&style.position!=='relative'||
    style.transform&&style.transform!=='none'||style.zoom!==undefined&&style.zoom!=='1'&&style.zoom!=='100%'||
    style['border-width']!==undefined&&integerPixel(style['border-width'])!==0)return null;
 if(style.position==='relative'&&cssSides.some(side=>style[side]&&style[side]!=='auto'&&!cssZero.test(style[side])))return null;
 const margin=cssSides.map(side=>integerPixel(style['margin-'+side],isBody?8:0));
 const padding=cssSides.map(side=>integerPixel(style['padding-'+side],0));
 const height=isBody||style.height===undefined||style.height==='auto'?null:integerPixel(style.height);
 if(!margin.every(n=>Number.isFinite(n)&&(isBody||n===0))||!padding.every(n=>n>=0)||!(height===null||height>=0))return null;
 const x=parent.x+margin[3],y=parent.nextY+margin[0];
 const containing=style.position==='relative'?[x,y]:parent.containing??[0,0];
 return {x:x+padding[3],nextY:y+padding[0],y,paddingBottom:padding[2],end:height===null?null:y+padding[0]+height+padding[2],containing};
}
function shadowAnimation(text,sequences){
 const parsed=animationCss.exec(text||'');
 const distance=parsed&&sequences[parsed[1]];
 const duration=parsed&&+parsed[2]*(parsed[3].toLowerCase()==='s'?1000:1);
 return distance&&Number.isFinite(duration)&&duration>=0?{distance,duration}:null;
}
function shadowGeometry(element,style,rules,sequences,flow){
 if(!flow||!style['box-shadow']||style['animation-delay']&&!/^0(?:ms|s)$/.test(style['animation-delay'])||
    style['animation-direction']&&style['animation-direction']!=='normal')return null;
 const box=shadowBox(style),base=box&&shadowPoints(style['box-shadow']);
 if(!base||style.animation&&style.animation!=='none'&&!shadowAnimation(style.animation,sequences))return null;
 const after=computedShapes(element,rules,null,'after'),copies=[[base.points,0,0]];
 let staticCopy=null;
 if(after['box-shadow']&&after['box-shadow']!=='none'&&after.content&&after.content!=='none'&&after.content!=='normal'&&after.display!=='none'){
  const duplicate=shadowBox(after),repeat=after['box-shadow']===style['box-shadow']?base:shadowPoints(after['box-shadow']);
  const autoLeft=after.left===undefined||after.left==='auto';
  const x=autoLeft?0:integerPixel(after.left),y=integerPixel(after.top);
  if(!duplicate||duplicate.width!==box.width||duplicate.height!==box.height||!repeat||
     !repeat.color.every((value,i)=>value===base.color[i])||!/^(?:"\s*"|'\s*')$/.test(after.content)||
     after.position!=='absolute'||!Number.isFinite(x)||!Number.isFinite(y)||opacityValue(after.opacity)!==1||
     after.right&&after.right!=='auto'||after.bottom&&after.bottom!=='auto'||
     !cssSides.every(side=>integerPixel(after['margin-'+side],0)===0))return null;
  copies.push([repeat.points,x,y]);
  // A running transform makes the carrier a containing block for the repeat.
  const [cx,cy]=flow.containing;
  const dx=autoLeft?0:cx-flow.x,dy=cy-flow.y;
  if(dx||dy)staticCopy=[repeat.points,x+dx,y+dy];
 }
 if(copies.reduce((count,[points])=>count+points.length,0)*box.height>maxShadowSamples)return null;
 const bands=shadowBands(copies,box,flow.x);
 const staticBands=staticCopy?shadowBands([copies[0],staticCopy],box,flow.x):bands;
 return {bands,staticBands,y:flow.y,color:base.color.slice(0,3),style,sequences};
}
function shadowBands(copies,box,baseX){
 // Union the opaque source pixels before applying layer opacity or fractional movement.
 const scanlines=new Map();
 for(const [points,dx,dy] of copies)for(const [px,py] of points){
  const originX=baseX+dx,x=originX+px,y=py+dy;
  const left=Math.max(0,x),right=Math.min(innerWidth,x+box.width);
  if(left>=right)continue;
  for(let row=y;row<y+box.height;row++){
   let a=left,b=right;
   // An outset shadow is clipped by its own border box, even on a transparent element.
   if(row>=dy&&row<dy+box.height){
    if(px<0)b=Math.min(b,originX);
    else a=Math.max(a,originX+box.width);
   }
   if(a>=b)continue;
   if(!scanlines.has(row))scanlines.set(row,[]);
   scanlines.get(row).push([a,b]);
  }
 }
 return Array.from(scanlines,([y,intervals])=>{
  const edges=[];
  intervals.sort((a,b)=>a[0]-b[0]);
  for(const [left,right] of intervals){
   const last=edges.length-1;
   if(last>=0&&left<=edges[last])edges[last]=Math.max(edges[last],right);
   else edges.push(left,right);
  }
  return [y,edges];
 }).sort((a,b)=>a[0]-b[0]);
}
function firstShadowBand(bands,minimum){
 let lo=0,hi=bands.length;
 while(lo<hi){
  const mid=(lo+hi)>>1;
  if(bands[mid][0]<minimum)lo=mid+1;
  else hi=mid;
 }
 return lo;
}
function shadowLayer(element){
 const {bands,staticBands,y,color,style,sequences}=element.__shadowGeometry;
 const opacity=opacityValue(element.style.opacity??style.opacity);
 if(!opacity||(element.style.display||style.display)==='none')return null;
 const animation=shadowAnimation(element.style.animation||style.animation,sequences);
 const activeBands=animation?.duration?bands:staticBands;
 let dy=0;
 if(animation){
  const {distance:[start,end],duration}=animation;
  dy=duration?start+(end-start)*((clock%duration)/duration):0;
 }
 const top=Math.floor(y+dy),fraction=y+dy-top,rows=[];
 let previousEdges=[],previousY=-2,previousRects=new Map();
 function emit(row,current,previous){
  if(row<0||row>=innerHeight)return;
  const rectangles=new Map();
  let a=0,b=0,left=Math.min(current[0]??Infinity,previous[0]??Infinity);
  while(a<current.length||b<previous.length){
   if(current[a]===left)a++;
   if(previous[b]===left)b++;
   const right=Math.min(current[a]??Infinity,previous[b]??Infinity);
   if(right===Infinity)break;
   const alpha=a%2?(b%2?1:1-fraction):b%2?fraction:0;
   if(alpha){
    const key=left+','+right+','+alpha;
    let rect=previousRects.get(key);
    if(rect&&rect[1]+rect[3]===row)rect[3]++;
    else{
     if(rows.length>=maxShadowRows)throw Error('CSS box-shadow row limit');
     rect=[left,row,right-left,1,...color,alpha];
     rows.push(rect);
    }
    rectangles.set(key,rect);
   }
   left=right;
  }
  previousRects=rectangles;
 }
 const first=firstShadowBand(activeBands,(fraction?-1:0)-top);
 for(let i=first;i<activeBands.length&&activeBands[i][0]+top<innerHeight;i++){
  const [band,current]=activeBands[i],row=band+top;
  if(fraction&&row>previousY+1)emit(previousY+1,[],previousEdges);
  emit(row,current,fraction&&row===previousY+1?previousEdges:[]);
  previousEdges=current;
  previousY=row;
 }
 if(fraction)emit(previousY+1,[],previousEdges);
 return rows.length?['css-rects',opacity,'source-over',rows]:null;
}
globalThis.__ls_initDom=html=>{
 html=String(html);
 const rules=Object.create(null),shapeRules=[],sequences=Object.create(null),shadowSequences=Object.create(null);
 const rasterAnimations=new Map();
 let shapeRuleLimit=false;
 for(const {tag,attrs,css} of documentTags(html))if(tag==='style'){
  const {media,type}=attributes(attrs);
  if(!viewportStylesheet(media,type))continue;
  viewportCssBlocks(withoutCssComments(css),(selector,text)=>{
   cssIdRule(selector,text,rules);
   rasterKeyframes(selector,text,rasterAnimations);
   if(shapeRuleLimit)return;
   const keyframe=/^@(?:-webkit-)?keyframes\s+([\w-]+)$/i.exec(selector);
   if(keyframe){
    const sequence=transformSequence(text,value=>Number(rotateCss.exec(value)?.[1]));
    if(sequence)sequences[keyframe[1]]=sequence;
    const translation=transformSequence(text,value=>{
     const match=translateYCss.exec(value);
     return match?integerPixel(match[1]):value==='none'?0:NaN;
    },true);
    if(translation)shadowSequences[keyframe[1]]=translation;
    else delete shadowSequences[keyframe[1]];
    return;
   }
   if(selector.startsWith('@'))return;
   const declarations=shapeDeclarations(text);
   if(!declarations.length)return;
   for(const entry of shapeSelectorList(selector)){
    const parsed=shapeSelector(entry);
    if(!parsed)continue;
    if(shapeRules.length>=512){shapeRules.length=0;shapeRuleLimit=true;break;}
    shapeRules.push({...parsed,declarations});
   }
  });
 }
 // Structural positions can depend on siblings that have yet to be attached.
 // Live paint and style query the full rules after the DOM has been built.
 const startupShapeRules=shapeRules.filter(rule=>!rule.structural);
 let count=0,authoredCount=0,authoredTextCount=0,shapeGroups=0,cachedShapeDraws=0,shadowLayers=0,inHead=false;
 const startupEllipses=new Map();
 let bodyFlow=shadowFlow(computedShapes(body,startupShapeRules),{x:0,nextY:0},true);
 const authoredStack=[],templateStack=[];
 function closeAuthoredElement(){
  const {flow,flowParent}=authoredStack.pop();
  if(flow)flowParent.nextY=flow.end??flow.nextY+flow.paddingBottom;
 }
 for(const {tag,attrs,closing,text,comment,rawText} of documentTags(html,true)){
  const inertParent=templateStack.at(-1)?.element;
  if(inertParent&&closing){
   for(let i=templateStack.length-1;i>=0;i--){
    const open=templateStack[i].tag;
    if(open===tag){templateStack.length=i;break;}
    if(open==='template')break;
   }
   continue;
  }
  if(tag==='template'){
   if(closing)continue;
   if(++authoredCount>domNodeLimit)throw Error('DOM element limit');
   const element=new LocalTemplateElement();
   element.__attributes=attributes(attrs);
   const parent=inertParent??authoredStack.at(-1)?.element??(inHead?head:body);
   attachNode(parent,element);
   templateStack.push({tag,element:element.content});
   continue;
  }
  if(tag==='script'&&rawText!==undefined){
   if(++authoredCount>domNodeLimit)throw Error('DOM element limit');
   const element=new LocalScriptElement();
   element.__attributes=attributes(attrs);
   const parent=inertParent??authoredStack.at(-1)?.element??(inHead?head:body);
   attachNode(parent,element);
   const content=rawText.replace(/\r\n?/g,'\n').replaceAll('\0','\ufffd');
   if(content&&authoredTextCount++<domNodeLimit)
    attachNode(element,new CharacterNode(3,'#text',content));
   continue;
  }
  if(inertParent){
   if(text!==undefined||comment!==undefined){
    if(authoredTextCount++<domNodeLimit)attachNode(inertParent,comment===undefined?
     new CharacterNode(3,'#text',attributeText(text)):new CharacterNode(8,'#comment',comment));
    continue;
   }
   if(++authoredCount>domNodeLimit)throw Error('DOM element limit');
   const props=attributes(attrs);
   const dimension=(name,fallback)=>/^\s*[0-9]+\s*$/.test(props[name]??'')?
    Math.min(Number(props[name]),4294967295):fallback;
   const element=tag==='canvas'?new Canvas('',null,[dimension('width',300),dimension('height',150)]):
    documentRoot.createElement(tag);
   element.__attributes=props;
   deferTemplateMedia(element);
   attachNode(inertParent,element);
   if(rawText!==undefined){
    const content=/^(?:title|textarea)$/.test(tag)?attributeText(rawText):rawText;
    if(content&&authoredTextCount++<domNodeLimit)attachNode(element,new CharacterNode(3,'#text',content));
   }else if(!voidTags.test(tag)&&!/\/\s*$/.test(attrs))templateStack.push({tag,element});
   continue;
  }
  if(text!==undefined){
   const parent=authoredStack.at(-1)?.element;
   if(!inHead&&parent&&authoredTextCount<domNodeLimit){
    ++authoredTextCount;
    attachNode(parent,new CharacterNode(3,'#text',attributeText(text)));
   }
   continue;
  }
  if(tag==='head'){
   inHead=!closing;
   if(inHead){
    head.__attributes=attributes(attrs);
   }
   continue;
  }
  if(tag==='html'){
   if(!closing){
    const a=attributes(attrs);
    documentElement.__attributes=a;
   }
   continue;
  }
  if(tag==='body')inHead=false;
  if(closing){
   for(let i=authoredStack.length-1;i>=0;i--)if(authoredStack[i].tag===tag){
    while(authoredStack.length>i)closeAuthoredElement();
    break;
   }
   continue;
  }
  if(inHead&&tag==='base'){
   if(++authoredCount>domNodeLimit)throw Error('DOM element limit');
   const base=new LocalLinkElement('','BASE');
   base.__attributes=attributes(attrs);
   attachNode(head,base);
   continue;
  }
  if(skippedTags.test(tag)||inHead&&/^(?:link|meta)$/.test(tag))continue;
  const a=attributes(attrs),canvas=tag==='canvas',image=tag==='img',video=tag==='video';
  if(tag==='body'){
   body.__attributes=a;
   const inline=!shapeRuleLimit&&a.style&&shapeDeclarations(withoutCssComments(a.style));
   bodyCss=cascadedShapes(body,startupShapeRules,inline);
   bodyFlow=shadowFlow(computedShapes(body,startupShapeRules,inline),{x:0,nextY:0},true);
   continue;
  }
  if((tag==='option'||tag==='optgroup')&&authoredStack.at(-1)?.tag==='option')closeAuthoredElement();
  if(tag==='optgroup'&&authoredStack.at(-1)?.tag==='optgroup')closeAuthoredElement();
  const ancestor=authoredStack[authoredStack.length-1];
  const activeGroup=ancestor&&ancestor.group;
  const parent=ancestor?ancestor.element:body;
  if(++authoredCount>domNodeLimit)throw Error('DOM element limit');
  if(!image&&voidTags.test(tag)){
   const element=formElement(tag)??new Element(a.id||'',tag.toUpperCase());
   element.__attributes=a;
   attachNode(parent,element);
   continue;
  }
  const rule=rules[a.id],inline=Object.create(null);
  if((a.id||canvas||image)&&a.style)cssDeclarations(withoutCssComments(a.style),inline);
  const wrapper=!!a.id&&!canvas&&!image;
  const viewport=wrapper&&fixedViewport(Object.assign(Object.create(null),rule&&rule.base,inline));
  const backdrop=viewport||wrapper&&rule&&rule.themes.length&&mayMatchCss(rule,inline,'position',/^fixed$/i)&&
   cssSides.every(side=>mayMatchCss(rule,inline,side,cssZero));
  const group=wrapper&&mayMatchCss(rule,inline,'isolation',/^isolate$/i);
  const fixedImage=wrapper&&!backdrop&&!group&&parent===body&&
   mayMatchCss(rule,inline,'position',/^fixed$/i)&&mayMatchCss(rule,inline,'backgroundImage',/^url\(/i);
  const authored={tagName:tag.toUpperCase(),id:a.id,className:a.class,__attributes:a,__parent:parent};
  const style=!shapeRuleLimit&&(startupShapeRules.length||a.style)?
   computedShapes(authored,startupShapeRules,a.style&&shapeDeclarations(withoutCssComments(a.style))):null;
  const div=tag==='div',flowParent=ancestor?ancestor.flow:bodyFlow;
  const flow=div&&shadowFlow(style||{},flowParent);
  if(flowParent&&!flow&&style?.display!=='none'&&style?.position!=='absolute'&&style?.position!=='fixed')flowParent.nextY=NaN;
  const shadow=flow&&style&&shadowLayers<maxShadowLayers&&shadowGeometry(authored,style,startupShapeRules,shadowSequences,flow);
  const shapeGroup=div&&style&&shapeGroupRoot(style);
  const maskGroup=div&&style&&parent===body&&assetMaskGroupRoot(style);
  const maskChild=div&&style&&parent.__assetMaskGroup&&assetMaskChild(style);
  const box=div&&style&&!maskChild&&startupEllipses.has(parent)&&ellipseBox(style,innerWidth,innerHeight);
  const rendered=canvas||image||video||backdrop||group||fixedImage||shapeGroup||box||shadow||maskGroup||maskChild;
  if(rendered&&++count>1024)throw Error('DOM layer/image limit');
  const c=canvas?new Canvas():image?new LocalImage():video?new LocalVideo():tag==='a'?new LocalLinkElement():
   formElement(tag)??new Element();
  c.tagName=authored.tagName;
  c.__attributes=a;
  attachNode(parent,c);
  inlineStyleState.get(c.style).loading=true;
  Object.assign(c.style,inline);
  resetComputedInline(c.style);
  if(!rendered){
   if(!/\/\s*$/.test(attrs))authoredStack.push({tag,group:activeGroup,element:c,flow,flowParent});
   continue;
  }
  c.__cssRule=rule;
  if(fixedImage){
   hasFixedOverlay=true;
   c.__fixedImage=true;
   c.__fixedImageBoxStyle=style&&Object.keys(style).some(name=>unsupportedFixedBox.test(name));
  }
  if(canvas&&activeGroup){
   c.__authoredGroup=activeGroup;
   activeGroup.__hasAuthoredCanvas=true;
  }
  if(canvas||image)for(const size of ['width','height']){
   if(a[size]!==undefined&&/^\s*[0-9]+\s*$/.test(a[size]))c[size]=a[size];
  }
  if(backdrop){
   Object.defineProperty(c.style,'background',{
    get(){return this.backgroundImage;},
    set(value){if(value===undefined)delete this.backgroundImage;else this.backgroundImage=value;},
    enumerable:true,configurable:true,
   });
   c.__backdrop=true;
   if(viewport)c.__viewport={text:undefined,gradient:null};
  }
  if(group&&activeGroup)c.__nestedGroup=activeGroup.__nestedGroup=true;
  if(shapeGroup){
   c.__shapeStyle=style;
   startupEllipses.set(c,[]);
  }
  if(maskGroup)c.__assetMaskGroup={style,children:[],sequences};
  if(maskChild&&parent.__assetMaskGroup.children.length<64){
   const children=parent.__assetMaskGroup.children;
   if(!children.length){shapeGroups++;hasFixedOverlay=true;}
   children.push({element:c,style});
  }
  if(box){
   const children=startupEllipses.get(parent);
   const radial=shapeRadial(style);
   const fill=shapeFill(style,radial),border=shapeColor(style['border-color']);
   const beforeStyle=computedShapes(c,startupShapeRules,null,'before');
   const beforeFill=shapeFill(beforeStyle);
   const before=beforeFill&&/^(?:""|'')$/.test(beforeStyle.content)?
    {style:beforeStyle,fill:beforeFill,inset:shapeInset(beforeStyle['box-shadow'])}:null;
   const animation=orbitRotation(style,sequences);
   const afterStyle=computedShapes(c,startupShapeRules,null,'after');
   const after=shapeOuter(afterStyle,style,sequences,animation);
   const mask=cachedShapeDraws<maxCachedShapeDraws&&shapeMask(style,beforeStyle,afterStyle,animation);
   const glow=!mask&&cachedShapeDraws<maxCachedShapeDraws&&shapeGlow(style,parent.__shapeStyle,box);
   const startupPaint=!!(fill?.[3]||box.stroke&&border?.[3]||before||after||mask||glow);
   // Keep paintable shapes when a group reaches its existing candidate limit.
   const replace=children.length===maxGroupEllipses&&startupPaint?children.findIndex(child=>!child.startupPaint):-1;
   if(children.length<maxGroupEllipses||replace>=0){
    if(mask||glow)cachedShapeDraws++;
    if(!children.length)shapeGroups++;
    if(replace>=0)children.splice(replace,1);
    children.push({element:c,before,after,mask,glow,animation,startupPaint});
   }
  }
  if(shadow){c.__shadowGeometry=shadow;shadowLayers++;}
  if(backdrop||group||fixedImage||shapeGroup||shadow||maskGroup)authoredPaintRoots.add(c);
  if(!voidTags.test(tag)&&!/\/\s*$/.test(attrs))authoredStack.push({tag,group:group?c:activeGroup,element:c,flow,flowParent});
  if(image&&a.src!==undefined)c.src=a.src;
  if(video&&a.src!==undefined)c.load();
 }
 for(const [group,children] of startupEllipses){
  const reference=new WeakRef(group);
  for(const {element,...descriptors} of children)authoredEllipseStyles.set(element,{group:reference,...descriptors});
 }
 authoredStyleRules=shapeRules;
 authoredRasterKeyframes=rasterAnimations;
 mountedStyleCache=undefined;
 if(!Object.keys(bodyCss).length)bodyCss=cascadedShapes(body,shapeRules);
 return paintRoots().filter(c=>c instanceof Canvas||c instanceof LocalVideo||c.__viewport).length+shapeGroups+shadowLayers+Number(!!bodyGradient(shapeBodyBackground()));
};
function webPropertyDefaults(properties){
 if(!properties||typeof properties!=='object'||Array.isArray(properties))return properties;
 // Wallpaper Engine delivers startup properties in lexicographic key order.
 return Object.fromEntries(Object.keys(properties).sort().map(name=>{
  const definition=properties[name];
  // Older projects can store boolean defaults as strings in project.json.
  if(definition?.type==='bool'&&(definition.value==='true'||definition.value==='false')){
   return [name,{...definition,value:definition.value==='true'}];
  }
  return [name,definition];
 }));
}
function validWebSetting(definition,value){
 switch(definition.type){
  case 'bool':return typeof value==='boolean';
  case 'slider':
   return Number.isFinite(value)&&Math.abs(value)<=1e9&&
    (definition.min===undefined||Number.isFinite(definition.min)&&value>=definition.min)&&
    (definition.max===undefined||Number.isFinite(definition.max)&&value<=definition.max);
  case 'color':{
   if(typeof value!=='string'||value.length>96||!value.trim())return false;
   const channels=value.trim().split(/\s+/);
   return channels.length===3&&channels.every(channel=>
    /^[+-]?(?:\d+(?:\.\d*)?|\.\d+)(?:[eE][+-]?\d+)?$/.test(channel)&&Number(channel)>=0&&Number(channel)<=1);
  }
  case 'combo':return (typeof value==='string'||Number.isFinite(value))&&definition.options.includes(value);
  case 'textinput':return typeof value==='string'&&value.length<=16384;
  default:return false;
 }
}
globalThis.__ls_web_queue_settings=batch=>{
 if(!ready||!batch||typeof batch!=='object'||Array.isArray(batch))
  throw new TypeError('Invalid Web settings batch');
 const keys=Object.keys(batch);
 if(keys.length>128)throw new RangeError('Web settings batch limit');
 const candidate=new Map(pendingWebSettings);
 for(const key of keys){
  const definition=webSettingDeclarations.get(key),value=batch[key];
  if(!definition||!validWebSetting(definition,value))
   throw new TypeError('Invalid Web setting: '+key);
  if(value===webSettingValues.get(key))candidate.delete(key);
  else candidate.set(key,value);
 }
 if(candidate.size>128)throw new RangeError('Pending Web settings limit');
 pendingWebSettings=candidate;
 return true;
};
function notifyWallpaperProperty(name,value){
 const listener=globalThis.wallpaperPropertyListener;
 const callback=listener?.[name];
 if(typeof callback!=='function')return false;
 Reflect.apply(callback,listener,[value]);
 return true;
}
function deliverLiveWebSettings(){
 const listener=globalThis.wallpaperPropertyListener,callback=listener?.applyUserProperties;
 if(!initialUserDelivered||!pendingWebSettings.size||typeof callback!=='function')return;
 const updates=pendingWebSettings;
 pendingWebSettings=new Map();
 const payload=[];
 for(const key of [...updates.keys()].sort()){
  const value=updates.get(key),property={type:webSettingDeclarations.get(key).type,value};
  webSettingValues.set(key,value);
  if(key==='e6Musicbool'&&savedMusicProperty){
   savedMusicProperty={...savedMusicProperty,value};
   continue;
  }
  payload.push([key,property]);
 }
 if(payload.length)Reflect.apply(callback,listener,[Object.fromEntries(payload)]);
}
function deliverInitialUserProperties(){
 if(!initialUserDelivered&&notifyWallpaperProperty('applyUserProperties',initialWebProperties)){
  initialUserDelivered=true;
  initialWebProperties=undefined;
  return true;
 }
 return false;
}
function validatePlaybackFps(fps){
 if(!Number.isInteger(fps)||fps<1||fps>60)throw new RangeError('Web playback FPS must be an integer from 1 to 60');
}
function updatePlaybackFps(fps){
 if(fps===playbackFps)return;
 if(notifyWallpaperProperty('applyGeneralProperties',{fps}))initialFpsDelivered=true;
 playbackFps=fps;
}
globalThis.__ls_webPlayback=(paused,fps)=>{
 if(typeof paused!=='boolean')throw new TypeError('Web playback pause state must be boolean');
 validatePlaybackFps(fps);
 // A general settings callback can restart its render loop. Notify the
 // authored pause handler afterwards when FPS and pause change together.
 updatePlaybackFps(fps);
 if(paused!==playbackPaused){
  notifyWallpaperProperty('setPaused',paused);
  playbackPaused=paused;
 }
};
globalThis.__ls_ready=(properties,fps=30)=>{
 if(ready)return;
 validatePlaybackFps(fps);
 ready=true;
 initialWebProperties=webPropertyDefaults(properties);
 if(initialWebProperties&&typeof initialWebProperties==='object'&&!Array.isArray(initialWebProperties)){
  for(const [key,definition] of Object.entries(initialWebProperties)){
   if(!definition||typeof definition!=='object'||Array.isArray(definition)||
      !Object.hasOwn(definition,'type')||!Object.hasOwn(definition,'value'))continue;
   const {type,min,max}=definition;
   const options=Array.isArray(definition.options)?definition.options.filter(option=>
    option&&typeof option==='object'&&Object.hasOwn(option,'value')&&
    (typeof option.value==='string'||Number.isFinite(option.value))).map(option=>option.value):[];
   webSettingDeclarations.set(key,{type,min,max,options});
   webSettingValues.set(key,definition.value);
  }
 }
 const musicProperty=initialWebProperties?.e6Musicbool;
 if(musicProperty&&typeof musicProperty==='object'){
  savedMusicProperty=musicProperty;
  initialWebProperties.e6Musicbool={...musicProperty,value:false};
 }
 deliverInitialUserProperties();
 updatePlaybackFps(fps);
 changeDocumentReadiness('interactive');
 dispatchWebEvent(documentRoot,new WebEvent('DOMContentLoaded',{bubbles:true}),true);
 maybeLoaded();
 advanceRasterAnimations(domMediaStyles(mountedStyles()));
};
function hasWebPaintSources(){return paintRoots().some(element=>!(element instanceof LocalImage))||
 hasPositionedText()||hasLateImageLayer()||!!bodyGradient(shapeBodyBackground());}
globalThis.__ls_hasRenderStartup=()=>hasWebPaintSources()||
 queuedFrames.size>0||timers.length>0||imageQueue.length>0||!!imageTimer||hasIntersectionObservations();
function fireWebTimer(timer){
 // Keep interval deadlines on their original schedule and coalesce missed
 // firings into one call per frame.
 if(timer.period){
  const elapsed=Math.floor((clock-timer.next)/timer.period)+1;
  const next=timer.next+elapsed*timer.period;
  timer.next=next>clock?next:next+timer.period;
 }else timers=timers.filter(entry=>entry!==timer);
 if(typeof timer.fn!=='function')throw Error('String timers are unsupported');
 timer.fn(...timer.args);
}
function deliverPendingWebProperties(){
 const userDelivered=deliverInitialUserProperties();
 if(!initialFpsDelivered&&playbackFps!==undefined){
  initialFpsDelivered=notifyWallpaperProperty('applyGeneralProperties',{fps:playbackFps});
  return userDelivered||initialFpsDelivered;
 }
 return userDelivered;
}
globalThis.__ls_webStartupTask=(bootstrapDom=false)=>{
 if(bootstrapDom){
  if(deliverPendingWebProperties())return true;
  if(hasWebPaintSources())return false;
  sampleIntersectionObservers(clock);
 }
 const task=timers.find(timer=>!timer.period&&timer.next<=clock);
 if(!task)return false;
 fireWebTimer(task);
 return true;
};
let pendingWebPointer,neutralWebPointerTicks=60;
globalThis.__ls_web_pointer=(x,y)=>{
 if(!ready||!Number.isFinite(x)||!Number.isFinite(y)||x<0||x>1||y<0||y>1)return false;
 pendingWebPointer=[x,y];
 return true;
};
function validWebAudioSpectrum(spectrum){
 if(!Array.isArray(spectrum)||spectrum.length!==128)return false;
 for(let i=0;i<128;++i){
  const value=spectrum[i];
  if(!Number.isFinite(value)||value<0||value>1)return false;
 }
 return true;
}
function deliverWebAudio(spectrum){
 let failed=false,error;
 for(const listener of [...webAudioListeners]){
  try{listener(spectrum.slice());}
  catch(cause){if(!failed){failed=true;error=cause;}}
 }
 if(failed)throw error;
}
globalThis.__ls_tick=(ms,spectrum)=>{
 if(playbackPaused)return;
 clock=ms;
 if(ready){
  deliverPendingWebProperties();
  deliverLiveWebSettings();
  const validSpectrum=validWebAudioSpectrum(spectrum);
  if(validSpectrum)hasAudioSpectrum=true;
  if(hasAudioSpectrum&&savedMusicProperty&&
     notifyWallpaperProperty('applyUserProperties',{e6Musicbool:savedMusicProperty}))
   savedMusicProperty=undefined;
  if(validSpectrum)deliverWebAudio(spectrum);
 }
 const due=timers.filter(t=>t.next<=clock).slice(0,64);
 for(const timer of due){
  if(timers.includes(timer))fireWebTimer(timer);
 }
 if(pendingWebPointer){
  const [x,y]=pendingWebPointer;
  pendingWebPointer=undefined;
  neutralWebPointerTicks=0;
  dispatchWebMouseMove(x,y);
 }else if(ready&&neutralWebPointerTicks>0){
  --neutralWebPointerTicks;
  // Some interactive wallpapers initialize their effect only after the first
  // mousemove. Wait for a listener on the real center hit path before seeding.
  if(webPointerSubscriptions||typeof globalThis.onmousemove==='function')dispatchWebMouseMove(.5,.5,true);
 }
 // Keep pending callbacks cancellable during dispatch. New requests join the
 // following frame, and the first callback error is reported after dispatch.
 activeFrames=queuedFrames;
 queuedFrames=new Map();
 let failed=false,error;
 for(const [handle,callback] of activeFrames){
  activeFrames.delete(handle);
  try{callback(ms);}
  catch(exception){
   if(!failed){failed=true;error=exception;}
  }
 }
 activeFrames=undefined;
 try{deliverResizeObservers();}
 catch(exception){if(!failed){failed=true;error=exception;}}
 try{sampleIntersectionObservers(ms);}
 catch(exception){if(!failed){failed=true;error=exception;}}
 if(failed)throw error;
};
function cssText(element,name,classes){
 const value=cssValue(element,name,classes);
 return typeof value==='string'?value.trim().toLowerCase():'';
}
function opacityValue(value){
 return Math.max(0,Math.min(1,value==null||!Number.isFinite(+value)?1:+value));
}
function layerOpacity(element,classes){return opacityValue(cssValue(element,'opacity',classes));}
function cssBlend(element,classes){
 const blend=cssText(element,'mixBlendMode',classes);
 return blend==='screen'||blend==='multiply'?blend:null;
}
const canvasPixels=new RegExp('^('+cssNumber+')px$','i');
function canvasLayer(element,classes,blend,raster,stackStyle){
 const styled=raster?.media.has(element);
 const ordered=stackStyle?.(element);
 const placed=ordered&&/^(?:absolute|fixed)$/.test(ordered.position);
 const live=styled?raster.styleFor(element):placed?ordered:
  lateLayerStyle(element)||(hasLateAncestor(element)?mediaStyle(element):null);
 if(live){
  const placement=mediaBox(element,element.width,element.height,live,styled?raster.styleFor:placed?stackStyle:mediaStyle,
   styled,styled?raster:null);
  if(!placement)return null;
  const mode=live['mix-blend-mode'];
  if(mode==='normal')blend='source-over';
  else if(mode==='screen'||mode==='multiply'||mode==='color')blend=mode;
  const row=[element.__h,placement.opacity,blend,[...placement.box,Number(live['image-rendering']!=='pixelated')]];
  return styled?placeMediaRow(row,placement):row;
 }
 const layer=[element.__h,layerOpacity(element,classes),blend];
 if(cssText(element,'position',classes)!=='absolute')return layer;
 const rect=['left','top','width','height'].map(name=>{
  const value=cssText(element,name,classes);
  if(value.length>64)return NaN;
  return cssZero.test(value)?0:Number(canvasPixels.exec(value)?.[1]);
 });
 if(!rect.every(value=>Number.isFinite(value)&&Math.abs(value)<=65536)||rect[2]<0||rect[3]<0)return layer;
 const mode=cssText(element,'mixBlendMode',classes);
 if(mode==='normal')layer[2]='source-over';
 else if(mode==='color')layer[2]='color';
 layer.push([...rect,Number(cssText(element,'imageRendering',classes)!=='pixelated')]);
 return layer;
}
const backdropUrl=/^url\(\s*(?:"([^"\\]+)"|'([^'\\]+)'|([^\s()"'\\]+))\s*\)$/i;
const cssEmbeddedBackgrounds=new WeakMap(),cssBlobRasters=new WeakMap(),cssDataRasters=new Map();
const cssEmbeddedDecodeQueue=[];
let cssEmbeddedDecodeBytes=0,cssEmbeddedDecodeScheduled=false;
function decodeNextCssEmbedded(){
 cssEmbeddedDecodeScheduled=false;
 const {bytes,read,entry}=cssEmbeddedDecodeQueue.shift();
 cssEmbeddedDecodeBytes-=bytes;
 try{
  const raster=read();
  if(raster){
   const [h,width,height]=raster;
   entry.resource={h,width,height};
  }
 }catch(e){} // Invalid or over-budget images leave this layer empty.
 if(cssEmbeddedDecodeQueue.length)scheduleCssEmbeddedDecode();
}
function scheduleCssEmbeddedDecode(){
 if(!cssEmbeddedDecodeScheduled){
  try{queueWebTask(decodeNextCssEmbedded,0);}catch(e){return false;}
  cssEmbeddedDecodeScheduled=true;
 }
 return true;
}
function enqueueCssEmbedded(bytes,read){
 if(cssEmbeddedDecodeQueue.length>=maxObjectURLs||bytes>maxObjectURLBytes-cssEmbeddedDecodeBytes||
    !scheduleCssEmbeddedDecode())return null;
 const entry={resource:null};
 cssEmbeddedDecodeQueue.push({bytes,read,entry});
 cssEmbeddedDecodeBytes+=bytes;
 return entry;
}
function selectCssEmbeddedImage(path,element){
 const selected=cssEmbeddedBackgrounds.get(element);
 if(path&&selected?.path===path)return selected.entry.resource;
 cssEmbeddedBackgrounds.delete(element);
 let entry;
 if(isObjectURL(path)){
  const blob=lookupObjectURL(path);
  if(!blob)return null;
  entry=cssBlobRasters.get(blob);
  if(!entry){
   entry=enqueueCssEmbedded(blob.buffer.byteLength,()=>blobBitmapSource(blob));
   if(!entry)return null;
   cssBlobRasters.set(blob,entry);
  }
 }else if(path&&rasterDataURL.test(path)){
  entry=cssDataRasters.get(path)?.deref();
  if(!entry){
   entry=enqueueCssEmbedded(webTextBytes(path),()=>rasterDataSource(path));
   if(!entry)return null;
  }
  // Bound key storage. Active users retain decoded pixels via their own entry.
  cssDataRasters.delete(path);
  if(cssDataRasters.size>=16)cssDataRasters.delete(cssDataRasters.keys().next().value);
  cssDataRasters.set(path,new WeakRef(entry));
 }
 if(!entry)return null;
 // Keep a selected image available across revocation without retaining its bytes.
 cssEmbeddedBackgrounds.set(element,{path,entry});
 return entry.resource;
}
function cssImageResource(text,mask=false,element=null){
 const url=typeof text==='string'&&text.length<=8208?backdropUrl.exec(text.trim()):null;
 const path=url&&(url[1]||url[2]||url[3]);
 const embedded=element&&!mask?selectCssEmbeddedImage(path,element):null;
 if(isObjectURL(path)||path&&rasterDataURL.test(path))return embedded;
 if(!path)return null;
 const inline=mask?null:inlineCssImages?.get(path);
 if(inline)return inline;
 const localAbsolute=/^file:\/\/\/wallpaper\//i.test(path);
 if((!localAbsolute&&/^[a-z][a-z0-9+.-]*:/i.test(path))||(mask&&path.includes('#')))return null;
 try{return imageResources?.[resolveDocumentResource(path,imageEntry).name.toLowerCase()];}catch(e){return null;}
}
function rasterBackgroundResources(value,embeddedElement=null){
 const list=cssBackgroundList(value);
 return list?.map(image=>{
  if(backgroundGradientImage(image,list.length>1)){
   const gradient=backgroundGradientDefinition(image);
   return gradient?{gradient}:null;
  }
  return cssImageResource(image,false,list.length===1?embeddedElement:null);
 })??[];
}
function backgroundGradientImage(value,allowRadial){
 return (allowRadial?/^(?:linear|radial|conic)-gradient\(/i:/^(?:linear|conic)-gradient\(/i).test(value);
}
function backdropLayer(element,classes){
 if(cssText(element,'display',classes)==='none')return null;
 const opacity=layerOpacity(element,classes);
 if(!opacity)return null;
 if(cssText(element,'position',classes)!=='fixed'||
    !cssSides.every(side=>cssZero.test(cssText(element,side,classes))))return null;
 if(cssText(element,'backgroundRepeat',classes)!=='no-repeat'||
    !/^(?:center|50%)(?:\s+(?:center|50%))?$/.test(cssText(element,'backgroundPosition',classes)))return null;
 const size=cssText(element,'backgroundSize',classes);
 const fit=size==='cover'||size==='contain'?size:/^100%\s+100%$/.test(size)?'stretch':null;
 if(!fit)return null;
 const resource=cssImageResource(cssValue(element,'backgroundImage',classes));
 return resource?['image',opacity,'source-over',resource.h,resource.width,resource.height,fit]:null;
}
function maskLength(text,extent){
 return cssLength(text,extent,NaN,true);
}
function fixedImageAxis(start,end,size,extent,center=false){
 const inputs=[start,end,size];
 if(inputs.some(value=>value.length>64))return null;
 const first=maskLength(start,extent),last=maskLength(end,extent),length=maskLength(size,extent);
 const values=[first,last,length];
 if(inputs.some((value,i)=>value&&value!=='auto'&&!Number.isFinite(values[i])))return null;
 if(Number.isFinite(length)){
  if(Number.isFinite(first))return [first,length];
  if(Number.isFinite(last))return [extent-last-length,length];
  if(center)return [(extent-length)/2,length];
 }else if(Number.isFinite(first)&&Number.isFinite(last)){
  return [first,extent-first-last];
 }
 return null;
}
const unsupportedFixedBox=/^(?:margin|padding|border|min-?(?:width|height)|max-?(?:width|height)|overflow|zoom|background-?(?:origin|clip))/i;
function fixedImageLayer(element,classes,stacked=false){
 const value=name=>cssText(element,name,classes);
 const display=value('display'),position=value('backgroundPosition');
 const transform=value('transform'),animation=value('animation'),zIndex=value('zIndex'),blend=value('mixBlendMode');
 if(element.__parent!==body||element.children.length||display&&display!=='block'||
    value('position')!=='fixed'||value('backgroundRepeat')!=='no-repeat'||value('backgroundSize')!=='contain'||
    !/^(?:|0(?:%|px)?\s+0(?:%|px)?|left\s+top|center(?:\s+center)?)$/.test(position)||
    transform&&transform!=='none'||animation&&animation!=='none'||!stacked&&zIndex&&zIndex!=='auto'||
    blend&&blend!=='normal'||element.__fixedImageBoxStyle||
    Object.keys(element.style).some(name=>unsupportedFixedBox.test(name)))return null;
 const opacity=layerOpacity(element,classes),resource=cssImageResource(cssValue(element,'backgroundImage',classes));
 if(!opacity||!resource)return null;
 const horizontal=fixedImageAxis(value('left'),value('right'),value('width'),innerWidth);
 const vertical=fixedImageAxis(value('top'),value('bottom'),value('height'),innerHeight);
 if(!horizontal||!vertical)return null;
 const [x,w]=horizontal,[y,h]=vertical;
 if(!(w>0&&w<=65536&&h>0&&h<=65536))return null;
 const scale=Math.min(w/resource.width,h/resource.height);
 const width=resource.width*scale,height=resource.height*scale,center=position.startsWith('center');
 const left=x+(center?(w-width)/2:0),top=y+(center?(h-height)/2:0);
 if(Math.abs(left)>65536||Math.abs(top)>65536)return null;
 // This is an immutable image handle and the same placed draw as Canvas.
 return [resource.h,opacity,'source-over',[left,top,width,height,1]];
}
function currentMaskStyle(element,base){
 const style={...base};
 for(const [property,value] of Object.entries(element.style)){
  const name=property.replace(/[A-Z]/g,letter=>'-'+letter.toLowerCase()).replace(/^-?webkit-/,'');
  if(shapeProperties.test(name)&&(typeof value==='string'||typeof value==='number')&&String(value).trim())
   style[name]=String(value).trim();
 }
 return style;
}
function maskBox(style,width,height,center,stacked=false){
 if(Object.keys(style).some(name=>/^(?:margin-|padding-|border-|box-shadow|zoom|(?:min|max)-|overflow-)/.test(name))||
    !stacked&&style['z-index']&&style['z-index']!=='auto'||style['mix-blend-mode']&&style['mix-blend-mode']!=='normal')return null;
 const x=fixedImageAxis(style.left||'',style.right||'',style.width||'',width,center);
 const y=fixedImageAxis(style.top||'',style.bottom||'',style.height||'',height,center);
 return x&&y&&x[1]>0&&y[1]>0?[x[0],y[0],x[1],y[1]]:null;
}
function assetMaskColor(text){
 if(typeof text!=='string'||text.length>128)return null;
 const color=shapeColor(text);
 return color?.[3]?'rgba('+color.join(',')+')':null;
}
function assetMaskRow(element,style,sequences,groupX,groupY,groupWidth,groupHeight){
 if(element.children.length||!assetMaskChild(style)||style.display==='none'||
    style['align-self']&&!/^(?:auto|center)$/.test(style['align-self'])||style.mask||
    style['mask-mode']&&!/^(?:match-source|alpha)$/.test(style['mask-mode'])||
    style['mask-origin']&&style['mask-origin']!=='border-box'||style['mask-clip']&&style['mask-clip']!=='border-box'||
    style['mask-composite']&&style['mask-composite']!=='add')return null;
 const alpha=opacityValue(style.opacity);
 const color=assetMaskColor(style.background||style['background-color']);
 const box=maskBox(style,groupWidth,groupHeight,true);
 const resource=cssImageResource(style['mask-image'],true);
 if(!alpha||!color||!box||!resource||
    style['background-image']&&style['background-image']!=='none'&&!assetMaskColor(style['background-image']))return null;
 const [left,top,boxWidth,boxHeight]=box;
 const size=style['mask-size']||'auto';
 let width=resource.width,height=resource.height;
 if(size==='contain'||size==='auto'&&resource.svg){
  const aspect=width/height;
  width=Math.min(boxWidth,boxHeight*aspect);
  height=Math.min(boxHeight,boxWidth/aspect);
 }else if(/^100%\s+100%$/.test(size)){
  width=boxWidth;height=boxHeight;
 }else if(size!=='auto')return null;
 const position=style['mask-position']||'';
 const repeat=style['mask-repeat']||'repeat';
 if(width>boxWidth||height>boxHeight||!/^(?:|0(?:%|px)?\s+0(?:%|px)?|left\s+top|center(?:\s+center)?)$/.test(position)||
    repeat!=='no-repeat'&&(repeat!=='repeat'||boxWidth-width>1e-9||boxHeight-height>1e-9))return null;
 const transform=shapeTransform(style,orbitRotation(style,sequences));
 const pivot=transform&&shapePivot(transform,boxWidth,boxHeight);
 if(!pivot)return null;
 const [px,py]=pivot;
 const centered=position.startsWith('center');
 const localX=(centered?boxWidth:width)/2-px,localY=(centered?boxHeight:height)/2-py;
 const angle=rotationAt(transform.animation,transform.angle),cos=Math.cos(angle),sin=Math.sin(angle);
 const cx=groupX+left+px+localX*cos-localY*sin,cy=groupY+top+py+localX*sin+localY*cos;
 if(!(Math.abs(cx)<=65536&&Math.abs(cy)<=65536&&width>=1/1024&&height>=1/1024&&width<=65536&&height<=65536))return null;
 return ['asset-mask',alpha,cx,cy,width,height,cos,sin,resource.h,color];
}
function assetMaskLayer(group,stacked=false){
 const {style:base,children,sequences}=group.__assetMaskGroup;
 const style=currentMaskStyle(group,base);
 const opacity=opacityValue(style.opacity);
 if(!opacity||group.__parent!==body||!assetMaskGroupRoot(style)||
    style.transform&&style.transform!=='none'||style.animation&&style.animation!=='none')return null;
 const box=maskBox(style,innerWidth,innerHeight,false,stacked);
 if(!box)return null;
 const rows=[];
 for(const {element,style:childStyle} of children)if(element.__parent===group){
  const row=assetMaskRow(element,currentMaskStyle(element,childStyle),sequences,...box);
  if(row)rows.push(row);
 }
 return rows.length?['css-shapes',opacity,'source-over',rows]:null;
}
const mediaCssNames=['display','visibility','opacity','position','left','top','right','bottom','width','height',
 'object-fit','filter','mix-blend-mode','background-color','background','isolation','overflow','overflow-x','overflow-y',
 'pointer-events','transform','transform-origin'].map(name=>[name,name.replace(/-([a-z])/g,(_,letter)=>letter.toUpperCase())]);
function mediaStyle(element){
 const live=lateLayerStyle(element);
 if(live)return live;
 const text=element.__attributes?.style;
 const inline=text?shapeDeclarations(withoutCssComments(text)):[];
 for(const [name,key] of mediaCssNames){
  if(!Object.hasOwn(element.style,key))continue;
  if(name==='overflow')inline.push(...shapeDeclarations('overflow:'+element.style[key]));
  else inline.push([name==='background'?'background-color':name,String(element.style[key]),false]);
 }
 return computedShapes(element,authoredStyleRules,inline);
}
function mediaAxis(style,start,end,size,extent,natural,applyLimits=false){
 const first=maskLength(style[start],extent),last=maskLength(style[end],extent);
 let length=maskLength(style[size],extent);
 if(!Number.isFinite(length))length=Number.isFinite(first)&&Number.isFinite(last)?extent-first-last:natural;
 if(applyLimits){
  const min=maskLength(style['min-'+size],extent),max=maskLength(style['max-'+size],extent);
  length=Math.max(Number.isFinite(min)?min:0,Math.min(Number.isFinite(max)?max:Infinity,length));
 }
 return [Number.isFinite(first)?first:Number.isFinite(last)?extent-last-length:0,length];
}
const identityMediaTransform=[1,0,0,1,0,0];
const rasterReferenceBox=[0,0,1,1];
function multiplyRasterTransform(outer,inner){
 if(!outer)return inner;
 const [a,b,c,d,tx,ty]=outer,[e,f,g,h,ux,uy]=inner;
 return [a*e+c*f,b*e+d*f,a*g+c*h,b*g+d*h,a*ux+c*uy+tx,b*ux+d*uy+ty];
}
function composeRasterTransform(outer,inner){
 const result=multiplyRasterTransform(outer,inner);
 return invertibleRasterTransform(result)?result:null;
}
function invertibleRasterTransform(matrix){
 const [a,b,c,d]=matrix,diagonal=a*d,cross=b*c;
 const minimum=Math.max(1e-8,4*Number.EPSILON*Math.max(Math.abs(diagonal),Math.abs(cross)));
 return matrix.every(value=>Number.isFinite(value)&&Math.abs(value)<=65536)&&
  Math.abs(diagonal-cross)>=minimum;
}
function axisMediaTransform([a,b,c,d]){
 return b===0&&c===0&&a>0&&d>0;
}
function rectanglePoints([left,top,right,bottom]){
 return [[left,top],[right,top],[right,bottom],[left,bottom]];
}
function inverseMediaTransform([a,b,c,d,tx,ty]){
 const det=a*d-b*c;
 return [d/det,-b/det,-c/det,a/det,(c*ty-d*tx)/det,(b*tx-a*ty)/det];
}
function clipRasterHalfPlane(points,distance){
 const result=[];
 let p=points[points.length-1],first=distance(p);
 for(const q of points){
  const second=distance(q);
  if((first>0&&second<0)||(first<0&&second>0)){
   const fraction=first/(first-second);
   result.push([p[0]+fraction*(q[0]-p[0]),p[1]+fraction*(q[1]-p[1])]);
  }
  if(second>=0)result.push(q);
  p=q;first=second;
 }
 return result;
}
function clipRasterOverflow(points,transform,box,clipX,clipY){
 const [a,b,c,d,tx,ty]=inverseMediaTransform(transform);
 const [x,y,width,height]=box;
 if(clipX){
  points=clipRasterHalfPlane(points,([u,v])=>a*u+c*v+tx-x);
  if(points.length)points=clipRasterHalfPlane(points,([u,v])=>x+width-(a*u+c*v+tx));
 }
 if(clipY&&points.length){
  points=clipRasterHalfPlane(points,([u,v])=>b*u+d*v+ty-y);
  if(points.length)points=clipRasterHalfPlane(points,([u,v])=>y+height-(b*u+d*v+ty));
 }
 // Clip intersections preserve winding. Discard zero-area edge contacts.
 if(points.length<3)return [];
 const [u,v]=points[0];
 let area=0;
 for(let i=1;i+1<points.length;i++){
  const [x0,y0]=points[i],[x1,y1]=points[i+1];
  area+=(x0-u)*(y1-v)-(x1-u)*(y0-v);
 }
 return area>1e-8?points:[];
}
function mediaBox(element,naturalWidth,naturalHeight,ownStyle,styleFor=mediaStyle,transformedBackground=false,raster=null){
 const ancestors=[];
 for(let node=element;node&&node!==body;node=node.parentElement)ancestors.unshift(node);
 const viewport=[0,0,innerWidth,innerHeight];
 const clip=[0,0,innerWidth,innerHeight];
 let box=viewport,positioned=viewport,opacity=1,fixedParent=viewport,transform=null,clipPolygon=null;
 const bodyStyle=styleFor(body);
 if(body.hidden||bodyStyle.display==='none'||bodyStyle.visibility==='hidden')return null;
 if(raster)opacity=opacityValue(sampleRasterStyle(body,bodyStyle,viewport,raster.animationFor(body)).opacity);
 for(const node of ancestors){
  const style=node===element?ownStyle:styleFor(node);
  if(node.hidden||style.display==='none'||style.visibility==='hidden')return null;
  const position=style.position;
  const parent=position==='fixed'?fixedParent:position==='absolute'?positioned:box;
  const [left,width]=mediaAxis(style,'left','right','width',parent[2],node===element?naturalWidth:parent[2],true);
  const [top,height]=mediaAxis(style,'top','bottom','height',parent[3],node===element?naturalHeight:parent[3],true);
  if(!(width>0&&height>0))return null;
  const x=parent[0]+left,y=parent[1]+top;
  if(Math.abs(x)>32768||Math.abs(y)>32768)return null;
  box=[x,y,width,height];
  const painted=raster?sampleRasterStyle(node,style,box,raster.animationFor(node)):style;
  const ownTransform=transformedBackground?rasterTransform(painted,box):null;
  if(ownTransform){
   transform=composeRasterTransform(transform,ownTransform);
   if(!transform)return null;
   fixedParent=box;
  }
  if(node!==element){
   const clipX=/^(?:hidden|clip)$/.test(style['overflow-x']),clipY=/^(?:hidden|clip)$/.test(style['overflow-y']);
   if(clipX||clipY){
    const matrix=transform||identityMediaTransform;
    if(clipPolygon||!axisMediaTransform(matrix)){
     clipPolygon=clipRasterOverflow(clipPolygon||rectanglePoints(clip),matrix,box,clipX,clipY);
     if(clipPolygon.length<3||clipPolygon.length>64)return null;
    }else{
     const [sx,,,sy,tx,ty]=matrix;
     if(clipX){clip[0]=Math.max(clip[0],sx*x+tx);clip[2]=Math.min(clip[2],sx*(x+width)+tx);}
     if(clipY){clip[1]=Math.max(clip[1],sy*y+ty);clip[3]=Math.min(clip[3],sy*(y+height)+ty);}
     if(transformedBackground&&(clip[0]>=clip[2]||clip[1]>=clip[3]))return null;
    }
   }
  }
  if(ownTransform||(position&&position!=='static'))positioned=box;
  opacity*=opacityValue(painted.opacity);
 }
 return opacity>0?{box,opacity,clip,transform,clipPolygon}:null;
}
function rasterLayoutReader(sheets=mountedStyles(),{entry}=rasterStyleEntries(sheets)){
 const layouts=new Map(),transforms=new Map(),matrices=new Map();
 const viewport=[0,0,innerWidth,innerHeight];
 function transformFor(box){
  if(!transforms.has(box))transforms.set(box,box.inline?null:rasterTransform(layoutRasterStyle(box,entry),box.borderBox));
  return transforms.get(box);
 }
 function matrixFor(layout){
  const pending=[];
  let box=layout;
  while(box&&!matrices.has(box)){
   pending.push(box);
   box=box.paintParent;
  }
  let matrix=matrices.get(box)??null;
  while(pending.length){
   box=pending.pop();
   const own=transformFor(box);
   if(own)matrix=multiplyRasterTransform(matrix,own);
   matrices.set(box,matrix);
  }
  return matrix;
 }
 const keywordFor=(element,name)=>computedValue(element,null,name,entry(element).style,sheets.all).trim().toLowerCase();
 return {viewport,transformFor,matrixFor,keywordFor,layoutFor:element=>resizeLayout(element,layouts,sheets.all,viewport,entry)};
}
function elementLayout(element){
 return computedConnected(element)?rasterLayoutReader().layoutFor(element):null;
}
function layoutRasterStyle(box,entry){
 const {style,animation}=entry(box.node);
 return sampleRasterStyle(box.node,style,box.borderBox,animation);
}
function elementClientRect(element){
 if(!computedConnected(element))return null;
 const {matrixFor,layoutFor}=rasterLayoutReader();
 const layout=layoutFor(element);
 return layout?.borderBox?transformedLayoutBox(layout.borderBox,matrixFor(layout)):null;
}
function transformedLayoutBox(box,matrix){
 if(!matrix||!matrix.every(Number.isFinite))return box;
 const [a,b,c,d,tx,ty]=matrix,[x,y,w,h]=box;
 const [dx,dy,ux,uy]=[a*w,b*w,c*h,d*h];
 const bounds=[a*x+c*y+tx+Math.min(0,dx)+Math.min(0,ux),
  b*x+d*y+ty+Math.min(0,dy)+Math.min(0,uy),Math.abs(dx)+Math.abs(ux),Math.abs(dy)+Math.abs(uy)];
 return bounds.every(Number.isFinite)?bounds:box;
}
function elementClientSize(element,axis,viewportSize){
 const layout=elementLayout(element);
 if(!layout?.paddingBox)return 0;
 if(element===documentElement)return Math.round(viewportSize);
 return layout.inline?0:Math.round(layout.paddingBox[axis]);
}
function elementClientBorder(element,axis){
 const layout=elementLayout(element);
 if(!layout?.paddingBox||layout.inline)return 0;
 return Math.round(layout.paddingBox[axis]-layout.borderBox[axis]);
}
function elementOffset(element,axis){
 const layout=elementLayout(element);
 if(!layout?.borderBox)return 0;
 return Math.round(layout.borderBox[axis]-(layout.offsetParentLayout?.paddingBox[axis]??0))||0;
}
function resizeLayout(element,cache,rules,viewport,entryFor){
 const pending=[];
 let parent=element;
 while(parent instanceof Element&&!cache.has(parent)){
  pending.push(parent);
  parent=parent.parentElement;
 }
 let layout=cache.get(parent)??null;
 while(pending.length){
  const node=pending.pop();
  if(node===documentElement||layout)layout=resizeElementLayout(node,layout,rules,viewport,entryFor?.(node));
  cache.set(node,layout);
 }
 return layout;
}
function resizeElementLayout(node,ancestor,rules,viewport,entry){
 const style=entry?.style??computedShapes(node,rules,computedInlineStyle(node));
 const display=style.display?.toLowerCase()||defaultDisplay(node);
 if(node.hidden||display==='none')return null;
 const positioned=ancestor?.positioned??viewport;
 const positionedLayout=ancestor?.positionsChildren?ancestor:ancestor?.positionedLayout??null;
 const fixedLayout=ancestor?.establishesFixedBlock?ancestor:ancestor?.fixedLayout??null;
 const parentLayout=ancestor?.borderBox?ancestor:ancestor?.containingLayout??null;
 const nearestOffsetParent=parentLayout?.positionsChildren||parentLayout?.node===body?
  parentLayout:parentLayout?.offsetParentLayout??null;
 if(display==='contents')return {children:ancestor?.children??viewport,positioned,
  positionedLayout,fixedLayout,containingLayout:parentLayout};
 const position=style.position?.toLowerCase();
 const replaced=node instanceof Canvas||node instanceof LocalImage||node instanceof LocalVideo;
 const inline=display==='inline'&&!replaced&&!/^(?:absolute|fixed)$/.test(position);
 const transformStyle=!inline&&entry?.animation?.some(animation=>hasRasterTrack(animation,'transform'))?
  sampleRasterStyle(node,style,rasterReferenceBox,entry.animation):style;
 const establishesFixedBlock=!inline&&!!entry&&!!rasterTransform(transformStyle,rasterReferenceBox);
 const positionsChildren=establishesFixedBlock||!!position&&position!=='static';
 const parent=position==='fixed'?fixedLayout?.paddingBox??viewport:position==='absolute'?positioned:ancestor?.children??viewport;
 const padding=cssSides.map(side=>Math.max(0,maskLength(style['padding-'+side],parent[2])||0));
 const borderStyle=style['border-style']?.toLowerCase();
 const borderValue=style['border-width']?.toLowerCase()||'medium';
 const borderKeyword=borderValue==='thin'?1:borderValue==='medium'?3:borderValue==='thick'?5:0;
 const border=borderStyle&&borderStyle!=='none'&&borderStyle!=='hidden'?
  Math.max(0,maskLength(borderValue,parent[2])||borderKeyword):0;
 const extraWidth=padding[1]+padding[3]+2*border,extraHeight=padding[0]+padding[2]+2*border;
 const root=node===body||node===documentElement;
 let baseWidth=Math.max(0,parent[2]-extraWidth),baseHeight=root?Math.max(0,parent[3]-extraHeight):0;
 if(node instanceof Canvas||node instanceof LocalImage){
  baseWidth=node instanceof LocalImage?+(node.getAttribute('width')??node.width):node.width;
  baseHeight=node instanceof LocalImage?+(node.getAttribute('height')??node.height):node.height;
 }else if(node instanceof LocalVideo)[baseWidth,baseHeight]=videoLayoutSize(node);
 const borderBox=style['box-sizing']?.toLowerCase()==='border-box';
 function axis(start,end,size,extent,natural,extra){
  const explicit=Number.isFinite(maskLength(style[size],extent));
  const stretched=Number.isFinite(maskLength(style[start],extent))&&Number.isFinite(maskLength(style[end],extent));
  const [offset,length]=mediaAxis(style,start,end,size,extent,natural);
  const min=maskLength(style['min-'+size],extent),max=maskLength(style['max-'+size],extent);
  const subtract=explicit&&borderBox||!explicit&&stretched?extra:0;
  const borderMinimum=borderBox?extra:0;
  const content=Math.max(0,(min||0)-borderMinimum,
   Math.min(Number.isFinite(max)?max-borderMinimum:Infinity,(Number.isFinite(length)?length:0)-subtract));
  const last=maskLength(style[end],extent);
  const origin=Number.isFinite(last)&&!Number.isFinite(maskLength(style[start],extent))?extent-last-content-extra:offset;
  return [origin,content];
 }
 const [left,width]=axis('left','right','width',parent[2],baseWidth,extraWidth);
 const [top,height]=axis('top','bottom','height',parent[3],baseHeight,extraHeight);
 const x=padding[3]+border,y=padding[0]+border;
 const content=[parent[0]+left+x,parent[1]+top+y,width,height];
 const hasExplicitHeight=Number.isFinite(maskLength(style.height,parent[3]));
 // For an auto-height container the paint path propagates its containing extent.
 const children=height===0&&!replaced&&!hasExplicitHeight?
  [content[0],content[1],width,parent[3]]:content;
 const leftEdge=parent[0]+left,topEdge=parent[1]+top;
 const borderWidth=width+extraWidth,borderHeight=height+extraHeight;
 const paddingBox=[leftEdge+border,topEdge+border,borderWidth-2*border,borderHeight-2*border];
 const overflowX=style['overflow-x']?.toLowerCase(),overflowY=style['overflow-y']?.toLowerCase();
 const scrolls=value=>/^(?:hidden|auto|scroll|overlay)$/.test(value);
 const scrollable=scrolls(overflowX)||scrolls(overflowY);
 const offsetParentLayout=root?null:position==='fixed'?fixedLayout:nearestOffsetParent;
 return {node,x,y,width,height,borderWidth,borderHeight,content,children,offsetParentLayout,
  inline,
  borderBox:[leftEdge,topEdge,borderWidth,borderHeight],
  paddingBox,
  clipX:scrollable||overflowX==='clip',clipY:scrollable||overflowY==='clip',scrollable,
  containingLayout:position==='fixed'?fixedLayout:position==='absolute'?positionedLayout:parentLayout,
  positioned:establishesFixedBlock?paddingBox:positionsChildren?(hasExplicitHeight?paddingBox:children):positioned,
  positionsChildren,positionedLayout,establishesFixedBlock,fixedLayout,paintParent:parentLayout};
}
function intersectionRectValues(left,top,right,bottom){
 const width=Math.max(0,right-left),height=Math.max(0,bottom-top);
 return {x:left,y:top,width,height,top,right:left+width,bottom:top+height,left};
}
function intersectionEdges(box,...margins){
 const [x,y,width,height]=box;
 const edges=[x,y,x+width,y+height];
 for(const margin of margins){
  const [top,right,bottom,left]=margin.map(([value,unit])=>unit==='%'?width*value/100:value);
  edges[0]-=left;
  edges[1]-=top;
  edges[2]+=right;
  edges[3]+=bottom;
 }
 return edges;
}
function clipIntersectionPolygon(points,[left,top,right,bottom],clipX=true,clipY=true){
 if(points.every(([x,y])=>(!clipX||x>=left&&x<=right)&&(!clipY||y>=top&&y<=bottom)))return points;
 if(clipX&&points.length){
  if(left>right)return [];
  points=clipRasterHalfPlane(points,([x])=>x-left);
  if(points.length)points=clipRasterHalfPlane(points,([x])=>right-x);
 }
 if(clipY&&points.length){
  if(top>bottom)return [];
  points=clipRasterHalfPlane(points,([,y])=>y-top);
  if(points.length)points=clipRasterHalfPlane(points,([,y])=>bottom-y);
 }
 return points;
}
function measureIntersection(target,root,rootMargin,scrollMargin,{viewport,layoutFor,transformFor,matrixFor}){
 const viewportRoot=!(root instanceof Element);
 const rootLayout=viewportRoot?null:layoutFor(root);
 const rootBox=viewportRoot?viewport:rootLayout?.clipX||rootLayout?.clipY?
  rootLayout.paddingBox:rootLayout?.borderBox;
 const empty=intersectionRectValues(0,0,0,0);
 let rootBounds=empty;
 if(rootBox){
  const expanded=intersectionRectValues(...intersectionEdges(rootBox,rootMargin));
  const bounds=transformedLayoutBox([expanded.x,expanded.y,expanded.width,expanded.height],matrixFor(rootLayout));
  rootBounds=intersectionRectValues(...intersectionEdges(bounds));
 }
 const layout=layoutFor(target);
 const result={rootBounds,boundingClientRect:empty,intersectionRect:empty,isIntersecting:false,intersectionRatio:0};
 if(!rootBox||!layout?.borderBox)return result;
 if(!viewportRoot){
  let container=layout.containingLayout;
  while(container&&container!==rootLayout)container=container.containingLayout;
  if(container!==rootLayout)return result;
 }
 const targetRect=intersectionRectValues(...intersectionEdges(transformedLayoutBox(layout.borderBox,matrixFor(layout))));
 result.boundingClientRect=targetRect;
 const rootClip=viewportRoot||rootLayout.scrollable?intersectionEdges(rootBox,rootMargin,scrollMargin):
  intersectionEdges(rootBox,rootMargin);
 let points=rectanglePoints(intersectionEdges(layout.borderBox));
 let container=layout.containingLayout;
 for(let box=layout;box;box=box.paintParent){
  if(box===container){
   if(box===rootLayout){
    points=clipIntersectionPolygon(points,rootClip);
    container=null;
   }else{
    if(box.clipX||box.clipY){
     const edges=box.scrollable?intersectionEdges(box.paddingBox,scrollMargin):intersectionEdges(box.paddingBox);
     points=clipIntersectionPolygon(points,edges,box.clipX,box.clipY);
    }
    container=box.containingLayout;
   }
  }
  if(!points.length||points.length>64)return result;
  const transform=transformFor(box);
  if(transform){
   const [a,b,c,d,tx,ty]=transform;
   points=points.map(([x,y])=>[a*x+c*y+tx,b*x+d*y+ty]);
   if(!points.every(point=>point.every(Number.isFinite)))return result;
  }
 }
 if(viewportRoot)points=clipIntersectionPolygon(points,rootClip);
 if(!points.length)return result;
 const xs=points.map(([x])=>x),ys=points.map(([,y])=>y);
 const intersectionRect=intersectionRectValues(Math.min(...xs),Math.min(...ys),Math.max(...xs),Math.max(...ys));
 const area=targetRect.width*targetRect.height;
 result.intersectionRect=intersectionRect;
 result.isIntersecting=true;
 result.intersectionRatio=area?Math.min(1,intersectionRect.width*intersectionRect.height/area):1;
 return result;
}
function deliverResizeObservers(){
 if(!activeResizeObservers.size)return;
 const {layoutFor}=rasterLayoutReader();
 const dpr=devicePixelRatio,deliveries=[];
 // Collect every entry before calling user code. Layout changes made in a callback
 // are considered on the next frame.
 for(const observer of activeResizeObservers){
  const {targets}=resizeObserverState.get(observer),changes=[];
  for(const [target,observation] of targets){
   const layout=layoutFor(target);
   const {x=0,y=0,width=0,height=0,borderWidth=0,borderHeight=0,content=[0,0]}=layout??{};
   const pixelWidth=Math.round((content[0]+width)*dpr)-Math.round(content[0]*dpr);
   const pixelHeight=Math.round((content[1]+height)*dpr)-Math.round(content[1]*dpr);
   const [inlineSize,blockSize]=observation.box==='border-box'?[borderWidth,borderHeight]:
    observation.box==='device-pixel-content-box'?[pixelWidth,pixelHeight]:[width,height];
   if(inlineSize===observation.width&&blockSize===observation.height)continue;
   const size=(inlineSize,blockSize)=>Object.freeze([Object.freeze({inlineSize,blockSize})]);
   const contentRect=Object.freeze(new WebDOMRectReadOnly(x,y,width,height));
   const entry=Object.freeze({target,contentRect,contentBoxSize:size(width,height),
    borderBoxSize:size(borderWidth,borderHeight),devicePixelContentBoxSize:size(pixelWidth,pixelHeight)});
   changes.push({entry,observation,inlineSize,blockSize});
  }
  if(changes.length)deliveries.push({observer,changes});
 }
 let failed=false,error;
 for(const {observer,changes} of deliveries){
  const {callback,targets}=resizeObserverState.get(observer),entries=[];
  for(const {entry,observation,inlineSize,blockSize} of changes){
   if(targets.get(entry.target)!==observation)continue;
   observation.width=inlineSize;
   observation.height=blockSize;
   entries.push(entry);
  }
  if(!entries.length)continue;
  try{callback.call(observer,entries,observer);}
  catch(exception){if(!failed){failed=true;error=exception;}}
 }
 if(failed)throw error;
}
function hasWebMouseHandler(node){
 return eventListeners.get(node)?.some(entry=>entry.type==='mousemove')||typeof node.onmousemove==='function';
}
function pointInRasterBox(x,y,[left,top,width,height],matrix,clipX=true,clipY=true){
 if(matrix){
  if(!invertibleRasterTransform(matrix))return false;
  const [a,b,c,d,tx,ty]=inverseMediaTransform(matrix);
  [x,y]=[a*x+c*y+tx,b*x+d*y+ty];
 }
 return (!clipX||x>=left&&x<left+width)&&(!clipY||y>=top&&y<top+height);
}
function stackedWebElements(elements,sheets,entry){
 if(!sheets.stacking&&!elements.some(element=>element.style.zIndex||/\bz-index\s*:/i.test(element.__attributes?.style??'')))
  return null;
 const entries=[],parents=new Map([[body,{entries,positioned:false}]]);
 let explicit=false;
 for(const element of elements){
  const parent=parents.get(element.parentElement);
  const {style}=entry(element);
  const position=style.position?.toLowerCase();
  const positioned=/^(?:relative|absolute|fixed|sticky)$/.test(position);
  const index=style['z-index'];
  const numeric=positioned&&/^[+-]?\d+$/.test(index??'');
  explicit ||= numeric;
  const level=numeric?Math.max(-2147483648,Math.min(2147483647,Number(index))):0;
  const context=numeric||position==='fixed'||position==='sticky'||style.isolation==='isolate'||
   !!(style.transform&&style.transform!=='none')||opacityValue(style.opacity)<1;
  const inPositionedFlow=positioned||context||parent.positioned;
  const phase=level<0?0:level>0?3:inPositionedFlow?2:1;
  const children=context?[]:null;
  parent.entries.push({element,phase,level,children});
  parents.set(element,context?{entries:children,positioned:false}:{entries:parent.entries,positioned:inPositionedFlow});
 }
 if(!explicit)return null;
 const sorted=[],pending=[];
 const pushEntries=rows=>{
  rows.sort((a,b)=>a.phase-b.phase||a.level-b.level);
  for(let i=rows.length-1;i>=0;--i)pending.push(rows[i]);
 };
 pushEntries(entries);
 while(pending.length){
  const {element,children}=pending.pop();
  sorted.push(element);
  if(children)pushEntries(children);
 }
 return sorted;
}
function* webHitElements(x,y,pointerEvent=false){
 const candidates=pointerEvent?new Set(paintRoots()):null;
 const textCandidates=pointerEvent?new Set(textPaintCandidates.slice(0,128)):null;
 const sheets=mountedStyles();
 const imageRules=sheets.images;
 const entries=rasterStyleEntries(sheets);
 const {layoutFor,matrixFor,keywordFor}=rasterLayoutReader(sheets,entries);
 const elements=[...descendants(body)];
 const ordered=stackedWebElements(elements,sheets,entries.entry)??elements;
 ordered.reverse();
 if(!pointerEvent)ordered.push(body);
 for(const element of ordered){
  if(pointerEvent){
   const positionedText=textCandidates.has(element)&&/^(absolute|fixed)$/.test(keywordFor(element,'position'));
   if(!positionedText&&!hasWebMouseHandler(element)&&!candidates.has(element)&&
      !imageRules.some(rule=>matchesShapeSelector(element,rule)))continue;
  }
  const layout=layoutFor(element);
  if(!layout?.borderBox||!pointInRasterBox(x,y,layout.borderBox,matrixFor(layout))||
     keywordFor(element,'visibility')!=='visible'||keywordFor(element,'pointer-events')==='none')continue;
  let container=layout.containingLayout;
  for(;container;container=container.containingLayout)
   if((container.clipX||container.clipY)&&!pointInRasterBox(x,y,container.paddingBox,matrixFor(container),
      container.clipX,container.clipY))break;
  if(!container)yield element;
 }
}
function documentPointQuery(x,y,all){
 x=+x;y=+y;
 if(!Number.isFinite(x)||!Number.isFinite(y))throw new TypeError('Point coordinates must be finite');
 if(x<0||y<0||x>=innerWidth||y>=innerHeight)return all?[]:null;
 const hits=webHitElements(x,y);
 return all?[...hits,documentElement]:hits.next().value??documentElement;
}
function dispatchWebMouseMove(x,y,neutral=false){
 const clientX=x*innerWidth,clientY=y*innerHeight;
 const target=webHitElements(x===1?innerWidth-1:clientX,y===1?innerHeight-1:clientY,true).next().value??body;
 if(neutral){
  let node=target,depth=0;
  while(node&&!hasWebMouseHandler(node)&&depth++<domNodeLimit+2)node=webEventParent(node);
  if(!node||depth>=domNodeLimit+2)return;
  neutralWebPointerTicks=0;
 }
 const event=Object.assign(new WebEvent('mousemove',{bubbles:true,cancelable:true}),
  {clientX,clientY,pageX:clientX,pageY:clientY,buttons:0});
 dispatchWebEvent(target,event,!neutral);
}
function backgroundSizeComponents(value){
 const text=(value??'').trim().toLowerCase();
 if(text==='cover'||text==='contain')return text;
 if(text==='initial'||text==='unset')return ['auto','auto'];
 const [x='auto',y='auto',...extra]=text.split(/\s+/).filter(Boolean);
 if(extra.length)return null;
 const length=token=>{
  if(token==='auto')return token;
  const m=shapeLength.exec(token);
  if(!m||(!m[2]&&+m[1]!==0)||!Number.isFinite(+m[1])||+m[1]<0)return null;
  return m[2]==='%'?[0,+m[1]/100]:[+m[1],0];
 };
 const w=length(x),h=length(y);
 return w===null||h===null?null:[w,h];
}
function backgroundSizeList(value){
 const sizes=cssBackgroundList(value??'')?.map(backgroundSizeComponents);
 return sizes?.every(Boolean)?sizes:null;
}
function repeatedBackgroundSizes(a,b,t){
 let divisor=a.length,remainder=b.length;
 while(remainder)[divisor,remainder]=[remainder,divisor%remainder];
 const count=a.length*b.length/divisor;
 // Every authored list has at most eight entries, so their combined period is at most 840.
 for(let i=0;i<count;i++){
  const first=a[i%a.length],second=b[i%b.length];
  if(first===second)continue;
  if(!Array.isArray(first)||!Array.isArray(second)||
     first.some((part,axis)=>typeof part!==typeof second[axis]))return t<.5?a:b;
 }
 if(t===0)return a;
 if(t===1)return b;
 return Array.from({length:count},(_,i)=>{
  const first=a[i%a.length],second=b[i%b.length];
  if(typeof first==='string')return first;
  return first.map((part,axis)=>part==='auto'?part:
   part.map((value,unit)=>value+(second[axis][unit]-value)*t));
 });
}
function rasterBackgroundSizes(element,value,animations){
 let sizes=backgroundSizeList(value);
 if(animations?.some(animation=>hasRasterTrack(animation,'background-size'))){
  const phases=rasterAnimationPhases(element,animations);
  for(const [index,animation] of animations.entries()){
   const phase=phases[index];
   if(!phase||!hasRasterTrack(animation,'background-size'))continue;
   const {tracks,easing}=animation;
   const [from,to,t]=rasterKeyframeSpan(tracks['background-size'],phase,sizes??[['auto','auto']],easing);
   const a=typeof from==='string'?backgroundSizeList(from):from;
   const b=typeof to==='string'?backgroundSizeList(to):to;
   if(a&&b)sizes=repeatedBackgroundSizes(a,b,t);
  }
 }
 return sizes;
}
function rasterBackgroundSize(size,resource,width,height,repeats){
 if(size===null)return null;
 let dimensions;
 if(typeof size==='string'){
  if(resource.gradient)dimensions=[width,height];
  else{
   const scale=(size==='cover'?Math.max:Math.min)(width/resource.width,height/resource.height);
   dimensions=[resource.width*scale,resource.height*scale];
  }
 }else{
  const length=(part,extent)=>part==='auto'?part:Math.max(0,part[0]+part[1]*extent);
  const x=length(size[0],width),y=length(size[1],height);
  if(x>32768||y>32768)return null;
  dimensions=resource.gradient?[x==='auto'?width:x,y==='auto'?height:y]:
   x==='auto'&&y==='auto'?[resource.width,resource.height]:
   x==='auto'?[y*resource.width/resource.height,y]:
   y==='auto'?[x,x*resource.height/resource.width]:[x,y];
 }
 if(dimensions.some(axis=>!Number.isFinite(axis)||axis<=0||axis>65536))return null;
 const extents=[width,height];
 const rounded=dimensions.map((dimension,axis)=>repeats[axis]==='round'?
  extents[axis]/Math.max(1,Math.round(extents[axis]/dimension)):dimension);
 for(let axis=0;axis<2;axis++){
  const other=1-axis;
  if(!resource.gradient&&repeats[axis]==='round'&&repeats[other]!=='round'&&Array.isArray(size)&&size[other]==='auto')
   rounded[other]=dimensions[other]*rounded[axis]/dimensions[axis];
 }
 return rounded;
}
function backgroundAxisOffset(value,extent,axis){
 const [origin,distance,...extra]=(value??'').trim().toLowerCase().split(/\s+/);
 if(extra.length)return NaN;
 const start=axis===0?'left':'top',end=axis===0?'right':'bottom';
 if(origin===start||origin===end){
  const delta=distance===undefined?0:cssLength(distance,extent);
  return origin===start?delta:extent-delta;
 }
 if(distance!==undefined)return NaN;
 return origin==='center'?extent/2:cssLength(origin,extent);
}
function backgroundPositionParts(value){
 const tokens=(value||'0% 0%').trim().toLowerCase().split(/\s+/);
 let [x,y='center']=tokens;
 if(tokens.length<=2){
  if(x==='top'||x==='bottom'||x==='center'&&(y==='left'||y==='right'))[x,y]=[y,x];
 }else{
  if(tokens.length>4)return null;
  const split=tokens.findIndex((token,index)=>index>0&&/^(?:left|right|top|bottom|center)$/.test(token));
  if(split<0||!/^(?:left|right|top|bottom|center)$/.test(x))return null;
  x=tokens.slice(0,split).join(' ');
  y=tokens.slice(split).join(' ');
  if(/^(?:top|bottom)\b/.test(x)||/^(?:left|right)\b/.test(y))[x,y]=[y,x];
 }
 return Number.isFinite(backgroundAxisOffset(x,0,0))&&Number.isFinite(backgroundAxisOffset(y,0,1))?[x,y]:null;
}
function rasterBackgroundOffset(element,style,width,height,index,animations){
 const fallback=backgroundPositionParts(backgroundValueAt(style['background-position'],index));
 const extents=[width,height];
 const offset=backgroundPositionAxes.map((property,axis)=>
  backgroundAxisOffset(backgroundValueAt(style[property],index)??fallback?.[axis]??'',extents[axis],axis));
 if(!animations?.some(animation=>backgroundPositionAxes.some(property=>hasRasterTrack(animation,property))))return offset;
 const phases=rasterAnimationPhases(element,animations);
 for(const [animationIndex,animation] of animations.entries()){
  const phase=phases[animationIndex];
  if(!phase)continue;
  const {tracks,easing}=animation;
  for(const [axis,property] of backgroundPositionAxes.entries()){
   if(!hasRasterTrack(animation,property))continue;
   const base=Number.isFinite(offset[axis])?offset[axis]:0;
   const [from,to,t]=rasterKeyframeSpan(tracks[property],phase,base,easing);
   const a=typeof from==='number'?from:backgroundAxisOffset(backgroundValueAt(from,index),extents[axis],axis);
   const b=typeof to==='number'?to:backgroundAxisOffset(backgroundValueAt(to,index),extents[axis],axis);
   if(Number.isFinite(a)&&Number.isFinite(b))offset[axis]=t===0?a:t===1?b:a+(b-a)*t;
  }
 }
 return offset;
}
function backgroundRepeatModes(value){
 const [x,y,...extra]=(value?.trim()||'repeat').toLowerCase().split(/\s+/);
 if(extra.length)return null;
 if(y===undefined&&x==='repeat-x')return ['repeat','no-repeat'];
 if(y===undefined&&x==='repeat-y')return ['no-repeat','repeat'];
 if(y===undefined&&(x==='initial'||x==='unset'))return ['repeat','repeat'];
 const modes=[x,y??x];
 return modes.every(mode=>/^(?:repeat|space|round|no-repeat)$/.test(mode))?modes:null;
}
function usesExtendedBackgroundRepeat(value,modes){
 return modes.includes('space')||modes.includes('round')||/\s/.test(value.trim());
}
function rasterBackgroundRepeat(element,value,index,animations){
 if(animations?.some(animation=>hasRasterTrack(animation,'background-repeat'))){
  const phases=rasterAnimationPhases(element,animations);
  for(const [animationIndex,animation] of animations.entries()){
   const phase=phases[animationIndex];
   if(!phase||!hasRasterTrack(animation,'background-repeat'))continue;
   const {tracks,easing}=animation;
   const [from,to,t]=rasterKeyframeSpan(tracks['background-repeat'],phase,value??'repeat',easing);
   value=t<.5?from:to;
  }
 }
 return backgroundRepeatModes(backgroundValueAt(value,index));
}
function backgroundTiles(origin,extent,offset,size,minimum,maximum,repeat){
 let start=origin+offset,step=size;
 if(repeat==='space'){
  const tiles=Math.floor(extent/size);
  if(tiles<2)return [start];
  step=(extent-size)/(tiles-1);
  start=origin;
 }else if(repeat==='no-repeat')return [start];
 const first=start+Math.floor((minimum-start)/step)*step;
 const count=Math.ceil((maximum-first)/step);
 return Number.isSafeInteger(count)&&count>=0&&count<=16?
  Array.from({length:count},(_,index)=>first+step*index):[];
}
function rasterStyleEntries(sheets){
 const entries=new Map();
 const entry=element=>{
  if(entries.has(element))return entries.get(element);
  const important=new Set();
  const style=computedShapes(element,sheets.all,computedInlineStyle(element),null,false,important);
  const value={style,animation:rasterAnimationSpecs(style,sheets.rasterAnimations,important)};
  entries.set(element,value);
  return value;
 };
 return {entry,hasEntry:element=>entries.has(element)};
}
function domMediaStyles(sheets,{entry,hasEntry}=rasterStyleEntries(sheets)){
 const pictures=new Map(),media=new Set();
 for(const element of [body,...descendants(body)]){
  const inline=element.__attributes?.style,modified=inlineStyleState.get(element.style)?.modified;
  const inlineKeys=modified?.size?[...modified].map(styleCssName):[];
  const explicitRaster=/\bbackground-position-[xy]\s*:/i.test(inline??'')||
   inlineKeys.some(name=>backgroundPositionAxes.includes(name))||
   sheets.rasterBackgroundRules.some(rule=>matchesShapeSelector(element,rule));
  if(!explicitRaster&&!sheets.rasterAnimations.size&&
     !/\bbackground(?:-image|-repeat)?\s*:/i.test(inline??'')&&
     !inlineKeys.some(name=>name==='background'||name==='background-image'||name==='background-repeat'))continue;
  if(!inline&&!modified?.size&&!sheets.rasterImages.some(rule=>matchesShapeSelector(element,rule)))continue;
  const {style}=entry(element);
  const resources=rasterBackgroundResources(style['background-image']);
  if(!resources.some(Boolean))continue;
  const repeat=style['background-repeat'],modes=repeat&&backgroundRepeatModes(repeat);
  if(resources.length>1||resources[0]?.gradient||explicitRaster||modes&&usesExtendedBackgroundRepeat(repeat,modes)){
   pictures.set(element,style);continue;
  }
  for(let node=element;node instanceof Element;node=node.parentElement){
   const {animation}=entry(node);
   if(node===element?animation:hasRasterMediaAnimation(animation)){pictures.set(element,style);break;}
   if(node===body)break;
  }
 }
 for(const element of paintRoots()){
  const image=element instanceof LocalImage;
  if(!image&&!(element instanceof Canvas)&&!(element instanceof LocalVideo))continue;
  if(image&&['absolute','fixed'].includes(entry(element).style.position)){
   media.add(element);
   continue;
  }
  for(let node=element;node instanceof Element;node=node.parentElement){
   const inline=inlineStyleState.get(node.style);
   if(hasEntry(node)||/(?:transform|animation)\s*(?:-|:)/i.test(node.__attributes?.style??'')||
      inline&&[...inline.modified].some(name=>/^(?:transform|animation)/i.test(name))||
      sheets.mediaEffects.some(rule=>matchesShapeSelector(node,rule))){
    const {style,animation}=entry(node);
    if(hasRasterMediaAnimation(animation)||node!==body&&rasterTransform(style,rasterReferenceBox)){media.add(element);break;}
   }
   if(node===body)break;
  }
 }
 return pictures.size||media.size?{pictures,media,styleFor:element=>entry(element).style,
  animationFor:element=>entry(element).animation}:null;
}
function advanceRasterAnimations(raster){
 if(!raster)return;
 const advanced=new Set();
 for(const element of new Set([...raster.pictures.keys(),...raster.media])){
  const pending=[];
  let node=element;
  for(;node instanceof Element&&!advanced.has(node);node=node.parentElement){
   if(node.hidden||raster.styleFor(node).display==='none')break;
   pending.push(node);
   if(node===body){node=null;break;}
  }
  if(node instanceof Element&&!advanced.has(node))continue;
  for(const element of pending){
   advanced.add(element);
   const animation=raster.animationFor(element);
   if(animation)rasterAnimationPhases(element,animation);
  }
 }
}
function placeMediaRow(row,placement){
 const clip=placement.clipPolygon||(
  placement.clip[0]||placement.clip[1]||placement.clip[2]!==innerWidth||placement.clip[3]!==innerHeight?
   rectanglePoints(placement.clip):null);
 if(placement.transform||clip)row.push(placement.transform,clip?.flat());
 return row;
}
function lateBackgroundLayers(element,style,embedded=false,raster=null){
 if(!style||element.hidden||style.display==='none'||style.visibility==='hidden')return [];
 const resources=rasterBackgroundResources(style['background-image'],embedded?element:null);
 if(!resources.some(Boolean))return [];
 const viewport=[0,0,innerWidth,innerHeight];
 const bodyPaint=element===body&&raster?sampleRasterStyle(element,style,viewport,raster.animationFor(element)):style;
 const placement=element===body?{box:viewport,clip:viewport,opacity:opacityValue(bodyPaint.opacity)}:
  mediaBox(element,element instanceof Canvas?element.width:0,element instanceof Canvas?element.height:0,style,
   raster?.styleFor??(embedded?mediaStyleForEmbeddedBackground:mediaStyle),true,raster);
 if(!placement?.opacity)return [];
 const [left,top,boxWidth,boxHeight]=placement.box;
 const matrix=placement.transform||identityMediaTransform;
 const [sx,,,sy,tx,ty]=matrix;
 const affine=placement.clipPolygon||!axisMediaTransform(matrix);
 let localClip,screenClip;
 if(affine){
  const [a,b,c,d,e,f]=inverseMediaTransform(matrix);
  const points=placement.clipPolygon||rectanglePoints(placement.clip);
  localClip=[Infinity,Infinity,-Infinity,-Infinity];
  for(const [u,v] of points){
   const x=a*u+c*v+e,y=b*u+d*v+f;
   localClip[0]=Math.min(localClip[0],x);localClip[1]=Math.min(localClip[1],y);
   localClip[2]=Math.max(localClip[2],x);localClip[3]=Math.max(localClip[3],y);
  }
  if(placement.clipPolygon||placement.clip[0]||placement.clip[1]||
     placement.clip[2]!==innerWidth||placement.clip[3]!==innerHeight){
   screenClip=points.flat();
   // Keep edge pixels whose centers are outside the clip but whose subpixels are inside it.
   const paddingX=.5*(Math.abs(a)+Math.abs(c)),paddingY=.5*(Math.abs(b)+Math.abs(d));
   localClip[0]-=paddingX;localClip[1]-=paddingY;
   localClip[2]+=paddingX;localClip[3]+=paddingY;
  }
 }else{
  const [x,y,r,b]=placement.clip;
  localClip=[(x-tx)/sx,(y-ty)/sy,(r-tx)/sx,(b-ty)/sy];
 }
 const clipLeft=Math.max(left,localClip[0]),clipTop=Math.max(top,localClip[1]);
 const clipRight=Math.min(left+boxWidth,localClip[2]),clipBottom=Math.min(top+boxHeight,localClip[3]);
 if(clipLeft>=clipRight||clipTop>=clipBottom)return [];
 const layered=resources.length>1;
 const animations=raster?.animationFor(element);
 const sizes=rasterBackgroundSizes(element,style['background-size'],animations);
 if(!sizes)return [];
 const rows=[];
 for(let index=resources.length-1;index>=0;index--){
  const resource=resources[index];
  if(!resource)continue;
  const layer=backgroundImageTiles(element,style,resource,placement,affine,screenClip,
   [clipLeft,clipTop,clipRight,clipBottom],sizes[index%sizes.length],index,animations);
  rows.push(...layer);
  if(rows.length>16)return [];
 }
 if(layered&&rows.length>1&&placement.opacity!==1){
  for(const row of rows)row[1]=1;
  return [['css-image-group',placement.opacity,'source-over',rows]];
 }
 return rows;
}
function backgroundImageTiles(element,style,resource,placement,affine,screenClip,clip,authoredSize,index,animations){
 const [left,top,boxWidth,boxHeight]=placement.box;
 const matrix=placement.transform||identityMediaTransform;
 const [sx,,,sy,tx,ty]=matrix;
 const [clipLeft,clipTop,clipRight,clipBottom]=clip;
 const fixed=backgroundValueAt(style['background-attachment'],index)==='fixed'&&!placement.transform;
 const width=fixed?innerWidth:boxWidth,height=fixed?innerHeight:boxHeight;
 const repeat=rasterBackgroundRepeat(element,style['background-repeat'],index,animations);
 if(!repeat)return [];
 const size=rasterBackgroundSize(authoredSize,resource,width,height,repeat);
 if(!size||size.some(axis=>!Number.isFinite(axis)||axis<=0||axis>65536))return [];
 const offset=rasterBackgroundOffset(element,style,width-size[0],height-size[1],index,animations);
 if(offset.some(axis=>!Number.isFinite(axis)))return [];
 const xs=backgroundTiles(fixed?0:left,width,offset[0],size[0],clipLeft,clipRight,repeat[0]);
 const ys=backgroundTiles(fixed?0:top,height,offset[1],size[1],clipTop,clipBottom,repeat[1]);
 if(xs.length*ys.length>16)return [];
 const [rasterWidth,rasterHeight]=resource.gradient?size:__ls_size(resource.h);
 if(!(rasterWidth>0&&rasterHeight>0))return [];
 const sourceX=rasterWidth/size[0],sourceY=rasterHeight/size[1];
 const rows=[];
 for(const y of ys)for(const x of xs){
  const dx=Math.max(x,clipLeft),dy=Math.max(y,clipTop);
  const dw=Math.min(x+size[0],clipRight)-dx,dh=Math.min(y+size[1],clipBottom)-dy;
  if(affine&&(Math.abs(dx)>65536||Math.abs(dy)>65536||dw>65536||dh>65536))continue;
  if(dw>0&&dh>0){
   if(resource.gradient){
    if(resource.gradient.shape){
     const radial=radialBackgroundPaint(resource.gradient,x,y,size[0],size[1]);
     if(!radial)continue;
     const [cx,cy]=radial.center,[rx,ry]=radial.radii;
     const [a,b,c,d,e,f]=matrix;
     const transform=[a*rx,b*rx,c*ry,d*ry,a*cx+c*cy+e,b*cx+d*cy+f];
     const rect=[(dx-cx)/rx,(dy-cy)/ry,dw/rx,dh/ry];
     if([...transform,...rect,...radial.paint[0]].every(value=>Math.abs(value)<=65536))
      rows.push(['css-gradient-image',placement.opacity,'source-over',radial.paint,rect,transform,screenClip]);
     continue;
    }
    const createPaint=resource.gradient.type==='conic'?conicBackgroundPaint:linearBackgroundPaint;
    const paint=createPaint(resource.gradient,x,y,size[0],size[1]);
    if(paint&&paint[0].every(value=>Math.abs(value)<=65536)){
     const row=['css-gradient-image',placement.opacity,'source-over',paint,[dx,dy,dw,dh]];
     if(placement.transform||screenClip)row.push(placement.transform,screenClip);
     rows.push(row);
    }
    continue;
   }
   const crop=[(dx-x)*sourceX,(dy-y)*sourceY,dw*sourceX,dh*sourceY];
   const geometry=affine?[...crop,dx,dy,dw,dh]:[...crop,sx*dx+tx,sy*dy+ty,sx*dw,sy*dh];
   const row=['css-image',placement.opacity,'source-over',resource.h,geometry];
   if(affine)row.push(matrix,screenClip);
   rows.push(row);
  }
 }
 return rows;
}
const embeddedBackgroundConsumers=new WeakSet();
let sampledEmbeddedBackground=false,embeddedLayerStyleCache;
function cssEmbeddedBackgroundsEnabled(sheets){
 // Keep DOM discovery off the frame path until a stylesheet or inline style uses an embedded raster.
 return hasInlineCssEmbedded||sheets.hasCssEmbedded||sampledEmbeddedBackground;
}
function embeddedBackgroundCandidate(element){
 if(embeddedBackgroundConsumers.has(element))return true;
 const modified=inlineStyleState.get(element.style)?.modified;
 return modified?.has('background')||modified?.has('backgroundImage')||modified?.has('background-image')||
  /\bbackground(?:-image)?\s*:/i.test(element.__attributes?.style??'');
}
function mediaStyleForEmbeddedBackground(element){
 if(embeddedLayerStyleCache?.has(element))return embeddedLayerStyleCache.get(element);
 const style=computedShapes(element,mountedStyles().all,computedInlineStyle(element));
 embeddedLayerStyleCache?.set(element,style);
 return style;
}
function embeddedBackgroundStyle(element){
 const style=mediaStyleForEmbeddedBackground(element);
 if(cssEmbeddedImage.test(style['background-image']??'')){
  sampledEmbeddedBackground=true;
  embeddedBackgroundConsumers.add(element);
  return style;
 }
 if(embeddedBackgroundConsumers.delete(element))cssImageResource(null,false,element);
 return null;
}
function hasLateImageLayer(){
 const sheets=mountedStyles(),embeddedStyles=cssEmbeddedBackgroundsEnabled(sheets);
 const raster=domMediaStyles(sheets);
 if(raster?.pictures.size||raster&&[...raster.media].some(element=>element instanceof LocalImage&&element.__h))return true;
 const rules=imageResources?sheets.images:[];
 if(!embeddedStyles&&!rules.length)return false;
 for(const element of [body,...descendants(body)]){
  const embedded=embeddedStyles&&(embeddedBackgroundCandidate(element)||
   sheets.embeddedImages.some(rule=>matchesShapeSelector(element,rule)));
  if(!embedded&&!rules.some(rule=>matchesShapeSelector(element,rule)))continue;
  const style=embedded?embeddedBackgroundStyle(element):null;
  if(lateBackgroundLayers(element,style||(imageResources?lateLayerStyle(element):null),!!style).length)return true;
 }
 return false;
}
const videoFilterTerm=new RegExp('\\s*(hue-rotate|saturate|brightness)\\(\\s*('+cssNumber+')(deg|%)?\\s*\\)\\s*','iy');
function legacyMediaFilter(text){
 const terms=['hue-rotate','saturate','brightness'],filter=[0,1,1];
 let end=0,previous=-1;
 while(end<text.length){
  videoFilterTerm.lastIndex=end;
  const part=videoFilterTerm.exec(text);
  if(!part)return;
  const index=terms.indexOf(part[1].toLowerCase()),value=Number(part[2]),unit=(part[3]??'').toLowerCase();
  if(index<=previous||!Number.isFinite(value))return;
  if(index===0){
   if(unit!=='deg'&&(unit||value!==0))return;
   filter[0]=(value%360+540)%360-180;
  }else{
   if(unit==='deg'||value<0)return;
   const amount=unit==='%'?value/100:value;
   if(amount>3)return;
   filter[index]=amount;
  }
  end=videoFilterTerm.lastIndex;previous=index;
 }
 return filter;
}
function mediaFilter(text,element){
 const neutral=[0,1,1];
 if(!text||text.length>512)return neutral;
 const legacy=legacyMediaFilter(text);
 if(legacy)return legacy;
 const stages=parseCanvasFilters(text,element);
 return stages?.length?stages:neutral;
}
function videoLayoutSize(element){
 const naturalWidth=element.videoWidth||300,naturalHeight=element.videoHeight||150;
 const width=+(element.getAttribute('width')??naturalWidth),height=+(element.getAttribute('height')??naturalHeight);
 return [width>0?width:naturalWidth,height>0?height:naturalHeight];
}
function replacedMediaLayer(element,raster){
 const video=element instanceof LocalVideo,styled=raster?.media.has(element);
 const style=styled?raster.styleFor(element):mediaStyle(element);
 const layout=video?videoLayoutSize(element):[element.width,element.height];
 const placement=mediaBox(element,...layout,style,styled?raster.styleFor:mediaStyle,styled,styled?raster:null);
 if(!placement)return null;
 const image=video?element.__image():element.__h&&{h:element.__h,width:element.naturalWidth,height:element.naturalHeight};
 if(!image)return null;
 const mode=style['object-fit']?.trim().toLowerCase();
 const fit=mode==='cover'||mode==='contain'?mode:'stretch';
 const row=[video?'video':'dom-image',placement.opacity,'source-over',image.h,image.width,image.height,
  fit,placement.box,mediaFilter(style.filter,element)];
 return styled?placeMediaRow(row,placement):row;
}
function videoOverlay(element){
 const style=mediaStyle(element);
 if(style['mix-blend-mode']!=='multiply'||!['absolute','fixed'].includes(style.position))return null;
 const color=shapeColor(style['background-color']);
 if(!color?.[3])return null;
 const placement=mediaBox(element,0,0,style);
 if(!placement)return null;
 const [r,g,b,a]=color;
 return ['video-overlay',placement.opacity,'multiply',[...placement.box,[r,g,b,Math.round(a*255)]]];
}
const positionedTextSurfaces=[];
function positionedTextBox(element,rules,layouts,viewport,entry){
 const {style}=entry(element);
 if(!['fixed','absolute'].includes(style.position)||style.display==='contents')return null;
 const layout=resizeLayout(element,layouts,rules,viewport,entry);
 if(!layout?.borderBox||!(layout.width>0)||computedValue(element,null,'visibility',style,rules)!=='visible')return null;
 const text=element.textContent;
 if(text.length>512||!text.trim())return null;
 return {style,layout,text};
}
function positionedTextPlacement(layout,viewport,entry){
 const ancestors=[],containers=new Set();
 for(let box=layout;box;box=box.paintParent)ancestors.push(box);
 for(let box=layout;box;box=box.containingLayout)
  if(box.clipX||box.clipY)containers.add(box);
 let opacity=1,transform=null,clipPolygon=null;
 const clip=intersectionEdges(viewport);
 for(let i=ancestors.length-1;i>=0;i--){
  const box=ancestors[i];
  const paint=layoutRasterStyle(box,entry);
  const transformText=paint.transform?.trim().toLowerCase();
  if(!box.inline&&transformText&&transformText!=='none'){
   const ownTransform=rasterTransform(paint,box.borderBox);
   if(!ownTransform)return null;
   transform=composeRasterTransform(transform,ownTransform);
   if(!transform)return null;
  }
  opacity*=opacityValue(paint.opacity);
  if(!opacity)return null;
  if(containers.has(box)){
   clipPolygon=clipRasterOverflow(clipPolygon||rectanglePoints(clip),
    transform||identityMediaTransform,box.paddingBox,box.clipX,box.clipY);
   if(clipPolygon.length<3||clipPolygon.length>64)return null;
  }
 }
 return {opacity,transform,clip,clipPolygon};
}
function hasPositionedText(){
 paintRoots();
 const sheets=mountedStyles(),layouts=new Map(),viewport=[0,0,innerWidth,innerHeight];
 const {entry}=rasterStyleEntries(sheets);
 const staticEntry=node=>({style:entry(node).style});
 return textPaintCandidates.slice(0,128).some(element=>positionedTextBox(element,sheets.all,layouts,viewport,staticEntry));
}
function positionedTextLines(context,text,space,width){
 const preserve=space==='pre'||space==='pre-wrap';
 const wrap=space!=='nowrap'&&space!=='pre';
 const paragraphs=preserve||space==='pre-line'?text.replace(/\r\n?/g,'\n').split('\n'):[text];
 const lines=[];
 for(const paragraph of paragraphs){
  const value=preserve?paragraph.replace(/\t/g,'    '):paragraph.replace(/[\t\n\r\f ]+/g,' ').trim();
  let line='';
  const append=()=>{lines.push(Array.from(line).slice(0,128).join(''));};
  for(const word of wrap?(value.match(/\S+\s*|^\s+/g)??[]):[value]){
   if(line&&context.measureText(line+word.trimEnd()).width>width){
    if(!preserve)line=line.trimEnd();
    append();
    line='';
    if(lines.length===12)return lines;
   }
   line+=word;
  }
  append();
  if(lines.length===12)break;
 }
 return lines;
}
function positionedTextLayer(element,box,placement,rules,slot){
 const {style,layout,text}=box;
 const value=name=>computedValue(element,null,name,style,rules);
 const size=maskLength(value('font-size'),16);
 if(!(size>=1&&size<=128))return null;
 const family=value('font-family')||'serif';
 const request=`${value('font-style')||'normal'} ${value('font-weight')||'400'} ${size}px ${family}`;
 const font=parseFontSubset(request)?request:`${size}px sans-serif`;
 const color=value('color');
 const lineValue=value('line-height');
 const multiplier=Number(lineValue);
 const measuredLineHeight=lineValue&&Number.isFinite(multiplier)?multiplier*size:maskLength(lineValue,size);
 const lineHeight=Number.isFinite(measuredLineHeight)?measuredLineHeight:size*1.2;
 if(!(lineHeight>=0&&lineHeight<=512))return null;
 const space=value('white-space')||'normal';
 const align=value('text-align');
 const alignment=align==='center'?.5:align==='right'||align==='end'?1:0;
 const centered=style.display==='grid'&&style['place-content']==='center';
 let surface=positionedTextSurfaces[slot];
 if(!surface){
  const canvas={__h:__ls_new(1,1),width:1,height:1};
  surface={canvas,context:new Context2D(canvas),key:null};
  positionedTextSurfaces[slot]=surface;
 }
 const {canvas,context}=surface;
 const key=JSON.stringify([text,space,layout.width,font,color,lineHeight,alignment]);
 if(key!==surface.key){
  context.font=font;
  const lines=positionedTextLines(context,text,space,layout.width);
  const measured=Math.max(0,...lines.map(line=>context.measureText(line).width));
  const width=Math.max(1,Math.min(2048,Math.ceil(measured+1)));
  const height=Math.max(1,Math.min(2048,Math.floor(65536/width),
   Math.ceil(lineHeight*(lines.length-1)+Math.max(lineHeight,1.25*size))));
  if(canvas.width!==width||canvas.height!==height){
   __ls_size(canvas.__h,width,height);
   canvas.width=width;canvas.height=height;
   resetCanvasContext(context);
  }else context.clearRect(0,0,width,height);
  context.font=font;
  context.fillStyle=color;
  context.textAlign=alignment===.5?'center':alignment?'right':'left';
  for(let i=0;i<lines.length&&i*lineHeight<height;i++)
   context.fillText(lines[i],alignment*Math.min(width,measured),i*lineHeight+size);
  surface.key=key;
 }
 const [x,y]=layout.content;
 const left=x+Math.max(0,layout.width-canvas.width)*(centered?.5:alignment);
 const top=y+(centered?Math.max(0,layout.height-canvas.height)/2:0);
 return placeMediaRow([canvas.__h,placement.opacity,'source-over',[left,top,canvas.width,canvas.height,1]],placement);
}
function positionedTextLayers(rules,entry){
 const rows=new Map(),layouts=new Map(),viewport=[0,0,innerWidth,innerHeight];
 for(const element of textPaintCandidates.slice(0,128)){
  const box=positionedTextBox(element,rules,layouts,viewport,entry);
  const placement=box&&positionedTextPlacement(box.layout,viewport,entry);
  const row=placement&&positionedTextLayer(element,box,placement,rules,rows.size);
  if(row)rows.set(element,row);
  if(rows.size===16)break;
 }
 return rows;
}
function collectWebLayers(){
 ++rasterAnimationFrame;
 const images=new Map(),groups=new Map(),layers=[];
 let roots=paintRoots();
 const sheets=mountedStyles(),embeddedStyles=cssEmbeddedBackgroundsEnabled(sheets);
 const entries=rasterStyleEntries(sheets);
 const textLayers=positionedTextLayers(sheets.all,entries.entry);
 const raster=domMediaStyles(sheets,entries);
 advanceRasterAnimations(raster);
 const rules=imageResources?sheets.images:[];
 const embeddedPictures=embeddedStyles?new Map():null;
 const elements=[...descendants(body)];
 if(rules.length||embeddedStyles||raster||textLayers.size){
  const existing=new Set(roots);
  roots=[body,...elements].filter(element=>{
   const existingRoot=existing.has(element);
   if(existingRoot&&!embeddedStyles)return true;
   const matchesImageRule=rules.some(rule=>matchesShapeSelector(element,rule));
   if(embeddedStyles&&(embeddedBackgroundCandidate(element)||
      sheets.embeddedImages.some(rule=>matchesShapeSelector(element,rule)))){
    const picture=lateBackgroundLayers(element,embeddedBackgroundStyle(element),true);
    if(picture.length)embeddedPictures.set(element,picture);
   }
   return existingRoot||textLayers.has(element)||imageResources&&matchesImageRule||embeddedPictures?.has(element)||raster?.pictures.has(element);
  });
 }
 const stacked=stackedWebElements(elements,sheets,entries.entry);
 const stackStyle=stacked?element=>entries.entry(element).style:undefined;
 if(stacked){
  const included=new Set(roots);
  roots=[body,...stacked].filter(element=>included.has(element));
 }
 const classes=imageResources||embeddedPictures?.size?classNames(body):null;
 const paintedVideoParents=new Set();
 const stackedVideos=new Map();
 if(stacked)for(const element of roots)if(element instanceof LocalVideo){
  const layer=replacedMediaLayer(element,raster);
  if(layer){stackedVideos.set(element,layer);paintedVideoParents.add(element.parentElement);}
 }
 const fixedOverlays=[];
 const bodyDisplay=body.style.display||bodyCss.display,bodyTransform=body.style.transform||bodyCss.transform;
 const fixedImageEligible=!!imageResources&&hasFixedOverlay&&(!bodyDisplay||bodyDisplay==='block')&&
  (!bodyTransform||bodyTransform==='none');
 let fixedImageOrder=!stacked&&fixedImageEligible,lastFlowCanvas=0,positionedCanvas=false,imageRows=0;
 const gradient=bodyGradient(shapeBodyBackground());
 if(gradient)layers.push(['css-background',1,'source-over',gradient]);
 if(imageResources)for(const c of roots)if(c.__backdrop){
  const layer=backdropLayer(c,classes);
  if(layer)images.set(c,layer);
 }
 if(images.size||imageResources&&rules.length||embeddedPictures?.size||raster)for(const c of roots)if(c.__hasAuthoredCanvas&&!c.__nestedGroup&&cssText(c,'isolation',classes)==='isolate'){
  const mode=cssBlend(c,classes),opacity=layerOpacity(c,classes);
  if(mode&&(opacity===1||opacity===0))groups.set(c,{mode,visible:opacity===1&&cssText(c,'display',classes)!=='none',rows:[]});
 }
 if(groups.size||images.size)fixedImageOrder=false;
 for(const c of roots){
  const group=groups.get(c);
  const embedded=embeddedPictures?.get(c);
  const animated=raster?.pictures.get(c);
  const picture=embedded||(animated?lateBackgroundLayers(c,animated,false,raster):imageResources&&lateBackgroundLayers(c,lateLayerStyle(c)));
  const hasPicture=!!picture?.length;
  const ownsPicture=hasPicture||!!animated;
  if(hasPicture){
   let pictureGroup=group;
   for(let parent=c.parentElement;!pictureGroup&&parent;parent=parent.parentElement)pictureGroup=groups.get(parent);
   if(!pictureGroup||pictureGroup.visible){
    for(const row of picture)imageRows+=row[0]==='css-image-group'?row[3].length:1;
    if(imageRows>128)throw new RangeError('CSS image layer limit');
    (pictureGroup?pictureGroup.rows:layers).push(...picture);
    if(!embedded)fixedImageOrder=false;
   }
  }
  if(c instanceof LocalVideo){
   const layer=stacked?stackedVideos.get(c):replacedMediaLayer(c,raster);
   if(layer){
    layers.push(layer);paintedVideoParents.add(c.parentElement);fixedImageOrder=false;
   }
   continue;
  }
  if(c instanceof LocalImage&&raster?.media.has(c)){
   const layer=replacedMediaLayer(c,raster);
   if(layer){layers.push(layer);fixedImageOrder=false;}
   continue;
  }
  if(c instanceof Canvas){
   const group=groups.get(c.__authoredGroup);
   if(group){
    if(group.visible&&cssText(c,'display',classes)!=='none'){
     const layer=canvasLayer(c,classes,cssBlend(c,classes)||'source-over',raster,stackStyle);
     if(layer)group.rows.push(layer);
    }
   }else if(cssText(c,'display')!=='none'){
    const layer=canvasLayer(c,undefined,c.id==='glow'?'lighter':'source-over',raster,stackStyle);
    if(!layer)continue;
    layers.push(layer);
    if(fixedImageOrder){
     const position=cssText(c,'position'),zIndex=cssText(c,'zIndex');
     if(c.__parent!==body||zIndex&&zIndex!=='auto')fixedImageOrder=false;
     else if(position==='absolute')positionedCanvas=true;
     else if(!position||position==='static'){
      if(positionedCanvas)fixedImageOrder=false;
      lastFlowCanvas=layers.length;
     }else fixedImageOrder=false;
    }
   }
   continue;
  }
  if(paintedVideoParents.has(c.parentElement)){
   const overlay=videoOverlay(c);
   if(overlay){
    layers.push(overlay);fixedImageOrder=false;
    continue;
   }
  }
  if(fixedImageOrder||stacked&&fixedImageEligible){
   const image=!ownsPicture&&c.__fixedImage&&fixedImageLayer(c,classes,!!stacked);
   const mask=c.__assetMaskGroup?.children.length&&assetMaskLayer(c,!!stacked);
   for(const layer of [image,mask])if(layer){
    if(stacked)layers.push(layer);
    else fixedOverlays.push({layer,index:layers.length});
   }
  }
  const image=ownsPicture?null:images.get(c);
  if(image)layers.push(image);
  else if(!ownsPicture&&c.__viewport&&cssText(c,'display')!=='none'){
   const state=c.__viewport,text=cssValue(c,'backgroundImage');
   if(text!==state.text){state.text=text;state.gradient=parseViewportGradient(text);}
   if(state.gradient){
    fixedImageOrder=false;
    layers.push([null,layerOpacity(c),'source-over',state.gradient]);
   }
  }
  if(group&&group.visible)layers.push(['group',1,group.mode,group.rows]);
  if(c.__shadowGeometry){
   const layer=shadowLayer(c);
   if(layer){
    fixedImageOrder=false;
    layers.push(layer);
   }
  }
  if(c.__shapeStyle){
   const css=shapeGroupLayer(c);
   if(css){
    fixedImageOrder=false;
    layers.push(css);
   }
  }
  const textLayer=textLayers.get(c);
  if(textLayer){fixedImageOrder=false;layers.push(textLayer);}
 }
 // A fixed-position box with auto z-index paints after in-flow canvases.
 // Keep its document order among fixed overlays and later existing layers.
 if(fixedImageOrder)fixedOverlays.forEach(({layer,index},inserted)=>{
  layers.splice(Math.max(lastFlowCanvas,index)+inserted,0,layer);
 });
 return groups.size?layers.filter(layer=>layer[0]!=='group'||layer[3].length):layers;
}
globalThis.__ls_layers=()=>{
 layerStyleCache=new Map();
 if(cssEmbeddedBackgroundsEnabled(mountedStyles()))embeddedLayerStyleCache=new Map();
 try{return collectWebLayers();}finally{layerStyleCache=embeddedLayerStyleCache=undefined;}
};
globalThis.__ls_background=()=>{
 const background=shapeBodyBackground();
 const paint=typeof background==='string'&&/^(?:#[0-9a-f]+|(?:rgba?|hsla?)\([^()]+\)|[a-z]+)$/i.test(background.trim())?
  background:body.style.backgroundColor||'black';
 return nativePaintColor(paint);
};
})();
)LSWEB";
} // namespace liveshell_content
