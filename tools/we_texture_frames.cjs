// Offline TEX atlas conversion. Large decoded surfaces live in scratch files.
'use strict';
const fs=require('node:fs'),path=require('node:path');
const {spawnSync}=require('node:child_process');
const {decodeLz4ToFile}=require('./we_lz4_stream.cjs');
const MAX_DECODED=512*1024*1024, MAX_BUNDLE=32*1024*1024;
function check(ok,message){if(!ok)throw Error(message);}
function writeAll(fd,data){let p=0;while(p<data.length){const n=fs.writeSync(fd,data,p,data.length-p);check(n>0,'Texture scratch write failed');p+=n;}}
function copyFileBytes(source,dest,prefix){
 const input=fs.openSync(source,'r');let output;
 try{output=fs.openSync(dest,'wx');if(prefix)writeAll(output,prefix);const chunk=Buffer.alloc(65536);let n;while((n=fs.readSync(input,chunk,0,chunk.length,null))>0)writeAll(output,chunk.subarray(0,n));}
 finally{fs.closeSync(input);if(output!==undefined)fs.closeSync(output);}
}
function ddsHeader(w,h,format,bytes){
 const b=Buffer.alloc(128);b.write('DDS ');b.writeUInt32LE(124,4);b.writeUInt32LE(0x81007,8);
 b.writeUInt32LE(h,12);b.writeUInt32LE(w,16);b.writeUInt32LE(bytes,20);b.writeUInt32LE(32,76);b.writeUInt32LE(4,80);
 b.write({7:'DXT1',6:'DXT3',4:'DXT5'}[format],84);b.writeUInt32LE(0x1000,108);return b;
}
function toWsl(file){const p=path.resolve(file);check(/^[a-z]:/i.test(p),'WSL conversion requires a Windows drive path');return '/mnt/'+p[0].toLowerCase()+p.slice(2).replace(/\\/g,'/');}
function expandChannels(file,out,channels,alpha){
 const input=fs.openSync(file,'r');let output;
 try{output=fs.openSync(out,'wx');const src=Buffer.alloc(65536),dst=Buffer.alloc(65536/channels*4);let n;
  while((n=fs.readSync(input,src,0,src.length,null))>0){check(n%channels===0,'Incomplete raw pixel');for(let i=0;i<n/channels;i++){
   const r=src[i*channels],g=channels===2?src[i*channels+1]:r;dst[i*4]=r;dst[i*4+1]=g;dst[i*4+2]=channels===2?0:r;dst[i*4+3]=alpha?g:255;
  }writeAll(output,dst.subarray(0,n/channels*4));}
 }finally{fs.closeSync(input);if(output!==undefined)fs.closeSync(output);}
}
function prepare(texture,index,scratch,requireStorageExtent=false){
 const s=texture.surfaces[index],raw=path.join(scratch,'surface-'+index+'.bin');
 check(s&&s.decodedSize>=0&&s.decodedSize<=MAX_DECODED,'Decoded surface exceeds offline budget');
 const files=[raw];let input=raw,extra=[],rgbaInput=false;
 try{
 if(s.compression)decodeLz4ToFile(s.data,s.decodedSize,raw,MAX_DECODED);else fs.writeFileSync(raw,s.data,{flag:'wx'});
 if(texture.fif!==0xffffffff){
  check([2,13].includes(texture.fif),'Only embedded JPEG/PNG supported');
  const fd=fs.openSync(raw,'r'),header=Buffer.alloc(24);try{check(fs.readSync(fd,header,0,24,0)>=4,'Truncated embedded image');}finally{fs.closeSync(fd);}
  if(texture.fif===13){
   check(header.subarray(0,8).equals(Buffer.from([137,80,78,71,13,10,26,10])),'Embedded PNG signature mismatch');
   const width=header.readUInt32BE(16),height=header.readUInt32BE(20);
   check(width>0&&height>0&&width*height*4<=MAX_DECODED,'Embedded PNG dimensions exceed budget');
   check(!requireStorageExtent||width===s.width&&height===s.height,'Sprite sheet PNG dimensions differ from TEX surface');
  }
  else check(header[0]===255&&header[1]===216,'Embedded JPEG signature mismatch');
  extra=['-f','image2pipe','-c:v',texture.fif===13?'png':'mjpeg'];
 }else if([7,6,4].includes(texture.format)){
  const n=Math.ceil(s.width/4)*Math.ceil(s.height/4)*(texture.format===7?8:16);
  check(s.decodedSize===n,'BC texture byte count mismatch');input=path.join(scratch,'surface-'+index+'.dds');
  files.push(input);copyFileBytes(raw,input,ddsHeader(s.width,s.height,texture.format,n));
 }else{
  const channels={0:4,8:2,9:1}[texture.format];check(channels,'Unsupported TEX pixel format '+texture.format);
  check(s.decodedSize===s.width*s.height*channels,'Raw texture byte count mismatch');
  if(channels!==4){input=path.join(scratch,'surface-'+index+'.rgba');files.push(input);expandChannels(raw,input,channels,!!(texture.flags&524288));}
  extra=rgbaArgs(s.width,s.height);rgbaInput=true;
 }
 return {input,extra,files,rgbaInput};
 }catch(error){for(const file of files)if(fs.existsSync(file))fs.unlinkSync(file);throw error;}
}
function rgbaArgs(width,height){
 return ['-f','rawvideo','-pixel_format','rgba','-video_size',width+'x'+height];
}
function checkRgbaSize(file,width,height){
 const stat=fs.statSync(file);
 check(stat.isFile()&&stat.size===width*height*4,'Converted frame byte count mismatch');
}
function decodeRgba(decode,input,extra,filter,output,width,height){
 const args=['-v','error','-nostdin','-y','-max_alloc',String(MAX_DECODED),'-protocol_whitelist','file,pipe',...extra,'-i',toWsl(input)];
 if(filter)args.push('-vf',filter);
 args.push('-frames:v','1','-f','rawvideo','-pix_fmt','rgba',toWsl(output));
 const result=decode(args);
 check(result.status===0,'ffmpeg frame decode failed: '+(result.stderr||result.error?.message||'unknown').slice(0,300));
 checkRgbaSize(output,width,height);
}
function readAtlasBytes(atlas,data,start,sourceOffset,length){
 let read=0;
 while(read<length){
  const n=fs.readSync(atlas,data,start+read,length-read,sourceOffset+read);
  check(n>0,'Truncated decoded atlas');
  read+=n;
 }
}
function readCrop(atlas,stride,frame,data,rowFile){
 const rowBytes=frame.width1*4;
 for(let y=0;y<frame.height1;y++){
  const sourceOffset=(frame.y+y)*stride+frame.x*4;
  const destOffset=rowFile===undefined?y*rowBytes:0;
  readAtlasBytes(atlas,data,destOffset,sourceOffset,rowBytes);
  if(rowFile!==undefined)writeAll(rowFile,data);
 }
}
function cropAtlasBorder(atlas,surface,frame,repeat){
 const {width:atlasWidth,height:atlasHeight}=surface;
 const width=frame.width1+2,height=frame.height1+2;
 const data=Buffer.allocUnsafe(width*height*4);
 const xStart=Math.max(0,frame.x-1),xEnd=Math.min(atlasWidth,frame.x+frame.width1+1);
 const left=frame.x===0,right=frame.x+frame.width1===atlasWidth;
 const startOffset=left?4:0,rowBytes=(xEnd-xStart)*4;
 for(let row=0;row<height;row++){
  let y=frame.y+row-1;
  if(y<0)y=repeat?atlasHeight-1:0;
  if(y>=atlasHeight)y=repeat?0:atlasHeight-1;
  const target=row*width*4,source=y*atlasWidth*4;
  readAtlasBytes(atlas,data,target+startOffset,source+xStart*4,rowBytes);
  if(left){
   if(repeat)readAtlasBytes(atlas,data,target,source+(atlasWidth-1)*4,4);
   else data.copy(data,target,target+4,target+8);
  }
  if(right){
   const last=target+(width-1)*4;
   if(repeat)readAtlasBytes(atlas,data,last,source,4);
   else data.copy(data,last,last-4,last);
  }
 }
 return data;
}
function cropAtlasFrame(atlas,stride,frame,width,height,output,decode){
 if(frame.width1===width&&frame.height1===height){
  const data=Buffer.allocUnsafe(width*height*4);
  readCrop(atlas,stride,frame,data);
  return data;
 }
 const cropFile=output+'.crop';
 try{
  const fd=fs.openSync(cropFile,'wx');
  try{readCrop(atlas,stride,frame,Buffer.allocUnsafe(frame.width1*4),fd);}
  finally{fs.closeSync(fd);}
  decodeRgba(decode,cropFile,rgbaArgs(frame.width1,frame.height1),`scale=${width}:${height}:flags=bilinear`,output,width,height);
  return fs.readFileSync(output);
 }finally{
  if(fs.existsSync(cropFile))fs.unlinkSync(cropFile);
 }
}
function fitRaster(width,height,maxWidth,maxHeight){
 const scale=Math.min(1,maxWidth/width,maxHeight/height);
 return [Math.max(1,Math.round(width*scale)),Math.max(1,Math.round(height*scale))];
}
function convertTextureFrames(texture,scratch,options={}){
 const preserveResolution=options.preserveResolution===undefined?false:options.preserveResolution;
 check(typeof preserveResolution==='boolean','Invalid preserveResolution: expected a boolean');
 const animated=texture.frames.length>0;
 const atlasBorder=options.atlasBorder;
 const padded=atlasBorder!==undefined;
 check(!padded||animated&&preserveResolution&&['repeat','clamp'].includes(atlasBorder)&&
  (texture.fif===0xffffffff||texture.fif===13),'Invalid sprite sheet border option');
 const borderSize=padded?2:0;
 const maxWidth=options.maxWidth===undefined?(animated?320:512):options.maxWidth;
 const maxHeight=options.maxHeight===undefined?(animated?180:512):options.maxHeight;
 check(Number.isInteger(maxWidth)&&maxWidth>0&&maxWidth<=512,'Invalid maxWidth: expected an integer from 1 to 512');
 check(Number.isInteger(maxHeight)&&maxHeight>0&&maxHeight<=512,'Invalid maxHeight: expected an integer from 1 to 512');
 check(animated||texture.surfaces.length===1,'Multiple texture surfaces need animation metadata');
 const frameWidth=animated?texture.frameWidth:texture.width,frameHeight=animated?texture.frameHeight:texture.height;
 check(Number.isFinite(frameWidth)&&Number.isFinite(frameHeight)&&frameWidth>0&&frameHeight>0,'Invalid logical frame dimensions');
 const requested=animated?texture.frames:[{frameNumber:0,duration:1,x:0,y:0,width1:texture.width,height1:texture.height,width2:0,height2:0}];
 check(requested.length<=4096,'Texture sequence frame limit');
 for(const frame of requested)check(Number.isInteger(frame.frameNumber)&&frame.frameNumber>=0&&frame.frameNumber<texture.surfaces.length,'Invalid animation surface index');
 // Plan all unique crops before preparing a surface or invoking the decoder.
 // Otherwise a later oversized frame could fail after earlier frames were decoded.
 const plannedUnique=new Set();let plannedBytes=0;
 const planned=requested.map((f,index)=>{
  const s=texture.surfaces[f.frameNumber];
  check(s.width*s.height*4<=MAX_DECODED,'Source texture dimensions exceed offline budget');
  check(Number.isFinite(f.duration)&&f.duration>0&&f.duration<=1e9,'Invalid texture frame duration');
  check(f.width2===0&&f.height2===0,'Rotated atlas packing is not supported yet');
  check([f.x,f.y,f.width1,f.height1].every(Number.isInteger)&&f.x>=0&&f.y>=0&&f.width1>0&&f.height1>0&&f.x+f.width1<=s.width&&f.y+f.height1<=s.height,'Invalid atlas frame rectangle');
  const [rasterWidth,rasterHeight]=preserveResolution?[f.width1,f.height1]:fitRaster(f.width1,f.height1,maxWidth,maxHeight);
  const width=rasterWidth+borderSize,height=rasterHeight+borderSize;
  if(preserveResolution){
   check(width<=2048&&height<=2048,'Original frame dimensions exceed 2048');
   check(width*height*4<=16*1024*1024,'Original frame exceeds 16MiB image budget');
  }
  const key=[f.frameNumber,f.x,f.y,f.width1,f.height1].join(':');
  if(!plannedUnique.has(key)){
   plannedBytes+=width*height*4;check(plannedBytes<=MAX_BUNDLE,'Converted animation exceeds bundle budget');
   plannedUnique.add(key);
  }
  return {f,index,key,width,height};
 });
 const frames=new Array(requested.length),images=[],unique=new Map();
 const decode=options.decode||((args)=>spawnSync('wsl.exe',['--exec','ffmpeg',...args],{encoding:'utf8',timeout:60000,maxBuffer:1024*1024,windowsHide:true}));
 for(let surface=0;surface<texture.surfaces.length;surface++){
  const list=planned.filter(({f})=>f.frameNumber===surface);if(!list.length)continue;
  let prepared,atlas;
  try{
   prepared=prepare(texture,surface,scratch,padded);
   const source=texture.surfaces[surface];
   // Raw and DDS inputs crop RGBA in both modes. Embedded images can have
   // their own dimensions or a subsampled pixel format at the crop stage.
   const sharedAtlas=padded||animated&&texture.fif===0xffffffff&&list.some(({key})=>key!==list[0].key);
   if(sharedAtlas){
    let atlasFile=prepared.input;
    if(!prepared.rgbaInput){
     atlasFile=path.join(scratch,'surface-'+surface+'-decoded.rgba');
     prepared.files.push(atlasFile);
     decodeRgba(decode,prepared.input,prepared.extra,null,atlasFile,source.width,source.height);
    }else checkRgbaSize(atlasFile,source.width,source.height);
    atlas=fs.openSync(atlasFile,'r');
   }
   for(const {f,index,key,width,height} of list){
    let image=unique.get(key);
    if(image===undefined){
     const output=path.join(scratch,'frame-'+surface+'-'+index+'.rgba');
     try{
      let data;
      if(padded)data=cropAtlasBorder(atlas,source,f,atlasBorder==='repeat');
      else if(atlas!==undefined)data=cropAtlasFrame(atlas,source.width*4,f,width,height,output,decode);
      else{
       const crop=`crop=${f.width1}:${f.height1}:${f.x}:${f.y}`;
       // Convert before cropping original-resolution frames to retain exact atlas offsets.
       const filter=preserveResolution?'format=rgba,'+crop:crop+`,scale=${width}:${height}:flags=bilinear`;
       decodeRgba(decode,prepared.input,prepared.extra,filter,output,width,height);
       data=fs.readFileSync(output);
      }
      image=images.length;images.push({width,height,data});unique.set(key,image);
     }finally{if(fs.existsSync(output))fs.unlinkSync(output);}
    }
    frames[index]={image,duration:f.duration};
   }
  }finally{
   if(atlas!==undefined)fs.closeSync(atlas);
   if(prepared)for(const file of prepared.files)if(fs.existsSync(file))fs.unlinkSync(file);
  }
 }
 check(frames.every(Boolean),'Texture animation references a missing surface');
 return {images,frames:animated?frames:[],width:frameWidth,height:frameHeight};
}
module.exports={convertTextureFrames,fitRaster};
