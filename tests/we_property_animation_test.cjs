'use strict';
const assert = require('node:assert/strict');
const { collectPropertyAnimations } = require('../tools/we_property_animation.cjs');
const { remember } = require('../tools/we_effect_bindings.cjs');
function key(frame, value, more = {}) { return { frame, value, ...more }; }
function curve(more = {}) {
  return { c0: [key(0, 1), key(30, 2)], options: { fps: 30, length: 60, mode: 'loop' }, ...more };
}
function wrapper(animation) { return { value: 7, animation }; }
function collect(objects, nodes = objects.map(object => ({ id: object.id })), extra = {}) {
  const warnings = [], manifest = { version: 2, scene: { nodes } };
  const scene = { objects, ...extra }, before = JSON.stringify({ scene, manifest });
  const records = collectPropertyAnimations(scene, manifest, { warn: message => warnings.push(message) });
  assert.equal(JSON.stringify({ scene, manifest }), before, 'Collection must not mutate source or manifest');
  assert.equal(manifest.scene.scripting, undefined);
  return { records, warnings };
}
function rejects(animation, pattern = /property animation/i, property = 'alpha') {
  assert.throws(() => collect([{ id: 10, [property]: wrapper(animation) }]), pattern);
}
const basic = collect([{ id: 17, alpha: wrapper(curve({ c0: [key(30, .2), key(-5, .8, { step: true })] })) }]);
assert.deepEqual(basic.records, [{ node: 0, property: 'alpha', relative: false,
  channels: [[{ frame: -5, value: .8, step: true, front: { x: 0, y: 0, enabled: false }, back: { x: 0, y: 0, enabled: false } },
    { frame: 30, value: .2, step: false, front: { x: 0, y: 0, enabled: false }, back: { x: 0, y: 0, enabled: false } }]],
  options: { fps: 30, length: 60, mode: 'loop', wraploop: false, startpaused: false, name: '' }, parent: null }]);
assert.deepEqual(basic.warnings, []);

const vectors = collect([{ id: 7, origin: wrapper(curve({ c0: [], c2: [key(60, 3)] })),
  scale: wrapper(curve({ relative: true })), color: wrapper(curve()) }]).records;
assert.deepEqual(vectors[0].channels.slice(0, 2), [[], []]);
assert.equal(vectors[0].channels[2][0].frame, 60); // Endpoint keys are legal.
assert.equal(vectors[1].relative, true);
assert.equal(vectors[1].channels[0][0].value, 1); // Relative scale remains additive data.
assert.deepEqual(vectors.map(record => record.property), ['origin', 'scale', 'color']);
const allEmpty = collect([{ id: 7, origin: wrapper(curve({ c0: [] })) }]).records[0];
assert.deepEqual(allEmpty.channels, [[], [], []]);
assert.equal(collect([{ id: 7, animationlayers: [{ animation: 42 }] }]).warnings.length, 0);
rejects(curve({ c0: [key(0, 1, { front: { x: 3, y: 0, enabled: true } })] }), /handle range/);

const angles = collect([{ id: 10, angles: wrapper(curve({ c0: [], c2: [key(0, Math.PI / 2, {
  front: { x: .75, y: Math.PI / 4, enabled: true, magic: true },
  back: { x: -.5, y: -Math.PI / 2, enabled: false, magic: true }, lockangle: true, locklength: true
})], relative: true })) }]).records[0];
assert.equal(angles.channels[2][0].value, 90);
assert.deepEqual(angles.channels[2][0].front, { x: .75, y: 45, enabled: true });
assert.deepEqual(angles.channels[2][0].back, { x: -.5, y: -90, enabled: false });
assert.equal(angles.channels[2][0].front.magic, undefined);
assert.equal(angles.channels[2][0].lockangle, undefined);

for (const mode of ['loop', 'mirror', 'single']) {
  const result = collect([{ id: 3, alpha: wrapper(curve({ options: {
    fps: 23.976, length: 12.5, mode, wraploop: null, startpaused: true, name: 'motion' } })) }]).records[0];
  assert.equal(result.options.mode, mode); assert.equal(result.options.length, 12.5);
  assert.equal(result.options.wraploop, false); assert.equal(result.options.startpaused, true);
}
const parentObjects = [{ id: 10, alpha: wrapper(curve({ options: { fps: 30, length: 9, mode: 'single', parent: { key: 'scale' } } })),
  scale: wrapper(curve()) }, { id: 0, origin: wrapper(curve()) }];
assert.deepEqual(collect(parentObjects, [{ id: 0 }, { id: 10 }]).records.find(record => record.property === 'alpha').parent,
  { node: 1, property: 'scale' });
parentObjects[0].alpha.animation.options.parent = { id: 0, key: 'origin' };
assert.deepEqual(collect(parentObjects, [{ id: 0 }, { id: 10 }]).records.find(record => record.property === 'alpha').parent,
  { node: 0, property: 'origin' });
// Targets without curves and cycles remain inert references for caller validation.
const unanimatedParent = collect([{ id: 1, origin: [0, 0, 0], alpha: wrapper(curve({ options: {
  fps: 30, length: 60, mode: 'loop', parent: { key: 'origin' } } })) }]);
