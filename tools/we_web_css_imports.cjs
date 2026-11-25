'use strict';

const { resolveStylesheetPath, resolveStylesheetUrls } = require('./we_web_stylesheets.cjs');

const maxDepth = 8;
const maxEdges = 64;
const maxBytes = 1024 * 1024;
const styleEnd = /<\/style(?=[\t\n\f\r />]|$)/i;
const trivia = /(?:[\t\n\f\r ]|\/\*[\s\S]*?\*\/)*/y;
const escape = /\\(?:([\da-f]{1,6})(?:\r\n|[\t\n\f\r ])?|(\r\n|[\s\S]))/gi;
const atKeyword = /@((?:[\w\u0080-\uffff-]|\\(?:[\da-f]{1,6}(?:\r\n|[\t\n\f\r ])?|[^\n\f\r]))+)/iy;
const quotedPath = /"((?:\\(?:\r\n|[\s\S])|[^"\\\n\r\f])*)"|'((?:\\(?:\r\n|[\s\S])|[^'\\\n\r\f])*)'/y;
const unquotedPath = /((?:\\[^\n\r\f]|[^\t\n\r\f "'()\\])+)/y;
const urlStart = /url\(/iy;
const whitespace = /[\t\n\f\r ]*/y;

function matchAt(pattern, source, index) {
  pattern.lastIndex = index;
  return pattern.exec(source);
}

function skipTrivia(source, start) {
  matchAt(trivia, source, start);
  return trivia.lastIndex;
}

function decodeCss(value) {
  return value.replace(escape, (_, hex, character) => {
    if (!hex) return /^[\n\r\f]/.test(character) ? '' : character;
    const point = parseInt(hex, 16);
    return point && point <= 0x10ffff && !(point >= 0xd800 && point <= 0xdfff)
      ? String.fromCodePoint(point) : '\ufffd';
  });
}

function endOfString(source, start) {
  const quote = source[start];
  for (let i = start + 1; i < source.length; i++) {
    const ch = source[i];
    if (ch === quote) return i + 1;
    if (/[\n\r\f]/.test(ch)) return i;
    if (ch === '\\') i += source[i + 1] === '\r' && source[i + 2] === '\n' ? 2 : 1;
  }
  return source.length;
}

function scanRule(source, start, isAtRule) {
  const closers = [];
  let invalid = false;
  for (let i = start; i < source.length; i++) {
    const ch = source[i];
    if (ch === '/' && source[i + 1] === '*') {
      const close = source.indexOf('*/', i + 2);
      if (close === -1) break;
      i = close + 1;
    } else if (ch === '"' || ch === "'") {
      i = endOfString(source, i) - 1;
    } else if (ch === '\\') {
      i++;
    } else if (!closers.length && ch === ';' && isAtRule) {
      return { end: i + 1, preludeEnd: i, statement: true, invalid };
    } else if (ch === '(' || ch === '[' || ch === '{') {
      closers.push(ch === '(' ? ')' : ch === '[' ? ']' : '}');
    } else if (ch === closers.at(-1)) {
      closers.pop();
      if (ch === '}' && !closers.length) return { end: i + 1, statement: false, invalid };
    } else if (ch === ')' || ch === ']' || ch === '}') invalid = true;
  }
  return { end: source.length, preludeEnd: source.length, statement: !closers.length, atEof: true, invalid };
}

function importMedia(media) {
  if (!media) return { active: true };
  const alternatives = media.split(',');
  if (media.length > 2048 || alternatives.length > 16) throw Error('unsupported import conditions');
  const responsive = [];
  let unconditional = false;
  for (const alternative of alternatives) {
    const terms = alternative.trim().split(/\s+and\s+/);
    const type = /^(?:(only|not)\s+)?(all|screen|print)$/.exec(terms[0]);
    if (terms.length > 8 || terms.slice(type ? 1 : 0).some(term =>
      !/^\(\s*(?:orientation\s*:\s*(?:portrait|landscape)|(?:min-|max-)?(?:width|height)\s*:\s*(?:(?:\d+(?:\.\d+)?|\.\d+)px|0))\s*\)$/.test(term))) {
      throw Error('unsupported import conditions');
    }
    if (type && terms.length === 1) {
      const screen = type[2] !== 'print';
      unconditional ||= type[1] === 'not' ? !screen : screen;
    } else if (!type || type[1] === 'not' || type[2] !== 'print') {
      responsive.push(terms.join(' and '));
    }
  }
  return { active: unconditional || responsive.length > 0, media: unconditional ? undefined : responsive.join(', ') };
}

function parseImport(prelude) {
  let cursor = skipTrivia(prelude, 0);
  const url = matchAt(urlStart, prelude, cursor);
  if (url) {
    matchAt(whitespace, prelude, urlStart.lastIndex);
    cursor = whitespace.lastIndex;
  }
  let path = matchAt(quotedPath, prelude, cursor);
  const quoted = Boolean(path);
  if (path) cursor = quotedPath.lastIndex;
  else if (url) {
    path = matchAt(unquotedPath, prelude, cursor);
    if (path) cursor = unquotedPath.lastIndex;
  }
  if (!path) throw Error('expected a quoted path or url()');
  if (url && !quoted) {
    matchAt(whitespace, prelude, cursor);
    cursor = whitespace.lastIndex;
  } else cursor = skipTrivia(prelude, cursor);
  if (url) {
    if (prelude[cursor] !== ')') throw Error('malformed url()');
    cursor = skipTrivia(prelude, cursor + 1);
  }

  const media = prelude.slice(cursor).replace(/\/\*[\s\S]*?(?:\*\/|$)/g, ' ').trim().toLowerCase();
  return { reference: decodeCss(path[1] ?? path[2]), ...importMedia(media) };
}

function createStylesheetExpander({ safeName, warn, read }) {
  const sources = new Map();
  let edges = 0;

  function getSource(name) {
    if (!sources.has(name)) {
      try {
        const bytes = read(name, maxBytes);
        if (bytes.length > maxBytes) throw Error('stylesheet exceeds 1 MiB');
        sources.set(name, { source: bytes.toString('utf8') });
      } catch {
        sources.set(name, { error: Error('stylesheet is missing, unreadable, or exceeds 1 MiB') });
      }
    }
    const result = sources.get(name);
    if (result.error) throw result.error;
    if (styleEnd.test(result.source)) throw Error('stylesheet contains an HTML style end tag');
    return result.source.replace(/^\ufeff/, '');
  }

  function expandSheet(source, name, linked, ancestry, budget, allowImports = true) {
    const chunks = [];
    let cursor = source.charCodeAt(0) === 0xfeff ? 1 : 0;
    let emitted = 0;
    let inPreamble = true;
    let usesVirtualUrls = false;
    let edgeLimitWarned = false;

    function appendOriginal(end) {
      if (end === emitted) return;
      const text = source.slice(emitted, end);
      if (linked) {
        const resolved = resolveStylesheetUrls(text, name, { safeName, warn });
        chunks.push(resolved.css);
        usesVirtualUrls ||= resolved.usesVirtualUrls;
      } else chunks.push(text);
    }

    while ((cursor = skipTrivia(source, cursor)) < source.length) {
      if (source.startsWith('<!--', cursor) || source.startsWith('-->', cursor)) {
        cursor += source[cursor] === '<' ? 4 : 3;
        continue;
      }
      const keywordToken = matchAt(atKeyword, source, cursor);
      const preludeStart = keywordToken ? atKeyword.lastIndex : cursor;
      const keyword = keywordToken ? decodeCss(keywordToken[1]).toLowerCase() : '';
      const rule = scanRule(source, preludeStart, Boolean(keywordToken));
      if (ancestry.length > 1 && rule.invalid) throw Error('stylesheet has an unmatched CSS delimiter');

      if (keyword === 'import' && inPreamble) {
        appendOriginal(cursor);
        emitted = rule.end;
        const available = budget + Buffer.byteLength(source.slice(cursor, rule.end));
        let replacement = '\n';
        try {
          if (!rule.statement || rule.invalid) throw Error('malformed import rule');
          const { reference, active, media } = parseImport(source.slice(preludeStart, rule.preludeEnd));
          if (active) {
            if (!allowImports) throw Error('document base is nonlocal');
            if (edges >= maxEdges) {
              if (!edgeLimitWarned) warn('Skipped CSS @import in ' + name + ': stylesheet import edge limit (64) reached.');
              edgeLimitWarned = true;
            } else {
              edges++;
              if (ancestry.length > maxDepth) throw Error('stylesheet import depth limit (8) reached');
              const importedName = resolveStylesheetPath(reference, name, safeName);
              const key = importedName.toLowerCase();
              if (ancestry.includes(key)) throw Error('stylesheet import cycle involving ' + importedName);
              const importedSource = getSource(importedName);
              const originalBytes = Buffer.byteLength(importedSource);
              const prefix = media ? '\n@media ' + media + ' {\n' : '\n';
              const suffix = media ? '\n}\n' : '\n';
              const wrapperBytes = Buffer.byteLength(prefix) + Buffer.byteLength(suffix);
              if (originalBytes + wrapperBytes > available) throw Error('stylesheet expansion exceeds 1 MiB');
              const expanded = expandSheet(importedSource, importedName, true, [...ancestry, key],
                available - originalBytes - wrapperBytes);
              const added = prefix + expanded.css + suffix;
              if (Buffer.byteLength(added) > available) throw Error('stylesheet expansion exceeds 1 MiB');
              replacement = added;
              usesVirtualUrls ||= expanded.usesVirtualUrls;
            }
          }
        } catch (error) {
          warn('Skipped CSS @import in ' + name + ': ' + error.message + '.');
        }
        chunks.push(replacement);
        budget = available - Buffer.byteLength(replacement);
      } else if (ancestry.length > 1 && inPreamble && keyword === 'charset' && rule.statement) {
        appendOriginal(cursor);
        emitted = rule.end;
        chunks.push('\n');
      } else {
        // An imported file's EOF cannot serve as a token or rule boundary
        // once the file is inserted before more authored CSS.
        if (ancestry.length > 1 && rule.atEof) throw Error('stylesheet ends inside a CSS rule or comment');
        if (!(rule.statement && (keyword === 'charset' || keyword === 'layer'))) inPreamble = false;
      }
      cursor = rule.end;
    }
    appendOriginal(source.length);
    return { css: chunks.join(''), usesVirtualUrls };
  }

  return {
    expand(source, name, { linked, allowImports = true }) {
      return expandSheet(source, name, linked, [name.toLowerCase()], maxBytes - Buffer.byteLength(source), allowImports);
    },
  };
}

module.exports = { createStylesheetExpander };
