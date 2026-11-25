'use strict';
const fs=require('node:fs'),path=require('node:path'),assert=require('node:assert/strict'),{spawnSync}=require('node:child_process');
const {collectWebImages}=require('../tools/we_web_images.cjs'),{safeName}=require('../tools/import_we.cjs');
const destination=path.resolve(process.argv[2]||path.join(__dirname,'../work/web-images-orientation')),folder=path.join(destination,'source');fs.mkdirSync(folder,{recursive:true});
const wsl=file=>'/mnt/'+file[0].toLowerCase()+file.slice(2).replace(/\\/g,'/');
function metadata(value){const little=value%2===0,data=Buffer.alloc(26);data.write(little?'II':'MM');const w16=(n,at)=>little?data.writeUInt16LE(n,at):data.writeUInt16BE(n,at),w32=(n,at)=>little?data.writeUInt32LE(n,at):data.writeUInt32BE(n,at);w16(42,2);w32(8,4);w16(1,8);w16(0x112,10);w16(3,12);w32(1,14);w16(value,18);return Buffer.concat([Buffer.from('Exif\0\0'),data]);}
for(const [group,width] of [['small',4],['large',4096]]){
 const height=2,rgba=Buffer.alloc(width*height*4);for(let y=0;y<height;y++)for(let x=0;x<width;x++){const at=(y*width+x)*4;rgba[at]=Math.floor(220*x/(width-1));rgba[at+1]=group==='large'?60:y*180;rgba[at+2]=group==='large'?50:30+(x%4)*30;rgba[at+3]=255;}
 const input=path.join(destination,group+'.rgba'),output=path.join(destination,group+'.jpg');fs.writeFileSync(input,rgba);
 const encoded=spawnSync('wsl.exe',['--exec','ffmpeg','-v','error','-nostdin','-y','-f','rawvideo','-pixel_format','rgba','-video_size',`${width}x${height}`,'-i',wsl(input),'-frames:v','1','-c:v','mjpeg','-pix_fmt','yuvj444p','-q:v','2',wsl(output)],{encoding:'utf8',timeout:60000,windowsHide:true});assert.equal(encoded.status,0,encoded.stderr);
 const jpeg=fs.readFileSync(output);for(let value=1;value<=8;value++){const exif=metadata(value),segment=Buffer.alloc(4);segment[0]=255;segment[1]=0xe1;segment.writeUInt16BE(exif.length+2,2);fs.writeFileSync(path.join(folder,`${group}-${value}.jpg`),Buffer.concat([jpeg.subarray(0,2),segment,exif,jpeg.subarray(2)]));}
}
const assets=[],payload=[],warnings=[];const resources=collectWebImages(folder,{assets,payload,safeName,warn:message=>warnings.push(message),read:name=>fs.readFileSync(path.join(folder,name))},{scratchRoot:destination});
assert.equal(resources.length,16);let maxError=0;
for(const group of ['small','large']){
 const base=assets.find(a=>a.name===`webimage/${group}-1.jpg`),baseline=payload[assets.indexOf(base)],width=base.width,height=base.height;
 for(let value=1;value<=8;value++){
  const resource=resources.find(r=>r.name===`${group}-${value}.jpg`),asset=assets.find(a=>a.name===resource.asset),pixels=payload[assets.indexOf(asset)];
  assert.equal(asset.width,value>=5?height:width);assert.equal(asset.height,value>=5?width:height);
  assert.equal(resource.width,value>=5?2:group==='small'?4:4096);assert.equal(resource.height,value>=5?(group==='small'?4:4096):2);
  for(let y=0;y<asset.height;y++)for(let x=0;x<asset.width;x++){
   let sx=x,sy=y;
   if(value===2)sx=width-1-x;if(value===3){sx=width-1-x;sy=height-1-y;}if(value===4)sy=height-1-y;
   if(value===5){sx=y;sy=x;}if(value===6){sx=y;sy=height-1-x;}if(value===7){sx=width-1-y;sy=height-1-x;}if(value===8){sx=width-1-y;sy=x;}
   for(let channel=0;channel<4;channel++){const error=Math.abs(pixels[(y*asset.width+x)*4+channel]-baseline[(sy*width+sx)*4+channel]);maxError=Math.max(maxError,error);assert(error<=3,`${group} orientation${value} pixel${x},${y} channel${channel}: delta${error}`);}
  }
 }
}
console.log(JSON.stringify({passed:16,groups:['unscaled','downscaled'],orientationValues:[1,2,3,4,5,6,7,8],maxChannelError:maxError,warnings}));
