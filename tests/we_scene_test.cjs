'use strict';
const assert = require('node:assert/strict');
const { buildScene } = require('../tools/we_scene.cjs');
const tint = require('../tools/we_tint.cjs');
function value(v, fallback) { return v === undefined ? fallback : v && typeof v === 'object' && 'value' in v ? v.value : v; }
function number(v, fallback) { const n = Number(value(v, fallback)); assert(Number.isFinite(n)); return n; }
function vector(v, fallback) {
  v = value(v, fallback);
  const result = Array.isArray(v) ? v : typeof v === 'string' ? v.split(/\s+/).map(Number) : fallback;
  assert(result.every(Number.isFinite)); return result;
}
function image(id, extra = {}) { return { id, image: 'model', ...extra }; }
function run(objects, options = {}) {
  const warnings = [], payload = [], reads = [], conversions = [], caps = [], requests = [];
  const manifest = { assets: [], scene: { width: 3840, height: 2160, clearcolor: [0, 0, 0, 1], layers: [] } };
  const material = { passes: [{ shader: 'genericimage4', textures: ['test'], blending: 'translucent' }] };
  const files = { model: { material: 'material' }, material, ...options.files };
  const io = { value, number, vector, payload, scratch: 'unused', partial: !!options.partial, flatSolids: options.flatSolids, textureResolution: options.textureResolution,
    properties: options.properties, selectedTextures: options.selectedTextures, loadSelectedTexture: options.loadSelectedTexture,
    safeName(name) { assert(!name.includes('..')); return name; },
    warn(message) { warnings.push(message); },
    json(name) { assert(files[name], 'Missing fake JSON ' + name); return files[name]; },
    read(name, maxBytes) {
      if (options.sources?.[name] !== undefined) return Buffer.from(options.sources[name]);
      assert.equal(maxBytes, 256 * 1024 * 1024); reads.push(name);
      assert(!options.missing?.includes(name), 'Missing texture ' + name);
      return Buffer.from(name);
    },
    parseTexture(bytes, opts) { assert.deepEqual(opts, { lazy: true }); const converted = options.textures?.[bytes.toString()] || options.converted; return { name: bytes.toString(), frames: converted?.frames || [], frameWidth: converted?.width || 200, frameHeight: converted?.height || 100, ...options.parsed?.[bytes.toString()] }; },
    convertTextureFrames(tex, scratch, limits) {
      conversions.push(tex.name); caps.push(limits); requests.push(tex);
      if (options.convert) return options.convert(tex, limits);
      return options.textures?.[tex.name] || options.converted || { width: 200, height: 100,
        images: [{ width: 1, height: 1, data: Buffer.alloc(4) }], frames: [] };
    }
  };
  if (options.initialPayload) payload.push(options.initialPayload);
  if (options.capture) options.capture({ manifest, payload });
  buildScene({ objects, general: options.general || {} }, manifest, io);
  return { manifest, warnings, payload, reads, conversions, caps, requests };
}

const actual = run([image(10, { parent: 20, origin: '31.5 -163 0', angles: '0 0 1.5707963267948966', alpha: .6 }),
  { id: 20, origin: '1976.95239 926.83618 0', scale: '2 3 1' }]);
assert.equal(actual.manifest.version, 2);
assert.deepEqual(actual.manifest.scene.nodes[0], { id: 10, parent: 1, x: 31.5, y: -163,
  scaleX: 1, scaleY: 1, angle: 90, visible: true });
assert.equal(actual.manifest.scene.nodes[1].x, 1976.95239);
assert.equal(actual.manifest.scene.nodes[1].y, 926.83618);
assert.equal(actual.manifest.scene.nodes[1].scaleY, 3);
assert.equal(actual.manifest.scene.layers[0].node, 0);
assert.equal(actual.manifest.scene.layers[0].x, 0);
assert.equal(actual.manifest.scene.layers[0].angle, 0);
assert.equal(actual.manifest.scene.layers[0].alpha, .6);
assert.equal(actual.manifest.scene.layers[0].width, 200);
assert.deepEqual(actual.warnings, []);
const aligned = run([
  image(1, { parent: 8, alignment: 'bottom', origin: '0 -1080 0', size: [3840, 2160] }),
  image(2, { alignment: 'top', size: [30, 10] }),
  image(3, { alignment: 'left', size: [30, 10] }),
  image(4, { alignment: 'right', size: [30, 10] }),
  image(5, { alignment: 'bottomleft', size: [30, 10] }),
  image(6, { alignment: { value: 'bottom' }, size: [30, 10] }),
  { id: 8, origin: '1920 1080 0', angles: '0 0 1.5707963267948966' },
]);
assert.deepEqual(aligned.manifest.scene.layers.map(layer => [layer.x, layer.y]),
  [[0, 1080], [0, -5], [15, 0], [-15, 0], [15, 5], [0, 0]]);
assert.equal(aligned.manifest.scene.nodes[0].y, -1080);
assert.equal(aligned.manifest.scene.nodes[6].angle, 90);
assert.deepEqual(aligned.warnings, ['Object 6: unsupported image alignment, using center.']);
const defaults = run([{ id: 1 }, image(2)]).manifest.scene.nodes;
assert.equal(defaults[0].x, 0); assert.equal(defaults[1].x, 1920); assert.equal(defaults[1].y, 1080);
assert.deepEqual(run([image(1, { dependencies: [3] }), image(2), image(3)]).manifest.scene.layers.map(l => l.node), [2, 0, 1]);
assert.deepEqual(run([image(1, { dependencies: [3, 1] }), image(2), image(3)]).manifest.scene.layers.map(l => l.node), [2, 0, 1]);
assert.deepEqual(run([image(1, { parent: 3 }), image(2), image(3)]).manifest.scene.layers.map(l => l.node), [0, 1, 2]);
for (const objects of [[{ id: 1 }, { id: 1 }], [{ id: 1.5 }], [{ id: 1, parent: 2 }],
  [{ id: 1, parent: 1 }], [{ id: 1, parent: 2 }, { id: 2, parent: 1 }],
  [image(1, { dependencies: [2] })], [image(1, { dependencies: [2] }), image(2, { dependencies: [1] })]]) {
  assert.throws(() => run(objects)); assert.throws(() => run(objects, { partial: true }));
}
assert.throws(() => run(Array.from({ length: 513 }, (_, id) => ({ id }))), /nodes/);

const animated = run([image(1), image(2, { instance: { textures: ['test.tex'] } })], {
  converted: { width: 50, height: 30, images: [{ width: 1, height: 1, data: Buffer.from([1, 2, 3, 4]) },
    { width: 1, height: 1, data: Buffer.from([5, 6, 7, 8]) }],
  frames: [{ image: 1, duration: .25 }, { image: 0, duration: .5 }, { image: 1, duration: .75 }] }
});
assert.equal(animated.reads.length, 1); assert.equal(animated.conversions.length, 1);
assert.equal(animated.manifest.assets.length, 2); assert.equal(animated.payload.length, 2);
assert.deepEqual(animated.manifest.assets.map(a => [a.name, a.offset, a.length]),
  [['materials/test.tex#0', 0, 4], ['materials/test.tex#1', 4, 4]]);
