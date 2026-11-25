// Private raster atlases for explicit and authored Web fonts.
'use strict';
const fs=require('node:fs'),path=require('node:path'),crypto=require('node:crypto');
const {loadAtlas}=require('./we_text.cjs');
const {bakeFontBytes}=require('./we_scene_font_bake.cjs');
const DECODED_LIMIT=24*1024*1024,PAYLOAD_LIMIT=32*1024*1024,METRICS_LIMIT=1024*1024;
function need(ok,why){if(!ok)throw Error('Web font plan: '+why);}
function object(value){return value!==null&&typeof value==='object'&&(Object.getPrototypeOf(value)===Object.prototype||Object.getPrototypeOf(value)===null);}
function asciiLower(value){return value.replace(/[A-Z]/g,c=>c.toLowerCase());}
function canonicalFamily(value){
 need(typeof value==='string'&&value.length>=1&&value.length<=128&&!/[^\x20-\x7e]/.test(value),'family must be1..128 printable ASCII characters');
 const canonical=asciiLower(value.trim().replace(/ +/g,' '));need(canonical.length>0,'empty canonical family');return canonical;
}
const hash=value=>crypto.createHash('sha256').update(value).digest('hex');
function metricsBytes(file){
 need(typeof file==='string'&&file.length>0&&file.length<=4096&&path.isAbsolute(file),'explicit absolute metrics/RGBA paths required');
 const stat=fs.statSync(file);need(stat.isFile()&&stat.size<=METRICS_LIMIT,'metrics exceeds1MiB');const bytes=fs.readFileSync(file);need(bytes.length===stat.size&&bytes.length<=METRICS_LIMIT,'metrics changed during read');return bytes;
}
function planFontResources(mapping,{assets:priorAssets=[],payload:priorPayload=[]}={}){
 need(object(mapping),'family mapping must be an object');
 const entries=Object.entries(mapping);need(entries.length<=16,'at most16 family aliases');
 need(Array.isArray(priorAssets)&&priorAssets.length<=1024&&Array.isArray(priorPayload),'invalid prior assets/payload');
 let priorPayloadBytes=0,priorDecodedBytes=0;const names=new Set();
 for(const bytes of priorPayload){need(Buffer.isBuffer(bytes),'prior payload must contain Buffers');priorPayloadBytes+=bytes.length;need(priorPayloadBytes<=PAYLOAD_LIMIT,'prior payload exceeds32MiB');}
 for(const asset of priorAssets){
  need(object(asset)&&typeof asset.name==='string'&&asset.name.length>0&&asset.name.length<=1024,'invalid prior asset name');const key=asciiLower(asset.name);need(!names.has(key),'duplicate prior asset name');names.add(key);
  need(Number.isSafeInteger(asset.width)&&asset.width>=1&&asset.width<=2048&&Number.isSafeInteger(asset.height)&&asset.height>=1&&asset.height<=2048,'invalid prior decoded dimensions');
  const decoded=asset.width*asset.height*4;need(Number.isSafeInteger(asset.offset)&&asset.offset>=0&&asset.length===decoded&&asset.offset+decoded<=priorPayloadBytes,'invalid prior RGBA range');
  priorDecodedBytes+=decoded;need(priorDecodedBytes<=DECODED_LIMIT,'prior decoded images exceed24MiB');
 }
 const aliases=new Set(),ordered=[];
 for(const [family,entry] of entries){
  const canonical=canonicalFamily(family);need(!aliases.has(canonical),'duplicate canonical family');aliases.add(canonical);
  need(object(entry)&&Object.keys(entry).length===2&&Object.hasOwn(entry,'metricsFile')&&Object.hasOwn(entry,'rgbaFile'),'entry requires only metricsFile/rgbaFile');
  for(const key of ['metricsFile','rgbaFile'])need(typeof entry[key]==='string'&&entry[key].length>0&&entry[key].length<=4096&&path.isAbsolute(entry[key]),'explicit absolute metrics/RGBA paths required');
  ordered.push({canonical,entry});
 }
 ordered.sort((a,b)=>a.canonical<b.canonical?-1:a.canonical>b.canonical?1:0);
 const assets=[],payload=[],fonts=[],families=Object.create(null),provided=[];const pixelCandidates=new Map(),faceCandidates=new Map();let newBytes=0,unicode=false;
 for(const {canonical,entry} of ordered){
  const before=metricsBytes(entry.metricsFile),atlas=loadAtlas(entry,{unicode:true}),after=metricsBytes(entry.metricsFile);need(before.equals(after),'metrics changed during atlas validation');
  need(Number.isFinite(atlas.font.em)&&atlas.font.em>=1&&atlas.font.em<=2048,'web font em must be1..2048');
  // Stable code ordering makes semantically identical glyph tables share faces.
  const metrics={...atlas.font,glyphs:atlas.font.glyphs.map(g=>({...g})).sort((a,b)=>a.code-b.code)};
  unicode ||= metrics.glyphs.some(glyph=>glyph.code>126);
  const rgbaSHA=hash(atlas.rgba),pixelKey=metrics.atlasWidth+'x'+metrics.atlasHeight+':'+rgbaSHA;
  let localAsset;
  for(const candidate of pixelCandidates.get(pixelKey)||[]){if(payload[candidate].equals(atlas.rgba)){localAsset=candidate;break;}}
  if(localAsset===undefined){
   need(priorAssets.length+assets.length<1024,'asset count exceeds1024');
   need(priorDecodedBytes+newBytes+atlas.rgba.length<=DECODED_LIMIT,'decoded images exceed24MiB');need(priorPayloadBytes+newBytes+atlas.rgba.length<=PAYLOAD_LIMIT,'payload exceeds32MiB');
   const base='webfont/'+rgbaSHA.slice(0,24);let name=base,suffix=0;while(names.has(asciiLower(name))){need(++suffix<=1040,'private-name allocation exhausted');name=base+'-'+suffix;}names.add(asciiLower(name));
   localAsset=assets.length;assets.push({name,role:'font',offset:priorPayloadBytes+newBytes,length:atlas.rgba.length,width:metrics.atlasWidth,height:metrics.atlasHeight});payload.push(atlas.rgba);newBytes+=atlas.rgba.length;
   const candidates=pixelCandidates.get(pixelKey)||[];candidates.push(localAsset);pixelCandidates.set(pixelKey,candidates);
  }
  const font={asset:priorAssets.length+localAsset,...metrics};const canonicalMetrics=JSON.stringify(font);let face=faceCandidates.get(canonicalMetrics);
  if(face===undefined){need(fonts.length<16,'face count exceeds16');face=fonts.length;fonts.push(font);faceCandidates.set(canonicalMetrics,face);}
  Object.defineProperty(families,canonical,{value:face,enumerable:true,writable:true,configurable:true});
  provided.push({family:canonical,font:face,asset:font.asset,metricsSHA256:hash(before),normalizedFontSHA256:hash(Buffer.from(canonicalMetrics)),rgbaSHA256:rgbaSHA});
 }
 return {assets,payload,unicode,web:{fonts,fontFamilies:families},report:{provided,aliases:ordered.length,faces:fonts.length,newPrivateAssets:assets.length,priorDecodedBytes,newDecodedBytes:newBytes,totalDecodedBytes:priorDecodedBytes+newBytes,priorPayloadBytes,newPayloadBytes:newBytes,totalPayloadBytes:priorPayloadBytes+newBytes,totalAssets:priorAssets.length+assets.length},warnings:ordered.length?[unicode?'Provided single-line Unicode glyph atlas; shaping and browser typography equivalence are outside this subset.':'Provided single-line ASCII atlas metrics and pixels; shaping and browser typography equivalence are outside this subset.']:[]};
}

