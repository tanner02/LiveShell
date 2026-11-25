'use strict';

const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const test = require('node:test');
const tint = require('../tools/we_tint.cjs');
const { buildScene } = require('../tools/we_scene.cjs');
const { collectSceneScripts } = require('../tools/we_scenescript.cjs');
const { openPackage } = require('../tools/we_package.cjs');

function stage(pass, visible) {
  return { file: tint.file, ...(pass ? { passes: [pass] } : {}), ...(visible === undefined ? {} : { visible }) };
}

test('Tint normalizes the stock blend modes and saved controls', () => {
  assert.deepEqual(tint.normalize(stage()), {
    type: 'tint', blendMode: 30, color: [1, 0, 0], opacity: 1, maskTexture: null, implicitMask: false, opaqueNormal: true,
  });
  for (let mode = 0; mode <= 32; ++mode) {
    const filter = tint.normalize(stage({ combos: { BLENDMODE: mode }, constantshadervalues: {
      color: { value: '0.1 0.2 0.3', user: null, script: null }, alpha: '0.8',
    } }));
    assert.equal(filter.blendMode, mode);
    assert.deepEqual(filter.color, [.1, .2, .3]);
    assert.equal(filter.opacity, .8);
  }
  for (const pass of [
    { combos: { BLENDMODE: 33 } }, { combos: { CUSTOM: 1 } },
    { textures: ['framebufferOverride', null] }, { textures: [null, '_rt_FullFrameBuffer'] },
    { textures: [null, 'masks/../asset'] }, { textures: [null, 'masks/static'], combos: { MASK: 0 } },
    { constantshadervalues: { color: [1, 0, -1] } },
    { constantshadervalues: { alpha: { script: 'update()' } } },
  ]) assert.throws(() => tint.normalize(stage(pass)), /Unsupported Tint/);
});

test('Tint accepts stock preview aliases and rejects ambiguous overrides', () => {
  const stockTint = tint.normalize(stage({ combos: { BLENDMODE: 2 }, constantshadervalues: { Color: '1 0 0' } }));
  assert.deepEqual([stockTint.blendMode, stockTint.color, stockTint.opacity], [2, [1, 0, 0], 1]);
  const stockClouds = tint.normalize(stage({ combos: { BLENDMODE: 0 }, constantshadervalues: {
    ui_editor_properties_color: '1 1 1', ui_editor_properties_alpha: 1,
  } }));
  assert.deepEqual([stockClouds.blendMode, stockClouds.color, stockClouds.opacity], [0, [1, 1, 1], 1]);
  assert.equal(tint.normalize(stage({ constantshadervalues: { Alpha: .4 } })).opacity, .4);

  assert.throws(() => tint.normalize(stage({ constantshadervalues: { Color: '1 0 0', color: '0 1 0' } })),
    /conflicting aliases for color/);
  assert.throws(() => tint.normalize(stage({ constantshadervalues: { alpha: 1, ui_editor_properties_alpha: .5 } })),
    /conflicting aliases for alpha/);
  assert.throws(() => tint.normalize({ ...stage(), passes: [
    { constantshadervalues: { Color: '1 0 0' } }, { constantshadervalues: { color: '0 1 0' } },
  ] }), /expected at most one pass override/);
});

test('Tint snapshots declared preset tokens and current import property values', () => {
  const visible = { value: false, user: { name: 'preset', condition: '1' } };
  const effect = stage({ constantshadervalues: {
    color: { value: '0.1 0.2 0.3', user: 'tintcolor' },
    alpha: { value: .5, script: 'export function update() { throw Error(); }' },
  } }, visible);
  const warnings = [];
  const properties = { preset: { type: 'combo', value: '1', options: [{ label: '1', value: '0' }, { value: '1' }] },
    tintcolor: { type: 'color', value: '0.4 0.5 0.6' } };
  const normalized = tint.normalize(effect, { properties, warn: warning => warnings.push(warning) });
  assert.deepEqual(normalized.color, [.4, .5, .6]);
  assert.equal(normalized.opacity, .5);
  assert(warnings.some(warning => warning.includes('Runtime Tint scripts and timelines are unsupported')));
  properties.preset.value = '0';
  assert.equal(tint.normalize(effect, { properties }), null);
  properties.preset.type = 'slider';
  assert.equal(tint.normalize(effect, { properties }), null);
  assert.equal(tint.normalize(stage(null, { value: true, user: 'show' }), {
    properties: { show: { type: 'bool', value: false } },
  }), null);
});

