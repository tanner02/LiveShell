// SceneScript local storage for a single wallpaper. GPL-3.0.
#pragma once
inline const char scenescript_storage_boot[]=R"LSSTORAGE(
(function () {
 'use strict';
 const GLOBAL='global',SCREEN='screen',LIMIT=100*1024;
 const EMPTY='{"global":{},"screen":{}}';
 const {parse,stringify}=JSON;
 const {create,keys,freeze,defineProperty}=Object;
 const isArray=Array.isArray;
 const join=Function.prototype.call.bind(Array.prototype.join);
 const charCodeAt=Function.prototype.call.bind(String.prototype.charCodeAt);
 const own=Function.prototype.call.bind(Object.prototype.hasOwnProperty);

 function quota(){throw new RangeError('SceneScript localStorage exceeds 100 KiB');}
 function utf8Bytes(text){
  let size=text.length;
  if(size>LIMIT)quota();
  for(let i=0;i<text.length;i++){
   const code=charCodeAt(text,i);
   if(code<0x80)continue;
   if(code<0x800){size++;continue;}
   const next=charCodeAt(text,i+1);
   if(code>=0xd800&&code<=0xdbff&&next>=0xdc00&&next<=0xdfff)i++;
   size+=2;
  }
  return size;
 }

 function emptyBucket(){return {entries:create(null),size:0,bytes:0};}
 function emptyStorage(){return {global:emptyBucket(),screen:emptyBucket()};}
 let storage=emptyStorage(),dirty=false;

 function checkLocation(location){
  if(location!==SCREEN&&location!==GLOBAL)throw new TypeError('Invalid SceneScript localStorage location');
 }
 function checkKey(key){
  if(typeof key!=='string')throw new TypeError('SceneScript localStorage requires a string key');
 }
 function encode(value){
  // Count a lower bound while visiting the value so huge sparse arrays also stop early.
  let minimum=0;
  const text=stringify(value,function(key,item){
   if(typeof item==='string')minimum+=item.length;
   if(isArray(this))minimum++;
   else if(item!==undefined&&typeof item!=='function'&&typeof item!=='symbol')minimum+=key.length;
   if(minimum>LIMIT)quota();
   return item;
  });
  if(text===undefined)throw new TypeError('SceneScript localStorage requires a JSON-serializable value');
  return text;
 }
 function store(state,location,key,value){
  const bucket=state[location],old=bucket.entries[key];
  if(old&&old.value===value)return false;
  const member=stringify(key)+':'+value;
  const bytes=utf8Bytes(member);
  // Keep the serialized byte count up to date without rebuilding both buckets on every set.
  const increase=old?bytes-old.bytes:bytes+(bucket.size?1:0);
  if(EMPTY.length+state.global.bytes+state.screen.bytes+increase>LIMIT)quota();
  bucket.entries[key]={member,value,bytes};
  if(!old)bucket.size++;
  bucket.bytes+=increase;
  return true;
 }
 function dictionary(value){return value!==null&&typeof value==='object'&&!isArray(value);}
 function members(bucket){
  const list=keys(bucket.entries);
  for(let i=0;i<list.length;i++)list[i]=bucket.entries[list[i]].member;
  return join(list,',');
 }

 globalThis.__ls_scene_storage_configure=function(serialized){
  const next=emptyStorage();
  if(serialized!==''){
   if(typeof serialized!=='string')throw new TypeError('Invalid SceneScript localStorage snapshot');
   if(utf8Bytes(serialized)>LIMIT)quota();
   const data=parse(serialized);
   if(!dictionary(data)||keys(data).length!==2||!own(data,GLOBAL)||!own(data,SCREEN)||
      !dictionary(data.global)||!dictionary(data.screen))throw new TypeError('Invalid SceneScript localStorage snapshot');
   for(const location of [GLOBAL,SCREEN]){
    const source=data[location];
    for(const key of keys(source))store(next,location,key,stringify(source[key]));
   }
  }
  storage=next;
  dirty=false;
 };
 globalThis.__ls_scene_storage_snapshot=function(){
  if(!dirty)return undefined;
  const result='{"global":{'+members(storage.global)+'},"screen":{'+members(storage.screen)+'}}';
  dirty=false;
  return result;
 };

 defineProperty(globalThis,'localStorage',{enumerable:true,value:freeze({
  LOCATION_SCREEN:SCREEN,
  LOCATION_GLOBAL:GLOBAL,
  get(key,location=SCREEN){
   checkKey(key);
   checkLocation(location);
   if(key.length>LIMIT)return undefined;
   const entry=storage[location].entries[key];
   return entry?parse(entry.value):undefined;
  },
  set(key,value,location=SCREEN){
   checkKey(key);
   checkLocation(location);
   if(key.length>LIMIT)quota();
   if(store(storage,location,key,encode(value)))dirty=true;
  },
  delete(key,location=SCREEN){
   checkKey(key);
   checkLocation(location);
   if(key.length>LIMIT)return false;
   const bucket=storage[location],entry=bucket.entries[key];
   if(!entry)return false;
   delete bucket.entries[key];
   bucket.size--;
   bucket.bytes-=entry.bytes+(bucket.size?1:0);
   dirty=true;
   return true;
  },
  clear(location=SCREEN){
   checkLocation(location);
   if(storage[location].size){
    storage[location]=emptyBucket();
    dirty=true;
   }
  }
 })});
})();
)LSSTORAGE";
