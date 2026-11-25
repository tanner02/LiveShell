'use strict';
const assert = require('node:assert/strict');
const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');
const { test } = require('node:test');
const { importProject } = require('../tools/import_we.cjs');

const entry = 'site/index.html';
const fileLimit = 256 * 1024;
const manifestLimit = 4 * 1024 * 1024;
const moduleTag = relative => '<script type="module" src="' + relative + '"></script>';
function fixture(t) {
  const parent = fs.realpathSync(os.tmpdir());
  const root = fs.mkdtempSync(path.join(parent, 'we-web-modules-test-'));
  const folder = path.join(root, 'project');
  fs.mkdirSync(folder);
  t.after(() => {
    assert.equal(path.dirname(fs.realpathSync(root)), parent);
    assert(!fs.lstatSync(root).isSymbolicLink());
    fs.rmSync(root, { recursive: true });
  });
  function write(name, input) {
    const file = path.join(folder, name);
    fs.mkdirSync(path.dirname(file), { recursive: true });
    fs.writeFileSync(file, input);
  }
  write('project.json', JSON.stringify({ type: 'web', title: 'Module fixture', file: entry }));
  return { root, folder, write, run: options => importProject(folder, { scratchRoot: root, ...options }) };
}

test('packs ordered roots, executes none during import, and preserves exact dependency text', t => {
  const f = fixture(t);
  f.write(entry, '<canvas></canvas>' +
    moduleTag('./main.js?v=1') +
    '<script>globalThis.classic = "before all modules";</script>' +
    '<script type=" MODULE ">import "../helper.mjs"; globalThis.雪 = "🚀";</script>' +
    moduleTag('main.js#duplicate') + moduleTag('../helper.mjs') +
    '<script>globalThis.classic += "!";</script>');
  const main = '\ufeffimport { value } from "../helper.mjs";\r\nthrow Error(value);';
  const helper = 'export const value = "never executed by the importer";';
  f.write('site/main.js', main);
  f.write('helper.mjs', helper);
  f.write('site/__liveshell_inline_module_0.mjs', 'export {};');
  f.write('site/__liveshell_inline_module_1.mjs/child.js', 'export {};');
  f.write('optional/Read Me.JS', 'export {};');
  f.write('optional/invalid.mjs', Buffer.from([0xc0, 0xaf]));
  f.write('optional/data.json', '{"use":"fetch"}');
  const { manifest, report } = f.run({ webGpuResolution: '640x360' });
  assert.equal(manifest.version, 41);
  assert.equal(manifest.web.gpuResolution, '640x360');
  assert.deepEqual(manifest.web.scripts, [
    { name: 'inline-0.js', source: 'globalThis.classic = "before all modules";' },
    { name: 'inline-1.js', source: 'globalThis.classic += "!";' },
  ]);
  assert.deepEqual(manifest.web.modules, {
    entries: ['site/main.js', 'site/__liveshell_inline_module_2.mjs', 'helper.mjs'],
    sources: [
      { name: 'site/main.js', source: main },
      { name: 'site/__liveshell_inline_module_2.mjs', source: 'import "../helper.mjs"; globalThis.雪 = "🚀";' },
      { name: 'helper.mjs', source: helper },
      { name: 'optional/Read Me.JS', source: 'export {};' },
      { name: 'site/__liveshell_inline_module_0.mjs', source: 'export {};' },
      { name: 'site/__liveshell_inline_module_1.mjs/child.js', source: 'export {};' },
    ],
  });
  assert.deepEqual(manifest.web.resources, [{ name: 'optional/data.json', type: 'application/json', text: '{"use":"fetch"}' }]);
  assert.equal(manifest.web.html, '<canvas></canvas>');
  assert.match(report.warnings.join('\n'), /invalid UTF-8.*optional\/invalid.mjs/);
});