assert.equal(animated.manifest.scene.layers[0].asset, 1);
assert.deepEqual(animated.manifest.scene.layers[0].frames,
  [{ asset: 1, duration: .25 }, { asset: 0, duration: .5 }, { asset: 1, duration: .75 }]);
assert.equal(animated.manifest.scene.layers[1].animationRate, 1);
const singleFrame = run([image(1), image(2)], { converted: { width: 1, height: 1,
  images: [{ width: 1, height: 1, data: Buffer.alloc(4) }], frames: [{ image: 0, duration: .75 }] } });
for (const layer of singleFrame.manifest.scene.layers) {
  assert.deepEqual(layer.frames, [{ asset: 0, duration: .75 }]);
  assert.equal(layer.animationRate, 1);
}
assert.equal(singleFrame.conversions.length, 1);
assert.equal(actual.manifest.scene.layers[0].frames, undefined);
assert.equal(actual.manifest.scene.layers[0].animationRate, undefined);

for (const files of [{ model: { puppet: true } }, { model: { passthrough: true } },
  { model: { rendertarget: true } }, { material: { passes: [] } },
  { material: { passes: [{ shader: 'unknown' }] } },
  { material: { passes: [{ shader: 'genericimage', blending: 'unknown' }] } }]) {
  assert.throws(() => run([image(1)], { files }));
  const partial = run([image(1, { name: 'Puppet layer' })], { files, partial: true });
  assert.equal(partial.manifest.scene.layers.length, 0);
  assert.equal(partial.manifest.assets.length, 0); assert.equal(partial.payload.length, 0);
  assert(partial.warnings.some(w => /^Omitted layer 1 Puppet layer: /.test(w)));
}
// A failure after conversion must roll back payload and cache so later layers can use it.
const rollback = run([image(1, { size: [0, 10] }), image(2)], { partial: true });
assert.equal(rollback.conversions.length, 2); assert.equal(rollback.manifest.assets.length, 1);
assert.equal(rollback.payload.length, 1); assert.equal(rollback.manifest.scene.layers[0].node, 1);
const dense = run(Array.from({ length: 256 }, (_, id) => image(id)), { textureResolution: 'compact' });
assert.equal(dense.manifest.scene.layers.length, 256);
assert.equal(dense.manifest.version, 86);
assert.deepEqual(dense.caps, [{ maxWidth: 256, maxHeight: 256 }]);
assert.equal(dense.manifest.scene.layers[255].width, 200);
assert.deepEqual(dense.warnings, []);
for (const count of [257, 512]) {
  const expanded = run(Array.from({ length: count }, (_, id) => image(id)));
  assert.equal(expanded.manifest.version, 92);
  assert.equal(expanded.manifest.scene.layers.length, count);
  assert.equal(expanded.manifest.scene.layers[count - 1].node, count - 1);
}
assert.throws(() => run(Array.from({ length: 513 }, (_, id) => image(id))), /nodes/);
assert.throws(() => run([image(1)], { converted: { width: 1, height: 1,
  images: Array.from({ length: 1025 }, () => ({ width: 1, height: 1, data: Buffer.alloc(4) })), frames: [] } }), /assets/);
assert.equal(run([image(1)], { converted: { width: 1, height: 1,
  images: Array.from({ length: 247 }, () => ({ width: 1, height: 1, data: Buffer.alloc(4) })), frames: [] } }).manifest.assets.length, 247);
assert.throws(() => run([image(1)], { initialPayload: Buffer.alloc(32 * 1024 * 1024) }), /budget/);
assert.throws(() => run([image(1)], { converted: { width: 1, height: 1,
  images: [{ width: 1, height: 1, data: Buffer.alloc(4) }], frames: [{ image: 2, duration: 1 }] } }), /frame/);

for (const [blend, expected] of Object.entries({ normal: 'copy', translucent: 'source-over', additive: 'lighter',
  multiply: 'multiply', screen: 'screen', 'source-in': 'source-in', 'destination-in': 'destination-in', 'destination-out': 'destination-out' })) {
  const result = run([image(1)], { files: { material: { passes: [{ shader: 'genericimage', textures: ['test'], blending: blend }] } } });
  assert.equal(result.manifest.scene.layers[0].blend, expected);
}
const effects = run([image(1, { angles: [1, 0, .5], parallaxDepth: '-.25 0', alpha: { value: .75, script: 'ignored' },
  instance: { usertextures: ['x'] }, effects: [
    { file: 'effects/spin/effect.json', passes: [{ constantshadervalues: { speed: 4, size: .2 } }] },
    { file: 'effects/pulse/effect.json', passes: [{ constantshadervalues: { amount: .3, tintlow: [0,0,0] } }] },
    { file: 'unknown' }, { file: 'hidden', visible: false }] }),
  { id: 2, particle: 'x' }, { id: 3, text: 'text' }, { id: 4, sound: 'x' }, { id: 5, model: 'x' }, { id: 6 }], {
  general: { cameraparallax: true }, files: { material: { passes: [{ shader: 'genericimage', textures: ['test'],
    combos: { SPRITESHEET: 1, UNKNOWN: 2, ZERO: 0 } }] } }
});
assert.deepEqual(effects.manifest.scene.layers[0].effects.map(e => e.type), ['spin', 'pulse']);
assert.equal(effects.manifest.scene.layers[0].effects[0].speed, 4);
assert.equal(effects.manifest.scene.layers[0].effects[0].masksize, .2);
assert.equal(effects.manifest.scene.layers[0].effects[1].amount, .3);
assert.equal(effects.manifest.version, 24);
assert.deepEqual(effects.manifest.scene.parallax, { amount: .5, delay: .1, influence: .5 });
assert.deepEqual(effects.manifest.scene.nodes[0].parallaxDepth, [-.25, 0]);
for (const fragment of ['out-of-plane', 'User textures', 'UNKNOWN', 'Unknown effect']) {
  if (fragment === 'Unknown effect') assert(effects.warnings.some(w => w.includes('Unsupported effect omitted: unknown')));
  else assert(effects.warnings.some(w => w.includes(fragment)), fragment);
}
assert.equal(effects.warnings.filter(w => w.startsWith('Unsupported object')).length, 4);
assert(!effects.warnings.some(w => w.includes('SPRITESHEET') || w.includes('ZERO')));
const identities=run([image(1,{effects:Array.from({length:33},()=>({file:'effects/pulse/effect.json'}))})]);
assert.deepEqual(identities.manifest.scene.layers[0].effects,[]);
assert(identities.warnings.some(w=>w.includes('Identity white')));
assert.throws(()=>run([image(1,{effects:Array.from({length:25},()=>({file:'effects/pulse/effect.json',passes:[{constantshadervalues:{tintlow:[0,0,0]}}]}))})]),/24 active/);
function opacity(pass) { return { file: 'effects/opacity/effect.json', ...(pass === undefined ? {} : { passes: [pass] }) }; }
const orderedOpacity = run([image(1, { effects: [
  { file: 'effects/spin/effect.json' }, opacity({ constantshadervalues: { alpha: { value: .25 } } }),
  { file: 'effects/pulse/effect.json', passes: [{ constantshadervalues: { tintlow: [0, 0, 0] } }] },
  opacity({ constantshadervalues: { ui_editor_properties_alpha: { value: .75 } } }), opacity(),
  opacity({ constantshadervalues: { alpha: .4, ui_editor_properties_alpha: .8 } })
] })]);
assert.deepEqual(orderedOpacity.manifest.scene.layers[0].effects.map(e => e.type),
  ['spin', 'opacity', 'pulse', 'opacity', 'opacity', 'opacity']);
