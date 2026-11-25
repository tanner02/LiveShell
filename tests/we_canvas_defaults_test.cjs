'use strict';
const assert=require('node:assert/strict'),{deflateSync}=require('node:zlib');
const {gifDefault,pngDefault}=require('../tools/we_canvas_defaults.cjs');
let checks=0;
function rejects(fn,pattern){assert.throws(fn,pattern);checks++;}
function crc(bytes){let value=0xffffffff;for(const byte of bytes){value^=byte;for(let i=0;i<8;i++)value=value&1?0xedb88320^(value>>>1):value>>>1;}return (value^0xffffffff)>>>0;}
function chunk(kind,payload=Buffer.alloc(0)){const result=Buffer.alloc(payload.length+12);result.writeUInt32BE(payload.length);result.write(kind,4,'latin1');payload.copy(result,8);result.writeUInt32BE(crc(result.subarray(4,-4)),result.length-4);return result;}
const signature=Buffer.from([137,80,78,71,13,10,26,10]);
function header(width=2,height=1){const value=Buffer.alloc(13);value.writeUInt32BE(width);value.writeUInt32BE(height,4);value[8]=8;value[9]=6;return chunk('IHDR',value);}
const ihdr=header(),idat=chunk('IDAT',deflateSync(Buffer.from([0,255,0,0,255,0,255,0,255]))),iend=chunk('IEND');
const exif=chunk('eXIf',Buffer.from('49492a0008000000000000000000','hex'));
const png=(...chunks)=>Buffer.concat([signature,...chunks]);
const plain=png(ihdr,exif,idat,iend);
assert.deepEqual(pngDefault(plain),{data:plain,animated:false});assert.equal(pngDefault(plain).data,plain);checks++;
// IDAT is animation frame zero when fcTL precedes it, and a separate poster
// when the first fcTL follows it. Both must preserve exactly the same default.
const actl=chunk('acTL',Buffer.from([0,0,0,2,0,0,0,0]));
const fctl=chunk('fcTL',Buffer.alloc(26)),fdat=chunk('fdAT',Buffer.from([0,0,0,1,1,2,3]));
for(const animated of [png(ihdr,actl,exif,fctl,idat,fctl,fdat,iend),png(ihdr,actl,exif,idat,fctl,fdat,iend)]){
 const result=pngDefault(animated);assert.equal(result.animated,true);assert.deepEqual(result.data,plain);checks++;
}
// Even unusable animation metadata/sequence numbers/CRCs do not invalidate a
// valid independent PNG fallback, while malformed outer chunk bounds do.
const brokenAnimation=chunk('fcTL',Buffer.from([255]));brokenAnimation[brokenAnimation.length-1]^=1;
assert.deepEqual(pngDefault(png(ihdr,exif,brokenAnimation,idat,iend)).data,plain);checks++;
const split=idat.readUInt32BE(0)>>1,payload=idat.subarray(8,-4);
assert.deepEqual(pngDefault(png(ihdr,chunk('IDAT',payload.subarray(0,split)),fdat,chunk('IDAT',payload.subarray(split)),iend)).data,png(ihdr,chunk('IDAT',payload.subarray(0,split)),chunk('IDAT',payload.subarray(split)),iend));checks++;
for(const invalid of [Buffer.alloc(0),plain.subarray(0,-1),png(ihdr,iend),png(ihdr,chunk('IDAT'),iend),png(ihdr,idat),png(ihdr,idat,iend,exif),png(idat,ihdr,iend),png(ihdr,ihdr,idat,iend),png(ihdr,idat,exif,idat,iend),png(header(0,1),idat,iend),png(header(16385,1),idat,iend),png(header(16384,4097),idat,iend)])rejects(()=>pngDefault(invalid),/PNG|dimensions/);
const oversizedChunk=Buffer.from(plain);oversizedChunk.writeUInt32BE(0xffffffff,8);rejects(()=>pngDefault(oversizedChunk),/Truncated PNG/);
const truncatedAnimation=chunk('fdAT',Buffer.alloc(4));truncatedAnimation.writeUInt32BE(100,0);rejects(()=>pngDefault(png(ihdr,idat,truncatedAnimation,iend)),/Truncated PNG/);
const badCrc=Buffer.from(plain);badCrc[badCrc.length-1]^=1;rejects(()=>pngDefault(badCrc),/CRC/);
const badDepth=Buffer.alloc(13);badDepth.writeUInt32BE(1);badDepth.writeUInt32BE(1,4);badDepth[8]=3;badDepth[9]=6;rejects(()=>pngDefault(png(chunk('IHDR',badDepth),idat,iend)),/IHDR/);
assert.equal(pngDefault(png(header(16384,4096),idat,iend)).animated,false);checks++;
// Include IHDR/IDAT/IEND in the count, and count discarded animation chunks too.
for(const extra of [chunk('tEXt',Buffer.from('x\0')),fdat]){
 const many=count=>Buffer.concat([signature,ihdr,...Array(count-3).fill(extra),idat,iend]);
 const boundary=many(100000),result=pngDefault(boundary);
 assert.equal(result.animated,extra===fdat);assert.deepEqual(result.data,extra===fdat?png(ihdr,idat,iend):boundary);checks++;
 rejects(()=>pngDefault(many(100001)),/PNG chunk count exceeds 100000/);
}

