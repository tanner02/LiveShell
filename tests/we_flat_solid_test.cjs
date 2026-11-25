'use strict';
const assert = require('node:assert/strict');
const fs = require('node:fs'), path = require('node:path'), os = require('node:os');
const { spawnSync } = require('node:child_process');
const { buildScene } = require('../tools/we_scene.cjs');
const { importProject, safeName } = require('../tools/import_we.cjs');
const tint = require('../tools/we_tint.cjs');
let cases = 0;
const materialName = 'materials/util/solidlayer.json';
const model = { material: materialName, solidlayer: true };
const pass = { shader: 'flat', cullmode: 'nocull', depthtest: 'disabled', depthwrite: 'disabled', blending: 'translucent' };
function value(v, fallback) { return v === undefined ? fallback : v && typeof v === 'object' && !Array.isArray(v) && 'value' in v ? v.value : v; }
function number(v, fallback) { const n = Number(value(v, fallback)); assert(Number.isFinite(n)); return n; }
function vector(v, fallback) { v = value(v, fallback); const a = Array.isArray(v) ? v : typeof v === 'string' ? v.trim().split(/\s+/).map(Number) : fallback; assert(a && a.every(Number.isFinite)); return a; }
function solid(id, extra = {}) { return { id, image: 'solid.json', size: [240, 120], color: [.2, .4, .8], alpha: .6, ...extra }; }
function run(objects, opts = {}) {
  const warnings = [], reads = [], payload = opts.payload ? [opts.payload] : [];
  const manifest = { assets: opts.assets ? [...opts.assets] : [], scene: { width: 1920, height: 1080, layers: [] } };
  const files = { 'solid.json': model, [materialName]: { passes: [pass] }, ...opts.files };
  const io = { value, number, vector, safeName, payload, partial: !!opts.partial,
    flatSolids: Object.hasOwn(opts, 'flatSolids') ? opts.flatSolids : true,
    warn: s => warnings.push(s), json(name) { assert(Object.hasOwn(files, name), 'Unexpected JSON: ' + name); return files[name]; },
    read(name) { reads.push(name); throw Error('Unexpected asset: ' + name); },
    parseTexture() { throw Error('Flat solids must not parse textures'); },
    convertTextureFrames() { throw Error('Flat solids must not convert textures'); } };
  opts.capture?.(manifest, payload);
  buildScene({ objects, ...(opts.camera ? { camera: opts.camera } : {}), general: opts.general || {} }, manifest, io);
  return { manifest, payload, warnings, reads };
}
function reject(obj, opts = {}) {
  ++cases;
  let captured, capturedPayload;
  assert.throws(() => run([obj], { ...opts, capture: (m, p) => { captured = m; capturedPayload = p; } }));
  assert.equal(captured.assets.length, opts.assets?.length || 0);
  assert.equal(captured.scene.layers.length, 0);
  assert.equal(capturedPayload.length, opts.payload ? 1 : 0);
  const recovered = run([obj, solid(2)], { ...opts, partial: true });
  assert.equal(recovered.manifest.scene.layers.length, 1);
  assert.equal(recovered.manifest.scene.layers[0].node, 1);
  assert.equal(recovered.manifest.assets.length, 1);
  assert.equal(recovered.payload.length, 1);
  assert(recovered.warnings.some(s => s.includes('Omitted layer')));
}

