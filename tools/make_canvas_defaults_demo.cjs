'use strict';
// Wholly authored animation fixtures. Only this tool's destination is written.
const fs=require('node:fs'),path=require('node:path'),zlib=require('node:zlib'),assert=require('node:assert/strict');
const {spawnSync}=require('node:child_process');
const {importProject}=require('./import_we.cjs');
const destination=path.resolve(process.argv[2]||path.join(__dirname,'../work/canvas-defaults-demo'));
const root=path.join(destination,'source'),blue=[0,0,255,255],red=[255,0,0,255];
for(const name of ['images','pages','scripts'])fs.mkdirSync(path.join(root,name),{recursive:true});
function pngChunk(type,data){const kind=Buffer.from(type),body=Buffer.concat([kind,data]);let crc=0xffffffff;
 for(const byte of body){crc^=byte;for(let i=0;i<8;i++)crc=crc&1?(crc>>>1)^0xedb88320:crc>>>1;}
 const prefix=Buffer.alloc(4),suffix=Buffer.alloc(4);prefix.writeUInt32BE(data.length);suffix.writeUInt32BE((crc^0xffffffff)>>>0);return Buffer.concat([prefix,body,suffix]);}
function pngHeader(width,height){const h=Buffer.alloc(13);h.writeUInt32BE(width);h.writeUInt32BE(height,4);h[8]=8;h[9]=6;return pngChunk('IHDR',h);}
function imageData(width,height,pixel){const rows=Buffer.alloc((width*4+1)*height);for(let y=0;y<height;y++)for(let x=0;x<width;x++)Buffer.from(typeof pixel==='function'?pixel(x,y):pixel).copy(rows,y*(width*4+1)+1+x*4);return zlib.deflateSync(rows);}
const pngSignature=Buffer.from([137,80,78,71,13,10,26,10]);
function png(width,height,pixel,exif){return Buffer.concat([pngSignature,pngHeader(width,height),...(exif?[pngChunk('eXIf',exif)]:[]),pngChunk('IDAT',imageData(width,height,pixel)),pngChunk('IEND',Buffer.alloc(0))]);}
function apng(posterSeparate,partialAnimation=false){const parts=[pngSignature,pngHeader(4,2)],actl=Buffer.alloc(8);actl.writeUInt32BE(2);parts.push(pngChunk('acTL',actl));let seq=0;
 function control(width=4,x=0){const c=Buffer.alloc(26);c.writeUInt32BE(seq++);c.writeUInt32BE(width,4);c.writeUInt32BE(2,8);c.writeUInt32BE(x,12);c.writeUInt16BE(1,20);c.writeUInt16BE(10,22);return pngChunk('fcTL',c);}
 function frame(pixel,width=4){const sequence=Buffer.alloc(4);sequence.writeUInt32BE(seq++);return pngChunk('fdAT',Buffer.concat([sequence,imageData(width,2,pixel)]));}
 // Partial first animation is valid only after the separate, full-IHDR default IDAT.
 if(posterSeparate){parts.push(pngChunk('IDAT',imageData(4,2,blue)),control(partialAnimation?2:4,partialAnimation?2:0),frame(red,partialAnimation?2:4),control(),frame(red));}
 else parts.push(control(),pngChunk('IDAT',imageData(4,2,blue)),control(),frame(red));
 parts.push(pngChunk('IEND',Buffer.alloc(0)));return Buffer.concat(parts);}
