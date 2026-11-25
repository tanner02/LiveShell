// Bounded offline import only: reads assets, never executes wallpaper scripts/shaders.
'use strict';
const fs=require('node:fs'), path=require('node:path'), crypto=require('node:crypto');
const {Script}=require('node:vm');
const {openPackage}=require('./we_package.cjs');
const {convertTextureFrames}=require('./we_texture_frames.cjs');
const {buildScene,SceneRasterBudgetError,usesSceneArtwork}=require('./we_scene.cjs');
const {lookupSourceIndex}=require('./we_effect_bindings.cjs');
const {collectSceneScripts}=require('./we_scenescript.cjs');
const {collectWebImages,discoverWebProjectFiles,decodeStaticImage}=require('./we_web_images.cjs');
const {collectWebResources}=require('./we_web_resources.cjs');
const {inlineStylesheet,rewriteDocumentTags,resolveStylesheetPath}=require('./we_web_stylesheets.cjs');
const {createStylesheetExpander}=require('./we_web_css_imports.cjs');
const {collectWebModules}=require('./we_web_modules.cjs');
const {collectWebVideos,stageSceneVideo,encodeVideos}=require('./we_web_video.cjs');
const {discoverInlineSvg}=require('./we_web_inline_svg.cjs');
const {readMapping,validateMapping,createFontAtlasImporter,fontAssetKey,FONT_ASSET_LIMIT}=require('./we_text.cjs');
const {createSceneFontBaker}=require('./we_scene_font_bake.cjs');
const {planFontResources,planBundledWebFonts,readWebMapping}=require('./we_web_fonts.cjs');
const {findWebFontFaces}=require('./we_web_font_faces.cjs');
const {encodeQoi}=require('./we_raster_codec.cjs');
const LIMIT=32*1024*1024, JSON_LIMIT=4*1024*1024;
const QOI_RASTER_VERSION=69;
const SCENE_VIDEO_VERSION=153;
const WEB_STYLESHEET_URL_VERSION=104;
const FULL_HD_WEB_VERSION=105;
const WEB_BINARY_RESOURCE_VERSION=106;
const WEB_TEXTURE_RESOURCE_VERSION=107;
const WEBGL_CLASSIC_LIMIT=3*1024*1024;
const JAVASCRIPT_MIME_ESSENCES=new Set([
 'application/ecmascript','application/javascript','application/x-ecmascript','application/x-javascript',
 'text/ecmascript','text/javascript','text/javascript1.0','text/javascript1.1','text/javascript1.2',
 'text/javascript1.3','text/javascript1.4','text/javascript1.5','text/jscript','text/livescript',
 'text/x-ecmascript','text/x-javascript',
]);
function check(ok,msg){if(!ok)throw Error(msg);}
function hasWebModuleSyntax(source){
 if(!/\b(?:import|export)\b/.test(source))return false;
 // A classic-script parser rejects static module declarations. Make dynamic
 // imports fail too by replacing possible call tokens in a temporary copy.
 // Property methods can use reserved words. The trailing space preserves
 // offsets, and the trivia patterns stop at the first comment terminator.
 const dynamicImport=/(?<![$\p{ID_Continue}\u200c\u200d#])import(?=(?:\s|\/\*(?:[^*]|\*(?!\/))*\*\/|\/\/[^\r\n\u2028\u2029]*(?=[\r\n\u2028\u2029]|$))*\()/gu;
 try{
  // After a minus, "if" is invalid in an operand and keeps the "i" of any
  // regular-expression character range in the probe.
  new Script(source.replace(dynamicImport,(_,offset)=>source[offset-1]==='-'?'if    ':'const '));
  return false;
 }catch(error){
  if(!(error instanceof SyntaxError))throw error;
  return true;
 }
}
function checkWebScriptApis(source,webgl){
 // The experimental GPU host has no Worker constructor. Let authored
 // exception-handling fallbacks run there without accepting worker scripts.
 check(!/\bimportScripts\b|\bSharedWorker\s*\(|\bserviceWorker\s*(?:\?\.|\.)\s*register\s*\(/.test(source)&&
  (webgl||!/\bWorker\s*\(/.test(source)),
  'Web workers and importScripts are unsupported');
 if(!webgl){
  check(!/\b(?:WebGLRenderingContext|WebGL2RenderingContext)\b|getContext\s*(?:\?\.\s*)?\(\s*['"`](?:webgl|experimental-webgl)/i.test(source),
   'WebGL source requires --webgl and a supported WebGL context');
  return;
 }
 check(!/\bgetContext\s*(?:\?\.\s*)?\(\s*(['"`])experimental-webgl2\1/i.test(source),
  'The experimental-webgl2 context name is unsupported');
}
function safeName(name){
 check(typeof name==='string'&&name.length>0&&!/^[\\/]|[\x00-\x1f:*?"<>|]/.test(name),'Unsafe asset path');
 const parts=name.split(/[\\/]/);
 check(parts.every(p=>p&&p!=='.'&&p!=='..'&&!/[. ]$/.test(p)&&!/^(con|prn|aux|nul|com[1-9]|lpt[1-9])(?:\.|$)/i.test(p)),'Unsafe asset path');
 return parts.join('/');
}
function resolveLocal(root,name){
 name=name.replace(/^\.\//,''); name=safeName(name);
 const file=path.resolve(root,...name.split('/')), real=fs.realpathSync(file), rel=path.relative(fs.realpathSync(root),real);
 check(rel&&!rel.startsWith('..')&&!path.isAbsolute(rel),'Asset escapes project root');
 check(fs.statSync(real).isFile(),'Asset is not a regular file'); return real;
}
function sceneFontNames(pkg, folder, assets, warn) {
 const fonts = new Map();
 function remember(name) {
  const key = fontAssetKey(name);
  if (key === undefined || fonts.has(key)) return true;
  if (fonts.size === FONT_ASSET_LIMIT) {
   warn('SceneScript font catalog stopped after 256 entries.');
   return false;
  }
  fonts.set(key, name);
  return true;
 }
 for (const entry of pkg?.entries || []) if (!remember(entry.name)) return [...fonts.values()];

 // Registration needs only names. Inspect directory entries without opening font files.
 let visited = 0;
 for (const root of new Set([folder, assets].filter(Boolean))) {
  const pending = ['fonts'];
  while (pending.length) {
   const name = pending.pop();
   if (name.length > 512) continue;
   const dirPath = path.join(root, name);
   if (!fs.lstatSync(dirPath, { throwIfNoEntry: false })?.isDirectory()) continue;
   const dir = fs.opendirSync(dirPath);
   const entries = [];
   try {
    for (let entry; (entry = dir.readSync()) !== null;) {
     if (++visited > 4096) {
      warn('SceneScript loose font discovery stopped after 4096 directory entries.');
      return [...fonts.values()];
     }
     entries.push(entry);
    }
   } finally { dir.closeSync(); }
   entries.sort((a, b) => a.name < b.name ? -1 : a.name > b.name ? 1 : 0);
   for (const entry of entries) {
    const member = name + '/' + entry.name;
    if (entry.isDirectory()) pending.push(member);
    else if (entry.isFile() && !remember(member)) return [...fonts.values()];
   }
  }
 }
 return [...fonts.values()];
}
function readBounded(file,max=LIMIT,expected){
 if(!expected){const st=fs.statSync(file);check(st.isFile()&&st.size<=max,'Source file exceeds limit: '+path.basename(file));return fs.readFileSync(file);}
 const fd=fs.openSync(file,fs.constants.O_RDONLY|(fs.constants.O_NOFOLLOW||0)|(fs.constants.O_NONBLOCK||0));
 try{
  const unchanged=stat=>stat.isFile()&&stat.dev===expected.dev&&stat.ino===expected.ino&&
   stat.size===expected.size&&stat.mtimeMs===expected.mtimeMs&&stat.ctimeMs===expected.ctimeMs;
  const st=fs.fstatSync(fd);
  check(unchanged(st)&&st.size<=max,'Source file changed or exceeds limit: '+path.basename(file));
  const data=Buffer.alloc(st.size);
  for(let offset=0;offset<data.length;){
   const count=fs.readSync(fd,data,offset,data.length-offset,offset);
   check(count>0,'Source file changed while reading: '+path.basename(file));
   offset+=count;
  }
  check(unchanged(fs.fstatSync(fd)),'Source file changed while reading: '+path.basename(file));
  return data;
 }finally{fs.closeSync(fd);}
}
function reader(buffer){let p=0;return {get pos(){return p;},bytes(n){check(Number.isSafeInteger(n)&&n>=0&&p+n<=buffer.length,'Truncated binary');const b=buffer.subarray(p,p+n);p+=n;return b;},u32(){return this.bytes(4).readUInt32LE();},i32(){return this.bytes(4).readInt32LE();},f32(){const x=this.bytes(4).readFloatLE();check(Number.isFinite(x),'Nonfinite binary float');return x;},str(){const n=this.u32();check(n<=65536,'Oversized index string');return this.bytes(n).toString('utf8');}};}
function parsePackage(buffer){
 const r=reader(buffer),version=r.str();check(/^PKGV/.test(version),'Invalid PKGV header');const count=r.u32();check(count<=100000,'Too many package entries');
 const entries=[],names=new Set();
 for(let i=0;i<count;i++){const name=safeName(r.str()),key=name.toLowerCase();check(!names.has(key),'Duplicate package path');names.add(key);entries.push({name,offset:r.u32(),length:r.u32()});}
 const base=r.pos, result=new Map();
 for(const e of entries){check(e.offset<=buffer.length-base&&e.length<=buffer.length-base-e.offset,'Package entry range invalid');result.set(e.name,buffer.subarray(base+e.offset,base+e.offset+e.length));}
 return {version,entries,files:result};
}
function lz4(input,size){
 check(Number.isSafeInteger(size)&&size>=0&&size<=LIMIT,'LZ4 output exceeds limit');const out=Buffer.alloc(size);let s=0,d=0;
 function length(n){if(n===15){let v;do{check(s<input.length,'Truncated LZ4 length');v=input[s++];n+=v;check(n<=size,'LZ4 length exceeds output');}while(v===255);}return n;}
 while(s<input.length){const token=input[s++],l=length(token>>>4);check(s+l<=input.length&&d+l<=size,'Invalid LZ4 literals');input.copy(out,d,s,s+l);s+=l;d+=l;if(s===input.length)break;check(s+2<=input.length,'Truncated LZ4 offset');const offset=input.readUInt16LE(s);s+=2;check(offset>0&&offset<=d,'Invalid LZ4 backreference');const n=length(token&15)+4;check(d+n<=size,'LZ4 match overflow');for(let i=0;i<n;i++)out[d+i]=out[d+i-offset];d+=n;}
 check(d===size,'LZ4 decoded size mismatch');return out;
}
function parseTexture(buffer,options={}){
 const r=reader(buffer);check(r.bytes(9).toString()==='TEXV0005\0'&&r.bytes(9).toString()==='TEXI0001\0','Unsupported TEX header');
 const format=r.u32(),flags=r.u32(),tw=r.u32(),th=r.u32(),width=r.u32(),height=r.u32();r.u32();
 check(width>0&&height>0&&width<=16384&&height<=16384&&tw<=16384&&th<=16384,'Invalid source texture dimensions');
 const container=r.bytes(9).toString(),images=r.u32();check(images>0&&images<=128,'Invalid TEX image count');let fif=0xffffffff;
 if(container==='TEXB0003\0'||container==='TEXB0004\0')fif=r.u32();
 if(container==='TEXB0004\0')check(r.u32()!==1,'Video texture unsupported');
 check(['TEXB0001\0','TEXB0002\0','TEXB0003\0','TEXB0004\0'].includes(container),'Unsupported TEX container');
 if(flags&32){
  check(options.sceneVideo&&container==='TEXB0003\0'&&format===0&&!(flags&4)&&images===1&&fif===0xffffffff,
   'Video texture unsupported');
  check(tw===width&&th===height&&r.u32()===1&&r.u32()===width&&r.u32()===height&&r.u32()===0&&r.u32()===0,
   'Invalid embedded TEX video surface');
  const size=r.u32();
  check(size>=16&&size<=LIMIT&&size===buffer.length-r.pos,'Invalid embedded TEX video size');
  const video=r.bytes(size);
  check(video.toString('ascii',4,8)==='ftyp'&&video.readUInt32BE(0)>=16&&video.readUInt32BE(0)<=size,
   'Embedded TEX video requires an MP4 payload');
  return {width,height,format,flags,fif,video};
 }
 const surfaces=[];
 for(let i=0;i<images;i++){const mips=r.u32();check(mips>0&&mips<=32,'Invalid mipmap count');for(let m=0;m<mips;m++){
  const w=r.u32(),h=r.u32();check(w>0&&h>0&&w<=16384&&h<=16384,'Invalid mip dimensions');let compression=0,decoded=0;if(container!=='TEXB0001\0'){compression=r.u32();decoded=r.u32();}const n=r.u32();check(n<=256*1024*1024&&decoded<=(options.lazy?512*1024*1024:LIMIT)&&compression<=1,'Unsupported mip compression/size');const bytes=r.bytes(n);
  if(m===0)surfaces.push({width:w,height:h,data:compression&&!options.lazy?lz4(bytes,decoded):bytes,compression:options.lazy?compression:0,decodedSize:compression?decoded:n});
 }}
 const frames=[];let frameWidth=width,frameHeight=height;
 if(flags&4){
  const v=r.bytes(9).toString();
  check(['TEXS0001\0','TEXS0002\0','TEXS0003\0'].includes(v),'Unsupported TEX animation');
  const count=r.u32();
  check(count>0&&count<=4096,'Invalid texture frame count');
  if(v==='TEXS0003\0'){frameWidth=r.u32();frameHeight=r.u32();}
  const legacyInteger=v==='TEXS0001\0';
  for(let i=0;i<count;i++){
   const frameNumber=r.u32(),writtenDuration=r.f32();
   // A particle atlas selects its cell by lifetime or seed. Zero durations
   // in these TEX files are valid cell metadata for the image converter.
   const duration=options.particleAtlas&&writtenDuration===0?1:writtenDuration;
   check(frameNumber<images&&duration>0,'Invalid animation frame');
   const a=[];
   for(let j=0;j<6;j++)a.push(legacyInteger?r.u32():r.f32());
   frames.push({frameNumber,duration,x:a[0],y:a[1],width1:a[2],
    width2:legacyInteger?0:a[3],height2:legacyInteger?0:a[4],height1:a[5]});
  }
  if(v!=='TEXS0003\0'){frameWidth=frames[0].width1;frameHeight=frames[0].height1;}
 }
 return {format,flags,textureWidth:tw,textureHeight:th,width,height,frameWidth,frameHeight,fif,surfaces,frames};
}
function value(v,fallback){return v===undefined?fallback:v&&typeof v==='object'&&!Array.isArray(v)&&'value'in v?v.value:v;}
function vector(v,fallback){v=value(v,fallback);const a=Array.isArray(v)?v:typeof v==='string'?v.trim().split(/\s+/).map(Number):typeof v==='number'?fallback.map(()=>v):fallback;check(a.every(Number.isFinite),'Invalid vector');return a;}
function number(v,fallback){v=Number(value(v,fallback));check(Number.isFinite(v),'Invalid numeric value');return v;}
function applyProjectSettings(project,settings,type){
 const selectedTextures=new Map();
 if(settings===undefined)return selectedTextures;
 const label=type==='scene'?'Scene':'Web';
 check(project.type===type,`${label} settings are supported only for ${type} projects`);
 const isObject=value=>value!==null&&typeof value==='object'&&!Array.isArray(value);
 check(isObject(settings)&&(Object.getPrototypeOf(settings)===Object.prototype||Object.getPrototypeOf(settings)===null),
  `${label} settings must be a JSON object`);
 const entries=Object.entries(settings);
 if(!entries.length)return selectedTextures;
 const declared=project.general?.properties;
 check(isObject(declared),`${label} settings require declared project properties`);
 const properties={...declared};
 for(const [name,requested] of entries){
  check(Object.hasOwn(declared,name),`Unknown ${type} setting ${name}`);
  const definition=declared[name];
  check(isObject(definition)&&Object.hasOwn(definition,'type')&&Object.hasOwn(definition,'value'),`Invalid declaration for ${type} setting ${name}`);
  const setting=`${label} setting ${name}`;
  let value=requested;
  switch(definition.type){
   case 'bool':
    check(typeof requested==='boolean',`${setting} requires a boolean`);
    break;
   case 'slider':
    check(Number.isFinite(requested)&&Math.abs(requested)<=1e9,`${setting} requires a finite number`);
    for(const bound of ['min','max'])if(Object.hasOwn(definition,bound)){
     const limit=definition[bound];
     check(Number.isFinite(limit)&&(bound==='min'?requested>=limit:requested<=limit),`${setting} is outside its declared range`);
    }
    break;
   case 'color': {
    const channels=typeof requested==='string'&&requested.trim()
     ?requested.trim().split(/\s+/).map(Number):requested;
    check(Array.isArray(channels)&&channels.length===3&&Array.from(channels).every(n=>Number.isFinite(n)&&n>=0&&n<=1),
     `${setting} requires three RGB components in [0, 1]`);
    if(type==='web')value=channels.join(' ');
    break;
   }
   case 'combo':
    check((typeof requested==='string'||Number.isFinite(requested))&&Array.isArray(definition.options)&&
     definition.options.some(option=>isObject(option)&&Object.hasOwn(option,'value')&&option.value===requested),
    `${setting} requires a declared combo value`);
    break;
   case 'textinput':
    check(typeof requested==='string',`${setting} requires text`);
    break;
   case 'scenetexture':
    check(type==='scene'&&typeof requested==='string'&&requested.length<=4096&&requested.isWellFormed()&&
     !/[\x00-\x1f]/.test(requested),`${setting} requires a local still-image path or an empty string`);
    check(selectedTextures.size<64,'Too many scene texture choices');
    selectedTextures.set(name,requested);
    continue; // Importer-only path. Never copy it into a bundle or a script property.
   default:
    throw Error(`Unsupported type for ${type} setting ${name}`);
  }
  properties[name]={...definition,value};
 }
 project.general={...project.general,properties};
 return selectedTextures;
}
function resolveSceneTexture(base,selected){
 const localAbsolute=file=>process.platform==='win32'?/^[A-Za-z]:[\\/]/.test(file):/^\/(?!\/)/.test(file);
 check(!/^[\\/]{2}|^[A-Za-z][A-Za-z0-9+.-]*:(?![\\/])/.test(selected),'Expected a local file path');
 let file;
 if(path.isAbsolute(selected)){
  check(localAbsolute(selected),'Expected a local file path');
  const root=path.parse(selected).root;
  file=resolveLocal(root,selected.slice(root.length));
 }else{
  const directory=path.resolve(base);
  check(localAbsolute(directory),'Expected a local settings directory');
  file=resolveLocal(directory,selected);
 }
 check(localAbsolute(file),'Expected a local file path');
 return file;
}
function keepsMoreSceneContent(preferred,compact){
 const candidateLayers=new Map(compact.manifest.scene.layers.map(layer=>[layer.node,layer]));
 const effectKey=(effect,index)=>JSON.stringify([lookupSourceIndex(effect)??index,effect.type]);
 const moreLayers=candidateLayers.size>preferred.manifest.scene.layers.length;
 let improved=moreLayers;
 // Compact textures can make additional producers available earlier in draw
 // order. They may fill the same capture budget with a different set of
 // shader inputs, even while keeping every image layer from the first import.
 const rasterCaptureInputs=new Set(preferred.manifest.scene.layers
  .filter(layer=>moreLayers&&layer.copyBackground&&layer.shaderCapture!==undefined)
  .map(layer=>-4-layer.shaderCapture));
 const usesRasterCapture=effect=>effect.type==='shadergraph'&&
  preferred.manifest.shaderGraphs[effect.program].passes.some(pass=>
   pass.inputs?.some(input=>rasterCaptureInputs.has(input.source)));
 for(const layer of preferred.manifest.scene.layers){
  const candidate=candidateLayers.get(layer.node);
  if(!candidate)return false;
  const effects=new Set(candidate.effects.map(effectKey));
  if(layer.effects.some((effect,index)=>!effects.has(effectKey(effect,index))&&
     (!rasterCaptureInputs.size||!usesRasterCapture(effect))))return false;
  improved ||= candidate.effects.length>layer.effects.length;
 }
 return improved;
}
class SceneVideoEncodeError extends SceneRasterBudgetError {}

function importProject(folder,options={}){
 try{return importProjectWithTextures(folder,options);}
 catch(error){
  if(!options.partial||!(error instanceof SceneVideoEncodeError))throw error;
  return importProjectWithTextures(folder,options,error.message);
 }
}

function importProjectWithTextures(folder,options,videoFailure){
 if(options.textureResolution!==undefined&&options.textureResolution!=='auto')return importProjectOnce(folder,options,undefined,false,videoFailure);
 const budget={rasterLimitHit:false};
 let preferred,preferredError;
 try{preferred=importProjectOnce(folder,{...options,textureResolution:'cpu'},budget,false,videoFailure);}
 catch(error){
  if(!(error instanceof SceneRasterBudgetError))throw error;
  preferredError=error;
 }
 if(preferred&&!budget.rasterLimitHit)return preferred;
 let compact;
 try{compact=importProjectOnce(folder,{...options,textureResolution:'compact'},undefined,true,videoFailure);}
 catch(error){
  if(preferredError)throw preferredError;
  return preferred;
 }
 if(!preferred||keepsMoreSceneContent(preferred,compact))return compact;
 return preferred;
}
function packSceneRasters(manifest,payload){
 let rawOffset=0,storedOffset=0;
 check(manifest.assets.length===payload.length,'Unexpected scene raster layout');
 for(let i=0;i<payload.length;i++){
  const asset=manifest.assets[i],pixels=payload[i];
  check(asset.offset===rawOffset&&asset.length===pixels.length,'Unexpected scene raster span');
  rawOffset+=pixels.length;
  const packed=encodeQoi(pixels,asset.width,asset.height);
  if(packed&&packed.length+20<pixels.length){
   payload[i]=packed;asset.encoding='qoi';
   manifest.version=Math.max(manifest.version,QOI_RASTER_VERSION);
  }
  asset.offset=storedOffset;asset.length=payload[i].length;storedOffset+=asset.length;
 }
 return storedOffset;
}

function appendSceneVideos(manifest,payload,clips){
 manifest.version=Math.max(manifest.version,SCENE_VIDEO_VERSION);
 const start=packSceneRasters(manifest,payload);
 const normalize=media=>media.map(({offset,length,width,height,fps,frames},index)=>
  ({asset:clips[index].asset,offset,length,width,height,fps,frames}));
 let result;
 try{
  result=encodeVideos(clips,{
   start,available:LIMIT-12-start,
   fits(media,length){
    manifest.scene.videos=normalize(media);
    const jsonBytes=Buffer.byteLength(JSON.stringify(manifest));
    return jsonBytes<=JSON_LIMIT&&12+jsonBytes+start+length<=LIMIT;
   },
  },'Scene');
 }catch(error){
  throw new SceneVideoEncodeError(error.message);
 }
 if(!result)throw new SceneVideoEncodeError('Scene video exceeds the 32MiB bundle budget');
 payload.push(...result.payload);
}

function importProjectOnce(folder,options,budget,autoCompact=false,videoFailure){
 if(options.fontAtlases!==undefined)validateMapping(options.fontAtlases);
 check(options.flatSolids===undefined||typeof options.flatSolids==='boolean','flatSolids must be boolean');
 check(options.sourceShaders===undefined||typeof options.sourceShaders==='boolean','sourceShaders must be boolean');
 check(options.webgl===undefined||typeof options.webgl==='boolean','webgl must be boolean');
 check(options.webVideo===undefined||typeof options.webVideo==='boolean','webVideo must be boolean');
 const textureResolution=options.textureResolution;
 check(['cpu','compact','original'].includes(textureResolution),'Invalid textureResolution: expected auto, cpu, compact, or original');
 const {webGpuResolution,webgl,webVideo}=options;
 check(webGpuResolution===undefined||webGpuResolution==='640x360'||webGpuResolution==='1920x1080',
  'Invalid webGpuResolution: expected 640x360 or 1920x1080');
 folder=fs.realpathSync(folder);const metadata=readBounded(resolveLocal(folder,'project.json'),JSON_LIMIT),project=JSON.parse(metadata),warnings=[];project.type=String(project.type).toLowerCase();let consumed=metadata.length;const warn=s=>{if(!warnings.includes(s))warnings.push(s);};
 const selectedTextures=applyProjectSettings(project,options.sceneSettings,'scene');
 applyProjectSettings(project,options.webSettings,'web');
 const manifest={version:1,type:project.type,title:String(project.title||path.basename(folder)),width:320,height:180,workshopId:/^\d+$/.test(path.basename(folder))?path.basename(folder):'',assets:[],warnings};const payload=[];let webFontReport,webMediaReport,reportWarnings;
 check(textureResolution==='cpu'||project.type==='scene',textureResolution==='compact'?'Compact texture resolution is supported only for scene projects':'Original texture resolution is supported only for scene projects');
 check(options.fontAtlases===undefined||project.type==='scene','Font atlas mappings are supported only for scene projects');
 check(options.webFontAtlases===undefined||project.type==='web','Web font atlas mappings are supported only for web projects');
 check(webGpuResolution===undefined||project.type==='web','Web GPU resolution is supported only for web projects');
 check(!webgl||project.type==='web','WebGL is supported only for web projects');
 check(!webVideo||project.type==='web','Web video is supported only for web projects');
 check(!options.flatSolids||project.type==='scene','Flat solids are supported only for scene projects');
 check(!options.sourceShaders||project.type==='scene','Source shaders are supported only for scene projects');
 check(['scene','web'].includes(project.type),'Only scene/web projects supported');const source={projectSHA256:crypto.createHash('sha256').update(metadata).digest('hex'),files:[]};let pkg;
 if(project.type==='scene'&&fs.existsSync(path.join(folder,'scene.pkg'))){const file=resolveLocal(folder,'scene.pkg');pkg=openPackage(file,safeName);}
 function recordSource(name,data,max,video=false){
  check(data.length<=max,'Asset exceeds bounded read');
  if(source.files.some(f=>f.name===name))return;
  if(!video){
   check(consumed+data.length<=(project.type==='scene'?512*1024*1024:LIMIT),'Source resource budget exceeded');
   consumed+=data.length;
  }
  source.files.push({name,length:data.length,sha256:crypto.createHash('sha256').update(data).digest('hex')});
 }
 function read(name,max=LIMIT){name=safeName(name.replace(/^\.\//,''));let data=pkg?.read(name,max);if(!data){let file;try{file=resolveLocal(folder,name);}catch(e){if(!options.assets)throw e;file=resolveLocal(options.assets,name);}data=readBounded(file,max);}recordSource(name,data,max);return data;}
 function json(name){return JSON.parse(read(name,JSON_LIMIT).toString('utf8'));}
 try{
 if(pkg){source.packageSHA256=pkg.sha256();source.packageVersion=pkg.version;source.packageBytes=pkg.size;}
 if(project.type==='web'){
  const entry=safeName(project.file.replace(/^\.\//,''));
  const entryData=read(entry,JSON_LIMIT);
  let html=entryData.toString('utf8');const scripts=[],css=[],moduleRoots=[],seen=new Set();let inline=0,validModuleHtml;
  let stylesheetUrls=false;
  const entryURL='file:///wallpaper/'+entry.split('/').map(encodeURIComponent).join('/');
  function webSource(name,base=entryURL){
   check(typeof name==='string'&&name.length>0,'Empty web resource path');
   check(!/^(?:[a-z][a-z0-9+.-]*:|\/\/|\/)/i.test(name),'External resource origin unsupported');
   const url=new URL(name,base);check(url.protocol==='file:'&&!url.host&&url.pathname.startsWith('/wallpaper/'),'Unsafe asset path');
   return safeName(decodeURIComponent(url.pathname.slice('/wallpaper/'.length)));
  }
  function webAttributes(text){
   const result=Object.create(null),rx=/([^\t\n\f\r =/>]+)(?:[\t\n\f\r ]*=[\t\n\f\r ]*(?:"([^"]*)"|'([^']*)'|([^\t\n\f\r >]+)))?/g;let match;
   while((match=rx.exec(text))){const key=match[1].toLowerCase();if(Object.hasOwn(result,key))continue;
    const raw=match[2]??match[3]??match[4]??'';
    result[key]=raw.replace(/&(#(?:x[0-9a-f]+|[0-9]+)|amp|quot|apos|lt|gt|nbsp);/gi,(whole,entity)=>{
     if(entity[0]!=='#')return {amp:'&',quot:'"',apos:"'",lt:'<',gt:'>',nbsp:'\u00a0'}[entity.toLowerCase()];
     const n=entity[1].toLowerCase()==='x'?parseInt(entity.slice(2),16):parseInt(entity.slice(1),10);
     return String.fromCodePoint(n>0&&n<=0x10ffff&&(n<0xd800||n>0xdfff)?n:0xfffd);
    });
   }return result;
  }
  function webScriptKind({type,language}){
   const value=(type??(language?'text/'+language:'')).toLowerCase();
   // HTML accepts JavaScript MIME essences with ASCII padding on type.
   const mime=type===undefined?value:value.replace(/^[\t\n\f\r ]+|[\t\n\f\r ]+$/g,'');
   if(value===''||JAVASCRIPT_MIME_ESSENCES.has(mime))return 'classic';
   // Keep LiveShell's existing handling of padded module types.
   if(value.trim()==='module')return 'module';
   if(value==='importmap'||value==='speculationrules')return value;
   return 'data';
  }
  html=rewriteDocumentTags(html,{script(tag,attrs,body){
   const a=webAttributes(attrs),kind=webScriptKind(a);
   if(kind==='data')return;
   if(kind==='importmap'||kind==='speculationrules'){
    warn('Preserved script type="'+kind+'" in HTML. LiveShell does not support its browser behavior.');
    return;
   }
   const external=Object.hasOwn(a,'src');
   if(kind==='module'){
    // Inline module source came from the HTML, whose legacy decoder otherwise
    // preserves classic-script behavior for a malformed UTF-8 byte sequence.
    if(!external)check(validModuleHtml??=Buffer.from(html).equals(entryData),'Inline Web module HTML requires valid UTF-8');
    moduleRoots.push(external?{name:webSource(a.src)}:{source:body});
    return '';
   }
   const name=external?webSource(a.src):'inline-'+inline+++'.js';
   if(path.basename(name).toLowerCase()==='standalone.js'){warn('Skipped standalone.js: runtime supplies Wallpaper Engine properties.');return '';}
   check(!seen.has(name.toLowerCase()),'Duplicate web script');seen.add(name.toLowerCase());
   const text=external?read(name,JSON_LIMIT).toString('utf8'):body;
   if(webgl)check(Buffer.byteLength(text)<=WEBGL_CLASSIC_LIMIT,'WebGL classic script exceeds 3 MiB: '+name);
   checkWebScriptApis(text,webgl);
   check(!hasWebModuleSyntax(text),'WebGL/module imports unsupported in classic scripts');
   scripts.push({name,source:text});return '';
  }});
  let stylesheetBase=entryURL,inlineStylesheetPath=entry,sawBase=false;
  if(/<base(?=[\s/>])/i.test(html))rewriteDocumentTags(html,{base(attrs){
   const {href}=webAttributes(attrs);
   if(sawBase||href===undefined)return;
   sawBase=true;
   try{
    const base=new URL(href,entryURL);
    check(base.protocol==='file:'&&!base.host&&base.pathname.startsWith('/wallpaper/'),'Nonlocal HTML base');
    let pathname=decodeURIComponent(base.pathname.slice('/wallpaper/'.length));
    check(!pathname.includes('\\'),'Invalid HTML base');
    if(base.pathname.endsWith('/'))pathname+='__inline_stylesheet__.css';
    inlineStylesheetPath=safeName(pathname);
    stylesheetBase=base;
   }catch{stylesheetBase=null;}
  }});
  const sheetNames=new Set(),fontFaces=[];
  function rememberStylesheet(name,source){
   const key=name.toLowerCase();
   if(sheetNames.has(key))return;
   sheetNames.add(key);
   css.push({name,source});
  }
  const {expand:expandStylesheet}=createStylesheetExpander({safeName,warn,read(name,max){
   const data=readBounded(resolveLocal(folder,name),max);
   recordSource(name,data,max);
   rememberStylesheet(name,data.toString('utf8'));
   return data;
  }});
  function renderStylesheet(source,name,linked,attributes){
   const result=expandStylesheet(source,name,{linked,allowImports:stylesheetBase!==null});
   if(result.usesVirtualUrls)stylesheetUrls=true;
   if(stylesheetBase!==null&&/^(?:|all|screen)$/i.test(attributes.media?.trim()??'')&&fontFaces.length<64){
    for(const {family,sources} of findWebFontFaces(result.css)){
     const local=[];
     for(const url of sources){
      if(url.includes('#'))continue;
      try{
       const virtual='file:///wallpaper/';
       const file=url.startsWith(virtual)
        ? safeName(decodeURIComponent(url.slice(virtual.length).split('?',1)[0]))
        : resolveStylesheetPath(url,name,safeName);
       local.push(file);
      }catch{/* Skip unsupported candidates and try the next local source. */}
     }
     if(local.length)fontFaces.push({family,sources:local});
     if(fontFaces.length===64)break;
    }
   }
   return result.css;
  }
  function screenStylesheet({media,type}){
   // The playback viewport is selected at load time. Prepare URLs for
   // responsive sheets even if they would be inactive on the import host.
   return !/^print$/i.test(media?.trim()??'')&&(!type||/^text\/css$/i.test(type.trim()));
  }
  html=rewriteDocumentTags(html,{
   linked(tag,attrs){
    const a=webAttributes(attrs);
    if(!a.rel?.toLowerCase().split(/\s+/).includes('stylesheet'))return tag;
    check(Object.hasOwn(a,'href'),'Malformed stylesheet reference');
    if(stylesheetBase===null){warn('Skipped linked stylesheet with a nonlocal document base.');return '';}
    const name=webSource(a.href,stylesheetBase),source=read(name,JSON_LIMIT).toString('utf8');
    rememberStylesheet(name,source);
    if(/<\/style(?=[\s/>])/i.test(source)){
     warn('Skipped stylesheet '+name+' containing a raw HTML style end tag.');
     return '';
    }
    return inlineStylesheet(screenStylesheet(a)?renderStylesheet(source,name,true,a):source,a);
   },
   inline(open,attrs,source,close){
    const a=webAttributes(attrs);
    if(source.includes('@')&&screenStylesheet(a))
     return open+renderStylesheet(source,inlineStylesheetPath,false,a)+close;
   },
  });
  const canvasScript=scripts.some(s=>/getContext\s*\(\s*["']2d["']/.test(s.source));
  if(webgl)warn('Experimental WebGL source imported. Playback depends on the supported GPU API and shader subset.');
  else if(/<canvas\b/i.test(html)&&(canvasScript||moduleRoots.length))
   warn((canvasScript?'Canvas 2D source':'Canvas with local Web modules')+' imported; runtime must implement its DOM, fonts, compositing and Wallpaper Engine APIs; visual compatibility is not verified.');
  else if(!webVideo&&!/<style\b/i.test(html))
   warn('Unsupported CSS/DOM layout: a Canvas 2D surface or supported authored CSS is required.');
  if(/<style\b/i.test(html))warn('CSS source imported; the runtime supports a subset of layout, animation and paint.');
  if(webVideo)warn('Web video imported as JPEG frame sequences without audio.');
  let fontPlan;
  if(options.webFontAtlases!==undefined){fontPlan=planFontResources(options.webFontAtlases,{assets:manifest.assets,payload});manifest.assets.push(...fontPlan.assets);payload.push(...fontPlan.payload);webFontReport=fontPlan.report;for(const warning of fontPlan.warnings)warn(warning);}
  const projectFiles=discoverWebProjectFiles(folder,{safeName,warn});
  const optionalWarnings=[],inlineWarn=message=>optionalWarnings.push(message);
  const inlineImages=discoverInlineSvg([html,...scripts.map(row=>row.source)],inlineWarn);
  const images=collectWebImages(folder,{read,safeName,warn,payload,assets:manifest.assets},
   {scratchRoot:options.scratchRoot,projectFiles,inlineImages,inlineWarn});
  // The image collector appends inline images after project files. Keep
  // them optional while required modules claim their manifest budget.
  const inlineCount=images.filter(image=>image.dataUrl!==undefined).length;
  const optionalImages=inlineCount?images.splice(-inlineCount):[];
  const optionalAssets=inlineCount?manifest.assets.splice(-inlineCount):[];
  const optionalPixels=inlineCount?payload.splice(-inlineCount):[];
  manifest.version=fontPlan?.unicode?96:fontPlan?13:9;manifest.web={entry,html,scripts,css,images,properties:project.general?.properties||{}};
  if(stylesheetUrls)manifest.version=WEB_STYLESHEET_URL_VERSION;
  if(fontPlan){manifest.web.fonts=fontPlan.web.fonts;manifest.web.fontFamilies=fontPlan.web.fontFamilies;}
  if(webGpuResolution!==undefined){
   manifest.version=Math.max(manifest.version,webGpuResolution==='1920x1080'?FULL_HD_WEB_VERSION:16);
   manifest.web.gpuResolution=webGpuResolution;
  }
  // Schema 42 uses this value for the WebGL backend. Scripts select their context at runtime.
  if(webgl){manifest.version=Math.max(manifest.version,42);manifest.web.context='webgl2';}
  if(webVideo)manifest.version=Math.max(manifest.version,44);
  let rasterBytes=payload.reduce((sum,bytes)=>sum+bytes.length,0);
  let manifestLimit=Math.min(JSON_LIMIT,LIMIT-12-rasterBytes);
  const webFileIO={
   read(file,max,stat){
    if(!source.files.some(member=>member.name===file.name))check(consumed+stat.size<=LIMIT,'Source resource budget exceeded');
    const data=readBounded(file.file,max,stat);recordSource(file.name,data,max);return data;
   },
   warn:message=>optionalWarnings.push(message)
  };
  if(moduleRoots.length){
   const modulesVersion=Math.max(manifest.version,41);
   const moduleEnvelope={...manifest,version:modulesVersion,web:{...manifest.web,modules:null}};
   const moduleBudget=manifestLimit-Buffer.byteLength(JSON.stringify(moduleEnvelope))+'null'.length;
   manifest.web.modules=collectWebModules(folder,projectFiles,entry,moduleRoots,webFileIO,moduleBudget);
   for(const {source} of manifest.web.modules.sources)checkWebScriptApis(source,webgl);
   manifest.version=modulesVersion;
  }
  for(const [i,image] of optionalImages.entries()){
   const asset={...optionalAssets[i],offset:rasterBytes}, pixels=optionalPixels[i];
   const nextBytes=rasterBytes+pixels.length;
   const version=Math.max(manifest.version,45);
   const candidate={...manifest,version,assets:[...manifest.assets,asset],
    web:{...manifest.web,images:[...images,image]}};
   if(Buffer.byteLength(JSON.stringify(candidate))>Math.min(JSON_LIMIT,LIMIT-12-nextBytes)){
    inlineWarn('Skipped inline SVG image at the bundle or manifest size limit.');
    continue;
   }
   manifest.version=version;
   manifest.assets.push(asset);
   images.push(image);
   payload.push(pixels);
   rasterBytes=nextBytes;
   manifestLimit=Math.min(JSON_LIMIT,LIMIT-12-rasterBytes);
  }
  const rasterPayloadCount=payload.length;
  if(webVideo){
   const serialized=media=>Buffer.byteLength(JSON.stringify({...manifest,web:{...manifest.web,media}}));
   const result=collectWebVideos(folder,projectFiles,{
    read(file,max,stat){const data=readBounded(file.file,max,stat);recordSource(file.name,data,max,true);return data;}
   },{
    scratchRoot:options.scratchRoot,start:rasterBytes,available:LIMIT-12-rasterBytes-serialized([]),
    fits(media,length){const bytes=serialized(media);return bytes<=JSON_LIMIT&&12+rasterBytes+length+bytes<=LIMIT;}
   });
   manifest.web.media=result.media;
   payload.push(...result.payload);
   const encodedBytes=result.payload.reduce((sum,bytes)=>sum+bytes.length,0);
   manifestLimit=Math.min(JSON_LIMIT,LIMIT-12-rasterBytes-encodedBytes);
   webMediaReport={jpegQuality:result.quality,encodedBytes,clips:result.media.map(({name,width,height,videoWidth,videoHeight,fps,frames})=>
    ({name,width,height,videoWidth,videoHeight,fps,frames:frames.length}))};
  }
  if(fontFaces.length){
   const extraCodes=new Set();
   for(const source of [html,...scripts.map(script=>script.source),
    ...(manifest.web.modules?.sources??[]).map(script=>script.source)]){
    for(const glyph of source){
     const point=glyph.codePointAt(0);
     if(point>0x9f&&point!==0x2028&&point!==0x2029&&!(point>=0xd800&&point<=0xdfff))extraCodes.add(point);
     if(extraCodes.size===417)break;
    }
    if(extraCodes.size===417)break;
   }
   const oldFonts=manifest.web.fonts??[],oldFamilies=manifest.web.fontFamilies??{};
   const currentBytes=payload.reduce((sum,bytes)=>sum+bytes.length,0);
   const webFields=plan=>({
    fonts:[...oldFonts,...plan.web.fonts],
    fontFamilies:{...oldFamilies,...Object.fromEntries(Object.entries(plan.web.fontFamilies)
     .map(([family,index])=>[family,oldFonts.length+index]))},
    ...(manifest.web.media?{media:manifest.web.media.map(clip=>({
     ...clip,offset:clip.offset+plan.report.newPayloadBytes
    }))}:{})
   });
   const fontVersion=plan=>Math.max(manifest.version,plan.unicode?96:13);
   const bundled=planBundledWebFonts(fontFaces,{
    assets:manifest.assets,payload:payload.slice(0,rasterPayloadCount),
    explicitFamilies:oldFamilies,extraCodes:[...extraCodes].sort((a,b)=>a-b),
    scratchRoot:options.scratchRoot||path.join(process.cwd(),'work'),warn:inlineWarn,
    read(name,max){
     const data=readBounded(resolveLocal(folder,name),max);
     recordSource(name,data,max);
     return data;
    },
    fits(plan){
     const candidate={...manifest,version:fontVersion(plan),assets:[...manifest.assets,...plan.assets],
      web:{...manifest.web,...webFields(plan)}};
     return Buffer.byteLength(JSON.stringify(candidate))<=Math.min(JSON_LIMIT,LIMIT-12-currentBytes-plan.report.newPayloadBytes);
    }
   });
   if(bundled){
    Object.assign(manifest.web,webFields(bundled));
    manifest.version=fontVersion(bundled);
    manifest.assets.push(...bundled.assets);
    payload.splice(rasterPayloadCount,0,...bundled.payload);
    manifestLimit=Math.min(JSON_LIMIT,LIMIT-12-currentBytes-bundled.report.newPayloadBytes);
    webFontReport={...webFontReport,bundled:bundled.report.provided.map(entry=>({
     ...entry,font:oldFonts.length+entry.font
    }))};
   }
  }
  const resourceVersion=Math.max(manifest.version,40);
  const binaryResourceVersion=Math.max(resourceVersion,WEB_BINARY_RESOURCE_VERSION);
  const resourceEnvelope={...manifest,version:resourceVersion,web:{...manifest.web,resources:[]}};
  const serializedBudget=manifestLimit-Buffer.byteLength(JSON.stringify(resourceEnvelope));
  const binaryVersionBytes=String(binaryResourceVersion).length-String(resourceVersion).length;
  const resources=collectWebResources(folder,projectFiles,entry,webFileIO,serializedBudget,binaryVersionBytes);
  if(resources.length){
   if(resources.some(resource=>resource.type==='application/octet-stream'))
    manifest.version=Math.max(resourceVersion,WEB_TEXTURE_RESOURCE_VERSION);
   else manifest.version=resources.some(resource=>Object.hasOwn(resource,'base64'))?binaryResourceVersion:resourceVersion;
   manifest.web.resources=resources;
  }
  if(optionalWarnings.length){
   reportWarnings=[...warnings,...optionalWarnings];
   let length=Buffer.byteLength(JSON.stringify(manifest));
   for(const message of optionalWarnings){
    const extra=Buffer.byteLength(JSON.stringify(message))+(warnings.length?1:0);
    if(length+extra<=manifestLimit){warn(message);length+=extra;}
   }
  }
 }else{
  if(autoCompact)warn('Automatic texture sizing used compact textures after the preferred scene import reached its raster budget.');
  const scene=json(project.file),projection=scene.general?.orthogonalprojection;check(projection&&!projection.auto,'Explicit orthographic projection required');const authoredW=number(projection.width,0),authoredH=number(projection.height,0);check(authoredW>0&&authoredH>0,'Invalid scene size');
  manifest.scene={width:authoredW,height:authoredH,clearcolor:[...vector(scene.general.clearcolor,[0,0,0]).slice(0,3),1],layers:[]};
  const scratchRoot=options.scratchRoot||path.join(process.cwd(),'work');fs.mkdirSync(scratchRoot,{recursive:true});const scratch=fs.mkdtempSync(path.join(scratchRoot,'we-import-'));
  const partial=!!options.partial;
  const bakeFont=createSceneFontBaker({read,scratch});
  function loadSelectedTexture(name,caps){
   try{
    const file=resolveSceneTexture(options.sceneSettingsDirectory??folder,selectedTextures.get(name));
    const ext=path.extname(file).toLowerCase();
    const bytes=readBounded(file,LIMIT,fs.statSync(file));
    const key=crypto.createHash('sha256').update(name).digest('hex');
    const assetName='scene-texture/'+key;
    const decoded=decodeStaticImage(bytes,ext,scratch,caps);
    recordSource(assetName+ext,bytes,LIMIT);
    return {...decoded,assetName};
   }catch(error){
    const reason=(error.code==='ENOENT'||error.code==='EACCES'||error.code==='EPERM')?'image file is unavailable':error.message;
    throw Object.assign(Error(`Scene texture ${JSON.stringify(name)}: ${reason}`,{cause:error}),{code:'LIVE_SHELL_SCENE_TEXTURE_INPUT'});
   }
  }
  const sceneScriptSourceCache=new Map();
  const sceneVideos=new WeakMap();
  const stageVideo=videoFailure===undefined?stageSceneVideo:()=>{throw Error(videoFailure);};
  const onRasterBudget=budget?()=>{budget.rasterLimitHit=true;}:undefined;
  const fontAtlasImporter=createFontAtlasImporter(manifest,{fontAtlases:options.fontAtlases,bakeFont,payload,warn,partial,onRasterBudget});
  try {
   buildScene(scene,manifest,{json,read,parseTexture,convertTextureFrames,scratch,warn,payload,number,vector,value,safeName,properties:project.general?.properties,partial,textureResolution,fontAtlasImporter,sceneScriptSourceCache,flatSolids:options.flatSolids,particleSprites:options.particleSprites,sourceShaders:options.sourceShaders,shaderEvidence:source.shaders=[],
    onRasterBudget,selectedTextures,loadSelectedTexture,sceneVideos,stageSceneVideo:stageVideo});
   collectSceneScripts(scene,manifest,project,{warn,value,number,vector,read,safeName,partial,sceneScriptSourceCache,manifestByteLimit:JSON_LIMIT,
    rawManifestByteLimit:()=>LIMIT-12-payload.reduce((sum,bytes)=>sum+bytes.length,0),
    collectFontAssets:()=>fontAtlasImporter.collectFontAssets(sceneFontNames(pkg,folder,options.assets,warn))});
   if(manifest.scene.layers.some(layer=>layer.effects.length>16))manifest.version=Math.max(manifest.version,100);
   if(usesSceneArtwork(manifest))check(manifest.assets.length<=1022,'Too many assets for a scene with media artwork');
   const clips=manifest.assets.flatMap((entry,asset)=>sceneVideos.has(entry)?[{asset,...sceneVideos.get(entry)}]:[]);
   if(clips.length)appendSceneVideos(manifest,payload,clips);
  }
  finally{fs.rmSync(scratch,{recursive:true,force:true});}
  if(!manifest.scene.layers.length&&budget?.rasterLimitHit)
   throw new SceneRasterBudgetError('No supported drawable layers remain');
  check(manifest.scene.layers.length>0,'No supported drawable layers remain');manifest.version=Math.max(5,manifest.version);
 }
 if(!source.shaders?.length)delete source.shaders;
 let text=Buffer.from(JSON.stringify(manifest));
 let payloadBytes=payload.reduce((sum,bytes)=>sum+bytes.length,0);
 if(manifest.type==='scene'&&!manifest.scene.videos&&payloadBytes<=LIMIT&&12+text.length+payloadBytes>LIMIT){
  // Scene construction emits a contiguous RGBA raster per asset in manifest order.
  // Encode only after all layer transactions and indices are settled.
  payloadBytes=packSceneRasters(manifest,payload);
  text=Buffer.from(JSON.stringify(manifest));
 }
 check(text.length<=JSON_LIMIT,'Manifest exceeds 4MiB');
 if(12+text.length+payloadBytes>LIMIT){
  if(manifest.type==='scene')throw new SceneRasterBudgetError('Bundle exceeds 32MiB');
  throw Error('Bundle exceeds 32MiB');
 }
 const header=Buffer.alloc(12);header.write('LSWALL01');header.writeUInt32LE(text.length,8);
 const bundle=Buffer.concat([header,text,...payload]);
 return {bundle,manifest,report:{sourceFolder:folder,...source,title:manifest.title,workshopId:manifest.workshopId,type:manifest.type,warnings:reportWarnings??warnings,assets:manifest.assets,bundleBytes:bundle.length,...(webFontReport===undefined?{}:{webFonts:webFontReport}),...(webMediaReport===undefined?{}:{webMedia:webMediaReport})}};
 }finally{if(pkg)pkg.close();}
}
function cli(){
 const args=process.argv.slice(2),folder=args.shift();
 check(folder,'Usage: node import_we.cjs <project-folder> --out <bundle.lsw> [--assets <folder>] [--partial] [--flat-solids] [--particle-sprites] [--source-shaders] [--texture-resolution auto|cpu|compact|original] [--font-atlases <mapping.json>] [--web-font-atlases <mapping.json>] [--webgl] [--web-video] [--web-gpu-resolution 640x360|1920x1080] [--scene-settings <settings.json>] [--web-settings <settings.json>]\nUse "*" in the scene font mapping to supply a fallback atlas for unmapped font references.');
 let out,assets,fontAtlases,webFontAtlases,webGpuResolution,sceneSettings,sceneSettingsDirectory,webSettings,partial=false,flatSolids=false,particleSprites=false,sourceShaders=false,webgl=false,webVideo=false,textureResolution;
 while(args.length){
  const key=args.shift();
  if(key==='--partial'){partial=true;continue;}
  if(key==='--flat-solids'){flatSolids=true;continue;}
  if(key==='--particle-sprites'){particleSprites=true;continue;}
  if(key==='--source-shaders'){sourceShaders=true;continue;}
  if(key==='--webgl'){webgl=true;continue;}
  if(key==='--web-video'){webVideo=true;continue;}
  const v=args.shift();
  check(v&&['--out','--assets','--texture-resolution','--font-atlases','--web-font-atlases','--web-gpu-resolution','--scene-settings','--web-settings'].includes(key),'Invalid CLI arguments');
  if(key==='--out')out=v;
  else if(key==='--assets')assets=v;
  else if(key==='--font-atlases')fontAtlases=readMapping(v);
  else if(key==='--web-font-atlases')webFontAtlases=readWebMapping(v);
  else if(key==='--web-gpu-resolution')webGpuResolution=v;
  else if(key==='--scene-settings'){
   sceneSettings=JSON.parse(readBounded(v,JSON_LIMIT).toString('utf8'));
   sceneSettingsDirectory=path.dirname(path.resolve(v));
  }
  else if(key==='--web-settings')webSettings=JSON.parse(readBounded(v,JSON_LIMIT).toString('utf8'));
  else textureResolution=v;
 }
 check(out,'--out is required');out=path.resolve(out);check(path.extname(out).toLowerCase()==='.lsw','Output must use .lsw extension');
 const root=fs.realpathSync(folder),relative=path.relative(root,out);check(relative.startsWith('..')||path.isAbsolute(relative),'Output cannot overwrite project installation');
 const result=importProject(root,{assets,partial,flatSolids,particleSprites,sourceShaders,webgl,webVideo,textureResolution,fontAtlases,webFontAtlases,webGpuResolution,sceneSettings,sceneSettingsDirectory,webSettings});fs.mkdirSync(path.dirname(out),{recursive:true});
 for(const file of [out,out+'.report.json'])check(!fs.existsSync(file)||!fs.lstatSync(file).isSymbolicLink(),'Unsafe output symlink');
 fs.writeFileSync(out,result.bundle);fs.writeFileSync(out+'.report.json',JSON.stringify(result.report,null,2));
 console.log(JSON.stringify({out,version:result.manifest.version,bytes:result.bundle.length,assets:result.manifest.assets.length,nodes:result.manifest.scene?.nodes?.length,animatedLayers:result.manifest.scene?.layers.filter(l=>l.frames?.length).length,scriptBindings:result.manifest.scene?.scripting?.bindings?.length,scriptSources:result.manifest.scene?.scripting?.modules?.length,propertyAnimations:result.manifest.scene?.scripting?.animations?.length,warnings:result.manifest.warnings}));
}
module.exports={safeName,resolveLocal,parsePackage,lz4,parseTexture,importProject};if(require.main===module)try{cli();}catch(e){console.error(e.message);process.exitCode=1;}
