'use strict';
// Authored local PNG/HTML/JS fixture; no installed wallpaper is modified.
const fs=require('node:fs'),path=require('node:path'),zlib=require('node:zlib'),assert=require('node:assert/strict');
const {importProject}=require('./import_we.cjs');
const destination=path.resolve(process.argv[2]||path.join(__dirname,'../work/web-images-demo'));
const root=path.join(destination,'source');for(const name of ['images','pages','scripts','styles'])fs.mkdirSync(path.join(root,name),{recursive:true});
function chunk(type,data){const kind=Buffer.from(type),body=Buffer.concat([kind,data]);let crc=0xffffffff;
 for(const byte of body){crc^=byte;for(let i=0;i<8;i++)crc=crc&1?(crc>>>1)^0xedb88320:crc>>>1;}
 const prefix=Buffer.alloc(4),suffix=Buffer.alloc(4);prefix.writeUInt32BE(data.length);suffix.writeUInt32BE((crc^0xffffffff)>>>0);return Buffer.concat([prefix,body,suffix]);}
function png(width,height,pixel){const header=Buffer.alloc(13);header.writeUInt32BE(width);header.writeUInt32BE(height,4);header[8]=8;header[9]=6;
 const rows=Buffer.alloc((width*4+1)*height);for(let y=0;y<height;y++)for(let x=0;x<width;x++)Buffer.from(pixel(x,y)).copy(rows,y*(width*4+1)+1+x*4);
 return Buffer.concat([Buffer.from([137,80,78,71,13,10,26,10]),chunk('IHDR',header),chunk('IDAT',zlib.deflateSync(rows)),chunk('IEND',Buffer.alloc(0))]);}
fs.writeFileSync(path.join(root,'images/tiles.png'),png(4,2,x=>x<2?[255,0,0,255]:[0,0,255,255]));
fs.writeFileSync(path.join(root,'images/edge%23#alpha.png'),png(4096,2,x=>x<2047?[255,0,0,255]:[0,0,255,0]));
fs.writeFileSync(path.join(root,'project.json'),JSON.stringify({title:'Authored local web images and animation',type:'web',file:'pages/main.html',general:{properties:{}}},null,2));
fs.writeFileSync(path.join(root,'pages/main.html'),`<!doctype html><link rel="stylesheet" href="../styles/main.css?cache=1"><canvas id="c" width="320" height="180"></canvas><img id="preload" src="../images/tiles.png?cache=1#sample" width="99" height="77"><script src="../scripts/main.js?cache=1#script"></script>`);
fs.writeFileSync(path.join(root,'styles/main.css'),'/* Retained source; the native Canvas host supplies presentation. */');
fs.writeFileSync(path.join(root,'scripts/main.js'),`
var image=document.getElementById('preload'),canvas=document.getElementById('c'),ctx=canvas.getContext('2d'),order=[];
ctx.imageSmoothingEnabled=false;
document.addEventListener('DOMContentLoaded',()=>order.push('dom'));
image.onload=()=>{order.push('image');if(image.naturalWidth!==4||image.naturalHeight!==2||image.width!==99)throw Error('Natural image sizing');requestAnimationFrame(paint);};
var second=new Image(7,9);second.src='../images/tiles.png';second.onload=()=>order.push('second');
second.decode().then(()=>{if(second.naturalWidth!==4||second.width!==7||image.width!==99)throw Error('Independent image dimensions');});
onload=()=>{order.push('window');if(order.join(',')!=='dom,image,second,window')throw Error('Image/window ordering');};
function paint(time){ctx.drawImage(image,2,0,2,2,0,0,320,180);if(time>0){ctx.fillStyle='#ffb627';ctx.fillRect(147+110*Math.sin(time/600),70,25,35);}requestAnimationFrame(paint);}
`);
const imported=importProject(root,{scratchRoot:destination});assert.equal(imported.manifest.version,9);assert.equal(imported.manifest.web.entry,'pages/main.html');
assert.equal(imported.manifest.web.images.length,2);assert.equal(imported.manifest.web.scripts[0].name,'scripts/main.js');
const resource=imported.manifest.web.images.find(image=>image.name==='images/edge%23#alpha.png');assert.equal(resource.width,4096);assert.equal(resource.height,2);
const asset=imported.manifest.assets.find(image=>image.name===resource.asset);assert.equal(asset.width,2048);assert.equal(asset.height,1);
const payload=12+imported.bundle.readUInt32LE(8),pixels=imported.bundle.subarray(payload+asset.offset,payload+asset.offset+asset.length);let edges=0;
for(let at=0;at<pixels.length;at+=4)if(pixels[at+3]>0&&pixels[at+3]<255){assert(pixels[at]>=253&&pixels[at+2]<=1,'Premultiplied offline scaling must avoid transparent-blue fringes');edges++;}
assert(edges>0,'Expected a filtered alpha edge');
const out=path.join(destination,'WebImagesTest.lsw');fs.writeFileSync(out,imported.bundle);fs.writeFileSync(out+'.report.json',JSON.stringify(imported.report,null,2));
console.log(JSON.stringify({out,source:root,version:9,bytes:imported.bundle.length,assets:imported.manifest.assets.length,filteredAlphaPixels:edges,warnings:imported.report.warnings}));
