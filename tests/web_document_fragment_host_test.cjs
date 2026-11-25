'use strict';

const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const vm = require('node:vm');

const boot = fs.readFileSync(path.join(__dirname, '../src/liveshell_web_boot.hpp'), 'utf8')
 .split('R"LSWEB(')[1].split(')LSWEB"')[0];
const surfaces = new Map();
const context = vm.createContext({
 __ls_new: (width, height) => {
  const handle = surfaces.size + 1;
  surfaces.set(handle, [width, height]);
  return handle;
 },
 __ls_size: (handle, width, height) => {
  if (width !== undefined) surfaces.set(handle, [width, height]);
  return surfaces.get(handle);
 },
});
const run = source => vm.runInContext(source, context);
const result = source => JSON.parse(run('JSON.stringify(' + source + ')'));

run(boot);
run(`
 __ls_initDom('<body><main id="stage"><i id="left"></i><i id="right"></i></main></body>');
 const stage = document.getElementById('stage');
 const left = document.getElementById('left');
 const right = document.getElementById('right');
 const fragment = document.createDocumentFragment();
 const first = document.createElement('p');
 first.id = 'first';
 const nested = document.createElement('span');
 nested.className = 'label';
 nested.textContent = 'label';
 first.appendChild(nested);
 const text = document.createTextNode('middle');
 const comment = document.createComment('anchor');
 const last = document.createElement('p');
 last.id = 'last';
 for (const node of [first, text, comment, last]) fragment.appendChild(node);
 const describeNode = node => node ? node.id || node.nodeName : null;
 const describeRecord = record => [
  record.target === fragment ? '#fragment' : describeNode(record.target),
  Array.from(record.addedNodes, describeNode), Array.from(record.removedNodes, describeNode),
  describeNode(record.previousSibling), describeNode(record.nextSibling),
 ];
 const observer = new MutationObserver(() => {});
 observer.observe(fragment, {childList: true});
 observer.observe(stage, {childList: true});
`);

assert.equal(run(`
 new DocumentFragment().ownerDocument === document &&
 fragment instanceof DocumentFragment && fragment instanceof Node &&
 fragment.nodeType === Node.DOCUMENT_FRAGMENT_NODE && fragment.nodeName === '#document-fragment' &&
 fragment.ownerDocument === document && fragment.parentNode === null && !fragment.isConnected &&
 first.parentNode === fragment && first.parentElement === null && !first.isConnected &&
 fragment.children.length === 2 && fragment.firstElementChild === first && fragment.lastElementChild === last
`), true);
assert.equal(run(`
 fragment.querySelector('.label') === nested && fragment.getElementById('last') === last &&
 document.querySelector('#first') === null && fragment.textContent === 'labelmiddle'
`), true);
assert.deepEqual(result("Array.from(fragment.querySelectorAll('p'), node => node.id)"), ['first', 'last']);
assert.equal(run(`
 const shallow = fragment.cloneNode(false);
 const deep = fragment.cloneNode(true);
 const imported = document.importNode(fragment, true);
 shallow instanceof DocumentFragment && shallow.childNodes.length === 0 &&
 deep instanceof DocumentFragment && imported instanceof DocumentFragment &&
 deep !== fragment && imported !== deep &&
 deep.firstChild !== first && deep.querySelector('.label') !== nested &&
 deep.querySelector('.label').textContent === 'label' &&
 imported.firstChild.ownerDocument === document && imported.childNodes.length === 4 &&
 imported.childNodes[1].textContent === 'middle' && imported.childNodes[2].data === 'anchor' &&
 fragment.firstChild === first && first.parentNode === fragment
`), true);

assert.throws(() => run('stage.insertBefore(fragment, first)'), {name: 'NotFoundError'});
assert.throws(() => run('nested.appendChild(fragment)'), {name: 'HierarchyRequestError'});
assert.throws(() => run('fragment.appendChild(fragment)'), {name: 'HierarchyRequestError'});
assert.equal(run(`
 fragment.childNodes.length === 4 && first.parentNode === fragment &&
 stage.childNodes.length === 2 && observer.takeRecords().length === 0
`), true);
assert.equal(run(`
 const crowded = document.createElement('div');
 for (let index = 0; index < 4094; index++) crowded.appendChild(document.createComment(''));
 crowded.childNodes.length
`), 4094);
assert.throws(() => run('crowded.appendChild(fragment)'), /child node limit/);
assert.equal(run(`
 crowded.childNodes.length === 4094 && fragment.childNodes.length === 4 &&
 first.parentNode === fragment && last.parentNode === fragment && observer.takeRecords().length === 0
`), true);

assert.equal(run('stage.insertBefore(fragment, right) === fragment'), true);
assert.deepEqual(result('Array.from(stage.childNodes, describeNode)'), [
 'left', 'first', '#text', '#comment', 'last', 'right',
]);
assert.equal(run(`
 fragment.childNodes.length === 0 && fragment.parentNode === null &&
 first.parentNode === stage && first.parentElement === stage && first.isConnected &&
 text.previousSibling === first && comment.nextSibling === last &&
 document.getElementById('first') === first && fragment.querySelector('p') === null
`), true);
assert.deepEqual(result('observer.takeRecords().map(describeRecord)'), [
 ['#fragment', [], ['first', '#text', '#comment', 'last'], null, null],
 ['stage', ['first', '#text', '#comment', 'last'], [], 'left', 'right'],
]);
assert.equal(run('stage.appendChild(fragment) === fragment && observer.takeRecords().length === 0'), true);

