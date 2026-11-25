// Offline project image discovery and bounded RGBA conversion. Never runs project code.
'use strict';
const fs=require('node:fs'),path=require('node:path');
const {spawnSync}=require('node:child_process');
const {gifDefault,pngDefault}=require('./we_canvas_defaults.cjs');
const {webpDefault}=require('./we_webp_default.cjs');
const {prepareSvg}=require('./we_web_svg.cjs');
const {fitRaster}=require('./we_texture_frames.cjs');
const SOURCE_LIMIT=32*1024*1024,PIXEL_LIMIT=64*1024*1024,DECODED_LIMIT=24*1024*1024,BUNDLE_LIMIT=32*1024*1024;
const FORMATS={'.png':'png','.apng':'png','.gif':'gif','.jpg':'mjpeg','.jpeg':'mjpeg','.bmp':'bmp','.tga':'targa','.webp':'webp','.svg':'svg'};
function check(ok,message){if(!ok)throw Error(message);}
function inside(root,file){const rel=path.relative(root,file);return rel!==''&&rel!=='..'&&!rel.startsWith('..'+path.sep)&&!path.isAbsolute(rel);}
function dimensions(width,height){check(Number.isInteger(width)&&Number.isInteger(height)&&width>0&&height>0&&width<=16384&&height<=16384&&width*height<=PIXEL_LIMIT,'Source image dimensions exceed limit');return {width,height};}
function exifOrientation(bytes){
 let data=bytes;if(data.length>=6&&data.subarray(0,6).equals(Buffer.from('Exif\0\0')))data=data.subarray(6);
 if(data.length<8)return 1;const order=data.toString('ascii',0,2);if(order!=='II'&&order!=='MM')return 1;
 const u16=offset=>order==='II'?data.readUInt16LE(offset):data.readUInt16BE(offset);
 const u32=offset=>order==='II'?data.readUInt32LE(offset):data.readUInt32BE(offset);
 if(u16(2)!==42)return 1;const directory=u32(4);if(directory<8||directory>data.length-2)return 1;
 const count=u16(directory);if(count>4096||count>Math.floor((data.length-directory-2)/12))return 1;
 for(let i=0;i<count;i++){const at=directory+2+i*12;if(u16(at)===0x112&&u16(at+2)===3&&u32(at+4)===1){const value=u16(at+8);return value>=1&&value<=8?value:1;}}
 return 1;
}
function oriented(size,orientation){return orientation===1?size:{...dimensions(orientation>=5?size.height:size.width,orientation>=5?size.width:size.height),orientation};}
// Header inspection is independent of ffmpeg. In particular, animation must never
// silently turn into an arbitrary first frame when -frames:v 1 is used below.
function parseRasterHeader(data,format){
 check(Buffer.isBuffer(data)&&data.length<=SOURCE_LIMIT,'Source image exceeds 32MiB');
 if(format==='png'){
  check(data.length>=33&&data.subarray(0,8).equals(Buffer.from([137,80,78,71,13,10,26,10])),'Invalid PNG signature/header');
  check(data.readUInt32BE(8)===13&&data.toString('ascii',12,16)==='IHDR','Invalid PNG IHDR');
  const result=dimensions(data.readUInt32BE(16),data.readUInt32BE(20));let pos=8,ended=false,orientation=1;
  while(pos<data.length){check(pos+12<=data.length,'Truncated PNG chunk');const n=data.readUInt32BE(pos),kind=data.toString('ascii',pos+4,pos+8);check(n<=data.length-pos-12,'Truncated PNG chunk');
   check(kind!=='IHDR'||pos===8,'Duplicate PNG IHDR');check(!['acTL','fcTL','fdAT'].includes(kind),'Animated PNG/APNG is unsupported');if(kind==='eXIf')orientation=exifOrientation(data.subarray(pos+8,pos+8+n));pos+=n+12;
   if(kind==='IEND'){check(n===0&&pos===data.length,'Invalid PNG end');ended=true;break;}
  }
  check(ended,'Missing PNG end');return oriented(result,orientation);
 }
 if(format==='mjpeg'){
  check(data.length>=4&&data[0]===255&&data[1]===216,'Invalid JPEG signature');let pos=2,result,orientation=1;
  while(pos<data.length){check(data[pos++]===255,'Invalid JPEG marker');while(pos<data.length&&data[pos]===255)pos++;check(pos<data.length,'Truncated JPEG marker');const marker=data[pos++];
   check(marker!==0&&marker!==0xd8,'Invalid JPEG marker');if(marker===0xd9){check(result,'Missing JPEG size header');return oriented(result,orientation);}if(marker===0x01||(marker>=0xd0&&marker<=0xd7))continue;
   check(pos+2<=data.length,'Truncated JPEG segment');const n=data.readUInt16BE(pos);check(n>=2&&n<=data.length-pos,'Truncated JPEG segment');
   if(marker===0xda){check(result,'Missing JPEG size header');return oriented(result,orientation);}
   if(marker===0xe1&&n>=8&&data.toString('ascii',pos+2,pos+8)==='Exif\0\0')orientation=exifOrientation(data.subarray(pos+2,pos+n));
   if([0xc0,0xc1,0xc2,0xc3,0xc5,0xc6,0xc7,0xc9,0xca,0xcb,0xcd,0xce,0xcf].includes(marker)){check(!result,'Duplicate JPEG size header');check(n>=8&&n===8+data[pos+7]*3,'Truncated JPEG size header');result=dimensions(data.readUInt16BE(pos+5),data.readUInt16BE(pos+3));}pos+=n;
  }throw Error('Missing JPEG size header');
 }
 if(format==='bmp'){
  check(data.length>=26&&data.toString('ascii',0,2)==='BM','Invalid BMP signature/header');const dib=data.readUInt32LE(14);
  if(dib===12)return dimensions(data.readUInt16LE(18),data.readUInt16LE(20));
  check(dib>=40&&dib<=data.length-14&&data.length>=54,'Unsupported/truncated BMP header');return dimensions(data.readInt32LE(18),Math.abs(data.readInt32LE(22)));
 }
 if(format==='targa'){
  check(data.length>=18&&[1,2,3,9,10,11].includes(data[2])&&data[1]<=1&&[8,15,16,24,32].includes(data[16]),'Invalid/unsupported TGA header');
  check(18+data[0]<=data.length,'Truncated TGA image ID');return dimensions(data.readUInt16LE(12),data.readUInt16LE(14));
 }
 if(format==='webp'){
  check(data.length>=20&&data.toString('ascii',0,4)==='RIFF'&&data.toString('ascii',8,12)==='WEBP'&&data.readUInt32LE(4)===data.length-8,'Invalid WebP RIFF header');
  let pos=12,result,frameSize,hasImage=false,orientation=1;
  while(pos<data.length){check(pos+8<=data.length,'Truncated WebP chunk');const kind=data.toString('ascii',pos,pos+4),n=data.readUInt32LE(pos+4),start=pos+8;check(n<=data.length-start,'Truncated WebP chunk');
   check(!['ANIM','ANMF'].includes(kind),'Animated WebP is unsupported');
   if(kind==='EXIF')orientation=exifOrientation(data.subarray(start,start+n));
   if(kind==='VP8X'){check(pos===12&&!result&&n===10,'Invalid WebP extended header');check(!(data[start]&2),'Animated WebP is unsupported');result=dimensions(data.readUIntLE(start+4,3)+1,data.readUIntLE(start+7,3)+1);}
   if(kind==='VP8 '){check(!hasImage&&n>=10&&(data[start]&1)===0&&data.subarray(start+3,start+6).equals(Buffer.from([157,1,42])),'Invalid WebP VP8 header');frameSize=dimensions(data.readUInt16LE(start+6)&0x3fff,data.readUInt16LE(start+8)&0x3fff);hasImage=true;}
   if(kind==='VP8L'){check(!hasImage&&n>=5&&data[start]===0x2f,'Invalid WebP lossless header');const bits=data.readUInt32LE(start+1);check((bits>>>29)===0,'Unsupported WebP lossless version');frameSize=dimensions((bits&0x3fff)+1,((bits>>>14)&0x3fff)+1);hasImage=true;}
   pos=start+n+(n&1);check(pos<=data.length,'Missing WebP chunk padding');
  }
  check(hasImage,'Missing WebP image header');check(!result||(result.width===frameSize.width&&result.height===frameSize.height),'WebP canvas/image dimensions differ');return oriented(result||frameSize,orientation);
 }
 throw Error('Unsupported raster format');
}
function toWsl(file){const p=path.resolve(file);check(/^[a-z]:/i.test(p),'WSL image conversion requires a Windows drive path');return '/mnt/'+p[0].toLowerCase()+p.slice(2).replace(/\\/g,'/');}
function prepareImage(data,format){
 if(format==='svg'){
  const svg=prepareSvg(data);return {...dimensions(svg.width,svg.height),data:svg.data};
 }
 if(format==='gif'){
  const frame=gifDefault(data);return {...dimensions(frame.width,frame.height),data:frame.data,frame,kind:frame.kind};
 }
 if(format==='png'){
  const selected=pngDefault(data);return {...parseRasterHeader(selected.data,format),data:selected.data,...(selected.animated?{kind:'apng-default-image'}:{})};
 }
 if(format==='webp'){
  const frame=webpDefault(data);
  if(frame){const orientation=exifOrientation(frame.exif||Buffer.alloc(0));return {...oriented(dimensions(frame.width,frame.height),orientation),data:frame.data,frame,kind:frame.kind};}
 }
 return {...parseRasterHeader(data,format),data};
}
function decodeRaster(request){
 const {data,format,width,height,sourceWidth,sourceHeight,scratch,orientation=1}=request,input=path.join(scratch,'image.input'),output=path.join(scratch,'image.rgba');
 try{
  fs.writeFileSync(input,data,{flag:'wx'});
  const transform={2:'hflip',3:'hflip,vflip',4:'vflip',5:'transpose=cclock_flip',6:'transpose=clock',7:'transpose=clock_flip',8:'transpose=cclock'}[orientation];
  const resize=format==='svg'||(width===sourceWidth&&height===sourceHeight)?'format=rgba':
   `format=gbrap16le,premultiply=inplace=1:planes=7,scale=${width}:${height}:flags=bilinear,unpremultiply=inplace=1:planes=7,format=rgba`;
  const filter=(transform?transform+',':'')+resize;
  let inputFormat=['-f','image2pipe','-c:v',format];
  if(format==='rgba')inputFormat=['-f','rawvideo','-pixel_format','rgba','-video_size',`${request.rawWidth}x${request.rawHeight}`];
  if(format==='svg')inputFormat=['-f','image2pipe','-frame_size',String(data.length),'-c:v','librsvg','-width',String(width),'-height',String(height),'-keep_ar','0'];
  const args=['-v','error','-nostdin','-y','-max_alloc',String(PIXEL_LIMIT*4),'-threads','1','-filter_threads','1','-protocol_whitelist','file,pipe',...inputFormat,'-noautorotate','-i',toWsl(input),'-vf',filter,'-frames:v','1','-f','rawvideo','-pix_fmt','rgba',toWsl(output)];
  const result=spawnSync('wsl.exe',['--exec','ffmpeg',...args],{encoding:'utf8',timeout:60000,maxBuffer:1024*1024,windowsHide:true});
  check(result.status===0,'ffmpeg image decode failed: '+String(result.stderr||result.error?.message||'unknown').slice(0,300));
  const stat=fs.lstatSync(output);check(stat.isFile()&&!stat.isSymbolicLink()&&stat.size===width*height*4,'Decoded image byte count mismatch');const rgba=fs.readFileSync(output);
  // librsvg uses Cairo's premultiplied pixels. Web image assets use straight RGBA.
  if(format==='svg')for(let i=0;i<rgba.length;i+=4){
   const alpha=rgba[i+3];if(alpha===255)continue;
   for(let channel=0;channel<3;channel++)rgba[i+channel]=alpha?Math.min(255,Math.round(rgba[i+channel]*255/alpha)):0;
  }
  return rgba;
 }finally{for(const file of [input,output])if(fs.existsSync(file))fs.unlinkSync(file);}
}
function decodeImage(request){
 if(!request.frame)return decodeRaster(request);
 const frame=request.frame;
 const pixels=decodeRaster({...request,frame:undefined,data:frame.data,width:frame.frameWidth,height:frame.frameHeight,sourceWidth:frame.frameWidth,sourceHeight:frame.frameHeight,orientation:1});
 // Decoders may retain palette RGB underneath zero alpha. Normalize those
 // invisible channels before composition, orientation and premultiplied resize.
 for(let at=0;at<pixels.length;at+=4)if(pixels[at+3]===0)pixels[at]=pixels[at+1]=pixels[at+2]=0;
 // Browser-style first-frame backing starts transparent. Blending and source
 // replacement are identical over this initially empty canvas.
 const canvas=Buffer.alloc(frame.width*frame.height*4);
 for(let y=0;y<frame.frameHeight;y++){
  const begin=y*frame.frameWidth*4,at=((y+frame.y)*frame.width+frame.x)*4;
  pixels.copy(canvas,at,begin,begin+frame.frameWidth*4);
 }
 if((request.orientation||1)===1&&request.width===frame.width&&request.height===frame.height)return canvas;
 return decodeRaster({...request,frame:undefined,data:canvas,format:'rgba',rawWidth:frame.width,rawHeight:frame.height});
}
function decodeStaticImage(data,extension,scratch,{maxWidth,maxHeight}){
 const ext=extension.toLowerCase();
 check(['.png','.jpg','.jpeg','.bmp','.tga','.webp'].includes(ext),'Unsupported static image format');
 check(Number.isSafeInteger(maxWidth)&&maxWidth>0&&Number.isSafeInteger(maxHeight)&&maxHeight>0,
  'Invalid static image bounds');
 const format=FORMATS[ext],source=parseRasterHeader(data,format);
 const [width,height]=fitRaster(source.width,source.height,maxWidth,maxHeight);
 const directory=fs.mkdtempSync(path.join(scratch,'we-static-image-'));
 try{
  const pixels=decodeRaster({data,format,width,height,sourceWidth:source.width,sourceHeight:source.height,
   orientation:source.orientation,scratch:directory});
  return {width:source.width,height:source.height,image:{width,height,data:pixels}};
 }finally{fs.rmdirSync(directory);}
}
function hasSvgDecoder(){
 const result=spawnSync('wsl.exe',['--exec','ffmpeg','-hide_banner','-decoders'],{encoding:'utf8',timeout:10000,maxBuffer:1024*1024,windowsHide:true});
 return result.status===0&&/^\s*V[^\s]*\s+librsvg\s/m.test(result.stdout);
}
function discoverWebProjectFiles(folder,io){
 folder=path.resolve(folder);check(!fs.lstatSync(folder).isSymbolicLink(),'Project root cannot be a symbolic link/junction');folder=fs.realpathSync(folder);check(fs.statSync(folder).isDirectory(),'Project root is not a directory');
 const files=[],seen=new Set();let entries=0;
 function visit(directory,depth){
  check(depth<=32,'Web image directory depth exceeds 32');const dir=fs.opendirSync(directory);
  try{let item;while((item=dir.readSync())){
   check(++entries<=10000,'Web image discovery exceeds 10000 entries');const file=path.join(directory,item.name),relative=path.relative(folder,file).split(path.sep).join('/');let name;
   try{name=io.safeName(relative);check(name===relative&&name.isWellFormed(),'Path is not portable');}
   catch(error){io.warn('Skipped unsafe web project path '+relative+': '+error.message);continue;}
   const key=name.toLowerCase();check(!seen.has(key),'Case-colliding project paths: '+name);seen.add(key);
   const stat=fs.lstatSync(file);if(stat.isSymbolicLink()){io.warn('Skipped symbolic link/junction: '+name);continue;}
   const real=fs.realpathSync(file);check(inside(folder,real),'Project image path escapes project root: '+name);
   if(stat.isDirectory())visit(real,depth+1);
   else if(stat.isFile())files.push({name,file});
  }}finally{dir.closeSync();}
 }
 visit(folder,0);return files.sort((a,b)=>a.name<b.name?-1:a.name>b.name?1:0);
}
function verifyWebProjectFile(folder,file){
 const stat=fs.lstatSync(file.file),real=fs.realpathSync(file.file);
 check(stat.isFile()&&!stat.isSymbolicLink()&&inside(folder,real)&&real===file.file,
  'Web project file changed or escapes project root: '+file.name);
 return stat;
}
/**
 * decode hook (synchronous): ({data,format,name,width,height,sourceWidth,
 * sourceHeight,orientation,frame?,scratch}) => Buffer containing exactly width*height*4 RGBA8 bytes.
 * width/height are decode targets; resource metadata retains original dimensions.
 */
