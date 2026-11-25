'use strict';

const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const { openPackage } = require('../tools/we_package.cjs');
const ripple = require('../tools/we_waterripple.cjs');

const { file, verifyGraph, verifyWhite, normalize, white, normal } = ripple;
const current = { dialect: 'current' };
const legacy = { dialect: 'legacy' };
const transitional = { dialect: 'transitional' };

const defaults = normalize({ file }, current);
assert.deepEqual(defaults, {
  options: {
    type: 'waterripple', reverseScroll: false, specular: false, perspective: false,
    animationSpeed: .15, scale: 1, scrollSpeed: 0, direction: 0, ratio: 1, strength: .1,
    specularPower: 1, specularStrength: 1, specularColor: [1, 1, 1],
    points: [[0, 0], [1, 0], [1, 1], [0, 1]],
  },
  maskTexture: null, normalTexture: normal, maskCoordinates: 'identity',
});
assert.deepEqual(normalize({ file }, legacy), {
  ...defaults, options: { ...defaults.options, reverseScroll: true }, maskTexture: white, maskCoordinates: 'mask',
});
assert.deepEqual(normalize({ file }, transitional), { ...defaults, maskTexture: white, maskCoordinates: 'mask' });

const oldPass = {
  textures: [null, 'effects/replacement.tex', 'masks/legacy'],
  constantshadervalues: {
    ui_editor_properties_animation_speed: { value: ' .2 ' }, ui_editor_properties_ripple_scale: .3,
    ui_editor_properties_scroll_speed: .4, ui_editor_properties_scroll_direction: -Math.PI / 2,
    ui_editor_properties_ratio: .5, ui_editor_properties_ripple_strength: .06,
  },
};
assert.deepEqual(normalize({ file, passes: [oldPass] }, legacy), {
  options: { ...defaults.options, reverseScroll: true, animationSpeed: .2, scale: .3, scrollSpeed: .4,
    direction: -Math.PI / 2, ratio: .5, strength: .06 },
  normalTexture: 'effects/replacement', maskTexture: 'masks/legacy', maskCoordinates: 'mask',
});

const newerPass = {
  textures: [null, { name: 'masks/waterwaves_mask_50a2d6b0' }, 'effects/replacement'],
  constantshadervalues: { animationspeed: .2, scale: .3, scrollspeed: .4, scrolldirection: -Math.PI / 2,
    ratio: .5, ripplestrength: .06 },
};
const source = { file, passes: [newerPass] };
const projected = normalize({ ...source, passes: [{ ...newerPass, combos: { MASK: '1', PERSPECTIVE: 1, SPECULAR: '1' },
  constantshadervalues: { ...newerPass.constantshadervalues, point0: '.1 .2', point2: [.9, .8],
    ripplespecularpower: 2, ripplespecularstrength: .5, ripplespecularcolor: '.7 .8 1' },
}] }, current);
assert.equal(projected.maskTexture, 'masks/waterwaves_mask_50a2d6b0');
assert.equal(projected.normalTexture, 'effects/replacement');
assert.equal(projected.maskCoordinates, 'normal');
assert.deepEqual(projected.options, {
  ...defaults.options, perspective: true, specular: true, animationSpeed: .2, scale: .3,
  scrollSpeed: .4, direction: -Math.PI / 2, ratio: .5, strength: .06, specularPower: 2,
  specularStrength: .5, specularColor: [.7, .8, 1], points: [[.1, .2], [1, 0], [.9, .8], [0, 1]],
});
assert.equal(normalize(source, transitional).maskCoordinates, 'mask');
assert.equal(normalize({ ...source, passes: [{ ...newerPass, combos: { MASK: 0 } }] }, current).maskTexture, null);
assert.equal(normalize({ ...source, visible: false }, current), null);

