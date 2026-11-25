'use strict';

const crypto = require('node:crypto');
const { savedValue } = require('./we_parallax.cjs');

const file = 'effects/godrays/effect.json';
const PINS = Object.freeze({
  [file]: '25d14e595a072500a9085e70e9d65f37e75410cff39a9b178889a620fd43851d',
  'materials/effects/godrays_cast.json': '7798b0b9ea211c24e312aa3b969b073b6acd234549c1026bf4f4214e9c3002b1',
  'materials/effects/godrays_combine.json': '51b876a896562947422f1faa5bfbd7e5af6d542b8e470ba03886ae03829c394b',
  'materials/effects/godrays_downsample2.json': '97d312d2102dc2dafd262651f4bc1465943ea9b95916a9b3c5f9edfe00124678',
  'materials/effects/godrays_gaussian_x.json': 'a69a3f586ce2e7859e5edf5d1aacb7eed9f2bed0dcf8b1e3923e2f69038cebab',
  'materials/effects/godrays_gaussian_y.json': 'a6a97c28188b6e0a5e961937e1d3f5c8cfc54cf6c5253c7540c21eb5b9b921c0',
  'shaders/effects/godrays_cast.frag': 'ca22b4a78b2536a77007fd6e4e27ee40b091b1be94e0fbaa367a1098d064d915',
  'shaders/effects/godrays_cast.vert': '47a9753f646d150399faf48b3334d9a2b52c0da3ed38634a2a57914ccd83dd0f',
  'shaders/effects/godrays_combine.frag': 'c4bf993a2176152b0482b04818b2f6d02f2f52018e1c160463b540ede9c0cd1b',
  'shaders/effects/godrays_combine.vert': 'cd0636f15ff19225b5cbf10af006f9fe43d99c9b782baeb1dbfe62c507816fad',
  'shaders/effects/godrays_downsample2.frag': 'f4cf3742456be482a345e17a1a9bd514d9df5d07e46b2be7d93e30f1e5dd3ab6',
  'shaders/effects/godrays_downsample2.vert': 'da20834a9c4985ffb9035b6373d2d77279831d8340a125b6d1a50dffb735601b',
  'shaders/effects/godrays_gaussian.frag': 'be030fe8a6375b4d8856028d070ab692f6efb18cb4184cbd01a059d4de18a644',
  'shaders/effects/godrays_gaussian.vert': 'f584b60cf58ff02e768c543bc93743280c4d169802ce798b00e5acb99f3a24be',
  'shaders/common.h': 'acf56edaeca256e6d40b4fc29ababe1f9742197300c418589137911bc8f82ed1',
  'shaders/common_blending.h': 'f1cf5473991614784a7feafbd34c65b83a27851bfe9d763ca9c8c3fcbb2dcc6b',
  'shaders/common_blur.h': 'b594e72584c3f9d2dff8ecb74cf71ac8e5b3e0ab7e57f9fd0dd1d964269cbc2e'
});

const controls = [
  ['raythreshold', 'noiseamount', 'noisescale', 'noisespeed', 'noisesmoothness'],
  ['center', 'color', 'direction', 'rayintensity', 'raylength'],
  ['blurscale'], ['blurscale'], []
];
const combos = [['NOISE', 'MASK'], ['CASTER', 'SAMPLES'], ['KERNEL', 'VERTICAL'],
  ['KERNEL', 'VERTICAL'], ['BLENDMODE', 'COPYBG']];

function check(ok, message) {
  if (!ok) throw Error('Unsupported God Rays: ' + message);
}

function fields(value, allowed, label) {
  check(value && typeof value === 'object' && !Array.isArray(value), label + ' must be a static object');
  for (const key of Object.keys(value)) check(allowed.includes(key), label + ': unexpected ' + key);
  return value;
}

function number(value, fallback, low, high, label) {
  if (value === undefined) return fallback;
  check(Number.isFinite(value) && value >= low && value <= high, label + ' outside [' + low + ', ' + high + ']');
  return value;
}

