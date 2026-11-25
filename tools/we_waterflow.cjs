'use strict';

const { createHash } = require('node:crypto');
const { savedEffectUser } = require('./we_effect_bindings.cjs');

const directory = 'effects/waterflow/';
const file = directory + 'effect.json';
const graphMembers = [
  [file, '4d0495f39ff840b09a76840fc0f181e94b91cb25af3791f3a03cb26910b4fe5d'],
  ['materials/effects/waterflow.json', '984bbaf1fdab98cb1b4169ff239a3ddbdeef83cfa0d71c286e8ea6435292066f', true],
  ['shaders/common.h', 'acf56edaeca256e6d40b4fc29ababe1f9742197300c418589137911bc8f82ed1'],
];
const vertex = 'shaders/effects/waterflow.vert';
const fragment = 'shaders/effects/waterflow.frag';
const shaders = [
  {
    vertex: 'b89a287994b2553b0bcb8456f8ff8d6cbc7fe37a795f424c45ed57b0a6014f8f',
    fragments: ['702c8d882360827b856a5ea82d427faad9857e45cad8fc2b5ddb3fdc7eee92db'],
    linearBlend: false,
  },
  {
    vertex: '45803f340c80659ca4726cdea107eb017e7638a64a1b9ff7d30093d1938a738e',
    fragments: [
      '07f879dfe004aab6332dccc3e047ed9dc51251f0c3a50e9ebb5af25ccc3da67b',
      '20928cfc8b69497820cd70dc98d18f32398ba473707e1c72363670707af6dc7f',
    ],
    linearBlend: true,
  },
];

const controls = {
  speed: ['speed', 1, -64, 64],
  strength: ['strength', 1, -16, 16],
  phasescale: ['phaseScale', 2, 0, 64],
  feather: ['feather', .4, .1, .5],
};

function requireValue(ok, message) {
  if (!ok) throw new Error(message);
}

function graphDigest(read, name, installedLayout) {
  const max = 64 * 1024;
  let bytes;
  try {
    bytes = read(name, max);
  } catch (error) {
    if (!installedLayout || error.code !== 'ENOENT') throw error;
    bytes = read(directory + name, max);
  }
  requireValue(bytes instanceof Uint8Array && bytes.length <= max, 'Unrecognized Water Flow graph member ' + name);
  return createHash('sha256').update(bytes).digest('hex');
}

function verifyGraph(read) {
  for (const [name, digest, installedLayout] of graphMembers) {
    requireValue(graphDigest(read, name, installedLayout) === digest, 'Unrecognized Water Flow graph member ' + name);
  }
  // The packaged stages use triangular blends and the installed pair adds a feathered blend.
  const vertexDigest = graphDigest(read, vertex, true);
  const variant = shaders.find(shader => shader.vertex === vertexDigest);
  requireValue(variant, 'Unrecognized Water Flow graph member ' + vertex);
  requireValue(variant.fragments.includes(graphDigest(read, fragment, true)),
    'Unrecognized Water Flow graph member ' + fragment + ' for the verified vertex');
  return { linearBlend: variant.linearBlend };
}

function record(value, label) {
  requireValue(value && (Object.getPrototypeOf(value) === Object.prototype ||
    Object.getPrototypeOf(value) === null), label + ' requires a record');
  for (const key of Reflect.ownKeys(value)) {
    requireValue(typeof key === 'string' && Object.hasOwn(Object.getOwnPropertyDescriptor(value, key), 'value'),
      label + ' has unsupported field ' + String(key));
  }
}

function fields(value, allowed, label) {
  record(value, label);
  for (const key of Reflect.ownKeys(value)) {
    requireValue(allowed.includes(key), label + ' has unsupported field ' + key);
  }
}

function metadata(value, label) {
  requireValue(!Object.hasOwn(value, 'id') || (Number.isSafeInteger(value.id) && value.id >= 0),
    label + ' has invalid id');
  requireValue(!Object.hasOwn(value, 'name') || typeof value.name === 'string', label + ' has invalid name');
}

function scalarNumber(value, minimum, maximum, label) {
  if (typeof value === 'string' && value.length <= 64 &&
    /^[+-]?(?:\d+(?:\.\d*)?|\.\d+)(?:e[+-]?\d+)?$/i.test(value.trim())) value = Number(value);
  requireValue(typeof value === 'number' && Number.isFinite(value) && value >= minimum && value <= maximum,
    label + ' requires a finite static number in [' + minimum + ',' + maximum + ']');
  return value;
}

