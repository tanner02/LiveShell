'use strict';

// GLSLang's numeric #line diagnostics identify failed conversions after
// preprocessing. Make only local, unambiguous HLSL numeric conversions.
const identifier = '[A-Za-z_]\\w*';
const glslType = '(?:void|bool|float|double|int|uint|[biud]?vec[234]|d?mat[234](?:x[234])?)';
const resize = (expression, width) => width === 1 ? `(${expression}).x` : `vec${width}(${expression})`;
const maskComments = source => source.replace(/\/\*[\s\S]*?\*\/|\/\/[^\r\n]*|"(?:\\.|[^"\\])*"/g,
  token => token.replace(/[^\r\n]/g, ' '));
const scalarType = type => type.match(/^\s*(?:(?:temp|const|global|uniform|highp|mediump|lowp)\s+)*(bool|float|int|uint)$/)?.[1];
const floatLiteral = /^[+-]?\s*(?:(?:\d+\.\d*|\.\d+)(?:e[+-]?\d+)?|\d+e[+-]?\d+)(?:f)?$/i;

function floatWidth(type) {
  const vector = type.match(/\b([234])-component vector of float$/);
  return vector ? Number(vector[1]) : /^\s*(?:[a-z]+\s+)*float$/.test(type) && !/\b(?:matrix|vector)\b/.test(type) ? 1 : 0;
}

function declarationType(source, name) {
  // Decline conflicts instead of assuming which scope an identifier names.
  const declarations = [...source.matchAll(new RegExp(`\\b(${identifier})\\s+${name}\\s*(?=[,;=)\\[])`, 'g'))];
  const types = new Set(declarations.map(match => match[1]).filter(type => type !== 'return'));
  return types.size === 1 ? [...types][0] : undefined;
}

function boolMultiplication(line, masked, source, type) {
  const pattern = new RegExp(`^\\s*(${identifier})\\s*\\*=\\s*(${identifier})\\s*$`);
  const replacements = [];
  for (const statement of masked.matchAll(/[^;]+;/g)) {
    const parts = statement[0].slice(0, -1).match(pattern);
    if (!parts || declarationType(source, parts[1]) !== type ||
        declarationType(source, parts[2]) !== 'bool') continue;
    const start = statement.index + statement[0].lastIndexOf(parts[2]);
    replacements.push([start, parts[2]]);
  }
  if (!replacements.length) return;
  for (const [start, name] of replacements.reverse())
    line = line.slice(0, start) + `${type}(${name})` + line.slice(start + name.length);
  return line;
}

function assignment(line, masked, diagnostic, source) {
  const error = diagnostic.match(/^'(?:assign|=)'\s*:\s*cannot convert from '([^']+)' to '([^']+)'/);
  if (!error) return;
  const sourceType = scalarType(error[1]), destinationType = scalarType(error[2]);
  if (sourceType && /^(?:int|uint)$/.test(destinationType)) {
    const parts = masked.match(new RegExp(`^(\\s*(?:(?:const|highp|mediump|lowp)\\s+)*(?:(?:int|uint)\\s+)?${identifier}\\s*=\\s*)([^;{}]+?)(\\s*;\\s*)$`)) ??
      masked.match(new RegExp(`^(\\s*for\\s*\\(\\s*${destinationType}\\s+${identifier}\\s*=\\s*)([^;{}]+?)(\\s*;)`));
    if (!parts) {
      if (sourceType === 'bool') return boolMultiplication(line, masked, source, destinationType);
      return;
    }
    if (/(?:^|[^=!<>])=(?!=)/.test(parts[2]) || commaList(masked, parts[1].length, ';')?.length !== 1) return;
    const start = parts[1].length, end = start + parts[2].length;
    return line.slice(0, start) + `${destinationType}(${line.slice(start, end)})` + line.slice(end);
  }
  const from = floatWidth(error[1]), to = floatWidth(error[2]);
  if (!to || !from || from === to || (from < to && from !== 1)) return;
  if (from === 1 && to > 1) {
    const declaration = splatDeclarationList(line, masked, to);
    if (declaration !== undefined) return declaration;
  }
  const parts = masked.match(new RegExp(`^(\\s*(?:(?:const|highp|mediump|lowp)\\s+)*(?:(?:vec[234]|float)\\s+)?${identifier}\\s*[+*/-]?=\\s*)([^;{}]+?)(\\s*;\\s*)$`));
  if (!parts || /(?:^|[^=!<>])=(?!=)/.test(parts[2]) ||
      commaList(masked, parts[1].length, ';')?.length !== 1) return;
  const start = parts[1].length, end = start + parts[2].length;
  return line.slice(0, start) + resize(line.slice(start, end), to) + line.slice(end);
}

