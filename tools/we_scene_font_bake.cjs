'use strict';

const fs = require('node:fs');
const path = require('node:path');
const { spawnSync } = require('node:child_process');
const { fontAssetKey } = require('./we_text.cjs');

const FONT_LIMIT = 16 * 1024 * 1024;
const MAX_ATTEMPTS = 16;
const SCRIPT = path.join(__dirname, 'bake_font_atlas.py');
const SYSTEM_FONTS = new Map([
  ['systemfont_segoe', 'segoeui.ttf'],
  ['systemfont_segoeui', 'segoeui.ttf'],
  ['systemfont_arial', 'arial.ttf'],
  ['systemfont_cambria', 'cambria.ttc'],
  ['systemfont_comicsans', 'comic.ttf'],
]);

function readSystemFont(file) {
  const windows = process.env.WINDIR;
  if (process.platform !== 'win32' || !windows || !path.isAbsolute(windows)) {
    throw Error('Windows system fonts require WINDIR');
  }
  const source = path.join(windows, 'Fonts', file);
  const stat = fs.lstatSync(source);
  if (!stat.isFile() || stat.size <= 0 || stat.size > FONT_LIMIT) {
    throw Error('Windows system font must be a regular file of at most 16 MiB');
  }
  return fs.readFileSync(source);
}

function bakeFontBytes(data, extension, scratch, extraCodes = []) {
  if (!Buffer.isBuffer(data) || data.length === 0 || data.length > FONT_LIMIT) {
    throw Error('Font data must contain 1 byte to 16 MiB');
  }
  const temp = fs.mkdtempSync(path.join(path.resolve(scratch), 'font-'));
  const source = path.join(temp, 'font' + extension);
  const output = path.join(temp, 'atlas');
  fs.writeFileSync(source, data, { flag: 'wx' });

  const args = [SCRIPT, source, '--out', output, '--em', '40'];
  if (extraCodes.length) {
    const codesFile = path.join(temp, 'extra-codepoints.json');
    fs.writeFileSync(codesFile, JSON.stringify(extraCodes), { flag: 'wx' });
    args.push('--extra-codepoints', codesFile);
  }
  const python = process.platform === 'win32' ? 'python' : 'python3';
  const result = spawnSync(python, args, {
    encoding: 'utf8', timeout: 30000, maxBuffer: 64 * 1024, windowsHide: true, shell: false,
  });
  if (result.error) throw result.error;
  if (result.status !== 0) {
    const detail = result.stderr.trim().split(/\r?\n/).pop();
    throw Error(detail || 'Font baker exited with ' + (result.signal || result.status));
  }
  return { metricsFile: path.join(output, 'metrics.json'), rgbaFile: path.join(output, 'raw.rgba') };
}

function createSceneFontBaker({ read, scratch }) {
  const cache = new Map();

  function supports(reference) {
    return fontAssetKey(reference) !== undefined || SYSTEM_FONTS.has(reference);
  }

  function key(reference) {
    const systemFile = SYSTEM_FONTS.get(reference);
    return systemFile ? '\0' + systemFile : fontAssetKey(reference);
  }

  function bake(reference, extraCodes = []) {
    const systemFile = SYSTEM_FONTS.get(reference);
    const face = key(reference);
    if (face === undefined) throw Error('Unsupported scene font reference');
    if (!cache.has(face) && cache.size >= MAX_ATTEMPTS) throw Error('Scene font baking is limited to 16 attempted faces');
    const attempts = cache.get(face) ?? new Map();
    cache.set(face, attempts);
    const request = extraCodes.join(',');

    const previous = attempts.get(request);
    if (previous) {
      if (previous.error) throw previous.error;
      return previous.files;
    }
    try {
      const data = systemFile ? readSystemFont(systemFile) : read(reference, FONT_LIMIT);
      const files = bakeFontBytes(data, path.extname(face), scratch, extraCodes);
      attempts.set(request, { files });
      return files;
    } catch (error) {
      const failure = { error: Error('Could not bake scene font ' + reference + ': ' + error.message, { cause: error }) };
      attempts.set(request, failure);
      throw failure.error;
    }
  }

  return { supports, key, bake };
}

module.exports = { createSceneFontBaker, bakeFontBytes };