const one = run([solid(1)]);
assert.equal(one.manifest.assets.length, 1); assert.equal(one.payload.length, 1);
assert.equal(one.manifest.assets[0].width, 1); assert.equal(one.manifest.assets[0].height, 1);
assert.equal(one.manifest.assets[0].length, 4); assert.equal(one.manifest.assets[0].offset, 0);
assert.deepEqual(one.payload[0], Buffer.from([255, 255, 255, 255]));
assert.equal(one.manifest.scene.layers[0].width, 240); assert.equal(one.manifest.scene.layers[0].height, 120);
assert.equal(one.manifest.scene.layers[0].blend, 'source-over'); assert.equal(one.manifest.scene.layers[0].alpha, .6);
assert.deepEqual(one.manifest.scene.layers[0].color, [.2, .4, .8]); assert.deepEqual(one.reads, []);
assert(one.warnings.some(s => /fidelity.*unverified|unverified.*fidelity/i.test(s))); ++cases;
const defaults = run([
  solid(1, { color: undefined }), solid(2, { alpha: undefined }),
  solid(3, { color: undefined, alpha: undefined }),
]);
assert.deepEqual(defaults.manifest.scene.layers.map(({ color, alpha }) => [color, alpha]), [
  [[1, 1, 1], .6], [[.2, .4, .8], 1], [[1, 1, 1], 1],
]); ++cases;
const tintEffect = { file: tint.file, passes: [{ constantshadervalues: { color: '0.9 0.5 0.25' } }] };
const verifyTint = tint.verifyGraph;
tint.verifyGraph = () => ({ maskReplacesOpacity: false });
try {
  const source = solid(1, { alignment: 'left', copybackground: true, color: undefined, alpha: undefined,
    scale: [.25, 1, 1], effects: [tintEffect] });
  const result = run([source, { ...source, id: 2, copybackground: false, alignment: 'top' }]);
  const [capture, flat] = result.manifest.scene.layers;
  assert.equal(result.manifest.version, 120);
  assert.deepEqual([capture.source, capture.asset, capture.x, capture.y], ['composition', undefined, 120, 0]);
  assert.equal(result.manifest.scene.nodes[0].scaleX, .25);
  assert.deepEqual([flat.source, flat.asset, flat.x, flat.y], ['solid', undefined, 0, -60]);
  assert.deepEqual(capture.effects, [{ type: 'tint', blendMode: 30, color: [.9, .5, .25], opacity: 1,
    opaqueNormal: true, mask: -1, maskUvScale: [1, 1] }]);
  assert.deepEqual(flat.effects, capture.effects);
  assert.equal(result.manifest.assets.length, 0);
  assert.deepEqual(result.reads, []);
  assert.equal(run([source]).manifest.assets.length, 0);
  assert.equal(run([{ ...source, effects: [{ ...tintEffect, visible: false }] }]).manifest.version, 19);
  ++cases;
  reject({ ...source, alpha: .5 });
  reject({ ...source, color: [1, .5, 1] });
  reject({ ...source, effects: [tintEffect, { ...tintEffect, passes: [{ combos: { BAD: 1 } }] }] });
  const coloredTint = run([{ ...source, copybackground: false, color: [1, .5, 1], alpha: .25 }]);
  assert.equal(coloredTint.manifest.scene.layers[0].source, 'solid');
  assert.deepEqual(coloredTint.manifest.scene.layers[0].color, [1, .5, 1]);
  assert.equal(coloredTint.manifest.scene.layers[0].alpha, .25); ++cases;
  const oversizedTint = run([{ ...source, size: [4096, 500], copybackground: false }]);
  assert.equal(oversizedTint.manifest.version, 28);
  assert.equal(oversizedTint.manifest.scene.layers[0].asset, 0); ++cases;
  reject({ ...source, size: [4096, 500], copybackground: false, color: [1, .5, 1] });
  reject({ ...source, copybackground: false, effects: [{ ...tintEffect, passes: [{ textures: [null, 'mask'] }] }] });
} finally {
  tint.verifyGraph = verifyTint;
}
const spin = { file: 'effects/spin/effect.json' };
const spatial = run([
  solid(1, { size: [8, 12], effects: [spin] }),
  solid(2, { size: [8, 12], effects: [spin] }),
  solid(3),
  solid(4, { size: [8, 14], effects: [spin] }),
]);
assert.deepEqual(spatial.manifest.scene.layers.map(({ source, asset, width, height }) => [source, asset, width, height]),
  [['solid', undefined, 8, 12], ['solid', undefined, 8, 12], [undefined, 0, 240, 120], ['solid', undefined, 8, 14]]);
