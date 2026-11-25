'use strict';

const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const test = require('node:test');
const blend = require('../tools/we_blend.cjs');
const { buildScene } = require('../tools/we_scene.cjs');
const { collectSceneScripts } = require('../tools/we_scenescript.cjs');
const { openPackage } = require('../tools/we_package.cjs');

const packed = { dialect: 'packed' };
const installed = { dialect: 'installed' };
const stage = (pass, visible) => ({ file: blend.file, passes: [pass], visible });

test('Blend normalizes one untransformed source and translates stock blend modes', () => {
  assert.deepEqual(blend.normalize({ file: blend.file }, installed), {
    type: 'textureblend', texture: 'util/white', blendMode: 2, multiply: 1,
  });
  for (let mode = 0; mode <= 32; ++mode) {
    const normalized = blend.normalize(stage({
      combos: { BLENDMODE: String(mode), NUMBLENDTEXTURES: '1', TRANSFORMREPEAT: 2 },
      textures: [null, { name: 'masks/light 4k' }],
      constantshadervalues: { multiply: '1.75', multiply2: { value: 1, script: 'unused()' }, alpha: 1 },
    }), packed, { warn: assert.fail });
    assert.deepEqual(normalized, { type: 'textureblend', texture: 'masks/light 4k', blendMode: mode, multiply: 1.75 });
  }
  assert.equal(blend.normalize(stage({ constantshadervalues: { multiply: 2 } }, true), packed).multiply, 2);
  assert.throws(() => blend.normalize(stage({ constantshadervalues: { multiply: 1.75 } }), installed), /multiply.*\[0, 1\]/);
  assert.equal(blend.normalize({ file: blend.file, visible: false }), null);
});

test('Blend uses an explicit static fallback for both media thumbnail providers', () => {
  for (const name of ['$mediaThumbnail', '$mediaPreviousThumbnail']) {
    const warnings = [];
    const options = { warn: message => warnings.push(message) };
    const pass = { textures: [null, { name: 'fallback' }], usertextures: [null, { type: 'system', name }] };
    assert.throws(() => blend.normalize(stage({ ...pass, constantshadervalues: { multiply: 3 } }), packed, options), /multiply/);
    assert.equal(blend.normalize(stage(pass, false), packed, options), null);
    assert.deepEqual(warnings, []);
    assert.deepEqual(blend.normalize(stage(pass), packed, options), {
      type: 'textureblend', texture: 'fallback', blendMode: 2, multiply: 1,
      mediaArtwork: name === '$mediaThumbnail' ? 'current' : 'previous',
    });
    assert.deepEqual(warnings, ['Texture slot 1 uses its saved static fallback when ' + name + ' artwork is unavailable.']);
  }
});

test('Blend collects numeric runtime multiply and retains saved values for unsupported settings', () => {
  const warnings = [], bindings = [];
  const properties = {
    amount: { type: 'slider', value: 0.3 }, hidden: { type: 'bool', value: false },
    preset: { type: 'combo', value: '1', options: [{ value: '0' }, { value: '1' }] },
  };
  const options = { properties, warn: message => warnings.push(message), reportBinding: binding => bindings.push(binding) };
  const pass = constantshadervalues => ({ textures: [null, 'image'], constantshadervalues });
  const binding = stage(pass({ multiply: { value: .5, user: 'amount' } }), {
    value: false, user: { name: 'preset', condition: '1' },
  });
  assert.equal(blend.normalize(binding, installed, options).multiply, .3);
  assert.match(warnings.shift(), /visibility uses its initial combo selection/);
  assert.deepEqual(bindings.shift(), { key: 'multiply', property: 'multiply', setting: { value: .5, user: 'amount' } });
  properties.preset.value = '0';
  assert.equal(blend.normalize(binding, installed, options), null);
  assert.match(warnings.shift(), /visibility uses its initial combo selection/);
  assert.equal(blend.normalize(stage({}, { value: true, user: 'hidden' }), installed, options), null);
  assert.match(warnings.shift(), /visibility uses its initial user value/);

  const script = 'export function update(value) { return value + .25; }';
  const scriptproperties = { speed: .5 };
  assert.equal(blend.normalize(stage(pass({ multiply: { value: '0', script, scriptproperties },
    multiply2: { value: 0, script: 'unused()' } })), packed, options).multiply, 0);
  assert.deepEqual(bindings.shift(), { key: 'multiply', property: 'multiply', setting: { value: 0, script, scriptproperties } });
  assert.equal(blend.normalize(stage(pass({ multiply: { value: 0, animation: { c0: [] } } })), packed, options).multiply, 0);
  assert.match(warnings.shift(), /multiply uses its saved value.*Runtime Blend timelines/);
  assert.equal(blend.normalize(stage(pass({ multiply: { value: .5, user: 'unknown' } })), packed, options).multiply, .5);
  assert.match(warnings.shift(), /uses its saved value.*unknown could not be resolved/);
  assert.throws(() => blend.normalize(stage(pass({ multiply: { value: 1.25, script } })), installed, options), /multiply.*\[0, 1\]/);
  properties.amount.value = 1.25;
  assert.throws(() => blend.normalize(stage(pass({ multiply: { value: .5, user: 'amount' } })), installed, options), /multiply.*\[0, 1\]/);
  assert.deepEqual(bindings, []);
  assert.deepEqual(warnings, []);
});

