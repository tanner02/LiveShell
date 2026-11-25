// Original offline-authored SceneScript hardware check. GPL-3.0.
'use strict';
const fs = require('node:fs');
const path = require('node:path');
const assert = require('node:assert/strict');

function pixels(width, height, paint) {
  const data = Buffer.alloc(width * height * 4);
  for (let y = 0; y < height; y++) for (let x = 0; x < width; x++) {
    const rgba = paint(x, y);
    for (let c = 0; c < 4; c++) data[(y * width + x) * 4 + c] = Math.round(Math.max(0, Math.min(255, rgba[c])));
  }
  return { width, height, data };
}
function makeDemo() {
  const background = pixels(320, 180, (x, y) => {
    const glow = Math.exp(-((x - 220) ** 2 / 14000 + (y - 65) ** 2 / 6000));
    const grid = x % 20 === 0 || y % 20 === 0 ? 3 : 0;
    const radius = Math.hypot((x - 160), (y - 90) * 1.9);
    const ring = Math.abs(radius - 72) < .7 || Math.abs(radius - 112) < .7 ? 5 : 0;
    const star = (x * 73 + y * 137) % 997 === 0 ? 18 : 0;
    return [5 + glow * 3 + grid + ring + star, 10 + glow * 14 + grid + ring + star,
      24 + glow * 22 + grid + ring * 2 + star, 255];
  });
  function shape(diamond) {
    return pixels(64, 64, (x, y) => {
      const u = (x + .5 - 32) / 30, v = (y + .5 - 32) / 30;
      const radius = diamond ? Math.abs(u) + Math.abs(v) : Math.hypot(u, v);
      const body = Math.max(0, Math.min(1, (.78 - radius) / .10));
      const glow = Math.exp(-Math.max(0, radius - .62) * 10) * .24;
      const rim = Math.exp(-(((radius - .61) / .045) ** 2));
      const light = 150 + 70 * Math.max(0, 1 - radius) + 35 * rim;
      return [light, light, light, 255 * Math.min(1, body * .83 + glow)];
    });
  }
  const images = [background, shape(true), shape(false)];
  let offset = 0;
  const assets = images.map((image, i) => {
    const asset = { name: ['authored/background', 'authored/diamond', 'authored/orb'][i],
      width: image.width, height: image.height, offset, length: image.data.length };
    offset += image.data.length; return asset;
  });
  const nodes = [{ id: 100, parent: -1, x: 160, y: 90, scaleX: 1, scaleY: 1, angle: 0, visible: true }];
  const layers = [{ node: 0, asset: 0, x: 0, y: 0, width: 320, height: 180,
    scaleX: 1, scaleY: 1, angle: 0, alpha: 1, color: [1, 1, 1], visible: true, blend: 'copy', effects: [] }];
  const specifications = [
    { phase: 0, speed: .62, radius: 72, height: 32, size: 49, hue: .51, asset: 1 },
    { phase: 2.2, speed: -.47, radius: 105, height: 47, size: 34, hue: .83, asset: 1 },
    { phase: 4.4, speed: .84, radius: 44, height: 23, size: 27, hue: .12, asset: 2 }
  ];
  specifications.forEach((spec, i) => {
    const node = i + 1;
    nodes.push({ id: 100 + node, parent: -1, x: 160 + spec.radius * Math.cos(spec.phase),
      y: 90 + spec.height * Math.sin(spec.phase), scaleX: 1, scaleY: 1, angle: 0, visible: true });
    layers.push({ node, asset: spec.asset, x: 0, y: 0, width: spec.size, height: spec.size,
      scaleX: 1, scaleY: 1, angle: 0, alpha: 1, color: [1, 1, 1], visible: true,
      blend: 'source-over', effects: [] });
  });
  const expressions = {
    origin: 'new Vec3(160+p.radius*Math.cos(a),90+p.height*Math.sin(a),0)',
    angles: 'new Vec3(0,0,WEMath.mix(-18,18,(Math.sin(a*.7)+1)/2)+t*p.speed*38)',
    scale: 'new Vec3(1+.17*Math.sin(a*1.7),1+.17*Math.sin(a*1.7),1)',
    alpha: '.65+.35*(Math.sin(a*1.9)+1)/2',
    color: 'WEColor.hsv2rgb(new Vec3(p.hue+.045*Math.sin(t*.25+p.phase),.66,.98))',
    visible: 'Math.sin(t*.6+p.phase)>-.995'
  };
  // Module bytes are shared; ModuleStore instantiates separate state per binding.
  const modules = Object.entries(expressions).map(([property, expression]) => ({
    name: 'authored/' + property + '.js',
    source: "import * as WEMath from 'WEMath';\nimport * as WEColor from 'WEColor';\n" +
      'export const scriptProperties=createScriptProperties()' +
      ['phase', 'speed', 'radius', 'height', 'hue'].map(name => '.addSlider({name:' + JSON.stringify(name) + ',value:1})').join('') +
      '.finish();\nlet t=0;\nfunction sample(){const p=scriptProperties,a=t*p.speed+p.phase;return ' + expression + ';}\n' +
      'export function init(value){t=0;return sample();}\n' +
      'export function update(value){t+=engine.frametime;return sample();}\n'
  }));
  const bindings = [];
  specifications.forEach((spec, i) => {
    for (const property of Object.keys(expressions)) bindings.push({ node: i + 1, owner: 'layer', property,
      module: 'authored/' + property + '.js', overrides: Object.fromEntries(
        ['phase', 'speed', 'radius', 'height', 'hue'].map(name => [name, { value: spec[name] }])) });
  });
  const objects = nodes.map((node, i) => ({ node: i, id: node.id, name: i ? 'Orbit ' + i : 'Authored grid',
    parent: -1, origin: [node.x, node.y, 0], scale: [1, 1, 1], angles: [0, 0, 0],
    visible: true, alpha: 1, color: [1, 1, 1], size: [layers[i].width, layers[i].height], nativeLayer: i }));
  const manifest = { version: 3, type: 'scene', title: 'SceneScript motion check (authored test)',
    width: 320, height: 180, assets, warnings: [], scene: { width: 320, height: 180,
      clearcolor: [0.02, 0.04, 0.09, 1], nodes, layers,
      scripting: { objects, modules, bindings, users: [], userProperties: {} } } };
  // Validate the native bridge's index, payload, and property contracts before writing.
  const allowed = new Set(Object.keys(expressions));
  for (const binding of bindings) {
    assert(allowed.has(binding.property) && binding.owner === 'layer');
    assert(nodes[binding.node] && modules.some(module => module.name === binding.module));
  }
  objects.forEach((object, i) => {
    assert.equal(object.node, i); assert.equal(layers[object.nativeLayer].node, i);
  });
  assets.forEach((asset, i) => assert.equal(asset.length, images[i].width * images[i].height * 4));
  const text = Buffer.from(JSON.stringify(manifest)), header = Buffer.alloc(12);
  header.write('LSWALL01'); header.writeUInt32LE(text.length, 8);
  const bundle = Buffer.concat([header, text, ...images.map(image => image.data)]);
  assert(bundle.length <= 1024 * 1024, 'Authored demo exceeds 1MiB');
  return { manifest, bundle };
}
if (require.main === module) {
  try {
    assert(process.argv.length === 3, 'Usage: node tools/make_scenescript_demo.cjs <out.lsw>');
    const out = path.resolve(process.argv[2]);
    assert(path.extname(out).toLowerCase() === '.lsw', 'Output must use .lsw extension');
    const { manifest, bundle } = makeDemo();
    fs.mkdirSync(path.dirname(out), { recursive: true });
    assert(!fs.existsSync(out) || !fs.lstatSync(out).isSymbolicLink(), 'Output cannot be a symlink');
    fs.writeFileSync(out, bundle);
    console.log(JSON.stringify({ out, bytes: bundle.length, title: manifest.title, bindings: manifest.scene.scripting.bindings.length }));
  } catch (error) { console.error(error.message); process.exitCode = 1; }
}
module.exports = { makeDemo };
