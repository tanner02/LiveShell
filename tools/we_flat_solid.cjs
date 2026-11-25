'use strict';
// Plain flat materials share a white pixel. Spatial effects use a generated
// fill at the authored extent for sampling and texture-resolution uniforms.
const LIMIT = 32 * 1024 * 1024;
function check(ok, why) { if (!ok) throw Error('Flat solid: ' + why); }
function object(v) { return v !== null && typeof v === 'object' && !Array.isArray(v); }
function keys(v, allowed) { return object(v) && Object.keys(v).every(k => allowed.includes(k)); }
function finite(v, low, high) { return typeof v === 'number' && Number.isFinite(v) && v >= low && v <= high; }
function createFlatSolidImporter(manifest, io, objects, parents, camera, layerLimit, alignments) {
  let whiteAsset;
  function add(obj, node, model, prepareEffects) {
    check(keys(model, ['material', 'solidlayer']) && Object.keys(model).length === 2 && model.solidlayer === true && typeof model.material === 'string' && model.material.length > 0, 'model must contain only material and solidlayer:true');
    const material = io.json(model.material);
    check(keys(material, ['passes']) && Array.isArray(material.passes) && material.passes.length === 1, 'exactly one plain material pass required');
    const pass = material.passes[0];
    check(keys(pass, ['shader', 'cullmode', 'depthtest', 'depthwrite', 'blending', 'combos']) && pass.shader === 'flat' && pass.cullmode === 'nocull' && pass.depthtest === 'disabled' && pass.depthwrite === 'disabled' && pass.blending === 'translucent', 'unsupported flat pass fields or state');
    if (pass.combos !== undefined) check(keys(pass.combos, ['VERTEXCOLOR']) && (!Object.hasOwn(pass.combos, 'VERTEXCOLOR') || pass.combos.VERTEXCOLOR === 0), 'only explicit numeric VERTEXCOLOR:0 is supported');
    for (const key of ['puppet', 'model', 'particle', 'sound', 'text', 'font', 'textures', 'usertextures', 'instance', 'combos', 'shader', 'material', 'rendertarget', 'renderTarget', 'passthrough', 'target', 'blending', 'blend', 'blendmode', 'animationlayers', 'config', 'vertexcolor', 'vertexcolors', 'geometry', 'vertices', 'indices']) check(obj[key] === undefined, 'unsupported object field ' + key);
    check(obj.effects === undefined || (Array.isArray(obj.effects) &&
      obj.effects.every(effect => object(effect) && typeof effect.file === 'string' && effect.file.length > 0)),
    'effects must be an array with a file for each effect');
    check(obj.anchor === undefined || obj.anchor === 'none', 'unsupported anchor');
    for (const key of ['castshadow', 'perspective', 'disablepropagation']) check(obj[key] === undefined || obj[key] === false, 'unsupported object state ' + key);
    function vector(raw, fallback, label) {
      const v = io.value(raw, fallback);
      check(Array.isArray(v) || typeof v === 'string', 'invalid ' + label);
      const result = io.vector(v, fallback);check(result.every(Number.isFinite), 'nonfinite ' + label);return result;
    }
    let nonunitZ = false, dynamicRotation = false;
    for (let at = node; at >= 0; at = parents[at]) {
      const ancestor = objects[at], angles = vector(ancestor.angles, [0, 0, 0], 'angles');
      const origin = vector(ancestor.origin, [0, 0, 0], 'origin'), scale = vector(ancestor.scale, [1, 1, 1], 'scale');
      // Each local quad stays at Z=0, including through its parent transforms.
      // Positive Z scale preserves that plane and does not change its XY projection.
      check(angles.length === 3 && angles[0] === 0 && angles[1] === 0 &&
        origin.length === 3 && origin[2] === 0 && scale.length === 3 && scale[2] > 0 &&
        !io.value(ancestor.perspective, false), 'out-of-plane object or ancestor');
      check(ancestor.anchor === undefined || ancestor.anchor === 'none', 'unsupported ancestor anchor');
      nonunitZ ||= scale[2] !== 1;
      const rotation = ancestor.angles;
      dynamicRotation ||= object(rotation) && ['script', 'animation', 'user'].some(key => Object.hasOwn(rotation, key));
    }
    check(!nonunitZ || !dynamicRotation, 'nonunit Z scale requires a static planar rotation chain');
    if (camera) {
      const eye = vector(camera.eye, [0, 0, 0], 'camera eye'), center = vector(camera.center, [0, 0, -1], 'camera center'), up = vector(camera.up, [0, 1, 0], 'camera up');
      check(eye.length === 3 && center.length === 3 && up.length === 3 && eye[0] === center[0] && eye[1] === center[1] && center[2] < eye[2] && up[2] === 0 && (up[0] !== 0 || up[1] !== 0), 'out-of-plane or invalid camera');
    }
    check(obj.size !== undefined && (!object(obj.size) || Object.keys(obj.size).every(k => k === 'value')), 'explicit static 2D size required');
    const size = vector(obj.size, [], 'size');check(size.length === 2 && size.every(n => finite(n, Number.MIN_VALUE, 1e6)), 'invalid explicit 2D size');
    const alpha = io.value(obj.alpha, 1);
    const color = obj.color === undefined ? [1, 1, 1] : vector(obj.color, [], 'color');
    check(finite(alpha, 0, 1) && color.length === 3 && color.every(n => finite(n, 0, 1)), 'invalid color or alpha');
    const pivot = alignments.get(obj.alignment ?? 'center');
    check(pivot, 'unsupported alignment');
    check(manifest.scene.layers.length < layerLimit, 'too many scene layers');
    const hasEffects = Boolean(obj.effects?.length);
    const copy = hasEffects && obj.copybackground === true;
    const generated = hasEffects && !copy && size.every(axis => Number.isInteger(axis) && axis <= 2048);
    let effects = [];
    if (hasEffects) {
      check(obj.copybackground === undefined || typeof obj.copybackground === 'boolean', 'invalid Copy Background setting');
      // Flat shaders can multiply the color before effects. A white, opaque base
      // has the same effect input regardless of where that multiplication occurs.
      check(generated || ((obj.alpha === undefined || obj.alpha === 1) && !object(obj.color) &&
        color.every(component => component === 1)), 'Tint requires a static opaque white fill');
      check((obj.brightness === undefined || obj.brightness === 1) &&
        (obj.colorBlendMode === undefined || obj.colorBlendMode === 0) &&
        (obj.clearalpha === undefined || obj.clearalpha === false), 'unsupported effect layer state');
      effects = prepareEffects(copy ? 'capture' : generated ? 'generated' : 'uniform');
    }
    const fresh = !copy && !generated && whiteAsset === undefined;
    const offset = fresh ? io.payload.reduce((n, bytes) => n + bytes.length, 0) : 0;
    check(!fresh || (manifest.assets.length < 1024 && offset + 4 <= LIMIT), 'asset or 32 MiB payload limit');
    const source = copy ? { source: 'composition' }
      : generated ? { source: 'solid' } : { asset: fresh ? manifest.assets.length : whiteAsset };
    const layer = { node, ...source, x: size[0] * pivot[0], y: size[1] * pivot[1], width: size[0], height: size[1],
      scaleX: 1, scaleY: 1, angle: 0, alpha, color, visible: true, blend: 'source-over', effects };
    // Publish the cache entry only after the layer and its effects are accepted.
    if (fresh) {
      manifest.assets.push({ name: 'flat-solid/white', width: 1, height: 1, offset, length: 4 });
      io.payload.push(Buffer.alloc(4, 255));
      whiteAsset = layer.asset;
    }
    manifest.scene.layers.push(layer);
    io.warn('Flat solid opt-in object ' + obj.id + (copy
      ? ': Copy Background with Tint uses a projected capture of earlier layers; native capture parity remains unverified.'
      : generated
      ? ': Local effects sample the generated fill at its authored size with live object color and opacity.'
      : ': declared flat pass normalized to a local axis rectangle with object color/alpha; uniform binding and vertex-generation fidelity remain unverified (implicit VERTEXCOLOR is not established).'));
    return layer;
  }
  return { add };
}
module.exports = { createFlatSolidImporter };