function narrowVectorBinary(line, masked, source, operator, leftWidth, rightWidth) {
  const operands = [];
  for (const token of masked.matchAll(/\b[A-Za-z_]\w*\b/g)) {
    const start = token.index, name = token[0];
    if (/\.\s*$/.test(masked.slice(0, start))) continue;
    let end = start + name.length;
    const call = masked.slice(end).match(/^\s*\(/);
    if (call) {
      if (!/^vec[234]$/.test(name)) continue;
      const argumentsEnd = commaList(masked, end + call[0].length)?.at(-1)?.[1];
      if (argumentsEnd === undefined) continue;
      end = argumentsEnd + 1;
    }
    const tail = masked.slice(end).trimStart();
    if (/^[.\[]/.test(tail) ||
        (!tail.startsWith(operator) && !masked.slice(0, start).trimEnd().endsWith(operator))) continue;
    const width = argumentWidth(masked.slice(start, end), source);
    if (width === leftWidth || width === rightWidth) operands.push({ start, end, width });
  }
  const leftByEnd = new Map(operands.filter(({width}) => width === leftWidth).map(operand =>
    [operand.end + (masked.slice(operand.end).match(/^\s*/)[0].length), operand]));
  const rightByStart = new Map(operands.filter(({width}) => width === rightWidth).map(operand =>
    [operand.start, operand]));
  const candidates = [];
  for (let index = masked.indexOf(operator); index !== -1; index = masked.indexOf(operator, index + 1)) {
    const left = leftByEnd.get(index);
    const rightStart = index + 1 + masked.slice(index + 1).match(/^\s*/)[0].length;
    const right = rightByStart.get(rightStart);
    if (left && right) candidates.push(leftWidth > rightWidth ? left : right);
  }
  if (candidates.length !== 1) return;
  const [{ start, end }] = candidates;
  return line.slice(0, start) + resize(line.slice(start, end), Math.min(leftWidth,rightWidth)) + line.slice(end);
}

function binaryOperator(line, masked, diagnostic, source) {
  const error = diagnostic.match(/^'([-+*/%])'\s*:\s*wrong operand types: no operation '\1' exists that takes a left-hand operand of type '([^']+)' and a right operand of type '([^']+)'/);
  if (!error) return;
  const [, operator, left, right] = error;
  const widths = [floatWidth(left), floatWidth(right)];
  if (operator !== '%' && widths[0] !== widths[1] && widths.every(width => width >= 2))
    return narrowVectorBinary(line, masked, source, operator, ...widths);
  if (operator !== '+' && operator !== '%') return;
  const types = [scalarType(left), scalarType(right)];
  if (types[0] === 'uint' && /^\s*const int$/.test(right)) {
    const index = masked.indexOf(operator);
    if (index < 0 || index !== masked.lastIndexOf(operator) || !/[\w)\]]\s*$/.test(masked.slice(0, index))) return;
    const literal = masked.slice(index + 1).match(/^\s*(?:0|[1-9]\d*)(?=\s*[);,])/)?.[0];
    if (!literal) return;
    const end = index + 1 + literal.length;
    return line.slice(0, end) + 'u' + line.slice(end);
  }
  if (operator !== '%' || types.some(type => !/^(?:float|int|uint)$/.test(type)) || !types.includes('float')) return;
  // Handle a single remainder expression on the diagnosed line. Bracketed
  // operands are deliberately left to the compiler with compound expressions.
  const number = '(?:0[xX][0-9a-fA-F]+[uU]?|(?:\\d+(?:\\.\\d*)?|\\.\\d+)(?:[eE][+-]?\\d+)?[fFuU]?)';
  const operand = `[-+]?\\s*(?:${identifier}|${number})`;
  const parts = masked.match(new RegExp(`^(\\s*(?:(?:const|highp|mediump|lowp)\\s+)*(?:(?:float|int|uint)\\s+)?${identifier}\\s*=\\s*)(${operand})\\s*%\\s*(${operand})(\\s*;\\s*)$`));
  if (!parts) return;
  const position = masked.indexOf('%', parts[1].length);
  const end = masked.length - parts[4].length;
  const asFloat = (value, index) => types[index] === 'float' ? value : `float(${value})`;
  return line.slice(0, parts[1].length) + 'lsCompatFmod(' +
    asFloat(line.slice(parts[1].length, position).trim(), 0) + ', ' +
    asFloat(line.slice(position + 1, end).trim(), 1) + ')' + line.slice(end);
}

