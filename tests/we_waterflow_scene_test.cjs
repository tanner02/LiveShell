'use strict';

const assert = require('node:assert/strict');
const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');
const waterFlow = require('../tools/we_waterflow.cjs');
const { lookupAll } = require('../tools/we_effect_bindings.cjs');
const { buildScene } = require('../tools/we_scene.cjs');
const { importProject } = require('../tools/import_we.cjs');

const flow = 'masks/flow';
const phase = 'effects/waterflowphase';
function stage(textures = [null, flow, phase], extra = {}) {
  return { file: waterFlow.file, passes: [{ textures, constantshadervalues: { strength: -.05 } }], ...extra };
}
function object(id, effects, extra = {}) {
  return { id, image: 'model', effects, ...extra };
}
function build(objects, { partial = false, properties, badGraph = false } = {}) {
  const manifest = { assets: [], scene: { width: 320, height: 180, layers: [] } };
  const payload = [], reads = [], warnings = [];
  const files = {
    model: { material: 'material' },
    material: { passes: [{ shader: 'genericimage2', textures: ['color'] }] },
  };
  const originalVerify = waterFlow.verifyGraph;
  let graphChecks = 0;
  waterFlow.verifyGraph = () => {
    ++graphChecks;
    if (badGraph) throw Error('graph digest mismatch');
    return { linearBlend: true };
  };
  const value = (v, fallback) => v === undefined ? fallback : v?.value ?? v;
  try {
    buildScene({ objects }, manifest, {
      json: name => files[name],
      read(name) {
        reads.push(name);
        if (name.endsWith('/missing.tex')) throw Error('missing texture');
        return Buffer.from(name);
      },
      parseTexture(raw) {
        const name = raw.toString();
        const padded = name === 'materials/' + flow + '.tex';
        const frames = name.endsWith('/animated.tex') ? [{}] : [];
        return { width: padded ? 6 : 8, height: padded ? 3 : 4, frames, surfaces: [{ width: 8, height: 4 }] };
      },
      convertTextureFrames(texture) {
        const { width, height } = texture;
        return { width, height, images: [{ width, height, data: Buffer.alloc(width * height * 4, 73) }] };
      },
      value,
      vector: value,
      number: value,
      safeName: name => name,
      warn: warning => warnings.push(warning),
      payload,
      properties,
      partial,
    });
  } finally {
    waterFlow.verifyGraph = originalVerify;
  }
  return { manifest, payload, reads, warnings, graphChecks };
}

const spin = { file: 'effects/spin/effect.json' };
const opacity = { file: 'effects/opacity/effect.json', passes: [{ constantshadervalues: { alpha: .5 } }] };
const ordered = build([object(1, [opacity, stage(), spin], { copybackground: true }), object(2, [stage()])]);
assert.equal(ordered.manifest.version, 61);
const layers = ordered.manifest.scene.layers;
assert.equal(layers[0].copyBackground, true);
assert.equal(layers[1].copyBackground, undefined);
assert.deepEqual(layers[0].effects.map(effect => effect.type), ['opacity', 'waterflow', 'spin']);
assert.deepEqual(layers[0].effects[1], {
  type: 'waterflow', linearBlend: true, speed: 1, strength: -.05, phaseScale: 2, feather: .4,
  flow: 1, timeOffset: 2, flowUvScale: [.75, .75],
});
assert.deepEqual(layers[1].effects[0], layers[0].effects[1]);
assert.deepEqual(ordered.manifest.assets.map(asset => asset.role), [undefined, 'data', 'data']);
assert.deepEqual(ordered.manifest.assets.slice(1).map(asset => [asset.width, asset.height]), [[8, 4], [8, 4]]);
assert.equal(ordered.payload[1][0], 73);
assert.equal(ordered.graphChecks, 1);

const missing = stage([null, flow, 'effects/missing']);
const rollback = build([object(1, [missing, spin]), object(2, [stage()])], { partial: true });
assert.deepEqual(rollback.manifest.scene.layers.map(layer => layer.effects.map(effect => effect.type)),
  [['spin'], ['waterflow']]);
assert.equal(rollback.manifest.scene.layers[1].effects[0].flow, 1);
assert.equal(rollback.reads.filter(name => name === 'materials/' + flow + '.tex').length, 2);
assert.deepEqual(rollback.manifest.assets.map(asset => asset.offset), [0, 128, 256]);
assert.equal(rollback.manifest.assets.length, rollback.payload.length);
assert.throws(() => build([object(1, [missing])]), /Object 1 effect 0 Water Flow: missing texture/);

