'use strict';

const assert = require('node:assert/strict');
const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');
const { test } = require('node:test');
const { buildScene } = require('../tools/we_scene.cjs');
const { createSourceShaderImporter } = require('../tools/we_source_shader.cjs');

const effectFile = 'effects/conditional/effect.json';
const branchFile = 'materials/effects/conditional_branch.json';
const resultFile = 'materials/effects/conditional_result.json';
const vertex = `
uniform mat4 g_ModelViewProjectionMatrix;
attribute vec3 a_Position;
attribute vec2 a_TexCoord;
varying vec2 v_TexCoord;
void main() {
  gl_Position = mul(vec4(a_Position, 1.0), g_ModelViewProjectionMatrix);
  v_TexCoord = a_TexCoord;
}
`;
const branchFragment = `
// [COMBO] {"material":"Lighting","combo":"Lighting_Mode","type":"options","default":0}
uniform sampler2D g_Texture0;
uniform float u_Amount; // {"material":"amount","default":0}
varying vec2 v_TexCoord;
void main() {
  gl_FragColor = texSample2D(g_Texture0, v_TexCoord) * u_Amount;
}
`;
const resultFragment = `
// [COMBO] {"material":"Lighting","combo":"Lighting_Mode","type":"options","default":0}
uniform sampler2D g_Texture0;
uniform sampler2D g_Texture1;
uniform float u_Amount; // {"material":"amount","default":0}
varying vec2 v_TexCoord;
void main() {
#if Lighting_Mode == 1
  gl_FragColor = texSample2D(g_Texture1, v_TexCoord) * u_Amount;
#else
  gl_FragColor = texSample2D(g_Texture0, v_TexCoord) * u_Amount;
#endif
}
`;

function effectDefinition() {
  const conditions = [{ Lighting_Mode: 1 }];
  const target = '_rt_Lighting';
  return {
    fbos: [{ name: target, scale: 2, conditions }],
    passes: [
      { material: branchFile, target, conditions },
      { material: resultFile, bind: [{ name: target, index: 1, conditions }] },
    ],
  };
}

function fixture(t, definition = effectDefinition(), branch = branchFragment, options = {}) {
  const scratch = fs.mkdtempSync(path.join(os.tmpdir(), 'we-conditional-import-test-'));
  t.after(() => fs.rmSync(scratch, { recursive: true, force: true }));
  const files = new Map([[effectFile, Buffer.from(JSON.stringify(definition))]]);
  for (const [file, shader, fragment] of [
    [branchFile, 'effects/conditional_branch', branch],
    [resultFile, 'effects/conditional_result', options.result ?? resultFragment],
  ]) {
    const material = { shader, blending: 'normal', depthtest: 'disabled', depthwrite: 'disabled' };
    files.set(file, Buffer.from(JSON.stringify({ passes: [material] })));
    files.set('shaders/' + shader + '.vert', Buffer.from(file === branchFile ? options.vertex ?? vertex : vertex));
    files.set('shaders/' + shader + '.frag', Buffer.from(fragment));
  }
  const warnings = [];
  const importer = createSourceShaderImporter({
    read(name) {
      assert.ok(files.has(name), 'fixture file ' + name);
      return files.get(name);
    },
    safeName: name => name,
    loadTexture: options.loadTexture,
    scratch,
  });
  return {
    prepare(passes) {
      return importer.prepare({ file: effectFile, passes }, 'models/quad.json', [],
        message => warnings.push(message));
    },
    warnings,
  };
}

const overrides = () => [
  { constantshadervalues: { amount: 0.25 } },
  { constantshadervalues: { amount: 0.75 } },
];
const amounts = graph => graph.passes.map(pass =>
  pass.program.uniforms.find(uniform => uniform.name === 'u_Amount').value[0]);

