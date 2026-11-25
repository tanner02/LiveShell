'use strict';

const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const test = require('node:test');
const { file, verifyGraph, verifyLegacyGraph, normalize } = require('../tools/we_blur.cjs');
const { importProject } = require('../tools/import_we.cjs');

const stock = { type: 'blur', kernels: [13, 13], scale: [1, 1], maskTexture: null,
  composite: 0, compositeColor: [1, 1, 1], compositeAlpha: 1, compositeOffset: [0, 0], blurAlpha: true };
const masked = { file, passes: [
  { id: 16 },
  { combos: { KERNEL: 1 }, constantshadervalues: { scale: { user: 'strength', value: '1 2' } } },
  { combos: { KERNEL: '2', VERTICAL: 1 }, constantshadervalues: { scale: '1.5 .5' } },
  { combos: { COMPOSITE: 1, BLURALPHA: 0 }, textures: [null, 'masks/blur_mask', null],
    constantshadervalues: { compositecolor: [0, .5, 1], compositealpha: .75, compositeoffset: '3.47 -4.45' } },
] };

test('normalizes stock Blur controls, including imported slider values and hidden effects', () => {
  assert.deepEqual(normalize({ file }), stock);
  assert.deepEqual(normalize(masked, { properties: { strength: { value: 1.25 } } }), {
    type: 'blur', kernels: [7, 3], scale: [1.25, .5], maskTexture: 'masks/blur_mask', composite: 1,
    compositeColor: [0, .5, 1], compositeAlpha: .75, compositeOffset: [3.47, -4.45], blurAlpha: false,
  });
  const hidden = { ...masked, visible: { user: 'enabled', value: true } };
  assert.equal(normalize(hidden, { properties: { enabled: { value: false } } }), null);
  assert.equal(normalize(hidden).composite, 1);
});

test('normalizes saved empty maps and the owning layer input in the stock combine slot', () => {
  const effect = { file, passes: [
    { combos: null, constantshadervalues: null },
    { combos: null, constantshadervalues: null },
    { combos: { VERTICAL: 1 }, constantshadervalues: null },
    { combos: null, constantshadervalues: null,
      textures: [null, 'masks/preview_mask', '_rt_imageLayerComposite_42_a'] },
  ] };
  assert.deepEqual(normalize(effect, { objectID: 42 }), { ...stock, maskTexture: 'masks/preview_mask' });
  assert.throws(() => normalize(effect, { objectID: 43 }), /cannot replace a graph-bound texture/);
  assert.throws(() => normalize(effect), /cannot replace a graph-bound texture/);
  for (const target of ['_rt_imageLayerComposite_42_b', 'materials/replacement']) {
    effect.passes[3].textures[2] = target;
    assert.throws(() => normalize(effect, { objectID: 42 }), /cannot replace a graph-bound texture/);
  }
});

test('rejects changes outside the reviewed stock routing and controls', () => {
  for (const mutate of [
    effect => { effect.passes[0].target = '_rt_FullFrameBuffer'; },
    effect => { effect.passes[0].combos = []; },
    effect => { effect.passes[0].constantshadervalues = false; },
    effect => { effect.passes[1].combos.KERNEL = 3; },
    effect => { effect.passes[2].combos.VERTICAL = 0; },
    effect => { effect.passes[3].combos.BLENDMODE = 4; },
    effect => { effect.passes[3].combos.COMPOSITEMONO = 1; },
    effect => { effect.passes[3].combos.MASK = 0; },
    effect => { effect.passes[3].textures[0] = 'replacement'; },
    effect => { effect.passes[3].textures[1] = '_rt_imageLayerComposite_17_a'; },
    effect => { effect.passes[3].constantshadervalues.compositealpha = 2.25; },
    effect => { effect.visible = { script: 'dynamic', value: true }; },
  ]) {
    const effect = structuredClone(masked);
    mutate(effect);
    assert.throws(() => normalize(effect), /Unsupported Blur:/);
  }
  assert.throws(() => verifyGraph((name, limit) => {
    assert.equal(name, file);
    assert.equal(limit, 64 * 1024);
    return Buffer.from('modified graph');
  }), /unrecognized graph member/);
});

const steam = 'C:/Program Files (x86)/Steam/steamapps';
const assets = process.env.LIVESHELL_WE_ASSETS || path.join(steam, 'common/wallpaper_engine/assets');
const workshop = process.env.LIVESHELL_WORKSHOP_ROOT || path.join(steam, 'workshop/content/431960');
const installed = fs.existsSync(path.join(assets, file));
function importEffects(id, sceneSettings) {
  const { manifest } = importProject(path.join(workshop, id), { assets, partial: true, sceneSettings });
  const effects = manifest.scene.layers.flatMap(layer => layer.effects.map((effect, slot) => ({
    id: manifest.scene.nodes[layer.node].id, node: layer.node, source: layer.source, slot, effect,
  })).filter(({ effect }) => effect.type === 'blur'));
  return { manifest, effects };
}

function blurVisibilityBindings(manifest, effects) {
  return manifest.scene.scripting.users.filter(binding => binding.owner === 'effect' &&
    binding.property === 'effectVisible' && effects.some(({ node, slot }) =>
      node === binding.node && slot === binding.effect)).map(({ node, effect, setting }) =>
    [manifest.scene.nodes[node].id, effect, setting]);
}

