'use strict';
const crypto = require('node:crypto');
const effectBindings = require('./we_effect_bindings.cjs');
const preciseBlur = require('./we_precise_blur.cjs');
const blur = require('./we_blur.cjs');
const localContrast = require('./we_local_contrast.cjs');
const foliageSway = require('./we_foliagesway.cjs');
const shine = require('./we_shine.cjs');
const godRays = require('./we_godrays.cjs');
const waterFlow = require('./we_waterflow.cjs');
const waterRipple = require('./we_waterripple.cjs');
const gradientColor = require('./we_gradient_color.cjs');
const tint = require('./we_tint.cjs');
const opacityAlias = require('./we_opacity_alias.cjs');
const textureBlend = require('./we_blend.cjs');
const vertexSkew = require('./we_vertex_skew.cjs');
const { createSourceShaderImporter, requiresSchema68, legacyMaxPrograms, schema91MaxPrograms, maxPrograms,
  legacyMaxGraphs, maxGraphs, legacyMaxCaptures, maxCaptures } = require('./we_source_shader.cjs');
const composition = require('./we_composition.cjs');
const particleSprite = require('./we_particle_sprite.cjs');
const spriteRecipe = require('./we_sprite_recipe.cjs');
const { resolveSource } = require('./we_scenescript_source.cjs');
const { requirePropertyCallback, rememberParticleBindings, sceneParticleAppearanceManifestVersion,
  sceneParticleTimingManifestVersion } = require('./we_scenescript.cjs');
const { readParallax, readDepth, savedValue } = require('./we_parallax.cjs');
const { decodePuppet2D } = require('./we_puppet2d.cjs');
const { createTextImporter, TEXT_EFFECTS_VERSION } = require('./we_text.cjs');
const { createFlatSolidImporter } = require('./we_flat_solid.cjs');
const { fitRaster } = require('./we_texture_frames.cjs');
const LIMIT = 32 * 1024 * 1024;
const SOURCE_LIMIT = 256 * 1024 * 1024;
const legacyLayerLimit = 128;
const denseLayerLimit = 256;
const maxSceneLayers = 512;
const maxLayerEffects = 24;
const previousAggregateParticleLimit = 512;
const aggregateParticleLimit = 768;
const maxSceneParticles = 2048;
const maxAnalyticalSceneParticles = 4096;
const maxLargeTrailSceneParticles = 8192;
const denseTrailVersion = 124;
const legacyParticleRootLimit = 8;
const previousParticleRootLimit = 16;
const intermediateParticleRootLimit = 24;
const maxParticleRoots = 32;
const particlePoolPlaybackLimit = legacyParticleRootLimit * (1 + 4);
const particleRootLimitVersion = 114;
const largerParticleRootCountVersion = 138;
const projectedStaticChildrenVersion = 139;
const fullParticleSheetVersion = 140;
const expandedParticleSceneBudgetsVersion = 141;
const particleRateCeilingVersion = 152;
const maxSceneReplayTicks = 49152;
const maxSceneMotionTicks = 147456;
const denseParticleMotionVersion = 115;
const cameraZoomVersion = 159;
const puppetWaterRippleVersion = 161;
const puppetSourceShaderVersion = 167;
const animatedSourceShaderVersion = 179;
const videoSourceShaderVersion = 180;
const cameraShakeVersion = 163;
const spacedTurbulenceVersion = 166;
const timedSpacedTurbulenceVersion = 168;
const wideTrailRateVersion = 169;
const exactTrailRateVersion = 170;
const expandedVariableTrailPoolVersion = 171;
const largeTrailVersion = 172;
const particleAudioManifestVersion = 173;
class SceneRasterBudgetError extends Error {}
const compactDefaultEdge = 256;
const imageShaders = new Set(['genericimage', 'genericimage2', 'genericimage3', 'genericimage4']);
const baseMaterialSourceIndex = -1;
// The original preview uses phase-dependent smoothstep bounds and different
// UV offsets from the Water Flow graphs supported by the named importer.
const legacyWaterFlowGraphDigests = [
  [waterFlow.file, '02c661d9959c091185aea9ea705a6900397d3b623e928ffd194d0303fba913ac'],
  ['materials/effects/waterflow.json', 'd57c424f4fd464ab56ac6fe8549c5df5e39c8c3e2bce5db149d8d3a517b0b9e8'],
  ['shaders/effects/waterflow.vert', '45803f340c80659ca4726cdea107eb017e7638a64a1b9ff7d30093d1938a738e'],
  ['shaders/effects/waterflow.frag', '779b248d6b2ae510d8c30cd1a028e47daf824ac049bb2d2d1750ccaa655e7799'],
];
const legacyEntryGraphDigests = new Map([
  [godRays.file, [
    '768a629cbcf430b7e6905cb12aec154a401867f6e236d1ffdfec47cf98021e3c',
    '17921c86fe5ef8308202a57066eece388d869ee2aa46204aab75b03c87ef5f75',
  ]],
  [shine.file, [
    'f9d0567fbbe0ef35821877d7230704f48c5eb836180df9fbcf44d8dedaf9ab61',
    'd847a8b221c81b146c1a91efa48079c3cf45eefe88af9182619232a64821980a',
  ]],
  [localContrast.file, ['96075a8f9517f26010bfba4f0c983cd853786200a928fa10cde14b76d5d88d33']],
]);
// Image geometry is centered locally. Move its center relative to the authored
// origin so parent, script and timeline transforms still use the same pivot.
const imageAlignment = new Map([
  ['center', [0, 0]], ['bottom', [0, .5]], ['top', [0, -.5]],
  ['left', [.5, 0]], ['right', [-.5, 0]], ['bottomleft', [.5, .5]],
]);
const rasterCaptureFields = new Set(['id', 'name', 'image', 'origin', 'size', 'visible', 'locktransforms',
  'disablepropagation', 'alignment', 'angles', 'scale', 'alpha', 'color', 'parent', 'effects', 'dependencies']);
const rasterCaptureModelFields = new Set(['material', 'autosize', 'width', 'height']);
const rasterCapturePassFields = new Set(['shader', 'textures', 'blending', 'cullmode', 'depthtest', 'depthwrite',
  'alphawriting', 'combos']);
function check(ok, message) { if (!ok) throw Error(message); }

function readCameraShake(general, { properties, partial, warn }) {
  const raw = general?.camerashake;
  if (raw === undefined || raw === false) return;

  function unsupported(message) {
    check(partial, message);
    warn(message + '. Camera shake is disabled.');
  }

  const wrapped = raw && typeof raw === 'object' && !Array.isArray(raw);
  const user = wrapped && Object.hasOwn(raw, 'user') ? raw.user : undefined;
  let enabled = raw;
  if (typeof user === 'string' && Buffer.byteLength(user) <= 128) {
    enabled = effectBindings.initialUserVisibility(raw, properties);
  } else if (wrapped && Object.keys(raw).length === 1 && Object.hasOwn(raw, 'value')) {
    enabled = raw.value;
  }
  if (typeof enabled !== 'boolean') {
    return unsupported('Unsupported camera-shake binding: expected a boolean or a declared boolean user property');
  }
  if (!enabled && user === undefined) return;

  const settings = { enabled };
  const controls = [
    ['amplitude', .5, 1e6],
    ['roughness', 1, 16],
    ['speed', 3, 1000],
  ];
  for (const [name, fallback, max] of controls) {
    const control = general['camerashake' + name];
    const label = 'Camera shake ' + name;
    if (control && typeof control === 'object' && Object.hasOwn(control, 'user')) {
      warn(label + ' uses a user binding. Importing its initial value only.');
    }
    const value = control === undefined ? fallback : savedValue(control, properties, warn, label);
    if (!Number.isFinite(value) || value < 0 || value > max) {
      return unsupported('Invalid ' + label.toLowerCase() + ': expected a finite number in [0, ' + max + ']');
    }
    settings[name] = value;
  }
  if (user !== undefined) settings.user = user;
  return settings;
}

