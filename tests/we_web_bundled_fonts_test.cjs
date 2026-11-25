'use strict';

const assert = require('node:assert/strict');
const { spawnSync } = require('node:child_process');
const { createHash } = require('node:crypto');
const fs = require('node:fs');
const https = require('node:https');
const os = require('node:os');
const path = require('node:path');
const { test } = require('node:test');
const { importProject } = require('../tools/import_we.cjs');

const python = process.platform === 'win32' ? 'python' : 'python3';
const hash = bytes => createHash('sha256').update(bytes).digest('hex');
const remoteFont = 'https://example.invalid/font.ttf';

function fixture(t) {
  const parent = fs.realpathSync(os.tmpdir());
  const root = fs.mkdtempSync(path.join(parent, 'we-web-bundled-fonts-'));
  const project = path.join(root, 'project');
  t.after(() => {
    assert.equal(fs.realpathSync(root), root);
    fs.rmSync(root, { recursive: true });
  });
  function write(name, data) {
    const file = path.join(project, name);
    fs.mkdirSync(path.dirname(file), { recursive: true });
    fs.writeFileSync(file, data);
    return file;
  }
  write('project.json', JSON.stringify({ type: 'web', file: 'site/index.html' }));
  return { root, write, run: options => importProject(project, { scratchRoot: root, ...options }) };
}

test('remote and embedded CSS font URLs do not become private atlases', t => {
  function unexpectedRequest() { throw Error('Font import attempted a network request'); }
  const fetch = t.mock.method(globalThis, 'fetch', unexpectedRequest);
  const get = t.mock.method(https, 'get', unexpectedRequest);
  const request = t.mock.method(https, 'request', unexpectedRequest);
  const { write, run } = fixture(t);
  write('site/index.html', `<style>
    @font-face { font-family: Remote; src: url("${remoteFont}"); }
    @font-face { font-family: Embedded; src: url(data:font/ttf;base64,AA==); }
  </style><canvas></canvas>`);
  const { manifest, report } = run();
  assert.deepEqual(manifest.assets, []);
  assert.equal(manifest.web.fonts, undefined);
  assert.equal(report.webFonts, undefined);
  assert.deepEqual(report.files.map(file => file.name), ['site/index.html']);
  for (const method of [fetch, get, request]) assert.equal(method.mock.callCount(), 0);
});

