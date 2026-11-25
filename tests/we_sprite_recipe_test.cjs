'use strict';

const assert = require('node:assert/strict');
const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');
const { importProject, parseTexture } = require('../tools/import_we.cjs');
const { loadSpriteRecipe, normalizeSpriteRecipe } = require('../tools/we_sprite_recipe.cjs');

function pass(texture, blending) {
  return { passes: [{ shader: 'genericparticle', depthtest: 'disabled', depthwrite: 'disabled', cullmode: 'nocull',
    blending, textures: [texture] }] };
}

function sourceFiles(entries) {
  const reads = [];
  return {
    reads,
    safeName(name) {
      assert.equal(typeof name, 'string');
      assert(!/[\\:\x00-\x1f]/.test(name) && name.split('/').every(part => part && part !== '.' && part !== '..'), 'unsafe path');
      return name;
    },
    read(name, limit) {
      assert.equal(limit, 65536);
      reads.push(name);
      const entry = entries[name];
      return entry && (Buffer.isBuffer(entry) ? entry : Buffer.from(JSON.stringify(entry)));
    }
  };
}

const boxFile = 'particles/workshop/771/sand-sparks.json';
const boxMaterial = 'materials/workshop/771/spark-pass.json';
const boxGraph = {
  material: boxMaterial,
  children: [],
  controlpoint: [{ id: 0, flags: 0, offset: '0 0 0', locktopointer: false }],
  maxcount: 4,
  starttime: 1.5,
  emitter: [{ name: 'boxrandom', id: 2, origin: '8 -5 0', directions: '1 .5 0', distancemax: '3 12 0', rate: 1.5 }],
  initializer: [
    { name: 'lifetimerandom', min: 2, max: 3 },
    { name: 'sizerandom', min: 8, max: 12 },
    { name: 'velocityrandom', min: [-1, 4, 0], max: [3, 5, 0] },
    { name: 'colorrandom', min: '0 51 102', max: '102 153 204' },
    { name: 'alpharandom', min: 0.25, max: 0.75, exponent: 1 },
    { name: 'rotationrandom', min: '0 0 -1.5707963267948966', max: Math.PI }
  ],
  operator: [{ name: 'movement', gravity: '0 0 0', drag: 0 }, { name: 'alphafade', fadeintime: 0.25, fadeouttime: 0.75 }],
  renderer: [{ id: 1, name: 'sprite' }]
};
const boxPass = pass('workshop/771/puff', 'translucent');

const annulusFile = 'particles/winter/colored-lanterns.json';
const annulusMaterial = 'materials/winter/lantern-paper.json';
const annulusGraph = {
  material: annulusMaterial,
  maxcount: 2,
  flags: null,
  children: null,
  emitter: [{ name: 'sphererandom', rate: 1, origin: '-2 6 0', directions: '1 0.125 0', distancemin: 5, distancemax: 12 }],
  initializer: [{ name: 'lifetimerandom', min: 1, max: 2 }],
  operator: [{ name: 'alphafade', fadeintime: 0.125 }]
};
const annulusPass = pass('particle/winter/lantern', 'additive');

const files = sourceFiles({ [boxFile]: boxGraph, [boxMaterial]: boxPass,
  [annulusFile]: annulusGraph, [annulusMaterial]: annulusPass });

const definition = loadSpriteRecipe(files, boxFile);
const boxObject = { id: 71, particle: boxFile, visible: true, parallaxDepth: '0 .25',
  instanceoverride: { id: null, alpha: 0.5, colorn: '1 .5 0', count: 0.75, rate: 0.5, size: 1.5, lifetime: 1.25 } };
const box = normalizeSpriteRecipe(boxObject, definition);
const defaultAlphaMaterial = { passes: [{ ...boxPass.passes[0], alphawriting: 'default' }] };
const defaultAlpha = loadSpriteRecipe(sourceFiles({ [boxFile]: boxGraph, [boxMaterial]: defaultAlphaMaterial }), boxFile);
assert.deepEqual(normalizeSpriteRecipe(boxObject, defaultAlpha), box);
const boxWithZ = { ...boxGraph, emitter: [{ ...boxGraph.emitter[0], directions: '1 .5 4' }] };
assert.deepEqual(normalizeSpriteRecipe(boxObject,
  loadSpriteRecipe(sourceFiles({ [boxFile]: boxWithZ, [boxMaterial]: boxPass }), boxFile)), box);
assert.deepEqual(normalizeSpriteRecipe({ ...boxObject, scale: '2 2 2' }, definition).emitter, box.emitter);
assert.throws(() => normalizeSpriteRecipe({ ...boxObject, scale: '2 2 3' }, definition), /out-of-plane/);
const projectedBox = { ...boxObject, angles: [-1.0472, 0, .2], scale: [2, 3, 2] };
assert.deepEqual(normalizeSpriteRecipe(projectedBox, definition).particleProjection, [-1.0472, 0, 2]);
assert.deepEqual(normalizeSpriteRecipe({ ...projectedBox, angles: [0, 2 * Math.PI + .5, 0] }, definition)
  .particleProjection, [0, .5, 2]);
for (const [overrides, error] of [
  [{ parent: 1 }, /root orthographic sprite/],
  [{ angles: [.5, .25, 0] }, /single axis/],
  [{ angles: [Math.PI / 2, 0, 0] }, /edge-on/],
  [{ origin: [0, 0, 1] }, /out-of-plane transform/],
  [{ perspective: true }, /perspective unsupported/],
  [{ scale: [2, 3, 0] }, /object depth scale/]
]) {
  assert.throws(() => normalizeSpriteRecipe({ ...projectedBox, ...overrides }, definition), error);
}
assert.equal(box.kind, 'accepted');
assert.equal(box.blend, 'source-over');
assert.equal(box.texture, 'workshop/771/puff');
assert.equal(box.reserve, 3);
assert.equal(box.alpha, 0.5);
assert.deepEqual(box.color, [1, 0.5, 0]);
assert.deepEqual(box.emitter, {
  type: 'sprite2d', seed: 71, startUs: 0, periodUs: 1333333, lifetimeUs: [2500000, 3750000], fadeInUs: 0, fadeOutUs: 0,
  box: [[5, -11], [11, 1]], velocity: [[-1, 4], [3, 5]], size: [[12, 12], [18, 18]],
  color: [[0, 0.2, 0.4], [0.4, 0.6, 0.8]], alpha: [0.25, 0.75],
  style: { radius: [0, 0], radialAxes: [1, 1], rotationDegrees: [-90, 180], linkedSize: true,
    lifetimeFade: [0.25, 0.25], warmupUs: 1500000 }
});
assert(box.warnings.some(warning => warning.includes('parallaxDepth omitted')));
const withAlpha = alpha => normalizeSpriteRecipe({ ...boxObject, instanceoverride: { alpha } }, definition);
assert.deepEqual(withAlpha(1.25).emitter.alpha, [0.3125, 0.9375]);
assert.equal(withAlpha(1.25).emitter.alphaGain, undefined);
assert.equal(withAlpha(2).alpha, 1);
assert.deepEqual(withAlpha(2).emitter.alpha, [0.25, 0.75]);
assert.equal(withAlpha(2).emitter.alphaGain, 2);
assert.equal(withAlpha(16).emitter.alphaGain, 16);
assert.throws(() => withAlpha(16.01), /instanceoverride alpha gain/);
assert.deepEqual(files.reads, [boxFile, boxMaterial]);
assert.equal(box.noFrameBlending, undefined);
const steppedBox = loadSpriteRecipe(sourceFiles({ [boxFile]: { ...boxGraph, flags: 2 }, [boxMaterial]: boxPass }), boxFile);
assert.equal(normalizeSpriteRecipe(boxObject, steppedBox).noFrameBlending, true);
for (const flags of [1, 3]) {
  const flagged = sourceFiles({ [boxFile]: { ...boxGraph, flags }, [boxMaterial]: boxPass });
  const normalized = normalizeSpriteRecipe(boxObject, loadSpriteRecipe(flagged, boxFile));
  assert.equal(normalized.worldSpaceRoot, true);
  assert.equal(normalized.noFrameBlending, flags === 3 ? true : undefined);
  assert.deepEqual(normalized.emitter, box.emitter);
}
const perspectiveGraph = { ...structuredClone(boxGraph), flags: 6 };
perspectiveGraph.emitter[0].directions = [1, 1, .5];
perspectiveGraph.emitter[0].distancemax = [3, 4, 80];
perspectiveGraph.emitter[0].distancemin = [1, 2, 20];
const perspectiveBox = loadSpriteRecipe(sourceFiles({ [boxFile]: perspectiveGraph, [boxMaterial]: boxPass }), boxFile);
const perspective = normalizeSpriteRecipe(boxObject, perspectiveBox, true, { fov: 90, near: .01, far: 10000 });
assert.deepEqual(perspective.emitter.perspective.position, [-40, 40]);
assert.deepEqual(perspective.emitter.perspective.inset, [1, 2, 10]);
assert.equal(perspective.noFrameBlending, true);
for (const flags of [5, 8, '2', 2 ** 32 + 2]) {
  const flagged = sourceFiles({ [boxFile]: { ...boxGraph, flags }, [boxMaterial]: boxPass });
  assert.throws(() => loadSpriteRecipe(flagged, boxFile), /active particle flags are unsupported/);
}
assert(Object.isFrozen(definition.box[0]));
box.emitter.box[0][0] = -999;
assert.equal(normalizeSpriteRecipe(boxObject, definition).emitter.box[0][0], 5);
assert.equal(normalizeSpriteRecipe({ ...boxObject, visible: false }, definition).kind, 'disabled');
const off = normalizeSpriteRecipe({ ...boxObject, instanceoverride: { rate: 0, count: 0 } }, definition);
assert.equal(off.emitter.periodUs, 0);
assert.equal(off.reserve, 0);

for (const exponent of [1, 2, 64]) {
  const biasedGraph = structuredClone(boxGraph);
  biasedGraph.initializer[0].exponent = exponent;
  const biasedDefinition = loadSpriteRecipe(sourceFiles({ [boxFile]: biasedGraph, [boxMaterial]: boxPass }), boxFile);
  const biased = normalizeSpriteRecipe(boxObject, biasedDefinition);
  assert.equal(biased.emitter.lifetimeExponent, exponent === 1 ? undefined : exponent);
  assert.deepEqual(biased.emitter.lifetimeUs, box.emitter.lifetimeUs);
  assert.equal(biased.reserve, box.reserve);
  assert(biased.warnings.some(warning =>
    warning.includes(exponent === 1 ? 'uniform sampling' : 'exponent-biased sampling')));
}

const motionGraph = structuredClone(boxGraph);
motionGraph.initializer[2] = {name:'velocityrandom', min:[0, 0, 0], max:[0, -5, 0]};
motionGraph.initializer[3] = {name:'colorrandom', min:'255 100 200', max:'90 200 10'};
motionGraph.operator[0] = {name:'movement', gravity:'0 -5 0', drag:2};
const motionDefinition = loadSpriteRecipe(sourceFiles({[boxFile]:motionGraph, [boxMaterial]:boxPass}),boxFile);
const motion = normalizeSpriteRecipe({...boxObject, instanceoverride:{...boxObject.instanceoverride,speed:2}}, motionDefinition);
assert.deepEqual(motion.emitter.velocity, [[0,-10],[0,0]]);
assert.deepEqual(motion.emitter.color, [[90/255,100/255,10/255],[1,200/255,200/255]]);
assert.deepEqual(motion.emitter.motion, {gravity:[0,-10],drag:2});

const angularInitializer = { name: 'angularvelocityrandom', min: [0, 0, Math.PI], max: '0 0 0', exponent: 1 };
const angularOperator = { name: 'angularmovement', force: [0, 0, -Math.PI / 2], drag: -1 };
const angularGraph = { ...motionGraph, initializer: [...motionGraph.initializer, angularInitializer],
  operator: [...motionGraph.operator, angularOperator] };
const angularDefinition = graph =>
  loadSpriteRecipe(sourceFiles({ [boxFile]: graph, [boxMaterial]: boxPass }), boxFile);
const angular = normalizeSpriteRecipe({ ...boxObject, instanceoverride: { speed: 2 } }, angularDefinition(angularGraph));
assert.deepEqual(angular.emitter.angularMotion, { velocity: [0, 360], acceleration: -180, drag: -1 });
const angularDefaults = angularDefinition({ ...angularGraph,
  initializer: [...motionGraph.initializer, { name: 'angularvelocityrandom' }],
  operator: [...motionGraph.operator, { name: 'angularmovement' }] });
assert.deepEqual(normalizeSpriteRecipe(boxObject, angularDefaults).emitter.angularMotion,
  { velocity: [-5 / Math.PI * 180, 5 / Math.PI * 180], acceleration: 0, drag: 0 });
const angularNoop = angularDefinition({ ...motionGraph,
  operator: [...motionGraph.operator, { name: 'angularmovement', drag: -10000 }] });
assert.equal(normalizeSpriteRecipe(boxObject, angularNoop).emitter.angularMotion, undefined);
assert.equal(normalizeSpriteRecipe({ ...boxObject, instanceoverride: { speed: 0 } }, angularDefinition(angularGraph))
  .emitter.angularMotion, undefined);
const angularRunaway = angularDefinition({ ...angularGraph,
  operator: [...motionGraph.operator, { ...angularOperator, drag: -10000 }] });
assert.throws(() => normalizeSpriteRecipe(boxObject, angularRunaway), /exceeds supported angular displacement/);
assert.throws(() => normalizeSpriteRecipe({ ...boxObject, instanceoverride: { speed: 100 } },
  angularDefinition(angularGraph)), /scaled particle motion.*bounds/);

const defaultOscillatorGraph = { ...boxGraph, operator: [...boxGraph.operator, { name: 'oscillateposition' }] };
const defaultOscillator = loadSpriteRecipe(sourceFiles({ [boxFile]: defaultOscillatorGraph, [boxMaterial]: boxPass }), boxFile);
assert.deepEqual(normalizeSpriteRecipe(boxObject, defaultOscillator).emitter.oscillatePosition,
  { frequency: [0, 5], scale: [0, 10], phase: [0, 2 * Math.PI], mask: [1, 1] });

const annulus = normalizeSpriteRecipe({ id: 72, particle: annulusFile, image: null, model: null }, loadSpriteRecipe(files, annulusFile));
for (const [file, graph, material, materialData, object] of [
  [boxFile, boxGraph, boxMaterial, boxPass, boxObject],
  [annulusFile, annulusGraph, annulusMaterial, annulusPass, { id: 72, particle: annulusFile }]
]) {
  const load = source => loadSpriteRecipe(sourceFiles({ [file]: source, [material]: materialData }), file);
  const explicitDefaults = structuredClone(graph);
  explicitDefaults.emitter[0].audioprocessingmode = 0;
  explicitDefaults.emitter[0].audioprocessingbounds = [0.2, 0.8];
  explicitDefaults.renderer ??= [{ name: 'sprite' }];
  explicitDefaults.renderer[0].flags = 0;
  assert.deepEqual(normalizeSpriteRecipe(object, load(explicitDefaults)), normalizeSpriteRecipe(object, load(graph)));
  delete explicitDefaults.emitter[0].audioprocessingbounds;
  for (const malformed of [-1, 4, '0', false]) {
    explicitDefaults.emitter[0].audioprocessingmode = malformed;
    assert.throws(() => load(explicitDefaults), /emitter audio processing mode/);
  }
  for (const mode of [1, 2, 3]) {
    explicitDefaults.emitter[0].audioprocessingmode = mode;
    assert.deepEqual(normalizeSpriteRecipe(object, load(explicitDefaults)).particleAudio,
      { mode, frequencyMin: 0, frequencyMax: 15, bounds: [0, 1], exponent: 1 });
  }
  explicitDefaults.emitter[0].audioprocessingmode = 0;
  for (const renderer of ['sprite', 'spritetrail']) {
    const trailOrSprite = { ...explicitDefaults, renderer: [{ name: renderer }] };
    const baseline = normalizeSpriteRecipe(object, load(trailOrSprite));
    trailOrSprite.renderer[0].flags = 0;
    assert.deepEqual(normalizeSpriteRecipe(object, load(trailOrSprite)), baseline);
    for (const activeOrMalformed of [1, -1, '0', false]) {
      trailOrSprite.renderer[0].flags = activeOrMalformed;
      assert.throws(() => load(trailOrSprite), /active sprite(?: trail)? renderer flags are unsupported/);
    }
  }
}
assert.equal(annulus.blend, 'lighter');
assert.equal(annulus.reserve, 2);
assert.equal(annulus.texture, 'particle/winter/lantern');
assert.deepEqual(annulus.emitter.box, [[-2, 6], [-2, 6]]);
assert.deepEqual(annulus.emitter.color, [[1, 1, 1], [1, 1, 1]]);
assert.deepEqual(annulus.emitter.size, [[20, 20], [20, 20]]);
assert.deepEqual(annulus.emitter.style, { radius: [5, 12], radialAxes: [1, 0.125], rotationDegrees: [0, 0],
  linkedSize: true, lifetimeFade: [0.125, 0.5], warmupUs: 0 });

const radialSource = { ...annulusGraph.emitter[0], speedmin: -500, speedmax: -400, sign: '-1 1 0' };
const radialGraph = { ...annulusGraph, emitter: [radialSource], operator: [{ name: 'movement', drag: -1 }] };
const radialDefinition = graph =>
  loadSpriteRecipe(sourceFiles({ [annulusFile]: graph, [annulusMaterial]: annulusPass }), annulusFile);
const radialObject = { id: 72, particle: annulusFile };
const radial = normalizeSpriteRecipe({ ...radialObject, instanceoverride: { speed: 2 } }, radialDefinition(radialGraph));
assert.deepEqual(radial.emitter.radialEmission, { speed: [-1000, -800], sign: [-1, 1] });
assert.deepEqual(radial.emitter.velocity, [[0, 0], [0, 0]]);
assert.deepEqual(radial.emitter.motion, { gravity: [0, 0], drag: -1 });
assert.throws(() => normalizeSpriteRecipe({ ...radialObject, instanceoverride: { speed: 21 } },
  radialDefinition(radialGraph)), /scaled sphere speed.*bounds/);
assert.throws(() => normalizeSpriteRecipe(radialObject,
  radialDefinition({ ...radialGraph, operator: [{ name: 'movement', drag: -10000 }] })),
  /particle acceleration exceeds scene coordinates/);
assert.throws(() => radialDefinition({ ...radialGraph, operator: [] }), /sphere speed requires an explicit movement/);
assert.throws(() => radialDefinition({ ...radialGraph, initializer: [
  { name: 'velocityrandom', min: [0, 0, 0], max: [0, 0, 0] }
] }), /sphere speed with velocityrandom/);
for (const [fields, message] of [
  [{ sign: '0 0 1' }, /emitter sign must be planar/],
  [{ sign: '0.5 0 0' }, /emitter sign must use -1, 0 or 1/],
  [{ speedmax: -600 }, /sphere speeds are reversed/],
  [{ speedmin: -10001 }, /sphere speedmin.*bounds/],
  [{ directions: '0 0 0' }, /sphere speed requires a planar direction/],
  [{ directions: '0 0 1' }, /sphere speed requires a planar direction/]
]) {
  assert.throws(() => radialDefinition({ ...radialGraph, emitter: [{ ...radialSource, ...fields }] }), message);
}
const neutralRadial = radialDefinition({ ...annulusGraph,
  emitter: [{ ...annulusGraph.emitter[0], speedmin: 0, speedmax: 0, sign: '0 0 0' }] });
assert.deepEqual(normalizeSpriteRecipe(radialObject, neutralRadial).emitter, annulus.emitter);

const pointGraph = structuredClone(annulusGraph);
pointGraph.emitter[0].distancemin = 0;
pointGraph.emitter[0].distancemax = 0;
const pointFiles = sourceFiles({ [annulusFile]: pointGraph, [annulusMaterial]: annulusPass });
const point = normalizeSpriteRecipe({ id: 73, particle: annulusFile }, loadSpriteRecipe(pointFiles, annulusFile));
assert.deepEqual(point.emitter.box, [[-2, 6], [-2, 6]]);
assert.deepEqual(point.emitter.style.radius, [0, 0]);

function failsSource(edit, expected) {
  const graph = structuredClone(boxGraph);
  const material = structuredClone(boxPass);
  edit(graph, material.passes[0]);
  assert.throws(() => loadSpriteRecipe(sourceFiles({ [boxFile]: graph, [boxMaterial]: material }), boxFile), expected);
}

const finalRotation = { name: 'rotationrandom', id: 1, min: [-Math.PI, 0, 0], max: [0, Math.PI, Math.PI / 2] };
const earlierRotation = { ...boxGraph.initializer.at(-1), id: 9 };
const rotationGraph = entries => {
  const graph = { ...boxGraph, initializer: [entries[0], ...boxGraph.initializer.slice(0, -1), ...entries.slice(1)] };
  return normalizeSpriteRecipe(boxObject,
    loadSpriteRecipe(sourceFiles({ [boxFile]: graph, [boxMaterial]: boxPass }), boxFile));
};
assert.deepEqual(rotationGraph([earlierRotation, finalRotation]), rotationGraph([finalRotation]));
assert.deepEqual(rotationGraph([finalRotation, earlierRotation]), rotationGraph([earlierRotation]));
failsSource(graph => {
  graph.initializer.unshift({ ...earlierRotation, min: Math.PI, max: 0 });
}, /rotation endpoints are reversed/);
failsSource(graph => {
  graph.initializer.push(...Array(4).fill(finalRotation));
}, /repeats rotationrandom too many times/);

failsSource(graph => { graph.children = [{ name: annulusFile }]; }, /child link id/);
const trailRenderer = { id: 1, name: 'spritetrail', length: 0.125, minlength: 0.25, maxlength: 12 };
for (const [overrides, expected] of [
  [{ length: 16.001 }, /sprite trail length/],
  [{ length: null }, /sprite trail length/],
  [{ minlength: -1 }, /sprite trail minlength/],
  [{ maxlength: 0.125 }, /sprite trail maxlength/],
  [{ maxlength: 1024.001 }, /sprite trail maxlength/],
  [{ maxlength: '12' }, /sprite trail maxlength/],
  [{ orientation: 'world' }, /sprite trail orientation/],
  [{ axis: '0 1 0' }, /sprite trail axis/]
]) {
  failsSource(graph => { graph.renderer = [{ ...trailRenderer, ...overrides }]; }, expected);
}
failsSource(graph => {
  graph.renderer = [trailRenderer];
  graph.operator.push({ name: 'oscillateposition' });
}, /sprite trails with oscillateposition/);
failsSource(graph => {
  graph.renderer = [trailRenderer];
  graph.children = [{ id: 1, name: annulusFile, type: 'eventspawn' }];
}, /sprite trail emitter children must be static/);
const trailFiles = sourceFiles({ [boxFile]: { ...boxGraph, renderer: [trailRenderer] }, [boxMaterial]: boxPass });
const trailDefinition = loadSpriteRecipe(trailFiles, boxFile);
const trail = { length: 0.125, minLength: 0.25, maxLength: 12 };
assert.throws(() => normalizeSpriteRecipe(projectedBox, trailDefinition), /root orthographic sprite/);
assert.deepEqual(normalizeSpriteRecipe({ ...boxObject, scale: '2 2 1' }, trailDefinition).emitter.trail, trail);
const defaultMinimum = { ...trailRenderer, minlength: null, axis: '0 0 0', orientation: 'screen' };
const defaultMinimumFiles = sourceFiles({ [boxFile]: { ...boxGraph, renderer: [defaultMinimum] }, [boxMaterial]: boxPass });
const defaultMinimumDefinition = loadSpriteRecipe(defaultMinimumFiles, boxFile);
assert.deepEqual(normalizeSpriteRecipe(boxObject, defaultMinimumDefinition).emitter.trail, { ...trail, minLength: 0 });
const defaultTrailFiles = sourceFiles({
  [boxFile]: { ...boxGraph, renderer: [{ name: 'spritetrail' }] },
  [boxMaterial]: boxPass
});
assert.deepEqual(normalizeSpriteRecipe(boxObject, loadSpriteRecipe(defaultTrailFiles, boxFile)).emitter.trail,
  { length: 0.05, minLength: 0, maxLength: 10 });