function gif(partial=false,transparent=false,logicalWidth=4){const header=Buffer.from('GIF89a'),screen=Buffer.from([0,0,2,0,0x81,1,0]),palette=Buffer.from([...blue.slice(0,3),...red.slice(0,3),0,0,0,255,255,255]);screen.writeUInt16LE(logicalWidth);
 function frame(indices,width=4,x=0,alpha=false){const codes=[];for(const index of indices)codes.push(4,index);codes.push(5);const bits=Buffer.alloc(Math.ceil(codes.length*3/8));let at=0;for(const code of codes){for(let bit=0;bit<3;bit++,at++)bits[at>>3]|=((code>>bit)&1)<<(at&7);}
  const descriptor=Buffer.from([0x2c,0,0,0,0,0,0,2,0,0]);descriptor.writeUInt16LE(x,1);descriptor.writeUInt16LE(width,5);
  return Buffer.concat([Buffer.from([0x21,0xf9,4,alpha?1:0,10,0,2,0]),descriptor,Buffer.from([2,bits.length]),bits,Buffer.from([0])]);}
 const first=partial?frame(transparent?[2,0,0,2]:[0,0,0,0],2,logicalWidth-2,transparent):frame(Array(8).fill(0));
 const later=logicalWidth>4?frame(Array(4).fill(1),2,logicalWidth-2):frame(Array(8).fill(1));
 return Buffer.concat([header,screen,palette,Buffer.from([0x21,0xff,11]),Buffer.from('NETSCAPE2.0'),Buffer.from([3,1,0,0,0]),first,later,Buffer.from([0x3b])]);}
function riffChunk(type,data){const h=Buffer.alloc(8);h.write(type);h.writeUInt32LE(data.length,4);return Buffer.concat([h,data,...(data.length&1?[Buffer.alloc(1)]:[])]);}
function webp(width,height,frames,exif){const vp8x=Buffer.alloc(10);vp8x[0]=0x12|(exif?8:0);vp8x.writeUIntLE(width-1,4,3);vp8x.writeUIntLE(height-1,7,3);
 const anim=Buffer.from([0x11,0x22,0x33,0xff,0,0]); // Deliberately opaque ANIM background; Canvas backing must stay transparent.
 const parts=[riffChunk('VP8X',vp8x),riffChunk('ANIM',anim)];for(const f of frames){const h=Buffer.alloc(16);h.writeUIntLE(f.x/2,0,3);h.writeUIntLE(f.y/2,3,3);h.writeUIntLE(f.width-1,6,3);h.writeUIntLE(f.height-1,9,3);h.writeUIntLE(100,12,3);h[15]=2;parts.push(riffChunk('ANMF',Buffer.concat([h,f.data])));}
 if(exif)parts.push(riffChunk('EXIF',exif));const body=Buffer.concat([Buffer.from('WEBP'),...parts]),h=Buffer.alloc(8);h.write('RIFF');h.writeUInt32LE(body.length,4);return Buffer.concat([h,body]);}
function toWsl(file){const p=path.resolve(file);assert.match(p,/^[a-z]:/i);return '/mnt/'+p[0].toLowerCase()+p.slice(2).replace(/\\/g,'/');}
const scratch=fs.mkdtempSync(path.join(destination,'authored-codecs-'));
function lossless(width,height,pixel,label){const input=path.join(scratch,label+'.png'),output=path.join(scratch,label+'.webp');fs.writeFileSync(input,png(width,height,pixel));
 const args=['-v','error','-nostdin','-y','-max_alloc','268435456','-threads','1','-filter_threads','1','-protocol_whitelist','file,pipe','-f','image2pipe','-c:v','png','-i',toWsl(input),'-frames:v','1','-c:v','libwebp','-lossless','1','-compression_level','6','-pix_fmt','bgra',toWsl(output)];
 const result=spawnSync('wsl.exe',['--exec','ffmpeg',...args],{encoding:'utf8',timeout:60000,maxBuffer:1024*1024,windowsHide:true});assert.equal(result.status,0,'Authored WebP encode: '+String(result.stderr||result.error?.message));
 const bytes=fs.readFileSync(output),chunks=[];assert.equal(bytes.toString('ascii',8,12),'WEBP');for(let at=12;at<bytes.length;){const n=bytes.readUInt32LE(at+4),kind=bytes.toString('ascii',at,at+4);if(kind==='VP8L')chunks.push(bytes.subarray(at,at+8+n+(n&1)));at+=8+n+(n&1);}assert.equal(chunks.length,1,'Expected exactly one lossless frame');return chunks[0];}
