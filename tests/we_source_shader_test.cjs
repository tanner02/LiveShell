'use strict';
const assert = require('node:assert/strict');
const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');
const { spawnSync } = require('node:child_process');
const { importProject } = require('../tools/import_we.cjs');
const { createSourceShaderImporter } = require('../tools/we_source_shader.cjs');
const composition = require('../tools/we_composition.cjs');

const root = fs.mkdtempSync(path.join(os.tmpdir(), 'we-source-shader-test-'));
const project = path.join(root, 'project');
const effectFile = 'effects/fixture/effect.json';
const materialFile = 'materials/effects/fixture.json';
const vertex = `
uniform mat4 g_ModelViewProjectionMatrix;
attribute vec3 a_Position;
attribute vec2 a_TexCoord;
varying vec2 v_TexCoord;
void main() {
  gl_Position = mul(vec4(a_Position, 1), g_ModelViewProjectionMatrix);
  v_TexCoord = a_TexCoord;
}
`;
const fragment = `
#include "test_math.h"
uniform sampler2D g_Texture0;
uniform sampler2D g_Texture1; // {"material":"mask","mode":"opacitymask","combo":"MASK"}
uniform vec4 g_Texture1Resolution;
uniform float g_Time;
uniform float u_Multiplier; // {"material":"Amount","default":0.25}
uniform vec3 u_Tint; // {"material":"Tint","default":"1 1 1"}
uniform vec3 u_NeverUsed; // {"material":"Ignored","default":"1 0 1"}
varying vec2 v_TexCoord;
void main() {
  vec4 color = texSample2D(g_Texture0, v_TexCoord);
#if MASK
  color.a *= texSample2D(g_Texture1, v_TexCoord * g_Texture1Resolution.zw / g_Texture1Resolution.xy).r;
#endif
#if VARIANT == 1
  color.rgb += u_Tint;
#elif VARIANT == 2
  color.rgb *= u_Tint;
#endif
  gl_FragColor = vec4(color.rgb * adjust(u_Multiplier, g_Time), color.a);
}
`;
const material = { shader: 'effects/fixture', blending: 'normal', cullmode: 'nocull',
  depthtest: 'disabled', depthwrite: 'disabled' };
const instance = pass => ({ file: effectFile, passes: [pass] });
const settings = { Amount: { value: .5, user: 'gain', script: 'throw new Error("executed")' }, Ignored: '1 0 0' };
const pass = { textures: [null, { name: 'mask', repeat: true }], constantshadervalues: settings };
const spin = { file: 'effects/spin/effect.json' };
const curve = (options = {}, channels = {}) => ({
  c0: [{ frame: 0, value: .25 }, { frame: 60, value: .75, step: true }],
  options: { fps: 60, length: 60, mode: 'single', startpaused: true, ...options },
  ...channels,
});

function put(name, data) {
  const file = path.join(project, name);
  fs.mkdirSync(path.dirname(file), { recursive: true });
  fs.writeFileSync(file, typeof data === 'string' || Buffer.isBuffer(data) ? data : JSON.stringify(data));
}
function tex(logicalWidth, logicalHeight, width, height, pixel, flags = 0, format = 0) {
  const numbers = values => {
    const bytes = Buffer.alloc(values.length * 4);
    values.forEach((value, i) => bytes.writeUInt32LE(value, i * 4));
    return bytes;
  };
  const data = Buffer.alloc(width * height * pixel.length).fill(Buffer.from(pixel));
  return Buffer.concat([Buffer.from('TEXV0005\0TEXI0001\0'),
    numbers([format, flags, width, height, logicalWidth, logicalHeight, 0]),
    Buffer.from('TEXB0001\0'), numbers([1, 1, width, height, data.length]), data]);
}
function animatedTex(durations) {
  const frames = Buffer.alloc(4 + durations.length * 32);
  frames.writeUInt32LE(durations.length);
  durations.forEach((duration, index) => {
    const offset = 4 + index * 32;
    frames.writeFloatLE(duration, offset + 4);
    frames.writeUInt32LE(index % 2, offset + 8);
    frames.writeUInt32LE(1, offset + 16);
    frames.writeUInt32LE(1, offset + 28);
  });
  const atlas = tex(2, 1, 2, 1, [36, 52, 18, 211], 6);
  atlas.set([92, 76, 114, 242], atlas.length - 4);
  return Buffer.concat([atlas, Buffer.from('TEXS0001\0'), frames]);
}
function scene(effects, object = {}) {
  put('scene.json', { general: { orthogonalprojection: { width: 16, height: 16 } },
    objects: [{ id: 1, image: 'models/quad.json', size: '16 16', origin: '8 8 0', effects, ...object }] });
}
function readOptIn(options = {}) {
  return importProject(project, { sourceShaders: true, scratchRoot: root, ...options });
}
function expectOmitted(effects, diagnostic, object, options) {
  scene(effects, object);
  const result = readOptIn(options);
  assert.equal(result.manifest.version, 5);
  assert.equal(result.manifest.shaders, undefined);
  assert.equal(result.manifest.shaderGraphs, undefined);
  assert.equal(result.manifest.assets.length, 1);
  assert.equal(result.report.shaders, undefined);
  assert.match(result.manifest.warnings.join('\n'), diagnostic);
}

