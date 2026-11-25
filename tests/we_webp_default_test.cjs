'use strict';
const assert=require('node:assert/strict');
const {webpDefault}=require('../tools/we_webp_default.cjs');
const {parseRasterHeader}=require('../tools/we_web_images.cjs');
// Header-only compressed fixtures: this suite tests containers, never pixel decoding.
function chunk(kind,body=Buffer.alloc(0)){const out=Buffer.alloc(8+body.length+(body.length&1));out.write(kind,0,4,'ascii');out.writeUInt32LE(body.length,4);body.copy(out,8);return out;}
function riff(parts){const body=Buffer.concat(parts),out=Buffer.alloc(12);out.write('RIFF');out.writeUInt32LE(body.length+4,4);out.write('WEBP',8);return Buffer.concat([out,body]);}
function extended(width=10,height=12,flags=2){const out=Buffer.alloc(10);out[0]=flags;out.writeUIntLE(width-1,4,3);out.writeUIntLE(height-1,7,3);return chunk('VP8X',out);}
function vp8(width=2,height=3){const out=Buffer.alloc(10);Buffer.from([157,1,42]).copy(out,3);out.writeUInt16LE(width,6);out.writeUInt16LE(height,8);return chunk('VP8 ',out);}
function vp8l(width=2,height=3,alpha=false){const out=Buffer.alloc(5);out[0]=0x2f;out.writeUInt32LE(((width-1)|((height-1)<<14)|(alpha?0x10000000:0))>>>0,1);return chunk('VP8L',out);}
function frame({width=2,height=3,x=0,y=0,flags=0,parts=[vp8(width,height)]}={}){const out=Buffer.alloc(16);out.writeUIntLE(x/2,0,3);out.writeUIntLE(y/2,3,3);out.writeUIntLE(width-1,6,3);out.writeUIntLE(height-1,9,3);out[15]=flags;return chunk('ANMF',Buffer.concat([out,...parts]));}
function animation(parts=[frame()],{width=10,height=12,flags=2,before=[],after=[]}={}){return riff([extended(width,height,flags),...before,chunk('ANIM',Buffer.alloc(6)),...parts,...after]);}
function chunks(data){const result=[];for(let p=12;p<data.length;){const n=data.readUInt32LE(p+4);result.push({kind:data.toString('ascii',p,p+4),body:data.subarray(p+8,p+8+n)});p+=8+n+(n&1);}return result;}
let tested=0;function test(name,fn){try{fn();tested++;}catch(error){error.message=name+': '+error.message;throw error;}}
function rejects(name,bytes,pattern){test(name,()=>assert.throws(()=>webpDefault(bytes),pattern));}
test('static lossy and lossless fall through',()=>{assert.equal(webpDefault(riff([vp8()])),null);assert.equal(webpDefault(riff([vp8l()])),null);assert.equal(webpDefault(riff([extended(2,3,0),vp8()])),null);});
test('standalone lossy first frame and transparent canvas geometry',()=>{
 const result=webpDefault(animation([frame({x:4,y:6}),frame({parts:[vp8l()]})]));
 assert.deepEqual(Object.fromEntries(Object.entries(result).filter(([key])=>key!=='data')),{width:10,height:12,frameWidth:2,frameHeight:3,x:4,y:6,blend:true,kind:'webp-first-frame'});
 assert.deepEqual(parseRasterHeader(result.data,'webp'),{width:2,height:3});assert.equal(result.data.readUInt32LE(4),result.data.length-8);
 assert.deepEqual(chunks(result.data).map(c=>c.kind),['VP8X','VP8 ']);assert.deepEqual(chunks(result.data)[1].body,vp8().subarray(8));
 assert.equal(chunks(result.data)[0].body[0]&2,0);
});
test('lossless alpha and no-blend flags',()=>{
 const result=webpDefault(animation([frame({flags:3,parts:[vp8l(2,3,true)]})]));
 assert.equal(result.blend,false);assert.equal(chunks(result.data)[0].body[0],0x10);assert.equal(chunks(result.data)[1].kind,'VP8L');
 assert.deepEqual(parseRasterHeader(result.data,'webp'),{width:2,height:3});
});
test('ALPH and ICCP preserved, EXIF retained only outside static data',()=>{
 const alpha=Buffer.from([0,0,12,34,56,78,255]),icc=Buffer.from('odd'),exif=Buffer.from('Exif\0\0II');
 const source=animation([frame({parts:[chunk('ALPH',alpha),vp8()]})],{flags:0x3a,before:[chunk('ICCP',icc)],after:[chunk('EXIF',exif)]});
 const result=webpDefault(source),parts=chunks(result.data);assert.deepEqual(parts.map(p=>p.kind),['VP8X','ICCP','ALPH','VP8 ']);
 assert.equal(parts[0].body[0],0x30);assert.deepEqual(parts[1].body,icc);assert.deepEqual(parts[2].body,alpha);assert.deepEqual(result.exif,exif);
 assert.deepEqual(parseRasterHeader(result.data,'webp'),{width:2,height:3});
});
test('compressed ALPH preserved',()=>{const alpha=Buffer.from([1,123]);assert.deepEqual(chunks(webpDefault(animation([frame({parts:[chunk('ALPH',alpha),vp8()]})])).data)[1].body,alpha);});
test('unknown outer and inner chunks skipped including odd padding',()=>{
 const result=webpDefault(animation([frame({parts:[chunk('junk',Buffer.from([9])),vp8(),chunk('more')]})],{before:[chunk('junk')],after:[chunk('tail')]}));
 assert.deepEqual(chunks(result.data).map(p=>p.kind),['VP8X','VP8 ']);
});
test('metadata may precede frames',()=>{assert.deepEqual(webpDefault(animation(undefined,{before:[chunk('EXIF',Buffer.from([1]))]})).exif,Buffer.from([1]));});
rejects('non-buffer source',new Uint8Array(12),/32MiB/);
rejects('oversized source',Buffer.alloc(32*1024*1024+1),/32MiB/);
rejects('bad signature',Buffer.alloc(12),/RIFF/);
const highBitSignature=animation();highBitSignature[0]|=0x80;rejects('signature requires exact bytes',highBitSignature,/RIFF/);
rejects('trailing bytes',Buffer.concat([animation(),Buffer.from([0,0])]),/RIFF/);
rejects('missing animation flag',animation(undefined,{flags:0}),/animation flag/);
rejects('animation chunks without VP8X',riff([chunk('ANIM',Buffer.alloc(6)),frame()]),/animation flag/);
rejects('animation flag without frames',riff([extended(),chunk('ANIM',Buffer.alloc(6))]),/Missing/);
rejects('missing ANIM',riff([extended(),frame()]),/precedes ANIM/);
rejects('duplicate ANIM',animation(undefined,{after:[chunk('ANIM',Buffer.alloc(6))]}),/animation header/);
rejects('bad ANIM size',riff([extended(),chunk('ANIM',Buffer.alloc(5)),frame()]),/animation header/);
rejects('duplicate VP8X',animation(undefined,{after:[extended()]}),/extended header/);
rejects('VP8X not first',riff([chunk('junk'),extended(),chunk('ANIM',Buffer.alloc(6)),frame()]),/extended header/);
rejects('wrong VP8X size',riff([chunk('VP8X',Buffer.from([2])),frame()]),/extended header/);
rejects('oversized canvas axis',animation(undefined,{width:16385}),/dimensions/);
rejects('oversized canvas pixels',animation(undefined,{width:16384,height:16384}),/dimensions/);
rejects('oversized frame axis',animation([frame({width:16385})]),/dimensions/);
rejects('oversized frame pixels',animation([frame({width:16384,height:16384})]),/dimensions/);
rejects('frame exceeds canvas',animation([frame({x:10})]),/outside canvas/);
rejects('frame y multiplication checked',animation([frame({y:12})]),/outside canvas/);
rejects('truncated ANMF header',animation([chunk('ANMF',Buffer.alloc(15))]),/frame header/);
rejects('missing bitstream',animation([frame({parts:[]})]),/Missing WebP frame/);
rejects('duplicate bitstream',animation([frame({parts:[vp8(),vp8l()]})]),/Duplicate/);
rejects('duplicate ALPH',animation([frame({parts:[chunk('ALPH',Buffer.alloc(7)),chunk('ALPH',Buffer.alloc(7)),vp8()]})]),/alpha order/);
rejects('ALPH after image',animation([frame({parts:[vp8(),chunk('ALPH',Buffer.alloc(7))]})]),/alpha order/);
rejects('ALPH before lossless',animation([frame({parts:[chunk('ALPH',Buffer.alloc(7)),vp8l()]})]),/lossless header/);
rejects('empty ALPH',animation([frame({parts:[chunk('ALPH'),vp8()]})]),/alpha order/);
rejects('raw alpha length',animation([frame({parts:[chunk('ALPH',Buffer.alloc(6)),vp8()]})]),/alpha length/);
rejects('alpha compression',animation([frame({parts:[chunk('ALPH',Buffer.from([2,0])),vp8()]})]),/alpha compression/);
rejects('empty compressed alpha',animation([frame({parts:[chunk('ALPH',Buffer.from([1])),vp8()]})]),/compressed alpha/);
rejects('lossy dimension mismatch',animation([frame({parts:[vp8(3,3)]})]),/dimensions differ/);
rejects('lossless dimension mismatch',animation([frame({parts:[vp8l(2,2)]})]),/dimensions differ/);
rejects('short VP8',animation([frame({parts:[chunk('VP8 ',Buffer.alloc(9))]})]),/VP8 header/);
rejects('invalid VP8 signature',animation([frame({parts:[chunk('VP8 ',Buffer.alloc(10))]})]),/VP8 header/);
const interframe=vp8();interframe[8]|=1;rejects('VP8 must be keyframe',animation([frame({parts:[interframe]})]),/VP8 header/);
const version=vp8l();version[12]|=0x20;rejects('unsupported VP8L version',animation([frame({parts:[version]})]),/lossless version/);
rejects('nested animation',animation([frame({parts:[vp8(),frame()]})]),/frame subchunk/);
rejects('outer bitstream',animation(undefined,{after:[vp8()]}),/outer WebP/);
rejects('late ICCP',animation(undefined,{after:[chunk('ICCP')]}),/ICC profile/);
rejects('duplicate ICCP',animation(undefined,{before:[chunk('ICCP'),chunk('ICCP')]}),/ICC profile/);
rejects('duplicate EXIF',animation(undefined,{after:[chunk('EXIF'),chunk('EXIF')]}),/EXIF/);
const oversizedChunk=Buffer.alloc(8);oversizedChunk.write('junk');oversizedChunk.writeUInt32LE(0xffffffff,4);
rejects('chunk length overflow',riff([extended(),oversizedChunk]),/Truncated WebP chunk/);
rejects('truncated chunk header',riff([extended(),Buffer.alloc(4)]),/Truncated WebP chunk/);
rejects('missing odd pad',riff([extended(),chunk('junk',Buffer.from([1])).subarray(0,9)]),/padding/);
const badPad=chunk('junk',Buffer.from([1]));badPad[9]=1;rejects('nonzero odd pad',animation(undefined,{after:[badPad]}),/padding/);
rejects('nested chunk bound',animation([frame({parts:[oversizedChunk]})]),/Truncated WebP chunk/);
rejects('later invalid frame still checked',animation([frame(),frame({parts:[]})]),/Missing WebP frame/);
rejects('frame count bound',animation(Array.from({length:4097},()=>frame())),/frame count/);
rejects('chunk count bound',animation(undefined,{after:Array.from({length:100000},()=>chunk('junk'))}),/chunk count/);
console.log('WebP default frame tests passed ('+tested+')');
