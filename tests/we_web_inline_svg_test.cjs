'use strict';
const assert = require('node:assert/strict');
const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');
const { test } = require('node:test');
const { importProject } = require('../tools/import_we.cjs');
const { discoverInlineSvg } = require('../tools/we_web_inline_svg.cjs');

const svg = '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 12 8">' +
  '<polygon points="0,0 12,0 12,8 0,8" fill="#ff0000"/></svg>';
const url = 'data:image/svg+xml,' + encodeURIComponent(svg).replace('%20', ' ');
const base64 = 'data:image/svg+xml;charset=utf-8;base64,' + Buffer.from(svg).toString('base64');
const css = value => '.part{background-image:url("' + value + '")}';

function fixture(t) {
  const parent = fs.realpathSync(os.tmpdir());
  const scratch = fs.mkdtempSync(path.join(parent, 'we-inline-svg-test-'));
  const folder = path.join(scratch, 'project');
  fs.mkdirSync(folder);
  t.after(() => {
    assert.equal(path.dirname(fs.realpathSync(scratch)), parent);
    assert(!fs.lstatSync(scratch).isSymbolicLink());
    fs.rmSync(scratch, { recursive: true });
  });
  const put = (name, body) => fs.writeFileSync(path.join(folder, name), body);
  put('project.json', JSON.stringify({ type: 'web', file: 'index.html', title: 'Offline SVG test' }));
  put('index.html', '<div class="part"></div><script src="app.js"></script>');
  return { put, run: () => importProject(folder, { scratchRoot: scratch }) };
}

test('packs exact admitted data URLs in static and generated CSS without rewriting their source', t => {
  const f = fixture(t);
  const externalCss = css(url);
  const script = 'const styles = [' + JSON.stringify(css(base64)) + ',\'' + externalCss + '\'];';
  f.put('index.html', '<link href="style.css" rel="stylesheet"><div class="part"></div><script src="app.js"></script>');
  f.put('style.css', externalCss);
  f.put('app.js', script);
  const { bundle, manifest } = f.run();
  assert.equal(manifest.version, 45);
  assert.equal(manifest.web.scripts[0].source, script);
  assert.equal(manifest.web.css[0].source, externalCss);
  assert.deepEqual(manifest.web.images.map(image => image.dataUrl), [url, base64]);
  const pixelStart = 12 + bundle.readUInt32LE(8);
  for (const image of manifest.web.images) {
    assert.match(image.name, /^\.liveshell-inline\/[a-f0-9]{64}\.svg$/);
    assert.deepEqual([image.width, image.height], [12, 8]);
    const asset = manifest.assets.find(asset => asset.name === image.asset);
    assert.equal(asset.length, 12 * 8 * 4);
    const at = pixelStart + asset.offset + (4*12 + 6)*4;
    assert.deepEqual([...bundle.subarray(at, at+4)], [255, 0, 0, 255]);
  }
});

test('bounds and sanitizes literal SVG discovery', () => {
  const warnings = [];
  const warn = message => warnings.push(message);
  const unsafe = 'data:image/svg+xml,' + encodeURIComponent(svg.replace('<polygon', '<image href="file:///outside"'));
  const malformed = 'data:image/svg+xml;base64,' + '*';
  const oversize = 'data:image/svg+xml,' + 'x'.repeat(8192);
  const entries = Array.from({ length: 17 }, (_, index) => css(url + '%20'.repeat(index)));
  const ignored = 'const generated = "url(" + unsafe + ")";';
  const images = discoverInlineSvg([css(unsafe) + css(malformed) + css(oversize) + ignored, ...entries], warn);
  assert.equal(images.length, 16);
  assert.equal(images[0].dataUrl, url);
  assert.match(warnings.join('\n'), /Unsupported SVG element: image/);
  assert.match(warnings.join('\n'), /Invalid inline SVG base64/);
  assert.match(warnings.join('\n'), /exceeding size or syntax/);
  assert.match(warnings.join('\n'), /catalog limit/);
});

test('omits optional SVG image rows when the legacy manifest reaches its cap', t => {
  const f = fixture(t);
  const authored = 'const styles = ' + JSON.stringify(css(url)) + ';';
  f.put('app.js', authored.replace('data:', 'junk:'));
  const baseline = f.run();
  assert.equal(baseline.manifest.version, 9);
  const extra = (4 * 1024 * 1024) - 128 - baseline.bundle.readUInt32LE(8);
  f.put('app.js', authored + ' '.repeat(extra));
  const result = f.run();
  assert.equal(result.manifest.version, 9);
  assert.deepEqual(result.manifest.web.images, []);
  assert.deepEqual(result.manifest.assets, []);
  assert.match(result.report.warnings.join('\n'), /Skipped inline SVG image at the bundle or manifest size limit/);
});