test('static conditions select targets, passes and samplers while preserving material ordinals', t => {
  const { prepare, warnings } = fixture(t);
  const unlit = prepare(overrides());
  assert.deepEqual(unlit.targets, []);
  assert.deepEqual(unlit.passes.map(pass => [pass.sourcePass, pass.target]), [[1, -1]]);
  assert.deepEqual(amounts(unlit), [0.75]);
  assert.deepEqual(unlit.passes[0].inputs, [{ slot: 0, source: -1 }]);
  assert.equal(unlit.passes[0].evidence.combos.Lighting_Mode, 0);

  const authored = overrides();
  authored[1].combos = { Lighting_Mode: 1 };
  const lit = prepare(authored);
  assert.deepEqual(lit.targets, [2]);
  assert.deepEqual(lit.passes.map(pass => [pass.sourcePass, pass.target]), [[0, 0], [1, -1]]);
  assert.deepEqual(amounts(lit), [0.25, 0.75]);
  assert.deepEqual(lit.passes[1].inputs, [{ slot: 1, source: 0 }]);
  assert.ok(lit.passes[1].samplesInput(1, 0));
  assert.deepEqual(lit.passes.map(pass => pass.evidence.combos.Lighting_Mode), [1, 1]);
  assert.deepEqual(prepare(overrides()).passes.map(pass => pass.sourcePass), [1]);
  assert.deepEqual(warnings, []);
});

test('compound equality guards use all clauses for passes, targets and samplers', t => {
  const definition = effectDefinition();
  const additional = { Render_Mode: 2 };
  definition.fbos[0].conditions = [{ Lighting_Mode: 1, ...additional }];
  definition.passes[0].conditions = [{ Lighting_Mode: 1 }, additional];
  definition.passes[1].bind[0].conditions = [{ Lighting_Mode: 1 }, additional];
  const second = '// [COMBO] {"combo":"Render_Mode","type":"options","default":0}\n';
  const result = second + resultFragment.replace('#if Lighting_Mode == 1', '#if Lighting_Mode == 1 && Render_Mode == 2');
  const { prepare } = fixture(t, definition, second + branchFragment, { result });
  for (const [lighting, mode, expected] of [[1, 0, false], [0, 2, false], [1, 2, true]]) {
    const authored = overrides();
    authored[1].combos = { Lighting_Mode: lighting, Render_Mode: mode };
    const graph = prepare(authored);
    assert.deepEqual(graph.targets, expected ? [2] : []);
    assert.deepEqual(graph.passes.map(pass => pass.sourcePass), expected ? [0, 1] : [1]);
    assert.deepEqual(graph.passes.at(-1).inputs, expected ? [{ slot: 1, source: 0 }] : [{ slot: 0, source: -1 }]);
  }
});

test('local MVP selects pixel geometry for extent-scaled position offsets', t => {
  const definition = { passes: [{ material: branchFile }] };
  const variant = expression => vertex.replace('uniform mat4', 'uniform vec4 g_Texture0Resolution;\nuniform mat4')
    .replace('gl_Position = mul(vec4(a_Position, 1.0), g_ModelViewProjectionMatrix);',
      `vec3 local = a_Position;
       local.x += ${expression};
       gl_Position = mul(vec4(local, 1.0), g_ModelViewProjectionMatrix);`);
  for (const [expression, expected] of [
    ['g_Texture0Resolution.z * 0.3', true],
    ['mix(g_Texture0Resolution.z * 0.2, g_Texture0Resolution.z * 0.4, a_TexCoord.y)', true],
    ['0.3 / g_Texture0Resolution.z', undefined],
  ]) {
    const { prepare } = fixture(t, definition, branchFragment, { vertex: variant(expression) });
    assert.equal(prepare([]).program.localPixelGeometry, expected);
  }
});

test('conditions reject missing or disagreeing combo values', t => {
  const unknown = effectDefinition();
  unknown.fbos[0].conditions = [{ UNKNOWN: 1 }];
  assert.throws(() => fixture(t, unknown).prepare(overrides()), /unresolved condition combo UNKNOWN/);

  const authored = overrides();
  authored[0].combos = { Lighting_Mode: 1 };
  authored[1].combos = { Lighting_Mode: 0 };
  assert.throws(() => fixture(t).prepare(authored), /conflicting condition combo Lighting_Mode/);
});

