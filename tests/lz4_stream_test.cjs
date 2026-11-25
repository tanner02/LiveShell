'use strict';

const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const { decodeLz4ToFile } = require('../tools/we_lz4_stream.cjs');
const { lz4 } = require('../tools/import_we.cjs');

const scratchRoot = path.resolve(__dirname, '../work');
fs.mkdirSync(scratchRoot, { recursive: true });
const scratch = fs.mkdtempSync(path.join(scratchRoot, 'lz4-stream-test-'));
let serial = 0;
function output() { return path.join(scratch, 'output-' + serial++); }
function extension(length) {
  const bytes = [];
  while (length >= 255) { bytes.push(255); length -= 255; }
  bytes.push(length);
  return Buffer.from(bytes);
}
function sequence(literals, offset, matchLength) {
  const hasMatch = offset !== undefined;
  const match = hasMatch ? matchLength - 4 : 0;
  const chunks = [Buffer.from([(Math.min(literals.length, 15) << 4) | Math.min(match, 15)])];
  if (literals.length >= 15) chunks.push(extension(literals.length - 15));
  chunks.push(literals);
  if (hasMatch) {
    const distance = Buffer.alloc(2);
    distance.writeUInt16LE(offset);
    chunks.push(distance);
    if (match >= 15) chunks.push(extension(match - 15));
  }
  return Buffer.concat(chunks);
}
function compare(input, size, expected) {
  const file = output();
  assert.equal(decodeLz4ToFile(input, size, file), size);
  const bytes = fs.readFileSync(file);
  assert.deepEqual(bytes, lz4(input, size));
  if (expected) assert.deepEqual(bytes, expected);
}
function rejected(input, size, pattern, max) {
  const file = output();
  assert.throws(() => decodeLz4ToFile(input, size, file, max), pattern);
  assert.equal(fs.existsSync(file), false, 'failed decode must remove its output');
}

try {
  compare(Buffer.alloc(0), 0);
  compare(Buffer.from([0]), 0);
  for (const size of [1, 14, 15, 16, 269, 270, 1024]) {
    const bytes = Buffer.from(Array.from({ length: size }, (_, i) => i % 251));
    compare(sequence(bytes), size, bytes);
  }
  compare(sequence(Buffer.from('a'), 1, 200000), 200001, Buffer.alloc(200001, 97));
  compare(sequence(Buffer.from('abc'), 3, 196700), 196703);
  const largeLiteral = Buffer.from(Array.from({ length: 70000 }, (_, i) => (i * 73 + (i >>> 8)) & 255));
  compare(sequence(largeLiteral, 65535, 180000), 250000);
  compare(Buffer.concat([
    sequence(Buffer.from('abcd'), 4, 32),
    sequence(Buffer.from('0123456789'), 7, 90000),
    sequence(Buffer.from('tail')),
  ]), 90050);

  rejected(Buffer.from([0xf0]), 20, /Truncated.*length/);
  rejected(Buffer.from([0xf0, 255]), 1024, /Truncated.*length/);
  rejected(Buffer.from([0xf0, 255, 255]), 20, /length exceeds/);
  rejected(Buffer.from([0x20, 65]), 2, /Truncated.*literals/);
  rejected(Buffer.from([0x10, 65, 1]), 10, /Truncated.*offset/);
  rejected(Buffer.from([0x10, 65, 0, 0]), 10, /backreference/);
  rejected(Buffer.from([0x10, 65, 2, 0]), 10, /backreference/);
  rejected(Buffer.from([0x1f, 65, 1, 0]), 100, /Truncated.*length/);
  rejected(Buffer.from([0x1f, 65, 1, 0, 255]), 25, /length exceeds/);
  rejected(sequence(Buffer.from('a'), 1, 4), 4, /match exceeds/);
  rejected(sequence(Buffer.from('abc')), 4, /size mismatch/);
  rejected(sequence(Buffer.from('abc')), 2, /exceeds/);
  rejected(Buffer.alloc(0), 11, /exceeds limit/, 10);
  for (const size of [-1, NaN, Infinity, 1.5, Number.MAX_SAFE_INTEGER + 1]) {
    rejected(Buffer.alloc(0), size, /size.*invalid/);
  }
  for (const max of [-1, NaN, 1.5]) rejected(Buffer.alloc(0), 0, /output limit/, max);
  rejected(new Uint8Array(0), 0, /must be a Buffer/);

  const existing = output();
  fs.writeFileSync(existing, 'keep');
  assert.throws(() => decodeLz4ToFile(Buffer.from([0]), 0, existing), /EEXIST/);
  assert.equal(fs.readFileSync(existing, 'utf8'), 'keep');

  const originalWrite = fs.writeSync;
  try {
    let writes = 0;
    fs.writeSync = (fd, buffer, offset, length) => {
      assert.ok(buffer.length <= 65536);
      writes++;
      return originalWrite(fd, buffer, offset, Math.min(length, 137));
    };
    compare(sequence(Buffer.from('abc'), 3, 150000), 150003);
    assert.ok(writes > 1000, 'partial writes must be retried');
    fs.writeSync = () => { throw new Error('simulated write failure'); };
    rejected(sequence(Buffer.from('a'), 1, 70000), 70001, /simulated write failure/);
    fs.writeSync = () => 0;
    rejected(sequence(Buffer.from('a')), 1, /invalid progress/);
  } finally { fs.writeSync = originalWrite; }

  const originalAlloc = Buffer.alloc;
  try {
    const input = sequence(Buffer.from('x'), 1, 2 * 1024 * 1024);
    Buffer.alloc = (size, ...args) => {
      assert.ok(size <= 65536, 'decoder must not allocate a full decoded buffer');
      return originalAlloc(size, ...args);
    };
    const file = output();
    decodeLz4ToFile(input, 2 * 1024 * 1024 + 1, file);
    assert.equal(fs.statSync(file).size, 2 * 1024 * 1024 + 1);
  } finally { Buffer.alloc = originalAlloc; }

  console.log('LZ4 streaming tests passed');
} finally {
  for (const name of fs.readdirSync(scratch)) fs.unlinkSync(path.join(scratch, name));
  fs.rmdirSync(scratch);
}
