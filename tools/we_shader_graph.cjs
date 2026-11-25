'use strict';

const { createHash } = require('node:crypto');
const { TextDecoder } = require('node:util');

function logicalName(name) {
  if (typeof name !== 'string' || !name || !name.isWellFormed() || Buffer.byteLength(name) > 1024
      || /[\x00-\x1f\x7f\\:*?"<>|]/.test(name) || name.startsWith('/')
      || name.split('/').some(part => !part || part === '.' || part === '..' || /[. ]$/.test(part)
        || /^(?:con|prn|aux|nul|com[1-9]|lpt[1-9])(?:\.|$)/i.test(part))) {
    throw new Error(`Invalid portable shader logical name: ${JSON.stringify(name)}`);
  }
  return name;
}

function decodeSource(source, name, maxFileBytes) {
  if (typeof source !== 'string' && !Buffer.isBuffer(source)) {
    throw new TypeError(`Shader source for ${name} must be a string or Buffer`);
  }
  if (typeof source === 'string') {
    for (let i = 0; i < source.length; ++i) {
      const c = source.charCodeAt(i);
      if (c >= 0xd800 && c <= 0xdbff) {
        const next = source.charCodeAt(++i);
        if (!(next >= 0xdc00 && next <= 0xdfff)) throw new Error(`Invalid UTF-8 source for ${name}`);
      } else if (c >= 0xdc00 && c <= 0xdfff) throw new Error(`Invalid UTF-8 source for ${name}`);
    }
  }
  const bytes = Buffer.isBuffer(source) ? Buffer.from(source) : Buffer.from(source, 'utf8');
  if (bytes.length > maxFileBytes) throw new Error(`Shader ${name} exceeds maxFileBytes (${maxFileBytes})`);
  let text;
  try { text = new TextDecoder('utf-8', { fatal: true, ignoreBOM: true }).decode(bytes); }
  catch { throw new Error(`Invalid UTF-8 source for ${name}`); }
  if (text.includes('\0')) throw new Error(`NUL in shader source ${name}`);
  return { text, bytes: bytes.length, sha256: createHash('sha256').update(bytes).digest('hex') };
}

// Work on preprocessor logical lines, but retain offsets into the original text.
// Two masks distinguish comments from quoted text so a # inside a string cannot
// become a directive while a directive's quoted include operand stays readable.
function directives(source, name) {
  let joined = '', offsets = [];
  for (let i = 0; i < source.length; ++i) {
    if (source[i] === '\\' && (source[i + 1] === '\n' || (source[i + 1] === '\r' && source[i + 2] === '\n'))) {
      i += source[i + 1] === '\r' ? 2 : 1;
      continue;
    }
    joined += source[i]; offsets.push(i);
  }
  const comments = joined.split(''), mask = joined.split('');
  let state = 'code', quote = '';
  for (let i = 0; i < joined.length; ++i) {
    const c = joined[i], n = joined[i + 1];
    if (state === 'block') {
      comments[i] = ' ';
      if (c !== '\n' && c !== '\r') mask[i] = ' ';
      if (c === '*' && n === '/') { comments[++i] = mask[i] = ' '; state = 'code'; }
    } else if (state === 'line') {
      if (c === '\n' || c === '\r') state = 'code';
      else comments[i] = mask[i] = ' ';
    } else if (state === 'quote') {
      if (c !== '\n' && c !== '\r') mask[i] = ' ';
      if (c === '\\' && n !== undefined) { mask[++i] = ' '; }
      else if (c === quote) state = 'code';
      else if (c === '\n' || c === '\r') state = 'code';
    } else if (c === '/' && (n === '*' || n === '/')) {
      comments[i] = mask[i] = comments[i + 1] = mask[i + 1] = ' ';
      ++i; state = n === '*' ? 'block' : 'line';
    } else if (c === '"' || c === "'") { quote = c; state = 'quote'; mask[i] = ' '; }
  }
  const visible = mask.join(''), clean = comments.join(''), found = [];
  const re = /^[\t \v\f\uFEFF]*#/gm;
  let match;
  while ((match = re.exec(visible))) {
    const keyword = /^[\t \v\f]*([A-Za-z_][A-Za-z_0-9]*)/.exec(clean.slice(re.lastIndex));
    if (!keyword) continue;
    const directive = keyword[1], operandStart = re.lastIndex + keyword[0].length;
    re.lastIndex = operandStart;
    if (directive === 'version' || directive === 'extension') throw new Error(`Forbidden #${directive} directive in ${name}`);
    if (directive !== 'include') continue;
    const start = operandStart;
    const remaining = clean.slice(start).search(/[\r\n]/);
    const end = remaining < 0 ? clean.length : start + remaining;
    const operand = clean.slice(start, end);
    const parsed = /^[\t \v\f]*"([^"\r\n]*)"[\t \v\f\r]*$/.exec(operand);
    if (!parsed) throw new Error(`Only quoted literal #include directives are supported in ${name}`);
    const requested = logicalName(parsed[1]);
    const quoteStart = start + operand.indexOf('"');
    const quoteEnd = quoteStart + requested.length + 1;
    const originalStart = offsets[quoteStart + 1], originalEnd = offsets[quoteEnd];
    if (source.slice(originalStart, originalEnd) !== requested) {
      throw new Error(`Line continuations within an include name are unsupported in ${name}`);
    }
    found.push({ requested, start: originalStart, end: originalEnd });
  }
  return found;
}

