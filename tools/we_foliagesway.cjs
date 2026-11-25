'use strict';

const { createHash } = require('node:crypto');

const directory = 'effects/foliagesway/';
const file = directory + 'effect.json';
const noiseTexture = 'util/noise';
const noiseSourceLimit = 512 * 1024;
const noiseSize = 256;
const noiseBytes = noiseSize * noiseSize * 4;
const sources = [
  [file, 'e0d86915eee528779af9d751330e6dd883c5f20cbe058bd6fde646be02ac5be8'],
  ['materials/effects/foliagesway.json', '95896dcaa058cf8d80b6e0bc1f531a2e533c2da886023a5c22d336224e16e51d', true],
  ['shaders/effects/foliagesway.vert', '4ee7daa1e00a02feed697b59950218444c82f9b82cc7418f72fcdee6f4545c49', true],
  ['shaders/effects/foliagesway.frag', '02954542ab458f828eeb0d9da8201f02bf9c180effecacb81e86402704040f4c', true],
  ['shaders/common.h', 'acf56edaeca256e6d40b4fc29ababe1f9742197300c418589137911bc8f82ed1'],
];

// Use the defaults declared by the stages that consume each UV control.
const controls = [
  ['strength', 'strength', .4, 0, 4],
  ['speeduv', 'speed', 5, -64, 64],
  ['phase', 'phase', .5, -16, 16],
  ['power', 'power', 1, 0, 16],
  ['ratio', 'ratio', .3, .01, 64],
  ['scrolldirection', 'direction', 0, -64, 64],
  ['scale', 'noiseScale', .05, 0, 16],
];

function requireValue(ok, message) {
  if (!ok) throw new Error(message);
}

function matches(bytes, digest, max) {
  return bytes instanceof Uint8Array && bytes.length <= max &&
    createHash('sha256').update(bytes).digest('hex') === digest;
}

function verifyGraph(read) {
  const max = 64 * 1024;
  for (const [name, digest, installedLayout] of sources) {
    let bytes;
    try {
      bytes = read(name, max);
    } catch (error) {
      if (!installedLayout || error.code !== 'ENOENT') throw error;
      bytes = read(directory + name, max);
    }
    requireValue(matches(bytes, digest, max), 'Unrecognized foliage sway graph member ' + name);
  }
}

function decodeNoise(raw, parseTexture) {
  requireValue(matches(raw, 'a17c997fb2bcbd84671cab6008a39ebeff06fdf69b481e4494e4bbb9b399fd98', noiseSourceLimit),
    'Unrecognized foliage sway noise texture materials/util/noise.tex');
  const texture = parseTexture(raw);
  const [surface] = texture.surfaces;
  requireValue(texture.format === 0 && texture.flags === 0 && texture.fif === 0xffffffff &&
    texture.width === noiseSize && texture.height === noiseSize && !texture.frames.length &&
    texture.surfaces.length === 1 && surface.width === noiseSize && surface.height === noiseSize &&
    Buffer.isBuffer(surface.data) && surface.data.length === noiseBytes,
  'Foliage sway noise requires a single 256x256 RGBA8 surface');
  // Preserve the original rows and all four straight RGBA channels, including green.
  const image = { width: noiseSize, height: noiseSize, data: surface.data };
  return { width: noiseSize, height: noiseSize, images: [image] };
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
  requireValue(!Object.hasOwn(value, 'name') || typeof value.name === 'string', label + ' has invalid name');
}

function staticNumber(value, lo, hi, label) {
  if (value && typeof value === 'object') {
    record(value, ['value'], label + ' static value');
    value = value.value;
  }
  if (typeof value === 'string' && value.length <= 64 &&
    /^[+-]?(?:\d+(?:\.\d*)?|\.\d+)(?:e[+-]?\d+)?$/i.test(value.trim())) value = Number(value);
  requireValue(typeof value === 'number' && Number.isFinite(value) && value >= lo && value <= hi,
    label + ' requires a finite static number in [' + lo + ',' + hi + ']');
  return value;
}