assert.deepEqual(unanimatedParent.records[0].parent, { node: 0, property: 'origin' });
const selfParent = collect([{ id: 1, alpha: wrapper(curve({ options: {
  fps: 30, length: 60, mode: 'loop', parent: { key: 'alpha' } } })) }]);
assert.deepEqual(selfParent.records[0].parent, { node: 0, property: 'alpha' });
for (const parent of [{ id: 99, key: 'origin' }, { key: 'visible' }, { key: 'effects.radius' }, 'origin', { id: '1', key: 'origin' }]) {
  const result = collect([{ id: 1, alpha: wrapper(curve({ options: { fps: 30, length: 60, mode: 'loop', parent } })) }]);
  assert.equal(result.records.length, 0); assert.equal(result.warnings.length, 1);
  assert(result.warnings[0].startsWith('Omitted property animation'));
}
const diagnosed = collect([{ id: 1, alpha: wrapper(curve({ options: { fps: 30, length: 60, mode: 'single',
  events: { frame: 0, name: 'incorrectly wrapped' } } })), visible: wrapper(curve()),
  effects: [{ passes: [{ strength: wrapper(curve()) }] }], text: { opacity: wrapper(curve()) } }], undefined,
  { general: { exposure: wrapper(curve()) } });
assert.equal(diagnosed.records.length, 1);
assert(diagnosed.warnings.some(message => message.includes('Ignored malformed property animation events: object 1.alpha')));
for (const location of ['visible.animation', 'effects.0.passes.0.strength.animation', 'text.opacity.animation', 'general.exposure.animation'])
  assert(diagnosed.warnings.some(message => message.includes(location)), location);
assert.equal(collect([{ id: 1, alpha: wrapper(curve({ options: { fps: 30, length: 60, mode: 'loop', events: [] } })) }]).warnings.length, 0);

function markedCurve(events) {
  return wrapper(curve({ options: { fps: 30, length: 60, mode: 'single', events } }));
}
const first = { frame: 0, name: 'start' }, second = { frame: .5, name: 'cross' }, last = { frame: 60, name: 'end' };
const marked = collect([{ id: 1, alpha: markedCurve([last, { ...first, opaque: ['other source metadata'] },
  null, { frame: -1, name: 'negative' }, { frame: 61, name: 'outside' }, { frame: '0', name: 'string frame' },
  { frame: Infinity, name: 'nonfinite' }, { frame: 0, name: '' }, { frame: 0, name: 'x'.repeat(129) },
  { frame: 0, name: '\uD800' }, { frame: 0, name: 4 }, second, { frame: .5, name: 'next' }]) }]);
assert.deepEqual(marked.records[0].options.events, [first, second, { frame: .5, name: 'next' }, last]);
assert.equal(marked.records[0].channels[0].length, 2);
assert.deepEqual(marked.warnings, ['Ignored 9 malformed property animation event(s): object 1.alpha']);

const manyMarkers = Array.from({ length: 129 }, (_, index) => ({ frame: 0, name: 'marker ' + index }));
const limitedMarkers = collect(Array.from({ length: 9 }, (_, id) => ({ id, alpha: markedCurve(manyMarkers) })));
assert.equal(limitedMarkers.records.reduce((sum, record) => sum + (record.options.events?.length ?? 0), 0), 1024);
assert.deepEqual(limitedMarkers.records[0].options.events, manyMarkers.slice(0, 128));
assert.equal(limitedMarkers.records[8].options.events, undefined);
assert.equal(limitedMarkers.warnings.filter(message => message.includes('event track limit')).length, 8);
assert.equal(limitedMarkers.warnings.filter(message => message.includes('event scene limit')).length, 1);

const attachedMarkers = collect([{ id: 1, origin: wrapper(curve({ options: {
  fps: 30, length: 20, mode: 'single'
} })), scale: wrapper(curve({ options: {
  fps: 30, length: 10, mode: 'single', parent: { key: 'origin' },
  events: [{ frame: 10, name: 'first child event' }, { frame: 15, name: 'second child event' }]
} })), alpha: wrapper(curve({ options: {
  fps: 30, length: 60, mode: 'single', parent: { key: 'scale' },
  events: [{ frame: 20, name: 'clock end' }, { frame: 21, name: 'past clock end' }]
} })) }]);
assert.deepEqual(attachedMarkers.records[1].options.events, [
  { frame: 10, name: 'first child event' }, { frame: 15, name: 'second child event' }
]);
assert.deepEqual(attachedMarkers.records[2].options.events, [{ frame: 20, name: 'clock end' }]);
assert.deepEqual(attachedMarkers.warnings, [
  'Ignored 1 malformed property animation event(s): object 1.alpha'
]);

