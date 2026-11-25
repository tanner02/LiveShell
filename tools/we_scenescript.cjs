'use strict';
const crypto = require('node:crypto');
const composition = require('./we_composition.cjs');
const effectBindings = require('./we_effect_bindings.cjs');
const { collectPropertyAnimations, animationTargetKey } = require('./we_property_animation.cjs');
const { fontAssetKey } = require('./we_text.cjs');
const { resolveSource, TOTAL_LIMIT } = require('./we_scenescript_source.cjs');
const PROPERTIES = new Set(['origin', 'scale', 'angles', 'visible', 'alpha', 'color']);
const EFFECT_NAME_LIMIT = 128;
const MATERIAL_LIMIT = 1024;
const sceneParticleAppearanceManifestVersion = 150;
const sceneParticleTimingManifestVersion = 151;
const particleBindings = new WeakMap();
function check(ok, message) { if (!ok) throw Error(message); }

function requirePropertyCallback(source, hasAnimationEvents, hasMaterial, hasParticleControl = false) {
  const propertyCallback = /\bexport\s+(?:(?:function|const|let|var)\s+(?:init|update)\b|\{[^}]*\b(?:init|update)\b[^}]*\})/;
  const eventCallback = /\bexport\s+(?:(?:function|const|let|var)\s+animationEvent\b|\{[^}]*\banimationEvent\b[^}]*\})/;
  const userCallback = /\bexport\s+(?:(?:function|const|let|var)\s+applyUserProperties\b|\{[^}]*\bapplyUserProperties\b[^}]*\})/;
  const mediaCallback = /\bexport\s+(?:(?:function|const|let|var)\s+media(?:Status|Properties|Playback|Timeline|Thumbnail)Changed\b|\{[^}]*\bmedia(?:Status|Properties|Playback|Timeline|Thumbnail)Changed\b[^}]*\})/;
  check(propertyCallback.test(source) || (hasAnimationEvents && eventCallback.test(source)) ||
    ((hasMaterial || hasParticleControl) && userCallback.test(source)) || (hasMaterial && mediaCallback.test(source)),
    'expected an exported init or update' + (hasAnimationEvents ? ' or animationEvent' : '') +
    (hasMaterial ? ' or applyUserProperties or media' : hasParticleControl ? ' or applyUserProperties' : '') +
    ' property callback');
}

function rememberParticleBindings(layer, controls) {
  particleBindings.set(layer, controls);
}

function appendOptionalMaterials(manifest, layers, io) {
  const { warn, manifestByteLimit = 4 * 1024 * 1024, rawManifestByteLimit } = io;
  const scripting = manifest.scene.scripting;
  const rows = scripting.materials ?? [];
  const keyFor = ({ node, effect, pass }) => node + ':' + effect + ':' + pass;
  const included = new Set(rows.map(keyFor));
  const omitted = 'Optional SceneScript shader materials omitted at the manifest budget or catalog limit.';
  const diagnosticBytes = Buffer.byteLength(JSON.stringify(omitted)) + 1;
  let remaining;
  for (const layer of layers) {
    for (const [effect, stage] of (layer.effects ?? []).entries()) {
      const catalog = effectBindings.lookupShaderMaterials(stage);
      if (!catalog) continue;
      for (const [pass, properties] of catalog) {
        const row = { node: layer.node, effect, pass, properties };
        if (included.has(keyFor(row))) continue;
        if (remaining === undefined) {
          const bytes = Buffer.byteLength(JSON.stringify(manifest));
          remaining = manifestByteLimit - bytes;
          // Optional aliases should not force an otherwise raw bundle into QOI.
          const rawRemaining = (rawManifestByteLimit?.() ?? -Infinity) - bytes;
          if (rawRemaining >= 0) remaining = Math.min(remaining, rawRemaining);
        }
        const overhead = rows.length ? 1 : Buffer.byteLength(',"materials":[]');
        const bytes = overhead + Buffer.byteLength(JSON.stringify(row));
        if (rows.length >= MATERIAL_LIMIT || bytes + diagnosticBytes > remaining) {
          if (diagnosticBytes <= remaining) warn(omitted);
          return;
        }
        rows.push(row);
        scripting.materials = rows;
        manifest.version = Math.max(manifest.version, 39);
        remaining -= bytes;
      }
    }
  }
}

// Event markers only belong to the normalized timeline record, even if the
// same authored setting also has a user-property binding.
function withoutAnimationEvents(setting) {
  const options = setting.animation?.options;
  if (!options || !Object.hasOwn(options, 'events')) return setting;
  const { events, ...rest } = options;
  return { ...setting, animation: { ...setting.animation, options: rest } };
}