function validateTextures(textures) {
  if (textures === null) return;
  let maskTexture;
  requireValue(Array.isArray(textures) && textures.length <= 3, 'Foliage sway requires up to three texture slots');
  for (let slot = 0; slot < textures.length; ++slot) {
    let entry = textures[slot];
    if (entry === null || entry === '') continue;
    if (entry && typeof entry === 'object') {
      record(entry, ['name'], 'Foliage sway texture slot ' + slot);
      entry = entry.name;
    }
    if (entry === '') continue;
    if (slot === 0) throw new Error('Foliage sway source texture override is unsupported');
    if (slot === 1) {
      requireValue(typeof entry === 'string' && entry.length <= 512 && entry.isWellFormed() &&
        !/^_rt_|^\$|^render(?:target)?[:/]/i.test(entry) &&
        !/[\x00-\x1f\\:*?"<>|]/.test(entry) &&
        !entry.split('/').some(part => !part || /[. ]$/.test(part) ||
          /^(?:con|prn|aux|nul|com[1-9]|lpt[1-9])(?:\.|$)/i.test(part)),
      'Foliage sway mask texture must be a canonical local texture name');
      maskTexture = entry;
    } else requireValue(entry === noiseTexture || entry === noiseTexture + '.tex',
      'Foliage sway requires the built-in noise texture');
  }
  return maskTexture;
}

function normalize(effect) {
  record(effect, ['file', 'id', 'name', 'visible', 'passes'], 'Foliage sway effect');
  metadata(effect, 'Foliage sway effect');
  requireValue(effect.file === file, 'Foliage sway requires the built-in graph');
  requireValue(!Object.hasOwn(effect, 'visible') || typeof effect.visible === 'boolean',
    'Foliage sway requires static boolean visibility');
  const passes = Object.hasOwn(effect, 'passes') ? effect.passes : [];
  requireValue(Array.isArray(passes) && passes.length <= 1, 'Foliage sway requires one built-in pass');
  const pass = passes.length ? passes[0] : {};
  record(pass, ['id', 'name', 'combos', 'constantshadervalues', 'textures'], 'Foliage sway pass');
  metadata(pass, 'Foliage sway pass');
  let mask;
  if (Object.hasOwn(pass, 'combos')) {
    record(pass.combos, ['MODE', 'MASK'], 'Foliage sway options');
    if (Object.hasOwn(pass.combos, 'MODE'))
      requireValue([0, '0'].includes(pass.combos.MODE), 'Foliage sway supports only static MODE=0 (UV)');
    if (Object.hasOwn(pass.combos, 'MASK')) {
      requireValue([0, '0', 1, '1'].includes(pass.combos.MASK), 'Foliage sway requires static MASK=0 or MASK=1');
      mask = [1, '1'].includes(pass.combos.MASK);
    }
  }
  const maskTexture = Object.hasOwn(pass, 'textures') ? validateTextures(pass.textures) : undefined;
  requireValue(mask !== true || maskTexture, 'Foliage sway MASK=1 requires a mask texture');
  const constants = Object.hasOwn(pass, 'constantshadervalues') ? pass.constantshadervalues : {};
  record(constants, controls.map(([source]) => source), 'Foliage sway controls');
  const normalized = { type: 'foliagesway' };
  for (const [source, target, fallback, lo, hi] of controls) {
    normalized[target] = Object.hasOwn(constants, source) ?
      staticNumber(constants[source], lo, hi, 'Foliage sway ' + source) : fallback;
  }
  if (mask !== false && maskTexture) normalized.maskTexture = maskTexture;
  return effect.visible === false ? null : normalized;
}

module.exports = { file, noiseTexture, noiseSourceLimit, verifyGraph, decodeNoise, normalize };
