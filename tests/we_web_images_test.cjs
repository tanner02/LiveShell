'use strict';
const assert=require('node:assert/strict'),fs=require('node:fs'),os=require('node:os'),path=require('node:path');
const {spawnSync}=require('node:child_process');
const {test}=require('node:test');
const {collectWebImages,parseRasterHeader}=require('../tools/we_web_images.cjs');
function safeName(name){assert.equal(typeof name,'string');assert(!name.startsWith('/')&&!name.includes('\\')&&!name.split('/').some(p=>!p||p==='.'||p==='..'||/[\x00-\x1f:*?"<>|]/.test(p)));return name;}
function chunk(kind,data){const result=Buffer.alloc(data.length+12);result.writeUInt32BE(data.length);result.write(kind,4);data.copy(result,8);let crc=0xffffffff;for(const byte of result.subarray(4,-4)){crc^=byte;for(let i=0;i<8;i++)crc=crc&1?(crc>>>1)^0xedb88320:crc>>>1;}result.writeUInt32BE((crc^0xffffffff)>>>0,result.length-4);return result;}
function png(width=4,height=2,extra=[]){const ihdr=Buffer.alloc(13);ihdr.writeUInt32BE(width);ihdr.writeUInt32BE(height,4);ihdr[8]=8;ihdr[9]=6;return Buffer.concat([Buffer.from([137,80,78,71,13,10,26,10]),chunk('IHDR',ihdr),...extra,chunk('IDAT',Buffer.from([0])),chunk('IEND',Buffer.alloc(0))]);}
function jpeg(width=4,height=2){const data=Buffer.from([255,216,255,224,0,4,0,0,255,192,0,11,8,0,0,0,0,1,1,0x11,0,255,217]);data.writeUInt16BE(height,13);data.writeUInt16BE(width,15);return data;}
function bmp(width=4,height=2,core=false){const data=Buffer.alloc(core?26:54);data.write('BM');data.writeUInt32LE(core?12:40,14);if(core){data.writeUInt16LE(width,18);data.writeUInt16LE(height,20);}else{data.writeInt32LE(width,18);data.writeInt32LE(height,22);}return data;}
function tga(width=4,height=2){const data=Buffer.alloc(18);data[2]=2;data.writeUInt16LE(width,12);data.writeUInt16LE(height,14);data[16]=32;return data;}
function webpChunk(kind,data){const result=Buffer.alloc(8+data.length+(data.length&1));result.write(kind);result.writeUInt32LE(data.length,4);data.copy(result,8);return result;}
function webp(width=4,height=2,{lossless=false,extended=false,animated=false,extra=[]}={}){
 const header=Buffer.alloc(12);header.write('RIFF');header.write('WEBP',8);const parts=[];
 if(extended||animated){const ex=Buffer.alloc(10);ex[0]=animated?2:0;ex.writeUIntLE(width-1,4,3);ex.writeUIntLE(height-1,7,3);parts.push(webpChunk('VP8X',ex));}
 if(lossless){const data=Buffer.alloc(5);data[0]=0x2f;data.writeUInt32LE(((height-1)<<14)|(width-1),1);parts.push(webpChunk('VP8L',data));}
 else{const data=Buffer.alloc(10);Buffer.from([157,1,42]).copy(data,3);data.writeUInt16LE(width,6);data.writeUInt16LE(height,8);parts.push(webpChunk('VP8 ',data));}
 parts.push(...extra);const result=Buffer.concat([header,...parts]);result.writeUInt32LE(result.length-8,4);return result;
}
function fixture(t){
 const base=fs.mkdtempSync(path.join(os.tmpdir(),'we-web-images-test-')),folder=path.join(base,'project'),scratchRoot=path.join(base,'scratch');fs.mkdirSync(folder);fs.mkdirSync(scratchRoot);const warnings=[],reads=[],calls=[];
 t.after(()=>{const resolved=path.resolve(base);assert(resolved.startsWith(path.resolve(os.tmpdir())+path.sep));fs.rmSync(resolved,{recursive:true,force:true});});
 const io={payload:[],assets:[],safeName,warn(message){warnings.push(message);},read(name,max){reads.push({name,max});const file=path.join(folder,...name.split('/'));assert(fs.statSync(file).size<=max);return fs.readFileSync(file);}};
 const options={scratchRoot,decode(request){calls.push(request);assert(fs.statSync(request.scratch).isDirectory());return Buffer.alloc(request.width*request.height*4,127);}};
 function write(name,data){const file=path.join(folder,...name.split('/'));fs.mkdirSync(path.dirname(file),{recursive:true});fs.writeFileSync(file,data);return file;}
 return {base,folder,scratchRoot,io,options,warnings,reads,calls,write,run(){return collectWebImages(folder,io,options);}};
}
test('raster headers report natural dimensions for every supported decoder',()=>{
 for(const [format,buffer] of [['png',png(7,9)],['mjpeg',jpeg(7,9)],['bmp',bmp(7,-9)],['bmp',bmp(7,9,true)],['targa',tga(7,9)],['webp',webp(7,9)],['webp',webp(7,9,{lossless:true})],['webp',webp(7,9,{extended:true})]])assert.deepEqual(parseRasterHeader(buffer,format),{width:7,height:9});
});
test('headers reject truncation, oversized surfaces, format mismatch, and animation',()=>{
 for(const [format,buffer] of [['png',png().subarray(0,34)],['mjpeg',jpeg().subarray(0,17)],['bmp',bmp().subarray(0,30)],['targa',tga().subarray(0,17)],['webp',webp().subarray(0,23)],['png',jpeg()],['png',png(16385,1)],['png',png(8193,8193)],['bmp',bmp(0,2)],['targa',tga(0,2)],['webp',webp(16385,1,{extended:true})]])assert.throws(()=>parseRasterHeader(buffer,format));
 assert.throws(()=>parseRasterHeader(png(4,2,[chunk('acTL',Buffer.alloc(8))]),'png'),/Animated PNG\/APNG/);
 assert.throws(()=>parseRasterHeader(png(4,2,[chunk('fcTL',Buffer.alloc(26))]),'png'),/Animated PNG\/APNG/);
 assert.throws(()=>parseRasterHeader(webp(4,2,{animated:true}),'webp'),/Animated WebP/);
 assert.throws(()=>parseRasterHeader(webp(4,2,{extra:[webpChunk('ANMF',Buffer.alloc(0))]}),'webp'),/Animated WebP/);
 const bad=webp(4,2,{extended:true});bad.writeUIntLE(5,24,3);assert.throws(()=>parseRasterHeader(bad,'webp'),/dimensions differ/);
});
test('recursive discovery bundles dynamic filenames deterministically without executing scripts',t=>{
 const f=fixture(t);f.write('z/deep/unused.JPG',jpeg(5,3));f.write('b.bmp',bmp());f.write('a.png',png());f.write('z/picture.webp',webp());f.write('tex.tga',tga());f.write('project.js','throw Error("project scripts must never execute")');f.write('no.gif','GIF89a');f.write('v.svg','<svg/>');
 const result=f.run();assert.deepEqual(result.map(r=>r.name),['a.png','b.bmp','tex.tga','z/deep/unused.JPG','z/picture.webp']);assert.deepEqual(result[3],{name:'z/deep/unused.JPG',asset:'webimage/z/deep/unused.JPG',width:5,height:3});
 assert.deepEqual(f.calls.map(c=>c.format),['png','bmp','targa','mjpeg','webp']);assert(f.reads.every(r=>r.max===32*1024*1024));assert.deepEqual(f.reads.map(r=>r.name),['a.png','b.bmp','no.gif','tex.tga','v.svg','z/deep/unused.JPG','z/picture.webp']);
 assert(f.warnings.some(w=>w.includes('no.gif'))&&f.warnings.some(w=>w.includes('v.svg')));assert.deepEqual(fs.readdirSync(f.scratchRoot),[]);
});
test('static SVG class styles, circle strokes, and paths reach the offline decoder',t=>{
 const f=fixture(t);
 f.write('images/mask.SVG',`<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 20.7 16.2">
   <defs><style>.line,.outline { fill:none;stroke:#241f20;stroke-width:2px;stroke-dasharray:3 2; }</style></defs>
   <title>Metadata &amp; description</title><g id="layer"><circle class="line" cx="9" cy="8" r="6"/>
   <path d="M2,4 C2,4 6,4 8,6 L2,6 Z"/></g></svg>`);
 assert.deepEqual(f.run(),[{name:'images/mask.SVG',asset:'webimage/images/mask.SVG',width:21,height:16}]);
 assert.deepEqual(f.io.assets,[{name:'webimage/images/mask.SVG',offset:0,length:21*16*4,width:21,height:16,role:'color'}]);
 assert.deepEqual(f.warnings,[]);
 const request=f.calls[0];assert.equal(request.format,'svg');
 assert.match(request.data.toString(),/\.line,\.outline\{fill:none;stroke:#241f20;stroke-width:2px;stroke-dasharray:3 2;\}/);
 assert.doesNotMatch(request.data.toString(),/title|id="layer"/);
});
test('unsupported SVG markup and external resources never reach the decoder',t=>{
 const f=fixture(t),root=body=>`<svg viewBox="0 0 20 16">${body}</svg>`;
 const specimens=[
  '<!DOCTYPE svg [<!ENTITY data SYSTEM "file:///private.svg">]>'+root('<title>&data;</title>'),
  '<?xml-stylesheet href="external.css"?>'+root(''),
  root('<script>throw Error("no")</script>'),
  root('<path d="M0 0" onload="alert(1)"/>'),
  root('<image href="file:///private.png"/>'),
  root('<use href="#shape"/>'),
  root('<path d="M0 0" fill="url(https://example.org/paint.svg#p)"/>'),
  root('<style>@import "external.css";</style>'),
  root('<style>.path{stroke:u\\72l(x)}</style>'),
  root('<path d="M0 0" style="fill:black"/>'),
  root('<path d="M0 0" fill="&customPaint;"/>'),
  root('<g xmlns="https://example.org/namespace"/>'),
  root('<g><circle r="2"/></path>'),
  root('<circle r="1e99"/>'),
  '<svg viewBox="0 0 20000 16000"/>',
  Buffer.alloc(256*1024+1,65)
 ];
 for(const [i,source] of specimens.entries())f.write(`unsupported-${i}.svg`,source);
 f.write('valid.png',png());assert.deepEqual(f.run().map(r=>r.name),['valid.png']);
 assert.deepEqual(f.calls.map(call=>call.format),['png']);
 assert.equal(f.warnings.length,specimens.length);
 assert(f.warnings.every(warning=>warning.startsWith('Skipped web image unsupported-')));
});
test('FFmpeg SVG rasterization returns straight RGBA with transparent mask coverage',t=>{
 const f=fixture(t);
 f.write('mask.svg',`<svg width="16" height="12" viewBox="0 0 16 12">
  <path d="M2 2H6V8H2Z" fill="#ff0000" fill-opacity=".5"/>
  <defs><style>.ring{fill:none;stroke:black;stroke-width:1;stroke-dasharray:3 2;}</style></defs>
  <circle class="ring" cx="11" cy="6" r="4"/></svg>`);
 delete f.options.decode;
 const decoders=spawnSync('wsl.exe',['--exec','ffmpeg','-hide_banner','-decoders'],{encoding:'utf8',timeout:10000,windowsHide:true});
 if(decoders.status!==0||!/\blibrsvg\b/.test(decoders.stdout)){
  assert.deepEqual(f.run(),[]);assert.match(f.warnings[0],/librsvg decoder unavailable/);return;
 }
 assert.deepEqual(f.run(),[{name:'mask.svg',asset:'webimage/mask.svg',width:16,height:12}]);
 const pixels=f.io.payload[0],pixel=(x,y)=>[...pixels.subarray((y*16+x)*4,(y*16+x)*4+4)];
 assert.deepEqual(pixel(0,0),[0,0,0,0]);
 assert.deepEqual(pixel(3,3),[255,0,0,128]);
 assert.deepEqual(pixel(11,6),[0,0,0,0]);
 let coverage=0;
 for(let y=0;y<12;y++)for(let x=6;x<16;x++)if(pixel(x,y)[3]>0)coverage++;
 assert(coverage>10,'dashed ring is visible');
 assert.deepEqual(f.warnings,[]);
});
test('PNG default remains usable independently of broken animation metadata',t=>{
 const f=fixture(t);f.write('broken.png',Buffer.from('wrong'));f.write('anim.png',png(4,2,[chunk('acTL',Buffer.alloc(8))]));f.write('anim.webp',webp(4,2,{animated:true}));f.write('good.png',png());
 assert.equal(f.run().length,2);assert.equal(f.calls.length,2);assert.equal(f.warnings.length,3);assert(f.warnings.some(w=>w.includes('apng-default-image'))&&f.warnings.some(w=>w.includes('anim.webp')));
 assert(!f.calls[0].data.includes(Buffer.from('acTL')));
});
test('partial GIF geometry reaches the decoder without changing natural dimensions',t=>{
 const f=fixture(t),data=Buffer.from('47494638396102000200800000000000ffffff2c01000100010001000002024401003b','hex');
 f.write('partial.gif',data);f.write('poster.apng',png());const result=f.run();
 assert.deepEqual(result.map(r=>[r.name,r.width,r.height]),[['partial.gif',2,2],['poster.apng',4,2]]);
 const request=f.calls[0];assert.equal(request.format,'gif');assert.equal(request.width,2);assert.equal(request.height,2);
 assert.deepEqual([request.frame.width,request.frame.height,request.frame.frameWidth,request.frame.frameHeight,request.frame.x,request.frame.y],[2,2,1,1,1,1]);
 assert.equal(request.data.readUInt16LE(6),1);assert.equal(request.data.readUInt16LE(8),1);assert(f.warnings.some(w=>w.includes('gif-first-frame')));
 assert.deepEqual(fs.readdirSync(f.scratchRoot),[]);
});
test('literal URL-significant characters remain canonical filesystem names',t=>{
 const f=fixture(t);f.write('nested/pic%23#name.png',png());const result=f.run();assert.equal(result[0].name,'nested/pic%23#name.png');assert.equal(f.reads[0].name,'nested/pic%23#name.png');assert.equal(result[0].asset,'webimage/nested/pic%23#name.png');
});
test('native asset path cap counts UTF-8 bytes rather than characters',t=>{
 const f=fixture(t),segments=Array(4).fill('界'.repeat(90)).join('/');f.write(segments+'/a.png',png());assert.throws(()=>f.run(),/name exceeds native limit/);assert.equal(f.calls.length,0);assert.deepEqual(f.io.assets,[]);
});
test('asset offsets include prior buffers; resources retain natural dimensions',t=>{
 const f=fixture(t);const prior=Buffer.alloc(12);f.io.payload.push(prior);f.io.assets.push({name:'earlier',offset:0,length:12,width:3,height:1,role:'color'});f.write('big.png',png(4096,1024));f.write('small.png',png(3,2));
 const result=f.run();assert.deepEqual(result[0],{name:'big.png',asset:'webimage/big.png',width:4096,height:1024});assert.deepEqual(f.io.assets[1],{name:'webimage/big.png',offset:12,length:2048*512*4,width:2048,height:512,role:'color'});assert.equal(f.io.assets[2].offset,12+2048*512*4);assert.equal(f.calls[0].sourceWidth,4096);assert.equal(f.calls[0].sourceHeight,1024);assert.equal(f.io.payload[0],prior);
});
test('all images receive the same aggregate scale instead of dropping resources',t=>{
 const f=fixture(t);f.write('1.png',png(2048,2048));f.write('2.png',png(2048,2048));f.write('3.png',png(2048,1024));const result=f.run();assert.equal(result.length,3);assert.equal(f.calls.length,3);
 assert.equal(f.calls[0].width,f.calls[1].width);assert.equal(f.calls[0].width,f.calls[2].width);assert(Math.abs(f.calls[0].height/2-f.calls[2].height)<=1);assert(f.io.payload.reduce((n,b)=>n+b.length,0)<=24*1024*1024);assert(f.warnings.some(w=>w.includes('uniformly downscaled')));
});
test('native aggregate budget includes previously allocated assets',t=>{
 const f=fixture(t);const bytes=23*1024*1024;f.io.payload.push(Buffer.alloc(bytes));f.io.assets.push({name:'existing',length:bytes});f.write('big.png',png(2048,2048));assert.equal(f.run().length,1);assert(f.io.assets[1].length<=1024*1024);assert(f.warnings.some(w=>w.includes('uniformly downscaled')));
});
test('empty/unsupported projects need no scratch or decoder',t=>{
 const f=fixture(t);f.write('art.gif','GIF89a');f.options.decode=()=>{throw Error('unexpected decode');};f.options.scratchRoot=path.join(f.folder,'disallowed-scratch');assert.deepEqual(f.run(),[]);assert.equal(fs.existsSync(f.options.scratchRoot),false);
});
test('read or decode errors roll back prior buffers/assets and clean only owned scratch',t=>{
 const f=fixture(t);f.write('a.png',png());f.write('b.png',png());const prior=Buffer.alloc(4),asset={name:'prior',length:4};f.io.payload.push(prior);f.io.assets.push(asset);fs.writeFileSync(path.join(f.scratchRoot,'keep.txt'),'retain');let count=0;
 f.options.decode=request=>{fs.writeFileSync(path.join(request.scratch,'owned'),'temp');fs.mkdirSync(path.join(request.scratch,'sub'),{recursive:true});fs.writeFileSync(path.join(request.scratch,'sub','nested'),'temp');if(++count===2)throw Error('decoder failed');return Buffer.alloc(request.width*request.height*4);};
 assert.throws(()=>f.run(),/decoder failed/);assert.deepEqual(f.io.payload,[prior]);assert.deepEqual(f.io.assets,[asset]);assert.deepEqual(fs.readdirSync(f.scratchRoot),['keep.txt']);assert.equal(fs.readFileSync(path.join(f.folder,'a.png')).length,png().length);
 f.io.read=()=>{throw Error('source budget');};assert.throws(()=>f.run(),/source budget/);assert.deepEqual(f.io.payload,[prior]);assert.deepEqual(f.io.assets,[asset]);
});
test('decoder output must be exact RGBA8 and failed imports leave no scratch',t=>{
 const f=fixture(t);f.write('a.png',png());f.options.decode=()=>Buffer.alloc(3);assert.throws(()=>f.run(),/byte count mismatch/);assert.deepEqual(f.io.assets,[]);assert.deepEqual(f.io.payload,[]);assert.deepEqual(fs.readdirSync(f.scratchRoot),[]);
});
test('project links/junctions are skipped and outside resources never reach read',t=>{
 const f=fixture(t),outside=path.join(f.base,'outside');fs.mkdirSync(outside);fs.writeFileSync(path.join(outside,'outside.png'),png());f.write('good.png',png());
 try{fs.symlinkSync(outside,path.join(f.folder,'linked'),process.platform==='win32'?'junction':'dir');}catch(error){if(error.code==='EPERM'){t.skip('symlink creation not permitted');return;}throw error;}
 assert.equal(f.run().length,1);assert.deepEqual(f.reads.map(r=>r.name),['good.png']);assert(f.warnings.some(w=>w.includes('symbolic link/junction')));
 assert.throws(()=>collectWebImages(path.join(f.folder,'linked'),f.io,f.options),/root cannot be a symbolic link/);
});
test('scratch cannot mutate source directly or through a directory link',t=>{
 const f=fixture(t);f.write('a.png',png());f.options.scratchRoot=path.join(f.folder,'new-scratch');assert.throws(()=>f.run(),/outside project root/);assert.equal(fs.existsSync(f.options.scratchRoot),false);
 const link=path.join(f.base,'scratch-link');try{fs.symlinkSync(f.folder,link,process.platform==='win32'?'junction':'dir');}catch(error){if(error.code==='EPERM'){t.skip('symlink creation not permitted');return;}throw error;}
 f.options.scratchRoot=path.join(link,'also-new');assert.throws(()=>f.run(),/outside project root/);assert.equal(fs.existsSync(path.join(f.folder,'also-new')),false);
});
test('case collisions reject ambiguous resource paths on a case-sensitive filesystem',t=>{
 const f=fixture(t);f.write('a.png',png());f.write('A.PNG',png());if(fs.readdirSync(f.folder).length!==2){t.skip('case-insensitive filesystem');return;}assert.throws(()=>f.run(),/Case-colliding/);assert.equal(f.reads.length,0);
});
test('existing asset name collisions and native count limits fail transactionally',t=>{
 const f=fixture(t);f.write('a.png',png());f.io.assets.push({name:'WEBIMAGE/A.PNG',length:0});assert.throws(()=>f.run(),/Duplicate image asset/);assert.equal(f.io.assets.length,1);assert.deepEqual(f.io.payload,[]);
 f.io.assets.length=0;for(let i=0;i<1024;i++)f.io.assets.push({name:'existing-'+i,length:0});assert.throws(()=>f.run(),/asset count exceeds 1024/);assert.equal(f.io.assets.length,1024);
});
test('image and directory traversal bounds reject oversized discovery',t=>{
 const f=fixture(t);for(let i=0;i<1025;i++)f.write('images/'+i+'.png',png());assert.throws(()=>f.run(),/image count exceeds 1024/);assert.equal(f.reads.length,0);
});
test('directory nesting stops at depth 32',t=>{
 const f=fixture(t);f.write(Array(33).fill('d').join('/')+'/image.png',png());assert.throws(()=>f.run(),/depth exceeds 32/);assert.equal(f.reads.length,0);
});
test('total discovery entries are bounded even without supported image files',t=>{
 const f=fixture(t);for(let i=0;i<10001;i++)f.write(i+'.txt','');assert.throws(()=>f.run(),/exceeds 10000 entries/);assert.equal(f.reads.length,0);
});
test('source file bounds are enforced even when custom IO neglects them',t=>{
 const f=fixture(t);f.write('a.png',png());f.io.read=()=>Buffer.alloc(32*1024*1024+1);assert.throws(()=>f.run(),/Source image exceeds 32MiB/);assert.equal(f.calls.length,0);assert.deepEqual(f.io.assets,[]);
});
function tiffOrientation(value,little=true){const data=Buffer.alloc(26);data.write(little?'II':'MM');const w16=(n,at)=>little?data.writeUInt16LE(n,at):data.writeUInt16BE(n,at);const w32=(n,at)=>little?data.writeUInt32LE(n,at):data.writeUInt32BE(n,at);w16(42,2);w32(8,4);w16(1,8);w16(0x112,10);w16(3,12);w32(1,14);w16(value,18);return data;}
test('orientation metadata is reflected in natural dimensions before decoder sizing',()=>{
 for(const little of [false,true])for(let value=1;value<=8;value++){
  const exif=Buffer.concat([Buffer.from('Exif\0\0'),tiffOrientation(value,little)]),segment=Buffer.alloc(4);segment[0]=255;segment[1]=0xe1;segment.writeUInt16BE(exif.length+2,2);
  const encoded=jpeg(7,9),orientedJpeg=Buffer.concat([encoded.subarray(0,2),segment,exif,encoded.subarray(2)]);
  const expected=value===1?{width:7,height:9}:{width:value>=5?9:7,height:value>=5?7:9,orientation:value};
  assert.deepEqual(parseRasterHeader(orientedJpeg,'mjpeg'),expected);
  assert.deepEqual(parseRasterHeader(png(7,9,[chunk('eXIf',tiffOrientation(value,little))]),'png'),expected);
  const encodedWebp=webp(7,9,{extended:true,extra:[webpChunk('EXIF',exif)]});encodedWebp[20]|=8;
  assert.deepEqual(parseRasterHeader(encodedWebp,'webp'),expected);
 }
 const malformed=tiffOrientation(6);malformed.writeUInt32LE(0xffffffff,4);
 assert.deepEqual(parseRasterHeader(png(7,9,[chunk('eXIf',malformed)]),'png'),{width:7,height:9});
});
test('oriented source dimensions and explicit transform reach the decoder',t=>{
 const f=fixture(t);f.write('portrait.png',png(4,2,[chunk('eXIf',tiffOrientation(6))]));
 const resources=f.run();assert.equal(resources[0].width,2);assert.equal(resources[0].height,4);
 assert.equal(f.calls[0].orientation,6);assert.equal(f.calls[0].width,2);assert.equal(f.calls[0].height,4);
});
