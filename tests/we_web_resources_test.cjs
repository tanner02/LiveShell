'use strict';
const assert = require('node:assert/strict');
const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');
const { test } = require('node:test');
const { createContext, runInContext } = require('node:vm');
const { importProject } = require('../tools/import_we.cjs');
const { collectWebResources } = require('../tools/we_web_resources.cjs');
const { discoverWebProjectFiles } = require('../tools/we_web_images.cjs');

const manifestLimit = 4 * 1024 * 1024;
const perFileLimit = 256 * 1024;
const entry = 'site/index.html';
const png = Buffer.from('iVBORw0KGgoAAAANSUhEUgAAAAEAAAACCAYAAACZgbYnAAAAEklEQVR4nGM4kWLUwMCjZPEfABCVA0TgY5e0AAAAAElFTkSuQmCC', 'base64');
function webHost(html, images, viewport = {}) {
  const boot = fs.readFileSync(path.join(__dirname, '../src/liveshell_web_boot.hpp'), 'utf8')
    .split('R"LSWEB(')[1].split(')LSWEB"')[0];
  const context = createContext({
    ...viewport,
    __ls_asset: id => ({ id, width: 40, height: 20 }),
    __ls_new: (width, height) => ({ id: 'canvas', width, height }),
    __ls_size: handle => [handle.width, handle.height],
  });
  runInContext(boot, context);
  context.__ls_configureImages(entry, images);
  context.__ls_initDom(html);
  return context;
}

function fixture(t) {
  const parent = fs.realpathSync(os.tmpdir());
  const root = fs.mkdtempSync(path.join(parent, 'we-web-resources-test-'));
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
  write('project.json', JSON.stringify({ type: 'web', title: 'Local text fixture', file: entry }));
  write(entry, '<canvas></canvas>');
  return { folder, root, write, run: options => importProject(folder, { scratchRoot: root, ...options }) };
}

test('retains exact portable names, UTF-8 text and MIME without executing resources', t => {
  const f = fixture(t);
  f.write(entry, '<style>canvas{opacity:1}</style><canvas></canvas><link rel="stylesheet" href="chart.css">');
  const values = [
    ['data/Color chart.CSV', 'text/csv', 'value,é\r\n1,雪\r\n'],
    ['data/星 #%.JSON', 'application/json', '\ufeff{"text":"🚀"}\r\n'],
    ['site/chart.css', 'text/css', 'canvas { width:100%; }'],
    ['site/details.htm', 'text/html', '<script>throw Error("not executed")</script>'],
    ['site/guide.txt', 'text/plain', 'empty lines\n\n'],
    ['site/invalid-image.svg', 'image/svg+xml', '<svg'],
    ['site/meta.xml', 'application/xml', '<item value="λ"/>'],
    ['site/palette.FRAG', 'text/plain', 'void main() {}\n'],
  ];
  for (const [name, , text] of values) f.write(name, text);
  f.write('site/invalid.json', Buffer.from([0xc0,0xaf]));
  f.write('site/opaque.bin', Buffer.from('valid, but not an eligible extension'));
  f.write('site/unused.js', 'throw Error("not executed")');
  const imported = f.run({ webGpuResolution: '640x360' });
  assert.equal(imported.manifest.version, 40);
  assert.equal(imported.manifest.web.gpuResolution, '640x360');
  assert.equal(imported.manifest.web.css[0].name, 'site/chart.css');
  assert.deepEqual(imported.manifest.web.resources, values.map(([name, type, text]) => ({ name, type, text })));
  assert.deepEqual(JSON.parse(imported.bundle.toString('utf8', 12, 12 + imported.bundle.readUInt32LE(8))), imported.manifest);
  assert.equal(imported.manifest.web.scripts.length, 0);
  assert.match(imported.report.warnings.join('\n'), /invalid UTF-8.*site\/invalid.json/);
  assert(imported.report.files.some(({ name, length }) => name === 'data/星 #%.JSON' && length === Buffer.byteLength(values[1][2])));
});