const table=Buffer.from([0,0,0,255,255,255]),gce=Buffer.from([0x21,0xf9,4,1,0,0,0,0]),comment=Buffer.from([0x21,0xfe,3,65,66,67,0]);
function gifHeader(width=2,height=2,packed=0x80,version='GIF89a'){const bytes=Buffer.alloc(13);bytes.write(version,0,'latin1');bytes.writeUInt16LE(width,6);bytes.writeUInt16LE(height,8);bytes[10]=packed;return bytes;}
function image(left=0,top=0,width=1,height=1,packed=0){const descriptor=Buffer.alloc(10);descriptor[0]=0x2c;descriptor.writeUInt16LE(left,1);descriptor.writeUInt16LE(top,3);descriptor.writeUInt16LE(width,5);descriptor.writeUInt16LE(height,7);descriptor[9]=packed;return Buffer.concat([descriptor,packed&0x80?table:Buffer.alloc(0),Buffer.from([2,2,0x44,0x01,0])]);}
const first=image(1,1),prefix=Buffer.concat([gifHeader(),table,comment,gce,first]);
const two=Buffer.concat([prefix,gce,image(),Buffer.from([0x3b])]);
const original=Buffer.from(two),selected=gifDefault(two),expectedFirst=Buffer.concat([gifHeader(1,1),table,comment,gce,image(),Buffer.from([0x3b])]);
assert.deepEqual(selected,{width:2,height:2,frameWidth:1,frameHeight:1,x:1,y:1,data:expectedFirst,format:'gif',kind:'gif-first-frame'});assert.deepEqual(two,original);checks++;
// Geometry is returned separately. Header and descriptor positions normalize
// to the frame rectangle; transparency, interlacing and all other bytes remain.
// Arbitrary broken later frames cannot select another image.
assert.deepEqual(gifDefault(Buffer.concat([prefix,Buffer.from([0x2c,255])])).data,selected.data);checks++;
for(const version of ['GIF87a','GIF89a']){
 const local=Buffer.concat([gifHeader(2,2,0,version),gce,image(1,0,1,2,0xc0),Buffer.from([0x3b])]),before=Buffer.from(local);
 const normalized=Buffer.concat([gifHeader(1,2,0,version),gce,image(0,0,1,2,0xc0),Buffer.from([0x3b])]);
 assert.deepEqual(gifDefault(local),{width:2,height:2,frameWidth:1,frameHeight:2,x:1,y:0,data:normalized,format:'gif',kind:'gif-first-frame'});assert.deepEqual(local,before);checks++;
}
const application=Buffer.concat([Buffer.from([0x21,0xff,11]),Buffer.from('NETSCAPE2.0'),Buffer.from([3,1,0,0,0])]);
const appGif=Buffer.concat([gifHeader(),table,application,image(),Buffer.from([0x3b])]);assert.deepEqual(gifDefault(appGif).data,Buffer.concat([gifHeader(1,1),table,application,image(),Buffer.from([0x3b])]));checks++;
// All three table-size bits count even when the sort/color-resolution flags
// are set. The full declared table must exist before any image is accepted.
const largeTable=Buffer.from(Array.from({length:24},(_,i)=>i)),largePaletteGif=Buffer.concat([gifHeader(2,2,0xda),largeTable,image(),Buffer.from([0x3b])]);
assert.deepEqual(gifDefault(largePaletteGif).data,Buffer.concat([gifHeader(1,1,0xda),largeTable,image(),Buffer.from([0x3b])]));checks++;
rejects(()=>gifDefault(Buffer.concat([gifHeader(2,2,0x87),table,image()])),/Truncated GIF/);
const localLarge=image();localLarge[9]=0x82;
const localPaletteGif=Buffer.concat([gifHeader(2,2,0),localLarge.subarray(0,10),largeTable,localLarge.subarray(10),Buffer.from([0x3b])]);assert.deepEqual(gifDefault(localPaletteGif).data,Buffer.concat([gifHeader(1,1,0),localLarge.subarray(0,10),largeTable,localLarge.subarray(10),Buffer.from([0x3b])]));checks++;
for(let length=0;length<prefix.length;length++)rejects(()=>gifDefault(prefix.subarray(0,length)),/GIF/);
for(const invalid of [Buffer.concat([gifHeader(),table,Buffer.from([0x3b])]),Buffer.concat([gifHeader(),table,image(2,0)]),Buffer.concat([gifHeader(),table,image(0,0,0,1)]),Buffer.concat([gifHeader(0),table,image()]),Buffer.concat([gifHeader(16385),table,image()]),Buffer.concat([gifHeader(16384,4097),table,image()]),Buffer.concat([gifHeader(1,1,0),image()]),Buffer.concat([gifHeader(),table,Buffer.from([0x21,0xf9,3,0,0,0,0])])])rejects(()=>gifDefault(invalid),/GIF|dimensions/);
const highBit=Buffer.from(prefix);highBit[0]|=0x80;rejects(()=>gifDefault(highBit),/header/);
const badCodeSize=Buffer.from(prefix);badCodeSize[badCodeSize.length-5]=1;rejects(()=>gifDefault(badCodeSize),/code size/);
assert.equal(gifDefault(Buffer.concat([gifHeader(16384,4096),table,image()])).width,16384);checks++;
const sourceTooLarge=Buffer.alloc(32*1024*1024+1);rejects(()=>gifDefault(sourceTooLarge),/32MiB/);rejects(()=>pngDefault(sourceTooLarge),/32MiB/);
rejects(()=>gifDefault(new Uint8Array(prefix)),/Buffer/);rejects(()=>pngDefault(new Uint8Array(plain)),/Buffer/);
console.log(JSON.stringify({passed:checks,scope:'GIF first image and independent PNG/APNG default image selection'}));
