'use strict';

const assert = require('node:assert/strict');
const ripple = require('../tools/we_waterripple.cjs');
const { buildScene } = require('../tools/we_scene.cjs');
const { collectSceneScripts } = require('../tools/we_scenescript.cjs');

const maskName = 'masks/ripple';
const rippleEffect = (pass = {}, visible) => ({ file: ripple.file, visible, passes: [pass] });
const object = (id, effects, extra = {}) => ({ id, image: 'model', effects, ...extra });
const spin = { file: 'effects/spin/effect.json' };
const opacity = { file: 'effects/opacity/effect.json', passes: [{ constantshadervalues: { alpha: .5 } }] };

function build(objects, { dialect = 'current', partial = false, properties, badGraph = false, badWhite = false,
  missingDefaultNormal, badDefaultNormal = false } = {}) {
  const manifest = { assets: [], scene: { width: 320, height: 180, layers: [] } };
  const payload = [], reads = [], warnings = [];
  const files = {
    model: { material: 'material' },
    material: { passes: [{ shader: 'genericimage2', textures: ['color'] }] },
  };
  const { verifyGraph, verifyWhite, readDefaultNormal } = ripple;
  let graphChecks = 0, whiteChecks = 0, normalFallbacks = 0;
  ripple.verifyGraph = () => {
    ++graphChecks;
    if (badGraph) throw Error('graph digest mismatch');
    return { dialect };
  };
  ripple.verifyWhite = () => {
    ++whiteChecks;
    if (badWhite) throw Error('default white digest mismatch');
  };
  const normalPath = 'materials/' + ripple.normal + '.tex';
  ripple.readDefaultNormal = () => {
    ++normalFallbacks;
    if (badDefaultNormal) throw Error('default normal digest mismatch');
    return Buffer.from(normalPath);
  };
  const value = (v, fallback) => v === undefined ? fallback : v?.value ?? v;
  try {
    const io = {
      json: name => files[name],
      read(name) {
        reads.push(name);
        if (name === normalPath && missingDefaultNormal)
          throw Object.assign(Error('canonical normal unavailable'), { code: missingDefaultNormal });
        if (name.endsWith('/missing.tex')) throw Error('missing texture');
        return Buffer.from(name);
      },
      parseTexture(raw) {
        const name = raw.toString();
        const width = name === normalPath ? 7 : 6;
        const frames = name.endsWith('/animated.tex') ? [{}] : [];
        return { width, height: 3, frames, surfaces: [{ width: 8, height: 4 }] };
      },
      convertTextureFrames({ width, height }) {
        return { width, height, images: [{ width, height, data: Buffer.alloc(width * height * 4, 73) }] };
      },
      value, vector: value, number: value, safeName: name => name,
      warn: warning => warnings.push(warning), payload, properties, partial,
    };
    buildScene({ objects }, manifest, io);
    collectSceneScripts({ objects }, manifest, { general: { properties } }, io);
  } finally {
    ripple.verifyGraph = verifyGraph;
    ripple.verifyWhite = verifyWhite;
    ripple.readDefaultNormal = readDefaultNormal;
  }
  return { manifest, payload, reads, warnings, graphChecks, whiteChecks, normalFallbacks };
}

const masked = rippleEffect({ textures: [null, maskName] });
const ordered = build([object(1, [opacity, masked, spin], { copybackground: true }), object(2, [masked])]);
const layers = ordered.manifest.scene.layers;
assert.equal(ordered.manifest.version, 61);
assert.equal(layers[0].copyBackground, true);
assert.equal(layers[1].copyBackground, undefined);
assert.deepEqual(layers[0].effects.map(effect => effect.type), ['opacity', 'waterripple', 'spin']);
assert.deepEqual(layers[0].effects[1], {
  ...ripple.normalize(masked).options, flow: 1, mask: 2, maskUvScale: [.875, .75],
});
assert.deepEqual(layers[1].effects[0], layers[0].effects[1]);
assert.deepEqual(ordered.manifest.assets.map(asset => asset.role), [undefined, 'data', 'data']);
assert.deepEqual(ordered.manifest.assets.slice(1).map(asset => [asset.width, asset.height]), [[8, 4], [8, 4]]);
assert.equal(ordered.graphChecks, 1);
assert.equal(ordered.whiteChecks, 0);
assert.equal(ordered.normalFallbacks, 0);

const transitional = build([object(1, [masked])], { dialect: 'transitional' });
assert.deepEqual(transitional.manifest.scene.layers[0].effects[0].maskUvScale, [.75, .75]);
const legacy = build([object(1, [rippleEffect()])], { dialect: 'legacy' });
assert.equal(legacy.manifest.scene.layers[0].effects[0].reverseScroll, true);
assert(legacy.manifest.assets[2].name.endsWith('util/white.tex#0'));
assert.equal(legacy.whiteChecks, 1);
assert.throws(() => build([object(1, [rippleEffect()])], { dialect: 'legacy', badWhite: true }), /white digest mismatch/);
const unmasked = build([object(1, [rippleEffect({ textures: [null, 'masks/missing'], combos: { MASK: 0 } })])]);
assert.equal(unmasked.manifest.scene.layers[0].effects[0].mask, -1);
assert.deepEqual(unmasked.manifest.scene.layers[0].effects[0].maskUvScale, [1, 1]);