try {
  put('project.json', { type: 'scene', file: 'scene.json', general: {
    properties: {
      gain: { type: 'slider', value: 4 },
      tint: { type: 'color', value: '.25 .75 1' },
      enabled: { type: 'bool', value: true },
      disabled: { type: 'bool', value: false },
      variant: { type: 'combo', value: '2', options: [{ value: '1' }, { value: '2' }] },
      fractional: { type: 'slider', value: 1.5 },
      wrongType: { type: 'textinput', value: '6' },
    },
  } });
  put('models/quad.json', { material: 'materials/quad.json' });
  put('materials/quad.json', { passes: [{ shader: 'genericimage', blending: 'translucent', textures: ['color'] }] });
  put('materials/color.tex', tex(2, 2, 2, 2, [120, 120, 40, 255]));
  put('materials/mask.tex', tex(2, 1, 4, 2, [127, 3, 7, 255]));
  const pulseFile = 'effects/pulse/effect.json';
  put(pulseFile, { passes: [{ material: 'materials/effects/pulse.json' }] });
  put('materials/effects/pulse.json', { passes: [{ ...material, shader: 'effects/pulse' }] });
  put('shaders/effects/pulse.vert', vertex);
  put('shaders/effects/pulse.frag', `
// [COMBO] {"combo":"PULSEALPHA","default":0}
uniform sampler2D g_Texture0;
uniform float g_Time;
varying vec2 v_TexCoord;
void main() {
  vec4 albedo = texSample2D(g_Texture0, v_TexCoord);
#if PULSEALPHA
  albedo.a *= smoothstep(0.0, 1.0, sin(g_Time * 5.87) * 0.5 + 0.5);
#endif
  gl_FragColor = saturate(albedo);
}`);
  scene([{ file: pulseFile, passes: [{ combos: { PULSEALPHA: 1 } }] }]);
  const alphaPulse = readOptIn();
  assert.deepEqual(alphaPulse.manifest.scene.layers[0].effects, [{ type: 'sourceshader', program: 0 }]);
  assert.equal(alphaPulse.report.shaders[0].combos.PULSEALPHA, 1);
  assert.match(alphaPulse.manifest.shaders[0].fragment, /albedo\.a\s*\*=\s*smoothstep/);
  const withoutSourceShaders = importProject(project, { scratchRoot: root });
  assert.deepEqual(withoutSourceShaders.manifest.scene.layers[0].effects, []);
  assert.match(withoutSourceShaders.report.warnings.join('\n'), /Pulse alpha requires --source-shaders/);
  scene([{ file: pulseFile, passes: [{ constantshadervalues: { tintlow: '0 0 0' } }] }]);
  const colorPulse = readOptIn();
  assert.equal(colorPulse.manifest.scene.layers[0].effects[0].type, 'pulse');
  assert.equal(colorPulse.manifest.shaders, undefined);
  for (const passes of [{}, [null]])
    expectOmitted([{ file: pulseFile, passes }], /Pulse: invalid material overrides/);
  put(effectFile, { passes: [{ material: materialFile }] });
  put(materialFile, { passes: [material] });
  put('shaders/effects/fixture.vert', vertex);
  put('shaders/effects/fixture.frag', fragment);
  put('shaders/test_math.h', 'float adjust(float amount, float time) { return amount + abs(sin(time)); }');
  put('materials/quad.json', { passes: [{ ...material, blending: 'translucent', textures: ['color', 'mask'] }] });
  scene([spin], { instance: { constantshadervalues: { Amount: .7, OldInactiveValue: 2 } } });
  assert.throws(() => importProject(project, { scratchRoot: root }), /Unsupported material shader/);
  const baseMaterial = readOptIn();
  const baseLayer = baseMaterial.manifest.scene.layers[0];
  assert.deepEqual(baseLayer.effects.map(effect => effect.type), ['shadergraph', 'spin']);
  assert.deepEqual(baseMaterial.manifest.shaderGraphs, [{ targets: [],
    passes: [{ program: 0, target: -1, inputs: [] }] }]);
  const baseProgram = baseMaterial.manifest.shaders[0];
  assert.deepEqual(baseProgram.textures, [
    { slot: 0, asset: baseLayer.asset, repeat: true, uvScale: [1, 1] },
    { slot: 1, asset: 1, repeat: true, uvScale: [1, 1] },
  ]);
  assert.equal(baseMaterial.manifest.assets[1].width, 2);
  assert.equal(baseMaterial.manifest.assets[1].height, 1);
  assert.equal(baseProgram.uniforms.find(uniform => uniform.name === 'u_Multiplier').value[0], .7);
  assert.equal(baseMaterial.report.shaders[0].baseMaterial, true);
  assert.match(baseMaterial.report.warnings.join('\n'), /Ignored literal without a shader uniform "OldInactiveValue"/);
  put('materials/animated-raster.tex', animatedTex([.25, .5]));
  scene([], { instance: { textures: ['animated-raster'] } });
  const animatedBase = readOptIn().manifest;
  assert.equal(animatedBase.version, 179);
  assert.equal(animatedBase.scene.layers[0].frames[0].asset, animatedBase.scene.layers[0].asset);
  assert.deepEqual(animatedBase.scene.layers[0].frames.map(({ duration }) => duration), [.25, .5]);
  assert(!animatedBase.shaders[0].textures.some(texture => texture.slot === 0));
  assert.deepEqual(animatedBase.shaders[0].inputs, [0]);
  assert.deepEqual(animatedBase.shaderGraphs[0].passes[0].inputs, [{ slot: 0, source: -1 }]);
  const legacyMaterial = { ...material, blending: 'translucent', textures: ['color', 'mask'],
    combos: { VARIANT: 1 }, constantshadervalues: { Amount: .1 }, usershadervalues: { tint: 'Tint', gain: 'Amount' } };
  put('materials/quad.json', { passes: [legacyMaterial] });
  put('materials/mask.tex', tex(2, 1, 4, 2, [127, 3], 0, 8));
  put('shaders/effects/fixture.frag', fragment.replace('  gl_FragColor =',
    '#if TEX1FORMAT == 8\n  color.rgb *= 0.125;\n#endif\n  gl_FragColor ='));
  scene([spin], { instance: { constantshadervalues: { u_Multiplier: .7 } } });
  const legacy = readOptIn({ sceneSettings: { tint: [0, .25, .75] } });
  assert.equal(legacy.report.shaders[0].passes[0].combos.TEX1FORMAT, 8);
  assert.match(legacy.manifest.shaders[0].fragment, /color\.rgb\s*\*=\s*0\.125/);
  assert.deepEqual(legacy.manifest.shaders[0].uniforms.find(uniform => uniform.name === 'u_Tint').value, [0, .25, .75]);
  assert.equal(legacy.manifest.shaders[0].uniforms.find(uniform => uniform.name === 'u_Multiplier').value[0], .7);
  scene([spin], { instance: { combos: { TEX1FORMAT: 0, VARIANT: 0 } } });
  const explicitFormat = readOptIn();
  assert.equal(explicitFormat.report.shaders[0].passes[0].combos.TEX1FORMAT, 0);
  assert.doesNotMatch(explicitFormat.manifest.shaders[0].fragment, /color\.rgb\s*\*=\s*0\.125/);
  assert.equal(explicitFormat.manifest.shaders[0].uniforms.find(uniform => uniform.name === 'u_Multiplier').value[0], 4);
  assert.equal(explicitFormat.manifest.shaders[0].uniforms.some(uniform => uniform.name === 'u_Tint'), false);
  put('materials/quad.json', { passes: [{ ...legacyMaterial, usershadervalues: { tint: 'Tint', gain: 'Tint' } }] });
  assert.throws(() => readOptIn(), /duplicate legacy shader target Tint/);
  put('materials/quad.json', { passes: [legacyMaterial] });
  put('shaders/effects/fixture.vert', vertex.replace('vec4(a_Position, 1)', 'vec4(a_Position * 0.5, 1)'));
  assert.throws(() => readOptIn(), /base material shader requires ordinary planar quad/);
  put('shaders/effects/fixture.vert', vertex);
  put('shaders/effects/fixture.frag', fragment);
  put('materials/mask.tex', tex(2, 1, 4, 2, [127, 3, 7, 255]));
  put('materials/quad.json', { passes: [{ shader: 'genericimage', blending: 'translucent', textures: ['color'] }] });
  for (const [count, schema] of [[32, 91], [33, 126], [65, 126]]) {
    put('scene.json', { general: { orthogonalprojection: { width: 16, height: 16 } },
      objects: Array.from({ length: count }, (_, i) => ({ id: i + 1, image: 'models/quad.json',
        size: '16 16', origin: '8 8 0', effects: [instance({ constantshadervalues: { Amount: i / 64 } })] })) });
    const large = readOptIn({ partial: true }).manifest;
    const retained = Math.min(64, count);
    assert.equal(large.version, schema);
    assert.equal(large.shaders.length, retained);
    assert.equal(large.scene.layers[retained - 1].effects[0].program, retained - 1);
    if (count > retained) {
      assert.match(large.warnings.join('\n'), /more than 64 source shader programs/);
      assert.deepEqual(large.scene.layers[retained].effects, []);
    }
  }
  scene([instance(pass), spin, { ...instance(pass), username: '' }]);
  const disabled = importProject(project, { scratchRoot: root }).manifest;
  assert.equal(disabled.version, 5);
  assert.equal(disabled.shaders, undefined);
  assert.deepEqual(disabled.scene.layers[0].effects.map(s => s.type), ['spin']);

  const imported = readOptIn();
  const { manifest, report } = imported;
  assert.equal(manifest.version, 32);
  assert.equal(manifest.shaders.length, 1);
  assert.deepEqual(manifest.scene.layers[0].effects.map(s => [s.type, s.program]),
    [['sourceshader', 0], ['spin', undefined], ['sourceshader', 0]]);
  assert.equal(manifest.assets[1].role, 'data');
  assert.equal(manifest.assets[1].width, 4);
  assert.equal(manifest.assets[1].height, 2);
  assert.deepEqual(manifest.shaders[0].uniforms, [{ name: 'u_Multiplier', type: 'float', value: [.5] }]);
  assert.deepEqual(manifest.shaders[0].textures, [{ slot: 1, asset: 1, repeat: true, uvScale: [.5, .5] }]);
  assert.match(manifest.shaders[0].vertex, /^#version 330 core\n/);

  const vertexRange = vertex.replace('attribute vec3 a_Position;',
    'uniform float u_Multiplier; // {"range":[0,0.5],"default":0.25,"material":"Amount"}\nattribute vec3 a_Position;')
    .replace('vec4(a_Position, 1)', 'vec4(a_Position * u_Multiplier, 1)');
  const fragmentRange = fragment.replace('"material":"Amount","default":0.25',
    '"material":"Amount","default":0.25,"range":[0.1,3]');
  put('shaders/effects/fixture.vert', vertexRange);
  put('shaders/effects/fixture.frag', fragmentRange);
  scene([instance({})]);
  assert.deepEqual(readOptIn().manifest.shaders[0].uniforms,
    [{ name: 'u_Multiplier', type: 'float', value: [.25] }]);
  for (const conflicting of [vertexRange.replace('"default":0.25', '"default":0.75'),
    vertexRange.replace('"material":"Amount"', '"material":"Other"')]) {
    put('shaders/effects/fixture.vert', conflicting);
    expectOmitted([instance({})], /conflicting uniform annotations: u_Multiplier/);
  }
  put('shaders/effects/fixture.vert', vertex);
  put('shaders/effects/fixture.frag', fragment);

  const slotFourFragment = fragment.replaceAll('g_Texture1', 'g_Texture4');
  put('shaders/effects/fixture.frag', slotFourFragment);
  scene([instance({}), instance({ ...pass, textures: Array(4).fill(null).concat(pass.textures[1]) })]);
  const expandedSlots = readOptIn();
  assert.equal(expandedSlots.manifest.version, 142);
  assert.deepEqual(expandedSlots.report.shaders.map(shader => shader.combos.MASK), [0, 1]);
  assert.deepEqual(expandedSlots.manifest.shaders.map(shader => shader.textures), [[],
    [{ slot: 4, asset: 1, repeat: true, uvScale: [.5, .5] }]]);
  scene([instance({ textures: Array(4).fill(null).concat('mask'), combos: { MASK: 0 } })]);
  assert.equal(readOptIn().manifest.version, 32);
  expectOmitted([instance({ textures: Array(8).fill(null).concat('mask') })], /unsupported texture slots/);
  put('shaders/effects/fixture.frag', slotFourFragment.replaceAll('g_Texture4', 'g_Texture8'));
  expectOmitted([instance({ combos: { MASK: 1 } })], /unsupported.*g_Texture8/);
  put('shaders/effects/fixture.frag', fragment);

  expectOmitted([{ ...instance(pass), username: 'Custom effect' }], /unsupported custom effect name/);

  const ownOutput = '_rt_imageLayerComposite_1_b';
  scene([instance(pass)]);
  const implicitPrevious = readOptIn().manifest;
  assert.equal(implicitPrevious.shaderGraphs, undefined);
  assert.deepEqual(implicitPrevious.scene.layers[0].effects, [{ type: 'sourceshader', program: 0 }]);

  const slotZeroDefault = name => fragment.replace('uniform sampler2D g_Texture0;',
    `uniform sampler2D g_Texture0; // ${JSON.stringify({ default: name })}`);
  const assertStaticZero = (width, height) => {
    const result = readOptIn().manifest;
    assert.deepEqual(result.scene.layers[0].effects, [{ type: 'shadergraph', program: 0 }],
      result.warnings.join('\n'));
    assert.deepEqual(result.shaderGraphs, [{ targets: [], passes: [{ program: 0, target: -1, inputs: [] }] }]);
    assert.deepEqual(result.shaders[0].inputs, []);
    assert.deepEqual(result.shaders[0].textures.map(texture => texture.slot), [0, 1]);
    const { asset } = result.shaders[0].textures[0];
    assert.deepEqual([result.assets[asset].width, result.assets[asset].height], [width, height]);
  };
  put('materials/slot-zero-default.tex', tex(3, 3, 3, 3, [20, 50, 70, 255]));
  put('materials/slot-zero-saved.tex', tex(4, 4, 4, 4, [80, 40, 10, 255]));
  put('shaders/effects/fixture.frag', slotZeroDefault('slot-zero-default'));
  assertStaticZero(3, 3);
  put(materialFile, { passes: [{ ...material, textures: ['slot-zero-saved'] }] });
  assertStaticZero(4, 4);
  scene([instance({ ...pass, textures: ['color', pass.textures[1]] })]);
  assertStaticZero(2, 2);
  scene([instance({ ...pass, textures: ['missing-slot-zero', pass.textures[1]] })]);
  assertStaticZero(4, 4);
  put(materialFile, { passes: [{ ...material, textures: ['missing-slot-zero'] }] });
  scene([instance(pass)]);
  assertStaticZero(3, 3);
  put(materialFile, { passes: [material] });

  put('shaders/effects/fixture.frag', slotZeroDefault('missing-slot-zero'));
  const missingDefault = readOptIn().manifest;
  assert.equal(missingDefault.shaderGraphs, undefined);
  assert.equal(missingDefault.version, implicitPrevious.version);
  assert.deepEqual(missingDefault.shaders, implicitPrevious.shaders);
  assert.deepEqual(missingDefault.scene.layers[0].effects, implicitPrevious.scene.layers[0].effects);
  put('materials/invalid-slot-zero.tex', 'invalid texture');
  put('shaders/effects/fixture.frag', slotZeroDefault('invalid-slot-zero'));
  expectOmitted([instance(pass)], /Unsupported TEX header/);
  put('shaders/effects/fixture.frag', fragment);
  scene([instance({ ...pass, textures: ['color', pass.textures[1]] })]);
  assertStaticZero(2, 2);

  const ownSlot = instance({ ...pass, textures: [ownOutput, pass.textures[1]] });
  scene([ownSlot]);
  const inferredPrevious = readOptIn().manifest;
  assert.equal(inferredPrevious.version, implicitPrevious.version);
  assert.deepEqual(inferredPrevious.shaders, implicitPrevious.shaders);
  assert.deepEqual(inferredPrevious.scene.layers[0].effects, implicitPrevious.scene.layers[0].effects);
  assert.equal(inferredPrevious.shaderGraphs, undefined);
  assert.match(inferredPrevious.warnings.join('\n'), /own.*previous|previous.*own/i);
  for (const textures of [
    ['_rt_imageLayerComposite_2_b', pass.textures[1]],
    [null, ownOutput],
    [{ name: ownOutput, repeat: true }, pass.textures[1]],
  ]) {
    expectOmitted([instance({ ...pass, textures })], /cannot (?:read|repeat) a render target/);
  }
  put(effectFile, { passes: [{ material: materialFile, bind: [{ name: 'previous', index: 0 }] }] });
  expectOmitted([ownSlot], /cannot read a render target|bound slot 0 also specifies a render target/);
  put(effectFile, { passes: [{ material: materialFile }] });

  const inverseMvpVertex = vertex.replace('uniform mat4 g_ModelViewProjectionMatrix;',
    'uniform mat4 g_ModelViewProjectionMatrix;\nuniform mat4 g_ModelViewProjectionMatrixInverse;')
    .replace('v_TexCoord = a_TexCoord;',
      'v_TexCoord = mul(gl_Position, g_ModelViewProjectionMatrixInverse).xy + a_TexCoord;');
  put('shaders/effects/fixture.vert', inverseMvpVertex);
  scene([instance(pass)]);
  const inverseMvp = readOptIn().manifest;
  assert.equal(inverseMvp.version, 143);
  assert.equal(inverseMvp.shaders[0].inverseMvp, true);
  assert.ok(!inverseMvp.shaders[0].uniforms.some(({ name }) => name === 'g_ModelViewProjectionMatrixInverse'));
  expectOmitted([instance({ ...pass, constantshadervalues: {
    ...settings, g_ModelViewProjectionMatrixInverse: 1,
  } })], /engine uniform cannot be overridden: g_ModelViewProjectionMatrixInverse/);
  put('shaders/effects/fixture.vert', inverseMvpVertex
    .replace('mat4 g_ModelViewProjectionMatrixInverse', 'vec4 g_ModelViewProjectionMatrixInverse')
    .replace('mul(gl_Position, g_ModelViewProjectionMatrixInverse).xy',
      'g_ModelViewProjectionMatrixInverse.xy'));
  expectOmitted([instance(pass)], /invalid engine uniform type g_ModelViewProjectionMatrixInverse/);
  put('shaders/effects/fixture.vert', vertex);

  const sceneInputFragment = `
uniform sampler2D g_Texture0;
uniform float g_Frametime;
uniform vec2 g_PointerPosition;
uniform vec2 g_PointerPositionLast;
uniform vec4 g_PointerState;
uniform mat4 g_EffectTextureProjectionMatrixInverse;
varying vec4 v_TexCoord;
void main() {
  vec2 offset = g_PointerPosition - g_PointerPositionLast;
  vec2 uv = v_TexCoord.xy + (g_EffectTextureProjectionMatrixInverse * vec4(offset, 0.0, 1.0)).xy;
  gl_FragColor = texSample2D(g_Texture0, uv) * g_Frametime + g_PointerState;
}
`;
  put(materialFile, { passes: [{ ...material, alphawriting: 'enabled' }] });
  put('shaders/effects/fixture.frag', sceneInputFragment);
  scene([instance({})]);
  const sceneInputs = readOptIn().manifest;
  assert.equal(sceneInputs.version, 65);
  assert.deepEqual(sceneInputs.warnings, []);
  assert.equal(sceneInputs.shaders[0].sceneInputs, true);
  assert.equal(sceneInputs.shaders[0].effectProjection, undefined);
  assert.deepEqual(sceneInputs.shaders[0].uniforms, []);
  assert.match(sceneInputs.shaders[0].fragment, /in\s+vec2\s+v_TexCoord\s*;/);
  expectOmitted([instance({ constantshadervalues: { g_Frametime: 0.25 } })], /engine uniform cannot be overridden: g_Frametime/);
  expectOmitted([instance({})], /effect projection requires planar transforms/, { angles: '0.1 0 0' });
  put('shaders/effects/fixture.frag', sceneInputFragment.replace('uniform float g_Frametime', 'uniform vec4 g_Frametime'));
  expectOmitted([instance({})], /invalid engine uniform type g_Frametime/);
  put('shaders/effects/fixture.frag', sceneInputFragment.replace('v_TexCoord.xy +', 'v_TexCoord.zw +'));
  expectOmitted([instance({})], /Types must match/);
  put(materialFile, { passes: [{ ...material, alphawriting: 'disabled' }] });
  expectOmitted([instance({})], /unsupported material alpha writing/);
  put(materialFile, { passes: [material] });
  put(effectFile, { passes: [{ material: materialFile, bind: [{ name: 'previous', index: 1 }] }] });
  put('shaders/effects/fixture.frag', sceneInputFragment.replaceAll('g_Texture0', 'g_Texture1'));
  const ownCapture = instance({ textures: [null, '_rt_imageLayerComposite_1_a'] });
  scene([ownCapture], { copybackground: true });
  const copyInputs = readOptIn().manifest;
  assert.equal(copyInputs.version, 65);
  assert.deepEqual(copyInputs.warnings, []);
  assert.equal(copyInputs.scene.layers[0].copyBackground, true);
  assert.deepEqual(copyInputs.shaderGraphs[0].passes[0].inputs, [{ slot: 1, source: -1 }]);
  put(effectFile, { passes: [{ material: materialFile, bind: [{ name: 'previous', index: 2 }] }] });
  put('shaders/effects/fixture.frag', sceneInputFragment.replaceAll('g_Texture0', 'g_Texture2'));
  scene([instance({ textures: [null, null, '_rt_imageLayerComposite_1_a'] })], { copybackground: true });
  const copySlotTwo = readOptIn().manifest;
  assert.deepEqual(copySlotTwo.warnings, []);
  assert.deepEqual(copySlotTwo.shaderGraphs[0].passes[0].inputs, [{ slot: 2, source: -1 }]);
  expectOmitted([instance({ textures: [null, null, '_rt_imageLayerComposite_9_a'] })],
    /bound slot 2 also specifies a render target/, { copybackground: true });
  put('shaders/effects/fixture.frag', sceneInputFragment.replaceAll('g_Texture0', 'g_Texture1'));
  put(effectFile, { fbos: [{ name: '_rt_Fit', fit: 32 }], passes: [
    { material: materialFile, target: '_rt_Fit', bind: [{ name: 'previous', index: 1 }] },
    { material: materialFile, bind: [{ name: '_rt_Fit', index: 1 }] },
  ] });
  scene([instance({})]);
  const fitSceneInputs = readOptIn().manifest;
  assert.equal(fitSceneInputs.version, 66);
  assert.equal(fitSceneInputs.shaders[0].sceneInputs, true);
  assert.deepEqual(fitSceneInputs.shaderGraphs[0].targets, [{ fit: 32 }]);
  put(effectFile, { passes: [{ material: materialFile, bind: [{ name: 'previous', index: 1 }] }] });
  expectOmitted([ownCapture], /bound slot 1 also specifies a render target/);
  scene([ownCapture, spin], { copybackground: true });
  assert.match(readOptIn().manifest.warnings.join('\n'), /bound slot 1 also specifies a render target/);
  put(effectFile, { passes: [{ material: materialFile }] });
  put('shaders/effects/fixture.frag', fragment);
  scene([instance(pass), spin, instance(pass)]);
  assert.match(manifest.shaders[0].fragment, /^#version 330 core\n/);
  assert.doesNotMatch(manifest.shaders[0].fragment, /#include|GL_GOOGLE_include_directive/);
  assert.match(manifest.warnings.join('\n'), /Uniform Amount uses its saved value/);
  assert.equal(report.shaders.length, 2);
  assert.equal(report.shaders[0].combos.MASK, 1);
  assert.equal(report.shaders[0].sources[2].name, 'shaders/test_math.h');

  const out = path.join(root, 'fixture.lsw');
  const cli = spawnSync(process.execPath, [path.join(__dirname, '../tools/import_we.cjs'), project,
    '--out', out, '--source-shaders'], { encoding: 'utf8' });
  assert.equal(cli.status, 0, cli.stderr);
  assert.deepEqual(fs.readFileSync(out), imported.bundle);

  const propertyScript = 'export function update(value) { return value; }';
  const overrides = { amount: { user: 'gain', value: 1 } };
  put('scripts/amount.js', propertyScript);
  const scriptedPass = { ...pass, constantshadervalues: { Amount: {
    value: .5, script: './scripts/amount.js', scriptproperties: overrides,
  } } };
  scene([instance(scriptedPass), spin, instance({ ...scriptedPass, constantshadervalues: {
    Amount: { value: .5, script: propertyScript, scriptproperties: { amount: 2 } },
  } })]);
  const scripted = readOptIn().manifest;
  assert.equal(scripted.version, 70);
  assert.deepEqual(scripted.scene.layers[0].effectSlots, [{ effect: 0 }, { effect: 1 }, { effect: 2 }]);
  assert.equal(scripted.shaders.length, 1);
  assert.deepEqual(scripted.shaders[0].uniforms, manifest.shaders[0].uniforms);
  assert.equal(scripted.scene.scripting.modules.length, 1);
  assert.equal(scripted.scene.scripting.modules[0].source, propertyScript);
  assert.deepEqual(scripted.scene.scripting.users, []);
  const [scriptModule] = scripted.scene.scripting.modules;
  assert.deepEqual(scripted.scene.scripting.bindings, [
    { node: 0, owner: 'effect', effect: 0, property: 'shaderUniform', pass: 0, uniform: 0,
      valueType: 'float', initial: [.5], module: scriptModule.name, overrides },
    { node: 0, owner: 'effect', effect: 2, property: 'shaderUniform', pass: 0, uniform: 0,
      valueType: 'float', initial: [.5], module: scriptModule.name, overrides: { amount: 2 } },
  ]);
  assert.deepEqual(scripted.scene.scripting.materials, [0, 2].map(effect => ({
    node: 0, effect, pass: 0, properties: [{ name: 'Amount', uniform: 0, valueType: 'float', initial: [.5] }]
  })));
  assert.doesNotMatch(scripted.warnings.join('\n'), /Unsupported SceneScript property|Uniform Amount uses its saved value/);

  const visibilityScript = 'export function update(value) { return !value; }';
  const visibilityOverrides = { enabled: true };
  function checkScriptedVisibility(source, type) {
    scene([
      { ...source, name: 'Shown', visible: { value: true, script: visibilityScript } },
      { ...source, visible: false },
      spin,
      { ...source, name: 'Hidden', visible: { value: false, script: visibilityScript,
        scriptproperties: visibilityOverrides } },
    ]);
    const { manifest, report } = readOptIn();
    assert.equal(manifest.version, 80);
    const [layer] = manifest.scene.layers;
    assert.deepEqual(layer.effects.map(effect => [effect.type, effect.program]),
      [[type, 0], ['spin', undefined], [type, 0]]);
    assert.deepEqual(report.shaders.map(shader => shader.effect), [0, 3]);
    assert.deepEqual(layer.effectSlots,
      [{ effect: 0, name: 'Shown' }, null, { effect: 1 }, { effect: 2, name: 'Hidden', visible: false }]);
    const { bindings, modules, users, animations } = manifest.scene.scripting;
    assert.equal(modules.length, 1);
    assert.equal(modules[0].source, visibilityScript);
    assert.deepEqual(bindings, [
      { node: 0, owner: 'effect', effect: 0, property: 'effectVisible', module: modules[0].name, overrides: {} },
      { node: 0, owner: 'effect', effect: 2, property: 'effectVisible', module: modules[0].name,
        overrides: visibilityOverrides },
    ]);
    assert.deepEqual(users, []);
    assert.deepEqual(animations, []);
    assert.doesNotMatch(manifest.warnings.join('\n'), /Visibility uses its saved value|Unsupported SceneScript property/);
  }

  const visibilitySource = instance({ ...pass, constantshadervalues: { Amount: .5 } });
  checkScriptedVisibility(visibilitySource, 'sourceshader');
  scene([
    { ...visibilitySource, visible: { value: false, script: visibilityScript, user: 'enabled' } },
    { ...visibilitySource, visible: { value: true, script: visibilityScript, animation: curve() } },
  ]);
  const mixedVisibility = readOptIn();
  assert.equal(mixedVisibility.manifest.version, 32);
  assert.deepEqual(mixedVisibility.report.shaders.map(shader => shader.effect), [1]);
  assert.equal(mixedVisibility.manifest.scene.layers[0].effectSlots, undefined);
  assert.equal(mixedVisibility.manifest.scene.scripting, undefined);
  assert.match(mixedVisibility.manifest.warnings.join('\n'), /Visibility uses its saved value/);

  const staticEffectName = 'Unbound source shader';
  scene([{ ...spin, visible: false, name: 'Stock spin' },
    { ...instance({ ...pass, constantshadervalues: { Amount: .25 } }), name: staticEffectName },
    instance(scriptedPass)]);
  const exposedCatalog = readOptIn().manifest;
  assert.deepEqual(exposedCatalog.scene.layers[0].effectSlots, [
    { effect: 0, name: 'Stock spin', visible: false }, { effect: 1, name: staticEffectName }, { effect: 2 },
  ]);
  assert.equal(exposedCatalog.scene.scripting.bindings[0].effect, 2);
  assert.deepEqual(exposedCatalog.scene.scripting.materials.find(({ effect }) => effect === 1), {
    node: 0, effect: 1, pass: 0, properties: [{ name: 'Amount', uniform: 0, valueType: 'float', initial: [.25] }],
  });

  scene([
    { value: .5, script: 'scripts/missing.js' },
    { value: .5, script: 'export function cursorClick() { thisObject.Amount = 2; }' },
    { value: .5, animation: {} },
  ].map(Amount => instance({ ...pass, constantshadervalues: { Amount } })));
  const unsupportedScripts = readOptIn().manifest;
  assert.equal(unsupportedScripts.version, 32);
  assert.equal(unsupportedScripts.scene.scripting, undefined);
  assert.deepEqual(unsupportedScripts.shaders[0].uniforms[0].value, [.5]);
  const scriptWarnings = unsupportedScripts.warnings.join('\n');
  assert.match(scriptWarnings, /Uniform Amount uses its saved value.*Unsupported shader SceneScript.*missing\.js/i);
  assert.match(scriptWarnings, /Uniform Amount uses its saved value.*expected an exported init or update/);
  assert.match(scriptWarnings, /Omitted property animation.*Uniform Amount.*Missing property animation options/);

  scene([instance({ ...pass, constantshadervalues: { Amount: {
    value: .5, script: 'scripts/missing.js', animation: curve(),
  } } })]);
  const timelineFallback = readOptIn().manifest;
  assert.equal(timelineFallback.version, 36);
  assert.equal(timelineFallback.scene.layers[0].effectSlots, undefined);
  assert.equal(timelineFallback.scene.scripting.animations.length, 1);
  assert.deepEqual(timelineFallback.scene.scripting.bindings, []);
  assert.match(timelineFallback.warnings.join('\n'), /Uniform Amount uses its authored timeline.*Unsupported shader SceneScript/);

  scene([instance({ ...pass, constantshadervalues: { Amount: {
    value: .5, script: propertyScript, animation: {},
  } } })]);
  const scriptFallback = readOptIn().manifest;
  assert.equal(scriptFallback.version, 70);
  assert.deepEqual(scriptFallback.scene.layers[0].effectSlots, [{ effect: 0 }]);
  assert.equal(scriptFallback.scene.scripting.bindings.length, 1);
  assert.deepEqual(scriptFallback.scene.scripting.animations, []);

  const bound = { ...pass, combos: { VARIANT: { value: 0, user: 'variant' }, MASK: { value: 1, user: 'disabled' } },
    constantshadervalues: { Amount: { value: .5, user: 'gain', script: ' ', animation: null },
      Tint: { value: '1 0 0', user: 'tint' } } };
  scene([{ ...instance(bound), visible: { value: false, user: 'enabled' } },
    { ...instance(bound), visible: { value: true, user: 'disabled' } },
    { ...instance(bound), visible: { value: false, user: { name: 'variant', condition: '2' } } },
    { ...instance(bound), visible: { value: true, user: { name: 'variant', condition: '1' } } }]);
  const resolved = readOptIn();
  assert.equal(resolved.manifest.version, 136);
  assert.deepEqual(resolved.report.shaders.map(shader => shader.effect).sort(), [0, 1, 2, 3]);
  assert.deepEqual(resolved.manifest.scene.layers[0].effectSlots, [
    { effect: 0, visible: false }, { effect: 1 }, { effect: 2, visible: false }, { effect: 3 },
  ]);
  assert.deepEqual(resolved.manifest.scene.scripting.users
    .filter(setting => setting.property === 'effectVisible').map(setting => setting.effect), [0, 1, 2, 3]);
  assert.deepEqual(resolved.report.shaders[0].combos, { MASK: 0, VARIANT: 2 });
  assert.deepEqual(resolved.manifest.shaders[0].uniforms, [
    { name: 'u_Tint', type: 'vec3', value: [.25, .75, 1] },
    { name: 'u_Multiplier', type: 'float', value: [4] },
  ]);
  assert.deepEqual(resolved.manifest.shaders[0].textures, []);
  assert.doesNotMatch(resolved.manifest.warnings.join('\n'), /Source shader (?:scripts and timelines|user binding)/);

  const overridden = importProject(project, { sourceShaders: true, scratchRoot: root,
    sceneSettings: { gain: 1.5, tint: [.5, .25, 0], enabled: false, disabled: true, variant: '1' } });
  assert.equal(overridden.manifest.version, 136);
  assert.deepEqual(overridden.report.shaders.map(shader => shader.effect).sort(), [0, 1, 2, 3]);
  assert.deepEqual(overridden.report.shaders[0].combos, { MASK: 1, VARIANT: 1 });
  assert.deepEqual(overridden.manifest.shaders[0].uniforms, [
    { name: 'u_Tint', type: 'vec3', value: [.5, .25, 0] },
    { name: 'u_Multiplier', type: 'float', value: [1.5] },
  ]);
  assert.equal(overridden.manifest.shaders[0].textures.length, 1);

  const fallbacks = [
    { ...instance({ ...bound, combos: { VARIANT: { value: 2, user: 'fractional' } },
      constantshadervalues: { Amount: { value: .5, user: 'wrongType' } } }),
    visible: { value: true, user: 'missing' } },
    instance({ ...bound, combos: { VARIANT: { value: 0, user: 'variant', animation: {} } },
      constantshadervalues: { Amount: { value: .75, user: 'gain', animation: {} } } }),
  ];
  scene(fallbacks);
  const fallback = readOptIn();
  assert.deepEqual(fallback.report.shaders.map(shader => shader.combos.VARIANT), [2, 0]);
  assert.deepEqual(fallback.manifest.shaders.map(shader => shader.uniforms.find(u => u.name === 'u_Multiplier').value), [[.5], [.75]]);
  assert.match(fallback.manifest.warnings.join('\n'), /Visibility uses its saved value.+user binding could not be resolved/);
  assert.match(fallback.manifest.warnings.join('\n'), /Combo VARIANT uses its saved value.+user property has an invalid value/);
  assert.match(fallback.manifest.warnings.join('\n'), /Uniform Amount uses its saved value.+user binding could not be resolved/);
  assert.match(fallback.manifest.warnings.join('\n'), /Omitted property animation.*Uniform Amount.*Missing property animation options/);

  expectOmitted([instance({ ...pass, textures: [null, '_rt_Feedback'] })], /cannot read a render target/);
  expectOmitted([{ file: effectFile, passes: [pass, pass] }], /at most one pass override/);
  expectOmitted([instance({ ...pass, target: 'feedback' })], /unsupported field target/);
  const staleLiteral = instance({ ...pass, constantshadervalues: { Amount: 1, unknown: 3 } });
  expectOmitted([staleLiteral], /unrecognized shader constant unknown/);
  scene([staleLiteral]);
  const retained = readOptIn({ partial: true });
  assert.deepEqual(retained.manifest.scene.layers[0].effects, [{ type: 'sourceshader', program: 0 }]);
  assert.match(retained.manifest.warnings.join('\n'), /Ignored unbound literal shader override.*unknown/);
  const partialCli = spawnSync(process.execPath, [path.join(__dirname, '../tools/import_we.cjs'), project,
    '--out', out, '--source-shaders', '--partial'], { encoding: 'utf8' });
  assert.equal(partialCli.status, 0, partialCli.stderr);
  assert.deepEqual(fs.readFileSync(out), retained.bundle);

  scene([instance({ ...pass, constantshadervalues: { Amount: 1 } })]);
  const clean = readOptIn({ partial: true }).manifest;
  assert.deepEqual(Buffer.from(JSON.stringify(retained.manifest.shaders)), Buffer.from(JSON.stringify(clean.shaders)));
  const staleScript = instance({ ...pass, constantshadervalues: { Amount: 1, unknown: {
    value: 3, script: propertyScript,
  } } });
  expectOmitted([staleScript], /unrecognized shader constant unknown/);
  scene([staleScript]);
  const retainedWithStaleScript = readOptIn({ partial: true }).manifest;
  assert.deepEqual(retainedWithStaleScript.shaders, clean.shaders);
  assert.deepEqual(retainedWithStaleScript.scene.layers[0].effects, retained.manifest.scene.layers[0].effects);
  assert.ok(!retainedWithStaleScript.scene.scripting?.bindings.length);
  assert.match(retainedWithStaleScript.warnings.join('\n'), /Ignored unbound saved shader override.*unknown/);
  const malformedStaleScript = instance({ ...pass, constantshadervalues: { Amount: 1, unknown: {
    value: 3, script: 42,
  } } });
  expectOmitted([malformedStaleScript], /unrecognized shader constant unknown/, undefined, { partial: true });
  put(materialFile, { passes: [{ ...material, constantshadervalues: { unknown: 3 } }] });
  expectOmitted([instance(pass)], /unrecognized shader constant unknown/, undefined, { partial: true });
  put(materialFile, { passes: [{ ...material, blending: 'additive' }] });
  expectOmitted([instance(pass)], /normal blending/);
  const { cullmode, ...implicitCull } = material;
  put(materialFile, { passes: [implicitCull] });
  scene([instance(pass)]);
  const uncull = readOptIn().manifest;
  assert.equal(uncull.version, 32);
  assert.equal(uncull.scene.layers[0].effects[0].type, 'sourceshader');
  assert.deepEqual(uncull.shaders[0], manifest.shaders[0]);
  for (const explicitCull of ['normal', null]) {
    put(materialFile, { passes: [{ ...implicitCull, cullmode: explicitCull }] });
    expectOmitted([instance(pass)], /no culling/);
  }
  put(materialFile, { passes: [material] });
  const graphWithGizmo = { passes: [{ material: materialFile }] };
  const perspectiveGizmo = { type: 'EffectPerspectiveUV', vars: { p0: 'point0', p1: 'point1', p2: 'point2', p3: 'point3' } };
  const spinGizmo = { type: 'EffectSpinUV', vars: { center: 'center', ratio: 'ratio', angle: 'angle', size: 'size' } };
  for (const gizmo of [perspectiveGizmo, { ...perspectiveGizmo, condition: { PERSPECTIVE: 1 } }, spinGizmo]) {
    put(effectFile, { ...graphWithGizmo, gizmos: [gizmo] });
    scene([instance(pass)]);
    const prepared = readOptIn();
    assert.equal(prepared.manifest.version, 32);
    assert.deepEqual(prepared.manifest.shaders[0], manifest.shaders[0]);
    assert.deepEqual(prepared.report.shaders[0].combos, report.shaders[0].combos);
  }
  put(effectFile, `{
    //"preview" : "preview/project.json",
    "description": ${JSON.stringify('literal // and /* markers */ with escaped " and \\ characters')},
    "dependencies": ["fixture", /* editor dependency */],
    "passes": [${JSON.stringify(graphWithGizmo.passes[0])},],
  }`);
  put(materialFile, `{"passes": [${JSON.stringify(material)}, /* material comment */],}`);
  assert.deepEqual(readOptIn().manifest.shaders[0], manifest.shaders[0]);
  put(materialFile, { passes: [material] });
  const unknownField = 'literal /* */ // " \\';
  put(effectFile, `{"passes": ${JSON.stringify(graphWithGizmo.passes)}, ${JSON.stringify(unknownField)}: true,}`);
  assert(readOptIn().manifest.warnings.some(warning => warning.includes('has unsupported field ' + unknownField)));
  for (const dependencies of ['[,]', '[1,,]', '[1/* gap */2]', '[1, /* unterminated ]']) {
    put(effectFile, `{"passes": ${JSON.stringify(graphWithGizmo.passes)}, "dependencies": ${dependencies}}`);
    expectOmitted([instance(pass)], /JSON/);
  }
  for (const gizmo of [
    { ...perspectiveGizmo, type: 'EffectSpinUV' },
    { ...perspectiveGizmo, vars: { ...perspectiveGizmo.vars, p0: 'Amount' } },
    { ...perspectiveGizmo, condition: { PERSPECTIVE: 0 } },
    { ...perspectiveGizmo, source: '_rt_FullFrameBuffer' },
  ]) {
    put(effectFile, { ...graphWithGizmo, gizmos: [gizmo] });
    expectOmitted([instance(pass)], /effect editor gizmo/);
  }
  put(effectFile, graphWithGizmo);
  put('shaders/effects/fixture.frag', fragment.replace('"combo":"MASK"', '"combo":"MASK","default":"mask"'));
  const implicitTexture = { combos: { MASK: 1 }, constantshadervalues: settings };
  put('materials/repeating.tex', tex(2, 2, 2, 2, [127, 3, 7, 255]));
  put('materials/clamped.tex', tex(2, 2, 2, 2, [127, 3, 7, 255], 2));
  scene([instance(implicitTexture), instance({ ...pass, textures: [null, { name: 'mask', repeat: false }] }),
    instance({ ...pass, textures: [null, 'mask'] }),
    instance({ ...pass, textures: [null, 'repeating'] }),
    instance({ ...pass, textures: [null, 'clamped'] }),
    instance({ ...pass, textures: [null, { name: 'repeating', repeat: false }] }),
    instance({ ...pass, textures: [null, { name: 'clamped', repeat: true }] })]);
  const texturePolicy = readOptIn().manifest;
  assert.deepEqual(texturePolicy.scene.layers[0].effects.map(effect => texturePolicy.shaders[effect.program].textures[0].repeat),
    [true, false, false, true, false, false, true]);
  put('shaders/effects/fixture.frag', fragment.replace('varying vec2 v_TexCoord;', 'varying vec3 v_TexCoord;'));
  expectOmitted([instance(pass)], /Shader linking failed/);

  const scratchName = '_rt_LocalScratch';
  const finalMaterial = 'materials/effects/final.json';
  const definition = { fbos: [{ name: scratchName, format: 'rgba_backbuffer', scale: 2 }],
    passes: [{ material: materialFile, target: scratchName }, { material: finalMaterial,
      bind: [{ name: scratchName, index: 0 }, { name: 'previous', index: 2 }] }] };
  put(materialFile, { passes: [material] });
  put(finalMaterial, { passes: [{ ...material, shader: 'effects/final' }] });
  put('shaders/effects/fixture.frag', fragment);
  put('shaders/effects/final.vert', vertex);
  put('shaders/effects/final.frag', `
uniform sampler2D g_Texture0;
uniform sampler2D g_Texture2;
uniform vec4 g_Texture0Resolution;
uniform float u_Multiplier; // {"material":"Amount","default":0.25}
varying vec2 v_TexCoord;
void main() {
  vec4 scratch = texSample2D(g_Texture0, v_TexCoord + 1.0 / g_Texture0Resolution.xy);
  gl_FragColor = mix(texSample2D(g_Texture2, v_TexCoord), scratch, u_Multiplier);
}`);
  const graphInstance = { file: effectFile, passes: [pass, { constantshadervalues: { Amount: .75 } }] };
  put(effectFile, definition);
  scene([graphInstance, spin, graphInstance]);
  const graphResult = readOptIn();
  const graphManifest = graphResult.manifest;
  assert.equal(graphManifest.version, 33);
  assert.deepEqual(graphManifest.scene.layers[0].effects.map(s => [s.type, s.program]),
    [['shadergraph', 0], ['spin', undefined], ['shadergraph', 0]]);
  assert.deepEqual(graphManifest.shaderGraphs, [{ targets: [2], passes: [
    { program: 0, target: 0, inputs: [{ slot: 0, source: -1 }] },
    { program: 1, target: -1, inputs: [{ slot: 0, source: 0 }, { slot: 2, source: -1 }] },
  ] }]);
  assert.deepEqual(graphManifest.shaders.map(s => s.inputs), [[0], [0, 2]]);
  assert.deepEqual(graphManifest.shaders.map(s => s.uniforms[0].value), [[.5], [.75]]);
  assert.equal(graphManifest.shaders[0].textures[0].asset, 1);
  assert.deepEqual(graphResult.report.shaders.map(s => s.graph), [0, 0]);
  assert.deepEqual(graphResult.report.shaders[0].passes.map(p => p.material), [materialFile, finalMaterial]);
  assert.equal(graphResult.report.shaders[0].passes[1].sources[0].name, 'shaders/effects/final.vert');
  checkScriptedVisibility({ ...graphInstance, passes: [visibilitySource.passes[0], graphInstance.passes[1]] }, 'shadergraph');

  const finalFragmentPath = 'shaders/effects/final.frag';
  const finalFragment = fs.readFileSync(path.join(project, finalFragmentPath), 'utf8');
  const highSlotGraph = structuredClone(definition);
  highSlotGraph.passes[1].bind = [{ name: scratchName, index: 7 }, { name: 'previous', index: 2 }];
  put(effectFile, highSlotGraph);
  put(finalFragmentPath, finalFragment.replaceAll('g_Texture0', 'g_Texture7'));
  scene([graphInstance]);
  const highSlotGraphManifest = readOptIn().manifest;
  assert.equal(highSlotGraphManifest.version, 142);
  assert.deepEqual(highSlotGraphManifest.shaderGraphs[0].passes[1].inputs,
    [{ slot: 2, source: -1 }, { slot: 7, source: 0 }]);
  assert.deepEqual(highSlotGraphManifest.shaders[1].inputs, [2, 7]);
  highSlotGraph.passes[1].bind[0].index = 8;
  put(effectFile, highSlotGraph);
  expectOmitted([graphInstance], /invalid or duplicate bound slot/);
  put(effectFile, definition);
  put(finalFragmentPath, finalFragment);

  scene([graphInstance, spin, graphInstance], { copybackground: true });
  const localGraph = readOptIn().manifest;
  assert.equal(localGraph.version, 61);
  assert.equal(localGraph.scene.layers[0].copyBackground, true);
  assert.deepEqual(localGraph.scene.layers[0].effects, graphManifest.scene.layers[0].effects);
  assert.deepEqual(localGraph.shaderGraphs, graphManifest.shaderGraphs);

  const fixedGraph = structuredClone(definition);
  fixedGraph.fbos[0] = { name: scratchName, width: 17, height: 9, format: 'r8', uvs: 'repeat' };
  put(effectFile, fixedGraph);
  const fixedResult = readOptIn();
  assert.equal(fixedResult.manifest.version, 62);
  assert.equal(fixedResult.manifest.scene.layers[0].copyBackground, true);
  assert.deepEqual(fixedResult.manifest.shaderGraphs, [{ targets: [
    { width: 17, height: 9, format: 'r8', repeat: true },
  ], passes: graphManifest.shaderGraphs[0].passes }]);
  assert.deepEqual(fixedResult.report.shaders[0].targets, fixedResult.manifest.shaderGraphs[0].targets);

  fixedGraph.fbos[0] = { name: scratchName, width: 1, height: 2048, format: 'rgba8888' };
  fixedGraph.fbos.push({ name: '_rt_Scaled', scale: 4 });
  put(effectFile, fixedGraph);
  assert.deepEqual(readOptIn().manifest.shaderGraphs[0].targets,
    [{ width: 1, height: 2048, format: 'rgba8', repeat: false }, 4]);

  const fitGraph = structuredClone(definition);
  fitGraph.fbos = [
    { name: scratchName, fit: 2048, format: 'rgba_backbuffer' },
    { name: '_rt_Scaled', scale: 2 },
    { name: '_rt_Fixed', width: 2, height: 2 },
  ];
  put(effectFile, fitGraph);
  const fitResult = readOptIn();
  assert.equal(fitResult.manifest.version, 66);
  assert.deepEqual(fitResult.manifest.shaderGraphs[0].targets,
    [{ fit: 2048 }, 2, { width: 2, height: 2, format: 'rgba8', repeat: false }]);
  assert.deepEqual(fitResult.report.shaders[0].targets, fitResult.manifest.shaderGraphs[0].targets);

  const clearGraph = structuredClone(definition);
  clearGraph.fbos = [
    { name: scratchName, fit: 2048, format: 'RG1616F', clear: ' -65504  65504  1e2  .5 ' },
    { name: '_rt_Scaled', scale: 2, format: 'rgba16161616f' },
    { name: '_rt_Fixed', width: 2, height: 2, format: 'r16f', uvs: 'repeat', clear: '2 0 0 1' },
    { name: '_rt_Unorm', scale: 1, clear: '0 .25 .5 1' },
  ];
  put(effectFile, clearGraph);
  const clearResult = readOptIn();
  assert.equal(clearResult.manifest.version, 67);
  assert.deepEqual(clearResult.manifest.shaderGraphs[0].targets, [
    { fit: 2048, format: 'rg16f', clear: [-65504, 65504, 100, .5] },
    { scale: 2, format: 'rgba16f' },
    { width: 2, height: 2, format: 'r16f', repeat: true, clear: [2, 0, 0, 1] },
    { scale: 1, clear: [0, .25, .5, 1] },
  ]);
  assert.deepEqual(clearResult.report.shaders[0].targets, clearResult.manifest.shaderGraphs[0].targets);
  for (const sizing of [{ fit: 2 }, { scale: 2 }]) {
    clearGraph.fbos = [{ name: scratchName, ...sizing, format: 'r8' }];
    put(effectFile, clearGraph);
    const r8 = readOptIn().manifest;
    assert.equal(r8.version, 67);
    assert.deepEqual(r8.shaderGraphs[0].targets, [{ ...sizing, format: 'r8' }]);
  }
  for (const [format, clear, diagnostic] of [
    ...[[0, 0, 0, 0], { value: '0 0 0 0' }, '0 0 0', '0 0 0 0 0', '0,0,0,0', 'NaN 0 0 0']
      .map(clear => ['rgba8888', clear, /clear must be a static space-delimited vec4/]),
    ['rgba8888', '-.01 0 0 0', /clear components exceed the format range/],
    ['rgba8888', '0 0 0 1.01', /clear components exceed the format range/],
    ['rg16f', '0 65505 0 0', /clear components exceed the format range/],
    ['rgba16f', '0 0 -65505 0', /clear components exceed the format range/],
    ['rgba16f', '1e999 0 0 0', /clear components exceed the format range/],
  ]) {
    clearGraph.fbos = [{ name: scratchName, format, clear }];
    put(effectFile, clearGraph);
    expectOmitted([graphInstance], diagnostic);
  }

  for (const [fields, diagnostic] of [
    ...[0, 2049, 3.5, '32', true, null].map(fit => [{ fit }, /fit must be an integer/]),
    [{ scale: 1 }, /cannot specify scale/],
    [{ width: 1 }, /cannot specify scale, width or height/],
    [{ height: 1 }, /cannot specify scale, width or height/],
    [{ format: 'rg32f' }, /fit local render target format must be R8, RGBA8 or half-float/],
    [{ uvs: 'repeat' }, /uvs require fixed width and height/],
    [{ history: true }, /unsupported field history/],
  ]) {
    fitGraph.fbos[0] = { name: scratchName, fit: 1, ...fields };
    put(effectFile, fitGraph);
    expectOmitted([graphInstance], diagnostic);
  }

  const historyName = '_rt_History';
  const historyGraph = structuredClone(definition);
  historyGraph.fbos[0].unique = false;
  historyGraph.fbos.push({ name: historyName, scale: 4 });
  historyGraph.passes[0].bind = [{ name: historyName, index: 0 }];
  historyGraph.passes.splice(1, 0, { material: materialFile, target: historyName });
  historyGraph.passes[2].bind[0].name = historyName;
  const historyPass = { ...pass, constantshadervalues: { Amount: .5 } };
  const historyInstance = { ...graphInstance, passes: [historyPass, historyPass, graphInstance.passes[1]] };
  put(effectFile, historyGraph);
  scene([historyInstance, historyInstance]);
  const historyResult = readOptIn();
  assert.equal(historyResult.manifest.version, 63);
  assert.deepEqual(historyResult.report.warnings, []);
  assert.deepEqual(historyResult.manifest.scene.layers[0].effects.map(effect => effect.program), [0, 0]);
  assert.deepEqual(historyResult.manifest.shaderGraphs[0], {
    targets: [2, { scale: 4, history: true }],
    passes: [
      { program: 0, target: 0, inputs: [{ slot: 0, source: 1 }] },
      { program: 0, target: 1, inputs: [{ slot: 0, source: 0 }] },
      { program: 1, target: -1, inputs: [{ slot: 0, source: 1 }, { slot: 2, source: -1 }] },
    ],
  });
  historyGraph.fbos[1] = { name: historyName, width: 17, height: 9, format: 'r8', uvs: 'repeat', unique: true };
  put(effectFile, historyGraph);
  assert.deepEqual(readOptIn().manifest.shaderGraphs[0].targets,
    [2, { width: 17, height: 9, format: 'r8', repeat: true, history: true }]);
  historyGraph.passes.splice(2, 0, { material: materialFile, target: historyName, bind: [{ name: 'previous', index: 0 }] });
  put(effectFile, historyGraph);
  scene([{ ...historyInstance, passes: [historyPass, historyPass, historyPass, graphInstance.passes[1]] }]);
  const repeatedHistory = readOptIn().manifest;
  assert.equal(repeatedHistory.version, 68);
  assert.deepEqual(repeatedHistory.shaderGraphs[0].passes.map(pass => pass.target), [0, 1, 1, -1]);
  assert.deepEqual(repeatedHistory.shaders[1].uniforms[0].value, [.75]);

  const copyGraph = structuredClone(definition);
  copyGraph.fbos.push({ ...copyGraph.fbos[0], name: historyName, unique: true });
  copyGraph.passes[0].bind = [{ name: 'previous', index: 0 }, { name: historyName, index: 1 }];
  copyGraph.passes.splice(1, 0, { command: 'copy', source: scratchName, target: historyName });
  put('shaders/effects/fixture.frag', fragment);
  const copyInstance = { ...graphInstance, passes: [
    { combos: { MASK: 1 }, constantshadervalues: { Amount: .5 } },
    { constantshadervalues: { Amount: { value: .75, script: propertyScript } } },
  ] };
  put(effectFile, copyGraph);
  scene([copyInstance, copyInstance]);
  const copyResult = readOptIn();
  assert.equal(copyResult.manifest.version, 70);
  assert.deepEqual(copyResult.manifest.scene.layers[0].effectSlots, [{ effect: 0 }, { effect: 1 }]);
  assert.deepEqual(copyResult.report.warnings, []);
  assert.equal(copyResult.manifest.shaders.length, 2);
  assert.deepEqual(copyResult.manifest.shaders[1].uniforms[0].value, [.75]);
  assert.deepEqual(copyResult.manifest.scene.layers[0].effects.map(effect => effect.program), [0, 0]);
  assert.deepEqual(copyResult.manifest.shaderGraphs, [{
    targets: [2, { scale: 2, history: true }],
    passes: [
      { program: 0, target: 0, inputs: [{ slot: 0, source: -1 }, { slot: 1, source: 1 }] },
      { copy: 0, target: 1 },
      { program: 1, target: -1, inputs: [{ slot: 0, source: 0 }, { slot: 2, source: -1 }] },
    ],
  }]);
  assert.deepEqual(copyResult.report.shaders[0].passes[1], { copy: 0, target: 1 });
  assert.deepEqual(copyResult.manifest.scene.scripting.bindings.map(binding => binding.pass), [2, 2]);

  const fitCopy = structuredClone(copyGraph);
  fitCopy.fbos = [{ name: scratchName, fit: 1, format: 'rgba8' }, { name: historyName, fit: 1, unique: true }];
  put(effectFile, fitCopy);
  const fitCopyResult = readOptIn();
  assert.equal(fitCopyResult.manifest.version, 70);
  assert.deepEqual(fitCopyResult.manifest.scene.layers[0].effectSlots, [{ effect: 0 }, { effect: 1 }]);
  assert.deepEqual(fitCopyResult.manifest.shaderGraphs[0], {
    targets: [{ fit: 1 }, { fit: 1, history: true }], passes: copyResult.manifest.shaderGraphs[0].passes,
  });
  for (const [source, target, expected] of [
    [{ scale: 2, clear: '0 0 0 0' }, { scale: 2 },
      [{ scale: 2, clear: [0, 0, 0, 0] }, { scale: 2, history: true }]],
    [{ fit: 1, format: 'rg1616f', clear: '2 0 0 0' }, { fit: 1, format: 'rg16f', clear: '0 3 0 0' },
      [{ fit: 1, format: 'rg16f', clear: [2, 0, 0, 0] }, { fit: 1, format: 'rg16f', clear: [0, 3, 0, 0], history: true }]],
  ]) {
    fitCopy.fbos = [{ name: scratchName, ...source }, { name: historyName, ...target }];
    put(effectFile, fitCopy);
    const result = readOptIn().manifest;
    assert.equal(result.version, 70);
    assert.deepEqual(result.scene.layers[0].effectSlots, [{ effect: 0 }, { effect: 1 }]);
    assert.deepEqual(result.shaderGraphs[0].targets, expected);
  }
  fitCopy.fbos = [{ name: scratchName, fit: 1, format: 'rgba16f' }, { name: historyName, fit: 1, format: 'rg16f' }];
  put(effectFile, fitCopy);
  expectOmitted([copyInstance], /requires matching render target dimensions and format/);
  for (const sizing of [{ fit: 2 }, { scale: 1 }, { width: 1, height: 1 }]) {
    for (const [source, target] of [[{ fit: 1 }, sizing], [sizing, { fit: 1 }]]) {
      fitCopy.fbos = [{ name: scratchName, ...source }, { name: historyName, ...target }];
      put(effectFile, fitCopy);
      expectOmitted([copyInstance], /requires matching render target dimensions and format/);
    }
  }
  const implicitAfterCopy = structuredClone(copyGraph);
  implicitAfterCopy.passes[2].bind.shift();
  put(effectFile, implicitAfterCopy);
  scene([copyInstance, copyInstance]);
  assert.deepEqual(readOptIn().manifest.shaderGraphs[0].passes[2].inputs,
    [{ slot: 0, source: 0 }, { slot: 2, source: -1 }]);

  for (const [change, diagnostic] of [
    [graph => { graph.passes[1].command = 'swap'; }, /swap must follow the final material pass/],
    [graph => { graph.passes[1].command = 'unknown'; }, /unsupported command/],
    [graph => { graph.passes[1].material = materialFile; }, /unsupported field material/],
    [graph => { graph.passes[1].source = 'previous'; }, /requires declared local render targets/],
    [graph => { graph.passes[1].target = '_rt_FullFrameBuffer'; }, /requires declared local render targets/],
    [graph => { graph.passes[1].source = historyName; }, /reads its own destination/],
    [graph => { graph.fbos[1].scale = 3; }, /requires matching render target dimensions and format/],
    [graph => { graph.fbos = [
      { name: scratchName, width: 4, height: 4, format: 'r8' },
      { name: historyName, width: 4, height: 4, format: 'rgba8' },
    ]; }, /requires matching render target dimensions and format/],
    [graph => { graph.passes.pop(); }, /copy command cannot write the effect result/],
  ]) {
    const broken = structuredClone(copyGraph);
    change(broken);
    put(effectFile, broken);
    expectOmitted([copyInstance], diagnostic);
  }
  put(effectFile, copyGraph);
  expectOmitted([{ ...copyInstance, passes: [...copyInstance.passes, {}] }], /too many pass overrides/);

  const swapGraph = structuredClone(copyGraph);
  const thirdName = '_rt_Third';
  swapGraph.fbos.push({ name: thirdName, scale: 2, clear: '1 0 0 0' });
  swapGraph.passes.splice(2, 0, { command: 'copy', source: scratchName, target: thirdName });
  swapGraph.passes.push({ command: 'swap', source: scratchName, target: historyName },
    { command: 'swap', source: historyName, target: thirdName });
  put(effectFile, swapGraph);
  scene([copyInstance]);
  const swapResult = readOptIn();
  assert.equal(swapResult.manifest.version, 70);
  assert.deepEqual(swapResult.manifest.scene.layers[0].effectSlots, [{ effect: 0 }]);
  assert.deepEqual(swapResult.report.warnings, []);
  assert.deepEqual(swapResult.manifest.shaderGraphs[0], {
    targets: [{ scale: 2, history: true }, { scale: 2, history: true }, { scale: 2, clear: [1, 0, 0, 0], history: true }],
    passes: [
      { program: 0, target: 0, inputs: [{ slot: 0, source: -1 }, { slot: 1, source: 1 }] },
      { copy: 0, target: 1 },
      { copy: 0, target: 2 },
      { program: 1, target: -1, inputs: [{ slot: 0, source: 0 }, { slot: 2, source: -1 }] },
      { swap: 0, target: 1 },
      { swap: 1, target: 2 },
    ],
  });
  assert.deepEqual(swapResult.report.shaders[0].passes.slice(-2), [{ swap: 0, target: 1 }, { swap: 1, target: 2 }]);
  assert.deepEqual(swapResult.manifest.scene.scripting.bindings.map(binding => binding.pass), [3]);

  for (const [change, diagnostic] of [
    [graph => { graph.passes.at(-1).source = thirdName; }, /swap reads its own destination/],
    [graph => { graph.passes.at(-1).target = '_rt_Undeclared'; }, /swap requires declared local render targets/],
    [graph => { graph.passes.splice(3, 1); }, /copy command cannot write the effect result/],
    [graph => { graph.fbos = graph.fbos.map(({ name }, index) =>
      ({ name, width: 4, height: 4, uvs: index === 1 ? 'repeat' : 'clamp' })); }, /swap requires matching render target repeat mode/],
  ]) {
    const broken = structuredClone(swapGraph);
    change(broken);
    put(effectFile, broken);
    expectOmitted([copyInstance], diagnostic);
  }
  const savedHistorySwap = structuredClone(swapGraph);
  savedHistorySwap.passes.splice(2, 1);
  savedHistorySwap.fbos.push({ name: '_rt_Transient', scale: 2, unique: true });
  savedHistorySwap.passes.splice(2, 0, { command: 'copy', source: scratchName, target: '_rt_Transient' });
  put(effectFile, savedHistorySwap);
  scene([copyInstance]);
  const savedHistoryResult = readOptIn();
  assert.deepEqual(savedHistoryResult.report.warnings, []);
  assert.deepEqual(savedHistoryResult.manifest.shaderGraphs[0].targets,
    [...swapResult.manifest.shaderGraphs[0].targets, 2]);
  assert.deepEqual(savedHistoryResult.manifest.shaderGraphs[0].passes.slice(-2), [{ swap: 0, target: 1 }, { swap: 1, target: 2 }]);

  const expandedGraph = structuredClone(definition);
  expandedGraph.fbos.push(...Array.from({ length: 11 }, (_, index) => ({ name: '_rt_Extra' + index })));
  expandedGraph.passes.splice(1, 0, ...Array.from({ length: 22 }, () =>
    ({ material: materialFile, target: scratchName, bind: [{ name: 'previous', index: 0 }] })));
  put(effectFile, expandedGraph);
  scene([{ file: effectFile }]);
  const expandedResult = readOptIn();
  assert.deepEqual(expandedResult.report.warnings, []);
  assert.equal(expandedResult.manifest.version, 68);
  assert.equal(expandedResult.manifest.shaderGraphs[0].passes.length, 24);
  assert.equal(expandedResult.manifest.shaderGraphs[0].targets.length, 12);
  expandedGraph.fbos.push({ name: '_rt_Extra11' });
  put(effectFile, expandedGraph);
  expectOmitted([{ file: effectFile }], /too many local render targets/);
  expandedGraph.fbos.pop();
  expandedGraph.passes.splice(1, 0, expandedGraph.passes[1]);
  put(effectFile, expandedGraph);
  expectOmitted([{ file: effectFile }], /effect definition has an unsupported pass count/);

  const earlyCopy = structuredClone(copyGraph);
  earlyCopy.fbos = [
    { name: scratchName, width: 4, height: 4, format: 'r8', unique: true },
    { name: historyName, width: 4, height: 4, format: 'r8', uvs: 'repeat' },
  ];
  earlyCopy.passes.unshift(earlyCopy.passes.splice(1, 1)[0]);
  put(effectFile, earlyCopy);
  scene([copyInstance]);
  const earlyResult = readOptIn().manifest;
  assert.deepEqual(earlyResult.shaderGraphs[0].targets, [
    { width: 4, height: 4, format: 'r8', repeat: false, history: true },
    { width: 4, height: 4, format: 'r8', repeat: true },
  ]);
  assert.deepEqual(earlyResult.shaderGraphs[0].passes[0], { copy: 0, target: 1 });

  const stockMotionBlur = 'effects/motionblur/effect.json';
  const stockMotionHistory = '_rt_FullCompoBuffer1';
  const stockAccumulation = 'materials/effects/motionblur_accumulation.json';
  const stockGraph = structuredClone(copyGraph);
  stockGraph.fbos[1].name = stockMotionHistory;
  stockGraph.fbos[1].unique = true;
  stockGraph.passes[0].material = stockAccumulation;
  stockGraph.passes[0].bind[1].name = stockMotionHistory;
  stockGraph.passes[1].target = stockMotionHistory;
  put(stockMotionBlur, stockGraph);
  put(stockAccumulation, { passes: [material] });
  const importer = createSourceShaderImporter({
    read: name => fs.readFileSync(path.join(project, name)), safeName: name => name, scratch: root,
  });
  const stockInstance = { file: stockMotionBlur, passes: [{ ...copyInstance.passes[0],
    textures: [null, stockMotionHistory + '_fullscreen_15'] }] };
  const prepareStock = (effect, image = 'models/util/fullscreenlayer.json', owner) =>
    importer.prepare(effect, image, [], () => {}, undefined, false, false, undefined, undefined, false, owner);
  assert.deepEqual(prepareStock(stockInstance).passes[0].inputs, [{ slot: 0, source: -1 }, { slot: 1, source: 1 }]);
  assert.throws(() => prepareStock(stockInstance, 'models/quad.json'), /cannot read a render target/);
  assert.throws(() => prepareStock({ ...stockInstance, passes: [{ ...stockInstance.passes[0],
    textures: [null, stockMotionHistory + '_fullscreen_16'] }] }), /cannot read a render target/);
  const ownHistory = { ...stockInstance, passes: [{ ...stockInstance.passes[0],
    textures: [null, stockMotionHistory + '_23_40'] }] };
  assert.deepEqual(prepareStock(ownHistory, 'models/quad.json', 23).passes[0].inputs,
    [{ slot: 0, source: -1 }, { slot: 1, source: 1 }]);
  assert.throws(() => prepareStock(ownHistory, 'models/quad.json', 32), /cannot read a render target/);
  assert.throws(() => prepareStock(ownHistory, 'models/quad.json'), /cannot read a render target/);

  for (const [fields, diagnostic] of [
    [{ height: undefined }, /width and height must be integers/],
    [{ width: undefined }, /width and height must be integers/],
    [{ width: 0 }, /width and height must be integers/],
    [{ height: 2049 }, /width and height must be integers/],
    [{ height: 3.5 }, /width and height must be integers/],
    [{ width: '17' }, /width and height must be integers/],
    [{ scale: 1 }, /cannot specify scale/],
    [{ history: true }, /unsupported field history/],
    [{ format: 'rg32f' }, /format must be R8, RGBA8 or half-float/],
    [{ uvs: 'mirror' }, /uvs must be clamp or repeat/],
    [{ width: undefined, height: undefined, format: 'rgba8888', uvs: 'repeat' }, /uvs require fixed width and height/],
  ]) {
    fixedGraph.fbos[0] = { name: scratchName, width: 17, height: 9, format: 'r8', ...fields };
    put(effectFile, fixedGraph);
    expectOmitted([graphInstance], diagnostic);
  }
  put(effectFile, definition);

  scene([{ ...graphInstance, passes: [{ ...scriptedPass, combos: { VARIANT: 2 }, constantshadervalues: {
    ...scriptedPass.constantshadervalues, Tint: { value: '.25 .5 .75', script: propertyScript },
  } }, { constantshadervalues: { Amount: { value: .75, script: propertyScript } } }] }]);
  const scriptedGraph = readOptIn().manifest;
  assert.equal(scriptedGraph.version, 70);
  assert.deepEqual(scriptedGraph.scene.layers[0].effectSlots, [{ effect: 0 }]);
  assert.deepEqual(scriptedGraph.scene.scripting.bindings.map(({ pass, uniform, valueType, initial }) =>
    [pass, uniform, valueType, initial]), [[0, 0, 'vec3', [.25, .5, .75]], [0, 1, 'float', [.5]], [1, 0, 'float', [.75]]]);
  assert.doesNotMatch(scriptedGraph.warnings.join('\n'), /Unsupported SceneScript property/);
  // Typed parents preserve both the normalized pass and reflected uniform slot.
  const animatedEffects = [{ file: 'effects/missing/effect.json' }, spin, { ...graphInstance, id: 40, passes: [
    { ...pass, combos: { VARIANT: 2 }, constantshadervalues: {
      Amount: { value: .5, animation: curve({ name: 'radius' }) },
      Tint: { value: '.25 .5 .75', animation: { ...curve({ parent: { key: 'Amount' } },
        { c2: [{ frame: 30, value: .5 }] }), relative: true } },
    } },
    { constantshadervalues: { Amount: { value: .75, script: propertyScript } } },
  ] }];
  scene(animatedEffects);
  const separateGraph = readOptIn().manifest;
  assert.equal(separateGraph.version, 70);
  assert.deepEqual(separateGraph.scene.layers[0].effectSlots, [null, { effect: 0 }, { effect: 1 }]);
  assert.deepEqual(separateGraph.scene.scripting.bindings.map(({ effect, pass, uniform }) => [effect, pass, uniform]),
    [[1, 1, 0]]);

  Object.assign(animatedEffects[2].passes[0].constantshadervalues.Amount, {
    script: './scripts/amount.js', scriptproperties: overrides,
  });
  scene(animatedEffects);
  const animatedGraph = readOptIn().manifest;
  assert.equal(animatedGraph.version, 70);
  assert.deepEqual(animatedGraph.scene.layers[0].effectSlots, [null, { effect: 0 }, { effect: 1 }]);
  assert.deepEqual(animatedGraph.scene.scripting.animations, separateGraph.scene.scripting.animations);
  const [tint, amount] = animatedGraph.scene.scripting.animations;
  const amountTarget = { node: 0, owner: 'effect', effect: 1, property: 'shaderUniform', pass: 0, uniform: 1 };
  assert.deepEqual(tint.parent, amountTarget);
  assert.equal(tint.valueType, 'vec3');
  assert.deepEqual(tint.initial, [.25, .5, .75]);
  assert.equal(tint.relative, true);
  assert.equal(tint.channels.length, 3);
  assert.deepEqual(tint.channels[1], []);
  assert.equal(tint.channels[2][0].value, .5);
  assert.equal(amount.options.name, 'radius');
  assert.equal(amount.options.startpaused, true);
  assert.equal(amount.options.mode, 'single');
  assert.equal(amount.channels[0][1].step, true);
  assert.deepEqual(animatedGraph.scene.scripting.bindings, [
    { ...amountTarget, valueType: 'float', initial: [.5], module: scriptModule.name, overrides },
    ...separateGraph.scene.scripting.bindings,
  ]);
  assert.doesNotMatch(animatedGraph.warnings.join('\n'), /SceneScript binding was omitted|Unsupported (?:SceneScript property|property animation location)/);

  const markedUniform = animatedEffects[2].passes[0].constantshadervalues.Amount;
  markedUniform.animation.options.events = [{ frame: 60, name: 'finish' }, { frame: 0, name: 'start' }];
  markedUniform.script = 'export function animationEvent(event, value) { return value; }';
  scene(animatedEffects);
  const markedGraph = readOptIn().manifest;
  assert.equal(markedGraph.version, 70);
  assert.deepEqual(markedGraph.scene.layers[0].effectSlots, [null, { effect: 0 }, { effect: 1 }]);
  assert.deepEqual(markedGraph.scene.scripting.animations[1].options.events,
    [{ frame: 0, name: 'start' }, { frame: 60, name: 'finish' }]);
  const [markedBinding] = markedGraph.scene.scripting.bindings;
  assert.deepEqual(markedBinding, { ...amountTarget, valueType: 'float', initial: [.5],
    module: markedGraph.scene.scripting.modules[0].name, overrides });
  assert.equal(markedGraph.scene.scripting.modules[0].source, markedUniform.script);
  assert.doesNotMatch(markedGraph.warnings.join('\n'), /Unsupported shader SceneScript|property animation event/);

  markedUniform.script = 'export function applyUserProperties() { thisObject.Tint = new Vec3(1, 0, 0); }';
  scene(animatedEffects);
  const materialGraph = readOptIn().manifest;
  assert.equal(materialGraph.version, 70);
  assert.deepEqual(materialGraph.scene.layers[0].effectSlots, [null, { effect: 0 }, { effect: 1 }]);
  assert.equal(materialGraph.scene.scripting.modules[0].source, markedUniform.script);
  assert.deepEqual(materialGraph.scene.scripting.materials, [
    { node: 0, effect: 1, pass: 0, properties: [
      { name: 'Tint', uniform: 0, valueType: 'vec3', initial: [.25, .5, .75] },
      { name: 'Amount', uniform: 1, valueType: 'float', initial: [.5] }
    ] },
    { node: 0, effect: 1, pass: 1, properties: [{ name: 'Amount', uniform: 0, valueType: 'float', initial: [.75] }] }
  ]);
  assert.doesNotMatch(materialGraph.warnings.join('\n'), /Unsupported shader SceneScript/);
  scene([graphInstance, spin, graphInstance]);

  const implicit = structuredClone(definition);
  delete implicit.fbos[0].scale;
  delete implicit.fbos[0].format;
  implicit.passes[1].bind.shift();
  put(effectFile, implicit);
  const implicitGraph = readOptIn().manifest.shaderGraphs[0];
  assert.deepEqual(implicitGraph.targets, [1]);
  assert.deepEqual(implicitGraph.passes[1].inputs, [{ slot: 0, source: 0 }, { slot: 2, source: -1 }]);
  implicit.passes[1].bind.push({ name: 'previous', index: 0 });
  put(effectFile, implicit);
  assert.deepEqual(readOptIn().manifest.shaderGraphs[0].passes[1].inputs,
    [{ slot: 0, source: -1 }, { slot: 2, source: -1 }]);

  const sceneFrame = structuredClone(definition);
  sceneFrame.passes[1].bind[1].name = '_rt_FullFrameBuffer';
  put(effectFile, sceneFrame);
  const sceneFrameManifest = readOptIn().manifest;
  assert.equal(sceneFrameManifest.version, 34);
  assert.deepEqual(sceneFrameManifest.shaderGraphs[0].passes[1].inputs,
    [{ slot: 0, source: 0 }, { slot: 2, source: -3 }]);

  sceneFrame.passes[1].bind.pop();
  put(effectFile, sceneFrame);
  const frameMaterial = JSON.parse(fs.readFileSync(path.join(project, finalMaterial), 'utf8'));
  frameMaterial.passes[0].textures = [null, null, '_rt_FullFrameBuffer'];
  put(finalMaterial, frameMaterial);
  assert.deepEqual(readOptIn().manifest.shaderGraphs[0].passes[1].inputs,
    [{ slot: 0, source: 0 }, { slot: 2, source: -3 }]);
  delete frameMaterial.passes[0].textures;
  put(finalMaterial, frameMaterial);

  const frameFragment = fs.readFileSync(path.join(project, 'shaders/effects/final.frag'), 'utf8');
  put('shaders/effects/final.frag', frameFragment.replace('uniform sampler2D g_Texture2;',
    'uniform sampler2D g_Texture2; // {"default":"_rt_FullFrameBuffer"}'));
  put(effectFile, { passes: [{ material: finalMaterial }] });
  scene([instance({})]);
  const frameDefault = readOptIn().manifest;
  assert.equal(frameDefault.version, 34);
  assert.deepEqual(frameDefault.shaderGraphs[0].passes[0].inputs,
    [{ slot: 0, source: -1 }, { slot: 2, source: -3 }]);
  put('shaders/effects/final.frag', frameFragment);
  expectOmitted([instance({ textures: [null, null, '_rt_imageLayerComposite_1_a'] })], /earlier visible fullscreen Tint dependency/);
  expectOmitted([instance({ textures: [null, null, '_rt_imageLayerComposite_1_b'] })], /cannot read a render target/);

  const projectedVertex = vertex
    .replace('uniform mat4 g_ModelViewProjectionMatrix;',
      'uniform mat4 g_ModelViewProjectionMatrix;\nuniform mat4 g_EffectModelViewProjectionMatrix;')
    .replace('v_TexCoord = a_TexCoord;',
      'v_TexCoord = mul(vec4(a_Position, 1), g_EffectModelViewProjectionMatrix).xy * .5 + .5;');
  const copybackground = { copybackground: true };
  put(effectFile, graphWithGizmo);
  put('shaders/effects/fixture.frag', fragment);
  scene([instance(pass), { file: 'effects/spin/effect.json' }, instance(pass)], copybackground);
  const localCopy = readOptIn().manifest;
  assert.equal(localCopy.version, 61);
  assert.equal(localCopy.scene.layers[0].copyBackground, true);
  assert.deepEqual(localCopy.scene.layers[0].effects.map(({ type }) => type), ['sourceshader', 'spin', 'sourceshader']);
  assert.equal(localCopy.shaderGraphs, undefined);
  scene([], copybackground);
  assert.equal(readOptIn().manifest.scene.layers[0].copyBackground, undefined);
  expectOmitted([instance(pass)], /copybackground requires an explicit effect projection/,
    { ...copybackground, angles: '.25 0 0' });
  const sceneSlot = { name: '_rt_FullFrameBuffer', index: 2 };
  const localFile = 'effects/fixture-local/effect.json';
  put(localFile, graphWithGizmo);
  put(effectFile, { passes: [{ material: finalMaterial, bind: [sceneSlot] }] });
  expectOmitted([instance({})], /copybackground requires an explicit effect projection/, copybackground);
  put('shaders/effects/final.vert', projectedVertex);
  scene([instance({})], copybackground);
  const projected = readOptIn().manifest;
  assert.equal(projected.version, 43);
  assert.equal(projected.shaders[0].effectProjection, true);
  assert.deepEqual(projected.shaders[0].uniforms.map(({ name }) => name), ['u_Multiplier']);
  assert.deepEqual(projected.shaders[0].inputs, [0, 2]);
  assert.deepEqual(projected.shaderGraphs[0].passes[0].inputs, [{ slot: 0, source: -1 }, { slot: 2, source: -3 }]);
  assert.equal(projected.scene.layers[0].copyBackground, undefined);
  scene([{ ...instance(pass), file: localFile }, instance({})], copybackground);
  const mixedCopy = readOptIn().manifest;
  assert.equal(mixedCopy.version, 99);
  assert.equal(mixedCopy.scene.layers[0].copyBackground, true);
  assert.equal(mixedCopy.shaders.length, 2);
  assert.equal(mixedCopy.assets.length, 2);
  assert.deepEqual(mixedCopy.scene.layers[0].effects.map(({ type }) => type), ['sourceshader', 'shadergraph']);
  assert.deepEqual(mixedCopy.shaderGraphs[0].passes[0].inputs, [{ slot: 0, source: -1 }, { slot: 2, source: -3 }]);
  for (const transform of [{ perspective: true }, { angles: '.25 0 0' },
    { angles: { value: '0 0 0', animation: curve() } }])
    expectOmitted([instance({})], /effect projection requires planar transforms/, { ...copybackground, ...transform });
  scene([instance({})], { ...copybackground, angles: { value: '0 0 .4', script: propertyScript } });
  const scriptedProjection = readOptIn().manifest;
  assert.equal(scriptedProjection.version, 70);
  assert.deepEqual(scriptedProjection.scene.layers[0].effectSlots, [{ effect: 0 }]);
  assert.equal(scriptedProjection.scene.scripting.bindings[0].property, 'angles');

  put('shaders/effects/final.frag', frameFragment
    .replace('texSample2D(g_Texture2, v_TexCoord)', 'vec4(v_TexCoord, .0, 1.0)'));
  expectOmitted([instance({})], /effect projection requires an active _rt_FullFrameBuffer sampler/, copybackground);
  put('shaders/effects/final.frag', frameFragment);
  put(effectFile, { passes: [{ material: finalMaterial }] });
  expectOmitted([instance({ textures: [null, null, 'mask'] })],
    /effect projection requires an active _rt_FullFrameBuffer sampler/, copybackground);
  scene([instance({ textures: [null, null, '_rt_FullFrameBuffer'] })]);
  assert.equal(readOptIn().manifest.version, 43);

  const composeMaterial = 'materials/util/effectcomposebackground.json';
  const compose = { material: composeMaterial, compose: true };
  put(composeMaterial, { passes: [{ ...material, shader: 'effects/projected-compose', textures: [null, '_rt_FullFrameBuffer'] }] });
  put('shaders/effects/projected-compose.vert', projectedVertex);
  put('shaders/effects/projected-compose.frag', frameFragment.replaceAll('g_Texture2', 'g_Texture1'));
  put('shaders/effects/final.vert', vertex);
  put(effectFile, { passes: [compose, { material: finalMaterial }] });
  const compositionEffect = { file: effectFile, passes: [{}, { textures: [null, null, 'mask'] }] };
  expectOmitted([compositionEffect], /background composition requires copybackground/);
  scene([compositionEffect], copybackground);
  const composed = readOptIn().manifest;
  assert.equal(composed.version, 43);
  assert.deepEqual(composed.shaderGraphs[0], { targets: [1], passes: [
    { program: 0, target: 0, inputs: [{ slot: 0, source: -1 }, { slot: 1, source: -3 }] },
    { program: 1, target: -1, inputs: [{ slot: 0, source: 0 }] },
  ] });
  assert.deepEqual(composed.shaders.map(program => program.effectProjection), [true, undefined]);
  put(effectFile, { passes: [{ ...compose, material: finalMaterial }, { material: finalMaterial }] });
  expectOmitted([compositionEffect], /unsupported compose stage/, copybackground);
  put(effectFile, { passes: [{ material: finalMaterial }] });

  put('models/capture.json', { autosize: true, material: 'materials/capture.json' });
  put('materials/capture.json', { passes: [{ shader: 'genericimage3', blending: 'translucent',
    combos: { VERSION: 2 }, textures: ['capture'] }] });
  put('materials/capture.tex', tex(512, 1, 1024, 2, [3, 142, 55, 237]));
  const rasterAlias = '_rt_imageLayerComposite_19_a';
  function rasterScene(effects, dependencies = [19], producer = {}) {
    put('scene.json', { general: { orthogonalprojection: { width: 16, height: 16 } },
      objects: [{ id: 1, image: 'models/quad.json', size: '16 16', origin: '8 8 0', dependencies, effects },
        { id: 19, image: 'models/capture.json', size: '512 1', visible: false, ...producer }] });
  }
  const rasterPass = { textures: [null, null, rasterAlias] };
  const mediaProvider = { name: '$mediaThumbnail', type: 'system' };
  const previousMediaProvider = { name: '$mediaPreviousThumbnail', type: 'system' };
  rasterScene([instance(rasterPass), ...[mediaProvider, previousMediaProvider].map(provider =>
    instance({ ...rasterPass, usertextures: [null, null, provider] }))]);
  const raster = readOptIn().manifest;
  assert.equal(raster.version, 112);
  assert.deepEqual(raster.scene.layers.map(({ node }) => node), [1, 0], 'dependency order is independent of authored position');
  assert.equal(raster.scene.nodes[1].visible, false);
  assert.deepEqual(raster.scene.layers[1].effects, [0, 1, 2].map(program => ({ type: 'shadergraph', program })));
  assert.deepEqual(raster.shaderGraphs[0].passes[0].inputs, [{ slot: 0, source: -1 }]);
  assert.deepEqual(raster.shaders[0].inputs, [0]);
  const captured = raster.assets.findIndex(asset => asset.name.startsWith('effectblend/materials/capture.tex'));
  assert.deepEqual(raster.shaders[0].textures, [{ slot: 2, asset: captured, repeat: false, uvScale: [.5, .5] }]);
  assert.deepEqual(raster.shaders[1].textures, [{ slot: 2, asset: captured, repeat: false, uvScale: [.5, .5], mediaArtwork: 'current' }]);
  assert.deepEqual(raster.shaders[2].textures, [{ slot: 2, asset: captured, repeat: false, uvScale: [.5, .5], mediaArtwork: 'previous' }]);
  assert.deepEqual([raster.assets[captured].width, raster.assets[captured].height], [1024, 2]);
  assert(raster.scene.layers.every(layer => !Object.hasOwn(layer, 'shaderCapture')));
  assert.match(raster.warnings.join('\n'), /Texture slot 2 uses its saved image-layer capture when \$mediaThumbnail artwork is unavailable/);

  put(effectFile, { passes: [{ material: finalMaterial, bind: [{ name: rasterAlias, index: 2 }] }] });
  rasterScene([instance({})]);
  const boundRaster = readOptIn().manifest;
  assert.equal(boundRaster.version, 33);
  assert.deepEqual(boundRaster.shaderGraphs, raster.shaderGraphs.slice(0, 1));
  assert.deepEqual(boundRaster.shaders, raster.shaders.slice(0, 1));

  put(effectFile, { passes: [{ material: finalMaterial }] });
  for (const [override, deps, producer, diagnostic] of [
    [rasterPass, [], {}, /requires a declared static raster/],
    [rasterPass, [19], { alpha: .5 }, /requires a declared static raster/],
    [rasterPass, [19], { effects: [spin] }, /requires a declared static raster/],
    [{ usertextures: [null, null, mediaProvider] }, [19], {}, /requires an explicitly saved raster/],
    [{ textures: [rasterAlias], usertextures: [mediaProvider] }, [19], {}, /requires an explicitly saved raster/],
    [{ textures: [null, rasterAlias, rasterAlias], usertextures: [null, mediaProvider] }, [19], {}, /requires an active shader sampler/],
  ]) {
    rasterScene([instance(override)], deps, producer);
    const rejectedRaster = readOptIn().manifest;
    assert.equal(rejectedRaster.shaders, undefined);
    assert.equal(rejectedRaster.shaderGraphs, undefined);
    assert(!rejectedRaster.assets.some(asset => asset.name.startsWith('effectblend/materials/capture.tex')));
    assert.match(rejectedRaster.warnings.join('\n'), diagnostic);
  }

  rasterScene([instance(rasterPass)], [19], { visible: true, copybackground: true });
  const projectedRaster = readOptIn().manifest;
  assert.equal(projectedRaster.version, 116);
  assert.deepEqual(projectedRaster.scene.layers.map(({ node }) => node), [1, 0]);
  assert.equal(projectedRaster.scene.layers[0].copyBackground, true);
  assert.equal(projectedRaster.scene.layers[0].shaderCapture, 0);
  assert.deepEqual(projectedRaster.scene.layers[0].effects, []);
  assert.deepEqual(projectedRaster.shaderGraphs[0].passes[0].inputs,
    [{ slot: 0, source: -1 }, { slot: 2, source: -4 }]);
  assert.equal(projectedRaster.shaders[0].textures.length, 0);

  const producerFile = 'effects/producer/effect.json';
  const producerMaterial = 'materials/effects/producer.json';
  put(producerFile, '{ // Stock preview comment\n' + JSON.stringify({ passes: [{ material: producerMaterial }] }).slice(1));
  put(producerMaterial, { passes: [{ ...material, shader: 'effects/producer' }] });
  put('shaders/effects/producer.vert', vertex);
  put('shaders/effects/producer.frag',
    'uniform sampler2D g_Texture0; varying vec2 v_TexCoord;\nvoid main(){gl_FragColor=texture(g_Texture0,v_TexCoord); }');
  const producerEffect = { file: producerFile };
  const processedProducer = { visible: true, origin: '-500 8 0',
    effects: [producerEffect, producerEffect, producerEffect] };
  rasterScene([instance(rasterPass)], [19], processedProducer);
  const processed = readOptIn().manifest;
  assert.equal(processed.version, 155);
  assert.deepEqual(processed.scene.layers.map(({ node }) => node), [1, 0]);
  assert.equal(processed.scene.layers[0].shaderCapture, 0);
  assert.equal(processed.scene.layers[0].copyBackground, undefined);
  assert.equal(processed.scene.layers[0].effects.length, 3);
  assert.deepEqual(processed.shaderGraphs[0].passes[0].inputs,
    [{ slot: 0, source: -1 }, { slot: 2, source: -4 }]);
  const projectedEffects = processedProducer.effects.slice(0, 2);
  for (const [visible, version] of [[true, 116], [false, 156]]) {
    rasterScene([instance(rasterPass)], [19], { ...processedProducer, copybackground: true,
      visible, effects: projectedEffects });
    const projected = readOptIn().manifest;
    const producer = projected.scene.layers[0];
    assert.equal(projected.version, version);
    assert.equal(producer.copyBackground, true);
    assert.equal(producer.shaderCapture, 0);
    assert.equal(producer.captureWhenHidden, visible ? undefined : true);
    assert.equal(producer.captureEffectOutput, visible ? undefined : true);
    assert.deepEqual(projected.shaderGraphs[0].passes[0].inputs,
      [{ slot: 0, source: -1 }, { slot: 2, source: -4 }]);
  }
  for (const [depends, producer] of [[[], processedProducer], [[19], { ...processedProducer, visible: false }],
    [[19], { ...processedProducer, effects: processedProducer.effects.slice(0, 2) }]]) {
    rasterScene([instance(rasterPass)], depends, producer);
    const unavailable = readOptIn().manifest;
    assert(unavailable.scene.layers.every(layer => layer.shaderCapture === undefined));
  }

  rasterScene([instance({ ...rasterPass, usertextures: [null, null, mediaProvider] })],
    [19], { visible: true, copybackground: true });
  const rejectedCopyCapture = readOptIn().manifest;
  assert(rejectedCopyCapture.scene.layers.every(layer => layer.shaderCapture === undefined && !layer.copyBackground));
  assert.match(rejectedCopyCapture.warnings.join('\n'), /requires a static raster capture fallback/);

  const composeModel = 'models/util/composelayer.json';
  put(composeModel, { passthrough: true, material: 'materials/util/composelayer.json' });
  const verifyComposition = composition.verifyGraph;
  composition.verifyGraph = name => assert.equal(name, composeModel);
  try {
    const producer = { id: 19, image: composeModel, copybackground: true, size: '8 6', origin: '5 7 0',
      visible: { value: false, script: 'export function update(value) { return value; }' } };
    const consumer = { id: 1, image: 'models/quad.json', size: '16 16', origin: '8 8 0', dependencies: [19],
      effects: [instance(rasterPass)] };
    function compositionCapture(objects, options) {
      put('scene.json', { general: { orthogonalprojection: { width: 16, height: 16 } }, objects });
      return readOptIn(options).manifest;
    }
    const selfFile = 'effects/local-a/effect.json';
    const selfMaterial = 'materials/effects/local-a.json';
    put(selfFile, { passes: [{ material: selfMaterial }] });
    put(selfMaterial, { passes: [{ ...material, shader: 'effects/local-a' }] });
    put('shaders/effects/local-a.vert', vertex);
    put('shaders/effects/local-a.frag',
      'uniform sampler2D g_Texture0; varying vec2 v_TexCoord;\nvoid main(){gl_FragColor=texture(g_Texture0,v_TexCoord); }');
    const selfRead = { file: selfFile, passes: [{ textures: ['_rt_imageLayerComposite_19_a'] }] };
    const waveFile = 'effects/waterwaves/effect.json';
    const wave = { file: waveFile, passes: [] };
    put(waveFile, { passes: [{ material: 'materials/effects/waterwaves.json' }] });
    const selfLayer = { ...producer, copybackground: false, visible: true };
    for (const prefix of [[], [wave], [wave, wave]]) {
      const own = compositionCapture([{ ...selfLayer, effects: [...prefix, selfRead] }]);
      assert.equal(own.version, 146);
      assert.equal(own.shaders[0].layerInputA, true);
      assert.equal(own.shaders[0].inputs, undefined);
      assert.equal(own.shaderGraphs, undefined);
      assert.deepEqual(own.scene.layers[0].effects.map(effect => effect.type),
        [...prefix.map(() => 'waterwaves'), 'sourceshader']);
    }
    const unresolved = compositionCapture([{ ...selfLayer, effects: [spin, selfRead] }]);
    assert.equal(unresolved.shaders, undefined);
    assert.match(unresolved.warnings.join('\n'), /image-layer capture 19 requires/);
    put(waveFile, { passes: [{ material: 'materials/effects/waterwaves.json' }, { material: 'materials/effects/other.json' }] });
    const multiPassPrefix = compositionCapture([{ ...selfLayer, effects: [wave, selfRead] }]);
    assert.equal(multiPassPrefix.shaders, undefined);
    assert.match(multiPassPrefix.warnings.join('\n'), /image-layer capture 19 requires/);

    const hiddenCapture = compositionCapture([producer, consumer]);
    assert.equal(hiddenCapture.version, 117);
    assert.equal(hiddenCapture.scene.nodes[0].visible, false);
    assert.equal(hiddenCapture.scene.layers[0].source, 'composition');
    assert.equal(hiddenCapture.scene.layers[0].captureWhenHidden, true);
    assert.equal(hiddenCapture.scene.layers[0].shaderCapture, 0);
    assert.equal(hiddenCapture.scene.layers[0].copyBackground, undefined);
    assert.deepEqual(hiddenCapture.scene.layers[0].effects, []);
    assert.deepEqual(hiddenCapture.shaderGraphs[0].passes[0].inputs,
      [{ slot: 0, source: -1 }, { slot: 2, source: -4 }]);
    const unreferenced = compositionCapture([producer]);
    assert.equal(unreferenced.scene.layers[0].captureWhenHidden, undefined);
    assert.equal(unreferenced.scene.layers[0].shaderCapture, undefined);

    function captureFixture(count) {
      const producers = Array.from({ length: count }, (_, index) => ({ ...producer, id: 1000 + index, visible: false }));
      const alias = index => '_rt_imageLayerComposite_' + producers[index].id + '_a';
      const captureConsumer = (index, sampled, entry) => ({
        ...consumer, id: 2000 + index, dependencies: entry === undefined
          ? [producers[sampled].id] : [...new Set([producers[entry].id, producers[sampled].id])],
        effects: [instance({ textures: [entry === undefined ? null : alias(entry), null, alias(sampled)] })],
      });
      return { producers, captureConsumer };
    }

    const legacyCaptures = captureFixture(9);
    const singleConsumers = legacyCaptures.producers.map((_, index) => legacyCaptures.captureConsumer(index, index));
    const oldCaptureLimit = compositionCapture([...legacyCaptures.producers, ...singleConsumers.slice(0, 8)]);
    assert.equal(oldCaptureLimit.version, 117);
    assert.equal(oldCaptureLimit.scene.layers[8].shaderCapture, undefined);
    const rejectedNinth = { ...singleConsumers[8], effects: Array(25).fill(singleConsumers[8].effects[0]) };
    const rolledBackCapture = compositionCapture(
      [...legacyCaptures.producers, ...singleConsumers.slice(0, 8), rejectedNinth], { partial: true });
    assert.equal(rolledBackCapture.version, 117);
    assert.equal(rolledBackCapture.shaderGraphs.length, 8);
    assert.equal(rolledBackCapture.scene.layers[8].shaderCapture, undefined);
    assert.match(rolledBackCapture.warnings.join('\n'), /More than 24 active image effects/);
    const extraCapture = compositionCapture([...legacyCaptures.producers, ...singleConsumers]);
    assert.equal(extraCapture.version, 118);
    assert.equal(extraCapture.scene.layers[8].shaderCapture, 8);
    assert.deepEqual(extraCapture.shaderGraphs[8].passes[0].inputs,
      [{ slot: 0, source: -1 }, { slot: 2, source: -12 }]);

    const legacyGraphs = captureFixture(5);
    const pairedConsumers = Array.from({ length: 25 }, (_, index) =>
      legacyGraphs.captureConsumer(index, index % 5, Math.floor(index / 5)));
    const oldGraphLimit = compositionCapture([...legacyGraphs.producers, ...pairedConsumers.slice(0, 24)]);
    assert.equal(oldGraphLimit.version, 117);
    assert.equal(oldGraphLimit.shaderGraphs.length, 24);
    const extraGraph = compositionCapture([...legacyGraphs.producers, ...pairedConsumers]);
    assert.equal(extraGraph.version, 118);
    assert.equal(extraGraph.shaderGraphs.length, 25);
    assert.equal(extraGraph.scene.layers.filter(layer => layer.shaderCapture !== undefined).length, 5);

    const expanded = captureFixture(65);
    const expandedConsumers = expanded.producers.map((_, index) => expanded.captureConsumer(index, index));
    for (let index = 0; index < 33; index++)
      expandedConsumers.push(expanded.captureConsumer(65 + index, index, 63));
    const expandedManifest = compositionCapture([...expanded.producers, ...expandedConsumers]);
    assert.equal(expandedManifest.version, 118);
    assert.deepEqual(expandedManifest.scene.layers.slice(0, 64).map(layer => layer.shaderCapture),
      Array.from({ length: 64 }, (_, index) => index));
    assert.equal(expandedManifest.scene.layers[64].shaderCapture, undefined);
    assert.equal(expandedManifest.shaderGraphs.length, 96);
    assert.deepEqual(expandedManifest.shaderGraphs[95].passes[0].inputs,
      [{ slot: 0, source: -67 }, { slot: 2, source: -35 }]);
    assert.deepEqual(expandedManifest.scene.layers[129].effects, []);
    assert.deepEqual(expandedManifest.scene.layers.at(-1).effects, []);
    assert.match(expandedManifest.warnings.join('\n'), /more than 64 image-layer captures/);
    assert.match(expandedManifest.warnings.join('\n'), /more than 96 source shader graphs/);

    for (const objects of [[{ ...producer, copybackground: false }, consumer],
      [{ ...producer, alpha: .5 }, consumer], [{ ...producer, effects: [spin] }, consumer],
      [producer, { ...consumer, dependencies: [] }], [consumer, producer]]) {
      const rejected = compositionCapture(objects);
      assert.equal(rejected.shaderGraphs, undefined);
      assert(rejected.scene.layers.every(layer => layer.captureWhenHidden === undefined && layer.shaderCapture === undefined));
      assert.match(rejected.warnings.join('\n'), /requires a declared static raster/);
    }
  } finally {
    composition.verifyGraph = verifyComposition;
  }

  const savedMedia = 'media-fallback';
  put('materials/media-fallback.tex', tex(16, 8, 32, 16, [36, 52, 18, 211], 2));
  for (const [slot, provider] of [[1, mediaProvider], [2, previousMediaProvider], [3, mediaProvider]]) {
    put('shaders/effects/final.frag', frameFragment.replaceAll('g_Texture2', 'g_Texture' + slot));
    const textures = Array(slot).fill(null).concat(savedMedia);
    const usertextures = Array(slot).fill(null).concat(provider);
    const materialPass = { ...frameMaterial.passes[0], ...(slot === 2 ? { textures, usertextures } : {}) };
    put(finalMaterial, { passes: [materialPass] });
    scene([instance(slot === 2 ? { usertextures: [null, null, null] } : { textures, usertextures })]);
    const fallback = readOptIn().manifest;
    assert.equal(fallback.version, 112);
    const asset = fallback.assets.findIndex(({ name }) => name === 'effectblend/materials/media-fallback.tex#0');
    assert(asset >= 0);
    assert.deepEqual(fallback.shaders[0].textures, [{ slot, asset, repeat: false, uvScale: [.5, .5],
      mediaArtwork: provider === mediaProvider ? 'current' : 'previous' }]);
    assert.equal(fallback.shaderGraphs, undefined);
    assert(fallback.warnings.join('\n').includes(`Texture slot ${slot} uses its saved raster when ${provider.name} artwork is unavailable.`));
  }
  put(finalMaterial, frameMaterial);
  put('shaders/effects/final.frag', frameFragment.replace('uniform sampler2D g_Texture2;',
    'uniform sampler2D g_Texture2; // {"default":"media-fallback"}'));
  const mediaAtSlotTwo = [null, null, previousMediaProvider];
  expectOmitted([instance({ usertextures: mediaAtSlotTwo })], /requires an explicitly saved raster/);
  put('shaders/effects/final.frag', frameFragment);
  expectOmitted([instance({ textures: [null, null, '_rt_FullFrameBuffer'], usertextures: mediaAtSlotTwo })],
    /requires an explicitly saved raster/);
  expectOmitted([instance({ textures: [null, null, 'missing-media'], usertextures: mediaAtSlotTwo })], /missing-media/);
  expectOmitted([instance({ textures: [null, null, 'animated-raster'], usertextures: mediaAtSlotTwo })],
    /requires one static surface/);
  expectOmitted([instance({ textures: [null, null, savedMedia],
    usertextures: [null, null, { ...mediaProvider, name: '$other' }] })], /unsupported pass user texture provider/);
  const animatedEffect = instance({ textures: [null, null, 'animated-raster'] });
  scene([animatedEffect]);
  const animatedSingle = readOptIn().manifest;
  const animation = animatedSingle.shaders[0].textures[0];
  assert.equal(animatedSingle.version, 179);
  assert.equal(animatedSingle.shaderGraphs, undefined);
  assert.deepEqual(animation, { slot: 2, asset: 1, repeat: false, uvScale: [1, 1],
    frames: [{ asset: 1, duration: .25 }, { asset: 2, duration: .5 }] });
  scene([animatedEffect, instance({ ...animatedEffect.passes[0], usertextures: mediaAtSlotTwo })]);
  const cachedAnimation = readOptIn().manifest;
  assert.deepEqual(cachedAnimation.shaders, animatedSingle.shaders);
  assert.deepEqual(cachedAnimation.assets, animatedSingle.assets);
  assert.match(cachedAnimation.warnings.join('\n'), /requires one static surface/);
  for (const durations of [[.5], [.5, 61], Array(257).fill(.5)]) {
    put('materials/invalid-animation.tex', animatedTex(durations));
    expectOmitted([instance({ textures: [null, null, 'invalid-animation'] })],
      /requires 2 to 256 frames/);
  }
  put('shaders/effects/final.frag', frameFragment.replace('uniform sampler2D g_Texture2;',
    'uniform sampler2D g_Texture2; // {"default":"animated-raster"}'));
  scene([instance({})]);
  const animatedDefault = readOptIn().manifest;
  assert.deepEqual(animatedDefault.shaders[0].textures[0], animation);
  put('shaders/effects/final.frag', frameFragment);

  put(effectFile, definition);
  scene([{ ...graphInstance, passes: [{ ...pass, textures: ['animated-raster', pass.textures[1]] }, graphInstance.passes[1]] }]);
  const animatedGraphSampler = readOptIn().manifest;
  assert.equal(animatedGraphSampler.version, 179);
  assert.equal(animatedGraphSampler.shaderGraphs[0].passes.length, 2);
  const graphAnimation = animatedGraphSampler.shaders[0].textures[0];
  assert.equal(graphAnimation.slot, 0);
  assert.equal(graphAnimation.asset, graphAnimation.frames[0].asset);
  assert.deepEqual(graphAnimation.frames.map(({ duration }) => duration), [.25, .5]);
  scene([{ ...graphInstance, passes: [{ ...pass, textures: ['color', pass.textures[1]] }, graphInstance.passes[1]] }]);
  const staticZero = readOptIn().manifest;
  assert.deepEqual(staticZero.shaderGraphs[0].passes[0].inputs, []);
  assert.deepEqual(staticZero.shaders[0].inputs, []);
  assert.deepEqual(staticZero.shaders[0].textures.map(t => t.slot), [0, 1]);

  for (const [change, diagnostic] of [
    [graph => { graph.fbos[0].format = 'rg32f'; }, /scaled local render target format must be R8, RGBA8 or half-float/],
    [graph => { graph.fbos[0].unique = true; }, /unique render target requires history/],
    [graph => { graph.fbos[0].unique = 1; }, /unique must be boolean/],
    [graph => { graph.passes[0].bind = [{ name: scratchName, index: 0 }]; }, /reads its own destination/],
    [graph => { graph.passes.splice(1, 0, { ...graph.passes[0] }); }, /implicit slot zero reads its own destination/],
    [graph => { graph.fbos.push({ ...graph.fbos[0], name: '_rt_Second' });
      graph.passes[0].bind = [{ name: '_rt_Second', index: 0 }]; }, /before it is written/],
    [graph => { graph.passes[1].bind[0].name = '_rt_Unregistered'; }, /undeclared render target/],
    [graph => { graph.passes[1].bind[1].index = 0; }, /invalid or duplicate bound slot/],
    [graph => { graph.passes[1].target = scratchName; }, /write the effect result/],
    [graph => { delete graph.passes[0].target; }, /write a declared local render target/],
  ]) {
    const broken = structuredClone(definition);
    change(broken);
    put(effectFile, broken);
    expectOmitted([graphInstance], diagnostic);
  }
  put(effectFile, definition);
  expectOmitted([{ ...graphInstance, passes: [pass, { textures: ['color'] }] }], /bound slot 0 also specifies a static texture/);
  expectOmitted([{ ...graphInstance, passes: [pass, pass, pass] }], /too many pass overrides/);

  const typed = [
    ['u_Float', 'float', '0.5', [.5], 'u_Float'],
    ['u_Int', 'int', -4, [-4], 'float(u_Int)'],
    ['u_Bool', 'bool', true, [1], 'float(u_Bool)'],
    ['u_Vec2', 'vec2', [1, 2], [1, 2], 'u_Vec2.x'],
    ['u_Vec3', 'vec3', '3 4 5', [3, 4, 5], 'u_Vec3.y'],
    ['u_Vec4', 'vec4', [6, 7, 8, 9], [6, 7, 8, 9], 'u_Vec4.w'],
    ...Array.from({ length: 11 }, (_, index) => {
      const name = 'u_Extra' + index;
      return [name, 'float', index, [index], name];
    }),
  ];
  put(effectFile, { passes: [{ material: materialFile }] });
  const typedFragment = `
uniform sampler2D g_Texture0;
${typed.map(([name, type]) => `uniform ${type} ${name};`).join('\n')}
varying vec2 v_TexCoord;
void main() {
  gl_FragColor = texSample2D(g_Texture0, v_TexCoord) * (${typed.map(entry => entry[4]).join(' + ')});
}
`;
  put('shaders/effects/fixture.frag', typedFragment);
  scene([instance({ constantshadervalues: Object.fromEntries(typed.map(([name, , value]) =>
    [name, { value, script: propertyScript }])) })]);
  const bounded = readOptIn().manifest;
  assert.equal(bounded.version, 70);
  assert.deepEqual(bounded.scene.layers[0].effectSlots, [{ effect: 0 }]);
  assert.equal(bounded.shaders[0].uniforms.length, 17);
  assert.equal(bounded.scene.scripting.bindings.length, 16);
  const byUniform = new Map(bounded.scene.scripting.bindings.map(binding =>
    [bounded.shaders[0].uniforms[binding.uniform].name, binding]));
  for (const [name, type, , initial] of typed.slice(0, 6)) {
    assert.equal(byUniform.get(name)?.valueType, type);
    assert.deepEqual(byUniform.get(name).initial, initial);
  }
  assert.match(bounded.warnings.join('\n'), /uses its saved value.*more than 16 dynamic uniforms per effect/);

  scene([instance({ constantshadervalues: Object.fromEntries(typed.map(([name, type, value], index) =>
    [name, { value, script: propertyScript, ...(index < 6 ? { animation: curve() } : {}) }])) })]);
  const mixed = readOptIn().manifest;
  assert.equal(mixed.version, 70);
  assert.deepEqual(mixed.scene.layers[0].effectSlots, [{ effect: 0 }]);
  const { animations, bindings } = mixed.scene.scripting;
  assert.equal(animations.length, 4);
  assert.equal(bindings.length, 16);
  assert.equal(new Set([...animations, ...bindings].map(binding => binding.uniform)).size, 16);
  for (const [name, , , initial] of typed.filter(([, type]) => ['float', 'vec2', 'vec3', 'vec4'].includes(type)).slice(0, 4)) {
    const animation = animations.find(({ uniform }) => mixed.shaders[0].uniforms[uniform].name === name);
    const binding = bindings.find(({ uniform }) => uniform === animation.uniform);
    assert.deepEqual(animation.initial, initial);
    assert.deepEqual(binding.initial, initial);
    assert.equal(binding.valueType, animation.valueType);
    assert.equal(animation.channels.length, initial.length);
  }
  assert.match(mixed.warnings.join('\n'), /unsupported source shader timeline type: int/);
  assert.match(mixed.warnings.join('\n'), /unsupported source shader timeline type: bool/);
  assert.match(mixed.warnings.join('\n'), /uses its saved value.*more than 16 dynamic uniforms per effect/);

  const longAlias = 'x'.repeat(128);
  const aliases = new Map([
    ['u_Float', 'Amount with spaces'], ['u_Int', 'Duplicate'], ['u_Bool', 'Duplicate'],
    ['u_Vec2', 'Scale'], ['u_Vec3', 'getAnimation'], ['u_Vec4', '__proto__'],
    ['u_Extra0', 'constructor'], ['u_Extra1', 'prototype'], ['u_Extra2', longAlias + 'x'],
    ['u_Extra3', longAlias], ['u_Extra4', 'duplicate'],
  ]);
  const applyOnly = 'export function applyUserProperties() { thisObject.Scale = 1.5; }';
  const mediaOnly = 'export function mediaPropertiesChanged(event) { thisObject["Amount with spaces"] = event.title ? 1 : 0; }';
  scene([instance({ constantshadervalues: Object.fromEntries(typed.map(([name, , value]) =>
    [name, name === 'u_Float' ? { value, script: applyOnly } :
      name === 'u_Extra3' ? { value, script: mediaOnly } : value])) })]);
  const withoutAliases = readOptIn().manifest;
  assert.equal(withoutAliases.version, 32);
  assert.equal(withoutAliases.scene.scripting, undefined);
  assert.match(withoutAliases.warnings.join('\n'), /expected an exported init or update property callback/);
  put('shaders/effects/fixture.frag', typedFragment.replace(/\buniform \w+ (\w+);/g, (declaration, uniform) =>
    aliases.has(uniform) ? declaration + ' // ' + JSON.stringify({ material: aliases.get(uniform), linked: true }) : declaration));
  const withAliases = readOptIn().manifest;
  assert.equal(withAliases.version, 70);
  assert.deepEqual(withAliases.scene.layers[0].effectSlots, [{ effect: 0 }]);
  assert.equal(withAliases.scene.scripting.bindings.length, 2);
  assert.deepEqual(new Set(withAliases.scene.scripting.modules.map(({source}) => source)),new Set([applyOnly,mediaOnly]));
  const [materialCatalog] = withAliases.scene.scripting.materials;
  assert.deepEqual({ node: materialCatalog.node, effect: materialCatalog.effect, pass: materialCatalog.pass },
    { node: 0, effect: 0, pass: 0 });
  assert.equal(materialCatalog.properties.length, 4);
  for (const [uniform, type, , initial] of typed.filter(([name]) => ['u_Float', 'u_Vec2', 'u_Extra3', 'u_Extra4'].includes(name))) {
    const slot = withAliases.shaders[0].uniforms.findIndex(({ name }) => name === uniform);
    assert.deepEqual(materialCatalog.properties.find(({ name }) => name === aliases.get(uniform)),
      { name: aliases.get(uniform), uniform: slot, valueType: type, initial, ...(type === 'vec2' ? { linked: true } : {}) });
  }
  assert.match(withAliases.warnings.join('\n'), /Ignored ambiguous source shader material property "Duplicate"/);

  const waterwaves = 'effects/waterwaves/effect.json';
  const waterwavesMaterial = 'materials/effects/waterwaves.json';
  const waterwavesFragment = 'shaders/effects/waterwaves.frag';
  const scalarFragment = `
uniform sampler2D g_Texture0;
uniform sampler2D g_Texture1; // {"mode":"opacitymask","combo":"MASK"}
uniform float g_Perspective; // {"material":"perspective","default":0}
varying vec2 v_TexCoord;
void main() {
  vec4 color = texSample2D(g_Texture0, v_TexCoord + vec2(g_Perspective));
#if MASK
  color *= texSample2D(g_Texture1, v_TexCoord).r;
#endif
  gl_FragColor = color;
}
`;
  put(waterwaves, { passes: [{ material: waterwavesMaterial }] });
  put(waterwavesMaterial, { passes: [{ ...material, shader: 'effects/waterwaves' }] });
  put('shaders/effects/waterwaves.vert', vertex);
  put(waterwavesFragment, scalarFragment);
  const scalarWaterwaves = (perspective, textures) => ({ file: waterwaves,
    passes: [{ constantshadervalues: { perspective }, ...(textures && { textures }) }] });
  scene([scalarWaterwaves(.125), spin, scalarWaterwaves(.25, [null, 'mask'])]);
  const scalarImported = readOptIn();
  assert.deepEqual(scalarImported.manifest.scene.layers[0].effects.map(effect => effect.type),
    ['sourceshader', 'spin', 'sourceshader']);
  assert.deepEqual(scalarImported.manifest.shaders.map(program => program.uniforms),
    [[{ name: 'g_Perspective', type: 'float', value: [.125] }],
      [{ name: 'g_Perspective', type: 'float', value: [.25] }]]);
  assert.deepEqual(scalarImported.report.shaders.map(({ effect, combos }) => [effect, combos.MASK]), [[0, 0], [2, 1]]);
  assert.deepEqual(scalarImported.manifest.shaders[1].textures.map(({ slot }) => slot), [1]);

  scene([scalarWaterwaves(0)]);
  const namedOnly = importProject(project, { scratchRoot: root }).manifest;
  assert.equal(namedOnly.shaders, undefined);
  assert.equal(namedOnly.scene.layers[0].effects[0].type, 'waterwaves');
  for (const object of [{ copybackground: true }, { angles: '0.125 0 0' }]) {
    scene([scalarWaterwaves(0)], object);
    const unsupportedGeometry = readOptIn().manifest;
    assert.equal(unsupportedGeometry.shaders, undefined);
    assert.equal(unsupportedGeometry.scene.layers[0].effects[0].type, 'waterwaves');
    assert.equal(unsupportedGeometry.scene.layers[0].copyBackground, object.copybackground);
  }
  scene([scalarWaterwaves(0)]);
  put(waterwavesFragment, scalarFragment.replace('#if MASK', '#if !MASK'));
  const failedScalar = readOptIn();
  assert.equal(failedScalar.report.shaders, undefined);
  assert.equal(failedScalar.manifest.shaders, undefined);
  assert.equal(failedScalar.manifest.scene.layers[0].effects[0].type, 'waterwaves');
  assert.match(failedScalar.manifest.warnings.join('\n'), /fell back to named effect: .*missing texture for slot 1/);

  put(waterwavesFragment, scalarFragment.replaceAll('g_Perspective', 'g_Alternate'));
  const otherDialect = readOptIn().manifest;
  assert.equal(otherDialect.shaders, undefined);
  assert.equal(otherDialect.scene.layers[0].effects[0].type, 'waterwaves');
  console.log('we_source_shader tests passed');
} finally {
  const resolved = fs.realpathSync(root);
  assert.equal(resolved, path.resolve(root));
  assert.equal(path.dirname(resolved), fs.realpathSync(os.tmpdir()));
  fs.rmSync(resolved, { recursive: true });
}
