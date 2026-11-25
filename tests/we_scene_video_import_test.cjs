'use strict';
const assert = require('node:assert/strict');
const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');
const { spawnSync } = require('node:child_process');
const { test } = require('node:test');
const { importProject, parseTexture } = require('../tools/import_we.cjs');

function texture(clip, width = 24, height = 48) {
  const header = Buffer.alloc(87);
  header.write('TEXV0005\0TEXI0001\0');
  header.write('TEXB0003\0', 46);
  for (const [offset, word] of [[22, 34], [26, width], [30, height], [34, width], [38, height],
    [55, 1], [59, 0xffffffff], [63, 1], [67, width], [71, height], [83, clip.length]]) {
    header.writeUInt32LE(word, offset);
  }
  return Buffer.concat([header, clip]);
}

function ffmpeg(args, input) {
  const windows = process.platform === 'win32';
  const result = spawnSync(windows ? 'wsl.exe' : 'ffmpeg', windows ? ['--exec', 'ffmpeg', ...args] : args, {
    input, maxBuffer: 1024 * 1024, timeout: 10000, windowsHide: true,
  });
  assert.equal(result.status, 0, String(result.stderr || result.error));
  return result.stdout;
}

function encodeClip(width, height, fps, colors) {
  const frames = Buffer.concat(colors.map(color => Buffer.alloc(width * height * 3).fill(Buffer.from(color))));
  return ffmpeg(['-v', 'error', '-nostdin', '-f', 'rawvideo', '-pixel_format', 'rgb24', '-video_size',
    `${width}x${height}`, '-framerate', String(fps), '-i', 'pipe:0', '-c:v', 'libx264', '-threads:v', '1',
    '-pix_fmt', 'yuv420p', '-movflags', 'frag_keyframe+empty_moov', '-f', 'mp4', 'pipe:1'], frames);
}

test('planar image layers share their authored TEX video, packed after the raster assets', t => {
  const scratch = fs.mkdtempSync(path.join(os.tmpdir(), 'we-scene-video-test-'));
  t.after(() => fs.rmSync(scratch, { recursive: true }));
  const project = path.join(scratch, 'project');
  fs.mkdirSync(path.join(project, 'materials'), { recursive: true });
  const write = (name, content) => fs.writeFileSync(path.join(project, name), content);
  const clip = ffmpeg(['-v', 'error', '-nostdin', '-f', 'lavfi', '-i', 'testsrc2=size=24x48:rate=24',
    '-frames:v', '6', '-c:v', 'libx264', '-threads:v', '1', '-movflags', 'frag_keyframe+empty_moov', '-f', 'mp4', 'pipe:1']);
  const original = texture(clip);
  assert.throws(() => parseTexture(original), /Video texture unsupported/);
  assert.throws(() => parseTexture(original.subarray(0, -1), { sceneVideo: true }), /video size/);
  write('materials/video.tex', original);
  write('project.json', JSON.stringify({ type: 'scene', file: 'scene.json' }));
  write('scene.json', JSON.stringify({ general: { orthogonalprojection: { width: 320, height: 180 } },
    objects: [{ id: 1, image: 'model.json' }, { id: 2, image: 'model.json', size: [48, 96] }] }));
  write('model.json', JSON.stringify({ material: 'material.json' }));
  write('material.json', JSON.stringify({ passes: [{ shader: 'genericimage2', textures: ['video'] }] }));
  const { bundle, manifest } = importProject(project, { scratchRoot: scratch });
  const [asset] = manifest.assets;
  const [track] = manifest.scene.videos;
  assert.equal(manifest.version, 153);
  assert.equal(manifest.assets.length, 1);
  assert.equal(manifest.scene.videos.length, 1);
  assert.deepEqual(manifest.scene.layers.map(({ asset, width, height }) => [asset, width, height]), [
    [0, 24, 48], [0, 48, 96],
  ]);
  assert.equal(asset.role, 'scene-video');
  assert.deepEqual([track.asset, track.offset, track.width, track.height, track.fps, track.frames.length],
    [0, asset.length, 24, 48, 24, 6]);
  const start = 12 + bundle.readUInt32LE(8);
  let offset = track.offset;
  for (const length of track.frames) {
    assert.equal(bundle.readUInt16BE(start + offset), 0xffd8);
    assert.equal(bundle.readUInt16BE(start + offset + length - 2), 0xffd9);
    offset += length;
  }
  assert.equal(track.length, offset - track.offset);
  assert.equal(bundle.length, start + offset);
});

