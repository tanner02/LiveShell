'use strict';

const { createHash } = require('node:crypto');
const { savedValue } = require('./we_parallax.cjs');

const directory = 'effects/blur/';
const file = directory + 'effect.json';
const legacySources = new Map([
  [file, '4f0e25fca558d9c732e7b485a36c042b3065562fabff655f1f9d93178d919c79'],
  ['materials/effects/blur_combine.json', 'd4647bfd97e4b0d0cc17e16393d9de68437602bfac55c6cdb598dddcdcd42b47'],
  ['shaders/effects/blur_combine.frag', '1e9b2e2f26a68903f9301db4b11a78afddcf5e0b1ca6d257729828befb461942'],
  ['shaders/effects/blur_downsample4.frag', '9dc481ce9dca44445796c36d32d5c914a3322c9a49d25e6095526887b3807637'],
  ['shaders/effects/blur_downsample4.vert', '5c2fe418e2d042e14001777f428fcfb7e8c13abe58d3d104219cda82e95d0f7f'],
  ['shaders/effects/blur_gaussian.frag', '44bd93aebd3604b7221cf30547675fdbda510cacf476021e8dc498746e4f87ac'],
  ['shaders/effects/blur_gaussian.vert', '683df2d8b86fd0a3f0094cc1ed16565be7a8a2245cc0be68bc0da82837c4a9ff'],
]);
const sources = [
  [file, '6369739fa69cbbdcd53d899c8a56f5308bd0f9e68c29be4ef2f6f399a824364c'],
  ['materials/effects/blur_combine.json', '7b2514d3de53a7a3b28f69df57ae1a25d1f8210462d47dce348666a33f7f3d19', true],
  ['materials/effects/blur_downsample4.json', '8859eaa96bf6ee1807fc31213476655ffd66b3429648487b7c0d06778ae5751d', true],
  ['materials/effects/blur_gaussian_x.json', '7f46fb9cda12d97bfc4a96f2fd421d9d87a2da6fd7747fc7fe990c8569838e47', true],
  ['materials/effects/blur_gaussian_y.json', '84ba15181c829e0e0dcaeaa377a7cae826435fdeac11420b889935c32b8b1588', true],
  ['shaders/effects/blur_combine.frag', 'f0ba8bf7a60aad077fa4f6538c66ea1e258d1470819cc7bd57c4416bf5c13298', true],
  ['shaders/effects/blur_combine.vert', '208d5f52d8ad1d5bac439ad1c653e75fc9dc062ac6bb7f8ff87c1d18827c5dad', true],
  ['shaders/effects/blur_downsample4.frag', '247c303a1925db1babae53f721710537338fe53810e94c38d1457444878f54f9', true],
  ['shaders/effects/blur_downsample4.vert', '522620fd19ca833762e965696c0c55e3136bae5442cec70227d5b32b32955747', true],
  ['shaders/effects/blur_gaussian.frag', 'bb847f608de8c34b6c400c8e54da9db33e5438a47ad837ba762390e9eae9f9b6', true],
  ['shaders/effects/blur_gaussian.vert', '514f192a941cfb2aa0fa1e2e7f8b7a04405f5169e557d10293ed4e3d4f326144', true],
  ['shaders/common.h', 'acf56edaeca256e6d40b4fc29ababe1f9742197300c418589137911bc8f82ed1'],
  ['shaders/common_blending.h', 'f1cf5473991614784a7feafbd34c65b83a27851bfe9d763ca9c8c3fcbb2dcc6b'],
  ['shaders/common_composite.h', 'da0b438aa2129f932291511ca922e9c9605d36081ef0d1e8d7c33a1f3bc33f7f'],
];
const comboFields = [[], ['VERTICAL', 'KERNEL'], ['VERTICAL', 'KERNEL'],
  ['COMPOSITE', 'BLENDMODE', 'COMPOSITEMONO', 'BLURALPHA', 'MASK']];
