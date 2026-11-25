'use strict';
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const vm = require('node:vm');

const boot = fs.readFileSync(path.join(__dirname,'../src/liveshell_web_boot.hpp'),'utf8')
 .split('R"LSWEB(')[1].split(')LSWEB"')[0];
const decoded = [];
const createContext = () => vm.createContext({
 innerWidth:320,innerHeight:180,
 __ls_decode_bitmap: buffer => {
  const id = new Uint8Array(buffer)[0];
  decoded.push(id);
  return id ? {id,width:4,height:3} : null;
 },
 __ls_size: handle => [handle.width,handle.height],
});
const context = createContext();
const run = script => vm.runInContext(script,context);
const draw = (runtime=context) => JSON.parse(JSON.stringify(runtime.__ls_layers()))
 .map(([kind,opacity,blend,image,geometry]) => [kind,image.id,geometry.slice(4)]);
const tick = time => context.__ls_tick(time);
run(boot);
context.__ls_configureImages('index.html',[]);
context.__ls_initDom(`<html><head><style>
 #tile,#new-tile{position:fixed;left:20px;top:30px;width:80px;height:40px}
 </style></head><body><div id="tile"></div><div id="new-tile"></div></body></html>`);
run(`
 const tile=document.getElementById('tile'), newTile=document.getElementById('new-tile');
 const set=new Blob([new Uint8Array([7])],{type:'image/png'});
 const bodyURL=URL.createObjectURL(set), tileURL=URL.createObjectURL(set);
 const css=url=>'url("'+url+'") center / 100% 100% no-repeat';
 document.body.style.background=css(bodyURL);
 tile.setAttribute('style','background: '+css(tileURL));
`);
assert.deepEqual(draw(),[],'paint discovery does not decode synchronously');
assert.deepEqual(decoded,[]);
run('URL.revokeObjectURL(bodyURL); URL.revokeObjectURL(tileURL);');
tick(0);
const body = ['css-image',7,[0,0,320,180]], tile = ['css-image',7,[20,30,80,40]];
assert.deepEqual(draw(),[body,tile]);
assert.deepEqual(decoded,[7],'both URLs share a single native decode');
run('newTile.style.background=css(tileURL);');
assert.deepEqual(draw(),[body,tile],'a new consumer cannot use a revoked URL');
run('tile.removeAttribute("style");');
assert.deepEqual(draw(),[body]);
run('tile.style.background=css(tileURL);');
assert.deepEqual(draw(),[body],'removing a style clears its prior association');

run(`
 const style=document.createElement('style');
 style.textContent='#tile{background:var(--paint,none)}';
 document.head.appendChild(style);
 const replacement=URL.createObjectURL(new Blob([new Uint8Array([9])]));
 tile.style.removeProperty('background');
 document.documentElement.style.setProperty('--paint',css(replacement));
`);
assert.deepEqual(draw(),[body]);
tick(16);
assert.deepEqual(draw(),[body,['css-image',9,[20,30,80,40]]]);
run('style.remove(); document.body.style.background="none";');
assert.deepEqual(draw(),[]);
assert.deepEqual(decoded,[7,9]);

decoded.length = 0;
const dataContext = createContext();
const runData = script => vm.runInContext(script,dataContext);
runData(boot);
dataContext.__ls_configureImages('index.html',[]);
dataContext.__ls_initDom(`<html><head>
 <style>#data-tile{position:fixed;left:20px;top:30px;width:80px;height:40px}</style>
 <style>body,.painted{
  background:url("data:image/png;base64,Bw==") center / 100% 100% no-repeat
 }</style>
 </head><body><div id="data-tile" class="painted"></div></body></html>`);

assert.deepEqual(draw(dataContext),[]);
assert.deepEqual(decoded,[],'authored CSS data URLs do not decode synchronously');
dataContext.__ls_tick(0);
assert.deepEqual(draw(dataContext),[body,tile],'stylesheet data URLs paint body and positioned elements');
assert.deepEqual(decoded,[7],'both consumers share one native decode for the data URL');

runData(`
 const dataPaint=document.createElement('style');
 dataPaint.textContent='body{background:none}.painted{background:var(--paint,none)}';
 document.documentElement.style.setProperty('--paint','url("data:image/png;base64,CQ==") center / 100% 100% no-repeat');
 document.head.appendChild(dataPaint);
`);
assert.deepEqual(draw(dataContext),[],'the mounted stylesheet stops painting the prior URL immediately');
assert.deepEqual(decoded,[7]);
dataContext.__ls_tick(16);
assert.deepEqual(draw(dataContext),[['css-image',9,[20,30,80,40]]]);
runData('dataPaint.textContent="body,.painted{background:none}"');
assert.deepEqual(draw(dataContext),[],'replacing the mounted stylesheet clears the data URL layer');
runData('dataPaint.remove()');
assert.deepEqual(draw(dataContext),[body,tile],'removing the mounted stylesheet restores the authored data URL');
assert.deepEqual(decoded,[7,9]);
console.log('CSS Blob and data URL backgrounds, shared decode and dynamic styles passed.');