assert.deepEqual(orderedOpacity.manifest.scene.layers[0].effects.filter(e => e.type === 'opacity'),
  [.25, .75, 1, .4].map(alpha => ({ type: 'opacity', alpha })));
assert.equal(orderedOpacity.manifest.version, 6);
const maskFrames = { width: 20, height: 10, images: [
  { width: 1, height: 1, data: Buffer.from([31, 22, 13, 0]) },
  { width: 1, height: 1, data: Buffer.from([99, 55, 44, 1]) }
], frames: [{ image: 1, duration: .2 }, { image: 0, duration: .4 }] };
const masked = run([image(1, { size: [1, 1], effects: [
  opacity({ textures: [null, { name: 'test' }] }),
  opacity({ textures: [null, 'mask'], combos: { VERSION: 5, MASK: { value: 1 } } }),
  opacity({ textures: [null, 'mask'], combos: { MASK: 1 } }),
  opacity({ textures: [null, '../unsafe'], combos: { MASK: 0 } })
] }), image(2, { effects: [opacity({ textures: [null, 'mask'] })] })], {
  textures: { 'materials/test.tex': maskFrames, 'materials/mask.tex': maskFrames }
});
const maskedEffects = masked.manifest.scene.layers[0].effects;
assert.equal(maskedEffects[0].mask, 3);
assert.deepEqual(maskedEffects[0].maskFrames, [{ asset: 3, duration: .2 }, { asset: 2, duration: .4 }]);
assert.equal(maskedEffects[0].maskAnimationRate, 1);
assert.equal(maskedEffects[1].mask, 5);
assert.deepEqual(maskedEffects[1].maskFrames, [{ asset: 5, duration: .2 }, { asset: 4, duration: .4 }]);
assert.equal(maskedEffects[2].mask, 5);
assert.deepEqual(maskedEffects[3], { type: 'opacity', alpha: 1 });
assert.equal(masked.manifest.scene.layers[1].effects[0].mask, 5);
assert.deepEqual(masked.conversions, ['materials/test.tex', 'materials/test.tex', 'materials/mask.tex']);
assert(masked.caps[0].maxWidth < 320);
assert.deepEqual(masked.caps.slice(1), [{}, {}]);
assert.equal(masked.manifest.assets[0].role, undefined);
assert.equal(masked.manifest.assets[2].name, 'effectmask/materials/test.tex#0');
assert(masked.manifest.assets.slice(2).every(a => a.role === 'data'));
assert.deepEqual(masked.payload[2], Buffer.from([31, 22, 13, 0]));
assert.equal(masked.warnings.filter(w => w.includes('MASK inferred')).length, 1);
const staticMask = run([image(1, { effects: [opacity({ textures: [null, 'mask'], combos: { MASK: 1 } })] })]);
assert.deepEqual(staticMask.manifest.scene.layers[0].effects, [{ type: 'opacity', alpha: 1, mask: 1 }]);
assert(!staticMask.warnings.length);
for (const unsupported of [opacity({ combos: { AUDIO: 1 }, textures: [null, 'missing'] }),
  { file: 'effects/opacity/effect.json', passes: [{}, {}] }, opacity({ combos: { MASK: 2 } }),
  opacity({ textures: ['source-override', 'missing'] })]) {
  const omitted = run([image(1, { effects: [unsupported] })]);
  assert.deepEqual(omitted.manifest.scene.layers[0].effects, []);
  assert.equal(omitted.manifest.version, 2);
  assert(omitted.warnings.some(w => w.includes('opacity') && w.includes('omitted')));
  assert.equal(omitted.reads.length, 1);
}
assert.equal(run([image(1, { effects: [opacity({ combos: { OTHER: 0 } })] })]).manifest.version, 6);
const mappedUserOpacity = run([image(1, { effects: [opacity({ constantshadervalues: { alpha: { user: 'fade', value: .5 } } })] })]);
assert(!mappedUserOpacity.warnings.some(s => s.includes('initial values')));
assert.equal(require('../tools/we_effect_bindings.cjs').lookup(mappedUserOpacity.manifest.scene.layers[0].effects[0]).setting.user, 'fade');
for (const badMask of [undefined, 'missing', '../unsafe', '_rt_mask']) {
  const bad = image(1, { effects: [opacity({ combos: { MASK: 1 }, textures: [null, badMask] })] });
  let captured;
  assert.throws(() => run([bad], { missing: ['materials/missing.tex'], capture: state => { captured = state; } }));
  assert.equal(captured.manifest.assets.length, 0); assert.equal(captured.payload.length, 0);
  assert.equal(captured.manifest.version, 2);
  const recovered = run([bad, image(2)], { partial: true, missing: ['materials/missing.tex'] });
  assert.equal(recovered.manifest.scene.layers.length, 1);
  assert.equal(recovered.manifest.scene.layers[0].node, 1);
  assert.equal(recovered.manifest.scene.layers[0].asset, 0);
  assert.equal(recovered.manifest.assets.length, 1); assert.equal(recovered.payload.length, 1);
  assert.equal(recovered.conversions.filter(n => n === 'materials/test.tex').length, 2);
  assert.equal(recovered.manifest.version, 2);
}
// A second mask failure removes every cache entry introduced by this layer.
const secondMaskRecovery = run([
  image(1, { effects: [opacity({ textures: [null, 'mask'], combos: { MASK: 1 } }),
    opacity({ textures: [null, 'missing'], combos: { MASK: 1 } })] }),
  image(2, { effects: [opacity({ textures: [null, 'mask'], combos: { MASK: 1 } })] })
], { partial: true, missing: ['materials/missing.tex'] });
assert.deepEqual(secondMaskRecovery.conversions, ['materials/test.tex', 'materials/mask.tex', 'materials/test.tex', 'materials/mask.tex']);
assert.deepEqual(secondMaskRecovery.manifest.scene.layers[0].effects, [{ type: 'opacity', alpha: 1, mask: 1 }]);
assert.equal(secondMaskRecovery.manifest.assets.length, 2); assert.equal(secondMaskRecovery.payload.length, 2);
assert.equal(secondMaskRecovery.manifest.version, 6);
// A previously committed color and mask cache survives failure in a later layer.
const preserved = run([
  image(1, { effects: [opacity({ textures: [null, 'mask'], combos: { MASK: 1 } })] }),
  image(2, { effects: [opacity({ textures: [null, 'mask'], combos: { MASK: 1 } }),
    opacity({ textures: [null, 'missing'], combos: { MASK: 1 } })] }),
  image(3, { effects: [opacity({ textures: [null, 'mask'], combos: { MASK: 1 } })] })
], { partial: true, missing: ['materials/missing.tex'] });
assert.deepEqual(preserved.conversions, ['materials/test.tex', 'materials/mask.tex']);
assert.equal(preserved.manifest.scene.layers.length, 2);
assert.equal(preserved.manifest.assets.length, 2); assert.equal(preserved.payload.length, 2);
assert.equal(preserved.manifest.scene.layers[1].effects[0].mask, 1);
function wave(pass) { return { file: 'effects/waterwaves/effect.json', ...(pass === undefined ? {} : { passes: [pass] }) }; }
const waveDefaults = { type: 'waterwaves', speed: 5, scale: 200, exponent: 1, strength: .1, direction: 0,
  speed2: 3, scale2: 66, offset2: 0, exponent2: 1, direction2: 0, dualWaves: false, perspective: false,
  points: [[0, 0], [1, 0], [1, 1], [0, 1]], timeOffsetUvScale: [1, 1] };