const valueFields = [[], ['scale'], ['scale'], ['compositecolor', 'compositealpha', 'compositeoffset']];
const decimal = /^[+-]?(?:\d+(?:\.\d*)?|\.\d+)(?:e[+-]?\d+)?$/i;

function check(ok, reason) {
  if (!ok) throw Error('Unsupported Blur: ' + reason);
}

function verifyGraph(read) {
  const limit = 64 * 1024;
  for (const [name, expected, installedLayout] of sources) {
    let bytes;
    try { bytes = read(name, limit); }
    catch (error) {
      if (!installedLayout || error.code !== 'ENOENT') throw error;
      bytes = read(directory + name, limit);
    }
    check(bytes instanceof Uint8Array && bytes.length <= limit &&
      createHash('sha256').update(bytes).digest('hex') === expected, 'unrecognized graph member ' + name);
  }
}

function usesLegacyDefinition(read) {
  return createHash('sha256').update(read(file, 64 * 1024)).digest('hex') === legacySources.get(file);
}

function verifyLegacyGraph(read) {
  for (const [name, expected] of sources) {
    // The older definition is shipped in the preview project with flat
    // effect assets. Its shaders do not include the modern shared headers.
    if (name.startsWith('shaders/common')) continue;
    const bytes = read(name, 64 * 1024);
    check(bytes instanceof Uint8Array && bytes.length <= 64 * 1024 &&
      createHash('sha256').update(bytes).digest('hex') === (legacySources.get(name) ?? expected),
    'unrecognized legacy graph member ' + name);
  }
}

function fields(record, allowed, label) {
  check(record && [Object.prototype, null].includes(Object.getPrototypeOf(record)), label + ' must be an object');
  for (const key of Reflect.ownKeys(record)) {
    check(allowed.includes(key) && Object.hasOwn(Object.getOwnPropertyDescriptor(record, key), 'value'),
      label + ' has unsupported field ' + String(key));
  }
  return record;
}

function metadata(record, label) {
  check(record.id === undefined || Number.isSafeInteger(record.id) && record.id >= 0, label + ' has invalid id');
  check(record.name === undefined || typeof record.name === 'string', label + ' has invalid name');
}

function number(value, min, max, label) {
  check(Number.isFinite(value) && value >= min && value <= max, label + ' outside [' + min + ', ' + max + ']');
  return value;
}

function vector(value, size, min, max, label) {
  if (typeof value === 'string') {
    const tokens = value.trim().split(/\s+/);
    check(value.length <= 128 && tokens.every(token => decimal.test(token)), label + ' must contain decimal components');
    value = tokens.map(Number);
  }
  check(Array.isArray(value) && value.length === size, label + ' must have ' + size + ' components');
  return Array.from(value, part => number(part, min, max, label));
}

function combo(value, fallback, max, label) {
  if (value === undefined) return fallback;
  if (typeof value === 'string' && /^[0-3]$/.test(value)) value = Number(value);
  check(Number.isInteger(value) && value >= 0 && value <= max, label + ' has an unsupported value');
  return value;
}

