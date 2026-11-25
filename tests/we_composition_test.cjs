'use strict';
const assert = require('node:assert/strict');
const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');
const test = require('node:test');
const composition = require('../tools/we_composition.cjs');
const shine = require('../tools/we_shine.cjs');
const { buildScene } = require('../tools/we_scene.cjs');
const { collectSceneScripts } = require('../tools/we_scenescript.cjs');
const { importProject } = require('../tools/import_we.cjs');
const originalComposition = composition.verifyGraph, originalShine = shine.verifyGraph;
function run(objects, options = {}) {
  const manifest = { assets: [], scene: { width: 32, height: 18, clearcolor: options.clearcolor || [0, 0, 0, 1], layers: [] } }, payload = [], warnings = [], reads = [];
  const files = { image: { material: 'material' }, material: { passes: [{ shader: options.shader || 'genericimage2', textures: ['color'], blending: options.blend }] } };
  for (const name of ['models/util/composelayer.json', 'models/util/projectlayer.json']) files[name] = { passthrough: true, material: 'materials/util/composelayer.json' };
  files['models/util/fullscreenlayer.json'] = { passthrough: true, fullscreen: true, material: 'materials/util/fullscreenlayer.json' };
  composition.verifyGraph = options.badGraph ? () => { throw Error('composition graph mismatch'); } : () => {};
  shine.verifyGraph = () => {};
  try {
    const scene = { objects, camera: options.camera, general: { orthogonalprojection: { width: 32, height: 18 }, ...options.general } };
    const value = (v, fallback) => v === undefined ? fallback : v && typeof v === 'object' && 'value' in v ? v.value : v;
    const io = {
      json: n => files[n], read: n => { reads.push(n); return Buffer.from(n); },
      parseTexture: () => ({ width: 2, height: 2, frames: [], surfaces: [{ width: 2, height: 2 }] }),
      convertTextureFrames: () => ({ width: 2, height: 2, images: [{ width: 2, height: 2, data: Buffer.alloc(16) }] }),
      value,
      vector: (v, fallback) => { v = value(v, fallback);
        return typeof v === 'string' ? v.trim().split(/\s+/).map(Number)
          : Array.isArray(v) ? v : typeof v === 'number' ? fallback.map(() => v) : fallback; },
      number: (v, fallback) => v === undefined ? fallback : v,
      payload, scratch: '', warn: message => warnings.push(message), safeName: n => n, partial: options.partial !== false,
      properties: options.properties
    };
    buildScene(scene, manifest, io);
    if (options.collectScripts) collectSceneScripts(scene, manifest, { general: { properties: options.properties } }, io);
  } finally { composition.verifyGraph = originalComposition; shine.verifyGraph = originalShine; }
  return { manifest, payload, warnings, reads };
}
const comp = (id, extra = {}) => ({ id, image: 'models/util/projectlayer.json', size: '32 18', solid: true, ...extra });
const authored = { file: shine.file, passes: [{ textures: [null, 'mask', 'noise'] }], visible: true };
const colorLayer = { id: 10, image: 'image', colorBlendMode: 11, alpha: .5, copybackground: true };
for (const blend of ['normal', 'translucent']) {
  const { manifest, warnings } = run([colorLayer], {shader:'genericimage4', blend});
  assert.equal(manifest.version, 46);
  assert.equal(manifest.scene.layers[0].colorBlendMode, 11);
  assert.equal(manifest.scene.layers[0].blend, 'source-over');
  assert.equal(manifest.scene.layers[0].alpha, .5);
  assert(!warnings.some(w => w.includes('unsupported layer color blend')));
}
for (const [mode, options] of [[-1, {}], [33, {}], ['11', {}], [11, {blend:'additive'}], [11, {general:{hdr:true}}]]) {
  const { manifest, warnings } = run([{...colorLayer, colorBlendMode:mode}], {shader:'genericimage4', ...options});
  assert.equal(manifest.scene.layers[0].colorBlendMode, undefined);
  assert(warnings.some(w => w.includes('unsupported layer color blend')));
}
const result = run([{ id: 1, image: 'image' }, comp(2, { copybackground: true, effects: [
  { file: 'effects/opacity/effect.json', passes: [{ constantshadervalues: { alpha: .5 } }] }, authored,
  { file: 'effects/spin/effect.json' }
] }), comp(3, { image: 'models/util/composelayer.json', origin: '10 8 0', scale: '0.5 1 1', angles: '0 0 0.5', alpha: .3, color: '.5 1 .2' })]);
assert.equal(result.manifest.version, 19);
assert.equal(result.manifest.scene.layers.length, 3);
const layer = result.manifest.scene.layers[1];
assert.equal(layer.source, 'composition'); assert(!Object.hasOwn(layer, 'asset'));
assert.equal(layer.blend, 'source-over'); assert.equal(layer.width, 32); assert.equal(layer.height, 18);
assert.deepEqual(layer.effects.map(e => e.type), ['opacity', 'shine', 'spin']);
assert.equal(layer.effects[1].copyBackground, true);
assert.equal(layer.effects[1].mask, 2); assert.equal(layer.effects[1].noise, 1);
assert.equal(result.manifest.assets.length, 3); // Only ordinary image + effect data assets.
assert(!result.reads.some(n => n.includes('_rt_')));
assert.equal(result.manifest.scene.layers[2].alpha, .3);
assert.deepEqual(result.manifest.scene.layers[2].color, [.5, 1, .2]);
assert.equal(run([comp(1, { copybackground: false, effects: [{ file: shine.file, passes: [{ combos: { NOISE: 0 } }] }] })]).manifest.scene.layers[0].effects[0].copyBackground, false);
for (const extra of [{ solid: false }, { instance: {} }, { perspective: true }, { origin: '1 2 3' },
  { angles: '1 0 0' }, { passthrough: false }, { clearalpha: true }, { colorBlendMode: 1 }, { brightness: 2 },
  { copybackground: { value: true } }]) {
  const omitted = run([comp(1, extra), { id: 2, image: 'image' }]);
  assert.equal(omitted.manifest.scene.layers.length, 1, JSON.stringify(extra));
  assert.equal(omitted.manifest.scene.layers[0].asset, 0);
  assert.equal(omitted.manifest.version, 2);
  assert(omitted.warnings.some(w => w.includes('Unsupported composition layer')));
}
const bad = run([comp(1)], { badGraph: true });
assert.equal(bad.manifest.scene.layers.length, 0); assert.equal(bad.manifest.assets.length, 0);
assert(bad.warnings.some(w => w.includes('composition graph mismatch')));
assert.throws(() => run([comp(1, { solid: false })], { partial: false }), /Unsupported composition layer/);
assert.throws(() => originalComposition('models/util/projectlayer.json', () => Buffer.from('changed')), /digest mismatch/);
const fullscreen = (id, extra = {}) => ({
  id, image: 'models/util/fullscreenlayer.json', locktransforms: true, parallaxDepth: '0 0',
  effects: [{ file: 'effects/opacity/effect.json', passes: [{ constantshadervalues: { alpha: .5 } }] }],
  ...extra
});
const before = { id: 1, image: 'image' }, after = { id: 3, image: 'image' };
const composeModel = 'models/util/composelayer.json';
test('positive nonunit Z scale preserves planar composition geometry', () => {
  const options = { blend: 'translucent', partial: false };
  const capture = comp(2, { image: composeModel, parent: 1, origin: '10 8 0', angles: '0 0 .5', scale: '.5 2 1' });
  const parent = { ...before, origin: '4 6 0', angles: '0 0 .25', scale: '1.5 .75 1' };
  const baseline = run([parent, capture], options);
  assert.deepEqual(baseline.warnings, []);
  assert.equal(baseline.manifest.scene.layers[1].source, 'composition');
  assert.equal(baseline.manifest.scene.nodes[1].parent, 0);
  for (const [objects, placement] of [
    [[parent, { ...capture, scale: '.5 2 2.5' }], 'composition'],
    [[{ ...parent, scale: '1.5 .75 .25' }, capture], 'parent'],
  ]) {
    const { manifest, warnings } = run(objects, options);
    assert.deepEqual(warnings, [], placement);
    assert.deepEqual(manifest.scene.nodes, baseline.manifest.scene.nodes, placement);
    assert.deepEqual(manifest.scene.layers, baseline.manifest.scene.layers, placement);
  }
});

