'use strict';
// Reviewed planar capture of the completed scene, before this layer is drawn.
const crypto = require('node:crypto');
const { initialUserVisibility, shaderScript } = require('./we_effect_bindings.cjs');
const FULLSCREEN_MODEL = 'models/util/fullscreenlayer.json';
const PINS = Object.freeze({
  'models/util/projectlayer.json': '6aa7bb15369be0ff0454a96c50dcf4f676bfec95a0886233e80d5af53c46f666',
  'models/util/composelayer.json': '46873426756c1d50aa41cf7241f9a37a3d1277597c13c6afbe943c1d721c3854',
  'materials/util/composelayer.json': '329c8b81ebcccae6c4ce8ca28dac9100bd567b0e8cef1d9a45d85346d9293ff3',
  'shaders/composelayer.vert': '882e6a03e8a522ae3141f177a9e0dcf0344c02b48e7e4c784a3b3eeea1c44b4a',
  'shaders/composelayer.frag': 'bcf261ed44fd6fb36eac07c5899c5f15bb376d8ab105643687fa5fb376cfeb5c',
  [FULLSCREEN_MODEL]: '4be60e2bbbe476a841cd3fddd9b0b1227e8604da6ba5fc99138f575c45730354',
  'materials/util/fullscreenlayer.json': '9116ecbfd25ef54992a9cdbf8a91dd7e0a09fe7ef095655734b46a49b1e88be2',
  'shaders/passthrough.vert': 'ff6cd2bb166ce427c73058f3f77f338442d83fab9883f302e31bbffd81fa5317',
  'shaders/passthrough.frag': 'db8586701eeda50c731af880411451be673180049ede8def28932d7180052109'
});
function check(ok, why) { if (!ok) throw Error('Unsupported composition layer: ' + why); }
function isFullscreen(name) { return name === FULLSCREEN_MODEL; }
function isKnown(name) { return isFullscreen(name) || name === 'models/util/projectlayer.json' || name === 'models/util/composelayer.json'; }
const transformFields = new Set(['value', 'script', 'scriptproperties', 'user', 'animation']);
function hasPlanarPerspective(obj) { return obj.perspective === undefined || obj.perspective === false; }
function hasSupportedAnchor(obj) { return obj.anchor === undefined || obj.anchor === 'none'; }
function usesPlanarProjection(obj) { return hasPlanarPerspective(obj) && hasSupportedAnchor(obj); }
function verifyGraph(name, read) {
  const graph = isFullscreen(name)
    ? [name, 'materials/util/fullscreenlayer.json', 'shaders/passthrough.vert', 'shaders/passthrough.frag']
    : [name, 'materials/util/composelayer.json', 'shaders/composelayer.vert', 'shaders/composelayer.frag'];
  for (const file of graph) {
    const raw = read(file, 64 * 1024);
    check(crypto.createHash('sha256').update(raw).digest('hex') === PINS[file], 'graph source digest mismatch ' + file);
  }
}
function validate(obj, node, objects, parents, io, camera) {
  // These fields can redirect capture, change its shader branch, or provide
  // geometry with different screen-to-source coordinates.
  for (const key of ['puppet', 'model', 'particle', 'sound', 'text', 'font', 'instance', 'textures', 'usertextures',
    'combos', 'shader', 'material', 'rendertarget', 'renderTarget', 'passthrough', 'target', 'blending', 'blend',
    'blendmode', 'animationlayers', 'vertexcolor', 'vertexcolors', 'geometry', 'vertices', 'indices',
    'clearalpha', 'clearAlpha', 'CLEARALPHA']) check(obj[key] === undefined, 'unsupported object field ' + key);
  for (const key of ['castshadow', 'disablepropagation']) check(obj[key] === undefined || obj[key] === false, 'unsupported object state ' + key);
  // This exact legacy override repeats the pinned compose model's default.
  const config = obj.config;
  check(config === undefined || (obj.image === 'models/util/composelayer.json' &&
    config !== null && typeof config === 'object' && !Array.isArray(config) &&
    Reflect.ownKeys(config).length === 1 && Object.hasOwn(config, 'passthrough') &&
    config.passthrough === true), 'unsupported object field config');
  check(obj.copybackground === undefined || typeof obj.copybackground === 'boolean', 'copybackground must be static boolean');
  check(obj.solid === undefined || obj.solid === true, 'solid:false / CLEARALPHA capture is unsupported');
  check(obj.colorBlendMode === undefined || obj.colorBlendMode === 0, 'nondefault colorBlendMode');
  check(obj.brightness === undefined || obj.brightness === 1, 'nondefault brightness');
  check(obj.alignment === undefined || obj.alignment === 'center', 'unsupported alignment');
  const staticValue = raw => raw === undefined || raw === null || typeof raw !== 'object' || Array.isArray(raw);
  function vector(raw, fallback, length, label) {
    check(staticValue(raw), label + ' must be static');
    const v = io.vector(raw, fallback);
    check(Array.isArray(v) && v.length === length && v.every(Number.isFinite), 'invalid ' + label);
    return v;
  }
  function transform(raw, fallback, label) {
    if (!staticValue(raw)) {
      check(Object.hasOwn(raw, 'value') && Object.keys(raw).every(key => transformFields.has(key)) &&
        (Array.isArray(raw.value) || typeof raw.value === 'string' || typeof raw.value === 'number'),
      'invalid ' + label + ' binding');
      raw = raw.value;
    }
    return vector(raw, fallback, 3, label);
  }
  for (let at = node; at >= 0; at = parents[at]) {
    const raw = objects[at], angles = transform(raw.angles, [0, 0, 0], 'angles');
    const origin = transform(raw.origin, [0, 0, 0], 'origin'), scale = transform(raw.scale, [1, 1, 1], 'scale');
    // These quads remain at Z=0 through the whole transform chain, so an
    // invertible positive Z scale leaves the capture coordinates unchanged.
    check(hasPlanarPerspective(raw) && angles[0] === 0 && angles[1] === 0 &&
      origin[2] === 0 && scale[2] > 0, 'out-of-plane object or ancestor');
    check(hasSupportedAnchor(raw), 'unsupported anchor');
  }
  if (camera) {
    const eye = vector(camera.eye, [0, 0, 0], 3, 'camera eye'), center = vector(camera.center, [0, 0, -1], 3, 'camera center');
    const up = vector(camera.up, [0, 1, 0], 3, 'camera up');
    check(eye[0] === center[0] && eye[1] === center[1] && center[2] < eye[2] && up[2] === 0 && (up[0] !== 0 || up[1] !== 0), 'out-of-plane camera');
  }
  const size = vector(obj.size, [], 2, 'explicit size');
  check(size.every(x => x > 0 && x <= 1e6), 'invalid size');
  check(staticValue(obj.alpha) && staticValue(obj.color), 'dynamic color/alpha');
  const alpha = io.number(obj.alpha, 1), color = vector(obj.color, [1, 1, 1], 3, 'color');
  check(alpha >= 0 && alpha <= 1 && color.every(x => x >= 0 && x <= 1), 'invalid color/alpha');
  return { size, alpha, color };
}
function validateFullscreen(obj, scene, sceneManifest, parent, io, supportedDependencies = []) {
  const viewportCapture = obj.depth === 1;
  const allowed = new Set(['id', 'name', 'image', 'effects', 'parent', 'dependencies', 'castshadow',
    'locktransforms', 'parallaxDepth', 'origin', 'size', 'angles', 'scale', 'alpha', 'color', 'visible', 'alignment',
    'brightness', 'colorBlendMode', 'copybackground', 'solid', 'disablepropagation']);
  if (viewportCapture) allowed.add('depth');
  for (const key of Object.keys(obj)) check(allowed.has(key), 'unsupported fullscreen object field ' + key);
  check(parent === -1 && (!obj.dependencies || (Array.isArray(obj.dependencies) &&
    obj.dependencies.every(id => id === obj.id || supportedDependencies.includes(id)))),
    'fullscreen capture cannot have a parent or unsupported dependencies');
  check(obj.castshadow === undefined || obj.castshadow === false, 'fullscreen capture cannot cast shadows');
  check(obj.disablepropagation === undefined || obj.disablepropagation === false, 'unsupported fullscreen propagation state');
  check(obj.brightness === undefined || obj.brightness === 1, 'fullscreen capture requires unit brightness');
  check(obj.colorBlendMode === undefined || obj.colorBlendMode === 0, 'fullscreen capture requires the default color blend');
  check(obj.copybackground === undefined || obj.copybackground === true, 'unsupported fullscreen copybackground state');
  check(obj.solid === undefined || obj.solid === true, 'fullscreen capture requires solid output');
  check(obj.locktransforms === undefined || obj.locktransforms === true, 'fullscreen transforms must be locked');
  const visibility = obj.visible;
  const userVisibility = initialUserVisibility(visibility, io.properties);
  check(visibility === undefined || typeof visibility === 'boolean' ||
    userVisibility !== undefined ||
    (visibility && typeof visibility === 'object' && !Array.isArray(visibility) &&
      typeof visibility.value === 'boolean' && shaderScript(visibility) &&
      Object.keys(visibility).every(key => ['value', 'script', 'scriptproperties'].includes(key))),
    'unsupported fullscreen visibility');
  check(obj.alignment === undefined || obj.alignment === 'center', 'fullscreen alignment must be centered');
  function exactVector(raw, expected, label) {
    if (raw === undefined) return;
    check(Array.isArray(raw) || typeof raw === 'string', label + ' must be static');
    const value = io.vector(raw, []);
    check(value.length === expected.length && expected.every((n, index) => value[index] === n), label);
  }
  const { width, height, clearcolor } = sceneManifest, size = [width, height];
  const general = scene.general || {}, projection = general.orthogonalprojection;
  check(projection && (projection.auto === undefined || projection.auto === false) &&
    projection.width === width && projection.height === height && size.every(n => Number.isFinite(n) && n > 0 && n <= 1e6),
    'fullscreen capture requires an explicit orthographic projection');
  check(Array.isArray(clearcolor) && clearcolor[3] === 1 &&
    (general.clearenabled == null || general.clearenabled === true), 'fullscreen capture requires an opaque clear');
  if (general.clearcolor !== undefined) {
    const color = io.vector(general.clearcolor, []);
    check((Array.isArray(general.clearcolor) || typeof general.clearcolor === 'string') &&
      (color.length === 3 || (color.length === 4 && color[3] === 1)), 'fullscreen capture requires an opaque clear');
  }
  check(general.hdr === undefined || general.hdr === false, 'fullscreen capture requires an SDR view');
  check(general.cameraparallax === undefined || general.cameraparallax === false || sceneManifest.parallax,
    'unsupported fullscreen camera settings');
  const camera = scene.camera;
  let fixedCamera = true;
  if (camera) {
    function cameraVector(raw, fallback) {
      if (raw === undefined) return fallback;
      check(Array.isArray(raw) || typeof raw === 'string', 'fullscreen camera must be static');
      const result = io.vector(raw, []);
      check(result.length === 3 && result.every(Number.isFinite), 'invalid fullscreen camera vector');
      return result;
    }
    const eye = cameraVector(camera.eye, [0, 0, 0]);
    const center = cameraVector(camera.center, [0, 0, -1]);
    const up = cameraVector(camera.up, [0, 1, 0]);
    check(eye[0] === center[0] && eye[1] === center[1] && center[2] < eye[2] &&
      up[2] === 0 && Math.hypot(up[0], up[1]) >= 1e-9, 'out-of-plane fullscreen camera');
    fixedCamera = eye[0] === 0 && eye[1] === 0 && up[0] === 0 && up[1] > 0;
  }
  // Older stock previews retain an editor size alongside a zero origin. The
  // pinned fullscreen passthrough writes clip-space positions directly.
  const staticVector = raw => Array.isArray(raw) || typeof raw === 'string' ? io.vector(raw, []) : [];
  const origin = staticVector(obj.origin), storedSize = staticVector(obj.size);
  const legacy = isFullscreen(obj.image) && obj.locktransforms === undefined &&
    obj.copybackground === true && general.cameraparallax === false &&
    origin.length === 3 && origin.every(n => n === 0) &&
    storedSize.length === 2 && storedSize.every(n => Number.isFinite(n) && n > 0 && n <= 1e6);
  if (viewportCapture) {
    // The scalar-depth stock model captures the full frame before drawing the
    // effects back onto a centered quad at the saved XY scale.
    check(origin.length === 3 && origin.every(n => n === 0) && obj.size === undefined &&
      obj.locktransforms === undefined && obj.parallaxDepth === undefined,
      'unsupported stock viewport capture geometry');
    check(fixedCamera && !sceneManifest.parallax && !sceneManifest.cameraShake,
      'stock viewport capture requires a fixed camera');
    const scale = staticVector(obj.scale);
    check(scale.length === 3 && scale[0] > 0 && scale[1] > 0 && scale[2] === 1 &&
      Number.isFinite(width * scale[0]) && Number.isFinite(height * scale[1]),
      'stock viewport capture requires positive planar scale with unit Z');
  } else if (legacy) {
    check(obj.parallaxDepth !== undefined, 'legacy fullscreen capture requires stock parallax depth');
    exactVector(obj.parallaxDepth, [1, 1], 'legacy fullscreen capture requires stock parallax depth');
  } else {
    exactVector(obj.origin, [width / 2, height / 2, 0], 'fullscreen origin must be centered');
    exactVector(obj.size, size, 'fullscreen size must match the scene');
    exactVector(obj.parallaxDepth, [0, 0], 'fullscreen capture cannot use parallax');
  }
  exactVector(obj.angles, [0, 0, 0], 'fullscreen capture cannot rotate');
  if (!viewportCapture) exactVector(obj.scale, [1, 1, 1], 'fullscreen capture requires unit scale');
  exactVector(obj.color, [1, 1, 1], 'fullscreen capture requires white modulation');
  check(obj.alpha === undefined || obj.alpha === 1, 'fullscreen capture requires unit alpha');
  return { size, alpha: 1, color: [1, 1, 1], legacy, viewportCapture, userVisibility,
    screenSpace: !fixedCamera || !!sceneManifest.parallax || !!sceneManifest.cameraShake ||
      sceneManifest.cameraZoom !== undefined };
}
module.exports = { PINS, isKnown, isFullscreen, usesPlanarProjection, verifyGraph, validate, validateFullscreen };