assert.equal(spatial.manifest.version, 120);
assert.deepEqual(spatial.manifest.assets.map(({ width, height, offset, length }) => [width, height, offset, length]), [[1, 1, 0, 4]]);
assert.deepEqual(spatial.payload, [Buffer.alloc(4, 255)]);
const generatedOnly = run([solid(1, { size: [8, 12], effects: [spin] })]);
assert.deepEqual(generatedOnly.manifest.assets, []);
assert.deepEqual(generatedOnly.payload, []);
assert.equal(spatial.manifest.scene.layers[0].effects[0].type, 'spin');
assert.deepEqual(spatial.manifest.scene.layers[0].color, [.2, .4, .8]);
assert.equal(spatial.manifest.scene.layers[0].alpha, .6);
++cases;
assert.equal(run([solid(1, { effects: [{ file: 'effects/pulse/effect.json' }] })]).manifest.scene.layers[0].effects.length, 0);
reject(solid(1, { size: [2049, 12], effects: [spin] }));
reject(solid(1, { size: [8, 12.5], effects: [spin] }));
reject(solid(1, { effects: [{ file: 'missing-effect.json' }] }));
const ordered = run([solid(1, { parent: 2, dependencies: [3], origin: [5, 6, 0], angles: [0, 0, .5] }),
  { id: 2, origin: [10, 20, 0], scale: [2, 3, 1] }, solid(3, { alpha: 0, color: [0, 1, 0], visible: false })]);
assert.deepEqual(ordered.manifest.scene.layers.map(l => l.node), [2, 0]);
assert.equal(ordered.manifest.scene.nodes[0].parent, 1); assert.equal(ordered.manifest.scene.nodes[0].x, 5);
assert.equal(ordered.manifest.scene.nodes[1].scaleY, 3); assert.equal(ordered.manifest.scene.nodes[2].visible, false);
assert.equal(ordered.manifest.assets.length, 1); assert.equal(ordered.payload.length, 1);
assert(ordered.manifest.scene.layers.every(l => l.asset === 0)); ++cases;
const planarHierarchy = [solid(1, { parent: 2, angles: [0, 0, .2], origin: [16, 20, 0],
  scale: [1.5, 2, 1], effects: [spin] }), { id: 2, origin: [35, 45, 0], scale: [3, .5, 1] }];
const scaledDepth = planarHierarchy.map((node, i) => ({ ...node, scale: [...node.scale.slice(0, 2), i ? .25 : 16] }));
assert.deepEqual(run(scaledDepth).manifest, run(planarHierarchy).manifest); ++cases;
const drivenAngles = { value: [0, 0, .2], script: 'export function update(value) { value.x = 12; return value; }' };
assert.throws(() => run([{ ...scaledDepth[0], angles: drivenAngles }, scaledDepth[1]]), /static planar rotation chain/);
assert.throws(() => run([scaledDepth[0], { ...scaledDepth[1], angles: drivenAngles }]), /static planar rotation chain/);
const wrapped = run([solid(1, { size: { value: '1000000 1' }, color: { value: '1 0 .5' }, alpha: { value: 1 }, anchor: 'none', effects: [] })],
  { files: { [materialName]: { passes: [{ ...pass, combos: { VERTEXCOLOR: 0 } }] } } });