const waves = run([image(1, { effects: [opacity(), wave(), { file: 'effects/spin/effect.json' }, wave({
  combos: { VERSION: 4, DUALWAVES: { value: 1 }, PERSPECTIVE: 1 }, constantshadervalues: {
    speed: { value: 8, user: 'speed' }, ui_editor_properties_scale: { value: 90 },
    ui_editor_properties_direction2: 42, point0: { value: '.1 .2' },
    ui_editor_properties_point2: [.8, .9], dual_waves: 0
  } })] })]);
assert.equal(waves.manifest.version, 7);
assert.deepEqual(waves.manifest.scene.layers[0].effects.map(e => e.type), ['opacity', 'waterwaves', 'spin', 'waterwaves']);
assert.deepEqual(waves.manifest.scene.layers[0].effects[1], waveDefaults);
assert.deepEqual(waves.manifest.scene.layers[0].effects[3], { ...waveDefaults, speed: 8, scale: 90,
  direction2: 42, dualWaves: true, perspective: true, points: [[.1, .2], [1, 0], [.8, .9], [0, 1]] });
assert(waves.warnings.some(w => w.includes('initial values')));
for (const constants of [{ dual_waves: 1, perspective: 1 }, { dualwaves: 1, ui_editor_properties_perspective: 1 },
  { ui_editor_properties_dual_waves: { value: 1 }, perspective: { value: 1 } }]) {
  const result = run([image(1, { effects: [wave({ constantshadervalues: constants })] })]);
  assert(result.manifest.scene.layers[0].effects[0].dualWaves);
  assert(result.manifest.scene.layers[0].effects[0].perspective);
  assert.equal(result.manifest.version, 7);
}
const scalarWaves = run([image(1, { effects: [
  wave({ constantshadervalues: { perspective: 0 } }),
  wave({ constantshadervalues: { perspective: { value: -.05 }, ui_editor_properties_perspective: 1 } }),
  wave({ constantshadervalues: { ui_editor_properties_perspective: .034 } }),
  wave({ combos: { PERSPECTIVE: 0 }, constantshadervalues: { perspective: 1 } }),
] })]);
assert.equal(scalarWaves.manifest.version, 109);
assert.deepEqual(scalarWaves.manifest.scene.layers[0].effects, [
  waveDefaults,
  { ...waveDefaults, perspective: true, perspectiveAmount: -.05 },
  { ...waveDefaults, perspectiveAmount: .034 },
  { ...waveDefaults, perspectiveAmount: 1 },
]);
for (const property of ['perspective', 'ui_editor_properties_perspective']) {
  const material = 'materials/effects/waterwaves.json';
  const shader = 'effects/waterwaves';
  const sources = {
    'effects/waterwaves/effect.json': JSON.stringify({ passes: [{ material }] }),
    [material]: JSON.stringify({ passes: [{ shader, blending: 'normal', depthtest: 'disabled', depthwrite: 'disabled' }] }),
    ['shaders/' + shader + '.vert']: 'void main() {}',
    ['shaders/' + shader + '.frag']: 'uniform float g_Perspective; // ' + JSON.stringify({ material: property }),
  };
  const result = run([image(1, { effects: [wave({ constantshadervalues: { [property]: 1 } }),
    wave({ combos: { PERSPECTIVE: 1 }, constantshadervalues: { [property]: 1 } })] })], { sources });
  assert.equal(result.manifest.version, 109);
  assert.deepEqual(result.manifest.scene.layers[0].effects, [
    { ...waveDefaults, perspectiveAmount: 1 },
    { ...waveDefaults, perspective: true, perspectiveAmount: 1 },
  ]);
}
for (const unsupported of [wave({ combos: { MASK: 2 } }), wave({ combos: { TIMEOFFSET: false } }),
  wave({ combos: { DUALWAVES: 'bad' } }), wave({ combos: { PERSPECTIVE: null } }),
  wave({ constantshadervalues: { perspective: 1e9 + 1 } }),
  wave({ constantshadervalues: { perspective: Infinity } }),
  wave({ constantshadervalues: { perspective: null } }),
  wave({ constantshadervalues: { dual_waves: 3 } }), wave({ combos: { AUDIO: 1 } }),
  wave({ textures: ['override', 'missing'] }), { file: 'effects/waterwaves/effect.json', passes: [{}, {}] }]) {
  const result = run([image(1, { effects: [opacity(), unsupported] })]);
  assert.deepEqual(result.manifest.scene.layers[0].effects, [{ type: 'opacity', alpha: 1 }]);
  assert.equal(result.manifest.version, 6); assert.equal(result.reads.length, 1);
  assert(result.warnings.some(w => w.includes('omitted')));
}
const staticParsed = (width, height, storageWidth, storageHeight) => ({ width, height,
  surfaces: [{ width: storageWidth, height: storageHeight }] });
const waveTextures = { parsed: {
  'materials/test.tex': staticParsed(3, 2, 4, 4),
  'materials/mask.tex': staticParsed(2, 1, 4, 4),
  'materials/phase.tex': staticParsed(1, 3, 4, 4),
  'materials/util/black.tex': staticParsed(1, 1, 1, 1)
}, convert(tex) { const width = tex.width || 1, height = tex.height || 1;
  return { width, height, images: [{ width, height, data: Buffer.alloc(width * height * 4) }], frames: [] }; } };