function buildScene(scene, manifest, io) {
  const { json, read, parseTexture, convertTextureFrames, scratch, warn,
    payload, number, vector, value, safeName } = io;
  check(io.flatSolids === undefined || typeof io.flatSolids === 'boolean', 'flatSolids must be boolean');
  check(io.particleSprites === undefined || typeof io.particleSprites === 'boolean', 'particleSprites must be boolean');
  check(io.sourceShaders === undefined || typeof io.sourceShaders === 'boolean', 'sourceShaders must be boolean');
  const textureResolution = io.textureResolution === undefined ? 'cpu' : io.textureResolution;
  const perspectiveCamera = {
    fov: scene.general?.perspectiveoverridefov ?? scene.general?.fov ?? 50,
    near: scene.general?.nearz ?? .01, far: scene.general?.farz ?? 10000,
  };
  check(['cpu', 'compact', 'original'].includes(textureResolution), 'Invalid textureResolution: expected cpu, compact, or original');
  const objects = scene.objects || [];
  check(Array.isArray(objects) && objects.length <= 512, 'Too many scene nodes');
  const ids = new Map();
  objects.forEach((obj, i) => {
    check(obj && Number.isSafeInteger(obj.id), 'Invalid scene object ID');
    check(!ids.has(obj.id), 'Duplicate scene object ID');
    ids.set(obj.id, i);
  });
  const parents = objects.map(obj => {
    if (obj.parent === undefined || obj.parent === null || obj.parent === -1) return -1;
    check(Number.isSafeInteger(obj.parent) && ids.has(obj.parent), 'Missing scene parent: ' + obj.parent);
    return ids.get(obj.parent);
  });
  const visited = new Uint8Array(objects.length);
  function visit(i) {
    check(visited[i] !== 1, 'Cyclic scene parent graph');
    if (visited[i] === 2) return;
    visited[i] = 1;
    if (parents[i] !== -1) visit(parents[i]);
    visited[i] = 2;
  }
  objects.forEach((_, i) => visit(i));
  const dependencies = objects.map(() => []);
  objects.forEach((obj, i) => {
    const deps = obj.dependencies || [];
    check(Array.isArray(deps), 'Invalid scene dependencies');
    const seen = new Set();
    for (const id of deps) {
      check(Number.isSafeInteger(id) && ids.has(id), 'Missing scene dependency: ' + id);
      const dependency = ids.get(id);
      if (dependency === i || seen.has(dependency)) continue;
      seen.add(dependency); dependencies[i].push(dependency);
    }
  });
  const order = [], dependencyState = new Uint8Array(objects.length);
  function visitDependencies(i) {
    check(dependencyState[i] !== 1, 'Cyclic scene dependency graph');
    if (dependencyState[i] === 2) return;
    dependencyState[i] = 1;
    for (const dependency of dependencies[i]) visitDependencies(dependency);
    dependencyState[i] = 2;
    order.push(i);
  }
  objects.forEach((_, i) => visitDependencies(i));
  manifest.version = Math.max(manifest.version || 2, 2);
  const authoredZoom = scene.general?.zoom;
  const validZoom = Number.isFinite(authoredZoom) && authoredZoom >= .01 && authoredZoom <= 100;
  const cameraZoom = validZoom ? authoredZoom : 1;
  if (authoredZoom !== undefined && !validZoom) {
    const message = 'Unsupported orthographic camera zoom: expected a static number in [0.01, 100]';
    check(io.partial, message);
    warn(message + '. Using unit zoom.');
  }
  if (cameraZoom !== 1) {
    manifest.scene.cameraZoom = cameraZoom;
    manifest.version = Math.max(manifest.version, cameraZoomVersion);
  }
  if (scene.camera) manifest.scene.camera = {
    eye: vector(scene.camera.eye, [0, 0, 0]), center: vector(scene.camera.center, [0, 0, -1]),
    up: vector(scene.camera.up, [0, 1, 0])
  };
  const cameraShake = readCameraShake(scene.general, io);
  if (cameraShake) {
    manifest.scene.cameraShake = cameraShake;
    manifest.version = Math.max(manifest.version, cameraShakeVersion);
  }
  const parallax = readParallax(scene.general, io.properties, warn);
  let hasSceneScripts;
  function hasAuthoredSceneScripts() {
    if (hasSceneScripts !== undefined) return hasSceneScripts;
    const pending = [scene];
    while (pending.length) {
      const value = pending.pop();
      if (!value || typeof value !== 'object') continue;
      if (typeof value.script === 'string' && value.script.trim()) return (hasSceneScripts = true);
      for (const child of Object.values(value))
        if (child && typeof child === 'object') pending.push(child);
    }
    return (hasSceneScripts = false);
  }
  if (parallax) {
    manifest.scene.parallax = parallax;
    manifest.version = Math.max(manifest.version, 24);
  }
  const flattenedTransforms = new Set();
  manifest.scene.nodes = objects.map((obj, i) => {
    const origin = vector(obj.origin, typeof obj.image === 'string'
      ? [manifest.scene.width / 2, manifest.scene.height / 2, 0] : [0, 0, 0]);
    const scale = vector(obj.scale, [1, 1, 1]), angles = vector(obj.angles, [0, 0, 0]);
    check(origin.length >= 2 && scale.length >= 2 && angles.length >= 3, 'Invalid scene transform');
    if (angles[0] || angles[1] || obj.perspective) flattenedTransforms.add(i);
    const node = { id: obj.id, parent: parents[i], x: origin[0], y: origin[1],
      scaleX: scale[0], scaleY: scale[1], angle: angles[2] * 180 / Math.PI,
      visible: !!value(obj.visible, true) };
    if (parallax) {
      const depth = readDepth(obj.parallaxDepth, io.properties, warn, 'Object ' + obj.id + ' parallax depth');
      if (depth) node.parallaxDepth = depth;
    }
    return node;
  });
  const textureCache = new Map();
  const puppetCache = new Map(), puppets = [];
  const puppetTotals = { vertices: 0, indices: 0, bones: 0, clips: 0, poses: 0 };
  const worldSizes = new Map();
  function worldSize(node) {
    if (worldSizes.has(node)) return worldSizes.get(node);
    const n = manifest.scene.nodes[node], parent = n.parent < 0 ? { x: 1, y: 1, angle: 0, dynamic: false } : worldSize(n.parent);
    const raw = objects[node], bound = setting => setting && typeof setting === 'object' &&
      (setting.script || setting.user || setting.animation);
    const result = { x: parent.x * n.scaleX, y: parent.y * n.scaleY, angle: parent.angle + n.angle,
      dynamic: parent.dynamic || !!bound(raw.scale) || !!bound(raw.angles) };
    worldSizes.set(node, result); return result;
  }
  function animatedCaps(image, texture) {
    let width = 1, height = 1;
    for (let index = 0; index < objects.length; index++) {
      const obj = objects[index]; if (obj.image !== image) continue;
      const world = worldSize(index); if (world.dynamic) return {};
      const size = vector(obj.size, [texture.frameWidth, texture.frameHeight]), radians = world.angle * Math.PI / 180;
      const c = Math.abs(Math.cos(radians)), s = Math.abs(Math.sin(radians));
      const w = Math.abs(size[0] * world.x), h = Math.abs(size[1] * world.y);
      width = Math.max(width, Math.ceil(2 * cameraZoom * (c * w + s * h) * 320 / manifest.scene.width));
      height = Math.max(height, Math.ceil(2 * cameraZoom * (s * w + c * h) * 180 / manifest.scene.height));
    }
    // Retain every frame at twice the initial projected footprint. Bound or
    // animated transforms retain the full default canvas sampling allowance.
    return { maxWidth: Math.min(320, width), maxHeight: Math.min(180, height) };
  }
  function puppetPlayback(obj, model) {
    if (obj.animationlayers === undefined) return [];
    check(Array.isArray(obj.animationlayers) && obj.animationlayers.length <= 32, 'Invalid puppet animation layers');
    return obj.animationlayers.map(raw => {
      const id = number(raw.animation, -1), clip = model.clips.findIndex(item => item.id === id);
      check(clip >= 0, 'Unknown puppet animation ID ' + id);
      for (const field of ['visible', 'rate', 'blend', 'additive'])
        if (raw[field] && typeof raw[field] === 'object' && (raw[field].script || raw[field].user || raw[field].animation))
          warn('Puppet playback bindings retain initial defaults: object ' + obj.id + '.' + field);
      if (value(raw.blendin, false) || value(raw.blendout, false)) warn('Puppet blend envelopes are not evaluated.');
      if (value(raw.additive, false)) warn('Puppet additive composition is a host policy; native fidelity is unverified.');
      const rate = number(raw.rate, 1), blend = number(raw.blend, 1);
      check(Math.abs(rate) <= 1e9 && blend >= 0 && blend <= 1, 'Invalid puppet rate/blend');
      return { clip, rate, blend, visible: !!value(raw.visible, true), additive: !!value(raw.additive, false) };
    });
  }
  const blends = { normal: 'copy', translucent: 'source-over', additive: 'lighter',
    multiply: 'multiply', screen: 'screen', 'source-in': 'source-in',
    'destination-in': 'destination-in', 'destination-out': 'destination-out' };
  function texturePath(name) {
    return safeName('materials/' + name + (/\.tex$/i.test(name) ? '' : '.tex'));
  }
  function planCompactEdge() {
    const available = LIMIT - payload.reduce((bytes, image) => bytes + image.length, 0);
    const drawable = objects.filter(obj => typeof obj.image === 'string' && !composition.isKnown(obj.image) &&
      !(io.particleSprites && Object.hasOwn(obj, 'particle')));
    if (drawable.length * compactDefaultEdge ** 2 * 4 <= available) return compactDefaultEdge;

    // Read only TEX metadata. The normal conversion still validates and decodes the source.
    const models = new Map(), sizes = new Map(), candidates = new Set();
    let otherRasters = objects.some(obj => (Array.isArray(obj.effects) && obj.effects.some(effect => effect?.visible !== false)) ||
      obj.particle || obj.font || Object.hasOwn(obj, 'text'));
    for (const obj of drawable) {
      try {
        if (obj.rendertarget || obj.renderTarget) continue;
        if (!models.has(obj.image)) {
          models.set(obj.image, null);
          const model = json(obj.image);
          const material = json(model.material);
          const pass = material.passes?.length === 1 && material.passes[0];
          const supported = !model.passthrough && !model.rendertarget && !model.renderTarget &&
            pass && imageShaders.has(pass.shader) && Object.hasOwn(blends, pass.blending || 'normal') &&
            !pass.rendertarget && !pass.renderTarget && !pass.target;
          if (supported) models.set(obj.image, { width: model.width, height: model.height, entry: pass.textures?.[0] });
        }
        const source = models.get(obj.image);
        if (!source) continue;
        const entry = obj.instance?.textures?.[0] ?? source.entry;
        const name = typeof entry === 'string' ? entry : entry?.name;
        if (typeof name !== 'string' || !name || /^_rt_|^render(?:target)?[:/]/i.test(name)) continue;
        const path = texturePath(name);
        if (!sizes.has(path)) {
          sizes.set(path, null);
          const parsed = parseTexture(read(path, SOURCE_LIMIT), { lazy: true });
          const surface = parsed.surfaces?.[0];
          if (parsed.frames.length) otherRasters = true;
          const validStatic = !parsed.frames.length && parsed.surfaces?.length === 1 &&
            Number.isInteger(parsed.width) && Number.isInteger(parsed.height) && parsed.width > 0 && parsed.height > 0 &&
            parsed.width <= surface.width && parsed.height <= surface.height;
          sizes.set(path, validStatic ? [parsed.width, parsed.height] : null);
        }
        const dimensions = sizes.get(path);
        if (!dimensions) continue;
        const size = vector(obj.size, [number(source.width, dimensions[0]), number(source.height, dimensions[1])]);
        if (size.length >= 2 && size[0] > 0 && size[1] > 0) candidates.add(dimensions);
      } catch {
        // Keep strict errors and partial-mode diagnostics in the normal layer pass.
      }
    }
    const rasterBytes = edge => {
      let bytes = 0;
      for (const [width, height] of candidates) {
        const [w, h] = fitRaster(width, height, edge, edge);
        bytes += w * h * 4;
      }
      return bytes;
    };
    if (rasterBytes(compactDefaultEdge) <= available) return compactDefaultEdge;
    // Leave room for textures outside this forecast in scenes that need to shrink.
    const budget = available - (otherRasters ? Math.floor(available / 8) : 0);
    let low = 1, high = compactDefaultEdge - 1;
    while (low < high) {
      const edge = Math.ceil((low + high) / 2);
      if (rasterBytes(edge) <= budget) low = edge;
      else high = edge - 1;
    }
    warn('Compact scene texture cap reduced to ' + low + ' pixels to fit the decoded raster budget.');
    return low;
  }
  const compactEdge = textureResolution === 'compact' ? planCompactEdge() : compactDefaultEdge;
  const selectedTextures = io.selectedTextures ?? new Map();
  const textureBudgetFailures = new Set();
  const selectorCacheKey = name => 'scene-setting:' + name;
  function loadSceneTexture(name, addedTextures) {
    const key = selectorCacheKey(name);
    const cached = textureCache.get(key);
    if (cached) return cached;
    const edge = textureResolution === 'original' ? 2048 : textureResolution === 'compact' ? compactEdge : 512;
    const { width, height, image, assetName } = io.loadSelectedTexture(name, { maxWidth: edge, maxHeight: edge });
    check(manifest.assets.length < 1024, 'Too many assets');
    const offset = payload.reduce((bytes, data) => bytes + data.length, 0);
    if (offset + image.data.length > LIMIT) {
      textureBudgetFailures.add(name);
      io.onRasterBudget?.();
      throw new SceneRasterBudgetError('Scene texture exceeds the raster budget');
    }
    const texture = { width, height, frames: [{ asset: manifest.assets.length, duration: 1 }], animated: false };
    manifest.assets.push({ name: assetName, offset, length: image.data.length, width: image.width, height: image.height });
    payload.push(image.data);
    textureCache.set(key, texture);
    addedTextures.push(key);
    return texture;
  }
  function loadTexture(entry, role, image, addedTextures, readFallback, allowShaderAnimation = false,
    allowShaderVideo = false) {
    const ropeSprite = role === 'ropeSprite';
    const genericSprite = role === 'sprite' || ropeSprite;
    const legacySprite = role === 'legacySprite';
    const refractiveSprite = role === 'refractiveSprite';
    const refractionNormal = role === 'refractionNormal';
    const spriteImage = role === 'particle' || genericSprite || legacySprite || refractiveSprite;
    const rasterCapture = role === 'rasterCapture';
    const legacyFoliageImage = role === 'legacyFoliageImage';
    const colorTexture = role === 'color' || legacyFoliageImage;
    const blendTexture = role === 'blendTexture' || rasterCapture;
    const staticMask = role === 'staticMask';
    const baseShader = role === 'baseShader';
    const shaderRaster = staticMask || blendTexture || baseShader;
    const staticSurfaceError = (baseShader ? 'Material texture' : blendTexture ? 'Blend texture' : 'Effect mask') +
      ' requires one static surface';
    const texName = typeof entry === 'string' ? entry : entry?.name;
    check(typeof texName === 'string' && texName, 'Missing ' + (role === 'map' ? 'shake data map' : role === 'phase' ? 'waterwaves phase map' : role === 'data' || staticMask ? 'effect mask' : 'primary image') + ' texture');
    check(!/^_rt_|^render(?:target)?[:/]/i.test(texName), 'Render-target textures unsupported');
    const logical = texturePath(texName);
    const key = role + ':' + logical;
    const verifiedBlendWhite = role === 'blendTexture' && texName.toLowerCase() === textureBlend.white;
    const allowVideo = (colorTexture || allowShaderVideo && !verifiedBlendWhite) && io.stageSceneVideo;
    const videoKey = 'scene-video:' + logical;
    if (allowVideo && textureCache.has(videoKey)) return textureCache.get(videoKey);
    let texture = textureCache.get(key);
    if (texture) {
      // Named effects share these cache entries and still require static rasters.
      check(!shaderRaster || !texture.animated || allowShaderAnimation, staticSurfaceError);
      return texture;
    }
    let raw;
    try {
      raw = read(logical, role === 'particle' ? 131072 : genericSprite || legacySprite ? 4 * 1024 * 1024
        : refractiveSprite || refractionNormal ? LIMIT
        : role === 'noise' ? foliageSway.noiseSourceLimit : role === 'shineNoise' ? shine.noiseSourceLimit : SOURCE_LIMIT);
    } catch (error) {
      if (error.code !== 'ENOENT' || !readFallback) throw error;
      raw = readFallback();
    }
    if (verifiedBlendWhite) textureBlend.verifyWhite(() => raw);
    let parsed, converted, storageRatio, particleSheet;
    if (role === 'shineNoise') {
      converted = shine.decodeNoise(raw, parseTexture);
    } else if (role === 'noise') {
      converted = foliageSway.decodeNoise(raw, parseTexture);
    } else {
      const parseOptions = { lazy: true };
      if (role === 'sprite') parseOptions.particleAtlas = true;
      if (allowVideo) parseOptions.sceneVideo = true;
      parsed = parseTexture(raw, parseOptions);
    }
    if (parsed?.video) {
      check(manifest.assets.length < 1024, 'Too many assets');
      check(manifest.assets.filter(asset => asset.role === 'scene-video').length < 4, 'Scene video exceeds the four clip limit');
      const clip = io.stageSceneVideo(scratch, logical, parsed.video, parsed.width, parsed.height);
      const { width, height } = clip;
      const data = Buffer.alloc(width * height * 4);
      for (let at = 3; at < data.length; at += 4) data[at] = 255;
      const offset = payload.reduce((bytes, chunk) => bytes + chunk.length, 0);
      if (offset + data.length > LIMIT) {
        io.onRasterBudget?.();
        throw new SceneRasterBudgetError('Scene video placeholder exceeds the raster budget');
      }
      const asset = { name: logical, role: 'scene-video', width, height, offset, length: data.length };
      texture = { width: parsed.width, height: parsed.height, video: true, storageRatio: [1, 1],
        nearest: (parsed.flags & 1) !== 0, repeat: (parsed.flags & 2) === 0,
        frames: [{ asset: manifest.assets.length, duration: 1 }], animated: false };
      manifest.assets.push(asset);
      payload.push(data);
      io.sceneVideos.set(asset, clip);
      textureCache.set(videoKey, texture);
      addedTextures.push(videoKey);
      return texture;
    }
    if (role === 'particle') particleSprite.validateParticleTexture(raw, parsed);
    const storage = parsed?.surfaces?.[0];
    const staticStorage = storage && !parsed.frames.length &&
      Number.isSafeInteger(storage.width) && storage.width > 0 &&
      Number.isSafeInteger(storage.height) && storage.height > 0;
    if (staticStorage) {
      check(Number.isSafeInteger(parsed.width) && parsed.width > 0 && parsed.width <= storage.width &&
        Number.isSafeInteger(parsed.height) && parsed.height > 0 && parsed.height <= storage.height,
      'Invalid texture storage dimensions');
      storageRatio = [parsed.width / storage.width, parsed.height / storage.height];
    }
    if (refractiveSprite || refractionNormal) {
      check(staticStorage && parsed.surfaces.length === 1 && parsed.fif === 0xffffffff &&
        parsed.format === 0 && parsed.flags === 2 && parsed.width === storage.width &&
        parsed.height === storage.height && parsed.textureWidth === storage.width &&
        parsed.textureHeight === storage.height && storage.width <= 2048 && storage.height <= 2048 &&
        storage.decodedSize === storage.width * storage.height * 4,
      'Refractive particle ' + (refractionNormal ? 'normal' : 'albedo') +
        ' requires bounded static unpadded format-0 RGBA with linear clamp sampling');
    }
    if (legacySprite) {
      check(staticStorage && parsed.surfaces.length === 1 && parsed.fif === 0xffffffff &&
        parsed.format === 0 && (parsed.flags === 0 || parsed.flags === 2) && parsed.width === storage.width &&
        parsed.height === storage.height && parsed.textureWidth === storage.width &&
        parsed.textureHeight === storage.height && storage.width <= 2048 && storage.height <= 2048 &&
        storage.decodedSize === storage.width * storage.height * 4,
      'Legacy particle requires bounded static unpadded format-0 RGBA with linear sampling');
    }
    const spriteSheet = genericSprite && parsed.frames.length > 0;
    if (ropeSprite) {
      check(staticStorage && (parsed.flags & 1) === 0, 'Rope particle requires a static linear-sampled texture');
    }
    const rgAlpha = genericSprite && parsed.fif === 0xffffffff && parsed.format === 8;
    const r8SpriteSheet = spriteSheet && parsed.fif === 0xffffffff && parsed.format === 9;
    if (genericSprite) {
      check((staticStorage || spriteSheet) && parsed.surfaces.length === 1 && storage.width <= 2048 && storage.height <= 2048,
        'Sprite material requires one bounded texture surface');
      check(parsed.fif === 13 || parsed.fif === 0xffffffff && ([0, 4, 6, 7].includes(parsed.format) || rgAlpha || r8SpriteSheet),
        'Sprite texture requires a color texture, RG88, or an R8 sprite sheet');
    }
    if (spriteSheet) {
      const { frameWidth, frameHeight, width, height, frames, flags } = parsed;
      const columns = width / frameWidth, rows = height / frameHeight;
      const validAtlas = [4, 6, 524292, 524294].includes(flags) && frames.length >= 2 && frames.length <= 64 &&
        width === storage.width && height === storage.height && width * height * 4 <= 4 * 1024 * 1024;
      const regularGrid = validAtlas &&
        Number.isInteger(frameWidth) && frameWidth >= 1 && frameWidth <= 512 &&
        Number.isInteger(frameHeight) && frameHeight >= 1 && frameHeight <= 512 &&
        Number.isInteger(columns) && Number.isInteger(rows) && columns * rows === frames.length &&
        (frameWidth + 2) * (frameHeight + 2) * frames.length * 4 <= 5 * 1024 * 1024;
      const regularCells = regularGrid && frames.every((frame, index) => frame.frameNumber === 0 &&
        frame.width1 === frameWidth &&
        frame.height1 === frameHeight && frame.width2 === 0 && frame.height2 === 0 &&
        frame.x === index % columns * frameWidth && frame.y === Math.floor(index / columns) * frameHeight);
      if (!regularCells) {
        const { width1, height1 } = frames[0];
        const fractional = frames.some(frame => [frame.x, frame.y, frame.width1, frame.height1]
          .some(value => !Number.isInteger(value)));
        check(validAtlas && fractional && width1 >= 1 && width1 <= Math.min(512,width) &&
          height1 >= 1 && height1 <= Math.min(512,height) &&
          frames.every(frame => frame.frameNumber === 0 && frame.width1 === width1 && frame.height1 === height1 &&
            frame.width2 === 0 && frame.height2 === 0 && frame.x >= 0 && frame.x <= 2 * width &&
            frame.y >= 0 && frame.y <= 2 * height),
        regularGrid ? 'Sprite sheet cells must match the authored row-major grid' :
          'Sprite sheet requires a bounded unpadded grid of 2 to 64 uniform cells');
        particleSheet = { origins: frames.map(frame => [frame.x / width,frame.y / height]),
          extent: [width1 / width,height1 / height], repeat: (flags & 2) === 0 };
      }
    }
    if (role === 'shineMask' || role === 'shineMap') {
      check(staticStorage && !parsed.frames.length && parsed.surfaces.length === 1,'Shine maps require one static surface');
    }
    const animatedShader = shaderRaster && allowShaderAnimation && parsed?.frames.length > 0;
    if (animatedShader) {
      check(parsed.frames.length >= 2 && parsed.frames.length <= 256 &&
        parsed.frames.every(({ duration }) => Number.isFinite(duration) && duration > 0 && duration <= 60),
      'Animated source shader texture requires 2 to 256 frames with durations in (0, 60] seconds');
      // Each converted frame is cropped out of its source surface.
      storageRatio = [1, 1];
    } else if (shaderRaster) {
      check(staticStorage && parsed.surfaces.length === 1, staticSurfaceError);
      if (baseShader) storageRatio = [1, 1];
      else parsed = { ...parsed, width: storage.width, height: storage.height };
    }
    if (role === 'phase' || role === 'map') {
      if (parsed.frames.length || (parsed.surfaces && parsed.surfaces.length !== 1))
        throw Object.assign(Error('Animated or multi-surface ' + (role === 'map' ? 'shake data maps' : 'waterwaves phase maps') + ' are unsupported'),
          role === 'map' ? { omitShake: true } : { omitWaterwaves: true });
      check(staticStorage, 'Missing phase texture storage dimensions');
      parsed = { ...parsed, width: storage.width, height: storage.height };
    }
    if (parsed) {
      const legacyFoliageSize = legacyFoliageImage && !parsed.frames.length && parsed.width <= 2048 && parsed.height <= 2048;
      const caps = particleSheet ? { preserveResolution: true }
        : spriteSheet ? { preserveResolution: true, atlasBorder: parsed.flags & 2 ? 'clamp' : 'repeat' }
        : role === 'particle' || ropeSprite || legacySprite || refractiveSprite || refractionNormal || role === 'shineMask' || role === 'shineMap' ||
          rasterCapture || legacyFoliageSize || textureResolution === 'original' ? { preserveResolution: true }
        : !colorTexture ? {}
        : parsed.frames.length ? animatedCaps(image, parsed)
        : textureResolution === 'compact' ? { maxWidth: compactEdge, maxHeight: compactEdge } : {};
      if (particleSheet) {
        converted = convertTextureFrames({ ...parsed, frames: [] }, scratch, caps);
        converted.width = parsed.frames[0].width1;
        converted.height = parsed.frames[0].height1;
        converted.frames = parsed.frames.map(frame => ({ image: 0, duration: frame.duration }));
      } else converted = convertTextureFrames(parsed, scratch, caps);
    }
    if (animatedShader)
      check(converted.frames?.length === parsed.frames.length, 'Source shader texture conversion must retain every frame');
    else if (blendTexture)
      check(converted.images.length === 1 && !converted.frames?.length, 'Blend conversion must retain one static image');
    if (spriteImage || refractionNormal) {
      check(spriteSheet ? converted.frames.length === parsed.frames.length : converted.images.length === 1 && !converted.frames?.length,
        'Sprite conversion must retain every frame');
      const image = converted.images[0];
      if (refractiveSprite || refractionNormal)
        check(converted.width === parsed.width && converted.height === parsed.height &&
          image.width === parsed.width && image.height === parsed.height, 'Refractive texture conversion must retain every texel');
      if (legacySprite && parsed.flags === 0) {
        // The sprite sampler clamps UVs. A nearly black red border bounds
        // the difference from the legacy shader's linear repeat sampling.
        const { width, height, data } = image;
        const dimEdge = (x, y) => data[(y * width + x) * 4] <= 1;
        for (let x = 0; x < width; x++)
          check(dimEdge(x, 0) && dimEdge(x, height - 1), 'Legacy particle repeat texture requires a dark red border');
        for (let y = 1; y < height - 1; y++)
          check(dimEdge(0, y) && dimEdge(width - 1, y), 'Legacy particle repeat texture requires a dark red border');
      }
      if (role === 'particle') {
        check(converted.width === 128 && converted.height === 512 && image.width === 128 && image.height === 512,
          'Pinned particle conversion must retain its original dimensions');
      }
      if (role === 'particle' || rgAlpha || r8SpriteSheet) {
        // Match ConvertTexture0Format in the genericparticle fragment shader.
        converted.images = converted.images.map(image => {
          check(Buffer.isBuffer(image.data) && image.data.length === image.width * image.height * 4,
            'Invalid single or dual channel sprite conversion');
          const mapped = Buffer.from(image.data);
          for (let at = 0; at < mapped.length; at += 4) {
            mapped[at] = mapped[at+1] = mapped[at+2] = r8SpriteSheet ? 255 : image.data[at];
            mapped[at+3] = image.data[at+(r8SpriteSheet ? 0 : 1)];
          }
          return { ...image, data: mapped };
        });
      }
    }
    check(Array.isArray(converted.images) && converted.images.length > 0, 'Missing converted texture images');
    check(Number.isFinite(converted.width) && converted.width > 0 &&
      Number.isFinite(converted.height) && converted.height > 0, 'Invalid logical texture dimensions');
    check(manifest.assets.length + converted.images.length <= 1024, 'Too many assets');
    const firstAsset = manifest.assets.length;
    const existingNames = new Set(manifest.assets.map(asset => asset.name));
    let offset = payload.reduce((n, b) => n + b.length, 0);
    const images = converted.images.map((image, i) => {
      check(Number.isSafeInteger(image.width) && image.width > 0 &&
        Number.isSafeInteger(image.height) && image.height > 0 && Buffer.isBuffer(image.data) &&
        image.data.length === image.width * image.height * 4, 'Invalid converted texture image');
      if (offset + image.data.length > LIMIT) {
        io.onRasterBudget?.();
        throw new SceneRasterBudgetError('Asset payload exceeds budget');
      }
      const name = (role === 'particle' ? 'particle/' : ropeSprite ? 'particle/rope/' : genericSprite || legacySprite ? 'particle/sprite/' :
        refractiveSprite ? 'particle/refractive/' : refractionNormal ? 'particle/normal/' : blendTexture ? 'effectblend/' : baseShader ? 'material/' :
        role === 'map' ? 'effectmap/' : role === 'phase' ? 'effectphase/' : role === 'data' || staticMask || role === 'shineMask' ? 'effectmask/' : role === 'noise' || role === 'shineNoise' || role === 'shineMap' ? 'effectnoise/' : '') + logical + '#' + i;
      // Separate texture roles can require distinct pixel data from the same source.
      const asset = { name: existingNames.has(name) ? name + '@' + role : name,
        offset, length: image.data.length, width: image.width, height: image.height };
      if (spriteSheet) asset.role = 'particle-atlas';
      else if (!colorTexture && !spriteImage && !blendTexture && !baseShader) asset.role = 'data';
      offset += image.data.length;
      return asset;
    });
    const frames = (converted.frames?.length ? converted.frames : [{ image: 0, duration: 1 }]).map(frame => {
      check(Number.isSafeInteger(frame.image) && frame.image >= 0 && frame.image < images.length &&
        Number.isFinite(frame.duration) && frame.duration > 0, 'Invalid converted texture frame');
      return { asset: firstAsset + frame.image, duration: frame.duration };
    });
    texture = { width: converted.width, height: converted.height, frames, animated: !!converted.frames?.length };
    if (particleSheet) texture.particleSheet = particleSheet;
    if (storageRatio) texture.storageRatio = storageRatio;
    if (ropeSprite) texture.repeat = (parsed.flags & 2) === 0;
    if (shaderRaster) {
      // Wallpaper Engine TEX sampler flags for nearest and clamp-to-edge.
      texture.nearest = (parsed.flags & 1) !== 0;
      texture.repeat = (parsed.flags & 2) === 0;
    }
    manifest.assets.push(...images); payload.push(...converted.images.map(image => image.data));
    textureCache.set(key, texture); addedTextures.push(key);
    return texture;
  }
  let warnedInferredMask = false;
  const warnedWaterwavesInference = new Set();
  const warnedShakeInference = new Set();
  let preciseBlurAttempted = false, preciseBlurDefinition, preciseBlurFailure;
  let blurChecked = false, blurFailure, legacyBlur;
  let localContrastChecked = false, localContrastFailure;
  let foliageSwayChecked = false, foliageSwayFailure;
  const rayGraphs = new Map();
  let waterFlowGraph, waterFlowFailure;
  let waterRippleGraph, waterRippleFailure;
  let tintGraph, tintFailure;
  const opacityAliasGraphs = new Map();
  let blendGraph, blendFailure, legacyMaskedBlend;
  const textureFormats = new Map();
  function readTextureFormat(name) {
    const logical = texturePath(name);
    if (!textureFormats.has(logical)) {
      const { format, fif } = parseTexture(read(logical, SOURCE_LIMIT), { lazy: true, sceneVideo: Boolean(io.stageSceneVideo) });
      textureFormats.set(logical, fif === 0xffffffff ? format : undefined);
    }
    return textureFormats.get(logical);
  }
  const shaderImporter = createSourceShaderImporter({
    read, safeName, scratch, readTextureFormat, properties: io.properties,
    loadTexture: (entry, role, image, addedTextures, allowAnimation, allowVideo) =>
      loadTexture(entry, role, image, addedTextures, undefined, allowAnimation, allowVideo),
    sceneExtent: [manifest.scene.width, manifest.scene.height], partial: io.partial
  });
  const sourceShaders = io.sourceShaders ? shaderImporter : null;
  let legacyWaterFlowGraph;
  function usesLegacyWaterFlowGraph() {
    if (!sourceShaders) return false;
    if (legacyWaterFlowGraph === undefined) {
      try {
        legacyWaterFlowGraph = legacyWaterFlowGraphDigests.every(([file, digest]) =>
          crypto.createHash('sha256').update(read(file, 64 * 1024)).digest('hex') === digest);
      } catch {
        legacyWaterFlowGraph = false;
      }
    }
    return legacyWaterFlowGraph;
  }
  const legacyEntryGraphs = new Map();
  function usesLegacyEntryGraph(effect) {
    const expected = sourceShaders && legacyEntryGraphDigests.get(effect.file);
    if (!expected) return false;
    if (!legacyEntryGraphs.has(effect.file)) {
      let supported = false;
      try {
        const bytes = read(effect.file, 64 * 1024);
        supported = expected.includes(crypto.createHash('sha256').update(bytes).digest('hex'));
      } catch {
        // Leave unrecognized or unavailable definitions to the named importer.
      }
      legacyEntryGraphs.set(effect.file, supported);
    }
    return legacyEntryGraphs.get(effect.file);
  }
  const shaderEvidence = io.shaderEvidence ?? [];
  const shaderKeys = [];
  const shaderGraphKeys = [];
  const captureProducers = new Map();
  const hiddenCaptureProducers = new Set();
  const processedCaptureProducers = new Set();
  const rasterCaptureProducers = new Map();
  let captureCount = 0;

  function isRasterCaptureProducer(obj, node, model, material, pass, texture, layer, processed = false) {
    const staticValue = setting => setting == null || typeof setting !== 'object' || Array.isArray(setting);
    // Export only the local unmodified raster. Parent transforms, material
    // variants with extra sampling, and postprocessed surfaces need a renderer.
    return (processed || !obj.effects?.length) && !dependencies[node].length && parents[node] < 0 &&
      Object.keys(obj).every(key => rasterCaptureFields.has(key) || (processed && key === 'depth' && obj.depth === 1)) &&
      ['visible', 'origin', 'size', 'angles', 'scale', 'alpha', 'color'].every(key => staticValue(obj[key])) &&
      (obj.visible === undefined || typeof obj.visible === 'boolean') &&
      (obj.alignment === undefined || obj.alignment === 'center') &&
      vector(obj.scale, [1, 1, 1]).every(component => component === 1) &&
      vector(obj.angles, [0, 0, 0]).every(angle => angle === 0) &&
      layer.alpha === 1 && layer.color.length === 3 && layer.color.every(component => component === 1) &&
      Object.keys(model).every(key => rasterCaptureModelFields.has(key)) &&
      Object.keys(material).every(key => key === 'passes') &&
      Object.keys(pass).every(key => rasterCapturePassFields.has(key)) &&
      (pass.blending == null || ['normal', 'translucent'].includes(pass.blending)) &&
      (pass.cullmode == null || pass.cullmode === 'nocull') &&
      (pass.depthtest == null || pass.depthtest === 'disabled') &&
      (pass.depthwrite == null || pass.depthwrite === 'disabled') &&
      (pass.alphawriting == null || pass.alphawriting === 'default') &&
      Object.entries(pass.combos || {}).every(([name, setting]) => name.toUpperCase() === 'VERSION'
        ? [0, 1, 2].includes(setting) : name === 'SPRITESHEET' && setting === 0) &&
      Array.isArray(pass.textures) && pass.textures.length === 1 && typeof pass.textures[0] === 'string' &&
      !texture.animated && texture.storageRatio && layer.width === texture.width && layer.height === texture.height;
  }

  function isProcessedCaptureProducer(obj, node, model, material, pass, texture, layer) {
    return layer.effects.length >= 3 && obj.visible !== false && !texture.video && !layer.vertexSkew &&
      ['source-over', 'copy'].includes(layer.blend) &&
      isRasterCaptureProducer(obj, node, model, material, pass, texture, layer, true) &&
      isStableImplicitEffectChain(obj, layer);
  }

  function isStableImplicitEffectChain(obj, layer) {
    const effects = obj.effects ?? [];
    if (effects.length !== layer.effects.length || hasAuthoredSceneScripts()) return false;
    // A base pass writes A. Each implicit effect swaps A and B, except the
    // terminal pass of a visible layer. Explicit targets need separate tracking.
    return effects.every((effect, index) => {
      if ((effect.visible !== undefined && effect.visible !== true) ||
          effectBindings.lookupSourceIndex(layer.effects[index]) !== index) return false;
      try {
        return sourceShaders.isImplicitSinglePass(effect.file);
      } catch { return false; }
    });
  }

  function copyCaptureMode(obj, node, pass, texture, layer, ordinaryCopy) {
    if (!ordinaryCopy.enabled || !usesPlanarProjection(node) || layer.puppet !== undefined ||
        layer.frames || layer.vertexSkew || layer.colorBlendMode || layer.mediaArtwork || texture.animated || texture.video ||
        value(obj.clearalpha, false) || value(obj.brightness, 1) !== 1 ||
        layer.alpha !== 1 || layer.color.length !== 3 || layer.color.some(component => component !== 1) ||
        (obj.visible !== undefined && typeof obj.visible !== 'boolean') ||
        !['genericimage', 'genericimage2', 'genericimage3', 'genericimage4'].includes(pass.shader) ||
        Object.keys(pass.constantshadervalues ?? {}).length ||
        !Array.isArray(pass.textures) || pass.textures.length !== 1 || typeof pass.textures[0] !== 'string' ||
        !Object.entries(pass.combos ?? {}).every(([key, setting]) => key.toUpperCase() === 'VERSION'
          ? [0, 1, 2].includes(setting) : key === 'SPRITESHEET' && setting === 0)) return undefined;
    // The incoming image remains in target A when the only active pass is the
    // verified terminal Tint. Hidden stages do not add intermediate passes.
    const active = (obj.effects ?? []).filter(effect => effect.visible !== false);
    if (obj.visible !== false && (!active.length || (active.length === 1 && active[0].file === tint.file &&
      layer.effects.length === 1 && layer.effects[0].type === 'tint'))) return 'base';
    if (!layer.effects.length || !isStableImplicitEffectChain(obj, layer)) return undefined;
    if (obj.visible === false) return layer.effects.length >= 2 ? 'processed' : undefined;
    return layer.effects.length >= 3 ? 'processed' : 'base';
  }

  function usesPlanarProjection(node) {
    for (let at = node; at >= 0; at = parents[at]) {
      const raw = objects[at];
      const angles = vector(raw.angles, [0, 0, 0]);
      if (value(raw.perspective, false) || angles[0] || angles[1]) return false;
      const animation = raw.angles?.animation;
      for (const channel of [animation?.c0, animation?.c1]) {
        if (Array.isArray(channel) && channel.some(key => key?.value ||
            (key?.front?.enabled && key.front.y) || (key?.back?.enabled && key.back.y))) return false;
      }
    }
    return true;
  }

  function addSourceShader(effect, sourceIndex, obj, addedTextures, isQuad, appendEffect, layerCaptures,
      fallbackToNamed = false, allowLocalCopy = false, deferLocalCopy, compositionInputA, puppetLocal = false) {
    if (effect.visible === false) return true;
    const baseMaterial = sourceIndex === baseMaterialSourceIndex;
    // Keep the active-effect budget available on layers with a long authored chain.
    const scriptedVisibility = !baseMaterial && sourceIndex < effectBindings.effectSlotLimit &&
      effectBindings.effectVisibilityScript(effect.visible) &&
      (effect.visible.value || obj.effects.length <= maxLayerEffects);
    const userVisibility = !baseMaterial && sourceIndex < effectBindings.effectSlotLimit &&
      effectBindings.initialUserVisibility(effect.visible, io.properties) !== undefined;
    const assets = manifest.assets.length, bytes = payload.length, textureCount = addedTextures.length;
    const label = 'Object ' + obj.id + (baseMaterial ? ' base material ' : ' effect ' + sourceIndex + ' ') + effect.file;
    const diagnostics = [];
    const pendingCaptures = new Map();
    const rollbackTextures = () => {
      manifest.assets.length = assets;
      payload.length = bytes;
      for (const key of addedTextures.splice(textureCount)) textureCache.delete(key);
    };
    try {
      check(isQuad || puppetLocal, 'requires a planar quad with layer-local input');
      const copyBackground = value(obj.copybackground, false);
      if (puppetLocal) check(copyBackground === false, 'puppet source shader requires Copy Background to be disabled');
      const ordinaryQuad = !composition.isKnown(obj.image);
      check(!ordinaryQuad || !copyBackground || copyBackground === true, 'copybackground must be boolean');
      const requiresProjection = ordinaryQuad && copyBackground === true;
      const node = ids.get(obj.id);
      const captureSource = id => {
        const raster = rasterCaptureProducers.get(id);
        if (raster && dependencies[node].includes(raster.node))
          return loadTexture(raster.texture, 'rasterCapture', objects[raster.node].image, addedTextures);
        const producer = captureProducers.get(id);
        check(producer && (producer.asset !== undefined || producer.node < node) && dependencies[node].includes(producer.node),
          'image-layer capture ' + id + ' requires a declared static raster or earlier visible fullscreen Tint dependency, or a supported planar Copy Background dependency');
        if (producer.shaderCapture !== undefined) return producer.shaderCapture;
        if (layerCaptures.has(producer)) return layerCaptures.get(producer);
        if (!pendingCaptures.has(producer)) {
          const index = captureCount + layerCaptures.size + pendingCaptures.size;
          check(index < maxCaptures, 'more than ' + maxCaptures + ' image-layer captures');
          pendingCaptures.set(producer, index);
        }
        return pendingCaptures.get(producer);
      };
      const soleEffect = !baseMaterial && obj.effects.filter(stage => stage.visible !== false).length === 1;
      const legacyEntryGraph = usesLegacyEntryGraph(effect);
      const composeEntryCopy = legacyEntryGraph && (obj.image === 'models/util/composelayer.json' ||
        composition.isFullscreen(obj.image)) &&
        copyBackground === true && soleEffect;
      const legacyRayEntryCopy = legacyEntryGraph && (effect.file === shine.file || effect.file === godRays.file);
      const ownCapture = Number.isSafeInteger(obj.id) &&
        (composeEntryCopy || (allowLocalCopy && (legacyRayEntryCopy || soleEffect))) ?
        '_rt_imageLayerComposite_' + obj.id + '_a' : undefined;
      const ownPrevious = !puppetLocal && ordinaryQuad && !requiresProjection && usesPlanarProjection(node) &&
        Number.isSafeInteger(obj.id) ? '_rt_imageLayerComposite_' + obj.id + '_b' : compositionInputA;
      const source = scriptedVisibility || userVisibility ? { ...effect, visible: true } : effect;
      const diagnose = message => diagnostics.push(message);
      const historyOwner = (ordinaryQuad || obj.image === 'models/util/composelayer.json') &&
        effect.file === 'effects/motionblur/effect.json' &&
        obj.effects.filter(stage => stage.file === effect.file).length === 1 ? obj.id : undefined;
      const prepared = baseMaterial
        ? sourceShaders.prepareBaseMaterial(effect.file, effect.passes[0], obj.image, addedTextures, diagnose)
        : sourceShaders.prepare(source, obj.image, addedTextures, diagnose,
          captureSource, requiresProjection, allowLocalCopy, ownCapture, ownPrevious, composeEntryCopy, historyOwner, puppetLocal);
      if (prepared?.localCopy && deferLocalCopy) {
        rollbackTextures();
        deferLocalCopy();
        return true;
      }
      for (const message of diagnostics) warn(label + ': ' + message);
      if (!prepared) return true;
      if (fallbackToNamed) check(!prepared.passes, 'Waterwaves requires a single pass with layer-local input');
      if ((prepared.passes ?? [prepared]).some(pass => pass.program?.effectProjection || pass.usesInverseEffectProjection))
        check(usesPlanarProjection(node), 'effect projection requires planar transforms without perspective or out-of-plane rotation');
      if ((prepared.passes ?? [prepared]).some(pass => pass.program?.textures.some(texture => texture.frames)))
        check(usesPlanarProjection(node), 'animated source shader textures require planar transforms');
      const pendingPrograms = new Map();
      const indexProgram = source => {
        const key = JSON.stringify(source);
        const existing = shaderKeys.indexOf(key);
        if (existing >= 0) return existing;
        if (pendingPrograms.has(key)) return pendingPrograms.get(key).index;
        const program = shaderKeys.length + pendingPrograms.size;
        check(program < maxPrograms, 'more than ' + maxPrograms + ' source shader programs');
        pendingPrograms.set(key, { index: program, source });
        return program;
      };
      const provenance = { object: obj.id, ...(baseMaterial ? { baseMaterial: true } : { effect: sourceIndex }), file: effect.file };
      let normalized;
      if (prepared.passes) {
        const passes = prepared.passes.map(pass => {
          if (pass.copy !== undefined) return { copy: pass.copy, target: pass.target };
          if (pass.swap !== undefined) return { swap: pass.swap, target: pass.target };
          return { program: indexProgram(pass.program), target: pass.target, inputs: pass.inputs };
        });
        const graph = { targets: prepared.targets, passes };
        const key = JSON.stringify(graph);
        let graphIndex = shaderGraphKeys.indexOf(key);
        if (graphIndex < 0) {
          graphIndex = shaderGraphKeys.length;
          check(graphIndex < maxGraphs, 'more than ' + maxGraphs + ' source shader graphs');
          (manifest.shaderGraphs ??= []).push(graph);
          shaderGraphKeys.push(key);
        }
        shaderEvidence.push({ ...provenance, graph: graphIndex, targets: graph.targets,
          passes: prepared.passes.map((pass, index) => pass.program
            ? { ...passes[index], material: pass.material, ...pass.evidence }
            : passes[index]) });
        normalized = { type: 'shadergraph', program: graphIndex };
      } else {
        const program = indexProgram(prepared.program);
        shaderEvidence.push({ ...provenance, program, ...prepared.evidence });
        normalized = { type: 'sourceshader', program };
      }
      for (const [pass, stage] of (prepared.passes ?? [prepared]).entries()) {
        if (baseMaterial || !stage.program) continue;
        if (pass >= effectBindings.shaderMaterialPassLimit) {
          if (stage.bindings.length)
            warn(label + ' pass ' + (pass + 1) + ': SceneScript shader uniforms are limited to the first 8 passes.');
          continue;
        }
        if (stage.materialProperties.length)
          effectBindings.rememberShaderMaterial(normalized, pass, stage.materialProperties);
        for (const binding of stage.bindings)
          effectBindings.remember(normalized, { objectID: obj.id, sourceIndex, pass, sourcePass: stage.sourcePass, ...binding });
      }
      if (scriptedVisibility || userVisibility)
        effectBindings.remember(normalized, { objectID: obj.id, sourceIndex, key: 'visible',
          property: 'effectVisible', setting: effect.visible, properties: io.properties });
      appendEffect(normalized, sourceIndex, prepared.primaryTexture);
      for (const [key, { source }] of pendingPrograms) {
        (manifest.shaders ??= []).push(source);
        shaderKeys.push(key);
      }
      for (const [layer, index] of pendingCaptures) layerCaptures.set(layer, index);
      return true;
    } catch (error) {
      rollbackTextures();
      if (baseMaterial) throw error;
      warn((fallbackToNamed ? 'Source shader fell back to named effect: ' : 'Unsupported source shader omitted: ') +
        label + ': ' + error.message);
      return false;
    }
  }
  function commitShaderCaptures(layer, captures) {
    // Publish the producer IDs only after the consumer layer has been admitted.
    for (const [producer, index] of captures) {
      producer.shaderCapture = index;
      if (processedCaptureProducers.has(producer)) {
        if (producer.copyBackground) producer.captureEffectOutput = true;
        manifest.version = Math.max(manifest.version, producer.copyBackground ? 156 : 155);
      } else if (producer.asset !== undefined) {
        producer.copyBackground = true;
        manifest.version = Math.max(manifest.version, 116);
      }
      if (hiddenCaptureProducers.has(producer)) {
        producer.captureWhenHidden = true;
        manifest.version = Math.max(manifest.version, 117);
      }
    }
    captureCount += captures.size;
    for (const effect of layer.effects) {
      if (effect.type === 'sourceshader') {
        const program = manifest.shaders[effect.program];
        if (program.sceneInputs) manifest.version = Math.max(manifest.version, 65);
        if (program.audioSpectrum) manifest.version = Math.max(manifest.version, 85);
      }
      if (effect.type !== 'shadergraph') continue;
      const { targets, passes } = manifest.shaderGraphs[effect.program];
      if (passes.some(pass => manifest.shaders[pass.program]?.sceneInputs))
        manifest.version = Math.max(manifest.version, 65);
      if (passes.some(pass => manifest.shaders[pass.program]?.audioSpectrum))
        manifest.version = Math.max(manifest.version, 85);
      if (requiresSchema68({ targets, passes }))
        manifest.version = Math.max(manifest.version, 68);
      else if (targets.some(target => target.clear !== undefined || target.format?.endsWith('16f') ||
          target.format === 'r8' && target.width === undefined))
        manifest.version = Math.max(manifest.version, 67);
      else if (targets.some(target => Object.hasOwn(target, 'fit')))
        manifest.version = Math.max(manifest.version, 66);
      else if (passes.some(pass => pass.copy !== undefined))
        manifest.version = Math.max(manifest.version, 64);
      else if (targets.some(target => target.history === true))
        manifest.version = Math.max(manifest.version, 63);
      else if (targets.some(target => typeof target === 'object'))
        manifest.version = Math.max(manifest.version, 62);
      if (passes.some(pass => manifest.shaders[pass.program]?.effectProjection))
        manifest.version = Math.max(manifest.version, 43);
      else if (passes.some(pass => pass.inputs?.some(input => input.source <= -3)))
        manifest.version = Math.max(manifest.version, 34);
    }
  }
  const gradientGraphs = new Map();
  function readsScene(effect) {
    if (effect.type === 'shine' || effect.type === 'godrays') return effect.copyBackground === true;
    return effect.type === 'shadergraph' && manifest.shaderGraphs[effect.program].passes
      .some(pass => pass.inputs?.some(input => input.source === -3));
  }

  function normalizeTint(obj, effect, sourceIndex, addedTextures, { disabledProbe = false, flatSource } = {}) {
    const assetCount = manifest.assets.length, payloadCount = payload.length, loaded = [];
    const label = 'Object ' + obj.id + ' effect ' + sourceIndex + ' Tint';
    try {
      const parameters = [];
      const filter = tint.normalize(effect, { properties: io.properties,
        warn: message => warn('Tint object ' + obj.id + ' ' + message),
        verify: () => {
          if (!tintGraph && !tintFailure) {
            try { tintGraph = tint.verifyGraph(read); }
            catch (error) { tintFailure = error; }
          }
          if (tintFailure) throw tintFailure;
          return tintGraph;
        },
        bind: (key, setting) => {
          if ((disabledProbe && typeof setting.user !== 'string') ||
              sourceIndex >= effectBindings.effectSlotLimit) return false;
          parameters.push({ objectID: obj.id, sourceIndex, key, setting,
            property: key === 'color' ? 'tintColor' : 'tintAlpha' });
          return true;
        } });
      if (!filter) return;
      const { maskTexture, implicitMask, ...normalized } = filter;
      check(flatSource !== 'uniform' || !maskTexture || maskTexture === tint.white, 'flat solid Tint requires a uniform mask');
      check(!implicitMask || tintGraph.maskReplacesOpacity, 'MASK1 requires a texture for this Tint shader');
      if (maskTexture === tint.white) tint.verifyWhite(read);
      const mask = maskTexture && maskTexture !== tint.white ? loadTexture(maskTexture, 'staticMask', obj.image, loaded) : null;
      const legacyMask = maskTexture && tintGraph.maskReplacesOpacity;
      if (legacyMask && (normalized.opacity !== 1 || parameters.some(binding => binding.key === 'alpha'))) {
        normalized.opacity = 1;
        warn(label + ' uses the legacy mask in place of authored alpha.');
      }
      addedTextures.push(...loaded);
      const stage = { ...normalized, mask: mask ? mask.frames[0].asset : -1, maskUvScale: mask?.storageRatio ?? [1, 1] };
      for (const binding of parameters) if (!legacyMask || binding.key !== 'alpha') effectBindings.remember(stage, binding);
      return stage;
    } catch (error) {
      manifest.assets.length = assetCount;
      payload.length = payloadCount;
      for (const key of loaded) textureCache.delete(key);
      if (flatSource && !disabledProbe) throw Error(label + ': ' + error.message, { cause: error });
      warn('Unsupported effect omitted: ' + label + ': ' + error.message);
    }
  }

  function normalizeSimpleEffect(effect, constants) {
    if (effect.file === 'effects/spin/effect.json') return { type: 'spin',
      speed: number(constants.speed, 1), phase: number(constants.phase, 0),
      center: vector(constants.center, [.5, .5]), ratio: number(constants.ratio, 1),
      masksize: number(constants.size, .1), feather: number(constants.feather, .002),
      axis: number(constants.angle, 0) };
    if (effect.file === 'effects/pulse/effect.json') return { type: 'pulse',
      speed: number(constants.speed, 3), phase: number(constants.phase, 0), amount: number(constants.amount, 1),
      bounds: vector(constants.bounds, [0, 1]), tintlow: vector(constants.tintlow, [1, 1, 1]),
      tinthigh: vector(constants.tinthigh, [1, 1, 1]), power: number(constants.power, 1) };
  }

  const identityPulse = effect => effect.type === 'pulse' && effect.tintlow.length === 3 &&
    effect.tinthigh.length === 3 && effect.tintlow.every(x => x === 1) && effect.tinthigh.every(x => x === 1);
  function validHiddenSimpleEffect(effect) {
    if (!Object.values(effect).filter(value => typeof value !== 'string')
      .flat().every(value => Number.isFinite(value) && Math.abs(value) <= 1e9)) return false;
    if (effect.type === 'spin')
      return effect.center.length === 2 && effect.ratio > 1e-9 && effect.masksize >= 0 && effect.feather >= 0;
    return effect.bounds.length === 2 && effect.bounds[1] > effect.bounds[0] && effect.amount >= 0 &&
      effect.power >= 0 && effect.power <= 16 && effect.tintlow.length === 3 && effect.tinthigh.length === 3 &&
      !identityPulse(effect);
  }
  const constantsFor = effect => Object.assign(Object.create(null), ...(effect.passes || []).map(p => p.constantshadervalues || {}));

  function effectsFor(obj, addedTextures, supportsRayEffects, isQuad, layerCaptures, ordinaryCopy, applyVertexSkew, flatSource, baseEffect,
      legacyFoliagePixels = false, puppetLocal = false) {
    const effects = baseEffect ? [baseEffect] : [];
    const appendEffect = (effect, sourceIndex) => {
      effectBindings.rememberSourceIndex(effect, sourceIndex);
      effects.push(effect);
    };
    const deferredLocalShaders = [];
    const deferredHidden = [];
    const rememberUserVisibility = (normalized, sourceIndex, setting) => {
      effectBindings.remember(normalized, { objectID: obj.id, sourceIndex, key: 'visible',
        property: 'effectVisible', setting, properties: io.properties });
      effectBindings.rememberSourceIndex(normalized, sourceIndex);
    };
    const appendUserVisibleEffect = (effect, sourceIndex, label, load) => {
      const initial = isQuad && sourceIndex < effectBindings.effectSlotLimit
        ? effectBindings.initialUserVisibility(effect.visible, io.properties) : undefined;
      const readStage = () => {
        const stage = load(initial === undefined ? effect : { ...effect, visible: true });
        if (stage && initial !== undefined) rememberUserVisibility(stage, sourceIndex, effect.visible);
        return stage;
      };
      if (initial === false) deferredHidden.push({ sourceIndex, label, load: readStage });
      else {
        const stage = readStage();
        if (stage) appendEffect(stage, sourceIndex);
      }
    };
    const allowLocalCopy = ordinaryCopy?.enabled === true;
    const compositionInputA = sourceIndex => {
      if (!isQuad || (obj.image !== 'models/util/composelayer.json' && !composition.isFullscreen(obj.image)) ||
          value(obj.copybackground, false) !== false ||
          !Number.isSafeInteger(obj.id)) return undefined;
      const target = '_rt_imageLayerComposite_' + obj.id + '_a';
      const overrides = obj.effects[sourceIndex]?.passes;
      if (!Array.isArray(overrides) || !overrides.some(pass => pass?.textures?.[0] === target)) return undefined;
      // These validated named effects each have one outer layer output;
      // Local Contrast's reduced-resolution passes write only local targets.
      const prefix = obj.effects.slice(0, sourceIndex);
      if (prefix.some(stage => stage.file === 'effects/waterwaves/effect.json')) {
        try {
          const graph = json('effects/waterwaves/effect.json');
          if (graph.fbos?.length || graph.passes?.length !== 1 ||
              Object.keys(graph.passes[0]).some(key => key !== 'material') ||
              graph.passes[0].material !== 'materials/effects/waterwaves.json') return undefined;
        } catch { return undefined; }
      }
      const known = prefix.every((effect, index) => {
        const type = effect.file === localContrast.file ? 'localcontrast' :
          effect.file === 'effects/waterwaves/effect.json' ? 'waterwaves' : undefined;
        if (!type) return false;
        const retained = effects.find(stage => effectBindings.lookupSourceIndex(stage) === index);
        return retained ? retained.type === type :
          effect.visible === false ||
            (type === 'localcontrast' && effectBindings.initialUserVisibility(effect.visible, io.properties) === false);
      });
      return known ? target : undefined;
    };
    const addShader = (effect, sourceIndex, fallbackToNamed = false) => {
      if ((isQuad || puppetLocal) && sourceIndex < effectBindings.effectSlotLimit &&
          effectBindings.initialUserVisibility(effect.visible, io.properties) === false) {
        deferredHidden.push({ sourceIndex, label: 'Source shader', load: () => {
          let stage;
          addSourceShader(effect, sourceIndex, obj, addedTextures, isQuad, normalized => {
            effectBindings.rememberSourceIndex(normalized, sourceIndex);
            stage = normalized;
          }, layerCaptures, fallbackToNamed, ordinaryCopy?.enabled === true, undefined,
          compositionInputA(sourceIndex), puppetLocal);
          return stage;
        } });
        return true;
      }
      return addSourceShader(effect, sourceIndex, obj, addedTextures, isQuad, appendEffect, layerCaptures, fallbackToNamed,
        allowLocalCopy, () => deferredLocalShaders.push({ effect, sourceIndex, position: effects.length }),
        compositionInputA(sourceIndex), puppetLocal);
    };
    const loadBlend = (effect, sourceIndex) => {
      const assetCount = manifest.assets.length, payloadCount = payload.length, loaded = [];
      const label = 'Object ' + obj.id + ' effect ' + sourceIndex + ' Blend';
      try {
        if (!blendGraph && !blendFailure) {
          try { blendGraph = textureBlend.verifyGraph(read, effect.file); }
          catch (error) { blendFailure = error; }
        }
        if (blendFailure) throw blendFailure;
        const bindings = [];
        const stage = textureBlend.normalize(effect, blendGraph, {
          properties: io.properties, warn: message => warn(label + ' ' + message),
          nativeSlot: sourceIndex < effectBindings.effectSlotLimit,
          reportBinding: binding => bindings.push(binding),
        });
        if (!stage) return;
        check(isQuad, 'Blend requires an image or composition quad');
        const source = loadTexture(stage.texture, 'blendTexture', obj.image, loaded);
        const normalized = { ...stage, texture: source.frames[0].asset, textureUvScale: source.storageRatio };
        for (const binding of bindings)
          effectBindings.remember(normalized, { objectID: obj.id, sourceIndex, ...binding });
        effectBindings.rememberSourceIndex(normalized, sourceIndex);
        addedTextures.push(...loaded);
        return normalized;
      } catch (error) {
        manifest.assets.length = assetCount;
        payload.length = payloadCount;
        for (const key of loaded) textureCache.delete(key);
        if (!io.partial) throw Error(label + ': ' + error.message, { cause: error });
        warn('Unsupported effect omitted: ' + label + ': ' + error.message);
      }
    };
    const loadRipple = (effect, sourceIndex, visibility, initiallyHidden) => {
      const assetCount = manifest.assets.length, payloadCount = payload.length, loaded = [];
      const label = 'Object ' + obj.id + ' effect ' + sourceIndex + ' Water Ripple';
      try {
        if (!waterRippleGraph && !waterRippleFailure) {
          try { waterRippleGraph = waterRipple.verifyGraph(read); }
          catch (error) { waterRippleFailure = error; }
        }
        if (waterRippleFailure) throw waterRippleFailure;
        if (visibility) effect = { ...effect, visible: true };
        let settings;
        let stage = waterRipple.normalize(effect, waterRippleGraph, value => { settings = value; });
        if (!stage) return;
        if (settings) {
          const source = { ...effect };
          const values = { ...effect.passes?.[0]?.constantshadervalues };
          for (const { key, setting } of settings.bindings) {
            const settingLabel = label + ' ' + key;
            const initial = savedValue(setting, io.properties, warn, settingLabel);
            if (typeof setting.user === 'string')
              warn(settingLabel + ' uses its initial user value. Runtime property changes are unsupported.');
            if (key === 'visible') {
              check(typeof initial === 'boolean', 'Water Ripple visibility must be boolean');
              source.visible = initial;
            } else {
              values[key] = { value: initial };
            }
          }
          if (effect.passes?.length) source.passes = [{ ...effect.passes[0], constantshadervalues: values }];
          stage = waterRipple.normalize(source, waterRippleGraph);
          if (!stage) return;
        }
        const readDefaultNormal = stage.normalTexture === waterRipple.normal ? () => waterRipple.readDefaultNormal(read) : undefined;
        const normal = loadTexture(stage.normalTexture, 'map', obj.image, loaded, readDefaultNormal);
        if (stage.maskTexture === waterRipple.white) waterRipple.verifyWhite(read);
        const mask = stage.maskTexture === null ? null : loadTexture(stage.maskTexture, 'map', obj.image, loaded);
        const maskUvScale = stage.maskCoordinates === 'mask' ? mask.storageRatio :
          stage.maskCoordinates === 'normal' ? normal.storageRatio : [1, 1];
        const normalized = { ...stage.options, flow: normal.frames[0].asset,
          mask: mask ? mask.frames[0].asset : -1, maskUvScale };
        if (visibility) rememberUserVisibility(normalized, sourceIndex, visibility);
        addedTextures.push(...loaded);
        return normalized;
      } catch (error) {
        manifest.assets.length = assetCount;
        payload.length = payloadCount;
        for (const key of loaded) textureCache.delete(key);
        const reason = error.omitShake ? 'Water Ripple requires a single static data texture per map' : error.message;
        if (!io.partial && !initiallyHidden) throw Error(label + ': ' + reason, { cause: error });
        warn('Unsupported effect omitted: ' + label + ': ' + reason);
      }
    };
    for (const [sourceIndex, effect] of (obj.effects || []).entries()) {
      if (sourceShaders && vertexSkew.isVertexEffect(effect)) {
        if (effect.visible === false) continue;
        const label = 'Object ' + obj.id + ' effect ' + sourceIndex + ' Vertex Skew';
        try {
          check(applyVertexSkew && obj.effects.length === 1,
            'Vertex Skew requires a sole effect on a planar image with ordinary alpha or additive blending');
          applyVertexSkew(vertexSkew.normalize(effect, read));
          // Vertex mode keeps the quad's UVs. Optional frac(UV) is an identity in its interior.
          warn(label + ' uses layer-size vertex offsets and source UVs on the final planar draw.');
        } catch (error) {
          warn('Unsupported source shader omitted: ' + label + ': ' + error.message);
        }
        continue;
      }
      if (textureBlend.isKnown(effect.file)) {
        if (effect.visible === false) continue;
        if (sourceShaders && (legacyMaskedBlend ??= textureBlend.matchesLegacyMaskedGraph(read))) {
          addShader(effect, sourceIndex);
          continue;
        }
        if (sourceShaders && Array.isArray(effect.passes) && effect.passes.some(pass =>
            Array.isArray(pass?.textures) && pass.textures.some(texture =>
              /^_rt_/i.test(typeof texture === 'string' ? texture : texture?.name ?? '')))) {
          addShader(effect, sourceIndex);
          continue;
        }
        if (sourceIndex < effectBindings.effectSlotLimit && effect.visible?.value === false &&
            effectBindings.effectVisibilityScript(effect.visible)) {
          deferredHidden.push({ sourceIndex, label: 'Blend', load: () => loadBlend(effect, sourceIndex) });
        } else {
          const normalized = loadBlend(effect, sourceIndex);
          if (normalized) effects.push(normalized);
        }
        continue;
      }
      if (effect.file === waterFlow.file) {
        if (usesLegacyWaterFlowGraph()) {
          addShader(effect, sourceIndex);
          continue;
        }
        appendUserVisibleEffect(effect, sourceIndex, 'Water Flow', effect => {
          const assetCount = manifest.assets.length, payloadCount = payload.length, loaded = [];
          const label = 'Object ' + obj.id + ' effect ' + sourceIndex + ' Water Flow';
          try {
            let source = effect;
            const visibility = effect.visible;
            const bound = visibility && typeof visibility === 'object' &&
              !Array.isArray(visibility) && Object.keys(visibility).length === 2 &&
              Object.hasOwn(visibility, 'user') && typeof visibility.user === 'string' && visibility.user.trim() &&
              Object.hasOwn(visibility, 'value') && typeof visibility.value === 'boolean';
            if (bound) source = { ...effect, visible: savedValue(visibility, io.properties, warn, label) };
            if (!waterFlowGraph && !waterFlowFailure) {
              try { waterFlowGraph = waterFlow.verifyGraph(read); }
              catch (error) { waterFlowFailure = error; }
            }
            if (waterFlowFailure) throw waterFlowFailure;
            const stage = waterFlow.normalize(source, {
              ...waterFlowGraph, properties: io.properties, warn: message => warn(label + ' ' + message),
            });
            if (bound) warn(label + ' uses initial user visibility. Runtime property changes are unsupported.');
            if (!stage) return;
            check(isQuad, 'Water Flow requires an image or composition quad');
            const flow = loadTexture(stage.flowTexture, 'map', obj.image, loaded);
            const phase = loadTexture(stage.phaseTexture, 'map', obj.image, loaded);
            addedTextures.push(...loaded);
            return { ...stage.options, flow: flow.frames[0].asset, timeOffset: phase.frames[0].asset,
              flowUvScale: flow.storageRatio };
          } catch (error) {
            manifest.assets.length = assetCount;
            payload.length = payloadCount;
            for (const key of loaded) textureCache.delete(key);
            const reason = error.omitShake ? 'Water Flow requires a single static data texture per map' : error.message;
            if (!io.partial) throw Error(label + ': ' + reason, { cause: error });
            warn('Unsupported effect omitted: ' + label + ': ' + reason);
          }
        });
        continue;
      }
      if (effect.file === waterRipple.file || effect.file === tint.file) {
        if (sourceShaders && effect.file === waterRipple.file && sourceShaders.matchesReflectionPreview(effect.file)) {
          // The preview uses a separate authored Water Ripple shader graph.
          addShader(effect, sourceIndex);
          continue;
        }
        const isTint = effect.file === tint.file;
        const initial = (!isTint || isQuad) && sourceIndex < effectBindings.effectSlotLimit
          ? effectBindings.initialUserVisibility(effect.visible, io.properties) : undefined;
        const visibility = initial === undefined ? undefined : effect.visible;
        const load = () => {
          if (!isTint) return loadRipple(effect, sourceIndex, visibility, initial === false);
          const normalized = normalizeTint(obj, visibility ? { ...effect, visible: true } : effect,
            sourceIndex, addedTextures, { flatSource });
          if (normalized && visibility) rememberUserVisibility(normalized, sourceIndex, visibility);
          return normalized;
        };
        if (initial === false) {
          deferredHidden.push({ sourceIndex, label: isTint ? 'Tint' : 'Water Ripple', load });
        } else {
          const normalized = load();
          if (normalized) appendEffect(normalized, sourceIndex);
        }
        continue;
      }
      if (gradientColor.isKnown(effect.file)) {
        const startAssets=manifest.assets.length,startPayload=payload.length,loaded=[];
        try {
          let settings;
          const filter=gradientColor.normalize(effect, value=>{settings=value;});
          if(!filter&&!settings)continue;
          if(!gradientGraphs.has(effect.file)){
            try{gradientColor.verifyGraph(read,effect.file);gradientGraphs.set(effect.file,null);}
            catch(error){gradientGraphs.set(effect.file,error);}
          }
          const gradientFailure=gradientGraphs.get(effect.file);
          if(gradientFailure)throw gradientFailure;
          if(filter){
            const {maskTexture,...normalized}=filter;
            normalized.mask=maskTexture===null?-1:loadTexture(maskTexture,'shineMask',obj.image,loaded).frames[0].asset;
            for(const binding of settings?.bindings||[])
              effectBindings.remember(normalized,{objectID:obj.id,sourceIndex,...binding});
            appendEffect(normalized, sourceIndex);addedTextures.push(...loaded);
          }
          if(settings?.savedVisibility!==undefined)warn('Gradient Color object '+obj.id+' effect '+sourceIndex+
            ' uses its saved visibility value. Direct visibility user bindings are unsupported.'+
            (settings.savedVisibility?'':' The saved value hides the effect.'));
        }catch(error){
          manifest.assets.length=startAssets;payload.length=startPayload;loaded.forEach(key=>textureCache.delete(key));
          warn('Unsupported effect omitted: '+effect.file+'; object '+obj.id+' effect '+sourceIndex+': '+error.message);
        }
        continue;
      }
      if (usesLegacyEntryGraph(effect)) {
        addShader(effect, sourceIndex);
        continue;
      }
      if (effect.file === shine.file || effect.file === godRays.file) {
        const importer = effect.file === shine.file ? shine : godRays;
        const name = importer === shine ? 'Shine' : 'God Rays';
        const label = 'Object ' + obj.id + ' effect ' + sourceIndex + ' ' + name;
        const load = effect => {
          const startAssets = manifest.assets.length, startPayload = payload.length, loaded = [];
          try {
            const filter = importer.normalize(effect, obj, { properties: io.properties, warn: message => warn(label + ' ' + message) });
            if (!filter) return;
            check(supportsRayEffects, name + ' requires a planar image quad');
            if (!rayGraphs.has(importer)) {
              let failure;
              try { importer.verifyGraph(read); }
              catch (error) { failure = error; }
              rayGraphs.set(importer, failure);
            }
            const failure = rayGraphs.get(importer);
            if (failure) throw failure;
            const { noiseTexture, maskTexture, ...normalized } = filter;
            normalized.noise = noiseTexture === null ? -1 : loadTexture(noiseTexture,
              noiseTexture === 'util/clouds_256' ? 'shineNoise' : 'shineMap', obj.image, loaded).frames[0].asset;
            normalized.mask = maskTexture === null ? -1 : loadTexture(maskTexture, 'shineMask', obj.image, loaded).frames[0].asset;
            addedTextures.push(...loaded);
            return normalized;
          } catch (error) {
            manifest.assets.length = startAssets;
            payload.length = startPayload;
            for (const key of loaded) textureCache.delete(key);
            warn('Unsupported effect omitted: ' + effect.file + '; object ' + obj.id + ' effect ' + sourceIndex + ': ' + error.message);
          }
        };
        if (importer === godRays) appendUserVisibleEffect(effect, sourceIndex, name, load);
        else {
          const stage = load(effect);
          if (stage) appendEffect(stage, sourceIndex);
        }
        continue;
      }
      if (effect.file === foliageSway.file) {
        if (sourceShaders?.matchesLegacyFoliage(effect.file)) {
          if (legacyFoliagePixels) addShader(effect, sourceIndex);
          else if (effect.visible !== false)
            warn('Unsupported effect omitted: ' + effect.file + '; object ' + obj.id + ' effect ' + sourceIndex +
              ': Legacy Foliage Sway requires a static planar image with one source texel per layer pixel');
          continue;
        }
        appendUserVisibleEffect(effect, sourceIndex, 'Foliage Sway', effect => {
          const startAssets = manifest.assets.length, startPayload = payload.length, loaded = [];
          try {
            const stage = foliageSway.normalize(effect);
            if (!stage) return;
            if (!foliageSwayChecked) {
              foliageSwayChecked = true;
              try { foliageSway.verifyGraph(read); }
              catch (error) { foliageSwayFailure = error; }
            }
            if (foliageSwayFailure) throw foliageSwayFailure;
            const { maskTexture, ...filter } = stage;
            if (maskTexture) {
              const mask = loadTexture(maskTexture, 'staticMask', obj.image, loaded);
              check(!mask.repeat && !mask.nearest, 'Foliage sway mask requires linear clamp sampling');
              filter.mask = mask.frames[0].asset;
              filter.maskUvScale = mask.storageRatio ?? [1, 1];
            }
            filter.noise = loadTexture(foliageSway.noiseTexture, 'noise', obj.image, loaded).frames[0].asset;
            addedTextures.push(...loaded);
            return filter;
          } catch (error) {
            manifest.assets.length = startAssets;
            payload.length = startPayload;
            for (const key of loaded) textureCache.delete(key);
            warn('Unsupported effect omitted: ' + effect.file + '; object ' + obj.id + ' effect ' + sourceIndex + ': ' + error.message);
          }
        });
        continue;
      }
      if (effect.file === localContrast.file) {
        try {
          if (!localContrastChecked) {
            localContrastChecked = true;
            try { localContrast.verifyGraph(read); }
            catch (error) { localContrastFailure = error; }
          }
          if (localContrastFailure) throw localContrastFailure;
          const label = 'Object ' + obj.id + ' effect ' + sourceIndex + ' Local Contrast';
          const filter = localContrast.normalize(effect, {
            properties: io.properties, warn: message => warn(label + ' ' + message),
          });
          if (filter) {
            appendEffect(filter, sourceIndex);
            warn('Object ' + obj.id + ' effect ' + sourceIndex + ': local contrast uses layer-local quarter-size RGBA8 and clamp sampling.');
          }
        } catch (error) {
          warn('Unsupported effect omitted: ' + effect.file + '; object ' + obj.id + ' effect ' + sourceIndex + ': ' + error.message);
        }
        continue;
      }
      // Keep this before visibility coercion and cross-stage constant merging.
      // A known built-in is reconstructed under explicit sampling assumptions.
      if (effect.file === 'effects/blurprecise/effect.json') {
        if (!preciseBlurAttempted) {
          preciseBlurAttempted = true;
          try { preciseBlurDefinition = preciseBlur.loadKnownPreciseBlur({read, safeName}); }
          catch (error) { preciseBlurFailure = error instanceof Error ? error.message : 'invalid known definition'; }
        }
        if (!preciseBlurDefinition) {
          if (sourceShaders) {
            addShader(effect, sourceIndex);
            continue;
          }
          warn('Unsupported effect omitted: ' + effect.file + '; object ' + obj.id + ' effect ' + sourceIndex + ': ' + preciseBlurFailure);
          continue;
        }
        const result = preciseBlur.normalizePreciseBlur(effect, preciseBlurDefinition,
          { objectID: obj.id, sourceIndex, properties: io.properties });
        if (result.kind === 'accepted') {
          for (const message of result.warnings) warn(message);
          appendEffect(result.effect, sourceIndex);
          manifest.version = Math.max(manifest.version, result.minimumVersion);
        } else if (result.kind === 'unsupported') warn('Unsupported effect omitted: ' + effect.file + '; ' + result.reason);
        continue;
      }
      if (effect.file === blur.file) {
        const label = 'Object ' + obj.id + ' effect ' + sourceIndex + ' Blur';
        if (sourceShaders && legacyBlur === undefined) {
          try { legacyBlur = blur.usesLegacyDefinition(read); }
          catch { legacyBlur = false; } // Keep native graph diagnostics for unreadable definitions.
        }
        if (legacyBlur) {
          if (!isQuad || !obj.image || composition.isKnown(obj.image) || value(obj.copybackground, false) ||
              obj.effects.length !== 1 || baseEffect) {
            warn('Unsupported effect omitted: ' + label + ': legacy Blur requires a sole effect on an image quad');
            continue;
          }
          const textures = effect.passes?.[3]?.textures;
          const ownTarget = '_rt_imageLayerComposite_' + obj.id + '_a';
          const redundant = Number.isSafeInteger(obj.id) && obj.id >= 0 &&
            sourceIndex === 0 && Array.isArray(textures) && textures[2] === ownTarget;
          const passes = redundant ? effect.passes.map((pass, index) => index !== 3 ? pass :
            { ...pass, textures: textures.map((texture, slot) => slot === 2 ? null : texture) }) : effect.passes;
          addShader({ ...effect, passes }, sourceIndex);
          continue;
        }
        const initial = isQuad && sourceIndex < effectBindings.effectSlotLimit
          ? effectBindings.initialUserVisibility(effect.visible, io.properties) : undefined;
        const load = () => {
          const assetCount = manifest.assets.length, payloadCount = payload.length, loaded = [];
          try {
            const filter = blur.normalize(initial === undefined ? effect : { ...effect, visible: true }, {
              objectID: sourceIndex === 0 ? obj.id : undefined,
              properties: io.properties, warn: message => warn(label + ' ' + message),
            });
            if (!filter) return;
            check(isQuad, 'Blur requires an image or composition quad');
            if (!blurChecked) {
              blurChecked = true;
              try { blur.verifyGraph(read); }
              catch (error) { blurFailure = error; }
            }
            if (blurFailure) throw blurFailure;
            const { maskTexture, ...normalized } = filter;
            const mask = maskTexture === null ? null : loadTexture(maskTexture, 'staticMask', obj.image, loaded);
            const stage = { ...normalized, mask: mask ? mask.frames[0].asset : -1,
              maskUvScale: mask?.storageRatio ?? [1, 1] };
            if (initial !== undefined) rememberUserVisibility(stage, sourceIndex, effect.visible);
            addedTextures.push(...loaded);
            warn(label + ' uses quarter-size RGBA8 intermediates and linear clamp sampling.');
            return stage;
          } catch (error) {
            manifest.assets.length = assetCount;
            payload.length = payloadCount;
            loaded.forEach(key => textureCache.delete(key));
            warn('Unsupported effect omitted: ' + label + ': ' + error.message);
          }
        };
        if (initial === false) deferredHidden.push({ sourceIndex, label: 'Blur', load });
        else {
          const normalized = load();
          if (normalized) appendEffect(normalized, sourceIndex);
        }
        continue;
      }
      if (effect.file === 'effects/pulse/effect.json') {
        const passes = effect.passes ?? [];
        const label = 'Object ' + obj.id + ' effect ' + sourceIndex + ' Pulse';
        if (!Array.isArray(passes) || passes.some(pass => !pass || typeof pass !== 'object' || Array.isArray(pass))) {
          if (value(effect.visible, true)) warn('Unsupported effect omitted: ' + label + ': invalid material overrides.');
          continue;
        }
        // The named Pulse stage only animates RGB. Preserve alpha using the authored shader.
        if (passes.some(pass => Number(value(pass.combos?.PULSEALPHA, 0)) !== 0)) {
          if (sourceShaders) addShader(effect, sourceIndex);
          else if (value(effect.visible, true)) warn('Unsupported effect omitted: ' + label + ' alpha requires --source-shaders.');
          continue;
        }
      }
      if (sourceShaders && effect.file === 'effects/shake/effect.json' &&
          Array.isArray(effect.passes) && effect.passes.length === 1) {
        const pass = effect.passes[0];
        const constants = pass?.constantshadervalues ?? {};
        const rawMode = pass?.combos?.AUDIOPROCESSING ?? constants.audio_response ?? constants.ui_editor_properties_audio_response;
        const modeWarnings = [];
        const savedMode = savedValue(rawMode, io.properties, message => modeWarnings.push(message), 'Shake audio mode');
        const mode = typeof savedMode === 'string' && /^[123]$/.test(savedMode.trim()) ? Number(savedMode) : savedMode;
        if ([1, 2, 3].includes(mode)) {
          const { audio_response, ui_editor_properties_audio_response, ...uniforms } = constants;
          modeWarnings.forEach(warn);
          addShader({ ...effect, passes: [{ ...pass, combos: { ...pass.combos, AUDIOPROCESSING: mode },
            constantshadervalues: uniforms }] }, sourceIndex);
          continue;
        }
      }
      if (sourceShaders && !['effects/shake/effect.json', 'effects/waterwaves/effect.json', 'effects/opacity/effect.json',
        'effects/spin/effect.json', 'effects/pulse/effect.json'].includes(effect.file)) {
        addShader(effect, sourceIndex);
        continue;
      }
      if (sourceShaders && effect.file === 'effects/waterwaves/effect.json' && isQuad &&
          value(obj.copybackground, false) === false && !composition.isKnown(obj.image) &&
          usesPlanarProjection(ids.get(obj.id)) && sourceShaders.scalarWaterwavesMaterial(effect.file) === 'perspective' &&
          addShader(effect, sourceIndex, true)) continue;
      if (!value(effect.visible, true)) continue;
      const constants = constantsFor(effect);
      if (effect.file === 'effects/shake/effect.json') {
        const passes = effect.passes || [], pass = passes[0] || {}, combos = pass.combos || {};
        const setting = name => constants[name] ?? constants['ui_editor_properties_' + name];
        const option = (raw, choices) => {
          const unwrapped = value(raw, undefined);
          return (typeof unwrapped === 'number' || (typeof unwrapped === 'string' && unwrapped.trim() !== '')) &&
            choices.includes(Number(unwrapped)) ? Number(unwrapped) : undefined;
        };
        const known = ['MASK', 'TIMEOFFSET', 'NOISE', 'DIRECTION', 'AUDIOPROCESSING'];
        const noise = combos.NOISE ?? setting('noise'), direction = combos.DIRECTION ?? setting('direction');
        const audio = combos.AUDIOPROCESSING ?? setting('audio_response');
        if (passes.length > 1 || (pass.textures?.[0] != null && pass.textures[0] !== '') ||
          Object.entries(combos).some(([key, enabled]) => key !== 'VERSION' &&
            (known.includes(key) ? option(enabled, key === 'DIRECTION' ? [0, 1, 2] : key === 'AUDIOPROCESSING' ? [0] : [0, 1]) === undefined : option(enabled, [0]) === undefined)) ||
          (noise !== undefined && option(noise, [0, 1]) === undefined) ||
          (direction !== undefined && option(direction, [0, 1, 2]) === undefined) ||
          (audio !== undefined && option(audio, [0]) === undefined)) {
          warn('Unsupported shake audio, source override, flags, branches or multiple passes; effect omitted.');
          continue;
        }
        const enabled = (branch, slot) => {
          if (combos[branch] !== undefined) return option(combos[branch], [0, 1]) === 1;
          const entry = pass.textures?.[slot], assigned = typeof entry === 'string' ? entry : entry?.name;
          const inferred = typeof assigned === 'string' && assigned.length > 0;
          if (inferred && !warnedShakeInference.has(branch)) {
            warn('Shake ' + branch + ' inferred from assigned texture; native parity is unverified.');
            warnedShakeInference.add(branch);
          }
          return inferred;
        };
        const absent = entry => entry == null || entry === '' || (typeof entry === 'object' && entry.name === '');
        const normalized = { type: 'shake', speed: number(setting('speed'), 1), strength: number(setting('strength'), .1),
          friction: vector(setting('friction'), [1, 1]), bounds: vector(setting('bounds'), [0, 1]),
          noise: noise === undefined ? false : option(noise, [0, 1]) === 1,
          direction: direction === undefined ? 0 : option(direction, [0, 1, 2]), flowUvScale: [1, 1], maskUvScale: [1, 1] };
        const gap = Math.abs(normalized.bounds[1] - normalized.bounds[0]);
        check(normalized.friction.length === 2 && normalized.friction.every(n => n >= 0 && n <= 16) &&
          normalized.bounds.length === 2 && gap > 0 && 1 / gap <= 1e18 &&
          [normalized.speed, normalized.strength, ...normalized.bounds].every(n => Math.abs(n) <= 1e9),
        'Shake parameters exceed the supported finite ranges');
        const dynamic = raw => raw && typeof raw === 'object' && (raw.script || raw.user || raw.animation);
        const strength = setting('strength');
        const strengthTimeline = strength && typeof strength === 'object' && strength.animation &&
          !strength.script && strength.user == null;
        if (Object.values(constants).some(raw => dynamic(raw) && (!strengthTimeline || raw !== strength)) ||
            Object.values(combos).some(dynamic) || dynamic(effect.visible))
          warn('Shake effect property scripts, user bindings and curves retain their initial values.');
        const checkpoint = [manifest.assets.length, payload.length, addedTextures.length];
        try {
          const entry = pass.textures?.[1];
          const flow = loadTexture(absent(entry) ? 'util/noflow' : entry, 'map', obj.image, addedTextures);
          normalized.flow = flow.frames[0].asset;
          normalized.flowUvScale = flow.storageRatio || [1, 1];
          if (enabled('TIMEOFFSET', 2)) {
            const entry = pass.textures?.[2];
            const phase = loadTexture(absent(entry) ? 'util/black' : entry, 'map', obj.image, addedTextures);
            normalized.timeOffset = phase.frames[0].asset;
          }
          if (enabled('MASK', 3)) {
            const mask = loadTexture(pass.textures?.[3], 'map', obj.image, addedTextures);
            normalized.mask = mask.frames[0].asset;
            normalized.maskUvScale = mask.storageRatio || [1, 1];
          }
          if (strengthTimeline) effectBindings.remember(normalized, { objectID: obj.id, sourceIndex,
            key: 'strength', property: 'shakeStrength', setting: strength });
          appendEffect(normalized, sourceIndex);
        } catch (error) {
          if (!error.omitShake) throw error;
          manifest.assets.length = checkpoint[0]; payload.length = checkpoint[1];
          for (const key of addedTextures.splice(checkpoint[2])) textureCache.delete(key);
          warn(error.message + '; effect omitted.');
        }
        continue;
      }
      if (effect.file === 'effects/waterwaves/effect.json') {
        const passes = effect.passes || [], pass = passes[0] || {}, combos = pass.combos || {};
        const setting = (...names) => [...names, ...names.map(name => 'ui_editor_properties_' + name)]
          .map(name => constants[name]).find(item => item !== undefined);
        const flag = raw => {
          const unwrapped = value(raw, undefined);
          return (typeof unwrapped === 'number' || typeof unwrapped === 'string') &&
            unwrapped !== '' && [0, 1].includes(Number(unwrapped)) ? Number(unwrapped) : undefined;
        };
        const known = ['MASK', 'TIMEOFFSET', 'DUALWAVES', 'PERSPECTIVE'];
        const dual = combos.DUALWAVES ?? setting('dual_waves', 'dualwaves');
        if (passes.length > 1 || (pass.textures?.[0] != null && pass.textures[0] !== '') ||
          Object.entries(combos).some(([key, enabled]) => key !== 'VERSION' &&
            (known.includes(key) ? flag(enabled) === undefined : flag(enabled) !== 0)) ||
          (dual !== undefined && flag(dual) === undefined)) {
          warn('Unsupported waterwaves source override, flags, branches or multiple passes; effect omitted.');
          continue;
        }
        const perspectiveKeys = ['perspective', 'ui_editor_properties_perspective'];
        const authoredKeys = perspectiveKeys.filter(key => constants[key] !== undefined);
        const declaredScalar = authoredKeys.length ? shaderImporter.scalarWaterwavesMaterial(effect.file) : undefined;
        // Old packages without shader metadata can use either alias as a 0/1 homography flag.
        // A nonbinary value identifies the scalar, and an explicit combo supplies its own flag.
        const scalarKey = authoredKeys.includes(declaredScalar) ? declaredScalar : authoredKeys.find(key =>
          flag(constants[key]) === undefined || (key === 'perspective' && combos.PERSPECTIVE !== undefined));
        const legacyKey = authoredKeys.find(key => key !== scalarKey);
        const perspective = combos.PERSPECTIVE ?? constants[legacyKey];
        const rawAmount = scalarKey === undefined ? 0 : value(constants[scalarKey], undefined);
        const perspectiveAmount = typeof rawAmount === 'number' || (typeof rawAmount === 'string' && rawAmount.trim())
          ? Number(rawAmount) : NaN;
        if ((perspective !== undefined && flag(perspective) === undefined) ||
            !Number.isFinite(perspectiveAmount) || Math.abs(perspectiveAmount) > 1e9) {
          warn('Unsupported waterwaves perspective settings; effect omitted.');
          continue;
        }
        const enabled = (branch, slot) => {
          if (combos[branch] !== undefined) return flag(combos[branch]) === 1;
          const entry = pass.textures?.[slot], assigned = typeof entry === 'string' ? entry : entry?.name;
          const inferred = typeof assigned === 'string' && assigned.length > 0;
          if (inferred && !warnedWaterwavesInference.has(branch)) {
            warn('Waterwaves ' + branch + ' inferred from assigned texture; native parity is unverified.');
            warnedWaterwavesInference.add(branch);
          }
          return inferred;
        };
        const masked = enabled('MASK', 1), timeOffset = enabled('TIMEOFFSET', 2);
        const normalized = { type: 'waterwaves' };
        for (const [name, fallback] of Object.entries({ speed: 5, scale: 200, exponent: 1, strength: .1,
          direction: 0, speed2: 3, scale2: 66, offset2: 0, exponent2: 1, direction2: 0 }))
          normalized[name] = number(setting(name), fallback);
        normalized.dualWaves = dual === undefined ? false : flag(dual) === 1;
        normalized.perspective = perspective === undefined ? false : flag(perspective) === 1;
        if (perspectiveAmount !== 0) normalized.perspectiveAmount = perspectiveAmount;
        normalized.points = [[0, 0], [1, 0], [1, 1], [0, 1]].map((fallback, i) =>
          vector(setting('point' + i), fallback));
        normalized.timeOffsetUvScale = [1, 1];
        const dynamic = raw => raw && typeof raw === 'object' && (raw.script || raw.user || raw.animation);
        if (Object.values(constants).some(dynamic) || dynamic(effect.visible))
          warn('Waterwaves effect property scripts, user bindings and curves retain their initial values.');
        const checkpoint = [manifest.assets.length, payload.length, addedTextures.length];
        try {
          let mask;
          if (masked) {
            mask = loadTexture(pass.textures?.[1], 'data', obj.image, addedTextures);
            if (timeOffset && mask.animated)
              throw Object.assign(Error('Animated waterwaves masks with TIMEOFFSET are unsupported'), { omitWaterwaves: true });
            normalized.mask = mask.frames[0].asset;
            if (mask.animated) { normalized.maskFrames = mask.frames; normalized.maskAnimationRate = 1; }
          }
          if (timeOffset) {
            const entry = pass.textures?.[2];
            const absent = entry == null || entry === '' || (typeof entry === 'object' && entry.name === '');
            const phase = loadTexture(absent ? 'util/black' : entry, 'phase', obj.image, addedTextures);
            normalized.timeOffset = phase.frames[0].asset;
            normalized.timeOffsetUvScale = (masked ? mask.storageRatio : phase.storageRatio) || [1, 1];
          }
          appendEffect(normalized, sourceIndex);
          if (normalized.perspectiveAmount !== undefined) manifest.version = Math.max(manifest.version, 109);
        } catch (error) {
          if (!error.omitWaterwaves) throw error;
          manifest.assets.length = checkpoint[0]; payload.length = checkpoint[1];
          for (const key of addedTextures.splice(checkpoint[2])) textureCache.delete(key);
          warn(error.message + '; effect omitted.');
        }
        continue;
      }
      const vendoredOpacity = !sourceShaders && opacityAlias.isKnown(effect.file);
      if (effect.file === 'effects/opacity/effect.json' || vendoredOpacity) {
        const passes = effect.passes || [], pass = passes[0] || {};
        if (passes.length > 1 || (pass.textures?.[0] != null && pass.textures[0] !== '') ||
          Object.entries(pass.combos || {}).some(([key, enabled]) =>
          key !== 'VERSION' && key !== 'MASK' && number(enabled, 0) !== 0) ||
          (pass.combos?.MASK !== undefined && ![0, 1].includes(number(pass.combos.MASK, 0)))) {
          warn('Unsupported opacity source override, branches or multiple passes; effect omitted.');
          continue;
        }
        const entry = pass.textures?.[1];
        const assigned = typeof entry === 'string' ? entry : entry?.name;
        let alwaysMasked = false;
        if (vendoredOpacity) {
          try {
            check(Array.isArray(passes) && passes.length <= 1 &&
              Object.keys(pass).every(key => ['id', 'name', 'textures', 'combos', 'constantshadervalues'].includes(key)) &&
              (pass.textures === undefined || (Array.isArray(pass.textures) && pass.textures.length <= 2)) &&
              Object.keys(pass.combos || {}).every(key => key === 'MASK') &&
              Object.keys(pass.constantshadervalues || {}).every(key => key === 'alpha' || key === 'ui_editor_properties_alpha'),
            'Unsupported vendored Opacity overrides');
            if (!opacityAliasGraphs.has(effect.file)) {
              try { opacityAliasGraphs.set(effect.file, opacityAlias.verifyGraph(read, effect.file)); }
              catch (error) { opacityAliasGraphs.set(effect.file, error); }
            }
            const profile = opacityAliasGraphs.get(effect.file);
            if (profile instanceof Error) throw profile;
            alwaysMasked = profile.requiresExplicitMask;
            check(!alwaysMasked || (typeof assigned === 'string' && assigned.length > 0 && pass.combos?.MASK === undefined),
              'Legacy vendored Opacity requires an explicit mask and no MASK override');
          } catch (error) {
            const message = 'Object ' + obj.id + ' effect ' + sourceIndex + ' ' + effect.file + ': ' + error.message;
            if (!io.partial) throw Error(message, { cause: error });
            warn('Unsupported effect omitted: ' + message);
            continue;
          }
        }
        // The opacity shader texture metadata associates slot 1 with combo MASK.
        const inferred = pass.combos?.MASK === undefined && typeof assigned === 'string' && assigned.length > 0;
        const masked = alwaysMasked || (pass.combos?.MASK === undefined ? inferred : number(pass.combos.MASK, 0) === 1);
        if (inferred && !alwaysMasked && !warnedInferredMask) {
          warn('Opacity MASK inferred from assigned texture; native parity is unverified.');
          warnedInferredMask = true;
        }
        const normalized = { type: 'opacity', alpha: number(constants.alpha ?? constants.ui_editor_properties_alpha, 1) };
        const dynamic = setting => setting && typeof setting === 'object' &&
          (setting.script || setting.user || setting.animation);
        const key = constants.alpha !== undefined ? 'alpha' : 'ui_editor_properties_alpha';
        const rawAlpha = constants[key];
        const boundAlpha = rawAlpha && typeof rawAlpha === 'object' && !Array.isArray(rawAlpha) &&
          ((typeof rawAlpha.script === 'string' && rawAlpha.script.trim()) ||
           (Object.hasOwn(rawAlpha, 'user') && rawAlpha.user !== undefined && rawAlpha.user !== null));
        const mappedAlpha = !masked && boundAlpha && (effect.visible === undefined || effect.visible === true) &&
          (rawAlpha.animation === undefined || rawAlpha.animation === null);
        if ((!mappedAlpha && (dynamic(constants.alpha) || dynamic(constants.ui_editor_properties_alpha))) || dynamic(effect.visible))
          warn('Opacity effect property scripts, user bindings and curves retain their initial values.');
        if (masked) {
          const mask = loadTexture(entry, 'data', obj.image, addedTextures);
          normalized.mask = mask.frames[0].asset;
          if (mask.animated) { normalized.maskFrames = mask.frames; normalized.maskAnimationRate = 1; }
        }
        if (mappedAlpha) effectBindings.remember(normalized, { objectID: obj.id, sourceIndex, key, property: 'alpha', setting: rawAlpha });
        appendEffect(normalized, sourceIndex);
        continue;
      }
      if ((effect.passes || []).some(p => Object.entries(p.combos || {}).some(([key, enabled]) => key !== 'VERSION' && number(enabled, 0) !== 0)))
        warn('Audio, mask and other nondefault effect branches are not evaluated; named effects use the supported color/UV subset.');
      const normalized = normalizeSimpleEffect(effect, constants);
      if (normalized) appendEffect(normalized, sourceIndex);
      else warn('Unsupported effect omitted: ' + effect.file);
    }
    const explicitSceneRead = Boolean(ordinaryCopy) && effects.some(readsScene);
    if (ordinaryCopy && value(obj.copybackground, false) && !ordinaryCopy.enabled && !explicitSceneRead)
      warn('Object ' + obj.id + ': copybackground requires a static boolean and a planar static image with source-over or copy blending.');
    // Local stages start from the projected layer capture. Explicit graph
    // inputs and ray effects can still read the untouched earlier scene.
    let inserted = 0;
    for (const { effect, sourceIndex, position } of deferredLocalShaders) {
      const count = effects.length;
      if (addSourceShader(effect, sourceIndex, obj, addedTextures, isQuad, appendEffect, layerCaptures, false, true) &&
          effects.length > count) {
        effects.splice(position + inserted++, 0, effects.pop());
      }
    }
    if (explicitSceneRead) {
      ordinaryCopy.enabled = inserted > 0;
      if (ordinaryCopy.enabled) manifest.version = Math.max(manifest.version, 99);
    }
    const active = effects.filter(effect => !identityPulse(effect));
    if (active.length !== effects.length) warn('Identity white color-pulse passes were elided during conversion.');
    check(active.length <= maxLayerEffects, 'More than ' + maxLayerEffects + ' active image effects require a larger rendering backend');
    // Retain bound initially hidden passes only after active passes have their slots.
    for (const { sourceIndex, label, load } of deferredHidden) {
      if (active.length === maxLayerEffects) {
        const hidden = label === 'Blend' ? 'saved-hidden' : 'initially hidden';
        warn('Object ' + obj.id + ' effect ' + sourceIndex + ' ' + label + ': ' + hidden +
          ' effect omitted at the ' + maxLayerEffects + '-effect limit.');
        continue;
      }
      const normalized = load();
      if (!normalized) continue;
      const next = active.findIndex(stage => effectBindings.lookupSourceIndex(stage) > sourceIndex);
      if (next === -1) active.push(normalized);
      else active.splice(next, 0, normalized);
    }
    if (flatSource === 'generated')
      check(effects.length || active.length || obj.effects.every(effect => value(effect.visible, true) === false),
        'Flat solid: no local effects could be imported');
    // Probe disabled stock passes after active layer and capture admission, and only
    // when the scene has scripts that could turn them on.
    effectBindings.rememberHiddenEffects(active, layer => {
      if (!isQuad || (ordinaryCopy?.enabled && (layer.shaderCapture !== undefined ||
          active.some(effect => effect.type === 'sourceshader' || effect.type === 'shadergraph')))) return [];
      const hidden = [];
      for (let sourceIndex = 0; sourceIndex < Math.min(obj.effects?.length ?? 0, effectBindings.effectSlotLimit) &&
           active.length + hidden.length < maxLayerEffects; sourceIndex++) {
        const effect = obj.effects[sourceIndex];
        if (effect.visible !== false) continue;
        let normalized;
        if (effect.file === tint.file) {
          normalized = normalizeTint(obj, { ...effect, visible: true }, sourceIndex, addedTextures, { disabledProbe: true, flatSource });
        } else if (!ordinaryCopy?.enabled && (effect.file === 'effects/spin/effect.json' ||
            effect.file === 'effects/pulse/effect.json')) {
          try {
            if ((effect.passes || []).some(pass =>
              Object.entries(pass.combos || {}).some(([key, enabled]) => key !== 'VERSION' && number(enabled, 0) !== 0)))
              continue;
            normalized = normalizeSimpleEffect(effect, constantsFor(effect));
            if (normalized && !validHiddenSimpleEffect(normalized)) normalized = undefined;
          } catch { /* An invalid disabled effect remains omitted. */ }
        }
        if (normalized) {
          effectBindings.rememberSourceIndex(normalized, sourceIndex);
          hidden.push(normalized);
        }
      }
      if (hidden.length && ordinaryCopy?.enabled) layer.copyBackground = true;
      if (hidden.length && layer.font !== undefined) manifest.version = Math.max(manifest.version, TEXT_EFFECTS_VERSION);
      return hidden;
    });
    return active;
  }
  const textImporter = createTextImporter(manifest, io, objects, parents, scene.camera, maxSceneLayers);
  const flatImporter = createFlatSolidImporter(manifest, io, objects, parents, scene.camera, maxSceneLayers, imageAlignment);
  const effectVersions = new Map([
    ['opacity', 6], ['waterwaves', 7], ['shake', 8], ['localcontrast', 16], ['foliagesway', 17],
    ['shine', 18], ['waterflow', 26], ['waterripple', 27], ['tint', 28], ['textureblend', 29],
    ['godrays', 30], ['blur', 31], ['sourceshader', 32], ['shadergraph', 33],
  ]);
  function recordEffectVersions(layer) {
    for (const effect of layer.effects) {
      const version = effect.type === 'foliagesway' && effect.mask !== undefined ? 133
        : effect.type === 'waterripple' && layer.puppet !== undefined ? puppetWaterRippleVersion
        : effect.type === 'gradientcolor' ? (effect.blendMode === undefined ? 20 : 21) : effectVersions.get(effect.type);
      if (version !== undefined) manifest.version = Math.max(manifest.version, version);
    }
  }
  // Reserve every possible ordinary image/text layer before any sprite commit.
  // Future omitted images cannot accidentally donate capacity to earlier emitters.
  const ordinaryReserve = objects.filter(obj => typeof obj.image === 'string' || Object.hasOwn(obj, 'text')).length;
  let particleCount = 0, particleReserve = 0, followReplay = 0, ropePoints = 0, poolPlayback = 0;
  let hasAnalyticalEmission = false;
  let hasLargeTrailEmission = false;
  let largeAudioReserve = 0;
  let motionTicks = { legacy: 0, dense: 0, restricted: 0, unspacedRestricted: 0, largeVortex: 0 };
  let requiresSpacedTurbulence = false;
  let requiresTimedSpacedTurbulence = false;
  const particleDefinitions = new Map();
  function usesPoolPlayback(emitter) {
    // Normalization emits poolLimit only when the scheduled births would exceed the pool.
    return emitter.periodUs > 0 && (emitter.poolLimit ?? 0) > 0 && emitter.lifetimeUs[0] !== emitter.lifetimeUs[1];
  }
  function setSpriteFrames(recipe, texture) {
    if (!texture.animated) return;
    const frames = { mode: recipe.animationMode, assets: texture.frames.map(frame => frame.asset) };
    if (texture.particleSheet) {
      frames.sheet = texture.particleSheet;
      manifest.version = Math.max(manifest.version, fullParticleSheetVersion);
    } else frames.border = 1;
    if (recipe.noFrameBlending && frames.mode === 'sequence') frames.blendFrames = false;
    if (recipe.sequenceMultiplier !== undefined) frames.sequenceMultiplier = recipe.sequenceMultiplier;
    recipe.emitter.spriteFrames = frames;
  }
  function sizeSpriteToTexture(emitter, texture) {
    const aspect = texture.height / texture.width;
    const maxSizeScale = spriteRecipe.maximumSizeScale(emitter);
    emitter.size = emitter.size.map(([width, height]) => {
      const sizedHeight = height * aspect;
      check(sizedHeight >= 0.000001 && sizedHeight <= 4096 && sizedHeight * maxSizeScale <= 4096,
        'Sprite texture aspect exceeds size limits');
      return [width, sizedHeight];
    });
  }
  const isParticleTiming = key => key === 'rate' || key === 'lifetime';
  function particleCapacity(candidate) {
    const children = candidate.children ?? [];
    const reserve = particleReserve + candidate.reserve + children.reduce((sum, child) => sum + child.reserve, 0);
    const audioReserve = largeAudioReserve + (candidate.particleAudio && candidate.analyticalEmission ? candidate.reserve : 0);
    const largeTrail = candidate.largeTrailEmission || hasLargeTrailEmission;
    const ordinaryLimit = candidate.analyticalEmission || hasAnalyticalEmission ? maxAnalyticalSceneParticles : maxSceneParticles;
    check(particleCount < maxParticleRoots && reserve <= maxLargeTrailSceneParticles &&
      (largeTrail || reserve - audioReserve <= ordinaryLimit), 'Particle emitter/candidate budget exceeded');
    const playback = poolPlayback + Number(usesPoolPlayback(candidate.emitter)) +
      children.filter(child => child.mode === 'static' && usesPoolPlayback(child.emitter)).length;
    check(playback <= particlePoolPlaybackLimit, 'Particle pool playback budget exceeded');
    return { reserve, playback, audioReserve };
  }
  function keepInitialParticleControl(control, label, ceiling) {
    const range = ' outside the live multiplier range [0, ' + ceiling + ']';
    check(!control.script || io.partial, label + range + ' needs --partial');
    warn(label + range + '. Importing its initial value only.');
  }
  function particleControl(key, raw, definition, label) {
    if ((key !== 'size' && key !== 'colorn' && !isParticleTiming(key)) || definition.legacyPalette ||
        (key === 'rate' && definition.rate === 0) ||
        (key === 'size' && definition.childrenOnly) || Object.hasOwn(raw, 'animation')) return;
    let script;
    if (Object.hasOwn(raw, 'script')) {
      try {
        check(typeof raw.script === 'string' && raw.script.trim(), 'expected SceneScript source');
        const source = resolveSource(raw.script, { read, safeName }, sceneScriptSourceCache);
        requirePropertyCallback(source, false, false, true);
        script = { source, overrides: raw.scriptproperties ?? {} };
      } catch (error) {
        if (io.partial) warn(label + ': ' + error.message);
        return;
      }
    }
    const declaration = Object.hasOwn(io.properties ?? {}, raw.user) ? io.properties[raw.user] : undefined;
    const user = declaration?.type === (key === 'colorn' ? 'color' : 'slider') ? raw.user : undefined;
    if (script || user) return { property: key, script, user };
  }
  const sceneScriptSourceCache = io.sceneScriptSourceCache ?? new Map();
  for (const node of order) {
    const obj = objects[node];
    if (io.particleSprites === true && Object.hasOwn(obj, 'particle') && obj.particle !== null) {
      const assetCount = manifest.assets.length, payloadCount = payload.length, layerCount = manifest.scene.layers.length,
        versionBefore = manifest.version, addedTextures = [];
      try {
        const particleFile = safeName(obj.particle);
        let source = particleDefinitions.get(particleFile);
        if (!source) {
          // Preserve the already verified mapping for the original light-shaft bytes.
          if (particleFile === particleSprite.FILE) {
            try { source = { pinned: true, definition: particleSprite.loadKnownLightShaft({ read, safeName }) }; }
            catch { /* A different version can still satisfy the structural importer. */ }
          }
          source ||= { pinned: false, definition: spriteRecipe.loadSpriteRecipe({
            read, safeName, properties: io.properties
          }, particleFile) };
          particleDefinitions.set(particleFile, source);
        }
        // Camera depth is already normalized by the scene's node conversion.
        const { parallaxDepth, ...particleObject } = obj;
        particleObject.particle = particleFile;
        const visibility = obj.visible;
        let initialVisibility;
        if (visibility && typeof visibility === 'object' && !Array.isArray(visibility) &&
            typeof visibility.value === 'boolean' && visibility.animation == null &&
            Object.keys(visibility).every(key => ['value', 'user', 'script', 'scriptproperties', 'animation'].includes(key)) &&
            (visibility.script == null ? visibility.scriptproperties == null : effectBindings.shaderScript(visibility))) {
          initialVisibility = visibility.value;
          if (visibility.user != null) {
            const setting = { user: visibility.user, value: visibility.value };
            initialVisibility = typeof setting.user === 'string' && setting.user.trim()
              ? savedValue(setting, io.properties, warn, 'Particle ' + obj.id + ' visibility')
              : effectBindings.initialUserVisibility(setting, io.properties);
            check(typeof initialVisibility === 'boolean', 'Particle visibility setting must resolve to a boolean');
          }
          // Keep the emitter available while the scene node controls visibility.
          particleObject.visible = true;
        }
        const overrides = particleObject.instanceoverride;
        const controls = [];
        if (!source.pinned && overrides && typeof overrides === 'object' && !Array.isArray(overrides)) {
          particleObject.instanceoverride = { ...overrides };
          for (const key of ['alpha', 'colorn', 'count', 'rate', 'size', 'lifetime', 'speed']) {
            const raw = overrides[key];
            if (!raw || typeof raw !== 'object' || Array.isArray(raw)) continue;
            const label = 'Particle ' + obj.id + ' instanceoverride ' + key;
            const hasUser = Object.hasOwn(raw, 'user');
            const hasScript = Object.hasOwn(raw, 'script');
            const hasAnimation = Object.hasOwn(raw, 'animation');
            const dynamic = hasScript || hasAnimation;
            check((hasUser || dynamic) && (!hasUser || (typeof raw.user === 'string' && raw.user.trim())) &&
              Object.keys(raw).every(name => ['value', 'user', 'script', 'animation', 'scriptproperties'].includes(name)) &&
              (!Object.hasOwn(raw, 'scriptproperties') || hasScript), 'Unsupported ' + label + ' setting');
            let control = particleControl(key, raw, source.definition, label);
            check(!dynamic || control?.script || io.partial, label + ' needs --partial to retain an initial value from its script or timeline');
            const resolved = savedValue(raw, io.properties, warn, label, Boolean(control?.script));
            check(resolved !== undefined, label + ' has no initial value');
            const timing = isParticleTiming(key);
            const ceiling = key === 'rate' ? 2 : 1;
            if (control && timing && (!Number.isFinite(resolved) || resolved < 0 || resolved > ceiling)) {
              keepInitialParticleControl(control, label, ceiling);
              control = undefined;
            }
            if (control) {
              control.initial = timing ? resolved :
                key === 'size' ? spriteRecipe.instanceSize(resolved) : spriteRecipe.instanceColor(resolved);
              if (control.user) control.setting = { user: control.user, value: control.initial };
              controls.push(control);
            }
            particleObject.instanceoverride[key] = control && (timing || (key === 'size' && control.initial === 0))
              ? 1 : resolved;
          }
        }
        const normalizeRecipe = (rateCeiling = 1) => source.pinned
          ? particleSprite.normalizeParticle(particleObject, source.definition)
          : spriteRecipe.normalizeSpriteRecipe(particleObject, source.definition, true, perspectiveCamera, rateCeiling);
        let candidate;
        let rateCeiling = 1;
        const rateIndex = controls.findIndex(control => control.property === 'rate');
        if (rateIndex !== -1) {
          // Dry-run the fastest schedule before using it for the scene's reservation.
          try {
            const fastest = normalizeRecipe(2);
            particleCapacity(fastest);
            if (fastest.emitter.trail) {
              const ticks = spriteRecipe.motionTickBounds(fastest, false, false, true);
              const aggregate = motionTicks.dense + ticks.dense;
              check(ticks.restricted <= spriteRecipe.maxTurbulenceTicks &&
                ticks.dense <= spriteRecipe.maxDenseMotionTicks &&
                motionTicks.restricted + ticks.restricted <= maxSceneReplayTicks &&
                aggregate <= maxSceneMotionTicks && (!motionTicks.largeVortex ||
                  aggregate + motionTicks.largeVortex <= spriteRecipe.maxLargeVortexTicks),
              'Double live trail rate exceeds the motion budget');
            }
            candidate = fastest;
            rateCeiling = 2;
          } catch {
            const rate = controls[rateIndex];
            if (rate.initial > 1) {
              keepInitialParticleControl(rate, 'Particle ' + obj.id + ' instanceoverride rate', 1);
              controls.splice(rateIndex, 1);
              particleObject.instanceoverride.rate = rate.initial;
            }
          }
        }
        try {
          candidate ??= normalizeRecipe();
        } catch (error) {
          const timingControls = controls.filter(control => isParticleTiming(control.property));
          if (!timingControls.length || (!io.partial && timingControls.some(control => control.script))) throw error;
          for (const control of timingControls) {
            const { property, initial } = control;
            particleObject.instanceoverride[property] = initial;
            controls.splice(controls.indexOf(control), 1);
          }
          candidate = normalizeRecipe();
          for (const { property } of timingControls) {
            warn('Particle ' + obj.id + ' instanceoverride ' + property + ': ' + error.message +
              '. Importing its initial value only.');
          }
        }
        for (let ancestor = parents[node]; ancestor >= 0; ancestor = parents[ancestor]) {
          const parent = objects[ancestor];
          if (candidate.emitter.perspective) {
            // Resolved node visibility is inherited by the scene compositor.
            const { visible, ...transform } = parent;
            particleSprite.validatePlanarTransform(transform);
          } else {
            particleSprite.validatePlanarTransform(parent);
          }
        }
        if (candidate.kind === 'disabled') {
          if (candidate.particleProjection) flattenedTransforms.delete(node);
          continue;
        }
        const children = candidate.children ?? [];
        const { reserve: nextParticleReserve, playback: nextPoolPlayback, audioReserve: nextAudioReserve } = particleCapacity(candidate);
        const nextFollowReplay = children.reduce((sum, child) => sum + child.followReplay, followReplay);
        check(nextFollowReplay <= spriteRecipe.maxFollowReplay, 'Particle Event Follow replay budget exceeded');
        const { emitter: parentEmitter } = candidate;
        const liveTiming = controls.some(control => isParticleTiming(control.property));
        const eventDeath = children.some(child => child.mode === 'eventdeath');
        check(!eventDeath || !liveTiming, 'Event Death requires fixed parent timing');
        check(!candidate.extendedSpawnLifetime || !liveTiming,
          'Extended Event Spawn child lifetime requires fixed parent timing');
        check(!parentEmitter.largeVortex || !liveTiming,
          'Large particle vortex requires fixed timing');
        const integratedMotion = spriteRecipe.motionOperationCount(parentEmitter) > 0;
        const historicalForces = integratedMotion && children.some(child => child.mode === 'eventfollow' && child.worldSpace);
        const { rope } = parentEmitter;
        const integratedRopeTrail = rope?.trailSeconds > 0 && integratedMotion;
        const emitters = [parentEmitter, ...children.map(child => child.emitter)];
        const controlPoints = emitters.some(emitter => emitter.controlOrigin || emitter.controlForces);
        const vortex = emitters.some(emitter => emitter.vortex);
        const motionLimitError = vortex ? 'Particle vortex tick budget exceeded' :
          controlPoints ? 'Particle control force and turbulence tick budget exceeded' :
            'Particle turbulence tick budget exceeded';
        const motionTicksFor = (recipe, historicalAnchors, requiresReplay, spacedTurbulence = false) => {
          const ticks = spriteRecipe.motionTickBounds(recipe, historicalAnchors, requiresReplay, spacedTurbulence);
          check(ticks.restricted <= spriteRecipe.maxTurbulenceTicks &&
            ticks.dense <= (recipe.emitter.largeVortex ? spriteRecipe.maxLargeVortexTicks :
              spriteRecipe.maxDenseMotionTicks), motionLimitError);
          if (recipe.emitter.largeVortex)
            return { legacy: 0, dense: 0, restricted: 0, unspacedRestricted: 0, largeVortex: ticks.dense };
          return { ...ticks, largeVortex: 0 };
        };
        const nextMotionTicks = motionTicksFor(candidate, historicalForces, historicalForces || integratedRopeTrail,
          children.length === 0);
        const nextRequiresTimedSpacedTurbulence = requiresTimedSpacedTurbulence ||
          liveTiming && nextMotionTicks.unspacedRestricted > nextMotionTicks.restricted;
        const nextRequiresSpacedTurbulence = requiresSpacedTurbulence ||
          nextMotionTicks.unspacedRestricted > spriteRecipe.maxTurbulenceTicks;
        for (const child of children) {
          const ticks = motionTicksFor(child, false, child.mode !== 'static');
          for (const key of Object.keys(nextMotionTicks)) nextMotionTicks[key] += ticks[key];
        }
        for (const key of Object.keys(nextMotionTicks)) nextMotionTicks[key] += motionTicks[key];
        check(nextMotionTicks.restricted <= maxSceneReplayTicks &&
          nextMotionTicks.dense <= maxSceneMotionTicks && (!nextMotionTicks.largeVortex ||
            nextMotionTicks.dense + nextMotionTicks.largeVortex <= spriteRecipe.maxLargeVortexTicks), motionLimitError);
        const nextRopePoints = ropePoints + (rope ? (rope.trailSeconds
          ? candidate.reserve * (rope.segments * rope.subdivision + 1)
          : candidate.reserve < 2 ? 0 : (candidate.reserve - 1) * rope.subdivision + 1) : 0);
        check(nextRopePoints <= spriteRecipe.maxRopePoints, 'Particle rope point budget exceeded');
        check(ordinaryReserve + particleCount + 1 <= maxSceneLayers, 'Source particle plus reserved image/text layer budget exceeded');
        check(manifest.scene.layers.length < maxSceneLayers, 'Too many scene layers');
        const texture = candidate.childrenOnly ? null : loadTexture(candidate.texture, source.pinned ? 'particle' :
          candidate.emitter.legacyAppearance ? 'legacySprite' : rope ? 'ropeSprite' :
            candidate.refraction ? 'refractiveSprite' : 'sprite', obj.particle, addedTextures);
        if (texture) {
          if (rope) rope.repeat = texture.repeat;
          setSpriteFrames(candidate, texture);
          if (!source.pinned) sizeSpriteToTexture(candidate.emitter, texture);
        }
        const layer = { node, asset: texture?.frames[0].asset ?? -1, x: 0, y: 0, width: 1, height: 1,
          scaleX: 1, scaleY: 1, angle: 0, alpha: candidate.alpha, color: candidate.color,
          visible: true, blend: source.pinned ? 'lighter' : candidate.blend, effects: [], emitter: candidate.emitter };
        if (candidate.particleProjection) {
          layer.particleProjection = candidate.particleProjection;
          manifest.version = Math.max(manifest.version, spriteRecipe.particleProjectionVersion);
        }
        if (candidate.particleAudio) {
          layer.particleAudio = candidate.particleAudio;
          manifest.version = Math.max(manifest.version, particleAudioManifestVersion);
        }
        const liveSizeIndex = controls.findIndex(control => control.property === 'size');
        if (liveSizeIndex !== -1) {
          const emitter = { ...layer.emitter, size: source.definition.size.map(width => [width, width]) };
          try {
            sizeSpriteToTexture(emitter, texture);
            check(emitter.size.every(([width]) => width * spriteRecipe.maximumSizeScale(emitter) <= 4096),
              'unscaled animated particle width exceeds 4096');
            layer.emitter.size = emitter.size;
          } catch (error) {
            const [size] = controls.splice(liveSizeIndex, 1);
            if (size.script && !io.partial) throw error;
            warn('Particle ' + obj.id + ' instanceoverride size: ' + error.message + '. Importing its initial value only.');
          }
        }
        if (controls.length) {
          if (controls.some(control => control.property === 'colorn')) layer.color = [1, 1, 1];
          layer.particleControls = Object.fromEntries(controls.map(({ property, initial }) => [property, initial]));
          rememberParticleBindings(layer, controls);
          manifest.version = Math.max(manifest.version, controls.some(control => isParticleTiming(control.property))
            ? sceneParticleTimingManifestVersion : sceneParticleAppearanceManifestVersion);
        }
        if (rateCeiling === 2) {
          layer.particleRateCeiling = rateCeiling;
          manifest.version = Math.max(manifest.version,
            parentEmitter.trail ? wideTrailRateVersion : particleRateCeilingVersion);
        }
        if (candidate.refraction) {
          const { normal, amount } = candidate.refraction;
          const normalAsset = normal === null ? -1 :
            loadTexture(normal, 'refractionNormal', obj.particle, addedTextures).frames[0].asset;
          layer.particleRefraction = { normalAsset, amount };
          if (normalAsset === -1) manifest.version = Math.max(manifest.version, spriteRecipe.captureOnlyRefractionVersion);
        }
        if (children.length) {
          layer.particleChildren = children.map(child => {
            const childTexture = loadTexture(child.texture, 'sprite', obj.particle, addedTextures);
            setSpriteFrames(child, childTexture);
            sizeSpriteToTexture(child.emitter, childTexture);
            const { blend, emitter, scale, mode, offset, angle, worldSpace } = child;
            const result = { asset: childTexture.frames[0].asset, blend, emitter, scale };
            if (mode !== undefined) result.mode = mode;
            if (offset !== undefined) result.offset = offset;
            if (angle !== undefined) result.angle = angle;
            if (worldSpace) result.worldSpace = true;
            return result;
          });
        }
        if (candidate.childrenOnly) {
          layer.particleChildrenOnly = true;
          layer.asset = layer.particleChildren[0].asset;
        }
        if (candidate.worldSpaceRoot) {
          layer.particleWorldSpace = true;
          manifest.version = Math.max(manifest.version, 122);
        }
        if (candidate.emitter.perspective) {
          const { perspective, turbulence, turbulentVelocity, controlForces, vortex } = candidate.emitter;
          const projectedForces = turbulence || turbulentVelocity || controlForces?.length || vortex;
          const projectedVersion = children.length ? projectedStaticChildrenVersion :
            projectedForces ? 128 : perspective.positionWaveDepth ? 127 : 123;
          manifest.version = Math.max(manifest.version, parents[node] >= 0 ? 129 : 0, projectedVersion);
        }
        if (candidate.denseTrailEmission) manifest.version = Math.max(manifest.version, denseTrailVersion);
        if (parentEmitter.rateHz) manifest.version = Math.max(manifest.version, exactTrailRateVersion);
        if (candidate.expandedVariableTrailPool)
          manifest.version = Math.max(manifest.version, expandedVariableTrailPoolVersion);
        if (candidate.largeTrailEmission) manifest.version = Math.max(manifest.version, largeTrailVersion);
        if (parentEmitter.largeVortex) manifest.version = Math.max(manifest.version, spriteRecipe.largeVortexVersion);
        if (children.some(child => child.emitter.spriteTilt) ||
            (parentEmitter.spriteTilt && (candidate.worldSpaceRoot || candidate.refraction || children.length)))
          manifest.version = Math.max(manifest.version, spriteRecipe.composedParticleTiltVersion);
        else if (parentEmitter.spriteTilt)
          manifest.version = Math.max(manifest.version, spriteRecipe.particleTiltVersion);
        if (candidate.extendedSpawnLifetime)
          manifest.version = Math.max(manifest.version, spriteRecipe.extendedSpawnLifetimeVersion);
        if (children.some(child => child.mode === undefined && child.worldSpace))
          manifest.version = Math.max(manifest.version, spriteRecipe.worldSpaceSpawnVersion);
        if (eventDeath) manifest.version = Math.max(manifest.version, spriteRecipe.eventDeathVersion);
        if (emitters.some(emitter => emitter.trail?.maxLength > spriteRecipe.legacyMaxTrailLength))
          manifest.version = Math.max(manifest.version, spriteRecipe.longTrailVersion);
        if (emitters.some(spriteRecipe.usesExpandedRange))
          manifest.version = Math.max(manifest.version, spriteRecipe.expandedRangeVersion);
        if (candidate.emitter.legacyAppearance)
          manifest.version = Math.max(manifest.version, spriteRecipe.legacyAppearanceVersion);
        if (candidate.analyticalEmission)
          manifest.version = Math.max(manifest.version, spriteRecipe.analyticalSpriteVersion);
        if (candidate.independentVariableAnalyticalEmission)
          manifest.version = Math.max(manifest.version, spriteRecipe.independentVariableAnalyticalSpriteVersion);
        if (children.some(child => child.mode === 'eventfollow' &&
            (child.emitter.turbulence || child.emitter.style.warmupUs > 0)))
          manifest.version = Math.max(manifest.version, spriteRecipe.eventFollowPlaybackVersion);
        candidate.warnings.forEach(warn);
        manifest.scene.layers.push(layer);
        if (initialVisibility !== undefined) manifest.scene.nodes[node].visible = initialVisibility;
        particleCount++; particleReserve = nextParticleReserve; motionTicks = nextMotionTicks;
        requiresSpacedTurbulence = nextRequiresSpacedTurbulence;
        requiresTimedSpacedTurbulence = nextRequiresTimedSpacedTurbulence;
        hasAnalyticalEmission ||= !!candidate.analyticalEmission;
        hasLargeTrailEmission ||= !!candidate.largeTrailEmission;
        largeAudioReserve = nextAudioReserve;
        followReplay = nextFollowReplay; ropePoints = nextRopePoints; poolPlayback = nextPoolPlayback;
        const { motion, spriteFrames, oscillatePosition, oscillateAlpha, oscillateSize, poolLimit, burst, trail } =
          candidate.emitter;
        const extendedParticles = oscillatePosition || particleReserve > 64 || ordinaryReserve + particleReserve > legacyLayerLimit;
        const authoredParticlePlayback = oscillateAlpha || oscillateSize || poolLimit !== undefined || burst;
        const transition = candidate.emitter.sizeChange || candidate.emitter.alphaChange || candidate.emitter.colorChange;
        const extendedChildren = children.some(child => child.mode !== undefined || child.offset !== undefined ||
          child.angle !== undefined);
        const steppedAtlas = emitters.some(emitter => emitter.spriteFrames?.blendFrames === false);
        const scaledAtlas = emitters.some(emitter => emitter.spriteFrames?.sequenceMultiplier !== undefined);
        const extendedInitializersOrSizeChanges = emitters
          .some(emitter => emitter.sizeExponent !== undefined || emitter.alphaExponent !== undefined ||
            emitter.additionalSizeChanges !== undefined);
        const childSpriteFrames = children.some(child => child.emitter.spriteFrames);
        const particleOverbright = emitters.some(emitter => emitter.overbright !== undefined);
        const sourceOverbright = (layer.blend !== 'lighter' && layer.emitter.overbright !== undefined) ||
          children.some(child => child.blend !== 'lighter' && child.emitter.overbright !== undefined);
        const angularMotion = emitters.some(emitter => emitter.angularMotion !== undefined);
        const radialEmission = emitters.some(emitter => emitter.radialEmission !== undefined);
        const mixedEmission = emitters.some(emitter => emitter.burst && emitter.periodUs);
        const turbulentMotion = emitters.some(emitter => emitter.turbulence || emitter.turbulentVelocity);
        const lifetimeBias = emitters.some(emitter => emitter.lifetimeExponent !== undefined);
        const forcesAfterOscillation = emitters.some(emitter => emitter.controlForces?.some(force => force.afterOscillation));
        const oscillatingForces = emitters.some(emitter => emitter.oscillatePosition &&
          (emitter.controlForces?.length || (emitter.turbulence?.speed[1] && emitter.turbulence.mask.some(Boolean))));
        const extendedTrails = candidate.affineTrail || (trail && children.length);
        const childTrails = children.some(child => child.emitter.trail);
        const combinedAlpha = emitters.some(emitter => emitter.alphaChange && emitter.style?.lifetimeFade.some(Boolean));
        const extendedFollow = children.some(child => child.mode === 'eventfollow' &&
          (child.emitter.periodUs || child.worldSpace || trail || rope));
        const emissionWindow = emitters.some(emitter => emitter.delayUs || emitter.durationUs);
        const expandedRefraction = layer.particleRefraction &&
          (layer.blend === 'lighter' || Math.abs(layer.particleRefraction.amount) > 1 || children.length);
        const externalCircleCenter = candidate.emitter.circleSequence && candidate.emitter.controlOrigin &&
          candidate.emitter.controlOrigin.space !== 'local';
        manifest.version = Math.max(manifest.version,
          emitters.some(emitter => emitter.frontFaceOnly || emitter.alphaGain !== undefined) ? 149 :
          motionTicks.legacy > spriteRecipe.maxTurbulenceTicks ? denseParticleMotionVersion :
          externalCircleCenter ? 113 : particleReserve > previousAggregateParticleLimit ? 102 :
          candidate.childrenOnly ? 101 : combinedAlpha ? 98 :
          childTrails ? 97 : expandedRefraction ? 95 : emissionWindow ? 94 : candidate.denseEmission ? 93 : integratedRopeTrail ? 90 : vortex ? 89 :
          candidate.emitter.circleSequence ? 88 : sourceOverbright ? 87 :
          candidate.signedRope ? 83 : forcesAfterOscillation ? 82 :
          particleReserve > spriteRecipe.maxSprites ? 79 : scaledAtlas ? 78 : steppedAtlas ? 77 : lifetimeBias || oscillatingForces || historicalForces ? 76 : extendedFollow ? 75 : controlPoints ? 74 : rope ? 73 : turbulentMotion || extendedTrails ? 72 : mixedEmission ? 71 :
          radialEmission ? 60 : trail ? 59 : layer.particleRefraction ? 58 :
          angularMotion ? 57 : particleOverbright ? 56 :
          childSpriteFrames ? 55 : extendedInitializersOrSizeChanges ? 54 :
          extendedChildren ? 53 : children.length ? 52 :
          transition ? 51 : authoredParticlePlayback ? 50 : extendedParticles ? 49 :
          motion || spriteFrames?.border ? 48 : spriteFrames ? 47 : 15);
        if (layer.particleProjection) flattenedTransforms.delete(node);
      } catch (error) {
        manifest.assets.length = assetCount; payload.length = payloadCount;
        manifest.scene.layers.length = layerCount; manifest.version = versionBefore;
        addedTextures.forEach(key => textureCache.delete(key));
        if (!io.partial) throw error;
        warn('Omitted particle ' + obj.id + ' ' + String(obj.name || obj.particle) + ': ' + error.message);
      }
      continue;
    }
    const isImage = typeof obj.image === 'string';
    const mappedText = !isImage && Object.hasOwn(obj, 'text') && textImporter.mapped(obj);
    if (!isImage && !mappedText) {
      const kind = obj.particle ? 'particle system' : Object.hasOwn(obj, 'text') ? 'text' : obj.sound ? 'sound' : obj.model ? 'model' : undefined;
      if (kind) warn('Unsupported object ' + obj.id + ': ' + kind);
      continue;
    }
    const assetCount = manifest.assets.length, payloadCount = payload.length;
    const versionBefore = manifest.version;
    const shaderCount = shaderKeys.length, shaderGraphCount = shaderGraphKeys.length,
      shaderEvidenceCount = shaderEvidence.length;
    const addedTextures = [];
    const layerCaptures = new Map();
    try {
      if (mappedText) {
        const layer = textImporter.add(obj, node, copyBackground => {
          const planar = usesPlanarProjection(node);
          check(!copyBackground || planar, 'Text Copy Background requires planar scene projection');
          const effects = effectsFor(obj, addedTextures, planar, true, layerCaptures);
          check(!copyBackground || !layerCaptures.size, 'Text Copy Background cannot read a named scene capture');
          return effects;
        });
        commitShaderCaptures(layer, layerCaptures);
        continue;
      }
      check(manifest.scene.layers.length < maxSceneLayers, 'Too many scene layers');
      const model = json(obj.image);
      if (composition.isKnown(obj.image)) {
        composition.verifyGraph(obj.image, read);
        const fullscreen = composition.isFullscreen(obj.image);
        const supportedDependencies = sourceShaders ? dependencies[node]
          .filter(index => index < node && captureProducers.has(objects[index].id))
          .map(index => objects[index].id) : [];
        const candidate = fullscreen
          ? composition.validateFullscreen(obj, scene, manifest.scene, parents[node], io, supportedDependencies)
          : composition.validate(obj, node, objects, parents, io, scene.camera);
        if (fullscreen) {
          check(order[node] === node && order.slice(0, node).every(index => index < node),
            'Fullscreen composition capture order crosses authored layer order');
          for (const effect of obj.effects || [])
            if (effect.visible?.value === false && effect.visible.user &&
                !gradientColor.isKnown(effect.file) && !textureBlend.isKnown(effect.file) &&
                effect.file !== waterFlow.file && effect.file !== waterRipple.file && effect.file !== tint.file &&
                effect.file !== godRays.file && effect.file !== blur.file)
              warn('Fullscreen layer ' + obj.id + ' omitted saved-hidden conditional effect ' + effect.file +
                ' (effect ' + String(effect.id ?? '?') + ').');
        }
        const effects = effectsFor(obj, addedTextures, true, true, layerCaptures);
        if (fullscreen) {
          if (!effects.length) {
            warn('Omitted fullscreen layer ' + obj.id + ' ' + String(obj.name || obj.image) + ' because it has no supported effects.');
            continue;
          }
          check(manifest.scene.layers.every(layer => ['source-over', 'lighter', 'multiply', 'screen'].includes(layer.blend)),
            'Fullscreen composition capture requires preceding layers that preserve opaque alpha');
          if (candidate.legacy || candidate.viewportCapture) {
            manifest.scene.nodes[node].x = candidate.size[0] / 2;
            manifest.scene.nodes[node].y = candidate.size[1] / 2;
          }
          if (candidate.userVisibility !== undefined)
            manifest.scene.nodes[node].visible = candidate.userVisibility;
        }
        const layer = { node, source: 'composition', x: 0, y: 0, width: candidate.size[0], height: candidate.size[1],
          scaleX: 1, scaleY: 1, angle: 0, alpha: candidate.alpha, color: candidate.color,
          visible: true, blend: 'source-over', effects };
        if (candidate.viewportCapture) {
          layer.viewportCapture = true;
          manifest.version = Math.max(manifest.version, 157);
        } else if (fullscreen && (candidate.screenSpace || hasAuthoredSceneScripts())) {
          // SceneScript can change the camera even when the authored view is fixed.
          layer.fullscreenComposition = true;
          manifest.version = Math.max(manifest.version, 131);
        }
        // The pinned materials capture _rt_FullFrameBuffer and preserve its alpha.
        manifest.scene.layers.push(layer);
        // The base passthrough writes A and the terminal tint draws to the scene.
        // Exporting the pre-tint capture is valid for this verified pass sequence.
        if (sourceShaders && fullscreen && !candidate.viewportCapture && (obj.visible === undefined || obj.visible === true) &&
            dependencies[node].length === 0 && (obj.effects?.length ?? 0) === 1 &&
            obj.effects[0].file === tint.file && effects.length === 1 && effects[0].type === 'tint')
          captureProducers.set(obj.id, layer);
        // A plain Copy Background compose pass publishes its capture even when
        // the scene hides the producer's draw. Only export declared reads of A.
        if (sourceShaders && obj.image === 'models/util/composelayer.json' && obj.copybackground === true &&
            !obj.effects?.length && candidate.alpha === 1 && candidate.color.every(component => component === 1) &&
            usesPlanarProjection(node)) {
          captureProducers.set(obj.id, layer);
          hiddenCaptureProducers.add(layer);
        }
        commitShaderCaptures(layer, layerCaptures);
        manifest.version = Math.max(manifest.version, 19);
        if (layer.effects.some(effect => effect.type === 'waterflow')) manifest.version = Math.max(manifest.version, 26);
        if (layer.effects.some(effect => effect.type === 'waterripple')) manifest.version = Math.max(manifest.version, 27);
        if (layer.effects.some(effect => effect.type === 'tint')) manifest.version = Math.max(manifest.version, 28);
        if (layer.effects.some(effect => effect.type === 'textureblend')) manifest.version = Math.max(manifest.version, 29);
        if (layer.effects.some(effect => effect.type === 'godrays')) manifest.version = Math.max(manifest.version, 30);
        if (layer.effects.some(effect => effect.type === 'blur')) manifest.version = Math.max(manifest.version, 31);
        if (layer.effects.some(effect => effect.type === 'sourceshader')) manifest.version = Math.max(manifest.version, 32);
        if (layer.effects.some(effect => effect.type === 'shadergraph')) manifest.version = Math.max(manifest.version, 33);
        for (const effect of layer.effects) if (effect.type === 'gradientcolor')
          manifest.version = Math.max(manifest.version, effect.blendMode === undefined ? 20 : 21);
        continue;
      }
      const declaredSolidMaterial = io.flatSolids === true && model.solidlayer === true ? json(model.material) : undefined;
      if (declaredSolidMaterial && Array.isArray(declaredSolidMaterial.passes) && declaredSolidMaterial.passes.some(pass => pass.shader === 'flat')) {
        const layer = flatImporter.add(obj, node, model, flatSource => {
          if (flatSource !== 'generated') check(obj.effects.every(effect => effect?.file === tint.file),
            flatSource === 'capture' ? 'Flat solid: Copy Background supports stock Tint' :
              'Flat solid: spatial effects require an integral raster extent up to 2048 per axis');
          return effectsFor(obj, addedTextures, true, true, layerCaptures, undefined, undefined, flatSource);
        });
        commitShaderCaptures(layer, layerCaptures);
        if (layer.source === 'composition') manifest.version = Math.max(manifest.version, 19);
        if (layer.source === 'solid') manifest.version = Math.max(manifest.version, 120);
        recordEffectVersions(layer);
        continue;
      }
      let puppet, newPuppet;
      if (model.puppet) {
        check(typeof model.puppet === 'string', 'Invalid puppet asset path');
        const logical = safeName(model.puppet.replace(/^\.\//, ''));
        puppet = puppetCache.get(logical);
        if (!puppet) {
          const decoded = decodePuppet2D(read(logical, 16 * 1024 * 1024), { warn: why => warn('Puppet ' + logical + ': ' + why) });
          const counts = { vertices: decoded.vertices.length, indices: decoded.indices.length, bones: decoded.bones.length,
            clips: decoded.clips.length, poses: decoded.clips.reduce((sum, clip) => sum + clip.samples.length, 0) };
          const caps = { vertices: 16384, indices: 32768 * 3, bones: 512, clips: 32, poses: 65536 };
          for (const key of Object.keys(caps)) check(puppetTotals[key] + counts[key] <= caps[key], 'Scene puppet ' + key + ' limit');
          puppet = { model: decoded, index: puppets.length, logical }; newPuppet = counts;
        }
      }
      check(!model.passthrough, 'Passthrough layer unsupported');
      check(!model.rendertarget && !model.renderTarget && !obj.rendertarget && !obj.renderTarget,
        'Render-target layers unsupported');
      const material = declaredSolidMaterial || json(model.material);
      check(material.passes?.length === 1, 'Only single-pass image materials supported');
      const pass = material.passes[0];
      const baseMaterial = !imageShaders.has(pass.shader);
      check(!baseMaterial || sourceShaders, 'Unsupported material shader ' + pass.shader);
      check(!pass.rendertarget && !pass.renderTarget && !pass.target, 'Render-target layers unsupported');
      const blend = blends[pass.blending || 'normal'];
      check(blend, 'Unsupported material blending');
      if (!baseMaterial)
        for (const [combo, enabled] of Object.entries(pass.combos || {}))
          if (combo !== 'SPRITESHEET' && number(enabled, 0) !== 0)
            warn('Unsupported shader combo: ' + combo);
      const userTextures = [obj.instance?.usertextures, pass.usertextures];
      const [instanceSelector, materialSelector] = userTextures.map(items => Array.isArray(items) ? items[0] : undefined);
      const selector = instanceSelector ?? materialSelector;
      const selectorType = typeof selector === 'string' && io.properties && Object.hasOwn(io.properties, selector) &&
        io.properties[selector]?.type;
      const sceneTexture = selectorType === 'scenetexture';
      const mediaProvider = selector && typeof selector === 'object' && !Array.isArray(selector) &&
        Object.keys(selector).length === 2 && Object.hasOwn(selector, 'type') && Object.hasOwn(selector, 'name') &&
        selector.type === 'system' && ['$mediaThumbnail', '$mediaPreviousThumbnail'].includes(selector.name) ? selector.name : undefined;
      const otherUserTextures = userTextures.some(items => items !== undefined && items !== null &&
        (!Array.isArray(items) || items.slice(1).some(item => item != null)));
      if (otherUserTextures || (selector != null && !sceneTexture && !mediaProvider)) warn('User textures are not evaluated.');
      if (sceneTexture && !selectedTextures.has(selector) && io.properties[selector].value)
        warn('Scene texture ' + JSON.stringify(selector) + ' uses its saved material raster. Select a local image with --scene-settings.');
      const replaceTexture = sceneTexture && Boolean(selectedTextures.get(selector));
      const texEntry = obj.instance?.textures?.[0] ?? pass.textures?.[0];
      // The old vertex shader offsets positions in layer pixels. Retain one
      // texel per layer pixel so raster downsampling does not amplify the offsets.
      const legacyFoliageImage = sourceShaders && !baseMaterial && !puppet && selector == null &&
        value(obj.copybackground, false) === false && !composition.isKnown(obj.image) && usesPlanarProjection(node) &&
        Array.isArray(obj.effects) && obj.effects.some(effect => effect?.visible !== false &&
          sourceShaders.matchesLegacyFoliage(effect?.file));
      let baseEffect, texture;
      if (baseMaterial) {
        check(!puppet && usesPlanarProjection(node) && value(obj.copybackground, false) === false &&
          !value(obj.clearalpha, false) && value(obj.brightness, 1) === 1 &&
          (obj.colorBlendMode === undefined || obj.colorBlendMode === 0) && !value(scene.general?.hdr, false),
        'base material shader requires an ordinary planar image layer');
        const override = obj.instance ?? {};
        check(override && typeof override === 'object' && !Array.isArray(override),
          'invalid base material instance');
        const rememberBase = (effect, sourceIndex, primary) => {
          effectBindings.rememberSourceIndex(effect, sourceIndex);
          baseEffect = effect;
          texture = primary;
        };
        addSourceShader({ file: model.material, passes: [override] }, baseMaterialSourceIndex,
          obj, addedTextures, true, rememberBase, layerCaptures);
      } else {
        if (replaceTexture) check(!puppet && !number(pass.combos?.SPRITESHEET, 0), 'Scene texture choice requires a static image quad');
        texture = replaceTexture ? loadSceneTexture(selector, addedTextures) :
          loadTexture(texEntry, legacyFoliageImage && textureResolution !== 'original' ? 'legacyFoliageImage' : 'color', obj.image, addedTextures);
      }
      if (texture.video)
        check(!puppet && usesPlanarProjection(node) && !mediaProvider && !number(pass.combos?.SPRITESHEET, 0),
          'Embedded video requires a standalone planar image layer');
      const size = vector(obj.size, [number(model.width, texture.width), number(model.height, texture.height)]);
      check(size.length >= 2 && size[0] > 0 && size[1] > 0, 'Invalid scene layer size');
      const raster = manifest.assets[texture.frames[0].asset];
      const legacyFoliagePixels = legacyFoliageImage && !texture.animated && !texture.video &&
        raster.width === size[0] && raster.height === size[1];
      const alignment = obj.alignment === undefined ? 'center' : obj.alignment;
      const pivot = imageAlignment.get(alignment);
      if (!pivot || (puppet && alignment !== 'center'))
        warn('Object ' + obj.id + ': unsupported image alignment, using center.');
      const [offsetX, offsetY] = !puppet && pivot ? pivot : imageAlignment.get('center');
      let supportsRayEffects=!puppet;
      for(let at=node;at>=0;at=parents[at]) {
        const raw=objects[at],angles=vector(raw.angles,[0,0,0]);
        if(raw.perspective||angles[0]||angles[1]||['angles','origin','scale'].some(key=>raw[key]&&typeof raw[key]==='object'&&!Array.isArray(raw[key])))supportsRayEffects=false;
      }
      const colorMode = obj.colorBlendMode;
      const ordinaryCopy = { enabled: obj.copybackground === true && !puppet && !texture.animated &&
        usesPlanarProjection(node) && ['source-over', 'copy'].includes(blend) &&
        (colorMode === undefined || colorMode === 0) };
      const layer = { node, asset: texture.frames[0].asset, x: size[0] * offsetX, y: size[1] * offsetY,
        width: size[0], height: size[1],
        scaleX: 1, scaleY: 1, angle: 0, alpha: number(obj.alpha, 1), color: vector(obj.color, [1, 1, 1]),
        visible: true, blend };
      const skewCopy = ordinaryCopy.enabled && !baseMaterial && blend === 'source-over' && selector == null &&
        size[0] === texture.width && size[1] === texture.height;
      const applyVertexSkew = sourceShaders && !puppet && !texture.animated && !texture.video && pivot && usesPlanarProjection(node) &&
        (skewCopy || [undefined, false].includes(obj.copybackground)) && (colorMode === undefined || colorMode === 0) &&
        ['source-over', 'lighter'].includes(blend) && !value(obj.clearalpha, false) && !Object.hasOwn(obj, 'text')
        ? skew => { layer.vertexSkew = skew; }
        : undefined;
      layer.effects = effectsFor(obj, addedTextures, supportsRayEffects, !puppet, layerCaptures, ordinaryCopy,
        applyVertexSkew, undefined, baseEffect, legacyFoliagePixels, Boolean(puppet && !texture.animated && !texture.video));
      if (ordinaryCopy.enabled && (layer.effects.length || layer.vertexSkew)) {
        layer.copyBackground = true;
        manifest.version = Math.max(manifest.version, layer.vertexSkew ? 158 : 61);
      }
      if (colorMode !== undefined && colorMode !== 0) {
        const controls = Object.keys(pass.constantshadervalues || {});
        const extraCombos = Object.entries(pass.combos || {}).some(([key, enabled]) => key !== 'SPRITESHEET' && number(enabled, 0) !== 0);
        if (Number.isInteger(colorMode) && colorMode >= 1 && colorMode <= 32 && supportsRayEffects &&
            ['genericimage3', 'genericimage4'].includes(pass.shader) && ['source-over', 'copy'].includes(blend) &&
            !value(scene.general?.hdr, false) && !value(obj.clearalpha, false) && value(obj.brightness, 1) === 1 &&
            !controls.length && !extraCombos && !otherUserTextures && (selector == null || sceneTexture)) {
          layer.colorBlendMode = colorMode;
          layer.blend = 'source-over';
          manifest.version = Math.max(manifest.version, 46);
        } else warn('Object ' + obj.id + ': unsupported layer color blend mode or material; using material blend.');
      }
      if (texture.animated) {
        layer.frames = texture.frames;
        layer.animationRate = 1;
        if (baseEffect) manifest.version = Math.max(manifest.version, animatedSourceShaderVersion);
      }
      if (baseEffect && texture.video) manifest.version = Math.max(manifest.version, videoSourceShaderVersion);
      if (puppet) {
        layer.puppet = puppet.index; layer.puppetAnimations = puppetPlayback(obj, puppet.model);
        if (newPuppet) {
          for (const key of Object.keys(newPuppet)) puppetTotals[key] += newPuppet[key];
          puppets.push(puppet.model);puppetCache.set(puppet.logical, puppet);manifest.scene.puppets = puppets;
        }
      }
      manifest.scene.layers.push(layer);
      if (mediaProvider) {
        const supportsMediaArtwork = layer.puppet === undefined && !layer.frames && !layer.vertexSkew;
        if (supportsMediaArtwork) layer.mediaArtwork = mediaProvider === '$mediaThumbnail' ? 'current' : 'previous';
        warn('Object ' + obj.id + ': texture slot 0 uses its saved ' +
          (texture.animated ? 'texture sequence' : 'static raster') + (supportsMediaArtwork
            ? ' when ' + mediaProvider + ' artwork is unavailable.'
            : '. Live ' + mediaProvider + ' is unsupported on this layer.'));
      }
      if (layer.vertexSkew) manifest.version = Math.max(manifest.version, 84);
      commitShaderCaptures(layer, layerCaptures);
      const copyCapture = sourceShaders && copyCaptureMode(obj, node, pass, texture, layer, ordinaryCopy);
      if (sourceShaders && !baseMaterial && isRasterCaptureProducer(obj, node, model, material, pass, texture, layer))
        rasterCaptureProducers.set(obj.id, { node, texture: texEntry });
      else if (copyCapture) {
        captureProducers.set(obj.id, layer);
        if (copyCapture === 'processed') processedCaptureProducers.add(layer);
        if (obj.visible === false) hiddenCaptureProducers.add(layer);
      }
      else if (sourceShaders && !baseMaterial && isProcessedCaptureProducer(obj, node, model, material, pass, texture, layer)) {
        captureProducers.set(obj.id, layer);
        processedCaptureProducers.add(layer);
      }
      recordEffectVersions(layer);
    } catch (error) {
      manifest.assets.length = assetCount; payload.length = payloadCount;
      manifest.version = versionBefore;
      for (const key of addedTextures) textureCache.delete(key);
      shaderKeys.length = shaderCount;
      shaderGraphKeys.length = shaderGraphCount;
      shaderEvidence.length = shaderEvidenceCount;
      if (manifest.shaders) {
        manifest.shaders.length = shaderCount;
        if (!shaderCount) delete manifest.shaders;
      }
      if (manifest.shaderGraphs) {
        manifest.shaderGraphs.length = shaderGraphCount;
        if (!shaderGraphCount) delete manifest.shaderGraphs;
      }
      if (error.code === 'LIVE_SHELL_SCENE_TEXTURE_INPUT' || (!io.partial && (!mappedText || textImporter.explicit(obj)))) throw error;
      warn('Omitted layer ' + obj.id + ' ' + String(obj.name || (mappedText ? obj.font : obj.image)) + ': ' + error.message);
    }
  }
  for (const [name, selected] of selectedTextures) {
    if (!selected || textureCache.has(selectorCacheKey(name))) continue;
    if (textureBudgetFailures.has(name)) throw new SceneRasterBudgetError('No room for scene texture ' + JSON.stringify(name));
    throw Error('Scene texture ' + JSON.stringify(name) + ' has no compatible image layer');
  }
  if (manifest.scene.layers.length > denseLayerLimit) manifest.version = Math.max(manifest.version, 92);
  else if (manifest.scene.layers.length > legacyLayerLimit) manifest.version = Math.max(manifest.version, 86);
  if (shaderGraphKeys.length > legacyMaxGraphs || captureCount > legacyMaxCaptures)
    manifest.version = Math.max(manifest.version, 118);
  if (shaderKeys.length > legacyMaxPrograms) manifest.version = Math.max(manifest.version, 91);
  if (shaderKeys.length > schema91MaxPrograms) manifest.version = Math.max(manifest.version, 126);
  if (manifest.shaders?.some(program => program.textures.some(({ slot }) => slot >= 4) ||
      program.inputs?.some(slot => slot >= 4)))
    manifest.version = Math.max(manifest.version, 142);
  if (manifest.shaders?.some(program => program.inverseMvp)) manifest.version = Math.max(manifest.version, 143);
  if (manifest.shaders?.some(program => program.layerInputA)) manifest.version = Math.max(manifest.version, 146);
  if (manifest.shaders?.some(program => program.localPixelGeometry)) manifest.version = Math.max(manifest.version, 154);
  if (manifest.shaders?.some(program => program.puppetLocal))
    manifest.version = Math.max(manifest.version, puppetSourceShaderVersion);
  if (manifest.shaders?.some(program => program.textures.some(texture => texture.frames)))
    manifest.version = Math.max(manifest.version, animatedSourceShaderVersion);
  if (manifest.shaders?.some(program => program.textures.some(texture => manifest.assets[texture.asset].role === 'scene-video')))
    manifest.version = Math.max(manifest.version, videoSourceShaderVersion);
  if (particleReserve > aggregateParticleLimit) manifest.version = Math.max(manifest.version, denseTrailVersion);
  const unspacedDense = motionTicks.dense - motionTicks.restricted + motionTicks.unspacedRestricted;
  if (requiresSpacedTurbulence || motionTicks.unspacedRestricted > maxSceneReplayTicks ||
      unspacedDense > maxSceneMotionTicks || motionTicks.largeVortex &&
        unspacedDense + motionTicks.largeVortex > spriteRecipe.maxLargeVortexTicks)
    manifest.version = Math.max(manifest.version, spacedTurbulenceVersion);
  if (requiresTimedSpacedTurbulence)
    manifest.version = Math.max(manifest.version, timedSpacedTurbulenceVersion);
  if (particleCount > intermediateParticleRootLimit ||
      motionTicks.unspacedRestricted > spriteRecipe.maxTurbulenceTicks || unspacedDense > spriteRecipe.maxDenseMotionTicks)
    manifest.version = Math.max(manifest.version, expandedParticleSceneBudgetsVersion);
  else if (particleCount > previousParticleRootLimit)
    manifest.version = Math.max(manifest.version, largerParticleRootCountVersion);
  else if (particleCount > legacyParticleRootLimit)
    manifest.version = Math.max(manifest.version, particleRootLimitVersion);
  if (usesSceneArtwork(manifest)) {
    check(manifest.assets.length <= 1022, 'Too many assets for a scene with media artwork');
    manifest.version = Math.max(manifest.version, 112);
  }
  if (flattenedTransforms.size) warn('Perspective/out-of-plane transforms unsupported; flattened to 2D.');
  return manifest;
}

function usesSceneArtwork(manifest) {
  return manifest.scene.layers.some(layer => layer.mediaArtwork || layer.effects?.some(effect => effect.mediaArtwork)) ||
    !!manifest.shaders?.some(program => program.textures.some(texture => texture.mediaArtwork));
}

module.exports = { buildScene, SceneRasterBudgetError, usesSceneArtwork };