function build(effects, { legacy = false, badGraph = false, badMask = false, scripted = false,
  copybackground = false, flatSolid = false, layerScript = undefined, properties } = {}) {
  const manifest = { assets: [], scene: { width: 320, height: 180, layers: [] } };
  const warnings = [], payload = [];
  const value = (v, fallback) => v && typeof v === 'object' && 'value' in v ? v.value : v ?? fallback;
  const verify = tint.verifyGraph;
  const verifyWhite = tint.verifyWhite;
  let graphChecks = 0, whiteChecks = 0;
  tint.verifyGraph = () => {
    ++graphChecks;
    if (badGraph) throw Error('unrecognized graph member');
    return { maskReplacesOpacity: legacy };
  };
  tint.verifyWhite = () => ++whiteChecks;
  try {
    const objects = [{ id: 1, image: 'model', effects, copybackground,
      ...(flatSolid ? { size: [80, 40] } : {}),
      ...(layerScript ? { alpha: { value: 1, script: layerScript } } : {}) }];
    const model = flatSolid ? { material: 'material', solidlayer: true } : { material: 'material' };
    const pass = flatSolid
      ? { shader: 'flat', blending: 'translucent', cullmode: 'nocull', depthtest: 'disabled', depthwrite: 'disabled' }
      : { shader: 'genericimage2', textures: ['image'], blending: 'translucent' };
    const io = {
      flatSolids: flatSolid,
      json: name => name === 'model' ? model : { passes: [pass] },
      read: name => Buffer.from(name),
      parseTexture(raw) {
        const isMask = raw.toString().includes('mask');
        return { width: isMask ? 6 : 8, height: isMask ? 3 : 4, frames: isMask && badMask ? [{}] : [],
          surfaces: [{ width: 8, height: 4 }] };
      },
      convertTextureFrames({ width, height }) {
        return { width, height, images: [{ width, height, data: Buffer.alloc(width * height * 4, 73) }] };
      },
      value, vector: value, number: value, safeName: name => name, payload, properties,
      warn: warning => warnings.push(warning),
    };
    buildScene({ objects }, manifest, io);
    if (scripted || properties) collectSceneScripts({ objects }, manifest, { general: { properties } }, io);
  } finally {
    tint.verifyGraph = verify;
    tint.verifyWhite = verifyWhite;
  }
  return { manifest, payload, warnings, graphChecks, whiteChecks, effects: manifest.scene.layers[0].effects };
}

test('Tint user-only scene preserves saved visibility and authored effect slots', () => {
  const properties = {
    enabled: { type: 'bool', value: false },
    preset: { type: 'combo', value: 2, options: [{ value: '1' }, { value: 2 }] },
  };
  const show = { value: true, user: 'enabled' };
  const hide = { value: false, user: { name: 'preset', condition: '2' } };
  const spin = { file: 'effects/spin/effect.json' };
  const mixed = { value: false, user: 'enabled', animation: {} };
  const result = build([stage({}, hide), spin, stage({}, show), stage({}, mixed)], { properties });
  assert.equal(result.manifest.version, 81);
  assert.deepEqual(result.effects.map(effect => effect.type), ['tint', 'spin', 'tint']);
  assert.deepEqual(result.manifest.scene.layers[0].effectSlots,
    [{ effect: 0, visible: false }, { effect: 1 }, { effect: 2 }, null]);
  assert.deepEqual(result.manifest.scene.scripting.bindings, []);
  assert.deepEqual(result.manifest.scene.scripting.users, [
    { node: 0, owner: 'effect', effect: 0, property: 'effectVisible', setting: hide },
    { node: 0, owner: 'effect', effect: 2, property: 'effectVisible', setting: show },
  ]);
  const full = build([stage({ textures: [null, 'masks/tint'] }, show), ...Array(24).fill(spin)], { properties });
  assert.equal(full.graphChecks, 0);
  assert.equal(full.effects.length, 24);
  assert.equal(full.manifest.scene.scripting, undefined);
  assert(full.warnings.some(warning => warning.includes('initially hidden effect omitted')));

  const fallback = build([
    stage({}, { value: false, user: { name: 'preset', condition: '9' } }),
    stage({}, { value: false, user: { name: 'preset', condition: '01' } }),
    stage({}, { value: false, user: 'unknown' }),
    stage({}, { value: true, user: 'enabled', script: 'export function update() { return false; }' }),
  ], { properties });
  assert.deepEqual(fallback.effects.map(effect => effect.type), ['tint']);
  assert.equal(fallback.manifest.version, 28);
  assert.equal(fallback.manifest.scene.scripting, undefined);
});