test('compose and project layers keep saved planar transforms on the layer and its ancestors', () => {
  const options = { blend: 'translucent', partial: false };
  const origin = {
    value: '4 6 0',
    script: `'use strict';
export var scriptProperties = createScriptProperties().addSlider({ name: 'x', label: 'X', value: 4, min: 0, max: 32 }).finish();
export function update(value) {
  value.x = scriptProperties.x;
  return value;
}`,
    scriptproperties: { x: { user: 'positionX', value: 4 } },
  };
  const scale = { user: 'size', value: '1.5 .75 1' };
  const angles = { value: '0 0 .5', animation: {
    c2: [{ frame: 0, value: .5 }, { frame: 30, value: 1 }],
    options: { fps: 30, length: 60, mode: 'loop' },
  } };
  const wrapped = { origin, scale, angles };
  const saved = { origin: origin.value, scale: scale.value, angles: angles.value };
  for (const image of [composeModel, 'models/util/projectlayer.json']) {
    const capture = comp(2, { image, parent: 1 });
    const baseline = run([{ ...before, ...saved }, { ...capture, ...saved }], options);
    const { manifest, warnings } = run([{ ...before, ...wrapped }, { ...capture, ...wrapped }], { ...options, collectScripts: true });
    assert.deepEqual(warnings, []);
    assert.deepEqual(manifest.scene.nodes, baseline.manifest.scene.nodes);
    assert.deepEqual(manifest.scene.layers, baseline.manifest.scene.layers);
    assert.equal(manifest.scene.layers[1].source, 'composition');
    const { objects, bindings, users, animations } = manifest.scene.scripting;
    assert.deepEqual(objects.map(o => [o.nativeLayer, o.parent]), [[0, -1], [1, 0]]);
    assert.deepEqual(bindings.map(b => [b.node, b.property]), [[0, 'origin'], [1, 'origin']]);
    assert.deepEqual(users.map(b => [b.node, b.property]), [[0, 'scale'], [1, 'scale']]);
    assert.deepEqual(animations.map(b => [b.node, b.property]), [[0, 'angles'], [1, 'angles']]);
  }
});