test('Blend rejects unsupported branches, texture providers, and malformed active controls', () => {
  const provider = { type: 'system', name: '$mediaThumbnail' };
  const mediaPass = textures => ({ textures, usertextures: [null, provider] });
  for (const [pass, diagnostic] of [
    [{ combos: { NUMBLENDTEXTURES: 2 } }, /NUMBLENDTEXTURES/],
    [{ combos: { TRANSFORMUV: 1 } }, /TRANSFORMUV/],
    [{ combos: { WRITEALPHA: 1 } }, /WRITEALPHA/],
    [{ combos: { OPACITYMASK: 1 } }, /OPACITYMASK/],
    [{ combos: { BLENDMODE: 33 } }, /BLENDMODE/],
    [{ combos: { CUSTOM: 1 } }, /CUSTOM/],
    [{ textures: ['framebuffer', 'asset'] }, /framebuffer/],
    [{ textures: [null, 'asset', 'second'] }, /single Blend source/],
    [{ textures: [null, 'asset', null, null, null, null, null, 'mask'] }, /opacity mask texture/],
    [{ textures: [null, '_rt_imageLayerComposite_635_a'] }, /render-target Blend source/],
    [{ textures: [null, '$mediaPreviousThumbnail'] }, /dynamic Blend texture provider/],
    [mediaPass(undefined), /requires an explicit static Blend fallback/],
    [mediaPass([null, { name: '' }]), /requires an explicit static Blend fallback/],
    [mediaPass([null, '$mediaThumbnail']), /dynamic Blend texture provider/],
    [mediaPass([null, '_rt_imageLayerComposite_635_a']), /render-target Blend source/],
    [{ textures: [null, 'placeholder'], usertextures: [provider] }, /dynamic texture provider/],
    [{ textures: [null, 'placeholder'], usertextures: [null, null, provider] }, /dynamic texture provider/],
    [{ textures: [null, 'placeholder'], usertextures: [null, { ...provider, name: '$other' }] }, /dynamic texture provider/],
    [{ textures: [null, 'placeholder'], usertextures: [null, { ...provider, type: 'user' }] }, /dynamic texture provider/],
    [{ textures: [null, '../image'] }, /canonical logical texture/],
    [{ constantshadervalues: { multiply: 2.01 } }, /multiply/],
    [{ constantshadervalues: { multiply: NaN } }, /multiply/],
    [{ constantshadervalues: { multiply: { user: 'amount' } } }, /saved value/],
    [{ constantshadervalues: { multiply: { value: 1, user: '' } } }, /name a property/],
  ]) assert.throws(() => blend.normalize(stage(pass), packed), diagnostic);
  assert.throws(() => blend.normalize({ file: blend.file, passes: [{}, {}] }, packed), /at most one/);
});

