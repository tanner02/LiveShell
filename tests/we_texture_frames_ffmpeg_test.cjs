// Optional integration check: Windows Node + installed WSL ffmpeg, synthetic inputs only.
// Invoke explicitly: node tests/we_texture_frames_ffmpeg_test.cjs
'use strict';
const assert=require('node:assert/strict'),fs=require('node:fs'),os=require('node:os'),path=require('node:path');
const {spawnSync}=require('node:child_process'),crypto=require('node:crypto');
const {convertTextureFrames}=require('../tools/we_texture_frames.cjs');
assert.equal(process.platform,'win32','This optional test requires Windows Node and WSL ffmpeg');
const root=fs.mkdtempSync(path.join(os.tmpdir(),'liveshell-texture-ffmpeg-'));
const fixtures=path.join(root,'fixtures'),scratch=path.join(root,'scratch');
fs.mkdirSync(fixtures);fs.mkdirSync(scratch);
function wsl(file){const p=path.resolve(file);assert.match(p,/^[a-z]:/i);return '/mnt/'+p[0].toLowerCase()+p.slice(2).replace(/\\/g,'/');}
function ffmpeg(args){
 const result=spawnSync('wsl.exe',['--exec','ffmpeg',...args],{encoding:'utf8',timeout:60000,maxBuffer:1024*1024,windowsHide:true});
 assert.equal(result.status,0,'ffmpeg failed: '+(result.stderr||result.error?.message||'unknown'));
 return result;
}
function hash(bytes){return crypto.createHash('sha256').update(bytes).digest('hex');}
function crop(bytes,width,rect){
 const out=Buffer.alloc(rect.width1*rect.height1*4);
 for(let y=0;y<rect.height1;y++){
  const start=((rect.y+y)*width+rect.x)*4;
  bytes.copy(out,y*rect.width1*4,start,start+rect.width1*4);
 }
 return out;
}
function frame(x,y,width1,height1,duration){return {frameNumber:0,x,y,width1,height1,width2:0,height2:0,duration};}
const width=800,height=600,raw=Buffer.alloc(width*height*4);
let comparedBytes=0,exactImages=0,conversions=0;
try{
 const version=ffmpeg(['-version']).stdout.split(/\r?\n/)[0];
 console.log(JSON.stringify({node:process.version,platform:process.platform,ffmpeg:version}));
 // Fine color variation, transparent nonzero RGB, and sharp chroma edges expose
 // accidental resampling, alpha rewriting, and odd-offset YUV crop alignment.
 for(let y=0;y<height;y++)for(let x=0;x<width;x++){
  raw.set([(x*17+y*3)%256,(x*5+y*29)%256,((x^y)*11)%256,(x+y)%256],(y*width+x)*4);
 }
 const rawFile=path.join(fixtures,'source.rgba');fs.writeFileSync(rawFile,raw);
 const rawInput=['-f','rawvideo','-pixel_format','rgba','-video_size',width+'x'+height];
 const common=['-v','error','-nostdin','-y'];
 const formats=[{name:'rgba',fif:0xffffffff,file:rawFile,input:rawInput},
  {name:'png',fif:13,file:path.join(fixtures,'source.png'),input:['-f','image2pipe','-c:v','png']},
  {name:'jpeg420',fif:2,file:path.join(fixtures,'source.jpg'),input:['-f','image2pipe','-c:v','mjpeg']},
  {name:'png-rgb',fif:13,file:path.join(fixtures,'source-rgb.png'),input:['-f','image2pipe','-c:v','png']}];
 ffmpeg([...common,...rawInput,'-i',wsl(rawFile),'-frames:v','1','-c:v','png','-pix_fmt','rgba',wsl(formats[1].file)]);
 ffmpeg([...common,...rawInput,'-i',wsl(rawFile),'-frames:v','1','-c:v','mjpeg','-q:v','2','-pix_fmt','yuvj420p',wsl(formats[2].file)]);
 ffmpeg([...common,...rawInput,'-i',wsl(rawFile),'-frames:v','1','-c:v','png','-pix_fmt','rgb24',wsl(formats[3].file)]);
 for(const format of formats){
  // This independent whole-image decode has no crop/scale filter. JPEG's
  // reference intentionally includes its lossy decode rather than source RGB.
  const referenceFile=path.join(fixtures,format.name+'-reference.rgba');
  ffmpeg([...common,...format.input,'-i',wsl(format.file),'-frames:v','1','-f','rawvideo','-pix_fmt','rgba',wsl(referenceFile)]);
  const reference=fs.readFileSync(referenceFile);assert.equal(reference.length,width*height*4);
  if(format.name==='rgba'||format.name==='png')assert.deepEqual(reference,raw);
  const data=fs.readFileSync(format.file);
  const texture={format:0,flags:0,fif:format.fif,width,height,frameWidth:641,frameHeight:513,
   surfaces:[{data,width,height,compression:0,decodedSize:data.length}],frames:[]};
  const atlasFrames=[frame(3,5,641,513,.1),frame(7,9,641,513,.25),frame(3,5,641,513,.75)];
  for(const animated of [false,true]){
   const source={...texture,frames:animated?atlasFrames:[]};
   const rects=animated?atlasFrames.slice(0,2):[frame(0,0,width,height,1)];
   for(const preserveResolution of [true,false]){
    // Do not pass a decoder: exercise convertTextureFrames' actual WSL path.
    const result=preserveResolution?convertTextureFrames(source,scratch,{preserveResolution:true}):convertTextureFrames(source,scratch);
    conversions++;assert.deepEqual(fs.readdirSync(scratch),[],'Converter left scratch files');
    assert.equal(result.images.length,rects.length);
    assert.equal(result.width,animated?641:width);assert.equal(result.height,animated?513:height);
    assert.deepEqual(result.frames,animated?[{image:0,duration:.1},{image:1,duration:.25},{image:0,duration:.75}]:[]);
    const images=[];
    for(let i=0;i<rects.length;i++){
     const image=result.images[i],rect=rects[i];
     const scale=preserveResolution?1:Math.min(1,(animated?320:512)/rect.width1,(animated?180:512)/rect.height1);
     assert.equal(image.width,Math.max(1,Math.round(rect.width1*scale)));
     assert.equal(image.height,Math.max(1,Math.round(rect.height1*scale)));
     assert.equal(image.data.length,image.width*image.height*4);
     let expected;
     if(preserveResolution)expected=crop(reference,width,rect);
     else{
      // The sampled reference keeps the original FFmpeg filter ordering and
      // therefore also preserves chroma alignment for subsampled JPEG.
      const filter=`crop=${rect.width1}:${rect.height1}:${rect.x}:${rect.y},scale=${image.width}:${image.height}:flags=bilinear`;
      const sampled=path.join(fixtures,'sampled.rgba');
      ffmpeg([...common,...format.input,'-i',wsl(format.file),'-vf',filter,'-frames:v','1','-f','rawvideo','-pix_fmt','rgba',wsl(sampled)]);
      expected=fs.readFileSync(sampled);
     }
     assert.deepEqual(image.data,expected,format.name+' crop differs from reference');
     comparedBytes+=expected.length;exactImages++;
     images.push({width:image.width,height:image.height,sha256:hash(image.data)});
    }
    console.log(JSON.stringify({format:format.name,animated,preserveResolution,images,scratchFiles:0}));
   }
  }
 }
 for(const [format,fourCC,blockBytes] of [[7,'DXT1',8],[6,'DXT3',16],[4,'DXT5',16]]){
  const w=17,h=15,body=Buffer.alloc(Math.ceil(w/4)*Math.ceil(h/4)*blockBytes);
  const header=Buffer.alloc(128);
  header.write('DDS ');header.writeUInt32LE(124,4);header.writeUInt32LE(0x81007,8);
  header.writeUInt32LE(h,12);header.writeUInt32LE(w,16);header.writeUInt32LE(body.length,20);
  header.writeUInt32LE(32,76);header.writeUInt32LE(4,80);header.write(fourCC,84);header.writeUInt32LE(0x1000,108);
  for(let i=0;i<body.length;i++)body[i]=(i*41+i*i)%256;
  const dds=path.join(fixtures,fourCC+'.dds');
  fs.writeFileSync(dds,Buffer.concat([header,body]));
  const frames=[frame(1,3,13,11,.1),frame(3,1,13,11,.2)];
  const texture={format,flags:0,fif:0xffffffff,width:w,height:h,frameWidth:13,frameHeight:11,frames,
   surfaces:[{data:body,width:w,height:h,compression:0,decodedSize:body.length}]};
  for(const preserveResolution of [true,false]){
   const result=convertTextureFrames(texture,scratch,{preserveResolution,maxWidth:7,maxHeight:5});
   conversions++;assert.deepEqual(fs.readdirSync(scratch),[]);
   for(let i=0;i<frames.length;i++){
    const rect=frames[i],image=result.images[i],referenceFile=path.join(fixtures,'bc-reference.rgba');
    const cropFilter=`crop=${rect.width1}:${rect.height1}:${rect.x}:${rect.y}`;
    const filter=preserveResolution?'format=rgba,'+cropFilter:cropFilter+`,scale=${image.width}:${image.height}:flags=bilinear`;
    ffmpeg([...common,'-i',wsl(dds),'-vf',filter,'-frames:v','1','-f','rawvideo','-pix_fmt','rgba',wsl(referenceFile)]);
    const expected=fs.readFileSync(referenceFile);
    assert.deepEqual(image.data,expected,fourCC+' crop differs from reference');
    comparedBytes+=expected.length;exactImages++;
   }
  }
 }
 // A signature/header accepted by prepare, but rejected by the real PNG decoder.
 const broken=Buffer.alloc(24);Buffer.from([137,80,78,71,13,10,26,10]).copy(broken);
 broken.writeUInt32BE(width,16);broken.writeUInt32BE(height,20);
 const malformed={format:0,flags:0,fif:13,width,height,frameWidth:width,frameHeight:height,frames:[],
  surfaces:[{data:broken,width,height,compression:0,decodedSize:broken.length}]};
 assert.throws(()=>convertTextureFrames(malformed,scratch,{preserveResolution:true}),/ffmpeg frame decode failed/);
 assert.deepEqual(fs.readdirSync(scratch),[],'Failed real decode left scratch files');
 console.log(JSON.stringify({status:'passed',conversions,exactImages,exactlyComparedBytes:comparedBytes,realDecodeFailureCleanupChecks:1,
  reference:'Whole-image RGBA row crops and the legacy per-frame FFmpeg filter',
  formats:'Synthetic RGBA, RGBA PNG, RGB PNG, JPEG420, BC1, BC2 and BC3'}));
}finally{
 // Only these freshly created flat directories contain this test's scratch/fixtures.
 for(const dir of [scratch,fixtures]){for(const file of fs.readdirSync(dir))fs.unlinkSync(path.join(dir,file));fs.rmdirSync(dir);}
 fs.rmdirSync(root);
}