const staticTrailDefinition = loadSpriteRecipe(trailFiles, boxFile, 'static');
assert.deepEqual(normalizeSpriteRecipe(boxObject, staticTrailDefinition, false).emitter.trail, trail);
assert.throws(() => normalizeSpriteRecipe({ ...boxObject, parent: 45 }, trailDefinition), /root scene object/);
assert.equal(normalizeSpriteRecipe({ ...boxObject, scale: '1 2 1' }, trailDefinition).affineTrail, true);
for (const scale of ['-1 -1 1', '0 0 1', '1 -2 1']) {
  assert.throws(() => normalizeSpriteRecipe({ ...boxObject, scale }, trailDefinition), /positive object scale/);
}
const fastTrailGraph = {
  ...boxGraph,
  emitter: [{ ...boxGraph.emitter[0], rate: 1000 }],
  initializer: [
    { name: 'lifetimerandom', min: 0.2, max: 0.2 },
    { name: 'velocityrandom', min: '1000 -15000 0', max: '2500 -10000 0' }
  ],
  renderer: [{ name: 'spritetrail', length: 1, maxlength: 20 }]
};
const fastTrailDefinition = graph => loadSpriteRecipe(sourceFiles({ [boxFile]: graph, [boxMaterial]: boxPass }), boxFile);
const fastTrailObject = { id: 71, particle: boxFile, particlesrc: null };
const fastTrail = normalizeSpriteRecipe(fastTrailObject, fastTrailDefinition(fastTrailGraph));
assert.equal(fastTrail.emitter.periodUs, 1000);
assert.deepEqual(fastTrail.emitter.velocity, [[1000, -15000], [2500, -10000]]);
assert.deepEqual(fastTrail.emitter.trail, { length: 1, minLength: 0, maxLength: 20 });
const mixedFastTrail = { ...fastTrailGraph, maxcount: 256,
  emitter: [{ ...fastTrailGraph.emitter[0], instantaneous: 57 }] };
const fullMixedTrail = normalizeSpriteRecipe(fastTrailObject, fastTrailDefinition(mixedFastTrail));
assert.equal(fullMixedTrail.reserve, 256);
assert.equal(fullMixedTrail.emitter.poolLimit, undefined);
const excessiveMixedTrail = { ...mixedFastTrail, emitter: [{ ...mixedFastTrail.emitter[0], instantaneous: 58 }] };
const mixedDenseTrail = normalizeSpriteRecipe(fastTrailObject, fastTrailDefinition(excessiveMixedTrail));
assert.equal(mixedDenseTrail.denseTrailEmission, true);
assert.equal(mixedDenseTrail.reserve, 256);
assert.equal(mixedDenseTrail.emitter.poolLimit, 256);
assert.throws(() => normalizeSpriteRecipe({ ...fastTrailObject, particlesrc: {} }, fastTrailDefinition(fastTrailGraph)),
  /inline particle sources/);
assert.equal(normalizeSpriteRecipe({ ...fastTrailObject, instanceoverride: { lifetime: 1.5 } },
  fastTrailDefinition(fastTrailGraph)).denseTrailEmission, true);
assert.equal(normalizeSpriteRecipe({ ...fastTrailObject, instanceoverride: { rate: 1.0001 } },
  fastTrailDefinition(fastTrailGraph)).denseTrailEmission, true);
assert.throws(() => normalizeSpriteRecipe({ ...fastTrailObject, instanceoverride: { rate: 30.001 } },
  fastTrailDefinition(fastTrailGraph)), /sprite trail rate/);
assert.throws(() => normalizeSpriteRecipe({ ...fastTrailObject, instanceoverride: { speed: 2 } },
  fastTrailDefinition(fastTrailGraph)), /scaled particle motion/);
assert.throws(() => fastTrailDefinition({ ...fastTrailGraph, renderer: [{ name: 'sprite' }] }), /velocity min/);
failsSource(graph => { graph.renderer = []; }, /renderer/);
failsSource(graph => { graph.emitter[0].instantaneous = 1.5; }, /instantaneous/);
failsSource(graph => { graph.emitter[0].distancemin = [1, 0, 0]; }, /distancemin/);
failsSource(graph => { graph.emitter[0].speedmax = 1; }, /unsupported emitter speedmax/);
failsSource(graph => { graph.emitter[0].sign = '1 0 0'; }, /emitter sign/);
failsSource(graph => { graph.emitter[0].origin = '0 0 1'; }, /must be planar/);
failsSource(graph => { graph.operator[0].gravity = '0 0 1'; }, /movement gravity/);
failsSource(graph => { graph.initializer.push(angularInitializer); }, /requires an explicit angularmovement/);
failsSource(graph => { graph.initializer.push({ ...angularInitializer, min: '1 0 0' }); },
  /requires an explicit angularmovement/);
failsSource(graph => { graph.flags = 4; graph.operator.push({ ...angularOperator, force: '0 1 0' }); },
  /tilt requires an orthographic screen-facing sprite/);
const tiltedGraph = structuredClone(boxGraph);
tiltedGraph.initializer.find(entry => entry.name === 'rotationrandom').min = [0, Math.PI / 2, 0];
tiltedGraph.initializer.find(entry => entry.name === 'rotationrandom').max = [Math.PI, Math.PI, Math.PI];
tiltedGraph.initializer.push({ ...angularInitializer, min: '0 0 0', max: [Math.PI, Math.PI / 2, 0] });
tiltedGraph.operator.push({ ...angularOperator, force: [0, Math.PI, 0] });
const tilted = normalizeSpriteRecipe(boxObject,
  loadSpriteRecipe(sourceFiles({ [boxFile]: tiltedGraph, [boxMaterial]: boxPass }), boxFile));
assert.deepEqual(tilted.emitter.spriteTilt, {
  rotation: [[0, 90], [180, 180]], velocity: [[0, 0], [180, 90]], acceleration: [0, 180], drag: angularOperator.drag
});
failsSource(graph => { graph.operator.push({ ...angularOperator, force: '0 0 200' }); },
  /angularmovement force.*bounds/);
failsSource(graph => { graph.operator.push({ ...angularOperator, drag: '2' }); }, /angularmovement drag.*bounds/);
failsSource(graph => { graph.initializer.push({ ...angularInitializer, exponent: 2 }); }, /uniform exponent/);
failsSource(graph => { graph.operator.push(angularOperator, angularOperator); }, /repeats angularmovement/);
failsSource(graph => { graph.operator[1].fadeouttime = 0.1; }, /fade intervals overlap/);
const turbulenceSource = { name: 'turbulence', scale: 0, timescale: 20, speedmin: 100, speedmax: 150,
  phasemax: 5, mask: '1 0 0' };
const turbulentLaunchSource = { name: 'turbulentvelocityrandom', offset: -.5, scale: .1, right: '0 0 1', up: '1 0 0' };
failsSource(graph => { graph.operator.unshift(turbulenceSource); }, /turbulence requires a preceding movement/);
failsSource(graph => { graph.operator.push({ ...turbulenceSource, mask: '1 0 1' }); }, /turbulence mask must be planar/);
failsSource(graph => { graph.operator.push({ ...turbulenceSource, audioprocessingmode: 1 }); }, /audio processing/);
failsSource(graph => { graph.operator.push({ name: 'oscillateposition' }, turbulenceSource); },
  /oscillateposition must follow active turbulence/);
failsSource(graph => { graph.operator.push({ ...turbulenceSource, speedmin: 200 }); }, /turbulence speed endpoints/);
failsSource(graph => { graph.initializer.push({ ...turbulentLaunchSource, forward: '0 0 1' }); }, /forward must be planar/);
failsSource(graph => { graph.initializer.push({ ...turbulentLaunchSource, forward: '0 0 0' }); }, /forward must be nonzero/);
failsSource(graph => { graph.initializer.push({ ...turbulentLaunchSource, right: '1 0 0' }); }, /canonical right/);
failsSource(graph => { graph.initializer.push({ ...turbulentLaunchSource, up: '0 1 0' }); }, /canonical up/);
const turbulenceGraph = { ...boxGraph, initializer: [...boxGraph.initializer, turbulentLaunchSource],
  operator: [boxGraph.operator[0], turbulenceSource, boxGraph.operator[1]] };
const turbulenceDefinition = loadSpriteRecipe(sourceFiles({ [boxFile]: turbulenceGraph, [boxMaterial]: boxPass }), boxFile);
const turbulenceRecipe = normalizeSpriteRecipe({ ...boxObject, instanceoverride: { speed: 2 } }, turbulenceDefinition);
assert.deepEqual(turbulenceRecipe.emitter.turbulence, {
  speed: [200, 300], phase: [0, 5], scale: 0, timeScale: 20, mask: [1, 0]
});
assert.deepEqual(turbulenceRecipe.emitter.turbulentVelocity, {
  speed: [200, 500], phase: [0, .1], scale: .1, timeScale: 1, offset: -.5, forward: [0, 1]
});
const neutralTurbulence = normalizeSpriteRecipe({ ...boxObject, instanceoverride: { speed: 0 } }, turbulenceDefinition);
assert.equal(neutralTurbulence.emitter.turbulence, undefined);
assert.equal(neutralTurbulence.emitter.turbulentVelocity, undefined);
assert.throws(() => normalizeSpriteRecipe({ ...boxObject, instanceoverride: { speed: 50 } }, turbulenceDefinition),
  /scaled turbulentVelocity speed/);
const runawayTurbulence = { ...turbulenceGraph, operator: [{ name: 'movement', drag: -100 }, turbulenceSource] };
const runawayDefinition = loadSpriteRecipe(sourceFiles({ [boxFile]: runawayTurbulence, [boxMaterial]: boxPass }), boxFile);
assert.throws(() => normalizeSpriteRecipe(boxObject, runawayDefinition), /acceleration exceeds scene coordinates/);
failsSource(graph => { graph.operator.push({ name: 'oscillateposition', mask: '1 0 1' }); }, /mask must be planar/);
failsSource(graph => { graph.operator.push({ name: 'oscillateposition', frequencymin: 2, frequencymax: 1 }); },
  /frequency endpoints are reversed/);
failsSource(graph => { graph.operator.push({ name: 'oscillateposition', phasemax: 7 }); }, /phasemax.*bounds/);
failsSource(graph => { graph.operator.push({ name: 'oscillatealpha', scalemax: 1.01 }); }, /oscillatealpha scalemax/);
failsSource(graph => { graph.operator.push({ name: 'oscillatesize', mask: '1 1 0' }); }, /unsupported field mask/);
failsSource(graph => { graph.operator.push({ name: 'oscillatealpha', blendinstart: 0.2 }); }, /unsupported field blendinstart/);
failsSource(graph => { graph.operator.unshift({ name: 'oscillatealpha' }); }, /must follow alphafade/);
for (const exponent of [0, -1, 64.01, '2', null]) {
  failsSource(graph => { graph.initializer[0].exponent = exponent; }, /lifetimerandom exponent.*bounds/);
  failsSource(graph => { graph.initializer[4].exponent = exponent; }, /alpharandom exponent.*bounds/);
}
failsSource(graph => { graph.initializer[0].max = { script: 'function update() {}' }; }, /lifetime max/);
failsSource(graph => { graph.initializer[0].min = 10; }, /endpoints are reversed/);
failsSource(graph => { delete graph.initializer[1].min; }, /size min/);
failsSource(graph => { graph.controlpoint[0].flags = 1; }, /conflicting controlpoint/);
failsSource(graph => { graph.controlpoint[0].flags = 4; }, /controlpoint flags/);
failsSource(graph => { graph.controlpoint[0].offset = '0 0 1'; }, /controlpoint offset must be planar/);
failsSource(graph => { graph.controlpoint.push({ id: 0 }); }, /controlpoint repeats id/);
const attraction = { name: 'controlpointattract', controlpoint: 3, origin: '1 2 0', scale: -45, threshold: 90 };
failsSource(graph => { graph.operator.unshift(attraction); }, /requires a preceding movement/);
failsSource(graph => { graph.operator.push({ ...attraction, flags: 1 }); }, /unsupported controlpointattract flags/);
failsSource(graph => { graph.operator.push({ ...attraction, threshold: '90' }); }, /controlpointattract threshold/);
failsSource(graph => { graph.operator.push(...Array(5).fill(attraction)); }, /repeats controlpointattract/);
failsSource(graph => { graph.emitter[0].flags = 2; graph.emitter[0].instantaneous = 1; }, /limit per frame/);
const controlGraph = {
  ...boxGraph,
  controlpoint: [{ id: 3, flags: 1, offset: '6 7 0' }, { id: 2, flags: 2, offset: [8, 9, 0] }],
  emitter: [{ ...boxGraph.emitter[0], controlpoint: 2, rate: 300, flags: 2 }],
  operator: [boxGraph.operator[0], attraction, { name: 'controlpointattract' }]
};
const controlDefinition = graph => loadSpriteRecipe(sourceFiles({ [boxFile]: graph, [boxMaterial]: boxPass }), boxFile);
const stockVortex = { id: 9, name: 'vortex', speedinner: 100 };
const stockVortexV2 = { flags: 3, id: 11, name: 'vortex_v2' };
const vortexDefinition = operator => controlDefinition({ ...controlGraph, operator: [boxGraph.operator[0], operator] });
const defaultVortex = { target: { space: 'local', offset: [0, 0] }, offset: [0, 0],
  distance: [500, 650], speed: [100, 0], centerForce: 0 };
assert.deepEqual(normalizeSpriteRecipe(boxObject, vortexDefinition(stockVortex)).emitter.vortex, defaultVortex);
assert.deepEqual(normalizeSpriteRecipe(boxObject, vortexDefinition(stockVortexV2)).emitter.vortex,
  { ...defaultVortex, speed: [2500, 0], centerForce: 1 });
const stockPointOverrides = { controlpoint1: '-388.75201 -380.34109 0.00000', controlpoint2: [368.59659, 358.65891, 0] };
assert.deepEqual(normalizeSpriteRecipe({ ...boxObject, instanceoverride: stockPointOverrides },
  controlDefinition({ ...controlGraph, emitter: boxGraph.emitter,
    operator: [boxGraph.operator[0], stockVortex] })).emitter.vortex, defaultVortex);
assert.throws(() => normalizeSpriteRecipe({ ...boxObject, instanceoverride: { controlpoint1: '0 0 1' } },
  vortexDefinition(stockVortex)), /instanceoverride controlpoint1 must be planar/);
const scriptedPoint = { value: '0 0 0', script: "'use strict';\n// Workshop asset\n" +
  "export let __workshopId = '3166998327';\n/** @param {Vec3} value */\n" +
  "export function update(value) { return shared.mousePos; }\n" };
const stockVortexDefinition = vortexDefinition(stockVortex);
assert.deepEqual(normalizeSpriteRecipe({ ...boxObject, instanceoverride: { ...boxObject.instanceoverride,
  controlpoint1: scriptedPoint } },
  stockVortexDefinition), normalizeSpriteRecipe(boxObject, stockVortexDefinition));
assert.throws(() => normalizeSpriteRecipe({ ...boxObject, instanceoverride: { controlpoint2: scriptedPoint } },
  stockVortexDefinition), /controlpoint2 is used by the particle graph/);
assert.throws(() => normalizeSpriteRecipe({ ...boxObject, instanceoverride: { controlpoint1: { value: '0 0 0' } } },
  stockVortexDefinition), /instanceoverride controlpoint1 must use a read-only shared-value update/);
assert.throws(() => normalizeSpriteRecipe({ ...boxObject, instanceoverride: { controlpoint1: {
  ...scriptedPoint, script: 'export function update(value) { shared.changed = true; return shared.mousePos; }'
} } }, stockVortexDefinition), /instanceoverride controlpoint1 must use a read-only shared-value update/);
assert.throws(() => normalizeSpriteRecipe({ ...boxObject, instanceoverride: { controlpoint1: {
  ...scriptedPoint, animation: {}
} } }, stockVortexDefinition), /instanceoverride controlpoint1 has unsupported field animation/);
assert.throws(() => normalizeSpriteRecipe({ ...boxObject, instanceoverride: { controlpoint1: {
  ...scriptedPoint, value: '0 0 1'
} } }, stockVortexDefinition), /instanceoverride controlpoint1 must be planar/);
assert.throws(() => normalizeSpriteRecipe({ ...boxObject, instanceoverride: { controlpoint8: '0 0 0' } },
  vortexDefinition(stockVortex)), /unsupported field controlpoint8/);
assert.throws(() => normalizeSpriteRecipe({ ...boxObject, instanceoverride: stockPointOverrides },
  vortexDefinition(stockVortex)), /controlpoint2 is used by the particle graph/);
const targetedVortex = vortexDefinition({ ...stockVortexV2, axis: '0 0 -2', controlpoint: 3,
  offset: [1, -2, 0], distanceinner: 0, distanceouter: 20, speedinner: -5, speedouter: 8, centerforce: 3 });
assert.deepEqual(normalizeSpriteRecipe({ ...boxObject, instanceoverride: { speed: 2 } }, targetedVortex).emitter.vortex,
  { target: { space: 'pointer', offset: [6, 7] }, offset: [1, -2], distance: [0, 20], speed: [10, -16], centerForce: 6 });
assert.throws(() => normalizeSpriteRecipe({ ...boxObject, instanceoverride: { controlpoint3: '0 0 0' } }, targetedVortex),
  /controlpoint3 is used by the particle graph/);
assert.equal(normalizeSpriteRecipe({ ...boxObject, instanceoverride: { speed: 0 } }, targetedVortex).emitter.vortex,
  undefined);
assert.throws(() => normalizeSpriteRecipe({ ...boxObject, instanceoverride: { speed: 5 } }, vortexDefinition(stockVortexV2)),
  /scaled particle motion/);
assert.throws(() => normalizeSpriteRecipe(boxObject, vortexDefinition({ ...stockVortexV2, centerforce: 10001 })),
  /scaled vortex centerforce/);
assert.equal(normalizeSpriteRecipe(boxObject, vortexDefinition({ ...stockVortex, flags: 1, speedinner: 0 }))
  .emitter.vortex, undefined);
assert.deepEqual(normalizeSpriteRecipe(boxObject, vortexDefinition({ ...stockVortex, distanceinner: 0, distanceouter: 0 }))
  .emitter.vortex.distance, [0, 0]);
for (const [fields, error] of [
  [{ distanceinner: 700 }, /vortex distance endpoints are reversed/], [{ flags: 4 }, /vortex flags/],
  [{ axis: [0, 1, 0] }, /vortex axis/], [{ offset: [0, 0, 1] }, /vortex offset must be planar/],
  [{ audioprocessingmode: 1 }, /vortex audio processing/], [{ ringradius: 5 }, /unsupported field ringradius/]
]) failsSource(graph => { graph.operator.push({ ...stockVortexV2, ...fields }); }, error);
failsSource(graph => { graph.operator.unshift(stockVortex); }, /vortex requires a preceding movement/);
failsSource(graph => { graph.operator.push(stockVortex, stockVortexV2); }, /repeats vortex/);
failsSource(graph => { graph.operator.push(stockVortex, { name: 'oscillateposition' }); }, /vortex with oscillateposition/);
failsSource(graph => { graph.operator[0].drag = -1; graph.operator.push(stockVortex); }, /vortex with negative movement drag/);
const controls = normalizeSpriteRecipe({ ...boxObject, instanceoverride: { speed: 2 } }, controlDefinition(controlGraph));
assert.throws(() => normalizeSpriteRecipe({ ...boxObject, instanceoverride: { controlpoint3: '0 0 0' } },
  controlDefinition(controlGraph)), /controlpoint3 is used by the particle graph/);
assert.deepEqual(controls.emitter.box, [[5, -11], [11, 1]]);
assert.equal(controls.emitter.periodUs, 16667);
assert.deepEqual(controls.emitter.controlOrigin, { space: 'world', offset: [8, 9] });
assert.deepEqual(controls.emitter.controlForces, [
  { target: { space: 'pointer', offset: [6, 7] }, origin: [1, 2], strength: -90, distance: 45 },
  { target: { space: 'local', offset: [0, 0] }, origin: [0, 0], strength: 200, distance: 500 }
]);
const neutralControls = normalizeSpriteRecipe({ ...boxObject, instanceoverride: { speed: 0 } },
  controlDefinition(controlGraph));
assert.equal(neutralControls.emitter.controlForces, undefined);
const forceOscillator = { name: 'oscillateposition' };
const combinedMotion = normalizeSpriteRecipe(boxObject, controlDefinition({
  ...controlGraph, operator: [...controlGraph.operator, turbulenceSource, forceOscillator]
})).emitter;
assert.equal(combinedMotion.controlForces.length, 2);
assert(combinedMotion.controlForces.every(force => force.afterOscillation === undefined));
assert.deepEqual(combinedMotion.turbulence.speed, [100, 150]);
assert.deepEqual(combinedMotion.oscillatePosition.mask, [1, 1]);
const mixedForceOrder = {
  ...controlGraph,
  operator: [boxGraph.operator[0], attraction, forceOscillator,
    { ...attraction, scale: 0 }, { ...attraction, scale: 12 }, { ...attraction, scale: -14 }]
};
const orderedForces = normalizeSpriteRecipe(boxObject, controlDefinition(mixedForceOrder)).emitter.controlForces;
assert.deepEqual(orderedForces.map(force => [force.strength, force.afterOscillation]),
  [[-45, undefined], [12, true], [-14, true]]);
assert.equal(normalizeSpriteRecipe({ ...boxObject, instanceoverride: { speed: 0 } },
  controlDefinition(mixedForceOrder)).emitter.controlForces, undefined);
for (const noDisplacement of [{ frequencymax: 0 }, { scalemax: 0 }, { mask: '0 0 0' }]) {
  const neutralOscillator = normalizeSpriteRecipe(boxObject, controlDefinition({
    ...controlGraph, operator: [boxGraph.operator[0], { ...forceOscillator, ...noDisplacement }, attraction]
  })).emitter;
  assert.equal(neutralOscillator.controlForces[0].afterOscillation, undefined);
}
failsSource(graph => { graph.operator = [forceOscillator, graph.operator[0], attraction]; },
  /oscillateposition before active controlpointattract requires a preceding movement operator/);
failsSource((_, material) => { material.combos = { REFRACT: 1 }; material.textures.push(1); },
  /texture must be a canonical asset name/);
for (const combos of [undefined, { REFRACT: 0 }]) {
  const material = { passes: [{ ...boxPass.passes[0], combos, textures: [...boxPass.passes[0].textures, null],
    constantshadervalues: { ui_editor_properties_refract_amount: 2 } }] };
  const withUnusedSlot = loadSpriteRecipe(sourceFiles({ [boxFile]: boxGraph, [boxMaterial]: material }), boxFile);
  assert.deepEqual(normalizeSpriteRecipe(boxObject, withUnusedSlot), normalizeSpriteRecipe(boxObject, definition));
}
for (const combo of [2, '1', null]) {
  failsSource((_, material) => { material.combos = { REFRACT: combo }; }, /REFRACT must be 0 or 1/);
}
failsSource((_, material) => { material.combos = { REFRACT: 1, LIGHTING: 1 }; }, /unsupported field LIGHTING/);
failsSource(graph => { graph.renderer[0].axis = '0 0 1'; }, /sprite axis/);
failsSource(graph => { graph.renderer[0].orientation = 'world'; }, /sprite orientation/);
for (const gain of [null, '1.2', [1.2], { value: 1.2 }, -0.1, 16.1, Infinity]) {
  failsSource((_, material) => {
    material.blending = 'additive';
    material.constantshadervalues = { ui_editor_properties_overbright: gain };
  }, /material overbright/);
}
failsSource((_, material) => { material.depthtest = 'enabled'; }, /depth testing/);
failsSource((_, material) => { material.cullmode = 'back'; }, /supported culling/);
failsSource((graph, material) => {
  graph.renderer[0].name = 'spritetrail';
  material.cullmode = 'normal';
}, /normal particle culling requires a screen-facing sprite/);
failsSource((_, material) => {
  material.cullmode = 'normal';
  material.combos = { REFRACT: 1 };
}, /refractive particles require culling disabled/);
failsSource((_, material) => { material.alphawriting = 'disabled'; }, /alpha writing must use the default mode/);
failsSource(graph => { graph.animationmode = 'once'; }, /unsupported particle animation mode/);
for (const multiplier of [0, -1, 64.01, '2', [2]]) {
  failsSource(graph => { graph.sequencemultiplier = multiplier; }, /particle sequence multiplier/);
}
const nonfiniteSequenceGraph = Buffer.from(JSON.stringify({ ...boxGraph, sequencemultiplier: 'nonfinite' })
  .replace('"nonfinite"', '1e999'));
assert.throws(() => loadSpriteRecipe(sourceFiles({ [boxFile]: nonfiniteSequenceGraph, [boxMaterial]: boxPass }), boxFile),
  /particle sequence multiplier/);
