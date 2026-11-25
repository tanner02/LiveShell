'use strict';
function assert(v,m){if(!v)throw Error('AuthoredFont:'+m);}
const canvas=document.getElementById('c'),ctx=canvas.getContext('2d');
const font1='32px "Face One"',font2='32px "Face Two"';
function metric(font,text,width,left,right,ascent,descent){ctx.font=font;const m=ctx.measureText(text);assert(m.width===width&&m.actualBoundingBoxLeft===left&&m.actualBoundingBoxRight===right&&m.actualBoundingBoxAscent===ascent&&m.actualBoundingBoxDescent===descent,'metric '+font+' '+text);}
metric(font1,'A',7,0,2,4,-1);metric(font2,'AB',24,-1,12,5,-1);
metric('32px "  fAcE   tWo  "','AB',24,-1,12,5,-1);
metric('normal 400 32px "Face One"','A',7,0,2,4,-1);
for(const font of ['32px Missing, "Face Two"','32px "Face One", "Face Two"'])metric(font,'AB',24,-1,12,5,-1);
for(const font of ['bold 32px "Face One"','italic 32px "Face One"','500 32px "Face One"']){ctx.font=font;assert(ctx.measureText('A').width===32,'unsupported style bitmap fallback');}
ctx.font=font1;assert(ctx.measureText('AB').width===64&&ctx.measureText('AC').width===64,'whole-run bitmap fallback no mixed glyphs');
for(const family of ['__proto__','constructor','toString']){ctx.font='32px "'+family+'"';assert(ctx.measureText('A').width===7,'safe own family '+family);}
ctx.font=font1;ctx.save();ctx.font=font2;assert(ctx.measureText('A').width===11,'second face width');ctx.restore();assert(ctx.font===font1&&ctx.measureText('A').width===7,'save restore font');
ctx.__fontId=1;ctx.__fontPx=200;assert(ctx.measureText('A').width===7,'writable lookalike caches ignored');
assert(__ls_asset('private/one')===null&&__ls_asset('private/two')===null,'private font handles hidden');
const publicHandle=__ls_asset('public-same');assert(publicHandle!==null,'equal public pixels remain reachable');assert(__ls_size(publicHandle)[0]===80,'public extent before resize');__ls_size(publicHandle,0,0);assert(__ls_size(publicHandle)[0]===0,'public handle resized to zero');assert(ctx.measureText('A').width===7,'private metrics survive public resize');
let counter=0;
function draw(){
 const c=counter++%8;ctx.resetTransform();ctx.globalAlpha=1;ctx.globalCompositeOperation='source-over';ctx.clearRect(0,0,64,48);ctx.fillStyle='white';ctx.textAlign='start';ctx.textBaseline='alphabetic';ctx.font=font1;
 if(c===0)ctx.fillText('A',5,10);
 if(c===1){ctx.font=font2;ctx.fillText('AB',10,20);}
 if(c===2){ctx.font='32px "Face One", "Face Two"';assert(ctx.measureText('AB').width===24,'entire second face, not partial first');ctx.fillText('AB',20,30);}
 if(c===3){ctx.save();ctx.font=font2;ctx.restore();ctx.__fontId=99;ctx.__fontPx=256;assert(ctx.measureText('A').width===7,'current string is authoritative');ctx.fillText('A',30,40);}
 if(c===4||c===5||c===6){ctx.fillStyle='red';ctx.fillRect(0,0,64,48);ctx.fillStyle='white';ctx.globalCompositeOperation='copy';
  if(c===4){ctx.save();ctx.scale(0,1);ctx.fillText('A',5,10);ctx.restore();assert(ctx.getImageData(0,0,1,1).data[0]===255,'singular transform no operation');}
  if(c===5){assert(ctx.measureText(' ').width===4,'space advance retained');ctx.fillText(' ',5,10);assert(ctx.getImageData(0,0,1,1).data[3]===0&&ctx.getImageData(63,47,1,1).data[3]===0,'nonempty transparent copy clears full surface');}
  if(c===6){ctx.fillText('',5,10);assert(ctx.getImageData(0,0,1,1).data[0]===255,'empty text no operation');}
 }
 if(c===7){assert(__ls_size(publicHandle)[0]===0&&ctx.measureText('A').width===7,'private remains independent');ctx.fillText('A',40,10);}
 requestAnimationFrame(draw);
}
requestAnimationFrame(draw);