'use strict';
const assert = require('node:assert/strict');
const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');
const { spawnSync } = require('node:child_process');
const { test } = require('node:test');
const { importProject } = require('../tools/import_we.cjs');

const cliFile = path.resolve(__dirname, '../tools/import_we.cjs');
function fixture(t) {
  const parent = fs.realpathSync(os.tmpdir());
  const root = fs.mkdtempSync(path.join(parent, 'we-webgl-test-'));
  const project = path.join(root, 'project');
  const out = path.join(root, 'bundle.lsw');
  fs.mkdirSync(project);
  t.after(() => {
    assert.equal(path.dirname(fs.realpathSync(root)), parent);
    assert(!fs.lstatSync(root).isSymbolicLink());
    fs.rmSync(root, { recursive: true });
  });
  const write = (name, text) => fs.writeFileSync(path.join(project, name), text);
  function script(source, type = '') {
    write('app.js', source);
    write('index.html', '<canvas></canvas><script ' + type + ' src="app.js"></script>');
  }
  function cli(...args) {
    return spawnSync(process.execPath, [cliFile, project, '--out', out, ...args], { encoding: 'utf8' });
  }
  write('project.json', JSON.stringify({ type: 'web', title: 'WebGL opt-in fixture', file: 'index.html' }));
  return { write, script, cli, out, run: options => importProject(project, { scratchRoot: root, ...options }) };
}

test('requires explicit WebGL 2 opt-in and emits the same schema 42 from the CLI and API', t => {
  const f = fixture(t);
  const source = "const gl = document.querySelector('canvas').getContext('webgl2'); throw Error('never execute during import');";
  f.script(source);
  const refused = f.cli();
  assert.equal(refused.status, 1);
  assert.match(refused.stderr, /WebGL source requires --webgl/);
  assert(!fs.existsSync(f.out));
  const accepted = f.cli('--webgl');
  assert.equal(accepted.status, 0, accepted.stderr);
  let result = f.run({ webgl: true });
  assert.equal(result.manifest.version, 42);
  assert.equal(result.manifest.web.context, 'webgl2');
  assert.equal(result.manifest.web.scripts[0].source, source);
  assert.deepEqual(fs.readFileSync(f.out), result.bundle);
  assert.match(result.report.warnings.join('\n'), /Experimental WebGL source imported/);
  assert.throws(() => f.run({ webgl: 'true' }), /webgl must be boolean/);

  f.script("const name = 'web' + 'gl2'; document.querySelector('canvas').getContext(name);");
  result = f.run({ webgl: true, webGpuResolution: '640x360' });
  assert.equal(result.manifest.version, 42);
  assert.equal(result.manifest.web.context, 'webgl2');
  assert.equal(result.manifest.web.gpuResolution, '640x360');
  const legacy = f.run();
  assert.equal(legacy.manifest.version, 9);
  assert(!Object.hasOwn(legacy.manifest.web, 'context'));
  f.write('project.json', JSON.stringify({ type: 'scene', file: 'scene.json' }));
  assert.throws(() => f.run({ webgl: true }), /WebGL is supported only for web projects/);
});

test('preserves script data blocks and imports only JavaScript script types', t => {
  const f = fixture(t);
  const data = [
    '<ScRiPt id="config" type="application/json" src="https://example.invalid/config.js">{"markup":"<link rel=stylesheet href=missing.css>","text":"&amp;"}</ScRiPt >',
    '<script id="vertex" type="x-shader/x-vertex">\n// Worker() importScripts()\nvoid main() {\n  gl_Position = vec4(0.0);\n}\n</script>',
    '<script id="view" type="text/html"><div class="item">&lt;</div></script>',
    '<script type="text/javascript; charset=utf-8" src="missing.js">data</script>',
    '<script type=" importmap " src="missing.js">data</script>',
    '<script type=" " src="missing.js">data</script>',
    '<script type=\u00a0text/javascript src="missing.js">data</script>',
    '<script language=" javascript " src="missing.js">data</script>',
    '<script language="vbscript" src="missing.js">data</script>',
    '<script type="IMPORTMAP" src="missing.js">{"imports":{}}</script>',
    '<script type="SpeculationRules" src="missing.js">{"prefetch":[]}</script>',
  ].join('\n');
  const classic = [
    '<script language="JavaScript1.5">let legacy = 1;</script>',
    '<script type="" language="vbscript">let explicit = 2;</script>',
    '<script type="\t Text/X-EcmaScript &#10;">let mime = 3;</script>',
    '<script language>let defaultClassic = 4;</script>',
  ].join('');
  f.write('index.html', '<canvas></canvas>\n' + data + classic);
  const { manifest } = f.run();
  assert.equal(manifest.web.html, '<canvas></canvas>\n' + data);
  assert.deepEqual(manifest.web.scripts.map(s => s.source), [
    'let legacy = 1;',
    'let explicit = 2;',
    'let mime = 3;',
    'let defaultClassic = 4;',
  ]);
  assert.match(manifest.warnings.join('\n'), /Preserved script type="importmap"/);
  assert.match(manifest.warnings.join('\n'), /Preserved script type="speculationrules"/);
});

