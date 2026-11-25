'use strict';
const assert = require('node:assert/strict'), fs = require('node:fs'), path = require('node:path'), os = require('node:os'), crypto = require('node:crypto');
const { spawnSync } = require('node:child_process');
const { buildScene } = require('../tools/we_scene.cjs');
const { collectSceneScripts } = require('../tools/we_scenescript.cjs');
const { loadAtlas, readMapping, fontAssetKey } = require('../tools/we_text.cjs');
const shine = require('../tools/we_shine.cjs');
const { importProject, safeName } = require('../tools/import_we.cjs');
const root = fs.mkdtempSync(path.join(os.tmpdir(), 'liveshell-text-import-'));
let cases = 0;
const hash = b => crypto.createHash('sha256').update(b).digest('hex');
function value(v, fallback) { return v === undefined ? fallback : v && typeof v === 'object' && !Array.isArray(v) && 'value' in v ? v.value : v; }
function vector(v, fallback) { v = value(v, fallback); const a = Array.isArray(v) ? v : typeof v === 'string' ? v.trim().split(/\s+/).map(Number) : fallback; assert(a.every(Number.isFinite)); return a; }
function number(v, fallback) { const n = Number(value(v, fallback)); assert(Number.isFinite(n)); return n; }
const rgba = Buffer.alloc(512 * 256 * 4); for (let i = 0; i < rgba.length; i += 4) rgba.fill(255, i, i + 3);
const metrics = { schema: 'liveshell-font-atlas-v1', rasterEm: 128, ascent: 100, descent: 28,
  atlas: { width: 512, height: 256, format: 'straight RGBA8', rows: 'top-down', rgbAllPixels: 255, gutter: 16, sha256: '' }, glyphs: [] };
for (let cp = 32; cp <= 126; ++cp) { const j = cp - 33, x = cp === 32 ? 0 : 1 + (j % 15) * 34, y = cp === 32 ? 0 : 1 + Math.floor(j / 15) * 34;
 metrics.glyphs.push({ cp, x, y, w: cp === 32 ? 0 : 33, h: cp === 32 ? 0 : 33, bearingX: -16, bearingY: 17, advance: 64 });
 if (cp !== 32) rgba[((y + 16) * 512 + x + 16) * 4 + 3] = cp;
}
metrics.atlas.sha256 = hash(rgba);
function writeAtlas(name, mutate = () => {}, pixels = rgba) { const dir = path.join(root, name); fs.mkdirSync(dir); const m = structuredClone(metrics); mutate(m);
 const metricsFile = path.join(dir, 'metrics.json'), rgbaFile = path.join(dir, 'raw.rgba'); fs.writeFileSync(metricsFile, JSON.stringify(m)); fs.writeFileSync(rgbaFile, pixels); return { metricsFile, rgbaFile, fontSizePx: 128, textPadding: 0 }; }
const entry = writeAtlas('valid'), reference = 'fonts/authored.ttf';
const update = 'export function update(v){return 59;}';
function text(id, extra = {}) { return { id, font: reference, text: { value: 'A B', script: update }, origin: '10 20 0', size: '330 134', horizontalalign: 'center', verticalalign: 'center', ...extra }; }
function run(objects, opts = {}) { const warnings = [], payload = opts.payload ? [opts.payload] : [], manifest = { assets: [], scene: { width: 3840, height: 2160, layers: [] } };
 const io = { value, vector, number, payload, partial: !!opts.partial, fontAtlases: Object.hasOwn(opts, 'mapping') ? opts.mapping : { [reference]: entry }, bakeFont: opts.bakeFont, safeName,
 properties: opts.project?.general?.properties,
 warn: s => warnings.push(s), json() { throw Error('no authored image fixture'); }, read() { throw Error('must not read a font or project source'); },
 ...opts.io };
 if (opts.capture) opts.capture(manifest, payload);
 buildScene({ objects }, manifest, io); collectSceneScripts({ objects }, manifest, opts.project || {}, io); return { manifest, payload, warnings }; }