function integer(value, fallback, low, high, label) {
  const result = number(value, fallback, low, high, label);
  check(Number.isInteger(result), label + ' must be an integer');
  return result;
}

function vector(value, fallback, low, high, label) {
  if (value === undefined) return fallback;
  const parts = typeof value === 'string' && value.trim() ? value.trim().split(/\s+/).map(Number) : value;
  check(Array.isArray(parts) && parts.length === fallback.length, label + ' must have ' + fallback.length + ' components');
  return Array.from(parts, part => {
    check(Number.isFinite(part), label + ' components must be finite');
    return number(part, undefined, low, high, label);
  });
}

function texture(value, label) {
  check(typeof value === 'string' && value.length > 0 && value.length <= 512 &&
    !/[\x00-\x1f\\:*?"<>|]/.test(value) && !value.split('/').some(part => !part || part === '.' || part === '..') &&
    !/\.(tex|json)$/i.test(value), label + ' must be a canonical logical texture name');
}

function verifyGraph(read) {
  for (const [name, expected] of Object.entries(PINS)) {
    let raw;
    try {
      raw = read(name, 64 * 1024);
    } catch (error) {
      if (error.code !== 'ENOENT' || !/^(materials|shaders)\/effects\//.test(name)) throw error;
      raw = read('effects/godrays/' + name, 64 * 1024);
    }
    check(Buffer.isBuffer(raw) || typeof raw === 'string', 'missing graph source ' + name);
    const digest = crypto.createHash('sha256').update(raw).digest('hex');
    check(digest === expected, 'graph source digest mismatch ' + name);
  }
}

function visibility(raw, properties, warn) {
  if (raw === undefined) return true;
  if (typeof raw === 'boolean') return raw;
  fields(raw, ['user', 'value'], 'visibility');
  check(Object.hasOwn(raw, 'user') && typeof raw.user === 'string' && raw.user.trim() &&
    Object.hasOwn(raw, 'value') && typeof raw.value === 'boolean', 'visibility must be a boolean or a saved boolean user setting');
  const effective = savedValue(raw, properties, warn, 'God Rays visibility');
  check(typeof effective === 'boolean', 'saved visibility must be a boolean');
  warn('uses initial user visibility. Runtime property changes are unsupported.');
  return effective;
}

function normalize(effect, layer = {}, { properties, warn = () => {} } = {}) {
  fields(effect, ['file', 'id', 'name', 'passes', 'visible'], 'effect');
  check(effect.file === file, 'effect file');
  if (!visibility(effect.visible, properties, warn)) return null;

  const passes = effect.passes === undefined ? [] : effect.passes;
  check(Array.isArray(passes) && passes.length <= 5, 'expected at most five authored pass overrides');
  const boundControls = new Set();
  const stages = controls.map((allowed, index) => {
    const label = 'pass ' + index;
    const pass = fields(passes[index] === undefined ? {} : passes[index],
      ['id', 'constantshadervalues', 'combos', 'textures'], label);
    const constants = fields(pass.constantshadervalues === undefined ? {} : pass.constantshadervalues, allowed, label + ' values');
    const values = Object.create(null);
    for (const [key, raw] of Object.entries(constants)) {
      if (raw === null || typeof raw !== 'object' || Array.isArray(raw)) {
        values[key] = raw;
        continue;
      }
      fields(raw, ['user', 'value'], key + ' binding');
      check(typeof raw.user === 'string' && raw.user.trim() && Object.hasOwn(raw, 'value'),
        key + ' binding requires a user key and saved value');
      const value = savedValue(raw, properties, warn, key);
      check(value !== undefined, key + ' binding has no initial value');
      values[key] = value;
      boundControls.add(key);
    }
    const c = fields(pass.combos === undefined ? {} : pass.combos, combos[index], label + ' combos');
    const textures = pass.textures === undefined ? [] : pass.textures;
    check(Array.isArray(textures) && textures.length <= (index === 0 || index === 4 ? 3 : 1), label + ' texture layout');
    for (const [slot, logical] of textures.entries()) {
      if (logical == null) continue;
      // The pinned combine pass reads the effect input from its "previous"
      // binding. Some authors explicitly name the same layer input there.
      if (index === 4 && slot === 1 && Number.isSafeInteger(layer.id) && layer.id >= 0 &&
          logical === '_rt_imageLayerComposite_' + layer.id + '_a') {
        warn('Uses its own layer capture as the previous God Rays input.');
        continue;
      }
      check(index === 0 && (slot === 1 || slot === 2), label + ' cannot replace graph-bound sampler ' + slot);
      texture(logical, label + ' sampler ' + slot);
    }
    return { values, c, textures };
  });
  const [downsample, cast, horizontal, vertical, combine] = stages;
  const n = downsample.values, r = cast.values;
  const noise = integer(downsample.c.NOISE, 1, 0, 1, 'NOISE');
  const maskTexture = downsample.textures[1] ?? null;
  const mask = integer(downsample.c.MASK, maskTexture ? 1 : 0, 0, 1, 'MASK');
  check(Boolean(mask) === Boolean(maskTexture), 'MASK and opacity mask texture disagree');
  check(noise || downsample.textures[2] == null, 'NOISE=0 cannot retain a noise texture');
  integer(horizontal.c.VERTICAL, 0, 0, 0, 'horizontal VERTICAL');
  integer(vertical.c.VERTICAL, 1, 1, 1, 'vertical VERTICAL');
  integer(combine.c.BLENDMODE, 9, 9, 9, 'BLENDMODE');
  const copy = combine.c.COPYBG === undefined ? undefined : Boolean(integer(combine.c.COPYBG, 0, 0, 1, 'COPYBG'));
  check(layer.copybackground === undefined || typeof layer.copybackground === 'boolean', 'copybackground must be static boolean');
  check(copy === undefined || layer.copybackground === undefined || copy === layer.copybackground, 'COPYBG conflicts with layer.copybackground');
  const x = vector(horizontal.values.blurscale, [1, 1], .01, 2, 'horizontal blurscale');
  const y = vector(vertical.values.blurscale, [1, 1], .01, 2, 'vertical blurscale');

  const filter = {
    type: 'godrays',
    threshold: number(n.raythreshold, .5, 0, 1, 'raythreshold'),
    noiseAmount: number(n.noiseamount, .4, 0, 1, 'noiseamount'),
    noiseScale: number(n.noisescale, 3, 0, 10, 'noisescale'),
    noiseSpeed: number(n.noisespeed, .15, -1, 1, 'noisespeed'),
    noiseSmoothness: number(n.noisesmoothness, .2, .01, .5, 'noisesmoothness'),
    length: number(r.raylength, .5, 0, 1, 'raylength'),
    intensity: number(r.rayintensity, 1, 0, 2, 'rayintensity'),
    center: vector(r.center, [.5, .5], 0, 1, 'center'),
    directional: Boolean(integer(cast.c.CASTER, 0, 0, 1, 'CASTER')),
    direction: number(r.direction, 3.14159265358, -64, 64, 'direction'),
    speed: 0,
    color: vector(r.color, [1, 1, 1], 0, 1, 'color'),
    blurScale: [x[0], y[1]],
    kernels: [integer(horizontal.c.KERNEL, 1, 0, 2, 'horizontal KERNEL'),
      integer(vertical.c.KERNEL, 1, 0, 2, 'vertical KERNEL')],
    edges: 2,
    samples: 3 + integer(cast.c.SAMPLES, 0, 0, 1, 'SAMPLES'),
    noiseTexture: noise ? (downsample.textures[2] ?? 'util/clouds_256') : null,
    maskTexture,
    copyBackground: layer.copybackground ?? (copy ?? false)
  };
  if (boundControls.size) {
    warn('Uses initial user values for ' + [...boundControls].join(', ') + '. Runtime property changes are unsupported.');
  }
  return filter;
}

module.exports = { file, PINS, verifyGraph, normalize };