const phaseResult = run([image(1, { effects: [
  wave({ textures: [null, 'mask', 'phase'], combos: { MASK: 1, TIMEOFFSET: 1 } }),
  wave({ textures: [null, null, 'phase'], combos: { MASK: 0, TIMEOFFSET: 1 } }),
  wave({ textures: [null, '../ignored', '../ignored'], combos: { MASK: 0, TIMEOFFSET: 0, OTHER: 0 } }),
  wave({ combos: { TIMEOFFSET: 1 } })
] }), image(2, { effects: [wave({ textures: [null, 'mask', 'phase'] }), wave({ textures: [null, 'mask', 'phase'] })] })], waveTextures);
const phaseEffects = phaseResult.manifest.scene.layers[0].effects;
assert.deepEqual(phaseEffects[0], { ...waveDefaults, mask: 1, timeOffset: 2, timeOffsetUvScale: [.5, .25] });
assert.deepEqual(phaseEffects[1], { ...waveDefaults, timeOffset: 2, timeOffsetUvScale: [.25, .75] });
assert.deepEqual(phaseEffects[2], waveDefaults);
assert.equal(phaseEffects[3].timeOffset, 3);
assert.deepEqual(phaseResult.manifest.assets.map(a => [a.name, a.width, a.height, a.role]), [
  ['materials/test.tex#0', 3, 2, undefined], ['effectmask/materials/mask.tex#0', 2, 1, 'data'],
  ['effectphase/materials/phase.tex#0', 4, 4, 'data'], ['effectphase/materials/util/black.tex#0', 1, 1, 'data']
]);
assert.deepEqual(phaseResult.requests.map(t => [t.width, t.height]), [[3, 2], [2, 1], [4, 4], [1, 1]]);
assert.equal(phaseResult.warnings.filter(w => w.includes('MASK inferred')).length, 1);
assert.equal(phaseResult.warnings.filter(w => w.includes('TIMEOFFSET inferred')).length, 1);
// The same file has independent color, cropped mask, and full-storage phase caches.
const sameFile = run([image(1, { effects: [wave({ textures: [null, 'test', 'test'], combos: { MASK: 1, TIMEOFFSET: 1 } })] }),
  image(2, { effects: [wave({ textures: [null, 'test', 'test'], combos: { MASK: 1, TIMEOFFSET: 1 } })] })], waveTextures);
assert.equal(sameFile.manifest.assets.length, 3); assert.equal(sameFile.conversions.length, 3);
assert.deepEqual(sameFile.requests.map(t => [t.width, t.height]), [[3, 2], [3, 2], [4, 4]]);
// Opacity crops its mask. Tint uses the same texture's full storage surface.
{
  const verifyGraph = tint.verifyGraph;
  tint.verifyGraph = () => ({ maskReplacesOpacity: false });
  try {
    const maskPass = { textures: [null, 'mask'], combos: { MASK: 1 } };
    const result = run([image(1, { effects: [opacity(maskPass), { file: tint.file, passes: [maskPass] }] })], waveTextures);
    const effects = result.manifest.scene.layers[0].effects;
    assert.deepEqual(effects.map(effect => [effect.type, effect.mask]), [['opacity', 1], ['tint', 2]]);
    const masks = effects.map(effect => result.manifest.assets[effect.mask]);
    assert.notEqual(masks[0].name, masks[1].name);
    assert.deepEqual(masks.map(asset => [asset.width, asset.height, asset.role]), [[2, 1, 'data'], [4, 4, 'data']]);
    assert.deepEqual(result.conversions, ['materials/test.tex', 'materials/mask.tex', 'materials/mask.tex']);
  } finally {
    tint.verifyGraph = verifyGraph;
  }
}
for (const slot of [1, 2]) for (const badName of ['missing', '../unsafe', '_rt_mask', {}, 42]) {
  const textures = [null]; textures[slot] = badName;
  const bad = image(1, { effects: [wave({ textures, combos: { [slot === 1 ? 'MASK' : 'TIMEOFFSET']: 1 } })] });
  let captured;
  assert.throws(() => run([bad], { ...waveTextures, missing: ['materials/missing.tex'], capture: state => { captured = state; } }));
  assert.equal(captured.manifest.assets.length, 0); assert.equal(captured.payload.length, 0);
  assert.equal(captured.manifest.version, 2);
  const recovered = run([bad, image(2)], { ...waveTextures, partial: true, missing: ['materials/missing.tex'] });
  assert.equal(recovered.manifest.scene.layers.length, 1); assert.equal(recovered.manifest.scene.layers[0].node, 1);
  assert.equal(recovered.manifest.assets.length, 1); assert.equal(recovered.manifest.version, 2);
}
for (const phaseMetadata of [{ frames: [{ frameNumber: 0, duration: 1 }] },
  { surfaces: [{ width: 4, height: 4 }, { width: 4, height: 4 }] }]) {
  const result = run([image(1, { effects: [opacity({ textures: [null, 'prior'], combos: { MASK: 1 } }),
    wave({ textures: [null, 'mask', 'phase'], combos: { MASK: 1, TIMEOFFSET: 1 } })] }),
    image(2, { effects: [opacity({ textures: [null, 'mask'], combos: { MASK: 1 } })] })], {
    ...waveTextures, parsed: { ...waveTextures.parsed, 'materials/phase.tex': {
      ...waveTextures.parsed['materials/phase.tex'], ...phaseMetadata } }
  });
  assert.deepEqual(result.manifest.scene.layers[0].effects, [{ type: 'opacity', alpha: 1, mask: 1 }]);
  assert.equal(result.manifest.version, 6); assert.equal(result.manifest.assets.length, 3);
  assert.equal(result.conversions.filter(name => name === 'materials/test.tex').length, 1);
  assert.equal(result.conversions.filter(name => name === 'materials/mask.tex').length, 2);
  assert(result.warnings.some(w => w.includes('phase maps') && w.includes('omitted')));
}
const animatedCombined = run([image(1, { effects: [opacity({ textures: [null, 'prior'], combos: { MASK: 1 } }),
  wave({ textures: [null, 'mask', 'phase'], combos: { MASK: 1, TIMEOFFSET: 1 } }),
  wave({ textures: [null, 'mask'], combos: { MASK: 1 } })] })], { textures: { 'materials/mask.tex': maskFrames } });
assert.deepEqual(animatedCombined.manifest.scene.layers[0].effects.map(e => e.type), ['opacity', 'waterwaves']);
assert.equal(animatedCombined.manifest.scene.layers[0].effects[1].maskAnimationRate, 1);
assert.equal(animatedCombined.manifest.assets.length, 4);
assert.equal(animatedCombined.reads.filter(n => n === 'materials/mask.tex').length, 2);
assert(!animatedCombined.reads.includes('materials/phase.tex'));
assert(animatedCombined.warnings.some(w => w.includes('Animated waterwaves masks') && w.includes('omitted')));
function shake(pass) { return { file: 'effects/shake/effect.json', ...(pass === undefined ? {} : { passes: [pass] }) }; }
const shakeTextures = { ...waveTextures, parsed: { ...waveTextures.parsed,
  'materials/flow.tex': staticParsed(2, 1, 4, 4), 'materials/util/noflow.tex': staticParsed(1, 1, 1, 1) } };
const shakeDefaults = { type: 'shake', speed: 1, strength: .1, friction: [1, 1], bounds: [0, 1],
  noise: false, direction: 0, flowUvScale: [1, 1], maskUvScale: [1, 1], flow: 1 };
const shakeDefaultResult = run([image(1, { effects: [shake()] })], shakeTextures);
assert.equal(shakeDefaultResult.manifest.version, 8);
assert.deepEqual(shakeDefaultResult.manifest.scene.layers[0].effects, [shakeDefaults]);
assert.deepEqual(shakeDefaultResult.reads, ['materials/test.tex', 'materials/util/noflow.tex']);
assert.deepEqual(shakeDefaultResult.warnings, []);
const reverseShake = run([image(1, { effects: [shake({ constantshadervalues: { bounds: '1 0' } })] })], shakeTextures);
assert.deepEqual(reverseShake.manifest.scene.layers[0].effects, [{ ...shakeDefaults, bounds: [1, 0] }]);
for (const bounds of ['1 1', '0.0000000000000000001 0'])
  assert.throws(() => run([image(1, { effects: [shake({ constantshadervalues: { bounds } })] })], shakeTextures),
    /Shake parameters exceed/);