test('uniform annotations follow the linked type across shader variants', t => {
  const fragment = `
// [COMBO] {"combo":"PROFILE","default":0}
uniform sampler2D g_Texture0;
#if PROFILE
uniform float2 u_Profile; // {"material":"pair","default":"0.25 0.75"}
#else
uniform float u_Profile; // {"material":"scalar","default":0.5}
#endif
varying vec2 v_TexCoord;
void main() {
#if PROFILE
  gl_FragColor = texSample2D(g_Texture0, v_TexCoord) * vec4(u_Profile, 1., 1.);
#else
  gl_FragColor = texSample2D(g_Texture0, v_TexCoord) * u_Profile;
#endif
}`;
  const definition = { passes: [{ material: branchFile }] };
  const { prepare } = fixture(t, definition, fragment);
  const uniform = passes => prepare(passes).program.uniforms.find(value => value.name === 'u_Profile');
  assert.deepEqual(uniform([{}]).value, [0.5]);
  assert.deepEqual(uniform([{ combos: { PROFILE: 1 } }]).value, [0.25, 0.75]);
  assert.deepEqual(uniform([{ combos: { PROFILE: 1 }, constantshadervalues: { pair: [0.4, 0.9] } }]).value,
    [0.4, 0.9]);
});

test('same-type uniforms use the active branch defaults and aliases', t => {
  const fragment = `
// [COMBO] {"combo":"PROFILE","default":0}
uniform sampler2D g_Texture0;
#if PROFILE
uniform float u_Profile; // {"material":"bright","default":0.75}
#else
uniform float u_Profile; // {"material":"dim","default":0.25}
#endif
varying vec2 v_TexCoord;
void main() {
  gl_FragColor = texSample2D(g_Texture0, v_TexCoord) * u_Profile;
}`;
  const definition = { passes: [{ material: branchFile }] };
  const { prepare } = fixture(t, definition, fragment);
  const profile = (value, constants) => prepare([{ combos: { PROFILE: value }, constantshadervalues: constants }])
    .program.uniforms.find(uniform => uniform.name === 'u_Profile').value;
  assert.deepEqual(profile(0, {}), [0.25]);
  assert.deepEqual(profile(1, {}), [0.75]);
  assert.deepEqual(profile(0, { dim: 0.5, bright: 0.9 }), [0.5]);
  assert.deepEqual(profile(1, { dim: 0.5, bright: 0.9 }), [0.9]);

  const conflictVertex = ('uniform float u_Profile; // {"material":"vertexProfile","default":0.1}\n' + vertex)
    .replace('v_TexCoord = a_TexCoord;', 'v_TexCoord = a_TexCoord * u_Profile;');
  const conflict = fixture(t, definition, fragment, { vertex: conflictVertex });
  assert.throws(() => conflict.prepare([{}]), /conflicting uniform annotations: u_Profile/);
});

test('uniform annotations only come from stages that use the linked uniform', t => {
  const stageVertex = ('uniform float u_StageValue; // {"material":"vertexValue","default":0.25}\n' + vertex)
    .replace('v_TexCoord = a_TexCoord;', 'v_TexCoord = a_TexCoord * u_StageValue;');
  const fragment = `
// [COMBO] {"combo":"USE_FRAGMENT_VALUE","default":0}
uniform sampler2D g_Texture0;
uniform float u_StageValue; // {"material":"fragmentValue","default":0.75}
varying vec2 v_TexCoord;
void main() {
  gl_FragColor = texSample2D(g_Texture0, v_TexCoord);
#if USE_FRAGMENT_VALUE
  gl_FragColor *= u_StageValue;
#endif
}`;
  const definition = { passes: [{ material: branchFile }] };
  const { prepare } = fixture(t, definition, fragment, { vertex: stageVertex });
  const value = pass => prepare([pass]).program.uniforms.find(uniform => uniform.name === 'u_StageValue').value;
  assert.deepEqual(value({}), [0.25]);
  assert.deepEqual(value({ constantshadervalues: { vertexValue: 0.5, fragmentValue: 0.875 } }), [0.5]);
  assert.throws(() => prepare([{ combos: { USE_FRAGMENT_VALUE: 1 } }]),
    /conflicting uniform annotations: u_StageValue/);
});

