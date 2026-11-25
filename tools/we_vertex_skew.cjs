'use strict';

const { createHash } = require('node:crypto');

const file = 'effects/skew/effect.json';
const stockAssets = [
  file, 'materials/effects/skew.json', 'shaders/effects/skew.vert', 'shaders/effects/skew.frag',
];
const stockMaterial = 'c33392d43d2f6a2733f836d6c9f80279622b7193b16b45f71fc3f556f9f89dc5';
const stockProfiles = [
  [
    'b7f93039569adeaad9217a39b27f8c385dd12749b1404b5fe17c9ac9e8dd0d23',
    stockMaterial,
    'ca8c464bab00adbdde1446af9d970d537c06e22c03db7284dd4b7817cb019c33',
    'c844e9c5f4643ffd9ede724496d490991d79b67c2a1c3b188aef5b20b16c9487',
  ],
  [
    // The legacy bundled preview uses the unreduced framebuffer resolution.
    '6aa27d83fae71e352abd1053be2346513598ba08786a4ef6d145b926933361c4',
    stockMaterial,
    'a066f9a44eca4d1e373005b6f248ff232688c3a0e5aabfb19a767107b4607f05',
    '6605e713694b897301b384c58107b9ca25c839beb81b2859ff068bcbf44a1d0b',
  ],
];
const controls = ['top', 'bottom', 'left', 'right'];
const legacyControls = ['Top', 'Bottom', 'Left', 'Right'];
const decimalNumber = /^[+-]?(?:\d+(?:\.\d*)?|\.\d+)(?:e[+-]?\d+)?$/i;

function isVertexEffect(effect) {
  return effect.file === file && Array.isArray(effect.passes) && effect.passes.some(pass => {
    const mode = pass?.combos?.MODE;
    const saved = mode && typeof mode === 'object' && !Array.isArray(mode) ? mode.value : mode;
    return saved === 1 || saved === true ||
      (typeof saved === 'string' && decimalNumber.test(saved.trim()) && Number(saved) === 1);
  });
}

function onlyKeys(value, keys) {
  return value && typeof value === 'object' && !Array.isArray(value) && Object.keys(value).every(key => keys.includes(key));
}

function normalize(effect, read) {
  if (!onlyKeys(effect, ['file', 'id', 'name', 'passes', 'visible']) || effect.passes.length !== 1 ||
      (effect.visible !== undefined && effect.visible !== true))
    throw Error('Vertex Skew requires a single static, visible stock pass');
  const [pass] = effect.passes;
  if (!onlyKeys(pass, ['id', 'combos', 'constantshadervalues']) || !onlyKeys(pass.combos, ['MODE', 'REPEAT']) ||
      pass.combos.MODE !== 1 || ![undefined, 0, 1].includes(pass.combos.REPEAT))
    throw Error('Vertex Skew requires static stock MODE and REPEAT settings');
  const values = pass.constantshadervalues === undefined ? {} : pass.constantshadervalues;
  if (!onlyKeys(values, [...controls, ...legacyControls])) throw Error('Vertex Skew has unsupported parameter overrides');
  const skew = controls.map((key, index) => {
    const alias = legacyControls[index];
    if (!Object.hasOwn(values, key)) return Object.hasOwn(values, alias) ? values[alias] : 0;
    if (Object.hasOwn(values, alias)) throw Error('Vertex Skew has conflicting parameter aliases for ' + key);
    return values[key];
  });
  if (skew.some(value => !Number.isFinite(value) || Math.abs(value) > 2))
    throw Error('Vertex Skew requires static numeric offsets in [-2, 2]');
  let profiles = stockProfiles;
  for (const [index, name] of stockAssets.entries()) {
    const digest = createHash('sha256').update(read(name, 64 * 1024)).digest('hex');
    profiles = profiles.filter(profile => profile[index] === digest);
    if (!profiles.length) throw Error('Unreviewed stock Skew asset: ' + name);
  }
  return skew;
}

module.exports = { isVertexEffect, normalize };
