'use strict';
const assert = require('node:assert/strict');
const { createHash } = require('node:crypto');
const { collectShaderGraph } = require('../tools/we_shader_graph.cjs');

function graph(source, library = {}, options = {}) {
  return collectShaderGraph({ vertex: { name: 'root/main.vert', source },
    fragment: { name: 'root/main.frag', source: 'void main() {}\n' },
    readInclude: name => Object.hasOwn(library, name) ? { name, source: library[name] } : null,
    ...options });
}
{
  const source = '// #include "ignored.h"\r\n/* #include "also_ignored.h" */\r\n'
    + 'const char* text = "#include \\\"fake.h\\\"";\r\n'
    + '# include /* comment */ "global.h" // trailing comment\r\nvoid main() {}\r\n';
  const result = graph(source, { 'global.h': '#include "nested.h"\n', 'nested.h': 'float value;\n' });
  assert.equal(result.files.length, 4);
  assert.equal(result.vertex, source.replace('"global.h"', '"include_0001.glsl"'));
  assert.equal(result.files[2].source, '#include "include_0002.glsl"\n');
  assert.equal(result.sources[0].sha256, createHash('sha256').update(source).digest('hex'));
  assert.equal(result.sources[0].bytes, Buffer.byteLength(source));
  assert.equal(result.files[2].sha256, createHash('sha256').update('#include "nested.h"\n').digest('hex'));
}
{
  const result = graph('#if 0\n#include "missing.h"\n#endif\n#include "exists.h"\n', { 'exists.h': 'float value;\n' });
  assert.deepEqual(result.missing, [{ name: 'missing_0001.glsl', logicalName: 'missing.h' }]);
  assert.match(result.vertex, /#if 0\n#include "missing_0001.glsl"\n#endif/);
  assert.ok(!result.files.some(file => file.name === 'missing_0001.glsl'));
}
{
  let calls = 0;
  const library = { 'a.h': '#ifndef A\n#define A\n#include "b.h"\n#endif\n',
    'b.h': '#ifndef B\n#define B\n#include "a.h"\n#endif\n' };
  const result = graph('#include "a.h"\n#include "a.h"\n', {}, {
    readInclude(name) { calls++; return { name, source: library[name] }; }
  });
  assert.equal(calls, 3);
  assert.equal(result.files.length, 4);
  assert.match(result.files[3].source, /#include "include_0001.glsl"/);
  assert.equal(graph('#include "a.h"\n', { 'a.h': '#include "a.h"\n' }).files.length, 3);
}
{
  const calls = [];
  const result = graph('#include "z-alias.h"\n#include "a-alias.h"\n#include "z-alias.h"\n', {}, {
    readInclude(name, from) { calls.push([name, from]); return { name: 'canonical/shared.h', source: 'float shared;\n' }; }
  });
  assert.equal(result.files.length, 3);
  assert.equal(calls.length, 2);
  assert.equal((result.vertex.match(/include_0001.glsl/g) || []).length, 3);
  assert.throws(() => graph('#include "a.h"\n#include "b.h"\n', {}, {
    readInclude(name) { return { name: 'same.h', source: name }; }
  }), /Conflicting bytes/);
  assert.throws(() => graph('#include "self.h"\n', {}, {
    readInclude() { return { name: 'root/main.vert', source: 'different' }; }
  }), /Conflicting bytes/);
}
{
  const seen = [];
  const result = graph('#include "a.h"\n#include "b.h"\n', {}, {
    readInclude(name, from) {
      seen.push([name, from]);
      if (name === 'a.h' || name === 'b.h') return { name, source: '#include "common.h"\n' };
      return { name: from === 'a.h' ? 'a/common.h' : 'b/common.h', source: 'float value;\n' };
    }
  });
  assert.equal(result.files.length, 6);
  assert.ok(seen.some(([name, from]) => name === 'common.h' && from === 'b.h'));
}
{
  for (const path of ['/absolute.h', '../up.h', 'a/../b.h', 'a\\b.h', 'C:/x.h', 'a//b.h',
    './a.h', 'a\t.h', 'a/.', 'con.h', 'a./x.h', 'a /x.h']) {
    assert.throws(() => graph(`#include "${path}"\n`), /logical name/);
  }
  for (const operand of ['<system.h>', 'INCLUDE_NAME', '"a.h" extra', '']) {
    assert.throws(() => graph(`#include ${operand}\n`), /quoted literal/);
  }
  for (const directive of ['#version 330\n', '# extension GL_test : enable\n', '#ver\\\nsion 330\n']) {
    assert.throws(() => graph(directive), /Forbidden/);
  }
  assert.throws(() => graph('#include "a.h"\n', { 'a.h': '#if 0\n#extension GL_test : enable\n#endif\n' }), /Forbidden/);
  assert.throws(() => graph('#include "a.h"\n', {}, { readInclude() { throw new Error('reader failure'); } }), /reader failure/);
  assert.throws(() => graph('#include "a.h"\n', {}, { readInclude() { return undefined; } }), /or null/);
}
{
  const result = graph('#include "水 波/é😀.h"\n', { '水 波/é😀.h': 'float unicode_value;\n' });
  assert.equal(result.files[2].logicalName, '水 波/é😀.h');
  assert.equal(result.vertex, '#include "include_0001.glsl"\n');
  assert.throws(() => graph('#include "' + '界'.repeat(342) + '.h"\n'), /logical name/);
  assert.throws(() => graph('#include "ok.h"\n', {}, {
    readInclude() { return { name: '\ud800.h', source: 'float value;' }; }
  }), /logical name/);
}
{
  assert.throws(() => graph(Buffer.from([0xc0, 0x80])), /UTF-8/);
  assert.throws(() => graph('\ud800'), /UTF-8/);
  assert.throws(() => graph('a\0b'), /NUL/);
  assert.throws(() => graph('', {}, { maxFiles: 1 }), /maxFiles/);
  assert.throws(() => graph('x'.repeat(40), {}, { maxFileBytes: 20 }), /maxFileBytes/);
  assert.throws(() => graph('x'.repeat(40), {}, { maxBytes: 45 }), /maxBytes/);
  assert.throws(() => graph('#include "a.h"\n', { 'a.h': 'x' }, { maxFiles: 2 }), /maxFiles/);
  assert.throws(() => graph('', {}, { maxBytes: Infinity }), /positive safe integer/);
  const source = '\ufeff// Unicode: 日本語\r\nvoid main() {}\r\n';
  assert.equal(graph(Buffer.from(source)).vertex, source);
}
{
  const source = '#include "z.h"\n#include "a.h"\n';
  const library = { 'a.h': '// A\n', 'z.h': '// Z\n' };
  const first = graph(source, library);
  assert.deepEqual(first, graph(source, library));
  assert.equal(first.files[2].logicalName, 'a.h');
  assert.match(first.vertex, /^#include "include_0002.glsl"/);
  assert.equal(graph('#include \\\n"a.h"\n', library).vertex, '#include \\\n"include_0001.glsl"\n');
  assert.equal(graph('#include "a.h"\rvoid main() {}\r', library).vertex,
    '#include "include_0001.glsl"\rvoid main() {}\r');
}
{
  for (const source of ['#include /* across\nlines */ "共有/色 values.h"\n',
    '# /* across\nlines */ include "共有/色 values.h"\n']) {
    const result = graph(source, { '共有/色 values.h': 'float included;\n' });
    assert.equal(result.files[2].logicalName, '共有/色 values.h');
    assert.equal(result.vertex, source.replace('共有/色 values.h', 'include_0001.glsl'));
  }
  for (const source of ['# /* across\nlines */ version 330\n',
    '# /* across\nlines */ extension GL_test : enable\n']) {
    assert.throws(() => graph(source), /Forbidden/);
  }
  const source = '\ufeff#include "共享 library.h"\n';
  const result = graph(source, { '共享 library.h': '\ufefffloat included;\n' });
  assert.equal(result.vertex, '\ufeff#include "include_0001.glsl"\n');
  assert.equal(result.files[2].source, '\ufefffloat included;\n');
  assert.equal(result.sources[0].sha256, createHash('sha256').update(source).digest('hex'));
  assert.throws(() => graph('#include "\ud800.h"\n'), /UTF-8|logical name/);
  assert.throws(() => graph('#include "' + 'a'.repeat(1025) + '"\n'), /logical name/);
}
console.log('we_shader_graph tests passed');
