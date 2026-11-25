'use strict';
const { savedEffectUser } = require('./we_effect_bindings.cjs');

const { createHash } = require('node:crypto');
const file = 'effects/localcontrast/effect.json';
const sources = [
  [file, '933d0150bc1790ab1d3469af3e3b8044a0ee06933fff508b7283f066c3f6be2a'],
  ['materials/effects/localcontrast_downsample4.json', '4c30b1370b72c6db95dce8558f397dd699cf838a02928ecb3c216e0da2df20c2'],
  ['materials/effects/localcontrast_gaussian_x.json', '16487a7f4c8a7a9274fc7466a772ee2c0827fb44167df741a00e8420fc43279f'],
  ['materials/effects/localcontrast_gaussian_y.json', '8c986e517215b656317540524deec8dc0288d0e0d0c2ef3a0a57832f65611f30'],
  ['materials/effects/localcontrast_combine.json', '0c24782f9d83e50711b96c436f0466fa2c19bfd5e683beeece8454da99c909d0'],
  ['shaders/effects/localcontrast_downsample4.frag', '247c303a1925db1babae53f721710537338fe53810e94c38d1457444878f54f9'],
  ['shaders/effects/localcontrast_downsample4.vert', '522620fd19ca833762e965696c0c55e3136bae5442cec70227d5b32b32955747'],
  ['shaders/effects/localcontrast_gaussian.frag', 'bb847f608de8c34b6c400c8e54da9db33e5438a47ad837ba762390e9eae9f9b6'],
  ['shaders/effects/localcontrast_gaussian.vert', '514f192a941cfb2aa0fa1e2e7f8b7a04405f5169e557d10293ed4e3d4f326144'],
  ['shaders/effects/localcontrast_combine.frag', '57a442cc99d46c0a102890e58671acf05dca6c1510a405f5d627d8b67100d151'],
  ['shaders/effects/localcontrast_combine.vert', '208d5f52d8ad1d5bac439ad1c653e75fc9dc062ac6bb7f8ff87c1d18827c5dad'],
];

function requireValue(ok, message) {
  if (!ok) throw new Error(message);
}

function verifyGraph(read) {
  for (const [name, digest] of sources) {
    const bytes = read(name, 64 * 1024);
    requireValue(bytes instanceof Uint8Array && bytes.length <= 64 * 1024 &&
      createHash('sha256').update(bytes).digest('hex') === digest, 'Unrecognized local contrast member ' + name);
  }
}

function record(value, keys, label) {
  requireValue(value && (Object.getPrototypeOf(value) === Object.prototype ||
    Object.getPrototypeOf(value) === null), label + ' requires a record');
  for (const key of Reflect.ownKeys(value)) {
    requireValue(keys.includes(key) && Object.hasOwn(Object.getOwnPropertyDescriptor(value, key), 'value'),
      label + ' has unsupported field ' + String(key));
  }
}

function metadata(value, label) {
  requireValue(!Object.hasOwn(value, 'id') || (Number.isSafeInteger(value.id) && value.id >= 0),
    label + ' has invalid id');
  requireValue(!Object.hasOwn(value, 'name') || typeof value.name === 'string',
    label + ' has invalid name');
}

function scalePair(value) {
  if (typeof value === 'string' && /^\s*(?:\d+(?:\.\d*)?|\.\d+)\s+(?:\d+(?:\.\d*)?|\.\d+)\s*$/.test(value)) {
    value = value.trim().split(/\s+/).map(Number);
  }
  requireValue(Array.isArray(value) && value.length === 2 &&
    [value[0], value[1]].every(n => typeof n === 'number' && n >= .01 && n <= 2),
  'Local contrast scale requires two numbers in [0.01,2]');
  return value;
}

function normalize(effect, { properties, warn = () => {} } = {}) {
  record(effect, ['file', 'id', 'name', 'visible', 'passes'], 'Local contrast effect');
  metadata(effect, 'Local contrast effect');
  requireValue(effect.file === file, 'Local contrast requires the built-in graph');
  const boundVisibility = Object.hasOwn(effect, 'visible') && typeof effect.visible !== 'boolean';
  const visible = boundVisibility
    ? savedEffectUser(effect.visible, properties, 'bool', 'Local contrast visibility')
    : effect.visible;
  const passes = Object.hasOwn(effect, 'passes') ? effect.passes : [];
  requireValue(Array.isArray(passes) && passes.length <= 4, 'Local contrast requires up to four reviewed pass overrides');
  const scale = [1, 1];
  let strength = 1, boundStrength = false;
  for (const [index, pass] of passes.entries()) {
    const label = 'Local contrast pass ' + (index + 1);
    record(pass, ['id', 'name', 'combos', 'constantshadervalues'], label);
    metadata(pass, label);
    if (Object.hasOwn(pass, 'combos')) {
      record(pass.combos, index === 2 ? ['VERTICAL'] : [], label + ' options');
      if (Object.hasOwn(pass.combos, 'VERTICAL'))
        requireValue(pass.combos.VERTICAL === 1 || pass.combos.VERTICAL === '1', label + ' requires the vertical axis');
    }
    if (!Object.hasOwn(pass, 'constantshadervalues')) continue;
    const constants = pass.constantshadervalues;
    record(constants, index === 0 ? [] : index === 3 ? ['strength'] : ['scale'], label + ' constants');
    if (Object.hasOwn(constants, 'scale')) scale[index - 1] = scalePair(constants.scale)[index - 1];
    if (Object.hasOwn(constants, 'strength')) {
      boundStrength = typeof constants.strength === 'object';
      strength = boundStrength
        ? savedEffectUser(constants.strength, properties, 'slider', 'Local contrast strength')
        : constants.strength;
      requireValue(typeof strength === 'number' && strength >= .01 && strength <= 5,
        'Local contrast strength requires a number in [0.01,5]');
    }
  }
  if (boundVisibility) warn('uses initial user visibility. Runtime property changes are unsupported.');
  if (visible === false) return null;
  if (boundStrength) warn('strength uses its initial user value. Runtime property changes are unsupported.');
  return { type: 'localcontrast', strength, scale };
}

module.exports = { file, verifyGraph, normalize };
