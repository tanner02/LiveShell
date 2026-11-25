// Inert authored property timeline data, independently normalized from saved schema.
'use strict';
const { lookupAll, shaderTimeline, shaderTimelineTypes, shaderUniformLimit } = require('./we_effect_bindings.cjs');
const PROPERTIES = new Set(['origin', 'scale', 'angles', 'color', 'alpha']);
const RAD_TO_DEG = 180 / Math.PI;
const TRACK_EVENT_LIMIT = 128, SCENE_EVENT_LIMIT = 1024;
function check(ok, message) { if (!ok) throw Error(message); }
function finite(value, label) {
  check(typeof value === 'number' && Number.isFinite(value) && Math.abs(value) <= 1e9,
    'Invalid property animation ' + label);
  return value;
}
function flag(value, label) {
  if (value === undefined || value === null) return false;
  check(typeof value === 'boolean', 'Invalid property animation ' + label);
  return value;
}
function object(value) { return value !== null && typeof value === 'object' && !Array.isArray(value); }
function animationTargetKey({ node, property, effect, pass, uniform }) {
  if (property === 'shakeStrength') return [node, property, effect].join(':');
  return property === 'shaderUniform' ? [node, property, effect, pass, uniform].join(':') : node + ':' + property;
}

function normalizeEvents(raw, length, available, location, warn) {
  if (raw == null) return [];
  if (!Array.isArray(raw)) {
    warn('Ignored malformed property animation events: ' + location + ' (expected an array)');
    return [];
  }
  const limit = Math.min(TRACK_EVENT_LIMIT, available), events = [];
  let malformed = 0, index = 0;
  for (; index < raw.length && events.length < limit; index++) {
    const marker = raw[index];
    if (!object(marker) || !Number.isFinite(marker.frame) || marker.frame < 0 || marker.frame > length ||
        typeof marker.name !== 'string' || !marker.name.length || marker.name.length > 128 ||
        !marker.name.isWellFormed()) {
      malformed++;
      continue;
    }
    events.push({ frame: marker.frame, name: marker.name });
  }
  if (malformed) warn('Ignored ' + malformed + ' malformed property animation event(s): ' + location);
  if (index < raw.length)
    warn('Property animation event ' + (available < TRACK_EVENT_LIMIT ? 'scene' : 'track') + ' limit reached: ' + location);
  return events.sort((a, b) => a.frame - b.frame);
}

