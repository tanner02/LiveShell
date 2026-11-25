'use strict';

const MAX_AXIS = 2048;
const MAX_IMAGE_BYTES = 16 * 1024 * 1024;
const HEADER_BYTES = 14;
const END_MARKER = Buffer.from([0, 0, 0, 0, 0, 0, 0, 1]);

function encodeQoi(pixels, width, height) {
  if (!Buffer.isBuffer(pixels) ||
      !Number.isInteger(width) || width < 1 || width > MAX_AXIS ||
      !Number.isInteger(height) || height < 1 || height > MAX_AXIS ||
      pixels.length !== width * height * 4 || pixels.length > MAX_IMAGE_BYTES) {
    throw new RangeError('Invalid RGBA image for QOI');
  }

  // Keep raw RGBA whenever the header, chunks, and marker cannot beat its size.
  const chunkLimit = pixels.length - END_MARKER.length - 1;
  if (chunkLimit <= HEADER_BYTES) return null;
  const output = Buffer.allocUnsafe(pixels.length - 1);
  output.write('qoif', 0, 'ascii');
  output.writeUInt32BE(width, 4);
  output.writeUInt32BE(height, 8);
  output[12] = 4;
  output[13] = 0;

  const index = new Uint32Array(64);
  let previous = 0x000000ff;
  let run = 0;
  let cursor = HEADER_BYTES;
  for (let offset = 0; offset < pixels.length; offset += 4) {
    const pixel = pixels.readUInt32BE(offset);
    if (pixel === previous) {
      run++;
      if (run === 62 || offset + 4 === pixels.length) {
        if (cursor === chunkLimit) return null;
        output[cursor++] = 0xc0 | (run - 1);
        run = 0;
      }
      continue;
    }
    if (run) {
      if (cursor === chunkLimit) return null;
      output[cursor++] = 0xc0 | (run - 1);
      run = 0;
    }

    const r = pixels[offset];
    const g = pixels[offset + 1];
    const b = pixels[offset + 2];
    const a = pixels[offset + 3];
    const slot = (r * 3 + g * 5 + b * 7 + a * 11) & 63;
    if (index[slot] === pixel) {
      if (cursor === chunkLimit) return null;
      output[cursor++] = slot;
    } else {
      index[slot] = pixel;
      if (a === (previous & 255)) {
        const dr = ((r - (previous >>> 24) + 128) & 255) - 128;
        const dg = ((g - ((previous >>> 16) & 255) + 128) & 255) - 128;
        const db = ((b - ((previous >>> 8) & 255) + 128) & 255) - 128;
        const drg = dr - dg;
        const dbg = db - dg;
        if (dr >= -2 && dr <= 1 && dg >= -2 && dg <= 1 && db >= -2 && db <= 1) {
          if (cursor === chunkLimit) return null;
          output[cursor++] = 0x40 | ((dr + 2) << 4) | ((dg + 2) << 2) | (db + 2);
        } else if (dg >= -32 && dg <= 31 && drg >= -8 && drg <= 7 && dbg >= -8 && dbg <= 7) {
          if (cursor + 2 > chunkLimit) return null;
          output[cursor++] = 0x80 | (dg + 32);
          output[cursor++] = ((drg + 8) << 4) | (dbg + 8);
        } else {
          if (cursor + 4 > chunkLimit) return null;
          output[cursor++] = 0xfe;
          output[cursor++] = r;
          output[cursor++] = g;
          output[cursor++] = b;
        }
      } else {
        if (cursor + 5 > chunkLimit) return null;
        output[cursor++] = 0xff;
        output.writeUInt32BE(pixel, cursor);
        cursor += 4;
      }
    }
    previous = pixel;
  }

  END_MARKER.copy(output, cursor);
  return Buffer.from(output.subarray(0, cursor + END_MARKER.length));
}

module.exports = { encodeQoi };
