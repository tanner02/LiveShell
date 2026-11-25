// Bounded inert source catalog for local Web ES modules.
'use strict';
const path = require('node:path').posix;
const { TextDecoder } = require('node:util');
const { verifyWebProjectFile } = require('./we_web_images.cjs');

const SOURCE_LIMIT = 128, FILE_LIMIT = 256 * 1024, TOTAL_LIMIT = 2 * 1024 * 1024;
const hasModuleExtension = name => /\.m?js$/i.test(name);
const isModulePath = name => hasModuleExtension(name) && Buffer.byteLength(name) <= 1024;
const utf8 = new TextDecoder('utf-8', { fatal: true, ignoreBOM: true });
function check(ok, message) { if (!ok) throw Error(message); }

function collectWebModules(folder, files, entry, roots, io, serializedBudget) {
  const entries = [], sources = [];
  const candidates = files.filter(({ name }) => hasModuleExtension(name));
  const catalog = new Map(candidates.filter(({ name }) => isModulePath(name)).map(file => [file.name, file]));
  const names = new Set();
  for (const file of files) {
    for (let name = file.name.toLowerCase(); name !== '.' && !names.has(name); name = path.dirname(name))
      names.add(name);
  }
  const required = new Map();
  const directory = path.dirname(entry);
  let nextInline = 0;
  for (const root of roots) {
    let name = root.name;
    if (name !== undefined) {
      check(isModulePath(name), 'Invalid local Web module root path: ' + name);
      check(catalog.has(name), 'Missing local Web module root: ' + name);
      if (required.has(name)) continue;
    } else {
      do { name = path.join(directory, '__liveshell_inline_module_' + nextInline++ + '.mjs'); }
      while (names.has(name.toLowerCase()));
      check(isModulePath(name), 'Inline Web module path exceeds portable limit');
      names.add(name.toLowerCase());
    }
    check(entries.length < SOURCE_LIMIT, 'Too many required Web module roots');
    entries.push(name);
    required.set(name, root);
  }

  const modules = { entries, sources };
  let bytes = Buffer.byteLength(JSON.stringify(modules)), total = 0;
  const omitted = new Map();
  function skip(reason, name) {
    const group = omitted.get(reason);
    if (group) group.count++;
    else omitted.set(reason, { count: 1, name });
  }
  function moduleSource(name, inline) {
    if (inline !== undefined) {
      check(inline.isWellFormed(), 'invalid UTF-8');
      return inline;
    }
    const file = catalog.get(name);
    let stat, data;
    try { stat = verifyWebProjectFile(folder, file); }
    catch (error) { throw Error('local module could not be read safely', { cause: error }); }
    check(stat.size <= FILE_LIMIT, '256 KiB per-source limit');
    check(stat.size <= TOTAL_LIMIT - total, '2 MiB aggregate module limit');
    try { data = io.read(file, Math.min(FILE_LIMIT, TOTAL_LIMIT - total), stat); }
    catch (error) { throw Error('local module could not be read safely', { cause: error }); }
    try { return utf8.decode(data); }
    catch { throw Error('invalid UTF-8'); }
  }
  function pack(name, inline) {
    check(sources.length < SOURCE_LIMIT, '128-source limit');
    check(bytes < serializedBudget, 'manifest or bundle has insufficient space');
    const source = moduleSource(name, inline);
    const size = Buffer.byteLength(source);
    check(size <= FILE_LIMIT, '256 KiB per-source limit');
    check(size <= TOTAL_LIMIT - total, '2 MiB aggregate module limit');
    const record = { name, source };
    const added = Buffer.byteLength(JSON.stringify(record)) + (sources.length ? 1 : 0);
    check(bytes + added <= serializedBudget, 'manifest or bundle has insufficient space');
    bytes += added;
    total += size;
    sources.push(record);
  }

  for (const [name, root] of required) {
    try { pack(name, root.source); }
    catch (error) { throw Error('Required Web module ' + name + ': ' + error.message, { cause: error }); }
  }
  for (const { name } of candidates) {
    if (required.has(name) || name.toLowerCase() === entry.toLowerCase()) continue;
    if (!catalog.has(name)) {
      skip('portable path exceeds 1024 UTF-8 bytes', name);
      continue;
    }
    try { pack(name); }
    catch (error) { skip(error.message, name); }
  }
  for (const [reason, { count, name }] of omitted)
    io.warn('Skipped ' + count + ' Web module source' + (count === 1 ? '' : 's') + ' (' + reason + '). First: ' + name);
  return modules;
}

module.exports = { collectWebModules };
