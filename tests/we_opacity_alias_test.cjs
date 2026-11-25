'use strict';

const assert = require('node:assert/strict');
const { openPackage } = require('../tools/we_package.cjs');
const { isKnown, verifyGraph } = require('../tools/we_opacity_alias.cjs');

const namespace = 'workshop/987654321';
const file = `effects/${namespace}/opacity/effect.json`;
const shader = `${namespace}/effects/opacity`;
const materialFile = `materials/${shader}.json`;
const fragment = `shaders/${shader}.frag`;
const vertex = `shaders/${shader}.vert`;
const effect = { version: 1, replacementkey: 'opacity', dependencies: [materialFile, vertex, fragment],
  passes: [{ material: materialFile }] };
const material = { passes: [{ shader, cullmode: 'nocull', depthtest: 'disabled', depthwrite: 'disabled', blending: 'normal' }] };

function fixture({ definition = effect, state = material } = {}) {
  const files = new Map([[file, JSON.stringify(definition)], [materialFile, JSON.stringify(state)],
    [fragment, '#include "common.h"\nvoid main() {}'], [vertex, 'void main() {}']]);
  return (name, limit) => {
    assert(files.has(name), name);
    const bytes = Buffer.from(files.get(name));
    assert(bytes.length <= limit);
    return bytes;
  };
}

assert(isKnown(file));
assert(!isKnown('effects/opacity/effect.json'));
assert(!isKnown('effects/workshop/../opacity/effect.json'));
assert.throws(() => verifyGraph(fixture(), file), /Unrecognized Workshop opacity shader stages/);
assert.throws(() => verifyGraph(fixture({ definition: { ...effect, fbos: [] } }), file), /effect graph/);
assert.throws(() => verifyGraph(fixture({ definition: { ...effect, passes: [...effect.passes, ...effect.passes] } }), file),
  /effect graph/);
assert.throws(() => verifyGraph(fixture({ state: { passes: [{ ...material.passes[0], blending: 'additive' }] } }), file),
  /material state/);
assert.throws(() => verifyGraph(fixture({ state: { passes: [{ ...material.passes[0], textures: ['override'] }] } }), file),
  /material state/);

// Optional checks against original packages without copying the authored assets.
for (const [env, authoredId, requiresExplicitMask] of [
  ['WE_OPACITY_LEGACY_PKG', '2499516781', true],
  ['WE_OPACITY_STOCK_COPY_PKG', '2818296808', false],
]) {
  if (!process.env[env]) continue;
  const pkg = openPackage(process.env[env], name => name);
  try {
    const authored = `workshop/${authoredId}`;
    const read = (name, limit) => {
      const bytes = pkg.read(name.replace(namespace, authored), limit);
      return name.endsWith('.json') ? Buffer.from(bytes.toString().replaceAll(authored, namespace)) : bytes;
    };
    assert.deepEqual(verifyGraph(read, file), { requiresExplicitMask });
    assert.throws(() => verifyGraph((name, limit) => {
      const bytes = read(name, limit);
      return name === vertex ? Buffer.concat([bytes, Buffer.from(' ')]) : bytes;
    }, file), /shader stages/);
  } finally {
    pkg.close();
  }
}

console.log('Workshop opacity alias checks passed');
