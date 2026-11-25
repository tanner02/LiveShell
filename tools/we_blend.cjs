'use strict';
const { effectVisibilityScript } = require('./we_effect_bindings.cjs');

const { createHash } = require('node:crypto');

const directory = 'effects/blend/';
const file = directory + 'effect.json';
const vertex = 'shaders/effects/blend.vert';
const fragment = 'shaders/effects/blend.frag';
const white = 'util/white';
const legacyMaskedDefinition = '95fddcd67a15ca4418bc932e9d2c78381899dc323bafdf2081df2196deb36367';
const mediaTextureNames = new Map([['$mediaThumbnail', 'current'], ['$mediaPreviousThumbnail', 'previous']]);
const graphMembers = [
  [file, '9bfd3ceb343c11998696c1dcc0ae5fc9f3c68f4131876c417fe7bf1791d77c98'],
  ['materials/effects/blend.json', 'c2478eb0d0692751dcb504995efb02a684d21ced44de1ea04212eb221e824fa7', true],
  ['shaders/common.h', 'acf56edaeca256e6d40b4fc29ababe1f9742197300c418589137911bc8f82ed1'],
  ['shaders/common_blending.h', 'f1cf5473991614784a7feafbd34c65b83a27851bfe9d763ca9c8c3fcbb2dcc6b'],
];
// The reviewed branch in both variants keeps base alpha and weights the sampled
// RGB blend with multiply times the sampled alpha. Their exposed ranges differ.
const variants = {
  packed: {
    vertex: '1f62202885dbbd8e010aea73c050c965a0780da56604cd74d1e42720ebed937b',
    fragment: '0f23200fca3cdb1170b5b16e9d0581003bbf4e8edb34f193df4f083e6ca5fe1b',
    maxMultiply: 2,
  },
  installed: {
    vertex: '3ca25845f8f30cfcc3bff5bbe215185fbce79076d4185a065ee30b35791a6540',
    fragment: 'f7692b475727645060fba653173aba1ba13a0be5068d163889657102579e86b0',
    maxMultiply: 1,
  },
};
const decimal = /^[+-]?(?:\d+(?:\.\d*)?|\.\d+)(?:e[+-]?\d+)?$/i;
const comboToken = /^(0|[1-9]\d{0,9})$/;
const isKnown = name => name === file;

function check(ok, message) {
  if (!ok) throw Error('Unsupported Blend: ' + message);
}

function digest(read, name, nested = false) {
  const limit = 64 * 1024;
  let bytes;
  try {
    bytes = read(name, limit);
  } catch (error) {
    if (!nested || error.code !== 'ENOENT') throw error;
  }
  if (bytes === undefined && nested) bytes = read(directory + name, limit);
  check(bytes instanceof Uint8Array && bytes.length <= limit, 'missing or invalid graph member ' + name);
  return createHash('sha256').update(bytes).digest('hex');
}

function verifyGraph(read, effectFile = file) {
  check(typeof read === 'function' && isKnown(effectFile), 'stock graph and reader required');
  for (const [name, expected, nested] of graphMembers)
    check(digest(read, name, nested) === expected, 'unrecognized graph member ' + name);
  const fragmentDigest = digest(read, fragment, true);
  const dialect = Object.keys(variants).find(key => variants[key].fragment === fragmentDigest);
  check(dialect, 'unrecognized graph member ' + fragment);
  check(digest(read, vertex, true) === variants[dialect].vertex, 'unrecognized graph member ' + vertex + ' for ' + dialect);
  return { dialect };
}

function matchesLegacyMaskedGraph(read) {
  try { return digest(read, file) === legacyMaskedDefinition; }
  catch { return false; }
}

function verifyWhite(read) {
  const name = 'materials/' + white + '.tex';
  check(digest(read, name) === 'ac8a6c0726bf5744e816300278cf42bbe660ea885088e77bbbfb136725a26bdd',
    'unrecognized default white texture ' + name);
}

function record(value, allowed, label) {
  check(value && (Object.getPrototypeOf(value) === Object.prototype || Object.getPrototypeOf(value) === null),
    label + ' must be an object');
  if (!allowed) return;
  for (const key of Reflect.ownKeys(value)) {
    check(allowed.includes(key) && Object.hasOwn(Object.getOwnPropertyDescriptor(value, key), 'value'),
      label + ' contains unsupported field ' + String(key));
  }
}

function propertyName(value) {
  return typeof value === 'string' && value.length <= 128 && value.trim().length > 0;
}

