'use strict';

const fs = require('node:fs');

const WINDOW_BYTES = 65536;
const DEFAULT_MAX_BYTES = 512 * 1024 * 1024;

// Decode one raw LZ4 block. Only the compressed input, a history window, and a
// fixed-size pending write buffer are retained in memory.
function decodeLz4ToFile(inputBuffer, expectedBytes, outputFile, maxBytes = DEFAULT_MAX_BYTES) {
  if (!Buffer.isBuffer(inputBuffer)) throw new TypeError('LZ4 input must be a Buffer');
  if (!Number.isSafeInteger(maxBytes) || maxBytes < 0) throw new Error('Invalid LZ4 output limit');
  if (!Number.isSafeInteger(expectedBytes) || expectedBytes < 0 || expectedBytes > maxBytes) {
    throw new Error('LZ4 expected output size exceeds limit or is invalid');
  }
  if (typeof outputFile !== 'string' || !outputFile.length) throw new TypeError('LZ4 output file path is required');

  const history = Buffer.alloc(WINDOW_BYTES);
  const pending = Buffer.alloc(WINDOW_BYTES);
  let source = 0, decoded = 0, pendingBytes = 0, fd, created = false;

  function flush() {
    let written = 0;
    while (written < pendingBytes) {
      const count = fs.writeSync(fd, pending, written, pendingBytes - written);
      if (!Number.isInteger(count) || count <= 0 || count > pendingBytes - written) {
        throw new Error('LZ4 output write made invalid progress');
      }
      written += count;
    }
    pendingBytes = 0;
  }

  function extendedLength(initial, allowance, label) {
    let length = initial;
    if (length > allowance) throw new Error('LZ4 ' + label + ' exceeds output size');
    if (initial === 15) {
      let extra;
      do {
        if (source >= inputBuffer.length) throw new Error('Truncated LZ4 ' + label + ' length');
        extra = inputBuffer[source++];
        // Subtraction bounds every addition, including malicious extension runs.
        if (extra > allowance - length) throw new Error('LZ4 ' + label + ' length exceeds output size');
        length += extra;
      } while (extra === 255);
    }
    return length;
  }

  try {
    fd = fs.openSync(outputFile, 'wx');
    created = true;
    while (source < inputBuffer.length) {
      const token = inputBuffer[source++];
      const literals = extendedLength(token >>> 4, expectedBytes - decoded, 'literal');
      if (literals > inputBuffer.length - source) throw new Error('Truncated LZ4 literals');
      let remaining = literals;
      while (remaining > 0) {
        const position = decoded & (WINDOW_BYTES - 1);
        const count = Math.min(remaining, WINDOW_BYTES - position, WINDOW_BYTES - pendingBytes);
        inputBuffer.copy(history, position, source, source + count);
        inputBuffer.copy(pending, pendingBytes, source, source + count);
        source += count;
        decoded += count;
        pendingBytes += count;
        remaining -= count;
        if (pendingBytes === WINDOW_BYTES) flush();
      }
      if (source === inputBuffer.length) break;
      if (inputBuffer.length - source < 2) throw new Error('Truncated LZ4 offset');
      const offset = inputBuffer.readUInt16LE(source);
      source += 2;
      if (!offset || offset > decoded) throw new Error('Invalid LZ4 backreference offset');
      if (expectedBytes - decoded < 4) throw new Error('LZ4 match exceeds output size');
      const length = extendedLength(token & 15, expectedBytes - decoded - 4, 'match') + 4;
      // Read and replace one byte at a time so overlapping references and ring
      // wrap use the bytes just produced, as required by the LZ4 block format.
      for (let i = 0; i < length; i++) {
        const byte = history[(decoded - offset) & (WINDOW_BYTES - 1)];
        history[decoded & (WINDOW_BYTES - 1)] = byte;
        pending[pendingBytes++] = byte;
        decoded++;
        if (pendingBytes === WINDOW_BYTES) flush();
      }
    }
    if (decoded !== expectedBytes) throw new Error('LZ4 decoded size mismatch');
    flush();
    fs.closeSync(fd);
    fd = undefined;
    return decoded;
  } catch (error) {
    if (fd !== undefined) {
      try { fs.closeSync(fd); } catch (_) { /* Preserve the original failure. */ }
    }
    if (created) {
      try { fs.unlinkSync(outputFile); } catch (cleanupError) {
        if (cleanupError.code !== 'ENOENT') {
          error.message += '; could not remove partial output: ' + cleanupError.message;
        }
      }
    }
    throw error;
  }
}

module.exports = { decodeLz4ToFile };