const animated = stage([null, flow, 'effects/animated']);
assert.throws(() => build([object(1, [animated])]), /single static data texture/);
const invalid = stage(undefined, { visible: { value: true, user: 'show', script: '' } });
assert.throws(() => build([object(1, [invalid])]), /static boolean visibility/);
assert.throws(() => build([object(1, [stage()])], { badGraph: true }), /graph digest mismatch/);
const untrusted = build([object(1, [stage(), spin])], { partial: true, badGraph: true });
assert.equal(untrusted.manifest.version, 2);
assert.equal(untrusted.manifest.assets.length, 1);
assert.deepEqual(untrusted.manifest.scene.layers[0].effects.map(effect => effect.type), ['spin']);

const bound = stage(undefined, { visible: { user: 'show', value: true } });
const hidden = build([object(1, [bound])], { properties: { show: { type: 'bool', value: false } } });
const retained = hidden.manifest.scene.layers[0].effects[0];
assert.equal(retained.type, 'waterflow');
assert.deepEqual(lookupAll(retained).map(({ property, setting }) => [property, setting]), [['effectVisible', bound.visible]]);
assert(hidden.reads.includes('materials/' + flow + '.tex'));
assert(!hidden.warnings.some(warning => warning.includes('Runtime property changes are unsupported')));
assert.equal(build([object(1, [bound])]).manifest.scene.layers[0].effects[0].type, 'waterflow');
const boundFlow = stage();
Object.assign(boundFlow.passes[0].constantshadervalues, {
  speed: { user: 'speed', value: .25 },
  strength: { user: 'strength', value: 1 },
});
const sliderProperties = {
  speed: { type: 'slider', value: .5 },
  strength: { type: 'slider', value: .75 },
};
const configured = build([object(1, [boundFlow])], { properties: sliderProperties });
assert.equal(configured.manifest.scene.layers[0].effects[0].speed, .5);
assert.equal(configured.manifest.scene.layers[0].effects[0].strength, .75);
assert.throws(() => build([object(1, [boundFlow])], { properties: { speed: sliderProperties.speed } }),
  /strength requires a declared slider/);

const fullChain = [...Array.from({ length: 23 }, () => spin), stage()];
assert.equal(build([object(1, fullChain)]).manifest.scene.layers[0].effects.length, 24);
assert.throws(() => build([object(1, [...fullChain, spin])]), /More than 24 active image effects/);
const oversized = build([object(1, [...fullChain, spin]), object(2, [stage()])], { partial: true });
assert.deepEqual(oversized.manifest.scene.layers.map(layer => layer.node), [1]);
assert.equal(oversized.manifest.scene.layers[0].effects[0].flow, 1);
assert.equal(oversized.manifest.assets.length, 3);

const [assets, workshop, inventory, output] = process.argv.slice(2);
if (assets || workshop || inventory) {
  assert(assets && workshop && inventory, 'Pass the stock assets, Workshop directory and Water Flow source inventory together');
  const scratchRoot = fs.mkdtempSync(path.join(os.tmpdir(), 'ls-waterflow-import-'));
  const records = fs.readFileSync(inventory, 'utf8').trim().split(/\r?\n/).map(line => JSON.parse(line));
  try {
    for (const { id, layers } of records) {
      const project = path.join(workshop, id);
      const options = { assets, scratchRoot, partial: true };
      const { manifest, bundle } = importProject(project, options);
      assert.equal(manifest.version, 26, id);
      function layerFor(manifest, id) {
        const node = manifest.scene.nodes.findIndex(node => node.id === id);
        return manifest.scene.layers.find(layer => layer.node === node);
      }
      for (const { layerId, normalized, visibilityBinding } of layers) {
        const layer = layerFor(manifest, layerId);
        const effect = layer.effects.find(effect => effect.type === 'waterflow');
        assert(effect, `${id} object ${layerId}`);
        const { flow, timeOffset, flowUvScale, ...controls } = effect;
        assert.deepEqual(controls, normalized.options, id);
        assert.equal(manifest.assets[flow].role, 'data', id);
        assert.equal(manifest.assets[timeOffset].role, 'data', id);
        assert(manifest.assets[flow].name.endsWith(normalized.flowTexture + '.tex#0'), id);
        assert(manifest.assets[timeOffset].name.endsWith(normalized.phaseTexture + '.tex#0'), id);
        if (id === '2216599694') assert.deepEqual(flowUvScale, [.9375, .52734375]);
        if (id === '2870410807') assert.equal(layer.effects.length, 24);
        if (visibilityBinding) {
          const hidden = importProject(project, { ...options, sceneSettings: { [visibilityBinding.user]: false } });
          assert(!layerFor(hidden.manifest, layerId).effects.some(effect => effect.type === 'waterflow'), id);
        }
      }
      if (output) fs.writeFileSync(path.join(output, id + '.lsw'), bundle);
    }
  } finally {
    fs.rmSync(scratchRoot, { recursive: true });
  }
  console.log('Stock Water Flow scenes passed through the normal project importer.');
}

console.log('Water Flow scene ordering, static maps, strict and partial imports, and saved visibility passed.');
