'use strict';

const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const vm = require('node:vm');

const boot = fs.readFileSync(path.join(__dirname, '../src/liveshell_web_boot.hpp'), 'utf8')
 .split('R"LSWEB(')[1].split(')LSWEB"')[0];
let surfaces = 0;
const context = vm.createContext({
 __ls_new: () => ++surfaces,
 __ls_size: () => [300, 150],
});
const run = source => vm.runInContext(source, context);
const result = source => JSON.parse(run('JSON.stringify(' + source + ')'));

const json = '\n{"label":"<canvas id=ghost>&amp;","message":"</script-data>"}\n';
const shader = '\n// <canvas id=ghost> &amp;\nvoid main() { if (1 < 2) { gl_FragColor = vec4(1.0); } }\n';
const javascript = 'globalThis.scriptDataRan = true;';
const html = '<html><head><script id="config" type="application/json">' + json + '</script></head>' +
 '<body><script id="shader" type="x-shader/x-fragment">' + shader + '</ScRiPt>' +
 '<script id="plain">' + javascript + '</script>' +
 '<template id="outer"><script id="stored" type="application/json">' + json + '</script>' +
 '<template id="inner"><script id="nested-shader" type="x-shader/x-fragment">' + shader +
 '</script><script id="nested-plain">' + javascript + '</script></template></template></body></html>';

run(boot);
run(`
 __ls_initDom(${JSON.stringify(html)});
 const config = document.getElementById('config');
 const shader = document.querySelector('script#shader');
 const plain = document.getElementById('plain');
 const outer = document.getElementById('outer');
 const stored = outer.content.getElementById('stored');
 const inner = outer.content.querySelector('#inner');
 const nestedShader = inner.content.querySelector('script#nested-shader');
 const nestedPlain = inner.content.getElementById('nested-plain');
`);

assert.equal(run('config.parentNode === document.head && shader.parentNode === document.body'), true);
assert.deepEqual(result("Array.from(document.querySelectorAll('script'), node => node.id)"), [
 'config', 'shader', 'plain',
]);
assert.equal(run(`
 document.querySelector('#stored') === null &&
 document.querySelector('#nested-shader') === null &&
 outer.content.getElementById('nested-shader') === null
`), true);
for (const [node, expected] of [
 ['config', json], ['shader', shader], ['plain', javascript], ['stored', json],
 ['nestedShader', shader], ['nestedPlain', javascript],
]) {
 assert.equal(run(node + '.text'), expected, node + ' preserves exact script data in .text');
 assert.equal(run(node + '.textContent'), expected, node + ' preserves exact script data in .textContent');
}
assert.deepEqual(result('JSON.parse(config.text)'), {
 label: '<canvas id=ghost>&amp;',
 message: '</script-data>',
});
assert.equal(run("shader.getAttribute('type')"), 'x-shader/x-fragment');
assert.equal(run("shader instanceof HTMLScriptElement && shader.type === 'x-shader/x-fragment'"), true);
assert.equal(run("document.querySelector('#ghost') === null"), true);
assert.equal(run('__ls_layers().length'), 0);
assert.equal(surfaces, 0);

run(`
 const clone = outer.cloneNode(true);
 const clonedInner = clone.content.querySelector('#inner');
 const clonedShader = clonedInner.content.querySelector('#nested-shader');
`);
assert.equal(run('clonedShader !== nestedShader'), true);
assert.equal(run('clonedShader.text'), shader);
assert.equal(run('clonedShader.textContent'), shader);
run('document.body.appendChild(clonedInner.content)');
assert.equal(run("document.getElementById('nested-shader') === clonedShader"), true);
assert.equal(run('typeof globalThis.scriptDataRan'), 'undefined');
run("const dynamic = document.createElement('script'); dynamic.type='application/json'; dynamic.text='raw &amp; <tag>'; document.body.appendChild(dynamic)");
assert.equal(run("dynamic.textContent === 'raw &amp; <tag>' && dynamic.getAttribute('type') === 'application/json'"), true);
assert.equal(run('__ls_layers().length'), 0);
assert.equal(surfaces, 0);
