// Select independent Canvas default images without decoding an animation.
'use strict';
const SOURCE_LIMIT=32*1024*1024,PIXEL_LIMIT=64*1024*1024,PNG_CHUNK_LIMIT=100000;
const PNG_SIGNATURE=Buffer.from([137,80,78,71,13,10,26,10]);
function check(ok,message){if(!ok)throw Error(message);}
function source(data){check(Buffer.isBuffer(data)&&data.length<=SOURCE_LIMIT,'Source image exceeds 32MiB or is not a Buffer');}
function dimensions(width,height){check(width>0&&height>0&&width<=16384&&height<=16384&&width*height<=PIXEL_LIMIT,'Source image dimensions exceed limit');}

function gifDefault(data){
 source(data);
 check(data.length>=13&&['GIF87a','GIF89a'].includes(data.toString('latin1',0,6)),'Invalid GIF header');
 const width=data.readUInt16LE(6),height=data.readUInt16LE(8);dimensions(width,height);
 let pos=13;const globalColors=data[10]&0x80?1<<((data[10]&7)+1):0;
 function take(count){check(count<=data.length-pos,'Truncated GIF block');pos+=count;}
 function subblocks(){for(;;){check(pos<data.length,'Truncated GIF subblocks');const size=data[pos++];if(!size)return;take(size);}}
 take(globalColors*3);
 while(pos<data.length){
  const marker=data[pos++];
  if(marker===0x21){
   check(pos<data.length,'Truncated GIF extension');const label=data[pos++];
   if(label===0xf9){check(pos+6<=data.length&&data[pos]===4&&data[pos+5]===0,'Invalid GIF graphic control extension');pos+=6;}
   else {
    if(label===0xff||label===0x01)check(pos<data.length&&data[pos]===(label===0xff?11:12),'Invalid GIF extension header');
    subblocks();
   }
  }else if(marker===0x2c){
   check(pos+9<=data.length,'Truncated GIF image descriptor');
   const descriptor=pos,left=data.readUInt16LE(pos),top=data.readUInt16LE(pos+2),frameWidth=data.readUInt16LE(pos+4),frameHeight=data.readUInt16LE(pos+6),packed=data[pos+8];
   dimensions(frameWidth,frameHeight);check(left+frameWidth<=width&&top+frameHeight<=height,'GIF frame exceeds logical screen');pos+=9;
   const localColors=packed&0x80?1<<((packed&7)+1):0;take(localColors*3);
   check(localColors||globalColors,'GIF image has no color table');
   check(pos<data.length&&data[pos]>=2&&data[pos]<=8,'Invalid GIF LZW minimum code size');pos++;
   const imageStart=pos;subblocks();check(pos>imageStart+1,'Missing GIF image data');
   // Decode only the frame rectangle. The caller composites it at (x,y) on a
   // transparent logical canvas, avoiding decoder-specific screen backgrounds.
   // Later frames are deliberately neither inspected nor validated.
   const selected=Buffer.concat([data.subarray(0,pos),Buffer.from([0x3b])]);
   selected.writeUInt16LE(frameWidth,6);selected.writeUInt16LE(frameHeight,8);
   selected.writeUInt16LE(0,descriptor);selected.writeUInt16LE(0,descriptor+2);
   return {width,height,frameWidth,frameHeight,x:left,y:top,data:selected,format:'gif',kind:'gif-first-frame'};
  }else throw Error(marker===0x3b?'GIF has no image':'Invalid GIF block marker');
 }
 throw Error('Missing GIF image');
}

const CRC_TABLE=Array.from({length:256},(_,value)=>{for(let bit=0;bit<8;bit++)value=value&1?0xedb88320^(value>>>1):value>>>1;return value>>>0;});
function crc32(data,start,end){let crc=0xffffffff;for(let i=start;i<end;i++)crc=CRC_TABLE[(crc^data[i])&255]^(crc>>>8);return (crc^0xffffffff)>>>0;}
function pngDefault(data){
 source(data);check(data.length>=33&&data.subarray(0,8).equals(PNG_SIGNATURE),'Invalid PNG signature/header');
 const kept=[data.subarray(0,8)];let pos=8,chunks=0,animated=false,header=false,palette=false,idat=false,idatEnded=false,imageBytes=0,ended=false,colorType;
 while(pos<data.length){
  check(++chunks<=PNG_CHUNK_LIMIT,'PNG chunk count exceeds 100000');
  check(pos+12<=data.length,'Truncated PNG chunk');const length=data.readUInt32BE(pos),kind=data.toString('latin1',pos+4,pos+8);
  check(length<=0x7fffffff&&length<=data.length-pos-12,'Truncated PNG chunk');
  check(/^[A-Za-z]{4}$/.test(kind)&&!(data[pos+6]&32),'Invalid PNG chunk type');
  const end=pos+length+12,start=pos+8,animation=['acTL','fcTL','fdAT'].includes(kind);
  check(header||kind==='IHDR','Missing PNG IHDR');
  // Animation metadata need not describe a valid animation for its independent
  // default PNG image to be usable. Only its outer chunk bounds are needed.
  if(animation){animated=true;pos=end;continue;}
  check(crc32(data,pos+4,end-4)===data.readUInt32BE(end-4),'Invalid PNG chunk CRC');
  if(kind==='IHDR'){
   check(!header&&pos===8&&length===13,'Invalid PNG IHDR');header=true;
   dimensions(data.readUInt32BE(start),data.readUInt32BE(start+4));
   const depth=data[start+8];colorType=data[start+9];
   const depths={0:[1,2,4,8,16],2:[8,16],3:[1,2,4,8],4:[8,16],6:[8,16]};
   check(depths[colorType]?.includes(depth)&&data[start+10]===0&&data[start+11]===0&&data[start+12]<=1,'Invalid PNG IHDR fields');
  }else if(kind==='PLTE'){
   check(!palette&&!idat&&length>0&&length<=768&&length%3===0&&colorType!==0&&colorType!==4,'Invalid PNG palette');
   if(colorType===3)check(length/3<=2**data[24],'PNG palette exceeds bit depth');palette=true;
  }else if(kind==='IDAT'){
   check(!idatEnded&&(colorType!==3||palette),'Invalid PNG IDAT order/palette');idat=true;imageBytes+=length;
  }else {
   if(idat)idatEnded=true;
   if(kind==='IEND'){check(length===0&&idat&&imageBytes>0&&end===data.length,'Invalid PNG end/default image');ended=true;}
   else check(data[pos+4]&32,'Unknown PNG critical chunk');
  }
  kept.push(data.subarray(pos,end));pos=end;if(ended)break;
 }
 check(ended,'Missing PNG end/default image');
 return {data:animated?Buffer.concat(kept):data,animated};
}
module.exports={gifDefault,pngDefault};