test('planar composition rejects unsupported object and ancestor transforms', () => {
  const options = { blend: 'translucent', partial: false };
  const capture = comp(2, { image: composeModel, parent: 1 });
  for (const [transform, reason] of [
    [{ origin: '0 0 1' }, /out-of-plane object or ancestor/],
    [{ angles: '1 0 0' }, /out-of-plane object or ancestor/],
    [{ angles: '0 1 0' }, /out-of-plane object or ancestor/],
    [{ scale: '1 1 0' }, /Unsupported composition layer/],
    [{ scale: '1 1 -1' }, /Unsupported composition layer/],
    [{ scale: '1 1 Infinity' }, /invalid scale/],
    [{ origin: { value: '0 0 1', script: 'export function update(value) { return value; }' } }, /out-of-plane object or ancestor/],
    [{ angles: { value: '0 1 0', user: 'angles' } }, /out-of-plane object or ancestor/],
    [{ scale: { value: '1 1 0', user: 'size' } }, /out-of-plane object or ancestor/],
    [{ origin: { value: '0 0 0', other: true } }, /Unsupported composition layer.*origin/],
    [{ scale: { user: 'size' } }, /Unsupported composition layer.*scale/],
    [{ angles: { value: { value: '0 0 0' }, user: 'angles' } }, /Unsupported composition layer.*angles/],
    [{ perspective: true }, /out-of-plane object or ancestor/],
    [{ anchor: 'left' }, /unsupported anchor/],
  ]) {
    assert.throws(() => run([before, { ...capture, ...transform }], options), reason);
    assert.throws(() => run([{ ...before, ...transform }, capture], options), reason);
  }
});

test('only the exact compose model accepts the singleton passthrough config', () => {
  const options = { blend: 'translucent', partial: false };
  const compose = comp(2, { image: composeModel });
  const config = { passthrough: true };
  const { manifest, warnings } = run([before, { ...compose, config }], options);
  assert.deepEqual(warnings, []);
  assert.deepEqual(manifest.scene.layers, run([before, compose], options).manifest.scene.layers);
  for (const layer of [comp(2, { config }), fullscreen(2, { config }),
    ...[null, [], {}, true, { passthrough: false }, { passthrough: 1 },
      { passthrough: true, custom: true }].map(config => ({ ...compose, config }))]) {
    assert.throws(() => run([before, layer], options), /Unsupported composition layer.*config/);
  }
  assert.throws(() => run([before, { ...compose, config }], { ...options, badGraph: true }), /graph mismatch/);
});