function reject(obj, regex = /Text atlas/, opts = {}) { ++cases; assert.throws(() => run([obj], opts), regex); const partial = run([obj], { ...opts, partial: true }); assert.equal(partial.manifest.scene.layers.length, 0); assert.equal(partial.manifest.assets.length, 0); assert.equal(partial.payload.length, opts.payload ? 1 : 0); assert.equal(partial.manifest.scene.fonts, undefined); assert(partial.warnings.some(s => s.includes('Omitted layer'))); }
try {
 assert.equal(fontAssetKey('Fonts/Sub-folder/Font Asset.OTF'), 'fonts/sub-folder/font asset.otf');
 for (const name of ['../fonts/f.ttf', '/fonts/f.ttf', 'C:/fonts/f.ttf', 'fonts\\f.ttf', 'fonts/../f.ttf',
  'fonts//f.ttf', 'fonts/CON.ttf', 'fonts/a./f.ttf', 'fonts/ a.ttf', 'fonts/a.ttf\n', 'fonts/f.woff2', 'fonts/' + 'a'.repeat(503) + '.ttf'])
  assert.equal(fontAssetKey(name), undefined, name);
 ++cases;
 const lineLimited = run([text(1, { limitwidth: true, maxwidth: 124.5, limitrows: true, maxrows: 2, limituseellipsis: true })]);
 const limitedLayer = lineLimited.manifest.scene.layers[0];
 assert.equal(lineLimited.manifest.version, 125);
 assert.deepEqual([limitedLayer.textMaxWidth, limitedLayer.textMaxRows, limitedLayer.textEllipsis], [124.5, 2, true]);
 const inactiveLimits = run([text(1, { limitwidth: false, maxwidth: -1, limitrows: false, maxrows: 0, limituseellipsis: true })]);
 assert.equal(inactiveLimits.manifest.version, 25);
 assert(!Object.hasOwn(inactiveLimits.manifest.scene.layers[0], 'textEllipsis'));
 const anchors = ['center', 'top', 'topright', 'right', 'bottomright', 'bottom', 'bottomleft', 'left', 'topleft'];
 const anchored = run(anchors.map((anchor, i) => text(i + 1, { anchor, parent: 100, visible: false,
  origin: '11 21 0', horizontalalign: 'right', verticalalign: 'bottom' }))
  .concat({ id: 100, origin: '4 5 0', visible: false }));
 assert.equal(anchored.manifest.version, 130);
 assert.deepEqual(anchored.manifest.scene.layers.map(layer => layer.textAnchor), anchors);
 for (const [i, layer] of anchored.manifest.scene.layers.entries()) {
  assert.equal(layer.node, i);
  assert.deepEqual([layer.x, layer.y, layer.textHorizontal, layer.textVertical], [0, 0, 'right', 'bottom']);
  const node = anchored.manifest.scene.nodes[layer.node];
  assert.deepEqual([node.parent, node.x, node.y, node.visible], [anchors.length, 11, 21, false]);
 }
 const parent = anchored.manifest.scene.nodes[anchors.length];
 assert.deepEqual([parent.x, parent.y, parent.visible], [4, 5, false]);
 assert.deepEqual(anchored.manifest.scene.scripting.bindings.map(binding => binding.property), anchors.map(() => 'text'));
 const unanchored = run([text(1, { anchor: 'none' })]);
 assert.equal(unanchored.manifest.version, 25);
 assert(!Object.hasOwn(unanchored.manifest.scene.layers[0], 'textAnchor'));
 for (const anchor of ['top-left', 'TopLeft', 'bogus', null, { value: 'topleft', script: update }])
  reject(text(1, { anchor }), /text anchoring unsupported/);
 ++cases;
 for (const extra of [{ limitwidth: true, maxwidth: 0 }, { limitrows: true, maxrows: 1.5 },
  { limitrows: true, maxrows: 129 }, { limitwidth: { value: true, user: 'wrap' }, maxwidth: 120 }]) reject(text(1, extra));
 ++cases;
 const atlas = loadAtlas(entry); assert.equal(atlas.font.glyphs.length, 95); assert.equal(atlas.font.glyphs[1].code, 33); assert.equal(atlas.font.glyphs[1].width, 33); ++cases;
 const one = run([text(1)]); assert.equal(one.manifest.version, 25); assert.equal(one.manifest.scene.fonts.length, 1); assert.equal(one.manifest.assets[0].offset, 0); assert.equal(one.payload[0].compare(rgba), 0); assert.equal(one.manifest.scene.layers[0].text, 'A B'); assert.equal(one.manifest.scene.layers[0].fontSizePx, 128); assert.equal(one.manifest.scene.layers[0].textPadding, 0); assert.equal(one.manifest.scene.scripting.bindings[0].property, 'text'); assert.equal(one.manifest.scene.scripting.modules[0].source, update); assert.equal(one.manifest.scene.scripting.objects[0].text, 'A B'); assert(one.warnings.some(s => s.includes('pointsize/padding/DPI are not inferred'))); assert(!one.warnings.some(s => s.includes('Unsupported SceneScript property'))); ++cases;
 const ordered = run([text(1, { dependencies: [3], parent: 2 }), { id: 2, origin: { value: '4 5 0', script: 'export function update(v){return v;}' } }, text(3, { horizontalalign: 'right', verticalalign: 'bottom', alpha: .2, color: '.1 .2 .3' })]);
 assert.deepEqual(ordered.manifest.scene.layers.map(l => l.node), [2, 0]); assert.equal(ordered.manifest.assets.length, 1); assert.equal(ordered.manifest.scene.fonts.length, 1); assert.equal(ordered.payload.length, 1); assert.equal(ordered.manifest.scene.nodes[0].parent, 1); assert.equal(ordered.manifest.scene.layers[0].textHorizontal, 'right'); assert.equal(ordered.manifest.scene.layers[0].textVertical, 'bottom'); assert.deepEqual(ordered.manifest.scene.layers[0].color, [.1, .2, .3]); ++cases;
 const spin = { file: 'effects/spin/effect.json' };
 const opacity = (name, alpha) => ({ file: 'effects/opacity/effect.json', name,
  passes: [{ constantshadervalues: { alpha } }] });
 const effectScript = 'export function update(value){return value;}';
 const textEffects = run([text(1, { effects: [
  { file: 'effects/unsupported/effect.json' },
  { ...spin, name: 'Hidden spin', visible: false },
  opacity('Fade', { value: .35, script: effectScript }),
  spin,
  opacity('Finish', .7),
 ] })]);
 const effectedLayer = textEffects.manifest.scene.layers[0];
 assert.equal(textEffects.manifest.version, 110);
 assert.equal(effectedLayer.text, 'A B');
 assert.deepEqual(effectedLayer.effects.map(effect => [effect.type, effect.alpha]),
  [['spin', undefined], ['opacity', .35], ['spin', undefined], ['opacity', .7]]);
 assert.deepEqual(effectedLayer.effectSlots, [null, { effect: 0, name: 'Hidden spin', visible: false },
  { effect: 1, name: 'Fade' }, { effect: 2 }, { effect: 3, name: 'Finish' }]);
 const effectBinding = textEffects.manifest.scene.scripting.bindings.find(binding => binding.owner === 'effect');
 assert.equal(effectBinding.effect, 1);
 assert.equal(effectBinding.property, 'alpha');
 assert.equal(textEffects.manifest.scene.scripting.modules.find(module => module.name === effectBinding.module).source, effectScript);
 assert.equal(textEffects.manifest.assets.length, 1);
 assert.equal(textEffects.payload.length, 1);
 assert(textEffects.warnings.some(warning => warning.includes('Unsupported effect omitted')));
 ++cases;
 const hiddenOnly = [{ ...spin, visible: false }];
 const hiddenText = run([text(1, { effects: hiddenOnly })]);
 assert.equal(hiddenText.manifest.version, 110);
 assert.deepEqual(hiddenText.manifest.scene.layers[0].effectSlots, [{ effect: 0, visible: false }]);
 const staticHidden = run([text(1, { text: 'A', effects: hiddenOnly })]);
 assert.equal(staticHidden.manifest.version, 11);
 assert.deepEqual(staticHidden.manifest.scene.layers[0].effects, []);
 const shake = (bounds, strength, mask, combos) => ({
  file: 'effects/shake/effect.json',
  visible: true,
  passes: [{ ...(combos && { combos }), constantshadervalues: { bounds, friction: '1.5 1.5', speed: .8, strength },
   textures: [null, mask] }],
 });
 const copyText = run([text(1, {
  text: { value: 'Hitori Gotoh', script: 'export function update(value){return value;}' },
  anchor: 'topleft', visible: false, horizontalalign: 'left', verticalalign: 'top',
  solid: true, opaquebackground: false, colorBlendMode: 0, brightness: 1, copybackground: true,
  effects: [shake('0 1', .33, 'masks/label_one'), shake('1 0', .30, 'masks/label_two', { DIRECTION: 1 })],
 })], { io: {
  read: () => Buffer.alloc(4),
  parseTexture: () => ({ width: 1, height: 1, frames: [], surfaces: [{ width: 1, height: 1 }] }),
  convertTextureFrames: () => ({ width: 1, height: 1, images: [{ width: 1, height: 1, data: Buffer.alloc(4) }] }),
 } });
 const copyLayer = copyText.manifest.scene.layers[0];
 assert.equal(copyText.manifest.version, 162);
 assert.deepEqual([copyLayer.copyBackground, copyLayer.font, copyLayer.text, copyLayer.textAnchor],
  [true, 0, 'Hitori Gotoh', 'topleft']);
 assert.deepEqual(copyLayer.effects.map(effect => [effect.type, effect.direction, effect.flow]),
  [['shake', 0, 0], ['shake', 1, 1]]);
 assert.equal(copyText.manifest.scene.nodes[copyLayer.node].visible, false);
 assert.equal(copyText.manifest.scene.scripting.bindings[0].property, 'text');
 assert(copyText.warnings.some(warning => warning.includes('Copy Background') && warning.includes('order is inferred')));
 const noCopy = run([text(1, { copybackground: false, effects: [spin] })]);
 assert.equal(noCopy.manifest.version, 110);
 assert(!Object.hasOwn(noCopy.manifest.scene.layers[0], 'copyBackground'));
 reject(text(1, { copybackground: { value: true }, effects: [spin] }), /static boolean required for copybackground/);
 reject(text(1, { copybackground: true }), /Copy Background text requires a supported local effect/);
 reject(text(1, { copybackground: true, effects: [{ file: 'effects/unsupported/effect.json' }] }),
  /Copy Background text requires a supported local effect/);
 reject(text(1, { copybackground: true, opaquebackground: true, effects: [spin] }), /unsupported text feature opaquebackground/);
 reject(text(1, { copybackground: true, colorBlendMode: 1, effects: [spin] }), /unsupported Copy Background text layer state/);
 const verifyShineGraph = shine.verifyGraph;
 try {
  shine.verifyGraph = () => {};
  reject(text(1, { copybackground: true, effects: [spin, { file: shine.file, passes: [{ combos: { NOISE: 0 } }] }] }),
   /Copy Background text is incompatible with source shaders and projected ray effects/);
 } finally {
  shine.verifyGraph = verifyShineGraph;
 }
 ++cases;
 const masked = { file: 'effects/opacity/effect.json',
  passes: [{ textures: [null, 'masks/text'], constantshadervalues: { alpha: .5 } }] };
 const maskReads = [];
 const maskedText = { text: 'A', effects: [masked] };
 const rollback = run([text(1, maskedText), text(2, maskedText), text(3, { text: 'A' })],
  { partial: true, payload: Buffer.alloc(32 * 1024 * 1024 - rgba.length), io: {
   read(name) { maskReads.push(name); return Buffer.alloc(4); },
   parseTexture: () => ({ width: 1, height: 1, frames: [], surfaces: [{ width: 1, height: 1 }] }),
   convertTextureFrames: () => ({ width: 1, height: 1, images: [{ width: 1, height: 1, data: Buffer.alloc(4) }] }),
  } });
 assert.deepEqual(maskReads, ['materials/masks/text.tex', 'materials/masks/text.tex']);
 assert.deepEqual(rollback.manifest.scene.layers.map(layer => [layer.node, layer.font, layer.asset]), [[2, 0, 0]]);
 assert.equal(rollback.manifest.scene.fonts.length, 1);
 assert.equal(rollback.manifest.assets.length, 1);
 assert.equal(rollback.payload.length, 2);
 assert.equal(rollback.manifest.version, 11);
 ++cases;
 const omitted = run([text(1)], { mapping: undefined }); assert(omitted.warnings.includes('Unsupported object 1: text')); assert.equal(omitted.manifest.scene.layers.length,0); assert.equal(omitted.manifest.scene.scripting.objects[0].scriptText,'A B'); assert(omitted.manifest.scene.scripting.bindings.some(b => b.property === 'text')); ++cases;
 const bakedReferences = [];
 const bakeFont = {
  supports: name => fontAssetKey(name) !== undefined,
  bake(name) {
   bakedReferences.push(name);
   if (fontAssetKey(name) !== reference) throw Error('font unavailable');
   return entry;
  },
 };
 const automatic = run([
  text(1, { pointsize: 30, padding: '12 12' }),
  text(2, { font: 'FONTS/AUTHORED.TTF', pointsize: 24, padding: '8' }),
  text(3, { font: 'fonts/missing.ttf', pointsize: 24 }),
  text(4, { pointsize: 24, padding: '8 4' }),
 ], { mapping: undefined, bakeFont });
 assert.deepEqual(automatic.manifest.scene.layers.map(l => [l.font, l.fontSizePx, l.textPadding]), [[0, 40, 12], [0, 32, 8]]);
 assert.deepEqual(bakedReferences, [reference, 'fonts/missing.ttf']);
 assert.equal(automatic.manifest.assets.length, 1);
 assert(automatic.warnings.some(s => s.includes('font unavailable')));
 assert(automatic.warnings.some(s => s.includes('equal horizontal and vertical padding')));
 const explicit = run([text(1, { pointsize: 30, padding: '12 12' })], { bakeFont });
 assert.equal(explicit.manifest.scene.layers[0].fontSizePx, 128);
 assert.equal(bakedReferences.length, 2);
 ++cases;
 const settings = { mapping: undefined, bakeFont, project: { general: { properties: {
  fontSize: { type: 'slider', value: 36 }, padding: { type: 'slider', value: 12 },
 } } } };
 const boundLayout = text(1, { pointsize: { value: 18, user: 'fontSize' }, padding: { value: 3, user: 'padding' } });
 const bound = run([boundLayout], settings);
 assert.deepEqual(bound.manifest.scene.layers.map(l => [l.fontSizePx, l.textPadding]), [[48, 12]]);
 assert(bound.warnings.some(s => s.includes('resolves pointsize for setting "fontSize" at import time')));
 const fallbackLayout = run([boundLayout], { mapping: undefined, bakeFont });
 assert.deepEqual(fallbackLayout.manifest.scene.layers.map(l => [l.fontSizePx, l.textPadding]), [[24, 3]]);
 const explicitLayout = run([boundLayout], { project: settings.project });
 assert.deepEqual(explicitLayout.manifest.scene.layers.map(l => [l.fontSizePx, l.textPadding]), [[128, 0]]);
 for (const [obj, options, message] of [
  [text(1, { padding: { value: 5, user: { name: 'padding', condition: '1' } } }), settings, 'invalid text layout setting'],
  [text(1, { pointsize: { value: 18, user: 'fontSize', animation: {} } }), settings, 'dynamic text layout unsupported'],
  [boundLayout, { ...settings, project: { general: { properties: { fontSize: { value: true } } } } }, 'automatic font sizing requires a static pointsize'],
  [boundLayout, { ...settings, project: { general: { properties: { padding: { value: 90 } } } } }, 'invalid text box/padding'],
 ]) {
  const invalid = run([obj], options);
  assert.equal(invalid.manifest.scene.layers.length, 0);
  assert(invalid.warnings.some(s => s.includes(message)));
 }
 ++cases;
 const fallbackEntry = { ...entry, fontSizePx: 72, textPadding: 5 };
 const missingFonts = ['fonts/missing.ttf', 'another/missing.otf'];
 const fallbackObjects = [text(1, { font: missingFonts[0], pointsize: 24 }), text(2), text(3, { font: missingFonts[1] })];
 const fallback = run(fallbackObjects, { mapping: { '*': fallbackEntry, [reference]: entry } });
 assert.equal(fallback.manifest.scene.fonts.length, 2);
 assert.equal(fallback.manifest.assets.length, 2);
 assert.equal(fallback.payload.length, 2);
 assert.deepEqual(fallback.manifest.scene.layers.map(l => [l.font, l.asset, l.fontSizePx, l.textPadding]), [[0, 0, 72, 5], [1, 1, 128, 0], [0, 0, 72, 5]]);
 assert.deepEqual(fallback.manifest.scene.scripting.bindings.map(b => b.property), ['text', 'text', 'text']);
 assert.deepEqual(fallback.warnings.filter(s => s.includes('uses the fallback atlas from "*"')).map(s => s.split('"')[1]), missingFonts);
 ++cases;
 const exactOnly = run(fallbackObjects, { mapping: { [reference]: entry } });
 assert.equal(exactOnly.manifest.scene.layers.length, 1);
 assert.equal(exactOnly.warnings.filter(s => /^Unsupported object \d+: text$/.test(s)).length, 2);
 ++cases;
 reject(text(1, { font: missingFonts[0], wrap: true }), /unsupported text feature wrap/, { mapping: { '*': fallbackEntry } });
 const empty = run([text(1, { text: '' })]); assert.equal(empty.manifest.scene.layers[0].text, ''); assert.equal(empty.manifest.scene.scripting, undefined); ++cases;
 const nullable = run([text(1, { text: 'A B', particle: null, model: null, image: null })],
  { io: { particleSprites: true } });
 assert.equal(nullable.manifest.scene.layers[0].text, 'A B');
 assert.deepEqual(nullable.warnings, run([text(1, { text: 'A B' })]).warnings);
 ++cases;
 const maxText=run([text(1,{text:'A'.repeat(128)})]);assert.equal(maxText.manifest.scene.layers[0].text.length,128);++cases;
 const unicodeText = 'Aéカ😀';
 const unicodeCodes = [0xdb, 0xe9, 0x30ab, 0x1f600];
 const unicodeEntry = writeAtlas('unicode', m => {
  for (const cp of unicodeCodes) m.glyphs.push({ ...m.glyphs[0], cp });
 });
 const unicodeMapping = { [reference]: unicodeEntry };
 const unicode = run([text(1, { text: unicodeText }), text(2, { text: '😀'.repeat(128) })], { mapping: unicodeMapping });
 assert.equal(unicode.manifest.version, 111);
 assert.equal(unicode.manifest.scene.fonts.length, 1);
 assert.deepEqual(unicode.manifest.scene.fonts[0].glyphs.slice(-4).map(g => g.code), unicodeCodes);
 assert.deepEqual(unicode.manifest.scene.layers.map(layer => layer.text), [unicodeText, '😀'.repeat(128)]);
 assert.equal(run([text(1, { text: 'ASCII' })], { mapping: unicodeMapping }).manifest.version, 111);
 for (const invalid of ['😀'.repeat(129), '\ud800', '\udc00', '\u007f', '\u0085', '\u2028', '\u2029'])
  reject(text(1, { text: invalid }), /single-line Unicode scalars/, { mapping: unicodeMapping });
 reject(text(1, { text: '界' }), /glyph missing: U\+754C/, { mapping: unicodeMapping });
 ++cases;
 const unicodeRequests = [];
 const automaticUnicode = run([
  text(1, { pointsize: 24, text: 'ASCII' }),
  text(2, { pointsize: 24, font: reference.toUpperCase(), text: 'é😀' }),
  text(3, { pointsize: 24, text: { value: 'A', user: 'label', script: './label.js' } }),
 ], { mapping: undefined, project: { general: { properties: { label: { type: 'text', value: 'é' } } } }, bakeFont: {
  supports: name => fontAssetKey(name) === reference,
  bake(name, codes) { unicodeRequests.push([name, codes]); return unicodeEntry; },
 }, io: { read(name) {
  assert.equal(name, 'label.js');
  return String.raw`export function update(value) {
   // Skip these glyphs: '界', "北"
   const labels = [' AOÛ ', "\u30AB", "\nδε"];
   const regex = /"字"/;
   return labels[0];
  }`;
 } } });
 assert.deepEqual(unicodeRequests, [[reference, unicodeCodes]]);
 assert.equal(automaticUnicode.manifest.version, 111);
 assert.deepEqual(automaticUnicode.manifest.scene.layers.map(layer => layer.font), [0, 0, 0]);
 ++cases;
 const nonfont=structuredClone(one.manifest);delete nonfont.scene.scripting;nonfont.scene.layers[0].font=-1;const nonfontWarnings=[];collectSceneScripts({objects:[text(1)]},nonfont,{}, {warn:s=>nonfontWarnings.push(s),value,number,vector,safeName,read(){throw Error('no file');}});assert.equal(nonfont.scene.scripting,undefined);assert(nonfontWarnings.some(s=>s.includes('Unsupported SceneScript property objects.1.text')));++cases;
 const user = run([text(1, { text: { value: 'A', user: 'label' } })]); assert.equal(user.manifest.scene.scripting.users[0].property, 'text'); ++cases;
 for (const extra of [{ text: '\n' }, { text: '\0' }, { text: 'é' }, { text: 'A'.repeat(129) }, { text: 59 }, { size: undefined }, { size: '0 4' }, { size: '2 3 4' }, { size: '1000001 2' }, { horizontalalign: 'justify' }, { verticalalign: 'baseline' }, { alpha: 2 }, { color: '-1 0 0' }, { angles: '0.1 0 0' }, { perspective: true }, { opaquebackground: true }, { wrap: true }, { limitwidth: true }, { limitrows: true }, { castshadow: true }, { size: {value:'330 134',user:'box'} }, { pointsize: {value:32,script:update} }, { padding:{value:32,user:''} }, { effects: {} }, { model: 'x' }, { particle: 'x' }, { blending: 'normal' }, { text: { value: 'A', animation: {} } }]) reject(text(1, extra));
 assert.throws(() => run([text(1, { parent: 2 }), { id: 2, angles: '0 0.2 0' }]), /out-of-plane/); ++cases;

 for(const partial of [false,true]) {assert.throws(()=>run([text(1,{origin:{value:'0 0 0',animation:{}}})],{partial}), /animation/);++cases;}
 const mutations = [
  m => { m.schema='authored-font-atlas-draft-v2'; }, m => { m.atlas.width=2049; }, m => { m.atlas.height=0; },
  m => { m.atlas.rows='bottom-up'; }, m => { m.atlas.format='premultiplied'; }, m => { m.atlas.rgbAllPixels=0; },
  m => { m.atlas.gutter=1; }, m => { m.atlas.sha256='0'.repeat(64); }, m => { m.rasterEm=0; }, m => { m.rasterEm=Number.MIN_VALUE; },
  m => { m.ascent=-1; }, m => { m.descent=4097; }, m => { m.glyphs.push(m.glyphs[0]); },
  m => { m.glyphs[1].cp=31; }, m => { m.glyphs[1].cp=32; }, m => { m.glyphs[1].x=512; },
  m => { m.glyphs[1].w=-1; }, m => { m.glyphs[1].h=0; }, m => { m.glyphs[1].bearingX=4097; },
  m => { m.glyphs[1].advance=-1; }, m => { m.glyphs[1].advance=null; }, m => { m.glyphs[1].w=32; },
  m => { Object.assign(m.glyphs[2],{x:m.glyphs[1].x,y:m.glyphs[1].y}); },
  m => { m.glyphs=m.glyphs.filter(g=>g.cp!==65); }
 ];
 for (let i=0;i<mutations.length;++i) reject(text(1), /Text atlas/, {mapping:{[reference]:writeAtlas('mutant-'+i,mutations[i])}});
 const dark=Buffer.from(rgba);dark[0]=0;const darkEntry=writeAtlas('dark',m=>{m.atlas.sha256=hash(dark);},dark);reject(text(1),/nonwhite RGB/,{mapping:{[reference]:darkEntry}});
 reject(text(1), /nonwhite RGB/, { mapping: { '*': fallbackEntry, [reference]: darkEntry } });
 const gutter=Buffer.from(rgba);gutter[(1*512+1)*4+3]=1;const gutterEntry=writeAtlas('gutter',m=>{m.atlas.sha256=hash(gutter);},gutter);reject(text(1),/gutter/,{mapping:{[reference]:gutterEntry}});
 reject(text(1),/byte count/,{mapping:{[reference]:writeAtlas('short',m=>{},rgba.subarray(0,-4))}});
 reject(text(1),/payload exceeds/,{payload:Buffer.alloc(32*1024*1024-4)});
 for(const mapping of [null,[],{[reference]:{...entry,metricsFile:'relative'}},{[reference]:{...entry,rgbaFile:'relative'}},{[reference]:{...entry,fontSizePx:0}},{[reference]:{...entry,textPadding:-1}},{[reference]:{...entry,textPadding:68}},{[reference]:{...entry,ignored:true}}]){
  assert.throws(()=>run([text(1)],{mapping}));++cases;
 }
 const retry=run([text(1,{text:'é'}),text(2),text(3)],{partial:true});assert.equal(retry.manifest.scene.layers.length,2);assert.equal(retry.manifest.assets.length,1);assert.equal(retry.manifest.scene.fonts.length,1);assert.equal(retry.payload.length,1);++cases;
 const mixed=run([text(1),text(2,{font:'fonts/bad.ttf'}),text(3)],{partial:true,mapping:{[reference]:entry,'fonts/bad.ttf':darkEntry}});assert.equal(mixed.manifest.scene.layers.length,2);assert.equal(mixed.manifest.assets.length,1);assert.equal(mixed.manifest.scene.fonts.length,1);assert(mixed.manifest.scene.layers.every(l=>l.asset===0&&l.font===0));++cases;
 const prior=Buffer.alloc(4,9),withPrior=run([text(1)],{payload:prior});assert.equal(withPrior.manifest.assets[0].offset,4);assert.equal(withPrior.payload[0],prior);++cases;
 // A real file-based importer/CLI path, with relative atlas paths resolved beside the mapping.
 const projectDir=path.join(root,'project');fs.mkdirSync(projectDir);const scene={general:{orthogonalprojection:{auto:false,width:3840,height:2160}},objects:[text(1)]};
 fs.writeFileSync(path.join(projectDir,'project.json'),JSON.stringify({type:'scene',file:'scene.json',title:'Authored text import'}));fs.writeFileSync(path.join(projectDir,'scene.json'),JSON.stringify(scene));
 const imported=importProject(projectDir,{fontAtlases:{[reference]:entry},scratchRoot:root});assert.equal(imported.manifest.version,29);assert.equal(imported.bundle.subarray(-rgba.length).compare(rgba),0);
 assert.deepEqual(imported.manifest.scene.scripting.fontAssets, [{ name: reference, font: 0 }]);
 assert.equal(imported.manifest.scene.scripting.objects[0].fontAsset, reference);++cases;
 fs.writeFileSync(path.join(projectDir, 'scene.json'), JSON.stringify({ ...scene,
  objects: [text(1, { text: 'A', effects: [opacity('Fade', .5), spin] })] }));
 const effectedBundle = importProject(projectDir, { fontAtlases: { [reference]: entry }, scratchRoot: root }).bundle;
 const effectedManifest = JSON.parse(effectedBundle.subarray(12, 12 + effectedBundle.readUInt32LE(8)));
 assert.equal(effectedManifest.version, 110);
 assert.deepEqual(effectedManifest.scene.layers[0].effects.map(effect => effect.type), ['opacity', 'spin']);
 assert.equal(effectedManifest.scene.scripting, undefined);
 fs.writeFileSync(path.join(projectDir, 'scene.json'), JSON.stringify(scene));
 ++cases;
 assert.throws(()=>importProject(projectDir,{scratchRoot:root}),/No supported drawable/);++cases;
 const mappingFile=path.join(root,'atlas-map.json');fs.writeFileSync(mappingFile,JSON.stringify({[reference]:{...entry,metricsFile:'valid/metrics.json',rgbaFile:'valid/raw.rgba'}}));assert.deepEqual(readMapping(mappingFile),{[reference]:entry});++cases;
 const out=path.join(root,'cli.lsw');const cli=spawnSync(process.execPath,[path.resolve(__dirname,'../tools/import_we.cjs'),projectDir,'--out',out,'--font-atlases',mappingFile],{encoding:'utf8'});assert.equal(cli.status,0,cli.stderr);assert(fs.existsSync(out));assert.equal(JSON.parse(fs.readFileSync(out+'.report.json')).assets.length,1);++cases;
 fs.writeFileSync(path.join(projectDir, 'scene.json'), JSON.stringify({ ...scene, objects: fallbackObjects }));
 fs.writeFileSync(mappingFile, JSON.stringify({ '*': { ...fallbackEntry, metricsFile: 'valid/metrics.json', rgbaFile: 'valid/raw.rgba' } }));
 const fallbackOut = path.join(root, 'fallback.lsw');
 const fallbackCli = spawnSync(process.execPath, [path.resolve(__dirname, '../tools/import_we.cjs'), projectDir, '--out', fallbackOut, '--font-atlases', mappingFile], { encoding: 'utf8' });
 assert.equal(fallbackCli.status, 0, fallbackCli.stderr);
 const fallbackBundle = fs.readFileSync(fallbackOut);
 const fallbackManifest = JSON.parse(fallbackBundle.subarray(12, 12 + fallbackBundle.readUInt32LE(8)));
 assert.equal(fallbackManifest.scene.fonts.length, 1);
 assert.deepEqual(fallbackManifest.scene.layers.map(l => l.font), [0, 0, 0]);
 assert.equal(fallbackManifest.version, 25);
 assert.equal(fallbackManifest.scene.scripting.fontAssets, undefined);
 const fallbackReport = JSON.parse(fs.readFileSync(fallbackOut + '.report.json'));
 assert.equal(fallbackReport.assets.length, 1);
 assert.equal(fallbackReport.warnings.filter(s => s.includes('uses the fallback atlas from "*"')).length, 3);
 ++cases;
 const alternate = 'fonts/Altitude.otf', loose = 'fonts/nested/Loose.ttc', archived = 'fonts/Reserved.ttf';
 const fontDir = path.join(projectDir, 'fonts'), engineAssets = path.join(root, 'engine-assets');
 fs.mkdirSync(path.join(fontDir, 'nested'), { recursive: true });
 fs.mkdirSync(path.join(engineAssets, 'fonts'), { recursive: true });
 fs.writeFileSync(path.join(projectDir, loose), 'arbitrary source bytes');
 fs.writeFileSync(path.join(engineAssets, 'fonts', 'loose.ttf'), 'engine source bytes');
 fs.writeFileSync(path.join(fontDir, 'reserved.TTF'), 'loose copy shadowed by package');
 fs.symlinkSync(path.join(engineAssets, 'fonts'), path.join(fontDir, 'linked'), 'junction');
 const u32 = n => { const b = Buffer.alloc(4); b.writeUInt32LE(n); return b; };
 const str = s => Buffer.concat([u32(Buffer.byteLength(s)), Buffer.from(s)]);
 fs.writeFileSync(path.join(projectDir, 'scene.pkg'), Buffer.concat([str('PKGV0019'), u32(1), str(archived), u32(0), u32(4), Buffer.from('font')]));
 fs.writeFileSync(path.join(projectDir, 'scene.json'), JSON.stringify({ ...scene, objects: [text(1, { font: 'FONTS/AUTHORED.TTF' }), text(2, { font: 'FONTS/RESERVED.TTF' })] }));
 const alternateEntry = writeAtlas('alternate', m => { m.glyphs.find(g => g.cp === 65).advance = 96; });
 const catalog = importProject(projectDir, { assets: engineAssets, fontAtlases: { [reference]: entry, [alternate]: alternateEntry }, scratchRoot: root });
 assert.equal(catalog.manifest.version, 29);
 assert.deepEqual(catalog.manifest.scene.scripting.fontAssets, [
  { name: reference, font: 0 }, { name: alternate, font: 1 }, { name: archived, font: -1 },
  { name: loose, font: -1 }, { name: 'fonts/loose.ttf', font: -1 }
 ]);
 assert.deepEqual(catalog.manifest.scene.scripting.objects.map(o => [o.fontAsset, o.nativeLayer]), [[reference, 0], [archived, -1]]);
 assert.equal(catalog.manifest.scene.fonts[1].glyphs.find(g => g.code === 65).advance, 96);
 assert.deepEqual(catalog.report.files.map(f => f.name), ['scene.json']);
 assert.equal(catalog.manifest.assets.length, 2); ++cases;
 const scriptFallback = importProject(projectDir, { assets: engineAssets, fontAtlases: { '*': fallbackEntry }, scratchRoot: root });
 assert.deepEqual(scriptFallback.manifest.scene.scripting.fontAssets, [
  { name: archived, font: 0 }, { name: loose, font: 0 }, { name: 'fonts/loose.ttf', font: 0 }
 ]);
 assert.deepEqual(scriptFallback.manifest.scene.scripting.objects.map(o => o.fontAsset), [undefined, archived]);
 assert.equal(scriptFallback.manifest.scene.fonts.length, 1); ++cases;
 const badAlternate = { [reference]: entry, [alternate]: darkEntry };
 assert.throws(() => importProject(projectDir, { fontAtlases: badAlternate, scratchRoot: root }), /nonwhite RGB/);
 const partialAlternate = importProject(projectDir, { fontAtlases: badAlternate, partial: true, scratchRoot: root });
 assert(!partialAlternate.manifest.scene.scripting.fontAssets.some(f => f.name === alternate));
 assert.equal(partialAlternate.manifest.scene.fonts.length, 1); ++cases;
 for (let i = 0; i < 260; ++i) fs.writeFileSync(path.join(fontDir, `limit${i}.ttf`), '');
 const limited = importProject(projectDir, { fontAtlases: { [reference]: entry, [alternate]: alternateEntry }, scratchRoot: root });
 assert.equal(limited.manifest.scene.scripting.fontAssets.length, 256);
 assert(limited.manifest.warnings.includes('SceneScript font catalog stopped after 256 entries.'));
 assert(limited.manifest.scene.scripting.fontAssets.some(f => f.name === alternate && f.font === 1)); ++cases;
 fs.writeFileSync(path.join(projectDir, 'scene.json'), JSON.stringify({ ...scene, objects: [text(1, { text: 'A' })] }));
 const noScripts = importProject(projectDir, { fontAtlases: { [reference]: entry, [alternate]: alternateEntry }, scratchRoot: root });
 assert.equal(noScripts.manifest.version, 11);
 assert.equal(noScripts.manifest.scene.scripting, undefined);
 assert.equal(noScripts.manifest.scene.fonts.length, 1); ++cases;
 for(const args of [['--font-atlases'],['--font-atlases',path.join(root,'missing.json')]]){const result=spawnSync(process.execPath,[path.resolve(__dirname,'../tools/import_we.cjs'),projectDir,'--out',out+'bad.lsw',...args],{encoding:'utf8'});assert.equal(result.status,1);assert(!fs.existsSync(out+'bad.lsw'));++cases;}
 fs.writeFileSync(path.join(projectDir,'project.json'),JSON.stringify({type:'web',file:'index.html'}));assert.throws(()=>importProject(projectDir,{fontAtlases:{[reference]:entry}}),/only for scene/);++cases;
 console.log('we_text PASS cases='+cases+' automatic_atlas=PASS explicit_precedence=PASS fallback_atlas=PASS rollback=PASS text_bindings=PASS cli_relative_mapping=PASS');
} finally { fs.rmSync(root,{recursive:true,force:true}); }
