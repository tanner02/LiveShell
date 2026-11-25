'use strict';
// Wholly authored flow/phase/mask source fixture; installed projects stay untouched.
const fs = require('node:fs'), path = require('node:path'), assert = require('node:assert/strict');
const { importProject } = require('./import_we.cjs');
const destination = path.resolve(process.argv[2] || path.join(__dirname, '../work/shake-demo'));
const root = path.join(destination, 'source'); fs.mkdirSync(path.join(root, 'materials'), { recursive: true });
const authored = new Map();
function u32(n) { const b = Buffer.alloc(4); b.writeUInt32LE(n); return b; }
function texture(width, storageWidth, pixels) {
  assert.equal(pixels.length, storageWidth * 4);
  return Buffer.concat([Buffer.from('TEXV0005\0TEXI0001\0'), ...[0, 0, storageWidth, 1, width, 1, 0].map(u32),
    Buffer.from('TEXB0001\0'), u32(1), u32(1), u32(storageWidth), u32(1), u32(pixels.length), pixels]);
}
function tex(name, width, storageWidth, bytes) { const pixels = Buffer.from(bytes); authored.set(name, pixels);
  fs.writeFileSync(path.join(root, 'materials/' + name + '.tex'), texture(width, storageWidth, pixels)); }
function json(name, value) { fs.writeFileSync(path.join(root, name), JSON.stringify(value, null, 2)); }
tex('source', 4, 4, [10,20,240,255, 60,20,190,255, 110,20,140,255, 160,20,90,255]);
tex('flow', 1, 2, [255,127,0,0, 0,127,0,0]);
tex('phase', 1, 4, [0,0,0,0, 64,0,0,0, 128,0,0,0, 255,0,0,0]);
tex('mask', 1, 2, [255,0,0,0, 0,0,0,0]);
json('project.json', { title: 'Authored shake flow, phase and displaced-mask test', type: 'scene', file: 'scene.json', general: { properties: {} } });
json('model.json', { material: 'materials/base.json', autosize: true, cropoffset: '0 0', width: 4, height: 1 });
json('materials/base.json', { passes: [{ shader: 'genericimage4', blending: 'translucent', cullmode: 'nocull', depthtest: 'disabled', depthwrite: 'disabled', textures: ['source'] }] });
json('scene.json', { general: { orthogonalprojection: { width: 320, height: 180, auto: false }, clearcolor: '0 0 0' }, objects: [{
  id: 1, image: 'model.json', origin: '160 90 0', size: '4 1', scale: '80 180 1', angles: '0 0 0', alpha: 1, color: '1 1 1', visible: true,
  effects: [{ file: 'effects/shake/effect.json', visible: true, passes: [{ constantshadervalues: { speed: 1, strength: .5 },
    combos: { MASK: 1, TIMEOFFSET: 1, NOISE: 0, DIRECTION: 0, AUDIOPROCESSING: 0 }, textures: [null, 'flow', 'phase', 'mask'] }] }]
}] });
const imported = importProject(root, { scratchRoot: destination });
assert.equal(imported.manifest.version, 8); assert.equal(imported.manifest.assets.length, 4);
const effect = imported.manifest.scene.layers[0].effects[0]; assert.equal(effect.type, 'shake');
assert.deepEqual(effect.flowUvScale, [.5, 1]); assert.deepEqual(effect.maskUvScale, [.5, 1]);
const payload = 12 + imported.bundle.readUInt32LE(8);
for (const [field, name] of [['flow', 'flow'], ['timeOffset', 'phase'], ['mask', 'mask']]) {
  const asset = imported.manifest.assets[effect[field]], expected = authored.get(name);
  assert.equal(asset.role, 'data'); assert.equal(asset.height, 1); assert.equal(asset.width, expected.length / 4);
  assert.deepEqual(imported.bundle.subarray(payload + asset.offset, payload + asset.offset + asset.length), expected);
}
const out = path.join(destination, 'ShakeTest.lsw'); fs.writeFileSync(out, imported.bundle);
fs.writeFileSync(out + '.report.json', JSON.stringify(imported.report, null, 2));
console.log(JSON.stringify({ out, source: root, version: 8, bytes: imported.bundle.length, assets: 4, warnings: imported.report.warnings }));
