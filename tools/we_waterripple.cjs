'use strict';

const { createHash } = require('node:crypto');

const directory = 'effects/waterripple/';
const file = directory + 'effect.json';
const material = 'materials/effects/waterripple.json';
const vertex = 'shaders/effects/waterripple.vert';
const fragment = 'shaders/effects/waterripple.frag';
const common = 'shaders/common.h';
const perspective = 'shaders/common_perspective.h';
const white = 'util/white';
const normal = 'effects/waterripplenormal';
const graphMemberLimit = 64 * 1024;
const currentMaterial = '27b3a48c79990eaf1731b5d4871d0138ccc79a108b967b6e9a9e204d5d5e2360';
const variants = {
  legacy: {
    effect: '8e02b9803a9791356ae851dc4f0c6b7a66f5525fccc3016a0f0fc7b58634bae8',
    material: '8f2c7cc3de3f198b35ea6f269207dae7057404e35b1f5d23d944160c61a152e9',
    vertex: '6d241e2a7c998c8d674d7e9cfc3ddc7089e5080372f34fda233653679a7d85d7',
    fragment: '9e01bbfb9046ffeeee90755627e90c91d73f9dcca8b7eafa8d2e35e45ae5833d',
    normalSlot: 1, maskCoordinates: 'mask', reverseScroll: true,
  },
  transitional: {
    effect: 'e032ccc56b532f48c64c617857e6a46ecbbc7a3d22f099350ad28fbe6a602e00',
    material: currentMaterial,
    vertex: '3745865023a909b697917183c2aca2ef1fb789854129f9676daaa1c41c8920c8',
    fragment: '795cda51fe98cd21cea8d95594e003aff4746546a7d828d0b4b9bbef326cff6b',
    normalSlot: 2, maskCoordinates: 'mask', reverseScroll: false,
  },
  current: {
    effect: '2ee123b6f95fe09f8fcbb5dfa9d0796b8d07541eecf58771454d35a60189e462',
    material: currentMaterial,
    vertex: 'e1347f6f4dbec03106514592f652e9f63e6a75dc6e6c3cd8c76138c34dc2e7a4',
    fragment: '21bcc2216765fd09804331dec96b9aa94aa4b15e4b5957c6b001371e1e82e38a',
    normalSlot: 2, maskCoordinates: 'normal', reverseScroll: false,
  },
};

const scalarControls = {
  animationspeed: ['animationSpeed', 'animation_speed', .15, -16, 16],
  scale: ['scale', 'ripple_scale', 1, 0, 64],
  scrollspeed: ['scrollSpeed', 'scroll_speed', 0, -16, 16],
  scrolldirection: ['direction', 'scroll_direction', 0, -1e6, 1e6],
  ratio: ['ratio', 'ratio', 1, 0, 64],
  ripplestrength: ['strength', 'ripple_strength', .1, -16, 16],
  ripplespecularpower: ['specularPower', 'ripple_specular_power', 1, 0, 100],
  ripplespecularstrength: ['specularStrength', 'ripple_specular_strength', 1, 0, 16],
};
const oldKey = key => 'ui_editor_properties_' + key;
const properties = Object.freeze(Object.fromEntries(Object.entries(scalarControls).flatMap(
  ([key, [property, legacy]]) => [[key, property], [oldKey(legacy), property]])));
const defaultPoints = [[0, 0], [1, 0], [1, 1], [0, 1]];

function check(ok, message) {
  if (!ok) throw new Error('Unsupported Water Ripple: ' + message);
}

function digest(read, name, nested = false) {
  let raw;
  try {
    raw = read(name, graphMemberLimit);
  } catch (error) {
    if (!nested || error.code !== 'ENOENT') throw error;
    raw = read(directory + name, graphMemberLimit);
  }
  check(raw instanceof Uint8Array && raw.length <= graphMemberLimit, 'invalid graph member ' + name);
  return createHash('sha256').update(raw).digest('hex');
}

function verifyGraph(read) {
  check(typeof read === 'function', 'graph reader required');
  const definition = digest(read, file);
  const found = Object.entries(variants).find(([, variant]) => variant.effect === definition);
  check(found, 'unrecognized graph member ' + file);
  const [dialect, variant] = found;
  for (const [name, expected, nested] of [
    [material, variant.material, true], [vertex, variant.vertex, true], [fragment, variant.fragment, true],
    [common, 'acf56edaeca256e6d40b4fc29ababe1f9742197300c418589137911bc8f82ed1'],
    ...(dialect === 'current' ? [[perspective, '0b35309c894da7fdb51270392a8e50c6f9f19e3161482423897c3f246a8b5ece']] : []),
  ]) {
    check(digest(read, name, nested) === expected, 'unrecognized graph member ' + name + ' for ' + dialect);
  }
  return { dialect };
}