test('bundles PNG and JPEG source bytes separately from the decoded image assets', t => {
  const f = fixture(t);
  const jpeg = Buffer.from('/9j/4AAQSkZJRgABAQAAAQABAAD/2wBDAAgGBgcGBQgHBwcJCQgKDBQNDAsLDBkSEw8UHRofHh0aHBwgJC4nICIsIxwc' +
    'KDcpLDAxNDQ0Hyc5PTgyPC4zNDL/wAALCAABAAEBAREA/8QAFAABAAAAAAAAAAAAAAAAAAAAAP/EABQQAQAAAAAAAAAAAAAAAAAAAAD/2gAIAQEAAD8AP//Z', 'base64');
  const images = [
    ['data/My #%.PNG', 'image/png', png],
    ['data/gray.JPG', 'image/jpeg', jpeg],
    ['data/gray.jpeg', 'image/jpeg', jpeg],
  ];
  for (const [name, , bytes] of images) f.write(name, bytes);
  f.write('z/config.json', '{}');
  const { manifest, bundle } = f.run({ webGpuResolution: '1920x1080' });
  assert.equal(manifest.version, 106);
  const serialized = JSON.parse(bundle.toString('utf8', 12, 12 + bundle.readUInt32LE(8)));
  assert.deepEqual(serialized.web.resources, [
    { name: 'z/config.json', type: 'application/json', text: '{}' },
    ...images.map(([name, type, bytes]) => ({ name, type, base64: bytes.toString('base64') })),
  ]);
  for (const [index, [name, , bytes]] of images.entries()) {
    assert.deepEqual(Buffer.from(serialized.web.resources[index + 1].base64, 'base64'), bytes);
    assert(manifest.web.images.some(image => image.name === name));
  }
});

test('charges the binary schema version only when an image resource fits', t => {
  const f = fixture(t);
  const html = '<canvas></canvas>';
  f.write('picture.png', png);
  f.write('settings.txt', 'keep');
  const baseline = f.run();
  const remaining = manifestLimit - baseline.bundle.readUInt32LE(8);
  f.write(entry, html + 'x'.repeat(remaining));
  const exact = f.run();
  assert.equal(exact.manifest.version, 106);
  assert.equal(exact.bundle.readUInt32LE(8), manifestLimit);
  f.write(entry, html + 'x'.repeat(remaining + 1));
  const overflow = f.run();
  assert.equal(overflow.manifest.version, 40);
  assert.deepEqual(overflow.manifest.web.resources, [{ name: 'settings.txt', type: 'text/plain', text: 'keep' }]);
  assert.match(overflow.report.warnings.join('\n'), /insufficient space.*picture.png/);
});

test('bundles opaque texture containers and exposes exact bytes only with the new schema', async t => {
  const f = fixture(t);
  const textures = [
    ['site/art/block #%.DDS', Buffer.from([68, 68, 83, 32, 0, 128, 255])],
    ['site/art/mipped.KTX2', Buffer.from([0xab, 0x4b, 0x54, 0x58, 0x20, 0x32])],
    ['site/art/mipped.ktx', Buffer.from([0xab, 0x4b, 0x54, 0x58])],
    ['site/art/surface.basis', Buffer.alloc(0)],
  ];
  for (const [name, bytes] of textures) f.write(name, bytes);
  f.write('site/art/other.bin', Buffer.from([0, 255]));
  const { manifest } = f.run();
  assert.equal(manifest.version, 107);
  assert.deepEqual(manifest.web.images ?? [], []);
  assert.deepEqual(manifest.web.resources, textures.map(([name, bytes]) => ({
    name, type: 'application/octet-stream', base64: bytes.toString('base64'),
  })));

  const context = webHost(manifest.web.html, []);
  assert.throws(() => context.__ls_configureWebResources(entry, manifest.web.resources, true), /Invalid Web binary resource/);
  assert.throws(() => context.__ls_configureWebResources(entry, [
    { ...manifest.web.resources[0], name: 'site/art/other.bin' },
  ], true, true), /Invalid Web binary resource/);
  context.__ls_configureWebResources(entry, manifest.web.resources, true, true);
  function request(url, options) {
    const result = context.fetch(url, options);
    context.__ls_tick(0);
    return result;
  }
  for (const [name, bytes] of textures) {
    const url = 'art/' + encodeURIComponent(path.basename(name).toLowerCase()) + '?v=2';
    const response = await request(url);
    assert.equal(response.status, 200);
    assert.equal(response.headers.get('content-type'), 'application/octet-stream');
    assert.equal(response.headers.get('content-length'), String(bytes.length));
    assert.deepEqual(Buffer.from(await response.arrayBuffer()), bytes);
    const head = await request(url, { method: 'HEAD' });
    assert.equal(head.headers.get('content-length'), String(bytes.length));
    assert.equal((await head.arrayBuffer()).byteLength, 0);
  }
  assert.equal((await request('art/other.bin')).status, 404);
});

