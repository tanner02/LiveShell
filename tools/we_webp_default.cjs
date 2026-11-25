// Bounded container-only extraction. Pixels and canvas composition belong to the caller.
'use strict';
const SOURCE_LIMIT=32*1024*1024,PIXEL_LIMIT=64*1024*1024,CHUNK_LIMIT=100000,FRAME_LIMIT=4096;
function check(ok,message){if(!ok)throw Error(message);}
function size(width,height){check(width>0&&height>0&&width<=16384&&height<=16384&&width*height<=PIXEL_LIMIT,'WebP dimensions exceed limit');return {width,height};}
function chunk(kind,data){const out=Buffer.alloc(8+data.length+(data.length&1));out.write(kind,0,4,'ascii');out.writeUInt32LE(data.length,4);data.copy(out,8);return out;}
function webpDefault(data){
 check(Buffer.isBuffer(data)&&data.length<=SOURCE_LIMIT,'Source image exceeds 32MiB');
 check(data.length>=12&&data.toString('latin1',0,4)==='RIFF'&&data.toString('latin1',8,12)==='WEBP'&&data.readUInt32LE(4)===data.length-8,'Invalid WebP RIFF header');
 let count=0;
 function walk(start,end,visit){
  while(start<end){
   check(++count<=CHUNK_LIMIT,'WebP chunk count exceeds limit');check(end-start>=8,'Truncated WebP chunk');
   const kind=data.toString('latin1',start,start+4),n=data.readUInt32LE(start+4),body=start+8;
   check(n<=end-body,'Truncated WebP chunk');const next=body+n+(n&1);check(next<=end,'Missing WebP chunk padding');
   check(!(n&1)||data[body+n]===0,'Invalid WebP chunk padding');visit(kind,data.subarray(body,body+n),start,body,body+n);start=next;
  }
 }
 const outer=[];let extended,animationChunks=false;
 walk(12,data.length,(kind,payload,at,start,end)=>{
  if(kind==='VP8X'){check(at===12&&!extended&&payload.length===10,'Invalid WebP extended header');extended=payload;}
  if(kind==='ANIM'||kind==='ANMF')animationChunks=true;
  outer.push({kind,payload,start,end});
 });
 const animated=!!(extended&&extended[0]&2);
 if(!animated){check(!animationChunks,'WebP animation requires VP8X animation flag');return null;}
 const {width,height}=size(extended.readUIntLE(4,3)+1,extended.readUIntLE(7,3)+1);
 let anim=false,frames=0,first,iccp,exif;
 function frame(payload,start,end){
  check(payload.length>=16,'Truncated WebP frame header');
  const x=payload.readUIntLE(0,3)*2,y=payload.readUIntLE(3,3)*2;
  const {width:frameWidth,height:frameHeight}=size(payload.readUIntLE(6,3)+1,payload.readUIntLE(9,3)+1);
  check(x+frameWidth<=width&&y+frameHeight<=height,'WebP frame lies outside canvas');
  let alpha,image,hasAlpha=false;
  walk(start+16,end,(kind,bytes)=>{
   if(kind==='ALPH'){
    check(!alpha&&!image&&bytes.length>=1,'Invalid WebP alpha order/header');
    const compression=bytes[0]&3;check(compression<=1,'Unsupported WebP alpha compression');
    check(compression!==0||bytes.length===1+frameWidth*frameHeight,'Invalid WebP raw alpha length');
    check(compression!==1||bytes.length>1,'Truncated WebP compressed alpha');alpha=bytes;
   }else if(kind==='VP8 '||kind==='VP8L'){
    check(!image,'Duplicate WebP frame bitstream');let encoded;
    if(kind==='VP8 '){
     check(bytes.length>=10&&(bytes[0]&1)===0&&bytes.subarray(3,6).equals(Buffer.from([157,1,42])),'Invalid WebP VP8 header');
     encoded=size(bytes.readUInt16LE(6)&0x3fff,bytes.readUInt16LE(8)&0x3fff);hasAlpha=!!alpha;
    }else{
     check(!alpha&&bytes.length>=5&&bytes[0]===0x2f,'Invalid WebP lossless header/alpha');
     const bits=bytes.readUInt32LE(1);check((bits>>>29)===0,'Unsupported WebP lossless version');
     encoded=size((bits&0x3fff)+1,((bits>>>14)&0x3fff)+1);hasAlpha=!!(bits&0x10000000);
    }
    check(encoded.width===frameWidth&&encoded.height===frameHeight,'WebP frame/bitstream dimensions differ');image={kind,bytes};
   }else check(!['VP8X','ICCP','ANIM','ANMF'].includes(kind),'Invalid WebP frame subchunk');
  });
  check(image,'Missing WebP frame bitstream');return {frameWidth,frameHeight,x,y,blend:!(payload[15]&2),alpha,image,hasAlpha};
 }
 for(const entry of outer){const {kind,payload,start,end}=entry;
  if(kind==='ANIM'){check(!anim&&!frames&&payload.length===6,'Invalid WebP animation header/order');anim=true;}
  else if(kind==='ANMF'){
   check(anim,'WebP ANMF precedes ANIM');check(++frames<=FRAME_LIMIT,'WebP frame count exceeds limit');
   const parsed=frame(payload,start,end);if(!first)first=parsed;
  }else if(kind==='ICCP'){check(!iccp&&!anim&&!frames,'Invalid WebP ICC profile order/duplicate');iccp=payload;}
  else if(kind==='EXIF'){check(!exif,'Duplicate WebP EXIF');exif=payload;}
  else check(!['ALPH','VP8 ','VP8L'].includes(kind),'Unexpected outer WebP bitstream');
 }
 check(anim&&first,'Missing WebP animation/frame');
 const header=Buffer.alloc(10);header[0]=(iccp?0x20:0)|(first.hasAlpha?0x10:0);
 header.writeUIntLE(first.frameWidth-1,4,3);header.writeUIntLE(first.frameHeight-1,7,3);
 const parts=[chunk('VP8X',header)];if(iccp)parts.push(chunk('ICCP',iccp));
 if(first.alpha)parts.push(chunk('ALPH',first.alpha));parts.push(chunk(first.image.kind,first.image.bytes));
 const body=Buffer.concat(parts),riff=Buffer.alloc(12);riff.write('RIFF');riff.writeUInt32LE(body.length+4,4);riff.write('WEBP',8);
 return {width,height,frameWidth:first.frameWidth,frameHeight:first.frameHeight,x:first.x,y:first.y,data:Buffer.concat([riff,body]),...(exif?{exif:Buffer.from(exif)}:{}),blend:first.blend,kind:'webp-first-frame'};
}
module.exports={webpDefault};
