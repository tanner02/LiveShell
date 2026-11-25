'use strict';

const { createHash } = require('node:crypto');

const directory = 'effects/tint/';
const file = directory + 'effect.json';
const fragment = 'shaders/effects/tint.frag';
const white = 'util/white';
const sharedGraphMembers = [
  ['materials/effects/tint.json', 'd5a190abf6ebc13981b7e26ca623577d2cfe0783a343e05fc1a46dcce7cb5016', true],
  ['shaders/common.h', 'acf56edaeca256e6d40b4fc29ababe1f9742197300c418589137911bc8f82ed1'],
  ['shaders/common_blending.h', 'f1cf5473991614784a7feafbd34c65b83a27851bfe9d763ca9c8c3fcbb2dcc6b'],
];
const current = '02b9397cec32de6f0d8caa2e1af7c07510752d474bd64048c9d78f55926973f1';
const legacy = '98f97e9e9ed0c22e2216ccdfb50012274f7e9c944a9ea014eaddc45d606ea63a';
const vertex = 'shaders/effects/tint.vert';
const stockVertex = '62b2f5853fc565d706c1b6c789981385254f8195e0e1579c3d737796b41ddf2a';
const unmaskedGraph = {
  vertex: '0b346bf8e6d1fb2aafee37d80d46ec4821c08d3fc62b11c42b23112a4b8739cb',
  fragments: ['c504c9863e0dda1dcca3c2c9c0ce99e94ec0493cfc8afe469e0a543f2910ca7e'],
  defaults: { blendMode: 2, color: '1 1 1', opaqueNormal: false, supportsMask: false },
};
const graphs = new Map([
  ['9bda1c7c508c71b90d7d51fbef45f06eb284691f8447000a3c98ef95dfdadbcc', {
    vertex: stockVertex, fragments: [current, legacy],
  }],
  ['1eea931807ece108d6756e6590750cda2fca112afdd84b59ed0c76a41e99f783', unmaskedGraph],
  ['1495ad0ad332564a4c3087c694531993ff967671179a8eab2bd50326ed52aa8f', unmaskedGraph],
  ['0a413cf323cb614613fc2ee14b9c65a2b657b3ab84ad96624a2fd3d06cc7bb23', {
    vertex: stockVertex, fragments: ['4864903bf1fb6283750a20a4553747da1f6260a5cc24548670b9dedf6e59eafa'],
    defaults: { blendMode: 2, color: '1 1 1', maskReplacesOpacity: true },
  }],
]);
const decimal = /^[+-]?(?:\d+(?:\.\d*)?|\.\d+)(?:e[+-]?\d+)?$/i;
const comboToken = /^(0|[1-9]\d{0,9})$/;
const colorKeys = ['color', 'Color', 'ui_editor_properties_color'];
const alphaKeys = ['alpha', 'Alpha', 'ui_editor_properties_alpha'];

function check(ok, message) {
  if (!ok) throw Error('Unsupported Tint: ' + message);
}

function digest(read, name, installedLayout = false) {
  const limit = 64 * 1024;
  let raw;
  try {
    raw = read(name, limit);
  } catch (error) {
    if (!installedLayout || error.code !== 'ENOENT') throw error;
    raw = read(directory + name, limit);
  }
  check(raw instanceof Uint8Array && raw.length <= limit, 'invalid graph member ' + name);
  return createHash('sha256').update(raw).digest('hex');
}

function verifyGraph(read) {
  const graph = graphs.get(digest(read, file));
  check(graph, 'unrecognized graph member ' + file);
  for (const [name, expected, installedLayout] of sharedGraphMembers)
    check(digest(read, name, installedLayout) === expected, 'unrecognized graph member ' + name);
  check(digest(read, vertex, true) === graph.vertex, 'unrecognized graph member ' + vertex);
  const variant = digest(read, fragment, true);
  check(graph.fragments.includes(variant), 'unrecognized graph member ' + fragment);
  return { maskReplacesOpacity: variant === legacy, ...graph.defaults };
}

function verifyWhite(read) {
  const name = 'materials/' + white + '.tex';
  check(digest(read, name) === 'ac8a6c0726bf5744e816300278cf42bbe660ea885088e77bbbfb136725a26bdd',
    'unrecognized white mask texture ' + name);
}

function record(value, allowed, label) {
  check(value && (Object.getPrototypeOf(value) === Object.prototype || Object.getPrototypeOf(value) === null),
    label + ' must be an object');
  for (const key of Reflect.ownKeys(value)) {
    check(allowed.includes(key) && Object.hasOwn(Object.getOwnPropertyDescriptor(value, key), 'value'),
      label + ' contains unsupported field ' + String(key));
  }
}

function propertyName(value) {
  return typeof value === 'string' && value.length <= 128 && value.trim().length > 0;
}

function unit(value, label) {
  if (typeof value === 'string' && value.length <= 64 && decimal.test(value.trim())) value = Number(value);
  check(Number.isFinite(value) && value >= 0 && value <= 1, label + ' must be in [0,1]');
  return value;
}

function color(value) {
  if (typeof value === 'string' && value.length <= 200) value = value.trim().split(/\s+/);
  check(Array.isArray(value) && value.length === 3, 'color must have three RGB components');
  return Array.from(value, component => unit(component, 'color component'));
}

function combo(value, maximum, label) {
  if (typeof value === 'string' && comboToken.test(value)) value = Number(value);
  check(Number.isInteger(value) && value >= 0 && value <= maximum, label + ' must be in [0,' + maximum + ']');
  return value;
}

