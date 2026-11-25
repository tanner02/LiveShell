// Bounded inert resources for local Web requests.
'use strict';
const path = require('node:path');
const { TextDecoder } = require('node:util');
const { verifyWebProjectFile } = require('./we_web_images.cjs');

const FILE_LIMIT = 256 * 1024, TOTAL_LIMIT = 1024 * 1024, RECORD_LIMIT = 64;
const TEXT_MIME = new Map([
  ['.json', 'application/json'], ['.xml', 'application/xml'], ['.svg', 'image/svg+xml'],
  ['.csv', 'text/csv'], ['.css', 'text/css'], ['.htm', 'text/html'], ['.html', 'text/html'],
  ...['.txt', '.text', '.ini', '.glsl', '.vert', '.frag', '.vs', '.fs', '.vsh', '.fsh',
    '.hlsl', '.wgsl', '.shader', '.comp', '.geom', '.tesc', '.tese'].map(extension => [extension, 'text/plain']),
]);
const IMAGE_MIME = new Map([
  ['.png', 'image/png'], ['.jpg', 'image/jpeg'], ['.jpeg', 'image/jpeg'],
]);
const TEXTURE_MIME = new Map(['.dds', '.ktx', '.ktx2', '.basis'].map(extension => [extension, 'application/octet-stream']));
// Keep the source BOM in the bundle. The request runtime applies browser
// decoding semantics to the representation exposed by text() or json().
const utf8 = new TextDecoder('utf-8', { fatal: true, ignoreBOM: true });

function collectWebResources(folder, files, entry, io, serializedBudget, binaryVersionBytes) {
  const resources = [];
  const excluded = new Set(['project.json', entry.toLowerCase()]);
  let rawBytes = 0;
  function collect(mime, kind, binary) {
    const skipped = new Map();
    function skip(reason, name, detail) {
      const group = skipped.get(reason);
      if (group) group.count++;
      else skipped.set(reason, { count: 1, name, detail });
    }
    for (const file of files) {
      const { name } = file;
      const type = mime.get(path.extname(name).toLowerCase());
      if (!type || excluded.has(name.toLowerCase())) continue;
      if (resources.length >= RECORD_LIMIT) {
        skip('64-resource limit', name);
        continue;
      }
      if (Buffer.byteLength(name) > 1024) {
        skip('portable resource name exceeds 1024 UTF-8 bytes', name);
        continue;
      }
      let data;
      try {
        const stat = verifyWebProjectFile(folder, file);
        if (stat.size > FILE_LIMIT) {
          skip('256 KiB per-resource limit', name);
          continue;
        }
        const available = TOTAL_LIMIT - rawBytes;
        if (stat.size > available) {
          skip('1 MiB aggregate resource limit', name);
          continue;
        }
        data = io.read(file, Math.min(FILE_LIMIT, available), stat);
      } catch (error) {
        skip('file could not be read safely', name, error.message);
        continue;
      }
      let resource;
      try {
        resource = binary ? { name, type, base64: data.toString('base64') } : { name, type, text: utf8.decode(data) };
      } catch {
        skip('invalid UTF-8', name);
        continue;
      }
      const bytes = Buffer.byteLength(JSON.stringify(resource)) + (resources.length ? 1 : 0) +
        (binary ? binaryVersionBytes : 0);
      if (bytes > serializedBudget) {
        skip('manifest or bundle has insufficient space', name);
        continue;
      }
      serializedBudget -= bytes;
      if (binary) binaryVersionBytes = 0;
      rawBytes += data.length;
      resources.push(resource);
    }
    for (const [reason, { count, name, detail }] of skipped) {
      io.warn('Skipped ' + count + ' Web ' + kind + ' resource' + (count === 1 ? '' : 's') + ' (' + reason + '). First: ' + name +
        (detail ? ' (' + detail + ')' : ''));
    }
  }
  // Preserve priority for text and image resources under the shared limits.
  collect(TEXT_MIME, 'text', false);
  collect(IMAGE_MIME, 'image', true);
  collect(TEXTURE_MIME, 'texture', true);
  return resources;
}

module.exports = { collectWebResources };
