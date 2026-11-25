'use strict';
const assert = require('node:assert/strict');
const { collectSceneScripts } = require('../tools/we_scenescript.cjs');
const { safeName } = require('../tools/import_we.cjs');
const { remember, rememberShaderMaterial } = require('../tools/we_effect_bindings.cjs');
function value(v, fallback) { return v === undefined ? fallback : v && typeof v === 'object' && 'value' in v ? v.value : v; }
function number(v, fallback) { const n = Number(value(v, fallback)); assert(Number.isFinite(n)); return n; }
function vector(v, fallback) {
  v = value(v, fallback);
  const a = Array.isArray(v) ? v : typeof v === 'string' ? v.trim().split(/\s+/).map(Number) : fallback;
  assert(a.every(Number.isFinite)); return a;
}
function run(objects, opts = {}) {
  const warnings = [], reads = [];
  const nodes = objects.map(o => {
    const p = vector(o.origin, o.image ? [960, 540, 0] : [0, 0, 0]);
    const s = vector(o.scale, [1, 1, 1]), a = vector(o.angles, [0, 0, 0]);
    return { id: o.id, parent: -1, x: p[0], y: p[1], scaleX: s[0], scaleY: s[1],
      angle: a[2] * 180 / Math.PI, visible: !!value(o.visible, true) };
  });
  const manifest = { version: 2, scene: { width: 1920, height: 1080, nodes, layers: [] } };
  if (opts.prepare) opts.prepare(manifest);
  if (opts.manifestByteLimit !== undefined) manifest.warnings = warnings;
  collectSceneScripts({ objects }, manifest, opts.project || {}, { warn: m => warnings.push(m),
    manifestByteLimit: opts.manifestByteLimit, rawManifestByteLimit: opts.rawManifestByteLimit,
    value, number, vector, safeName, partial: opts.partial, read(name, maxBytes) {
      reads.push({ name, maxBytes });
      const source = opts.files?.[name];
      if (source === undefined) throw Error('Missing referenced source');
      return Buffer.from(source);
    } });
  return { manifest, script: manifest.scene.scripting, warnings, reads };
}
const update = 'export function update(value) { return value; }';
const optionalScript = { id: 1, origin: { value: '0 0 0', script: update } };
const parallaxScript = { id: 1, parallaxDepth: { value: '1 2', script: update } };
const parallax = run([parallaxScript], { prepare(m) {
  m.scene.parallax = { amount: .5, delay: .1, influence: .5 };
  m.scene.nodes[0].parallaxDepth = [1, 2];
} });
assert.equal(parallax.manifest.version, 103);
assert.deepEqual(parallax.script.bindings.map(b => [b.owner, b.property]), [['layer', 'parallaxDepth']]);
assert.deepEqual(parallax.warnings, []);
const inactiveParallax = run([parallaxScript]);
assert.equal(inactiveParallax.script, undefined);
assert.match(inactiveParallax.warnings[0], /Unsupported SceneScript property objects\.1\.parallaxDepth/);
assert.equal(run([optionalScript]).script.isolateCallbackErrors, undefined);
assert.equal(run([optionalScript], { partial: true }).script.isolateCallbackErrors, true);
const soundLayers = run([
  { id: 1, name: 'ambient', sound: ['sounds/storm.mp3'], volume: { value: .3 } },
  { id: 2, name: 'no sound.mp3', origin: { value: '0 0 0', script: update } },
  { id: 3, name: 'missing asset', sound: [] },
  { id: 4, name: 'default gain', sound: ['sounds/wind.mp3'] },
]);
assert.deepEqual(soundLayers.script.objects.map(object => object.soundVolume), [.3, undefined, undefined, 1]);
const overrides = { gain: 3 };
const result = run([{ id: 10, name: 'child', image: 'image', parent: 20,
  origin: { value: '1 2 7', script: update, scriptproperties: overrides },
  angles: { value: '0.1 0.2 1.5707963267948966', script: update },
  scale: { value: '2 3 4', script: update }, visible: { value: false, script: update },
  alpha: { value: .1, script: update }, color: { value: '.1 .2 .3', script: update } },
{ id: 20 }], { project: { general: { properties: { theme: { type: 'combo', value: 2 } } } },
  prepare(m) {
    Object.assign(m.scene.nodes[0], { parent: 1, x: 99, y: 88, scaleX: 6, scaleY: 5, angle: 90 });
    m.scene.layers.push({ node: 0, width: 321, height: 123, alpha: .7, color: [.9, .8, .7] });
  } });