// Collect inert source and bindings after buildScene has normalized the native graph.
// Modules are deduplicated by bytes; each binding still owns a separate runtime instance.
function collectSceneScripts(scene, manifest, project, io) {
  const { warn, value, number, vector, read, safeName } = io;
  const rawObjects = scene.objects || [], nodes = manifest.scene?.nodes;
  check(Array.isArray(rawObjects) && Array.isArray(nodes) && rawObjects.length === nodes.length &&
    nodes.length <= 512, 'SceneScript graph size mismatch');
  const rawById = new Map();
  for (const obj of rawObjects) {
    check(obj && Number.isSafeInteger(obj.id) && !rawById.has(obj.id), 'Invalid SceneScript object ID');
    rawById.set(obj.id, obj);
  }
  const nativeIds = new Set();
  for (const node of nodes) {
    check(node && rawById.has(node.id) && !nativeIds.has(node.id), 'SceneScript graph ID mismatch');
    nativeIds.add(node.id);
  }
  const layerById = new Map();
  const layers = manifest.scene.layers || [];
  layers.forEach((layer, index) => {
    check(Number.isSafeInteger(layer.node) && layer.node >= 0 && layer.node < nodes.length,
      'Invalid SceneScript native layer node');
    const id = nodes[layer.node].id;
    check(!layerById.has(id), 'Duplicate SceneScript native layer');
    layerById.set(id, index);
  });
  const animations = collectPropertyAnimations(scene, manifest, io);
  const hasAnimationEvents = animations.some(animation => animation.options.events?.length);
  const animationTargets = new Map(animations.map(animation => [animationTargetKey(animation), animation]));
  const shaderUniformCounts = new Map();
  for (const animation of animations) {
    if (animation.property !== 'shaderUniform') continue;
    const key = animation.node + ':' + animation.effect;
    shaderUniformCounts.set(key, (shaderUniformCounts.get(key) ?? 0) + 1);
  }
  const hasShaderUniformTimelines = shaderUniformCounts.size > 0;
  const shaderBindingTargets = new Set();
  const modules = [], bindings = [], users = [], materials = new Map(), byHash = new Map();
  const sourceCache = io.sceneScriptSourceCache ?? new Map();
  const warned = new Set();
  let sourceBytes = 0, hasGradientBindings = false, hasGradientVisibility = false, hasBlendBindings = false;
  let hasSharedShaderUniform = false;
  function moduleFor(rawSource, verifySource) {
    const source = resolveSource(rawSource, { read, safeName }, sourceCache);
    const bytes = Buffer.byteLength(source);
    verifySource?.(source);
    const hash = crypto.createHash('sha256').update(source).digest('hex');
    if (byHash.has(hash)) return byHash.get(hash);
    check(modules.length < 128, 'Too many unique SceneScript modules');
    check(sourceBytes + bytes <= TOTAL_LIMIT, 'SceneScript source total exceeds 2MiB');
    const name = 'embedded/' + hash + '.js';
    modules.push({ name, source }); byHash.set(hash, name); sourceBytes += bytes;
    return name;
  }
  function warnUnsupported(obj, supported, mappedPaths) {
    function walk(v, path, rootProperty) {
      if (!v || typeof v !== 'object') return;
      if (typeof v.script === 'string' && v.script.trim() && !rootProperty && !mappedPaths.has(path)) {
        const key = 'objects.' + obj.id + '.' + path;
        if (!warned.has(key)) {
          warned.add(key);
          warn('Unsupported SceneScript property ' + key +
            (path.startsWith('effects.') ? ': no supported native effect target.' : ': initial defaults retained.'));
        }
      }
      for (const [key, child] of Object.entries(v)) {
        if (key === 'script' || key === 'scriptproperties' || key === 'animation') continue;
        walk(child, path ? path + '.' + key : key, false);
      }
    }
    for (const [key, child] of Object.entries(obj)) walk(child, key, supported.has(key));
  }
  nodes.forEach((nativeNode, node) => {
    const obj = rawById.get(nativeNode.id);
    const layerIndex = layerById.get(obj.id), layer = layerIndex === undefined ? undefined : layers[layerIndex];
    const textSupported = (!!layer && Number.isSafeInteger(layer.font) && layer.font >= 0) ||
      (!layer && Object.hasOwn(obj, 'text'));
    const mapped = (layer?.effects || []).flatMap((effect, index) => effectBindings.lookupAll(effect)
      .filter(meta => meta.objectID === obj.id).map(meta => ({ index, meta })));
    const mappedPaths = new Set(mapped.map(({ meta }) => 'effects.' + meta.sourceIndex +
      (meta.property === 'visible' || meta.property === 'effectVisible' ? '.visible' :
        '.passes.' + (meta.sourcePass ?? meta.pass ?? 0) + '.constantshadervalues.' + meta.key)));
    for (const { property, script, setting } of particleBindings.get(layer) ?? []) {
      const target = { node, owner: 'particle', property };
      if (setting) users.push({ ...target, setting });
      if (!script) continue;
      mappedPaths.add('instanceoverride.' + property);
      check(bindings.length < 512, 'Too many SceneScript bindings');
      bindings.push({ ...target, module: moduleFor(script.source), overrides: script.overrides });
    }
    const supported = new Set(PROPERTIES);
    if (textSupported) supported.add('text');
    if (nativeNode.parallaxDepth) supported.add('parallaxDepth');
    warnUnsupported(obj, supported, mappedPaths);
    for (const property of supported) {
      const raw = obj[property];
      if (!raw || typeof raw !== 'object' || Array.isArray(raw)) continue;
      if (property !== 'parallaxDepth' && Object.hasOwn(raw, 'user') && raw.user !== null && raw.user !== undefined)
        users.push({ node, owner: 'layer', property, setting: withoutAnimationEvents(raw) });
      if (typeof raw.script !== 'string' || !raw.script.trim()) continue;
      check(bindings.length < 512, 'Too many SceneScript bindings');
      bindings.push({ node, owner: 'layer', property, module: moduleFor(raw.script),
        overrides: raw.scriptproperties || {} });
    }
    // Stable final normalized indices, after omissions and identity filtering.
    for (const { index, meta } of mapped) {
      const raw = meta.setting;
      if (meta.property === 'shaderUniform') {
        if (!effectBindings.shaderScript(raw)) continue;
        const { pass, uniform, valueType, initial } = meta;
        const target = { node, owner: 'effect', effect: index, property: meta.property, pass, uniform };
        const label = 'Object ' + obj.id + ' effect ' + meta.sourceIndex + ' ' + obj.effects[meta.sourceIndex].file +
          ' pass ' + (pass + 1) + ' Uniform ' + meta.key;
        const targetKey = animationTargetKey(target);
        const hasTimeline = animationTargets.has(targetKey);
        const effectKey = node + ':' + index;
        const materialKey = effectKey + ':' + pass;
        const properties = effectBindings.lookupShaderMaterial(layer.effects[index], pass);
        const count = shaderUniformCounts.get(effectKey) ?? 0;
        try {
          check(!shaderBindingTargets.has(targetKey), 'duplicate shader uniform binding');
          check(hasTimeline || count < effectBindings.shaderUniformLimit,
            'more than ' + effectBindings.shaderUniformLimit + ' dynamic uniforms per effect');
          check(bindings.length < 512, 'Too many SceneScript bindings');
          const addMaterial = properties && !materials.has(materialKey);
          if (addMaterial) check(materials.size < MATERIAL_LIMIT, 'Too many SceneScript materials');
          const module = moduleFor(raw.script, source => requirePropertyCallback(source, hasAnimationEvents, Boolean(properties)));
          bindings.push({ ...target, valueType, initial, module, overrides: raw.scriptproperties ?? {} });
          if (addMaterial) materials.set(materialKey, { node, effect: index, pass, properties });
          shaderBindingTargets.add(targetKey);
          if (!hasTimeline) shaderUniformCounts.set(effectKey, count + 1);
          hasSharedShaderUniform ||= hasTimeline;
        } catch (error) {
          warn(label + (hasTimeline ? ' uses its authored timeline.' : ' uses its saved value.') +
            ' Unsupported shader SceneScript: ' + error.message);
        }
        continue;
      }
      hasGradientBindings ||= layer.effects[index].type === 'gradientcolor';
      hasGradientVisibility ||= meta.property === 'visible';
      hasBlendBindings ||= layer.effects[index].type === 'textureblend';
      if (Object.hasOwn(raw, 'user') && raw.user !== null && raw.user !== undefined)
        users.push({ node, owner: 'effect', effect: index, property: meta.property, setting: withoutAnimationEvents(raw) });
      if (typeof raw.script !== 'string' || !raw.script.trim()) continue;
      check(bindings.length < 512, 'Too many SceneScript bindings');
      bindings.push({ node, owner: 'effect', effect: index, property: meta.property, module: moduleFor(raw.script), overrides: raw.scriptproperties || {} });
    }
  });
  const animationState = new Map();
  function checkAnimation(animation) {
    if (animationState.get(animation) === 2) return;
    check(animationState.get(animation) !== 1, 'Cyclic property animation attachment');
    animationState.set(animation, 1);
    if (animation.parent) {
      const parent = animationTargets.get(animationTargetKey(animation.parent));
      check(parent, 'Missing property animation parent');
      checkAnimation(parent);
    }
    animationState.set(animation, 2);
  }
  animations.forEach(checkAnimation);
  if (!bindings.length && !users.length && !animations.length && !manifest.scene.cameraShake?.user) return manifest;
  const scriptLayers = bindings.length ? layers : [];
  const tintControl = binding => binding.property === 'tintColor' || binding.property === 'tintAlpha';
  const userVisibilityNodes = new Set(users.filter(user => user.owner === 'effect' &&
    user.property === 'effectVisible').map(user => user.node));
  const visibleEffectTypes = new Set(users.filter(user => user.owner === 'effect' &&
    user.property === 'effectVisible').map(user => layers[layerById.get(nodes[user.node].id)].effects[user.effect].type));
  const hasStockVisibility = effectBindings.stockVisibilityTypes.some(type => visibleEffectTypes.has(type));
  const hasSourceVisibility = visibleEffectTypes.has('sourceshader') || visibleEffectTypes.has('shadergraph');
  const tintNodes = new Set([...bindings, ...users].filter(tintControl).map(binding => binding.node));
  const slotLayers = bindings.length ? layers : layers.filter(layer => userVisibilityNodes.has(layer.node) || tintNodes.has(layer.node));
  const changedIndices = new Map();
  // These bindings already use the final indices after hidden stages are inserted.
  const hiddenTintUsers = [];
  for (const layer of slotLayers) {
    const obj = rawById.get(nodes[layer.node].id);
    const loadHidden = effectBindings.lookupHiddenEffects(layer.effects);
    if (!obj.effects?.length || !loadHidden) continue;
    const hidden = bindings.length ? loadHidden(layer) : [];
    if (hidden.length) {
      const activeEffects = layer.effects;
      layer.effects = [...activeEffects, ...hidden].sort(
        (a, b) => effectBindings.lookupSourceIndex(a) - effectBindings.lookupSourceIndex(b));
      changedIndices.set(layer.node, activeEffects.map(effect => layer.effects.indexOf(effect)));
    }
    const hiddenTints = new Set(hidden.filter(effect => effect.type === 'tint'));
    const slots = Array(Math.min(obj.effects.length, effectBindings.effectSlotLimit)).fill(null);
    if (obj.effects.length > slots.length)
      warn('Object ' + obj.id + ': SceneScript effect lookup is limited to the first 128 authored effects.');
    layer.effects.forEach((effect, index) => {
      const sourceIndex = effectBindings.lookupSourceIndex(effect);
      if (sourceIndex === undefined || sourceIndex < 0 || sourceIndex >= slots.length) return;
      const source = obj.effects[sourceIndex];
      const slot = { effect: index };
      const properties = effectBindings.lookupAll(effect);
      const visibility = properties.find(meta => meta.property === 'effectVisible');
      if (source.visible === false || visibility?.setting.value === false) slot.visible = false;
      if (hiddenTints.has(effect)) {
        for (const { property, setting } of properties) {
          if (typeof setting.user !== 'string') continue;
          hiddenTintUsers.push({ node: layer.node, owner: 'effect', effect: index, property, setting });
          tintNodes.add(layer.node);
        }
      }
      if (typeof source.name === 'string' && source.name.length) {
        if (source.name.isWellFormed() && !source.name.includes('\0') && Buffer.byteLength(source.name) <= EFFECT_NAME_LIMIT)
          slot.name = source.name;
        else
          warn('Object ' + obj.id + ' effect ' + sourceIndex + ': SceneScript effect name exceeded its supported bounds.');
      }
      slots[sourceIndex] = slot;
    });
    layer.effectSlots = slots;
    manifest.version = Math.max(manifest.version, 70);
  }
  // Inserting retained effects in authored order may move existing bridge targets.
  const effectTargets = new Set([...bindings, ...users, ...animations,
    ...animations.map(animation => animation.parent), ...materials.values()]);
  for (const target of effectTargets) {
    const indices = target && changedIndices.get(target.node);
    if (indices && Number.isInteger(target.effect)) target.effect = indices[target.effect];
  }
  check(users.length + hiddenTintUsers.length <= 3072, 'Too many SceneScript user bindings');
  users.push(...hiddenTintUsers);
  const fontAssets = bindings.length ? io.collectFontAssets?.() || [] : [];
  const fontsByKey = new Map(fontAssets.map(font => [fontAssetKey(font.name), font]));
  function initial(raw, fallback) {
    return raw && typeof raw === 'object' && !Array.isArray(raw) && !Object.hasOwn(raw, 'value')
      ? fallback : value(raw, fallback);
  }
  const hasComposition = layers.some(layer => layer.source === 'composition');
  const objects = nodes.map((nativeNode, node) => {
    const obj = rawById.get(nativeNode.id);
    const nativeLayer = layerById.get(obj.id) ?? -1;
    const layer = nativeLayer === -1 ? undefined : layers[nativeLayer];
    const origin = vector(obj.origin, typeof obj.image === 'string'
      ? [manifest.scene.width / 2, manifest.scene.height / 2, 0] : [0, 0, 0]);
    const scale = vector(obj.scale, [1, 1, 1]), angles = vector(obj.angles, [0, 0, 0]);
    const size = layer ? [layer.width, layer.height] : vector(obj.size,
      [manifest.scene.width, manifest.scene.height]).slice(0, 2);
    const record = { node, id: obj.id, name: String(obj.name || ''), parent: nativeNode.parent,
      origin: [nativeNode.x, nativeNode.y, origin[2] ?? 0],
      scale: [nativeNode.scaleX, nativeNode.scaleY, scale[2] ?? 1],
      angles: [(angles[0] ?? 0) * 180 / Math.PI, (angles[1] ?? 0) * 180 / Math.PI, nativeNode.angle],
      visible: nativeNode.visible, alpha: layer ? layer.alpha : number(initial(obj.alpha, 1), 1),
      color: (layer ? layer.color : vector(obj.color, [1, 1, 1])).slice(0, 3), size, nativeLayer };
    if (hasComposition && !composition.usesPlanarProjection(obj)) record.nonPlanarProjection = true;
    if (!layer && Array.isArray(obj.sound) && obj.sound.some(file => typeof file === 'string' && file.trim())) {
      const volume = initial(obj.volume, 1);
      record.soundVolume = typeof volume === 'number' && Number.isFinite(volume)
        ? Math.max(0, Math.min(1, volume)) : 1;
    }
    if (layer && Number.isSafeInteger(layer.font) && layer.font >= 0) record.text = layer.text;
    else if (!layer && Object.hasOwn(obj, 'text')) {
      const value = initial(obj.text, '');
      const text = typeof value === 'string' || Number.isFinite(value) ? String(value) : '';
      record.scriptText = text.length <= 512 && text.isWellFormed() ? text : '';
      if (record.scriptText !== text) warn('Object ' + obj.id + ': initial script-only text exceeded its supported bounds.');
    }
    const font = fontsByKey.get(fontAssetKey(obj.font));
    if (font && ((layer && layer.font === font.font && font.font >= 0) || Object.hasOwn(record, 'scriptText')))
      record.fontAsset = font.name;
    return record;
  });
  manifest.scene.scripting = { objects, modules, bindings, users, animations,
    userProperties: project.general?.properties || {} };
  if (io.partial && bindings.length) manifest.scene.scripting.isolateCallbackErrors = true;
  if (materials.size) manifest.scene.scripting.materials = [...materials.values()];
  if (fontAssets.length) manifest.scene.scripting.fontAssets = fontAssets;
  const hasEffectBindings = bindings.some(b => b.owner === 'effect') || users.some(b => b.owner === 'effect');
  const scriptingVersion = animations.some(animation => animation.property === 'shakeStrength') ? 137
    : hasSourceVisibility ? 136 : hasStockVisibility ? 132 : visibleEffectTypes.has('blur') ? 121
    : tintNodes.size ? 119 : manifest.scene.parallax ? 103 : userVisibilityNodes.size ? 81
    : bindings.some(binding => binding.property === 'effectVisible') ? 80
    : materials.size ? 39 : hasAnimationEvents ? 38 : hasSharedShaderUniform ? 37
    : hasShaderUniformTimelines ? 36 : shaderBindingTargets.size ? 35
    : hasBlendBindings ? 30 : fontAssets.length ? 29
    : bindings.length || objects.some(object => Object.hasOwn(object, 'scriptText')) ? 25
    : hasGradientVisibility ? 23 : hasGradientBindings ? 22 : hasEffectBindings ? 12 : animations.length ? 4 : 3;
  manifest.version = Math.max(manifest.version, scriptingVersion);
  appendOptionalMaterials(manifest, scriptLayers, io);
  return manifest;
}

module.exports = { collectSceneScripts, requirePropertyCallback, rememberParticleBindings,
  sceneParticleAppearanceManifestVersion, sceneParticleTimingManifestVersion };