function collectShaderGraph({ vertex, fragment, readInclude, maxFiles = 128,
  maxBytes = 4 * 1024 * 1024, maxFileBytes = 512 * 1024 } = {}) {
  for (const [key, value] of Object.entries({ maxFiles, maxBytes, maxFileBytes })) {
    if (!Number.isSafeInteger(value) || value < 1) throw new TypeError(`${key} must be a positive safe integer`);
  }
  if (typeof readInclude !== 'function') throw new TypeError('readInclude must be a function');
  const roots = [], includes = new Map(), cache = new Map(), missing = new Map(), originals = new Map();
  let totalBytes = 0, fileCount = 0;
  function add(name, source, stage) {
    logicalName(name);
    const decoded = decodeSource(source, name, maxFileBytes);
    if (originals.has(name) && originals.get(name) !== decoded.sha256) {
      throw new Error(`Conflicting bytes for canonical source ${name}`);
    }
    originals.set(name, decoded.sha256);
    if (++fileCount > maxFiles) throw new Error(`Shader graph exceeds maxFiles (${maxFiles})`);
    totalBytes += decoded.bytes;
    if (totalBytes > maxBytes) throw new Error(`Shader graph exceeds maxBytes (${maxBytes})`);
    return { name, stage, ...decoded, directives: directives(decoded.text, name) };
  }
  for (const [root, stage] of [[vertex, 'entry.vert'], [fragment, 'entry.frag']]) {
    if (!root || typeof root !== 'object') throw new TypeError(`Missing shader root ${stage}`);
    roots.push(add(root.name, root.source, stage));
  }
  const queue = [...roots];
  for (let index = 0; index < queue.length; ++index) {
    const file = queue[index];
    for (const directive of file.directives) {
      const key = JSON.stringify([directive.requested, file.name]);
      if (!cache.has(key)) {
        const result = readInclude(directive.requested, file.name);
        if (result === null) {
          const absent = { logicalName: directive.requested, key };
          missing.set(key, absent); cache.set(key, absent);
        } else {
          if (!result || typeof result !== 'object') throw new TypeError(`Include reader must return {name,source} or null for ${directive.requested}`);
          logicalName(result.name);
          const previous = includes.get(result.name);
          if (previous) {
            const decoded = decodeSource(result.source, result.name, maxFileBytes);
            if (decoded.sha256 !== previous.sha256) throw new Error(`Conflicting bytes for canonical include ${result.name}`);
            cache.set(key, previous);
          } else {
            const included = add(result.name, result.source);
            includes.set(result.name, included); queue.push(included); cache.set(key, included);
          }
        }
      }
      directive.target = cache.get(key);
    }
  }
  const sortedIncludes = [...includes.values()].sort((a, b) => a.name < b.name ? -1 : a.name > b.name ? 1 : 0);
  sortedIncludes.forEach((file, i) => { file.stage = `include_${String(i + 1).padStart(4, '0')}.glsl`; });
  const sortedMissing = [...missing.values()].sort((a, b) => a.key < b.key ? -1 : a.key > b.key ? 1 : 0);
  sortedMissing.forEach((file, i) => { file.stage = `missing_${String(i + 1).padStart(4, '0')}.glsl`; });
  function rewrite(file) {
    let result = '', position = 0;
    for (const directive of file.directives) {
      result += file.text.slice(position, directive.start) + directive.target.stage;
      position = directive.end;
    }
    return result + file.text.slice(position);
  }
  const all = [...roots, ...sortedIncludes];
  const files = all.map(file => ({ name: file.stage, logicalName: file.name, source: rewrite(file), sha256: file.sha256 }));
  return { vertex: files[0].source, fragment: files[1].source, files,
    missing: sortedMissing.map(file => ({ name: file.stage, logicalName: file.logicalName })),
    sources: all.map(file => ({ name: file.name, sha256: file.sha256, bytes: file.bytes })) };
}

module.exports = { collectShaderGraph };