assert.equal(wrapped.manifest.scene.layers[0].width, 1000000); assert.deepEqual(wrapped.manifest.scene.layers[0].color, [1, 0, .5]); ++cases;
for (const extra of [
  { size: undefined }, { size: [0, 1] }, { size: [-1, 1] }, { size: [1, 2, 3] }, { size: [1000001, 1] }, { size: [Infinity, 1] }, { size: null }, { size: true }, { size: { value: [2, 3], user: 'box' } },
  { color: null }, { color: { value: undefined } }, { color: [1, 1] }, { color: [1, 1, 1, 1] }, { color: [-.1, 0, 0] }, { color: [0, 1.1, 0] }, { color: [0, NaN, 0] },
  { alpha: null }, { alpha: { value: undefined } }, { alpha: -.1 }, { alpha: 1.1 }, { alpha: Infinity }, { alpha: NaN }, { alpha: '0.5' }, { alpha: true },
  { effects: [{ visible: false }] }, { instance: {} }, { textures: [] }, { usertextures: [] }, { combos: {} },
  { anchor: 'topleft' }, { alignment: 'unknown' }, { perspective: true }, { angles: [.1, 0, 0] }, { angles: [0, .1, 0] }, { origin: [0, 0, 1] }, { scale: [1, 1, 0] }, { scale: [1, 1, -2] },
  { rendertarget: 'x' }, { renderTarget: true }, { passthrough: true }, { castshadow: true }, { blending: 'additive' }, { animationlayers: [] }, { config: { passthrough: true } }, { vertexcolor: [1, 0, 0] }, { vertexcolors: [] }, { geometry: {} }, { vertices: [] }, { indices: [] }
]) reject(solid(1, extra));
for (const change of [
  p => { p.shader = 'genericimage'; }, p => { p.shader = 'Flat'; }, p => { delete p.shader; },
  p => { p.cullmode = 'back'; }, p => { delete p.cullmode; }, p => { p.depthtest = true; }, p => { delete p.depthtest; },
  p => { p.depthwrite = 'enabled'; }, p => { delete p.depthwrite; }, p => { p.blending = 'normal'; }, p => { delete p.blending; },
  p => { p.textures = []; }, p => { p.rendertarget = 'x'; }, p => { p.usertextures = []; }, p => { p.constantshadervalues = {}; },
  p => { p.combos = { VERTEXCOLOR: 1 }; }, p => { p.combos = { VERTEXCOLOR: '0' }; }, p => { p.combos = { VERTEXCOLOR: false }; },
  p => { p.combos = { OTHER: 0 }; }, p => { p.combos = []; }, p => { p.combos = null; }
]) {
  const changed = { ...pass }; change(changed);
  // The bad model uses its own material so the second layer can prove recovery.
  reject(solid(1, { image: 'bad.json' }), { files: { 'bad.json': { ...model, material: 'bad-material.json' }, 'bad-material.json': { passes: [changed] } } });
}
for (const bad of [{ ...model, solidlayer: false }, { ...model, solidlayer: 1 }, { material: materialName },
  { ...model, puppet: true }, { ...model, passthrough: true }, { ...model, rendertarget: 'x' }, { ...model, extra: true }])
  reject(solid(1, { image: 'bad.json' }), { files: { 'bad.json': bad } });
for (const bad of [null, [], { passes: null }, { passes: [null] }, { passes: [] }, { passes: [pass, pass] }, { passes: [pass], textures: [] }, { passes: [pass], extra: true }])
  reject(solid(1, { image: 'bad.json' }), { files: { 'bad.json': { ...model, material: 'bad-material.json' }, 'bad-material.json': bad } });
for (const ancestor of [{ angles: [.1, 0, 0] }, { perspective: true }, { origin: [0, 0, 1] }, { scale: [1, 1, 0] }, { anchor: 'topleft' }]) {
  assert.throws(() => run([solid(1, { parent: 2 }), { id: 2, ...ancestor }])); ++cases;
}
for (const camera of [{ eye: [1, 0, 0], center: [0, 0, -1], up: [0, 1, 0] }, { eye: [0, 0, 0], center: [0, 0, -1], up: [0, 1, .1] }, { center: [0, 0, 1] }, { up: [0, 0, 0] }]) {
  assert.throws(() => run([solid(1)], { camera })); ++cases;
}
const rollback = run([solid(1, { alpha: 2 }), solid(2), solid(3, { alpha: -1 }), solid(4)], { partial: true });
assert.deepEqual(rollback.manifest.scene.layers.map(l => l.node), [1, 3]);
assert.equal(rollback.manifest.assets.length, 1); assert.equal(rollback.payload.length, 1); ++cases;
const prior = Buffer.alloc(8, 9), appended = run([solid(1)], { payload: prior });
assert.equal(appended.manifest.assets[0].offset, 8); assert.equal(appended.payload[0], prior); ++cases;
assert.equal(run(Array.from({ length: 128 }, (_, id) => solid(id))).manifest.scene.layers.length, 128);
assert.equal(run(Array.from({ length: 256 }, (_, id) => solid(id))).manifest.version, 86);
assert.equal(run(Array.from({ length: 257 }, (_, id) => solid(id))).manifest.version, 92);
assert.equal(run(Array.from({ length: 512 }, (_, id) => solid(id))).manifest.scene.layers.length, 512);
assert.throws(() => run(Array.from({ length: 513 }, (_, id) => solid(id))), /Too many scene nodes/); ++cases;
assert.equal(run([solid(1)], { assets: Array.from({ length: 1023 }, () => ({})) }).manifest.assets.length, 1024);
assert.throws(() => run([solid(1)], { assets: Array.from({ length: 1024 }, () => ({})) }), /asset/i); ++cases;
assert.equal(run([solid(1)], { payload: Buffer.alloc(32 * 1024 * 1024 - 4) }).payload.length, 2);
assert.throws(() => run([solid(1)], { payload: Buffer.alloc(32 * 1024 * 1024) }), /budget|payload/i); ++cases;
for (const flatSolids of [false, undefined]) {
  assert.throws(() => run([solid(1)], { flatSolids }), /Unsupported material shader flat/i);
  const legacy = run([solid(1)], { flatSolids, partial: true });
  assert.equal(legacy.manifest.assets.length, 0); assert.equal(legacy.manifest.scene.layers.length, 0);
  assert.equal(legacy.payload.length, 0); assert(!legacy.warnings.some(s => /fidelity/i.test(s))); ++cases;
}