test('uses schema 107 only when an opaque texture resource fits', t => {
  const f = fixture(t);
  const html = '<canvas></canvas>';
  f.write('small.ktx', Buffer.from([0, 255]));
  f.write('picture.png', png);
  const baseline = f.run();
  f.write('oversize.dds', Buffer.alloc(perFileLimit + 1));
  const remaining = manifestLimit - baseline.bundle.readUInt32LE(8);
  f.write(entry, html + 'x'.repeat(remaining));
  const exact = f.run();
  assert.equal(exact.manifest.version, 107);
  assert.equal(exact.bundle.readUInt32LE(8), manifestLimit);
  assert.match(exact.report.warnings.join('\n'), /256 KiB per-resource.*oversize.dds/);

  f.write(entry, html + 'x'.repeat(remaining + 1));
  const overflow = f.run();
  assert.equal(overflow.manifest.version, 106);
  assert.deepEqual(overflow.manifest.web.resources.map(({ name }) => name), ['picture.png']);
  assert.match(overflow.report.warnings.join('\n'), /Web texture resource \(manifest or bundle has insufficient space\).*small.ktx/);
});

test('shares resource limits with image bytes after collecting text', t => {
  const f = fixture(t);
  for (let i = 0; i < 4; i++) f.write('a-' + i + '.jpg', Buffer.alloc(perFileLimit, i));
  f.write('a-oversize.png', Buffer.alloc(perFileLimit + 1));
  f.write('z.txt', 'text');
  const io = { safeName: name => name, warn() {} };
  const collect = () => {
    const warnings = [];
    const files = discoverWebProjectFiles(f.folder, io);
    const resources = collectWebResources(f.folder, files, entry, {
      read: file => fs.readFileSync(file.file),
      warn: warning => warnings.push(warning),
    }, manifestLimit, 1);
    return { resources, warnings: warnings.join('\n') };
  };
  const aggregate = collect();
  assert.deepEqual(aggregate.resources.map(resource => resource.name), ['z.txt', 'a-0.jpg', 'a-1.jpg', 'a-2.jpg']);
  assert.match(aggregate.warnings, /1 MiB aggregate.*a-3.jpg/);
  assert.match(aggregate.warnings, /256 KiB per-resource.*a-oversize.png/);
  for (let i = 0; i < 63; i++) f.write('z-' + i + '.txt', '');
  const count = collect();
  assert.equal(count.resources.length, 64);
  assert(count.resources.every(resource => Object.hasOwn(resource, 'text')));
  assert.match(count.warnings, /Skipped 5 Web image resources \(64-resource limit\)/);
});

