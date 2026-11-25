'use strict';
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const vm = require('node:vm');

const boot = fs.readFileSync(path.join(__dirname, '../src/liveshell_web_boot.hpp'), 'utf8')
 .split('R"LSWEB(')[1].split(')LSWEB"')[0];
function host() {
 const decoded = [];
 const context = vm.createContext({
  __ls_decode_bitmap: buffer => {
   const bytes = [...new Uint8Array(buffer)];
   decoded.push(bytes);
   return bytes[0] === 0x89 ? [7,3] : null;
  },
  __ls_size: handle => handle,
 });
 vm.runInContext(boot,context);
 return {context,decoded,tick: () => context.__ls_tick(0),run: code => vm.runInContext(code,context)};
}

async function main() {
 const {context:c,decoded,tick,run} = host();
 const {URL,Blob} = c;
 assert.throws(() => URL.createObjectURL({}),{name:'TypeError'});
 assert.throws(() => URL.revokeObjectURL(),{name:'TypeError'});
 const data = new Blob(['café'],{type:'text/plain'});
 const key = URL.createObjectURL(data);
 const otherKey = URL.createObjectURL(data);
 assert.notEqual(key,otherKey);
 assert.match(key,/^blob:null\/[a-f\d]{32}-[a-f\d]+$/);
 const url = new URL('#section',key);
 assert.deepEqual([url.href,url.protocol,url.origin,url.pathname,url.hash],
  [key+'#section','blob:','null',key.slice(5),'#section']);
 url.pathname = '/wallpaper/new.html';
 assert.equal(url.href,key+'#section');
 assert.throws(() => new URL('./child',key),{name:'TypeError'});
 assert.equal(new URL('file:///wallpaper/index.html',key).protocol,'file:');
 await assert.rejects(c.fetch(key,{method:'HEAD'}),{name:'TypeError'});
 await assert.rejects(c.fetch(key+'?query'),{name:'TypeError'});
 await assert.rejects(host().context.fetch(key),{name:'TypeError'});

 const pending = c.fetch(url);
 const xhr = new c.XMLHttpRequest();
 xhr.open('GET',key);
 xhr.send();
 const beforeSend = new c.XMLHttpRequest();
 beforeSend.open('GET',key);
 let failed = false;
 beforeSend.onerror = () => {failed = true;};
 URL.revokeObjectURL(url);
 beforeSend.send();
 tick();
 const response = await pending;
 assert.deepEqual([response.status,response.url,response.headers.get('content-type'),response.headers.get('content-length')],
  [200,key,'text/plain','5']);
 const bytes = new Uint8Array(await response.arrayBuffer());
 bytes[0] = 0;
 assert.equal(xhr.responseText,'café');
 assert.equal(xhr.status,200);
 assert.equal(beforeSend.status,0);
 assert.equal(failed,true);
 await assert.rejects(c.fetch(key),{name:'TypeError'});
 const secondResponse = c.fetch(otherKey);
 tick();
 assert.equal(await (await secondResponse).text(),'café');
 URL.revokeObjectURL(otherKey);

 const png = new Blob([new Uint8Array([0x89,0x50,0x4e,0x47])],{type:'image/png'});
 const imageURL = URL.createObjectURL(png);
 const image = new c.Image(14,6);
 let loaded = 0,errors = 0;
 image.onload = () => ++loaded;
 image.onerror = () => ++errors;
 image.src = new URL('#preview',imageURL);
 const success = image.decode();
 URL.revokeObjectURL(imageURL);
 assert.equal(image.complete,false);
 assert.equal(decoded.length,0);
 tick();
 await success;
 assert.deepEqual([image.complete,image.width,image.height,image.naturalWidth,image.naturalHeight,image.currentSrc,loaded,errors],
  [true,14,6,7,3,imageURL+'#preview',1,0]);
 image.src = imageURL;
 const revoked = assert.rejects(image.decode(),/object URL is unavailable/);
 tick();
 await revoked;
 assert.deepEqual([image.complete,image.naturalWidth,image.currentSrc,loaded,errors],[true,0,'',1,1]);

 const staleURL = URL.createObjectURL(png);
 const badURL = URL.createObjectURL(data);
 image.src = staleURL;
 const stale = assert.rejects(image.decode(),/source changed/);
 image.src = badURL;
 const bad = assert.rejects(image.decode(),/could not be decoded/);
 tick();
 await Promise.all([stale,bad]);
 assert.deepEqual(decoded,[[0x89,0x50,0x4e,0x47],[0x63,0x61,0x66,0xc3,0xa9]],'replaced source was never decoded');
 URL.revokeObjectURL(staleURL);
 URL.revokeObjectURL(badURL);

 const empty = new Blob();
 const urls = Array.from({length:64},() => URL.createObjectURL(empty));
 assert.throws(() => URL.createObjectURL(empty),{name:'RangeError'});
 for (const item of urls) URL.revokeObjectURL(item);
 const large = run('new Blob([new Uint8Array(6 * 1024 * 1024)])');
 const first = URL.createObjectURL(large), second = URL.createObjectURL(large);
 assert.throws(() => URL.createObjectURL(large),{name:'RangeError'});
 URL.revokeObjectURL(first);
 const third = URL.createObjectURL(large);
 for (const item of [second,third]) URL.revokeObjectURL(item);
 console.log('Web Blob URL lookup, fetch, XHR, deferred image and quota checks passed.');
}
main().catch(error => {console.error(error);process.exitCode=1;});