function textureName(raw) {
  if (raw === undefined || raw === null || raw === '') return null;
  if (typeof raw === 'object') {
    record(raw, ['name'], 'texture');
    check(typeof raw.name === 'string', 'texture must have a name');
    raw = raw.name;
    if (raw === '') return null;
  }
  check(typeof raw === 'string' && raw.length <= 512 && !/[\x00-\x1f\\:*?"<>|]/.test(raw) &&
    !/^_rt_|^render(?:target)?[:/]/i.test(raw) && !raw.split('/').some(part => !part || part === '.' || part === '..') &&
    !/\.(tex|json)$/i.test(raw), 'mask must be a canonical logical texture name');
  return raw;
}

function normalize(effect, { properties = {}, warn = () => {}, bind = () => false, verify = () => ({}) } = {}) {
  record(effect, ['file', 'id', 'name', 'visible', 'passes'], 'effect');
  check(effect.file === file, 'effect file');
  if (effect.visible === false) return null;

  const property = key => properties && Object.hasOwn(properties, key) ? properties[key] : undefined;
  function initial(setting, label) {
    if (!setting || typeof setting !== 'object' || Array.isArray(setting)) return setting;
    record(setting, ['value', 'user', 'script', 'scriptproperties', 'animation'], label);
    check(Object.hasOwn(setting, 'value'), label + ' must supply a saved value');
    const { value, user, script, animation } = setting;
    check(script == null || typeof script === 'string', label + ' script must be text');
    if (script?.trim() || animation != null) {
      if (label !== 'visibility' && script?.trim() && animation == null && user == null &&
          (setting.scriptproperties == null || (typeof setting.scriptproperties === 'object' && !Array.isArray(setting.scriptproperties))) &&
          bind(label, setting)) return value;
      warn(label + ' uses its saved value. Runtime Tint scripts and timelines are unsupported.');
      return value;
    }
    if (user == null) return value;
    if (propertyName(user)) {
      const definition = property(user);
      if (label !== 'visibility' && definition?.type === (label === 'color' ? 'color' : 'slider') &&
          definition.value !== undefined && bind(label, { value, user })) return definition.value;
      warn(label + ' uses its initial user value. Runtime Tint property changes are unsupported.');
      return property(user)?.value ?? value;
    }
    check(label === 'visibility', label + ' user must name a property');
    record(user, ['name', 'condition'], 'visibility user');
    check(propertyName(user.name) && typeof user.condition === 'string' && comboToken.test(user.condition),
      'visibility user must specify a property and a canonical numeric combo token');
    const definition = property(user.name);
    const declared = definition?.type === 'combo' && Array.isArray(definition.options) &&
      definition.options.some(option => option?.value === user.condition) &&
      definition.options.some(option => option?.value === definition.value);
    warn(declared ? 'visibility uses its initial combo selection. Runtime Tint property changes are unsupported.'
      : 'visibility uses its saved value. Tint combo selection could not be resolved.');
    return declared ? definition.value === user.condition : value;
  }

  const visible = initial(effect.visible, 'visibility');
  check(visible === undefined || typeof visible === 'boolean', 'visibility must be boolean');
  if (visible === false) return null;
  const passes = effect.passes === undefined ? [] : effect.passes;
  check(Array.isArray(passes) && passes.length <= 1, 'expected at most one pass override');
  const pass = passes.length ? passes[0] : {};
  record(pass, ['id', 'name', 'constantshadervalues', 'combos', 'textures'], 'pass');
  const constants = pass.constantshadervalues === undefined ? {} : pass.constantshadervalues;
  const combos = pass.combos === undefined ? {} : pass.combos;
  record(constants, [...colorKeys, ...alphaKeys], 'constants');
  record(combos, ['BLENDMODE', 'MASK'], 'combos');

  function savedControl(keys) {
    const present = keys.filter(key => Object.hasOwn(constants, key));
    check(present.length <= 1, 'conflicting aliases for ' + keys[0]);
    return present.length ? constants[present[0]] : undefined;
  }
  const savedColor = savedControl(colorKeys);
  const savedAlpha = savedControl(alphaKeys);

  const textures = pass.textures === undefined ? [] : pass.textures;
  check(Array.isArray(textures) && textures.length <= 2, 'invalid texture slots');
  check(textureName(textures[0]) === null, 'cannot replace the layer framebuffer');
  const assignedMask = textureName(textures[1]);
  const masked = combos.MASK === undefined ? assignedMask !== null : combo(combos.MASK, 1, 'MASK') === 1;
  check(masked || assignedMask === null, 'MASK0 conflicts with an assigned mask');

  const blendMode = combos.BLENDMODE === undefined ? undefined : combo(combos.BLENDMODE, 32, 'BLENDMODE');
  const rgb = savedColor === undefined ? undefined : color(initial(savedColor, 'color'));
  const opacity = savedAlpha === undefined ? 1 : unit(initial(savedAlpha, 'alpha'), 'alpha');
  const graph = verify();
  check(!masked || graph.supportsMask !== false, 'mask is unavailable in this Tint shader');
  return {
    type: 'tint',
    blendMode: blendMode ?? graph.blendMode ?? 30,
    color: rgb ?? (graph.color ? color(graph.color) : [1, 0, 0]),
    opacity,
    maskTexture: masked ? assignedMask ?? white : null,
    implicitMask: masked && assignedMask === null,
    opaqueNormal: graph.opaqueNormal ?? true,
  };
}

module.exports = { file, white, normalize, verifyGraph, verifyWhite };
