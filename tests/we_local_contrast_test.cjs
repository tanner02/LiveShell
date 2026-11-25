'use strict';
const assert = require('node:assert/strict');
const { file, verifyGraph, normalize } = require('../tools/we_local_contrast.cjs');

const exact = { file, visible: true, id: 257, name: '', passes: [
  { id: 258 },
  { id: 259, constantshadervalues: { scale: '2 .77' } },
  { id: 260, combos: { VERTICAL: 1 }, constantshadervalues: { scale: '1.1 1.5' } },
  { id: 261, constantshadervalues: { strength: 3.0699999 } },
] };
assert.deepEqual(normalize(exact), { type: 'localcontrast', scale: [2, 1.5], strength: 3.0699999 });
assert.deepEqual(normalize({ file }), { type: 'localcontrast', scale: [1, 1], strength: 1 });
assert.equal(normalize({ ...exact, visible: false }), null);
const bound = structuredClone(exact);
bound.visible = { user: 'enabled', value: false };
bound.passes[3].constantshadervalues.strength = { user: 'strength', value: .25 };
const values = {
  enabled: { type: 'bool', value: true },
  strength: { type: 'slider', value: 2 },
};
const warnings = [];
assert.deepEqual(normalize(bound, { properties: values, warn: message => warnings.push(message) }),
  { type: 'localcontrast', scale: [2, 1.5], strength: 2 });
assert.equal(warnings.length, 2);
assert.equal(normalize(bound, { properties: { ...values, enabled: { type: 'bool', value: false } } }), null);
assert.throws(() => normalize(bound), /declared bool/);
assert.throws(() => normalize(bound, { properties: { ...values, strength: { type: 'bool', value: true } } }),
  /declared slider/);
assert.throws(() => normalize(bound, { properties: { ...values, strength: { type: 'slider', value: 6 } } }),
  /strength requires a number/);

for (const mutate of [
  effect => { effect.visible = { script: 'throw Error("unexpected")' }; },
  effect => { effect.passes[0].textures = ['alternate']; },
  effect => { effect.passes[1].combos = { KERNEL: 2 }; },
  effect => { effect.passes[2].combos.VERTICAL = 0; },
  effect => { effect.passes[2].constantshadervalues.scale = { value: '1 1', user: 'scale' }; },
  effect => { effect.passes[3].constantshadervalues.strength = '3.07'; },
  effect => { effect.passes[3].combos = { GREYSCALE: 1 }; },
  effect => { effect.passes[3].constantshadervalues.strength = 6; },
]) {
  const candidate = JSON.parse(JSON.stringify(exact));
  mutate(candidate);
  assert.throws(() => normalize(candidate), /Local contrast/);
}
let reads = 0;
assert.throws(() => verifyGraph((name, maximum) => {
  assert.equal(name, file);
  assert.equal(maximum, 65536);
  reads++;
  return Buffer.from('changed graph');
}), /Unrecognized local contrast member/);
assert.equal(reads, 1);
console.log('Local contrast import controls PASS');