test('rejects missing, external, escaping, malformed or oversized required roots', t => {
  const f = fixture(t);
  for (const [name, reason] of [
    ['missing.mjs', /Missing local Web module root/],
    ['https://example.invalid/module.js', /External resource origin/],
    ['../../escape.js', /Unsafe asset path/],
    ['root.txt', /Invalid local Web module root path/],
  ]) {
    f.write(entry, moduleTag(name));
    assert.throws(f.run, reason);
  }
  f.write(entry, moduleTag('root.mjs'));
  f.write('site/root.mjs', Buffer.from([0xff]));
  assert.throws(f.run, /Required Web module.*invalid UTF-8/);
  f.write('site/root.mjs', 'x'.repeat(fileLimit + 1));
  assert.throws(f.run, /Required Web module.*256 KiB per-source limit/);
  f.write(entry, '<script type="module">' + 'é'.repeat(fileLimit / 2 + 1) + '</script>');
  assert.throws(f.run, /Required Web module.*256 KiB per-source limit/);
  f.write(entry, Buffer.concat([Buffer.from('<script type="module">'), Buffer.from([0xff]), Buffer.from('</script>')]));
  assert.throws(f.run, /Inline Web module HTML requires valid UTF-8/);
  f.write(entry, '<script type="module">export {};</script>'.repeat(129));
  assert.throws(f.run, /Too many required Web module roots/);
});

test('loads required roots before capped optional files and records limits without failing', t => {
  const count = fixture(t);
  count.write(entry, moduleTag('z-required.mjs'));
  count.write('site/z-required.mjs', 'export {};');
  for (let i = 0; i < 129; i++) count.write('lib/' + String(i).padStart(3, '0') + '.js', '');
  const counted = count.run();
  assert.equal(counted.manifest.web.modules.sources.length, 128);
  assert.equal(counted.manifest.web.modules.sources[0].name, 'site/z-required.mjs');
  assert.equal(counted.manifest.web.modules.sources.at(-1).name, 'lib/126.js');
  assert.match(counted.report.warnings.join('\n'), /128-source limit.*lib\/127.js/);

  const bytes = fixture(t);
  bytes.write(entry, moduleTag('required.mjs'));
  bytes.write('site/required.mjs', 'é'.repeat(fileLimit / 2));
  for (let i = 0; i < 8; i++) bytes.write('lib/' + i + '.mjs', 'x'.repeat(fileLimit));
  bytes.write('lib/too-big.js', 'x'.repeat(fileLimit + 1));
  const sized = bytes.run();
  assert.equal(sized.manifest.web.modules.sources.length, 8);
  assert.equal(sized.manifest.web.modules.sources.reduce((sum, module) => sum + Buffer.byteLength(module.source), 0), 2 * 1024 * 1024);
  assert.match(sized.report.warnings.join('\n'), /2 MiB aggregate module limit.*lib\/7.mjs/);
  assert.match(sized.report.warnings.join('\n'), /256 KiB per-source limit.*lib\/too-big.js/);
});

test('accounts for JSON escaping as optional module candidates approach the manifest limit', t => {
  const f = fixture(t);
  const html = moduleTag('required.mjs');
  f.write(entry, html);
  f.write('site/required.mjs', 'export {};');
  const baseline = f.run();
  const remaining = manifestLimit - baseline.bundle.readUInt32LE(8);
  f.write(entry, html + 'x'.repeat(remaining - 512));
  f.write('a-large.mjs', '\0'.repeat(1024));
  f.write('z-small.mjs', 'export {};');
  const fitted = f.run();
  assert.deepEqual(fitted.manifest.web.modules.sources.map(record => record.name), ['site/required.mjs', 'z-small.mjs']);
  assert.match(fitted.report.warnings.join('\n'), /insufficient space.*a-large.mjs/);
  f.write(entry, html + 'x'.repeat(remaining + 1));
  assert.throws(f.run, /Required Web module.*manifest or bundle has insufficient space/);
});

test('module roots cannot read through project symlinks or the assets fallback', t => {
  const f = fixture(t);
  const outside = path.join(f.root, 'outside');
  fs.mkdirSync(path.join(outside, 'site'), { recursive: true });
  fs.writeFileSync(path.join(outside, 'site', 'external.mjs'), 'export {};');
  f.write(entry, moduleTag('external.mjs'));
  assert.throws(() => f.run({ assets: outside }), /Missing local Web module root/);
  try {
    fs.symlinkSync(path.join(outside, 'site'), path.join(f.folder, 'linked'), process.platform === 'win32' ? 'junction' : 'dir');
  } catch (error) {
    if (error.code === 'EPERM') { t.skip('symlink creation unavailable'); return; }
    throw error;
  }
  f.write(entry, moduleTag('../linked/external.mjs'));
  assert.throws(f.run, /Missing local Web module root/);
});
