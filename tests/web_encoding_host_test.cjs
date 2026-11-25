'use strict';
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const vm = require('node:vm');

const source = fs.readFileSync(path.join(__dirname, '../src/liveshell_web_boot.hpp'), 'utf8')
  .split('R"LSWEB(')[1].split(')LSWEB"')[0];
const context = vm.createContext({});
vm.runInContext(source, context);
const { atob, btoa, DOMException, TextEncoder: WebTextEncoder, TextDecoder: WebTextDecoder } = context;
const invalid = error => error instanceof DOMException && error.name === 'InvalidCharacterError' && error.code === 5;
assert(vm.runInContext('window.atob === atob && window.btoa === btoa', context));
for (const [bytes, encoded] of [
  ['', ''], ['f', 'Zg=='], ['fo', 'Zm8='], ['foo', 'Zm9v'], ['fooba', 'Zm9vYmE='],
  ['\x00\x01\xff', 'AAH/'], ['\xe9\xaa\xf8', '6ar4'],
]) {
  assert.equal(btoa(bytes), encoded);
  assert.equal(atob(encoded), bytes);
  assert.equal(atob(encoded.replace(/=*$/, '')), bytes);
}
assert.equal(atob(' Z\tm\n9\fv\r '), 'foo');
assert.equal(atob('Z h =\t='), 'f', 'Forgiving decode discards trailing non-data bits');
assert.equal(atob(' \r\n\t\f'), '');
assert.equal(atob({ toString: () => 'Zm9v' }), 'foo');
assert.equal(btoa(null), 'bnVsbA==');
for (const text of ['A', 'Zg=', 'AAAA=', 'A===', 'AA=A', '==', '__8=', '+-4=', 'Zg\u000b==', 'Zg\xa0==', '\ufeffZg=='])
  assert.throws(() => atob(text), invalid);
for (const text of ['\u0100', '你好', '🚀', '\ud800']) assert.throws(() => btoa(text), invalid);
for (const fn of [atob, btoa]) {
  assert.throws(() => fn(), error => error.name === 'TypeError');
  assert.throws(() => fn(Symbol()), error => error.name === 'TypeError');
}

const all = Buffer.alloc(256);
for (let i = 0; i < all.length; i++) all[i] = i;
assert.equal(btoa(all.toString('latin1')), all.toString('base64'));
assert.deepEqual(Buffer.from(atob(all.toString('base64')), 'latin1'), all);
const large = Buffer.alloc(2_500_003).fill(all);
const encoded = large.toString('base64');
assert.equal(btoa(large.toString('latin1')), encoded);
assert.deepEqual(Buffer.from(atob(encoded), 'latin1'), large);
assert.throws(() => atob('A'.repeat(8 * 1024 * 1024 + 1)), error => error.name === 'RangeError');
assert.throws(() => btoa('a'.repeat(6 * 1024 * 1024 + 1)), error => error.name === 'RangeError');
console.log('Web Base64 encoding, forgiving input, exception and size tests passed.');

assert(vm.runInContext('window.TextEncoder === TextEncoder && window.TextDecoder === TextDecoder', context));
const encoder = new WebTextEncoder();
const decoder = new WebTextDecoder();
assert.equal(encoder.encoding, 'utf-8');
assert.equal(decoder.encoding, 'utf-8');
assert.equal(decoder.fatal, false);
assert.equal(decoder.ignoreBOM, false);
assert.deepEqual([...encoder.encode()], []);
for (const input of ['', null, { toString: () => 'é' }, 'A¢é界🚀\u0000\ud800X\udc00\ufeff']) {
  const expectedBytes = new TextEncoder().encode(input);
  assert.deepEqual([...encoder.encode(input)], [...expectedBytes]);
  assert.equal(decoder.decode(expectedBytes), new TextDecoder().decode(expectedBytes));
}
assert.throws(() => encoder.encode(Symbol()), { name: 'TypeError' });
for (const capacity of [0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15]) {
  const text = 'Aé界🚀\ud800!';
  const actual = new Uint8Array(17).fill(0xff);
  const expected = actual.slice();
  const result = encoder.encodeInto(text, actual.subarray(1, capacity + 1));
  assert.deepEqual({ ...result }, new TextEncoder().encodeInto(text, expected.subarray(1, capacity + 1)));
  assert.deepEqual(actual, expected);
}
for (const destination of [undefined, [], new Uint8ClampedArray(4), new Uint16Array(4),
  { [Symbol.toStringTag]: 'Uint8Array' }])
  assert.throws(() => encoder.encodeInto('é', destination), { name: 'TypeError' });
