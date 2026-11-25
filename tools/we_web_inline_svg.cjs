// Discover static SVG data URLs already present in authored CSS and script text.
'use strict';
const crypto = require('node:crypto');
const { prepareSvg } = require('./we_web_svg.cjs');

const urlLimit = 8192, totalLimit = 64 * 1024, countLimit = 16, scanLimit = 256;

function decode(raw, header) {
  const payload = raw.slice(header.length);
  if (!/;base64,$/i.test(header)) return Buffer.from(decodeURIComponent(payload));
  const text = decodeURIComponent(payload);
  const bytes = Buffer.from(text, 'base64');
  const encoded = bytes.toString('base64');
  if (text !== encoded && text !== encoded.replace(/=+$/, ''))
    throw Error('Invalid inline SVG base64');
  return bytes;
}

function discoverInlineSvg(sources, warn) {
  const images = [], seen = new Set();
  let total = 0, attempts = 0;
  for (const source of sources) {
    // A CSS quote may be escaped once inside a JavaScript string. The URL
    // itself must be a literal and is retained byte for byte for lookup.
    const pattern = /(?<![A-Za-z0-9_$-])url\(\s*(\\?["']|)(data:image\/svg\+xml(?:;charset=utf-8)?(?:;base64)?,)/gi;
    for (const match of source.matchAll(pattern)) {
      const [, delimiter, header] = match;
      const begin = match.index + match[0].length - header.length;
      const tail = source.slice(begin + header.length, begin + urlLimit + 128);
      const end = delimiter ? tail.indexOf(delimiter) : tail.search(/[\s)]/);
      if (++attempts > scanLimit) { warn('Inline SVG discovery candidate limit reached.'); return images; }
      if (end < 0) { warn('Skipped inline SVG URL exceeding size or syntax limits.'); continue; }
      if (!/^\s*\)/.test(tail.slice(end + delimiter.length))) continue;
      const dataUrl = header + tail.slice(0, end);
      if (seen.has(dataUrl)) continue;
      seen.add(dataUrl);
      const size = Buffer.byteLength(dataUrl);
      if (size > urlLimit || /[\\\x00-\x1f\x7f]/.test(dataUrl)) {
        warn('Skipped inline SVG URL exceeding size or syntax limits.');
        continue;
      }
      if (images.length >= countLimit) {
        warn('Inline SVG image catalog limit reached.');
        return images;
      }
      if (total + size > totalLimit) {
        warn('Inline SVG image catalog limit reached.');
        continue;
      }
      try {
        const prepared = prepareSvg(decode(dataUrl, header));
        const key = crypto.createHash('sha256').update(dataUrl).digest('hex');
        images.push({ ...prepared, name: '.liveshell-inline/' + key + '.svg', dataUrl });
        total += size;
      } catch (error) {
        warn('Skipped unsupported inline SVG image: ' + error.message);
      }
    }
  }
  return images;
}

module.exports = { discoverInlineSvg };
