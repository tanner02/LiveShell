'use strict';
// Authored fixtures only. Integration cases require the same WSL tools as the bridge.
const assert = require('node:assert/strict');
const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');
const { createHash } = require('node:crypto');
const { spawnSync } = require('node:child_process');
const { bridge, identifiers, shaderMetadata, hoistGlobals, normalizeLines,
  prepareShaderPair } = require('../tools/we_shader_compile.cjs');

let failures = 0;
function test(name, run) {
  try { run(); console.log('PASS ' + name); }
  catch (error) { failures++; console.error('FAIL ' + name + '\n' + error.stack); }
}
const file = (source, logicalName = 'fixture.frag') => ({ source, logicalName });
function validate(source, stage = 'vert') {
  const result = spawnSync('wsl.exe', ['-d', 'Ubuntu-26.04', '--exec', 'timeout', '25s',
    'prlimit', '--as=536870912', '--cpu=20', '--', 'glslangValidator', '--stdin', '-S', stage],
  { input: source, encoding: 'utf8', timeout: 30000, maxBuffer: 4 * 1024 * 1024, windowsHide: true });
  assert.ifError(result.error);
  return { status: result.status, diagnostic: result.stdout + result.stderr };
}
function valid(source, stage = 'vert') {
  const result = validate(source, stage);
  assert.equal(result.status, 0, result.diagnostic);
}

test('identifier replacement respects token boundaries and opaque text', () => {
  const source = 'gl_FragColor = vec4(1); my_gl_FragColor gl_FragColorSuffix;\n'
    + '// gl_FragColor\n/* gl_FragColor */\n"gl_FragColor \\" gl_FragColor"\n';
  assert.equal(identifiers(source, { gl_FragColor: 'ls_FragColor' }),
    source.replace(/^gl_FragColor/, 'ls_FragColor'));
});