assert.throws(() => encoder.encodeInto(), { name: 'TypeError' });
const shared = new SharedArrayBuffer(2);
assert.equal(encoder.encodeInto('é', new Uint8Array(shared)).written, 2);
assert.equal(decoder.decode(shared), 'é');

for (const label of ['utf-8', 'UTF8', 'UNICODE-1-1-UTF-8', 'unicode11utf8', 'unicode20utf8', 'x-unicode20utf8'])
  assert.equal(new WebTextDecoder(` \t\r${label}\f\n`).encoding, 'utf-8');
for (const label of ['', 'utf-16', 'latin1', '\vutf8', 'utf8\u00a0', '\ufeffutf8', null])
  assert.throws(() => new WebTextDecoder(label), { name: 'RangeError' });
const padded = Uint8Array.of(0xff, 0xc3, 0xa9, 0xff);
assert.equal(decoder.decode(new DataView(padded.buffer, 1, 2)), 'é');
assert.equal(decoder.decode(padded.subarray(1, 3)), 'é');
assert.equal(decoder.decode(Uint8Array.of(65).buffer), 'A');
assert.equal(decoder.decode(), '');
for (const input of ['text', null, [65], { buffer: padded.buffer, byteOffset: 1, byteLength: 2 }])
  assert.throws(() => decoder.decode(input), { name: 'TypeError' });
assert.throws(() => decoder.decode(new ArrayBuffer(0, { maxByteLength: 4 })), { name: 'TypeError' });
assert.throws(() => encoder.encodeInto('a', new Uint8Array(new ArrayBuffer(1, { maxByteLength: 4 }))),
  { name: 'TypeError' });
const detached = new ArrayBuffer(1);
const detachedBytes = new Uint8Array(detached), detachedView = new DataView(detached);
detached.transfer();
for (const input of [detached, detachedBytes, detachedView]) assert.equal(decoder.decode(input), '');
assert.deepEqual({ ...encoder.encodeInto('a', detachedBytes) }, { read: 0, written: 0 });

const streamBytes = encoder.encode('\ufeffAé界🚀\ufeff');
for (const data of [streamBytes, Uint8Array.of(0x80, 0xef, 0xbb, 0xbf),
  Uint8Array.of(0xe0, 0x9f, 0x80, 0xed, 0xa0, 0x80, 0xf4, 0x90, 0x80, 0x80),
  Uint8Array.of(0xe2, 0x82, 65, 0xf0, 0x9f)]) {
  for (const ignoreBOM of [false, true]) {
    const expected = new TextDecoder('utf-8', { ignoreBOM }).decode(data);
    for (let split = 0; split <= data.length; split++) {
      const streamed = new WebTextDecoder('utf-8', { ignoreBOM });
      const text = streamed.decode(data.subarray(0, split), { stream: true }) +
        streamed.decode(data.subarray(split), { stream: true }) + streamed.decode();
      assert.equal(text, expected);
      assert.equal(streamed.decode(streamBytes), ignoreBOM ? '\ufeffAé界🚀\ufeff' : 'Aé界🚀\ufeff');
    }
  }
}
const mutable = Uint8Array.of(0xc3);
assert.equal(decoder.decode(mutable, { stream: true }), '');
mutable[0] = 0xff;
assert.equal(decoder.decode(Uint8Array.of(0xa9)), 'é');
const fatal = new WebTextDecoder('utf-8', { fatal: true });
assert.equal(fatal.fatal, true);
assert.equal(fatal.decode(Uint8Array.of(0xe2, 0x82), { stream: true }), '');
assert.throws(() => fatal.decode(), { name: 'TypeError' });
assert.throws(() => fatal.decode(Uint8Array.of(0xff), { stream: true }), { name: 'TypeError' });
assert.equal(fatal.decode(streamBytes), 'Aé界🚀\ufeff');
assert.throws(() => fatal.decode(Uint8Array.of(0xed, 0xa0, 0x80)), { name: 'TypeError' });
assert.throws(() => encoder.encode('é'.repeat(4 * 1024 * 1024 + 1)), { name: 'RangeError' });
assert.throws(() => decoder.decode(new Uint8Array(8 * 1024 * 1024 + 1)), { name: 'RangeError' });
console.log('Web UTF-8 encoding, destination views, streaming and decoding tests passed.');
