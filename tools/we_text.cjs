// Scene text uses offline font atlases.
'use strict';
const fs = require('node:fs'), path = require('node:path'), crypto = require('node:crypto');
const { resolveSource, collectStringLiterals, TOTAL_LIMIT } = require('./we_scenescript_source.cjs');
const { savedValue } = require('./we_parallax.cjs');
const LIMIT = 32 * 1024 * 1024, METRICS_LIMIT = 1024 * 1024, FONT_ASSET_LIMIT = 256;
const TEXT_EFFECTS_VERSION = 110;
const UNICODE_TEXT_VERSION = 111, GLYPH_LIMIT = 512, TEXT_LIMIT = 128;
const TEXT_LINE_LIMITS_VERSION = 125;
const TEXT_ANCHOR_VERSION = 130;
const TEXT_COPY_BACKGROUND_VERSION = 162;
const textAnchors = new Set(['center', 'top', 'topright', 'right', 'bottomright', 'bottom', 'bottomleft', 'left', 'topleft']);
function check(ok, message) { if (!ok) throw Error('Text atlas: ' + message); }
function object(v) { return v !== null && typeof v === 'object' && !Array.isArray(v); }
function finite(n, low, high) { return typeof n === 'number' && Number.isFinite(n) && n >= low && n <= high; }
function integer(n, low, high) { return Number.isSafeInteger(n) && n >= low && n <= high; }
function singleLineScalar(code) {
  return integer(code, 32, 0x10ffff) && !(code >= 0x7f && code <= 0x9f) &&
    !(code >= 0xd800 && code <= 0xdfff) && code !== 0x2028 && code !== 0x2029;
}
function textCodes(text) {
  if (typeof text !== 'string' || text.length > TEXT_LIMIT * 2) return;
  const codes = Array.from(text, c => c.codePointAt(0));
  if (codes.length <= TEXT_LIMIT && codes.every(singleLineScalar)) return codes;
}
function validReference(reference) {
  return typeof reference === 'string' && reference.length > 0 && reference.length <= 1024 && !/[\x00-\x1f\x7f]/.test(reference);
}
function fontAssetKey(name) {
  if (typeof name !== 'string' || name.length > 512 || /[^A-Za-z0-9 _.\/-]/.test(name) ||
      !/^fonts\//i.test(name) || !/\.(ttf|otf|ttc)$/i.test(name)) return;
  const parts = name.split('/');
  if (parts.some(part => !part || /^ |[. ]$/.test(part) ||
    /^(con|prn|aux|nul|com[1-9]|lpt[1-9])(?:\.|$)/i.test(part))) return;
  return name.toLowerCase();
}
function boundedRead(file, limit) {
  check(typeof file === 'string' && file.length <= 4096 && path.isAbsolute(file), 'mapping paths must be absolute');
  const stat = fs.statSync(file);
  check(stat.isFile() && stat.size <= limit, 'file exceeds bounded input limit');
  const data = fs.readFileSync(file); check(data.length === stat.size && data.length <= limit, 'file changed during read');
  return data;
}
function validateMapping(mapping) {
  check(object(mapping) && Object.keys(mapping).length <= 16, 'expected at most 16 explicit font references');
  const names = new Set();
  for (const [reference, entry] of Object.entries(mapping)) {
    check(validReference(reference), 'invalid font reference');
    const name = fontAssetKey(reference);
    if (name !== undefined) {
      check(!names.has(name), 'duplicate font asset reference');
      names.add(name);
    }
    check(object(entry) && Object.keys(entry).every(k => ['metricsFile', 'rgbaFile', 'fontSizePx', 'textPadding'].includes(k)), 'invalid mapping entry');
    for (const key of ['metricsFile', 'rgbaFile']) check(typeof entry[key] === 'string' && entry[key].length <= 4096 && path.isAbsolute(entry[key]), 'mapping paths must be absolute');
    check(finite(entry.fontSizePx, Number.MIN_VALUE, 2048) && finite(entry.textPadding, 0, 500000), 'explicit fontSizePx/textPadding required');
  }
  return mapping;
}
function readMapping(file) {
  file = path.resolve(file);
  const mapping = JSON.parse(boundedRead(file, METRICS_LIMIT).toString('utf8')), base = path.dirname(file);
  check(object(mapping), 'mapping JSON must be an object');
  for (const entry of Object.values(mapping)) {
    check(object(entry), 'invalid mapping entry');
    for (const key of ['metricsFile', 'rgbaFile']) {
      check(typeof entry[key] === 'string' && entry[key].length > 0, 'missing mapping path');
      entry[key] = path.resolve(base, entry[key]);
    }
  }
  return validateMapping(mapping);
}
function loadAtlas(entry, { unicode = false } = {}) {
  const raw = JSON.parse(boundedRead(entry.metricsFile, METRICS_LIMIT).toString('utf8'));
  check(object(raw) && raw.schema === 'liveshell-font-atlas-v1', 'unsupported metrics schema');
  const a = raw.atlas;
  check(object(a) && integer(a.width, 1, 2048) && integer(a.height, 1, 2048), 'invalid atlas dimensions');
  check(a.format === 'straight RGBA8' && a.rows === 'top-down' && a.rgbAllPixels === 255, 'atlas must be white straight RGBA8 in top-down rows');
  check(integer(a.gutter, 16, 256), 'at least16 transparent gutter pixels required');
  check(typeof a.sha256 === 'string' && /^[0-9a-f]{64}$/.test(a.sha256), 'missing raw SHA256');
  check(finite(raw.rasterEm, Number.MIN_VALUE, 2048) && finite(raw.ascent, 0, 4096) && finite(raw.descent, 0, 4096), 'invalid font metrics');
  const unitScale = 1 / raw.rasterEm;
  check(finite(unitScale, Number.MIN_VALUE, 1e9) && finite((raw.ascent + raw.descent) * unitScale, 0, 1e9), 'scaled font metrics exceed bounds');
  const glyphLimit = unicode ? GLYPH_LIMIT : 95;
  check(Array.isArray(raw.glyphs) && raw.glyphs.length <= glyphLimit, 'glyph count exceeds ' + glyphLimit);
  const seen = new Set(), glyphs = raw.glyphs.map(g => {
    const validCode = object(g) && singleLineScalar(g.cp) && (unicode || g.cp <= 126);
    check(validCode && !seen.has(g.cp), unicode ? 'invalid/duplicate single-line Unicode glyph' : 'invalid/duplicate ASCII glyph'); seen.add(g.cp);
    check(integer(g.x, 0, a.width) && integer(g.y, 0, a.height) && integer(g.w, 0, a.width - g.x) && integer(g.h, 0, a.height - g.y), 'glyph rectangle outside atlas');
    check((g.w === 0) === (g.h === 0), 'zero-area glyph must have both extents zero');
    check(finite(g.bearingX, -4096, 4096) && finite(g.bearingY, -4096, 4096) && finite(g.advance, 0, 4096), 'invalid glyph metric');
    if (g.w) check(g.w > 2 * a.gutter && g.h > 2 * a.gutter, 'glyph has no room for declared gutter');
    return { code: g.cp, x: g.x, y: g.y, width: g.w, height: g.h, bearingX: g.bearingX, bearingY: g.bearingY, advance: g.advance };
  });
  for (let i = 0; i < glyphs.length; ++i) for (let j = 0; j < i; ++j) {
    const g = glyphs[i], h = glyphs[j];
    check(!g.width || !h.width || g.x + g.width <= h.x || h.x + h.width <= g.x || g.y + g.height <= h.y || h.y + h.height <= g.y, 'overlapping glyph rectangles');
  }
  const rgba = boundedRead(entry.rgbaFile, 2048 * 2048 * 4);
  check(rgba.length === a.width * a.height * 4, 'RGBA byte count mismatch');
  check(crypto.createHash('sha256').update(rgba).digest('hex') === a.sha256, 'RGBA SHA256 mismatch');
  for (let i = 0; i < rgba.length; i += 4) check(rgba[i] === 255 && rgba[i + 1] === 255 && rgba[i + 2] === 255, 'nonwhite RGB atlas pixel');
  for (const g of glyphs) for (let y = 0; y < g.height; ++y) for (let x = 0; x < g.width; ++x) {
    if (x < a.gutter || y < a.gutter || x >= g.width - a.gutter || y >= g.height - a.gutter)
      check(rgba[((g.y + y) * a.width + g.x + x) * 4 + 3] === 0, 'nontransparent glyph gutter');
  }
  return { rgba, codes: seen, font: { atlasWidth: a.width, atlasHeight: a.height, em: raw.rasterEm, ascent: raw.ascent, descent: raw.descent, glyphs } };
}
function createFontAtlasImporter(manifest, io) {
  const mapping = io.fontAtlases === undefined ? undefined : validateMapping(io.fontAtlases), cache = new Map();
  const names = new Map();
  for (const reference of Object.keys(mapping || {})) {
    const name = fontAssetKey(reference);
    if (name !== undefined) names.set(name, reference);
  }
  function explicitKey(reference) {
    if (mapping === undefined || !validReference(reference)) return undefined;
    if (Object.hasOwn(mapping, reference)) return reference;
    const known = names.get(fontAssetKey(reference));
    if (known !== undefined) return known;
    if (Object.hasOwn(mapping, '*')) return '*';
  }
  function mappingKey(reference) {
    return explicitKey(reference) ?? (io.bakeFont?.supports(reference) ? reference : undefined);
  }
  const entry = key => mapping && Object.hasOwn(mapping, key) ? mapping[key] : undefined;
  const cacheKey = key => (entry(key) ? undefined : io.bakeFont?.key?.(key)) ?? fontAssetKey(key) ?? key;
  const extraCodes = new Map();
  function collectCodes(key, codes) {
    if (key === undefined || entry(key)) return;
    if (!codes?.length) return;
    const face = cacheKey(key), extras = extraCodes.get(face) || new Set();
    for (const code of codes) {
      if (extras.size === GLYPH_LIMIT - 95) break;
      if (code > 126) extras.add(code);
    }
    if (extras.size) extraCodes.set(face, extras);
  }
  function getAtlas(key) {
    const face = cacheKey(key), mapped = entry(key), cached = cache.get(face);
    if (cached) return cached;
    const codes = extraCodes.get(face);
    let files = mapped;
    if (!files && codes?.size) {
      try { files = io.bakeFont.bake(key, [...codes].sort((a, b) => a - b)); }
      catch (error) { io.warn('Could not bake Unicode glyphs for ' + JSON.stringify(key) + ': ' + error.message); }
    }
    return loadAtlas(files ?? io.bakeFont.bake(key), { unicode: true });
  }
  function addAtlas(key, atlas) {
    if (atlas.index !== undefined) return atlas;
    const index = manifest.scene.fonts?.length || 0, asset = manifest.assets.length;
    check(index < 16, 'font count exceeds 16');
    check(asset < 1024, 'too many assets');
    const offset = io.payload.reduce((sum, bytes) => sum + bytes.length, 0);
    if (offset + atlas.rgba.length > LIMIT) {
      io.onRasterBudget?.();
      check(false, 'asset payload exceeds 32 MiB');
    }
    const font = { asset, ...atlas.font };
    manifest.assets.push({ name: 'font-atlas/' + index, offset, length: atlas.rgba.length, width: font.atlasWidth, height: font.atlasHeight });
    io.payload.push(atlas.rgba); (manifest.scene.fonts ||= []).push(font);
    if (font.glyphs.some(glyph => glyph.code > 126))
      manifest.version = Math.max(manifest.version || 1, UNICODE_TEXT_VERSION);
    atlas.index = index; atlas.asset = asset; cache.set(cacheKey(key), atlas);
    return atlas;
  }
  function collectFontAssets(sourceNames) {
    const sourceByKey = new Map(sourceNames.map(name => [fontAssetKey(name), name]));
    const known = new Map(names);
    for (const [key, name] of sourceByKey) known.set(key, name);
    const assets = [], failed = new Set();
    for (const [nameKey, name] of known) {
      if (assets.length === FONT_ASSET_LIMIT) {
        io.warn('SceneScript font catalog stopped after 256 entries.');
        break;
      }
      const key = explicitKey(name);
      let font = cache.get(nameKey)?.index ?? -1;
      if (key !== undefined && !failed.has(key)) {
        try { font = addAtlas(key, getAtlas(key)).index; }
        catch (error) {
          if (!io.partial) throw error;
          io.warn('Omitted SceneScript atlas for ' + JSON.stringify(key) + ': ' + error.message);
          failed.add(key);
        }
      }
      if (sourceByKey.has(nameKey) || font >= 0) assets.push({ name, font });
    }
    return assets;
  }
  return { mappingKey, entry, getAtlas, addAtlas, collectFontAssets, collectCodes };
}
function createTextImporter(manifest, io, objects, parents, camera, layerLimit) {
  const { mappingKey, entry: fontEntry, getAtlas, addAtlas, collectCodes } = io.fontAtlasImporter ?? createFontAtlasImporter(manifest, io);
  const candidates = objects.filter(obj => Object.hasOwn(obj, 'text') && typeof obj.image !== 'string');
  const sourceCache = io.sceneScriptSourceCache ?? new Map(), scanned = new Map();
  let scannedBytes = 0;
  for (const obj of candidates) collectCodes(mappingKey(obj.font), textCodes(io.value(obj.text)));
  for (const obj of candidates) {
    const key = mappingKey(obj.font);
    if (!object(obj.text) || key === undefined || fontEntry(key)) continue;
    const { user, script, scriptproperties } = obj.text;
    const userName = typeof user === 'string' ? user : object(user) && user.condition === undefined ? user.name : undefined;
    if (typeof userName === 'string' && io.properties && Object.hasOwn(io.properties, userName)) {
      const declaration = io.properties[userName];
      if (object(declaration) && !['color', 'bool', 'slider'].includes(declaration.type)) {
        collectCodes(key, textCodes(declaration.value));
        if (declaration.type === 'combo' && Array.isArray(declaration.options) && declaration.options.length <= 128) {
          for (const option of declaration.options) collectCodes(key, textCodes(option?.value));
        }
      }
    }
    if (typeof script === 'string' && script.trim()) {
      if (!scanned.has(script) && scannedBytes < TOTAL_LIMIT) {
        const codes = new Set();
        try {
          const source = resolveSource(script, io, sourceCache);
          scannedBytes += Buffer.byteLength(source);
          if (scannedBytes <= TOTAL_LIMIT) collectStringLiterals(source, literal => {
            for (const code of textCodes(literal) ?? []) {
              if (code > 126 && codes.size < GLYPH_LIMIT - 95) codes.add(code);
            }
          });
        } catch {} // Binding processing reports invalid or missing script sources.
        scanned.set(script, codes);
      }
      const codes = scanned.get(script);
      if (codes?.size) collectCodes(key, [...codes]);
      if (object(scriptproperties)) {
        for (const prop of Object.values(scriptproperties).slice(0, 128)) collectCodes(key, textCodes(prop));
      }
    }
  }
  function mapped(obj) { return mappingKey(obj.font) !== undefined; }
  function explicit(obj) { return fontEntry(mappingKey(obj.font)) !== undefined; }
  function add(obj, node, normalizeEffects) {
    const { vector, value, number } = io;
    const key = mappingKey(obj.font), entry = fontEntry(key);
    check(manifest.scene.layers.length < layerLimit, 'too many scene layers');
    for (const key of ['particle', 'model', 'puppet', 'sound', 'image', 'material', 'instance', 'blending', 'blend', 'blendmode', 'shader', 'sourceblending'])
      check(obj[key] == null, 'unsupported text feature ' + key);
    const anchor = obj.anchor === 'none' ? undefined : obj.anchor;
    check(anchor === undefined || textAnchors.has(anchor), 'text anchoring unsupported');
    check(!object(obj.size) || !['script', 'user', 'animation'].some(key => Object.hasOwn(obj.size, key)),
      'dynamic text layout unsupported: size');
    for (const key of ['pointsize', 'padding']) {
      const raw = obj[key];
      if (!object(raw)) continue;
      check(!Object.hasOwn(raw, 'script') && !Object.hasOwn(raw, 'animation'), 'dynamic text layout unsupported: ' + key);
      if (Object.hasOwn(raw, 'user'))
        check(typeof raw.user === 'string' && raw.user.trim() &&
          Object.keys(raw).every(field => field === 'user' || field === 'value'), 'invalid text layout setting: ' + key);
    }
    for (const key of ['opaquebackground', 'wrap', 'wordwrap', 'blockalign', 'castshadow', 'shadow', 'perspective', 'passthrough', 'rendertarget', 'renderTarget'])
      check(obj[key] === undefined || obj[key] === false, 'unsupported text feature ' + key);
    check(obj.copybackground === undefined || typeof obj.copybackground === 'boolean', 'static boolean required for copybackground');
    const copyBackground = obj.copybackground === true;
    if (copyBackground)
      check((obj.brightness === undefined || obj.brightness === 1) &&
        (obj.colorBlendMode === undefined || obj.colorBlendMode === 0) &&
        (obj.clearalpha === undefined || obj.clearalpha === false), 'unsupported Copy Background text layer state');
    for (const key of ['limitwidth', 'limitrows', 'limituseellipsis'])
      check(obj[key] === undefined || typeof obj[key] === 'boolean', 'static boolean required for ' + key);
    const lineLimits = {};
    if (obj.limitwidth) {
      check(finite(obj.maxwidth, Number.MIN_VALUE, 1e6), 'invalid active text maxwidth');
      lineLimits.textMaxWidth = obj.maxwidth;
    }
    if (obj.limitrows) {
      check(integer(obj.maxrows, 1, TEXT_LIMIT), 'invalid active text maxrows');
      lineLimits.textMaxRows = obj.maxrows;
    }
    if (obj.limituseellipsis && obj.limitwidth && obj.limitrows) lineLimits.textEllipsis = true;
    check(obj.effects === undefined || Array.isArray(obj.effects), 'text effects must be an array');
    const pending = [{ value: obj, depth: 0 }]; let visited = 0;
    while (pending.length) {
      const item = pending.pop(); if (!item.value || typeof item.value !== 'object') continue;
      check(++visited <= 4096 && item.depth <= 32, 'text descriptor complexity limit');
      for (const [key, child] of Object.entries(item.value)) {
        if (!item.effect && (key === 'animation' || key === 'animations'))
          check(child === undefined || child === null || (Array.isArray(child) && child.length === 0),
            'text/property animations unsupported');
        if (key !== 'scriptproperties') pending.push({ value: child, depth: item.depth + 1,
          effect: item.effect || (item.depth === 0 && key === 'effects') });
      }
    }
    for (let at = node; at >= 0; at = parents[at]) {
      const ancestor = objects[at], angles = vector(ancestor.angles, [0, 0, 0]);
      check(angles.length === 3 && angles[0] === 0 && angles[1] === 0 && !value(ancestor.perspective, false), 'out-of-plane text or ancestor transform');
    }
    if (camera) {
      const eye = vector(camera.eye, [0, 0, 0]), center = vector(camera.center, [0, 0, -1]), up = vector(camera.up, [0, 1, 0]);
      check(eye.length === 3 && center.length === 3 && up.length === 3 && eye[0] === center[0] && eye[1] === center[1] && up[2] === 0, 'out-of-plane text camera');
    }
    check(['left', 'center', 'right'].includes(obj.horizontalalign) && ['top', 'center', 'bottom'].includes(obj.verticalalign), 'explicit supported text alignment required');
    check(obj.size !== undefined, 'explicit text size required');
    const size = vector(obj.size, []);
    let fontSizePx = entry?.fontSizePx, textPadding = entry?.textPadding;
    if (!entry) {
      // Use 96 pixels per inch as the host's point-to-pixel convention.
      const pointSize = savedValue(obj.pointsize, io.properties, io.warn, 'Text point size');
      check(typeof pointSize === 'number' || typeof pointSize === 'string', 'automatic font sizing requires a static pointsize');
      fontSizePx = Number(pointSize) * (96 / 72);
      const rawPadding = obj.padding === undefined ? 0 : savedValue(obj.padding, io.properties, io.warn, 'Text padding');
      let padding = typeof rawPadding === 'number' ? [rawPadding, rawPadding] : vector(rawPadding, []);
      if (padding.length === 1) padding = [padding[0], padding[0]];
      check(finite(fontSizePx, Number.MIN_VALUE, 2048), 'automatic font sizing requires a static pointsize');
      check(padding.length === 2 && padding[0] === padding[1] && finite(padding[0], 0, 500000),
        'automatic font sizing requires equal horizontal and vertical padding');
      textPadding = padding[0];
    }
    check(size.length === 2 && size.every(n => finite(n, Number.MIN_VALUE, 1e6)) && textPadding * 2 <= Math.min(...size), 'invalid text box/padding');
    const text = value(obj.text), codes = textCodes(text);
    check(codes !== undefined, 'initial text must contain at most 128 single-line Unicode scalars');
    const alpha = number(obj.alpha, 1), color = vector(obj.color, [1, 1, 1]);
    check(finite(alpha, 0, 1) && color.length === 3 && color.every(n => finite(n, 0, 1)), 'invalid text alpha/color');
    const atlas = getAtlas(key);
    for (const code of codes) check(atlas.codes.has(code), 'initial text glyph missing: U+' + code.toString(16).toUpperCase().padStart(4, '0'));
    const scale = fontSizePx / atlas.font.em;
    check(finite(scale, 0, 1e9) && finite((atlas.font.ascent + atlas.font.descent) * scale, 0, 1e9), 'scaled font metrics exceed bounds');
    let advance = 0;
    for (const code of codes) advance += atlas.font.glyphs.find(g => g.code === code).advance * scale;
    check(finite(advance, 0, 1e9), 'scaled text advance exceeds bounds');
    // Effect admission can fail or consume the remaining asset space. Only
    // publish the atlas and its cache entry after the effect chain is ready.
    const effects = obj.effects?.length ? normalizeEffects(copyBackground) : [];
    if (copyBackground) {
      check(effects.length > 0, 'Copy Background text requires a supported local effect');
      check(!effects.some(effect => effect.type === 'sourceshader' || effect.type === 'shadergraph' ||
        ((effect.type === 'shine' || effect.type === 'godrays') && effect.copyBackground)),
      'Copy Background text is incompatible with source shaders and projected ray effects');
    }
    addAtlas(key, atlas);
    const layer = { node, asset: atlas.asset, font: atlas.index, text, fontSizePx, textPadding,
      textHorizontal: obj.horizontalalign, textVertical: obj.verticalalign, x: 0, y: 0, width: size[0], height: size[1],
      scaleX: 1, scaleY: 1, angle: 0, alpha, color, visible: true, blend: 'source-over', effects, ...lineLimits };
    if (anchor !== undefined) layer.textAnchor = anchor;
    manifest.scene.layers.push(layer); manifest.version = Math.max(manifest.version || 1, effects.length ? TEXT_EFFECTS_VERSION : 11);
    if (obj.limitwidth || obj.limitrows) manifest.version = Math.max(manifest.version, TEXT_LINE_LIMITS_VERSION);
    if (anchor !== undefined) manifest.version = Math.max(manifest.version, TEXT_ANCHOR_VERSION);
    if (copyBackground) {
      layer.copyBackground = true;
      manifest.version = Math.max(manifest.version, TEXT_COPY_BACKGROUND_VERSION);
      io.warn('Text object ' + obj.id + ': Copy Background draws live glyphs over the projected earlier scene before local effects. This order is inferred and Wallpaper Engine parity is unverified.');
    }
    const fontNote = key === '*' ? 'Text font ' + JSON.stringify(obj.font) + ' uses the fallback atlas from "*"' : 'Text font ' + obj.font;
    const coverage = atlas.font.glyphs.some(glyph => glyph.code > 126) ? 'single-line Unicode glyphs' : 'printable ASCII';
    if (entry)
      io.warn(fontNote + ': explicit authored fontSizePx=' + fontSizePx + ', textPadding=' + textPadding + '; source pointsize/padding/DPI are not inferred; atlas coverage includes ' + coverage + '.');
    else io.warn(fontNote + ' was baked automatically. Point size uses 96 dpi and the atlas supports ' + coverage + '.');
    if (!entry) for (const key of ['pointsize', 'padding']) {
      if (object(obj[key]) && Object.hasOwn(obj[key], 'user'))
        io.warn('Text object ' + obj.id + ' resolves ' + key + ' for setting ' + JSON.stringify(obj[key].user) + ' at import time.');
    }
    return layer;
  }
  return { mapped, explicit, add };
}
module.exports = { readMapping, validateMapping, loadAtlas, createTextImporter, createFontAtlasImporter, fontAssetKey,
  FONT_ASSET_LIMIT, TEXT_EFFECTS_VERSION };
