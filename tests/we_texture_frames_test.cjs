'use strict';
const assert=require('node:assert/strict'),fs=require('node:fs'),path=require('node:path');
const {convertTextureFrames}=require('../tools/we_texture_frames.cjs');
const root=path.resolve(__dirname,'../work/texture-tests');fs.mkdirSync(root,{recursive:true});
const scratch=fs.mkdtempSync(path.join(root,'case-'));
function local(p){return p.replace(/^\/mnt\/([a-z])\//,(_,drive)=>drive+':/');}
function frame(surface,x,y,w,h,duration=.1){return {frameNumber:surface,x,y,width1:w,height1:h,width2:0,height2:0,duration};}
function surface(data,w,h,compression=0,decodedSize=data.length){return {data,width:w,height:h,compression,decodedSize};}
function tex(surfaces,frames=[]){return {format:0,flags:0,fif:0xffffffff,width:4,height:2,frameWidth:2,frameHeight:2,surfaces,frames};}
let decoded=0;
const decodeInputs=[];
function decode(args){
 assert(args.includes('file,pipe'));assert(args.includes('-max_alloc'));
 const input=local(args[args.indexOf('-i')+1]);
 decodeInputs.push(path.basename(input));
 const src=fs.readFileSync(input);
 const [sw,sh]=args[args.indexOf('-video_size')+1].split('x').map(Number);
 const filter=args[args.indexOf('-vf')+1];
 const crop=filter.match(/crop=(\d+):(\d+):(\d+):(\d+)/),scale=filter.match(/scale=(\d+):(\d+):flags=bilinear$/);
 assert(crop||scale);
 const [w,h,x,y]=crop?crop.slice(1).map(Number):[sw,sh,0,0];
 const [ow,oh]=scale?scale.slice(1).map(Number):[w,h],out=Buffer.alloc(ow*oh*4);
 assert.equal(src.length,sw*sh*4);
 for(let j=0;j<oh;j++)for(let i=0;i<ow;i++){const at=((y+Math.floor(j*h/oh))*sw+x+Math.floor(i*w/ow))*4;src.copy(out,(j*ow+i)*4,at,at+4);}
 fs.writeFileSync(local(args.at(-1)),out);decoded++;return {status:0};
}
try{
 const red=Buffer.from([255,0,0,255]),green=Buffer.from([0,255,0,255]),blue=Buffer.from([0,0,255,255]);
 const atlas0=Buffer.concat([red,red,green,green,red,red,green,green]);
 const atlas1=Buffer.concat([blue,blue,blue,blue]);
 const original=tex([surface(atlas0,4,2),surface(atlas1,2,2)],[frame(0,0,0,2,2,.1),frame(1,0,0,2,2,.5),frame(0,2,0,2,2,.25),frame(0,0,0,2,2,.2)]);
 const out=convertTextureFrames(original,scratch,{decode});
 assert.equal(out.images.length,3);assert.deepEqual(decodeInputs,['surface-1.bin']);
 assert.deepEqual(out.frames,[{image:0,duration:.1},{image:2,duration:.5},{image:1,duration:.25},{image:0,duration:.2}]);
 assert.deepEqual(out.images[0].data,Buffer.concat([red,red,red,red]));assert.deepEqual(out.images[1].data,Buffer.concat([green,green,green,green]));assert.deepEqual(out.images[2].data,atlas1);
 assert.equal(out.width,2);assert.equal(out.height,2);assert.equal(fs.readdirSync(scratch).length,0);
 const scaled=convertTextureFrames(original,scratch,{decode,maxWidth:1,maxHeight:1});
 assert.deepEqual(decodeInputs.slice(1),['frame-0-0.rgba.crop','frame-0-2.rgba.crop','surface-1.bin']);
 assert.deepEqual(scaled.images.map(image=>image.data),[red,green,blue]);
 assert.deepEqual(scaled.frames,out.frames);
 const bc={...tex([surface(Buffer.alloc(8),4,2)],original.frames.filter(f=>f.frameNumber===0)),format:7};
 let atlasDecodes=0;
 const readBc=convertTextureFrames(bc,scratch,{decode(args){
  atlasDecodes++;
  assert(!args.includes('-vf'));
  assert.equal(path.basename(local(args[args.indexOf('-i')+1])),'surface-0.dds');
  fs.writeFileSync(local(args.at(-1)),atlas0);
  return {status:0};
 }});
 assert.equal(atlasDecodes,1);
 assert.deepEqual(readBc.images,out.images.slice(0,2));
 assert.deepEqual(fs.readdirSync(scratch),[]);
 // Synthetic sampling verifies both the requested dimensions and the retained crop pixels.
 const pixels=Buffer.alloc(800*400*4);
 for(let y=0;y<400;y++)for(let x=0;x<800;x++)pixels.set([x%256,y%256,(x+y)%256,(x*3+y)%256],(y*800+x)*4);
 const large=tex([surface(pixels,800,400)],[frame(0,40,20,640,360)]);
 large.width=800;large.height=400;large.frameWidth=640;large.frameHeight=360;
 function sampled(texture,options,width,height,crop){
  const result=convertTextureFrames(texture,scratch,{decode,...options});
  assert.equal(result.images.length,1);
  const image=result.images[0];assert.equal(image.width,width);assert.equal(image.height,height);
  const expected=Buffer.alloc(width*height*4);
  for(let y=0;y<height;y++)for(let x=0;x<width;x++){
   const sx=crop.x+Math.floor(x*crop.width1/width),sy=crop.y+Math.floor(y*crop.height1/height);
   pixels.copy(expected,(y*width+x)*4,(sy*800+sx)*4,(sy*800+sx)*4+4);
  }
  assert.deepEqual(image.data,expected);assert.equal(fs.readdirSync(scratch).length,0);
 }
 sampled(large,{},320,180,large.frames[0]);
 sampled(large,{maxWidth:80,maxHeight:100},80,45,large.frames[0]);
 sampled(large,{maxWidth:200,maxHeight:40},71,40,large.frames[0]);
 sampled(large,{maxWidth:160},160,90,large.frames[0]);
 sampled(large,{maxHeight:90},160,90,large.frames[0]);
 const still={...large,frames:[]},full=frame(0,0,0,800,400);
 sampled(still,{},512,256,full);
 sampled(still,{maxWidth:120,maxHeight:120},120,60,full);
 sampled(still,{preserveResolution:false},512,256,full);
 sampled(large,{preserveResolution:false},320,180,large.frames[0]);
 // Original mode omits scaling entirely, including explicit sampling caps.
 function originalDecode(args){const filter=args[args.indexOf('-vf')+1];assert(filter.startsWith('format=rgba,crop='));assert(!filter.includes('scale='));return decode(args);}
 sampled(still,{preserveResolution:true,decode:originalDecode},800,400,full);
 sampled(large,{preserveResolution:true,decode:originalDecode},640,360,large.frames[0]);
 sampled(large,{preserveResolution:true,maxWidth:1,maxHeight:1,decode:originalDecode},640,360,large.frames[0]);
 const beforeDedup=decoded;
 const repeated=convertTextureFrames({...large,frames:[large.frames[0],{...large.frames[0],duration:.75}]},scratch,{preserveResolution:true,decode:originalDecode});
 assert.equal(decoded,beforeDedup+1);assert.equal(repeated.images.length,1);
 assert.deepEqual(repeated.frames,[{image:0,duration:.1},{image:0,duration:.75}]);
 assert.equal(repeated.width,640);assert.equal(repeated.height,360);assert.deepEqual(fs.readdirSync(scratch),[]);
 for(const value of [null,0,1,'true','false',{},[],NaN]){
  const before=decoded;
  assert.throws(()=>convertTextureFrames(still,path.join(scratch,'missing'),{decode,preserveResolution:value}),/Invalid preserveResolution/);
  assert.equal(decoded,before);assert.deepEqual(fs.readdirSync(scratch),[]);
 }
 // All preservation limits are preflighted before the first decoder or scratch write,
 // including a violation found after an otherwise valid frame.
 function rejectedBeforeDecode(texture,message){
  let called=false;
  assert.throws(()=>convertTextureFrames(texture,path.join(scratch,'missing'),{preserveResolution:true,decode(){called=true;throw Error('Decoder must not run');}}),message);
  assert.equal(called,false);assert.deepEqual(fs.readdirSync(scratch),[]);
 }
 for(const [w,h] of [[2049,1],[1,2049],[2049,2049]]){
  const oversized={...tex([surface(Buffer.alloc(0),w,h)]),width:w,height:h};
  rejectedBeforeDecode(oversized,/Original frame dimensions exceed 2048/);
 }
 const oversizedLater={...tex([surface(Buffer.alloc(0),2050,2048)],
  [frame(0,0,0,1,1),frame(0,0,0,2049,1)]),frameWidth:1,frameHeight:1};
 rejectedBeforeDecode(oversizedLater,/Original frame dimensions exceed 2048/);
 // Three distinct crops exceed 32MiB; repeated rectangles must not be counted twice.
 const aggregate=tex([surface(Buffer.alloc(0),2050,2048)],
  [frame(0,0,0,2048,2048),frame(0,0,0,2048,2048),frame(0,1,0,2048,2048),frame(0,2,0,2048,2048)]);
 rejectedBeforeDecode(aggregate,/Converted animation exceeds bundle budget/);
 // Two unique 16MiB crops plus a duplicate pass preflight at exactly 32MiB.
 // An unsupported source format stops preparation without allocating those rasters.
 const exactBudget={...aggregate,format:999,frames:aggregate.frames.slice(0,3)};
 assert.throws(()=>convertTextureFrames(exactBudget,scratch,{preserveResolution:true,decode(){throw Error('Decoder must not run');}}),/Unsupported TEX pixel format 999/);
 assert.deepEqual(fs.readdirSync(scratch),[]);
 // The maximum allowed dimension remains supported when the decoded frame fits.
 const edgePixels=Buffer.alloc(2048*4,123),edge={...tex([surface(edgePixels,2048,1)]),width:2048,height:1};
 const edgeResult=convertTextureFrames(edge,scratch,{preserveResolution:true,decode:originalDecode});
 assert.equal(edgeResult.images[0].width,2048);assert.equal(edgeResult.images[0].height,1);assert.deepEqual(edgeResult.images[0].data,edgePixels);
 // Large caps must not enlarge small input frames.
 assert.deepEqual(convertTextureFrames(original,scratch,{decode,maxWidth:512,maxHeight:512}),out);
 for(const name of ['maxWidth','maxHeight'])for(const value of [0,-1,1.5,513,NaN,Infinity,-Infinity,null,'80',true]){
  const before=decoded;
  assert.throws(()=>convertTextureFrames(large,scratch,{decode,[name]:value}),new RegExp('Invalid '+name));
  assert.equal(decoded,before);assert.deepEqual(fs.readdirSync(scratch),[]);
  // A missing scratch directory also proves validation happens before any attempted scratch write.
  assert.throws(()=>convertTextureFrames(large,path.join(scratch,'missing'),{decode,[name]:value}),new RegExp('Invalid '+name));
  assert.equal(decoded,before);assert.deepEqual(fs.readdirSync(scratch),[]);
 }
 // Raw LZ4 literal bytes are streamed to the input file before the crop.
 const compressed=Buffer.concat([Buffer.from([0xf0,17]),atlas0]);
 const lazy=tex([surface(compressed,4,2,1,32)],[frame(0,0,0,2,2)]);
 assert.deepEqual(convertTextureFrames(lazy,scratch,{decode}).images[0].data,Buffer.concat([red,red,red,red]));
 const lazyAtlas={...lazy,frames:bc.frames};
 assert.deepEqual(convertTextureFrames(lazyAtlas,scratch,{decode(){assert.fail('Raw atlas requires no decoder');}}).images,out.images.slice(0,2));
 for(const bad of [frame(2,0,0,2,2),frame(0,3,0,2,2),{...frame(0,0,0,2,2),width2:1},{...frame(0,0,0,2,2),duration:0}]){
  assert.throws(()=>convertTextureFrames(tex([surface(atlas0,4,2)],[bad]),scratch,{decode}));assert.equal(fs.readdirSync(scratch).length,0);
 }
 assert.throws(()=>convertTextureFrames(tex([surface(atlas0,4,2,0,99)]),scratch,{decode}),/byte count/);assert.equal(fs.readdirSync(scratch).length,0);
 const rg=tex([surface(Buffer.from([20,100,30,150]),2,1)]);rg.width=2;rg.height=1;rg.format=8;rg.flags=524288;
 assert.deepEqual(convertTextureFrames(rg,scratch,{decode}).images[0].data,Buffer.from([20,100,0,100,30,150,0,150]));
 const channelFrames=[frame(0,1,0,1,1),frame(0,0,0,1,1)];
 const noDecode=()=>assert.fail('Expanded raw atlas requires no decoder for unscaled crops');
 assert.deepEqual(convertTextureFrames({...rg,frames:channelFrames},scratch,{decode:noDecode}).images.map(i=>i.data),
  [Buffer.from([30,150,0,150]),Buffer.from([20,100,0,100])]);
 const gray={...rg,format:9,flags:0,frames:channelFrames,surfaces:[surface(Buffer.from([20,30]),2,1)]};
 assert.deepEqual(convertTextureFrames(gray,scratch,{decode:noDecode}).images.map(i=>i.data),
  [Buffer.from([30,30,30,255]),Buffer.from([20,20,20,255])]);
 assert.deepEqual(fs.readdirSync(scratch),[]);
 const png=tex([surface(Buffer.from('bad!'),1,1)]);png.width=png.height=1;png.fif=13;
 assert.throws(()=>convertTextureFrames(png,scratch,{decode}),/PNG signature/);assert.equal(fs.readdirSync(scratch).length,0);
 for(const preserveResolution of [false,true]){
  for(const fail of ['status','bytes','throw']){
   assert.throws(()=>convertTextureFrames(original,scratch,{preserveResolution,decode(args){
    fs.writeFileSync(local(args.at(-1)),Buffer.from([1]));
    if(fail==='throw')throw Error('Injected decoder failure');
    return {status:fail==='status'?1:0,stderr:'Injected decoder failure'};
   }}),/decode failed|byte count mismatch|Injected decoder failure/);
   assert.deepEqual(fs.readdirSync(scratch),[]);
  }
 }
 for(const texture of [original,bc]){
  for(const fail of ['status','bytes','throw']){
   assert.throws(()=>convertTextureFrames(texture,scratch,{maxWidth:1,maxHeight:1,decode(args){
    const input=local(args[args.indexOf('-i')+1]);
    if(texture===original)assert.match(input,/\.crop$/);
    else assert.match(input,/\.dds$/);
    fs.writeFileSync(local(args.at(-1)),Buffer.from([1]));
    if(fail==='throw')throw Error('Injected decoder failure');
    return {status:fail==='status'?1:0,stderr:'Injected decoder failure'};
   }}),/decode failed|byte count mismatch|Injected decoder failure/);
   assert.deepEqual(fs.readdirSync(scratch),[]);
  }
 }
 console.log('Streamed texture conversion, atlas frames, timing and cleanup checks passed.');
}finally{for(const f of fs.readdirSync(scratch))fs.unlinkSync(path.join(scratch,f));fs.rmdirSync(scratch);}