const unpacked = build([object(1, [masked, masked])], { missingDefaultNormal: 'ENOENT' });
assert.equal(unpacked.normalFallbacks, 1);
assert.deepEqual(unpacked.manifest.scene.layers[0].effects[0], layers[0].effects[1]);
assert.throws(() => build([object(1, [masked])], { missingDefaultNormal: 'EACCES' }), /canonical normal unavailable/);
assert.throws(() => build([object(1, [masked])], { missingDefaultNormal: 'ENOENT', badDefaultNormal: true }),
  /default normal digest mismatch/);

const missing = rippleEffect({ textures: [null, 'masks/missing'] });
const rollback = build([object(1, [missing, spin]), object(2, [masked])], { partial: true });
assert.deepEqual(rollback.manifest.scene.layers.map(layer => layer.effects.map(effect => effect.type)),
  [['spin'], ['waterripple']]);
assert.equal(rollback.manifest.scene.layers[1].effects[0].flow, 1);
assert.equal(rollback.reads.filter(name => name === 'materials/' + ripple.normal + '.tex').length, 2);
assert.deepEqual(rollback.manifest.assets.map(asset => asset.offset), [0, 72, 200]);
assert.equal(rollback.manifest.assets.length, rollback.payload.length);
assert.throws(() => build([object(1, [missing])]), /Object 1 effect 0 Water Ripple: missing texture/);
assert.throws(() => build([object(1, [rippleEffect({ textures: [null, 'masks/animated'] })])]), /single static data texture/);
const untrusted = build([object(1, [masked, spin]), object(2, [masked])], { partial: true, badGraph: true });
assert.equal(untrusted.graphChecks, 1);
assert.equal(untrusted.manifest.version, 2);
assert.deepEqual(untrusted.manifest.scene.layers.map(layer => layer.effects.map(effect => effect.type)), [['spin'], []]);

const bound = rippleEffect({ constantshadervalues: {
  animationspeed: { value: .07, user: 'speed' },
  ripplestrength: { value: .17, script: 'export function update() { return 1; }' },
  point0: { value: '.1 .2', user: 'corner' },
} }, { value: false, user: 'show' });
const hidden = build([object(1, [bound])]);
assert.equal(hidden.manifest.version, 2);
assert.deepEqual(hidden.reads, ['materials/color.tex']);
const initial = build([object(1, [bound])], { properties: {
  show: { value: true }, speed: { value: .3 }, corner: { value: [.3, .4] },
} });
const effect = initial.manifest.scene.layers[0].effects[0];
assert.equal(effect.animationSpeed, .3);
assert.equal(effect.strength, .17);
assert.deepEqual(effect.points[0], [.3, .4]);
assert(!Object.hasOwn(effect, 'visible'));
assert(initial.warnings.some(warning => warning.includes('Runtime property changes are unsupported')));
assert(initial.warnings.some(warning => warning.includes('Importing its initial value only')));
assert.throws(() => build([object(1, [bound])], { properties: { show: { value: true }, speed: { value: 100 } } }),
  /animationspeed must be a finite number/);
const conditional = rippleEffect({}, { value: true, user: { name: 'preset', condition: '2' } });
const saved = build([object(1, [conditional])], { properties: { preset: { value: 0 } } });
assert.equal(saved.manifest.scene.layers[0].effects[0].type, 'waterripple');
assert(saved.warnings.some(warning => warning.includes('Importing its saved value only')));
assert.equal(saved.manifest.scene.scripting, undefined);

const dynamic = build([object(1, [bound, spin, conditional])], { properties: {
  show: { type: 'bool', value: true }, speed: { value: .3 }, corner: { value: [.3, .4] },
  preset: { type: 'combo', value: '0', options: [{ value: '0' }, { value: '2' }] },
} });
assert.equal(dynamic.manifest.version, 81);
assert.deepEqual(dynamic.manifest.scene.layers[0].effects.map(effect => effect.type), ['waterripple', 'spin', 'waterripple']);
assert.deepEqual(dynamic.manifest.scene.layers[0].effectSlots,
  [{ effect: 0, visible: false }, { effect: 1 }, { effect: 2 }]);
assert.deepEqual(dynamic.manifest.scene.scripting.bindings, []);
assert.deepEqual(dynamic.manifest.scene.scripting.users, [bound, conditional].map(({ visible }, index) =>
  ({ node: 0, owner: 'effect', effect: index * 2, property: 'effectVisible', setting: visible })));

const hiddenMissing = build([object(1, [{ ...missing, visible: { value: true, user: 'show' } }, spin])], {
  properties: { show: { type: 'bool', value: false } },
});
assert.deepEqual(hiddenMissing.manifest.scene.layers[0].effects.map(effect => effect.type), ['spin']);
assert.equal(hiddenMissing.manifest.scene.scripting, undefined);
assert.equal(hiddenMissing.manifest.assets.length, 1);
assert(hiddenMissing.warnings.some(warning => warning.includes('missing texture')));

console.log('Water Ripple scene ordering, static data maps, strict and partial imports, and initial settings passed.');