test('a sampler default in an inactive branch does not import a missing texture', t => {
  const fragment = `
// [COMBO] {"combo":"PROFILE","default":0}
uniform sampler2D g_Texture0;
#if PROFILE
uniform sampler2D g_Texture1; // {"default":"textures/missing"}
#else
uniform sampler2D g_Texture1; // {"default":"textures/available"}
#endif
varying vec2 v_TexCoord;
void main() {
  gl_FragColor = texSample2D(g_Texture0, v_TexCoord) * texSample2D(g_Texture1, v_TexCoord);
}`;
  const imports = [];
  const definition = { passes: [{ material: branchFile }] };
  const { prepare } = fixture(t, definition, fragment, {
    loadTexture({ name }) {
      imports.push(name);
      if (name !== 'textures/available') throw new Error('missing fixture texture: ' + name);
      return { frames: [{ asset: 'available.png' }], storageRatio: [1, 1] };
    },
  });
  assert.deepEqual(prepare([{}]).program.textures.map(({ slot, asset }) => [slot, asset]), [[1, 'available.png']]);
  assert.deepEqual(imports, ['textures/available']);
  assert.throws(() => prepare([{ combos: { PROFILE: 1 } }]), /missing fixture texture: textures\/missing/);
});

test('binds only correctly declared Scene spectrum uniforms', t => {
  const fragment = `
uniform sampler2D g_Texture0;
uniform float g_AudioSpectrum16Left[16];
uniform float g_AudioSpectrum64Right[64];
uniform vec2 u_Bounds; // {"material":"bounds","default":"0.25, 0.75"}
varying vec2 v_TexCoord;
void main() {
  float audio = g_AudioSpectrum16Left[0] + g_AudioSpectrum64Right[int(v_TexCoord.x * 63.)];
  gl_FragColor = texSample2D(g_Texture0, v_TexCoord) * (audio + u_Bounds.x + u_Bounds.y);
}`;
  const definition = { passes: [{ material: branchFile }] };
  const { prepare } = fixture(t, definition, fragment);
  const { program } = prepare([{}]);
  assert.equal(program.audioSpectrum, true);
  assert.deepEqual(program.uniforms, [{ name: 'u_Bounds', type: 'vec2', value: [0.25, 0.75] }]);
  assert.throws(() => prepare([{ constantshadervalues: { g_AudioSpectrum16Left: 0.5 } }]),
    /engine uniform cannot be overridden/);
  assert.throws(() => fixture(t, definition, fragment.replace('Left[16]', 'Left[8]')).prepare([{}]),
    /invalid audio spectrum uniform g_AudioSpectrum16Left/);
  assert.throws(() => fixture(t, definition, fragment.replaceAll('g_AudioSpectrum16Left', 'otherBands')).prepare([{}]),
    /unsupported uniform or array otherBands/);
});

test('a conditional extra sampler slot is checked only when selected', t => {
  const definition = effectDefinition();
  definition.passes[1].bind.push({ name: '_rt_Lighting', index: 8, conditions: [{ Lighting_Mode: 1 }] });
  const { prepare } = fixture(t, definition);
  assert.deepEqual(prepare(overrides()).passes[0].inputs, [{ slot: 0, source: -1 }]);
  const authored = overrides();
  authored[1].combos = { Lighting_Mode: 1 };
  assert.throws(() => prepare(authored), /invalid or duplicate bound slot/);
});

