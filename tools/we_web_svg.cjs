// Validate and serialize a static, self-contained SVG subset before rasterization.
'use strict';

const SVG_NS = 'http://www.w3.org/2000/svg';
const SOURCE_LIMIT = 256 * 1024;
const NUMBER = '[+-]?(?:[0-9]+(?:\\.[0-9]*)?|\\.[0-9]+)(?:[eE][+-]?[0-9]+)?';
const numberPattern = new RegExp(`^${NUMBER}$`);
const pathToken = new RegExp(`[MmZzLlHhVvCcSsQqTtAa]|${NUMBER}`, 'g');
const classPattern = /^[a-zA-Z_][a-zA-Z0-9_-]*$/;
const colorPattern = /^(?:none|black|white|transparent|#[0-9a-f]{3}|#[0-9a-f]{6})$/i;
const children = {
  svg: new Set(['defs', 'style', 'title', 'g', 'circle', 'path', 'polygon']),
  defs: new Set(['style']),
  g: new Set(['title', 'g', 'circle', 'path', 'polygon'])
};
const painted = new Set(['svg', 'g', 'path', 'circle', 'polygon']);

function check(ok, message) {
  if (!ok) throw Error(message);
}

function number(value) {
  check(numberPattern.test(value) && Math.abs(Number(value)) <= 1e6, 'Invalid SVG number');
  return Number(value);
}

function numbers(value) {
  return value.trim().split(/\s*,\s*|\s+/).map(number);
}

function length(value) {
  const pixels = number(value.replace(/px$/, ''));
  check(pixels >= 0, 'Invalid SVG length');
  return pixels;
}

function paint(name, value) {
  if (name === 'fill' || name === 'stroke') {
    check(colorPattern.test(value), 'Unsupported SVG paint');
  } else if (name === 'stroke-width') {
    length(value);
  } else if (name === 'stroke-dasharray') {
    const lengths = value.trim().split(/\s*,\s*|\s+/).map(length);
    check(lengths.length <= 64 && lengths.some(n => n > 0), 'Invalid SVG dash array');
  } else if (name === 'stroke-miterlimit') {
    check(number(value) >= 1, 'Invalid SVG miter limit');
  } else if (['opacity', 'fill-opacity', 'stroke-opacity'].includes(name)) {
    const opacity = number(value);
    check(opacity >= 0 && opacity <= 1, 'Invalid SVG opacity');
  } else {
    throw Error('Unsupported SVG paint property: ' + name);
  }
  return value;
}

function stylesheet(source) {
  let css = '';
  const rule = /\s*([^{}]+)\{([^{}]*)\}/y;
  source = source.trim();
  while (rule.lastIndex < source.length) {
    const match = rule.exec(source);
    check(match, 'Unsupported SVG stylesheet');
    const selectors = match[1].split(',').map(value => value.trim());
    check(selectors.every(value => value[0] === '.' && classPattern.test(value.slice(1))),
      'Unsupported SVG stylesheet selector');
    const declarations = match[2].split(';').map(value => value.trim()).filter(Boolean);
    css += selectors.join(',') + '{';
    for (const declaration of declarations) {
      const parts = declaration.split(':').map(value => value.trim());
      check(parts.length === 2, 'Unsupported SVG style declaration');
      css += parts[0] + ':' + paint(...parts) + ';';
    }
    css += '}';
  }
  return css;
}

function pathData(value) {
  check(/^[Mm]/.test(value) && !value.replace(pathToken, '').replace(/[\t\r\n ,]/g, ''),
    'Unsupported SVG path data');
  for (const token of value.matchAll(pathToken)) {
    if (numberPattern.test(token[0])) number(token[0]);
  }
  return value;
}

function prepareSvg(data) {
  check(data.length <= SOURCE_LIMIT, 'SVG source exceeds 256KiB');
  const source = new TextDecoder('utf-8', {fatal: true}).decode(data).trim();
  const element = /<\/?[a-zA-Z]+(?:[\t\r\n ]+[a-zA-Z][a-zA-Z0-9-]*[\t\r\n ]*=[\t\r\n ]*(?:"[^"<]*"|'[^'<]*'))*[\t\r\n ]*\/?>|[^<]+/y;
  let svg = '', size;
  const stack = [];
  let count = 0;
  while (element.lastIndex < source.length) {
    const entry = element.exec(source);
    check(entry, 'Unsupported SVG XML syntax');
    const token = entry[0], parent = stack.at(-1);
    if (token[0] !== '<') {
      if (parent === 'style') svg += stylesheet(token);
      else check(parent === 'title' || !token.trim(), 'Unsupported SVG text content');
      continue;
    }
    if (token.startsWith('</')) {
      const name = token.slice(2, -1).trim();
      check(parent === name, 'Mismatched SVG closing tag');
      stack.pop();
      if (name !== 'title') svg += `</${name}>`;
      continue;
    }
    const name = /^<([a-zA-Z]+)/.exec(token)[1];
    check(parent ? children[parent]?.has(name) : name === 'svg' && !size,
      'Unsupported SVG element: ' + name);
    check(++count <= 4096 && stack.length < 32, 'SVG element count or depth exceeds limit');
    const attributes = new Map();
    for (const match of token.matchAll(/([a-zA-Z][a-zA-Z0-9-]*)\s*=\s*(?:"([^"]*)"|'([^']*)')/g)) {
      const key = match[1];
      check(!attributes.has(key), 'Duplicate SVG attribute: ' + key);
      attributes.set(key, (match[2] ?? match[3]).trim());
    }
    let output = '';
    for (const [key, value] of attributes) {
      if (key === 'id' || key === 'data-name') continue;
      if (key === 'xmlns' && name === 'svg') check(value === SVG_NS, 'Unsupported SVG namespace');
      else if (key === 'viewBox' && name === 'svg') numbers(value);
      else if ((key === 'width' || key === 'height') && name === 'svg') length(value);
      else if (key === 'class' && name !== 'svg' && painted.has(name)) {
        check(value.split(/\s+/).every(word => classPattern.test(word)), 'Unsupported SVG class');
      } else if (key === 'd' && name === 'path') pathData(value);
      else if (key === 'points' && name === 'polygon') {
        const points = numbers(value);
        check(points.length >= 6 && points.length <= 8192 && points.length % 2 === 0,
          'Invalid SVG polygon points');
      }
      else if ((key === 'cx' || key === 'cy') && name === 'circle') number(value);
      else if (key === 'r' && name === 'circle') length(value);
      else if (painted.has(name)) paint(key, value);
      else throw Error('Unsupported SVG attribute: ' + key);
      if (key !== 'xmlns') output += ` ${key}="${value}"`;
    }
    if (name === 'svg') {
      const box = attributes.has('viewBox') ? numbers(attributes.get('viewBox')) : undefined;
      check(!box || (box.length === 4 && box[2] > 0 && box[3] > 0), 'Invalid SVG viewBox');
      const width = attributes.has('width') ? length(attributes.get('width')) : box?.[2];
      const height = attributes.has('height') ? length(attributes.get('height')) : box?.[3];
      check(width > 0 && height > 0, 'SVG requires finite positive dimensions or viewBox');
      size = {width: Math.round(width) || 1, height: Math.round(height) || 1};
      output += ` xmlns="${SVG_NS}"`;
    }
    if (name === 'path') check(attributes.has('d'), 'Missing SVG path data');
    if (name === 'circle') check(attributes.has('r'), 'Missing SVG circle radius');
    if (name === 'polygon') check(attributes.has('points'), 'Missing SVG polygon points');
    const selfClosing = token.endsWith('/>');
    if (name !== 'title') svg += `<${name}${output}${selfClosing ? '/>' : '>'}`;
    if (!selfClosing) stack.push(name);
  }
  check(size && stack.length === 0, 'Incomplete SVG document');
  return {...size, data: Buffer.from(svg)};
}

module.exports = {prepareSvg};