test('Tint follows authored stage order and keeps padded mask sampling coordinates', () => {
  const mask = stage({ textures: [null, 'masks/tint'], constantshadervalues: { alpha: .4 }, combos: { BLENDMODE: 28 } });
  const spin = { file: 'effects/spin/effect.json' };
  const result = build([spin, mask, stage(null, false), mask]);
  assert.deepEqual(result.effects.map(effect => effect.type), ['spin', 'tint', 'tint']);
  assert.equal(result.manifest.version, 28);
  assert.deepEqual(result.effects[1], { type: 'tint', blendMode: 28, color: [1, 0, 0], opacity: .4,
    mask: 1, maskUvScale: [.75, .75], opaqueNormal: true });
  assert.deepEqual(result.effects[1], result.effects[2]);
  const asset = result.manifest.assets[1];
  assert.deepEqual([asset.width, asset.height, asset.role], [8, 4, 'data']);
  assert.equal(result.graphChecks, 1);

  const flatCapture = build([mask], { flatSolid: true, copybackground: true });
  assert.equal(flatCapture.manifest.scene.layers[0].source, 'composition');
  assert.equal(flatCapture.manifest.assets.length, 1);
  assert.deepEqual(flatCapture.effects[0], { ...result.effects[1], mask: 0 });

  const flatMask = build([mask, spin], { flatSolid: true });
  assert.equal(flatMask.manifest.version, 120);
  assert.equal(flatMask.manifest.scene.layers[0].source, 'solid');
  assert.deepEqual(flatMask.effects.map(effect => effect.type), ['tint', 'spin']);
  assert.deepEqual(flatMask.effects[0], { ...result.effects[1], mask: 0 });
  assert.equal(flatMask.manifest.assets.length, 1);
  const visibility = { value: false, user: 'enableTint' };
  const hiddenMask = build([{ ...mask, visible: visibility }], { flatSolid: true,
    properties: { enableTint: { type: 'bool', value: false } } });
  assert.equal(hiddenMask.manifest.version, 120);
  assert.equal(hiddenMask.manifest.scene.layers[0].source, 'solid');
  assert.deepEqual(hiddenMask.manifest.scene.layers[0].effectSlots, [{ effect: 0, visible: false }]);
  assert.deepEqual(hiddenMask.manifest.scene.scripting.users, [
    { node: 0, owner: 'effect', effect: 0, property: 'effectVisible', setting: visibility },
  ]);

  const legacy = build([mask], { legacy: true });
  assert.equal(legacy.effects[0].opacity, 1);
  assert(legacy.warnings.some(warning => warning.includes('legacy mask in place of authored alpha')));
  const legacyWhite = build([stage({ combos: { MASK: 1 }, constantshadervalues: { alpha: .4 } })], { legacy: true });
  assert.equal(legacyWhite.effects[0].opacity, 1);
  assert.equal(legacyWhite.effects[0].mask, -1);
  assert.equal(legacyWhite.whiteChecks, 1);

  for (const options of [{ badGraph: true }, { badMask: true }]) {
    const rejected = build([mask, spin], options);
    assert.equal(rejected.manifest.version, 2);
    assert.deepEqual(rejected.effects.map(effect => effect.type), ['spin']);
    assert.equal(rejected.manifest.assets.length, 1);
    assert.equal(rejected.payload.length, 1);
    assert(rejected.warnings.some(warning => warning.includes('Unsupported effect omitted: Object 1 effect 0 Tint')));
  }
  const hidden = build([stage(null, false)]);
  assert.equal(hidden.graphChecks, 0);
  assert.equal(hidden.manifest.version, 2);
});