test('bakes a nested stylesheet font after a failed source and gives explicit atlases precedence', t => {
  const dependencies = spawnSync(python, ['-c', 'from PIL import ImageFont; from fontTools.fontBuilder import FontBuilder'], {
    encoding: 'utf8', timeout: 10000,
  });
  if (dependencies.error?.code === 'ENOENT' || /ModuleNotFoundError/.test(dependencies.stderr ?? '')) {
    t.skip('Requires Python with Pillow and fontTools');
    return;
  }
  assert.ifError(dependencies.error);
  assert.equal(dependencies.status, 0, dependencies.stderr);

  const { root, write, run } = fixture(t);
  write('site/index.html', '<link rel="stylesheet" href="css/main.css"><canvas></canvas><script>const text = "🚀";</script>');
  write('site/css/main.css', '@import "nested/outer.css";');
  write('site/css/nested/outer.css', '@import "faces.css";');
  write('site/css/nested/faces.css', `@font-face {
    font-family: "Fixture Sans";
    src: url("${remoteFont}"), url(../../fonts/corrupt.ttf), url("../../fonts/test%20face.ttf?v=1") format("truetype");
  }`);
  write('site/fonts/corrupt.ttf', 'Invalid font data');
  const name = 'site/fonts/test face.ttf';
  const source = write(name, '');
  const generated = spawnSync(python, ['-c', String.raw`
import sys
from fontTools.fontBuilder import FontBuilder
from fontTools.pens.ttGlyphPen import TTGlyphPen

font = FontBuilder(1000, isTTF=True)
glyphs = [".notdef", "space", "rectangle"]
font.setupGlyphOrder(glyphs)
font.setupCharacterMap({32: "space", 65: "rectangle", 0x1F680: "rectangle"})
pen = TTGlyphPen(None)
blank = pen.glyph()
pen.moveTo((0, 0))
pen.lineTo((400, 0))
pen.lineTo((400, 600))
pen.lineTo((0, 600))
pen.closePath()
font.setupGlyf({".notdef": blank, "space": blank, "rectangle": pen.glyph()})
font.setupHorizontalMetrics({glyph: (550, 0) for glyph in glyphs})
font.setupHorizontalHeader(ascent=800, descent=-200)
font.setupNameTable({"familyName": "Fixture Sans", "styleName": "Regular"})
font.setupOS2(sTypoAscender=800, sTypoDescender=-200, usWinAscent=800, usWinDescent=200)
font.setupPost()
font.save(sys.argv[1])
`, source], { encoding: 'utf8', timeout: 10000 });
  assert.ifError(generated.error);
  assert.equal(generated.status, 0, generated.stderr);
  const bytes = fs.readFileSync(source);

  const { bundle, manifest, report } = run();
  assert.equal(manifest.web.fontFamilies['fixture sans'], 0, report.warnings.join('\n'));
  assert.equal(manifest.web.fonts.length, 1);
  const font = manifest.web.fonts[0];
  assert(font.glyphs.find(glyph => glyph.code === 0x1f680)?.width > 0);
  const asset = manifest.assets[font.asset];
  assert.equal(asset.role, 'font');
  assert.deepEqual(manifest.web.images, []);
  assert(!manifest.web.resources?.some(resource => resource.name === name));
  assert.deepEqual(report.files.find(file => file.name === name), {
    name, length: bytes.length, sha256: hash(bytes),
  });
  assert.equal(report.webFonts.bundled[0].source, name);
  assert(report.files.some(file => file.name === 'site/fonts/corrupt.ttf'));
  assert(!report.files.some(file => file.name.includes('example.invalid')));

  const pixelsStart = 12 + bundle.readUInt32LE(8) + asset.offset;
  const pixels = bundle.subarray(pixelsStart, pixelsStart + asset.length);
  const metricsFile = path.join(root, 'override.json');
  const rgbaFile = path.join(root, 'override.rgba');
  fs.writeFileSync(rgbaFile, pixels);
  fs.writeFileSync(metricsFile, JSON.stringify({
    schema: 'liveshell-font-atlas-v1', rasterEm: font.em, ascent: font.ascent, descent: font.descent,
    atlas: {
      width: asset.width, height: asset.height, format: 'straight RGBA8', rows: 'top-down',
      rgbAllPixels: 255, gutter: 16, sha256: hash(pixels),
    },
    glyphs: font.glyphs.map(({ code, width, height, ...glyph }) => ({
      ...glyph, cp: code, w: width, h: height, advance: 17,
    })),
  }));
  const explicit = run({ webFontAtlases: { 'FIXTURE SANS': { metricsFile, rgbaFile } } });
  assert.equal(explicit.manifest.web.fonts.length, 1);
  assert.equal(explicit.manifest.web.fonts[0].glyphs.find(glyph => glyph.code === 65).advance, 17);
  assert.equal(explicit.report.webFonts.bundled, undefined);
  assert(!explicit.report.files.some(file => file.name.endsWith('.ttf')));

  const mixed = run({ webFontAtlases: { 'Manual Face': { metricsFile, rgbaFile } } });
  assert.deepEqual(mixed.manifest.web.fontFamilies, { 'manual face': 0, 'fixture sans': 1 });
  assert.equal(mixed.report.webFonts.bundled[0].font, 1);
  assert.equal(mixed.report.webFonts.bundled[0].asset, mixed.manifest.web.fonts[1].asset);
});