function importBlendTest(multiply, configureEffects = () => {}) {
  const manifest = { version: 2, assets: [], scene: { width: 320, height: 180, layers: [] } };
  const warnings = [], payload = [];
  const value = (entry, fallback) => entry ?? fallback;
  const read = name => Buffer.from(name);
  const verify = blend.verifyGraph;
  let checks = 0;
  blend.verifyGraph = () => { ++checks; return packed; };
  const scene = {
    objects: [{ id: 1, image: 'model', effects: [
      { file: 'effects/spin/effect.json' },
      stage({ textures: [null, 'overlay'], combos: { BLENDMODE: 0 } }),
      stage({ textures: [null, 'animated'] }),
      stage({ textures: [null, 'overlay'], constantshadervalues: { multiply } }),
    ] }],
  };
  configureEffects(scene.objects[0].effects);
  const properties = { amount: { type: 'slider', value: .5 } };
  const io = {
    json: name => name === 'model' ? { material: 'material' } :
      { passes: [{ shader: 'genericimage2', textures: ['image'], blending: 'translucent' }] },
    parseTexture(raw) {
      const animated = raw.toString().includes('animated');
      const overlay = raw.toString().includes('overlay');
      return { width: overlay ? 6 : 8, height: overlay ? 3 : 4,
        surfaces: [{ width: 8, height: 4 }], frames: animated ? [{}] : [] };
    },
    convertTextureFrames({ width, height }) {
      return { width, height, images: [{ width, height, data: Buffer.alloc(width * height * 4, 73) }] };
    },
    read, value, vector: value, number: value, safeName: name => name, payload, partial: true, properties,
    warn: message => warnings.push(message),
  };
  try {
    buildScene(scene, manifest, io);
  } finally {
    blend.verifyGraph = verify;
  }
  collectSceneScripts(scene, manifest, { general: { properties } }, io);
  return { manifest, warnings, payload, checks };
}

test('Blend imports color backing, authored order, reuse and partial omission', () => {
  const { manifest, warnings, payload, checks } = importBlendTest(.5);
  const effects = manifest.scene.layers[0].effects;
  assert.deepEqual(effects.map(effect => effect.type), ['spin', 'textureblend', 'textureblend']);
  assert.deepEqual(effects.slice(1), [
    { type: 'textureblend', texture: 1, blendMode: 0, multiply: 1, textureUvScale: [.75, .75] },
    { type: 'textureblend', texture: 1, blendMode: 2, multiply: .5, textureUvScale: [.75, .75] },
  ]);
  assert.equal(manifest.version, 29);
  assert.equal(checks, 1);
  assert.equal(manifest.assets.length, 2);
  assert.equal(payload.length, 2);
  const color = manifest.assets[1];
  assert.equal(color.role, undefined); // Color is the default asset role.
  assert.deepEqual([color.width, color.height], [8, 4]);
  assert(warnings.some(message => /Unsupported effect omitted: Object 1 effect 2 Blend.*static surface/.test(message)));
});

test('Blend imports the media fallback through the ordinary color texture path', () => {
  const { manifest, warnings, payload } = importBlendTest(.5, effects => {
    effects[1].passes[0].usertextures = [null, { type: 'system', name: '$mediaThumbnail' }];
  });
  assert.deepEqual(manifest.scene.layers[0].effects[1], {
    type: 'textureblend', texture: 1, blendMode: 0, multiply: 1, textureUvScale: [.75, .75], mediaArtwork: 'current',
  });
  assert.equal(manifest.version, 112);
  assert.equal(payload.length, 2);
  assert(warnings.some(message => /Object 1 effect 1 Blend Texture slot 1 uses its saved static fallback when \$mediaThumbnail artwork is unavailable\./.test(message)));
});

test('Blend imports SceneScript callbacks and user mapping for the retained effect index', () => {
  const script = 'export function update(value) { return value * .5; }';
  const { manifest, warnings } = importBlendTest({ value: .75, user: 'amount', script });
  assert.equal(manifest.version, 70);
  assert.deepEqual(manifest.scene.layers[0].effectSlots, [{ effect: 0 }, { effect: 1 }, null, { effect: 2 }]);
  assert.equal(manifest.scene.layers[0].effects[2].multiply, .5);
  const { bindings, modules, users } = manifest.scene.scripting;
  assert.equal(modules.length, 1);
  assert.equal(modules[0].source, script);
  assert.deepEqual(bindings, [{ node: 0, owner: 'effect', effect: 2, property: 'multiply', module: modules[0].name, overrides: {} }]);
  assert.deepEqual(users, [{ node: 0, owner: 'effect', effect: 2, property: 'multiply', setting: { value: .75, user: 'amount', script } }]);
  assert(!warnings.some(message => message.includes('constantshadervalues.multiply:')));
});