for (const [animationmode, sequencemultiplier, expected] of [
  ['sequence', null, undefined],
  ['sequence', 1, undefined],
  ['sequence', 0.5, 0.5],
  ['sequence', 64, 64],
  ['randomframe', 2, undefined]
]) {
  const graph = { ...boxGraph, animationmode, sequencemultiplier };
  const recipe = normalizeSpriteRecipe(boxObject,
    loadSpriteRecipe(sourceFiles({ [boxFile]: graph, [boxMaterial]: boxPass }), boxFile));
  assert.equal(recipe.sequenceMultiplier, expected);
}
failsSource((_, material) => { material.textures.push('spark_normal'); }, /material textures require a null unused slot/);
failsSource((_, material) => { material.textures[0] = '../spark'; }, /unsafe path/);
assert.throws(() => loadSpriteRecipe(sourceFiles({ [boxFile]: Buffer.alloc(65537) }), boxFile), /oversized source/);
assert.throws(() => normalizeSpriteRecipe(boxObject, { ...definition }), /unvalidated definition/);
assert.throws(() => normalizeSpriteRecipe({ ...boxObject, particle: annulusFile }, definition), /definition differ/);
const saturated = normalizeSpriteRecipe({ ...boxObject, instanceoverride: { count: 0.25 } }, definition);
assert.equal(saturated.reserve, 1);
assert.equal(saturated.emitter.poolLimit, 1);
const suppressed = normalizeSpriteRecipe({ ...boxObject, instanceoverride: { count: 0 } }, definition);
assert.equal(suppressed.reserve, 0);
assert.equal(suppressed.emitter.poolLimit, 0);
const multipliedPool = normalizeSpriteRecipe({ ...boxObject, instanceoverride: { count: 10, rate: 0.1 } }, definition);
assert.equal(multipliedPool.reserve, 1);
assert.equal(multipliedPool.emitter.poolLimit, undefined);
const densePoolGraph = { ...boxGraph, maxcount: 40, emitter: [{ ...boxGraph.emitter[0], rate: 100 }] };
const densePoolDefinition = loadSpriteRecipe(sourceFiles({ [boxFile]: densePoolGraph, [boxMaterial]: boxPass }), boxFile);
const densePool = normalizeSpriteRecipe({ ...boxObject, instanceoverride: { count: 12.5, rate: 1.5, lifetime: 2 } }, densePoolDefinition);
assert.equal(densePool.reserve, 500);
assert.equal(densePool.emitter.poolLimit, 500);
assert.equal(densePool.emitter.periodUs, 6667);
assert.equal(densePool.denseEmission, true);
assert.throws(() => normalizeSpriteRecipe({ ...boxObject, instanceoverride: { count: 13, lifetime: 2 } }, densePoolDefinition),
  /candidate count exceeds 512-sprite core bound/);
const analyticalGraph = { ...boxGraph, maxcount: 1300,
  emitter: [{ ...boxGraph.emitter[0], rate: 250 }],
  initializer: [{ name: 'lifetimerandom', min: 5, max: 5 }] };
const analyticalRecipe = graph => normalizeSpriteRecipe({ ...boxObject, instanceoverride: null },
  loadSpriteRecipe(sourceFiles({ [boxFile]: graph, [boxMaterial]: boxPass }), boxFile));
const analytical = analyticalRecipe(analyticalGraph);
assert.equal(analytical.reserve, 1250);
assert.equal(analytical.emitter.periodUs, 4000);
assert.equal(analytical.emitter.poolLimit, undefined);
assert.equal(analytical.analyticalEmission, true);
assert.equal(analyticalRecipe({ ...analyticalGraph, maxcount: 512 }).analyticalEmission, false);
const analyticalLife = seconds => [{ name: 'lifetimerandom', min: seconds, max: seconds }];
assert.equal(analyticalRecipe({ ...analyticalGraph, initializer: analyticalLife(5.12) }).reserve, 1280);
assert.throws(() => analyticalRecipe({ ...analyticalGraph, initializer: analyticalLife(5.120001) }),
  /candidate count exceeds 1280-sprite core bound/);
const variableAnalyticalLife = (min, max) => [{ name: 'lifetimerandom', min, max }];
const variableAnalyticalGraph = { ...analyticalGraph, maxcount: 1000, initializer: variableAnalyticalLife(3.99, 4) };
const largeVortexGraph = { ...variableAnalyticalGraph, initializer: variableAnalyticalLife(8, 16),
  operator: [...boxGraph.operator, stockVortex] };
const largeVortex = analyticalRecipe(largeVortexGraph);
assert.equal(largeVortex.emitter.largeVortex, true);
assert.equal(largeVortex.emitter.poolLimit, 1000);
assert.equal(largeVortex.analyticalEmission, false);
assert.equal(analyticalRecipe({ ...largeVortexGraph, maxcount: 512 }).emitter.largeVortex, undefined);
assert.throws(() => analyticalRecipe({ ...largeVortexGraph, maxcount: 1025 }), /1024-sprite core bound/);
const variableAnalytical = analyticalRecipe(variableAnalyticalGraph);
assert.equal(variableAnalytical.reserve, 1000);
assert.equal(variableAnalytical.emitter.poolLimit, undefined);
assert.equal(variableAnalytical.independentVariableAnalyticalEmission, true);
assert.equal(analyticalRecipe({ ...analyticalGraph,
  initializer: variableAnalyticalLife(4, 5.12) }).reserve, 1280);
assert.throws(() => analyticalRecipe({ ...analyticalGraph,
  initializer: variableAnalyticalLife(4, 5.120001) }), /1280-sprite core bound/);
assert.throws(() => analyticalRecipe({ ...variableAnalyticalGraph, maxcount: 999 }), /512-sprite core bound/);
assert.throws(() => analyticalRecipe({ ...analyticalGraph,
  operator: [...boxGraph.operator, { ...attraction, controlpoint: 0 }] }), /512-sprite core bound/);
assert.throws(() => analyticalRecipe({ ...analyticalGraph,
  controlpoint: [{ id: 0, flags: 2 }], emitter: [{ ...analyticalGraph.emitter[0], controlpoint: 0 }] }),
  /512-sprite core bound/);
for (const count of [1e16, 1e40])
  assert.throws(() => normalizeSpriteRecipe({ ...boxObject, instanceoverride: { count } }, definition),
    /unrepresentable source pool/);
assert.throws(() => normalizeSpriteRecipe({ ...boxObject, instanceoverride: { rate: 1000 } }, definition), /period/);
assert.throws(() => normalizeSpriteRecipe({ ...boxObject, instanceoverride: { lifetime: 100 } }, definition), /scaled lifetime/);
assert.throws(() => normalizeSpriteRecipe({ ...boxObject, instanceoverride: { size: 1000 } }, definition), /scaled size/);
assert.throws(() => normalizeSpriteRecipe({ ...boxObject, visible: { value: true } }, definition), /dynamic visibility/);
assert.throws(() => normalizeSpriteRecipe({ ...boxObject, image: 'materials/unrelated' }, definition), /also declares an image/);