test('Shine accepts only its own capture in the terminal sampler of a pinned compose layer', () => {
  const alias = '_rt_imageLayerComposite_2_a';
  const shineWith = (pass = 4, slot = 1, texture = alias) => {
    const passes = Array.from({ length: 5 }, () => ({}));
    passes[0].combos = { NOISE: 0 };
    passes[pass].textures = Array(slot).fill(null).concat(texture);
    return { file: shine.file, passes };
  };
  const compose = comp(2, { image: composeModel, copybackground: true, config: { passthrough: true } });
  const lower = effects => run([before, { ...compose, effects }]);
  const accepted = lower([shineWith()]);
  const [effect] = accepted.manifest.scene.layers[1].effects;
  assert.deepEqual(accepted.warnings, []);
  assert.equal(effect.type, 'shine');
  assert.equal(effect.copyBackground, true);
  assert(!accepted.reads.some(name => name.includes('_rt_')));
  const opacity = { file: 'effects/opacity/effect.json', passes: [{ constantshadervalues: { alpha: .5 } }] };
  assert.deepEqual(lower([{ ...opacity, visible: false }, shineWith()]).manifest.scene.layers[1].effects, [effect]);
  for (const layer of [
    { ...compose, effects: [shineWith(4, 1, '_rt_imageLayerComposite_1_a')] },
    { ...compose, effects: [shineWith(4, 1, '_rt_imageLayerComposite_2_b')] },
    { ...compose, effects: [shineWith(4, 2)] },
    { ...compose, effects: [shineWith(0, 1)] },
    { ...compose, copybackground: false, effects: [shineWith()] },
    comp(2, { copybackground: true, effects: [shineWith()] }),
    { id: 2, image: 'image', copybackground: true, effects: [shineWith()] },
    { ...compose, effects: [opacity, shineWith()] }
  ]) {
    const rejected = run([before, layer]);
    assert(rejected.warnings.some(warning => warning.includes('Unsupported')),
      JSON.stringify({ layer, warnings: rejected.warnings }));
    assert(!rejected.manifest.scene.layers[1]?.effects?.some(effect => effect.type === 'shine'));
    assert(!rejected.reads.some(name => name.includes('_rt_')));
  }
});
const active = run([before, fullscreen(2, { brightness: 1, colorBlendMode: 0, copybackground: true, solid: true, disablepropagation: false }), after],
  { blend: 'translucent' });