function collectPropertyAnimations(scene, manifest, io) {
  const objects = scene.objects || [], nodes = manifest.scene?.nodes;
  check(Array.isArray(objects) && Array.isArray(nodes) && nodes.length <= 512,
    'Invalid property animation graph');
  const rawById = new Map(), nodeById = new Map();
  for (const raw of objects) {
    check(object(raw) && Number.isSafeInteger(raw.id) && !rawById.has(raw.id),
      'Invalid property animation object ID');
    rawById.set(raw.id, raw);
  }
  nodes.forEach((node, i) => {
    check(object(node) && rawById.has(node.id) && !nodeById.has(node.id),
      'Invalid property animation node ID');
    nodeById.set(node.id, i);
  });

  const records = [], supportedLocations = new Set();
  const shaderCandidates = [], shakeCandidates = [], shaderBySourceEffect = new Map();
  for (const layer of manifest.scene.layers || []) {
    const raw = rawById.get(nodes[layer.node].id);
    for (const [effect, value] of (layer.effects || []).entries()) {
      for (const meta of lookupAll(value)) {
        if (meta.objectID === raw.id && meta.property === 'shakeStrength') {
          shakeCandidates.push({ id: raw.id, wrapper: meta.setting,
            target: { node: layer.node, owner: 'effect', effect, property: meta.property },
            location: 'object ' + raw.id + ' effect ' + meta.sourceIndex + ' Shake strength' });
          continue;
        }
        if (meta.objectID !== raw.id || meta.property !== 'shaderUniform' ||
            !shaderTimeline(meta.setting, meta.valueType)) continue;
        const sourceEffect = raw.effects[meta.sourceIndex];
        const target = { node: layer.node, owner: 'effect', effect, property: meta.property, pass: meta.pass, uniform: meta.uniform };
        const location = 'object ' + raw.id + ' effect ' + meta.sourceIndex + ' ' + sourceEffect.file +
          ' pass ' + (meta.pass + 1) + ' Uniform ' + meta.key;
        const candidate = { id: raw.id, key: meta.key, sourceEffect, target, wrapper: meta.setting, location,
          valueType: meta.valueType, initial: meta.initial };
        shaderCandidates.push(candidate);
        const siblings = shaderBySourceEffect.get(sourceEffect) || [];
        siblings.push(candidate);
        shaderBySourceEffect.set(sourceEffect, siblings);
        if (Number.isSafeInteger(sourceEffect.id)) {
          const sameId = shaderBySourceEffect.get(sourceEffect.id) || [];
          sameId.push(candidate);
          shaderBySourceEffect.set(sourceEffect.id, sameId);
        }
      }
    }
  }

  function resolveParent(rawParent, id, candidate) {
    check(object(rawParent) && typeof rawParent.key === 'string', 'unsupported parent property');
    const { key } = rawParent;
    const sourceId = rawParent.id;
    // Unqualified shader keys resolve within the same effect. Prefer the same
    // pass when other passes also expose the key.
    if (candidate && (sourceId == null || sourceId === candidate.sourceEffect.id)) {
      const siblings = shaderBySourceEffect.get(candidate.sourceEffect).filter(item => item.key === key);
      const samePass = siblings.filter(item => item.target.pass === candidate.target.pass);
      if (samePass.length === 1) return samePass[0].target;
      if (!samePass.length && siblings.length === 1) return siblings[0].target;
      check(!siblings.length, 'ambiguous shader timeline parent ' + key);
      check(sourceId == null, 'unknown shader timeline parent ' + key);
    }
    const parentId = sourceId ?? id;
    const shaderParents = shaderBySourceEffect.get(sourceId)?.filter(item => item.key === key) ?? [];
    if (shaderParents.length) {
      check(shaderParents.length === 1 && !(PROPERTIES.has(key) && nodeById.has(parentId)),
        'ambiguous shader timeline parent ' + key);
      return shaderParents[0].target;
    }
    check(PROPERTIES.has(key), 'unsupported parent property');
    check(Number.isSafeInteger(parentId) && nodeById.has(parentId), 'unknown parent object ' + String(parentId));
    return { node: nodeById.get(parentId), property: key };
  }

  let keyTotal = 0;
  const eventSources = new Map();
  function append(animation, target, location, id, shader) {
    check(object(animation), 'Invalid property animation wrapper: ' + location);
    const options = animation.options;
    check(object(options), 'Missing property animation options: ' + location);
    let parent = null;
    if (options.parent != null) {
      try { parent = resolveParent(options.parent, id, shader); }
      catch (error) {
        io.warn('Omitted property animation ' + location + ': ' + error.message);
        return false;
      }
    }
    check(records.length < 512, 'Property animation record limit exceeded');
    const fps = finite(options.fps, 'fps'), length = finite(options.length, 'length');
    check(fps > 0 && fps <= 1000 && length > 0, 'Invalid property animation timing');
    check(['loop', 'mirror', 'single'].includes(options.mode), 'Invalid property animation mode');
    const name = options.name === undefined ? '' : options.name;
    check(typeof name === 'string' && name.length <= 128, 'Invalid property animation name');
    const { property } = target;
    const angle = property === 'angles';
    function value(v, label) { return finite(finite(v, label) * (angle ? RAD_TO_DEG : 1), label); }
    function handle(rawHandle, label, front) {
      if (rawHandle === undefined || rawHandle === null) return { x: 0, y: 0, enabled: false };
      check(object(rawHandle), 'Invalid property animation ' + label);
      const x = finite(rawHandle.x === undefined ? 0 : rawHandle.x, label + '.x');
      check(x >= (front ? 0 : -2) && x <= (front ? 2 : 0), 'Invalid property animation handle range');
      return { x, y: value(rawHandle.y === undefined ? 0 : rawHandle.y, label + '.y'),
        enabled: flag(rawHandle.enabled, label + '.enabled') };
    }
    const count = shader ? shaderTimelineTypes[shader.valueType] : property === 'alpha' || property === 'shakeStrength' ? 1 : 3;
    let localKeys = 0;
    for (const key of Object.keys(animation))
      if (/^c\d+$/.test(key)) check(Number(key.slice(1)) < count, 'Unexpected property animation channel');
    const channels = Array.from({ length: count }, (_, channel) => {
      const keys = animation['c' + channel] === undefined ? [] : animation['c' + channel];
      check(Array.isArray(keys) && keys.length <= 4096, 'Property animation channel key limit exceeded');
      localKeys += keys.length;
      check(keyTotal + localKeys <= 8192, 'Property animation total key limit exceeded');
      const normalized = keys.map(key => {
        check(object(key), 'Invalid property animation key');
        return { frame: finite(key.frame, 'key frame'), value: value(key.value, 'key value'),
          step: flag(key.step, 'key step'), front: handle(key.front, 'front handle', true), back: handle(key.back, 'back handle', false) };
      }).sort((a, b) => a.frame - b.frame);
      for (let i = 1; i < normalized.length; i++)
        check(normalized[i].frame !== normalized[i - 1].frame, 'Duplicate property animation key frame');
      return normalized;
    });
    const record = { ...target, ...(shader ? { valueType: shader.valueType, initial: shader.initial } : {}),
      relative: flag(animation.relative, 'relative'), channels,
      options: { fps, length, mode: options.mode, wraploop: flag(options.wraploop, 'wraploop'),
        startpaused: flag(options.startpaused, 'startpaused'), name }, parent };
    records.push(record);
    if (options.events != null) eventSources.set(record, { events: options.events, location });
    keyTotal += localKeys;
    return true;
  }

  for (const [id, node] of nodeById) {
    const raw = rawById.get(id);
    for (const property of PROPERTIES) {
      const wrapper = raw[property];
      if (!object(wrapper) || wrapper.animation == null) continue;
      supportedLocations.add(wrapper);
      append(wrapper.animation, { node, property }, 'object ' + id + '.' + property, id);
    }
  }
  const shaderCounts = new Map(), shaderLocations = new Map();
  for (const { id, wrapper, target, location } of shakeCandidates) {
    supportedLocations.add(wrapper);
    try {
      if (append(wrapper.animation, target, location, id)) shaderLocations.set(animationTargetKey(target), location);
    } catch (error) {
      io.warn('Omitted property animation ' + location + ': ' + error.message);
    }
  }
  for (const shader of shaderCandidates) {
    const { id, target, wrapper, location } = shader;
    supportedLocations.add(wrapper);
    const effectKey = target.node + ':' + target.effect;
    const targetKey = animationTargetKey(target);
    const count = shaderCounts.get(effectKey) ?? 0;
    try {
      check(!shaderLocations.has(targetKey), 'duplicate shader uniform animation');
      check(count < shaderUniformLimit, 'more than ' + shaderUniformLimit + ' dynamic uniforms per effect');
      if (append(wrapper.animation, target, location, id, shader)) {
        shaderCounts.set(effectKey, count + 1);
        shaderLocations.set(targetKey, location);
      }
    } catch (error) {
      io.warn('Omitted property animation ' + location + ': ' + error.message);
    }
  }

  // Drop attachments whose shader timeline was omitted so they retain their
  // saved value and never acquire an independent clock.
  const retained = new Map(records.map(record => [animationTargetKey(record), record]));
  const omitted = new Set();
  let removed;
  do {
    removed = false;
    for (const [key, record] of retained) {
      if (!record.parent) continue;
      const parent = animationTargetKey(record.parent);
      if (retained.has(parent) || (!omitted.has(parent) && record.owner !== 'effect' && record.parent.owner !== 'effect')) continue;
      const location = shaderLocations.get(key) ?? 'object ' + nodes[record.node].id + '.' + record.property;
      io.warn('Omitted property animation ' + location + ': missing property animation parent');
      retained.delete(key);
      omitted.add(key);
      removed = true;
    }
  } while (removed);

  const clockLengths = new Map();
  function clockLength(record) {
    const chain = new Set();
    let root = record;
    while (root && !clockLengths.has(root) && !chain.has(root)) {
      if (!root.parent) {
        clockLengths.set(root, root.options.length);
        break;
      }
      chain.add(root);
      root = retained.get(animationTargetKey(root.parent));
    }
    // The runtime rejects missing or cyclic attachments.
    const length = clockLengths.get(root);
    for (const member of chain) clockLengths.set(member, length);
    return length;
  }

  let eventTotal = 0;
  for (const record of retained.values()) {
    const source = eventSources.get(record);
    if (!source) continue;
    const length = clockLength(record) ?? record.options.length;
    const events = normalizeEvents(source.events, length, SCENE_EVENT_LIMIT - eventTotal, source.location, io.warn);
    if (events.length) record.options.events = events;
    eventTotal += events.length;
  }

  function scan(value, path) {
    if (value === null || typeof value !== 'object') return;
    if (object(value) && object(value.animation) && !supportedLocations.has(value))
      io.warn('Unsupported property animation location: ' + path + '.animation');
    for (const [key, child] of Object.entries(value)) {
      if (key === 'animation') continue; // Timeline metadata and key data are not property locations.
      scan(child, path + '.' + key);
    }
  }
  scan(scene, 'scene');
  return [...retained.values()];
}

module.exports = { collectPropertyAnimations, animationTargetKey };
