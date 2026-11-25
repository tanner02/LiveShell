'use strict';

const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const vm = require('node:vm');

const header = fs.readFileSync(path.join(__dirname, '../src/liveshell_web_boot.hpp'), 'utf8');
const boot = header.split('R"LSWEB(')[1].split(')LSWEB"')[0];

function createWallpaper() {
 const context = vm.createContext({});
 const run = source => vm.runInContext(source, context);
 run(boot);
 return {
  run,
  restore: serialized => context.__ls_restoreWebStorage(serialized),
  snapshot: () => context.__ls_snapshotWebStorage(),
 };
}

{
 const {run} = createWallpaper();
 assert.equal(run('localStorage === window.localStorage && sessionStorage === window.sessionStorage'), true);
 assert.equal(run('localStorage instanceof Storage && sessionStorage instanceof Storage'), true);
 assert.equal(run('localStorage === sessionStorage'), false);
 assert.equal(run('Object.prototype.toString.call(localStorage)'), '[object Storage]');
 assert.equal(run('localStorage.length'), 0);
 assert.equal(run('localStorage.key(0)'), null);
 assert.equal(run('localStorage.getItem("missing")'), null);
 assert.equal(run('localStorage.missing'), undefined);
 assert.throws(() => run('new Storage()'), {name: 'TypeError'});
 assert.throws(() => run('localStorage.setItem("missing")'), {name: 'TypeError'});
 assert.throws(() => run('localStorage.getItem(Symbol("key"))'), {name: 'TypeError'});
 assert.throws(() => run('Storage.prototype.getItem.call({}, "key")'), {name: 'TypeError'});

 assert.equal(run('localStorage.setItem(42, false)'), undefined);
 assert.equal(run('localStorage["42"]'), 'false');
 run('localStorage.preferences = 3; localStorage.setItem("", null); localStorage.setItem(undefined, undefined)');
 assert.equal(run('localStorage.preferences'), '3');
 assert.equal(run('localStorage.getItem("")'), 'null');
 assert.equal(run('localStorage.getItem("undefined")'), 'undefined');
 assert.equal(run('localStorage.length'), 4);
 assert.equal(run('localStorage.key(0)'), '42');
 assert.equal(run('localStorage.key(-1)'), null);
 assert.equal(run('Object.keys(localStorage).join("|")'), '42|preferences||undefined');
 assert.equal(run('JSON.stringify(Object.getOwnPropertyDescriptor(localStorage, "preferences"))'),
  '{"value":"3","writable":true,"enumerable":true,"configurable":true}');
 assert.equal(run('"preferences" in localStorage && Object.hasOwn(localStorage, "preferences")'), true);
 assert.equal(run('delete localStorage.preferences'), true);
 assert.equal(run('localStorage.getItem("preferences")'), null);
 assert.equal(run('"preferences" in localStorage'), false);
 assert.equal(run('localStorage.removeItem(42)'), undefined);
 assert.equal(run('localStorage.length'), 2);
 assert.equal(run('localStorage.clear()'), undefined);
 assert.equal(run('localStorage.length'), 0);
}

{
 const {run} = createWallpaper();
 run(`
  localStorage.setItem('getItem', 'method entry');
  localStorage.length = 'length entry';
  localStorage['__proto__'] = 'prototype entry';
  localStorage.setItem('constructor', 'constructor entry');
 `);
 assert.equal(run('localStorage.getItem("getItem")'), 'method entry');
 assert.equal(run('localStorage.getItem("length")'), 'length entry');
 assert.equal(run('localStorage.getItem("__proto__")'), 'prototype entry');
 assert.equal(run('localStorage.getItem("constructor")'), 'constructor entry');
 assert.equal(run('localStorage.__proto__ === Storage.prototype && localStorage.constructor === Storage'), true);
 assert.equal(run('localStorage.length'), 4);
 assert.equal(run('Object.keys(localStorage).length'), 0);
 assert.equal(run('delete localStorage.getItem'), true);
 assert.equal(run('localStorage.getItem("getItem")'), 'method entry');
 run('localStorage.removeItem("getItem")');
 assert.equal(run('localStorage.getItem("getItem")'), null);
}

