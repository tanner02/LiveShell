'use strict';

const { createHash } = require('node:crypto');

const workshopOpacity = /^effects\/(workshop\/[0-9]{1,20})\/opacity\/effect\.json$/;
const maxFileBytes = 16 * 1024;
const vertexHash = '45803f340c80659ca4726cdea107eb017e7638a64a1b9ff7d30093d1938a738e';
// The Workshop legacy shader samples slot 1 unconditionally. The stock shader
// skips that sample when MASK is disabled. Both have the same vertex stage and
// multiply sampled alpha by the mask's red channel and g_UserAlpha.
const profiles = new Map([
  ['ca981b546b4661f4b0bc3e25aeaee2b422edf5b7ab3a54715a7002d4fb289c02',
    Object.freeze({ requiresExplicitMask: true })],
  ['418d565af5509983802c17d1ed901b24b02a6aa8183396cc511ff5f5eefbeb47',
    Object.freeze({ requiresExplicitMask: false })],
]);

function isKnown(file) {
  return typeof file === 'string' && workshopOpacity.test(file);
}

function record(value, keys) {
  return value !== null && typeof value === 'object' && !Array.isArray(value) &&
    Object.keys(value).every(key => keys.includes(key));
}

function singlePass(value) {
  return Array.isArray(value.passes) && value.passes.length === 1 ? value.passes[0] : null;
}

function verifyGraph(read, file) {
  const match = typeof file === 'string' && workshopOpacity.exec(file);
  if (!match) throw Error('Invalid Workshop opacity effect path');
  const shader = `${match[1]}/effects/opacity`;
  const materialFile = `materials/${shader}.json`;
  const vertex = `shaders/${shader}.vert`;
  const fragment = `shaders/${shader}.frag`;
  const json = name => JSON.parse(read(name, maxFileBytes).toString('utf8'));
  const hash = name => createHash('sha256').update(read(name, maxFileBytes)).digest('hex');
  const effect = json(file);
  const effectKeys = ['dependencies', 'description', 'group', 'name', 'passes', 'preview', 'replacementkey', 'version'];
  const dependencies = effect?.dependencies;
  const pass = record(effect, effectKeys) && singlePass(effect);
  if (!record(pass, ['material']) || pass.material !== materialFile ||
      effect.replacementkey !== 'opacity' || effect.version !== 1 ||
      !Array.isArray(dependencies) || dependencies.length !== 3 ||
      ![materialFile, vertex, fragment].every(name => dependencies.includes(name))) {
    throw Error('Unsupported Workshop opacity effect graph');
  }

  const material = json(materialFile);
  const state = record(material, ['passes']) && singlePass(material);
  if (!record(state, ['blending', 'cullmode', 'depthtest', 'depthwrite', 'shader']) ||
      state.shader !== shader || state.blending !== 'normal' || state.cullmode !== 'nocull' ||
      state.depthtest !== 'disabled' || state.depthwrite !== 'disabled') {
    throw Error('Unsupported Workshop opacity material state');
  }

  // The pinned stages have no includes, so adjacent headers cannot affect them.
  const profile = profiles.get(hash(fragment));
  if (!profile || hash(vertex) !== vertexHash) throw Error('Unrecognized Workshop opacity shader stages');
  return profile;
}

module.exports = { isKnown, verifyGraph };