const visible = { value: false, user: 'effectToggle' };
const animationspeed = { value: .07, user: 'speed' };
const ripplestrength = { value: .17, script: 'export function applyUserProperties() {}' };
const wrapped = { file, visible, passes: [{ constantshadervalues: { animationspeed, ripplestrength } }] };
let settings;
const bound = normalize(wrapped, current, value => { settings = value; });
assert.equal(bound.options.visible, false);
assert.equal(bound.options.animationSpeed, .07);
assert.equal(bound.options.strength, .17);
assert.deepEqual(settings, { savedVisibility: false, bindings: [
  { key: 'visible', property: 'visible', setting: visible },
  { key: 'animationspeed', property: 'animationSpeed', setting: animationspeed },
  { key: 'ripplestrength', property: 'strength', setting: ripplestrength },
] });

for (const [pass, graph, reason] of [
  [{ combos: { MASK: 1 } }, current, /requires a mask texture/],
  [{ combos: { SPECULAR: { value: 0 } } }, current, /must be 0 or 1/],
  [{ combos: { PERSPECTIVE: 1 } }, legacy, /unsupported field PERSPECTIVE/],
  [{ combos: { MASK: 1 } }, transitional, /unsupported field MASK/],
  [{ textures: ['reference'] }, current, /framebuffer texture override/],
  [{ textures: [null, 'masks/../escape'] }, current, /asset texture name/],
  [{ textures: [null, '_rt_dynamic'] }, current, /asset texture name/],
  [{ textures: [null, { name: 'mask', user: 'pickMask' }] }, current, /unsupported field user/],
  [{ constantshadervalues: { ripplestrength: 99 } }, current, /finite number/],
  [{ constantshadervalues: { ratio: NaN } }, current, /finite number/],
  [{ constantshadervalues: { scale: { user: 'size' } } }, current, /needs a saved value/],
  [{ constantshadervalues: { point1: [1, 2, 3] } }, current, /2 components/],
  [{ constantshadervalues: { ripplespecularcolor: [1, 1, Infinity] } }, current, /finite number/],
  [{ constantshadervalues: { ripplestrength: .1 } }, legacy, /unsupported field ripplestrength/],
  [{ target: '_rt_custom' }, current, /unsupported field target/],
]) assert.throws(() => normalize({ file, passes: [pass] }, graph), reason);

assert.throws(() => normalize({ file, passes: [{}, {}] }, current), /one built-in pass/);
assert.throws(() => verifyGraph(() => Buffer.from('{}')), /unrecognized graph member/);
assert.throws(() => verifyWhite(() => Buffer.from('replacement')), /unrecognized default white texture/);

const assetsRoot = process.argv[2];
const workshopRoot = process.argv[3];
if (assetsRoot) {
  const readInstalled = name => fs.readFileSync(path.join(assetsRoot, name));
  assert.deepEqual(verifyGraph(readInstalled), current);
  verifyWhite(readInstalled);
  for (const changed of ['materials/effects/waterripple.json', 'shaders/effects/waterripple.vert',
    'shaders/effects/waterripple.frag', 'shaders/common.h', 'shaders/common_perspective.h']) {
    assert.throws(() => verifyGraph(name => name === changed ? Buffer.from('changed') : readInstalled(name)),
      error => error.message.includes('unrecognized graph member ' + changed));
  }
  if (workshopRoot) {
    for (const [id, graph, count] of [
      ['1521443136', legacy, 8], ['2216599694', transitional, 2], ['3045632774', current, 2],
      ['3163060610', current, 3], ['3257043844', current, 10],
    ]) {
      const archive = openPackage(path.join(workshopRoot, id, 'scene.pkg'), name => name);
      try {
        const read = (name, limit) => archive.read(name, limit) ?? readInstalled(name);
        assert.deepEqual(verifyGraph(read), graph, id);
        const scene = JSON.parse(read('scene.json', 4 * 1024 * 1024));
        const effects = scene.objects.flatMap(object => object.effects ?? []).filter(effect => effect.file === file);
        assert.equal(effects.length, count, id);
        for (const effect of effects) {
          const stage = normalize(effect, graph);
          assert.equal(stage.normalTexture, normal, id);
          if (stage.maskTexture === white) verifyWhite(read);
          else if (stage.maskTexture) assert.ok(read('materials/' + stage.maskTexture + '.tex', 4 * 1024 * 1024));
        }
      } finally {
        archive.close();
      }
    }
  }
}

console.log('Water Ripple source and normalization checks passed.');
