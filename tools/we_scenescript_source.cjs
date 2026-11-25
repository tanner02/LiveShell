'use strict';

const SOURCE_LIMIT = 256 * 1024, TOTAL_LIMIT = 2 * 1024 * 1024;

function resolveSource(rawSource, { read, safeName }, cache) {
  let source = rawSource;
  // A plain project-relative JS member names a file; declarations and multiline text are inline.
  if (/\.js$/i.test(source) && !/[\r\n{}();=]/.test(source) &&
    !/\b(?:export|import|function|return|const|let|var)\b/.test(source)) {
    const logical = safeName(source.replace(/^\.\//, ''));
    if (cache.has(logical)) return cache.get(logical);
    const data = read(logical, SOURCE_LIMIT);
    if (!Buffer.isBuffer(data) && typeof data !== 'string') throw Error('Missing SceneScript source: ' + logical);
    if (Buffer.byteLength(data) > SOURCE_LIMIT) throw Error('SceneScript source exceeds 256KiB');
    source = data.toString('utf8');
    cache.set(logical, source);
  }
  if (Buffer.byteLength(source) > SOURCE_LIMIT) throw Error('SceneScript source exceeds 256KiB');
  return source;
}

// These are glyph hints from the bound module. No evaluation or broader module traversal is needed.
function collectStringLiterals(source, add) {
  const tokens = /\s+|\/\/[^\r\n\u2028\u2029]*|\/\*[\s\S]*?(?:\*\/|$)|[a-zA-Z_$][\w$]*|[\s\S]/gy;
  const strings = { "'": /(?:\\[\s\S]|[^'\\\r\n\u2028\u2029])*'/y,
    '"': /(?:\\[\s\S]|[^"\\\r\n\u2028\u2029])*"/y,
    '`': /(?:\\[\s\S]|[^`\\])*`/y };
  const regex = /(?:\\[^\r\n]|\[(?:\\[^\r\n]|[^\]\\\r\n])*\]|[^/\\[\r\n])+\/[a-z]*/iy;
  let canStartRegex = true;
  for (let match; (match = tokens.exec(source)) !== null;) {
    const token = match[0];
    if (/^\s|^\/\/|^\/\*/.test(token)) continue;
    if (Object.hasOwn(strings, token)) {
      const pattern = strings[token];
      pattern.lastIndex = tokens.lastIndex;
      const literal = pattern.exec(source);
      if (!literal) return;
      tokens.lastIndex = pattern.lastIndex;
      const body = literal[0].slice(0, -1);
      if (body.length <= 1536 && (token !== '`' || !body.includes('${'))) {
        const controls = { n: '\n', r: '\r', t: '\t', b: '\b', f: '\f', v: '\v', '0': '\0' };
        const decoded = body.replace(/\\(?:u\{([\da-fA-F]{1,6})\}|u([\da-fA-F]{4})|x([\da-fA-F]{2})|(\r\n|[\r\n\u2028\u2029])|([\s\S]))/g,
          (escape, braced, unicode, hex, continuation, plain) => {
            if (continuation) return '';
            if (plain) return Object.hasOwn(controls, plain) ? controls[plain] : plain;
            const code = parseInt(braced || unicode || hex, 16);
            return code <= 0x10ffff ? String.fromCodePoint(code) : escape;
          });
        add(decoded);
      }
      canStartRegex = false;
      continue;
    }
    if (token === '/' && canStartRegex) {
      regex.lastIndex = tokens.lastIndex;
      if (regex.exec(source)) tokens.lastIndex = regex.lastIndex;
    }
    canStartRegex = /^[([{,:;!?=+\-*%&|^~<>]$/.test(token) ||
      /^(?:return|case|throw|yield|await|typeof|void|delete|new|in|of)$/.test(token);
  }
}

module.exports = { resolveSource, collectStringLiterals, SOURCE_LIMIT, TOTAL_LIMIT };