assert.equal(result.manifest.version, 25);
assert.equal(run([{ id: 1, alpha: { value: 1, script: update } }], {
  prepare(m) { m.version = 26; }
}).manifest.version, 26, 'script collection preserves a newer effect format');
assert.equal(result.script.modules.length, 1);
assert.equal(result.script.bindings.length, 6);
assert.equal(result.script.bindings[0].owner, 'layer');
assert.equal(result.script.bindings[0].overrides, overrides);
assert.match(result.script.modules[0].name, /^embedded\/[0-9a-f]{64}\.js$/);
assert.deepEqual(result.script.objects[0], { node: 0, id: 10, name: 'child', parent: 1,
  origin: [99, 88, 7], scale: [6, 5, 4], angles: [.1 * 180 / Math.PI, .2 * 180 / Math.PI, 90],
  visible: false, alpha: .7, color: [.9, .8, .7], size: [321, 123], nativeLayer: 0 });
assert.deepEqual(result.script.userProperties, { theme: { type: 'combo', value: 2 } });
assert.deepEqual(result.warnings, []);

const wrapper = { value: false, user: { name: 'theme', condition: '2' }, script: null };
const users = run([{ id: 1, image: 'image', visible: wrapper }]);
assert.equal(users.script.modules.length, 0);
assert.equal(users.script.bindings.length, 0);
assert.equal(users.script.users.length, 1);
assert.equal(users.script.users[0].setting, wrapper);
assert.deepEqual(users.script.objects[0], { node: 0, id: 1, name: '', parent: -1,
  origin: [960, 540, 0], scale: [1, 1, 1], angles: [0, 0, 0], visible: false,
  alpha: 1, color: [1, 1, 1], size: [1920, 1080], nativeLayer: -1 });
const empty = run([{ id: 1, origin: { script: null, value: '0 0 0' },
  color: { script: '  ', value: '1 1 1' } }]);
assert.equal(empty.manifest.version, 2); assert.equal(empty.script, undefined);
const nullUser = run([{ id: 1, visible: { value: true, user: null, script: null } }]);
assert.equal(nullUser.script, undefined);

const repeated = run([{ id: 1, origin: { script: update } }, { id: 2, scale: { script: update } }]);
assert.equal(repeated.script.modules.length, 1);
assert.deepEqual(repeated.script.bindings.map(b => b.node), [0, 1]);
assert.equal(repeated.script.objects[0].nativeLayer, -1); // Omitted layers still own transform scripts.
const referenced = run([{ id: 1, alpha: { script: './scripts/test.js', value: .5 } },
  { id: 2, color: { script: 'scripts/test.js' } }], { files: { 'scripts/test.js': update } });
assert.equal(referenced.script.modules.length, 1);
assert.deepEqual(referenced.reads, [{ name: 'scripts/test.js', maxBytes: 256 * 1024 }]);
for (const name of ['../escape.js', '/absolute.js', 'https://example.com/test.js'])
  assert.throws(() => run([{ id: 1, alpha: { script: name } }]), /Unsafe/);
assert.throws(() => run([{ id: 1, alpha: { script: 'missing.js' } }]), /Missing/);
const builtin = run([{ id: 1, color: { script: "import * as WEColor from 'WEColor';\n" + update } }]);
assert.equal(builtin.reads.length, 0);
const inert = run([{ id: 1, alpha: { script: 'globalThis.__sceneScriptExecuted = true;\n' + update } }]);
assert.equal(inert.script.modules.length, 1);
assert.equal(globalThis.__sceneScriptExecuted, undefined);