function maskName(value) {
  check(typeof value === 'string' && value.length > 0 && value.length <= 512 &&
    !/[\x00-\x1f\x7f\\:*?"<>|]/.test(value) && !/^_rt_|^render(?:target)?[:/]/i.test(value) &&
    !value.split('/').some(part => !part || part === '.' || part === '..') && !/\.(tex|json)$/i.test(value),
  'mask requires a canonical asset name');
  return value;
}

function normalize(effect, { objectID, properties, warn = () => {} } = {}) {
  fields(effect, ['file', 'id', 'name', 'visible', 'passes'], 'effect');
  metadata(effect, 'effect');
  check(effect.file === file, 'requires the stock graph');
  function initial(value, label) {
    if (!value || typeof value !== 'object' || Array.isArray(value)) return value;
    fields(value, ['value', 'user'], label);
    check(Object.hasOwn(value, 'value') && (value.user === undefined ||
      typeof value.user === 'string' && value.user.trim()), label + ' requires a saved value');
    if (value.user !== undefined) warn(label + ' uses the imported user setting. Live user binding is unsupported.');
    return savedValue(value, properties, warn, label);
  }
  const visible = initial(effect.visible, 'visibility');
  check(visible === undefined || typeof visible === 'boolean', 'visibility must be boolean');
  if (visible === false) return null;

  const passes = effect.passes === undefined ? [] : effect.passes;
  check(Array.isArray(passes) && passes.length <= 4, 'requires up to four stock pass overrides');
  const stages = comboFields.map((allowed, index) => {
    const label = 'pass ' + index;
    const stage = fields(index < passes.length ? passes[index] : {}, ['id', 'name', 'combos', 'constantshadervalues', 'textures'], label);
    metadata(stage, label);
    const options = fields(stage.combos ?? {}, allowed, label + ' combos');
    const values = fields(stage.constantshadervalues ?? {},
      valueFields[index], label + ' constants');
    const textures = stage.textures === undefined ? [] : stage.textures;
    check(Array.isArray(textures) && textures.length <= (index === 3 ? 3 : 1), label + ' has unsupported texture slots');
    for (const [slot, texture] of textures.entries()) {
      // The pinned combine pass binds slot 2 to "previous". The editor can
      // serialize that binding with the owning image layer's target name.
      if (index === 3 && slot === 2 && Number.isSafeInteger(objectID) && objectID >= 0 &&
          texture === '_rt_imageLayerComposite_' + objectID + '_a') continue;
      check(texture == null || (index === 3 && slot === 1), label + ' cannot replace a graph-bound texture');
    }
    return { options, values, textures };
  });
  const [, horizontal, vertical, combine] = stages;
  combo(horizontal.options.VERTICAL, 0, 0, 'horizontal VERTICAL');
  check(combo(vertical.options.VERTICAL, 1, 1, 'vertical VERTICAL') === 1, 'vertical VERTICAL must be 1');
  const kernels = [horizontal, vertical].map(({ options }) => [13, 7, 3][combo(options.KERNEL, 0, 2, 'KERNEL')]);
  const scale = [horizontal, vertical].map(({ values }, index) => {
    if (values.scale === undefined) return 1;
    const linked = typeof values.scale?.user === 'string';
    const value = initial(values.scale, 'scale');
    return linked && typeof value === 'number' ? number(value, .01, 2, 'scale') : vector(value, 2, .01, 2, 'scale')[index];
  });
  const { options, values, textures } = combine;
  combo(options.BLENDMODE, 0, 0, 'BLENDMODE');
  combo(options.COMPOSITEMONO, 0, 0, 'COMPOSITEMONO');
  const maskTexture = textures[1] == null ? null : maskName(textures[1]);
  check(Boolean(combo(options.MASK, maskTexture ? 1 : 0, 1, 'MASK')) === Boolean(maskTexture), 'MASK and texture disagree');
  return {
    type: 'blur', kernels, scale, maskTexture,
    composite: combo(options.COMPOSITE, 0, 3, 'COMPOSITE'),
    compositeColor: values.compositecolor === undefined ? [1, 1, 1] :
      vector(initial(values.compositecolor, 'compositecolor'), 3, 0, 1, 'compositecolor'),
    compositeAlpha: values.compositealpha === undefined ? 1 :
      number(initial(values.compositealpha, 'compositealpha'), 0, 2, 'compositealpha'),
    compositeOffset: values.compositeoffset === undefined ? [0, 0] :
      vector(initial(values.compositeoffset, 'compositeoffset'), 2, -10, 10, 'compositeoffset'),
    blurAlpha: Boolean(combo(options.BLURALPHA, 1, 1, 'BLURALPHA')),
  };
}

module.exports = { file, verifyGraph, usesLegacyDefinition, verifyLegacyGraph, normalize };
