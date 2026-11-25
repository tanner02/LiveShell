'use strict';

const identifier = /^[A-Za-z_]\w*$/;
const inputType = /^(?:bool|float|double|int|uint|[biud]?vec[234])$/;
const assignment = /^(?:=|[+*/%&|^\-]=|<<=|>>=)$/;

function lowerMutableFragmentInput(source, fileId, lineNumber, diagnostic) {
  const name = diagnostic.match(/^'assign'\s*:\s*l-value required\s+"([A-Za-z_]\w*)"\s+\(can't modify shader input\)\s*$/)?.[1];
  if (!name) return source;

  const reference = new RegExp(`\\b${name}\\b`);
  const masked = source.replace(/\/\*[\s\S]*?\*\/|\/\/[^\r\n]*|"(?:\\.|[^"\\])*"/g,
    token => token.replace(/[^\r\n]/g, ' '));
  const tokens = [];
  const matchingLines = [];
  let offset = 0, file = 0, line = 1, depth = 0;
  for (const text of masked.split('\n')) {
    const directive = text.match(/^\s*#\s*line\s+(\d+)(?:\s+(\d+))?\s*$/);
    if (directive) {
      line = Number(directive[1]);
      if (directive[2] !== undefined) file = Number(directive[2]);
    } else {
      if (/^\s*#/.test(text)) {
        if (reference.test(text) || /\\\s*$/.test(text)) return source;
      } else {
        if (file === fileId && line === lineNumber && text.trim()) matchingLines.push(offset);
        for (const match of text.matchAll(/[A-Za-z_]\w*|<<=|>>=|[+*/%&|^=!<>\-]=|[^\s]/g)) {
          const value = match[0];
          if (value === '}') --depth;
          tokens.push({ value, depth, offset: offset + match.index, lineOffset: offset });
          if (value === '{') ++depth;
        }
      }
      ++line;
    }
    offset += text.length + 1;
  }
  if (matchingLines.length !== 1 || depth) return source;

  const references = [];
  const bindings = [];
  const bodies = [];
  for (const [index, token] of tokens.entries()) {
    if (token.value === 'void' && token.depth === 0 && tokens[index + 1]?.value === 'main') {
      const signature = tokens.slice(index + 2, index + 6).map(part => part.value);
      if (signature.slice(0, 3).join(' ') === '( ) {') bodies.push(index + 4);
      if (signature.join(' ') === '( void ) {') bodies.push(index + 5);
    }
    if (token.value !== name || tokens[index - 1]?.value === '.') continue;
    const type = tokens[index - 1]?.value;
    const qualifier = tokens[index - 2]?.value;
    const storage = /^(?:lowp|mediump|highp)$/.test(qualifier) ? tokens[index - 3]?.value : qualifier;
    if (!token.depth && storage === 'in' && inputType.test(type) && tokens[index + 1]?.value === ';') {
      bindings.push({ index, type });
    } else {
      references.push(index);
    }
  }
  if (bindings.length !== 1 || bodies.length !== 1 || bindings[0].index >= bodies[0]) return source;

  const [body] = bodies;
  const end = tokens.findIndex((token, index) => index > body && token.value === '}' && token.depth === 0);
  if (end < 0) return source;
  let diagnosedWrites = 0;
  for (const index of references) {
    if (index <= body || index >= end) return source;
    const previous = tokens[index - 1]?.value;
    const next = tokens[index + 1]?.value;
    // A declaration can introduce this name directly after its type or as a
    // later declarator. Leave ambiguous cases untouched.
    if ((identifier.test(previous) && !/^(?:return|else|do)$/.test(previous)) ||
        (previous === ',' && /^(?:=|;|\[|,)$/.test(next))) return source;
    const operator = tokens[index + (next === '.' ? 3 : 1)];
    if (assignment.test(operator?.value) &&
        (tokens[index].lineOffset === matchingLines[0] || operator.lineOffset === matchingLines[0])) ++diagnosedWrites;
  }
  if (diagnosedWrites !== 1) return source;

  let local = `lsCompatMutable_${name}`;
  while (new RegExp(`\\b${local}\\b`).test(masked)) local += '_';
  const { type } = bindings[0];
  const width = type.match(/vec([234])$/)?.[1];
  const initialValue = width ? `${name}.${'xyzw'.slice(0, Number(width))}` : name;
  for (const index of references.reverse()) {
    const start = tokens[index].offset;
    source = source.slice(0, start) + local + source.slice(start + name.length);
  }
  // Keep physical lines and numeric #line mappings stable for later retries.
  const insertion = tokens[body].offset + 1;
  return source.slice(0, insertion) + ` ${type} ${local} = ${initialValue}; ` + source.slice(insertion);
}

module.exports = { lowerMutableFragmentInput };