test('an editor-gizmo constant must match its declaration on an active sibling', t => {
  const definition = effectDefinition();
  definition.gizmos = [
    {
      type: 'EffectPointEmitter',
      vars: { center: 'emitterPos0', angle: 'emitterAngle0', size: 'emitterSize0', speed: 'emitterSpeed0' },
      condition: { POINTEMITTER: { op: 'ge', value: 1 } },
    },
    {
      type: 'EffectLineEmitter',
      vars: {
        p0: 'lineEmitterPosA0', p1: 'lineEmitterPosB0', angle: 'lineEmitterAngle0',
        size: 'lineEmitterSize0', speed: 'lineEmitterSpeed0',
      },
      condition: { LINEEMITTER: { op: 'ge', value: 1 } },
    },
  ];
  const branch = branchFragment.replace('varying vec2 v_TexCoord;', `
uniform vec2 u_Point; // {"material":"emitterPos0","default":"0 0"}
uniform vec2 u_Line; // {"material":"lineEmitterPosA0","default":"0 0"}
varying vec2 v_TexCoord;`
  ).replace('g_Texture0, v_TexCoord', 'g_Texture0, v_TexCoord + u_Point + u_Line');
  const { prepare, warnings } = fixture(t, definition, branch);
  const authored = overrides();
  authored[1].combos = { Lighting_Mode: 1 };
  for (const row of authored)
    Object.assign(row.constantshadervalues, { emitterPos0: '0.1 0.2', lineEmitterPosA0: '0.3 0.4' });

  const lit = prepare(authored);
  const emitterValues = lit.passes[0].program.uniforms
    .filter(uniform => uniform.name !== 'u_Amount')
    .map(({ name, value }) => [name, value]).sort(([left], [right]) => left.localeCompare(right));
  assert.deepEqual(emitterValues, [['u_Line', [0.3, 0.4]], ['u_Point', [0.1, 0.2]]]);
  assert.deepEqual(lit.passes[1].program.uniforms.map(uniform => uniform.name), ['u_Amount']);
  assert.deepEqual(warnings, []);

  const mismatch = structuredClone(authored);
  mismatch[1].constantshadervalues.lineEmitterPosA0 = '0.4 0.3';
  assert.throws(() => prepare(mismatch), /unrecognized shader constant lineEmitterPosA0/);
  const inactive = structuredClone(authored);
  delete inactive[1].combos;
  assert.throws(() => prepare(inactive), /unrecognized shader constant emitterPos0/);
});

const shakeMaterial = 'materials/effects/shake.json';
const shakeSources = {
  'effects/shake/effect.json': JSON.stringify({ passes: [{ material: shakeMaterial }] }),
  [shakeMaterial]: JSON.stringify({ passes: [{ shader: 'effects/shake', blending: 'normal',
    depthtest: 'disabled', depthwrite: 'disabled' }] }),
  'shaders/effects/shake.vert': vertex,
  'shaders/effects/shake.frag': `
// [COMBO] {"material":"Audio response","combo":"AUDIOPROCESSING","type":"options","default":0}
uniform sampler2D g_Texture0;
#if AUDIOPROCESSING > 0
uniform float g_AudioSpectrum16Left[16];
uniform float g_AudioSpectrum16Right[16];
uniform float g_AudioFrequencyMin; // {"material":"frequencymin","default":0}
uniform float g_AudioFrequencyMax; // {"material":"frequencymax","default":15}
#endif
varying vec2 v_TexCoord;
void main() {
  float audio = 1.0;
#if AUDIOPROCESSING > 0
  audio += g_AudioSpectrum16Left[AUDIOPROCESSING];
  audio += g_AudioSpectrum16Right[int(g_AudioFrequencyMin)] + g_AudioSpectrum16Right[int(g_AudioFrequencyMax)];
#endif
  gl_FragColor = texSample2D(g_Texture0, v_TexCoord) * audio;
}`,
};

