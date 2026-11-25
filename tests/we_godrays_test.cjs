'use strict';

const assert = require('node:assert/strict');
const test = require('node:test');
const godRays = require('../tools/we_godrays.cjs');
const { buildScene } = require('../tools/we_scene.cjs');

test('God Rays uses the stock radial defaults and accepts directional and quality overrides', () => {
  const { file, normalize } = godRays;
  assert.deepEqual(normalize({ file }), {
    type: 'godrays', threshold: .5, noiseAmount: .4, noiseScale: 3, noiseSpeed: .15,
    noiseSmoothness: .2, length: .5, intensity: 1, center: [.5, .5], directional: false,
    direction: 3.14159265358, speed: 0, color: [1, 1, 1], blurScale: [1, 1], kernels: [1, 1],
    edges: 2, samples: 3, noiseTexture: 'util/clouds_256', maskTexture: null, copyBackground: false
  });
  const profile = normalize({ file, passes: [
    { combos: { NOISE: 0, MASK: 1 }, textures: [null, 'masks/light'], constantshadervalues: { noisesmoothness: .5 } },
    { combos: { CASTER: 1, SAMPLES: 1 }, constantshadervalues: { direction: 1.2, center: '.2 .7', color: '1 .5 0' } },
    { combos: { KERNEL: 0 }, constantshadervalues: { blurscale: [2, 1] } },
    { combos: { KERNEL: 2, VERTICAL: 1 }, constantshadervalues: { blurscale: [1, .5] } },
    { combos: { COPYBG: 1 } }
  ] }, { copybackground: true });
  assert.equal(profile.directional, true);
  assert.equal(profile.direction, 1.2);
  assert.deepEqual(profile.center, [.2, .7]);
  assert.equal(profile.samples, 4);
  assert.equal(profile.noiseSmoothness, .5);
  assert.deepEqual(profile.color, [1, .5, 0]);
  assert.deepEqual(profile.blurScale, [2, .5]);
  assert.deepEqual(profile.kernels, [0, 2]);
  assert.equal(profile.noiseTexture, null);
  assert.equal(profile.maskTexture, 'masks/light');
  assert.equal(profile.copyBackground, true);
});

test('God Rays rejects graph-bound sampler replacements, invalid controls and scripted visibility', () => {
  const { file, normalize, verifyGraph } = godRays;
  assert.throws(() => normalize({ file, passes: [{}, {}, {}, {}, { textures: [null, '_rt_copy'] }] }), /graph-bound sampler/);
  assert.throws(() => normalize({ file, passes: [{ combos: { MASK: 1 } }] }), /MASK/);
  assert.throws(() => normalize({ file, passes: [{ constantshadervalues: { noisesmoothness: 0 } }] }), /noisesmoothness/);
  assert.throws(() => normalize({ file, passes: [{}, { combos: { CASTER: 2 } }] }), /CASTER/);
  assert.throws(() => normalize({ file, passes: [{}, { constantshadervalues: { center: '.2' } }] }), /center/);
  assert.throws(() => normalize({ file, passes: [{}, {}, {}, {}, { combos: { COPYBG: 0 } }] }, { copybackground: true }), /COPYBG conflicts/);
  assert.throws(() => normalize({ file, visible: { script: 'source', value: true } }), /visibility/);
  assert.throws(() => verifyGraph(() => Buffer.from('unexpected')), /graph source digest mismatch effects\/godrays/);
});

test('God Rays resolves initial user shader controls and validates the resolved values', () => {
  const { file, normalize } = godRays;
  const warnings = [];
  const effect = { file, passes: [{}, { constantshadervalues: {
    raylength: { user: 'length', value: .1 },
    rayintensity: { user: 'intensity', value: 1 },
    color: { user: 'color', value: '1 1 1' }
  } }] };
  const properties = { length: { value: .2 }, intensity: { value: 0 }, color: { value: '.2 .4 .6' } };
  const result = normalize(effect, {}, { properties, warn: message => warnings.push(message) });
  assert.equal(result.length, .2);
  assert.equal(result.intensity, 0);
  assert.deepEqual(result.color, [.2, .4, .6]);
  assert.equal(warnings.length, 1);
  assert.match(warnings[0], /initial user values.*raylength.*rayintensity.*color/);
  assert.equal(normalize(effect).length, .1);
  assert.throws(() => normalize(effect, {}, { properties: { length: { value: 1.1 } } }), /raylength outside/);
  assert.throws(() => normalize({ file, passes: [{}, { constantshadervalues: {
    raylength: { user: 'length', value: .1, script: 'source' }
  } }] }), /unexpected script/);
});

