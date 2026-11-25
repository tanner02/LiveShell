'use strict';
const fs = require('node:fs');
const crypto = require('node:crypto');

const FILE_LIMIT = 1024 * 1024 * 1024;
const INDEX_LIMIT = 16 * 1024 * 1024;
const CHUNK_SIZE = 1024 * 1024;
function check(ok, message) { if (!ok) throw Error(message); }
function cap(value, fallback, label) {
  if (value === undefined) return fallback;
  check(Number.isSafeInteger(value) && value >= 0 && value <= fallback, 'Invalid package ' + label);
  return value;
}

// The descriptor owns all reads, including the digest; archive payloads stay on disk.
function openPackage(file, validateName, options = {}) {
  check(typeof validateName === 'function', 'Package path validator required');
  const maxFileBytes = cap(options.maxFileBytes, FILE_LIMIT, 'file limit');
  const maxIndexBytes = cap(options.maxIndexBytes, INDEX_LIMIT, 'index limit');
  let fd = fs.openSync(file, fs.constants.O_RDONLY | (fs.constants.O_NONBLOCK || 0));
  try {
    const initial = fs.fstatSync(fd, { bigint: true });
    check(initial.isFile(), 'Package is not a regular file');
    check(initial.size <= BigInt(maxFileBytes), 'Package file exceeds limit');
    const size = Number(initial.size);
    function unchanged() {
      check(fd !== undefined, 'Package is closed');
      const current = fs.fstatSync(fd, { bigint: true });
      check(current.isFile() && current.size === initial.size &&
        current.mtimeNs === initial.mtimeNs && current.ino === initial.ino &&
        current.dev === initial.dev, 'Package file changed');
    }
    function exact(buffer, position) {
      check(Number.isSafeInteger(position) && position >= 0 &&
        position <= size && buffer.length <= size - position, 'Truncated package binary');
      let done = 0;
      while (done < buffer.length) {
        const n = fs.readSync(fd, buffer, done, Math.min(CHUNK_SIZE, buffer.length - done), position + done);
        check(n > 0, 'Truncated package binary');
        done += n;
      }
      return buffer;
    }
    let position = 0;
    function indexBytes(n) {
      check(Number.isSafeInteger(n) && n >= 0 && position <= maxIndexBytes &&
        n <= maxIndexBytes - position, 'Package index exceeds limit');
      check(position <= size && n <= size - position, 'Truncated package index');
      const b = exact(Buffer.alloc(n), position);
      position += n;
      return b;
    }
    function u32() { return indexBytes(4).readUInt32LE(); }
    function string() {
      const n = u32();
      check(n <= 65536, 'Oversized package index string');
      return indexBytes(n).toString('utf8');
    }
    const version = string();
    check(/^PKGV/.test(version), 'Invalid PKGV header');
    const count = u32();
    check(count <= 100000, 'Too many package entries');
    const entries = [], byName = new Map(), names = new Set();
    for (let i = 0; i < count; i++) {
      const name = validateName(string());
      check(typeof name === 'string' && name.length > 0, 'Invalid package path');
      const key = name.toLowerCase();
      check(!names.has(key), 'Duplicate package path');
      names.add(key);
      const entry = Object.freeze({ name, offset: u32(), length: u32() });
      entries.push(entry);
      byName.set(key, entry);
    }
    const base = position, payloadSize = size - base;
    for (const entry of entries) {
      check(entry.offset <= payloadSize && entry.length <= payloadSize - entry.offset,
        'Package entry range invalid');
    }
    unchanged();
    return Object.freeze({
      version, entries: Object.freeze(entries), size,
      read(name, maxBytes) {
        unchanged();
        const entry = byName.get(String(name).toLowerCase());
        if (!entry) return undefined;
        check(Number.isSafeInteger(maxBytes) && maxBytes >= 0, 'Invalid package read limit');
        check(entry.length <= maxBytes, 'Package member exceeds read limit: ' + name);
        const result = exact(Buffer.alloc(entry.length), base + entry.offset);
        unchanged();
        return result;
      },
      sha256() {
        unchanged();
        const hash = crypto.createHash('sha256');
        const chunk = Buffer.alloc(Math.min(CHUNK_SIZE, size));
        for (let offset = 0; offset < size; offset += chunk.length) {
          const bytes = chunk.subarray(0, Math.min(chunk.length, size - offset));
          exact(bytes, offset);
          hash.update(bytes);
        }
        unchanged();
        return hash.digest('hex');
      },
      close() {
        if (fd !== undefined) {
          const closing = fd;
          fd = undefined;
          fs.closeSync(closing);
        }
      }
    });
  } catch (error) {
    if (fd !== undefined) fs.closeSync(fd);
    throw error;
  }
}

module.exports = { openPackage };