run(`
 __ls_initDom('<body><template id="outer"><div id="stored">hello<canvas id="stored-canvas" width="64" height="32"></canvas></div>' +
  '<style>#visible{width:73px}</style>' +
  '<template id="inner"><b id="nested-stored">nested</b></template></template><p id="visible">outside</p></body>');
 const outer = document.getElementById('outer');
 const inner = outer.content.querySelector('#inner');
 const stored = outer.content.querySelector('#stored');
 const storedCanvas = outer.content.querySelector('#stored-canvas');
`);
assert.equal(run(`
 outer instanceof HTMLTemplateElement && outer.content instanceof DocumentFragment &&
 outer.content === outer.content && outer.childNodes.length === 0 && outer.content.parentNode === null &&
 outer.querySelector('#stored') === null && document.querySelector('#stored') === null &&
 document.getElementById('visible').textContent === 'outside' &&
 stored.parentNode === outer.content && !stored.isConnected && outer.textContent === '' &&
 inner instanceof HTMLTemplateElement && inner.childNodes.length === 0 &&
 outer.content.querySelector('#nested-stored') === null &&
 inner.content.querySelector('#nested-stored').textContent === 'nested'
`), true);
assert.equal(run('__ls_layers().length'), 0);
assert.equal(surfaces.size, 0, 'parsing inert template content should not allocate a canvas surface');
assert.notEqual(run('getComputedStyle(document.getElementById("visible")).width'), '73px');
assert.equal(run(`
 const templateClone = outer.cloneNode(true);
 const templateShallow = outer.cloneNode(false);
 const templateImport = document.importNode(outer, true);
 const clonedCanvas = templateClone.content.querySelector('#stored-canvas');
 templateClone instanceof HTMLTemplateElement && templateClone.content !== outer.content &&
 templateClone.childNodes.length === 0 && templateClone.content.querySelector('#stored') !== stored &&
 templateClone.content.querySelector('#inner').content.querySelector('#nested-stored').textContent === 'nested' &&
 templateShallow.content.childNodes.length === 0 && templateImport.content.querySelector('#stored') !== stored &&
 clonedCanvas.width === 64 && clonedCanvas.height === 32
`), true);
assert.equal(surfaces.size, 0, 'cloning and importing template content should defer the canvas surface');
run(`
 const cloneMount = document.createElement('div');
 cloneMount.appendChild(templateClone.content);
`);
assert.equal(run('__ls_layers().length'), 0);
assert.equal(surfaces.size, 0, 'moving the clone into an unmounted element should keep its canvas deferred');
run('document.body.appendChild(cloneMount)');
assert.equal(run('__ls_layers().length'), 1);
assert.deepEqual([...surfaces.values()], [[64, 32]]);
assert.equal(run('getComputedStyle(document.getElementById("visible")).width'), '73px');
run('cloneMount.remove()');
assert.equal(run('__ls_layers().length'), 0);
assert.notEqual(run('getComputedStyle(document.getElementById("visible")).width'), '73px');
assert.equal(run(`
 const created = document.createElement('template');
 created.content.appendChild(document.createElement('em'));
 created instanceof HTMLTemplateElement && created.content.firstChild.nodeName === 'EM' &&
 created.firstChild === null && created.querySelector('em') === null
`), true);
assert.throws(() => run('outer.content.appendChild(outer)'), {name: 'HierarchyRequestError'});
assert.equal(run('outer.parentNode === document.body && outer.content.firstChild === stored'), true);
assert.equal(run(`
 document.body.appendChild(outer.content) === outer.content && outer.content.childNodes.length === 0 &&
 stored.isConnected && storedCanvas.isConnected && document.getElementById('stored') === stored &&
 document.querySelector('#nested-stored') === null
`), true);
assert.equal(run('__ls_layers().length'), 1);

async function testMediaActivation() {
 run(`
  __ls_configureImages('index.html', []);
  __ls_initDom('<body><template id="media"><img id="stored-image" src="missing.png"></template></body>');
  const media = document.getElementById('media');
  const storedImage = media.content.querySelector('#stored-image');
  let errors = 0;
  storedImage.addEventListener('error', () => errors++);
  __ls_tick(0);
 `);
 assert.equal(run('errors'), 0, 'authored images in template content should remain inert');
 assert.equal(run('storedImage.getAttribute("src")'), 'missing.png');
 run('document.body.appendChild(media.content)');
 await new Promise(resolve => setImmediate(resolve));
 run('__ls_tick(0)');
 assert.equal(run('errors'), 1, 'mounting template content should activate the authored image source');
}

testMediaActivation().then(() => {
 console.log('DocumentFragment and template host tests passed');
}).catch(error => {
 console.error(error);
 process.exitCode = 1;
});