const shakeMaps = run([image(1, { effects: [opacity(), shake({ textures: [null, 'flow', 'phase', 'mask'],
  combos: { MASK: 1, TIMEOFFSET: 1, NOISE: { value: 1 }, DIRECTION: '2', AUDIOPROCESSING: 0 },
  constantshadervalues: { speed: { value: 2, user: 'speed' }, ui_editor_properties_strength: .3,
    friction: '.5 3', ui_editor_properties_bounds: [.1, .9] } }), wave(), shake({ textures: [null, 'flow', 'phase', 'mask'] })] }),
  image(2, { effects: [shake({ textures: [null, 'flow', 'phase', 'mask'] })] })], shakeTextures);
assert.equal(shakeMaps.manifest.version, 8);
assert.deepEqual(shakeMaps.manifest.scene.layers[0].effects.map(e => e.type), ['opacity', 'shake', 'waterwaves', 'shake']);
assert.deepEqual(shakeMaps.manifest.scene.layers[0].effects[1], { ...shakeDefaults, speed: 2, strength: .3,
  friction: [.5, 3], bounds: [.1, .9], noise: true, direction: 2,
  flowUvScale: [.5, .25], maskUvScale: [.5, .25], timeOffset: 2, mask: 3 });
assert.deepEqual(shakeMaps.manifest.assets.slice(1).map(a => [a.name, a.width, a.height, a.role]), [
  ['effectmap/materials/flow.tex#0', 4, 4, 'data'], ['effectmap/materials/phase.tex#0', 4, 4, 'data'],
  ['effectmap/materials/mask.tex#0', 4, 4, 'data'] ]);
assert(shakeMaps.warnings.some(w => w.includes('initial values')));
assert.equal(shakeMaps.warnings.filter(w => w.includes('Shake MASK inferred')).length, 1);
assert.equal(shakeMaps.warnings.filter(w => w.includes('Shake TIMEOFFSET inferred')).length, 1);
assert.deepEqual(shakeMaps.conversions, ['materials/test.tex', 'materials/flow.tex', 'materials/phase.tex', 'materials/mask.tex']);
const sharedShake = run([image(1, { effects: [opacity({ combos: { MASK: 1 }, textures: [null, 'test'] }),
  shake({ combos: { MASK: 1, TIMEOFFSET: 1 }, textures: [null, 'test', 'test', 'test'] })] })], shakeTextures);
assert.equal(sharedShake.manifest.assets.length, 3);
assert.deepEqual(sharedShake.requests.map(t => [t.width, t.height]), [[3, 2], [3, 2], [4, 4]]);
const sharedEffect = sharedShake.manifest.scene.layers[0].effects[1];
assert.equal(sharedEffect.flow, 2); assert.equal(sharedEffect.mask, 2); assert.equal(sharedEffect.timeOffset, 2);
assert.deepEqual(sharedEffect.flowUvScale, [.75, .5]); assert.deepEqual(sharedEffect.maskUvScale, [.75, .5]);
const shakeDisabled = run([image(1, { effects: [shake({ textures: [null, 'flow', '../ignored', '../ignored'],
  combos: { MASK: 0, TIMEOFFSET: 0, OTHER: 0 }, constantshadervalues: { ui_editor_properties_noise: 1, ui_editor_properties_direction: 1 } })] })], shakeTextures);