test('routes active Shake audio modes through the opt-in source shader importer', t => {
  const scratch = fs.mkdtempSync(path.join(os.tmpdir(), 'we-scene-shake-test-'));
  t.after(() => fs.rmdirSync(scratch));
  const shake = pass => ({ file: 'effects/shake/effect.json', passes: [pass] });
  const opacity = () => ({ file: 'effects/opacity/effect.json' });
  const image = (id, options) => ({ id, image: 'model', ...options });
  const files = { model: { material: 'material' }, material: { passes: [
    { shader: 'genericimage4', textures: ['test'], blending: 'translucent' }
  ] } };
  const value = (raw, fallback) => raw === undefined ? fallback : raw?.value ?? raw;
  const number = (raw, fallback) => Number(value(raw, fallback));
  const vector = (raw, fallback) => value(raw, fallback);
  function run(objects, sourceShaders = true) {
    const warnings = [], payload = [];
    const manifest = { assets: [], scene: { width: 200, height: 100, clearcolor: [0, 0, 0, 1], layers: [] } };
    buildScene({ objects, general: {} }, manifest, {
      sourceShaders, scratch, payload, value, number, vector,
      safeName: name => name,
      warn: message => warnings.push(message),
      json: name => files[name],
      read(name) {
        if (Object.hasOwn(shakeSources, name)) return Buffer.from(shakeSources[name]);
        assert.match(name, /^materials\/(test|util\/noflow)\.tex$/);
        return Buffer.from(name);
      },
      parseTexture: () => ({ frames: [], width: 200, height: 100, frameWidth: 200, frameHeight: 100,
        surfaces: [{ width: 200, height: 100 }] }),
      convertTextureFrames: () => ({ width: 200, height: 100, frames: [],
        images: [{ width: 1, height: 1, data: Buffer.alloc(4) }] }),
    });
    return { manifest, warnings };
  }
  const namedShake = run([image(1, { effects: [shake({ combos: { AUDIOPROCESSING: 0 } })] })]);
  assert.equal(namedShake.manifest.version, 8);
  assert.deepEqual(namedShake.manifest.scene.layers[0].effects.map(effect => effect.type), ['shake']);
  assert.equal(namedShake.manifest.shaders, undefined);

  for (const [mode, pass] of [
    ...[1, 2, 3].map(mode => [mode, { combos: { AUDIOPROCESSING: mode } }]),
    [1, { constantshadervalues: { audio_response: 1, frequencymin: 2, frequencymax: 12 } }],
    [2, { constantshadervalues: { ui_editor_properties_audio_response: { value: '2' } } }],
  ]) {
    const objects = [image(1, { effects: [opacity(), shake(pass)] })];
    const { manifest, warnings } = run(objects);
    const effects = manifest.scene.layers[0].effects;
    assert.deepEqual(effects.map(effect => effect.type), ['opacity', 'sourceshader'], warnings.join('\n'));
    const program = manifest.shaders[effects[1].program];
    assert.equal(program.audioSpectrum, true);
    assert.match(program.fragment, new RegExp(`g_AudioSpectrum16Left\\s*\\[\\s*${mode}\\s*\\]`));
    if (pass.constantshadervalues?.frequencymin !== undefined) {
      assert.deepEqual(program.uniforms.find(({ name }) => name === 'g_AudioFrequencyMin').value, [2]);
      assert.deepEqual(program.uniforms.find(({ name }) => name === 'g_AudioFrequencyMax').value, [12]);
    }
    assert.equal(manifest.version, 85);
    assert.deepEqual(warnings, []);
    const withoutOptIn = run(objects, false);
    assert.deepEqual(withoutOptIn.manifest.scene.layers[0].effects.map(effect => effect.type), ['opacity']);
    assert.equal(withoutOptIn.manifest.shaders, undefined);
  }

  for (const audio of [false, '', ' ', 'unexpected', -1, 1.5, 4]) {
    const { manifest, warnings } = run([image(1, { effects: [opacity(), shake({ combos: { AUDIOPROCESSING: audio } })] })]);
    assert.deepEqual(manifest.scene.layers[0].effects.map(effect => effect.type), ['opacity'], JSON.stringify(audio));
    assert.equal(manifest.shaders, undefined);
    assert(warnings.some(warning => warning.includes('shake') && warning.includes('omitted')));
  }

  for (const constantshadervalues of [{ frequencymin: -1 }, { frequencymin: 1.5 }, { frequencymax: 16 }]) {
    const pass = { combos: { AUDIOPROCESSING: 1 }, constantshadervalues };
    const { manifest, warnings } = run([image(1, { effects: [opacity(), shake(pass)] })]);
    assert.deepEqual(manifest.scene.layers[0].effects.map(effect => effect.type), ['opacity'], JSON.stringify(constantshadervalues));
    assert.equal(manifest.shaders, undefined);
    assert(warnings.some(warning => /omitted:.*frequency/i.test(warning)));
  }
});