{
 const {run, snapshot} = createWallpaper();
 run(`
  const full = '🙂'.repeat(25598) + 'x';
  localStorage.setItem('key', full);
  sessionStorage.setItem('key', full);
 `);
 assert.ok(snapshot());
 assert.throws(() => run('localStorage.setItem("key", full + "x")'), {name: 'QuotaExceededError'});
 assert.throws(() => run('localStorage.extra = "x"'), {name: 'QuotaExceededError'});
 assert.throws(() => run('sessionStorage.setItem("extra", "x")'), {name: 'QuotaExceededError'});
 assert.equal(run('localStorage.key(0)'), 'key');
 assert.equal(run('localStorage.getItem("key") === full && sessionStorage.getItem("key") === full'), true);
 assert.equal(run('localStorage.getItem("extra")'), null);
 assert.equal(snapshot(), undefined);
 run('localStorage.removeItem("key"); localStorage.extra = "x"');
 assert.equal(run('localStorage.extra'), 'x');
 assert.equal(run('sessionStorage.getItem("key") === full'), true);
}

{
 const {run, snapshot} = createWallpaper();
 run('for (let index = 0; index < 1024; index++) localStorage.setItem(index, "")');
 assert.equal(run('localStorage.length'), 1024);
 assert.ok(snapshot());
 assert.throws(() => run('localStorage.setItem(1024, "")'), {name: 'QuotaExceededError'});
 assert.equal(snapshot(), undefined);
 assert.equal(run('localStorage.getItem(1024)'), null);
 run('localStorage.setItem(0, "updated"); localStorage.removeItem(1); localStorage.setItem(1024, "added")');
 assert.equal(run('localStorage.getItem(0)'), 'updated');
 assert.equal(run('localStorage.getItem(1)'), null);
 assert.equal(run('localStorage.getItem(1024)'), 'added');
 assert.equal(run('localStorage.length'), 1024);
 assert.equal(run('sessionStorage.length'), 0);
}

{
 const wallpaper = createWallpaper();
 assert.equal(wallpaper.snapshot(), undefined);
 wallpaper.run('sessionStorage.state = 5; localStorage.clear(); localStorage.removeItem("missing")');
 assert.equal(wallpaper.snapshot(), undefined);
 wallpaper.run(`localStorage.setItem('state', '雪🙂\u0000'); localStorage.setItem('__proto__', 'stored')`);
 const saved = wallpaper.snapshot();
 assert.deepEqual(JSON.parse(saved), [['state', '雪🙂\u0000'], ['__proto__', 'stored']]);
 wallpaper.run(`localStorage.setItem('state', localStorage.getItem('state'))`);
 assert.equal(wallpaper.snapshot(), undefined);
 assert.equal(wallpaper.run('sessionStorage.state'), '5');

 wallpaper.run('history.pushState(null, "", "/wallpaper/next.html")');
 assert.equal(wallpaper.run('sessionStorage.state'), '5');
 assert.equal(wallpaper.run('localStorage.getItem("__proto__")'), 'stored');
 assert.equal(wallpaper.snapshot(), undefined);

 const newWallpaper = createWallpaper();
 assert.equal(newWallpaper.run('localStorage.length'), 0);
 assert.equal(newWallpaper.run('sessionStorage.length'), 0);
 assert.equal(newWallpaper.restore(saved), true);
 assert.equal(newWallpaper.snapshot(), undefined);
 assert.equal(newWallpaper.run('localStorage.state'), '雪🙂\u0000');
 assert.equal(newWallpaper.run('localStorage.getItem("__proto__")'), 'stored');
 assert.equal(newWallpaper.run('sessionStorage.length'), 0);
 for (const invalid of [
  '{',
  '{"state":"invalid"}',
  '[["state",5]]',
  '[["state","first"],["state","second"]]',
  JSON.stringify([['tooLarge', 'x'.repeat(51_200)]]),
  JSON.stringify(Array.from({length: 1025}, (_, index) => [String(index), ''])),
 ]) {
  assert.equal(newWallpaper.restore(invalid), false);
  assert.equal(newWallpaper.run('localStorage.state'), '雪🙂\u0000');
  assert.equal(newWallpaper.snapshot(), undefined);
 }
 newWallpaper.run('localStorage.clear()');
 assert.deepEqual(JSON.parse(newWallpaper.snapshot()), []);
 assert.equal(newWallpaper.snapshot(), undefined);
 assert.equal(wallpaper.run('sessionStorage.state'), '5');
}

console.log('Web Storage host tests passed');