function verifyWhite(read) {
  const name = 'materials/' + white + '.tex';
  check(digest(read, name) === 'ac8a6c0726bf5744e816300278cf42bbe660ea885088e77bbbfb136725a26bdd',
    'unrecognized default white texture ' + name);
}

function readDefaultNormal(read) {
  const path = directory + 'preview/materials/' + normal + '.tex';
  const limit = 1024 * 1024;
  const bytes = read(path, limit);
  check(bytes instanceof Uint8Array && bytes.length <= limit, 'invalid stock normal texture');
  check(createHash('sha256').update(bytes).digest('hex') ===
    '7cb16371a00769b4258e554420b19924b930ca098435cbc315291ae8c38e6238', 'unrecognized stock normal texture');
  return bytes;
}

function fields(value, allowed, label) {
  check(value && (Object.getPrototypeOf(value) === Object.prototype ||
    Object.getPrototypeOf(value) === null), label + ' must be a record');
  for (const key of Reflect.ownKeys(value)) {
    check(typeof key === 'string' && allowed.includes(key) &&
      Object.hasOwn(Object.getOwnPropertyDescriptor(value, key), 'value'), label + ' has unsupported field ' + String(key));
  }
}

function metadata(value, label) {
  check(!Object.hasOwn(value, 'id') || (Number.isSafeInteger(value.id) && value.id >= 0), label + ' has invalid id');
  check(!Object.hasOwn(value, 'name') || typeof value.name === 'string', label + ' has invalid name');
}

function number(raw, minimum, maximum, label) {
  const numeric = typeof raw === 'string' && raw.length <= 64 &&
    /^[+-]?(?:\d+(?:\.\d*)?|\.\d+)(?:e[+-]?\d+)?$/i.test(raw.trim()) ? Number(raw) : raw;
  check(typeof numeric === 'number' && Number.isFinite(numeric) && numeric >= minimum && numeric <= maximum,
    label + ' must be a finite number in [' + minimum + ', ' + maximum + ']');
  return numeric;
}

function vector(raw, length, minimum, maximum, label) {
  const parts = typeof raw === 'string' && raw.length <= 256 ? raw.trim().split(/\s+/) : raw;
  check(Array.isArray(parts) && parts.length === length, label + ' must have ' + length + ' components');
  return Array.from(parts, part => number(part, minimum, maximum, label));
}

function toggle(raw, fallback, label) {
  if (raw === undefined) return fallback;
  check(raw === 0 || raw === 1 || raw === '0' || raw === '1', label + ' must be 0 or 1');
  return raw === 1 || raw === '1';
}

