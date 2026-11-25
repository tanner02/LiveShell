'use strict';

const assert = require('node:assert/strict');
const { createHash } = require('node:crypto');
const fs = require('node:fs');
const path = require('node:path');
const { parseTexture } = require('../tools/import_we.cjs');
const { file, verifyGraph, decodeNoise, normalize } = require('../tools/we_foliagesway.cjs');

const defaults = { type: 'foliagesway', strength: .4, speed: 5, phase: .5, power: 1, ratio: .3,
  direction: 0, noiseScale: .05 };
const lucy = { file, id: 82, name: '', visible: true, passes: [{ id: 123, constantshadervalues: {
  phase: 1.24, power: 1.21, ratio: 4.9000001, scale: 0, scrolldirection: .53999561, speeduv: 5, strength: .40000001,
} }] };

assert.deepEqual(normalize({ file }), defaults);
assert.deepEqual(normalize(lucy), { type: 'foliagesway', strength: .40000001, speed: 5, phase: 1.24,
  power: 1.21, ratio: 4.9000001, direction: .53999561, noiseScale: 0 });
assert.equal(normalize({ ...lucy, visible: false }), null);
assert.deepEqual(normalize({ file, passes: [{ combos: { MODE: 0, MASK: '0' },
  textures: [null, { name: '' }, 'util/noise'], constantshadervalues: { scale: { value: ' 8.3e-1 ' } },
}] }), { ...defaults, noiseScale: .83 });
const maskTexture = 'masks/foliage';
assert.deepEqual(normalize({ file, passes: [{ combos: { MODE: 0, MASK: 1 },
  textures: [null, maskTexture, 'util/noise'],
}] }), { ...defaults, maskTexture });
assert.deepEqual(normalize({ file, passes: [{ textures: [null, { name: maskTexture }] }] }),
  { ...defaults, maskTexture });
assert.deepEqual(normalize({ file, passes: [{ combos: { MASK: 0 }, textures: [null, maskTexture] }] }),
  defaults);

for (const [override, reason] of [
  [{ combos: { MODE: 1 } }, /MODE=0/],
  [{ combos: { MODE: 1, MASK: 1 }, textures: [null, maskTexture] }, /MODE=0/],
  [{ combos: { MASK: 1 } }, /mask texture/i],
  [{ combos: { MASK: 2 } }, /MASK/],
  [{ combos: { AUDIO: 0 } }, /unsupported field AUDIO/],
  [{ combos: { MODE: { value: 0, script: '' } } }, /MODE=0/],
  [{ target: '_rt_custom' }, /unsupported field target/],
  [{ textures: ['other'] }, /source texture override/],
  [{ textures: [null, '../mask'] }, /mask texture/i],
  [{ textures: [null, { name: maskTexture, script: '' }] }, /unsupported field script/],
  [{ textures: [null, null, 'other'] }, /built-in noise texture/],
  [{ constantshadervalues: { speed: 1 } }, /unsupported field speed/],
  [{ constantshadervalues: { scale: { value: .5, user: 'scale' } } }, /unsupported field user/],
  [{ constantshadervalues: { ratio: 0 } }, /ratio requires a finite static number/],
  [{ constantshadervalues: { speeduv: Infinity } }, /speeduv requires a finite static number/],
  [{ constantshadervalues: { scale: 16.001 } }, /scale requires a finite static number/],
]) assert.throws(() => normalize({ file, passes: [override] }), reason);
assert.throws(() => normalize({ file, visible: { value: true } }), /static boolean visibility/);
assert.throws(() => normalize({ file, passes: [{}, {}] }), /one built-in pass/);
assert.throws(() => verifyGraph(name => {
  assert.equal(name, file);
  return Buffer.from('modified');
}), /Unrecognized foliage sway graph member/);
assert.throws(() => decodeNoise(Buffer.from('modified'), () => assert.fail('decoded an unrecognized texture')),
  /Unrecognized foliage sway noise texture/);

// Supplying the installed asset root also checks the raw package members and pixel bytes.
if (process.argv[2]) {
  const root = process.argv[2];
  const read = name => fs.readFileSync(path.join(root, name));
  verifyGraph(read);
  const { images: [{ width, height, data }] } = decodeNoise(read('materials/util/noise.tex'), parseTexture);
  assert.equal(width, 256);
  assert.equal(height, 256);
  assert.equal(createHash('sha256').update(data).digest('hex'),
    'c12547ed09c2144deb6c49841d1d09e1cf51d258ed42efc0adb82d6e0ab58fc6');
  assert.deepEqual([0, 255, 255 * 256, 65535].map(i => data[4 * i + 1]), [196, 2, 52, 226]);
}

console.log('Foliage sway import controls and source checks passed.');