function planBundledWebFonts(faces,{assets,payload,explicitFamilies,read,warn,fits,scratchRoot,extraCodes}){
 const available=16-Object.keys(explicitFamilies).length;
 if(available<=0||!faces.length)return;
 const chosen=Object.create(null),provided=Object.create(null),cache=new Map();
 let scratch,plan;
 try{
  for(const {family,sources} of [...faces].reverse()){
   let key;
   try{key=canonicalFamily(family);}catch{continue;}
   if(Object.hasOwn(explicitFamilies,key)||Object.hasOwn(chosen,key))continue;
   let failure;
   for(const name of sources){
    const extension=path.extname(name).toLowerCase();
    if(!['.ttf','.otf','.woff','.woff2'].includes(extension))continue;
    if(!cache.has(name)){
     if(cache.size>=16)continue;
     if(!scratch){
      fs.mkdirSync(scratchRoot,{recursive:true});
      scratch=fs.mkdtempSync(path.join(path.resolve(scratchRoot),'web-fonts-'));
     }
     try{
      const bytes=read(name,16*1024*1024);
      try{
       cache.set(name,bakeFontBytes(bytes,extension,scratch,extraCodes));
      }catch(error){
       if(!extraCodes.length||!['.ttf','.otf'].includes(extension)||
          !error.message.includes('Explicit codepoint lists require fontTools'))throw error;
       cache.set(name,bakeFontBytes(bytes,extension,scratch));
       warn('Bundled web font '+JSON.stringify(family)+' uses ASCII coverage because fontTools is unavailable.');
      }
     }catch(error){cache.set(name,error);}
    }
    const baked=cache.get(name);
    if(baked instanceof Error){failure=baked.message;continue;}
    try{
     const candidate=planFontResources({...chosen,[key]:baked},{assets,payload});
     if(!fits(candidate)){failure='bundle or manifest limit';continue;}
     chosen[key]=baked;
     provided[key]=name;
     plan=candidate;
     break;
    }catch(error){failure=error.message;}
   }
   if(!Object.hasOwn(chosen,key)&&failure)warn('Skipped bundled web font '+JSON.stringify(family)+': '+failure);
   if(Object.keys(chosen).length>=available)break;
  }
 }finally{
  if(scratch)fs.rmSync(scratch,{recursive:true,force:true});
 }
 if(plan)plan.report.provided=plan.report.provided.map(entry=>({...entry,source:provided[entry.family]}));
 return plan;
}

function readWebMapping(file){
 need(typeof file==='string'&&file.length>0&&file.length<=4096,'mapping JSON path required');file=path.resolve(file);
 const raw=JSON.parse(metricsBytes(file).toString('utf8'));need(object(raw),'mapping JSON must be an object');const entries=Object.entries(raw);need(entries.length<=16,'at most16 family aliases');
 const result=Object.create(null),seen=new Set(),base=path.dirname(file);
 for(const [family,entry] of entries){
  const canonical=canonicalFamily(family);need(!seen.has(canonical),'duplicate canonical family');seen.add(canonical);
  need(object(entry)&&Object.keys(entry).length===2&&Object.hasOwn(entry,'metricsFile')&&Object.hasOwn(entry,'rgbaFile'),'entry requires only metricsFile/rgbaFile');
  const resolved={};for(const key of ['metricsFile','rgbaFile']){need(typeof entry[key]==='string'&&entry[key].length>0&&entry[key].length<=4096,'explicit metrics/RGBA path required');resolved[key]=path.resolve(base,entry[key]);}
  Object.defineProperty(result,family,{value:resolved,enumerable:true,writable:true,configurable:true});
 }
 return result;
}
module.exports={canonicalFamily,planFontResources,planBundledWebFonts,readWebMapping};