const diagnostics = run([{ id: 22, image: 'image', effects: [{ passes: [{
  constantshadervalues: { amount: { value: 1, script: update } } }] }],
  size: { value: '12 34', script: update } }]);
assert.equal(diagnostics.script, undefined);
assert.equal(diagnostics.manifest.version, 2);
assert.equal(diagnostics.warnings.length, 2);
assert.match(diagnostics.warnings[0], /objects\.22\.effects\.0\.passes\.0\.constantshadervalues\.amount/);
assert.match(diagnostics.warnings[0], /no supported native effect target/);
assert.match(diagnostics.warnings[1], /objects\.22\.size/);

const mapped = run([{ id: 1, alpha: { script: update } }, { id: 2, alpha: { script: update } }], {
  prepare(m) { m.scene.nodes.reverse(); m.scene.layers = [{ node: 1, width: 2, height: 3, alpha: .25, color: [1, 1, 1] }]; }
});
assert.equal(mapped.script.objects[0].id, 2);
assert.equal(mapped.script.objects[0].nativeLayer, -1);
assert.equal(mapped.script.objects[1].id, 1);
assert.equal(mapped.script.objects[1].nativeLayer, 0);
assert.equal(mapped.script.objects[1].alpha, .25);
const scriptText = run([{ id: 1, text: { value: 'Initial 文', script: update } }]);
assert.equal(scriptText.manifest.version, 25);
assert.equal(scriptText.script.objects[0].nativeLayer, -1);
assert.equal(scriptText.script.objects[0].scriptText, 'Initial 文');
assert.equal(scriptText.script.bindings[0].property, 'text');
assert.deepEqual(scriptText.warnings, []);

const markerSource = 'export function animationEvent(event, value) { return value; }';
const markerSetting = { value: .25, user: 'level', script: markerSource, animation: { options: {
  fps: 30, length: 30, mode: 'single', events: [{ frame: 10, name: 'ready', discarded: true }]
} } };
const marked = run([{ id: 1, alpha: markerSetting }]);
assert.equal(marked.manifest.version, 38);
assert.equal(marked.script.bindings[0].property, 'alpha');
assert.equal(marked.script.modules[0].source, markerSource);
assert.deepEqual(marked.script.animations[0].options.events, [{ frame: 10, name: 'ready' }]);
assert.equal(marked.script.users[0].setting.animation.options.events, undefined);
assert.equal(marked.script.users[0].setting.user, 'level');
assert.equal(markerSetting.animation.options.events[0].discarded, true);
assert.deepEqual(marked.warnings, []);

const shaderSetting = { value: .5, script: 'scripts/events.js' };
const shaderObject = { id: 2, effects: [{ file: 'effects/example/effect.json' }] };
const shaderOpts = {
  files: { 'scripts/events.js': 'function react(event, value) { return value; } export { react as animationEvent };' },
  prepare(manifest) {
    const effect = { type: 'shadergraph' };
    manifest.scene.layers.push({ node: manifest.scene.nodes.findIndex(({ id }) => id === 2), width: 2, height: 3,
      alpha: 1, color: [1, 1, 1], effects: [effect] });
    remember(effect, { objectID: 2, sourceIndex: 0, key: 'Amount', property: 'shaderUniform', pass: 0, uniform: 0,
      valueType: 'float', initial: [.5], setting: shaderSetting });
  }
};
const shaderListener = run([{ id: 1, alpha: markerSetting }, shaderObject], shaderOpts);
assert.equal(shaderListener.manifest.version, 38);
assert.deepEqual(shaderListener.script.bindings.map(({ node, property }) => [node, property]), [[0, 'alpha'], [1, 'shaderUniform']]);
assert.deepEqual(shaderListener.warnings, []);
const withoutMarkers = run([{ id: 1, alpha: { value: .25, animation: { options: {
  fps: 30, length: 30, mode: 'single', events: [{ frame: 31, name: 'outside' }]
} } } }, shaderObject], shaderOpts);
assert.equal(withoutMarkers.manifest.version, 4);
assert.equal(withoutMarkers.script.animations[0].options.events, undefined);
assert.deepEqual(withoutMarkers.script.bindings, []);
assert.match(withoutMarkers.warnings.join('\n'), /expected an exported init or update property callback/);

