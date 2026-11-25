'use strict';
const assert = require('node:assert/strict');
const { test } = require('node:test');
const { dropUnusedTextureResolutionWrites } = require('../tools/we_shader_unused_varying.cjs');

const ratio = '    uv.z *= g_Texture2Resolution.z / g_Texture2Resolution.x;';
const divide = '    uv.w /= g_Texture2Resolution.y;';
const pair = '    uv.zw = vec2(uv.x * g_Texture2Resolution.z / g_Texture2Resolution.x, ' +
  'uv.y * g_Texture2Resolution.w / g_Texture2Resolution.y);';
const vertex = (writes = ratio, output = 'out vec4 uv;') => [
  '#version 330 core',
  'uniform vec4 g_Texture2Resolution;',
  'in vec2 a_TexCoord;',
  output,
  '#line 1 2',
  'void main() {',
  '    uv = a_TexCoord.xyxy;',
  writes,
  '    gl_Position = vec4(a_TexCoord, 0., 1.);',
  '}',
].join('\n');
const fragment = (expr = 'vec4(uv.xy, 0., 1.)', input = 'in vec4 uv;') =>
  `#version 330 core\n${input}\nout vec4 color;\nvoid main() { color = ${expr}; }`;
const drop = (source, counterpart = fragment(), slots = [2]) =>
  dropUnusedTextureResolutionWrites(source, counterpart, new Set(slots));
const blanks = statement => statement.replace(/[^;\r\n]/g, ' ');

test('drops complete dead writes with authored ratios and plain divisors', () => {
  const source = vertex(ratio + '\n' + divide);
  assert.equal(drop(source), vertex(blanks(ratio) + '\n' + blanks(divide)));
  assert.equal(drop(source, fragment(), [3]), source);
});

test('drops a dead pair constructed from disjoint varying lanes and one missing resolution', () => {
  const source = vertex(pair);
  assert.equal(drop(source), vertex(blanks(pair)));
  assert.equal(drop(source, fragment(), []), source);
  assert.equal(drop(source, fragment('vec4(uv.b)')), source);
  const withVertexRead = vertex(pair + '\n    gl_Position.x = uv.q;');
  assert.equal(drop(withVertexRead), withVertexRead);
});

test('keeps pair writes with unproven source lanes or extra expressions', () => {
  for (const write of [pair.replace('uv.x', 'uv.b'), pair.replace('uv.zw', 'uv.zz'),
    pair.replace('uv.x', 'f(uv.x)'), pair.replace('g_Texture2Resolution.y', 'g_Texture3Resolution.y'),
    pair.replace('uv.y', 'uv.y + uv.x')]) {
    const source = vertex(write);
    assert.equal(drop(source), source);
  }
});

test('conservatively keeps the writes supplying a resolution pair', () => {
  const prior = '    uv.x *= g_Texture2Resolution.x;';
  const source = vertex(prior + '\n' + pair);
  assert.equal(drop(source, fragment('vec4(1.0)')), vertex(prior + '\n' + blanks(pair)));
});

test('preserves line mappings and comments inside a removed statement', () => {
  const source = vertex('    uv.z /* lane */ *=\r\n#line 8 2\n    g_Texture2Resolution.z; // saved');
  const result = vertex('         /* lane */   \r\n#line 8 2\n' + ' '.repeat(26) + '; // saved');
  assert.equal(drop(source), result);
});

test('preserves live lanes across differently spelled swizzles and stages', () => {
  const source = vertex(ratio + '\n' + divide);
  assert.equal(drop(source, fragment('vec4(uv.b)')), vertex(ratio + '\n' + blanks(divide)));
  const withVertexRead = vertex(ratio + '\n    gl_Position.x = uv.p;');
  assert.equal(drop(withVertexRead), withVertexRead);
});

test('transitively preserves lanes read by retained compound writes', () => {
  const both = '    uv.zw *= g_Texture2Resolution.zw / g_Texture2Resolution.xy;';
  const source = vertex(ratio + '\n' + both);
  assert.equal(drop(source, fragment('vec4(uv.w)')), source);
});

test('declines bare reads, indexing, aliases, shadowing and non-simple interfaces', () => {
  const source = vertex();
  for (const expr of ['uv', 'vec4(uv[2])']) assert.equal(drop(source, fragment(expr)), source);
  for (const input of ['layout(location = 1) in vec4 uv;', 'in vec4 uv[1];',
    'in InputBlock { vec4 uv; } inputData;', 'in vec4 uv; vec4 f(vec4 uv) { return uv; }']) {
    assert.equal(drop(source, fragment(undefined, input)), source);
  }
  const namedBlock = vertex(ratio, 'out OutputBlock { vec4 uv; };');
  assert.equal(drop(namedBlock), namedBlock);
  for (const text of ['    helper(uv);', '    float x = uv[2];', '    { vec4 uv; }',
    '    { vec4 g_Texture2Resolution; }']) {
    const candidate = vertex(ratio + '\n' + text);
    assert.equal(drop(candidate), candidate);
  }
});

test('declines compound writes in expressions, nested blocks and unknown preprocessing', () => {
  const statement = ratio.trim();
  for (const text of [
    '    if (true) ' + statement,
    '    if (true) { ' + statement + ' }',
    '    for (; true; uv.z *= g_Texture2Resolution.z) break;',
    '    uv.z *= f(g_Texture2Resolution.z);',
    '    uv.z *= g_Texture2Resolution.z, gl_Position.x = 1.;',
    '#define ALIAS uv.z\n' + statement,
  ]) {
    const source = vertex(text);
    assert.equal(drop(source), source);
  }
});