assert.deepEqual(shakeDisabled.manifest.scene.layers[0].effects, [{ ...shakeDefaults, flowUvScale: [.5, .25], noise: true, direction: 1 }]);
for (const badPass of [{ combos: { AUDIOPROCESSING: 1 } }, { combos: { DIRECTION: 3 } }, { combos: { NOISE: false } },
  { combos: { TIMEOFFSET: 2 } }, { combos: { MASK: 'bad' } }, { combos: { EXTRA: 1 } }, { textures: ['override'] },
  { constantshadervalues: { audio_response: 2 } }, { constantshadervalues: { direction: -.1 } }]) {
  const omitted = run([image(1, { effects: [opacity(), shake(badPass)] })], shakeTextures);
  assert.deepEqual(omitted.manifest.scene.layers[0].effects, [{ type: 'opacity', alpha: 1 }]);
  assert.equal(omitted.manifest.version, 6); assert.equal(omitted.reads.length, 1);
  assert(omitted.warnings.some(w => w.includes('shake') && w.includes('omitted')));
}
assert.equal(run([image(1, { effects: [{ file: 'effects/shake/effect.json', passes: [{}, {}] }] })], shakeTextures).reads.length, 1);
for (const slot of [1, 2, 3]) for (const badName of ['missing', '../unsafe', '_rt_mask', {}, 42]) {
  const textures = [null, 'flow']; textures[slot] = badName;
  const bad = image(1, { effects: [shake({ textures, combos: { TIMEOFFSET: slot === 2 ? 1 : 0, MASK: slot === 3 ? 1 : 0 } })] });
  let captured;
  assert.throws(() => run([bad], { ...shakeTextures, missing: ['materials/missing.tex'], capture: state => { captured = state; } }));
  assert.equal(captured.manifest.assets.length, 0); assert.equal(captured.payload.length, 0); assert.equal(captured.manifest.version, 2);
  const recovered = run([bad, image(2)], { ...shakeTextures, missing: ['materials/missing.tex'], partial: true });
  assert.equal(recovered.manifest.scene.layers.length, 1); assert.equal(recovered.manifest.scene.layers[0].node, 1);
  assert.equal(recovered.manifest.assets.length, 1); assert.equal(recovered.manifest.version, 2);
}
for (const slot of [1, 2, 3]) {
  const names = [null, 'flow', 'phase', 'mask'];
  const animatedName = 'materials/' + names[slot] + '.tex';
  const result = run([image(1, { effects: [opacity({ combos: { MASK: 1 }, textures: [null, 'prior'] }),
    shake({ textures: names, combos: { MASK: 1, TIMEOFFSET: 1 } })] }), image(2)], {
    ...shakeTextures, parsed: { ...shakeTextures.parsed,
      [animatedName]: { ...shakeTextures.parsed[animatedName], frames: [{ frameNumber: 0, duration: 1 }] } }
  });
  assert.deepEqual(result.manifest.scene.layers[0].effects, [{ type: 'opacity', alpha: 1, mask: 1 }]);
  assert.equal(result.manifest.version, 6); assert.equal(result.manifest.assets.length, 2);
  assert(result.warnings.some(w => w.includes('shake data maps') && w.includes('omitted')));
}
const committedShakeMap = run([image(1, { effects: [shake({ textures: [null, 'flow'] })] }),
  image(2, { effects: [shake({ textures: [null, 'flow', 'phase'], combos: { TIMEOFFSET: 1 } })] }),
  image(3, { effects: [shake({ textures: [null, 'flow'] })] })], {
  ...shakeTextures, parsed: { ...shakeTextures.parsed, 'materials/phase.tex': { frames: [{ frameNumber: 0, duration: 1 }] } }
});
assert.equal(committedShakeMap.manifest.assets.length, 2);
assert.deepEqual(committedShakeMap.conversions, ['materials/test.tex', 'materials/flow.tex']);
assert.equal(committedShakeMap.manifest.scene.layers[2].effects[0].flow, 1);
const defaultPhase = run([image(1, { effects: [shake({ combos: { TIMEOFFSET: 1 } })] })], shakeTextures);
assert.equal(defaultPhase.manifest.scene.layers[0].effects[0].timeOffset, 2);
assert.deepEqual(defaultPhase.reads, ['materials/test.tex', 'materials/util/noflow.tex', 'materials/util/black.tex']);
const multiFlow = run([image(1, { effects: [shake({ textures: [null, 'flow'] })] })], {
  ...shakeTextures, parsed: { ...shakeTextures.parsed, 'materials/flow.tex': {
    ...shakeTextures.parsed['materials/flow.tex'], surfaces: [{ width: 4, height: 4 }, { width: 4, height: 4 }] } }
});
assert.deepEqual(multiFlow.manifest.scene.layers[0].effects, []); assert.equal(multiFlow.manifest.assets.length, 1);
assert.equal(multiFlow.manifest.version, 2);
for (const constants of [{ friction: [-1, 1] }, { friction: [17, 1] }, { friction: [1] },
  { bounds: [1, 1] }, { bounds: [0, 1e-19] }, { speed: 1e10 }, { strength: 1e10 }]) {
  const bad = image(1, { effects: [shake({ constantshadervalues: constants })] });
  assert.throws(() => run([bad], shakeTextures), /Shake parameters/);
  const result = run([bad, image(2)], { ...shakeTextures, partial: true });
  assert.equal(result.manifest.scene.layers.length, 1); assert.equal(result.manifest.assets.length, 1);
  assert.equal(result.manifest.version, 2);
}
// Resolution policy changes conversion requests without altering scene coordinates or references.
assert.throws(() => run([image(1)], { textureResolution: 'invalid' }), /textureResolution/);
assert.deepEqual(actual.caps, [{}]);
const policyObjects = [image(1, { size: [1, 1], effects: [
  opacity({ combos: { MASK: 1 }, textures: [null, 'test'] }),
  shake({ combos: { MASK: 1, TIMEOFFSET: 1 }, textures: [null, 'flow', 'phase', 'mask'] })
] }), image(2)];
for (const animatedColor of [false, true]) {
  const policyOptions = { ...shakeTextures, ...(animatedColor ? {
    parsed: { ...shakeTextures.parsed, 'materials/test.tex': {
      ...shakeTextures.parsed['materials/test.tex'], frames: [{ frameNumber: 0, duration: 1 }] } }
  } : {}) };
  const cpuPolicy = run(policyObjects, policyOptions);
  const explicitCpu = run(policyObjects, { ...policyOptions, textureResolution: 'cpu' });
  const originalPolicy = run(policyObjects, { ...policyOptions, textureResolution: 'original' });
  const compactPolicy = run(policyObjects, { ...policyOptions, textureResolution: 'compact' });
  assert.deepEqual(explicitCpu, cpuPolicy);
  assert.equal(originalPolicy.conversions.length, 5); // Separate caches for color/mask/flow/phase.
  assert(originalPolicy.caps.every(cap => Object.keys(cap).length === 1 && cap.preserveResolution === true));
  assert.deepEqual(originalPolicy.requests, cpuPolicy.requests); // Full map storage, logical mask crops.
  assert.deepEqual(originalPolicy.manifest, cpuPolicy.manifest);
  assert.deepEqual(originalPolicy.reads, cpuPolicy.reads);
  assert.deepEqual(cpuPolicy.caps.slice(1), [{}, {}, {}, {}]);
  assert.deepEqual(compactPolicy.caps.slice(1), cpuPolicy.caps.slice(1));
  if (animatedColor) {
    assert(cpuPolicy.caps[0].maxWidth < 320);
    assert.deepEqual(compactPolicy.caps[0], cpuPolicy.caps[0]);
  } else {
    assert.deepEqual(cpuPolicy.caps[0], {});
    assert.deepEqual(compactPolicy.caps[0], { maxWidth: 256, maxHeight: 256 });
  }
}

const compactObjects = [image(1, { instance: { textures: ['square'] } }),
  image(2, { instance: { textures: [{ name: 'square.tex' }] } }),
  image(3, { instance: { textures: ['wide'] } })];
const compactOptions = {
  parsed: {
    'materials/square.tex': { width: 512, height: 512, surfaces: [{ width: 512, height: 512 }] },
    'materials/wide.tex': { width: 512, height: 256, surfaces: [{ width: 512, height: 256 }] }
  },
  convert(texture, limits) {
    const { width, height } = texture;
    const scale = limits.preserveResolution ? 1 : Math.min(1,
      (limits.maxWidth ?? 512) / width, (limits.maxHeight ?? 512) / height);
    const outputWidth = Math.round(width * scale), outputHeight = Math.round(height * scale);
    return { width, height, images: [{ width: outputWidth, height: outputHeight,
      data: Buffer.alloc(outputWidth * outputHeight * 4) }], frames: [] };
  }
};
const defaultCompact = run(compactObjects, { ...compactOptions, textureResolution: 'compact' });
const payloadBudget = 32 * 1024 * 1024;
const compact = run(compactObjects, { ...compactOptions, textureResolution: 'compact',
  initialPayload: Buffer.alloc(payloadBudget - 4 * (200 * 200 + 200 * 100)) });
assert.deepEqual(compact.conversions, ['materials/square.tex', 'materials/wide.tex']);
assert.deepEqual(defaultCompact.caps, [{ maxWidth: 256, maxHeight: 256 }, { maxWidth: 256, maxHeight: 256 }]);
assert.deepEqual(compact.caps, [{ maxWidth: 200, maxHeight: 200 }, { maxWidth: 200, maxHeight: 200 }]);
assert.equal(compact.payload.reduce((bytes, image) => bytes + image.length, 0), payloadBudget);
assert.equal(compact.manifest.scene.layers[0].asset, compact.manifest.scene.layers[1].asset);
assert(compact.warnings.some(warning => /compact/i.test(warning) && /\b200\b/.test(warning)));
assert(!defaultCompact.warnings.some(warning => /compact/i.test(warning)));
const sharedCompact = run(compactObjects.slice(0, 2), { ...compactOptions, textureResolution: 'compact',
  initialPayload: Buffer.alloc(payloadBudget - 4 * 256 * 256) });
assert.deepEqual(sharedCompact.caps, [{ maxWidth: 256, maxHeight: 256 }]);
assert.deepEqual(sharedCompact.warnings, []);