assert.equal(active.manifest.version, 19);
assert.deepEqual(active.manifest.scene.layers.map(l => l.node), [0, 1, 2]);
assert.deepEqual(active.manifest.scene.layers[1], {
  node: 1, source: 'composition', x: 0, y: 0, width: 32, height: 18, scaleX: 1, scaleY: 1, angle: 0,
  alpha: 1, color: [1, 1, 1], visible: true, blend: 'source-over', effects: [{ type: 'opacity', alpha: .5 }]
});
assert.deepEqual(active.manifest.scene.nodes[1], { id: 2, parent: -1, x: 16, y: 9, scaleX: 1, scaleY: 1, angle: 0, visible: true });
assert.equal(active.manifest.assets.length, 1);
test('older stock fullscreen geometry resolves to a centered, scene-sized capture', () => {
  const legacy = fullscreen(2, {
    origin: '0 0 0', size: '620 521', angles: '0 0 0', scale: '1 1 1',
    copybackground: true, parallaxDepth: '1 1'
  });
  delete legacy.locktransforms;
  const options = { blend: 'translucent', partial: false, general: { cameraparallax: false } };
  const { manifest, warnings } = run([before, legacy], options);
  assert.deepEqual(warnings, []);
  assert.deepEqual(manifest.scene.layers[1], active.manifest.scene.layers[1]);
  assert.deepEqual(manifest.scene.nodes[1], active.manifest.scene.nodes[1]);
  const self = { ...legacy, dependencies: [legacy.id] };
  const nullClear = run([before, self], { ...options, general: { ...options.general, clearenabled: null } });
  assert.deepEqual(nullClear.warnings, []);
  assert.deepEqual(nullClear.manifest.scene.layers[1], active.manifest.scene.layers[1]);
  assert.throws(() => run([before, self], { ...options, general: { ...options.general, clearenabled: false } }), /opaque clear/);
  assert.throws(() => run([before, { ...self, dependencies: [before.id, self.id] }], options), /unsupported dependencies/);
  for (const [extra, reason] of [
    [{ origin: '0 1 0' }, /origin must be centered/],
    [{ origin: { value: '0 0 0' } }, /origin.*must be static/],
    [{ copybackground: undefined }, /origin must be centered/],
    [{ locktransforms: true }, /origin must be centered/],
    [{ size: { value: '620 521' } }, /origin must be centered/],
    [{ size: '0 521' }, /origin must be centered/],
    [{ parallaxDepth: '1 0' }, /stock parallax depth/],
    [{ parallaxDepth: { value: '1 1' } }, /stock parallax depth/],
    [{ scale: '1 2 1' }, /requires unit scale/],
    [{ scale: '1 1 2' }, /requires unit scale/]
  ]) assert.throws(() => run([before, { ...legacy, ...extra }], options), reason);
  assert.throws(() => run([before, legacy], { ...options, general: {} }), /origin must be centered/);
  assert.throws(() => run([before, legacy], { ...options, general: { cameraparallax: true } }), /origin must be centered/);
});
test('older scalar-depth fullscreen captures the viewport and preserves authored draw scale', () => {
  const stock = fullscreen(2, {
    locktransforms: undefined, parallaxDepth: undefined, depth: 1,
    origin: '0 0 0', angles: '0 0 0', scale: '.5 1.25 1',
  });
  const options = { blend: 'translucent', partial: false, general: { cameraparallax: false, camerashake: false } };
  const { manifest, warnings } = run([before, stock, after], options);
  assert.deepEqual(warnings, []);
  assert.equal(manifest.version, 157);
  assert.deepEqual(manifest.scene.layers[1], { ...active.manifest.scene.layers[1], viewportCapture: true });
  assert.deepEqual(manifest.scene.nodes[1], { ...active.manifest.scene.nodes[1], scaleX: .5, scaleY: 1.25 });
  for (const [extra, reason] of [
    [{ depth: 2 }, /field depth/],
    [{ depth: '1' }, /field depth/],
    [{ origin: '0 0 1' }, /viewport capture geometry/],
    [{ origin: { value: '0 0 0' } }, /viewport capture geometry/],
    [{ parent: 1 }, /cannot have a parent/],
    [{ angles: '0 0 1' }, /cannot rotate/],
    [{ scale: '-.5 1.25 1' }, /positive planar scale/],
    [{ scale: '.5 0 1' }, /positive planar scale/],
    [{ scale: '1e308 1 1' }, /positive planar scale/],
    [{ scale: '.5 1.25 2' }, /positive planar scale/],
    [{ scale: { value: '.5 1.25 1' } }, /positive planar scale/],
  ]) assert.throws(() => run([before, { ...stock, ...extra }], options), reason);
  assert.throws(() => run([before, stock], {
    ...options, general: { ...options.general, camerashake: true },
  }), /requires a fixed camera/);
  assert.throws(() => run([before, stock], {
    ...options, general: { ...options.general, camerashake: { user: 'shake', value: true } },
    properties: { shake: { type: 'bool', value: false } },
  }), /requires a fixed camera/);
});
test('pinned fullscreen effects use screen space with planar camera motion or parallax', () => {
  for (const options of [
    { camera: { eye: '2 3 0', center: '2 3 -1', up: '1 0 0' } },
    { general: { cameraparallax: true } },
    { general: { camerashake: true } },
    { general: { cameraparallax: true, camerashake: true } }
  ]) {
    const { manifest, warnings } = run([before, fullscreen(2), after], { ...options, blend: 'translucent', partial: false });
    assert.deepEqual(warnings, []);
    assert.equal(manifest.version, options.general?.camerashake ? 163 : 131);
    assert.deepEqual(manifest.scene.layers[1], { ...active.manifest.scene.layers[1], fullscreenComposition: true });
    assert.equal(manifest.scene.layers[0].fullscreenComposition, undefined);
  }
});
test('global camera shake preserves saved controls and accepts a declared boolean toggle', () => {
  const options = { partial: false, blend: 'translucent' };
  for (const camerashake of [undefined, false, { value: false }]) {
    const { manifest, warnings } = run([before], { ...options, general: { camerashake, camerashakespeed: -1 } });
    assert.equal(manifest.version, 2);
    assert.equal(manifest.scene.cameraShake, undefined);
    assert.deepEqual(warnings, []);
  }
  for (const camerashake of [true, { value: true }]) {
    const { manifest } = run([before], { ...options, general: { camerashake } });
    assert.equal(manifest.version, 163);
    assert.deepEqual(manifest.scene.cameraShake, { enabled: true, amplitude: .5, roughness: 1, speed: 3 });
  }
  for (const enabled of [false, true]) {
    const properties = { shake: { type: 'bool', value: enabled } };
    const general = { camerashake: { user: 'shake', value: !enabled }, camerashakeamplitude: .40000001,
      camerashakeroughness: { value: 1.0599999 }, camerashakespeed: .60000002 };
    const { manifest, warnings } = run([before, fullscreen(2)], { ...options, general, collectScripts: true, properties });
    assert.equal(manifest.version, 163);
    assert.deepEqual(manifest.scene.cameraShake,
      { enabled, amplitude: .40000001, roughness: 1.0599999, speed: .60000002, user: 'shake' });
    assert.equal(manifest.scene.layers[1].fullscreenComposition, true);
    assert.deepEqual(manifest.scene.scripting.userProperties, properties);
    assert.deepEqual(manifest.scene.scripting.bindings, []);
    assert.deepEqual(warnings, []);
  }
});
test('global camera shake diagnoses invalid settings and uses saved numeric timeline values', () => {
  const properties = { slider: { type: 'slider', value: 5 }, shake: { type: 'bool', value: false } };
  for (const [general, reason] of [
    [{ camerashake: { user: 'slider', value: true } }, /Unsupported camera-shake binding/],
    [{ camerashake: { value: true, script: 'export function update(value) { return value; }' } }, /Unsupported camera-shake binding/],
    [{ camerashake: { value: true, animation: {} } }, /Unsupported camera-shake binding/],
    [{ camerashake: true, camerashakeamplitude: -1 }, /Invalid camera shake amplitude/],
    [{ camerashake: { user: 'shake', value: true }, camerashakeroughness: 16.1 }, /Invalid camera shake roughness/],
    [{ camerashake: true, camerashakespeed: '3' }, /Invalid camera shake speed/],
  ]) {
    assert.throws(() => run([before], { general, properties, partial: false }), reason);
    const { manifest, warnings } = run([before], { general, properties });
    assert.equal(manifest.scene.cameraShake, undefined);
    assert.equal(manifest.version, 2);
    assert(warnings.some(message => reason.test(message)));
  }
  const { manifest, warnings } = run([before], {
    partial: false,
    general: { camerashake: true, camerashakeamplitude: 0, camerashakeroughness: 16,
      camerashakespeed: { value: 1000, animation: {} } },
  });
  assert.deepEqual(manifest.scene.cameraShake, { enabled: true, amplitude: 0, roughness: 16, speed: 1000 });
  assert(warnings.some(message => /Camera shake speed uses a script or timeline/.test(message)));
});
test('authored fullscreen visibility SceneScript retains its node binding', () => {
  const visible = { value: false, script: 'export function update(value) { return value; }', scriptproperties: {} };
  const { manifest, warnings } = run([before, fullscreen(2, { visible })],
    { blend: 'translucent', partial: false, collectScripts: true });
  assert.deepEqual(warnings, []);
  assert.equal(manifest.version, 131);
  assert.equal(manifest.scene.layers[1].fullscreenComposition, true);
  assert.equal(manifest.scene.nodes[1].visible, false);
  assert.equal(manifest.scene.scripting.modules.length, 1);
  assert.deepEqual(manifest.scene.scripting.bindings,
    [{ node: 1, owner: 'layer', property: 'visible', module: manifest.scene.scripting.modules[0].name, overrides: {} }]);
});
test('declared user visibility selects the initial fullscreen node state', () => {
  const properties = { enabled: { type: 'bool', value: true },
    theme: { type: 'combo', value: '2', options: [{ value: '1' }, { value: '2' }] } };
  for (const [user, selected] of [['enabled', true], [{ name: 'theme', condition: '1' }, false]]) {
    const visible = { value: !selected, user };
    const { manifest, warnings } = run([before, fullscreen(2, { visible })],
      { blend: 'translucent', partial: false, collectScripts: true, properties });
    assert.deepEqual(warnings, []);
    assert.equal(manifest.scene.layers[1].fullscreenComposition, undefined);
    assert.equal(manifest.scene.nodes[1].visible, selected);
    assert.deepEqual(manifest.scene.scripting.users, [{ node: 1, owner: 'layer', property: 'visible', setting: visible }]);
  }
  assert.throws(() => run([before, fullscreen(2, { visible: { value: true, user: 'missing' } })],
    { blend: 'translucent', partial: false, properties }), /unsupported fullscreen visibility/);
});
for (const extra of [{ parent: 1 }, { dependencies: [1] }, { size: '31 18' }, { origin: '16 8 0' },
  { angles: '0 0 1' }, { scale: '1 2 1' }, { scale: '1 1 2' }, { alpha: .5 }, { color: '1 0 1' }, { alignment: 'bottom' },
  { parallaxDepth: '0 1' }, { visibility: {} }, { visible: { value: true } }, { locktransforms: false },
  { brightness: 2 }, { colorBlendMode: 1 }, { copybackground: false }, { solid: false }, { disablepropagation: true }]) {
  const invalid = run([before, fullscreen(2, extra)], { blend: 'translucent' });
  assert.equal(invalid.manifest.scene.layers.length, 1, JSON.stringify(extra));
  assert(invalid.warnings.some(w => w.includes('Unsupported composition layer')));
}
for (const [options, reason] of [
  [{ badGraph: true }, /graph mismatch/], [{ clearcolor: [0, 0, 0, .5] }, /opaque clear/],
  [{ general: { clearcolor: '0 0 0 .5' } }, /opaque clear/],
  [{ general: { clearenabled: false } }, /opaque clear/], [{ general: { hdr: true } }, /SDR view/],
  [{ general: { orthogonalprojection: { width: 32, height: 18, auto: true } } }, /orthographic projection/],
  [{ camera: { eye: '1 0 0', center: '0 0 -1' } }, /out-of-plane/],
  [{ camera: { up: '1 0 1' } }, /out-of-plane/],
  [{ blend: 'normal' }, /preserve opaque alpha/]
]) {
  const invalid = run([before, fullscreen(2)], { blend: 'translucent', ...options });
  assert.equal(invalid.manifest.scene.layers.length, 1);
  assert(invalid.warnings.some(w => reason.test(w)), invalid.warnings.join('\n'));
}
test('orthographic zoom retains fullscreen capture and original geometry', () => {
  const options = { blend: 'translucent', partial: false };
  const unit = run([before, fullscreen(2)], { ...options, general: { zoom: 1 } });
  assert.equal(unit.manifest.scene.cameraZoom, undefined);
  for (const zoom of [.5, 1.05, 2]) {
    const { manifest, warnings } = run([before, fullscreen(2)], { ...options, general: { zoom } });
    assert.equal(manifest.version, 159);
    assert.equal(manifest.scene.cameraZoom, zoom);
    assert.equal(manifest.scene.layers[1].fullscreenComposition, true);
    assert.deepEqual(manifest.scene.nodes, unit.manifest.scene.nodes);
    assert.deepEqual(warnings, unit.warnings);
  }
  for (const zoom of [0, -1, .001, 101, '2', { value: 2 }]) {
    assert.throws(() => run([before], { ...options, general: { zoom } }), /Unsupported orthographic camera zoom/);
    const fallback = run([before], { ...options, partial: true, general: { zoom } });
    assert.equal(fallback.manifest.scene.cameraZoom, undefined);
    assert(fallback.warnings.some(message => /Using unit zoom/.test(message)));
  }
  const general = { zoom: 1.05, camerashake: { user: 'shake', value: true } };
  assert.throws(() => run([before, fullscreen(2)], { ...options, general }), /Unsupported camera-shake binding/);
  const fallback = run([before, fullscreen(2)], { ...options, partial: true, general });
  assert.equal(fallback.manifest.scene.layers[1].fullscreenComposition, true);
  assert(fallback.warnings.some(message => /Unsupported camera-shake binding/.test(message)));
});
const early = run([{ ...before, dependencies: [2] }, fullscreen(2)], { blend: 'translucent' });
assert(early.warnings.some(w => w.includes('capture order')));
const late = run([{ ...before, dependencies: [3] }, fullscreen(2), after], { blend: 'translucent' });
assert(late.warnings.some(w => w.includes('capture order')));
const empty = run([before, fullscreen(2, { name: 'Filters', effects: [
  { file: 'effects/unsupported/effect.json', visible: { value: false, user: 'filter' } }
] })], { blend: 'translucent' });
assert.deepEqual(empty.manifest.scene.layers.map(l => l.node), [0]);
assert(empty.warnings.some(w => w.includes('omitted saved-hidden conditional effect effects/unsupported/effect.json')));
assert(empty.warnings.some(w => w.includes('because it has no supported effects')));
const assets = 'C:/Program Files (x86)/Steam/steamapps/common/wallpaper_engine/assets';
if (fs.existsSync(assets)) {
  const read = (file, limit) => { const bytes = fs.readFileSync(path.join(assets, file)); assert(bytes.length <= limit); return bytes; };
  for (const name of ['models/util/projectlayer.json', 'models/util/composelayer.json'])
    originalComposition(name, read);
  const fullscreenFiles = [];
  originalComposition('models/util/fullscreenlayer.json', (file, limit) => { fullscreenFiles.push(file); return read(file, limit); });
  assert.equal(fullscreenFiles.length, 4);
  for (const tampered of fullscreenFiles)
    assert.throws(() => originalComposition('models/util/fullscreenlayer.json',
      (file, limit) => file === tampered ? Buffer.from('changed') : read(file, limit)), /digest mismatch/);
}
const owned = 'C:/Program Files (x86)/Steam/steamapps/workshop/content/431960/2531810451';
test('Windows 11 Customizable captures BG COLOR before the foreground and omits empty Filtreler',
  { skip: !fs.existsSync(path.join(owned, 'scene.pkg')) || !fs.existsSync(assets) }, () => {
    const { manifest } = importProject(owned, { assets, partial: true, scratchRoot: os.tmpdir(),
      sceneSettings: { theme: '6', colormode: '0', custombackgroundcolor: '4' } });
    const { layers, nodes, scripting } = manifest.scene;
    const ids = layers.map(layer => nodes[layer.node].id), at = ids.indexOf(100), capture = layers[at];
    const predecessor = ids.indexOf(1624), foreground = ids.indexOf(1253);
    assert(manifest.version >= 131);
    assert.equal(capture.fullscreenComposition, true);
    assert.deepEqual(scripting.bindings.filter(binding => binding.owner === 'effect' && binding.property === 'multiply')
      .map(binding => [nodes[binding.node].id, layers[ids.indexOf(nodes[binding.node].id)].effects[binding.effect].type]), [
      [1487, 'textureblend'], [1175, 'textureblend'], [1258, 'textureblend'],
    ]);
    assert(predecessor >= 0 && at > predecessor && at < foreground);
    assert(!ids.includes(64));
    assert.deepEqual([capture.source, capture.width, capture.height, capture.alpha], ['composition', 3840, 2160, 1]);
    assert.deepEqual([nodes[capture.node].x, nodes[capture.node].y, nodes[capture.node].parent], [1920, 1080, -1]);
    assert.deepEqual(capture.effects.map(effect => effect.type), [
      'tint', 'tint', 'tint', 'tint', 'gradientcolor', 'gradientcolor', 'tint',
    ]);
    assert.deepEqual(capture.effects.filter(effect => effect.type === 'gradientcolor')
      .map(effect => [effect.visible, effect.axis, effect.blendMode]), [
      [false, 1, 28], [false, 0, 28]
    ]);
    assert.deepEqual(scripting.users.filter(binding => binding.node === capture.node && binding.property === 'visible')
      .map(binding => [binding.owner, binding.effect, binding.setting.user.name, binding.setting.user.condition]), [
      ['effect', 4, 'custombackgroundcolor', '4'], ['effect', 5, 'custombackgroundcolor', '5']
    ]);
    assert(manifest.warnings.some(w => w.includes('Omitted fullscreen layer 64 Filtreler')));
    assert.deepEqual(scripting.users.filter(binding => binding.node === capture.node &&
      binding.owner === 'effect' && binding.property === 'effectVisible').map(({ effect, setting }) =>
      [capture.effects[effect].type, setting.value, setting.user.name, setting.user.condition]), [
      ['tint', false, 'custombackgroundcolor', '1'],
      ['tint', false, 'custombackgroundcolor', '2'],
      ['tint', false, 'custombackgroundcolor', '3'],
      ['tint', false, 'custombackgroundcolor', '6'],
    ]);
    assert.deepEqual(layers[ids.indexOf(1536)].effects.filter(effect => effect.type === 'tint'), [
      { type: 'tint', blendMode: 31, color: [0, 0, 0], opacity: 1, opaqueNormal: true, mask: -1, maskUvScale: [1, 1] }
    ]);
  });