const mediaOnlyShader = run([shaderObject], { ...shaderOpts,
  files: { 'scripts/events.js': 'export function mediaThumbnailChanged(event) { thisObject.Amount = event.primaryColor.x; }' },
  prepare(manifest) {
    shaderOpts.prepare(manifest);
    rememberShaderMaterial(manifest.scene.layers[0].effects[0], 0,
      [{ name: 'Amount', uniform: 0, valueType: 'float', initial: [.5] }]);
  },
});
assert.deepEqual(mediaOnlyShader.script.bindings.map(binding => binding.property), ['shaderUniform']);
assert.deepEqual(mediaOnlyShader.warnings, []);

const shaderWithCatalog = (manifestByteLimit, rawManifestByteLimit) => run([{ id: 1, alpha: markerSetting }, shaderObject], {
  ...shaderOpts, manifestByteLimit, rawManifestByteLimit,
  prepare(manifest) {
    shaderOpts.prepare(manifest);
    const effect = manifest.scene.layers[0].effects[0];
    rememberShaderMaterial(effect, 0, [{ name: 'Amount', uniform: 0, valueType: 'float', initial: [.5] }]);
    rememberShaderMaterial(effect, 1, [{ name: 'a'.repeat(128), uniform: 0, valueType: 'float', initial: [.2] }]);
  },
});
const unboundedCatalog = shaderWithCatalog(Infinity);
assert.equal(unboundedCatalog.script.materials.length, 2);
const directCatalog = unboundedCatalog.script.materials.slice(0, 1);
unboundedCatalog.script.materials = directCatalog;
const catalogBudget = Buffer.byteLength(JSON.stringify(unboundedCatalog.manifest)) + 100;
const boundedCatalog = shaderWithCatalog(catalogBudget);
assert.deepEqual(boundedCatalog.script.materials, directCatalog);
assert.match(boundedCatalog.warnings.join('\n'), /Optional SceneScript shader materials omitted/);
assert(Buffer.byteLength(JSON.stringify(boundedCatalog.manifest)) <= catalogBudget);
const rawBoundedCatalog = shaderWithCatalog(Infinity, () => catalogBudget);
assert.deepEqual(rawBoundedCatalog.manifest, boundedCatalog.manifest);
const compressedCatalog = shaderWithCatalog(Infinity, () => 1);
assert.equal(compressedCatalog.script.materials.length, 2);

assert.throws(() => run([{ id: 1 }], { prepare(m) { m.scene.nodes.pop(); } }), /graph size/);
assert.throws(() => run([{ id: 1 }], { prepare(m) { m.scene.nodes[0].id = 2; } }), /graph ID/);

assert.throws(() => run([{ id: 1, alpha: { script: 'a'.repeat(256 * 1024 + 1) } }]), /256KiB/);
assert.throws(() => run([{ id: 1, alpha: { script: 'large.js' } }], {
  files: { 'large.js': 'a'.repeat(256 * 1024 + 1) } }), /256KiB/);
assert.throws(() => run(Array.from({ length: 129 }, (_, id) => ({ id,
  alpha: { script: update + '\n//' + id } }))), /unique SceneScript modules/);
assert.throws(() => run(Array.from({ length: 9 }, (_, id) => ({ id,
  alpha: { script: ' '.repeat(256 * 1024 - 2) + id + ';' } }))), /total exceeds 2MiB/);
const manyBindings = Array.from({ length: 86 }, (_, id) => ({ id,
  ...Object.fromEntries(['origin', 'scale', 'angles', 'visible', 'alpha', 'color']
    .map(property => [property, { script: update }])) }));
assert.throws(() => run(manyBindings), /Too many SceneScript bindings/);
console.log('SceneScript collection tests passed');