test('SceneScript retains named and numeric effect slots in authored order', () => {
  const effects = [
    { file: 'effects/unsupported/effect.json' },
    { ...stage({ combos: { BLENDMODE: 26 }, constantshadervalues: { alpha: .4 },
      textures: [null, 'masks/tint'] }, false), name: '混合 Hue' },
    { file: 'effects/opacity/effect.json', name: '混合 Hue', passes: [{ constantshadervalues: {
      alpha: { value: .25, script: 'export function update(value) { return value; }' },
    } }] },
    { file: 'effects/pulse/effect.json', name: 'Elided' },
    { file: 'effects/spin/effect.json', name: 'x'.repeat(129) },
  ];
  const result = build(effects, { scripted: true });
  assert.equal(result.manifest.version, 70);
  assert.deepEqual(result.manifest.scene.layers[0].effectSlots, [
    null, { effect: 0, name: '混合 Hue', visible: false }, { effect: 1, name: '混合 Hue' },
    null, { effect: 2 },
  ]);
  assert.deepEqual(result.effects.map(effect => effect.type), ['tint', 'opacity', 'spin']);
  assert.equal(result.effects[0].opacity, .4);
  assert.equal(result.effects[0].mask, 1);
  assert.equal(result.manifest.scene.scripting.bindings[0].effect, 1);
  assert.match(result.warnings.join('\n'), /effect name exceeded its supported bounds/);

  const copied = build([effects[1]], { scripted: true, copybackground: true,
    layerScript: 'export function update(value) { return value; }' });
  assert.equal(copied.manifest.scene.layers[0].copyBackground, true);
  assert.deepEqual(copied.manifest.scene.layers[0].effectSlots, [result.manifest.scene.layers[0].effectSlots[1]]);

  const broken = build(effects, { scripted: true, badMask: true });
  assert.equal(broken.manifest.scene.layers[0].effectSlots[1], null);
  assert.equal(broken.manifest.scene.scripting.bindings[0].effect, 0);
  assert.equal(broken.manifest.assets.length, 1);
  assert.equal(broken.payload.length, 1);

  effects[2].passes[0].constantshadervalues.alpha = .25;
  const noScripts = build(effects, { scripted: true });
  assert.equal(noScripts.manifest.scene.layers[0].effectSlots, undefined);
  assert.equal(noScripts.graphChecks, 0);
});

const steam = process.env.LIVESHELL_STEAM_ROOT || 'C:/Program Files (x86)/Steam/steamapps';
const installed = process.env.LIVESHELL_WE_ASSETS || path.join(steam, 'common/wallpaper_engine/assets');
const workshop = process.env.LIVESHELL_WORKSHOP_ROOT || path.join(steam, 'workshop/content/431960');
const packed = path.join(workshop, '2156479578/scene.pkg');

test('Tint verifies installed graph fallback and rejects a shadowing custom fragment',
  { skip: !fs.existsSync(path.join(installed, tint.file)) }, () => {
    const read = name => fs.readFileSync(path.join(installed, name));
    assert.deepEqual(tint.verifyGraph(read), { maskReplacesOpacity: false });
    assert.throws(() => tint.verifyGraph(name => name === 'shaders/effects/tint.frag' ? Buffer.from('custom') : read(name)),
      /unrecognized graph member shaders\/effects\/tint\.frag/);
  });

test('Tint verifies the legacy packaged shader with installed includes',
  { skip: !fs.existsSync(packed) || !fs.existsSync(path.join(installed, 'shaders/common_blending.h')) }, () => {
    const source = openPackage(packed, name => name);
    try {
      const read = (name, limit) => source.read(name, limit) ?? fs.readFileSync(path.join(installed, name));
      assert.deepEqual(tint.verifyGraph(read), { maskReplacesOpacity: true });
    } finally {
      source.close();
    }
  });

for (const name of ['tint', 'pulse', 'clouds']) {
  const preview = path.join(installed, 'effects', name, 'preview');
  const previewFile = path.join(preview, tint.file);
  const shader = 'shaders/effects/tint.frag';
  test(`Tint verifies the complete ${name} preview graph and uses its shader defaults`,
    { skip: !fs.existsSync(previewFile) }, () => {
      const read = file => {
        const local = path.join(preview, file);
        return fs.readFileSync(fs.existsSync(local) ? local : path.join(installed, file));
      };
      const verify = () => tint.verifyGraph(read);
      const graph = verify();
      const unmasked = name !== 'clouds';
      assert.equal(graph.maskReplacesOpacity, !unmasked);
      const filter = tint.normalize(stage(), { verify });
      assert.deepEqual([filter.blendMode, filter.color, filter.opaqueNormal], [2, [1, 1, 1], !unmasked]);
      if (unmasked) {
        assert.throws(() => tint.normalize(stage({ combos: { MASK: 1 } }), { verify }), /mask is unavailable/);
        assert.equal(tint.normalize(stage({ combos: { BLENDMODE: 0, MASK: 0 } }), { verify }).opaqueNormal, false);
      }
      assert.throws(() => tint.verifyGraph(file => file === shader ?
        fs.readFileSync(path.join(installed, 'effects/tint', shader)) : read(file)), /unrecognized graph member/);
    });
}