try{
 const b=lossless(4,2,blue,'blue'),r=lossless(4,2,red,'red'),a=lossless(2,2,[0,0,255,128],'alpha-blue'),b2=lossless(2,2,blue,'blue-two');
 const full=(data)=>({x:0,y:0,width:4,height:2,data}),partial={x:2,y:0,width:2,height:2,data:a};
 const exif=Buffer.alloc(26);exif.write('II');exif.writeUInt16LE(42,2);exif.writeUInt32LE(8,4);exif.writeUInt16LE(1,8);exif.writeUInt16LE(0x112,10);exif.writeUInt16LE(3,12);exif.writeUInt32LE(1,14);exif.writeUInt16LE(6,18);
 const sources={'first-blue.gif':gif(),'partial-blue.gif':gif(true),'partial-transparent.gif':gif(true,true),'poster-blue.apng':apng(true),'poster-blue-partial-animation.apng':apng(true,true),'default-blue.apng':apng(false),'first-blue.webp':webp(4,2,[full(b),full(r)]),'partial-alpha.webp':webp(4,2,[partial,full(r)]),'partial-alpha-exif6.webp':webp(4,2,[partial,full(r)],exif)};
 const largePartial={x:4094,y:0,width:2,height:2,data:b2};
 sources['large-partial-blue.gif']=gif(true,false,4096);
 sources['large-partial-blue.webp']=webp(4096,2,[largePartial,full(r)]);
 sources['large-partial-blue-exif6.webp']=webp(4096,2,[largePartial,full(r)],exif);
 // References author every logical pixel independently of GIF/WebP frame composition.
 const referencePixel=x=>x>=4094?blue:[0,0,0,0];
 sources['large-reference.png']=png(4096,2,referencePixel);
 sources['large-reference-exif6.png']=png(4096,2,referencePixel,exif);
 for(const [name,data] of Object.entries(sources))fs.writeFileSync(path.join(root,'images',name),data);
}finally{fs.rmSync(scratch,{recursive:true,force:false});}
fs.writeFileSync(path.join(root,'project.json'),JSON.stringify({title:'Authored Canvas image defaults',type:'web',file:'pages/main.html',general:{properties:{}}},null,2));
fs.writeFileSync(path.join(root,'pages/main.html'),'<!doctype html><canvas id="c" width="320" height="180"></canvas><img id="gif" src="../images/first-blue.gif"><img id="apng" src="../images/poster-blue.apng"><img id="webp" src="../images/first-blue.webp"><script src="../scripts/main.js"></script>');
fs.writeFileSync(path.join(root,'scripts/main.js'),`
var canvas=document.getElementById('c'),ctx=canvas.getContext('2d'),images=[document.getElementById('gif'),document.getElementById('apng'),document.getElementById('webp')];
ctx.imageSmoothingEnabled=false;
onload=()=>{for(var i=0;i<images.length;i++)if(images[i].naturalWidth!==4||images[i].naturalHeight!==2)throw Error('Canvas default natural dimensions');requestAnimationFrame(paint);};
function paint(time){ctx.drawImage(images[0],0,0,106,180);ctx.drawImage(images[1],106,0,107,180);ctx.drawImage(images[2],213,0,107,180);if(time>0){ctx.fillStyle='#ffb627';ctx.fillRect(147+110*Math.sin(time/600),70,25,35);}requestAnimationFrame(paint);}
`);
const imported=importProject(root,{scratchRoot:destination});assert.equal(imported.manifest.version,9);assert.equal(imported.manifest.web.entry,'pages/main.html');
assert.equal(imported.manifest.web.images.length,14,'Every authored default/reference must be imported');assert.equal(imported.manifest.assets.length,14,'Expected fourteen decoded image assets');
const payload=12+imported.bundle.readUInt32LE(8);let checkedPixels=0,opaqueBluePixels=0,partialPixels=0,transparentPixels=0;
function verify(name,width,height,pixel,tolerance=0){const resource=imported.manifest.web.images.find(image=>image.name==='images/'+name);assert(resource,name+' resource');assert.equal(resource.width,width,name+' natural width');assert.equal(resource.height,height,name+' natural height');
 const asset=imported.manifest.assets.find(item=>item.name===resource.asset);assert(asset,name+' asset');assert.equal(asset.width,width,name+' backing width');assert.equal(asset.height,height,name+' backing height');assert.equal(asset.length,width*height*4);
 const actual=imported.bundle.subarray(payload+asset.offset,payload+asset.offset+asset.length);for(let y=0;y<height;y++)for(let x=0;x<width;x++){const expected=pixel(x,y),at=(y*width+x)*4;for(let c=0;c<4;c++)assert(Math.abs(actual[at+c]-expected[c])<=(expected[3]===0||c===3?0:tolerance),name+' pixel '+x+','+y+' channel '+c+': expected '+expected[c]+', got '+actual[at+c]);checkedPixels++;if(expected[3]===0)transparentPixels++;else if(expected[3]===128)partialPixels++;else opaqueBluePixels++;}}