for (const fps of [0, -1, 1001, NaN, Infinity, '30']) rejects(curve({ options: { fps, length: 60, mode: 'loop' } }));
for (const length of [0, -1, 1e9 + 1, NaN, Infinity, null]) rejects(curve({ options: { fps: 30, length, mode: 'loop' } }));
rejects(curve({ options: { fps: 30, length: 60, mode: 'repeat' } }));
rejects(curve({ options: { fps: 30, length: 60, mode: 'loop', name: 'x'.repeat(129) } }));
rejects(curve({ options: undefined }));
rejects([]);
for (const value of [NaN, Infinity, -Infinity, 1e9 + 1, '1']) rejects(curve({ c0: [key(0, value)] }));
rejects(curve({ c0: [key(1e9 + 1, 0)] }));
rejects(curve({ c0: [key(0, 0), key(0, 1)] }), /Duplicate/);
rejects(curve({ c0: [key(0, 1, { front: { x: Infinity, y: 0, enabled: true } })] }));
rejects(curve({ c0: [key(0, 1, { back: { x: 0, y: NaN, enabled: false } })] }));
rejects(curve({ c0: [key(0, 1, { step: 1 })] }));
rejects(curve({ c1: [] }), /channel/);
rejects(curve({ c3: [] }), /channel/, 'origin');
rejects(curve({ c0: null }), /channel/);
rejects(curve({ c0: [key(0, 1e9)] }), /key value/, 'angles'); // Unit conversion must remain bounded.
rejects(curve({ c0: Array.from({ length: 4097 }, (_, i) => key(i, 1)) }), /channel key limit/);
const many = Array.from({ length: 4096 }, (_, i) => key(i, 1));
const exact = collect([{ id: 1, origin: wrapper(curve({ c0: many, c1: many, c2: [] })) }]);
assert.equal(exact.records[0].channels.flat().length, 8192);
rejects(curve({ c0: many, c1: many, c2: [key(0, 1)] }), /total key limit/, 'origin');
const properties = ['origin', 'scale', 'angles', 'color', 'alpha'];
function manyObjects(count) {
  return Array.from({ length: count }, (_, id) => ({ id, ...Object.fromEntries(properties.map(property => [property, wrapper(curve({ c0: [] }))])) }));
}
const maximum = manyObjects(103);
delete maximum[102].angles; delete maximum[102].color; delete maximum[102].alpha;
assert.equal(collect(maximum).records.length, 512);
assert.throws(() => collect(manyObjects(103)), /record limit/);
assert.throws(() => collect([{ id: 1 }, { id: 1 }]), /object ID/);
assert.throws(() => collect([{ id: 1 }], [{ id: 2 }]), /node ID/);
assert.throws(() => collect([{ id: 1 }], [{ id: 1 }, { id: 1 }]), /node ID/);

const shaderObject = { id: 1, origin: wrapper(curve({ options: { fps: 30, length: 60, mode: 'loop',
  parent: { id: 20, key: 'Root' } } })), effects: [{ id: 20, file: 'effects/example/effect.json' }] };
const secondObject = { id: 9, alpha: wrapper(curve()) };
const shaderEffect = { type: 'shadergraph' };
const shaderManifest = { scene: { nodes: [{ id: 9 }, { id: 1 }], layers: [{ node: 1, effects: [shaderEffect] }] } };
const shaderScene = { objects: [shaderObject, secondObject] };
const shaderOptions = parent => ({ fps: 60, length: 60, mode: 'single', ...(parent ? { parent } : {}) });
function shaderCurve(key, pass, uniform, parent, animation = curve({ options: shaderOptions(parent) })) {
  remember(shaderEffect, { objectID: 1, sourceIndex: 0, key, property: 'shaderUniform', pass, uniform,
    valueType: 'float', initial: [7], setting: wrapper(animation) });
}
shaderCurve('Root', 0, 0, { id: 9, key: 'alpha' });
shaderCurve('Cross-pass child', 1, 0, { key: 'Root' });
shaderCurve('Malformed root', 1, 1, null, { options: shaderOptions(), c1: [] });
shaderCurve('Missing parent child', 1, 2, { key: 'Malformed root' });
for (let uniform = 3; uniform <= 16; uniform++) shaderCurve('Independent ' + uniform, 1, uniform);
const shaderWarnings = [];
const shaderRecords = collectPropertyAnimations(shaderScene, shaderManifest, { warn: message => shaderWarnings.push(message) });
const rootTarget = { node: 1, owner: 'effect', effect: 0, property: 'shaderUniform', pass: 0, uniform: 0 };
assert.deepEqual(shaderRecords.find(({ property }) => property === 'origin').parent, rootTarget);
const root = shaderRecords.find(({ owner, pass }) => owner === 'effect' && pass === 0);
assert.deepEqual(root.parent, { node: 0, property: 'alpha' });
assert.deepEqual(shaderRecords.find(({ owner, pass, uniform }) => owner === 'effect' && pass === 1 && uniform === 0).parent, rootTarget);
assert.equal(shaderRecords.filter(({ owner }) => owner === 'effect').length, 15);
assert(shaderWarnings.some(message => message.includes('Malformed root: Unexpected property animation channel')));
assert(shaderWarnings.some(message => message.includes('Missing parent child: missing property animation parent')));
assert(shaderWarnings.some(message => message.includes('more than 16 dynamic uniforms per effect')));
console.log('Property animation schema, units, attachments, diagnostics and limits passed.');