test('Blend imports script-only visibility with saved hidden state and remaps both effect targets', () => {
  const script = 'export function update(value) { return !value; }';
  const scriptproperties = { enabled: true };
  const multiply = { value: .75, user: 'amount', script: 'export function update(value) { return value * .5; }' };
  const { manifest, warnings } = importBlendTest(multiply, effects => {
    effects.unshift({ file: 'effects/spin/effect.json', name: 'Hidden spin', visible: false });
    Object.assign(effects.at(-1), { name: 'Overlay', visible: { value: false, script, scriptproperties } });
  });
  const layer = manifest.scene.layers[0];
  assert.equal(manifest.version, 80);
  assert.deepEqual(layer.effects.map(effect => effect.type), ['spin', 'spin', 'textureblend', 'textureblend']);
  assert.deepEqual(layer.effectSlots, [
    { effect: 0, name: 'Hidden spin', visible: false }, { effect: 1 }, { effect: 2 }, null,
    { effect: 3, name: 'Overlay', visible: false },
  ]);
  const { bindings, modules, users } = manifest.scene.scripting;
  assert.deepEqual(bindings, [
    { node: 0, owner: 'effect', effect: 3, property: 'multiply', module: modules[0].name, overrides: {} },
    { node: 0, owner: 'effect', effect: 3, property: 'effectVisible', module: modules[1].name, overrides: scriptproperties },
  ]);
  assert.equal(modules[1].source, script);
  assert.deepEqual(users.map(user => [user.effect, user.property]), [[3, 'multiply']]);
  assert(!warnings.some(message => /visibility scripts|effects\.4\.visible/.test(message)));
});

test('Blend visibility accepts an unnamed slot at the authored source limit', () => {
  const script = 'export function update(value) { return !value; }';
  const { manifest } = importBlendTest(.5, effects => {
    const target = effects.pop();
    target.visible = { value: true, script };
    while (effects.length < 127) effects.push({ file: blend.file, visible: false });
    effects.push(target);
  });
  assert.equal(manifest.version, 80);
  assert.equal(manifest.scene.layers[0].effectSlots.length, 128);
  assert.deepEqual(manifest.scene.layers[0].effectSlots[127], { effect: 2 });
  assert.equal(manifest.scene.scripting.bindings[0].property, 'effectVisible');
});

test('Blend visibility falls back to the saved state without a supported script slot', () => {
  const script = 'export function update(value) { return !value; }';
  for (const [name, competing, limit] of [
    ['Overlay', { user: 'amount' }], ['Overlay', { animation: {} }], ['Overlay', {}, true],
  ]) {
    const { manifest, warnings } = importBlendTest(.5, effects => {
      const target = effects.pop();
      Object.assign(target, { name, visible: { value: false, script, ...competing } });
      if (limit) while (effects.length < 128) effects.push({ file: blend.file, visible: false });
      effects.push(target);
    });
    assert.equal(manifest.version, 29);
    assert.deepEqual(manifest.scene.layers[0].effects.map(effect => effect.type), ['spin', 'textureblend']);
    assert.equal(manifest.scene.scripting, undefined);
    assert(warnings.some(message => /visibility uses its saved value/.test(message)));
  }
});

test('Saved-hidden Blend uses spare capacity and leaves all 24 active passes intact', () => {
  const script = 'export function update(value) { return !value; }';
  for (const activeCount of [23, 24]) {
    const { manifest, warnings, payload, checks } = importBlendTest(.5, effects => {
      effects.length = 0;
      effects.push(stage({ textures: [null, 'hidden-overlay'] }, { value: false, script }));
      for (let i = 0; i < activeCount; ++i) effects.push({ file: 'effects/spin/effect.json' });
    });
    const layer = manifest.scene.layers[0];
    assert.equal(layer.effects.length, 24);
    assert.equal(layer.effects.filter(effect => effect.type === 'spin').length, activeCount);
    if (activeCount === 23) {
      assert.equal(layer.effects[0].type, 'textureblend');
      assert.deepEqual(layer.effectSlots[0], { effect: 0, visible: false });
      assert.equal(manifest.scene.scripting.bindings[0].effect, 0);
      assert.equal(manifest.version, 80);
      assert.equal(manifest.assets.length, 2);
      assert.equal(payload.length, 2);
      assert.equal(checks, 1);
    } else {
      assert.equal(manifest.scene.scripting, undefined);
      assert.equal(manifest.assets.length, 1);
      assert.equal(payload.length, 1);
      assert.equal(checks, 0);
      assert(warnings.some(message => /saved-hidden effect omitted at the 24-effect limit/.test(message)));
    }
  }
});

const steam = process.env.LIVESHELL_STEAM_ROOT || 'C:/Program Files (x86)/Steam/steamapps';
const assets = process.env.LIVESHELL_WE_ASSETS || path.join(steam, 'common/wallpaper_engine/assets');
const workshop = process.env.LIVESHELL_WORKSHOP_ROOT || path.join(steam, 'workshop/content/431960');
const windows = path.join(workshop, '2531810451/scene.pkg');
const readStock = name => fs.readFileSync(path.join(assets, name));
const stockExists = fs.existsSync(path.join(assets, blend.file));
const vertex = 'shaders/effects/blend.vert';
const fragment = 'shaders/effects/blend.frag';