test('God Rays accepts only its own previous image-layer composite in the combine pass', () => {
  const { file, normalize } = godRays;
  const layer = { id: 42 };
  const ownComposite = '_rt_imageLayerComposite_42_a';
  const warnings = [];
  const withCombineTextures = textures => ({ file, passes: [{}, {}, {}, {}, { textures }] });
  assert.deepEqual(
    normalize(withCombineTextures([null, ownComposite]), layer, { warn: message => warnings.push(message) }),
    normalize(withCombineTextures([null, null]), layer)
  );
  assert(warnings.some(message => /own.*layer|previous/i.test(message)));
  assert.throws(() => normalize(withCombineTextures([null, '_rt_imageLayerComposite_43_a']), layer), /graph-bound sampler/);
  assert.throws(() => normalize(withCombineTextures([null, '_rt_imageLayerComposite_42_b']), layer), /graph-bound sampler/);
  assert.throws(() => normalize(withCombineTextures([ownComposite]), layer), /graph-bound sampler/);
});

test('God Rays uses the effective project setting and shares static ray data assets and rollback', () => {
  const effect = { file: godRays.file, visible: { user: 'godrays', value: true },
    passes: [{ textures: [null, 'masks/light', 'noise/custom'] }] };
  const objects = [{ id: 1, image: 'model', effects: [effect] }, { id: 2, image: 'model', copybackground: true, effects: [effect] }];
  const files = { model: { material: 'material' },
    material: { passes: [{ shader: 'genericimage2', textures: ['color'], blending: 'translucent' }] } };
  function run(enabled, badMask = false) {
    const manifest = { assets: [], scene: { width: 10, height: 10, layers: [] } }, payload = [], warnings = [];
    const original = godRays.verifyGraph;
    let graphReads = 0;
    godRays.verifyGraph = () => { ++graphReads; };
    try {
      buildScene({ objects }, manifest, {
        json: name => files[name], read: name => Buffer.from(name),
        parseTexture: raw => ({ width: 2, height: 2, surfaces: [{ width: 2, height: 2 }],
          frames: badMask && raw.toString().includes('/masks/') ? [{}] : [] }),
        convertTextureFrames: () => ({ width: 2, height: 2, images: [{ width: 2, height: 2, data: Buffer.alloc(16) }] }),
        vector: (value, fallback) => value ?? fallback, value: (value, fallback) => value ?? fallback,
        number: (value, fallback) => value ?? fallback, safeName: name => name,
        properties: { godrays: { value: enabled } }, partial: true, warn: message => warnings.push(message), payload
      });
    } finally {
      godRays.verifyGraph = original;
    }
    return { manifest, payload, warnings, graphReads };
  }
  const on = run(true);
  assert.equal(on.manifest.version, 30);
  assert.equal(on.graphReads, 1);
  assert.deepEqual(on.manifest.assets.map(asset => asset.role), [undefined, 'data', 'data']);
  assert.deepEqual(on.manifest.scene.layers.map(layer => layer.effects.map(e => [e.type, e.noise, e.mask, e.copyBackground])),
    [[['godrays', 1, 2, false]], [['godrays', 1, 2, true]]]);
  assert(on.warnings.some(message => message.includes('initial user visibility')));
  const off = run(false);
  assert.equal(off.manifest.version, 2);
  assert.equal(off.graphReads, 0);
  assert(off.manifest.scene.layers.every(layer => layer.effects.length === 0));
  const rejected = run(true, true);
  assert.equal(rejected.manifest.version, 2);
  assert.equal(rejected.manifest.assets.length, 1);
  assert.equal(rejected.payload.length, 1);
  assert(rejected.warnings.some(message => message.includes('maps require one static surface')));
});