// Run the regular project importer with an RGBA sprite and an ordinary image
// referencing the same TEX, plus a sprite that fails after aspect conversion.
const fixture = fs.mkdtempSync(path.join(os.tmpdir(), 'liveshell-sprite-recipe-'));
const fixturePaths = [];
function writeFixture(name, contents) {
  const file = path.join(fixture, name);
  fs.writeFileSync(file, Buffer.isBuffer(contents) ? contents : JSON.stringify(contents));
  fixturePaths.push(file);
}
function u32(n) {
  const bytes = Buffer.alloc(4);
  bytes.writeUInt32LE(n);
  return bytes;
}
function f32(n) {
  const bytes = Buffer.alloc(4);
  bytes.writeFloatLE(n);
  return bytes;
}
try {
  fs.mkdirSync(path.join(fixture, 'particles'));
  fs.mkdirSync(path.join(fixture, 'materials'));
  writeFixture('project.json', { title: 'Sprite recipe integration fixture', type: 'scene', file: 'scene.json' });
  writeFixture('scene.json', {
    general: { orthogonalprojection: { width: 320, height: 180 } },
    objects: [{ id: 91, particle: 'particles/too-tall.json' }, { id: 92, particle: 'particles/rect.json' },
      { id: 93, image: 'picture.json' }]
  });
  const graph = { material: 'materials/sprite.json', emitter: [{ name: 'boxrandom', rate: 1, distancemax: '0 0 0' }],
    renderer: [{ name: 'sprite' }] };
  writeFixture('particles/rect.json', graph);
  writeFixture('particles/too-tall.json', { ...graph, initializer: [{ name: 'sizerandom', min: 4096, max: 4096 }] });
  writeFixture('materials/sprite.json', pass('sample', 'translucent'));
  writeFixture('picture.json', { material: 'materials/picture.json' });
  writeFixture('materials/picture.json', { passes: [{ shader: 'genericimage4', textures: ['sample'], blending: 'translucent' }] });
  const pixels = Buffer.from(Array.from({ length: 32 }, (_, i) => 7 * i));
  writeFixture('materials/sample.tex', Buffer.concat([Buffer.from('TEXV0005\0TEXI0001\0'),
    ...[0, 0, 2, 4, 2, 4, 0].map(u32), Buffer.from('TEXB0001\0'), ...[1, 1, 2, 4, 32].map(u32), pixels]));

  const options = { particleSprites: true, scratchRoot: fixture };
  assert.throws(() => importProject(fixture, options), /Sprite texture aspect exceeds size limits/);
  const { manifest, bundle } = importProject(fixture, { ...options, partial: true });
  const rectPath = path.join(fixture, 'particles/rect.json');
  fs.writeFileSync(rectPath, JSON.stringify({ ...graph,
    emitter: [{ ...graph.emitter[0], audioprocessingmode: 0 }], renderer: [{ name: 'sprite', flags: 0 }] }));
  assert(importProject(fixture, { ...options, partial: true }).bundle.equals(bundle));
  const audioEmitter = { ...graph.emitter[0], audioprocessingmode: 2, audioprocessingfrequencystart: 1,
    audioprocessingfrequencyend: 4, audioprocessingbounds: '0.2 0.8', audioprocessingexponent: 2 };
  fs.writeFileSync(rectPath, JSON.stringify({ ...graph, emitter: [audioEmitter] }));
  const audioImport = importProject(fixture, { ...options, partial: true }).manifest;
  assert.equal(audioImport.version, 173);
  assert.deepEqual(audioImport.scene.layers[0].particleAudio,
    { mode: 2, frequencyMin: 1, frequencyMax: 4, bounds: [0.2, 0.8], exponent: 2 });
  assert.deepEqual(audioImport.scene.layers[0].emitter, manifest.scene.layers[0].emitter);
  for (const [settings, error] of [
    [{ audioprocessingfrequencystart: 5 }, /frequency range is reversed/],
    [{ audioprocessingbounds: '0.8 0.2' }, /bounds must be increasing/],
    [{ audioprocessingexponent: 0 }, /exponent must be positive/],
    [{ instantaneous: 1 }, /requires an independent continuous screen sprite/]
  ]) {
    assert.throws(() => loadSpriteRecipe(sourceFiles({ [boxFile]: { ...boxGraph, emitter: [{ ...audioEmitter, ...settings }] },
      [boxMaterial]: boxPass }), boxFile), error);
  }
  fs.writeFileSync(rectPath, JSON.stringify(graph));
  assert.equal(manifest.version, 15);
  assert.deepEqual(manifest.scene.layers.map(layer => manifest.scene.nodes[layer.node].id), [92, 93]);
  const [sprite, image] = manifest.scene.layers;
  assert.equal(sprite.blend, 'source-over');
  assert.deepEqual(sprite.emitter.size, [[20, 40], [20, 40]]);
  assert.equal(image.emitter, undefined);
  assert.equal(manifest.assets.length, 2);
  assert.notEqual(sprite.asset, image.asset);
  const base = 12 + bundle.readUInt32LE(8);
  const assetBytes = id => {
    const { offset, length } = manifest.assets[id];
    return bundle.subarray(base + offset, base + offset + length);
  };
  assert.deepEqual(assetBytes(sprite.asset), assetBytes(image.asset));
  assert(manifest.warnings.some(warning => warning.includes('Omitted particle 91') && warning.includes('texture aspect')));

  const saveParticleRoots = (count, particle = 'particles/rect.json', extras = []) => {
    const roots = Array.from({ length: count }, (_, i) => ({ id: i + 1, particle }));
    fs.writeFileSync(path.join(fixture, 'scene.json'), JSON.stringify({
      general: { orthogonalprojection: { width: 320, height: 180 } },
      objects: [...roots, ...extras]
    }));
  };
  const admittedRootIds = imported => imported.scene.layers.map(layer => imported.scene.nodes[layer.node].id);
  const partialOptions = { ...options, partial: true };
  const expandedRangePath = 'particles/expanded-range.json';
  const annulus = axes => ({ name: 'sphererandom', directions: axes, rate: 1,
    distancemin: 10, distancemax: 25 });
  const lifetime = max => [{ name: 'lifetimerandom', min: 48, max }];
  saveParticleRoots(1, expandedRangePath);
  for (const [max, axes, version] of [[60, '1 1 0', 15], [60, '1 1 1', 15],
    [120, '1 1 0', 144], [60, '4 .2 0', 144]]) {
    fs.writeFileSync(path.join(fixture, expandedRangePath), JSON.stringify({
      ...graph, emitter: [annulus(axes)], initializer: lifetime(max),
    }));
    const result = importProject(fixture, options).manifest;
    const { emitter } = result.scene.layers[0];
    assert.equal(result.version, version);
    assert.deepEqual(emitter.lifetimeUs, [48_000_000, max * 1_000_000]);
    assert.deepEqual(emitter.style.radialAxes, axes.trim().split(/\s+/).slice(0, 2).map(Number));
  }
  for (const [max, axes, message] of [[120.001, '1 1 0', /lifetime/], [60, '4.001 .2 0', /emitter directions/],
    [60, '1 1 4.001', /emitter directions/]]) {
    fs.writeFileSync(path.join(fixture, expandedRangePath), JSON.stringify({
      ...graph, emitter: [annulus(axes)], initializer: lifetime(max),
    }));
    assert.throws(() => importProject(fixture, options), message);
  }
  fixturePaths.push(path.join(fixture, expandedRangePath));
  saveParticleRoots(8, undefined, [{ id: 9, particle: 'particles/too-tall.json' },
    { id: 10, particle: 'particles/rect.json', visible: false }]);
  const legacyRoots = importProject(fixture, partialOptions).manifest;
  assert.equal(legacyRoots.version, 15);
  assert.deepEqual(admittedRootIds(legacyRoots), [1, 2, 3, 4, 5, 6, 7, 8]);
  saveParticleRoots(9);
  assert.equal(importProject(fixture, options).manifest.version, 114);
  saveParticleRoots(16);
  assert.equal(importProject(fixture, options).manifest.version, 114);
  saveParticleRoots(17);
  const expandedRoots = importProject(fixture, options).manifest;
  assert.equal(expandedRoots.version, 138);
  assert.deepEqual(admittedRootIds(expandedRoots), Array.from({ length: 17 }, (_, i) => i + 1));
  saveParticleRoots(24);
  const maxPreviousRoots = importProject(fixture, options).manifest;
  assert.equal(maxPreviousRoots.version, 138);
  assert.equal(maxPreviousRoots.scene.layers.length, 24);
  for (let count = 25; count <= 32; count++) {
    saveParticleRoots(count);
    const importedRoots = importProject(fixture, options).manifest;
    assert.equal(importedRoots.version, 141);
    assert.deepEqual(admittedRootIds(importedRoots), Array.from({ length: count }, (_, i) => i + 1));
  }
  saveParticleRoots(33);
  assert.throws(() => importProject(fixture, options), /Particle emitter\/candidate budget exceeded/);
  const partialRoots = importProject(fixture, partialOptions).manifest;
  assert.equal(partialRoots.version, 141);
  assert.deepEqual(admittedRootIds(partialRoots), Array.from({ length: 32 }, (_, i) => i + 1));

  const replayLeaf = 'particles/replay-leaf.json';
  const replayRoot = 'particles/replay-root.json';
  const fixedPool = 'particles/fixed-pool.json';
  const saturatedGraph = { ...graph, maxcount: 1, emitter: [{ ...graph.emitter[0], rate: 10 }] };
  const replayGraph = { ...saturatedGraph, initializer: [{ name: 'lifetimerandom', min: 1, max: 2 }] };
  writeFixture(replayLeaf, replayGraph);
  writeFixture(replayRoot, { ...replayGraph, children: Array.from({ length: 4 },
    (_, i) => ({ id: i + 1, name: replayLeaf, type: 'static' })) });
  writeFixture(fixedPool, saturatedGraph);
  saveParticleRoots(8, replayRoot, [{ id: 9, particle: fixedPool }]);
  const fullReplay = importProject(fixture, options).manifest;
  assert.equal(fullReplay.version, 114);
  assert.equal(fullReplay.scene.layers.length, 9);
  assert.equal(fullReplay.scene.layers[8].emitter.poolLimit, 1);
  saveParticleRoots(9, replayRoot, [{ id: 10, particle: fixedPool }]);
  assert.throws(() => importProject(fixture, options), /Particle pool playback budget exceeded/);
  const partialReplay = importProject(fixture, partialOptions).manifest;
  assert.deepEqual(admittedRootIds(partialReplay), [1, 2, 3, 4, 5, 6, 7, 8, 10]);
  assert(partialReplay.warnings.some(warning => /Omitted particle 9 .*pool playback budget exceeded/.test(warning)));

  const movingScene = {
    general: { orthogonalprojection: { width: 320, height: 180 } },
    objects: [{id: 96, particle: 'particles/motion.json', instanceoverride:{speed:2}}]
  };
  fs.writeFileSync(path.join(fixture, 'scene.json'), JSON.stringify(movingScene));
  writeFixture('particles/motion.json', {...graph, initializer:[{name:'velocityrandom',min:[0,0,0],max:[0,-5,0]}],
    operator:[{name:'movement',gravity:[0,-5,0],drag:2}]});
  const movingImport=importProject(fixture,options);
  assert.equal(movingImport.manifest.version,48);
  assert.deepEqual(movingImport.manifest.scene.layers[0].emitter.motion,{gravity:[0,-10],drag:2});
  assert.deepEqual(movingImport.manifest.scene.layers[0].emitter.velocity,[[0,-10],[0,0]]);

  const turbulentFile = 'particles/turbulence.json';
  const turbulentObject = { id: 96, particle: turbulentFile };
  const boundedTurbulence = { ...graph, maxcount: 5,
    initializer: [{ name: 'lifetimerandom', min: 60, max: 60 }, turbulentLaunchSource],
    operator: [{ name: 'movement' }, turbulenceSource] };
  writeFixture(turbulentFile, boundedTurbulence);
  fs.writeFileSync(path.join(fixture, 'scene.json'), JSON.stringify({ ...movingScene,
    objects: [turbulentObject, { ...turbulentObject, id: 97 }] }));
  const expandedTurbulence = importProject(fixture, options).manifest;
  assert.equal(expandedTurbulence.version, 141);
  assert.deepEqual(admittedRootIds(expandedTurbulence), [96, 97]);
  fs.writeFileSync(path.join(fixture, 'scene.json'), JSON.stringify({ ...movingScene,
    objects: [turbulentObject, { ...turbulentObject, id: 97 }, { ...turbulentObject, id: 98 }] }));
  assert.throws(() => importProject(fixture, options), /turbulence tick budget exceeded/);
  const partialTurbulence = importProject(fixture, { ...options, partial: true }).manifest;
  assert.equal(partialTurbulence.version, 141);
  assert.deepEqual(admittedRootIds(partialTurbulence), [96, 97]);
  assert.deepEqual(partialTurbulence.scene.layers[0].emitter.turbulence.mask, [1, 0]);
  assert.deepEqual(partialTurbulence.scene.layers[0].emitter.turbulentVelocity.forward, [0, 1]);
  fs.writeFileSync(path.join(fixture, 'scene.json'), JSON.stringify({ ...movingScene,
    objects: [turbulentObject, { ...turbulentObject, id: 97, instanceoverride: { speed: 0 } }] }));
  assert.equal(importProject(fixture, options).manifest.scene.layers.length, 2);

  const spacedTurbulenceGraph = { ...boundedTurbulence, maxcount: 90,
    emitter: [{ ...graph.emitter[0], rate: 10 }],
    initializer: [{ name: 'lifetimerandom', min: 9, max: 9 }] };
  const spacedTurbulentFile = 'particles/spaced-turbulence.json';
  writeFixture(spacedTurbulentFile, spacedTurbulenceGraph);
  saveParticleRoots(2, spacedTurbulentFile);
  const spacedTurbulence = importProject(fixture, options).manifest;
  assert.equal(spacedTurbulence.version, 166);
  assert.equal(spacedTurbulence.scene.layers.length, 2);
  saveParticleRoots(3, spacedTurbulentFile);
  assert.throws(() => importProject(fixture, options), /turbulence tick budget exceeded/);

  // The fastest permitted cadence still leaves enough space between births.
  // At 90 slots and nine seconds, the unspaced bound is 48,600 ticks.
  const timedTurbulentFile = 'particles/timed-turbulence.json';
  const timedTurbulentObject = { id: 96, particle: timedTurbulentFile, instanceoverride: {
    rate: { script: 'export function update(value) { return value; }', value: 0.5 },
    lifetime: { script: 'export function init(value) { return value; }', value: 0.75 }
  } };
  writeFixture(timedTurbulentFile, spacedTurbulenceGraph);
  saveParticleRoots(0, timedTurbulentFile, [timedTurbulentObject]);
  const timedTurbulence = importProject(fixture, options).manifest;
  assert.equal(timedTurbulence.version, 168);
  const timedLayer = timedTurbulence.scene.layers[0];
  assert.equal(timedLayer.particleRateCeiling, undefined);
  assert.equal(timedLayer.emitter.periodUs, 100000);
  assert.deepEqual(timedLayer.emitter.lifetimeUs, [9_000_000, 9_000_000]);
  assert.deepEqual(timedLayer.particleControls, { rate: 0.5, lifetime: 0.75 });
  assert.deepEqual(timedTurbulence.scene.scripting.bindings.filter(binding => binding.owner === 'particle')
    .map(({ node, property }) => [node, property]), [[0, 'rate'], [0, 'lifetime']]);
  for (const flags of [1, 2]) {
    fs.writeFileSync(path.join(fixture, timedTurbulentFile), JSON.stringify({ ...spacedTurbulenceGraph,
      controlpoint: [{ id: 0, flags }] }));
    assert.throws(() => importProject(fixture, options), /turbulence tick budget exceeded/);
  }

  const controlledFile = 'particles/controlled.json';
  const controlledGraph = { ...boundedTurbulence, initializer: boundedTurbulence.initializer.slice(0, 1),
    operator: [{ name: 'movement' }, attraction] };
  writeFixture(controlledFile, controlledGraph);
  const controlledObject = { id: 96, particle: controlledFile };
  fs.writeFileSync(path.join(fixture, 'scene.json'), JSON.stringify({ ...movingScene,
    objects: [controlledObject, { ...controlledObject, id: 97 }] }));
  const denseControl = importProject(fixture, options).manifest;
  assert.equal(denseControl.version, 115);
  assert.equal(denseControl.scene.layers.length, 2);

  // Restricted turbulence still counts toward its own cap in a dense scene.
  fs.writeFileSync(path.join(fixture, 'scene.json'), JSON.stringify({ ...movingScene,
    objects: [controlledObject, { ...controlledObject, id: 97 }, { ...turbulentObject, id: 98 },
      { ...turbulentObject, id: 99 }, { ...turbulentObject, id: 100 }] }));
  assert.throws(() => importProject(fixture, options), /turbulence tick budget exceeded/);
  const mixedDenseMotion = importProject(fixture, { ...options, partial: true }).manifest;
  assert.equal(mixedDenseMotion.version, 141);
  assert.deepEqual(admittedRootIds(mixedDenseMotion), [96, 97, 98, 99]);

  fs.writeFileSync(path.join(fixture, 'scene.json'), JSON.stringify({ ...movingScene,
    objects: Array.from({ length: 8 }, (_, index) => ({ ...controlledObject, id: 96 + index })) }));
  const expandedControl = importProject(fixture, options).manifest;
  assert.equal(expandedControl.version, 141);
  assert.equal(expandedControl.scene.layers.length, 8);
  fs.writeFileSync(path.join(fixture, 'scene.json'), JSON.stringify({ ...movingScene,
    objects: Array.from({ length: 9 }, (_, index) => ({ ...controlledObject, id: 96 + index })) }));
  assert.throws(() => importProject(fixture, options), /control force and turbulence tick budget exceeded/);
  const partialControl = importProject(fixture, { ...options, partial: true }).manifest;
  assert.equal(partialControl.version, 141);
  assert.equal(partialControl.scene.layers.length, 8);
  assert.deepEqual(partialControl.scene.layers[0].emitter.controlForces, [
    { target: { space: 'local', offset: [0, 0] }, origin: [1, 2], strength: -45, distance: 45 }
  ]);
  fs.writeFileSync(path.join(fixture, 'scene.json'), JSON.stringify({ ...movingScene,
    objects: [{ ...controlledObject, instanceoverride: { speed: 0 } }] }));
  assert.equal(importProject(fixture, options).manifest.version, 50);

  const vortexFile = 'particles/vortex.json';
  writeFixture(vortexFile, { ...controlledGraph, operator: [{ name: 'movement', drag: 1 }, stockVortexV2] });
  const vortexObject = { id: 96, particle: vortexFile };
  fs.writeFileSync(path.join(fixture, 'scene.json'), JSON.stringify({ ...movingScene,
    objects: Array.from({ length: 9 }, (_, index) => ({ ...vortexObject, id: 96 + index })) }));
  assert.throws(() => importProject(fixture, options), /vortex tick budget exceeded/);
  const partialVortex = importProject(fixture, { ...options, partial: true }).manifest;
  assert.equal(partialVortex.version, 141);
  assert.equal(partialVortex.scene.layers.length, 8);
  assert.deepEqual(partialVortex.scene.layers[0].emitter.vortex,
    { ...defaultVortex, speed: [2500, 0], centerForce: 1 });
  assert.deepEqual(partialVortex.scene.layers[0].emitter.motion, { gravity: [0, 0], drag: 1 });
  fs.writeFileSync(path.join(fixture, 'scene.json'), JSON.stringify({ ...movingScene,
    objects: [{ ...vortexObject, instanceoverride: { speed: 0 } }] }));
  assert.equal(importProject(fixture, options).manifest.version, 50);

  fs.writeFileSync(path.join(fixture, 'scene.json'), JSON.stringify({ ...movingScene,
    objects: [{ id: 96, particle: 'particles/angular.json', instanceoverride: { speed: 2 } }] }));
  writeFixture('particles/angular.json', { ...graph, initializer: [angularInitializer], operator: [angularOperator] });
  const angularImport = importProject(fixture, options).manifest;
  assert.equal(angularImport.version, 57);
  assert.deepEqual(angularImport.scene.layers[0].emitter.angularMotion,
    { velocity: [0, 360], acceleration: -180, drag: -1 });
  fs.writeFileSync(path.join(fixture, 'scene.json'), JSON.stringify({ ...movingScene,
    objects: [{ id: 96, particle: 'particles/angular.json', instanceoverride: { speed: 0 } }] }));
  assert.equal(importProject(fixture, options).manifest.version, manifest.version);

  const radialTrail = { ...radialGraph, renderer: [{ name: 'spritetrail' }], material: graph.material };
  const radialTrailObject = { id: 96, particle: 'particles/radial-trail.json', scale: '0.10223 0.10223 0.10223' };
  writeFixture('particles/radial-trail.json', radialTrail);
  fs.writeFileSync(path.join(fixture, 'scene.json'), JSON.stringify({ ...movingScene, objects: [radialTrailObject] }));
  const radialTrailImport = importProject(fixture, options).manifest;
  assert.equal(radialTrailImport.version, 60);
  assert.deepEqual(radialTrailImport.scene.layers[0].emitter.radialEmission, { speed: [-500, -400], sign: [-1, 1] });
  fs.writeFileSync(path.join(fixture, 'scene.json'), JSON.stringify({ ...movingScene,
    objects: [{ ...radialTrailObject, scale: '1 2 1' }] }));
  assert.equal(importProject(fixture, options).manifest.version, 72);
  fs.writeFileSync(path.join(fixture, 'scene.json'), JSON.stringify({ ...movingScene,
    objects: [{ ...radialTrailObject, instanceoverride: { speed: 0 } }] }));
  assert.deepEqual(importProject(fixture, options).manifest.scene.layers[0].emitter.radialEmission,
    { speed: [0, 0], sign: [-1, 1] });
  fs.writeFileSync(path.join(fixture, 'particles/radial-trail.json'),
    JSON.stringify({ ...radialTrail, emitter: [{ ...radialSource, sign: '0 0 0' }] }));
  assert.equal(importProject(fixture, options).manifest.version, 59);

  const circleFile = 'particles/circle.json';
  const circleObject = { id: 100, particle: circleFile };
  // Wallpaper Engine's stock initializer preview uses a 128-slot sequence and a 250–500 radius.
  const circleInitializer = { id: 5, name: 'mapsequencearoundcontrolpoint', count: 128 };
  const circleEmitter = { id: 6, name: 'sphererandom', distancemin: 250, distancemax: 500, rate: 15 };
  const stockCircle = { material: 'materials/sparse-pass.json', maxcount: 100,
    emitter: [circleEmitter], initializer: [
      { id: 2, name: 'lifetimerandom', min: 1, max: 5 },
      { id: 3, name: 'sizerandom', min: 50, max: 200 },
      { id: 4, name: 'colorrandom', min: '255 255 255' }, circleInitializer
    ],
    operator: [{ id: 7, name: 'movement' }, { id: 8, name: 'alphafade', fadeintime: 0.2 }],
    renderer: [{ id: 1, name: 'sprite' }] };
  writeFixture('materials/sparse-pass.json', { passes: [{ shader: 'genericparticle', depthwrite: 'disabled',
    blending: 'additive', textures: ['sample'] }] });
  writeFixture(circleFile, stockCircle);
  const saveCircle = (graph, object = circleObject) => {
    fs.writeFileSync(path.join(fixture, circleFile), JSON.stringify(graph));
    fs.writeFileSync(path.join(fixture, 'scene.json'), JSON.stringify({ ...movingScene, objects: [object] }));
  };
  saveCircle(stockCircle);
  const circlePreview = importProject(fixture, options).manifest;
  assert.equal(circlePreview.version, 88);
  assert.deepEqual(circlePreview.scene.layers[0].emitter.style.radius, [250, 500]);
  assert.deepEqual(circlePreview.scene.layers[0].emitter.circleSequence,
    { count: 128, bounds: [0, 1], speedMin: [0, 0], speedMax: [0, 0] });
  assert.equal(circlePreview.scene.layers[0].emitter.poolLimit, undefined);
  const localCircle = { ...stockCircle, controlpoint: [{ id: 2, offset: '4 -8 0' }],
    emitter: [{ ...circleEmitter, controlpoint: 2 }],
    initializer: [{ ...circleInitializer, controlpoint: 2, bounds: '0.25 0.75', axis: '0 0 1',
      speedmin: [2, 6, 0], speedmax: '4 -2 0', limitbehavior: 'repeat' }],
    operator: [{ name: 'movement', drag: 0.5 }] };
  saveCircle(localCircle, { ...circleObject, instanceoverride: { speed: 2, count: 0.75 } });
  const localCircleEmitter = importProject(fixture, options).manifest.scene.layers[0].emitter;
  assert.deepEqual(localCircleEmitter.circleSequence,
    { count: 128, bounds: [0.25, 0.75], speedMin: [4, -4], speedMax: [8, 12] });
  assert.deepEqual(localCircleEmitter.controlOrigin, { space: 'local', offset: [4, -8] });
  assert.equal(localCircleEmitter.motion.drag, 0.5);
  const externalCircle = {
    ...localCircle,
    controlpoint: [{ id: 2, offset: '4 -8 0' }, { id: 0, flags: 1, offset: '3 5 0' }],
    emitter: [{ ...localCircle.emitter[0], speedmax: 20, distancemin: 0, distancemax: 1 }],
    initializer: [{ ...circleInitializer, speedmin: '100 0 0', speedmax: '100 0 0' }]
  };
  saveCircle(externalCircle, { ...circleObject, scale: '1 1 5' });
  const pointerCircle = importProject(fixture, options).manifest;
  const pointerCircleEmitter = pointerCircle.scene.layers[0].emitter;
  assert.equal(pointerCircle.version, 113);
  assert.deepEqual(pointerCircleEmitter.controlOrigin, { space: 'pointer', offset: [3, 5] });
  assert.deepEqual(pointerCircleEmitter.style.radius, [0, 1]);
  assert.deepEqual(pointerCircleEmitter.circleSequence.speedMin, [100, 0]);
  assert.equal(pointerCircleEmitter.radialEmission, undefined);
  assert(pointerCircle.warnings.some(warning => warning.includes('ignores the object depth scale')));
  saveCircle(externalCircle, { ...circleObject, angles: '1 0 0', scale: '1 1 5' });
  assert.throws(() => importProject(fixture, options), /out-of-plane transform/);
  saveCircle({ ...externalCircle, controlpoint: [{ id: 0, flags: 2, offset: '6 7 0' }] });
  const worldCircle = importProject(fixture, options).manifest;
  assert.equal(worldCircle.version, 113);
  assert.deepEqual(worldCircle.scene.layers[0].emitter.controlOrigin, { space: 'world', offset: [6, 7] });
  saveCircle({ ...externalCircle, controlpoint: [{ id: 2, offset: '4 -8 0' }] });
  const defaultCircle = importProject(fixture, options).manifest;
  assert.equal(defaultCircle.version, 88);
  assert.equal(defaultCircle.scene.layers[0].emitter.controlOrigin, undefined);
  saveCircle({ ...stockCircle, emitter: [{ ...circleEmitter, speedmin: 5, speedmax: 10 }] });
  assert.deepEqual(importProject(fixture, options).manifest.scene.layers[0].emitter.radialEmission,
    { speed: [5, 10], sign: [0, 0] });
  for (const [changes, error] of [
    [{ count: 3.02 }, /count must be an integer/],
    [{ count: 4097 }, /count is outside/],
    [{ bounds: '0.5 0.25' }, /bounds are reversed/],
    [{ bounds: '0 1.01' }, /bounds is outside/],
    [{ axis: '0 1 0' }, /positive Z axis/],
    [{ limitbehavior: 'mirror' }, /repeat limitbehavior/],
    [{ speedmin: '0 0 1' }, /must be planar/],
    [{ flags: 1 }, /unsupported field flags/],
    [{ controlpoint: 8 }, /controlpoint is outside/]
  ]) {
    saveCircle({ ...stockCircle, initializer: [{ ...circleInitializer, ...changes }] });
    assert.throws(() => importProject(fixture, options), error);
  }
  for (const [changes, error] of [
    [{ directions: '1 0.5 0' }, /unfolded isotropic sphererandom/],
    [{ origin: '1 0 0' }, /unfolded isotropic sphererandom/],
    [{ sign: '1 0 0' }, /unfolded isotropic sphererandom/]
  ]) {
    saveCircle({ ...localCircle, emitter: [{ ...localCircle.emitter[0], ...changes }] });
    assert.throws(() => importProject(fixture, options), error);
  }
  for (const [changes, error] of [
    [{ operator: [{ name: 'movement', drag: -0.1 }] }, /negative movement drag/],
    [{ initializer: [...localCircle.initializer, { name: 'turbulentvelocityrandom' }] }, /with velocityrandom or turbulentvelocityrandom/],
    [{ initializer: [...localCircle.initializer, { name: 'velocityrandom' }] }, /with velocityrandom or turbulentvelocityrandom/]
  ]) {
    saveCircle({ ...localCircle, ...changes });
    assert.throws(() => importProject(fixture, options), error);
  }
  saveCircle(stockCircle, { ...circleObject, instanceoverride: { count: 0.5 } });
  assert.throws(() => importProject(fixture, options), /saturated source pool/);
  saveCircle(localCircle, { ...circleObject, instanceoverride: { speed: 1200 } });
  assert.throws(() => importProject(fixture, options), /scaled circle sequence speed/);
  const circleParentFile = 'particles/circle-parent.json';
  writeFixture(circleParentFile, { ...graph, children: [{ id: 1, name: circleFile }] });
  saveCircle(stockCircle, { ...circleObject, particle: circleParentFile });
  assert.throws(() => importProject(fixture, options), /requires a root emitter/);

  const denseGraph = { ...graph, maxcount: 200, emitter: [{ name: 'sphererandom', rate: 10,
    directions: '1 0.03 0', distancemin: 10, distancemax: 256 }],
  initializer: [{ name: 'lifetimerandom', min: 8, max: 20 }],
  material: 'materials/sparse-pass.json' };
  writeFixture('particles/dense.json', denseGraph);
  const oneEmitterScene = { ...movingScene,
    objects: [{ id: 97, particle: 'particles/dense.json' }] };
  fs.writeFileSync(path.join(fixture, 'scene.json'), JSON.stringify(oneEmitterScene));
  const dense = importProject(fixture, options).manifest;
  assert.equal(dense.version, 49);
  assert.equal(dense.scene.layers[0].emitter.oscillatePosition, undefined);
  const sharedBudgetScene = { ...oneEmitterScene, objects: [97, 98].map(id => ({
    id, particle: 'particles/dense.json', instanceoverride: { rate: 0.2 }
  })) };
  fs.writeFileSync(path.join(fixture, 'scene.json'), JSON.stringify(sharedBudgetScene));
  const sharedBudget = importProject(fixture, options).manifest;
  assert.equal(sharedBudget.version, 49);
  assert.equal(sharedBudget.scene.layers.length, 2);
  assert(sharedBudget.scene.layers.every(layer => layer.emitter.periodUs === 500000));
  const timedFile = 'particles/timed.json';
  writeFixture(timedFile, { ...denseGraph, emitter: [{ ...denseGraph.emitter[0], rate: 50, delay: .125, duration: .05 }] });
  fs.writeFileSync(path.join(fixture, 'scene.json'), JSON.stringify({ ...oneEmitterScene,
    objects: [{ id: 97, particle: timedFile }] }));
  const timed = importProject(fixture, options).manifest;
  assert.equal(timed.version, 94);
  assert.equal(timed.scene.layers[0].emitter.delayUs, 125000);
  assert.equal(timed.scene.layers[0].emitter.durationUs, 50000);
  assert.equal(timed.scene.layers[0].emitter.poolLimit, undefined, 'finite births fit the authored pool');
  for (const invalid of [{ delay: -1 }, { duration: 1e-8 }, { duration: '0.5' }]) {
    fs.writeFileSync(path.join(fixture, timedFile),
      JSON.stringify({ ...denseGraph, emitter: [{ ...denseGraph.emitter[0], ...invalid }] }));
    assert.throws(() => importProject(fixture, options), /emitter (delay|duration)/);
  }
  const largePool = { id: 97, particle: 'particles/dense.json', instanceoverride: { count: 2.5, rate: 12 } };
  fs.writeFileSync(path.join(fixture, 'scene.json'), JSON.stringify({ ...oneEmitterScene, objects: [largePool] }));
  const highRate = importProject(fixture, options).manifest;
  assert.equal(highRate.version, 93);
  assert.equal(highRate.scene.layers[0].emitter.periodUs, 8333);
  assert.equal(highRate.scene.layers[0].emitter.poolLimit, 500);
  fs.writeFileSync(path.join(fixture, 'scene.json'), JSON.stringify({ ...oneEmitterScene,
    objects: [largePool, { ...largePool, id: 98, instanceoverride: { rate: 1 } }] }));
  const combinedPools = importProject(fixture, options).manifest;
  assert.equal(combinedPools.version, 102);
  assert.equal(combinedPools.scene.layers.length, 2);
  const oscillator = { name: 'oscillateposition', mask: '1 0.5 0',
    scalemin: 20, scalemax: 35, frequencymin: 0.1, frequencymax: 0.6, phasemin: 0, phasemax: 1 };
  const smallGraph = { ...denseGraph, emitter: [{ ...denseGraph.emitter[0], rate: 1 }],
    operator: [{ name: 'movement' }, oscillator, { name: 'alphafade', fadeintime: 0.1 }] };
  writeFixture('particles/oscillating.json', smallGraph);
  fs.writeFileSync(path.join(fixture, 'scene.json'), JSON.stringify({ ...oneEmitterScene,
    objects: [{ id: 98, particle: 'particles/oscillating.json', instanceoverride: { speed: 2 } }] }));
  const oscillating = importProject(fixture, options).manifest;
  assert.equal(oscillating.version, 49);
  assert.deepEqual(oscillating.scene.layers[0].emitter.oscillatePosition,
    { frequency: [0.1, 0.6], scale: [20, 35], phase: [0, 1], mask: [1, 0.5] });

  const projectedOscillatorFile = 'particles/projected-oscillator.json';
  fs.writeFileSync(path.join(fixture, 'scene.json'), JSON.stringify({ ...oneEmitterScene,
    objects: [{ id: 98, particle: projectedOscillatorFile, origin: '0 0 12', scale: '1 1 2' }] }));
  const projectedOscillatorGraph = mask => ({
    ...smallGraph, flags: 4,
    operator: smallGraph.operator.map(operator =>
      operator.name === 'oscillateposition' ? { ...operator, mask } : operator)
  });
  writeFixture(projectedOscillatorFile, projectedOscillatorGraph('1 0.5 -0.5'));
  const projectedOscillating = importProject(fixture, options).manifest;
  assert.equal(projectedOscillating.version, 127);
  const projectedEmitter = projectedOscillating.scene.layers[0].emitter;
  assert.deepEqual(projectedEmitter.oscillatePosition, oscillating.scene.layers[0].emitter.oscillatePosition);
  assert.equal(projectedEmitter.perspective.positionWaveDepth, -0.5);
  assert.equal(projectedEmitter.perspective.origin, 12);
  assert.equal(projectedEmitter.perspective.scale, 2);
  fs.writeFileSync(path.join(fixture, projectedOscillatorFile), JSON.stringify(projectedOscillatorGraph('1 0.5 0')));
  const zeroDepthOscillating = importProject(fixture, options).manifest;
  assert.equal(zeroDepthOscillating.version, 123);
  const zeroDepthEmitter = zeroDepthOscillating.scene.layers[0].emitter;
  assert.deepEqual(zeroDepthEmitter.oscillatePosition, projectedEmitter.oscillatePosition);
  assert.equal(Object.hasOwn(zeroDepthEmitter.perspective, 'positionWaveDepth'), false);
  fs.writeFileSync(path.join(fixture, projectedOscillatorFile), JSON.stringify(projectedOscillatorGraph('1 0.5 -1.01')));
  assert.throws(() => importProject(fixture, options), /oscillateposition mask/);

  const projectedForceFile = 'particles/projected-forces.json';
  const projectedForceObject = { id: 98, particle: projectedForceFile };
  const projectedForceGraph = {
    ...smallGraph, flags: 4, controlpoint: [{ id: 3, flags: 1 }],
    initializer: [{ name: 'lifetimerandom', min: 1, max: 1 }],
    operator: [{ name: 'movement' }, turbulenceSource, attraction]
  };
  writeFixture(projectedForceFile, projectedForceGraph);
  const saveProjectedForceScene = objects => fs.writeFileSync(path.join(fixture, 'scene.json'),
    JSON.stringify({ ...oneEmitterScene, objects }));
  saveProjectedForceScene([projectedForceObject]);
  const projectedForces = importProject(fixture, options).manifest;
  assert.equal(projectedForces.version, 128);
  assert.deepEqual(projectedForces.scene.layers[0].emitter.turbulence.mask, [1, 0]);
  assert.deepEqual(projectedForces.scene.layers[0].emitter.controlForces[0].target,
    { space: 'pointer', offset: [0, 0] });
  fs.writeFileSync(path.join(fixture, projectedForceFile), JSON.stringify({
    ...projectedForceGraph, operator: [{ name: 'movement' }, { ...turbulenceSource, mask: '1 0 1' }]
  }));
  assert.throws(() => importProject(fixture, options), /turbulence mask must be planar/);
  fs.writeFileSync(path.join(fixture, projectedForceFile), JSON.stringify(projectedForceGraph));
  const anchor = { id: 97, origin: '100 120 0', angles: '0 0 0.3', visible: false };
  saveProjectedForceScene([anchor, { ...projectedForceObject, parent: anchor.id }]);
  const attachedEmitter = importProject(fixture, options).manifest;
  assert.equal(attachedEmitter.version, 129);
  assert.equal(attachedEmitter.scene.nodes[1].parent, 0);
  assert.equal(attachedEmitter.scene.nodes[0].visible, false);
  saveProjectedForceScene([{ ...anchor, origin: '100 120 1' }, { ...projectedForceObject, parent: anchor.id }]);
  assert.throws(() => importProject(fixture, options), /out-of-plane transform/);

  const orderedForceFile = 'particles/ordered-force.json';
  const orderedForceGraph = { ...denseGraph, maxcount: 100,
    initializer: [{ name: 'lifetimerandom', min: 8, max: 10 }],
    operator: [{ name: 'movement' }, oscillator, attraction] };
  const orderedForceObject = { id: 98, particle: orderedForceFile };
  writeFixture(orderedForceFile, orderedForceGraph);
  const saveOrderedForceScene = objects => fs.writeFileSync(path.join(fixture, 'scene.json'),
    JSON.stringify({ ...oneEmitterScene, objects }));
  saveOrderedForceScene([orderedForceObject]);
  const orderedForceManifest = importProject(fixture, options).manifest;
  assert.equal(orderedForceManifest.version, 82);
  const orderedForceEmitter = orderedForceManifest.scene.layers[0].emitter;
  assert.equal(orderedForceEmitter.periodUs, 100000);
  assert.equal(orderedForceEmitter.lifetimeUs[1], 10000000);
  assert.equal(orderedForceEmitter.controlForces[0].afterOscillation, true);
  // Each emitter's staggered live ages cost 30,200 ticks. Four fit only in schema 115.
  saveOrderedForceScene(Array.from({ length: 5 }, (_, index) => ({ ...orderedForceObject, id: 98 + index })));
  assert.throws(() => importProject(fixture, options), /control force and turbulence tick budget exceeded/);
  const partialOrderedForce = importProject(fixture, { ...options, partial: true }).manifest;
  assert.equal(partialOrderedForce.version, 115);
  assert.equal(partialOrderedForce.scene.layers.length, 4);
  saveOrderedForceScene(Array.from({ length: 4 }, (_, index) => ({ ...orderedForceObject, id: 98 + index })));
  fs.writeFileSync(path.join(fixture, orderedForceFile), JSON.stringify({ ...orderedForceGraph,
    operator: [{ name: 'movement' }, attraction, oscillator] }));
  const denseUnorderedForce = importProject(fixture, options).manifest;
  assert.equal(denseUnorderedForce.version, 115);
  assert.equal(denseUnorderedForce.scene.layers.length, 4);
  saveOrderedForceScene([{ ...orderedForceObject, instanceoverride: { rate: 0.1 } }]);
  const legacyForceManifest = importProject(fixture, options).manifest;
  assert.equal(legacyForceManifest.version, 76);
  assert.equal(legacyForceManifest.scene.layers[0].emitter.controlForces[0].afterOscillation, undefined);

  fs.writeFileSync(path.join(fixture, 'scene.json'), JSON.stringify({ ...oneEmitterScene,
    objects: [...oneEmitterScene.objects, { id: 99, particle: 'particles/dense.json' }] }));
  const expandedScene = importProject(fixture, options).manifest;
  assert.equal(expandedScene.version, 79);
  assert.equal(expandedScene.scene.layers.length, 2);
  saveParticleRoots(4, 'particles/dense.json');
  const expandedParticleBudget = importProject(fixture, options).manifest;
  assert.equal(expandedParticleBudget.version, 124);
  assert.deepEqual(admittedRootIds(expandedParticleBudget), [1, 2, 3, 4]);
  assert(expandedParticleBudget.scene.layers.every(layer => layer.emitter.trail === undefined));
  saveParticleRoots(11, 'particles/dense.json');
  assert.throws(() => importProject(fixture, options), /Particle emitter\/candidate budget exceeded/);
  assert.equal(importProject(fixture, partialOptions).manifest.scene.layers.length, 10);

  const largeAnalyticalFile = 'particles/large-analytical.json';
  writeFixture(largeAnalyticalFile, { ...denseGraph, maxcount: 1300, initializer: analyticalLife(5),
    emitter: [{ ...denseGraph.emitter[0], rate: 250 }] });
  const largeAnalyticalRoot = { id: 1, particle: largeAnalyticalFile, visible: { value: false } };
  const saveAnalyticalScene = objects => fs.writeFileSync(path.join(fixture, 'scene.json'),
    JSON.stringify({ ...oneEmitterScene, objects }));
  saveAnalyticalScene([largeAnalyticalRoot, { ...largeAnalyticalRoot, id: 2 },
    { ...largeAnalyticalRoot, id: 3 }, { ...largeAnalyticalRoot, id: 4, visible: true }]);
  assert.throws(() => importProject(fixture, options), /Particle emitter\/candidate budget exceeded/);
  const expandedAnalytical = importProject(fixture, partialOptions).manifest;
  assert.equal(expandedAnalytical.version, 147);
  assert.deepEqual(admittedRootIds(expandedAnalytical), [1, 2, 3]);
  assert(expandedAnalytical.scene.layers.every(layer => expandedAnalytical.scene.nodes[layer.node].visible === false));
  saveAnalyticalScene([{ ...largeAnalyticalRoot, instanceoverride: { count: 0.39 } }]);
  assert.equal(importProject(fixture, options).manifest.version, 93);
  const variableAnalyticalFile = 'particles/variable-analytical.json';
  writeFixture(variableAnalyticalFile, { ...denseGraph, maxcount: 1000, initializer: variableAnalyticalLife(3.99, 4),
    emitter: [{ ...denseGraph.emitter[0], rate: 250 }] });
  saveParticleRoots(3, variableAnalyticalFile);
  const expandedVariableAnalytical = importProject(fixture, options).manifest;
  assert.equal(expandedVariableAnalytical.version, 160);
  assert.deepEqual(admittedRootIds(expandedVariableAnalytical), [1, 2, 3]);

  const appearance = [{ name: 'alphafade', fadeintime: 0.1 },
    { name: 'oscillatealpha', frequencymax: 3, scalemin: 0.2 },
    { name: 'oscillatesize' }];
  const pooledGraph = { ...denseGraph, maxcount: 5, operator: appearance.slice(0, 2) };
  writeFixture('particles/pooled.json', pooledGraph);
  writeFixture('particles/burst.json', { ...pooledGraph, operator: appearance,
    emitter: [{ ...denseGraph.emitter[0], rate: 0, instantaneous: 2 }] });
  const pooledObject = { id: 100, particle: 'particles/pooled.json', solid: true, disablepropagation: false,
    instanceoverride: { count: 0.80000001 }, visible: { user: 'show', value: false } };
  const burstObject = { id: 101, particle: 'particles/burst.json', instanceoverride: null };
  const project = { title: 'Sprite recipe integration fixture', type: 'scene', file: 'scene.json',
    general: { properties: { show: { type: 'bool', value: true } } } };
  fs.writeFileSync(path.join(fixture, 'project.json'), JSON.stringify(project));
  const newScene = { ...oneEmitterScene, objects: [pooledObject, burstObject] };
  fs.writeFileSync(path.join(fixture, 'scene.json'), JSON.stringify(newScene));
  const authoredPlayback = importProject(fixture, options).manifest;
  assert.equal(authoredPlayback.version, 50);
  const [pooled, burst] = authoredPlayback.scene.layers.map(layer => layer.emitter);
  assert.equal(pooled.poolLimit, 4);
  assert.equal(pooled.periodUs, 100000);
  assert.equal(authoredPlayback.scene.nodes[0].visible, true);
  assert.deepEqual(pooled.oscillateAlpha, { frequency: [0, 3], scale: [0.2, 1], phase: [0, 2 * Math.PI] });
  assert.deepEqual(burst.oscillateSize, { frequency: [0, 10], scale: [0.8, 1.2], phase: [0, 2 * Math.PI] });
  assert.equal(burst.burst, 2);
  assert.equal(burst.periodUs, 0);
  assert.equal(burst.poolLimit, undefined);
  const hidden = importProject(fixture, { ...options, sceneSettings: { show: false } }).manifest;
  assert.deepEqual(hidden.scene.layers.map(layer => hidden.scene.nodes[layer.node].id), [100, 101]);
  assert.equal(hidden.scene.nodes[0].visible, false);
  assert(hidden.scene.scripting.users.some(user => user.node === 0 && user.property === 'visible'));
  const saveObjects = objects => fs.writeFileSync(path.join(fixture, 'scene.json'), JSON.stringify({ ...newScene, objects }));
  const projectPath = path.join(fixture, 'project.json');
  const optionsProject = { ...project, general: { properties: { ...project.general.properties,
    mode: { type: 'combo', value: '0', options: [{ value: '0' }, { value: '1' }] },
  } } };
  fs.writeFileSync(projectPath, JSON.stringify(optionsProject));
  const visibilityScript = 'export function init(value) { return value; }';
  const visibility = { value: false, user: { name: 'mode', condition: '1' }, script: visibilityScript };
  saveObjects([{ ...pooledObject, visible: visibility }]);
  const comboHidden = importProject(fixture, options).manifest;
  assert.equal(comboHidden.scene.layers.length, 1);
  assert.equal(comboHidden.scene.nodes[0].visible, false);
  assert.deepEqual(comboHidden.scene.scripting.users[0].setting, visibility);
  const visibleBinding = comboHidden.scene.scripting.bindings.find(binding => binding.property === 'visible');
  assert.equal(comboHidden.scene.scripting.modules.find(module => module.name === visibleBinding.module).source, visibilityScript);
  const comboShown = importProject(fixture, { ...options, sceneSettings: { mode: '1' } }).manifest;
  assert.equal(comboShown.scene.nodes[0].visible, true);
  saveObjects([{ ...pooledObject, visible: { ...visibility, user: { name: 'mode', condition: 'value === "1"' } } }]);
  assert.throws(() => importProject(fixture, options), /Particle visibility setting must resolve to a boolean/);
  fs.writeFileSync(projectPath, JSON.stringify({ ...project, general: { properties: {
    ...project.general.properties,
    particles: { type: 'slider', value: 0.8 },
    tint: { type: 'color', value: '0.25 0.5 1' },
    particleSize: { type: 'slider', value: 1.25 }
  } } }));
  const saveOverride = instanceoverride => saveObjects([{ ...pooledObject, instanceoverride }]);
  const plainOverride = { alpha: 0.5, colorn: '0.25 0.5 1', count: 0.8, rate: 0.5, size: 1.25,
    lifetime: 1.25, speed: 0.75 };
  const readParticle = settings => importProject(fixture, { ...options, ...settings }).manifest;
  saveOverride(plainOverride);
  const plainScene = readParticle().scene;
  saveOverride({
    alpha: { user: 'missingAlpha', value: plainOverride.alpha },
    colorn: { user: 'tint', value: '1 1 1' },
    count: { user: 'particles', value: 0.2 },
    rate: { user: 'missingRate', value: plainOverride.rate },
    size: { user: 'missingSize', value: plainOverride.size },
    lifetime: { user: 'missingLifetime', value: plainOverride.lifetime },
    speed: { user: 'missingSpeed', value: plainOverride.speed }
  });
  const liveTint = readParticle();
  assert.equal(liveTint.version, 150);
  assert.deepEqual(liveTint.scene.layers[0].particleControls, { colorn: [0.25, 0.5, 1] });
  assert.deepEqual(liveTint.scene.layers[0].color, [1, 1, 1]);
  assert.deepEqual(liveTint.scene.layers[0].emitter, plainScene.layers[0].emitter);
  assert(liveTint.scene.scripting.users.some(user => user.node === 0 && user.owner === 'particle' &&
    user.property === 'colorn' && user.setting.user === 'tint'));
  assert(!liveTint.scene.scripting.users.some(user => user.node === 0 && user.property === 'size'));
  const savedParticleSettings = { sceneSettings: { particles: 0.4, tint: [1, 0.5, 0] } };
  const changedParticles = readParticle(savedParticleSettings).scene;
  saveOverride({ ...plainOverride, count: 0.4, colorn: '1 0.5 0' });
  const changedPlain = readParticle(savedParticleSettings).scene;
  assert.deepEqual(changedParticles.layers[0].emitter, changedPlain.layers[0].emitter);
  assert.deepEqual(changedParticles.layers[0].particleControls.colorn, changedPlain.layers[0].color);

  const sizeSource = `export function applyUserProperties(changedUserProperties) {
    thisObject.size = engine.userProperties.particleSize + scriptProperties.sizeIncrement;
  }`;
  const tintSource = `export function update(value) { return new Vec3(value.z, value.x, value.y); }`;
  const tintSourcePath = path.join(fixture, 'particle-tint.js');
  fs.writeFileSync(tintSourcePath, tintSource);
  fixturePaths.push(tintSourcePath);
  saveOverride({ ...plainOverride,
    size: { script: sizeSource, scriptproperties: { sizeIncrement: 0.13 }, value: 1.25 },
    colorn: { user: 'tint', script: 'particle-tint.js', value: '1 1 1' }
  });
  const liveAppearance = readParticle();
  assert.equal(liveAppearance.version, 150);
  const { scripting } = liveAppearance.scene;
  const layer = liveAppearance.scene.layers[0];
  assert.deepEqual(layer.particleControls, { size: 1.25, colorn: [0.25, 0.5, 1] });
  assert.deepEqual(layer.emitter.size.map(pair => pair.map(length => length * 1.25)), plainScene.layers[0].emitter.size);
  const appearanceBindings = scripting.bindings.filter(binding => binding.owner === 'particle');
  assert.deepEqual(appearanceBindings.map(({ node, property }) => [node, property]), [[0, 'colorn'], [0, 'size']]);
  assert.deepEqual(appearanceBindings[1].overrides, { sizeIncrement: 0.13 });
  assert.deepEqual(appearanceBindings.map(binding => scripting.modules.find(module => module.name === binding.module).source),
    [tintSource, sizeSource]);
  assert(!liveAppearance.warnings.some(warning => /instanceoverride[. ](?:size|colorn)/.test(warning)));

  saveOverride({ size: { user: 'particleSize' } });
  const zero = readParticle({ sceneSettings: { particleSize: 0 } });
  assert.deepEqual(zero.scene.layers[0].particleControls, { size: 0 });
  assert(zero.scene.layers[0].emitter.size[0][0] > 0);
  assert(zero.scene.scripting.users.some(user => user.owner === 'particle' && user.property === 'size'));

  const rateSource = 'export function update(value) { return value * 0.5; }';
  const lifetimeSource = 'export function init(value) { return value; }';
  saveOverride({ ...plainOverride, rate: 2, lifetime: 1 });
  const fastestTiming = readParticle();
  saveOverride({ ...plainOverride,
    rate: { script: rateSource, value: 0.5 },
    lifetime: { script: lifetimeSource, user: 'particles', value: 1 }
  });
  const liveTiming = readParticle();
  assert.equal(liveTiming.version, 152);
  assert.equal(liveTiming.scene.layers[0].particleRateCeiling, 2);
  assert.deepEqual(liveTiming.scene.layers[0].particleControls, { rate: 0.5, lifetime: 0.8 });
  assert.deepEqual(liveTiming.scene.layers[0].emitter, fastestTiming.scene.layers[0].emitter);
  assert.deepEqual(liveTiming.scene.scripting.bindings.filter(binding => binding.owner === 'particle')
    .map(({ property }) => property), ['rate', 'lifetime']);
  assert.deepEqual(liveTiming.scene.scripting.users.find(binding => binding.owner === 'particle'), {
    node: 0, owner: 'particle', property: 'lifetime', setting: { user: 'particles', value: 0.8 }
  });
  const stoppedTiming = readParticle({ sceneSettings: { particles: 0 } });
  assert.equal(stoppedTiming.scene.layers[0].particleControls.lifetime, 0);
  assert.deepEqual(stoppedTiming.scene.layers[0].emitter, fastestTiming.scene.layers[0].emitter);
  const pooledPath = path.join(fixture, pooledObject.particle);
  fs.writeFileSync(pooledPath, JSON.stringify({ ...pooledGraph,
    emitter: [{ ...pooledGraph.emitter[0], audioprocessingmode: 3 }] }));
  const liveAudioTiming = readParticle();
  assert.equal(liveAudioTiming.version, 173);
  assert.deepEqual(liveAudioTiming.scene.layers[0],
    { ...liveTiming.scene.layers[0], particleAudio: { mode: 3, frequencyMin: 0, frequencyMax: 15, bounds: [0, 1],
      exponent: 1 } });
  assert.deepEqual(liveAudioTiming.scene.scripting, liveTiming.scene.scripting);
  saveOverride({ ...plainOverride, rate: 0 });
  const staticSilence = readParticle();
  assert.equal(staticSilence.scene.layers[0].emitter.periodUs, 0);
  assert.equal(staticSilence.scene.layers[0].particleAudio, undefined);
  fs.writeFileSync(pooledPath, JSON.stringify(pooledGraph));
  saveOverride({ ...plainOverride, lifetime: { script: lifetimeSource, value: plainOverride.lifetime } });
  assert.throws(() => readParticle(), /outside the live multiplier range/);
  assert.deepEqual(readParticle({ partial: true }).scene, plainScene);

  const rateFile = 'particles/live-rate.json';
  const replaceGraph = (file, contents) => fs.writeFileSync(path.join(fixture, file), JSON.stringify(contents));
  const variableLifeGraph = { ...pooledGraph, maxcount: 700,
    initializer: [{ name: 'lifetimerandom', min: 4, max: 8 }],
    emitter: [{ ...pooledGraph.emitter[0], rate: 40 }] };
  const rateObject = { ...pooledObject, particle: rateFile,
    instanceoverride: { rate: { script: rateSource, value: 1.5 } } };
  saveObjects([rateObject]);
  writeFixture(rateFile, variableLifeGraph);
  const wideRate = readParticle();
  const wideLayer = wideRate.scene.layers[0];
  assert.equal(wideRate.version, 152);
  assert.equal(wideLayer.particleRateCeiling, 2);
  assert.deepEqual(wideLayer.particleControls, { rate: 1.5 });
  assert.equal(wideLayer.emitter.periodUs, 12500);
  assert.equal(wideLayer.emitter.poolLimit, undefined);

  replaceGraph(rateFile, { ...variableLifeGraph, maxcount: 600 });
  assert.throws(() => readParticle(), /outside the live multiplier range \[0, 1\]/);
  assert.equal(readParticle({ partial: true }).scene.layers[0].emitter.periodUs, 16667);
  const baseRateObject = { ...rateObject, instanceoverride: { rate: { script: rateSource, value: 1 } } };
  saveObjects([baseRateObject]);
  const poolFallback = readParticle();
  assert.equal(poolFallback.version, 151);
  assert.equal(poolFallback.scene.layers[0].particleRateCeiling, undefined);
  assert.equal(poolFallback.scene.layers[0].emitter.periodUs, 25000);

  replaceGraph(rateFile, variableLifeGraph);
  const reserveFile = 'particles/reserved-rate.json';
  writeFixture(reserveFile, { ...variableLifeGraph, maxcount: 1200, initializer: analyticalLife(6),
    emitter: [{ ...pooledGraph.emitter[0], rate: 200 }] });
  saveObjects([1, 2, 3].map(id => ({ id, particle: reserveFile })).concat(baseRateObject));
  const aggregateFallback = readParticle();
  assert.equal(aggregateFallback.version, 151);
  assert.equal(aggregateFallback.scene.layers[3].particleRateCeiling, undefined);
  assert.equal(aggregateFallback.scene.layers[3].emitter.periodUs, 25000);

  const timedTrailFile = 'particles/live-rate-trail.json';
  const timedTrailGraph = { ...pooledGraph, maxcount: 90,
    emitter: [{ ...pooledGraph.emitter[0], rate: 5 }],
    initializer: analyticalLife(9), renderer: [trailRenderer],
    operator: [{ name: 'movement' }, turbulenceSource] };
  const timedTrailObject = { ...pooledObject, particle: timedTrailFile,
    instanceoverride: {
      rate: { script: rateSource, value: 1.5 },
      lifetime: { script: lifetimeSource, value: 0.75 }
    } };
  writeFixture(timedTrailFile, timedTrailGraph);
  saveObjects([timedTrailObject]);
  const timedTrail = readParticle();
  const timedTrailLayer = timedTrail.scene.layers[0];
  assert.equal(timedTrail.version, 169);
  assert.equal(timedTrailLayer.particleRateCeiling, 2);
  assert.deepEqual(timedTrailLayer.particleControls, { rate: 1.5, lifetime: 0.75 });
  assert.deepEqual(timedTrailLayer.emitter.trail, trail);
  assert.deepEqual(timedTrailLayer.emitter.turbulence.mask, [1, 0]);
  assert.equal(timedTrailLayer.emitter.periodUs, 100_000);
  assert.deepEqual(timedTrailLayer.emitter.lifetimeUs, [9_000_000, 9_000_000]);
  assert.equal(timedTrailLayer.emitter.poolLimit, undefined);
  const timedTrailBindings = timedTrail.scene.scripting.bindings.filter(binding => binding.owner === 'particle');
  assert.deepEqual(timedTrailBindings.map(({ node, property }) => [node, property]), [[0, 'rate'], [0, 'lifetime']]);
  assert.deepEqual(timedTrailBindings.map(binding =>
    timedTrail.scene.scripting.modules.find(module => module.name === binding.module).source), [rateSource, lifetimeSource]);

  replaceGraph(timedTrailFile, { ...timedTrailGraph, controlpoint: [{ id: 0, flags: 1 }] });
  assert.throws(() => readParticle(), /outside the live multiplier range \[0, 1\]/);
  saveObjects([{ ...timedTrailObject, instanceoverride: { ...timedTrailObject.instanceoverride,
    rate: { script: rateSource, value: 0.75 } } }]);
  const externalTimedTrail = readParticle();
  const externalTimedTrailLayer = externalTimedTrail.scene.layers[0];
  assert(externalTimedTrail.version < 169);
  assert.equal(externalTimedTrailLayer.particleRateCeiling, undefined);
  assert.deepEqual(externalTimedTrailLayer.particleControls, { rate: 0.75, lifetime: 0.75 });
  assert.equal(externalTimedTrailLayer.emitter.periodUs, 200_000);

  // Turbulence fits at six births per second, but doubles past the step limit at twelve.
  replaceGraph(timedTrailFile, { ...timedTrailGraph, maxcount: 120,
    emitter: [{ ...timedTrailGraph.emitter[0], rate: 6 }], initializer: analyticalLife(10) });
  saveObjects([timedTrailObject]);
  assert.throws(() => readParticle(), /outside the live multiplier range \[0, 1\]/);
  saveObjects([{ ...timedTrailObject, instanceoverride: { ...timedTrailObject.instanceoverride,
    rate: { script: rateSource, value: 0.75 } } }]);
  const boundedTimedTrail = readParticle();
  const boundedTimedTrailLayer = boundedTimedTrail.scene.layers[0];
  assert.equal(boundedTimedTrail.version, 168);
  assert.equal(boundedTimedTrailLayer.particleRateCeiling, undefined);
  assert.deepEqual(boundedTimedTrailLayer.particleControls, { rate: 0.75, lifetime: 0.75 });
  assert.equal(boundedTimedTrailLayer.emitter.periodUs, 166_667);

  const highCadenceTrailFile = 'particles/high-cadence-trail.json';
  const highCadenceTrailGraph = { ...fastTrailGraph, material: pooledGraph.material, maxcount: 1500,
    emitter: [{ ...fastTrailGraph.emitter[0], rate: 15_000 }],
    initializer: [...analyticalLife(0.02), fastTrailGraph.initializer[1]] };
  const highCadenceTrailObject = { id: 100, particle: highCadenceTrailFile };
  writeFixture(highCadenceTrailFile, highCadenceTrailGraph);
  saveObjects([highCadenceTrailObject]);
  const staticHighCadenceTrail = readParticle();
  const staticHighCadenceLayer = staticHighCadenceTrail.scene.layers[0];
  assert.equal(staticHighCadenceTrail.version, 170);
  assert.equal(staticHighCadenceLayer.emitter.rateHz, 15_000);
  assert.equal(staticHighCadenceLayer.emitter.periodUs, 66);
  assert.deepEqual(staticHighCadenceLayer.emitter.lifetimeUs, [20_000, 20_000]);
  assert.deepEqual(staticHighCadenceLayer.emitter.velocity, fastTrail.emitter.velocity);
  assert.deepEqual(staticHighCadenceLayer.emitter.trail, fastTrail.emitter.trail);
  assert.equal(staticHighCadenceLayer.particleRateCeiling, undefined);

  saveObjects([{ ...highCadenceTrailObject, instanceoverride: { rate: { script: rateSource, value: 1 } } }]);
  const liveHighCadenceTrail = readParticle();
  const liveHighCadenceLayer = liveHighCadenceTrail.scene.layers[0];
  assert.equal(liveHighCadenceTrail.version, 170);
  assert.equal(liveHighCadenceLayer.emitter.rateHz, 30_000);
  assert.equal(liveHighCadenceLayer.emitter.periodUs, 33);
  assert.equal(liveHighCadenceLayer.particleRateCeiling, 2);
  assert.deepEqual(liveHighCadenceLayer.particleControls, { rate: 1 });

  // The 30 kHz reservation fits 1023 births. Using the floored period would exceed the cap.
  replaceGraph(highCadenceTrailFile, { ...highCadenceTrailGraph, initializer: analyticalLife(0.0341) });
  const nearCapacityTrailLayer = readParticle().scene.layers[0];
  assert.equal(nearCapacityTrailLayer.emitter.rateHz, 30_000);
  assert.equal(nearCapacityTrailLayer.particleRateCeiling, 2);
  assert.equal(nearCapacityTrailLayer.emitter.poolLimit, undefined);

  replaceGraph(highCadenceTrailFile, { ...highCadenceTrailGraph, initializer: analyticalLife(0.06) });
  const largeLiveTrail = readParticle();
  assert.equal(largeLiveTrail.version, 172);
  assert.equal(largeLiveTrail.scene.layers[0].emitter.rateHz, 30_000);
  assert.equal(largeLiveTrail.scene.layers[0].particleRateCeiling, 2);
  assert.deepEqual(largeLiveTrail.scene.layers[0].particleControls, { rate: 1 });

  saveObjects([highCadenceTrailObject]);
  replaceGraph(highCadenceTrailFile, { ...highCadenceTrailGraph, initializer: analyticalLife(0.1) });
  const largeFixedTrail = readParticle();
  assert.equal(largeFixedTrail.version, 172);
  assert.equal(largeFixedTrail.scene.layers[0].emitter.poolLimit, undefined);
  replaceGraph(highCadenceTrailFile, { ...highCadenceTrailGraph, maxcount: 5000, initializer: analyticalLife(0.3) });
  assert.throws(() => readParticle(), /4096-sprite core bound/);
  replaceGraph(highCadenceTrailFile, { ...highCadenceTrailGraph,
    emitter: [{ ...highCadenceTrailGraph.emitter[0], rate: 30_001 }] });
  assert.throws(() => readParticle(), /sprite trail rate/);

  const saturatedTrail = maxcount => ({ ...highCadenceTrailGraph, maxcount,
    initializer: [...variableAnalyticalLife(0.08, 0.1), fastTrailGraph.initializer[1]] });
  for (const [pool, version] of [[512, 170], [513, 171], [1024, 171], [1025, 172]]) {
    const source = saturatedTrail(pool);
    const recipe = normalizeSpriteRecipe(fastTrailObject,
      fastTrailDefinition({ ...source, material: boxMaterial }));
    assert.equal(recipe.reserve, pool);
    replaceGraph(highCadenceTrailFile, source);
    const imported = readParticle();
    assert.equal(imported.version, version);
    const { emitter } = imported.scene.layers[0];
    assert.equal(emitter.poolLimit, pool);
    assert.equal(emitter.rateHz, 15_000);
    assert.equal(emitter.periodUs, 66);
    assert.deepEqual(emitter.lifetimeUs, [80_000, 100_000]);
    assert.deepEqual(emitter.trail, fastTrail.emitter.trail);
  }

  const maximumTrail = { ...saturatedTrail(4096),
    initializer: [...variableAnalyticalLife(0.28, 0.3), fastTrailGraph.initializer[1]] };
  replaceGraph(highCadenceTrailFile, maximumTrail);
  saveObjects([highCadenceTrailObject, { ...highCadenceTrailObject, id: 101 }]);
  const largeTrailScene = readParticle();
  assert.equal(largeTrailScene.version, 172);
  assert.deepEqual(largeTrailScene.scene.layers.map(layer => layer.emitter.poolLimit), [4096, 4096]);
  saveObjects([highCadenceTrailObject, { ...highCadenceTrailObject, id: 101 }, { ...highCadenceTrailObject, id: 102 }]);
  assert.throws(() => readParticle(), /candidate budget exceeded/);

  saveObjects([highCadenceTrailObject]);
  replaceGraph(highCadenceTrailFile, { ...saturatedTrail(1025),
    operator: [{ name: 'movement' }, turbulenceSource] });
  assert.throws(() => readParticle(), /1024-sprite core bound/);
  replaceGraph(highCadenceTrailFile, { ...maximumTrail,
    emitter: [{ ...maximumTrail.emitter[0], rate: 2000 }], initializer: analyticalLife(1) });
  assert.throws(() => readParticle(), /1024-sprite core bound/);

  saveObjects([{ ...pooledObject, particle: 'particles/missing.json', instanceoverride: {
    size: { value: 1, script: sizeSource }
  } }, burstObject]);
  const omittedAppearance = readParticle({ partial: true });
  assert.deepEqual(admittedRootIds(omittedAppearance), [101]);
  assert(!omittedAppearance.scene.scripting?.bindings.some(binding => binding.owner === 'particle'));
  assert.equal(omittedAppearance.version, 50);

  saveOverride({ ...plainOverride, size: { script: 'export const invalid = 1;', value: plainOverride.size } });
  assert.throws(() => readParticle(), /needs --partial/);
  assert.deepEqual(readParticle({ partial: true }).scene, plainScene);

  saveOverride({ ...plainOverride, alpha: { script: 'export function update() { return 1; }',
    value: plainOverride.alpha, scriptproperties: {} }, rate: { animation: {}, value: plainOverride.rate } });
  assert.throws(() => readParticle(), /script|animation|timeline|dynamic/i);
  const partialParticle = readParticle({ partial: true });
  assert.deepEqual(partialParticle.scene, plainScene);
  for (const key of ['alpha', 'rate']) {
    assert(partialParticle.warnings.some(warning => warning.includes('instanceoverride ' + key) &&
      warning.includes('Importing its initial value only.')));
  }

  saveOverride({ count: { user: 'missingCount' } });
  assert.throws(() => readParticle(), /count/i);
  saveOverride({ count: { user: 'particles', value: 0.8, unsupported: true } });
  assert.throws(() => readParticle(), /unsupported|count/i);
  saveOverride({ size: { user: 'missingSize', value: 1000 } });
  assert.throws(() => readParticle(), /scaled size/);
  fs.writeFileSync(projectPath, JSON.stringify(project));

  const mixedFile = 'particles/mixed.json';
  const mixedGraph = { ...pooledGraph, starttime: 1.5,
    emitter: [{ ...denseGraph.emitter[0], rate: 10, instantaneous: 2 }] };
  writeFixture(mixedFile, mixedGraph);
  const mixedObject = { ...pooledObject, particle: mixedFile, instanceoverride: { count: 0.8, rate: 0.5 } };
  saveObjects([mixedObject]);
  const mixedPlayback = importProject(fixture, options).manifest;
  assert.equal(mixedPlayback.version, 71);
  assert.equal(mixedPlayback.scene.nodes[0].visible, true);
  const mixed = mixedPlayback.scene.layers[0].emitter;
  assert.equal(mixed.burst, 2);
  assert.equal(mixed.periodUs, 200000);
  assert.equal(mixed.poolLimit, 4);
  assert.equal(mixed.style.warmupUs, 1500000);
  saveObjects([mixedObject, burstObject]);
  const hiddenMixed = importProject(fixture, { ...options, sceneSettings: { show: false } }).manifest;
  assert.equal(hiddenMixed.version, 71);
  assert.deepEqual(hiddenMixed.scene.layers.map(layer => hiddenMixed.scene.nodes[layer.node].id), [100, 101]);
  assert.equal(hiddenMixed.scene.nodes[0].visible, false);
  saveObjects([{ ...mixedObject, instanceoverride: { rate: 0 } }]);
  const mixedRateDisabled = importProject(fixture, options).manifest;
  assert.equal(mixedRateDisabled.version, 50);
  assert.equal(mixedRateDisabled.scene.layers[0].emitter.periodUs, 0);
  assert.equal(mixedRateDisabled.scene.layers[0].emitter.burst, 2);
  saveObjects([{ ...mixedObject, instanceoverride: { count: 0.2 } }]);
  assert.throws(() => importProject(fixture, options), /instantaneous emission exceeds source pool/);
  saveObjects([{ ...burstObject, instanceoverride: { count: 0.2 } }]);
  assert.throws(() => importProject(fixture, options), /instantaneous emission exceeds source pool/);
  saveObjects([{ ...burstObject, instanceoverride: { size: 90 } }]);
  assert.throws(() => importProject(fixture, options), /Sprite texture aspect exceeds size limits/);
  saveObjects([{ ...burstObject, instanceoverride: { size: 190 } }]);
  assert.throws(() => importProject(fixture, options), /animated particle width exceeds 4096/);
  saveObjects([{ ...pooledObject, visible: true, instanceoverride: { count: 0 } }]);
  const emptyPool = importProject(fixture, options).manifest;
  assert.equal(emptyPool.version, 50);
  assert.equal(emptyPool.scene.layers[0].emitter.poolLimit, 0);
  saveObjects([{ ...burstObject, particle: 'particles/transitions.json' }]);
  const changes = [
    { name: 'sizechange', starttime: 0.7 },
    { name: 'alphachange', starttime: 0.1, endvalue: 0.3 },
    { name: 'colorchange', startvalue: '0 1 1', endtime: 2 }
  ];
  writeFixture('particles/transitions.json', { ...denseGraph, operator: changes });
  const transitions = importProject(fixture, options).manifest;
  assert.equal(transitions.version, 51);
  const change = transitions.scene.layers[0].emitter;
  assert.deepEqual(change.sizeChange, { time: [0.7, 1], start: [1], end: [0] });
  assert.deepEqual(change.alphaChange, { time: [0.1, 1], start: [1], end: [0.3] });
  assert.deepEqual(change.colorChange, { time: [0, 2], start: [0, 1, 1], end: [1, 1, 1] });
  fs.writeFileSync(path.join(fixture, 'particles/transitions.json'),
    JSON.stringify({ ...denseGraph, operator: [...changes, { name: 'alphafade' }] }));
  const combinedAlpha = importProject(fixture, options).manifest;
  assert.equal(combinedAlpha.version, 98);
  assert.deepEqual(combinedAlpha.scene.layers[0].emitter.alphaChange, change.alphaChange);
  assert.deepEqual(combinedAlpha.scene.layers[0].emitter.style.lifetimeFade, [0.5, 0.5]);

  const growing = { name: 'sizechange', endtime: 0.5, startvalue: 0, endvalue: 1 };
  const shrinking = { name: 'sizechange', starttime: 0.5 };
  const unifiedGraph = { ...denseGraph,
    initializer: [...denseGraph.initializer.filter(entry => entry.name !== 'sizerandom'),
      { name: 'sizerandom', min: 10, max: 20, exponent: 5 },
      { name: 'alpharandom', min: 0.25, max: 0.75, exponent: 0.5 }],
    operator: [shrinking, growing] };
  const replaceTransitions = graph => fs.writeFileSync(path.join(fixture, 'particles/transitions.json'),
    JSON.stringify(graph));
  replaceTransitions(unifiedGraph);
  const extended = importProject(fixture, options).manifest;
  assert.equal(extended.version, 54);
  const extendedEmitter = extended.scene.layers[0].emitter;
  assert.equal(extendedEmitter.sizeExponent, 5);
  assert.equal(extendedEmitter.alphaExponent, 0.5);
  assert.deepEqual(extendedEmitter.sizeChange, { time: [0.5, 1], start: [1], end: [0] });
  assert.deepEqual(extendedEmitter.additionalSizeChanges, [{ time: [0, 0.5], start: [0], end: [1] }]);
  replaceTransitions({ ...unifiedGraph,
    operator: [{ ...growing, startvalue: 65 }, { ...shrinking, endvalue: 65 }] });
  assert.equal(importProject(fixture, options).manifest.version, 54);
  for (const [operator, expected] of [
    [[{ ...shrinking, starttime: 0.4 }, growing], /size change windows overlap/],
    [[{ ...shrinking, startvalue: 0 }, growing], /must meet at scale 1/],
    [[growing, { name: 'oscillatesize' }, shrinking], /sizechange must precede oscillatesize/],
    [[growing, growing, growing, growing, growing], /repeats sizechange too many times/],
    [[{ ...growing, startvalue: 205 }, shrinking], /animated particle width exceeds 4096/],
    [[growing, { ...shrinking, endvalue: 103 }], /Sprite texture aspect exceeds size limits/]
  ]) {
    replaceTransitions({ ...unifiedGraph, operator });
    assert.throws(() => importProject(fixture, options), expected);
  }

  const childFile = 'particles/event-glow.json';
  const parentFile = 'particles/event-parent.json';
  const childLink = { id: 800, name: childFile, type: 'eventspawn', maxcount: 5, scale: '1.5 2 1',
    flags: 0, probability: 1, angles: '0 0 0' };
  const childGraph = {
    ...graph,
    material: 'materials/sparse-pass.json',
    maxcount: 2,
    emitter: [{ ...graph.emitter[0], rate: 0, instantaneous: 2 }],
    initializer: [{ name: 'alpharandom', min: 0.6, max: 0.5, exponent: 1 }]
  };
  const eventParentGraph = { ...pooledGraph, children: [childLink] };
  writeFixture(childFile, childGraph);
  writeFixture(parentFile, eventParentGraph);
  saveObjects([{ id: 102, particle: parentFile }]);
  const acceptedEvent = importProject(fixture, options).manifest;
  assert.equal(acceptedEvent.version, 52);
  const [eventLayer] = acceptedEvent.scene.layers;
  assert.equal(eventLayer.emitter.poolLimit, 5);
  assert.equal(eventLayer.particleChildren.length, 1);
  const [eventChild] = eventLayer.particleChildren;
  assert.deepEqual(Object.keys(eventChild).sort(), ['asset', 'blend', 'emitter', 'scale']);
  assert.equal(eventChild.asset, eventLayer.asset);
  assert.equal(eventChild.blend, 'lighter');
  assert.deepEqual(eventChild.scale, [1.5, 2]);
  assert.equal(eventChild.emitter.seed, 800);
  assert.equal(eventChild.emitter.burst, 2);
  assert.equal(eventChild.emitter.periodUs, 0);
  assert.deepEqual(eventChild.emitter.size, [[20, 40], [20, 40]]);
  assert.deepEqual(eventChild.emitter.alpha, [0.5, 0.6]);
  const tiltRotation = { name: 'rotationrandom', min: [0, Math.PI / 2, 0], max: [0, Math.PI / 2, 0] };
  const withTilt = graph => ({ ...graph, initializer: [...(graph.initializer ?? []), tiltRotation] });
  const spriteTilt = { rotation: [[0, 90], [0, 90]], velocity: [[0, 0], [0, 0]],
    acceleration: [0, 0], drag: 0 };
  const tiltedParent = withTilt(pooledGraph);
  replaceGraph(parentFile, withTilt(eventParentGraph));
  replaceGraph(childFile, { ...childGraph, renderer: [trailRenderer] });
  const projectedEventObject = { id: 102, particle: parentFile, angles: '-1.0472 0 0.2', scale: '2 3 2' };
  saveObjects([projectedEventObject]);
  const projectedEvent = importProject(fixture, options).manifest;
  assert.equal(projectedEvent.version, 176);
  assert.deepEqual(projectedEvent.scene.layers[0].particleProjection, [-1.0472, 0, 2]);
  assert.deepEqual(projectedEvent.scene.layers[0].emitter.spriteTilt, spriteTilt);
  assert.deepEqual(projectedEvent.scene.layers[0].particleChildren[0].emitter.trail, trail);
  const [projectedNode] = projectedEvent.scene.nodes;
  assert.deepEqual([projectedNode.scaleX, projectedNode.scaleY, projectedNode.angle], [2, 3, .2 * 180 / Math.PI]);
  assert(!projectedEvent.warnings.some(warning => warning.includes('flattened to 2D')));
  replaceGraph(childFile, withTilt(childGraph));
  assert.throws(() => importProject(fixture, options), /children without sprite tilt/);
  replaceGraph(childFile, childGraph);
  saveObjects([{ id: 102, particle: parentFile }]);
  for (const [source, version, worldSpace] of [
    [tiltedParent, 165, undefined],
    [{ ...tiltedParent, flags: 1 }, 174, true],
    [withTilt(eventParentGraph), 174, undefined],
    [{ ...withTilt(eventParentGraph), flags: 1 }, 174, true]
  ]) {
    replaceGraph(parentFile, source);
    const { version: importedVersion, scene } = importProject(fixture, options).manifest;
    assert.equal(importedVersion, version);
    assert.equal(scene.layers[0].particleWorldSpace, worldSpace);
    assert.deepEqual(scene.layers[0].emitter.spriteTilt, spriteTilt);
  }
  replaceGraph(childFile, withTilt(childGraph));
  for (const type of ['static', 'eventspawn', 'eventfollow']) {
    replaceGraph(parentFile, { ...eventParentGraph, children: [{ ...childLink, type }] });
    const { version, scene } = importProject(fixture, options).manifest;
    assert.equal(version, 174);
    assert.equal(scene.layers[0].emitter.spriteTilt, undefined);
    assert.deepEqual(scene.layers[0].particleChildren[0].emitter.spriteTilt, spriteTilt);
  }
  replaceGraph(parentFile, { ...withTilt(eventParentGraph), renderer: [] });
  assert.throws(() => importProject(fixture, options), /tilt requires an orthographic screen-facing sprite/);
  replaceGraph(parentFile, eventParentGraph);
  replaceGraph(childFile, childGraph);
  const frontFaceMaterial = 'materials/front-face.json';
  const frontFacePass = pass('sample', 'additive');
  frontFacePass.passes[0].cullmode = 'normal';
  writeFixture(frontFaceMaterial, frontFacePass);
  replaceGraph(childFile, { ...childGraph, material: frontFaceMaterial });
  const frontFaceChild = importProject(fixture, options).manifest;
  assert.equal(frontFaceChild.version, 149);
  assert.equal(frontFaceChild.scene.layers[0].emitter.frontFaceOnly, undefined);
  assert.equal(frontFaceChild.scene.layers[0].particleChildren[0].emitter.frontFaceOnly, true);
  replaceGraph(childFile, childGraph);
  saveObjects([{ id: 102, particle: parentFile, instanceoverride: { alpha: 2 } }]);
  const gainRoot = importProject(fixture, options).manifest;
  assert.equal(gainRoot.version, 149);
  assert.equal(gainRoot.scene.layers[0].alpha, 1);
  assert.equal(gainRoot.scene.layers[0].emitter.alphaGain, 2);
  assert.equal(gainRoot.scene.layers[0].particleChildren[0].emitter.alphaGain, undefined);
  saveObjects([{ id: 102, particle: parentFile }]);
  replaceGraph(parentFile, { ...eventParentGraph, renderer: [], material: null });
  const simulatedGroup = importProject(fixture, options).manifest;
  assert.equal(simulatedGroup.version, 101);
  const [simulatedLayer] = simulatedGroup.scene.layers;
  assert.equal(simulatedLayer.particleChildrenOnly, true);
  assert.equal(simulatedLayer.emitter.periodUs, eventLayer.emitter.periodUs);
  assert.deepEqual(simulatedLayer.particleChildren[0], eventChild);
  assert.equal(simulatedLayer.asset, simulatedLayer.particleChildren[0].asset);
  const emptyParent = { ...eventParentGraph, renderer: [], material: null, emitter: [], initializer: [],
    operator: [], starttime: 1 };
  replaceGraph(parentFile, emptyParent);
  assert.throws(() => importProject(fixture, options), /empty parent emitter requires Static children/);
  replaceGraph(parentFile, { ...emptyParent, children: [{ id: childLink.id, name: childFile }] });
  const staticGroup = importProject(fixture, options).manifest;
  assert.equal(staticGroup.version, 101);
  const [staticLayer] = staticGroup.scene.layers;
  assert.equal(staticLayer.particleChildrenOnly, true);
  assert.equal(staticLayer.emitter.periodUs, 0);
  assert.equal(staticLayer.emitter.style.warmupUs, 1000000);
  assert.equal(staticLayer.particleChildren[0].mode, 'static');
  assert.equal(staticGroup.assets.length, 1);
  replaceGraph(parentFile, { ...emptyParent, children: [] });
  assert.throws(() => importProject(fixture, options), /rendererless particle groups require children/);
  replaceGraph(parentFile, eventParentGraph);
  replaceGraph(childFile, { ...childGraph, flags: 1 });
  for (const objects of [
    [{ id: 102, particle: parentFile }],
    [{ id: 102, particle: parentFile, parent: 103 }, { id: 103, origin: '100 200 0' }],
    [{ id: 102, name: 'spawn source', particle: parentFile }, { id: 103,
      visible: { value: true, script: `export function update(value) {
        thisScene.getLayer('spawn source').origin.x += 1;
        return value;
      }` } }]
  ]) {
    saveObjects(objects);
    const { version, scene } = importProject(fixture, options).manifest;
    assert.equal(version, 177);
    assert.deepEqual(scene.layers[0].particleChildren, [{ ...eventChild, worldSpace: true }]);
    if (objects[1]?.visible)
      assert(scene.scripting.bindings.some(binding => binding.node === 1 && binding.property === 'visible'));
  }
  replaceGraph(childFile, { ...childGraph, flags: 3 });
  saveObjects([projectedEventObject]);
  const projectedWorldSpaceSpawn = importProject(fixture, options).manifest;
  assert.equal(projectedWorldSpaceSpawn.version, 177);
  const [projectedWorldSpaceLayer] = projectedWorldSpaceSpawn.scene.layers;
  assert.deepEqual(projectedWorldSpaceLayer.particleProjection, [-1.0472, 0, 2]);
  assert.deepEqual(projectedWorldSpaceLayer.particleChildren, [{ ...eventChild, worldSpace: true }]);
  saveObjects([{ ...projectedEventObject, visible: false }, { id: 103, particle: parentFile }]);
  const disabledProjectedSpawn = importProject(fixture, options).manifest;
  assert.deepEqual(disabledProjectedSpawn.scene.layers.map(layer => layer.node), [1]);
  assert(!disabledProjectedSpawn.warnings.some(warning => warning.includes('flattened to 2D')));
  saveObjects([{ id: 102, particle: parentFile }]);
  replaceGraph(childFile, { ...childGraph,
    initializer: [{ ...childGraph.initializer[0], exponent: 2 }] });
  const extendedChild = importProject(fixture, options).manifest;
  assert.equal(extendedChild.version, 54);
  assert.equal(extendedChild.scene.layers[0].emitter.alphaExponent, undefined);
  assert.equal(extendedChild.scene.layers[0].particleChildren[0].emitter.alphaExponent, 2);
  replaceGraph(childFile, { ...childGraph, operator: [{ name: 'angularmovement', force: [0, 0, Math.PI] }] });
  const rotatingChild = importProject(fixture, options).manifest;
  assert.equal(rotatingChild.version, 57);
  assert.equal(rotatingChild.scene.layers[0].emitter.angularMotion, undefined);
  assert.deepEqual(rotatingChild.scene.layers[0].particleChildren[0].emitter.angularMotion,
    { velocity: [0, 0], acceleration: 180, drag: 0 });
  replaceGraph(childFile, childGraph);

  const followLink = { id: 800, name: childFile, type: 'eventfollow', scale: '1.5 2 1',
    origin: '6 -9 0', angles: '0 0 -45', controlpointstartindex: 0 };
  replaceGraph(parentFile, { ...eventParentGraph, children: [followLink] });
  const acceptedFollow = importProject(fixture, options).manifest;
  assert.equal(acceptedFollow.version, 53);
  assert.deepEqual(acceptedFollow.scene.layers[0].particleChildren, [
    { ...eventChild, mode: 'eventfollow', offset: [6, -9], angle: -45 }
  ]);
  replaceGraph(parentFile, { ...eventParentGraph, children: [{ ...followLink, type: 'eventspawn' }] });
  const transformedSpawn = importProject(fixture, options).manifest;
  assert.equal(transformedSpawn.version, 53);
  assert.deepEqual(transformedSpawn.scene.layers[0].particleChildren, [
    { ...eventChild, offset: [6, -9], angle: -45 }
  ]);
  replaceGraph(parentFile, { ...eventParentGraph, children: [followLink], maxcount: 20 });
  assert.equal(importProject(fixture, options).manifest.version, 53);
  replaceGraph(parentFile, { ...eventParentGraph, children: [followLink], maxcount: 21 });
  assert.throws(() => importProject(fixture, options), /maxcount does not cover the parent reservation/);

  const staticLink = { ...childLink, type: 'static', maxcount: 0 };
  replaceGraph(parentFile, { ...eventParentGraph, children: [staticLink] });
  const staticGraph = { ...pooledGraph, starttime: 2, maxcount: 90,
    emitter: [{ ...pooledGraph.emitter[0], rate: 100 }],
    initializer: [{ name: 'lifetimerandom', min: 6, max: 9 }] };
  replaceGraph(childFile, staticGraph);
  const acceptedStatic = importProject(fixture, options).manifest;
  assert.equal(acceptedStatic.version, 53);
  const [staticChild] = acceptedStatic.scene.layers[0].particleChildren;
  assert.equal(staticChild.mode, 'static');
  assert.equal(staticChild.emitter.poolLimit, 90);
  assert.equal(staticChild.emitter.periodUs, 10000);
  assert.equal(staticChild.emitter.style.warmupUs, 2000000);

  const projectedStaticLink = { ...staticLink, origin: '6 -9 0', angles: '0 0 -45' };
  const projectedStaticGraph = { ...staticGraph, flags: 4,
    initializer: [...staticGraph.initializer, { name: 'velocityrandom', min: '0 0 2', max: '0 0 5' }],
    operator: [{ name: 'movement' }, ...staticGraph.operator] };
  const projectedStaticParent = { ...eventParentGraph, flags: 4,
    children: [projectedStaticLink, { ...projectedStaticLink, id: 801, origin: '-3 7 0' }] };
  const projectedStaticObject = { id: 102, particle: parentFile, origin: '20 30 12', scale: '1 1 2' };
  replaceGraph(childFile, projectedStaticGraph);
  replaceGraph(parentFile, projectedStaticParent);
  saveObjects([projectedStaticObject]);
  const projectedStatic = importProject(fixture, options).manifest;
  assert.equal(projectedStatic.version, 139);
  const [projectedStaticLayer] = projectedStatic.scene.layers;
  assert.equal(projectedStaticLayer.emitter.perspective.origin, 12);
  assert.equal(projectedStaticLayer.emitter.perspective.scale, 2);
  assert.deepEqual(projectedStaticLayer.particleChildren.map(child => child.offset), [[6, -9], [-3, 7]]);
  for (const child of projectedStaticLayer.particleChildren) {
    assert.equal(child.mode, 'static');
    assert.deepEqual(child.scale, [1.5, 2]);
    assert.equal(child.angle, -45);
    assert.equal(child.emitter.style.warmupUs, 2000000);
    for (const field of ['origin', 'scale', 'fov', 'near', 'far']) {
      assert.equal(child.emitter.perspective[field], projectedStaticLayer.emitter.perspective[field]);
    }
    assert.deepEqual(child.emitter.perspective.velocity, [2, 5]);
  }
  for (const [patch, expected] of [
    [{ origin: '6 -9 1' }, /child origin must be planar/],
    [{ scale: '1.5 2 2' }, /child scale must be positive and planar/],
    [{ type: 'eventfollow' }, /perspective.*(?:static|root)/i]
  ]) {
    replaceGraph(parentFile, { ...projectedStaticParent, children: [{ ...projectedStaticLink, ...patch }] });
    assert.throws(() => importProject(fixture, options), expected);
  }
  replaceGraph(parentFile, projectedStaticParent);
  replaceGraph(childFile, staticGraph);
  assert.throws(() => importProject(fixture, options), /perspective.*(?:static|root)/i);
  replaceGraph(childFile, projectedStaticGraph);
  replaceGraph(parentFile, { ...projectedStaticParent, flags: 0 });
  assert.throws(() => importProject(fixture, options), /perspective.*(?:static|root)/i);
  saveObjects([{ id: 102, particle: parentFile }]);
  replaceGraph(parentFile, { ...eventParentGraph, children: [staticLink] });

  replaceGraph(childFile, { ...staticGraph, maxcount: 10, operator: [{ name: 'movement' },
    { ...stockVortex, controlpoint: 4 }] });
  const staticVortex = importProject(fixture, options).manifest;
  assert.equal(staticVortex.version, 89);
  assert.deepEqual(staticVortex.scene.layers[0].particleChildren[0].emitter.vortex, defaultVortex);
  saveObjects([{ id: 102, particle: parentFile, instanceoverride: { controlpoint4: '0 0 0' } }]);
  assert.throws(() => importProject(fixture, options), /controlpoint4 is used by the particle graph/);
  saveObjects([{ id: 102, particle: parentFile, instanceoverride: { controlpoint5: '1 2 0' } }]);
  assert.equal(importProject(fixture, options).manifest.version, 89);
  saveObjects([{ id: 102, particle: parentFile }]);
  replaceGraph(childFile, staticGraph);
  const trailParent = { ...eventParentGraph, renderer: [trailRenderer] };
  replaceGraph(parentFile, { ...trailParent, children: [staticLink] });
  const staticTrailParent = importProject(fixture, options).manifest;
  assert.equal(staticTrailParent.version, 72);
  assert.deepEqual(staticTrailParent.scene.layers[0].particleChildren, [staticChild]);
  assert.deepEqual(staticTrailParent.scene.layers[0].emitter.trail, trail);
  replaceGraph(parentFile, { ...trailParent, children: [childLink] });
  assert.throws(() => importProject(fixture, options), /sprite trail emitter children must be static or eventfollow/);
  replaceGraph(parentFile, { ...trailParent, children: [followLink] });
  replaceGraph(childFile, childGraph);
  const trailFollow = importProject(fixture, options).manifest;
  assert.equal(trailFollow.version, 75);
  assert.deepEqual(trailFollow.scene.layers[0].particleChildren, acceptedFollow.scene.layers[0].particleChildren);
  replaceGraph(childFile, staticGraph);
  const ropeDefaults = { trailSeconds: 0, segments: 4, subdivision: 5,
    uvScale: 1, scroll: false, smooth: true, fadeAlpha: false, fadeSize: false, repeat: true };
  const ropeParent = { ...eventParentGraph, children: [staticLink], renderer: [{ name: 'rope' }] };
  replaceGraph(parentFile, ropeParent);
  saveObjects([{ id: 102, particle: parentFile, scale: '2 2 2' }]);
  const staticRopeParent = importProject(fixture, options).manifest;
  assert.equal(staticRopeParent.version, 73);
  assert.deepEqual(staticRopeParent.scene.layers[0].emitter.rope, ropeDefaults);
  assert.equal(staticRopeParent.scene.layers[0].emitter.trail, undefined);
  assert.deepEqual(staticRopeParent.scene.layers[0].particleChildren,
    [{ ...staticChild, asset: staticRopeParent.scene.layers[0].particleChildren[0].asset }]);
  assert.notEqual(staticRopeParent.scene.layers[0].asset, staticRopeParent.scene.layers[0].particleChildren[0].asset);
  const ropeTrailRenderer = { id: 1, name: 'ropetrail', length: 0.5, segments: 5, subdivision: 2, uvscale: 3,
    uvscrolling: true, uvsmoothing: false, fadealpha: true, fadesize: true };
  replaceGraph(parentFile, { ...ropeParent, renderer: [ropeTrailRenderer] });
  const authoredRopeTrail = importProject(fixture, options).manifest;
  assert.equal(authoredRopeTrail.version, 73);
  assert.deepEqual(authoredRopeTrail.scene.layers[0].emitter.rope, {
    trailSeconds: 0.5, segments: 5, subdivision: 3, uvScale: 3, scroll: true, smooth: false,
    fadeAlpha: true, fadeSize: true, repeat: true
  });
  const denseRopeTrail = { ...ropeParent, maxcount: 25, children: [],
    emitter: [{ ...graph.emitter[0], rate: 15 }],
    initializer: [{ name: 'lifetimerandom', min: 12, max: 12 }],
    operator: [{ name: 'movement' }, turbulenceSource],
    renderer: [{ ...ropeTrailRenderer, segments: 24 }] };
  replaceGraph(parentFile, denseRopeTrail);
  const integratedRopeTrail = importProject(fixture, options).manifest;
  assert.equal(integratedRopeTrail.version, 90);
  assert.equal(integratedRopeTrail.scene.layers[0].emitter.poolLimit, 25);
  assert.equal(integratedRopeTrail.scene.layers[0].emitter.rope.segments, 24);
  replaceGraph(parentFile, { ...denseRopeTrail,
    initializer: [{ name: 'lifetimerandom', min: 24, max: 24 }] });
  assert.throws(() => importProject(fixture, options), /turbulence tick budget exceeded/);
  for (const [renderer, expectedRope] of [[ropeParent.renderer, ropeDefaults],
    [[ropeTrailRenderer], authoredRopeTrail.scene.layers[0].emitter.rope]]) {
    replaceGraph(parentFile, { ...ropeParent, renderer });
    for (const [scaleX, scaleY] of [[-2, 3], [2, -3], [-2, -3]]) {
      saveObjects([{ id: 102, particle: parentFile, scale: [scaleX, scaleY, 1] }]);
      const signedRope = importProject(fixture, options).manifest;
      assert.equal(signedRope.version, 83);
      assert.deepEqual(signedRope.scene.layers[0].emitter.rope, expectedRope);
      const node = signedRope.scene.nodes[signedRope.scene.layers[0].node];
      assert.deepEqual([node.scaleX, node.scaleY], [scaleX, scaleY]);
    }
    for (const scale of [[0, -3, 1], [-2, 0, 1]]) {
      saveObjects([{ id: 102, particle: parentFile, scale }]);
      assert.throws(() => importProject(fixture, options), /rope renderers require a nonzero object scale/);
    }
    saveObjects([{ id: 101 }, { id: 102, parent: 101, particle: parentFile, scale: [-2, 3, 1] }]);
    assert.throws(() => importProject(fixture, options), /rope renderers require a root scene object/);
  }
  saveObjects([{ id: 102, particle: parentFile, scale: '2 2 2' }]);
  const ropeSample = path.join(fixture, 'materials/sample.tex');
  const unclampedSample = fs.readFileSync(ropeSample);
  const clampedSample = Buffer.from(unclampedSample);
  clampedSample.writeUInt32LE(2, 22);
  fs.writeFileSync(ropeSample, clampedSample);
  assert.equal(importProject(fixture, options).manifest.scene.layers[0].emitter.rope.repeat, false);
  fs.writeFileSync(ropeSample, unclampedSample);
  for (const [patch, message] of [
    [{ length: 0 }, /must be positive/], [{ segments: 33 }, /rope segments/],
    [{ subdivision: 8 }, /rope subdivision/], [{ uvscrolling: 1 }, /fields must be boolean/]
  ]) {
    replaceGraph(parentFile, { ...ropeParent, renderer: [{ ...ropeTrailRenderer, ...patch }] });
    assert.throws(() => importProject(fixture, options), message);
  }
  replaceGraph(parentFile, { ...ropeParent, maxcount: 10, children: [],
    renderer: [{ ...ropeTrailRenderer, segments: 32, subdivision: 7 }] });
  assert.equal(importProject(fixture, options).manifest.version, 73);
  saveObjects([{ id: 102, particle: parentFile }, { id: 103, particle: parentFile }]);
  assert.throws(() => importProject(fixture, options), /rope point budget exceeded/);
  const partialRope = importProject(fixture, { ...options, partial: true }).manifest;
  assert.equal(partialRope.scene.layers.length, 1);
  assert.equal(partialRope.version, 73);
  replaceGraph(parentFile, { ...ropeParent, children: [childLink] });
  assert.throws(() => importProject(fixture, options), /rope emitter children must be static or eventfollow/);
  replaceGraph(parentFile, { ...ropeParent, renderer: [ropeTrailRenderer], children: [followLink] });
  replaceGraph(childFile, childGraph);
  const ropeFollow = importProject(fixture, options).manifest;
  assert.equal(ropeFollow.version, 75);
  assert.deepEqual(ropeFollow.scene.layers[0].emitter.rope, authoredRopeTrail.scene.layers[0].emitter.rope);
  assert.equal(ropeFollow.scene.layers[0].particleChildren[0].mode, 'eventfollow');
  saveObjects([{ id: 102, particle: parentFile }]);
  replaceGraph(childFile, staticGraph);
  replaceGraph(parentFile, { ...eventParentGraph, children: [{ ...staticLink, type: undefined }] });
  assert.deepEqual(importProject(fixture, options).manifest, acceptedStatic);
  saveObjects([{ id: 102, particle: parentFile, instanceoverride: { count: 0 } }]);
  assert.deepEqual(importProject(fixture, options).manifest.scene.layers[0].particleChildren, [staticChild]);
  replaceGraph(parentFile, { ...eventParentGraph,
    children: [staticLink, { ...staticLink, id: 801 }, { ...staticLink, id: 802 }] });
  saveObjects([{ id: 102, particle: parentFile }]);
  const expandedChildren = importProject(fixture, options).manifest;
  assert.equal(expandedChildren.version, 79);
  assert.equal(expandedChildren.scene.layers[0].particleChildren.length, 3);
  saveObjects([102, 103, 104].map(id => ({ id, particle: parentFile })));
  const expandedChildBudget = importProject(fixture, options).manifest;
  assert.equal(expandedChildBudget.version, 124);
  assert(expandedChildBudget.scene.layers.every(layer => layer.particleChildren.length === 3));
  saveObjects([{ id: 102, particle: parentFile }]);
  replaceGraph(parentFile, { ...eventParentGraph, children: [staticLink] });
  replaceGraph(childFile, { ...childGraph, starttime: .5 });
  const staticBurst = importProject(fixture, options).manifest.scene.layers[0].particleChildren[0];
  assert.equal(staticBurst.emitter.burst, 2);
  assert.equal(staticBurst.emitter.style.warmupUs, 500000);
  replaceGraph(parentFile, { ...eventParentGraph, children: [followLink] });
  const warmFollowBurstGraph = { ...childGraph,
    initializer: [{ name: 'lifetimerandom', min: 8.5, max: 8.5 }] };
  replaceGraph(childFile, warmFollowBurstGraph);
  assert.throws(() => importProject(fixture, options), /child lifetime exceeds the minimum parent lifetime/);
  replaceGraph(childFile, { ...warmFollowBurstGraph, starttime: .5 });
  const warmFollowBurst = importProject(fixture, options).manifest;
  assert.equal(warmFollowBurst.version, 148);
  assert.equal(warmFollowBurst.scene.layers[0].particleChildren[0].emitter.style.warmupUs, 500000);
  assert.equal(warmFollowBurst.scene.layers[0].particleChildren[0].emitter.burst, 2);
  const mixedChildGraph = { ...childGraph, emitter: [{ ...childGraph.emitter[0], rate: 10 }] };
  replaceGraph(childFile, mixedChildGraph);
  const mixedFollow = importProject(fixture, options).manifest;
  assert.equal(mixedFollow.version, 75);
  assert.equal(mixedFollow.scene.layers[0].particleChildren[0].emitter.periodUs, 100000);
  assert.equal(mixedFollow.scene.layers[0].particleChildren[0].emitter.burst, 2);
  replaceGraph(childFile, { ...mixedChildGraph, flags: 1,
    emitter: [{ ...mixedChildGraph.emitter[0], instantaneous: 0 }],
    initializer: [{ name: 'lifetimerandom', min: 6, max: 9 }] });
  const continuousFollow = importProject(fixture, options).manifest;
  assert.equal(continuousFollow.version, 75);
  const [continuousChild] = continuousFollow.scene.layers[0].particleChildren;
  assert.equal(continuousChild.worldSpace, true);
  assert.equal(continuousChild.emitter.periodUs, 100000);
  assert.equal(continuousChild.emitter.burst, undefined);
  assert.deepEqual(continuousChild.emitter.lifetimeUs, [6000000, 9000000]);
  replaceGraph(childFile, { ...childGraph, flags: 1 });
  const worldSpaceFollow = importProject(fixture, options).manifest;
  assert.equal(worldSpaceFollow.version, 75);
  assert.equal(worldSpaceFollow.scene.layers[0].particleChildren[0].worldSpace, true);
  for (const flags of [2, 3]) {
    const followFiles = sourceFiles({
      [parentFile]: { ...boxGraph, children: [followLink] },
      [childFile]: { ...childGraph, material: boxMaterial, flags },
      [boxMaterial]: boxPass,
    });
    const normalized = normalizeSpriteRecipe({ id: 71, particle: parentFile }, loadSpriteRecipe(followFiles, parentFile));
    assert.equal(normalized.children[0].noFrameBlending, true);
    assert.equal(normalized.children[0].worldSpace, flags === 3 ? true : undefined);
  }
  replaceGraph(childFile, { ...childGraph, flags: 4 });
  assert.throws(() => importProject(fixture, options), /perspective particles require an independent root sprite or sprite trail/);
  const followBudgetParent = { ...eventParentGraph, children: [followLink],
    emitter: [{ ...eventParentGraph.emitter[0], rate: 100 }],
    initializer: [{ name: 'lifetimerandom', min: 0.05, max: 0.05 }] };
  replaceGraph(parentFile, followBudgetParent);
  replaceGraph(childFile, { ...graph, maxcount: 100, emitter: [{ ...graph.emitter[0], rate: 10 }],
    initializer: [{ name: 'lifetimerandom', min: 12, max: 12 }] });
  assert.equal(importProject(fixture, options).manifest.version, 75);
  replaceGraph(parentFile, { ...followBudgetParent,
    initializer: [{ name: 'lifetimerandom', min: 15, max: 15 }] });
  const saturatedFollowGraph = { ...graph, maxcount: 2, emitter: [{ ...graph.emitter[0], rate: 100 }],
    initializer: [{ name: 'lifetimerandom', min: 2, max: 3 }] };
  replaceGraph(childFile, { ...saturatedFollowGraph, starttime: 7 });
  assert.throws(() => importProject(fixture, options), /Particle Event Follow replay budget exceeded/);
  replaceGraph(childFile, saturatedFollowGraph);
  assert.equal(importProject(fixture, options).manifest.version, 75);
  saveObjects([{ id: 102, particle: parentFile }, { id: 103, particle: parentFile }]);
  assert.throws(() => importProject(fixture, options), /Particle Event Follow replay budget exceeded/);
  const partialFollow = importProject(fixture, { ...options, partial: true }).manifest;
  assert.equal(partialFollow.scene.layers.length, 1);
  assert.equal(partialFollow.version, 75);
  saveObjects([{ id: 102, particle: parentFile }]);
  replaceGraph(parentFile, { ...followBudgetParent, operator: [{ name: 'movement' }, turbulenceSource],
    initializer: [{ name: 'lifetimerandom', min: 15, max: 15 }] });
  const movingFollowChild = { ...graph, maxcount: 8, emitter: [{ ...graph.emitter[0], rate: 100 }],
    initializer: [{ name: 'lifetimerandom', min: 1, max: 1 }] };
  replaceGraph(childFile, movingFollowChild);
  assert.equal(importProject(fixture, options).manifest.version, 75);
  replaceGraph(childFile, { ...movingFollowChild, flags: 1 });
  const tracedFollow = importProject(fixture, options).manifest;
  assert.equal(tracedFollow.version, 76);
  assert.equal(tracedFollow.scene.layers[0].particleChildren[0].worldSpace, true);
  replaceGraph(parentFile, { ...eventParentGraph, children: [staticLink] });
  replaceGraph(childFile, mixedChildGraph);
  const staticMixed = importProject(fixture, options).manifest;
  assert.equal(staticMixed.version, 71);
  assert.equal(staticMixed.scene.layers[0].particleChildren[0].emitter.periodUs, 100000);
  assert.equal(staticMixed.scene.layers[0].particleChildren[0].emitter.burst, 2);
  replaceGraph(childFile, { ...childGraph, operator: [{ name: 'movement' }, turbulenceSource] });
  const staticTurbulence = importProject(fixture, options).manifest;
  assert.equal(staticTurbulence.version, 72);
  assert.deepEqual(staticTurbulence.scene.layers[0].particleChildren[0].emitter.turbulence.speed, [100, 150]);
  for (const link of [staticLink, followLink, childLink]) {
    replaceGraph(parentFile, { ...eventParentGraph, children: [link] });
    replaceGraph(childFile, { ...childGraph, renderer: [trailRenderer] });
    const childTrail = importProject(fixture, options).manifest;
    assert.equal(childTrail.version, 97);
    const [parent] = childTrail.scene.layers;
    assert.equal(parent.emitter.trail, undefined);
    assert.deepEqual(parent.particleChildren[0].emitter.trail, trail);
    if (link === childLink) {
      replaceGraph(childFile, { ...childGraph, flags: 1, renderer: [trailRenderer] });
      const worldSpaceChildTrail = importProject(fixture, options).manifest;
      assert.equal(worldSpaceChildTrail.version, 177);
      assert.deepEqual(worldSpaceChildTrail.scene.layers[0].particleChildren,
        [{ ...parent.particleChildren[0], worldSpace: true }]);
    }
  }
  const turbulentFollowGraph = { ...childGraph, operator: [{ name: 'movement' }, turbulenceSource] };
  replaceGraph(parentFile, { ...eventParentGraph, children: [followLink] });
  for (const flags of [0, 1]) {
    replaceGraph(childFile, { ...turbulentFollowGraph, flags });
    const turbulentFollow = importProject(fixture, options).manifest;
    assert.equal(turbulentFollow.version, 148);
    const [child] = turbulentFollow.scene.layers[0].particleChildren;
    assert.equal(child.mode, 'eventfollow');
    assert.equal(child.worldSpace, flags ? true : undefined);
    assert.deepEqual(child.emitter.turbulence, staticTurbulence.scene.layers[0].particleChildren[0].emitter.turbulence);
  }
  replaceGraph(childFile, { ...turbulentFollowGraph,
    operator: [{ name: 'movement' }, { ...turbulenceSource, mask: '0 0 0' }] });
  const inactiveFollow = importProject(fixture, options).manifest;
  assert.equal(inactiveFollow.version, 53);
  assert.equal(inactiveFollow.scene.layers[0].particleChildren[0].emitter.turbulence, undefined);
  replaceGraph(parentFile, eventParentGraph);
  replaceGraph(childFile, turbulentFollowGraph);
  assert.throws(() => importProject(fixture, options), /turbulence is unsupported for Event Spawn/);

  const budgetedFollow = { ...movingFollowChild, operator: turbulentFollowGraph.operator,
    initializer: [{ name: 'lifetimerandom', min: 15, max: 15 }] };
  replaceGraph(parentFile, followBudgetParent);
  replaceGraph(childFile, budgetedFollow);
  assert.equal(importProject(fixture, options).manifest.version, 148);
  replaceGraph(childFile, { ...budgetedFollow, maxcount: 100 });
  assert.throws(() => importProject(fixture, options), /Event Follow child turbulence tick budget exceeded/);
  replaceGraph(parentFile, { ...followBudgetParent,
    initializer: [{ name: 'lifetimerandom', min: 15, max: 15 }] });
  replaceGraph(childFile, budgetedFollow);
  assert.throws(() => importProject(fixture, options), /Particle turbulence tick budget exceeded/);

  replaceGraph(parentFile, { ...eventParentGraph, children: [followLink] });
  replaceGraph(childFile, childGraph);

  for (const [patch, expected] of [
    [{ type: null }, /children must use an eventspawn, eventfollow, eventdeath or static type/],
    [{ maxcount: 4 }, /maxcount does not cover the parent reservation/],
    [{ type: 'eventfollow', maxcount: 4 }, /maxcount does not cover the parent reservation/],
    [{ scale: '1 2 0.5' }, /positive and planar/],
    [{ probability: 0.5 }, /default flags and probability/],
    [{ controlpointstartindex: 1 }, /default control point start index/],
    [{ origin: '1 0 1' }, /child origin must be planar/],
    [{ origin: '1000001 0 0' }, /child origin is outside supported bounds/],
    [{ angles: '0 1 0' }, /child angles must be planar/],
    [{ angles: '0 0 361' }, /child angles is outside supported bounds/]
  ]) {
    replaceGraph(parentFile, { ...eventParentGraph, children: [{ ...childLink, ...patch }] });
    assert.throws(() => importProject(fixture, options), expected);
  }
  replaceGraph(parentFile, { ...eventParentGraph, children: [childLink, childLink] });
  assert.throws(() => importProject(fixture, options), /children repeat id/);
  replaceGraph(parentFile, eventParentGraph);
  for (const [patch, expected] of [
    [{ children: [childLink] }, /child descendants/],
    [{ initializer: [{ name: 'alpharandom', min: 0.6, max: 0.5, exponent: 65 }] }, /alpharandom exponent.*bounds/],
    [{ initializer: [{ name: 'lifetimerandom', min: 1, max: 9 }] }, /child lifetime/],
    [{ starttime: 0.5 }, /one-shot burst without prewarm/],
    [{ emitter: graph.emitter }, /one-shot burst without prewarm/],
    [{ maxcount: 1 }, /instantaneous emission exceeds source pool/]
  ]) {
    replaceGraph(childFile, { ...childGraph, ...patch });
    assert.throws(() => importProject(fixture, options), expected);
  }
  replaceGraph(childFile, { ...childGraph, maxcount: 160,
    emitter: [{ ...childGraph.emitter[0], instantaneous: 160 }] });
  const expandedEventBudget = importProject(fixture, options).manifest;
  assert.equal(expandedEventBudget.version, 124);
  assert.equal(expandedEventBudget.scene.layers[0].particleChildren[0].emitter.burst, 160);
  const longSpawn = { ...childGraph,
    emitter: [{ ...childGraph.emitter[0], delay: 0.25 }],
    initializer: [{ name: 'lifetimerandom', min: 9, max: 9 }] };
  const fixedParent = { ...eventParentGraph, initializer: [{ name: 'lifetimerandom', min: 8, max: 8 }] };
  replaceGraph(childFile, longSpawn);
  replaceGraph(parentFile, { ...fixedParent, children: [{ ...childLink, maxcount: 92 }] });
  assert.throws(() => importProject(fixture, options), /maxcount does not cover the parent reservation/);
  replaceGraph(parentFile, { ...fixedParent, children: [{ ...childLink, maxcount: 93 }] });
  const independentSpawn = importProject(fixture, options).manifest;
  assert.equal(independentSpawn.version, 175);
  const [independentParent] = independentSpawn.scene.layers;
  assert.equal(independentParent.emitter.poolLimit, 5);
  assert.deepEqual(independentParent.particleChildren, [{
    ...eventChild, emitter: { ...eventChild.emitter, delayUs: 250000, lifetimeUs: [9000000, 9000000], alpha: [1, 1] }
  }]);
  saveObjects(Array.from({ length: 11 }, (_, i) => ({ id: 102 + i, particle: parentFile })));
  assert.throws(() => importProject(fixture, options), /Particle emitter\/candidate budget exceeded/);
  saveObjects([{ id: 102, particle: parentFile }]);
  replaceGraph(parentFile, { ...eventParentGraph, maxcount: 200, children: [{ ...childLink, maxcount: 93 }] });
  assert.equal(importProject(fixture, options).manifest.version, 175);
  replaceGraph(parentFile, { ...eventParentGraph, maxcount: 0, children: [{ ...childLink, maxcount: 0 }] });
  assert.equal(importProject(fixture, options).manifest.version, 175);
  replaceGraph(parentFile, { ...fixedParent, children: [{ ...childLink, maxcount: 93 }] });
  for (const [property, script] of [['rate', rateSource], ['lifetime', lifetimeSource]]) {
    saveObjects([{ id: 102, particle: parentFile, instanceoverride: { [property]: { script, value: 1 } } }]);
    assert.throws(() => importProject(fixture, options), /requires fixed parent timing/);
  }
  saveObjects([{ id: 102, particle: parentFile }]);
  replaceGraph(parentFile, { ...fixedParent,
    emitter: [{ ...fixedParent.emitter[0], rate: 0, instantaneous: 3 }] });
  assert.equal(importProject(fixture, options).manifest.version, 175);
  replaceGraph(parentFile, { ...fixedParent,
    emitter: [{ ...fixedParent.emitter[0], duration: 0.3, instantaneous: 3 }] });
  assert.equal(importProject(fixture, options).manifest.version, 175);
  replaceGraph(parentFile, { ...fixedParent,
    emitter: [{ ...fixedParent.emitter[0], rate: 100 }],
    children: [{ ...childLink, maxcount: 1280 }] });
  replaceGraph(childFile, { ...longSpawn,
    emitter: [{ ...longSpawn.emitter[0], instantaneous: 1 }],
    initializer: [{ name: 'lifetimerandom', min: 12.55, max: 12.55 }] });
  assert.equal(importProject(fixture, options).manifest.version, 175);
  replaceGraph(childFile, { ...longSpawn,
    initializer: [{ name: 'lifetimerandom', min: 12.56, max: 12.56 }] });
  assert.throws(() => importProject(fixture, options), /birth window exceeds 1280 candidates/);

  const deathLink = { ...childLink, type: 'eventdeath', maxcount: 93 };
  const deathParent = { ...fixedParent, children: [deathLink] };
  replaceGraph(parentFile, deathParent);
  for (const flags of [0, 1, 3]) {
    replaceGraph(childFile, { ...longSpawn, flags, ...(flags === 3 ? { renderer: [trailRenderer] } : {}) });
    const death = importProject(fixture, options).manifest;
    assert.equal(death.version, 178);
    const [parent] = death.scene.layers;
    const [child] = parent.particleChildren;
    assert.equal(child.mode, 'eventdeath');
    assert.equal(child.worldSpace, flags ? true : undefined);
    assert.equal(child.emitter.delayUs, 250000);
    assert.deepEqual(child.emitter.trail, flags === 3 ? trail : undefined);
    assert.equal(child.emitter.burst, 2);
  }
  replaceGraph(childFile, longSpawn);
  saveObjects(Array.from({ length: 11 }, (_, i) => ({ id: 102 + i, particle: parentFile })));
  assert.throws(() => importProject(fixture, options), /Particle emitter\/candidate budget exceeded/);
  saveObjects([{ id: 102, particle: parentFile }]);
  const variableDeathParent = { ...deathParent, maxcount: 100,
    initializer: [{ name: 'lifetimerandom', min: 6, max: 8 }] };
  replaceGraph(parentFile, variableDeathParent);
  assert.throws(() => importProject(fixture, options), /maxcount does not cover the parent reservation/);
  replaceGraph(parentFile, { ...variableDeathParent, children: [{ ...deathLink, maxcount: 113 }] });
  assert.equal(importProject(fixture, options).manifest.version, 178);
  replaceGraph(parentFile, { ...variableDeathParent, maxcount: 5 });
  assert.throws(() => importProject(fixture, options), /Event Death requires an analytical parent birth schedule/);
  replaceGraph(parentFile, { ...deathParent, operator: [{ name: 'movement' }, turbulenceSource] });
  assert.throws(() => importProject(fixture, options), /Event Death requires analytical parent motion/);
  replaceGraph(parentFile, { ...deathParent, renderer: [trailRenderer] });
  assert.throws(() => importProject(fixture, options), /Event Death requires a sprite or rendererless parent/);
  replaceGraph(parentFile, { ...deathParent, flags: 4 });
  assert.throws(() => importProject(fixture, options), /perspective particle groups require a projected root and projected Static children/);
  replaceGraph(parentFile, deathParent);
  for (const [property, script] of [['rate', rateSource], ['lifetime', lifetimeSource]]) {
    saveObjects([{ id: 102, particle: parentFile, instanceoverride: { [property]: { script, value: 1 } } }]);
    assert.throws(() => importProject(fixture, options), /Event Death requires fixed parent timing/);
  }
  saveObjects([{ id: 102, particle: parentFile }]);
  for (const patch of [{ starttime: 0.5 }, { emitter: graph.emitter }]) {
    replaceGraph(childFile, { ...longSpawn, ...patch });
    assert.throws(() => importProject(fixture, options), /eventdeath child requires a one-shot burst without prewarm/);
  }
  replaceGraph(parentFile, { ...deathParent,
    emitter: [{ ...fixedParent.emitter[0], rate: 100 }],
    children: [{ ...deathLink, maxcount: 1280 }] });
  replaceGraph(childFile, { ...longSpawn,
    emitter: [{ ...longSpawn.emitter[0], instantaneous: 1 }],
    initializer: [{ name: 'lifetimerandom', min: 12.55, max: 12.55 }] });
  assert.equal(importProject(fixture, options).manifest.version, 178);
  replaceGraph(childFile, { ...longSpawn,
    initializer: [{ name: 'lifetimerandom', min: 12.56, max: 12.56 }] });
  assert.throws(() => importProject(fixture, options), /Event Death parent birth window exceeds 1280 candidates/);
  replaceGraph(parentFile, eventParentGraph);
  replaceGraph(childFile, childGraph);

  fs.writeFileSync(path.join(fixture, 'scene.json'), JSON.stringify({
    general: { orthogonalprojection: { width: 320, height: 180 } },
    objects: [{ id: 94, particle: 'particles/sequence.json' }, { id: 95, particle: 'particles/random.json' }]
  }));
  writeFixture('particles/sequence.json', { ...graph, material: 'materials/atlas.json' });
  writeFixture('particles/random.json',
    { ...graph, material: 'materials/atlas.json', animationmode: 'randomframe', sequencemultiplier: 3 });
  const atlasMaterial = pass('atlas', 'additive');
  atlasMaterial.passes[0].combos = {};
  atlasMaterial.passes[0].constantshadervalues = { ui_editor_properties_overbright: 1 };
  writeFixture('materials/atlas.json', atlasMaterial);
  const r8Pixels = Buffer.from([16, 32, 160, 255, 4, 8, 40, 64]);
  const atlasHeader = (flags, format = 9, pixels = r8Pixels) => [Buffer.from('TEXV0005\0TEXI0001\0'),
    ...[format, flags, 4, 2, 4, 2, 0].map(u32), Buffer.from('TEXB0001\0'),
    ...[1, 1, 4, 2, pixels.length].map(u32), pixels, Buffer.from('TEXS0003\0'), ...[2, 2, 2].map(u32)];
  const frame = (x, duration) => [u32(0), f32(duration), ...[x, 0, 2, 0, 0, 2].map(f32)];
  const atlasFile = 'materials/atlas.tex';
  const encodedAtlas = flags => Buffer.concat([...atlasHeader(flags), ...frame(0, .1), ...frame(2, .9)]);
  writeFixture(atlasFile, encodedAtlas(4));
  const atlas = importProject(fixture, options);
  assert.equal(atlas.manifest.version, 48);
  assert.equal(atlas.manifest.assets.length, 2);
  assert.deepEqual(atlas.manifest.assets.map(({ width, height }) => [width, height]), [[4, 4], [4, 4]]);
  assert(atlas.manifest.assets.every(asset => asset.role === 'particle-atlas'));
  const [sequence, random] = atlas.manifest.scene.layers;
  assert.deepEqual(sequence.emitter.spriteFrames, { mode: 'sequence', assets: [0, 1], border: 1 });
  assert.deepEqual(random.emitter.spriteFrames, { mode: 'randomframe', assets: [0, 1], border: 1 });
  const fractionalFrame = (x, y, duration) =>
    [u32(0), f32(duration), ...[x, y, 2, 0, 0, 1.25].map(f32)];
  fs.writeFileSync(path.join(fixture, atlasFile), Buffer.concat([
    ...atlasHeader(4), ...fractionalFrame(0, 0, .1), ...fractionalFrame(2.25, 2, .9)
  ]));
  const fractional = importProject(fixture, options);
  assert.equal(fractional.manifest.version, 140);
  assert.deepEqual(fractional.manifest.assets.map(({ width, height, role }) => [width, height, role]),
    [[4, 2, 'particle-atlas']]);
  for (const [index, mode] of ['sequence', 'randomframe'].entries()) {
    const layer = fractional.manifest.scene.layers[index];
    assert.equal(layer.asset, 0);
    assert.deepEqual(layer.emitter.size, [[20, 12.5], [20, 12.5]]);
    assert.deepEqual(layer.emitter.spriteFrames, { mode, assets: [0, 0],
      sheet: { origins: [[0, 0], [0.5625, 1]], extent: [0.5, 0.625], repeat: true } });
  }
  const fractionalPayload = fractional.bundle.subarray(12 + fractional.bundle.readUInt32LE(8));
  assert.deepEqual([...fractionalPayload], [...r8Pixels].flatMap(alpha => [255, 255, 255, alpha]));
  const rg88Pixels = Buffer.from([...r8Pixels].flatMap((r, index) => [r, 128 - index]));
  fs.writeFileSync(path.join(fixture, atlasFile),
    Buffer.concat([...atlasHeader(4, 8, rg88Pixels), ...frame(0, .1), ...frame(2, .9)]));
  const rg88 = importProject(fixture, options);
  const rg88Payload = rg88.bundle.subarray(12 + rg88.bundle.readUInt32LE(8));
  assert.deepEqual([...rg88Payload.subarray(20, 24)], [16, 16, 16, 128]);
  assert.deepEqual([...rg88Payload.subarray(24, 28)], [32, 32, 32, 127]);
  fs.writeFileSync(path.join(fixture, atlasFile), encodedAtlas(4));
  assert.equal(sequence.asset, 0);
  assert.equal(random.asset, 0);
  assert.deepEqual(sequence.emitter.size, [[20, 20], [20, 20]]);
  replaceGraph('particles/sequence.json', { ...graph, material: 'materials/atlas.json', sequencemultiplier: 1 });
  assert.deepEqual(importProject(fixture, options).manifest, atlas.manifest);
  replaceGraph('particles/sequence.json',
    { ...graph, material: 'materials/atlas.json', sequencemultiplier: 2.5 });
  const repeated = importProject(fixture, options).manifest;
  assert.equal(repeated.version, 78);
  assert.deepEqual(repeated.scene.layers[0].emitter.spriteFrames,
    { ...sequence.emitter.spriteFrames, sequenceMultiplier: 2.5 });
  assert.deepEqual(repeated.scene.layers[1].emitter.spriteFrames, random.emitter.spriteFrames);
  replaceGraph('particles/sequence.json', { ...graph, material: 'materials/atlas.json', flags: 2 });
  const stepped = importProject(fixture, options).manifest;
  assert.equal(stepped.version, 77);
  assert.deepEqual(stepped.scene.layers[0].emitter.spriteFrames,
    { ...sequence.emitter.spriteFrames, blendFrames: false });
  assert.deepEqual(stepped.scene.layers[1].emitter.spriteFrames, random.emitter.spriteFrames);
  const zeroTimedAtlas = Buffer.concat([...atlasHeader(4).slice(0, -4), Buffer.from('TEXS0002\0'),
    u32(2), ...frame(0, 0), ...frame(2, 0)]);
  assert.throws(() => parseTexture(zeroTimedAtlas), /Invalid animation frame/);
  fs.writeFileSync(path.join(fixture, atlasFile), zeroTimedAtlas);
  const untimed = importProject(fixture, options);
  assert.deepEqual(untimed.manifest.assets, stepped.assets);
  assert.deepEqual(untimed.manifest.scene.layers.map(layer => layer.emitter.spriteFrames),
    stepped.scene.layers.map(layer => layer.emitter.spriteFrames));
  fs.writeFileSync(path.join(fixture, atlasFile), encodedAtlas(4));
  replaceGraph('particles/sequence.json', { ...graph, material: 'materials/atlas.json',
    renderer: [{ name: 'ropetrail' }] });
  assert.throws(() => importProject(fixture, options), /Rope particle requires a static/);
  replaceGraph('particles/sequence.json', { ...graph, material: 'materials/atlas.json' });
  saveObjects([{ id: 102, particle: parentFile }, { id: 94, particle: 'particles/sequence.json' }]);
  for (const animationmode of [undefined, 'randomframe']) {
    replaceGraph(childFile, { ...childGraph, material: 'materials/atlas.json', animationmode,
      sequencemultiplier: animationmode === 'randomframe' ? 3 : 1 });
    const childAtlas = importProject(fixture, options).manifest;
    assert.equal(childAtlas.version, 55);
    assert.equal(childAtlas.assets.length, 3);
    const [parent, rootAtlas] = childAtlas.scene.layers;
    const [child] = parent.particleChildren;
    assert.equal(parent.emitter.spriteFrames, undefined);
    assert.equal(child.asset, rootAtlas.asset);
    assert.equal(child.asset, child.emitter.spriteFrames.assets[0]);
    assert.deepEqual(child.emitter.spriteFrames, { mode: animationmode ?? 'sequence', assets: [1, 2], border: 1 });
    assert.deepEqual(child.emitter.size, [[20, 20], [20, 20]]);
  }
  replaceGraph(childFile, { ...childGraph, material: 'materials/atlas.json', flags: 2, sequencemultiplier: 0.5 });
  const slowedChild = importProject(fixture, options).manifest;
  assert.equal(slowedChild.version, 78);
  assert.deepEqual(slowedChild.scene.layers[0].particleChildren[0].emitter.spriteFrames,
    { mode: 'sequence', assets: [1, 2], border: 1, blendFrames: false, sequenceMultiplier: 0.5 });
  assert.deepEqual(slowedChild.scene.layers[1].emitter.spriteFrames,
    { mode: 'sequence', assets: [1, 2], border: 1 });
  replaceGraph(childFile, { ...childGraph, material: 'materials/atlas.json', flags: 2 });
  const steppedChild = importProject(fixture, options).manifest;
  assert.equal(steppedChild.version, 77);
  assert.equal(steppedChild.scene.layers[0].particleChildren[0].emitter.spriteFrames.blendFrames, false);
  replaceGraph(childFile, { ...childGraph, material: 'materials/atlas.json', animationmode: 'randomframe' });
  for (const [blending, blend, version] of [['additive', 'lighter', 56], ['translucent', 'source-over', 87]]) {
    atlasMaterial.passes[0].blending = blending;
    for (const gain of [0, 1, 1.2000000476837158, 16]) {
      atlasMaterial.passes[0].constantshadervalues.ui_editor_properties_overbright = gain;
      fs.writeFileSync(path.join(fixture, 'materials/atlas.json'), JSON.stringify(atlasMaterial));
      const expectedEmitter = gain === 1 ? sequence.emitter : { ...sequence.emitter, overbright: gain };

      saveObjects([{ id: 94, particle: 'particles/sequence.json' }]);
      const rootScene = importProject(fixture, options).manifest;
      assert.equal(rootScene.version, gain === 1 ? 48 : version);
      assert.equal(rootScene.scene.layers[0].blend, blend);
      assert.deepEqual(rootScene.scene.layers[0].emitter, expectedEmitter);

      saveObjects([{ id: 102, particle: parentFile }]);
      const childScene = importProject(fixture, options).manifest;
      const [parent] = childScene.scene.layers;
      assert.equal(childScene.version, gain === 1 ? 55 : version);
      assert.equal(parent.emitter.overbright, undefined);
      assert.equal(parent.particleChildren[0].blend, blend);
      assert.equal(parent.particleChildren[0].emitter.overbright, expectedEmitter.overbright);
    }
  }
  atlasMaterial.passes[0].blending = 'additive';
  atlasMaterial.passes[0].constantshadervalues.ui_editor_properties_overbright = 1;
  fs.writeFileSync(path.join(fixture, 'materials/atlas.json'), JSON.stringify(atlasMaterial));
  assert.equal(sequence.emitter.overbright, undefined);
  saveObjects([{ id: 102, particle: parentFile }, { id: 94, particle: 'particles/sequence.json' }]);
  replaceGraph(childFile, { ...childGraph, material: 'materials/atlas.json', animationmode: 'unsupported' });
  assert.throws(() => importProject(fixture, options), /unsupported particle animation mode/);
  replaceGraph(childFile, { ...childGraph, material: 'materials/bad-atlas.json' });
  const badAtlasMaterial = structuredClone(atlasMaterial);
  badAtlasMaterial.passes[0].textures = ['bad-atlas'];
  writeFixture('materials/bad-atlas.json', badAtlasMaterial);
  writeFixture('materials/bad-atlas.tex', Buffer.concat([...atlasHeader(4), ...frame(2, .1), ...frame(0, .9)]));
  assert.throws(() => importProject(fixture, options), /match the authored row-major grid/);
  const afterRejectedChild = importProject(fixture, { ...options, partial: true }).manifest;
  assert.equal(afterRejectedChild.version, 48);
  assert.equal(afterRejectedChild.assets.length, 2);
  assert.equal(afterRejectedChild.scene.layers.length, 1);
  assert.equal(afterRejectedChild.scene.layers[0].asset, 0);
  replaceGraph(childFile, childGraph);
  saveObjects([{ id: 94, particle: 'particles/sequence.json' }, { id: 95, particle: 'particles/random.json' }]);
  const paddedPixels = result => [...result.bundle.subarray(12 + result.bundle.readUInt32LE(8))];
  const whiteAlpha = alpha => alpha.flatMap(value => [255, 255, 255, value]);
  assert.deepEqual(paddedPixels(atlas), whiteAlpha([
    64, 4, 8, 40, 255, 16, 32, 160, 64, 4, 8, 40, 255, 16, 32, 160,
    8, 40, 64, 4, 32, 160, 255, 16, 8, 40, 64, 4, 32, 160, 255, 16
  ]));
  fs.writeFileSync(path.join(fixture, atlasFile), encodedAtlas(6));
  assert.deepEqual(paddedPixels(importProject(fixture, options)), whiteAlpha([
    16, 16, 32, 160, 16, 16, 32, 160, 4, 4, 8, 40, 4, 4, 8, 40,
    32, 160, 255, 255, 32, 160, 255, 255, 8, 40, 64, 64, 8, 40, 64, 64
  ]));
  const rectangular = [Buffer.from('TEXV0005\0TEXI0001\0'),
    ...[9, 4, 4, 1, 4, 1, 0].map(u32), Buffer.from('TEXB0001\0'), ...[1, 1, 4, 1, 4].map(u32),
    Buffer.from([16, 32, 160, 255]), Buffer.from('TEXS0003\0'), ...[2, 2, 1].map(u32)];
  for (const x of [0, 2]) rectangular.push(u32(0), f32(.5), ...[x, 0, 2, 0, 0, 1].map(f32));
  fs.writeFileSync(path.join(fixture, atlasFile), Buffer.concat(rectangular));
  const wideAtlas = importProject(fixture, options).manifest;
  assert.deepEqual(wideAtlas.assets.map(({ width, height }) => [width, height]), [[4, 3], [4, 3]]);
  assert.deepEqual(wideAtlas.scene.layers[0].emitter.size, [[20, 10], [20, 10]]);
  fs.writeFileSync(path.join(fixture, atlasFile), Buffer.concat([...atlasHeader(4), ...frame(2, .1), ...frame(0, .9)]));
  assert.throws(() => importProject(fixture, options), /match the authored row-major grid/);

  const refractionFile = 'particles/refract.json';
  const refractionMaterial = 'materials/refract.json';
  const normalSidecar = 'materials/normal.tex-json';
  const normalImage = 'materials/normal.tex';
  const refractionGraph = { ...graph, material: refractionMaterial,
    renderer: [{ name: 'sprite', axis: '0 0 0', orientation: 'screen' }] };
  writeFixture(refractionFile, refractionGraph);
  const refraction = pass('sample', 'translucent');
  const material = refraction.passes[0];
  material.textures.push('normal');
  material.combos = { REFRACT: 1 };
  writeFixture(refractionMaterial, refraction);
  const firstPulse = { id: 105, particle: refractionFile };
  const secondPulse = { id: 106, particle: refractionFile };
  saveObjects([firstPulse, secondPulse]);
  const sampleTexture = fs.readFileSync(path.join(fixture, 'materials/sample.tex'));
  sampleTexture.writeUInt32LE(2, 22);
  fs.writeFileSync(path.join(fixture, 'materials/sample.tex'), sampleTexture);
  assert.throws(() => importProject(fixture, { ...options, assets: path.join(fixture, 'missing-assets') }),
    { code: 'ENOENT', message: 'Missing particle source file: materials/normal.tex-json' });
  const normalMetadata = { format: 'rgba8888n', clampuvs: true };
  writeFixture(normalSidecar, normalMetadata);
  const packedNormal = Buffer.from([41, 121, 255, 160]);
  const encodeNormal = flags => Buffer.concat([Buffer.from('TEXV0005\0TEXI0001\0'),
    ...[0, flags, 1, 1, 1, 1, 0].map(u32), Buffer.from('TEXB0001\0'), ...[1, 1, 1, 1, 4].map(u32), packedNormal]);
  writeFixture(normalImage, encodeNormal(2));
  const { manifest: refracted, bundle: refractedBundle } = importProject(fixture, options);
  assert.equal(refracted.version, 58);
  assert.equal(refracted.assets.length, 2);
  assert.equal(refracted.assets[0].role, undefined);
  assert.equal(refracted.assets[1].role, 'data');
  assert.deepEqual(refracted.assets.map(({ width, height }) => [width, height]), [[2, 4], [1, 1]]);
  assert.deepEqual(refracted.scene.layers.map(layer => layer.particleRefraction), [
    { normalAsset: 1, amount: 0.05 }, { normalAsset: 1, amount: 0.05 }
  ]);
  assert(refracted.scene.layers.every(layer => layer.blend === 'source-over' && layer.emitter.overbright === undefined));
  const assetStart = 12 + refractedBundle.readUInt32LE(8);
  assert.deepEqual(refractedBundle.subarray(assetStart), Buffer.concat([pixels, packedNormal]));
  replaceGraph(refractionFile, withTilt(refractionGraph));
  const tiltedRefraction = importProject(fixture, options).manifest;
  assert.equal(tiltedRefraction.version, 174);
  assert.deepEqual(tiltedRefraction.scene.layers, refracted.scene.layers.map(layer => ({
    ...layer, emitter: { ...layer.emitter, spriteTilt }
  })));
  replaceGraph(refractionFile, { ...withTilt(refractionGraph), renderer: [trailRenderer] });
  assert.throws(() => importProject(fixture, options), /tilt requires an orthographic screen-facing sprite/);
  replaceGraph(refractionFile, refractionGraph);

  for (const amount of [0, -1, 1]) {
    material.constantshadervalues = { ui_editor_properties_refract_amount: amount };
    replaceGraph(refractionMaterial, refraction);
    assert.equal(importProject(fixture, options).manifest.scene.layers[0].particleRefraction.amount, amount);
  }
  for (const gain of [0, 1, 2]) {
    material.constantshadervalues = {
      ui_editor_properties_refract_amount: 0.05, ui_editor_properties_overbright: gain
    };
    replaceGraph(refractionMaterial, refraction);
    const refractedWithGain = importProject(fixture, options).manifest;
    assert.equal(refractedWithGain.version, gain === 1 ? 58 : 87);
    assert.deepEqual(refractedWithGain.scene.layers, refracted.scene.layers.map(layer => ({
      ...layer, emitter: gain === 1 ? layer.emitter : { ...layer.emitter, overbright: gain }
    })));
  }
  material.constantshadervalues = { ui_editor_properties_refract_amount: 1 };

  for (const [changes, expected] of [
    [{ constantshadervalues: { ui_editor_properties_refract_amount: 2.01 } }, /material refraction amount/],
    [{ constantshadervalues: { ui_editor_properties_refract_amount: { value: 0.2 } } }, /material refraction amount/],
    [{ textures: ['atlas', 'normal'] }, /Refractive particle albedo requires/]
  ]) {
    replaceGraph(refractionMaterial, { passes: [{ ...material, ...changes }] });
    assert.throws(() => importProject(fixture, options), expected);
  }
  replaceGraph(refractionMaterial, { passes: [{ ...material, blending: 'additive',
    constantshadervalues: { ui_editor_properties_refract_amount: -2 } }] });
  const additiveRefraction = importProject(fixture, options).manifest;
  assert.equal(additiveRefraction.version, 95);
  assert.equal(additiveRefraction.scene.layers[0].blend, 'lighter');
  assert.equal(additiveRefraction.scene.layers[0].particleRefraction.amount, -2);
  replaceGraph(refractionMaterial, refraction);
  replaceGraph(normalSidecar, { ...normalMetadata, format: 'rgba8888' });
  for (const textures of [material.textures, ['sample'], ['sample', null]]) {
    replaceGraph(refractionMaterial, { passes: [{ ...material, textures }] });
    const { manifest: captureOnly, bundle: captureOnlyBundle } = importProject(fixture, options);
    assert.equal(captureOnly.version, 135);
    assert.deepEqual(captureOnly.assets, refracted.assets.slice(0, 1));
    assert.deepEqual(captureOnly.scene.layers, refracted.scene.layers.map(layer => ({
      ...layer, particleRefraction: { normalAsset: -1, amount: 0 }
    })));
    assert.deepEqual(captureOnlyBundle.subarray(12 + captureOnlyBundle.readUInt32LE(8)), pixels);
  }
  replaceGraph(refractionMaterial, refraction);
  replaceGraph(normalSidecar, { format: 'rgba8888', clampuvs: false });
  assert.throws(() => importProject(fixture, options), /refraction normal requires .*clamp sampling/);
  replaceGraph(normalSidecar, { ...normalMetadata, format: 'unknown' });
  assert.throws(() => importProject(fixture, options), /refraction normal requires rgba8888n or rgba8888 metadata/);
  replaceGraph(normalSidecar, normalMetadata);
  fs.writeFileSync(path.join(fixture, normalImage), encodeNormal(3));
  assert.throws(() => importProject(fixture, options), /Refractive particle normal requires/);
  saveObjects([firstPulse, { id: 92, particle: 'particles/rect.json' }]);
  const afterRejectedNormal = importProject(fixture, { ...options, partial: true }).manifest;
  assert.equal(afterRejectedNormal.version, 15);
  assert.equal(afterRejectedNormal.assets.length, 1);
  assert.equal(afterRejectedNormal.scene.layers.length, 1);
  assert.equal(afterRejectedNormal.scene.layers[0].asset, 0);
  assert.match(afterRejectedNormal.warnings[0], /Omitted particle.*normal requires/);
  fs.writeFileSync(path.join(fixture, normalImage), encodeNormal(2));
  const ordinaryTrailFile = 'particles/ordinary-trail.json';
  writeFixture(ordinaryTrailFile, { ...fastTrailGraph, material: 'materials/sparse-pass.json' });
  saveObjects([{ id: 107, particle: ordinaryTrailFile, particlesrc: null }, { id: 92, particle: 'particles/rect.json' }]);
  const ordinaryTrail = importProject(fixture, options).manifest;
  assert.equal(ordinaryTrail.version, 59);
  assert.equal(ordinaryTrail.scene.layers[0].emitter.periodUs, 1000);
  assert.equal(ordinaryTrail.scene.layers[0].emitter.rateHz, undefined);
  assert.deepEqual(ordinaryTrail.scene.layers[0].emitter.trail, { length: 1, minLength: 0, maxLength: 20 });
  assert.equal(ordinaryTrail.scene.layers[1].emitter.trail, undefined);
  replaceGraph(ordinaryTrailFile, {
    ...fastTrailGraph, material: 'materials/sparse-pass.json',
    renderer: [{ name: 'spritetrail', length: 1, minlength: 72, maxlength: 100 }],
  });
  const longTrail = importProject(fixture, options).manifest;
  assert.equal(longTrail.version, 134);
  assert.deepEqual(longTrail.scene.layers[0].emitter.trail, { length: 1, minLength: 72, maxLength: 100 });
  replaceGraph(refractionFile, { ...refractionGraph, renderer: [trailRenderer] });
  saveObjects([firstPulse]);
  const refractiveTrail = importProject(fixture, options).manifest;
  assert.equal(refractiveTrail.version, 59);
  assert.deepEqual(refractiveTrail.scene.layers[0].emitter.trail, trail);
  assert.deepEqual(refractiveTrail.scene.layers[0].particleRefraction, { normalAsset: 1, amount: 1 });
  replaceGraph(refractionFile, { ...refractionGraph, children: [{ id: 1, name: childFile }] });
  const refractiveParent = importProject(fixture, options).manifest;
  assert.equal(refractiveParent.version, 95);
  assert.equal(refractiveParent.scene.layers[0].particleChildren.length, 1);
  assert.equal(refractiveParent.scene.layers[0].particleChildren[0].particleRefraction, undefined);
  replaceGraph(refractionFile, refractionGraph);
  replaceGraph(parentFile, { ...graph, children: [{ id: 1, name: refractionFile }] });
  saveObjects([{ id: 102, particle: parentFile }]);
  assert.throws(() => importProject(fixture, options), /child emitter cannot use refraction/);
} finally {
  for (const file of fixturePaths) fs.unlinkSync(file);
  fs.rmdirSync(path.join(fixture, 'particles'));
  fs.rmdirSync(path.join(fixture, 'materials'));
  fs.rmdirSync(fixture);
}

console.log('sprite2d recipe graph normalization passed');