const oldMaskedBlend = path.join(assets, 'effects/shake/preview', blend.file);
test('Blend recognizes the legacy masked definition for the source shader route', {
  skip: !fs.existsSync(oldMaskedBlend),
}, () => {
  const definition = fs.readFileSync(oldMaskedBlend);
  assert(blend.matchesLegacyMaskedGraph(() => definition));
  assert(!blend.matchesLegacyMaskedGraph(() => Buffer.concat([definition, Buffer.from('\n')])));
  if (stockExists) assert(!blend.matchesLegacyMaskedGraph(readStock));
});

test('Blend verifies the installed graph and white source and rejects shadowed members', { skip: !stockExists }, () => {
  assert.deepEqual(blend.verifyGraph(readStock), installed);
  blend.verifyWhite(readStock);
  for (const name of [blend.file, vertex, fragment, 'materials/effects/blend.json', 'shaders/common.h', 'shaders/common_blending.h'])
    assert.throws(() => blend.verifyGraph(key => key === name ? Buffer.from('altered') : readStock(key)), /unrecognized graph member/);
  assert.throws(() => blend.verifyWhite(() => Buffer.from('altered')), /unrecognized default white texture/);
});

test('Blend verifies the packed graph and normalizes three shipped overlays', {
  skip: !stockExists || !fs.existsSync(windows),
}, () => {
  const archive = openPackage(windows, name => name);
  try {
    const read = (name, limit) => archive.read(name, limit) ?? readStock(name);
    const graph = blend.verifyGraph(read);
    assert.deepEqual(graph, packed);
    assert.throws(() => blend.verifyGraph((name, limit) => name === vertex ? readStock('effects/blend/' + vertex) : read(name, limit)),
      /unrecognized graph member.*blend\.vert for packed/);
    const scene = JSON.parse(archive.read('scene.json', 4 * 1024 * 1024));
    const overlays = scene.objects.flatMap(object => (object.effects || []).filter(effect => blend.isKnown(effect.file))
      .map(effect => [object.id, effect]));
    const warnings = [], bindings = [];
    const actual = overlays.map(([id, effect]) => [id, effect.id, blend.normalize(effect, graph, {
      warn: message => warnings.push(message), reportBinding: binding => bindings.push(binding),
    })]);
    assert.deepEqual(actual, [
      [1487, 1031, { type: 'textureblend', texture: 'light 4k', blendMode: 0, multiply: 1 }],
      [1175, 1616, { type: 'textureblend', texture: 'light copilot 4k', blendMode: 0, multiply: 1 }],
      [1258, 1801, { type: 'textureblend', texture: 'v3 light', blendMode: 0, multiply: 1 }],
    ]);
    assert.deepEqual(warnings, []);
    assert.deepEqual(bindings.map(binding => [binding.key, binding.property, binding.setting.value]),
      Array.from({ length: 3 }, () => ['multiply', 'multiply', 1]));
    assert(bindings.every(binding => binding.setting.script.includes('engine.timeOfDay')));
  } finally {
    archive.close();
  }
});

for (const [project, objectID, effectID, name, texture, blendMode] of [
  ['3047405322', 6846, 6847, '$mediaThumbnail', 'masks/blend_mask_21913511', 2],
  ['3163060610', 135, 175, '$mediaPreviousThumbnail', 'workshop/2902937060/placeholder', 0],
]) {
  const source = path.join(workshop, project, 'scene.pkg');
  test('Blend normalizes the shipped ' + project + ' media fallback', { skip: !stockExists || !fs.existsSync(source) }, () => {
    const archive = openPackage(source, name => name);
    try {
      const read = (name, limit) => archive.read(name, limit) ?? readStock(name);
      const scene = JSON.parse(archive.read('scene.json', 16 * 1024 * 1024));
      const effect = scene.objects.find(object => object.id === objectID).effects.find(effect => effect.id === effectID);
      const warnings = [];
      assert.deepEqual(blend.normalize(effect, blend.verifyGraph(read), { warn: message => warnings.push(message) }), {
        type: 'textureblend', texture, blendMode, multiply: 1,
        mediaArtwork: name === '$mediaThumbnail' ? 'current' : 'previous',
      });
      assert.deepEqual(warnings, ['Texture slot 1 uses its saved static fallback when ' + name + ' artwork is unavailable.']);
    } finally {
      archive.close();
    }
  });
}