test('custom base materials and effects bind TEX videos as color samplers', t => {
  const scratch = fs.mkdtempSync(path.join(os.tmpdir(), 'we-shader-video-test-'));
  t.after(() => fs.rmSync(scratch, { recursive: true }));
  const project = path.join(scratch, 'project');
  function write(name, value) {
    const file = path.join(project, name);
    fs.mkdirSync(path.dirname(file), { recursive: true });
    fs.writeFileSync(file, typeof value === 'string' || Buffer.isBuffer(value) ? value : JSON.stringify(value));
  }
  const base = encodeClip(24, 48, 2, [[255, 0, 0], [0, 255, 0]]);
  const overlay = encodeClip(32, 24, 4, [[0, 0, 255], [255, 255, 0]]);
  write('materials/base.tex', texture(base));
  write('materials/overlay.tex', texture(overlay, 32, 24));
  write('project.json', { type: 'scene', file: 'scene.json' });
  const general = { orthogonalprojection: { width: 32, height: 16 } };
  const ordinaryObject = { id: 1, image: 'ordinary-model.json', origin: '100 100 0' };
  const shaderObject = { id: 2, image: 'model.json', size: '32 16', origin: '16 8 0' };
  write('scene.json', { general, objects: [shaderObject] });
  write('ordinary-model.json', { material: 'materials/ordinary.json' });
  write('materials/ordinary.json', { passes: [{ shader: 'genericimage2', textures: ['overlay'] }] });
  write('model.json', { material: 'materials/video.json' });
  write('materials/video.json', { passes: [{ shader: 'video', blending: 'normal', cullmode: 'nocull',
    depthtest: 'disabled', depthwrite: 'disabled', textures: ['base', 'overlay'] }] });
  const vertex = `
uniform mat4 g_ModelViewProjectionMatrix;
attribute vec3 a_Position;
attribute vec2 a_TexCoord;
varying vec2 v_TexCoord;
void main() {
  gl_Position = mul(vec4(a_Position, 1), g_ModelViewProjectionMatrix);
  v_TexCoord = a_TexCoord;
}
`;
  const fragment = `
uniform sampler2D g_Texture0;
uniform sampler2D g_Texture1;
uniform vec4 g_Texture0Resolution;
uniform vec4 g_Texture1Resolution;
varying vec2 v_TexCoord;
void main() {
  vec4 base = texSample2D(g_Texture0, v_TexCoord);
  vec4 overlay = texSample2D(g_Texture1, v_TexCoord);
  bool correctSize = all(equal(g_Texture0Resolution, vec4(24, 48, 24, 48)))
    && all(equal(g_Texture1Resolution, vec4(32, 24, 32, 24)));
  gl_FragColor = correctSize ? (v_TexCoord.x < 0.5 ? base : overlay) : vec4(1, 0, 1, 1);
}
`;
  write('shaders/video.vert', vertex);
  write('shaders/video.frag', fragment.replace('  gl_FragColor = correctSize', `
#if defined(TEX0FORMAT) && defined(TEX1FORMAT) && TEX0FORMAT == 0 && TEX1FORMAT == 0
  gl_FragColor = correctSize`).replace('\n}', `
#else
  gl_FragColor = vec4(1, 0, 1, 1);
#endif
}`));
  const options = { sourceShaders: true, scratchRoot: scratch };
  const { bundle, manifest, report } = importProject(project, options);
  assert.equal(manifest.version, 180);
  const { TEX0FORMAT, TEX1FORMAT } = report.shaders[0].passes[0].combos;
  assert.deepEqual([TEX0FORMAT, TEX1FORMAT], [0, 0]);
  const [layer] = manifest.scene.layers;
  assert.equal(layer.effects[0].type, 'shadergraph');
  const clips = manifest.scene.videos;
  assert.equal(manifest.assets.length, 2);
  assert.equal(clips.length, 2);
  const baseTrack = clips.find(clip => clip.width === 24);
  const overlayTrack = clips.find(clip => clip.width === 32);
  assert.deepEqual([baseTrack.height, baseTrack.fps, baseTrack.frames.length], [48, 2, 2]);
  assert.deepEqual([overlayTrack.height, overlayTrack.fps, overlayTrack.frames.length], [24, 4, 2]);
  assert.equal(baseTrack.asset, layer.asset);
  const firstPass = manifest.shaderGraphs[layer.effects[0].program].passes[0];
  assert.deepEqual(firstPass.inputs, [{ slot: 0, source: -1 }]);
  const binding = manifest.shaders[firstPass.program].textures.find(texture => texture.slot === 1);
  assert.equal(binding.asset, overlayTrack.asset);
  assert.equal(manifest.assets[binding.asset].width, 32);
  assert.equal(manifest.assets[binding.asset].height, 24);
  if (process.env.LS_SHADER_VIDEO_FIXTURE_OUT) fs.writeFileSync(process.env.LS_SHADER_VIDEO_FIXTURE_OUT, bundle);

  write('scene.json', { general, objects: [ordinaryObject, shaderObject] });
  const shared = importProject(project, options).manifest;
  const [ordinary] = shared.scene.layers;
  assert.equal(shared.version, 180);
  assert.equal(shared.assets.length, 2);
  assert.equal(shared.scene.videos.length, 2);
  assert.equal(shared.scene.videos.find(clip => clip.width === 32).asset, ordinary.asset);
  assert.equal(shared.shaders[0].textures.find(texture => texture.slot === 1).asset, ordinary.asset);

  const effectFile = 'effects/video/effect.json';
  const effectMaterial = 'materials/effects/video.json';
  const copyMaterial = 'materials/effects/video-copy.json';
  const effectDir = process.env.LS_SHADER_VIDEO_EFFECT_FIXTURE_DIR;
  const effectPass = { shader: 'effects/video', blending: 'normal', cullmode: 'nocull',
    depthtest: 'disabled', depthwrite: 'disabled', textures: [null, 'overlay'] };
  write(effectMaterial, { passes: [effectPass] });
  write('shaders/effects/video.vert', vertex);
  write('shaders/effects/video.frag', fragment);
  write('materials/ordinary.json', { passes: [{ shader: 'genericimage2', textures: ['base'] }] });
  write('scene.json', { general, objects: [{ ...shaderObject, image: ordinaryObject.image, effects: [{ file: effectFile }] }] });
  write(effectFile, { passes: [{ material: effectMaterial }] });
  const direct = importProject(project, options);
  assert.equal(direct.manifest.version, 180);
  const [directEffect] = direct.manifest.scene.layers[0].effects;
  assert.equal(directEffect.type, 'sourceshader');
  const [directBinding] = direct.manifest.shaders[directEffect.program].textures;
  assert.equal(directBinding.slot, 1);
  assert.equal(direct.manifest.scene.videos.find(clip => clip.width === 32).asset, directBinding.asset);

  const scratchName = '_rt_VideoScratch';
  write(copyMaterial, { passes: [{ ...effectPass, shader: 'effects/video-copy', textures: [] }] });
  write('shaders/effects/video-copy.vert', vertex);
  write('shaders/effects/video-copy.frag', `
uniform sampler2D g_Texture0;
varying vec2 v_TexCoord;
void main() {
  gl_FragColor = texSample2D(g_Texture0, v_TexCoord);
}
`);
  write(effectFile, { fbos: [{ name: scratchName, scale: 1 }], passes: [
    { material: effectMaterial, target: scratchName },
    { material: copyMaterial, bind: [{ name: scratchName, index: 0 }] },
  ] });
  const twoPass = importProject(project, options);
  assert.equal(twoPass.manifest.version, 180);
  const [graphEffect] = twoPass.manifest.scene.layers[0].effects;
  assert.equal(graphEffect.type, 'shadergraph');
  const [combine, copy] = twoPass.manifest.shaderGraphs[graphEffect.program].passes;
  assert.equal(combine.target, 0);
  assert.deepEqual(combine.inputs, [{ slot: 0, source: -1 }]);
  assert.deepEqual(copy.inputs, [{ slot: 0, source: 0 }]);
  const [graphBinding] = twoPass.manifest.shaders[combine.program].textures;
  assert.equal(graphBinding.slot, 1);
  assert.equal(twoPass.manifest.scene.videos.find(clip => clip.width === 32).asset, graphBinding.asset);

  if (effectDir) {
    fs.mkdirSync(effectDir, { recursive: true });
    fs.writeFileSync(path.join(effectDir, 'direct.lsw'), direct.bundle);
    fs.writeFileSync(path.join(effectDir, 'two-pass.lsw'), twoPass.bundle);
  }

  write('shaders/effects/video.frag', fragment.replace('uniform sampler2D g_Texture1;',
    'uniform sampler2D g_Texture1; // {"mode":"normalmap"}'));
  write(effectFile, { passes: [{ material: effectMaterial }] });
  const rejected = importProject(project, options).manifest;
  assert.deepEqual(rejected.scene.layers[0].effects, []);
  assert.equal(rejected.assets.length, 1);
  assert.equal(rejected.scene.videos.length, 1);
  assert.match(rejected.warnings.join('\n'), /Video texture unsupported/);
});