for(const name of ['first-blue.gif','poster-blue.apng','poster-blue-partial-animation.apng','default-blue.apng','first-blue.webp'])verify(name,4,2,()=>blue);
verify('partial-blue.gif',4,2,x=>x>=2?blue:[0,0,0,0]);
verify('partial-transparent.gif',4,2,(x,y)=>x>=2&&x-2!==y?blue:[0,0,0,0]);
verify('partial-alpha.webp',4,2,x=>x>=2?[0,0,255,128]:[0,0,0,0]);
verify('partial-alpha-exif6.webp',2,4,(x,y)=>y>=2?[0,0,255,128]:[0,0,0,0],1);
function backing(name,naturalWidth,naturalHeight,width,height){const resource=imported.manifest.web.images.find(image=>image.name==='images/'+name);assert(resource,name+' resource');assert.equal(resource.width,naturalWidth,name+' natural width');assert.equal(resource.height,naturalHeight,name+' natural height');const asset=imported.manifest.assets.find(item=>item.name===resource.asset);assert(asset,name+' asset');assert.equal(asset.width,width,name+' backing width');assert.equal(asset.height,height,name+' backing height');assert.equal(asset.length,width*height*4);return imported.bundle.subarray(payload+asset.offset,payload+asset.offset+asset.length);}
const resizeChecks=[];
for(const [name,reference,rotated] of [['large-partial-blue.gif','large-reference.png',false],['large-partial-blue.webp','large-reference.png',false],['large-partial-blue-exif6.webp','large-reference-exif6.png',true]]){
 const naturalWidth=rotated?2:4096,naturalHeight=rotated?4096:2,width=rotated?1:2048,height=rotated?2048:1;
 const actual=backing(name,naturalWidth,naturalHeight,width,height),expected=backing(reference,naturalWidth,naturalHeight,width,height);assert(actual.equals(expected),name+' resized RGBA must exactly equal independently authored PNG reference');
 let alphaEdgePixels=0,transparent=0;for(let at=0;at<expected.length;at+=4){if(expected[at+3]===0){assert.equal(expected[at],0);assert.equal(expected[at+1],0);assert.equal(expected[at+2],0);transparent++;}else{assert.equal(expected[at],0,'No red fringe');assert.equal(expected[at+1],0,'No green fringe');assert.equal(expected[at+2],255,'Premultiplied resize preserves blue');if(expected[at+3]<255)alphaEdgePixels++;}}
 assert(alphaEdgePixels>0,name+' must exercise a filtered alpha edge');assert(transparent>0,name+' must retain transparent backing');resizeChecks.push({name,reference,naturalWidth,naturalHeight,width,height,checkedPixels:width*height,alphaEdgePixels,transparentPixels:transparent,exactRGBA:true});
}
const out=path.join(destination,'CanvasDefaultsTest.lsw');fs.writeFileSync(out,imported.bundle);fs.writeFileSync(out+'.report.json',JSON.stringify(imported.report,null,2));
console.log(JSON.stringify({out,source:root,version:9,bytes:imported.bundle.length,sourceCount:14,defaultCount:imported.manifest.web.images.length,assets:imported.manifest.assets.length,pixelChecks:{checkedPixels,opaqueBluePixels,partialPixels,transparentPixels,laterRedSelected:false,resizePixels:resizeChecks.reduce((sum,item)=>sum+item.checkedPixels,0)},resizeChecks,warnings:imported.report.warnings}));