function commaList(line, from, terminator = ')') {
  const args = [];
  let nesting = 0, start = from;
  for (let i = start; i < line.length; ++i) {
    const token = line[i];
    if (token === '(' || token === '[') ++nesting;
    else if (token === ')' || token === ']') {
      if (nesting > 0) --nesting;
      else if (token === terminator) return [...args, [start, i]];
      else return;
    } else if (!nesting && token === ',') {
      args.push([start, i]);
      start = i + 1;
    } else if (token === terminator && !nesting) return [...args, [start, i]];
    else if (token === ';' || token === '{' || token === '}') return;
  }
}

function splatDeclarationList(line, masked, width) {
  const type = `vec${width}`;
  const prefix = masked.match(new RegExp(`^\\s*(?:(?:const|highp|mediump|lowp)\\s+)*${type}\\s+`));
  if (!prefix || !/^[^;{}]+;\s*$/.test(masked)) return;
  const declarations = commaList(masked, prefix[0].length, ';');
  if (!declarations || declarations.length < 2) return;
  const replacements = [];
  const declarator = new RegExp(`^(\\s*${identifier}\\s*)(?:=\\s*(.*?)\\s*)?$`);
  for (const [start, end] of declarations) {
    const part = masked.slice(start, end);
    const match = declarator.exec(part);
    if (!match || (match[2] !== undefined && !match[2])) return;
    if (match[2] === undefined || !floatLiteral.test(match[2])) continue;
    const first = start + part.indexOf(match[2], match[1].length + 1);
    replacements.push([first, first + match[2].length]);
  }
  if (!replacements.length) return;
  for (const [start, end] of replacements.reverse())
    line = line.slice(0, start) + `${type}(${line.slice(start, end)})` + line.slice(end);
  return line;
}