test('Tint retains authored color users and alpha callbacks through named slots', () => {
  const rgb = { value: '0.2 0.3 0.4', user: 'accent' };
  const script = 'export function update(value) { return thisObject.alpha * 0.5; }';
  const alpha = { value: .8, script };
  const effect = stage({ constantshadervalues: { color: rgb, alpha } });
  const properties = { accent: { type: 'color', value: '0.4 0.5 0.6' } };
  const result = build([effect], { properties });
  assert.equal(result.manifest.version, 119);
  assert.deepEqual(result.effects[0].color, [.4, .5, .6]);
  assert.equal(result.effects[0].opacity, .8);
  assert.deepEqual(result.manifest.scene.layers[0].effectSlots, [{ effect: 0 }]);
  const { bindings, users } = result.manifest.scene.scripting;
  assert.deepEqual(users, [{ node: 0, owner: 'effect', effect: 0, property: 'tintColor', setting: rgb }]);
  assert.equal(bindings.length, 1);
  const { module, ...binding } = bindings[0];
  assert.match(module, /^embedded\/[a-f0-9]{64}\.js$/);
  assert.deepEqual(binding, { node: 0, owner: 'effect', effect: 0, property: 'tintAlpha', overrides: {} });
  const aliases = build([stage({ constantshadervalues: { Color: rgb, ui_editor_properties_alpha: alpha } })],
    { properties });
  assert.deepEqual(aliases.effects, result.effects);
  assert.deepEqual(aliases.manifest.scene.scripting, result.manifest.scene.scripting);
  const legacy = build([stage({ textures: [null, 'masks/tint'], constantshadervalues: { color: rgb, alpha } })],
    { properties, legacy: true });
  assert.equal(legacy.effects[0].opacity, 1);
  assert.equal(legacy.manifest.scene.scripting.bindings.length, 0);
  assert.equal(legacy.manifest.scene.scripting.users[0].property, 'tintColor');
  assert(legacy.warnings.some(warning => warning.includes('legacy mask in place of authored alpha')));
});

test('SceneScript-retained hidden Tint preserves user controls and remaps existing effect bindings', () => {
  const color = { value: '0.2 0.3 0.4', user: 'accent' };
  const alpha = { value: .8, user: 'intensity' };
  const properties = {
    accent: { type: 'color', value: '0.4 0.5 0.6' },
    intensity: { type: 'slider', value: .6 },
  };
  const hidden = { ...stage({ textures: [null, 'masks/tint'], constantshadervalues: { color, alpha } }, false),
    name: 'Tint' };
  const script = 'export function update(value) { return value; }';
  const opacity = { file: 'effects/opacity/effect.json', passes: [{ constantshadervalues: {
    alpha: { value: .25, script },
  } }] };
  const result = build([hidden, opacity], { properties });
  assert.equal(result.manifest.version, 119);
  assert.deepEqual(result.manifest.scene.layers[0].effectSlots, [
    { effect: 0, name: 'Tint', visible: false }, { effect: 1 },
  ]);
  assert.deepEqual(result.effects.map(effect => effect.type), ['tint', 'opacity']);
  assert.deepEqual(result.effects[0].color, [.4, .5, .6]);
  assert.equal(result.effects[0].opacity, .6);
  const hiddenUsers = [
    { node: 0, owner: 'effect', effect: 0, property: 'tintColor', setting: color },
    { node: 0, owner: 'effect', effect: 0, property: 'tintAlpha', setting: alpha },
  ];
  assert.deepEqual(result.manifest.scene.scripting.users, hiddenUsers);
  assert.equal(result.manifest.scene.scripting.bindings[0].effect, 1);
  assert.equal(result.warnings.length, 0);

  const legacy = build([hidden, opacity], { properties, legacy: true });
  assert.equal(legacy.effects[0].opacity, 1);
  assert.deepEqual(legacy.manifest.scene.scripting.users, [hiddenUsers[0]]);

  const broken = build([hidden, opacity], { properties, badMask: true });
  assert.deepEqual(broken.manifest.scene.layers[0].effectSlots, [null, { effect: 0 }]);
  assert.deepEqual(broken.manifest.scene.scripting.users, []);
  assert.equal(broken.manifest.scene.scripting.bindings[0].effect, 0);
  assert.equal(broken.manifest.assets.length, 1);
  assert.equal(broken.payload.length, 1);

  const isolated = build([hidden], { properties });
  assert.equal(isolated.graphChecks, 0);
  assert.equal(isolated.manifest.scene.scripting, undefined);

  const scriptedHidden = stage({ constantshadervalues: { color, alpha: { value: .8, script } } }, false);
  const fallback = build([scriptedHidden, opacity], { properties });
  assert.equal(fallback.effects[0].opacity, .8);
  assert.equal(fallback.manifest.scene.scripting.bindings.length, 1);
  assert(fallback.warnings.some(warning => warning.includes('alpha uses its saved value')));
});
