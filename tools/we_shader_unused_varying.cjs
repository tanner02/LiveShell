// GPL-3.0. Remove simple vertex writes whose varying lanes are unread.
'use strict';

function scan(source) {
  const tokens = [], uses = new Map();
  const pattern = /\/\*[\s\S]*?\*\/|\/\/[^\r\n]*|^[\t ]*#[^\r\n]*|[A-Za-z_]\w*|\*=|\/=|==|[^\s]/gm;
  const braces = [];
  let parentheses = 0, brackets = 0;
  const text = index => tokens[index]?.text;
  for (const match of source.matchAll(pattern)) {
    const value = match[0];
    if (value.startsWith('//') || value.startsWith('/*')) continue;
    if (value.trimStart().startsWith('#')) {
      if (!/^\s*#\s*(?:version\s+\d+(?:\s+core)?|line\s+\d+(?:\s+\d+)?)\s*$/.test(value)) return null;
      continue;
    }
    if (value === '\\' || value === '"' || value === "'") return null;
    const index = tokens.length;
    const directMain = braces.length === 1 && braces[0];
    const global = braces.length === 0 && !parentheses && !brackets;
    const statement = directMain && !parentheses && !brackets &&
      ['{', '}', ';'].includes(text(index - 1));
    tokens.push({ text: value, offset: match.index, global, statement });
    if (/^[A-Za-z_]/.test(value)) {
      if (!uses.has(value)) uses.set(value, []);
      uses.get(value).push(index);
    }
    if (value === '{') braces.push(global && text(index - 4) === 'void' &&
      text(index - 3) === 'main' && text(index - 2) === '(' && text(index - 1) === ')');
    else if (value === '}') {
      if (!braces.length) return null;
      braces.pop();
    } else if (value === '(') parentheses++;
    else if (value === ')') parentheses--;
    else if (value === '[') brackets++;
    else if (value === ']') brackets--;
    if (parentheses < 0 || brackets < 0) return null;
  }
  return parentheses || brackets || braces.length ? null : { tokens, uses, text };
}

function simpleVec4(stage, index, qualifier) {
  const { tokens, text } = stage;
  return tokens[index].global && text(index - 2) === qualifier && text(index - 1) === 'vec4' &&
    text(index + 1) === ';' && [undefined, ';', '}'].includes(text(index - 3));
}

function lanes(swizzle) {
  if (!swizzle || swizzle.length > 4) return 0;
  const alphabet = ['xyzw', 'rgba', 'stpq'].find(group =>
    [...swizzle].every(letter => group.includes(letter)));
  if (!alphabet) return 0;
  return [...swizzle].reduce((mask, letter) => mask | 1 << alphabet.indexOf(letter), 0);
}

function resolutionWrite(stage, index, eligible) {
  const { text } = stage;
  if (!['*=', '/='].includes(text(index + 3))) return 0;
  const resolution = text(index + 4);
  if (!eligible.has(resolution) || text(index + 5) !== '.' || !lanes(text(index + 6))) return 0;
  if (text(index + 7) === ';') return index + 7;
  if (text(index + 7) === '/' && text(index + 8) === resolution &&
      text(index + 9) === '.' && lanes(text(index + 10)) && text(index + 11) === ';')
    return index + 11;
  return 0;
}

function resolutionPairWrite(stage, index, eligible, destination) {
  const { text } = stage;
  if (text(index + 2).length !== 2 || (destination & (destination - 1)) === 0 ||
      text(index + 4) !== 'vec2' || text(index + 5) !== '(') return 0;
  const varying = text(index), resolution = text(index + 10);
  if (!eligible.has(resolution)) return 0;
  // Match only scalar components of the form varying.x * resolution.z / resolution.x.
  const componentEnd = start => {
    const source = text(start + 2), numerator = text(start + 6), denominator = text(start + 10);
    if (text(start) !== varying || text(start + 1) !== '.' || source?.length !== 1 ||
        !lanes(source) || (lanes(source) & destination) || text(start + 3) !== '*' ||
        text(start + 4) !== resolution || text(start + 5) !== '.' ||
        numerator?.length !== 1 || !lanes(numerator) || text(start + 7) !== '/' ||
        text(start + 8) !== resolution || text(start + 9) !== '.' ||
        denominator?.length !== 1 || !lanes(denominator)) return 0;
    return start + 11;
  };
  const comma = componentEnd(index + 6);
  if (!comma || text(comma) !== ',') return 0;
  const close = componentEnd(comma + 1);
  return close && text(close) === ')' && text(close + 1) === ';' ? close + 1 : 0;
}

function fragmentReads(stage, name) {
  let declared = false, read = 0;
  for (const index of stage.uses.get(name) ?? []) {
    if (!declared && simpleVec4(stage, index, 'in')) {
      declared = true;
      continue;
    }
    const mask = stage.text(index + 1) === '.' && lanes(stage.text(index + 2));
    if (!declared || stage.tokens[index].global || stage.text(index - 1) === '.' || !mask) return null;
    read |= mask;
  }
  return declared ? read : null;
}

function unusedWrites(stage, name, eligible, read) {
  let declared = false;
  const candidates = [];
  for (const index of stage.uses.get(name)) {
    if (!declared && simpleVec4(stage, index, 'out')) {
      declared = true;
      continue;
    }
    const { tokens, text } = stage;
    if (!declared || tokens[index].global || text(index - 1) === '.') return [];
    if (tokens[index].statement && text(index + 1) === '=') continue;
    const mask = text(index + 1) === '.' && lanes(text(index + 2));
    if (!mask) return [];
    const directWrite = tokens[index].statement && text(index + 3) === '=';
    const end = tokens[index].statement && (directWrite
      ? resolutionPairWrite(stage, index, eligible, mask)
      : resolutionWrite(stage, index, eligible));
    if (end) candidates.push({ index, end, mask });
    // RHS varying references are visited separately and remain conservative reads.
    else if (!directWrite) read |= mask;
  }
  // A retained compound write reads its old value even when another candidate
  // writes only a subset of those lanes. Propagate that overlap before editing.
  let previous;
  do {
    previous = read;
    for (const { mask } of candidates) if (read & mask) read |= mask;
  } while (previous !== read);
  return candidates.filter(({ mask }) => !(read & mask));
}

function dropUnusedTextureResolutionWrites(vertex, fragment, slots) {
  if (!slots.size) return vertex;
  const v = scan(vertex), f = scan(fragment);
  if (!v || !f) return vertex;
  const eligible = new Set();
  for (const slot of slots) {
    const name = 'g_Texture' + slot + 'Resolution';
    const [declaration, ...uses] = v.uses.get(name) ?? [];
    if (declaration !== undefined && simpleVec4(v, declaration, 'uniform') &&
        uses.every(index => !v.tokens[index].global && v.text(index - 1) !== '.' &&
          v.text(index + 1) === '.' && lanes(v.text(index + 2)))) eligible.add(name);
  }
  if (!eligible.size) return vertex;

  const edits = [];
  for (const [name, indices] of v.uses) {
    if (!simpleVec4(v, indices[0], 'out')) continue;
    const read = fragmentReads(f, name);
    if (read !== null) edits.push(...unusedWrites(v, name, eligible, read));
  }
  if (!edits.length) return vertex;
  edits.sort((left, right) => left.index - right.index);
  const pieces = [];
  let offset = 0;
  for (const { index, end } of edits) {
    for (let i = index; i < end; i++) {
      const token = v.tokens[i];
      pieces.push(vertex.slice(offset, token.offset), ' '.repeat(token.text.length));
      offset = token.offset + token.text.length;
    }
  }
  return pieces.join('') + vertex.slice(offset);
}

module.exports = { dropUnusedTextureResolutionWrites };