const nier = 'C:/Program Files (x86)/Steam/steamapps/workshop/content/431960/3257043844';
test('2B Blend consumers keep separate captures of their authored fullscreen dependencies',
  { skip: !fs.existsSync(path.join(nier, 'scene.pkg')) || !fs.existsSync(assets) }, () => {
    const { manifest, report } = importProject(nier, { assets, partial: true, sourceShaders: true, scratchRoot: os.tmpdir() });
    const { layers, nodes, scripting } = manifest.scene;
    const layer = id => layers.find(candidate => nodes[candidate.node].id === id);
    assert(manifest.version >= 121);
    assert.deepEqual([layer(635).shaderCapture, layer(641).shaderCapture], [0, 1]);
    assert.deepEqual(layer(635).effects.map(effect => effect.type), ['tint']);
    assert.deepEqual(layer(641).effects.map(effect => effect.type), ['tint']);
    assert.deepEqual(layer(645).effects.map(effect => effect.type), ['tint', 'shadergraph']);
    assert.deepEqual(layer(650).effects.map(effect => effect.type), ['shadergraph']);
    assert.deepEqual(scripting.users.filter(binding => binding.owner === 'effect' &&
      binding.property === 'effectVisible' && [635, 641, 645, 650].includes(nodes[binding.node].id))
      .map(binding => [nodes[binding.node].id, binding.effect, binding.setting]), [
      [635, 0, { value: true, user: 'overallcoloronoff' }],
      [641, 0, { value: true, user: 'overallcoloronoff' }],
      [645, 0, { value: true, user: 'skycoloronoff' }],
    ]);
    const passes = [645, 650].map(id => manifest.shaderGraphs[layer(id).effects.at(-1).program].passes[0]);
    assert.equal(passes[0].program, passes[1].program);
    assert.deepEqual(passes.map(({ target, inputs }) => ({ target, inputs })), [
      { target: -1, inputs: [{ slot: 0, source: -1 }, { slot: 1, source: -4 }] },
      { target: -1, inputs: [{ slot: 0, source: -1 }, { slot: 1, source: -5 }] }
    ]);
    assert.deepEqual(report.shaders.filter(shader => shader.file === 'effects/blend/effect.json').map(shader => shader.object), [645, 650]);
    assert(layers.indexOf(layer(635)) < layers.indexOf(layer(645)));
    assert(layers.indexOf(layer(641)) < layers.indexOf(layer(650)));
  });
