'use strict';

const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const vm = require('node:vm');

const boot = fs.readFileSync(path.join(__dirname, '../src/liveshell_web_boot.hpp'), 'utf8')
 .split('R"LSWEB(')[1].split(')LSWEB"')[0];
const context = vm.createContext({innerWidth: 320, innerHeight: 180});
const run = source => vm.runInContext(source, context);
const drain = () => JSON.parse(run('JSON.stringify(deliveries.splice(0))'));
const checkpoint = () => new Promise(resolve => setImmediate(resolve));

async function main() {
 run(boot);
 run(`
  __ls_initDom('<body><main id="stage"><i id="left"></i><i id="right"></i></main></body>');
  const stage = document.getElementById('stage');
  const left = document.getElementById('left');
  const right = document.getElementById('right');
  const text = document.createTextNode('initial');
  left.appendChild(text);
  const deliveries = [];
  const describeNode = node => node === text ? '#text' : node?.id ?? null;
  const describeRecord = record => [
   record.type, describeNode(record.target), record.oldValue,
   record.attributeName, record.attributeNamespace,
   Array.from(record.addedNodes, describeNode), Array.from(record.removedNodes, describeNode),
   describeNode(record.previousSibling), describeNode(record.nextSibling),
  ];
  const observer = new MutationObserver(function(records, receiver) {
   deliveries.push([this === observer && receiver === observer, records.map(describeRecord)]);
  });
 `);
 assert.equal(run(`window.MutationObserver === MutationObserver &&
  document.defaultView.MutationObserver === MutationObserver`), true);
 assert.throws(() => run('new MutationObserver(null)'), {name: 'TypeError'});
 assert.throws(() => run('observer.observe({}, {childList: true})'), {name: 'TypeError'});
 assert.throws(() => run('observer.observe(stage, {})'), {name: 'TypeError'});
 assert.throws(() => run('observer.observe(stage, {attributes: false, attributeOldValue: true})'), {name: 'TypeError'});
 assert.throws(() => run('observer.observe(stage, {attributes: false, attributeFilter: []})'), {name: 'TypeError'});
 assert.throws(() => run('observer.observe(stage, {characterData: false, characterDataOldValue: true})'), {name: 'TypeError'});

 run(`
  observer.observe(stage, {
   subtree: true, childList: true, attributeFilter: ['data-mode'],
   attributeOldValue: true, characterDataOldValue: true,
  });
  observer.observe(left, {attributes: true});
  Promise.resolve().then(() => deliveries.push('before mutation'));
  stage.setAttribute('data-ignored', 'ignored');
  left.setAttribute('data-mode', 'first');
  left.setAttribute('data-mode', 'second');
  left.setAttribute('data-mode', 'second');
  left.removeAttribute('data-mode');
  left.removeAttribute('data-mode');
  text.nodeValue = 'updated';
  text.textContent = 'final';
  const middle = document.createElement('i');
  middle.id = 'middle';
  stage.insertBefore(middle, right);
  stage.removeChild(middle);
  Promise.resolve().then(() => deliveries.push('after mutation'));
 `);
 assert.deepEqual(drain(), [], 'mutations must not deliver synchronously');
 await checkpoint();
 assert.deepEqual(drain(), ['before mutation', [true, [
  ['attributes', 'left', null, 'data-mode', null, [], [], null, null],
  ['attributes', 'left', 'first', 'data-mode', null, [], [], null, null],
  ['attributes', 'left', 'second', 'data-mode', null, [], [], null, null],
  ['attributes', 'left', 'second', 'data-mode', null, [], [], null, null],
  ['characterData', '#text', 'initial', null, null, [], [], null, null],
  ['characterData', '#text', 'updated', null, null, [], [], null, null],
  ['childList', 'stage', null, null, null, ['middle'], [], 'left', 'right'],
  ['childList', 'stage', null, null, null, [], ['middle'], 'left', 'right'],
 ]], 'after mutation'], 'deliver an ordered microtask batch with one record per mutation across overlapping registrations');

 run(`
  observer.observe(stage, {subtree: true, childList: true, characterData: true});
  stage.removeChild(left);
  text.data = 'before delivery';
 `);
 await checkpoint();
 assert.deepEqual(drain(), [[true, [
  ['childList', 'stage', null, null, null, [], ['left'], null, 'right'],
  ['characterData', '#text', null, null, null, [], [], null, null],
 ]]], 'descendant changes stay observable until the removal is delivered');
 run("text.data = 'after delivery'; left.setAttribute('data-detached', 'after delivery')");
 await checkpoint();
 assert.deepEqual(drain(), [[true, [
  ['attributes', 'left', null, 'data-detached', null, [], [], null, null],
 ]]], 'the direct registration remains after the subtree registration expires');

 run(`
  observer.disconnect();
  observer.observe(stage, {subtree: true, childList: true, attributeFilter: ['data-detached']});
  stage.appendChild(left);
  stage.removeChild(left);
  left.setAttribute('data-detached', 'another removal');
 `);
 assert.deepEqual(JSON.parse(run('JSON.stringify(observer.takeRecords().map(describeRecord))')), [
  ['childList', 'stage', null, null, null, ['left'], [], 'right', null],
  ['childList', 'stage', null, null, null, [], ['left'], 'right', null],
  ['attributes', 'left', null, 'data-detached', null, [], [], null, null],
 ]);
 assert.equal(run('observer.takeRecords().length'), 0);
 await checkpoint();
 run("left.setAttribute('data-detached', 'after checkpoint')");
 await checkpoint();
 assert.deepEqual(drain(), [], 'the checkpoint clears transient registrations even after takeRecords empties the queue');

 run(`
  observer.observe(stage, {attributes: true});
  right.setAttribute('data-detached', 'subtree is no longer observed');
  stage.setAttribute('data-current', 'pending');
 `);
 assert.deepEqual(JSON.parse(run('JSON.stringify(observer.takeRecords().map(describeRecord))')), [
  ['attributes', 'stage', null, 'data-current', null, [], [], null, null],
 ], 'observing the same target again replaces its options');
 run(`
  stage.setAttribute('data-current', 'discarded');
  observer.disconnect();
  stage.setAttribute('data-current', 'unobserved');
 `);
 assert.equal(run('observer.takeRecords().length'), 0);
 await checkpoint();
 assert.deepEqual(drain(), [], 'disconnect clears both pending records and registrations');

 assert.deepEqual(JSON.parse(run(`JSON.stringify((() => {
  const box = document.createElement('div');
  box.setAttribute('style', 'width: 10px;');
  const first = box.appendChild(document.createTextNode('first'));
  const second = box.appendChild(document.createElement('span'));
  observer.observe(box, {attributes: true, attributeOldValue: true, childList: true});
  box.id = 'reflected';
  box.className = 'base';
  box.classList.add('active');
  box.style.setProperty('width', '20px');
  box.textContent = 'replacement';
  const replacement = box.firstChild;
  const records = observer.takeRecords();
  return [
   box.getAttribute('id'), box.getAttribute('class'), box.style.getPropertyValue('width'),
   records.slice(0, 4).map(record => [record.attributeName, record.oldValue]),
   records.length === 5 && records.every(record => record.target === box),
   records[4].type, records[4].addedNodes.length, records[4].addedNodes[0] === replacement,
   records[4].removedNodes.length,
   records[4].removedNodes[0] === first && records[4].removedNodes[1] === second,
   records[4].previousSibling, records[4].nextSibling, replacement.data,
  ];
 })())`)), [
  'reflected', 'base active', '20px',
  [['id', null], ['class', null], ['class', 'base'], ['style', 'width: 10px;']],
  true, 'childList', 1, true, 2, true, null, null, 'replacement',
 ], 'reflected property changes emit attribute records and textContent emits one replacement record');
 run('observer.disconnect()');
 await checkpoint();
 assert.deepEqual(drain(), []);

 run(`
  const firstObserver = new MutationObserver(() => deliveries.push('first observer'));
  const secondObserver = new MutationObserver(() => deliveries.push('second observer'));
  secondObserver.observe(right, {attributes: true});
  secondObserver.observe(stage, {attributes: true});
  firstObserver.observe(stage, {attributes: true});
  right.setAttribute('data-order', 'queued first');
  stage.setAttribute('data-order', 'queued second');
 `);
 await checkpoint();
 assert.deepEqual(drain(), ['first observer', 'second observer'], 'callbacks run in observer creation order');

 assert.deepEqual(JSON.parse(run(`JSON.stringify((() => {
  const counter = document.createElement('div');
  const observers = Array.from({length: 5}, () => new MutationObserver(() => {}));
  for (const listener of observers) listener.observe(counter, {attributes: true});
  for (let i = 0; i < 1100; i++) counter.setAttribute('data-count', i);
  const counts = observers.map(listener => listener.takeRecords().length);
  counter.setAttribute('data-count', 'after draining');
  const after = observers.map(listener => listener.takeRecords().length);
  for (const listener of observers) listener.disconnect();
  observer.observe(counter, {attributes: true});
  for (let i = 0; i < 1100; i++) counter.setAttribute('data-count', i);
  const single = observer.takeRecords().length;
  observer.disconnect();
  return [counts.reduce((sum, count) => sum + count, 0), after, single];
 })())`)), [4096, [1, 1, 1, 1, 1], 1024], 'record queues are bounded and recover after draining');

 console.log('Web MutationObserver host tests passed.');
}

main().catch(error => {
 console.error(error);
 process.exitCode = 1;
});