test('requires explicit opt-in for WebGL 1 context requests and constructor references', t => {
  const f = fixture(t);
  for (const source of [
    "canvas.getContext('webgl');",
    "canvas.getContext?.('experimental-webgl');",
    'const available = typeof WebGLRenderingContext !== "undefined";',
  ]) {
    f.script(source);
    assert.throws(() => f.run(), /WebGL source requires --webgl/);
    const result = f.run({ webgl: true });
    assert.equal(result.manifest.version, 42);
    assert.equal(result.manifest.web.context, 'webgl2');
    assert.equal(result.manifest.web.scripts[0].source, source);
  }
  f.script("canvas.getContext('webgl');");
  const accepted = f.cli('--webgl');
  assert.equal(accepted.status, 0, accepted.stderr);
  assert.deepEqual(fs.readFileSync(f.out), f.run({ webgl: true }).bundle);
});

test('rejects experimental-webgl2 and preserves the worker restrictions and guarded fallback source', t => {
  const f = fixture(t);
  f.script("canvas.getContext('experimental-webgl2');");
  const refused = f.cli('--webgl');
  assert.equal(refused.status, 1);
  assert.match(refused.stderr, /The experimental-webgl2 context name is unsupported/);
  for (const source of [
    "importScripts('worker.js');",
    "const worker = new window.SharedWorker('worker.js');",
    "navigator.serviceWorker.register('worker.js');",
  ]) {
    f.script(source);
    assert.throws(() => f.run(), /Web workers and importScripts are unsupported/);
    assert.throws(() => f.run({ webgl: true }), /Web workers and importScripts are unsupported/);
  }
  const fallback = "try { new Worker('warm.worker.js'); } catch (error) { warmLocally(); }";
  f.script(fallback);
  assert.throws(() => f.run(), /Web workers and importScripts are unsupported/);
  assert.equal(f.run({ webgl: true }).manifest.web.scripts[0].source, fallback);
  f.script("import './extra.js';");
  assert.throws(() => f.run({ webgl: true }), /module imports unsupported in classic scripts/);
  f.script('x'.repeat(3 * 1024 * 1024 + 1));
  assert.throws(() => f.run({ webgl: true }), /WebGL classic script exceeds 3 MiB: app.js/);
  assert(!fs.existsSync(f.out));
});

test('admits exactly 3 MiB of UTF-8 classic WebGL source within the manifest budget', t => {
  const f = fixture(t);
  const maximum = 3 * 1024 * 1024;
  const footer = "*/canvas.getContext('webgl2');";
  const fill = maximum - Buffer.byteLength('/*' + footer);
  const source = '/*' + 'é'.repeat(Math.floor(fill / 2)) + (fill % 2 ? 'x' : '') + footer;
  f.script(source);
  const result = f.run({ webgl: true });
  assert.equal(result.manifest.web.scripts[0].source, source);
  assert.equal(Buffer.byteLength(result.manifest.web.scripts[0].source), maximum);
  assert.throws(() => f.run(), /WebGL source requires --webgl/);
  f.script(source + 'x');
  assert.throws(() => f.run({ webgl: true }), /WebGL classic script exceeds 3 MiB: app.js/);
  f.script(source);
  f.write('extra.js', '/*' + 'x'.repeat(1024 * 1024 - 4) + '*/');
  f.write('index.html', '<canvas></canvas><script src="app.js"></script><script src="extra.js"></script>');
  assert.throws(() => f.run({ webgl: true }), /Manifest exceeds 4MiB/);
});

test('retains schema 42 when local modules and fetch resources are packaged', t => {
  const f = fixture(t);
  f.script("import './extra.js'; canvas.getContext('webgl2');", 'type="module"');
  f.write('extra.js', 'export {};');
  f.write('example.json', '{}');
  assert.throws(() => f.run(), /WebGL source requires --webgl/);
  const result = f.run({ webgl: true });
  assert.equal(result.manifest.version, 42);
  assert.equal(result.manifest.web.context, 'webgl2');
  assert.deepEqual(result.manifest.web.modules.entries, ['app.js']);
  assert.deepEqual(result.manifest.web.resources, [{ name: 'example.json', type: 'application/json', text: '{}' }]);
  f.write('extra.js', "new SharedWorker('worker.js');");
  assert.throws(() => f.run({ webgl: true }), /Web workers and importScripts are unsupported/);
});

test('extracts only active scripts and preserves inert markup', t => {
  const f = fixture(t);
  const inert = [
    '<!-- <script src="comment.js"></script> -->',
    '<textarea><script src="textarea.js"></script></textarea>',
    '<div title="<script src=attribute.js></script>"></div>',
    '<template><template><script type="module" src="nested.js"></script></template>',
    '<script src="template.js"></script></template>',
  ].join('');
  const classic = 'window.loaded = true;';
  f.write('active.js', 'export {};');
  f.write('index.html', inert + '<script>' + classic + '</script><script type="module" src="active.js"></script>');
  const { web } = f.run().manifest;
  assert.equal(web.html, inert);
  assert.deepEqual(web.scripts, [{ name: 'inline-0.js', source: classic }]);
  assert.deepEqual(web.modules.entries, ['active.js']);

  f.write('index.html', inert + '<script src="missing.js">');
  assert.throws(() => f.run(), /Unparsed script tag unsupported/);
  f.write('index.html', inert + '<script src="missing.js');
  assert.throws(() => f.run(), /Unparsed script tag unsupported/);
});
