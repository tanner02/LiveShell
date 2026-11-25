'use strict';
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const crypto = require('node:crypto');
const { openPackage } = require('../tools/we_package.cjs');
const scratch = path.resolve(__dirname, '../work/package-tests');
fs.mkdirSync(scratch, { recursive: true });
const fixture = fs.mkdtempSync(path.join(scratch, 'reader-'));
let serial = 0;
function u32(n) { const b = Buffer.alloc(4); b.writeUInt32LE(n); return b; }
function str(s) { const b = Buffer.from(s); return Buffer.concat([u32(b.length), b]); }
function pkg(entries, payload = Buffer.alloc(0)) {
  return Buffer.concat([str('PKGV0019'), u32(entries.length),
    ...entries.flatMap(e => [str(e.name), u32(e.offset), u32(e.length)]), payload]);
}
function save(bytes) {
  const file = path.join(fixture, String(serial++) + '.pkg');
  fs.writeFileSync(file, bytes);
  return file;
}
function safeName(name) {
  assert(!name.startsWith('/') && !name.split(/[\\/]/).some(p => !p || p === '..' || p === '.'));
  return name.replace(/\\/g, '/');
}
function reject(bytes, pattern, options) {
  const originalOpen = fs.openSync, originalClose = fs.closeSync;
  let opened = 0, closed = 0;
  const file = save(bytes);
  fs.openSync = (...args) => { const fd = originalOpen(...args); opened++; return fd; };
  fs.closeSync = (...args) => { closed++; return originalClose(...args); };
  try { assert.throws(() => openPackage(file, safeName, options), pattern); }
  finally { fs.openSync = originalOpen; fs.closeSync = originalClose; }
  assert.equal(opened, closed, 'Construction failure must close its descriptor');
}
try {
  const bytes = pkg([{ name: 'scene.json', offset: 0, length: 2 },
    { name: 'empty', offset: 2, length: 0 }], Buffer.from('{}'));
  const file = save(bytes), archive = openPackage(file, safeName);
  assert.equal(archive.version, 'PKGV0019');
  assert.equal(archive.size, bytes.length);
  assert.deepEqual(archive.entries[0], { name: 'scene.json', offset: 0, length: 2 });
  assert.equal(archive.read('scene.json', 2).toString(), '{}');
  assert.equal(archive.read('SCENE.JSON', 2).toString(), '{}');
  assert.equal(archive.read('empty', 0).length, 0);
  assert.equal(archive.read('missing', 0), undefined);
  assert.throws(() => archive.read('scene.json', 1), /read limit/);
  for (const limit of [-1, NaN, Infinity, 1.5, undefined])
    assert.throws(() => archive.read('scene.json', limit), /read limit/);
  assert.equal(archive.sha256(), crypto.createHash('sha256').update(bytes).digest('hex'));
  archive.close(); archive.close();
  assert.throws(() => archive.read('scene.json', 2), /closed/);
  assert.throws(() => archive.read('missing', 2), /closed/);
  assert.throws(() => archive.sha256(), /closed/);

  // A large sparse payload must not be loaded while reading the index or one member.
  const sparseOffset = 96 * 1024 * 1024;
  const sparseHeader = pkg([{ name: 'tail', offset: sparseOffset, length: 4 }]);
  const sparseFile = save(sparseHeader), sparseFd = fs.openSync(sparseFile, 'r+');
  fs.writeSync(sparseFd, Buffer.from('tail'), 0, 4, sparseHeader.length + sparseOffset);
  fs.closeSync(sparseFd);
  const originalRead = fs.readSync, originalReadFile = fs.readFileSync;
  let totalRead = 0;
  fs.readSync = (...args) => { assert(args[3] <= 1024 * 1024); const n = originalRead(...args); totalRead += n; return n; };
  fs.readFileSync = () => { throw Error('Whole-file reads prohibited'); };
  try {
    const sparse = openPackage(sparseFile, safeName);
    try { assert.equal(sparse.read('tail', 4).toString(), 'tail'); }
    finally { sparse.close(); }
    assert(totalRead < 1024, 'Only index and requested member should be read');
  } finally { fs.readSync = originalRead; fs.readFileSync = originalReadFile; }

  reject(pkg([{ name: 'unused', offset: 3, length: 0 }], Buffer.from('{}')), /range invalid/);
  reject(pkg([{ name: 'unused', offset: 0, length: 3 }], Buffer.from('{}')), /range invalid/);
  reject(pkg([{ name: 'unused', offset: 0xffffffff, length: 0xffffffff }]), /range invalid/);
  reject(pkg([{ name: '../escape', offset: 0, length: 0 }]), /assertion/i);
  reject(pkg([{ name: 'a', offset: 0, length: 0 }, { name: 'A', offset: 0, length: 0 }]), /Duplicate/);
  reject(pkg([{ name: 'a/b', offset: 0, length: 0 }, { name: 'a\\b', offset: 0, length: 0 }]), /Duplicate/);
  let validated = [];
  const validatedArchive = openPackage(file, name => { validated.push(name); return safeName(name); });
  assert.deepEqual(validated, ['scene.json', 'empty']); validatedArchive.close();

  reject(Buffer.alloc(0), /Truncated/);
  reject(Buffer.concat([str('NOPE'), u32(0)]), /PKGV/);
  reject(Buffer.concat([str('PKGV'), u32(100001)]), /Too many/);
  reject(Buffer.concat([u32(65537)]), /Oversized/);
  reject(Buffer.concat([str('PKGV'), u32(1), u32(65537)]), /Oversized/);
  reject(Buffer.concat([str('PKGV'), u32(1), str('a'), u32(0)]), /Truncated/);
  reject(bytes, /index exceeds/, { maxIndexBytes: 16 });
  reject(bytes, /file exceeds/, { maxFileBytes: bytes.length - 1 });
  for (const options of [{ maxFileBytes: 1024 ** 3 + 1 }, { maxIndexBytes: 16 * 1024 ** 2 + 1 },
    { maxFileBytes: -1 }, { maxIndexBytes: 1.5 }])
    assert.throws(() => openPackage(file, safeName, options), /Invalid package/);
  assert.throws(() => openPackage(fixture, safeName), /regular file|EISDIR/);

  const truncateFile = save(bytes), truncated = openPackage(truncateFile, safeName);
  fs.truncateSync(truncateFile, bytes.length - 1);
  assert.throws(() => truncated.read('scene.json', 2), /changed/);
  assert.throws(() => truncated.sha256(), /changed/); truncated.close();
  const changeFile = save(bytes), changed = openPackage(changeFile, safeName);
  const time = new Date(Date.now() + 5000); fs.utimesSync(changeFile, time, time);
  assert.throws(() => changed.read('scene.json', 2), /changed/); changed.close();

  // Check partial-read loops, unexpected EOF, and mutation during an operation.
  const partial = openPackage(file, safeName);
  fs.readSync = (fd, buffer, offset, length, position) => originalRead(fd, buffer, offset, Math.min(1, length), position);
  try { assert.equal(partial.read('scene.json', 2).toString(), '{}'); }
  finally { fs.readSync = originalRead; }
  fs.readSync = () => 0;
  try { assert.throws(() => partial.read('scene.json', 2), /Truncated/); }
  finally { fs.readSync = originalRead; partial.close(); }
  const duringFile = save(bytes), during = openPackage(duringFile, safeName);
  fs.readSync = (...args) => {
    const n = originalRead(...args); fs.utimesSync(duringFile, time, time); return n;
  };
  try { assert.throws(() => during.sha256(), /changed/); }
  finally { fs.readSync = originalRead; during.close(); }
  console.log('File-backed PKGV reader checks passed.');
} finally {
  for (const name of fs.readdirSync(fixture)) fs.unlinkSync(path.join(fixture, name));
  fs.rmdirSync(fixture);
}
