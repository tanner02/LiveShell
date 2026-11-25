'use strict';
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const vm = require('node:vm');

const boot = fs.readFileSync(path.join(__dirname, '../src/liveshell_web_boot.hpp'), 'utf8')
 .split('R"LSWEB(')[1].split(')LSWEB"')[0];
const context = vm.createContext({});
const run = source => vm.runInContext(source, context);
const fields = ['href','pathname','protocol','origin','host','hostname','port','username','password','search','hash'];
const fieldsOf = url => fields.map(key => url[key]);
const copy = value => JSON.parse(JSON.stringify(value));

async function main() {
 run(boot);
 const base = 'file:///wallpaper/pages/main.mjs?old=1#top';
 for (const input of ['', '?', '#', '#next', '?term=a b#中文', "?name=a'b#hello world",
  './texture one.png', '../opt/café.png?v=1', '../atlas/./blue/../params.json',
  '../assets/', '..', '/wallpaper/root.txt', 'file:///wallpaper/stock/shape.svg?variant=2']) {
  const reference = new URL(input,base);
  const actual = run(`new URL(${JSON.stringify(input)},${JSON.stringify(base)})`);
  assert.deepEqual(fieldsOf(actual),fieldsOf(reference),input);
  assert.equal(JSON.stringify(actual),JSON.stringify(reference),input);
 }
 for (const input of ['../../outside.png','%2E%2E/%2e%2e/outside.png','file:///outside.png',
  'file://remote/wallpaper/texture.png','https://example.org/demo.png','//remote/wallpaper/img.png',
  '/outside.png','./%5Coutside.png','\u0000file:///wallpaper/index.html']) {
  assert.equal(context.URL.canParse(input,base),false,input);
  assert.equal(context.URL.parse(input,base),null,input);
  assert.throws(() => new context.URL(input,base),{name:'TypeError'},input);
 }
 assert.throws(() => new context.URL('relative.png'),{name:'TypeError'});
 assert.throws(() => context.URL.canParse(),{name:'TypeError'});
 assert.equal(context.URL.canParse('file:///wallpaper/index.html'),true);
 assert.equal(context.URL.parse('file:///wallpaper/index.html').pathname,'/wallpaper/index.html');

 const input = 'file:///wallpaper/main.html?z=~&dup=1&dup=2#?x';
 const actual = new context.URL(input), reference = new URL(input);
 const params = actual.searchParams, referenceParams = reference.searchParams;
 const compare = () => {
  assert.equal(actual.searchParams,params,'the original searchParams stays attached');
  assert.deepEqual(fieldsOf(actual),fieldsOf(reference));
  assert.deepEqual(copy([...params]),[...referenceParams]);
 };
 const change = (op,...args) => {
  params[op](...args);
  referenceParams[op](...args);
  compare();
 };
 change('append','k','雪 +');
 change('delete','dup','1');
 change('append','dup','3');
 change('sort');
 change('set','dup','4');
 const iterator = params.entries(), referenceIterator = referenceParams.entries();
 assert.deepEqual(copy(iterator.next()),referenceIterator.next());
 actual.search = reference.search = '?r=1&r=2&k=x#y z';
 compare();
 assert.deepEqual(copy(iterator.next()),referenceIterator.next());
 actual.pathname = reference.pathname = '/wallpaper/sub folder/index.html';
 actual.hash = reference.hash = '#?escaped <tag>`';
 compare();
 actual.href = reference.href = 'file:///wallpaper/new.html?q=1&q=1';
 compare();
 change('delete','q');
 assert.throws(() => params.append('name'),{name:'TypeError'});
 assert.throws(() => params.set('name'),{name:'TypeError'});
 assert.throws(() => params.delete(),{name:'TypeError'});

 context.__ls_configureWebResources('pages/main.html',[
  {name:'assets/café.txt',type:'text/plain',text:'bundled response'}
 ]);
 const local = new context.URL('../assets/café.txt?cache=2#ignored',base);
 const pending = context.fetch(local);
 context.__ls_tick(0);
 const response = await pending;
 assert.equal(await response.text(),'bundled response');
 assert.equal(response.url,'file:///wallpaper/assets/caf%C3%A9.txt?cache=2');
 const xhr = new context.XMLHttpRequest();
 xhr.open('GET',local,false);
 xhr.send();
 assert.equal(xhr.responseText,'bundled response');
 assert.equal(xhr.responseURL,response.url);
 await assert.rejects(context.fetch({href:local.href}),{name:'TypeError'});
 console.log('Local URL, linked URLSearchParams and bundled request tests passed.');
}
main().catch(error => {console.error(error);process.exitCode=1;});
