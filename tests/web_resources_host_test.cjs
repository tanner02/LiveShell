'use strict';
const assert=require('node:assert/strict');
const fs=require('node:fs');
const vm=require('node:vm');
const source=fs.readFileSync(require('node:path').join(__dirname,'../src/liveshell_web_boot.hpp'),'utf8')
 .split('R"LSWEB(')[1].split(')LSWEB"')[0];
const context=vm.createContext({__ls_asset:()=>{throw Error('Should only read the text table');}});
const run=source=>vm.runInContext(source,context);
run(source);
const take=(code)=>JSON.parse(run('JSON.stringify('+code+')'));
const tick=()=>context.__ls_tick(0);
const unicode='é雪✨😀';
const json='\ufeff'+JSON.stringify({value:unicode});
const records=[
 {name:'Data/Greeting.JSON',type:'application/json',text:json},
 {name:'app/local.txt',type:'text/plain',text:unicode},
 {name:'app/with #.txt',type:'text/plain',text:'spaced'},
 {name:'app/main.html',type:'text/html',text:'self'}
];
const request=async(url,options)=>{
 const result=context.fetch(url,options);
 tick();
 return await result;
};

(async()=>{
 const bytes=run(`
  (() => {
   const raw=new Uint8Array([91,0,128,255,65,92]);
   const response=new Response(raw.subarray(1,5),{status:201,headers:{'Content-Type':'application/octet-stream'}});
   raw.fill(70);
   return response;
  })()
 `);
 assert.equal(bytes.status,201);
 assert.equal(bytes.statusText,'');
 assert.equal(bytes.type,'default');
 assert.equal(bytes.url,'');
 assert.equal(bytes.ok,true);
 assert.equal(bytes.redirected,false);
 assert.equal(bytes.headers.get('content-type'),'application/octet-stream');
 assert.equal(bytes.headers.get('content-length'),null);
 assert.equal(bytes.bodyUsed,false);
 const read=bytes.arrayBuffer();
 assert.equal(bytes.bodyUsed,true);
 await assert.rejects(bytes.json(),/already used/);
 assert.deepEqual(Buffer.from(await read),Buffer.from([0,128,255,65]));
 const dataView=run(`new Response(new DataView(new Uint8Array([0,1,2,3]).buffer,1,2))`);
 assert.deepEqual(Buffer.from(await dataView.arrayBuffer()),Buffer.from([1,2]));
 const fromOtherRealm=new context.Response(new Uint8Array([4,5]).buffer);
 assert.deepEqual(Buffer.from(await fromOtherRealm.arrayBuffer()),Buffer.from([4,5]));
 const shadowed=run(`(() => {
  const raw=new Uint8Array([7,8,9]).subarray(1);
  Object.defineProperty(raw,'byteOffset',{value:0});
  Object.defineProperty(raw,'byteLength',{value:1});
  return new Response(raw);
 })()`);
 assert.deepEqual(Buffer.from(await shadowed.arrayBuffer()),Buffer.from([8,9]));
 const buffer=run(`(() => {
  const original=new Uint8Array([8,9]);
  const response=new Response(original.buffer);
  original.fill(0);
  return response;
 })()`);
 assert.deepEqual(Buffer.from(await buffer.arrayBuffer()),Buffer.from([8,9]));
 const typedEmpty=run('new Response(new Uint8Array())');
 assert.equal(await typedEmpty.text(),'');
 assert.equal(typedEmpty.bodyUsed,true);
 const empty=run('new Response(null,{status:204})');
 assert.equal(await empty.text(),'');
 assert.equal((await empty.arrayBuffer()).byteLength,0);
 assert.equal(empty.bodyUsed,false);
 const blob=run(`(() => {
  const original=new Uint8Array([91,0,128,255,92]);
  const view=new DataView(original.buffer,1,3);
  const blob=new Blob([new Blob(['é']),view,'😀'],{type:'APPLICATION/OCTET-STREAM'});
  original.fill(0);
  return blob;
 })()`);
 const blobBytes=Buffer.concat([Buffer.from('é'),Buffer.from([0,128,255]),Buffer.from('😀')]);
 assert.equal(blob.size,blobBytes.length);
 assert.equal(blob.type,'application/octet-stream');
 assert.deepEqual(Buffer.from(await blob.arrayBuffer()),blobBytes);
 const copy=new Uint8Array(await blob.arrayBuffer());
 copy.fill(0);
 assert.deepEqual(Buffer.from(await blob.arrayBuffer()),blobBytes);
 assert.equal(await blob.text(),new TextDecoder().decode(blobBytes));
 const sliced=blob.slice(-7,-4,'IMAGE/PNG');
 assert.equal(sliced instanceof context.Blob,true);
 assert.equal(sliced.size,3);
 assert.equal(sliced.type,'image/png');
 assert.deepEqual(Buffer.from(await sliced.arrayBuffer()),Buffer.from([0,128,255]));
 assert.equal(blob.slice(4,1).size,0);
 assert.equal(blob.slice().type,'');
 assert.equal(run('new Blob().size'),0);
 assert.equal(run('new Blob([],{type:"invalid\\nvalue"}).type'),'');
 run('var blobResponseBody=new Blob(["é"],{type:"TEXT/PLAIN"})');
 const fromBlob=run('new Response(blobResponseBody)');
 assert.equal(fromBlob.headers.get('content-type'),'text/plain');
 assert.equal(fromBlob.bodyUsed,false);
 const readBlob=fromBlob.blob();
 assert.equal(fromBlob.bodyUsed,true);
 await assert.rejects(fromBlob.blob(),/already used/);
 const bodyBlob=await readBlob;
 assert.equal(bodyBlob instanceof context.Blob,true);
 assert.equal(bodyBlob.type,'text/plain');
 assert.equal(await bodyBlob.text(),'é');
 const override=run('new Response(blobResponseBody,{headers:{"Content-Type":"application/custom"}})');
 assert.equal((await override.blob()).type,'application/custom');
 assert.equal((await empty.blob()).size,0);
 assert.equal(empty.bodyUsed,false);
 const string=run(`new Response('é😀\\ud800',{status:202,statusText:'Accepted',headers:[['X-Test','  a  '],['x-test','b']]})`);
 assert.equal(string.statusText,'Accepted');
 assert.equal(string.headers.get('Content-Type'),'text/plain;charset=UTF-8');
 assert.equal(string.headers.get('X-TEST'),'a, b');
 assert.equal(await string.text(),'é😀�');
 const form=run("new Response(new URLSearchParams([['key','a b'],['key','+']]))");
 assert.equal(form.headers.get('Content-Type'),'application/x-www-form-urlencoded;charset=UTF-8');
 assert.equal(await form.text(),'key=a+b&key=%2B');
 const encodedJson=Array.from(Buffer.from('\ufeff'+JSON.stringify({value:unicode})));
 assert.equal((await run('new Response(new Uint8Array('+JSON.stringify(encodedJson)+')).json()')).value,unicode);
 const malformed=[0xef,0xbb,0xbf,0xf0,0x9f,0x98,0x80,0xe2,0x82,65,0xed,0xa0,0x80,0xe0,0x9f,0xc0,0xdf];
 assert.equal(await run('new Response(new Uint8Array('+JSON.stringify(malformed)+')).text()'),
  new TextDecoder().decode(Uint8Array.from(malformed)));
 const broken=run('new Response(new Uint8Array([123]))');
 await assert.rejects(broken.json(),{name:'SyntaxError'});
 await assert.rejects(broken.text(),/already used/);
 for(const status of [199,600])assert.throws(()=>run('new Response(null,{status:'+status+'})'),{name:'RangeError'});
 for(const status of [204,205,304])assert.throws(()=>run('new Response("",{status:'+status+'})'),{name:'TypeError'});
 assert.throws(()=>run('new Response(null,{statusText:"bad\\rtext"})'),{name:'TypeError'});
 assert.throws(()=>run('new Response(null,{headers:{"bad name":"x"}})'),{name:'TypeError'});
 const missingOld=await request('missing.json');
 assert.equal(missingOld.status,404);
 assert.equal(typeof context.XMLHttpRequest,'function');
 assert.equal(Object.getOwnPropertyDescriptor(context.XMLHttpRequest.prototype,'onreadystatechange').configurable,true);
 assert.equal(context.XMLHttpRequest.DONE,4);
 context.__ls_configureWebResources('app/main.html',records);
 let completed=false;
 const pending=context.fetch('../data/Greeting.json?cache=12#part').then(response=>{completed=true;return response;});
 await Promise.resolve();
 assert.equal(completed,false);
 tick();
 const response=await pending;
 assert.equal(response instanceof context.Response,true);
 assert.equal(response.status,200);
 assert.equal(response.statusText,'OK');
 assert.equal(response.ok,true);
 assert.equal(response.url,'file:///wallpaper/data/Greeting.json?cache=12');
 assert.equal(response.headers.get('Content-Type'),'application/json');
 assert.equal(response.headers.get('content-length'),String(Buffer.byteLength(json)));
 assert.equal(response.bodyUsed,false);
 assert.equal((await response.json()).value,unicode);
 assert.equal(response.bodyUsed,true);
 await assert.rejects(response.text(),/already used/);
 assert.equal(await (await request('?version=1')).text(),'self');
 assert.equal(await (await request('with%20%23.txt')).text(),'spaced');
 const head=await request('file:///wallpaper/app/local.txt?cache=1',{method:'head'});
 assert.equal(head.headers.get('content-length'),String(Buffer.byteLength(unicode)));
 assert.equal(await head.text(),'');
 assert.equal(head.bodyUsed,false);
 const data=await request('local.txt');
 assert.deepEqual(Buffer.from(await data.arrayBuffer()),Buffer.from(unicode));
 const missing=await request('no-such.txt');
 assert.equal(missing.ok,false);
 assert.equal(missing.status,404);
 assert.equal(await missing.text(),'');
 await assert.rejects(context.fetch('local.txt',{method:'POST'}),/GET and HEAD/);
 await assert.rejects(context.fetch('local.txt',{method:null}),/GET and HEAD/);
 await assert.rejects(context.fetch('local.txt',{body:'data'}),/no body/);
 for(const url of ['../..//local.txt','%2e%2e/%2E%2e/app/local.txt','%2fapp/local.txt','%2f%2fapp/local.txt',
  'file:///wallpaper/%2Fapp/local.txt','file:///wallpaper/%2e%2e/app/local.txt','file://localhost/wallpaper/app/local.txt',
  'file:////wallpaper/app/local.txt','https://example.com/local.txt','//app/local.txt','  //app/local.txt',
  '/app/local.txt','data:text/plain,private','%5clocal.txt','%00local.txt','%bad']){
  await assert.rejects(request(url),/wallpaper resource URL/);
 }

 run(`
  var events=[],xhr=new XMLHttpRequest();
  xhr.onreadystatechange=function(event){
   events.push([event.type,this===xhr,event.target===xhr,xhr.readyState,xhr.status,xhr.getResponseHeader('CONTENT-TYPE')]);
  };
  for(const type of ['loadstart','progress','load','loadend','error'])
   xhr.addEventListener(type,event=>events.push([event.type,event.loaded]));
  xhr.open('GET','../DATA/Greeting.json?request');
  xhr.setRequestHeader('Accept','application/json');
  xhr.responseType='json';
  xhr.send();
 `);
 assert.deepEqual(take('events'),[['readystatechange',true,true,1,0,null],['loadstart',0]]);
 tick();
 const length=Buffer.byteLength(json);
 assert.deepEqual(take('events'),[
  ['readystatechange',true,true,1,0,null],['loadstart',0],['readystatechange',true,true,2,200,'application/json'],
  ['readystatechange',true,true,3,200,'application/json'],['progress',length],
  ['readystatechange',true,true,4,200,'application/json'],['load',length],['loadend',length]
 ]);
 assert.equal(run('xhr.response.value'),unicode);
 assert.equal(run('xhr.responseURL'),'file:///wallpaper/DATA/Greeting.json?request');
 assert.equal(run('xhr.getAllResponseHeaders()'),'content-length: '+length+'\r\ncontent-type: application/json\r\n');
 assert.throws(()=>run('xhr.responseText'),/not text/);
 run(`
  var sync=new XMLHttpRequest();
  sync.open('GET','local.txt',false);
  sync.responseType='arraybuffer';
  sync.send();
 `);
 assert.equal(run('sync.readyState'),4);
 assert.deepEqual(take('Array.from(new Uint8Array(sync.response))'),Array.from(Buffer.from(unicode)));
 run("sync.open('HEAD','local.txt',false);sync.responseType='text';sync.send()");
 assert.equal(run('sync.responseText'),'');
 assert.equal(run("sync.getResponseHeader('Content-Length')"),String(Buffer.byteLength(unicode)));
 run("sync.open('GET','missing.txt',false);sync.send()");
 assert.equal(run('sync.status'),404);
 assert.equal(run('sync.statusText'),'Not Found');
 assert.throws(()=>run("sync.open('POST','local.txt')"),/GET and HEAD/);

 run(`
  var errors=[],faulty=new XMLHttpRequest();
  faulty.onload=()=>errors.push('load');
  faulty.onerror=event=>errors.push([event.type,faulty.status,faulty.readyState]);
  faulty.onloadend=()=>errors.push('end');
  faulty.open('GET','file:///C:/outside.txt');
  faulty.send();
  var cancelled=new XMLHttpRequest();
  cancelled.onload=()=>errors.push('unexpected load');
  cancelled.addEventListener('abort',()=>errors.push('abort'),{once:true});
  cancelled.open('GET','local.txt');
  cancelled.send();
  cancelled.abort();
  cancelled.open('GET','missing.txt');
  cancelled.send();
  cancelled.abort();
 `);
 tick();
 assert.deepEqual(take('errors'),['abort',['error',0,4],'end']);
 assert.equal(run('cancelled.readyState'),0);
 run(`
  var reused=new XMLHttpRequest();
  reused.onreadystatechange=()=>{
   if(reused.readyState===XMLHttpRequest.HEADERS_RECEIVED){reused.onreadystatechange=null;reused.open('GET','with%20%23.txt');reused.send();}
  };
  reused.open('GET','local.txt');
  reused.send();
 `);
 tick();tick();
 assert.equal(run('reused.responseText'),'spaced');

 context.__ls_ready({});
 let resumed=false;
 const pausedRequest=context.fetch('local.txt').then(response=>{resumed=true;return response.text();});
 run("var queued=new XMLHttpRequest();queued.open('GET','local.txt');queued.send()");
 context.__ls_webPlayback(true,30);
 context.__ls_tick(5000);
 await Promise.resolve();
 assert.equal(resumed,false);
 assert.equal(run('queued.readyState'),1);
 context.__ls_webPlayback(false,30);
 tick();
 assert.equal(await pausedRequest,unicode);
 assert.equal(run('queued.responseText'),unicode);

 const text='x'.repeat(256*1024);
 const resource={name:'one.txt',type:'text/plain',text};
 context.__ls_configureWebResources('index.html',Array.from({length:4},(_,i)=>({...resource,name:i+'.txt'})));
 for(const [invalid,error] of [
  [Array(65).fill(resource),/count/],
  [[resource,{...resource,name:'ONE.TXT'}],/Duplicate/],
  [[{...resource,name:'../secret.txt'}],/Invalid/],
  [[{...resource,type:'text/plain\r\nInjected: yes'}],/Invalid/],
  [[{...resource,text:'\ud800'}],/Invalid/],
  [[{...resource,text:'é'.repeat(131073)}],/byte limit/],
  [[...Array.from({length:4},(_,i)=>({...resource,name:i+'.txt'})),{...resource,text:'!'}],/byte limit/]
 ])assert.throws(()=>context.__ls_configureWebResources('index.html',invalid),error);
 assert.equal((await request('0.txt')).headers.get('content-length'),String(text.length));

 const binaryBytes=Buffer.from('iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAQAAAC1HAwCAAAAC0lEQVR42mP8/x8AAwMCAO+aAioAAAAASUVORK5CYII=','base64');
 const binaryResource={name:'app/data.png',type:'image/png',base64:binaryBytes.toString('base64')};
 assert.throws(()=>context.__ls_configureWebResources('app/main.html',[binaryResource]),/Invalid Web binary resource/);
 assert.throws(()=>context.__ls_configureWebResources('app/main.html',[
  {...binaryResource,type:'application/octet-stream'}
 ],true),/Invalid Web binary resource/);
 assert.throws(()=>context.__ls_configureWebResources('app/main.html',[
  {...binaryResource,base64:'abc=abc='}
 ],true),/Invalid Web binary resource/);
 context.__ls_configureWebResources('app/main.html',[...records,binaryResource],true);
 const binaryResponse=await request('data.png');
 assert.equal(binaryResponse.status,200);
 assert.equal(binaryResponse.headers.get('content-length'),String(binaryBytes.length));
 assert.deepEqual(Buffer.from(await binaryResponse.arrayBuffer()),binaryBytes);
 const fetchedBlob=await (await request('data.png')).blob();
 assert.equal(fetchedBlob.type,'image/png');
 assert.deepEqual(Buffer.from(await fetchedBlob.arrayBuffer()),binaryBytes);
 const requestBlob=run(`(() => {
  const xhr=new XMLHttpRequest();
  xhr.open('GET','data.png',false);xhr.responseType='blob';xhr.send();
  return xhr.response;
 })()`);
 assert.equal(requestBlob.type,'image/png');
 assert.deepEqual(Buffer.from(await requestBlob.bytes()),binaryBytes);
 const binaryHead=await request('data.png',{method:'HEAD'});
 assert.equal(binaryHead.headers.get('content-length'),String(binaryBytes.length));
 const headBlob=await binaryHead.blob();
 assert.equal(headBlob.size,0);
 assert.equal(headBlob.type,'image/png');
 assert.equal(binaryHead.bodyUsed,false);

 context.__ls_configureWebResources('app/main.html',[
  ...records,{name:'Data/local.txt',type:'text/plain',text:'from base'}
 ]);
 assert.equal(run('document.baseURI'),'file:///wallpaper/app/main.html');
 run(`__ls_initDom('<html><head id="metadata"><base target="_self"><base href="../Data/"><base href="./bad/"></head><body><a href="local.txt">local</a></body></html>')`);
 assert.equal(run('document.head.id'),'metadata');
 assert.equal(run("document.querySelector('base').getAttribute('target')"),'_self');
 assert.equal(run("document.querySelectorAll('base')[1].getAttribute('HREF')"),'../Data/');
 assert.equal(run('document.baseURI'),'file:///wallpaper/Data/');
 assert.equal(run("document.querySelector('a').pathname"),'/wallpaper/Data/local.txt');
 assert.equal(await (await request('local.txt')).text(),'from base');
 run(`
  var base=document.querySelectorAll('base')[1],anchor=document.createElement('a');
  anchor.setAttribute('href','.');
 `);
 assert.equal(run('anchor.pathname'),'/wallpaper/Data/');
 assert.equal(run('anchor.href'),'file:///wallpaper/Data/');
 const oldBase=context.fetch('local.txt');
 run("var fromOldBase=new XMLHttpRequest();fromOldBase.open('GET','local.txt');base.href='./';fromOldBase.send()");
 assert.equal(run('document.baseURI'),'file:///wallpaper/app/');
 tick();
 assert.equal(await (await oldBase).text(),'from base');
 assert.equal(run('fromOldBase.responseText'),'from base');
 assert.equal(await (await request('local.txt')).text(),unicode);
 run("base.setAttribute('href','https://example.com/data/')");
 assert.equal(run('document.baseURI'),'file:///wallpaper/app/main.html');
 assert.equal(run('anchor.pathname'),'');
 await assert.rejects(request('local.txt'),/wallpaper resource URL/);
 assert.equal(await (await request('file:///wallpaper/app/local.txt')).text(),unicode);
 run("base.href='../..%2F';");
 await assert.rejects(request('local.txt'),/wallpaper resource URL/);
 run("base.href='file:///wallpaper/';anchor.href='.'");
 assert.equal(run('anchor.pathname'),'/wallpaper/');
 assert.equal(await (await request('Data/local.txt')).text(),'from base');
 run("base.removeAttribute('href')");
 assert.equal(run('document.baseURI'),'file:///wallpaper/app/bad/');
 console.log('Web bundled resource host tests passed.');
})().catch(error=>{console.error(error);process.exitCode=1;});