function argumentWidth(argument, source) {
  const constructor = argument.match(/^(float|vec[234])\s*\(/);
  if (constructor && commaList(argument, constructor[0].length)?.at(-1)[1] === argument.length - 1)
    return constructor[1] === 'float' ? 1 : Number(constructor[1].at(-1));
  if (floatLiteral.test(argument)) return 1;
  const product = argument.match(new RegExp(`^(${identifier})\\s*\\*\\s*(${identifier})$`));
  if (product) {
    const a = argumentWidth(product[1], source), b = argumentWidth(product[2], source);
    return a && b && (a === b || a === 1 || b === 1) ? Math.max(a,b) : 0;
  }
  if (!new RegExp(`^${identifier}$`).test(argument)) return 0;
  const type = declarationType(source, argument);
  return type === 'float' ? 1 : Number(type?.match(/^vec([234])$/)?.[1] || 0);
}

function call(line, masked, diagnostic, source) {
  const failure = diagnostic.match(/^'([A-Za-z_]\w*)'\s*:\s*no matching overloaded function found\s*$/);
  if (!failure) return;
  const name = failure[1];
  const declarations = [...source.matchAll(new RegExp(`\\b(${identifier})\\s+${name}\\s*\\(([^()]*)\\)\\s*[;{]`, 'g'))]
    .filter(match => match[1] !== 'return');
  const calls = [...masked.matchAll(new RegExp(`\\b${name}\\s*\\(`, 'g'))];
  if (calls.length !== 1) return;
  const args = commaList(masked, calls[0].index + calls[0][0].length);
  if (!args) return;
  if (!declarations.length) {
    if ((name === 'texture' || name === 'textureLod') &&
        (args.length === 3 || name === 'texture' && args.length === 2)) {
      const sampler = masked.slice(...args[0]).trim();
      const [start, end] = args[1];
      if (new RegExp(`^${identifier}$`).test(sampler) && declarationType(source, sampler) === 'sampler2D' &&
          argumentWidth(masked.slice(start, end).trim(), source) > 2)
        return line.slice(0, start) + resize(line.slice(start, end).trim(), 2) + line.slice(end);
    }
    if (name !== 'mix' || args.length !== 3) return;
    const [a, b, weight] = args.map(([start, end]) => argumentWidth(masked.slice(start, end).trim(), source));
    const width = Math.min(a, b);
    if (width < 2 || a === b || (weight !== 1 && weight !== width)) return;
    const [start, end] = args[a > b ? 0 : 1];
    return line.slice(0, start) + resize(line.slice(start, end).trim(), width) + line.slice(end);
  }
  const signature = declarations.map(match => match[2].split(',').map(param => {
    const p = param.trim().match(new RegExp(`^(?:in\\s+)?(?:(?:const|highp|mediump|lowp)\\s+)*(${glslType})(?:\\s+${identifier})?$`));
    return p?.[1];
  }));
  const params = signature[0];
  if (signature.some(types => types.length !== params.length || types.some((type, i) => !type || type !== params[i]))) return;
  if (args.length !== params.length) return;
  let rewritten = line;
  for (let i = args.length - 1; i >= 0; --i) {
    const [start, end] = args[i];
    const to = params[i] === 'float' ? 1 : Number(params[i].match(/^vec([234])$/)?.[1] || 0);
    const from = to ? argumentWidth(masked.slice(start, end).trim(), source) : 0;
    if (from > to) rewritten = rewritten.slice(0, start) + resize(line.slice(start, end).trim(), to) + rewritten.slice(end);
  }
  if (rewritten !== line) return rewritten;
}

function lowerNumericCompatibility(source, fileId, lineNumber, diagnostic) {
  const lines = source.split('\n');
  const masked = maskComments(source);
  const code = masked.split('\n');
  const matches = [];
  let file = 0, line = 1;
  for (let i = 0; i < code.length; ++i) {
    const directive = code[i].match(/^\s*#\s*line\s+(\d+)(?:\s+(\d+))?\s*$/);
    if (directive) {
      line = Number(directive[1]);
      if (directive[2] !== undefined) file = Number(directive[2]);
      continue;
    }
    if (file === fileId && line === lineNumber && code[i].trim()) matches.push(i);
    ++line;
  }
  if (matches.length !== 1) return source;
  const [index] = matches;
  if (code[index].length > 4096) return source;
  const updated = binaryOperator(lines[index], code[index], diagnostic, masked) ??
    assignment(lines[index], code[index], diagnostic, masked) ?? call(lines[index], code[index], diagnostic, masked);
  if (updated === undefined) return source;
  lines[index] = updated;
  return lines.join('\n');
}

function matchFragmentInputWidth(source, diagnostics) {
  const mismatch = /^ERROR: Linking vertex and fragment stages: Types must match:\n[\t ]+vertex stage: "[\t ]*(vec[234]) ([A-Za-z_]\w*)"\n[\t ]+fragment stage: "[\t ]*(vec[234]) \2"$/gm;
  const masked = maskComments(source);
  const edits = [], seen = new Set();
  let tokens;
  for (const [, vertexType, name, fragmentType] of diagnostics.matchAll(mismatch)) {
    if (vertexType === fragmentType || seen.has(name)) continue;
    seen.add(name);
    const binding = masked.match(new RegExp(`^[\\t ]*in\\s+(${fragmentType})(\\s+)${name}(?=\\s*;)`, 'm'));
    if (!binding) continue;
    const references = [...masked.matchAll(new RegExp(`\\b${name}\\b`, 'g'))];
    if (references[0]?.index !== binding.index + binding[0].length - name.length) continue;
    const producer = Number(vertexType.at(-1)), consumer = Number(fragmentType.at(-1));
    const width = Math.min(producer, consumer);
    const components = ['xyzw', 'rgba', 'stpq'].map(group => group.slice(0, width));
    const swizzle = new RegExp(`^\\s*\\.\\s*(?:${components.map(group => `[${group}]{1,4}`).join('|')})\\b`);
    const uses = references.slice(1);
    if (uses.some(reference => !swizzle.test(masked.slice(reference.index + name.length)))) {
      if (producer < consumer) continue;
      // A wider interface can still present the authored width to fragment
      // expressions. Leave shadowed bindings and preprocessor uses alone.
      const directive = new RegExp(`^[\\t ]*#.*\\b${name}\\b`, 'm');
      if (directive.test(masked)) continue;
      tokens ??= [...masked.matchAll(/[A-Za-z_]\w*|[^\s]/g)];
      const projected = [];
      let ambiguous = false;
      for (let i = 0; i < tokens.length; i++) {
        const token = tokens[i];
        if (token[0] !== name || token.index === references[0].index) continue;
        const previous = tokens[i - 1]?.[0], next = tokens[i + 1]?.[0];
        if (previous === '.') continue;
        if ((/^[A-Za-z_]\w*$/.test(previous ?? '') && !['return', 'else', 'do'].includes(previous)) ||
            (previous === ',' && ['=', ';', '[', ','].includes(next))) {
          ambiguous = true;
          break;
        }
        if (!swizzle.test(masked.slice(token.index + name.length)))
          projected.push([token.index, name.length, `(${name}.${components[0]})`]);
      }
      if (ambiguous) continue;
      edits.push(...projected);
    }
    const start = binding.index + binding[0].length - name.length - binding[2].length - fragmentType.length;
    edits.push([start, fragmentType.length, vertexType]);
  }
  if (!edits.length) return source;
  const output = [];
  let cursor = 0;
  for (const [start, length, replacement] of edits.sort((a, b) => a[0] - b[0])) {
    output.push(source.slice(cursor, start), replacement);
    cursor = start + length;
  }
  output.push(source.slice(cursor));
  return output.join('');
}

module.exports = { lowerNumericCompatibility, matchFragmentInputWidth };
