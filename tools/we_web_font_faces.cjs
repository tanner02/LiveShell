'use strict';

const maxSheetLength = 1024 * 1024;
const maxFaceLength = 32 * 1024;
const maxFaces = 64;
const maxSources = 16;
const maxUrlLength = 4096;
const trivia = /(?:[\t\n\f\r ]|\/\*[\s\S]*?\*\/)*/y;
const quoted = /"(?:\\(?:\r\n|[\s\S])|[^"\\\n\f\r])*"|'(?:\\(?:\r\n|[\s\S])|[^'\\\n\f\r])*'/y;
const commentOrLiteral = /\/\*[\s\S]*?\*\/|"(?:\\(?:\r\n|[\s\S])|[^"\\\n\f\r])*"|'(?:\\(?:\r\n|[\s\S])|[^'\\\n\f\r])*'|(?<![\w\u0080-\uffff\\-])url\((?:[^)'"]|"(?:\\[\s\S]|[^"\\])*"|'(?:\\[\s\S]|[^'\\])*')*\)/gi;
const normalDescriptors = new Set(['font-style', 'font-weight', 'font-stretch', 'font-width']);
const trackedDescriptors = new Set(['font-family', 'src', 'unicode-range', ...normalDescriptors]);
const identifier = /^-?(?:[a-z_\u0080-\uffff]|-)[\w\u0080-\uffff-]*$/i;
const reservedFamily = /^(?:default|inherit|initial|unset|revert|revert-layer)$/i;
const urlSource = /^url\([\t\n\f\r ]*(?:"([^"\\\n\f\r]+)"|'([^'\\\n\f\r]+)'|([^\x00-\x20\x7f"'()\\]+))[\t\n\f\r ]*\)(?:[\t\n\f\r ]*format\([\t\n\f\r ]*(?:"([a-z0-9-]+)"|'([a-z0-9-]+)'|([a-z][a-z0-9-]*))[\t\n\f\r ]*\))?$/i;
const supportedFormats = new Set(['truetype', 'opentype', 'woff', 'woff2']);

function skipTrivia(css, cursor) {
  trivia.lastIndex = cursor;
  trivia.exec(css);
  return trivia.lastIndex;
}

function trimWhitespace(value) {
  return value.replace(/^[\t\n\f\r ]+|[\t\n\f\r ]+$/g, '');
}

function findBoundary(css, start, boundaries) {
  const closers = [];
  let valid = true;
  for (let i = start; i < css.length; i++) {
    const ch = css[i];
    if (ch === '/' && css[i + 1] === '*') {
      const end = css.indexOf('*/', i + 2);
      if (end < 0) return { end: css.length, valid: false };
      i = end + 1;
    } else if (ch === '"' || ch === "'") {
      quoted.lastIndex = i;
      if (quoted.exec(css)) i = quoted.lastIndex - 1;
      else {
        valid = false;
        while (i + 1 < css.length && !/[\n\f\r]/.test(css[i + 1])) {
          if (css[i + 1] === '\\') i++;
          i++;
        }
      }
    } else if (ch === '\\') {
      i++;
    } else if (!closers.length && boundaries.includes(ch)) {
      return { end: i, valid };
    } else if (ch === '(' || ch === '[' || ch === '{') {
      closers.push(ch === '(' ? ')' : ch === '[' ? ']' : '}');
    } else if (ch === closers.at(-1)) {
      closers.pop();
    } else if (ch === ')' || ch === ']' || ch === '}') {
      valid = false;
    }
  }
  return { end: css.length, valid: valid && !closers.length };
}

function parseFamily(value) {
  const quotedFamily = /^(?:"([^"\\]+)"|'([^'\\]+)')$/.exec(value);
  if (quotedFamily) {
    const family = quotedFamily[1] ?? quotedFamily[2];
    return family.length <= 128 && !/[\x00-\x1f\x7f]/.test(family) ? family : undefined;
  }
  const words = value.split(/[\t\n\f\r ]+/);
  if (!words.every(word => identifier.test(word) && !reservedFamily.test(word))) return undefined;
  const family = words.join(' ');
  return family.length <= 128 ? family : undefined;
}

function parseSources(value) {
  const sources = [];
  let count = 0;
  for (let cursor = 0; cursor < value.length;) {
    const { end, valid } = findBoundary(value, cursor, ',!');
    if (!valid || value[end] === '!' || ++count > maxSources) return [];
    const entry = trimWhitespace(value.slice(cursor, end));
    const match = urlSource.exec(entry);
    if (match) {
      const url = match[1] ?? match[2] ?? match[3];
      const format = match[4] ?? match[5] ?? match[6];
      if (url.length <= maxUrlLength && !/[\x00-\x1f\x7f]/.test(url) &&
          !match[3]?.includes('/*') && (!format || supportedFormats.has(format.toLowerCase()))) sources.push(url);
    }
    cursor = end + 1;
  }
  return sources;
}

function parseFace(body) {
  const descriptors = new Map();
  for (let cursor = 0; cursor < body.length;) {
    const { end, valid } = findBoundary(body, cursor, ';');
    if (!valid) return undefined;
    const declaration = body.slice(cursor, end)
      .replace(commentOrLiteral, token => token.startsWith('/*') ? ' ' : token);
    cursor = end + 1;
    const colon = declaration.indexOf(':');
    if (colon < 0) continue;
    const name = trimWhitespace(declaration.slice(0, colon)).toLowerCase();
    if (name.includes('\\')) return undefined;
    if (!trackedDescriptors.has(name)) continue;
    if (descriptors.has(name) || name === 'unicode-range') return undefined;
    const value = trimWhitespace(declaration.slice(colon + 1));
    if (normalDescriptors.has(name) && value.toLowerCase() !== 'normal' &&
        !(name === 'font-weight' && value === '400') &&
        !((name === 'font-width' || name === 'font-stretch') && value === '100%')) return undefined;
    descriptors.set(name, value);
  }

  const family = parseFamily(descriptors.get('font-family') ?? '');
  const sources = parseSources(descriptors.get('src') ?? '');
  return family && sources.length ? { family, sources } : undefined;
}

function findWebFontFaces(css) {
  if (typeof css !== 'string' || css.length > maxSheetLength) return [];
  const faces = [];
  let cursor = css.charCodeAt(0) === 0xfeff ? 1 : 0;
  while (faces.length < maxFaces && cursor < css.length &&
         (cursor = skipTrivia(css, cursor)) < css.length) {
    if (css.startsWith('<!--', cursor) || css.startsWith('-->', cursor)) {
      cursor += css[cursor] === '<' ? 4 : 3;
      continue;
    }
    const prelude = findBoundary(css, cursor, css[cursor] === '@' ? '{;' : '{}');
    if (css[prelude.end] !== '{') {
      cursor = prelude.end + 1;
      continue;
    }
    const block = findBoundary(css, prelude.end + 1, '}');
    if (prelude.valid && block.valid && block.end < css.length &&
        block.end - prelude.end <= maxFaceLength &&
        css.slice(cursor, cursor + 10).toLowerCase() === '@font-face' &&
        skipTrivia(css, cursor + 10) === prelude.end) {
      const face = parseFace(css.slice(prelude.end + 1, block.end));
      if (face) faces.push(face);
    }
    cursor = block.end + 1;
  }
  return faces;
}

module.exports = { findWebFontFaces };