function staticNumber(value, minimum, maximum, label) {
  if (value && typeof value === 'object') {
    fields(value, ['value', 'user', 'script'], label + ' static value');
    requireValue((value.user === undefined || value.user === null) &&
      (value.script === undefined || value.script === null), label + ' requires a static value');
    value = value.value;
  }
  return scalarNumber(value, minimum, maximum, label);
}

function texture(entry, slot) {
  if (entry === null || entry === '') return undefined;
  const label = 'Water Flow texture slot ' + slot;
  if (entry && typeof entry === 'object') {
    fields(entry, ['name'], label);
    entry = entry.name;
  }
  if (entry === '') return undefined;
  requireValue(slot !== 0, 'Water Flow source texture override is unsupported');
  requireValue(typeof entry === 'string' && entry.length > 0 && !/^_rt_|^render(?:target)?[:/]/i.test(entry),
    label + ' requires an asset texture name');
  return entry;
}

function normalize(effect, { linearBlend = false, properties, warn = () => {} } = {}) {
  fields(effect, ['file', 'id', 'name', 'visible', 'passes'], 'Water Flow effect');
  metadata(effect, 'Water Flow effect');
  requireValue(effect.file === file, 'Water Flow requires the built-in graph');
  requireValue(!Object.hasOwn(effect, 'visible') || typeof effect.visible === 'boolean',
    'Water Flow requires static boolean visibility');
  const passes = Object.hasOwn(effect, 'passes') ? effect.passes : [];
  requireValue(Array.isArray(passes) && passes.length <= 1, 'Water Flow requires one built-in pass');
  const pass = passes.length ? passes[0] : {};
  fields(pass, ['id', 'name', 'combos', 'constantshadervalues', 'textures'], 'Water Flow pass');
  metadata(pass, 'Water Flow pass');
  if (Object.hasOwn(pass, 'combos')) {
    fields(pass.combos, ['POSITION'], 'Water Flow options');
    requireValue(!Object.hasOwn(pass.combos, 'POSITION') || pass.combos.POSITION === 0 || pass.combos.POSITION === '0',
      'Water Flow supports only static POSITION=0 (Center)');
  }

  const textures = Object.hasOwn(pass, 'textures') && pass.textures !== null ? pass.textures : [];
  requireValue(Array.isArray(textures) && textures.length <= 3, 'Water Flow requires up to three texture slots');
  const names = [];
  for (let slot = 0; slot < textures.length; ++slot) names[slot] = texture(textures[slot], slot);

  const options = { type: 'waterflow', linearBlend };
  const constants = Object.hasOwn(pass, 'constantshadervalues') ? pass.constantshadervalues : {};
  record(constants, 'Water Flow controls');
  const authored = new Map();
  const boundControls = [];
  for (const key of Reflect.ownKeys(constants)) {
    const source = key.toLowerCase();
    requireValue(Object.hasOwn(controls, source), 'Water Flow has unsupported control ' + key);
    requireValue(!authored.has(source), 'Water Flow has duplicate control ' + source);
    authored.set(source, constants[key]);
  }
  for (const [source, [target, fallback, minimum, maximum]] of Object.entries(controls)) {
    const label = 'Water Flow ' + target;
    const value = authored.get(source);
    if ((source === 'speed' || source === 'strength') && value && typeof value === 'object' &&
        Object.hasOwn(value, 'user') && value.user !== null) {
      const initial = savedEffectUser(value, properties, 'slider', label);
      scalarNumber(value.value, minimum, maximum, label);
      options[target] = scalarNumber(initial, minimum, maximum, label);
      boundControls.push(target);
    } else {
      options[target] = authored.has(source) ? staticNumber(value, minimum, maximum, label) : fallback;
    }
  }
  requireValue(!linearBlend || !authored.has('feather'), 'Water Flow feather is unsupported by the packaged shader variant');
  for (const target of boundControls) {
    warn(target + ' uses its initial user value. Runtime property changes are unsupported.');
  }
  if (effect.visible === false) return null;
  return { options, flowTexture: names[1] ?? 'util/noflow', phaseTexture: names[2] ?? 'effects/waterflowphase' };
}

module.exports = { file, verifyGraph, normalize };