function texture(raw, slot) {
  if (raw == null || raw === '') return null;
  const label = 'texture slot ' + slot;
  if (raw && typeof raw === 'object') {
    fields(raw, ['name'], label);
    raw = raw.name;
  }
  if (raw === '') return null;
  check(slot !== 0, 'framebuffer texture override');
  if (typeof raw === 'string') raw = raw.replace(/\.tex$/i, '');
  check(typeof raw === 'string' && raw.length > 0 && raw.length <= 512 &&
    !/[\x00-\x1f\x7f\\:*?"<>|]/.test(raw) && !/^_rt_|^render(?:target)?[:/]/i.test(raw) &&
    !raw.split('/').some(part => !part || part === '.' || part === '..' || /[. ]$/.test(part) ||
      /^(?:con|prn|aux|nul|com[1-9]|lpt[1-9])(?:\.|$)/i.test(part)), label + ' requires an asset texture name');
  return raw;
}

function propertyName(value) {
  return typeof value === 'string' && value.length <= 128 && value.trim().length > 0;
}

function normalize(effect, { dialect = 'current' } = {}, reportSettings) {
  check(Object.hasOwn(variants, dialect), 'unrecognized shader dialect');
  const variant = variants[dialect];
  fields(effect, ['file', 'id', 'name', 'passes', 'visible'], 'effect');
  metadata(effect, 'effect');
  check(effect.file === file, 'effect requires the built-in graph');
  if (effect.visible === false) return null;

  const bindings = [];
  let savedVisibility;
  let visible = effect.visible;
  if (visible && typeof visible === 'object') {
    fields(visible, ['value', 'user'], 'effect visibility');
    check(typeof visible.value === 'boolean', 'effect visibility needs a saved boolean');
    if (typeof visible.user === 'string') {
      check(propertyName(visible.user), 'effect visibility needs a user property name');
      savedVisibility = visible.value;
      bindings.push({ key: 'visible', property: 'visible', setting: visible });
    } else {
      fields(visible.user, ['name', 'condition'], 'visibility user');
      check(propertyName(visible.user.name) && typeof visible.user.condition === 'string' &&
        /^(0|[1-9]\d{0,9})$/.test(visible.user.condition), 'effect visibility needs a user name and numeric condition');
      bindings.push({ key: 'visible', property: 'visible', setting: visible });
    }
    visible = visible.value;
  }
  check(visible === undefined || typeof visible === 'boolean', 'effect visibility must be boolean');

  const passes = effect.passes === undefined ? [] : effect.passes;
  check(Array.isArray(passes) && passes.length <= 1, 'expected one built-in pass');
  const pass = passes.length ? passes[0] : {};
  fields(pass, ['id', 'name', 'combos', 'constantshadervalues', 'textures'], 'pass');
  metadata(pass, 'pass');
  const combos = pass.combos === undefined ? {} : pass.combos;
  fields(combos, dialect === 'current' ? ['MASK', 'PERSPECTIVE', 'SPECULAR'] : ['SPECULAR'], 'combos');

  const entries = pass.textures == null ? [] : pass.textures;
  check(Array.isArray(entries) && entries.length <= 3, 'expected up to three texture slots');
  const names = Array.from(entries, texture);
  const normalTexture = names[variant.normalSlot] ?? normal;
  let maskTexture = names[3 - variant.normalSlot] ?? (dialect === 'current' ? null : white);
  if (dialect === 'current') {
    const mask = toggle(combos.MASK, maskTexture !== null, 'MASK');
    check(!mask || maskTexture !== null, 'MASK=1 requires a mask texture');
    if (!mask) maskTexture = null;
  }

  const options = { type: 'waterripple', reverseScroll: variant.reverseScroll,
    specular: toggle(combos.SPECULAR, false, 'SPECULAR'), perspective: toggle(combos.PERSPECTIVE, false, 'PERSPECTIVE') };
  if (bindings.some(binding => binding.key === 'visible')) options.visible = visible;
  const values = pass.constantshadervalues === undefined ? {} : pass.constantshadervalues;
  const colorKey = dialect === 'legacy' ? oldKey('ripple_specular_color') : 'ripplespecularcolor';
  const keys = Object.entries(scalarControls).map(([key, [, legacy]]) => dialect === 'legacy' ? oldKey(legacy) : key);
  const pointKeys = dialect === 'current' ? ['point0', 'point1', 'point2', 'point3'] : [];
  fields(values, [...keys, colorKey, ...pointKeys], 'controls');

  function setting(key, property) {
    const raw = values[key];
    if (!raw || typeof raw !== 'object' || Array.isArray(raw)) return raw;
    fields(raw, ['value', 'user', 'script', 'scriptproperties'], key);
    check(Object.hasOwn(raw, 'value') && raw.value !== undefined, key + ' needs a saved value');
    if (Object.hasOwn(raw, 'script')) {
      check(!Object.hasOwn(raw, 'user') && typeof raw.script === 'string' && raw.script.trim(), key + ' needs script source');
      check(raw.scriptproperties === undefined || (raw.scriptproperties && typeof raw.scriptproperties === 'object' &&
        !Array.isArray(raw.scriptproperties)), key + ' has invalid script properties');
      bindings.push({ key, property, setting: raw });
    } else if (Object.hasOwn(raw, 'user')) {
      check(propertyName(raw.user) && !Object.hasOwn(raw, 'scriptproperties'), key + ' needs a user property name');
      bindings.push({ key, property, setting: raw });
    } else {
      check(!Object.hasOwn(raw, 'scriptproperties'), key + ' needs script source');
    }
    return raw.value;
  }

  for (const [modernKey, [property, legacy, fallback, minimum, maximum]] of Object.entries(scalarControls)) {
    const key = dialect === 'legacy' ? oldKey(legacy) : modernKey;
    const raw = setting(key, property);
    options[property] = raw === undefined ? fallback : number(raw, minimum, maximum, key);
  }
  const color = setting(colorKey, 'specularColor');
  options.specularColor = color === undefined ? [1, 1, 1] : vector(color, 3, 0, 1, colorKey);
  options.points = defaultPoints.map((fallback, index) => {
    const key = 'point' + index;
    const raw = setting(key, key);
    return raw === undefined ? [...fallback] : vector(raw, 2, -1e9, 1e9, key);
  });

  if (bindings.length) reportSettings?.({ bindings, savedVisibility });
  return { options, maskTexture, normalTexture, maskCoordinates: maskTexture === null ? 'identity' : variant.maskCoordinates };
}

module.exports = { file, white, normal, properties, verifyGraph, verifyWhite, readDefaultNormal, normalize };