test('pins the installed stock graph, nested assets and shared shader headers', { skip: !installed }, () => {
  const files = new Set();
  verifyGraph((name, limit) => {
    files.add(name);
    const bytes = fs.readFileSync(path.join(assets, name));
    assert(bytes.length <= limit);
    return bytes;
  });
  assert(files.has('effects/blur/shaders/effects/blur_combine.frag'));
  assert(files.has('shaders/common_composite.h'));
  assert.throws(() => verifyGraph(name => name === 'shaders/common_composite.h'
    ? Buffer.from('changed header') : fs.readFileSync(path.join(assets, name))), /unrecognized graph member shaders\/common_composite\.h/);
});

const preview = path.join(assets, 'effects/blur/preview');
test('retains the masked effect in the unmodified installed stock Blur preview',
  { skip: !installed || !fs.existsSync(path.join(preview, 'scene.json')) }, () => {
    const { manifest, report } = importProject(preview, { assets, partial: true, sourceShaders: true,
      flatSolids: true, particleSprites: true, textureResolution: 'auto' });
    const layer = manifest.scene.layers.find(({ node }) => manifest.scene.nodes[node].id === 38);
    assert.deepEqual(layer.effects, [{ type: 'shadergraph', program: 0 }]);
    assert.equal(layer.blend, 'source-over');
    const [graph] = manifest.shaderGraphs;
    assert.deepEqual(graph.targets, [4, 4]);
    assert.deepEqual(graph.passes.map(({ target, inputs }) =>
      [target, inputs.map(({ slot, source }) => [slot, source])]), [
      [0, [[0, -1]]], [1, [[0, 0]]], [0, [[0, 1]]], [-1, [[0, 0], [2, -1]]],
    ]);
    for (const pass of graph.passes.slice(1, 3))
      assert.deepEqual(manifest.shaders[pass.program].uniforms,
        [{ name: 'g_Scale', type: 'vec2', value: [1, 1] }]);
    const [mask] = manifest.shaders[graph.passes[3].program].textures;
    assert.equal(mask.slot, 1);
    assert.match(manifest.assets[mask.asset].name, /^effectmask\/materials\/masks\/blur_combine_mask_/);
    assert.deepEqual(report.warnings, []);
    assert.throws(() => verifyLegacyGraph(name => name === 'shaders/effects/blur_combine.frag'
      ? Buffer.from('changed legacy shader') : fs.readFileSync(path.join(preview, name))),
    /unrecognized legacy graph member shaders\/effects\/blur_combine\.frag/);
  });

for (const [id, version, expected, copyLayers, visibilityBindings] of [
  ['3045632774', 61, [[26, undefined, 0, 13], [13317, 'composition', 0, 7]], [20, 97, 26, 63]],
  ['3257043844', 133, [[377, undefined, 1, 13], [142, undefined, 2, 13], [272, undefined, 2, 13]], [], [
    [377, 0, { value: true, user: 'bodyshadow' }],
    [142, 2, { value: true, user: 'bodyshadow' }],
    [272, 1, { value: true, user: 'hairshadow' }],
  ]],
]) {
  test('retains saved Blur effects in unmodified Workshop project ' + id,
    { skip: !installed || !fs.existsSync(path.join(workshop, id, 'scene.pkg')) }, () => {
      const { manifest, effects } = importEffects(id);
      assert.equal(manifest.version, version);
      assert.deepEqual(manifest.scene.layers.filter(layer => layer.copyBackground)
        .map(layer => manifest.scene.nodes[layer.node].id), copyLayers);
      assert.deepEqual(effects.map(({ id, source, effect }) => [id, source, effect.composite, effect.kernels[0]]), expected);
      if (visibilityBindings) assert.deepEqual(blurVisibilityBindings(manifest, effects), visibilityBindings);
      for (const { effect } of effects) {
        assert.deepEqual(effect.scale, [1, 1]);
        assert(effect.mask >= 0);
        assert.match(manifest.assets[effect.mask].name, /^effectmask\/materials\/masks\/blur_combine_mask_/);
      }
    });
}

test('keeps Blur slots stable across checkbox settings for Windows 11 Customizable Blur',
  { skip: !installed || !fs.existsSync(path.join(workshop, '2531810451', 'scene.pkg')) }, () => {
    const saved = importEffects('2531810451');
    const overridden = importEffects('2531810451', { bglayerblur: true, bgblurstrength: 1.5 });
    for (const [{ manifest, effects }, enabled, strength] of [[saved, false, 1], [overridden, true, 1.5]]) {
      assert(manifest.version >= 131);
      assert(manifest.scene.layers.some(layer => layer.fullscreenComposition));
      const { userProperties } = manifest.scene.scripting;
      assert.equal(userProperties.bglayerblur.value, enabled);
      assert.equal(userProperties.bgblurstrength.value, strength);
      assert.deepEqual(effects.filter(({ id }) => id === 1892)
        .map(({ slot, effect }) => [slot, effect.scale, effect.mask]), [[1, [strength, strength], -1]]);
      assert.deepEqual(blurVisibilityBindings(manifest, effects).filter(([id]) => id === 1892), [
        [1892, 1, { value: false, user: 'bglayerblur' }],
      ]);
    }
    const slots = ({ effects }) => effects.map(({ id, slot }) => [id, slot]);
    assert.deepEqual(slots(saved), slots(overridden));
  });