test('bridge declares scalar-first and vector-first min/max for every supported type', () => {
  const source = bridge('frag', { Z_LAST: 2, A_FIRST: 0 });
  assert.ok(source.indexOf('#define A_FIRST 0') < source.indexOf('#define Z_LAST 2'));
  for (const [scalar, prefix] of [['float', 'vec'], ['int', 'ivec'], ['uint', 'uvec']]) {
    for (const op of ['min', 'max']) {
      assert.ok(source.includes(`${scalar} lsCompat${op}(${scalar} a,${scalar} b){return ${op}(a,b);}`));
      for (let n = 2; n <= 4; n++) {
        const vector = prefix + n;
        assert.ok(source.includes(`${vector} lsCompat${op}(${scalar} a,${vector} b){return ${op}(${vector}(a),b);}`));
        assert.ok(source.includes(`${vector} lsCompat${op}(${vector} a,${scalar} b){return ${op}(a,b);}`));
        assert.ok(source.includes(`${vector} lsCompat${op}(${vector} a,${vector} b){return ${op}(a,b);}`));
      }
    }
  }
  assert.match(bridge('vert', {}), /#define attribute in\n#define varying out/);
  assert.match(source, /#define varying in\nout vec4 ls_FragColor;/);
  for (const value of [NaN, Infinity, -Infinity, 0.5, 1000001, Number.MAX_SAFE_INTEGER]) {
    assert.throws(() => bridge('frag', { VALUE: value }), /Invalid shader combo value/);
  }
  assert.match(bridge('vert', { ENABLED: true, DISABLED: false }), /#define DISABLED 0\n#define ENABLED 1/);
  for (const name of ['lower', 'GL_RESERVED', 'GLSL', 'CAST2', 'CAST3', 'CAST4', 'CAST3X3', 'WITH-DASH', 'A'.repeat(65)]) {
    assert.throws(() => bridge('frag', { [name]: 1 }), /Invalid shader combo name/);
  }
});

test('metadata parses JSON, arrays and repeated equal defaults without block-comment false positives', () => {
  const metadata = shaderMetadata([file('/*\n// [COMBO] {"combo":"FAKE","default":9}\n'
    + 'uniform float fake; // {"value":1}\n*/\n'
    + '// [COMBO] {"combo":"MODE","default":2}\n'
    + 'uniform vec4 tint; // {"material":"tint","default":[1,0,0,1]}\n'
    + 'uniform float weights[4]; // {"default":[1,2,3,4]}\n'),
  file('// [COMBO] {"combo":"MODE","default":2}\n', 'library/common.h')]);
  assert.deepEqual(metadata.combos, { MODE: 2 });
  assert.deepEqual(metadata.uniforms, [
    { type: 'vec4', name: 'tint', metadata: { material: 'tint', default: [1, 0, 0, 1] }, source: 'fixture.frag' },
    { type: 'float', name: 'weights', array: '4', metadata: { default: [1, 2, 3, 4] }, source: 'fixture.frag' }
  ]);
  assert.throws(() => shaderMetadata([file('// [COMBO] {broken}\n')]), /Invalid shader combo metadata/);
  assert.throws(() => shaderMetadata([file('uniform float value; // {broken}\n')]), /Invalid shader uniform metadata/);
  assert.throws(() => shaderMetadata([file('// [COMBO] {"combo":"MODE","default":1}\n'),
    file('// [COMBO] {"combo":"MODE","default":2}\n')]), /Conflicting shader combo defaults/);
});

test('uniform metadata accepts zero-padded integer range bounds and preserves strings', () => {
  const metadata = shaderMetadata([file('uniform float speed; // '
    + '{"material":"Speed","default":1,"range":[0,01],"label":"\\\"range\\\":[0,01]"}\n')]);
  assert.deepEqual(metadata.uniforms[0].metadata, {
    material: 'Speed', default: 1, range: [0, 1], label: '"range":[0,01]'
  });
});

test('uniform range fallback rejects other malformed JSON', () => {
  for (const json of [
    '{"default":01,"range":[0,01]}',
    '{"default":[0,01],"range":[0,01]}',
    '{"default":1,"range":[0,01],}',
    '{"default":1,"range":[0,01.5]}',
    '{"default":1,"range":[0,01e2]}'
  ]) {
    assert.throws(() => shaderMetadata([file(`uniform float speed; // ${json}\n`)]),
      /Invalid shader uniform metadata/, json);
  }
});

test('hoisting moves independent bindings while preserving other declaration and function order', () => {
  const helper = 'float helper(float x) { if (x > 0.0) { return later * x; } return 0.0; }';
  const main = 'void main() { Payload p; p.x = helper(1.0); gl_Position = vec4(p.x); }';
  const source = '#version 330 core\nstruct Payload { float x; };\nfloat helper(float x);\n'
    + helper + '\nuniform float later;\nconst float another = 2.0;\n' + main + '\n';
  const result = hoistGlobals(source);
  const expected = ['struct Payload', 'float helper(float x);', helper,
    'const float another', main];
  for (let i = 1; i < expected.length; i++) assert.ok(result.indexOf(expected[i - 1]) < result.indexOf(expected[i]));
  assert.ok(result.indexOf('uniform float later;') < result.indexOf(helper));
  assert.equal((result.match(/uniform float later;/g) || []).length, 1);
  valid(result);
  assert.equal((result.match(/#version/g) || []).length, 1);
  assert.ok(result.startsWith('#version 330 core\n'));
  assert.throws(() => hoistGlobals('void main() {}'), /Missing shader version/);
  assert.throws(() => hoistGlobals('#version 330\nvoid main() {'), /Unbalanced shader braces/);
});

test('normalization produces deterministic numeric line IDs without computer paths', () => {
  const graph = { files: [
    { name: 'entry.vert', logicalName: 'root/main.vert' },
    { name: 'entry.frag', logicalName: 'root/main.frag' },
    { name: 'include_0001.glsl', logicalName: 'shared/math.h' }
  ] };
  const input = '#version 330 core\n#extension GL_GOOGLE_include_directive : require\n'
    + '#line 12 "/mnt/c/Users/Private/we-shaders-random/include_0001.glsl"\n'
    + 'uniform float value;\n#line 3 "C:\\Users\\Private\\entry.vert"\nvoid main() {}\n';
  const first = normalizeLines(input, graph);
  const second = normalizeLines(input.replace('/mnt/c/Users/Private/we-shaders-random', '/mnt/d/other/location'), graph);
  assert.deepEqual(first, second);
  assert.match(first.source, /#line 12 3/);
  assert.match(first.source, /#line 3 1/);
  assert.doesNotMatch(first.source, /Private|\/mnt\/|C:|GL_GOOGLE_include_directive/);
  assert.deepEqual(first.sourceMap, [{ id: 0, name: 'bridge', logicalName: 'LiveShell shader bridge', generated: true },
    ...graph.files.map((entry, i) => ({ id: i + 1, ...entry }))]);
  assert.throws(() => normalizeLines('#version 330\n#line 1 "/unknown/unexpected.glsl"\n', graph), /Unexpected compiler source path/);
});

test('real GLSL preserves function calls in global initializers and declaration order', () => {
  const source = '#version 330 core\nstruct Payload { float x; };\n'
    + 'float helper(Payload p, float values[2]) { return p.x + values[0]; }\n'
    + 'Payload payload = Payload(2.0);\nfloat values[2] = float[2](3.0, 4.0);\n'
    + 'float initialized = helper(payload, values);\nfloat dependent = initialized + 1.0;\n'
    + 'void main() { gl_Position = vec4(dependent); }\n';
  valid(source);
  const hoisted = hoistGlobals(source);
  valid(hoisted);
  const declarations = ['struct Payload', 'Payload payload =', 'float values[2] =',
    'float initialized =', 'float dependent ='];
  for (let i = 1; i < declarations.length; i++) {
    assert.ok(hoisted.indexOf(declarations[i - 1]) < hoisted.indexOf(declarations[i]));
  }
});

test('real GLSL preserves overload visibility at each original function definition', () => {
  const source = '#version 330 core\nfloat over(float x) { return x; }\n'
    + 'float caller() { return over(1); }\n'
    + 'vec2 over(int x) { return vec2(x); }\nfloat initialized = 0.0;\n'
    + 'uniform float independent;\n'
    + 'void main() { gl_Position = vec4(caller() + initialized + independent); }\n';
  valid(source);
  const result = hoistGlobals(source);
  valid(result);
  assert.ok(result.indexOf('float over(float') < result.indexOf('float caller()'));
  assert.ok(result.indexOf('float caller()') < result.indexOf('vec2 over(int'));
  assert.ok(result.indexOf('vec2 over(int') < result.indexOf('float initialized ='));
  assert.ok(result.indexOf('uniform float independent;') < result.indexOf('float over(float'));
});

test('real GLSL preserves binding type, identifier array size and initializer dependencies', () => {
  const source = '#version 330 core\nfloat earlier() { return 1.0; }\n'
    + 'const int COUNT = 2;\nuniform float weights[COUNT];\n'
    + 'struct Payload { float value; };\nuniform Payload custom;\n'
    + 'const float DEFAULT_VALUE = 3.0;\nuniform float initialized = DEFAULT_VALUE;\n'
    + 'uniform float independent;\n'
    + 'void main() { gl_Position = vec4(earlier() + weights[0] + custom.value + initialized + independent); }\n';
  valid(source);
  const result = hoistGlobals(source);
  valid(result);
  const order = ['float earlier()', 'const int COUNT', 'uniform float weights[COUNT];',
    'struct Payload', 'uniform Payload custom;', 'const float DEFAULT_VALUE',
    'uniform float initialized = DEFAULT_VALUE;', 'void main()'];
  for (let i = 1; i < order.length; i++) {
    assert.ok(result.indexOf(order[i - 1]) < result.indexOf(order[i]), order[i] + ' moved ahead of its dependency');
  }
  assert.ok(result.indexOf('uniform float independent;') < result.indexOf('float earlier()'));
});

test('real GLSL diagnostics retain original numeric source and line after hoisting', () => {
  const source = '#version 330 core\n#line 20 1\nfloat helper() { return 1.0; }\n'
    + 'uniform Missing later;\nvoid main() {}\n';
  const original = validate(source);
  const normalized = validate(normalizeLines(source,
    { files: [{ name: 'entry.vert', logicalName: 'authored/main.vert' }] }).source);
  assert.notEqual(original.status, 0);
  assert.notEqual(normalized.status, 0);
  assert.match(original.diagnostic, /ERROR: 1:21:/);
  assert.match(normalized.diagnostic, /ERROR: 1:21:/);
  // A builtin binding with a numeric invalid size actually moves to the front;
  // retain the diagnostic oracle for a moved chunk as well as custom types.
  const movable = source.replace('uniform Missing later;', 'uniform float later[0];');
  const moved = hoistGlobals(movable);
  assert.ok(moved.indexOf('uniform float later[0];') < moved.indexOf('float helper()'));
  const movedDiagnostic = validate(moved);
  assert.notEqual(movedDiagnostic.status, 0);
  assert.match(movedDiagnostic.diagnostic, /ERROR: 1:21:/);
  const included = '#version 330 core\n#line 40 "include_0001.glsl"\n'
    + 'float helper() { return 1.0; }\nuniform Missing later;\nvoid main() {}\n';
  const result = validate(normalizeLines(included, { files: [
    { name: 'entry.vert', logicalName: 'authored/main.vert' },
    { name: 'entry.frag', logicalName: 'authored/main.frag' },
    { name: 'include_0001.glsl', logicalName: 'authored/library.h' }
  ] }).source);
  assert.notEqual(result.status, 0);
  assert.match(result.diagnostic, /ERROR: 3:41:/);
});

// The scratch root is owned by this test; the marker verifies prepareShaderPair's
// success and failure cleanup never removes a caller's sibling file.
const scratchRoot = fs.mkdtempSync(path.join(os.tmpdir(), 'ls-shader-compile-test-'));
const marker = path.join(scratchRoot, 'caller-owned.txt');
fs.writeFileSync(marker, 'preserve me');
function prepared(vertexSource, library = {}, options = {}) {
  try {
    return prepareShaderPair({
      vertex: { name: 'authored/main.vert', source: vertexSource },
      fragment: { name: 'authored/main.frag', source: 'void main() { gl_FragColor = vec4(1.0); }\n' },
      readInclude: name => Object.hasOwn(library, name) ? { name, source: library[name] } : null,
      scratchRoot, ...options
    });
  } finally {
    assert.equal(fs.readFileSync(marker, 'utf8'), 'preserve me');
    assert.deepEqual(fs.readdirSync(scratchRoot), ['caller-owned.txt']);
  }
}
try {
  test('link prunes absent texture resolutions only when the fragment leaves the lanes unread', () => {
    const vertex = `attribute vec3 a_Position;
attribute vec2 a_TexCoord;
varying vec4 packedUv;
uniform vec4 g_Texture2Resolution;
void main() {
  gl_Position = vec4(a_Position, 1.0);
  packedUv = vec4(a_TexCoord, a_TexCoord);
  packedUv.z *= g_Texture2Resolution.z / g_Texture2Resolution.x;
  packedUv.w *= g_Texture2Resolution.w / g_Texture2Resolution.y;
}`;
    const fragment = name => ({ name: 'authored/main.frag', source:
      'varying vec4 packedUv;\nvoid main() { gl_FragColor = vec4(packedUv.' + name + ', 0.0, 1.0); }' });
    const options = { reflect: true, maxStageBytes: 192 * 1024, fragment: fragment('xy') };
    const original = prepared(vertex, {}, options);
    assert.match(original.reflection, /^g_Texture2Resolution:/m);
    const optimized = prepared(vertex, {}, { ...options, missingTextureSlots: [2] });
    assert.doesNotMatch(optimized.reflection, /^g_Texture2Resolution:/m);
    assert.equal(optimized.fragment, original.fragment);
    assert.equal(optimized.vertex.split('\n').length, original.vertex.split('\n').length);
    assert.equal(optimized.vertexSha256, createHash('sha256').update(optimized.vertex).digest('hex'));
    assert.deepEqual(optimized.sources, original.sources);
    const live = prepared(vertex, {}, { ...options, fragment: fragment('yz'), missingTextureSlots: [2] });
    assert.match(live.reflection, /^g_Texture2Resolution:/m);
    assert.match(live.vertex, /packedUv\s*\.\s*z\s*\*=/);
  });

  test('link retries expand scalar pow operands in the failing stage only', () => {
    const vertex = 'void main() { gl_Position = vec4(pow(2.0, 3.0)); }\n';
    const authored = 'uniform float exponent;\n' +
      'void main() { gl_FragColor = pow(vec4(pow(vec2(.2, .5), exponent), .3, .8), exponent)' +
      ' + vec4(pow(.7, vec3(exponent)), 0.0); }\n';
    const options = { reflect: true, maxStageBytes: 192 * 1024, fragment: { name: 'authored/main.frag', source: authored } };
    const linked = prepared(vertex, {}, options);
    assert.equal(linked.vertex, prepared(vertex).vertex);
    assert.match(linked.fragment, /vec2 lsCompatPow\(vec2 x,float y\)/);
    assert.match(linked.fragment, /vec3 lsCompatPow\(float x,vec3 y\)/);
    assert.match(linked.fragment, /vec4 lsCompatPow\(vec4 x,float y\)/);
    assert.match(linked.reflection, /exponent: .*type 1406/);
    assert.equal(linked.sources[1].sha256, createHash('sha256').update(authored).digest('hex'));
    const sameShape = prepared(vertex, {}, { ...options, fragment: { ...options.fragment,
      source: 'void main() { gl_FragColor = pow(vec4(.8), vec4(.5)); }\n' } });
    assert.doesNotMatch(sameShape.fragment, /lsCompatPow/);
  });

  const narrowingVertex = 'void main() { gl_Position = vec4(1.0); }\n';
  function linkedFragment(source) {
    return prepared(narrowingVertex, {}, {
      reflect: true, maxStageBytes: 192 * 1024, fragment: { name: 'authored/main.frag', source }
    });
  }

  test('link retries lower scalar HLSL remainder, unsigned literals, and integer masks', () => {
    const source = `uniform float coordinate;
void main() {
  uint bin = coordinate % 32;
  uint nextBin = (bin + 1) % 32;
  uint untouched = (bin + 3u) % 32u;
  int first = step(0.5, coordinate);
  int second = step(0.25, coordinate);
  bool upper = coordinate > 0.5;
  bool lower = coordinate < 0.5;
  first *= upper; second *= lower;
  gl_FragColor = vec4(float(bin + nextBin + untouched), float(first + second), 0.0, 1.0);
}
`;
    const result = linkedFragment(source);
    assert.match(result.fragment, /bin\s*=\s*uint\(lsCompatFmod\(coordinate, float\(32\)\)\)/);
    assert.match(result.fragment, /nextBin\s*=\s*\(bin\s*\+\s*1u\)\s*%\s*32u/);
    assert.match(result.fragment, /untouched\s*=\s*\(bin\s*\+\s*3u\)\s*%\s*32u/);
    assert.match(result.fragment, /first\s*=\s*int\(step\(/);
    assert.match(result.fragment, /first\s*\*=\s*int\(upper\);\s*second\s*\*=\s*int\(lower\);/);
    assert.equal(result.vertex, prepared(narrowingVertex).vertex);
    assert.equal(result.sources[1].sha256, createHash('sha256').update(source).digest('hex'));
  });

  test('link retries narrow a plain assignment to the leading two components', () => {
    const source = 'uniform vec4 sourceColor;\nvoid main() {\n'
      + '  vec2 target;\n  target = sourceColor;\n  gl_FragColor = vec4(target, sourceColor.zw);\n}\n';
    const result = linkedFragment(source);
    assert.match(result.fragment, /target\s*=\s*(?:vec2\s*\(\s*sourceColor\s*\)|(?:sourceColor|\(\s*sourceColor\s*\))\s*\.\s*xy)\s*;/);
    assert.match(result.fragment, /ls_FragColor\s*=\s*vec4\s*\(\s*target\s*,\s*sourceColor\.zw\s*\)/);
    assert.equal(result.vertex, prepared(narrowingVertex).vertex);
    assert.equal(result.sources[1].sha256, createHash('sha256').update(source).digest('hex'));
    assert.match(result.reflection, /sourceColor: .*type 8b52/);
  });

  test('link retries replicate scalars and narrow an arithmetic assignment', () => {
    const source = 'uniform float gain;\nuniform vec4 resolution;\nvoid main() {\n'
      + '  vec2 amount = gain * gain * 60.0;\n  amount /= resolution;\n'
      + '  gl_FragColor = vec4(amount, resolution.zw);\n}\n';
    const result = linkedFragment(source);
    assert.match(result.fragment, /amount\s*=\s*vec2\(gain\s*\*\s*gain\s*\*\s*60\.0\)/);
    assert.match(result.fragment, /amount\s*\/=\s*vec2\(resolution\)/);
    assert.match(result.reflection, /resolution: .*type 8b52/);
  });

  test('link retries replicate literal initializers in comma-separated vector declarations', () => {
    const vertex = '#include "vectors.h"\n'
      + 'void main() { gl_Position = vectorFixture(); }\n';
    const include = `vec4 vectorFixture() {
  vec2 a = .25, b = vec2(.5, .75), c = -0.5;
  vec3 d = vec3(vec2(0.2, 0.3), 0.4), e = /* keep the lane count */ 1e-2;
  vec4 f = 1.0, g = vec4(d, 1.0);
  return vec4(a + b + c, e.x, f.w) + g;
}
`;
    const library = { 'vectors.h': include };
    const original = prepared(vertex, library);
    const linked = prepared(vertex, library, { reflect: true, maxStageBytes: 192 * 1024 });
    const declarationLines = source => source.split('\n').filter(line => /^\s*vec[234]\s+[adf]\s*=/.test(line))
      .map(line => line.replace(/\s/g, ''));
    const expected = declarationLines(original.vertex)
      .map(line => line.replace('a=.25', 'a=vec2(.25)').replace('c=-0.5', 'c=vec2(-0.5)')
        .replace('1e-2;', 'vec3(1e-2);').replace('f=1.0', 'f=vec4(1.0)'));
    assert.equal(expected.length, 3);
    assert.deepEqual(declarationLines(linked.vertex), expected);
    assert.equal(linked.vertex.split('\n').length, original.vertex.split('\n').length);
    assert.deepEqual(linked.vertex.match(/^#line .+$/gm), original.vertex.match(/^#line .+$/gm));
    assert.deepEqual(linked.sources, original.sources);
    assert.equal(linked.fragment, original.fragment);
  });

  test('link retries refuse comma-separated vector repairs on a line with another statement', () => {
    const source = 'void main() {\n'
      + '  vec2 a = 0.5, b = vec2(1.0); float unrelated = 1.0;\n'
      + '  gl_FragColor = vec4(a + b, unrelated, 1.0);\n}\n';
    assert.throws(() => linkedFragment(source), /Shader linking failed:[\s\S]*cannot convert/);
  });

  test('link retries narrow known floating mix endpoints and preserve alpha', () => {
    const source = 'uniform vec4 rgba;\nuniform vec3 rgb;\nuniform float amount;\nvoid main() {\n'
      + '  vec4 result = rgba;\n  result.rgb = mix(rgba, rgb, amount);\n'
      + '  gl_FragColor = result;\n}\n';
    const result = linkedFragment(source);
    assert.match(result.fragment, /result\.rgb\s*=\s*mix\(vec3\(rgba\),\s*rgb,\s*amount\)/);
    assert.match(result.fragment, /ls_FragColor\s*=\s*result/);
    assert.equal(result.sources[1].sha256, createHash('sha256').update(source).digest('hex'));
    assert.throws(() => linkedFragment(source.replace('float amount', 'bvec3 amount')),
      /Shader linking failed:[\s\S]*no matching overloaded function found/);
  });

  test('link retries match the vertex width for an unused fragment input', () => {
    const vertex = 'varying vec2 coordinates;\n'
      + 'void main() { coordinates = vec2(0.5); gl_Position = vec4(1.0); }\n';
    const source = 'varying vec4 coordinates;\n'
      + '#if USE_COORDINATES\nvoid main() { gl_FragColor = vec4(coordinates.z); }\n'
      + '#else\nvoid main() { gl_FragColor = vec4(1.0); }\n#endif\n';
    const options = { reflect: true, maxStageBytes: 192 * 1024, fragment: { name: 'authored/main.frag', source } };
    const linked = prepared(vertex, {}, options);
    assert.equal(linked.vertex, prepared(vertex).vertex);
    assert.match(linked.fragment, /in\s+vec2\s+coordinates\s*;/);
    assert.equal(linked.sources[1].sha256, createHash('sha256').update(source).digest('hex'));
    assert.throws(() => prepared(vertex, {}, { ...options, combos: { USE_COORDINATES: 1 } }),
      /Shader linking failed:[\s\S]*Types must match/);
  });

  test('link retries preserve matching unused fragment inputs', () => {
    const vertex = 'varying vec4 coordinates;\n'
      + 'void main() { coordinates = vec4(0.5); gl_Position = vec4(1.0); }\n';
    const fragment = { name: 'authored/main.frag', source: 'varying vec4 coordinates;\n'
      + 'void main() { gl_FragColor = vec4(1.0); }\n' };
    const linked = prepared(vertex, {}, { reflect: true, maxStageBytes: 192 * 1024, fragment });
    assert.equal(linked.fragment, prepared(vertex, {}, { fragment }).fragment);
  });

  test('link retries retain authored types for whole fragment input reads', () => {
    const vertex = 'varying vec4 coordinates;\nvarying vec3 secondary;\n'
      + 'void main() { coordinates = vec4(0.5); secondary = vec3(0.25); gl_Position = vec4(1.0); }\n';
    const source = `varying vec2 coordinates;
varying vec2 secondary;
vec2 readUv(vec2 uv) { return uv * 0.5; }
void main() {
  vec2 uv = coordinates;
  gl_FragColor = vec4(uv + readUv(secondary), coordinates.x, 1.0);
}
`;
    const fragment = { name: 'authored/main.frag', source };
    const options = { reflect: true, maxStageBytes: 192 * 1024, fragment };
    const result = prepared(vertex, {}, options);
    assert.equal(result.vertex, prepared(vertex).vertex);
    assert.match(result.fragment, /in\s+vec4\s+coordinates\s*;/);
    assert.match(result.fragment, /in\s+vec3\s+secondary\s*;/);
    assert.match(result.fragment, /uv\s*=\s*\(coordinates\.xy\)\s*;/);
    assert.match(result.fragment, /readUv\s*\(\(secondary\.xy\)\)/);
    assert.match(result.fragment, /coordinates\.x\s*,\s*1\.0/);
    assert.equal(result.sources[1].sha256, createHash('sha256').update(source).digest('hex'));

    const shadowed = 'varying vec2 coordinates;\nvarying vec3 secondary;\n'
      + 'void main() { vec2 uv = coordinates; { vec2 coordinates = vec2(0.0); uv += coordinates; }'
      + ' gl_FragColor = vec4(uv, secondary.x, 1.0); }';
    assert.throws(() => prepared(vertex, {}, { ...options, fragment: { ...fragment, source: shadowed } }),
      /Shader linking failed:[\s\S]*Types must match/);
  });

  test('link retries keep a written fragment input local at its authored width', () => {
    const vertex = 'varying vec4 coordinates;\n'
      + 'void main() { coordinates = vec4(0.2, 0.4, 0.6, 0.8); gl_Position = vec4(1.0); }\n';
    const source = `varying vec2 coordinates;
void main() {
  coordinates.x = 1.0 - coordinates.x;
  gl_FragColor = vec4(coordinates, 0.0, 1.0);
}
`;
    const fragment = { name: 'authored/main.frag', source };
    const result = prepared(vertex, {}, { reflect: true, maxStageBytes: 192 * 1024, fragment });
    assert.equal(result.vertex, prepared(vertex, {}, { fragment }).vertex);
    assert.match(result.fragment, /\bin\s+vec4\s+coordinates\s*;/);
    const local = /\bvec2\s+([A-Za-z_]\w*)\s*=\s*coordinates\.xy\s*;/;
    assert.match(result.fragment, local);
    const [, name] = result.fragment.match(local);
    assert.match(result.fragment, new RegExp(`\\b${name}\\.x\\s*=\\s*1\\.0\\s*-\\s*${name}\\.x`));
    assert.match(result.fragment, new RegExp(`ls_FragColor\\s*=\\s*vec4\\(${name},\\s*0\\.0,\\s*1\\.0\\)`));
    assert.equal(result.sources[1].sha256, createHash('sha256').update(source).digest('hex'));
  });

  test('link retries narrow a texture initializer to the first channel', () => {
    const source = 'uniform sampler2D colorMap;\nvoid main() {\n'
      + '  float value = texSample2D(colorMap, vec2(0.5));\n'
      + '  gl_FragColor = vec4(value);\n}\n';
    const linked = linkedFragment(source);
    assert.match(linked.fragment, /value\s*=\s*\(texture\s*\(colorMap\s*,\s*vec2\s*\(0\.5\)\s*\)\s*\)\.x\s*;/);
    assert.match(linked.reflection, /colorMap: .*type 8b5e/);
  });

  test('link retries narrow a texture initializer to the leading three components', () => {
    const source = 'uniform sampler2D colorMap;\nvoid main() {\n'
      + '  vec3 rgb = texture(colorMap, vec2(0.5));\n  gl_FragColor = vec4(rgb, 1.0);\n}\n';
    const result = linkedFragment(source);
    const initializer = result.fragment.match(/\bvec3\s+rgb\s*=\s*([^;]+);/)?.[1].replace(/\s/g, '');
    assert.ok(['vec3(texture(colorMap,vec2(0.5)))', 'texture(colorMap,vec2(0.5)).xyz',
      '(texture(colorMap,vec2(0.5))).xyz'].includes(initializer), initializer);
    assert.match(result.reflection, /colorMap: .*type 8b5e/);
  });

  test('link retries narrow sampler2D coordinates for texture and textureLod', () => {
    const source = `uniform sampler2D colorMap;
uniform vec4 coordinates;
uniform vec3 lodCoordinates;
void main() {
  vec4 color = texSample2D(colorMap, coordinates);
  vec4 lodColor = texSample2DLod(colorMap, lodCoordinates, 1.0);
  gl_FragColor = color + lodColor + texture(colorMap, coordinates.zw);
}
`;
    const result = linkedFragment(source);
    assert.match(result.fragment, /texture\s*\(colorMap\s*,\s*vec2\(coordinates\)\s*\)/);
    assert.match(result.fragment, /textureLod\s*\(colorMap\s*,\s*vec2\(lodCoordinates\)\s*,\s*1\.0\s*\)/);
    assert.match(result.fragment, /texture\s*\(colorMap\s*,\s*coordinates\.zw\s*\)/);
    assert.match(result.reflection, /colorMap: .*type 8b5e/);
    assert.equal(result.sources[1].sha256, createHash('sha256').update(source).digest('hex'));
  });

  test('link retries narrow the wider subtraction operand inside a vec2 constructor', () => {
    const vertex = 'varying vec4 coordinates;\n'
      + 'void main() { coordinates = vec4(0.2, 0.4, 0.6, 0.8); gl_Position = vec4(1.0); }\n';
    const source = `varying vec4 coordinates;
void main() {
  vec2 delta = vec2(coordinates - vec2(0.1, 0.2));
  gl_FragColor = vec4(delta, coordinates.zw);
}
`;
    const fragment = { name: 'authored/main.frag', source };
    const result = prepared(vertex, {}, { reflect: true, maxStageBytes: 192 * 1024, fragment });
    assert.match(result.fragment, /vec2\s+delta\s*=\s*vec2\(vec2\(coordinates\)\s*-\s*vec2\(0\.1\s*,\s*0\.2\)\)/);
    assert.match(result.fragment, /ls_FragColor\s*=\s*vec4\(delta\s*,\s*coordinates\.zw\)/);
    assert.equal(result.vertex, prepared(vertex, {}, { fragment }).vertex);
  });

  test('link retries refuse an ambiguous sampler2D coordinate repair', () => {
    const source = 'uniform sampler2D colorMap;\nuniform vec4 coordinates;\nvoid main() {\n'
      + '  gl_FragColor = texture(colorMap, coordinates) + texture(colorMap, vec3(0.5));\n}\n';
    assert.throws(() => linkedFragment(source), /Shader linking failed:[\s\S]*'texture'\s*:\s*no matching overloaded function found/);
  });

  test('link preserves the three-component coordinate of a sampler2DShadow', () => {
    const source = 'uniform sampler2DShadow shadowMap;\nuniform vec3 coordinates;\nvoid main() {\n'
      + '  gl_FragColor = vec4(texture(shadowMap, coordinates));\n}\n';
    const result = linkedFragment(source);
    const fragment = { name: 'authored/main.frag', source };
    assert.equal(result.fragment, prepared(narrowingVertex, {}, { fragment }).fragment);
  });

  test('link retries cast an integer loop initializer and narrow a scalar-weight product', () => {
    const source = 'uniform float first;\nuniform float opacity;\nuniform vec2 wave;\n'
      + 'float weight(float value) { return value * 0.5; }\n'
      + 'void main() {\n  float result = 0.0;\n'
      + '  for (int i = first; i < 3; ++i) {\n    result += weight(opacity * wave);\n  }\n'
      + '  gl_FragColor = vec4(result);\n}\n';
    const result = linkedFragment(source);
    assert.match(result.fragment, /int i\s*=\s*int\(\s*first\s*\)/);
    assert.match(result.fragment, /weight\s*\(\s*\(\s*opacity\s*\*\s*wave\s*\)\.x\s*\)/);
  });

  test('link retries narrow an argument to a uniquely matching authored function', () => {
    const source = 'uniform vec4 sourceColor;\nfloat channelSum(vec2 value) { return value.x + value.y; }\n'
      + 'void main() {\n  float intensity = channelSum(sourceColor);\n  gl_FragColor = vec4(intensity);\n}\n';
    const result = linkedFragment(source);
    assert.match(result.fragment, /channelSum\s*\(\s*(?:vec2\s*\(\s*sourceColor\s*\)|(?:sourceColor|\(\s*sourceColor\s*\))\s*\.\s*xy)\s*\)/);
    assert.match(result.reflection, /sourceColor: .*type 8b52/);
  });

  test('link retries refuse narrowing when distinct authored overloads match', () => {
    const source = 'uniform vec4 sourceColor;\nfloat channelSum(vec2 value) { return value.x; }\n'
      + 'float channelSum(vec3 value) { return value.z; }\n'
      + 'void main() {\n  float intensity = channelSum(sourceColor);\n  gl_FragColor = vec4(intensity);\n}\n';
    assert.throws(() => linkedFragment(source), /Shader linking failed:[\s\S]*'channelSum'\s*:\s*no matching overloaded function found/);
  });

  test('link retries refuse narrowing when an error line contains two candidate assignments', () => {
    const source = 'uniform vec4 sourceColor;\nvoid main() {\n'
      + '  vec2 first;\n  vec2 second;\n  first = sourceColor; second = sourceColor;\n'
      + '  gl_FragColor = vec4(first, second);\n}\n';
    assert.throws(() => linkedFragment(source), /Shader linking failed:[\s\S]*cannot convert/);
  });

  test('WSL accepts multiline comments around include keywords and operands', () => {
    for (const directive of ['#include /* across\nlines */ "shared.h"',
      '# /* across\nlines */ include "shared.h"']) {
      const result = prepared(directive + '\nvoid main() { gl_Position = vec4(included); }\n',
        { 'shared.h': 'const float included = 1.0;\n' });
      valid(result.vertex);
      assert.match(result.vertex, /included\s*=\s*1\.0/);
    }
    assert.throws(() => prepared('# /* across\nlines */ version 330 core\nvoid main() {}\n'), /Forbidden #version/);
  });

  test('WSL stages BOM and Unicode logical names while preserving original source hashes', () => {
    const source = '\ufeff#include "共有/色 values.h"\nvoid main() { gl_Position = vec4(included); }\n';
    const included = '\ufeffconst float included = 1.0;\n';
    const result = prepared(source, { '共有/色 values.h': included }, {
      vertex: { name: '著者/main vertex.vert', source }
    });
    valid(result.vertex);
    assert.doesNotMatch(result.vertex, /bad token|\uFEFF|共有/);
    assert.equal(result.sources[0].sha256, createHash('sha256').update(source).digest('hex'));
    assert.equal(result.sources[0].bytes, Buffer.byteLength(source));
    assert.equal(result.sources[2].sha256, createHash('sha256').update(included).digest('hex'));
    assert.equal(result.sourceMap[1].logicalName, '著者/main vertex.vert');
    assert.equal(result.sourceMap[3].logicalName, '共有/色 values.h');
  });

  test('WSL normalizes boolean combo defaults and overrides to zero and one', () => {
    const source = '// [COMBO] {"combo":"ENABLED","default":true}\n'
      + '#if ENABLED\nconst float selected = 1.0;\n#else\nconst float selected = 0.0;\n#endif\n'
      + 'void main() { gl_Position = vec4(selected); }\n';
    const defaults = prepared(source);
    const override = prepared(source, {}, { combos: { ENABLED: false } });
    assert.deepEqual(defaults.combos, { ENABLED: 1 });
    assert.deepEqual(override.combos, { ENABLED: 0 });
    assert.match(defaults.vertex, /selected\s*=\s*1\.0/);
    assert.match(override.vertex, /selected\s*=\s*0\.0/);
    valid(defaults.vertex);
    valid(override.vertex);
  });

  test('active included log10 declarations keep their authored implementation', () => {
    const source = '#include "math.h"\n'
      + '#if AUTHORED\nvoid main() { gl_Position = vec4(log10(10.0)); }\n'
      + '#else\nconst float selected = log10(10.0);\n'
      + 'void main() { gl_Position = vec4(selected); }\n#endif\n';
    const library = { 'math.h': '#if AUTHORED\n#define HELPER log10\n'
      + 'highp float HELPER(float x);\n'
      + 'highp float HELPER /* still the authored helper */ (float x) { return x * 2.0; }\n#endif\n' };
    const authored = prepared(source, library, { combos: { AUTHORED: 1 } });
    assert.match(authored.vertex, /float log10\s*\(float x\)\s*\{\s*return x\s*\*\s*2\.0/);
    assert.doesNotMatch(authored.vertex, /#define log10/);
    const fallback = prepared(source, library, { combos: { AUTHORED: 0 } });
    assert.match(fallback.vertex, /#define log10\(x\) \(log2\(x\)\*0\.301029995663981\)/);
    assert.doesNotMatch(fallback.vertex, /float log10/);
    assert.doesNotMatch(fallback.fragment, /#define log10/);
    valid(authored.vertex);
    valid(fallback.vertex);
  });

  test('WSL preprocessing accepts inactive missing includes and rejects active missing includes', () => {
    const inactive = prepared('#if 0\n#include "absent.h"\n#endif\nvoid main() { gl_Position = vec4(0.0); }\n');
    assert.deepEqual(inactive.missingIncludes, [{ name: 'missing_0001.glsl', logicalName: 'absent.h' }]);
    assert.doesNotMatch(inactive.vertex, /#include|absent/);
    assert.throws(() => prepared('#include "absent.h"\nvoid main() {}\n'), /Shader preprocessing failed \(vert\)/);
  });

  test('WSL preprocessing handles guarded cyclic includes and later uniform declarations', () => {
    const result = prepared('#include "a.h"\nuniform float later;\nvoid main() { gl_Position = vec4(helper()); }\n', {
      'a.h': '#ifndef AUTHORED_A\n#define AUTHORED_A\n#include "b.h"\nfloat helper() { return later; }\n#endif\n',
      'b.h': '#ifndef AUTHORED_B\n#define AUTHORED_B\n#include "a.h"\n#endif\n'
    });
    assert.equal((result.vertex.match(/float helper\s*\([^)]*\)\s*\{/g) || []).length, 1);
    assert.ok(result.vertex.indexOf('uniform float later') < result.vertex.search(/float helper\s*\([^)]*\)\s*\{/));
    valid(result.vertex);
    assert.doesNotMatch(result.vertex, /#include|\/mnt\/|we-shaders-/);
    assert.equal(result.sourceMap.length, 5);
    assert.equal(result.vertexSha256, createHash('sha256').update(result.vertex).digest('hex'));
    assert.equal(result.fragmentSha256, createHash('sha256').update(result.fragment).digest('hex'));
    assert.match(result.fragment, /ls_FragColor\s*=/);
  });

  test('WSL preprocessing uses combo defaults and caller overrides deterministically', () => {
    const source = '// [COMBO] {"combo":"Render_Mode","default":1}\n'
      + '#if Render_Mode == 1\nconst float selected = 1.0;\n#else\nconst float selected = 2.0;\n#endif\n'
      + 'void main() { gl_Position = vec4(selected); }\n';
    const defaults = prepared(source);
    const override = prepared(source, {}, { combos: { Render_Mode: 2 } });
    assert.deepEqual(defaults.combos, { Render_Mode: 1 });
    assert.deepEqual(override.combos, { Render_Mode: 2 });
    assert.match(defaults.vertex, /selected\s*=\s*1\.0/);
    assert.match(override.vertex, /selected\s*=\s*2\.0/);
    assert.deepEqual(prepared(source), defaults);
    assert.notEqual(defaults.vertexSha256, override.vertexSha256);
    assert.throws(() => prepared(source, {}, { combos: { Render_Mode: Infinity } }), /Invalid shader combo value/);
  });
} finally {
  fs.unlinkSync(marker);
  fs.rmdirSync(scratchRoot);
}

if (failures) process.exitCode = 1;
else console.log('we_shader_compile tests passed');