test('linked CSS image paths use their own directory and keep media and source text', t => {
  const f = fixture(t);
  f.write(entry, '<link rel="stylesheet" href="theme/art/style.css" media="screen and (min-width: 300px)">' +
    '<link rel="stylesheet" href="theme/hidden.css" media="print"><canvas id="game"></canvas><div id="backdrop"></div>');
  const style = '/* keep url(example.png) */ #backdrop{position:fixed;inset:0;' +
    'background-image:URL(../My%20%23.png?v=2#part);background-position:center;background-size:contain;background-repeat:no-repeat}' +
    '.other{content:"url(fake.png)";mask-image:url(../../../../outside.png)}';
  f.write('site/theme/art/style.css', style);
  f.write('site/theme/hidden.css', '#game{opacity:0}');
  const { manifest, report } = f.run();
  assert.equal(manifest.version, 104);
  assert.equal(manifest.web.css[0].source, style);
  assert.equal(manifest.web.resources.find(row => row.name === 'site/theme/art/style.css').text, style);
  assert.match(manifest.web.html, /url\("file:\/\/\/wallpaper\/site\/theme\/My%20%23\.png\?v=2#part"\)/);
  assert.match(manifest.web.html, /\/\* keep url\(example\.png\) \*\//);
  assert.match(manifest.web.html, /content:"url\(fake\.png\)"/);
  assert.match(manifest.web.html, /mask-image:url\("about:invalid"\)/);
  assert.match(report.warnings.join('\n'), /out-of-project URL in stylesheet site\/theme\/art\/style\.css/);

  const context = webHost(manifest.web.html, [
    { name: 'site/theme/My #.png', asset: 'stylesheet-image', width: 40, height: 20 },
    { name: 'My #.png', asset: 'wrong-image', width: 40, height: 20 },
  ]);
  const layers = JSON.parse(JSON.stringify(context.__ls_layers()));
  assert.equal(layers[0][1], 1);
  assert.equal(layers[1][0], 'image');
  assert.equal(layers[1][3].id, 'stylesheet-image');
});

test('offline CSS imports keep nested paths, cascade, media and the document base', t => {
  const f = fixture(t);
  f.write(entry, '<head><base href="ui/"><link rel="stylesheet" href="theme/root.css" media="screen">' +
    '<style id="main">@import url("inline.css") all;#game{opacity:.75}</style>' +
    '<!-- <link rel="stylesheet" href="no.css"> --></head><body>' +
    '<template><style>@import "never.css";</style></template>' +
    '<textarea><link rel="stylesheet" href="absent.css"></textarea>' +
    '<canvas id="game"></canvas><div id="backdrop"></div></body>');
  const root = '@import url(../common/nested.css) screen, print;' +
    '@import "unavailable.css" print;#game{opacity:.4}';
  const nested = '/* @import "ignored.css"; */ @import "../theme/root.css";' +
    '#game{opacity:.3}#backdrop{position:fixed;inset:0;' +
    'background-image:url("art/My%20%23.png?v=2");background-position:center;' +
    'background-size:contain;background-repeat:no-repeat}';
  f.write('site/ui/theme/root.css', root);
  f.write('site/ui/common/nested.css', nested);
  f.write('site/ui/inline.css', '#game{opacity:.65}');
  const { manifest, report } = f.run();
  assert.equal(manifest.version, 104);
  assert.deepEqual(manifest.web.css.map(sheet => sheet.name), ['site/ui/theme/root.css', 'site/ui/common/nested.css', 'site/ui/inline.css']);
  assert.equal(manifest.web.css[1].source, nested);
  assert(manifest.web.resources.some(row => row.name === 'site/ui/common/nested.css' && row.text === nested));
  assert.match(manifest.web.html, /<style id="main">/);
  assert.match(manifest.web.html, /file:\/\/\/wallpaper\/site\/ui\/common\/art\/My%20%23\.png\?v=2/);
  assert.match(manifest.web.html, /opacity:\.3.*opacity:\.4.*opacity:\.65.*opacity:\.75/s);
  assert.match(report.warnings.join('\n'), /cycl/i);
  assert(!report.warnings.some(w => /unavailable|never\.css|ignored\.css|absent\.css/.test(w)));
  const context = webHost(manifest.web.html, [
    { name: 'site/ui/common/art/My #.png', asset: 'nested-image', width: 40, height: 20 },
  ]);
  const layers = JSON.parse(JSON.stringify(context.__ls_layers()));
  assert.equal(layers[0][1], .75);
  assert.equal(layers[1][3].id, 'nested-image');
});

test('invalid CSS imports do not hide rules or read files outside the local graph', t => {
  const f = fixture(t);
  f.write(entry, '<style>@import "https://example.test/remote.css";@import "../../outside.css";' +
    '@import "conditions.css" supports(display: grid);#game{opacity:.6}@import "late.css";' +
    '#game{color:red}</style><canvas id="game"></canvas>');
  f.write('site/conditions.css', '#game{opacity:0}');
  f.write('site/late.css', '#game{opacity:0}');
  const { manifest, report } = f.run();
  assert.deepEqual(manifest.web.css, []);
  assert.equal(report.files[0].name, entry);
  assert.match(report.warnings.join('\n'), /relative project path.*path escapes the project root.*unsupported import conditions/s);
  assert.equal(webHost(manifest.web.html, []).__ls_layers()[0][1], .6);

  f.write(entry, '<head><base href="https://example.test/theme/"><style>' +
    '@import "late.css";#game{opacity:.45}</style></head><canvas id="game"></canvas>');
  const blocked = f.run().manifest;
  assert.deepEqual(blocked.web.css, []);
  assert.equal(webHost(blocked.web.html, []).__ls_layers()[0][1], .45);
});

test('conditional CSS imports intersect nested media and preserve cascade order at playback', t => {
  const f = fixture(t);
  f.write(entry, '<style>' +
    '@import "small.css" only screen and (max-width: 800px);' +
    '@import "wide.css" not screen and (max-width: 800px);' +
    '@import "print.css" print and (min-width: 300px);' +
    '@import "supports.css" supports(display: grid);' +
    '@import "layer.css" layer(theme);' +
    '#game{opacity:.75}</style><canvas id="game"></canvas><div id="nested"></div><div id="cascade"></div>');
  f.write('site/small.css', '@import "nested.css" (max-width: 400px), (min-width: 1000px);' +
    '#cascade{opacity:.4}#game{opacity:.5}');
  f.write('site/nested.css', '#nested{opacity:.3}#cascade{opacity:.2}');
  f.write('site/wide.css', '#cascade{opacity:.6}#game{opacity:.65}');
  for (const name of ['print', 'supports', 'layer']) {
    f.write('site/' + name + '.css', '#nested{opacity:0}#cascade{opacity:0}');
  }

  const { manifest, report } = f.run();
  assert.deepEqual(manifest.web.css.map(sheet => sheet.name), ['site/small.css', 'site/nested.css', 'site/wide.css']);
  assert.match(report.warnings.join('\n'), /unsupported import conditions/);
  assert(!report.warnings.some(warning => warning.includes('print.css')));

  for (const [innerWidth, innerHeight, nestedOpacity, cascadeOpacity] of [[320, 180, .3, .4], [1920, 1080, 1, .6]]) {
    const host = webHost(manifest.web.html, [], { innerWidth, innerHeight });
    const opacity = id => Number(host.getComputedStyle(host.document.getElementById(id)).opacity);
    assert.equal(opacity('nested'), nestedOpacity, `nested import at ${innerWidth}px`);
    assert.equal(opacity('cascade'), cascadeOpacity, `import cascade at ${innerWidth}px`);
    assert.equal(host.__ls_layers()[0][1], .75, `parent rule at ${innerWidth}px`);
  }
});

test('CSS expansion preserves the parent when imports exceed depth, repetition or byte limits', t => {
  const f = fixture(t);
  f.write(entry, '<style>@import "depth-1.css";#end{opacity:1}</style><canvas id="end"></canvas>');
  for (let i=1; i<=9; ++i) {
    f.write('site/depth-' + i + '.css', '@import "depth-' + (i+1) + '.css";.depth-' + i + '{opacity:.5}');
  }
  const depth = f.run();
  assert.match(depth.manifest.web.html, /\.depth-8/);
  assert.doesNotMatch(depth.manifest.web.html, /\.depth-9/);
  assert.match(depth.report.warnings.join('\n'), /import depth limit/);
  f.write(entry, '<style>' + '@import "repeat.css";'.repeat(66) + '#end{opacity:1}</style><canvas id="end"></canvas>');
  f.write('site/repeat.css', '.repeat{opacity:.5}');
  const repetitions = f.run();
  assert.equal([...repetitions.manifest.web.html.matchAll(/\.repeat\{/g)].length, 64);
  assert.equal(repetitions.manifest.web.css.length, 1);
  assert.match(repetitions.report.warnings.join('\n'), /import edge limit/);
  f.write(entry, '<style>' + '@import "large.css";'.repeat(3) + '#end{opacity:1}</style><canvas id="end"></canvas>');
  f.write('site/large.css', '/*' + 'x'.repeat(400 * 1024) + '*/.large{opacity:.5}');
  const length = f.run();
  assert.equal([...length.manifest.web.html.matchAll(/\.large\{/g)].length, 2);
  assert.match(length.manifest.web.html, /#end\{opacity:1\}/);
  assert.match(length.report.warnings.join('\n'), /expansion exceeds 1 MiB/);
});

test('malformed imported CSS cannot close its viewport condition', t => {
  const f = fixture(t);
  f.write(entry, '<style>@import "broken.css" (min-width:1000px);#game{opacity:.6}</style><canvas id="game"></canvas>');
  f.write('site/broken.css', '}#game{opacity:0}.malformed{opacity:.8}');
  const { manifest, report } = f.run();
  assert.doesNotMatch(manifest.web.html, /\.malformed/);
  assert.match(report.warnings.join('\n'), /unmatched CSS delimiter/);
  assert.equal(webHost(manifest.web.html, []).__ls_layers()[0][1], .6);
});

test('limits resource count, per-file UTF-8 and aggregate UTF-8 without rejecting required content', t => {
  const bytes = fixture(t);
  const text = 'é'.repeat(perFileLimit / 2);
  for (let i = 0; i < 5; i++) bytes.write('item-' + i + '.txt', text);
  bytes.write('oversize.txt', text + 'x');
  const aggregate = bytes.run();
  assert.deepEqual(aggregate.manifest.web.resources.map(resource => resource.name),
    ['item-0.txt', 'item-1.txt', 'item-2.txt', 'item-3.txt']);
  assert.equal(aggregate.manifest.web.resources.reduce((total, resource) => total + Buffer.byteLength(resource.text), 0), 1024 * 1024);
  assert.match(aggregate.report.warnings.join('\n'), /1 MiB aggregate.*item-4.txt/);
  assert.match(aggregate.report.warnings.join('\n'), /256 KiB per-resource.*oversize.txt/);

  const records = fixture(t);
  for (let i = 0; i < 66; i++) records.write('item-' + String(i).padStart(2, '0') + '.csv', '');
  const counted = records.run();
  assert.equal(counted.manifest.web.resources.length, 64);
  assert.equal(counted.manifest.web.resources.at(-1).name, 'item-63.csv');
  assert.match(counted.report.warnings.join('\n'), /Skipped 2 Web text resources \(64-resource limit\).*item-64.csv/);
});

test('respects serialized manifest limits and leaves the legacy schema when no resource fits', t => {
  const f = fixture(t);
  const html = '<canvas></canvas>';
  const baseline = f.run();
  const remaining = manifestLimit - baseline.bundle.readUInt32LE(8);
  f.write(entry, html + 'x'.repeat(remaining - 512));
  f.write('a-large.txt', '\0'.repeat(1024));
  f.write('z-small.txt', 'small');
  const fitted = f.run();
  assert.equal(fitted.manifest.version, 40);
  assert.deepEqual(fitted.manifest.web.resources, [{ name: 'z-small.txt', type: 'text/plain', text: 'small' }]);
  assert.match(fitted.report.warnings.join('\n'), /insufficient space.*a-large.txt/);
  f.write(entry, html + 'x'.repeat(remaining));
  const full = f.run();
  assert.equal(full.manifest.version, 9);
  assert(!Object.hasOwn(full.manifest.web,'resources'));
  assert.equal(full.bundle.readUInt32LE(8), manifestLimit);
  assert.match(full.report.warnings.join('\n'), /insufficient space.*a-large.txt/);
  assert(!full.manifest.warnings.some(warning => warning.includes('insufficient space')));
});

test('skips project links and rejects ambiguous case where the filesystem exposes both paths', t => {
  const f = fixture(t);
  const outside = path.join(f.root, 'outside');
  fs.mkdirSync(outside);
  fs.writeFileSync(path.join(outside, 'escape.json'), '{}');
  f.write('data.json', '{ "local": true }');
  try {
    fs.symlinkSync(outside, path.join(f.folder, 'linked'), process.platform === 'win32' ? 'junction' : 'dir');
  } catch (error) {
    if (error.code === 'EPERM') { t.skip('symlink creation unavailable'); return; }
    throw error;
  }
  const local = f.run();
  assert.deepEqual(local.manifest.web.resources.map(resource => resource.name), ['data.json']);
  assert.match(local.report.warnings.join('\n'), /Skipped symbolic link\/junction: linked/);
  assert(!local.report.files.some(file => file.name.includes('escape.json')));
  f.write('DATA.json', 'duplicate');
  const names = fs.readdirSync(f.folder);
  if (names.includes('DATA.json') && names.includes('data.json')) assert.throws(() => f.run(), /Case-colliding project paths/);
});