const compactWithMask = run([{ ...compactObjects[0],
  effects: [opacity({ combos: { MASK: 1 }, textures: [null, 'budget-mask'] })] }, ...compactObjects.slice(1)], {
  ...compactOptions, textureResolution: 'compact',
  initialPayload: Buffer.alloc(payloadBudget - 240000),
  parsed: { ...compactOptions.parsed, 'materials/budget-mask.tex': {
    width: 40, height: 20, surfaces: [{ width: 40, height: 20 }] } }
});
assert.deepEqual(compactWithMask.caps, [{ maxWidth: 186, maxHeight: 186 }, {}, { maxWidth: 186, maxHeight: 186 }]);
assert.equal(compactWithMask.manifest.scene.layers.length, 3);
assert.equal(compactWithMask.manifest.scene.layers[0].effects[0].mask, 1);
assert.deepEqual(compactWithMask.manifest.assets.slice(1, 2).map(({ width, height }) => [width, height]), [[40, 20]]);

assert.throws(() => run([image(1)], { textureResolution: 'original',
  initialPayload: Buffer.alloc(32 * 1024 * 1024) }), /budget/);
// The flat opt-in expands supported material kinds without replacing the
// existing textured solid-layer branch.
const flatOptInKeepsImages = run([image(1)], { flatSolids: true, files: { model: { material: 'material', solidlayer: true } } });
assert.equal(flatOptInKeepsImages.manifest.scene.layers.length, 1);
assert.deepEqual(flatOptInKeepsImages.conversions, ['materials/test.tex']);

const sceneTextureObjects = [
  image(1, { size: [320, 180], alignment: 'bottomleft', instance: {
    textures: ['instance-fallback'], usertextures: ['instanceBackground']
  } }),
  image(2),
  image(3, { instance: { usertextures: [null] } }),
];
const sceneTextureMaterial = {
  shader: 'genericimage4', blending: 'translucent', textures: ['material-fallback'], usertextures: ['background']
};
const sceneTextureOptions = {
  files: {
    model: { material: 'material', width: 640, height: 360 },
    material: { passes: [sceneTextureMaterial] }
  },
  properties: {
    background: { type: 'scenetexture', value: '' },
    instanceBackground: { type: 'scenetexture', value: 'C:/unavailable/saved-image.png' }
  },
};
const sceneTextureLoads = [];
const chosenTextureOptions = {
  ...sceneTextureOptions,
  selectedTextures: new Map([['background', 'material.png'], ['instanceBackground', 'instance.png']]),
  loadSelectedTexture(name, limits) {
    sceneTextureLoads.push({ name, limits });
    const data = Buffer.alloc(4, name === 'background' ? 34 : 56);
    return { width: 8, height: 9, image: { width: 1, height: 1, data }, assetName: 'chosen/' + name };
  },
};
const chosenSceneTextures = run(sceneTextureObjects, chosenTextureOptions);
assert.deepEqual(sceneTextureLoads, ['instanceBackground', 'background'].map(name => ({
  name, limits: { maxWidth: 512, maxHeight: 512 }
})));
assert.deepEqual(chosenSceneTextures.reads, []);
assert.deepEqual(chosenSceneTextures.manifest.assets.map(asset => asset.name),
  ['chosen/instanceBackground', 'chosen/background']);
assert.deepEqual(chosenSceneTextures.manifest.scene.layers.map(layer => [layer.asset, layer.width, layer.height, layer.x, layer.y]),
  [[0, 320, 180, 160, 90], [1, 640, 360, 0, 0], [1, 640, 360, 0, 0]]);
assert.deepEqual(chosenSceneTextures.payload, [Buffer.alloc(4, 56), Buffer.alloc(4, 34)]);
assert.deepEqual(chosenSceneTextures.warnings, []);

const savedSceneTextures = run(sceneTextureObjects, {
  ...sceneTextureOptions,
  loadSelectedTexture() { assert.fail('The saved image path must not be opened'); },
});
assert.deepEqual(savedSceneTextures.reads, ['materials/instance-fallback.tex', 'materials/material-fallback.tex']);
assert.deepEqual(savedSceneTextures.manifest.scene.layers.map(layer => layer.asset), [0, 1, 1]);
assert.equal(savedSceneTextures.warnings.length, 1);
assert.match(savedSceneTextures.warnings[0], /instanceBackground.*saved material raster/);

const spriteSheet = { ...sceneTextureMaterial, combos: { SPRITESHEET: 1 } };
const incompatibleTextureOptions = {
  ...chosenTextureOptions,
  files: { material: { passes: [spriteSheet] } },
  selectedTextures: new Map([['background', 'material.png']]),
  loadSelectedTexture() { assert.fail('An incompatible selector must not load a texture'); },
};
assert.throws(() => run([image(1)], incompatibleTextureOptions), /Scene texture choice requires a static image quad/);
assert.throws(() => run([image(1)], { ...incompatibleTextureOptions, partial: true }),
  /Scene texture "background" has no compatible image layer/);

const savedThumbnails = run([
  image(71, { instance: { textures: ['previous-cover'],
    usertextures: [{ name: '$mediaPreviousThumbnail', type: 'system' }] } }),
  image(72),
  image(73, { instance: { usertextures: [{ name: '$mediaThumbnail', type: 'incorrect' }] } }),
], { files: { material: { passes: [{ shader: 'genericimage4', blending: 'translucent', textures: ['current-cover'],
  usertextures: [{ name: '$mediaThumbnail', type: 'system' }] }] } } });
assert.deepEqual(savedThumbnails.reads, ['materials/previous-cover.tex', 'materials/current-cover.tex']);
assert.deepEqual(savedThumbnails.manifest.scene.layers.map(layer => layer.asset), [0, 1, 1]);
assert.deepEqual(savedThumbnails.manifest.scene.layers.map(layer => layer.mediaArtwork), ['previous', 'current', undefined]);
assert.equal(savedThumbnails.manifest.version, 112);
assert(savedThumbnails.warnings.some(warning => /71.*static raster.*\$mediaPreviousThumbnail/.test(warning)));
assert(savedThumbnails.warnings.some(warning => /72.*static raster.*\$mediaThumbnail/.test(warning)));
assert(savedThumbnails.warnings.includes('User textures are not evaluated.'));

const artworkImage = image(74, { instance: { usertextures: [{ name: '$mediaThumbnail', type: 'system' }] } });
const animatedThumbnail = run([artworkImage], { converted: { width: 1, height: 1,
  images: [{ width: 1, height: 1, data: Buffer.alloc(4) }], frames: [{ image: 0, duration: .75 }] } });
assert.equal(animatedThumbnail.manifest.scene.layers[0].mediaArtwork, undefined);
assert(animatedThumbnail.manifest.version < 112);
assert(animatedThumbnail.warnings.some(warning => /74.*texture sequence.*unsupported on this layer/.test(warning)));

const cover = { width: 1, height: 1, data: Buffer.alloc(4) };
for (const count of [1022, 1023]) {
  const options = { converted: { width: 1, height: 1, images: Array(count).fill(cover), frames: [] } };
  if (count === 1022) assert.equal(run([artworkImage], options).manifest.assets.length, count);
  else assert.throws(() => run([artworkImage], options), /Too many assets for a scene with media artwork/);
  assert.equal(run([image(74)], options).manifest.assets.length, count);
}

console.log('Scene graph, ordering, texture, strict/partial, effects and blend checks passed.');
