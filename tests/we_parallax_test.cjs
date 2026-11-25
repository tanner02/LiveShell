'use strict';

const assert = require('node:assert/strict');
const test = require('node:test');
const { readParallax, readDepth } = require('../tools/we_parallax.cjs');

test('camera parallax uses authored defaults only when enabled', () => {
  const warnings = [];
  const warn = message => warnings.push(message);
  assert.equal(readParallax({}, undefined, warn), undefined);
  assert.equal(readParallax({ cameraparallax: { value: false, user: 'enable' } }, {}, warn), undefined);
  assert.deepEqual(readParallax({ cameraparallax: true }, {}, warn), { amount: .5, delay: .1, influence: .5 });
  assert.deepEqual(warnings, []);
  assert.equal(readParallax({ cameraparallax: 1 }, {}, warn), undefined);
  assert.match(warnings.pop(), /expected a boolean/i);
});

test('project settings override saved values and preserve zero and signed values', () => {
  const general = {
    cameraparallax: { user: 'enabled', value: false },
    cameraparallaxamount: .0001,
    cameraparallaxdelay: { user: 'delay', value: 1.6 },
    cameraparallaxmouseinfluence: { user: 'strength', value: -100 }
  };
  const properties = { enabled: { value: true }, delay: { value: 0 } };
  assert.deepEqual(readParallax(general, properties), { amount: .0001, delay: 0, influence: -100 });
  assert.equal(readParallax(general, {}), undefined);
  assert.deepEqual(readDepth({ user: 'strength', value: '-2.25 0' }, properties), [-2.25, 0]);
  assert.deepEqual(readDepth({ user: 'depth', value: '1 .5' }, { depth: { value: [0, 0] } }), [0, 0]);
  assert.equal(readDepth(undefined), undefined);
});

test('dynamic settings retain a saved snapshot and invalid values warn', () => {
  const warnings = [];
  const warn = message => warnings.push(message);
  const source = { cameraparallax: { script: 'unused', value: true } };
  assert.deepEqual(readParallax(source, {}, warn), { amount: .5, delay: .1, influence: .5 });
  assert.deepEqual(readDepth({ animation: {}, value: '5.5 3.9' }, {}, warn, 'Object 375'), [5.5, 3.9]);
  assert.match(warnings.shift(), /Camera parallax enable.*initial value only/);
  assert.match(warnings.shift(), /Object 375.*initial value only/);

  for (const [field, invalid] of [
    ['cameraparallaxamount', 17], ['cameraparallaxdelay', -.1],
    ['cameraparallaxmouseinfluence', -1001], ['cameraparallaxamount', '1'],
    ['cameraparallaxdelay', { script: 'unused' }]
  ]) {
    assert.equal(readParallax({ cameraparallax: true, [field]: invalid }, {}, warn), undefined);
    assert.match(warnings.pop(), /Invalid camera parallax/);
  }
  for (const invalid of [null, {}, '1 2 3', '1 1001', [-1001, 0], [0, Infinity], [0, '1'], [0, ,]]) {
    assert.equal(readDepth(invalid, {}, warn), undefined);
    assert.match(warnings.pop(), /Invalid Layer parallax depth/);
  }
  assert.deepEqual(readDepth(' -1000\t1000 '), [-1000, 1000]);
});