const root = fs.mkdtempSync(path.join(os.tmpdir(), 'liveshell-flat-solids-'));
try {
  const projectDir = path.join(root, 'project'); fs.mkdirSync(projectDir);
  fs.mkdirSync(path.join(projectDir, 'materials', 'util'), { recursive: true });
  fs.writeFileSync(path.join(projectDir, 'project.json'), JSON.stringify({ type: 'scene', file: 'scene.json', title: 'Authored flat solids' }));
  fs.writeFileSync(path.join(projectDir, 'scene.json'), JSON.stringify({ general: { orthogonalprojection: { width: 1920, height: 1080 } }, objects: [solid(1), solid(2)] }));
  fs.writeFileSync(path.join(projectDir, 'solid.json'), JSON.stringify(model));
  fs.writeFileSync(path.join(projectDir, materialName), JSON.stringify({ passes: [pass] }));
  const imported = importProject(projectDir, { flatSolids: true, scratchRoot: root });
  assert.equal(imported.manifest.assets.length, 1); assert.equal(imported.manifest.scene.layers.length, 2);
  assert.deepEqual(imported.bundle.subarray(-4), Buffer.from([255, 255, 255, 255]));
  assert(imported.manifest.warnings.some(s => /fidelity.*unverified|unverified.*fidelity/i.test(s))); ++cases;
  assert.throws(() => importProject(projectDir, { scratchRoot: root }), /Unsupported material shader flat/i);
  assert.throws(() => importProject(projectDir, { flatSolids: false, scratchRoot: root }), /Unsupported material shader flat/i); ++cases;
  for (const flatSolids of [null, 0, 1, 'true', 'false', {}, []]) {
    assert.throws(() => importProject(projectDir, { flatSolids, scratchRoot: root }), /flatSolids/i); ++cases;
  }
  const cli = path.resolve(__dirname, '../tools/import_we.cjs'), out = path.join(root, 'solid.lsw');
  const result = spawnSync(process.execPath, [cli, projectDir, '--out', out, '--flat-solids'], { encoding: 'utf8' });
  assert.equal(result.status, 0, result.stderr); assert(fs.existsSync(out));
  const report = JSON.parse(fs.readFileSync(out + '.report.json', 'utf8'));
  assert.equal(report.assets.length, 1); assert(report.warnings.some(s => /fidelity.*unverified|unverified.*fidelity/i.test(s))); ++cases;
  const badOut = path.join(root, 'bad.lsw');
  const invalid = spawnSync(process.execPath, [cli, projectDir, '--out', badOut, '--flat-solids=false'], { encoding: 'utf8' });
  assert.equal(invalid.status, 1); assert(!fs.existsSync(badOut)); ++cases;
  assert(!fs.readdirSync(root).some(n => n.startsWith('we-import-'))); ++cases;
  console.log('we_flat_solid PASS cases=' + cases + ' opt_in=PASS strict_subset=PASS rollback=PASS limits=PASS api_cli=PASS');
} finally { fs.rmSync(root, { recursive: true, force: true }); }
