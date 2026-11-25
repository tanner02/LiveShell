'use strict';

const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const { file, normalize, verifyGraph } = require('../tools/we_waterflow.cjs');

const options = { type: 'waterflow', linearBlend: false, speed: 1, strength: 1, phaseScale: 2, feather: .4 };
const defaults = { options, flowTexture: 'util/noflow', phaseTexture: 'effects/waterflowphase' };
assert.deepEqual(normalize({ file }), defaults);
assert.deepEqual(normalize({ file, passes: [{ textures: [null, { name: '' }, ''] }] }), defaults);
assert.deepEqual(normalize({ file, passes: [{ combos: { POSITION: '0' }, textures: null }] }), defaults);

const authored = { file, id: 3, name: 'Flow', visible: true, passes: [{
  id: 4,
  textures: [null, 'masks/example-flow', { name: 'effects/example-phase.tex' }],
  constantshadervalues: { Speed: { value: ' 1.2e-1 ' }, Strength: -.05, phaseScale: 5, feather: .3 },
}] };
assert.deepEqual(normalize(authored), {
  options: { type: 'waterflow', linearBlend: false, speed: .12, strength: -.05, phaseScale: 5, feather: .3 },
  flowTexture: 'masks/example-flow',
  phaseTexture: 'effects/example-phase.tex',
});
assert.equal(normalize({ ...authored, visible: false }), null);
assert.equal(normalize({ file, passes: [{ constantshadervalues: { strength: 9 } }] }).options.strength, 9);
assert.deepEqual(normalize({ file }, { linearBlend: true }), {
  ...defaults, options: { ...options, linearBlend: true },
});
assert.throws(() => normalize(authored, { linearBlend: true }), /feather is unsupported/);

const staticWrapper = { script: null, user: null, value: .03 };
assert.deepEqual(normalize({ file, passes: [{ constantshadervalues: {
  speed: staticWrapper, strength: staticWrapper,
} }] }), { ...defaults, options: { ...options, speed: .03, strength: .03 } });

const bound = { file, passes: [{ constantshadervalues: {
  speed: { user: 'c_fe_speed', value: .25 },
  strength: { user: 'c_fe_strength', value: 1 },
  phasescale: .5,
} }] };
const properties = {
  c_fe_speed: { type: 'slider', value: .5 },
  c_fe_strength: { type: 'slider', value: 0 },
};
const warnings = [];
assert.deepEqual(normalize(bound, { properties, warn: message => warnings.push(message) }), {
  ...defaults, options: { ...options, speed: .5, strength: 0, phaseScale: .5 },
});
assert.deepEqual(warnings, [
  'speed uses its initial user value. Runtime property changes are unsupported.',
  'strength uses its initial user value. Runtime property changes are unsupported.',
]);
assert.throws(() => normalize(bound), /Water Flow speed/);
for (const c_fe_speed of [{ type: 'bool', value: true }, { type: 'slider', value: '0.5' }, { type: 'slider', value: 65 }]) {
  assert.throws(() => normalize(bound, { properties: { ...properties, c_fe_speed } }), /Water Flow speed/);
}
assert.throws(() => normalize({ file, passes: [{ constantshadervalues: {
  phasescale: { user: 'c_fe_speed', value: .25 },
} }] }, { properties }), /requires a static value/);

for (const [override, reason] of [
  [{ combos: { POSITION: 1 } }, /POSITION=0/],
  [{ combos: { POSITION: 2 } }, /POSITION=0/],
  [{ combos: { POSITION: { value: 0, script: '' } } }, /POSITION=0/],
  [{ combos: { MASK: 0 } }, /unsupported field MASK/],
  [{ material: 'changed.json' }, /unsupported field material/],
  [{ target: '_rt_new' }, /unsupported field target/],
  [{ textures: ['source'] }, /source texture override/],
  [{ textures: [null, null, null, 'extra'] }, /up to three texture slots/],
  [{ textures: [null, { name: 'flow', user: 'art' }] }, /unsupported field user/],
  [{ textures: [null, '_rt_dynamic'] }, /asset texture name/],
  [{ textures: [null, null, 'render:phase'] }, /asset texture name/],
  [{ constantshadervalues: { phase: 1 } }, /unsupported control phase/],
  [{ constantshadervalues: { speed: 1, SPEED: 1 } }, /duplicate control speed/],
  [{ constantshadervalues: { speed: { ...staticWrapper, script: 'custom' } } }, /requires a static value/],
  [{ constantshadervalues: { speed: Infinity } }, /finite static number/],
  [{ constantshadervalues: { strength: -17 } }, /finite static number/],
  [{ constantshadervalues: { phasescale: '0x1' } }, /finite static number/],
  [{ constantshadervalues: { feather: 0 } }, /finite static number/],
]) assert.throws(() => normalize({ file, passes: [override] }), reason);
assert.throws(() => normalize({ file: 'custom/effect.json' }), /built-in graph/);
assert.throws(() => normalize({ file, passes: [{}, {}] }), /one built-in pass/);
assert.throws(() => normalize({ file, visible: { value: true, user: 'visible' } }), /static boolean visibility/);
assert.throws(() => verifyGraph((name, limit) => {
  assert.equal(name, file);
  assert.equal(limit, 64 * 1024);
  return Buffer.from('{"passes":[]}');
}), /Unrecognized Water Flow graph member effects\/waterflow\/effect.json/);

if (process.argv[2]) {
  const root = process.argv[2];
  const read = name => fs.readFileSync(path.join(root, name));
  assert.deepEqual(verifyGraph(read), { linearBlend: false });
  assert.throws(() => verifyGraph(name => {
    const bytes = read(name);
    return name.endsWith('/waterflow.frag') ? Buffer.concat([bytes, Buffer.from('\n')]) : bytes;
  }), /Unrecognized Water Flow graph member shaders\/effects\/waterflow.frag/);
  assert.throws(() => verifyGraph(name => {
    if (name === 'shaders/effects/waterflow.frag') {
      // A supplied shader takes precedence over the installed nested stock shader.
      return Buffer.from('altered shader');
    }
    return read(name);
  }), /Unrecognized Water Flow graph member shaders\/effects\/waterflow.frag/);
  assert.throws(() => verifyGraph(name => {
    if (name === 'shaders/effects/waterflow.vert') {
      return read('effects/waterflow/preview/shaders/effects/waterflow.vert');
    }
    return read(name);
  }), /Water Flow graph member shaders\/effects\/waterflow.frag for the verified vertex/);
}

console.log('Water Flow import controls and source checks passed.');