function initialVisibility(raw, properties, warn, reportVisibility) {
  if (raw === null || typeof raw !== 'object' || Array.isArray(raw)) return raw;
  const label = 'visibility';
  record(raw, ['value', 'user', 'script', 'scriptproperties', 'animation'], label);
  check(Object.hasOwn(raw, 'value') && raw.value !== undefined, label + ' wrapper must supply a saved value');
  const { value, user, script, scriptproperties, animation } = raw;
  check(script == null || typeof script === 'string', label + ' script must be text');
  if (scriptproperties != null) record(scriptproperties, null, label + ' script properties');
  if (animation != null) record(animation, null, label + ' animation');

  const definitionFor = key => properties && Object.hasOwn(properties, key) ? properties[key] : undefined;
  let definition;
  if (user != null) {
    if (propertyName(user)) {
      definition = definitionFor(user);
    } else {
      record(user, ['name', 'condition'], 'visibility user');
      check(propertyName(user.name) && typeof user.condition === 'string' && comboToken.test(user.condition),
        'visibility user must specify a property and a canonical numeric combo token');
      definition = definitionFor(user.name);
    }
  }
  if (script?.trim() || animation != null) {
    const scriptOnly = effectVisibilityScript(raw);
    if (reportVisibility && scriptOnly) {
      const setting = { value, script };
      if (scriptproperties != null) setting.scriptproperties = scriptproperties;
      reportVisibility({ key: 'visible', property: 'effectVisible', setting });
      return value;
    }
    warn(label + ' uses its saved value. ' + (scriptOnly ? 'Blend visibility scripts require a native effect slot.'
      : 'Runtime Blend visibility requires a boolean script binding without a user setting or timeline.'));
    return value;
  }
  if (user == null) return value;
  if (typeof user !== 'string') {
    const declared = definition?.type === 'combo' && Array.isArray(definition.options) &&
      definition.options.some(option => option?.value === user.condition) &&
      definition.options.some(option => option?.value === definition.value);
    warn(declared ? 'visibility uses its initial combo selection. Runtime Blend property changes are unsupported.'
      : 'visibility uses its saved value. Blend combo selection could not be resolved.');
    return declared ? definition.value === user.condition : value;
  }
  if (definition?.value === undefined) {
    warn(label + ' uses its saved value. Blend user property ' + user + ' could not be resolved.');
    return value;
  }
  warn(label + ' uses its initial user value. Runtime Blend property changes are unsupported.');
  return definition.value;
}

function multiplyValue(raw, maximum, properties, warn, reportBinding) {
  const normalizedNumber = value => {
    if (typeof value === 'string' && value.length <= 64 && decimal.test(value.trim())) value = Number(value);
    check(Number.isFinite(value) && value >= 0 && value <= maximum,
      'multiply must be a finite number in [0, ' + maximum + ']');
    return value;
  };
  if (raw === undefined) return 1;
  if (!raw || typeof raw !== 'object' || Array.isArray(raw)) return normalizedNumber(raw);
  record(raw, ['value', 'user', 'script', 'scriptproperties', 'animation'], 'multiply');
  check(Object.hasOwn(raw, 'value') && raw.value !== undefined, 'multiply wrapper must supply a saved value');
  const { user, script, scriptproperties, animation } = raw;
  check(user == null || propertyName(user), 'multiply user must name a property');
  check(script == null || typeof script === 'string', 'multiply script must be text');
  if (scriptproperties != null) record(scriptproperties, null, 'multiply script properties');
  const saved = normalizedNumber(raw.value);
  if (animation != null) {
    record(animation, null, 'multiply animation');
    warn('multiply uses its saved value. Runtime Blend timelines are unsupported.');
    return saved;
  }
  const setting = { value: saved };
  let initialValue = saved;
  if (user != null) {
    const definition = properties && Object.hasOwn(properties, user) ? properties[user] : undefined;
    if (definition?.type === 'slider' && typeof definition.value === 'number') {
      initialValue = normalizedNumber(definition.value);
      setting.user = user;
    } else {
      warn('multiply uses its saved value. Blend user property ' + user + ' could not be resolved as a numeric slider.');
    }
  }
  if (script?.trim()) {
    setting.script = script;
    if (scriptproperties != null) setting.scriptproperties = scriptproperties;
  }
  if (setting.user !== undefined || setting.script !== undefined)
    reportBinding?.({ key: 'multiply', property: 'multiply', setting });
  return initialValue;
}

function combo(raw, fallback, low, high, label) {
  if (raw === undefined) return fallback;
  const value = typeof raw === 'string' && comboToken.test(raw) ? Number(raw) : raw;
  check(Number.isInteger(value) && value >= low && value <= high, low === high ? label + ' must be ' + low
    : label + ' must be an integer in [' + low + ', ' + high + ']');
  return value;
}

const emptySlot = value => value == null || value === '';