function collectWebImages(folder,io,options={}){
 check(io&&Array.isArray(io.payload)&&Array.isArray(io.assets)&&typeof io.read==='function'&&typeof io.safeName==='function'&&typeof io.warn==='function','Invalid web image IO');
 const initialPayload=io.payload.length,initialAssets=io.assets.length;let scratch,scratchRoot;
 try{
  folder=path.resolve(folder);check(!fs.lstatSync(folder).isSymbolicLink(),'Project root cannot be a symbolic link/junction');folder=fs.realpathSync(folder);check(fs.statSync(folder).isDirectory(),'Project root is not a directory');
  let offset=0;for(const part of io.payload){check(Buffer.isBuffer(part),'Invalid prior payload');offset+=part.length;}check(offset<=BUNDLE_LIMIT,'Bundle payload exceeds 32MiB');
  let decoded=0;const names=new Set();for(const asset of io.assets){check(Number.isSafeInteger(asset.length)&&asset.length>=0,'Invalid prior image asset');decoded+=asset.length;names.add(String(asset.name).toLowerCase());}
  check(decoded<=DECODED_LIMIT,'Native image total exceeds 24MiB');check(io.assets.length<=1024,'Native image asset count exceeds 1024');
  const images=[];let svgDecoder;
  const files=[];
  const appendImage=(file,size)=>{
   const asset=io.safeName('webimage/'+file.name);check(Buffer.byteLength(asset,'utf8')<=1024,'Web image asset name exceeds native limit');check(!names.has(asset.toLowerCase()),'Duplicate image asset: '+asset);names.add(asset.toLowerCase());
   const scale=Math.min(1,2048/size.width,2048/size.height);images.push({...file,...size,asset,targetWidth:Math.max(1,Math.floor(size.width*scale)),targetHeight:Math.max(1,Math.floor(size.height*scale))});
  };
  for(const file of options.projectFiles??discoverWebProjectFiles(folder,io)){
   const ext=path.extname(file.name).toLowerCase();
   if(FORMATS[ext]){check(files.length<1024,'Web image count exceeds 1024');files.push({...file,format:FORMATS[ext]});}
   else if(['.svgz','.avif','.ico'].includes(ext))io.warn('Unsupported web image format; not imported: '+file.name);
  }
  for(const file of files){
   // Recheck after traversal, before IO's project-relative bounded/hash read.
   verifyWebProjectFile(folder,file);
   const data=io.read(file.name,SOURCE_LIMIT);check(Buffer.isBuffer(data)&&data.length<=SOURCE_LIMIT,'Source image exceeds 32MiB');let size;
   try{size=prepareImage(data,file.format);}catch(error){io.warn('Skipped web image '+file.name+': '+error.message);continue;}
   if(file.format==='svg'&&!options.decode){
    svgDecoder??=hasSvgDecoder();
    if(!svgDecoder){io.warn('Skipped web image '+file.name+': FFmpeg librsvg decoder unavailable');continue;}
   }
   if(size.kind)io.warn('Canvas '+size.kind+' imported: '+file.name+'; DOM animation/layout is not implemented.');
   appendImage(file,size);
  }
  check(io.assets.length+images.length<=1024,'Native image asset count exceeds 1024');
  const inlineWarn=options.inlineWarn??io.warn;
  for(const {name,dataUrl,...size} of options.inlineImages??[]){
   if(io.assets.length+images.length===1024){inlineWarn('Skipped inline SVG images at the native image asset limit.');break;}
   if(names.has(('webimage/'+name).toLowerCase())){inlineWarn('Skipped inline SVG image with a colliding project path.');continue;}
   if(!options.decode&&!(svgDecoder??=hasSvgDecoder())){inlineWarn('Skipped inline SVG images. FFmpeg librsvg decoder unavailable.');break;}
   try{appendImage({name,dataUrl,format:'svg'}, {...size,...dimensions(size.width,size.height)});}
   catch(error){inlineWarn('Skipped unsupported inline SVG image: '+error.message);}
  }
  if(!images.length)return [];
  const budget=Math.min(DECODED_LIMIT-decoded,BUNDLE_LIMIT-offset);check(budget>=images.length*4,'No room for all web images within native decoded budget');
  const bytes=scale=>images.reduce((sum,image)=>sum+Math.max(1,Math.floor(image.targetWidth*scale))*Math.max(1,Math.floor(image.targetHeight*scale))*4,0);
  let factor=1;if(bytes(1)>budget){let low=0,high=1;for(let i=0;i<52;i++){const mid=(low+high)/2;if(bytes(mid)<=budget)low=mid;else high=mid;}factor=low;io.warn('Web images uniformly downscaled to fit the collective 24MiB decoded/native and 32MiB payload budgets.');}
  const requestedRoot=path.resolve(options.scratchRoot||path.join(__dirname,'..','work'));
  // Do not write scratch data anywhere inside the read-only supplied project.
  check(requestedRoot!==folder&&!inside(folder,requestedRoot),'Image scratch directory must be outside project root');
  let ancestor=requestedRoot;while(!fs.existsSync(ancestor)){const parent=path.dirname(ancestor);check(parent!==ancestor,'Invalid image scratch root');ancestor=parent;}
  const prospective=path.resolve(fs.realpathSync(ancestor),path.relative(ancestor,requestedRoot));check(prospective!==folder&&!inside(folder,prospective),'Image scratch directory must be outside project root');
  fs.mkdirSync(requestedRoot,{recursive:true});scratchRoot=fs.realpathSync(requestedRoot);check(scratchRoot!==folder&&!inside(folder,scratchRoot),'Image scratch directory must be outside project root');
  scratch=fs.mkdtempSync(path.join(scratchRoot,'we-web-images-'));const decode=options.decode||decodeImage,result=[];
  for(const image of images){
   const width=Math.max(1,Math.floor(image.targetWidth*factor)),height=Math.max(1,Math.floor(image.targetHeight*factor));
   const data=decode({data:image.data,format:image.format,name:image.name,width,height,sourceWidth:image.width,sourceHeight:image.height,orientation:image.orientation||1,frame:image.frame,scratch});check(Buffer.isBuffer(data)&&data.length===width*height*4,'Decoded image byte count mismatch: '+image.name);
   check(offset+data.length<=BUNDLE_LIMIT&&decoded+data.length<=DECODED_LIMIT,'Web image payload/native total exceeds budget');
   io.assets.push({name:image.asset,offset,length:data.length,width,height,role:'color'});io.payload.push(data);offset+=data.length;decoded+=data.length;
   result.push({name:image.name,asset:image.asset,width:image.width,height:image.height,...(image.dataUrl===undefined?{}:{dataUrl:image.dataUrl})});
  }
  return result;
 }catch(error){io.payload.length=initialPayload;io.assets.length=initialAssets;throw error;}
 finally{
  try{if(scratch){const resolved=path.resolve(scratch);check(inside(scratchRoot,resolved)&&!fs.lstatSync(resolved).isSymbolicLink()&&fs.realpathSync(resolved)===resolved,'Unsafe image scratch cleanup');
   // Only this verified unique directory is owned. rm removes links inside it,
   // rather than following them into project or other source directories.
   fs.rmSync(resolved,{recursive:true,force:false});
  }}catch(error){io.payload.length=initialPayload;io.assets.length=initialAssets;throw error;}
 }
}
module.exports={collectWebImages,decodeStaticImage,parseRasterHeader,discoverWebProjectFiles,verifyWebProjectFile};