function textureName(raw) {
  if (emptySlot(raw)) return undefined;
  if (typeof raw === 'object') {
    record(raw, ['name'], 'source texture');
    raw = raw.name;
    if (raw === '') return undefined;
  }
  check(typeof raw === 'string', 'source texture must have a name');
  check(!/^_rt_|^render(?:target)?[:/]/i.test(raw), 'render-target Blend source is unsupported');
  check(!raw.startsWith('$'), 'dynamic Blend texture provider is unsupported');
  check(raw.length <= 512 && !/[\x00-\x1f\\:*?"<>|]/.test(raw) &&
    !raw.split('/').some(part => !part || /[. ]$/.test(part) || /^(con|prn|aux|nul|com[1-9]|lpt[1-9])(?:\.|$)/i.test(part)) &&
    !/\.(tex|json)$/i.test(raw), 'source must be a canonical logical texture name');
  return raw;
}

function normalize(effect, graph, { properties, warn = () => {}, reportBinding, nativeSlot = false } = {}) {
  record(effect, ['file', 'id', 'name', 'visible', 'passes'], 'effect');
  check(isKnown(effect.file), 'effect file');
  let visibilityBinding;
  const visible = initialVisibility(effect.visible, properties, warn,
    nativeSlot && reportBinding ? binding => { visibilityBinding = binding; } : undefined);
  check(visible === undefined || typeof visible === 'boolean', 'visibility must be boolean');
  if (visible === false && !visibilityBinding) return null;

  const dialect = graph?.dialect;
  check(Object.hasOwn(variants, dialect), 'verified stock graph variant required');
  const passes = effect.passes === undefined ? [] : effect.passes;
  check(Array.isArray(passes) && passes.length <= 1, 'expected at most one pass override');
  const pass = passes.length ? passes[0] : {};
  record(pass, ['id', 'name', 'constantshadervalues', 'combos', 'textures', 'usertextures'], 'pass');
  const combos = pass.combos === undefined ? {} : pass.combos;
  record(combos, ['BLENDMODE', 'NUMBLENDTEXTURES', 'TRANSFORMUV', 'TRANSFORMREPEAT', 'WRITEALPHA', 'OPACITYMASK'], 'combos');
  const blendMode = combo(combos.BLENDMODE, 2, 0, 32, 'BLENDMODE');
  combo(combos.NUMBLENDTEXTURES, 1, 1, 1, 'NUMBLENDTEXTURES');
  combo(combos.TRANSFORMUV, 0, 0, 0, 'TRANSFORMUV');
  combo(combos.TRANSFORMREPEAT, 0, 0, 2, 'TRANSFORMREPEAT'); // Inactive without TRANSFORMUV.
  combo(combos.WRITEALPHA, 0, 0, 0, 'WRITEALPHA');
  combo(combos.OPACITYMASK, 0, 0, 0, 'OPACITYMASK');

  let mediaProvider;
  if (pass.usertextures !== undefined) {
    check(Array.isArray(pass.usertextures) && pass.usertextures.length <= 8 &&
      pass.usertextures.every((entry, slot) => slot === 1 || emptySlot(entry)),
      'usertextures supplies an unsupported dynamic texture provider');
    const provider = pass.usertextures[1];
    if (!emptySlot(provider)) {
      record(provider, ['name', 'type'], 'usertextures slot 1 provider');
      check(provider.type === 'system' && mediaTextureNames.has(provider.name),
        'usertextures supplies an unsupported dynamic texture provider');
      mediaProvider = provider.name;
    }
  }
  const textures = pass.textures === undefined ? [] : pass.textures;
  check(Array.isArray(textures) && textures.length <= 8, 'invalid texture slots');
  check(emptySlot(textures[0]), 'cannot replace the layer framebuffer');
  check(textures.slice(2, 7).every(emptySlot), 'expected a single Blend source texture');
  check(emptySlot(textures[7]), 'Blend opacity mask texture is unsupported');
  const texture = textureName(textures[1]);
  if (mediaProvider) check(texture !== undefined, 'media thumbnail requires an explicit static Blend fallback in slot 1');

  const constants = pass.constantshadervalues === undefined ? {} : pass.constantshadervalues;
  // The transform controls, alpha, and amounts for textures 2–6 are inactive in this branch.
  record(constants, ['multiply', 'multiply2', 'multiply3', 'multiply4', 'multiply5', 'multiply6', 'alpha',
    'blendoffset', 'blendangle', 'blendscale'], 'constants');
  const multiply = multiplyValue(constants.multiply, variants[dialect].maxMultiply, properties, warn, reportBinding);
  if (visibilityBinding) reportBinding(visibilityBinding);
  if (mediaProvider) warn('Texture slot 1 uses its saved static fallback when ' + mediaProvider + ' artwork is unavailable.');

  return { type: 'textureblend', texture: texture ?? white, blendMode, multiply,
    ...(mediaProvider && { mediaArtwork: mediaTextureNames.get(mediaProvider) }) };
}

module.exports = { file, white, isKnown, normalize, verifyGraph, verifyWhite, matchesLegacyMaskedGraph };
